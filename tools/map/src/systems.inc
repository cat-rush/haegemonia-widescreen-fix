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
        // Older editor maps used the star's display name. Keep the actual entity id stable.
        for (auto* e:ents->secs) if (lower(e->val("OrbitsAround"))==lower(old) && !ents->sub(old))
            e->setVal("OrbitsAround",sun->name);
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
        auto kind=canonicalBase(e->val("Base"));
        if (kind=="JumpNode") { eraseSection(e); continue; }
        if (worldBase(kind) && !validScale(e)) sizeWorld(e);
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
        if (auto parent=ids.find(orbit); parent!=ids.end()) e->setVal("OrbitsAround",parent->second);
        else if (!orbit.empty() && orbit==oldLabel) e->setVal("OrbitsAround",copy->val("Sun"));
        auto target=ids.find(lower(e->val("DeployedTo")));
        if (target!=ids.end()) e->setVal("DeployedTo",target->second);
    }
    return copy;
}

struct Draft {
    std::string name, star="Any sun", background="Any background";
    int seed=freshSeed(), planets=0, moons=0, rings=0, mines=0, wrecks=0, capacity=10000;
    int inner=16000, outer=78000, spacing=5000, z=1500, small=1200, large=9500;
    int layout=0, naming=0;
    enum FieldStyle { Mixed, Clouds, Belts };
    enum Storm { None, Rare, Cloud, Nebula };
    int fields=0, fieldStyle=Mixed, storm=None;
    std::vector<std::string> homes;
};

struct DraftPoint { double x=0,y=0,z=0,r=0; };
#include "fields.inc"

// Build off-document: an infeasible request never attaches a partially generated system.
static std::unique_ptr<Sec> generateSystem(App* a, const Draft& d, std::string& error) {
    auto fail=[&](const std::string& s)->std::unique_ptr<Sec>{error=s; return nullptr;};
    if (!systemNameAvailable(a,d.name)) return fail("Use a unique system name (up to 48 ASCII characters, without the ' system' suffix). ");
    if (d.inner>=d.outer || d.small>d.large) return fail("Check the orbit and diameter ranges.");
    if ((d.moons && !d.planets) || d.rings>d.planets || d.planets<(int)d.homes.size())
        return fail("Add enough planets for the requested homes, moons and rings.");
    auto* definitions=a->doc->root->sub("Empires");
    for (const auto& id:d.homes) {
        auto* empire=definitions?definitions->sub(id):nullptr;
        if (!empire || specialEmpire(id) || empire->val("IsRealEmpire")!="1" || empire->val("IsRandomEmpire")=="1")
            return fail("Invalid player for a home world: "+id+". Check General settings.");
    }
    auto* types=a->doc->root->sub("Planet types");
    std::vector<Sec*> options;
    if (types) for (auto* t:types->secs) if (t->sub("PlanetModelInfo") && !t->sub("PlanetModelInfo")->secs.empty()) options.push_back(t);
    if (d.planets && options.empty()) return fail("No usable planet models in this map.");
    std::mt19937 rng(d.seed);
    auto number=[&](int low,int high){return std::uniform_int_distribution<int>(low,high)(rng);};
    const double tau=6.283185307179586;
    auto angle=[&](){return number(0,35999)*tau/36000;};
    const int layout=d.layout?d.layout:number(1,3);
    const double axis=angle();
    const double arc=number(135,225)*tau/360.;
    const double offset=std::min(105000.,d.outer*(layout==2?number(60,88):layout==1?number(0,28):0)/100.);
    using Point=DraftPoint;
    const Point origin{round(-cos(axis)*offset),round(-sin(axis)*offset)};
    static const char* stars[]={"Sun","Sun","Sun","BlueSun","RedSun","RedSunFlare","RedSun_big"};
    std::string starBase=d.star=="Any sun"?stars[number(0,ARRAYSIZE(stars)-1)]:d.star;
    std::string bg=d.background=="Any background"?"Background"+std::to_string(number(1,13)):d.background;
    auto sys=std::make_unique<Sec>(d.name+" system");
    sys->setVal("Base","SolarSystem"); sys->setVals("Ambient",{"100","90","75"});
    setLabel(sys.get(),d.name);
    auto* light=sys->addSub("PointLight");
    light->setVals("Position",{fmtN(origin.x),fmtN(origin.y),"10000"}); light->setVals("Diffuse",{"255","230","210"});
    if (starBase=="BlueSun") light->setVals("Diffuse",{"190","216","255"});
    if (starBase.rfind("RedSun",0)==0) light->setVals("Diffuse",{"255","180","145"});
    light->setVals("Specular",{"240","200","245"});
    auto* ents=sys->addSub("Entities");
    std::vector<Point> occupied, centers;
    auto entity=[&](const std::string& base,const std::string& suffix,Point p,std::string scale="") {
        auto stem=idPart(d.name)+"_"+suffix, id=stem;
        for (int i=2;findByName(a->doc->root,id)||ents->sub(id);++i) id=stem+"_"+std::to_string(i);
        auto* e=ents->addSub(id);
        e->setVal("Base",base); e->setVal("Owner","NONE");
        e->setVals("Pos",{fmtN(p.x),fmtN(p.y),fmtN(p.z)});
        e->setVals("Rot",{"0","0","0","0"});
        if (!worldBase(base)) setScale(e,scale.empty()?defaultScale(base):scale);
        return e;
    };
    entity(bg,"background",{})->setVal("Race","NONE");
    auto* star=entity(starBase,"sun",origin);
    setLabel(star,d.name); sys->setVal("Sun",star->name);
    // Prefer open space for worlds. Moons and resource groups instead sample a
    // small neighborhood of their parent/anchor, with the same hard constraints.
    auto place=[&](Point& p, const Point* anchor, bool spread=false) {
        double best=-1;
        for (int attempt=0;attempt<600 && (attempt<12 || best<0);attempt++) {
            const Point& center=anchor?*anchor:origin;
            double theta=angle();
            int innerRadius=d.inner,outerRadius=d.outer;
            if (anchor) {
                innerRadius=std::max(d.spacing,(int)ceil(anchor->r+p.r+500));
                outerRadius=innerRadius+std::max(1600,d.spacing/2);
            } else if (attempt<300) {
                if (layout==2) theta=axis+(theta/tau-.5)*arc;
                if (layout==3) innerRadius+=int((outerRadius-innerRadius)*.55);
            }
            int radius=number(innerRadius,outerRadius);
            Point candidate{round(center.x+cos(theta)*radius),round(center.y+sin(theta)*radius),0,p.r};
            if (fabs(candidate.x)>119000 || fabs(candidate.y)>119000) continue;
            double dist=hypot(candidate.x-origin.x,candidate.y-origin.y);
            if (dist<d.inner || dist>d.outer) continue;
            double clearance=1e9;
            for (const auto& q:occupied) {
                double gap=hypot(candidate.x-q.x,candidate.y-q.y)-std::max((double)d.spacing,p.r+q.r+250);
                clearance=std::min(clearance,gap);
                if (clearance<0) break;
            }
            if (clearance<0 || clearance<=best) continue;
            p=candidate; best=clearance;
            if (!spread || occupied.empty()) break;
        }
        if (best<0) return false;
        if (anchor) {
            int z=(int)anchor->z, width=std::min(700,d.z);
            p.z=number(std::max(-d.z,z-width),std::min(d.z,z+width));
        } else if (!spread || number(0,2)==0) p.z=number(-d.z,d.z);
        occupied.push_back(p); return true;
    };
    const std::string crowded="Could not fit that layout. Reduce counts or separation, widen the orbit band or change the seed.";
    std::vector<Sec*> worlds;
    std::vector<int> moonCounts;
    WorldNames names(a->doc->root,d.name,d.seed,d.naming);
    for (int i=0;i<d.planets+d.moons;i++) {
        bool moon=i>=d.planets, home=i<(int)d.homes.size();
        bool ringed=!moon && i>=d.planets-d.rings;
        int parent=0;
        if (moon) {
            // Larger planets tend to have several moons in the reference maps.
            std::vector<double> weights;
            for (auto& center:centers) weights.push_back(center.r*center.r);
            parent=std::discrete_distribution<int>(weights.begin(),weights.end())(rng);
        }
        bool giant=!moon && !home && (ringed || (d.large>=4000 && number(1,9)==1));
        static const char* moonTypes[]={"rocky","lifeless","desert","rocky","lifeless","ocean","acid","arctic","volcanic","plains","forest"};
        std::string prefer=moon?moonTypes[number(0,ARRAYSIZE(moonTypes)-1)]:home?"plains":giant?"gas_giant":"";
        auto* type=options[number(0,(int)options.size()-1)];
        if (prefer.empty() && lower(type->name)=="gas_giant") prefer="terran";
        for (auto* t:options) if (lower(t->name)==prefer) type=t;
        int low=giant?std::clamp(4000,d.small,d.large):d.small;
        int high=giant?d.large:std::clamp(4000,d.small,d.large);
        int diameter=moon?number(800,std::clamp((int)(centers[parent].r*1.45),800,2600)):number(low,high);
        Point p; p.r=diameter/2.;
        if (moon) {
            int tried=0;
            while (!place(p,&centers[parent])) {
                if (++tried==d.planets) return fail(crowded);
                parent=(parent+1)%d.planets;
            }
        } else if (!place(p,nullptr,true)) return fail(crowded);
        std::string label=moon?names.moon(parent,++moonCounts[parent]):names.planet(i);
        auto& models=type->sub("PlanetModelInfo")->secs;
        auto* e=entity(moon?"PlanetMoon":"Planet",(moon?"moon":"planet")+std::to_string(moon?i-d.planets+1:i+1),p);
        setLabel(e,label); e->setVal("Type",type->name);
        e->setVal("PlanetModelInfoName",models[number(0,(int)models.size()-1)]->name);
        e->setVal("Diameter",std::to_string(diameter)); e->setVal("Population",home?"3000":"0");
        sizeWorld(e);
        e->setVal("Race",home?"Human":"NONE");
        if (home) {
            e->setVal("Owner",d.homes[i]);
            auto* empire=definitions->sub(d.homes[i]);
            if (!empire->val("Race").empty() && lower(empire->val("Race"))!="selectable")
                e->setVal("Race",empire->val("Race"));
        }
        e->setVal("OrbitsAround",moon?worlds[parent]->name:star->name);
        auto* rot=e->addSub("AutoRotation"); rot->setVal("RotateSpeed","1"); rot->setVals("RotateAxis",{"0","0","1"});
        if (!moon) {
            centers.push_back(p); worlds.push_back(e); moonCounts.push_back(0);
            static const char* rings[]={"SaturnRing","Ring_blue","Ring_viola"};
            if (ringed) entity(rings[number(0,2)],"ring"+std::to_string(i+1),p,fmtN(diameter/225.));
        }
    }
    // Mix salvage and minerals into small pockets. Some sit by a world; the
    // others are independent destinations. Fall back to open space if crowded.
    std::vector<int> resources(d.mines+d.wrecks);
    std::vector<Point> sites(resources.size()); // mine positions first, then wrecks
    std::iota(resources.begin(),resources.end(),0);
    std::shuffle(resources.begin(),resources.end(),rng);
    Point anchor;
    // Keep roughly one in five as isolated finds between the pockets.
    const int clustered=(int)resources.size()-(int)resources.size()/5;
    int remaining=0;
    for (int i=0;i<(int)resources.size();i++) {
        Point p;
        if (i>=clustered) {
            if (!place(p,nullptr,true)) return fail(crowded);
        } else {
            if (!remaining || !place(p,&anchor)) {
                bool nearby=false;
                if (centers.size()>d.homes.size() && number(0,1)) {
                    int world=number((int)d.homes.size(),(int)centers.size()-1);
                    nearby=place(p,&centers[world]);
                }
                if (!nearby && !place(p,nullptr,true)) return fail(crowded);
                anchor=p;
                remaining=number(2,5);
                if (clustered-i-remaining==1) ++remaining;
            }
            --remaining;
        }
        bool mine=resources[i]<d.mines;
        sites[resources[i]]=p;
        auto base=std::string(mine?"MineableAsteroid":"Wreck")+std::to_string(number(1,mine?4:3));
        auto* e=entity(base,"resource"+std::to_string(i+1),p);
        e->setVal(mine?"Capacity":"Money",mine?std::to_string(d.capacity):"1000");
    }
    if (d.fields || d.storm!=Draft::None) {
        std::vector<FieldObject> objects;
        if (!planFields(d,origin,occupied,sites,objects))
            return fail("Not enough room for the requested asteroid fields or nebula. Try fewer fields, smaller separation or a wider orbit band.");
        for (const auto& obj:objects) {
            auto* e=entity(obj.base,obj.id,obj.pos);
            setLabel(e,"0");
            if (obj.base.rfind("Asteroida",0)==0) {
                auto* spin=e->addSub("AutoRotation");
                spin->setVal("RotateSpeed",std::to_string(number(2,19)));
                spin->setVals("RotateAxis",{"0","-1","1.5"});
            } else if (obj.base.rfind("MicroAsteroids",0)==0) {
                e->setVals("Rot",{"0","0","1",std::to_string(number(0,359))});
            }
        }
    }
    return sys;
}

struct DraftForm : Form {
    DraftForm(App* a) : Form(a,L"Draft system",820,560) {}
    struct Field { const char* label; int Draft::*member; int min,max; };
    const Field fields[12] = {
        {"Planets",&Draft::planets,0,60},{"Moons",&Draft::moons,0,100},{"Rings",&Draft::rings,0,60},
        {"Mineables",&Draft::mines,0,150},{"Wrecks",&Draft::wrecks,0,100},{"Capacity each",&Draft::capacity,1,10000000},
        {"Inner radius",&Draft::inner,10000,110000},{"Outer radius",&Draft::outer,11000,160000},
        {"Min. separation",&Draft::spacing,500,50000},{"Max. |Z|",&Draft::z,0,15000},
        {"Min. diameter",&Draft::small,500,13000},{"Max. diameter",&Draft::large,500,13000}};
    Draft d;
    std::string suggested;
    std::vector<std::string> players;
    void build() override {
        // Vary the initial population of the form. Reroll preserves the user's counts.
        std::mt19937 counts((unsigned)d.seed^0x181bca79U);
        d.planets=4+counts()%5; d.moons=counts()%(d.planets+3); d.rings=counts()%2;
        d.mines=4+counts()%7; d.wrecks=1+counts()%4;
        suggested=suggestSystem(app->doc->root,d.seed);
        label("System name",16,16,110); edit(10,suggested,130,16,166); button(18,"Random",302,14,80);
        label("Sun",16,51,52); combo(11,{"Any sun","Sun","BlueSun","RedSun","RedSunFlare","RedSun_big"},0,64,51,120);
        std::vector<std::string> bg{"Any background"};
        for (int i=1;i<=13;i++) bg.push_back("Background"+std::to_string(i));
        combo(12,bg,0,196,51,186);
        for (int i=0;i<12;i++) {
            int x=16+(i/6)*190, y=98+(i%6)*36;
            label(fields[i].label,x,y,106); edit(20+i,std::to_string(d.*fields[i].member),x+108,y,68,true);
        }
        players=app->doc->root->vals("PlayerEmpireName");
        std::vector<std::string> opts{"None","One per player"}; opts.insert(opts.end(),players.begin(),players.end());
        label("Home planets",16,324,119); combo(13,opts,0,140,324,242);
        combo(32,{"Any layout","Open orbits","Offset arc","Outer belt"},0,16,360,145);
        combo(33,{"Auto names","Campaign: I, II, III","Individual names","Firestorm: Prime, 2","Themed names"},0,169,360,213);
        label("Fields (0-8)",16,396,96); edit(34,std::to_string(1+counts()%3),115,396,46,true);
        combo(35,{"Mixed clouds and belts","Large clouds","Asteroid belts"},Draft::Mixed,169,396,213);
        label("Seed",16,436,50); edit(14,std::to_string(d.seed),67,436,125,true); button(15,"Reroll",201,434,80); button(16,"Preview",290,434,92);
        label("Electric cloud",410,436,121); combo(36,{"Off","Rare (15%)","One Cloud1","One Nebulae"},Draft::Rare,536,436,152);
        label("Preview   /   Name, type, diameter and X, Y, Z",410,12,394);
        control(L"LISTBOX",17,"",WS_BORDER|WS_VSCROLL|WS_HSCROLL|LBS_NOINTEGRALHEIGHT,410,42,394,383);
        SendMessageW(item(17),LB_SETHORIZONTALEXTENT,px(710),0);
        label("Radii use XY distance from the sun. Separation applies to solid objects; dust can surround rocks and resources.",16,476,790);
        label("",16,516,560,37);
        footer("Add system");
        generate(false);
    }
    bool generate(bool apply) {
        set(37,"");
        d.star=value(11); d.background=value(12);
        d.layout=index(32); d.naming=index(33);
        d.fieldStyle=index(35); d.storm=index(36);
        if (!intValue(value(34),0,8,d.fields)) return error("Choose 0 to 8 asteroid fields.",34);
        int previous=d.seed;
        if (!intValue(value(14),0,2147483647,d.seed)) return error("Use a seed from 0 to 2147483647.",14);
        if (previous!=d.seed && value(10)==suggested) {
            suggested=suggestSystem(app->doc->root,d.seed);
            set(10,suggested);
        }
        d.name=value(10);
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
        if (apply) {attachSystem(app,std::move(sys)); return true;}
        int dust=0,rocks=0;
        std::string electric="none";
        for (auto* e:app->entitiesOf(sys.get())) {
            std::string row=e->val("Base");
            if (row=="Cloud1" || row=="Nebulae") electric=row;
            if (row.rfind("MicroAsteroids",0)==0 || row.rfind("Asteroida",0)==0) {
                if (row.rfind("MicroAsteroids",0)==0) ++dust; else ++rocks;
                auto suffix=e->name.substr(idPart(d.name).size()+1);
                row=suffix.substr(0,suffix.find('_'))+"  /  "+row;
            }
            if (e->hasKey("Diameter")) {
                row=(row=="PlanetMoon"?"    Moon: ":"Planet: ")+e->sub("Name")->val("english")+"   "+e->val("Type")+"   D="+e->val("Diameter");
                if (e->val("Base")=="PlanetMoon") {
                    auto* parent=sys->sub("Entities")->sub(e->val("OrbitsAround"));
                    if (parent) row+="   / "+app->entLabel(parent);
                }
            }
            row+="   "+joinComma(e->vals("Pos"));
            if (e->val("Owner")!="NONE") row+="   "+e->val("Owner");
            SendMessageW(item(17),LB_ADDSTRING,0,(LPARAM)App::u2w(row).c_str());
        }
        set(37,"Dust patches: "+std::to_string(dust)+"     Rocks: "+std::to_string(rocks)+
               "     Mineables: "+std::to_string(d.mines)+"     Electric cloud: "+electric);
        return true;
    }
    bool accept() override { return generate(true); }
    bool event(UINT m,WPARAM w,LPARAM) override {
        if (m!=WM_COMMAND || HIWORD(w)!=BN_CLICKED) return false;
        if (LOWORD(w)==18) set(10,suggestSystem(app->doc->root,freshSeed(),value(10)));
        else if (LOWORD(w)==15) {
            int seed=freshSeed();
            if (seed==d.seed) seed^=1;
            if (value(10)==suggested && suggestSystem(app->doc->root,seed)==suggested) {
                suggested=suggestSystem(app->doc->root,seed,suggested);
                set(10,suggested);
                d.seed=seed;
            }
            set(14,std::to_string(seed));
        } else if (LOWORD(w)!=16) return false;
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
        label("New name",278,12,260); edit(11,"",278,42,180); button(17,"Random",464,40,82);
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
        set(11,suggestSystem(app->doc->root,freshSeed()));
    }
    bool accept() override { if (current()) focusSystem(app,current()); return true; }
    bool event(UINT m,WPARAM w,LPARAM) override {
        if (m!=WM_COMMAND) return false;
        int id=LOWORD(w);
        auto* sys=current();
        if (id==10 && HIWORD(w)==LBN_DBLCLK) { accept(); EndDialog(win,IDOK); return true; }
        if (id==10 && HIWORD(w)==LBN_SELCHANGE && sys) { set(11,shortSys(sys->name)); return true; }
        if (id==17 && HIWORD(w)==BN_CLICKED) {set(11,suggestSystem(app->doc->root,freshSeed(),value(11)));return true;}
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
