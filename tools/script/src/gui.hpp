#pragma once
#include <windows.h>
#include <commctrl.h>
#include <string>
#include <vector>
#include <map>
#include "model.hpp"

namespace scp {

struct Snapshot {
    std::string xml;
    std::vector<int> selection;
    std::vector<std::pair<uint64_t,bool>> view;
    uint64_t top = 0;
};

struct Location { std::string path; std::vector<int> selection; };
struct Blocks;

struct App {
    HINSTANCE inst = nullptr;
    HWND hMain = nullptr;
    HWND hTool = nullptr;
    HWND hSearch = nullptr;
    HWND hHelp = nullptr;
    HWND hPalette = nullptr;
    HWND hTree = nullptr;
    HWND hBlocks = nullptr;
    Blocks* blocks = nullptr;
    bool blockMode = false;
    HWND hStatus = nullptr;
    HWND hInsGroup = nullptr;
    HWND cboName = nullptr, edLabel = nullptr, edLifetime = nullptr, chkRem = nullptr,
         edComment = nullptr, cboType = nullptr, edValue = nullptr, cboReturnType = nullptr,
         edExpr = nullptr, edPName = nullptr;
    HWND lblName = nullptr, lblLabel = nullptr, lblLifetime = nullptr, lblComment = nullptr,
         lblType = nullptr, lblValue = nullptr, lblExpr = nullptr, lblPName = nullptr,
         lblReturnType = nullptr;
    HFONT hFont = nullptr;
    int lineHeight = 18;
    int preferredLeft = 230, preferredRight = 325, inspectorScroll = 0;
    bool hidePalette = false;

    int leftWidth = 230, rightWidth = 355, splitter = 0;
    Node* dragging = nullptr;
    const char* paletteDrag = nullptr;
    Node* dropParent = nullptr;
    size_t dropIndex = 0;

    Node* doc = nullptr;
    Node* sel = nullptr;
    std::string filePath;
    bool dirty = false;
    bool packed = false;
    bool updating = false;
    bool liveDirty = false;
    bool noUndo = false;
    HWND liveField = nullptr;
    Snapshot baseline;
    std::vector<Snapshot> undo, redo;
    std::vector<Location> back;
    std::string query;
    uint64_t restoreTop = 0;
    std::map<Node*, HTREEITEM> n2i;
    std::map<HTREEITEM, Node*> i2n;

    ~App() { if (doc) delete doc; }

    void newDoc();
    bool load(const std::string& path, bool prompt = true);
    bool save(const std::string& path, bool asPacked);
    bool saveDialog(bool saveAs, bool xml = false);
    bool canLeave();
    Snapshot snapshot();
    void editField(HWND control, int code);
    void rebuildTree();
    void rebuildInspector();
    void refreshAll();
    void selectNode(Node* n);
    void pushUndo();
    void doUndo(bool redoMode);
    Node* insertCommand(const std::string& name);
    Node* insertCommandAt(const std::string& name, Node* parent, size_t idx);
    bool moveNodeTo(Node* n, Node* parent, size_t idx);
    Node* insertParameter();
    Node* insertCondition(bool nested = false);
    Node* insertStructural(const std::string& tag);
    void deleteSel();
    void moveSel(int dir);
    void duplicateSel();
    void toggleRem();
    void flushFields();
    void updateTreeLabels(Node* n);
    void setDirty();
    void updateTitle();
    std::string serialize();
    std::vector<int> selPath() const;
    Node* nodeFromPath(const std::vector<int>& p);
    static std::string w2u(const std::wstring& w);
    static std::wstring u2w(const std::string& s);
    static std::string wc(const wchar_t* w) { return w2u(w); }
    static std::string labelOf(const Node* n);
    static std::string getText(HWND h);
};

App* createApp(HINSTANCE inst);
int runApp(App* app);
void runUiTest(App* app);

}
