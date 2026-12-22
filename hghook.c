// Haegemonia Fix. The internal core build is for logs, not the menu.
#define HG_BUILD_ID NX_FIX_VERSION "-v342-stable"
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0600 /* InitOnceExecuteOnce */
#endif
#include <windows.h>
#include <d3d8.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include "postfx.h"
#include "nxremaster.h"

/* v62: BR panel draw-time compensation, design units (see my_SetTransform).
   Final user-verified value: 218.05 (the box-edge -> 16:9-edge move). */
#define BR_PANEL_SHIFT 218.05f
/* Screens artwork inset at 1080p: right 26 wide / 14 at 4:3, bottom 23. Match the other
   corners' five design units, including the atlas's transparent padding. */
#define HUD_MARGIN 5.f
#define BR_DX_169 (26.f-HUD_MARGIN*1.8f)
#define BR_DX_43 (14.f-HUD_MARGIN*1.8f)
#define BR_DY (23.f-HUD_MARGIN*1.8f)
#define BR_PX_PER_UNIT (1.3589f*960.f/400.f)
/* Back has its own atlas and screen camera. Measured gaps at 1080p. */
#define BACK_DX (17.f-HUD_MARGIN*1.8f)
#define BACK_DY (16.f-HUD_MARGIN*1.8f)

typedef HRESULT (WINAPI *tCreateDevice)(void* d3d8, UINT adapter, int devType,
    HWND focus, DWORD behavior, void* params, void** outdev);
typedef HRESULT (WINAPI *tSetTransform)(void* dev, int type, const float* m);
typedef HRESULT (WINAPI *tGetViewport)(void* dev, DWORD* vp);

static tCreateDevice g_real_CreateDevice = 0;
static tSetTransform g_real_SetTransform = 0;
static tGetViewport g_real_GetViewport = 0;
static CRITICAL_SECTION g_log_cs;
static char g_log_path[MAX_PATH];
static int g_log_ok = 0;

/* ---- v60 ship-container fix: state ---- */
typedef struct { DWORD k1, k2, k3; } shipkey_t;

static DWORD* g_pScreenW = 0;
static DWORD* g_pScreenH = 0;
static BYTE* g_exe = 0;
__attribute__((used)) static void* g_d3d8dev = 0;
__attribute__((used)) static DWORD g_last_scene = 0;
__attribute__((used)) static DWORD g_ship_scene = 0;
static shipkey_t g_shipkeys[64];
__attribute__((used)) static int g_shiprot[64];
__attribute__((used)) static int g_shipseen[64];
/* v92: moon-slot exclusion. The moon miniatures are static models that
   get NEW bucket positions on every planet selection (during the hold) -
   the static compensation then kicked in after 5 frames and shifted
   them one step right. Buckets first seen while the planet row is up
   are marked moon slots forever and never get the static comp. Newly
   visible system backgrounds are handled separately by alap_row. */
__attribute__((used)) static int g_shipmoon[64];
__attribute__((used)) static DWORD g_shiplastm[64];
__attribute__((used)) static int g_shipkeys_n = 0;
static float g_pick_shift;
static float g_shift;
static int msg_window_active(void);
static DWORD msg_strip_get(void);

static INIT_ONCE early_once=INIT_ONCE_STATIC_INIT;
static BOOL CALLBACK early_start(PINIT_ONCE once,PVOID param,PVOID *context);
static int new_ini;
static UINT (WINAPI *g_real_GetAdapterModeCount)(void*, UINT) = 0;
static HRESULT (WINAPI *g_real_EnumAdapterModes)(void*, UINT, UINT, void*) = 0;
static UINT WINAPI my_GetAdapterModeCount(void* d3d8, UINT adapter);
static HRESULT WINAPI my_EnumAdapterModes(void* d3d8, UINT adapter, UINT mode, void* out);

static void log_line(const char* s) {
    if (!g_log_ok) return;
    EnterCriticalSection(&g_log_cs);
    FILE* f = fopen(g_log_path, "a");
    if (f) { fputs(s, f); fclose(f); }
    LeaveCriticalSection(&g_log_cs);
}

#include "hook_common.inc"

/* HG selects the calling convention. HGA selects addresses (same units
   in each column); 1C shares most Steam ABIs but has its own layout. */
static int g_ru107,g_disc;
#define HG(loi,ru) (g_ru107 ? (ru) : (loi))
#define HGA(loi,ru,disc) (g_disc ? (disc) : HG(loi,ru))
#define SCREEN_RVA HGA(0x85127c,0x83a97c,0x849cbc)
#define DESIGN_RVA HGA(0x80a790,0x7f4790,0x803790)
#define TEXT_RVA   HGA(0x865d10,0x84f410,0x85e750)
#define HUD_RVA    HGA(0x868274,0x851960,0x860ca0)
#define MSG_RVA    HGA(0x86818c,0x851878,0x860bb8)
#define MOUSE_RVA  HGA(0x868030,0x851720,0x860a60)
#define DRAW_PLAIN HGA(0x4471f6,0x447529,0x44739b)
#define DRAW_INDEXED HGA(0x44728e,0x4475c9,0x447433)

static int calls_target(const BYTE *p,DWORD target) {
    DWORD rel;
    memcpy(&rel,p+1,4);
    return *p==0xe8 && (DWORD)(p+5)+rel==target;
}

/* v85: band hold-state (kept from the diag line): g_band_hold +
   g_row_ticks gate BOTH the pick mapping (pick_expand_a) and the
   moon-slot marking in my_SetTransform. g_row_ticks = GetTickCount()
   + 10000 on every transition - the 10s grace keeps the moon
   miniatures classified correctly while the moon hover happens after
   the button is UP. */
__attribute__((used)) static int g_band_hold;
__attribute__((used)) static DWORD g_row_ticks;
static void band_hold_update(float rawx);

static float left_frame_shift(float wide);
static float bl_z_delta(void);

/* Horizontal extension in 600-high design space, relative to the 16:9
   calibration. The HUD projection keeps its vertical field of view. */
static float hud_extension(void) {
    return g_pick_shift*(3.f/400.f);
}

/* Keep the engine's visibility tests on the stock 4:3 positions. The
   wide reference positions belong only in the device's WORLD copy. */
#define SCREEN_X 186.3332f
#define BACK_PIVOT (SCREEN_X+BACK_DX/BR_PX_PER_UNIT)
#define BACK_Z (-154.29404f-BACK_DY/BR_PX_PER_UNIT)
#define NAGY_X 91.05f

/* Steam 0x788788 hides each left panel by sliding it to X offset
   -250-index. Keep the native motion relative to the corrected edge.
   A system's index can differ from its compacted display row. */
static int left_panel_x(float x,float origin,int count) {
    return x<=origin+.1f && x>=origin-250.f-(count-1)-.1f;
}

/* Steam 0x7A03B4 sets the settled Alap2%d / SelectedAlap origin to
   (-890,1400,700-98*row) at scale 4.3. Include the original OBST pivot
   and local scale in the match. No mouse timing, slot history or selection
   state: a newly discovered row can first appear while the mouse is down. */
static int alap_row(const float *m) {
    float x=-890.f+7.274771f*4.3f;
    if (!left_panel_x(m[12],x,12) || fabsf(m[13]-1400.f)>.1f ||
        fabsf(fabsf(m[0])-1.019915f)>.002f || fabsf(m[5])>.002f) return -1;
    float first=700.f-.02907851f*4.3f;
    int row=(int)((first-m[14])/98.f+.5f);
    return row>=0 && row<12 && fabsf(m[14]-(first-98.f*row))<.1f ? row : -1;
}

/* Ship_01..03 and their selection frame use the large Alap mesh at
   scale 4. Match the observed panel origins before the rotation buckets:
   hover, a held mouse button or a full bucket array must not move them. */
static int nagy_row(const float *m) {
    if (!left_panel_x(m[12],-895.f+.002476811f*4,3) || fabsf(m[13]-1400.f)>.1f ||
        fabsf(fabsf(m[0])-1.41844f)>.002f || fabsf(m[5])>.002f) return -1;
    float first=-400.f-.02907851f*4;
    int row=(int)((first-m[14])/135.f+.5f);
    return row>=0 && row<3 && fabsf(m[14]-(first-135.f*row))<.1f ? row : -1;
}

static float corner_compensation(float depth) {
    return hud_extension()*240.f*(depth+400.f)/(1.3589f*960.f);
}

/* Options.BMOD submits loadfield and gfxfield at the same pivot, even
   when closed. One rests at 1% or a residual animation scale. Each
   panel's previous sibling is the other draw (possibly last frame).
   Keep both moving panels during the handoff and always keep full size. */
static int inactive_options_panel(const float *m) {
    static DWORD scene;
    static int open;
    if (fabsf(m[12]-23.02377f)>.001f || fabsf(m[13]+42.56520f)>.001f ||
        fabsf(m[14]-50.36983f)>.001f) return 0;
    float scale=m[0]/.901432f;
    if (!(scale>0.f && scale<1.001f) || fabsf(m[6]-scale*1.595324f)>.0001f ||
        fabsf(m[5])>.0001f || fabsf(m[10])>.0001f) return 0;
    int other_open=open && scene==g_last_scene;
    scene=g_last_scene;
    open=scale>=.999f;
    return !open && (scale<=.0101f || other_open);
}

static HRESULT WINAPI my_SetTransform(void* dev, int type, const float* m) {
    HRESULT hr;
    float m2[16];
    int corrected = 0;
    if (type==D3DTS_WORLD && m && inactive_options_panel(m)) {
        memcpy(m2,m,sizeof(m2));
        m2[12]=100000.f;
        return g_real_SetTransform(dev,type,m2);
    }
    /* v60: ship-container fix (the verified scheme):
       - the ship-panel SCENE's view shifts left (moves the rotating
         ships + TL display + everything in the scene),
       - STATIC models in the tight band (the v29-anchored corner
         buttons) get the OPPOSITE compensation on a matrix COPY,
       - rotating models (bucket change-count >= 3) are the ships:
         never compensated, and their scene = g_ship_scene.
       The game's matrix memory is never mutated (m2 copy only). */
    /* Before v278, loading the 16:9 pivots could lose the panels before
       SetTransform on a cold 4:3 mission. Back uses its own camera. */
    if (type==0x100 && m && fabsf(m[12]-BACK_PIVOT)<.01f && fabsf(m[13])<.01f &&
        fabsf(m[14]-BACK_Z)<.01f) {
        memcpy(m2,m,sizeof(m2));
        m2[12]+=72.f+(hud_extension()-1.f)*240.f/BR_PX_PER_UNIT;
        return g_real_SetTransform(dev,type,m2);
    }
    if (type == 0x100 && m && !IsBadReadPtr(m, 64) &&
        g_ship_scene && g_last_scene==g_ship_scene &&
        m[13] > -0.01f && m[13] < 0.01f &&
        m[14] > -250.0f && m[14] < -90.0f &&
        m[12] > -300.0f && m[12] < 400.0f) {
        memcpy(m2, m, sizeof(m2));
        m2[12]+=BR_PANEL_SHIFT*hud_extension();
        if (fabsf(m[12]-SCREEN_X)<.05f) {
            m2[12]+=(331.67f-SCREEN_X)*hud_extension();
            if (m[14]>-155.f && m[14]<-104.f) {
                float dx=BR_DX_43+(BR_DX_169-BR_DX_43)*hud_extension();
                m2[12]+=dx/BR_PX_PER_UNIT;
                m2[14]-=BR_DY/BR_PX_PER_UNIT;
            }
        }
        m = m2;
    }
    else if (type == 0x100 && m && !IsBadReadPtr(m, 64) &&
        m[12] > -1300.0f && m[12] < -100.0f &&
        m[13] > 1100.0f && m[13] < 1450.0f &&
         m[14] > -800.0f && m[14] < 800.0f &&
         m[0] < 3.0f && m[0] > -3.0f && m[5] < 3.0f && m[5] > -3.0f) {
        int small=alap_row(m)>=0;
        if (small || nagy_row(m)>=0) {
            memcpy(m2,m,sizeof(m2));
            m2[12]-=left_frame_shift(small ? 4.3f*84.78f : 4.f*NAGY_X);
            if (small) m2[14]-=4.3f*bl_z_delta();
            m2[12]+=corner_compensation(m[13]);
            /* Before the rotating models identify this scene, its camera
               hasn't yet applied the ship container's translation. */
            if (!g_ship_scene || g_last_scene!=g_ship_scene) m2[12]-=corner_compensation(1195.f);
            return g_real_SetTransform(dev,type,m2);
        }
        shipkey_t k;
        k.k1 = (DWORD)(m[12] / 32.0f);
        k.k2 = (DWORD)(m[13] / 32.0f);
        k.k3 = (DWORD)(m[14] / 32.0f);
        int slot = -1, i;
        for (i = 0; i < g_shipkeys_n; i++) {
            if (g_shipkeys[i].k1 == k.k1 && g_shipkeys[i].k2 == k.k2 && g_shipkeys[i].k3 == k.k3) {
                slot = i;
                break;
            }
        }
        DWORD mbits = (*(DWORD*)&m[0]) ^ (*(DWORD*)&m[5]);
        if (slot < 0 && g_shipkeys_n < 64) {
            slot = g_shipkeys_n++;
            g_shipkeys[slot] = k;
            g_shiprot[slot] = 0;
            g_shipseen[slot] = 0;
            g_shipmoon[slot] = (g_band_hold || GetTickCount() < g_row_ticks) ? 1 : 0;
            g_shiplastm[slot] = mbits;
        }
        if (slot >= 0) {
            if (g_shiplastm[slot] != mbits) {
                g_shiplastm[slot] = mbits;
                if (g_shiprot[slot] < 10) g_shiprot[slot]++;
            }
            if (g_shipseen[slot] < 200) g_shipseen[slot]++;
            if (g_shiprot[slot] >= 3) {
                /* rotating model = a ship: the scene rendering them = the
                   container. Sticky detection. */
                if (!g_ship_scene && g_last_scene) {
                    g_ship_scene = g_last_scene;
                }
            }
            else if (g_shipseen[slot] >= 5 && !g_shipmoon[slot]) {
                /* static model (corner buttons): compensate the scene
                   view shift back - pass a shifted copy to the device.
                   v92: moon slots (buckets born during the row phase)
                   are excluded - they follow the shifted view like the
                   ships. */
                memcpy(m2, m, sizeof(m2));
                m2[12] += corner_compensation(m[13]);
                m = m2;
            }
        }
    }
    if (type == 3 && m) {
        float ax = m[0] < 0 ? -m[0] : m[0];
        float ay = m[5] < 0 ? -m[5] : m[5];
        float mat_aspect = ay / (ax + 0.000001f);
        if (mat_aspect > 1.32f && mat_aspect < 1.35f && g_real_GetViewport && dev) {
            DWORD vp[6] = { 0 }; /* D3DVIEWPORT8 also writes MinZ and MaxZ */
            if (SUCCEEDED(g_real_GetViewport(dev, vp)) && vp[2] && vp[3]) {
                float va = (float)vp[2] / (float)vp[3];
                if (va > 1.34f) {
                    memcpy(m2, m, sizeof(m2));
                    m2[0] *= mat_aspect / va;
                    corrected = 1;
                }
            }
        }
    }
    hr = g_real_SetTransform(dev, type, corrected ? m2 : m);
    return hr;
}

/* Numbered and original backgroundsphere.BMOD, highest detail FSEC ranges.
   Keep both UV sets explicit across portrait shader / fixed-function
   transitions. starfield.mat uses texture factor and texture alpha, no
   vertex lighting. Only the vertex path changes, for one draw at a time. */
static DWORD g_star_vs;
static char g_cfg_path[MAX_PATH];
static volatile LONG layout_on_device;
static int device_layout(const D3DPRESENT_PARAMETERS *params);
#include "pacing.inc"
#include "borderless.inc"
static HRESULT (WINAPI *g_real_DIP)(IDirect3DDevice8*, D3DPRIMITIVETYPE,
                                    UINT, UINT, UINT, UINT);
#include "postfx8.inc"
static HRESULT (WINAPI *g_real_tss)(IDirect3DDevice8*, DWORD, D3DTEXTURESTAGESTATETYPE, DWORD);

/* Reflection slots are D/C/B/A. The original Backgroundsphere used in
   Yarbo has six faces, three sharing D, with gaps between index ranges. */
static int star_tile(UINT min, UINT vertices, UINT start, UINT triangles) {
    if (triangles==72) {
        switch (start) {
        case 0:    return min==0  && vertices==289 ? 0 : -1;
        case 678:  return min==7  && vertices==286 ? 0 : -1;
        case 1344: return min==1  && vertices==281 ? 0 : -1;
        case 2043: return min==2  && vertices==292 ? 1 : -1;
        case 2739: return min==6  && vertices==284 ? 2 : -1;
        case 3414: return min==12 && vertices==268 ? 3 : -1;
        default: return -1;
        }
    }
    if (!start) return min==0 && vertices==157 && triangles==90 ? 0 : -1;
    if (triangles!=40) return -1;
    /* Backgrnd_12 has different bounds for the last three sections. */
    switch (start) {
    case 270: return (min==5 && vertices==116) || (min==1 && vertices==122) ? 1 : -1;
    case 390: return (min==1 || min==2) && vertices==130 ? 2 : -1;
    case 510: return (min==3 && vertices==119) || (min==5 && vertices==112) ? 3 : -1;
    default: return -1;
    }
}

static void star_multiply(D3DMATRIX* out, const D3DMATRIX* a, const D3DMATRIX* b) {
    for (int i = 0; i < 4; ++i) {
        for (int j = 0; j < 4; ++j) {
            double x = 0;
            for (int k = 0; k < 4; ++k) x += (double)a->m[i][k] * b->m[k][j];
            out->m[i][j] = (float)x;
        }
    }
}

/* Material 1 in the four installed Planet meshes. See research/planet_materials.py. */
static int atmosphere_section(UINT min, UINT vertices, UINT start, UINT triangles) {
    if (vertices > 944 || vertices < 49 || min > 9 || triangles > 1680) return 0;
    static const WORD sections[][4] = {
        {0,944,0,1680}, {0,943,5040,1678}, {0,936,10074,1664}, {0,886,15066,1564},
        {0,825,19758,1442}, {0,649,24084,1096}, {0,457,27372,716}, {2,323,29520,458},
        {2,229,30894,276}, {2,176,31722,172}, {2,143,32238,110}, {2,126,32568,80},
        {2,110,32808,48}, {2,103,32952,34}, {4,99,33054,26}, {1,93,33132,16}, {1,90,33180,10},
        {0,939,5040,1670}, {0,889,10050,1570}, {0,819,14760,1432}, {0,641,19056,1078},
        {0,457,22290,716}, {0,312,24438,432}, {4,234,25734,282}, {4,186,26580,190},
        {9,139,27150,100}, {9,123,27450,70}, {5,113,27660,52}, {5,103,27816,34},
        {1,98,27918,26}, {1,97,27996,24}, {1,49,28068,10}
    };
    unsigned i;
    for (i=0; i<ARRAYSIZE(sections); ++i) {
        const WORD *s = sections[i];
        if (s[1] == vertices && s[2] == start && s[0] == min && s[3] == triangles) break;
    }
    return i != ARRAYSIZE(sections);
}

static int surface_filter_begin(IDirect3DDevice8 *dev,FilterState *saved) {
    if (!af_level || dev!=g_d3d8dev || !fx_ready || !fx_scene || fx_star!=fx_scene ||
        fx_scene==g_ship_scene || fx_done) return 0;
    unsigned stages=fx9_filter_begin((IUnknown*)dev,af_level,saved,log_line);
    if (!stages) return 0;
    FX_RECORD(++af_draws; af_stages+=stages);
    reflection.paint_af=(saved->mask&1) ? af_level : 0;
    return 1;
}

static void surface_filter_end(FilterState *saved) {
    reflection.paint_af=0;
    if (!fx9_filter_end(saved)) {
        af_level=0;
        log_line("FX AF restore failed; using native filters until reset\n");
    }
}

#include "atmosphere8.inc"
#include "reflections8.inc"
#include "corvette8.inc"
#include "glass8.inc"

static int sky_material(IDirect3DDevice8 *dev) {
    DWORD v;
#define SKY_TSS(stage,key,expected) (SUCCEEDED(IDirect3DDevice8_GetTextureStageState(dev,stage,D3DTSS_##key,&v)) && v==(expected))
    return SKY_TSS(0,COLOROP,D3DTOP_MODULATE) && SKY_TSS(0,COLORARG1,D3DTA_TEXTURE) &&
           SKY_TSS(0,COLORARG2,D3DTA_TFACTOR) && SKY_TSS(0,ALPHAOP,D3DTOP_SELECTARG1) &&
           SKY_TSS(0,ALPHAARG1,D3DTA_TEXTURE) && SKY_TSS(1,COLORARG1,D3DTA_CURRENT) &&
           SKY_TSS(1,COLORARG2,D3DTA_TEXTURE) && SKY_TSS(2,COLOROP,D3DTOP_DISABLE);
#undef SKY_TSS
}

/* Keep the PNG fingerprint result on the texture, never a raw pointer
   across frames. A new upload gets its own check. */
static int panel_texture(IDirect3DDevice8 *dev) {
    static const GUID key={0x51dc317e,0xee10,0x47e8,{0xb9,0x21,0xef,0x43,0x25,0xfd,0x31,0x62}};
    DWORD fvf;
    if (FAILED(IDirect3DDevice8_GetVertexShader(dev,&fvf)) || fvf!=0x112) return 0;
    IDirect3DBaseTexture8 *base=NULL;
    if (FAILED(IDirect3DDevice8_GetTexture(dev,0,&base)) || !base) return 0;
    IDirect3DTexture8 *tex=(IDirect3DTexture8*)base;
    D3DSURFACE_DESC desc;
    int id=0;
    if (IDirect3DBaseTexture8_GetType(base)!=D3DRTYPE_TEXTURE ||
        FAILED(IDirect3DTexture8_GetLevelDesc(tex,0,&desc)) || desc.Format!=D3DFMT_A8R8G8B8 ||
        desc.Width!=desc.Height || desc.Pool!=D3DPOOL_MANAGED) goto done;
    DWORD bytes=sizeof(id);
    if (SUCCEEDED(IDirect3DTexture8_GetPrivateData(tex,&key,&id,&bytes))) goto done;
    if (panel_attempts>=32) goto done;
    ++panel_attempts;
    D3DLOCKED_RECT lock;
    if (FAILED(IDirect3DTexture8_LockRect(tex,0,&lock,NULL,D3DLOCK_READONLY))) goto done;
    id=lock.pBits && lock.Pitch>=(int)desc.Width*4 ?
        ui_panel_match(lock.pBits,lock.Pitch,desc.Width) : 0;
    IDirect3DTexture8_UnlockRect(tex,0);
    IDirect3DTexture8_SetPrivateData(tex,&key,&id,sizeof(id),0);
done:
    IDirect3DBaseTexture8_Release(base);
    return id;
}

/* AGrad_NL requests anisotropic minification and linear mip filtering even
   outside the world pass. Select base-only bilinear on these three draws;
   restore through the original setter so the game cache stays coherent. */
static int panel_draw(IDirect3DDevice8 *dev,HRESULT *result) {
    if (!(filter_caps.flags&D3DPTFILTERCAPS_MINFLINEAR) || !(filter_caps.flags&D3DPTFILTERCAPS_MAGFLINEAR)) return 0;
    int id=panel_texture(dev);
    if (id<1 || id>3) return 0;
    static const D3DTEXTURESTAGESTATETYPE keys[]={D3DTSS_MINFILTER,D3DTSS_MAGFILTER,D3DTSS_MIPFILTER};
    static const DWORD desired[]={D3DTEXF_LINEAR,D3DTEXF_LINEAR,D3DTEXF_NONE};
    DWORD saved[ARRAYSIZE(keys)];
    unsigned i=0;
    for (;i<ARRAYSIZE(keys);i++) {
        if (FAILED(IDirect3DDevice8_GetTextureStageState(dev,0,keys[i],&saved[i]))) break;
        if (saved[i]!=desired[i] && FAILED(g_real_tss(dev,0,keys[i],desired[i]))) break;
    }
    int ready=i==ARRAYSIZE(keys);
    if (ready) {
        FX_RECORD(panel_seen|=1u<<id);
        *result=g_real_DIP(dev,D3DPT_TRIANGLELIST,0,4,0,2);
    }
    while (i) {
        --i;
        if (saved[i]!=desired[i] && FAILED(g_real_tss(dev,0,keys[i],saved[i])))
            log_line("Ship panel: sampler restore failed\n");
    }
    return ready;
}

static HRESULT scene_draw(IDirect3DDevice8* dev, D3DPRIMITIVETYPE type,
        UINT min, UINT vertices, UINT start, UINT triangles, int tile) {
    DWORD fvf, op;
    D3DMATRIX world, view, proj, wv, wvp, constants, saved;
    HRESULT hr;
    if (fx_ready && fx_scene && dev == g_d3d8dev && type == D3DPT_TRIANGLELIST) {
        if (planet_draw(dev,min,vertices,start,triangles,&hr)) return hr;
        if (reflect_active() && reflect_hull(dev,min,vertices,start,triangles,0,&hr)) return hr;
    }
    if (dev != g_d3d8dev || !g_star_vs || type != D3DPT_TRIANGLELIST ||
        tile<0 ||
        FAILED(IDirect3DDevice8_GetVertexShader(dev, &fvf)) || fvf != 0x212 ||
        FAILED(IDirect3DDevice8_GetTextureStageState(dev, 1, D3DTSS_COLOROP, &op)) ||
        op != D3DTOP_MODULATEALPHA_ADDCOLOR) goto original;

    if (fx_scene && fx_ready && !fx_star && fx_resume) fx_begin_world(dev);
    if (fx_scene) fx_star = fx_scene;
    if (fx_ready && fx_scene && (reflect_active() || (triangles==90 && fx.smooth_background)) && sky_material(dev)) {
        fx9_sky_tile((IUnknown *)dev,tile);
    }
    /* Read the effective matrices, including the widescreen correction.
       Never reuse another scene's camera or freeze player zoom. */
    if (FAILED(IDirect3DDevice8_GetTransform(dev, D3DTS_WORLD, &world)) ||
        FAILED(IDirect3DDevice8_GetTransform(dev, D3DTS_VIEW, &view)) ||
        FAILED(IDirect3DDevice8_GetTransform(dev, D3DTS_PROJECTION, &proj)) ||
        FAILED(IDirect3DDevice8_GetVertexShaderConstant(dev, 0, &saved, 4))) goto failed;
    star_multiply(&wv, &world, &view);
    star_multiply(&wvp, &wv, &proj);
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j) constants.m[i][j] = wvp.m[j][i];

    if (FAILED(IDirect3DDevice8_SetVertexShader(dev, g_star_vs)) ||
        FAILED(IDirect3DDevice8_SetVertexShaderConstant(dev, 0, &constants, 4))) {
        IDirect3DDevice8_SetVertexShaderConstant(dev, 0, &saved, 4);
        IDirect3DDevice8_SetVertexShader(dev, fvf);
        goto failed;
    }
    struct FxState *sky=NULL;
    if (fx_scene && fx_ready && !sky_disabled && sky_correction_requested() && sky_material(dev)) {
        /* Only the numbered skies have the 40-triangle belt's cap projection. */
        HRESULT setup=fx9_sky_begin((IUnknown*)dev,&fx,triangles==40,&sky);
        if (FAILED(setup)) {
            sky_disabled=1;
            log_line("FX sky shader unavailable; using original levels until reset\n");
        }
    }
    hr = g_real_DIP(dev, type, min, vertices, start, triangles);
    if (sky) {
        HRESULT restore=fx9_restore(sky);
        if (FAILED(restore) || FAILED(hr)) {
            sky_disabled=1;
            log_line("FX sky draw or restore failed; disabling sky levels until reset\n");
            if (FAILED(hr) && SUCCEEDED(restore)) hr=g_real_DIP(dev,type,min,vertices,start,triangles);
        } else FX_RECORD(++sky_draws);
    }
    HRESULT restored = IDirect3DDevice8_SetVertexShaderConstant(dev, 0, &saved, 4);
    if (FAILED(IDirect3DDevice8_SetVertexShader(dev, fvf)) || FAILED(restored) || FAILED(hr)) {
        log_line("== StarUV: draw or restore failed, disabling shader ==\n");
        IDirect3DDevice8_DeleteVertexShader(dev, g_star_vs);
        g_star_vs = 0;
    }
    return hr;
failed:
    IDirect3DDevice8_DeleteVertexShader(dev, g_star_vs);
    g_star_vs = 0;
    log_line("== StarUV: device state unavailable, using original draws ==\n");
original:
    return g_real_DIP(dev, type, min, vertices, start, triangles);
}

/* The engine caches material states. Enclose all paths through scene_draw,
   including generated planet meshes and the native fallback, in one scope. */
static HRESULT WINAPI star_draw(IDirect3DDevice8* dev,D3DPRIMITIVETYPE type,
                                 UINT min,UINT vertices,UINT start,UINT triangles) {
    HRESULT hr;
    fx_finish_rings(dev);
    if (soft_ready(dev) && soft_indexed(dev,type,min,vertices,start,triangles,&hr)) return hr;
    if (dev==g_d3d8dev && type==D3DPT_TRIANGLELIST && g_real_tss &&
        glass_draw(dev,min,vertices,start,triangles,&hr)) return hr;
    if (dev==g_d3d8dev && fx_ready && reflect_enabled && type==D3DPT_TRIANGLELIST &&
        corvette_section(min,vertices,start,triangles) && corvette_draw(dev,min,vertices,start,triangles,&hr)) return hr;
    if (dev==g_d3d8dev && type==D3DPT_TRIANGLELIST && !min && vertices==4 && !start && triangles==2 &&
        g_real_tss && g_ship_scene && g_ship_scene==fx_scene && panel_draw(dev,&hr)) return hr;
    FilterState saved;
    int tile=star_tile(min,vertices,start,triangles);
    int filtered=(type==D3DPT_TRIANGLELIST || type==D3DPT_TRIANGLESTRIP) &&
                  tile<0 && surface_filter_begin(dev,&saved);
    hr=scene_draw(dev,type,min,vertices,start,triangles,tile);
    if (filtered) surface_filter_end(&saved);
    return hr;
}

static void install_star_uv(IDirect3DDevice8* dev) {
    static const DWORD decl[] = {
        D3DVSD_STREAM(0), D3DVSD_REG(0, D3DVSDT_FLOAT3), D3DVSD_REG(3, D3DVSDT_FLOAT3),
        D3DVSD_REG(7, D3DVSDT_FLOAT2), D3DVSD_REG(8, D3DVSDT_FLOAT2), D3DVSD_END()
    };
    static const DWORD shader[] = {
        D3DVS_VERSION(1,1),
        D3DSIO_M4x4, 0xc00f0000, 0x90e40000, 0xa0e40000, /* m4x4 oPos, v0, c0 */
        D3DSIO_MOV,  0xe0030000, 0x90e40007,             /* mov oT0.xy, v7 */
        D3DSIO_MOV,  0xe0030001, 0x90e40008,             /* mov oT1.xy, v8 */
        D3DSIO_MOV,  0xe0070002, 0x90e40000,             /* mov oT2.xyz, v0: sky mesh position */
        D3DVS_END()
    };
    DWORD oldp, handle = 0;
    IDirect3DDevice8Vtbl* vt = dev->lpVtbl;
    g_star_vs = 0;
    if (FAILED(IDirect3DDevice8_CreateVertexShader(dev, decl, shader, &handle, 0)) || !handle) {
        log_line("== StarUV: shader unavailable, using original draws ==\n");
        return;
    }
    if (vt->DrawIndexedPrimitive != star_draw) {
        if (!VirtualProtect(&vt->DrawIndexedPrimitive, sizeof(void*), PAGE_READWRITE, &oldp)) {
            IDirect3DDevice8_DeleteVertexShader(dev, handle);
            return;
        }
        g_real_DIP = vt->DrawIndexedPrimitive;
        vt->DrawIndexedPrimitive = star_draw;
        VirtualProtect(&vt->DrawIndexedPrimitive, sizeof(void*), oldp, &oldp);
    }
    g_star_vs = handle;
}

/* Preserve the installed d3d9proxy's tci=1 rule without the capture proxy.
   d3d8to9 forwards these two stage states unchanged. Track the game's
   requested index, not our override. Other COUNT2 passes animate planets. */
static DWORD g_stage1_index;

/* LOI initializes MAXANISOTROPY with float bits (Steam 0x43BF0E).
   Correct the type before clamping. Older drivers can support anisotropic
   minification without magnification, or neither. Never assume a vendor. */
static DWORD stage_filter(FilterCaps caps,D3DTEXTURESTAGESTATETYPE state,DWORD value) {
    if (state==D3DTSS_MAXANISOTROPY)
        return filter_maximum(value,caps.maximum);
    if (state==D3DTSS_MIPFILTER) {
        if (value==D3DTEXF_LINEAR && !(caps.flags&D3DPTFILTERCAPS_MIPFLINEAR)) value=D3DTEXF_POINT;
        if (value==D3DTEXF_POINT && !(caps.flags&D3DPTFILTERCAPS_MIPFPOINT)) value=D3DTEXF_NONE;
    } else if (state==D3DTSS_MINFILTER || state==D3DTSS_MAGFILTER) {
        int mag=state==D3DTSS_MAGFILTER;
        DWORD af=mag ? D3DPTFILTERCAPS_MAGFANISOTROPIC : D3DPTFILTERCAPS_MINFANISOTROPIC;
        DWORD linear=mag ? D3DPTFILTERCAPS_MAGFLINEAR : D3DPTFILTERCAPS_MINFLINEAR;
        if (value==D3DTEXF_ANISOTROPIC && (caps.maximum<2 || !(caps.flags&af))) value=D3DTEXF_LINEAR;
        if (value==D3DTEXF_LINEAR && !(caps.flags&linear)) value=D3DTEXF_POINT;
    }
    return value;
}

static HRESULT WINAPI set_stage_state(IDirect3DDevice8* dev, DWORD stage,
        D3DTEXTURESTAGESTATETYPE state, DWORD value) {
    if (dev==g_d3d8dev) {
        if (!stage && state==D3DTSS_MAXANISOTROPY && value==0x3f800000)
            log_line("Graphics: corrected MAXANISOTROPY 3F800000 -> 1\n");
        value=stage_filter(filter_caps,state,value);
    }
    if (dev == g_d3d8dev && stage == 1) {
        if (state == D3DTSS_TEXCOORDINDEX) g_stage1_index = value;
        if (state == D3DTSS_TEXTURETRANSFORMFLAGS && value == D3DTTFF_COUNT2 &&
            g_stage1_index == D3DTSS_TCI_CAMERASPACEREFLECTIONVECTOR) {
            g_real_tss(dev, 1, D3DTSS_TEXCOORDINDEX, 1);
            value = D3DTTFF_DISABLE;
        }
    }
    return g_real_tss(dev, stage, state, value);
}

/* The skinned space monster switches a mixed device to software VP.
   On return the wrapper reports UV0 but hardware can still generate the
   previous glow's camera normals. Repeating UV0 alone is a cached no-op.
   Force a real change, then restore the two material inputs without
   touching the game's state cache or the stage-1 reflection tracker. */
static HRESULT (WINAPI *real_render_state)(IDirect3DDevice8*,D3DRENDERSTATETYPE,DWORD);
static HRESULT WINAPI monster_render_state(IDirect3DDevice8 *dev,D3DRENDERSTATETYPE state,DWORD value) {
    DWORD software;
    if (state!=D3DRS_SOFTWAREVERTEXPROCESSING || value || dev!=g_d3d8dev ||
        FAILED(IDirect3DDevice8_GetRenderState(dev,state,&software)) || !software)
        return real_render_state(dev,state,value);

    HRESULT hr=real_render_state(dev,state,value);
    if (FAILED(hr)) return hr;
    for (DWORD stage=0;stage<2;stage++) {
        DWORD index;
        if (FAILED(IDirect3DDevice8_GetTextureStageState(dev,stage,D3DTSS_TEXCOORDINDEX,&index))) continue;
        if (SUCCEEDED(g_real_tss(dev,stage,D3DTSS_TEXCOORDINDEX,index ? 0 : 1)) &&
            FAILED(g_real_tss(dev,stage,D3DTSS_TEXCOORDINDEX,index))) {
            static int warned;
            if (!warned) { warned=1; log_line("Space monster: texture coordinate restore failed\n"); }
        }
    }
    return hr;
}

static HRESULT WINAPI my_CreateDevice(void* d3d8, UINT adapter, int devType,
        HWND focus, DWORD behavior, void* params, void** outdev) {
    HRESULT hr = border_create(d3d8, adapter, devType, focus, behavior, params, outdev);
    if (SUCCEEDED(hr) && outdev && *outdev) {
        int main_layout=device_layout(params);
        g_d3d8dev = *outdev;
        void** vtbl = *(void***)*outdev;
        DWORD oldp;
        if (!g_real_SetTransform) {
            g_real_SetTransform = (tSetTransform)vtbl[37];
            g_real_GetViewport = (tGetViewport)vtbl[41];
            VirtualProtect(&vtbl[37], 4, PAGE_READWRITE, &oldp);
            vtbl[37] = my_SetTransform;
            VirtualProtect(&vtbl[37], 4, oldp, &oldp);
        }
        g_stage1_index = 1;
        IDirect3DDevice8Vtbl* vt = ((IDirect3DDevice8*)*outdev)->lpVtbl;
        if (GetModuleHandleA("d3d9.dll") && vt->SetTextureStageState != set_stage_state &&
            VirtualProtect(&vt->SetTextureStageState, sizeof(void*), PAGE_READWRITE, &oldp)) {
            g_real_tss = vt->SetTextureStageState;
            vt->SetTextureStageState = set_stage_state;
            VirtualProtect(&vt->SetTextureStageState, sizeof(void*), oldp, &oldp);
        }
        if ((behavior & D3DCREATE_MIXED_VERTEXPROCESSING) &&
            vt->SetTextureStageState==set_stage_state && vt->SetRenderState!=monster_render_state &&
            VirtualProtect(&vt->SetRenderState,sizeof(void*),PAGE_READWRITE,&oldp)) {
            real_render_state=vt->SetRenderState;
            vt->SetRenderState=monster_render_state;
            VirtualProtect(&vt->SetRenderState,sizeof(void*),oldp,&oldp);
        }
        install_star_uv(*outdev);
        fx_install(*outdev);
        /* Keep the polling fallback for devices without a Reset hook. */
        InterlockedExchange(&layout_on_device,main_layout && vt->Reset==fx_reset);
    }
    return hr;
}
static void patch_text_spacing(BYTE *exe);
/* d3d8.def exposes this function to the game. The SDK symbol below is
   linked to the separately named, unmodified d3d8to9 renderer. */
IDirect3D8* WINAPI my_Direct3DCreate8(UINT sdkver) {
#ifndef HG_RENDER_TEST
    if (!g_exe) return Direct3DCreate8(sdkver);
    InitOnceExecuteOnce(&early_once,early_start,NULL,NULL);
#endif
    IDirect3D8 *d3d8=Direct3DCreate8(sdkver);
    if (d3d8) {
        void** vtbl = *(void***)d3d8;
        DWORD oldp;
        if (!g_real_CreateDevice) {
            if (g_exe) patch_text_spacing(g_exe);
            g_real_CreateDevice = (tCreateDevice)vtbl[15];
            VirtualProtect(&vtbl[15], 4, PAGE_READWRITE, &oldp);
            vtbl[15] = my_CreateDevice;
            VirtualProtect(&vtbl[15], 4, oldp, &oldp);
            InterlockedExchange(&layout_on_device,1);
        }
        if (!g_real_GetAdapterModeCount) {
            g_real_GetAdapterModeCount = (UINT (WINAPI*)(void*, UINT))vtbl[6];
            g_real_EnumAdapterModes = (HRESULT (WINAPI*)(void*, UINT, UINT, void*))vtbl[7];
            VirtualProtect(&vtbl[6], 4, PAGE_READWRITE, &oldp);
            vtbl[6] = my_GetAdapterModeCount;
            VirtualProtect(&vtbl[6], 4, oldp, &oldp);
            VirtualProtect(&vtbl[7], 4, PAGE_READWRITE, &oldp);
            vtbl[7] = my_EnumAdapterModes;
            VirtualProtect(&vtbl[7], 4, oldp, &oldp);
            char line[96];
            snprintf(line,sizeof(line),"== IDirect3D8 mode enumeration hooked (%u modes) ==\n",
                     my_GetAdapterModeCount(d3d8,0));
            log_line(line);
        }
    }
    return d3d8;
}

/* ---- ClipCursor: expand design-space clips to the full screen ---- */
static BOOL (WINAPI *g_real_ClipCursor)(const RECT*) = 0;

static BOOL WINAPI my_ClipCursor(const RECT* r) {
    if (border_window) {
        /* OnDeactivate restores the desktop clip saved at startup, not
           a render-space rectangle. Release it even before focus changes. */
        if ((DWORD)__builtin_return_address(0)==HGA(0x4f4066,0x4f2b1e,0x4f3c86)) return ClipCursor(NULL);
        return border_clip(r);
    }
    if (r && g_real_ClipCursor) {
        RECT r2 = *r;
        int w = r2.right - r2.left;
        int h = r2.bottom - r2.top;
        if (w > 0 && h > 0 && g_pScreenW && g_pScreenH && *g_pScreenH > 0) {
            /* any clip that spans the full screen height is a design-space
               confine (e.g. the centered 4:3 box [240..1680]); force full width */
            if (h >= (int)*g_pScreenH - 4) {
                if (r2.left != 0) r2.left = 0;
                if (r2.right != (int)*g_pScreenW) r2.right = (int)*g_pScreenW;
            }
        }
        return g_real_ClipCursor(&r2);
    }
    return g_real_ClipCursor ? g_real_ClipCursor(r) : 0;
}

static void patch_clipcursor(void* exe) {
    HMODULE u32 = GetModuleHandleA("user32.dll");
    if (!u32) return;
    g_real_ClipCursor = (BOOL (WINAPI*)(const RECT*))GetProcAddress(u32, "ClipCursor");
    if (!g_real_ClipCursor) return;
    IMAGE_DOS_HEADER* dos = (IMAGE_DOS_HEADER*)exe;
    IMAGE_NT_HEADERS* nt = (IMAGE_NT_HEADERS*)((BYTE*)exe + dos->e_lfanew);
    DWORD impRVA = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    IMAGE_IMPORT_DESCRIPTOR* imp = (IMAGE_IMPORT_DESCRIPTOR*)((BYTE*)exe + impRVA);
    int patched = 0;
    for (; imp->Name; imp++) {
        const char* dll = (const char*)((BYTE*)exe + imp->Name);
        if (_stricmp(dll, "user32.dll") != 0) continue;
        IMAGE_THUNK_DATA* thunk = (IMAGE_THUNK_DATA*)((BYTE*)exe + imp->FirstThunk);
        for (; thunk->u1.Function; thunk++) {
            if ((DWORD)thunk->u1.Function == (DWORD)g_real_ClipCursor) {
                DWORD oldp;
                VirtualProtect(thunk, 4, PAGE_READWRITE, &oldp);
                thunk->u1.Function = (ULONG_PTR)&my_ClipCursor;
                VirtualProtect(thunk, 4, oldp, &oldp);
                patched = 1;
            }
        }
    }
    log_line(patched ? "== ClipCursor IAT patched ==\n" : "== ClipCursor not found in IAT ==\n");
}

/* ---- SetCursorPos: clamp to the screen ---- */
static BOOL (WINAPI *g_real_SetCursorPos)(int, int) = 0;

static BOOL WINAPI my_SetCursorPos(int x, int y) {
    if (border_window) return border_set_cursor(x,y);
    if (g_pScreenW && g_pScreenH && *g_pScreenW > 0 && *g_pScreenH > 0) {
        if (x < 0) x = 0;
        if (y < 0) y = 0;
        if (x > (int)*g_pScreenW - 1) x = (int)*g_pScreenW - 1;
        if (y > (int)*g_pScreenH - 1) y = (int)*g_pScreenH - 1;
    }
    return g_real_SetCursorPos ? g_real_SetCursorPos(x, y) : 0;
}

static void patch_setcursorpos(void* exe) {
    HMODULE u32 = GetModuleHandleA("user32.dll");
    if (!u32) return;
    g_real_SetCursorPos = (BOOL (WINAPI*)(int, int))GetProcAddress(u32, "SetCursorPos");
    if (!g_real_SetCursorPos) return;
    IMAGE_DOS_HEADER* dos = (IMAGE_DOS_HEADER*)exe;
    IMAGE_NT_HEADERS* nt = (IMAGE_NT_HEADERS*)((BYTE*)exe + dos->e_lfanew);
    DWORD impRVA = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    IMAGE_IMPORT_DESCRIPTOR* imp = (IMAGE_IMPORT_DESCRIPTOR*)((BYTE*)exe + impRVA);
    int patched = 0;
    for (; imp->Name; imp++) {
        const char* dll = (const char*)((BYTE*)exe + imp->Name);
        if (_stricmp(dll, "user32.dll") != 0) continue;
        IMAGE_THUNK_DATA* thunk = (IMAGE_THUNK_DATA*)((BYTE*)exe + imp->FirstThunk);
        for (; thunk->u1.Function; thunk++) {
            if ((DWORD)thunk->u1.Function == (DWORD)g_real_SetCursorPos) {
                DWORD oldp;
                VirtualProtect(thunk, 4, PAGE_READWRITE, &oldp);
                thunk->u1.Function = (ULONG_PTR)&my_SetCursorPos;
                VirtualProtect(thunk, 4, oldp, &oldp);
                patched = 1;
            }
        }
    }
    log_line(patched ? "== SetCursorPos IAT patched ==\n" : "== SetCursorPos not found in IAT ==\n");
}

/* ScreenSelect and Back atlas fitting. Wide placement is draw-only. */
static HANDLE (WINAPI *g_real_CreateFileA)(LPCSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE) = 0;
static BOOL (WINAPI *g_real_ReadFile)(HANDLE, LPVOID, DWORD, LPDWORD, LPOVERLAPPED) = 0;
__attribute__((used)) static HANDLE g_brpanel_handle = 0;
__attribute__((used)) static HANDLE g_backpanel_handle = 0;

static int is_screenselect_path(LPCSTR p) {
    if (!p) return 0;
    const char* s = p;
    while (*s) s++;
    while (s > p && s[-1] != '\\' && s[-1] != '/') s--;
    return (_stricmp(s, "screenselect.BMOD") == 0);
}

/* v66: back.bmod = the BR panel's back arrow mesh (same authored OBST
   x float 186.3332 as the panel). Match the screenselect folder. */
static int is_screenselect_back_path(LPCSTR p) {
    if (!p) return 0;
    const char* s = p;
    while (*s) s++;
    if (s - p < 9) return 0;
    if (_strnicmp(s - 9, "back.bmod", 9) != 0) return 0;
    const char* q = p;
    while (*q) {
        if (_strnicmp(q, "screenselect", 12) == 0) return 1;
        q++;
    }
    return 0;
}

static float left_frame_shift(float wide) {
    /* Both frame sizes use depth 1800. Remove only the extra width from
       the calibrated 16:9 offset, keeping the edge inset even at 4:3.
       Screen center and corner compensation move right, the view left. */
    return wide-(1.f-hud_extension())*240.f*(2*1800-1595)/(1.3589f*960.f);
}

static float bl_z_delta(void) {
    /* v29: vertical driver for the TL panel = pos z (position is applied
       rotated: x->x, y->depth, z->vertical). y = 1.56 + 3.125*z (2.7->10,
       13.9->45). Target 8px -> z = 2.06. */
    return 2.06f;
}

/* TL contents at depth 1200 project at ~0.815 px/Z at 1080p. The system
   mesh sits ~3 px above its pivot. Lower the origins before animation,
   picking and hover projection; the separate Alap backgrounds anchor them. */
static int center_system_models(BYTE *exe) {
    enum { SYSTEM_DROP=10, ROW_DROP=6 };
    typedef struct { DWORD rva; BYTE offset,drop,code[11]; } Placement;
    static const Placement shared[]={
        {0x3a0bf8,1,SYSTEM_DROP,{0xb8,0x6c,2,0,0,0x2b,0x45,0x88,0x89,0x85,0x94}},
        {0x39d6fe,7,ROW_DROP,   {0x6b,0xd2,0x57,0xf7,0xda,0x81,0xc2,0x6c,2,0,0}},
        {0x39df33,7,ROW_DROP,   {0x6b,0xc9,0x57,0xf7,0xd9,0x81,0xc1,0x6c,2,0,0}},
        {0x39e74c,7,ROW_DROP,   {0x6b,0xc9,0x64,0xf7,0xd9,0x81,0xc1,0x58,2,0,0}} /* moons */
    };
    static const Placement russian[]={
        {0x394a31,1,SYSTEM_DROP,{0xb8,0x6c,2,0,0,0x2b,0x45,0x88,0x89,0x85,0x94}},
        {0x3915a0,6,ROW_DROP,   {0x6b,0xc0,0x57,0xf7,0xd8,0x05,0x6c,2,0,0,0x89}},
        {0x391dbb,7,ROW_DROP,   {0x6b,0xc9,0x57,0xf7,0xd9,0x81,0xc1,0x6c,2,0,0}},
        {0x3925cd,7,ROW_DROP,   {0x6b,0xc9,0x64,0xf7,0xd9,0x81,0xc1,0x58,2,0,0}}
    };
    Placement sites[ARRAYSIZE(shared)];
    memcpy(sites,HG(shared,russian),sizeof(sites));
    if (g_disc) for (unsigned i=0;i<ARRAYSIZE(sites);i++) sites[i].rva-=0x3e15;
    for (unsigned i=0;i<ARRAYSIZE(shared);i++)
        if (memcmp(exe+sites[i].rva,sites[i].code,sizeof(sites[i].code))) return 0;

    /* Acquire all three code pages before changing any immediate. */
    const DWORD pages[]={HGA(0x39d000,0x391000,0x399000),HGA(0x39e000,0x392000,0x39a000),HGA(0x3a0000,0x394000,0x39c000)};
    DWORD old[ARRAYSIZE(pages)],tmp;
    unsigned n=0;
    while (n<ARRAYSIZE(pages) && VirtualProtect(exe+pages[n],4096,PAGE_EXECUTE_READWRITE,&old[n])) n++;
    int ok=n==ARRAYSIZE(pages);
    if (ok) {
        for (unsigned i=0;i<ARRAYSIZE(shared);i++)
            exe[sites[i].rva+sites[i].offset]-=sites[i].drop;
        FlushInstructionCache(GetCurrentProcess(),exe+pages[0],0x4000);
    }
    while (n) {
        --n;
        VirtualProtect(exe+pages[n],4096,old[n],&tmp);
    }
    return ok;
}


static HANDLE WINAPI my_CreateFileA(LPCSTR name, DWORD acc, DWORD share,
        LPSECURITY_ATTRIBUTES sa, DWORD disp, DWORD flags, HANDLE tmpl) {
    HANDLE h = g_real_CreateFileA(name, acc, share, sa, disp, flags, tmpl);
    if (h != INVALID_HANDLE_VALUE && disp == OPEN_EXISTING && acc == GENERIC_READ &&
        !(flags & (FILE_FLAG_OVERLAPPED | FILE_FLAG_NO_BUFFERING | FILE_FLAG_DELETE_ON_CLOSE))) {
        DWORD saved = GetLastError();
        HANDLE replacement = ui_png_override(name, log_line);
        if (replacement != INVALID_HANDLE_VALUE) {
            CloseHandle(h);
            h = replacement;
        }
        SetLastError(saved);
    }
    /* A closed panel handle can be reused for a different file. */
    if (h==g_brpanel_handle) g_brpanel_handle=NULL;
    if (h==g_backpanel_handle) g_backpanel_handle=NULL;
    if (h != INVALID_HANDLE_VALUE && is_screenselect_path(name)) {
        g_brpanel_handle = h;
    }
    if (h != INVALID_HANDLE_VALUE && is_screenselect_back_path(name)) {
        g_backpanel_handle = h;
    }
    return h;
}

#include "engine_trails.inc"
#include "menu_visibility.inc"

/* Fit the stock 50x10 button quads to their sampled artwork before the
   pivot patches. Screens has a square atlas; Back uses a 2:1 atlas and
   keeps its lower edge fixed so the corner margin survives the resize. */
static int back_fitted;
static int fit_screen_select(BYTE *data, DWORD size, int back) {
    static const WORD screens[] = {1443,3283,5125,6965,8806,10645,
                                   12479,14314,15928,17764,19463,21296};
    static const WORD states[] = {0x1e4,0x4c8};
    const WORD *offsets=back ? states : screens;
    unsigned count=back ? ARRAYSIZE(states) : ARRAYSIZE(screens);
    float aspect=back ? 2.f : 1.f;
    if (size != (back ? 1796 : 22266) || memcmp(data,"OMOD",4)) return 0;
    DWORD hash = 2166136261u;
    for (DWORD i=0; i<size; ++i) hash = (hash ^ data[i])*16777619u;
    if (hash != (back ? 0xa95c7be1u : 0xadc36a25u)) return 0;
    for (unsigned i=0; i<count; ++i) {
        BYTE *vertices = data + offsets[i] + 20;
        float v[4][8]; /* XYZ, normal, UV; file offsets are unaligned */
        memcpy(v,vertices,sizeof(v));
        float width = v[1][0] - v[0][0];
        float half = 0.5f * width * (v[0][7]-v[2][7]) / ((v[1][6]-v[0][6])*aspect);
        float center = back ? v[0][1]+half : (v[0][1]+v[2][1])*0.5f;
        for (int j=0; j<4; ++j) {
            float y = j<2 ? center-half : center+half;
            memcpy(vertices+j*sizeof(v[0])+4,&y,sizeof(y));
        }
    }
    return 1;
}

static void settings_align_options(char *data,DWORD size);

/* Keep the translated C_OPT_64 lookup. Only shorten the stock English line. */
static void settings_event_label(char *data,DWORD size) {
    static const char key[]="[C_OPT_64]\r\n", old[]="RND event probability", label[]="Random events";
    const size_t len=sizeof(key)-1+sizeof(old)-1+2;
    for (size_t i=0;i+len<=size;i++) {
        if (data[i]!='[' || memcmp(data+i,key,sizeof(key)-1)) continue;
        char *text=data+i+sizeof(key)-1;
        if (!memcmp(text,old,sizeof(old)-1) && !memcmp(data+i+len-2,"\r\n",2)) {
            memcpy(text,label,sizeof(label)-1);
            memset(text+sizeof(label)-1,' ',sizeof(old)-sizeof(label));
        }
        break;
    }
}

static BOOL WINAPI my_ReadFile(HANDLE h, LPVOID buf, DWORD n, LPDWORD out, LPOVERLAPPED ov) {
    BOOL r = g_real_ReadFile(h, buf, n, out, ov);
    if (!r || !buf || !out || *out == 0) return r;
    if (!ov && *out==TRAIL_BYTES && trail_apply(buf,*out)) return r;
    if (!ov && menu_probe_hidden && hide_menu_probe(buf,*out)) return r;
    DWORD got = *out;
    if (!ov && got>=9 && got<=0x10000 && !memcmp(buf,"[Options]",9)) settings_align_options(buf,got);
    if (!ov && got>=11 && !memcmp(buf,"[H_S_M_013]",11)) settings_event_label(buf,got);
    if (got > 0x40000) got = 0x40000;
    if (h == g_brpanel_handle) {
        if (!ov) fit_screen_select(buf,got,0);
    }
    else if (h == g_backpanel_handle) {
        /* Back and back01 use the same OBST pivot, without a view shift. */
        BYTE* b = (BYTE*)buf;
        if (!ov && fit_screen_select(b,got,1)) back_fitted=1;
        for (DWORD i = 0; i + 4 <= got; i++) {
            if (memcmp(b+i,"\x4a\x55\x3a\x43",4)) continue;
            float x=SCREEN_X;
            if (i+12<=got && !memcmp(b+i+8,"\x46\x4b\x1a\xc3",4)) {
                float z;
                memcpy(&z,b+i+8,4);
                x+=BACK_DX/BR_PX_PER_UNIT;
                z-=BACK_DY/BR_PX_PER_UNIT;
                memcpy(b+i+8,&z,4);
            }
            memcpy(b+i,&x,4);
        }
    }
    return r;
}

static void patch_fileio(void* exe) {
    static int tried = 0;
    if (tried) return;
    tried = 1;
    HMODULE k32 = GetModuleHandleA("kernel32.dll");
    if (!k32) return;
    g_real_CreateFileA = (HANDLE (WINAPI*)(LPCSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE))
        GetProcAddress(k32, "CreateFileA");
    g_real_ReadFile = (BOOL (WINAPI*)(HANDLE, LPVOID, DWORD, LPDWORD, LPOVERLAPPED))
        GetProcAddress(k32, "ReadFile");
    if (!g_real_CreateFileA || !g_real_ReadFile) {
        log_line("== fileio: kernel32 hooks unavailable ==\n");
        return;
    }
    IMAGE_DOS_HEADER* dos = (IMAGE_DOS_HEADER*)exe;
    IMAGE_NT_HEADERS* nt = (IMAGE_NT_HEADERS*)((BYTE*)exe + dos->e_lfanew);
    DWORD impRVA = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    IMAGE_IMPORT_DESCRIPTOR* imp = (IMAGE_IMPORT_DESCRIPTOR*)((BYTE*)exe + impRVA);
    int p1 = 0, p2 = 0;
    for (; imp->Name; imp++) {
        const char* dll = (const char*)((BYTE*)exe + imp->Name);
        if (_stricmp(dll, "kernel32.dll") != 0) continue;
        IMAGE_THUNK_DATA* thunk = (IMAGE_THUNK_DATA*)((BYTE*)exe + imp->FirstThunk);
        for (; thunk->u1.Function; thunk++) {
            DWORD oldp;
            if ((DWORD)thunk->u1.Function == (DWORD)g_real_CreateFileA) {
                VirtualProtect(thunk, 4, PAGE_READWRITE, &oldp);
                thunk->u1.Function = (ULONG_PTR)&my_CreateFileA;
                VirtualProtect(thunk, 4, oldp, &oldp);
                p1 = 1;
            }
            else if ((DWORD)thunk->u1.Function == (DWORD)g_real_ReadFile) {
                VirtualProtect(thunk, 4, PAGE_READWRITE, &oldp);
                thunk->u1.Function = (ULONG_PTR)&my_ReadFile;
                VirtualProtect(thunk, 4, oldp, &oldp);
                p2 = 1;
            }
        }
    }
    char buf[100];
    _snprintf(buf, sizeof(buf), "== fileio IAT patched: CreateFileA=%d ReadFile=%d ==\n", p1, p2);
    log_line(buf);
}

/* Steam 447AD3 filters the results of slots 6/7 before building the
   graphics menu. Retain the 800x600 minimum and the lower aspect bound. */
static void patch_mode_caps(void* exe) {
    BYTE* p1 = (BYTE*)exe + HGA(0x47b66,0x47f15,0x47d0b);
    BYTE* p2 = (BYTE*)exe + HGA(0x47b73,0x47f22,0x47d18);
    DWORD oldp;
    if (*(DWORD*)p1 == 0x640) {
        VirtualProtect(p1, 4, PAGE_EXECUTE_READWRITE, &oldp);
        *(DWORD*)p1 = 0xF00;
        VirtualProtect(p1, 4, oldp, &oldp);
        log_line("== mode cap width 1600 -> 3840 patched ==\n");
    }
    if (*(DWORD*)p2 == 0x4B0) {
        VirtualProtect(p2, 4, PAGE_EXECUTE_READWRITE, &oldp);
        *(DWORD*)p2 = 2400;
        VirtualProtect(p2, 4, oldp, &oldp);
        log_line("== mode cap height 1200 -> 2400 patched ==\n");
    }
    /* the 4:3-only aspect filter: "test $0x41,%ah; jp reject" at
       0x447BCF rejects every ratio strictly above 4:3 -> NOP it so
       widescreen modes are accepted (the <4:3 reject stays). */
    BYTE* p3 = (BYTE*)exe + HGA(0x47bcf,0x47f7f,0x47d74);
    if (p3[0] == 0xF6 && p3[1] == 0xC4 && p3[2] == 0x41 &&
        p3[3] == 0x0F && p3[4] == 0x8A) {
        VirtualProtect(p3, 9, PAGE_EXECUTE_READWRITE, &oldp);
        for (int i = 0; i < 9; i++) p3[i] = 0x90;
        VirtualProtect(p3, 9, oldp, &oldp);
        log_line("== mode aspect filter (4:3-only) disabled ==\n");
    }
}

/* ---- SoundFix: DirectSound errors never kill the game ----
   See the v69 header. Three patches, all verified against byte
   signatures before writing, all idempotent (the re-patch loop
   re-runs them harmlessly). ---- */

static int g_cfg_soundfix = 1;   /* [SoundFix] SoundErrorFallbackEnabled */
static int g_sfx_warned = 0;
static int g_sfx_installed = 0;

__attribute__((used)) static void* g_sfx_init_bail = 0;    /* 0x5892D7 - init epilogue */
__attribute__((used)) static void* g_sfx_orig_581d27 = 0;  /* vanilla DS error handler */
__attribute__((used)) static void* g_sfx_nosound = 0;      /* &DAT_00c66fa0 */
__attribute__((used)) static void* g_sfx_retry_cont = 0;   /* 0x58923E */

/* runtime fatal fallback: log the game's own DirectSound message + the
   raw HRESULT + the return address of FUN_00581d27's caller (the exact
   failing call site), then set the sound-disabled flag; the game keeps
   running silently.
   EXCEPTION: the channel teardown/pause paths (FUN_0057da88's two call
   sites + FUN_0057dbce's) - Stop/SetCurrentPosition on a buffer that
   already died returns E_HANDLE on modern Windows. The channel is
   being torn down anyway, so the error is harmless: it is logged
   (rate-limited) and IGNORED - the sound is kept running. */
static DWORD g_sfx_ignored[16];   /* ignored-site return addresses logged */
static int g_sfx_ignored_n = 0;

static int sfx_teardown_site(DWORD ret) {
    return ret == HGA(0x57daf3,0x579e94,0x57bca3) || ret == HGA(0x57db27,0x579ec8,0x57bcd7) ||
           ret == HGA(0x57dc31,0x579fcf,0x57bde1);
}

/* 0x589E59 = FUN_00589ccb's SetNotificationPositions (the channel
   restart setup). On the modern WASAPI-backed dsound emulation it can
   return DSERR_INVALIDCALL for a freshly created buffer right after a
   device glitch even though the buffer itself is playable; the game's
   streaming fill polls GetCurrentPosition, so the channel works fine
   without notifications. Ignore ONLY this hr at this site and keep
   the sound. */
static int sfx_notify_site_ignorable(DWORD ret, int hr) {
    return ret == HGA(0x589e59,0x5860c5,0x588009) && hr == (int)0x88780032;
}

__attribute__((used, noinline)) static void sound_fatal_fallback(DWORD callersite, int hr,
                                                                const char* msg) {
    char buf[700];
    if (sfx_teardown_site(callersite) || sfx_notify_site_ignorable(callersite, hr)) {
        int known = 0;
        for (int i = 0; i < g_sfx_ignored_n; i++) {
            if (g_sfx_ignored[i] == callersite) { known = 1; break; }
        }
        if (!known) {
            if (g_sfx_ignored_n < 16) g_sfx_ignored[g_sfx_ignored_n++] = callersite;
            _snprintf(buf, sizeof(buf),
                "== SoundFix: teardown-site error IGNORED (sound kept): hr=0x%08X caller=0x%05X msg=\"%s\" ==\n",
                (unsigned)hr, (unsigned)(callersite - 0x400000),
                (msg && *msg) ? msg : "(unknown code)");
            log_line(buf);
        }
        return;
    }
    _snprintf(buf, sizeof(buf),
        "== SoundFix: DirectSound error hr=0x%08X caller=0x%05X msg=\"%s\" - sound disabled, game continues ==\n",
        (unsigned)hr, (unsigned)(callersite - 0x400000),
        (msg && *msg) ? msg : "(unknown code)");
    log_line(buf);
    if (g_exe) {
        BYTE* p = g_exe + HGA(0x866fa0,0x850690,0x85f9d0);
        DWORD oldp;
        VirtualProtect(p, 1, PAGE_READWRITE, &oldp);
        *p = 1;
        VirtualProtect(p, 1, oldp, &oldp);
    }
}

/* replaces the 4 fatal CALL 0x581d27 sites in the sound-server init.
   Entry state: ECX = this, [esp] = retaddr, [esp+4] = hr, [esp+8] = fatal.
   hr >= 0: tail into the vanilla handler (it does RET 8).
   hr < 0: set the sound-disabled flag, drop retaddr + args, jump to
   the init epilogue 0x5892D7 (POP EDI; MOV ESP,EBP; POP EBP; RET). */
__attribute__((naked)) static void stub_sound_init_check(void) {
    __asm__ volatile (
        "cmpl $0, 4(%esp)\n"
        "jge 1f\n"
        "movl _g_sfx_nosound, %eax\n"
        "movb $1, (%eax)\n"
        "popl %eax\n"
        "addl $8, %esp\n"
        "jmp *_g_sfx_init_bail\n"
        "1:\n"
        "jmp *_g_sfx_orig_581d27\n"
    );
}

/* replaces the CONTROLUNAVAIL retry tail at 0x58921B.
   Entry state: EAX = this (the 6-byte MOV right before the JMP into
   this stub). [this+4] = hr of the retry CreateSoundBuffer.
   hr >= 0: [this+0x1c] = 0 (the replaced tail's work) -> 0x58923E.
   hr < 0: sound-disabled flag -> init epilogue. */
__attribute__((naked)) static void stub_sound_retry_check(void) {
    __asm__ volatile (
        "cmpl $0, 4(%eax)\n"
        "jge 1f\n"
        "movl _g_sfx_nosound, %ecx\n"
        "movb $1, (%ecx)\n"
        "jmp *_g_sfx_init_bail\n"
        "1:\n"
        "movb $0, 0x1c(%eax)\n"
        "jmp *_g_sfx_retry_cont\n"
    );
}

/* 0x582D3F in the fatal branch of 0x581D27. Steam pushes two arguments
   and cleans them up. GOG NOPs both pushes, the call AND the cleanup.
   Both still format the message in the same EBP frame. Return to the
   edition's own cleanup, using only the common locals and arguments. */
__attribute__((naked)) static void stub_sound_fatal_msg(void) {
    __asm__ volatile (
        "leal -0x200(%ebp), %eax\n"
        "pushl %eax\n"
        "movl 8(%ebp), %ecx\n"
        "pushl %ecx\n"
        "movl 4(%ebp), %edx\n"
        "pushl %edx\n"
        "call _sound_fatal_fallback\n"
        "addl $12, %esp\n"
        "ret\n"
    );
}

static int write_call(BYTE *p,void *stub) {
    DWORD old,tmp,rel=(DWORD)stub-(DWORD)(p+5);
    if (!VirtualProtect(p,5,PAGE_EXECUTE_READWRITE,&old)) return 0;
    memcpy(p+1,&rel,4);
    p[0]=0xe8;
    FlushInstructionCache(GetCurrentProcess(),p,5);
    VirtualProtect(p,5,old,&tmp);
    return 1;
}

static int sfx_runtime(BYTE *exe,HgEdition edition) {
    BYTE *p=exe+(edition==HG_RU107 ? 0x17f069 : edition==HG_DISC ? 0x180eef : 0x182d3f);
    /* hg_loi_image verified the 14 bytes before p. Check the fatal flag
       branch, call/cleanup and common epilogue before using the frame. */
    if (memcmp(p-18,"\x85\xc9\x74\x16",4) || memcmp(p+8,"\x5f\x8b\xe5\x5d\xc2\x08\x00",7)) return 0;
    if ((edition==HG_STEAM || edition==HG_RU107 || edition==HG_DISC) && !memcmp(p,"\xe8\x89\x00\x00\x00\x83\xc4\x08",8))
        return write_call(p,stub_sound_fatal_msg);
    if (edition==HG_GOG && !memcmp(p,"\x90\x90\x90\x90\x90\x90\x90\x90",8))
        return write_call(p,stub_sound_fatal_msg);
    return 0;
}

static void patch_sound_fix(void* exe) {
    if (!g_cfg_soundfix) return;
    HgEdition edition=hg_loi_image(exe);
    if (!edition) return;
    DWORD base = (DWORD)exe;
    int ru=edition==HG_RU107;
    DWORD delta=edition==HG_DISC ? 0x1e50 : 0;
    g_sfx_init_bail = (void*)(base + (ru ? 0x18555b : 0x1892d7-delta));
    g_sfx_orig_581d27 = (void*)(base + (ru ? 0x17e057 : 0x181d27-delta));
    g_sfx_nosound = (void*)(base + (ru ? 0x850690 : edition==HG_DISC ? 0x85f9d0 : 0x866fa0));
    g_sfx_retry_cont = (void*)(base + (ru ? 0x1854c3 : 0x18923e - delta));
    int n = 0;

    /* 1) the init's four fatal handler calls -> check-and-bail stub */
    {
        static const DWORD shared[]={0x58917e,0x589239,0x589275,0x5892c7};
        static const DWORD russian[]={0x585403,0x5854be,0x5854fa,0x58554b};
        const DWORD *sites=ru ? russian : shared;
        for (int i = 0; i < 4; i++) {
            BYTE* p = (BYTE*)base + (sites[i] - 0x400000 - delta);
            if (!calls_target(p,(DWORD)g_sfx_orig_581d27)) continue;
            n+=write_call(p,stub_sound_init_check);
        }
    }

    /* 2) the CONTROLUNAVAIL retry tail (had NO error check at all) */
    {
        BYTE* p = (BYTE*)base + (ru ? 0x1854a0 : 0x18921b-delta);
        /* original 12 bytes: 8B 85 58 FF FF FF (mov eax,[ebp-0xA8])
           C6 40 1C 00 (mov byte [eax+0x1c],0) EB 17 (jmp 0x58923E) */
        if (p[0] == 0x8B && p[1] == 0x85 && p[2] == 0x58 && p[3] == 0xFF &&
            p[4] == 0xFF && p[5] == 0xFF && p[6] == 0xC6 && p[7] == 0x40 &&
            p[8] == 0x1C && p[9] == 0x00 && p[10] == 0xEB && p[11] == 0x17) {
            DWORD nrel = (DWORD)((BYTE*)&stub_sound_retry_check - (p + 11));
            BYTE nb[12];
            nb[0] = 0x8B; nb[1] = 0x85; nb[2] = 0x58; nb[3] = 0xFF;
            nb[4] = 0xFF; nb[5] = 0xFF;          /* mov eax,[ebp-0xA8] */
            nb[6] = 0xE9;                         /* jmp stub */
            *(DWORD*)(nb + 7) = nrel;
            nb[11] = 0x90;                        /* nop */
            DWORD oldp;
            if (VirtualProtect(p, 12, PAGE_EXECUTE_READWRITE, &oldp)) {
                memcpy(p,nb,sizeof(nb));
                FlushInstructionCache(GetCurrentProcess(),p,sizeof(nb));
                VirtualProtect(p, 12, oldp, &oldp);
                n++;
            }
        }
    }

    /* 3) fatal DirectSound status -> log + disable + return */
    n+=sfx_runtime(exe,edition);

    if (n) {
        g_sfx_installed = 1;
        char buf[80];
        _snprintf(buf, sizeof(buf), "== SoundFix installed: %d sites ==\n", n);
        log_line(buf);
    }
    else if (!g_sfx_installed && !g_sfx_warned) {
        g_sfx_warned = 1;
        log_line("== SoundFix: no sites patched (bytes changed?) ==\n");
    }
}

/* ---- EffectGuard: stale effect-event object skip (v71) ----
   See the v71 header. The call site 0x5CACD8 (obj->vtbl+0xEC, the
   protected effect-event pump) is re-targeted to a stub that skips
   objects whose event array [obj+0x34] or entry count [obj+0x14]
   look stale - the exact signature of the observed random AV. The
   protected method itself cannot be patched. ---- */

static int g_guard_logged = 0;

__attribute__((used, noinline)) static int sfx_guard_obj(DWORD obj) {
    if (!obj || obj < 0x10000 || obj > 0x7FFE0000 || IsBadReadPtr((void*)obj, 0x40))
        return 0;
    DWORD arr = *(DWORD*)(obj + 0x34);
    DWORD cnt = *(DWORD*)(obj + 0x14);
    if (arr < 0x10000 || arr > 0x7FFE0000 || cnt > 0x10000) {
        if (!g_guard_logged) {
            g_guard_logged = 1;
            char buf[160];
            _snprintf(buf, sizeof(buf),
                "== EffectGuard: skipped stale effect-event object 0x%X (arr=0x%X cnt=0x%X) ==\n",
                obj, arr, cnt);
            log_line(buf);
        }
        return 0;
    }
    return 1;
}

/* Entry: ECX = obj (thiscall), EAX = obj's vtable, [esp] = retaddr,
   [esp+4] = the pushed element arg. The vanilla method returns with
   a plain RET and leaves the element arg on the stack (the caller's
   0x138 call accounts for it) - the stub preserves that exactly. */
__attribute__((naked)) static void stub_5cacd8(void) {
    __asm__ volatile (
        "pushl %ecx\n"
        "call _sfx_guard_obj\n"
        "addl $4, %esp\n"
        "testl %eax, %eax\n"
        "jz 1f\n"
        "movl (%ecx), %eax\n"
        "call *0xec(%eax)\n"
        "ret\n"
        "1:\n"
        "xorl %eax, %eax\n"
        "ret\n"
    );
}

static void patch_effect_guard(void* exe) {
    BYTE* p = (BYTE*)exe + HGA(0x1cacd8,0x1c6ed8,0x1c9dd8);
    if (p[0] == 0xE8) return;   /* already patched */
    /* original: FF 90 EC 00 00 00 = CALL [EAX+0xEC] */
    if (p[0] != 0xFF || p[1] != 0x90 || p[2] != 0xEC ||
        p[3] != 0x00 || p[4] != 0x00 || p[5] != 0x00) {
        log_line("== EffectGuard: site bytes mismatch ==\n");
        return;
    }
    DWORD nrel = (DWORD)((BYTE*)&stub_5cacd8 - (p + 5));
    DWORD oldp;
    VirtualProtect(p, 6, PAGE_EXECUTE_READWRITE, &oldp);
    p[0] = 0xE8;
    *(DWORD*)(p + 1) = nrel;
    p[5] = 0x90;
    VirtualProtect(p, 6, oldp, &oldp);
    log_line("== EffectGuard installed ==\n");
}

/* The presentation fit works in both directions. Keep every index stable
   across display changes, including downsampling taller modes. */
typedef struct { int w,h; } WsMode;
static const WsMode popular_modes[]={
    {800,600}, {1024,768}, {1152,864},
    {1280,720}, {1280,800}, {1280,960}, {1360,768}, {1366,768},
    {1400,1050}, {1440,900}, {1440,1080}, {1600,900}, {1600,1200},
    {1680,1050}, {1920,1080}, {1920,1200}, {1920,1440},
    {2048,1536}, {2304,1440}, {2560,1440}, {2560,1600},
    {2880,1800}, {2880,2160}, {3200,1800}, {3200,2000},
    {3840,2160}, {3840,2400}
};

static int listed_mode(int w,int h) {
    for (UINT i=0;i<ARRAYSIZE(popular_modes);i++)
        if (w==popular_modes[i].w && h==popular_modes[i].h) return 1;
    return 0;
}

static UINT WINAPI my_GetAdapterModeCount(void* d3d8, UINT adapter) {
    return ARRAYSIZE(popular_modes);
}

static HRESULT WINAPI my_EnumAdapterModes(void* d3d8, UINT adapter, UINT mode, void* out) {
    if (!out || mode>=ARRAYSIZE(popular_modes)) return D3DERR_INVALIDCALL;
    WsMode m=popular_modes[mode];
    *(D3DDISPLAYMODE*)out=(D3DDISPLAYMODE){m.w,m.h,60,D3DFMT_X8R8G8B8};
    return D3D_OK;
}

/* Alt+F4 can exit the options screen before the native settings writer
   runs. Only commit a grid selection after the main device accepts it. */
static WsMode requested_mode;
static const char resolution_key[]="Software\\Digital Reality\\Haegemonia";

static LONG write_resolution(HKEY key,WsMode mode) {
    char x[16],y[16];
    snprintf(x,sizeof(x),"%d",mode.w);
    snprintf(y,sizeof(y),"%d",mode.h);
    LONG error=RegSetValueExA(key,"ResolutionX",0,REG_SZ,(const BYTE*)x,strlen(x)+1);
    if (error) return error;
    return RegSetValueExA(key,"ResolutionY",0,REG_SZ,(const BYTE*)y,strlen(y)+1);
}

static void commit_resolution(UINT width,UINT height) {
    WsMode mode=requested_mode;
    requested_mode=(WsMode){0};
    if ((DWORD)g_exe!=0x400000 || mode.w!=width || mode.h!=height || !listed_mode(mode.w,mode.h)) return;
    /* Use the same 32-bit registry view as the game's startup reader. */
    HKEY key;
    LONG error=RegOpenKeyExA(HKEY_LOCAL_MACHINE,resolution_key,0,KEY_READ|KEY_WRITE,&key);
    if (!error) {
        error=write_resolution(key,mode);
        RegCloseKey(key);
    }
    char line[100];
    snprintf(line,sizeof(line),"Resolution: applied %dx%d, registry status=%ld\n",mode.w,mode.h,error);
    log_line(line);
}

static void validate_reg_resolution(void) {
    RECT screen={0};
    if (borderless_enabled) border_monitor(&screen);
    WsMode fallback={1920,1080};
    if (listed_mode(screen.right-screen.left,screen.bottom-screen.top))
        fallback=(WsMode){screen.right-screen.left,screen.bottom-screen.top};
    HKEY hk = 0;
    char buf[64];
    DWORD cb, type;
    long r = RegOpenKeyExA(HKEY_LOCAL_MACHINE,resolution_key,0,KEY_READ|KEY_WRITE,&hk);
    if (r != 0) return;
    int w = 0, h = 0;
    cb = sizeof(buf);
    if (RegQueryValueExA(hk, "ResolutionX", 0, &type, (LPBYTE)buf, &cb) == 0 && type == 1)
        w = atoi(buf);
    cb = sizeof(buf);
    if (RegQueryValueExA(hk, "ResolutionY", 0, &type, (LPBYTE)buf, &cb) == 0 && type == 1)
        h = atoi(buf);
    if (!listed_mode(w,h)) {
        char line[160];
        LONG error=write_resolution(hk,fallback);
        snprintf(line,sizeof(line),"== resolution validation: %dx%d not in list -> %s %dx%d ==\n",
                 w,h,error ? "failed to set" : "set",fallback.w,fallback.h);
        log_line(line);
    }
    else {
        char l[160];
        _snprintf(l, sizeof(l),
            "== resolution validation: %dx%d ok ==\n", w, h);
        log_line(l);
    }
    RegCloseKey(hk);
}

/* ---- hghook.ini config (next to the game, re-read at each start) ---- */
static float g_cfg_line_factor = 0.85f;
static float g_cfg_letter_spacing = 1.0f;
static float g_cfg_word_spacing = 6.0f;
static float g_cfg_shift_factor = 1.004f;
static float g_cfg_shift_slack = 6.0f;
static float g_cfg_row_factor = 0.66f;
static float g_cfg_row4k = 1.8f;
static float g_cfg_cursor_scale = 0.5f;
static float g_cfg_icon_scale = 0.66f;
static int g_cfg_overlap_labels = 1;   /* 1 = allow starmap labels to overlap */
__attribute__((used)) static float g_rotation_boost = 3.2f;
__attribute__((used)) static float g_rotation_sens = 0.04f;

static float cfg_float(const char* sec, const char* key, float def) {
    char buf[64];
    GetPrivateProfileStringA(sec, key, "", buf, sizeof(buf), g_cfg_path);
    if (!buf[0]) return def;
    return (float)atof(buf);
}

static int load_config(void) {
    int created=0;
    if (game_file(g_cfg_path,"hghook.ini") && GetFileAttributesA(g_cfg_path)==INVALID_FILE_ATTRIBUTES &&
        GetLastError()==ERROR_FILE_NOT_FOUND) {
        FILE* f = fopen(g_cfg_path, "w");
        if (f) {
            fputs(
                "; Haegemonia: Legions of Iron - Widescreen Mod\n"
                "\n"
                "[Text]\n"
                "LineFactor=0.85\n"
                "; Extra letter spacing and space width in pixels before scaling.\n"
                "LetterSpacing=1.0\n"
                "WordSpacing=6.0\n"
                "\n"
                "[UI]\n"
                "ShiftFactor=1.004\n"
                "ShiftSlack=6\n"
                "; List row spacing at 1080p and adjustment for higher resolutions.\n"
                "RowFactor=0.66\n"
                "Row4K=1.8\n"
                "CursorScale=0.5\n"
                "IconScale=0.66\n"
                "\n[SoundFix]\n"
                "; Continue without audio if DirectSound fails.\n"
                "SoundErrorFallbackEnabled=1\n"
                "\n[Graphics]\n"
                "BorderlessWindow=1\nBorderlessNativeSize=0\nFPSCounterEnabled=0\n"
                "; 0 = off, 1 = VSync, 2 = VRR (enable in driver; caps FPS at refresh rate minus 3).\nSyncMode=0\n"
                "FPSCap=300\n\n"
                "EngineTrailFadeStart=10000\nEngineTrailFadeEnd=20000\n\n"
                "; Master switch for the effects below.\n"
                "GraphicsEnhancementsEnabled=1\nAntiAliasingEnabled=1\n"
                "; 1 = 2x MSAA, 2 = 4x MSAA.\nAntiAliasingQuality=2\n"
                "; 0 = trilinear, 2/4/8/16 = anisotropic filtering.\nAnisotropicFiltering=16\n"
                "SelfShadows=1\nAmbientOcclusion=1\nSoftParticleDistance=5.0\n\n"
                "AtmosphereMode=1\nPlanetClouds=1\n"
                "; Intensity: 0 to 2. Thickness: 0.01 to 0.10. Inner glow: 0 to 1.5.\n"
                "AtmosphereIntensity=0.85\nAtmosphereThickness=0.09\nAtmosphereInnerGlow=0.55\n"
                "; Surface detail: 0 = basic, 2 = medium, 3 = high.\nPlanetTessellation=3\n\n"
                "SkyPixelationFixEnabled=1\n"
                "SkyPremultiplyAlphaEnabled=1\nSkyBrightness=110\nSkyContrast=135\n\n"
                "BloomEnabled=1\nBloomIntensity=0.50\nBloomSpread=0.65\n"
                "BloomThreshold=0.8\nBloomSoftKnee=0.15\n\nReflectionIntensity=0.75\nReflectionsEnabled=1\n"
                "\n"
                "[QoL]\n"
                "; Show the animated menu probe.\nMainMenuProbeEnabled=1\n"
                "; Camera rotation response speed: 0.1 to 50.\n"
                "RotationBoost=3.2\n"
                "; Sensitivity: 0.025 to 4. Lower values require more mouse movement.\n"
                "RotationSens=0.04\n"
                "; Allow starmap labels to overlap.\n"
                "OverlappingLabels=1\n\n"
                "; Save a JPEG in Screenshots: F1 to F12, or 0 to disable.\nScreenshotKey=F10\n",f);
            created=!ferror(f);
            if (fclose(f)) created=0;
        }
    }
    g_cfg_line_factor = cfg_float("Text", "LineFactor", 0.85f);
    g_cfg_letter_spacing = cfg_float("Text", "LetterSpacing", 1.0f);
    g_cfg_word_spacing = cfg_float("Text", "WordSpacing", 6.0f);
    g_cfg_shift_factor = cfg_float("UI", "ShiftFactor", 1.004f);
    g_cfg_shift_slack = cfg_float("UI", "ShiftSlack", 6.0f);
    g_cfg_row_factor = cfg_float("UI", "RowFactor", 0.66f);
    g_cfg_row4k = cfg_float("UI", "Row4K", 1.8f);
    g_cfg_cursor_scale = cfg_float(cfg_section(g_cfg_path,"UI","Cursor"),"CursorScale",0.5f);
    g_cfg_icon_scale = cfg_float(cfg_section(g_cfg_path,"UI","Icons"),"IconScale",0.66f);
    menu_visibility_config(g_cfg_path);
    trail_config(g_cfg_path);
    const char *labels=cfg_section(g_cfg_path,"QoL","MapLabels");
    const char *camera=cfg_section(g_cfg_path,"QoL","RotationSmooth");
    g_cfg_overlap_labels = GetPrivateProfileIntA(labels,"OverlappingLabels",1,g_cfg_path);
    g_rotation_boost = cfg_float(camera,"RotationBoost",3.2f);
    if (g_rotation_boost < 0.1f) g_rotation_boost = 0.1f;
    if (g_rotation_boost > 50.0f) g_rotation_boost = 50.0f;
    g_rotation_sens = cfg_float(camera,"RotationSens",0.04f);
    if (g_rotation_sens < 0.025f) g_rotation_sens = 0.025f;
    if (g_rotation_sens > 4.0f) g_rotation_sens = 4.0f;
    g_cfg_soundfix = (int)GetPrivateProfileIntA("SoundFix", "SoundErrorFallbackEnabled", 1, g_cfg_path);
    fx_config(g_cfg_path);
    {
        char buf[MAX_PATH + 256];
        _snprintf(buf, sizeof(buf),
            "== CONFIG %s: Line=%.2f Letter=%.2f Word=%.2f Shift=%.3f+%.0f Row=%.2f/%.2f Cursor=%.2f Icon=%.2f Overlap=%d Rotation=x%.1f/s%.3f SoundFix=%d ==\n",
            g_cfg_path, g_cfg_line_factor, g_cfg_letter_spacing, g_cfg_word_spacing,
            g_cfg_shift_factor, g_cfg_shift_slack, g_cfg_row_factor, g_cfg_row4k,
            g_cfg_cursor_scale, g_cfg_icon_scale, g_cfg_overlap_labels,
            g_rotation_boost, g_rotation_sens, g_cfg_soundfix);
        log_line(buf);
    }
    return created;
}

/* ================= v86 flare occlusion restore =================
   The Steam exe's flare-occlusion compute FUN_00440226 is missing the
   start of the 32-bit-format compare block. GOG has it intact.
   This patch replaces the dead tail at 0x440525 ("MOV ECX,[EBP-0x10];
   XOR EDX,EDX") with a jump to occ_compute_stub, which replays the compare
   against the Steam stack layout:
   - pixel  = [ebp-0x10] (bounds-checked by the caller code)
   - window = [ebp-0x14..-0x12] low B/G/R, [ebp-0x18..-0x16] high
   - flag   = *(int*)[ebp+0x18]  (the 0xC5AC70 entry's flag dword)
   - x      = [ebp-0x8], width = [0xC5127C]
   On match: flag=1 (visible) + erase the marker (copy the neighbor
   pixel, same as GOG). Always continues the entry loop at 0x440648. */

__attribute__((used)) static void* g_occ_advance = (void*)0x440648;

__attribute__((naked, used)) static void occ_compute_stub(void) {
    __asm__ volatile (
        "pushal\n"
        "movl -0x10(%ebp), %eax\n"          /* pixel ptr */
        "movzbl -0x12(%ebp), %ecx\n"        /* R low */
        "movzbl 2(%eax), %edx\n"
        "cmpl %ecx, %edx\n"
        "jl 2f\n"
        "movzbl -0x16(%ebp), %ecx\n"        /* R high */
        "cmpl %ecx, %edx\n"
        "jg 2f\n"
        "movzbl -0x13(%ebp), %ecx\n"        /* G low */
        "movzbl 1(%eax), %edx\n"
        "cmpl %ecx, %edx\n"
        "jl 2f\n"
        "movzbl -0x17(%ebp), %ecx\n"        /* G high */
        "cmpl %ecx, %edx\n"
        "jg 2f\n"
        "movzbl -0x14(%ebp), %ecx\n"        /* B low */
        "movzbl (%eax), %edx\n"
        "cmpl %ecx, %edx\n"
        "jl 2f\n"
        "movzbl -0x18(%ebp), %ecx\n"        /* B high */
        "cmpl %ecx, %edx\n"
        "jg 2f\n"
        "movl 0x18(%ebp), %ecx\n"           /* flag array base */
        "movl $1, (%ecx)\n"                 /* flag = visible */
        "movl -0x8(%ebp), %ecx\n"           /* x */
        "movl 0xc5127c, %edx\n"             /* width */
        "decl %edx\n"
        "cmpl %edx, %ecx\n"
        "jz 1f\n"
        "movl 4(%eax), %ecx\n"              /* erase marker: copy right */
        "movl %ecx, (%eax)\n"
        "jmp 2f\n"
        "1:\n"
        "movl -4(%eax), %ecx\n"             /* erase marker: copy left */
        "movl %ecx, (%eax)\n"
        "2:\n"
        "popal\n"
        "jmp *_g_occ_advance\n"             /* loop advance (0x440648) */
    );
}

static void patch_occ_compute(BYTE *exe) {
    if (hg_loi_image(exe)!=HG_STEAM) return;
    static const BYTE want[9] = {0x8B, 0x4D, 0xF0, 0x33, 0xD2, 0x8B, 0xE5, 0x5D, 0xC3};
    /* Leave the unreachable RET tail intact for hg_loi_image. */
    patch_mid(exe,0x440525,occ_compute_stub,want,sizeof(want),"flare occlusion compute restored");
}

/* The engine also uses the pooled 1.0 for picker rows and glyph height,
   and 8.0 for menu animation. Redirect horizontal text reads only. Two
   width checks compute spaces as 7+1; keep their final +1 stock. */
static float space_before_padding;
static int redirect_text_advances(BYTE *exe) {
    enum { LETTER, SPACE, PADDED_SPACE };
    typedef struct { DWORD rva; BYTE kind, before[3], after[3]; } Advance;
    static const Advance shared[]={
        {0xf0389,LETTER,      {0xe8,0xd8,0x00},{0xd9,0x5d,0xe8}},
        {0xf03a0,PADDED_SPACE,{0xd9,0x45,0xe8},{0xd8,0x05,0x18}},
        {0xf0a2d,LETTER,      {0xff,0xd9,0x02},{0xd8,0x45,0xf8}},
        {0xf0a3e,SPACE,       {0xd9,0x45,0xf8},{0xd9,0x5d,0xf8}},
        {0xf1ba2,LETTER,      {0xe8,0xd8,0x02},{0xd9,0x9d,0x7c}},
        {0xf1bb3,PADDED_SPACE,{0xd9,0x45,0xe8},{0xd8,0x05,0x18}},
        {0xf2089,LETTER,      {0xff,0xd9,0x00},{0xd8,0x45,0xe8}},
        {0xf209a,SPACE,       {0xd9,0x45,0xe8},{0xd9,0x5d,0xe8}},
        {0xf243e,SPACE,       {0xd9,0x45,0xf0},{0xd9,0x5d,0xf0}},
        {0xf25bd,LETTER,      {0x98,0xd9,0x01},{0xd8,0x45,0xf0}},
        {0xf2732,LETTER,      {0xff,0xd9,0x02},{0xd8,0x45,0xf0}}
    };
    static const Advance russian[]={
        {0xef2c1,LETTER,      {0xe8,0xd8,0x02},{0xd9,0x5d,0xe8}},
        {0xef2d8,PADDED_SPACE,{0xd9,0x45,0xe8},{0xd8,0x05,0xf8}},
        {0xef936,LETTER,      {0xff,0xd9,0x02},{0xd8,0x45,0xf8}},
        {0xef947,SPACE,       {0xd9,0x45,0xf8},{0xd9,0x5d,0xf8}},
        {0xf0a2b,LETTER,      {0xe8,0xd8,0x01},{0xd9,0x9d,0x7c}},
        {0xf0a3c,PADDED_SPACE,{0xd9,0x45,0xe8},{0xd8,0x05,0xf8}},
        {0xf0f78,LETTER,      {0xff,0xd9,0x01},{0xd8,0x45,0xe8}},
        {0xf0f89,SPACE,       {0xd9,0x45,0xe8},{0xd9,0x5d,0xe8}},
        {0xf1309,SPACE,       {0xd9,0x45,0xf0},{0xd9,0x5d,0xf0}},
        {0xf1427,LETTER,      {0xac,0xd9,0x01},{0xd8,0x45,0xf0}}
    };
    static const Advance disc[]={
        {0xf00cd,LETTER,      {0xe8,0xd8,0x00},{0xd9,0x5d,0xe8}},
        {0xf00e4,PADDED_SPACE,{0xd9,0x45,0xe8},{0xd8,0x05,0xf8}},
        {0xf0771,LETTER,      {0xff,0xd9,0x02},{0xd8,0x45,0xf8}},
        {0xf0782,SPACE,       {0xd9,0x45,0xf8},{0xd9,0x5d,0xf8}},
        {0xf18d3,LETTER,      {0xe8,0xd8,0x00},{0xd9,0x9d,0x7c}},
        {0xf18e4,PADDED_SPACE,{0xd9,0x45,0xe8},{0xd8,0x05,0xf8}},
        {0xf1db7,LETTER,      {0xff,0xd9,0x01},{0xd8,0x45,0xe8}},
        {0xf1dc8,SPACE,       {0xd9,0x45,0xe8},{0xd9,0x5d,0xe8}},
        {0xf216e,SPACE,       {0xd9,0x45,0xf0},{0xd9,0x5d,0xf0}},
        {0xf22dd,LETTER,      {0xa0,0xd9,0x02},{0xd8,0x45,0xf0}},
        {0xf2446,LETTER,      {0xff,0xd9,0x00},{0xd8,0x45,0xf0}}
    };
    const Advance *sites=HGA(shared,russian,disc);
    unsigned count=HG(ARRAYSIZE(shared),ARRAYSIZE(russian));
    const DWORD stock[]={HGA(0xb2e418,0xb193f8,0xb283f8),HGA(0xb30f40,0xb1bf20,0xb2af20),HGA(0xb314b0,0xb1c490,0xb2b490)};
    const DWORD target[]={ (DWORD)(uintptr_t)&g_cfg_letter_spacing,
                           (DWORD)(uintptr_t)&g_cfg_word_spacing,
                           (DWORD)(uintptr_t)&space_before_padding };
    if (!isfinite(g_cfg_letter_spacing) || !isfinite(g_cfg_word_spacing)) return 0;
    unsigned pending=0;
    for (unsigned i=0;i<count;i++) {
        unsigned kind=sites[i].kind;
        if (kind==LETTER ? g_cfg_letter_spacing==1.f : g_cfg_word_spacing==8.f) continue;
        BYTE *op=exe+sites[i].rva;
        DWORD addr;
        memcpy(&addr,op+2,sizeof(addr));
        if (memcmp(op-3,sites[i].before,3) || op[0]!=0xd8 || op[1]!=0x05 ||
            memcmp(op+6,sites[i].after,3)) return 0;
        if (kind==PADDED_SPACE && memcmp(op+8,&stock[LETTER],4)) return 0;
        if (addr==target[kind]) continue;
        if (addr!=stock[kind]) return 0;
        pending|=1u<<i;
    }
    if (!pending) return 1;
    /* Some operands are unaligned. Install once before device creation,
       never from the periodic worker. Acquire all pages before writing. */
    BYTE *start=exe+HG(0xf0000,0xef000);
    DWORD old[3],tmp;
    unsigned pages=0;
    while (pages<ARRAYSIZE(old) && VirtualProtect(start+pages*4096,4096,PAGE_EXECUTE_READWRITE,&old[pages])) pages++;
    int ok=pages==ARRAYSIZE(old);
    if (ok) {
        space_before_padding=g_cfg_word_spacing-1.f;
        for (unsigned i=0;i<count;i++) if (pending&(1u<<i))
            memcpy(exe+sites[i].rva+2,&target[sites[i].kind],sizeof(DWORD));
        FlushInstructionCache(GetCurrentProcess(),start,3*4096);
    }
    while (pages) {
        --pages;
        VirtualProtect(start+pages*4096,4096,old[pages],&tmp);
    }
    return ok;
}

static void patch_text_spacing(BYTE *exe) {
    if (g_cfg_letter_spacing==1.f && g_cfg_word_spacing==8.f) return;
    if (!hg_loi(exe) || !redirect_text_advances(exe)) {
        log_line("Text spacing: unsupported image, value or font sites; using stock spacing\n");
        return;
    }
    log_line("Text spacing: horizontal font overrides applied\n");
}

/* ---- global design-width override (v1 core fix) ---- */
static void patch_rdata_float(void* exe, DWORD rva, float val, const char* name) {
    float* p = (float*)((BYTE*)exe + rva);
    if (*p == val) return;
    char buf[128];
    _snprintf(buf, sizeof(buf), "== %s override: %.4f -> %.4f ==\n", name, *p, val);
    DWORD oldp;
    if (!VirtualProtect(p, 4, PAGE_READWRITE, &oldp)) {
        log_line("== Layout override: page protection failed ==\n");
        return;
    }
    *p = val;
    VirtualProtect(p, 4, oldp, &oldp);
    log_line(buf);
}

static float g_shift = 0.0f;
static float g_thresh = 1e9f;
__attribute__((used)) static float g_pick_shift = 0.0f;   /* design units: (W/(2*scale))-400 = 133.33 @1080p */
__attribute__((used)) static float g_world_scale = 1.0f; /* starmap world rows: 800/designW = 0.75 @16:9 */
__attribute__((used)) static int g_slide_shift_int = 0;   /* = (int)g_pick_shift for the slider click zone */
__attribute__((used)) static float g_tech_mouse_shift = 0.0f; /* tech-tree hit-test mouse shift */
static float g_rowh_factor;   /* defined at the rowh section; updated per scale */
#ifndef ROW_FACTOR
#define ROW_FACTOR 0.66f
#endif

static void design_width_override(void* exe) {
    DWORD* pW = (DWORD*)((BYTE*)exe + SCREEN_RVA);
    DWORD* pH = pW+1;
    if (*pW <= 0 || *pH <= 0) return;
    /* v49: b31a54 (790) is LEFT AT ITS ORIGINAL VALUE. Patching it past
       ~1000 (v43/v45/v46 tried 1056/1066) broke the general text layout
       - some runtime code reads it that Ghidra's static xrefs don't
       show. The popup horizontal clamp is now implemented in the
       popup_clamp_shift helper with designW instead (popup object
       centering stays perfect, see below). */
    float newv = 800.0f;
    if ((double)*pW / (double)*pH > 1.34) {
        newv = 600.0f * (float)*pW / (float)*pH;
    }
    patch_rdata_float(exe, DESIGN_RVA, newv, "designW");
    patch_rdata_float(exe, HGA(0x7316d4,0x71c6b4,0x72b6b4), newv, "layoutW");
    patch_rdata_float(exe, HGA(0x73a848,0x725828,0x734828), newv * 0.5f, "layoutCenter");
    {
        float scale = (float)*pH / 600.0f;
        if ((double)*pW / (double)*pH > 1.34) {
            g_shift = ((float)*pW - 800.0f * scale) * 0.5f;
            /* proportional slack: the game's authored 800-design layouts
               overshoot by up to ~3 design units; a fixed +5px margin was
               enough at 1080p but at 4K (scale 3.6) the same overshoot
               exceeds it -> some elements stopped shifting ("reverted to
               left-aligned"). */
            g_thresh = 800.0f * scale * g_cfg_shift_factor + g_cfg_shift_slack;
            g_pick_shift = (float)*pW / (2.0f * scale) - 400.0f;
            g_slide_shift_int = (int)(g_pick_shift + 0.5f);
            g_tech_mouse_shift = g_pick_shift;
            g_world_scale = 800.0f / newv;
            /* row pitch: keep the design result constant (= the 1080p
               calibration ROW_FACTOR*cellH*1.8) */
        }
        else {
            g_shift = 0.0f;
            g_thresh = 1e9f;
            g_pick_shift = 0.0f;
            g_slide_shift_int = 0;
            g_tech_mouse_shift = 0.0f;
            g_world_scale = 1.0f;
        }
        /* 1.07 4F11F2 returns the unscaled cell height (+38h). Steam/GOG
           and 1C (4F2036) return a pixel height that needs dividing back. */
        g_rowh_factor = g_cfg_row_factor * g_cfg_row4k / HG(scale,1.f);
    }
}

/* Steam caches W/designW at 43BDA1 and 43D059 immediately after the
   device call returns. A later worker update cannot change that cache. */
static void refresh_display_state(void);
static int device_layout(const D3DPRESENT_PARAMETERS *params) {
    static UINT width,height;
    if (!g_exe || (const BYTE*)params!=g_exe+SCREEN_RVA ||
        !params->BackBufferWidth || !params->BackBufferHeight) return 0;
    design_width_override(g_exe);
    if (requested_mode.w) commit_resolution(params->BackBufferWidth,params->BackBufferHeight);
    if (width!=params->BackBufferWidth || height!=params->BackBufferHeight) {
        width=params->BackBufferWidth;
        height=params->BackBufferHeight;
        refresh_display_state();
    }
    return 1;
}

/* ================= draw tracers + text centering (queue path only) ================= */
DWORD g_471f6_resume = 0;
DWORD g_4728e_resume = 0;
DWORD g_saved_ebp = 0;
__attribute__((used)) DWORD g_saved_ebp2 = 0;

/* icon size scales: cursor stays origin-anchored (tip at the mouse) at
   0.5; map icons + slider scale about their CENTER at 0.66 so they stay
   centered in their bounds. */
#define CURSOR_SCALE 0.5f
#define ICON_SCALE_CENTER 0.66f
/* line spacing factor: the original .chr v-rects carry ~15% vertical
   padding (ink 24-25px in a 28px v-span at fontB) -> 0.85 converts the
   v-span metric to the ink height the containers were sized around.
   v24.81 value; do not remove (it broke map-label/planet/production
   container heights when set to 1.0). */
#define LINE_FACTOR 0.85f
/* list row height factor: FUN_004f21c2 returns [font+0x30] = cellH*scaleY
   (a PIXEL value the game uses as design units). Scaling the return by a
   constant broke at 4K (the value doubles with the resolution). The
   factor now cancels the scale: ROW_FACTOR*1.8/scaleY -> the design row
   pitch stays ROW_FACTOR*cellH*1.8 (= the 1080p calibration) at every
   resolution. */
#ifndef ROW_FACTOR
#define ROW_FACTOR 0.66f
#endif

/* owner = the frame ABOVE the text system (queue/layout/funnel).
   Starmap plates call 0x4EF060 directly from 0x780FA1. */
static int text_internal(DWORD ret) {
    return (ret>=HGA(0x438670,0x4389fe,0x438880) && ret<=HGA(0x4398d0,0x439c50,0x439b20)) ||
           (ret>=HGA(0x44ec00,0x44effe,0x44ee30) && ret<=HGA(0x44f800,0x44fc00,0x44fa30)) ||
           (ret>=HGA(0x4ef000,0x4ee15d,0x4eee00) && ret<=HGA(0x4f3000,0x4f1ad0,0x4f2c20));
}
static int map_owner(DWORD ret) { return ret>=HGA(0x780fa1,0x7751ba,0x77d084) && ret<=HGA(0x787958,0x77bafc,0x783b43); }
static int tech_owner(DWORD ret) { return ret>=HGA(0x7d527c,0x7c8639,0x7d106c) && ret<=HGA(0x7df406,0x7d2713,0x7db236); }
static int mp_owner(DWORD ret) { return ret>=HGA(0x7ce33c,0x7c1846,0x7ca294) && ret<=HGA(0x7cef09,0x7c23f9,0x7cae61); }
static int planet_owner(DWORD ret) { return ret>=HGA(0x74d20c,0x7419a0,0x7490bc) && ret<=HGA(0x750e80,0x74555a,0x74cd30); }
static int tooltip_owner(DWORD ret) { return ret>=HGA(0x553274,0x54fa54,0x551604) && ret<=HGA(0x553c20,0x5503b0,0x551f80); }
static int widget_owner(DWORD ret) { return ret>=HGA(0x536a0f,0x533fd3,0x53574f) && ret<=HGA(0x5374f3,0x534a0a,0x536233); }
static DWORD walk_owner_ret(DWORD* owner_frame) {
    DWORD f = g_saved_ebp;
    int i;
    for (i = 0; i < 12; i++) {
        if (f < 0x10000 || f > 0x7FFE0000) break;
        if (IsBadReadPtr((void*)f, 8)) break;
        DWORD ret = *(DWORD*)(f + 4);
        DWORD next = *(DWORD*)f;
        if (ret < 0x400000 || ret > 0x400000 + 0xA00000) break;
        if (text_internal(ret)) {
            if (next <= f) break;
            f = next;
            continue;
        }
        if (owner_frame && next > f && next <= 0x7FFE0000) *owner_frame = next;
        return ret;
    }
    return 0;
}

/* the full caller chain above the text system (owner1..4) - used to
   tell the planet screen apart from the game view for the planet-bar
   IM shift (the world cloud sprite shares the draw signature). */
static void walk_owner_chain(DWORD* out, int maxn) {
    DWORD f = g_saved_ebp;
    int i, n = 0;
    for (i = 0; i < 16; i++) {
        if (f < 0x10000 || f > 0x7FFE0000) break;
        if (IsBadReadPtr((void*)f, 8)) break;
        DWORD ret = *(DWORD*)(f + 4);
        DWORD next = *(DWORD*)f;
        if (ret < 0x400000 || ret > 0x400000 + 0xA00000) break;
        if (text_internal(ret)) {
            if (next <= f) break;
            f = next;
            continue;
        }
        if (n < maxn) out[n++] = ret;
        else return;
        if (next <= f) break;
        f = next;
    }
    while (n < maxn) out[n++] = 0;
}

/* ---- v46: popup OBJECT-level centering ----
   FUN_00525e9e (the popup renderer) calls FUN_00525d66 (the clamp,
   ECX = popup object) at 0x525F18 - the single choke point of the
   option-dropdown popup class. The popup is drawn as 3 elements
   (background quad, corner frames, row texts) that all read the
   object's x/y (+0x88/+0x8c) -> shifting the OBJECT's x ONCE at open
   makes all 3 elements move together - no per-element draw rules.
   Classifier: the popup opens at the click point's AUTHORED position
   (the combo widget's left edge in the 800-space) while the click
   (design mouse) is at the CENTERED position = authored + 133.33
    design at 16:9. A gap over 75% of the shift means "needs centering" (x += g_pick_shift
   -> the popup lands at the mouse). Popups opened AT the mouse
   (mouse - x ~ 0) or at game-centered positions stay.
   Re-open = the open fn resets +0x88 to the fresh authored x ->
   detected by the x change and re-classified.
   v46 lesson: the v45 ENTRY hook on the clamp crashed at the resume
   point (eip = the game's first instruction, valid frame - the
   runtime bytes there differ from the static image). The call site
   (0x525F18) is wrapped instead and the REAL clamp runs as a NORMAL
   call from the helper (identical to the game's own call). Horizontal
   bounds are removed per the user: b31a54 -> designW keeps the
   SHIFTED popup on screen; the y clamp stays. */
__attribute__((used)) static DWORD g_popcall_resume = 0;
static DWORD g_popobjs[64];
static float g_popx[64];
static int g_popobjs_n = 0;

#include "settings_popup.inc"

__attribute__((used, noinline)) static void popup_clamp_shift(DWORD obj) {
    if (settings_place((BYTE*)obj)) return;
    if (g_exe && obj >= 0x10000 && !IsBadReadPtr((void*)obj, 0xf0)) {
        float* px = (float*)(obj + 0x88);
        float x = *px;
        float mx = *(float*)(g_exe + MOUSE_RVA);
        int i;
        for (i = 0; i < g_popobjs_n; i++) {
            if (g_popobjs[i] == obj) {
                float lastx = g_popx[i];
                if (x - lastx > 1.0f || lastx - x > 1.0f) {
                    /* fresh open position (the open fn reset +0x88) */
                    if (g_pick_shift > 0.0f && mx - x > .75f*g_pick_shift) {
                        x += g_pick_shift;
                        *px = x;
                    }
                    g_popx[i] = x;
                }
                goto run_clamp;
            }
        }
        /* first time this popup object is seen */
        if (g_pick_shift > 0.0f && mx - x > .75f*g_pick_shift) {
            x += g_pick_shift;
            *px = x;
        }
        if (g_popobjs_n < 64) {
            g_popobjs[g_popobjs_n] = obj;
            g_popx[g_popobjs_n] = x;
            g_popobjs_n++;
        }
    }
run_clamp:
    /* v49: own clamp implementation. The game's real clamp
       (FUN_00525d66) reads b31a54, which must stay at 790 (an unknown
       runtime reader breaks the general text layout when it's patched
       past ~1000). Horizontal bounds are removed per the user: the
       x-clamp here only keeps the SHIFTED popup on screen (limit =
       designW). The vertical clamp replicates the game's own
       (b31a50 = 600-10). */
    if (g_exe && obj >= 0x10000 && !IsBadReadPtr((void*)obj, 0xf0)) {
        float* px = (float*)(obj + 0x88);
        float* py = (float*)(obj + 0x8c);
        float w = *(float*)(obj + 0x7c);
        float x = *px;
        float y = *py;
        float dw = *(float*)(g_exe + DESIGN_RVA);
        if (dw > 0.0f && dw < x + w) {
            *px = x - ((x + w) - dw);
        }
        float limy = *(float*)(g_exe + HGA(0x731a50,0x71ca30,0x72ba30));
        DWORD h = 0;
        {
            DWORD fn = HGA(0x525cd9,0x5234bb,0x524469);
            __asm__ volatile (
                "movl %[o], %%ecx\n"
                "movl %[f], %%eax\n"
                "call *%%eax\n"
                "movl %%eax, %[h]\n"
                : [h] "=m" (h)
                : [o] "r" (obj), [f] "r" (fn)
                : "eax", "ecx", "edx", "memory", "cc"
            );
        }
        float hf = (float)h;
        if (limy < y + hf) {
            *py = y - ((y + hf) - limy);
        }
    }
}

__attribute__((naked)) static void popup_clamp_call_stub(void) {
    __asm__ volatile (
        "pushal\n"
        "movl %ecx, %eax\n"
        "pushl %eax\n"
        "call _popup_clamp_shift\n"
        "addl $4, %esp\n"
        "popal\n"
        "jmp *_g_popcall_resume\n"
    );
}

static void patch_popup_clamp(void* exe) {
    BYTE* p = (BYTE*)exe + HGA(0x125f18,0x1236eb,0x1246a8);
    if (p[0] == 0xE9) return;
    if (!calls_target(p,HGA(0x525d66,0x523548,0x5244f6))) {
        log_line("== popup clamp call bytes mismatch ==\n");
        return;
    }
    g_popcall_resume = (DWORD)(p+5);
    DWORD rel = (DWORD)((BYTE*)&popup_clamp_call_stub - (p + 5));
    DWORD oldp;
    VirtualProtect(p, 5, PAGE_EXECUTE_READWRITE, &oldp);
    p[0] = 0xE9;
    *(DWORD*)(p + 1) = rel;
    VirtualProtect(p, 5, oldp, &oldp);
    log_line("== popup clamp call wrapped ==\n");
}

/* ---- version-text suffix ("Version 1.09" + our line) ----
   The version fn + text funnel are part of the game's protected code
   (decrypt/re-encrypt around each call - patching or calling it from
   outside crashes). The suffix is therefore drawn as RAW GLYPH QUADS
   through the game's own 4728e draw - the only game function involved
   is the one already running the version batch:
   - qlog_text captures the version batch by its authored position
     (design ~(646, 582)): right edge + top/bottom y (post-shift),
   - the batch's own 4728e args (saved by the tracer) are reused for
     our draw (same texture + state, only the verts pointer changes),
   - the font = found once by matching the 'V' glyph's UVs against the
     text object's font vector; glyph UVs come from its table (stride
     0x14 floats {X,u0,v0,u1,v1}); the px-per-uv factor, the record
     crop and the space width are measured from the version batch
     every frame,
   - the vertex layout = {x, y, z, rhw, DIFFUSE, u, v} with the strip
       order TL, TR, BR, BL; the version numbers are light yellow,
       the +R marker and other text white.
   Our nested batch is skipped by every 4728e shift rule via the
   g_suffix_draw flag. The version text itself is never touched. */
#define VER_SEPARATOR " | "
#define VER_PREFIX VER_SEPARATOR "widescreen-fix "
#define VER_AUTHOR " by .Nx"
#define FIX_TITLE VER_PREFIX "v" NX_FIX_VERSION
#define REMASTER_MARK " +R "
#define FIX_LABEL FIX_TITLE VER_AUTHOR
/* Constructed on the worker before installing the version draw hook. */
static char g_menu_suffix[sizeof(FIX_TITLE REMASTER_MARK "v4294967295-diag" VER_AUTHOR)]=FIX_LABEL;
static void menu_label(const NxRemaster *module) {
    if (module) {
        snprintf(g_menu_suffix,sizeof(g_menu_suffix),FIX_TITLE REMASTER_MARK "v%lu%s" VER_AUTHOR,
                 module->revision,module->stable ? "" : "-diag");
    } else strcpy(g_menu_suffix,FIX_LABEL);
}

static volatile DWORD g_suffix_draw = 0;
static volatile float g_ver_maxx = 0.0f;

static volatile DWORD g_4728e_arg0 = 0, g_4728e_arg1 = 0, g_4728e_arg2 = 0,
    g_4728e_arg3 = 0, g_4728e_arg4 = 0, g_4728e_arg5 = 0,
    g_4728e_arg6 = 0, g_4728e_arg7 = 0;

static float g_vt[7];          /* first vertex of the version batch (template) */
static DWORD g_sfont = 0;      /* matched font object */
static DWORD g_sfont_recs = 0; /* its glyph table */
static DWORD g_sfont_first = 0, g_sfont_count = 0;
static float g_sfactor = 1.0f; /* screen px per uv unit */
static float g_sadv_A = 0.0f;  /* v81: game advance scale, screen px/uv */
static float g_sadv_B = 0.0f;  /* v81: game advance constant (letter spacing), screen px */
static float g_su_crop = 1.0f; /* drawn/record u-extent ratio */
static float g_sv_crop = 1.0f; /* drawn/record v-extent ratio */
static float g_space_w = 0.0f; /* the space glyph's drawn width */

static int version_glyph(unsigned index) {
    /* Native 1C prints CP1251 "Версия:" rather than "Version". */
    static const BYTE lead[]={0xc2,0xe5,0xf0};
    return g_disc ? lead[index] : "Ver"[index];
}

__attribute__((used, noinline)) static void ver_suffix_glyphs(float* v, DWORD vcount,
                                                              int fl, float mny, float mxy) {
    if (!g_exe || vcount < 8 || fl < 7) return;
    int k;
    for (k = 0; k < 7; k++) g_vt[k] = v[k];
    /* font lookup (once): match the 'V' glyph's u0,v0 against the font
       vector of the text object (c65d10 + 8..+0xc; POINTER entries to
       0x14-byte slots {image, wrapper}; font = [wrapper+4] - the same
       walk as font_metrics_scan) */
    if (!g_sfont) {
        DWORD obj = *(DWORD*)(g_exe + TEXT_RVA);
        if (obj > 0x10000 && !IsBadReadPtr((void*)obj, 0x40)) {
            DWORD begin = *(DWORD*)(obj + 8);
            DWORD end = *(DWORD*)(obj + 0xc);
            DWORD e;
            for (e = begin; e + 4 <= end && e - begin < 0x1000; e += 4) {
                DWORD slot = 0, wrapper = 0, font = 0;
                if (IsBadReadPtr((void*)e, 4)) break;
                slot = *(DWORD*)e;
                if (!slot || slot < 0x10000 || IsBadReadPtr((void*)slot, 0x14)) continue;
                wrapper = *(DWORD*)(slot + 4);
                if (!wrapper || wrapper < 0x10000 || IsBadReadPtr((void*)wrapper, 0x10)) continue;
                font = *(DWORD*)(wrapper + 4);
                if (!font || font < 0x10000 || IsBadReadPtr((void*)font, 0x60)) continue;
                DWORD recs = *(DWORD*)(font + 0x4c);
                DWORD first = *(DWORD*)(font + 0x34);
                DWORD cnt = *(DWORD*)(font + 0x3c);
                if (!recs || recs < 0x10000 || cnt > 1024) continue;
                int vi = version_glyph(0) - (int)first;
                if (vi < 0 || vi >= (int)cnt) continue;
                if (IsBadReadPtr((void*)(recs + vi * 0x14), 0x14)) continue;
                float* r = (float*)(recs + vi * 0x14);
                if (fabsf(r[1] - g_vt[5]) < 0.002f && fabsf(r[2] - g_vt[6]) < 0.002f) {
                    g_sfont = font;
                    g_sfont_recs = recs;
                    g_sfont_first = first;
                    g_sfont_count = cnt;
                    break;
                }
            }
        }
    }
    if (!g_sfont) return;
    /* measure the 'V' glyph EVERY frame: the quad width = the full
       record u-span x the advance scale; the drawn UV rect = the
       record cropped by the game's metric patch (the crop changes
       when the hook patches the font, so measure per frame). The 8th
       glyph of "Version 1.09" = the SPACE - its width has no record. */
    {
        int vi = version_glyph(0) - (int)g_sfont_first;
        float* r = (float*)(g_sfont_recs + vi * 0x14);
        float wV = 0.0f;
        float mn = 1e30f, mx = -1e30f;
        DWORD i2;
        for (i2 = 0; i2 < 4; i2++) {
            float x = v[i2 * fl];
            if (x < mn) mn = x;
            if (x > mx) mx = x;
        }
        wV = mx - mn;
        float du = r[3] - r[1];
        g_sfactor = (du > 0.0001f) ? (wV / du) : 1.0f;
        float batch_u1 = v[1 * fl + 5];
        float batch_v1 = v[2 * fl + 6];
        g_su_crop = (du > 0.0001f) ? (batch_u1 - g_vt[5]) / du : 1.0f;
        float dv = r[4] - r[2];
        g_sv_crop = (dv > 0.0001f) ? (batch_v1 - g_vt[6]) / dv : 1.0f;
        /* v81: the game's per-glyph advance = full_record_uspan*A + B
           (A = the advance scale, B = the constant letter spacing, both
           in screen px here; the .chr formula: advance = (u1-u0)*
           [font+0x18] + b2e418). The old advance = du*g_sfactor missed
           B and was crop-scaled -> visibly different character spacing
           than the game's own "Version 1.09". Solve A/B from the
           version batch's own V->e and e->r advances so the suffix
           spacing matches the game exactly. */
        if (vcount >= 12) {
            float adv_ve = v[4 * fl] - v[0 * fl];
            float adv_er = v[8 * fl] - v[4 * fl];
            float due = 0.0f;
            int ei = version_glyph(1) - (int)g_sfont_first;
            if (ei >= 0 && ei < (int)g_sfont_count &&
                !IsBadReadPtr((void*)(g_sfont_recs + ei * 0x14), 0x14)) {
                float* r2 = (float*)(g_sfont_recs + ei * 0x14);
                due = r2[3] - r2[1];
            }
            if (fabsf(du - due) > 0.0005f) {
                g_sadv_A = (adv_ve - adv_er) / (du - due);
                g_sadv_B = adv_ve - du * g_sadv_A;
            } else {
                g_sadv_A = g_sfactor;
                g_sadv_B = 0.0f;
            }
        }
        if (vcount >= 32) {
            float smn = 1e30f, smx = -1e30f;
            for (i2 = 28; i2 < 32 && i2 < (int)vcount; i2++) {
                float x = v[i2 * fl];
                if (x < smn) smn = x;
                if (x > smx) smx = x;
            }
            g_space_w = (smx - smn);
        }
    }
    /* build the suffix quads + one nested 4728e call (the version
       draw's args, only the verts pointer + the count change) */
    static float sverts[(sizeof(g_menu_suffix) - 1) * 4 * 7];
    float h = mxy - mny;
    float Hf = (float)*(DWORD*)(g_exe + SCREEN_RVA+4);
    float pad = 8.0f * (Hf / 1080.0f);
    /* The divider supplies its own leading and trailing space. */
    float startx = g_ver_maxx;
    float curx = startx, right = startx;
    float y0 = mny;
    const int fix_start = sizeof(VER_PREFIX) - 1;
    const int fix_end = sizeof(FIX_TITLE) - 1;
    const int remaster_start = sizeof(FIX_TITLE REMASTER_MARK) - 1;
    const int author_start = strlen(g_menu_suffix) - (sizeof(VER_AUTHOR) - 1);
    int n = 0;
    const char* c;
    for (c = g_menu_suffix; *c; c++) {
        int ci = (int)(unsigned char)*c - (int)g_sfont_first;
        float u0 = 0.0f, v0 = 0.0f, du = 0.0f, dv = 0.0f;
        float w = 0.0f;
        float adv = 0.0f;
        if (ci >= 0 && ci < (int)g_sfont_count) {
            float* r = (float*)(g_sfont_recs + ci * 0x14);
            u0 = r[1];
            v0 = r[2];
            du = r[3] - r[1];
            dv = r[4] - r[2];
            /* the quad WIDTH uses the FULL record u-span (the ink is
               cropped by the UV rect, so the width must span the same
               screen px as the game's drawn quad); the ADVANCE uses
               the game's formula du*A + B (v81) - NOT the width. */
            w = du * g_sfactor;
            adv = du * g_sadv_A + g_sadv_B;
        }
        else {
            /* the space (no record): the measured space width, the UVs
               stay 0 (transparent atlas corner) */
            w = g_space_w;
            adv = g_space_w;
        }
        /* Keep the log separator, but render +Rv8 with no intervening gap. */
        if (n == remaster_start - 1 && remaster_start < author_start) w = adv = 0;
        int version = (n >= fix_start && n < fix_end) || (n >= remaster_start && n < author_start);
        DWORD colc = version ? 0xFFFFFFE0 : 0xFFFFFFFF;
        float colf;
        memcpy(&colf, &colc, 4);
        float u1 = u0 + du * g_su_crop;
        float v1 = v0 + dv * g_sv_crop;
        float x1 = curx + w;
        if (x1 > right) right = x1;
        float y1 = y0 + h;
        float* o = sverts + n * 28;
        int i2;
        for (i2 = 0; i2 < 4; i2++) {
            /* the game's strip order = TL, TR, BR, BL (zigzag) */
            float X, Y, U, V;
            if (i2 == 0) { X = curx; Y = y0;  U = u0; V = v0; }
            else if (i2 == 1) { X = x1; Y = y0;  U = u1; V = v0; }
            else if (i2 == 2) { X = x1; Y = y1;  U = u1; V = v1; }
            else { X = curx; Y = y1;  U = u0; V = v1; }
            float* d = o + i2 * 7;
            /* vertex layout: {x, y, z, rhw, DIFFUSE, u, v} */
            d[0] = X;
            d[1] = Y;
            d[2] = g_vt[2];
            d[3] = g_vt[3];
            d[4] = colf;
            d[5] = U;
            d[6] = V;
        }
        n++;
        /* v81: advance by the game's formula, not the quad width */
        curx += adv;
    }
    /* Make room for the full suffix on narrow screens by moving the
       complete version line together, keeping the glyphs proportional. */
    float endx = (float)*(DWORD*)(g_exe + SCREEN_RVA) - pad;
    if (endx <= startx || right <= startx) return;
    if (right > endx) {
        float move=right-endx;
        for (DWORD i=0;i<vcount;i++) v[i*fl]-=move;
        for (int i=0;i<n*4;i++) sverts[i*7]-=move;
    }
    DWORD nv = (DWORD)(n * 4);
    DWORD a3 = nv;
    DWORD a4 = nv / 2;
    DWORD fn = (DWORD)g_exe + (DRAW_INDEXED - 0x400000);
    DWORD sverts_ptr = (DWORD)sverts;
    DWORD se = g_saved_ebp, se2 = g_saved_ebp2;
    g_suffix_draw = 1;
    typedef void (__cdecl *Batch)(DWORD,DWORD,DWORD,DWORD,DWORD,DWORD,DWORD,DWORD);
    typedef void (__fastcall *Batch107)(DWORD,DWORD,DWORD,DWORD,DWORD,DWORD,DWORD,DWORD);
    if (g_ru107)
        ((Batch107)fn)(g_4728e_arg0,g_4728e_arg1,a3,a4,g_4728e_arg4,g_4728e_arg5,sverts_ptr,g_4728e_arg7);
    else
        ((Batch)fn)(g_4728e_arg0,g_4728e_arg1,a3,a4,g_4728e_arg4,g_4728e_arg5,sverts_ptr,g_4728e_arg7);
    g_suffix_draw = 0;
    g_saved_ebp = se;
    g_saved_ebp2 = se2;
}

/* ---- v58: message window 16:9 right-anchoring ----
   The portrait message window (cMessageScreen, singleton c6818c) draws
   its 3D frame + speaker head as a Scene-widget render via
   FUN_0047523a (thiscall, ECX = the scene object): the view matrix
   lives at [[scene+0x40]+0x60] (camera (0,0,400) for the UI scenes)
   and the screen-model slot = [scene+0x7c] (0 = no screen model).
   Only the message window's scene must move: other UI scenes share the
   same default camera (empire-info 3D, planet background) but they
   also render while NO message is up, while the message scene exists
   only while one shows. Per-scene classification:
     st=1 = seen with no message up -> never shift
     st=2 = first seen during a message -> message scene, shift once
            (sticky: the view stays shifted through the close fade;
             the game never rewrites it)
   The view is constant per scene -> writing the absolute value is
   idempotent. Calibration: the UI-depth plane maps ~3.17 px per view
   unit at 1080p -> -75.7 view units = the +240px half-centering. */
#define MSG_SCENE_SHIFT (-75.7f)
/* message text + count ("1/2") extra right offset, screen px at 1080p */
#define MSG_TEXT_EXTRA 10.0f

__attribute__((used, noinline)) static DWORD msg_window_obj(void) {
    if (!g_exe) return 0;
    DWORD o = *(DWORD*)(g_exe + MSG_RVA);
    if (!o || o < 0x10000 || IsBadReadPtr((void*)(o + 0x110), 4)) return 0;
    return o;
}

__attribute__((used, noinline)) static int msg_window_active(void) {
    DWORD o = msg_window_obj();
    if (!o) return 0;
    return *(DWORD*)(o + 0xe8) != 0;
}

/* v79: see the header note - the message-active test with a short
   close-grace so the right-anchor survives the window's fade-out. */
#define MSG_CLOSE_GRACE_MS 800
__attribute__((used)) static DWORD g_msg_on_tick = 0;
__attribute__((used)) static int g_msg_seen = 0;

__attribute__((used, noinline)) static int msg_window_active_grace(void) {
    if (msg_window_active()) {
        g_msg_seen = 1;
        g_msg_on_tick = GetTickCount();
        return 1;
    }
    if (g_msg_seen && GetTickCount() - g_msg_on_tick < MSG_CLOSE_GRACE_MS) {
        return 1;
    }
    g_msg_seen = 0;
    return 0;
}

__attribute__((used)) static DWORD g_scene_resume = 0;
__attribute__((used)) static DWORD g_msgscenes[16];
__attribute__((used)) static float g_msgscenes_x[16];
__attribute__((used)) static int g_msgst[16];
__attribute__((used)) static int g_msgscenes_n = 0;
__attribute__((used)) static DWORD g_first_active_scene = 0;

/* Steam 4BA962 caches projection at +164 behind +160. The flare projector
   4BB01D separately caches view-projection at +1A4 behind +161.
   Never dereference old scene pointers on Reset. Invalidate each camera
   on first use at the new size, before the engine projects or draws. */
static DWORD refreshed_cameras[128];
static unsigned refreshed_count;
static void refresh_display_state(void) {
    refreshed_count=0;
    g_popobjs_n=0;
    g_sfont=g_sfont_recs=0;
    g_shipkeys_n=0;
    g_band_hold=g_row_ticks=0;
}

static void refresh_camera(DWORD ctx) {
    if (ctx<=0x10000 || !border_window) return;
    for (unsigned i=0;i<refreshed_count;i++) if (refreshed_cameras[i]==ctx) return;
    BYTE *valid=(BYTE*)(ctx+0x160);
    if (IsBadReadPtr(valid,2) || valid[0]>1 || valid[1]>1) return;
    valid[0]=valid[1]=0;
    if (refreshed_count<ARRAYSIZE(refreshed_cameras)) refreshed_cameras[refreshed_count++]=ctx;
}

/* 52F118 prepares the scene, including CPU-projected flares. Waiting
   until the render call at 52F15C leaves the first batch at the old aspect. */
static void __thiscall prepare_scene(DWORD scene,DWORD flags) {
    typedef void (__thiscall *Prepare)(DWORD,DWORD);
    refresh_camera(*(DWORD*)(scene+0x40));
    ((Prepare)HGA(0x474d66,0x474d42,0x475106))(scene,flags);
}

static int prepare_hooked;
static void patch_scene_prepare(BYTE *exe) {
    BYTE *call=exe+HGA(0x12f118,0x12c7ef,0x12de58);
    if (prepare_hooked || (DWORD)exe!=0x400000 ||
        memcmp(call-3,"\x8b\x48\x7c",3) || !calls_target(call,HGA(0x474d66,0x474d42,0x475106))) return;
    DWORD old,ignored,rel=(DWORD)prepare_scene-(DWORD)(call+5);
    if (!VirtualProtect(call+1,4,PAGE_EXECUTE_READWRITE,&old)) return;
    memcpy(call+1,&rel,4);
    FlushInstructionCache(GetCurrentProcess(),call,5);
    VirtualProtect(call+1,4,old,&ignored);
    prepare_hooked=1;
    log_line("== Camera: refresh projection and view-projection before scene preparation ==\n");
}

__attribute__((used, noinline)) static void scene_fix(DWORD sceneW) {
    fx_end_world();
    soft_invalidate();
    body_count = 0;
    fx9_clear_tiles();
    /* Install the return on the render thread, before this scene can reach it. */
    if (fx_ready && !fx_resume && g_exe) fx_patch_return(g_exe);
    fx_scene = fx_ready ? sceneW : 0;
    fx_star = 0;
    if (!g_exe) return;
    DWORD o = msg_window_obj();
    int active = 0;
    if (o) active = *(DWORD*)(o + 0xe8) != 0;
    if (sceneW <= 0x10000 || IsBadReadPtr((void*)(sceneW + 0x40), 8)) return;
    DWORD ctx = *(DWORD*)(sceneW + 0x40);
    if (!prepare_hooked) refresh_camera(ctx);
    DWORD sm = *(DWORD*)(sceneW + 0x7c);
    /* v60: track the current scene (for the ship-container detection
       in my_SetTransform) */
    g_last_scene = sceneW;
    /* v60: ship-panel scene = the container. Shift its view x left so the
       rotating ships + TL display leave the centered 4:3 box. px/unit =
       1.3589*(W/2)/depth, depth = y_model+400 = 1595 for the ships ->
       +293.5 units = 240px @1080p. The STATIC models in the scene are
       compensated back in my_SetTransform; the v30 text/icon shifts are
       removed (they follow the projection). */
    if (g_ship_scene && sceneW == g_ship_scene &&
        ctx > 0x10000 && !IsBadReadPtr((void*)(ctx + 0x60), 64)) {
        float* sv = (float*)(ctx + 0x60);
        if (sv[13] == 0.0f && sv[14] == 400.0f) {
            float units = corner_compensation(1195.f);
            if (sv[12] != units) sv[12] = units;
        }
    }
    if (sm != 0) return;
    if (ctx <= 0x10000 || IsBadReadPtr((void*)(ctx + 0x60), 64)) return;
    float* view = (float*)(ctx + 0x60);
    if (view[13] != 0.0f || view[14] != 400.0f) return;
    int i, found = -1;
    for (i = 0; i < g_msgscenes_n; i++) {
        if (g_msgscenes[i] == sceneW) { found = i; break; }
    }
    if (found < 0 && g_msgscenes_n < 16) {
        found = g_msgscenes_n++;
        g_msgscenes[found] = sceneW;
        g_msgst[found] = 0;
        g_msgscenes_x[found] = 0.0f;
        /* v68: the FIRST default-camera scene ever seen with a message
           up = the message window's scene. Any OTHER scene registering
           while a message is up = a SCREEN (empire/planet/research)
           opened during the message - it must never get the message
           view shift (its 3D frame is already centered). */
        if (active) {
            if (!g_first_active_scene) {
                g_first_active_scene = sceneW;
            }
            else if (sceneW != g_first_active_scene) {
                g_msgst[found] = 1;
            }
        }
    }
    if (found < 0) return;
    if (!active) {
        if (g_msgst[found] == 0) g_msgst[found] = 1;
    }
    else if (g_msgst[found] == 0) {
        g_msgst[found] = 2;
        g_msgscenes_x[found] = view[12];
    }
    if (g_msgst[found] == 2) {
        view[12] = g_msgscenes_x[found] + MSG_SCENE_SHIFT*hud_extension();
    }
}

__attribute__((naked)) static void scene_render_stub(void) {
    __asm__ volatile (
        "pushal\n"
        "movl 24(%esp), %eax\n"   /* saved ECX = param_1 (the scene object) */
        "pushl %eax\n"
        "call _scene_fix\n"
        "addl $4, %esp\n"
        "popal\n"
        "pushl %ebp\n"
        "movl %esp, %ebp\n"
        "subl $0xE8, %esp\n"
        "pushl %esi\n"
        "pushl %edi\n"
        "jmp *_g_scene_resume\n"
    );
}

__attribute__((used, noinline)) static void patch_scene_hook(void* exe) {
    patch_scene_prepare(exe);
    BYTE* p = (BYTE*)exe + HGA(0x7523a,0x75214,0x755da);
    DWORD rel = (DWORD)((BYTE*)&scene_render_stub - (p + 5));
    if (p[0] == 0xE9 && *(DWORD*)(p + 1) == rel) return;
    if (memcmp(p,"\x55\x8b\xec\x81\xec\xe8\0\0\0\x56\x57",11)) {
        log_line("== message scene hook entry mismatch ==\n");
        return;
    }
    g_scene_resume = (DWORD)(p+11);
    DWORD oldp;
    VirtualProtect(p, 5, PAGE_EXECUTE_READWRITE, &oldp);
    p[0] = 0xE9;
    *(DWORD*)(p + 1) = rel;
    VirtualProtect(p, 5, oldp, &oldp);
    log_line("== message-window scene hook installed ==\n");
}

/* Steam SquadInfo, EmpireInfo and the bottom-right HUD share the panel FX
   renderer. Identify the screen above the direct and split-line helpers. */
enum { FX_INFO_PANEL=1, FX_SQUAD_SHIP };
static int info_fx_anchor(DWORD frame) {
    for (int i=0;i<5;i++) {
        if (frame<0x10000 || frame>0x7ffe0000 || IsBadReadPtr((void*)frame,8)) return 0;
        DWORD ret=*(DWORD*)(frame+4), next=*(DWORD*)frame;
        if (ret==HGA(0x6cdb15,0x6c2bc7,0x6c9c25)) {
            if (next<=frame || next>0x7ffe0000 || IsBadReadPtr((void*)next,8)) return 0;
            DWORD screen=*(DWORD*)(next+4);
            if (screen==HGA(0x7096a2,0x6feac8,0x7058b2)) return FX_INFO_PANEL;
            if (screen!=HGA(0x766e6a,0x75b41d,0x762e8a)) return 0;
            /* 6C4BB3 saves the FX object at [EBP-2334h]. Match the whole
               authored right rectangle, never an animated endpoint. */
            if (!IsBadReadPtr((void*)(frame-0x2334),4)) {
                DWORD obj=*(DWORD*)(frame-0x2334);
                if (obj>=0x10000 && !IsBadReadPtr((void*)obj,0x18)) {
                    const int *r=(const int*)(obj+8);
                    if (r[0]==515 && r[1]==235 && r[2]==253 && r[3]==162) return FX_SQUAD_SHIP;
                }
            }
            return FX_INFO_PANEL;
        }
        if (next<=frame || ret<HGA(0x6c4919,0x6b9a98,0x6c0a29) || ret>HGA(0x6cc5b4,0x6c16a8,0x6c86c4)) return 0;
        frame=next;
    }
    return 0;
}

/* Loading%03d occupies 300x325 above the optional 300x100 hint panel.
   The backing quad is submitted before the sprite and all its dependents.
   Restore the layout locals here so the native bar and hint code can use
   them directly. Init paints twice, so assign absolute positions. */
static int loading_upscale(int w, int h) {
    return w > 300 && h > 325 && 325LL*w == 300LL*h;
}

static void fit_loading_panel(DWORD quad, int init, float *v) {
    if (IsBadReadPtr((void*)quad, 16)) return;
    DWORD frame = *(DWORD*)quad;
    DWORD depth = init ? HGA(0x140,0x130,0x130) : 0x234;
    if (frame <= quad || frame-quad < depth || IsBadReadPtr((void*)(frame-depth), depth)) return;
    /* Check both native argument addresses before touching caller locals. */
    /* 1.07's fastcall rectangle saves ECX/EDX in its own frame. */
    if (g_ru107 && IsBadReadPtr((void*)(quad-0xc4),8)) return;
    if (*(DWORD*)(quad+HG(8,-0xc0)) != frame-(init ? 0x84 : 0xf0) ||
        *(DWORD*)(quad+HG(12,-0xc4)) != frame-(init ? 0x6c : 0xd8)) return;
    DWORD screen = *(DWORD*)(frame-depth);
    if (screen < 0x10000 || IsBadReadPtr((void*)screen, 0x78) || *(BYTE*)(screen+0x11)) return;
    DWORD image = *(DWORD*)(screen+0x74);
    if (image < 0x10000 || IsBadReadPtr((void*)image, 0x14)) return;
    int w = *(int*)(image+12), h = *(int*)(image+16);
    if (!loading_upscale(w,h)) return;
    float sx = (v[5]-v[0])/w, sy = (v[11]-v[1])/h;
    if (sx <= 0 || sy <= 0) return;
    int x = (int)(250.0f + g_shift/sx);
    int y = *(int*)(screen+12) == 0 ? 87 : 137;
    if (init) {
        *(int*)(frame-0x10) = x;
        *(int*)(frame-0x14) = y;
    } else {
        *(int*)(frame-0x20) = x;
        *(int*)(frame-0x2c) = y;
        *(int*)(frame-0x10) = x+3;
        *(int*)(frame-0x14) = y+325-15;
        *(int*)(frame-0x28) = 300-5;
    }
    v[0] = v[15] = x*sx;
    v[5] = v[10] = (x+300)*sx;
    v[1] = v[6] = y*sy;
    v[11] = v[16] = (y+325)*sy;
}

/* Keep info0 at its authored right anchor (520,0). Only the contents and
   their hit area need the extra inset; it also applies at zero extension. */
#define INFO_BACKGROUND_RET HGA(0x77d512,0x7718b8,0x7796f2)
#define INFO_LEFT_SHIFT (HUD_MARGIN-1.f)
static int top_info_owner(DWORD owner) {
    return owner>=HGA(0x77ae14,0x76f20f,0x776ff4) && owner<=HGA(0x77d5a2,0x771948,0x779782);
}

static void place_top_info(float *v,DWORD count,int stride,int background) {
    float scale=*(DWORD*)(g_exe+SCREEN_RVA+4)/600.f;
    float dx=2.f*g_shift-(background ? 0.f : INFO_LEFT_SHIFT*scale);
    float dy=background ? 0.f : HUD_MARGIN*scale;
    for (DWORD i=0;i<count;i++,v+=stride) {
        v[0]+=dx;
        v[1]+=dy;
    }
}

/* 471f6 = quad draw: centering shifts for the loading bar, quit strips,
   research containers and panel effects */

__attribute__((used)) void qlog_quad(DWORD caller, DWORD verts, DWORD vcount, DWORD stride) {
    /* 0x77E4BA calls the shared helper with XYZ + diffuse, not HUD XYZRHW. */
    ring_vertices=caller==HGA(0x77e4bf,0x772840,0x77a69f) && stride==16 && vcount==80 ? verts : 0;
    if (ring_vertices) return;
    if (!verts || verts < 0x10000) return;
    if (IsBadReadPtr((void*)verts, 8)) return;
    /* owner = the ret into the quad renderer's caller (screen-level fn) */
    if (g_saved_ebp2 > 0x10000 && !IsBadReadPtr((void*)(g_saved_ebp2 + 4), 4)) {
        DWORD owner = *(DWORD*)(g_saved_ebp2 + 4);
        if ((owner == HGA(0x7177bf,0x70c907,0x71399d) || owner == HGA(0x7181a7,0x70d2da,0x714382)) && stride == 20 && vcount == 4 &&
            !IsBadReadPtr((void*)verts, 80)) {
            fit_loading_panel(g_saved_ebp2, owner == HGA(0x7177bf,0x70c907,0x71399d), (float*)verts);
            return;
        }
        DWORD rva2 = owner - 0x400000;        /* v24.43: center the pre-menu loading bar (Start variant):
           FUN_00717BA5 fill (0x717F00) + remain (0x717F76) quads are
           authored at 254..547 in the 800-space -> shift by g_shift */
        if (g_shift > 1.0f && (rva2 == HGA(0x317f05,0x30d042,0x3140e0) || rva2 == HGA(0x317f7b,0x30d0b3,0x314156)) &&
            vcount <= 8 && !IsBadReadPtr((void*)verts, stride * vcount)) {
            float* qv = (float*)verts;
            int qf = (int)(stride / 4);
            if (qf < 3) qf = 5;
            float mnx = 1e30f, mxx = -1e30f;
            DWORD i2;
            for (i2 = 0; i2 < vcount; i2++) {
                float x = qv[i2 * qf];
                if (x < mnx) mnx = x;
                if (x > mxx) mxx = x;
            }
            if (mnx >= 0.0f && mxx <= g_thresh) {
                for (i2 = 0; i2 < vcount; i2++) {
                    qv[i2 * qf] += g_shift;
                }
            }
        }
        /* v24.44: quit-dialog fade strips (FUN_007a5c71 sites 0x7A5F80/
           0x7A5FE2): two 800x75 black strips at (0,0) and (0,525) that
           fade the screen behind the yes/no popup. Authored 800 design
           wide -> cover only 0..1440 at 16:9. Extend the right verts to
           the full screen width. */
        if (g_shift > 1.0f && (rva2 == HGA(0x3a5f85,0x399cb4,0x3a2170) || rva2 == HGA(0x3a5fe7,0x399d11,0x3a21d2)) &&
            vcount <= 8 && !IsBadReadPtr((void*)verts, stride * vcount)) {
            float* qv = (float*)verts;
            int qf = (int)(stride / 4);
            if (qf < 3) qf = 5;
            float Wf = (float)*(DWORD*)(g_exe + SCREEN_RVA);
            DWORD i2;
            for (i2 = 0; i2 < vcount; i2++) {
                float x = qv[i2 * qf];
                if (x > 1400.0f && x < Wf - 1.0f) {
                    qv[i2 * qf] = Wf;
                }
            }
        }
        /* center the left-authored UI containers drawn via the widget
           renderer (call site 0x541EF1):
           - research screen FUN_0075bfa3 (0x75BFA3..0x75D517) */
        if (g_shift > 1.0f && caller == HGA(0x541ef1,0x53f2a8,0x540c31)) {
            int hit = owner >= HGA(0x75bfa3,0x750736,0x757fe3) && owner <= HGA(0x75d517,0x751c60,0x759557);
            if (hit && vcount <= 32 && !IsBadReadPtr((void*)verts, stride * vcount)) {
                float* qv = (float*)verts;
                int qf = (int)(stride / 4);
                if (qf < 3) qf = 5;
                float mnx = 1e30f, mxx = -1e30f;
                DWORD i2;
                for (i2 = 0; i2 < vcount; i2++) {
                    float x = qv[i2 * qf];
                    if (x < mnx) mnx = x;
                    if (x > mxx) mxx = x;
                }
                if (mnx >= 0.0f && mxx <= g_thresh) {
                    for (i2 = 0; i2 < vcount; i2++) {
                        qv[i2 * qf] += g_shift;
                    }
                }
            }
        }
        /* Center both direct brackets and split scan lines exactly once.
           The latter would otherwise take the BR shift below. */
        if (caller==HGA(0x711d46,0x706ff5,0x70df56) && vcount==2 && stride==0x14 &&
            owner>=HGA(0x6c4919,0x6b9a98,0x6c0a29) && owner<=HGA(0x6cc5b4,0x6c16a8,0x6c86c4) &&
            !IsBadReadPtr((void*)verts,2*0x14)) {
            int anchor=info_fx_anchor(g_saved_ebp2);
            if (anchor) {
                float *v=(float*)verts;
                float dx=g_shift,dy=0;
                if (anchor==FX_SQUAD_SHIP && g_exe) {
                    /* Right frame midpoint (641.5,316) -> ship (400,300). */
                    float scale=*(DWORD*)(g_exe+SCREEN_RVA+4)/600.f;
                    dx-=(641.5f-400)*scale;
                    dy=(300-316)*scale;
                }
                v[0]+=dx; v[5]+=dx;
                v[1]+=dy; v[6]+=dy;
                return;
            }
        }
        /* v27: BR panel FX strip. The screenselect panel's decorative
           zigzag stripe draws as design-space lines (FUN_00711c0a ->
           471f6 call site 0x711D46) authored at design x ~603-872
           (bottom-right of the 800 box) but drawn UN-shifted. Anchor it
           to the 16:9 corner: the panel's authored right edge (793) must
           land at the scaled corner margin.
           Shared split-line returns (rva2 0x2C4A2C/0x2C4A50) after
           the info screen exceptions above - other line users
           (e.g. the BL squad-panel capacity triangles at 0x37F9A4)
           must stay untouched. */
        if (caller == HGA(0x711d46,0x706ff5,0x70df56) && g_exe &&
            (rva2 == HGA(0x2c4a2c,0x2b9bab,0x2c0b3c) || rva2 == HGA(0x2c4a50,0x2b9bcf,0x2c0b60)) &&
            vcount >= 2 && vcount <= 64 && stride >= 8 && stride <= 0x40 &&
            !IsBadReadPtr((void*)verts, stride * vcount)) {
            float Wf = (float)*(DWORD*)(g_exe + SCREEN_RVA);
            float Hf = (float)*(DWORD*)(g_exe + SCREEN_RVA+4);
            float sf = Hf / 600.0f;
            float fxshift = Wf - (793.0f+HUD_MARGIN)*sf;
            float* qv = (float*)verts;
            int qf = (int)(stride / 4);
            if (qf < 3) qf = 5;
            DWORD i2;
            for (i2 = 0; i2 < vcount; i2++) {
                qv[i2 * qf] += fxshift;
            }
        }
        /* v34: technology tree screen (0x7d527c..0x7df406, the
           TechTreeScreen methods). Every draw owned by it - the tree
           EDGES (n=2 line segments via 471f6), the node frames/glow
           quads - is authored in the 4:3 box and left-aligned at
           16:9 -> shift by g_shift. The version text (FUN_007d42f0,
           0x7d42f0..0x7d4994) is below the range and already shifts
           via the queue rule. */
        if (g_shift > 1.0f && tech_owner(owner) &&
            vcount > 0 && vcount <= 4096 && stride >= 8 && stride <= 0x40 &&
            !IsBadReadPtr((void*)verts, stride * vcount)) {
            float* qv = (float*)verts;
            int qf = (int)(stride / 4);
            if (qf < 3) qf = 5;
            DWORD i2;
            for (i2 = 0; i2 < vcount; i2++) {
                qv[i2 * qf] += g_shift;
            }
        }
        /* Info production/stat bars go through 712C5E -> 711C0A. */
        if (caller == HGA(0x711d46,0x706ff5,0x70df56) && g_exe &&
            owner >= HGA(0x712c5e,0x707f0c,0x70ee6e) && owner <= HGA(0x712da6,0x708052,0x70efb6) &&
            vcount >= 2 && vcount <= 64 && stride == 20 &&
            !IsBadReadPtr((void*)verts, stride * vcount)) {
            place_top_info((float*)verts,vcount,5,0);
        }
        /* v36: progress bars. The research + planet production bars are
           drawn as a horizontal LINE (n=2) by FUN_00712755
           (0x712755..0x712984), called from FUN_0075bfa3 (research
           screen) and FUN_0074d20c (planet production). They are
           authored in the 4:3 box -> +g_shift. The map-label caller
           (FUN_00780fa1 site 0x785449) must NEVER shift. */
        if (g_shift > 1.0f && caller >= HGA(0x712755,0x707a05,0x70e965) && caller <= HGA(0x712984,0x707c33,0x70eb94) &&
            !map_owner(owner) &&
            vcount > 0 && vcount <= 64 && stride >= 8 && stride <= 0x40 &&
            !IsBadReadPtr((void*)verts, stride * vcount)) {
            float* qv = (float*)verts;
            int qf = (int)(stride / 4);
            if (qf < 3) qf = 5;
            DWORD i2;
            for (i2 = 0; i2 < vcount; i2++) {
                qv[i2 * qf] += g_shift;
            }
        }
        /* v42: MP setup screen (FUN_007ce33c + FUN_007cec54,
           0x7ce33c..0x7cef09): the participating-player row frames +
           separators (n=2 line segments via FUN_00711c0a). Authored in
           the 800-space -> +g_shift (the row text already shifts via
           the queue rule). */
        if (g_shift > 1.0f && mp_owner(owner) &&
            vcount > 0 && vcount <= 256 && stride >= 8 && stride <= 0x40 &&
            !IsBadReadPtr((void*)verts, stride * vcount)) {
            float* qv = (float*)verts;
            int qf = (int)(stride / 4);
            if (qf < 3) qf = 5;
            float mnx = 1e30f, mxx = -1e30f;
            DWORD i2;
            for (i2 = 0; i2 < vcount; i2++) {
                float x = qv[i2 * qf];
                if (x < mnx) mnx = x;
                if (x > mxx) mxx = x;
            }
            if (mnx >= 0.0f && mxx <= g_thresh) {
                for (i2 = 0; i2 < vcount; i2++) {
                    qv[i2 * qf] += g_shift;
                }
            }
        }
        /* v42: the LEFT border of the same player rows. The top/right/
           bottom edges draw via FUN_00711c0a (owner 0x7CECE1 above) but
           the left edge goes through FUN_0071a9e0 (design-line helper,
           471f6 call sites 0x71AA5D, called via FUN_00711e94 sites
           0x712732/0x712745). Same +g_shift.
           v57: FUN_00711e94 (the bordered-box drawer) also draws the
           MAP name-plate borders (world space - NEVER shift). Walk the
           frames above the helper: shift only when the MP screen fn
           (0x7CE33C..0x7CEF09) is in the chain and the map fn
           (0x780FA1..0x787958) is NOT. */
        if (g_shift > 1.0f && caller >= HGA(0x71a9e0,0x70fa70,0x716b80) && caller <= HGA(0x71aaa9,0x70fb42,0x716c49) &&
            vcount > 0 && vcount <= 16 && stride >= 8 && stride <= 0x40 &&
            !IsBadReadPtr((void*)verts, stride * vcount)) {
            DWORD f = g_saved_ebp2;
            int mp = 0, map = 0, k;
            for (k = 0; k < 4 && f > 0x10000 && f < 0x7FFE0000; k++) {
                if (IsBadReadPtr((void*)f, 8)) break;
                DWORD ret = *(DWORD*)(f + 4);
                DWORD next = *(DWORD*)f;
                if (mp_owner(ret)) mp = 1;
                if (map_owner(ret)) map = 1;
                if (next <= f) break;
                f = next;
            }
            if (mp && !map) {
                float* qv = (float*)verts;
                int qf = (int)(stride / 4);
                if (qf < 3) qf = 5;
                float mnx = 1e30f, mxx = -1e30f;
                DWORD i2;
                for (i2 = 0; i2 < vcount; i2++) {
                    float x = qv[i2 * qf];
                    if (x < mnx) mnx = x;
                    if (x > mxx) mxx = x;
                }
                if (mnx >= 0.0f && mxx <= g_thresh) {
                    for (i2 = 0; i2 < vcount; i2++) {
                        qv[i2 * qf] += g_shift;
                    }
                }
            }
        }
    }
}

/* ---- 2x font metrics patch (v24) ----
   Font object (100 bytes, FUN_00439580): +0x18 = image W (int),
   +0x1c = image H (int), +0x20 = advance px (float, = +0x18*scaleX),
   +0x24 = lineH px (float, = +0x1c*scaleY), +0x38 = cellH (int).
   The 2x .chr doubles the u/v deltas -> doubled advance/lineH/quad width.
   Halve the ints + derived floats so the game's own measurements are 1x.
   Fonts live in the vector at c65d10+8..+0xc. Each entry is a 0x14-byte
   slot {image, wrapper}; the FONT is at [wrapper+4] (see FUN_004f014e:
   iVar3 = *(*(c65d10+8)+idx*4)+4, then [iVar3+4]+0x18). c65d10 is only
   valid during a text draw, so scan from the 4728e hook. */
static DWORD g_fontpatched[64];
static int g_fontpatched_n = 0;
static int g_fontscan_state = 0;
static DWORD g_last_fontscan = 0;
static int g_fontscan_fails = 0;

/* atlas scale S = physical atlas px / 256 design px. The tool authors
   fonts at 256*S (S=1,2,4); keep 2 as the fallback for unknown sizes. */
static int font_scale_for(int imw, int imh) {
    (void)imh;
    if (imw == 256) return 1;
    if (imw == 512) return 2;
    if (imw == 1024) return 4;
    if (imw == 2048) return 8;
    if (imw >= 64 && (imw % 256) == 0) return imw / 256;
    return 2;
}

/* lineH = (vspanA)*[font+0x1c] + 1 (the game adds +1); the quad height
   is [font+0x30] = header cellH*scaleY. Set +0x1c so lineH == cellH ==
   quad height for every font. vspanA = the 'A' glyph's v-rect (atlas px). */
static int font_line_h_for(DWORD font, int imh, int cellh, int cnt, int S) {
    int spanPx = 0;
    if (cellh > 1) {
        DWORD tbl = *(DWORD*)(font + 0x4c);
        int firstc = *(int*)(font + 0x34);
        int idx = 0x41 - firstc;
        if (tbl && idx >= 0 && idx < cnt && !IsBadReadPtr((void*)(tbl + idx * 0x14), 0x14)) {
            float v0 = *(float*)(tbl + idx * 0x14 + 8);
            float v1 = *(float*)(tbl + idx * 0x14 + 0x10);
            spanPx = (int)((v1 - v0) * imh + 0.5f);
        }
    }
    if (spanPx > 0) {
        int lh = (int)((float)(cellh - 1) * imh / spanPx + 0.5f);
        if (lh < 4) lh = 4;
        if (lh > imh) lh = imh;
        return lh;
    }
    return (int)((float)(imh / S) * g_cfg_line_factor);
}

static void font_metrics_scan(void) {
    if (!g_exe) return;
    {
        DWORD now = GetTickCount();
        if (g_fontscan_state == 1 && now - g_last_fontscan < 30000) return;
        DWORD textobj = *(DWORD*)(g_exe + TEXT_RVA);
        if (!textobj || textobj < 0x10000 || IsBadReadPtr((void*)textobj, 0x10)) {
            if (g_fontscan_state == 0) g_fontscan_fails++;
            return;
        }
        DWORD begin = *(DWORD*)(textobj + 8);
        DWORD end = *(DWORD*)(textobj + 0xc);
        if (!begin || end <= begin || (end - begin) > 0x4000) {
            if (g_fontscan_state == 0) g_fontscan_fails++;
            return;
        }
        int n = 0, patched_now = 0;
        for (DWORD p = begin; p < end && n < 256; p += 4, n++) {
            DWORD slot = 0, wrap = 0, font = 0;
            int imw = 0, imh = 0, cellh = 0, cnt = 0;
            int rej = 0;
            if (IsBadReadPtr((void*)p, 4)) break;
            slot = *(DWORD*)p;
            if (!slot || slot < 0x10000 || IsBadReadPtr((void*)slot, 0x14)) { rej = 1; }
            if (!rej) {
                wrap = *(DWORD*)(slot + 4);
                if (!wrap || wrap < 0x10000 || IsBadReadPtr((void*)wrap, 0x10)) { rej = 2; }
            }
            if (!rej) {
                font = *(DWORD*)(wrap + 4);
                if (!font || font < 0x10000 || IsBadReadPtr((void*)font, 0x60)) { rej = 3; }
            }
            if (!rej) {
                imw = *(int*)(font + 0x18);
                imh = *(int*)(font + 0x1c);
                cellh = *(int*)(font + 0x38);
                cnt = *(int*)(font + 0x3c);
                if (imw < 32 || imw > 4096 || imh < 32 || imh > 4096) rej = 4;
                else if (cellh < 4 || cellh > 256) rej = 5;
                else if (cnt < 32 || cnt > 4096) rej = 6;
                else {
                    DWORD tbl = *(DWORD*)(font + 0x4c);
                    if (!tbl || tbl < 0x10000 || IsBadReadPtr((void*)tbl, 4)) rej = 7;
                }
            }
            if (rej) {
                continue;
            }
            {
                int i, known = 0;
                for (i = 0; i < g_fontpatched_n; i++) {
                    if (g_fontpatched[i] == font) { known = 1; break; }
                }
                if (known) continue;
                if (g_fontpatched_n < 64) g_fontpatched[g_fontpatched_n++] = font;
                {
                    int S = font_scale_for(imw, imh);
                    int lh = font_line_h_for(font, imh, cellh, cnt, S);
                    *(int*)(font + 0x18) = imw / S;
                    *(int*)(font + 0x1c) = lh;
                    *(float*)(font + 0x20) *= 1.0f / S;
                    *(float*)(font + 0x24) *= (1.0f / S) * g_cfg_line_factor;
                }
                patched_now = 1;
            }
        }
        if (n > 0) {
            g_last_fontscan = now;
            if (patched_now) {
                g_fontscan_state = 1;
                g_fontscan_fails = 0;
            }
            else if (g_fontpatched_n > 0 && g_fontscan_state == 0) {
                g_fontscan_state = 1;
            }
        }
    }
}

/* scale icon quads by `f` about the builder's origin args:
   cebp = the builder's (ecd6/efac) ebp; [cebp+8]/[cebp+0xC] = origin
   (design coords). Used for the cursor (origin-anchored). */
static void scale_icon_quads(DWORD cebp, float* v, DWORD vcount, int fl, float f) {
    float dw = *(float*)(g_exe + DESIGN_RVA);
    float sx = (float)*(DWORD*)(g_exe + SCREEN_RVA) / dw;
    float sy = (float)*(DWORD*)(g_exe + SCREEN_RVA+4) / 600.0f;
    float ox = *(float*)(cebp + 8) * sx;
    float oy = *(float*)(cebp + 12) * sy;
    DWORD i3;
    for (i3 = 0; i3 < vcount; i3++) {
        v[i3 * fl] = ox + (v[i3 * fl] - ox) * f;
        v[i3 * fl + 1] = oy + (v[i3 * fl + 1] - oy) * f;
    }
}

/* scale icon quads by `f` about an explicit pivot */
static void scale_icon_at(float* v, DWORD vcount, int fl, float cx, float cy, float f) {
    DWORD i3;
    for (i3 = 0; i3 < vcount; i3++) {
        v[i3 * fl] = cx + (v[i3 * fl] - cx) * f;
        v[i3 * fl + 1] = cy + (v[i3 * fl + 1] - cy) * f;
    }
}

/* 44ECD6 submits one tile at a time. Use the shared image origin and
   the builder's actual screen scales for every tile. */
static void fit_ui_background(DWORD frame, float *v) {
    if (frame < 0x10054 || IsBadReadPtr((void*)(frame-0x54), 0x64)) return;
    DWORD ret = *(DWORD*)(frame+4);
    int badge = ret==HGA(0x77c90f,0x770cd0,0x778aef) || ret==HGA(0x77b754,0x76fb2f,0x777934) ||
                ret==HGA(0x77c532,0x7708f5,0x778712) || ret==HGA(0x77f3cc,0x773720,0x77b5ac) ||
                ret==HGA(0x77d2ee,0x7716a5,0x7794ce);
    int hud = badge || ret == INFO_BACKGROUND_RET;
    int hint = ret == HGA(0x717a28,0x70cb6d,0x713c05);
    int init = ret == HGA(0x717845,0x70c98a,0x713a23);
    int start = ret == HGA(0x717eb2,0x70cff1,0x71408d);
    if (!hud && !hint && !init && !start && ret != HGA(0x71822d,0x70d35d,0x714408)) return;
    DWORD image = *(DWORD*)(frame-0x54);
    if (init || hint) {
        /* Initial paint also serves ordinary loads and autosaves. */
        DWORD parent = *(DWORD*)frame;
        DWORD slot=parent-HGA(0x140,0x130,0x130);
        if (parent <= frame || IsBadReadPtr((void*)slot, 4)) return;
        DWORD screen = *(DWORD*)slot;
        if (screen < 0x10000 || IsBadReadPtr((void*)screen, 0x12) || *(int*)(screen+12) == 3) return;
        start = *(BYTE*)(screen+0x11);
        if (hint) {
            if (!start || IsBadReadPtr((void*)screen, 0x88) || image != *(DWORD*)(screen+0x84)) return;
            image = *(DWORD*)(screen+0x74); /* size of Start, not LoadPlusz */
        }
    }

    if (image < 0x10000 || IsBadReadPtr((void*)image, 0x14)) return;
    int w = *(int*)(image+0xC), h = *(int*)(image+0x10);
    float sx = *(float*)(frame-4), sy = *(float*)(frame-8);
    if (sx <= 0 || sy <= 0) return;
    float ox = *(float*)(frame+8) * sx, oy = *(float*)(frame+12) * sy;
    if (hud) {
        /* Fit to the authored size before the panel's placement rules. */
        int width = badge ? 24 : 279, height = badge ? 24 : 93;
        if (w > width && h > height && (long long)w*height == (long long)h*width)
            scale_icon_at(v, 4, 7, ox, oy, (float)width/w);
        return;
    }
    if (!start) {
        if (loading_upscale(w,h)) scale_icon_at(v, 4, 7, ox, oy, 300.0f/w);
        return;
    }
    if (w != 1600 || h != 1200) return;
    /* Init also draws the stock hint at the Start origin plus 325.
       Correct its origin only, or its corner survives in the left margin. */
    if (hint) {
        for (int i=0; i<4; ++i) {
            v[7*i] += g_shift-ox;
            v[7*i+1] += 325.0f*sy-oy;
        }
        return;
    }
    /* Return double-resolution Start tiles to the centered 800x600
       canvas used by the native progress bar and loading label. */
    for (int i=0; i<4; ++i) {
        v[7*i] = g_shift + (v[7*i]-ox)*0.5f;
        v[7*i+1] = (v[7*i+1]-oy)*0.5f;
    }
}

/* scale icon quads by `f` about the CENTER of this call's quads - keeps
   single-cell icons centered in their original bounds. */
static void scale_icon_center(float* v, DWORD vcount, int fl, float f) {
    float mnx = 1e30f, mxx = -1e30f, mny = 1e30f, mxy = -1e30f;
    DWORD i3;
    for (i3 = 0; i3 < vcount; i3++) {
        float x = v[i3 * fl];
        float y = v[i3 * fl + 1];
        if (x < mnx) mnx = x;
        if (x > mxx) mxx = x;
        if (y < mny) mny = y;
        if (y > mxy) mxy = y;
    }
    scale_icon_at(v, vcount, fl, (mnx + mxx) * 0.5f, (mny + mxy) * 0.5f, f);
}

/* ---- whole-icon size for multi-cell map icons: ecd6 saves its ECX
   (the atlas) to [ebp-0x54] in its prologue; the 4728e hook runs inside
   ecd6's loop with g_saved_ebp = ecd6's ebp, so the atlas is reachable
   directly from the hook. NO call-site wrappers / entry patches: the
   game rewrites its code at runtime and hijacking sites caused
   AV-swallowed calls (startup ECX was a small ID, not the atlas). ---- */
__attribute__((used)) static float g_icon_w = 0.0f;   /* whole icon size, screen px */
__attribute__((used)) static float g_icon_h = 0.0f;

/* returns 1 and sets g_icon_w/h if the atlas (ecd6's ECX) is valid */
static int atlas_dims_from_ebp(DWORD ebp) {
    DWORD atlas = *(DWORD*)(ebp - 0x54);
    if (!atlas || atlas < 0x10000 || IsBadReadPtr((void*)atlas, 0x40)) return 0;
    int cpr = *(int*)(atlas + 0x14);
    int cw = *(int*)(atlas + 0x1c);
    int ch = *(int*)(atlas + 0x20);
    int cnt = *(int*)(atlas + 0x30);
    if (cpr < 1 || cpr > 64 || cw < 1 || cw > 512 || ch < 1 || ch > 512 ||
        cnt < 1 || cnt > 4096) return 0;
    float dw = *(float*)(g_exe + DESIGN_RVA);
    float sx = (float)*(DWORD*)(g_exe + SCREEN_RVA) / dw;
    float sy = (float)*(DWORD*)(g_exe + SCREEN_RVA+4) / 600.0f;
    int rows = (cnt + cpr - 1) / cpr;
    g_icon_w = (float)(cpr * cw) * sx;
    g_icon_h = (float)(rows * ch) * sy;
    return 1;
}

/* ---- row height fix: FUN_004f21c2 (font-height accessor) returns
   [font+0x30] = cellH*scaleY, which the list renderers use as the row
   pitch -> rows wrap the text with excess height. Scale the return by
   ROW_FACTOR. Convention-agnostic trampoline: the caller sites (E8)
   are retargeted to a wrapper that swaps the return address for a
   scale stub and JMPs into the real runtime function; the function's
   own RET (whatever its convention) lands in the stub, which scales
   ST(0) and jumps to the saved caller return address. ---- */
__attribute__((used)) static void* g_rowh_real = (void*)0x004f21c2;
__attribute__((used)) static float g_rowh_factor = ROW_FACTOR;__attribute__((used)) static DWORD g_rowh_caller_ret = 0;
__attribute__((used)) static DWORD g_rowh_caller_edx = 0;

/* 529D60 supplies the height used by both drawing and hit testing. */
__attribute__((used,noinline)) static float display_row_height(DWORD *item,float scaled) {
    BYTE *popup=(BYTE*)item[2];
    if (!settings_owner(popup)) return scaled;
    BYTE *parent=*(BYTE**)(popup+0x2c);
    return parent[0x1c] ? SETTINGS_PITCH : (SETTINGS_PITCH+.5f)* *(float*)(g_exe+TEXT_RVA+0x24);
}

static DWORD popup_row_ret __attribute__((used))=0x529de9;
__attribute__((used, naked)) static void rowh_scale_stub(void) {
    __asm__ volatile (
        "fmuls _g_rowh_factor\n"
        "movl _popup_row_ret,%edx\n"
        "cmpl %edx, _g_rowh_caller_ret\n"
        "jne 1f\n"
        "pushal\n"
        "subl $4, %esp\n"
        "fstps (%esp)\n"
        "pushl -0x2c(%ebp)\n"
        "call _display_row_height\n"
        "addl $8, %esp\n"
        "popal\n"
        "1:\n"
        "movl _g_rowh_caller_edx, %edx\n"
        "jmp *_g_rowh_caller_ret\n"
    );
}

__attribute__((naked)) static void wrap_rowh_call(void) {
    __asm__ volatile (
        "popl %eax\n"
        "movl %eax, _g_rowh_caller_ret\n"
        "movl %edx, _g_rowh_caller_edx\n"
        "pushl $_rowh_scale_stub\n"
        "jmp *_g_rowh_real\n"
    );
}

static void patch_rowh_sites(void* exe) {
    static const DWORD shared[18] = {
        0x500e8d, 0x500ecb, 0x506ee4, 0x507ef3, 0x507f28, 0x517fde,
        0x51fad0, 0x520c0f, 0x521581, 0x522006, 0x529de4, 0x52d9d7,
        0x52da15, 0x718819, 0x73eeb3, 0x75e452, 0x75c69d, 0x7cee6b
    };
    static const DWORD russian[18] = {
        0x4ff5bb, 0x4ff5f9, 0x505748, 0x506a70, 0x506aa5, 0x5157df,
        0x51d3ab, 0x51e4cf, 0x51ee31, 0x51f87d, 0x527577, 0x52b0f0,
        0x52b12e, 0x70d940, 0x733935, 0x752b7e, 0x750e11, 0x7c235b
    };
    static const DWORD disc[]={
        0x500b0d,0x500b4b,0x506786,0x507ac6,0x507afb,0x5166fe,
        0x51e260,0x51f39f,0x51fd11,0x520796,0x528574,0x52c717,
        0x52c755,0x7149f4,0x73adb3,0x75a492,0x7586dd,0x7cadc3
    };
    const DWORD *sites=HGA(shared,russian,disc);
    for (int i = 0; i < 18; i++) {
        BYTE* p = (BYTE*)exe + (sites[i] - 0x400000);
        if (calls_target(p,(DWORD)g_rowh_real)) write_call(p,wrap_rowh_call);
    }
}

/* ---- viewport/clip centering (save-list crop fix): FUN_0044864e
   (renderer SetRect, vtable+0xa0) receives a 6-dword viewport
   {x,y,w,h,zmin,zmax} (ints + floats). UI widgets set authored
   left-box rects (x=0, w=800*scale) as the clip -> centered text gets
   cropped. Shift x by the centering shift when the rect is a left box
   (x==0, 100 < w < screen W). Wraps the 5 call sites (tail-jump). ---- */
__attribute__((used)) void setrect_probe(DWORD site, DWORD r) {
    (void)site;
    int x = *(int*)(r + 0);
    int w = *(int*)(r + 8);
    int W = (int)*(DWORD*)(g_exe + SCREEN_RVA);
    if (g_shift > 1.0f && w > 100 && w < W - 10) {
        *(int*)(r + 0) = x + (int)g_shift;
    }
}

__attribute__((used)) static void* g_setrect_real = (void*)0x0044864e;

__attribute__((used, naked)) static void wrap_setrect(void) {
    __asm__ volatile (
        "pushal\n"
        "movl 36(%esp), %ecx\n"
        "movl 32(%esp), %edx\n"
        "pushl %ecx\n"
        "pushl %edx\n"
        "call _setrect_probe\n"
        "addl $8, %esp\n"
        "popal\n"
        "jmp *_g_setrect_real\n"
    );
}

__attribute__((used, noinline)) static unsigned int techhit_c(DWORD node) {
    if (!g_exe) return 0;
    if (*(int*)(node + 0x18) == 0) return 0;
    DWORD slot = *(DWORD*)(node + 0x10);
    DWORD obj = 0;
    if (slot && slot > 0x10000 && !IsBadReadPtr((void*)slot, 4)) {
        obj = *(DWORD*)slot;
    }
    if (!obj || obj < 0x10000 || IsBadReadPtr((void*)obj, 0x110)) return 0;
    float x = *(float*)(g_exe + MOUSE_RVA);
    float y = *(float*)(g_exe + MOUSE_RVA+4);
    float xy[2];
    xy[0] = x - g_tech_mouse_shift;
    xy[1] = y;
    typedef unsigned int (__thiscall *HitTest)(DWORD,float*);
    return ((HitTest)HGA(0x9e15bc,0x9cfe5c,0x9dca7c))(obj,xy);
}

__attribute__((naked)) static void techhit_stub(void) {
    __asm__ volatile (
        "pushl %ecx\n"
        "call _techhit_c\n"
        "addl $4, %esp\n"
        "ret\n"
    );
}

static void patch_techhit(void* exe) {
    BYTE* p = (BYTE*)exe + HGA(0x3d7cb5,0x3cb043,0x3d3aa5);
    if (p[0] == 0xE9) return;
    if (p[0] != 0x55 || p[1] != 0x8B || p[2] != 0xEC) {
        return;
    }
    DWORD rel = (DWORD)((BYTE*)&techhit_stub - (p + 5));
    DWORD oldp;
    VirtualProtect(p, 5, PAGE_EXECUTE_READWRITE, &oldp);
    p[0] = 0xE9;
    *(DWORD*)(p + 1) = rel;
    VirtualProtect(p, 5, oldp, &oldp);
    log_line("== tech-tree node hit-test hooked ==\n");
}

/* 1.07 passes the viewport in ECX rather than on the stack. */
__attribute__((naked)) static void wrap_setrect107(void) {
    __asm__("pushal; pushl %ecx; pushl 36(%esp); call _setrect_probe; "
            "addl $8,%esp; popal; jmp *_g_setrect_real");
}
static void patch_setrect_sites(void* exe) {
    static const DWORD shared[5] = { 0x43cff9, 0x4474a2, 0x517996, 0x5208ee, 0x7ddf79 };
    static const DWORD russian[5] = { 0x43d385, 0x447803, 0x51519e, 0x51e1b4, 0x7d1290 };
    static const DWORD disc[5] = {0x43d1d9,0x447647,0x5160b6,0x51f07e,0x7d9d69};
    const DWORD *sites=HGA(shared,russian,disc);
    for (int i = 0; i < 5; i++) {
        BYTE* p = (BYTE*)exe + (sites[i] - 0x400000);
        if (calls_target(p,(DWORD)g_setrect_real)) write_call(p,HG(wrap_setrect,wrap_setrect107));
    }
}

/* ---- starmap label placement grid: 16:9 extension (v40) ----
   FUN_0077ee70 (placement check) and FUN_0077ed6a/FUN_0077edde (cell
   marks) keep a 800x600 occupancy grid (obj+0x1140, stride 600, cell
   = 1 design unit). At 16:9 the design width is 600*W/H (1066.67 @
   1080p), so the hardcoded x-bound 800 confines every label to the
   4:3 box (screen px 1440): stars past that edge get their labels
   placed inside the box and the label plates/footnotes stop at 1440.
   Fix: scale the x coordinate of all three grid accesses by
   800/designW = 800/(600*W/H) = 4H/3W (exact integer math, no FPU
   disturbance). A uniform x-scale preserves overlap relations and the
   y axis is untouched; the existing 480000-byte buffer keeps working
   (the grid is a scratch occupancy map, not an absolute layout).
   The functions are thiscall+stdcall (caller never cleans the stack,
   ret 0x10). ---- */

static int grid_sx(int v) {
    if (!g_exe) return v;
    int W = *(int*)(g_exe + SCREEN_RVA);
    int H = *(int*)(g_exe + SCREEN_RVA+4);
    if (W <= 0 || H <= 0) return v;
    return (int)(((long long)v * 4 * H) / (3LL * W));
}

/* FUN_0077ee70 clone with scaled x. Args: design x,y (label origin),
   w (measured text width), h (=14). The game checks x-5,y-5,w+10,h+10
   against the grid bounds and the occupied cells; low byte of the
   result is the pass/fail flag (caller does AND 0xFF / TEST).
   OverlappingLabels=1 skips the occupancy test (labels may overlap)
   but the screen-bounds test always runs, so labels stay on screen
   in both modes. */
__attribute__((used, noinline)) static unsigned int grid_check_c(DWORD obj, int x, int y, int w, int h) {
    x -= 5;
    y -= 5;
    w += 10;
    h += 10;
    int gx = grid_sx(x);
    int gx1 = grid_sx(x + w);
    if (gx1 >= 800 || gx < 0 || y < 0 || y + h >= 600) return 0;
    if (g_cfg_overlap_labels) return 1;
    if (obj < 0x10000 || IsBadReadPtr((void*)(obj + 0x1140), 480000)) return 0;
    BYTE* base = (BYTE*)(obj + 0x1140);
    if (base[gx1 * 600 + y] == 1 || base[gx * 600 + (y + h)] == 1 ||
        base[gx1 * 600 + (y + h)] == 1) {
        return 0;
    }
    int cx, cy;
    for (cx = gx; cx < gx1; cx += 4) {
        for (cy = y; cy < y + h; cy += 4) {
            if (base[cx * 600 + cy] == 1) return 0;
        }
    }
    return 1;
}

/* FUN_0077ed6a (unbounded mark) + FUN_0077edde (bounded mark) share
   this: mark all cells of the scaled rect, clamped to the buffer. */
__attribute__((used, noinline)) static void grid_mark_c(DWORD obj, int x, int y, int w, int h, int bounded) {
    int gx = grid_sx(x);
    int gx1 = grid_sx(x + w);
    int y0 = y;
    int y1 = y + h;
    if (gx < 0) gx = 0;
    if (gx1 > 800) gx1 = 800;
    if (y0 < 0) y0 = 0;
    if (y1 > 600) y1 = 600;
    if (gx1 <= gx || y1 <= y0) return;
    if (obj < 0x10000 || IsBadReadPtr((void*)(obj + 0x1140), 480000)) return;
    BYTE* base = (BYTE*)(obj + 0x1140);
    int cx, cy;
    for (cx = gx; cx < gx1; cx++) {
        for (cy = y0; cy < y1; cy++) {
            base[cx * 600 + cy] = 1;
        }
    }
}

__attribute__((naked)) static void grid_check_stub(void) {
    __asm__ volatile (
        "pushal\n"                 /* E; [E+0]=edi [E+4]=esi [E+8]=ebp [E+12]=esp [E+16]=ebx [E+20]=edx [E+24]=ecx(obj) [E+28]=eax; ret@E+32 x@E+36 y@E+40 w@E+44 h@E+48 */
        "movl 48(%esp), %eax\n"    /* h */
        "pushl %eax\n"
        "movl 48(%esp), %eax\n"    /* w */
        "pushl %eax\n"
        "movl 48(%esp), %eax\n"    /* y */
        "pushl %eax\n"
        "movl 48(%esp), %eax\n"    /* x */
        "pushl %eax\n"
        "movl 40(%esp), %eax\n"    /* obj (saved ecx) */
        "pushl %eax\n"
        "call _grid_check_c\n"
        "addl $20, %esp\n"
        "movl %eax, 28(%esp)\n"    /* stash the result in the saved-eax slot */
        "popal\n"
        "ret $16\n"
    );
}

__attribute__((naked)) static void grid_mark_stub(void) {
    __asm__ volatile (
        "pushal\n"
        "pushl $0\n"               /* bounded = 0 (FUN_0077ed6a) */
        "movl 52(%esp), %eax\n"    /* h */
        "pushl %eax\n"
        "movl 52(%esp), %eax\n"    /* w */
        "pushl %eax\n"
        "movl 52(%esp), %eax\n"    /* y */
        "pushl %eax\n"
        "movl 52(%esp), %eax\n"    /* x */
        "pushl %eax\n"
        "movl 44(%esp), %eax\n"    /* obj (saved ecx) */
        "pushl %eax\n"
        "call _grid_mark_c\n"
        "addl $24, %esp\n"
        "movl %eax, 28(%esp)\n"    /* stash in the saved-eax slot */
        "popal\n"
        "ret $16\n"
    );
}

__attribute__((naked)) static void grid_markb_stub(void) {
    __asm__ volatile (
        "pushal\n"
        "pushl $1\n"               /* bounded = 1 (FUN_0077edde) */
        "movl 52(%esp), %eax\n"    /* h */
        "pushl %eax\n"
        "movl 52(%esp), %eax\n"    /* w */
        "pushl %eax\n"
        "movl 52(%esp), %eax\n"    /* y */
        "pushl %eax\n"
        "movl 52(%esp), %eax\n"    /* x */
        "pushl %eax\n"
        "movl 44(%esp), %eax\n"    /* obj (saved ecx) */
        "pushl %eax\n"
        "call _grid_mark_c\n"
        "addl $24, %esp\n"
        "movl %eax, 28(%esp)\n"    /* stash in the saved-eax slot */
        "popal\n"
        "ret $16\n"
    );
}

static void patch_grid_fns(void* exe) {
    const DWORD sites[]={HGA(0x77ed6a,0x7730c5,0x77af4a),HGA(0x77edde,0x773139,0x77afbe),HGA(0x77ee70,0x7731cb,0x77b050)};
    static const void* stubs[3] = { &grid_mark_stub, &grid_markb_stub, &grid_check_stub };
    static int done = 0;
    for (int i = 0; i < 3; i++) {
        BYTE* p = (BYTE*)exe + (sites[i] - 0x400000);
        DWORD rel = (DWORD)((BYTE*)stubs[i] - (p + 5));
        if (p[0] == 0xE9 && *(DWORD*)(p + 1) == rel) continue;
        if (p[0] != 0x55 || p[1] != 0x8B || p[2] != 0xEC) {
            if (!done) {
                char buf[128];
                _snprintf(buf, sizeof(buf),
                    "== grid fn 0x%X entry mismatch (0x%02X 0x%02X 0x%02X) ==\n",
                    sites[i], p[0], p[1], p[2]);
                log_line(buf);
            }
            continue;
        }
        DWORD oldp;
        VirtualProtect(p, 5, PAGE_EXECUTE_READWRITE, &oldp);
        p[0] = 0xE9;
        *(DWORD*)(p + 1) = rel;
        VirtualProtect(p, 5, oldp, &oldp);
    }
    if (!done) {
        done = 1;
        log_line("== starmap label grid hooked ==\n");
    }
}

/* The HUD moves a single text widget, rebuilding its 20 #b# rows when a
   line expires. Use the line advance already computed by 4F0A57, rather
   than assuming the font is 14 units high or tracking individual strings. */
static int fly_enabled;
static volatile float fly_pitch __attribute__((used)) = 14.0f;
static void fly_measure(DWORD frame) {
    for (int depth=0; depth<8 && frame>=0x10000 && frame<0x7ffe0000; ++depth) {
        if (IsBadReadPtr((void*)(frame-0x10),0x18)) return;
        DWORD next=*(DWORD*)frame;
        if (next<=frame || next>=0x7ffe0000) return;
        if (*(DWORD*)(frame+4)==HGA(0x4efae9,0x4eea65,0x4ef82d)) {
            /* Parent is 4EF060: number of split lines and widget return. */
            if (IsBadReadPtr((void*)(next-0x14),0x1c) || *(DWORD*)(next+4)!=HGA(0x536cdc,0x5342c7,0x535a1c)) return;
            DWORD lines=*(DWORD*)(next-0x14);
            float pitch=*(float*)(frame-0x10);
            if (lines<20 || lines>21 || !(pitch>=8 && pitch<=24)) return;
            fly_pitch=pitch;
            return;
        }
        frame=next;
    }
}

/* 780FA1 truncates the frame bounds to design units, but submits text at
   the floating origin. Center Exo's common cap band (rows 8..35 of 48)
   against the actual inner frame. Descenders keep their normal baseline. */
static void align_map_label(DWORD owner,DWORD frame,float *v,DWORD count,DWORD stride) {
    /* The two native Russian builds use a different label path. */
    if (g_ru107 || g_disc || (owner!=0x784cab && owner!=0x784e48 && owner!=0x784eb0)) return;
    if (!g_exe || frame<0x10200 || stride!=28 || count<4 || count%4 ||
        IsBadReadPtr((void*)(frame-0x1fc),12)) return;
    int top=*(int*)(frame-0x1fc),bottom=*(int*)(frame-0x1f4);
    if (top<0 || top>600 || bottom!=top+14) return;
    float sy=*(DWORD*)(g_exe+SCREEN_RVA+4)/600.f;
    float height=v[15]-v[1];
    if (!(sy>0 && fabsf(height-13.f*sy)<0.01f && v[20]-v[6]==48.f/1024.f)) return;
    float y=(top+7)*sy-height*(22.f/48.f);
    float dy=y-v[1];
    if (!(fabsf(dy)<=1.5f*sy)) return;
    for (DWORD i=0;i<count;i++) v[i*7+1]+=dy;
}

/* Job has decorative ASCII but ordinary Cyrillic. Use the small HUD face
   for the entire formatted status (including digits, hyphen and brackets).
   Change only the two format arguments, never the shared font or decoder. */
static int status_sima;
static void patch_status_font(BYTE *exe) {
    static const char old[]="#fjob##w800##acenter##c255,100,100,%d#%s";
    static const char small[]="#fsima##w800##acenter##c255,100,100,%d#%s";
    if (!hg_loi(exe) || (!g_ru107 && !g_disc && memcmp(exe+0xf25ee,"\x0f\xb6\x4d\x97",4))) return;
    const DWORD sites[]={HGA(0x71a065,0x70f154,0x716240),HGA(0x77fdef,0x77404b,0x77bee8)};
    const DWORD formats[]={HGA(0xc286e0,0xc11cf0,0xc211d8),HGA(0xc2d974,0xc16f74,0xc2645c)};
    DWORD prev[2],unused,ptr=(DWORD)small;
    int n=0;
    for (;n<2;n++) {
        BYTE *p=(BYTE*)sites[n];
        if (*p!=0x68 || memcmp(p+1,&formats[n],4) || memcmp((void*)formats[n],old,sizeof(old)) ||
            !calls_target(p+9,HGA(0x58bac5,0x587d72,0x589c72)) ||
            !VirtualProtect(p+1,4,PAGE_EXECUTE_READWRITE,&prev[n])) break;
    }
    status_sima=n==2;
    while (n) {
        BYTE *p=(BYTE*)sites[--n]+1;
        if (status_sima) {
            memcpy(p,&ptr,4);
            FlushInstructionCache(GetCurrentProcess(),p,4);
        }
        VirtualProtect(p,4,prev[n],&unused);
    }
    log_line(status_sima ? "HUD: Russian pause and speed use sima\n" : "HUD: status format mismatch\n");
}

/* Transform all runs around the same #w800# center, even if the renderer
   submits the numeric prefix separately from the translated words. */
static int fit_status_caption(DWORD owner,float *v,DWORD count,int stride) {
    if (!status_sima || !g_exe || (owner!=HGA(0x77fe49,0x7740a5,0x77bf42) && owner!=HGA(0x71a0b4,0x70f1a3,0x71628f))) return 0;
    const DWORD *size=(const DWORD *)(g_exe+SCREEN_RVA);
    float sy=size[1]/600.f, cx=size[0]*.5f, cy=20.f*sy;
    if (sy<=0 || cx<=0) return 0;
    for (DWORD i=0;i<count;i++,v+=stride) {
        v[0]=cx+(v[0]-400.f*sy)*1.1f;
        v[1]=cy+(v[1]-12.f*sy)*1.1f;
    }
    return 1;
}

/* 4728e = indexed quads (queue text + font-atlas icons).
   Shift ONLY the text queue path (0x38670..0x398D0). Tooltips
   (FUN_00553274), map labels (FUN_00780fa1), the BL squad panel
   (FUN_0077efc8) and the settings popup rows (0x52A188/0x52A1FD with
   origin x > 500) never shift. */
__attribute__((used)) void qlog_text(DWORD caller, DWORD verts, DWORD vcount, DWORD stride) {
    soft_tag(caller,verts);
    if (!verts || verts < 0x10000) return;
    if (vcount < 1) return;
    if (caller==HGA(0x4e929f,0x4e85ab,0x4e909f)) return; /* already projected */
    if (vcount > 4096) vcount = 4096;
    if (IsBadReadPtr((void*)verts, stride * vcount)) return;
    float* v = (float*)verts;
    int fl = (int)(stride / 4);
    if (fl < 3) fl = 7;
    DWORD rva = caller - 0x400000;
    if (rva == HGA(0x4ef9e,0x4f37d,0x4f1ce) && vcount == 4 && stride == 0x1C)
        fit_ui_background(g_saved_ebp, v);
    int is_queue = rva >= HGA(0x38670,0x389fe,0x38880) && rva <= HGA(0x398d0,0x39c50,0x39b20);
    if (is_queue) {
        /* our own version-suffix text batch - no shift rules may touch
           it (its x is computed from the version text's final on-screen
           right edge). */
        if (g_suffix_draw) return;
        /* keep the rowh + setrect call-site wrappers alive (the game
           rewrites code at runtime); re-assert on every text draw */
        if (g_exe) {
            patch_rowh_sites(g_exe);
            patch_setrect_sites(g_exe);
        }
        DWORD i;
        float minx = 1e30f, maxx = -1e30f;
        for (i = 0; i < vcount; i++) {
            float x = v[i * fl];
            if (x < minx) minx = x;
            if (x > maxx) maxx = x;
        }
        DWORD owner_frame = 0;
        DWORD owner = walk_owner_ret(&owner_frame);
        if (fit_status_caption(owner,v,vcount,fl)) return;
        int popup_rows = owner==HGA(0x52a188,0x527916,0x528918) || owner==HGA(0x52a1fd,0x52798b,0x52898d);
        if (settings_left>0 && popup_rows) {
            settings_align_batch(v,vcount,fl,minx,maxx);
            return;
        }
        /* EntityName is centered on the projected TL miniature by 0x79D25B.
           0x536A0F saves the text widget's this at [EBP-0xD0]. Match the
           HUD's actual widget so other labels using this renderer still shift. */
        if (g_shift > 1.0f && g_exe && owner_frame &&
            (owner == HGA(0x536cdc,0x5342c7,0x535a1c) || owner == HGA(0x5374c8,0x5349df,0x536208))) {
            DWORD hud = *(DWORD*)(g_exe + HUD_RVA);
            DWORD slot = owner_frame-HG(0xd0,0xd4);
            if (hud >= 0x10000 && !IsBadReadPtr((void*)hud, 0x4C) &&
                !IsBadReadPtr((void*)slot, 4)) {
                DWORD widget = *(DWORD*)slot;
                if (widget && widget == *(DWORD*)(hud + 0x48)) return;
            }
        }
        /* tooltip popup text: drawn by FUN_00553274 (0x553274..0x553c20,
           the tooltip builder). The BOX never gets the centering shift,
           so the TEXT must not either. */
        int is_tooltip = tooltip_owner(owner);
        /* v42: some dropdown popup lists are built through the tooltip
           system: their row TEXT arrives with a different direct owner
           (e.g. 0x536CDC = FUN_00536a0f) but the tooltip builder
           FUN_00553274 sits in the owner CHAIN. The game positions
           those rows at the click point in the full design space - a
           +g_shift would displace them right of their box ("randomly
           misaligned"). Detect the tooltip fn in the chain and treat
           like tooltips (never shift). */
        int chain_tip = 0;
        if (!is_tooltip) {
            DWORD chain[4];
            walk_owner_chain(chain, 4);
            for (int k = 0; k < 4; k++) {
                if (tooltip_owner(chain[k])) {
                    chain_tip = 1;
                    break;
                }
            }
        }
        /* map labels: owner inside FUN_00780fa1 (0x780fa1..0x787958, the
           map/screen label renderer). Planet-screen text (FUN_00536a0f)
           shifts normally. */
        int is_map = map_owner(owner);
        if (is_map) align_map_label(owner,owner_frame,v,vcount,stride);
        /* BL squad-panel text: FUN_0077efc8 (0x77EFC8..0x780C82) positions
           the whole bottom-left squad panel in the centered design space
           -> a +g_shift would double-shift it. The whole renderer range
           skips the shift (user-verified: "max" texts sit at the left
           edge of the 16:9 screen). */
        float ox = 0.0f;
        DWORD obj = 0;
        if (g_exe) {
            obj = *(DWORD*)(g_exe + TEXT_RVA);
            if (obj && !IsBadReadPtr((void*)obj, 0x40)) {
                ox = *(float*)(obj + 0x24);
            }
        }
        int squad_all = owner >= HGA(0x77efc8,0x773323,0x77b1a8) && owner <= HGA(0x780c82,0x774eb7,0x77cd7a);
        int hud_centered = (owner >= HGA(0x77efc8,0x773323,0x77b1a8) && owner <= HGA(0x780fa1,0x7751ba,0x77d084) && ox>100.f) || squad_all;
        /* v62: the BL panel "Max" capacity labels (owners 0x77FB2D/
           0x77FB87/0x77FBE1). The squad range skips the general shift
           so they stay at the authored left edge; the user wants them
           +10 physical px right (10*(Hf/1080) game px). */
        int is_max_label = owner==HGA(0x77fb2d,0x773da3,0x77bc37) || owner==HGA(0x77fb87,0x773dfd,0x77bc91) ||
                           owner==HGA(0x77fbe1,0x773e57,0x77bceb);
        /* option-popup rows: FUN_0052a0e0 draws its rows via two
           funnel calls (rets 0x52A188/0x52A1FD) and is called ONLY by
           the popup renderer FUN_00525e9e. The popup OBJECT's x is
           now centered by the clamp hook (v45) -> the rows draw at the
           centered position already; the general +g_shift must NEVER
           apply to them. */
        /* v55: NO special rule for the 0x536CDC planet-widget texts.
           The v50-v54 popup-bounds test was WRONG: the MP screen's own
           value texts (0x536CDC owner, scattered y) fell inside the
           open popup's rectangle and were skipped -> "misplaced label
           next to the popup". The planet production popup's rows also
           draw via 0x536CDC, but they land on the shifted box
           CORRECTLY with the general shift: the box gets +133.33 from
           the object shift and the rows get +133.33 from the general
           shift - identical amounts. The option popups' rows all draw
           via FUN_0052a0e0 (popup_rows above) and skip. */
        /* v38: floating messages draw via the planet text fn
           FUN_00536a0f (owner 0x536CDC) with origin x = 10.0 while
           flying -> keep them at the authored left edge. Per the
           user's plan the renderer is centered by DEFAULT (everything
           gets the general shift) and ONLY the messages are moved
           back left: the message origin is EXACTLY 10.0, so the
           exclusion is narrowed to ox 5..20 - any other text drawn
           by this renderer at a small origin (e.g. the Morale at
           ox~0) stays centered. */
        int msg_fly = (widget_owner(owner) &&
                       ox >= 5.0f && ox <= 20.0f);
        if (fly_enabled && owner==HGA(0x536cdc,0x5342c7,0x535a1c) && ox==10.0f) fly_measure(g_saved_ebp);
        /* v30 REMOVED in v60: the BL ship-list text shift (owner 0x77F162)
           is superseded - the ship-panel scene view shift moves the ships
           and the names follow the projection; the old -g_shift would
           double-shift them. */
        /* v32: PAUSED / x SPEED - the top-center labels drawn by the
           squad HUD FUN_0077efc8 via "#fjob##w800##acenter#..." (the
           game centers them in the 4:3 box = design center 400). The
           squad exclusion below leaves them there -> center on 16:9. */
        if (g_shift > 1.0f && squad_all && minx >= 0.0f && maxx <= g_thresh) {
            float Wf = (float)*(DWORD*)(g_exe + SCREEN_RVA);
            float dwf = *(float*)(g_exe + DESIGN_RVA);
            if (Wf > 0.0f && dwf > 0.0f) {
                float d = Wf / dwf;
                float desctr = (minx + maxx) * 0.5f / d;
                if (desctr >= 320.0f && desctr <= 480.0f) {
                    float mny = 1e30f;
                    DWORD i2;
                    for (i2 = 0; i2 < vcount; i2++) {
                        float y = v[i2 * fl + 1];
                        if (y < mny) mny = y;
                    }
                    if (mny < 200.0f) {
                        float dx = Wf * 0.5f - (minx + maxx) * 0.5f;
                        for (i2 = 0; i2 < vcount; i2++) {
                            v[i2 * fl] += dx;
                        }
                    }
                }
            }
        }
        if (g_exe && top_info_owner(owner)) {
            place_top_info(v,vcount,fl,0);
        }
        else if (g_exe && is_max_label) {
            float Hf = (float)*(DWORD*)(g_exe + SCREEN_RVA+4);
            float mx = 10.0f * (Hf / 1080.0f);
            for (i = 0; i < vcount; i++) {
                v[i * fl] += mx;
            }
        }
        else if (g_shift > 1.0f && !is_tooltip && !chain_tip && !is_map &&
            !hud_centered && !popup_rows && !msg_fly &&
            minx >= 0.0f && maxx <= g_thresh) {
            for (i = 0; i < vcount; i++) {
                v[i * fl] += g_shift;
            }
        }
        /* v58: the portrait message window's text. While a message is
           up, the FUN_00536a0f texts inside the message window's
           authored box (design y 250..570, right edge 590..820 - the
           body lines centered in the authored 548..779 box AND the
           "1/2" count text at y 262) are the message lines - anchor
           them to the 16:9 right edge with an EXTRA +g_shift (total =
           W - 800*scale, the same rshift as the TR panel) plus a small
           calibration offset. The flying messages (msg_fly) and other
           renderer texts (planet panel at x<590) stay.
            v78: the lower x bound was 520 - the planet production
            numbers Num1-4 (PlanetInfo.inf, authored x 535..582,
            y 432..567) fell inside and jumped +240px right whenever a
            message arrived. 590 sits in the gap: nums <= 582, message
            texts >= 657. */
        if (g_shift > 1.0f && !msg_fly &&
            widget_owner(owner)) {
            if (msg_window_active_grace()) {
                float Wf = (float)*(DWORD*)(g_exe + SCREEN_RVA);
                float Hf = (float)*(DWORD*)(g_exe + SCREEN_RVA+4);
                float dw = *(float*)(g_exe + DESIGN_RVA);
                if (Wf > 0.0f && dw > 0.0f) {
                    float sy = Hf / 600.0f;
                    float dx1 = maxx / (Wf / dw);
                    float mny = 1e30f;
                    DWORD i2;
                    for (i2 = 0; i2 < vcount; i2++) {
                        float y = v[i2 * fl + 1];
                        if (y < mny) mny = y;
                    }
                    float dy0 = mny / sy;
                    if (dy0 >= 250.0f && dy0 <= 570.0f &&
                        dx1 >= 590.0f && dx1 <= 820.0f) {
                        float extra = MSG_TEXT_EXTRA * (Hf / 1080.0f);
                        for (i2 = 0; i2 < vcount; i2++) {
                            v[i2 * fl] += g_shift + extra;
                        }
                    }
                }
            }
        }
        /* capture the version text ("Version 1.09", authored design
           (646, 582)) by its POSITION, not its owner (the runtime
           funnel's frames break the owner-chain walk). The batch has
           already been shifted (+g_shift) here, so subtract it to get
           the authored x. The version text itself is never patched -
           we only measure it + draw the suffix next to it. */
        if (g_exe) {
            float Wf = (float)*(DWORD*)(g_exe + SCREEN_RVA);
            float Hf = (float)*(DWORD*)(g_exe + SCREEN_RVA+4);
            float dw = *(float*)(g_exe + DESIGN_RVA);
            if (Wf > 0.0f && dw > 0.0f && Hf > 0.0f) {
                float sx = Wf / dw;
                float sy = Hf / 600.0f;
                float mnx = 1e30f, mxx = -1e30f, mny = 1e30f, mxy = -1e30f;
                DWORD i3;
                for (i3 = 0; i3 < vcount; i3++) {
                    float x = v[i3 * fl];
                    float y = v[i3 * fl + 1];
                    if (x < mnx) mnx = x;
                    if (x > mxx) mxx = x;
                    if (y < mny) mny = y;
                    if (y > mxy) mxy = y;
                }
                float dx0 = (mnx - g_shift) / sx;
                float dy0 = mny / sy;
                if (owner == HGA(0x3d4870,0x7c7afa,0x7d06a1) ||
                    (dx0 >= 630.0f && dx0 <= 665.0f &&
                     dy0 >= 565.0f && dy0 <= 595.0f &&
                     (mxy - mny) < 60.0f * (Hf / 1080.0f) &&
                     vcount >= 24 && vcount <= 160)) {
                    /* v80: in-game tooltips/labels inside the same
                       design box triggered the suffix with foreign
                       first glyphs - the per-frame sfactor/crop then
                       rendered the version number glitched + stretched
                       at the tooltip's spot. Gate on the version text's
                       own leading glyphs (V e r): the batch's glyph
                       quads are sequential, so glyph q starts at
                       vertex 4q; its TL UV must equal the matched
                       font's record. g_sfont==0 (the first menu
                       capture) is allowed through - the font lookup
                       inside only succeeds for a 'V' first glyph. */
                    int ver_match = (g_sfont == 0);
                    if (g_sfont && !IsBadReadPtr((void*)g_sfont_recs, 0x14)) {
                        ver_match = 1;
                        for (int q = 0; q < 3; q++) {
                            int gi = version_glyph(q) - (int)g_sfont_first;
                            if (gi < 0 || gi >= (int)g_sfont_count) { ver_match = 0; break; }
                            float* r = (float*)(g_sfont_recs + gi * 0x14);
                            if (IsBadReadPtr((void*)r, 0x14)) { ver_match = 0; break; }
                            float u = v[(q * 4) * fl + 5];
                            float w = v[(q * 4) * fl + 6];
                            if (fabsf(u - r[1]) > 0.002f || fabsf(w - r[2]) > 0.002f) {
                                ver_match = 0;
                                break;
                            }
                        }
                    }
                    if (ver_match) {
                        g_ver_maxx = mxx;
                        ver_suffix_glyphs(v, vcount, fl, mny, mxy);
                    }
                }
            }
        }
        /* 2x font: metrics are fixed at the source (font_metrics_scan) so the
           quads arriving here are already 1x. v23's per-draw x/y x0.5
           compensation is REMOVED. */
        font_metrics_scan();
    }
    else {
        /* v42/v50: shift the planet-widget vertical bars (3-quad IM
           draws via 0xEBDBB, y 400..1200 - the morale bar + building
           slots) ONLY when the call chain goes through the planet
           screen fn FUN_0074d20c (0x74D20C..0x750E80). The world
           asteroid-cloud sprite shares the draw signature but is
           rendered from the game view - the chain check keeps it
           untouched (user-verified absent in v38). */
        if (rva == HGA(0xebdbb,0xeb036,0xebbbb) && vcount == 12) {
            float mnx = 1e30f, mxx = -1e30f, mny = 1e30f, mxy = -1e30f;
            DWORD i;
            for (i = 0; i < vcount; i++) {
                float x = v[i * fl];
                float y = v[i * fl + 1];
                if (x < mnx) mnx = x;
                if (x > mxx) mxx = x;
                if (y < mny) mny = y;
                if (y > mxy) mxy = y;
            }
            if (g_shift > 1.0f && mnx >= 0.0f && mxx <= g_thresh &&
                mny > 400.0f && mxy < 1200.0f) {
                DWORD chain[4];
                walk_owner_chain(chain, 4);
                int k, planet = 0;
                for (k = 0; k < 4; k++) {
                    if (planet_owner(chain[k])) {
                        planet = 1;
                        break;
                    }
                }
                if (planet) {
                    for (i = 0; i < vcount; i++) {
                        v[i * fl] += g_shift;
                    }
                }
            }
        }
        /* v34: technology tree node icons + name labels draw via 4728e
           from call site 0x3864F (just outside the queue range) with
           the TechTreeScreen methods as owners - shift by g_shift. */
        {
            DWORD ttown = walk_owner_ret(NULL);
            if (g_shift > 1.0f && tech_owner(ttown)) {
                DWORD i2;
                for (i2 = 0; i2 < vcount; i2++) {
                    v[i2 * fl] += g_shift;
                }
            }
        }
        /* v56: the EditField text-entry CARET. The caret is drawn as a
           "|" glyph via FUN_00437bb4 (a non-queue text renderer - its
           4728e caller is outside the queue range) from the EditField
           draw fn FUN_005074c9 (0x5074C9..0x507CF7, the MP chat box +
           player name field). The general shift never sees it -> the
           caret stays in the left-aligned 4:3 box while the field's
           text (queue path) is centered. Shift it by owner + the
           single-glyph batch signature. */
        if (g_shift > 1.0f && vcount >= 4 && vcount <= 16 && stride == 0x1c) {
            DWORD cowner = walk_owner_ret(NULL);
            if (cowner >= HGA(0x5074c9,0x5060db,0x50711e) && cowner <= HGA(0x507cf7,0x506874,0x5078ca)) {
                float mnx = 1e30f, mxx = -1e30f;
                DWORD i2;
                for (i2 = 0; i2 < vcount; i2++) {
                    float x = v[i2 * fl];
                    if (x < mnx) mnx = x;
                    if (x > mxx) mxx = x;
                }
                if (mnx >= 0.0f && mxx <= g_thresh) {
                    for (i2 = 0; i2 < vcount; i2++) {
                        v[i2 * fl] += g_shift;
                    }
                }
            }
        }
        /* icon/sprite path (FUN_0044efac/ecd6 = 0x4ECD6..0x4F22A):
           shift icons drawn by the UI panels, never world/map icons.
           Whitelist: FUN_0077ae14 (0x77AE14..0x77D5A2, empire-info top
           bar), FUN_0074d20c (planet-screen icons, 0x74D20C..0x750E80),
           FUN_005311b4 (scrollbar slider, 0x5311B4..0x5317D5).
           World/map icons (FUN_00780fa1) and the cursor stay; the map
           icons get SCALED (see above) but never shifted. */
        if (rva >= HGA(0x4ecd6,0x4f0d4,0x4ef06) && rva <= HGA(0x4f22a,0x4f61f,0x4f45a)) {
            DWORD iowner = walk_owner_ret(NULL);
            /* 717243 paints both buffers before 717BA5 updates the panel.
               Pair each 800-space label with its progress draw so no
               unshifted pixels survive outside the panel. */
            if (g_shift > 1.0f && g_saved_ebp > 0x10000 &&
                !IsBadReadPtr((void*)(g_saved_ebp + 0x10), 8)) {
                DWORD lret = *(DWORD*)(g_saved_ebp + 4) - 0x400000;
                if (lret == HGA(0x31797b,0x30cac0,0x313b59) || lret == HGA(0x3184c4,0x30d5ea,0x31469f) ||
                    lret == HGA(0x3178e7,0x30ca2c,0x313ac5) || lret == HGA(0x318430,0x30d556,0x31460b) ||
                    lret == HGA(0x317aa7,0x30cbec,0x313c84) || lret == HGA(0x31856b,0x30d692,0x314746) ||
                    lret == HGA(0x317ffd,0x30d132,0x3141d8)) {
                    DWORD i;
                    float mnx = 1e30f, mxx = -1e30f;
                    for (i = 0; i < vcount; i++) {
                        float x = v[i * fl];
                        if (x < mnx) mnx = x;
                        if (x > mxx) mxx = x;
                    }
                    if (mnx >= 0.0f && mxx <= g_thresh) {
                        for (i = 0; i < vcount; i++) {
                            v[i * fl] += g_shift;
                        }
                    }
                }
            }
            /* v24.54: sound-settings slider THUMBS = ecd6 draws from the
               thumb renderer FUN_0050dcxx (ret 0x50DCF2, ~24 design wide).
               The grooves (0x10F58D) already get the popup shift; the
               thumbs lag 240px behind -> shift them too. */
            if (g_shift > 1.0f && g_saved_ebp > 0x10000 &&
                !IsBadReadPtr((void*)(g_saved_ebp + 4), 4) &&
                *(DWORD*)(g_saved_ebp + 4) == HGA(0x50dcf2,0x50b510,0x50c5f2)) {
                DWORD i;
                for (i = 0; i < vcount; i++) {
                    v[i * fl] += g_shift;
                }
            }
            /* v24.45: yes/no popup widgets (box + buttons) draw via the
               generic widget-icon path: FUN_0050f465 -> ecd6 (ret
               0x50F58D). FUN_0050f465 only fires for popup-style
               widgets (observed: the quit dialog box + Yes/No buttons;
               regular menu/HUD icons use other renderers), and they are
               authored in the 800-space -> shift left-box draws. */
            if (g_shift > 1.0f && rva == HGA(0x4ef9e,0x4f37d,0x4f1ce) && g_saved_ebp > 0x10000 &&
                !IsBadReadPtr((void*)(g_saved_ebp + 4), 4) &&
                *(DWORD*)(g_saved_ebp + 4) == HGA(0x50f58d,0x50cd94,0x50de8d)) {
                DWORD i;
                float mnx = 1e30f, mxx = -1e30f;
                for (i = 0; i < vcount; i++) {
                    float x = v[i * fl];
                    if (x < mnx) mnx = x;
                    if (x > mxx) mxx = x;
                }
                if (mnx >= 0.0f && mxx <= g_thresh) {
                    for (i = 0; i < vcount; i++) {
                        v[i * fl] += g_shift;
                    }
                }
            }
            /* v30 REMOVED in v60: the BL "in production" icon shift
               (ecd6 ret 0x77F3CC) is superseded - it follows the ship
               scene projection like the names; the old -g_shift would
               double-shift it. */
            /* icon size scale: cursor sprite (ecd6 call site 0x43520A,
               ret 0x43520F), the scrollbar slider (FUN_005311b4, ecd6
               call site 0x531378, ret 0x53137D) and the MAP icons
               (FUN_00780fa1, ecd6 call sites 0x780B1F/0x782DF4, rets
               0x780B24/0x782DF9). g_saved_ebp = the caller's (ecd6's)
               ebp (the tracer E9-jumps in before 4728e's prologue runs),
               so [g_saved_ebp+8/+0xC] = ecd6's first two stack args =
               the icon origin (design coords). Exact call-site checks
               only - no frame walking (a broad owner range caught
               unrelated draws, e.g. the scrollbar slider). */
            if (rva == HGA(0x4ef9e,0x4f37d,0x4f1ce) && g_saved_ebp > 0x10000 &&
                !IsBadReadPtr((void*)(g_saved_ebp + 0x10), 8)) {
                DWORD eret = *(DWORD*)(g_saved_ebp + 4);
                int map_icon=eret==HGA(0x780b24,0x774d5a,0x77cc1c) || eret==HGA(0x782df9,0x776fe0,0x77ef21);
                if (eret==HGA(0x43520f,0x435690,0x43542f) || eret==HGA(0x53137d,0x52ea13,0x5300bd) || map_icon) {
                    if (eret==HGA(0x43520f,0x435690,0x43542f)) {
                        /* cursor: origin-anchored (tip stays at mouse) */
                        scale_icon_quads(g_saved_ebp, v, vcount, fl, g_cfg_cursor_scale);
                    }
                    else if (map_icon) {
                        /* map icons: whole-icon centered scale. The atlas
                           (ecd6's ECX) = [g_saved_ebp-0x54]; multi-cell
                           icons scale about origin + half the atlas grid
                           so they shrink as one piece. */
                        if (atlas_dims_from_ebp(g_saved_ebp)) {
                            float dw = *(float*)(g_exe + DESIGN_RVA);
                            float sx = (float)*(DWORD*)(g_exe + SCREEN_RVA) / dw;
                            float sy = (float)*(DWORD*)(g_exe + SCREEN_RVA+4) / 600.0f;
                            float cx = *(float*)(g_saved_ebp + 8) * sx + g_icon_w * 0.5f;
                            float cy = *(float*)(g_saved_ebp + 12) * sy + g_icon_h * 0.5f;
                            scale_icon_at(v, vcount, fl, cx, cy, g_cfg_icon_scale);
                        }
                        else {
                            scale_icon_center(v, vcount, fl, g_cfg_icon_scale);
                        }
                    }
                    else {
                        /* slider: per-call center (verified fine) */
                        scale_icon_center(v, vcount, fl, g_cfg_icon_scale);
                    }
                }
            }
            if (g_exe && top_info_owner(iowner))
                place_top_info(v,vcount,fl,iowner==INFO_BACKGROUND_RET);
            int do_icon = (planet_owner(iowner) ||
                            (iowner >= HGA(0x5311b4,0x52e84b,0x52fef4) && iowner <= HGA(0x5317d5,0x52ee68,0x530515)) ||
                           /* v42: MP setup screen (FUN_007ce33c +
                              FUN_007cec54, 0x7ce33c..0x7cef09): empire/team
                              icons of the player rows, authored in the
                              800-space */
                           mp_owner(iowner) ||
                           /* v42: MP map-settings row (FUN_007c3968,
                              0x7c3968..0x7c4d7a, called from FUN_007b957a):
                              the 3 setting icons at design x 535/600/675 */
                            (iowner >= HGA(0x7c3968,0x7b71e2,0x7bfa94) && iowner <= HGA(0x7c4d7a,0x7b85ca,0x7c0ea6)));
            if (do_icon && g_shift > 1.0f) {
                DWORD i;
                float minx = 1e30f, maxx = -1e30f;
                for (i = 0; i < vcount; i++) {
                    float x = v[i * fl];
                    if (x < minx) minx = x;
                    if (x > maxx) maxx = x;
                }
                if (minx >= 0.0f && maxx <= g_thresh) {
                    for (i = 0; i < vcount; i++) {
                        v[i * fl] += g_shift;
                    }
                }
            }
        }
        else if (rva == HGA(0x4f2d4,0x4f691,0x4f504) && g_saved_ebp > 0x10000) {
            /* efac path (4728e call 0x44F2CF): the scrollbar slider's
               alt path (44f648 direct, ret 0x53140F).
               g_saved_ebp = efac's ebp; [g_saved_ebp] = 44f648's ebp. */
            DWORD cb = *(DWORD*)g_saved_ebp;
            if (cb > 0x10000 && !IsBadReadPtr((void*)(g_saved_ebp + 0x10), 8) &&
                !IsBadReadPtr((void*)(cb + 4), 4) && *(DWORD*)(cb + 4) == HGA(0x53140f,0x52eaa5,0x53014f)) {
                scale_icon_center(v, vcount, fl, g_cfg_icon_scale);
                if (g_shift > 1.0f) {
                    DWORD i2;
                    float minx = 1e30f, maxx = -1e30f;
                    for (i2 = 0; i2 < vcount; i2++) {
                        float x = v[i2 * fl];
                        if (x < minx) minx = x;
                        if (x > maxx) maxx = x;
                    }
                    if (minx >= 0.0f && maxx <= g_thresh) {
                        for (i2 = 0; i2 < vcount; i2++) {
                            v[i2 * fl] += g_shift;
                        }
                    }
                }
            }
            /* the FUN_0044f648 variant of the popup widget draw (ret into
               FUN_0050f465 = 0x50F5E7): same centering as the ecd6 path */
            else if (g_shift > 1.0f && cb > 0x10000 &&
                     !IsBadReadPtr((void*)(g_saved_ebp + 0x10), 8) &&
                     !IsBadReadPtr((void*)(cb + 4), 4) && *(DWORD*)(cb + 4) == HGA(0x50f5e7,0x50cdee,0x50dee7)) {
                DWORD i2;
                float minx = 1e30f, maxx = -1e30f;
                for (i2 = 0; i2 < vcount; i2++) {
                    float x = v[i2 * fl];
                    if (x < minx) minx = x;
                    if (x > maxx) maxx = x;
                }
                if (minx >= 0.0f && maxx <= g_thresh) {
                    for (i2 = 0; i2 < vcount; i2++) {
                        v[i2 * fl] += g_shift;
                    }
                }
            }
        }
    }
}

__attribute__((naked)) static void quad_trace_471f6(void) {
    __asm__ volatile (
        "movl %ebp, _g_saved_ebp2\n"
        "pushal\n"
        "movl 32(%esp), %ecx\n"
        "movl 44(%esp), %eax\n"
        "movl 40(%esp), %edx\n"
        "movl 48(%esp), %ebx\n"
        "shll $1, %edx\n"
        "pushl %ebx\n"
        "pushl %edx\n"
        "pushl %eax\n"
        "pushl %ecx\n"
        "call _qlog_quad\n"
        "addl $16, %esp\n"
        "popal\n"
        "pushl %ebp\n"
        "movl %esp, %ebp\n"
        "subl $0xC, %esp\n"
        "jmp *_g_471f6_resume\n"
    );
}

__attribute__((naked)) static void quad_trace_4728e(void) {
    __asm__ volatile (
        "movl %ebp, _g_saved_ebp\n"
        "pushal\n"
        "movl 36(%esp), %eax\n"
        "movl %eax, _g_4728e_arg0\n"
        "movl 40(%esp), %eax\n"
        "movl %eax, _g_4728e_arg1\n"
        "movl 44(%esp), %eax\n"
        "movl %eax, _g_4728e_arg2\n"
        "movl 48(%esp), %eax\n"
        "movl %eax, _g_4728e_arg3\n"
        "movl 52(%esp), %eax\n"
        "movl %eax, _g_4728e_arg4\n"
        "movl 56(%esp), %eax\n"
        "movl %eax, _g_4728e_arg5\n"
        "movl 60(%esp), %eax\n"
        "movl %eax, _g_4728e_arg6\n"
        "movl 64(%esp), %eax\n"
        "movl %eax, _g_4728e_arg7\n"
        "movl 32(%esp), %ecx\n"
        "movl 60(%esp), %eax\n"
        "movl 64(%esp), %ebx\n"
        "movl 48(%esp), %edx\n"
        "shll $1, %edx\n"
        "pushl %ebx\n"
        "pushl %edx\n"
        "pushl %eax\n"
        "pushl %ecx\n"
        "call _qlog_text\n"
        "addl $16, %esp\n"
        "popal\n"
        "pushl %ebp\n"
        "movl %esp, %ebp\n"
        "subl $0xC, %esp\n"
        "jmp *_g_4728e_resume\n"
    );
}

/* The 1.07 fastcall draws receive args 0/1 in ECX/EDX. After PUSHAD
   the caller is at +32 and args 2..7 start at +36. Keep the registers
   intact for the native spills immediately after the six-byte prologue. */
__attribute__((naked)) static void plain107(void) {
    __asm__("movl %ebp,_g_saved_ebp2; pushal; shll $1,%edx; "
            "pushl 40(%esp); pushl %edx; pushl 44(%esp); pushl 44(%esp); "
            "call _qlog_quad; addl $16,%esp; popal; "
            "pushl %ebp; movl %esp,%ebp; subl $0x14,%esp; jmp *_g_471f6_resume");
}

__attribute__((naked)) static void indexed107(void) {
    __asm__("movl %ebp,_g_saved_ebp; pushal; "
            "movl %ecx,_g_4728e_arg0; movl %edx,_g_4728e_arg1; "
            "movl 44(%esp),%eax; movl %eax,_g_4728e_arg4; "
            "movl 48(%esp),%eax; movl %eax,_g_4728e_arg5; "
            "movl 56(%esp),%eax; movl %eax,_g_4728e_arg7; "
            "movl 40(%esp),%edx; shll $1,%edx; "
            "pushl %eax; pushl %edx; pushl 60(%esp); pushl 44(%esp); "
            "call _qlog_text; addl $16,%esp; popal; "
            "pushl %ebp; movl %esp,%ebp; subl $0x14,%esp; jmp *_g_4728e_resume");
}

static void patch_quad_traces(void* exe) {
    const BYTE frame[]={0x55,0x8b,0xec,0x83,0xec,HG(0x0c,0x14)};
    g_471f6_resume=DRAW_PLAIN+6;
    g_4728e_resume=DRAW_INDEXED+6;
    patch_mid(exe,DRAW_PLAIN,HG(quad_trace_471f6,plain107),frame,sizeof(frame),"plain draw");
    patch_mid(exe,DRAW_INDEXED,HG(quad_trace_4728e,indexed107),frame,sizeof(frame),"indexed draw");
}

/* ---- sound slider click-zone shift (v24.55) ----
   FUN_0050e183 (slider widget event handler), event 5 (click/track):
   index = (mouse_x - xmin - w/2) / ((xmax-xmin-w)/(count-1)) with the
   mouse x as an INT at [ebp+0x14]. The visuals are shifted +240px by
   our draw hooks; the zone must follow -> subtract g_slide_shift_int
   (=133 design) from the mouse x. Patch replaces:
      50E3CE: fildl [ebp+0x14]   (DB 45 14)
      50E3D1: fsubs [ebp-0x18]   (D8 65 E8)
   with a jump to a stub that emulates both. */
__attribute__((used)) static DWORD g_slide_resume = 0;

__attribute__((naked)) static void slide_click_stub(void) {
    __asm__ volatile (
        "pushal\n"
        "movl 20(%ebp), %eax\n"
        "subl _g_slide_shift_int, %eax\n"
        "pushl %eax\n"
        "fildl (%esp)\n"
        "addl $4, %esp\n"
        "fsubs -24(%ebp)\n"
        "popal\n"
        "jmp *_g_slide_resume\n"
    );
}

static void patch_slide_click(void* exe) {
    BYTE* p = (BYTE*)exe + HGA(0x10e3ce,0x10bbe4,0x10ccce);
    if (p[0] == 0xE9) return;
    if (p[0] != 0xDB || p[1] != 0x45 || p[2] != 0x14 ||
        p[3] != 0xD8 || p[4] != 0x65 || p[5] != 0xE8) {
        return;
    }
    g_slide_resume = (DWORD)(p+6);
    DWORD rel = (DWORD)((BYTE*)&slide_click_stub - (p + 5));
    DWORD oldp;
    VirtualProtect(p, 6, PAGE_EXECUTE_READWRITE, &oldp);
    p[0] = 0xE9;
    *(DWORD*)(p + 1) = rel;
    p[5] = 0x90;
    VirtualProtect(p, 6, oldp, &oldp);
    log_line("== slider click-zone patch installed ==\n");
}



__attribute__((used)) static void* g_orig_pick = (void*)0x00551ca5;
__attribute__((used)) static void* g_orig_box = (void*)0x006cc5d5;

/* Match the message strip, not a widget AREA. OK and Accept/Decline use
   different span counts but the same right anchor. Leave the protected
   action handlers alone; patching their entries crashed at 0x722DE3. */
__attribute__((used, noinline)) static DWORD msg_strip_get(void) {
    if (!g_exe) return 0;
    DWORD msg = *(DWORD*)(g_exe + MSG_RVA);
    if (!msg || msg < 0x10000 || IsBadReadPtr((void*)(msg + 0x10), 4)) return 0;
    DWORD cfg = *(DWORD*)(msg + 8);
    if (!cfg || cfg < 0x10000 || IsBadReadPtr((void*)(cfg + 0x3c), 4)) return 0;
    DWORD s = *(DWORD*)(cfg + 0x38);
    if (!s || s < 0x10000 || IsBadReadPtr((void*)(s + 0x3c), 4)) return 0;
    return s;
}

/* Classify a Prism strip row for both calls to 0x551CA5. Centered menus,
   full-width world rows and right-anchored controls need different inverse
   transforms. The widget-specific exceptions are in pick_expand_a. */
__attribute__((used, noinline)) static int pick_span_kind(DWORD this_, float y) {
    if (!this_ || !g_exe || IsBadReadPtr((void*)this_, 0x40)) return 0;
    float div = *(float*)(g_exe + HGA(0x72e418,0x7193f8,0x7283f8));
    if (div < 0.01f || div > 100000.0f) return 0;
    int count = *(int*)(this_ + 0x34);
    int row = (int)(y / div);
    if (row < 1 || row >= count) return 0;
    DWORD rowBase = *(DWORD*)(this_ + 0x30);
    if (!rowBase || IsBadReadPtr((void*)(rowBase + (DWORD)row * 0x18), 0x18)) return 0;
    DWORD rowptr = rowBase + (DWORD)row * 0x18;
    DWORD listBase = *(DWORD*)(rowptr + 8);
    unsigned short idx = *(unsigned short*)(rowptr + 0);
    DWORD mid = *(DWORD*)(this_ + 0x38);
    DWORD spanT = 0;
    if (mid && !IsBadReadPtr((void*)(mid + 4), 4)) spanT = *(DWORD*)(mid + 4);
    int steps = 0;
    int nspan = 0;
    int fmin = -1, fmax = -1;
    while (idx != 0xffff && steps < 64) {
        if (!listBase || IsBadReadPtr((void*)(listBase + (DWORD)idx * 4), 4)) return 0;
        unsigned int entry = *(unsigned int*)(listBase + (DWORD)idx * 4);
        unsigned short spanIdx = (unsigned short)(entry & 0xffff);
        unsigned short next = (unsigned short)(entry >> 16);
        if (spanIdx == 0xffff || !spanT || IsBadReadPtr((void*)(spanT + (DWORD)spanIdx * 8), 8)) return 0;
        if (fmin < 0) fmin = *(unsigned short*)(spanT + (DWORD)spanIdx * 8);
        fmax = *(unsigned short*)(spanT + (DWORD)spanIdx * 8 + 2);
        nspan++;
        idx = next;
        steps++;
    }
    if (nspan >= 3 && fmax >= 790) return 2;   /* BR row */
    if (nspan >= 1 && fmin == 0 && fmax >= 790) return 1;  /* full-width row (TL/BL) */
    if (nspan == 1 && fmin >= 500 && fmax >= 780) return 3;  /* message-window row (right-authored) */
    return 0;
}

/* v87: is this row's span table the TR top bar's? The TR rows =
   0..5 / 5..80 / 80..523 / 523..794 / 794..800 - the 523..794 span
   is unique to the TR strip. The TL alap column's TOP rows are ALSO
   kind 2 (multi-span) but must stay on the world-scale mapping -
   v84's purely geometric y<92.3 dead-zone killed them. */
static int row_has_span(DWORD this_, float y, unsigned left, unsigned right) {
    if (!this_ || !g_exe || IsBadReadPtr((void*)this_, 0x40)) return 0;
    float div = *(float*)(g_exe + HGA(0x72e418,0x7193f8,0x7283f8));
    if (div < 0.01f || div > 100000.0f) return 0;
    int count = *(int*)(this_ + 0x34);
    int row = (int)(y / div);
    if (row < 1 || row >= count) return 0;
    DWORD rowBase = *(DWORD*)(this_ + 0x30);
    if (!rowBase || IsBadReadPtr((void*)(rowBase + (DWORD)row * 0x18), 0x18)) return 0;
    DWORD rowptr = rowBase + (DWORD)row * 0x18;
    DWORD listBase = *(DWORD*)(rowptr + 8);
    unsigned short idx = *(unsigned short*)(rowptr + 0);
    DWORD mid = *(DWORD*)(this_ + 0x38);
    DWORD spanT = 0;
    if (mid && !IsBadReadPtr((void*)(mid + 4), 4)) spanT = *(DWORD*)(mid + 4);
    int steps = 0;
    while (idx != 0xffff && steps < 64) {
        if (!listBase || IsBadReadPtr((void*)(listBase + (DWORD)idx * 4), 4)) return 0;
        unsigned int entry = *(unsigned int*)(listBase + (DWORD)idx * 4);
        unsigned short spanIdx = (unsigned short)(entry & 0xffff);
        unsigned short next = (unsigned short)(entry >> 16);
        if (spanIdx == 0xffff || !spanT || IsBadReadPtr((void*)(spanT + (DWORD)spanIdx * 8), 8)) return 0;
        unsigned short smin = *(unsigned short*)(spanT + (DWORD)spanIdx * 8);
        unsigned short smax = *(unsigned short*)(spanT + (DWORD)spanIdx * 8 + 2);
        if (smin==left && smax==right) return 1;
        idx = next;
        steps++;
    }
    return 0;
}

/* Starmap.inf: Info owns [523,794) x [5,94). Undo the draw offset only
   inside that widget. Left-column and map clicks keep their original Y. */
static float pick_top_x(float rawx,float *y) {
    float right = rawx - 2.f*g_pick_shift + INFO_LEFT_SHIFT;
    if (right>=523.f && right<794.f && *y>=5.f+HUD_MARGIN) {
        *y-=HUD_MARGIN;
        return right;
    }
    /* Keep the newly exposed margins on Background. */
    float x = rawx * g_world_scale;
    return x >= 523.0f ? 522.0f : x;
}

/* Track planet drags for moon-slot marking, including the 10s grace. */
__attribute__((used, noinline)) static void band_hold_update(float rawx) {
    int btn = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
    if (!btn) {
        if (g_band_hold) {
            g_band_hold = 0;
            g_row_ticks = GetTickCount() + 10000;
        }
    } else if (rawx * g_world_scale <= 80.0f) {
        if (!g_band_hold) {
            g_band_hold = 1;
            g_row_ticks = GetTickCount() + 10000;
        }
    }
}

/* Starmap.inf: Screens and its expanded buttons occupy y=477..600.
   Only adjust the HUD's own strip and only the local picker arguments.
   The member buttons end at x=795. Their new left edge is 116 units
   from the right (x=684 in 800-space); keep the old area on Background. */
static int screen_select_pick(DWORD strip,float rawx,float *y,float *x) {
    if (!strip || !g_exe || *y<477.f || *y>=600.f || rawx*g_world_scale<678.f) return 0;
    DWORD hud=*(DWORD*)(g_exe+HUD_RVA);
    if (hud<0x10000 || IsBadReadPtr((void*)hud,12)) return 0;
    DWORD cfg=*(DWORD*)(hud+8);
    if (cfg<0x10000 || IsBadReadPtr((void*)cfg,0x3c) || *(DWORD*)(cfg+0x38)!=strip) return 0;
    float right=rawx-2.f*g_pick_shift;
    const float left=684.f;
    if (right<left) {
        *x=677.f;
    } else {
        *x=fminf(678.f+right-left,794.5f);
        *y-=BR_DY/1.8f;
    }
    return 1;
}

__attribute__((used)) static float pick_expand_a(DWORD this_, float *pick_y, float y, float rawx) {
    float x;
    band_hold_update(rawx);
    if (screen_select_pick(this_,rawx,pick_y,&x)) return x;
    int kind = pick_span_kind(this_, y);
    /* v67: the message screen's strip ([[msg+8]+0x38]) is right-anchored
       as a whole - its Accept/Decline row is multi-span (kind 0 would
       map it centered) while its Ok row is the kind-3 single span.
       The strip identity wins for every row. */
    float right=rawx-2.f*g_pick_shift;
    if (g_pick_shift && this_ && this_ == msg_strip_get()) {
        return right>=550.f ? right : 2000.f;
    }
    /* BackButton is [678,795) x [569,591). Identify it on its middle
       row even when the pointer is below the former bottom edge. */
    if (y>=569.f && y<595.f && rawx*g_world_scale>=678.f &&
        row_has_span(this_,580.f,678,795)) {
        /* Bottom at 595; the fitted 31 px button spans ~17.4 design units. */
        if (right<682.f || right>=795.f || y<(back_fitted ? 577.f : 572.f)) return 2000.f;
        *pick_y=fmaxf(569.f,y-4.f);
        return right;
    }
    /* The last five visible rows can be Background-only in the original
       strip. Test the source row there, even when kind is not multi-span. */
    if (y>=5.f && y<94.f+HUD_MARGIN &&
        row_has_span(this_,y<94.f ? y : y-HUD_MARGIN,523,794))
        return pick_top_x(rawx,pick_y);
    if (!g_pick_shift) return rawx;
    /* Back also has a single right-hand span. Prefer its exact match. */
    if (kind==3) return right>=550.f ? right : 2000.f;
    if (kind == 2) {
        if (y >= 563.33f && right >= 688.89f) { /* Last 111 design units. */
            x = right + 48.62f;
            if (x > 799.5f) x = 799.5f;
            if (x < 678.5f) x = 678.5f;
        } else {
            x = rawx * g_world_scale;  /* world objects + TL top rows: full 16:9 scale */
        }
    } else if (kind == 1) {
        x = rawx * g_world_scale;
    } else {
        x = rawx - g_pick_shift;
    }
    return x;
}

__attribute__((naked)) static void wrap_pick_a(void) {
    __asm__ volatile (
        "pushl %ecx\n"                 /* [S-4]=this */
        "pushl %ebp\n"                 /* [S-8]=caller ebp (owner = [ebp+4]) */
        "flds 12(%esp)\n"              /* st0 = x = [S+4] */
        "subl $8, %esp\n"              /* esp=S-16 */
        "fstps 0(%esp)\n"              /* [S-16] = rawx */
        "flds 24(%esp)\n"              /* st0 = y = [S+8] */
        "fstps 4(%esp)\n"              /* [S-12] = y */
        "pushl 0(%esp)\n"              /* push rawx ; S-20 */
        "pushl 8(%esp)\n"              /* push y ; S-24 */
        "leal 32(%esp), %eax\n"       /* address of original y at S+8 */
        "pushl %eax\n"                /* S-28 */
        "pushl 24(%esp)\n"             /* push this ; S-32 */
        "call _pick_expand_a\n"        /* (this, &y, y, rawx) -> st0 */
        "addl $16, %esp\n"             /* esp=S-16 */
        "fstps 20(%esp)\n"             /* [S+4] (orig x slot) = x' */
        "movl 12(%esp), %ecx\n"        /* ecx = this = [S-4] */
        "pushl 12(%esp)\n"             /* push this ; S-20 */
        "pushl 28(%esp)\n"             /* push y = [S+8] ; S-24 */
        "pushl 28(%esp)\n"             /* push x' = [S+4] ; S-28 */
        "call *_g_orig_pick\n"         /* FUN_00551ca5(ecx, x', y), ret 8 -> esp=S-20 */
        "addl $12, %esp\n"             /* esp=S-8 */
        "popl %ebp\n"                  /* esp=S-4 */
        "popl %ecx\n"                  /* esp=S */
        "ret $8\n"
    );
}

__attribute__((naked)) static void wrap_box(void) {
    __asm__ volatile (
        "pushl %ecx\n"
        "call *_g_orig_box\n"
        "addl $4, %esp\n"
        "ret\n"
    );
}

/* ============ v65: crisp 3D-world mouse rotation ============
   The in-game mouse-camera handler FUN_0078fb7e accumulates the drag
   distance into the camera pitch/rotate TARGETS every frame and the
   camera animator FUN_0065b0e2 eases the current angles toward the
   targets - the easing is the vanilla "too smooth" (floaty/gliding)
   feel. We wrap ONLY the handler's two setter call sites (other setter
   callers = cutscenes/UI, untouched) and multiply the setter's SPEED
   argument by RotationBoost (the animator approaches RotationBoost times faster).
   Target accumulation, clamping and flags stay vanilla.
   Sensitivity (RotationSens) is applied separately at the handler entry -
   see patch_rotation_sens_entry below. */
__attribute__((used)) static void* g_rotation_pitch_real = (void*)0x0065e00c;
__attribute__((used)) static void* g_rotation_rotate_real = (void*)0x0065de73;

/* Entered via E8 (ret pushed): [esp]=ret, [esp+4]=target, [esp+8]=speed,
   ECX = camera object. Multiply the speed in place, then run the real
   setter so its `ret 8` returns straight to the original caller. */
__attribute__((naked)) static void wrap_rotation_pitch(void) {
    __asm__ volatile (
        "pushl %ecx\n"                 /* [S-4]=cam */
        "flds 12(%esp)\n"              /* st0 = speed [S+8] */
        "fmuls _g_rotation_boost\n"          /* st0 = speed * boost */
        "fstps 12(%esp)\n"             /* [S+8] = boosted speed */
        "popl %ecx\n"                  /* esp=S, ecx=cam */
        "jmp *_g_rotation_pitch_real\n"     /* real setter, ret 8 -> caller */
    );
}

__attribute__((naked)) static void wrap_rotation_rotate(void) {
    __asm__ volatile (
        "pushl %ecx\n"                 /* [S-4]=cam */
        "flds 12(%esp)\n"              /* st0 = speed [S+8] */
        "fmuls _g_rotation_boost\n"          /* st0 = speed * boost */
        "fstps 12(%esp)\n"             /* [S+8] = boosted speed */
        "popl %ecx\n"                  /* esp=S, ecx=cam */
        "jmp *_g_rotation_rotate_real\n"    /* real setter, ret 8 -> caller */
    );
}

/* ---- sensitivity: scale the driver reads at the handler ENTRY ----
   The entry (0x78FB7E, prologue 55 8B EC 81 EC 8C 00 00 00) is
   runtime-verified clean (the handler's interior is NOT safe to patch).
   At entry ECX = the battle object: scale the mouse driver's position
   toward the battle's stored anchor (+0x90/+0x94) with rounding, so
   the handler's own dx/dy computation (driver - anchor) sees
   RotationSens-scaled deltas without a directional bias. Zoom mode
   (battle+0x7647c != 0) and pre-first-drag states are skipped (the
   rotation setters zero the pitch target speed +0xdc at camera init -
   until one has run, the game is not in mouse-rotation mode). */
__attribute__((used)) static void* g_rotation_entry_res = (void*)0x0078fb87;
__attribute__((used)) static DWORD g_rotation_frame=0x8c;

__attribute__((naked)) static void stub_rotation_entry(void) {
    __asm__ volatile (
        "pushal\n"
        "pushl %ecx\n"
        "call _rotation_sens_entry\n"
        "addl $4, %esp\n"
        "popal\n"
        "pushl %ebp\n"                 /* recreate the replaced prologue */
        "movl %esp, %ebp\n"
        "subl _g_rotation_frame, %esp\n"
        "jmp *_g_rotation_entry_res\n"
    );
}

static __attribute__((used, noinline)) void rotation_sens_entry(DWORD battle) {
    if (g_rotation_sens > 0.999f && g_rotation_sens < 1.001f) return;
    if (IsBadReadPtr((void*)(battle + 0x7647c), 1)) return;
    if (*(BYTE*)(battle + 0x7647c) != 0) return;   /* zoom mode: vanilla deltas */
    if (IsBadReadPtr((void*)(battle + 0x54), 4)) return;
    DWORD cam = *(DWORD*)(battle + 0x54);
    if (!cam || IsBadReadPtr((void*)(cam + 0xdc), 4)) return;
    float ts = *(float*)(cam + 0xdc);              /* pitch target speed */
    if (ts < 10.0f || ts > 10000.0f) return;       /* the rotation setters have
                                                      not run yet (menu/startup/
                                                      camera init zeroes it) */
    if (IsBadReadPtr((void*)(battle + 0x90), 8)) return;
    float sx = *(float*)(battle + 0x90);
    float sy = *(float*)(battle + 0x94);
    if (sx < 0.0f || sx > 4000.0f || sy < 0.0f || sy > 4000.0f) return;
    DWORD drv = (DWORD)(*(int(*)())HGA(0x4f42fb,0x4f2da9,0x4f3f1b))();
    if (!drv || IsBadReadPtr((void*)(drv + 0x2c), 8)) return;
    int ix = *(int*)(drv + 0x2c);
    int iy = *(int*)(drv + 0x30);
    if (ix < -100 || ix > 5000 || iy < -100 || iy > 5000) return;
    float dx = (float)ix - sx;
    float dy = (float)iy - sy;
    /* round (not truncate): the anchor is int-valued in-game (the game's
       own settle syncs it from int driver reads), so this yields exactly
       round(s*delta) with no constant directional bias */
    *(int*)(drv + 0x2c) = (int)(sx + dx * g_rotation_sens + 0.5f);
    *(int*)(drv + 0x30) = (int)(sy + dy * g_rotation_sens + 0.5f);
}

static void patch_rotation_sens_entry(void* exe) {
    static int done = 0;
    if (done) return;
    if (g_rotation_sens > 0.999f && g_rotation_sens < 1.001f) { done = 1; return; } /* no-op */
    const BYTE want[]={0x55,0x8b,0xec,0x81,0xec,g_rotation_frame,0,0,0};
    patch_mid(exe,HGA(0x78fb7e,0x783c41,0x78bd69),stub_rotation_entry,want,sizeof(want),"rotation-sens");
    done = 1;
}

static void patch_rotation_smooth(void* exe) {
    static int done = 0;
    if (done) return;
    BYTE *pitch=(BYTE*)exe+HGA(0x390052,0x3840ec,0x38c23d), *rotate=(BYTE*)exe+HGA(0x3900ba,0x38414f,0x38c2a5);
    if (!calls_target(pitch,(DWORD)g_rotation_pitch_real) || !calls_target(rotate,(DWORD)g_rotation_rotate_real)) return;
    done=write_call(pitch,wrap_rotation_pitch) && write_call(rotate,wrap_rotation_rotate);
    if (done) log_line("== rotation-boost: pitch and rotate wrapped ==\n");
}
static void patch_call_site(void* exe, DWORD rva, void* wrapper, const char* name) {
    BYTE* p = (BYTE*)exe + rva;
    if (!calls_target(p,(DWORD)(wrapper==wrap_box ? g_orig_box : g_orig_pick))) {
        char buf[128];
        _snprintf(buf, sizeof(buf), "== %s site mismatch (byte 0x%02X) ==\n", name, p[0]);
        log_line(buf);
        return;
    }
    if (!write_call(p,wrapper)) return;
    {
        char buf[128];
        _snprintf(buf, sizeof(buf), "== call site %s patched ==\n", name);
        log_line(buf);
    }
}

static void patch_pick_sites(void* exe) {
    static int done = 0;
    if (done) return;
    done = 1;
    patch_call_site(exe,HGA(0x14f035,0x14b8ed,0x14d3c5),wrap_pick_a,"pickA");
    patch_call_site(exe,HGA(0x13572b,0x132d22,0x13446b),wrap_pick_a,"pickB");
    patch_call_site(exe,HGA(0x2cda1f,0x2c2add,0x2c9b2f),wrap_box,"boxhit");
}

/* 714A4C has already integrated 15 * elapsed seconds into HUD+1E4h.
   EAX and ECX both hold the HUD. Carry the sub-row remainder through the
   stock queue shift instead of snapping every visible line back to zero. */
static DWORD fly_shift __attribute__((used))=0x714a81;
static DWORD fly_wait __attribute__((used))=0x714b28;
__attribute__((naked,noinline)) static void fly_roll(void) {
    __asm__ volatile(
        "flds 0x1e4(%eax)\n"
        "fcoms _fly_pitch\n"
        "fnstsw %ax\n"
        "andl $0x4100,%eax\n"
        "jnz 1f\n"
        "fsubs _fly_pitch\n"
        "fstps 0x1e4(%ecx)\n"
        "jmp *_fly_shift\n"
        "1: fstp %st(0)\n"
        "jmp *_fly_wait\n");
}

static int fly_site_ok(const BYTE *exe) {
    if (g_ru107) {
        static const BYTE update107[]={
            0xd9,5,0x9c,0x17,0xb2,0,0xd8,0x4d,0xe8,0x8b,0x8d,0x18,0xff,0xff,0xff,
            0xd8,0x81,0xe4,1,0,0,0x8b,0x95,0x18,0xff,0xff,0xff,0xd9,0x9a,0xe4,1,0,0,
            0x8b,0x85,0x18,0xff,0xff,0xff,0xd9,0x80,0xe4,1,0,0,0xd8,0x1d,0x58,0x5b,0xb2,0,
            0xdf,0xe0,0xf6,0xc4,0x41,0x0f,0x85,0xb7,0,0,0,0x8b,0x8d,0x18,0xff,0xff,0xff,
            0xc7,0x81,0xe4,1,0,0,0,0,0,0,0x33,0xd2,0x85,0xd2};
        return !memcmp(exe+0x309c17,update107,sizeof(update107)) && !memcmp(exe+0x309d0c,"\xeb\x11",2) &&
               !memcmp(exe+0xeea60,"\xe8\xfb\x0e\0\0",5);
    }
    static const BYTE update[]={
        0xd9,0x05,0xbc,0x67,0xb3,0,0xd8,0x4d,0xe8,0x8b,0x8d,0x18,0xff,0xff,0xff,
        0xd8,0x81,0xe4,1,0,0,0x8b,0x95,0x18,0xff,0xff,0xff,0xd9,0x9a,0xe4,1,0,0,
        0x8b,0x85,0x18,0xff,0xff,0xff,0xd9,0x80,0xe4,1,0,0,0xd8,0x1d,0x78,0xab,0xb3,0,
        0xdf,0xe0,0x25,0,0x41,0,0,0x0f,0x85,0xb7,0,0,0,0x8b,0x8d,0x18,0xff,0xff,0xff,
        0xc7,0x81,0xe4,1,0,0,0,0,0,0,0x33,0xd2,0x85,0xd2};
    if (g_disc) {
        BYTE check[sizeof(update)];
        memcpy(check,update,sizeof(check));
        memcpy(check+2,"\x9c\x07\xb3\0",4);
        memcpy(check+0x2f,"\x58\x4b\xb3\0",4);
        return !memcmp(exe+0x310c41,check,sizeof(check)) && !memcmp(exe+0x310d38,"\xeb\x11",2) &&
               !memcmp(exe+0xef828,"\xe8\x6e\x0f\x00\x00",5);
    }
    return !memcmp(exe+0x314a31,update,sizeof(update)) && !memcmp(exe+0x314b28,"\xeb\x11",2) &&
           !memcmp(exe+0xefae4,"\xe8\x6e\x0f\x00\x00",5);
}

#include "graphics_quality.inc"
#include "lobby_transfer.inc"
#include "cinematic.inc"

/* Both the Screenshot shortcut and the extra Print Screen poll call this
   no-argument HUD method. Return before the TGA filename scan and readback. */
static void disable_native_screenshot(BYTE *exe) {
    if (!hg_loi(exe)) return;
    BYTE *entry=exe+HGA(0x3a2c59,0x396a44,0x39ee44);
    DWORD old,unused;
    if (memcmp(entry,"\x55\x8b\xec\x6a\xff\x68",6) ||
        memcmp(entry+6,HGA("\x85\xf9\xaf\x00","\x10\xb0\xae\x00","\x50\xa1\xaf\x00"),4) ||
        memcmp(entry+0x3b,HGA("\x68\xa4\xe4\xc2\x00","\x68\xa4\x7a\xc1\x00","\x68\x8c\x6f\xc2\x00"),5) ||
        memcmp(exe+HGA(0x82e4a4,0x817aa4,0x826f8c),"screenshots/Haegemonia_%03d.tga",32) ||
        memcmp(exe+HGA(0x3a2d30,0x396b09,0x39ef1b),"\x8b\xe5\x5d\xc3",4) ||
        !VirtualProtect(entry,1,PAGE_EXECUTE_READWRITE,&old)) {
        log_line("Native screenshot: could not disable TGA capture\n");
        return;
    }
    *entry=0xc3;
    FlushInstructionCache(GetCurrentProcess(),entry,1);
    VirtualProtect(entry,1,old,&unused);
    log_line("Native screenshot: TGA capture disabled\n");
}

/* The session log is reset at launch. Keep unhandled exceptions in a
   separate append-only file beside the game. Don't take the normal logger
   lock in the filter: a faulting thread may already own it. */
static HANDLE crash_log=INVALID_HANDLE_VALUE;
static DWORD crash_core,crash_module,crash_revision;
static volatile LONG crash_active;

static void open_crash_log(void) {
    char path[MAX_PATH];
    if (game_file(path,"hghook-crash.log"))
        crash_log=CreateFileA(path,FILE_APPEND_DATA,FILE_SHARE_READ|FILE_SHARE_WRITE,NULL,
                              OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,NULL);
    log_line(crash_log==INVALID_HANDLE_VALUE ? "Crash log unavailable\n" : "Crash log: hghook-crash.log (append)\n");
}

static void crash_write(const char *text) {
    DWORD written;
    if (crash_log!=INVALID_HANDLE_VALUE)
        WriteFile(crash_log,text,(DWORD)strlen(text),&written,NULL);
}

/* Worker only, after early startup. Never unload a
   successful module: installed game callbacks point into it until exit. */
static const NxRemaster *load_remaster(int new_ini) {
    if (!nx_edition(hg_loi(g_exe))) {
        log_line("== Base only: skipping Remaster; requires LOI 1.09 ==\n");
        return NULL;
    }
    char path[MAX_PATH];
    if (!g_cfg_path[0] || !game_file(path,NX_REMASTER_DLL)) return NULL;
    if (GetFileAttributesA(path)==INVALID_FILE_ATTRIBUTES && GetLastError()==ERROR_FILE_NOT_FOUND) {
        log_line("== Base only: " NX_REMASTER_DLL " absent ==\n");
        return NULL;
    }
    HMODULE module=LoadLibraryExA(path,NULL,LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!module) {
        DWORD error=GetLastError();
        char msg[128];
        snprintf(msg,sizeof(msg),"== Base only: cannot load " NX_REMASTER_DLL " (error %lu) ==\n",error);
        log_line(msg);
        return NULL;
    }
    crash_module=(DWORD)module;
    NxRemasterInit init=(NxRemasterInit)GetProcAddress(module,"NxRemasterV1");
    const NxRemaster *api=init ? init(NX_FIX_VERSION,g_cfg_path,new_ini,log_line) : NULL;
    if (!api) {
        log_line("== Base only: incompatible " NX_REMASTER_DLL "; expected Fix " NX_FIX_VERSION " ABI 1 ==\n");
        crash_module=0;
        FreeLibrary(module);
    } else crash_revision=api->revision;
    return api;
}

static LONG WINAPI g_crash_filter(PEXCEPTION_POINTERS ep) {
    if (ep && ep->ContextRecord && ep->ExceptionRecord && !InterlockedExchange(&crash_active,1)) {
        DWORD code = ep->ExceptionRecord->ExceptionCode;
        DWORD addr = (DWORD)ep->ExceptionRecord->ExceptionAddress;
        DWORD eip = ep->ContextRecord->Eip;
        DWORD esp = ep->ContextRecord->Esp;
        char buf[1280];
        SYSTEMTIME t; GetLocalTime(&t);
        MEMORY_BASIC_INFORMATION fault={0};
        VirtualQuery((void*)addr,&fault,sizeof(fault));
        DWORD base=(DWORD)fault.AllocationBase;
        int off = snprintf(buf,sizeof(buf),
            "\r\n== CRASH %04u-%02u-%02u %02u:%02u:%02u pid=%lu tid=%lu %s %s +R=%lu ==\r\n"
            "code=0x%08lX addr=0x%08lX module=%s base=%08lX RVA=%08lX eip=%08lX esp=%08lX\r\n"
            "game=%08lX d3d8=%08lX nxremaster=%08lX\r\n",
            t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute,t.wSecond,GetCurrentProcessId(),GetCurrentThreadId(),
            HG_BUILD_ID,g_disc?"RU1C":g_ru107?"RU107":hg_loi(g_exe)==HG_GOG?"GOG":"Steam",crash_revision,
            code,addr,base==(DWORD)g_exe?"game":base==crash_core?"d3d8":base && base==crash_module?"nxremaster":"other",
            base,addr-base,eip,esp,(DWORD)g_exe,crash_core,crash_module);
        if ((code==EXCEPTION_ACCESS_VIOLATION || code==EXCEPTION_IN_PAGE_ERROR) && ep->ExceptionRecord->NumberParameters>=2)
            off+=snprintf(buf+off,sizeof(buf)-off,"access=%lu target=%08lX\r\n",
                (DWORD)ep->ExceptionRecord->ExceptionInformation[0],(DWORD)ep->ExceptionRecord->ExceptionInformation[1]);
        crash_write(buf);
        off=0;
        {
            MEMORY_BASIC_INFORMATION mbi;
            if (VirtualQuery((void*)addr, &mbi, sizeof(mbi)) == sizeof(mbi)) {
                off += _snprintf(buf + off, sizeof(buf) - off,
                    "   region: base=0x%X alloc=0x%X prot=0x%X\n",
                    (DWORD)mbi.BaseAddress, (DWORD)mbi.AllocationBase, mbi.Protect);
            }
        }
        off += _snprintf(buf + off, sizeof(buf) - off,
            "   eax=0x%08X ecx=0x%08X edx=0x%08X ebx=0x%08X ebp=0x%08X esi=0x%08X edi=0x%08X\n"
            "   stack:",
            ep->ContextRecord->Eax, ep->ContextRecord->Ecx,
            ep->ContextRecord->Edx, ep->ContextRecord->Ebx,
            ep->ContextRecord->Ebp, ep->ContextRecord->Esi,
            ep->ContextRecord->Edi);
        for (int i = 0; i < 48 && off < (int)sizeof(buf) - 16; i++) {
            DWORD v = 0xFFFFFFFF;
            if (!ReadProcessMemory(GetCurrentProcess(),(void*)(esp+i*4),&v,4,NULL)) break;
            off += _snprintf(buf + off, sizeof(buf) - off, " 0x%08X", v);
        }
        off += _snprintf(buf + off, sizeof(buf) - off, "\n");
        crash_write(buf);
        /* walk the ebp chain for the call stack */
        {
            char cb2[512];
            int o2 = _snprintf(cb2, sizeof(cb2), "   chain:");
            DWORD f = ep->ContextRecord->Ebp;
            for (int i = 0; i < 14; i++) {
                if (f < 0x10000 || f > 0x7FFE0000) break;
                DWORD pair[2];
                if (!ReadProcessMemory(GetCurrentProcess(),(void*)f,pair,sizeof(pair),NULL)) break;
                o2 += _snprintf(cb2 + o2, sizeof(cb2) - o2, " 0x%08lX", pair[1]);
                DWORD next=pair[0];
                if (next <= f) break;
                f = next;
            }
            o2 += _snprintf(cb2 + o2, sizeof(cb2) - o2, "\n");
            crash_write(cb2);
        }
        if (crash_log!=INVALID_HANDLE_VALUE) FlushFileBuffers(crash_log);
        /* Best effort after persisting the report. Only share the image's
           basename, never the player's installation path. */
        if (fault.Type==MEM_IMAGE && base && base!=(DWORD)g_exe && base!=crash_core && base!=crash_module) {
            char path[MAX_PATH];
            DWORD n=GetModuleFileNameA((HMODULE)base,path,sizeof(path));
            if (n && n<sizeof(path)) {
                const char *name=strrchr(path,'\\');
                snprintf(buf,sizeof(buf),"   fault_image=%s\r\n",name ? name+1 : path);
                crash_write(buf);
            }
        }
        InterlockedExchange(&crash_active,0);
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

/* The first factory call can beat the worker. Only the short pre-device
   phase is shared: never wait for W/H or the optional DLL on that call. */
static BOOL CALLBACK early_start(PINIT_ONCE once,PVOID param,PVOID *context) {
    (void)once; (void)param; (void)context;
    BYTE *exe=g_exe;
    /* Start a fresh session log beside the executable. Crash records append separately. */
    if (game_file(g_log_path,"proj_log.txt")) {
        FILE *f=fopen(g_log_path,"w");
        if (f) { fclose(f); g_log_ok=1; }
    }
    log_line("== hook DLL loaded (" HG_BUILD_ID ") ==\n");
    open_crash_log();
    log_line(g_disc ? "== LOI: Russian 1C disc Hgm.exe (native flare occlusion) ==\n" :
             g_ru107 ? "== LOI: Russian 1.07 Hgm.exe (native flare occlusion) ==\n" :
             hg_loi(exe)==HG_GOG ? "== LOI: GOG Hgm.exe (native flare occlusion) ==\n" :
                                   "== LOI: Steam Game.exe ==\n");
    log_line(quality_installed ? "Graphics: native quality locked at maximum\n" :
                                "Graphics: unable to lock native quality\n");
    new_ini=load_config();
    /* SoundFix must land before the game's sound-server init (which can
       run before the W/H wait below finishes) - patch immediately. */
    patch_sound_fix(exe);
    patch_effect_guard(exe);
    patch_occ_compute(exe);
    g_pScreenW = (DWORD*)((BYTE*)exe + SCREEN_RVA);
    g_pScreenH = g_pScreenW+1;
    if (borderless_enabled && (!hg_loi(g_exe) || !border_install(g_exe))) {
        borderless_enabled=0;
        log_line("== Borderless: unsupported image or window imports ==\n");
    }
    patch_clipcursor(exe);
    patch_setcursorpos(exe);
    patch_fileio(exe); /* Include the first startup texture opens. */
    patch_mode_caps(exe);
    validate_reg_resolution();
    return TRUE;
}

static DWORD WINAPI worker(LPVOID arg) {
    (void)arg;
    BYTE *exe=g_exe;
    InitOnceExecuteOnce(&early_once,early_start,NULL,NULL);
    const NxRemaster *remaster=load_remaster(new_ini);
    menu_label(remaster);
    char label[80];
    snprintf(label,sizeof(label),"== Menu: %s ==\n",g_menu_suffix + (sizeof(VER_SEPARATOR) - 1));
    log_line(label);
    for (int tries = 0; tries < 600; tries++) {
        if (*g_pScreenW > 0 && *g_pScreenH > 0) {
            /* The factory installs the hook before the game sets W/H. */
            if (!layout_on_device) design_width_override(exe);
            break;
        }
        Sleep(50);
    }
    patch_quad_traces(exe);
    patch_pick_sites(exe);
    patch_rotation_smooth(exe);
    patch_rotation_sens_entry(exe);
    patch_rowh_sites(exe);
    patch_setrect_sites(exe);
    patch_slide_click(exe);
    patch_techhit(exe);
    patch_mode_caps(exe);
    patch_fileio(exe);
    patch_grid_fns(exe);
    if (hg_loi(g_exe))
        log_line(center_system_models(g_exe) ? "TL systems: centered miniature and expanded row\n" :
                                             "TL systems: original positions retained; check placement sites\n");
    patch_popup_clamp(exe);
    if (hg_loi(g_exe)) {
        settings_install(g_exe);
        quality_hide_rows(g_exe);
    }
    patch_lobby_transfer(g_exe);
    disable_native_screenshot(g_exe);
    patch_cinematic(g_exe);
    patch_status_font(g_exe);
    if (hg_loi(g_exe)) {
        if (fly_site_ok(g_exe)) {
            static const BYTE load[]={0xd9,0x80,0xe4,1,0,0};
            patch_mid(g_exe,HGA(0x714a58,0x709c3e,0x710c68),fly_roll,load,sizeof(load),"floating message scroll");
            fly_enabled=1;
        } else log_line("Floating messages: unexpected HUD layout, keeping native scroll\n");
    }
    if (remaster) remaster->install(g_exe);
    patch_scene_hook(exe);
    if (fx_enabled) warm_planet_grids(planet_limit);
    for (int i = 0; i < 40; i++) {
        Sleep(3000);
        if (!layout_on_device) design_width_override(exe);
        patch_quad_traces(exe);
        patch_rowh_sites(exe);
        patch_setrect_sites(exe);
            patch_slide_click(exe);
        patch_techhit(exe);
        patch_mode_caps(exe);
        patch_fileio(exe);
        patch_grid_fns(exe);
        patch_popup_clamp(exe);
        patch_scene_hook(exe);
        patch_rotation_smooth(exe);
        patch_rotation_sens_entry(exe);
        if (remaster) remaster->retry(g_exe);
        patch_sound_fix(exe);
        patch_effect_guard(exe);
        patch_occ_compute(exe);
    }
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE hinst, DWORD reason, LPVOID reserved) {
    (void)hinst; (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        BYTE *exe=(BYTE*)GetModuleHandleA(NULL);
        HgEdition edition=hg_loi(exe);
        if (!edition) return TRUE;
        g_ru107=edition==HG_RU107;
        g_disc=edition==HG_DISC;
        if (g_disc) {
            g_rowh_real=(void*)0x4f1ef2;
            popup_row_ret=0x528579;
            g_setrect_real=(void*)0x4487f3;
            g_orig_pick=(void*)0x550035;
            g_orig_box=(void*)0x6c86e5;
            g_rotation_pitch_real=(void*)0x65d5cc;
            g_rotation_rotate_real=(void*)0x65d433;
            g_rotation_entry_res=(void*)0x78bd72;
            fly_shift=0x710c91;
            fly_wait=0x710d38;
        }
        if (g_ru107) {
            /* Assembly tail calls and continuations must be ready before
               the worker or the first Direct3DCreate8 can install a jump. */
            g_rowh_real=(void*)0x4f10ae;
            popup_row_ret=0x52757c;
            g_setrect_real=(void*)0x448a2b;
            g_orig_pick=(void*)0x54e4d9;
            g_orig_box=(void*)0x6c16c9;
            g_rotation_pitch_real=(void*)0x659851;
            g_rotation_rotate_real=(void*)0x6596bb;
            g_rotation_frame=0x84;
            g_rotation_entry_res=(void*)0x783c4a;
            fly_shift=0x709c65;
            fly_wait=0x709d0c;
        }
        g_exe=exe;
        /* The first settings load can precede worker startup. */
        quality_installed=quality_install(exe);
        InitializeCriticalSection(&g_log_cs);
        crash_core=(DWORD)hinst;
        SetUnhandledExceptionFilter(g_crash_filter);
        HANDLE thread=CreateThread(NULL,0,worker,NULL,0,NULL);
        if (thread) CloseHandle(thread);
    }
    if (reason == DLL_PROCESS_DETACH && g_exe) {
        if (crash_log!=INVALID_HANDLE_VALUE) CloseHandle(crash_log);
        DeleteCriticalSection(&g_log_cs);
    }
    return TRUE;
}















