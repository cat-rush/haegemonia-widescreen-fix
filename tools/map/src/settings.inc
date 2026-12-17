static std::string tableLine(const std::string& table, const std::string& key) {
    if (key.empty()) return "";
    size_t start = table.find("[" + key + "]");
    if (start == std::string::npos || (start = table.find('\n',start)) == std::string::npos) return "";
    ++start;
    return table.substr(start, table.find_first_of("\r\n",start)-start);
}

// Keep translations with the map through text saves and undo. Hex keeps the INF
// ASCII while preserving the Windows-1252 bytes used by the two GameText files.
static std::string descriptionMarker(bool german) {
    return german ? "; HMap.Description.DE=" : "; HMap.Description.EN=";
}

static std::string descriptionDraft(Sec* root, bool german) {
    const auto& t = root->trailing;
    auto tag = descriptionMarker(german);
    auto pos = t.find(tag);
    if (pos == std::string::npos) return "";
    std::string out;
    for (pos += tag.size(); pos+1 < t.size() && isxdigit((unsigned char)t[pos]) && isxdigit((unsigned char)t[pos+1]); pos+=2) {
        int c = (int)strtol(t.substr(pos,2).c_str(),nullptr,16);
        if (c < 32) return "";
        out += (char)c;
    }
    return out;
}

static void setDescriptions(Sec* root, const std::string& en, const std::string& de) {
    auto& t = root->trailing;
    for (bool german : {false,true}) {
        auto tag = descriptionMarker(german);
        auto pos = t.find(tag);
        if (pos != std::string::npos) {
            auto end = t.find('\n',pos);
            t.erase(pos, end == std::string::npos ? end : end+1-pos);
        }
        const auto& text = german ? de : en;
        if (text.empty()) continue;
        if (t.empty() || t.back() != '\n') t += "\r\n";
        t += tag;
        const char* hex = "0123456789ABCDEF";
        for (unsigned char c : text) { t += hex[c>>4]; t += hex[c&15]; }
        t += "\r\n";
    }
    root->setVal("MultiPlayerDesc",en);
    root->key("MultiPlayerDesc")->vals.front().q=true;
}

// Keep the opt-out with the document and its undo snapshots. No game key is
// needed and maps made before the checkbox retain the race-aware default.
static const std::string baseOnlyMarker="; HMap.AdaptHomeToRace=0";

static bool adaptHomeToRace(const Sec* root) {
    return root->trailing.find(baseOnlyMarker)==std::string::npos;
}

static void setHomeAdaptation(Sec* root,bool on) {
    if (on==adaptHomeToRace(root)) return;
    auto& text=root->trailing;
    if (on) {
        auto pos=text.find(baseOnlyMarker),end=text.find('\n',pos);
        text.erase(pos,end==std::string::npos?end:end+1-pos);
    } else {
        if (text.empty() || text.back()!='\n') text+="\r\n";
        text+=baseOnlyMarker+"\r\n";
    }
    markDirty(root);
}

static std::string sharedKey(Sec* root,const std::string& en,const std::string& de) {
    // Some stock maps share a description key. Never replace their shared text.
    unsigned hash = 2166136261u;
    for (unsigned char c : root->val("MultiPlayerName")+"\n"+en+"\n"+de) hash = (hash^c)*16777619u;
    char key[64];
    snprintf(key,sizeof key,"#iMULTIDESC_HMAP_%08X#",hash);
    return key;
}

static std::string fromTable(const std::string& text) {
    std::wstring w(text.size(),L'\0');
    if (!text.empty()) w.resize(MultiByteToWideChar(1252,0,text.data(),(int)text.size(),w.data(),(int)w.size()));
    return App::w2u(w);
}

static bool toTable(const std::string& text, std::string& result) {
    if (text.empty()) { result.clear(); return true; }
    auto w = App::u2w(text);
    BOOL replaced = FALSE;
    result.resize(w.size());
    int n = WideCharToMultiByte(1252,WC_NO_BEST_FIT_CHARS,w.data(),(int)w.size(),result.data(),(int)result.size(),nullptr,&replaced);
    result.resize(n);
    return n && !replaced && result.find_first_of("\r\n") == std::string::npos && result.front() != '[';
}

static bool plainText(const std::string& s) {
    return std::all_of(s.begin(),s.end(),[](unsigned char c) { return c >= 32 && c < 127 && c != '"'; });
}

static void changeValue(Sec* s, const std::string& key, const std::string& v) {
    if (s->val(key) != v) s->setVal(key,v);
}

static Sec* ensureSection(Sec* parent, const std::string& name) {
    Sec* c = parent->sub(name);
    return c ? c : parent->addSub(name);
}

static void setLabel(Sec* sec, const std::string& name) {
    Sec* names = ensureSection(sec,"Name");
    for (auto lang : {"english","german","dutch","french","italian","spanish"}) names->setVal(lang,name);
}

struct GeneralSettings : Form {
    explicit GeneralSettings(App* a, bool create=false) :
        Form(a,create?L"New map - General settings":L"General settings",810,566), creating(create) {}
    bool creating;
    std::unique_ptr<Doc> result;
    Sec initial;
    std::vector<std::string> ids, starting, races{"SELECTABLE","HUMAN","KARIAK","DARZOK"};
    std::string original[2];
    std::vector<std::string> teams;
    Sec* defs = nullptr;
    static int row(int i) { return 100 + i*10; }
    void rowEnabled(int i) {
        int b = row(i);
        for (int j=1;j<=6;j++) enable(b+j,checked(b));
    }
    void build() override {
        if (creating) {
            initial.setVal("MultiPlayerName","New Map");
            initial.setVals("PlayerEmpireName",{"Empire1","Empire2","Empire3"});
            initial.setVal("Skirmish","1");
            initial.setVal("WinAutomaticly","1");
        }
        Sec* r = creating?&initial:app->doc->root;
        defs = r->sub("Empires");
        label("Map name",18,14,98); edit(10,r->val("MultiPlayerName"),122,14,248);
        label("Script",391,14,66); edit(11,r->val("Script"),461,14,328);
        SendMessageW(item(11),EM_SETCUEBANNER,TRUE,(LPARAM)L"Automatic: map name + .scp");
        label("English text",18,48,102); edit(12,"",122,48,667);
        label("German text",18,80,102); edit(13,"",122,80,667);
        std::string ref = r->val("MultiPlayerDesc");
        std::string key = ref.size()>3 && ref.rfind("#i",0)==0 && ref.back()=='#' ? ref.substr(2,ref.size()-3) : "";
        for (int i : {0,1}) {
            std::string text = descriptionDraft(r,i);
            if (!i && key.empty()) text=ref;
            if (text.empty() && !key.empty()) {
                auto file = i ? "German\\GAMETEXT_NEW_G.txt" : "English\\GAMETEXT_NEW_E.txt";
                text = tableLine(readFile(App::w2u(kGameDir)+"\\Game_Inf\\GameText\\"+file),key);
            }
            original[i] = trim(fromTable(text));
            set(12+i,original[i]);
            SendMessageW(item(12+i),EM_SETCUEBANNER,TRUE,(LPARAM)(i ? L"Defaults to English" : L"Map description for the multiplayer menu"));
        }
        label("Portable maps show English. German is used by the optional shared GameText deployment.",122,106,667);
        toggle(14,"Skirmish",122,130,124,r->val("Skirmish")=="1");
        toggle(15,"Automatic victory",258,130,174,r->val("WinAutomaticly")=="1");
        toggle(16,"Allow AI",446,130,115,r->val("AIEnabled")!="0");
        label("Default script",18,156,102);
        toggle(19,"Adapt home planet type to race",122,156,259,adaptHomeToRace(r));
        label("Off: shared scripts only. Custom scripts are kept.",391,156,398);
        label("Players",18,185,110); label("Empire name",143,185,190); label("Team",346,185,86);
        label("Race",444,185,108); label("Money",574,185,80); label("Color (RGB)",664,185,125);
        starting = r->vals("PlayerEmpireName");
        ids = starting;
        if (defs) for (auto* e : defs->secs) {
            if (lower(e->name).rfind("empire",0)!=0) continue;
            if (std::none_of(ids.begin(),ids.end(),[&](auto& id){ return lower(id)==lower(e->name); })) ids.push_back(e->name);
        }
        for (int i=1; i<=8; i++) {
            std::string id = "Empire"+std::to_string(i);
            if (ids.size()<8 && std::none_of(ids.begin(),ids.end(),[&](auto& s){return lower(s)==lower(id);})) ids.push_back(id);
            teams.push_back("Team"+std::to_string(i));
        }
        for (int i=0; i<8; ++i) {
            int b = row(i), y = 211+i*32;
            std::unique_ptr<Sec> defaults(makeEmpire(ids[i],i));
            Sec* e = defs ? defs->sub(ids[i]) : nullptr;
            if (!e) e = defaults.get();
            toggle(b,ids[i],18,y,120,i<(int)starting.size());
            auto* names=e->sub("Name");
            auto labelText=names?names->val("english"):"";
            if (labelText.empty()) labelText=defaults->sub("Name")->val("english");
            edit(b+1,labelText,143,y,192);
            auto choose = [&](int id, std::vector<std::string> v, std::string current, int x, int w) {
                int k=0;
                while (k<(int)v.size() && lower(v[k])!=lower(current)) k++;
                if (k==(int)v.size()) v.push_back(current);
                else v[k]=current;
                combo(id,v,k,x,y,w);
            };
            choose(b+2,teams,e->val("Team"),346,88);
            choose(b+3,races,e->val("Race"),444,120);
            edit(b+4,e->val("Money"),574,y,80,true);
            edit(b+5,joinComma(e->vals("Color")),664,y,90);
            button(b+6,"...",758,y-1,31);
            rowEnabled(i);
        }
        if (creating) {
            label("Each checked empire starts with a populated home planet in the first system.",18,476,775);
            label("First system",18,522,98); edit(17,suggestSystem(nullptr,freshSeed()),122,522,208);
            button(18,"Random name",338,520,122);
            footer("Create map");
        } else {
            label("Checked empires are playable. Unchecking keeps their assets. Assign starting planets in the inspector.",18,476,775);
            footer();
        }
    }
    bool event(UINT m, WPARAM w, LPARAM) override {
        if (m!=WM_COMMAND || HIWORD(w)!=BN_CLICKED) return false;
        int id=LOWORD(w);
        if (id==18 && creating) {set(17,suggestSystem(nullptr,freshSeed(),value(17))); return true;}
        if (id<100 || id>=180) return false;
        if (id%10==0) rowEnabled((id-100)/10);
        if (id%10==6) chooseRGB(win,item(id-1));
        return true;
    }
    bool accept() override {
        auto* r=creating?&initial:app->doc->root;
        std::string name=value(10), script=value(11), en,de;
        std::string first=creating?value(17):"";
        if (script.empty()) script=name+".scp";
        if (creating && (!validLeaf(first) || !plainText(first) || first.find_first_of("[]#;,={}")!=std::string::npos ||
                         shortSys(first)!=first || lower(first)=="hyperspace" || lower(first)=="background"))
            return error("Enter a valid first system name without markup or the ' system' suffix.",17);
        if (!plainText(name) || !validLeaf(name) || name.find('#')!=std::string::npos) return error("Enter a valid ASCII map name without markup.",10);
        if (!plainText(script) || !validLeaf(script) || script.size()<5 || lower(script.substr(script.size()-4))!=".scp")
            return error("Enter a script filename ending in .scp.",11);
        if (!toTable(value(12),en) || !toTable(value(13),de)) return error("Use single-line Western European text without a leading bracket.",12);
        bool edited=name!=r->val("MultiPlayerName") || value(12)!=original[0] || value(13)!=original[1] || r->val("MultiPlayerDesc").empty();
        if (edited && (!plainText(en) || en.find('#')!=std::string::npos || de.find('#')!=std::string::npos))
            return error("Use plain ASCII English text without double quotes or # markup for portable maps.",12);
        if (starting.size()>8) return error("More than eight player entries. Review PlayerEmpireName in the inspector.");
        std::vector<std::string> players;
        for (int i=0;i<8;i++) {
            int b=row(i), money;
            if (!checked(b)) continue;
            COLORREF color;
            if (specialEmpire(ids[i])) return error("Special empires cannot be playable. Check PlayerEmpireName.",b);
            if (!plainText(value(b+1)) || value(b+1).empty()) return error("Enter an ASCII empire name.",b+1);
            if (!intValue(value(b+4),0,2147483647,money)) return error("Enter a non-negative amount.",b+4);
            if (!rgbValue(value(b+5),color)) return error("Color needs three values from 0 to 255.",b+5);
            players.push_back(ids[i]);
        }
        if (players.empty()) return error("Select at least one player.");
        // Apply as a single transaction. A cancelled dialog never touches the live tree.
        std::unique_ptr<Doc> work;
        if (creating) {
            work=makeNewMap(win,name,first,players);
            if (!work) return false;
        } else {
            work=std::make_unique<Doc>();
            auto* copy=r->clone();
            delete work->root;
            work->root=copy;
        }
        r=work->root;
        changeValue(r,"MultiPlayerName",name);
        changeValue(r,"Script",script);
        if (edited)
            setDescriptions(r,en.empty()?name:en,de);
        setHomeAdaptation(r,checked(19));
        for (auto [id,k] : {std::pair<int,const char*>{14,"Skirmish"},{15,"WinAutomaticly"},{16,"AIEnabled"}}) {
            bool on = id==16 ? r->val(k)!="0" : r->val(k)=="1";
            if (on!=checked(id)) r->setVal(k,checked(id)?"1":"0");
        }
        Sec* em=ensureSection(r,"Empires");
        if (players!=starting) r->setVals("PlayerEmpireName",players);
        for (int i=0;i<8;i++) {
            int b=row(i);
            if (!checked(b)) continue;
            Sec* e=em->sub(ids[i]);
            if (!e) {
                e=makeEmpire(ids[i],i); e->parent=em; em->secs.push_back(e); markDirty(em);
                addNeutralRelation(em,ids[i]);
            }
            if (!e->sub("Name") || e->sub("Name")->val("english")!=value(b+1)) setLabel(e,value(b+1));
            changeValue(e,"Team",value(b+2)); changeValue(e,"Race",value(b+3)); changeValue(e,"Money",value(b+4));
            if (joinComma(e->vals("Color"))!=value(b+5)) e->setVals("Color",splitComma(value(b+5)));
        }
        if (creating) {
            auto* entities=r->sub("Solar systems")->secs.front()->sub("Entities");
            for (auto* e:entities->secs) if (e->val("Base")=="Planet") {
                auto race=em->sub(e->val("Owner"))->val("Race");
                if (lower(race)!="selectable") e->setVal("Race",race);
            }
            result=std::move(work);
            return true;
        }
        if (serialize(work.get())==serialize(app->doc)) return true;
        auto path=app->curSys ? app->curSys->path() : std::vector<int>{};
        app->pushUndo();
        delete app->doc;
        app->doc=work.release();
        markDirty(r);
        app->curSys=path.empty()?nullptr:r->at(path);
        refreshDocument(app,r);
        return true;
    }
};

static std::unique_ptr<Doc> newMapSettings(App* app) {
    GeneralSettings form(app,true);
    if (!form.show()) return nullptr;
    return std::move(form.result);
}
