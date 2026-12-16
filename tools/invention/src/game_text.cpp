#include "catalog.hpp"
#include <windows.h>
#include <algorithm>
#include <cstdint>
#include <fstream>
#include <cstring>

namespace inv {
namespace {
constexpr char dictionary[]="game_inf/inventions/inventiontext.lng";
static fs::path manifest(fs::path folder) {
    if (folder.filename().empty()) folder=folder.parent_path();
    if (upper(folder.filename().wstring())!=L"INVENTIONS" || upper(folder.parent_path().filename().wstring())!=L"GAME_INF")
        return {};
    return folder.parent_path()/L"GameText"/L"GameTexts.inf";
}
static std::string readBytes(const fs::path& path) {
    std::ifstream f(path,std::ios::binary|std::ios::ate);
    auto n=f.tellg();
    if (n<30 || n>4*1024*1024) throw L"Cannot read GameTexts.inf:\n"+path.wstring();
    std::string data(size_t(n),0);
    if (!f.seekg(0).read(data.data(),n)) throw L"Could not read:\n"+path.wstring();
    return data;
}
static void require(bool ok) {
    if (!ok) throw Text(L"Unsupported GameTexts.inf layout. Expected a compiled GameTextsList manifest.");
}
template<class T> T number(const std::string& bytes,size_t pos) {
    require(pos<=bytes.size() && sizeof(T)<=bytes.size()-pos);
    T out; std::memcpy(&out,bytes.data()+pos,sizeof(out)); return out;
}
template<class T> void put(std::string& out,T value) {
    out.append(reinterpret_cast<const char*>(&value),sizeof(value));
}
static bool samePath(std::string value) {
    std::replace(value.begin(),value.end(),'\\','/');
    return _stricmp(value.c_str(),dictionary)==0;
}

// Narrow, lossless transformation of the original binary INF. Preserve the
// language names, existing item order and original string indices verbatim.
struct Manifest {
    struct Language { uint16_t name; std::vector<uint16_t> files; };
    std::vector<Language> languages;
    std::vector<std::string> strings;
    uint16_t key=0;
    size_t linked=0;
    std::string header;

    explicit Manifest(const std::string& bytes) {
        auto u32=[&](size_t p){return number<uint32_t>(bytes,p);};
        auto u16=[&](size_t p){return number<uint16_t>(bytes,p);};
        require(u32(0)==0xffffa5ad && u32(8)==0 && u32(12)==1 && u32(18)==0);
        size_t end=u32(4), count=u32(end), p=end+4;
        require(count<=65536);
        for (size_t i=0;i<count;++i) {
            auto q=bytes.find('\0',p); require(q!=std::string::npos);
            strings.push_back(bytes.substr(p,q-p)); p=q+1;
        }
        require(p==bytes.size() && u16(16)<count && strings[u16(16)]=="GameTextsList");
        header=bytes.substr(0,26); p=26;
        for (size_t i=0;i<u32(22);++i) {
            Language lang{u16(p),{}};
            size_t n=u32(p+2);
            require(lang.name<count && n && !u32(p+6)); p+=10;
            bool found=false;
            for (size_t j=0;j<n;++j,p+=6) {
                if (!i && !j) key=u16(p);
                require(key<count && strings[key]=="GameText" && u16(p)==key && u16(p+2)==1 && u16(p+4)<count);
                uint16_t file=u16(p+4);
                if (samePath(strings[file])) { require(!found); found=true; ++linked; }
                lang.files.push_back(file);
            }
            languages.push_back(std::move(lang));
        }
        require(!languages.empty() && p==end);
    }
    std::string change(bool enable) const {
        auto pool=strings;
        size_t index=std::find_if(pool.begin(),pool.end(),samePath)-pool.begin();
        if (enable && index==pool.size()) { require(index<65536); pool.emplace_back(dictionary); }
        std::string out=header;
        for (auto& lang : languages) {
            auto files=lang.files;
            auto match=[&](uint16_t id){return samePath(pool[id]);};
            if (!enable) files.erase(std::remove_if(files.begin(),files.end(),match),files.end());
            else if (std::none_of(files.begin(),files.end(),match)) files.push_back(uint16_t(index));
            require(!files.empty());
            put(out,lang.name); put(out,uint32_t(files.size())); put(out,uint32_t(0));
            for (auto file : files) { put(out,key); put(out,uint16_t(1)); put(out,file); }
        }
        if (!enable && index+1==pool.size() && pool.back()==dictionary) pool.pop_back();
        uint32_t offset=uint32_t(out.size());
        std::memcpy(out.data()+4,&offset,4);
        put(out,uint32_t(pool.size()));
        for (auto& s : pool) { out+=s; out+='\0'; }
        return out;
    }
};
}

bool manifestAvailable(const fs::path& folder) {
    auto path=manifest(folder);
    return !path.empty() && fs::is_regular_file(path);
}
bool textEnabled(const fs::path& folder) {
    Manifest parsed(readBytes(manifest(folder)));
    return parsed.linked==parsed.languages.size();
}
void setTextEnabled(const fs::path& folder,bool enable) {
    const auto path=manifest(folder);
    if (!manifestAvailable(folder)) throw Text(L"Open the installed Game_Inf\\Inventions folder first.");
    if (enable) {
        auto disk=Catalog::load(folder);
        if (disk.textSource.find(L"[NXI_")==Text::npos) throw Text(L"Save or install a folder with linked text before enabling it.");
    }
    auto before=readBytes(path);
    Manifest parsed(before);
    std::string after=parsed.change(enable);
    if (before==after) return;
    Manifest check(after);
    require(check.linked==(enable ? parsed.languages.size() : 0));
    // Never overwrite an earlier backup, including one from another mod.
    auto backup=path.wstring()+L".invention.bak";
    if (!CopyFileW(path.c_str(),backup.c_str(),TRUE) && GetLastError()!=ERROR_FILE_EXISTS)
        throw Text(L"Cannot back up GameTexts.inf. Check folder permissions.");
    auto temp=path.wstring()+L"."+std::to_wstring(GetCurrentProcessId())+L".tmp";
    HANDLE h=CreateFileW(temp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (h==INVALID_HANDLE_VALUE) throw Text(L"Cannot stage GameTexts.inf.");
    DWORD n=0;
    bool ok=WriteFile(h,after.data(),DWORD(after.size()),&n,nullptr) && n==after.size() && FlushFileBuffers(h);
    CloseHandle(h);
    try {
        if (!ok || readBytes(temp)!=after || readBytes(path)!=before ||
            !MoveFileExW(temp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))
            throw Text(L"GameTexts.inf changed externally or could not be replaced. Check the game folder.");
    } catch (...) { DeleteFileW(temp.c_str()); throw; }
}
}
