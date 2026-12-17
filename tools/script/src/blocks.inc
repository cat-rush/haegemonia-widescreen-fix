// A projection of the same nodes used by the tree. Only view state lives here.
struct Socket {
    Node* arg;
    RECT bounds;
    std::wstring text;
};
struct Card {
    Node* node;
    RECT box{};
    int depth=0;
    bool muted=false,folded=false,assignment=false;
    int headerHeight=0;
    std::wstring label;
    std::vector<Socket> sockets;
};
struct Blocks {
    std::vector<Card> cards;
    std::set<uint64_t> folded,details;
    uint64_t scope=0;
    int scroll=0,extent=0,zoom=100,scale=0,wheel=0;
    HFONT title=nullptr,normal=nullptr,small=nullptr;
    POINT press{};
    Node* pending=nullptr;
    int marker=-1;
    bool layingOut=false;
    int px(int n) const { return MulDiv(n,scale,96); }
    int top() const { return px(39); }
    void releaseFonts() {
        if (title) DeleteObject(title);
        if (normal) DeleteObject(normal);
        if (small) DeleteObject(small);
    }
    ~Blocks() { releaseFonts(); }
    int index(Node* n) const {
        for (auto p=n;p;p=p->parent) {
            for (size_t i=0;i<cards.size();++i) if (cards[i].node==p) return (int)i;
        }
        return -1;
    }
    int hit(POINT pt) const {
        if (pt.y<top()) return -1;
        pt.y+=scroll;
        auto it=std::lower_bound(cards.begin(),cards.end(),pt.y,[](const Card& c,int y){return c.box.bottom<=y;});
        return it!=cards.end() && PtInRect(&it->box,pt)?(int)(it-cards.begin()):-1;
    }
};
static void resetBlocks(App& a,bool newDocument) {
    if (!a.blocks) return;
    auto& b=*a.blocks;
    b.cards.clear(); b.pending=nullptr; b.marker=-1;
    if (newDocument) {
        b.scope=0; b.scroll=0; b.folded.clear(); b.details.clear();
    }
}
static void blockScroll(App& a,int y) {
    auto& b=*a.blocks;
    RECT rc{}; GetClientRect(a.hBlocks,&rc);
    int height=std::max(1,(int)rc.bottom-b.top());
    b.scroll=std::clamp(y,0,std::max(0,b.extent-height));
    SCROLLINFO si{sizeof(si),SIF_POS|SIF_PAGE|SIF_RANGE|SIF_DISABLENOSCROLL,0,b.extent-1,(UINT)height,b.scroll,0};
    SetScrollInfo(a.hBlocks,SB_VERT,&si,TRUE);
    InvalidateRect(a.hBlocks,nullptr,FALSE);
}
static void revealCard(App& a) {
    auto& b=*a.blocks;
    int i=b.index(a.sel);
    if (i<0) return;
    auto& card=b.cards[i];
    RECT rc{},r=card.box;
    GetClientRect(a.hBlocks,&rc);
    for (auto& s:card.sockets) if (s.arg==a.sel) r=s.bounds;
    int y=b.scroll;
    if (r.bottom>y+rc.bottom-b.px(6)) y=r.bottom-rc.bottom+b.px(6);
    if (r.top<y+b.top()+b.px(6)) y=r.top-b.top()-b.px(6);
    blockScroll(a,y);
}
static void updateBlocks(App& a,bool reveal) {
    if (!a.blockMode || !a.blocks || !a.doc || a.blocks->layingOut) return;
    auto& b=*a.blocks;
    b.layingOut=true;
    int scale=MulDiv(96,b.zoom,100);
    if (b.scale!=scale) {
        if (b.scale) b.scroll=MulDiv(b.scroll,scale,b.scale);
        b.scale=scale;
        b.releaseFonts();
        b.title=uiFont(scale,15,FW_SEMIBOLD);
        b.normal=uiFont(scale,14);
        b.small=uiFont(scale,12,FW_SEMIBOLD);
    }
    Node* root=a.doc;
    // The selected node can come from search, history or another document.
    for (auto p=a.sel;p;p=p->parent) {
        if (p->id==b.scope) root=p;
        if (reveal && p!=a.sel) b.folded.erase(p->id);
    }
    if (b.scope && root==a.doc) { b.scope=0; b.scroll=0; }
    RECT client{}; GetClientRect(a.hBlocks,&client);
    HDC dc=GetDC(a.hBlocks);
    auto old=SelectObject(dc,b.normal);
    b.cards.clear();
    const int gap=b.px(6),margin=b.px(12),chipH=b.px(25);
    int y=b.top()+margin;
    std::function<void(Node*,int,bool)> append=[&](Node* n,int depth,bool muted){
        muted=muted || n->attr("Rem")=="1";
        int left=margin+std::min(depth*b.px(18),std::max(0,(int)client.right/3));
        int right=std::max(left+1,(int)client.right-margin);
        b.cards.emplace_back();
        auto& c=b.cards.back();
        c.node=n; c.box={left,y,right,y}; c.depth=depth; c.muted=muted;
        c.folded=b.folded.count(n->id)!=0;
        auto label=n->tag=="Condition"?testLabel(n):App::labelOf(n);
        if (n->tag=="Script" && n->text.empty() && !a.filePath.empty()) label=fs::u8path(a.filePath).filename().u8string();
        if (c.folded) label+="   ("+std::to_string(n->children.size())+")";
        c.label=App::u2w(label);
        c.headerHeight=b.px(35);
        if (n->tag=="Condition" || scriptLink(n->tag) || n->tag=="Commands") {
            RECT text{0,0,std::max(1,right-left-b.px(102)),0};
            SelectObject(dc,b.title);
            DrawTextW(dc,c.label.data(),(int)c.label.size(),&text,DT_CALCRECT|DT_WORDBREAK|DT_NOPREFIX|DT_EDITCONTROL);
            SelectObject(dc,b.normal);
            c.headerHeight=std::clamp((int)text.bottom+b.px(14),b.px(35),b.px(105));
        }
        y+=c.headerHeight;
        auto params=child(n,"Parameters");
        // Set makes up much of a typical mission. Keep the two real arguments
        // clickable but put short assignments on a single line.
        if (!muted && !c.folded && n->tag=="Command" && c.label==L"Set" && params &&
            params->children.size()==2 && params->children[0]->text=="Variable" && params->children[1]->text=="Value") {
            int x=left+b.px(93);
            for (Node* arg:params->children) {
                auto text=App::u2w(arg->attr("Value"));
                SIZE sz{};
                GetTextExtentPoint32W(dc,text.data(),(int)text.size(),&sz);
                int w=std::max(b.px(32),(int)sz.cx+b.px(18));
                c.sockets.push_back({arg,{x,c.box.top+b.px(5),x+w,c.box.top+b.px(5)+chipH},std::move(text)});
                x+=w+b.px(22);
            }
            c.assignment=c.sockets.back().bounds.right<=right-gap;
            if (!c.assignment) c.sockets.clear();
        }
        if (!c.assignment && !c.folded && params && !params->children.empty()) {
            int start=left+b.px(13),end=right-gap,x=start;
            size_t count=params->children.size();
            bool all=b.details.count(n->id) || (a.sel && a.sel->parent==params);
            for (size_t k=0;k<count;++k) {
                auto arg=params->children[k];
                bool more=!all && count>4 && k==3;
                auto text=more?L"+ "+std::to_wstring(count-k)+L" more":
                    App::u2w(arg->text+":  "+arg->attr("Value"));
                SIZE sz{};
                GetTextExtentPoint32W(dc,text.data(),(int)text.size(),&sz);
                int w=std::min(std::max(1,end-start),(int)sz.cx+b.px(19));
                if (x>start && x+w>end) { x=start; y+=chipH+gap; }
                c.sockets.push_back({more?nullptr:arg,{x,y,x+w,y+chipH},std::move(text)});
                x+=w+gap;
                if (more) break;
            }
            y+=chipH+gap+b.px(2);
        }
        c.box.bottom=y;
        y+=gap;
        if (c.folded) return;
        // Flatten normal parameter lists, but keep unusual nested stock nodes reachable.
        for (auto sub:n->children) {
            if (sub!=params) append(sub,depth+1,muted);
            else for (auto arg:sub->children) for (auto extra:arg->children) append(extra,depth+1,muted);
        }
    };
    append(root,0,mutedBranch(root->parent));
    SelectObject(dc,old); ReleaseDC(a.hBlocks,dc);
    b.extent=y+margin-b.top();
    blockScroll(a,b.scroll);
    if (reveal) revealCard(a);
    b.layingOut=false;
}

static void foldBlocks(App& a,Node* root,bool open,bool recursive) {
    auto& b=*a.blocks;
    if (!root) return;
    auto set=[&](Node* n){
        if (n->children.empty()) return;
        if (open) b.folded.erase(n->id); else b.folded.insert(n->id);
    };
    if (!open) a.selectNode(root);
    if (recursive) walk(root,set); else set(root);
    updateBlocks(a,true);
}
static void blockCommand(App& a,int id) {
    if (!a.blockMode || !a.sel) return;
    auto& b=*a.blocks;
    if (id==IDM_OUTLINE) {
        b.scope=0; b.scroll=0; b.folded.clear();
        for (auto n:a.doc->children) if (!n->children.empty()) b.folded.insert(n->id);
        a.selectNode(a.doc);
    } else if (id==IDM_FOCUS) {
        auto target=a.sel;
        while (target->parent && !containerTag(target->tag)) target=target->parent;
        b.scope=target==a.doc || target->id==b.scope?0:target->id;
        b.folded.erase(target->id);
        b.scroll=0;
    } else {
        // Zoom around the top visible card even when the selection is off-screen.
        size_t anchor=0;
        while (anchor<b.cards.size() && b.cards[anchor].box.bottom<=b.scroll+b.top()) ++anchor;
        int offset=anchor<b.cards.size()?b.scroll+b.top()-b.cards[anchor].box.top:0;
        int old=b.zoom;
        b.zoom=id==IDM_ZOOMRESET?100:std::clamp(old+(id==IDM_ZOOMIN?10:-10),70,160);
        updateBlocks(a,false);
        if (anchor<b.cards.size()) blockScroll(a,b.cards[anchor].box.top-b.top()+MulDiv(offset,b.zoom,old));
        return;
    }
    updateBlocks(a,true);
}

struct Ink { COLORREF accent,tint; const wchar_t* tag; };
static Ink cardInk(const Card& c) {
    auto n=c.node;
    auto& t=n->tag;
    if (c.muted) return {RGB(105,114,128),RGB(239,241,244),L"REM"};
    if (eventTag(t)) return {RGB(117,58,165),RGB(245,236,255),L"EVENT"};
    if (scriptLink(t)) return {RGB(8,117,90),RGB(227,248,239),L"LINK"};
    if (t=="Condition") return {RGB(160,82,9),RGB(255,244,219),conditionBadge(n)};
    if (t=="Command") return {RGB(33,89,168),RGB(235,244,255),c.assignment?L"SET":L"DO"};
    if (t=="Select" || t=="Switch") return {RGB(0,112,130),RGB(221,245,249),t=="Select"?L"EACH":L"CASE"};
    return {RGB(55,73,105),RGB(227,234,245),t=="Commands"?L"GROUP":t=="Script"?L"ROOT":L"STEP"};
}
static void fillRect(HDC dc,RECT r,COLORREF color) {
    SetDCBrushColor(dc,color);
    FillRect(dc,&r,(HBRUSH)GetStockObject(DC_BRUSH));
}
static void cardBox(HDC dc,RECT r,COLORREF fill,COLORREF edge,int radius) {
    SetDCBrushColor(dc,fill); SetDCPenColor(dc,edge);
    RoundRect(dc,r.left,r.top,r.right,r.bottom,radius,radius);
}
static void cardText(HDC dc,HFONT font,RECT r,COLORREF color,const std::wstring& text,bool center=false) {
    if (r.right<=r.left) return;
    SelectObject(dc,font); SetTextColor(dc,color);
    DrawTextW(dc,text.data(),(int)text.size(),&r,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX|(center?DT_CENTER:DT_LEFT));
}
static void paintBlocks(App& a,HDC dc,RECT rc) {
    auto& b=*a.blocks;
    int saved=SaveDC(dc);
    auto px=[&](int v){return b.px(v);};
    COLORREF white=RGB(255,255,255),blue=RGB(22,99,216),edge=RGB(199,210,224),dark=RGB(29,43,64);
    SetBkMode(dc,TRANSPARENT);
    SelectObject(dc,GetStockObject(DC_PEN)); SelectObject(dc,GetStockObject(DC_BRUSH));
    fillRect(dc,rc,RGB(246,248,252));
    if (b.scale && !b.cards.empty()) {
        int clip=SaveDC(dc);
        IntersectClipRect(dc,0,b.top(),rc.right,rc.bottom);
        for (auto& c:b.cards) {
            RECT r=c.box; OffsetRect(&r,0,-b.scroll);
            if (r.bottom<b.top()) continue;
            if (r.top>rc.bottom) break;
            auto n=c.node;
            auto ink=cardInk(c);
            bool selected=n==a.sel || (a.sel && a.sel->parent==n && a.sel->tag=="Parameters");
            bool target=a.dropParent==n && b.marker<0;
            for (int j=1;j<=c.depth;++j) {
                int x=r.left-px(18)*j+px(9);
                if (x<0) break;
                fillRect(dc,{x,r.top-px(6),x+px(1),r.bottom},edge);
            }
            if (selected || target) {
                RECT border=r; InflateRect(&border,px(2),px(2));
                cardBox(dc,border,blue,blue,px(10));
            }
            cardBox(dc,r,ink.tint,selected?blue:edge,px(9));
            fillRect(dc,{r.left+1,r.top+px(6),r.left+px(5),r.bottom-px(6)},ink.accent);
            RECT header{r.left+px(6),r.top,r.left+px(30),r.top+px(35)};
            if (!n->children.empty()) cardText(dc,b.title,header,ink.accent,c.folded?L"\u25b8":L"\u25be",true);
            int badge=px(53), x=r.left+px(31);
            RECT pill{x,r.top+px(7),x+badge,r.top+px(28)};
            cardBox(dc,pill,ink.accent,ink.accent,px(7));
            cardText(dc,b.small,pill,white,ink.tag,true);
            header.left=pill.right+px(9); header.right=r.right-px(9);
            if (c.assignment) {
                header.left=c.sockets.front().bounds.right;
                header.right=c.sockets.back().bounds.left;
                cardText(dc,b.title,header,ink.accent,L"=",true);
            } else if (c.headerHeight>px(36)) {
                header.top+=px(7); header.bottom=r.top+c.headerHeight-px(4);
                SelectObject(dc,b.title); SetTextColor(dc,c.muted?ink.accent:dark);
                DrawTextW(dc,c.label.data(),(int)c.label.size(),&header,DT_WORDBREAK|DT_EDITCONTROL|DT_NOPREFIX|DT_END_ELLIPSIS);
            } else cardText(dc,b.title,header,c.muted?ink.accent:dark,c.label);
            for (auto& s:c.sockets) {
                RECT box=s.bounds; OffsetRect(&box,0,-b.scroll);
                bool chosen=s.arg && s.arg==a.sel;
                cardBox(dc,box,chosen?blue:white,chosen?blue:edge,px(7));
                box.left+=px(8); box.right-=px(5);
                cardText(dc,b.normal,box,chosen?white:ink.accent,s.text);
            }
        }
        if (b.marker>=0) fillRect(dc,{px(8),b.marker-px(2),rc.right-px(8),b.marker+px(2)},blue);
        RestoreDC(dc,clip);
        fillRect(dc,{0,0,rc.right,b.top()},white);
        fillRect(dc,{0,b.top()-1,rc.right,b.top()},edge);
        int unit=std::min(px(76),(int)rc.right/3);
        const wchar_t* labels[]={L"Outline",b.scope?L"Show all":L"Focus",L"Expand"};
        for (int i=0;i<3;++i) {
            RECT btn{i*unit+px(4),px(6),(i+1)*unit-px(2),b.top()-px(6)};
            cardBox(dc,btn,RGB(238,244,253),edge,px(7));
            cardText(dc,b.small,btn,blue,labels[i],true);
        }
        auto desc=std::to_wstring(b.zoom)+L"%    "+App::u2w(App::labelOf(b.cards.front().node));
        cardText(dc,b.small,{3*unit+px(9),0,rc.right-px(6),b.top()},dark,desc);
    }
    RestoreDC(dc,saved);
}

static void clearBlockDrag(App& a) {
    if (!a.blocks) return;
    a.blocks->pending=nullptr;
    a.blocks->marker=-1;
    InvalidateRect(a.hBlocks,nullptr,FALSE);
}
static void dragBlocks(App& a,POINT pt) {
    auto& b=*a.blocks;
    a.dropParent=nullptr;
    b.marker=-1;
    InvalidateRect(a.hBlocks,nullptr,FALSE);
    MapWindowPoints(a.hMain,a.hBlocks,&pt,1);
    RECT rc{}; GetClientRect(a.hBlocks,&rc);
    if (!PtInRect(&rc,pt)) return;
    if (pt.y< b.top()+b.px(8)) blockScroll(a,b.scroll-b.px(14));
    else if (pt.y>=rc.bottom-b.px(8)) blockScroll(a,b.scroll+b.px(14));
    int i=b.hit(pt);
    if (i<0) return;
    const auto& c=b.cards[i];
    int y=pt.y+b.scroll;
    auto target=c.node;
    const std::string tag=a.paletteDrag?"Command":a.dragging->tag;
    bool middle=y>c.box.top+b.px(9) && y<c.box.bottom-b.px(9);
    if (middle && tag=="Condition" && target->tag=="Command") {
        SetCursor(LoadCursor(nullptr,IDC_NO));
        status(a,"Drop the condition into a group. An action ignores a direct condition.");
        return;
    }
    bool inside=allowed(tag,target) && (target==a.doc || middle);
    auto parent=inside?target:target->parent;
    if (!allowed(tag,parent) || (a.dragging && !fits(a.dragging,parent))) { SetCursor(LoadCursor(nullptr,IDC_NO)); return; }
    bool after=y>(c.box.bottom+c.box.top)/2;
    a.dropParent=parent;
    a.dropIndex=inside?parent->children.size():target->index()+after;
    if (!inside) {
        int edge=i;
        if (after) while (edge+1<(int)b.cards.size() && b.cards[edge+1].depth>c.depth) ++edge;
        b.marker=(after?b.cards[edge].box.bottom+b.px(3):c.box.top-b.px(3))-b.scroll;
    }
    status(a,(inside?"Inside ":after?"After ":"Before ")+App::labelOf(target));
}
static void editCard(App& a) {
    if (!a.sel) return;
    auto& t=a.sel->tag;
    HWND h=t=="Parameter"?a.edValue:t=="Condition"?a.edExpr:t=="Command"?a.cboName:
           (GetWindowLongPtrW(a.edLabel,GWL_STYLE)&WS_VISIBLE)?a.edLabel:a.edComment;
    SetFocus(h);
    if (h==a.cboName) SendMessageW(h,CB_SETEDITSEL,0,MAKELPARAM(0,-1));
    else SendMessageW(h,EM_SETSEL,0,-1);
}
static void clickBlock(App& a,POINT pt,bool dbl,bool context) {
    auto& b=*a.blocks;
    SetFocus(a.hBlocks);
    if (pt.y<b.top()) {
        RECT rc{}; GetClientRect(a.hBlocks,&rc);
        int unit=std::max(1,std::min(b.px(76),(int)rc.right/3));
        if (context || dbl) return;
        switch (pt.x/unit) {
        case 0: action(a,IDM_OUTLINE); break;
        case 1:
            if (b.scope) { b.scope=0; updateBlocks(a,true); }
            else action(a,IDM_FOCUS);
            break;
        case 2: action(a,IDM_EXPAND_ALL); break;
        }
        return;
    }
    int i=b.hit(pt);
    if (i<0) return;
    const auto& c=b.cards[i];
    auto n=c.node;
    POINT logical{pt.x,pt.y+b.scroll};
    if (!context && pt.x<c.box.left+b.px(31) && !n->children.empty()) {
        if (!dbl) foldBlocks(a,n,c.folded,false);
        return;
    }
    for (auto& s:c.sockets) if (PtInRect(&s.bounds,logical)) {
        if (!s.arg) { b.details.insert(n->id); updateBlocks(a,false); return; }
        a.selectNode(s.arg);
        if (!context) editCard(a);
        return;
    }
    a.selectNode(n);
    if (context) return;
    if (dbl) {
        if (scriptLink(n->tag)) action(a,IDM_FOLLOW);
        else editCard(a);
    } else if (n!=a.doc) {
        b.pending=n; b.press=pt;
        SetCapture(a.hBlocks);
    }
}
static void blockKey(App& a,int key) {
    auto& b=*a.blocks;
    int i=b.index(a.sel);
    if (i<0) return;
    const auto& c=b.cards[i];
    auto n=c.node;
    switch (key) {
    case VK_DOWN: case VK_UP: case VK_HOME: case VK_END:
        i=key==VK_HOME?0:key==VK_END?(int)b.cards.size()-1:i+(key==VK_DOWN?1:-1);
        if ((size_t)i<b.cards.size()) a.selectNode(b.cards[i].node);
        break;
    case VK_SPACE: foldBlocks(a,n,c.folded,false); break;
    case VK_LEFT:
        if (a.sel!=n) a.selectNode(n);
        else if (!c.folded && !n->children.empty()) foldBlocks(a,n,false,false);
        else if (n->parent) a.selectNode(n->parent);
        break;
    case VK_RIGHT:
        if (c.folded) foldBlocks(a,n,true,false);
        else if (!c.sockets.empty()) a.selectNode(c.sockets.front().arg);
        else if (!n->children.empty()) a.selectNode(n->children.front());
        break;
    case VK_RETURN: case VK_F2: editCard(a); break;
    case VK_ESCAPE: b.scope=0; updateBlocks(a,true); break;
    case VK_PRIOR: case VK_NEXT:
        blockScroll(a,scrollPosition(a.hBlocks,SB_VERT,key==VK_PRIOR?SB_PAGEUP:SB_PAGEDOWN,0));
        break;
    }
}
static LRESULT CALLBACK blocksProc(HWND h,UINT m,WPARAM w,LPARAM l) {
    auto& a=*g_app;
    if (m==WM_CREATE) { a.hBlocks=h; a.blocks=new Blocks(); return 0; }
    if (!a.blocks) return DefWindowProcW(h,m,w,l);
    auto& b=*a.blocks;
    switch (m) {
    case WM_NCDESTROY: delete a.blocks; a.blocks=nullptr; a.hBlocks=nullptr; break;
    case WM_SIZE: updateBlocks(a,false); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PRINTCLIENT: { RECT r{}; GetClientRect(h,&r); paintBlocks(a,(HDC)w,r); return 0; }
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC dc=BeginPaint(h,&ps);
        RECT rc{}; GetClientRect(h,&rc);
        HDC mem=CreateCompatibleDC(dc);
        HBITMAP bmp=CreateCompatibleBitmap(dc,rc.right,rc.bottom);
        auto old=SelectObject(mem,bmp);
        paintBlocks(a,mem,rc);
        BitBlt(dc,0,0,rc.right,rc.bottom,mem,0,0,SRCCOPY);
        SelectObject(mem,old); DeleteObject(bmp); DeleteDC(mem);
        EndPaint(h,&ps);
        return 0;
    }
    case WM_VSCROLL: blockScroll(a,scrollPosition(h,SB_VERT,LOWORD(w),b.px(38))); return 0;
    case WM_MOUSEWHEEL:
        b.wheel+=GET_WHEEL_DELTA_WPARAM(w);
        while (std::abs(b.wheel)>=WHEEL_DELTA) {
            int dir=b.wheel>0?1:-1;
            b.wheel-=dir*WHEEL_DELTA;
            if (w&MK_CONTROL) blockCommand(a,dir>0?IDM_ZOOMIN:IDM_ZOOMOUT);
            else blockScroll(a,b.scroll-dir*b.px(108));
        }
        return 0;
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: case WM_RBUTTONDOWN:
        clickBlock(a,{GET_X_LPARAM(l),GET_Y_LPARAM(l)},m==WM_LBUTTONDBLCLK,m==WM_RBUTTONDOWN);
        return 0;
    case WM_LBUTTONUP:
        b.pending=nullptr;
        if (GetCapture()==h) ReleaseCapture();
        return 0;
    case WM_CAPTURECHANGED: b.pending=nullptr; return 0;
    case WM_MOUSEMOVE: {
        POINT pt{GET_X_LPARAM(l),GET_Y_LPARAM(l)};
        if (b.pending && (w&MK_LBUTTON) && (std::abs(pt.x-b.press.x)>5 || std::abs(pt.y-b.press.y)>5)) {
            a.dragging=b.pending;
            SetCapture(a.hMain);
            MapWindowPoints(h,a.hMain,&pt,1);
            dragBlocks(a,pt);
        }
        return 0;
    }
    case WM_KEYDOWN: blockKey(a,(int)w); return 0;
    }
    return DefWindowProcW(h,m,w,l);
}
