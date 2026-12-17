#include "model.hpp"
#include "validate.hpp"
#include <algorithm>
#include <cstdio>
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

static std::string normalizeEol(std::string s) {
    s.erase(std::remove(s.begin(), s.end(), '\r'), s.end());
    return s;
}

int main(int argc, char** argv) {
    if (argc < 2) { printf("usage: maptest <level.inf>...\n"); return 1; }
    int fails = 0;
    for (int i = 1; i < argc; i++) {
        std::string raw = readAll(argv[i]);
        if (raw.empty()) { printf("FAIL %s: cannot read\n", argv[i]); fails++; continue; }
        Doc* d;
        try {
            d = parse(raw);
        } catch (std::exception& e) {
            printf("FAIL %s: parse error: %s\n", argv[i], e.what());
            fails++;
            continue;
        }
        std::string canon = serialize(d);
        std::string orig = normalizeEol(raw);
        std::string can = normalizeEol(canon);
        if (can == orig) printf("ok   %s: canonical == original (%zu bytes)\n", argv[i], raw.size());
        else {
            printf("DIFF %s: canonical %zu vs original %zu bytes\n", argv[i], can.size(), orig.size());
            size_t m = can.size() < orig.size() ? can.size() : orig.size();
            size_t at = 0;
            while (at < m && can[at] == orig[at]) at++;
            printf("     first diff at byte %zu: orig=%02x canon=%02x\n", at,
                (unsigned char)(at < orig.size() ? orig[at] : 0), (unsigned char)(at < can.size() ? can[at] : 0));
            fails++;
        }
        std::vector<Issue> issues = validate(d);
        int errs = 0;
        for (auto& is : issues) {
            printf("     %s%s\n", is.error ? "[ERROR] " : "[warn]  ", is.msg.c_str());
            if (is.error) errs++;
        }
        if (errs) { printf("     -> %d errors\n", errs); fails++; }
        delete d;
    }
    printf(fails ? "FAILURES: %d\n" : "ALL OK\n", fails);
    return fails;
}
