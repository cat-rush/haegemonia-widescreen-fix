/* Section-local normal and linear depth maps. No cross-draw geometry. */
typedef struct { float source[4],color[4],falloff[4]; } ExtraLight;
typedef struct {
    float sun[4], direct[4], ambient[4], center[4], x[4], y[4], depth[4], emission[4];
    ExtraLight extra[2];
} LightParams;
_Static_assert(sizeof(LightParams)==14*16,"PS c0..c13");

static float dot3(const float *a,const float *b) {
    return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];
}
static void cross3(float *out,const float *a,const float *b) {
    for (int i=0;i<3;i++) out[i]=a[(i+1)%3]*b[(i+2)%3]-a[(i+2)%3]*b[(i+1)%3];
}
static int unit3(float *v) {
    float len=sqrtf(dot3(v,v));
    if (!(len>0 && isfinite(len))) return 0;
    for (int i=0;i<3;i++) v[i]/=len;
    return 1;
}

static void to_eye(float *out,const float *world,const D3DMATRIX *view,int point) {
    for (int i=0;i<3;i++) {
        double x=point ? view->m[3][i] : 0;
        for (int j=0;j<3;j++) x+=(double)world[j]*view->m[j][i];
        out[i]=(float)x;
    }
    out[3]=(float)point;
}

/* Select by incident power at the section, then evaluate direction, range
   and attenuation per fragment. Do not invent lights for unlit sprites. */
static unsigned more_lights(IDirect3DDevice9 *d,LightParams *p,const D3DMATRIX *v,
                            const D3DMATERIAL9 *mat,unsigned mask) {
    float score[2]={0};
    for (unsigned i=0;i<8;i++) {
        D3DLIGHT9 l;
        if (!(mask&(1u<<i)) || FAILED(IDirect3DDevice9_GetLight(d,i,&l))) continue;
        ExtraLight a={0};
        float factor=1;
        if (l.Type==D3DLIGHT_POINT) {
            to_eye(a.source,&l.Position.x,v,1);
            float delta[3];
            for (int k=0;k<3;k++) delta[k]=a.source[k]-p->center[k];
            float dist=sqrtf(dot3(delta,delta));
            float radius=p->center[3]>0 ? .5f/p->center[3] : 0;
            if (!(dist<l.Range+radius)) continue;
            float denom=l.Attenuation0+dist*(l.Attenuation1+dist*l.Attenuation2);
            if (!(denom>0 && isfinite(denom))) continue;
            factor=1/denom;
            a.falloff[0]=l.Attenuation0; a.falloff[1]=l.Attenuation1;
            a.falloff[2]=l.Attenuation2; a.falloff[3]=l.Range;
        } else if (l.Type==D3DLIGHT_DIRECTIONAL) {
            float dir[]={-l.Direction.x,-l.Direction.y,-l.Direction.z};
            to_eye(a.source,dir,v,0);
            if (!unit3(a.source)) continue;
            a.falloff[0]=1; a.falloff[3]=2;
        } else continue;
        a.color[0]=l.Diffuse.r*mat->Diffuse.r;
        a.color[1]=l.Diffuse.g*mat->Diffuse.g;
        a.color[2]=l.Diffuse.b*mat->Diffuse.b;
        float weight=factor*(a.color[0]+a.color[1]+a.color[2]);
        if (!(weight>score[1] && isfinite(weight))) continue;
        int k=weight>score[0]?0:1;
        if (!k) { score[1]=score[0]; p->extra[1]=p->extra[0]; }
        score[k]=weight; p->extra[k]=a;
    }
    return (score[0]>0)+(score[1]>0);
}

static HRESULT light_resources(IDirect3DDevice9 *d,LightMaps *maps,UINT side,int multi,unsigned effects) {
    HRESULT hr=S_OK;
    const char *failure=NULL;
    if (!light_capture) TRY(IDirect3DDevice9_CreatePixelShader(d,ps_lightCapture,&light_capture));
    static const DWORD *const shaders[LIGHT_BOTH+1][2]={
        [LIGHT_SHADOW]={ps_lightShadowSingle,ps_lightShadow},
        [LIGHT_AO]={ps_lightAOSingle,ps_lightAO},
        [LIGHT_BOTH]={ps_lightLocalSingle,ps_lightLocal}
    };
    if (!light_local[effects][multi])
        TRY(IDirect3DDevice9_CreatePixelShader(d,shaders[effects][multi],&light_local[effects][multi]));
    for (int i=0;i<2;i++) if ((effects&(1u<<i)) && !maps->map[i].surface)
        TRY(make_target(d,&maps->map[i],side,side,D3DFMT_A16B16G16R16F));
    if (!maps->depth) TRY(IDirect3DDevice9_CreateDepthStencilSurface(d,side,side,
                             D3DFMT_D16,D3DMULTISAMPLE_NONE,0,TRUE,&maps->depth,NULL));
done:
    (void)failure;
    return hr;
}

/* Projection only: FFP still supplies identical eye-space positions for
   capture and shading. The third column stores linear section-relative Z. */
static HRESULT capture_section(IDirect3DDevice9 *d,LightParams *p,LightMaps *maps,unsigned effects,HullDraw draw,void *context) {
    HRESULT hr;
    const char *failure=NULL;
    TRY(IDirect3DDevice9_SetPixelShader(d,light_capture));
    STATE(ZENABLE,D3DZB_TRUE); STATE(ZFUNC,D3DCMP_LESS); STATE(ZWRITEENABLE,TRUE);
    STATE(STENCILENABLE,FALSE); STATE(CULLMODE,D3DCULL_NONE); STATE(COLORWRITEENABLE,15);
    STATE(DEPTHBIAS,0); STATE(SLOPESCALEDEPTHBIAS,0); STATE(SCISSORTESTENABLE,FALSE);
    STATE(FOGENABLE,FALSE); STATE(SRGBWRITEENABLE,FALSE); STATE(DITHERENABLE,FALSE);
    STATE(CLIPPLANEENABLE,0);
    TRY(IDirect3DDevice9_SetDepthStencilSurface(d,NULL));
    for (int i=0;i<2;i++) {
        if (!(effects&(1u<<i))) continue;
        D3DMATRIX m={0};
        for (int j=0;j<3;j++) {
            m.m[j][0]=(i ? j==0 : p->x[j])*2*p->center[3];
            m.m[j][1]=(i ? j==1 : p->y[j])*2*p->center[3];
            p->depth[j]=i ? j==2 : -p->sun[j];
            m.m[j][2]=p->depth[j]*p->center[3];
        }
        m._43=.5f; m._44=1;
        for (int j=0;j<3;j++) for (int k=0;k<3;k++) m.m[3][k]-=m.m[j][k]*p->center[j];
        TRY(IDirect3DDevice9_SetTransform(d,D3DTS_PROJECTION,&m));
        TRY(IDirect3DDevice9_SetPixelShaderConstantF(d,0,(const float*)p,8));
        TRY(IDirect3DDevice9_SetRenderTarget(d,0,maps->map[i].surface));
        TRY(IDirect3DDevice9_SetDepthStencilSurface(d,maps->depth));
        TRY(IDirect3DDevice9_Clear(d,0,NULL,D3DCLEAR_TARGET|D3DCLEAR_ZBUFFER,0xff000000,1,0));
        TRY(draw(context));
    }
done:
    (void)failure;
    return hr;
}

static HRESULT light_inputs(IDirect3DDevice9 *d) {
    const D3DMATRIX identity={.m={{1,0,0,0},{0,1,0,0},{0,0,1,0},{0,0,0,1}}};
    HRESULT hr;
    const char *failure=NULL;
    for (int i=1;i<=2;i++) {
        TRY(IDirect3DDevice9_SetTransform(d,D3DTS_TEXTURE0+i,&identity));
        TRY(IDirect3DDevice9_SetTextureStageState(d,i,D3DTSS_TEXCOORDINDEX,
                          i==1?D3DTSS_TCI_CAMERASPACENORMAL:D3DTSS_TCI_CAMERASPACEPOSITION));
        TRY(IDirect3DDevice9_SetTextureStageState(d,i,D3DTSS_TEXTURETRANSFORMFLAGS,D3DTTFF_COUNT3));
    }
    STATE(NORMALIZENORMALS,TRUE);
done:
    (void)failure;
    return hr;
}

/* Do not unbind a discardable depth surface mid-scene. Require the actual
   swap-chain backbuffer and a single, non-MSAA target for the local passes. */
static int can_capture(IDirect3DDevice9 *d,IDirect3DSurface9 *rt,IDirect3DSurface9 *depth) {
    /* Our world depth is non-discardable and was validated at scene start. */
    if (ms.device==d && rt==ms.color && depth==ms.depth) return 1;
    IDirect3DSwapChain9 *chain=NULL;
    IDirect3DSurface9 *back=NULL,*extra=NULL;
    D3DPRESENT_PARAMETERS pp;
    D3DSURFACE_DESC ds;
    D3DCAPS9 caps;
    int ok=SUCCEEDED(IDirect3DDevice9_GetDeviceCaps(d,&caps)) &&
        SUCCEEDED(IDirect3DDevice9_GetSwapChain(d,0,&chain)) &&
        SUCCEEDED(IDirect3DSwapChain9_GetPresentParameters(chain,&pp)) &&
        pp.EnableAutoDepthStencil && !(pp.Flags&D3DPRESENTFLAG_DISCARD_DEPTHSTENCIL) &&
        pp.MultiSampleType==D3DMULTISAMPLE_NONE && SUCCEEDED(IDirect3DSurface9_GetDesc(depth,&ds)) &&
        ds.Format==pp.AutoDepthStencilFormat && ds.Width==pp.BackBufferWidth && ds.Height==pp.BackBufferHeight &&
        SUCCEEDED(IDirect3DSwapChain9_GetBackBuffer(chain,0,D3DBACKBUFFER_TYPE_MONO,&back)) && back==rt;
    for (UINT i=1;ok && i<caps.NumSimultaneousRTs;i++) {
        HRESULT hr=IDirect3DDevice9_GetRenderTarget(d,i,&extra);
        ok=!extra && (hr==D3DERR_NOTFOUND || SUCCEEDED(hr));
        DROP(extra);
    }
    DROP(back); DROP(chain);
    return ok;
}

/* Eye-space sphere, including pivot offset and nonuniform scaling. The
   largest absolute row sum of A*A^T bounds squared stretch, and is exact
   for orthogonal axes. Keep the sphere inside the shader's .43 fade. */
static float fit_section(LightParams *p,const HullBounds *bounds,const D3DMATRIX *w,
                         const D3DMATRIX *v,const D3DMATRIX *proj,const D3DVIEWPORT9 *vp) {
    float axis[3][3]={0};
    double world[3];
    if (!bounds || proj->_44!=0 || !proj->_34) return 0;
    for (int i=0;i<3;i++) {
        world[i]=w->m[3][i];
        for (int j=0;j<3;j++) {
            world[i]+=(double)bounds->center[j]*w->m[j][i];
            for (int k=0;k<3;k++) axis[i][j]+=w->m[i][k]*v->m[k][j];
        }
    }
    float stretch2=0;
    for (int i=0;i<3;i++) {
        double center=v->m[3][i];
        float row=0;
        for (int j=0;j<3;j++) {
            center+=world[j]*v->m[j][i];
            row+=fabsf(dot3(axis[i],axis[j]));
        }
        p->center[i]=(float)center;
        if (!isfinite(p->center[i]) || !isfinite(row)) return 0;
        stretch2=fmaxf(stretch2,row);
    }
    float radius=bounds->radius*sqrtf(stretch2)*1.17f;
    float depth=p->center[2]*proj->_34;
    if (!(radius>0 && isfinite(radius) && depth>0)) return 0;
    p->center[3]=.5f/radius;
    return radius*fabsf(proj->_22)*vp->Height*.5f/depth;
}

static void hull_visibility(HullVisibility *out,const LightParams *p,UINT side) {
    out->side=side;
    memcpy(out->constants[0],p->sun,16);
    out->constants[0][3]=side ? p->ambient[3] : 0;
    memcpy(out->constants[1],p->center,16);
    memcpy(out->constants[2],p->x,16);
    memcpy(out->constants[3],p->y,16);
}

HRESULT fx9_light_hull(IUnknown *wrapper, unsigned mode, unsigned effects, const HullBounds *bounds, const float sun[3], unsigned slot,
                       unsigned enabled_mask,unsigned *extra_lights,HullVisibility *visibility,
                       HullDraw draw, void *context, int *issued, int *mapped,
                       void (*log)(const char *)) {
    IDirect3DDevice9 *d=NULL;
    IDirect3DStateBlock9 *saved=NULL;
    IDirect3DSurface9 *rt=NULL,*depth=NULL;
    IDirect3DBaseTexture9 *tex[3]={0};
    IDirect3DPixelShader9 *existing=NULL;
    D3DMATRIX w,v,proj;
    D3DVIEWPORT9 vp;
    D3DLIGHT9 light;
    D3DMATERIAL9 mat;
    DWORD ambient,factor,value;
    LightParams p={0};
    HRESULT hr=S_FALSE;
    const char *failure=NULL;
    *issued=*mapped=0;
    TRY(IUnknown_QueryInterface(wrapper,&IID_IDirect3DDevice9,(void**)&d));
    if (!d || (IUnknown*)d==wrapper) { hr=E_NOINTERFACE; goto done; }
#define REQUIRE(x) do { if (!(x)) { hr=S_FALSE; goto done; } } while (0)
    TRY(IDirect3DDevice9_GetPixelShader(d,&existing));
    REQUIRE(!existing);
    for (int i=0;i<3;i++) {
        TRY(IDirect3DDevice9_GetTexture(d,i,&tex[i]));
        REQUIRE(tex[i] && IDirect3DBaseTexture9_GetType(tex[i])==D3DRTYPE_TEXTURE);
        TRY(IDirect3DDevice9_GetTextureStageState(d,i,D3DTSS_TEXCOORDINDEX,&value));
        REQUIRE(!value);
        TRY(IDirect3DDevice9_GetTextureStageState(d,i,D3DTSS_TEXTURETRANSFORMFLAGS,&value));
        REQUIRE(!value);
    }
    REQUIRE(tex[0]==tex[1]);
    TRY(IDirect3DDevice9_GetTransform(d,D3DTS_WORLD,&w));
    TRY(IDirect3DDevice9_GetTransform(d,D3DTS_VIEW,&v));
    TRY(IDirect3DDevice9_GetTransform(d,D3DTS_PROJECTION,&proj));
    TRY(IDirect3DDevice9_GetViewport(d,&vp));
    TRY(IDirect3DDevice9_GetMaterial(d,&mat));
    TRY(IDirect3DDevice9_GetLight(d,slot,&light));
    TRY(IDirect3DDevice9_GetRenderState(d,D3DRS_AMBIENT,&ambient));
    TRY(IDirect3DDevice9_GetRenderState(d,D3DRS_TEXTUREFACTOR,&factor));
    float attenuation=1;
    if (light.Type==D3DLIGHT_POINT) {
        float delta[]={light.Position.x-w._41,light.Position.y-w._42,light.Position.z-w._43};
        float distance=sqrtf(dot3(delta,delta));
        float denom=light.Attenuation0+distance*(light.Attenuation1+distance*light.Attenuation2);
        REQUIRE(denom>0 && isfinite(denom));
        attenuation=1/denom;
    } else REQUIRE(light.Type==D3DLIGHT_DIRECTIONAL);
    for (int i=0;i<3;i++) {
        for (int j=0;j<3;j++) p.sun[i]+=sun[j]*v.m[j][i];
        p.direct[i]=(&light.Diffuse.r)[i]*(&mat.Diffuse.r)[i]*attenuation;
        p.ambient[i]=(&mat.Ambient.r)[i]*((ambient>>(16-i*8)&255)/255.f+(&light.Ambient.r)[i]*attenuation);
        p.emission[i]=(&mat.Emissive.r)[i];
    }
    REQUIRE(unit3(p.sun) && dot3(p.direct,p.direct)>0);
    p.direct[3]=(factor>>24)/255.f;
    TRY(hull_snapshot(d,&saved));
    TRY(light_inputs(d));
    to_eye(p.center,w.m[3],&v,1);
    p.center[3]=0;
    float pixels=fit_section(&p,bounds,&w,&v,&proj,&vp);
    unsigned others=enabled_mask&~(1u<<slot);
    unsigned extra=others ? more_lights(d,&p,&v,&mat,others) : 0;
    if (extra_lights) *extra_lights+=extra;
    int multi=extra!=0;
    if (!light_forward[multi]) TRY(IDirect3DDevice9_CreatePixelShader(d,multi?ps_lightForward:ps_lightForwardSingle,&light_forward[multi]));
    if (mode>=2 && effects && effects<=LIGHT_BOTH && !maps_failed && pixels>32 && isfinite(pixels) &&
        SUCCEEDED(IDirect3DDevice9_GetRenderTarget(d,0,&rt)) &&
        SUCCEEDED(IDirect3DDevice9_GetDepthStencilSurface(d,&depth)) && can_capture(d,rt,depth)) {
        float up[3]={0,1,0};
        if (fabsf(p.sun[1])>.95f) { up[0]=1; up[1]=0; }
        cross3(p.x,p.sun,up); unit3(p.x); cross3(p.y,p.x,p.sun);
        unsigned tier=pixels<96 ? 0 : pixels<384 ? 1 : 2;
        UINT side=128u<<tier;
        LightMaps *maps=&light_tiers[tier];
        p.x[3]=1.f/side;
        p.ambient[3]=fminf(1,(pixels-32)/48);
#ifdef HG_RENDER_TEST
        p.sun[3]=mode==3;
#endif
        HRESULT capture=light_resources(d,maps,side,multi,effects);
        if (SUCCEEDED(capture)) {
            capture=capture_section(d,&p,maps,effects,draw,context);
            /* State blocks do not restore targets. Always attempt every restore. */
            HRESULT a=IDirect3DDevice9_SetDepthStencilSurface(d,NULL);
            HRESULT b=IDirect3DDevice9_SetRenderTarget(d,0,rt);
            HRESULT c=IDirect3DDevice9_SetDepthStencilSurface(d,depth);
            HRESULT e=IDirect3DStateBlock9_Apply(saved);
            HRESULT f=IDirect3DDevice9_SetViewport(d,&vp);
            TRY(a); TRY(b); TRY(c); TRY(e); TRY(f);
            TRY(light_inputs(d));
        }
        if (SUCCEEDED(capture)) {
            for (int i=3;i<=4;i++) {
                if (!(effects&(1u<<(i-3)))) continue;
                BIND(i,maps->map[i-3].tex);
                SAMPLE(MAGFILTER,D3DTEXF_POINT); SAMPLE(MINFILTER,D3DTEXF_POINT);
                SAMPLE(MIPFILTER,D3DTEXF_NONE); SAMPLE(SRGBTEXTURE,FALSE);
                SAMPLE(ADDRESSU,D3DTADDRESS_CLAMP); SAMPLE(ADDRESSV,D3DTADDRESS_CLAMP);
            }
            *mapped=side;
        } else {
            maps_failed=1;
            char msg[128];
            snprintf(msg,sizeof(msg),"Lighting maps failed %08lx; forward until reset\n",capture);
            log(msg);
        }
    }
    TRY(IDirect3DDevice9_SetPixelShader(d,*mapped ? light_local[effects][multi] : light_forward[multi]));
    TRY(IDirect3DDevice9_SetPixelShaderConstantF(d,0,(const float*)&p,multi?14:8));
    hr=draw(context);
    *issued=SUCCEEDED(hr);
    /* The reflection pass can reuse only a shadow captured for this hull. */
    if (*issued) hull_visibility(visibility,&p,(effects&LIGHT_SHADOW) ? *mapped : 0);
done:
#undef REQUIRE
    (void)failure;
    if (saved) {
        HRESULT restore=IDirect3DStateBlock9_Apply(saved);
        if (FAILED(restore)) hr=restore;
    }
    DROP(saved); DROP(rt); DROP(depth); DROP(existing);
    for (int i=0;i<3;i++) DROP(tex[i]);
    DROP(d);
    return hr;
}
