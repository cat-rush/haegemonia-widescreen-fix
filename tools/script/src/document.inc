// Document lifetime, revision history and inspector writeback.
std::string App::serialize() { return doc ? serializeXml(doc) : ""; }

std::vector<int> App::selPath() const {
    std::vector<int> p;
    for (auto n=sel; n && n->parent; n=n->parent) p.push_back((int)n->index());
    std::reverse(p.begin(),p.end());
    return p;
}
Node* App::nodeFromPath(const std::vector<int>& path) {
    auto n=doc;
    for (int i:path) {
        if (!n || (size_t)i>=n->children.size()) return nullptr;
        n=n->children[i];
    }
    return n;
}
void App::updateTitle() {
    if (hMain) setW(hMain,(filePath.empty()?"Untitled":filePath)+(dirty?" *":"")+
                  (packed?"   [packed]":"   [text]")+"  -  Haegemonia Script Editor");
}
void App::setDirty() { dirty=true; updateTitle(); }
Snapshot App::snapshot() {
    Snapshot s;
    s.xml=serialize();
    s.selection=selPath();
    if (hTree) {
        auto it=i2n.find(TreeView_GetFirstVisible(hTree));
        if (it!=i2n.end()) s.top=it->second->id;
    }
    walk(doc,[&](Node* n){ s.view.emplace_back(n->id,n->expanded); });
    return s;
}
static std::unique_ptr<Node> materialize(const Snapshot& s) {
    std::unique_ptr<Node> root(parseXml(s.xml));
    size_t index=0;
    walk(root.get(),[&](Node* n){
        auto state=s.view.at(index++);
        n->id=state.first;
        n->expanded=state.second;
    });
    return root;
}
void App::pushUndo() {
    if (noUndo || !doc) return;
    undo.push_back(snapshot());
    restoreTop=undo.back().top;
    if (undo.size()>100) undo.erase(undo.begin());
    redo.clear();
    setDirty();
}
void App::doUndo(bool redoMode) {
    flushFields();
    auto& from=redoMode?redo:undo;
    auto& to=redoMode?undo:redo;
    if (from.empty()) return;
    try {
        auto restored=materialize(from.back());
        to.push_back(snapshot());
        resetBlocks(*this,false);
        delete doc;
        doc=restored.release();
        sel=nodeFromPath(from.back().selection);
        if (!sel) sel=doc;
        restoreTop=from.back().top;
        dirty=from.back().xml!=baseline.xml;
        from.pop_back();
        refreshAll();
        updateTitle();
    } catch (const std::exception& e) { error(*this,e.what()); }
}
void App::flushFields() {
    if (liveDirty && doc) {
        dirty=serialize()!=baseline.xml;
        updateTitle();
    }
    liveDirty=false;
    liveField=nullptr;
}

// Only a notification from the actual edited field may change the model. A
// selection change is never an instruction to normalize the remaining fields.
void App::editField(HWND h,int code) {
    if (!sel || updating || !h) return;
    if (code==EN_KILLFOCUS || code==CBN_KILLFOCUS) { flushFields(); return; }
    bool toggle=h==chkRem && code==BN_CLICKED;
    bool choice=code==CBN_SELCHANGE;
    if (!toggle && !choice && code!=EN_CHANGE && code!=CBN_EDITCHANGE) return;
    std::string value=getText(h);
    if (choice) {
        auto i=SendMessageW(h,CB_GETCURSEL,0,0);
        if (i==CB_ERR) return;
        std::wstring w(SendMessageW(h,CB_GETLBTEXTLEN,i,0)+1,0);
        SendMessageW(h,CB_GETLBTEXT,i,(LPARAM)w.data());
        value=w2u(w);
    }
    std::string key;
    if (h==edValue) key="Value";
    else if (h==cboType) key="Type";
    else if (h==edComment) key="Comment";
    else if (h==edLifetime) key="Lifetime";
    else if (h==cboReturnType) key="ReturnType";
    else if (toggle) { key="Rem"; value=SendMessageW(h,BM_GETCHECK,0,0)==BST_CHECKED?"1":""; }
    else if (h!=edLabel && h!=edPName && h!=edExpr && h!=cboName) return;
    if (value==(key.empty()?sel->text:sel->attr(key))) return;
    if (liveField!=h || choice || toggle) pushUndo();
    liveField=h;
    liveDirty=true;
    if (key.empty()) sel->text=value;
    else if (value.empty() && key!="Value") sel->delAttr(key);
    else sel->setAttr(key,value);
    updateTreeLabels(sel);
    if (choice || toggle) flushFields();
}

static void adopt(App& a,Node* root,Node* initial,const std::string& path,bool packed) {
    a.updating=true;
    a.liveDirty=false;
    a.liveField=nullptr;
    resetBlocks(a,true);
    delete a.doc;
    a.doc=root;
    a.sel=initial;
    a.filePath=path;
    a.packed=packed;
    a.dirty=false;
    a.undo.clear();
    a.redo.clear();
    a.restoreTop=0;
    a.refreshAll();
    a.updating=false;
    a.baseline=a.snapshot();
    a.updateTitle();
}
bool App::canLeave() {
    flushFields();
    if (!dirty || !hMain) return true;
    int answer=MessageBoxW(hMain,L"Save your changes?",L"Unsaved script",MB_YESNOCANCEL|MB_ICONQUESTION);
    return answer==IDNO || (answer==IDYES && saveDialog(false));
}
void App::newDoc() {
    if (!canLeave()) return;
    auto root=new Node("Script");
    root->tail="\n";
    root->expanded=true;
    auto group=root->addChild("Commands");
    group->text="INITIALIZATION";
    group->tail="\n";
    group->expanded=true;
    back.clear();
    adopt(*this,root,group,"",true);
}
bool App::load(const std::string& path,bool prompt) {
    if (prompt && !canLeave()) return false;
    try {
        bool binary=false;
        auto full=fs::absolute(fs::u8path(path)).lexically_normal().u8string();
        std::unique_ptr<Node> root(parseXml(loadScpFile(full,&binary)));
        root->expanded=true;
        auto initial=root.get();
        adopt(*this,root.release(),initial,full,binary);
        return true;
    } catch (const std::exception& e) { error(*this,path+"\n"+e.what()); return false; }
}
bool App::save(const std::string& path,bool binary) {
    flushFields();
    if (!doc) return false;
    try {
        auto state=snapshot();
        auto verified=materialize(state);
        if (serializeXml(verified.get())!=state.xml) throw std::runtime_error("XML verification failed");
        if (hMain && !preflight(*this,path,binary)) return false;
        saveScpFile(path,state.xml,binary);
        filePath=path;
        packed=binary;
        baseline=std::move(state);
        dirty=false;
        updateTitle();
        status(*this,"Saved "+path);
        return true;
    } catch (const std::exception& e) { error(*this,path+"\n"+e.what()); return false; }
}

static bool fileDialog(App& a,std::string& path,bool saving,bool xml=false) {
    std::wstring buffer(32768,0);
    if (saving && !path.empty()) {
        auto p=fs::u8path(path);
        if (lower(p.extension().u8string())==".xml" && !xml) p=p.parent_path()/p.stem();
        if (xml && lower(p.extension().u8string())!=".xml") p+=L".xml";
        if (!xml && lower(p.extension().u8string())!=".scp") p.replace_extension(L".scp");
        if (p.native().size()<buffer.size()) std::copy(p.native().begin(),p.native().end(),buffer.begin());
    }
    OPENFILENAMEW ofn={};
    ofn.lStructSize=sizeof(ofn);
    ofn.hwndOwner=a.hMain;
    ofn.lpstrFile=buffer.data();
    ofn.nMaxFile=(DWORD)buffer.size();
    ofn.lpstrFilter=!saving ? L"Mission scripts\0*.scp;*.scz;*.xml\0All files\0*.*\0" :
                        xml ? L"XML text\0*.xml\0" : L"Packed script\0*.scp\0";
    ofn.lpstrDefExt=saving ? (xml?L"xml":L"scp") : nullptr;
    ofn.lpstrTitle=!saving ? L"Open mission script" : xml ? L"Export XML copy" : L"Save packed script";
    ofn.Flags=OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST|(saving?OFN_OVERWRITEPROMPT:OFN_FILEMUSTEXIST);
    if (!(saving?GetSaveFileNameW(&ofn):GetOpenFileNameW(&ofn))) return false;
    path=App::w2u(buffer);
    if (saving && lower(fs::u8path(path).extension().u8string())!=(xml?".xml":".scp")) {
        error(a,xml?"Use .xml for text exports.":"Use .scp for packed scripts. Use Export XML for text.");
        return false;
    }
    return true;
}
bool App::saveDialog(bool saveAs,bool xml) {
    auto path=filePath;
    if ((saveAs || xml || path.empty() || !packed || lower(fs::u8path(path).extension().u8string())!=".scp") &&
        !fileDialog(*this,path,true,xml)) return false;
    if (!xml) return save(path,true);
    flushFields();
    try {
        auto text=serialize();
        std::unique_ptr<Node> check(parseXml(text));
        if (!preflight(*this,path,false)) return false;
        saveScpFile(path,text,false);
        status(*this,"Exported XML copy: "+path);
        return true;
    } catch (const std::exception& e) { error(*this,e.what()); return false; }
}
