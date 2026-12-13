#include "gui.hpp"
#include "validate.hpp"
#include <commdlg.h>
#include <windowsx.h>
#include <functional>
#include <algorithm>
#include <fstream>
#include <sstream>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <set>

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "comdlg32.lib")

namespace hmap {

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
    IDC_TREE = 100, IDC_CANVAS, IDC_STATUS, IDC_SYSTEMCOMBO, IDC_INFO, IDC_SYSVIEWCHK,
    ID_TOOL_NEW = 200, ID_TOOL_OPEN, ID_TOOL_SAVE, ID_TOOL_UNDO, ID_TOOL_REDO, ID_TOOL_DEL,
    ID_TOOL_PLANET, ID_TOOL_SUN, ID_TOOL_AST, ID_TOOL_WRECK, ID_TOOL_JUMP, ID_TOOL_ROUTE, ID_TOOL_EMPIRE, ID_TOOL_DEPLOY,
    IDM_NEW = 1000, IDM_OPEN, IDM_SAVE, IDM_SAVEAS, IDM_DEPLOY, IDM_EXIT,
    IDM_UNDO, IDM_REDO, IDM_DEL, IDM_COPY, IDM_PASTE,
    IDM_ADD_PLANET, IDM_ADD_SUN, IDM_ADD_AST, IDM_ADD_WRECK, IDM_ADD_JUMP, IDM_ADD_ROUTE, IDM_ADD_EMPIRE,
    IDM_VALIDATE, IDM_ABOUT,
    IDM_JUMP_SPOTS = 1040,
    IDM_T_EXPAND = 1100, IDM_T_COLLAPSE, IDM_T_EXPANDALL, IDM_T_COLLAPSEALL, IDM_T_DEL,
    IDB_ROWDEL = 5000,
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

static std::string lower(const std::string& s) {
    std::string o = s;
    for (auto& c : o) c = (char)tolower((unsigned char)c);
    return o;
}

static std::string shortSys(const std::string& n) {
    size_t sp = n.find(" system");
    return sp == std::string::npos ? n : n.substr(0, sp);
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

static COLORREF ownerColor(const std::string& o) {
    if (o == "Empire1") return RGB(225, 90, 70);
    if (o == "Empire2") return RGB(90, 195, 90);
    if (o == "Empire3") return RGB(95, 115, 225);
    if (o == "Empire4") return RGB(230, 200, 60);
    if (o == "Empire5") return RGB(230, 130, 60);
    if (o == "Empire6") return RGB(190, 90, 220);
    if (o.empty() || o == "NONE") return RGB(145, 145, 145);
    return hsv((double)(std::hash<std::string>{}(o) % 360), 0.7, 0.85);
}

static int glyphR(const std::string& base) {
    if (base.find("Sun") != std::string::npos) return 13;
    if (base == "Planet") return 9;
    if (base == "PlanetMoon") return 5;
    if (base == "JumpNode") return 8;
    if (base.rfind("MicroAsteroids", 0) == 0) return 11;
    if (base.rfind("MineableAsteroid", 0) == 0) return 6;
    if (base.rfind("Asteroida", 0) == 0) return 4;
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
    std::wstring w = App::u2w(path);
    FILE* f = _wfopen(w.c_str(), L"wb");
    if (!f) return false;
    bool ok = fwrite(content.data(), 1, content.size(), f) == content.size();
    fclose(f);
    return ok;
}

static bool fileExists(const std::string& p) {
    return GetFileAttributesW(App::u2w(p).c_str()) != INVALID_FILE_ATTRIBUTES;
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
        if (s->name != "HyperSpace") out.push_back(s);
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

void App::collectEnts(Sec* sys, std::vector<Ent>& out) {
    if (!sys) return;
    Sec* ents = sys->sub("Entities");
    if (!ents) return;
    for (Sec* e : ents->secs) {
        Ent en;
        en.sec = e;
        en.id = e->name;
        en.base = e->val("Base");
        en.owner = e->val("Owner");
        Sec* nm = e->sub("Name");
        if (nm) en.name = nm->val("english");
        std::vector<std::string> p = e->vals("Pos");
        if (p.size() >= 3) {
            en.x = (float)atof(p[0].c_str());
            en.y = (float)atof(p[1].c_str());
            en.z = (float)atof(p[2].c_str());
        }
        en.sc = (float)atof(e->val("Scale").c_str());
        if (en.sc <= 0) en.sc = 1;
        out.push_back(en);
    }
}

Sec* App::pickEntity(const std::vector<Ent>& ents, POINT pt) {
    RECT rc;
    GetClientRect(hCanvas, &rc);
    double wx = panX + (pt.x - rc.right / 2.0) / zoom;
    double wy = panY - (pt.y - rc.bottom / 2.0) / zoom;
    Sec* best = nullptr;
    double bestD = 1e18;
    for (auto& e : ents) {
        if (e.base.find("Background") == 0 || e.base == "HyperSpaceBack") continue;
        double dx = (e.x - wx) * zoom, dy = (e.y - wy) * zoom;
        double d = sqrt(dx * dx + dy * dy);
        double r = glyphR(e.base) + 6.0;
        if (d < r && d < bestD) { bestD = d; best = e.sec; }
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

void App::updateStatus() {
    if (!hStatus) return;
    bool hasDoc = doc != nullptr;
    for (HWND b : {hBtnPlanet, hBtnSun, hBtnAst, hBtnWreck, hBtnJump, hBtnRoute, hBtnEmpire, hBtnValidate, hBtnJumpSpots})
        if (b) EnableWindow(b, hasDoc);
    if (!doc) {
        SendMessageW(hStatus, SB_SETTEXTW, 0, (LPARAM)L"No map loaded");
        SendMessageW(hStatus, SB_SETTEXTW, 1, (LPARAM)L"File > New map or Open");
        SendMessageW(hStatus, SB_SETTEXTW, 2, (LPARAM)L"");
        return;
    }
    std::string s1 = filePath.empty() ? "Untitled" : filePath;
    std::string s2;
    if (curSys) {
        s2 = "System: " + shortSys(curSys->name) + "  Entities: " + std::to_string(entitiesOf(curSys).size());
    }
    char z[32];
    snprintf(z, sizeof(z), "Zoom: %.3f", zoom);
    std::string s3 = z;
    SendMessageW(hStatus, SB_SETTEXTW, 0, (LPARAM)u2w(s1).c_str());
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
    auto& from = redoMode ? redo : undo;
    auto& to = redoMode ? undo : redo;
    if (from.empty()) return;
    std::string s = from.back();
    std::vector<int> sp = sel ? sel->path() : std::vector<int>();
    std::string sk = selKey ? selKey->name : "";
    from.pop_back();
    to.push_back(serialize(doc));
    if (to.size() > 100) to.erase(to.begin());
    Doc* nd;
    try {
        nd = parse(s);
    } catch (std::exception& e) {
        MessageBoxA(hMain, e.what(), "Undo failed", MB_ICONERROR);
        return;
    }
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

void App::syncRows() {
    if (updating) return;
    for (auto& r : rows) {
        if (r.fname != "Pos" || !r.owner) continue;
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
    }
}

void App::flushRows(bool recordUndo) {
    if (updating || !doc) return;
    bool chg = false;
    for (auto& r : rows) {
        if (r.fname.empty() || !r.owner) continue;
        std::string sn = r.fname, kn = r.fname;
        size_t dot = r.fname.find('.');
        if (dot != std::string::npos) { sn = r.fname.substr(0, dot); kn = r.fname.substr(dot + 1); }
        Sec* t = dot == std::string::npos ? r.owner : r.owner->sub(sn);
        std::vector<std::string> cur;
        if (t) {
            Key* k = t->key(kn);
            if (k) for (auto& v : k->vals) cur.push_back(v.s);
        }
        if (joinComma(cur) != trim(getW(r.ed))) { chg = true; break; }
    }
    if (chg && recordUndo) pushUndo();
    for (auto& r : rows) {
        if (r.fname.empty() || !r.owner) continue;
        std::string sn = r.fname, kn = r.fname;
        size_t dot = r.fname.find('.');
        if (dot != std::string::npos) { sn = r.fname.substr(0, dot); kn = r.fname.substr(dot + 1); }
        Sec* t = dot == std::string::npos ? r.owner : r.owner->sub(sn);
        std::vector<std::string> cur;
        if (t) {
            Key* k = t->key(kn);
            if (k) for (auto& v : k->vals) cur.push_back(v.s);
        }
        std::string text = trim(getW(r.ed));
        if (joinComma(cur) == text) continue;
        if (kn == "Base") baseChanged = true;
        if (text.empty()) {
            if (t && t->key(kn)) t->delKey(kn);
        } else {
            if (!t) t = r.owner->addSub(sn);
            t->setVals(kn, splitComma(text));
            if (kn == "Diameter") {
                std::string b = r.owner->val("Base");
                if (b == "Planet" || b == "PlanetMoon") {
                    double d = atof(text.c_str());
                    if (d > 0) {
                        std::string sc = fmtN(d / 200.0);
                        r.owner->setVals("Scale", {sc, sc, sc});
                    }
                }
            }
        }
    }
    if (chg) {
        for (auto& r : rows)
            if (!r.fname.empty() && r.owner) {
                for (Sec* x = r.owner; x; x = x->parent) updateLabel(x);
            }
        refreshCanvas();
        updateStatus();
    }
    liveDirty = false;
}

static bool isShipBase(const std::string& b);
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
    f.push_back("Scale");
    f.push_back("Name.english");
    return f;
}

static std::vector<std::string> systemFields(bool hyper) {
    std::vector<std::string> f = {"Base", "Ambient", "Sun"};
    if (hyper) f.push_back("Real");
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
    for (auto& r : rows) {
        if (r.lbl) DestroyWindow(r.lbl);
        if (r.ed) DestroyWindow(r.ed);
        if (r.del) DestroyWindow(r.del);
    }
    rows.clear();
    if (!hIns || !doc) return;
    std::vector<std::string> fields;
    Sec* baseOwner = nullptr;
    if (selKey && selKeyOwner) {
        fields.push_back(selKey->name);
        baseOwner = selKeyOwner;
    } else if (sel) {
        baseOwner = sel;
        bool isEnt = sel->hasKey("Base") && sel->parent && sel->parent->name == "Entities";
        if (isEnt) fields = entityFields(sel->val("Base"));
        else if (sel->val("Base") == "SolarSystem") fields = systemFields(sel->name == "HyperSpace");
        else if (sel->parent && sel->parent->name == "Empires") fields = empireFields(sel->name);
        else for (auto& k : sel->keys) fields.push_back(k.name);
    } else {
        baseOwner = doc->root;
        fields = headerFields();
    }
    for (size_t i = 0; i < fields.size(); i++) {
        Row r;
        r.fname = fields[i];
        r.owner = baseOwner;
        r.disp = fields[i] == "Name.english" ? "Name(english)" : fields[i];
        std::string sn = fields[i], kn = fields[i];
        size_t dot = fields[i].find('.');
        if (dot != std::string::npos) { sn = fields[i].substr(0, dot); kn = fields[i].substr(dot + 1); }
        Sec* t = dot == std::string::npos ? baseOwner : baseOwner->sub(sn);
        if (t) {
            Key* k = t->key(kn);
            if (k) r.k = k;
        }
        r.lbl = CreateWindowExW(0, L"STATIC", u2w(r.disp).c_str(),
            WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX, 8, 8 + (int)i * 28, 138, 24, hIns, nullptr, inst, nullptr);
        SetWindowLongPtrW(r.lbl, GWL_STYLE, GetWindowLongPtrW(r.lbl, GWL_STYLE) | SS_CENTERIMAGE | SS_ENDELLIPSIS);
        std::vector<std::string> opts = optionsFor(this, fields[i], baseOwner);
        bool isEnt = baseOwner && baseOwner->parent && baseOwner->parent->name == "Entities";
        bool fixedBase = fields[i] == "Base" && !isEnt;
        if (!opts.empty()) {
            r.ed = CreateWindowExW(0, WC_COMBOBOXW, L"", WS_CHILD | WS_VISIBLE | CBS_DROPDOWN | CBS_AUTOHSCROLL | WS_VSCROLL | WS_TABSTOP, 150, 8 + (int)i * 28, 190, 24, hIns, (HMENU)(INT_PTR)(i + 1), inst, nullptr);
            for (auto& o : opts) SendMessageW(r.ed, CB_ADDSTRING, 0, (LPARAM)u2w(o).c_str());
        } else {
            DWORD st = WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | WS_TABSTOP | WS_BORDER;
            if (fixedBase) st |= ES_READONLY;
            r.ed = CreateWindowExW(0, WC_EDITW, L"", st, 150, 8 + (int)i * 28, 190, 24, hIns, (HMENU)(INT_PTR)(i + 1), inst, nullptr);
        }
        if (fixedBase) SendMessageW(r.ed, EM_SETREADONLY, TRUE, 0);
        if (r.k) {
            std::vector<std::string> cur;
            for (auto& v : r.k->vals) cur.push_back(v.s);
            setW(r.ed, joinComma(cur));
        }
        r.del = CreateWindowExW(0, L"BUTTON", L"x", WS_CHILD | WS_VISIBLE | WS_TABSTOP, 344, 8 + (int)i * 28, 28, 24, hIns, (HMENU)(INT_PTR)(IDB_ROWDEL + i), inst, nullptr);
        if (!r.k) ShowWindow(r.del, SW_HIDE);
        for (HWND c : {r.lbl, r.ed, r.del}) SendMessageW(c, WM_SETFONT, (WPARAM)hFont, TRUE);
        rows.push_back(std::move(r));
    }
    SetWindowTextW(lblInfo, u2w(!doc ? "No map loaded. Use File > New map / Open." : (sel ? ("Section: " + sel->name) : "Map properties")).c_str());
    SendMessageW(hMain, WM_SIZE, 0, 0);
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
    return b == "ShipSpaceMonster" || b == "SolonBase" || b == "Marionship" || b == "mohrtehpship";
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
                    if (entGroup(e->val("Base")) == g) ents.push_back(e);
                if (ents.empty()) continue;
                addItem(groups[g], curSys, 0, TVI_ROOT, true);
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
                    for (int g = 0; g < 6; g++) gi[g] = addItem(groups[g], sys, 0, si, false);
                    for (Sec* e : entitiesOf(sys)) {
                        int g = entGroup(e->val("Base"));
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
    if (hCanvas) InvalidateRect(hCanvas, nullptr, TRUE);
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

static std::string defaultScale(const std::string& base) {
    if (base == "Planet") return "10";
    if (base == "PlanetMoon") return "3";
    if (base == "Sun") return "0.45";
    if (base == "BlueSun") return "1.5";
    if (base.rfind("Background", 0) == 0 || base == "HyperSpaceBack") return "100";
    if (base.rfind("Ring_", 0) == 0 || base == "SaturnRing") return "40";
    return "1";
}

void App::addEntity(const std::string& base) {
    if (!doc) {
        MessageBoxW(hMain, L"No map loaded.", L"Add entity", MB_ICONWARNING);
        return;
    }
    addEntityAt(base, panX + (double)(rand() % 4000 - 2000), panY + (double)(rand() % 4000 - 2000));
}

void App::addEntityAt(const std::string& base, double wx, double wy) {
    if (!doc || !curSys) return;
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
    std::string sc = defaultScale(base);
    e->setVals("Scale", {sc, sc, sc});
    std::string sysName = shortSys(curSys->name);
    if (base == "Planet" || base == "PlanetMoon") {
        Sec* pt = doc->root->sub("Planet types");
        std::string type = "LIFELESS";
        if (pt && !pt->secs.empty()) type = pt->secs[0]->name;
        e->setVal("Type", type);
        e->setVal("PlanetModelInfoName", "T1");
        e->setVal("Diameter", base == "Planet" ? "2000" : "600");
        e->setVal("Population", "0");
        e->setVal("OrbitsAround", sysName);
        e->setVal("Race", "NONE");
        Sec* ar = e->addSub("AutoRotation");
        ar->setVal("RotateSpeed", "1");
        ar->setVals("RotateAxis", {"0", "0", "1"});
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
    for (const char* l : langs) nm->setVal(l, id);
    sel = e;
    selKey = nullptr;
    rebuildTree();
    rebuildInspector();
    refreshCanvas();
    updateStatus();
}

void App::deleteNode(Sec* e) {
    if (!doc || !e || !e->parent || isProtected(e)) return;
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
    if (clipboard) delete clipboard;
    clipboard = sel->clone();
    clipboard->parent = nullptr;
    updateStatus();
}

void App::pasteSel() {
    if (!clipboard || !doc || !curSys) return;
    flushRows(true);
    Sec* ents = curSys->sub("Entities");
    if (!ents) ents = curSys->addSub("Entities");
    pushUndo();
    Sec* n = clipboard->clone();
    std::string base = n->name;
    std::string id = base + "_copy";
    int i = 1;
    while (findByName(doc->root, id)) id = base + "_copy" + std::to_string(++i);
    n->name = id;
    std::vector<std::string> p = n->vals("Pos");
    if (p.size() >= 3) {
        n->setVals("Pos", {fmtN(atof(p[0].c_str()) + 2000), fmtN(atof(p[1].c_str()) + 2000), p[2]});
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
    int i = 0;
    for (Sec* s : a->systems()) {
        std::wstring w = App::u2w(shortSys(s->name));
        SendMessageW(cb1, CB_ADDSTRING, 0, (LPARAM)w.c_str());
        SendMessageW(cb2, CB_ADDSTRING, 0, (LPARAM)w.c_str());
        i++;
    }
    SendMessageW(cb1, CB_SETCURSEL, 0, 0);
    SendMessageW(cb2, CB_SETCURSEL, i > 1 ? 1 : 0, 0);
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

struct JumpState {
    App* app;
    HWND dlg, lb, edA, edB, cb;
    std::vector<JumpSpot> spots;
    std::vector<Sec*> sysList;
};

static JumpState* g_js = nullptr;

static std::vector<JumpSpot> collectJumpSpots(App* a) {
    std::vector<JumpSpot> out;
    if (!a->doc) return out;
    std::set<Sec*> seen;
    for (Sec* s : a->systems()) {
        for (Sec* e : a->entitiesOf(s)) {
            if (e->val("Base") != "JumpNode" || seen.count(e)) continue;
            std::string other = e->val("OtherNode");
            bool unspecified = other.empty() || other == "0";
            Sec* o = unspecified ? nullptr : findByName(a->doc->root, other);
            if (!o || o->val("Base") != "JumpNode") {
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

static void jsFill(JumpState* js) {
    js->spots = collectJumpSpots(js->app);
    SendMessageW(js->lb, LB_RESETCONTENT, 0, 0);
    for (auto& sp : js->spots) {
        Sec* sa = js->app->sysOfEntity(sp.a);
        std::string t = shortSys(sa ? sa->name : "?") + "  >>  ";
        if (sp.kind == SPOT_PAIR) {
            Sec* sb = js->app->sysOfEntity(sp.b);
            t += shortSys(sb ? sb->name : "?");
        } else if (sp.other.empty() || sp.other == "0") {
            t += "(none)";
        } else {
            t += "? (missing: " + sp.other + ")";
        }
        SendMessageW(js->lb, LB_ADDSTRING, 0, (LPARAM)App::u2w(t).c_str());
    }
    if (js->spots.empty()) {
        App::setW(js->edA, "");
        App::setW(js->edB, "");
        SendMessageW(js->cb, CB_SETCURSEL, (WPARAM)-1, 0);
        return;
    }
    SendMessageW(js->lb, LB_SETCURSEL, 0, 0);
    JumpSpot& sp = js->spots[0];
    App::setW(js->edA, sp.a->name);
    App::setW(js->edB, sp.kind == SPOT_PAIR ? sp.b->name : sp.other);
    if (sp.kind == SPOT_PAIR) {
        Sec* sb = js->app->sysOfEntity(sp.b);
        for (size_t i = 0; i < js->sysList.size(); i++)
            if (js->sysList[i] == sb) { SendMessageW(js->cb, CB_SETCURSEL, (WPARAM)i, 0); break; }
    } else {
        SendMessageW(js->cb, CB_SETCURSEL, (WPARAM)-1, 0);
    }
}

static bool validIdChars(const std::string& s) {
    if (s.empty()) return false;
    for (char c : s)
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-'))
            return false;
    return true;
}

static void jsRename(JumpState* js) {
    App* a = js->app;
    int i = (int)SendMessageW(js->lb, LB_GETCURSEL, 0, 0);
    if (i < 0 || i >= (int)js->spots.size()) return;
    JumpSpot sp = js->spots[i];
    std::string na = trim(App::getW(js->edA));
    std::string nb = trim(App::getW(js->edB));
    if (na.empty()) {
        MessageBoxW(js->dlg, L"Node id (A) may not be empty.", L"Jump spots", MB_ICONWARNING);
        return;
    }
    if (!validIdChars(na)) {
        MessageBoxW(js->dlg, L"Node ids may only contain letters, digits, '_' and '-'.", L"Jump spots", MB_ICONWARNING);
        return;
    }
    if (sp.kind == SPOT_PAIR) {
        if (nb.empty() || nb == na || !validIdChars(nb)) {
            MessageBoxW(js->dlg, L"Enter two distinct, valid node ids.", L"Jump spots", MB_ICONWARNING);
            return;
        }
        if ((na != sp.a->name && findByName(a->doc->root, na)) ||
            (nb != sp.b->name && findByName(a->doc->root, nb))) {
            MessageBoxW(js->dlg, L"One of the new ids is already used elsewhere in the map.", L"Jump spots", MB_ICONWARNING);
            return;
        }
        a->pushUndo();
        sp.a->name = na;
        sp.b->name = nb;
        sp.a->setVal("OtherNode", nb);
        sp.b->setVal("OtherNode", na);
        markDirty(sp.a);
        markDirty(sp.b);
    } else {
        if (nb.empty()) nb = "0";
        if (nb != "0") {
            Sec* t = findByName(a->doc->root, nb);
            if (!t || t->val("Base") != "JumpNode") {
                MessageBoxW(js->dlg, L"Node id (B) must be '0' (no destination) or the id of an existing jump node.", L"Jump spots", MB_ICONWARNING);
                return;
            }
        }
        if (na != sp.a->name && findByName(a->doc->root, na)) {
            MessageBoxW(js->dlg, L"The new id is already used elsewhere in the map.", L"Jump spots", MB_ICONWARNING);
            return;
        }
        a->pushUndo();
        sp.a->name = na;
        sp.a->setVal("OtherNode", nb);
        markDirty(sp.a);
    }
    jsFill(js);
    a->rebuildTree();
    a->rebuildInspector();
    a->refreshCanvas();
    a->updateStatus();
}

static void jsRemap(JumpState* js) {
    App* a = js->app;
    int i = (int)SendMessageW(js->lb, LB_GETCURSEL, 0, 0);
    if (i < 0 || i >= (int)js->spots.size()) return;
    int ci = (int)SendMessageW(js->cb, CB_GETCURSEL, 0, 0);
    if (ci < 0 || ci >= (int)js->sysList.size()) {
        MessageBoxW(js->dlg, L"Choose a target system first.", L"Jump spots", MB_ICONWARNING);
        return;
    }
    JumpSpot sp = js->spots[i];
    Sec* fromSys = a->sysOfEntity(sp.a);
    if (!fromSys) return;
    Sec* dstSys = js->sysList[ci];
    std::string na = shortSys(fromSys->name);
    std::string nb = shortSys(dstSys->name);
    std::string idAB = na + "_to_" + nb;
    std::string idBA = nb + "_to_" + na;
    if (sp.kind == SPOT_PAIR) {
        Sec* curSysB = a->sysOfEntity(sp.b);
        if (!curSysB) return;
        if (dstSys == curSysB) {
            MessageBoxW(js->dlg, L"That pair already leads to the selected system.", L"Jump spots", MB_ICONWARNING);
            return;
        }
        if ((idAB != sp.a->name && findByName(a->doc->root, idAB)) ||
            (idBA != sp.b->name && findByName(a->doc->root, idBA))) {
            MessageBoxW(js->dlg, L"Generated node ids are already used in the map.", L"Jump spots", MB_ICONWARNING);
            return;
        }
        a->pushUndo();
        Sec* srcEnts = sp.b->parent;
        for (size_t k = 0; k < srcEnts->secs.size(); k++)
            if (srcEnts->secs[k] == sp.b) { srcEnts->secs.erase(srcEnts->secs.begin() + k); break; }
        Sec* dstEnts = dstSys->sub("Entities");
        if (!dstEnts) dstEnts = dstSys->addSub("Entities");
        sp.b->parent = dstEnts;
        dstEnts->secs.push_back(sp.b);
        sp.a->name = idAB;
        sp.b->name = idBA;
        sp.a->setVal("OtherNode", idBA);
        sp.b->setVal("OtherNode", idAB);
        const char* langs[] = {"english", "german", "dutch", "french", "italian", "spanish"};
        Sec* nmA = sp.a->sub("Name");
        if (nmA) for (const char* l : langs) nmA->setVal(l, na + " >> " + nb);
        Sec* nmB = sp.b->sub("Name");
        if (nmB) for (const char* l : langs) nmB->setVal(l, nb + " >> " + na);
        markDirty(fromSys);
        markDirty(dstSys);
    } else {
        if (dstSys == fromSys) {
            MessageBoxW(js->dlg, L"Target system must differ from the spot's own system.", L"Jump spots", MB_ICONWARNING);
            return;
        }
        if ((idAB != sp.a->name && findByName(a->doc->root, idAB)) ||
            findByName(a->doc->root, idBA)) {
            MessageBoxW(js->dlg, L"Generated node ids are already used in the map.", L"Jump spots", MB_ICONWARNING);
            return;
        }
        a->pushUndo();
        Sec* dstEnts = dstSys->sub("Entities");
        if (!dstEnts) dstEnts = dstSys->addSub("Entities");
        Sec* e = dstEnts->addSub(idBA);
        e->setVal("Base", "JumpNode");
        e->setVal("Owner", "NONE");
        e->setVal("OtherNode", idAB);
        e->setVal("TravelTime", "2");
        e->setVal("Alreadyused", "1");
        double px = 0, py = 0;
        Sec* sun = nullptr;
        std::string sid = dstSys->val("Sun");
        for (Sec* en : a->entitiesOf(dstSys)) if (en->name == sid) sun = en;
        if (sun) {
            std::vector<std::string> pv = sun->vals("Pos");
            if (pv.size() >= 2) { px = atof(pv[0].c_str()) + 25000; py = atof(pv[1].c_str()); }
        }
        e->setVals("Pos", {fmtN(px), fmtN(py), "2000"});
        e->setVals("Rot", {"0", "0", "0", "0"});
        e->setVals("Scale", {"1", "1", "1"});
        const char* langs[] = {"english", "german", "dutch", "french", "italian", "spanish"};
        Sec* nm = e->addSub("Name");
        for (const char* l : langs) nm->setVal(l, nb + " >> " + na);
        sp.a->name = idAB;
        sp.a->setVal("OtherNode", idBA);
        Sec* nmA = sp.a->sub("Name");
        if (nmA) for (const char* l : langs) nmA->setVal(l, na + " >> " + nb);
        markDirty(sp.a);
        markDirty(dstSys);
    }
    jsFill(js);
    a->rebuildTree();
    a->rebuildInspector();
    a->refreshCanvas();
    a->updateStatus();
}

static LRESULT CALLBACK jumpDlgProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    JumpState* js = g_js;
    if (m == WM_COMMAND) {
        int id = LOWORD(w);
        if (id == 4020 && HIWORD(w) == LBN_SELCHANGE) {
            int i = (int)SendMessageW(js->lb, LB_GETCURSEL, 0, 0);
            if (i >= 0 && i < (int)js->spots.size()) {
                JumpSpot& sp = js->spots[i];
                App::setW(js->edA, sp.a->name);
                App::setW(js->edB, sp.kind == SPOT_PAIR ? sp.b->name : sp.other);
                if (sp.kind == SPOT_PAIR) {
                    Sec* sb = js->app->sysOfEntity(sp.b);
                    for (size_t k = 0; k < js->sysList.size(); k++)
                        if (js->sysList[k] == sb) { SendMessageW(js->cb, CB_SETCURSEL, (WPARAM)k, 0); break; }
                } else {
                    SendMessageW(js->cb, CB_SETCURSEL, (WPARAM)-1, 0);
                }
            }
            return 0;
        }
        if (id == 4021) { jsRename(js); return 0; }
        if (id == 4022) { jsRemap(js); return 0; }
        if (id == 4023 || id == IDCANCEL) { g_dlgResult = 4023; return 0; }
    }
    if (m == WM_CLOSE) { g_dlgResult = 4023; return 0; }
    return DefDlgProcW(h, m, w, l);
}

static void jumpSpotsDlg(HWND h, App* a) {
    if (!a->doc) return;
    HWND dlg = CreateWindowExW(0, L"#32770", L"Jump spots", WS_CAPTION | WS_SYSMENU | WS_POPUP | DS_CENTER,
        0, 0, 470, 360, h, nullptr, a->inst, nullptr);
    JumpState js;
    js.app = a;
    js.dlg = dlg;
    js.sysList = a->systems();
    HWND lTop = CreateWindowExW(0, L"STATIC", L"Jump route pairs and broken spots", WS_CHILD | WS_VISIBLE, 12, 10, 230, 20, dlg, nullptr, a->inst, nullptr);
    js.lb = CreateWindowExW(0, L"LISTBOX", L"", WS_CHILD | WS_VISIBLE | WS_BORDER | WS_VSCROLL | LBS_NOTIFY | WS_TABSTOP,
        12, 32, 300, 292, dlg, (HMENU)4020, a->inst, nullptr);
    HWND lA = CreateWindowExW(0, L"STATIC", L"Node id (A)", WS_CHILD | WS_VISIBLE, 324, 32, 128, 20, dlg, nullptr, a->inst, nullptr);
    js.edA = CreateWindowExW(0, WC_EDITW, L"", WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL | WS_TABSTOP,
        324, 54, 128, 24, dlg, nullptr, a->inst, nullptr);
    HWND lB = CreateWindowExW(0, L"STATIC", L"Node id (B) / dest.", WS_CHILD | WS_VISIBLE, 324, 86, 128, 20, dlg, nullptr, a->inst, nullptr);
    js.edB = CreateWindowExW(0, WC_EDITW, L"", WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL | WS_TABSTOP,
        324, 108, 128, 24, dlg, nullptr, a->inst, nullptr);
    HWND lT = CreateWindowExW(0, L"STATIC", L"Target system", WS_CHILD | WS_VISIBLE, 324, 140, 128, 20, dlg, nullptr, a->inst, nullptr);
    js.cb = CreateWindowExW(0, WC_COMBOBOXW, L"", WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP,
        324, 162, 128, 200, dlg, (HMENU)4026, a->inst, nullptr);
    for (Sec* s : js.sysList)
        SendMessageW(js.cb, CB_ADDSTRING, 0, (LPARAM)App::u2w(shortSys(s->name)).c_str());
    HWND bRename = CreateWindowExW(0, L"BUTTON", L"Rename", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
        324, 208, 128, 28, dlg, (HMENU)4021, a->inst, nullptr);
    HWND bRemap = CreateWindowExW(0, L"BUTTON", L"Set target", WS_CHILD | WS_VISIBLE | WS_TABSTOP,
        324, 242, 128, 28, dlg, (HMENU)4022, a->inst, nullptr);
    HWND bClose = CreateWindowExW(0, L"BUTTON", L"Close", WS_CHILD | WS_VISIBLE | WS_TABSTOP,
        324, 276, 128, 28, dlg, (HMENU)4023, a->inst, nullptr);
    for (HWND c : {lTop, js.lb, lA, js.edA, lB, js.edB, lT, js.cb, bRename, bRemap, bClose})
        SendMessageW(c, WM_SETFONT, (WPARAM)a->hFont, TRUE);
    SendMessageW(dlg, DM_SETDEFID, 4021, 0);
    g_js = &js;
    SetWindowLongPtrW(dlg, GWLP_WNDPROC, (LONG_PTR)jumpDlgProc);
    jsFill(&js);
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
    g_js = nullptr;
    if (IsWindow(dlg)) DestroyWindow(dlg);
    EnableWindow(h, TRUE);
    SetFocus(a->hCanvas);
    a->rebuildTree();
    a->rebuildSysCombo();
    a->rebuildInspector();
    a->refreshCanvas();
    a->updateStatus();
}

void App::addEmpire() {
    if (!doc) return;
    flushRows(true);
    Sec* em = doc->root->sub("Empires");
    if (!em) em = doc->root->addSub("Empires");
    int n = 1;
    for (Sec* s : em->secs)
        if (s->name.rfind("Empire", 0) == 0 && s->name.size() > 6) {
            int v = atoi(s->name.c_str() + 6);
            if (v >= n) n = v + 1;
        }
    std::string id = "Empire" + std::to_string(n);
    pushUndo();
    Sec* e = makeEmpire(id, n - 1);
    e->parent = em;
    em->secs.push_back(e);
    markDirty(em);
    std::vector<std::string> pn = doc->root->vals("PlayerEmpireName");
    bool have = false;
    for (auto& p : pn) if (p == id) have = true;
    if (!have) {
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
    if (sys.size() < 2) {
        MessageBoxW(hMain, L"Need at least 2 systems for a jump route", L"Jump route", MB_ICONWARNING);
        return;
    }
    int from = 0, to = 1;
    if (!routeDlg(hMain, this, from, to)) return;
    if (from == to || from < 0 || to < 0 || from >= (int)sys.size() || to >= (int)sys.size()) return;
    flushRows(true);
    pushUndo();
    Sec* a = sys[from];
    Sec* b = sys[to];
    std::string na = shortSys(a->name), nb = shortSys(b->name);
    std::string idAB = na + "_to_" + nb;
    std::string idBA = nb + "_to_" + na;
    if (findByName(doc->root, idAB) || findByName(doc->root, idBA)) {
        MessageBoxW(hMain, L"A node with that name already exists", L"Jump route", MB_ICONWARNING);
        return;
    }
    Sec* sunA = nullptr;
    Sec* sunB = nullptr;
    std::string sidA = a->val("Sun"), sidB = b->val("Sun");
    for (Sec* e : entitiesOf(a)) if (e->name == sidA) sunA = e;
    for (Sec* e : entitiesOf(b)) if (e->name == sidB) sunB = e;
    double ax = 0, ay = 0, bx = 0, by = 0;
    if (sunA) {
        auto p = sunA->vals("Pos");
        if (p.size() >= 2) { ax = atof(p[0].c_str()); ay = atof(p[1].c_str()); }
    }
    if (sunB) {
        auto p = sunB->vals("Pos");
        if (p.size() >= 2) { bx = atof(p[0].c_str()); by = atof(p[1].c_str()); }
    }
    double dx = bx - ax, dy = by - ay;
    double d = sqrt(dx * dx + dy * dy);
    if (d < 1) { dx = 1; dy = 0; d = 1; }
    dx /= d; dy /= d;
    auto make = [&](Sec* sys, const std::string& id, const std::string& other, double px, double py, const std::string& label) {
        Sec* ents = sys->sub("Entities");
        if (!ents) ents = sys->addSub("Entities");
        Sec* e = ents->addSub(id);
        e->setVal("Base", "JumpNode");
        e->setVal("Owner", "NONE");
        e->setVal("OtherNode", other);
        e->setVal("TravelTime", "2");
        e->setVals("Pos", {fmtN(px), fmtN(py), "2000"});
        e->setVals("Rot", {"0", "0", "0", "0"});
        e->setVals("Scale", {"1", "1", "1"});
        e->setVal("Alreadyused", "1");
        Sec* nm = e->addSub("Name");
        const char* langs[] = {"english", "german", "dutch", "french", "italian", "spanish"};
        for (const char* l : langs) nm->setVal(l, label);
    };
    make(a, idAB, idBA, ax + dx * 25000, ay + dy * 25000, na + " >> " + nb);
    make(b, idBA, idAB, bx - dx * 25000, by - dy * 25000, nb + " >> " + na);
    rebuildTree();
    rebuildInspector();
    refreshCanvas();
    updateStatus();
}

static bool newMapDlg(HWND h, App* a, std::string& name, int& players, std::string& sys) {
    HWND dlg = CreateWindowExW(0, L"#32770", L"New map", WS_CAPTION | WS_SYSMENU | WS_POPUP | DS_CENTER,
        0, 0, 360, 220, h, nullptr, a->inst, nullptr);
    struct F { const wchar_t* lbl; int id; const wchar_t* def; };
    F fields[] = {
        {L"Map name", 3001, L"Nova"},
        {L"Players (1-6)", 3002, L"3"},
        {L"First system name", 3003, L"Sarnath"},
    };
    int y = 10;
    for (auto& f : fields) {
        HWND lb = CreateWindowExW(0, L"STATIC", f.lbl, WS_CHILD | WS_VISIBLE, 12, y + 4, 150, 20, dlg, nullptr, a->inst, nullptr);
        SendMessageW(lb, WM_SETFONT, (WPARAM)a->hFont, TRUE);
        HWND ed = CreateWindowExW(0, WC_EDITW, f.def, WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL, 160, y - 2, 180, 24, dlg, (HMENU)(INT_PTR)f.id, a->inst, nullptr);
        SendMessageW(ed, WM_SETFONT, (WPARAM)a->hFont, TRUE);
        y += 34;
    }
    HWND ok = CreateWindowExW(0, L"BUTTON", L"OK", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON, 140, y + 14, 80, 28, dlg, (HMENU)3010, a->inst, nullptr);
    HWND cancel = CreateWindowExW(0, L"BUTTON", L"Cancel", WS_CHILD | WS_VISIBLE, 230, y + 14, 80, 28, dlg, (HMENU)3011, a->inst, nullptr);
    for (HWND c : {ok, cancel}) SendMessageW(c, WM_SETFONT, (WPARAM)a->hFont, TRUE);
    SendMessageW(dlg, DM_SETDEFID, 3010, 0);
    SetWindowLongPtrW(dlg, GWLP_WNDPROC, (LONG_PTR)modalProc);
    centerDlg(dlg, h);
    ShowWindow(dlg, SW_SHOW);
    EnableWindow(h, FALSE);
    g_dlgResult = 0;
    bool done = false;
    MSG msg;
    while (g_dlgResult == 0 && GetMessageW(&msg, nullptr, 0, 0)) {
        if (!IsDialogMessageW(dlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    if (g_dlgResult == 3010) {
        name = App::getW(GetDlgItem(dlg, 3001));
        players = atoi(App::getW(GetDlgItem(dlg, 3002)).c_str());
        sys = App::getW(GetDlgItem(dlg, 3003));
        if (!name.empty() && players >= 1 && players <= 6 && !sys.empty()) done = true;
    }
    if (IsWindow(dlg)) DestroyWindow(dlg);
    EnableWindow(h, TRUE);
    SetFocus(a->hTree);
    return done;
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

static bool runInftool(const std::string& tool, const std::string& path) {
    std::wstring cmdline = L"\"" + App::u2w(tool) + L"\" decode \"" + App::u2w(path) + L"\"";
    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi = {};
    if (!CreateProcessW(nullptr, (LPWSTR)cmdline.c_str(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) return false;
    WaitForSingleObject(pi.hProcess, 30000);
    DWORD code = 0;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return code == 0;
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
    std::string a = exeDir() + "\\Game_Inf\\Levels";
    DWORD attr = GetFileAttributesA(a.c_str());
    if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY)) return a;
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
        writeFile(dst, text);
        runInftool(tool, dst);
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
                        std::string b = e->val("Base");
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
    if (b.rfind("Asteroida", 0) == 0 || b.rfind("MineableAsteroid", 0) == 0 ||
        b == "Storyasteroid" || b == "Storyasteroid2" || b == "StoryAsteroidSmall" ||
        b == "Storycomet" || b == "Storycomet2")
        return "asteroid";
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
        std::string cur = owner ? owner->val("Base") : "";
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
        }
    } else if (fname == "Owner") {
        if (a->doc) {
            Sec* em = a->doc->root->sub("Empires");
            if (em) for (Sec* s : em->secs) out.push_back(s->name);
        }
        addUnique(out, "NONE");
    } else if (fname == "OrbitsAround" || fname == "Sun") {
        Sec* sys = owner;
        while (sys && sys->val("Base") != "SolarSystem") sys = sys->parent;
        if (sys) {
            for (Sec* e : a->entitiesOf(sys)) {
                std::string b = e->val("Base");
                if (fname == "OrbitsAround" &&
                    b.find("Sun") == std::string::npos && b != "Planet" && b != "PlanetMoon")
                    continue;
                if (fname == "Sun" && b.find("Sun") == std::string::npos)
                    continue;
                Sec* nm = e->sub("Name");
                std::string en = nm ? nm->val("english") : "";
                if (!en.empty() && en != "0") addUnique(out, en);
                else addUnique(out, e->name);
            }
        }
    } else if (fname == "OtherNode") {
        if (a->doc) {
            Sec* ss = a->doc->root->sub("Solar systems");
            if (ss)
                for (Sec* sys : ss->secs)
                    for (Sec* e : a->entitiesOf(sys))
                        if (e->val("Base") == "JumpNode") out.push_back(e->name);
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}

static Sec* copyFriendsSection(const std::string& gameDir, const std::string& name) {
    std::string p = gameDir + "\\Game_Inf\\Levels\\Level Multiplayer Nova\\level.inf";
    if (!fileExists(p)) p = gameDir + "\\Game_Inf\\Levels\\Level Multiplayer Friends\\level.inf";
    if (!fileExists(p)) return nullptr;
    std::string text = readFile(p);
    if (isBinaryInf(text)) {
        char tmp[MAX_PATH] = "";
        GetTempPathA(MAX_PATH, tmp);
        std::string tpl = std::string(tmp) + "hm_tpl_level.inf";
        writeFile(tpl, text);
        std::string tool = findInftool();
        if (tool.empty() || !runInftool(tool, tpl)) return nullptr;
        text = readFile(tpl);
    }
    if (isBinaryInf(text) || text.empty()) return nullptr;
    Doc* d = parse(text);
    Sec* s = d->root->sub(name);
    Sec* c = s ? s->clone() : nullptr;
    delete d;
    return c;
}

static Sec* makeEmpire(const std::string& id, int idx) {
    Sec* e = new Sec(id);
    e->setVal("Base", "Empire");
    int n = idx + 1;
    if (n <= 3) {
        e->setVal("Logo", "gfx\\interface\\Ikonok\\Multiplayer" + std::to_string(n) + "\\multiplayer_ikon.tga");
        e->setVal("LogoMdl", "gfx/interface/Ikonok/Multiplayer" + std::to_string(n) + "/Multiplayer.bmod");
    } else {
        e->setVal("Logo", "gfx\\interface\\Ikonok\\Multiplayer1\\multiplayer_ikon.tga");
        e->setVal("LogoMdl", "gfx/interface/Ikonok/Multiplayer1/Multiplayer.bmod");
    }
    e->setVal("MaxFuel", "2");
    static const char* colors[] = {"246,0,0", "64,211,64", "74,74,255", "255,210,0", "255,128,0", "200,0,255"};
    e->setVal("Color", colors[idx % 6]);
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
    Sec* nm = e->addSub("Name");
    std::string ename;
    if (n <= 3) {
        int eid = 7 + n;
        ename = "#iNEW_EMPIRE" + std::string(eid < 10 ? "0" : "") + std::to_string(eid) + "#";
    } else {
        ename = "Empire" + std::to_string(n);
    }
    const char* langs[] = {"english", "german", "dutch", "french", "italian", "spanish"};
    for (const char* l : langs) nm->setVal(l, ename);
    e->addSub("Invention states");
    return e;
}

void App::newDoc() {
    if (dirty && !testMode()) {
        if (MessageBoxW(hMain, L"Discard unsaved changes?", L"New", MB_YESNO | MB_ICONQUESTION) != IDYES) return;
    }
    std::string name, sysName;
    int players = 3;
    if (testMode()) {
        name = "TestMap";
        players = 3;
        sysName = "Tessera";
    } else {
        if (!newMapDlg(hMain, this, name, players, sysName)) return;
    }
    std::string gd = w2u(kGameDir);
    Sec* pt = copyFriendsSection(gd, "Planet types");
    Sec* rc = copyFriendsSection(gd, "Races");
    if (!pt || !rc) {
        MessageBoxW(hMain, L"Could not load [Planet types]/[Races] from stock Friends map", L"New map", MB_ICONERROR);
        delete pt;
        delete rc;
        return;
    }
    Doc* d = new Doc;
    Sec* root = d->root;
    root->setVal("MultiPlayerName", name);
    std::string upper = name;
    for (auto& c : upper) c = (char)toupper((unsigned char)c);
    root->setVal("MultiPlayerDesc", "#iMULTIDESC_" + upper + "#");
    std::vector<std::string> emps;
    for (int i = 1; i <= players; i++) emps.push_back("Empire" + std::to_string(i));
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
    pt->parent = root;
    rc->parent = root;
    root->secs.push_back(pt);
    root->secs.push_back(rc);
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
    Sec* bg = ents->addSub("background");
    bg->setVal("Base", "Background4");
    bg->setVal("Owner", "NONE");
    bg->setVal("Race", "NONE");
    bg->setVals("Pos", {"0", "0", "0"});
    bg->setVals("Rot", {"0", "0", "0", "0"});
    bg->setVals("Scale", {"100", "100", "100"});
    Sec* sun = ents->addSub(sysName);
    sun->setVal("Base", "Sun");
    sun->setVal("Owner", "NONE");
    sun->setVals("Scale", {"0.45", "0.45", "0.45"});
    sun->setVals("Pos", {"0", "0", "0"});
    sun->setVals("Rot", {"0", "0", "0", "0"});
    Sec* snm = sun->addSub("Name");
    for (const char* l : langs) snm->setVal(l, sysName);
    Sec* sar = sun->addSub("AutoRotation");
    sar->setVal("RotateSpeed", "0");
    sar->setVals("RotateAxis", {"0", "0", "0"});
    for (int i = 0; i < players; i++) {
        double ang = 2 * 3.14159265358979 * i / players;
        Sec* hp = ents->addSub("home" + std::to_string(i + 1));
        hp->setVal("Base", "Planet");
        hp->setVal("Type", "Plains");
        hp->setVal("PlanetModelInfoName", "T1");
        hp->setVal("Owner", "Empire" + std::to_string(i + 1));
        hp->setVal("Race", "Human");
        hp->setVals("Pos", {fmtN(cos(ang) * 40000), fmtN(sin(ang) * 40000), "0"});
        hp->setVal("Diameter", "2000");
        hp->setVal("Population", "3000");
        hp->setVal("OrbitsAround", sysName);
        hp->setVals("Rot", {"0", "0", "0", "0"});
        hp->setVals("Scale", {"10", "10", "10"});
        Sec* hnm = hp->addSub("Name");
        for (const char* l : langs) hnm->setVal(l, sysName + " Prime " + std::to_string(i + 1));
        Sec* har = hp->addSub("AutoRotation");
        har->setVal("RotateSpeed", "1.5");
        har->setVals("RotateAxis", {"0", "0", "1"});
    }
    Sec* hs = ss->addSub("HyperSpace");
    hs->setVal("Base", "SolarSystem");
    hs->setVal("Real", "0");
    Sec* hnm = hs->addSub("Name");
    for (const char* l : langs) hnm->setVal(l, "HyperSpace");
    Sec* hents = hs->addSub("Entities");
    Sec* hbg = hents->addSub("background");
    hbg->setVal("Base", "HyperSpaceBack");
    hbg->setVal("Owner", "NONE");
    hbg->setVals("Pos", {"0", "0", "0"});
    hbg->setVals("Rot", {"0", "0", "0", "0"});
    hbg->setVals("Scale", {"100", "100", "100"});
    Sec* em = root->addSub("Empires");
    Sec* none = em->addSub("NONE");
    none->setVal("Race", "NONE");
    none->setVal("Base", "Empire");
    none->setVal("Logo", "gfx\\interface\\Ikonok\\Independent\\semleges_ikon.tga");
    none->setVal("LogoMdl", "gfx/interface/Ikonok/Independent/semleges.bmod");
    none->setVal("MaxFuel", "2");
    none->setVals("Color", {"128", "128", "128"});
    none->setVal("Flare", "");
    none->setVal("IsRealEmpire", "0");
    none->setVal("IsRealEmpireOrIndependent", "0");
    none->setVal("Money", "0");
    none->addSub("Invention states");
    for (int i = 0; i < players; i++) {
        Sec* emp = makeEmpire("Empire" + std::to_string(i + 1), i);
        emp->parent = em;
        em->secs.push_back(emp);
    }
    Sec* al = em->addSub("Alien");
    al->setVal("Race", "DARZOK");
    al->setVal("Base", "Empire");
    al->setVal("Logo", "gfx\\interface\\Ikonok\\Alien\\alien_ikon.tga");
    al->setVal("LogoMdl", "gfx/interface/Ikonok/Alien/Alien.bmod");
    al->setVal("MaxFuel", "2");
    al->setVals("Color", {"255", "0", "255"});
    al->setVal("Flare", "");
    al->setVal("IsRealEmpire", "0");
    al->setVal("IsRealEmpireOrIndependent", "0");
    al->setVal("Money", "0");
    Sec* ainv = al->addSub("Invention states");
    ainv->setVal("sh_bas21", "5");
    ainv->setVal("wmi_bas07", "5");
    Sec* ra = em->addSub("rndattackers");
    ra->setVal("Base", "Empire");
    ra->setVal("Race", "NONE");
    ra->setVal("IsRandomEmpire", "1");
    ra->setVal("MaxFuel", "2");
    ra->setVals("Color", {"255", "0", "0"});
    ra->setVal("Flare", "");
    ra->setVal("IsRealEmpire", "0");
    ra->setVal("IsRealEmpireOrIndependent", "0");
    ra->setVal("Money", "0");
    Sec* ais = ra->addSub("AISettings");
    ais->setVal("WaitTimeBeforeFirstAttack", "300");
    ra->addSub("Invention states");
    Sec* ind = em->addSub("INDEPENDENT");
    ind->setVal("Base", "Empire");
    ind->setVal("Race", "NONE");
    ind->setVal("IsRealEmpire", "0");
    ind->setVal("IsRealEmpireOrIndependent", "0");
    std::vector<std::string> neut;
    for (int i = 1; i <= players; i++) neut.push_back("Empire" + std::to_string(i));
    neut.push_back("RndAttackers");
    ind->setVals("Neutral", neut);
    ind->addSub("Invention states");
    root->addSub("Heroes");
    root->dirty = true;
    if (doc) delete doc;
    doc = d;
    curSys = sys;
    sel = sys;
    selKey = nullptr;
    filePath.clear();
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
    if (isBinaryInf(text)) {
        std::string tool = findInftool();
        int r = IDYES;
        if (!testMode())
            r = MessageBoxA(hMain,
                "This level.inf is in the compiled binary format.\r\n\r\n"
                "Convert it to text (decodes in place with inftool)?",
                "Binary inf", MB_YESNO | MB_ICONQUESTION);
        if (r != IDYES) return false;
        if (tool.empty()) {
            MessageBoxA(hMain, "inftool.exe not found (expected next to the editor or in the game folder)", "Load failed", MB_ICONERROR);
            return false;
        }
        if (!runInftool(tool, p)) {
            MessageBoxA(hMain, "inftool decode failed", "Load failed", MB_ICONERROR);
            return false;
        }
        text = readFile(p);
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
    sel = nullptr;
    selKey = nullptr;
    filePath = p;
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
    int errs = 0;
    for (auto& i : issues) {
        msg += std::string(i.error ? "[ERROR] " : "[warn]  ") + i.msg + "\r\n";
        if (i.error) errs++;
        if (msg.size() > 3000) { msg += "..."; break; }
    }
    if (testMode()) return errs == 0;
    UINT flags = errs ? MB_ICONERROR : MB_ICONWARNING;
    int r = MessageBoxA(h, (msg + "\r\n" + (errs ? "Errors found - cannot continue." : "Proceed anyway?")).c_str(), title, flags | (errs ? MB_OK : MB_OKCANCEL));
    if (errs) return false;
    return r == IDOK;
}

bool App::save(const std::string& p) {
    if (!doc) return false;
    flushRows(false);
    std::string text = doc->root->dirty ? serialize(doc) : doc->raw;
    std::vector<Issue> issues = validate(doc);
    if (!showIssues(hMain, issues, "Save validation")) return false;
    if (!writeFile(p, text)) {
        MessageBoxA(hMain, "cannot write file", "Save failed", MB_ICONERROR);
        return false;
    }
    doc->root->dirty = false;
    doc->raw = text;
    filePath = p;
    dirty = false;
    updateTitle();
    updateStatus();
    return true;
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
    ofn.Flags = saveMode ? OFN_OVERWRITEPROMPT : (OFN_FILEMUSTEXIST | OFN_HIDEREADONLY);
    BOOL ok = saveMode ? GetSaveFileNameW(&ofn) : GetOpenFileNameW(&ofn);
    if (!ok) return false;
    path = App::w2u(buf);
    return true;
}

void App::deploy() {
    if (!doc) return;
    flushRows(false);
    std::vector<Issue> issues = validate(doc);
    if (!showIssues(hMain, issues, "Deploy validation")) return;
    std::string gd = w2u(kGameDir);
    std::string name = doc->root->val("MultiPlayerName");
    if (name.empty()) {
        MessageBoxA(hMain, "MultiPlayerName is empty", "Deploy", MB_ICONERROR);
        return;
    }
    std::string script = doc->root->val("Script");
    if (script.empty()) script = name + ".scp";
    std::string folder = gd + "\\Game_Inf\\Levels\\Level Multiplayer " + name;
    std::wstring wf = u2w(folder);
    CreateDirectoryW(wf.c_str(), nullptr);
    std::string text = doc->root->dirty ? serialize(doc) : doc->raw;
    std::string actions;
    actions += "Write level.inf -> " + folder + "\\level.inf\r\n";
    std::string friendsDir = gd + "\\Game_Inf\\Levels\\Level Multiplayer Friends";
    std::string srcScp = friendsDir + "\\friends.scp";
    std::string dstScp = folder + "\\" + script;
    bool needScp = !fileExists(dstScp);
    if (needScp) {
        if (fileExists(srcScp)) actions += "Copy friends.scp -> " + script + "\r\n";
        else actions += "WARNING: no script template found, .scp will be missing\r\n";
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
    std::vector<std::string> missingGrd;
    for (Sec* s : systems()) {
        std::string nm = shortSys(s->name);
        if (!fileExists(folder + "\\" + nm + " system.grd")) missingGrd.push_back(nm);
    }
    if (!missingGrd.empty()) {
        if (grdTpl.empty()) actions += "WARNING: no .grd template found\r\n";
        else for (auto& nm : missingGrd) actions += "Copy .grd -> " + nm + " system.grd\r\n";
    }
    std::string descKey;
    {
        std::string dv = doc->root->val("MultiPlayerDesc");
        if (dv.rfind("#i", 0) == 0 && dv.size() > 2 && dv.back() == '#')
            descKey = dv.substr(2, dv.size() - 3);
    }
    bool needGT = false;
    if (!descKey.empty()) {
        std::string en = readFile(gd + "\\Game_Inf\\GameText\\English\\GAMETEXT_NEW_E.txt");
        std::string de = readFile(gd + "\\Game_Inf\\GameText\\German\\GAMETEXT_NEW_G.txt");
        if (en.find("[" + descKey + "]") == std::string::npos) {
            needGT = true;
            actions += "GameText: add key [" + descKey + "] (EN";
            if (de.find("[" + descKey + "]") == std::string::npos) actions += " + DE";
            actions += ")\r\n";
        }
    }
    int r = MessageBoxA(hMain, (actions + "\r\nProceed?").c_str(), "Deploy to game", MB_YESNO | MB_ICONQUESTION);
    if (r != IDYES) return;
    if (!writeFile(folder + "\\level.inf", text)) {
        MessageBoxA(hMain, "cannot write level.inf", "Deploy", MB_ICONERROR);
        return;
    }
    if (needScp && fileExists(srcScp)) CopyFileW(u2w(srcScp).c_str(), u2w(dstScp).c_str(), FALSE);
    if (!missingGrd.empty() && !grdTpl.empty())
        for (auto& nm : missingGrd) CopyFileW(u2w(grdTpl).c_str(), u2w(folder + "\\" + nm + " system.grd").c_str(), FALSE);
    if (needGT) {
        std::string key = descKey;
        auto addKey = [&](const std::string& path) {
            std::string c = readFile(path);
            if (c.empty() || c.find("[" + key + "]") != std::string::npos) return;
            if (!c.empty() && c.back() != '\n') c += "\r\n";
            c += "[" + key + "]\r\n" + name + "\r\n";
            writeFile(path, c);
        };
        addKey(gd + "\\Game_Inf\\GameText\\English\\GAMETEXT_NEW_E.txt");
        addKey(gd + "\\Game_Inf\\GameText\\German\\GAMETEXT_NEW_G.txt");
    }
    MessageBoxA(hMain, ("Deployed to " + folder).c_str(), "Deploy", MB_OK | MB_ICONINFORMATION);
}

static void paintCanvas(App* a, HDC dc) {
    RECT rc;
    GetClientRect(a->hCanvas, &rc);
    int w = rc.right, h = rc.bottom;
    HDC mem = CreateCompatibleDC(dc);
    HBITMAP bmp = CreateCompatibleBitmap(dc, w, h);
    HGDIOBJ oldBmp = SelectObject(mem, bmp);
    HBRUSH bg = CreateSolidBrush(RGB(10, 14, 22));
    FillRect(mem, &rc, bg);
    DeleteObject(bg);
    double zoom = a->zoom;
    double cx = a->panX, cy = a->panY;
    auto wx = [&](double x) { return (int)((x - cx) * zoom + w / 2.0); };
    auto wy = [&](double y) { return (int)((cy - y) * zoom + h / 2.0); };
    int step = 20000;
    for (int s : {1000, 2000, 5000, 10000, 20000, 50000})
        if (s * zoom >= 34) { step = s; break; }
    HPEN gridPen = CreatePen(PS_SOLID, 1, RGB(28, 36, 52));
    HPEN axisPen = CreatePen(PS_SOLID, 1, RGB(52, 66, 96));
    HGDIOBJ oldPen = SelectObject(mem, gridPen);
    double x0 = cx - w / 2.0 / zoom, x1 = cx + w / 2.0 / zoom;
    double y0 = cy - h / 2.0 / zoom, y1 = cy + h / 2.0 / zoom;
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
    if (!a->doc || !a->curSys) {
        SetBkMode(mem, TRANSPARENT);
        LOGFONTW lf = {};
        int fontH = -24;
        if (a->hFont && GetObjectW(a->hFont, sizeof(lf), &lf)) fontH = lf.lfHeight * 2;
        HFONT big = CreateFontW(fontH, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        HGDIOBJ of = SelectObject(mem, big);
        SetTextColor(mem, RGB(110, 124, 150));
        RECT tr = rc;
        tr.top += rc.bottom / 2 - 60;
        DrawTextW(mem, L"No map loaded", -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        tr.top += 30;
        DrawTextW(mem, L"File > New map (Ctrl+N)  or  Open (Ctrl+O)", -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        SelectObject(mem, of);
        DeleteObject(big);
        BitBlt(dc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
        SelectObject(mem, oldBmp);
        DeleteObject(bmp);
        DeleteDC(mem);
        return;
    }
    a->collectEnts(a->curSys, ents);
    std::string sunId = a->curSys ? a->curSys->val("Sun") : "";
    Ent* sun = nullptr;
    for (auto& e : ents) if (e.id == sunId) sun = &e;
    if (sun) {
        HPEN zp = CreatePen(PS_SOLID, 1, RGB(70, 52, 40));
        HGDIOBJ oldZp = SelectObject(mem, zp);
        HGDIOBJ ob = SelectObject(mem, GetStockObject(HOLLOW_BRUSH));
        int r = (int)(10000.0 * zoom);
        if (r > 6) Ellipse(mem, wx(sun->x) - r, wy(sun->y) - r, wx(sun->x) + r, wy(sun->y) + r);
        SelectObject(mem, ob);
        SelectObject(mem, oldZp);
        DeleteObject(zp);
    }
    HFONT small = CreateFontW(-9, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    HGDIOBJ oldFont = SelectObject(mem, small);
    SetBkMode(mem, TRANSPARENT);
    for (auto& e : ents) {
        std::string b = e.base;
        if (b.find("Background") == 0 || b == "HyperSpaceBack") continue;
        int r = glyphR(b);
        int px = wx(e.x), py = wy(e.y);
        COLORREF col = ownerColor(e.owner);
        if (b.find("Sun") != std::string::npos) col = RGB(255, 200, 60);
        HPEN pen = CreatePen(PS_SOLID, 2, col);
        HBRUSH br = CreateSolidBrush(col);
        HGDIOBJ op = SelectObject(mem, pen);
        HGDIOBJ ob = SelectObject(mem, br);
        if (b == "JumpNode") {
            COLORREF rc2 = routeColor(e.name);
            SelectObject(mem, op);
            SelectObject(mem, ob);
            DeleteObject(pen);
            DeleteObject(br);
            pen = CreatePen(PS_SOLID, 2, rc2);
            br = CreateSolidBrush(rc2);
            op = SelectObject(mem, pen);
            ob = SelectObject(mem, br);
            Ellipse(mem, px - r, py - r, px + r, py + r);
            SelectObject(mem, GetStockObject(NULL_BRUSH));
            Ellipse(mem, px - r - 4, py - r - 4, px + r + 4, py + r + 4);
        } else if (b.rfind("MicroAsteroids", 0) == 0) {
            SelectObject(mem, GetStockObject(HOLLOW_BRUSH));
            Ellipse(mem, px - r, py - r, px + r, py + r);
        } else if (b.rfind("Ring_", 0) == 0 || b == "SaturnRing" || b.rfind("Cloud", 0) == 0 || b == "Nebulae") {
            SelectObject(mem, GetStockObject(HOLLOW_BRUSH));
            Ellipse(mem, px - r, py - r, px + r, py + r);
        } else if (b.rfind("Wreck", 0) == 0) {
            SelectObject(mem, GetStockObject(HOLLOW_BRUSH));
            MoveToEx(mem, px - r, py - r, nullptr);
            LineTo(mem, px + r, py + r);
            MoveToEx(mem, px - r, py + r, nullptr);
            LineTo(mem, px + r, py - r);
        } else if (b.rfind("MineableAsteroid", 0) == 0) {
            POINT tri[3] = {{px, py - r}, {px - r, py + r}, {px + r, py + r}};
            Polygon(mem, tri, 3);
        } else {
            Ellipse(mem, px - r, py - r, px + r, py + r);
        }
        SelectObject(mem, op);
        SelectObject(mem, ob);
        DeleteObject(pen);
        DeleteObject(br);
        if (a->sel == e.sec) {
            HPEN spen = CreatePen(PS_SOLID, 2, RGB(255, 230, 40));
            HGDIOBJ sop = SelectObject(mem, spen);
            HGDIOBJ sob = SelectObject(mem, GetStockObject(HOLLOW_BRUSH));
            Ellipse(mem, px - r - 6, py - r - 6, px + r + 6, py + r + 6);
            SelectObject(mem, sop);
            SelectObject(mem, sob);
            DeleteObject(spen);
        }
        std::string lbl = e.name.empty() || e.name == "0" ? e.id : e.name;
        if (b == "JumpNode" || b == "Planet" || b == "PlanetMoon" || b.find("Sun") != std::string::npos) {
            SetTextColor(mem, RGB(200, 210, 230));
            TextOutA(mem, px + r + 3, py - 6, lbl.c_str(), (int)lbl.size());
        }
    }
    char info[128];
    snprintf(info, sizeof(info), "zoom %.4f   x=%.0f y=%.0f", zoom, cx, cy);
    SetTextColor(mem, RGB(90, 100, 120));
    TextOutA(mem, 8, 8, info, (int)strlen(info));
    SelectObject(mem, oldFont);
    DeleteObject(small);
    BitBlt(dc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
    SelectObject(mem, oldBmp);
    DeleteObject(bmp);
    DeleteDC(mem);
}

static LRESULT CALLBACK canvasProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    App* a = g_app;
    switch (m) {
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
            a->selectSec(e);
            a->drag = 1;
        } else {
            if (a->curSys) a->selectSec(a->curSys);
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
        if (a->drag == 1 && a->sel && a->sel->hasKey("Base")) {
            if (!a->dragMoved && (pt.x != a->last.x || pt.y != a->last.y)) {
                a->pushUndo();
                a->dragMoved = true;
            }
            double dx = (pt.x - a->last.x) / a->zoom;
            double dy = -(pt.y - a->last.y) / a->zoom;
            std::vector<std::string> p = a->sel->vals("Pos");
            if (p.size() >= 3) {
                double x = atof(p[0].c_str()) + dx, y = atof(p[1].c_str()) + dy;
                a->sel->setVals("Pos", {fmtN(x), fmtN(y), p[2]});
                a->syncRows();
                a->refreshCanvas();
                UpdateWindow(h);
            }
        } else if (a->drag == 2) {
            a->panX -= (pt.x - a->last.x) / a->zoom;
            a->panY += (pt.y - a->last.y) / a->zoom;
            a->refreshCanvas();
            UpdateWindow(h);
        }
        a->last = pt;
        return 0;
    }
    case WM_LBUTTONUP:
    case WM_RBUTTONUP:
        if (a->drag) {
            a->drag = 0;
            ReleaseCapture();
            a->updateStatus();
        }
        return 0;
    case WM_RBUTTONDOWN: {
        POINT pt = {GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        RECT rc;
        GetClientRect(h, &rc);
        a->clickX = a->panX + (pt.x - rc.right / 2.0) / a->zoom;
        a->clickY = a->panY - (pt.y - rc.bottom / 2.0) / a->zoom;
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
        int delta = (short)HIWORD(w);
        if (GetKeyState(VK_SHIFT) & 0x8000) {
            if (a->sel && a->sel->hasKey("Base")) {
                std::vector<std::string> p = a->sel->vals("Pos");
                if (p.size() >= 3) {
                    double z = atof(p[2].c_str()) + (delta > 0 ? 1000 : -1000);
                    a->sel->setVals("Pos", {p[0], p[1], fmtN(z)});
                    a->syncRows();
                    a->refreshCanvas();
                    UpdateWindow(h);
                }
            }
        } else {
            a->zoom *= (float)pow(1.15, delta / 120.0);
            if (a->zoom < 0.0005f) a->zoom = 0.0005f;
            if (a->zoom > 2.0f) a->zoom = 2.0f;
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
                if (w == VK_LEFT) x -= step;
                if (w == VK_RIGHT) x += step;
                if (w == VK_UP) y += step;
                if (w == VK_DOWN) y -= step;
                a->pushUndo();
                a->sel->setVals("Pos", {fmtN(x), fmtN(y), p[2]});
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

static LRESULT CALLBACK insProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_COMMAND) {
        HWND main = GetParent(h);
        if (main) SendMessageW(main, WM_COMMAND, w, l);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static bool isProtected(Sec* s) {
    if (!s || !s->parent) return true;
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
        bool prot = false;
        TRef* r = a->t2o.count(hit) ? &a->t2o[hit] : nullptr;
        if (r && r->kind == 0) prot = isProtected((Sec*)r->p);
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

static LRESULT CALLBACK mainProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    App* a = g_app;
    switch (m) {
    case WM_CREATE: {
        INITCOMMONCONTROLSEX icc = {sizeof(icc), ICC_TREEVIEW_CLASSES | ICC_BAR_CLASSES};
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
        a->hCanvas = CreateWindowExW(0, kCanvas, L"", WS_CHILD | WS_VISIBLE | WS_BORDER | WS_CLIPSIBLINGS,
            0, 0, 0, 0, h, (HMENU)IDC_CANVAS, a->inst, nullptr);
        a->hIns = CreateWindowExW(0, kIns, L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS,
            0, 0, 0, 0, h, nullptr, a->inst, nullptr);
        a->lblInfo = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, a->hIns, (HMENU)IDC_INFO, a->inst, nullptr);
        SendMessageW(a->lblInfo, WM_SETFONT, (WPARAM)a->hFont, TRUE);
        a->hStatus = CreateWindowExW(0, STATUSCLASSNAMEW, L"",
            WS_CHILD | WS_VISIBLE | SBARS_SIZEGRIP, 0, 0, 0, 0, h, (HMENU)IDC_STATUS, a->inst, nullptr);
        int widths[] = {360, 380, -1};
        SendMessageW(a->hStatus, SB_SETPARTS, 3, (LPARAM)widths);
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
            {L"Jump spots", IDM_JUMP_SPOTS},
        };
        HWND* slots[] = {
            &a->hBtnPlanet, &a->hBtnSun, &a->hBtnAst, &a->hBtnWreck, &a->hBtnJump,
            &a->hBtnRoute, &a->hBtnEmpire, &a->hBtnValidate, &a->hBtnJumpSpots,
        };
        for (size_t i = 0; i < sizeof(barBtns) / sizeof(barBtns[0]); i++) {
            HWND b = CreateWindowExW(0, L"BUTTON", barBtns[i].txt, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                0, 0, 10, 10, h, (HMENU)(INT_PTR)barBtns[i].id, a->inst, nullptr);
            SendMessageW(b, WM_SETFONT, (WPARAM)a->hFont, TRUE);
            *slots[i] = b;
        }
        {
            HMENU m = CreateMenu();
            HMENU f = CreatePopupMenu();
            AppendMenuW(f, MF_STRING, IDM_NEW, L"&New map\tCtrl+N");
            AppendMenuW(f, MF_STRING, IDM_OPEN, L"&Open...\tCtrl+O");
            AppendMenuW(f, MF_STRING, IDM_SAVE, L"&Save\tCtrl+S");
            AppendMenuW(f, MF_STRING, IDM_SAVEAS, L"Save &as...");
            AppendMenuW(f, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(f, MF_STRING, IDM_DEPLOY, L"&Deploy to game...");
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
                {FVIRTKEY | FCONTROL, 'C', IDM_COPY},
                {FVIRTKEY | FCONTROL, 'V', IDM_PASTE},
                {FVIRTKEY, VK_DELETE, IDM_DEL},
            };
            HACCEL ha = CreateAcceleratorTableW(accs, 8);
            SetPropW(h, L"accel", (HANDLE)ha);
        }
        return 0;
    }
    case WM_SIZE: {
        RECT rc;
        GetClientRect(h, &rc);
        int w = rc.right, ht = rc.bottom;
        int toolH = 0;
        int barH = 36;
        int x = 8;
        MoveWindow(a->chkSysOnly, x, toolH + 8, 150, 22, TRUE);
        x += 156;
        MoveWindow(a->cboSys, x, toolH + 5, 160, 320, TRUE);
        x += 168;
        MoveWindow(a->hSep1, x, toolH + 5, 2, 26, TRUE);
        x += 10;
        struct Bs { HWND hw; int wd; };
        Bs bs[] = {
            {a->hBtnPlanet, 58}, {a->hBtnSun, 44}, {a->hBtnAst, 72}, {a->hBtnWreck, 58},
            {a->hBtnJump, 90}, {a->hBtnRoute, 52}, {a->hBtnEmpire, 64}, {a->hBtnValidate, 70},
        };
        for (auto& b : bs) {
            MoveWindow(b.hw, x, toolH + 4, b.wd, 26, TRUE);
            x += b.wd + 6;
        }
        MoveWindow(a->hSep2, x, toolH + 5, 2, 26, TRUE);
        x += 10;
        MoveWindow(a->hBtnJumpSpots, x, toolH + 4, 96, 26, TRUE);
        MoveWindow(a->hBarLine, 0, toolH + barH - 3, w, 2, TRUE);
        int contentTop = toolH + barH;
        int stH = 22;
        MoveWindow(a->hTree, 0, contentTop, 380, ht - contentTop - stH, TRUE);
        MoveWindow(a->hCanvas, 380, contentTop, w - 380 - 380, ht - contentTop - stH, TRUE);
        MoveWindow(a->hIns, w - 380, contentTop, 380, ht - contentTop - stH, TRUE);
        int y = 8;
        for (auto& r : a->rows) {
            MoveWindow(r.lbl, 8, y, 138, 24, TRUE);
            MoveWindow(r.ed, 150, y, 190, 24, TRUE);
            MoveWindow(r.del, 344, y, 28, 24, TRUE);
            y += 28;
        }
        MoveWindow(a->lblInfo, 8, y, 350, 40, TRUE);
        SendMessageW(a->hStatus, WM_SIZE, 0, 0);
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
                a->flushRows(true);
                TRef* r = (TRef*)tv->itemNew.lParam;
                if (r && r->kind == 0) {
                    Sec* s = (Sec*)r->p;
                    a->sel = s;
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
                } else if (r && r->kind == 1) {
                    a->selKey = (Key*)r->p;
                    a->selKeyOwner = a->keyOwner.count(a->selKey) ? a->keyOwner[a->selKey] : nullptr;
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
            if (code == EN_CHANGE || code == CBN_EDITCHANGE) {
                if (!a->liveDirty) { a->pushUndo(); a->liveDirty = true; }
                PostMessageW(h, WM_APP + 2, 0, 0);
            } else if (code == CBN_SELCHANGE) {
                PostMessageW(h, WM_APP + 3, 0, 0);
            } else if (code == EN_KILLFOCUS || code == CBN_KILLFOCUS) {
                PostMessageW(h, WM_APP + 1, 0, 0);
            }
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
        case IDM_JUMP_SPOTS: jumpSpotsDlg(h, a); break;
        case IDM_VALIDATE: {
            if (a->doc) {
                std::vector<Issue> issues = validate(a->doc);
                if (issues.empty()) MessageBoxA(h, "No problems found.", "Validate", MB_OK | MB_ICONINFORMATION);
                else showIssues(h, issues, "Validate");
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
                a->curSys = sys[idx];
                if (a->sysOnlyView) a->rebuildTree();
                a->refreshCanvas();
                a->updateStatus();
            }
        }
        return 0;
    }
    case WM_APP + 1:
        if (a && !a->updating) {
            a->flushRows(true);
        }
        return 0;
    case WM_APP + 2:
        if (a && !a->updating) {
            a->flushRows(false);
            a->liveDirty = true;
        }
        return 0;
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
        if (a->dirty) {
            int r = MessageBoxW(h, L"Save changes before exit?", L"Exit", MB_YESNOCANCEL | MB_ICONQUESTION);
            if (r == IDCANCEL) return 0;
            if (r == IDYES) {
                if (a->filePath.empty()) {
                    std::string p;
                    if (fileDlg(h, true, p)) a->save(p);
                    else return 0;
                } else {
                    a->save(a->filePath);
                }
            }
        }
        DestroyWindow(h);
        return 0;
    }
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

App* createApp(HINSTANCE inst) {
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
    ShowWindow(a->hMain, SW_SHOW);
    UpdateWindow(a->hMain);
    scanGameData();
    return a;
}

int runApp(App* app) {
    HACCEL ha = (HACCEL)GetPropW(app->hMain, L"accel");
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        if (ha && TranslateAcceleratorW(app->hMain, ha, &msg)) continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return (int)msg.wParam;
}

void runUiTest(App* a) {
    const char* logPath = "maped_uitest.txt";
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
        dumpRect("btnJumpSpots", a->hBtnJumpSpots);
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
            std::string savePath = "maped_new_saved.inf";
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
                rep("jump spots: " + std::to_string(spots.size()) + " (" + std::to_string(pairs) + " pairs, " + std::to_string(broken) + " broken)");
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
                        std::string b = e->val("Base");
                        if (b.find("Sun") == std::string::npos && b != "Planet" && b != "PlanetMoon") continue;
                        Sec* nm = e->sub("Name");
                        std::string en = nm ? nm->val("english") : "";
                        if (!en.empty() && en != "0") addUnique(names, en);
                        else addUnique(names, e->name);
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
            std::string gd = a->w2u(kGameDir);
            Sec* tpl = copyFriendsSection(gd, "Planet types");
            if (!tpl || tpl->secs.empty()) { rep("FAIL: template [Planet types] extraction"); fails++; }
            else rep("ok: template [Planet types] extracted (" + std::to_string(tpl->secs.size()) + " types)");
            delete tpl;
            std::string savePath = "maped_saved.inf";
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
                int envIdx = -1, microIdx = -1;
                for (size_t i = 0; i < items.size(); i++) {
                    if (items[i] == "Suns") hasSuns = true;
                    if (items[i] == "Empires") hasEmpires = true;
                    if (items[i].rfind("Map:", 0) == 0) hasMap = true;
                    if (items[i] == "Environment") envIdx = (int)i;
                    if (items[i].rfind("    micro_", 0) == 0 && microIdx < 0) microIdx = (int)i;
                }
                if (hasSuns && !hasEmpires && !hasMap) rep("ok: sys-only view shows current system groups only");
                else { rep("FAIL: sys-only view wrong (suns=" + std::to_string(hasSuns) + " emp=" + std::to_string(hasEmpires) + " map=" + std::to_string(hasMap) + ")"); fails++; }
                if (envIdx >= 0 && microIdx > envIdx) rep("ok: micro asteroids listed under Environment");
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
