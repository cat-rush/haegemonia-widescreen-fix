#pragma once
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace inv {
namespace fs = std::filesystem;
using Text = std::wstring;
using Fields = std::map<Text, Text>;
inline constexpr const wchar_t* requirements[] = {L"BASE REQ", L"REQ1", L"REQ2", L"REQ3"};
inline constexpr const wchar_t* races[] = {L"HUMAN", L"KARIAK", L"DARZOK"};
inline constexpr auto textFile=L"InventionText.lng";
inline constexpr auto legacyFile=L"InventionText.tsv";
inline constexpr const wchar_t* textKeys[]={L"SHORT_NAME",L"NAME",L"DESCRIPTION",L"NAME_TEXT",L"DESCRIPTION_TEXT"};
Text upper(Text s);
Text trim(const Text& s);
Text get(const Fields& fields, const Text& key);
Text readFile(const fs::path& path);

struct Line {
    Text raw, ending;
    Fields original;
};
struct Table {
    fs::path path;
    Text source;
    std::vector<Text> columns;
    std::vector<Line> lines;
};
struct Entry {
    int table, line; // Table::lines.size() for a new row without a source line.
    Fields fields;
    bool added = false, removed = false;
    Fields textBase{}; // Original literals or #i keys, retained across saves.
    bool pendingText=false; // Legacy literal export awaiting conversion to links.
    Text value(const Text& key) const { return get(fields,key); }
    Text id() const { return value(L"ID"); }
    Text name() const;
};
struct Change {
    int index;
    Text key, before, after; // Empty key toggles the row, not an individual cell.
    Fields relatedBefore{}, relatedAfter{};
};
struct Note {
    int index;
    Text kind, key, details;
};
struct TreePlan {
    fs::path target;
    std::string before, output;
    std::vector<Note> notes;
    int nodes=0, added=0, removed=0, moved=0;
    Text summary() const;
    void checkTarget() const;
    void backup() const;
};
std::string readTree(const fs::path& path);
struct Catalog {
    fs::path folder;
    std::vector<Table> tables;
    std::vector<Entry> rows;
    Fields english;
    Text textSource, legacySource;
    bool hasDictionary() const { return textSource.find(L"[NXI_")!=Text::npos; }
    std::vector<Change> undo, redo;

    static Catalog load(fs::path path);
    Text lookup(const Text& token) const;
    const Fields& original(const Entry& row) const;
    bool modified(const Entry& row) const;
    int changedCount() const;
    void edit(int i, const Text& key, const Text& value, bool merge);
    void restoreText(int i);
    Text uniqueId(const Text& base) const;
    int create(int table, const Text& id, const Text& name);
    int duplicate(int i);
    void remove(int i);
    int step(bool forward);
    std::vector<int> find(const Text& id) const;
    std::vector<int> dependents(int i) const;
    std::vector<Note> review(bool changes, bool validate) const;
    Text stored(const Entry& row, const Text& field) const;
    Text render(int table) const;
    Text renderText() const;
    // With a destination: export all tables to an empty directory; otherwise
    // replace only modified originals and adopt the verified tables as baseline.
    TreePlan planTree(const fs::path& destination={},const fs::path& fallback={}) const;
    void save(const fs::path& destination = {},const TreePlan* tree=nullptr);
};
bool manifestAvailable(const fs::path& folder);
bool textEnabled(const fs::path& folder);
void setTextEnabled(const fs::path& folder,bool enable);
}
