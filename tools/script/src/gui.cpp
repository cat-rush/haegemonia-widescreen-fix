#include "gui.hpp"
#include "catalog.hpp"
#include "inflate.hpp"
#include <commdlg.h>
#include <windowsx.h>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <set>
#include <cctype>
#include <cstring>

namespace scp {
namespace fs = std::filesystem;
static App* g_app;
enum {
    IDC_PALETTE=100, IDC_TREE, IDC_STATUS, IDC_SEARCH, IDC_NAMECOMBO, IDC_LABELEDIT,
    IDC_LIFETIMEEDIT, IDC_REMCHECK, IDC_COMMENTEDIT, IDC_TYPECOMBO, IDC_VALUEEDIT,
    IDC_RETURNTYPECOMBO, IDC_EXPREDIT, IDC_PNAMEEDIT,
    IDM_NEW=1000, IDM_OPEN, IDM_SAVE, IDM_SAVEPACKED, IDM_SAVEAS, IDM_EXIT,
    IDM_UNDO, IDM_REDO, IDM_INS_COMMAND, IDM_INS_GROUP, IDM_INS_PARAM, IDM_INS_CONDITIONS,
    IDM_INS_CONDITION, IDM_INS_SELECT, IDM_INS_SWITCH, IDM_INS_INCLUDE, IDM_INS_CALL,
    IDM_INS_RUN, IDM_INS_RETURN, IDM_INS_ONDEATH, IDM_INS_ONPROD, IDM_INS_ONDEST,
    IDM_INS_ONJUMPSTART, IDM_INS_ONJUMPEND, IDM_INS_ONJUMPSIG, IDM_INS_INITVARS,
    IDM_DEL, IDM_UP, IDM_DN, IDM_DUP, IDM_REM, IDM_EXPAND_ALL, IDM_COLLAPSE_ALL,
    IDM_EXPAND_CHILDREN, IDM_COLLAPSE_CHILDREN, IDM_ABOUT,
    IDM_EXPORT, IDM_VALIDATE, IDM_CHANGES, IDM_FIND, IDM_REFS, IDM_TIMERS, IDM_FOLLOW,
    IDM_BACK, IDM_COPY, IDM_PASTE, IDM_NEST, IDM_ONABORT, IDM_STEP, IDM_PALETTE,
    IDM_TREE, IDM_BLOCKS, IDM_WIDE, IDM_FOCUS, IDM_OUTLINE, IDM_ZOOMIN, IDM_ZOOMOUT, IDM_ZOOMRESET
};

std::string App::w2u(const std::wstring& w) {
    int len=(int)wcslen(w.c_str());
    int n=WideCharToMultiByte(CP_UTF8,0,w.data(),len,nullptr,0,nullptr,nullptr);
    std::string s(n,'\0');
    if (n) WideCharToMultiByte(CP_UTF8,0,w.data(),len,s.data(),n,nullptr,nullptr);
    return s;
}
std::wstring App::u2w(const std::string& s) {
    int n=MultiByteToWideChar(CP_UTF8,0,s.data(),(int)s.size(),nullptr,0);
    std::wstring w(n,0);
    if (n) MultiByteToWideChar(CP_UTF8,0,s.data(),(int)s.size(),w.data(),n);
    return w;
}
static void setW(HWND h,const std::string& s) { SetWindowTextW(h,App::u2w(s).c_str()); }
std::string App::getText(HWND h) {
    std::wstring text(GetWindowTextLengthW(h)+1,0);
    GetWindowTextW(h,text.data(),(int)text.size());
    return w2u(text);
}
static std::string lower(std::string s) {
    for (char& c:s) if (c>='A' && c<='Z') c+='a'-'A';
    return s;
}
static bool eventTag(const std::string& t) { return t.compare(0,2,"On")==0; }
static bool scriptLink(const std::string& t) { return t=="Include" || t=="RunScript" || t=="CallScript"; }
static bool containerTag(const std::string& t) {
    return t=="Script" || t=="Commands" || t=="Select" || t=="Switch" || t=="InitVariables" || eventTag(t);
}
static Node* child(Node* n,const std::string& tag) {
    if (n) for (Node* c:n->children) if (c->tag==tag) return c;
    return nullptr;
}
static bool mutedBranch(const Node* n) {
    for (;n;n=n->parent) if (n->attr("Rem")=="1") return true;
    return false;
}
static bool hasActiveTest(const Node* parent,const Node* except=nullptr) {
    for (auto n:parent->children)
        if (n!=except && n->tag=="Condition" && n->attr("Rem")!="1") return true;
    return false;
}
static std::string testLabel(const Node* n) {
    return n->text.find_first_not_of(" \r\n\t")==std::string::npos?"(enter condition)":n->text;
}
static std::string parameter(const Node* n, const std::string& name) {
    for (auto p:n->children) if (p->tag=="Parameters")
        for (auto c:p->children) if (c->tag=="Parameter" && c->text==name) return c->attr("Value");
    return {};
}
static void walk(Node* n,const std::function<void(Node*)>& fn) {
    if (!n) return;
    fn(n);
    for (auto c:n->children) walk(c,fn);
}
static void error(App& a,const std::string& message) {
    if (a.hMain) MessageBoxW(a.hMain,App::u2w(message).c_str(),L"Script Editor",MB_ICONERROR);
}
static void status(App& a,const std::string& text) {
    if (a.hStatus) SendMessageW(a.hStatus,SB_SETTEXTW,0,(LPARAM)App::u2w(text).c_str());
}
struct Row { std::string text; Node* node=nullptr; const CmdInfo* command=nullptr; };
using Rows=std::vector<Row>;
static int choose(App&,const wchar_t*,Rows&,const wchar_t*,std::string* filter=nullptr);
static bool preflight(App&,const std::string& path,bool packed);
static void action(App&,int);
static void updateBlocks(App&,bool reveal);
static void resetBlocks(App&,bool newDocument);
static void dragBlocks(App&,POINT);
static void clearBlockDrag(App&);

#include "dpi.inc"
#include "document.inc"
#include "editing.inc"
#include "review.inc"
#include "navigation.inc"
#include "tree.inc"
#include "blocks.inc"
#include "window.inc"
}
