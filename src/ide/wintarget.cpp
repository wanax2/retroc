// wintarget.cpp - debugging Windows x64 programs with the Win32 debug API
#ifdef _WIN32
#include "debugger.h"          // before windows.h, which defines "far" and "near" as macros
#include <map>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace dbg {

namespace {

std::wstring widen(const std::string& s) {
    if (s.empty()) return std::wstring();
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n);
    return w;
}

BOOL WINAPI ideCtrlHandler(DWORD type) {
    // Ctrl+C / Ctrl+Break while a program runs belong to the program (and the debugger): the IDE stays
    return type == CTRL_C_EVENT || type == CTRL_BREAK_EVENT;
}

class WinTarget : public Target {
public:
    PROCESS_INFORMATION pi{};
    std::map<DWORD, HANDLE> threads;
    DWORD curTid = 0;
    uint64_t base = 0;
    bool haveEvent = false;           // a debug event waits for ContinueDebugEvent
    DWORD contStatus = DBG_CONTINUE;
    bool exited = false, failed = false;
    int code = 0;
    std::string err;
    bool sawLoaderBreak = false;
    std::map<uint64_t, uint8_t> installed;

    ~WinTarget() override { kill(); }

    bool start(const std::string& exe, const std::string& args, const std::string& dir, std::string* e) override {
        static bool handler = false;
        if (!handler) { SetConsoleCtrlHandler(ideCtrlHandler, TRUE); handler = true; }
        STARTUPINFOW si{};
        si.cb = sizeof si;
        std::wstring cl = L"\"" + widen(exe) + L"\"" + (args.empty() ? L"" : L" " + widen(args));
        std::wstring wd = widen(dir);
        if (!CreateProcessW(nullptr, &cl[0], nullptr, nullptr, FALSE, DEBUG_ONLY_THIS_PROCESS, nullptr,
                            dir.empty() ? nullptr : wd.c_str(), &si, &pi)) {
            *e = "Unable to start " + exe;
            return false;
        }
        // run to the loader's breakpoint: the image is mapped and its base known
        for (;;) {
            DEBUG_EVENT ev;
            if (!WaitForDebugEvent(&ev, 10000)) { *e = "The program did not start"; kill(); return false; }
            haveEvent = true;
            contStatus = DBG_CONTINUE;
            curTid = ev.dwThreadId;
            if (ev.dwDebugEventCode == CREATE_PROCESS_DEBUG_EVENT) {
                base = (uint64_t)ev.u.CreateProcessInfo.lpBaseOfImage;
                threads[ev.dwThreadId] = ev.u.CreateProcessInfo.hThread;
                if (ev.u.CreateProcessInfo.hFile) CloseHandle(ev.u.CreateProcessInfo.hFile);
            } else if (ev.dwDebugEventCode == CREATE_THREAD_DEBUG_EVENT) {
                threads[ev.dwThreadId] = ev.u.CreateThread.hThread;
            } else if (ev.dwDebugEventCode == LOAD_DLL_DEBUG_EVENT) {
                if (ev.u.LoadDll.hFile) CloseHandle(ev.u.LoadDll.hFile);
            } else if (ev.dwDebugEventCode == EXCEPTION_DEBUG_EVENT &&
                       ev.u.Exception.ExceptionRecord.ExceptionCode == EXCEPTION_BREAKPOINT) {
                sawLoaderBreak = true;
                return true;    // stopped in the loader; the session runs to main from here
            } else if (ev.dwDebugEventCode == EXIT_PROCESS_DEBUG_EVENT) {
                *e = "The program ended while starting";
                exited = true;
                return false;
            }
            ContinueDebugEvent(ev.dwProcessId, ev.dwThreadId, contStatus);
            haveEvent = false;
        }
    }

    void kill() override {
        if (pi.hProcess) {
            if (!exited) {
                TerminateProcess(pi.hProcess, 1);
                if (haveEvent) ContinueDebugEvent(pi.dwProcessId, curTid, DBG_CONTINUE);
                // drain until the exit event so the process really goes away
                for (int i = 0; i < 200; i++) {
                    DEBUG_EVENT ev;
                    if (!WaitForDebugEvent(&ev, 50)) break;
                    if (ev.dwDebugEventCode == LOAD_DLL_DEBUG_EVENT && ev.u.LoadDll.hFile) CloseHandle(ev.u.LoadDll.hFile);
                    ContinueDebugEvent(ev.dwProcessId, ev.dwThreadId, DBG_CONTINUE);
                    if (ev.dwDebugEventCode == EXIT_PROCESS_DEBUG_EVENT) break;
                }
            }
            CloseHandle(pi.hProcess);
            CloseHandle(pi.hThread);
            pi = PROCESS_INFORMATION{};
        }
        haveEvent = false;
        exited = true;
    }

    bool is16() const override { return false; }
    int exitCode() const override { return code; }
    std::string error() const override { return err; }
    uint64_t imageBase() const override { return base; }

    HANDLE thread() { auto it = threads.find(curTid); return it == threads.end() ? pi.hThread : it->second; }
    bool ctx(CONTEXT* c) { memset(c, 0, sizeof *c); c->ContextFlags = CONTEXT_FULL; return GetThreadContext(thread(), c) != 0; }
    bool setCtx(CONTEXT* c) { return SetThreadContext(thread(), c) != 0; }

    void install(const std::set<uint64_t>& bps, uint64_t skip) {
        for (auto a : bps) {
            if (a == skip || installed.count(a)) continue;
            uint8_t orig;
            SIZE_T n;
            if (!ReadProcessMemory(pi.hProcess, (LPCVOID)a, &orig, 1, &n)) continue;
            uint8_t cc = 0xCC;
            if (WriteProcessMemory(pi.hProcess, (LPVOID)a, &cc, 1, &n)) installed[a] = orig;
        }
        FlushInstructionCache(pi.hProcess, nullptr, 0);
    }
    void uninstall() {
        SIZE_T n;
        for (auto& b : installed) WriteProcessMemory(pi.hProcess, (LPVOID)b.first, &b.second, 1, &n);
        installed.clear();
        FlushInstructionCache(pi.hProcess, nullptr, 0);
    }

    void cont() {
        if (haveEvent) { ContinueDebugEvent(pi.dwProcessId, curTid, contStatus); haveEvent = false; }
        contStatus = DBG_CONTINUE;
    }

    // wait for the next interesting event; stepping: a single-step trap is a stop
    Result wait(int ms, bool stepping) {
        for (;;) {
            DEBUG_EVENT ev;
            if (!WaitForDebugEvent(&ev, ms < 0 ? INFINITE : (DWORD)ms)) return RUNNING;
            haveEvent = true;
            contStatus = DBG_CONTINUE;
            curTid = ev.dwThreadId;
            switch (ev.dwDebugEventCode) {
            case CREATE_THREAD_DEBUG_EVENT: threads[ev.dwThreadId] = ev.u.CreateThread.hThread; break;
            case EXIT_THREAD_DEBUG_EVENT: threads.erase(ev.dwThreadId); break;
            case LOAD_DLL_DEBUG_EVENT: if (ev.u.LoadDll.hFile) CloseHandle(ev.u.LoadDll.hFile); break;
            case EXIT_PROCESS_DEBUG_EVENT:
                code = (int)ev.u.ExitProcess.dwExitCode;
                exited = true;
                ContinueDebugEvent(ev.dwProcessId, ev.dwThreadId, DBG_CONTINUE);
                haveEvent = false;
                return EXITED;
            case EXCEPTION_DEBUG_EVENT: {
                const EXCEPTION_RECORD& er = ev.u.Exception.ExceptionRecord;
                uint64_t at = (uint64_t)er.ExceptionAddress;
                if (er.ExceptionCode == EXCEPTION_BREAKPOINT || er.ExceptionCode == 0x4000001F /* WOW64 */) {
                    if (installed.count(at)) {
                        CONTEXT c;
                        if (ctx(&c)) { c.Rip = at; setCtx(&c); }
                        uninstall();
                        return STOPPED;
                    }
                    break;      // the loader's breakpoint or an INT 3 in the program: go on
                }
                if (er.ExceptionCode == EXCEPTION_SINGLE_STEP) {
                    if (stepping) { uninstall(); return STOPPED; }
                    break;
                }
                if (er.ExceptionCode == DBG_CONTROL_BREAK) { uninstall(); return INTERRUPT; }
                if (ev.u.Exception.dwFirstChance) { contStatus = DBG_EXCEPTION_NOT_HANDLED; break; }
                char b[160];
                const char* what = er.ExceptionCode == EXCEPTION_ACCESS_VIOLATION ? "Access violation" :
                                   er.ExceptionCode == EXCEPTION_INT_DIVIDE_BY_ZERO ? "Integer division by zero" :
                                   er.ExceptionCode == EXCEPTION_STACK_OVERFLOW ? "Stack overflow" :
                                   er.ExceptionCode == EXCEPTION_ILLEGAL_INSTRUCTION ? "Illegal instruction" : "Exception";
                snprintf(b, sizeof b, "%s (%08lX) at address %llX", what, (unsigned long)er.ExceptionCode, (unsigned long long)at);
                err = b;
                uninstall();
                failed = true;
                return FAILED;
            }
            default: break;
            }
            ContinueDebugEvent(ev.dwProcessId, ev.dwThreadId, contStatus);
            haveEvent = false;
            contStatus = DBG_CONTINUE;
        }
    }

    Result stepInstr() override {
        if (exited) return EXITED;
        CONTEXT c;
        if (!ctx(&c)) { err = "Can't read the thread context"; return FAILED; }
        c.EFlags |= 0x100;
        setCtx(&c);
        cont();
        Result r = wait(-1, true);
        if (r == STOPPED) { CONTEXT d; if (ctx(&d)) { d.EFlags &= ~0x100; setCtx(&d); } }
        return r;
    }

    bool stepping = false;     // resume() is in its first-instruction step
    Result resume(const std::set<uint64_t>& bps, int ms) override {
        if (exited) return EXITED;
        if (haveEvent) {
            CONTEXT c;
            uint64_t pc = ctx(&c) ? c.Rip : 0;
            if (bps.count(pc)) {
                // step off the breakpoint before arming it
                Result r = stepInstr();
                if (r != STOPPED) return r;
                CONTEXT d;
                if (ctx(&d) && bps.count(d.Rip)) return STOPPED;
            }
            CONTEXT d;
            install(bps, ctx(&d) ? d.Rip : 0);
            cont();
        }
        return wait(ms, false);
    }

    Frame frame() override {
        Frame f;
        CONTEXT c;
        if (ctx(&c)) { f.pc = c.Rip; f.fp = c.Rbp; }
        return f;
    }
    bool callerOf(const Frame& f, bool, Frame* out) override {
        if (!f.fp) return false;
        uint64_t v[2];
        if (!read(f.fp, v, 16)) return false;
        if (v[0] <= f.fp) return false;
        out->fp = v[0];
        out->pc = v[1];
        return true;
    }
    uint64_t varAddr(const Frame& f, int off) override { return f.fp + (int64_t)off; }
    uint64_t stackTop() override { CONTEXT c; return ctx(&c) ? c.Rsp : 0; }
    uint64_t returnAddrAt(uint64_t sp, bool) override { uint64_t v = 0; read(sp, &v, 8); return v; }
    uint64_t nearData(uint64_t off) override { return off; }
    bool read(uint64_t a, void* buf, size_t n) override {
        SIZE_T got = 0;
        if (!ReadProcessMemory(pi.hProcess, (LPCVOID)a, buf, n, &got) || got != n) { memset(buf, 0, n); return false; }
        return true;
    }
    bool write(uint64_t a, const void* buf, size_t n) override {
        SIZE_T put = 0;
        bool ok = WriteProcessMemory(pi.hProcess, (LPVOID)a, buf, n, &put) && put == n;
        FlushInstructionCache(pi.hProcess, nullptr, 0);
        return ok;
    }
    uint64_t* regPtr(CONTEXT& c, const std::string& u, int* size) {
        static const char* q[] = {"RAX", "RCX", "RDX", "RBX", "RSP", "RBP", "RSI", "RDI", "R8", "R9", "R10", "R11", "R12", "R13", "R14", "R15", "RIP"};
        DWORD64* p[] = {&c.Rax, &c.Rcx, &c.Rdx, &c.Rbx, &c.Rsp, &c.Rbp, &c.Rsi, &c.Rdi, &c.R8, &c.R9, &c.R10, &c.R11, &c.R12, &c.R13, &c.R14, &c.R15, &c.Rip};
        for (int i = 0; i < 17; i++) if (u == q[i]) { *size = 8; return (uint64_t*)p[i]; }
        // EAX / _AX style names give the lower part
        static const char* e[] = {"EAX", "ECX", "EDX", "EBX", "ESP", "EBP", "ESI", "EDI"};
        for (int i = 0; i < 8; i++) if (u == e[i]) { *size = 4; return (uint64_t*)p[i]; }
        static const char* w[] = {"AX", "CX", "DX", "BX", "SP", "BP", "SI", "DI"};
        for (int i = 0; i < 8; i++) if (u == w[i]) { *size = 2; return (uint64_t*)p[i]; }
        return nullptr;
    }
    bool reg(const std::string& n, uint64_t* v, int* size) override {
        std::string u;
        for (char ch : n) u += (char)toupper((unsigned char)ch);
        if (!u.empty() && u[0] == '_') u = u.substr(1);
        CONTEXT c;
        if (!ctx(&c)) return false;
        if (u == "EFLAGS" || u == "FLAGS") { *v = c.EFlags; *size = 4; return true; }
        uint64_t* p = regPtr(c, u, size);
        if (!p) return false;
        *v = *size == 8 ? *p : *size == 4 ? (*p & 0xFFFFFFFF) : (*p & 0xFFFF);
        return true;
    }
    bool setReg(const std::string& n, uint64_t v) override {
        std::string u;
        for (char ch : n) u += (char)toupper((unsigned char)ch);
        if (!u.empty() && u[0] == '_') u = u.substr(1);
        CONTEXT c;
        if (!ctx(&c)) return false;
        int size;
        uint64_t* p = regPtr(c, u, &size);
        if (!p) return false;
        if (size == 8) *p = v;
        else if (size == 4) *p = (uint32_t)v;
        else *p = (*p & ~0xFFFFULL) | (v & 0xFFFF);
        return setCtx(&c);
    }
    std::vector<std::pair<std::string, std::string>> registers() override {
        std::vector<std::pair<std::string, std::string>> r;
        CONTEXT c;
        if (!ctx(&c)) return r;
        const char* n[] = {"RAX", "RBX", "RCX", "RDX", "RSI", "RDI", "RBP", "RSP", "R8", "R9", "R10", "R11", "R12", "R13", "R14", "R15", "RIP"};
        DWORD64 v[] = {c.Rax, c.Rbx, c.Rcx, c.Rdx, c.Rsi, c.Rdi, c.Rbp, c.Rsp, c.R8, c.R9, c.R10, c.R11, c.R12, c.R13, c.R14, c.R15, c.Rip};
        char b[24];
        for (int i = 0; i < 17; i++) { snprintf(b, sizeof b, "%llX", (unsigned long long)v[i]); r.push_back({n[i], b}); }
        DWORD f = c.EFlags;
        r.push_back({"c", f & 1 ? "1" : "0"}); r.push_back({"z", f & 0x40 ? "1" : "0"}); r.push_back({"s", f & 0x80 ? "1" : "0"});
        r.push_back({"o", f & 0x800 ? "1" : "0"});
        return r;
    }
};

} // namespace

Target* createWinTarget() { return new WinTarget(); }

} // namespace dbg
#endif
