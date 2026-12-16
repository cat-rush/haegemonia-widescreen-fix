#include "catalog.hpp"
#include <windows.h>
#include <commctrl.h>
#include <shobjidl.h>
#include <shellapi.h>
#include <algorithm>
#include <set>
#include <sstream>

namespace inv {
using std::to_wstring;
using Strings = std::vector<Text>;
constexpr auto title = L"Haegemonia Invention Editor";
enum Command {
    Open=10, Reload, Save, Export, Undo, Redo, Changes, Validate, Back, Duplicate, Delete,
    Search, Clear, Tables, Race, Status, Changed, Entries, Tabs, Panel, Related, NewInvention,
    ModifierSearch, ModifierList, ModifierAdd, RestoreText, BackupNotice, GameText, TextStatus, TextDivider,
    ChangesDivider, UndoDivider, NewDivider, Follow=50, Field=1000
};
struct Button { int cmd; const wchar_t* name; int width; int dividerBefore=0; };
constexpr Button toolbar[] = {
    {Open,L"Open folder...",92},{Reload,L"Reload",58},{Save,L"Save changes...",101},{Export,L"Export copy...",94},
    {Changes,L"Changes",66,ChangesDivider},{Validate,L"Validate",63},
    {Undo,L"Undo",51,UndoDivider},{Redo,L"Redo",50},{Back,L"Back",47},
    {NewInvention,L"New invention...",116,NewDivider},
    {GameText,L"Register mod text table",170,TextDivider}
};
struct Editor {
    HINSTANCE instance{};
    HWND window{}, search{}, tables{}, race{}, status{}, changed{}, list{}, count{}, heading{}, location{}, tabs{}, panel{}, bar{};
    HFONT font{}, bold{}, large{};
    int dpi=96, current=-1, sort=-1;
    bool descending=false, building=false;
    COLORREF textColor{};
    fs::path textFolder;
    Catalog catalog;
    std::vector<int> visible, history;
} ui;
static int px(int n) { return MulDiv(n,ui.dpi,96); }
static HWND item(int id) { return GetDlgItem(ui.window,id); }
static int choice(HWND combo) { return int(SendMessage(combo,CB_GETCURSEL,0,0)); }
static Text chosenText(HWND combo) {
    int pos=choice(combo);
    if (pos<0) return {};
    Text s(SendMessage(combo,CB_GETLBTEXTLEN,pos,0)+1,0);
    s.resize(SendMessage(combo,CB_GETLBTEXT,pos,LPARAM(s.data())));
    return s;
}
static void select(HWND combo,int pos=0) { SendMessage(combo,CB_SETCURSEL,pos,0); }
static void add(HWND combo,const Text& text) { SendMessage(combo,CB_ADDSTRING,0,LPARAM(text.c_str())); }
static Text text(HWND h) {
    Text value(GetWindowTextLength(h)+1,0);
    value.resize(GetWindowText(h,value.data(),int(value.size())));
    return value;
}
static void set(HWND h,const Text& s) { SetWindowText(h,s.c_str()); }
static void place(HWND h,int x,int y,int width,int height) { MoveWindow(h,x,y,std::max(1,width),height,TRUE); }
static HWND control(HWND parent,LPCWSTR cls,const Text& caption,int id,DWORD style=0,DWORD ex=0,HFONT font=nullptr) {
    HWND h=CreateWindowEx(ex,cls,caption.c_str(),WS_CHILD|WS_VISIBLE|style,0,0,1,1,parent,HMENU(INT_PTR(id)),ui.instance,nullptr);
    SendMessage(h,WM_SETFONT,WPARAM(font ? font : ui.font),FALSE);
    return h;
}
static HWND label(HFONT font=nullptr) { return control(ui.window,L"STATIC",L"",-1,SS_NOPREFIX|SS_ENDELLIPSIS,0,font); }
static HWND button(int id,LPCWSTR name) { return control(ui.window,L"BUTTON",name,id,WS_TABSTOP|BS_PUSHBUTTON); }
static HWND combo(int id) { return control(ui.window,L"COMBOBOX",L"",id,WS_TABSTOP|CBS_DROPDOWNLIST|WS_VSCROLL); }
static void column(HWND list,int index,LPCWSTR name,int width) {
    LVCOLUMN col{};
    col.mask=LVCF_TEXT|LVCF_WIDTH;
    col.pszText=const_cast<wchar_t*>(name); col.cx=width;
    ListView_InsertColumn(list,index,&col);
}
static void cell(HWND list,int line,int col,const Text& value,bool insert=false) {
    if (insert) {
        LVITEM entry{};
        entry.mask=LVIF_TEXT; entry.iItem=line; entry.pszText=const_cast<wchar_t*>(value.c_str());
        ListView_InsertItem(list,&entry);
    } else ListView_SetItemText(list,line,col,const_cast<wchar_t*>(value.c_str()));
}
static void highlight(HWND list,int line) {
    int flags=LVIS_SELECTED|LVIS_FOCUSED;
    ListView_SetItemState(list,line,flags,flags);
    ListView_EnsureVisible(list,line,FALSE);
}
static void message(const Text& msg,UINT type=MB_ICONERROR) { MessageBox(ui.window,msg.c_str(),title,type); }
static Text source(const Entry& row) {
    return ui.catalog.tables[row.table].path.filename().wstring()+(row.added ? L"    /    New entry" : L"    /    Line "+to_wstring(row.line+1));
}
static Text unsaved(int count) {
    return count==1 ? L"1 unsaved entry" : to_wstring(count)+L" unsaved entries";
}
static Strings choices(const Text& key) {
    std::set<Text> values;
    for (auto& r : ui.catalog.rows) if (!r.removed && !r.value(key).empty()) values.insert(r.value(key));
    return Strings(values.begin(),values.end());
}
static void updateBar();
static void updateRow(int pos,bool insert);
static void visit(int index,bool remember=true,const Text& key={});
static void refresh(int prefer=-1);
static void action(int command);

#include "inspector.inc"
#include "review.inc"

static void updateBar() {
    auto& c=ui.catalog;
    int changes=c.changedCount(), total=0;
    for (auto& r : c.rows) if (!r.removed) ++total;
    set(ui.count,to_wstring(ui.visible.size())+L" of "+to_wstring(total)+L" inventions    /    "+to_wstring(c.tables.size())+L" tables");
    set(ui.window,(changes ? L"* " : Text())+title+(c.folder.empty()? L"" : L"   -   "+c.folder.wstring()));
    set(ui.bar,changes ? unsaved(changes)+L"    /    Ctrl+S to review and save    /    Ctrl+Z to undo" :
        (c.folder.empty() ? L"Open the game folder or drop the Inventions folder here." : L"Ctrl+N   New invention       Ctrl+F   Search       Ctrl+D   Duplicate       F7   Validate       Alt+Left   Back"));
    EnableWindow(item(NewInvention),!c.tables.empty());
    EnableWindow(item(Save),changes>0);
    EnableWindow(item(Changes),changes>0);
    EnableWindow(item(Undo),!c.undo.empty());
    EnableWindow(item(Redo),!c.redo.empty());
    EnableWindow(item(Back),!ui.history.empty());
    EnableWindow(item(Export),total>0);
    EnableWindow(item(Reload),!c.folder.empty());
    EnableWindow(item(Validate),!c.folder.empty());
    bool selected=ui.current>=0;
    EnableWindow(item(Duplicate),selected);
    EnableWindow(item(Delete),selected);
    EnableWindow(ui.tabs,selected);
    if (selected) {
        auto& r=c.rows[ui.current];
        set(ui.heading,(c.modified(r)? L"* " : Text())+r.name());
        set(ui.location,source(r)+L"    /    "+r.id());
    } else {
        set(ui.heading,c.folder.empty()?L"Open a folder to start":L"No matching inventions");
        set(ui.location,c.folder.empty()?L"Choose Game_Inf\\Inventions or the game directory.":L"Try clearing the filters.");
    }
}

constexpr LPCWSTR listNames[]={L"Invention",L"ID",L"RP",L"Cost",L"Production status",L"Table"};
static Text listValue(const Entry& row,int col) {
    switch (col) {
    case 0: return row.name();
    case 1: return row.id();
    case 2: return row.value(L"RP");
    case 3: return row.value(L"PROD COST");
    case 4: return row.value(L"PRODUCTION STATUS");
    default: return ui.catalog.tables[row.table].path.stem().wstring();
    }
}
static void updateRow(int pos,bool insert) {
    auto& r=ui.catalog.rows[ui.visible[pos]];
    for (int col=0;col<int(std::size(listNames));++col) {
        Text value=listValue(r,col);
        if (col==0 && ui.catalog.modified(r)) value=L"* "+value;
        cell(ui.list,pos,col,value,insert && col==0);
    }
}
static void refresh(int prefer) {
    ui.building=true;
    auto& c=ui.catalog;
    int table=choice(ui.tables)-1, race=choice(ui.race)-1;
    Text status=choice(ui.status)>0 ? upper(chosenText(ui.status)) : Text();
    bool edited=SendMessage(ui.changed,BM_GETCHECK,0,0)==BST_CHECKED;
    Strings terms;
    std::wistringstream query(upper(text(ui.search)));
    for (Text word; query>>word;) terms.push_back(word);
    ui.visible.clear();
    for (int i=0;i<int(c.rows.size());++i) {
        auto& r=c.rows[i];
        if (r.removed || (table>=0 && r.table!=table) || (race>=0 && r.value(races[race]).empty()) ||
            (!status.empty() && upper(r.value(L"PRODUCTION STATUS"))!=status) || (edited && !c.modified(r))) continue;
        if (!terms.empty()) {
            Text haystack=c.tables[r.table].path.stem().wstring()+L" "+c.lookup(r.value(L"NAME"))+L" "+c.lookup(r.value(L"DESCRIPTION"));
            for (auto& p : r.fields) if (!p.second.empty()) haystack+=L" "+p.second;
            haystack=upper(std::move(haystack));
            if (!std::all_of(terms.begin(),terms.end(),[&](auto& word){return haystack.find(word)!=Text::npos;})) continue;
        }
        ui.visible.push_back(i);
    }
    if (ui.sort>=0) std::stable_sort(ui.visible.begin(),ui.visible.end(),[&](int a,int b){
        if (ui.descending) std::swap(a,b);
        Text left=listValue(c.rows[a],ui.sort), right=listValue(c.rows[b],ui.sort);
        if (ui.sort==2 || ui.sort==3) {
            double x=_wtof(left.c_str()),y=_wtof(right.c_str());
            if (x!=y) return x<y;
        }
        return upper(left)<upper(right);
    });
    SendMessage(ui.list,WM_SETREDRAW,FALSE,0);
    ListView_DeleteAllItems(ui.list);
    int index=0;
    for (int pos=0;pos<int(ui.visible.size());++pos) {
        if (ui.visible[pos]==prefer) index=pos;
        updateRow(pos,true);
    }
    ui.current=ui.visible.empty() ? -1 : ui.visible[index];
    if (ui.current>=0) highlight(ui.list,index);
    SendMessage(ui.list,WM_SETREDRAW,TRUE,0);
    InvalidateRect(ui.list,nullptr,TRUE);
    ui.building=false;
    inspect();
}
static void resetFilters() {
    ui.building=true;
    set(ui.search,L"");
    select(ui.tables); select(ui.race); select(ui.status);
    SendMessage(ui.changed,BM_SETCHECK,BST_UNCHECKED,0);
    ui.building=false;
}
static void visit(int index,bool remember,const Text& key) {
    if (index<0 || index>=int(ui.catalog.rows.size()) || ui.catalog.rows[index].removed) return;
    if (remember && ui.current>=0 && index!=ui.current) ui.history.push_back(ui.current);
    if (!key.empty()) TabCtrl_SetCurSel(ui.tabs,pageFor(key));
    if (std::find(ui.visible.begin(),ui.visible.end(),index)==ui.visible.end()) resetFilters();
    SetFocus(ui.list);
    refresh(index);
    if (ui.current!=index) { resetFilters(); refresh(index); }
    if (!key.empty()) focusField(key);
}
static fs::path chooseFolder(LPCWSTR caption) {
    IFileOpenDialog* picker=nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&picker))))
        throw Text(L"Cannot open the Windows folder picker.");
    picker->SetOptions(FOS_PICKFOLDERS|FOS_FORCEFILESYSTEM|FOS_PATHMUSTEXIST);
    picker->SetTitle(caption);
    fs::path path;
    IShellItem* result=nullptr;
    if (SUCCEEDED(picker->Show(ui.window)) && SUCCEEDED(picker->GetResult(&result))) {
        PWSTR name=nullptr;
        if (SUCCEEDED(result->GetDisplayName(SIGDN_FILESYSPATH,&name))) { path=name; CoTaskMemFree(name); }
        result->Release();
    }
    picker->Release();
    return path;
}
// Registration belongs to the installed manifest, not to the selected row or
// its unsaved edits. Read it on open, save and activation, not per keystroke.
static void refreshRegistration() {
    constexpr COLORREF green=RGB(15,116,54), red=RGB(172,38,34), neutral=RGB(85,91,99);
    auto show=[](bool registered,bool active,LPCWSTR status,COLORREF color) {
        ui.textColor=color;
        set(item(GameText),registered ? L"Unregister mod text table" : L"Register mod text table");
        EnableWindow(item(GameText),active);
        set(item(TextStatus),status);
    };
    try {
        if (!manifestAvailable(ui.textFolder)) {
            bool choose=ui.catalog.folder.empty() || ui.catalog.hasDictionary();
            show(false,choose,choose ? L"Select game" : L"No mod text",neutral);
        } else if (textEnabled(ui.textFolder)) {
            bool present=fs::is_regular_file(ui.textFolder/textFile);
            show(true,true,present ? L"Registered" : L"File missing",present ? green : red);
        } else if (fs::is_regular_file(ui.textFolder/textFile) &&
                   (ui.textFolder!=ui.catalog.folder || ui.catalog.hasDictionary())) {
            show(false,true,L"Not registered",red);
        } else {
            show(false,false,L"No mod text",neutral);
        }
    } catch (const Text&) {
        show(false,false,L"Unreadable",red);
    } catch (const fs::filesystem_error&) {
        show(false,false,L"Unavailable",red);
    }
}
static void gameTextLink(bool afterSave) {
    fs::path folder=afterSave ? ui.catalog.folder : ui.textFolder;
    if (!manifestAvailable(folder)) {
        if (afterSave) return;
        folder=chooseFolder(L"Select the installed Game_Inf\\Inventions folder");
        if (folder.empty()) return;
        if (fs::is_directory(folder/L"Game_Inf/Inventions")) folder/=L"Game_Inf/Inventions";
        if (!manifestAvailable(folder)) throw Text(L"Could not find Game_Inf\\GameText\\GameTexts.inf beside the Inventions folder.");
        ui.textFolder=folder;
        refreshRegistration();
    }
    bool enabled=textEnabled(folder);
    if (enabled && afterSave) return;
    if (!enabled && !fs::is_regular_file(folder/textFile)) { refreshRegistration(); return; }
    Text prompt=enabled ? L"Unregister the mod text table from GameTexts.inf?\n\nRestore the original Inventions folder before playing without the link." :
        L"Register the mod text table (InventionText.lng)?\n\nThe editor will back up GameTexts.inf and add the dictionary to every language. Original language files stay intact.\n\nUnregister the table before removing the mod folder.";
    prompt+=L"\n\n"+folder.wstring();
    if (MessageBox(ui.window,prompt.c_str(),L"Vanilla game text",MB_ICONQUESTION|MB_YESNO|MB_DEFBUTTON2)!=IDYES) return;
    setTextEnabled(folder,!enabled);
    refreshRegistration();
    message(enabled ? L"Link removed. You can now restore your original Inventions folder." :
        L"InventionText.lng is registered. Restart the game to load the text.",MB_ICONINFORMATION);
}
static bool save(bool copy) {
    auto& c=ui.catalog;
    if (c.folder.empty() || (!copy && !c.changedCount())) return true;
    fs::path dest;
    if (copy) {
        dest=chooseFolder(L"Choose an empty folder for the invention tables");
        if (dest.empty()) return false;
    }
    if (!review(copy ? Export : Save,dest)) return false;
    Text id;
    int table=-1;
    if (ui.current>=0) { id=c.rows[ui.current].id(); table=c.rows[ui.current].table; }
    c.save(dest);
    if (copy) {
        auto dictionary=c.renderText();
        Text info=L"Exported "+to_wstring(c.tables.size())+L" tables"+(dictionary.empty() ? L"" : L" and InventionText.lng")+L" to:\n"+dest.wstring();
        if (dictionary.find(L"[NXI_")!=Text::npos) info+=L"\n\nShare the whole folder. After copying it to Game_Inf\\Inventions, click Register mod text table once per installation. No DLL is needed.";
        message(info,MB_ICONINFORMATION);
    }
    else {
        int index=-1;
        for (int i : c.find(id)) if (c.rows[i].table==table) { index=i; break; }
        ui.history.clear();
        SendMessage(ui.changed,BM_SETCHECK,BST_UNCHECKED,0);
        refresh(index);
        refreshRegistration();
        set(ui.bar,L"Changes saved and verified.    /    "+c.folder.wstring());
        if (c.hasDictionary()) gameTextLink(true);
    }
    return true;
}
static bool canLeave() {
    if (!ui.catalog.changedCount()) return true;
    int answer=MessageBox(ui.window,L"Save your invention changes first?",title,MB_YESNOCANCEL|MB_ICONQUESTION);
    return answer==IDNO || (answer==IDYES && save(false));
}
static void load(fs::path path) {
    if (path.empty() || !canLeave()) return;
    Catalog next=Catalog::load(path);
    int filter=0;
    if (fs::is_regular_file(path) && upper(path.filename().wstring())!=upper(textFile) && upper(path.filename().wstring())!=upper(legacyFile)) {
        for (int i=0;i<int(next.tables.size());++i)
            if (upper(next.tables[i].path.filename().wstring())==upper(path.filename().wstring())) filter=i+1;
        if (!filter) throw Text(L"This file does not contain an invention table.");
    }
    ui.catalog=std::move(next);
    ui.textFolder=ui.catalog.folder;
    refreshRegistration();
    ui.history.clear();
    ui.current=-1; ui.sort=-1;
    SendMessage(ui.tables,CB_RESETCONTENT,0,0);
    add(ui.tables,L"All tables");
    for (auto& t : ui.catalog.tables) add(ui.tables,t.path.stem().wstring());
    SendMessage(ui.status,CB_RESETCONTENT,0,0);
    add(ui.status,L"All statuses");
    std::set<Text> seen;
    for (auto& value : choices(L"PRODUCTION STATUS")) if (seen.insert(upper(value)).second) add(ui.status,value);
    resetFilters(); select(ui.tables,filter);
    refresh();
    SetFocus(ui.list);
}
static INT_PTR CALLBACK newProc(HWND dialog,UINT msg,WPARAM wp,LPARAM) {
    auto& c=ui.catalog;
    HWND tables=GetDlgItem(dialog,201), id=GetDlgItem(dialog,202), name=GetDlgItem(dialog,203);
    if (msg==WM_INITDIALOG) {
        for (auto& t : c.tables) add(tables,t.path.filename().wstring());
        select(tables,ui.current>=0 ? c.rows[ui.current].table : std::max(0,choice(ui.tables)-1));
        set(id,c.uniqueId(L"New_invention")); set(name,L"New invention");
        SetFocus(id); SendMessage(id,EM_SETSEL,0,-1);
        return FALSE;
    }
    if (msg==WM_COMMAND && HIWORD(wp)==EN_CHANGE) set(GetDlgItem(dialog,204),L"");
    if (msg==WM_COMMAND && LOWORD(wp)==IDOK) {
        try {
            int index=c.create(choice(tables),trim(text(id)),trim(text(name)));
            EndDialog(dialog,index+1);
        } catch (const Text& error) {
            set(GetDlgItem(dialog,204),error);
            SetFocus(trim(text(name)).empty() ? name : id);
        }
        return TRUE;
    }
    if (msg==WM_CLOSE || (msg==WM_COMMAND && LOWORD(wp)==IDCANCEL)) { EndDialog(dialog,0); return TRUE; }
    return FALSE;
}
static void action(int command) {
    auto& c=ui.catalog;
    int index=ui.current;
    switch (command) {
    case Open: load(chooseFolder(L"Open Game_Inf\\Inventions or the game folder")); break;
    case GameText: gameTextLink(false); break;
    case NewInvention: {
        if (c.tables.empty()) break;
        auto result=DialogBox(ui.instance,MAKEINTRESOURCE(200),ui.window,newProc);
        if (result<0) throw Text(L"Cannot open the New invention window.");
        if (result>0) visit(int(result)-1,true,L"RP");
        break;
    }
    case Reload: load(c.folder); break;
    case Save: case Export: save(command==Export); break;
    case Changes: case Validate: review(command,{}); break;
    case Clear: resetFilters(); refresh(index); SetFocus(ui.search); break;
    case Search: SetFocus(ui.search); SendMessage(ui.search,EM_SETSEL,0,-1); break;
    case Duplicate: if (index>=0) visit(c.duplicate(index),true,L"ID"); break;
    case Delete:
        if (index>=0) {
            Text prompt=L"Delete "+c.rows[index].id()+L" from "+source(c.rows[index])+L"?\n\nDirect dependents: "+to_wstring(c.dependents(index).size())+
                L". Scripts and other references will not be updated. You can undo before saving.";
            if (MessageBox(ui.window,prompt.c_str(),title,MB_YESNO|MB_DEFBUTTON2|MB_ICONQUESTION)==IDYES) {
                c.remove(index); refresh();
            }
        }
        break;
    case Back:
        while (!ui.history.empty()) {
            int i=ui.history.back(); ui.history.pop_back();
            if (!c.rows[i].removed) { visit(i,false); break; }
        }
        updateBar(); break;
    case Undo: case Redo: {
        bool forward=command==Redo;
        auto& history=forward ? c.redo : c.undo;
        if (history.empty()) break;
        Text key=history.back().key;
        int i=c.step(forward);
        if (c.rows[i].removed) refresh(); else visit(i,false,key);
        break;
    }
    }
}

static void layout() {
    RECT rc; GetClientRect(ui.window,&rc);
    int w=rc.right,h=rc.bottom,margin=px(12),gap=px(6),x=margin;
    int toolGap=px(4), dividerSpace=px(12), statusWidth=px(98);
    int toolbarWidth=2*margin+toolGap+statusWidth;
    for (auto& b : toolbar) toolbarWidth+=px(b.width)+toolGap+(b.dividerBefore ? dividerSpace : 0);
    int offset=0;
    for (auto& b : toolbar) {
        if (b.dividerBefore) {
            HWND divider=item(b.dividerBefore);
            bool wrap=b.cmd==Undo && w<toolbarWidth;
            ShowWindow(divider,wrap ? SW_HIDE : SW_SHOWNA);
            if (wrap) { offset=px(34); x=margin; }
            else {
                place(divider,x+(dividerSpace-toolGap)/2,px(11)+offset,px(2),px(25));
                x+=dividerSpace;
            }
        }
        place(item(b.cmd),x,px(9)+offset,px(b.width),px(29)); x+=px(b.width)+toolGap;
    }
    place(item(TextStatus),x+toolGap,px(9)+offset,statusWidth,px(29));
    int right=std::max(px(410),w*47/100), left=w-right-3*margin;
    x=left+2*margin;
    place(ui.search,margin,px(50)+offset,left-px(166),px(26));
    place(ui.changed,margin+left-px(158),px(51)+offset,px(97),px(24));
    place(item(Clear),margin+left-px(59),px(49)+offset,px(59),px(27));
    int tw=(left-px(100))*55/100;
    place(ui.tables,margin,px(83)+offset,tw,px(420));
    place(ui.race,margin+tw+gap,px(83)+offset,px(88),px(180));
    place(ui.status,margin+tw+px(88)+2*gap,px(83)+offset,left-tw-px(88)-2*gap,px(300));
    place(ui.count,margin,px(114)+offset,left,px(21));
    place(ui.list,margin,px(136)+offset,left,h-px(197)-offset);
    // Use spare width for long invention names. Leave the file column available
    // by horizontal scrolling when the first five columns fill the viewport.
    int nameWidth=left-GetSystemMetrics(SM_CXVSCROLL);
    for (int i=1;i<=4;++i) nameWidth-=ListView_GetColumnWidth(ui.list,i);
    ListView_SetColumnWidth(ui.list,0,std::clamp(nameWidth,px(170),px(260)));
    place(ui.heading,x,px(48)+offset,right-px(170),px(29));
    place(item(Duplicate),x+right-px(161),px(47)+offset,px(91),px(28));
    place(item(Delete),x+right-px(66),px(47)+offset,px(66),px(28));
    place(ui.location,x,px(80)+offset,right,px(23));
    place(ui.tabs,x,px(108)+offset,right,h-px(169)-offset);
    RECT area{0,0,right,h-px(169)-offset};
    TabCtrl_AdjustRect(ui.tabs,FALSE,&area);
    place(ui.panel,x+area.left,px(108)+offset+area.top,area.right-area.left,area.bottom-area.top);
    place(item(BackupNotice),margin,h-px(51),w-2*margin,px(22));
    place(ui.bar,margin,h-px(27),w-2*margin,px(21));
    layoutPanel();
    // Repaint the inspector after moving it between one- and two-row layouts.
    RedrawWindow(ui.window,nullptr,nullptr,RDW_INVALIDATE|RDW_ERASE|RDW_ALLCHILDREN);
}
static void createControls() {
    HDC dc=GetDC(ui.window); ui.dpi=GetDeviceCaps(dc,LOGPIXELSY); ReleaseDC(ui.window,dc);
    NONCLIENTMETRICS m{}; m.cbSize=sizeof(m);
    SystemParametersInfo(SPI_GETNONCLIENTMETRICS,sizeof(m),&m,0);
    auto f=m.lfMessageFont;
    ui.font=CreateFontIndirect(&f);
    f.lfWeight=FW_SEMIBOLD; ui.bold=CreateFontIndirect(&f);
    f.lfHeight=-px(20); ui.large=CreateFontIndirect(&f);
    for (auto& b : toolbar) {
        if (b.dividerBefore) control(ui.window,L"STATIC",L"",b.dividerBefore,SS_ETCHEDVERT);
        button(b.cmd,b.name);
    }
    control(ui.window,L"STATIC",L"",TextStatus,SS_CENTERIMAGE|SS_NOPREFIX,0,ui.bold);
    refreshRegistration();
    ui.search=control(ui.window,L"EDIT",L"",Search,WS_TABSTOP|ES_AUTOHSCROLL,WS_EX_CLIENTEDGE);
    SendMessage(ui.search,EM_SETCUEBANNER,TRUE,LPARAM(L"Search names, IDs, effects or text  (Ctrl+F)"));
    ui.changed=control(ui.window,L"BUTTON",L"Edited only",Changed,BS_AUTOCHECKBOX|WS_TABSTOP);
    button(Clear,L"Clear");
    ui.tables=combo(Tables); ui.race=combo(Race); ui.status=combo(Status);
    SendMessage(ui.tables,CB_SETDROPPEDWIDTH,px(405),0);
    SendMessage(ui.status,CB_SETDROPPEDWIDTH,px(185),0);
    for (auto s : {L"All races",L"Human",L"Kariak",L"Darzok"}) add(ui.race,s);
    select(ui.race);
    ui.count=label(ui.bold);
    ui.list=control(ui.window,WC_LISTVIEW,L"",Entries,WS_TABSTOP|LVS_REPORT|LVS_SINGLESEL|LVS_SHOWSELALWAYS,WS_EX_CLIENTEDGE);
    ListView_SetExtendedListViewStyle(ui.list,LVS_EX_FULLROWSELECT|LVS_EX_DOUBLEBUFFER|LVS_EX_LABELTIP);
    int widths[]={173,125,47,54,137,330};
    for (int i=0;i<int(std::size(widths));++i) column(ui.list,i,listNames[i],px(widths[i]));
    ui.heading=label(ui.large); ui.location=label();
    button(Duplicate,L"Duplicate"); button(Delete,L"Delete");
    ui.tabs=control(ui.window,WC_TABCONTROL,L"",Tabs,WS_TABSTOP|WS_CLIPSIBLINGS|TCS_MULTILINE);
    for (auto name : {L"Overview",L"Links",L"Effects",L"Stats",L"Text"}) {
        TCITEM tab{}; tab.mask=TCIF_TEXT; tab.pszText=const_cast<wchar_t*>(name);
        TabCtrl_InsertItem(ui.tabs,TabCtrl_GetItemCount(ui.tabs),&tab);
    }
    ui.panel=control(ui.window,L"STATIC",L"",Panel,WS_VSCROLL|WS_CLIPCHILDREN|WS_CLIPSIBLINGS,WS_EX_CONTROLPARENT);
    SetWindowSubclass(ui.panel,panelProc,1,0);
    SetWindowPos(ui.panel,HWND_TOP,0,0,0,0,SWP_NOSIZE|SWP_NOMOVE|SWP_NOACTIVATE);
    control(ui.window,L"STATIC",L"Back up the original Inventions folder before editing. Use Export copy to save changes in a separate folder.",
            BackupNotice,SS_NOPREFIX,0,ui.bold);
    ui.bar=label();
    DragAcceptFiles(ui.window,TRUE);
    layout(); updateBar();
}
static LRESULT CALLBACK proc(HWND window,UINT msg,WPARAM wp,LPARAM lp) try {
    switch (msg) {
    case WM_CREATE: ui.window=window; createControls(); return 0;
    case WM_GETMINMAXINFO: reinterpret_cast<MINMAXINFO*>(lp)->ptMinTrackSize={px(875),px(530)}; return 0;
    case WM_SIZE: if (ui.bar && wp!=SIZE_MINIMIZED) layout(); return 0;
    case WM_ACTIVATE: if (ui.bar && LOWORD(wp)!=WA_INACTIVE) refreshRegistration(); break;
    case WM_CTLCOLORSTATIC:
        if (HWND(lp)==item(BackupNotice) || HWND(lp)==item(TextStatus)) {
            SetTextColor(HDC(wp),HWND(lp)==item(TextStatus) ? ui.textColor : amber);
            SetBkColor(HDC(wp),GetSysColor(COLOR_BTNFACE));
            return LRESULT(GetSysColorBrush(COLOR_BTNFACE));
        }
        break;
    case WM_COMMAND: {
        if (ui.building) break;
        int cmd=LOWORD(wp), event=HIWORD(wp);
        if ((cmd==Search && event==EN_CHANGE) || (cmd==Changed && event==BN_CLICKED) ||
            ((cmd==Tables || cmd==Race || cmd==Status) && event==CBN_SELCHANGE)) refresh(ui.current);
        else if (event==BN_CLICKED && cmd!=Search) action(cmd);
        return 0;
    }
    case WM_NOTIFY: {
        auto nm=reinterpret_cast<NMHDR*>(lp);
        if (ui.building) break;
        if (nm->hwndFrom==ui.tabs && nm->code==TCN_SELCHANGE) inspect();
        if (nm->hwndFrom!=ui.list) break;
        auto lv=reinterpret_cast<NMLISTVIEW*>(lp);
        if (nm->code==LVN_ITEMCHANGED && (lv->uNewState&LVIS_SELECTED) && !(lv->uOldState&LVIS_SELECTED) &&
            lv->iItem>=0 && lv->iItem<int(ui.visible.size())) {
            ui.current=ui.visible[lv->iItem]; inspect();
        } else if (nm->code==LVN_COLUMNCLICK) {
            ui.descending=(ui.sort==lv->iSubItem && !ui.descending); ui.sort=lv->iSubItem; refresh(ui.current);
        } else if (nm->code==NM_DBLCLK) focusField(L"RP");
        else if (nm->code==NM_CUSTOMDRAW) {
            auto draw=reinterpret_cast<NMLVCUSTOMDRAW*>(lp);
            if (draw->nmcd.dwDrawStage==CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
            if (draw->nmcd.dwDrawStage==CDDS_ITEMPREPAINT && draw->nmcd.dwItemSpec<ui.visible.size()) {
                if (ui.catalog.modified(ui.catalog.rows[ui.visible[draw->nmcd.dwItemSpec]])) draw->clrText=RGB(0,98,155);
                else if (draw->nmcd.dwItemSpec%2) draw->clrTextBk=RGB(246,248,251);
            }
            return CDRF_DODEFAULT;
        }
        break;
    }
    case WM_DROPFILES: {
        HDROP drop=HDROP(wp); wchar_t file[32768]{};
        DragQueryFile(drop,0,file,32768); DragFinish(drop); load(file); return 0;
    }
    case WM_CLOSE: if (canLeave()) DestroyWindow(window); return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProc(window,msg,wp,lp);
} catch (const Text& e) { message(e); return 0; }
  catch (const std::exception& e) { message(fs::path(e.what()).wstring()); return 0; }

static bool shortcut(MSG& msg) {
    if (msg.message==WM_MOUSEWHEEL) {
        HWND hit=WindowFromPoint(msg.pt);
        if (form.list && (hit==form.list || IsChild(form.list,hit))) {
            SendMessage(form.list,msg.message,msg.wParam,msg.lParam); return true;
        }
        if (hit==ui.panel || IsChild(ui.panel,hit)) {
            if (!(GetWindowLong(hit,GWL_STYLE)&WS_VSCROLL) || hit==ui.panel || GetFocus()!=hit) {
                SendMessage(ui.panel,msg.message,msg.wParam,msg.lParam); return true;
            }
        }
    }
    if (msg.message!=WM_KEYDOWN && msg.message!=WM_SYSKEYDOWN) return false;
    if (form.drag && msg.wParam==VK_ESCAPE) { ReleaseCapture(); return true; }
    if (form.list && (msg.hwnd==form.list || msg.hwnd==form.search)) {
        if (msg.wParam==VK_RETURN) { insertModifier(selectedModifier()); return true; }
        if (msg.wParam==VK_ESCAPE) { set(form.search,L""); SetFocus(form.search); return true; }
        if (msg.hwnd==form.search && msg.wParam==VK_DOWN) { SetFocus(form.list); return true; }
    }
    int cmd=0;
    if (GetKeyState(VK_CONTROL)<0) {
        switch (msg.wParam) {
        case 'O': cmd=Open; break;
        case 'N': cmd=NewInvention; break;
        case 'S': cmd=GetKeyState(VK_SHIFT)<0 ? Export : Save; break;
        case 'F': cmd=Search; break;
        case 'A': {
            wchar_t cls[16]{};
            GetClassName(msg.hwnd,cls,16);
            if (lstrcmpi(cls,L"EDIT")==0) { SendMessage(msg.hwnd,EM_SETSEL,0,-1); return true; }
            break;
        }
        case 'D': cmd=Duplicate; break;
        case 'Z': if (msg.hwnd!=ui.search && msg.hwnd!=form.search) cmd=Undo; break;
        case 'Y': cmd=Redo; break;
        case VK_TAB:
            TabCtrl_SetCurSel(ui.tabs,(TabCtrl_GetCurSel(ui.tabs)+(GetKeyState(VK_SHIFT)<0?4:1))%5);
            SetFocus(ui.tabs); inspect(); return true;
        }
    } else if (msg.wParam==VK_F7) cmd=Validate;
    else if (msg.wParam==VK_LEFT && GetKeyState(VK_MENU)<0) cmd=Back;
    else if (msg.hwnd==ui.search && msg.wParam==VK_ESCAPE) cmd=Clear;
    else if (msg.hwnd==ui.list && msg.wParam==VK_DELETE) cmd=Delete;
    else if (msg.hwnd==ui.list && msg.wParam==VK_RETURN) { focusField(L"RP"); return true; }
    else if (msg.hwnd==ui.search && msg.wParam==VK_RETURN) { SetFocus(ui.list); return true; }
    if (!cmd) return false;
    if (cmd==Search) action(cmd);
    else if (IsWindowEnabled(item(cmd))) SendMessage(ui.window,WM_COMMAND,cmd,0);
    return true;
}
static fs::path startupPath() {
    int argc=0; auto args=CommandLineToArgvW(GetCommandLine(),&argc);
    fs::path path=argc>1 ? args[1] : L"";
    LocalFree(args);
    if (!path.empty()) return path;
    wchar_t exe[32768]{}; GetModuleFileName(nullptr,exe,32768);
    auto here=fs::path(exe).parent_path();
    if (fs::is_directory(here/L"Game_Inf/Inventions")) return here;
    if (fs::is_directory(fs::path(L"Game_Inf/Inventions"))) return fs::current_path();
    wchar_t steam[MAX_PATH]{};
    ExpandEnvironmentStrings(L"%ProgramFiles(x86)%\\Steam\\steamapps\\common\\Haegemonia Legions of Iron",steam,MAX_PATH);
    return fs::is_directory(fs::path(steam)/L"Game_Inf/Inventions") ? fs::path(steam) : fs::path();
}
}

int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,PWSTR,int show) {
    using namespace inv;
    CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    INITCOMMONCONTROLSEX cc{sizeof(cc),ICC_WIN95_CLASSES}; InitCommonControlsEx(&cc);
    ui.instance=instance;
    WNDCLASS wc{};
    wc.hInstance=instance; wc.lpfnWndProc=proc; wc.lpszClassName=L"HgInventionEditor";
    wc.hCursor=LoadCursor(nullptr,IDC_ARROW); wc.hIcon=LoadIcon(nullptr,IDI_APPLICATION);
    wc.hbrBackground=GetSysColorBrush(COLOR_BTNFACE);
    RegisterClass(&wc);
    RECT work{}; SystemParametersInfo(SPI_GETWORKAREA,0,&work,0);
    int width=std::min<int>(1440,work.right-work.left), height=std::min<int>(900,work.bottom-work.top);
    HWND window=CreateWindow(wc.lpszClassName,title,WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,
        (work.left+work.right-width)/2,(work.top+work.bottom-height)/2,width,height,nullptr,nullptr,instance,nullptr);
    if (!window) return 1;
    try { load(startupPath()); }
    catch (const Text& e) { message(e); }
    catch (const std::exception& e) { message(fs::path(e.what()).wstring()); }
    ShowWindow(window,show); UpdateWindow(window);
    MSG msg{};
    while (GetMessage(&msg,nullptr,0,0)>0) {
        if (shortcut(msg) || IsDialogMessage(window,&msg)) continue;
        TranslateMessage(&msg); DispatchMessage(&msg);
    }
    DeleteObject(ui.large); DeleteObject(ui.bold); DeleteObject(ui.font);
    CoUninitialize();
    return 0;
}
