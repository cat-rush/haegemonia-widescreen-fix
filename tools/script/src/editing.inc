static const std::set<std::string> types={"","all","number","numeric","bool","boolean","logical","logikai","float",
    "vec3","vec4","string","frgb","frgba","argb","color","array","anim"};
static const CmdInfo* lookup(const std::string& name) {
    for (auto& cat:catalog()) for (auto& item:cat.cmds)
        if (!_stricmp(item.name,name.c_str())) return &item;
    return nullptr;
}
static Node* makeNode(const std::string& tag) {
    auto n=new Node(tag);
    n->setAttr("ScriptEditorExpanded","0");
    n->setAttr("ScriptEditorSelected","0");
    n->tail="\n";
    return n;
}
static Node* add(Node* parent,const std::string& tag,const std::string& text="") {
    auto n=makeNode(tag);
    n->text=text;
    parent->insertChild(parent->children.size(),n);
    return n;
}
static Node* argument(Node* group,const std::string& name,const std::string& type,const std::string& value) {
    auto n=add(group,"Parameter",name);
    if (!type.empty()) n->setAttr("Type",type);
    n->setAttr("Value",value);
    return n;
}
// Editable starters, not a schema: many commands have optional/variant parameters.
static void templateArgs(Node* cmd,Node* params) {
    auto item=lookup(cmd->text);
    if (!item || item->kind!=CmdInfo::Action) return;
    if (cmd->text=="Set") {
        argument(params,"Variable","","%NewVariable");
        argument(params,"Value","All","0");
        return;
    }
    static const std::set<std::string> vectors={"Position","Offset","StartPos","StartScale","StartRot","Pos"};
    static const std::set<std::string> flags={"Instant","RotLock","Detonation","WreckCreate","Visible","Hidden","SearchFreePos","Pathfinding","DisableAIControl"};
    static const std::set<std::string> strings={"Name","Message","Variable","SystemName","EntityName","SolarSystem","Filename","Formation","Param0","Action"};
    std::istringstream input(item->params);
    std::string key;
    while (std::getline(input,key,',')) {
        key.erase(0,key.find_first_not_of(' '));
        if (key.empty() || key.find('.')!=key.npos) continue;
        if (key=="TimerID") argument(params,key,"String","\"NewTimer\"");
        else if (vectors.count(key)) argument(params,key,"VEC3",key=="StartScale"?"[1,1,1]":"[0,0,0]");
        else if (flags.count(key) || (key=="Value" && cmd->text.find("Info")!=std::string::npos))
            argument(params,key,"Logical",key=="Visible" || key=="Value"?"true":"false");
        else if (strings.count(key) || (key.size()>=2 && key.substr(key.size()-2)=="ID") ||
                 (key=="Value" && cmd->text=="SetTraderCashInMission")) argument(params,key,"String","\"\"");
        else argument(params,key,"Number",key=="NeededNrOfShips"?"1":"0");
    }
}
static bool allowed(const std::string& tag,Node* parent) {
    if (!parent || tag=="Script") return false;
    auto& t=parent->tag;
    if (eventTag(tag) || tag=="InitVariables") return t=="Script";
    if (tag=="Parameter") return t=="Parameters";
    if (tag=="Parameters") return t=="Command" || t=="Select";
    if (tag=="Condition") return t=="Condition" || t=="Conditions" || (containerTag(t) && t!="Script");
    return containerTag(t);
}
static bool fits(Node* branch,Node* parent) {
    int d=0;
    for (auto p=parent;p;p=p->parent) { if (p==branch) return false; ++d; }
    std::function<bool(Node*,int)> check=[&](Node* n,int depth){
        if (depth>128) return false;
        for (auto c:n->children) if (!check(c,depth+1)) return false;
        return true;
    };
    return check(branch,d+1);
}
static Node* selectedAction(Node* n) {
    while (n && (n->tag=="Parameter" || n->tag=="Parameters")) n=n->parent;
    return n && n->tag=="Command"?n:nullptr;
}
static std::pair<Node*,size_t> destination(App& a,const std::string& tag) {
    if (!a.doc) return {};
    if (eventTag(tag) || tag=="InitVariables") return {a.doc,a.doc->children.size()};
    auto n=a.sel?a.sel:a.doc;
    if (tag=="Condition") {
        if (auto action=selectedAction(n)) return {action,0};
    }
    if (tag=="Parameter" && (n->tag=="Command" || n->tag=="Select")) n=child(n,"Parameters");
    if (!n) return {};
    if (allowed(tag,n)) return {n,n->children.size()};
    while (n->parent && !allowed(tag,n->parent)) n=n->parent;
    return {n->parent,n->index()+1};
}
static Node* place(App& a,std::unique_ptr<Node> n,Node* parent,size_t idx) {
    // A direct test on Command is ignored by the interpreter. Keep its original
    // position, XML tail and identity; the new group guards only this action.
    if (n->tag=="Condition" && parent && parent->tag=="Command") {
        auto action=parent;
        auto outer=action->parent;
        std::unique_ptr<Node> group(makeNode("Commands"));
        if (!allowed("Commands",outer)) return nullptr;
        group->parent=outer;
        if (!fits(action,group.get()) || !fits(n.get(),group.get())) {
            status(a,"Cannot add another level of nesting");
            return nullptr;
        }
        a.flushFields();
        a.pushUndo();
        group->expanded=true;
        group->text="CONDITIONS";
        std::swap(group->tail,action->tail);
        outer->children[action->index()]=group.get();
        group->insertChild(0,n.get());
        group->insertChild(1,action);
        group.release();
        a.sel=n.release();
        a.refreshAll();
        status(a,"New group: this condition guards only the selected action.");
        return a.sel;
    }
    if (!allowed(n->tag,parent) || !fits(n.get(),parent) || (n->tag=="Parameters" && child(parent,"Parameters"))) {
        status(a,"Choose a compatible parent for "+n->tag);
        return nullptr;
    }
    a.flushFields();
    a.pushUndo();
    parent->insertChild(idx,n.get());
    parent->expanded=true;
    a.sel=n.release();
    a.refreshAll();
    return a.sel;
}
Node* App::insertCommandAt(const std::string& name,Node* parent,size_t idx) {
    if (!doc) return nullptr;
    if (!parent) parent=doc;
    if (parent->root()!=doc) return nullptr;
    std::unique_ptr<Node> n(makeNode("Command"));
    n->text=name;
    n->setAttr("Lifetime","1");
    templateArgs(n.get(),add(n.get(),"Parameters"));
    return place(*this,std::move(n),parent,idx);
}
Node* App::insertCommand(const std::string& name) {
    auto [parent,idx]=destination(*this,"Command");
    return insertCommandAt(name,parent,idx);
}
Node* App::insertParameter() {
    if (!sel) return nullptr;
    Node* p=sel;
    if (p->tag=="Parameter") p=p->parent;
    if (p->tag!="Parameters" && p->tag!="Command" && p->tag!="Select") {
        status(*this,"Select a command or its parameters first"); return nullptr;
    }
    flushFields();
    pushUndo();
    if (p->tag!="Parameters") {
        auto existing=child(p,"Parameters");
        p=existing?existing:add(p,"Parameters");
    }
    sel=argument(p,"NewParameter","All","0");
    refreshAll();
    return sel;
}
Node* App::insertCondition(bool nested) {
    if (!sel) return nullptr;
    Node* parent=sel;
    size_t idx=0;
    if (nested && sel->tag!="Condition") { status(*this,"Select a condition to add a nested AND requirement"); return nullptr; }
    if (sel->tag=="Condition") {
        if (nested) idx=sel->children.size();
        else { parent=sel->parent; idx=sel->index()+1; }
    } else if (auto action=selectedAction(sel)) {
        parent=action;
    } else {
        while (parent && !allowed("Condition",parent)) parent=parent->parent;
        if (!parent) return insertStructural("Conditions");
        while (idx<parent->children.size() && (parent->children[idx]->tag=="Parameters" || parent->children[idx]->tag=="Condition")) ++idx;
    }
    std::unique_ptr<Node> n(makeNode("Condition"));
    n->setAttr("ReturnType","Boolean");
    return place(*this,std::move(n),parent,idx);
}
Node* App::insertStructural(const std::string& tag) {
    if (tag=="Parameter") return insertParameter();
    if (tag=="Condition") return insertCondition();
    auto [parent,idx]=destination(*this,tag);
    if (tag=="Parameters" && child(parent,tag)) { selectNode(child(parent,tag)); return sel; }
    std::unique_ptr<Node> n(makeNode(tag=="Conditions"?"Commands":tag));
    if (tag=="Commands") n->text="NEW GROUP";
    else if (tag=="Conditions") {
        n->text="CONDITIONS";
        n->expanded=true;
        add(n.get(),"Condition")->setAttr("ReturnType","Boolean");
    } else if (tag=="Select") {
        n->setAttr("Lifetime","0");
        auto p=add(n.get(),"Parameters");
        argument(p,"EntityIDVariable","","\"SelectEntityID\"");
        argument(p,"EntityNrVariable","","\"SelectItemNr\"");
        argument(p,"SelectType","","\"Squad\"");
    } else if (tag=="Switch") n->setAttr("Lifetime","0");
    else if (tag=="OnDeath") n->text="\"entityid\"";
    else if (tag=="InitVariables") add(n.get(),"Commands","VARIABLES");
    return place(*this,std::move(n),parent,idx);
}

static void detachBranch(Node* n) {
    // Do not delete a parent's interleaved label/comment along with a child.
    size_t i=n->index();
    if (n->tail.find_first_not_of(" \r\n\t")!=std::string::npos) {
        if (i) n->parent->children[i-1]->tail+=n->tail;
        else n->parent->content+=n->tail;
        n->tail="\n";
    }
    n->detach();
}
bool App::moveNodeTo(Node* n,Node* parent,size_t idx) {
    if (!n || !n->parent || n->root()!=doc || !allowed(n->tag,parent) || parent->root()!=doc || !fits(n,parent)) return false;
    if (n->tag=="Parameters" && n->parent!=parent && child(parent,n->tag)) return false;
    idx=std::min(idx,parent->children.size());
    if (n->parent==parent) {
        if (idx>n->index()) --idx;
        if (idx==n->index()) return false;
    }
    flushFields();
    pushUndo();
    detachBranch(n);
    parent->insertChild(idx,n);
    sel=n;
    refreshAll();
    return true;
}
void App::moveSel(int dir) {
    if (!sel || !sel->parent) return;
    auto i=sel->index();
    if (dir<0 && !i) return;
    moveNodeTo(sel,sel->parent,dir<0?i-1:i+2);
}
void App::duplicateSel() {
    if (!sel || sel==doc) return;
    std::unique_ptr<Node> copy(sel->clone());
    copy->tail="\n";
    place(*this,std::move(copy),sel->parent,sel->index()+1);
}
void App::toggleRem() {
    if (!sel || sel==doc) return;
    flushFields();
    if (hMain && sel->tag=="Condition" && sel->parent->tag!="Command" && !mutedBranch(sel) &&
        !hasActiveTest(sel->parent,sel)) {
        auto message=sel->parent->tag=="Condition"?
            L"This is the last active nested test. The parent expression alone will be enough. Disable this test?":
            L"This is the last active condition. The actions can run unconditionally on the next visit.\n\n"
            L"To stop the actions, disable the whole group instead. Disable this condition?";
        if (MessageBoxW(hMain,message,L"Disable last condition?",MB_YESNO|MB_DEFBUTTON2|MB_ICONWARNING)!=IDYES) return;
    }
    pushUndo();
    if (sel->attr("Rem")=="1") sel->delAttr("Rem"); else sel->setAttr("Rem","1");
    updateTreeLabels(sel);
    rebuildInspector();
}
void App::deleteSel() {
    if (!sel || sel==doc) return;
    if (hMain && !sel->children.empty() && MessageBoxW(hMain,L"Delete the whole branch?",L"Delete",MB_YESNO|MB_ICONQUESTION)!=IDYES) return;
    flushFields();
    pushUndo();
    Node* p=sel->parent;
    auto i=sel->index();
    resetBlocks(*this,false);
    detachBranch(sel);
    delete sel;
    sel=p->children.empty()?p:p->children[std::min(i,p->children.size()-1)];
    refreshAll();
}
