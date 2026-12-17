enum ModifierSource { Stock, OtherInf, Unused, Reserved };
struct Modifier { LPCWSTR name; ModifierSource source; LPCWSTR values; };
static constexpr Modifier registry[]={
#include "modifier_data.inc"
};
static_assert(std::size(registry)==272);
static constexpr COLORREF amber=RGB(144,74,0);

static const Modifier* modifierAt(int i) {
    return i>=0 && i<int(form.matches.size()) ? form.matches[i] : nullptr;
}
static const Modifier* selectedModifier() {
    return modifierAt(ListView_GetNextItem(form.list,-1,LVNI_SELECTED));
}
static void insertModifier(const Modifier* mod) {
    if (!mod || mod->source==Reserved || !form.modifiers) return;
    HWND edit=form.modifiers;
    Text raw=text(edit), name=mod->name;
    SetFocus(edit);
    // If the assignment exists, select just its value for replacement instead
    // of relying on the game's handling of duplicate modifiers.
    for (size_t start=0;start<raw.size();) {
        size_t end=raw.find(L';',start);
        if (end==Text::npos) end=raw.size();
        size_t eq=raw.find(L'=',start);
        if (eq<end && upper(trim(raw.substr(start,eq-start)))==name) {
            size_t value=eq+1;
            while (value<end && raw[value]==' ') ++value;
            while (end>value && raw[end-1]==' ') --end;
            SendMessage(edit,EM_SETSEL,value,end);
            SendMessage(edit,EM_SCROLLCARET,0,0);
            return;
        }
        start=end+1;
    }
    Text suffix;
    auto last=raw.find_last_not_of(L' ');
    if (last!=Text::npos) {
        if (raw[last]!=L';') suffix=L"; ";
        else if (last+1==raw.size()) suffix=L" ";
    }
    suffix+=name+L"=0";
    if (raw.size()+suffix.size()>size_t(SendMessage(edit,EM_GETLIMITTEXT,0,0))) {
        message(L"The modifier field is full."); return;
    }
    form.editing=nullptr;
    SendMessage(edit,EM_SETSEL,raw.size(),raw.size());
    SendMessage(edit,EM_REPLACESEL,TRUE,LPARAM(suffix.c_str()));
    auto end=raw.size()+suffix.size();
    SendMessage(edit,EM_SETSEL,end-1,end);
    SendMessage(edit,EM_SCROLLCARET,0,0);
}
static LRESULT modifierNotify(NMHDR* nm) {
    if (nm->code==NM_CUSTOMDRAW) {
        auto draw=reinterpret_cast<NMLVCUSTOMDRAW*>(nm);
        if (draw->nmcd.dwDrawStage==CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
        if (draw->nmcd.dwDrawStage==CDDS_ITEMPREPAINT) {
            auto mod=modifierAt(int(draw->nmcd.dwItemSpec));
            if (mod && mod->source==Reserved) draw->clrText=RGB(104,104,104);
            else if (mod && mod->source!=Stock) {
                draw->clrText=amber;
                draw->clrTextBk=RGB(255,244,220);
            }
        }
    } else if (nm->code==LVN_ITEMCHANGED) {
        auto mod=selectedModifier();
        EnableWindow(form.insert,mod && mod->source!=Reserved);
    } else if (nm->code==NM_DBLCLK || nm->code==LVN_BEGINDRAG) {
        auto mod=modifierAt(reinterpret_cast<NMLISTVIEW*>(nm)->iItem);
        if (nm->code==NM_DBLCLK) insertModifier(mod);
        else if (mod && mod->source!=Reserved) {
            form.drag=mod;
            SetCapture(ui.panel);
        }
    }
    return CDRF_DODEFAULT;
}
static void filterModifiers() {
    HWND list=form.list;
    Text query=upper(trim(text(form.search)));
    std::replace(query.begin(),query.end(),L' ',L'_');
    SendMessage(list,WM_SETREDRAW,FALSE,0);
    ListView_DeleteAllItems(list);
    form.matches.clear();
    int selected=0;
    for (auto& mod : registry) {
        Text name=mod.name;
        if (name.find(query)==Text::npos) continue;
        int pos=int(form.matches.size());
        if (name==query) selected=pos;
        form.matches.push_back(&mod);
        cell(list,pos,0,name,true);
        cell(list,pos,1,mod.source==Stock ? mod.values : mod.source==Reserved ? L"Reserved" :
             mod.source==OtherInf ? L"Untested (INF)" : L"Untested");
    }
    Text header=L"Modifier ("+to_wstring(form.matches.size())+L")";
    LVCOLUMN col{}; col.mask=LVCF_TEXT; col.pszText=header.data();
    ListView_SetColumn(list,0,&col);
    SendMessage(list,WM_SETREDRAW,TRUE,0);
    layoutPanel();
    if (!form.matches.empty()) highlight(list,selected);
    else EnableWindow(form.insert,FALSE);
    InvalidateRect(list,nullptr,TRUE);
}
static void modifierPicker() {
    form.search=control(ui.panel,L"EDIT",L"",ModifierSearch,WS_TABSTOP|ES_AUTOHSCROLL,WS_EX_CLIENTEDGE);
    SendMessage(form.search,EM_SETCUEBANNER,TRUE,LPARAM(L"Find a modifier..."));
    form.insert=control(ui.panel,L"BUTTON",L"Add",ModifierAdd,WS_TABSTOP);
    form.slots.push_back({form.search,0,9,form.y,25});
    form.slots.push_back({form.insert,9,3,form.y,26});
    form.y+=32;
    form.legend=caption(L"Amber: untested in inventions. INF: used elsewhere. Gray: reserved.",0,12,form.y,36);
    form.y+=37;
    form.list=control(ui.panel,WC_LISTVIEW,L"",ModifierList,WS_TABSTOP|LVS_REPORT|LVS_SINGLESEL|LVS_SHOWSELALWAYS|LVS_NOSORTHEADER,WS_EX_CLIENTEDGE);
    ListView_SetExtendedListViewStyle(form.list,LVS_EX_FULLROWSELECT|LVS_EX_DOUBLEBUFFER|LVS_EX_LABELTIP);
    column(form.list,0,L"Modifier",px(245)); column(form.list,1,L"Stock values / status",px(150));
    form.slots.push_back({form.list,0,12,form.y,164});
    form.y+=176;
    filterModifiers();
}
