#include "model.hpp"
#include <cstdio>
#include <map>
#include <set>
#include <string>
#include <fstream>
#include <sstream>

using namespace hmap;

static std::string readAll(const char* p) {
    std::ifstream f(p, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

int main(int argc, char** argv) {
    std::map<std::string, std::set<std::string>> entKeys, empKeys, sysKeys;
    for (int i = 1; i < argc; i++) {
        std::string text = readAll(argv[i]);
        if (text.size() < 4) continue;
        unsigned char b0 = (unsigned char)text[0], b1 = (unsigned char)text[1], b2 = (unsigned char)text[2], b3 = (unsigned char)text[3];
        if (b0 == 0xAD && b1 == 0xA5 && b2 == 0xFF && b3 == 0xFF) continue;
        Doc* d = parse(text);
        Sec* ss = d->root->sub("Solar systems");
        if (ss) {
            for (Sec* sys : ss->secs) {
                for (const Key& k : sys->keys) sysKeys[sys->name == "HyperSpace" ? "HyperSpace" : "system"].insert(k.name);
                Sec* ents = sys->sub("Entities");
                if (!ents) continue;
                for (Sec* e : ents->secs) {
                    std::string b = e->val("Base");
                    for (const Key& k : e->keys) entKeys[b].insert(k.name);
                }
            }
        }
        Sec* em = d->root->sub("Empires");
        if (em) {
            for (Sec* e : em->secs) {
                std::string id = e->name;
                for (const Key& k : e->keys) empKeys[id].insert(k.name);
                for (Sec* sub : e->secs) {
                    for (const Key& k : sub->keys) empKeys[id].insert(sub->name + "." + k.name);
                }
            }
        }
        delete d;
    }
    printf("== entity keys per Base ==\n");
    for (auto& p : entKeys) {
        printf("%s:", p.first.c_str());
        for (auto& k : p.second) printf(" %s", k.c_str());
        printf("\n");
    }
    printf("== empire keys ==\n");
    for (auto& p : empKeys) {
        printf("%s:", p.first.c_str());
        for (auto& k : p.second) printf(" %s", k.c_str());
        printf("\n");
    }
    printf("== system keys ==\n");
    for (auto& p : sysKeys) {
        printf("%s:", p.first.c_str());
        for (auto& k : p.second) printf(" %s", k.c_str());
        printf("\n");
    }
    return 0;
}
