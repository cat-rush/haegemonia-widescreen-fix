/* The Steam flare pass locks the swap-chain backbuffer. Keep the private
   depth intact after resolve for the selection lines later in this frame. */
static struct {
    Target seed;
    IDirect3DPixelShader9 *copy;
    IDirect3DSurface9 *color,*depth;
    int samples,requested,failed,reported;
    /* Held only while the world is being drawn. */
    IDirect3DDevice9 *device;
    IDirect3DSurface9 *back,*original_depth;
    DWORD enabled,mask;
} ms;
static int can_capture(IDirect3DDevice9*,IDirect3DSurface9*,IDirect3DSurface9*);

static void msaa_targets(void) {
    discard(&ms.seed);
    DROP(ms.copy); DROP(ms.color); DROP(ms.depth);
    ms.samples=ms.requested=ms.reported=0;
}

/* Restoring RT0 changes viewport and scissor. Preserve the values in
   effect at the end of the world, not those at its beginning. */
static HRESULT msaa_restore(IDirect3DDevice9 *d,IDirect3DSurface9 *rt,IDirect3DSurface9 *ds,
                            D3DVIEWPORT9 *vp,RECT *rect) {
    HRESULT a=IDirect3DDevice9_SetDepthStencilSurface(d,NULL);
    HRESULT b=IDirect3DDevice9_SetRenderTarget(d,0,rt);
    HRESULT c=IDirect3DDevice9_SetDepthStencilSurface(d,ds);
    HRESULT e=IDirect3DDevice9_SetViewport(d,vp);
    HRESULT f=IDirect3DDevice9_SetScissorRect(d,rect);
    HRESULT g=IDirect3DDevice9_SetRenderState(d,D3DRS_MULTISAMPLEANTIALIAS,ms.enabled);
    HRESULT h=IDirect3DDevice9_SetRenderState(d,D3DRS_MULTISAMPLEMASK,ms.mask);
    return FAILED(a)||FAILED(b)||FAILED(c)||FAILED(e)||FAILED(f)||FAILED(g)||FAILED(h) ? E_FAIL : S_OK;
}

int fx9_msaa_end(void (*log)(const char *)) {
    IDirect3DDevice9 *d=ms.device;
    if (!d) return 0;
    D3DVIEWPORT9 vp={0,0,ms.seed.w,ms.seed.h,0,1};
    RECT rect={0,0,ms.seed.w,ms.seed.h};
    IDirect3DDevice9_GetViewport(d,&vp);
    IDirect3DDevice9_GetScissorRect(d,&rect);
    HRESULT restore=msaa_restore(d,ms.back,ms.original_depth,&vp,&rect);
    HRESULT hr=IDirect3DDevice9_StretchRect(d,ms.color,NULL,ms.back,NULL,D3DTEXF_NONE);
    DROP(ms.original_depth); DROP(ms.back); DROP(ms.device);
    if (FAILED(hr) || FAILED(restore)) {
        if (log) log("FX MSAA resolve or restore failed; AA off until reset\n");
        ms.failed=1;
        return 0;
    }
    if (log && !ms.reported) {
        char line[100];
        snprintf(line,sizeof(line),"FX MSAA resolved %dx %ux%u before HUD\n",ms.samples,ms.seed.w,ms.seed.h);
        log(line);
        ms.reported=1;
    }
    return ms.samples;
}

static void msaa_reset(void) {
    fx9_msaa_end(NULL);
    msaa_targets();
    ms.failed=0;
}

static HRESULT msaa_allocate(IDirect3DDevice9 *d,D3DSURFACE_DESC *rt,D3DFORMAT depth,int requested) {
    if (ms.samples && ms.requested==requested) return S_OK;
    msaa_targets();
    /* Creating the exact pair also checks the driver's actual format and
       sample support. Depth must survive the per-hull map detours. */
    for (int n=requested;n>=2;n/=2) {
        if (FAILED(IDirect3DDevice9_CreateRenderTarget(d,rt->Width,rt->Height,rt->Format,n,0,FALSE,&ms.color,NULL))) continue;
        if (SUCCEEDED(IDirect3DDevice9_CreateDepthStencilSurface(d,rt->Width,rt->Height,depth,n,0,FALSE,&ms.depth,NULL))) {
            ms.samples=n; ms.requested=requested;
            HRESULT hr=make_target(d,&ms.seed,rt->Width,rt->Height,rt->Format);
            if (FAILED(hr)) return hr;
            return IDirect3DDevice9_CreatePixelShader(d,ps_seedMSAA,&ms.copy);
        }
        DROP(ms.color);
    }
    return D3DERR_NOTAVAILABLE;
}

static int msaa_bind(IUnknown *wrapper,int samples,int resume,void (*log)(const char *)) {
    if (ms.failed || ms.device || (samples!=2 && samples!=4)) return 0;
    IDirect3DDevice9 *d=NULL;
    IDirect3DSurface9 *rt=NULL,*ds=NULL;
    IDirect3DStateBlock9 *state=NULL;
    D3DSURFACE_DESC desc,z;
    D3DVIEWPORT9 vp;
    RECT rect;
    DWORD clear=D3DCLEAR_ZBUFFER;
    const char *failure=NULL;
    HRESULT hr;
    int dirty=0,started=0;
    TRY(IUnknown_QueryInterface(wrapper,&IID_IDirect3DDevice9,(void**)&d));
    if (!d || (IUnknown*)d==wrapper) { hr=E_NOINTERFACE; goto done; }
    TRY(IDirect3DDevice9_GetRenderTarget(d,0,&rt));
    TRY(IDirect3DDevice9_GetViewport(d,&vp));
    TRY(IDirect3DSurface9_GetDesc(rt,&desc));
    if (vp.X || vp.Y || vp.Width!=desc.Width || vp.Height!=desc.Height ||
        desc.MultiSampleType || (desc.Format!=D3DFMT_X8R8G8B8 && desc.Format!=D3DFMT_A8R8G8B8) ||
        FAILED(IDirect3DDevice9_GetDepthStencilSurface(d,&ds)) || !ds || !can_capture(d,rt,ds)) goto done;
    TRY(IDirect3DSurface9_GetDesc(ds,&z));
    if (z.Format==D3DFMT_D24S8 || z.Format==D3DFMT_D24X4S4 || z.Format==D3DFMT_D15S1) clear|=D3DCLEAR_STENCIL;
    TRY(IDirect3DDevice9_GetScissorRect(d,&rect));
    TRY(IDirect3DDevice9_GetRenderState(d,D3DRS_MULTISAMPLEANTIALIAS,&ms.enabled));
    TRY(IDirect3DDevice9_GetRenderState(d,D3DRS_MULTISAMPLEMASK,&ms.mask));
    if (resume) {
        /* Never allocate a blank substitute for lost or resized world depth. */
        if (!ms.depth || ms.samples!=samples || ms.seed.w!=desc.Width || ms.seed.h!=desc.Height) goto done;
    } else TRY(msaa_allocate(d,&desc,z.Format,samples));
    /* Preserve pre-sky color, including pixels outside the star mesh. An
       ordinary StretchRect cannot expand single-sample color into MSAA. */
    TRY(IDirect3DDevice9_StretchRect(d,rt,NULL,ms.seed.surface,NULL,D3DTEXF_NONE));
    TRY(IDirect3DDevice9_CreateStateBlock(d,D3DSBT_ALL,&state));
    dirty=1;
    TRY(IDirect3DDevice9_SetDepthStencilSurface(d,NULL));
    TRY(IDirect3DDevice9_SetRenderTarget(d,0,ms.color));
    TRY(IDirect3DDevice9_SetDepthStencilSurface(d,ms.depth));
    STATE(SCISSORTESTENABLE,FALSE); STATE(CLIPPLANEENABLE,0);
    if (!resume) TRY(IDirect3DDevice9_Clear(d,0,NULL,clear,0,1.f,0));
    TRY(IDirect3DDevice9_SetVertexShader(d,NULL));
    TRY(IDirect3DDevice9_SetFVF(d,D3DFVF_XYZRHW|D3DFVF_TEX1));
    TRY(IDirect3DDevice9_SetPixelShader(d,ms.copy));
    STATE(ZENABLE,FALSE); STATE(ZWRITEENABLE,FALSE); STATE(STENCILENABLE,FALSE);
    STATE(ALPHATESTENABLE,FALSE); STATE(ALPHABLENDENABLE,FALSE); STATE(FOGENABLE,FALSE);
    STATE(CULLMODE,D3DCULL_NONE); STATE(FILLMODE,D3DFILL_SOLID); STATE(SRGBWRITEENABLE,FALSE);
    STATE(COLORWRITEENABLE,15); STATE(MULTISAMPLEMASK,0xffffffff); STATE(MULTISAMPLEANTIALIAS,TRUE);
    BIND(0,ms.seed.tex);
    int i=0;
    SAMPLE(ADDRESSU,D3DTADDRESS_CLAMP); SAMPLE(ADDRESSV,D3DTADDRESS_CLAMP);
    SAMPLE(MAGFILTER,D3DTEXF_POINT); SAMPLE(MINFILTER,D3DTEXF_POINT);
    SAMPLE(MIPFILTER,D3DTEXF_NONE); SAMPLE(SRGBTEXTURE,FALSE); SAMPLE(MAXMIPLEVEL,0);
    TRY(quad(d,desc.Width,desc.Height));
    TRY(IDirect3DStateBlock9_Apply(state));
    TRY(IDirect3DDevice9_SetViewport(d,&vp));
    TRY(IDirect3DDevice9_SetScissorRect(d,&rect));
    STATE(MULTISAMPLEMASK,0xffffffff); STATE(MULTISAMPLEANTIALIAS,TRUE);
    if (!ms.reported) TRY(IDirect3DDevice9_StretchRect(d,ms.color,NULL,rt,NULL,D3DTEXF_NONE));
    ms.device=d; ms.back=rt; ms.original_depth=ds;
    d=NULL; rt=ds=NULL; started=ms.samples;
done:
    if (FAILED(hr)) {
        if (dirty) {
            IDirect3DStateBlock9_Apply(state);
            msaa_restore(d,rt,ds,&vp,&rect);
        }
        char line[256];
        snprintf(line,sizeof(line),"FX MSAA unavailable %08lx %.160s; AA off until reset\n",hr,failure?failure:"device");
        log(line);
        msaa_targets(); ms.failed=1;
    }
    DROP(state); DROP(rt); DROP(ds); DROP(d);
    return started;
}

int fx9_msaa_begin(IUnknown *wrapper,int samples,void (*log)(const char *)) {
    return msaa_bind(wrapper,samples,0,log);
}

int fx9_msaa_rings(IUnknown *wrapper,int samples,void (*log)(const char *)) {
    /* Re-seed from the CURRENT backbuffer so bloom, erased flare markers
       and HUD edits survive. The seed quad has depth writes disabled. */
    return msaa_bind(wrapper,samples,1,log);
}
