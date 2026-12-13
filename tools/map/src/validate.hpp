#pragma once
#include <string>
#include <vector>
#include "model.hpp"

namespace hmap {

struct Issue {
    bool error;
    std::string msg;
};

std::vector<Issue> validate(Doc* d);
bool isKnownBase(const std::string& b);
const std::vector<std::string>& knownBases();

}
