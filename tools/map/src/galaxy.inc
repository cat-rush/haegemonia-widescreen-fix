static COLORREF linkColor(Sec* node) {
    auto a=lower(node->name),b=lower(node->val("OtherNode"));
    if (a>b) std::swap(a,b);
    return routeColor(a+"|"+b);
}

static Gdiplus::Color ink(COLORREF c) {
    return Gdiplus::Color(GetRValue(c),GetGValue(c),GetBValue(c));
}

static void focusEntity(App* a, Sec* e) {
    if (auto* s=a->sysOfEntity(e)) a->curSys=s;
    auto pos=e->vals("Pos");
    if (pos.size()>=2) {
        a->panX=(float)atof(pos[0].c_str()); a->panY=(float)atof(pos[1].c_str());
    }
    refreshDocument(a,e);
}

struct GalaxyForm : Form {
    GalaxyForm(App* a):Form(a,L"Galaxy overview",946,568) {}
    std::vector<Sec*> systems;
    std::map<Sec*,int> ids;
    std::vector<JumpSpot> links;
    std::vector<int> component;
    std::vector<Gdiplus::PointF> pos;
    bool target=false;
    int selected() const { return (int)SendMessageW(item(11),LB_GETCURSEL,0,0); }
    void build() override {
        initDrawing();
        systems=app->systems();
        int active=0;
        std::vector<std::string> names;
        for (size_t i=0;i<systems.size();i++) {
            ids[systems[i]]=(int)i;
            names.push_back(shortSys(systems[i]->name));
            if (systems[i]==app->curSys) active=(int)i;
        }
        label("",16,10,874,19);
        control(L"STATIC",10,"",SS_OWNERDRAW|SS_NOTIFY,16,42,528,414);
        label("Click two systems to set the route. Double-click to open.",16,462,525);
        label("From",560,39,58); combo(12,names,active,622,39,272);
        label("To",560,72,58); combo(13,names,systems.size()>1?(active+1)%systems.size():0,622,72,272);
        button(14,"Add jump pair",560,107,160); button(15,"Open source",732,107,162);
        label("Routes and unpaired endpoints",560,146,368);
        control(L"LISTBOX",11,"",LBS_NOTIFY|LBS_NOINTEGRALHEIGHT|WS_TABSTOP|WS_BORDER|WS_HSCROLL|WS_VSCROLL,560,172,368,141);
        button(16,"Go to A",560,321,106); button(17,"Go to B",674,321,106); button(18,"Remove route",788,321,140);
        label("Node A",560,363,83); edit(20,"",646,363,282);
        label("Node B",560,394,83,25); edit(21,"",646,394,282);
        label("",560,427,225,26); button(22,"Rename pair",788,425,140);
        label("Target",560,466,82); combo(23,names,-1,646,466,135); button(24,"Set target",788,464,140);
        label("Orange nodes are outside the first system's network. Red markers indicate unresolved endpoints.",16,521,760);
        button(IDCANCEL,"Close",821,520,107);
        enable(14,!systems.empty()); enable(15,!systems.empty());
        refill(app->sel);
    }
    void selectRoute() {
        int n=selected();
        bool paired=n>=0 && links[n].b;
        for (int id:{16,18,20,21,22,23,24}) enable(id,n>=0);
        enable(17,paired);
        set(20,n>=0?links[n].a->name:"");
        set(21,paired?links[n].b->name:n>=0?links[n].other:"");
        set(25,paired?"Node B":"Other ID");
        set(26,n<0?"":paired?"IDs must be unique.":"Free node ID or 0 for none.");
        set(22,paired?"Rename pair":"Apply IDs");
        set(24,paired?"Move B":"Create return");
        select(23,paired?ids.at(app->sysOfEntity(links[n].b)):-1);
        InvalidateRect(item(10),nullptr,FALSE);
    }
    bool applyIds(JumpSpot sp) {
        auto na=value(20), nb=value(21);
        auto valid=[&](Sec* node, const std::string& id) {
            if (id.empty() || id=="0") return false;
            if (id==node->name) return true; // retain legacy ids containing apostrophes
            auto* existing=findByName(app->doc->root,id);
            return validIdChars(id) && (!existing || existing==sp.a || existing==sp.b);
        };
        if (!valid(sp.a,na) || (sp.b && !valid(sp.b,nb)) || lower(na)==lower(nb))
            return error("Use distinct unused IDs with letters, digits, underscores or hyphens. 0 is reserved.",20);
        if (!sp.b) {
            if (nb.empty()) nb="0";
            if (nb!="0") {
                for (auto& link:links) if (!link.b && link.a!=sp.a && lower(link.a->name)==lower(nb)) {
                    if (sp.b) return error("That destination ID is ambiguous.",21);
                    sp.b=link.a;
                    nb=sp.b->name;
                }
                if (!sp.b) return error("Choose another unpaired node's ID, enter 0, or use Create return.",21);
            }
        }
        if (sp.a->name==na && (!sp.b || sp.b->name==nb) && sp.a->val("OtherNode")==nb &&
            (!sp.b || sp.b->val("OtherNode")==na)) return true;
        app->pushUndo();
        sp.a->name=na; sp.a->setVal("OtherNode",nb);
        if (sp.b) {sp.b->name=nb; sp.b->setVal("OtherNode",na);}
        refreshDocument(app,app->sel);
        refill(sp.a);
        return true;
    }
    bool setTarget(JumpSpot sp) {
        int i=index(23);
        if (i<0) return error("Select a target system.",23);
        Sec* dst=systems[i];
        if (sp.b && dst==app->sysOfEntity(sp.b)) return error("B is already in that system.",23);
        if (sp.b && dst==app->sysOfEntity(sp.a)) return error("Select a different system from A.",23);
        remapJump(app,sp,dst);
        refreshDocument(app,app->sel);
        refill(sp.a);
        return true;
    }
    void refill(Sec* match=nullptr) {
        links=collectJumpSpots(app);
        component.resize(systems.size()); std::iota(component.begin(),component.end(),0);
        HWND lb=item(11);
        SendMessageW(lb,LB_RESETCONTENT,0,0);
        int pick=0,bad=0;
        for (size_t i=0;i<links.size();i++) {
            auto& edge=links[i];
            if (match && edge.b==match) std::swap(edge.a,edge.b);
            auto* a=app->sysOfEntity(edge.a);
            std::string name=shortSys(a->name);
            if (edge.b) {
                auto* b=app->sysOfEntity(edge.b);
                name+="  <>  "+shortSys(b->name);
                int x=component[ids[a]],y=component[ids[b]];
                std::replace(component.begin(),component.end(),y,x);
            } else { name+="  ->  missing"; bad++; }
            name+="   |   "+edge.a->name;
            if (edge.b) name+="  /  "+edge.b->name;
            if (match && (edge.a==match || edge.b==match)) pick=(int)i;
            SendMessageW(lb,LB_ADDSTRING,0,(LPARAM)App::u2w(name).c_str());
        }
        std::set<int> networks(component.begin(),component.end());
        set(19,std::to_string(systems.size())+" systems     /     "+std::to_string(links.size()-bad)+" routes     /     "+
            std::to_string(networks.size())+" connected groups     /     "+std::to_string(bad)+" unresolved");
        SendMessageW(lb,LB_SETHORIZONTALEXTENT,px(840),0);
        SendMessageW(lb,LB_SETCURSEL,pick,0);
        selectRoute();
    }
    void draw(DRAWITEMSTRUCT* ds) {
        using namespace Gdiplus;
        Graphics g(ds->hDC);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.Clear(Color(13,21,34));
        const int n=(int)systems.size();
        if (!n) return;
        float w=(float)ds->rcItem.right,h=(float)ds->rcItem.bottom;
        pos.resize(n);
        for (int i=0;i<n;i++) {
            double angle=6.283185307*i/n-(n>2?1.570796327:0);
            pos[i]={(float)(w/2+(n==1?0:w*.355)*cos(angle)),(float)(h/2+h*.338*sin(angle))};
        }
        std::map<std::pair<int,int>,std::vector<int>> paths;
        std::set<int> bad;
        for (size_t i=0;i<links.size();i++) {
            int a=ids[app->sysOfEntity(links[i].a)];
            if (!links[i].b) {bad.insert(a); continue;}
            int b=ids[app->sysOfEntity(links[i].b)];
            paths[std::minmax(a,b)].push_back((int)i);
        }
        for (auto& [ends,indices]:paths) {
            auto p=pos[ends.first],q=pos[ends.second];
            float dx=q.X-p.X,dy=q.Y-p.Y,len=std::max(1.f,std::hypot(dx,dy));
            for (int j=0;j<(int)indices.size();j++) {
                int k=indices[j];
                Pen pen(k==selected()?Color(255,242,153):ink(linkColor(links[k].a)),(k==selected()?3.f:1.7f)*scale);
                if (ends.first==ends.second) {
                    float r=px(14+5*j),side=p.Y<h/2?1.f:-1.f;
                    g.DrawEllipse(&pen,p.X-r,p.Y+(side-1)*r,2*r,2*r);
                } else {
                    float bend=(j-((int)indices.size()-1)*.5f)*px(24);
                    g.DrawBezier(&pen,p,PointF(p.X+dx/3-dy*bend/len,p.Y+dy/3+dx*bend/len),
                        PointF(q.X-dx/3-dy*bend/len,q.Y-dy/3+dx*bend/len),q);
                }
            }
        }
        Font font(L"Segoe UI",(float)px(13),FontStyleRegular,UnitPixel);
        StringFormat fmt; fmt.SetAlignment(StringAlignmentCenter); fmt.SetFormatFlags(StringFormatFlagsNoWrap);
        fmt.SetTrimming(StringTrimmingEllipsisCharacter);
        SolidBrush white(Color(235,241,255)),bg(Color(220,13,21,34));
        float r=px(11);
        for (int i=0;i<n;i++) {
            float x=pos[i].X,y=pos[i].Y;
            SolidBrush fill(component[i]==component.front()?Color(95,187,238):Color(246,153,65));
            g.FillEllipse(&fill,x-r,y-r,r*2,r*2);
            if (i==index(12)||i==index(13)) {
                Pen outline(i==index(12)?Color(255,245,174):Color(130,246,173),(float)px(2));
                g.DrawEllipse(&outline,x-r*1.4f,y-r*1.4f,r*2.8f,r*2.8f);
            }
            if (bad.count(i)) {SolidBrush marker(Color(255,80,80)); g.FillEllipse(&marker,x+r,y-r,r,r);}
            RectF text(x-px(68),y+px(18),(float)px(136),(float)px(21));
            g.FillRectangle(&bg,text);
            g.DrawString(App::u2w(shortSys(systems[i]->name)).c_str(),-1,&font,text,&fmt,&white);
        }
    }
    bool event(UINT m,WPARAM w,LPARAM l) override {
        if (m==WM_DRAWITEM && w==10) { draw((DRAWITEMSTRUCT*)l); return true; }
        if (m!=WM_COMMAND) return false;
        int id=LOWORD(w), code=HIWORD(w), k=selected();
        if (id==10 && (code==STN_CLICKED || code==STN_DBLCLK)) {
            POINT p; GetCursorPos(&p); ScreenToClient(item(10),&p);
            for (size_t i=0;i<pos.size();i++) if (hypot(p.x-pos[i].X,p.y-pos[i].Y)<px(24)) {
                if (code==STN_DBLCLK) { focusSystem(app,systems[i]); EndDialog(win,IDOK); return true; }
                select(target?13:12,(int)i); target=!target; InvalidateRect(item(10),nullptr,FALSE); break;
            }
        } else if (id==11 && code==LBN_SELCHANGE) selectRoute();
        else if ((id==12||id==13) && code==CBN_SELCHANGE) InvalidateRect(item(10),nullptr,FALSE);
        else if (id==22 && k>=0) applyIds(links[k]);
        else if (id==24 && k>=0) setTarget(links[k]);
        else if (id==14 && index(12)>=0 && index(13)>=0) {
            app->connectSystems(systems[index(12)],systems[index(13)]); refill(app->sel);
        } else if (id==15 && index(12)>=0) { focusSystem(app,systems[index(12)]); EndDialog(win,IDOK); }
        else if (k>=0 && (id==16 || id==17 || (id==11 && code==LBN_DBLCLK))) {
            Sec* e=id==17?links[k].b:links[k].a;
            if (e) {focusEntity(app,e); EndDialog(win,IDOK);}
        } else if (id==18 && k>=0) {
            if (MessageBoxW(win,links[k].b?L"Remove both endpoints of just this route?":L"Remove this unresolved endpoint?",title,MB_YESNO|MB_ICONQUESTION)==IDYES) {
                app->pushUndo(); eraseSection(links[k].a); if (links[k].b) eraseSection(links[k].b);
                refreshDocument(app,app->curSys); refill();
            }
        } else return false;
        return true;
    }
};
