#include "model.hpp"
#include "inflate.hpp"
#include <windows.h>
#include <filesystem>
#include <fstream>
#include <memory>
#include <set>
#include <charconv>
#include <cstring>
#include <cctype>

namespace scp {
namespace fs = std::filesystem;

static bool xmlChar(unsigned c) {
    return c == 9 || c == 10 || c == 13 || (c >= 32 && c <= 0xd7ff) ||
           (c >= 0xe000 && c <= 0xfffd) || (c >= 0x10000 && c <= 0x10ffff);
}

std::string xmlEscape(const std::string& s) {
    std::string o;
    for (unsigned char c : s) {
        switch (c) {
            case '&': o += "&amp;"; break;
            case '<': o += "&lt;"; break;
            case '>': o += "&gt;"; break;
            case '"': o += "&quot;"; break;
            case '\'': o += "&apos;"; break;
            default: if (xmlChar(c)) o += (char)c;
        }
    }
    return o;
}

std::string xmlUnescape(const std::string& s) {
    std::string o;
    for (size_t i=0; i<s.size(); ++i) {
        if (s[i] != '&') { o += s[i]; continue; }
        size_t e = s.find(';', i);
        if (e == std::string::npos) throw std::runtime_error("unterminated XML entity");
        auto key = s.substr(i+1, e-i-1);
        if (key == "amp") o += '&';
        else if (key == "lt") o += '<';
        else if (key == "gt") o += '>';
        else if (key == "apos") o += '\'';
        else if (key == "quot") o += '"';
        else if (key.size() >= 2 && key[0] == '#') {
            bool hex = key[1] == 'x';
            unsigned cp = 0;
            auto result = std::from_chars(key.data() + (hex ? 2 : 1), key.data()+key.size(), cp, hex ? 16 : 10);
            if (result.ec != std::errc{} || result.ptr != key.data()+key.size() || !xmlChar(cp))
                throw std::runtime_error("invalid XML character reference");
            if (cp < 128) o += (char)cp;
            else {
                int count = cp < 2048 ? 1 : cp < 65536 ? 2 : 3;
                o += (char)((0xff << (7-count)) | (cp >> (6*count)));
                while (count) o += (char)(128 | ((cp >> (6*--count)) & 63));
            }
        } else throw std::runtime_error("unknown XML entity");
        i = e;
    }
    return o;
}

namespace {
// SCP uses mixed content: the editable label precedes the first child, and
// text after a child belongs to a separate position in the source document.
struct Parser {
    const std::string& s;
    size_t pos = 0, nodes = 0;
    [[noreturn]] void fail(const std::string& reason) const {
        size_t line=1, column=1;
        for (size_t i=0; i<pos; ++i) {
            if (s[i]=='\n') { ++line; column=1; } else ++column;
        }
        throw std::runtime_error("XML line " + std::to_string(line) + ", column " + std::to_string(column) + ": " + reason);
    }
    bool at(const char* token) const { return s.compare(pos, std::strlen(token), token)==0; }
    bool take(const char* token) {
        if (!at(token)) return false;
        pos += std::strlen(token);
        return true;
    }
    bool ws() {
        size_t start = pos;
        while (pos<s.size() && std::strchr(" \r\n\t", s[pos])) ++pos;
        return pos!=start;
    }
    bool comment() {
        if (!take("<!--")) return false;
        auto end = s.find("--", pos);
        if (end==s.npos || s.compare(end,3,"-->")!=0) fail("bad XML comment");
        pos = end+3;
        return true;
    }
    std::string name() {
        auto start = pos;
        while (pos<s.size()) {
            unsigned char c = s[pos];
            if (!(std::isalpha(c) || c=='_' || c==':' || (pos!=start && (std::isdigit(c) || c=='-' || c=='.')))) break;
            ++pos;
        }
        if (start==pos) fail("expected element or attribute name");
        return s.substr(start,pos-start);
    }
    std::string decode(size_t begin) {
        try { return xmlUnescape(s.substr(begin,pos-begin)); }
        catch (const std::runtime_error& e) { fail(e.what()); }
    }
    std::string attribute() {
        ws();
        if (!take("=")) fail("expected '='");
        ws();
        if (!at("\"") && !at("'")) fail("expected quoted value");
        char quote = s[pos++];
        size_t start = pos;
        while (pos<s.size() && s[pos]!=quote && s[pos]!='<') ++pos;
        if (pos==s.size() || s[pos]!=quote) fail("invalid attribute value");
        auto result = decode(start);
        ++pos;
        return result;
    }
    std::string content(std::string* label) {
        auto begin = pos;
        std::string text;
        while (pos<s.size()) {
            if (comment()) continue;
            if (take("<![CDATA[")) {
                auto end = s.find("]]>",pos);
                if (end==s.npos) fail("unterminated CDATA");
                text.append(s,pos,end-pos);
                pos = end+3;
            } else if (s[pos]=='<') break;
            else {
                auto start=pos;
                while (pos<s.size() && s[pos]!='<') {
                    if (s[pos]==']' && at("]]>")) fail("unexpected CDATA terminator");
                    ++pos;
                }
                text += decode(start);
            }
        }
        auto first=text.find_first_not_of(" \n\r\t");
        if (label && first!=text.npos) *label=text.substr(first,text.find_last_not_of(" \n\r\t")-first+1);
        return s.substr(begin,pos-begin);
    }
    std::unique_ptr<Node> element(Node* parent, int depth) {
        if (depth>128 || ++nodes>200000) fail("script too deep or too large");
        auto start=pos;
        if (!take("<")) fail("expected '<'");
        auto n=std::make_unique<Node>(name(),parent);
        std::set<std::string> seen;
        for (;;) {
            bool spaced=ws();
            if (take("/>") || take(">")) break;
            if (!spaced) fail("bad opening tag");
            auto key=name();
            if (!seen.insert(key).second) fail("duplicate attribute: "+key);
            n->attrs.emplace_back(key,attribute());
        }
        n->expanded = n->attr("ScriptEditorExpanded")=="1";
        n->opening=s.substr(start,pos-start);
        if (s[pos-2]=='/') return n;
        n->content=content(&n->text);
        n->originalText=n->text;
        while (!at("</")) {
            if (pos==s.size()) fail("missing </"+n->tag+">");
            auto child=element(n.get(),depth+1);
            child->tail=content(nullptr);
            n->children.push_back(child.release());
        }
        start=pos;
        pos+=2;
        if (name()!=n->tag) fail("expected </"+n->tag+">");
        ws();
        if (!take(">")) fail("invalid closing tag");
        n->closing=s.substr(start,pos-start);
        return n;
    }
    Node* document() {
        if (s.empty() || s.size()>maxScriptBytes) fail("empty or oversized script");
        for (; pos<s.size(); ++pos) if (!xmlChar((unsigned char)s[pos])) fail("invalid control character or binary file");
        pos=0;
        take("\xef\xbb\xbf");
        if (take("<?xml")) {
            if (!ws() || name()!="version" || attribute()!="1.0") fail("expected XML 1.0 declaration");
            while (ws() && !at("?>")) {
                auto key=name(), value=attribute();
                if (key=="encoding" && _stricmp(value.c_str(),"UTF-8")==0) continue;
                if (key=="standalone" && (value=="yes" || value=="no")) continue;
                fail("unsupported XML declaration (use UTF-8)");
            }
            if (!take("?>")) fail("bad XML declaration");
        }
        do { ws(); } while (comment());
        auto start=pos;
        auto root=element(nullptr,1);
        if (root->tag!="Script") fail("expected Script root");
        root->prefix=s.substr(0,start);
        start=pos;
        do { ws(); } while (comment());
        if (pos!=s.size()) fail("extra data after Script");
        root->tail=s.substr(start);
        return root.release();
    }
};

void writeNode(std::string& out, Node* n) {
    out += n->prefix;
    bool emptyTag=n->opening.size()>1 && n->opening[n->opening.size()-2]=='/';
    if (emptyTag && n->text.empty() && n->children.empty()) { out+=n->opening; out+=n->tail; return; }
    if (!n->opening.empty() && !emptyTag) out+=n->opening;
    else {
        out+="<"+n->tag;
        for (auto& a:n->attrs) out+=" "+a.first+"=\""+xmlEscape(a.second)+"\"";
        out+='>';
    }
    if (n->text==n->originalText && (!n->closing.empty() || !n->content.empty())) out+=n->content;
    else {
        out+='\n';
        out+=xmlEscape(n->text);
        // Preserve comments even when replacing a mixed label.
        for (size_t i=0; (i=n->content.find('<',i))!=std::string::npos;) {
            if (n->content.compare(i,4,"<!--")==0) {
                auto end=n->content.find("-->",i)+3;
                out.append(n->content,i,end-i);
                i=end;
            } else i=n->content.find("]]>",i)+3;
        }
    }
    for (auto child:n->children) writeNode(out,child);
    out+=n->closing.empty() ? "</"+n->tag+">" : n->closing;
    out+=n->tail;
}

std::string readBytes(const fs::path& path) {
    std::ifstream file(path,std::ios::binary|std::ios::ate);
    if (!file) throw std::runtime_error("Cannot open file");
    auto len=file.tellg();
    if (len<0 || (uint64_t)len>maxScriptBytes+1024*1024) throw std::runtime_error("Unreadable or oversized script");
    std::string result((size_t)len,'\0');
    if (!file.seekg(0).read(result.data(),len)) throw std::runtime_error("Cannot read file");
    return result;
}
}

Node* parseXml(const std::string& text) { return Parser{text}.document(); }

std::string serializeXml(Node* root) {
    std::string out;
    writeNode(out,root);
    return out;
}

bool looksPacked(const std::string& c) {
    return c.size()>=6 && c[4]=='x' && ((0x7800+(unsigned char)c[5])%31)==0;
}

std::string loadScpFile(const std::string& path, bool* packed) {
    auto data=readBytes(fs::u8path(path));
    bool binary=looksPacked(data);
    if (packed) *packed=binary;
    return binary ? decompressScp((const uint8_t*)data.data(),data.size()) : data;
}

void saveScpFile(const std::string& path, const std::string& content, bool packed) {
    if (content.size()>maxScriptBytes) throw std::runtime_error("Script exceeds 32 MiB limit");
    auto target=fs::absolute(fs::u8path(path));
    auto bytes=packed ? compressScp(content) : content;
    // Same volume, unrelated .tmp name; never create a second script beside the mission.
    auto temp=target.parent_path()/(L"~scped-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64())+L".tmp");
    if (temp==target) throw std::runtime_error("Invalid destination");
    HANDLE file=CreateFileW(temp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (file==INVALID_HANDLE_VALUE) throw std::runtime_error("Cannot create temporary file in destination directory");
    DWORD written=0;
    bool ok=WriteFile(file,bytes.data(),(DWORD)bytes.size(),&written,nullptr) && written==bytes.size() && FlushFileBuffers(file);
    if (!CloseHandle(file)) ok=false;
    try {
        if (!ok || readBytes(temp)!=bytes || (packed && decompressScp((const uint8_t*)bytes.data(),bytes.size())!=content))
            throw std::runtime_error("Script write or verification failed");
        if (!MoveFileExW(temp.c_str(),target.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))
            throw std::runtime_error("Cannot replace destination. Check that the file is writable and not locked.");
    } catch (...) { DeleteFileW(temp.c_str()); throw; }
}

std::string quoteString(const std::string& s) { return "\""+s+"\""; }
std::string stripQuotes(const std::string& s) {
    return s.size()>=2 && s.front()=='"' && s.back()=='"' ? s.substr(1,s.size()-2) : s;
}
std::string unquoteString(const std::string& s) { return stripQuotes(s); }
std::string sniffScp(const std::string& s) { return looksPacked(s) ? "packed" : "text"; }
}
