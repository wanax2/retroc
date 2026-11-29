// obj.h - object module model and 8086 machine-code assembler
#pragma once
#include "util.h"

enum RelKind { R_ABS16, R_REL16, R_SEG16, R_REL32, R_ABS64, R_LO8, R_REL8 };

struct Reloc {
    int offset;          // within chunk
    RelKind kind;
    std::string sym;     // target symbol; "DGROUP" / "_TEXT" for segment relocs
    int addend = 0;
};

enum SecKind { SEC_CODE, SEC_DATA, SEC_BSS };

// ---------------------------------------------------------------- debug information (-v)
struct Type;
struct DbgLine { int offset; const std::string* file; int line; };
struct DbgVar { std::string name; int offset; Type* ty; bool isParam; bool byRef; std::string asmType; };
struct DbgFunc {
    std::string name;
    const std::string* file = nullptr;
    int line = 0, endLine = 0;
    bool far = false, isAsm = false, interrupt = false;
    bool isSegment = false;             // assembler code outside procedures: the whole segment
    int size = 0;                       // bytes of code (0: up to the end of the chunk)
    int offset = 0;                     // start within the chunk
    std::vector<DbgVar> vars;
};
struct DbgGlobal { std::string name; int offset; Type* ty; std::string asmType; };
struct DbgInfo {
    std::vector<DbgLine> lines;
    std::vector<DbgFunc> funcs;
    std::vector<DbgGlobal> globals;
};

struct Chunk {
    SecKind sec = SEC_CODE;
    std::vector<uint8_t> bytes;
    int bssSize = 0;          // for SEC_BSS
    int align = 1;
    bool common = false;      // tentative definition (merged by name)
    bool comdat = false;      // C++ template instance / inline function: duplicates allowed, first one kept
    // segment attributes (assembler and OMF modules; empty = derived from sec and the memory model)
    std::string segName, segClass, group;
    enum Combine { C_PUBLIC, C_PRIVATE, C_STACK, C_COMMON } combine = C_PUBLIC;
    int segAlign = 0;         // alignment of the segment start (0 = default)
    int minOffset = 0;        // ORG: first byte of the chunk is at this offset in its segment
    std::vector<Reloc> relocs;
    std::vector<std::pair<std::string, int>> syms;  // symbols defined in this chunk
    // filled by linker
    bool marked = false;
    int base = 0;             // offset within its segment
    int segPara = 0;          // segment (paragraph, relative to load image)
    std::string module;
    std::shared_ptr<DbgInfo> dbg;       // debug information (-v)
    long rva = -1;                      // Windows: relative virtual address (set by the linker)
    int size() const { return sec == SEC_BSS ? bssSize : (int)bytes.size(); }
};

struct ObjModule {
    std::string name;
    bool isLibrary = false;
    std::string initFn;      // C++ static initialization function, called before main if the module is linked
    std::vector<Chunk> chunks;
    bool wholeModule = false;   // link every chunk if any is used (assembler / OMF modules)
    std::string entry;          // END <label> of an assembler module
    bool dosseg = false;        // DOSSEG / .MODEL segment ordering requested
};

// ------------------------------------------------------------- registers
enum Reg16 { AX = 0, CX, DX, BX, SP, BP, SI, DI };
enum Reg8 { AL = 0, CL, DL, BL, AH, CH, DH, BH };
enum SReg { ES = 0, CS, SS, DS };
enum CC { C_O = 0, C_NO, C_B, C_AE, C_E, C_NE, C_BE, C_A, C_S, C_NS, C_P, C_NP, C_L, C_GE, C_LE, C_G };
enum AluOp { A_ADD = 0, A_OR, A_ADC, A_SBB, A_AND, A_SUB, A_XOR, A_CMP };

// memory operand
struct Mem {
    // rm: 0 [bx+si] 1 [bx+di] 2 [bp+si] 3 [bp+di] 4 [si] 5 [di] 6 [bp] 7 [bx]; -1 = direct address
    int rm = -1;
    int disp = 0;
    std::string sym;     // if non-empty, disp is relocated against sym (ABS16)
    int seg = -1;        // segment override
    Mem() {}
    static Mem bp(int d) { Mem m; m.rm = 6; m.disp = d; return m; }
    static Mem bx(int d = 0) { Mem m; m.rm = 7; m.disp = d; return m; }
    static Mem si(int d = 0) { Mem m; m.rm = 4; m.disp = d; return m; }
    static Mem di(int d = 0) { Mem m; m.rm = 5; m.disp = d; return m; }
    static Mem abs(const std::string& s, int d = 0) { Mem m; m.rm = -1; m.sym = s; m.disp = d; return m; }
    Mem withSeg(int s) const { Mem m = *this; m.seg = s; return m; }
    Mem plus(int d) const { Mem m = *this; m.disp += d; return m; }
};

class Asm {
public:
    std::vector<uint8_t> b;
    std::vector<Reloc> relocs;
    std::vector<int> labels;                         // label -> position (-1 unbound)
    struct Fix { int pos; int label; bool shortJmp; };
    std::vector<Fix> fixes;
    std::vector<std::pair<std::string, int>> localSyms; // extra symbols defined inside

    int pos() const { return (int)b.size(); }
    void db(int v) { b.push_back((uint8_t)v); }
    void dw(int v) { b.push_back((uint8_t)v); b.push_back((uint8_t)(v >> 8)); }
    int newLabel() { labels.push_back(-1); return (int)labels.size() - 1; }
    void bind(int l) { labels[l] = pos(); }
    void symHere(const std::string& s) { localSyms.push_back({s, pos()}); }
    void reloc16(RelKind k, const std::string& sym, int addend) {
        relocs.push_back({pos(), k, sym, addend});
        dw(0);
    }

    void prefix(const Mem& m) { static const int p[] = {0x26, 0x2E, 0x36, 0x3E}; if (m.seg >= 0) db(p[m.seg]); }
    void modrm(int reg, const Mem& m) {
        if (m.rm < 0) {
            db(0x06 | (reg << 3));
            if (!m.sym.empty()) reloc16(R_ABS16, m.sym, m.disp);
            else dw(m.disp);
            return;
        }
        if (!m.sym.empty()) {
            db(0x80 | (reg << 3) | m.rm);
            reloc16(R_ABS16, m.sym, m.disp);
            return;
        }
        if (m.disp == 0 && m.rm != 6) { db((reg << 3) | m.rm); return; }
        if (m.disp >= -128 && m.disp <= 127) { db(0x40 | (reg << 3) | m.rm); db(m.disp & 0xFF); return; }
        db(0x80 | (reg << 3) | m.rm);
        dw(m.disp);
    }
    void modrr(int reg, int rm) { db(0xC0 | (reg << 3) | rm); }

    // ---------------- data movement
    void movRR(int d, int s) { if (d != s) { db(0x89); modrr(s, d); } }
    void movRR8(int d, int s) { if (d != s) { db(0x88); modrr(s, d); } }
    void movRI(int r, int imm) { db(0xB8 + r); dw(imm); }
    void movRI8(int r, int imm) { db(0xB0 + r); db(imm); }
    void movRM(int r, const Mem& m) {
        prefix(m);
        if (r == AX && m.rm < 0 && m.seg < 0) { db(0xA1); if (!m.sym.empty()) reloc16(R_ABS16, m.sym, m.disp); else dw(m.disp); return; }
        db(0x8B); modrm(r, m);
    }
    void movMR(const Mem& m, int r) {
        prefix(m);
        if (r == AX && m.rm < 0 && m.seg < 0) { db(0xA3); if (!m.sym.empty()) reloc16(R_ABS16, m.sym, m.disp); else dw(m.disp); return; }
        db(0x89); modrm(r, m);
    }
    void movRM8(int r, const Mem& m) { prefix(m); db(0x8A); modrm(r, m); }
    void movMR8(const Mem& m, int r) { prefix(m); db(0x88); modrm(r, m); }
    void movMI(const Mem& m, int imm) { prefix(m); db(0xC7); modrm(0, m); dw(imm); }
    void movMI8(const Mem& m, int imm) { prefix(m); db(0xC6); modrm(0, m); db(imm); }
    void movRSym(int r, const std::string& sym, int add = 0) { db(0xB8 + r); reloc16(R_ABS16, sym, add); }
    void movRSeg(int r, const std::string& seg) { db(0xB8 + r); reloc16(R_SEG16, seg, 0); }
    void movSR(int sreg, int r) { db(0x8E); modrr(sreg, r); }
    void movRS(int r, int sreg) { db(0x8C); modrr(sreg, r); }
    void movMS(const Mem& m, int sreg) { prefix(m); db(0x8C); modrm(sreg, m); }
    void movSM(int sreg, const Mem& m) { prefix(m); db(0x8E); modrm(sreg, m); }
    void lea(int r, const Mem& m) { db(0x8D); modrm(r, m); }
    void les(int r, const Mem& m) { prefix(m); db(0xC4); modrm(r, m); }
    void lds(int r, const Mem& m) { prefix(m); db(0xC5); modrm(r, m); }
    void xchgAX(int r) { if (r != AX) db(0x90 + r); }
    void push(int r) { db(0x50 + r); }
    void pop(int r) { db(0x58 + r); }
    void pushS(int s) { db(0x06 + (s << 3)); }
    void popS(int s) { db(0x07 + (s << 3)); }
    void pushM(const Mem& m) { prefix(m); db(0xFF); modrm(6, m); }
    void popM(const Mem& m) { prefix(m); db(0x8F); modrm(0, m); }

    // ---------------- arithmetic
    void aluRR(int op, int d, int s) { db((op << 3) | 1); modrr(s, d); }
    void aluRR8(int op, int d, int s) { db((op << 3) | 0); modrr(s, d); }
    void aluRM(int op, int r, const Mem& m) { prefix(m); db((op << 3) | 3); modrm(r, m); }
    void aluMR(int op, const Mem& m, int r) { prefix(m); db((op << 3) | 1); modrm(r, m); }
    void aluRI(int op, int r, int imm) {
        imm = (int16_t)imm;
        if (imm >= -128 && imm <= 127) { db(0x83); modrr(op, r); db(imm & 0xFF); return; }
        if (r == AX) { db((op << 3) | 5); dw(imm); return; }
        db(0x81); modrr(op, r); dw(imm);
    }
    void aluRI8(int op, int r, int imm) { if (r == AL) { db((op << 3) | 4); db(imm); return; } db(0x80); modrr(op, r); db(imm); }
    void aluMI(int op, const Mem& m, int imm) {
        imm = (int16_t)imm;
        prefix(m);
        if (imm >= -128 && imm <= 127) { db(0x83); modrm(op, m); db(imm & 0xFF); return; }
        db(0x81); modrm(op, m); dw(imm);
    }
    void aluMI8(int op, const Mem& m, int imm) { prefix(m); db(0x80); modrm(op, m); db(imm); }
    void test(int a, int b2) { db(0x85); modrr(b2, a); }
    void testRI8(int r, int imm) { if (r == AL) { db(0xA8); db(imm); return; } db(0xF6); modrr(0, r); db(imm); }
    void inc(int r) { db(0x40 + r); }
    void dec(int r) { db(0x48 + r); }
    void incM(const Mem& m, bool word) { prefix(m); db(word ? 0xFF : 0xFE); modrm(0, m); }
    void decM(const Mem& m, bool word) { prefix(m); db(word ? 0xFF : 0xFE); modrm(1, m); }
    void neg(int r) { db(0xF7); modrr(3, r); }
    void not_(int r) { db(0xF7); modrr(2, r); }
    void mul(int r) { db(0xF7); modrr(4, r); }
    void imul(int r) { db(0xF7); modrr(5, r); }
    void div(int r) { db(0xF7); modrr(6, r); }
    void idiv(int r) { db(0xF7); modrr(7, r); }
    void shl1(int r) { db(0xD1); modrr(4, r); }
    void shr1(int r) { db(0xD1); modrr(5, r); }
    void sar1(int r) { db(0xD1); modrr(7, r); }
    void rcl1(int r) { db(0xD1); modrr(2, r); }
    void rcr1(int r) { db(0xD1); modrr(3, r); }
    void shlCL(int r) { db(0xD3); modrr(4, r); }
    void shrCL(int r) { db(0xD3); modrr(5, r); }
    void sarCL(int r) { db(0xD3); modrr(7, r); }
    void cwd() { db(0x99); }
    void cbw() { db(0x98); }

    // ---------------- control flow
    void jmp(int label) { db(0xE9); fixes.push_back({pos(), label, false}); dw(0); }
    void jmpShort(int label) { db(0xEB); fixes.push_back({pos(), label, true}); db(0); }
    void jcc(int cc, int label) {
        // 8086 has only short conditional jumps: use inverted jcc over a near jmp
        db(0x70 | (cc ^ 1)); db(3);
        jmp(label);
    }
    void jccShort(int cc, int label) { db(0x70 | cc); fixes.push_back({pos(), label, true}); db(0); }
    void call(const std::string& sym) { db(0xE8); reloc16(R_REL16, sym, 0); }
    void callFar(const std::string& sym) { db(0x9A); reloc16(R_ABS16, sym, 0); reloc16(R_SEG16, sym, 0); }
    void retf(int n = 0) { if (n) { db(0xCA); dw(n); } else db(0xCB); }
    void callR(int r) { db(0xFF); modrr(2, r); }
    void callFarM(const Mem& m) { prefix(m); db(0xFF); modrm(3, m); }
    void jmpR(int r) { db(0xFF); modrr(4, r); }
    void ret(int n = 0) { if (n) { db(0xC2); dw(n); } else db(0xC3); }
    void iret() { db(0xCF); }
    void int_(int n) { if (n == 3) db(0xCC); else { db(0xCD); db(n); } }
    void loop(int label) { db(0xE2); fixes.push_back({pos(), label, true}); db(0); }

    // ---------------- x87 (each preceded by FWAIT for a real 8087)
    void fw() { db(0x9B); }
    void fpuM(int op, int reg, const Mem& m) { fw(); prefix(m); db(op); modrm(reg, m); }
    void fpu2(int a, int c) { fw(); db(a); db(c); }
    void fldM(int size, const Mem& m) { if (size == 4) fpuM(0xD9, 0, m); else if (size == 8) fpuM(0xDD, 0, m); else fpuM(0xDB, 5, m); }
    void fstpM(int size, const Mem& m) { if (size == 4) fpuM(0xD9, 3, m); else if (size == 8) fpuM(0xDD, 3, m); else fpuM(0xDB, 7, m); }
    void fstM(int size, const Mem& m) { if (size == 4) fpuM(0xD9, 2, m); else fpuM(0xDD, 2, m); }
    void fildW(const Mem& m) { fpuM(0xDF, 0, m); }
    void fildD(const Mem& m) { fpuM(0xDB, 0, m); }
    void fildQ(const Mem& m) { fpuM(0xDF, 5, m); }
    void fistpQ(const Mem& m) { fpuM(0xDF, 7, m); }
    void fstsw(const Mem& m) { fpuM(0xDD, 7, m); }
    void fstcw(const Mem& m) { fpuM(0xD9, 7, m); }
    void fldcw(const Mem& m) { fpuM(0xD9, 5, m); }
    void fpop() { fpu2(0xDD, 0xD8); }   // fstp st(0)

    void finish();   // resolve labels
};

std::vector<uint8_t> linkExe(std::vector<ObjModule*>& mods, const std::string& entry, std::string* mapText, int stackSize);
extern bool g_debugInfo;
// Write NAME.RDB for the debugger after linking (addresses taken from the linked chunks)
bool writeDebugInfo(const std::string& path, std::vector<ObjModule*>& mods, bool win64, std::string* err);
ObjModule* buildRuntimeModule();
