#include "cloud.h"
static unsigned body_count;
static int cloud_disabled;

/* The solid and cloud meshes have separate transforms and LOD ladders.
   Keep the solid's measured radius and center only for this scene. */
typedef struct { float center[3], radius; } PlanetBody;
static PlanetBody bodies[128];

static float planet_dot(const float *a, const float *b) {
    return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];
}

static int body_section(UINT min, UINT vertices, UINT start, UINT triangles) {
    static const WORD sections[][4] = {
        {0,944,0,1680},{0,943,5040,1678},{0,933,10074,1658},{0,876,15048,1544},{0,753,19680,1300},
        {0,564,23580,928},{0,386,26364,576},{0,279,28092,370},{0,194,29202,208},{0,158,29826,138},
        {0,136,30240,96},{0,121,30528,66},{0,106,30726,38},{0,99,30840,26},{0,94,30918,16},{0,90,30966,10},
        {0,563,23580,926},{0,376,26358,556},{4,278,28026,364},{4,198,29118,214},{4,161,29760,144},
        {8,135,30192,92},{8,115,30468,56},{8,109,30636,44},{8,99,30768,26},{8,94,30846,18},
        {8,92,30900,14},{8,90,30942,10}
    };
    for (unsigned i=0; i<ARRAYSIZE(sections); ++i) {
        const WORD *s=sections[i];
        if (s[1]==vertices && s[2]==start && s[0]==min && s[3]==triangles) return 1;
    }
    return 0;
}

static void remember_body(IDirect3DDevice8 *dev) {
    D3DMATRIX w;
    if (body_count >= ARRAYSIZE(bodies) || FAILED(IDirect3DDevice8_GetTransform(dev,D3DTS_WORLD,&w))) return;
    float r=98.89575f*sqrtf(planet_dot(w.m[0],w.m[0]));
    if (!(r>0 && isfinite(r))) return;
    PlanetBody *b=&bodies[body_count++];
    memcpy(b->center,w.m[3],sizeof(b->center));
    b->radius=r;
}

static const PlanetBody *find_body(const float *center) {
    float best=.05f;
    const PlanetBody *match=NULL;
    for (unsigned i=0; i<body_count; ++i) {
        float delta[3];
        for (int j=0; j<3; ++j) delta[j]=center[j]-bodies[i].center[j];
        float rel=sqrtf(planet_dot(delta,delta))/bodies[i].radius;
        if (rel<best) { best=rel; match=&bodies[i]; }
    }
    return match;
}


static int draw_cloud(IDirect3DDevice8 *dev, const PlanetBody *body, UINT min, UINT vertices,
                      UINT start, UINT triangles, HRESULT *hr) {
    D3DMATRIX view,proj;
    DWORD factor;
    if (cloud_disabled || FAILED(IDirect3DDevice8_GetTransform(dev,D3DTS_VIEW,&view)) ||
        FAILED(IDirect3DDevice8_GetTransform(dev,D3DTS_PROJECTION,&proj)) || proj._44!=0 || !proj._34 ||
        FAILED(IDirect3DDevice8_GetRenderState(dev,D3DRS_TEXTUREFACTOR,&factor))) return 0;
    float center[4];
    for (int j=0;j<3;j++) {
        double x=view.m[3][j];
        for (int i=0;i<3;i++) x+=(double)body->center[i]*view.m[i][j];
        center[j]=(float)(x/body->radius);
    }
    center[3]=(factor>>24)/255.f;
    if (!(planet_dot(center,center)>1 && isfinite(planet_dot(center,center)))) return 0;
    struct CloudState *saved;
    HRESULT setup=cloud_begin((IUnknown*)dev,center,&saved), restore=S_FALSE;
    if (SUCCEEDED(setup)) {
        *hr=g_real_DIP(dev,D3DPT_TRIANGLELIST,min,vertices,start,triangles);
        restore=cloud_restore(saved);
        if (SUCCEEDED(*hr) && SUCCEEDED(restore)) { return 1; }
    }
    char msg[144];
    snprintf(msg,sizeof(msg),"Cloud correction failed: setup=%08lx draw=%08lx restore=%08lx; use stock on this device\n",
             setup,SUCCEEDED(setup)?*hr:S_FALSE,restore);
    log_line(msg);
    cloud_disabled=1;
    return SUCCEEDED(setup);
}

/* Observe opaque planets and draw only the matching felho.mat cloud layer.
   A false return leaves the original draw to star_draw. */
static int cloud_pass(IDirect3DDevice8 *dev, UINT min, UINT vertices, UINT start,
                      UINT triangles, HRESULT *hr) {
    if (min>9 || vertices<84 || vertices>944 || triangles>1680 || triangles%2 ||
        start>46746 || (start && start<5040)) return 0;
    DWORD fvf,v;
    if (FAILED(IDirect3DDevice8_GetVertexShader(dev,&fvf))) return 0;
#define CLOUD_RS(k,x) (SUCCEEDED(IDirect3DDevice8_GetRenderState(dev,D3DRS_##k,&v)) && v == (x))
#define CLOUD_TS(i,k,x) (SUCCEEDED(IDirect3DDevice8_GetTextureStageState(dev,i,D3DTSS_##k,&v)) && v == (x))
    if (fvf==0x212 && body_section(min,vertices,start,triangles) &&
        CLOUD_RS(ALPHABLENDENABLE,FALSE) && CLOUD_RS(ZWRITEENABLE,TRUE) && CLOUD_RS(LIGHTING,TRUE)) {
        remember_body(dev);
    }
    if (!body_count || fvf!=0x112 || !CLOUD_RS(ALPHABLENDENABLE,TRUE) || !CLOUD_RS(LIGHTING,TRUE) ||
        !CLOUD_RS(ZWRITEENABLE,FALSE) || !CLOUD_RS(SRCBLEND,D3DBLEND_SRCALPHA) ||
        !CLOUD_RS(DESTBLEND,D3DBLEND_ONE) || !CLOUD_RS(ZFUNC,D3DCMP_LESSEQUAL) ||
        !CLOUD_TS(0,COLOROP,D3DTOP_MODULATE) || !CLOUD_TS(0,COLORARG1,D3DTA_TEXTURE) ||
        !CLOUD_TS(0,COLORARG2,D3DTA_DIFFUSE) || !CLOUD_TS(1,TEXCOORDINDEX,D3DTSS_TCI_CAMERASPACENORMAL) ||
        !CLOUD_TS(1,COLOROP,D3DTOP_MODULATE) || !CLOUD_TS(1,COLORARG1,D3DTA_CURRENT) ||
        !CLOUD_TS(1,COLORARG2,D3DTA_TEXTURE | D3DTA_ALPHAREPLICATE)) return 0;
#undef CLOUD_RS
#undef CLOUD_TS
    D3DMATRIX w;
    if (FAILED(IDirect3DDevice8_GetTransform(dev,D3DTS_WORLD,&w))) return 0;
    const PlanetBody *match=find_body(w.m[3]);
    return match && draw_cloud(dev,match,min,vertices,start,triangles,hr);
}
