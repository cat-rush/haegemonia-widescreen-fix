// These lists are modal. Resolve the selected section before dismissing, then
// focus the inspector only after the editor has been enabled again.
struct ReportForm : Form {
    struct Target { Sec* section; std::string field; };
    std::vector<Target> targets;
    Target chosen{};
    ReportForm(App* a,const wchar_t* caption) : Form(a,caption,956,462) {}
    void table(std::initializer_list<std::pair<const char*,int>> headings) {
        HWND h=control(WC_LISTVIEWW,10,"",WS_BORDER|WS_TABSTOP|LVS_REPORT|LVS_SINGLESEL|LVS_SHOWSELALWAYS|LVS_NOSORTHEADER,16,54,width-32,302);
        ListView_SetExtendedListViewStyle(h,LVS_EX_FULLROWSELECT|LVS_EX_DOUBLEBUFFER|LVS_EX_LABELTIP);
        int i=0;
        for (auto& [caption,w]:headings) {
            auto t=App::u2w(caption);
            LVCOLUMNW col{}; col.mask=LVCF_TEXT|LVCF_WIDTH; col.pszText=t.data(); col.cx=px(w);
            ListView_InsertColumn(h,i++,&col);
        }
        button(IDOK,"Go to selection",width-268,height-43,140);
        button(IDCANCEL,"Close",width-114,height-43,98);
    }
    void add(Sec* s,const std::string& field,std::initializer_list<std::string> text) {
        int i=(int)targets.size(), j=0;
        targets.push_back({s,field});
        for (auto& v:text) {
            auto str=App::u2w(v);
            LVITEMW cell{}; cell.mask=LVIF_TEXT; cell.iItem=i; cell.iSubItem=j; cell.pszText=str.data();
            if (!j) ListView_InsertItem(item(10),&cell); else ListView_SetItem(item(10),&cell);
            j++;
        }
        if (!i) ListView_SetItemState(item(10),0,LVIS_SELECTED|LVIS_FOCUSED,LVIS_SELECTED|LVIS_FOCUSED);
    }
    bool accept() override {
        int i=ListView_GetNextItem(item(10),-1,LVNI_SELECTED);
        if (i<0 || i>=(int)targets.size()) return false;
        chosen=targets[i];
        return true;
    }
    bool event(UINT m,WPARAM,LPARAM l) override {
        if (m==WM_NOTIFY && ((NMHDR*)l)->hwndFrom==item(10) && ((NMHDR*)l)->code==NM_DBLCLK) {
            if (accept()) EndDialog(win,IDOK);
            return true;
        }
        return false;
    }
    void run() {
        if (!show()) return;
        auto* s=chosen.section ? chosen.section : app->doc->root;
        if (s->parent && (s->name=="PointLight" || s->name=="Name")) {
            chosen.field=s->name+"."+chosen.field;
            s=s->parent;
        }
        if (app->sysOfEntity(s)) focusEntity(app,s);
        else if (s->val("Base")=="SolarSystem" && s->name!="HyperSpace") focusSystem(app,s);
        else {
            app->sysOnlyView=false;
            SendMessageW(app->chkSysOnly,BM_SETCHECK,BST_UNCHECKED,0);
            refreshDocument(app,s);
        }
        for (int i=0;i<(int)app->rows.size();i++) if (app->rows[i].fname==chosen.field) {
            layoutInspector(app,std::max(0,i*30-60));
            SetFocus(app->rows[i].ed);
            return;
        }
        SetFocus(app->hTree);
    }
};

struct ValidationForm : ReportForm {
    std::vector<Issue> issues;
    ValidationForm(App* a, std::vector<Issue> v) : ReportForm(a,L"Map validation"),issues(std::move(v)) {}
    void build() override {
        std::stable_sort(issues.begin(),issues.end(),[](const Issue& x,const Issue& y){return x.error>y.error;});
        int n=std::count_if(issues.begin(),issues.end(),[](const Issue& i){return i.error;});
        label(std::to_string(n)+" errors   /   "+std::to_string(issues.size()-n)+" warnings     —     Double-click an issue to edit it.",16,15,900);
        table({{"Severity",78},{"System / section",138},{"Object",146},{"Property",144},{"Issue",390}});
        for (auto& i:issues) {
            Sec* s=i.target;
            auto* sys=app->sysOfEntity(s);
            std::string scope=sys?shortSys(sys->name):s && s->parent?s->parent->name:"Map";
            add(s,i.field,{i.error?"Error":"Warning",scope,s?s->name:"",i.field,i.msg});
        }
        label("Errors block save and deployment. Warnings can be intentional, especially on scripted maps.",16,371,910);
    }
};

struct PlayerStats {
    Sec *empire=nullptr,*home=nullptr;
    std::string id,types;
    double population=0,capacity=0,salvage=0,nearest=-1,quality=0;
    int worlds=0,qualityCount=0;
};

static std::vector<PlayerStats> compareStarts(App* a,double radius) {
    std::vector<PlayerStats> rows;
    Sec* root=a->doc->root;
    Sec* em=root->sub("Empires"), *types=root->sub("Planet types");
    std::set<Sec*> jumps;
    for (auto& spot:collectJumpSpots(a)) if (spot.b) {jumps.insert(spot.a); jumps.insert(spot.b);}
    for (auto& id:root->vals("PlayerEmpireName")) {
        PlayerStats p; p.id=id; p.empire=em?em->sub(id):nullptr;
        for (auto* sys:a->systems()) {
            std::vector<Ent> objects;
            a->collectEnts(sys,objects);
            std::vector<const Ent*> owned;
            for (auto& e:objects) {
                if (lower(e.owner)!=lower(id) || (e.base!="Planet" && e.base!="PlanetMoon")) continue;
                double pop=atof(e.sec->val("Population").c_str());
                if (pop<=0) continue;
                if (!p.home || pop>atof(p.home->val("Population").c_str())) p.home=e.sec;
                owned.push_back(&e); p.worlds++; p.population+=pop;
                auto t=e.sec->val("Type");
                if (!p.types.empty()) p.types+=", ";
                p.types+=t;
                auto* type=types?types->sub(t):nullptr;
                if (type) {
                    auto* race=p.empire?type->sub(p.empire->val("Race")):nullptr;
                    if (!race) race=type->sub(e.sec->val("Race"));
                    if (race && race->hasKey("PopulationModifier")) {
                        p.quality+=atof(race->val("PopulationModifier").c_str()); ++p.qualityCount;
                    }
                }
            }
            if (owned.empty()) continue;
            // Count each resource once for this player, even in overlapping colony radii.
            for (auto& e:objects) {
                bool jump=jumps.count(e.sec)!=0;
                bool mine=e.base.rfind("MineableAsteroid",0)==0;
                if (!jump && !mine && e.base.rfind("Wreck",0)!=0) continue;
                double d=1e30;
                for (auto* world:owned) d=std::min(d,std::hypot((double)e.x-world->x,(double)e.y-world->y,(double)e.z-world->z));
                if (jump) {if (p.nearest<0 || d<p.nearest) p.nearest=d;}
                else if (d<=radius) {
                    if (mine) p.capacity+=atof(e.sec->val("Capacity").c_str());
                    else p.salvage+=atof(e.sec->val("Money").c_str());
                }
            }
        }
        rows.push_back(p);
    }
    return rows;
}

struct BalanceForm : ReportForm {
    BalanceForm(App* a):ReportForm(a,L"Starting balance") {}
    void build() override {
        label("Resource radius",16,14,130);
        combo(11,{"10000","25000","50000","100000"},1,155,14,110);
        label("Static starting positions. Scripts and lobby overrides may change the actual start.",288,14,639);
        table({{"Player",86},{"Team",64},{"Money",78},{"Worlds",64},{"Population",93},{"Quality %",84},{"Mine cap.",90},{"Salvage",75},{"Jump dist.",96},{"Planet types",170}});
        label("Quality = average population modifier for the empire race (planet race for selectable). Jump = nearest paired endpoint in 3D.",16,361,924);
        label("Mine capacity and wreck money count each object once per player near populated worlds. Double-click to visit the largest colony.",16,385,924);
        fill();
    }
    void fill() {
        ListView_DeleteAllItems(item(10)); targets.clear();
        for (auto& p:compareStarts(app,atof(value(11).c_str()))) {
            add(p.home?p.home:p.empire,p.home?"Population":"Money",{p.id,p.empire?p.empire->val("Team"):"-",
                p.empire?p.empire->val("Money"):"-",std::to_string(p.worlds),fmtN(p.population),
                p.qualityCount?fmtN(p.quality/p.qualityCount):"-",fmtN(p.capacity),fmtN(p.salvage),
                p.nearest>=0?fmtN(p.nearest):"-",p.types});
        }
    }
    bool event(UINT m,WPARAM w,LPARAM l) override {
        if (m==WM_COMMAND && LOWORD(w)==11 && HIWORD(w)==CBN_SELCHANGE) {fill(); return true;}
        return ReportForm::event(m,w,l);
    }
};
