/* One single-sample camera-space depth image of matched BigShip sections.
   Its own depth test finds the nearest hull without reading or resolving the
   native or MSAA Z buffer. The game's test still owns actual occlusion. */
typedef struct { float x,y,z,rhw; DWORD color; float u,v; } ParticleVertex;
typedef struct { ParticleVertex src; float pixel[3]; } SoftVertex;
_Static_assert(sizeof(ParticleVertex)==28 && sizeof(SoftVertex)==40,"particle FVF");
static struct {
    Target image;
    IDirect3DSurface9 *depth,*rt,*ds;
    IDirect3DDevice9 *device;
    IDirect3DPixelShader9 *capture,*quad,*world;
    D3DMATRIX view,proj;
    SoftVertex *scratch;
    UINT capacity;
    DWORD restore_fvf;
} soft;

void fx9_soft_clear(void) {
    DROP(soft.rt); DROP(soft.ds); DROP(soft.device);
}
static void soft_reset(void) {
    fx9_soft_clear();
    discard(&soft.image); DROP(soft.depth);
    DROP(soft.capture); DROP(soft.quad); DROP(soft.world);
    free(soft.scratch); soft.scratch=NULL; soft.capacity=0;
}

static int soft_camera(IDirect3DDevice9 *d,D3DVIEWPORT9 *vp,D3DMATRIX *view,D3DMATRIX *proj) {
    return SUCCEEDED(IDirect3DDevice9_GetViewport(d,vp)) && !vp->X && !vp->Y &&
        vp->MinZ==0 && vp->MaxZ==1 && SUCCEEDED(IDirect3DDevice9_GetTransform(d,D3DTS_VIEW,view)) &&
        SUCCEEDED(IDirect3DDevice9_GetTransform(d,D3DTS_PROJECTION,proj)) &&
        proj->_34==1 && !proj->_44 && proj->_43<0 && !proj->_14 && !proj->_24;
}
static int soft_match(IDirect3DDevice9 *d,IDirect3DSurface9 *rt,IDirect3DSurface9 *ds,
                      const D3DVIEWPORT9 *vp,const D3DMATRIX *view,const D3DMATRIX *proj) {
    return soft.device==d && soft.rt==rt && soft.ds==ds && soft.image.w==vp->Width &&
           soft.image.h==vp->Height && !memcmp(&soft.view,view,sizeof(*view)) &&
           !memcmp(&soft.proj,proj,sizeof(*proj));
}

HRESULT fx9_soft_depth(IUnknown *wrapper,HullDraw draw,void *context) {
    IDirect3DDevice9 *d=NULL;
    IDirect3DSurface9 *rt=NULL,*ds=NULL;
    IDirect3DStateBlock9 *saved=NULL;
    D3DVIEWPORT9 vp;
    D3DMATRIX view,proj;
    const char *failure=NULL;
    HRESULT hr=S_FALSE;
    int fresh=0;
    TRY(IUnknown_QueryInterface(wrapper,&IID_IDirect3DDevice9,(void**)&d));
    if (!d || (IUnknown*)d==wrapper || !soft_camera(d,&vp,&view,&proj) ||
        FAILED(IDirect3DDevice9_GetRenderTarget(d,0,&rt)) || !rt ||
        FAILED(IDirect3DDevice9_GetDepthStencilSurface(d,&ds)) || !ds) { hr=S_FALSE; goto done; }
    fresh=!soft_match(d,rt,ds,&vp,&view,&proj);
    if (fresh) {
        D3DSURFACE_DESC desc;
        if (!can_capture(d,rt,ds) || FAILED(IDirect3DSurface9_GetDesc(rt,&desc)) ||
            desc.Width!=vp.Width || desc.Height!=vp.Height) { hr=S_FALSE; goto done; }
        fx9_soft_clear();
        if (soft.image.w!=vp.Width || soft.image.h!=vp.Height) soft_reset();
        if (!soft.image.surface) {
            TRY(make_target(d,&soft.image,vp.Width,vp.Height,D3DFMT_R32F));
            TRY(IDirect3DDevice9_CreateDepthStencilSurface(d,vp.Width,vp.Height,D3DFMT_D24S8,
                D3DMULTISAMPLE_NONE,0,FALSE,&soft.depth,NULL));
            TRY(IDirect3DDevice9_CreatePixelShader(d,ps_softDepth,&soft.capture));
        }
    }
    TRY(hull_snapshot(d,&saved));
    TRY(IDirect3DDevice9_SetDepthStencilSurface(d,NULL));
    TRY(IDirect3DDevice9_SetRenderTarget(d,0,soft.image.surface));
    TRY(IDirect3DDevice9_SetDepthStencilSurface(d,soft.depth));
    STATE(SCISSORTESTENABLE,FALSE);
    if (fresh) TRY(IDirect3DDevice9_Clear(d,0,NULL,D3DCLEAR_TARGET|D3DCLEAR_ZBUFFER,0,1,0));
    STATE(ZENABLE,D3DZB_TRUE); STATE(ZWRITEENABLE,TRUE); STATE(ZFUNC,D3DCMP_LESSEQUAL);
    STATE(FOGENABLE,FALSE); STATE(ALPHABLENDENABLE,FALSE); STATE(STENCILENABLE,FALSE);
    STATE(SRGBWRITEENABLE,FALSE); STATE(DITHERENABLE,FALSE); STATE(COLORWRITEENABLE,15);
    STATE(SLOPESCALEDEPTHBIAS,0); STATE(DEPTHBIAS,0);
    TRY(light_inputs(d));
    TRY(IDirect3DDevice9_SetPixelShader(d,soft.capture));
    TRY(draw(context));
done:
    (void)failure;
    if (saved) {
        HRESULT a=IDirect3DDevice9_SetDepthStencilSurface(d,NULL);
        HRESULT b=IDirect3DDevice9_SetRenderTarget(d,0,rt);
        HRESULT c=IDirect3DDevice9_SetDepthStencilSurface(d,ds);
        HRESULT e=IDirect3DStateBlock9_Apply(saved);
        HRESULT f=IDirect3DDevice9_SetViewport(d,&vp);
        if (FAILED(a)||FAILED(b)||FAILED(c)||FAILED(e)||FAILED(f)) hr=E_FAIL;
    }
    if (hr==S_OK && fresh) {
        soft.device=d; d=NULL; soft.rt=rt; rt=NULL; soft.ds=ds; ds=NULL;
        soft.view=view; soft.proj=proj;
    }
    DROP(saved); DROP(rt); DROP(ds); DROP(d);
    if (FAILED(hr)) soft_reset();
    return hr;
}

/* The stock Particle* and AdditiveLineTexture passes use modulated
   texture/vertex color. Reject cutouts, flares, overlays and custom stages. */
static int soft_material(IDirect3DDevice9 *d,float *params) {
    DWORD v,src,dst,alpha;
#define RS(k,x) (SUCCEEDED(IDirect3DDevice9_GetRenderState(d,D3DRS_##k,&v)) && v==(x))
#define TS(i,k,x) (SUCCEEDED(IDirect3DDevice9_GetTextureStageState(d,i,D3DTSS_##k,&v)) && v==(x))
    if (!RS(ALPHABLENDENABLE,TRUE) || !RS(ZWRITEENABLE,FALSE) || !RS(BLENDOP,D3DBLENDOP_ADD) ||
        !(RS(ZENABLE,D3DZB_TRUE) || RS(ZENABLE,D3DZB_USEW)) || !(RS(ZFUNC,D3DCMP_LESS) || RS(ZFUNC,D3DCMP_LESSEQUAL)) ||
        !RS(LIGHTING,FALSE) || !RS(FOGENABLE,FALSE) || !TS(0,TEXCOORDINDEX,0) || !TS(0,TEXTURETRANSFORMFLAGS,0) ||
        !TS(0,COLOROP,D3DTOP_MODULATE) || !((TS(0,COLORARG1,D3DTA_TEXTURE) && TS(0,COLORARG2,D3DTA_DIFFUSE)) ||
            (TS(0,COLORARG2,D3DTA_TEXTURE) && TS(0,COLORARG1,D3DTA_DIFFUSE))) ||
        FAILED(IDirect3DDevice9_GetRenderState(d,D3DRS_SRCBLEND,&src)) ||
        FAILED(IDirect3DDevice9_GetRenderState(d,D3DRS_DESTBLEND,&dst)) ||
        FAILED(IDirect3DDevice9_GetRenderState(d,D3DRS_ALPHATESTENABLE,&alpha))) return 0;
    if ((src!=D3DBLEND_SRCALPHA && src!=D3DBLEND_ONE) || (dst!=D3DBLEND_ONE && dst!=D3DBLEND_INVSRCALPHA)) return 0;
    if (alpha && !(RS(ALPHAREF,0) && RS(ALPHAFUNC,D3DCMP_GREATER))) return 0;
    int second=!TS(1,COLOROP,D3DTOP_DISABLE);
    if (second && !(TS(1,COLOROP,D3DTOP_MODULATE) && TS(1,COLORARG1,D3DTA_CURRENT) &&
        TS(1,COLORARG2,D3DTA_DIFFUSE|D3DTA_ALPHAREPLICATE) && TS(1,ALPHAOP,D3DTOP_SELECTARG1) &&
        TS(1,ALPHAARG1,D3DTA_CURRENT) && TS(2,COLOROP,D3DTOP_DISABLE))) return 0;
    int tex_alpha=TS(0,ALPHAOP,D3DTOP_SELECTARG1) && TS(0,ALPHAARG1,D3DTA_TEXTURE);
    if (tex_alpha && (second || src!=D3DBLEND_ONE || dst!=D3DBLEND_ONE)) return 0;
    if (!tex_alpha) {
        DWORD a,b;
        if (!TS(0,ALPHAOP,D3DTOP_MODULATE) || FAILED(IDirect3DDevice9_GetTextureStageState(d,0,D3DTSS_ALPHAARG1,&a)) ||
            FAILED(IDirect3DDevice9_GetTextureStageState(d,0,D3DTSS_ALPHAARG2,&b))) return 0;
        a&=~D3DTA_ALPHAREPLICATE; b&=~D3DTA_ALPHAREPLICATE;
        if (!((a==D3DTA_TEXTURE && b==D3DTA_DIFFUSE) || (b==D3DTA_TEXTURE && a==D3DTA_DIFFUSE))) return 0;
    }
    params[1]=src==D3DBLEND_ONE; params[2]=second; params[3]=tex_alpha;
    return 1;
#undef TS
#undef RS
}

HRESULT fx9_soft_end(struct FxState *state) {
    HRESULT hr=fx9_restore(state);
    if (soft.restore_fvf && FAILED(IDirect3DDevice9_SetFVF(soft.device,soft.restore_fvf))) hr=E_FAIL;
    soft.restore_fvf=0;
    return hr;
}

HRESULT fx9_soft_begin(IUnknown *wrapper,float distance,const void *vertices,UINT count,
                       const void **expanded,UINT *stride,struct FxState **state) {
    IDirect3DDevice9 *d=NULL;
    IDirect3DSurface9 *rt=NULL,*ds=NULL;
    IDirect3DBaseTexture9 *sprite=NULL;
    IDirect3DPixelShader9 *existing=NULL;
    IDirect3DStateBlock9 *saved=NULL;
    D3DVIEWPORT9 vp;
    D3DMATRIX view,proj;
    DWORD fvf;
    const char *failure=NULL;
    HRESULT hr=S_FALSE;
    *state=NULL;
    if (!soft.device || !(distance>0)) return S_FALSE;
    float params[8]={1.f/distance};
    TRY(IUnknown_QueryInterface(wrapper,&IID_IDirect3DDevice9,(void**)&d));
    if (d!=soft.device || FAILED(IDirect3DDevice9_GetFVF(d,&fvf)) || fvf!=(vertices?0x144:0x142) ||
        !soft_material(d,params) || FAILED(IDirect3DDevice9_GetPixelShader(d,&existing)) || existing ||
        FAILED(IDirect3DDevice9_GetTexture(d,0,&sprite)) || !sprite || IDirect3DBaseTexture9_GetType(sprite)!=D3DRTYPE_TEXTURE ||
        !soft_camera(d,&vp,&view,&proj) || FAILED(IDirect3DDevice9_GetRenderTarget(d,0,&rt)) ||
        FAILED(IDirect3DDevice9_GetDepthStencilSurface(d,&ds)) || !soft_match(d,rt,ds,&vp,&view,&proj)) {
        hr=S_FALSE; goto done;
    }
    if (vertices) {
        if (!count || count>65536 || !expanded || !stride) { hr=S_FALSE; goto done; }
        if (count>soft.capacity) {
            UINT n=max(count,1024u);
            SoftVertex *p=realloc(soft.scratch,n*sizeof(*p));
            if (!p) { hr=E_OUTOFMEMORY; goto done; }
            soft.scratch=p; soft.capacity=n;
        }
        for (UINT j=0;j<count;j++) {
            SoftVertex *v=&soft.scratch[j];
            memcpy(&v->src,(const BYTE*)vertices+j*sizeof(v->src),sizeof(v->src));
            float rhw=v->src.rhw;
            if (!(rhw>1.e-10f && rhw<=1 && v->src.z>0 && v->src.z<=1) ||
                !isfinite(v->src.x) || !isfinite(v->src.y) ||
                fabsf(proj._33+proj._43*rhw-v->src.z)>.0001f) { hr=S_FALSE; goto done; }
            /* XYZRHW is perspective-corrected by the rasterizer. Preweight
               the screen coordinates so the shader can divide out W. */
            float w=1/rhw;
            v->pixel[0]=(v->src.x+.5f)*w/vp.Width;
            v->pixel[1]=(v->src.y+.5f)*w/vp.Height;
            v->pixel[2]=w;
        }
        if (!soft.quad) TRY(IDirect3DDevice9_CreatePixelShader(d,ps_softQuad,&soft.quad));
    } else {
        if (!soft.world) TRY(IDirect3DDevice9_CreatePixelShader(d,ps_softWorld,&soft.world));
        params[4]=.5f*proj._11; params[5]=-.5f*proj._22;
        params[6]=.5f*(1+proj._31+1.f/vp.Width); params[7]=.5f*(1-proj._32+1.f/vp.Height);
    }
    TRY(hull_snapshot(d,&saved));
    if (vertices) {
        soft.restore_fvf=fvf;
        TRY(IDirect3DDevice9_SetFVF(d,0x244|D3DFVF_TEXCOORDSIZE3(1)));
        TRY(IDirect3DDevice9_SetTextureStageState(d,1,D3DTSS_TEXCOORDINDEX,1));
        TRY(IDirect3DDevice9_SetTextureStageState(d,1,D3DTSS_TEXTURETRANSFORMFLAGS,D3DTTFF_DISABLE));
    } else {
        D3DMATRIX identity={.m={{1,0,0,0},{0,1,0,0},{0,0,1,0},{0,0,0,1}}};
        TRY(IDirect3DDevice9_SetTransform(d,D3DTS_TEXTURE1,&identity));
        TRY(IDirect3DDevice9_SetTextureStageState(d,1,D3DTSS_TEXCOORDINDEX,D3DTSS_TCI_CAMERASPACEPOSITION));
        TRY(IDirect3DDevice9_SetTextureStageState(d,1,D3DTSS_TEXTURETRANSFORMFLAGS,D3DTTFF_COUNT3));
    }
    int i=1;
    BIND(i,soft.image.tex);
    SAMPLE(ADDRESSU,D3DTADDRESS_CLAMP); SAMPLE(ADDRESSV,D3DTADDRESS_CLAMP);
    SAMPLE(MAGFILTER,D3DTEXF_POINT); SAMPLE(MINFILTER,D3DTEXF_POINT);
    SAMPLE(MIPFILTER,D3DTEXF_NONE); SAMPLE(SRGBTEXTURE,FALSE); SAMPLE(MAXMIPLEVEL,0);
    TRY(IDirect3DDevice9_SetPixelShader(d,vertices?soft.quad:soft.world));
    TRY(IDirect3DDevice9_SetPixelShaderConstantF(d,0,params,2));
    if (vertices) { *expanded=soft.scratch; *stride=sizeof(SoftVertex); }
    *state=(struct FxState*)saved; saved=NULL;
done:
    (void)failure;
    if (saved) fx9_soft_end((struct FxState*)saved);
    DROP(existing); DROP(sprite); DROP(ds); DROP(rt); DROP(d);
    return hr;
}
