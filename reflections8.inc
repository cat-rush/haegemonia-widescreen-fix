/* BigShip.mat binds source 4 on the detail pass, BigShip_gef3+ on stage 2
   of the opaque pass. Match the complete color equations, not DDS names. */
static int reflect_active(void) {
    /* Keep ambient correction independent of the reflection gain. */
    return reflect_enabled && !reflect_failed && fx_scene!=g_ship_scene;
}

#ifdef HG_RENDER_TEST
static unsigned hull_draws;
static int sample_test_hull;
#endif

static DWORD hull_ambient(DWORD rgb) {
    DWORD r=(rgb>>16)&255, g=(rgb>>8)&255, b=rgb&255;
    DWORD peak=r>g ? r : g;
    if (b>peak) peak=b;
    if (peak<=HULL_AMBIENT_PEAK) return rgb;
    return (rgb&0xff000000u) | ((r*HULL_AMBIENT_PEAK/peak)<<16) |
           ((g*HULL_AMBIENT_PEAK/peak)<<8) | (b*HULL_AMBIENT_PEAK/peak);
}

static void hull_replay(IDirect3DDevice8 *dev, UINT min, UINT vertices, UINT start, UINT triangles, unsigned stage,
                        const HullVisibility *visibility);

typedef struct { IDirect3DDevice8 *dev; UINT min,n,start,tris; } HullSection;
static HRESULT issue_hull(void *context) {
    HullSection *s=context;
    return g_real_DIP(s->dev,D3DPT_TRIANGLELIST,s->min,s->n,s->start,s->tris);
}

static int light_hull(HullSection *s,HullVisibility *visibility) {
    IDirect3DDevice8 *dev=s->dev;
    DWORD blend;
    if (FAILED(IDirect3DDevice8_GetRenderState(dev,D3DRS_ALPHABLENDENABLE,&blend))) return 0;
    if (blend) {
        FX_RECORD(lighting_frame.blended++);
        return 0;
    }
    D3DMATRIX w;
    unsigned enabled_mask;
    if (lighting_failed || FAILED(IDirect3DDevice8_GetTransform(dev,D3DTS_WORLD,&w))) return 0;
    int slot=dominant_light(dev,w.m[3],visibility->world_sun,&enabled_mask);
    if (slot<0) return 0;
    int issued=0,mapped=0;
    HullBounds bounds;
    int sized=lighting_mode>=2 && hull_bounds(dev,s->min,s->n,&bounds);
    unsigned *counter=NULL;
    FX_RECORD(counter=&lighting_frame.lights);
    HRESULT hr=fx9_light_hull((IUnknown*)dev,lighting_mode,lighting_effects,sized?&bounds:NULL,visibility->world_sun,slot,
                              enabled_mask,counter,visibility,
                              issue_hull,s,&issued,&mapped,log_line);
    if (FAILED(hr)) {
        char msg[112];
        snprintf(msg,sizeof(msg),"Lighting failed %08lx; original base until reset\n",hr);
        log_line(msg);
        lighting_failed=1;
    }
#ifdef HG_RENDER_TEST
    if (issued) {
        if (mapped) lighting_frame.mapped++; else lighting_frame.forward++;
        if (mapped==128) lighting_frame.small++;
        if (mapped==256) lighting_frame.medium++;
        if (mapped==512) lighting_frame.large++;
    }
#endif
    return issued ? (mapped ? 2 : 1) : 0;
}

static int reflect_hull(IDirect3DDevice8 *dev, UINT min, UINT vertices, UINT start, UINT triangles,
                        int blended_corvette, HRESULT *hr) {
    DWORD fvf,v,op;
    if (FAILED(IDirect3DDevice8_GetVertexShader(dev,&fvf)) || fvf!=0x112 ||
        FAILED(IDirect3DDevice8_GetTextureStageState(dev,0,D3DTSS_COLOROP,&op))) return 0;
#define H_RS(k,x) (SUCCEEDED(IDirect3DDevice8_GetRenderState(dev,D3DRS_##k,&v)) && v==(x))
#define H_TS(i,k,x) (SUCCEEDED(IDirect3DDevice8_GetTextureStageState(dev,i,D3DTSS_##k,&v)) && v==(x))
    unsigned stage;
    int base_only=0;
    if (blended_corvette) {
        /* corvette_draw already verified the H2 section, depth writes and
           three maps. Keep the native blend for the base draw. */
        stage=2;
    } else if (op==D3DTOP_MODULATE && H_TS(0,COLORARG2,D3DTA_SPECULAR) && H_TS(0,COLORARG1,D3DTA_TEXTURE) &&
        H_TS(1,COLOROP,D3DTOP_MODULATE) && H_TS(1,COLORARG1,D3DTA_CURRENT) && H_TS(1,COLORARG2,D3DTA_TFACTOR) &&
        H_TS(2,COLOROP,D3DTOP_DISABLE) && H_RS(ALPHABLENDENABLE,TRUE) && H_RS(ZWRITEENABLE,FALSE) &&
        H_RS(SRCBLEND,D3DBLEND_SRCALPHA) && H_RS(DESTBLEND,D3DBLEND_ONE) && H_RS(ZFUNC,D3DCMP_LESSEQUAL)) {
        stage=0;
    } else if (op==D3DTOP_ADD && H_TS(0,COLORARG1,D3DTA_TEXTURE|D3DTA_ALPHAREPLICATE) &&
               H_TS(0,COLORARG2,D3DTA_DIFFUSE) && H_TS(1,COLOROP,D3DTOP_MODULATE) &&
               H_TS(1,COLORARG1,D3DTA_CURRENT) && H_TS(1,COLORARG2,D3DTA_TEXTURE) &&
               H_RS(ZWRITEENABLE,TRUE) && H_RS(ZFUNC,D3DCMP_LESS)) {
        if (H_TS(2,COLOROP,D3DTOP_DISABLE)) {
            base_only=1;
        } else if (!H_TS(1,RESULTARG,D3DTA_TEMP) || !H_TS(2,COLOROP,D3DTOP_MODULATE) ||
            !H_TS(2,COLORARG1,D3DTA_TEXTURE) || !H_TS(2,COLORARG2,D3DTA_SPECULAR) ||
            !H_TS(3,COLOROP,D3DTOP_ADD) || !H_TS(3,COLORARG1,D3DTA_CURRENT) || !H_TS(3,COLORARG2,D3DTA_TEMP)) return 0;
        /* BigShip's depth-writing combined pass can be alpha blended.
           Require the full equation and UV0, not a particular faction,
           texture size or diffuse compression. Exclude additive effects. */
        if (!H_RS(ALPHABLENDENABLE,FALSE) &&
            !(H_RS(ALPHABLENDENABLE,TRUE) && H_RS(SRCBLEND,D3DBLEND_SRCALPHA) &&
              H_RS(DESTBLEND,D3DBLEND_INVSRCALPHA) && H_TS(0,TEXCOORDINDEX,0) &&
              H_TS(1,TEXCOORDINDEX,0) && H_TS(2,TEXCOORDINDEX,0))) return 0;
        stage=2;
    } else return 0;
#undef H_TS
#undef H_RS
    /* ZENABLE is a D3DZBUFFERTYPE, not a BOOL. Keep the native depth mode
       on both draws. The replay supplies UV0 itself and never writes stencil. */
    DWORD z, alpha, lighting;
    if (fx_star!=fx_scene || !fx9_tile_mask() ||
        FAILED(IDirect3DDevice8_GetRenderState(dev,D3DRS_ZENABLE,&z)) ||
        (z!=D3DZB_TRUE && z!=D3DZB_USEW) ||
        FAILED(IDirect3DDevice8_GetRenderState(dev,D3DRS_ALPHATESTENABLE,&alpha)) || alpha ||
        FAILED(IDirect3DDevice8_GetRenderState(dev,D3DRS_LIGHTING,&lighting)) || !lighting) return 0;
    /* Cap the lighting input, not the finished pixels. Keep it through the
       replay so COLOR0 is consistent, then restore even on draw failure. */
    DWORD ambient=0,limited=0;
    int changed=SUCCEEDED(IDirect3DDevice8_GetRenderState(dev,D3DRS_AMBIENT,&ambient)) &&
                (limited=hull_ambient(ambient))!=ambient &&
                SUCCEEDED(IDirect3DDevice8_SetRenderState(dev,D3DRS_AMBIENT,limited));
    HullSection section={dev,min,vertices,start,triangles};
    HullVisibility visibility={0};
    int lit=(lighting_mode && !base_only && stage==2) ? light_hull(&section,&visibility) : 0;
    *hr=lit ? S_OK : issue_hull(&section);
    if (SUCCEEDED(*hr) && !base_only && reflection.intensity>0 && !(lit==2 && lighting_mode==3))
        hull_replay(dev,min,vertices,start,triangles,stage,lit?&visibility:NULL);
    if (SUCCEEDED(*hr) && stage==2 && soft_world(dev)) soft_hull(dev,issue_hull,&section);
    if (changed && FAILED(IDirect3DDevice8_SetRenderState(dev,D3DRS_AMBIENT,ambient))) {
        reflect_failed=1;
        log_line("FX hull ambient restore failed; bypass until reset\n");
    }
    return 1;
}

static void hull_replay(IDirect3DDevice8 *dev, UINT min, UINT vertices, UINT start, UINT triangles, unsigned stage,
                        const HullVisibility *visibility) {
    char msg[224];
    float sun[4]={0};
    D3DMATRIX world;
    if (visibility) {
        memcpy(sun,visibility->world_sun,sizeof(visibility->world_sun));
        sun[3]=reflection.specular;
    } else if (SUCCEEDED(IDirect3DDevice8_GetTransform(dev,D3DTS_WORLD,&world)) &&
               planet_light(dev,world.m[3],sun)>=0) sun[3]=reflection.specular;
    struct FxState *saved;
    HRESULT setup=fx9_hull_begin((IUnknown*)dev,&reflection,stage,sun,visibility,&saved);
    if (setup==S_FALSE) {
        static int missing;
        if (!missing) log_line("FX hull: gloss texture missing or unsupported\n");
        missing=1;
        return;
    }
    HRESULT draw=S_FALSE, restore=S_FALSE;
    if (SUCCEEDED(setup)) {
#ifdef HG_RENDER_TEST
        int measure=sample_test_hull && fx9_hull_sample((IUnknown*)dev,0,log_line);
#endif
        draw=g_real_DIP(dev,D3DPT_TRIANGLELIST,min,vertices,start,triangles);
        FX_RECORD(if (measure) fx9_hull_sample((IUnknown*)dev,1,log_line));
        restore=fx9_restore(saved);
    }
    if (FAILED(setup) || FAILED(draw) || FAILED(restore)) {
        snprintf(msg,sizeof(msg),"FX hull failed setup=%08lx draw=%08lx restore=%08lx; bypass until reset\n",setup,draw,restore);
        log_line(msg);
        reflect_failed=1;
    } else {
        FX_RECORD(++hull_draws);
    }
}
