#include "catalog.hpp"
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <functional>
#include <set>

namespace inv {
using std::to_wstring;
std::string readTree(const fs::path& path) {
    std::ifstream f(path,std::ios::binary|std::ios::ate);
    auto n=f.tellg();
    if (n<20 || n>4*1024*1024) throw L"Missing, unreadable or oversized TechTree.inf:\n"+path.wstring();
    std::string bytes(size_t(n),0);
    if (!f.seekg(0).read(bytes.data(),n)) throw L"Cannot read "+path.wstring();
    return bytes;
}

namespace {
// Compiled LOI INF, as in tools/inf/src/inftool.c. Keep the string pool and
// ordered, typed item bytes (including both Icon entries) intact. Only edit
// section nesting, the ID index and the two polar coordinates.
using Bytes=std::string;
using Index=uint16_t;
void require(bool ok) {
    if (!ok) throw Text(L"Unsupported or incomplete TechTree.inf. Use a compiled LOI tree with all eight pages.");
}
template<class T> T number(const Bytes& data,size_t pos) {
    require(pos<=data.size() && sizeof(T)<=data.size()-pos);
    T n; std::memcpy(&n,data.data()+pos,sizeof(n)); return n;
}
template<class T> void put(Bytes& out,T n) { out.append(reinterpret_cast<const char*>(&n),sizeof(n)); }
struct Section {
    Index name=0;
    uint32_t count=0;
    Bytes items;
    std::vector<Section> children;
    size_t id=Bytes::npos, radius=Bytes::npos, angle=Bytes::npos;
    Section leaf() const { return {name,count,items,{},id,radius,angle}; }
};

struct Tree {
    Section root;
    std::vector<Bytes> pool;
    std::map<Bytes,Index> indices;
    Index intern(const Bytes& s) {
        auto it=indices.find(s);
        if (it!=indices.end()) return it->second;
        require(pool.size()<65536);
        Index index=Index(pool.size());
        pool.push_back(s); indices.emplace(s,index); return index;
    }
    const Bytes& str(Index i) const { require(i<pool.size()); return pool[i]; }
    Section& child(Section& parent,const Bytes& name) const {
        Section *found=nullptr;
        for (auto& s:parent.children) if (str(s.name)==name) { require(!found); found=&s; }
        require(found!=nullptr); return *found;
    }
    Section parse(const Bytes& data,size_t& p,int depth) const {
        require(depth<=96);
        Section s;
        s.name=number<Index>(data,p); str(s.name);
        s.count=number<uint32_t>(data,p+2);
        auto children=number<uint32_t>(data,p+6);
        p+=10;
        size_t start=p;
        for (unsigned i=0;i<s.count;++i) {
            auto& key=str(number<Index>(data,p));
            unsigned n=number<uint8_t>(data,p+2); p+=3;
            for (unsigned j=0;j<n;++j) {
                auto type=number<uint8_t>(data,p++);
                if (!type) {
                    str(number<Index>(data,p));
                    if (key=="InventionID" && n==1) s.id=p-start;
                    p+=2;
                } else {
                    require(type==1 && std::isfinite(number<float>(data,p)));
                    if (key=="Angle" && n==1) s.angle=p-start;
                    if (key=="Radius" && n==1) s.radius=p-start;
                    p+=4;
                }
            }
        }
        s.items=data.substr(start,p-start);
        for (unsigned i=0;i<children;++i) s.children.push_back(parse(data,p,depth+1));
        return s;
    }
    explicit Tree(const Bytes& data) {
        require(number<uint32_t>(data,0)==0xffffa5ad && !number<uint32_t>(data,8) && number<uint32_t>(data,12)==1);
        size_t end=number<uint32_t>(data,4),p=end;
        auto count=number<uint32_t>(data,p); p+=4;
        require(count<=65536);
        for (unsigned i=0;i<count;++i) {
            auto q=data.find('\0',p); require(q!=Bytes::npos);
            pool.push_back(data.substr(p,q-p)); indices.emplace(pool.back(),Index(i)); p=q+1;
        }
        require(p==data.size());
        p=16; root=parse(data,p,0);
        require(p==end && str(root.name)=="TechTree" && root.children.size()==8);
    }
    static void write(Bytes& out,const Section& s) {
        put(out,s.name); put(out,s.count); put(out,uint32_t(s.children.size())); out+=s.items;
        for (auto& sub:s.children) write(out,sub);
    }
    Bytes encode() const {
        Bytes out;
        put(out,0xffffa5adu); put(out,0u); put(out,0u); put(out,1u);
        write(out,root);
        uint32_t end=uint32_t(out.size()); std::memcpy(out.data()+4,&end,4);
        put(out,uint32_t(pool.size()));
        for (auto& s:pool) { out+=s; out+='\0'; }
        return out;
    }
    Text idOf(const Section& s) const {
        auto& id=str(number<Index>(s.items,s.id));
        require(!id.empty() && s.angle!=Bytes::npos && s.radius!=Bytes::npos);
        return upper(Text(id.begin(),id.end()));
    }
};

// Sheet names select a page even for user-defined IDs. One equipment entry
// (Sh_bas04) lives on the missile page; existing placement takes precedence.
struct Page { const char *name; const wchar_t *sheets[2]; };
constexpr Page pages[]={
    {"Ship",{L"SHIP TECHNOLOGY GENERAL SHIP TECHNOLOGY",L"SHIP TECHNOLOGY HULLS"}},
    {"Equipment",{L"SHIP TECHNOLOGY EQUIPMENT",L"SHIP TECHNOLOGY EQUIPMENT2"}},
    {"Quantum",{L"WEAPON QUANTUM",L"WEAPON TECHNOLOGIES QUANTUM WEAPON TECH"}},
    {"Proton",{L"WEAPON PROTON",L"WEAPON TECHNOLOGIES PROTON WEAPON TECH"}},
    {"Ion",{L"WEAPON ION",L"WEAPON TECHNOLOGIES ION WEAPON TECH"}},
    {"Missile",{L"WEAPON MISSILE",L"WEAPON TECHNOLOGIES MISSILE WEAPON TECH"}},
    {"Planet",{L"PLANETTECH BIOTECHNOLOGIES",L"PLANETTECH ROBOTICS"}},
    {"Soc&spy",{L"SHIP TECHNOLOGY SPY TECHNOLOGY",L"PLANETTECH SOCIOLOGY"}}
};

struct Position { float angle,radius; double x,y; };
Position point(float a,float r) {
    const double rad=a*3.141592653589793/180.0;
    return {a,r,r*std::cos(rad),r*std::sin(rad)};
}
Position point(const Section& node) {
    return point(number<float>(node.items,node.angle),number<float>(node.items,node.radius));
}
// Prefer the next orbit outward, near the parent. Use the stock 90x35 icon
// proportions and rank free positions by distance and clearance. Never stack.
Position place(const Text& id,Position parent,const std::vector<float>& rings,const std::vector<Position>& taken) {
    Position best{};
    double score=1e30;
    for (float radius:rings) for (int a=-180;a<180;a+=2) {
        Position p=point(float(a),radius);
        double gap=2;
        for (auto q:taken) gap=std::min(gap,std::max(std::abs(p.x-q.x)/24,std::abs(p.y-q.y)/14));
        if (gap<1) continue;
        double cost=std::hypot(p.x-parent.x,p.y-parent.y)-gap*15+(radius<=parent.radius ? 100:0);
        if (cost<score) { score=cost; best=p; }
    }
    if (!best.radius) throw L"No free orbit position for "+id+L". The tree is too crowded to update automatically.";
    return best;
}

struct OldNode { Section shape; Text parent; int page; };
using Layout=std::map<Text,OldNode>;
void collect(const Tree& tree,const Section& parent,int page,const Text& prev,Layout& nodes,std::vector<Text>& order) {
    for (auto& n:parent.children) {
        Text id=tree.idOf(n);
        require(nodes.emplace(id,OldNode{n.leaf(),prev,page}).second);
        order.push_back(id);
        collect(tree,n,page,id,nodes,order);
    }
}

// A few vanilla edges are illustrative rather than prerequisites. Keep the
// hand-authored edge while its normal candidate is still the stock one.
bool illustrative(const Text& id,const Text& parent) {
    static const Fields normal={{L"GNS_BAS14",L"GNS_BAS03"},{L"GNS_BAS04",L"GNS_BAS03"},
        {L"SH_BAS10",L"SH_BAS00"},{L"SH_BAS12",L"SH_BAS00"},{L"WPR_BAS07",L"WPR_BAS01"},
        {L"WPR_ADV01",L"WPR_ADV04"},{L"WMI_BAS01",L"WMI_BAS00"},{L"WMI_BAS04",L"WMI_BAS01"},
        {L"WMI_ADV11",L"WMI_BAS07"},{L"WMI_HAD05",L"WMI_BAS05"},{L"ROB_HAD06",L"ROB_ADV03"},
        {L"SPY_BAS12",L"SPY_BAS02"},{L"SPY_BAS04",L"SPY_BAS08"}};
    return get(normal,id)==parent;
}

void rebuild(Tree& tree,const Catalog& cat,TreePlan& plan) {
    Layout old;
    std::vector<Text> order;
    std::map<Text,int> sheetPage;
    for (int p=0;p<int(std::size(pages));++p) {
        auto& group=tree.child(tree.root,pages[p].name);
        auto& nodes=tree.child(group,"Node");
        require(nodes.children.size()==(p==7 ? 2u : 1u));
        collect(tree,nodes,p,L"",old,order);
        for (auto name:pages[p].sheets) sheetPage[name]=p;
    }
    std::set<Text> missing;
    for (auto& pair:sheetPage) missing.insert(pair.first);
    std::vector<Text> sheets;
    for (auto& t:cat.tables) {
        auto sheet=upper(t.path.stem().wstring());
        if (!missing.erase(sheet)) throw L"No tech tree page mapping for "+sheet;
        sheets.push_back(sheet);
    }
    if (!missing.empty()) throw Text(L"Rebuild requires the full set of 16 invention tables.");

    Fields renamed;
    for (auto& r:cat.rows) if (!r.removed && !r.added) {
        auto prior=upper(get(cat.original(r),L"ID"));
        if (prior!=upper(r.id()) && old.count(prior) && cat.find(prior).empty()) renamed[prior]=upper(r.id());
    }
    auto current=[&](const Text& key){return renamed.count(key) ? renamed.at(key) : key;};
    Layout layout;
    for (auto& id:order) {
        auto& node=old.at(id);
        node.parent=current(node.parent);
        Text now=current(id);
        if (!layout.emplace(now,node).second) throw L"Ambiguous renamed tech tree ID: "+now;
        id=now;
    }
    std::map<Text,int> live, page;
    for (int i=0;i<int(cat.rows.size());++i) {
        auto& row=cat.rows[i];
        if (row.removed) continue;
        Text id=upper(row.id());
        bool existing=layout.count(id),root=existing && layout.at(id).parent.empty();
        Text visibility=upper(trim(row.value(L"PLAYERCANVIEW"))), kind=upper(trim(row.value(L"PRODUCTION STATUS")));
        if (!root && (visibility.empty() || visibility==L"NO" || kind==L"AREA" || kind==L"SHIP PRODUCTABLE")) continue;
        if (id.empty() || id.find_first_not_of(L"ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-.")!=Text::npos)
            throw L"Unsupported tree ID: "+id+L". Use letters, numbers, underscores, hyphens or periods.";
        if (!live.emplace(id,i).second) throw L"Two visible inventions share tree ID "+id;
        page[id]=existing ? layout.at(id).page : sheetPage.at(sheets[row.table]);
        if (!existing) order.push_back(id);
    }
    for (auto& [id,n]:layout) if (!live.count(id)) {
        if (n.parent.empty()) throw L"Required page root missing: "+id+L". Restore it before rebuilding.";
        ++plan.removed;
        plan.notes.push_back({-1,L"Tree",id,L"Remove hidden or deleted node"});
    }
    for (auto& [prior,id]:renamed) if (live.count(id))
        plan.notes.push_back({live.at(id),L"Tree",L"ID",L"Relink "+prior+L" to "+id});

    for (int p=0;p<int(std::size(pages));++p) {
        auto& group=tree.child(tree.root,pages[p].name);
        auto& nodes=tree.child(group,"Node");
        std::vector<float> rings;
        for (auto& circle:tree.child(group,"Orbit").children) {
            float radius=number<float>(circle.items,circle.radius);
            require(radius>0 && radius<=100); rings.push_back(radius);
        }
        require(!rings.empty());
        std::vector<Text> roots;
        for (auto& n:nodes.children) roots.push_back(current(tree.idOf(n)));
        std::vector<Position> taken;
        std::map<Text,std::vector<Text>> children;
        const Section* style=nullptr;
        std::set<Text> move;
        for (auto& id:order) if (live.count(id) && page.at(id)==p) {
            auto& r=cat.rows[live.at(id)];
            auto it=layout.find(id);
            bool fresh=it==layout.end();
            if (!fresh && it->second.parent.empty()) { taken.push_back(point(it->second.shape)); continue; }
            if (!fresh && !style) style=&it->second.shape;
            Text parent=(roots.size()>1 && sheets[r.table]==pages[p].sheets[1]) ? roots.back() : roots.front();
            for (auto key:{L"REQ1",L"REQ2",L"REQ3",L"BASE REQ"}) {
                Text link=upper(trim(r.value(key)));
                if (page.count(link) && page.at(link)==p) { parent=link; break; }
            }
            if (!fresh && illustrative(id,parent) && live.count(it->second.parent)) parent=it->second.parent;
            children[parent].push_back(id);
            if (fresh || it->second.parent!=parent) {
                move.insert(id);
                if (fresh) ++plan.added; else ++plan.moved;
                auto& label=tree.str(group.name);
                plan.notes.push_back({live.at(id),L"Tree",L"BASE REQ",Text(fresh ? L"Add to " : L"Move in ")+Text(label.begin(),label.end())+L" under "+parent});
            } else taken.push_back(point(it->second.shape));
        }
        // Keep an icon template even when the last non-root entry is removed.
        if (!style) for (auto& [id,n]:layout) if (n.page==p && !n.parent.empty()) { style=&n.shape; break; }
        std::function<Section(const Text&,Position,int)> build=[&](const Text& id,Position parent,int depth) {
            if (depth>90) throw L"Tech tree branch is too deep at "+id;
            bool fresh=!layout.count(id);
            require(!fresh || style);
            Section result=fresh ? *style : layout.at(id).shape;
            Text actual=cat.rows[live.at(id)].id();
            if (fresh || tree.idOf(result)!=id) {
                Index index=tree.intern(Bytes(actual.begin(),actual.end()));
                if (fresh) result.name=index;
                std::memcpy(result.items.data()+result.id,&index,sizeof(index));
            }
            if (move.count(id)) {
                Position pos=place(id,parent,rings,taken);
                taken.push_back(pos);
                std::memcpy(result.items.data()+result.angle,&pos.angle,4);
                std::memcpy(result.items.data()+result.radius,&pos.radius,4);
            }
            ++plan.nodes;
            for (auto& child:children[id]) result.children.push_back(build(child,point(result),depth+1));
            return result;
        };
        nodes.children.clear();
        for (auto& root:roots) nodes.children.push_back(build(root,{},0));
    }
    if (plan.nodes!=int(live.size())) throw Text(L"The visual tree contains a loop or disconnected branch. Check prerequisites.");
}
}

Text TreePlan::summary() const {
    return to_wstring(nodes)+L" nodes: "+to_wstring(added)+L" added, "+to_wstring(moved)+L" moved, "+to_wstring(removed)+L" removed";
}
void TreePlan::checkTarget() const {
    if (before.empty() ? fs::exists(target) : readTree(target)!=before)
        throw L"TechTree.inf changed during review. Review again:\n"+target.wstring();
}
void TreePlan::backup() const {
    if (before.empty() || before==output) return;
    auto path=target.wstring()+L".invention.bak";
    if (!CopyFileW(target.c_str(),path.c_str(),TRUE) && GetLastError()!=ERROR_FILE_EXISTS)
        throw L"Cannot back up TechTree.inf:\n"+path;
}
TreePlan Catalog::planTree(const fs::path& destination,const fs::path& fallback) const {
    auto local=folder/L"TechTree.inf";
    auto beside=folder.parent_path()/L"TechTree.inf";
    bool game=upper(folder.filename().wstring())==L"INVENTIONS" &&
              (upper(folder.parent_path().filename().wstring())==L"GAME_INF" || fs::is_regular_file(beside));
    TreePlan plan;
    auto source=game ? beside : local;
    plan.target=destination.empty() ? source : destination/L"TechTree.inf";
    if (!fs::exists(source) && !fallback.empty()) source=fallback;
    auto bytes=readTree(source);
    if (source==plan.target) plan.before=bytes;
    Tree tree(bytes);
    require(tree.encode()==bytes);
    rebuild(tree,*this,plan);
    plan.output=tree.encode();
    require(Tree(plan.output).encode()==plan.output);
    return plan;
}
}
