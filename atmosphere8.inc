/* The solid and glow meshes have separate transforms and LOD ladders.
   Keep the solid's measured radius and center only for this scene. */
typedef HullBounds PlanetBody;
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

static float body_radius(const float *center) {
    const PlanetBody *b=find_body(center);
    return b ? b->radius : 0;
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
    struct FxState *saved;
    HRESULT setup=fx9_cloud_begin((IUnknown*)dev,center,&saved), restore=S_FALSE;
    if (SUCCEEDED(setup)) {
        *hr=g_real_DIP(dev,D3DPT_TRIANGLELIST,min,vertices,start,triangles);
        restore=fx9_restore(saved);
        if (SUCCEEDED(*hr) && SUCCEEDED(restore)) { FX_RECORD(++frame_clouds); return 1; }
    }
    char msg[144];
    snprintf(msg,sizeof(msg),"FX cloud failed: setup=%08lx draw=%08lx restore=%08lx; use stock until reset\n",
             setup,SUCCEEDED(setup)?*hr:S_FALSE,restore);
    log_line(msg);
    cloud_disabled=1;
    return SUCCEEDED(setup);
}

/* Fixed function lights are world-space. A directional light describes
   traveling rays; the rim needs the opposite direction, toward the sun. */
static int dominant_light(IDirect3DDevice8 *dev, const float *center, float *sun, unsigned *enabled_mask) {
    float best=0;
    int slot=-1;
    unsigned mask=0;
    for (int i=0; i<8; ++i) {
        BOOL enabled=FALSE;
        D3DLIGHT8 light;
        if (FAILED(IDirect3DDevice8_GetLightEnable(dev,i,&enabled)) || !enabled ||
            FAILED(IDirect3DDevice8_GetLight(dev,i,&light))) continue;
        mask|=1u<<i;
        float power=light.Diffuse.r+light.Diffuse.g+light.Diffuse.b;
        float v[3];
        if (light.Type==D3DLIGHT_DIRECTIONAL) {
            v[0]=-light.Direction.x; v[1]=-light.Direction.y; v[2]=-light.Direction.z;
        } else if (light.Type==D3DLIGHT_POINT) {
            v[0]=light.Position.x-center[0]; v[1]=light.Position.y-center[1]; v[2]=light.Position.z-center[2];
            float dist=sqrtf(planet_dot(v,v));
            if (dist>light.Range) continue;
            float denom=light.Attenuation0+dist*(light.Attenuation1+dist*light.Attenuation2);
            if (denom>0) power/=denom;
        } else continue;
        float len=sqrtf(planet_dot(v,v));
        if (!(len>0 && isfinite(len) && power>best)) continue;
        best=power;
        slot=i;
        for (int j=0; j<3; ++j) sun[j]=v[j]/len;
    }
    if (enabled_mask) *enabled_mask=mask;
    return slot;
}

static int planet_light(IDirect3DDevice8 *dev,const float *center,float *sun) {
    return dominant_light(dev,center,sun,NULL);
}

static int prepare_shell(IDirect3DDevice8 *dev, ShellParams *p) {
    D3DMATRIX w, view, proj, wv, clip;
    DWORD color;
    if (FAILED(IDirect3DDevice8_GetTransform(dev,D3DTS_WORLD,&w)) ||
        FAILED(IDirect3DDevice8_GetTransform(dev,D3DTS_VIEW,&view)) ||
        FAILED(IDirect3DDevice8_GetTransform(dev,D3DTS_PROJECTION,&proj)) ||
        FAILED(IDirect3DDevice8_GetRenderState(dev,D3DRS_TEXTUREFACTOR,&color))) return 0;
    float radius=body_radius(w.m[3]);
    float sun[3]={0};
    int slot=planet_light(dev,w.m[3],sun);
    if (!radius || slot<0 || !(color & 0xffffff)) return 0;
    for (int i=0; i<3; ++i) {
        float s=sqrtf(planet_dot(w.m[i],w.m[i]));
        if (!(s>0 && isfinite(s))) return 0;
        p->sun[i]=planet_dot(w.m[i],sun)/s;
        for (int j=0; j<3; ++j) w.m[i][j]*=radius/s;
    }
    star_multiply(&wv,&w,&view);
    // Invert the orthogonal, uniformly scaled planet-to-view basis.
    for (int i=0; i<3; ++i) p->camera[i]=-planet_dot(wv.m[i],wv.m[3])/planet_dot(wv.m[i],wv.m[i]);
    float distance2=planet_dot(p->camera,p->camera);
    if (!(distance2>1.12f*1.12f && isfinite(distance2))) return 0;
    star_multiply(&clip,&wv,&proj);
    memcpy(p->clip,&clip,sizeof(clip));
    p->camera[3]=shell_inner;
    p->sun[3]=shell_strength;
    for (int i=0; i<3; ++i) p->tint[i]=((color>>(16-i*8))&255)/255.f;
    p->tint[3]=shell_thickness;
    return 1;
}

/* Replay before the tessellator restores the original buffers. This keeps
   the depth test, UV seam, base index and silhouette identical. */
static HRESULT planet_surface(IDirect3DDevice8 *dev, UINT min, UINT vertices, UINT start,
                              UINT triangles, int water) {
    HRESULT hr=g_real_DIP(dev,D3DPT_TRIANGLELIST,min,vertices,start,triangles);
    if (!water || FAILED(hr)) return hr;
    D3DMATRIX w;
    if (FAILED(IDirect3DDevice8_GetTransform(dev,D3DTS_WORLD,&w))) return hr;
    float sun[4]={0,0,0,reflection.intensity};
    if (planet_light(dev,w.m[3],sun)<0) return hr;
    struct FxState *saved;
    HRESULT setup=fx9_water_begin((IUnknown*)dev,sun,&saved);
    if (setup==S_FALSE) return hr;
    HRESULT draw=S_FALSE, restore=S_FALSE;
    if (SUCCEEDED(setup)) {
        draw=g_real_DIP(dev,D3DPT_TRIANGLELIST,min,vertices,start,triangles);
        restore=fx9_restore(saved);
    }
    char msg[160];
    if (FAILED(setup) || FAILED(draw) || FAILED(restore)) {
        snprintf(msg,sizeof(msg),"FX water failed setup=%08lx draw=%08lx restore=%08lx; bypass until reset\n",setup,draw,restore);
        log_line(msg);
        water_disabled=1;
    } else {
        FX_RECORD(++water_draws);
    }
    return hr;
}

#include "planet_mesh.inc"

/* Return true only if the draw was already issued. A failed
   classification or shader setup continues via the stock draw path. */
static int planet_draw(IDirect3DDevice8 *dev, UINT min, UINT vertices, UINT start, UINT triangles, HRESULT *hr) {
    if (min>9 || vertices<49 || vertices>944 || triangles>1680 || triangles%2 || start>46746) return 0;
    int shell=atmosphere_section(min,vertices,start,triangles);
    int body=body_section(min,vertices,start,triangles);
    if (!shell && !body && (vertices<84 || (start && start<5040))) return 0;
    DWORD fvf,v;
    if (FAILED(IDirect3DDevice8_GetVertexShader(dev,&fvf))) return 0;
#define AT_RS(k,x) (SUCCEEDED(IDirect3DDevice8_GetRenderState(dev,D3DRS_##k,&v)) && v == (x))
#define AT_TS(i,k,x) (SUCCEEDED(IDirect3DDevice8_GetTextureStageState(dev,i,D3DTSS_##k,&v)) && v == (x))
    if (fvf==0x212 && body) {
        int solid=AT_RS(ALPHABLENDENABLE,FALSE) && AT_RS(ZWRITEENABLE,TRUE) && AT_RS(LIGHTING,TRUE);
        if (solid) remember_body(dev);
        /* viz.mat alone adds diffuse texture alpha times specular. Do not
           treat ordinary surface detail, volcanic emission or lights as water. */
        int water=solid && reflect_enabled && reflection.intensity>0 && !water_disabled &&
            fx_scene!=g_ship_scene && AT_RS(ALPHATESTENABLE,FALSE) &&
            (AT_RS(ZENABLE,D3DZB_TRUE) || AT_RS(ZENABLE,D3DZB_USEW)) &&
            AT_TS(1,COLOROP,D3DTOP_MODULATEALPHA_ADDCOLOR) &&
            AT_TS(1,COLORARG1,D3DTA_CURRENT) && AT_TS(1,COLORARG2,D3DTA_SPECULAR) &&
            AT_TS(0,COLOROP,D3DTOP_MODULATE) && AT_TS(0,COLORARG1,D3DTA_TEXTURE) &&
            AT_TS(0,COLORARG2,D3DTA_DIFFUSE) && AT_TS(0,TEXCOORDINDEX,0) &&
            AT_TS(0,ALPHAOP,D3DTOP_SELECTARG1) && AT_TS(0,ALPHAARG1,D3DTA_TEXTURE);
        /* Use identical geometry for the surface and its subsequent light
           passes. A second pass on the coarse sphere would fail Z tests. */
        if (planet_smooth && draw_smooth_planet(dev,triangles,water,hr)) return 1;
        if (!water) return 0;
        *hr=planet_surface(dev,min,vertices,start,triangles,1);
        return 1;
    }
    if (fvf!=0x112 || !AT_RS(ALPHABLENDENABLE,TRUE) || !AT_RS(LIGHTING,TRUE) || !AT_RS(ZWRITEENABLE,FALSE) ||
        !AT_TS(0,COLOROP,D3DTOP_MODULATE)) return 0;
    DWORD restore=0, state=0, replace=0;
    if (shell && AT_RS(ZFUNC,D3DCMP_LESS) && AT_TS(0,TEXCOORDINDEX,D3DTSS_TCI_CAMERASPACENORMAL)) {
        if (AT_RS(DESTBLEND,D3DBLEND_INVSRCCOLOR) && AT_RS(SRCBLEND,D3DBLEND_ZERO) &&
            AT_RS(ALPHATESTENABLE,FALSE) && AT_TS(0,COLORARG1,D3DTA_DIFFUSE) &&
            AT_TS(0,COLORARG2,D3DTA_TEXTURE | D3DTA_ALPHAREPLICATE)) {
            FX_RECORD(++fx_masks);
            if (fx_atmo!=AT_MODERN || shell_disabled) return 0;
            state=D3DRS_DESTBLEND; replace=D3DBLEND_ONE; restore=D3DBLEND_INVSRCCOLOR;
        } else if (AT_RS(SRCBLEND,D3DBLEND_ONE) && AT_RS(DESTBLEND,D3DBLEND_ONE) &&
                   AT_TS(0,COLORARG1,D3DTA_TEXTURE | D3DTA_ALPHAREPLICATE) && AT_TS(0,COLORARG2,D3DTA_TFACTOR)) {
            FX_RECORD(++fx_glows);
            if (fx_atmo!=AT_MODERN || shell_disabled) return 0;
            ShellParams p;
            if (!prepare_shell(dev,&p)) return 0;
            struct FxState *saved;
            HRESULT setup=fx9_shell_begin((IUnknown*)dev,&p,&saved);
            HRESULT result=S_OK;
            if (SUCCEEDED(setup)) {
                *hr=g_real_DIP(dev,D3DPT_TRIANGLELIST,min,vertices,start,triangles);
                result=fx9_restore(saved);
                if (SUCCEEDED(*hr) && SUCCEEDED(result)) { FX_RECORD(++frame_shells; ++fx_modern); return 1; }
            }
            char msg[144];
            snprintf(msg,sizeof(msg),"FX shell failed: setup=%08lx draw=%08lx restore=%08lx; use BASE until reset\n",
                     setup,SUCCEEDED(setup)?*hr:S_FALSE,result);
            log_line(msg);
            shell_disabled=1;
            return SUCCEEDED(setup);
        }
    } else if (AT_RS(SRCBLEND,D3DBLEND_SRCALPHA) && AT_RS(DESTBLEND,D3DBLEND_ONE) &&
               AT_RS(ZFUNC,D3DCMP_LESSEQUAL) && AT_TS(0,COLORARG1,D3DTA_TEXTURE) && AT_TS(0,COLORARG2,D3DTA_DIFFUSE) &&
               AT_TS(1,TEXCOORDINDEX,D3DTSS_TCI_CAMERASPACENORMAL) && AT_TS(1,COLOROP,D3DTOP_MODULATE) &&
               AT_TS(1,COLORARG1,D3DTA_CURRENT) && AT_TS(1,COLORARG2,D3DTA_TEXTURE | D3DTA_ALPHAREPLICATE)) {
        D3DMATRIX w;
        if (FAILED(IDirect3DDevice8_GetTransform(dev,D3DTS_WORLD,&w))) return 0;
        const PlanetBody *match=find_body(w.m[3]);
        if (!match) return 0;
        FX_RECORD(++fx_cloud_draws);
        if (fx_clouds) return draw_cloud(dev,match,min,vertices,start,triangles,hr);
        state=D3DRS_SRCBLEND; replace=D3DBLEND_ZERO; restore=D3DBLEND_SRCALPHA;
    }
#undef AT_RS
#undef AT_TS
    if (!state || FAILED(IDirect3DDevice8_SetRenderState(dev,state,replace))) return 0;
    *hr=g_real_DIP(dev,D3DPT_TRIANGLELIST,min,vertices,start,triangles);
    if (FAILED(IDirect3DDevice8_SetRenderState(dev,state,restore))) {
        fx_atmo=AT_BASE; fx_clouds=1;
        log_line("FX planet: blend restore failed\n");
    }
    return 1;
}
