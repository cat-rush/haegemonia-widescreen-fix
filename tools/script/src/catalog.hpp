#pragma once
#include <string>
#include <vector>

namespace scp {

struct CmdInfo {
    const char* name;
    const char* params;
    const char* help;
    enum Kind { Action, Structure, Expression } kind = Action;
};

struct CmdCat {
    const char* name;
    std::vector<CmdInfo> cmds;
};

const std::vector<CmdCat>& catalog();

}
