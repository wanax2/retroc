// dosemu.h - a small DOS machine (CPU, memory, BIOS and DOS services) for the IDE's debugger
#pragma once
#include "cpu86.h"
#include <string>
#include <vector>
#include <deque>
#include <map>
#include <set>
#include <cstdio>

namespace emu {

class DosMachine {
public:
    DosMachine();
    ~DosMachine();
    std::vector<uint8_t> memory;
    Cpu cpu;

    // ---- configuration
    std::string hostDir;            // the directory DOS sees as the root of drive C:
    std::string dosDir;             // current directory below hostDir (DOS separators)
    bool batch = false;             // batch mode (tests): keyboard and console input from stdinData, output echoed
    std::string stdinData;
    std::string output;             // everything written to the console (batch mode)
    bool echoOutput = false;        // batch mode: also write console output to the host stdout

    // ---- program
    bool load(const std::string& exePath, const std::vector<std::string>& args, std::string* err);
    uint16_t pspSeg = 0, loadSeg = 0;   // load segment: what .RDB segments are relative to
    bool isCom = false;
    bool exited = false;
    int exitCode = 0;

    enum Result { R_LIMIT, R_BREAK, R_EXIT, R_WAITKEY, R_ERROR };
    // Run until a breakpoint (linear address, checked before each instruction except the first),
    // exit, a blocking keyboard read, or maxInstr instructions.
    Result run(uint64_t maxInstr, const std::set<uint32_t>* breaks);
    std::string errorText;

    // ---- keyboard
    std::deque<uint16_t> keys;      // BIOS key codes: scan << 8 | ascii
    bool waitingForKey = false;
    void pushKey(uint16_t k) { keys.push_back(k); }
    bool ctrlBreak = false;

    // ---- screen (text mode at B800:0000)
    int videoMode = 3;
    int cols() const { return 80; }
    int rows() const { return memory[0x484] + 1; }
    int cursorRow() const { return memory[0x451]; }
    int cursorCol() const { return memory[0x450]; }
    bool graphicsMode() const { return videoMode != 3 && videoMode != 2 && videoMode != 7 && videoMode != 0 && videoMode != 1; }
    uint32_t videoBase() const { return videoMode == 7 ? 0xB0000 : 0xB8000; }
    uint64_t screenVersion = 0;     // bumped whenever the text screen may have changed

private:
    struct Handle { FILE* f = nullptr; int dev = 0; std::string path; };   // dev: 1 con-in 2 con-out 3 aux 4 prn 5 nul
    std::map<int, Handle> handles;
    struct Block { uint16_t seg, paras, owner; };
    std::vector<Block> blocks;
    uint16_t memStart = 0;
    struct FindState { std::vector<std::string> names; std::vector<std::string> paths; size_t next = 0; int attr = 0; };
    std::map<uint32_t, FindState> finds;
    uint16_t dtaSeg = 0, dtaOff = 0x80;
    uint64_t lastTickInstr = 0;
    uint32_t tickBase = 0;
    long long startMs = 0;
    std::string lineBuffer;         // cooked console input waiting to be read
    bool lineReady = false;
    std::map<std::string, long long> pendingTimes;

    void trap(int n);
    void int10();
    void int16();
    void int21();
    void setCF(bool on) { cpu.setFlag(F_CF, on); }
    void ok(int ax = -1) { if (ax >= 0) cpu.r[AX] = (uint16_t)ax; setCF(false); }
    void fail(int err) { cpu.r[AX] = (uint16_t)err; setCF(true); }
    uint8_t ah() const { return (uint8_t)(cpu.r[AX] >> 8); }
    uint8_t al() const { return (uint8_t)cpu.r[AX]; }
    std::string readAsciiz(uint16_t seg, uint16_t off);
    std::string hostPath(const std::string& dosPath);
    void consoleOut(const std::string& s);
    void ttyChar(uint8_t c, int attr = -1);
    void scroll(int top, int left, int bottom, int right, int lines, uint8_t attr, bool up);
    void setCursor(int row, int col) { memory[0x451] = (uint8_t)row; memory[0x450] = (uint8_t)col; }
    bool getKey(uint16_t* k, bool remove);   // false: none available (batch: input exhausted)
    bool blockForKey();                       // rewind the trap and stop until a key arrives
    void writeMcbs();
    int memAlloc(uint16_t paras, uint16_t* largest);
    bool memResize(uint16_t seg, uint16_t paras, uint16_t* maxp);
    bool memFree(uint16_t seg);
    uint16_t freeAfter(uint16_t seg);
    void updateTicks();
    bool findNext(uint32_t dta);
    int allocHandle();
};


} // namespace emu
