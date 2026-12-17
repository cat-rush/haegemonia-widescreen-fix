// Shared Win32 modal form. Keep control ids local to each dialog.
struct Form {
    App* app;
    HWND win = nullptr;
    int width, height;
    const wchar_t* title;
    double scale = 1;
    bool ready = false;
    Form(App* a, const wchar_t* caption, int w, int h) : app(a), width(w), height(h), title(caption) {}
    virtual ~Form() = default;
    virtual void build() = 0;
    virtual bool accept() { return true; }
    virtual bool event(UINT, WPARAM, LPARAM) { return false; }
    int px(int x) const { return (int)std::lround(x * scale); }
    HWND item(int id) const { return GetDlgItem(win, id); }
    std::string value(int id) const { return trim(App::getW(item(id))); }
    void set(int id, const std::string& s) { App::setW(item(id), s); }
    void enable(int id, bool on) { EnableWindow(item(id), on); }
    bool checked(int id) const { return IsDlgButtonChecked(win, id) == BST_CHECKED; }
    int index(int id) const { return (int)SendDlgItemMessageW(win, id, CB_GETCURSEL, 0, 0); }
    void select(int id, int i) { SendDlgItemMessageW(win, id, CB_SETCURSEL, i, 0); }
    HWND control(const wchar_t* cls, int id, const std::string& text, DWORD style, int x, int y, int w, int h) {
        HWND c = CreateWindowExW(0, cls, App::u2w(text).c_str(), WS_CHILD | WS_VISIBLE | style,
            px(x), px(y), px(w), px(h), win, (HMENU)(INT_PTR)id, app->inst, nullptr);
        SendMessageW(c, WM_SETFONT, (WPARAM)app->hFont, TRUE);
        return c;
    }
    void label(const std::string& s, int x, int y, int w, int id = -1) {
        control(L"STATIC",id,s,SS_NOPREFIX|SS_CENTERIMAGE|SS_ENDELLIPSIS,x,y,w,24);
    }
    HWND edit(int id, const std::string& text, int x, int y, int w, bool numeric = false) {
        return control(L"EDIT",id,text,WS_TABSTOP|WS_BORDER|ES_AUTOHSCROLL|(numeric ? ES_NUMBER : 0),x,y,w,24);
    }
    void button(int id, const std::string& text, int x, int y, int w) {
        control(L"BUTTON",id,text,WS_TABSTOP|(id == IDOK ? BS_DEFPUSHBUTTON : BS_PUSHBUTTON),x,y,w,27);
    }
    void toggle(int id, const std::string& text, int x, int y, int w, bool on) {
        control(L"BUTTON",id,text,WS_TABSTOP|BS_AUTOCHECKBOX,x,y,w,24);
        CheckDlgButton(win,id,on ? BST_CHECKED : BST_UNCHECKED);
    }
    void combo(int id, const std::vector<std::string>& choices, int pos, int x, int y, int w) {
        HWND c = control(L"COMBOBOX",id,"",WS_TABSTOP|CBS_DROPDOWNLIST|WS_VSCROLL,x,y,w,240);
        for (auto& s : choices) SendMessageW(c,CB_ADDSTRING,0,(LPARAM)App::u2w(s).c_str());
        select(id,pos);
    }
    void footer(const std::string& ok = "Apply") {
        button(IDOK,ok,width-232,height-44,110);
        button(IDCANCEL,"Cancel",width-114,height-44,98);
    }
    bool error(const std::string& msg, int id = 0) {
        MessageBoxW(win, App::u2w(msg).c_str(), title, MB_ICONWARNING);
        if (id) SetFocus(item(id));
        return false;
    }
    static INT_PTR CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
        Form* f = (Form*)GetWindowLongPtrW(h,DWLP_USER);
        if (m == WM_INITDIALOG) {
            f = (Form*)l;
            SetWindowLongPtrW(h,DWLP_USER,l);
            f->win = h;
            SetWindowTextW(h, f->title);
            HDC dc = GetDC(h);
            f->scale = GetDeviceCaps(dc, LOGPIXELSX)/96.0;
            ReleaseDC(h,dc);
            RECT r{0,0,f->px(f->width),f->px(f->height)};
            AdjustWindowRectEx(&r,GetWindowLongW(h,GWL_STYLE),FALSE,GetWindowLongW(h,GWL_EXSTYLE));
            SetWindowPos(h,nullptr,0,0,r.right-r.left,r.bottom-r.top,SWP_NOMOVE|SWP_NOZORDER);
            centerDlg(h,GetParent(h));
            f->build();
            f->ready = true;
            return TRUE;
        }
        if (!f || !f->ready) return FALSE;
        if (m == WM_CLOSE || (m == WM_COMMAND && LOWORD(w) == IDCANCEL)) {
            EndDialog(h,IDCANCEL); return TRUE;
        }
        if (m == WM_COMMAND && LOWORD(w) == IDOK) {
            if (f->accept()) EndDialog(h,IDOK);
            return TRUE;
        }
        return f->event(m,w,l);
    }
    bool show(HWND parent = nullptr) {
        DWORD data[16] = {};
        auto* tpl = (DLGTEMPLATE*)data;
        tpl->style = WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME | DS_CENTER;
        tpl->cx = tpl->cy = 100;
        ready = false;
        INT_PTR r = DialogBoxIndirectParamW(app->inst,tpl,parent ? parent : app->hMain,proc,(LPARAM)this);
        if (r == -1) MessageBoxW(parent ? parent : app->hMain,L"Could not create dialog.",title,MB_ICONERROR);
        return r == IDOK;
    }
};

static bool intValue(const std::string& text, int lo, int hi, int& out) {
    if (text.empty()) return false;
    char* end;
    long long n = strtoll(text.c_str(), &end, 10);
    if (*end || n < lo || n > hi) return false;
    out = (int)n;
    return true;
}

static bool rgbValue(const std::string& text, COLORREF& color) {
    auto v = splitComma(text);
    int r,g,b;
    if (v.size()!=3 || !intValue(v[0],0,255,r) || !intValue(v[1],0,255,g) || !intValue(v[2],0,255,b)) return false;
    color = RGB(r,g,b);
    return true;
}

static void chooseRGB(HWND parent, HWND ed) {
    static COLORREF custom[16] = {};
    CHOOSECOLORW choose = {};
    choose.lStructSize = sizeof(choose);
    choose.hwndOwner = parent;
    choose.lpCustColors = custom;
    choose.Flags = CC_FULLOPEN|CC_RGBINIT;
    rgbValue(App::getW(ed),choose.rgbResult);
    if (ChooseColorW(&choose)) {
        COLORREF c = choose.rgbResult;
        App::setW(ed, std::to_string(GetRValue(c))+","+std::to_string(GetGValue(c))+","+std::to_string(GetBValue(c)));
    }
}

static void refreshDocument(App* a, Sec* selection) {
    a->sel = selection;
    a->selKey = nullptr;
    a->selKeyOwner = nullptr;
    a->rebuildTree();
    a->rebuildSysCombo();
    a->rebuildInspector();
    a->refreshCanvas();
    a->updateStatus();
}
