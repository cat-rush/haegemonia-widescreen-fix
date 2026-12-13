#include "model.hpp"
#include <algorithm>
#include <stdexcept>

namespace hmap {

void markDirty(Sec* s) {
    while (s) { s->dirty = true; s = s->parent; }
}

Key* Sec::key(const std::string& n) {
    for (auto& k : keys) if (k.name == n) return &k;
    return nullptr;
}

const Key* Sec::key(const std::string& n) const {
    for (auto& k : keys) if (k.name == n) return &k;
    return nullptr;
}

std::string Sec::val(const std::string& n, int i) const {
    const Key* k = key(n);
    if (!k || i < 0 || i >= (int)k->vals.size()) return "";
    return k->vals[i].s;
}

std::vector<std::string> Sec::vals(const std::string& n) const {
    std::vector<std::string> v;
    const Key* k = key(n);
    if (!k) return v;
    for (auto& x : k->vals) v.push_back(x.s);
    return v;
}

void Sec::setVals(const std::string& n, const std::vector<std::string>& vs) {
    Key* k = key(n);
    if (!k) {
        keys.push_back(Key());
        k = &keys.back();
        k->name = n;
    }
    k->vals.clear();
    for (auto& v : vs) k->vals.push_back(Val(v, needsQuote(v)));
    markDirty(this);
}

void Sec::setVal(const std::string& n, const std::string& v) {
    setVals(n, std::vector<std::string>{v});
}

void Sec::delKey(const std::string& n) {
    for (size_t i = 0; i < keys.size(); i++) {
        if (keys[i].name == n) { keys.erase(keys.begin() + i); markDirty(this); return; }
    }
}

Sec* Sec::sub(const std::string& n) {
    for (Sec* c : secs) if (c->name == n) return c;
    return nullptr;
}

Sec* Sec::addSub(const std::string& n) {
    Sec* c = new Sec(n);
    c->parent = this;
    secs.push_back(c);
    markDirty(this);
    return c;
}

Sec* Sec::clone() const {
    Sec* n = new Sec(name);
    n->raw = raw;
    n->dirty = false;
    n->keys = keys;
    for (const Sec* c : secs) {
        Sec* cc = c->clone();
        cc->parent = n;
        n->secs.push_back(cc);
    }
    return n;
}

std::vector<int> Sec::path() const {
    std::vector<int> p;
    const Sec* s = this;
    while (s && s->parent) {
        int idx = 0;
        for (size_t i = 0; i < s->parent->secs.size(); i++)
            if (s->parent->secs[i] == s) { idx = (int)i; break; }
        p.push_back(idx);
        s = s->parent;
    }
    std::reverse(p.begin(), p.end());
    return p;
}

Sec* Sec::at(const std::vector<int>& p) {
    Sec* s = this;
    for (int i : p) {
        if (i < 0 || i >= (int)s->secs.size()) return nullptr;
        s = s->secs[i];
    }
    return s;
}

bool isNumber(const std::string& s) {
    if (s.empty()) return false;
    bool digit = false;
    for (char c : s) {
        if (c >= '0' && c <= '9') digit = true;
        else if (c == '.' || c == '-' || c == '+') {}
        else return false;
    }
    return digit;
}

bool needsQuote(const std::string& s) {
    if (s.empty()) return true;
    if (s[0] == '#') return true;
    if (isNumber(s)) return false;
    for (char c : s) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) continue;
        if (c == '_' || c == '.' || c == '/' || c == '\\' || c == '-') continue;
        return true;
    }
    return false;
}

std::vector<std::string> splitComma(const std::string& s) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : s) {
        if (c == ',') {
            while (!cur.empty() && (cur.back() == ' ' || cur.back() == '\t')) cur.pop_back();
            out.push_back(cur);
            cur.clear();
        } else {
            if (cur.empty() && (c == ' ' || c == '\t')) continue;
            cur += c;
        }
    }
    while (!cur.empty() && (cur.back() == ' ' || cur.back() == '\t')) cur.pop_back();
    out.push_back(cur);
    if (out.size() == 1 && out[0].empty() && s.empty()) out.clear();
    return out;
}

std::string joinComma(const std::vector<std::string>& vs) {
    std::string o;
    for (size_t i = 0; i < vs.size(); i++) {
        if (i) o += ',';
        o += vs[i];
    }
    return o;
}

Sec* findByName(Sec* root, const std::string& id) {
    if (!root) return nullptr;
    if (root->name == id) return root;
    for (Sec* c : root->secs) {
        Sec* r = findByName(c, id);
        if (r) return r;
    }
    return nullptr;
}

struct P {
    const std::string& t;
    size_t i = 0;
    int line = 1;
    P(const std::string& s) : t(s) {}
    bool eof() const { return i >= t.size(); }
    char cur() const { return t[i]; }
    void skipSp() { while (!eof() && (cur() == ' ' || cur() == '\t')) i++; }
    void skipWS() {
        for (;;) {
            if (eof()) return;
            char c = cur();
            if (c == ' ' || c == '\t') i++;
            else if (c == '\r') i++;
            else if (c == '\n') { line++; i++; }
            else if (c == ';') { while (!eof() && cur() != '\n') i++; }
            else return;
        }
    }
    std::string ident() {
        size_t s = i;
        while (!eof()) {
            char c = cur();
            if (c == ',' || c == '[' || c == ']' || c == '=' || c == '{' || c == '}' ||
                c == ';' || c == '\r' || c == '\t' || c == '\n' || c == '#')
                break;
            i++;
        }
        return t.substr(s, i - s);
    }
    void fail(const std::string& m) {
        throw std::runtime_error("line " + std::to_string(line) + ": " + m);
    }
};

static void trim(std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t')) a++;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t')) b--;
    s = s.substr(a, b - a);
}

static Sec* parseSec(P& p, const std::string& name, Sec* parent);

static void parseBlock(P& p, Sec* s, bool allowEof) {
    for (;;) {
        p.skipWS();
        if (p.eof()) {
            if (allowEof) return;
            p.fail("missing '}'");
        }
        char c = p.cur();
        if (c == '}') return;
        if (c == '[') {
            p.i++;
            size_t ns = p.i;
            while (!p.eof() && p.cur() != ']' && p.cur() != '\n') p.i++;
            if (p.eof() || p.cur() != ']') p.fail("unterminated section name");
            std::string nm = p.t.substr(ns, p.i - ns);
            p.i++;
            Sec* sub = parseSec(p, nm, s);
            s->secs.push_back(sub);
        } else if (c == '#') {
            while (!p.eof() && p.cur() != '\n') p.i++;
        } else {
            std::string kn = p.ident();
            trim(kn);
            p.skipSp();
            Key k;
            k.name = kn;
            if (!p.eof() && p.cur() == '=') {
                p.i++;
                for (;;) {
                    p.skipSp();
                    if (p.eof()) break;
                    char c2 = p.cur();
                    if (c2 == '"') {
                        p.i++;
                        size_t vs = p.i;
                        while (!p.eof() && p.cur() != '"' && p.cur() != '\n') p.i++;
                        if (p.eof() || p.cur() != '"') p.fail("unterminated string");
                        k.vals.push_back(Val(p.t.substr(vs, p.i - vs), true));
                        p.i++;
                    } else {
                        std::string v = p.ident();
                        trim(v);
                        if (v.empty()) break;
                        k.vals.push_back(Val(v, false));
                    }
                    p.skipSp();
                    if (!p.eof() && p.cur() == ',') { p.i++; continue; }
                    break;
                }
            }
            if (!k.name.empty()) s->keys.push_back(k);
            else p.i++;
        }
    }
}

static Sec* parseSec(P& p, const std::string& name, Sec* parent) {
    p.skipWS();
    if (p.eof() || p.cur() != '{') p.fail("expected '{' after section name");
    p.i++;
    Sec* s = new Sec(name);
    s->parent = parent;
    size_t start = p.i;
    parseBlock(p, s, false);
    s->raw = p.t.substr(start, p.i - start);
    p.i++;
    return s;
}

Doc* parse(const std::string& text) {
    Doc* d = new Doc;
    d->raw = text;
    P p(text);
    parseBlock(p, d->root, true);
    return d;
}

static void emit(std::string& o, const Sec* s, int depth) {
    std::string tab(depth, '\t');
    for (const Key& k : s->keys) {
        o += tab;
        o += k.name;
        if (!k.vals.empty()) {
            o += '=';
            for (size_t j = 0; j < k.vals.size(); j++) {
                if (j) o += ',';
                if (k.vals[j].q) { o += '"'; o += k.vals[j].s; o += '"'; }
                else o += k.vals[j].s;
            }
        }
        o += "\r\n";
    }
    for (const Sec* c : s->secs) {
        o += tab;
        o += '[';
        o += c->name;
        o += "]\r\n";
        o += tab;
        o += "{\r\n";
        emit(o, c, depth + 1);
        o += tab;
        o += "}\r\n";
    }
}

std::string serialize(Doc* d) {
    std::string o;
    emit(o, d->root, 0);
    return o;
}

}
