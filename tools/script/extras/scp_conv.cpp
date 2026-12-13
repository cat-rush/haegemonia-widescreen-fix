#include "model.hpp"
#include "inflate.hpp"
#include <cstdio>
#include <string>

int main(int argc, char** argv) {
    if (argc != 4) {
        fprintf(stderr, "usage: scp_conv <pack|unpack> <in> <out>\n");
        return 2;
    }
    try {
        std::string cmd = argv[1];
        if (cmd == "unpack") {
            std::string t = scp::loadScpFile(argv[2]);
            scp::saveScpFile(argv[3], t, false);
            printf("unpacked %s -> %s (%zu bytes)\n", argv[2], argv[3], t.size());
        } else if (cmd == "pack") {
            std::string t = scp::loadScpFile(argv[2]);
            scp::saveScpFile(argv[3], t, true);
            printf("packed %s -> %s\n", argv[2], argv[3]);
        } else {
            fprintf(stderr, "unknown command\n");
            return 2;
        }
        return 0;
    } catch (std::exception& e) {
        fprintf(stderr, "FAIL: %s\n", e.what());
        return 1;
    }
}
