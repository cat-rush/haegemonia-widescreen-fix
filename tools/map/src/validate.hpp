#pragma once
#include <string>
#include <vector>
#include "model.hpp"

namespace hmap {

struct Issue {
    bool error;
    std::string msg;
    Sec* target = nullptr; // belongs to the validated document; discard before editing
    std::string field;
};

std::vector<Issue> validate(Doc* d);
bool isKnownBase(const std::string& b);
std::string canonicalBase(const std::string& b);
const std::vector<std::string>& knownBases();

}
