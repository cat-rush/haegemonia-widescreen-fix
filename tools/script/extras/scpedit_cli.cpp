/* scpedit_cli.cpp - edit counterE5M5.scp the way the scpeditor does:
   uses the editor's own model.cpp + inflate.cpp (parseXml/serializeXml/
   compressScp). Changes the %Minutes / %Hours GetValue2Difficulty
   values, saves packed. This exercises the FIXED save path
   (NUL-sanitizing serializer + adler32 packer). */
#include "model.hpp"
#include "inflate.hpp"
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>

static bool isVariableNode(scp::Node* n, const std::string& var) {
    if (n->tag != "Parameter") return false;
    if (n->text != "Variable") return false;
    std::string v = n->attr("Value");
    /* the variable name is stored quoted in the Value attribute */
    if (v.size() >= 2 && v.front() == '"' && v.back() == '"') v = v.substr(1, v.size() - 2);
    return v == var;
}

static bool setCommandValue(scp::Node* root, const std::string& var, const std::string& newValue) {
    for (scp::Node* c1 : root->children) {
        if (c1->tag != "Commands") continue;
        for (scp::Node* cmd : c1->children) {
            if (cmd->tag != "Command" || cmd->text != "Set") continue;
            scp::Node* params = nullptr;
            for (scp::Node* p : cmd->children)
                if (p->tag == "Parameters") { params = p; break; }
            if (!params) continue;
            scp::Node* varNode = nullptr;
            for (scp::Node* p : params->children)
                if (isVariableNode(p, var)) { varNode = p; break; }
            if (!varNode) continue;
            scp::Node* valNode = nullptr;
            for (scp::Node* p : params->children)
                if (p->tag == "Parameter" && p->text == "Value") { valNode = p; break; }
            if (!valNode) continue;
            valNode->setAttr("Value", newValue);
            return true;
        }
    }
    return false;
}

int main(int argc, char** argv) {
    if (argc != 5) {
        fprintf(stderr, "usage: scpedit_cli <in.scp> <out.scp> <minutes_expr> <hours_expr>\n");
        return 2;
    }
    try {
        std::string text = scp::loadScpFile(argv[1]);
        scp::Node* root = scp::parseXml(text);
        bool m = setCommandValue(root, "%Minutes", argv[3]);
        bool h = setCommandValue(root, "%Hours", argv[4]);
        if (!m || !h) {
            fprintf(stderr, "target variables not found (minutes=%d hours=%d)\n", m, h);
            delete root;
            return 3;
        }
        std::string out = scp::serializeXml(root);
        scp::saveScpFile(argv[2], out, true);
        printf("edited + packed ok (minutes=%s hours=%s)\n", argv[3], argv[4]);
        /* self-check: unpack the result and scan for NULs + values */
        std::ifstream f(argv[2], std::ios::binary);
        std::stringstream ss;
        ss << f.rdbuf();
        std::string packed = ss.str();
        std::string back = scp::decompressScp((const uint8_t*)packed.data(), packed.size());
        size_t nuls = 0;
        for (char c : back) if (c == 0) nuls++;
        printf("roundtrip: %zu bytes, NULs: %zu (must be 0)\n", back.size(), nuls);
        delete root;
        return nuls == 0 ? 0 : 4;
    } catch (std::exception& e) {
        fprintf(stderr, "FAIL: %s\n", e.what());
        return 1;
    }
}
