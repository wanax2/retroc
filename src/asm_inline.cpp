// asm_inline.cpp - built-in assembler for Turbo C "asm" statements (8086/8087 subset, TASM syntax)
#include "ast.h"
#include "obj.h"
#include <functional>
#include <algorithm>

namespace {

struct ATok { std::string s; bool num = false; long long v = 0; };

std::vector<ATok> lexLine(const std::string& line, const SrcLoc& loc) {
    std::vector<ATok> out;
    size_t i = 0;
    while (i < line.size()) {
        char c = line[i];
        if (isspace((unsigned char)c)) { i++; continue; }
        if (c == ';') break;
        if (isalpha((unsigned char)c) || c == '_' || c == '@' || c == '$' || c == '?') {
            size_t s = i;
            while (i < line.size() && (isalnum((unsigned char)line[i]) || line[i] == '_' || line[i] == '@' || line[i] == '$' || line[i] == '?')) i++;
            ATok t; t.s = line.substr(s, i - s);
            out.push_back(t);
            continue;
        }
        if (isdigit((unsigned char)c)) {
            size_t s = i;
            while (i < line.size() && isalnum((unsigned char)line[i])) i++;
            std::string n = line.substr(s, i - s);
            ATok t; t.s = n; t.num = true;
            std::string ln = toLower(n);
            char* end;
            if (ln.size() > 1 && ln.back() == 'h') t.v = strtoll(ln.substr(0, ln.size() - 1).c_str(), &end, 16);
            else if (ln.size() > 2 && ln[0] == '0' && ln[1] == 'x') t.v = strtoll(ln.c_str() + 2, &end, 16);
            else if (ln.size() > 1 && ln.back() == 'b' && ln.find_first_not_of("01b") == std::string::npos) t.v = strtoll(ln.substr(0, ln.size() - 1).c_str(), &end, 2);
            else if (ln.size() > 1 && (ln.back() == 'o' || ln.back() == 'q')) t.v = strtoll(ln.substr(0, ln.size() - 1).c_str(), &end, 8);
            else if (ln.size() > 1 && ln[0] == '0') t.v = strtoll(ln.c_str(), &end, 8);
            else t.v = strtoll(ln.c_str(), &end, 10);
            out.push_back(t);
            continue;
        }
        if (c == '\'' || c == '"') {
            size_t j = line.find(c, i + 1);
            if (j == std::string::npos) errorAt(loc, "Unterminated string in inline assembly");
            ATok t; t.num = true; t.s = line.substr(i, j - i + 1);
            std::string body = line.substr(i + 1, j - i - 1);
            t.v = 0;
            for (size_t k = 0; k < body.size() && k < 2; k++) t.v |= (long long)(unsigned char)body[k] << (8 * k);
            out.push_back(t);
            i = j + 1;
            continue;
        }
        ATok t; t.s = std::string(1, c);
        out.push_back(t);
        i++;
    }
    return out;
}

enum OpKind { O_NONE, O_R8, O_R16, O_SREG, O_IMM, O_MEM, O_LABEL };
struct Operand {
    OpKind k = O_NONE;
    int reg = 0;
    long long imm = 0;
    std::string sym;          // immediate "offset sym" or label/function name
    Mem m;
    int size = 0;             // memory operand size from ptr or variable type
    bool shortJ = false;
};

int reg16(const std::string& s) {
    static const char* n[] = {"ax", "cx", "dx", "bx", "sp", "bp", "si", "di"};
    for (int i = 0; i < 8; i++) if (s == n[i]) return i;
    return -1;
}
int reg8(const std::string& s) {
    static const char* n[] = {"al", "cl", "dl", "bl", "ah", "ch", "dh", "bh"};
    for (int i = 0; i < 8; i++) if (s == n[i]) return i;
    return -1;
}
int sreg(const std::string& s) {
    static const char* n[] = {"es", "cs", "ss", "ds"};
    for (int i = 0; i < 4; i++) if (s == n[i]) return i;
    return -1;
}

class InlineAsm {
public:
    Asm a;
    SrcLoc loc;
    std::function<bool(const std::string&, Mem&, Type*&)> lookup;
    Node* node;
    std::map<std::string, int> labels;
    std::vector<ATok> t;
    size_t p = 0;

    [[noreturn]] void err(const char* fmt, ...) {
        va_list ap; va_start(ap, fmt);
        std::string m = vstrfmt(fmt, ap);
        va_end(ap);
        errorAt(loc, "Inline assembly: %s", m.c_str());
    }
    bool at(const char* s) { return p < t.size() && toLower(t[p].s) == s && !t[p].num; }
    bool eat(const char* s) { if (at(s)) { p++; return true; } return false; }
    bool done() { return p >= t.size(); }

    int labelFor(const std::string& n) {
        auto it = labels.find(n);
        if (it != labels.end()) return it->second;
        int l = a.newLabel();
        labels[n] = l;
        return l;
    }

    bool constValue(const std::string& name, long long* v) {
        for (auto& c : node->asmConsts) if (c.first == name) { *v = c.second; return true; }
        return false;
    }

    // constant expression: term (('+'|'-'|'*') term)*
    bool tryConst(long long* out) {
        size_t save = p;
        long long v = 0;
        int sign = 1;
        bool any = false;
        for (;;) {
            if (eat("-")) { sign = -sign; continue; }
            if (eat("+")) continue;
            if (p < t.size() && t[p].num) { v += sign * t[p].v; p++; any = true; }
            else if (p < t.size() && t[p].s == "(") { p++; long long x; if (!tryConst(&x)) { p = save; return false; } if (!eat(")")) err("')' expected"); v += sign * x; any = true; }
            else if (p < t.size()) { long long c; if (constValue(t[p].s, &c)) { v += sign * c; p++; any = true; } else break; }
            else break;
            sign = 1;
            if (at("*") && p + 1 < t.size() && t[p + 1].num) { p++; v *= t[p].v; p++; }
            if (at("+") || at("-")) {
                // continue only if next term is constant
                size_t q = p + 1;
                long long c;
                if (q < t.size() && (t[q].num || t[q].s == "(" || constValue(t[q].s, &c))) { if (at("-")) sign = -1; p++; continue; }
            }
            break;
        }
        if (!any) { p = save; return false; }
        *out = v;
        return true;
    }

    // parse address terms into mem
    void addrTerms(Mem& m, bool& haveBase, int& b1, int& b2, int& size, bool inBracket) {
        int sign = 1;
        for (;;) {
            if (done()) break;
            if (eat("[")) { addrTerms(m, haveBase, b1, b2, size, true); if (!eat("]")) err("']' expected"); }
            else if (t[p].num) { m.disp += sign * (int)t[p].v; p++; }
            else {
                std::string s = toLower(t[p].s);
                int r = reg16(s);
                if (r == BX || r == BP || r == SI || r == DI) {
                    if (sign < 0) err("Invalid base register usage");
                    if (b1 < 0) b1 = r; else if (b2 < 0) b2 = r; else err("Too many registers in address");
                    p++;
                } else {
                    Mem vm; Type* ty = nullptr;
                    long long c;
                    if (lookup(t[p].s, vm, ty)) {
                        p++;
                        if (vm.rm == 6) { if (b1 == BP || b2 == BP) err("Invalid use of BP"); if (b1 < 0) b1 = BP; else if (b2 < 0) b2 = BP; else err("Too many registers"); }
                        else m.sym = vm.sym;
                        m.disp += vm.disp;
                        if (!size && ty) {
                            Type* et = ty;
                            while (et->kind == TY_ARRAY) et = et->base;
                            size = et->size <= 2 ? et->size : (et->kind == TY_LONG || et->kind == TY_FLOAT || isPtr(et)) ? 4 : et->size;
                            if (isAgg(et)) size = 0;
                        }
                    } else if (constValue(t[p].s, &c)) { m.disp += sign * (int)c; p++; }
                    else err("Undefined symbol '%s'", t[p].s.c_str());
                }
            }
            haveBase = true;
            if (at("+")) { p++; sign = 1; continue; }
            if (at("-")) { p++; sign = -1; continue; }
            if (at("[")) { sign = 1; continue; }
            if (at(".")) { // struct member offsets are not resolved: accept numeric ".N"
                p++;
                if (!done() && t[p].num) { m.disp += (int)t[p].v; p++; continue; }
                err("Structure member references are not supported in inline assembly");
            }
            if (inBracket && at("]")) break;
            break;
        }
    }

    Operand operand() {
        Operand o;
        int size = 0;
        int seg = -1;
        if (at("byte") || at("word") || at("dword") || at("qword") || at("tbyte")) {
            std::string s = toLower(t[p].s); p++;
            size = s == "byte" ? 1 : s == "word" ? 2 : s == "dword" ? 4 : s == "qword" ? 8 : 10;
            eat("ptr");
        }
        if (eat("short")) o.shortJ = true;
        eat("near"); eat("far");
        if (eat("offset")) {
            Mem vm; Type* ty;
            if (done()) err("Operand expected");
            std::string name = t[p].s;
            if (!lookup(name, vm, ty) || vm.rm >= 0) {
                // could be a function
                o.k = O_IMM; o.sym = "_" + name; p++;
            } else { p++; o.k = O_IMM; o.sym = vm.sym; o.imm = vm.disp; }
            long long c;
            if (tryConst(&c)) o.imm += c;
            return o;
        }
        if (eat("seg")) { err("SEG operator is not supported"); }
        if (done()) err("Operand expected");
        std::string s = toLower(t[p].s);
        if (!t[p].num) {
            int r;
            if (p + 1 < t.size() && t[p + 1].s == ":" && (seg = sreg(s)) >= 0) { p += 2; }
            else if ((r = reg16(s)) >= 0) { p++; o.k = O_R16; o.reg = r; return o; }
            else if ((r = reg8(s)) >= 0) { p++; o.k = O_R8; o.reg = r; return o; }
            else if ((r = sreg(s)) >= 0) { p++; o.k = O_SREG; o.reg = r; return o; }
        }
        long long c;
        if (seg < 0 && tryConst(&c)) {
            if (!at("[")) { o.k = O_IMM; o.imm = c; return o; }
            Mem m; m.disp = (int)c;
            bool hb = false; int b1 = -1, b2 = -1;
            addrTerms(m, hb, b1, b2, size, false);
            return finishMem(o, m, b1, b2, size, seg);
        }
        if (seg < 0 && !t[p].num && !at("[")) {
            Mem vm; Type* ty;
            if (!lookup(t[p].s, vm, ty) && !constValue(t[p].s, &c)) {
                // label or function name
                o.k = O_LABEL; o.sym = t[p].s; p++;
                return o;
            }
        }
        Mem m; bool hb = false; int b1 = -1, b2 = -1;
        addrTerms(m, hb, b1, b2, size, false);
        return finishMem(o, m, b1, b2, size, seg);
    }

    Operand finishMem(Operand& o, Mem& m, int b1, int b2, int size, int seg) {
        if (b1 > b2) std::swap(b1, b2);   // order: BX(3) BP(5) SI(6) DI(7)
        int rm;
        if (b1 < 0 && b2 < 0) rm = -1;
        else if (b1 < 0) rm = b2 == BX ? 7 : b2 == BP ? 6 : b2 == SI ? 4 : 5;
        else if (b1 == BX && b2 == SI) rm = 0;
        else if (b1 == BX && b2 == DI) rm = 1;
        else if (b1 == BP && b2 == SI) rm = 2;
        else if (b1 == BP && b2 == DI) rm = 3;
        else err("Invalid combination of base/index registers");
        m.rm = rm;
        m.seg = seg;
        o.k = O_MEM; o.m = m; o.size = size;
        return o;
    }

    int opSize(const Operand& d, const Operand& s) {
        if (d.k == O_R8 || s.k == O_R8) return 1;
        if (d.k == O_R16 || s.k == O_R16 || d.k == O_SREG || s.k == O_SREG) return 2;
        if (d.k == O_MEM && d.size) return d.size;
        if (s.k == O_MEM && s.size) return s.size;
        err("Operand size unknown (use BYTE PTR or WORD PTR)");
    }

    void immOrSym(const Operand& s) {
        if (!s.sym.empty()) a.reloc16(R_ABS16, s.sym, (int)s.imm);
        else a.dw((int)s.imm);
    }

    void alu(int op, Operand d, Operand s) {
        int sz = opSize(d, s);
        if (d.k == O_R16 && s.k == O_R16) { a.aluRR(op, d.reg, s.reg); return; }
        if (d.k == O_R8 && s.k == O_R8) { a.aluRR8(op, d.reg, s.reg); return; }
        if ((d.k == O_R16 || d.k == O_R8) && s.k == O_MEM) { a.prefix(s.m); a.db((op << 3) | (sz == 1 ? 2 : 3)); a.modrm(d.reg, s.m); return; }
        if (d.k == O_MEM && (s.k == O_R16 || s.k == O_R8)) { a.prefix(d.m); a.db((op << 3) | (sz == 1 ? 0 : 1)); a.modrm(s.reg, d.m); return; }
        if (s.k == O_IMM) {
            if (!s.sym.empty()) {
                if (d.k == O_R16) { a.db(0x81); a.modrr(op, d.reg); immOrSym(s); return; }
                if (d.k == O_MEM) { a.prefix(d.m); a.db(0x81); a.modrm(op, d.m); immOrSym(s); return; }
            }
            if (d.k == O_R16) { a.aluRI(op, d.reg, (int)s.imm); return; }
            if (d.k == O_R8) { a.aluRI8(op, d.reg, (int)s.imm & 0xFF); return; }
            if (d.k == O_MEM) { if (sz == 1) a.aluMI8(op, d.m, (int)s.imm & 0xFF); else a.aluMI(op, d.m, (int)s.imm); return; }
        }
        err("Invalid operand combination");
    }

    void mov(Operand d, Operand s) {
        if (d.k == O_SREG) {
            if (s.k == O_R16) { a.movSR(d.reg, s.reg); return; }
            if (s.k == O_MEM) { a.movSM(d.reg, s.m); return; }
            err("Invalid segment register move");
        }
        if (s.k == O_SREG) {
            if (d.k == O_R16) { a.movRS(d.reg, s.reg); return; }
            if (d.k == O_MEM) { a.movMS(d.m, s.reg); return; }
            err("Invalid segment register move");
        }
        int sz = opSize(d, s);
        if (d.k == O_R16 && s.k == O_R16) { a.movRR(d.reg, s.reg); if (d.reg == s.reg) { a.db(0x89); a.modrr(s.reg, d.reg); } return; }
        if (d.k == O_R8 && s.k == O_R8) { a.db(0x88); a.modrr(s.reg, d.reg); return; }
        if (d.k == O_R16 && s.k == O_MEM) { a.movRM(d.reg, s.m); return; }
        if (d.k == O_R8 && s.k == O_MEM) { a.movRM8(d.reg, s.m); return; }
        if (d.k == O_MEM && s.k == O_R16) { a.movMR(d.m, s.reg); return; }
        if (d.k == O_MEM && s.k == O_R8) { a.movMR8(d.m, s.reg); return; }
        if (s.k == O_IMM) {
            if (d.k == O_R16) { a.db(0xB8 + d.reg); immOrSym(s); return; }
            if (d.k == O_R8) { a.movRI8(d.reg, (int)s.imm & 0xFF); return; }
            if (d.k == O_MEM) {
                if (sz == 1) { a.movMI8(d.m, (int)s.imm & 0xFF); return; }
                a.prefix(d.m); a.db(0xC7); a.modrm(0, d.m); immOrSym(s); return;
            }
        }
        err("Invalid operand combination for MOV");
    }

    void unaryF7(int sub, Operand d) {   // inc/dec handled separately
        if (d.k == O_R16) { a.db(0xF7); a.modrr(sub, d.reg); return; }
        if (d.k == O_R8) { a.db(0xF6); a.modrr(sub, d.reg); return; }
        if (d.k == O_MEM) { if (!d.size) err("Operand size unknown"); a.prefix(d.m); a.db(d.size == 1 ? 0xF6 : 0xF7); a.modrm(sub, d.m); return; }
        err("Invalid operand");
    }

    void shift(int sub, Operand d, Operand s) {
        int count = 1;
        bool cl = false;
        if (s.k == O_R8 && s.reg == CL) cl = true;
        else if (s.k == O_IMM) count = (int)s.imm;
        else if (s.k != O_NONE) err("Shift count must be 1 or CL");
        int reps = cl ? 1 : count;
        for (int i = 0; i < reps; i++) {
            int base = cl ? 0xD2 : 0xD0;
            if (d.k == O_R16) { a.db(base | 1); a.modrr(sub, d.reg); }
            else if (d.k == O_R8) { a.db(base); a.modrr(sub, d.reg); }
            else if (d.k == O_MEM) { if (!d.size) err("Operand size unknown"); a.prefix(d.m); a.db(base | (d.size == 1 ? 0 : 1)); a.modrm(sub, d.m); }
            else err("Invalid shift operand");
        }
    }

    void jumpTo(int opcodeKind, Operand d, int cc = 0) {
        // opcodeKind: 0 jmp, 1 jcc, 2 call, 3 loop/jcxz-type (cc = opcode)
        if (d.k == O_LABEL) {
            // C function call
            if (opcodeKind == 2 && !labels.count(d.sym)) { a.call("_" + d.sym); return; }
            int l = labelFor(d.sym);
            if (opcodeKind == 0) { if (d.shortJ) a.jmpShort(l); else a.jmp(l); }
            else if (opcodeKind == 1) { if (d.shortJ) a.jccShort(cc, l); else a.jcc(cc, l); }
            else if (opcodeKind == 3) { a.db(cc); a.fixes.push_back({a.pos(), l, true}); a.db(0); }
            else err("Invalid call target");
            return;
        }
        if (opcodeKind == 0 || opcodeKind == 2) {
            int sub = opcodeKind == 0 ? 4 : 2;
            if (d.k == O_R16) { a.db(0xFF); a.modrr(sub, d.reg); return; }
            if (d.k == O_MEM) { a.prefix(d.m); a.db(0xFF); a.modrm(d.size == 4 ? sub + 1 : sub, d.m); return; }
        }
        err("Invalid jump target");
    }

    std::vector<Operand> operands() {
        std::vector<Operand> ops;
        if (done()) return ops;
        ops.push_back(operand());
        while (eat(",")) ops.push_back(operand());
        if (!done()) err("Extra characters on line: '%s'", t[p].s.c_str());
        return ops;
    }

    void instruction(const std::string& mn0) {
        std::string mn = toLower(mn0);
        static const std::map<std::string, int> simple = {
            {"nop", 0x90}, {"cbw", 0x98}, {"cwd", 0x99}, {"clc", 0xF8}, {"stc", 0xF9}, {"cmc", 0xF5},
            {"cli", 0xFA}, {"sti", 0xFB}, {"cld", 0xFC}, {"std", 0xFD}, {"pushf", 0x9C}, {"popf", 0x9D},
            {"lahf", 0x9F}, {"sahf", 0x9E}, {"hlt", 0xF4}, {"iret", 0xCF}, {"into", 0xCE}, {"xlat", 0xD7}, {"xlatb", 0xD7},
            {"movsb", 0xA4}, {"movsw", 0xA5}, {"cmpsb", 0xA6}, {"cmpsw", 0xA7}, {"stosb", 0xAA}, {"stosw", 0xAB},
            {"lodsb", 0xAC}, {"lodsw", 0xAD}, {"scasb", 0xAE}, {"scasw", 0xAF}, {"daa", 0x27}, {"das", 0x2F},
            {"aaa", 0x37}, {"aas", 0x3F}, {"wait", 0x9B}, {"fwait", 0x9B}, {"lock", 0xF0},
            {"rep", 0xF3}, {"repe", 0xF3}, {"repz", 0xF3}, {"repne", 0xF2}, {"repnz", 0xF2}, {"retf", 0xCB}};
        static const std::map<std::string, int> aluOps = {{"add", 0}, {"or", 1}, {"adc", 2}, {"sbb", 3}, {"and", 4}, {"sub", 5}, {"xor", 6}, {"cmp", 7}};
        static const std::map<std::string, int> shifts = {{"rol", 0}, {"ror", 1}, {"rcl", 2}, {"rcr", 3}, {"shl", 4}, {"sal", 4}, {"shr", 5}, {"sar", 7}};
        static const std::map<std::string, int> jccs = {
            {"jo", C_O}, {"jno", C_NO}, {"jb", C_B}, {"jc", C_B}, {"jnae", C_B}, {"jae", C_AE}, {"jnb", C_AE}, {"jnc", C_AE},
            {"je", C_E}, {"jz", C_E}, {"jne", C_NE}, {"jnz", C_NE}, {"jbe", C_BE}, {"jna", C_BE}, {"ja", C_A}, {"jnbe", C_A},
            {"js", C_S}, {"jns", C_NS}, {"jp", C_P}, {"jpe", C_P}, {"jnp", C_NP}, {"jpo", C_NP}, {"jl", C_L}, {"jnge", C_L},
            {"jge", C_GE}, {"jnl", C_GE}, {"jle", C_LE}, {"jng", C_LE}, {"jg", C_G}, {"jnle", C_G}};
        static const std::map<std::string, std::vector<int>> fpuSimple = {
            {"fninit", {0xDB, 0xE3}}, {"fldz", {0xD9, 0xEE}}, {"fld1", {0xD9, 0xE8}}, {"fldpi", {0xD9, 0xEB}},
            {"fchs", {0xD9, 0xE0}}, {"fabs", {0xD9, 0xE1}}, {"fsqrt", {0xD9, 0xFA}}, {"frndint", {0xD9, 0xFC}},
            {"ftst", {0xD9, 0xE4}}, {"fxch", {0xD9, 0xC9}}, {"fcompp", {0xDE, 0xD9}}, {"faddp", {0xDE, 0xC1}},
            {"fmulp", {0xDE, 0xC9}}, {"fsubp", {0xDE, 0xE9}}, {"fsubrp", {0xDE, 0xE1}}, {"fdivp", {0xDE, 0xF9}},
            {"fdivrp", {0xDE, 0xF1}}, {"fpatan", {0xD9, 0xF3}}, {"fptan", {0xD9, 0xF2}}, {"fyl2x", {0xD9, 0xF1}},
            {"f2xm1", {0xD9, 0xF0}}, {"fscale", {0xD9, 0xFD}}, {"fprem", {0xD9, 0xF8}}, {"fldl2e", {0xD9, 0xEA}},
            {"fldln2", {0xD9, 0xED}}, {"fldlg2", {0xD9, 0xEC}}, {"fldl2t", {0xD9, 0xE9}}, {"fxtract", {0xD9, 0xF4}}};
        if (mn == "finit") { a.fpu2(0xDB, 0xE3); return; }
        auto fs = fpuSimple.find(mn);
        if (fs != fpuSimple.end()) { operands(); a.fpu2(fs->second[0], fs->second[1]); return; }
        auto si = simple.find(mn);
        if (si != simple.end()) {
            a.db(si->second);
            // prefix followed by a string instruction on the same line
            if (!done() && (si->second == 0xF3 || si->second == 0xF2 || si->second == 0xF0)) { std::string n = t[p].s; p++; instruction(n); }
            return;
        }
        auto ai = aluOps.find(mn);
        if (ai != aluOps.end()) { auto o = operands(); if (o.size() != 2) err("Two operands expected"); alu(ai->second, o[0], o[1]); return; }
        auto sh = shifts.find(mn);
        if (sh != shifts.end()) { auto o = operands(); if (o.empty()) err("Operand expected"); shift(sh->second, o[0], o.size() > 1 ? o[1] : Operand()); return; }
        auto jc = jccs.find(mn);
        if (jc != jccs.end()) { auto o = operands(); if (o.size() != 1) err("Jump target expected"); jumpTo(1, o[0], jc->second); return; }
        if (mn == "mov") { auto o = operands(); if (o.size() != 2) err("Two operands expected"); mov(o[0], o[1]); return; }
        if (mn == "test") {
            auto o = operands(); if (o.size() != 2) err("Two operands expected");
            Operand d = o[0], s = o[1];
            if (d.k == O_MEM && (s.k == O_R16 || s.k == O_R8)) std::swap(d, s);
            if (d.k == O_R16 && s.k == O_R16) { a.test(d.reg, s.reg); return; }
            if (d.k == O_R8 && s.k == O_R8) { a.db(0x84); a.modrr(s.reg, d.reg); return; }
            if ((d.k == O_R16 || d.k == O_R8) && s.k == O_MEM) { a.prefix(s.m); a.db(d.k == O_R8 ? 0x84 : 0x85); a.modrm(d.reg, s.m); return; }
            if (s.k == O_IMM) {
                int sz = d.k == O_R8 ? 1 : d.k == O_R16 ? 2 : d.size;
                if (!sz) err("Operand size unknown");
                if (d.k == O_R16 || d.k == O_R8) { a.db(sz == 1 ? 0xF6 : 0xF7); a.modrr(0, d.reg); }
                else { a.prefix(d.m); a.db(sz == 1 ? 0xF6 : 0xF7); a.modrm(0, d.m); }
                if (sz == 1) a.db((int)s.imm); else a.dw((int)s.imm);
                return;
            }
            err("Invalid operands for TEST");
        }
        if (mn == "inc" || mn == "dec") {
            auto o = operands(); if (o.size() != 1) err("One operand expected");
            int sub = mn == "inc" ? 0 : 1;
            if (o[0].k == O_R16) { if (sub == 0) a.inc(o[0].reg); else a.dec(o[0].reg); return; }
            if (o[0].k == O_R8) { a.db(0xFE); a.modrr(sub, o[0].reg); return; }
            if (o[0].k == O_MEM) { if (!o[0].size) err("Operand size unknown"); a.prefix(o[0].m); a.db(o[0].size == 1 ? 0xFE : 0xFF); a.modrm(sub, o[0].m); return; }
            err("Invalid operand");
        }
        static const std::map<std::string, int> f7 = {{"not", 2}, {"neg", 3}, {"mul", 4}, {"imul", 5}, {"div", 6}, {"idiv", 7}};
        auto fi = f7.find(mn);
        if (fi != f7.end()) { auto o = operands(); if (o.size() != 1) err("One operand expected"); unaryF7(fi->second, o[0]); return; }
        if (mn == "push" || mn == "pop") {
            auto o = operands();
            bool push = mn == "push";
            for (auto& x : o) {
                if (x.k == O_R16) { if (push) a.push(x.reg); else a.pop(x.reg); }
                else if (x.k == O_SREG) { if (push) a.pushS(x.reg); else a.popS(x.reg); }
                else if (x.k == O_MEM) { if (push) a.pushM(x.m); else a.popM(x.m); }
                else if (x.k == O_IMM && push) err("PUSH immediate requires an 80186 (use a register)");
                else err("Invalid operand for %s", mn.c_str());
            }
            return;
        }
        if (mn == "xchg") {
            auto o = operands(); if (o.size() != 2) err("Two operands expected");
            Operand d = o[0], s = o[1];
            if (d.k == O_MEM) std::swap(d, s);
            if (d.k == O_R16 && s.k == O_R16) { if (d.reg == AX) a.xchgAX(s.reg); else if (s.reg == AX) a.xchgAX(d.reg); else { a.db(0x87); a.modrr(d.reg, s.reg); } return; }
            if (d.k == O_R8 && s.k == O_R8) { a.db(0x86); a.modrr(d.reg, s.reg); return; }
            if ((d.k == O_R16 || d.k == O_R8) && s.k == O_MEM) { a.prefix(s.m); a.db(d.k == O_R8 ? 0x86 : 0x87); a.modrm(d.reg, s.m); return; }
            err("Invalid operands for XCHG");
        }
        if (mn == "lea" || mn == "les" || mn == "lds") {
            auto o = operands(); if (o.size() != 2 || o[0].k != O_R16 || o[1].k != O_MEM) err("Invalid operands for %s", mn.c_str());
            if (mn == "lea") a.lea(o[0].reg, o[1].m); else if (mn == "les") a.les(o[0].reg, o[1].m); else a.lds(o[0].reg, o[1].m);
            return;
        }
        if (mn == "int") { auto o = operands(); if (o.size() != 1 || o[0].k != O_IMM) err("Interrupt number expected"); a.int_((int)o[0].imm & 0xFF); return; }
        if (mn == "ret" || mn == "retn") { auto o = operands(); a.ret(o.empty() ? 0 : (int)o[0].imm); return; }
        if (mn == "in") {
            auto o = operands(); if (o.size() != 2) err("Two operands expected");
            bool w = o[0].k == O_R16;
            if (o[1].k == O_R16 && o[1].reg == DX) a.db(w ? 0xED : 0xEC);
            else if (o[1].k == O_IMM) { a.db(w ? 0xE5 : 0xE4); a.db((int)o[1].imm); }
            else err("Invalid IN operand");
            return;
        }
        if (mn == "out") {
            auto o = operands(); if (o.size() != 2) err("Two operands expected");
            bool w = o[1].k == O_R16;
            if (o[0].k == O_R16 && o[0].reg == DX) a.db(w ? 0xEF : 0xEE);
            else if (o[0].k == O_IMM) { a.db(w ? 0xE7 : 0xE6); a.db((int)o[0].imm); }
            else err("Invalid OUT operand");
            return;
        }
        if (mn == "jmp") { auto o = operands(); if (o.size() != 1) err("Jump target expected"); jumpTo(0, o[0]); return; }
        if (mn == "call") { auto o = operands(); if (o.size() != 1) err("Call target expected"); jumpTo(2, o[0]); return; }
        if (mn == "loop" || mn == "loope" || mn == "loopz" || mn == "loopne" || mn == "loopnz" || mn == "jcxz") {
            auto o = operands(); if (o.size() != 1) err("Jump target expected");
            int opc = mn == "loop" ? 0xE2 : (mn == "loope" || mn == "loopz") ? 0xE1 : mn == "jcxz" ? 0xE3 : 0xE0;
            jumpTo(3, o[0], opc);
            return;
        }
        if (mn == "db" || mn == "dw") {
            while (!done()) {
                long long v;
                if (p < t.size() && (t[p].s[0] == '\'' || t[p].s[0] == '"') && t[p].s.size() > 3 && mn == "db") {
                    std::string body = t[p].s.substr(1, t[p].s.size() - 2);
                    for (char c : body) a.db(c);
                    p++;
                } else if (tryConst(&v)) { if (mn == "db") a.db((int)v); else a.dw((int)v); }
                else err("Constant expected");
                if (!eat(",")) break;
            }
            return;
        }
        // x87 memory forms
        if (mn[0] == 'f') {
            auto o = operands();
            auto memOp = [&](int sz4, int sz8, int sz10, int reg4, int reg8, int reg10) {
                if (o.size() != 1 || o[0].k != O_MEM) err("Memory operand expected");
                int sz = o[0].size ? o[0].size : 8;
                if (sz == 4 && sz4) a.fpuM(sz4, reg4, o[0].m);
                else if (sz == 8 && sz8) a.fpuM(sz8, reg8, o[0].m);
                else if (sz == 10 && sz10) a.fpuM(sz10, reg10, o[0].m);
                else err("Invalid operand size");
            };
            if (mn == "fld") { if (o.size() == 1 && o[0].k == O_LABEL) err("FLD ST(i) not supported"); memOp(0xD9, 0xDD, 0xDB, 0, 0, 5); return; }
            if (mn == "fstp") { memOp(0xD9, 0xDD, 0xDB, 3, 3, 7); return; }
            if (mn == "fst") { memOp(0xD9, 0xDD, 0, 2, 2, 0); return; }
            if (mn == "fild") { if (o.size() != 1 || o[0].k != O_MEM) err("Memory operand expected"); int sz = o[0].size ? o[0].size : 2; if (sz == 2) a.fpuM(0xDF, 0, o[0].m); else if (sz == 4) a.fpuM(0xDB, 0, o[0].m); else a.fpuM(0xDF, 5, o[0].m); return; }
            if (mn == "fistp") { if (o.size() != 1 || o[0].k != O_MEM) err("Memory operand expected"); int sz = o[0].size ? o[0].size : 2; if (sz == 2) a.fpuM(0xDF, 3, o[0].m); else if (sz == 4) a.fpuM(0xDB, 3, o[0].m); else a.fpuM(0xDF, 7, o[0].m); return; }
            if (mn == "fist") { if (o.size() != 1 || o[0].k != O_MEM) err("Memory operand expected"); int sz = o[0].size ? o[0].size : 2; if (sz == 2) a.fpuM(0xDF, 2, o[0].m); else a.fpuM(0xDB, 2, o[0].m); return; }
            static const std::map<std::string, int> arith = {{"fadd", 0}, {"fmul", 1}, {"fcom", 2}, {"fcomp", 3}, {"fsub", 4}, {"fsubr", 5}, {"fdiv", 6}, {"fdivr", 7}};
            auto ar = arith.find(mn);
            if (ar != arith.end()) { memOp(0xD8, 0xDC, 0, ar->second, ar->second, 0); return; }
            if (mn == "fstsw" || mn == "fnstsw") { if (o.size() != 1 || o[0].k != O_MEM) err("Memory operand expected"); if (mn == "fstsw") a.fw(); a.prefix(o[0].m); a.db(0xDD); a.modrm(7, o[0].m); return; }
            if (mn == "fstcw" || mn == "fnstcw") { if (o.size() != 1 || o[0].k != O_MEM) err("Memory operand expected"); a.fstcw(o[0].m); return; }
            if (mn == "fldcw") { if (o.size() != 1 || o[0].k != O_MEM) err("Memory operand expected"); a.fldcw(o[0].m); return; }
        }
        err("Unknown or unsupported instruction '%s'", mn0.c_str());
    }

    void line(const std::string& text) {
        t = lexLine(text, loc);
        p = 0;
        if (t.empty()) return;
        // labels: "name:" (but not segment overrides, which only appear inside operands)
        while (t.size() >= p + 2 && !t[p].num && t[p + 1].s == ":" && sreg(toLower(t[p].s)) < 0) {
            a.bind(labelFor(t[p].s));
            p += 2;
            if (done()) return;
        }
        if (t[p].s == "@" && p + 1 < t.size()) { /* local label syntax */ }
        std::string mn = t[p].s;
        p++;
        instruction(mn);
    }
};

} // namespace

std::vector<uint8_t> assembleInline(const std::string& text, Node* n, std::function<bool(const std::string&, Mem&, Type*&)> lookup,
                                    std::vector<Reloc>& relocs, int basePos) {
    (void)basePos;
    InlineAsm ia;
    ia.loc = n->loc;
    ia.lookup = lookup;
    ia.node = n;
    size_t s = 0;
    int lineNo = 0;
    while (s < text.size()) {
        size_t e = text.find('\n', s);
        if (e == std::string::npos) e = text.size();
        ia.loc.line = n->loc.line + lineNo;
        ia.line(text.substr(s, e - s));
        s = e + 1;
        lineNo++;
    }
    for (auto& l : ia.labels) if (ia.a.labels[l.second] < 0) errorAt(n->loc, "Inline assembly: undefined label '%s' (jumps to C labels are not supported)", l.first.c_str());
    ia.a.finish();
    relocs = ia.a.relocs;
    return ia.a.b;
}
