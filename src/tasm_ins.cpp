// tasm_ins.cpp - 8086/186/286 and 8087/287 instruction encoding for the assembler
#include "tasm_int.h"
#include <unordered_set>
#include <unordered_map>

namespace tasm {

static const std::unordered_map<std::string, int>& ccMap() {
    static const std::unordered_map<std::string, int> m = {
        {"JO", 0}, {"JNO", 1}, {"JB", 2}, {"JC", 2}, {"JNAE", 2}, {"JNB", 3}, {"JAE", 3}, {"JNC", 3},
        {"JE", 4}, {"JZ", 4}, {"JNE", 5}, {"JNZ", 5}, {"JBE", 6}, {"JNA", 6}, {"JA", 7}, {"JNBE", 7},
        {"JS", 8}, {"JNS", 9}, {"JP", 10}, {"JPE", 10}, {"JNP", 11}, {"JPO", 11}, {"JL", 12}, {"JNGE", 12},
        {"JGE", 13}, {"JNL", 13}, {"JLE", 14}, {"JNG", 14}, {"JG", 15}, {"JNLE", 15}};
    return m;
}

static const std::unordered_map<std::string, int>& simpleOps() {
    static const std::unordered_map<std::string, int> m = {
        {"AAA", 0x37}, {"AAS", 0x3F}, {"DAA", 0x27}, {"DAS", 0x2F}, {"CBW", 0x98}, {"CWD", 0x99}, {"CLC", 0xF8},
        {"CLD", 0xFC}, {"CLI", 0xFA}, {"CMC", 0xF5}, {"STC", 0xF9}, {"STD", 0xFD}, {"STI", 0xFB}, {"HLT", 0xF4},
        {"NOP", 0x90}, {"PUSHF", 0x9C}, {"POPF", 0x9D}, {"SAHF", 0x9E}, {"LAHF", 0x9F}, {"WAIT", 0x9B},
        {"FWAIT", 0x9B}, {"XLATB", 0xD7}, {"INTO", 0xCE}, {"IRET", 0xCF}, {"MOVSB", 0xA4}, {"MOVSW", 0xA5},
        {"CMPSB", 0xA6}, {"CMPSW", 0xA7}, {"STOSB", 0xAA}, {"STOSW", 0xAB}, {"LODSB", 0xAC}, {"LODSW", 0xAD},
        {"SCASB", 0xAE}, {"SCASW", 0xAF}, {"PUSHA", 0x160}, {"POPA", 0x161}, {"LEAVE", 0x1C9}, {"INSB", 0x16C},
        {"INSW", 0x16D}, {"OUTSB", 0x16E}, {"OUTSW", 0x16F}, {"CLTS", 0x20F06}, {"PUSHAW", 0x160}, {"POPAW", 0x161},
        {"PUSHFW", 0x9C}, {"POPFW", 0x9D}, {"IRETW", 0xCF}};
    return m;
}

// 8087 instructions without operands: code (high byte = first opcode byte), flags 1 = no-wait form
static const std::unordered_map<std::string, int>& fpuSimple() {
    static const std::unordered_map<std::string, int> m = {
        {"FCHS", 0xD9E0}, {"FABS", 0xD9E1}, {"FTST", 0xD9E4}, {"FXAM", 0xD9E5}, {"FLD1", 0xD9E8}, {"FLDL2T", 0xD9E9},
        {"FLDL2E", 0xD9EA}, {"FLDPI", 0xD9EB}, {"FLDLG2", 0xD9EC}, {"FLDLN2", 0xD9ED}, {"FLDZ", 0xD9EE},
        {"F2XM1", 0xD9F0}, {"FYL2X", 0xD9F1}, {"FPTAN", 0xD9F2}, {"FPATAN", 0xD9F3}, {"FXTRACT", 0xD9F4},
        {"FPREM1", 0xD9F5}, {"FDECSTP", 0xD9F6}, {"FINCSTP", 0xD9F7}, {"FPREM", 0xD9F8}, {"FYL2XP1", 0xD9F9},
        {"FSQRT", 0xD9FA}, {"FSINCOS", 0xD9FB}, {"FRNDINT", 0xD9FC}, {"FSCALE", 0xD9FD}, {"FSIN", 0xD9FE},
        {"FCOS", 0xD9FF}, {"FNOP", 0xD9D0}, {"FCOMPP", 0xDED9}, {"FUCOMPP", 0xDAE9}, {"FINIT", 0xDBE3},
        {"FNINIT", 0xDBE3}, {"FCLEX", 0xDBE2}, {"FNCLEX", 0xDBE2}, {"FENI", 0xDBE0}, {"FNENI", 0xDBE0},
        {"FDISI", 0xDBE1}, {"FNDISI", 0xDBE1}, {"FSETPM", 0xDBE4}};
    return m;
}

static const char* kOtherMnemonics[] = {
    "ADD", "OR", "ADC", "SBB", "AND", "SUB", "XOR", "CMP", "TEST", "MOV", "INC", "DEC", "NOT", "NEG", "MUL", "IMUL",
    "DIV", "IDIV", "ROL", "ROR", "RCL", "RCR", "SHL", "SAL", "SHR", "SAR", "PUSH", "POP", "XCHG", "LEA", "LDS", "LES",
    "JMP", "CALL", "RET", "RETN", "RETF", "INT", "IN", "OUT", "MOVS", "CMPS", "STOS", "LODS", "SCAS", "INS", "OUTS",
    "XLAT", "AAM", "AAD", "ENTER", "BOUND", "ARPL", "LAR", "LSL", "LGDT", "LIDT", "SGDT", "SIDT", "LMSW", "SMSW",
    "LLDT", "SLDT", "LTR", "STR", "VERR", "VERW", "ESC", "LOOP", "LOOPE", "LOOPZ", "LOOPNE", "LOOPNZ", "JCXZ",
    "LOCK", "REP", "REPE", "REPZ", "REPNE", "REPNZ", "SEGES", "SEGCS", "SEGSS", "SEGDS",
    "FLD", "FST", "FSTP", "FILD", "FIST", "FISTP", "FBLD", "FBSTP", "FADD", "FMUL", "FCOM", "FCOMP", "FSUB", "FSUBR",
    "FDIV", "FDIVR", "FADDP", "FMULP", "FSUBP", "FSUBRP", "FDIVP", "FDIVRP", "FIADD", "FIMUL", "FICOM", "FICOMP",
    "FISUB", "FISUBR", "FIDIV", "FIDIVR", "FXCH", "FFREE", "FSTSW", "FNSTSW", "FSTCW", "FNSTCW", "FLDCW", "FSTENV",
    "FNSTENV", "FLDENV", "FSAVE", "FNSAVE", "FRSTOR", "FUCOM", "FUCOMP", nullptr};

bool Assembler::isInstruction(const std::string& u) {
    static std::unordered_set<std::string> all;
    if (all.empty()) {
        for (auto& k : ccMap()) all.insert(k.first);
        for (auto& k : simpleOps()) all.insert(k.first);
        for (auto& k : fpuSimple()) all.insert(k.first);
        for (int k = 0; kOtherMnemonics[k]; k++) all.insert(kOtherMnemonics[k]);
    }
    return all.count(u) != 0;
}

void Assembler::requireCpu(int level, const std::string& mn) {
    if (cpu < level) {
        static const char* names[] = {"8086", "80186", "80286", "80286 protected mode", "80386"};
        error(mn + " needs the " + names[level] + " (add a ." + (level == 1 ? "186" : level == 2 ? "286" : "286P") + " directive)");
    }
}

std::vector<Val> Assembler::operands(std::vector<Tok>& t, size_t i) {
    std::vector<Val> out;
    while (t[i].t != 'e') {
        Val v = expr(t, i);
        out.push_back(v);
        if (t[i].t == 'e') break;
        if (t[i].s != ",") fail("Extra characters in operand: " + t[i].s);
        i++;
    }
    return out;
}

// default segment register of a memory operand
int Assembler::defaultSegFor(const Val& m) {
    return m.base == 5 ? 2 : 3;      // [bp...] uses SS, everything else DS
}

void Assembler::segPrefix(const Val& m) {
    if (!m.mem) return;
    int def = defaultSegFor(m);
    if (m.segOv >= 0) {
        if (m.segOv != def) emitB(0x26 + 8 * m.segOv);
        return;
    }
    // ASSUME: find a segment register that addresses the variable's segment
    Sym* target = m.frame;
    Sym* targetGroup = nullptr;
    if (!target && m.sym && m.rel == Val::OFF) {
        Sym* s = m.sym;
        int sg = -1;
        if (s->kind == Sym::LABEL) sg = s->seg;
        else if ((s->kind == Sym::EXTERN || s->kind == Sym::COMM) && s->seg >= 0) sg = s->seg;
        if (sg >= 0 && sg < (int)segs.size()) {
            target = segs[sg].sym;
            if (segs[sg].group >= 0) targetGroup = groups[segs[sg].group].sym;
        }
    }
    if (!target) return;
    if (target->kind == Sym::SEG && target->idx >= 0 && segs[target->idx].group >= 0) targetGroup = groups[segs[target->idx].group].sym;
    auto covers = [&](int r) { return assumeSym[r] && (assumeSym[r] == target || (targetGroup && assumeSym[r] == targetGroup)); };
    if (covers(def)) return;
    static const int order[] = {3, 2, 0, 1};
    for (int r : order) {
        if (r == def) continue;
        if (covers(r)) { emitB(0x26 + 8 * r); return; }
    }
    // nothing assumed for it: no override (MASM would report an error here)
}

void Assembler::modrm(int regField, const Val& m) {
    if (m.regKind == 1 || m.regKind == 2) { emitB(0xC0 | (regField << 3) | m.reg); return; }
    if (!m.mem && !(m.isConst())) { error("Memory operand expected"); }
    if (m.rel == Val::SEGV) error("Segment value used as an address");
    int rm;
    int b = m.base, x = m.index;
    if (b == 3 && x == 6) rm = 0;
    else if (b == 3 && x == 7) rm = 1;
    else if (b == 5 && x == 6) rm = 2;
    else if (b == 5 && x == 7) rm = 3;
    else if (b < 0 && x == 6) rm = 4;
    else if (b < 0 && x == 7) rm = 5;
    else if (b == 5 && x < 0) rm = 6;
    else if (b == 3 && x < 0) rm = 7;
    else rm = -1;
    bool reloc = m.sym && m.rel == Val::OFF && m.sym->kind != Sym::NUM;
    long long d = m.n;
    if (rm < 0) {   // direct address
        emitB((regField << 3) | 6);
        if (reloc) { emitReloc(R_ABS16, m); emitW(0); }
        else emitW((int)d);
        return;
    }
    if (!reloc && d == 0 && rm != 6) { emitB((regField << 3) | rm); return; }
    if (!reloc && d >= -128 && d <= 127) { emitB(0x40 | (regField << 3) | rm); emitB((int)d); return; }
    emitB(0x80 | (regField << 3) | rm);
    if (reloc) { emitReloc(R_ABS16, m); emitW(0); }
    else emitW((int)d);
}

void Assembler::prologue() {
    if (procs.empty()) return;
    ProcInfo& p = procs.back();
    if (p.prologueDone) return;
    p.prologueDone = true;
    if (p.frame) {
        emitB(0x55);                 // push bp
        emitB(0x8B); emitB(0xEC);    // mov bp, sp
        if (p.localBytes) {
            if (p.localBytes <= 127) { emitB(0x83); emitB(0xEC); emitB(p.localBytes); }
            else { emitB(0x81); emitB(0xEC); emitW(p.localBytes); }
        }
    }
    for (int r : p.uses) { if (r >= 8) emitB(0x06 + 8 * (r - 8)); else emitB(0x50 + r); }
}

void Assembler::epilogue() {
    if (procs.empty()) return;
    ProcInfo& p = procs.back();
    for (auto it = p.uses.rbegin(); it != p.uses.rend(); ++it) { int r = *it; if (r >= 8) emitB(0x07 + 8 * (r - 8)); else emitB(0x58 + r); }
    if (p.frame) {
        if (p.localBytes) { emitB(0x8B); emitB(0xE5); }   // mov sp, bp
        emitB(0x5D);                                     // pop bp
    }
}

static bool fitsS8(long long v) { return v >= -128 && v <= 127; }
static bool fitsS8w(long long v) { v &= 0xFFFF; if (v >= 0x8000) v -= 0x10000; return v >= -128 && v <= 127; }

namespace {
struct Ctx {
    Assembler& A;
    explicit Ctx(Assembler& a) : A(a) {}
};
}

// operand size of a two-operand instruction
static int opSize(Assembler& A, const Val& a, const Val& b, const std::string& mn) {
    int sa = (a.regKind == 1) ? 1 : (a.regKind == 2 || a.regKind == 3) ? 2 : (a.mem ? (a.size >= 0xFF00 ? 2 : a.size) : 0);
    int sb = (b.regKind == 1) ? 1 : (b.regKind == 2 || b.regKind == 3) ? 2 : (b.mem ? (b.size >= 0xFF00 ? 2 : b.size) : 0);
    if (a.regKind && b.regKind && sa != sb) { A.error("Operand types do not match"); return sa; }
    if (a.regKind) {
        if (b.mem && sb && sb != sa && !b.sizeSet && !(b.undefined)) {
            if (!(sb == 4 && sa == 2) || true) A.error("Operand types do not match");
        } else if (b.mem && b.sizeSet && sb != sa) A.error("Operand types do not match");
        return sa;
    }
    if (b.regKind) {
        if (a.mem && sa && sa != sb && !a.undefined) A.error("Operand types do not match");
        return sb;
    }
    if (sa == 1 || sa == 2) return sa;
    if (sa == 0 && (a.undefined || a.forward)) return 1;      // optimistic: grows in a later pass if needed
    if (sa > 2) { A.error("Operand types do not match"); return 2; }
    A.error("Argument needs type override (" + mn + ")");
    return 2;
}

static bool isImm(const Val& v) { return !v.mem && v.regKind == 0 && v.base < 0 && v.index < 0; }
static bool isRM(const Val& v) { return v.mem || v.regKind == 1 || v.regKind == 2; }

void Assembler::instruction(const std::string& mnIn, std::vector<Tok>& t, size_t i) {
    needSeg();
    if (curStruct >= 0) fail("Instructions are not allowed in a structure definition");
    beginStmt();
    std::string mn = mnIn;
    i++;
    // prefixes
    for (;;) {
        if (mn == "LOCK") emitB(0xF0);
        else if (mn == "REP" || mn == "REPE" || mn == "REPZ") emitB(0xF3);
        else if (mn == "REPNE" || mn == "REPNZ") emitB(0xF2);
        else if (mn == "SEGES") emitB(0x26);
        else if (mn == "SEGCS") emitB(0x2E);
        else if (mn == "SEGSS") emitB(0x36);
        else if (mn == "SEGDS") emitB(0x3E);
        else break;
        if (t[i].t == 'i' && isInstruction(t[i].u)) { mn = t[i].u; i++; continue; }
        if (t[i].t != 'e') fail("Instruction expected after prefix");
        endStmt();
        return;
    }
    bool frameProc = !procs.empty() && !procs.back().prologueDone && (procs.back().frame || !procs.back().uses.empty());
    if (frameProc) prologue();
    else if (!procs.empty()) procs.back().prologueDone = true;

    // simple one-byte (or two-byte) instructions
    auto sit = simpleOps().find(mn);
    if (sit != simpleOps().end() && t[i].t == 'e') {
        int c = sit->second;
        if (c > 0xFFFF) { requireCpu(CPU286, mn); emitB(c >> 8 & 0xFF); emitB(c & 0xFF); }
        else if (c > 0xFF) { requireCpu(CPU186, mn); emitB(c & 0xFF); }
        else emitB(c);
        endStmt();
        return;
    }
    // 8087
    if (mn[0] == 'F' && mn != "FAR") {
        bool noWait = mn.size() > 2 && mn[1] == 'N' && mn != "FNOP";
        auto fs = fpuSimple().find(mn);
        if (fpu == 0) error("FPU instruction with .NO87: " + mn);
        static const std::unordered_set<std::string> waitForms = {"FINIT", "FCLEX", "FSTSW", "FSTCW", "FSAVE", "FSTENV", "FENI", "FDISI"};
        bool wait = !noWait && mn != "FWAIT" && ((fpu <= 1 && cpu < CPU286) || waitForms.count(mn));
        std::vector<Val> ops = operands(t, i);
        // the FWAIT goes before any segment override prefix
        if (wait) emitB(0x9B);
        if (fs != fpuSimple().end()) {
            if (!ops.empty()) error(mn + " takes no operands");
            emitB(fs->second >> 8); emitB(fs->second & 0xFF);
            endStmt();
            return;
        }
        std::string base = noWait ? "F" + mn.substr(2) : mn;
        auto memOp = [&](int opc, int reg, const Val& m) { segPrefix(m); emitB(opc); modrm(reg, m); };
        auto st = [&](size_t k) { return k < ops.size() && ops[k].regKind == 4; };
        auto sizeOf = [&](const Val& m) { return m.size >= 0xFF00 ? 0 : m.size; };
        if (base == "FLD" || base == "FST" || base == "FSTP") {
            if (ops.size() != 1) fail(mn + " needs one operand");
            int r = base == "FLD" ? 0 : base == "FST" ? 2 : 3;
            if (st(0)) {
                if (base == "FLD") { emitB(0xD9); emitB(0xC0 + ops[0].reg); }
                else { emitB(0xDD); emitB((base == "FST" ? 0xD0 : 0xD8) + ops[0].reg); }
            } else {
                int s = sizeOf(ops[0]);
                if (s == 4) memOp(0xD9, r, ops[0]);
                else if (s == 8) memOp(0xDD, r, ops[0]);
                else if (s == 10 && base != "FST") memOp(0xDB, base == "FLD" ? 5 : 7, ops[0]);
                else fail("Illegal operand size for " + mn);
            }
        } else if (base == "FILD" || base == "FIST" || base == "FISTP") {
            if (ops.size() != 1) fail(mn + " needs one operand");
            int r = base == "FILD" ? 0 : base == "FIST" ? 2 : 3;
            int s = sizeOf(ops[0]);
            if (s == 2) memOp(0xDF, r, ops[0]);
            else if (s == 4) memOp(0xDB, r, ops[0]);
            else if (s == 8 && base != "FIST") memOp(0xDF, base == "FILD" ? 5 : 7, ops[0]);
            else fail("Illegal operand size for " + mn);
        } else if (base == "FBLD" || base == "FBSTP") {
            if (ops.size() != 1) fail(mn + " needs one operand");
            memOp(0xDF, base == "FBLD" ? 4 : 6, ops[0]);
        } else if (base == "FADD" || base == "FMUL" || base == "FCOM" || base == "FCOMP" || base == "FSUB" ||
                   base == "FSUBR" || base == "FDIV" || base == "FDIVR") {
            static const char* names[] = {"FADD", "FMUL", "FCOM", "FCOMP", "FSUB", "FSUBR", "FDIV", "FDIVR"};
            int n = 0;
            for (int k = 0; k < 8; k++) if (base == names[k]) n = k;
            if (ops.empty()) {
                if (n == 2 || n == 3) { emitB(0xD8); emitB(0xD0 + 8 * (n - 2) + 1); }
                else {
                    // no operands: FxxxP ST(1), ST
                    static const int p[] = {0xC1, 0xC9, 0, 0, 0xE9, 0xE1, 0xF9, 0xF1};
                    emitB(0xDE); emitB(p[n]);
                }
            } else if (ops.size() == 1 && st(0)) {
                emitB(0xD8); emitB(0xC0 + 8 * n + ops[0].reg);
            } else if (ops.size() == 1) {
                int s = sizeOf(ops[0]);
                if (s == 4) memOp(0xD8, n, ops[0]);
                else if (s == 8) memOp(0xDC, n, ops[0]);
                else fail("Illegal operand size for " + mn);
            } else if (ops.size() == 2 && st(0) && st(1)) {
                if (n == 2 || n == 3) fail(mn + " takes one operand");
                if (ops[0].reg == 0) { emitB(0xD8); emitB(0xC0 + 8 * n + ops[1].reg); }
                else if (ops[1].reg == 0) {
                    // ST(i), ST: SUB and SUBR (DIV and DIVR) swap
                    int nn = n == 4 ? 5 : n == 5 ? 4 : n == 6 ? 7 : n == 7 ? 6 : n;
                    emitB(0xDC); emitB(0xC0 + 8 * nn + ops[0].reg);
                } else fail("One operand of " + mn + " must be ST");
            } else fail("Illegal operands for " + mn);
        } else if (base == "FADDP" || base == "FMULP" || base == "FSUBP" || base == "FSUBRP" || base == "FDIVP" || base == "FDIVRP") {
            int r = 1;
            if (ops.size() >= 1) { if (!st(0)) fail(mn + " needs ST(i)"); r = ops[0].reg; }
            if (ops.size() == 2 && (!st(1) || ops[1].reg != 0)) fail("Second operand of " + mn + " must be ST");
            int c = base == "FADDP" ? 0xC0 : base == "FMULP" ? 0xC8 : base == "FSUBP" ? 0xE8 : base == "FSUBRP" ? 0xE0 : base == "FDIVP" ? 0xF8 : 0xF0;
            emitB(0xDE); emitB(c + r);
        } else if (base == "FIADD" || base == "FIMUL" || base == "FICOM" || base == "FICOMP" || base == "FISUB" ||
                   base == "FISUBR" || base == "FIDIV" || base == "FIDIVR") {
            static const char* names[] = {"FIADD", "FIMUL", "FICOM", "FICOMP", "FISUB", "FISUBR", "FIDIV", "FIDIVR"};
            int n = 0;
            for (int k = 0; k < 8; k++) if (base == names[k]) n = k;
            if (ops.size() != 1) fail(mn + " needs one operand");
            int s = sizeOf(ops[0]);
            if (s == 2) memOp(0xDE, n, ops[0]);
            else if (s == 4) memOp(0xDA, n, ops[0]);
            else fail("Illegal operand size for " + mn);
        } else if (base == "FXCH") {
            emitB(0xD9); emitB(0xC8 + (ops.empty() ? 1 : ops[0].reg));
        } else if (base == "FFREE") {
            if (ops.size() != 1 || !st(0)) fail("FFREE needs ST(i)");
            emitB(0xDD); emitB(0xC0 + ops[0].reg);
        } else if (base == "FUCOM" || base == "FUCOMP") {
            emitB(0xDD); emitB((base == "FUCOM" ? 0xE0 : 0xE8) + (ops.empty() ? 1 : ops[0].reg));
        } else if (base == "FSTSW") {
            if (ops.size() == 1 && ops[0].regKind == 2 && ops[0].reg == 0) { if (fpu < 2) error("FSTSW AX needs a 287 (.287)"); emitB(0xDF); emitB(0xE0); }
            else if (ops.size() == 1) memOp(0xDD, 7, ops[0]);
            else fail("FSTSW needs one operand");
        } else if (base == "FSTCW" || base == "FLDCW" || base == "FSTENV" || base == "FLDENV" || base == "FSAVE" || base == "FRSTOR") {
            if (ops.size() != 1) fail(mn + " needs one operand");
            if (base == "FSTCW") memOp(0xD9, 7, ops[0]);
            else if (base == "FLDCW") memOp(0xD9, 5, ops[0]);
            else if (base == "FSTENV") memOp(0xD9, 6, ops[0]);
            else if (base == "FLDENV") memOp(0xD9, 4, ops[0]);
            else if (base == "FSAVE") memOp(0xDD, 6, ops[0]);
            else memOp(0xDD, 4, ops[0]);
        } else fail("Unknown FPU instruction " + mn);
        endStmt();
        return;
    }

    std::vector<Val> ops;
    // TASM: PUSH/POP with several registers separated by blanks
    if ((mn == "PUSH" || mn == "POP") && t[i].t == 'i' && t[i + 1].t == 'i') {
        size_t k = i;
        bool allRegs = true;
        while (t[k].t == 'i') { int a, b; if (!isRegName(t[k].u, &a, &b)) allRegs = false; k++; }
        if (allRegs && t[k].t == 'e') {
            for (size_t q = i; q < k; q++) {
                int kind, r;
                isRegName(t[q].u, &kind, &r);
                if (kind == 2) emitB((mn == "PUSH" ? 0x50 : 0x58) + r);
                else if (kind == 3) { if (mn == "POP" && r == 1) fail("POP CS is not allowed"); emitB((mn == "PUSH" ? 0x06 : 0x07) + 8 * r); }
                else fail("Illegal register for " + mn);
            }
            endStmt();
            return;
        }
    }
    ops = operands(t, i);
    size_t n = ops.size();
    auto need = [&](size_t c) { if (n != c) fail(strfmt("%s needs %d operand%s", mn.c_str(), (int)c, c == 1 ? "" : "s")); };

    // ---- ALU
    static const char* alu[] = {"ADD", "OR", "ADC", "SBB", "AND", "SUB", "XOR", "CMP"};
    for (int k = 0; k < 8; k++) {
        if (mn != alu[k]) continue;
        need(2);
        Val& a = ops[0]; Val& b = ops[1];
        if (a.regKind == 3 || b.regKind == 3) fail("Segment register not allowed with " + mn);
        if (isImm(b)) {
            if (!isRM(a)) fail("Illegal destination for " + mn);
            int sz = opSize(*this, a, b, mn);
            bool reloc = b.rel != Val::NONE && b.sym;
            if (a.regKind && a.reg == 0 && (sz == 1 || reloc || !fitsS8w(b.n))) {
                emitB((k << 3) | (sz == 1 ? 4 : 5));
                emitImm(b, sz);
            } else if (sz == 2 && !reloc && fitsS8w(b.n)) {
                segPrefix(a); emitB(0x83); modrm(k, a); emitB((int)b.n);
            } else {
                segPrefix(a); emitB(sz == 1 ? 0x80 : 0x81); modrm(k, a); emitImm(b, sz);
            }
        } else if (a.regKind == 1 || a.regKind == 2) {
            int sz = opSize(*this, a, b, mn);
            segPrefix(b); emitB((k << 3) | (sz == 1 ? 2 : 3)); modrm(a.reg, b);
        } else if (b.regKind == 1 || b.regKind == 2) {
            int sz = opSize(*this, a, b, mn);
            segPrefix(a); emitB((k << 3) | (sz == 1 ? 0 : 1)); modrm(b.reg, a);
        } else fail("Illegal operands for " + mn);
        endStmt();
        return;
    }
    if (mn == "TEST") {
        need(2);
        Val a = ops[0], b = ops[1];
        if (isImm(a) && !isImm(b)) std::swap(a, b);
        if (isImm(b)) {
            int sz = opSize(*this, a, b, mn);
            if (a.regKind && a.reg == 0) { emitB(sz == 1 ? 0xA8 : 0xA9); emitImm(b, sz); }
            else { segPrefix(a); emitB(sz == 1 ? 0xF6 : 0xF7); modrm(0, a); emitImm(b, sz); }
        } else {
            if (!(b.regKind == 1 || b.regKind == 2)) std::swap(a, b);
            if (!(b.regKind == 1 || b.regKind == 2)) fail("Illegal operands for TEST");
            if (a.regKind == 1 || a.regKind == 2) std::swap(a, b);    // reg,reg: first operand in the reg field
            int sz = opSize(*this, a, b, mn);
            segPrefix(a); emitB(sz == 1 ? 0x84 : 0x85); modrm(b.reg, a);
        }
        endStmt();
        return;
    }
    if (mn == "MOV") {
        need(2);
        Val& a = ops[0]; Val& b = ops[1];
        if (a.regKind == 3) {
            if (a.reg == 1) error("MOV to CS is not allowed");
            if (!(b.regKind == 2 || b.mem)) fail("Illegal source for MOV to a segment register");
            if (b.mem && b.size && b.size != 2 && b.size < 0xFF00) error("Operand types do not match");
            segPrefix(b); emitB(0x8E); modrm(a.reg, b);
        } else if (b.regKind == 3) {
            if (!(a.regKind == 2 || a.mem)) fail("Illegal destination for MOV from a segment register");
            if (a.mem && a.size && a.size != 2 && a.size < 0xFF00) error("Operand types do not match");
            segPrefix(a); emitB(0x8C); modrm(b.reg, a);
        } else if (isImm(b)) {
            int sz = opSize(*this, a, b, mn);
            if (a.regKind == 1 || a.regKind == 2) { emitB((sz == 1 ? 0xB0 : 0xB8) + a.reg); emitImm(b, sz); }
            else if (a.mem) { segPrefix(a); emitB(sz == 1 ? 0xC6 : 0xC7); modrm(0, a); emitImm(b, sz); }
            else fail("Illegal destination for MOV");
        } else if ((a.regKind == 1 || a.regKind == 2) && a.reg == 0 && b.mem && b.base < 0 && b.index < 0) {
            int sz = opSize(*this, a, b, mn);
            segPrefix(b); emitB(sz == 1 ? 0xA0 : 0xA1);
            if (b.sym && b.rel == Val::OFF && b.sym->kind != Sym::NUM) { emitReloc(R_ABS16, b); emitW(0); } else emitW((int)b.n);
        } else if ((b.regKind == 1 || b.regKind == 2) && b.reg == 0 && a.mem && a.base < 0 && a.index < 0) {
            int sz = opSize(*this, a, b, mn);
            segPrefix(a); emitB(sz == 1 ? 0xA2 : 0xA3);
            if (a.sym && a.rel == Val::OFF && a.sym->kind != Sym::NUM) { emitReloc(R_ABS16, a); emitW(0); } else emitW((int)a.n);
        } else if (a.regKind == 1 || a.regKind == 2) {
            int sz = opSize(*this, a, b, mn);
            if (b.regKind == 1 || b.regKind == 2 || b.mem) { segPrefix(b); emitB(sz == 1 ? 0x8A : 0x8B); modrm(a.reg, b); }
            else fail("Illegal source for MOV");
        } else if (a.mem && (b.regKind == 1 || b.regKind == 2)) {
            int sz = opSize(*this, a, b, mn);
            segPrefix(a); emitB(sz == 1 ? 0x88 : 0x89); modrm(b.reg, a);
        } else if (a.mem && b.mem) fail("Memory to memory MOV is not possible");
        else fail("Illegal operands for MOV");
        endStmt();
        return;
    }
    if (mn == "INC" || mn == "DEC") {
        need(1);
        Val& a = ops[0];
        int r = mn == "INC" ? 0 : 1;
        if (a.regKind == 2) emitB((r ? 0x48 : 0x40) + a.reg);
        else if (a.regKind == 1) { emitB(0xFE); modrm(r, a); }
        else if (a.mem) {
            int sz = a.size >= 0xFF00 ? 2 : a.size;
            if (sz != 1 && sz != 2) { if (a.undefined) sz = 1; else fail("Argument needs type override (" + mn + ")"); }
            segPrefix(a); emitB(sz == 1 ? 0xFE : 0xFF); modrm(r, a);
        } else fail("Illegal operand for " + mn);
        endStmt();
        return;
    }
    if (mn == "NOT" || mn == "NEG" || mn == "MUL" || mn == "IMUL" || mn == "DIV" || mn == "IDIV") {
        int r = mn == "NOT" ? 2 : mn == "NEG" ? 3 : mn == "MUL" ? 4 : mn == "IMUL" ? 5 : mn == "DIV" ? 6 : 7;
        if (mn == "IMUL" && n >= 2) {
            requireCpu(CPU186, "IMUL with an immediate");
            Val dst = ops[0], src = n == 3 ? ops[1] : ops[0], imm = ops[n - 1];
            if (dst.regKind != 2 || !isImm(imm) || !isRM(src)) fail("Illegal operands for IMUL");
            segPrefix(src);
            if (imm.rel == Val::NONE && fitsS8w(imm.n)) { emitB(0x6B); modrm(dst.reg, src); emitB((int)imm.n); }
            else { emitB(0x69); modrm(dst.reg, src); emitImm(imm, 2); }
            endStmt();
            return;
        }
        need(1);
        Val& a = ops[0];
        int sz = a.regKind == 1 ? 1 : a.regKind == 2 ? 2 : (a.size >= 0xFF00 ? 2 : a.size);
        if (!isRM(a)) fail("Illegal operand for " + mn);
        if (sz != 1 && sz != 2) { if (a.undefined) sz = 1; else fail("Argument needs type override (" + mn + ")"); }
        segPrefix(a); emitB(sz == 1 ? 0xF6 : 0xF7); modrm(r, a);
        endStmt();
        return;
    }
    if (mn == "ROL" || mn == "ROR" || mn == "RCL" || mn == "RCR" || mn == "SHL" || mn == "SAL" || mn == "SHR" || mn == "SAR") {
        int r = mn == "ROL" ? 0 : mn == "ROR" ? 1 : mn == "RCL" ? 2 : mn == "RCR" ? 3 : mn == "SHR" ? 5 : mn == "SAR" ? 7 : 4;
        need(2);
        Val& a = ops[0]; Val& b = ops[1];
        if (!isRM(a)) fail("Illegal operand for " + mn);
        int sz = a.regKind == 1 ? 1 : a.regKind == 2 ? 2 : (a.size >= 0xFF00 ? 2 : a.size);
        if (sz != 1 && sz != 2) { if (a.undefined) sz = 1; else fail("Argument needs type override (" + mn + ")"); }
        if (b.regKind == 1 && b.reg == 1) { segPrefix(a); emitB(sz == 1 ? 0xD2 : 0xD3); modrm(r, a); }
        else if (isImm(b) && b.n == 1 && b.rel == Val::NONE) { segPrefix(a); emitB(sz == 1 ? 0xD0 : 0xD1); modrm(r, a); }
        else if (isImm(b)) {
            requireCpu(CPU186, mn + " by an immediate count other than 1");
            segPrefix(a); emitB(sz == 1 ? 0xC0 : 0xC1); modrm(r, a); emitImm(b, 1);
        } else fail("Shift count must be 1, CL or a constant");
        endStmt();
        return;
    }
    if (mn == "PUSH" || mn == "POP") {
        need(1);
        Val& a = ops[0];
        bool push = mn == "PUSH";
        if (a.regKind == 2) emitB((push ? 0x50 : 0x58) + a.reg);
        else if (a.regKind == 3) { if (!push && a.reg == 1) fail("POP CS is not allowed"); emitB((push ? 0x06 : 0x07) + 8 * a.reg); }
        else if (a.regKind == 1) fail("Can't " + mn + " a byte register");
        else if (a.mem) {
            if (a.size == 1 || (a.size > 2 && a.size < 0xFF00)) error("Operand types do not match");
            segPrefix(a); emitB(push ? 0xFF : 0x8F); modrm(push ? 6 : 0, a);
        } else if (push && isImm(a)) {
            requireCpu(CPU186, "PUSH immediate");
            if (a.rel == Val::NONE && fitsS8w(a.n)) { emitB(0x6A); emitB((int)a.n); }
            else { emitB(0x68); emitImm(a, 2); }
        } else fail("Illegal operand for " + mn);
        endStmt();
        return;
    }
    if (mn == "XCHG") {
        need(2);
        Val a = ops[0], b = ops[1];
        int sz = opSize(*this, a, b, mn);
        if (sz == 2 && a.regKind == 2 && b.regKind == 2 && (a.reg == 0 || b.reg == 0)) emitB(0x90 + (a.reg == 0 ? b.reg : a.reg));
        else {
            if (!(b.regKind == 1 || b.regKind == 2)) std::swap(a, b);
            if (!(b.regKind == 1 || b.regKind == 2)) fail("Illegal operands for XCHG");
            if (a.regKind == 1 || a.regKind == 2) std::swap(a, b);
            segPrefix(a); emitB(sz == 1 ? 0x86 : 0x87); modrm(b.reg, a);
        }
        endStmt();
        return;
    }
    if (mn == "LEA" || mn == "LDS" || mn == "LES") {
        need(2);
        if (ops[0].regKind != 2 || !ops[1].mem) fail("Illegal operands for " + mn);
        if (mn != "LEA") segPrefix(ops[1]);
        else if (ops[1].segOv >= 0) {}
        emitB(mn == "LEA" ? 0x8D : mn == "LDS" ? 0xC5 : 0xC4);
        modrm(ops[0].reg, ops[1]);
        endStmt();
        return;
    }
    if (mn == "BOUND" || mn == "ARPL" || mn == "LAR" || mn == "LSL") {
        need(2);
        if (mn == "BOUND") requireCpu(CPU186, mn); else requireCpu(CPU286P, mn);
        if (mn == "ARPL") {
            if (ops[1].regKind != 2 || !isRM(ops[0])) fail("Illegal operands for ARPL");
            segPrefix(ops[0]); emitB(0x63); modrm(ops[1].reg, ops[0]);
        } else {
            if (ops[0].regKind != 2 || !isRM(ops[1])) fail("Illegal operands for " + mn);
            segPrefix(ops[1]);
            if (mn == "BOUND") emitB(0x62); else { emitB(0x0F); emitB(mn == "LAR" ? 0x02 : 0x03); }
            modrm(ops[0].reg, ops[1]);
        }
        endStmt();
        return;
    }
    {
        static const std::unordered_map<std::string, int> sys = {
            {"SLDT", 0x000}, {"STR", 0x001}, {"LLDT", 0x002}, {"LTR", 0x003}, {"VERR", 0x004}, {"VERW", 0x005},
            {"SGDT", 0x100}, {"SIDT", 0x101}, {"LGDT", 0x102}, {"LIDT", 0x103}, {"SMSW", 0x104}, {"LMSW", 0x106}};
        auto it = sys.find(mn);
        if (it != sys.end()) {
            need(1);
            requireCpu(mn == "SMSW" || mn == "LMSW" || mn == "SGDT" || mn == "SIDT" ? CPU286 : CPU286P, mn);
            if (!isRM(ops[0])) fail("Illegal operand for " + mn);
            segPrefix(ops[0]); emitB(0x0F); emitB(it->second >> 8); modrm(it->second & 7, ops[0]);
            endStmt();
            return;
        }
    }
    // ---- control transfer
    auto cc = ccMap().find(mn);
    bool isLoop = mn == "LOOP" || mn == "LOOPE" || mn == "LOOPZ" || mn == "LOOPNE" || mn == "LOOPNZ" || mn == "JCXZ";
    if (cc != ccMap().end() || isLoop || mn == "JMP" || mn == "CALL") {
        need(1);
        Val v = ops[0];
        bool isCall = mn == "CALL";
        if (mn == "JMP" || isCall) {
            // indirect forms
            if (v.regKind == 2) { emitB(0xFF); modrm(isCall ? 2 : 4, v); endStmt(); return; }
            if (v.regKind) fail("Illegal operand for " + mn);
            bool codeLabel = v.sym && ((v.sym->kind == Sym::LABEL && v.sym->isCode) || ((v.sym->kind == Sym::EXTERN) && (v.sym->type == SZ_NEAR || v.sym->type == SZ_FAR)));
            if (v.dist && v.sym && (v.sym->kind == Sym::LABEL || v.sym->kind == Sym::EXTERN) && v.base < 0 && v.index < 0 && !v.sizeSet) codeLabel = true;
            if (v.sizeSet && v.base < 0 && v.index < 0 && v.sym && (v.size == SZ_NEAR || v.size == SZ_FAR)) codeLabel = true;
            bool indirect = v.mem && !codeLabel && !(v.undefined && v.base < 0 && v.index < 0 && !v.sizeSet);
            if (indirect) {
                int sz = v.size;
                bool far = sz == 4 || sz == SZ_FAR;
                if (!(sz == 2 || sz == 4 || sz == SZ_NEAR || sz == SZ_FAR)) {
                    if (v.base >= 0 || v.index >= 0) far = false;
                    else fail("Illegal operand size for indirect " + mn);
                }
                segPrefix(v); emitB(0xFF); modrm(isCall ? (far ? 3 : 2) : (far ? 5 : 4), v);
                endStmt();
                return;
            }
        }
        if (!v.sym && v.rel == Val::NONE) {
            // absolute target: only a far jump/call to seg:off written as constants is meaningful
            fail("Illegal jump target");
        }
        Sym* s = v.sym;
        int dist = v.dist;               // 1 short 2 near 3 far
        if (!dist && s) {
            int ty = s->kind == Sym::LABEL || s->kind == Sym::EXTERN ? s->type : 0;
            if (ty == SZ_FAR && !(s->kind == Sym::LABEL && s->seg == curSeg && !isCall && false)) dist = 3;
            else dist = 0;
        }
        int tseg = symSeg(s);
        if (!dist && s && s->kind == Sym::LABEL && tseg >= 0 && tseg != curSeg) {
            bool sameFrame = segs[tseg].group >= 0 && segs[tseg].group == segs[curSeg].group;
            if (segs[tseg].isAt || (v.frame && !sameFrame)) dist = 3;
        }
        bool local = s && (s->kind == Sym::LABEL || s->kind == Sym::SEG) && tseg == curSeg && s->pass >= pass - 1;
        bool known = local && s->pass >= pass - 1;
        long long target = known ? labelValue(s) + v.n : 0;
        int baseLen = (int)ib.size();
        if (dist == 3) {
            if (cc != ccMap().end() || isLoop) fail("Conditional jump can't be FAR");
            emitB(isCall ? 0x9A : 0xEA);
            Val off = v; off.rel = Val::OFF;
            emitReloc(R_ABS16, off); emitW(0);
            Val sg = v; sg.rel = Val::SEGV; sg.n = 0;
            emitReloc(R_SEG16, sg); emitW(0);
            endStmt();
            return;
        }
        if (s && s->kind == Sym::LABEL && s->type == SZ_FAR && !v.dist && isCall) {}
        long long here = stmtStart + baseLen;
        if (isCall) {
            emitB(0xE8);
            if (known) emitW((int)(target - (here + 3)));
            else { emitReloc(R_REL16, v); emitW(0); }
            endStmt();
            return;
        }
        int ms = minSize();
        bool undefinedTarget = !s || s->kind == Sym::UNDEF || (v.undefined && !known);
        if (mn == "JMP") {
            long long rel2 = target - (here + 2);
            bool canShort = known ? fitsS8(rel2) : (undefinedTarget || false);
            if (dist == 1) {
                emitB(0xEB);
                if (known) { if (!fitsS8(rel2)) error(strfmt("Relative jump out of range by %lld bytes", rel2 > 0 ? rel2 - 127 : -128 - rel2)); emitB((int)rel2); }
                else if (undefinedTarget) emitB(0);
                else { emitReloc(R_REL8, v); emitB(0); }
            } else if (canShort && dist != 2 && ms <= baseLen + 2) {
                emitB(0xEB); emitB(known ? (int)rel2 : 0);
            } else {
                emitB(0xE9);
                if (known) emitW((int)(target - (here + 3)));
                else if (undefinedTarget) emitW(0);
                else { emitReloc(R_REL16, v); emitW(0); }
            }
            endStmt();
            return;
        }
        // conditional jumps and loops
        int op;
        if (cc != ccMap().end()) op = 0x70 + cc->second;
        else op = mn == "LOOP" ? 0xE2 : (mn == "LOOPE" || mn == "LOOPZ") ? 0xE1 : (mn == "LOOPNE" || mn == "LOOPNZ") ? 0xE0 : 0xE3;
        long long rel2 = target - (here + 2);
        bool fits = known ? fitsS8(rel2) : undefinedTarget;
        if (isLoop || dist == 1) {
            emitB(op);
            if (known) {
                if (!fitsS8(rel2)) error(strfmt("Relative jump out of range by %lld bytes", rel2 > 0 ? rel2 - 127 : -128 - rel2));
                emitB((int)rel2);
            } else if (undefinedTarget) emitB(0);
            else { emitReloc(R_REL8, v); emitB(0); }
        } else if (fits && ms <= baseLen + 2) {
            emitB(op); emitB(known ? (int)rel2 : 0);
        } else {
            // out of range: inverted condition around a near jump
            emitB(op ^ 1); emitB(3);
            emitB(0xE9);
            if (known) emitW((int)(target - (here + 5)));
            else if (undefinedTarget) emitW(0);
            else { emitReloc(R_REL16, v); emitW(0); }
        }
        endStmt();
        return;
    }
    if (mn == "RET" || mn == "RETN" || mn == "RETF") {
        bool far = mn == "RETF" || (mn == "RET" && !procs.empty() && procs.back().far);
        long long popn = -1;
        if (n == 1) { if (!isImm(ops[0])) fail("RET needs a constant"); popn = ops[0].n; }
        else if (n > 1) fail("RET takes at most one operand");
        if (!procs.empty() && (procs.back().frame || !procs.back().uses.empty())) {
            epilogue();
            ProcInfo& p = procs.back();
            if (popn < 0 && (p.lang == 2 || p.lang == 3 || p.lang == 4 || p.lang == 6) && p.argBytes) popn = p.argBytes;
        }
        if (popn > 0) { emitB(far ? 0xCA : 0xC2); emitW((int)popn); }
        else emitB(far ? 0xCB : 0xC3);
        endStmt();
        return;
    }
    if (mn == "INT") {
        need(1);
        if (!isImm(ops[0])) fail("INT needs a constant");
        if (ops[0].n == 3) emitB(0xCC); else { emitB(0xCD); emitImm(ops[0], 1); }
        endStmt();
        return;
    }
    if (mn == "IN" || mn == "OUT") {
        need(2);
        bool in = mn == "IN";
        Val acc = in ? ops[0] : ops[1], port = in ? ops[1] : ops[0];
        if (!(acc.regKind == 1 || acc.regKind == 2) || acc.reg != 0) fail(mn + " needs AL or AX");
        int w = acc.regKind == 2 ? 1 : 0;
        if (port.regKind == 2 && port.reg == 2) emitB((in ? 0xEC : 0xEE) + w);
        else if (isImm(port)) { emitB((in ? 0xE4 : 0xE6) + w); emitImm(port, 1); }
        else fail("Port must be DX or a constant");
        endStmt();
        return;
    }
    if (mn == "MOVS" || mn == "CMPS" || mn == "STOS" || mn == "LODS" || mn == "SCAS" || mn == "INS" || mn == "OUTS") {
        int sz = 0;
        for (auto& o : ops) { int s = o.regKind == 1 ? 1 : o.regKind == 2 ? 2 : (o.size >= 0xFF00 ? 0 : o.size); if (s && !sz) sz = s; }
        if (sz != 1 && sz != 2) fail("Argument needs type override (" + mn + ")");
        // source operand (DS:SI) may have a segment override
        const Val* src = nullptr;
        if (mn == "MOVS" && n == 2) src = &ops[1];
        else if (mn == "CMPS" && n == 2) src = &ops[0];
        else if (mn == "LODS" && n == 1) src = &ops[0];
        else if (mn == "OUTS" && n == 2) src = &ops[1];
        if (src && src->mem) {
            int ov = src->segOv;
            if (ov < 0) {
                // ASSUME based override for a variable
                size_t before = ib.size();
                segPrefix(*src);
                (void)before;
            } else if (ov != 3) emitB(0x26 + 8 * ov);
        }
        int base = mn == "MOVS" ? 0xA4 : mn == "CMPS" ? 0xA6 : mn == "STOS" ? 0xAA : mn == "LODS" ? 0xAC : mn == "SCAS" ? 0xAE : mn == "INS" ? 0x6C : 0x6E;
        if (mn == "INS" || mn == "OUTS") requireCpu(CPU186, mn);
        emitB(base + (sz == 2 ? 1 : 0));
        endStmt();
        return;
    }
    if (mn == "XLAT") {
        if (n == 1 && ops[0].mem) {
            if (ops[0].segOv >= 0 && ops[0].segOv != 3) emitB(0x26 + 8 * ops[0].segOv);
            else if (ops[0].segOv < 0) segPrefix(ops[0]);
        }
        emitB(0xD7);
        endStmt();
        return;
    }
    if (mn == "AAM" || mn == "AAD") {
        emitB(mn == "AAM" ? 0xD4 : 0xD5);
        if (n == 1) emitImm(ops[0], 1); else emitB(0x0A);
        endStmt();
        return;
    }
    if (mn == "ENTER") {
        need(2);
        requireCpu(CPU186, mn);
        emitB(0xC8); emitImm(ops[0], 2); emitImm(ops[1], 1);
        endStmt();
        return;
    }
    if (mn == "ESC") {
        need(2);
        long long c = ops[0].n;
        if (c < 0 || c > 63) fail("ESC code must be 0..63");
        segPrefix(ops[1]);
        emitB(0xD8 + (int)(c >> 3)); modrm((int)(c & 7), ops[1]);
        endStmt();
        return;
    }
    if (sit != simpleOps().end()) fail(mn + " takes no operands");
    fail("Unknown instruction " + mn);
}

} // namespace tasm
