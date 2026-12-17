#include "model.hpp"
#include <algorithm>
#include <memory>
#include <stdexcept>

namespace hmap {

std::string lower(const std::string& s) {
    std::string out = s;
    for (char& c : out) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    return out;
}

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
    k->original.clear();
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
    const auto id = lower(n);
    for (Sec* c : secs) if (lower(c->name) == id) return c;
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
    n->order = order;
    n->leading = leading;
    n->beforeBrace = beforeBrace;
    n->trailing = trailing;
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
    // Don't let the game's numeric tokenizer split identifiers like 7th_Sun.
    if ((s[0]>='0' && s[0]<='9') || s[0]=='.' || s[0]=='-') return true;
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
    if (lower(root->name) == lower(id)) return root;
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
    size_t order = 0;
    for (;;) {
        const size_t start = p.i;
        p.skipWS();
        while (!p.eof() && p.cur() == '#') {
            while (!p.eof() && p.cur() != '\n') p.i++;
            p.skipWS();
        }
        std::string leading = p.t.substr(start, p.i - start);
        if (p.eof()) {
            if (!allowEof) p.fail("missing '}'");
            s->trailing = std::move(leading);
            return;
        }
        char c = p.cur();
        if (c == '}') {
            if (allowEof) p.fail("unexpected '}'");
            s->trailing = std::move(leading);
            return;
        }
        if (c == '[') {
            p.i++;
            size_t ns = p.i;
            while (!p.eof() && p.cur() != ']' && p.cur() != '\n') p.i++;
            if (p.eof() || p.cur() != ']') p.fail("unterminated section name");
            std::string nm = p.t.substr(ns, p.i - ns);
            p.i++;
            Sec* sub = parseSec(p, nm, s);
            sub->leading = std::move(leading);
            sub->order = ++order;
            s->secs.push_back(sub);
        } else {
            const size_t keyStart = p.i;
            std::string kn = p.ident();
            trim(kn);
            if (kn.empty()) p.fail("expected key or section");
            p.skipSp();
            Key k;
            k.name = kn;
            if (!p.eof() && p.cur() == '=') {
                p.i++;
                for (;;) {
                    p.skipSp();
                    if (p.eof()) break;
                    char c2 = p.cur();
                    if (c2 == '#') p.fail("quote the '#' value for " + kn);
                    if (c2 == '"') {
                        p.i++;
                        size_t vs = p.i;
                        while (!p.eof() && p.cur() != '"' && p.cur() != '\n') p.i++;
                        if (p.eof() || p.cur() != '"') p.fail("unterminated string");
                        k.vals.push_back(Val(p.t.substr(vs, p.i - vs), true));
                        p.i++;
                    } else {
                        std::string v = p.ident();
                        if (!p.eof() && p.cur() == '#') p.fail("quote the '#' value for " + kn);
                        trim(v);
                        if (v.empty()) break;
                        k.vals.push_back(Val(v, false));
                    }
                    p.skipSp();
                    if (!p.eof() && p.cur() == ',') { p.i++; continue; }
                    break;
                }
            }
            k.order = ++order;
            k.leading = std::move(leading);
            k.original = p.t.substr(keyStart, p.i - keyStart);
            s->keys.push_back(std::move(k));
        }
    }
}

static Sec* parseSec(P& p, const std::string& name, Sec* parent) {
    size_t start = p.i;
    p.skipWS();
    if (p.eof() || p.cur() != '{') p.fail("expected '{' after section name");
    auto s = std::make_unique<Sec>(name);
    s->beforeBrace = p.t.substr(start, p.i - start);
    p.i++;
    s->parent = parent;
    parseBlock(p, s.get(), false);
    p.i++;
    return s.release();
}

Doc* parse(const std::string& text) {
    auto d = std::make_unique<Doc>();
    d->raw = text;
    P p(text);
    parseBlock(p, d->root, true);
    return d.release();
}

static void emit(std::string& o, const Sec* s, int depth) {
    std::string tab(depth, '\t');
    auto prefix = [&](size_t order, const std::string& leading) {
        if (order) o += leading;
        else if (!o.empty()) o += "\r\n" + tab;
    };
    // Merge keys and sections in source order. New keys precede child sections.
    size_t i = 0, j = 0;
    while (i < s->keys.size() || j < s->secs.size()) {
        if (j < s->secs.size() && (i == s->keys.size() ||
            (s->secs[j]->order && s->secs[j]->order < s->keys[i].order))) {
            const Sec* c = s->secs[j++];
            prefix(c->order, c->leading);
            o += '[' + c->name + ']';
            o += c->order ? c->beforeBrace : "\r\n" + tab;
            o += '{';
            emit(o, c, depth + 1);
            o += '}';
            continue;
        }
        const Key& k = s->keys[i++];
        prefix(k.order, k.leading);
        if (!k.original.empty()) { o += k.original; continue; }
        o += k.name;
        if (!k.vals.empty()) {
            o += '=';
            for (size_t j = 0; j < k.vals.size(); j++) {
                if (j) o += ',';
                if (k.vals[j].q) { o += '"'; o += k.vals[j].s; o += '"'; }
                else o += k.vals[j].s;
            }
        }
    }
    if (!s->trailing.empty()) o += s->trailing;
    else if (!s->order) o += "\r\n" + std::string(depth ? depth - 1 : 0, '\t');
}

std::string serialize(Doc* d) {
    std::string o;
    emit(o, d->root, 0);
    return o;
}

}
