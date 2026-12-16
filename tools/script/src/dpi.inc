// Match MapEditor: fixed pixel layout, system DPI awareness and Windows message font.
static RECT workArea(HWND window) {
    MONITORINFO info{};
    info.cbSize=sizeof(info);
    if (!GetMonitorInfoW(MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST),&info))
        SystemParametersInfoW(SPI_GETWORKAREA,0,&info.rcWork,0);
    return info.rcWork;
}
static void fitWindow(HWND window,HWND owner,int width,int height) {
    auto area=workArea(owner);
    RECT r=area;
    if (owner!=window) GetWindowRect(owner,&r);
    width=std::min(width,(int)(area.right-area.left));
    height=std::min(height,(int)(area.bottom-area.top));
    int x=std::clamp((r.left+r.right-width)/2,area.left,area.right-width);
    int y=std::clamp((r.top+r.bottom-height)/2,area.top,area.bottom-height);
    SetWindowPos(window,nullptr,x,y,width,height,SWP_NOZORDER|SWP_NOACTIVATE);
}
static HFONT uiFont(int dpi,int size=15,int weight=FW_NORMAL) {
    return CreateFontW(-MulDiv(size,dpi,96),0,0,0,weight,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
                       OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
}
static BOOL CALLBACK setChildFont(HWND h,LPARAM font) {
    SendMessageW(h,WM_SETFONT,(WPARAM)font,FALSE);
    return TRUE;
}
static void setupFonts(App& a) {
    bool wasUpdating=a.updating;
    a.updating=true;
    NONCLIENTMETRICSW metrics{};
    metrics.cbSize=sizeof(metrics);
    if (SystemParametersInfoW(SPI_GETNONCLIENTMETRICS,sizeof(metrics),&metrics,0))
        a.hFont=CreateFontIndirectW(&metrics.lfMessageFont);
    if (!a.hFont) a.hFont=uiFont(96);
    EnumChildWindows(a.hMain,setChildFont,(LPARAM)a.hFont);
    HDC dc=GetDC(a.hTool);
    auto previous=SelectObject(dc,a.hFont);
    TEXTMETRICW tm{};
    if (GetTextMetricsW(dc,&tm)) a.lineHeight=tm.tmHeight;
    for (HWND tree:{a.hTree,a.hPalette}) {
        TreeView_SetItemHeight(tree,std::max(20,a.lineHeight+4));
        TreeView_SetIndent(tree,18);
    }
    for (HWND combo:{a.cboName,a.cboType,a.cboReturnType}) {
        SendMessageW(combo,CB_SETITEMHEIGHT,-1,a.lineHeight+2);
        SendMessageW(combo,CB_SETITEMHEIGHT,0,a.lineHeight+3);
    }
    SendMessageW(a.hTool,TB_SETPADDING,0,MAKELPARAM(12,10));
    SendMessageW(a.hTool,TB_SETBUTTONSIZE,0,MAKELPARAM(24,std::max(30,a.lineHeight+12)));
    int count=(int)SendMessageW(a.hTool,TB_BUTTONCOUNT,0,0);
    for (int i=0;i<count;++i) {
        TBBUTTON item{};
        SendMessageW(a.hTool,TB_GETBUTTON,i,(LPARAM)&item);
        if (!item.idCommand) continue;
        wchar_t label[128]{};
        int len=(int)SendMessageW(a.hTool,TB_GETBUTTONTEXTW,item.idCommand,(LPARAM)label);
        SIZE size{};
        if (len<0 || !GetTextExtentPoint32W(dc,label,len,&size)) continue;
        TBBUTTONINFOW info{};
        info.cbSize=sizeof(info); info.dwMask=TBIF_SIZE;
        info.cx=(WORD)(size.cx+20);
        SendMessageW(a.hTool,TB_SETBUTTONINFOW,item.idCommand,(LPARAM)&info);
    }
    SelectObject(dc,previous); ReleaseDC(a.hTool,dc);
    SendMessageW(a.hStatus,SB_SETMINHEIGHT,a.lineHeight+4,0);
    a.updating=wasUpdating;
}
static int scrollPosition(HWND h,int bar,int request,int line) {
    SCROLLINFO s{sizeof(s),SIF_ALL,0,0,0,0,0};
    GetScrollInfo(h,bar,&s);
    int pos=s.nPos;
    switch (request) {
    case SB_TOP: pos=0; break;
    case SB_BOTTOM: pos=s.nMax; break;
    case SB_LINEUP: pos-=line; break;
    case SB_LINEDOWN: pos+=line; break;
    case SB_PAGEUP: pos-=(int)s.nPage; break;
    case SB_PAGEDOWN: pos+=(int)s.nPage; break;
    case SB_THUMBTRACK: case SB_THUMBPOSITION: pos=s.nTrackPos; break;
    }
    return std::clamp(pos,0,std::max(0,s.nMax+1-(int)s.nPage));
}
