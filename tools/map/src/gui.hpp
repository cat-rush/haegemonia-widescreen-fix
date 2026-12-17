#pragma once
#include <windows.h>
#include <commctrl.h>
#include <string>
#include <vector>
#include <map>
#include "model.hpp"

namespace hmap {

struct Ent {
    Sec* sec = nullptr;
    std::string id, base, owner, name;
    float x = 0, y = 0, z = 0, sc = 1;
    double diameter = 0;
    double ringInnerPx = 0, labelExtentPx = 0;
};

struct Row {
    HWND lbl = nullptr, aux = nullptr;
    HWND ed = nullptr;
    HWND del = nullptr;
    Key* k = nullptr;
    Sec* owner = nullptr;
    std::string disp;
    std::string fname;
    std::string displayed;
};

struct TRef {
    int kind;
    void* p;
};

struct App {
    HINSTANCE inst = nullptr;
    HWND hMain = nullptr, hTree = nullptr, hCanvas = nullptr, hStatus = nullptr, hIns = nullptr;
    HWND cboSys = nullptr, lblInfo = nullptr, chkSysOnly = nullptr;
    HWND hBarLine = nullptr, hSep1 = nullptr, hSep2 = nullptr;
    HWND hBtnPlanet = nullptr, hBtnSun = nullptr, hBtnAst = nullptr, hBtnWreck = nullptr, hBtnJump = nullptr;
    HWND hBtnRoute = nullptr, hBtnEmpire = nullptr, hBtnValidate = nullptr;
    bool sysOnlyView = false;
    bool clickCreate = false;
    double clickX = 0, clickY = 0;
    HFONT hFont = nullptr;
    Doc* doc = nullptr;
    Sec* curSys = nullptr;
    Sec* sel = nullptr;
    Key* selKey = nullptr;
    Sec* selKeyOwner = nullptr;
    Sec* clipboard = nullptr;
    float zoom = 0.02f;
    float panX = 0, panY = 0;
    bool rotateCW = false;
    int drag = 0;
    int scrollY = 0;
    bool dragMoved = false;
    POINT last = { 0, 0 };
    bool dirty = false, updating = false, noUndo = false, liveDirty = false, baseChanged = false;
    std::string filePath, sourceDir;
    std::vector<std::string> undo, redo;
    std::vector<Row> rows;
    std::map<HTREEITEM, TRef> t2o;
    std::map<Sec*, HTREEITEM> s2t;
    std::map<Key*, HTREEITEM> k2t;
    std::map<Key*, Sec*> keyOwner;

    void newDoc();
    bool load(const std::string& p);
    bool save(const std::string& p);
    void deploy(bool sharedText = false, const std::string& exportParent = "");
    void rebuildTree();
    void rebuildSysCombo();
    void rebuildInspector();
    void refreshCanvas();
    void selectSec(Sec* s);
    void selectKey(Key* k, Sec* owner);
    void pushUndo();
    void doUndo(bool redo);
    void flushRows(bool recordUndo);
    void syncRows(const char* field = "Pos");
    void updateLabel(Sec* s);
    void updateStatus();
    void setDirty();
    void updateTitle();
    void addEntity(const std::string& base);
    void addEntityAt(const std::string& base, double wx, double wy);
    void addEmpire();
    void addJumpRoute();
    void connectSystems(Sec* from, Sec* to);
    void deleteNode(Sec* e);
    void copySel();
    void pasteSel();
    void collectEnts(Sec* sys, std::vector<Ent>& out);
    Sec* sysOfEntity(Sec* e);
    Sec* pickEntity(const std::vector<Ent>& ents, POINT pt);
    std::vector<Sec*> systems();
    std::vector<Sec*> entitiesOf(Sec* sys);
    std::string entLabel(Sec* e);
    static std::string w2u(const std::wstring& w);
    static std::wstring u2w(const std::string& s);
    static std::string getW(HWND h);
    static void setW(HWND h, const std::string& s);
};

App* createApp(HINSTANCE inst);
int runApp(App* a);
void runUiTest(App* a);

}
