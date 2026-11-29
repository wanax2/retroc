// tasm_expr.cpp - assembler expressions (MASM operator set and precedence)
#include "tasm_int.h"

namespace tasm {

static int g_bracket = 0;   // nesting of [] while evaluating

static int binPrec(const Tok& t) {
    if (t.t == 'o') {
        if (t.s == "+" || t.s == "-") return 5;
        if (t.s == "*" || t.s == "/") return 6;
        return -1;
    }
    if (t.t != 'i') return -1;
    const std::string& u = t.u;
    if (u == "OR" || u == "XOR") return 1;
    if (u == "AND") return 2;
    if (u == "EQ" || u == "NE" || u == "LT" || u == "LE" || u == "GT" || u == "GE") return 4;
    if (u == "MOD" || u == "SHL" || u == "SHR") return 6;
    return -1;
}

int Assembler::typeSizeOf(const std::string& u, int* structIdx) {
    if (structIdx) *structIdx = -1;
    if (u == "BYTE" || u == "SBYTE" || u == "DB") return 1;
    if (u == "WORD" || u == "SWORD" || u == "DW") return 2;
    if (u == "DWORD" || u == "SDWORD" || u == "DD" || u == "REAL4") return 4;
    if (u == "FWORD" || u == "PWORD" || u == "DF" || u == "DP") return 6;
    if (u == "QWORD" || u == "DQ" || u == "REAL8") return 8;
    if (u == "TBYTE" || u == "DT" || u == "REAL10") return 10;
    if (u == "NEAR" || u == "NEAR16" || (u == "PROC" && model >= 0 && !(model == 2 || model == 4 || model == 5))) return SZ_NEAR;
    if (u == "PROC") return SZ_FAR;
    if (u == "FAR" || u == "FAR16") return SZ_FAR;
    Sym* s = findSym(u);
    if (s && s->kind == Sym::STRUCT) { if (structIdx) *structIdx = s->idx; return structs[s->idx].size; }
    if (s && s->kind == Sym::RECORD) { int w = records[s->idx].width; return w <= 8 ? 1 : w <= 16 ? 2 : 4; }
    return 0;
}

void Assembler::addVals(Val& a, const Val& b, int sign) {
    if (b.regKind) { error("Illegal use of register"); return; }
    if (a.regKind) { error("Illegal use of register"); return; }
    a.n += sign * b.n;
    if (b.sym && b.rel != Val::NONE) {
        if (sign < 0) { error("Can't subtract a relocatable symbol"); }
        else if (a.sym && a.rel != Val::NONE) error("Can't add two relocatable symbols");
        else { a.sym = b.sym; a.rel = b.rel; }
    } else if (b.sym && !a.sym) a.sym = b.sym;
    if (b.base >= 0) { if (a.base >= 0) error("Illegal indexing mode"); else a.base = b.base; }
    if (b.index >= 0) { if (a.index >= 0) error("Illegal indexing mode"); else a.index = b.index; }
    if (sign < 0 && (b.base >= 0 || b.index >= 0)) error("Illegal indexing mode");
    a.mem = a.mem || b.mem;
    if (!a.size && b.size) { a.size = b.size; a.structIdx = b.structIdx; }
    if (a.segOv < 0) a.segOv = b.segOv;
    if (!a.frame) a.frame = b.frame;
    if (!a.dist) a.dist = b.dist;
    a.undefined = a.undefined || b.undefined;
    a.forward = a.forward || b.forward;
}

static bool isTypeWord(const std::string& u) {
    return u == "BYTE" || u == "SBYTE" || u == "WORD" || u == "SWORD" || u == "DWORD" || u == "SDWORD" || u == "FWORD" ||
           u == "PWORD" || u == "QWORD" || u == "TBYTE" || u == "NEAR" || u == "FAR" || u == "PROC" || u == "REAL4" ||
           u == "REAL8" || u == "REAL10" || u == "NEAR16" || u == "FAR16";
}

Val Assembler::primary(std::vector<Tok>& t, size_t& i) {
    Val v;
    Tok& k = t[i];
    if (k.t == 'n') { v.n = k.v; i++; return v; }
    if (k.t == 'f') { v.isFloat = true; v.f = parseReal(k.s); i++; return v; }
    if (k.t == 's') {
        v.isStr = true; v.str = k.s;
        long long x = 0;
        for (size_t q = 0; q < k.s.size() && q < 8; q++) x = (x << 8) | (unsigned char)k.s[q];
        v.n = x;
        i++;
        return v;
    }
    if (k.t == 'o') {
        if (k.s == "(") {
            i++;
            v = expr(t, i);
            if (t[i].s != ")") fail("')' expected");
            i++;
            return v;
        }
        if (k.s == "[") {
            i++;
            struct BG { BG() { g_bracket++; } ~BG() { g_bracket--; } } bg;
            v = expr(t, i);
            if (t[i].s != "]") fail("']' expected");
            i++;
            if (v.regKind == 2) {
                int r = v.reg; v.regKind = 0; v.reg = -1;
                if (r == 3 || r == 5) v.base = r; else if (r == 6 || r == 7) v.index = r; else fail("Illegal indexing mode");
            } else if (v.regKind) fail("Illegal indexing mode");
            v.mem = true;
            return v;
        }
        if (k.s == "<") {
            // structure / record initializer: capture the raw text up to the matching '>'
            int depth = 0;
            size_t j = i;
            for (; t[j].t != 'e'; j++) {
                if (t[j].t == 'o' && t[j].s == "<") depth++;
                else if (t[j].t == 'o' && t[j].s == ">") { if (--depth == 0) break; }
            }
            if (t[j].t == 'e') fail("'>' expected");
            v.hasStructInit = true;
            v.structInit = curLineText.size() >= t[j].pos ? curLineText.substr(t[i].end, t[j].pos - t[i].end) : "";
            i = j + 1;
            return v;
        }
        fail("Syntax error in expression at '" + k.s + "'");
    }
    if (k.t != 'i') fail("Expression expected");
    std::string u = k.u;
    i++;
    if (u == "$") {
        if (curStruct >= 0) { v.n = structOffset; return v; }
        needSeg();
        v.sym = segs[curSeg].sym; v.rel = Val::OFF; v.n = stmtStart;
        v.size = SZ_NEAR;
        return v;
    }
    int rk, rn;
    if (isRegName(u, &rk, &rn)) {
        if (rk == 5) fail("386 registers are not supported: " + k.s);
        if (rk == 4) {
            // ST or ST(i)
            if (t[i].s == "(") {
                i++;
                long long n = constExpr(t, i);
                if (t[i].s != ")") fail("')' expected");
                i++;
                if (n < 0 || n > 7) fail("Illegal FPU register");
                rn = (int)n;
            }
        }
        if (g_bracket > 0 && rk == 2) {
            if (rn == 3 || rn == 5) v.base = rn; else if (rn == 6 || rn == 7) v.index = rn; else fail("Illegal indexing mode");
            v.mem = true;
            return v;
        }
        v.regKind = rk; v.reg = rn;
        v.size = rk == 1 ? 1 : rk == 4 ? 10 : 2;
        return v;
    }
    if (u == "@F" || u == "@B") {
        std::string nm = "??ANON" + std::to_string(u == "@F" ? anonCount : anonCount - 1);
        Sym* s = lookup(nm);
        v.sym = s; v.rel = Val::OFF; v.size = SZ_NEAR;
        if (s->kind != Sym::LABEL) v.undefined = true;
        return v;
    }
    if (isTypeWord(u) || u == "@CODESIZE" || u == "@DATASIZE" || u == "@MODEL" || u == "@INTERFACE" || u == "@CODE" ||
        u == "@DATA" || u == "@FARDATA" || u == "@FARDATA?" || u == "@STACK" || u == "@CURSEG") {
        if (u == "@CODESIZE") { v.n = (model == 2 || model == 4 || model == 5) ? 1 : 0; return v; }
        if (u == "@DATASIZE") { v.n = model == 5 ? 2 : (model == 3 || model == 4) ? 1 : 0; return v; }
        if (u == "@MODEL") { v.n = model < 0 ? 0 : model == 0 ? 1 : model == 1 ? 2 : model == 2 ? 4 : model == 3 ? 3 : model + 1; return v; }
        if (u == "@INTERFACE") { static const int m[] = {0, 1, 4, 6, 5, 7, 3, 2}; v.n = m[lang & 7]; return v; }
        if (u == "@DATA" || u == "@STACK") {
            Sym* g = findSym("DGROUP");
            if (model == 0 || !g) { Sym* s = findSym(model == 0 ? "DGROUP" : "_DATA"); if (s) g = s; }
            if (!g) fail("Undefined symbol: " + k.s);
            v.sym = g; v.rel = Val::SEGV; return v;
        }
        if (u == "@CODE" || u == "@FARDATA" || u == "@FARDATA?") {
            std::string n = u == "@CODE" ? ((model == 2 || model == 4 || model == 5) ? modStem + "_TEXT" : "_TEXT") : u == "@FARDATA" ? "FAR_DATA" : "FAR_BSS";
            if (u == "@CODE" && model == 0) n = "DGROUP";
            Sym* s = findSym(n);
            if (!s) fail("Undefined symbol: " + k.s);
            v.sym = s; v.rel = Val::SEGV; return v;
        }
        if (u == "@CURSEG") { needSeg(); v.sym = segs[curSeg].sym; v.rel = Val::SEGV; return v; }
        int sidx;
        int sz = typeSizeOf(u, &sidx);
        v.n = sz == SZ_NEAR ? 0xFFFF : sz == SZ_FAR ? 0xFFFE : sz;
        return v;
    }
    Sym* s = lookup(k.s);
    s->used = true;
    bool fwd = s->pass != pass;
    switch (s->kind) {
    case Sym::UNDEF:
        // forward reference in the first pass, or a real error (only the last pass reports errors)
        v.sym = s; v.undefined = true;
        error("Undefined symbol: " + k.s);
        return v;
    case Sym::LABEL:
        if (s->pass < pass - 1) { v.sym = s; v.undefined = true; error("Undefined symbol: " + k.s); return v; }
        v.sym = s; v.rel = Val::OFF; v.mem = true; v.size = s->type; v.structIdx = s->structIdx; v.forward = fwd;
        return v;
    case Sym::NUM:
        if (s->pass < pass - 1) { v.sym = s; v.undefined = true; error("Undefined symbol: " + k.s); return v; }
        v.n = s->value; v.forward = fwd;
        return v;
    case Sym::EQUADDR:
        v = s->eq; v.forward = v.forward || fwd;
        return v;
    case Sym::TEXT:
        return evalString(s->text);
    case Sym::SEG: case Sym::GROUP:
        v.sym = s; v.rel = Val::SEGV;
        return v;
    case Sym::EXTERN: case Sym::COMM:
        v.sym = s; v.rel = Val::OFF; v.size = s->type; v.structIdx = s->structIdx;
        v.mem = s->type != 0 && s->type != SZ_NEAR && s->type != SZ_FAR;
        return v;
    case Sym::FIELD:
        v.n = s->value; v.size = s->type; v.structIdx = s->structIdx;
        return v;
    case Sym::STRUCT:
        v.n = structs[s->idx].size; v.structIdx = s->idx; v.typeName = true;
        return v;
    case Sym::RFIELD:
        v.n = s->recShift;
        return v;
    case Sym::RECORD:
        v.n = 0;
        return v;
    case Sym::STACKVAR:
        v.mem = true; v.base = 5; v.n = s->value; v.size = s->type; v.structIdx = s->structIdx;
        return v;
    case Sym::MACRO:
        fail("Illegal use of macro name " + k.s);
    }
    return v;
}

static Val fieldAccess(Assembler& A, Val left, std::vector<Tok>& t, size_t& i) {
    // left . field
    Tok& f = t[i];
    if (f.t == 'n') { i++; left.n += f.v; return left; }
    if (f.t != 'i') A.fail("Field name expected");
    i++;
    Sym* fs = nullptr;
    {
        Sym* st = A.findSym(f.s);
        if (st && st->kind == Sym::STRUCT) { left.structIdx = st->idx; return left; }   // var.TYPE.field
    }
    if (left.structIdx >= 0) {
        for (Sym* x : A.structs[left.structIdx].fields)
            if ((A.opt.caseSensitive ? x->name == f.s : upper(x->name) == f.u)) { fs = x; break; }
    }
    if (!fs) {
        Sym* s = A.findSym(f.s);
        if (s && s->kind == Sym::FIELD) fs = s;
    }
    if (!fs) {
        for (auto& sd : A.structs)
            for (Sym* x : sd.fields)
                if (!fs && upper(x->name) == f.u) fs = x;
    }
    if (!fs) {
        // MASM 5 allowed "." as plain addition
        Sym* s = A.findSym(f.s);
        if (s && s->kind == Sym::NUM) { left.n += s->value; return left; }
        A.fail("Undefined structure field: " + f.s);
    }
    left.n += fs->value;
    left.size = fs->type;
    left.structIdx = fs->structIdx;
    left.mem = left.mem || left.rel == Val::OFF || left.base >= 0 || left.index >= 0;
    return left;
}

Val Assembler::expr(std::vector<Tok>& t, size_t& i, int minPrec) {
    Val left;
    Tok& k = t[i];
    bool unary = false;
    if (k.t == 'o' && (k.s == "-" || k.s == "+")) {
        i++;
        Val r = expr(t, i, 7);
        if (k.s == "-") {
            if (r.isFloat) r.f = -r.f;
            else if (!r.isConst() && !(r.rel == Val::NONE && !r.mem)) error("Constant expected");
            r.n = -r.n;
        }
        left = r; unary = true;
    } else if (k.t == 'i') {
        const std::string u = k.u;
        if (u == "NOT") {
            i++;
            Val r = expr(t, i, 4);
            r.n = ~r.n;
            left = r; unary = true;
        } else if (u == "HIGH" || u == "LOW" || u == "HIGHWORD" || u == "LOWWORD") {
            i++;
            Val r = expr(t, i, 8);
            if (r.rel != Val::NONE) {
                if (u == "LOW") r.lo8 = true; else error("Relocatable value not allowed with " + u);
            } else if (u == "HIGH") r.n = (r.n >> 8) & 0xFF;
            else if (u == "LOW") r.n &= 0xFF;
            else if (u == "HIGHWORD") r.n = (r.n >> 16) & 0xFFFF;
            else r.n &= 0xFFFF;
            r.mem = false;
            left = r; unary = true;
        } else if (u == "OFFSET") {
            i++;
            Val r = expr(t, i, 9);
            if (r.base >= 0 || r.index >= 0) error("Can't take OFFSET of a register expression");
            r.mem = false; r.size = 0; r.isOffsetOp = true;
            if (r.rel == Val::SEGV) {     // OFFSET of a segment or group name
                r.rel = Val::OFF;
            }
            if (r.sym && r.sym->kind == Sym::GROUP) { r.sym = nullptr; r.rel = Val::NONE; }
            left = r; unary = true;
        } else if (u == "SEG") {
            i++;
            Val r = expr(t, i, 9);
            if (!r.sym) error("SEG needs a relocatable symbol");
            r.rel = Val::SEGV; r.n = 0; r.mem = false; r.size = 0;
            if (r.sym && r.sym->kind == Sym::LABEL && r.sym->seg >= 0 && segs[r.sym->seg].group >= 0) r.sym = groups[segs[r.sym->seg].group].sym;
            left = r; unary = true;
        } else if (u == "TYPE" || u == "SIZE" || u == "LENGTH" || u == "SIZEOF" || u == "LENGTHOF" || u == ".TYPE" || u == "OPATTR") {
            i++;
            size_t save = i;
            bool und = false;
            Val r;
            Sym* s = nullptr;
            if (t[i].t == 'i' && (t[i + 1].t == 'e' || binPrec(t[i + 1]) >= 0 || t[i + 1].s == ")" || t[i + 1].s == ",")) s = findSym(t[i].s);
            size_t nErr = errors.size();
            try { r = expr(t, i, 9); } catch (...) { if (u != ".TYPE" && u != "OPATTR") throw; und = true; i = save + 1; }
            if (u == ".TYPE" || u == "OPATTR") errors.resize(nErr);
            Val out;
            int ty = r.size;
            if (s && s->kind == Sym::STRUCT) ty = structs[s->idx].size;
            if (u == "TYPE") out.n = ty == SZ_NEAR ? 0xFFFF : ty == SZ_FAR ? 0xFFFE : r.regKind == 1 ? 1 : r.regKind ? 2 : ty;
            else if (u == "LENGTH") out.n = s && s->kind == Sym::LABEL ? s->length : 1;
            else if (u == "SIZE") out.n = (s && s->kind == Sym::LABEL ? s->length : 1) * (ty >= 0xFF00 ? 0 : ty);
            else if (u == "SIZEOF") out.n = s && s->kind == Sym::LABEL ? s->sizeAll : (s && s->kind == Sym::STRUCT ? structs[s->idx].size : ty);
            else if (u == "LENGTHOF") out.n = s && s->kind == Sym::LABEL && s->type > 0 && s->type < 0xFF00 ? s->sizeAll / s->type : 1;
            else {
                long long a = 0;
                bool undef = und || r.undefined;
                if (!undef) a |= 0x20;
                if (r.sym && r.sym->kind == Sym::LABEL && r.sym->isCode) a |= 1;
                if (r.mem && !(r.sym && r.sym->isCode)) a |= 2;
                if (r.isConst() || (r.rel != Val::NONE && !r.mem)) a |= 4;
                if (r.mem && r.base < 0 && r.index < 0) a |= 8;
                if (r.regKind) a |= 0x10;
                if (r.base == 5) a |= 0x40;
                if (r.sym && r.sym->kind == Sym::EXTERN) a |= 0x80;
                out.n = a;
            }
            left = out; unary = true;
        } else if (u == "WIDTH" || u == "MASK") {
            i++;
            if (t[i].t != 'i') fail("Record field name expected");
            Sym* s = findSym(t[i].s);
            i++;
            Val out;
            if (!s || (s->kind != Sym::RFIELD && s->kind != Sym::RECORD)) fail("Record field expected");
            if (s->kind == Sym::RECORD) {
                int w = records[s->idx].width;
                out.n = u == "WIDTH" ? w : ((1LL << w) - 1);
            } else out.n = u == "WIDTH" ? s->recWidth : (((1LL << s->recWidth) - 1) << s->recShift);
            left = out; unary = true;
        } else if (u == "THIS") {
            i++;
            int sidx;
            if (t[i].t != 'i') fail("Type expected");
            int sz = typeSizeOf(t[i].u, &sidx);
            if (!sz) fail("Type expected");
            i++;
            needSeg();
            Val out; out.sym = segs[curSeg].sym; out.rel = Val::OFF; out.n = segs[curSeg].lc; out.mem = true; out.size = sz; out.structIdx = sidx;
            left = out; unary = true;
        } else if (u == "SHORT") {
            i++;
            Val r = expr(t, i, 9);
            r.dist = 1;
            left = r; unary = true;
        } else if (t[i + 1].t == 'i' && t[i + 1].u == "PTR") {
            int sidx = -1;
            int sz = typeSizeOf(u, &sidx);
            if (!sz && !(u == "NEAR" || u == "FAR")) fail("Illegal type for PTR: " + k.s);
            i += 2;
            Val r;
            if (t[i].t == 'e' || t[i].s == "," ) { r.size = sz; r.sizeSet = true; left = r; return left; }
            r = expr(t, i, 9);
            r.size = sz; r.sizeSet = true; r.structIdx = sidx;
            if (sz == SZ_NEAR) r.dist = 2;
            if (sz == SZ_FAR) r.dist = 3;
            left = r; unary = true;
        }
    }
    if (!unary) {
        left = primary(t, i);
        // postfix: [..] (index), .field, : (segment override), (n) after ST handled in primary
        for (;;) {
            if (t[i].t == 'o' && t[i].s == "[") {
                Val r = primary(t, i);
                addVals(left, r, 1);
                left.mem = true;
                continue;
            }
            if (t[i].t == 'o' && t[i].s == "." && (t[i + 1].t == 'i' || t[i + 1].t == 'n')) {
                i++;
                if (left.typeName) { left.n = 0; left.typeName = false; }   // point.x: offset of the field
                left = fieldAccess(*this, left, t, i);
                continue;
            }
            if (t[i].t == 'o' && t[i].s == ":" && (left.regKind == 3 || (left.sym && (left.sym->kind == Sym::SEG || left.sym->kind == Sym::GROUP) && left.rel == Val::SEGV))) {
                i++;
                Val r = expr(t, i, 9);
                if (left.regKind == 3) r.segOv = left.reg;
                else r.frame = left.sym;
                if (r.isConst()) r.mem = true;
                left = r;
                continue;
            }
            if (t[i].t == 'o' && t[i].s == "(" && left.regKind == 0 && left.isConst() && false) break;
            break;
        }
    }
    // binary operators
    for (;;) {
        int p = binPrec(t[i]);
        if (p < 0 || p < minPrec) break;
        std::string op = t[i].t == 'i' ? t[i].u : t[i].s;
        i++;
        Val r = expr(t, i, p + 1);
        if (op == "+") { addVals(left, r, 1); continue; }
        if (op == "-") {
            if ((left.undefined && r.rel != Val::SEGV) || (r.undefined && left.rel != Val::SEGV)) {
                // forward reference not known yet: a constant for now
                Val out; out.undefined = true; out.n = 0;
                out.base = left.base; out.index = left.index; out.mem = left.base >= 0 || left.index >= 0;
                left = out;
                continue;
            }
            if (left.rel == Val::OFF && r.rel == Val::OFF && left.sym && r.sym) {
                int s1 = symSeg(left.sym), s2 = symSeg(r.sym);
                bool undef = left.undefined || r.undefined;
                if ((s1 >= 0 && s1 == s2) || undef || left.sym == r.sym) {
                    long long a = labelValue(left.sym) + left.n, b = labelValue(r.sym) + r.n;
                    Val out; out.n = a - b; out.undefined = undef; out.forward = left.forward || r.forward;
                    out.base = left.base; out.index = left.index;
                    if (r.base >= 0 || r.index >= 0) error("Illegal indexing mode");
                    out.mem = left.base >= 0 || left.index >= 0;
                    left = out;
                    continue;
                }
                error("Can't subtract symbols in different segments");
                continue;
            }
            if (r.isFloat || left.isFloat) { left.f = (left.isFloat ? left.f : left.n) - (r.isFloat ? r.f : r.n); left.isFloat = true; continue; }
            addVals(left, r, -1);
            continue;
        }
        bool und = left.undefined || r.undefined;
        long long a = left.n, b = r.n, x = 0;
        bool isCmp = op == "EQ" || op == "NE" || op == "LT" || op == "LE" || op == "GT" || op == "GE";
        if (isCmp && left.rel == Val::OFF && r.rel == Val::OFF && left.sym && r.sym && !und) {
            // addresses in the same segment compare by offset
            int s1 = symSeg(left.sym), s2 = symSeg(r.sym);
            if (s1 >= 0 && s1 == s2) { a = labelValue(left.sym) + left.n; b = labelValue(r.sym) + r.n; left = Val(); r = Val(); left.n = a; r.n = b; }
        }
        if (!left.isConst() || !r.isConst()) {
            if (!und) error("Constant expected with operator " + op);
        }
        if (op == "*") x = a * b;
        else if (op == "/") { if (b == 0) { if (!und) error("Division by zero"); x = 0; } else x = a / b; }
        else if (op == "MOD") { if (b == 0) { if (!und) error("Division by zero"); x = 0; } else x = a % b; }
        else if (op == "SHL") x = b >= 64 ? 0 : (long long)((unsigned long long)a << b);
        else if (op == "SHR") x = b >= 64 ? 0 : (long long)((unsigned long long)(a & 0xFFFFFFFFLL) >> b);
        else if (op == "AND") x = a & b;
        else if (op == "OR") x = a | b;
        else if (op == "XOR") x = a ^ b;
        else {
            // comparisons are done on 16/32-bit values as MASM does (0FFFFh EQ -1)
            long long ua = a & 0xFFFFFFFFLL, ub = b & 0xFFFFFFFFLL;
            if ((a >= -65536 && a < 65536) && (b >= -65536 && b < 65536)) { ua = a & 0xFFFF; ub = b & 0xFFFF; if (a < 0 && b < 0) { ua = a; ub = b; } }
            bool rres;
            if (op == "EQ") rres = ua == ub;
            else if (op == "NE") rres = ua != ub;
            else if (op == "LT") rres = a < b;
            else if (op == "LE") rres = a <= b;
            else if (op == "GT") rres = a > b;
            else rres = a >= b;
            x = rres ? -1 : 0;
        }
        Val out; out.n = x; out.undefined = und; out.forward = left.forward || r.forward;
        left = out;
    }
    return left;
}

Val Assembler::evalTokens(std::vector<Tok>& t, size_t from, size_t to) {
    std::vector<Tok> sub(t.begin() + from, t.begin() + to);
    Tok e; e.t = 'e';
    sub.push_back(e);
    size_t i = 0;
    Val v = expr(sub, i);
    if (sub[i].t != 'e') error("Extra characters in expression");
    return v;
}

Val Assembler::evalString(const std::string& s) {
    std::string saved = curLineText;
    curLineText = s;
    std::vector<Tok> t = lex(s);
    size_t i = 0;
    Val v;
    if (t[0].t != 'e') v = expr(t, i);
    curLineText = saved;
    return v;
}

long long Assembler::constExpr(std::vector<Tok>& t, size_t& i, const char* what) {
    Val v = expr(t, i);
    if (!v.isConst() && !v.undefined) error(what);
    return v.n;
}

} // namespace tasm
