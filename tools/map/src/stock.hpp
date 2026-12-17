#pragma once
#include "model.hpp"
#include <cmath>
#include <cstdlib>

namespace hmap {

// Pass canonical base names. Steam multiplayer levels store three explicit
// components even on bodies sized by Diameter and on unit-scale effects.
inline bool worldBase(const std::string& b) { return b=="Planet" || b=="PlanetMoon"; }
inline bool mineBase(const std::string& b) { return b.rfind("MineableAsteroid",0)==0; }

inline std::string defaultScale(const std::string& b) {
    if (b=="Sun") return "0.45";
    if (b=="RedSunFlare") return "0.55";
    if (b=="BlueSun") return "1.5";
    if (b=="RedSun_big") return "0.99";
    if (b.rfind("Background",0)==0) return "100";
    if (b.rfind("Ring_",0)==0 || b=="SaturnRing") return "40";
    if (mineBase(b)) return "0.3";
    return "1";
}

inline bool fixedScale(const std::string& b) {
    return b=="HyperSpaceBack" || b.rfind("Background",0)==0 || b=="JumpNode" ||
           b=="Cloud1" || b=="Nebulae" || b.rfind("MicroAsteroids",0)==0 || b.rfind("Wreck",0)==0;
}

inline void setScale(Sec* e, const std::string& scale) {
    e->setVals("Scale",{scale,scale,scale});
}

inline void sizeWorld(Sec* e) {
    const double d=atof(e->val("Diameter").c_str());
    if (!(d>=1 && d<=1e9)) return; // validation reports invalid diameter
    // Preserve the third decimal for odd diameters. fmtN rounds to two.
    std::string s=std::to_string(d/200.);
    while (s.back()=='0') s.pop_back();
    if (s.back()=='.') s.pop_back();
    setScale(e,s);
}

inline bool validScale(const Sec* e) {
    auto* k=e->key("Scale");
    if (!k || k->vals.size()!=3) return false;
    for (auto& v:k->vals) {
        char* end;
        double n=strtod(v.s.c_str(),&end);
        if (v.q || *end || !(n>0 && n<=1e9)) return false;
    }
    return true;
}

inline bool uniformScale(const Sec* e, double expected) {
    for (int i=0;i<3;++i) if (fabs(atof(e->val("Scale",i).c_str())-expected)>1e-6) return false;
    return true;
}

// Authored exceptions range from 0.296 to 1.667 of the usual world scale.
// Catch gross carry-over without rewriting those exceptions on repair.
inline bool badWorldScale(const Sec* e) {
    double scale=atof(e->val("Scale").c_str()), diameter=atof(e->val("Diameter").c_str());
    return !uniformScale(e,scale) || (diameter>0 && (200*scale<diameter/4 || 200*scale>2*diameter));
}

inline int empireSlot(const std::string& id) {
    return id.size()==7 && lower(id.substr(0,6))=="empire" && id[6]>='1' && id[6]<='8' ? id[6]-'1' : -1;
}

inline bool specialEmpire(const std::string& id) {
    auto name=lower(id);
    return name=="none" || name=="alien" || name=="independent" || name=="rndattackers";
}

}
