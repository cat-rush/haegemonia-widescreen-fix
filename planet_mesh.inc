/* D3D8 has no programmable tessellator. Rebuild the measured 42x21
   latitude/longitude grid at a higher density and reuse it across planets.
   See research/planet_surface.py for the two local axes and UV layouts. */
typedef struct {
    IDirect3DVertexBuffer8 *vb;
    IDirect3DIndexBuffer8 *ib;
    UINT vertices, triangles;
    int failed;
} PlanetMesh;
static PlanetMesh planet_meshes[2][3];

static void discard_mesh(PlanetMesh *mesh) {
    PlanetMesh old=*mesh;
    *mesh=(PlanetMesh){0};
    if (old.vb) IDirect3DVertexBuffer8_Release(old.vb);
    if (old.ib) IDirect3DIndexBuffer8_Release(old.ib);
}

static void planet_mesh_reset(void) {
    for (unsigned i=0;i<2;++i) for (unsigned j=0;j<3;++j)
        discard_mesh(&planet_meshes[i][j]);
}

typedef struct { float p[3], n[3], u,v,s,t; } PlanetVertex;

static __attribute__((noinline)) void fill_grid(PlanetVertex *vb, WORD *ib, int rotated, UINT columns) {
    UINT rows=columns/2;
    for (UINT j=0;j<=rows;++j) {
        float v=(float)j/rows;
        float ring=(j==0 || j==rows) ? 0 : sinf(v*3.14159265f);
        float z=cosf(v*3.14159265f);
        for (UINT i=0;i<=columns;++i) {
            UINT a=j*(columns+1)+i, b=a+columns+1;
            float u=(float)i/columns;
            float angle=i==columns ? 0 : u*6.28318531f;
            float x=-sinf(angle)*ring, y=cosf(angle)*ring;
            PlanetVertex *p=&vb[a];
            p->n[0]=x; p->n[1]=rotated ? -z : y; p->n[2]=rotated ? y : z;
            for (int k=0;k<3;++k) p->p[k]=p->n[k]*98.89575f;
            /* Duplicate seam and pole vertices. Never interpolate from 1 to 0. */
            if (j==0 && i) u=(i-.5f)/columns;
            if (j==rows && i<columns) u=(i+.5f)/columns;
            p->u=u; p->v=v; p->s=8*u; p->t=8*v-7;
            if (i==columns || j==rows) continue;
            if (j) { *ib++=a; *ib++=b; *ib++=a+1; }
            if (j+1<rows) { *ib++=a+1; *ib++=b; *ib++=b+1; }
        }
    }
}

/* The D3D caller and Windows worker can have different x87 precision.
   Use round-to-nearest and double precision just for grid generation. */
static void planet_grid(PlanetVertex *vb, WORD *ib, int rotated, UINT columns) {
    WORD saved;
    __asm__ volatile("fnstcw %0" : "=m"(saved));
    WORD grid_cw=(saved&~0x0f00u)|0x0200u;
    __asm__ volatile("fldcw %0" : : "m"(grid_cw) : "memory");
    fill_grid(vb,ib,rotated,columns);
    __asm__ volatile("fldcw %0" : : "m"(saved) : "memory");
}

/* Compute immutable CPU geometry on the startup worker. Only the render
   thread creates and fills D3D buffers. If the first draw wins the race,
   generate directly into the locked buffers rather than waiting. */
static const UINT grid_cols[]={42,84,108};
typedef struct {
    volatile LONG ready;
    PlanetVertex vertices[109*55];
    WORD indices[108*106*3];
} PlanetGrid;
static PlanetGrid grids[2][3];

static void warm_planet_grids(unsigned limit) {
    if (!limit) return;
    for (unsigned level=0;level<(limit>=3?3u:2u);level++) for (int axis=0;axis<2;axis++) {
        PlanetGrid *g=&grids[axis][level];
        if (InterlockedCompareExchange(&g->ready,-1,0)!=0) continue;
        planet_grid(g->vertices,g->indices,axis,grid_cols[level]);
        InterlockedExchange(&g->ready,1);
    }
}

static int build_mesh(IDirect3DDevice8 *dev, PlanetMesh *m, int rotated, UINT level) {
    UINT cols=grid_cols[level];
    m->vertices=(cols+1)*(cols/2+1);
    m->triangles=cols*(cols-2);
    BYTE *vb,*ib;
    if (FAILED(IDirect3DDevice8_CreateVertexBuffer(dev,m->vertices*sizeof(PlanetVertex),
               D3DUSAGE_WRITEONLY,0x212,D3DPOOL_MANAGED,&m->vb)) ||
        FAILED(IDirect3DDevice8_CreateIndexBuffer(dev,m->triangles*3*sizeof(WORD),
               D3DUSAGE_WRITEONLY,D3DFMT_INDEX16,D3DPOOL_MANAGED,&m->ib)) ||
        FAILED(IDirect3DVertexBuffer8_Lock(m->vb,0,0,&vb,0))) goto failed;
    if (FAILED(IDirect3DIndexBuffer8_Lock(m->ib,0,0,&ib,0))) {
        IDirect3DVertexBuffer8_Unlock(m->vb);
        goto failed;
    }
    PlanetGrid *g=&grids[rotated][level];
    if (InterlockedCompareExchange(&g->ready,0,0)==1) {
        memcpy(vb,g->vertices,m->vertices*sizeof(PlanetVertex));
        memcpy(ib,g->indices,m->triangles*3*sizeof(WORD));
    } else planet_grid((PlanetVertex *)vb,(WORD *)ib,rotated,cols);
    HRESULT v=IDirect3DVertexBuffer8_Unlock(m->vb), i=IDirect3DIndexBuffer8_Unlock(m->ib);
    if (SUCCEEDED(v) && SUCCEEDED(i)) return 1;
failed:
    discard_mesh(m);
    m->failed=1;
    log_line("FX planet: buffer creation failed, retaining native mesh\n");
    return 0;
}

/* Most detailed sections have identical draw counts but the pole is +Z
   for planet.BMOD and -Y for the other three variants. Never guess based
   on the planet's class or camera. Only inspect CPU-readable source data. */
static int planet_axis(IDirect3DVertexBuffer8 *vb, UINT base, UINT ib_bytes, UINT triangles) {
    if (ib_bytes==61944) return 1;
    if (ib_bytes==61992 || ib_bytes==58680) return 0;
    if (triangles<1300) {
        switch (triangles) {
        case 928: case 576: case 370: case 208: case 138: case 96: case 66: case 38: case 16: return 0;
        case 926: case 556: case 364: case 214: case 144: case 92: case 56: case 44: case 18: case 14: return 1;
        }
    }
    D3DVERTEXBUFFER_DESC desc;
    if (FAILED(IDirect3DVertexBuffer8_GetDesc(vb,&desc)) || (desc.Usage&D3DUSAGE_WRITEONLY) ||
        desc.Pool!=D3DPOOL_MANAGED || base>=desc.Size/sizeof(PlanetVertex)) return -1;
    BYTE *data;
    if (FAILED(IDirect3DVertexBuffer8_Lock(vb,base*sizeof(PlanetVertex),sizeof(PlanetVertex),&data,D3DLOCK_READONLY))) return -1;
    PlanetVertex p;
    memcpy(&p,data,sizeof(p));
    IDirect3DVertexBuffer8_Unlock(vb);
    if (fabsf(p.p[2]-98.89575f)<.01f) return 0;
    if (fabsf(p.p[1]+98.89575f)<.01f) return 1;
    return -1;
}

static int draw_smooth_planet(IDirect3DDevice8 *dev, UINT triangles, int water, HRESULT *hr) {
    D3DMATRIX w,view,proj,wv;
    D3DVIEWPORT8 vp;
    if (FAILED(IDirect3DDevice8_GetTransform(dev,D3DTS_WORLD,&w))) return 0;
    float radius=body_radius(w.m[3]);
    if (!radius || FAILED(IDirect3DDevice8_GetTransform(dev,D3DTS_VIEW,&view)) ||
        FAILED(IDirect3DDevice8_GetTransform(dev,D3DTS_PROJECTION,&proj)) ||
        FAILED(IDirect3DDevice8_GetViewport(dev,&vp))) return 0;
    star_multiply(&wv,&w,&view);
    float depth=fabsf(wv._43);
    if (!(depth>0)) return 0;
    float px=radius*fabsf(proj._22)*vp.Height/(2*depth);
    if (!(px>=18)) return 0;
    unsigned level=px>=160 && planet_limit>=3 ? 2 : px>=50 ? 1 : 0;
    if (!level && triangles>=1680) return 0;
    IDirect3DVertexBuffer8 *vb=NULL;
    IDirect3DIndexBuffer8 *ib=NULL;
    D3DINDEXBUFFER_DESC desc;
    UINT stride,base;
    int drawn=0;
    if (FAILED(IDirect3DDevice8_GetStreamSource(dev,0,&vb,&stride)) || !vb || stride!=sizeof(PlanetVertex) ||
        FAILED(IDirect3DDevice8_GetIndices(dev,&ib,&base)) || !ib ||
        FAILED(IDirect3DIndexBuffer8_GetDesc(ib,&desc)) || desc.Format!=D3DFMT_INDEX16) goto done;
    int rotated=planet_axis(vb,base,desc.Size,triangles);
    if (rotated<0) goto done;
    PlanetMesh *m=&planet_meshes[rotated][level];
    if (m->failed || (!m->vb && !build_mesh(dev,m,rotated,level))) goto done;
    if (FAILED(IDirect3DDevice8_SetStreamSource(dev,0,m->vb,sizeof(PlanetVertex)))) goto done;
    if (SUCCEEDED(IDirect3DDevice8_SetIndices(dev,m->ib,0))) {
        *hr=planet_surface(dev,0,m->vertices,0,m->triangles,water);
        drawn=SUCCEEDED(*hr);
        if (drawn) {
            FX_RECORD(++planet_draws);
            FX_RECORD(if (m->triangles>planet_peak) planet_peak=m->triangles);
        }
    }
    HRESULT i=IDirect3DDevice8_SetIndices(dev,ib,base);
    HRESULT v=IDirect3DDevice8_SetStreamSource(dev,0,vb,stride);
    if (FAILED(i) || FAILED(v)) {
        log_line("FX planet: restore failed, disabling smooth meshes\n");
        planet_smooth=0;
        if (!drawn) { *hr=FAILED(i)?i:v; drawn=1; }
    }
done:
    if (vb) IDirect3DVertexBuffer8_Release(vb);
    if (ib) IDirect3DIndexBuffer8_Release(ib);
    return drawn;
}
