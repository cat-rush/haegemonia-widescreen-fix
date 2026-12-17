// Review against the saved snapshot, using editor identities rather than
// array offsets so inserting a node doesn't mark all its siblings as edited.
static std::string breadcrumb(Node* n) {
    std::string path;
    for (; n && n->parent; n=n->parent) {
        auto label=App::labelOf(n);
        if (label.size()>52) label=label.substr(0,49)+"...";
        path="/"+std::to_string(n->index()+1)+" "+label+path;
    }
    return path.empty()?"Script":path;
}
static Rows changes(App& a) {
    Rows rows;
    if (a.baseline.xml.empty() || a.serialize()==a.baseline.xml) return rows;
    auto old=materialize(a.baseline);
    std::map<uint64_t,Node*> before,after;
    walk(old.get(),[&](Node* n){before[n->id]=n;});
    walk(a.doc,[&](Node* n){after[n->id]=n;});
    walk(a.doc,[&](Node* n){
        if (!before.count(n->id)) { rows.push_back({"Added   "+breadcrumb(n),n}); return; }
        auto prev=before[n->id];
        auto diff=[&](std::string key,std::string was,std::string now){
            if (was!=now) rows.push_back({key+":  "+was+"  ->  "+now+"     "+breadcrumb(n),n});
        };
        diff("Text",prev->text,n->text);
        std::map<std::string,std::string> x(prev->attrs.begin(),prev->attrs.end()),y(n->attrs.begin(),n->attrs.end());
        for (auto& [k,v]:x) diff(k,v,y.count(k)?y[k]:"[absent]");
        for (auto& [k,v]:y) if (!x.count(k)) diff(k,"[absent]",v);
        if (n->parent && n->parent->id!=prev->parent->id)
            rows.push_back({"Moved   "+breadcrumb(prev)+"  ->  "+breadcrumb(n),n});
        size_t last=0;
        for (auto c:n->children) if (before.count(c->id) && before[c->id]->parent==prev) {
            size_t i=before[c->id]->index();
            if (i<last) { rows.push_back({"Reordered children   "+breadcrumb(n),n}); break; }
            last=i;
        }
    });
    walk(old.get(),[&](Node* n){
        if (!after.count(n->id) && n->parent && after.count(n->parent->id))
            rows.push_back({"Removed branch   "+breadcrumb(n),after[n->parent->id]});
    });
    if (rows.empty()) rows.push_back({"XML formatting changed",a.doc});
    return rows;
}

static fs::path resolveLink(const std::string& source,const std::string& name) {
    if (source.empty() || name.empty()) return {};
    auto base=fs::u8path(source).parent_path();
    auto rel=stripQuotes(name);
    std::replace(rel.begin(),rel.end(),'\\','/');
    if (lower(rel).find("game_inf/levels/")==0) {
        rel.erase(0,16);
        auto dir=base;
        while (dir.has_relative_path() && lower(dir.filename().u8string())!="levels" &&
               lower(dir.filename().u8string())!="decoded-levels") dir=dir.parent_path();
        base=dir.has_relative_path()?dir:base.parent_path();
    }
    auto ref=fs::u8path(rel);
    if (ref.has_root_path() || rel.find(':')!=std::string::npos) return {};
    auto path=(base/ref).lexically_normal();
    auto ext=lower(path.extension().u8string());
    if (ext!=".scp" && ext!=".scz" && ext!=".xml") return {};
    std::error_code ec;
    if (fs::is_regular_file(path,ec)) return path;
    path+=L".xml";
    return fs::is_regular_file(path,ec)?path:fs::path{};
}

struct Issues { Rows rows; int errors=0; };
static Issues validate(App& a,const std::string& target,bool packed) {
    Issues out;
    auto report=[&](Node* n,bool block,const std::string& why){
        if (block) ++out.errors;
        out.rows.push_back({(block?"Error: ":"Warning: ")+why+"     "+breadcrumb(n),n});
    };
    walk(a.doc,[&](Node* n){
        auto& tag=n->tag;
        if (eventTag(tag) && n->parent!=a.doc) report(n,true,"Event must be under Script");
        if (tag=="Parameter" && n->parent->tag!="Parameters") {
            // Mars_1 has an argument after </Parameters>; ep2m4_anim1 nests one under Rank.
            bool observed=n->parent->tag=="Command" || n->parent->tag=="Parameter";
            report(n,!observed,"Parameter outside Parameters");
        }
        if (tag=="Command" || tag=="Parameter" || tag=="Condition" || scriptLink(tag))
            if (n->text.find_first_not_of(" \r\n\t")==std::string::npos) report(n,true,"Missing "+tag+" text");
        auto lt=n->attr("Lifetime");
        if (!lt.empty() && (lt.find_first_not_of("0123456789")!=std::string::npos ||
                            std::strtoull(lt.c_str(),nullptr,10)>2147483647)) report(n,true,"Invalid lifetime: "+lt);
        if (tag=="Command" && !lookup(n->text)) report(n,false,"Unknown command: "+n->text);
        if (tag=="Condition" && n->parent->tag=="Command")
            report(n,false,"The game ignores a condition directly under an action. Put both in a Commands group.");
        if (tag!="Command" && child(n,"Condition") && !mutedBranch(n) && !hasActiveTest(n))
            report(n,false,tag=="Condition"?"All nested tests are disabled. The parent expression alone is enough.":
                         "All conditions are disabled. Actions here can run unconditionally.");
        if (tag=="Condition" && n->parent->tag!="Command" && !mutedBranch(n) && !hasActiveTest(n)) {
            auto first=n->text.find_first_not_of(" \t\r\n");
            auto last=n->text.find_last_not_of(" \t\r\n");
            if (first!=std::string::npos && lower(n->text.substr(first,last-first+1))=="true")
                report(n,false,hasActiveTest(n->parent,n)?"A true OR alternative bypasses the other tests at this level.":
                             "This condition always passes. Check the expression.");
        }
        if (tag=="Parameter" || tag=="Condition") {
            auto type=n->attr(tag=="Parameter"?"Type":"ReturnType");
            if (!types.count(lower(type))) report(n,false,"Unknown type: "+type);
        }
        if (tag=="Parameter" && n->text=="NewParameter") report(n,false,"Rename the parameter");
        if (tag=="Parameter" && n->text=="Variable" && n->attr("Value")=="%NewVariable") report(n,false,"Check placeholder variable");
    });
    // Only includes expand inline. Check subroutine destinations, but do not
    // confuse legitimate calls or parallel scripts with recursive includes.
    std::set<std::string> active,done;
    std::function<void(Node*,const std::string&,Node*)> scan=[&](Node* root,const std::string& path,Node* owner){
        auto key=lower(fs::u8path(path).lexically_normal().generic_u8string());
        active.insert(key);
        walk(root,[&](Node* link){
            if (!scriptLink(link->tag) || link->text.empty()) return;
            auto where=owner?owner:link;
            auto dest=resolveLink(path,link->text);
            if (dest.empty()) { report(where,false,"Missing or unresolved "+link->tag+": "+link->text); return; }
            auto id=lower(dest.generic_u8string());
            if (link->tag!="Include") return;
            if (active.count(id)) { report(where,true,"Include cycle: "+dest.u8string()); return; }
            if (done.count(id)) return;
            if (active.size()>=32 || done.size()>=512) { report(where,false,"Include scan limit reached"); return; }
            try {
                bool binary=false;
                std::unique_ptr<Node> next(parseXml(loadScpFile(dest.u8string(),&binary)));
                if (!binary && packed) report(where,false,"Text include: "+dest.u8string());
                scan(next.get(),dest.u8string(),where);
            } catch (const std::exception& e) { report(where,false,dest.u8string()+": "+e.what()); }
        });
        active.erase(key);
        done.insert(key);
    };
    scan(a.doc,target,nullptr);
    return out;
}
static void inspectRows(App& a,const wchar_t* title,Rows& rows) {
    if (rows.empty()) { MessageBoxW(a.hMain,L"No items to show.",title,MB_OK); return; }
    int i=choose(a,title,rows,L"Go to");
    if (i>=0) a.selectNode(rows[i].node);
}
static bool preflight(App& a,const std::string& path,bool packed) {
    auto problems=validate(a,path,packed);
    if (problems.errors) {
        inspectRows(a,L"Fix errors before saving",problems.rows);
        return false;
    }
    auto diff=changes(a);
    auto& rows=problems.rows;
    rows.insert(rows.end(),diff.begin(),diff.end());
    rows.insert(rows.begin(),{(packed?"Packed SCP: ":"XML copy: ")+path});
    return choose(a,L"Review changes and warnings",rows,packed?L"Save":L"Export")>=0;
}
