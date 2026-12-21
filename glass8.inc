/* The portrait workaround in glassAlpha.mat selects UV1. These ship and
   station sections have only UV0. Restore the authored reflection vector
   for their draw, retaining the game's mode-1 texture matrix and blending.
   See research/glass_maps.py for ISTR byte lengths and FSEC minima. */
static int glass_draw(IDirect3DDevice8 *dev, UINT min, UINT vertices, UINT start,
                      UINT triangles, HRESULT *hr) {
    if (start<6774 || !triangles || triangles>1652) return 0;
    switch (min) {
    case 28: case 29: case 30: case 36: case 38: case 44: case 45: break;
    default: return 0;
    }
    DWORD fvf;
    if (FAILED(IDirect3DDevice8_GetVertexShader(dev,&fvf)) || fvf!=0x112) return 0;
    IDirect3DIndexBuffer8 *ib=NULL;
    D3DINDEXBUFFER_DESC desc;
    UINT base;
    if (FAILED(IDirect3DDevice8_GetIndices(dev,&ib,&base)) || !ib) return 0;
    HRESULT info=IDirect3DIndexBuffer8_GetDesc(ib,&desc);
    IDirect3DIndexBuffer8_Release(ib);
    if (FAILED(info) || desc.Format!=D3DFMT_INDEX16) return 0;
    if (!((desc.Size==462168 && (min==30 || min==36)) ||
          (desc.Size==466554 && (min==38 || min==44 || min==45)) ||
          (desc.Size==147516 && min==28) ||
          (desc.Size==277032 && (min==28 || min==29)))) return 0;

    DWORD v;
#define GL_TS(i,k,x) (SUCCEEDED(IDirect3DDevice8_GetTextureStageState(dev,i,D3DTSS_##k,&v)) && v==(x))
    if (!GL_TS(1,COLOROP,D3DTOP_ADD) || !GL_TS(1,COLORARG1,D3DTA_CURRENT) ||
        !GL_TS(1,COLORARG2,D3DTA_TEXTURE) || !GL_TS(0,COLOROP,D3DTOP_MODULATE) ||
        !GL_TS(0,COLORARG1,D3DTA_DIFFUSE) || !GL_TS(0,COLORARG2,D3DTA_TEXTURE) ||
        !GL_TS(1,TEXCOORDINDEX,1) || !GL_TS(1,TEXTURETRANSFORMFLAGS,D3DTTFF_DISABLE)) return 0;
#undef GL_TS
    /* Bypass the slot 63 redirect in both directions. Neither the engine's
       state cache nor g_stage1_index should see these transient settings. */
    if (FAILED(g_real_tss(dev,1,D3DTSS_TEXCOORDINDEX,D3DTSS_TCI_CAMERASPACEREFLECTIONVECTOR))) return 0;
    HRESULT setup=g_real_tss(dev,1,D3DTSS_TEXTURETRANSFORMFLAGS,D3DTTFF_COUNT2);
    if (SUCCEEDED(setup)) *hr=g_real_DIP(dev,D3DPT_TRIANGLELIST,min,vertices,start,triangles);
    HRESULT flags=g_real_tss(dev,1,D3DTSS_TEXTURETRANSFORMFLAGS,D3DTTFF_DISABLE);
    HRESULT index=g_real_tss(dev,1,D3DTSS_TEXCOORDINDEX,1);
    if (FAILED(flags) || FAILED(index)) {
        static int warned;
        if (!warned) { warned=1; log_line("Glass texture state restore failed\n"); }
        if (FAILED(setup)) *hr=setup;
        return 1;
    }
    if (FAILED(setup) || FAILED(*hr)) return 0;
    FX_RECORD(++frame_glass);
    return 1;
}
