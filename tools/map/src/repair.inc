// Repair only explicit editor defaults. In particular don't infer a player from
// a population, clear scripted populations or rescale authored asteroid shapes.
static void repairDefaults(Sec* root,Sec* stock) {
    auto* em=root->sub("Empires");
    auto* templates=stock->sub("Empires");
    if (em) {
        if (!em->sub("NONE")) appendClone(em,templates->sub("NONE"));
        for (auto* e:em->secs) {
            auto* ref=templates->sub(e->name);
            if (!ref) continue;
            auto id=lower(e->name);
            for (const std::string key:{"Base","Race","MaxFuel","Color","Flare","Logo","LogoMdl","Money"}) {
                auto* k=e->key(key);
                bool absent=!k || k->vals.empty() || (key!="Flare" && e->val(key).find_first_not_of(" \t")==std::string::npos);
                if (absent || ((key=="Logo" || key=="LogoMdl") && missingLogo(e->val(key))))
                    e->setVals(key,ref->vals(key));
            }
            for (auto key:{"IsRealEmpire","IsRealEmpireOrIndependent"}) {
                auto* k=e->key(key);
                if (!k || k->vals.size()!=1 || k->vals.front().q || e->val(key)!=ref->val(key)) e->setVal(key,ref->val(key));
            }
            if (!specialEmpire(id)) continue;
            if (lower(e->val("Race"))!=lower(ref->val("Race"))) e->setVal("Race",ref->val("Race"));
            if (id=="rndattackers") {
                changeValue(e,"IsRandomEmpire","1");
                auto* ai=e->sub("AISettings");
                auto* defaults=ref->sub("AISettings");
                if (ai && defaults && !ai->sub("WaitTimeBeforeFirstAttack") && ai->val("WaitTimeBeforeFirstAttack")=="300" &&
                    defaults->sub("WaitTimeBeforeFirstAttack")) {
                    ai->delKey("WaitTimeBeforeFirstAttack");
                    appendClone(ai,defaults->sub("WaitTimeBeforeFirstAttack"));
                    for (auto key:{"ResearchList","ResearchPoints"}) if (!ai->hasKey(key)) ai->setVal(key,defaults->val(key));
                }
            } else if (e->val("IsRandomEmpire")=="1") e->delKey("IsRandomEmpire");
            if (!e->sub("Name") && ref->sub("Name")) appendClone(e,ref->sub("Name"));
        }
    }
    auto* systems=root->sub("Solar systems");
    if (!systems) return;
    if (!systems->sub("HyperSpace")) appendClone(systems,stock->sub("Solar systems")->sub("HyperSpace"));
    for (auto* sys:systems->secs) if (auto* entities=sys->sub("Entities")) for (auto* e:entities->secs) {
        auto base=canonicalBase(e->val("Base"));
        if (e->val("Owner").empty() && atof(e->val("Population").c_str())==0) e->setVal("Owner","NONE");
        if (worldBase(base)) {
            if (!validScale(e) || badWorldScale(e)) sizeWorld(e);
            if (lower(e->val("Owner"))=="none" && e->val("Population").empty()) e->setVal("Population","0");
            if (e->val("Population")=="0" && e->val("Race").empty()) e->setVal("Race","NONE");
        } else if (isKnownBase(base)) {
            // Old drafts always wrote 1,1,1 even for the much smaller mine meshes.
            bool draftMine=mineBase(base) && e->name.find("_resource")!=std::string::npos && uniformScale(e,1);
            if (!validScale(e) || draftMine || (fixedScale(base) && !uniformScale(e,atof(defaultScale(base).c_str()))))
                setScale(e,defaultScale(base));
            if (base=="HyperSpaceBack" && !e->hasKey("Race")) e->setVal("Race","NONE");
            if (mineBase(base) && !e->hasKey("Capacity")) e->setVal("Capacity","10000");
        }
    }
}

static void repairMap(App* a) {
    a->flushRows(true);
    auto stock=stockFriends();
    if (!stock) {
        MessageBoxW(a->hMain,L"Cannot load the stock Friends template. Check level.inf and inftool.exe.",L"Repair map defaults",MB_ICONERROR);
        return;
    }
    auto copy=std::make_unique<Doc>();
    delete copy->root;
    copy->root=a->doc->root->clone();
    repairDefaults(copy->root,stock->root);
    if (!copy->root->dirty) {
        MessageBoxW(a->hMain,L"No matching repairs. Use Validate to check other issues.",L"Repair map defaults",MB_ICONINFORMATION);
        return;
    }
    if (MessageBoxW(a->hMain,L"Restore stock empire roles, missing empire fields and logos, missing or invalid scales, "
        L"fixed-scale objects and old draft mine sizes? Empty objects without an owner will use NONE.\r\n\r\n"
        L"This is one undoable edit. Check Validate (F8) before saving.",L"Repair map defaults",MB_YESNO|MB_ICONQUESTION)!=IDYES) return;
    a->pushUndo();
    auto* sys=a->curSys?copy->root->at(a->curSys->path()):nullptr;
    delete a->doc;
    a->doc=copy.release();
    a->curSys=sys;
    refreshDocument(a,sys?sys:a->doc->root);
}
