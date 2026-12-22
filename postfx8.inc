/* Steam LOI: match a starfield draw between scene entry and the widget's
   return, not the first 3D draw or first glyph in a frame. */
static FxSettings fx;
static int screenshot_key, screenshot_held;
static int fps_enabled, fps_failed;
static struct {
    LONGLONG start, last;
    unsigned frames, value;
} fps;
static LARGE_INTEGER fps_frequency;

/* Count intervals between successful Presents, never EndScene or internal
   replays. Discard gaps from loading, minimizing and device changes. */
static void fps_sample(LONGLONG now,LONGLONG frequency) {
    if (!fps.last || now<fps.last || now-fps.last>frequency) {
        fps.start=now;
        fps.frames=fps.value=0;
    } else {
        LONGLONG elapsed=now-fps.start;
        fps.frames++;
        if (elapsed>=frequency/2) {
            fps.value=(unsigned)min(9999LL,(fps.frames*frequency+elapsed/2)/elapsed);
            fps.frames=0;
            fps.start=now;
        }
    }
    fps.last=now;
}
static ReflectionSettings reflection;
static int reflect_enabled, reflect_failed;
static unsigned lighting_mode;
static unsigned lighting_effects=LIGHT_BOTH;
static int aa_samples;
static unsigned af_requested,af_level;
static FilterCaps filter_caps;
static int lighting_failed;
static int fx_enabled, fx_available, fx_ready, fx_failed, fx_done;
enum { AT_BASE=0, AT_MODERN=1 };
static int sky_disabled;
static unsigned fx_atmo;
static int fx_clouds, shell_disabled, cloud_disabled, water_disabled;
static float shell_strength, shell_thickness, shell_inner;
static unsigned planet_limit, planet_smooth;
static void planet_mesh_reset(void);
static unsigned body_count;
static DWORD fx_scene, fx_star;
static HRESULT (WINAPI *fx_real_present)(IDirect3DDevice8*, const RECT*, const RECT*, HWND, const RGNDATA*);
static HRESULT (WINAPI *fx_real_reset)(IDirect3DDevice8*, D3DPRESENT_PARAMETERS*);
static ULONG (WINAPI *fx_real_release)(IDirect3DDevice8*);

/* Only the standalone wrapper test inspects draw counts. */
#ifdef HG_RENDER_TEST
static struct {
    unsigned blended,forward,mapped,lights,cached,small,medium,large;
} lighting_frame;
static unsigned frame_shells, frame_clouds, frame_glass;
static DWORD sky_draws;
static DWORD fx_masks, fx_glows, fx_modern, fx_cloud_draws, fx_world;
static unsigned planet_draws, planet_peak;
static unsigned water_draws;
static unsigned af_draws,af_stages,ring_draws,ring_batches;
static unsigned panel_seen;
#define FX_RECORD(expr) do { expr; } while (0)
#else
#define FX_RECORD(expr) ((void)0)
#endif
#include "hull_bounds8.inc"
static void fx_finish_rings(IDirect3DDevice8 *dev);
#include "particles8.inc"

static float fx_value(const char *file, const char *section, const char *key,
                      float fallback, float low, float high) {
    char buf[64], *end;
    GetPrivateProfileStringA(section,key,"",buf,sizeof(buf),file);
    float n = strtof(buf, &end);
    return end != buf && !*end && n >= low && n <= high ? n : fallback;
}

static void fx_effects_config(const char *file);
static void fx_config(const char *file) {
    const char *display=cfg_section(file,"Graphics","QoL");
    pace_config(file,display);
    char key[16];
    borderless_enabled=GetPrivateProfileIntA(display,"BorderlessWindow",1,file)==1;
    border_native=GetPrivateProfileIntA(display,"BorderlessNativeSize",0,file)==1;
    fps_enabled=GetPrivateProfileIntA(display,"FPSCounterEnabled",0,file)==1;
    GetPrivateProfileStringA("QoL","ScreenshotKey","F10",key,sizeof(key),file);
    screenshot_key=!strcmp(key,"0") ? 0 : VK_F10;
    for (int i=1;i<=12;i++) {
        char name[8];
        snprintf(name,sizeof(name),"F%d",i);
        if (!_stricmp(key,name)) screenshot_key=VK_F1+i-1;
    }
    fx_effects_config(file);
}

static void fx_effects_config(const char *file) {
    fx.sky_brightness=(int)fx_value(file,"Graphics","SkyBrightness",110,0,200);
    fx.sky_contrast=(int)fx_value(file,"Graphics","SkyContrast",135,0,200);
    fx.smooth_background=GetPrivateProfileIntA("Graphics","SkyPixelationFixEnabled",1,file)==1;
    fx.sky_premultiply=GetPrivateProfileIntA("Graphics","SkyPremultiplyAlphaEnabled",1,file)==1;
    fx.msaa_samples=GetPrivateProfileIntA("Graphics","AntiAliasingQuality",2,file)==1 ? 2 : 4;
    if (GetPrivateProfileIntA("Graphics","AntiAliasingEnabled",1,file)!=1) fx.msaa_samples=0;
    fx_enabled = GetPrivateProfileIntA("Graphics", "GraphicsEnhancementsEnabled", 1, file) == 1;
    af_requested=GetPrivateProfileIntA("Graphics","AnisotropicFiltering",16,file);
    if (af_requested>16) af_requested=16;
    if (!fx_enabled || af_requested<2) af_requested=0;
    fx_atmo = GetPrivateProfileIntA("Graphics","AtmosphereMode",1,file)==1 ? AT_MODERN : AT_BASE;
    fx_clouds = GetPrivateProfileIntA("Graphics", "PlanetClouds", 1, file) != 0;
    shell_strength = fx_value(file,"Graphics","AtmosphereIntensity",.85f,0,2);
    shell_thickness = fx_value(file,"Graphics","AtmosphereThickness",.09f,.01f,.10f);
    shell_inner = fx_value(file,"Graphics","AtmosphereInnerGlow",.55f,0,1.5f);
    planet_limit = GetPrivateProfileIntA("Graphics","PlanetTessellation",3,file);
    if (planet_limit != 0 && planet_limit != 2) planet_limit = 3;
    planet_smooth = planet_limit != 0;
    fx.strength = GetPrivateProfileIntA("Graphics","BloomEnabled",1,file)==1 ?
                  fx_value(file,"Graphics","BloomIntensity",.50f,0,1) : 0;
    fx.spread = fx_value(file,"Graphics","BloomSpread",.65f,.25f,2);
    fx.threshold = fx_value(file,"Graphics","BloomThreshold",.8f,0,1);
    fx.knee = fx_value(file,"Graphics","BloomSoftKnee",.15f,.001f,.5f);
    reflect_enabled=fx_enabled;
    lighting_effects=(GetPrivateProfileIntA("Graphics","SelfShadows",1,file)==1 ? LIGHT_SHADOW : 0) |
                     (GetPrivateProfileIntA("Graphics","AmbientOcclusion",1,file)==1 ? LIGHT_AO : 0);
    lighting_mode=!fx_enabled ? 0 : lighting_effects ? 2 : 1;
    soft_distance=fx_value(file,"Graphics","SoftParticleDistance",5.f,0,20);
    reflection=(ReflectionSettings){fx_value(file,"Graphics","ReflectionIntensity",.75f,0,1),
                                    .60f,.45f,1.f,.75f,1.f};
    if (GetPrivateProfileIntA("Graphics","ReflectionsEnabled",1,file)!=1) reflection.intensity=0;
    char line[256];
    snprintf(line,sizeof(line),"FX enabled=%d AA=%d sky=%d/%d SkyPixelationFixEnabled=%d SkyPremultiplyAlphaEnabled=%d bloom=%.2f spread=%.2f threshold=%.2f knee=%.3f tessellation=%u atmosphere=%u clouds=%d strength=%.2f thickness=%.3f inner=%.2f\n",
             fx_enabled,fx.msaa_samples!=0,fx.sky_brightness,fx.sky_contrast,fx.smooth_background,fx.sky_premultiply,fx.strength,fx.spread,fx.threshold,fx.knee,
             planet_limit,fx_atmo,fx_clouds,shell_strength,shell_thickness,shell_inner);
    log_line(line);
    snprintf(line,sizeof(line),"FX requested MSAA=%dx\n",fx_enabled ? fx.msaa_samples : 0);
    log_line(line);
    snprintf(line,sizeof(line),"Lighting SelfShadows=%d AmbientOcclusion=%d FPSCounterEnabled=%d SoftParticleDistance=%.3f\n",
             !!(lighting_effects&LIGHT_SHADOW),!!(lighting_effects&LIGHT_AO),fps_enabled,soft_distance);
    log_line(line);
    snprintf(line,sizeof(line),"FX reflections intensity=%.2f ambientPeak=%d\n",reflection.intensity,HULL_AMBIENT_PEAK);
    log_line(line);
}

static int sky_correction_requested(void) {
    return fx.sky_premultiply || fx.smooth_background || fx.sky_brightness!=100 || fx.sky_contrast!=100;
}

static HRESULT (WINAPI *fx_real_back)(IDirect3DDevice8*,UINT,D3DBACKBUFFER_TYPE,IDirect3DSurface8**);
static HRESULT (WINAPI *fx_real_target)(IDirect3DDevice8*,IDirect3DSurface8*,IDirect3DSurface8*);
static HRESULT (WINAPI *fx_real_end)(IDirect3DDevice8*);

static void fx_begin_world(IDirect3DDevice8 *dev) {
    if (fx_ready && fx.msaa_samples && !fx_done && !aa_samples && fx_scene && fx_scene!=g_ship_scene)
        fx9_msaa_begin((IUnknown*)dev,fx.msaa_samples,log_line);
}

static DWORD ring_vertices;
static int ring_active;

static void fx_end_world(void) {
    int samples=fx9_msaa_end(log_line);
    ring_active=0;
    if (samples) aa_samples=samples;
}

static void fx_finish_rings(IDirect3DDevice8 *dev) {
    if (ring_active && dev==g_d3d8dev) fx_end_world();
}

/* 0x77D5A3 submits a 40-line segmented selection circle through the HUD
   after world rendering. Only this native batch may use the retained Z.
   Consecutive selections share one seed/resolve, never a later HUD draw. */
static HRESULT WINAPI fx_plain(IDirect3DDevice8 *dev,D3DPRIMITIVETYPE type,UINT n,const void *data,UINT stride) {
    DWORD tag=ring_vertices,fvf,z,func,write;
    ring_vertices=0;
    if (!tag || tag!=(DWORD)data || dev!=g_d3d8dev || type!=D3DPT_LINELIST || n!=40 || stride!=16 ||
        FAILED(IDirect3DDevice8_GetVertexShader(dev,&fvf)) || fvf!=(D3DFVF_XYZ|D3DFVF_DIFFUSE)) {
        fx_finish_rings(dev);
        return soft_plain(dev,type,n,data,stride);
    }
    FX_RECORD(++ring_draws);
    if (!aa_samples || !fx_ready || FAILED(IDirect3DDevice8_GetRenderState(dev,D3DRS_ZENABLE,&z)) ||
        FAILED(IDirect3DDevice8_GetRenderState(dev,D3DRS_ZFUNC,&func)) ||
        FAILED(IDirect3DDevice8_GetRenderState(dev,D3DRS_ZWRITEENABLE,&write)))
        return soft_real_plain(dev,type,n,data,stride);
    if (!ring_active) {
        if (!fx9_msaa_rings((IUnknown*)dev,aa_samples,log_line)) return soft_real_plain(dev,type,n,data,stride);
        ring_active=1;
        FX_RECORD(++ring_batches);
    }
    if (!z) IDirect3DDevice8_SetRenderState(dev,D3DRS_ZENABLE,D3DZB_TRUE);
    if (func!=D3DCMP_LESSEQUAL) IDirect3DDevice8_SetRenderState(dev,D3DRS_ZFUNC,D3DCMP_LESSEQUAL);
    if (write) IDirect3DDevice8_SetRenderState(dev,D3DRS_ZWRITEENABLE,FALSE);
    HRESULT hr=soft_real_plain(dev,type,n,data,stride);
    if (write) IDirect3DDevice8_SetRenderState(dev,D3DRS_ZWRITEENABLE,write);
    if (func!=D3DCMP_LESSEQUAL) IDirect3DDevice8_SetRenderState(dev,D3DRS_ZFUNC,func);
    if (!z) IDirect3DDevice8_SetRenderState(dev,D3DRS_ZENABLE,z);
    return hr;
}

/* Steam 0x440157 locks the actual backbuffer to test and erase flare
   markers. Resolve once before that read, retaining its edits afterwards. */
static HRESULT WINAPI fx_back(IDirect3DDevice8 *dev,UINT i,D3DBACKBUFFER_TYPE type,IDirect3DSurface8 **out) {
    if (dev==g_d3d8dev && !i) fx_end_world();
    return fx_real_back(dev,i,type,out);
}
static HRESULT WINAPI fx_target(IDirect3DDevice8 *dev,IDirect3DSurface8 *rt,IDirect3DSurface8 *ds) {
    if (dev==g_d3d8dev) { fx_end_world(); soft_invalidate(); }
    return fx_real_target(dev,rt,ds);
}
static HRESULT WINAPI fx_end(IDirect3DDevice8 *dev) {
    if (dev==g_d3d8dev) fx_end_world();
    return fx_real_end(dev);
}

static void fx_next_frame(void) {
    ring_active=0;
    ring_vertices=0;
    FX_RECORD(ring_draws=ring_batches=af_draws=af_stages=0);
    soft_invalidate();
    FX_RECORD(memset(&soft_stats,0,sizeof(soft_stats)));
    aa_samples=0;
    FX_RECORD(memset(&lighting_frame,0,sizeof(lighting_frame)));
    fx9_clear_tiles();
    FX_RECORD(planet_draws = planet_peak = fx_world = 0);
    FX_RECORD(fx_masks = fx_glows = fx_modern = fx_cloud_draws = 0);
    body_count = fx_scene = fx_star = fx_done = 0;
    FX_RECORD(sky_draws = frame_shells = frame_clouds = frame_glass = 0);
}

static int screenshot_pressed(int down,int focused) {
    int take=down && !screenshot_held && focused;
    screenshot_held=down;
    return take;
}

static void screenshot_done(HRESULT hr,const WCHAR *path) {
    char msg[512];
    if (FAILED(hr)) snprintf(msg,sizeof(msg),"Screenshot failed: %08lx\n",hr);
    else snprintf(msg,sizeof(msg),"Screenshot saved: %ls\n",path);
    log_line(msg);
}

/* Bound uncached texture reads per device reset. */
static unsigned panel_attempts;
static int fx_reload;
static void fx_apply_menu(void);
static HRESULT WINAPI fx_present(IDirect3DDevice8 *dev, const RECT *src, const RECT *dst,
                                  HWND win, const RGNDATA *dirty) {
    if (dev==g_d3d8dev) fx_end_world();
    if (dev==g_d3d8dev && screenshot_key) {
        DWORD pid=0;
        int down=(GetAsyncKeyState(screenshot_key)&0x8000)!=0;
        if (down && !screenshot_held) GetWindowThreadProcessId(GetForegroundWindow(),&pid);
        if (screenshot_pressed(down,pid==GetCurrentProcessId())) {
            HRESULT hr=fx9_screenshot((IUnknown*)dev,screenshot_done);
            if (FAILED(hr)) screenshot_done(hr,NULL);
        }
    }
    int measure=dev==g_d3d8dev && fps_enabled && !fps_failed;
    if (measure && fps.value) {
        HRESULT result=fx9_fps((IUnknown*)dev,fps.value);
        if (FAILED(result) && result!=D3DERR_DEVICELOST) {
            char msg[100];
            snprintf(msg,sizeof(msg),"FPS overlay failed %08lx; disabled until reset\n",result);
            log_line(msg);
            fps_failed=1;
        }
    }
    if (dev==g_d3d8dev) {
        if (fx_ready) fx_next_frame();
        if (fx_reload) fx_apply_menu();
        pace_present(dev);
    }
    HRESULT hr=fx_real_present(dev,src,dst,win,dirty);
    if (dev==g_d3d8dev && hr!=S_OK) pacing.last=0;
    if (measure) {
        LARGE_INTEGER now;
        if (hr==S_OK && QueryPerformanceCounter(&now)) fps_sample(now.QuadPart,fps_frequency.QuadPart);
        else memset(&fps,0,sizeof(fps));
    }
    return hr;
}

/* The game also sets filters with enhancements off. Keep the device limits
   separate from the player's preferred level for enhanced world draws. */
static unsigned filter_level(FilterCaps caps,unsigned requested) {
    if (!(caps.flags&D3DPTFILTERCAPS_MINFLINEAR) || !(caps.flags&D3DPTFILTERCAPS_MAGFLINEAR)) return 0;
    if (requested<2 || !(caps.flags&D3DPTFILTERCAPS_MINFANISOTROPIC)) return 1;
    return min(requested,caps.maximum);
}

static void apply_filter_level(void) {
    af_level=fx_ready ? filter_level(filter_caps,af_requested) : 0;
    char line[112];
    snprintf(line,sizeof(line),"FX AF requested=%u deviceMax=%lu active=%u linearMips=%d\n",
             af_requested,filter_caps.maximum,af_level,
             (filter_caps.flags&D3DPTFILTERCAPS_MIPFLINEAR)!=0);
    log_line(line);
}

static HRESULT WINAPI fx_reset(IDirect3DDevice8 *dev, D3DPRESENT_PARAMETERS *params) {
    if (dev == g_d3d8dev) {
        panel_attempts=0;
        FX_RECORD(panel_seen=0);
        pace_stop();
        memset(&fps,0,sizeof(fps));
        fps_failed=0;
        lighting_failed=0;
        soft_failed=0;
        planet_mesh_reset();
        fx9_reset();
        fx_next_frame();
        fx_failed = shell_disabled = cloud_disabled = water_disabled = sky_disabled = reflect_failed = 0;
    }
    D3DPRESENT_PARAMETERS adjusted;
    int main=dev==g_d3d8dev && params;
    int border=main && border_window;
    if (border) adjusted=border_params(params,border_window);
    else if (main) { adjusted=*params; pace_params(&adjusted); }
    HRESULT hr=fx_real_reset(dev,main?&adjusted:params);
    if (main && hr==D3DERR_INVALIDCALL) {
        if (border && sync_mode==SYNC_VBLANK) {
            adjusted=border_params(params,border_window);
            adjusted.SwapEffect=D3DSWAPEFFECT_DISCARD;
            hr=fx_real_reset(dev,&adjusted);
        } else if (!border) hr=fx_real_reset(dev,params);
    }
    if (dev==g_d3d8dev && SUCCEEDED(hr)) {
        pace_start(dev);
        filter_caps=fx9_filter_caps((IUnknown*)dev);
        apply_filter_level();
        device_layout(params);
        if (border) border_mode(border_window,params);
    } else if (border) {
        log_line("== Borderless: device reset failed ==\n");
    }
    return hr;
}

static ULONG WINAPI fx_release(IDirect3DDevice8 *dev) {
    /* A default-pool texture keeps its parent alive. Drop our references
       before the wrapper decides whether this is its final Release. */
    if (dev == g_d3d8dev) {
        planet_mesh_reset();
        fx9_reset();
    }
    ULONG refs = fx_real_release(dev);
    if (!refs && dev == g_d3d8dev) { pace_stop(); fx_available=fx_ready=0; }
    return refs;
}

static void fx_install(IDirect3DDevice8 *dev) {
    IDirect3DDevice8Vtbl *vt = dev->lpVtbl;
    DWORD old;
    memset(&fps,0,sizeof(fps));
    fps_failed=0;
    if (!QueryPerformanceFrequency(&fps_frequency) || fps_frequency.QuadPart<2) fps_enabled=0;
    fx_available = fx_ready = fx_failed = shell_disabled = cloud_disabled = water_disabled = sky_disabled = reflect_failed = 0;
    lighting_failed=0;
    soft_failed=0;
    planet_mesh_reset();
    fx9_reset();
    fx_next_frame();
    int bridge=GetModuleHandleA("d3d9.dll")!=NULL;
    filter_caps=bridge ? fx9_filter_caps((IUnknown*)dev) : (FilterCaps){0,1};
    af_level=0;
    if (!fx_real_present) {
        if (!VirtualProtect(vt, sizeof(*vt), PAGE_READWRITE, &old)) return;
        fx_real_present = vt->Present;
        fx_real_reset = vt->Reset;
        fx_real_release = vt->Release;
        vt->Reset = fx_reset;
        vt->Release = fx_release;
        /* The Graphics page can enable these mid-session. Draws are still
           gated by fx_ready; keep static hull buffers readable from creation. */
        if (bridge) {
            fx_real_back=vt->GetBackBuffer; vt->GetBackBuffer=fx_back;
            fx_real_target=vt->SetRenderTarget; vt->SetRenderTarget=fx_target;
            fx_real_end=vt->EndScene; vt->EndScene=fx_end;
            soft_real_up=vt->DrawIndexedPrimitiveUP; vt->DrawIndexedPrimitiveUP=soft_up;
            soft_real_plain=vt->DrawPrimitiveUP; vt->DrawPrimitiveUP=fx_plain;
            soft_real_draw=vt->DrawPrimitive; vt->DrawPrimitive=soft_draw;
            soft_real_clear=vt->Clear; vt->Clear=soft_clear;
            hull_real_create_vb=vt->CreateVertexBuffer;
            vt->CreateVertexBuffer=hull_create_vb;
        }
        vt->Present = fx_present;
        VirtualProtect(vt, sizeof(*vt), old, &old);
    }
    if (vt->Present==fx_present) pace_start(dev);
    if (!bridge) {
        log_line("FX and JPEG capture unavailable: no D3D9\n");
        screenshot_key=fps_enabled=0;
        return;
    }
    if (vt->Present==fx_present && screenshot_key) {
        char msg[80];
        snprintf(msg,sizeof(msg),"JPEG screenshots: F%d -> Screenshots\n",screenshot_key-VK_F1+1);
        log_line(msg);
    }
    if (!g_star_vs) { log_line("FX unavailable: no StarUV hook\n"); return; }
    /* Record capability at installation. Later wrappers can chain our
       callbacks without leaving them at the head of the device table. */
    fx_available = vt->Present == fx_present && vt->Reset == fx_reset && vt->Release == fx_release;
    if (!fx_enabled) return;
    fx_ready = fx_available;
    apply_filter_level();
    log_line(fx_ready ? "FX device hooks ready\n" : "FX skipped: different device table\n");
}

/* Only change the effect pipeline between frames. Presentation settings
   belong to device creation and must not be partially applied on focus reset. */
static void fx_apply_menu(void) {
    fx_reload=0;
    fx_effects_config(g_cfg_path);
    planet_mesh_reset();
    fx9_reset();
    fx_next_frame();
    fx_failed=shell_disabled=cloud_disabled=water_disabled=sky_disabled=reflect_failed=0;
    lighting_failed=soft_failed=0;
    fx_ready=fx_enabled && fx_available && g_star_vs;
    apply_filter_level();
}

__attribute__((used, noinline, force_align_arg_pointer)) static void fx_return(DWORD scene) {
    fx_end_world();
    soft_invalidate();
    DWORD star = fx_star;
    fx9_clear_tiles();
    fx_scene = fx_star = 0;
    if (!fx_ready || fx_done || !star || star != scene || scene == g_ship_scene) return;
    FX_RECORD(fx_world = scene);
    fx_done = 1;
    if (!fx_failed && fx.strength>0) {
        HRESULT hr = fx9_draw((IUnknown *)g_d3d8dev, &fx, log_line);
        if (FAILED(hr)) {
            char line[96];
            snprintf(line, sizeof(line), "FX failed %08lx; bypass until device reset\n", hr);
            log_line(line);
            fx_failed = 1;
            fx9_reset();
        }
    }
}

__attribute__((used)) static DWORD fx_resume;
__attribute__((naked)) static void fx_return_stub(void) {
    __asm__ volatile (
        "pushfl\n pushal\n"
        "movl -0x64(%ebp), %eax\n"  /* widget, same local as the call site */
        "pushl 0x7c(%eax)\n"
        "call _fx_return\n addl $4, %esp\n"
        "popal\n popfl\n"
        "movl -0x64(%ebp), %eax\n movl 0x20(%eax), %ecx\n"
        "jmp *_fx_resume\n");
}

static void fx_patch_return(void *exe) {
    if (!hg_loi(exe)) return;
    BYTE *p = (BYTE *)exe + HGA(0x12f161,0x12c838,0x12dea1);
    DWORD old;
    if (!calls_target(p-5,HGA(0x47523a,0x475214,0x4755da)) || memcmp(p,"\x8b\x45\x9c\x8b\x48\x20",6)) {
        static int warned;
        if (!warned) log_line("FX scene return signature mismatch\n");
        warned = 1;
        return;
    }
    if (!VirtualProtect(p, 6, PAGE_EXECUTE_READWRITE, &old)) return;
    fx_resume = (DWORD)(p+6);
    p[0] = 0xe9;
    *(DWORD *)(p+1) = (DWORD)((BYTE *)fx_return_stub - (p+5));
    p[5] = 0x90;
    FlushInstructionCache(GetCurrentProcess(), p, 6);
    VirtualProtect(p, 6, old, &old);
    log_line("FX scene return installed\n");
}
