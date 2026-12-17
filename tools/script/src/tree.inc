// Steam 0x884D24: the first active child refines its parent; siblings are alternatives.
static const wchar_t* conditionBadge(const Node* n) {
    if (!n->parent) return L"IF";
    for (auto other:n->parent->children) {
        if (other==n) break;
        if (other->tag=="Condition" && other->attr("Rem")!="1") return L"OR";
    }
    return n->parent->tag=="Condition"?L"AND":L"IF";
}

std::string App::labelOf(const Node* n) {
    auto& t=n->tag;
    std::string s=t;
    if (t=="Command" || t=="Commands") s=n->text.empty()?"("+t+")":n->text;
    else if (t=="Parameter") s=n->text+"  =  "+n->attr("Value");
    else if (t=="Condition") s=w2u(conditionBadge(n))+"  "+testLabel(n);
    else if (t=="Select") s="Select: "+stripQuotes(parameter(n,"SelectType"));
    else if (!n->text.empty()) s+=": "+n->text;
    if (s.size()>160) s=s.substr(0,157)+"...";
    auto lt=n->attr("Lifetime");
    if (!lt.empty() && lt!="1") s+="  [L="+lt+"]";
    if (n->attr("Rem")=="1") s+="  (rem)";
    return s;
}
static COLORREF colorOf(Node* n) {
    if (mutedBranch(n)) return RGB(130,130,130);
    if (n->tag=="Condition") return RGB(158,83,0);
    if (eventTag(n->tag)) return RGB(132,44,154);
    if (scriptLink(n->tag)) return RGB(0,114,85);
    if (n->tag=="Command") return RGB(23,79,171);
    return GetSysColor(COLOR_WINDOWTEXT);
}

void App::rebuildTree() {
    if (!hTree || !doc) return;
    updating=true;
    SendMessageW(hTree,WM_SETREDRAW,FALSE,0);
    TreeView_DeleteAllItems(hTree);
    n2i.clear(); i2n.clear();
    HTREEITEM top=nullptr;
    std::function<void(Node*,HTREEITEM)> put=[&](Node* n,HTREEITEM parent){
        auto text=u2w(labelOf(n));
        TVINSERTSTRUCTW ins{};
        ins.hParent=parent;
        ins.hInsertAfter=TVI_LAST;
        ins.item.mask=TVIF_TEXT|TVIF_PARAM;
        ins.item.pszText=text.data();
        ins.item.lParam=(LPARAM)n;
        auto item=TreeView_InsertItem(hTree,&ins);
        n2i[n]=item; i2n[item]=n;
        if (n->id==restoreTop) top=item;
        for (auto c:n->children) put(c,item);
        if (n->expanded) TreeView_Expand(hTree,item,TVE_EXPAND);
    };
    put(doc,TVI_ROOT);
    if (sel) TreeView_SelectItem(hTree,n2i[sel]);
    if (top) TreeView_SelectSetFirstVisible(hTree,top);
    if (sel) TreeView_EnsureVisible(hTree,n2i[sel]);
    restoreTop=0;
    SendMessageW(hTree,WM_SETREDRAW,TRUE,0);
    if (blockMode) ShowWindow(hTree,SW_HIDE);
    InvalidateRect(hTree,nullptr,TRUE);
    updating=false;
}
void App::updateTreeLabels(Node* n) {
    if (!hTree || !n) return;
    auto refresh=[&](Node* x) {
        if (!n2i.count(x)) return;
        auto label=u2w(labelOf(x));
        TVITEMW item{};
        item.mask=TVIF_TEXT;
        item.hItem=n2i[x];
        item.pszText=label.data();
        TreeView_SetItem(hTree,&item);
    };
    for (Node* x=n;x;x=x->parent) refresh(x);
    // Toggling Rem can change the next active condition's connector.
    if (n->tag=="Condition" && n->parent) {
        auto& siblings=n->parent->children;
        for (size_t i=n->index()+1;i<siblings.size();++i) {
            auto next=siblings[i];
            if (next->tag!="Condition") continue;
            refresh(next);
            if (next->attr("Rem")!="1") break;
        }
    }
    status(*this,labelOf(n));
    updateBlocks(*this,false);
    InvalidateRect(hTree,nullptr,FALSE);
}
void App::selectNode(Node* n) {
    if (!n) return;
    flushFields();
    sel=n;
    if (n2i.count(n)) {
        updating=true;
        TreeView_SelectItem(hTree,n2i[n]);
        TreeView_EnsureVisible(hTree,n2i[n]);
        updating=false;
        SetFocus(blockMode?hBlocks:hTree);
    }
    rebuildInspector();
    updateBlocks(*this,true);
}
void App::refreshAll() { rebuildTree(); rebuildInspector(); updateBlocks(*this,true); }

static void placeInspector(App& a) {
    RECT rc{};
    GetClientRect(a.hInsGroup,&rc);
    int margin=12, y=margin;
    struct Part { HWND h; int y,height; };
    std::vector<Part> parts;
    auto row=[&](HWND label,HWND field,int height=24,bool combo=false){
        if (!(GetWindowLongPtrW(field,GWL_STYLE)&WS_VISIBLE)) return;
        if (label) { parts.push_back({label,y,a.lineHeight}); y+=a.lineHeight+3; }
        height=std::max(height,a.lineHeight+(combo?10:6));
        parts.push_back({field,y,combo?260:height});
        y+=height+9;
    };
    row(a.lblName,a.cboName,24,true);
    row(a.lblLabel,a.edLabel);
    row(a.lblLifetime,a.edLifetime);
    row(nullptr,a.chkRem);
    row(a.lblPName,a.edPName);
    row(a.lblType,a.cboType,24,true);
    row(a.lblValue,a.edValue);
    row(a.lblExpr,a.edExpr,94);
    row(a.lblReturnType,a.cboReturnType,24,true);
    row(a.lblComment,a.edComment);
    a.inspectorScroll=std::clamp(a.inspectorScroll,0,std::max(0,y-(int)rc.bottom));
    SCROLLINFO si{sizeof(si),SIF_RANGE|SIF_PAGE|SIF_POS,0,y-1,(UINT)rc.bottom,a.inspectorScroll,0};
    SetScrollInfo(a.hInsGroup,SB_VERT,&si,TRUE);
    GetClientRect(a.hInsGroup,&rc);
    for (auto& p:parts)
        MoveWindow(p.h,margin,p.y-a.inspectorScroll,std::max(1,(int)rc.right-2*margin),p.height,TRUE);
    InvalidateRect(a.hInsGroup,nullptr,TRUE);
}
void App::rebuildInspector() {
    if (!hInsGroup) return;
    inspectorScroll=0;
    updating=true;
    auto t=sel?sel->tag:"";
    bool param=t=="Parameter", cond=t=="Condition";
    auto field=[&](HWND label,HWND control,bool on,const std::string& value){
        ShowWindow(label,on?SW_SHOW:SW_HIDE);
        ShowWindow(control,on?SW_SHOW:SW_HIDE);
        if (on) setW(control,value);
    };
    auto attr=[&](const char* k){return sel?sel->attr(k):std::string{};};
    auto text=sel?sel->text:"";
    field(lblName,cboName,t=="Command",text);
    field(lblLabel,edLabel,t=="Script" || t=="Commands" || scriptLink(t) || eventTag(t) || t=="Select",text);
    field(lblLifetime,edLifetime,sel && (sel->hasLifetime() || !attr("Lifetime").empty()),attr("Lifetime"));
    ShowWindow(chkRem,sel && sel!=doc && !param && !cond?SW_SHOW:SW_HIDE);
    SendMessageW(chkRem,BM_SETCHECK,attr("Rem")=="1"?BST_CHECKED:BST_UNCHECKED,0);
    field(lblPName,edPName,param,text);
    field(lblType,cboType,param,attr("Type"));
    field(lblValue,edValue,param,attr("Value"));
    field(lblExpr,edExpr,cond,text);
    field(lblReturnType,cboReturnType,cond,attr("ReturnType"));
    field(lblComment,edComment,sel!=nullptr,attr("Comment"));
    placeInspector(*this);
    if (sel) status(*this,labelOf(sel));
    updating=false;
}

static void palette(App& a) {
    auto term=lower(App::getText(a.hSearch));
    auto tree=a.hPalette;
    SendMessageW(tree,WM_SETREDRAW,FALSE,0);
    TreeView_DeleteAllItems(tree);
    auto put=[&](HTREEITEM p,const std::string& title,const CmdInfo* command){
        auto text=App::u2w(title);
        TVINSERTSTRUCTW ins{};
        ins.hParent=p; ins.hInsertAfter=TVI_LAST;
        ins.item.mask=TVIF_TEXT|TVIF_PARAM;
        ins.item.pszText=text.data();
        ins.item.lParam=(LPARAM)command;
        return TreeView_InsertItem(tree,&ins);
    };
    HTREEITEM first=nullptr;
    for (auto& group:catalog()) {
        HTREEITEM parent=nullptr;
        for (auto& command:group.cmds) {
            auto line=std::string(group.name)+" "+command.name+" "+command.params+" "+command.help;
            if (!term.empty() && lower(line).find(term)==std::string::npos) continue;
            if (!parent) parent=put(TVI_ROOT,group.name,nullptr);
            auto item=put(parent,std::string(command.name)+(command.kind==CmdInfo::Expression?"()":""),&command);
            if (!first) first=item;
        }
        if (parent && !term.empty()) TreeView_Expand(tree,parent,TVE_EXPAND);
    }
    setW(a.hHelp,"Select an item for help. Double-click to insert. Functions () go into values or conditions.");
    if (!term.empty() && first) TreeView_SelectItem(tree,first);
    SendMessageW(tree,WM_SETREDRAW,TRUE,0);
    InvalidateRect(tree,nullptr,TRUE);
}
static const CmdInfo* paletteItem(App& a) {
    TVITEMW item{};
    item.mask=TVIF_PARAM;
    item.hItem=TreeView_GetSelection(a.hPalette);
    if (!item.hItem || !TreeView_GetItem(a.hPalette,&item)) return nullptr;
    return (const CmdInfo*)item.lParam;
}
static void expand(HWND tree,HTREEITEM item,bool open) {
    if (!item) return;
    if (open) TreeView_Expand(tree,item,TVE_EXPAND);
    for (auto c=TreeView_GetChild(tree,item);c;c=TreeView_GetNextSibling(tree,c)) expand(tree,c,open);
    if (!open) TreeView_Expand(tree,item,TVE_COLLAPSE);
}

static void dragTarget(App& a,POINT pt) {
    if (a.blockMode) { dragBlocks(a,pt); return; }
    MapWindowPoints(a.hMain,a.hTree,&pt,1);
    TVHITTESTINFO hit{};
    hit.pt=pt;
    auto item=TreeView_HitTest(a.hTree,&hit);
    a.dropParent=nullptr;
    TreeView_SelectDropTarget(a.hTree,nullptr);
    TreeView_SetInsertMark(a.hTree,nullptr,FALSE);
    RECT rc{};
    if (!a.i2n.count(item) || !TreeView_GetItemRect(a.hTree,item,&rc,FALSE)) return;
    auto target=a.i2n.at(item);
    bool after=pt.y>(rc.top+rc.bottom)/2;
    bool middle=pt.y>=rc.top+(rc.bottom-rc.top)/4 && pt.y<rc.bottom-(rc.bottom-rc.top)/4;
    if (middle && a.dragging->tag=="Condition" && target->tag=="Command") {
        SetCursor(LoadCursor(nullptr,IDC_NO));
        status(a,"Drop the condition into a group. An action ignores a direct condition.");
        return;
    }
    bool inside=allowed(a.dragging->tag,target) && (target==a.doc || middle);
    auto parent=inside?target:target->parent;
    if (!allowed(a.dragging->tag,parent) || !fits(a.dragging,parent)) { SetCursor(LoadCursor(nullptr,IDC_NO)); return; }
    a.dropParent=parent;
    a.dropIndex=inside?parent->children.size():target->index()+after;
    if (inside) TreeView_SelectDropTarget(a.hTree,item);
    else TreeView_SetInsertMark(a.hTree,item,after);
    status(a,(inside?"Inside ":after?"After ":"Before ")+App::labelOf(target));
}
static void endDrag(App& a,bool apply) {
    auto n=a.dragging;
    auto parent=a.dropParent;
    auto command=a.paletteDrag;
    a.paletteDrag=nullptr;
    a.dragging=a.dropParent=nullptr;
    clearBlockDrag(a);
    a.splitter=0;
    TreeView_SelectDropTarget(a.hTree,nullptr);
    TreeView_SetInsertMark(a.hTree,nullptr,FALSE);
    if (GetCapture()==a.hMain) ReleaseCapture();
    if (apply && command && parent) a.insertCommandAt(command,parent,a.dropIndex);
    if (apply && n && parent) a.moveNodeTo(n,parent,a.dropIndex);
}
