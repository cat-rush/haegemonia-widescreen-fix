#include "catalog.hpp"
#include <cassert>
#include <fstream>
#include <iostream>
#include <algorithm>

using namespace inv;

static bool errors(const Catalog& c) {
    for (auto& note : c.review(false,true)) if (note.kind==L"Error") return true;
    return false;
}

// Only a newly-created sandbox is ever saved in place.
int wmain(int argc, wchar_t** argv) try {
    if (argc!=3) return 2;
    auto stock=Catalog::load(argv[1]);
    fs::path sandbox=argv[2];
    if (!fs::create_directory(sandbox)) return 3;
    assert(stock.tables.size()==16 && stock.rows.size()==476);
    assert(stock.find(L"sh_bas20").size()==2);
    assert(stock.lookup(L"#iNINV_N_Bio_bas00#")==L"Basic Planet Technologies");
    for (auto& note : stock.review(true,true)) std::wcout<<note.kind<<L": "<<note.details<<L'\n';
    assert(!errors(stock));
    stock.save(sandbox);
    assert(!fs::exists(sandbox/textFile));
    for (auto& t : stock.tables) assert(readFile(sandbox/t.path.filename())==t.source);
    auto c=Catalog::load(sandbox);
    auto locate=[&](Text id){ auto matches=c.find(id); assert(matches.size()==1); return matches[0]; };
    for (auto bad : {L"",L"none",L"with space",L"bio_BAS02"}) {
        bool rejected=false;
        try { c.create(0,bad,L"Rejected"); } catch (const Text&) { rejected=true; }
        assert(rejected && !c.changedCount());
    }
    for (int i=0;i<int(c.tables.size());++i) {
        int index=c.create(i,L"Test_"+std::to_wstring(i),L"New research");
        assert(c.rows[index].value(L"RP")==L"100" && c.rows[index].value(L"REQ1").empty());
        c.edit(index,L"MODIFIER_VALUE",L"RESEARCH=10; TRADE=20",false);
    }
    c.save();
    assert(readFile(sandbox/textFile).find(L"]\r\nNew research\r\n")!=Text::npos);
    for (auto& t : c.tables) assert(t.source.find(L"New research")==Text::npos && t.source.find(L"#iNXI_")!=Text::npos);
    c=Catalog::load(sandbox);
    for (int i=0;i<int(c.tables.size());++i) {
        int index=locate(L"Test_"+std::to_wstring(i));
        assert(c.rows[index].table==i && c.rows[index].value(L"MODIFIER_VALUE")==L"RESEARCH=10; TRADE=20");
        c.remove(index);
        assert(c.render(i)==stock.tables[i].source);
    }
    c.save();
    int bio=locate(L"Bio_bas02"), hull=locate(L"Gns_bas09");
    auto stockToken=c.rows[bio].value(L"NAME");
    c.edit(bio,L"NAME_TEXT",L"Orbit \"A\"; test",false);
    assert(c.rows[bio].value(L"NAME")==L"Orbit \"A\"; test");
    c.step(false);
    assert(c.rows[bio].value(L"NAME")==stockToken && !c.changedCount());
    c.step(true);
    c.edit(bio,L"DESCRIPTION_TEXT",L"Growth +10%",false);
    auto pair=c.find(L"Sh_bas20");
    c.edit(pair[0],L"SHORT_NAME",L"First",false);
    c.edit(pair[1],L"SHORT_NAME",L"Second",false);
    auto share=sandbox/L"Shared";
    fs::create_directory(share);
    c.save(share);
    assert(c.changedCount()==3 && readFile(c.tables[0].path)==stock.tables[0].source);
    auto portable=Catalog::load(share);
    assert(!portable.changedCount() && portable.rows[bio].value(L"DESCRIPTION")==L"Growth +10%");
    assert(portable.rows[pair[0]].value(L"SHORT_NAME")==L"First" && portable.rows[pair[1]].value(L"SHORT_NAME")==L"Second");
    assert(portable.rows[bio].value(L"NAME")==L"Orbit \"A\"; test");
    assert(portable.textSource.find(stockToken)!=Text::npos);
    assert(portable.tables[0].source.find(L"Growth +10%")==Text::npos);
    assert(portable.stored(portable.rows[pair[0]],L"SHORT_NAME")!=portable.stored(portable.rows[pair[1]],L"SHORT_NAME"));
    auto physical=portable.tables[0].source;
    portable.edit(bio,L"NAME",L"Another name",false);
    portable.save();
    assert(readFile(portable.tables[0].path)==physical);
    assert(Catalog::load(share).rows[bio].value(L"NAME")==L"Another name");
    fs::rename(share/textFile,share/L"missing");
    bool missing=false;
    try { Catalog::load(share); } catch (const Text&) { missing=true; }
    assert(missing);
    fs::rename(share/L"missing",share/textFile);
    portable.restoreText(bio);
    assert(portable.render(0)==stock.tables[0].source);
    portable.step(false); assert(!portable.changedCount());
    portable.step(true); portable.save();
    assert(readFile(portable.tables[0].path)==stock.tables[0].source);
    // Local text edited in another program must prevent any in-place write.
    std::ofstream(share/textFile,std::ios::app)<<"\n";
    portable.edit(bio,L"NAME",L"conflict",false);
    bool conflict=false;
    try { portable.save(); } catch (const Text&) { conflict=true; }
    assert(conflict && readFile(portable.tables[0].path)==stock.tables[0].source);
    fs::remove_all(share);
    auto installed=sandbox/L"Game_Inf"/L"Inventions";
    fs::create_directories(installed);
    stock.save(installed);
    std::ofstream(installed/legacyFile,std::ios::binary)<<"Table\tID\tField\tOriginal\tText\r\nPlanettech Biotechnologies.txt\tBio_bas02\tNAME\t#iINV_N_Bio_bas02#\tLocal name\r\n";
    portable=Catalog::load(installed);
    assert(portable.changedCount()==1 && portable.rows[bio].value(L"NAME")==L"Local name");
    portable.save();
    assert(readFile(portable.tables[0].path).find(L"\tLocal name\t")==Text::npos);
    assert(Catalog::load(installed).rows[bio].value(L"NAME")==L"Local name");
    auto texts=installed.parent_path()/L"GameText";
    fs::create_directory(texts);
    auto manifest=texts/L"GameTexts.inf";
    fs::copy_file(stock.folder.parent_path()/L"GameText"/L"GameTexts.inf",manifest);
    assert(manifestAvailable(installed) && !textEnabled(installed));
    setTextEnabled(installed,true); setTextEnabled(installed,true);
    assert(textEnabled(installed));
    setTextEnabled(installed,false);
    assert(!textEnabled(installed));
    auto bytes=[](const fs::path& file) {std::ifstream f(file,std::ios::binary); return std::string(std::istreambuf_iterator<char>(f),{});};
    assert(bytes(manifest)==bytes(texts/L"GameTexts.inf.invention.bak"));
    fs::remove_all(installed.parent_path());
    c=Catalog::load(sandbox);
    c.edit(bio,L"RP",L"7",false);
    c.edit(bio,L"RP",L"750",true);
    assert(c.changedCount()==1);
    c.step(false);
    assert(c.changedCount()==0);
    c.step(true);
    assert(c.rows[bio].value(L"RP")==L"750");
    auto& r=c.rows[bio];
    auto expected=c.tables[r.table].source;
    auto pos=expected.find(L"\t300\t300\t300\t",expected.find(L"\nBio_bas02\t"));
    expected.replace(pos,13,L"\t300\t300\t750\t");
    assert(c.render(r.table)==expected);
    c.edit(hull,L"REQ1",L"Gns_bas09",false);
    assert(errors(c)); c.step(false);
    c.edit(hull,L"PROD COST",L"1;2;3;4",false);
    c.edit(hull,L"REMARK",L"The \"new\" value; test",false);
    c.edit(hull,L"UPKEEP",L"??",false);
    assert(errors(c)); c.step(false);
    c.edit(hull,L"NAME_TEXT",L"\x6d4b",false);
    assert(errors(c)); c.step(false);
    int added=c.duplicate(hull);
    c.edit(added,L"ID",L"BIO_bas02",false);
    assert(errors(c)); c.step(false);
    c.remove(added); c.step(false);
    int second=c.find(L"sh_bas20")[1];
    c.edit(second,L"RP",L"555",false);
    assert(!errors(c));
    c.save();
    assert(!c.changedCount() && c.undo.empty());
    c=Catalog::load(sandbox);
    assert(c.rows.size()==477 && c.rows[locate(L"Gns_bas09_copy")].value(L"REMARK")==L"The \"new\" value; test");
    assert(c.rows[c.find(L"Sh_bas20")[0]].value(L"RP")==L"300");
    assert(c.rows[c.find(L"Sh_bas20")[1]].value(L"RP")==L"555");
    c.remove(locate(L"Gns_bas09_copy")); c.save();
    assert(c.rows.size()==476);
    for (int i=0;i<int(c.rows.size());++i) c.edit(i,L"RP",L"123",false);
    auto last=c.tables.back().path;
    std::ofstream(last,std::ios::app)<<"changed";
    bool refused=false;
    try { c.save(); } catch (const Text&) { refused=true; }
    assert(refused && readFile(c.tables.front().path)==c.tables.front().source);
    for (auto& file : fs::directory_iterator(sandbox)) assert(file.path().extension()==L".txt" || file.path().filename()==textFile);
    fs::remove_all(sandbox);
    std::wcout<<L"Passed: 16 tables, 476 rows, linked text, legacy migration, manifest registration/restore, duplicate IDs and conflicts.\n";
    return 0;
} catch (const Text& e) { std::wcerr<<e<<L'\n'; return 1; }
