// debugger.h - source-level debugger: targets (DOS emulator, Windows process), stepping, expressions
#pragma once
#include "debuginfo.h"
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace emu { class DosMachine; }

namespace dbg {

struct Frame {
    uint64_t pc = 0;          // linear (DOS) / virtual (Windows) address of the next instruction
    uint64_t fp = 0;          // frame pointer value (BP or RBP)
    uint16_t cs = 0, ss = 0;  // DOS segments
    const FuncD* fn = nullptr;
};

class Target {
public:
    virtual ~Target() {}
    enum Result { RUNNING, STOPPED, EXITED, FAILED, WAITKEY, INTERRUPT };
    virtual bool start(const std::string& exe, const std::string& args, const std::string& dir, std::string* err) = 0;
    virtual void kill() = 0;
    virtual bool is16() const = 0;
    virtual int exitCode() const = 0;
    virtual std::string error() const = 0;
    virtual uint16_t loadSegment() const { return 0; }
    virtual uint64_t imageBase() const { return 0; }
    // execute one instruction
    virtual Result stepInstr() = 0;
    // run until a breakpoint, the end of the program or ms milliseconds (RUNNING)
    virtual Result resume(const std::set<uint64_t>& bps, int ms) = 0;
    virtual Frame frame() = 0;
    virtual bool callerOf(const Frame& f, bool farFn, Frame* out) = 0;
    virtual uint64_t varAddr(const Frame& f, int offset) = 0;
    virtual uint64_t stackTop() = 0;                     // linear address of [SP]
    virtual uint64_t returnAddrAt(uint64_t sp, bool far) = 0;   // code address stored at a stack slot
    virtual uint64_t nearData(uint64_t off) = 0;          // near data pointer -> linear (DS based)
    virtual uint64_t farPtr(uint16_t seg, uint16_t off) { return ((uint64_t)seg << 4) + off; }
    virtual bool read(uint64_t a, void* buf, size_t n) = 0;
    virtual bool write(uint64_t a, const void* buf, size_t n) = 0;
    virtual bool reg(const std::string& name, uint64_t* v, int* size) = 0;
    virtual bool setReg(const std::string& name, uint64_t v) = 0;
    virtual std::vector<std::pair<std::string, std::string>> registers() = 0;   // for the register window
    virtual emu::DosMachine* dos() { return nullptr; }
    virtual void showUserScreen(bool show) { (void)show; }
};

Target* createDosTarget();
#ifdef _WIN32
Target* createWinTarget();
#endif

// result of evaluating a watch / evaluate expression
struct Value {
    TypeD* type = nullptr;
    bool lvalue = false;
    uint64_t addr = 0;
    std::vector<uint8_t> bytes;     // contents (scalars, read on demand for aggregates)
    int bitOff = 0, bitWidth = -1;
    std::string reg;                // register lvalue (_AX ...)
    bool isFloatConst = false;
};

class Session {
public:
    Target* target = nullptr;
    DebugInfo info;
    bool running = false;            // a debuggee exists
    std::string exe;
    std::string lastError;
    int exitCode = 0;
    Frame cur;                       // where the program stopped
    std::set<uint64_t> breakAddrs;   // resolved breakpoints
    // UI hooks while the program runs: return false to interrupt (Ctrl+Break)
    std::function<bool()> idle;
    std::function<bool()> waitKey;   // the program waits for a key: return false to stop

    ~Session();
    bool start(const std::string& exePath, const std::string& args, bool win64, std::string* err);
    void stop();
    enum Outcome { STOPPED, EXITED, FAILED, INTERRUPTED };
    Outcome run(const std::set<uint64_t>& extraBps);
    Outcome stepLine(bool into);
    Outcome runToMain();
    bool sourcePos(std::string* file, int* line);          // of the current stop
    std::vector<Frame> callStack();

    // expressions
    bool evaluate(const std::string& expr, const Frame& f, Value* v, std::string* err);
    std::string format(const Value& v, int depth = 0, char fmt = 0, int repeat = 0);
    std::string evalText(const std::string& expr, const Frame& f);   // "value" or an error message
    bool assign(const std::string& expr, const std::string& newValue, const Frame& f, std::string* err);
    std::string frameText(const Frame& f);
    std::vector<std::pair<std::string, std::string>> fields(const Value& v);   // for the inspector

    // memory helpers
    bool readBytes(uint64_t a, void* b, size_t n) { return target && target->read(a, b, n); }
    int sizeOf(const TypeD* t) const { return info.typeSize(t); }
private:
    Outcome waitFor(Target::Result r);
    Outcome runUntil(const std::set<uint64_t>& bps);
    bool loadScalar(Value& v);
    friend struct ExprParser;
};

uint16_t biosKey(int key, int mods);   // IDE key event -> BIOS key code (scan << 8 | ascii)

} // namespace dbg
