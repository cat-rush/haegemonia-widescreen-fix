#pragma once

HANDLE ui_png_override(const char *name, void (*log)(const char *));
int ui_panel_match(const BYTE *pixels, UINT pitch, UINT side);

/* No shared D3D declarations: the SDK 8 and 9 headers conflict. */
typedef struct {
    float strength, threshold, knee, spread;
    int sky_brightness, sky_contrast; /* percentages */
    int smooth_background, msaa_samples, sky_premultiply;
} FxSettings;

typedef struct {
    IUnknown *device;
    DWORD mask;
    struct { DWORD min_filter, mag_filter, mip_filter, maximum; } stage[4];
} FilterState;
typedef struct { DWORD flags, maximum; } FilterCaps;
/* MAXANISOTROPY is an integer. LOI initializes it with the bits of 1.0f. */
static inline DWORD filter_maximum(DWORD value,DWORD limit) {
    if (!value || value==0x3f800000 || limit<2) return 1;
    return value>limit ? limit : value;
}
FilterCaps fx9_filter_caps(IUnknown *wrapper);
unsigned fx9_filter_begin(IUnknown *wrapper,unsigned level,FilterState *state,void (*log)(const char *));
int fx9_filter_end(FilterState *state);

void fx9_reset(void);
int fx9_display(IUnknown *wrapper,UINT *refresh,UINT *interval);
int fx9_msaa_begin(IUnknown *wrapper,int samples,void (*log)(const char *));
int fx9_msaa_rings(IUnknown *wrapper,int samples,void (*log)(const char *));
int fx9_msaa_end(void (*log)(const char *));
typedef void (*ScreenshotDone)(HRESULT result,const WCHAR *filename);
HRESULT fx9_screenshot(IUnknown *wrapper,ScreenshotDone done);
HRESULT fx9_fps(IUnknown *wrapper, unsigned value);
HRESULT fx9_draw(IUnknown *wrapper, const FxSettings *settings, void (*log)(const char *));

typedef struct {
    float clip[4][4];
    float camera[4], sun[4], tint[4];
} ShellParams;
struct FxState;
typedef HRESULT (*HullDraw)(void *context);
void fx9_soft_clear(void);
HRESULT fx9_soft_depth(IUnknown *wrapper,HullDraw draw,void *context);
HRESULT fx9_soft_begin(IUnknown *wrapper,float distance,const void *vertices,UINT count,
                       const void **expanded,UINT *stride,struct FxState **state);
HRESULT fx9_soft_end(struct FxState *state);
typedef struct { float center[3],radius; } HullBounds;
typedef struct { float constants[4][4],world_sun[3]; unsigned side; } HullVisibility;
enum { LIGHT_SHADOW=1, LIGHT_AO=2, LIGHT_BOTH=LIGHT_SHADOW|LIGHT_AO };
/* S_FALSE: incompatible material, caller still owns the original draw. */
HRESULT fx9_light_hull(IUnknown *wrapper, unsigned mode, unsigned effects, const HullBounds *bounds, const float sun[3], unsigned slot,
                       unsigned enabled_mask,unsigned *extra_lights, HullVisibility *visibility,
                       HullDraw draw, void *context, int *issued, int *mapped,
                       void (*log)(const char *));
/* A neutral 100/100/100 ceiling needs only a peak limit. */
enum { HULL_AMBIENT_PEAK=100 };
typedef struct {
    float intensity, fresnel, roughness, gloss;
    float specular, environment;
    unsigned paint_af;
} ReflectionSettings;
void fx9_sky_tile(IUnknown *wrapper, unsigned tile);
void fx9_clear_tiles(void);
unsigned fx9_tile_mask(void);
HRESULT fx9_water_begin(IUnknown *wrapper, const float *sun, struct FxState **state);
#ifdef HG_RENDER_TEST
int fx9_hull_sample(IUnknown *wrapper, int after, void (*log)(const char *));
int fx9_hull_report(void (*log)(const char *));
#endif
HRESULT fx9_hull_begin(IUnknown *wrapper, const ReflectionSettings *settings, unsigned stage,
                       const float *sun, const HullVisibility *visibility, struct FxState **state);
HRESULT fx9_shell_begin(IUnknown *wrapper, const ShellParams *p, struct FxState **state);
HRESULT fx9_cloud_begin(IUnknown *wrapper, const float *center, struct FxState **state);
HRESULT fx9_sky_begin(IUnknown *wrapper, const FxSettings *settings, int belt, struct FxState **state);
HRESULT fx9_restore(struct FxState *state);
