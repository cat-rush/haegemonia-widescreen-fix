#include "catalog.hpp"
#include <windows.h>
#include <algorithm>
#include <fstream>
#include <set>
#include <sstream>

namespace inv {
using std::to_wstring;

Text upper(Text s) {
    for (auto& c : s) if (c >= 'a' && c <= 'z') c -= 'a'-'A';
    return s;
}
Text trim(const Text& s) {
    auto start = s.find_first_not_of(L" \t\r\n");
    return start == Text::npos ? L"" : s.substr(start,s.find_last_not_of(L" \t\r\n")-start+1);
}
Text get(const Fields& fields, const Text& key) {
    auto it = fields.find(key);
    return it == fields.end() ? L"" : it->second;
}
Text Entry::name() const {
    Text gameName=value(L"NAME");
    if (!gameName.empty() && gameName!=get(textBase,L"NAME") && gameName.substr(0,2)!=L"#i") return gameName;
    Text name = value(L"NAME_TEXT");
    return name.empty() ? id() : name;
}

// The Steam sheets are ASCII. Keep non-ASCII modded cells in Windows-1252,
// or UTF-8 for explicitly BOM-marked files. Reject lossy conversions.
static std::string encode(const Text& s, bool utf8) {
    if (s.empty()) return {};
    BOOL lost = FALSE;
    UINT page = utf8 ? CP_UTF8 : 1252;
    DWORD flags = utf8 ? WC_ERR_INVALID_CHARS : WC_NO_BEST_FIT_CHARS;
    std::string out(s.size()*4, '\0');
    int n = WideCharToMultiByte(page,flags,s.data(),int(s.size()),out.data(),int(out.size()),nullptr,utf8 ? nullptr : &lost);
    if (!n || lost) throw Text(L"Text cannot be stored in the table's original encoding.");
    out.resize(n);
    return out;
}

Text readFile(const fs::path& path) {
    std::ifstream file(path,std::ios::binary|std::ios::ate);
    auto size = file.tellg();
    if (size < 0 || size > 16*1024*1024) throw L"Cannot read file or file exceeds 16 MiB:\n"+path.wstring();
    if (!size) return {};
    std::string bytes(size,'\0');
    if (!file.seekg(0).read(bytes.data(),size)) throw L"Could not read:\n"+path.wstring();
    bool utf8 = bytes.compare(0,3,"\xef\xbb\xbf")==0;
    Text text(bytes.size(),0);
    int n = MultiByteToWideChar(utf8 ? CP_UTF8 : 1252,MB_ERR_INVALID_CHARS,bytes.data(),int(bytes.size()),text.data(),int(text.size()));
    text.resize(n);
    if (!n || text.find(L'\0')!=Text::npos || encode(text,utf8)!=bytes)
        throw L"Unsupported text encoding:\n"+path.wstring();
    return text;
}

static std::vector<Text> split(const Text& raw) {
    std::vector<Text> cells;
    size_t start = 0;
    for (;;) {
        auto end = raw.find(L'\t',start);
        cells.push_back(raw.substr(start,end-start));
        if (end == Text::npos) return cells;
        start = end+1;
    }
}
static Text unquote(const Text& s) {
    if (s.empty() || s.front()!=L'"') return s;
    if (s.size()<2 || s.back()!=L'"') throw Text(L"Unclosed quote or embedded tab/newline.");
    Text result;
    for (size_t i=1; i+1<s.size(); ++i) {
        if (s[i]==L'"' && (++i+1==s.size() || s[i]!=L'"')) throw Text(L"Invalid doubled quote.");
        result += s[i];
    }
    return result;
}
static Text quote(const Text& s, const Text& previous) {
    if (s.find_first_of(L"\t\r\n")!=Text::npos) throw Text(L"Cells cannot contain tabs or line breaks.");
    if (s.empty() || (s.find_first_of(L";\"")==Text::npos && previous.substr(0,1)!=L"\"")) return s;
    Text result = L"\"";
    for (auto c : s) {
        if (c==L'"') result += c;
        result += c;
    }
    return result + L'"';
}

static Table parse(const fs::path& path, const Text& text) {
    Table table{path,text,{},{}};
    for (size_t p=0; p<text.size();) {
        auto end = text.find_first_of(L"\r\n",p);
        if (end==Text::npos) end=text.size();
        auto eol = text.substr(end,text.compare(end,2,L"\r\n")==0 ? 2 : 1);
        table.lines.push_back({text.substr(p,end-p),eol,{}});
        p = end+eol.size();
    }
    if (table.lines.size()<3) return table;
    auto keys = split(table.lines[2].raw);
    for (auto& key : keys) key = upper(trim(unquote(key)));
    if (keys[0]!=L"ID" || std::find(keys.begin(),keys.end(),L"NAME_TEXT")==keys.end()) return table;
    while (keys.back().empty()) keys.pop_back();
    std::set<Text> unique;
    for (auto& key : keys) if (!key.empty() && !unique.insert(key).second)
        throw L"Duplicate column "+key+L" in "+path.filename().wstring();
    table.columns = keys;
    // ID-less totals and blank lines are interspersed with real entries.
    for (int i=3; i<int(table.lines.size()); ++i) {
        auto& line = table.lines[i];
        auto cells = split(line.raw);
        if (trim(unquote(cells[0])).empty()) continue;
        for (size_t k=0;k<keys.size();++k) if (!keys[k].empty())
            line.original[keys[k]] = k<cells.size() ? unquote(cells[k]) : Text();
    }
    return table;
}

// Vanilla reads [key] / value pairs, skipping everything before the first '['.
// Keep restoration metadata in this preamble, never inside a translated value.
static const Text legacyHeader=L"Table\tID\tField\tOriginal\tText";
static const Text textHeader=L"** Invention Editor 1";
static Text rowKey(const Text& file,const Text& id) { return upper(file)+L"\t"+upper(id); }

static bool isLocal(const Text& s) { return s.compare(0,6,L"#iNXI_")==0; }
static Text reference(const Text& owner) {
    // Fixed length, stable across sorting and translations. Include filename
    // because Sh_bas20, for example, occurs in two different sheets.
    unsigned long long hash=14695981039346656037ULL;
    for (unsigned char b : encode(owner,true)) hash=(hash^b)*1099511628211ULL;
    wchar_t token[24];
    swprintf(token,24,L"#iNXI_%016llX#",hash);
    return token;
}

Text Catalog::stored(const Entry& r,const Text& key) const {
    Text value=r.value(key);
    if (value.empty() || (value.substr(0,2)==L"#i" && value.back()=='#')) return value;
    for (auto field : textKeys) if (key==field && value!=get(r.textBase,key))
        return reference(rowKey(tables[r.table].path.filename().wstring(),r.id())+L"\t"+key);
    return value;
}

static void importLegacy(Catalog& cat) {
    std::map<Text,Entry*> index;
    for (auto& row : cat.rows) {
        auto key=rowKey(cat.tables[row.table].path.filename().wstring(),row.id());
        if (!index.emplace(key,&row).second) index[key]=nullptr;
    }
    std::set<Text> seen;
    std::wistringstream input(cat.legacySource);
    Text line;
    for (int n=1; std::getline(input,line); ++n) {
        if (!line.empty() && line.back()==L'\r') line.pop_back();
        if (n==1) {
            if (!line.empty() && line.front()==0xfeff) line.erase(0,1);
            if (line!=legacyHeader) throw Text(L"Unexpected InventionText.tsv header. Expected: ")+legacyHeader;
            continue;
        }
        if (line.empty()) continue;
        auto cells=split(line);
        Text where=L"InventionText.tsv line "+to_wstring(n)+L": ";
        if (cells.size()!=5) throw where+L"wrong number of columns.";
        for (auto& cell : cells) cell=unquote(cell);
        Text key=rowKey(cells[0],cells[1]), field=upper(cells[2]);
        auto* row=index[key];
        if (!row) throw where+L"missing or ambiguous invention: "+cells[0]+L" / "+cells[1];
        if (!row->textBase.count(field)) throw where+L"unknown text field: "+field;
        Text owner=key+L"\t"+field;
        if (!seen.insert(owner).second) throw where+L"duplicate text entry for "+cells[1]+L" / "+field;
        if (isLocal(cells[3]) || isLocal(cells[4])) throw where+L"nested local references are not supported.";
        row->textBase[field]=cells[3];
        row->pendingText=true;
        row->fields[field]=cells[4];
    }
}

static Text escapeMeta(const Text& s) {
    Text out;
    for (auto c : s) {
        if (c==L'%') out+=L"%25";
        else if (c==L'[') out+=L"%5B";
        else out+=c;
    }
    return out;
}
static Text unescapeMeta(Text s) {
    for (auto p=s.find('%');p!=Text::npos;p=s.find('%',p+1)) {
        if (s.compare(p,3,L"%25")==0) s.replace(p,3,L"%");
        else if (s.compare(p,3,L"%5B")==0) s.replace(p,3,L"[");
        else throw Text(L"Bad InventionText.lng restoration metadata.");
    }
    return s;
}
static bool gameLiteral(const Text& value) {
    return !value.empty() && value.find_first_of(L"[]#\r\n\t")==Text::npos && value.find(L"**")==Text::npos;
}
static void loadText(Catalog& cat) {
    if (!cat.legacySource.empty()) importLegacy(cat);
    Fields original, values;
    std::wistringstream input(cat.textSource);
    Text line;
    auto next=[&](){
        if (!std::getline(input,line)) return false;
        if (!line.empty() && line.back()==L'\r') line.pop_back();
        return true;
    };
    if (next() && line!=textHeader) throw Text(L"Unrecognized InventionText.lng. Keep its editor header intact.");
    while (next()) {
        if (line.empty()) continue;
        if (values.empty() && line.substr(0,3)==L"** ") {
            auto meta=split(line.substr(3));
            if (meta.size()!=2 || line.find('[')!=Text::npos || !original.emplace(meta[0],unescapeMeta(meta[1])).second)
                throw Text(L"Invalid InventionText.lng metadata.");
        } else {
            if (line.size()<3 || line.front()!='[' || line.back()!=']') throw Text(L"Expected [key] in InventionText.lng.");
            Text token=L"#i"+line.substr(1,line.size()-2)+L"#";
            if (!next() || !gameLiteral(line) || !values.emplace(token,line).second)
                throw L"Missing, invalid or duplicate InventionText.lng value: "+token;
        }
    }
    for (auto& r : cat.rows) for (auto field : textKeys) {
        Text token=r.value(field);
        if (!isLocal(token)) continue;
        auto& table=cat.tables[r.table];
        if (reference(rowKey(table.path.filename().wstring(),r.id())+L"\t"+field)!=token ||
            !values.count(token) || !original.count(token) || isLocal(original[token]))
            throw L"Missing or mismatched InventionText.lng entry for "+r.id()+L" / "+field+L". Restore the matching folder.";
        r.textBase[field]=original.at(token);
        table.lines[r.line].original[field]=r.fields[field]=values.at(token);
        values.erase(token); original.erase(token);
    }
    if (!values.empty() || !original.empty()) throw Text(L"Unmatched entries in InventionText.lng. Check the matching invention tables.");
}

Text Catalog::renderText() const {
    Text result=textHeader+L"\r\n";
    Fields records, metadata;
    for (auto& r : rows) if (!r.removed) {
        for (auto field : textKeys) {
            Text base=get(r.textBase,field), value=r.value(field);
            if (base==value) continue;
            Text token=stored(r,field);
            if (!isLocal(token)) continue;
            if (!gameLiteral(value)) throw L"Invalid game text for "+r.id()+L" / "+field;
            if (!records.emplace(token,value).second) throw L"Local text key collision for "+r.id()+L". Choose another ID.";
            metadata[token]=escapeMeta(base);
        }
    }
    // Avoid creating an empty companion when editing only numeric data.
    if (records.empty() && textSource.empty() && legacySource.empty()) return {};
    for (auto& [token,base] : metadata) result+=L"** "+token+L"\t"+base+L"\r\n";
    for (auto& [token,value] : records) result+=L"["+token.substr(2,token.size()-3)+L"]\r\n"+value+L"\r\n";
    return result;
}

static void addRows(Catalog& cat) {
    cat.rows.clear();
    for (int i=0;i<int(cat.tables.size());++i) {
        auto& lines = cat.tables[i].lines;
        for (int j=3;j<int(lines.size());++j) if (!lines[j].original.empty()) {
            Entry row{i,j,lines[j].original};
            for (auto key : textKeys) if (row.fields.count(key)) row.textBase[key]=row.value(key);
            cat.rows.push_back(std::move(row));
        }
    }
    loadText(cat);
}
Catalog Catalog::load(fs::path path) {
    Catalog cat;
    path = fs::absolute(path).lexically_normal();
    if (fs::is_regular_file(path)) path = path.parent_path();
    if (fs::is_directory(path/L"Game_Inf"/L"Inventions")) path /= L"Game_Inf/Inventions";
    else if (fs::is_directory(path/L"Inventions")) path /= L"Inventions";
    cat.folder = path;
    if (!fs::is_directory(path)) throw L"Folder not found:\n"+path.wstring();
    std::vector<fs::path> files;
    for (auto& file : fs::directory_iterator(path))
        if (file.is_regular_file() && upper(file.path().extension().wstring())==L".TXT") files.push_back(file.path());
    std::sort(files.begin(),files.end());
    for (auto& file : files) {
        try {
            Table table = parse(file,readFile(file));
            if (!table.columns.empty()) cat.tables.push_back(std::move(table));
        } catch (const Text& e) { throw file.filename().wstring()+L": "+e; }
    }
    if (fs::exists(path/textFile)) {
        cat.textSource=readFile(path/textFile);
        if (cat.textSource.empty()) throw Text(L"InventionText.lng is empty. Restore the matching file.");
    } else if (fs::exists(path/legacyFile)) {
        cat.legacySource=readFile(path/legacyFile);
    }
    addRows(cat);
    if (cat.rows.empty()) throw L"No invention records found. Choose Game_Inf\\Inventions.\n\n"+path.wstring();
    // Optional first-line previews; never save to the localization files.
    for (auto name : {L"GAMETEXT_E.txt",L"GAMETEXT_NEW_E.txt",L"GAMETEXT_PATCH_E.txt"}) {
        auto file = path.parent_path()/L"GameText"/L"English"/name;
        try {
            std::wistringstream lines(readFile(file));
            Text s, key;
            while (std::getline(lines,s)) {
                s = trim(s);
                if (s.size()>2 && s.front()=='[' && s.back()==']') key=upper(s.substr(1,s.size()-2));
                else if (!key.empty()) { cat.english[key]=s; key.clear(); }
            }
        } catch (const Text&) { /* Optional for standalone folders. */ }
    }
    return cat;
}
Text Catalog::lookup(const Text& token) const {
    if (token.size()>3 && token.substr(0,2)==L"#i" && token.back()=='#')
        return get(english,upper(token.substr(2,token.size()-3)));
    return token;
}
const Fields& Catalog::original(const Entry& row) const {
    static const Fields blank;
    auto& lines=tables[row.table].lines;
    return row.line==int(lines.size()) ? blank : lines[row.line].original;
}
bool Catalog::modified(const Entry& row) const {
    return row.added ? !row.removed : (row.removed || row.pendingText || row.fields!=original(row));
}
int Catalog::changedCount() const {
    return int(std::count_if(rows.begin(),rows.end(),[&](auto& row){ return modified(row); }));
}
void Catalog::edit(int i, const Text& key, const Text& value, bool merge) {
    auto& row=rows.at(i);
    auto& cell=row.fields.at(key);
    if (cell==value) return;
    if (!merge || undo.empty() || undo.back().index!=i || undo.back().key!=key)
        undo.push_back({i,key,cell,value});
    auto& change=undo.back();
    change.after=cell=value;
    // The game reads NAME and DESCRIPTION, not the human-readable *_TEXT
    // columns. Keep each edit and its corresponding runtime value in one undo.
    Text runtime=key==L"NAME_TEXT" ? L"NAME" : key==L"DESCRIPTION_TEXT" ? L"DESCRIPTION" : L"";
    if (!runtime.empty() && row.fields.count(runtime)) {
        change.relatedBefore.emplace(runtime,row.value(runtime));
        Text target=value==change.before ? change.relatedBefore.at(runtime) : value;
        change.relatedAfter[runtime]=row.fields[runtime]=target;
    }
    if (change.before==value && change.relatedBefore==change.relatedAfter) undo.pop_back();
    redo.clear();
}
void Catalog::restoreText(int i) {
    auto& r=rows.at(i);
    if (r.textBase.empty()) return;
    const auto& focus=r.textBase.begin()->first;
    Change change{i,focus,r.value(focus),get(r.textBase,focus)};
    for (auto& [key,base] : r.textBase) if (r.value(key)!=base) {
        change.relatedBefore[key]=r.value(key);
        change.relatedAfter[key]=r.fields[key]=base;
    }
    if (change.relatedBefore.empty()) return;
    undo.push_back(std::move(change));
    redo.clear();
}
Text Catalog::uniqueId(const Text& base) const {
    Text id=base;
    for (int n=2; !find(id).empty(); ++n) id = base+to_wstring(n);
    return id;
}
static bool validId(const Text& id) {
    return !id.empty() && upper(id)!=L"NONE" && id.find_first_of(L" \t\r\n\";")==Text::npos;
}
static int addEntry(Catalog& c,Entry row) {
    row.added=true;
    int index=int(c.rows.size());
    c.rows.push_back(std::move(row));
    c.undo.push_back({index,L"",L"deleted",L""});
    c.redo.clear();
    return index;
}
int Catalog::create(int table,const Text& id,const Text& name) {
    if (!validId(id)) throw Text(L"Enter an ID without spaces, quotes or semicolons. The ID 'none' is reserved.");
    if (!find(id).empty()) throw Text(L"That ID is already used. Choose a unique ID across all tables.");
    if (trim(name).empty()) throw Text(L"Enter an invention name.");
    auto& t=tables.at(table);
    Entry row{table,int(t.lines.size()),{}};
    Fields defaults={{L"ID",id},{L"NAME_TEXT",name},{L"NAME",name},{L"SHORT_NAME",name},
        {L"PRODUCTION STATUS",L"Not productable"},{L"PLAYERCANVIEW",L"YES"},
        {L"HUMAN",L"YES"},{L"KARIAK",L"YES"},{L"DARZOK",L"YES"},
        {L"RP",L"100"},{L"RES_CAP",L"100"},{L"RES_PRICE",L"100"},
        {L"PRODUCTION_CATEGORY",L"0"},{L"PRODUCTION_CATEGORY_AI",L"0"}};
    for (auto& key : t.columns) if (!key.empty()) row.fields[key]=get(defaults,key);
    return addEntry(*this,std::move(row));
}
int Catalog::duplicate(int i) {
    Entry copy=rows.at(i);
    copy.pendingText=false;
    copy.fields[L"ID"]=uniqueId(copy.id()+L"_copy");
    return addEntry(*this,std::move(copy));
}
void Catalog::remove(int i) {
    rows.at(i).removed = true;
    undo.push_back({i,L"",L"",L"deleted"});
    redo.clear();
}
int Catalog::step(bool forward) {
    auto& from = forward ? redo : undo;
    auto& to = forward ? undo : redo;
    if (from.empty()) return -1;
    const auto& c = from.back();
    auto& row = rows.at(c.index);
    auto& val = forward ? c.after : c.before;
    if (c.key.empty()) row.removed = !val.empty();
    else row.fields.at(c.key) = val;
    for (auto& [key,value] : forward ? c.relatedAfter : c.relatedBefore) row.fields.at(key)=value;
    to.push_back(std::move(from.back()));
    from.pop_back();
    return to.back().index;
}
std::vector<int> Catalog::find(const Text& id) const {
    Text key = upper(trim(id));
    std::vector<int> result;
    if (key.empty() || key==L"NONE") return result;
    for (int i=0;i<int(rows.size());++i) if (!rows[i].removed && upper(trim(rows[i].id()))==key) result.push_back(i);
    return result;
}
std::vector<int> Catalog::dependents(int i) const {
    std::vector<int> result;
    Text id = upper(trim(rows[i].id()));
    if (id.empty() || id==L"NONE") return result;
    for (int j=0;j<int(rows.size());++j) if (!rows[j].removed) {
        for (auto key : requirements) if (upper(trim(rows[j].value(key)))==id) { result.push_back(j); break; }
    }
    return result;
}

static bool number(const Text& value, bool decimal) {
    bool digit = false;
    for (size_t j=0; j<value.size(); ++j) {
        auto c = value[j];
        if (c==L'.' && decimal) decimal=false;
        else if (c>=L'0' && c<=L'9') digit=true;
        else if (c!=L'-' || j) return false;
    }
    return digit;
}
static bool validValue(const Text& key, const Text& s) {
    if (s.empty()) return true;
    if (key==L"RP" || key==L"RES_CAP" || key==L"RES_PRICE") return upper(s)==L"AUTO" || number(s,false);
    if (key==L"PROD COST") {
        size_t start=0;
        for (;;) {
            auto end=s.find(';',start);
            if (!number(trim(s.substr(start,end-start)),true)) return false;
            if (end==Text::npos) return true;
            start=end+1;
        }
    }
    if (key==L"PRODUCTION_CATEGORY" || key==L"PRODUCTION_CATEGORY_AI" || key==L"PRIORITY") return number(s,false);
    if (key==L"PROD POINT" || key==L"UPKEEP" || (key.substr(0,2)==L"W_" && key!=L"W_WEAPON_BULLET" && key!=L"W_ANGLE"))
        return number(s,true);
    return true;
}

std::vector<Note> Catalog::review(bool changes, bool validate) const {
    std::vector<Note> notes;
    std::map<Text,std::vector<int>> ids;
    for (int i=0;i<int(rows.size());++i) if (!rows[i].removed) ids[upper(trim(rows[i].id()))].push_back(i);
    std::vector<std::vector<int>> links(rows.size());
    int live=0;
    for (int i=0;i<int(rows.size());++i) {
        auto& r=rows[i];
        auto& old=original(r);
        if (r.removed) {
            if (!r.added && changes) notes.push_back({i,L"Delete",L"ID",get(old,L"ID")+L"  (check external references)"});
            continue;
        }
        ++live;
        if (r.pendingText && changes) notes.push_back({i,L"Link",L"NAME",L"Convert old inline text to vanilla InventionText.lng references."});
        if (r.added && changes) notes.push_back({i,L"Add",L"ID",old.empty() ? L"New invention: "+r.name() : L"Copy of "+get(old,L"ID")+L" as "+r.id()});
        auto id=upper(trim(r.id()));
        bool renamed = r.added || r.id()!=get(old,L"ID");
        if (validate) {
            if (id.empty() || id==L"NONE" || (renamed && !validId(r.id())))
                notes.push_back({i,L"Error",L"ID",L"Enter an ID without spaces, quotes or semicolons."});
            if (ids[id].size()>1) notes.push_back({i,renamed ? L"Error" : L"Warning",L"ID",L"Duplicate ID: "+r.id()});
            if (renamed && !r.added) notes.push_back({i,L"Warning",L"ID",L"Renaming does not update scripts, AI profiles or other references."});
            for (auto key : requirements) {
                Text ref=upper(trim(r.value(key)));
                if (ref.empty() || ref==L"NONE") continue;
                auto& matches=ids[ref];
                if (matches.size()!=1) notes.push_back({i,L"Warning",key,(matches.empty()? L"Missing: " : L"Ambiguous: ")+r.value(key)});
                else links[i].push_back(matches[0]);
            }
        }
        for (auto& [key,val] : r.fields) {
            Text was = get(old,key);
            if (val==was) continue;
            if (changes && !(r.added && key==L"ID")) notes.push_back({i,L"Edit",key,was+L"  ->  "+val});
            if (!validate) continue;
            if (val.find_first_of(L"\t\r\n")!=Text::npos) notes.push_back({i,L"Error",key,L"Tabs and line breaks are not allowed."});
            if (!validValue(key,trim(val))) notes.push_back({i,L"Error",key,L"Check numeric format: "+val});
            bool local=std::find(std::begin(textKeys),std::end(textKeys),key)!=std::end(textKeys);
            if (local && !val.empty() && !gameLiteral(val) && (isLocal(val) || val.substr(0,2)!=L"#i" || val.back()!='#'))
                notes.push_back({i,L"Error",key,L"Use plain text without brackets, # or **, or a stock #iKEY# reference."});
            try { encode(val,!local && tables[r.table].source.front()==0xfeff); }
            catch (const Text& e) { notes.push_back({i,L"Error",key,e}); }
        }
    }
    if (validate) {
        if (!live) notes.push_back({-1,L"Error",L"",L"Cannot remove the entire catalog."});
        // Iterative DFS: editing a cycle must not recurse forever.
        std::vector<int> state(rows.size());
        for (int root=0;root<int(rows.size());++root) if (!state[root]) {
            std::vector<int> stack{root};
            while (!stack.empty()) {
                int cur=stack.back();
                state[cur]=1;
                if (links[cur].empty()) { state[cur]=2; stack.pop_back(); continue; }
                int next=links[cur].back();
                links[cur].pop_back();
                if (!state[next]) stack.push_back(next);
                else if (state[next]==1) notes.push_back({cur,L"Error",L"BASE REQ",L"Circular requirements through "+rows[next].id()});
            }
        }
    }
    return notes;
}

Text Catalog::render(int table) const {
    auto& t=tables.at(table);
    std::vector<std::vector<const Entry*>> byLine(t.lines.size()+1);
    for (auto& r : rows) if (r.table==table && !r.removed) byLine[r.line].push_back(&r);
    // Place fresh rows after the last ID and before trailing spreadsheet totals.
    // The key header supplies the full width, including unnamed and padded cells.
    size_t insertAt=t.lines.size();
    while (insertAt>3 && t.lines[insertAt-1].original.empty()) --insertAt;
    Text output;
    for (size_t n=0;n<=t.lines.size();++n) {
        if (n==insertAt && !byLine.back().empty()) {
            auto width=split(t.lines[2].raw).size();
            auto& eol=t.lines[0].ending;
            for (auto row : byLine.back()) {
                if (!output.empty() && output.back()!=L'\n' && output.back()!=L'\r') output+=eol;
                for (size_t k=0;k<width;++k) {
                    if (k) output+=L'\t';
                    if (k<t.columns.size()) output+=quote(stored(*row,t.columns[k]),L"");
                }
                if (insertAt<t.lines.size() || !t.lines.back().ending.empty()) output+=eol;
            }
        }
        if (n==t.lines.size()) break;
        auto& line=t.lines[n];
        if (line.original.empty()) { output+=line.raw+line.ending; continue; }
        for (auto row : byLine[n]) {
            auto cells=split(line.raw);
            for (size_t k=0;k<t.columns.size();++k) {
                auto& key=t.columns[k];
                if (key.empty()) continue;
                Text value=stored(*row,key);
                if (value==(k<cells.size() ? unquote(cells[k]) : Text())) continue;
                if (k>=cells.size()) cells.resize(k+1);
                cells[k]=quote(value,row->textBase.count(key) ? L"" : cells[k]);
            }
            for (size_t k=0;k<cells.size();++k) {
                if (k) output+=L'\t';
                output+=cells[k];
            }
            output+=line.ending.empty() && row!=byLine[n].back() ? t.lines[0].ending : line.ending;
        }
    }
    return output;
}

// Stage every output before replacing the first original. Each rename is atomic,
// not the whole set. On a later failure, keep the session and report the count.
void Catalog::save(const fs::path& destination,const TreePlan* tree) {
    for (auto& n : review(false,true)) if (n.kind==L"Error") throw n.key+L": "+n.details;
    bool copy=!destination.empty();
    if (copy && (!fs::is_directory(destination) || !fs::is_empty(destination))) throw Text(L"Choose an empty export folder.");
    auto outFolder=copy ? (tree ? destination/L"Inventions" : destination) : folder;
    struct Pending { fs::path temp, target; const Text* previous; bool binary; };
    std::vector<Pending> staged;
    size_t saved=0;
    Catalog verified;
    verified.textSource=renderText();
    auto checkOriginal=[&](const Pending& item) {
        if (item.binary) { tree->checkTarget(); return; }
        if (item.previous ? readFile(item.target)!=*item.previous : fs::exists(item.target))
            throw L"File changed outside the editor. Export a copy or reload:\n"+item.target.wstring();
    };
    auto stageFile=[&](const fs::path& target,const std::string& bytes,const Text* previous,bool binary) {
        auto temp=target.wstring()+L"."+to_wstring(GetCurrentProcessId())+L".tmp";
        Pending item{temp,target,previous,binary};
        checkOriginal(item);
        HANDLE out=CreateFileW(temp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
        if (out==INVALID_HANDLE_VALUE) throw L"Cannot create temporary file. Check folder permissions:\n"+temp;
        DWORD count=0;
        bool ok=WriteFile(out,bytes.data(),DWORD(bytes.size()),&count,nullptr) && count==bytes.size() && FlushFileBuffers(out);
        CloseHandle(out);
        staged.push_back(std::move(item));
        if (!ok || (binary ? readTree(temp) : encode(readFile(temp),bytes.compare(0,3,"\xef\xbb\xbf")==0))!=bytes)
            throw L"Could not verify temporary file:\n"+temp;
    };
    auto stage=[&](const fs::path& name,const Text& text,const Text& previous) {
        stageFile(outFolder/name,encode(text,text.front()==0xfeff),copy || previous.empty() ? nullptr : &previous,false);
    };
    try {
        if (tree) {
            tree->checkTarget();
            if (copy && !fs::create_directory(outFolder)) throw Text(L"Cannot create exported Inventions folder.");
        }
    if (!copy && !legacySource.empty() && readFile(folder/legacyFile)!=legacySource)
            throw Text(L"InventionText.tsv changed. Reload before converting.");
        for (int i=0;i<int(tables.size());++i) {
            auto& t=tables[i];
            Text text=render(i);
            if (!copy && text==t.source && (tree || verified.textSource!=textSource) && readFile(t.path)!=t.source)
                throw L"File changed outside the editor. Reload before updating:\n"+t.path.wstring();
            if (copy || text!=t.source) stage(t.path.filename(),text,t.source);
            auto parsed=parse(t.path,text);
            std::vector<const Entry*> expected;
            for (auto& r : rows) if (r.table==i && !r.removed) expected.push_back(&r);
            std::stable_sort(expected.begin(),expected.end(),[](auto a,auto b){return a->line<b->line;});
            size_t index=0;
            for (auto& l : parsed.lines) if (!l.original.empty()) {
                if (index>=expected.size()) throw L"Row verification failed:\n"+t.path.wstring();
                auto& r=*expected[index++];
                for (auto& [key,val] : l.original) if (stored(r,key)!=val) throw L"Cell verification failed: "+key+L" in "+t.path.wstring();
            }
            if (index!=expected.size() || parsed.columns!=t.columns) throw L"Table verification failed:\n"+t.path.wstring();
            verified.tables.push_back(std::move(parsed));
        }
        if (!verified.textSource.empty() && (copy || verified.textSource!=textSource))
            stage(textFile,verified.textSource,textSource);
        else if (!copy) checkOriginal({{},folder/textFile,textSource.empty() ? nullptr : &textSource});
        addRows(verified);
        if (verified.changedCount() || verified.renderText()!=verified.textSource)
            throw Text(L"InventionText.lng did not match the exported tables.");
        if (tree && tree->output!=tree->before) {
            stageFile(tree->target,tree->output,nullptr,true);
            tree->backup();
        }
        for (auto& item : staged) {
            checkOriginal(item);
            bool replace=item.binary ? !tree->before.empty() : item.previous!=nullptr;
            if (!MoveFileExW(item.temp.c_str(),item.target.c_str(),MOVEFILE_WRITE_THROUGH | (replace ? MOVEFILE_REPLACE_EXISTING : 0)))
                throw L"Could not replace file. Check permissions or close other editors:\n"+item.target.wstring();
            ++saved;
        }
    } catch (const Text& e) {
        for (size_t i=saved;i<staged.size();++i) DeleteFileW(staged[i].temp.c_str());
        if (copy && tree && !saved) RemoveDirectoryW(outFolder.c_str());
        throw saved ? e+L"\nAlready written: "+to_wstring(saved)+L" file(s). Check the folder before reloading." : e;
    } catch (...) {
        for (size_t i=saved;i<staged.size();++i) DeleteFileW(staged[i].temp.c_str());
        if (copy && tree && !saved) RemoveDirectoryW(outFolder.c_str());
        throw;
    }
    if (!copy) {
        tables=std::move(verified.tables);
        rows=std::move(verified.rows);
        textSource=std::move(verified.textSource);
        legacySource.clear();
        undo.clear(); redo.clear();
    }
}
}
