/* Steam LOI: limit the interval between actual Present submissions. Do not
   modify the game's timers or count BeginScene, EndScene or shader replays. */
enum { SYNC_OFF, SYNC_VBLANK, SYNC_VRR };
static UINT sync_mode, fps_cap=300;
static volatile LONG refresh_changed;
static struct {
    HANDLE timer;
    UINT limit;
    LONGLONG frequency,period,last;
} pacing;

static void pace_config(const char *file,const char *section) {
    char s[32];
    GetPrivateProfileStringA(section,"SyncMode","0",s,sizeof(s),file);
    sync_mode=(!strcmp(s,"1") || !_stricmp(s,"vsync")) ? SYNC_VBLANK :
              (!strcmp(s,"2") || !_stricmp(s,"freesync")) ? SYNC_VRR : SYNC_OFF;
    GetPrivateProfileStringA(section,"FPSCap","300",s,sizeof(s),file);
    char *end;
    long value=strtol(s,&end,10);
    fps_cap=end!=s && !*end && value>=0 && value<=1000 ? (UINT)value : 300;
}

static void pace_params(D3DPRESENT_PARAMETERS *p) {
    /* d3d8to9 ignores FullScreen_PresentationInterval in windowed mode.
       COPY_VSYNC maps to D3D9 COPY + ONE and requires one backbuffer. */
    if (p->Windowed) {
        p->FullScreen_PresentationInterval=D3DPRESENT_INTERVAL_DEFAULT;
        if (sync_mode==SYNC_VBLANK) {
            p->SwapEffect=D3DSWAPEFFECT_COPY_VSYNC;
            p->BackBufferCount=1;
        } else if (p->SwapEffect==D3DSWAPEFFECT_COPY_VSYNC) p->SwapEffect=D3DSWAPEFFECT_COPY;
    } else {
        if (p->SwapEffect==D3DSWAPEFFECT_COPY_VSYNC) p->SwapEffect=D3DSWAPEFFECT_COPY;
        p->FullScreen_PresentationInterval=sync_mode==SYNC_VBLANK ? D3DPRESENT_INTERVAL_ONE : D3DPRESENT_INTERVAL_IMMEDIATE;
    }
}

static UINT pace_limit(UINT mode,UINT cap,UINT hz) {
    if (mode==SYNC_VRR && hz>=24 && hz<=1000 && (!cap || cap>hz-3)) return hz-3;
    return cap;
}

static void pace_stop(void) {
    if (pacing.timer) CloseHandle(pacing.timer);
    memset(&pacing,0,sizeof(pacing));
}

static void pace_start(IDirect3DDevice8 *dev) {
    pace_stop();
    InterlockedExchange(&refresh_changed,0);
    UINT hz=0,interval=~0u;
    if (GetModuleHandleA("d3d9.dll")) fx9_display((IUnknown*)dev,&hz,&interval);
    if (hz<24 || hz>1000) {
        DEVMODEA mode={.dmSize=sizeof(mode)};
        hz=EnumDisplaySettingsA(NULL,ENUM_CURRENT_SETTINGS,&mode) ? mode.dmDisplayFrequency : 0;
    }
    pacing.limit=pace_limit(sync_mode,fps_cap,hz);
    LARGE_INTEGER clock;
    if (pacing.limit && QueryPerformanceFrequency(&clock) && clock.QuadPart>0) {
        pacing.frequency=clock.QuadPart;
        pacing.period=(pacing.frequency+pacing.limit-1)/pacing.limit;
        /* High-resolution one-shot timer on recent Windows. Avoid changing
           the game's process-wide timer resolution. */
        typedef HANDLE (WINAPI *CreateTimer)(LPSECURITY_ATTRIBUTES,LPCWSTR,DWORD,DWORD);
        CreateTimer create=(CreateTimer)GetProcAddress(GetModuleHandleA("kernel32.dll"),"CreateWaitableTimerExW");
        if (create) pacing.timer=create(NULL,NULL,2 /* HIGH_RESOLUTION */,TIMER_MODIFY_STATE|SYNCHRONIZE);
    }
    char line[160];
    snprintf(line,sizeof(line),"Pacing SyncMode=%u FPSCap=%u refresh=%u interval=%08x limit=%u highRes=%d\n",
             sync_mode,fps_cap,hz,interval,pacing.period ? pacing.limit : 0,pacing.timer!=NULL);
    log_line(line);
    if (sync_mode==SYNC_VBLANK && interval!=D3DPRESENT_INTERVAL_ONE)
        log_line("Pacing: VSync interval not confirmed by swap chain\n");
}

static void pace_present(IDirect3DDevice8 *dev) {
    if (refresh_changed) pace_start(dev);
    if (!pacing.period) return;
    LARGE_INTEGER now;
    if (!QueryPerformanceCounter(&now)) return;
    if (pacing.last && now.QuadPart>=pacing.last) {
        LONGLONG deadline=pacing.last+pacing.period;
        while (now.QuadPart<deadline) {
            LONGLONG left=deadline-now.QuadPart;
            if (pacing.timer && left>pacing.frequency/2000) {
                LARGE_INTEGER due;
                due.QuadPart=-(left-pacing.frequency/2500)*10000000/pacing.frequency;
                if (!SetWaitableTimer(pacing.timer,&due,0,NULL,NULL,FALSE) ||
                    WaitForSingleObject(pacing.timer,1100)!=WAIT_OBJECT_0) {
                    CloseHandle(pacing.timer);
                    pacing.timer=NULL;
                }
            } else if (!pacing.timer && left>pacing.frequency/500) {
                Sleep((DWORD)(left*1000/pacing.frequency)-1);
            } else YieldProcessor();
            if (!QueryPerformanceCounter(&now) || now.QuadPart<pacing.last) break;
        }
    }
    /* Do not accumulate credit during loading, slow frames or focus loss. */
    pacing.last=now.QuadPart;
}
