/* Steam 0x4EB538 / 0x4E8F61 -> 0x44728E -> device slot 73. The same
   submission code serves text, so pair the caller with its vertex pointer. */
static float soft_distance;
static int soft_failed,soft_valid;
static DWORD soft_vertices;
#ifdef HG_RENDER_TEST
static struct { unsigned hulls,projected,world; } soft_stats;
#endif
static HRESULT (WINAPI *soft_real_clear)(IDirect3DDevice8*,DWORD,const D3DRECT*,DWORD,D3DCOLOR,float,DWORD);
static HRESULT (WINAPI *soft_real_draw)(IDirect3DDevice8*,D3DPRIMITIVETYPE,UINT,UINT);
static HRESULT (WINAPI *soft_real_plain)(IDirect3DDevice8*,D3DPRIMITIVETYPE,UINT,const void*,UINT);
static HRESULT (WINAPI *soft_real_up)(IDirect3DDevice8*,D3DPRIMITIVETYPE,UINT,UINT,UINT,const void*,D3DFORMAT,const void*,UINT);

static void soft_tag(DWORD caller,DWORD vertices) {
    soft_vertices=(caller==HGA(0x4ebdbb,0x4eb036,0x4ebbbb) || caller==HGA(0x4e929f,0x4e85ab,0x4e909f)) ? vertices : 0;
}
static int soft_world(IDirect3DDevice8 *dev) {
    return soft_distance>0 && !soft_failed && dev==g_d3d8dev && fx_ready && !fx_done &&
           fx_scene && fx_scene==fx_star && fx_scene!=g_ship_scene;
}
static int soft_ready(IDirect3DDevice8 *dev) { return soft_valid && soft_world(dev); }
static void soft_invalidate(void) {
    soft_vertices=soft_valid=0;
    fx9_soft_clear();
}
static HRESULT WINAPI soft_clear(IDirect3DDevice8 *d,DWORD n,const D3DRECT *r,DWORD flags,D3DCOLOR c,float z,DWORD s) {
    fx_finish_rings(d);
    if (d==g_d3d8dev && (flags&D3DCLEAR_ZBUFFER)) soft_invalidate();
    return soft_real_clear(d,n,r,flags,c,z,s);
}
static void soft_error(HRESULT hr) {
    char line[96];
    snprintf(line,sizeof(line),"FX soft particles failed %08lx; native draws until reset\n",hr);
    log_line(line);
    soft_failed=1;
    soft_invalidate();
}
static void soft_hull(IDirect3DDevice8 *dev,HullDraw draw,void *context) {
    HRESULT hr=fx9_soft_depth((IUnknown*)dev,draw,context);
    if (FAILED(hr)) soft_error(hr);
    if (hr==S_OK) { soft_valid=1; FX_RECORD(++soft_stats.hulls); }
}
static struct FxState *soft_begin(IDirect3DDevice8 *dev,D3DPRIMITIVETYPE type,const void *src,
                                  UINT count,const void **expanded,UINT *stride) {
    DWORD fvf;
    if ((type!=D3DPT_TRIANGLELIST && type!=D3DPT_TRIANGLESTRIP && type!=D3DPT_TRIANGLEFAN) ||
        FAILED(IDirect3DDevice8_GetVertexShader(dev,&fvf)) || fvf!=(src?0x144:0x142)) return NULL;
    struct FxState *state=NULL;
    HRESULT hr=fx9_soft_begin((IUnknown*)dev,soft_distance,src,count,expanded,stride,&state);
    if (FAILED(hr)) soft_error(hr);
    return state;
}
static void soft_finish(struct FxState *state,int projected,HRESULT drawn) {
    if (!state) return;
    HRESULT hr=fx9_soft_end(state);
    if (FAILED(hr) || FAILED(drawn)) soft_error(FAILED(hr)?hr:drawn);
    else FX_RECORD(if (projected) ++soft_stats.projected; else ++soft_stats.world);
}
static HRESULT WINAPI soft_up(IDirect3DDevice8 *dev,D3DPRIMITIVETYPE type,UINT first,UINT count,UINT triangles,
                              const void *indices,D3DFORMAT fmt,const void *data,UINT stride) {
    fx_finish_rings(dev);
    DWORD tagged=soft_vertices;
    soft_vertices=0;
    int projected=tagged && tagged==(DWORD)data && type==D3DPT_TRIANGLELIST && stride==28 && !first &&
                  count && count<=65536 && !(count%4) && triangles==count/2 && fmt==D3DFMT_INDEX16;
    if (soft_ready(dev) && (projected || stride==24)) {
        const void *v=data;
        UINT size=stride;
        struct FxState *state=soft_begin(dev,type,projected?data:NULL,count,&v,&size);
        if (state) {
            HRESULT hr=soft_real_up(dev,type,first,count,triangles,indices,fmt,v,size);
            soft_finish(state,projected,hr);
            if (SUCCEEDED(hr)) return hr;
        }
    }
    return soft_real_up(dev,type,first,count,triangles,indices,fmt,data,stride);
}
static HRESULT WINAPI soft_plain(IDirect3DDevice8 *dev,D3DPRIMITIVETYPE type,UINT n,const void *data,UINT stride) {
    struct FxState *s=stride==24 && soft_ready(dev) ? soft_begin(dev,type,NULL,0,NULL,NULL) : NULL;
    HRESULT hr=soft_real_plain(dev,type,n,data,stride);
    soft_finish(s,0,hr);
    return s && FAILED(hr) ? soft_real_plain(dev,type,n,data,stride) : hr;
}
static HRESULT WINAPI soft_draw(IDirect3DDevice8 *dev,D3DPRIMITIVETYPE type,UINT start,UINT n) {
    fx_finish_rings(dev);
    struct FxState *s=soft_ready(dev) ? soft_begin(dev,type,NULL,0,NULL,NULL) : NULL;
    HRESULT hr=soft_real_draw(dev,type,start,n);
    soft_finish(s,0,hr);
    return s && FAILED(hr) ? soft_real_draw(dev,type,start,n) : hr;
}
static int soft_indexed(IDirect3DDevice8 *dev,D3DPRIMITIVETYPE type,UINT first,UINT count,UINT start,UINT n,HRESULT *hr) {
    struct FxState *s=soft_begin(dev,type,NULL,0,NULL,NULL);
    if (!s) return 0;
    *hr=g_real_DIP(dev,type,first,count,start,n);
    soft_finish(s,0,*hr);
    return SUCCEEDED(*hr);
}
