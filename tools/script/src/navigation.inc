// A shared, keyboard-accessible result list for commands, references and review.
struct ListDialog {
    App& app;
    const wchar_t* title;
    Rows& rows;
    const wchar_t* action;
    std::string* filter;
    HWND search=nullptr,list=nullptr,detail=nullptr;
    std::vector<int> indices;
    void arrange(HWND h) {
        EnumChildWindows(h,setChildFont,(LPARAM)app.hFont);
        RECT rc,client;
        GetWindowRect(h,&rc); GetClientRect(h,&client);
        fitWindow(h,app.hMain,720+rc.right-rc.left-client.right,452+rc.bottom-rc.top-client.bottom);
        GetClientRect(h,&client);
        int row=std::max(30,app.lineHeight+8);
        int gap=12, width=client.right-2*gap, y=client.bottom-gap-row;
        int label=std::max(52,app.lineHeight*3);
        MoveWindow(GetDlgItem(h,9000),gap,15,label,row,TRUE);
        MoveWindow(search,gap+label,gap,width-label,row,TRUE);
        MoveWindow(GetDlgItem(h,IDOK),gap+width-220,y,104,row,TRUE);
        MoveWindow(GetDlgItem(h,IDCANCEL),gap+width-104,y,104,row,TRUE);
        int desc=std::min(78,y/4);
        y-=gap+desc;
        MoveWindow(detail,gap,y,width,desc,TRUE);
        MoveWindow(list,gap,row+20,width,std::max(1,y-gap-row-20),TRUE);
        RedrawWindow(h,nullptr,nullptr,RDW_INVALIDATE|RDW_ERASE|RDW_ALLCHILDREN);
    }
    int selected() const {
        int i=(int)SendMessageW(list,LB_GETCURSEL,0,0);
        return (size_t)i<indices.size()?indices[i]:-1;
    }
    void describe(HWND dlg) {
        int i=selected();
        setW(detail,i<0?"No matches":rows[i].text);
        EnableWindow(GetDlgItem(dlg,IDOK),i>=0);
    }
    void refresh(HWND dlg) {
        std::string term=lower(App::getText(search));
        indices.clear();
        SendMessageW(list,WM_SETREDRAW,FALSE,0);
        SendMessageW(list,LB_RESETCONTENT,0,0);
        for (size_t i=0; i<rows.size(); ++i) {
            if (!term.empty() && lower(rows[i].text).find(term)==std::string::npos) continue;
            auto text=App::u2w(rows[i].text);
            for (auto& c:text) if (c=='\n' || c=='\r' || c=='\t') c=' ';
            if (SendMessageW(list,LB_ADDSTRING,0,(LPARAM)text.c_str())>=0) indices.push_back((int)i);
        }
        SendMessageW(list,LB_SETCURSEL,0,0);
        SendMessageW(list,WM_SETREDRAW,TRUE,0);
        InvalidateRect(list,nullptr,TRUE);
        describe(dlg);
    }
};
static INT_PTR CALLBACK listProc(HWND h,UINT msg,WPARAM w,LPARAM l) {
    auto d=(ListDialog*)GetWindowLongPtrW(h,DWLP_USER);
    if (msg==WM_INITDIALOG) {
        d=(ListDialog*)l;
        SetWindowLongPtrW(h,DWLP_USER,l);
        SetWindowTextW(h,d->title);
        auto control=[&](const wchar_t* cls,const wchar_t* text,int id,DWORD style){
            return CreateWindowExW(0,cls,text,WS_VISIBLE|WS_CHILD|style,0,0,0,0,h,(HMENU)(INT_PTR)id,d->app.inst,nullptr);
        };
        control(L"STATIC",L"Filter",9000,0);
        d->search=control(L"EDIT",L"",9001,WS_BORDER|ES_AUTOHSCROLL|WS_TABSTOP);
        d->list=control(L"LISTBOX",L"",9002,LBS_NOTIFY|LBS_NOINTEGRALHEIGHT|WS_VSCROLL|WS_BORDER|WS_TABSTOP);
        d->detail=control(L"EDIT",L"",9003,ES_READONLY|ES_MULTILINE|WS_VSCROLL|WS_BORDER);
        control(L"BUTTON",d->action,IDOK,BS_DEFPUSHBUTTON|WS_TABSTOP);
        control(L"BUTTON",L"Cancel",IDCANCEL,WS_TABSTOP);
        d->arrange(h);
        if (d->filter && !d->filter->empty()) setW(d->search,*d->filter); else d->refresh(h);
        SetFocus(d->search);
        SendMessageW(d->search,EM_SETSEL,0,-1);
        return FALSE;
    }
    if (msg==WM_CLOSE) { EndDialog(h,0); return TRUE; }
    if (d && msg==WM_COMMAND) {
        if (LOWORD(w)==IDCANCEL) { EndDialog(h,0); return TRUE; }
        bool commit=!wcscmp(d->action,L"Save") || !wcscmp(d->action,L"Export");
        if (LOWORD(w)==IDOK || (!commit && LOWORD(w)==9002 && HIWORD(w)==LBN_DBLCLK)) {
            if (d->selected()>=0) {
                if (d->filter) *d->filter=App::getText(d->search);
                EndDialog(h,1+d->selected());
            }
            return TRUE;
        }
        if (LOWORD(w)==9001 && HIWORD(w)==EN_CHANGE && d->detail) d->refresh(h);
        if (LOWORD(w)==9002 && HIWORD(w)==LBN_SELCHANGE) d->describe(h);
    }
    return FALSE;
}
static int choose(App& a,const wchar_t* title,Rows& rows,const wchar_t* action,std::string* filter) {
    struct alignas(DWORD) { DLGTEMPLATE dlg; WORD menu,cls,caption; } blank{};
    blank.dlg.style=WS_POPUP|WS_CAPTION|WS_SYSMENU|DS_MODALFRAME|DS_CENTER;
    ListDialog d{a,title,rows,action,filter,nullptr,nullptr,nullptr,{}};
    a.flushFields();
    auto result=DialogBoxIndirectParamW(a.inst,&blank.dlg,a.hMain,listProc,(LPARAM)&d);
    return result>0?(int)result-1:-1;
}

static void insertItem(App& a,const CmdInfo& item);
static void pickCommand(App& a) {
    Rows rows;
    for (auto& group:catalog()) for (auto& item:group.cmds) if (item.kind==CmdInfo::Action)
        rows.push_back({std::string(item.name)+" ("+item.params+")    "+group.name+"   -   "+item.help,nullptr,&item});
    int i=choose(a,L"Insert command",rows,L"Insert");
    if (i>=0) a.insertCommand(rows[i].command->name);
}
static void insertItem(App& a,const CmdInfo& item) {
    std::string name=item.name;
    if (name=="Command") pickCommand(a);
    else if (item.kind==CmdInfo::Structure) a.insertStructural(name);
    else if (item.kind==CmdInfo::Action) a.insertCommand(name);
    else {
        HWND field=a.sel && a.sel->tag=="Parameter"?a.edValue:a.sel && a.sel->tag=="Condition"?a.edExpr:nullptr;
        if (!field) { status(a,"Select a parameter or a condition to insert an expression"); return; }
        auto text=App::u2w(name+"()");
        SetFocus(field);
        SendMessageW(field,EM_REPLACESEL,TRUE,(LPARAM)text.c_str());
    }
}

static bool variableChar(unsigned char c) { return std::isalnum(c) || c=='_'; }
static std::string variableAt(const std::string& s,size_t& pos) {
    while ((pos=s.find_first_of("$%^!",pos))!=std::string::npos) {
        auto start=pos++;
        while (pos<s.size() && variableChar(s[pos])) ++pos;
        if (pos>start+1) return s.substr(start,pos-start);
    }
    return {};
}
static Rows searchRows(App& a,int mode) {
    Rows rows;
    walk(a.doc,[&](Node* n){
        auto value=n->attr("Value");
        auto text=n->text+" "+value;
        if (mode==IDM_REFS) {
            size_t pos=0;
            std::set<std::string> seen;
            while (pos<text.size()) {
                auto var=variableAt(text,pos);
                if (!var.empty() && seen.insert(var).second)
                    rows.push_back({var+(n->text=="Variable"?"   [assignment]   ":"   [reference]   ")+text+"   "+breadcrumb(n),n});
            }
        } else if (mode==IDM_TIMERS) {
            if (n->tag=="Command" && (lower(n->text)=="starttimer" || lower(n->text)=="stoptimer")) {
                rows.push_back({parameter(n,"TimerID")+"   "+n->text+"   MaxValue: "+parameter(n,"MaxValue")+"   "+breadcrumb(n),n});
            } else if (lower(text).find("gettimer")!=std::string::npos)
                rows.push_back({"Use: "+text+"   "+breadcrumb(n),n});
        } else {
            auto summary=n->tag+"   "+text;
            for (auto& [key,v]:n->attrs) if (key!="Value" && key.find("ScriptEditor")!=0) summary+="   "+key+": "+v;
            rows.push_back({summary+"     "+breadcrumb(n->parent),n});
        }
    });
    return rows;
}
static void find(App& a,int mode) {
    Rows rows=searchRows(a,mode);
    std::string filter;
    if (mode==IDM_REFS && a.sel) {
        size_t pos=0;
        filter=variableAt(a.sel->text+" "+a.sel->attr("Value"),pos);
    }
    auto title=mode==IDM_FIND?L"Find in script":mode==IDM_REFS?L"Variable references":L"Timers - definitions, stops and uses";
    int i=choose(a,title,rows,L"Go to",mode==IDM_FIND?&a.query:&filter);
    if (i>=0) a.selectNode(rows[i].node);
}
static void follow(App& a,bool back) {
    if (back) {
        if (a.back.empty()) { status(a,"No previous script"); return; }
        auto loc=a.back.back();
        if (a.load(loc.path)) { a.back.pop_back(); a.selectNode(a.nodeFromPath(loc.selection)); }
        return;
    }
    if (!a.sel || !scriptLink(a.sel->tag)) { status(a,"Select an Include, CallScript or RunScript"); return; }
    auto path=resolveLink(a.filePath,a.sel->text);
    if (path.empty()) { error(a,"Cannot resolve script: "+a.sel->text); return; }
    if (!a.canLeave()) return;
    Location loc{a.filePath,a.selPath()};
    if (a.load(path.u8string(),false)) a.back.push_back(loc);
}

static void clipboardBranch(App& a,bool paste) {
    if (!a.sel || (!paste && a.sel==a.doc)) return;
    if (!OpenClipboard(a.hMain)) { status(a,"Clipboard busy"); return; }
    struct Close { ~Close(){CloseClipboard();} } close;
    if (!paste) {
        std::unique_ptr<Node> copy(a.sel->clone());
        copy->tail="";
        auto text=App::u2w(serializeXml(copy.get()));
        auto size=(text.size()+1)*sizeof(wchar_t);
        auto data=GlobalAlloc(GMEM_MOVEABLE,size);
        if (auto p=GlobalLock(data)) {
            std::memcpy(p,text.c_str(),size);
            GlobalUnlock(data);
            if (EmptyClipboard() && SetClipboardData(CF_UNICODETEXT,data)) { status(a,"Branch copied"); return; }
        }
        GlobalFree(data);
        status(a,"Could not copy branch");
        return;
    }
    auto data=GetClipboardData(CF_UNICODETEXT);
    size_t size=GlobalSize(data)/sizeof(wchar_t);
    if (!size || size>maxScriptBytes) { status(a,"No script branch on clipboard"); return; }
    auto p=(const wchar_t*)GlobalLock(data);
    if (!p) return;
    std::wstring text(p,wcsnlen(p,size));
    GlobalUnlock(data);
    try {
        std::unique_ptr<Node> wrap(parseXml("<Script>"+App::w2u(text)+"</Script>"));
        if (wrap->children.size()!=1 || !wrap->text.empty()) throw std::runtime_error("Copy one branch first");
        std::unique_ptr<Node> branch(wrap->children.front());
        branch->detach();
        branch->tail="\n";
        auto [parent,index]=destination(a,branch->tag);
        place(a,std::move(branch),parent,index);
    } catch (const std::exception& e) { status(a,e.what()); }
}
