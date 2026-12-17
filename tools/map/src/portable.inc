// Stock LOI reads one description string. Resolve editor-side source keys before
// writing the playable copy; never expect the game to discover a sidecar.
static std::string keyOf(const std::string& s) {
    return s.size()>3 && s.rfind("#i",0)==0 && s.back()=='#' ? s.substr(2,s.size()-3) : "";
}

// Compare packed bytes, not names: even a small author edit makes a script custom.
static bool defaultScript(std::string& packed,std::string& why,bool adapt=true) {
    auto res=FindResourceW(nullptr,MAKEINTRESOURCEW(adapt?2:3),RT_RCDATA);
    auto data=res?LoadResource(nullptr,res):nullptr;
    auto bytes=data?static_cast<const char*>(LockResource(data)):nullptr;
    DWORD size=res?SizeofResource(nullptr,res):0;
    if (!bytes || !size) {
        why="Map Editor is missing the built-in skirmish script.";
        return false;
    }
    packed=scp::compressScp(std::string(bytes,size));
    return true;
}

static std::string scriptName(Sec* root) {
    auto name=root->val("Script");
    return name.empty()?root->val("MultiPlayerName")+".scp":name;
}

static std::string scriptSource(App* app,const std::string& script) {
    if (!app->sourceDir.empty() && fileExists(app->sourceDir+script)) return app->sourceDir+script;
    return {};
}

static bool checkStarterIncludes(std::string& why) {
    for (std::string name:{"legionsofiron.scp","generateempirenames.scp","randomevents.scp","heroorganizer.scp"}) {
        if (!fileExists(gameLevelsDir()+"\\RandomEvents\\"+name)) {
            why="Missing shared script: RandomEvents\\"+name;
            return false;
        }
    }
    return true;
}

static bool createScript(const std::string& dst,const std::string& packed) {
    auto path=App::u2w(dst);
    HANDLE h=CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (h==INVALID_HANDLE_VALUE) return false;
    DWORD n=0;
    bool ok=WriteFile(h,packed.data(),(DWORD)packed.size(),&n,nullptr) && n==packed.size();
    if (!CloseHandle(h) || !ok) {DeleteFileW(path.c_str());return false;}
    return true;
}

// Shared by Save, Save As, export and deployment. Write the script immediately
// before the level, so a failed level replacement can undo just this change.
struct MapScript {
    std::string dst,source,before,packed;
    bool exists=false,starter=false;

    bool prepare(Sec* root,const std::string& destination,const std::string& src,std::string& why) {
        dst=destination;
        exists=fileExists(dst);
        source=exists?dst:src;
        if (!source.empty()) before=readFile(source);
        bool adapt=adaptHomeToRace(root);
        std::string other;
        if (!defaultScript(packed,why,adapt) || !defaultScript(other,why,!adapt)) return false;
        starter=source.empty() || before==packed || before==other;
        return true;
    }
    bool replacing() const {return exists && starter && before!=packed;}
    bool publish() const {
        if (replacing()) return readFile(dst)==before && writeFile(dst,packed);
        if (exists) return true;
        if (starter) return createScript(dst,packed);
        return CopyFileW(App::u2w(source).c_str(),App::u2w(dst).c_str(),TRUE)!=0;
    }
    bool rollback() const {
        if (replacing()) return readFile(dst)==packed && writeFile(dst,before);
        return exists || DeleteFileW(App::u2w(dst).c_str());
    }
};

static bool prepareMapText(App* app, Doc* out, bool shared, std::string& why) {
    auto* root=out->root;
    std::string local=app->sourceDir.empty()?"":readFile(app->sourceDir+"MapText.txt");
    auto ok=[](const std::string& s){return plainText(s) && s.find('#')==std::string::npos && !s.empty() && s.front()!='[';};
    if (!local.empty()) {
        std::function<bool(Sec*)> resolve=[&](Sec* sec) {
            for (auto& k:sec->keys) {
                if (sec->name!="Name" && k.name!="OrbitsAround" && k.name!="MultiPlayerDesc") continue;
                if (k.vals.size()!=1) continue;
                std::string key=keyOf(k.vals.front().s);
                if (key.empty()) continue;
                auto line=tableLine(local,key);
                if (line.empty()) continue;
                if (!ok(line)) {why="Use plain ASCII without double quotes or # in MapText.txt: ["+key+"]";return false;}
                k.original.clear(); k.vals.front()=Val(line,true); markDirty(sec);
            }
            for (auto* sub:sec->secs) if (!resolve(sub)) return false;
            return true;
        };
        if (!resolve(root)) return false;
    }
    auto draft=descriptionDraft(root,false);
    std::string desc=root->val("MultiPlayerDesc"), key=keyOf(desc);
    if (shared) {
        if (!draft.empty() && draft==desc) root->setVal("MultiPlayerDesc",sharedKey(root,draft,descriptionDraft(root,true)));
        return true;
    }
    if (!key.empty()) {
        desc=key.rfind("MULTIDESC_HMAP_",0)==0?draft:"";
        std::string dir=App::w2u(kGameDir)+"\\Game_Inf\\GameText\\English\\";
        for (auto file:{"GAMETEXT_NEW_E.txt","GAMETEXT_PATCH_E.txt","GAMETEXT_E.txt"})
            if (desc.empty()) desc=tableLine(readFile(dir+file),key);
    }
    if (!ok(desc)) {
        why="Enter a plain English description in General settings before exporting this map. Use ASCII without double quotes or # markup.";
        return false;
    }
    root->setVal("MultiPlayerDesc",desc);
    root->key("MultiPlayerDesc")->vals.front().q=true;
    return true;
}

static void exportFolder(App* app) {
    HRESULT hr=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    BROWSEINFOW info{};
    info.hwndOwner=app->hMain;
    info.lpszTitle=L"Select the parent folder for the new Level Multiplayer folder";
    info.ulFlags=BIF_RETURNONLYFSDIRS|BIF_NEWDIALOGSTYLE;
    auto id=SHBrowseForFolderW(&info);
    wchar_t path[MAX_PATH]={};
    if (id && SHGetPathFromIDListW(id,path)) app->deploy(false,App::w2u(path));
    CoTaskMemFree(id);
    if (SUCCEEDED(hr)) CoUninitialize();
}
