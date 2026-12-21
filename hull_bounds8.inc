/* Fit the declared vertex span of a matched indexed hull draw. MinIndex is
   relative to the SetIndices base, not an absolute offset into stream zero.
   A span can contain unused vertices; it conservatively includes all LOD
   indices in the draw without reading back a second GPU buffer. */
static HRESULT (WINAPI *hull_real_create_vb)(IDirect3DDevice8*,UINT,DWORD,DWORD,D3DPOOL,IDirect3DVertexBuffer8**);
static HRESULT WINAPI hull_create_vb(IDirect3DDevice8 *dev,UINT bytes,DWORD usage,DWORD fvf,
                                    D3DPOOL pool,IDirect3DVertexBuffer8 **out) {
    /* Request readable storage only for static XYZ/normal/UV0 candidates.
       Some engines supply the FVF at draw time rather than creation. */
    if (dev==g_d3d8dev && (usage&D3DUSAGE_WRITEONLY) && !(usage&D3DUSAGE_DYNAMIC) &&
        (fvf==0x112 || !fvf) && bytes && !(bytes%32) &&
        (pool==D3DPOOL_MANAGED || pool==D3DPOOL_DEFAULT)) {
        HRESULT hr=hull_real_create_vb(dev,bytes,usage&~D3DUSAGE_WRITEONLY,fvf,pool,out);
        if (SUCCEEDED(hr)) return hr;
    }
    return hull_real_create_vb(dev,bytes,usage,fvf,pool,out);
}

/* Resource-owned POD cache: no device references, no recycled pointer keys.
   A write lock invalidates all spans, including a partial stream update. */
static const GUID hull_bounds_id={0xa2f2cfa3,0xf5c1,0x4233,{0x90,0x65,0x93,0x16,0x6a,0xe5,0xbf,0xf9}};
typedef struct { UINT first,count,stride; HullBounds bounds; } HullSpan;
typedef struct { unsigned next; HullSpan spans[4]; } HullSpanCache;
static HRESULT (WINAPI *hull_real_lock)(IDirect3DVertexBuffer8*,UINT,UINT,BYTE**,DWORD);
static HRESULT WINAPI hull_vb_lock(IDirect3DVertexBuffer8 *vb,UINT offset,UINT size,BYTE **data,DWORD flags) {
    HRESULT hr=hull_real_lock(vb,offset,size,data,flags);
    if (SUCCEEDED(hr) && !(flags&D3DLOCK_READONLY)) IDirect3DVertexBuffer8_FreePrivateData(vb,&hull_bounds_id);
    return hr;
}

static int hull_cacheable(IDirect3DVertexBuffer8 *vb) {
    IDirect3DVertexBuffer8Vtbl *vt=vb->lpVtbl;
    if (vt->Lock==hull_vb_lock) return 1;
    DWORD old;
    if (hull_real_lock || !VirtualProtect(&vt->Lock,sizeof(void*),PAGE_READWRITE,&old)) return 0;
    hull_real_lock=vt->Lock;
    vt->Lock=hull_vb_lock;
    VirtualProtect(&vt->Lock,sizeof(void*),old,&old);
    return 1;
}

static int hull_measure(const BYTE *data,UINT count,UINT stride,HullBounds *out) {
    float lo[3],hi[3];
    for (UINT i=0;i<count;i++) {
        float p[3];
        memcpy(p,data+i*stride,sizeof(p));
        for (int j=0;j<3;j++) {
            if (!isfinite(p[j]) || fabsf(p[j])>1.e9f) return 0;
            if (!i || lo[j]>p[j]) lo[j]=p[j];
            if (!i || hi[j]<p[j]) hi[j]=p[j];
        }
    }
    for (int j=0;j<3;j++) out->center[j]=.5f*(lo[j]+hi[j]);
    float r2=0;
    for (UINT i=0;i<count;i++) {
        float p[3],length2=0;
        memcpy(p,data+i*stride,sizeof(p));
        for (int j=0;j<3;j++) {
            float delta=p[j]-out->center[j];
            length2+=delta*delta;
        }
        if (length2>r2) r2=length2;
    }
    out->radius=sqrtf(r2);
    return out->radius>1.e-6f;
}

static int hull_bounds(IDirect3DDevice8 *dev,UINT min,UINT count,HullBounds *out) {
    IDirect3DVertexBuffer8 *vb=NULL;
    IDirect3DIndexBuffer8 *ib=NULL;
    D3DVERTEXBUFFER_DESC desc;
    UINT base,stride;
    int ok=0;
    if (count<3 || count>65536 || FAILED(IDirect3DDevice8_GetIndices(dev,&ib,&base)) || !ib ||
        FAILED(IDirect3DDevice8_GetStreamSource(dev,0,&vb,&stride)) || !vb || stride<32 || stride>256 ||
        FAILED(IDirect3DVertexBuffer8_GetDesc(vb,&desc)) || (desc.Usage&(D3DUSAGE_WRITEONLY|D3DUSAGE_DYNAMIC))) goto done;
    UINT capacity=desc.Size/stride;
    if (base>capacity || min>capacity-base || count>capacity-base-min) goto done;
    UINT first=base+min;
    HullSpanCache cache={0};
    DWORD bytes=sizeof(cache);
    int cacheable=hull_cacheable(vb);
    if (cacheable && SUCCEEDED(IDirect3DVertexBuffer8_GetPrivateData(vb,&hull_bounds_id,&cache,&bytes)) && bytes==sizeof(cache)) {
        for (unsigned i=0;i<ARRAYSIZE(cache.spans);i++) {
            HullSpan *s=&cache.spans[i];
            if (s->first==first && s->count==count && s->stride==stride) {
                *out=s->bounds;
                FX_RECORD(lighting_frame.cached++);
                ok=1;
                goto done;
            }
        }
    }
    BYTE *data;
    if (FAILED(IDirect3DVertexBuffer8_Lock(vb,first*stride,count*stride,&data,D3DLOCK_READONLY))) goto done;
    ok=data && hull_measure(data,count,stride,out);
    if (FAILED(IDirect3DVertexBuffer8_Unlock(vb))) ok=0;
    if (ok) {
        if (cacheable) {
            cache.spans[cache.next++%ARRAYSIZE(cache.spans)]=(HullSpan){first,count,stride,*out};
            IDirect3DVertexBuffer8_SetPrivateData(vb,&hull_bounds_id,&cache,sizeof(cache),0);
        }
    }
done:
    if (ib) IDirect3DIndexBuffer8_Release(ib);
    if (vb) IDirect3DVertexBuffer8_Release(vb);
    return ok;
}
