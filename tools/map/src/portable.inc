// Stock LOI reads one description string. Resolve editor-side source keys before
// writing the playable copy; never expect the game to discover a sidecar.
static std::string keyOf(const std::string& s) {
    return s.size()>3 && s.rfind("#i",0)==0 && s.back()=='#' ? s.substr(2,s.size()-3) : "";
}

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
