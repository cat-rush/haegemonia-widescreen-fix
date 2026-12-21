/* D3D9 scene post-process and per-draw shader bridge. */
#define COBJMACROS
#include <windows.h>
#include <initguid.h>
#include <d3d9.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include "postfx.h"
#include "postfx_shaders.h"

enum { LEVELS = 6 };
typedef struct {
    UINT w, h;
    IDirect3DTexture9 *tex;
    IDirect3DSurface9 *surface;
} Target;
static Target scene, blur[LEVELS], up[LEVELS-1];
static IDirect3DSurface9 *fps_tile;
static unsigned fps_cached;
static D3DFORMAT format;
static IDirect3DPixelShader9 *extract, *reduce, *expand, *finish;
static IDirect3DVertexShader9 *shell_vs;
static IDirect3DPixelShader9 *shell_ps, *cloud_ps, *sky_ps, *smooth_sky_ps;
static IDirect3DPixelShader9 *join_sky_ps;
static int join_unavailable;
static IDirect3DPixelShader9 *hull_ps,*hull_lit_ps,*water_ps;
static IDirect3DPixelShader9 *light_forward[2],*light_local[LIGHT_BOTH+1][2],*light_capture;
typedef struct { Target map[2]; IDirect3DSurface9 *depth; } LightMaps;
static LightMaps light_tiers[3];
static int maps_failed;
static IDirect3DBaseTexture9 *tiles[4];
static float tile_tint[4][4];
#ifdef HG_RENDER_TEST
static IDirect3DSurface9 *hull_pair;
static int hull_pair_ready;
#endif

#define DROP(x) do { if (x) { IUnknown_Release((IUnknown *)(x)); (x) = NULL; } } while (0)
/* Read the real swap chain, not the game's unmodified D3D8 parameters. */
int fx9_display(IUnknown *wrapper,UINT *refresh,UINT *interval) {
    IDirect3DDevice9 *d=NULL;
    IDirect3DSwapChain9 *chain=NULL;
    D3DPRESENT_PARAMETERS pp;
    D3DDISPLAYMODE mode;
    int ok=SUCCEEDED(IUnknown_QueryInterface(wrapper,&IID_IDirect3DDevice9,(void**)&d)) &&
        d && (IUnknown*)d!=wrapper && SUCCEEDED(IDirect3DDevice9_GetSwapChain(d,0,&chain)) &&
        SUCCEEDED(IDirect3DSwapChain9_GetPresentParameters(chain,&pp));
    if (ok) {
        *interval=pp.PresentationInterval;
        *refresh=SUCCEEDED(IDirect3DSwapChain9_GetDisplayMode(chain,&mode)) ? mode.RefreshRate : pp.FullScreen_RefreshRateInHz;
    }
    DROP(chain); DROP(d);
    return ok;
}
static void discard(Target *t) {
    DROP(t->surface);
    DROP(t->tex);
}
void fx9_clear_tiles(void) {
    for (unsigned i=0;i<4;i++) DROP(tiles[i]);
}
unsigned fx9_tile_mask(void) {
    unsigned mask=0;
    for (unsigned i=0;i<4;i++) if (tiles[i]) mask|=1u<<i;
    return mask;
}
static void discard_screen_pass(void) {
    discard(&scene);
    for (int i=0; i<LEVELS; ++i) discard(&blur[i]);
    for (int i=0; i<LEVELS-1; ++i) discard(&up[i]);
    DROP(finish);
    DROP(expand);
    DROP(reduce);
    DROP(extract);
}
static void msaa_reset(void);
static void soft_reset(void);
void fx9_reset(void) {
    soft_reset();
    msaa_reset();
    DROP(fps_tile);
    fps_cached=0;
#ifdef HG_RENDER_TEST
    DROP(hull_pair);
    hull_pair_ready=0;
#endif
    fx9_clear_tiles();
    for (int i=0;i<2;i++) {
        DROP(light_forward[i]);
        for (unsigned effects=1;effects<=LIGHT_BOTH;effects++) DROP(light_local[effects][i]);
    }
    DROP(light_capture);
    for (unsigned i=0;i<ARRAYSIZE(light_tiers);i++) {
        discard(&light_tiers[i].map[0]); discard(&light_tiers[i].map[1]); DROP(light_tiers[i].depth);
    }
    maps_failed=0;
    DROP(hull_ps);
    DROP(hull_lit_ps);
    DROP(water_ps);
    DROP(sky_ps);
    DROP(smooth_sky_ps);
    DROP(join_sky_ps);
    join_unavailable=0;
    DROP(shell_vs);
    DROP(shell_ps);
    DROP(cloud_ps);
    discard_screen_pass();
}

static HRESULT make_target(IDirect3DDevice9 *d, Target *t, UINT w, UINT h, D3DFORMAT fmt) {
    t->w = w;
    t->h = h;
    HRESULT hr = IDirect3DDevice9_CreateTexture(d,w,h,1,D3DUSAGE_RENDERTARGET,fmt,D3DPOOL_DEFAULT,&t->tex,NULL);
    if (FAILED(hr)) return hr;
    return IDirect3DTexture9_GetSurfaceLevel(t->tex,0,&t->surface);
}

typedef struct { float x,y,z,rhw,u,v; } QuadVertex;

/* Low-intensity halos can fall below one 8-bit step during reconstruction. */
static D3DFORMAT bloom_format(IDirect3DDevice9 *d) {
    IDirect3D9 *api = NULL;
    D3DDEVICE_CREATION_PARAMETERS p;
    D3DDISPLAYMODE display;
    D3DFORMAT fmt = D3DFMT_A8R8G8B8;
    if (SUCCEEDED(IDirect3DDevice9_GetCreationParameters(d,&p)) &&
        SUCCEEDED(IDirect3DDevice9_GetDisplayMode(d,0,&display)) &&
        SUCCEEDED(IDirect3DDevice9_GetDirect3D(d,&api))) {
        if (SUCCEEDED(IDirect3D9_CheckDeviceFormat(api,p.AdapterOrdinal,p.DeviceType,display.Format,
                D3DUSAGE_RENDERTARGET | D3DUSAGE_QUERY_FILTER,D3DRTYPE_TEXTURE,D3DFMT_A16B16G16R16F)))
            fmt = D3DFMT_A16B16G16R16F;
        IDirect3D9_Release(api);
    }
    return fmt;
}
static HRESULT quad(IDirect3DDevice9 *d, UINT w, UINT h) {
    /* D3D9 pixel centers are integer coordinates. */
    const QuadVertex v[] = {{-.5f,-.5f,0,1,0,0},{w-.5f,-.5f,0,1,1,0},
                            {-.5f,h-.5f,0,1,0,1},{w-.5f,h-.5f,0,1,1,1}};
    return IDirect3DDevice9_DrawPrimitiveUP(d,D3DPT_TRIANGLESTRIP,2,v,sizeof(*v));
}

#define TRY(call) do { hr = (call); if (FAILED(hr)) { failure = #call; goto done; } } while (0)
#define STATE(k,v) TRY(IDirect3DDevice9_SetRenderState(d,D3DRS_##k,v))
#define SAMPLE(k,v) TRY(IDirect3DDevice9_SetSamplerState(d,i,D3DSAMP_##k,v))
#define BIND(i,t) TRY(IDirect3DDevice9_SetTexture(d,i,(IDirect3DBaseTexture9 *)(t)))

/* A cached, lockable badge. Only update the tiny source when the number
   changes. One blit per frame; no GPU readback, scene or state block. */
HRESULT fx9_fps(IUnknown *wrapper,unsigned value) {
    static const BYTE glyph[][7]={
        {14,17,19,21,25,17,14},{4,12,4,4,4,4,14},{14,17,1,2,4,8,31},
        {30,1,1,14,1,1,30},{2,6,10,18,31,2,2},{31,16,16,30,1,1,30},
        {14,16,16,30,17,17,14},{31,1,2,4,8,8,8},{14,17,17,14,17,17,14},
        {14,17,17,15,1,1,14},{31,16,16,30,16,16,16},{30,17,17,30,16,16,16},
        {15,16,16,14,1,1,30}
    };
    enum { W=51,H=11 };
    IDirect3DDevice9 *d=NULL;
    IDirect3DSurface9 *back=NULL;
    D3DSURFACE_DESC desc;
    HRESULT hr=S_FALSE;
    const char *failure=NULL;
    if (!value || value>9999) return S_FALSE;
    TRY(IUnknown_QueryInterface(wrapper,&IID_IDirect3DDevice9,(void**)&d));
    if (!d || (IUnknown*)d==wrapper) { hr=E_NOINTERFACE; goto done; }
    TRY(IDirect3DDevice9_GetBackBuffer(d,0,0,D3DBACKBUFFER_TYPE_MONO,&back));
    TRY(IDirect3DSurface9_GetDesc(back,&desc));
    if (desc.MultiSampleType!=D3DMULTISAMPLE_NONE || desc.Width<256 || desc.Height<128 ||
        (desc.Format!=D3DFMT_X8R8G8B8 && desc.Format!=D3DFMT_A8R8G8B8)) { hr=S_FALSE; goto done; }
    if (!fps_tile) {
        TRY(IDirect3DDevice9_CreateRenderTarget(d,W,H,desc.Format,D3DMULTISAMPLE_NONE,0,TRUE,&fps_tile,NULL));
        fps_cached=0;
    }
    if (fps_cached!=value) {
        D3DLOCKED_RECT lock;
        TRY(IDirect3DSurface9_LockRect(fps_tile,&lock,NULL,0));
        for (int y=0;y<H;y++) {
            DWORD *row=(DWORD*)((BYTE*)lock.pBits+y*lock.Pitch);
            for (int x=0;x<W;x++) row[x]=0xff0a1525;
            if (y<2 || y>=9) continue;
            unsigned number=value;
            for (int i=0;i<7;i++) {
                if (i<4 && !number) continue;
                int left=i<4 ? 20-6*i : 32+6*(i-4);
                int bits=glyph[i<4 ? number%10 : 10+i-4][y-2];
                for (int x=0;x<5;x++) if (bits&(16>>x)) row[left+x]=i<4 ? 0xffeafaff : 0xff70dcff;
                number/=10;
            }
        }
        TRY(IDirect3DSurface9_UnlockRect(fps_tile));
        fps_cached=value;
    }
    int scale=max(1,(int)(desc.Height+270)/540);
    int left=(int)desc.Height*4/25,top=4*scale;
    RECT dst={left,top,left+scale*W,top+scale*H};
    if (dst.right>(LONG)desc.Width) { hr=S_FALSE; goto done; }
    TRY(IDirect3DDevice9_StretchRect(d,fps_tile,NULL,back,&dst,D3DTEXF_POINT));
done:
    (void)failure;
    DROP(back); DROP(d);
    return hr;
}

#include "msaa9.inc"
#include "filter9.inc"
#include "hull_state9.inc"
#ifdef HG_RENDER_TEST
#include "research/fleet_timing9.inc"
#endif
#include "lighting9.inc"
#include "particles9.inc"

/* Hold the real system background textures only between the matching sky
   draw and the end of this scene. No readback, file I/O or cross-system cache. */
void fx9_sky_tile(IUnknown *wrapper, unsigned tile) {
    IDirect3DDevice9 *d=NULL;
    DWORD tint;
    if (tile>=4) return;
    DROP(tiles[tile]);
    if (FAILED(IUnknown_QueryInterface(wrapper,&IID_IDirect3DDevice9,(void **)&d)) || !d) return;
    if ((IUnknown*)d!=wrapper && SUCCEEDED(IDirect3DDevice9_GetRenderState(d,D3DRS_TEXTUREFACTOR,&tint)) &&
        SUCCEEDED(IDirect3DDevice9_GetTexture(d,0,&tiles[tile])) && tiles[tile]) {
        if (IDirect3DBaseTexture9_GetType(tiles[tile])!=D3DRTYPE_TEXTURE) DROP(tiles[tile]);
        else {
            for (int j=0;j<3;j++) tile_tint[tile][j]=((tint>>(16-8*j))&255)/255.f;
        }
    }
    DROP(d);
}

#ifdef HG_RENDER_TEST
/* Test only: two point-sampled snapshots of the same target, taken
   immediately around one overlay. Only aggregate RGB differences leave the
   frame. Lock after EndScene; sampling failures never disable rendering. */
enum { SAMPLE_W=320, SAMPLE_H=180 };
int fx9_hull_sample(IUnknown *wrapper, int after, void (*log)(const char *)) {
    static int disabled;
    if (disabled || (after ? !hull_pair : !!hull_pair)) return 0;
    IDirect3DDevice9 *d=NULL;
    IDirect3DSurface9 *rt=NULL;
    D3DSURFACE_DESC desc;
    RECT rect={0,after*SAMPLE_H,SAMPLE_W,(after+1)*SAMPLE_H};
    HRESULT hr;
    const char *failure=NULL;
    TRY(IUnknown_QueryInterface(wrapper,&IID_IDirect3DDevice9,(void **)&d));
    if (!d || (IUnknown*)d==wrapper) { hr=E_NOINTERFACE; goto done; }
    TRY(IDirect3DDevice9_GetRenderTarget(d,0,&rt));
    if (!after) {
        TRY(IDirect3DSurface9_GetDesc(rt,&desc));
        if (desc.MultiSampleType!=D3DMULTISAMPLE_NONE ||
            (desc.Format!=D3DFMT_X8R8G8B8 && desc.Format!=D3DFMT_A8R8G8B8)) goto done;
        TRY(IDirect3DDevice9_CreateRenderTarget(d,SAMPLE_W,2*SAMPLE_H,desc.Format,
                                               D3DMULTISAMPLE_NONE,0,TRUE,&hull_pair,NULL));
    }
    TRY(IDirect3DDevice9_StretchRect(d,rt,NULL,hull_pair,&rect,D3DTEXF_POINT));
    hull_pair_ready=after;
done:
    if (FAILED(hr)) {
        char line[256];
        snprintf(line,sizeof(line),"FX hull sample unavailable %08lx %.180s\n",hr,failure?failure:"device");
        log(line);
        disabled=1;
        DROP(hull_pair);
    }
    DROP(rt);
    DROP(d);
    return hull_pair!=NULL;
}

int fx9_hull_report(void (*log)(const char *)) {
    if (!hull_pair) return -1;
    D3DLOCKED_RECT lock;
    int peak=-1;
    if (hull_pair_ready && SUCCEEDED(IDirect3DSurface9_LockRect(hull_pair,&lock,NULL,D3DLOCK_READONLY))) {
        int changed=0,visible=0,sum=0;
        peak=0;
        for (int y=0;y<SAMPLE_H;y++) {
            DWORD *before=(DWORD*)((BYTE*)lock.pBits+lock.Pitch*y);
            DWORD *after=(DWORD*)((BYTE*)before+lock.Pitch*SAMPLE_H);
            for (int x=0;x<SAMPLE_W;x++) {
                if (before[x]==after[x]) continue;
                int delta=0;
                for (int s=0;s<24;s+=8) {
                    int diff=abs((int)((before[x]>>s)&255)-(int)((after[x]>>s)&255));
                    if (diff>delta) delta=diff;
                }
                changed+=delta>0; visible+=delta>=12; sum+=delta;
                if (delta>peak) peak=delta;
            }
        }
        IDirect3DSurface9_UnlockRect(hull_pair);
        char line[160];
        snprintf(line,sizeof(line),"FX hull pixels %dx%d changed=%d delta12=%d peak=%d meanChanged=%.1f\n",
                 SAMPLE_W,SAMPLE_H,changed,visible,peak,changed ? (float)sum/changed : 0);
        log(line);
    } else log("FX hull sample incomplete\n");
    DROP(hull_pair);
    hull_pair_ready=0;
    return peak;
}
#endif

/* Leave vertex processing fixed-function: identical projected positions let
   the overlay use EQUAL without a depth bias on distant, overlapping hulls.
   Use ps_2_a here: ps_3_0 got zero interpolants with this vertex path. */
static HRESULT reflection_begin(IUnknown *wrapper, const ReflectionSettings *s, unsigned stage,
                                const float *sun, const HullVisibility *visibility, struct FxState **state) {
    IDirect3DDevice9 *d=NULL;
    IDirect3DStateBlock9 *saved=NULL;
    IDirect3DBaseTexture9 *map=NULL,*paint=NULL;
    D3DMATRIX view;
    /* Only the hull shader samples the sky. */
    int water=s==NULL;
    const D3DMATRIX identity={.m={{1,0,0,0},{0,1,0,0},{0,0,1,0},{0,0,0,1}}};
    HRESULT hr;
    const char *failure=NULL;
    *state=NULL;
    unsigned fallback=0;
    while (fallback<4 && !tiles[fallback]) ++fallback;
    if (!water && fallback==4) return S_FALSE;
    TRY(IUnknown_QueryInterface(wrapper,&IID_IDirect3DDevice9,(void **)&d));
    if (!d || (IUnknown*)d==wrapper) { hr=E_NOINTERFACE; goto done; }
    TRY(IDirect3DDevice9_GetTexture(d,stage,&map));
    if (!map || IDirect3DBaseTexture9_GetType(map)!=D3DRTYPE_TEXTURE) { hr=S_FALSE; goto done; }
    if (water) {
        D3DSURFACE_DESC desc;
        TRY(IDirect3DTexture9_GetLevelDesc((IDirect3DTexture9*)map,0,&desc));
        if (desc.Width!=2*desc.Height || (desc.Format!=D3DFMT_DXT3 && desc.Format!=D3DFMT_DXT5 &&
            desc.Format!=D3DFMT_A8R8G8B8)) { hr=S_FALSE; goto done; }
        if (!water_ps) TRY(IDirect3DDevice9_CreatePixelShader(d,ps_waterPS,&water_ps));
    } else if (stage==2) {
        TRY(IDirect3DDevice9_GetTexture(d,0,&paint));
        if (paint && IDirect3DBaseTexture9_GetType(paint)!=D3DRTYPE_TEXTURE) DROP(paint);
    }
    TRY(IDirect3DDevice9_GetTransform(d,D3DTS_VIEW,&view));
    if (!water && !hull_ps) TRY(IDirect3DDevice9_CreatePixelShader(d,ps_hullPS,&hull_ps));
    int shaded=visibility && visibility->side;
    if (shaded && !hull_lit_ps && FAILED(IDirect3DDevice9_CreatePixelShader(d,ps_hullLitPS,&hull_lit_ps))) shaded=0;
    TRY(water ? IDirect3DDevice9_CreateStateBlock(d,D3DSBT_ALL,&saved) : hull_snapshot(d,&saved));
    TRY(IDirect3DDevice9_SetPixelShader(d,water ? water_ps : shaded ? hull_lit_ps : hull_ps));
    if (shaded) {
        int i=6;
        unsigned tier=visibility->side==128 ? 0 : visibility->side==256 ? 1 : 2;
        BIND(i,light_tiers[tier].map[0].tex);
        SAMPLE(MAGFILTER,D3DTEXF_POINT); SAMPLE(MINFILTER,D3DTEXF_POINT); SAMPLE(MIPFILTER,D3DTEXF_NONE);
        SAMPLE(ADDRESSU,D3DTADDRESS_CLAMP); SAMPLE(ADDRESSV,D3DTADDRESS_CLAMP); SAMPLE(SRGBTEXTURE,FALSE);
        TRY(IDirect3DDevice9_SetPixelShaderConstantF(d,11,visibility->constants[0],4));
    }
    TRY(IDirect3DDevice9_SetPixelShaderConstantF(d,0,view.m[0],4));
    TRY(IDirect3DDevice9_SetPixelShaderConstantF(d,4,sun,1));
    if (!water) {
        float controls[8]={.35f*s->intensity,s->fresnel,s->roughness,s->gloss,s->environment,paint!=NULL,
                           255.f/HULL_AMBIENT_PEAK,0};
        TRY(IDirect3DDevice9_SetPixelShaderConstantF(d,5,controls,2));
    }
    /* Both BigShip paths use the sole mesh UV set. The gloss sampler is
       rebound to 0 even if the native pass used stage 2. */
    TRY(IDirect3DDevice9_SetTextureStageState(d,0,D3DTSS_TEXCOORDINDEX,0));
    TRY(IDirect3DDevice9_SetTextureStageState(d,0,D3DTSS_TEXTURETRANSFORMFLAGS,D3DTTFF_DISABLE));
    for (int i=0;!water && i<=5;i++) {
        if (!i) BIND(0,map);
        else if (i==5) BIND(5,paint ? paint : map);
        else {
            unsigned index=tiles[i-1] ? (unsigned)i-1 : fallback;
            BIND(i,tiles[index]);
            TRY(IDirect3DDevice9_SetPixelShaderConstantF(d,6+i,tile_tint[index],1));
        }
        SAMPLE(ADDRESSU,D3DTADDRESS_CLAMP);
        SAMPLE(ADDRESSV,D3DTADDRESS_CLAMP);
        int linear=i==5;
        int filtered=linear && paint && s->paint_af>1;
        if (filtered) SAMPLE(MAXANISOTROPY,s->paint_af);
        SAMPLE(MAGFILTER,linear ? D3DTEXF_LINEAR : D3DTEXF_POINT);
        SAMPLE(MINFILTER,filtered ? D3DTEXF_ANISOTROPIC : linear ? D3DTEXF_LINEAR : D3DTEXF_POINT);
        SAMPLE(MIPFILTER,linear ? D3DTEXF_LINEAR : D3DTEXF_NONE);
        if (i<5) SAMPLE(MAXMIPLEVEL,0);
        SAMPLE(SRGBTEXTURE,FALSE);
    }
    for (int i=1;i<=2;i++) {
        TRY(IDirect3DDevice9_SetTransform(d,D3DTS_TEXTURE0+i,&identity));
        TRY(IDirect3DDevice9_SetTextureStageState(d,i,D3DTSS_TEXCOORDINDEX,
            i==1 ? D3DTSS_TCI_CAMERASPACENORMAL : D3DTSS_TCI_CAMERASPACEPOSITION));
        TRY(IDirect3DDevice9_SetTextureStageState(d,i,D3DTSS_TEXTURETRANSFORMFLAGS,D3DTTFF_COUNT3));
    }
    STATE(NORMALIZENORMALS,TRUE);
    STATE(FOGENABLE,FALSE);
    STATE(ZWRITEENABLE,FALSE);
    STATE(ZFUNC,D3DCMP_EQUAL);
    STATE(STENCILWRITEMASK,0);
    STATE(ALPHABLENDENABLE,TRUE);
    STATE(BLENDOP,D3DBLENDOP_ADD);
    STATE(SRCBLEND,D3DBLEND_INVDESTCOLOR);
    STATE(DESTBLEND,D3DBLEND_ONE);
    STATE(COLORWRITEENABLE,7);
    *state=(struct FxState*)saved;
    saved=NULL;
done:
    (void)failure;
    if (saved) IDirect3DStateBlock9_Apply(saved);
    DROP(saved);
    DROP(paint);
    DROP(map);
    DROP(d);
    return hr;
}

HRESULT fx9_hull_begin(IUnknown *wrapper, const ReflectionSettings *s, unsigned stage,
                       const float *sun, const HullVisibility *visibility, struct FxState **state) {
    return reflection_begin(wrapper,s,stage,sun,visibility,state);
}

HRESULT fx9_water_begin(IUnknown *wrapper, const float *sun, struct FxState **state) {
    return reflection_begin(wrapper,NULL,0,sun,NULL,state);
}

/* Far from the eye the shell and ground can round to the same depth,
   or reverse order by a couple of ULPs in different vertex pipelines.
   Only the two read-only overlays get this tolerance. The body still
   writes the original depth for ships, water and the other surface passes. */
static HRESULT planet_overlay_depth(IDirect3DDevice9 *d) {
    const float bias=-2.f/16777216.f;
    DWORD bits;
    memcpy(&bits,&bias,sizeof(bits));
    HRESULT hr=IDirect3DDevice9_SetRenderState(d,D3DRS_ZFUNC,D3DCMP_LESSEQUAL);
    if (FAILED(hr)) return hr;
    return IDirect3DDevice9_SetRenderState(d,D3DRS_DEPTHBIAS,bits);
}

HRESULT fx9_cloud_begin(IUnknown *wrapper, const float *center, struct FxState **state) {
    IDirect3DDevice9 *d=NULL;
    IDirect3DStateBlock9 *saved=NULL;
    const D3DMATRIX identity={.m={{1,0,0,0},{0,1,0,0},{0,0,1,0},{0,0,0,1}}};
    HRESULT hr;
    const char *failure=NULL;
    *state=NULL;
    TRY(IUnknown_QueryInterface(wrapper,&IID_IDirect3DDevice9,(void **)&d));
    if (!d || (IUnknown*)d==wrapper) { hr=E_NOINTERFACE; goto done; }
    if (!cloud_ps) TRY(IDirect3DDevice9_CreatePixelShader(d,ps_cloudPS,&cloud_ps));
    TRY(IDirect3DDevice9_CreateStateBlock(d,D3DSBT_ALL,&saved));
    TRY(IDirect3DDevice9_SetPixelShader(d,cloud_ps));
    TRY(IDirect3DDevice9_SetPixelShaderConstantF(d,7,center,1));
    TRY(IDirect3DDevice9_SetTextureStageState(d,0,D3DTSS_TEXCOORDINDEX,0));
    TRY(IDirect3DDevice9_SetTextureStageState(d,0,D3DTSS_TEXTURETRANSFORMFLAGS,D3DTTFF_DISABLE));
    TRY(IDirect3DDevice9_SetTransform(d,D3DTS_TEXTURE1,&identity));
    TRY(IDirect3DDevice9_SetTextureStageState(d,1,D3DTSS_TEXCOORDINDEX,D3DTSS_TCI_CAMERASPACEPOSITION));
    TRY(IDirect3DDevice9_SetTextureStageState(d,1,D3DTSS_TEXTURETRANSFORMFLAGS,D3DTTFF_COUNT3));
    TRY(planet_overlay_depth(d));
    *state=(struct FxState*)saved;
    saved=NULL;
done:
    (void)failure;
    if (saved) IDirect3DStateBlock9_Apply(saved);
    DROP(saved);
    DROP(d);
    return hr;
}

/* Keep the wrapper's original indexed draw: it owns base vertex, streams,
   index buffer and clip plane bookkeeping. The live FVF is XYZ/NORMAL/UV. */
HRESULT fx9_shell_begin(IUnknown *wrapper, const ShellParams *p, struct FxState **state) {
    IDirect3DDevice9 *d = NULL;
    IDirect3DStateBlock9 *saved = NULL;
    HRESULT hr;
    const char *failure = NULL;
    *state = NULL;
    TRY(IUnknown_QueryInterface(wrapper,&IID_IDirect3DDevice9,(void **)&d));
    if (!d || (IUnknown *)d == wrapper) { hr = E_NOINTERFACE; goto done; }
    if (!shell_vs) TRY(IDirect3DDevice9_CreateVertexShader(d,vs_shellVS,&shell_vs));
    if (!shell_ps) TRY(IDirect3DDevice9_CreatePixelShader(d,ps_shellPS,&shell_ps));
    TRY(IDirect3DDevice9_CreateStateBlock(d,D3DSBT_ALL,&saved));
    TRY(IDirect3DDevice9_SetVertexShader(d,shell_vs));
    TRY(IDirect3DDevice9_SetPixelShader(d,shell_ps));
    TRY(IDirect3DDevice9_SetVertexShaderConstantF(d,0,p->clip[0],4));
    TRY(IDirect3DDevice9_SetPixelShaderConstantF(d,4,p->camera,1));
    TRY(IDirect3DDevice9_SetPixelShaderConstantF(d,5,p->sun,1));
    TRY(IDirect3DDevice9_SetPixelShaderConstantF(d,6,p->tint,1));
    TRY(planet_overlay_depth(d));
    STATE(DESTBLEND,D3DBLEND_INVSRCALPHA);
    STATE(ALPHATESTENABLE,FALSE);
    STATE(FOGENABLE,FALSE);
    STATE(BLENDOP,D3DBLENDOP_ADD);
    STATE(COLORWRITEENABLE,7);
    *state = (struct FxState *)saved;
    saved = NULL;
done:
    (void)failure;
    if (saved) IDirect3DStateBlock9_Apply(saved);
    DROP(saved);
    DROP(d);
    return hr;
}

static int sky_join_tile(const D3DSURFACE_DESC *desc) {
    return desc->Format==D3DFMT_DXT5 && desc->Width==desc->Height &&
           (desc->Width==1024 || desc->Width==2048);
}

/* D is the first section, shared by both poles. Each texture has its own
   texel spacing even if a mod replaces only some of the four tiles. */
HRESULT fx9_sky_begin(IUnknown *wrapper, const FxSettings *settings, int belt, struct FxState **state) {
    IDirect3DDevice9 *d=NULL;
    IDirect3DStateBlock9 *saved=NULL;
    IDirect3DBaseTexture9 *base=NULL;
    int smooth=settings->smooth_background;
    int join=0;
    IDirect3DPixelShader9 **shader=smooth ? &smooth_sky_ps : &sky_ps;
    DWORD factor;
    HRESULT hr;
    const char *failure=NULL;
    *state=NULL;
    TRY(IUnknown_QueryInterface(wrapper,&IID_IDirect3DDevice9,(void **)&d));
    if (!d || (IUnknown *)d==wrapper) { hr=E_NOINTERFACE; goto done; }
    TRY(IDirect3DDevice9_GetRenderState(d,D3DRS_TEXTUREFACTOR,&factor));
    float constants[12]={((factor>>16)&255)/255.f,((factor>>8)&255)/255.f,(factor&255)/255.f,(float)settings->sky_premultiply,
                        0,0,settings->sky_brightness/100.f,settings->sky_contrast/100.f};
    if (smooth) {
        D3DSURFACE_DESC desc,cap;
        TRY(IDirect3DDevice9_GetTexture(d,0,&base));
        if (!base || IDirect3DBaseTexture9_GetType(base)!=D3DRTYPE_TEXTURE) { hr=E_INVALIDARG; goto done; }
        TRY(IDirect3DTexture9_GetLevelDesc((IDirect3DTexture9*)base,0,&desc));
        constants[4]=1.f/desc.Width;
        constants[5]=1.f/desc.Height;
        if (belt && tiles[0] && tiles[0]!=base && !join_unavailable &&
            sky_join_tile(&desc) &&
            SUCCEEDED(IDirect3DTexture9_GetLevelDesc((IDirect3DTexture9*)tiles[0],0,&cap)) &&
            sky_join_tile(&cap)) {
            constants[8]=1.f/cap.Width;
            constants[9]=1.f/cap.Height;
            if (!join_sky_ps && FAILED(IDirect3DDevice9_CreatePixelShader(d,ps_joinSky,&join_sky_ps)))
                join_unavailable=1;
            if (join_sky_ps) { shader=&join_sky_ps; join=1; }
        }
    }
    if (!*shader) TRY(IDirect3DDevice9_CreatePixelShader(d,smooth ? ps_smoothSky : ps_sky,shader));
    /* PIXELSTATE alone left the cap bound at stage 2 on d3d8to9. */
    TRY(IDirect3DDevice9_CreateStateBlock(d,join ? D3DSBT_ALL : D3DSBT_PIXELSTATE,&saved));
    if (smooth) {
        int i=0;
        SAMPLE(MAGFILTER,D3DTEXF_LINEAR);
        SAMPLE(ADDRESSU,D3DTADDRESS_CLAMP);
        SAMPLE(ADDRESSV,D3DTADDRESS_CLAMP);
        if (join) {
            i=2;
            BIND(i,tiles[0]);
            SAMPLE(MAGFILTER,D3DTEXF_LINEAR);
            SAMPLE(MINFILTER,D3DTEXF_LINEAR);
            SAMPLE(MIPFILTER,D3DTEXF_NONE);
            SAMPLE(ADDRESSU,D3DTADDRESS_CLAMP);
            SAMPLE(ADDRESSV,D3DTADDRESS_CLAMP);
            SAMPLE(SRGBTEXTURE,FALSE);
        }
    }
    TRY(IDirect3DDevice9_SetPixelShader(d,*shader));
    TRY(IDirect3DDevice9_SetPixelShaderConstantF(d,0,constants,join ? 3 : 2));
    *state=(struct FxState *)saved;
    saved=NULL;
done:
    (void)failure;
    if (saved) IDirect3DStateBlock9_Apply(saved);
    DROP(saved);
    DROP(base);
    DROP(d);
    return hr;
}

HRESULT fx9_restore(struct FxState *state) {
    IDirect3DStateBlock9 *saved = (IDirect3DStateBlock9 *)state;
    HRESULT hr = IDirect3DStateBlock9_Apply(saved);
    DROP(saved);
    return hr;
}

HRESULT fx9_draw(IUnknown *wrapper, const FxSettings *settings, void (*log)(const char *)) {
    IDirect3DDevice9 *d = NULL;
    IDirect3DSurface9 *rt = NULL, *back = NULL, *depth = NULL;
    IDirect3DStateBlock9 *saved = NULL;
    D3DSURFACE_DESC desc, ds = {0};
    D3DVIEWPORT9 vp;
    HRESULT hr = S_OK;
    const char *failure = NULL;
    char line[256];
    int dirty = 0;
    if (!(settings->strength > 0)) return S_FALSE;
    TRY(IUnknown_QueryInterface(wrapper,&IID_IDirect3DDevice9,(void **)&d));
    if (!d || (IUnknown *)d == wrapper) { hr = E_NOINTERFACE; goto done; }
    TRY(IDirect3DDevice9_GetRenderTarget(d,0,&rt));
    TRY(IDirect3DDevice9_GetBackBuffer(d,0,0,D3DBACKBUFFER_TYPE_MONO,&back));
    TRY(IDirect3DSurface9_GetDesc(rt,&desc));
    TRY(IDirect3DDevice9_GetViewport(d,&vp));
    if (rt != back || vp.X || vp.Y || vp.Width != desc.Width || vp.Height != desc.Height ||
        (desc.Format != D3DFMT_X8R8G8B8 && desc.Format != D3DFMT_A8R8G8B8)) {
        snprintf(line,sizeof(line),"FX skipped: back=%d RT=%ux%u format=%d viewport=%lu,%lu %lux%lu\n",
                 rt==back,desc.Width,desc.Height,desc.Format,vp.X,vp.Y,vp.Width,vp.Height);
        log(line);
        hr = D3DERR_NOTAVAILABLE;
        goto done;
    }
    hr = IDirect3DDevice9_GetDepthStencilSurface(d,&depth);
    if (FAILED(hr) && hr != D3DERR_NOTFOUND) goto done;
    if (!scene.tex || desc.Width != scene.w || desc.Height != scene.h || format != desc.Format) {
        discard_screen_pass();
        if (depth) IDirect3DSurface9_GetDesc(depth,&ds);
        format = desc.Format;
        snprintf(line,sizeof(line),"FX RT=%ux%u format=%d MSAA=%d depth=%d (%ux%u)\n",
                 desc.Width,desc.Height,format,desc.MultiSampleType,ds.Format,ds.Width,ds.Height);
        log(line);
        TRY(make_target(d,&scene,desc.Width,desc.Height,format));
        TRY(IDirect3DDevice9_CreatePixelShader(d,ps_finish,&finish));
    }
    if (!extract) {
        UINT w = scene.w, h = scene.h;
        D3DFORMAT fmt = bloom_format(d);
        log(fmt == D3DFMT_A16B16G16R16F ? "FX bloom FP16\n" : "FX bloom UNORM8\n");
        for (int i=0; i<LEVELS; ++i) {
            w = (w+1)/2;
            h = (h+1)/2;
            TRY(make_target(d,&blur[i],w,h,fmt));
            if (i<LEVELS-1) TRY(make_target(d,&up[i],w,h,fmt));
        }
        TRY(IDirect3DDevice9_CreatePixelShader(d,ps_expand,&expand));
        TRY(IDirect3DDevice9_CreatePixelShader(d,ps_reduce,&reduce));
        TRY(IDirect3DDevice9_CreatePixelShader(d,ps_extract,&extract));
    }
    TRY(IDirect3DDevice9_StretchRect(d,rt,NULL,scene.surface,NULL,D3DTEXF_NONE));
    /* Capture anew so no references to the game's objects survive a frame. */
    TRY(IDirect3DDevice9_CreateStateBlock(d,D3DSBT_ALL,&saved));
    dirty = 1;
    if (depth) TRY(IDirect3DDevice9_SetDepthStencilSurface(d,NULL));
    TRY(IDirect3DDevice9_SetVertexShader(d,NULL));
    TRY(IDirect3DDevice9_SetFVF(d,D3DFVF_XYZRHW | D3DFVF_TEX1));
    STATE(ZENABLE,FALSE);
    STATE(ZWRITEENABLE,FALSE);
    STATE(STENCILENABLE,FALSE);
    STATE(ALPHATESTENABLE,FALSE);
    STATE(ALPHABLENDENABLE,FALSE);
    STATE(FOGENABLE,FALSE);
    STATE(LIGHTING,FALSE);
    STATE(SCISSORTESTENABLE,FALSE);
    STATE(CLIPPLANEENABLE,0);
    STATE(CULLMODE,D3DCULL_NONE);
    STATE(FILLMODE,D3DFILL_SOLID);
    STATE(SRGBWRITEENABLE,FALSE);
    STATE(COLORWRITEENABLE,D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_GREEN | D3DCOLORWRITEENABLE_BLUE);
    STATE(MULTISAMPLEMASK,0xffffffff);
    for (int i=0; i<2; ++i) {
        SAMPLE(ADDRESSU,D3DTADDRESS_CLAMP);
        SAMPLE(ADDRESSV,D3DTADDRESS_CLAMP);
        SAMPLE(MINFILTER,D3DTEXF_LINEAR);
        SAMPLE(MAGFILTER,D3DTEXF_LINEAR);
        SAMPLE(MIPFILTER,D3DTEXF_NONE);
        SAMPLE(SRGBTEXTURE,FALSE);
        BIND(i,NULL);
    }
    {
        /* Bias the normalized pyramid toward coarser levels for wider glow.
           Keep the first four extraction taps fixed so the threshold and
           subpixel highlights don't change when editing the spread. */
        float spread=settings->spread>0 ? settings->spread : 1;
        float scale=sqrtf(spread);
        Target *src = &scene;
        for (int i=0; i<LEVELS; ++i) {
            Target *out = &blur[i];
            float radius = i ? 1.5f*scale : .5f;
            float c[4] = {radius/src->w,radius/src->h,settings->threshold,settings->knee};
            TRY(IDirect3DDevice9_SetRenderTarget(d,0,out->surface));
            BIND(0,src->tex);
            TRY(IDirect3DDevice9_SetPixelShader(d,i ? reduce : extract));
            TRY(IDirect3DDevice9_SetPixelShaderConstantF(d,0,c,1));
            TRY(quad(d,out->w,out->h));
            src = out;
        }
        /* Spread 1 is the original kernel. The local ratios renormalize
           every merge, so uniform highlights have unit gain at all widths. */
        static const float weights[LEVELS] = {.05f,.10f,.18f,.27f,.24f,.16f};
        float sum = weights[LEVELS-1];
        TRY(IDirect3DDevice9_SetPixelShader(d,expand));
        for (int i=LEVELS-2; i>=0; --i) {
            Target *out = &up[i];
            sum = weights[i] + sum*spread;
            float c[4] = {.75f*scale/src->w,.75f*scale/src->h,weights[i]/sum,0};
            TRY(IDirect3DDevice9_SetRenderTarget(d,0,out->surface));
            BIND(0,src->tex);
            BIND(1,blur[i].tex);
            TRY(IDirect3DDevice9_SetPixelShaderConstantF(d,0,c,1));
            TRY(quad(d,out->w,out->h));
            src = out;
        }
        TRY(IDirect3DDevice9_SetRenderTarget(d,0,rt));
        BIND(1,src->tex);
    }
    float grade[4] = {0,0,settings->strength,0};
    BIND(0,scene.tex);
    TRY(IDirect3DDevice9_SetPixelShader(d,finish));
    TRY(IDirect3DDevice9_SetPixelShaderConstantF(d,1,grade,1));
    TRY(quad(d,scene.w,scene.h));
done:
    if (dirty) {
        /* State blocks exclude RT/DS; binding RT0 also resets the viewport. */
        HRESULT a = IDirect3DDevice9_SetRenderTarget(d,0,rt);
        HRESULT b = IDirect3DDevice9_SetDepthStencilSurface(d,depth);
        HRESULT c = IDirect3DStateBlock9_Apply(saved);
        HRESULT e = IDirect3DDevice9_SetViewport(d,&vp);
        if (FAILED(a) || FAILED(b) || FAILED(c) || FAILED(e)) {
            snprintf(line,sizeof(line),"FX restore: RT=%08lx DS=%08lx state=%08lx VP=%08lx\n",a,b,c,e);
            log(line);
            hr = E_FAIL;
        }
    }
    if (failure) {
        snprintf(line,sizeof(line),"FX failed: %.210s (%08lx)\n",failure,hr);
        log(line);
    }
    DROP(saved);
    DROP(depth);
    DROP(back);
    DROP(rt);
    DROP(d);
    return hr;
}
