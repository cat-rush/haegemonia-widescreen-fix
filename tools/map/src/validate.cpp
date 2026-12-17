#include "validate.hpp"
#include "stock.hpp"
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
        if (v.q || end==v.s.c_str() || *end || !std::isfinite(n) || fabs(n)>1e9 ||
            (rgb && (n<0 || n>255 || floor(n)!=n)) || (count==1 && n<0)) good=false;
    }
    if (!good) out.push_back({true,std::string(key)+" expects "+std::to_string(count)+
        (rgb?" RGB channels (0-255)":count==1?" non-negative number":" numeric components"),owner,key});
}

static void checkEmpires(Sec* definitions,std::vector<Issue>& out) {
    if (!definitions) {out.push_back({true,"missing [Empires]"}); return;}
    if (!definitions->sub("NONE")) out.push_back({true,"Missing unowned empire [NONE]",definitions,""});
    std::set<std::string> names;
    for (auto* e:definitions->secs) {
        auto id=lower(e->name);
        auto error=[&](const std::string& key,const std::string& msg){
            out.push_back({true,"Empire '"+e->name+"' "+msg,e,key});
        };
        if (id.empty() || !names.insert(id).second) error("","has an empty or duplicate ID");
        // 66154E reads even non-player empires. Flare="" is an item, not an absent value.
        for (const std::string key:{"Base","Race","Money","Logo","LogoMdl","Color","Flare","IsRealEmpire","IsRealEmpireOrIndependent"}) {
            auto* k=e->key(key);
            if (!k || k->vals.size()!=(key=="Color"?3:1) || (key!="Flare" && k->vals[0].s.find_first_not_of(" \t")==std::string::npos))
                error(key,"needs "+key);
            else if (std::count_if(e->keys.begin(),e->keys.end(),[&](auto& item){return lower(item.name)==lower(key);})>1)
                error(key,"has duplicate "+key);
        }
        if (lower(e->val("Base"))!="empire") error("Base","needs Base=Empire");
        checkNumbers(e,"Color",3,out,true);
        checkNumbers(e,"Money",1,out);
        for (auto flag:{"IsRealEmpire","IsRealEmpireOrIndependent","IsRandomEmpire"}) if (auto* k=e->key(flag)) {
            if (k->vals.size()!=1 || k->vals[0].q || (e->val(flag)!="0" && e->val(flag)!="1"))
                error(flag,std::string("needs numeric 0 or 1 for ")+flag);
        }
        // 66730F records the index of each state-0 empire. A later 0/0 overwrites NONE.
        bool real=e->val("IsRealEmpire")=="1", independent=e->val("IsRealEmpireOrIndependent")=="1";
        bool random=e->val("IsRandomEmpire")=="1";
        if (id=="none") {
            if (real || independent || random || lower(e->val("Race"))!="none")
                error("IsRealEmpire","must be the unowned empire (flags 0/0, Race=NONE, not random)");
        } else if (!real && !independent) {
            error("IsRealEmpireOrIndependent","would replace NONE as the unowned empire. Use Map > Repair map defaults.");
        } else if ((id=="alien" || id=="independent") && (real || random || !independent)) {
            error("IsRealEmpire","needs flags 0/1 and no random flag");
        } else if (id=="rndattackers" && (!real || !independent || !random)) {
            error("IsRandomEmpire","needs flags 1/1 and IsRandomEmpire=1");
        }
        if (id!="none" && specialEmpire(id) && lower(e->val("Race"))=="none") error("Race","cannot use Race=NONE");
    }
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
    if (ss && !ss->sub("HyperSpace")) out.push_back({true,"Missing [HyperSpace]",ss,""});
    Sec* definitions = root->sub("Empires");
    checkEmpires(definitions,out);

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
        auto owner=e->val("Owner");
        if (owner.empty() || e->vals("Owner").size()!=1 || !definitions || !definitions->sub(owner))
            out.push_back({true,"Entity '"+e->name+"' needs a defined Owner (use NONE for unowned): "+owner,e,"Owner"});
        if (!validScale(e))
            out.push_back({true,"Entity '"+e->name+"' needs three positive Scale values. Use Map > Repair map defaults.",e,worldBase(b)?"Diameter":"Scale"});
        else if (fixedScale(b) && !uniformScale(e,atof(defaultScale(b).c_str())))
            out.push_back({true,b+" '"+e->name+"' expects uniform Scale "+defaultScale(b)+". Use Map > Repair map defaults.",e,"Scale"});
        else if (worldBase(b) && badWorldScale(e))
            out.push_back({true,"World '"+e->name+"' has inconsistent Scale. Set Diameter again or repair defaults.",e,"Diameter"});
        else if (mineBase(b) && std::any_of(e->key("Scale")->vals.begin(),e->key("Scale")->vals.end(),[](auto& v){return atof(v.s.c_str())>1;}))
            out.push_back({false,"Mine '"+e->name+"' is larger than stock mines (typical Scale 0.3)",e,"Scale"});
        if (mineBase(b) && !e->hasKey("Capacity")) out.push_back({true,"Mine '"+e->name+"' needs Capacity",e,"Capacity"});
        if (b.rfind("Wreck",0)==0 && !e->hasKey("Money")) out.push_back({true,"Wreck '"+e->name+"' needs Money",e,"Money"});
        if (worldBase(b)) {
            auto* type=types ? types->sub(e->val("Type")) : nullptr;
            auto* models=type ? type->sub("PlanetModelInfo") : nullptr;
            auto model=e->val("PlanetModelInfoName");
            if (!type) out.push_back({false,"Planet type is absent from [Planet types]",e,"Type"});
            else if (model!="0" && (!models || !models->sub(model)))
                out.push_back({false,"Model '"+model+"' is not defined for "+type->name,e,"PlanetModelInfoName"});
            if (atof(e->val("Diameter").c_str())<1) out.push_back({true,"World diameter must be at least 1",e,"Diameter"});
            if (!e->hasKey("Population")) out.push_back({true,"Missing world population (use 0 for an empty world)",e,"Population"});
            if (e->val("Race").empty()) out.push_back({true,"Missing world race (use NONE for an empty world)",e,"Race"});
            if (lower(owner)=="none" && atof(e->val("Population").c_str())>0)
                out.push_back({false,"Unowned world '"+e->name+"' has population. Set to 0 for an empty world.",e,"Population"});
            auto* parent=e->parent->sub(e->val("OrbitsAround"));
            if (!parent || parent==e || (!worldBase(canonicalBase(parent->val("Base"))) && lower(parent->val("Base")).find("sun")==std::string::npos))
                out.push_back({false,"World '"+e->name+"' has no local orbit parent",e,"OrbitsAround"});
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
    if (empires.size()>8) out.push_back({true,"At most eight players are supported",root,"PlayerEmpireName"});
    std::set<std::string> players;
    for (auto& emp : empires) {
        if (emp.empty() || !definitions || !definitions->sub(emp))
            out.push_back({true, "PlayerEmpireName '" + emp + "' has no definition in [Empires]",root,"PlayerEmpireName"});
        if (!players.insert(lower(emp)).second)
            out.push_back({true, "duplicate player: " + emp,root,"PlayerEmpireName"});
        if (auto* def=definitions?definitions->sub(emp):nullptr) {
            if (specialEmpire(emp) || def->val("IsRealEmpire")!="1" || def->val("IsRealEmpireOrIndependent")!="1" || def->val("IsRandomEmpire")=="1")
                out.push_back({true,"Player must be a real, non-random empire: "+emp,root,"PlayerEmpireName"});
            if (def->val("Team").empty()) out.push_back({true,"Player needs a team: "+emp,def,"Team"});
            if (def->val("Race").empty()) out.push_back({true,"Player needs a race or SELECTABLE: "+emp,def,"Race"});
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
