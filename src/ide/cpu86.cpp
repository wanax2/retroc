// cpu86.cpp - 8086/80186 instruction set and the 8087 coprocessor
#include "cpu86.h"
#include <cmath>
#include <cfloat>

static_assert(LDBL_MANT_DIG == 64, "the 8087 emulation needs an x87 long double (80-bit)");

namespace emu {

static uint8_t parityTable[256];
static bool parityInit = [] {
    for (int i = 0; i < 256; i++) {
        int b = 0;
        for (int k = 0; k < 8; k++) b += (i >> k) & 1;
        parityTable[i] = (b & 1) ? 0 : F_PF;
    }
    return true;
}();

void Cpu::szp8(uint8_t v) {
    flags &= ~(F_SF | F_ZF | F_PF);
    if (v & 0x80) flags |= F_SF;
    if (!v) flags |= F_ZF;
    flags |= parityTable[v];
}

void Cpu::szp16(uint16_t v) {
    flags &= ~(F_SF | F_ZF | F_PF);
    if (v & 0x8000) flags |= F_SF;
    if (!v) flags |= F_ZF;
    flags |= parityTable[v & 0xFF];
}

uint8_t Cpu::alu8(int op, uint8_t a, uint8_t b) {
    unsigned res;
    int c = flag(F_CF) ? 1 : 0;
    switch (op) {
    case 0: case 2: {   // ADD ADC
        if (op == 0) c = 0;
        res = (unsigned)a + b + c;
        flags &= ~(F_CF | F_AF | F_OF);
        if (res > 0xFF) flags |= F_CF;
        if ((a ^ b ^ res) & 0x10) flags |= F_AF;
        if ((a ^ res) & (b ^ res) & 0x80) flags |= F_OF;
        break;
    }
    case 3: case 5: case 7: {   // SBB SUB CMP
        if (op != 3) c = 0;
        res = (unsigned)a - b - c;
        flags &= ~(F_CF | F_AF | F_OF);
        if ((int)a - (int)b - c < 0) flags |= F_CF;
        if ((a ^ b ^ res) & 0x10) flags |= F_AF;
        if ((a ^ b) & (a ^ res) & 0x80) flags |= F_OF;
        break;
    }
    case 1: res = a | b; flags &= ~(F_CF | F_OF | F_AF); break;
    case 4: res = a & b; flags &= ~(F_CF | F_OF | F_AF); break;
    default: res = a ^ b; flags &= ~(F_CF | F_OF | F_AF); break;
    }
    szp8((uint8_t)res);
    return (uint8_t)res;
}

uint16_t Cpu::alu16(int op, uint16_t a, uint16_t b) {
    unsigned res;
    int c = flag(F_CF) ? 1 : 0;
    switch (op) {
    case 0: case 2: {
        if (op == 0) c = 0;
        res = (unsigned)a + b + c;
        flags &= ~(F_CF | F_AF | F_OF);
        if (res > 0xFFFF) flags |= F_CF;
        if ((a ^ b ^ res) & 0x10) flags |= F_AF;
        if ((a ^ res) & (b ^ res) & 0x8000) flags |= F_OF;
        break;
    }
    case 3: case 5: case 7: {
        if (op != 3) c = 0;
        res = (unsigned)a - b - c;
        flags &= ~(F_CF | F_AF | F_OF);
        if ((int)a - (int)b - c < 0) flags |= F_CF;
        if ((a ^ b ^ res) & 0x10) flags |= F_AF;
        if ((a ^ b) & (a ^ res) & 0x8000) flags |= F_OF;
        break;
    }
    case 1: res = a | b; flags &= ~(F_CF | F_OF | F_AF); break;
    case 4: res = a & b; flags &= ~(F_CF | F_OF | F_AF); break;
    default: res = a ^ b; flags &= ~(F_CF | F_OF | F_AF); break;
    }
    szp16((uint16_t)res);
    return (uint16_t)res;
}

uint8_t Cpu::inc8(uint8_t v, int d) {
    uint8_t res = (uint8_t)(v + d);
    flags &= ~(F_AF | F_OF);
    if (d > 0) { if (v == 0x7F) flags |= F_OF; if ((v & 0xF) == 0xF) flags |= F_AF; }
    else { if (v == 0x80) flags |= F_OF; if ((v & 0xF) == 0) flags |= F_AF; }
    szp8(res);
    return res;
}

uint16_t Cpu::inc16(uint16_t v, int d) {
    uint16_t res = (uint16_t)(v + d);
    flags &= ~(F_AF | F_OF);
    if (d > 0) { if (v == 0x7FFF) flags |= F_OF; if ((v & 0xF) == 0xF) flags |= F_AF; }
    else { if (v == 0x8000) flags |= F_OF; if ((v & 0xF) == 0) flags |= F_AF; }
    szp16(res);
    return res;
}

uint8_t Cpu::shift8(int op, uint8_t v, int cnt) {
    cnt &= 31;
    if (!cnt) return v;
    unsigned x = v;
    bool cf = flag(F_CF);
    switch (op) {
    case 0: for (int i = 0; i < cnt; i++) { cf = x & 0x80; x = ((x << 1) | (cf ? 1 : 0)) & 0xFF; }
        setFlag(F_CF, cf); setFlag(F_OF, ((x >> 7) & 1) ^ (cf ? 1 : 0)); return (uint8_t)x;
    case 1: for (int i = 0; i < cnt; i++) { cf = x & 1; x = (x >> 1) | (cf ? 0x80 : 0); }
        setFlag(F_CF, cf); setFlag(F_OF, ((x >> 7) ^ (x >> 6)) & 1); return (uint8_t)x;
    case 2: for (int i = 0; i < cnt; i++) { bool nc = x & 0x80; x = ((x << 1) | (cf ? 1 : 0)) & 0xFF; cf = nc; }
        setFlag(F_CF, cf); setFlag(F_OF, ((x >> 7) & 1) ^ (cf ? 1 : 0)); return (uint8_t)x;
    case 3: for (int i = 0; i < cnt; i++) { bool nc = x & 1; x = (x >> 1) | (cf ? 0x80 : 0); cf = nc; }
        setFlag(F_CF, cf); setFlag(F_OF, ((x >> 7) ^ (x >> 6)) & 1); return (uint8_t)x;
    case 4: case 6: {
        unsigned r = cnt > 8 ? 0 : (x << cnt);
        setFlag(F_CF, cnt <= 8 && (r & 0x100));
        r &= 0xFF;
        setFlag(F_OF, ((r >> 7) & 1) ^ (flag(F_CF) ? 1 : 0));
        flags &= ~F_AF;
        szp8((uint8_t)r);
        return (uint8_t)r;
    }
    case 5: {
        setFlag(F_CF, cnt <= 8 && ((x >> (cnt - 1)) & 1));
        unsigned r = cnt >= 8 ? 0 : x >> cnt;
        setFlag(F_OF, cnt == 1 && (x & 0x80));
        flags &= ~F_AF;
        szp8((uint8_t)r);
        return (uint8_t)r;
    }
    default: {
        int sx = (int8_t)x;
        int c = cnt > 8 ? 8 : cnt;
        setFlag(F_CF, (sx >> (c - 1)) & 1);
        int r = sx >> c;
        flags &= ~(F_OF | F_AF);
        szp8((uint8_t)r);
        return (uint8_t)r;
    }
    }
}

uint16_t Cpu::shift16(int op, uint16_t v, int cnt) {
    cnt &= 31;
    if (!cnt) return v;
    unsigned x = v;
    bool cf = flag(F_CF);
    switch (op) {
    case 0: for (int i = 0; i < cnt; i++) { cf = x & 0x8000; x = ((x << 1) | (cf ? 1 : 0)) & 0xFFFF; }
        setFlag(F_CF, cf); setFlag(F_OF, ((x >> 15) & 1) ^ (cf ? 1 : 0)); return (uint16_t)x;
    case 1: for (int i = 0; i < cnt; i++) { cf = x & 1; x = (x >> 1) | (cf ? 0x8000 : 0); }
        setFlag(F_CF, cf); setFlag(F_OF, ((x >> 15) ^ (x >> 14)) & 1); return (uint16_t)x;
    case 2: for (int i = 0; i < cnt; i++) { bool nc = x & 0x8000; x = ((x << 1) | (cf ? 1 : 0)) & 0xFFFF; cf = nc; }
        setFlag(F_CF, cf); setFlag(F_OF, ((x >> 15) & 1) ^ (cf ? 1 : 0)); return (uint16_t)x;
    case 3: for (int i = 0; i < cnt; i++) { bool nc = x & 1; x = (x >> 1) | (cf ? 0x8000 : 0); cf = nc; }
        setFlag(F_CF, cf); setFlag(F_OF, ((x >> 15) ^ (x >> 14)) & 1); return (uint16_t)x;
    case 4: case 6: {
        unsigned long r = cnt > 16 ? 0 : ((unsigned long)x << cnt);
        setFlag(F_CF, cnt <= 16 && (r & 0x10000));
        r &= 0xFFFF;
        setFlag(F_OF, ((r >> 15) & 1) ^ (flag(F_CF) ? 1 : 0));
        flags &= ~F_AF;
        szp16((uint16_t)r);
        return (uint16_t)r;
    }
    case 5: {
        setFlag(F_CF, cnt <= 16 && ((x >> (cnt - 1)) & 1));
        unsigned r = cnt >= 16 ? 0 : x >> cnt;
        setFlag(F_OF, cnt == 1 && (x & 0x8000));
        flags &= ~F_AF;
        szp16((uint16_t)r);
        return (uint16_t)r;
    }
    default: {
        int sx = (int16_t)x;
        int c = cnt > 16 ? 16 : cnt;
        setFlag(F_CF, (sx >> (c - 1)) & 1);
        int r = sx >> c;
        flags &= ~(F_OF | F_AF);
        szp16((uint16_t)r);
        return (uint16_t)r;
    }
    }
}

bool Cpu::cond(int cc) const {
    bool r;
    switch (cc >> 1) {
    case 0: r = flag(F_OF); break;
    case 1: r = flag(F_CF); break;
    case 2: r = flag(F_ZF); break;
    case 3: r = flag(F_CF) || flag(F_ZF); break;
    case 4: r = flag(F_SF); break;
    case 5: r = flag(F_PF); break;
    case 6: r = flag(F_SF) != flag(F_OF); break;
    default: r = flag(F_ZF) || (flag(F_SF) != flag(F_OF)); break;
    }
    return (cc & 1) ? !r : r;
}

void Cpu::decodeModrm() {
    uint8_t m = fetch8();
    mod = m >> 6; reg = (m >> 3) & 7; rm = m & 7;
    if (mod == 3) { eaIsReg = true; return; }
    eaIsReg = false;
    uint16_t off = 0;
    int seg = DS;
    switch (rm) {
    case 0: off = r[BX] + r[SI]; break;
    case 1: off = r[BX] + r[DI]; break;
    case 2: off = r[BP] + r[SI]; seg = SS; break;
    case 3: off = r[BP] + r[DI]; seg = SS; break;
    case 4: off = r[SI]; break;
    case 5: off = r[DI]; break;
    case 6: if (mod == 0) off = fetch16(); else { off = r[BP]; seg = SS; } break;
    case 7: off = r[BX]; break;
    }
    if (mod == 1) off += (uint16_t)(int8_t)fetch8();
    else if (mod == 2) off += fetch16();
    eaOff = off;
    eaSeg = defSeg(seg);
}

void Cpu::interrupt(int n) {
    push(flags);
    push(s[CS]);
    push(ip);
    flags &= ~(F_IF | F_TF);
    ip = rw(0, (uint16_t)(n * 4));
    s[CS] = rw(0, (uint16_t)(n * 4 + 2));
}

void Cpu::badOpcode() {
    stop = BAD_OPCODE;
    faultCS = s[CS]; faultIP = startIP;
    ip = startIP;
}

bool Cpu::divide8(bool sign, uint8_t d) {
    if (!d) return false;
    if (sign) {
        int a = (int16_t)r[AX];
        int q = a / (int8_t)d, m = a % (int8_t)d;
        if (q > 127 || q < -128) return false;
        r[AX] = (uint16_t)(((uint8_t)m << 8) | (uint8_t)q);
    } else {
        unsigned a = r[AX];
        unsigned q = a / d, m = a % d;
        if (q > 0xFF) return false;
        r[AX] = (uint16_t)((m << 8) | q);
    }
    return true;
}

bool Cpu::divide16(bool sign, uint16_t d) {
    if (!d) return false;
    if (sign) {
        long a = (int32_t)(((uint32_t)r[DX] << 16) | r[AX]);
        long q = a / (int16_t)d, m = a % (int16_t)d;
        if (q > 32767 || q < -32768) return false;
        r[AX] = (uint16_t)q; r[DX] = (uint16_t)m;
    } else {
        unsigned long a = ((unsigned long)r[DX] << 16) | r[AX];
        unsigned long q = a / d, m = a % d;
        if (q > 0xFFFF) return false;
        r[AX] = (uint16_t)q; r[DX] = (uint16_t)m;
    }
    return true;
}

void Cpu::grp3_8() {
    uint8_t v = getRM8();
    switch (reg) {
    case 0: case 1: alu8(4, v, fetch8()); break;   // TEST
    case 2: setRM8((uint8_t)~v); break;
    case 3: { uint8_t res = alu8(5, 0, v); setRM8(res); setFlag(F_CF, v != 0); break; }
    case 4: { unsigned m = (unsigned)(uint8_t)r[AX] * v; r[AX] = (uint16_t)m; setFlag(F_CF, m > 0xFF); setFlag(F_OF, m > 0xFF); szp8((uint8_t)m); break; }
    case 5: { int m = (int8_t)r[AX] * (int8_t)v; r[AX] = (uint16_t)m; bool o = m != (int8_t)m; setFlag(F_CF, o); setFlag(F_OF, o); szp8((uint8_t)m); break; }
    case 6: if (!divide8(false, v)) { ip = startIP; interrupt(0); } break;
    case 7: if (!divide8(true, v)) { ip = startIP; interrupt(0); } break;
    }
}

void Cpu::grp3_16() {
    uint16_t v = getRM16();
    switch (reg) {
    case 0: case 1: alu16(4, v, fetch16()); break;
    case 2: setRM16((uint16_t)~v); break;
    case 3: { uint16_t res = alu16(5, 0, v); setRM16(res); setFlag(F_CF, v != 0); break; }
    case 4: { unsigned long m = (unsigned long)r[AX] * v; r[AX] = (uint16_t)m; r[DX] = (uint16_t)(m >> 16); setFlag(F_CF, r[DX] != 0); setFlag(F_OF, r[DX] != 0); szp16(r[AX]); break; }
    case 5: { long m = (long)(int16_t)r[AX] * (int16_t)v; r[AX] = (uint16_t)m; r[DX] = (uint16_t)(m >> 16); bool o = m != (int16_t)m; setFlag(F_CF, o); setFlag(F_OF, o); szp16(r[AX]); break; }
    case 6: if (!divide16(false, v)) { ip = startIP; interrupt(0); } break;
    case 7: if (!divide16(true, v)) { ip = startIP; interrupt(0); } break;
    }
}

void Cpu::stringOp(uint8_t op) {
    int d = flag(F_DF) ? -1 : 1;
    bool word = op & 1;
    int sz = word ? 2 : 1;
    uint16_t src = defSeg(DS);
    auto once = [&]() {
        switch (op & ~1) {
        case 0xA4:   // MOVS
            if (word) ww(s[ES], r[DI], rw(src, r[SI])); else wb(s[ES], r[DI], rb(src, r[SI]));
            r[SI] += d * sz; r[DI] += d * sz; break;
        case 0xA6:   // CMPS
            if (word) alu16(7, rw(src, r[SI]), rw(s[ES], r[DI])); else alu8(7, rb(src, r[SI]), rb(s[ES], r[DI]));
            r[SI] += d * sz; r[DI] += d * sz; break;
        case 0xAA:   // STOS
            if (word) ww(s[ES], r[DI], r[AX]); else wb(s[ES], r[DI], (uint8_t)r[AX]);
            r[DI] += d * sz; break;
        case 0xAC:   // LODS
            if (word) r[AX] = rw(src, r[SI]); else setR8(0, rb(src, r[SI]));
            r[SI] += d * sz; break;
        case 0xAE:   // SCAS
            if (word) alu16(7, r[AX], rw(s[ES], r[DI])); else alu8(7, (uint8_t)r[AX], rb(s[ES], r[DI]));
            r[DI] += d * sz; break;
        case 0x6C:   // INS
            if (word) ww(s[ES], r[DI], (uint16_t)(portIn(r[DX]) | (portIn((uint16_t)(r[DX] + 1)) << 8))); else wb(s[ES], r[DI], portIn(r[DX]));
            r[DI] += d * sz; break;
        case 0x6E:   // OUTS
            if (word) { uint16_t v = rw(src, r[SI]); portOut(r[DX], (uint8_t)v); portOut((uint16_t)(r[DX] + 1), (uint8_t)(v >> 8)); }
            else portOut(r[DX], rb(src, r[SI]));
            r[SI] += d * sz; break;
        }
    };
    if (!rep) { once(); return; }
    bool cmp = (op & ~1) == 0xA6 || (op & ~1) == 0xAE;
    while (r[CX]) {
        once();
        r[CX]--;
        if (cmp) {
            if (rep == 0xF3 && !flag(F_ZF)) break;
            if (rep == 0xF2 && flag(F_ZF)) break;
        }
    }
}

// ------------------------------------------------------------------ 8087
namespace {
long double roundBy(long double v, int rc) {
    switch (rc) {
    case 0: return nearbyintl(v);
    case 1: return floorl(v);
    case 2: return ceill(v);
    default: return truncl(v);
    }
}
}

void Cpu::esc(uint8_t op) {
    decodeModrm();
    Fpu& f = fpu;
    auto st = [&](int i) -> long double& { return f.r(i); };
    auto setCC = [&](long double a, long double b) {
        f.sw &= ~(0x4000 | 0x0400 | 0x0100);
        if (std::isnan(a) || std::isnan(b)) f.sw |= 0x4500;
        else if (a < b) f.sw |= 0x0100;
        else if (a == b) f.sw |= 0x4000;
    };
    auto arith = [&](int n, long double& dst, long double a, long double b) {
        // dst = a op b  (n: 0 add 1 mul 4 sub 5 subr 6 div 7 divr)
        switch (n) {
        case 0: dst = a + b; break;
        case 1: dst = a * b; break;
        case 4: dst = a - b; break;
        case 5: dst = b - a; break;
        case 6: dst = a / b; break;
        case 7: dst = b / a; break;
        }
    };
    auto rdF32 = [&]() { uint32_t b = rw(eaSeg, eaOff) | ((uint32_t)rw(eaSeg, (uint16_t)(eaOff + 2)) << 16); float x; memcpy(&x, &b, 4); return (long double)x; };
    auto rdF64 = [&]() { uint64_t b = 0; for (int k = 0; k < 8; k++) b |= (uint64_t)rb(eaSeg, (uint16_t)(eaOff + k)) << (8 * k); double x; memcpy(&x, &b, 8); return (long double)x; };
    auto rdF80 = [&]() { uint8_t b[16] = {0}; for (int k = 0; k < 10; k++) b[k] = rb(eaSeg, (uint16_t)(eaOff + k)); long double x; memcpy(&x, b, sizeof x < 16 ? sizeof x : 16); return x; };
    auto rdI16 = [&]() { return (long double)(int16_t)rw(eaSeg, eaOff); };
    auto rdI32 = [&]() { return (long double)(int32_t)(rw(eaSeg, eaOff) | ((uint32_t)rw(eaSeg, (uint16_t)(eaOff + 2)) << 16)); };
    auto rdI64 = [&]() { uint64_t b = 0; for (int k = 0; k < 8; k++) b |= (uint64_t)rb(eaSeg, (uint16_t)(eaOff + k)) << (8 * k); return (long double)(int64_t)b; };
    auto wrBytes = [&](const void* p, int n) { const uint8_t* b = (const uint8_t*)p; for (int k = 0; k < n; k++) wb(eaSeg, (uint16_t)(eaOff + k), b[k]); };
    auto wrF32 = [&](long double v) { float x = (float)v; wrBytes(&x, 4); };
    auto wrF64 = [&](long double v) { double x = (double)v; wrBytes(&x, 8); };
    auto wrF80 = [&](long double v) { uint8_t b[16] = {0}; memcpy(b, &v, sizeof v < 16 ? sizeof v : 16); wrBytes(b, 10); };
    int rc = (f.cw >> 10) & 3;
    auto toInt = [&](long double v, int bits) -> int64_t {
        long double r = roundBy(v, rc);
        long double lim = ldexpl(1.0L, bits - 1);
        if (std::isnan(r) || r >= lim || r < -lim) return (int64_t)((uint64_t)1 << (bits - 1)) * (bits == 64 ? 1 : 1) | (bits < 64 ? 0 : 0);
        return (int64_t)r;
    };
    auto wrI = [&](long double v, int bytes) {
        int64_t x = toInt(v, bytes * 8);
        if (bytes < 8) {
            long double lim = ldexpl(1.0L, bytes * 8 - 1);
            long double rr = roundBy(v, rc);
            if (std::isnan(rr) || rr >= lim || rr < -lim) x = bytes == 2 ? (int64_t)0x8000 : (int64_t)0x80000000LL;
        } else {
            long double rr = roundBy(v, rc);
            if (std::isnan(rr) || rr >= ldexpl(1.0L, 63) || rr < -ldexpl(1.0L, 63)) x = (int64_t)0x8000000000000000ULL;
        }
        wrBytes(&x, bytes);
    };
    int n = reg;
    if (mod != 3) {
        switch (op) {
        case 0xD8: case 0xDC: case 0xDA: case 0xDE: {
            long double m = op == 0xD8 ? rdF32() : op == 0xDC ? rdF64() : op == 0xDA ? rdI32() : rdI16();
            if (n == 2 || n == 3) { setCC(st(0), m); if (n == 3) f.pop(); }
            else arith(n, st(0), st(0), m);
            return;
        }
        case 0xD9:
            switch (n) {
            case 0: f.push(rdF32()); return;
            case 2: wrF32(st(0)); return;
            case 3: wrF32(st(0)); f.pop(); return;
            case 4: f.cw = rw(eaSeg, eaOff); f.sw = rw(eaSeg, (uint16_t)(eaOff + 2)); f.top = (f.sw >> 11) & 7; f.tag = rw(eaSeg, (uint16_t)(eaOff + 4)); return;
            case 5: f.cw = rw(eaSeg, eaOff); return;
            case 6: ww(eaSeg, eaOff, f.cw); ww(eaSeg, (uint16_t)(eaOff + 2), f.status()); ww(eaSeg, (uint16_t)(eaOff + 4), f.tag);
                for (int k = 6; k < 14; k += 2) ww(eaSeg, (uint16_t)(eaOff + k), 0); return;
            case 7: ww(eaSeg, eaOff, f.cw); return;
            }
            break;
        case 0xDB:
            switch (n) {
            case 0: f.push(rdI32()); return;
            case 2: wrI(st(0), 4); return;
            case 3: wrI(st(0), 4); f.pop(); return;
            case 5: f.push(rdF80()); return;
            case 7: wrF80(st(0)); f.pop(); return;
            }
            break;
        case 0xDD:
            switch (n) {
            case 0: f.push(rdF64()); return;
            case 2: wrF64(st(0)); return;
            case 3: wrF64(st(0)); f.pop(); return;
            case 4: {   // FRSTOR
                f.cw = rw(eaSeg, eaOff); f.sw = rw(eaSeg, (uint16_t)(eaOff + 2)); f.top = (f.sw >> 11) & 7; f.tag = rw(eaSeg, (uint16_t)(eaOff + 4));
                uint16_t o = eaOff;
                for (int k = 0; k < 8; k++) { eaOff = (uint16_t)(o + 14 + 10 * k); f.r(k) = rdF80(); }
                eaOff = o;
                return;
            }
            case 6: {   // FNSAVE
                ww(eaSeg, eaOff, f.cw); ww(eaSeg, (uint16_t)(eaOff + 2), f.status()); ww(eaSeg, (uint16_t)(eaOff + 4), f.tag);
                for (int k = 6; k < 14; k += 2) ww(eaSeg, (uint16_t)(eaOff + k), 0);
                uint16_t o = eaOff;
                for (int k = 0; k < 8; k++) { eaOff = (uint16_t)(o + 14 + 10 * k); wrF80(f.r(k)); }
                eaOff = o;
                f.reset();
                return;
            }
            case 7: ww(eaSeg, eaOff, f.status()); return;
            }
            break;
        case 0xDF:
            switch (n) {
            case 0: f.push(rdI16()); return;
            case 2: wrI(st(0), 2); return;
            case 3: wrI(st(0), 2); f.pop(); return;
            case 4: {   // FBLD
                long double v = 0;
                for (int k = 8; k >= 0; k--) { uint8_t b = rb(eaSeg, (uint16_t)(eaOff + k)); v = v * 100 + (b >> 4) * 10 + (b & 15); }
                if (rb(eaSeg, (uint16_t)(eaOff + 9)) & 0x80) v = -v;
                f.push(v);
                return;
            }
            case 5: f.push(rdI64()); return;
            case 6: {   // FBSTP
                long double v = roundBy(st(0), rc);
                bool neg = v < 0;
                if (neg) v = -v;
                for (int k = 0; k < 9; k++) {
                    int lo = (int)fmodl(v, 10); v = floorl(v / 10);
                    int hi = (int)fmodl(v, 10); v = floorl(v / 10);
                    wb(eaSeg, (uint16_t)(eaOff + k), (uint8_t)((hi << 4) | lo));
                }
                wb(eaSeg, (uint16_t)(eaOff + 9), neg ? 0x80 : 0);
                f.pop();
                return;
            }
            case 7: wrI(st(0), 8); f.pop(); return;
            }
            break;
        }
        badOpcode();
        return;
    }
    int i = rm;
    switch (op) {
    case 0xD8:
        if (n == 2 || n == 3) { setCC(st(0), st(i)); if (n == 3) f.pop(); }
        else arith(n, st(0), st(0), st(i));
        return;
    case 0xDC:
        if (n == 2 || n == 3) { setCC(st(0), st(i)); if (n == 3) f.pop(); return; }
        // st(i) = st(i) op st(0); DC E0+i is FSUBR (st0 - sti), E8+i FSUB (sti - st0)
        switch (n) {
        case 0: st(i) = st(i) + st(0); break;
        case 1: st(i) = st(i) * st(0); break;
        case 4: st(i) = st(0) - st(i); break;
        case 5: st(i) = st(i) - st(0); break;
        case 6: st(i) = st(0) / st(i); break;
        case 7: st(i) = st(i) / st(0); break;
        }
        return;
    case 0xDE:
        if (n == 3 && i == 1) { setCC(st(0), st(1)); f.pop(); f.pop(); return; }   // FCOMPP
        if (n == 2 || n == 3) { setCC(st(0), st(i)); f.pop(); return; }
        switch (n) {
        case 0: st(i) = st(i) + st(0); break;
        case 1: st(i) = st(i) * st(0); break;
        case 4: st(i) = st(0) - st(i); break;    // FSUBRP
        case 5: st(i) = st(i) - st(0); break;    // FSUBP
        case 6: st(i) = st(0) / st(i); break;    // FDIVRP
        case 7: st(i) = st(i) / st(0); break;    // FDIVP
        }
        f.pop();
        return;
    case 0xDD:
        switch (n) {
        case 0: f.setTag((f.top + i) & 7, 3); return;          // FFREE
        case 2: st(i) = st(0); return;                          // FST st(i)
        case 3: st(i) = st(0); f.pop(); return;                 // FSTP st(i)
        case 4: setCC(st(0), st(i)); return;                    // FUCOM
        case 5: setCC(st(0), st(i)); f.pop(); return;           // FUCOMP
        }
        break;
    case 0xDA:
        if (n == 5 && i == 1) { setCC(st(0), st(1)); f.pop(); f.pop(); return; }   // FUCOMPP
        break;
    case 0xDB:
        if (n == 4) {
            if (i == 3) { f.reset(); return; }        // FNINIT
            if (i == 2) { f.sw &= 0x7F00; return; }  // FNCLEX
            return;                                   // FENI FDISI FSETPM
        }
        break;
    case 0xDF:
        if (n == 4 && i == 0) { r[AX] = f.status(); return; }   // FNSTSW AX
        if (n == 0) { f.setTag((f.top + i) & 7, 3); f.pop(); return; }   // FFREEP
        break;
    case 0xD9:
        switch (n) {
        case 0: { long double v = st(i); f.push(v); return; }
        case 1: { long double t = st(0); st(0) = st(i); st(i) = t; return; }
        case 2: return;   // FNOP
        case 3: st(i) = st(0); f.pop(); return;   // FSTP1 alias
        case 4:
            switch (i) {
            case 0: st(0) = -st(0); return;
            case 1: st(0) = fabsl(st(0)); return;
            case 4: setCC(st(0), 0.0L); return;
            case 5: {   // FXAM
                long double v = st(0);
                f.sw &= ~(0x4000 | 0x0400 | 0x0200 | 0x0100);
                if (std::signbit(v)) f.sw |= 0x0200;
                if (f.empty(0)) f.sw |= 0x4100;
                else if (std::isnan(v)) f.sw |= 0x0100;
                else if (std::isinf(v)) f.sw |= 0x0500;
                else if (v == 0) f.sw |= 0x4000;
                else if (std::fpclassify(v) == FP_SUBNORMAL) f.sw |= 0x4400;
                else f.sw |= 0x0400;
                return;
            }
            }
            break;
        case 5: {
            static const long double k[] = {1.0L, 3.32192809488736234787L, 1.44269504088896340736L, 3.14159265358979323846L,
                                            0.301029995663981195214L, 0.693147180559945309417L, 0.0L};
            if (i <= 6) { f.push(k[i]); return; }
            break;
        }
        case 6:
            switch (i) {
            case 0: st(0) = exp2l(st(0)) - 1; return;
            case 1: st(1) = st(1) * log2l(st(0)); f.pop(); return;
            case 2: st(0) = tanl(st(0)); f.push(1.0L); f.sw &= ~0x0400; return;
            case 3: st(1) = atan2l(st(1), st(0)); f.pop(); return;
            case 4: {   // FXTRACT
                long double v = st(0);
                int e = 0;
                long double m = frexpl(v, &e);
                st(0) = (long double)(e - 1);
                f.push(m * 2);
                return;
            }
            case 5: {   // FPREM1
                st(0) = remainderl(st(0), st(1));
                f.sw &= ~0x0400;
                return;
            }
            case 6: f.top = (f.top - 1) & 7; return;
            case 7: f.top = (f.top + 1) & 7; return;
            }
            break;
        case 7:
            switch (i) {
            case 0: {   // FPREM
                long double a = st(0), b = st(1);
                long double q = truncl(a / b);
                st(0) = fmodl(a, b);
                long long qi = std::isfinite(q) ? (long long)fmodl(fabsl(q), 8) : 0;
                f.sw &= ~(0x4000 | 0x0400 | 0x0200 | 0x0100);
                if (qi & 1) f.sw |= 0x0200;
                if (qi & 2) f.sw |= 0x4000;
                if (qi & 4) f.sw |= 0x0100;
                return;
            }
            case 1: st(1) = st(1) * log2l(st(0) + 1); f.pop(); return;
            case 2: st(0) = sqrtl(st(0)); return;
            case 3: { long double v = st(0); st(0) = sinl(v); f.push(cosl(v)); return; }
            case 4: st(0) = roundBy(st(0), rc); return;
            case 5: st(0) = ldexpl(st(0), (int)truncl(st(1))); return;
            case 6: st(0) = sinl(st(0)); f.sw &= ~0x0400; return;
            case 7: st(0) = cosl(st(0)); f.sw &= ~0x0400; return;
            }
            break;
        }
        break;
    }
    badOpcode();
}

// ------------------------------------------------------------------ the instruction set
bool Cpu::step() {
    if (stop != RUNNING) return false;
    startIP = ip;
    segOverride = -1;
    rep = 0;
    icount++;
    uint8_t op;
    for (;;) {
        op = fetch8();
        if (op == 0x26 || op == 0x2E || op == 0x36 || op == 0x3E) { segOverride = (op >> 3) & 3; continue; }
        if (op == 0xF2 || op == 0xF3) { rep = op; continue; }
        if (op == 0xF0) continue;
        break;
    }
    if (op < 0x40 && (op & 7) < 6) {
        int a = op >> 3;
        switch (op & 7) {
        case 0: { decodeModrm(); uint8_t v = alu8(a, getRM8(), r8(reg)); if (a != 7) setRM8(v); return true; }
        case 1: { decodeModrm(); uint16_t v = alu16(a, getRM16(), r[reg]); if (a != 7) setRM16(v); return true; }
        case 2: { decodeModrm(); uint8_t v = alu8(a, r8(reg), getRM8()); if (a != 7) setR8(reg, v); return true; }
        case 3: { decodeModrm(); uint16_t v = alu16(a, r[reg], getRM16()); if (a != 7) r[reg] = v; return true; }
        case 4: { uint8_t v = alu8(a, (uint8_t)r[AX], fetch8()); if (a != 7) setR8(0, v); return true; }
        case 5: { uint16_t v = alu16(a, r[AX], fetch16()); if (a != 7) r[AX] = v; return true; }
        }
    }
    switch (op) {
    case 0x06: case 0x0E: case 0x16: case 0x1E: push(s[(op >> 3) & 3]); return true;
    case 0x07: case 0x17: case 0x1F: s[(op >> 3) & 3] = pop(); return true;
    case 0x27: case 0x2F: {   // DAA DAS
        uint8_t al = (uint8_t)r[AX], old = al;
        bool cf = flag(F_CF);
        bool sub = op == 0x2F;
        if ((al & 0xF) > 9 || flag(F_AF)) { al = sub ? al - 6 : al + 6; flags |= F_AF; } else flags &= ~F_AF;
        if (old > 0x99 || cf) { al = sub ? al - 0x60 : al + 0x60; flags |= F_CF; } else flags &= ~F_CF;
        setR8(0, al); szp8(al);
        return true;
    }
    case 0x37: case 0x3F: {   // AAA AAS
        bool sub = op == 0x3F;
        if ((r[AX] & 0xF) > 9 || flag(F_AF)) {
            if (sub) { r[AX] = (uint16_t)(r[AX] - 6); r[AX] = (uint16_t)(r[AX] - 0x100); }
            else { r[AX] = (uint16_t)(r[AX] + 0x106); }
            flags |= F_AF | F_CF;
        } else flags &= ~(F_AF | F_CF);
        r[AX] &= 0xFF0F;
        return true;
    }
    case 0x0F: badOpcode(); return false;
    }
    if (op >= 0x40 && op <= 0x47) { r[op & 7] = inc16(r[op & 7], 1); return true; }
    if (op >= 0x48 && op <= 0x4F) { r[op & 7] = inc16(r[op & 7], -1); return true; }
    if (op >= 0x50 && op <= 0x57) { uint16_t v = r[op & 7]; if ((op & 7) == SP) v = r[SP]; push(v); return true; }
    if (op >= 0x58 && op <= 0x5F) { uint16_t v = pop(); r[op & 7] = v; return true; }
    if (op >= 0x70 && op <= 0x7F) { int8_t d = (int8_t)fetch8(); if (cond(op & 15)) ip += d; return true; }
    if (op >= 0x91 && op <= 0x97) { uint16_t t = r[AX]; r[AX] = r[op & 7]; r[op & 7] = t; return true; }
    if (op >= 0xB0 && op <= 0xB7) { setR8(op & 7, fetch8()); return true; }
    if (op >= 0xB8 && op <= 0xBF) { r[op & 7] = fetch16(); return true; }
    switch (op) {
    case 0x60: {   // PUSHA
        uint16_t sp = r[SP];
        for (int k = 0; k < 8; k++) push(k == SP ? sp : r[k]);
        return true;
    }
    case 0x61: for (int k = 7; k >= 0; k--) { uint16_t v = pop(); if (k != SP) r[k] = v; } return true;
    case 0x62: {   // BOUND
        decodeModrm();
        int16_t lo = (int16_t)rw(eaSeg, eaOff), hi = (int16_t)rw(eaSeg, (uint16_t)(eaOff + 2)), v = (int16_t)r[reg];
        if (v < lo || v > hi) { ip = startIP; interrupt(5); }
        return true;
    }
    case 0x68: push(fetch16()); return true;
    case 0x6A: push((uint16_t)(int8_t)fetch8()); return true;
    case 0x69: case 0x6B: {
        decodeModrm();
        int16_t a = (int16_t)getRM16();
        int16_t b = op == 0x69 ? (int16_t)fetch16() : (int8_t)fetch8();
        long m = (long)a * b;
        r[reg] = (uint16_t)m;
        bool o = m != (int16_t)m;
        setFlag(F_CF, o); setFlag(F_OF, o);
        szp16((uint16_t)m);
        return true;
    }
    case 0x6C: case 0x6D: case 0x6E: case 0x6F: stringOp(op); return true;
    case 0x80: case 0x82: { decodeModrm(); uint8_t v = alu8(reg, getRM8(), fetch8()); if (reg != 7) setRM8(v); return true; }
    case 0x81: { decodeModrm(); uint16_t v = alu16(reg, getRM16(), fetch16()); if (reg != 7) setRM16(v); return true; }
    case 0x83: { decodeModrm(); uint16_t v = alu16(reg, getRM16(), (uint16_t)(int8_t)fetch8()); if (reg != 7) setRM16(v); return true; }
    case 0x84: decodeModrm(); alu8(4, getRM8(), r8(reg)); return true;
    case 0x85: decodeModrm(); alu16(4, getRM16(), r[reg]); return true;
    case 0x86: { decodeModrm(); uint8_t t = getRM8(); setRM8(r8(reg)); setR8(reg, t); return true; }
    case 0x87: { decodeModrm(); uint16_t t = getRM16(); setRM16(r[reg]); r[reg] = t; return true; }
    case 0x88: decodeModrm(); setRM8(r8(reg)); return true;
    case 0x89: decodeModrm(); setRM16(r[reg]); return true;
    case 0x8A: decodeModrm(); setR8(reg, getRM8()); return true;
    case 0x8B: decodeModrm(); r[reg] = getRM16(); return true;
    case 0x8C: decodeModrm(); setRM16(s[reg & 3]); return true;
    case 0x8D: decodeModrm(); if (eaIsReg) { badOpcode(); return false; } r[reg] = eaOff; return true;
    case 0x8E: decodeModrm(); s[reg & 3] = getRM16(); return true;
    case 0x8F: { decodeModrm(); uint16_t v = pop(); setRM16(v); return true; }
    case 0x90: return true;
    case 0x98: r[AX] = (uint16_t)(int8_t)r[AX]; return true;
    case 0x99: r[DX] = (r[AX] & 0x8000) ? 0xFFFF : 0; return true;
    case 0x9A: { uint16_t o = fetch16(), sg = fetch16(); push(s[CS]); push(ip); s[CS] = sg; ip = o; return true; }
    case 0x9B: return true;
    case 0x9C: push((uint16_t)(flags | 0xF002)); return true;
    case 0x9D: flags = (uint16_t)((pop() & 0x0FD5) | 0xF002); return true;
    case 0x9E: flags = (uint16_t)((flags & 0xFF00) | ((r[AX] >> 8) & 0xD5) | 2); return true;
    case 0x9F: setR8(4, (uint8_t)(flags | 2)); return true;
    case 0xA0: setR8(0, rb(defSeg(DS), fetch16())); return true;
    case 0xA1: r[AX] = rw(defSeg(DS), fetch16()); return true;
    case 0xA2: wb(defSeg(DS), fetch16(), (uint8_t)r[AX]); return true;
    case 0xA3: ww(defSeg(DS), fetch16(), r[AX]); return true;
    case 0xA4: case 0xA5: case 0xA6: case 0xA7: case 0xAA: case 0xAB: case 0xAC: case 0xAD: case 0xAE: case 0xAF:
        stringOp(op); return true;
    case 0xA8: alu8(4, (uint8_t)r[AX], fetch8()); return true;
    case 0xA9: alu16(4, r[AX], fetch16()); return true;
    case 0xC0: case 0xC1: case 0xD0: case 0xD1: case 0xD2: case 0xD3: {
        decodeModrm();
        int cnt = (op == 0xC0 || op == 0xC1) ? fetch8() : (op == 0xD0 || op == 0xD1) ? 1 : (r[CX] & 0xFF);
        if (op & 1) setRM16(shift16(reg, getRM16(), cnt)); else setRM8(shift8(reg, getRM8(), cnt));
        return true;
    }
    case 0xC2: { uint16_t n = fetch16(); ip = pop(); r[SP] += n; return true; }
    case 0xC3: ip = pop(); return true;
    case 0xC4: case 0xC5: {
        decodeModrm();
        if (eaIsReg) { badOpcode(); return false; }
        r[reg] = rw(eaSeg, eaOff);
        s[op == 0xC4 ? ES : DS] = rw(eaSeg, (uint16_t)(eaOff + 2));
        return true;
    }
    case 0xC6: decodeModrm(); setRM8(fetch8()); return true;
    case 0xC7: decodeModrm(); setRM16(fetch16()); return true;
    case 0xC8: {   // ENTER
        uint16_t size = fetch16();
        int level = fetch8() & 31;
        push(r[BP]);
        uint16_t frame = r[SP];
        if (level > 0) {
            for (int k = 1; k < level; k++) { r[BP] -= 2; push(rw(s[SS], r[BP])); }
            push(frame);
        }
        r[BP] = frame;
        r[SP] -= size;
        return true;
    }
    case 0xC9: r[SP] = r[BP]; r[BP] = pop(); return true;
    case 0xCA: { uint16_t n = fetch16(); ip = pop(); s[CS] = pop(); r[SP] += n; return true; }
    case 0xCB: ip = pop(); s[CS] = pop(); return true;
    case 0xCC: interrupt(3); return true;
    case 0xCD: { uint8_t n = fetch8(); interrupt(n); return true; }
    case 0xCE: if (flag(F_OF)) interrupt(4); return true;
    case 0xCF: ip = pop(); s[CS] = pop(); flags = (uint16_t)((pop() & 0x0FD5) | 0xF002); return true;
    case 0xD4: {   // AAM
        uint8_t b = fetch8();
        if (!b) { ip = startIP; interrupt(0); return true; }
        uint8_t al = (uint8_t)r[AX];
        r[AX] = (uint16_t)(((al / b) << 8) | (al % b));
        szp8((uint8_t)r[AX]);
        return true;
    }
    case 0xD5: {   // AAD
        uint8_t b = fetch8();
        uint8_t al = (uint8_t)((r[AX] & 0xFF) + (r[AX] >> 8) * b);
        r[AX] = al;
        szp8(al);
        return true;
    }
    case 0xD6: setR8(0, flag(F_CF) ? 0xFF : 0); return true;
    case 0xD7: setR8(0, rb(defSeg(DS), (uint16_t)(r[BX] + (r[AX] & 0xFF)))); return true;
    case 0xD8: case 0xD9: case 0xDA: case 0xDB: case 0xDC: case 0xDD: case 0xDE: case 0xDF:
        esc(op);
        return stop == RUNNING;
    case 0xE0: case 0xE1: case 0xE2: {
        int8_t d = (int8_t)fetch8();
        r[CX]--;
        bool go = r[CX] != 0;
        if (op == 0xE0) go = go && !flag(F_ZF);
        if (op == 0xE1) go = go && flag(F_ZF);
        if (go) ip += d;
        return true;
    }
    case 0xE3: { int8_t d = (int8_t)fetch8(); if (!r[CX]) ip += d; return true; }
    case 0xE4: setR8(0, portIn(fetch8())); return true;
    case 0xE5: { uint8_t p = fetch8(); r[AX] = (uint16_t)(portIn(p) | (portIn((uint16_t)(p + 1)) << 8)); return true; }
    case 0xE6: portOut(fetch8(), (uint8_t)r[AX]); return true;
    case 0xE7: { uint8_t p = fetch8(); portOut(p, (uint8_t)r[AX]); portOut((uint16_t)(p + 1), (uint8_t)(r[AX] >> 8)); return true; }
    case 0xE8: { int16_t d = (int16_t)fetch16(); push(ip); ip += d; return true; }
    case 0xE9: { int16_t d = (int16_t)fetch16(); ip += d; return true; }
    case 0xEA: { uint16_t o = fetch16(), sg = fetch16(); ip = o; s[CS] = sg; return true; }
    case 0xEB: { int8_t d = (int8_t)fetch8(); ip += d; return true; }
    case 0xEC: setR8(0, portIn(r[DX])); return true;
    case 0xED: r[AX] = (uint16_t)(portIn(r[DX]) | (portIn((uint16_t)(r[DX] + 1)) << 8)); return true;
    case 0xEE: portOut(r[DX], (uint8_t)r[AX]); return true;
    case 0xEF: portOut(r[DX], (uint8_t)r[AX]); portOut((uint16_t)(r[DX] + 1), (uint8_t)(r[AX] >> 8)); return true;
    case 0xF1: {   // service trap in the BIOS ROM stubs: F1 nn
        uint8_t n = fetch8();
        if (s[CS] != 0xF000 || !trap) { badOpcode(); return false; }
        trap(n);
        return stop == RUNNING;
    }
    case 0xF4: stop = HALTED; faultCS = s[CS]; faultIP = startIP; return false;
    case 0xF5: flags ^= F_CF; return true;
    case 0xF6: decodeModrm(); grp3_8(); return true;
    case 0xF7: decodeModrm(); grp3_16(); return true;
    case 0xF8: flags &= ~F_CF; return true;
    case 0xF9: flags |= F_CF; return true;
    case 0xFA: flags &= ~F_IF; return true;
    case 0xFB: flags |= F_IF; return true;
    case 0xFC: flags &= ~F_DF; return true;
    case 0xFD: flags |= F_DF; return true;
    case 0xFE:
        decodeModrm();
        if (reg == 0) setRM8(inc8(getRM8(), 1));
        else if (reg == 1) setRM8(inc8(getRM8(), -1));
        else { badOpcode(); return false; }
        return true;
    case 0xFF:
        decodeModrm();
        switch (reg) {
        case 0: setRM16(inc16(getRM16(), 1)); return true;
        case 1: setRM16(inc16(getRM16(), -1)); return true;
        case 2: { uint16_t t = getRM16(); push(ip); ip = t; return true; }
        case 3: { if (eaIsReg) break; uint16_t o = rw(eaSeg, eaOff), sg = rw(eaSeg, (uint16_t)(eaOff + 2)); push(s[CS]); push(ip); s[CS] = sg; ip = o; return true; }
        case 4: ip = getRM16(); return true;
        case 5: { if (eaIsReg) break; uint16_t o = rw(eaSeg, eaOff), sg = rw(eaSeg, (uint16_t)(eaOff + 2)); s[CS] = sg; ip = o; return true; }
        case 6: { uint16_t v = getRM16(); push(v); return true; }
        }
        badOpcode();
        return false;
    }
    badOpcode();
    return false;
}

} // namespace emu
