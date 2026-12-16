static std::string idPart(std::string s) {
    for (char& c : s) if (!isalnum((unsigned char)c) && c!='-') c='_';
    return s;
}

static bool systemNameAvailable(App* a, const std::string& name, Sec* except=nullptr) {
    if (!validLeaf(name) || !plainText(name) || name.size()>48 || name.find_first_of("[]#;,={}")!=std::string::npos ||
        lower(name)=="hyperspace" || shortSys(name)!=name) return false;
    for (auto* sys : a->systems()) if (sys!=except && lower(shortSys(sys->name))==lower(name)) return false;
    return true;
}

static std::string nextSystemName(App* a, std::string stem="System") {
    for (int i=1;;i++) {
        std::string s=stem+std::to_string(i);
        if (systemNameAvailable(a,s)) return s;
    }
}

static void frameSystem(App* a, Sec* sys) {
    RECT rc{}; GetClientRect(a->hCanvas,&rc);
    double radius=25000;
    std::vector<Ent> ents;
    a->collectEnts(sys,ents);
    for (auto& e:ents) if (glyphR(e.base)) radius=std::max(radius,std::max(fabs((double)e.x),fabs((double)e.y)));
    a->panX=a->panY=0;
    a->zoom=(float)std::max(0.0005,0.43*std::min(rc.right,rc.bottom)/radius);
}

static void focusSystem(App* a, Sec* sys) {
    a->curSys=sys;
    frameSystem(a,sys);
    refreshDocument(a,sys);
}

static void attachSystem(App* a, std::unique_ptr<Sec> sys) {
    a->pushUndo();
    auto* ss=ensureSection(a->doc->root,"Solar systems");
    if (!ss->hasKey("Version")) ss->setVal("Version","2");
    sys->parent=ss;
    sys->order=0;
    auto it=std::find(ss->secs.begin(),ss->secs.end(),ss->sub("HyperSpace"));
    ss->secs.insert(it,sys.get());
    markDirty(ss);
    focusSystem(a,sys.release());
}

static void eraseSection(Sec* s) {
    auto& v=s->parent->secs;
    v.erase(std::find(v.begin(),v.end(),s));
    markDirty(s->parent);
    delete s;
}

static bool removeSystem(App* a, Sec* sys, HWND parent) {
    if (a->systems().size()<=1) {
        MessageBoxW(parent,L"Keep at least one system in the map.",L"Systems",MB_ICONWARNING); return false;
    }
    std::set<std::string> nodes;
    for (auto* e:a->entitiesOf(sys)) if (canonicalBase(e->val("Base"))=="JumpNode") nodes.insert(lower(e->name));
    std::vector<Sec*> peers;
    for (auto* other:a->systems()) if (other!=sys) for (auto* e:a->entitiesOf(other))
        if (canonicalBase(e->val("Base"))=="JumpNode" && nodes.count(lower(e->val("OtherNode")))) peers.push_back(e);
    auto msg="Delete "+sys->name+", all its contents and "+std::to_string(peers.size())+" linked endpoints in other systems?";
    if (!testMode() && MessageBoxW(parent,App::u2w(msg).c_str(),L"Delete system",MB_YESNO|MB_ICONQUESTION)!=IDYES) return false;
    a->pushUndo();
    auto* root=a->doc->root;
    auto start=lower(root->val("PlayerSolarSystem"));
    if (start==lower(sys->name) || start==lower(shortSys(sys->name))) root->setVal("PlayerSolarSystem","");
    for (auto* e:peers) eraseSection(e);
    eraseSection(sys);
    focusSystem(a,a->systems().front());
    return true;
}

static void renameSystem(App* a, Sec* sys, const std::string& name) {
    auto old=shortSys(sys->name);
    if (name==old) return;
    a->pushUndo();
    auto* root=a->doc->root;
    auto start=lower(root->val("PlayerSolarSystem"));
    if (start==lower(sys->name)) root->setVal("PlayerSolarSystem",name+" system");
    else if (start==lower(old)) root->setVal("PlayerSolarSystem",name);
    // Preserve entity ids: mission scripts and reciprocal OtherNode values can refer to them.
    auto* ents=sys->sub("Entities");
    auto* sun=ents ? ents->sub(sys->val("Sun")) : nullptr;
    if (sun && sun->sub("Name") && lower(sun->sub("Name")->val("english"))==lower(old)) {
        setLabel(sun,name);
        for (auto* e:ents->secs) if (lower(e->val("OrbitsAround"))==lower(old)) e->setVal("OrbitsAround",name);
    }
    sys->name=name+" system";
    setLabel(sys,name);
    for (auto& pair:collectJumpSpots(a)) if (pair.b) {
        auto* from=a->sysOfEntity(pair.a); auto* to=a->sysOfEntity(pair.b);
        if (from!=sys && to!=sys) continue;
        auto x=shortSys(from->name), y=shortSys(to->name);
        setLabel(pair.a,x+" >> "+y); setLabel(pair.b,y+" >> "+x);
    }
    focusSystem(a,sys);
}

static std::unique_ptr<Sec> duplicateSystem(App* a, Sec* src, const std::string& name) {
    std::unique_ptr<Sec> copy(src->clone());
    copy->name=name+" system";
    setLabel(copy.get(),name);
    auto* ents=ensureSection(copy.get(),"Entities");
    std::map<std::string,std::string> ids;
    auto oldSun=lower(copy->val("Sun"));
    std::string oldLabel;
    for (auto* e:a->entitiesOf(copy.get())) {
        if (canonicalBase(e->val("Base"))=="JumpNode") { eraseSection(e); continue; }
        auto old=lower(e->name);
        std::string base=idPart(name)+"_"+idPart(e->name), id=base;
        for (int n=2;findByName(a->doc->root,id) || ents->sub(id);n++) id=base+"_"+std::to_string(n);
        ids[old]=id;
        e->name=id;
        if (old==oldSun) {
            copy->setVal("Sun",id);
            if (auto* nm=e->sub("Name")) oldLabel=lower(nm->val("english"));
            setLabel(e,name);
        }
    }
    for (auto* e:ents->secs) {
        auto orbit=lower(e->val("OrbitsAround"));
        if (!orbit.empty() && (orbit==oldSun || orbit==oldLabel)) e->setVal("OrbitsAround",name);
        auto target=ids.find(lower(e->val("DeployedTo")));
        if (target!=ids.end()) e->setVal("DeployedTo",target->second);
    }
    return copy;
}

struct Draft {
    std::string name, star="Sun", background="Background4";
    int seed=1, planets=0, moons=0, rings=0, mines=0, wrecks=0, capacity=10000;
    int inner=16000, outer=60000, spacing=5500, z=1500, small=1200, large=3500;
    std::vector<std::string> homes;
};

// Build off-document: an infeasible request never attaches a partially generated system.
static std::unique_ptr<Sec> generateSystem(App* a, const Draft& d, std::string& error) {
    auto fail=[&](const std::string& s)->std::unique_ptr<Sec>{error=s; return nullptr;};
    if (!systemNameAvailable(a,d.name)) return fail("Use a unique system name (up to 48 ASCII characters, without the ' system' suffix). ");
    if (d.inner>=d.outer || d.small>d.large) return fail("Check the orbit and diameter ranges.");
    if ((d.moons && !d.planets) || d.rings>d.planets || d.planets<(int)d.homes.size())
        return fail("Add enough planets for the requested homes, moons and rings.");
    auto* types=a->doc->root->sub("Planet types");
    std::vector<Sec*> options;
    if (types) for (auto* t:types->secs) if (t->sub("PlanetModelInfo") && !t->sub("PlanetModelInfo")->secs.empty()) options.push_back(t);
    if (d.planets && options.empty()) return fail("No usable planet models in this map.");
    std::mt19937 rng(d.seed);
    auto number=[&](int low,int high){return std::uniform_int_distribution<int>(low,high)(rng);};
    auto sys=std::make_unique<Sec>(d.name+" system");
    sys->setVal("Base","SolarSystem"); sys->setVals("Ambient",{"100","90","75"});
    setLabel(sys.get(),d.name);
    auto* light=sys->addSub("PointLight");
    light->setVals("Position",{"0","0","10000"}); light->setVals("Diffuse",{"255","230","210"});
    light->setVals("Specular",{"240","200","245"});
    auto* ents=sys->addSub("Entities");
    struct Point { double x=0,y=0,z=0,r=0; };
    std::vector<Point> occupied, centers;
    auto entity=[&](const std::string& base,const std::string& suffix,Point p,std::string scale) {
        auto stem=idPart(d.name)+"_"+suffix, id=stem;
        for (int i=2;findByName(a->doc->root,id)||ents->sub(id);++i) id=stem+"_"+std::to_string(i);
        auto* e=ents->addSub(id);
        e->setVal("Base",base); e->setVal("Owner","NONE");
        e->setVals("Pos",{fmtN(p.x),fmtN(p.y),fmtN(p.z)});
        e->setVals("Rot",{"0","0","0","0"}); e->setVals("Scale",{scale,scale,scale});
        return e;
    };
    entity(d.background,"background",{},"100")->setVal("Race","NONE");
    auto* star=entity(d.star,"sun",{},defaultScale(d.star));
    setLabel(star,d.name); sys->setVal("Sun",star->name);
    auto place=[&](Point& p, const Point* parent) {
        for (int attempt=0;attempt<600;attempt++) {
            double angle=number(0,35999)*3.14159265358979/18000.;
            int minOrbit=parent ? std::max(d.spacing,(int)(parent->r+p.r+500)) : d.inner;
            double radius=number(minOrbit,parent ? minOrbit+3500 : d.outer);
            p.x=std::round((parent?parent->x:0)+cos(angle)*radius);
            p.y=std::round((parent?parent->y:0)+sin(angle)*radius);
            p.z=number(-d.z,d.z);
            double dist=hypot(p.x,p.y);
            if (dist<d.inner || dist>d.outer) continue;
            if (std::any_of(occupied.begin(),occupied.end(),[&](Point q){
                return hypot(p.x-q.x,p.y-q.y)<std::max((double)d.spacing,p.r+q.r+250);
            })) continue;
            occupied.push_back(p); return true;
        }
        return false;
    };
    const std::string crowded="Could not fit that layout. Reduce counts or separation, widen the orbit band or change the seed.";
    std::vector<std::string> labels;
    for (int i=0;i<d.planets+d.moons;i++) {
        bool moon=i>=d.planets, home=i<(int)d.homes.size();
        int parent=moon?(i-d.planets)%d.planets:0;
        int diameter=moon ? number(350,900) : number(d.small,d.large);
        Point p; p.r=diameter/2.;
        if (!place(p,moon?&centers[parent]:nullptr)) return fail(crowded);
        std::string label=d.name+(moon?" Moon ":" ")+std::to_string(moon?i-d.planets+1:i+1);
        Sec* type=options[number(0,(int)options.size()-1)];
        std::string prefer=moon?"lifeless":home?"plains":i>=d.planets-d.rings?"gas_giant":"";
        for (auto* t:options) if (lower(t->name)==prefer) type=t;
        auto& models=type->sub("PlanetModelInfo")->secs;
        auto* e=entity(moon?"PlanetMoon":"Planet",(moon?"moon":"planet")+std::to_string(i+1),p,fmtN(diameter/200.));
        setLabel(e,label); e->setVal("Type",type->name);
        e->setVal("PlanetModelInfoName",models[number(0,(int)models.size()-1)]->name);
        e->setVal("Diameter",std::to_string(diameter)); e->setVal("Population",home?"3000":"0");
        e->setVal("Race",home?"Human":"NONE"); if (home) e->setVal("Owner",d.homes[i]);
        e->setVal("OrbitsAround",moon?labels[parent]:d.name);
        auto* rot=e->addSub("AutoRotation"); rot->setVal("RotateSpeed","1"); rot->setVals("RotateAxis",{"0","0","1"});
        if (!moon) {
            centers.push_back(p); labels.push_back(label);
            if (i>=d.planets-d.rings) entity("SaturnRing","ring"+std::to_string(i+1),p,fmtN(diameter/65.));
        }
    }
    for (int i=0;i<d.mines+d.wrecks;i++) {
        Point p; if (!place(p,nullptr)) return fail(crowded);
        bool mine=i<d.mines;
        auto base=std::string(mine?"MineableAsteroid":"Wreck")+std::to_string(number(1,mine?4:3));
        auto* e=entity(base,"resource"+std::to_string(i+1),p,"1");
        e->setVal(mine?"Capacity":"Money",mine?std::to_string(d.capacity):"1000");
    }
    return sys;
}

struct DraftForm : Form {
    DraftForm(App* a) : Form(a,L"Draft system",750,480) {}
    struct Field { const char* label; int Draft::*member; int min,max; };
    const Field fields[12] = {
        {"Planets",&Draft::planets,0,60},{"Moons",&Draft::moons,0,100},{"Rings",&Draft::rings,0,60},
        {"Mineables",&Draft::mines,0,150},{"Wrecks",&Draft::wrecks,0,100},{"Capacity each",&Draft::capacity,1,10000000},
        {"Inner radius",&Draft::inner,10000,69000},{"Outer radius",&Draft::outer,11000,70000},
        {"Min. separation",&Draft::spacing,500,50000},{"Max. |Z|",&Draft::z,0,15000},
        {"Min. diameter",&Draft::small,500,10000},{"Max. diameter",&Draft::large,500,10000}};
    Draft d;
    std::vector<std::string> players;
    void build() override {
        d.planets=7; d.moons=3; d.rings=1; d.mines=12; d.wrecks=4;
        label("System name",16,16,118); edit(10,nextSystemName(app),140,16,242);
        label("Sun",16,51,52); combo(11,{"Sun","BlueSun","RedSun","RedSunFlare","RedSun_big"},0,64,51,120);
        std::vector<std::string> bg;
        for (int i=1;i<=13;i++) bg.push_back("Background"+std::to_string(i));
        combo(12,bg,3,196,51,186);
        for (int i=0;i<12;i++) {
            int x=16+(i/6)*190, y=98+(i%6)*36;
            label(fields[i].label,x,y,106); edit(20+i,std::to_string(d.*fields[i].member),x+108,y,68,true);
        }
        players=app->doc->root->vals("PlayerEmpireName");
        std::vector<std::string> opts{"None","One per player"}; opts.insert(opts.end(),players.begin(),players.end());
        label("Home planets",16,324,119); combo(13,opts,0,140,324,242);
        label("Seed",16,363,74); edit(14,"1",95,363,96,true); button(15,"Reroll",201,361,80); button(16,"Preview",290,361,92);
        label("Preview   /   X, Y, Z",410,12,320);
        control(L"LISTBOX",17,"",WS_BORDER|WS_VSCROLL|LBS_NOINTEGRALHEIGHT,410,42,322,341);
        label("Radius and separation use the XY plane. Rings share their planet's position. Same seed + settings repeat the layout.",16,397,720);
        footer("Add system");
        generate(false);
    }
    bool generate(bool apply) {
        d.name=value(10); d.star=value(11); d.background=value(12);
        if (!intValue(value(14),0,2147483647,d.seed)) return error("Use a seed from 0 to 2147483647.",14);
        for (int i=0;i<12;i++) {
            auto f=fields[i];
            if (!intValue(value(20+i),f.min,f.max,d.*f.member))
                return error(std::string(f.label)+": use "+std::to_string(f.min)+" to "+std::to_string(f.max)+".",20+i);
        }
        d.homes.clear();
        if (index(13)==1) d.homes=players;
        else if (index(13)>1) d.homes.push_back(players[index(13)-2]);
        std::string why;
        auto sys=generateSystem(app,d,why);
        SendMessageW(item(17),LB_RESETCONTENT,0,0);
        if (!sys) return error(why);
        if (apply) attachSystem(app,std::move(sys));
        else for (auto* e:app->entitiesOf(sys.get())) {
            std::string row=e->val("Base")+"   "+joinComma(e->vals("Pos"));
            if (e->val("Owner")!="NONE") row+="   "+e->val("Owner");
            SendMessageW(item(17),LB_ADDSTRING,0,(LPARAM)App::u2w(row).c_str());
        }
        return true;
    }
    bool accept() override { return generate(true); }
    bool event(UINT m,WPARAM w,LPARAM) override {
        if (m!=WM_COMMAND || HIWORD(w)!=BN_CLICKED || (LOWORD(w)!=15 && LOWORD(w)!=16)) return false;
        if (LOWORD(w)==15) set(14,std::to_string(GetTickCount()%2147483647));
        generate(false); return true;
    }
};

struct SystemManager : Form {
    SystemManager(App* a) : Form(a,L"Systems",562,343) {}
    std::vector<Sec*> systems;
    Sec* current() {
        int i=(int)SendMessageW(item(10),LB_GETCURSEL,0,0);
        return i<0 || i>=(int)systems.size()?nullptr:systems[i];
    }
    void build() override {
        label("Systems  /  entities",16,12,236);
        control(L"LISTBOX",10,"",WS_BORDER|WS_VSCROLL|WS_TABSTOP|LBS_NOTIFY|LBS_NOINTEGRALHEIGHT,16,42,242,244);
        label("New name",278,12,260); edit(11,"",278,42,268);
        button(12,"Add empty",278,81,127); button(13,"Duplicate",418,81,128);
        button(14,"Rename",278,119,127); button(15,"Delete",418,119,128);
        button(16,"Draft from constraints...",278,157,268);
        label("Duplicates keep local bodies and owners",278,202,270);
        label("and start without jump routes.",278,223,270);
        label("Each operation is one undo step.",278,261,270);
        button(IDOK,"Go to system",278,301,132); button(IDCANCEL,"Close",418,301,128);
        refill();
    }
    void refill() {
        systems=app->systems();
        SendMessageW(item(10),LB_RESETCONTENT,0,0);
        int i=0,sel=0;
        for (auto* s:systems) {
            auto txt=shortSys(s->name)+"  ("+std::to_string(app->entitiesOf(s).size())+")";
            SendMessageW(item(10),LB_ADDSTRING,0,(LPARAM)App::u2w(txt).c_str());
            if (s==app->curSys) sel=i;
            ++i;
        }
        SendMessageW(item(10),LB_SETCURSEL,sel,0);
        enable(15,systems.size()>1);
        set(11,nextSystemName(app));
    }
    bool accept() override { if (current()) focusSystem(app,current()); return true; }
    bool event(UINT m,WPARAM w,LPARAM) override {
        if (m!=WM_COMMAND) return false;
        int id=LOWORD(w);
        auto* sys=current();
        if (id==10 && HIWORD(w)==LBN_DBLCLK) { accept(); EndDialog(win,IDOK); return true; }
        if (id==10 && HIWORD(w)==LBN_SELCHANGE && sys) { set(11,shortSys(sys->name)); return true; }
        if (id<12 || id>16 || HIWORD(w)!=BN_CLICKED) return false;
        auto name=value(11);
        if (id==16) { if (!DraftForm(app).show(win)) return true; }
        else if (id==15 && sys) { if (!removeSystem(app,sys,win)) return true; }
        else if (!systemNameAvailable(app,name,id==14?sys:nullptr)) return error("Enter a unique short system name without the ' system' suffix.",11);
        else if (id==14 && sys) renameSystem(app,sys,name);
        else if (id==13 && sys) attachSystem(app,duplicateSystem(app,sys,name));
        else if (id==12) {
            Draft d; d.name=name; std::string why;
            auto fresh=generateSystem(app,d,why);
            if (!fresh) return error(why);
            attachSystem(app,std::move(fresh));
        }
        refill(); return true;
    }
};
