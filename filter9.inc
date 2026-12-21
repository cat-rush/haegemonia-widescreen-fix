/* D3D8to9 translates texture-stage filtering to D3D9 sampler states.
   Operate on that device for just one world draw. Never change the game's
   own material cache or keep texture references across draws. */
static int af_linear_mips;

unsigned fx9_filter_level(IUnknown *wrapper,unsigned requested,void (*log)(const char *)) {
    IDirect3DDevice9 *d=NULL;
    D3DCAPS9 caps={0};
    unsigned level=0;
    af_linear_mips=0;
    if (SUCCEEDED(IUnknown_QueryInterface(wrapper,&IID_IDirect3DDevice9,(void**)&d)) &&
        d && (IUnknown*)d!=wrapper && SUCCEEDED(IDirect3DDevice9_GetDeviceCaps(d,&caps)) &&
        (caps.TextureFilterCaps&D3DPTFILTERCAPS_MINFLINEAR) && (caps.TextureFilterCaps&D3DPTFILTERCAPS_MAGFLINEAR)) {
        /* 1 means force linear minification even if the game chose AF.
           Zero is reserved for an unavailable override. */
        level=1;
        if (requested>=2 && (caps.TextureFilterCaps&D3DPTFILTERCAPS_MINFANISOTROPIC) && caps.MaxAnisotropy>=2)
            level=min(requested,caps.MaxAnisotropy);
        af_linear_mips=(caps.TextureFilterCaps&D3DPTFILTERCAPS_MIPFLINEAR)!=0;
    }
    DROP(d);
    char line[112];
    snprintf(line,sizeof(line),"FX AF requested=%u deviceMax=%lu active=%u linearMips=%d\n",
             requested,caps.MaxAnisotropy,level,af_linear_mips);
    log(line);
    return level;
}

int fx9_filter_end(FilterState *state) {
    IDirect3DDevice9 *d=(IDirect3DDevice9*)state->device;
    int ok=1;
    for (unsigned i=0;i<ARRAYSIZE(state->stage);i++) if (state->mask&(1u<<i)) {
        if (FAILED(IDirect3DDevice9_SetSamplerState(d,i,D3DSAMP_MINFILTER,state->stage[i].min_filter))) ok=0;
        if (FAILED(IDirect3DDevice9_SetSamplerState(d,i,D3DSAMP_MAGFILTER,state->stage[i].mag_filter))) ok=0;
        if (FAILED(IDirect3DDevice9_SetSamplerState(d,i,D3DSAMP_MIPFILTER,state->stage[i].mip_filter))) ok=0;
        if (FAILED(IDirect3DDevice9_SetSamplerState(d,i,D3DSAMP_MAXANISOTROPY,state->stage[i].maximum))) ok=0;
    }
    DROP(state->device);
    return ok;
}

unsigned fx9_filter_begin(IUnknown *wrapper,unsigned level,FilterState *state,void (*log)(const char *)) {
    IDirect3DDevice9 *d=NULL;
    DWORD fvf,z;
    unsigned count=0;
    state->mask=0;
    if (!level || FAILED(IUnknown_QueryInterface(wrapper,&IID_IDirect3DDevice9,(void**)&d)) || !d) return 0;
    state->device=(IUnknown*)d;
    if ((IUnknown*)d==wrapper || FAILED(IDirect3DDevice9_GetFVF(d,&fvf)) ||
        (fvf&D3DFVF_POSITION_MASK)!=D3DFVF_XYZ || !(fvf&D3DFVF_NORMAL) || !(fvf&D3DFVF_TEXCOUNT_MASK) ||
        FAILED(IDirect3DDevice9_GetRenderState(d,D3DRS_ZENABLE,&z)) || !z) goto skip;
    unsigned coords=(fvf&D3DFVF_TEXCOUNT_MASK)>>D3DFVF_TEXCOUNT_SHIFT;
    for (unsigned i=0;i<ARRAYSIZE(state->stage);i++) {
        DWORD op,uv;
        if (FAILED(IDirect3DDevice9_GetTextureStageState(d,i,D3DTSS_COLOROP,&op)) || op==D3DTOP_DISABLE) break;
        if (FAILED(IDirect3DDevice9_GetTextureStageState(d,i,D3DTSS_TEXCOORDINDEX,&uv)) || uv>=coords) continue;
        IDirect3DBaseTexture9 *tex=NULL;
        if (FAILED(IDirect3DDevice9_GetTexture(d,i,&tex)) || !tex) continue;
        D3DSURFACE_DESC desc;
        int surface=IDirect3DBaseTexture9_GetType(tex)==D3DRTYPE_TEXTURE &&
            SUCCEEDED(IDirect3DTexture9_GetLevelDesc((IDirect3DTexture9*)tex,0,&desc)) &&
            !(desc.Usage&(D3DUSAGE_RENDERTARGET|D3DUSAGE_DEPTHSTENCIL));
        DWORD levels=IDirect3DBaseTexture9_GetLevelCount(tex);
        DROP(tex);
        /* Read the prior settings solely for restoration. None of them
           selects the filter used for a world surface. */
        if (!surface || FAILED(IDirect3DDevice9_GetSamplerState(d,i,D3DSAMP_MINFILTER,&state->stage[i].min_filter)) ||
            FAILED(IDirect3DDevice9_GetSamplerState(d,i,D3DSAMP_MAGFILTER,&state->stage[i].mag_filter)) ||
            FAILED(IDirect3DDevice9_GetSamplerState(d,i,D3DSAMP_MIPFILTER,&state->stage[i].mip_filter)) ||
            FAILED(IDirect3DDevice9_GetSamplerState(d,i,D3DSAMP_MAXANISOTROPY,&state->stage[i].maximum))) continue;
        state->mask|=1u<<i;
        DWORD mip=levels>1 ? (af_linear_mips ? D3DTEXF_LINEAR : D3DTEXF_POINT) : D3DTEXF_NONE;
        if (FAILED(IDirect3DDevice9_SetSamplerState(d,i,D3DSAMP_MAXANISOTROPY,level)) ||
            FAILED(IDirect3DDevice9_SetSamplerState(d,i,D3DSAMP_MINFILTER,level>1 ? D3DTEXF_ANISOTROPIC : D3DTEXF_LINEAR)) ||
            FAILED(IDirect3DDevice9_SetSamplerState(d,i,D3DSAMP_MAGFILTER,D3DTEXF_LINEAR)) ||
            FAILED(IDirect3DDevice9_SetSamplerState(d,i,D3DSAMP_MIPFILTER,mip))) goto skip;
        count++;
    }
    if (count) return count;
skip:
    if (!fx9_filter_end(state)) log("FX AF rollback failed\n");
    return 0;
}
