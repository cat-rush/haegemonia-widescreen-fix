// A field is a group of stock entities, not a new INF section. Only the solid
// rocks participate in minimum object separation. The cloud volumes surround them.
struct FieldObject {
    std::string base,id;
    DraftPoint pos;
};

static bool planFields(const Draft& d, DraftPoint sun, std::vector<DraftPoint>& occupied,
                       const std::vector<DraftPoint>& sites, std::vector<FieldObject>& result) {
    using Point=DraftPoint;
    // Independent streams keep the existing worlds, resources and field shapes
    // stable when only the electric-cloud option changes.
    std::mt19937 rng((unsigned)d.seed^0x5a137d09u);
    auto number=[&](int lo,int hi){return std::uniform_int_distribution<int>(lo,hi)(rng);};
    constexpr double tau=6.283185307179586;
    auto angle=[&](){return number(0,35999)*tau/36000.;};
    auto distance=[](const Point& a,const Point& b){return hypot(a.x-b.x,a.y-b.y);};
    auto polar=[](const Point& center,double radius,double direction) {
        return Point{round(center.x+radius*cos(direction)),round(center.y+radius*sin(direction)),center.z};
    };
    auto inside=[&](const Point& p,double fieldRadius) {
        double r=distance(p,sun);
        if (r<d.inner || r>d.outer || r<10000+fieldRadius || fabs(p.x)>119000 || fabs(p.y)>119000) return false;
        for (size_t i=0;i<occupied.size();++i) {
            const auto& body=occupied[i];
            if (body.r<=0) continue;
            // Keep harmful field extents clear of planets, with extra room at starts.
            double buffer=i<d.homes.size()?5000:1000;
            if (distance(body,p)<body.r+fieldRadius+buffer) return false;
        }
        return true;
    };
    auto clearRock=[&](const Point& p) {
        if (!inside(p,0)) return false;
        for (const auto& q:occupied) if (distance(p,q)<std::max((double)d.spacing,q.r+500)) return false;
        return true;
    };
    auto anchor=[&](int attempt,bool favorMine) {
        // Prefer an existing resource for most formations. Try other anchors when
        // a pocket is crowded or too close to a planet, then try open space.
        if (!sites.empty() && attempt<100) {
            int count=favorMine && d.mines && attempt<48?d.mines:(int)sites.size();
            return sites[number(0,count-1)];
        }
        auto p=polar(sun,number(d.inner,d.outer),angle());
        p.z=number(-d.z,d.z);
        return p;
    };
    const double pitch=std::max(5400.,d.spacing*1.12);
    std::vector<Point> groupCenters,clouds;
    bool beltFirst=number(0,1)!=0;
    for (int group=0;group<d.fields;++group) {
        const bool belt=d.fieldStyle==Draft::Belts || (d.fieldStyle==Draft::Mixed && (group%2==0)==beltFirst);
        const std::string prefix=(belt?"belt":"cloud")+std::to_string(group+1)+"_";
        const int count=belt?number(6,9):number(4,7);
        const int firstAttempt=group>0 && number(0,3)==0?100:0;
        const auto start=occupied.size(), oldClouds=clouds.size();
        bool placed=false;
        for (int attempt=firstAttempt;attempt<400 && !placed;++attempt) {
            occupied.resize(start);
            clouds.resize(oldClouds);
            bool atResource=!sites.empty() && attempt<100;
            auto center=anchor(attempt,true);
            if (std::any_of(groupCenters.begin(),groupCenters.end(),[&](auto q){return distance(q,center)<pitch*2.5;})) continue;
            double radius=distance(center,sun);
            double phase=belt?atan2(center.y-sun.y,center.x-sun.x):angle();
            // Follow an arc around the actual star, or pack a rosette around a
            // central rock. Vary the side of the arc that contains the resource.
            int left=number(0,count-1);
            std::vector<FieldObject> batch;
            std::set<int> coveredMines;
            int patches=0;
            for (int i=0;i<count;++i) {
                Point rock=center;
                if (i && belt) {
                    int step=i<=left?-i:i-left;
                    rock=polar(sun,radius+number(-450,450),phase+step*pitch/radius);
                } else if (i) {
                    rock=polar(center,pitch+number(0,1100),phase+tau*(i-1)/(count-1));
                }
                bool reuse=i==0 && atResource;
                if (!reuse && !clearRock(rock)) {
                    if (i==0) break;
                    continue;
                }
                if (i) rock.z=std::clamp(center.z+number(-500,500),-(double)d.z,(double)d.z);
                // Stock field radii: orias 5500, nagy 3500, kozepes 1800.
                int size=number(0,5);
                std::string base=size<2?"MicroAsteroids_orias":size<5?"MicroAsteroids_nagy":"MicroAsteroids_kozepes";
                int reach=fieldExtent(base);
                Point mist;
                bool fits=false;
                for (int j=0;j<12 && !fits;j++) {
                    mist=polar(rock,number(reach/2,reach*4/5),angle());
                    if (!inside(mist,reach)) continue;
                    if (std::any_of(clouds.begin(),clouds.end(),[&](auto q){return distance(q,mist)<2700;})) continue;
                    auto nearby=coveredMines;
                    for (int k=0;k<d.mines;k++) if (distance(sites[k],mist)<=reach) nearby.insert(k);
                    if (nearby.size()>2) continue;
                    coveredMines=std::move(nearby);
                    fits=true;
                }
                if (!fits && i==0) break;
                if (!fits) continue;
                const auto suffix=std::to_string(++patches);
                clouds.push_back(mist);
                batch.push_back({base,prefix+"dust"+suffix,mist});
                if (!reuse) {
                    occupied.push_back(rock);
                    batch.push_back({"Asteroida"+std::to_string(number(1,4)),prefix+"rock"+suffix,rock});
                }
            }
            if (patches<std::max(4,count-1)) continue;
            groupCenters.push_back(center);
            result.insert(result.end(),batch.begin(),batch.end());
            placed=true;
        }
        if (!placed) return false;
    }
    rng.seed((unsigned)d.seed^0x7f48021bu);
    if (d.storm==Draft::None || (d.storm==Draft::Rare && number(0,99)>=15)) return true;
    bool cloud=d.storm==Draft::Cloud || (d.storm==Draft::Rare && number(0,1));
    // Cloud1 has one 7000-unit sphere. Nebulae has five overlapping spheres
    // whose outermost extent is 4500 from the entity center.
    std::string base=cloud?"Cloud1":"Nebulae";
    int reach=fieldExtent(base);
    for (int attempt=0;attempt<400;attempt++) {
        auto p=anchor(attempt,false);
        if (!sites.empty() && attempt<100) p=polar(p,number(2300,reach-500),angle());
        if (!inside(p,reach)) continue;
        if (std::any_of(occupied.begin(),occupied.end(),[&](auto q){return distance(q,p)<3500;})) continue;
        if (std::any_of(clouds.begin(),clouds.end(),[&](auto q){return distance(q,p)<3000;})) continue;
        result.push_back({base,"storm",p});
        return true;
    }
    // A chance event should not invalidate an otherwise usable draft.
    return d.storm==Draft::Rare;
}
