#include "validate.hpp"
#include <cstdlib>
#include <map>

namespace hmap {

const std::vector<std::string>& knownBases() {
    static std::vector<std::string> list = {
        "Planet", "PlanetMoon",
        "Sun", "BlueSun", "RedSun", "RedSunFlare", "RedSun_big",
        "Background1", "Background2", "Background3", "Background4", "Background5", "Background6",
        "Background7", "Background8", "Background9", "Background10", "Background11", "Background12",
        "HyperSpaceBack",
        "Asteroida1", "Asteroida2", "Asteroida3", "Asteroida4",
        "MineableAsteroid1", "MineableAsteroid2", "MineableAsteroid3", "MineableAsteroid4",
        "Storyasteroid", "Storyasteroid2", "StoryAsteroidSmall", "Storycomet", "Storycomet2",
        "MicroAsteroids", "MicroAsteroids_kicsi", "MicroAsteroids_kozepes", "MicroAsteroids_nagy", "MicroAsteroids_orias",
        "MicroAsteroids_spec_1", "MicroAsteroids_spec_2", "MicroAsteroids_spec_3",
        "Wreck1", "Wreck2", "Wreck3", "Wreck_human", "Wreck_kariak", "Wreck_napelemmel",
        "Cloud1", "Nebulae", "SaturnRing", "Ring_blue", "Ring_viola",
        "JumpNode",
        "Hero", "ShipSpaceMonster", "SolonBase", "BlackHole", "DarzokHq",
        "Storyasteroid2", "StoryAsteroidSmall", "Marionship", "mohrtehpship",
    };
    return list;
}

bool isKnownBase(const std::string& b) {
    if (b.rfind("_D_", 0) == 0 || b.rfind("_H_", 0) == 0 || b.rfind("_K_", 0) == 0) return true;
    for (auto& s : knownBases()) if (b == s) return true;
    return false;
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

static void walkQuoted(Sec* s, std::vector<std::string>& bad) {
    for (const Key& k : s->keys)
        for (const Val& v : k.vals)
            if (!v.q && !v.s.empty() && v.s[0] == '#') bad.push_back(k.name);
    for (Sec* c : s->secs) walkQuoted(c, bad);
}

static std::string lower(const std::string& s) {
    std::string o = s;
    for (auto& c : o) c = (char)tolower((unsigned char)c);
    return o;
}

std::vector<Issue> validate(Doc* d) {
    std::vector<Issue> out;
    Sec* root = d->root;

    if (root->val("MultiPlayerName").empty())
        out.push_back({true, "missing MultiPlayerName"});
    if (root->val("PlayerEmpireName").empty())
        out.push_back({true, "missing PlayerEmpireName"});
    if (!root->sub("Planet types"))
        out.push_back({true, "missing [Planet types]"});
    if (!root->sub("Races"))
        out.push_back({true, "missing [Races]"});

    std::vector<std::string> badq;
    walkQuoted(root, badq);
    for (auto& k : badq)
        out.push_back({true, "unquoted value starting with '#' in key: " + k});

    std::vector<Sec*> ents = allEntities(root);
    std::map<std::string, Sec*> byId;
    for (Sec* e : ents) byId[lower(e->name)] = e;

    for (Sec* e : ents) {
        std::string b = e->val("Base");
        if (b.empty())
            out.push_back({true, "entity '" + e->name + "' has no Base"});
        else if (!isKnownBase(b))
            out.push_back({true, "entity '" + e->name + "' has unknown Base=" + b});
        auto p = e->vals("Pos");
        if (p.size() >= 2) {
            double x = atof(p[0].c_str()), y = atof(p[1].c_str());
            if (x < -120000 || x > 120000 || y < -120000 || y > 120000)
                out.push_back({false, "entity '" + e->name + "' outside stock coordinate envelope"});
        }
    }

    for (Sec* e : ents) {
        if (e->val("Base") != "JumpNode") continue;
        std::string other = e->val("OtherNode");
        if (other.empty() || other == "0") {
            out.push_back({false, "JumpNode '" + e->name + "' has no destination (OtherNode=0)"});
            continue;
        }
        Sec* o = byId.count(lower(other)) ? byId[lower(other)] : nullptr;
        if (!o || o->val("Base") != "JumpNode")
            out.push_back({true, "JumpNode '" + e->name + "' OtherNode='" + other + "' not found"});
        else if (lower(o->val("OtherNode")) != lower(e->name))
            out.push_back({true, "JumpNode pair not reciprocal: '" + e->name + "' <-> '" + other + "'"});
        if (e->val("TravelTime") != "2")
            out.push_back({false, "JumpNode '" + e->name + "' TravelTime != 2"});
        if (e->val("Alreadyused") != "1")
            out.push_back({false, "JumpNode '" + e->name + "' Alreadyused != 1"});
    }

    std::vector<std::string> empires = root->vals("PlayerEmpireName");
    for (auto& emp : empires) {
        bool owned = false;
        for (Sec* e : ents) {
            if ((e->val("Base") == "Planet" || e->val("Base") == "PlanetMoon") &&
                lower(e->val("Owner")) == lower(emp) && atoi(e->val("Population").c_str()) > 0) {
                owned = true;
                break;
            }
        }
        if (!owned)
            out.push_back({false, "empire '" + emp + "' owns no populated planet"});
    }

    Sec* ss = root->sub("Solar systems");
    if (ss) {
        for (Sec* sys : ss->secs) {
            if (sys->name == "HyperSpace") continue;
            Sec* ents2 = sys->sub("Entities");
            if (!ents2) continue;
            Sec* sun = nullptr;
            for (Sec* e : ents2->secs)
                if (e->val("Base").find("Sun") != std::string::npos && e->name == sys->val("Sun")) sun = e;
            if (sun) {
                auto sp = sun->vals("Pos");
                if (sp.size() >= 2) {
                    double sx = atof(sp[0].c_str()), sy = atof(sp[1].c_str());
                    for (Sec* e : ents2->secs) {
                        if (e == sun) continue;
                        std::string b = e->val("Base");
                        if (b == "JumpNode" || b.find("Background") == 0 || b == "HyperSpaceBack") continue;
                        auto ep = e->vals("Pos");
                        if (ep.size() < 2) continue;
                        double dx = atof(ep[0].c_str()) - sx, dy = atof(ep[1].c_str()) - sy;
                        if (dx * dx + dy * dy < 10000.0 * 10000.0)
                            out.push_back({false, "entity '" + e->name + "' inside the sun damage zone"});
                    }
                }
            }
        }
    }

    return out;
}

}
