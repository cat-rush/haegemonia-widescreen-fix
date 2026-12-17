#include "gui.hpp"
#include "validate.hpp"
#include "stock.hpp"
#include "../../script/src/inflate.hpp"
#include <commdlg.h>
#include <objidl.h>
#include <shlobj.h>
#include <gdiplus.h>
#include <windowsx.h>
#include <functional>
#include <algorithm>
#include <fstream>
#include <sstream>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <set>
#include <memory>
#include <random>
#include <numeric>
#include <stdexcept>

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "comdlg32.lib")

namespace hmap {

struct DrawingSession {
    ULONG_PTR token = 0;
    DrawingSession() { Gdiplus::GdiplusStartupInput i; Gdiplus::GdiplusStartup(&token,&i,nullptr); }
    ~DrawingSession() { if (token) Gdiplus::GdiplusShutdown(token); }
};
static void initDrawing() { static DrawingSession session; }

static App* g_app = nullptr;
static WNDPROC g_oldTreeProc = nullptr;
static const wchar_t* kMain = L"HMapMain";
static const wchar_t* kCanvas = L"HMapCanvas";
static const wchar_t* kIns = L"HMapIns";
static const wchar_t* kGameDir = L"C:\\Program Files (x86)\\Steam\\steamapps\\common\\Haegemonia Legions of Iron";

static bool testMode() {
    wchar_t tst[64] = L"";
    return GetEnvironmentVariableW(L"MAPED_UITEST", tst, 64) > 0;
}

enum {
    IDC_TREE = 100, IDC_CANVAS, IDC_STATUS, IDC_SYSTEMCOMBO, IDC_INFO, IDC_SYSVIEWCHK, IDC_ROTATE_VIEW,
    IDC_SYSTEM_LABEL,
    ID_TOOL_NEW = 200, ID_TOOL_OPEN, ID_TOOL_SAVE, ID_TOOL_UNDO, ID_TOOL_REDO, ID_TOOL_DEL,
    ID_TOOL_PLANET, ID_TOOL_SUN, ID_TOOL_AST, ID_TOOL_WRECK, ID_TOOL_JUMP, ID_TOOL_ROUTE, ID_TOOL_EMPIRE, ID_TOOL_DEPLOY,
    IDM_NEW = 1000, IDM_OPEN, IDM_SAVE, IDM_SAVEAS, IDM_DEPLOY, IDM_EXIT,
    IDM_UNDO, IDM_REDO, IDM_DEL, IDM_COPY, IDM_PASTE,
    IDM_ADD_PLANET, IDM_ADD_SUN, IDM_ADD_AST, IDM_ADD_WRECK, IDM_ADD_JUMP, IDM_ADD_ROUTE, IDM_ADD_EMPIRE,
    IDM_VALIDATE, IDM_ABOUT, IDM_REPAIR,
    IDM_SETTINGS = 1041, IDM_SYSTEMS, IDM_GALAXY, IDM_BALANCE, IDM_DRAFT, IDM_PORTABLE, IDM_LOCALIZED,
    IDM_T_EXPAND = 1100, IDM_T_COLLAPSE, IDM_T_EXPANDALL, IDM_T_COLLAPSEALL, IDM_T_DEL,
    IDB_ROWDEL = 5000, IDB_ROWAUX = 6000,
};

std::string App::w2u(const std::wstring& w) {
    if (w.empty()) return "";
    size_t len = wcslen(w.c_str());
    if (len == 0) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)len, nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)len, &s[0], n, nullptr, nullptr);
    return s;
}

std::wstring App::u2w(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), &w[0], n);
    return w;
}

std::string App::getW(HWND h) {
    int n = GetWindowTextLengthW(h);
    std::wstring w(n, L'\0');
    GetWindowTextW(h, &w[0], n + 1);
    return w2u(w);
}

void App::setW(HWND h, const std::string& s) {
    SetWindowTextW(h, u2w(s).c_str());
}

static std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t')) a++;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t')) b--;
    return s.substr(a, b - a);
}

static std::string shortSys(const std::string& n) {
    return n.size() >= 7 && lower(n.substr(n.size()-7)) == " system" ? n.substr(0,n.size()-7) : n;
}

static std::string fmtN(double v) {
    char b[64];
    snprintf(b, sizeof(b), "%.2f", v);
    size_t n = strlen(b);
    while (n > 1 && b[n - 1] == '0') b[--n] = 0;
    if (n > 1 && b[n - 1] == '.') b[--n] = 0;
    return b;
}

static COLORREF hsv(double h, double s, double v) {
    h = fmod(h, 360.0);
    if (h < 0) h += 360;
    double c = v * s;
    double x = c * (1 - fabs(fmod(h / 60.0, 2) - 1));
    double m = v - c;
    double r = 0, g = 0, b = 0;
    if (h < 60) { r = c; g = x; }
    else if (h < 120) { r = x; g = c; }
    else if (h < 180) { g = c; b = x; }
    else if (h < 240) { g = x; b = c; }
    else if (h < 300) { r = x; b = c; }
    else { r = c; b = x; }
    return RGB((int)((r + m) * 255), (int)((g + m) * 255), (int)((b + m) * 255));
}

static COLORREF routeColor(const std::string& dest) {
    unsigned h = 2166136261u;
    for (char c : dest) { h ^= (unsigned char)c; h *= 16777619u; }
    return hsv((double)(h % 360), 0.75, 0.9);
}

static bool rgbValue(const std::string&,COLORREF&);
static void chooseRGB(HWND,HWND);
static COLORREF ownerColor(const std::string& o) {
    if (g_app && g_app->doc && !o.empty() && lower(o)!="none") {
        auto* defs=g_app->doc->root->sub("Empires");
        auto* e=defs?defs->sub(o):nullptr;
        COLORREF c;
        if (e && rgbValue(joinComma(e->vals("Color")),c)) return c;
    }
    if (o == "Empire1") return RGB(225, 90, 70);
    if (o == "Empire2") return RGB(90, 195, 90);
    if (o == "Empire3") return RGB(95, 115, 225);
    if (o == "Empire4") return RGB(230, 200, 60);
    if (o == "Empire5") return RGB(230, 130, 60);
    if (o == "Empire6") return RGB(190, 90, 220);
    if (o.empty() || lower(o) == "none") return RGB(145, 145, 145);
    return hsv((double)(std::hash<std::string>{}(o) % 360), 0.7, 0.85);
}

static bool isShipBase(const std::string& b);

static bool unitMarker(const std::string& b) {
    return isShipBase(b) || b=="Hero" || b=="DarzokHq";
}

static bool asteroidBase(const std::string& b) {
    return b.rfind("Asteroida",0)==0 || b.rfind("MineableAsteroid",0)==0 ||
           b=="Storyasteroid" || b=="Storyasteroid2" || b=="StoryAsteroidSmall" ||
           b=="Storycomet" || b=="Storycomet2";
}

// Outer XY extents of the stock unit-scale fields used by the draft tool.
static int fieldExtent(const std::string& base) {
    if (base=="MicroAsteroids_kicsi") return 600;
    if (base=="MicroAsteroids_kozepes") return 1800;
    if (base=="MicroAsteroids_nagy") return 3500;
    if (base=="MicroAsteroids_orias") return 5500;
    if (base=="Cloud1") return 7000;
    if (base=="Nebulae") return 4500;
    return 0;
}

static int glyphR(const std::string& base) {
    if (base.find("Sun") != std::string::npos) return 13;
    if (base == "Planet") return 9;
    if (base == "PlanetMoon") return 5;
    if (base == "JumpNode") return 8;
    if (base.rfind("MicroAsteroids", 0) == 0) return 11;
    if (base.rfind("MineableAsteroid", 0) == 0) return 7;
    if (asteroidBase(base)) return 5;
    if (unitMarker(base)) return 8;
    if (base.rfind("Wreck", 0) == 0) return 6;
    if (base.rfind("Background", 0) == 0 || base == "HyperSpaceBack") return 0;
    if (base.rfind("Ring_", 0) == 0 || base == "SaturnRing" || base.rfind("Cloud", 0) == 0 || base == "Nebulae") return 14;
    return 6;
}

static std::string readFile(const std::string& path) {
    std::wstring w = App::u2w(path);
    FILE* f = _wfopen(w.c_str(), L"rb");
    if (!f) return "";
    std::string out;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz > 0) {
        out.resize(sz);
        if (fread(&out[0], 1, sz, f) != (size_t)sz) out.clear();
    }
    fclose(f);
    return out;
}

static bool writeFile(const std::string& path, const std::string& content) {
    // Never truncate a working map or language table before the new bytes are complete.
    wchar_t full[MAX_PATH], temp[MAX_PATH], *leaf = nullptr;
    DWORD n = GetFullPathNameW(App::u2w(path).c_str(), MAX_PATH, full, &leaf);
    if (!n || n >= MAX_PATH || !leaf) return false;
    std::wstring dir(full, leaf);
    if (!GetTempFileNameW(dir.c_str(), L"hme", 0, temp)) return false;
    FILE* f = _wfopen(temp, L"wb");
    bool ok = f && fwrite(content.data(), 1, content.size(), f) == content.size();
    if (f && fclose(f)) ok = false;
    if (ok) ok = MoveFileExW(temp, full, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
    if (!ok) DeleteFileW(temp);
    return ok;
}

static bool fileExists(const std::string& p) {
    DWORD attr = GetFileAttributesW(App::u2w(p).c_str());
    return attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY);
}

std::string App::entLabel(Sec* e) {
    Sec* nm = e->sub("Name");
    std::string en = nm ? nm->val("english") : "";
    if (!en.empty() && en != "0") return en;
    return e->name;
}

static std::string labelText(Sec* s) {
    if (!s->parent) {
        std::string n = s->val("MultiPlayerName");
        return "Map: " + (n.empty() ? std::string("(untitled)") : n);
    }
    if (s->hasKey("Base") && s->parent && s->parent->name == "Entities")
        return g_app->entLabel(s);
    return s->name;
}

std::vector<Sec*> App::systems() {
    std::vector<Sec*> out;
    if (!doc) return out;
    Sec* ss = doc->root->sub("Solar systems");
    if (!ss) return out;
    for (Sec* s : ss->secs)
        if (lower(s->name) != "hyperspace") out.push_back(s);
    return out;
}

std::vector<Sec*> App::entitiesOf(Sec* sys) {
    std::vector<Sec*> out;
    if (!sys) return out;
    Sec* ents = sys->sub("Entities");
    if (!ents) return out;
    for (Sec* e : ents->secs) out.push_back(e);
    return out;
}

Sec* App::sysOfEntity(Sec* e) {
    if (!e) return nullptr;
    Sec* p = e->parent;
    if (p && p->name == "Entities" && p->parent && p->parent->val("Base") == "SolarSystem")
        return p->parent;
    return nullptr;
}

static bool ringBase(const std::string& b) { return b=="SaturnRing" || b.rfind("Ring_",0)==0; }
static double displayRadius(const Ent& e, double zoom);

void App::collectEnts(Sec* sys, std::vector<Ent>& out) {
    if (!sys) return;
    Sec* ents = sys->sub("Entities");
    if (!ents) return;
    for (Sec* e : ents->secs) {
        Ent en;
        en.sec = e;
        en.id = e->name;
        en.base = canonicalBase(e->val("Base"));
        en.owner = e->val("Owner");
        Sec* nm = e->sub("Name");
        if (nm) en.name = nm->val("english");
        std::vector<std::string> p = e->vals("Pos");
        if (p.size() >= 3) {
            en.x = (float)atof(p[0].c_str());
            en.y = (float)atof(p[1].c_str());
            en.z = (float)atof(p[2].c_str());
        }
        if (en.base=="Planet" || en.base=="PlanetMoon") {
            en.diameter=atof(e->val("Diameter").c_str());
            if (!std::isfinite(en.diameter) || en.diameter<=0) en.diameter=en.base=="Planet"?2000:1000;
        } else {
            en.sc = (float)atof(e->val("Scale").c_str());
            if (!std::isfinite(en.sc) || en.sc <= 0) en.sc = 1;
        }
        out.push_back(en);
    }
    // Rings can precede the host and be slightly off center (E3M3 Beta Five).
    // Match in the projected plane, ignoring Z. Reserve space for the rim and label.
    for (auto& ring:out) if (ringBase(ring.base)) {
        Ent* host=nullptr;
        double offset=0;
        for (auto& body:out) if (body.base=="Planet" || body.base=="PlanetMoon") {
            double d=hypot(body.x-ring.x,body.y-ring.y);
            if (d<=body.diameter*.1 && (!host || d<offset)) { host=&body; offset=d; }
        }
        if (host) {
            ring.ringInnerPx=displayRadius(*host,zoom)+offset*zoom;
            host->labelExtentPx=std::max(host->labelExtentPx,displayRadius(ring,zoom)+offset*zoom);
        }
    }
}

// Symbolic sizes: each family has different model units. Keep tiny moons selectable.
static double displayRadius(const Ent& e, double zoom) {
    const double factor=std::clamp(sqrt(zoom/.02),.6,4.);
    auto planet=[&](double diameter){return std::clamp(diameter*.0045*factor,2.8,160.);};
    if (e.base=="Planet" || e.base=="PlanetMoon") return planet(e.diameter);
    if (ringBase(e.base)) {
        // Keep both strokes and the rim hit target clear of the planet, even at minimum zoom.
        if (e.ringInnerPx>0) return e.ringInnerPx+6.+std::min(.5*e.sc*factor,160.);
        return std::clamp(.62*e.sc*factor,2.8,160.);
    }
    if (e.base.find("Sun")!=std::string::npos) return std::clamp((e.base=="Sun"?48.:28.)*e.sc*factor,2.8,160.);
    return glyphR(e.base);
}

// View space is Y-up. Rotate both the scene and its center; pan stays in world units.
struct CanvasXY { double x, y; };

static CanvasXY toView(const App& a, double x, double y) {
    return a.rotateCW ? CanvasXY{y,-x} : CanvasXY{x,y};
}

static CanvasXY fromView(const App& a, double right, double up) {
    return a.rotateCW ? CanvasXY{-up,right} : CanvasXY{right,up};
}

static CanvasXY canvasToWorld(const App& a, POINT pt) {
    RECT rc;
    GetClientRect(a.hCanvas, &rc);
    auto d=fromView(a,(pt.x-rc.right/2.0)/a.zoom,(rc.bottom/2.0-pt.y)/a.zoom);
    return {a.panX+d.x,a.panY+d.y};
}

Sec* App::pickEntity(const std::vector<Ent>& ents, POINT pt) {
    auto [wx,wy]=canvasToWorld(*this,pt);
    Sec* best = nullptr;
    double bestD = 1e18;
    for (auto& e : ents) {
        if (e.base.find("Background") == 0 || e.base == "HyperSpaceBack") continue;
        double dx = (e.x - wx) * zoom, dy = (e.y - wy) * zoom;
        double d = sqrt(dx * dx + dy * dy);
        double r = displayRadius(e,zoom);
        double score=ringBase(e.base)?fabs(d-r):d;
        if (score < (ringBase(e.base)?5.:r+5.) && (score < bestD || (score==bestD && unitMarker(e.base)))) {
            bestD=score;
            best=e.sec;
        }
    }
    return best;
}

void App::setDirty() {
    dirty = true;
    updateTitle();
}

void App::updateTitle() {
    std::string t = filePath.empty() ? "Untitled map" : filePath;
    t += dirty ? " *" : "";
    t += "  -  Haegemonia Map Editor";
    SetWindowTextW(hMain, u2w(t).c_str());
}

static void frameSystem(App* a, Sec* sys);

static std::string zoomText(double pixelsPerUnit) {
    char text[32];
    snprintf(text,sizeof(text),"%.2fx",pixelsPerUnit*100.0);
    return text;
}

void App::updateStatus() {
    if (!hStatus) return;
    bool hasDoc = doc != nullptr;
    for (int id:{IDM_SAVE,IDM_SAVEAS,IDM_DEPLOY,IDM_PORTABLE,IDM_LOCALIZED,IDM_VALIDATE,IDM_ADD_ROUTE,IDM_REPAIR})
        EnableMenuItem(GetMenu(hMain),id,MF_BYCOMMAND|(hasDoc?MF_ENABLED:MF_GRAYED));
    EnableWindow(GetDlgItem(hCanvas,IDC_ROTATE_VIEW),hasDoc);
    EnableWindow(cboSys,hasDoc);
    EnableWindow(chkSysOnly,hasDoc);
    for (int id = IDM_SETTINGS; id <= IDM_DRAFT; ++id) {
        EnableWindow(GetDlgItem(hMain, id), hasDoc);
        EnableMenuItem(GetMenu(hMain), id, MF_BYCOMMAND | (hasDoc ? MF_ENABLED : MF_GRAYED));
    }
    for (HWND b : {hBtnPlanet, hBtnSun, hBtnAst, hBtnWreck, hBtnJump, hBtnRoute, hBtnEmpire, hBtnValidate})
        if (b) EnableWindow(b, hasDoc);
    if (!doc) {
        SendMessageW(hStatus,SB_SETTEXTW,0,(LPARAM)L"New map: Ctrl+N     Open map: Ctrl+O");
        return;
    }
    std::string s1 = doc->root->val("MultiPlayerName");
    if (s1.empty()) s1="Untitled map";
    if (!filePath.empty()) s1+="    |    "+filePath;
    std::string s2;
    if (curSys) {
        s2 = "System: " + shortSys(curSys->name) + "  Entities: " + std::to_string(entitiesOf(curSys).size());
    }
    std::string s3 = "Zoom: " + zoomText(zoom);
    SendMessageW(hStatus, SB_SETTEXTW, 0, (LPARAM)u2w(s1).c_str());
    SendMessageW(hStatus, SB_SETTIPTEXTW, 0, (LPARAM)u2w(filePath).c_str());
    SendMessageW(hStatus, SB_SETTEXTW, 1, (LPARAM)u2w(s2).c_str());
    SendMessageW(hStatus, SB_SETTEXTW, 2, (LPARAM)u2w(s3).c_str());
}

void App::pushUndo() {
    if (noUndo || !doc) return;
    undo.push_back(serialize(doc));
    if (undo.size() > 100) undo.erase(undo.begin());
    redo.clear();
    setDirty();
}

void App::doUndo(bool redoMode) {
    if (!doc) return;
    flushRows(true);
    auto& from = redoMode ? redo : undo;
    auto& to = redoMode ? undo : redo;
    if (from.empty()) return;
    std::string s = from.back();
    std::vector<int> sp = sel ? sel->path() : std::vector<int>();
    std::string sk = selKey ? selKey->name : "";
    Doc* nd;
    try {
        nd = parse(s);
    } catch (std::exception& e) {
        MessageBoxA(hMain, e.what(), "Undo failed", MB_ICONERROR);
        return;
    }
    from.pop_back();
    to.push_back(serialize(doc));
    if (to.size() > 100) to.erase(to.begin());
    delete doc;
    doc = nd;
    Sec* sec = doc->root;
    sel = doc->root->at(sp);
    if (!sel) sel = sec;
    selKey = nullptr;
    if (!sk.empty()) {
        Key* k = sel->key(sk);
        if (k) { selKey = k; selKeyOwner = sel; }
    }
    Sec* sy = nullptr;
    if (sel && sel->val("Base") == "SolarSystem") sy = sel;
    else sy = sysOfEntity(sel);
    if (sy) curSys = sy;
    else {
        std::vector<Sec*> sys = systems();
        curSys = sys.empty() ? nullptr : sys[0];
    }
    rebuildTree();
    rebuildSysCombo();
    rebuildInspector();
    refreshCanvas();
    updateStatus();
    dirty = true;
    updateTitle();
}

void App::updateLabel(Sec* s) {
    if (!s || !hTree) return;
    auto it = s2t.find(s);
    if (it == s2t.end()) return;
    std::wstring t = u2w(labelText(s));
    TVITEMW iv = {};
    iv.hItem = it->second;
    iv.mask = TVIF_TEXT;
    iv.pszText = &t[0];
    TreeView_SetItem(hTree, &iv);
}

void App::syncRows(const char* field) {
    if (updating) return;
    updating = true;
    for (auto& r : rows) {
        if (r.fname != field || !r.owner) continue;
        std::string sn = r.fname, kn = r.fname;
        size_t dot = r.fname.find('.');
        if (dot != std::string::npos) { sn = r.fname.substr(0, dot); kn = r.fname.substr(dot + 1); }
        Sec* t = dot == std::string::npos ? r.owner : r.owner->sub(sn);
        std::vector<std::string> cur;
        if (t) {
            Key* k = t->key(kn);
            if (k) for (auto& v : k->vals) cur.push_back(v.s);
        }
        std::string txt = joinComma(cur);
        if (trim(getW(r.ed)) != txt) setW(r.ed, txt);
        r.displayed = trim(getW(r.ed));
    }
    updating = false;
}

static void refreshModels(App* app, Sec* planet);
static std::string catOf(const std::string& b);

static std::string localOrbit(Sec* entities,const std::string& base,double x,double y,Sec* self=nullptr) {
    auto sun=entities->parent->val("Sun");
    std::string star,nearest;
    double best=1e30;
    for (auto* e:entities->secs) {
        if (e==self) continue;
        auto kind=canonicalBase(e->val("Base"));
        if (catOf(kind)=="sun" && (star.empty() || lower(e->name)==lower(sun))) star=e->name;
        if (base=="PlanetMoon" && kind=="Planet") {
            double d=hypot(atof(e->val("Pos",0).c_str())-x,atof(e->val("Pos",1).c_str())-y);
            if (d<best) { best=d; nearest=e->name; }
        }
    }
    return nearest.empty()?star:nearest;
}

// A base switch is a conversion, not a copy. In particular a rock's arbitrary
// XYZ scale must not follow it into a mine, nor a sky's 100x into hyperspace.
static void changeEntityBase(Sec* e,const std::string& before,const std::string& after) {
    if (before==after || !isKnownBase(after)) return;
    if (worldBase(after)) {
        if (!e->hasKey("Diameter")) e->setVal("Diameter",after=="Planet"?"2000":"1000");
        sizeWorld(e);
        e->setVal("OrbitsAround",localOrbit(e->parent,after,atof(e->val("Pos",0).c_str()),atof(e->val("Pos",1).c_str()),e));
    } else if (fixedScale(after) || catOf(before)!=catOf(after) || mineBase(before)!=mineBase(after) ||
               catOf(after)=="sun" || !validScale(e)) setScale(e,defaultScale(after));
    if (mineBase(before) && !mineBase(after)) e->delKey("Capacity");
    if (mineBase(after) && !e->hasKey("Capacity")) e->setVal("Capacity","10000");
    if (catOf(after)=="wreck" && !e->hasKey("Money")) e->setVal("Money","1000");
}
static bool listField(const std::string& key) {
    static const std::set<std::string> fields = {"Pos", "Rot", "Scale", "PlayerStartPos", "PlayerEmpireName",
        "Ambient", "Diffuse", "Specular", "Position", "Color", "Neutral", "RotateAxis"};
    return fields.count(key) != 0;
}

void App::flushRows(bool recordUndo) {
    if (updating || !doc) return;
    bool chg = false;
    for (auto& r : rows) {
        if (r.fname.empty() || !r.owner) continue;
        if (r.displayed != trim(getW(r.ed))) { chg = true; break; }
    }
    if (chg && recordUndo && !liveDirty) pushUndo();
    bool headerChanged = false;
    Sec* typeChanged = nullptr;
    Sec *converted=nullptr,*resized=nullptr,*unowned=nullptr;
    std::string previousBase;
    for (auto& r : rows) {
        if (r.fname.empty() || !r.owner) continue;
        std::string sn = r.fname, kn = r.fname;
        size_t dot = r.fname.find('.');
        if (dot != std::string::npos) { sn = r.fname.substr(0, dot); kn = r.fname.substr(dot + 1); }
        Sec* t = dot == std::string::npos ? r.owner : r.owner->sub(sn);
        std::string text = trim(getW(r.ed));
        if (r.displayed == text) continue;
        // Don't release a colony or inherit an intermediate type while the user
        // is still typing. Selection, focus loss and saving all commit the row.
        if (!recordUndo && (kn=="Owner" || kn=="Base")) continue;
        r.displayed = text;
        if (kn == "Base") baseChanged = true;
        if (t && t->parent && t->parent->name=="Entities") {
            if (kn=="Base") { converted=t; previousBase=canonicalBase(t->val("Base")); }
            if (kn=="Diameter") resized=t;
            if (kn=="Owner" && (text.empty() || lower(text)=="none")) {
                unowned=t;
                text="NONE";
            }
        }
        if (kn == "Type") typeChanged = r.owner;
        if (t == doc->root) headerChanged = true;
        if (text.empty() && kn=="Flare" && t && t->parent && t->parent->name=="Empires") {
            t->setVal(kn,"");
        } else if (text.empty()) {
            if (t && t->key(kn)) {
                if (selKey == t->key(kn)) selKey = nullptr;
                t->delKey(kn);
            }
        } else {
            if (!t) t = r.owner->addSub(sn);
            if (listField(kn) || t->vals(kn).size() > 1) t->setVals(kn, splitComma(text));
            else t->setVal(kn, text);
            if (t == doc->root && rows.size() == 1 && !sel) selKey = t->key(kn);
        }
    }
    if (chg) {
        if (converted) {
            changeEntityBase(converted,previousBase,canonicalBase(converted->val("Base")));
            syncRows("Scale");
        }
        if (resized && worldBase(canonicalBase(resized->val("Base")))) sizeWorld(resized);
        if (unowned) {
            if (worldBase(canonicalBase(unowned->val("Base")))) {
                unowned->setVal("Population","0"); unowned->setVal("Race","NONE");
                syncRows("Population"); syncRows("Race");
            }
            syncRows("Owner");
        }
        if (typeChanged) refreshModels(this,typeChanged);
        if (headerChanged) rebuildTree(); // deleting a header can invalidate all deque key pointers
        for (auto& r : rows)
            if (!r.fname.empty() && r.owner) {
                for (Sec* x = r.owner; x; x = x->parent) updateLabel(x);
            }
        refreshCanvas();
        updateStatus();
    }
    liveDirty = false;
}

static std::vector<std::string> optionsFor(App* a, const std::string& fname, Sec* owner);
static Sec* makeEmpire(const std::string& id, int idx);
static bool isProtected(Sec* s);

static std::vector<std::string> entityFields(const std::string& b) {
    std::vector<std::string> f;
    f.push_back("Base");
    if (b == "Planet" || b == "PlanetMoon") {
        f.push_back("Type");
        f.push_back("PlanetModelInfoName");
    }
    f.push_back("Owner");
    f.push_back("Race");
    f.push_back("Pos");
    if (b == "Planet" || b == "PlanetMoon") {
        f.push_back("Diameter");
        f.push_back("Population");
        f.push_back("OrbitsAround");
        f.push_back("OrbitRoll");
    }
    if (b == "JumpNode") {
        f.push_back("OtherNode");
        f.push_back("TravelTime");
        f.push_back("Alreadyused");
    }
    if (b.rfind("MineableAsteroid", 0) == 0) f.push_back("Capacity");
    if (b.rfind("Wreck", 0) == 0) f.push_back("Money");
    if (isShipBase(b)) {
        f.push_back("Formation");
        f.push_back("NeededNumberOfShips");
        f.push_back("DisableAIControl");
        f.push_back("Hidden");
        f.push_back("PathFinding");
        f.push_back("TestUnit");
        f.push_back("Rank");
        f.push_back("Deployed");
        f.push_back("DeployedTo");
        f.push_back("CanRefill");
    }
    f.push_back("Rot");
    if (b!="Planet" && b!="PlanetMoon") f.push_back("Scale");
    f.push_back("Name.english");
    return f;
}

static std::vector<std::string> systemFields(bool hyperspace) {
    std::vector<std::string> f = {"Base", "Ambient", "Sun"};
    if (hyperspace) f.push_back("Real");
    f.push_back("PointLight.Diffuse");
    f.push_back("PointLight.Specular");
    f.push_back("PointLight.Position");
    f.push_back("Name.english");
    return f;
}

static std::vector<std::string> empireFields(const std::string& id) {
    (void)id;
    std::vector<std::string> f = {"Base", "Logo", "LogoMdl", "MaxFuel", "Color", "Flare",
        "IsRealEmpire", "IsRealEmpireOrIndependent", "Team", "Money", "Race",
        "MaxShipGroupNr", "MaxSpyGroupNr", "MaxSpecialGroupNr", "CompletedResearchPoints",
        "ResearchList", "AIMode", "IsRandomEmpire", "Neutral", "CanSeeInfo", "SeenOnEmpireInfoScreen",
        "AISettings.ResearchList", "AISettings.ResearchPoints"};
    f.push_back("Name.english");
    return f;
}

static std::vector<std::string> headerFields() {
    return {"MultiPlayerName", "MultiPlayerDesc", "PlayerEmpireName", "Skirmish", "Script",
            "NextLevelName", "WinAutomaticly", "LevelNr", "TransferNeededToSave", "TransferNeededToSelect",
            "TransferSquadsNr", "TransferHeroesNr", "PlayerSolarSystem", "PlayerStartPos"};
}

void App::rebuildInspector() {
    if (!hIns || !doc) return;
    // Don't paint intermediate controls while replacing the selection.
    SendMessageW(hIns,WM_SETREDRAW,FALSE,0);
    scrollY=0;
    for (auto& r : rows) {
        if (r.lbl) DestroyWindow(r.lbl);
        if (r.aux) DestroyWindow(r.aux);
        if (r.ed) DestroyWindow(r.ed);
        if (r.del) DestroyWindow(r.del);
    }
    rows.clear();
    liveDirty = baseChanged = false;
    std::vector<std::string> fields;
    Sec* baseOwner = nullptr;
    if (selKey && selKeyOwner) {
        fields.push_back(selKey->name);
        baseOwner = selKeyOwner;
    } else if (sel) {
        baseOwner = sel;
        bool isEnt = sel->parent && sel->parent->name == "Entities";
        if (isEnt) fields = entityFields(canonicalBase(sel->val("Base")));
        else if (sel->val("Base") == "SolarSystem") fields = systemFields(sel->name == "HyperSpace");
        else if (sel->parent && sel->parent->name == "Empires") fields = empireFields(sel->name);
        else if (sel==doc->root) {
            fields=headerFields();
            for (auto& k:sel->keys) if (std::find(fields.begin(),fields.end(),k.name)==fields.end()) fields.push_back(k.name);
        }
        else for (auto& k : sel->keys) fields.push_back(k.name);
    } else {
        baseOwner = doc->root;
        fields = headerFields();
    }
    for (size_t i = 0; i < fields.size(); i++) {
        Row r;
        r.fname = fields[i];
        r.owner = baseOwner;
        r.disp = fields[i] == "Name.english" ? "Name (English)" : fields[i];
        if (r.disp.rfind("PointLight.",0)==0) r.disp="Light: "+r.disp.substr(11);
        if (r.disp=="PlanetModelInfoName") r.disp="Planet model";
        if (r.disp=="TransferNeededToSave") r.disp="Transfer to save";
        if (r.disp=="TransferNeededToSelect") r.disp="Transfer to select";
        std::string sn = fields[i], kn = fields[i];
        size_t dot = fields[i].find('.');
        if (dot != std::string::npos) { sn = fields[i].substr(0, dot); kn = fields[i].substr(dot + 1); }
        Sec* t = dot == std::string::npos ? baseOwner : baseOwner->sub(sn);
        if (t) {
            Key* k = t->key(kn);
            if (k) r.k = k;
        }
        r.lbl = CreateWindowExW(0, L"STATIC", u2w(r.disp).c_str(),
            WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX | SS_CENTERIMAGE | SS_ENDELLIPSIS,
            0,0,0,0,hIns,nullptr,inst,nullptr);
        std::vector<std::string> opts = optionsFor(this, fields[i], baseOwner);
        bool isEnt = baseOwner && baseOwner->parent && baseOwner->parent->name == "Entities";
        bool fixedBase = fields[i] == "Base" && !isEnt;
        auto base=canonicalBase(baseOwner->val("Base"));
        bool randomName=fields[i]=="Name.english" && (base=="Planet" || base=="PlanetMoon");
        bool color = kn=="Color" || kn=="Ambient" || kn=="Specular" || kn=="Diffuse";
        static const std::set<std::string> integers={"Money","Population","Capacity","Diameter","LevelNr","MaxShipGroupNr","MaxSpyGroupNr","MaxSpecialGroupNr","NeededNumberOfShips"};
        bool number=integers.count(kn)!=0;
        if (!opts.empty()) {
            r.ed = CreateWindowExW(0, WC_COMBOBOXW, L"", WS_CHILD | WS_VISIBLE | CBS_DROPDOWN | CBS_AUTOHSCROLL | WS_VSCROLL | WS_TABSTOP, 0,0,0,0, hIns, (HMENU)(INT_PTR)(i + 1), inst, nullptr);
            for (auto& o : opts) SendMessageW(r.ed, CB_ADDSTRING, 0, (LPARAM)u2w(o).c_str());
        } else {
            DWORD st = WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | WS_TABSTOP | WS_BORDER;
            if (fixedBase) st |= ES_READONLY;
            if (number) st |= ES_NUMBER;
            r.ed = CreateWindowExW(0, WC_EDITW, L"", st, 0,0,0,0, hIns, (HMENU)(INT_PTR)(i + 1), inst, nullptr);
        }
        if (fixedBase) SendMessageW(r.ed, EM_SETREADONLY, TRUE, 0);
        if (color || number || randomName) {
            r.aux=CreateWindowExW(0,number?UPDOWN_CLASSW:L"BUTTON",randomName?L"Roll":color?L"...":L"",
                WS_CHILD|WS_VISIBLE|(number?(UDS_SETBUDDYINT|UDS_ARROWKEYS|UDS_NOTHOUSANDS):WS_TABSTOP),
                0,0,0,0,hIns,(HMENU)(INT_PTR)(IDB_ROWAUX+i),inst,nullptr);
            if (!number) SendMessageW(r.aux,WM_SETFONT,(WPARAM)hFont,FALSE);
            if (number) {
                SendMessageW(r.aux,UDM_SETBUDDY,(WPARAM)r.ed,0);
                SendMessageW(r.aux,UDM_SETRANGE32,0,2147483647);
                setW(r.ed,"");
            }
        }
        if (r.k) {
            std::vector<std::string> cur;
            for (auto& v : r.k->vals) cur.push_back(v.s);
            setW(r.ed, joinComma(cur));
        }
        r.del = CreateWindowExW(0, L"BUTTON", L"x", WS_CHILD | WS_VISIBLE | WS_TABSTOP, 0,0,0,0, hIns, (HMENU)(INT_PTR)(IDB_ROWDEL + i), inst, nullptr);
        bool required = (isEnt && (kn=="Base" || kn=="Owner" || kn=="Scale" || kn=="Diameter" || kn=="Population")) ||
            (baseOwner->parent && baseOwner->parent->name=="Empires" &&
             (kn=="Logo" || kn=="LogoMdl" || kn=="Money" || kn=="Color" || kn=="Flare" || kn=="Race" ||
              kn=="IsRealEmpire" || kn=="IsRealEmpireOrIndependent"));
        if (!r.k || fixedBase || required) ShowWindow(r.del, SW_HIDE);
        for (HWND c : {r.lbl, r.ed, r.del}) SendMessageW(c, WM_SETFONT, (WPARAM)hFont, FALSE);
        // A combo can display the list's casing instead of the original spelling.
        r.displayed = trim(getW(r.ed));
        rows.push_back(std::move(r));
    }
    setW(lblInfo,sel && sel->parent ? "Properties: " + sel->name : "Map properties");
    SendMessageW(hIns,WM_SETREDRAW,TRUE,0);
    SendMessageW(hIns,WM_SIZE,0,0);
}

void App::rebuildSysCombo() {
    if (!cboSys) return;
    SendMessageW(cboSys, CB_RESETCONTENT, 0, 0);
    int idx = 0, cur = -1;
    for (Sec* s : systems()) {
        SendMessageW(cboSys, CB_ADDSTRING, 0, (LPARAM)u2w(shortSys(s->name)).c_str());
        if (s == curSys) cur = idx;
        idx++;
    }
    if (cur < 0) cur = 0;
    SendMessageW(cboSys, CB_SETCURSEL, cur, 0);
}

static bool isShipBase(const std::string& b) {
    if (b.rfind("_D_", 0) == 0 || b.rfind("_H_", 0) == 0 || b.rfind("_K_", 0) == 0) return true;
    return b == "ShipSpaceMonster" || b == "SolonBase" || b == "SolonBase_active" || b == "Marionship" || b == "mohrtehpship";
}

static int entGroup(const std::string& base) {
    if (base.find("Sun") != std::string::npos) return 0;
    if (base == "Planet" || base == "PlanetMoon") return 1;
    if (base == "JumpNode") return 2;
    if (base.rfind("Asteroida", 0) == 0 || base.rfind("MineableAsteroid", 0) == 0 ||
        base.rfind("Wreck", 0) == 0) return 3;
    if (isShipBase(base)) return 4;
    return 5;
}

static void collectExpanded(HWND tree, HTREEITEM h, std::vector<int>& path, std::vector<std::vector<int>>& out) {
    if (!h) return;
    if (TreeView_GetItemState(tree, h, TVIS_EXPANDED) & TVIS_EXPANDED) out.push_back(path);
    path.push_back(0);
    int idx = 0;
    for (HTREEITEM c = TreeView_GetChild(tree, h); c; c = TreeView_GetNextSibling(tree, c)) {
        path.back() = idx++;
        collectExpanded(tree, c, path, out);
    }
    path.pop_back();
}

static void applyExpanded(HWND tree, const std::vector<std::vector<int>>& paths) {
    for (auto& p : paths) {
        HTREEITEM h = TreeView_GetRoot(tree);
        for (int idx : p) {
            HTREEITEM c = TreeView_GetChild(tree, h);
            for (int i = 0; c && i < idx; i++) c = TreeView_GetNextSibling(tree, c);
            if (!c) break;
            h = c;
        }
        if (h) TreeView_Expand(tree, h, TVE_EXPAND);
    }
}

void App::rebuildTree() {
    if (!hTree || !doc) return;
    std::vector<std::vector<int>> paths;
    {
        std::vector<int> cur;
        collectExpanded(hTree, TreeView_GetRoot(hTree), cur, paths);
    }
    updating = true;
    TreeView_DeleteAllItems(hTree);
    t2o.clear();
    s2t.clear();
    k2t.clear();
    keyOwner.clear();
    auto addItem = [&](const std::wstring& lbl, void* p, int kind, HTREEITEM parent, bool bold) -> HTREEITEM {
        TVINSERTSTRUCTW ins = {};
        ins.hParent = parent;
        ins.hInsertAfter = TVI_LAST;
        ins.item.mask = TVIF_TEXT | TVIF_PARAM | TVIF_STATE;
        ins.item.pszText = (LPWSTR)lbl.c_str();
        if (bold) { ins.item.state = TVIS_BOLD; ins.item.stateMask = TVIS_BOLD; }
        HTREEITEM h = TreeView_InsertItem(hTree, &ins);
        t2o[h] = {kind, p};
        ins.item.hItem = h;
        ins.item.lParam = (LPARAM)&t2o[h];
        TreeView_SetItem(hTree, &ins.item);
        return h;
    };
    static const wchar_t* groups[6] = {L"Suns", L"Planets & Moons", L"Jump Nodes", L"Asteroids & Wrecks", L"Ships", L"Environment"};
    LONG treeStyle = GetWindowLongPtrW(hTree, GWL_STYLE);
    if (sysOnlyView) {
        treeStyle &= ~(LONG)(TVS_HASBUTTONS | TVS_HASLINES | TVS_LINESATROOT);
        SetWindowLongPtrW(hTree, GWL_STYLE, treeStyle);
        if (!curSys && !systems().empty()) curSys = systems()[0];
        if (curSys) {
            HTREEITEM hi = addItem(u2w(curSys->name), curSys, 0, TVI_ROOT, true);
            s2t[curSys] = hi;
            for (int g = 0; g < 6; g++) {
                std::vector<Sec*> ents;
                for (Sec* e : entitiesOf(curSys))
                    if (entGroup(canonicalBase(e->val("Base"))) == g) ents.push_back(e);
                if (ents.empty()) continue;
                addItem(groups[g], curSys, 2, TVI_ROOT, true);
                for (Sec* e : ents) {
                    HTREEITEM ei = addItem(u2w("    " + entLabel(e)), e, 0, TVI_ROOT, false);
                    s2t[e] = ei;
                }
            }
        }
        if (sel && s2t.count(sel)) {
            TreeView_SelectItem(hTree, s2t[sel]);
            TreeView_EnsureVisible(hTree, s2t[sel]);
        }
        updating = false;
        return;
    }
    treeStyle |= (LONG)(TVS_HASBUTTONS | TVS_HASLINES | TVS_LINESATROOT);
    SetWindowLongPtrW(hTree, GWL_STYLE, treeStyle);
    HTREEITEM rootItem = addItem(u2w(labelText(doc->root)), doc->root, 0, TVI_ROOT, false);
    for (auto& k : doc->root->keys) {
        std::vector<std::string> vs;
        for (auto& v : k.vals) vs.push_back(v.s);
        HTREEITEM kh = addItem(u2w(k.name + "  =  " + joinComma(vs)), (void*)&k, 1, rootItem, false);
        k2t[&k] = kh;
        keyOwner[&k] = doc->root;
    }
    for (Sec* c : doc->root->secs) {
        if (c->name == "Solar systems") {
            for (Sec* sys : c->secs) {
                HTREEITEM si = addItem(u2w(sys->name), sys, 0, rootItem, true);
                s2t[sys] = si;
                if (sys->val("Base") == "SolarSystem") {
                    HTREEITEM gi[6] = {};
                    for (int g = 0; g < 6; g++) gi[g] = addItem(groups[g], sys, 2, si, false);
                    for (Sec* e : entitiesOf(sys)) {
                        int g = entGroup(canonicalBase(e->val("Base")));
                        HTREEITEM ei = addItem(u2w(entLabel(e)), e, 0, gi[g], false);
                        s2t[e] = ei;
                    }
                } else {
                    for (Sec* sub : sys->secs) {
                        HTREEITEM xi = addItem(u2w(sub->name), sub, 0, si, false);
                        s2t[sub] = xi;
                    }
                }
            }
        } else {
            HTREEITEM ci = addItem(u2w(c->name), c, 0, rootItem, false);
            s2t[c] = ci;
            for (Sec* sub : c->secs) {
                HTREEITEM xi = addItem(u2w(sub->name), sub, 0, ci, false);
                s2t[sub] = xi;
            }
        }
    }
    if (sel && s2t.count(sel)) {
        TreeView_SelectItem(hTree, s2t[sel]);
        TreeView_EnsureVisible(hTree, s2t[sel]);
    } else if (selKey && k2t.count(selKey)) {
        TreeView_SelectItem(hTree, k2t[selKey]);
        TreeView_EnsureVisible(hTree, k2t[selKey]);
    }
    applyExpanded(hTree, paths);
    updating = false;
}

void App::selectSec(Sec* s) {
    if (!updating) flushRows(true);
    sel = s;
    selKey = nullptr;
    Sec* prevSys = curSys;
    if (s) {
        if (s->val("Base") == "SolarSystem" && s->name != "HyperSpace") curSys = s;
        else {
            Sec* sy = sysOfEntity(s);
            if (sy) curSys = sy;
        }
    }
    if (curSys != prevSys) rebuildSysCombo();
    rebuildInspector();
    if (s2t.count(s)) {
        updating = true;
        TreeView_SelectItem(hTree, s2t[s]);
        TreeView_EnsureVisible(hTree, s2t[s]);
        updating = false;
    }
    refreshCanvas();
    updateStatus();
}

void App::selectKey(Key* k, Sec* owner) {
    if (!updating) flushRows(true);
    selKey = k;
    selKeyOwner = owner;
    sel = nullptr;
    rebuildInspector();
    if (k2t.count(k)) {
        updating = true;
        TreeView_SelectItem(hTree, k2t[k]);
        TreeView_EnsureVisible(hTree, k2t[k]);
        updating = false;
    }
    refreshCanvas();
    updateStatus();
}

void App::refreshCanvas() {
    if (hCanvas) InvalidateRect(hCanvas, nullptr, FALSE);
}

static std::string basePrefix(const std::string& base) {
    if (base == "Planet") return "planet";
    if (base == "PlanetMoon") return "moon";
    if (base.find("Sun") != std::string::npos) return "sun";
    if (base == "JumpNode") return "jump";
    if (base.rfind("MineableAsteroid", 0) == 0) return "mine";
    if (base.rfind("Asteroida", 0) == 0) return "ast";
    if (base.rfind("MicroAsteroids", 0) == 0) return "micro";
    if (base.rfind("Wreck", 0) == 0) return "wreck";
    if (base.rfind("Background", 0) == 0 || base == "HyperSpaceBack") return "bg";
    return "ent";
}

#include "names.inc"

void App::addEntity(const std::string& base) {
    if (!doc) {
        MessageBoxW(hMain, L"No map loaded.", L"Add entity", MB_ICONWARNING);
        return;
    }
    addEntityAt(base, panX + (double)(rand() % 4000 - 2000), panY + (double)(rand() % 4000 - 2000));
}

void App::addEntityAt(const std::string& requested, double wx, double wy) {
    if (!doc || !curSys) return;
    auto base=canonicalBase(requested);
    flushRows(true);
    pushUndo();
    Sec* ents = curSys->sub("Entities");
    if (!ents) ents = curSys->addSub("Entities");
    std::string pref = basePrefix(base);
    int n = 1;
    std::string id;
    do { id = pref + "_" + std::to_string(n++); } while (findByName(doc->root, id));
    Sec* e = ents->addSub(id);
    e->setVal("Base", base);
    e->setVal("Owner", "NONE");
    std::string px = fmtN(wx);
    std::string py = fmtN(wy);
    e->setVals("Pos", {px, py, "0"});
    e->setVals("Rot", {"0", "0", "0", "0"});
    if (base == "Planet" || base == "PlanetMoon") {
        Sec* pt = doc->root->sub("Planet types");
        std::string type = "LIFELESS";
        if (pt && !pt->secs.empty()) type = pt->secs[0]->name;
        e->setVal("Type", type);
        auto models=optionsFor(this,"PlanetModelInfoName",e);
        e->setVal("PlanetModelInfoName", models.empty()?"0":models.front());
        e->setVal("Diameter", base == "Planet" ? "2000" : "1000");
        sizeWorld(e);
        e->setVal("Population", "0");
        auto parent=localOrbit(ents,base,wx,wy,e);
        if (!parent.empty()) e->setVal("OrbitsAround",parent);
        e->setVal("Race", "NONE");
        Sec* ar = e->addSub("AutoRotation");
        ar->setVal("RotateSpeed", "1");
        ar->setVals("RotateAxis", {"0", "0", "1"});
    } else {
        setScale(e,defaultScale(base));
        if (catOf(base)=="background") e->setVal("Race","NONE");
    }
    if (base == "JumpNode") {
        e->setVal("OtherNode", "0");
        e->setVal("TravelTime", "2");
        e->setVal("Alreadyused", "1");
    }
    if (base.rfind("MineableAsteroid", 0) == 0) e->setVal("Capacity", "10000");
    if (base.rfind("Wreck", 0) == 0) e->setVal("Money", "1000");
    Sec* nm = e->addSub("Name");
    const char* langs[] = {"english", "german", "dutch", "french", "italian", "spanish"};
    std::string label=id;
    if (base=="Planet" || base=="PlanetMoon")
        label=WorldNames(doc->root,shortSys(curSys->name),freshSeed(),WorldNames::Named).individual();
    for (const char* l : langs) nm->setVal(l,label);
    sel = e;
    selKey = nullptr;
    rebuildTree();
    rebuildInspector();
    refreshCanvas();
    updateStatus();
}

static bool removeSystem(App*, Sec*, HWND);

void App::deleteNode(Sec* e) {
    if (!doc || !e || !e->parent || isProtected(e)) return;
    if (e->parent == doc->root->sub("Solar systems")) {
        removeSystem(this,e,hMain);
        return;
    }
    if (!testMode() && hMain && !e->secs.empty() &&
        MessageBoxW(hMain, L"Delete this node and all its children?", L"Delete", MB_YESNO | MB_ICONQUESTION) != IDYES)
        return;
    pushUndo();
    Sec* par = e->parent;
    bool curDeleted = (curSys == e);
    for (size_t i = 0; i < par->secs.size(); i++)
        if (par->secs[i] == e) { par->secs.erase(par->secs.begin() + i); break; }
    delete e;
    markDirty(par);
    sel = par;
    if (curDeleted) {
        std::vector<Sec*> sys = systems();
        curSys = sys.empty() ? nullptr : sys[0];
    }
    rebuildTree();
    rebuildSysCombo();
    rebuildInspector();
    refreshCanvas();
    updateStatus();
}

void App::copySel() {
    if (!sel || !sel->hasKey("Base") || !sel->parent || sel->parent->name != "Entities") return;
    flushRows(true);
    if (clipboard) delete clipboard;
    clipboard = sel->clone();
    clipboard->parent = nullptr;
    updateStatus();
}

void App::pasteSel() {
    if (!clipboard || !doc || !curSys) return;
    flushRows(true);
    pushUndo();
    Sec* ents = curSys->sub("Entities");
    if (!ents) ents = curSys->addSub("Entities");
    Sec* n = clipboard->clone();
    auto kind=canonicalBase(n->val("Base"));
    if (worldBase(kind) && !validScale(n)) sizeWorld(n);
    if (kind=="JumpNode") n->setVal("OtherNode","0");
    n->order = 0;
    std::string base = n->name;
    std::string id = base + "_copy";
    int i = 1;
    while (findByName(doc->root, id)) id = base + "_copy" + std::to_string(++i);
    n->name = id;
    std::vector<std::string> p = n->vals("Pos");
    if (p.size() >= 3) {
        n->setVals("Pos", {fmtN(atof(p[0].c_str()) + 2000), fmtN(atof(p[1].c_str()) + 2000), p[2]});
    }
    if (worldBase(kind) && !ents->sub(n->val("OrbitsAround"))) {
        n->setVal("OrbitsAround",localOrbit(ents,kind,atof(n->val("Pos",0).c_str()),atof(n->val("Pos",1).c_str())));
    }
    n->parent = ents;
    ents->secs.push_back(n);
    markDirty(ents);
    sel = n;
    selKey = nullptr;
    rebuildTree();
    rebuildInspector();
    refreshCanvas();
    updateStatus();
}

static int g_dlgResult = 0;

static LRESULT CALLBACK modalProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_COMMAND) {
        int id = LOWORD(w);
        if (id == 3010 || id == 3011 || id == IDCANCEL) {
            g_dlgResult = id;
            return 0;
        }
    }
    if (m == WM_CLOSE) {
        g_dlgResult = 3011;
        return 0;
    }
    return DefDlgProcW(h, m, w, l);
}

static void centerDlg(HWND dlg, HWND owner) {
    RECT dr, orc;
    GetWindowRect(dlg, &dr);
    int w = dr.right - dr.left, ht = dr.bottom - dr.top;
    if (owner && GetWindowRect(owner, &orc)) {
        int x = orc.left + (orc.right - orc.left - w) / 2;
        int y = orc.top + (orc.bottom - orc.top - ht) / 2;
        SetWindowPos(dlg, HWND_TOP, x, y, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
    }
}

static bool routeDlg(HWND h, App* a, int& from, int& to) {
    HWND dlg = CreateWindowExW(0, L"#32770", L"Add jump route", WS_CAPTION | WS_SYSMENU | WS_POPUP | DS_CENTER,
        0, 0, 320, 230, h, nullptr, a->inst, nullptr);
    HWND l1 = CreateWindowExW(0, L"STATIC", L"From system", WS_CHILD | WS_VISIBLE, 12, 12, 120, 20, dlg, nullptr, a->inst, nullptr);
    HWND l2 = CreateWindowExW(0, L"STATIC", L"To system", WS_CHILD | WS_VISIBLE, 12, 74, 120, 20, dlg, nullptr, a->inst, nullptr);
    HWND cb1 = CreateWindowExW(0, WC_COMBOBOXW, L"", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL,
        12, 32, 280, 200, dlg, (HMENU)4001, a->inst, nullptr);
    HWND cb2 = CreateWindowExW(0, WC_COMBOBOXW, L"", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL,
        12, 94, 280, 200, dlg, (HMENU)4002, a->inst, nullptr);
    for (Sec* s : a->systems()) {
        std::wstring w = App::u2w(shortSys(s->name));
        SendMessageW(cb1, CB_ADDSTRING, 0, (LPARAM)w.c_str());
        SendMessageW(cb2, CB_ADDSTRING, 0, (LPARAM)w.c_str());
    }
    SendMessageW(cb1, CB_SETCURSEL, from, 0);
    SendMessageW(cb2, CB_SETCURSEL, to, 0);
    HWND ok = CreateWindowExW(0, L"BUTTON", L"OK", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON, 110, 136, 80, 28, dlg, (HMENU)3010, a->inst, nullptr);
    HWND cancel = CreateWindowExW(0, L"BUTTON", L"Cancel", WS_CHILD | WS_VISIBLE, 200, 136, 80, 28, dlg, (HMENU)3011, a->inst, nullptr);
    for (HWND c : {l1, l2, cb1, cb2, ok, cancel}) SendMessageW(c, WM_SETFONT, (WPARAM)a->hFont, TRUE);
    SendMessageW(dlg, DM_SETDEFID, 3010, 0);
    SetWindowLongPtrW(dlg, GWLP_WNDPROC, (LONG_PTR)modalProc);
    centerDlg(dlg, h);
    ShowWindow(dlg, SW_SHOW);
    EnableWindow(h, FALSE);
    g_dlgResult = 0;
    MSG msg;
    while (g_dlgResult == 0 && GetMessageW(&msg, nullptr, 0, 0)) {
        if (!IsDialogMessageW(dlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    bool done = false;
    if (g_dlgResult == 3010) {
        from = (int)SendMessageW(cb1, CB_GETCURSEL, 0, 0);
        to = (int)SendMessageW(cb2, CB_GETCURSEL, 0, 0);
        done = true;
    }
    if (IsWindow(dlg)) DestroyWindow(dlg);
    EnableWindow(h, TRUE);
    SetFocus(a->hCanvas);
    return done;
}

enum SpotKind { SPOT_PAIR, SPOT_BROKEN };

struct JumpSpot {
    SpotKind kind;
    Sec* a;              // this node
    Sec* b;              // partner node (null for broken spots)
    std::string other;   // raw OtherNode value (for broken spots)
};

static std::string idPart(std::string s);
static std::pair<std::string,std::string> routeIds(App* app, Sec* a, Sec* b) {
    std::string x=idPart(shortSys(a->name)), y=idPart(shortSys(b->name));
    std::string ab=x+"_to_"+y, ba=y+"_to_"+x;
    if (lower(ab)==lower(ba)) { ab+="_A"; ba+="_B"; }
    for (int i=1;;i++) {
        std::string suffix=i==1?"":"_"+std::to_string(i);
        if (!findByName(app->doc->root,ab+suffix) && !findByName(app->doc->root,ba+suffix))
            return {ab+suffix,ba+suffix};
    }
}

// Spread new endpoints around the local sun, including repeated links to the same system.
static std::vector<std::string> routePosition(App* app, Sec* sys) {
    std::vector<Ent> ents;
    app->collectEnts(sys,ents);
    double x=0,y=0; int count=0;
    for (auto& e:ents) {
        if (e.base=="JumpNode") ++count;
        if (e.base.find("Sun")!=std::string::npos && lower(e.id)==lower(sys->val("Sun"))) {x=e.x; y=e.y;}
    }
    double bx=x,by=y,best=-1;
    for (int i=0;i<96;i++) {
        double angle=2.3999632297*(count+i), dist=25000+5000*(i%5);
        double tx=x+cos(angle)*dist,ty=y+sin(angle)*dist;
        double score=5000;
        for (auto& e:ents) if (glyphR(e.base)) score=std::min(score,hypot(tx-e.x,ty-e.y));
        if (fabs(tx)>95000 || fabs(ty)>96000) score*=0.5;
        if (score>best) {best=score; bx=tx; by=ty;}
        if (score>=5000) break;
    }
    return {fmtN(bx),fmtN(by),"2000"};
}

static std::vector<JumpSpot> collectJumpSpots(App* a) {
    std::vector<JumpSpot> out;
    if (!a->doc) return out;
    std::set<Sec*> seen;
    std::map<std::string,Sec*> nodes;
    for (auto* s:a->systems()) for (auto* e:a->entitiesOf(s)) if (canonicalBase(e->val("Base"))=="JumpNode") {
        auto [it,ok]=nodes.emplace(lower(e->name),e);
        if (!ok) it->second=nullptr;
    }
    for (Sec* s : a->systems()) {
        for (Sec* e : a->entitiesOf(s)) {
            if (canonicalBase(e->val("Base")) != "JumpNode" || seen.count(e)) continue;
            std::string other = e->val("OtherNode");
            bool unspecified = other.empty() || other == "0";
            Sec* o = unspecified ? nullptr : nodes[lower(other)];
            if (!o || o == e || canonicalBase(o->val("Base")) != "JumpNode") {
                out.push_back({SPOT_BROKEN, e, nullptr, other});
                seen.insert(e);
                continue;
            }
            if (lower(o->val("OtherNode")) == lower(e->name) && !seen.count(o)) {
                out.push_back({SPOT_PAIR, e, o, ""});
                seen.insert(e);
                seen.insert(o);
            } else {
                out.push_back({SPOT_BROKEN, e, nullptr, other});
                seen.insert(e);
            }
        }
    }
    return out;
}

static bool validIdChars(const std::string& s) {
    if (s.empty()) return false;
    for (char c : s)
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-'))
            return false;
    return true;
}

static void setLabel(Sec* sec, const std::string& name);
static void remapJump(App* a, JumpSpot sp, Sec* dstSys) {
    Sec* fromSys = a->sysOfEntity(sp.a);
    std::string na = shortSys(fromSys->name);
    std::string nb = shortSys(dstSys->name);
    auto [idAB,idBA]=routeIds(a,fromSys,dstSys);
    a->pushUndo();
    if (sp.kind == SPOT_PAIR) {
        Sec* srcEnts = sp.b->parent;
        for (size_t k = 0; k < srcEnts->secs.size(); k++)
            if (srcEnts->secs[k] == sp.b) { srcEnts->secs.erase(srcEnts->secs.begin() + k); break; }
        Sec* dstEnts = dstSys->sub("Entities");
        if (!dstEnts) dstEnts = dstSys->addSub("Entities");
        sp.b->parent = dstEnts;
        sp.b->setVals("Pos",routePosition(a,dstSys));
        if (a->sel==sp.b) a->curSys=dstSys;
        sp.b->order = 0;
        markDirty(srcEnts);
        dstEnts->secs.push_back(sp.b);
    } else {
        Sec* dstEnts = dstSys->sub("Entities");
        if (!dstEnts) dstEnts = dstSys->addSub("Entities");
        Sec* e = dstEnts->addSub(idBA);
        e->setVal("Base", "JumpNode");
        e->setVal("Owner", "NONE");
        e->setVal("OtherNode", idAB);
        e->setVal("TravelTime", "2");
        e->setVal("Alreadyused", "1");
        e->setVals("Pos",routePosition(a,dstSys));
        e->setVals("Rot", {"0", "0", "0", "0"});
        e->setVals("Scale", {"1", "1", "1"});
        sp.b=e;
    }
    sp.a->name=idAB;
    sp.b->name=idBA;
    sp.a->setVal("OtherNode",idBA);
    sp.b->setVal("OtherNode",idAB);
    setLabel(sp.a,na+" >> "+nb);
    setLabel(sp.b,nb+" >> "+na);
}

static void addNeutralRelation(Sec* em,const std::string& id) {
    auto* ind=em->sub("INDEPENDENT");
    if (!ind) return;
    auto v=ind->vals("Neutral");
    for (auto& other:v) if (lower(other)==lower(id)) return;
    v.push_back(id);
    ind->setVals("Neutral",v);
}

void App::addEmpire() {
    if (!doc) return;
    flushRows(true);
    Sec* em = doc->root->sub("Empires");
    auto pn=doc->root->vals("PlayerEmpireName");
    int n=1;
    while (em && n<=8 && em->sub("Empire"+std::to_string(n))) ++n;
    std::string id="Empire"+std::to_string(n);
    auto listed=std::find_if(pn.begin(),pn.end(),[&](auto& s){return lower(s)==lower(id);});
    if (n>8 || (listed==pn.end() && pn.size()>=8)) {
        MessageBoxW(hMain,L"All eight slots are in use. Review players in General settings.",L"Add empire",MB_ICONINFORMATION);
        return;
    }
    pushUndo();
    if (!em) em=doc->root->addSub("Empires");
    Sec* e = makeEmpire(id, n - 1);
    e->parent = em;
    em->secs.push_back(e);
    markDirty(em);
    addNeutralRelation(em,id);
    if (listed==pn.end()) {
        pn.push_back(id);
        doc->root->setVals("PlayerEmpireName", pn);
    }
    sel = e;
    selKey = nullptr;
    rebuildTree();
    rebuildInspector();
    refreshCanvas();
    updateStatus();
}

void App::addJumpRoute() {
    if (!doc) return;
    std::vector<Sec*> sys = systems();
    if (sys.empty()) return;
    int from=0;
    for (size_t i=0;i<sys.size();i++) if (sys[i]==curSys) from=(int)i;
    int to=(from+1)%(int)sys.size();
    if (!routeDlg(hMain, this, from, to)) return;
    if (from < 0 || to < 0 || from >= (int)sys.size() || to >= (int)sys.size()) return;
    connectSystems(sys[from],sys[to]);
}

void App::connectSystems(Sec* a, Sec* b) {
    flushRows(true);
    std::string na = shortSys(a->name), nb = shortSys(b->name);
    auto [idAB,idBA]=routeIds(this,a,b);
    pushUndo();
    auto make = [&](Sec* sys, const std::string& id, const std::string& other, const std::string& label) {
        auto position=routePosition(this,sys);
        Sec* ents = sys->sub("Entities");
        if (!ents) ents = sys->addSub("Entities");
        Sec* e = ents->addSub(id);
        e->setVal("Base", "JumpNode");
        e->setVal("Owner", "NONE");
        e->setVal("OtherNode", other);
        e->setVal("TravelTime", "2");
        e->setVals("Pos",position);
        e->setVals("Rot", {"0", "0", "0", "0"});
        e->setVals("Scale", {"1", "1", "1"});
        e->setVal("Alreadyused", "1");
        Sec* nm = e->addSub("Name");
        const char* langs[] = {"english", "german", "dutch", "french", "italian", "spanish"};
        for (const char* l : langs) nm->setVal(l, label);
        return e;
    };
    sel=make(a,idAB,idBA,na+" >> "+nb);
    make(b,idBA,idAB,nb+" >> "+na);
    curSys=a; selKey=nullptr;
    rebuildSysCombo();
    rebuildTree();
    rebuildInspector();
    refreshCanvas();
    updateStatus();
}

static bool isBinaryInf(const std::string& text) {
    if (text.size() < 4) return false;
    unsigned char b0 = (unsigned char)text[0], b1 = (unsigned char)text[1], b2 = (unsigned char)text[2], b3 = (unsigned char)text[3];
    return b0 == 0xAD && b1 == 0xA5 && b2 == 0xFF && b3 == 0xFF;
}

static std::string exeDir() {
    wchar_t buf[MAX_PATH] = L"";
    GetModuleFileNameW(nullptr, buf, MAX_PATH);
    std::wstring dir(buf);
    size_t sl = dir.find_last_of(L"\\/");
    if (sl == std::wstring::npos) return "";
    return App::w2u(dir.substr(0, sl));
}

static std::string findInftool() {
    std::string c1 = exeDir() + "\\inftool.exe";
    if (fileExists(c1)) return c1;
    std::string c2 = App::w2u(kGameDir) + "\\inftool.exe";
    if (fileExists(c2)) return c2;
    return "";
}

static bool runInftool(const std::string& tool, const std::string& path, const std::string& output) {
    std::wstring cmdline = L"\"" + App::u2w(tool) + L"\" decode \"" + App::u2w(path) + L"\" \"" + App::u2w(output) + L"\"";
    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi = {};
    if (!CreateProcessW(nullptr, cmdline.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) return false;
    DWORD code = 0;
    bool ok = WaitForSingleObject(pi.hProcess, 30000) == WAIT_OBJECT_0 && GetExitCodeProcess(pi.hProcess, &code) && code == 0;
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return ok;
}

static std::string decodeCopy(const std::string& tool, const std::string& path) {
    wchar_t dir[MAX_PATH], temp[MAX_PATH];
    DWORD n = GetTempPathW(MAX_PATH, dir);
    if (!n || n >= MAX_PATH || !GetTempFileNameW(dir, L"hmi", 0, temp)) return "";
    std::string dst = App::w2u(temp);
    std::string result = runInftool(tool, path, dst) ? readFile(dst) : "";
    DeleteFileW(temp);
    return result;
}

struct Cat {
    std::vector<std::string> bases, formations, owners;
};
static Cat g_cat;
static bool g_scanned = false;

static void addUnique(std::vector<std::string>& v, const std::string& s) {
    for (auto& x : v) if (x == s) return;
    v.push_back(s);
}

static void walkLevels(const std::wstring& root, const std::function<void(const std::string&)>& fn) {
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((root + L"\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        std::wstring nm = fd.cFileName;
        if (nm == L"." || nm == L"..") continue;
        std::wstring p = root + L"\\" + nm;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) walkLevels(p, fn);
        else if (nm == L"level.inf") fn(App::w2u(p));
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

static void mkdirs(const std::wstring& dir) {
    std::wstring cur;
    for (size_t i = 0; i < dir.size(); i++) {
        if (dir[i] == L'\\' && !cur.empty()) CreateDirectoryW(cur.c_str(), nullptr);
        cur += dir[i];
    }
    if (!cur.empty()) CreateDirectoryW(cur.c_str(), nullptr);
}

static std::string cacheDir() {
    wchar_t tmp[MAX_PATH] = L"";
    GetTempPathW(MAX_PATH, tmp);
    return App::w2u(std::wstring(tmp) + L"mapeditor_cache");
}

static std::string gameLevelsDir() {
    return App::w2u(kGameDir) + "\\Game_Inf\\Levels";
}

static void ensureCache() {
    std::string game = gameLevelsDir();
    std::string cache = cacheDir();
    std::string tool = findInftool();
    if (tool.empty()) return;
    walkLevels(App::u2w(game), [&](const std::string& p) {
        std::string text = readFile(p);
        if (!isBinaryInf(text)) return;
        std::string rel = p.substr(game.size() + 1);
        std::string dst = cache + "\\" + rel;
        if (fileExists(dst)) {
            std::string ct = readFile(dst);
            if (!isBinaryInf(ct)) return;
        }
        std::string dir = dst.substr(0, dst.find_last_of('\\'));
        mkdirs(App::u2w(dir));
        std::string decoded = decodeCopy(tool, p);
        if (!decoded.empty()) writeFile(dst, decoded);
    });
}

static void scanGameData() {
    if (g_scanned) return;
    g_scanned = true;
    ensureCache();
    std::string game = gameLevelsDir();
    auto scanDir = [&](const std::string& root) {
        walkLevels(App::u2w(root), [&](const std::string& p) {
            std::string text = readFile(p);
            if (text.empty() || isBinaryInf(text)) return;
            Doc* d = nullptr;
            try {
                d = parse(text);
            } catch (std::exception&) {
                return;
            }
            Sec* ss = d->root->sub("Solar systems");
            if (ss) {
                for (Sec* sys : ss->secs) {
                    Sec* ents = sys->sub("Entities");
                    if (!ents) continue;
                    for (Sec* e : ents->secs) {
                        std::string b = canonicalBase(e->val("Base"));
                        if (!b.empty()) addUnique(g_cat.bases, b);
                        std::string f = e->val("Formation");
                        if (!f.empty()) addUnique(g_cat.formations, f);
                        std::string o = e->val("Owner");
                        if (!o.empty()) addUnique(g_cat.owners, o);
                    }
                }
            }
            delete d;
        });
    };
    scanDir(game);
    scanDir(cacheDir());
    for (auto& b : knownBases()) addUnique(g_cat.bases, b);
    addUnique(g_cat.formations, "WEDGE3D");
    addUnique(g_cat.owners, "NONE");
}

static std::string catOf(const std::string& b) {
    if (b.find("Sun") != std::string::npos) return "sun";
    if (b == "Planet" || b == "PlanetMoon") return "planet";
    if (b == "JumpNode") return "jump";
    if (b.rfind("Wreck", 0) == 0) return "wreck";
    if (asteroidBase(b)) return "asteroid";
    if (isShipBase(b)) return "ship";
    if (b.rfind("Background", 0) == 0 || b == "HyperSpaceBack") return "background";
    if (b == "MicroAsteroids" || b.rfind("MicroAsteroids", 0) == 0 || b == "Nebulae" || b == "Cloud1") return "cloud";
    if (b.rfind("Ring_", 0) == 0 || b == "SaturnRing") return "ring";
    return "env";
}

static std::vector<std::string> optionsFor(App* a, const std::string& fname, Sec* owner) {
    std::vector<std::string> out;
    if (fname == "Base") {
        bool isEnt = owner && owner->parent && owner->parent->name == "Entities";
        if (!isEnt) return out;
        std::string cur = owner ? canonicalBase(owner->val("Base")) : "";
        std::string cat = catOf(cur);
        for (auto& b : g_cat.bases) {
            if (cat.empty() || cat == "env" || catOf(b) == cat) out.push_back(b);
        }
    } else if (fname == "Formation") {
        out = g_cat.formations;
    } else if (fname == "Type") {
        if (a->doc) {
            Sec* pt = a->doc->root->sub("Planet types");
            if (pt) for (Sec* s : pt->secs) out.push_back(s->name);
        }
    } else if (fname == "PlanetModelInfoName") {
        if (a->doc) {
            Sec* pt = a->doc->root->sub("Planet types");
            if (pt) {
                Sec* t = owner ? pt->sub(owner->val("Type")) : nullptr;
                if (t) {
                    Sec* mi = t->sub("PlanetModelInfo");
                    if (mi) for (Sec* s : mi->secs) out.push_back(s->name);
                }
                if (out.empty())
                    for (Sec* s : pt->secs) {
                        Sec* mi = s->sub("PlanetModelInfo");
                        if (mi) for (Sec* m : mi->secs) addUnique(out, m->name);
                    }
            }
        }
    } else if (fname == "Race") {
        if (a->doc) {
            Sec* rc = a->doc->root->sub("Races");
            if (rc) for (Sec* s : rc->secs) out.push_back(s->name);
            if (owner && owner->parent && owner->parent->name=="Empires" && !specialEmpire(owner->name)) addUnique(out,"SELECTABLE");
        }
    } else if (fname == "Owner") {
        if (a->doc) {
            Sec* em = a->doc->root->sub("Empires");
            if (em) for (Sec* s : em->secs) out.push_back(s->name);
        }
        if (std::none_of(out.begin(),out.end(),[](auto& s){return lower(s)=="none";})) out.push_back("NONE");
    } else if (fname == "OrbitsAround" || fname == "Sun") {
        Sec* sys = owner;
        while (sys && sys->val("Base") != "SolarSystem") sys = sys->parent;
        if (sys) {
            for (Sec* e : a->entitiesOf(sys)) {
                std::string b = canonicalBase(e->val("Base"));
                if (fname == "OrbitsAround" &&
                    b.find("Sun") == std::string::npos && b != "Planet" && b != "PlanetMoon")
                    continue;
                if (fname == "Sun") {
                    if (b.find("Sun") != std::string::npos) addUnique(out, e->name);
                    continue;
                }
                if (e!=owner) addUnique(out,e->name);
            }
        }
    } else if (fname == "OtherNode") {
        if (a->doc) {
            Sec* ss = a->doc->root->sub("Solar systems");
            if (ss)
                for (Sec* sys : ss->secs)
                    for (Sec* e : a->entitiesOf(sys))
                        if (e != owner && canonicalBase(e->val("Base")) == "JumpNode") out.push_back(e->name);
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}

static void refreshModels(App* a, Sec* planet) {
    auto* pt=a->doc->root->sub("Planet types");
    auto* type=pt?pt->sub(planet->val("Type")):nullptr;
    if (!type || !type->sub("PlanetModelInfo")) return;
    auto models=optionsFor(a,"PlanetModelInfoName",planet);
    if (models.empty()) return;
    for (auto& r:a->rows) if (r.owner==planet && r.fname=="PlanetModelInfoName") {
        std::string model=planet->val(r.fname);
        if (std::none_of(models.begin(),models.end(),[&](auto& id){return lower(id)==lower(model);})) {
            model=models.front(); planet->setVal(r.fname,model);
        }
        a->updating=true;
        SendMessageW(r.ed,CB_RESETCONTENT,0,0);
        for (const auto& id:models) SendMessageW(r.ed,CB_ADDSTRING,0,(LPARAM)App::u2w(id).c_str());
        App::setW(r.ed,model); r.displayed=trim(App::getW(r.ed));
        a->updating=false;
    }
}

static std::unique_ptr<Doc> stockFriends() {
    std::string p = gameLevelsDir() + "\\Level Multiplayer Friends\\level.inf";
    if (!fileExists(p)) return nullptr;
    std::string text = readFile(p);
    if (isBinaryInf(text)) {
        std::string tool = findInftool();
        if (tool.empty()) return nullptr;
        text = decodeCopy(tool, p);
    }
    if (isBinaryInf(text) || text.empty()) return nullptr;
    std::unique_ptr<Doc> d;
    try { d.reset(parse(text)); } catch (const std::exception&) { return nullptr; }
    for (auto& issue:validate(d.get())) if (issue.error) return nullptr;
    auto* em=d->root->sub("Empires");
    for (auto id:{"NONE","Alien","rndattackers","INDEPENDENT"}) if (!em->sub(id)) return nullptr;
    return d;
}

static Sec* appendClone(Sec* parent,Sec* source) {
    auto* copy=source->clone();
    copy->order=0;
    copy->parent=parent;
    parent->secs.push_back(copy);
    markDirty(parent);
    return copy;
}

static Sec* makeEmpire(const std::string& id, int idx) {
    Sec* e = new Sec(id);
    e->setVal("Base", "Empire");
    // General settings puts active players first. The ID, not the row, owns the slot.
    if (empireSlot(id)>=0) idx=empireSlot(id);
    int n = idx + 1;
    e->setVal("Logo", "gfx\\\\interface\\\\Ikonok\\\\Multiplayer" + std::to_string(n) + "\\\\multiplayer_ikon.tga");
    e->setVal("LogoMdl", "gfx/interface/Ikonok/Multiplayer" + std::to_string(n) + "/Multiplayer.bmod");
    e->setVal("MaxFuel", "2");
    static const char* colors[] = {"246,0,0", "64,211,64", "74,74,255", "255,210,0", "255,128,0", "200,0,255", "158,29,120", "64,196,220"};
    e->setVals("Color", splitComma(colors[idx % 8]));
    e->setVal("Flare", "");
    e->setVal("IsRealEmpire", "1");
    e->setVal("IsRealEmpireOrIndependent", "1");
    e->setVal("Team", "Team" + std::to_string(n));
    e->setVal("Money", "500");
    e->setVal("Race", "SELECTABLE");
    e->setVal("MaxShipGroupNr", "8");
    e->setVal("MaxSpyGroupNr", "3");
    e->setVal("MaxSpecialGroupNr", "4");
    e->setVal("CompletedResearchPoints", "0");
    static const char* rl[] = {"Game_inf/ResearchLists/HumanStandard.inf", "Game_inf/ResearchLists/DarzokStandard.inf", "Game_inf/ResearchLists/KariakStandard.inf"};
    e->setVal("ResearchList", rl[idx % 3]);
    e->setVal("AIMode", "Occupancy");
    char key[24];
    snprintf(key,sizeof(key),"#iNEW_EMPIRE%02d#",8+idx);
    setLabel(e,key);
    e->addSub("Invention states");
    return e;
}

static std::unique_ptr<Doc> makeNewMap(HWND parent, const std::string& name, const std::string& sysName,
                                       const std::vector<std::string>& emps) {
    int players=(int)emps.size();
    auto stock=stockFriends();
    if (!stock) {
        MessageBoxW(parent,L"Cannot load the stock Friends template. Check level.inf and inftool.exe.",L"New map",MB_ICONERROR);
        return nullptr;
    }
    auto* templateEmpires=stock->root->sub("Empires");
    auto d = std::make_unique<Doc>();
    Sec* root = d->root;
    root->setVal("MultiPlayerName", name);
    root->setVal("MultiPlayerDesc",name);
    root->key("MultiPlayerDesc")->vals.front().q=true;
    root->setVals("PlayerEmpireName", emps);
    root->setVal("Skirmish", "1");
    root->setVal("Script", name + ".scp");
    root->setVal("NextLevelName", "");
    root->setVal("WinAutomaticly", "1");
    root->setVal("LevelNr", "100");
    root->setVal("TransferNeededToSave", "0");
    root->setVal("TransferNeededToSelect", "0");
    root->setVal("TransferSquadsNr", "0");
    root->setVal("TransferHeroesNr", "0");
    root->setVal("PlayerSolarSystem", "");
    root->setVals("PlayerStartPos", {"0", "0", "0"});
    appendClone(root,stock->root->sub("Planet types"));
    appendClone(root,stock->root->sub("Races"));
    root->addSub("Inventions");
    Sec* ss = root->addSub("Solar systems");
    ss->setVal("Version", "2");
    Sec* sys = ss->addSub(sysName + " system");
    sys->setVal("Base", "SolarSystem");
    sys->setVals("Ambient", {"100", "90", "75"});
    sys->setVal("Sun", sysName);
    Sec* nm = sys->addSub("Name");
    const char* langs[] = {"english", "german", "dutch", "french", "italian", "spanish"};
    for (const char* l : langs) nm->setVal(l, sysName);
    Sec* pl = sys->addSub("PointLight");
    pl->setVals("Diffuse", {"255", "230", "210"});
    pl->setVals("Specular", {"240", "200", "245"});
    pl->setVals("Position", {"0", "0", "10000"});
    Sec* ents = sys->addSub("Entities");
    std::mt19937 starter(freshSeed());
    Sec* bg = ents->addSub("background");
    bg->setVal("Base", "Background"+std::to_string(1+starter()%13));
    bg->setVal("Owner", "NONE");
    bg->setVal("Race", "NONE");
    bg->setVals("Pos", {"0", "0", "0"});
    bg->setVals("Rot", {"0", "0", "0", "0"});
    setScale(bg,defaultScale(bg->val("Base")));
    Sec* sun = ents->addSub(sysName);
    sun->setVal("Base", "Sun");
    sun->setVal("Owner", "NONE");
    setScale(sun,defaultScale("Sun"));
    sun->setVals("Pos", {"0", "0", "0"});
    sun->setVals("Rot", {"0", "0", "0", "0"});
    Sec* snm = sun->addSub("Name");
    for (const char* l : langs) snm->setVal(l, sysName);
    Sec* sar = sun->addSub("AutoRotation");
    sar->setVal("RotateSpeed", "0");
    sar->setVals("RotateAxis", {"0", "0", "0"});
    WorldNames names(root,sysName,freshSeed(),WorldNames::Automatic);
    double phase=(starter()%360)*3.14159265358979/180.;
    int radius=35000+starter()%15001;
    for (int i = 0; i < players; i++) {
        double ang = phase+2 * 3.14159265358979 * i / players;
        std::string id="home" + std::to_string(i + 1);
        if (ents->sub(id)) id+="_planet";
        Sec* hp = ents->addSub(id);
        hp->setVal("Base", "Planet");
        hp->setVal("Type", "Plains");
        hp->setVal("PlanetModelInfoName", "T1");
        hp->setVal("Owner", emps[i]);
        hp->setVal("Race", "Human");
        hp->setVals("Pos", {fmtN(cos(ang) * radius), fmtN(sin(ang) * radius), "0"});
        hp->setVal("Diameter", "2000");
        sizeWorld(hp);
        hp->setVal("Population", "3000");
        hp->setVal("OrbitsAround", sysName);
        hp->setVals("Rot", {"0", "0", "0", "0"});
        setLabel(hp,names.planet(i));
        Sec* har = hp->addSub("AutoRotation");
        har->setVal("RotateSpeed", "1.5");
        har->setVals("RotateAxis", {"0", "0", "1"});
    }
    appendClone(ss,stock->root->sub("Solar systems")->sub("HyperSpace"));
    Sec* em = root->addSub("Empires");
    appendClone(em,templateEmpires->sub("NONE"));
    for (int i = 0; i < players; i++) {
        Sec* emp = makeEmpire(emps[i],i);
        emp->parent = em;
        em->secs.push_back(emp);
    }
    // Only NONE has both ownership flags clear. Copy the actual special factions,
    // including the nested difficulty settings, not four variants of NONE.
    appendClone(em,templateEmpires->sub("Alien"));
    appendClone(em,templateEmpires->sub("rndattackers"));
    Sec* ind=appendClone(em,templateEmpires->sub("INDEPENDENT"));
    auto neut=emps;
    neut.push_back("RndAttackers");
    ind->setVals("Neutral", neut);
    ind->addSub("Invention states");
    root->addSub("Heroes");
    root->dirty = true;
    return d;
}

static std::unique_ptr<Doc> newMapSettings(App* app);

void App::newDoc() {
    if (dirty && !testMode() && MessageBoxW(hMain,L"Discard unsaved changes?",L"New",MB_YESNO|MB_ICONQUESTION)!=IDYES) return;
    auto d = testMode() ? makeNewMap(hMain,"TestMap","Tessera",{"Empire1","Empire2","Empire3"}) : newMapSettings(this);
    if (!d) return;
    if (doc) delete doc;
    doc = d.release();
    curSys = systems().front();
    sel = curSys;
    selKey = nullptr;
    selKeyOwner = nullptr;
    frameSystem(this,curSys);
    filePath.clear();
    sourceDir.clear();
    undo.clear();
    redo.clear();
    rebuildTree();
    rebuildSysCombo();
    rebuildInspector();
    refreshCanvas();
    if (hTree) {
        HTREEITEM r0 = TreeView_GetRoot(hTree);
        if (r0) TreeView_Expand(hTree, r0, TVE_EXPAND);
    }
    dirty = true;
    updateTitle();
    updateStatus();
}

bool App::load(const std::string& p) {
    if (doc && dirty && !testMode()) {
        if (MessageBoxW(hMain, L"Discard unsaved changes?", L"Open", MB_YESNO | MB_ICONQUESTION) != IDYES)
            return false;
    }
    std::string text = readFile(p);
    if (text.empty()) {
        MessageBoxA(hMain, "cannot open file", "Load failed", MB_ICONERROR);
        return false;
    }
    const bool compiled = isBinaryInf(text);
    if (compiled) {
        std::string tool = findInftool();
        int r = IDYES;
        if (!testMode())
            r = MessageBoxA(hMain,
                "This level.inf is in the compiled binary format.\r\n\r\n"
                "Open a decoded copy? Save will ask where to write the text map.",
                "Binary inf", MB_YESNO | MB_ICONQUESTION);
        if (r != IDYES) return false;
        if (tool.empty()) {
            MessageBoxA(hMain, "inftool.exe not found (expected next to the editor or in the game folder)", "Load failed", MB_ICONERROR);
            return false;
        }
        text = decodeCopy(tool, p);
        if (text.empty() || isBinaryInf(text)) {
            MessageBoxA(hMain, "inftool decode failed", "Load failed", MB_ICONERROR);
            return false;
        }
    }
    Doc* nd;
    try {
        nd = parse(text);
    } catch (std::exception& e) {
        MessageBoxA(hMain, e.what(), "Load failed", MB_ICONERROR);
        return false;
    }
    if (doc) delete doc;
    doc = nd;
    std::vector<Sec*> sys = systems();
    curSys = sys.empty() ? nullptr : sys[0];
    if (curSys) frameSystem(this,curSys);
    sel = nullptr;
    selKey = nullptr;
    filePath = compiled ? "" : p;
    sourceDir = p.substr(0,p.find_last_of("/\\")+1);
    if (sourceDir.empty()) sourceDir=".\\";
    undo.clear();
    redo.clear();
    rebuildTree();
    rebuildSysCombo();
    rebuildInspector();
    refreshCanvas();
    if (hTree) {
        HTREEITEM r0 = TreeView_GetRoot(hTree);
        if (r0) TreeView_Expand(hTree, r0, TVE_EXPAND);
    }
    dirty = false;
    updateTitle();
    updateStatus();
    return true;
}

static bool showIssues(HWND h, const std::vector<Issue>& issues, const char* title) {
    if (issues.empty()) return true;
    std::string msg;
    const bool errs = std::any_of(issues.begin(), issues.end(), [](const Issue& i) { return i.error; });
    for (auto& i : issues) {
        if (errs && !i.error) continue;
        msg += std::string(i.error ? "[ERROR] " : "[warn]  ") + i.msg + "\r\n";
        if (msg.size() > 3000) { msg += "..."; break; }
    }
    if (testMode()) return !errs;
    UINT flags = errs ? MB_ICONERROR : MB_ICONWARNING;
    int r = MessageBoxA(h, (msg + "\r\n" + (errs ? "Errors found - cannot continue." : "Proceed anyway?")).c_str(), title, flags | (errs ? MB_OK : MB_OKCANCEL));
    if (errs) return false;
    return r == IDOK;
}

// Check actual logo files when running with an installation. Text fixtures and
// offline projects can still be structurally validated without the GFX folder.
static bool missingLogo(const std::string& path) {
    if (path.empty()) return true;
    if (path.find(':')!=std::string::npos || path.find("..")!=std::string::npos || path[0]=='/' || path[0]=='\\') return true;
    std::wstring game=kGameDir;
    if (game.empty() || GetFileAttributesW((game+L"\\GFX").c_str())==INVALID_FILE_ATTRIBUTES) return false;
    return !fileExists(App::w2u(game)+"\\"+path);
}

// The game's unquoted identifiers end at CR, not LF. Normalize at the file
// boundary only; keep the input (including mixed endings) intact for undo.
static std::string levelText(Doc* doc) {
    auto raw=serialize(doc);
    std::string out;
    out.reserve(raw.size());
    for (char c:raw) {
        if (c=='\n' && (out.empty() || out.back()!='\r')) out+='\r';
        out+=c;
    }
    if (out.empty() || out.back()!='\n') out+="\r\n";
    return out;
}

static bool fileDlg(HWND h, bool saveMode, std::string& path) {
    wchar_t buf[MAX_PATH] = L"";
    if (!path.empty()) {
        std::wstring pw = App::u2w(path);
        wcsncpy_s(buf, pw.c_str(), MAX_PATH - 1);
    }
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = h;
    ofn.lpstrFilter = L"Level inf (*.inf)\0*.inf\0All files\0*.*\0";
    ofn.lpstrFile = buf;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = L"inf";
    ofn.Flags = OFN_NOCHANGEDIR | (saveMode ? OFN_OVERWRITEPROMPT : (OFN_FILEMUSTEXIST | OFN_HIDEREADONLY));
    BOOL ok = saveMode ? GetSaveFileNameW(&ofn) : GetOpenFileNameW(&ofn);
    if (!ok) return false;
    path = App::w2u(buf);
    return true;
}

static bool validLeaf(const std::string& s) {
    return !s.empty() && s.back() != '.' && s.back() != ' ' &&
        s.find_first_of("\\/:*?\"<>|") == std::string::npos &&
        std::none_of(s.begin(), s.end(), [](unsigned char c) { return c < 32; });
}

#include "dialogs.inc"
#include "settings.inc"
#include "systems.inc"
#include "galaxy.inc"
#include "portable.inc"
#include "repair.inc"

static std::vector<Issue> editorIssues(Doc* doc) {
    auto out=validate(doc);
    if (auto* em=doc->root->sub("Empires")) for (auto* e:em->secs) for (auto key:{"Logo","LogoMdl"}) {
        auto path=e->val(key);
        if (!path.empty() && missingLogo(path)) out.push_back({true,"Empire '"+e->name+"' cannot find "+key+": "+path,e,key});
    }
    auto script=scriptName(doc->root);
    if (!validLeaf(script) || script.size()<=4 || lower(script.substr(script.size()-4))!=".scp" ||
        doc->root->vals("Script").size()>1 ||
        std::count_if(doc->root->keys.begin(),doc->root->keys.end(),[](auto& k){return lower(k.name)=="script";})>1)
        out.push_back({true,"Script must be one .scp filename without a directory.",doc->root,"Script"});
    return out;
}

bool App::save(const std::string& p) {
    if (!doc) return false;
    flushRows(true);
    if (!showIssues(hMain,editorIssues(doc),"Save validation")) return false;
    auto fail=[&](const std::string& message) {
        MessageBoxA(hMain,message.c_str(),"Save failed",MB_ICONERROR);
        return false;
    };
    auto leaf=p.substr(p.find_last_of("/\\")+1);
    if (!validLeaf(leaf) || (leaf.size()>=4 && lower(leaf.substr(leaf.size()-4))==".scp"))
        return fail("Choose a level filename such as level.inf, not a script.");
    auto dir=p.substr(0,p.size()-leaf.size());
    if (dir.empty()) dir=".\\";
    auto script=scriptName(doc->root), dst=dir+script;
    bool needsKey=doc->root->val("Script").empty();
    std::string text;
    if (needsKey) {
        Doc output;
        auto copy=std::unique_ptr<Sec>(doc->root->clone());
        delete output.root; output.root=copy.release();
        output.root->setVal("Script",script);
        text=levelText(&output);
    } else text=levelText(doc);

    MapScript scp;
    std::string why;
    if (!scp.prepare(doc->root,dst,scriptSource(this,script),why)) return fail(why);
    if (!scp.publish()) return fail("Cannot write the map script: "+dst);
    if (!writeFile(p,text)) {
        if (!scp.rollback()) return fail("Cannot write the level. Check the script: "+dst);
        return fail("Cannot write "+p);
    }
    if (needsKey) {
        doc->root->setVal("Script",script);
        rebuildTree(); rebuildInspector();
    }
    doc->root->dirty=false;
    doc->raw=std::move(text);
    filePath=p;
    sourceDir=dir;
    dirty=false;
    updateTitle();
    updateStatus();
    return true;
}

void App::deploy(bool sharedText, const std::string& exportParent) {
    if (!doc) return;
    flushRows(true);
    std::vector<Issue> issues = editorIssues(doc);
    if (!showIssues(hMain, issues, "Deploy validation")) return;
    auto fail = [&](const std::string& msg) { MessageBoxA(hMain, msg.c_str(), "Deploy failed", MB_ICONERROR); };
    std::string gd = w2u(kGameDir);
    std::string name = doc->root->val("MultiPlayerName");
    std::string script = scriptName(doc->root);
    if (!validLeaf(name)) return fail("Choose a map name valid for a Windows folder.");
    bool exporting=!exportParent.empty();
    std::string folder = (exporting?exportParent:gd + "\\Game_Inf\\Levels") + "\\Level Multiplayer " + name;
    if (exporting && GetFileAttributesW(u2w(folder).c_str())!=INVALID_FILE_ATTRIBUTES)
        return fail("Choose a folder that does not already contain this map: " + folder);
    std::wstring wf = u2w(folder);
    std::string text, why;
    Doc output;
    auto replacement=std::unique_ptr<Sec>(doc->root->clone());
    delete output.root; output.root=replacement.release();
    if (output.root->val("Script").empty()) output.root->setVal("Script",script);
    if (!prepareMapText(this,&output,sharedText,why)) return fail(why);
    text=levelText(&output);
    std::string level = folder + "\\level.inf";
    std::string actions = (fileExists(level) ? "Replace " : "Create ") + level + "\r\n";
    if (!sharedText) actions+="Portable text: only this map folder will be written.\r\n";
    std::string friendsDir = gd + "\\Game_Inf\\Levels\\Level Multiplayer Friends";
    std::string srcScp=scriptSource(this,script);
    if (srcScp.empty() && fileExists(gd+"\\Game_Inf\\Levels\\Level Multiplayer "+name+"\\"+script))
        srcScp=gd+"\\Game_Inf\\Levels\\Level Multiplayer "+name+"\\"+script;
    std::string dstScp = folder + "\\" + script;
    std::vector<std::pair<std::string, std::string>> copies;
    MapScript scp;
    if (!scp.prepare(doc->root,dstScp,srcScp,why)) return fail(why);
    if (scp.starter) {
        if (!checkStarterIncludes(why)) return fail(why);
        actions+=std::string(!scp.exists?"Create ":scp.replacing()?"Update ":"Keep ")+script+
            (adaptHomeToRace(doc->root)?": shared scripts and race-specific home worlds.\r\n":": shared scripts only.\r\n");
    } else {
        actions+=scp.exists?"Keep existing script: "+dstScp+"\r\n":"Copy "+srcScp+" -> "+script+"\r\n";
    }
    if (!scp.starter && lower(name)!="friends") {
        auto friends=readFile(friendsDir+"\\friends.scp");
        if (!friends.empty() && scp.before==friends)
            actions+="This is a copy of Friends. Its startup script assigns owners and population to Friends planet IDs. "
                     "To use the map's own starts, choose a new, unused .scp filename in General settings.\r\n";
    }
    std::string grdTpl;
    {
        WIN32_FIND_DATAW fd;
        HANDLE h = FindFirstFileW(u2w(friendsDir + "\\*.grd").c_str(), &fd);
        if (h != INVALID_HANDLE_VALUE) {
            grdTpl = friendsDir + "\\" + w2u(fd.cFileName);
            FindClose(h);
        }
    }
    for (Sec* s : systems()) {
        std::string nm = shortSys(s->name);
        if (!validLeaf(nm)) return fail("Invalid system name: " + s->name);
        std::string dst = folder + "\\" + nm + " system.grd";
        if (fileExists(dst)) continue;
        std::string src=!sourceDir.empty() && fileExists(sourceDir+nm+" system.grd") ? sourceDir+nm+" system.grd" : grdTpl;
        if (src.empty()) return fail("Missing grid template in " + friendsDir);
        actions += "Copy .grd -> " + nm + " system.grd\r\n";
        copies.emplace_back(src, dst);
    }
    std::string descKey;
    {
        std::string dv = output.root->val("MultiPlayerDesc");
        if (dv.rfind("#i", 0) == 0 && dv.size() > 2 && dv.back() == '#')
            descKey = dv.substr(2, dv.size() - 3);
    }
    struct Table { std::string path, before, after; };
    std::vector<Table> tables;
    if (sharedText && !descKey.empty()) {
        bool foundTable = false;
        for (auto suffix : {"English\\GAMETEXT_NEW_E.txt", "German\\GAMETEXT_NEW_G.txt"}) {
            std::string path = gd + "\\Game_Inf\\GameText\\" + suffix;
            if (!fileExists(path)) continue;
            foundTable = true;
            std::string old = readFile(path);
            if (old.empty()) return fail("Cannot read " + path);
            bool german = suffix[0] == 'G';
            std::string desc = descriptionDraft(doc->root, german);
            if (desc.empty() && german) desc = descriptionDraft(doc->root, false);
            if (desc.empty()) desc = name;
            if (old.find("[" + descKey + "]") != std::string::npos) {
                if (descKey.rfind("MULTIDESC_HMAP_", 0) == 0 && tableLine(old, descKey) != desc)
                    return fail("This description key already has different text. Edit the description in General settings.");
                continue;
            }
            std::string updated = old;
            if (updated.back() != '\n') updated += "\r\n";
            updated += "[" + descKey + "]\r\n" + desc + "\r\n";
            tables.push_back({path, old, updated});
            actions += "Add [" + descKey + "] to " + suffix + "\r\n";
        }
        if (!foundTable) actions += "No English or German GameText table found; description key skipped.\r\n";
    }
    int r = MessageBoxA(hMain, (actions + "\r\nProceed?").c_str(), exporting ? "Export portable folder" : "Deploy to game", MB_YESNO | MB_ICONQUESTION);
    if (r != IDYES) return;
    bool created = CreateDirectoryW(wf.c_str(), nullptr) != 0;
    if (!created && (exporting || GetLastError() != ERROR_ALREADY_EXISTS)) return fail("Cannot create " + folder);
    // The game discovers maps by level.inf. Publish that file last, after all dependencies succeed.
    size_t copied = 0, changed = 0;
    auto rollback = [&](std::string msg) {
        while (changed) {
            const Table& t = tables[--changed];
            if (readFile(t.path) != t.after || !writeFile(t.path, t.before)) msg += "\r\nCheck " + t.path;
        }
        while (copied) {
            auto& dst = copies[--copied].second;
            if (!DeleteFileW(u2w(dst).c_str())) msg += "\r\nCould not remove " + dst;
        }
        if (created) RemoveDirectoryW(wf.c_str());
        fail(msg);
    };
    for (const auto& copy : copies) {
        if (!CopyFileW(u2w(copy.first).c_str(),u2w(copy.second).c_str(),TRUE)) return rollback("Cannot create " + copy.second);
        ++copied;
    }
    for (const Table& t : tables) {
        if (readFile(t.path) != t.before || !writeFile(t.path, t.after))
            return rollback("Cannot safely update " + t.path);
        ++changed;
    }
    if (!scp.publish()) return rollback("Cannot write " + dstScp);
    if (!writeFile(level, text)) {
        std::string msg="Cannot write "+level;
        if (!scp.rollback()) msg+="\r\nCheck "+dstScp;
        return rollback(msg);
    }
    MessageBoxA(hMain, ((exporting?"Exported to ":"Deployed to ") + folder).c_str(), "Map editor", MB_OK | MB_ICONINFORMATION);
}

#include "underlay.inc"

static void drawRock(Gdiplus::Graphics& g, float x, float y, float r, Gdiplus::Brush& fill, Gdiplus::Pen& edge) {
    Gdiplus::PointF rock[]={{x-r,y-.18f*r},{x-.48f*r,y-.92f*r},{x+.36f*r,y-.78f*r},
        {x+r,y-.08f*r},{x+.63f*r,y+.74f*r},{x-.15f*r,y+r},{x-.86f*r,y+.48f*r}};
    g.FillPolygon(&fill,rock,ARRAYSIZE(rock));
    g.DrawPolygon(&edge,rock,ARRAYSIZE(rock));
}

static void paintCanvas(App* a, HDC dc) {
    RECT rc;
    GetClientRect(a->hCanvas, &rc);
    int w = rc.right, h = rc.bottom;
    if (w<=0 || h<=0) return;
    HDC mem = CreateCompatibleDC(dc);
    HBITMAP bmp = CreateCompatibleBitmap(dc, w, h);
    HGDIOBJ oldBmp = SelectObject(mem, bmp);
    static SkyUnderlay sky;
    bool hasSky=sky.draw(mem,w,h,skyNumber(a));
    if (!hasSky) {
        HBRUSH bg = CreateSolidBrush(RGB(10, 14, 22));
        FillRect(mem, &rc, bg);
        DeleteObject(bg);
    }
    double zoom = a->zoom;
    const auto center = toView(*a,a->panX,a->panY);
    auto wx = [&](double x) { return (int)((x - center.x) * zoom + w / 2.0); };
    auto wy = [&](double y) { return (int)((center.y - y) * zoom + h / 2.0); };
    auto project = [&](const Ent& e) {
        auto p = toView(*a,e.x,e.y);
        return POINT{wx(p.x),wy(p.y)};
    };
    int step = 20000;
    for (int s : {1000, 2000, 5000, 10000, 20000, 50000})
        if (s * zoom >= 34) { step = s; break; }
    HPEN gridPen = CreatePen(PS_SOLID, 1, hasSky?RGB(52,63,82):RGB(28,36,52));
    HPEN axisPen = CreatePen(PS_SOLID, 1, hasSky?RGB(88,106,140):RGB(52,66,96));
    HGDIOBJ oldPen = SelectObject(mem, gridPen);
    double x0 = center.x - w / 2.0 / zoom, x1 = center.x + w / 2.0 / zoom;
    double y0 = center.y - h / 2.0 / zoom, y1 = center.y + h / 2.0 / zoom;
    for (double x = floor(x0 / step) * step; x <= x1; x += step) {
        if (fabs(x) < step / 2) continue;
        MoveToEx(mem, wx(x), 0, nullptr);
        LineTo(mem, wx(x), h);
    }
    for (double y = floor(y0 / step) * step; y <= y1; y += step) {
        if (fabs(y) < step / 2) continue;
        MoveToEx(mem, 0, wy(y), nullptr);
        LineTo(mem, w, wy(y));
    }
    SelectObject(mem, axisPen);
    MoveToEx(mem, wx(0), 0, nullptr);
    LineTo(mem, wx(0), h);
    MoveToEx(mem, 0, wy(0), nullptr);
    LineTo(mem, w, wy(0));
    SelectObject(mem, oldPen);
    DeleteObject(gridPen);
    DeleteObject(axisPen);
    std::vector<Ent> ents;
    if (!a->curSys) {
        SetBkMode(mem, TRANSPARENT);
        HGDIOBJ of = SelectObject(mem, a->hFont);
        SetTextColor(mem, RGB(171,192,216));
        if (a->doc) DrawTextW(mem,L"Add a system from Map > Systems.",-1,&rc,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
        SelectObject(mem, of);
        BitBlt(dc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
        SelectObject(mem, oldBmp);
        DeleteObject(bmp);
        DeleteDC(mem);
        return;
    }
    a->collectEnts(a->curSys, ents);
    // Fields are volumes. Draw the rocks and resources inside them on top.
    auto units=std::stable_partition(ents.begin(),ents.end(),[](const Ent& e){ return !unitMarker(e.base); });
    std::stable_partition(ents.begin(),units,[](const Ent& e){ return fieldExtent(e.base)>0; });
    std::string sunId = a->curSys ? a->curSys->val("Sun") : "";
    Ent* sun = nullptr;
    for (auto& e : ents) if (e.base.find("Sun") != std::string::npos && lower(e.id) == lower(sunId)) sun = &e;
    initDrawing();
    {
        using namespace Gdiplus;
        Graphics g(mem);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetPixelOffsetMode(PixelOffsetModeHighQuality);
        SolidBrush dust(Color(40,198,178,142)),storm(Color(59,157,113,241));
        Pen dustEdge(Color(78,217,201,162),1.f),stormEdge(Color(162,199,160,255),1.35f);
        for (auto& e:ents) {
            int extent=fieldExtent(e.base);
            if (!extent) continue;
            auto p=project(e);
            float r=(float)(extent*zoom);
            bool electric=e.base=="Cloud1" || e.base=="Nebulae";
            g.FillEllipse(electric?&storm:&dust,p.x-r,p.y-r,2*r,2*r);
            g.DrawEllipse(electric?&stormEdge:&dustEdge,p.x-r,p.y-r,2*r,2*r);
        }
        if (sun) {
            float r=(float)(10000*zoom);
            Pen heat(Color(155,154,93,48),1.f);
            auto p=project(*sun);
            g.DrawEllipse(&heat,p.x-r,p.y-r,2*r,2*r);
        }
        Pen selection(Color(255,232,96),1.8f);
        Pen outline(Color(9,15,24),1.4f);
        Pen oreEdge(Color(255,194,89),1.6f);
        SolidBrush ore(Color(255,215,127));
        SolidBrush oreCore(Color(65,50,35));
        for (auto& e:ents) {
            const auto& b=e.base;
            auto p=project(e);
            float r=(float)displayRadius(e,zoom),x=(float)p.x,y=(float)p.y;
            if (!r || x+r < -10 || y+r < -10 || x-r>w+10 || y-r>h+10) continue;
            COLORREF col=ownerColor(e.owner);
            if (b.find("Sun")!=std::string::npos) col=b=="BlueSun"?RGB(124,198,255):b=="Sun"?RGB(255,202,80):RGB(255,112,76);
            if (b=="JumpNode") col=linkColor(e.sec);
            if (ringBase(b)) col=b=="Ring_blue"?RGB(107,178,227):b=="Ring_viola"?RGB(185,138,224):RGB(211,180,138);
            Pen line(ink(col),1.65f);
            SolidBrush fill(ink(col));
            if (unitMarker(b)) {
                PointF tri[]={{x,y-r},{x-r,y+.8f*r},{x+r,y+.8f*r}};
                g.FillPolygon(&fill,tri,3);
                g.DrawPolygon(&outline,tri,3);
            } else if (b.rfind("Wreck",0)==0) {
                g.DrawLine(&line,x-r,y-r,x+r,y+r); g.DrawLine(&line,x-r,y+r,x+r,y-r);
            } else if (b.rfind("MineableAsteroid",0)==0) {
                drawRock(g,x,y,r,oreCore,oreEdge);
                g.FillEllipse(&ore,x-2.f,y-2.f,4.f,4.f);
            } else if (asteroidBase(b)) {
                drawRock(g,x,y,r,fill,outline);
            } else if (b.rfind("MicroAsteroids",0)==0) {
                drawRock(g,x-5,y+2,5,fill,outline);
                drawRock(g,x+3,y-5,4,fill,outline);
                drawRock(g,x+6,y+5,3,fill,outline);
            } else if (b=="Cloud1" || b=="Nebulae") {
                PointF bolt[]={{x+2,y-10},{x-6,y+1},{x-1,y+1},{x-3,y+10},{x+6,y-2},{x+1,y-2}};
                SolidBrush flash(Color(230,207,255));
                g.FillPolygon(&flash,bolt,ARRAYSIZE(bolt));
                g.DrawPolygon(&outline,bolt,ARRAYSIZE(bolt));
            } else if (ringBase(b)) {
                g.DrawEllipse(&line,x-r,y-r,2*r,2*r);
                if (r>10) {
                    float t=r-3; line.SetWidth(.8f); g.DrawEllipse(&line,x-t,y-t,2*t,2*t);
                }
            } else {
                g.FillEllipse(&fill,x-r,y-r,2*r,2*r);
                if (b=="JumpNode") g.DrawEllipse(&line,x-r-4,y-r-4,2*r+8,2*r+8);
            }
            if (a->sel==e.sec) g.DrawEllipse(&selection,x-r-6,y-r-6,2*r+12,2*r+12);
        }
    }
    HGDIOBJ oldFont=SelectObject(mem,a->hFont);
    SetBkMode(mem,TRANSPARENT);
    // Keep labels legible on close pairs (e.g. Brongul's sun and jump node).
    std::vector<RECT> occupied;
    for (const auto& e:ents) {
        auto p=project(e);
        int r=(int)ceil(displayRadius(e,zoom));
        if (r>0) occupied.push_back({p.x-r,p.y-r,p.x+r,p.y+r});
    }
    for (bool selected:{true,false})
    for (const auto& e:ents) {
        if ((a->sel==e.sec)!=selected) continue;
        if (e.base!="JumpNode" && e.base!="Planet" && e.base!="PlanetMoon" && e.base.find("Sun")==std::string::npos) continue;
        std::wstring text=App::u2w(e.name.empty() || e.name=="0" ? e.id : e.name);
        auto p=project(e);
        if (!PtInRect(&rc,p)) continue;
        SIZE size{};
        GetTextExtentPoint32W(mem,text.data(),(int)text.size(),&size);
        double extent=std::max(displayRadius(e,zoom),e.labelExtentPx);
        int gap=(int)ceil(extent)+7;
        POINT candidates[]={{p.x+gap,p.y-size.cy/2},{p.x-gap-size.cx,p.y-size.cy/2},
                            {p.x-size.cx/2,p.y-gap-size.cy},{p.x-size.cx/2,p.y+gap}};
        RECT label{};
        for (POINT q:candidates) {
            RECT box{q.x,q.y,q.x+size.cx,q.y+size.cy};
            if (box.left<2 || box.top<2 || box.right>w-2 || box.bottom>h-2) continue;
            if (std::none_of(occupied.begin(),occupied.end(),[&](const RECT& other){
                RECT overlap; return IntersectRect(&overlap,&box,&other)!=FALSE;
            })) { label=box; break; }
        }
        if (IsRectEmpty(&label)) {
            if (!selected) continue;
            LONG left=std::clamp(candidates[0].x,0L,std::max(0L,w-size.cx));
            LONG top=std::clamp(candidates[0].y,0L,std::max(0L,h-size.cy));
            label={left,top,left+size.cx,top+size.cy};
        }
        int x=label.left,y=label.top;
        InflateRect(&label,3,1); occupied.push_back(label);
        SetTextColor(mem,RGB(6,10,17)); TextOutW(mem,x+1,y+1,text.data(),(int)text.size());
        SetTextColor(mem,a->sel==e.sec?RGB(255,235,150):RGB(204,218,235));
        TextOutW(mem,x,y,text.data(),(int)text.size());
    }
    char info[128];
    snprintf(info, sizeof(info), "Zoom: %s   x=%.0f y=%.0f", zoomText(zoom).c_str(), a->panX, a->panY);
    SetTextColor(mem, RGB(158, 179, 205));
    TextOutA(mem, 8, 8, info, (int)strlen(info));
    SelectObject(mem, oldFont);
    BitBlt(dc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
    SelectObject(mem, oldBmp);
    DeleteObject(bmp);
    DeleteDC(mem);
}

static LRESULT CALLBACK canvasProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    App* a = g_app;
    if (!a->doc) {
        if (m==WM_SETCURSOR && LOWORD(l)==HTCLIENT) {
            SetCursor(LoadCursorW(nullptr,IDC_ARROW)); return TRUE;
        }
        if (m>=WM_MOUSEFIRST && m<=WM_MOUSELAST) return 0;
    }
    switch (m) {
    case WM_CREATE: {
        HWND toggle=CreateWindowExW(0,L"BUTTON",L"90\u00b0 CW: Off",
            WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_AUTOCHECKBOX|BS_PUSHLIKE,
            0,0,0,0,h,(HMENU)IDC_ROTATE_VIEW,a->inst,nullptr);
        SendMessageW(toggle,WM_SETFONT,(WPARAM)a->hFont,TRUE);
        return 0;
    }
    case WM_SIZE: {
        HWND toggle=GetDlgItem(h,IDC_ROTATE_VIEW);
        SIZE size{};
        SendMessageW(toggle,BCM_GETIDEALSIZE,0,(LPARAM)&size);
        int height=std::max(28L,size.cy+4);
        MoveWindow(toggle,10,std::max(0,HIWORD(l)-height-10),std::max(108L,size.cx+12),height,TRUE);
        return 0;
    }
    case WM_COMMAND:
        if (LOWORD(w)==IDC_ROTATE_VIEW && HIWORD(w)==BN_CLICKED) {
            HWND toggle=(HWND)l;
            a->rotateCW=Button_GetCheck(toggle)==BST_CHECKED;
            SetWindowTextW(toggle,a->rotateCW?L"90\u00b0 CW: On":L"90\u00b0 CW: Off");
            SetFocus(h);
            InvalidateRect(h,nullptr,FALSE);
            return 0;
        }
        break;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        paintCanvas(a, dc);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_LBUTTONDOWN: {
        SetFocus(h);
        std::vector<Ent> ents;
        a->collectEnts(a->curSys, ents);
        POINT pt = {GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        Sec* e = a->pickEntity(ents, pt);
        if (e) {
            if (a->sel != e) a->selectSec(e);
            a->drag = 1;
        } else {
            // Defer the empty-space click until release. A pan is view-only.
            a->drag = 2;
        }
        a->dragMoved = false;
        a->last = pt;
        SetCapture(h);
        return 0;
    }
    case WM_MOUSEMOVE: {
        if (!a->drag) return 0;
        POINT pt = {GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        if (pt.x==a->last.x && pt.y==a->last.y) return 0;
        auto [dx,dy]=fromView(*a,(pt.x-a->last.x)/a->zoom,(a->last.y-pt.y)/a->zoom);
        if (a->drag == 1 && a->sel && a->sel->hasKey("Base")) {
            if (!a->dragMoved) {
                a->pushUndo();
                a->dragMoved = true;
            }
            std::vector<std::string> p = a->sel->vals("Pos");
            if (p.size() >= 3) {
                double x = atof(p[0].c_str()) + dx, y = atof(p[1].c_str()) + dy;
                a->sel->setVals("Pos", {fmtN(x), fmtN(y), p[2]});
                a->syncRows();
                a->refreshCanvas();
                UpdateWindow(h);
            }
        } else if (a->drag == 2) {
            a->dragMoved = true;
            a->panX -= (float)dx;
            a->panY -= (float)dy;
            a->refreshCanvas();
            UpdateWindow(h);
        }
        a->last = pt;
        return 0;
    }
    case WM_LBUTTONUP:
        if (a->drag) {
            bool selectSystem = a->drag==2 && !a->dragMoved && a->curSys && a->sel!=a->curSys;
            a->drag = 0;
            ReleaseCapture();
            if (selectSystem) a->selectSec(a->curSys);
        }
        return 0;
    case WM_CAPTURECHANGED:
        a->drag = 0;
        return 0;
    case WM_RBUTTONDOWN: {
        POINT pt = {GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        auto world=canvasToWorld(*a,pt);
        a->clickX = world.x;
        a->clickY = world.y;
        a->clickCreate = true;
        if (testMode()) return 0;
        HMENU m = CreatePopupMenu();
        AppendMenuW(m, MF_STRING, IDM_ADD_PLANET, L"Add &Planet here");
        AppendMenuW(m, MF_STRING, IDM_ADD_SUN, L"Add &Sun here");
        AppendMenuW(m, MF_STRING, IDM_ADD_AST, L"Add &Asteroid field here");
        AppendMenuW(m, MF_STRING, IDM_ADD_WRECK, L"Add &Wreck here");
        AppendMenuW(m, MF_STRING, IDM_ADD_JUMP, L"Add &Jump node here");
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_STRING, IDM_ADD_ROUTE, L"Add jump &route...");
        POINT sp = pt;
        ClientToScreen(h, &sp);
        UINT sel = (UINT)TrackPopupMenu(m, TPM_RIGHTBUTTON | TPM_RETURNCMD | TPM_NONOTIFY, sp.x, sp.y, 0, a->hMain, nullptr);
        DestroyMenu(m);
        if (sel)
            SendMessageW(a->hMain, WM_COMMAND, MAKEWPARAM(sel, 0), 0);
        a->clickCreate = false;
        return 0;
    }
    case WM_MOUSEWHEEL: {
        int delta = GET_WHEEL_DELTA_WPARAM(w);
        if (!delta) return 0;
        if (GET_KEYSTATE_WPARAM(w) & MK_SHIFT) {
            if (a->sel && a->sel->hasKey("Base")) {
                std::vector<std::string> p = a->sel->vals("Pos");
                if (p.size() >= 3) {
                    double z = atof(p[2].c_str()) + (delta > 0 ? 1000 : -1000);
                    a->pushUndo();
                    a->sel->setVals("Pos", {p[0], p[1], fmtN(z)});
                    a->syncRows();
                    a->refreshCanvas();
                    UpdateWindow(h);
                }
            }
        } else {
            POINT cursor{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            RECT rc{};
            GetClientRect(h,&rc);
            if (!ScreenToClient(h,&cursor) || !PtInRect(&rc,cursor)) return 0;
            float next=std::clamp(a->zoom*(float)pow(1.15,delta/(double)WHEEL_DELTA),0.0005f,2.0f);
            if (next==a->zoom) return 0;
            // Compensate in world space so both canvas orientations keep the cursor anchored.
            auto anchor=canvasToWorld(*a,cursor);
            a->zoom=next;
            auto after=canvasToWorld(*a,cursor);
            a->panX+=anchor.x-after.x;
            a->panY+=anchor.y-after.y;
            a->refreshCanvas();
            UpdateWindow(h);
            a->updateStatus();
        }
        return 0;
    }
    case WM_KEYDOWN: {
        bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        if (ctrl && w == 'C') { a->copySel(); return 0; }
        if (ctrl && w == 'V') { a->pasteSel(); return 0; }
        if (w == VK_DELETE) {
            if (a->sel && a->sel->parent && !isProtected(a->sel)) a->deleteNode(a->sel);
            return 0;
        }
        if ((w == VK_LEFT || w == VK_RIGHT || w == VK_UP || w == VK_DOWN) && a->sel && a->sel->hasKey("Base")) {
            std::vector<std::string> p = a->sel->vals("Pos");
            if (p.size() >= 3) {
                double step = 500.0 / (a->zoom > 0.1 ? a->zoom * 20 : 1);
                double x = atof(p[0].c_str()), y = atof(p[1].c_str());
                auto move=fromView(*a,step*((w==VK_RIGHT)-(w==VK_LEFT)),step*((w==VK_UP)-(w==VK_DOWN)));
                a->pushUndo();
                a->sel->setVals("Pos", {fmtN(x+move.x), fmtN(y+move.y), p[2]});
                a->syncRows();
                a->refreshCanvas();
                a->updateStatus();
            }
            return 0;
        }
        return 0;
    }
    }
    return DefWindowProcW(h, m, w, l);
}

static void layoutInspector(App* a, int scroll) {
    RECT rc{}; GetClientRect(a->hIns,&rc);
    int content=48+(int)a->rows.size()*30;
    SCROLLINFO info{sizeof(info),SIF_RANGE|SIF_PAGE|SIF_POS,0,content-1,(UINT)rc.bottom,scroll,0};
    SetScrollInfo(a->hIns,SB_VERT,&info,TRUE);
    a->scrollY=GetScrollPos(a->hIns,SB_VERT);
    GetClientRect(a->hIns,&rc);
    int y=7-a->scrollY, right=rc.right-10;
    int field=std::min(155L,rc.right*40/100);
    // Moving controls one by one with MoveWindow(TRUE) copied parts of other
    // labels into the new rows. Repaint the final layout, including the gaps.
    auto place=[&](HWND child,int x,int width,int height) {
        SetWindowPos(child,nullptr,x,y,std::max(0,width),height,
                     SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOREDRAW|SWP_NOCOPYBITS);
    };
    place(a->lblInfo,10,right-10,25);
    y+=31;
    for (auto& r:a->rows) {
        place(r.lbl,10,field-16,26);
        int auxWidth=r.aux?(r.fname=="Name.english"?48:30):0;
        place(r.ed,field,right-field-30-auxWidth,26);
        if (r.aux) place(r.aux,right-26-auxWidth,auxWidth-4,26);
        place(r.del,right-26,26,26);
        y+=30;
    }
    RedrawWindow(a->hIns,nullptr,nullptr,RDW_INVALIDATE|RDW_ERASE|RDW_FRAME|RDW_ALLCHILDREN);
}

#include "reports.inc"

static LRESULT CALLBACK insProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    App* a=g_app;
    if (a && h==a->hIns && (m==WM_SIZE || m==WM_MOUSEWHEEL || (m==WM_VSCROLL && !l))) {
        int p=a->scrollY;
        if (m==WM_MOUSEWHEEL) p-=GET_WHEEL_DELTA_WPARAM(w)*84/WHEEL_DELTA;
        if (m==WM_VSCROLL) {
            RECT rc{}; GetClientRect(h,&rc);
            switch (LOWORD(w)) {
                case SB_LINEUP: p-=30; break;
                case SB_LINEDOWN: p+=30; break;
                case SB_PAGEUP: p-=rc.bottom; break;
                case SB_PAGEDOWN: p+=rc.bottom; break;
                case SB_THUMBTRACK: case SB_THUMBPOSITION: p=HIWORD(w); break;
                case SB_TOP: p=0; break;
                case SB_BOTTOM: p=INT_MAX; break;
            }
        }
        layoutInspector(a,p);
        return 0;
    }
    if (m == WM_COMMAND) {
        HWND main = GetParent(h);
        if (main) SendMessageW(main, WM_COMMAND, w, l);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static bool isProtected(Sec* s) {
    if (!s || !s->parent) return true;
    if (lower(s->parent->name)=="empires" && specialEmpire(s->name)) return true;
    std::string n = s->name;
    if (n == "Planet types" || n == "Races" || n == "Inventions" || n == "Solar systems" ||
        n == "Empires" || n == "Heroes" || n == "HyperSpace" || n == "NONE" || n == "Alien" ||
        n == "rndattackers" || n == "INDEPENDENT" || n == "Entities" || n == "Name" ||
        n == "PointLight" || n == "AutoRotation" || n == "AISettings" || n == "Invention states")
        return true;
    if (s->parent->name == "Planet types" || s->parent->name == "Races") return true;
    return false;
}

static void expandAllItems(HWND tree, HTREEITEM item) {
    TreeView_Expand(tree, item, TVE_EXPAND);
    for (HTREEITEM c = TreeView_GetChild(tree, item); c; c = TreeView_GetNextSibling(tree, c))
        expandAllItems(tree, c);
}

static void collapseAllItems(HWND tree, HTREEITEM item) {
    for (HTREEITEM c = TreeView_GetChild(tree, item); c; c = TreeView_GetNextSibling(tree, c))
        collapseAllItems(tree, c);
    TreeView_Expand(tree, item, TVE_COLLAPSE);
}

static void showTreeMenu(App* a, HWND h) {
    POINT pt;
    GetCursorPos(&pt);
    TVHITTESTINFO ht = {};
    ht.pt = pt;
    ScreenToClient(h, &ht.pt);
    HTREEITEM hit = TreeView_HitTest(h, &ht);
    HMENU menu = CreatePopupMenu();
    if (!hit) {
        AppendMenuW(menu, MF_STRING, IDM_T_EXPANDALL, L"&Expand all");
        AppendMenuW(menu, MF_STRING, IDM_T_COLLAPSEALL, L"&Collapse all");
    } else {
        TreeView_SelectItem(h, hit);
        AppendMenuW(menu, MF_STRING, IDM_T_EXPAND, L"&Expand children");
        AppendMenuW(menu, MF_STRING, IDM_T_COLLAPSE, L"&Collapse children");
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        TRef* r = a->t2o.count(hit) ? &a->t2o[hit] : nullptr;
        bool prot = !r || r->kind != 0 || isProtected((Sec*)r->p);
        AppendMenuW(menu, MF_STRING | (prot ? MF_GRAYED : 0), IDM_T_DEL, L"&Delete");
    }
    TrackPopupMenu(menu, TPM_RIGHTBUTTON, pt.x, pt.y, 0, a->hMain, nullptr);
    DestroyMenu(menu);
}

static LRESULT CALLBACK treeProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    App* a = g_app;
    if (m == WM_CONTEXTMENU) {
        showTreeMenu(a, h);
        return 0;
    }
    if (m == WM_KEYDOWN) {
        bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        if (ctrl && w == 'C') { a->copySel(); return 0; }
        if (ctrl && w == 'V') { a->pasteSel(); return 0; }
        if (w == VK_DELETE) {
            if (a->sel && a->sel->parent && !isProtected(a->sel)) a->deleteNode(a->sel);
            else if (a->selKey && a->selKeyOwner) {
                a->pushUndo();
                a->selKeyOwner->delKey(a->selKey->name);
                a->selKey = nullptr;
                a->rebuildTree();
                a->rebuildInspector();
            }
            return 0;
        }
    }
    return CallWindowProcW(g_oldTreeProc, h, m, w, l);
}

static std::wstring placementFile(bool create) {
    wchar_t local[MAX_PATH];
    DWORD n=GetEnvironmentVariableW(L"LOCALAPPDATA",local,ARRAYSIZE(local));
    if (!n || n>=ARRAYSIZE(local) || testMode()) return {};
    std::wstring dir=std::wstring(local)+L"\\Haegemonia";
    if (create && !CreateDirectoryW(dir.c_str(),nullptr) && GetLastError()!=ERROR_ALREADY_EXISTS) return {};
    return dir+L"\\MapEditor.ini";
}

static void savePlacement(HWND h) {
    WINDOWPLACEMENT wp{sizeof(wp)};
    if (!GetWindowPlacement(h,&wp)) return;
    // Keep the normal restore rectangle even when closing from the taskbar.
    bool maximized=IsZoomed(h) || (IsIconic(h) && (wp.flags&WPF_RESTORETOMAXIMIZED));
    wp.showCmd=maximized ? SW_SHOWMAXIMIZED : SW_SHOWNORMAL;
    wp.flags=0;
    auto file=placementFile(true);
    if (!file.empty()) WritePrivateProfileStructW(L"Window",L"Placement",&wp,sizeof(wp),file.c_str());
}

static bool restorePlacement(HWND h) {
    auto file=placementFile(false);
    WINDOWPLACEMENT wp{};
    if (file.empty() || !GetPrivateProfileStructW(L"Window",L"Placement",&wp,sizeof(wp),file.c_str()) ||
        wp.length!=sizeof(wp) || IsRectEmpty(&wp.rcNormalPosition) ||
        (wp.showCmd!=SW_SHOWNORMAL && wp.showCmd!=SW_SHOWMAXIMIZED)) return false;
    // Use the matching workspace-coordinate API so the taskbar doesn't shift the
    // window on every restart. Windows relocates placements on missing monitors.
    return SetWindowPlacement(h,&wp)!=FALSE;
}

static LRESULT CALLBACK mainProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    App* a = g_app;
    switch (m) {
    case WM_GETMINMAXINFO: {
        auto* limits=(MINMAXINFO*)l;
        limits->ptMinTrackSize={820,460};
        return 0;
    }
    case WM_CREATE: {
        INITCOMMONCONTROLSEX icc = {sizeof(icc), ICC_TREEVIEW_CLASSES | ICC_BAR_CLASSES | ICC_UPDOWN_CLASS | ICC_LISTVIEW_CLASSES};
        InitCommonControlsEx(&icc);
        {
            NONCLIENTMETRICSW ncm = {sizeof(ncm)};
            if (SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0))
                a->hFont = CreateFontIndirectW(&ncm.lfMessageFont);
        }
        if (!a->hFont)
            a->hFont = CreateFontW(-15, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        a->hTree = CreateWindowExW(0, WC_TREEVIEWW, L"",
            WS_CHILD | WS_VISIBLE | WS_BORDER | TVS_HASBUTTONS | TVS_HASLINES | TVS_LINESATROOT | TVS_SHOWSELALWAYS | WS_CLIPSIBLINGS,
            0, 0, 0, 0, h, (HMENU)IDC_TREE, a->inst, nullptr);
        SendMessageW(a->hTree, WM_SETFONT, (WPARAM)a->hFont, TRUE);
        g_oldTreeProc = (WNDPROC)SetWindowLongPtrW(a->hTree, GWLP_WNDPROC, (LONG_PTR)treeProc);
        a->chkSysOnly = CreateWindowExW(0, L"BUTTON", L"Current system only", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX | WS_TABSTOP | WS_CLIPSIBLINGS,
            0, 0, 380, 20, h, (HMENU)IDC_SYSVIEWCHK, a->inst, nullptr);
        SendMessageW(a->chkSysOnly, WM_SETFONT, (WPARAM)a->hFont, TRUE);
        a->hCanvas = CreateWindowExW(0, kCanvas, L"", WS_CHILD | WS_VISIBLE | WS_BORDER | WS_CLIPSIBLINGS | WS_CLIPCHILDREN,
            0, 0, 0, 0, h, (HMENU)IDC_CANVAS, a->inst, nullptr);
        a->hIns = CreateWindowExW(0, kIns, L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN | WS_VSCROLL,
            0, 0, 0, 0, h, nullptr, a->inst, nullptr);
        a->lblInfo = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_CENTERIMAGE | SS_ENDELLIPSIS | SS_NOPREFIX, 0, 0, 0, 0, a->hIns, (HMENU)IDC_INFO, a->inst, nullptr);
        SendMessageW(a->lblInfo, WM_SETFONT, (WPARAM)a->hFont, TRUE);
        a->hStatus = CreateWindowExW(0, STATUSCLASSNAMEW, L"",
            WS_CHILD | WS_VISIBLE | SBARS_SIZEGRIP | SBARS_TOOLTIPS, 0, 0, 0, 0, h, (HMENU)IDC_STATUS, a->inst, nullptr);
        SendMessageW(a->hStatus,WM_SETFONT,(WPARAM)a->hFont,TRUE);
        HWND label=CreateWindowExW(0,L"STATIC",L"System",WS_CHILD|WS_VISIBLE|SS_CENTERIMAGE,0,0,0,0,h,(HMENU)IDC_SYSTEM_LABEL,a->inst,nullptr);
        SendMessageW(label,WM_SETFONT,(WPARAM)a->hFont,TRUE);
        a->cboSys = CreateWindowExW(0, WC_COMBOBOXW, L"", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL | WS_CLIPSIBLINGS,
            0, 0, 200, 300, h, (HMENU)IDC_SYSTEMCOMBO, a->inst, nullptr);
        SendMessageW(a->cboSys, WM_SETFONT, (WPARAM)a->hFont, TRUE);
        a->hSep1 = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_ETCHEDVERT, 0, 0, 2, 2, h, nullptr, a->inst, nullptr);
        a->hSep2 = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_ETCHEDVERT, 0, 0, 2, 2, h, nullptr, a->inst, nullptr);
        a->hBarLine = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_ETCHEDHORZ, 0, 0, 2, 2, h, nullptr, a->inst, nullptr);
        struct Btn { const wchar_t* txt; int id; };
        Btn barBtns[] = {
            {L"Planet", IDM_ADD_PLANET},
            {L"Sun", IDM_ADD_SUN},
            {L"Asteroid", IDM_ADD_AST},
            {L"Wreck", IDM_ADD_WRECK},
            {L"Jump node", IDM_ADD_JUMP},
            {L"Route", IDM_ADD_ROUTE},
            {L"Empire", IDM_ADD_EMPIRE},
            {L"Validate", IDM_VALIDATE},
        };
        HWND* slots[] = {
            &a->hBtnPlanet, &a->hBtnSun, &a->hBtnAst, &a->hBtnWreck, &a->hBtnJump,
            &a->hBtnRoute, &a->hBtnEmpire, &a->hBtnValidate,
        };
        for (size_t i = 0; i < sizeof(barBtns) / sizeof(barBtns[0]); i++) {
            HWND b = CreateWindowExW(0, L"BUTTON", barBtns[i].txt, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                0, 0, 10, 10, h, (HMENU)(INT_PTR)barBtns[i].id, a->inst, nullptr);
            SendMessageW(b, WM_SETFONT, (WPARAM)a->hFont, TRUE);
            *slots[i] = b;
        }
        const wchar_t* mapTools[] = {L"General settings", L"Systems", L"Galaxy", L"Balance", L"Draft system"};
        for (int i=0; i<(int)ARRAYSIZE(mapTools); ++i) {
            HWND b = CreateWindowExW(0,L"BUTTON",mapTools[i],WS_CHILD|WS_VISIBLE|WS_TABSTOP|WS_CLIPSIBLINGS,
                0,0,10,10,h,(HMENU)(INT_PTR)(IDM_SETTINGS+i),a->inst,nullptr);
            SendMessageW(b,WM_SETFONT,(WPARAM)a->hFont,TRUE);
        }
        {
            HMENU m = CreateMenu();
            HMENU f = CreatePopupMenu();
            AppendMenuW(f, MF_STRING, IDM_NEW, L"&New map\tCtrl+N");
            AppendMenuW(f, MF_STRING, IDM_OPEN, L"&Open...\tCtrl+O");
            AppendMenuW(f, MF_STRING, IDM_SAVE, L"&Save\tCtrl+S");
            AppendMenuW(f, MF_STRING, IDM_SAVEAS, L"Save &as...");
            AppendMenuW(f, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(f, MF_STRING, IDM_PORTABLE, L"&Export portable folder...");
            AppendMenuW(f, MF_STRING, IDM_DEPLOY, L"&Deploy to game (map folder only)...");
            AppendMenuW(f, MF_STRING, IDM_LOCALIZED, L"Deploy with shared &GameText (EN + DE)...");
            AppendMenuW(f, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(f, MF_STRING, IDM_EXIT, L"E&xit");
            AppendMenuW(m, MF_POPUP, (UINT_PTR)f, L"&File");
            HMENU e = CreatePopupMenu();
            AppendMenuW(e, MF_STRING, IDM_UNDO, L"&Undo\tCtrl+Z");
            AppendMenuW(e, MF_STRING, IDM_REDO, L"&Redo\tCtrl+Y");
            AppendMenuW(e, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(e, MF_STRING, IDM_COPY, L"&Copy\tCtrl+C");
            AppendMenuW(e, MF_STRING, IDM_PASTE, L"&Paste\tCtrl+V");
            AppendMenuW(e, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(e, MF_STRING, IDM_DEL, L"&Delete\tDel");
            AppendMenuW(m, MF_POPUP, (UINT_PTR)e, L"&Edit");
            HMENU map = CreatePopupMenu();
            for (int i=0;i<(int)ARRAYSIZE(mapTools);i++) AppendMenuW(map,MF_STRING,IDM_SETTINGS+i,mapTools[i]);
            AppendMenuW(map,MF_SEPARATOR,0,nullptr);
            AppendMenuW(map,MF_STRING,IDM_VALIDATE,L"&Validate\tF8");
            AppendMenuW(map,MF_STRING,IDM_REPAIR,L"&Repair map defaults...");
            AppendMenuW(map,MF_STRING,IDM_ADD_ROUTE,L"Add &route...");
            AppendMenuW(m,MF_POPUP,(UINT_PTR)map,L"&Map");
            HMENU hp = CreatePopupMenu();
            AppendMenuW(hp, MF_STRING, IDM_ABOUT, L"&About");
            AppendMenuW(m, MF_POPUP, (UINT_PTR)hp, L"&Help");
            SetMenu(h, m);
        }
        {
            ACCEL accs[] = {
                {FVIRTKEY | FCONTROL, 'N', IDM_NEW},
                {FVIRTKEY | FCONTROL, 'O', IDM_OPEN},
                {FVIRTKEY | FCONTROL, 'S', IDM_SAVE},
                {FVIRTKEY | FCONTROL, 'Z', IDM_UNDO},
                {FVIRTKEY | FCONTROL, 'Y', IDM_REDO},
                {FVIRTKEY, VK_F8, IDM_VALIDATE},
                // Tree and canvas handle Copy/Paste/Delete locally. Text edits need the native keys.
            };
            HACCEL ha = CreateAcceleratorTableW(accs, ARRAYSIZE(accs));
            SetPropW(h, L"accel", (HANDLE)ha);
        }
        return 0;
    }
    case WM_SIZE: {
        RECT rc;
        GetClientRect(h, &rc);
        int w = rc.right, ht = rc.bottom;
        if (w<=0 || ht<=0) return 0;
        const int tree=std::clamp(w/4,210,360), inspector=std::clamp(w/3,320,390);
        LOGFONTW font{};
        GetObjectW(a->hFont,sizeof(font),&font);
        int row=std::max(28,abs((int)font.lfHeight)+14), gap=6;
        int y=gap;
        MoveWindow(GetDlgItem(h,IDC_SYSTEM_LABEL),12,y,60,row,TRUE);
        MoveWindow(a->cboSys,76,y,tree-88,320,TRUE);
        MoveWindow(a->chkSysOnly,12,y+row+gap,tree-24,row,TRUE);
        // Align the tools with the canvas. Wrap on narrower windows or larger fonts.
        HDC dc=GetDC(h);
        auto previous=SelectObject(dc,a->hFont);
        auto toolRow=[&](std::initializer_list<HWND> controls) {
            int left=tree+12,x=left;
            for (HWND button:controls) {
                wchar_t text[64]; SIZE extent{};
                int len=GetWindowTextW(button,text,ARRAYSIZE(text));
                GetTextExtentPoint32W(dc,text,len,&extent);
                int width=std::max(60,(int)extent.cx+(w<1100?16:28));
                bool validate=button==a->hBtnValidate;
                if (x+width+(validate?12:0)>w-8) {x=left; y+=row+gap;}
                if (validate) {
                    MoveWindow(a->hSep2,x+2,y+2,2,row-4,TRUE);
                    x+=12;
                }
                MoveWindow(button,x,y,width,row,TRUE);
                x+=width+gap;
            }
            y+=row+gap;
        };
        toolRow({GetDlgItem(h,IDM_SETTINGS),GetDlgItem(h,IDM_SYSTEMS),GetDlgItem(h,IDM_GALAXY),
                 GetDlgItem(h,IDM_BALANCE),GetDlgItem(h,IDM_DRAFT),a->hBtnValidate});
        toolRow({a->hBtnPlanet,a->hBtnSun,a->hBtnAst,a->hBtnWreck,a->hBtnJump,a->hBtnRoute,a->hBtnEmpire});
        SelectObject(dc,previous);
        ReleaseDC(h,dc);
        MoveWindow(a->hSep1,tree,gap,2,y-2*gap,TRUE);
        MoveWindow(a->hBarLine,0,y,w,2,TRUE);
        y+=2;
        SendMessageW(a->hStatus, WM_SIZE, 0, 0);
        RECT status{}; GetWindowRect(a->hStatus,&status);
        int stH=status.bottom-status.top;
        int parts[]={w-std::min(w/2,inspector+64),w-std::max(144,stH*5),-1};
        SendMessageW(a->hStatus,SB_SETPARTS,ARRAYSIZE(parts),(LPARAM)parts);
        int height=std::max(0,ht-y-stH);
        MoveWindow(a->hTree,0,y,tree,height,TRUE);
        MoveWindow(a->hCanvas,tree,y,std::max(0,w-tree-inspector),height,TRUE);
        MoveWindow(a->hIns,w-inspector,y,inspector,height,TRUE);
        InvalidateRect(h, nullptr, TRUE);
        return 0;
    }
    case WM_CONTEXTMENU:
        if ((HWND)w == a->hTree) {
            showTreeMenu(a, a->hTree);
            return 0;
        }
        return DefWindowProcW(h, m, w, l);
    case WM_NOTIFY: {
        NMHDR* nm = (NMHDR*)l;
        if (nm->hwndFrom == a->hTree && nm->code == TVN_SELCHANGED) {
            NMTREEVIEWW* tv = (NMTREEVIEWW*)nm;
            if (!a->updating) {
                if (!tv->itemNew.lParam) return 0;
                // Flushing an edited header can rebuild the tree and invalidate its key pointers.
                const TRef ref = *(TRef*)tv->itemNew.lParam;
                std::string keyName = ref.kind == 1 ? ((Key*)ref.p)->name : "";
                a->flushRows(true);
                if (ref.kind == 0 || ref.kind == 2) {
                    Sec* s = (Sec*)ref.p;
                    a->sel = ref.kind == 0 ? s : nullptr; // group headings never select the whole system for deletion
                    a->selKey = nullptr;
                    Sec* prevSys = a->curSys;
                    if (s->val("Base") == "SolarSystem" && s->name != "HyperSpace") a->curSys = s;
                    else {
                        Sec* sy = a->sysOfEntity(s);
                        if (sy) a->curSys = sy;
                    }
                    if (a->curSys != prevSys) a->rebuildSysCombo();
                    a->rebuildInspector();
                    a->refreshCanvas();
                    a->updateStatus();
                } else if (ref.kind == 1) {
                    a->selKeyOwner = a->doc->root;
                    a->selKey = a->selKeyOwner->key(keyName);
                    a->sel = nullptr;
                    a->rebuildInspector();
                    a->refreshCanvas();
                    a->updateStatus();
                }
            }
            return 0;
        }
        return DefWindowProcW(h, m, w, l);
    }
    case WM_COMMAND: {
        int id = LOWORD(w);
        int code = HIWORD(w);
        if (id >= 1 && id <= (int)a->rows.size()) {
            if (a->updating || a->rows[id - 1].ed != (HWND)l) return 0;
            if (code == EN_CHANGE || code == CBN_EDITCHANGE) {
                if (!a->liveDirty) { a->pushUndo(); a->liveDirty = true; }
                PostMessageW(h, WM_APP + 2, 0, l);
            } else if (code == CBN_SELCHANGE) {
                PostMessageW(h, WM_APP + 3, 0, 0);
            } else if (code == EN_KILLFOCUS || code == CBN_KILLFOCUS) {
                PostMessageW(h, WM_APP + 1, 0, 0);
            }
        } else if (id>=IDB_ROWAUX && id<IDB_ROWAUX+(int)a->rows.size() && code==BN_CLICKED) {
            auto& r=a->rows[id-IDB_ROWAUX];
            if (r.fname=="Name.english") {
                a->flushRows(true);
                auto name=WorldNames(a->doc->root,a->curSys?shortSys(a->curSys->name):"",freshSeed(),WorldNames::Named).individual();
                App::setW(r.ed,name);
            } else chooseRGB(h,r.ed);
        } else if (id >= IDB_ROWDEL && id < IDB_ROWDEL + (int)a->rows.size()) {
            if (code == BN_CLICKED) {
                int i = id - IDB_ROWDEL;
                if (i >= 0 && i < (int)a->rows.size() && !a->rows[i].fname.empty() && a->rows[i].owner) {
                    Row& r = a->rows[i];
                    std::string sn = r.fname, kn = r.fname;
                    size_t dot = r.fname.find('.');
                    if (dot != std::string::npos) { sn = r.fname.substr(0, dot); kn = r.fname.substr(dot + 1); }
                    Sec* t = dot == std::string::npos ? r.owner : r.owner->sub(sn);
                    if (t && t->key(kn)) {
                        a->pushUndo();
                        t->delKey(kn);
                        a->selKey = nullptr;
                        a->selKeyOwner = nullptr;
                        a->sel = r.owner;
                        a->rebuildInspector();
                        a->rebuildTree();
                        a->refreshCanvas();
                    }
                }
            }
        }
        switch (id) {
        case IDM_NEW: case ID_TOOL_NEW: a->newDoc(); break;
        case IDM_OPEN: case ID_TOOL_OPEN: {
            std::string p;
            if (fileDlg(h, false, p)) a->load(p);
            break;
        }
        case IDM_SAVE: case ID_TOOL_SAVE: {
            if (!a->doc) break;
            if (a->filePath.empty()) { std::string p; if (fileDlg(h, true, p)) a->save(p); }
            else a->save(a->filePath);
            break;
        }
        case IDM_SAVEAS: {
            if (!a->doc) break;
            std::string p = a->filePath;
            if (fileDlg(h, true, p)) a->save(p);
            break;
        }
        case IDM_DEPLOY: case ID_TOOL_DEPLOY: a->deploy(); break;
        case IDM_LOCALIZED: a->deploy(true); break;
        case IDM_PORTABLE: if (a->doc) exportFolder(a); break;
        case IDM_SETTINGS:
            if (a->doc) { a->flushRows(true); GeneralSettings(a).show(); }
            break;
        case IDM_SYSTEMS:
            if (a->doc) { a->flushRows(true); SystemManager(a).show(); }
            break;
        case IDM_GALAXY:
            if (a->doc) { a->flushRows(true); GalaxyForm(a).show(); }
            break;
        case IDM_BALANCE:
            if (a->doc) { a->flushRows(true); BalanceForm(a).run(); }
            break;
        case IDM_DRAFT:
            if (a->doc) { a->flushRows(true); DraftForm(a).show(); }
            break;
        case IDM_EXIT: PostMessageW(h, WM_CLOSE, 0, 0); break;
        case IDM_UNDO: case ID_TOOL_UNDO: a->doUndo(false); break;
        case IDM_REDO: case ID_TOOL_REDO: a->doUndo(true); break;
        case IDM_COPY: a->copySel(); break;
        case IDM_PASTE: a->pasteSel(); break;
        case IDM_DEL: case ID_TOOL_DEL: {
            if (a->sel && a->sel->parent && !isProtected(a->sel)) a->deleteNode(a->sel);
            else if (a->selKey && a->selKeyOwner) {
                a->pushUndo();
                a->selKeyOwner->delKey(a->selKey->name);
                a->selKey = nullptr;
                a->rebuildTree();
                a->rebuildInspector();
            }
            break;
        }
        case IDM_T_EXPAND: {
            HTREEITEM it = TreeView_GetSelection(a->hTree);
            if (it) expandAllItems(a->hTree, it);
            break;
        }
        case IDM_T_COLLAPSE: {
            HTREEITEM it = TreeView_GetSelection(a->hTree);
            if (it) collapseAllItems(a->hTree, it);
            break;
        }
        case IDM_T_EXPANDALL: {
            for (HTREEITEM it = TreeView_GetRoot(a->hTree); it; it = TreeView_GetNextSibling(a->hTree, it))
                expandAllItems(a->hTree, it);
            break;
        }
        case IDM_T_COLLAPSEALL: {
            for (HTREEITEM it = TreeView_GetRoot(a->hTree); it; it = TreeView_GetNextSibling(a->hTree, it))
                collapseAllItems(a->hTree, it);
            break;
        }
        case IDM_T_DEL: {
            if (a->sel && a->sel->parent && !isProtected(a->sel)) a->deleteNode(a->sel);
            break;
        }
        case IDM_ADD_PLANET: case ID_TOOL_PLANET:
            if (a->clickCreate) a->addEntityAt("Planet", a->clickX, a->clickY); else a->addEntity("Planet");
            break;
        case IDM_ADD_SUN: case ID_TOOL_SUN:
            if (a->clickCreate) a->addEntityAt("Sun", a->clickX, a->clickY); else a->addEntity("Sun");
            break;
        case IDM_ADD_AST: case ID_TOOL_AST:
            if (a->clickCreate) a->addEntityAt("Asteroida2", a->clickX, a->clickY); else a->addEntity("Asteroida2");
            break;
        case IDM_ADD_WRECK: case ID_TOOL_WRECK:
            if (a->clickCreate) a->addEntityAt("Wreck1", a->clickX, a->clickY); else a->addEntity("Wreck1");
            break;
        case IDM_ADD_JUMP: case ID_TOOL_JUMP:
            if (a->clickCreate) a->addEntityAt("JumpNode", a->clickX, a->clickY); else a->addEntity("JumpNode");
            break;
        case IDM_ADD_ROUTE: case ID_TOOL_ROUTE: a->addJumpRoute(); break;
        case IDM_ADD_EMPIRE: case ID_TOOL_EMPIRE: a->addEmpire(); break;
        case IDM_REPAIR: if (a->doc) repairMap(a); break;
        case IDM_VALIDATE: {
            if (a->doc) {
                a->flushRows(true);
                std::vector<Issue> issues = editorIssues(a->doc);
                if (issues.empty()) MessageBoxA(h, "No problems found.", "Validate", MB_OK | MB_ICONINFORMATION);
                else ValidationForm(a,std::move(issues)).run();
            }
            break;
        }
        case IDM_ABOUT:
            MessageBoxW(h, L"Haegemonia Map Editor\n\nEdit level.inf multiplayer maps visually.", L"About", MB_OK);
            break;
        }
        if (id == IDC_SYSVIEWCHK && code == BN_CLICKED) {
            a->sysOnlyView = SendMessageW(a->chkSysOnly, BM_GETCHECK, 0, 0) == BST_CHECKED;
            a->rebuildTree();
        }
        if (id == IDC_SYSTEMCOMBO && code == CBN_SELCHANGE) {
            int idx = (int)SendMessageW(a->cboSys, CB_GETCURSEL, 0, 0);
            std::vector<Sec*> sys = a->systems();
            if (idx >= 0 && idx < (int)sys.size()) {
                a->selectSec(sys[idx]);
                if (a->sysOnlyView) a->rebuildTree();
            }
        }
        return 0;
    }
    case WM_APP + 2:
        if (a && !a->updating && IsWindow((HWND)l) && a->liveDirty) {
            a->flushRows(false);
            a->liveDirty = true;
        }
        return 0;
    case WM_APP + 1:
    case WM_APP + 3:
        if (a && !a->updating) {
            a->flushRows(true);
            if (a->baseChanged) {
                a->baseChanged = false;
                a->rebuildInspector();
                a->rebuildTree();
                a->refreshCanvas();
                a->updateStatus();
            }
        }
        return 0;
    case WM_CLOSE: {
        a->flushRows(true);
        if (a->dirty) {
            int r = MessageBoxW(h, L"Save changes before exit?", L"Exit", MB_YESNOCANCEL | MB_ICONQUESTION);
            if (r == IDCANCEL) return 0;
            if (r == IDYES) {
                std::string p = a->filePath;
                if (p.empty() && !fileDlg(h, true, p)) return 0;
                if (!a->save(p)) return 0;
            }
        }
        savePlacement(h);
        DestroyWindow(h);
        return 0;
    }
    case WM_ENDSESSION:
        if (w) savePlacement(h);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

App* createApp(HINSTANCE inst) {
    // Catalog, templates and deployment must all use the same installation.
    static const std::wstring local = App::u2w(exeDir());
    DWORD attrs = GetFileAttributesW((local + L"\\Game_Inf\\Levels").c_str());
    if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY)) kGameDir = local.c_str();
    App* a = new App();
    a->inst = inst;
    g_app = a;
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = mainProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpszClassName = kMain;
    RegisterClassExW(&wc);
    WNDCLASSEXW cv = {};
    cv.cbSize = sizeof(cv);
    cv.style = CS_HREDRAW | CS_VREDRAW;
    cv.lpfnWndProc = canvasProc;
    cv.hInstance = inst;
    cv.hCursor = LoadCursor(nullptr, IDC_CROSS);
    cv.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    cv.lpszClassName = kCanvas;
    RegisterClassExW(&cv);
    WNDCLASSEXW iv = {};
    iv.cbSize = sizeof(iv);
    iv.style = CS_HREDRAW | CS_VREDRAW;
    iv.lpfnWndProc = insProc;
    iv.hInstance = inst;
    iv.hCursor = LoadCursor(nullptr, IDC_ARROW);
    iv.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    iv.lpszClassName = kIns;
    RegisterClassExW(&iv);
    a->hMain = CreateWindowExW(0, kMain, L"Haegemonia Map Editor",
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
        CW_USEDEFAULT, CW_USEDEFAULT, 1440, 900, nullptr, nullptr, inst, nullptr);
    a->updateStatus();
    if (!restorePlacement(a->hMain)) ShowWindow(a->hMain, SW_SHOW);
    UpdateWindow(a->hMain);
    scanGameData();
    return a;
}

int runApp(App* app) {
    HACCEL ha = (HACCEL)GetPropW(app->hMain, L"accel");
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        // Windows can deliver wheel input to the focused control instead of the hovered one.
        if (msg.message==WM_MOUSEWHEEL && msg.hwnd!=app->hCanvas &&
            !(GET_KEYSTATE_WPARAM(msg.wParam)&MK_SHIFT) && WindowFromPoint(msg.pt)==app->hCanvas) {
            SendMessageW(app->hCanvas,WM_MOUSEWHEEL,msg.wParam,msg.lParam);
            continue;
        }
        if (ha && TranslateAcceleratorW(app->hMain, ha, &msg)) continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return (int)msg.wParam;
}

void runUiTest(App* a) {
    const char* logPath = "C:\\Users\\Nova\\AppData\\Local\\Temp\\opencode\\maped_uitest.txt";
    FILE* f = fopen(logPath, "w");
    if (!f) { PostQuitMessage(0); return; }
    auto rep = [&](const std::string& s) { fprintf(f, "%s\n", s.c_str()); fflush(f); };
    auto pump = [&]() {
        MSG msg;
        for (int i = 0; i < 40; i++) {
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                if (msg.message == WM_QUIT) break;
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
            Sleep(25);
        }
    };
    int fails = 0;
    wchar_t lay[64] = L"";
    if (GetEnvironmentVariableW(L"MAPED_LAYOUT", lay, 64) > 0) {
        auto dumpRect = [&](const char* name, HWND hw) {
            RECT r = {};
            GetWindowRect(hw, &r);
            POINT p = {r.left, r.top};
            ScreenToClient(a->hMain, &p);
            rep(std::string(name) + " x=" + std::to_string(p.x) + " y=" + std::to_string(p.y) +
                " w=" + std::to_string(r.right - r.left) + " h=" + std::to_string(r.bottom - r.top));
        };
        MENUBARINFO mbi = {sizeof(mbi)};
        if (GetMenuBarInfo(a->hMain, OBJID_MENU, 0, &mbi)) {
            POINT p = {mbi.rcBar.left, mbi.rcBar.top};
            ScreenToClient(a->hMain, &p);
            rep("menubar y=" + std::to_string(p.y) + " h=" + std::to_string(mbi.rcBar.bottom - mbi.rcBar.top));
        } else rep("menubar: none");
        {
            std::string rs;
            for (size_t i = 0; i < a->rows.size() && i < 4; i++) {
                Row& r = a->rows[i];
                RECT lr = {}, er = {}, dr = {};
                if (r.lbl) GetWindowRect(r.lbl, &lr);
                if (r.ed) GetWindowRect(r.ed, &er);
                if (r.del) GetWindowRect(r.del, &dr);
                POINT p = {lr.left, lr.top};
                ScreenToClient(a->hMain, &p);
                rs += " row" + std::to_string(i) + " lbl=" + std::to_string(p.y) + "-" + std::to_string(p.y + (lr.bottom - lr.top));
                p = {er.left, er.top};
                ScreenToClient(a->hMain, &p);
                rs += " ed=" + std::to_string(p.y) + "-" + std::to_string(p.y + (er.bottom - er.top));
                p = {dr.left, dr.top};
                ScreenToClient(a->hMain, &p);
                rs += " del=" + std::to_string(p.y) + "-" + std::to_string(p.y + (dr.bottom - dr.top));
                if (r.lbl) {
                    wchar_t txt[128] = L"";
                    GetWindowTextW(r.lbl, txt, 128);
                    LONG st = GetWindowLongPtrW(r.lbl, GWL_STYLE);
                    rs += " lblTxt='" + a->w2u(txt) + "' style=0x" + std::to_string(st);
                }
            }
            rep("row geoms:" + rs);
        }
        dumpRect("chkSysOnly", a->chkSysOnly);
        dumpRect("cboSys", a->cboSys);
        dumpRect("sep1", a->hSep1);
        dumpRect("btnPlanet", a->hBtnPlanet);
        dumpRect("btnValidate", a->hBtnValidate);
        dumpRect("sep2", a->hSep2);
        dumpRect("barLine", a->hBarLine);
        dumpRect("tree", a->hTree);
        dumpRect("canvas", a->hCanvas);
        dumpRect("inspector", a->hIns);
        dumpRect("status", a->hStatus);
        rep("tree item height=" + std::to_string((int)SendMessageW(a->hTree, TVM_GETITEMHEIGHT, 0, 0)));
        {
            std::string cs;
            for (HWND c = GetWindow(a->hMain, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
                RECT r = {};
                GetWindowRect(c, &r);
                POINT p = {r.left, r.top};
                ScreenToClient(a->hMain, &p);
                wchar_t cls[32] = L"";
                GetClassNameW(c, cls, 32);
                cs += " " + a->w2u(cls) + "@" + std::to_string(p.x) + "," + std::to_string(p.y) + "+" +
                    std::to_string(r.right - r.left) + "x" + std::to_string(r.bottom - r.top);
            }
            rep("children:" + cs);
        }
        fclose(f);
        PostQuitMessage(0);
        return;
    }
    {
        auto dumpTree = [&]() {
            auto itemText = [&](HTREEITEM h) -> std::string {
                wchar_t buf[512] = {0};
                TVITEMW iv = {};
                iv.hItem = h;
                iv.mask = TVIF_TEXT;
                iv.pszText = buf;
                iv.cchTextMax = 512;
                TreeView_GetItem(a->hTree, &iv);
                return a->w2u(buf);
            };
            std::function<void(HTREEITEM, int)> walk = [&](HTREEITEM h, int d) {
                rep(std::string(d * 2, ' ') + itemText(h));
                for (HTREEITEM c = TreeView_GetChild(a->hTree, h); c; c = TreeView_GetNextSibling(a->hTree, c))
                    walk(c, d + 1);
            };
            HTREEITEM r = TreeView_GetRoot(a->hTree);
            if (r) walk(r, 0);
        };
        rep("tree:");
        dumpTree();
    }
    wchar_t sht[64] = L"";
    if (GetEnvironmentVariableW(L"MAPED_SHIPTEST", sht, 64) > 0) {
        auto walkAll = [&](auto&& self, HTREEITEM h, std::vector<std::string>& out) -> void {
            wchar_t buf[512] = {0};
            TVITEMW iv = {};
            iv.hItem = h;
            iv.mask = TVIF_TEXT;
            iv.pszText = buf;
            iv.cchTextMax = 512;
            TreeView_GetItem(a->hTree, &iv);
            out.push_back(a->w2u(buf));
            for (HTREEITEM c = TreeView_GetChild(a->hTree, h); c; c = TreeView_GetNextSibling(a->hTree, c))
                self(self, c, out);
        };
        std::vector<std::string> items;
        for (HTREEITEM r0 = TreeView_GetRoot(a->hTree); r0; r0 = TreeView_GetNextSibling(a->hTree, r0))
            walkAll(walkAll, r0, items);
        bool hasShips = false;
        for (auto& s : items) if (s == "Ships") hasShips = true;
        if (hasShips) rep("ok: Ships section present");
        else { rep("FAIL: no Ships section"); fails++; }
        int shipCount = 0;
        if (a->doc)
            for (Sec* s : a->systems())
                for (Sec* e : a->entitiesOf(s))
                    if (isShipBase(e->val("Base"))) shipCount++;
        rep("ship entities in map: " + std::to_string(shipCount));
        if (shipCount == 0) { rep("FAIL: no ship entities listed"); fails++; }
        if (a->doc) {
            std::vector<Issue> issues = validate(a->doc);
            int unknown = 0;
            for (auto& is : issues) {
                if (is.msg.find("unknown Base") != std::string::npos) { rep("[E] " + is.msg); unknown++; }
            }
            if (unknown) { rep("FAIL: unknown Base errors on mission map"); fails++; }
            else rep("ok: mission map passes Base validation");
        }
        rep(fails ? "RESULT: FAIL" : "RESULT: PASS");
        fclose(f);
        PostQuitMessage(0);
        return;
    }
    wchar_t newt[64] = L"";
    if (GetEnvironmentVariableW(L"MAPED_NEWTEST", newt, 64) > 0) {
        a->newDoc();
        if (!a->doc) { rep("FAIL: newDoc produced no doc"); fails++; }
        else {
            std::string nm = a->doc->root->val("MultiPlayerName");
            if (nm != "TestMap") { rep("FAIL: name is " + nm); fails++; }
            else rep("ok: newDoc name = TestMap");
            std::vector<Sec*> sys = a->systems();
            if (sys.size() != 1) { rep("FAIL: system count " + std::to_string(sys.size())); fails++; }
            else rep("ok: 1 system created");
            if (!sys.empty()) {
                std::vector<Sec*> ents = a->entitiesOf(sys[0]);
                int planets = 0, suns = 0;
                for (Sec* e : ents) {
                    if (e->val("Base") == "Planet" && atoi(e->val("Population").c_str()) > 0) planets++;
                    if (e->val("Base").find("Sun") != std::string::npos) suns++;
                }
                rep("entities: " + std::to_string(ents.size()) + " (planets " + std::to_string(planets) + ", suns " + std::to_string(suns) + ")");
                if (planets != 3 || suns != 1) { rep("FAIL: expected 3 home planets + 1 sun"); fails++; }
            }
            Sec* em = a->doc->root->sub("Empires");
            if (!em) { rep("FAIL: no Empires section"); fails++; }
            else {
                int ec = 0;
                for (Sec* e : em->secs)
                    if (e->name.rfind("Empire", 0) == 0 && e->name != "Empires") ec++;
                rep("empire blocks: " + std::to_string(ec) + " + specials");
            }
            std::vector<Issue> issues = validate(a->doc);
            int errs = 0;
            for (auto& is : issues) { if (is.error) { rep("[E] " + is.msg); errs++; } else rep("[W] " + is.msg); }
            if (errs) { rep("FAIL: new map has " + std::to_string(errs) + " validation errors"); fails++; }
            else rep("ok: new map validates clean");
            std::string out = serialize(a->doc);
            Doc* rd = nullptr;
            try { rd = parse(out); } catch (std::exception& e) { rep(std::string("FAIL: reparse: ") + e.what()); fails++; }
            if (rd) {
                rep("ok: new map serializes + reparses");
                delete rd;
            }
            std::string savePath = "C:\\Users\\Nova\\AppData\\Local\\Temp\\opencode\\maped_new_saved.inf";
            if (!a->save(savePath)) { rep("FAIL: new map save returned false"); fails++; }
            else rep("ok: new map saved (" + std::to_string(readFile(savePath).size()) + " bytes)");
            rep(fails ? "RESULT: FAIL" : "RESULT: PASS");
            fclose(f);
            PostQuitMessage(0);
            return;
        }
    }
    if (!a->doc || !a->doc->root) {
        rep("FAIL: no document");
    } else {
        Sec* planet = nullptr;
        for (Sec* s : a->systems()) {
            for (Sec* e : a->entitiesOf(s)) {
                if (e->val("Base") == "Planet" && atoi(e->val("Population").c_str()) > 0) { planet = e; break; }
            }
            if (planet) break;
        }
        if (!planet) {
            rep("FAIL: no populated planet found");
        } else {
            a->selectSec(planet);
            pump();
            rep("selected planet: " + planet->name + " pop=" + planet->val("Population"));
            int rowIdx = -1;
            for (int i = 0; i < (int)a->rows.size(); i++)
                if (a->rows[i].k && a->rows[i].k->name == "Population") { rowIdx = i; break; }
            if (rowIdx < 0) {
                rep("FAIL: Population row not in inspector");
                fails++;
            } else {
                App::setW(a->rows[rowIdx].ed, "4500");
                SendMessageW(a->hMain, WM_COMMAND, MAKEWPARAM(rowIdx + 1, EN_CHANGE), (LPARAM)a->rows[rowIdx].ed);                pump();
                if (planet->val("Population") != "4500") { rep("FAIL: live edit not committed"); fails++; }
                else rep("ok: live edit committed (Population=4500)");
                std::string s1 = serialize(a->doc);
                if (s1.find("Population=4500") == std::string::npos) { rep("FAIL: serialized output missing edit"); fails++; }
                else rep("ok: serialized output contains edit");
            }
            Sec* sys = a->sysOfEntity(planet);
            int before = (int)a->entitiesOf(sys).size();
            a->addEntity("Planet");
            if ((int)a->entitiesOf(sys).size() != before + 1) { rep("FAIL: addEntity did not insert"); fails++; }
            else rep("ok: addEntity inserted a planet");
            if (a->sel && a->sel->val("Base") == "Planet" && a->sel->val("Diameter") == "2000") {
                rep("ok: new planet defaults (Diameter=2000)");
            } else {
                rep("FAIL: new planet defaults wrong");
                fails++;
            }
            {
                std::string pname = planet->name;
                a->doUndo(false);
                pump();
                Sec* h = findByName(a->doc->root, pname);
                if (!h) { rep("FAIL: undo removed the original planet"); fails++; }
                else {
                    Sec* psys = a->sysOfEntity(h);
                    int cnt = (int)a->entitiesOf(psys).size();
                    if (cnt != before) { rep("FAIL: undo did not remove added entity (now " + std::to_string(cnt) + ")"); fails++; }
                    else rep("ok: undo removes the added entity");
                }
                a->doUndo(true);
                pump();
                h = findByName(a->doc->root, pname);
                if (!h) { rep("FAIL: redo lost the original planet"); fails++; }
                else {
                    Sec* psys = a->sysOfEntity(h);
                    int cnt = (int)a->entitiesOf(psys).size();
                    if (cnt != before + 1) { rep("FAIL: redo did not re-add entity (now " + std::to_string(cnt) + ")"); fails++; }
                    else rep("ok: redo re-adds the entity");
                }
                planet = findByName(a->doc->root, pname);
                if (!planet) { rep("FAIL: original planet missing after undo/redo"); fails++; }
            }
            Sec* moon = nullptr;
            for (Sec* s : a->systems()) {
                for (Sec* e : a->entitiesOf(s)) {
                    if (e->val("Base") == "PlanetMoon") { moon = e; break; }
                }
                if (moon) break;
            }
            if (!moon) {
                rep("warn: no moon to test OrbitRoll");
            } else {
                a->selectSec(moon);
                pump();
                bool hasRoll = false;
                for (auto& r : a->rows) if (r.fname == "OrbitRoll") hasRoll = true;
                if (!hasRoll) { rep("FAIL: moon inspector lacks OrbitRoll field"); fails++; }
                else {
                    int ri = -1;
                    for (int i = 0; i < (int)a->rows.size(); i++) if (a->rows[i].fname == "OrbitRoll") ri = i;
                    if (!moon->hasKey("OrbitRoll") && ri >= 0) {
                        App::setW(a->rows[ri].ed, "5");
                        SendMessageW(a->hMain, WM_COMMAND, MAKEWPARAM(ri + 1, EN_CHANGE), (LPARAM)a->rows[ri].ed);
                        pump();
                        if (moon->val("OrbitRoll") != "5") { rep("FAIL: OrbitRoll not created"); fails++; }
                        else rep("ok: typed value creates OrbitRoll");
                        App::setW(a->rows[ri].ed, "");
                        SendMessageW(a->hMain, WM_COMMAND, MAKEWPARAM(ri + 1, EN_CHANGE), (LPARAM)a->rows[ri].ed);
                        pump();
                        if (moon->hasKey("OrbitRoll")) { rep("FAIL: cleared OrbitRoll not removed"); fails++; }
                        else rep("ok: cleared field removes the line");
                    } else {
                        rep("ok: moon already has OrbitRoll (skipping create test)");
                    }
                }
            }
            {
                RECT cr;
                GetClientRect(a->hCanvas, &cr);
                int px = cr.right / 2 + 200, py = cr.bottom / 2 - 100;
                double expX = a->panX + (px - cr.right / 2.0) / a->zoom;
                double expY = a->panY - (py - cr.bottom / 2.0) / a->zoom;
                SendMessageW(a->hCanvas, WM_RBUTTONDOWN, MK_RBUTTON, MAKELPARAM(px, py));
                SendMessageW(a->hMain, WM_COMMAND, MAKEWPARAM(IDM_ADD_PLANET, 0), 0);
                pump();
                if (a->sel && a->sel->val("Base") == "Planet") {
                    std::vector<std::string> pv = a->sel->vals("Pos");
                    double dx = atof(pv[0].c_str()) - expX;
                    double dy = atof(pv[1].c_str()) - expY;
                    if (dx * dx + dy * dy < 4.0) rep("ok: RMB create placed planet at clicked position");
                    else { rep("FAIL: RMB create off target (dx=" + fmtN(dx) + " dy=" + fmtN(dy) + ")"); fails++; }
                } else { rep("FAIL: RMB create did not select a planet"); fails++; }
            }
            {
                std::string pname2 = planet->name;
                std::vector<JumpSpot> spots = collectJumpSpots(a);
                int pairs = 0, broken = 0;
                for (auto& sp : spots) { if (sp.kind == SPOT_PAIR) pairs++; else broken++; }
                rep("Galaxy routes: " + std::to_string(spots.size()) + " (" + std::to_string(pairs) + " pairs, " + std::to_string(broken) + " broken)");
                if (pairs == 0) { rep("FAIL: no jump pairs found"); fails++; }
                else rep("ok: jump pairs collected");
                a->addEntityAt("JumpNode", 30000, -30000);
                pump();
                std::vector<JumpSpot> spots2 = collectJumpSpots(a);
                int broken2 = 0;
                for (auto& sp : spots2) if (sp.kind == SPOT_BROKEN) broken2++;
                if (broken2 == broken + 1) rep("ok: new jump node with OtherNode=0 shows as broken spot");
                else { rep("FAIL: broken spot not collected (" + std::to_string(broken2) + " vs " + std::to_string(broken + 1) + ")"); fails++; }
                a->doUndo(false);
                pump();
                a->addEntityAt("Wreck1", 42000, -17000);
                pump();
                if (a->sel && a->sel->val("Base") == "Wreck1") {
                    std::vector<std::string> pv = a->sel->vals("Pos");
                    if (pv.size() >= 2 && atof(pv[0].c_str()) == 42000 && atof(pv[1].c_str()) == -17000)
                        rep("ok: addEntityAt placed wreck at clicked position");
                    else { rep("FAIL: addEntityAt position wrong (" + joinComma(pv) + ")"); fails++; }
                } else { rep("FAIL: addEntityAt did not select the wreck"); fails++; }
                int wrecksBefore = 0;
                for (Sec* s : a->systems())
                    for (Sec* e : a->entitiesOf(s))
                        if (e->val("Base") == "Wreck1") wrecksBefore++;
                a->doUndo(false);
                pump();
                int wrecksAfter = 0;
                for (Sec* s : a->systems())
                    for (Sec* e : a->entitiesOf(s))
                        if (e->val("Base") == "Wreck1") wrecksAfter++;
                if (wrecksAfter == wrecksBefore - 1) rep("ok: undo removes click-created entity");
                else { rep("FAIL: undo did not remove click-created entity"); fails++; }
                planet = findByName(a->doc->root, pname2);
                if (!planet) { rep("FAIL: original planet missing after click-create undo"); fails++; }
                moon = nullptr;
                for (Sec* s : a->systems()) {
                    for (Sec* e : a->entitiesOf(s)) {
                        if (e->val("Base") == "PlanetMoon") { moon = e; break; }
                    }
                    if (moon) break;
                }
            }
            Sec* em = a->doc->root->sub("Empires");
            Sec* e1 = em ? em->sub("Empire1") : nullptr;
            if (!e1) { rep("FAIL: no Empire1"); fails++; }
            else {
                a->selectSec(e1);
                pump();
                bool hasAIMode = false, hasSpy = false, hasNeutral = false;
                for (auto& r : a->rows) {
                    if (r.fname == "AIMode") hasAIMode = true;
                    if (r.fname == "MaxSpyGroupNr") hasSpy = true;
                    if (r.fname == "Neutral") hasNeutral = true;
                }
                if (hasAIMode && hasSpy) rep("ok: Empire1 shows full empire field set");
                else { rep("FAIL: Empire1 field set incomplete"); fails++; }
                if (!hasNeutral) { rep("FAIL: Empire1 lacks Neutral (unified list)"); fails++; }
                else rep("ok: Empire1 shows Neutral (unified list)");
                a->selectSec(em->sub("NONE"));
                pump();
                bool hasMoney = false, hasAIMode2 = false, hasTeam = false;
                for (auto& r : a->rows) {
                    if (r.fname == "Money") hasMoney = true;
                    if (r.fname == "AIMode") hasAIMode2 = true;
                    if (r.fname == "Team") hasTeam = true;
                }
                if (hasMoney && hasAIMode2 && hasTeam) rep("ok: NONE empire uses the same unified field set");
                else { rep("FAIL: NONE empire field set not unified"); fails++; }
                for (auto& r : a->rows) {
                    if (r.fname == "Base") {
                        wchar_t cls[64] = L"";
                        GetClassNameW(r.ed, cls, 64);
                        if (wcscmp(cls, L"Edit") != 0) { rep("FAIL: empire Base not a plain edit"); fails++; }
                        else {
                            LONG st = GetWindowLongPtrW(r.ed, GWL_STYLE);
                            if ((st & ES_READONLY) && a->getW(r.ed) == "Empire") rep("ok: empire Base is fixed read-only Empire");
                            else { rep("FAIL: empire Base not fixed/readonly"); fails++; }
                        }
                    }
                }
                Sec* astEnt = nullptr;
                for (Sec* s : a->systems())
                    for (Sec* e : a->entitiesOf(s))
                        if (e->val("Base").rfind("Asteroida", 0) == 0) { astEnt = e; break; }
                if (astEnt) {
                    a->selectSec(astEnt);
                    pump();
                    for (auto& r : a->rows) {
                        if (r.fname != "Base") continue;
                        int cnt = (int)SendMessageW(r.ed, CB_GETCOUNT, 0, 0);
                        bool allOk = true;
                        for (int i = 0; i < cnt; i++) {
                            wchar_t buf[128] = L"";
                            SendMessageW(r.ed, CB_GETLBTEXT, i, (LPARAM)buf);
                            std::string b = a->w2u(buf);
                            if (catOf(b) != "asteroid") allOk = false;
                        }
                        if (cnt > 0 && allOk) rep("ok: asteroid Base combo limited to asteroids/mineables (" + std::to_string(cnt) + ")");
                        else { rep("FAIL: asteroid Base combo not limited (cnt=" + std::to_string(cnt) + ")"); fails++; }
                    }
                } else { rep("warn: no asteroid entity to test"); }
                {
                    int expected = 0;
                    Sec* psys = a->sysOfEntity(planet);
                    std::vector<std::string> names;
                    for (Sec* e : a->entitiesOf(psys)) {
                        if (e==planet) continue;
                        std::string b = canonicalBase(e->val("Base"));
                        if (b.find("Sun") == std::string::npos && b != "Planet" && b != "PlanetMoon") continue;
                        addUnique(names, e->name);
                    }
                    expected = (int)names.size();
                    for (auto& r : a->rows) {
                        if (r.fname != "OrbitsAround") continue;
                        int cnt = (int)SendMessageW(r.ed, CB_GETCOUNT, 0, 0);
                        if (cnt == expected) rep("ok: OrbitsAround limited to suns/planets/moons (" + std::to_string(cnt) + " options, no duplicates)");
                        else { rep("FAIL: OrbitsAround options " + std::to_string(cnt) + " expected " + std::to_string(expected)); fails++; }
                    }
                    int suns = 0;
                    for (Sec* e : a->entitiesOf(psys))
                        if (e->val("Base").find("Sun") != std::string::npos) suns++;
                    a->selectSec(psys);
                    pump();
                    for (auto& r : a->rows) {
                        if (r.fname != "Sun") continue;
                        int cnt = (int)SendMessageW(r.ed, CB_GETCOUNT, 0, 0);
                        if (cnt == suns) rep("ok: Sun field lists exactly the system suns (" + std::to_string(cnt) + ")");
                        else { rep("FAIL: Sun field " + std::to_string(cnt) + " expected " + std::to_string(suns)); fails++; }
                    }
                    int empCnt = 0;
                    Sec* ems = a->doc->root->sub("Empires");
                    bool hasNONE = false;
                    for (Sec* s : ems->secs) {
                        empCnt++;
                        if (s->name == "NONE") hasNONE = true;
                    }
                    a->selectSec(planet);
                    pump();
                    for (auto& r : a->rows) {
                        if (r.fname != "Owner") continue;
                        int cnt = (int)SendMessageW(r.ed, CB_GETCOUNT, 0, 0);
                        int expOwner = empCnt + (hasNONE ? 0 : 1);
                        if (cnt == expOwner) rep("ok: Owner lists only map empires (" + std::to_string(cnt) + ")");
                        else { rep("FAIL: Owner combo " + std::to_string(cnt) + " expected " + std::to_string(expOwner)); fails++; }
                    }
                    Sec* ptSec = a->doc->root->sub("Planet types");
                    if (ptSec && !ptSec->secs.empty()) {
                        a->selectSec(ptSec->secs[0]);
                        pump();
                        for (auto& r : a->rows) {
                            if (r.fname != "Base") continue;
                            wchar_t cls[64] = L"";
                            GetClassNameW(r.ed, cls, 64);
                            LONG st = GetWindowLongPtrW(r.ed, GWL_STYLE);
                            if (wcscmp(cls, L"Edit") == 0 && (st & ES_READONLY)) rep("ok: PlanetType Base is fixed");
                            else { rep("FAIL: PlanetType Base selectable"); fails++; }
                        }
                    }
                    if (astEnt) {
                        a->selectSec(astEnt);
                        pump();
                        int baseIdx = -1;
                        for (int i = 0; i < (int)a->rows.size(); i++)
                            if (a->rows[i].fname == "Base") baseIdx = i;
                        if (baseIdx < 0) { rep("FAIL: no Base row"); fails++; }
                        else {
                            SendMessageW(a->rows[baseIdx].ed, WM_SETTEXT, 0, (LPARAM)L"MineableAsteroid1");
                            SendMessageW(a->hMain, WM_COMMAND, MAKEWPARAM(baseIdx + 1, CBN_SELCHANGE), (LPARAM)a->rows[baseIdx].ed);
                            pump();
                            bool hasCap = false;
                            for (auto& r : a->rows) if (r.fname == "Capacity") hasCap = true;
                            if (astEnt->val("Base") == "MineableAsteroid1" && hasCap) rep("ok: base switch to mineable shows Capacity field");
                            else { rep("FAIL: base switch did not refresh fields"); fails++; }
                            SendMessageW(a->rows[baseIdx].ed, WM_SETTEXT, 0, (LPARAM)L"Asteroida2");
                            SendMessageW(a->hMain, WM_COMMAND, MAKEWPARAM(baseIdx + 1, CBN_SELCHANGE), (LPARAM)a->rows[baseIdx].ed);
                            pump();
                        }
                    }
                }
                a->selectSec(moon ? moon : planet);
            }
            bool planetHasRoll = false;
            a->selectSec(planet);
            pump();
            for (auto& r : a->rows) if (r.fname == "OrbitRoll") planetHasRoll = true;
            if (planetHasRoll) rep("ok: Planet shows OrbitRoll field");
            else { rep("FAIL: Planet lacks OrbitRoll"); fails++; }
            {
                for (auto& r : a->rows) {
                    if (r.fname == "Base" || r.fname == "Type" || r.fname == "Owner") {
                        wchar_t cls[64] = L"";
                        GetClassNameW(r.ed, cls, 64);
                        std::string c = a->w2u(cls);
                        if (c == "ComboBox") {
                            int n = (int)SendMessageW(r.ed, CB_GETCOUNT, 0, 0);
                            if (n > 0) rep("ok: " + r.fname + " is a combo with " + std::to_string(n) + " items");
                            else { rep("FAIL: " + r.fname + " combo empty"); fails++; }
                            bool sorted = true;
                            std::string prev = "";
                            for (int i = 0; i < n; i++) {
                                wchar_t buf[128] = L"";
                                SendMessageW(r.ed, CB_GETLBTEXT, i, (LPARAM)buf);
                                std::string cur = a->w2u(buf);
                                if (i > 0 && cur < prev) sorted = false;
                                prev = cur;
                            }
                            if (sorted) rep("ok: " + r.fname + " options sorted alphabetically");
                            else { rep("FAIL: " + r.fname + " options not sorted"); fails++; }
                        } else {
                            rep("FAIL: " + r.fname + " is not a combo (" + c + ")");
                            fails++;
                        }
                    }
                }
                bool hasFighter = false;
                for (auto& b : g_cat.bases) if (b == "_H_P_Fighter") hasFighter = true;
                if (hasFighter) rep("ok: game scan found ship bases");
                else { rep("FAIL: game scan missing ship bases"); fails++; }
                rep("catalog: " + std::to_string(g_cat.bases.size()) + " bases, " + std::to_string(g_cat.formations.size()) + " formations, " + std::to_string(g_cat.owners.size()) + " owners");
                for (size_t ri = 0; ri < a->rows.size(); ri++) {
                    auto& r = a->rows[ri];
                    if (r.fname != "Base") continue;
                    RECT rr, dr, rr2;
                    GetWindowRect(r.ed, &rr);
                    SendMessageW(r.ed, CB_SHOWDROPDOWN, TRUE, 0);
                    GetWindowRect(r.ed, &rr2);
                    SendMessageW(r.ed, CB_GETDROPPEDCONTROLRECT, 0, (LPARAM)&dr);
                    SendMessageW(r.ed, CB_SHOWDROPDOWN, FALSE, 0);
                    int cnt = (int)SendMessageW(r.ed, CB_GETCOUNT, 0, 0);
                    rep("Base combo window h=" + std::to_string(rr.bottom - rr.top) + " after-drop h=" + std::to_string(rr2.bottom - rr2.top) + " dropped h=" + std::to_string(dr.bottom - dr.top));
                    if (dr.bottom - dr.top > rr.bottom - rr.top)
                        rep("ok: Base combo dropdown opens (" + std::to_string(dr.bottom - dr.top) + "px list, " + std::to_string(cnt) + " items)");
                    else { rep("FAIL: Base combo dropdown does not open (" + std::to_string(dr.bottom - dr.top) + ")"); fails++; }
                }
                int empBefore = 0;
                {
                    Sec* em = a->doc->root->sub("Empires");
                    for (Sec* s : em->secs) if (s->name.rfind("Empire", 0) == 0) empBefore++;
                }
                a->addEmpire();
                pump();
                int maxN = 0;
                std::string newEmp;
                Sec* em = a->doc->root->sub("Empires");
                for (Sec* s : em->secs)
                    if (s->name.rfind("Empire", 0) == 0 && s->name.size() > 6) {
                        int v = atoi(s->name.c_str() + 6);
                        if (v > maxN) { maxN = v; newEmp = s->name; }
                    }
                if (maxN == empBefore + 1) rep("ok: addEmpire created " + newEmp);
                else { rep("FAIL: addEmpire wrong (maxN=" + std::to_string(maxN) + ")"); fails++; }
                bool inPN = false;
                for (auto& p : a->doc->root->vals("PlayerEmpireName")) if (p == newEmp) inPN = true;
                if (inPN) rep("ok: new empire added to PlayerEmpireName");
                else { rep("FAIL: PlayerEmpireName not updated"); fails++; }
                a->selectSec(planet);
                pump();
                bool ownerHasNew = false;
                for (auto& r : a->rows) {
                    if (r.fname != "Owner") continue;
                    int cnt = (int)SendMessageW(r.ed, CB_GETCOUNT, 0, 0);
                    for (int i = 0; i < cnt; i++) {
                        wchar_t buf[128] = L"";
                        SendMessageW(r.ed, CB_GETLBTEXT, i, (LPARAM)buf);
                        if (a->w2u(buf) == newEmp) ownerHasNew = true;
                    }
                }
                if (ownerHasNew) rep("ok: Owner dropdown lists the new empire");
                else { rep("FAIL: Owner dropdown missing new empire"); fails++; }
            }
            {
                a->selectSec(planet);
                pump();
                Sec* psys = a->sysOfEntity(planet);
                int beforePaste = (int)a->entitiesOf(psys).size();
                a->copySel();
                a->pasteSel();
                pump();
                if ((int)a->entitiesOf(psys).size() != beforePaste + 1) { rep("FAIL: paste did not insert"); fails++; }
                else {
                    if (a->sel && a->sel->name == planet->name + "_copy" && a->sel->val("Base") == planet->val("Base"))
                        rep("ok: paste created " + a->sel->name);
                    else { rep("FAIL: paste id/base wrong"); fails++; }
                    a->pasteSel();
                    pump();
                    if (a->sel && a->sel->name == planet->name + "_copy2") rep("ok: second paste gets unique id");
                    else { rep("FAIL: second paste id not unique"); fails++; }
                }
                {
                    a->selectSec(planet);
                    pump();
                    std::vector<std::string> p0 = planet->vals("Pos");
                    double ex = atof(p0[0].c_str()), ey = atof(p0[1].c_str());
                    RECT cr;
                    GetClientRect(a->hCanvas, &cr);
                    int sx = (int)(cr.right / 2.0 + (ex - a->panX) * a->zoom);
                    int sy = (int)(cr.bottom / 2.0 + (a->panY - ey) * a->zoom);
                    SendMessageW(a->hCanvas, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(sx, sy));
                    for (int i = 1; i <= 5; i++)
                        SendMessageW(a->hCanvas, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(sx + i * 10, sy));
                    SendMessageW(a->hCanvas, WM_LBUTTONUP, 0, MAKELPARAM(sx + 50, sy));
                    pump();
                    std::vector<std::string> p1 = planet->vals("Pos");
                    double nx = atof(p1[0].c_str());
                    double moved = nx - ex;
                    if (moved > 40 / a->zoom / 2 && moved < 60 / a->zoom * 2) rep("ok: canvas drag moved the planet (dx=" + fmtN(moved) + ")");
                    else { rep("FAIL: canvas drag moved dx=" + fmtN(moved)); fails++; }
                    RECT cr2;
                    GetClientRect(a->hCanvas, &cr2);
                    SendMessageW(a->hCanvas, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(10, 10));
                    SendMessageW(a->hCanvas, WM_LBUTTONUP, 0, MAKELPARAM(10, 10));
                    pump();
                    std::vector<std::string> p2 = planet->vals("Pos");
                    double nx2 = atof(p2[0].c_str());
                    if (nx2 == nx) rep("ok: position sticks after next click");
                    else { rep("FAIL: position reset on next click (" + fmtN(nx2) + " vs " + fmtN(nx) + ")"); fails++; }
                }
            }
            std::string out = serialize(a->doc);
            Doc* rd;
            try {
                rd = parse(out);
            } catch (std::exception& e) {
                rep(std::string("FAIL: reparse: ") + e.what());
                rd = nullptr;
                fails++;
            }
            if (rd) {
                rep("ok: edited doc reparses");
                std::vector<Issue> issues = validate(rd);
                int errs = 0;
                for (auto& is : issues) {
                    rep(std::string(is.error ? "[E] " : "[W] ") + is.msg);
                    if (is.error) errs++;
                }
                rep("validation errors after edits: " + std::to_string(errs));
                if (errs) fails++;
                delete rd;
            }
            auto stock=stockFriends();
            Sec* tpl = stock?stock->root->sub("Planet types"):nullptr;
            if (!tpl || tpl->secs.empty()) { rep("FAIL: template [Planet types] extraction"); fails++; }
            else rep("ok: template [Planet types] extracted (" + std::to_string(tpl->secs.size()) + " types)");
            std::string savePath = "C:\\Users\\Nova\\AppData\\Local\\Temp\\opencode\\maped_saved.inf";
            if (!a->save(savePath)) { rep("FAIL: save returned false"); fails++; }
            else {
                std::string saved = readFile(savePath);
                if (saved.find("Population=4500") == std::string::npos) { rep("FAIL: saved file missing edit"); fails++; }
                else rep("ok: saved file contains edit");
                if (isBinaryInf(saved)) { rep("FAIL: saved file is binary"); fails++; }
                Doc* rr = parse(saved);
                rep("ok: saved file reparses");
                delete rr;
            }
            {
                SendMessageW(a->chkSysOnly, BM_SETCHECK, BST_CHECKED, 0);
                SendMessageW(a->hMain, WM_COMMAND, MAKEWPARAM(IDC_SYSVIEWCHK, BN_CLICKED), (LPARAM)a->chkSysOnly);
                pump();
                auto walk2 = [&](auto&& self, HTREEITEM h, std::vector<std::string>& items) -> void {
                    wchar_t buf[512] = {0};
                    TVITEMW iv = {};
                    iv.hItem = h;
                    iv.mask = TVIF_TEXT;
                    iv.pszText = buf;
                    iv.cchTextMax = 512;
                    TreeView_GetItem(a->hTree, &iv);
                    items.push_back(a->w2u(buf));
                    for (HTREEITEM c = TreeView_GetChild(a->hTree, h); c; c = TreeView_GetNextSibling(a->hTree, c))
                        self(self, c, items);
                };
                std::vector<std::string> items;
                for (HTREEITEM r0 = TreeView_GetRoot(a->hTree); r0; r0 = TreeView_GetNextSibling(a->hTree, r0))
                    walk2(walk2, r0, items);
                bool hasSuns = false, hasEmpires = false, hasMap = false;
                for (size_t i = 0; i < items.size(); i++) {
                    if (items[i] == "Suns") hasSuns = true;
                    if (items[i] == "Empires") hasEmpires = true;
                    if (items[i].rfind("Map:", 0) == 0) hasMap = true;
                }
                if (hasSuns && !hasEmpires && !hasMap) rep("ok: sys-only view shows current system groups only");
                else { rep("FAIL: sys-only view wrong (suns=" + std::to_string(hasSuns) + " emp=" + std::to_string(hasEmpires) + " map=" + std::to_string(hasMap) + ")"); fails++; }
                int expected=0,listed=0;
                for (auto* e:a->entitiesOf(a->curSys)) if (lower(e->val("Base")).rfind("microasteroids",0)==0) ++expected;
                bool environment=false;
                for (auto it=TreeView_GetRoot(a->hTree);it;it=TreeView_GetNextSibling(a->hTree,it)) {
                    auto ref=a->t2o.at(it);
                    if (ref.kind==2) {
                        wchar_t buf[64]={}; TVITEMW tv{};
                        tv.hItem=it; tv.mask=TVIF_TEXT; tv.pszText=buf; tv.cchTextMax=ARRAYSIZE(buf);
                        TreeView_GetItem(a->hTree,&tv);
                        environment=wcscmp(buf,L"Environment")==0;
                    } else if (environment && ref.kind==0 && lower(((Sec*)ref.p)->val("Base")).rfind("microasteroids",0)==0) ++listed;
                }
                if (!expected) rep("No micro asteroids in current system");
                else if (listed==expected) rep("ok: micro asteroids listed under Environment: "+std::to_string(listed));
                else { rep("FAIL: micro asteroids not in Environment section"); fails++; }
                SendMessageW(a->chkSysOnly, BM_SETCHECK, BST_UNCHECKED, 0);
                SendMessageW(a->hMain, WM_COMMAND, MAKEWPARAM(IDC_SYSVIEWCHK, BN_CLICKED), (LPARAM)a->chkSysOnly);
                pump();
                items.clear();
                for (HTREEITEM r0 = TreeView_GetRoot(a->hTree); r0; r0 = TreeView_GetNextSibling(a->hTree, r0))
                    walk2(walk2, r0, items);
                hasEmpires = false;
                for (auto& s : items) if (s == "Empires") hasEmpires = true;
                if (hasEmpires) rep("ok: hierarchy view restored");
                else { rep("FAIL: hierarchy view not restored"); fails++; }
            }
            {
                std::vector<Sec*> sysList = a->systems();
                if (sysList.size() >= 2) {
                    Sec* victim = sysList.back();
                    HTREEITEM firstSysItem = TreeView_GetRoot(a->hTree);
                    TreeView_Expand(a->hTree, firstSysItem, TVE_EXPAND);
                    for (HTREEITEM c = TreeView_GetChild(a->hTree, firstSysItem); c; c = TreeView_GetNextSibling(a->hTree, c)) {
                        wchar_t buf[256] = L"";
                        TVITEMW iv = {};
                        iv.hItem = c;
                        iv.mask = TVIF_TEXT;
                        iv.pszText = buf;
                        iv.cchTextMax = 256;
                        TreeView_GetItem(a->hTree, &iv);
                        if (a->w2u(buf) == victim->name) { TreeView_Expand(a->hTree, c, TVE_EXPAND); break; }
                    }
                    int before = (int)sysList.size();
                    a->curSys = victim;
                    a->selectSec(victim);
                    pump();
                    a->deleteNode(victim);
                    pump();
                    std::vector<Sec*> after = a->systems();
                    if ((int)after.size() == before - 1) rep("ok: system deleted");
                    else { rep("FAIL: system not deleted"); fails++; }
                    if (a->curSys && a->curSys != victim) rep("ok: curSys valid after system delete");
                    else { rep("FAIL: curSys dangling after delete"); fails++; }
                    if (TreeView_GetCount(a->hTree) > 0) rep("ok: tree rebuilt after system delete");
                    else { rep("FAIL: tree empty after delete"); fails++; }
                    bool anyExpanded = false;
                    HTREEITEM r0 = TreeView_GetRoot(a->hTree);
                    if (r0 && (TreeView_GetItemState(a->hTree, r0, TVIS_EXPANDED) & TVIS_EXPANDED)) anyExpanded = true;
                    if (anyExpanded) rep("ok: expansion preserved after delete");
                    else { rep("FAIL: list collapsed after delete"); fails++; }
                } else {
                    rep("warn: too few systems for delete test");
                }
            }
        }
    }
    rep(fails ? "RESULT: FAIL" : "RESULT: PASS");
    fclose(f);
    PostQuitMessage(0);
}
}
