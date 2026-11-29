// main.cpp - RetroC IDE entry point
#include "ide.h"
#include "dosemu.h"
#include <cstring>
#include <filesystem>

// rcide --dosrun PROG.EXE [args] [--stdin FILE] [--max N]: run a DOS program in the built-in machine
// (the debugger's emulator) with console output on stdout.  Used to test the emulator.
static int dosrun(int argc, char** argv) {
    std::string prog, stdinData;
    std::vector<std::string> args;
    unsigned long long maxInstr = 2000000000ULL;
    for (int i = 2; i < argc; i++) {
        std::string a = argv[i];
        if (a == "--stdin" && i + 1 < argc) {
            FILE* f = fopen(argv[++i], "rb");
            if (f) { char b[4096]; size_t n; while ((n = fread(b, 1, sizeof b, f)) > 0) stdinData.append(b, n); fclose(f); }
        } else if (a == "--max" && i + 1 < argc) maxInstr = strtoull(argv[++i], nullptr, 10);
        else if (prog.empty()) prog = a;
        else args.push_back(a);
    }
    if (prog.empty()) { fprintf(stderr, "usage: rcide --dosrun PROG.EXE [args] [--stdin FILE]\n"); return 2; }
    emu::DosMachine m;
    m.batch = true;
    m.echoOutput = true;
    m.stdinData = stdinData;
    m.hostDir = std::filesystem::current_path().string();
    std::string err;
    if (!m.load(prog, args, &err)) { fprintf(stderr, "%s\n", err.c_str()); return 2; }
    auto r = m.run(maxInstr, nullptr);
    fflush(stdout);
    if (r == emu::DosMachine::R_EXIT) return m.exitCode;
    if (r == emu::DosMachine::R_LIMIT) { fprintf(stderr, "dosrun: instruction limit reached\n"); return 254; }
    fprintf(stderr, "dosrun: %s\n", m.errorText.c_str());
    return 255;
}

int main(int argc, char** argv) {
    if (argc > 1 && !strcmp(argv[1], "--dosrun")) return dosrun(argc, argv);
    ide::App app;
    app.init(argc, argv);
    app.run();
    return 0;
}
