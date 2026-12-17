#include "validate.hpp"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <map>
#include <set>

namespace hmap {

const std::vector<std::string>& knownBases() {
    static std::vector<std::string> list = {
        "Planet", "PlanetMoon",
        "Sun", "BlueSun", "RedSun", "RedSunFlare", "RedSun_big",
        "Background1", "Background2", "Background3", "Background4", "Background5", "Background6",
        "Background7", "Background8", "Background9", "Background10", "Background11", "Background12",
        "Background13", "HyperSpaceBack",
        "Asteroida1", "Asteroida2", "Asteroida3", "Asteroida4",
        "MineableAsteroid1", "MineableAsteroid2", "MineableAsteroid3", "MineableAsteroid4",
        "Storyasteroid", "Storyasteroid2", "StoryAsteroidSmall", "Storycomet", "Storycomet2",
        "MicroAsteroids", "MicroAsteroids_kicsi", "MicroAsteroids_kozepes", "MicroAsteroids_nagy", "MicroAsteroids_orias",
        "MicroAsteroids_spec_1", "MicroAsteroids_spec_2", "MicroAsteroids_spec_3",
        "Wreck1", "Wreck2", "Wreck3", "Wreck_human", "Wreck_kariak", "Wreck_napelemmel",
        "Cloud1", "Nebulae", "SaturnRing", "Ring_blue", "Ring_viola",
        "JumpNode",
        "Hero", "ShipSpaceMonster", "SolonBase", "SolonBase_active", "BlackHole", "DarzokHq",
        "Marionship", "mohrtehpship",
    };
    return list;
}

static const std::map<std::string, std::string>& baseNames() {
    static const auto names = [] {
        std::map<std::string, std::string> names;
        for (const auto& b : knownBases()) names.emplace(lower(b), b);
        return names;
    }();
    return names;
}

std::string canonicalBase(const std::string& b) {
    auto it = baseNames().find(lower(b));
    return it == baseNames().end() ? b : it->second;
}

bool isKnownBase(const std::string& b) {
    if (b.rfind("_D_", 0) == 0 || b.rfind("_H_", 0) == 0 || b.rfind("_K_", 0) == 0) return true;
    return baseNames().count(lower(b)) != 0;
}

static std::vector<Sec*> allEntities(Sec* root) {
    std::vector<Sec*> out;
    Sec* ss = root->sub("Solar systems");
    if (!ss) return out;
    for (Sec* sys : ss->secs) {
        Sec* ents = sys->sub("Entities");
        if (!ents) continue;
        for (Sec* e : ents->secs) out.push_back(e);
    }
    return out;
}

static void validateText(Sec* s, std::vector<Issue>& out) {
    if (s->name.find_first_of("]\r\n") != std::string::npos)
        out.push_back({true, "invalid section name: " + s->name,s,""});
    for (const Key& k : s->keys)
        for (const Val& v : k.vals) {
            if (!v.q && !v.s.empty() && v.s[0] == '#')
                out.push_back({true, "unquoted '#' in key: " + k.name,s,k.name});
            if (v.s.find_first_of("\"\r\n") != std::string::npos)
                out.push_back({true, "quotes or line breaks inside value: " + k.name,s,k.name});
        }
    for (Sec* c : s->secs) validateText(c, out);
}

static void checkNumbers(Sec* owner,const char* key,size_t count,std::vector<Issue>& out,bool rgb=false) {
    const Key* k=owner->key(key);
    if (!k) return;
    bool good=k->vals.size()==count;
    for (auto& v:k->vals) {
        char* end;
        double n=strtod(v.s.c_str(),&end);
        if (end==v.s.c_str() || *end || !std::isfinite(n) || fabs(n)>1e9 ||
            (rgb && (n<0 || n>255 || floor(n)!=n)) || (count==1 && n<0)) good=false;
    }
    if (!good) out.push_back({true,std::string(key)+" expects "+std::to_string(count)+
        (rgb?" RGB channels (0-255)":count==1?" non-negative number":" numeric components"),owner,key});
}

std::vector<Issue> validate(Doc* d) {
    std::vector<Issue> out;
    Sec* root = d->root;

    if (root->val("MultiPlayerName").empty())
        out.push_back({true, "missing MultiPlayerName",root,"MultiPlayerName"});
    if (root->val("PlayerEmpireName").empty())
        out.push_back({true, "missing PlayerEmpireName",root,"PlayerEmpireName"});
    if (!root->sub("Planet types"))
        out.push_back({true, "missing [Planet types]"});
    if (!root->sub("Races"))
        out.push_back({true, "missing [Races]"});

    validateText(root, out);
    checkNumbers(root,"PlayerStartPos",3,out);
    if (root->val("MultiPlayerDesc").empty()) out.push_back({root->hasKey("MultiPlayerDesc"),"missing map description",root,"MultiPlayerDesc"});
    auto* types=root->sub("Planet types");
    Sec* ss = root->sub("Solar systems");
    if (!ss || !std::any_of(ss->secs.begin(), ss->secs.end(), [](Sec* s) { return lower(s->name) != "hyperspace"; }))
        out.push_back({true, "map needs at least one solar system"});
    Sec* definitions = root->sub("Empires");
    if (!definitions) out.push_back({true, "missing [Empires]"});

    std::vector<Sec*> ents = allEntities(root);
    std::map<std::string, Sec*> byId;
    for (Sec* e : ents) {
        auto pair = byId.emplace(lower(e->name), e);
        // Local names such as 'background' repeat across systems. Jump ids must resolve globally.
        if (!pair.second && (canonicalBase(e->val("Base")) == "JumpNode" ||
                            canonicalBase(pair.first->second->val("Base")) == "JumpNode"))
            out.push_back({true, "ambiguous jump id: " + e->name,e,"OtherNode"});
    }

    for (Sec* e : ents) {
        std::string b = e->val("Base");
        if (b.empty())
            out.push_back({true, "entity '" + e->name + "' has no Base",e,"Base"});
        else if (!isKnownBase(b))
            out.push_back({true, "entity '" + e->name + "' has unknown Base=" + b,e,"Base"});
        checkNumbers(e,"Pos",3,out); checkNumbers(e,"Rot",4,out);
        for (auto key:{"Diameter","Population","Money","Capacity","TravelTime"}) checkNumbers(e,key,1,out);
        b=canonicalBase(b);
        if (b!="Planet" && b!="PlanetMoon") checkNumbers(e,"Scale",3,out);
        if (b=="Planet" || b=="PlanetMoon") {
            auto* type=types ? types->sub(e->val("Type")) : nullptr;
            auto* models=type ? type->sub("PlanetModelInfo") : nullptr;
            auto model=e->val("PlanetModelInfoName");
            if (!type) out.push_back({false,"Planet type is absent from [Planet types]",e,"Type"});
            else if (model!="0" && (!models || !models->sub(model)))
                out.push_back({false,"Model '"+model+"' is not defined for "+type->name,e,"PlanetModelInfoName"});
            if (atof(e->val("Diameter").c_str())<=0) out.push_back({false,"Missing or zero diameter",e,"Diameter"});
            auto owner=e->val("Owner");
            if (!owner.empty() && definitions && !definitions->sub(owner)) out.push_back({false,"Unknown planet owner: "+owner,e,"Owner"});
        }
        auto p = e->vals("Pos");
        if (p.size() >= 2) {
            double x = atof(p[0].c_str()), y = atof(p[1].c_str());
            if (x < -120000 || x > 120000 || y < -120000 || y > 120000)
                out.push_back({false, "entity '" + e->name + "' outside stock coordinate envelope",e,"Pos"});
        }
    }

    for (Sec* e : ents) {
        if (canonicalBase(e->val("Base")) != "JumpNode") continue;
        std::string other = e->val("OtherNode");
        if (other.empty() || other == "0") {
            out.push_back({false, "JumpNode '" + e->name + "' has no destination (OtherNode=0)",e,"OtherNode"});
            continue;
        }
        Sec* o = byId.count(lower(other)) ? byId[lower(other)] : nullptr;
        if (o == e)
            out.push_back({true, "JumpNode '" + e->name + "' points to itself",e,"OtherNode"});
        else if (!o || canonicalBase(o->val("Base")) != "JumpNode")
            out.push_back({true, "JumpNode '" + e->name + "' OtherNode='" + other + "' not found",e,"OtherNode"});
        else if (lower(o->val("OtherNode")) != lower(e->name))
            out.push_back({true, "JumpNode pair not reciprocal: '" + e->name + "' <-> '" + other + "'",e,"OtherNode"});
        if (e->val("TravelTime") != "2")
            out.push_back({false, "JumpNode '" + e->name + "' TravelTime != 2",e,"TravelTime"});
        if (e->val("Alreadyused") != "1")
            out.push_back({false, "JumpNode '" + e->name + "' Alreadyused != 1",e,"Alreadyused"});
    }

    std::vector<std::string> empires = root->vals("PlayerEmpireName");
    std::set<std::string> players;
    for (auto& emp : empires) {
        if (emp.empty() || !definitions || !definitions->sub(emp))
            out.push_back({true, "PlayerEmpireName '" + emp + "' has no definition in [Empires]",root,"PlayerEmpireName"});
        if (!players.insert(lower(emp)).second)
            out.push_back({true, "duplicate player: " + emp,root,"PlayerEmpireName"});
        if (auto* def=definitions?definitions->sub(emp):nullptr) {
            if (def->val("Team").empty()) out.push_back({true,"Player needs a team: "+emp,def,"Team"});
            if (def->val("Race").empty()) out.push_back({true,"Player needs a race or SELECTABLE: "+emp,def,"Race"});
            checkNumbers(def,"Color",3,out,true); checkNumbers(def,"Money",1,out);
        }
        bool owned = false;
        for (Sec* e : ents) {
            auto b = canonicalBase(e->val("Base"));
            if ((b == "Planet" || b == "PlanetMoon") &&
                lower(e->val("Owner")) == lower(emp) && atoi(e->val("Population").c_str()) > 0) {
                owned = true;
                break;
            }
        }
        if (!owned)
            out.push_back({false, "empire '" + emp + "' owns no populated planet",definitions?definitions->sub(emp):root,""});
    }

    if (ss) {
        for (Sec* sys : ss->secs) {
            if (sys->name == "HyperSpace") continue;
            Sec* ents2 = sys->sub("Entities");
            if (!ents2) {
                out.push_back({true, "system '" + sys->name + "' has no [Entities]",sys,""});
                continue;
            }
            Sec* sun = nullptr;
            checkNumbers(sys,"Ambient",3,out,true);
            if (auto* light=sys->sub("PointLight")) {
                checkNumbers(light,"Position",3,out); checkNumbers(light,"Specular",3,out,true); checkNumbers(light,"Diffuse",3,out,true);
            }
            for (Sec* e : ents2->secs)
                if (canonicalBase(e->val("Base")).find("Sun") != std::string::npos && lower(e->name) == lower(sys->val("Sun"))) sun = e;
            // Stock Duel's Omir system references a moon (Medusa), not the Sun entity.
            if (!sun && !sys->val("Sun").empty())
                out.push_back({false, "system '" + sys->name + "' has an unresolved Sun=" + sys->val("Sun"),sys,"Sun"});
            if (sun) {
                auto sp = sun->vals("Pos");
                if (sp.size() >= 2) {
                    double sx = atof(sp[0].c_str()), sy = atof(sp[1].c_str());
                    for (Sec* e : ents2->secs) {
                        if (e == sun) continue;
                        std::string b = canonicalBase(e->val("Base"));
                        if (b == "JumpNode" || b.find("Background") == 0 || b == "HyperSpaceBack") continue;
                        auto ep = e->vals("Pos");
                        if (ep.size() < 2) continue;
                        double dx = atof(ep[0].c_str()) - sx, dy = atof(ep[1].c_str()) - sy;
                        if (dx * dx + dy * dy < 10000.0 * 10000.0)
                            out.push_back({false, "entity '" + e->name + "' inside the sun damage zone",e,"Pos"});
                    }
                }
            }
        }
    }

    return out;
}

}
