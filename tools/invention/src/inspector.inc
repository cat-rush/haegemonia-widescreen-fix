// Positions are in twelfths of the inspector width, with DPI-scaled row heights.
struct Slot { HWND h; int start, span, top, height; };
struct Binding { HWND h; Text key; bool combo; HWND preview; };
struct Modifier;
struct Inspector {
    std::vector<Slot> slots;
    std::vector<Binding> fields;
    std::vector<int> related;
    int y=12, scroll=0;
    HWND editing=nullptr;
    HWND modifiers{}, search{}, list{}, insert{}, legend{};
    std::vector<const Modifier*> matches;
    const Modifier* drag=nullptr;
} form;

static int pageFor(const Text& key) {
    for (auto name : requirements) if (name==key) return 1;
    if (key==L"ICONS" || key==L"MODIFIER_VALUE" || key.substr(0,8)==L"POD TYPE") return 2;
    if (key==L"NAME" || key==L"SHORT_NAME" || key==L"DESCRIPTION" || key==L"DESCRIPTION_TEXT" || key==L"REMARK") return 4;
    for (auto name : {L"ID",L"NAME_TEXT",L"AREA",L"PRODUCTION STATUS",L"RES_CAP",L"RES_PRICE",L"RP",L"PRIORITY",
                      L"HUMAN",L"KARIAK",L"DARZOK",L"PLAYERCANVIEW",L"PROD COST",L"PROD POINT",L"UPKEEP",
                      L"PRODUCTION_CATEGORY",L"PRODUCTION_CATEGORY_AI",L"PRODBASENAME"}) if (key==name) return 0;
    return 3;
}
static void layoutPanel() {
    if (!ui.panel) return;
    RECT r; GetClientRect(ui.panel,&r);
    SCROLLINFO si{sizeof(si),SIF_RANGE|SIF_PAGE|SIF_POS,0,px(form.y)-1,UINT(r.bottom),form.scroll,0};
    form.scroll=SetScrollInfo(ui.panel,SB_VERT,&si,TRUE);
    GetClientRect(ui.panel,&r);
    int width=r.right-px(16);
    for (auto& s : form.slots) {
        int x=width*s.start/12;
        place(s.h,px(13)+x,px(s.top)-form.scroll,width*(s.start+s.span)/12-x-px(10),px(s.height));
    }
    if (form.list) {
        RECT list; GetClientRect(form.list,&list);
        int name=std::max(px(200),int(list.right)*64/100);
        ListView_SetColumnWidth(form.list,0,name);
        ListView_SetColumnWidth(form.list,1,std::max(px(113),int(list.right)-name));
    }
}
static void reveal(HWND h) {
    RECT area, field; GetWindowRect(ui.panel,&area); GetWindowRect(h,&field);
    int delta=std::max(0L,field.bottom-area.bottom+px(6))+std::min(0L,field.top-area.top-px(25));
    if (delta) { form.scroll+=delta; layoutPanel(); }
}
static void focusField(const Text& key) {
    if (ui.current<0) return;
    if (pageFor(key)!=TabCtrl_GetCurSel(ui.tabs)) { visit(ui.current,false,key); return; }
    for (auto& b : form.fields) if (b.key==key) {
        SetFocus(b.h);
        SendMessage(b.h,b.combo ? CB_SETEDITSEL : EM_SETSEL,0,-1);
        return;
    }
}
static HWND caption(const Text& s,int x,int span,int top,int height,bool bold=false) {
    HWND h=control(ui.panel,L"STATIC",s,-1,SS_NOPREFIX|(height>22 ? SS_LEFT : SS_ENDELLIPSIS),0,bold ? ui.bold : ui.font);
    form.slots.push_back({h,x,span,top,height});
    return h;
}
static void section(const Text& name) {
    caption(name,0,12,form.y,22,true);
    form.y+=25;
}
static Text preview(const Text& key,const Text& value) {
    if (pageFor(key)==4) {
        Text stored=ui.catalog.stored(ui.catalog.rows[ui.current],key);
        if (stored!=value) return stored;
        Text found=ui.catalog.lookup(value);
        return found.empty() && !value.empty() ? L"No English preview" : found;
    }
    auto targets=ui.catalog.find(value);
    if (targets.size()==1) return ui.catalog.rows[targets[0]].name();
    if (targets.size()>1) return L"Multiple entries with this ID";
    return trim(value).empty() || upper(trim(value))==L"NONE" ? L"" : L"ID not found";
}
static void field(const Text& key,Text name,int x,int span,int height=25,const Strings& options={},int previewHeight=0) {
    auto& row=ui.catalog.rows[ui.current];
    if (!row.fields.count(key)) return;
    caption(name,x,span,form.y,19);
    bool combo=!options.empty();
    int id=Field+int(form.fields.size());
    HWND h;
    if (combo) {
        h=control(ui.panel,L"COMBOBOX",L"",id,WS_TABSTOP|CBS_DROPDOWN|CBS_AUTOHSCROLL|WS_VSCROLL);
        for (auto& value : options) add(h,value);
        SendMessage(h,CB_SETDROPPEDWIDTH,px(220),0);
        SendMessage(h,CB_LIMITTEXT,65535,0);
    } else {
        DWORD style=height>25 ? ES_MULTILINE|ES_AUTOVSCROLL|WS_VSCROLL : ES_AUTOHSCROLL;
        h=control(ui.panel,L"EDIT",L"",id,WS_TABSTOP|style,WS_EX_CLIENTEDGE);
        SendMessage(h,EM_SETLIMITTEXT,65535,0);
    }
    set(h,row.value(key));
    form.slots.push_back({h,x,span,form.y+19,combo ? 240 : height});
    HWND hint=nullptr;
    if (previewHeight) hint=caption(preview(key,row.value(key)),x,span,form.y+height+22,previewHeight);
    form.fields.push_back({h,key,combo,hint});
}
static void overview() {
    section(L"Identity");
    field(L"ID",L"Invention ID",0,5); field(L"NAME_TEXT",L"Table name (edits also set game name)",5,7); form.y+=54;
    field(L"AREA",L"Area",0,6,25,choices(L"AREA"));
    field(L"PRODUCTION STATUS",L"Production status",6,6,25,choices(L"PRODUCTION STATUS")); form.y+=62;
    section(L"Research and access");
    field(L"RP",L"RP cost",0,3); field(L"RES_CAP",L"Capacity",3,3);
    field(L"RES_PRICE",L"Price",6,3); field(L"PRIORITY",L"Priority",9,3); form.y+=54;
    const wchar_t* names[]={L"Human",L"Kariak",L"Darzok"};
    for (int i=0;i<3;++i) field(races[i],names[i],3*i,3,25,{L"",L"YES",L"AUTO"});
    field(L"PLAYERCANVIEW",L"Player view",9,3,25,choices(L"PLAYERCANVIEW")); form.y+=62;
    section(L"Production and upgrades");
    field(L"PROD COST",L"Cost",0,4); field(L"PROD POINT",L"Points",4,4); field(L"UPKEEP",L"Upkeep",8,4); form.y+=54;
    field(L"PRODUCTION_CATEGORY",L"Category",0,3); field(L"PRODUCTION_CATEGORY_AI",L"AI category",3,3);
    field(L"PRODBASENAME",L"Product base",6,6); form.y+=60;
    caption(L"Edit RP, capacity and price separately. Use Links for prerequisites and Text for in-game name and description keys.",0,12,form.y,55);
    form.y+=66;
}
static void links() {
    section(L"Prerequisites");
    Strings ids=choices(L"ID"); ids.insert(ids.begin(),L"");
    for (int i=0;i<4;++i) {
        auto key=requirements[i];
        field(key,i==0 ? L"Base requirement" : L"Requirement "+to_wstring(i),0,6,25,ids);
        HWND go=control(ui.panel,L"BUTTON",L"Go",Follow+i,WS_TABSTOP);
        form.slots.push_back({go,10,2,form.y+17,27});
        if (ui.catalog.rows[ui.current].fields.count(key)) {
            auto& b=form.fields.back();
            b.preview=caption(preview(key,text(b.h)),6,4,form.y+10,42);
        } else EnableWindow(go,FALSE);
        form.y+=56;
    }
    form.related=ui.catalog.dependents(ui.current);
    section(L"Required by  ("+to_wstring(form.related.size())+L")    /    Double-click to follow");
    HWND list=control(ui.panel,L"LISTBOX",L"",Related,WS_TABSTOP|LBS_NOTIFY|LBS_NOINTEGRALHEIGHT|WS_VSCROLL|WS_HSCROLL,WS_EX_CLIENTEDGE);
    for (int i : form.related) {
        auto& r=ui.catalog.rows[i];
        Text s=r.id()+L"    /    "+r.name()+L"    /    "+source(r);
        SendMessage(list,LB_ADDSTRING,0,LPARAM(s.c_str()));
    }
    if (!form.related.empty()) SendMessage(list,LB_SETHORIZONTALEXTENT,px(900),0);
    form.slots.push_back({list,0,12,form.y,194}); form.y+=210;
}
#include "modifiers.inc"
static void effects() {
    if (ui.catalog.rows[ui.current].fields.count(L"MODIFIER_VALUE")) {
        field(L"MODIFIER_VALUE",L"Modifiers    /    Drag here or double-click a row below",0,12,100);
        form.modifiers=form.fields.back().h;
        form.y+=128;
        modifierPicker();
    }
    section(L"Pods and icon");
    int n=0;
    for (auto key : {L"POD TYPE 1",L"POD TYPE 2",L"POD TYPE 3",L"POD TYPE 4",L"POD TYPE 5",L"ICONS"}) {
        if (!ui.catalog.rows[ui.current].fields.count(key)) continue;
        field(key,key,(n%2)*6,6,25,choices(key));
        if (++n%2==0) form.y+=56;
    }
    if (n%2) form.y+=56;
}
static void stats() {
    section(L"Table-specific values");
    auto& table=ui.catalog.tables[ui.catalog.rows[ui.current].table];
    int n=0;
    for (auto& key : table.columns) if (!key.empty() && pageFor(key)==3) {
        field(key,key,(n%2)*6,6);
        if (++n%2==0) form.y+=56;
    }
    if (n%2) form.y+=56;
    caption(L"These column names come from this table. Preserve units on values such as 5HP/sec.",0,12,form.y,50); form.y+=55;
}
static void gameText() {
    bool linked=ui.catalog.hasDictionary();
    caption(linked ? L"Custom text   /   InventionText.lng" : L"Edit invention text",0,8,form.y+3,22,true);
    HWND restore=control(ui.panel,L"BUTTON",L"Restore text",RestoreText,WS_TABSTOP);
    form.slots.push_back({restore,8,4,form.y,26});
    auto& base=ui.catalog.rows[ui.current].textBase;
    EnableWindow(restore,std::any_of(base.begin(),base.end(),[](auto& field){return !field.second.empty();}));
    form.y+=32;
    caption(linked ? L"Custom text is stored in InventionText.lng. Register the mod text table once per installation. Unregister it before deleting the file." :
        L"Original game text needs no setup. To customize an entry, replace a key below with plain text. Saving creates InventionText.lng and offers to enable it in the installed game folder.",0,12,form.y,68);
    form.y+=72;
    field(L"DESCRIPTION_TEXT",L"Table description (edits also set game description)",0,12,66); form.y+=94;
    if (ui.catalog.rows[ui.current].fields.count(L"REMARK")) { field(L"REMARK",L"Remark",0,12,55); form.y+=86; }
    section(L"In-game text    /    Local link or English preview below");
    field(L"SHORT_NAME",L"Short name",0,6,25,{},42);
    field(L"NAME",L"Name",6,6,25,{},42); form.y+=98;
    field(L"DESCRIPTION",L"Description",0,12,66,{},100); form.y+=200;
}
static void inspect() {
    ui.building=true;
    if (form.drag) ReleaseCapture();
    SendMessage(ui.panel,WM_SETREDRAW,FALSE,0);
    for (auto& s : form.slots) DestroyWindow(s.h);
    form=Inspector{};
    if (ui.current>=0) switch (TabCtrl_GetCurSel(ui.tabs)) {
    case 0: overview(); break;
    case 1: links(); break;
    case 2: effects(); break;
    case 3: stats(); break;
    case 4: gameText(); break;
    }
    layoutPanel();
    SendMessage(ui.panel,WM_SETREDRAW,TRUE,0);
    for (auto& b : form.fields) if (b.combo) SendMessage(b.h,CB_SETEDITSEL,0,MAKELPARAM(0,0));
    RedrawWindow(ui.panel,nullptr,nullptr,RDW_ALLCHILDREN|RDW_ERASE|RDW_INVALIDATE|RDW_FRAME);
    ui.building=false;
    updateBar();
}
static void fieldEvent(Binding& b,int event) {
    if (event==(b.combo ? CBN_SETFOCUS : EN_SETFOCUS)) { form.editing=nullptr; reveal(b.h); return; }
    Text value;
    if (b.combo && event==CBN_SELCHANGE) value=chosenText(b.h);
    else if (event==(b.combo ? CBN_EDITCHANGE : EN_CHANGE)) value=text(b.h);
    else return;
    ui.catalog.edit(ui.current,b.key,value,form.editing==b.h);
    form.editing=b.h;
    if (b.key==L"DESCRIPTION_TEXT") {
        ui.building=true;
        for (auto& other : form.fields) if (other.key==L"DESCRIPTION") {
            Text description=ui.catalog.rows[ui.current].value(other.key);
            set(other.h,description);
            set(other.preview,preview(other.key,description));
        }
        ui.building=false;
    }
    if (b.preview) set(b.preview,preview(b.key,value));
    auto it=std::find(ui.visible.begin(),ui.visible.end(),ui.current);
    if (it!=ui.visible.end()) updateRow(int(it-ui.visible.begin()),false);
    updateBar();
}
static LRESULT CALLBACK panelProc(HWND h,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR) {
    if (form.list && msg==WM_NOTIFY && reinterpret_cast<NMHDR*>(lp)->hwndFrom==form.list)
        return modifierNotify(reinterpret_cast<NMHDR*>(lp));
    if (form.drag && (msg==WM_MOUSEMOVE || msg==WM_LBUTTONUP)) {
        POINT p{short(LOWORD(lp)),short(HIWORD(lp))};
        ClientToScreen(h,&p);
        RECT box; GetWindowRect(form.modifiers,&box);
        bool inside=PtInRect(&box,p) && WindowFromPoint(p)==form.modifiers;
        SetCursor(LoadCursor(nullptr,inside ? IDC_HAND : IDC_NO));
        if (msg==WM_LBUTTONUP) {
            auto mod=form.drag;
            ReleaseCapture();
            if (inside) insertModifier(mod);
        }
        return 0;
    }
    if (msg==WM_CAPTURECHANGED || msg==WM_CANCELMODE) form.drag=nullptr;
    if (msg==WM_VSCROLL || msg==WM_MOUSEWHEEL) {
        SCROLLINFO si{sizeof(si),SIF_ALL,0,0,0,0,0}; GetScrollInfo(h,SB_VERT,&si);
        if (msg==WM_MOUSEWHEEL) form.scroll-=GET_WHEEL_DELTA_WPARAM(wp)*px(54)/WHEEL_DELTA;
        else switch (LOWORD(wp)) {
        case SB_PAGEDOWN: form.scroll+=si.nPage; break;
        case SB_PAGEUP: form.scroll-=si.nPage; break;
        case SB_LINEDOWN: form.scroll+=px(25); break;
        case SB_LINEUP: form.scroll-=px(25); break;
        case SB_THUMBTRACK: case SB_THUMBPOSITION: form.scroll=si.nTrackPos; break;
        }
        layoutPanel(); return 0;
    }
    if (msg==WM_CTLCOLORSTATIC) {
        HDC dc=HDC(wp);
        SetBkMode(dc,TRANSPARENT);
        SetTextColor(dc,HWND(lp)==form.legend ? amber : SendMessage(HWND(lp),WM_GETFONT,0,0)==LRESULT(ui.bold)?RGB(0,88,143):RGB(51,65,80));
        return LRESULT(GetStockObject(WHITE_BRUSH));
    }
    if (msg==WM_PAINT) {
        PAINTSTRUCT ps; HDC dc=BeginPaint(h,&ps);
        FillRect(dc,&ps.rcPaint,HBRUSH(GetStockObject(WHITE_BRUSH)));
        EndPaint(h,&ps); return 0;
    }
    if (msg==WM_COMMAND && !ui.building && ui.current>=0) {
        int id=LOWORD(wp), event=HIWORD(wp);
        if (id>=Field && id-Field<int(form.fields.size())) fieldEvent(form.fields[id-Field],event);
        else if (id==ModifierSearch && event==EN_CHANGE) filterModifiers();
        else if (id==ModifierAdd && event==BN_CLICKED) insertModifier(selectedModifier());
        else if (id==RestoreText && event==BN_CLICKED) {
            ui.catalog.restoreText(ui.current);
            visit(ui.current,false);
        }
        else if (id>=Follow && id<Follow+4 && event==BN_CLICKED) {
            auto targets=ui.catalog.find(ui.catalog.rows[ui.current].value(requirements[id-Follow]));
            if (targets.size()==1) visit(targets[0]);
            else message(targets.empty()?L"No matching invention ID.":L"More than one entry uses this ID. Search to choose a table.",MB_ICONINFORMATION);
        } else if (id==Related && event==LBN_DBLCLK) {
            int row=int(SendMessage(HWND(lp),LB_GETCURSEL,0,0));
            if (row>=0 && row<int(form.related.size())) visit(form.related[row]);
        }
        return 0;
    }
    return DefSubclassProc(h,msg,wp,lp);
}
