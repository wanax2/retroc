// x64.h - x86-64 machine code assembler
#pragma once
#include "obj.h"

enum R64 { RAX = 0, RCX, RDX, RBX, RSP_, RBP_, RSI_, RDI_, R8, R9, R10, R11, R12, R13, R14, R15 };

// memory operand: [base + disp] or [rip + sym + disp]
struct M64 {
    int base = -1;
    int disp = 0;
    std::string sym;
    static M64 at(int base, int disp = 0) { M64 m; m.base = base; m.disp = disp; return m; }
    static M64 rip(const std::string& s, int disp = 0) { M64 m; m.sym = s; m.disp = disp; return m; }
};

class Asm64 {
public:
    std::vector<uint8_t> b;
    std::vector<Reloc> relocs;
    std::vector<int> labels;
    struct Fix { int pos; int label; };
    std::vector<Fix> fixes;

    int pos() const { return (int)b.size(); }
    void db(int v) { b.push_back((uint8_t)v); }
    void dd(uint32_t v) { for (int i = 0; i < 4; i++) db((v >> (8 * i)) & 0xFF); }
    void dq(uint64_t v) { for (int i = 0; i < 8; i++) db((int)((v >> (8 * i)) & 0xFF)); }
    int newLabel() { labels.push_back(-1); return (int)labels.size() - 1; }
    void bind(int l) { labels[l] = pos(); }

    // ---------------------------------------------------------------- encoding core
    // prefix: 0 or 0x66/0xF2/0xF3; w: REX.W; opcode bytes; reg field; rm (register or memory)
    void enc(int prefix, bool w, std::initializer_list<int> opc, int reg, int rmReg, const M64* m, int immBytes, bool byteRegs = false) {
        if (prefix) db(prefix);
        int rex = 0x40 | (w ? 8 : 0) | ((reg & 8) ? 4 : 0);
        if (m) { if (m->base >= 8) rex |= 1; }
        else if (rmReg & 8) rex |= 1;
        bool needRex = rex != 0x40 || (byteRegs && ((reg >= 4 && reg < 8) || (!m && rmReg >= 4 && rmReg < 8)));
        if (needRex) db(rex);
        for (int o : opc) db(o);
        if (!m) { db(0xC0 | ((reg & 7) << 3) | (rmReg & 7)); return; }
        if (m->base < 0) {
            db(0x05 | ((reg & 7) << 3));
            relocs.push_back({pos(), R_REL32, m->sym, m->disp - immBytes});
            dd(0);
            return;
        }
        int bl = m->base & 7;
        int mod;
        if (m->disp == 0 && bl != 5) mod = 0;
        else if (m->disp >= -128 && m->disp <= 127) mod = 1;
        else mod = 2;
        db((mod << 6) | ((reg & 7) << 3) | bl);
        if (bl == 4) db(0x24);
        if (mod == 1) db(m->disp & 0xFF);
        else if (mod == 2) dd((uint32_t)m->disp);
    }
    static int pfx(int size) { return size == 2 ? 0x66 : 0; }

    // ---------------------------------------------------------------- integer moves
    void movRR(int size, int d, int s) {           // mov d, s
        if (size == 1) enc(0, false, {0x88}, s, d, nullptr, 0, true);
        else enc(pfx(size), size == 8, {0x89}, s, d, nullptr, 0);
    }
    void load(int size, int d, const M64& m) {     // mov d, [m]
        if (size == 1) enc(0, false, {0x8A}, d, 0, &m, 0, true);
        else enc(pfx(size), size == 8, {0x8B}, d, 0, &m, 0);
    }
    void store(int size, const M64& m, int s) {    // mov [m], s
        if (size == 1) enc(0, false, {0x88}, s, 0, &m, 0, true);
        else enc(pfx(size), size == 8, {0x89}, s, 0, &m, 0);
    }
    // sign/zero extending loads into a 64-bit register
    void loadExt(int d, const M64& m, int size, bool sign) {
        if (size == 1) enc(0, true, {0x0F, sign ? 0xBE : 0xB6}, d, 0, &m, 0);
        else if (size == 2) enc(0, true, {0x0F, sign ? 0xBF : 0xB7}, d, 0, &m, 0);
        else if (size == 4) { if (sign) enc(0, true, {0x63}, d, 0, &m, 0); else load(4, d, m); }
        else load(8, d, m);
    }
    // extend the low 'size' bytes of register r to 64 bits
    void extend(int r, int size, bool sign) {
        if (size == 1) enc(0, true, {0x0F, sign ? 0xBE : 0xB6}, r, r, nullptr, 0, true);
        else if (size == 2) enc(0, true, {0x0F, sign ? 0xBF : 0xB7}, r, r, nullptr, 0);
        else if (size == 4) { if (sign) enc(0, true, {0x63}, r, r, nullptr, 0); else movRR(4, r, r); }
    }
    void movImm(int r, long long v) {
        if (v >= 0 && v <= 0xFFFFFFFFLL) {
            if (r & 8) db(0x41);
            db(0xB8 + (r & 7)); dd((uint32_t)v);
        } else if (v >= INT32_MIN && v <= INT32_MAX) {
            enc(0, true, {0xC7}, 0, r, nullptr, 0); dd((uint32_t)v);
        } else {
            db(0x48 | ((r & 8) ? 1 : 0)); db(0xB8 + (r & 7)); dq((uint64_t)v);
        }
    }
    void storeImm(int size, const M64& m, int v) {
        if (size == 1) { enc(0, false, {0xC6}, 0, 0, &m, 1); db(v); }
        else if (size == 2) { enc(0x66, false, {0xC7}, 0, 0, &m, 2); db(v); db(v >> 8); }
        else { enc(0, size == 8, {0xC7}, 0, 0, &m, 4); dd((uint32_t)v); }
    }
    void lea(int d, const M64& m) { enc(0, true, {0x8D}, d, 0, &m, 0); }
    void leaSym(int d, const std::string& sym, int add = 0) { M64 m = M64::rip(sym, add); lea(d, m); }

    // ---------------------------------------------------------------- arithmetic
    // op: 0 add 1 or 2 adc 3 sbb 4 and 5 sub 6 xor 7 cmp
    void alu(int op, int size, int d, int s) { enc(pfx(size), size == 8, {(op << 3) | (size == 1 ? 0 : 1)}, s, d, nullptr, 0, size == 1); }
    void aluImm(int op, int size, int d, int v) {
        if (v >= -128 && v <= 127) { enc(pfx(size), size == 8, {0x83}, op, d, nullptr, 0); db(v & 0xFF); }
        else { enc(pfx(size), size == 8, {0x81}, op, d, nullptr, 0); if (size == 2) { db(v); db(v >> 8); } else dd((uint32_t)v); }
    }
    void aluM(int op, int size, int d, const M64& m) { enc(pfx(size), size == 8, {(op << 3) | 3}, d, 0, &m, 0); }
    void test(int size, int a, int s) { enc(pfx(size), size == 8, {size == 1 ? 0x84 : 0x85}, s, a, nullptr, 0, size == 1); }
    void unary(int sub, int size, int r) { enc(pfx(size), size == 8, {0xF7}, sub, r, nullptr, 0); }   // 2 not 3 neg 4 mul 5 imul 6 div 7 idiv
    void imul(int size, int d, int s) { enc(pfx(size), size == 8, {0x0F, 0xAF}, d, s, nullptr, 0); }
    void shiftCL(int sub, int size, int r) { enc(pfx(size), size == 8, {0xD3}, sub, r, nullptr, 0); }   // 4 shl 5 shr 7 sar
    void shiftImm(int sub, int size, int r, int n) { enc(pfx(size), size == 8, {0xC1}, sub, r, nullptr, 0); db(n); }
    void cwdq(int size) { if (size == 2) { db(0x66); db(0x99); } else if (size == 4) db(0x99); else { db(0x48); db(0x99); } }
    void setcc(int cc, int r) { enc(0, false, {0x0F, 0x90 + cc}, 0, r, nullptr, 0, true); }
    void push(int r) { if (r & 8) db(0x41); db(0x50 + (r & 7)); }
    void pop(int r) { if (r & 8) db(0x41); db(0x58 + (r & 7)); }
    void incM(int size, const M64& m, int sub) { enc(pfx(size), size == 8, {size == 1 ? 0xFE : 0xFF}, sub, 0, &m, 0); }

    // ---------------------------------------------------------------- control flow
    void jmp(int label) { db(0xE9); fixes.push_back({pos(), label}); dd(0); }
    void jcc(int cc, int label) { db(0x0F); db(0x80 + cc); fixes.push_back({pos(), label}); dd(0); }
    void call(const std::string& sym) { db(0xE8); relocs.push_back({pos(), R_REL32, sym, 0}); dd(0); }
    void callR(int r) { enc(0, false, {0xFF}, 2, r, nullptr, 0); }
    void jmpR(int r) { enc(0, false, {0xFF}, 4, r, nullptr, 0); }
    void ret() { db(0xC3); }

    // ---------------------------------------------------------------- SSE2
    // sz: 4 float (F3 prefix) or 8 double (F2 prefix)
    void movsLoad(int sz, int x, const M64& m) { enc(sz == 4 ? 0xF3 : 0xF2, false, {0x0F, 0x10}, x, 0, &m, 0); }
    void movsStore(int sz, const M64& m, int x) { enc(sz == 4 ? 0xF3 : 0xF2, false, {0x0F, 0x11}, x, 0, &m, 0); }
    void sseOp(int op, int sz, int d, int s) { enc(sz == 4 ? 0xF3 : 0xF2, false, {0x0F, op}, d, s, nullptr, 0); }  // 58 add 59 mul 5C sub 5E div 51 sqrt
    void ucomis(int sz, int a, int b2) { enc(sz == 4 ? 0 : 0x66, false, {0x0F, 0x2E}, a, b2, nullptr, 0); }
    void cvtsi2s(int sz, int x, int r, bool from64) { enc(sz == 4 ? 0xF3 : 0xF2, from64, {0x0F, 0x2A}, x, r, nullptr, 0); }
    void cvtts2si(int sz, int r, int x, bool to64) { enc(sz == 4 ? 0xF3 : 0xF2, to64, {0x0F, 0x2C}, r, x, nullptr, 0); }
    void cvtss2sd(int d, int s) { enc(0xF3, false, {0x0F, 0x5A}, d, s, nullptr, 0); }
    void cvtsd2ss(int d, int s) { enc(0xF2, false, {0x0F, 0x5A}, d, s, nullptr, 0); }
    void movqXR(int x, int r) { enc(0x66, true, {0x0F, 0x6E}, x, r, nullptr, 0); }   // xmm <- r64
    void movqRX(int r, int x) { enc(0x66, true, {0x0F, 0x7E}, x, r, nullptr, 0); }   // r64 <- xmm
    void movdXR(int x, int r) { enc(0x66, false, {0x0F, 0x6E}, x, r, nullptr, 0); }  // xmm <- r32
    void movdRX(int r, int x) { enc(0x66, false, {0x0F, 0x7E}, x, r, nullptr, 0); }  // r32 <- xmm
    void movapd(int d, int s) { enc(0x66, false, {0x0F, 0x28}, d, s, nullptr, 0); }
    void xorps(int d, int s) { enc(0, false, {0x0F, 0x57}, d, s, nullptr, 0); }

    void repMovsb() { db(0xF3); db(0xA4); }
    void repStosb() { db(0xF3); db(0xAA); }

    void finish() {
        for (auto& f : fixes) {
            int t = labels[f.label];
            if (t < 0) throw CompileError("Internal: unbound label (x64)");
            int d = t - (f.pos + 4);
            for (int i = 0; i < 4; i++) b[f.pos + i] = (uint8_t)(d >> (8 * i));
        }
    }
};
