#pragma once
#include <string>
#include <vector>
#include <deque>

namespace hmap {

struct Val {
    std::string s;
    bool q;
    Val() : q(false) {}
    Val(const std::string& t, bool quoted) : s(t), q(quoted) {}
};

struct Key {
    std::string name;
    std::vector<Val> vals;
    size_t order = 0;
    std::string leading, original;
};

struct Sec {
    std::string name;
    std::deque<Key> keys;
    std::vector<Sec*> secs;
    Sec* parent = nullptr;
    bool dirty = false;
    // Original layout within the parent block. Order zero denotes a new item.
    size_t order = 0;
    std::string leading, beforeBrace, trailing;

    Sec() {}
    Sec(const std::string& n) : name(n) {}
    ~Sec() { for (Sec* c : secs) delete c; }

    Key* key(const std::string& n);
    const Key* key(const std::string& n) const;
    bool hasKey(const std::string& n) const { return key(n) != nullptr; }
    std::string val(const std::string& n, int i = 0) const;
    std::vector<std::string> vals(const std::string& n) const;
    void setVal(const std::string& n, const std::string& v);
    void setVals(const std::string& n, const std::vector<std::string>& vs);
    void delKey(const std::string& n);
    Sec* sub(const std::string& n);
    Sec* addSub(const std::string& n);
    Sec* clone() const;
    std::vector<int> path() const;
    Sec* at(const std::vector<int>& p);
};

struct Doc {
    std::string raw;
    Sec* root;
    Doc() : root(new Sec) {}
    ~Doc() { delete root; }
};

Doc* parse(const std::string& text);
std::string serialize(Doc* d);
bool needsQuote(const std::string& s);
std::string lower(const std::string& s);
std::vector<std::string> splitComma(const std::string& s);
std::string joinComma(const std::vector<std::string>& vs);
Sec* findByName(Sec* root, const std::string& id);
void markDirty(Sec* s);

}
