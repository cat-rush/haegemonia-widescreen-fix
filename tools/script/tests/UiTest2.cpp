#include <windows.h>
#include <cstdio>
#include <cstring>
#include <string>
#include <fstream>
#include <sstream>

int wmain(int argc, wchar_t** argv) {
    if (argc < 3) { printf("usage: UiTest2 <editor.exe> <test.scp>\n"); return 1; }
    SetEnvironmentVariableW(L"SCPED_UITEST", L"1");
    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi = {};
    wchar_t cmd[1024];
    swprintf_s(cmd, L"\"%ls\" \"%ls\"", argv[1], argv[2]);
    if (!CreateProcessW(argv[1], cmd, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        printf("spawn failed\n");
        return 1;
    }
    WaitForSingleObject(pi.hProcess, 30000);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);

    std::ifstream f("scped_uitest.txt");
    std::stringstream ss;
    ss << f.rdbuf();
    std::string out = ss.str();
    printf("%s", out.c_str());
    if (out.find("RESULT: PASS") != std::string::npos && out.find("FAIL") == std::string::npos) {
        printf("ALL OK\n");
        return 0;
    }
    printf("FAILURES\n");
    return 1;
}
