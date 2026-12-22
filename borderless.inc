/* Steam LOI. Keep the game's selected resolution in its presentation
   block; only the driver sees windowed parameters. Present targets the
   whole client. Keep black borders outside it, including for mouse input. */
static int borderless_enabled,border_native;
#ifndef WM_DPICHANGED
#define WM_DPICHANGED 0x02e0
#endif
static HWND border_window;
static WNDPROC border_original;
static int border_width,border_height;
static int border_bars;
static RECT border_screen;

static int border_monitor(RECT *rect) {
    MONITORINFO m={.cbSize=sizeof(m)};
    HMONITOR monitor=MonitorFromPoint((POINT){0,0},MONITOR_DEFAULTTOPRIMARY);
    if (!GetMonitorInfoA(monitor,&m)) return 0;
    *rect=m.rcMonitor;
    return rect->right>rect->left && rect->bottom>rect->top;
}

static int same_aspect(int w,int h,int sw,int sh) {
    return (LONGLONG)w*sh==(LONGLONG)h*sw;
}

static void border_center(RECT *r,int width,int height) {
    r->left+=(r->right-r->left-width)/2;
    r->top+=(r->bottom-r->top-height)/2;
    r->right=r->left+width;
    r->bottom=r->top+height;
}

/* Fit the whole frame, enlarging or reducing both axes by the same factor.
   Round only the shorter span, so one pair of edges always touches. */
static void border_inset(RECT *r,int width,int height) {
    int w=r->right-r->left,h=r->bottom-r->top;
    if (w<=0 || h<=0 || width<=0 || height<=0) return;
    if ((LONGLONG)w*height<(LONGLONG)h*width) {
        height=max(1,MulDiv(height,w,width)); width=w;
    } else {
        width=max(1,MulDiv(width,h,height)); height=h;
    }
    border_center(r,width,height);
}

static void border_fill(HDC dc,int w,int h,RECT client) {
    if (ExcludeClipRect(dc,client.left,client.top,client.right,client.bottom)!=ERROR)
        PatBlt(dc,0,0,w,h,BLACKNESS);
}

static void border_paint(HWND hwnd) {
    RECT r,client;
    if (IsIconic(hwnd) || !GetWindowRect(hwnd,&r) || !GetClientRect(hwnd,&client)) return;
    MapWindowPoints(hwnd,NULL,(POINT*)&client,2);
    OffsetRect(&client,-r.left,-r.top);
    HDC dc=GetWindowDC(hwnd);
    if (dc) {
        border_fill(dc,r.right-r.left,r.bottom-r.top,client);
        ReleaseDC(hwnd,dc);
    }
}

/* A focus reset is not a mode change. Keep the current popup (including
   an externally sized window) until render or monitor dimensions change. */
static void border_fit(HWND hwnd) {
    RECT screen,r,current;
    if (IsIconic(hwnd) || !border_monitor(&screen) || EqualRect(&screen,&border_screen)) return;
    r=screen;
    int w=r.right-r.left,h=r.bottom-r.top;
    int old_bars=border_bars;
    border_bars=!same_aspect(border_width,border_height,w,h);
    if (!border_bars && border_native && border_width<=w && border_height<=h)
        border_center(&r,border_width,border_height);
    LONG style=GetWindowLongA(hwnd,GWL_STYLE),ex=GetWindowLongA(hwnd,GWL_EXSTYLE);
    LONG popup=(style&~WS_OVERLAPPEDWINDOW)|WS_POPUP;
    LONG flat=ex&~(WS_EX_WINDOWEDGE|WS_EX_CLIENTEDGE|WS_EX_STATICEDGE|WS_EX_DLGMODALFRAME|WS_EX_TOPMOST);
    border_screen=screen; /* SetWindowPos can dispatch nested messages. */
    if (!old_bars && !border_bars && style==popup && ex==flat &&
        GetWindowRect(hwnd,&current) && EqualRect(&r,&current)) return;
    if (style!=popup) SetWindowLongA(hwnd,GWL_STYLE,popup);
    if (ex!=flat) SetWindowLongA(hwnd,GWL_EXSTYLE,flat);
    UINT flags=SWP_NOACTIVATE|SWP_NOOWNERZORDER;
    if (old_bars || border_bars || style!=popup || ex!=flat) flags|=SWP_FRAMECHANGED;
    if (!(ex&WS_EX_TOPMOST)) flags|=SWP_NOZORDER;
    if (!SetWindowPos(hwnd,HWND_NOTOPMOST,r.left,r.top,r.right-r.left,r.bottom-r.top,flags)) {
        border_bars=old_bars;
        SetRectEmpty(&border_screen);
    } else if (border_bars) border_paint(hwnd);
}

/* Map the last pixel exactly, including when supersampling. */
static int border_axis(int x,int from,int to) {
    if (from<=1 || to<=1) return 0;
    return MulDiv(max(0,min(x,from-1)),to-1,from-1);
}

static POINT border_to_game(POINT p) {
    RECT r;
    if (GetClientRect(border_window,&r) && r.right && r.bottom) {
        p.x=border_axis(p.x,r.right,border_width);
        p.y=border_axis(p.y,r.bottom,border_height);
    }
    return p;
}

static BOOL WINAPI border_get_cursor(POINT *p) {
    if (!GetCursorPos(p)) return FALSE;
    if (border_window && ScreenToClient(border_window,p)) *p=border_to_game(*p);
    return TRUE;
}

static BOOL border_set_cursor(int x,int y) {
    RECT r;
    if (GetForegroundWindow()!=border_window || IsIconic(border_window)) return TRUE;
    if (!GetClientRect(border_window,&r)) return FALSE;
    POINT p={border_axis(x,border_width,r.right),border_axis(y,border_height,r.bottom)};
    return ClientToScreen(border_window,&p) && SetCursorPos(p.x,p.y);
}

static BOOL border_clip(const RECT *clip) {
    if (!clip || GetForegroundWindow()!=border_window || IsIconic(border_window)) return ClipCursor(NULL);
    RECT r;
    if (!GetClientRect(border_window,&r) || !r.right || !r.bottom) return FALSE;
    if (clip->bottom-clip->top<border_height-4) {
        int w=r.right,h=r.bottom;
        r.left=border_axis(clip->left,border_width,w);
        r.top=border_axis(clip->top,border_height,h);
        r.right=border_axis(clip->right,border_width,w)+1;
        r.bottom=border_axis(clip->bottom,border_height,h)+1;
    }
    MapWindowPoints(border_window,NULL,(POINT*)&r,2);
    return ClipCursor(&r);
}

/* SetCursor chooses a shape, but the game's ShowCursor count can still
   hide it. Borrow only the increments needed while inactive, on the HWND
   thread, then return exactly those increments before native activation. */
static int border_cursor_lift;

static void border_release_cursor_lift(void) {
    while (border_cursor_lift>0) {
        ShowCursor(FALSE);
        --border_cursor_lift;
    }
}

static void border_client_cursor(int active) {
    if (active) {
        SetCursor(NULL);
        border_release_cursor_lift();
        return;
    }
    SetCursor(LoadCursorA(NULL,IDC_ARROW));
    if (!border_cursor_lift) {
        int count=ShowCursor(TRUE);
        if (count>0) {
            ShowCursor(FALSE); /* Already visible. */
            return;
        }
        border_cursor_lift=1;
        while (count<0 && border_cursor_lift<32) {
            count=ShowCursor(TRUE);
            ++border_cursor_lift;
        }
    }
}

/* A stationary pointer may not receive WM_SETCURSOR after a reset. */
static void border_refresh_cursor(HWND hwnd) {
    POINT p;
    if (GetCursorPos(&p) && WindowFromPoint(p)==hwnd)
        border_client_cursor(GetForegroundWindow()==hwnd);
}

static LRESULT CALLBACK border_proc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp) {
    WNDPROC original=border_original;
    if (border_bars) {
        if (msg==WM_NCCALCSIZE) {
            /* The first member of NCCALCSIZE_PARAMS is rgrc[0]. */
            border_inset((RECT*)lp,border_width,border_height);
            return 0;
        }
        if (msg==WM_NCPAINT || msg==WM_NCACTIVATE) {
            border_paint(hwnd);
            return msg==WM_NCACTIVATE;
        }
    }
    if (msg==WM_SETCURSOR && (HWND)wp==hwnd && LOWORD(lp)==HTCLIENT) {
        border_client_cursor(GetForegroundWindow()==hwnd);
        return TRUE;
    } else if (msg==WM_MOUSEMOVE) {
        POINT p=border_to_game((POINT){(short)LOWORD(lp),(short)HIWORD(lp)});
        lp=MAKELPARAM(p.x,p.y);
    } else if (msg==WM_ACTIVATE) {
        /* 69052F only recognizes WA_ACTIVE, not activation by click. */
        if (LOWORD(wp)==WA_CLICKACTIVE) wp=MAKEWPARAM(WA_ACTIVE,HIWORD(wp));
        if (LOWORD(wp)==WA_INACTIVE) ClipCursor(NULL);
        else border_release_cursor_lift();
    } else if (msg==WM_DISPLAYCHANGE || msg==WM_DPICHANGED) {
        if (msg==WM_DISPLAYCHANGE) InterlockedExchange(&refresh_changed,1);
        border_fit(hwnd);
    } else if (msg==WM_NCDESTROY) {
        border_release_cursor_lift();
        SetWindowLongPtrA(hwnd,GWLP_WNDPROC,(LONG_PTR)original);
        border_window=NULL;
        border_bars=0;
        border_original=NULL;
        SetRectEmpty(&border_screen);
    }
    LRESULT result=CallWindowProcA(original,hwnd,msg,wp,lp);
    if (msg==WM_ACTIVATE && border_window==hwnd)
        border_refresh_cursor(hwnd);
    return result;
}

/* Only Game.exe imports these wrappers. Suppress its automatic minimize
   on focus loss, and the maximize/topmost requests after mode changes. */
static BOOL WINAPI border_post(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp) {
    if (hwnd && hwnd==border_window && msg==WM_SYSCOMMAND && wp==SC_MINIMIZE && !lp) return TRUE;
    return PostMessageA(hwnd,msg,wp,lp);
}
static BOOL WINAPI border_show(HWND hwnd,int cmd) {
    if (hwnd && hwnd==border_window && cmd==SW_SHOWMAXIMIZED) cmd=SW_SHOW;
    return ShowWindow(hwnd,cmd);
}
static LONG WINAPI border_style(HWND hwnd,int index,LONG value) {
    if (hwnd && hwnd==border_window) {
        if (index==GWL_STYLE) value=(value&~WS_OVERLAPPEDWINDOW)|WS_POPUP;
        if (index==GWL_EXSTYLE) value&=~WS_EX_TOPMOST;
    }
    return SetWindowLongA(hwnd,index,value);
}

/* In exclusive mode these camera routines see the chosen resolution in
   GetSystemMetrics. Borderless leaves Windows at the desktop mode. */
static int WINAPI border_metrics(int index) {
    DWORD ret=(DWORD)__builtin_return_address(0);
    if (border_window) {
    if (index==SM_CXSCREEN && (ret==HGA(0x447a1a,0x447db4,0x447bbf) || ret==HGA(0x447a55,0x447def,0x447bfa))) return border_width;
    if (index==SM_CYSCREEN && (ret==HGA(0x447a25,0x447dbf,0x447bca) || ret==HGA(0x447a60,0x447dfa,0x447c05))) return border_height;
    }
    return GetSystemMetrics(index);
}

static int border_install(BYTE *exe) {
    /* All slots are on one page of the selected import table.
       Check the loader's pointers before replacing any of them. */
    const struct { DWORD va; const char *name; FARPROC fn; } hooks[]={
        {HGA(0xb2e270,0xb19260,0xb28260),"SetWindowLongA",(FARPROC)border_style},
        {HGA(0xb2e2a0,0xb19234,0xb28234),"GetCursorPos",(FARPROC)border_get_cursor},
        {HGA(0xb2e2a8,0xb19228,0xb28228),"GetSystemMetrics",(FARPROC)border_metrics},
        {HGA(0xb2e2c8,0xb192a8,0xb282a8),"PostMessageA",(FARPROC)border_post},
        {HGA(0xb2e2d0,0xb192a4,0xb282a4),"ShowWindow",(FARPROC)border_show}
    };
    HMODULE user=GetModuleHandleA("user32.dll");
    if (!user || (DWORD)exe!=0x400000) return 0;
    for (unsigned i=0;i<ARRAYSIZE(hooks);i++) {
        FARPROC entry=GetProcAddress(user,hooks[i].name);
        if (!entry || *(FARPROC*)hooks[i].va!=entry) return 0;
    }
    DWORD old,unused;
    if (!VirtualProtect((void*)hooks[0].va,4,PAGE_READWRITE,&old)) return 0;
    for (unsigned i=0;i<ARRAYSIZE(hooks);i++) *(FARPROC*)hooks[i].va=hooks[i].fn;
    VirtualProtect((void*)hooks[0].va,4,old,&unused);
    BOOL (WINAPI *dpi_aware)(void)=(void*)GetProcAddress(user,"SetProcessDPIAware");
    if (dpi_aware) dpi_aware();
    return 1;
}

static D3DPRESENT_PARAMETERS border_params(const D3DPRESENT_PARAMETERS *source,HWND hwnd) {
    D3DPRESENT_PARAMETERS p=*source;
    p.hDeviceWindow=hwnd;
    p.Windowed=TRUE;
    p.SwapEffect=D3DSWAPEFFECT_DISCARD;
    p.FullScreen_RefreshRateInHz=0;
    pace_params(&p);
    return p;
}

static void border_mode(HWND hwnd,const D3DPRESENT_PARAMETERS *p) {
    if (border_width!=(int)p->BackBufferWidth || border_height!=(int)p->BackBufferHeight)
        SetRectEmpty(&border_screen);
    border_width=p->BackBufferWidth;
    border_height=p->BackBufferHeight;
    border_fit(hwnd);
    border_refresh_cursor(hwnd);
    RECT client={0};
    GetClientRect(hwnd,&client);
    char line[160];
    snprintf(line,sizeof(line),"== Borderless: render %dx%d, client %ldx%ld ==\n",
             border_width,border_height,client.right,client.bottom);
    log_line(line);
}

static HRESULT border_create(void *api,UINT adapter,int type,HWND focus,DWORD flags,
                             D3DPRESENT_PARAMETERS *p,void **out) {
    HWND hwnd=p && p->hDeviceWindow?p->hDeviceWindow:focus;
    char name[64];
    if (!p || !hwnd || !p->BackBufferWidth || !p->BackBufferHeight ||
        !GetClassNameA(hwnd,name,sizeof(name)) || strcmp(name,"HaegemoniaWindow") ||
        (border_window && border_window!=hwnd))
        return g_real_CreateDevice(api,adapter,type,focus,flags,p,out);
    if (!borderless_enabled) {
        D3DPRESENT_PARAMETERS requested=*p;
        pace_params(&requested);
        HRESULT hr=g_real_CreateDevice(api,adapter,type,focus,flags,&requested,out);
        if (SUCCEEDED(hr)) return hr;
        log_line("Pacing: device rejected interval; retrying stock parameters\n");
        return g_real_CreateDevice(api,adapter,type,focus,flags,p,out);
    }
    D3DPRESENT_PARAMETERS adjusted=border_params(p,hwnd);
    HRESULT hr=g_real_CreateDevice(api,adapter,type,focus,flags,&adjusted,out);
    if (FAILED(hr) && sync_mode==SYNC_VBLANK) {
        adjusted=border_params(p,hwnd);
        adjusted.SwapEffect=D3DSWAPEFFECT_DISCARD;
        hr=g_real_CreateDevice(api,adapter,type,focus,flags,&adjusted,out);
    }
    if (FAILED(hr)) {
        log_line("== Borderless: windowed device failed, retrying stock parameters ==\n");
        return g_real_CreateDevice(api,adapter,type,focus,flags,p,out);
    }
    if (!border_window) {
        border_original=(WNDPROC)SetWindowLongPtrA(hwnd,GWLP_WNDPROC,(LONG_PTR)border_proc);
        if (!border_original) {
            log_line("== Borderless: window subclass failed ==\n");
            return hr;
        }
        border_window=hwnd;
    }
    border_mode(hwnd,p);
    return hr;
}
