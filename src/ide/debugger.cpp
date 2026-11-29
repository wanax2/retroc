// debugger.cpp - stepping, call stacks, expressions and the DOS emulator target
#include "debugger.h"
#include "dosemu.h"
#include "tui.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>

namespace dbg {

// ================================================================== DOS target (built-in emulator)
namespace {

class DosTarget : public Target {
public:
    emu::DosMachine m;
    bool started = false;
    std::string err;

    bool start(const std::string& exe, const std::string& args, const std::string& dir, std::string* e) override {
        m.hostDir = dir;
        m.batch = false;
        std::vector<std::string> av;
        std::string cur;
        for (char c : args) { if (c == ' ') { if (!cur.empty()) av.push_back(cur); cur.clear(); } else cur += c; }
        if (!cur.empty()) av.push_back(cur);
        if (!m.load(exe, av, e)) return false;
        started = true;
        return true;
    }
    void kill() override { started = false; m.exited = true; }
    bool is16() const override { return true; }
    int exitCode() const override { return m.exitCode; }
    std::string error() const override { return err.empty() ? m.errorText : err; }
    uint16_t loadSegment() const override { return m.loadSeg; }
    Result conv(emu::DosMachine::Result r) {
        switch (r) {
        case emu::DosMachine::R_LIMIT: return RUNNING;
        case emu::DosMachine::R_BREAK: return STOPPED;
        case emu::DosMachine::R_EXIT: return EXITED;
        case emu::DosMachine::R_WAITKEY: return WAITKEY;
        default: return FAILED;
        }
    }
    Result stepInstr() override {
        auto r = m.run(1, nullptr);
        if (r == emu::DosMachine::R_LIMIT) return STOPPED;
        return conv(r);
    }
    Result resume(const std::set<uint64_t>& bps, int ms) override {
        std::set<uint32_t> b;
        for (auto a : bps) b.insert((uint32_t)a);
        auto t0 = std::chrono::steady_clock::now();
        bool first = true;
        for (;;) {
            // the instruction at the current address runs even if it has a breakpoint
            if (first) {
                first = false;
                auto r = m.run(1, nullptr);
                if (r != emu::DosMachine::R_LIMIT) return conv(r);
                if (b.count(emu::Cpu::lin(m.cpu.s[emu::CS], m.cpu.ip))) return STOPPED;
            }
            auto r = m.run(20000, &b);
            if (r != emu::DosMachine::R_LIMIT) return conv(r);
            auto el = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
            if (el >= ms) return RUNNING;
        }
    }
    Frame frame() override {
        Frame f;
        f.cs = m.cpu.s[emu::CS];
        f.ss = m.cpu.s[emu::SS];
        f.pc = emu::Cpu::lin(f.cs, m.cpu.ip);
        f.fp = m.cpu.r[emu::BP];
        return f;
    }
    bool callerOf(const Frame& f, bool farFn, Frame* out) override {
        uint16_t bp = (uint16_t)f.fp;
        if (!bp) return false;
        Frame c;
        c.ss = f.ss;
        c.fp = m.cpu.rw(f.ss, bp);
        uint16_t ip = m.cpu.rw(f.ss, (uint16_t)(bp + 2));
        c.cs = farFn ? m.cpu.rw(f.ss, (uint16_t)(bp + 4)) : f.cs;
        c.pc = emu::Cpu::lin(c.cs, ip);
        if (c.fp <= f.fp) return false;      // the chain must go up the stack
        *out = c;
        return true;
    }
    uint64_t varAddr(const Frame& f, int off) override { return emu::Cpu::lin(f.ss, (uint16_t)(f.fp + off)); }
    uint64_t stackTop() override { return emu::Cpu::lin(m.cpu.s[emu::SS], m.cpu.r[emu::SP]); }
    uint64_t returnAddrAt(uint64_t sp, bool far) override {
        uint16_t ip = (uint16_t)(m.memory[sp & 0xFFFFF] | (m.memory[(sp + 1) & 0xFFFFF] << 8));
        uint16_t cs = far ? (uint16_t)(m.memory[(sp + 2) & 0xFFFFF] | (m.memory[(sp + 3) & 0xFFFFF] << 8)) : m.cpu.s[emu::CS];
        return emu::Cpu::lin(cs, ip);
    }
    uint64_t nearData(uint64_t off) override { return emu::Cpu::lin(m.cpu.s[emu::DS], (uint16_t)off); }
    bool read(uint64_t a, void* buf, size_t n) override {
        uint8_t* b = (uint8_t*)buf;
        for (size_t i = 0; i < n; i++) b[i] = m.memory[(a + i) & 0xFFFFF];
        return true;
    }
    bool write(uint64_t a, const void* buf, size_t n) override {
        const uint8_t* b = (const uint8_t*)buf;
        for (size_t i = 0; i < n; i++) { uint32_t x = (uint32_t)((a + i) & 0xFFFFF); if (x < 0xF0000) m.memory[x] = b[i]; }
        m.screenVersion++;
        return true;
    }
    bool reg(const std::string& n, uint64_t* v, int* size) override {
        static const char* r16[] = {"AX", "CX", "DX", "BX", "SP", "BP", "SI", "DI"};
        static const char* r8[] = {"AL", "CL", "DL", "BL", "AH", "CH", "DH", "BH"};
        static const char* sr[] = {"ES", "CS", "SS", "DS"};
        std::string u;
        for (char c : n) u += (char)toupper((unsigned char)c);
        if (!u.empty() && u[0] == '_') u = u.substr(1);
        for (int i = 0; i < 8; i++) if (u == r16[i]) { *v = m.cpu.r[i]; *size = 2; return true; }
        for (int i = 0; i < 8; i++) if (u == r8[i]) { *v = m.cpu.r8(i); *size = 1; return true; }
        for (int i = 0; i < 4; i++) if (u == sr[i]) { *v = m.cpu.s[i]; *size = 2; return true; }
        if (u == "IP") { *v = m.cpu.ip; *size = 2; return true; }
        if (u == "FLAGS") { *v = m.cpu.flags; *size = 2; return true; }
        return false;
    }
    bool setReg(const std::string& n, uint64_t v) override {
        static const char* r16[] = {"AX", "CX", "DX", "BX", "SP", "BP", "SI", "DI"};
        static const char* r8[] = {"AL", "CL", "DL", "BL", "AH", "CH", "DH", "BH"};
        static const char* sr[] = {"ES", "CS", "SS", "DS"};
        std::string u;
        for (char c : n) u += (char)toupper((unsigned char)c);
        if (!u.empty() && u[0] == '_') u = u.substr(1);
        for (int i = 0; i < 8; i++) if (u == r16[i]) { m.cpu.r[i] = (uint16_t)v; return true; }
        for (int i = 0; i < 8; i++) if (u == r8[i]) { m.cpu.setR8(i, (uint8_t)v); return true; }
        for (int i = 0; i < 4; i++) if (u == sr[i]) { m.cpu.s[i] = (uint16_t)v; return true; }
        if (u == "IP") { m.cpu.ip = (uint16_t)v; return true; }
        if (u == "FLAGS") { m.cpu.flags = (uint16_t)(v | 0xF002); return true; }
        return false;
    }
    std::vector<std::pair<std::string, std::string>> registers() override {
        std::vector<std::pair<std::string, std::string>> r;
        static const char* n16[] = {"AX", "BX", "CX", "DX", "SI", "DI", "BP", "SP"};
        static const int idx[] = {emu::AX, emu::BX, emu::CX, emu::DX, emu::SI, emu::DI, emu::BP, emu::SP};
        char b[16];
        for (int i = 0; i < 8; i++) { snprintf(b, sizeof b, "%04X", m.cpu.r[idx[i]]); r.push_back({n16[i], b}); }
        static const char* ns[] = {"DS", "ES", "SS", "CS"};
        static const int si[] = {emu::DS, emu::ES, emu::SS, emu::CS};
        for (int i = 0; i < 4; i++) { snprintf(b, sizeof b, "%04X", m.cpu.s[si[i]]); r.push_back({ns[i], b}); }
        snprintf(b, sizeof b, "%04X", m.cpu.ip); r.push_back({"IP", b});
        uint16_t f = m.cpu.flags;
        r.push_back({"c", f & 1 ? "1" : "0"}); r.push_back({"z", f & 0x40 ? "1" : "0"}); r.push_back({"s", f & 0x80 ? "1" : "0"});
        r.push_back({"o", f & 0x800 ? "1" : "0"}); r.push_back({"p", f & 4 ? "1" : "0"}); r.push_back({"a", f & 0x10 ? "1" : "0"});
        r.push_back({"i", f & 0x200 ? "1" : "0"}); r.push_back({"d", f & 0x400 ? "1" : "0"});
        return r;
    }
    emu::DosMachine* dos() override { return &m; }
};

} // namespace

Target* createDosTarget() { return new DosTarget(); }

// ================================================================== session
Session::~Session() { stop(); }

bool Session::start(const std::string& exePath, const std::string& args, bool win64, std::string* err) {
    stop();
#ifdef _WIN32
    target = win64 ? createWinTarget() : createDosTarget();
#else
    if (win64) { *err = "Windows programs can only be debugged on Windows."; return false; }
    target = createDosTarget();
#endif
    std::string dir = std::filesystem::path(exePath).parent_path().string();
    if (dir.empty()) dir = ".";
    if (!target->start(exePath, args, dir, err)) { delete target; target = nullptr; return false; }
    std::string rdb = exePath.substr(0, exePath.rfind('.')) + ".rdb";
    if (!info.load(rdb, target->loadSegment(), target->imageBase(), err)) { stop(); return false; }
    exe = exePath;
    running = true;
    cur = target->frame();
    cur.fn = info.funcAt(cur.pc);
    return true;
}

void Session::stop() {
    if (target) { target->kill(); delete target; target = nullptr; }
    running = false;
}

Session::Outcome Session::waitFor(Target::Result r) {
    switch (r) {
    case Target::STOPPED:
        cur = target->frame();
        cur.fn = info.funcAt(cur.pc);
        return STOPPED;
    case Target::EXITED:
        exitCode = target->exitCode();
        running = false;
        return EXITED;
    default:
        lastError = target->error();
        running = false;
        return FAILED;
    }
}

Session::Outcome Session::runUntil(const std::set<uint64_t>& bps) {
    for (;;) {
        Target::Result r = target->resume(bps, 50);
        if (r == Target::RUNNING) {
            if (idle && !idle()) { cur = target->frame(); cur.fn = info.funcAt(cur.pc); return INTERRUPTED; }
            continue;
        }
        if (r == Target::WAITKEY) {
            if (waitKey && !waitKey()) { cur = target->frame(); cur.fn = info.funcAt(cur.pc); return INTERRUPTED; }
            continue;
        }
        if (r == Target::INTERRUPT) { cur = target->frame(); cur.fn = info.funcAt(cur.pc); return INTERRUPTED; }
        return waitFor(r);
    }
}

Session::Outcome Session::run(const std::set<uint64_t>& extra) {
    if (!running) return FAILED;
    std::set<uint64_t> b = breakAddrs;
    b.insert(extra.begin(), extra.end());
    return runUntil(b);
}

Session::Outcome Session::runToMain() {
    for (auto& f : info.funcs) {
        if (f.name != "main" && f.name != "_main") continue;
        // the function's own line (after the frame is set up)
        uint64_t at = 0;
        for (auto& l : info.lines) if (l.addr >= f.start && l.addr < f.end) { at = l.addr; break; }
        if (!at) break;
        return run({at});
    }
    // an assembler program: stop at the first source line reached
    if (info.isLineStart(target->frame().pc)) { cur = target->frame(); cur.fn = info.funcAt(cur.pc); return STOPPED; }
    return stepLine(true);
}

Session::Outcome Session::stepLine(bool into) {
    if (!running) return FAILED;
    Frame f0 = target->frame();
    const FuncD* fn0 = info.funcAt(f0.pc);
    const LineD* l0 = info.lineAt(f0.pc);
    uint64_t sp0 = target->stackTop();
    if (!fn0) return run({});
    bool is16 = target->is16();
    for (long guard = 0; guard < 50000000; guard++) {
        Frame fb = target->frame();
        uint64_t spBefore = target->stackTop();
        Target::Result r = target->stepInstr();
        if (r == Target::WAITKEY) {
            if (waitKey && !waitKey()) { cur = target->frame(); cur.fn = info.funcAt(cur.pc); return INTERRUPTED; }
            continue;
        }
        if (r == Target::INTERRUPT) { cur = target->frame(); cur.fn = info.funcAt(cur.pc); return INTERRUPTED; }
        if (r != Target::STOPPED) return waitFor(r);
        Frame f = target->frame();
        uint64_t spAfter = target->stackTop();
        // did that instruction call something (a return address was pushed)?
        uint64_t ret = 0;
        if (spAfter < spBefore) {
            uint64_t d = spBefore - spAfter;
            if (is16 && (d == 2 || d == 4 || d == 6)) {
                uint64_t ra = target->returnAddrAt(spAfter, d != 2);
                if (ra > fb.pc && ra <= fb.pc + 8) ret = ra;
            } else if (!is16 && d == 8) {
                uint64_t ra = target->returnAddrAt(spAfter, false);
                if (ra > fb.pc && ra <= fb.pc + 16) ret = ra;
            }
        }
        if (ret) {
            const FuncD* callee = info.funcAt(f.pc);
            if (into && callee) continue;       // trace into: walk to the callee's first line
            // step over: run until the call returns
            for (;;) {
                std::set<uint64_t> b = breakAddrs;
                b.insert(ret);
                Outcome o = runUntil(b);
                if (o != STOPPED) return o;
                Frame now = target->frame();
                if (now.pc == ret && target->stackTop() > spAfter) break;
                if (breakAddrs.count(now.pc)) return STOPPED;
            }
            f = target->frame();
        }
        const FuncD* fn = info.funcAt(f.pc);
        if (!fn) {
            // left the debugged code: returned from main into the startup code, for example
            if (target->stackTop() > sp0) return run({});
            if (guard > 2000000) return run({});
            continue;
        }
        if (info.isLineStart(f.pc)) {
            const LineD* l = info.lineAt(f.pc);
            if (fn != fn0 || !l0 || !l || l->line != l0->line || l->file != l0->file || target->stackTop() != sp0) {
                cur = f;
                cur.fn = fn;
                return STOPPED;
            }
        }
    }
    cur = target->frame();
    cur.fn = info.funcAt(cur.pc);
    return STOPPED;
}

bool Session::sourcePos(std::string* file, int* line) {
    const LineD* l = info.lineAt(cur.pc);
    if (!l || l->file <= 0 || l->file >= (int)info.files.size()) return false;
    *file = info.files[l->file];
    *line = l->line;
    return true;
}

std::vector<Frame> Session::callStack() {
    std::vector<Frame> out;
    if (!running || !target) return out;
    Frame f = cur;
    f.fn = info.funcAt(f.pc);
    bool farDefault = info.model == "medium" || info.model == "large" || info.model == "huge";
    for (int i = 0; i < 64; i++) {
        if (f.fn && f.fn->isSegment) { if (out.empty()) out.push_back(f); break; }
        if (f.fn) out.push_back(f);
        bool farFn = f.fn ? f.fn->far : farDefault;
        if (f.fn && f.fn->interrupt) break;
        Frame c;
        if (!target->callerOf(f, farFn, &c)) break;
        c.fn = info.funcAt(c.pc);
        if (f.fn && (f.fn->name == "main" || f.fn->name == "_main")) break;
        f = c;
    }
    return out;
}

// ================================================================== expressions
struct ExprParser {
    Session& S;
    const Frame& F;
    std::string src;
    size_t p = 0;
    std::string err;
    std::vector<std::unique_ptr<TypeD>> temps;

    ExprParser(Session& s, const Frame& f, const std::string& e) : S(s), F(f), src(e) {}

    TypeD* tmpType(char k, int size, TypeD* base = nullptr) {
        temps.emplace_back(new TypeD());
        TypeD* t = temps.back().get();
        t->kind = k; t->size = size; t->base = base;
        return t;
    }
    void ws() { while (p < src.size() && isspace((unsigned char)src[p])) p++; }
    bool eat(const char* s) {
        ws();
        size_t n = strlen(s);
        if (src.compare(p, n, s) == 0) {
            // don't split operators: "<" vs "<<" / "<="
            if (n == 1 && p + 1 < src.size()) {
                char a = s[0], b = src[p + 1];
                if ((a == '<' || a == '>') && (b == a || b == '=')) return false;
                if ((a == '&' && b == '&') || (a == '|' && b == '|')) return false;
                if ((a == '=' || a == '!') && b == '=') return false;
                if (a == '-' && b == '>') return false;
            }
            p += n;
            return true;
        }
        return false;
    }
    bool fail(const std::string& m) { if (err.empty()) err = m; return false; }

    bool isFloat(const Value& v) { return v.type && v.type->kind == 'f'; }
    bool isPtr(const Value& v) { return v.type && (v.type->kind == 'p' || v.type->kind == 'h'); }
    bool isInt(const Value& v) { return v.type && strchr("cCiube", v.type->kind) != nullptr; }

    bool load(Value& v) {
        if (!v.lvalue || !v.reg.empty()) return true;
        if (!v.bytes.empty()) return true;
        int n = S.sizeOf(v.type);
        if (v.type->kind == 'a' || v.type->kind == 't') return true;   // aggregates are read when formatted
        v.bytes.resize(n);
        if (n && !S.readBytes(v.addr, v.bytes.data(), n)) return fail("Can't read memory");
        return true;
    }
    long long asInt(Value v) {
        load(v);
        if (isFloat(v)) return (long long)asFloat(v);
        if (v.bytes.empty()) return 0;
        uint64_t x = 0;
        for (size_t i = 0; i < v.bytes.size() && i < 8; i++) x |= (uint64_t)v.bytes[i] << (8 * i);
        if (v.bitWidth > 0) {
            x = (x >> v.bitOff) & ((1ULL << v.bitWidth) - 1);
            if (v.type->kind == 'i' && (x >> (v.bitWidth - 1)) & 1) x |= ~((1ULL << v.bitWidth) - 1);
            return (long long)x;
        }
        int n = (int)v.bytes.size();
        bool sgn = v.type->kind == 'i' || v.type->kind == 'c' || v.type->kind == 'e';
        if (sgn && n < 8 && (x >> (8 * n - 1)) & 1) x |= ~0ULL << (8 * n);
        return (long long)x;
    }
    long double asFloat(Value v) {
        load(v);
        if (!isFloat(v)) return (long double)asInt(v);
        if (v.bytes.size() == 4) { float f; memcpy(&f, v.bytes.data(), 4); return f; }
        if (v.bytes.size() == 8) { double d; memcpy(&d, v.bytes.data(), 8); return d; }
        long double ld = 0;
        uint8_t b[16] = {0};
        memcpy(b, v.bytes.data(), std::min<size_t>(10, v.bytes.size()));
        memcpy(&ld, b, sizeof ld < 16 ? sizeof ld : 16);
        return ld;
    }
    // address a pointer value points to
    uint64_t ptrTarget(Value v) {
        load(v);
        uint64_t x = 0;
        for (size_t i = 0; i < v.bytes.size() && i < 8; i++) x |= (uint64_t)v.bytes[i] << (8 * i);
        if (!S.target->is16()) return x;
        if (v.bytes.size() == 2) return S.target->nearData(x);
        return S.target->farPtr((uint16_t)(x >> 16), (uint16_t)x);
    }
    Value intVal(long long x, TypeD* t = nullptr) {
        Value v;
        v.type = t ? t : tmpType('i', (x > 32767 || x < -32768) ? 4 : (S.target->is16() ? 2 : 4));
        int n = v.type->size;
        v.bytes.resize(n);
        for (int i = 0; i < n; i++) v.bytes[i] = (uint8_t)(x >> (8 * i));
        return v;
    }
    Value floatVal(long double x) {
        Value v;
        v.type = tmpType('f', 8);
        double d = (double)x;
        v.bytes.resize(8);
        memcpy(v.bytes.data(), &d, 8);
        return v;
    }
    // pointer value from a linear address
    Value addrVal(uint64_t a, TypeD* base) {
        Value v;
        if (!S.target->is16()) {
            v.type = tmpType('p', 8, base);
            v.bytes.resize(8);
            for (int i = 0; i < 8; i++) v.bytes[i] = (uint8_t)(a >> (8 * i));
        } else {
            v.type = tmpType('p', 4, base);
            uint16_t seg = (uint16_t)(a >> 4), off = (uint16_t)(a & 15);
            v.bytes = {(uint8_t)off, (uint8_t)(off >> 8), (uint8_t)seg, (uint8_t)(seg >> 8)};
        }
        return v;
    }

    bool primary(Value& v) {
        ws();
        if (p >= src.size()) return fail("Expression expected");
        char c = src[p];
        if (c == '(') {
            p++;
            // cast?
            size_t save = p;
            TypeD* ct = parseTypeName();
            if (ct && eat(")")) {
                Value x;
                if (!unary(x)) return false;
                return cast(x, ct, v);
            }
            p = save;
            if (!expr(v)) return false;
            if (!eat(")")) return fail("')' expected");
            return true;
        }
        if (isdigit((unsigned char)c) || (c == '.' && p + 1 < src.size() && isdigit((unsigned char)src[p + 1]))) {
            size_t s = p;
            bool flt = false;
            if (c == '0' && p + 1 < src.size() && (src[p + 1] == 'x' || src[p + 1] == 'X')) {
                p += 2;
                while (p < src.size() && isxdigit((unsigned char)src[p])) p++;
            } else {
                while (p < src.size() && (isdigit((unsigned char)src[p]) || src[p] == '.' || src[p] == 'e' || src[p] == 'E' ||
                                          ((src[p] == '-' || src[p] == '+') && (src[p - 1] == 'e' || src[p - 1] == 'E')))) {
                    if (src[p] == '.' || src[p] == 'e' || src[p] == 'E') flt = true;
                    p++;
                }
            }
            std::string num = src.substr(s, p - s);
            while (p < src.size() && strchr("uUlLfF", src[p])) p++;
            if (flt) { v = floatVal(strtold(num.c_str(), nullptr)); return true; }
            v = intVal(strtoll(num.c_str(), nullptr, 0));
            return true;
        }
        if (c == '\'') {
            p++;
            int ch = 0;
            if (p < src.size() && src[p] == '\\') {
                p++;
                char e = p < src.size() ? src[p++] : 0;
                ch = e == 'n' ? 10 : e == 't' ? 9 : e == 'r' ? 13 : e == '0' ? 0 : e;
            } else if (p < src.size()) ch = (unsigned char)src[p++];
            if (!eat("'")) return fail("Bad character constant");
            v = intVal(ch, tmpType('c', 1));
            return true;
        }
        if (isalpha((unsigned char)c) || c == '_') {
            size_t s = p;
            while (p < src.size() && (isalnum((unsigned char)src[p]) || src[p] == '_' || src[p] == '@' || src[p] == '$')) p++;
            std::string name = src.substr(s, p - s);
            return variable(name, v);
        }
        return fail(std::string("Unexpected '") + c + "'");
    }

    bool variable(const std::string& name, Value& v) {
        // locals and parameters of the frame's function
        if (F.fn) {
            const VarD* best = nullptr;
            for (auto& x : F.fn->vars) if (x.name == name) { best = &x; }
            if (best) {
                v = Value();
                v.type = best->type;
                v.lvalue = true;
                v.addr = S.target->varAddr(F, best->offset);
                if (best->kind == 'r') {
                    uint8_t b[8] = {0};
                    S.readBytes(v.addr, b, 8);
                    uint64_t a = 0;
                    for (int i = 0; i < 8; i++) a |= (uint64_t)b[i] << (8 * i);
                    v.addr = a;
                }
                return true;
            }
        }
        if (const GlobalD* g = S.info.global(name)) {
            v = Value();
            v.type = g->type; v.lvalue = true; v.addr = g->addr;
            return true;
        }
        if (const GlobalD* g = S.info.global("_" + name)) {
            v = Value();
            v.type = g->type; v.lvalue = true; v.addr = g->addr;
            return true;
        }
        uint64_t rv; int rs;
        if (S.target->reg(name, &rv, &rs)) {
            v = Value();
            v.type = tmpType('u', rs);
            v.bytes.resize(rs);
            for (int i = 0; i < rs; i++) v.bytes[i] = (uint8_t)(rv >> (8 * i));
            v.lvalue = true;
            v.reg = name;
            return true;
        }
        if (name == "NULL") { v = intVal(0); return true; }
        // a function name: its address
        for (auto& f : S.info.funcs) if (f.name == name) { v = addrVal(f.start, tmpType('F', 0)); v.type = tmpType('p', S.target->is16() ? 4 : 8, tmpType('F', 0)); return true; }
        return fail("Undefined symbol " + name);
    }

    TypeD* parseTypeName() {
        ws();
        size_t save = p;
        auto word = [&]() {
            ws();
            size_t s = p;
            while (p < src.size() && (isalnum((unsigned char)src[p]) || src[p] == '_')) p++;
            return src.substr(s, p - s);
        };
        bool uns = false, sgn = false;
        std::string w = word();
        TypeD* t = nullptr;
        bool is16 = S.target->is16();
        for (;;) {
            if (w == "unsigned") { uns = true; size_t q = p; w = word(); if (w.empty()) { p = q; w = "int"; } continue; }
            if (w == "signed") { sgn = true; size_t q = p; w = word(); if (w.empty()) { p = q; w = "int"; } continue; }
            if (w == "const" || w == "volatile") { w = word(); continue; }
            break;
        }
        (void)sgn;
        if (w == "char") t = tmpType(uns ? 'C' : 'c', 1);
        else if (w == "short") t = tmpType(uns ? 'u' : 'i', 2);
        else if (w == "int") t = tmpType(uns ? 'u' : 'i', is16 ? 2 : 4);
        else if (w == "long") { size_t q = p; std::string w2 = word(); if (w2 == "double") t = tmpType('f', 10); else { if (w2 != "int" && w2 != "long") p = q; t = tmpType(uns ? 'u' : 'i', w2 == "long" ? 8 : 4); } }
        else if (w == "float") t = tmpType('f', 4);
        else if (w == "double") t = tmpType('f', 8);
        else if (w == "void") t = tmpType('v', 0);
        else if (w == "struct" || w == "union") {
            std::string tag = word();
            for (auto& s : S.info.structs) if (s.second.tag == tag) { t = tmpType('t', 0); t->id = s.first; break; }
        }
        if (!t) { p = save; return nullptr; }
        for (;;) {
            ws();
            if (p < src.size() && src[p] == '*') {
                p++;
                bool farP = false;
                (void)farP;
                t = tmpType('p', is16 ? (S.info.model == "compact" || S.info.model == "large" || S.info.model == "huge" ? 4 : 2) : 8, t);
                continue;
            }
            size_t q = p;
            std::string w2 = word();
            if (w2 == "far" || w2 == "_far" || w2 == "huge") { ws(); if (p < src.size() && src[p] == '*') { p++; t = tmpType('p', 4, t); continue; } }
            if (w2 == "near" || w2 == "_near") { ws(); if (p < src.size() && src[p] == '*') { p++; t = tmpType('p', 2, t); continue; } }
            p = q;
            break;
        }
        return t;
    }

    bool cast(Value x, TypeD* t, Value& v) {
        if (!load(x)) return false;
        if (t->kind == 'f') {
            long double f = asFloat(x);
            v = Value();
            v.type = t;
            v.bytes.resize(t->size);
            if (t->size == 4) { float y = (float)f; memcpy(v.bytes.data(), &y, 4); }
            else if (t->size == 8) { double y = (double)f; memcpy(v.bytes.data(), &y, 8); }
            else { uint8_t b[16] = {0}; memcpy(b, &f, sizeof f < 16 ? sizeof f : 16); v.bytes.assign(b, b + 10); }
            return true;
        }
        if (t->kind == 'p' && isPtr(x) && S.target->is16() && x.type->size != t->size) {
            // near <-> far pointer: go through the linear address
            uint64_t a = ptrTarget(x);
            if (t->size == 4) { v = addrVal(a, t->base); v.type = t; return true; }
        }
        long long n = asInt(x);
        v = intVal(n, t);
        return true;
    }

    bool postfix(Value& v) {
        if (!primary(v)) return false;
        for (;;) {
            if (eat("[")) {
                Value idx;
                if (!expr(idx)) return false;
                if (!eat("]")) return fail("']' expected");
                long long i = asInt(idx);
                uint64_t base;
                TypeD* et;
                if (v.type && v.type->kind == 'a') { base = v.addr; et = v.type->base; }
                else if (isPtr(v)) { base = ptrTarget(v); et = v.type->base; }
                else return fail("Not an array or pointer");
                int es = S.sizeOf(et);
                Value r;
                r.type = et; r.lvalue = true; r.addr = base + (uint64_t)(i * es);
                v = r;
                continue;
            }
            bool arrow = false;
            if (eat(".") || (arrow = eat("->"))) {
                ws();
                size_t s = p;
                while (p < src.size() && (isalnum((unsigned char)src[p]) || src[p] == '_')) p++;
                std::string m = src.substr(s, p - s);
                Value base = v;
                if (arrow) {
                    if (!isPtr(v)) return fail("Not a pointer");
                    base = Value();
                    base.type = v.type->base; base.lvalue = true; base.addr = ptrTarget(v);
                }
                if (!base.type || base.type->kind != 't') return fail("Not a structure");
                auto it = S.info.structs.find(base.type->id);
                if (it == S.info.structs.end()) return fail("Unknown structure");
                const MemberD* mem = nullptr;
                for (auto& x : it->second.members) if (x.name == m) mem = &x;
                if (!mem) return fail("No member " + m);
                Value r;
                r.type = mem->type; r.lvalue = true; r.addr = base.addr + mem->offset;
                if (mem->bitWidth >= 0) { r.bitOff = mem->bitOff; r.bitWidth = mem->bitWidth; }
                v = r;
                continue;
            }
            break;
        }
        return true;
    }

    bool unary(Value& v) {
        ws();
        if (eat("-")) { Value x; if (!unary(x)) return false; if (isFloat(x)) v = floatVal(-asFloat(x)); else v = intVal(-asInt(x), x.type && x.type->kind != 'c' && x.type->kind != 'C' ? x.type : nullptr); return true; }
        if (eat("+")) return unary(v);
        if (eat("!")) { Value x; if (!unary(x)) return false; v = intVal(isFloat(x) ? asFloat(x) == 0 : asInt(x) == 0); return true; }
        if (eat("~")) { Value x; if (!unary(x)) return false; v = intVal(~asInt(x), x.type); return true; }
        if (eat("*")) {
            Value x;
            if (!unary(x)) return false;
            if (x.type && x.type->kind == 'a') { Value r; r.type = x.type->base; r.lvalue = true; r.addr = x.addr; v = r; return true; }
            if (!isPtr(x)) return fail("Not a pointer");
            Value r;
            r.type = x.type->base; r.lvalue = true; r.addr = ptrTarget(x);
            v = r;
            return true;
        }
        if (eat("&")) {
            Value x;
            if (!unary(x)) return false;
            if (!x.lvalue || !x.reg.empty()) return fail("Not an lvalue");
            v = addrVal(x.addr, x.type);
            return true;
        }
        if (src.compare(p, 6, "sizeof") == 0) {
            p += 6;
            ws();
            if (eat("(")) {
                size_t save = p;
                TypeD* t = parseTypeName();
                if (t && eat(")")) { v = intVal(S.sizeOf(t)); return true; }
                p = save;
                Value x;
                if (!expr(x)) return false;
                if (!eat(")")) return fail("')' expected");
                v = intVal(S.sizeOf(x.type));
                return true;
            }
            Value x;
            if (!unary(x)) return false;
            v = intVal(S.sizeOf(x.type));
            return true;
        }
        return postfix(v);
    }

    bool binary(Value& v, int level) {
        static const std::vector<std::vector<const char*>> ops = {
            {"||"}, {"&&"}, {"|"}, {"^"}, {"&"}, {"==", "!="}, {"<=", ">=", "<", ">"}, {"<<", ">>"}, {"+", "-"}, {"*", "/", "%"}};
        if (level >= (int)ops.size()) return unary(v);
        if (!binary(v, level + 1)) return false;
        for (;;) {
            const char* op = nullptr;
            for (auto o : ops[level]) if (eat(o)) { op = o; break; }
            if (!op) return true;
            Value r;
            if (!binary(r, level + 1)) return false;
            std::string o = op;
            if (isPtr(v) && (o == "+" || o == "-") && isInt(r)) {
                int es = std::max(1, S.sizeOf(v.type->base));
                uint64_t a = ptrTarget(v) + (uint64_t)((o == "+" ? 1 : -1) * asInt(r) * es);
                TypeD* t = v.type;
                v = addrVal(a, t->base);
                if (t->size == v.type->size || !S.target->is16()) v.type = t;
                continue;
            }
            if (isPtr(v) && isPtr(r) && o == "-") {
                int es = std::max(1, S.sizeOf(v.type->base));
                v = intVal((long long)(ptrTarget(v) - ptrTarget(r)) / es);
                continue;
            }
            if (isPtr(v) && isPtr(r)) {
                uint64_t a = ptrTarget(v), b = ptrTarget(r);
                if (o == "==") v = intVal(a == b); else if (o == "!=") v = intVal(a != b);
                else if (o == "<") v = intVal(a < b); else if (o == ">") v = intVal(a > b);
                else if (o == "<=") v = intVal(a <= b); else if (o == ">=") v = intVal(a >= b);
                else return fail("Invalid pointer operation");
                continue;
            }
            if (isFloat(v) || isFloat(r)) {
                long double a = asFloat(v), b = asFloat(r);
                if (o == "+") v = floatVal(a + b); else if (o == "-") v = floatVal(a - b);
                else if (o == "*") v = floatVal(a * b); else if (o == "/") v = floatVal(a / b);
                else if (o == "==") v = intVal(a == b); else if (o == "!=") v = intVal(a != b);
                else if (o == "<") v = intVal(a < b); else if (o == ">") v = intVal(a > b);
                else if (o == "<=") v = intVal(a <= b); else if (o == ">=") v = intVal(a >= b);
                else if (o == "&&") v = intVal(a != 0 && b != 0); else if (o == "||") v = intVal(a != 0 || b != 0);
                else return fail("Invalid floating point operation");
                continue;
            }
            long long a = asInt(v), b = asInt(r);
            bool uns = (v.type && v.type->kind == 'u') || (r.type && r.type->kind == 'u');
            int sz = std::max(v.type ? v.type->size : 2, r.type ? r.type->size : 2);
            if (sz < (S.target->is16() ? 2 : 4)) sz = S.target->is16() ? 2 : 4;
            TypeD* rt = tmpType(uns ? 'u' : 'i', sz);
            long long x = 0;
            if ((o == "/" || o == "%") && b == 0) return fail("Division by zero");
            if (o == "+") x = a + b; else if (o == "-") x = a - b; else if (o == "*") x = a * b;
            else if (o == "/") x = uns ? (long long)((unsigned long long)a / (unsigned long long)b) : a / b;
            else if (o == "%") x = uns ? (long long)((unsigned long long)a % (unsigned long long)b) : a % b;
            else if (o == "<<") x = a << b; else if (o == ">>") x = a >> b;
            else if (o == "&") x = a & b; else if (o == "|") x = a | b; else if (o == "^") x = a ^ b;
            else { rt = nullptr;
                if (o == "==") x = a == b; else if (o == "!=") x = a != b; else if (o == "<") x = a < b; else if (o == ">") x = a > b;
                else if (o == "<=") x = a <= b; else if (o == ">=") x = a >= b; else if (o == "&&") x = a && b; else x = a || b; }
            v = intVal(x, rt);
        }
    }

    bool expr(Value& v) { return binary(v, 0); }
};

bool Session::evaluate(const std::string& e, const Frame& f, Value* v, std::string* err) {
    if (!target) { *err = "No program is running"; return false; }
    ExprParser P(*this, f, e);
    Value r;
    bool ok = P.expr(r);
    P.ws();
    if (ok && P.p < P.src.size()) { ok = false; P.err = "Extra characters in expression"; }
    if (!ok) { *err = P.err.empty() ? "Bad expression" : P.err; return false; }
    // keep the result valid after the parser (and its temporary types) is gone
    static std::vector<std::unique_ptr<TypeD>> keep;
    for (auto& t : P.temps) keep.push_back(std::move(t));
    if (keep.size() > 20000) keep.erase(keep.begin(), keep.begin() + 10000);
    *v = r;
    return true;
}

static std::string charText(int c) {
    char b[16];
    if (c == '\'' || c == '\\') { snprintf(b, sizeof b, "'\\%c'", c); return b; }
    if (c >= 32 && c < 127) { snprintf(b, sizeof b, "'%c'", c); return b; }
    if (c == 10) return "'\\n'";
    if (c == 13) return "'\\r'";
    if (c == 9) return "'\\t'";
    if (c == 0) return "'\\0'";
    snprintf(b, sizeof b, "'\\x%02X'", c & 0xFF);
    return b;
}

static std::string strText(const std::vector<uint8_t>& b, bool stopAtNul, size_t max = 60) {
    std::string s = "\"";
    for (size_t i = 0; i < b.size() && i < max; i++) {
        uint8_t c = b[i];
        if (c == 0 && stopAtNul) break;
        if (c == '"' || c == '\\') { s += '\\'; s += (char)c; }
        else if (c == 10) s += "\\n";
        else if (c == 13) s += "\\r";
        else if (c == 9) s += "\\t";
        else if (c < 32 || c >= 127) { char t[8]; snprintf(t, sizeof t, "\\x%02X", c); s += t; }
        else s += (char)c;
    }
    s += "\"";
    if (b.size() > max) s += "...";
    return s;
}

std::string Session::format(const Value& vin, int depth, char fmt, int repeat) {
    Value v = vin;
    ExprParser P(*this, cur, "");
    if (!v.type) return "?";
    TypeD* t = v.type;
    switch (t->kind) {
    case 'v': return "void";
    case 'F': return "function";
    case 'c': case 'C': {
        long long x = P.asInt(v);
        if (fmt == 'x') { char b[16]; snprintf(b, sizeof b, "0x%02llX", x & 0xFF); return b; }
        if (fmt == 'd') return std::to_string(x);
        return charText((int)(x & 0xFF));
    }
    case 'b': return P.asInt(v) ? "true" : "false";
    case 'i': case 'u': case 'e': {
        long long x = P.asInt(v);
        char b[40];
        if (fmt == 'x') { snprintf(b, sizeof b, "0x%llX", (unsigned long long)x & (t->size >= 8 ? ~0ULL : ((1ULL << (8 * t->size)) - 1))); return b; }
        if (fmt == 'c') return charText((int)x);
        if (t->kind == 'u' && t->size < 8 && v.bitWidth < 0) x &= (long long)((1ULL << (8 * t->size)) - 1);
        if (t->kind == 'u' && t->size == 8) { snprintf(b, sizeof b, "%llu", (unsigned long long)x); return b; }
        return std::to_string(x);
    }
    case 'f': {
        long double x = P.asFloat(v);
        char b[64];
        int prec = t->size == 4 ? 7 : t->size == 8 ? 15 : 18;
        snprintf(b, sizeof b, "%.*Lg", prec, x);
        return b;
    }
    case 'p': case 'h': {
        P.load(v);
        uint64_t x = 0;
        for (size_t i = 0; i < v.bytes.size() && i < 8; i++) x |= (uint64_t)v.bytes[i] << (8 * i);
        char b[48];
        if (x == 0) return "NULL";
        if (!target->is16()) snprintf(b, sizeof b, "0x%llX", (unsigned long long)x);
        else if (v.bytes.size() == 2) snprintf(b, sizeof b, "DS:%04X", (unsigned)x);
        else snprintf(b, sizeof b, "%04X:%04X", (unsigned)(x >> 16), (unsigned)(x & 0xFFFF));
        std::string s = b;
        if (t->base && (t->base->kind == 'c' || t->base->kind == 'C') && fmt != 'x') {
            std::vector<uint8_t> str(repeat > 0 ? repeat : 60);
            readBytes(P.ptrTarget(v), str.data(), str.size());
            s += " " + strText(str, repeat <= 0, str.size());
        } else if (repeat > 0 && t->base) {
            // ",n": show n elements at the pointer
            Value arr;
            TypeD at; at.kind = 'a'; at.count = repeat; at.base = t->base;
            arr.type = &at; arr.lvalue = true; arr.addr = P.ptrTarget(v);
            s += " " + format(arr, depth + 1, fmt, 0);
        }
        return s;
    }
    case 'a': {
        int es = sizeOf(t->base);
        int n = t->count;
        if (t->base && (t->base->kind == 'c' || t->base->kind == 'C') && fmt != 'x' && fmt != 'd') {
            std::vector<uint8_t> b(std::min(n, 256));
            readBytes(v.addr, b.data(), b.size());
            return strText(b, true, 256);
        }
        if (depth > 2) return "{...}";
        std::string s = "{";
        int shown = std::min(n, 24);
        for (int i = 0; i < shown; i++) {
            Value e;
            e.type = t->base; e.lvalue = true; e.addr = v.addr + (uint64_t)i * es;
            if (i) s += ", ";
            s += format(e, depth + 1, fmt, 0);
        }
        if (n > shown) s += ", ...";
        return s + "}";
    }
    case 't': {
        auto it = info.structs.find(t->id);
        if (it == info.structs.end()) return "{?}";
        if (depth > 2) return "{...}";
        std::string s = "{";
        bool first = true;
        for (auto& m : it->second.members) {
            Value e;
            e.type = m.type; e.lvalue = true; e.addr = v.addr + m.offset;
            if (m.bitWidth >= 0) { e.bitOff = m.bitOff; e.bitWidth = m.bitWidth; }
            if (!first) s += ", ";
            first = false;
            s += format(e, depth + 1, fmt, 0);
        }
        return s + "}";
    }
    }
    return "?";
}

std::string Session::evalText(const std::string& exprIn, const Frame& f) {
    // format specifiers: expr,x  expr,d  expr,c  expr,s  expr,<count>
    std::string e = exprIn;
    char fmt = 0;
    int repeat = 0;
    size_t comma = e.rfind(',');
    if (comma != std::string::npos) {
        std::string spec = e.substr(comma + 1);
        std::string sp;
        for (char c : spec) if (!isspace((unsigned char)c)) sp += (char)tolower((unsigned char)c);
        bool okSpec = !sp.empty();
        for (char c : sp) if (!isalnum((unsigned char)c)) okSpec = false;
        if (okSpec && (sp == "x" || sp == "h" || sp == "d" || sp == "c" || sp == "s" || isdigit((unsigned char)sp[0]))) {
            e = e.substr(0, comma);
            if (isdigit((unsigned char)sp[0])) {
                repeat = atoi(sp.c_str());
                size_t k = 0;
                while (k < sp.size() && isdigit((unsigned char)sp[k])) k++;
                if (k < sp.size()) fmt = sp[k] == 'h' ? 'x' : sp[k];
            } else fmt = sp == "h" ? 'x' : sp[0];
        }
    }
    Value v;
    std::string err;
    if (!evaluate(e, f, &v, &err)) return err;
    if (repeat > 0 && v.lvalue && v.type && v.type->kind != 'p' && v.type->kind != 'h' && v.type->kind != 'a') {
        // var,n: n consecutive objects
        TypeD at; at.kind = 'a'; at.count = repeat; at.base = v.type;
        Value arr = v; arr.type = &at;
        return format(arr, 0, fmt, 0);
    }
    return format(v, 0, fmt, repeat);
}

bool Session::assign(const std::string& e, const std::string& nv, const Frame& f, std::string* err) {
    Value lhs, rhs;
    if (!evaluate(e, f, &lhs, err)) return false;
    if (!lhs.lvalue) { *err = "Not an lvalue: the value can't be changed"; return false; }
    if (!evaluate(nv, f, &rhs, err)) return false;
    if (!lhs.type || lhs.type->kind == 'a' || lhs.type->kind == 't') { *err = "Only simple values can be changed"; return false; }
    ExprParser P(*this, f, "");
    Value conv;
    if (!P.cast(rhs, lhs.type, conv)) { *err = "Can't convert the value"; return false; }
    if (!lhs.reg.empty()) {
        uint64_t x = 0;
        for (size_t i = 0; i < conv.bytes.size() && i < 8; i++) x |= (uint64_t)conv.bytes[i] << (8 * i);
        return target->setReg(lhs.reg, x);
    }
    int n = sizeOf(lhs.type);
    if (lhs.bitWidth >= 0) {
        std::vector<uint8_t> cur(n);
        readBytes(lhs.addr, cur.data(), n);
        uint64_t old = 0, val = 0;
        for (int i = 0; i < n && i < 8; i++) { old |= (uint64_t)cur[i] << (8 * i); val |= (uint64_t)conv.bytes[i] << (8 * i); }
        uint64_t mask = ((1ULL << lhs.bitWidth) - 1) << lhs.bitOff;
        old = (old & ~mask) | ((val << lhs.bitOff) & mask);
        for (int i = 0; i < n; i++) cur[i] = (uint8_t)(old >> (8 * i));
        return target->write(lhs.addr, cur.data(), n);
    }
    conv.bytes.resize(n, 0);
    return target->write(lhs.addr, conv.bytes.data(), n);
}

std::string Session::frameText(const Frame& f) {
    if (!f.fn) return "?";
    if (f.fn->isSegment) return f.fn->name + " (assembler code)";
    std::string s = f.fn->name + "(";
    bool first = true;
    for (auto& v : f.fn->vars) {
        if (v.kind != 'p' && v.kind != 'r') continue;
        if (!first) s += ", ";
        first = false;
        s += evalText(v.name, f);
    }
    return s + ")";
}

std::vector<std::pair<std::string, std::string>> Session::fields(const Value& v) {
    std::vector<std::pair<std::string, std::string>> out;
    if (!v.type) return out;
    if (v.type->kind == 't') {
        auto it = info.structs.find(v.type->id);
        if (it == info.structs.end()) return out;
        for (auto& m : it->second.members) {
            Value e;
            e.type = m.type; e.lvalue = true; e.addr = v.addr + m.offset;
            if (m.bitWidth >= 0) { e.bitOff = m.bitOff; e.bitWidth = m.bitWidth; }
            out.push_back({m.name, format(e, 1)});
        }
    } else if (v.type->kind == 'a') {
        int es = sizeOf(v.type->base);
        for (int i = 0; i < v.type->count && i < 500; i++) {
            Value e;
            e.type = v.type->base; e.lvalue = true; e.addr = v.addr + (uint64_t)i * es;
            out.push_back({"[" + std::to_string(i) + "]", format(e, 1)});
        }
    } else out.push_back({"", format(v)});
    return out;
}

// ================================================================== keyboard: IDE keys -> BIOS codes
uint16_t biosKey(int key, int mods) {
    using namespace tui;
    static const uint8_t scanOfAscii[128] = {
        0, 0x1E, 0x30, 0x2E, 0x20, 0x12, 0x21, 0x22, 0x0E, 0x0F, 0x24, 0x25, 0x26, 0x1C, 0x31, 0x18,
        0x19, 0x10, 0x13, 0x1F, 0x14, 0x16, 0x2F, 0x11, 0x2D, 0x15, 0x2C, 0x01, 0x2B, 0x1B, 0x07, 0x0C,
        0x39, 0x02, 0x28, 0x04, 0x05, 0x06, 0x08, 0x28, 0x0A, 0x0B, 0x09, 0x0D, 0x33, 0x0C, 0x34, 0x35,
        0x0B, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A, 0x27, 0x27, 0x33, 0x0D, 0x34, 0x35,
        0x03, 0x1E, 0x30, 0x2E, 0x20, 0x12, 0x21, 0x22, 0x23, 0x17, 0x24, 0x25, 0x26, 0x32, 0x31, 0x18,
        0x19, 0x10, 0x13, 0x1F, 0x14, 0x16, 0x2F, 0x11, 0x2D, 0x15, 0x2C, 0x1A, 0x2B, 0x1B, 0x07, 0x0C,
        0x29, 0x1E, 0x30, 0x2E, 0x20, 0x12, 0x21, 0x22, 0x23, 0x17, 0x24, 0x25, 0x26, 0x32, 0x31, 0x18,
        0x19, 0x10, 0x13, 0x1F, 0x14, 0x16, 0x2F, 0x11, 0x2D, 0x15, 0x2C, 0x1A, 0x2B, 0x1B, 0x29, 0x0E};
    bool shift = mods & M_SHIFT, ctrl = mods & M_CTRL, alt = mods & M_ALT;
    if (key >= K_F1 && key <= K_F10) {
        int n = key - K_F1;
        int sc = alt ? 0x68 + n : ctrl ? 0x5E + n : shift ? 0x54 + n : 0x3B + n;
        return (uint16_t)(sc << 8);
    }
    if (key == K_F11) return (uint16_t)((alt ? 0x8B : ctrl ? 0x89 : shift ? 0x87 : 0x85) << 8);
    if (key == K_F12) return (uint16_t)((alt ? 0x8C : ctrl ? 0x8A : shift ? 0x88 : 0x86) << 8);
    switch (key) {
    case K_UP: return ctrl ? 0x8D00 : 0x4800;
    case K_DOWN: return ctrl ? 0x9100 : 0x5000;
    case K_LEFT: return ctrl ? 0x7300 : 0x4B00;
    case K_RIGHT: return ctrl ? 0x7400 : 0x4D00;
    case K_HOME: return ctrl ? 0x7700 : 0x4700;
    case K_END: return ctrl ? 0x7500 : 0x4F00;
    case K_PGUP: return ctrl ? 0x8400 : 0x4900;
    case K_PGDN: return ctrl ? 0x7600 : 0x5100;
    case K_INS: return 0x5200;
    case K_DEL: return 0x5300;
    case K_BS: return 0x0E08;
    case K_TAB: return shift ? 0x0F00 : 0x0F09;
    case K_ENTER: return 0x1C0D;
    case K_ESC: return 0x011B;
    }
    if (key > 0 && key < 128) {
        int c = key;
        if (alt) {
            static const char row[] = "qwertyuiopasdfghjklzxcvbnm";
            int lc = tolower(c);
            if (lc >= 'a' && lc <= 'z') return (uint16_t)(scanOfAscii[lc] << 8);
            if (lc >= '1' && lc <= '9') return (uint16_t)((0x78 + lc - '1') << 8);
            if (lc == '0') return 0x8100;
            (void)row;
            return 0;
        }
        if (ctrl) {
            int lc = tolower(c);
            if (lc >= 'a' && lc <= 'z') return (uint16_t)((scanOfAscii[lc] << 8) | (lc - 'a' + 1));
            return 0;
        }
        return (uint16_t)((scanOfAscii[c] << 8) | c);
    }
    if (key >= 128 && key < 256) return (uint16_t)key;   // code page 437 character
    return 0;
}

} // namespace dbg
