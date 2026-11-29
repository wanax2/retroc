// cpu86.h - 8086/80186 CPU with an 8087 FPU, used by the IDE's DOS debugger
#pragma once
#include <cstdint>
#include <cstring>
#include <functional>

namespace emu {

enum { AX = 0, CX, DX, BX, SP, BP, SI, DI };
enum { ES = 0, CS, SS, DS };
enum Flag : uint16_t { F_CF = 1, F_PF = 4, F_AF = 0x10, F_ZF = 0x40, F_SF = 0x80, F_TF = 0x100, F_IF = 0x200, F_DF = 0x400, F_OF = 0x800 };

const uint32_t MEM_SIZE = 0x110000;   // 1 MB + 64 KB (A20 is treated as off: addresses wrap at 1 MB)

struct Fpu {
    long double st[8];
    int top = 0;
    uint16_t cw = 0x037F, sw = 0, tag = 0xFFFF;
    long double& r(int i) { return st[(top + i) & 7]; }
    bool empty(int i) const { return ((tag >> (((top + i) & 7) * 2)) & 3) == 3; }
    void setTag(int phys, int t) { tag = (uint16_t)((tag & ~(3 << (phys * 2))) | (t << (phys * 2))); }
    void push(long double v) { top = (top - 1) & 7; st[top] = v; setTag(top, 0); }
    void pop() { setTag(top, 3); top = (top + 1) & 7; }
    uint16_t status() const { return (uint16_t)((sw & ~0x3800) | (top << 11)); }
    void reset() { top = 0; cw = 0x037F; sw = 0; tag = 0xFFFF; for (auto& v : st) v = 0; }
};

class Cpu {
public:
    uint8_t* mem = nullptr;               // MEM_SIZE bytes
    uint16_t r[8] = {0};                  // AX CX DX BX SP BP SI DI
    uint16_t s[4] = {0};                  // ES CS SS DS
    uint16_t ip = 0, flags = 0x0002;
    Fpu fpu;
    uint64_t icount = 0;                  // instructions executed

    // services: the BIOS / DOS layer handles "F1 nn" traps placed in its ROM stubs
    std::function<void(int)> trap;
    std::function<uint8_t(uint16_t)> portIn;
    std::function<void(uint16_t, uint8_t)> portOut;

    enum Stop { RUNNING = 0, HALTED, BAD_OPCODE, TRAPPED_STOP };
    Stop stop = RUNNING;                  // set by step() or by a trap handler
    uint16_t faultCS = 0, faultIP = 0;

    // 8-bit registers: AL CL DL BL AH CH DH BH
    uint8_t r8(int n) const { return n < 4 ? (uint8_t)r[n] : (uint8_t)(r[n - 4] >> 8); }
    void setR8(int n, uint8_t v) { if (n < 4) r[n] = (uint16_t)((r[n] & 0xFF00) | v); else r[n - 4] = (uint16_t)((r[n - 4] & 0x00FF) | (v << 8)); }

    static uint32_t lin(uint16_t seg, uint16_t off) { return (((uint32_t)seg << 4) + off) & 0xFFFFF; }
    uint8_t rb(uint16_t seg, uint16_t off) const { return mem[lin(seg, off)]; }
    uint16_t rw(uint16_t seg, uint16_t off) const { return (uint16_t)(mem[lin(seg, off)] | (mem[lin(seg, (uint16_t)(off + 1))] << 8)); }
    void wb(uint16_t seg, uint16_t off, uint8_t v) { uint32_t a = lin(seg, off); if (a < 0xF0000) mem[a] = v; }
    void ww(uint16_t seg, uint16_t off, uint16_t v) { wb(seg, off, (uint8_t)v); wb(seg, (uint16_t)(off + 1), (uint8_t)(v >> 8)); }
    void push(uint16_t v) { r[SP] -= 2; ww(s[SS], r[SP], v); }
    uint16_t pop() { uint16_t v = rw(s[SS], r[SP]); r[SP] += 2; return v; }

    bool flag(uint16_t f) const { return (flags & f) != 0; }
    void setFlag(uint16_t f, bool on) { if (on) flags |= f; else flags &= ~f; }

    // execute one instruction (prefixes included); returns false if the CPU stopped
    bool step();
    // raise an interrupt (as the INT instruction does)
    void interrupt(int n);

private:
    // decoding state of the current instruction
    int segOverride = -1;
    int rep = 0;                          // 0, 0xF2, 0xF3
    uint16_t startIP = 0;
    // modrm
    int mod = 0, reg = 0, rm = 0;
    uint16_t eaSeg = 0, eaOff = 0;
    bool eaIsReg = false;

    uint8_t fetch8() { uint8_t v = rb(s[CS], ip); ip++; return v; }
    uint16_t fetch16() { uint16_t v = rw(s[CS], ip); ip += 2; return v; }
    void decodeModrm();
    uint8_t getRM8() { return eaIsReg ? r8(rm) : rb(eaSeg, eaOff); }
    uint16_t getRM16() { return eaIsReg ? r[rm] : rw(eaSeg, eaOff); }
    void setRM8(uint8_t v) { if (eaIsReg) setR8(rm, v); else wb(eaSeg, eaOff, v); }
    void setRM16(uint16_t v) { if (eaIsReg) r[rm] = v; else ww(eaSeg, eaOff, v); }
    uint16_t defSeg(int d) const { return segOverride >= 0 ? s[segOverride] : s[d]; }

    // arithmetic with flags
    void szp8(uint8_t v);
    void szp16(uint16_t v);
    uint8_t alu8(int op, uint8_t a, uint8_t b);
    uint16_t alu16(int op, uint16_t a, uint16_t b);
    uint8_t inc8(uint8_t v, int d);
    uint16_t inc16(uint16_t v, int d);
    uint8_t shift8(int op, uint8_t v, int cnt);
    uint16_t shift16(int op, uint16_t v, int cnt);
    void grp3_8();
    void grp3_16();
    bool divide8(bool sign, uint8_t d);
    bool divide16(bool sign, uint16_t d);
    void stringOp(uint8_t op);
    bool cond(int cc) const;
    void esc(uint8_t op);
    void badOpcode();
};

} // namespace emu
