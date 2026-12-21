/* Keep in sync with capture_section, light_inputs, fx9_light_hull and the
   hull branch of reflection_begin. Recording selects the state slots;
   Capture replaces every placeholder with the game's current value before
   the first Apply. RT and depth still need explicit restoration. */
#ifdef HG_RENDER_TEST
static int fail_hull_recording;
#endif
static HRESULT record_hull_state(IDirect3DDevice9 *d,IDirect3DStateBlock9 **out) {
    D3DMATRIX identity={.m={{1,0,0,0},{0,1,0,0},{0,0,1,0},{0,0,0,1}}};
    float constants[15*4]={0};
    D3DVIEWPORT9 vp;
    RECT rect;
    const char *failure=NULL;
    HRESULT hr=IDirect3DDevice9_GetViewport(d,&vp);
    if (FAILED(hr)) return hr;
    hr=IDirect3DDevice9_GetScissorRect(d,&rect);
    if (FAILED(hr)) return hr;
    hr=IDirect3DDevice9_BeginStateBlock(d);
    if (FAILED(hr)) return hr;
    TRY(IDirect3DDevice9_SetViewport(d,&vp));
    TRY(IDirect3DDevice9_SetScissorRect(d,&rect));
    TRY(IDirect3DDevice9_SetTransform(d,D3DTS_PROJECTION,&identity));
    TRY(IDirect3DDevice9_SetPixelShader(d,NULL));
    TRY(IDirect3DDevice9_SetPixelShaderConstantF(d,0,constants,15));
#ifdef HG_RENDER_TEST
    if (fail_hull_recording) { hr=E_FAIL; goto done; }
#endif
    for (int i=0;i<3;i++) {
        if (i) TRY(IDirect3DDevice9_SetTransform(d,D3DTS_TEXTURE0+i,&identity));
        TRY(IDirect3DDevice9_SetTextureStageState(d,i,D3DTSS_TEXCOORDINDEX,0));
        TRY(IDirect3DDevice9_SetTextureStageState(d,i,D3DTSS_TEXTURETRANSFORMFLAGS,0));
    }
    for (int i=0;i<7;i++) {
        BIND(i,NULL);
        SAMPLE(MAGFILTER,D3DTEXF_POINT); SAMPLE(MINFILTER,D3DTEXF_POINT); SAMPLE(MIPFILTER,D3DTEXF_NONE);
        SAMPLE(ADDRESSU,D3DTADDRESS_CLAMP); SAMPLE(ADDRESSV,D3DTADDRESS_CLAMP); SAMPLE(SRGBTEXTURE,FALSE);
        if (i<5) SAMPLE(MAXMIPLEVEL,0);
        if (i==5) SAMPLE(MAXANISOTROPY,1);
    }
    STATE(ZENABLE,D3DZB_TRUE); STATE(ZFUNC,D3DCMP_LESS); STATE(ZWRITEENABLE,TRUE);
    STATE(STENCILENABLE,FALSE); STATE(CULLMODE,D3DCULL_NONE); STATE(COLORWRITEENABLE,15);
    STATE(DEPTHBIAS,0); STATE(SLOPESCALEDEPTHBIAS,0); STATE(SCISSORTESTENABLE,FALSE);
    STATE(FOGENABLE,FALSE); STATE(SRGBWRITEENABLE,FALSE); STATE(DITHERENABLE,FALSE);
    STATE(CLIPPLANEENABLE,0); STATE(NORMALIZENORMALS,TRUE); STATE(STENCILWRITEMASK,0);
    STATE(ALPHABLENDENABLE,TRUE); STATE(BLENDOP,D3DBLENDOP_ADD);
    STATE(SRCBLEND,D3DBLEND_INVDESTCOLOR); STATE(DESTBLEND,D3DBLEND_ONE);
done:
    (void)failure;
    /* Always end our recording, including a failed setter. Never apply
       or hand out a partial block. No cached references across draws. */
    IDirect3DStateBlock9 *block=NULL;
    HRESULT end=IDirect3DDevice9_EndStateBlock(d,&block);
    if (SUCCEEDED(hr)) hr=end;
    if (SUCCEEDED(hr)) hr=block ? IDirect3DStateBlock9_Capture(block) : E_FAIL;
    if (FAILED(hr)) DROP(block);
    else *out=block;
    return hr;
}

static HRESULT hull_snapshot(IDirect3DDevice9 *d,IDirect3DStateBlock9 **out) {
    HRESULT hr=record_hull_state(d,out);
    return SUCCEEDED(hr) ? hr : IDirect3DDevice9_CreateStateBlock(d,D3DSBT_ALL,out);
}
