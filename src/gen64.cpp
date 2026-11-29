// gen64.cpp - x86-64 code generator for Windows (Microsoft x64 calling convention, SSE2)
//
// Expression results live in RAX (integers/pointers; only the low 'size' bytes are
// significant), XMM0 (float/double) or RAX as an address (structs). Binary operators use a
// push/pop operand stack whose depth is tracked so calls are made with RSP 16-byte aligned.
#include "ast.h"
#include "obj.h"
#include "x64.h"
#include <algorithm>
#include <cmath>

DbgFunc makeDbgFunc(Obj* f, int size, bool far);

namespace {

int alignTo(int n, int a) { return (n + a - 1) / a * a; }
bool isF(Type* t) { return isFlonum(t); }
int fsz(Type* t) { return t->kind == TY_FLOAT ? 4 : 8; }
int isz(Type* t) {
    if (t->kind == TY_PTR || t->kind == TY_ARRAY || t->kind == TY_FUNC) return 8;
    return t->size;
}
bool isUns(Type* t) { return t->isUnsigned || t->kind == TY_PTR || t->kind == TY_ARRAY || t->kind == TY_FUNC; }
bool smallAgg(Type* t) { return t->size == 1 || t->size == 2 || t->size == 4 || t->size == 8; }

const int ARG_GPR[4] = {RCX, RDX, R8, R9};

class Gen64 {
public:
    Program* prog;
    ObjModule* mod;
    Asm64* a = nullptr;
    Obj* fn = nullptr;
    int depth = 0;
    int retLabel = 0;
    std::map<int, int> labelMap;
    int localsEnd = 0, tempTop = 0;
    int fconstCount = 0;
    std::map<std::string, std::string> fconsts;
    std::set<Obj*> byRefParams;
    std::string modName;

    Gen64(Program* p, ObjModule* m) : prog(p), mod(m) { modName = p->moduleName; }

    [[noreturn]] void unsupported(Node* n, const char* what) {
        errorAt(n->loc, "%s is not supported on the Windows target", what);
    }

    int L(int unique) {
        auto it = labelMap.find(unique);
        if (it != labelMap.end()) return it->second;
        int l = a->newLabel();
        labelMap[unique] = l;
        return l;
    }

    int allocTemp(int size) {
        tempTop += alignTo(size, 16);
        return -(localsEnd + tempTop);
    }

    // ------------------------------------------------------------ stack
    void push() { a->push(RAX); depth++; }
    void pop(int r) { a->pop(r); depth--; }
    void pushF(Type* t) {
        if (fsz(t) == 4) a->movdRX(RAX, 0); else a->movqRX(RAX, 0);
        a->push(RAX); depth++;
    }
    void popF(Type* t, int x) {
        a->pop(RAX); depth--;
        if (fsz(t) == 4) a->movdXR(x, RAX); else a->movqXR(x, RAX);
    }

    // ------------------------------------------------------------ memory access
    bool varMem(Obj* v, M64& m) {
        if (v->isLocal) {
            if (byRefParams.count(v)) return false;
            m = M64::at(RBP_, v->offset);
        } else m = M64::rip(v->asmName);
        return true;
    }

    // load a value of type t from [m] into RAX/XMM0
    void loadFrom(Type* t, const M64& m) {
        if (isF(t)) { a->movsLoad(fsz(t), 0, m); return; }
        int sz = isz(t);
        if (sz < 8) a->loadExt(RAX, m, sz, !isUns(t));
        else a->load(8, RAX, m);
    }

    // address in RAX -> value
    void load(Type* t) {
        if (t->kind == TY_ARRAY || t->kind == TY_FUNC || isAgg(t)) return;
        loadFrom(t, M64::at(RAX));
    }

    // value in RAX/XMM0 (address for aggregates), destination address on the operand stack
    void store(Type* t) {
        pop(RDI_);
        if (isAgg(t)) {
            a->movRR(8, RSI_, RAX);
            a->movImm(RCX, t->size);
            a->movRR(8, RAX, RDI_);
            a->repMovsb();
            return;
        }
        if (isF(t)) { a->movsStore(fsz(t), M64::at(RDI_), 0); return; }
        a->store(isz(t), M64::at(RDI_), RAX);
    }

    void copyStruct(int destReg, int size) {   // RAX = source address
        a->movRR(8, RSI_, RAX);
        if (destReg != RDI_) a->movRR(8, RDI_, destReg);
        a->movImm(RCX, size);
        a->repMovsb();
    }

    // load the bytes of a small struct at [RAX] into RAX
    void loadSmallAgg(int size) {
        if (size == 8) a->load(8, RAX, M64::at(RAX));
        else a->loadExt(RAX, M64::at(RAX), size, false);
    }

    // ------------------------------------------------------------ constants
    std::string fconstSym(double v, int size) {
        std::vector<uint8_t> bytes(size);
        if (size == 4) { float f = (float)v; memcpy(bytes.data(), &f, 4); }
        else memcpy(bytes.data(), &v, 8);
        std::string key((char*)bytes.data(), size);
        auto it = fconsts.find(key);
        if (it != fconsts.end()) return it->second;
        std::string sym = strfmt("@%s@F%d", modName.c_str(), fconstCount++);
        Chunk c;
        c.sec = SEC_DATA; c.bytes = bytes; c.align = 8;
        c.syms.push_back({sym, 0});
        mod->chunks.push_back(c);
        fconsts[key] = sym;
        return sym;
    }

    // ------------------------------------------------------------ conversions
    void cast(Type* from, Type* to) {
        if (to->kind == TY_VOID) return;
        if (from->kind == TY_ARRAY || from->kind == TY_FUNC) from = tyULLong;
        if (isAgg(from) || isAgg(to)) return;
        bool ff = isF(from), tf = isF(to);
        if (!ff && !tf) {
            int fs = isz(from), ts = isz(to);
            if (ts > fs) a->extend(RAX, fs, !isUns(from));
            return;
        }
        if (!ff && tf) {
            int fs = isz(from);
            int sz = fsz(to);
            if (fs < 8) { a->extend(RAX, fs, !isUns(from)); a->cvtsi2s(sz, 0, RAX, true); return; }
            if (!isUns(from)) { a->cvtsi2s(sz, 0, RAX, true); return; }
            // unsigned 64-bit
            int big = a->newLabel(), done = a->newLabel();
            a->test(8, RAX, RAX);
            a->jcc(C_S, big);
            a->cvtsi2s(sz, 0, RAX, true);
            a->jmp(done);
            a->bind(big);
            a->movRR(8, RDX, RAX);
            a->shiftImm(5, 8, RDX, 1);
            a->aluImm(4, 4, RAX, 1);
            a->alu(1, 8, RDX, RAX);
            a->cvtsi2s(sz, 0, RDX, true);
            a->sseOp(0x58, sz, 0, 0);
            a->bind(done);
            return;
        }
        if (ff && !tf) {
            int sz = fsz(from);
            if (isz(to) == 8 && isUns(to)) {
                // values >= 2^63 need adjusting
                int big = a->newLabel(), done = a->newLabel();
                a->movsLoad(8, 1, M64::rip(fconstSym(9223372036854775808.0, 8)));
                if (sz == 4) a->cvtss2sd(0, 0);
                a->ucomis(8, 0, 1);
                a->jcc(C_AE, big);
                a->cvtts2si(8, RAX, 0, true);
                a->jmp(done);
                a->bind(big);
                a->sseOp(0x5C, 8, 0, 1);
                a->cvtts2si(8, RAX, 0, true);
                a->movImm(RDX, (long long)0x8000000000000000ULL);
                a->alu(6, 8, RAX, RDX);
                a->bind(done);
                return;
            }
            a->cvtts2si(sz, RAX, 0, true);
            return;
        }
        // float <-> double
        if (fsz(from) == 4 && fsz(to) == 8) a->cvtss2sd(0, 0);
        else if (fsz(from) == 8 && fsz(to) == 4) a->cvtsd2ss(0, 0);
    }

    // compare current value with zero; sets flags (ZF set if zero)
    void cmpZero(Type* t) {
        if (isF(t)) {
            a->xorps(1, 1);
            a->ucomis(fsz(t), 0, 1);
            return;
        }
        int sz = isz(t);
        if (sz == 1) sz = 4;
        a->test(sz, RAX, RAX);
    }

    // ------------------------------------------------------------ addresses
    void genAddr(Node* n) {
        switch (n->kind) {
        case ND_VAR:
            if (n->var->isLocal) {
                if (byRefParams.count(n->var)) a->load(8, RAX, M64::at(RBP_, n->var->offset));
                else a->lea(RAX, M64::at(RBP_, n->var->offset));
            } else a->leaSym(RAX, n->var->asmName);
            return;
        case ND_DEREF:
            genExpr(n->lhs);
            return;
        case ND_MEMBER:
            genAddr(n->lhs);
            if (n->member->offset) a->aluImm(0, 8, RAX, n->member->offset);
            return;
        case ND_COMMA:
            genExpr(n->lhs);
            genAddr(n->rhs);
            return;
        case ND_CAST:
            if (isAgg(n->ty)) { genAddr(n->lhs); return; }
            break;
        default:
            break;
        }
        if (isAgg(n->ty)) { genExpr(n); return; }
        errorAt(n->loc, "Lvalue required");
    }

    // ------------------------------------------------------------ bitfields
    unsigned long long bfMask(Member* m) { return m->bitWidth >= 64 ? ~0ULL : ((1ULL << m->bitWidth) - 1); }

    void loadBitfield(Member* m) {       // RAX = address of storage unit
        int unit = tyInt->size;
        a->loadExt(RAX, M64::at(RAX), unit, false);
        if (m->ty->isUnsigned) {
            if (m->bitOffset) a->shiftImm(5, 8, RAX, m->bitOffset);
            a->movImm(RDX, (long long)bfMask(m));
            a->alu(4, 8, RAX, RDX);
        } else {
            a->shiftImm(4, 8, RAX, 64 - m->bitOffset - m->bitWidth);
            a->shiftImm(7, 8, RAX, 64 - m->bitWidth);
        }
    }

    // ------------------------------------------------------------ expressions
    void genExpr(Node* n) {
        switch (n->kind) {
        case ND_NULL_EXPR: return;
        case ND_NUM:
            if (isF(n->ty)) { loadFConst((double)n->val, n->ty); return; }
            if (n->val == 0) a->alu(6, 4, RAX, RAX);
            else a->movImm(RAX, n->val);
            return;
        case ND_FNUM: loadFConst(n->fval, n->ty); return;
        case ND_VAR: {
            M64 m;
            if (n->ty->kind == TY_ARRAY || n->ty->kind == TY_FUNC || isAgg(n->ty)) { genAddr(n); return; }
            if (varMem(n->var, m)) { loadFrom(n->ty, m); return; }
            genAddr(n);
            load(n->ty);
            return;
        }
        case ND_MEMBER:
            genAddr(n);
            if (n->member->bitWidth >= 0) loadBitfield(n->member);
            else load(n->ty);
            return;
        case ND_DEREF:
            genExpr(n->lhs);
            if (n->ty->kind != TY_FUNC) load(n->ty);
            return;
        case ND_ADDR: genAddr(n->lhs); return;
        case ND_ASSIGN: genAssign(n); return;
        case ND_COMMA: genExpr(n->lhs); genExpr(n->rhs); return;
        case ND_CAST:
            if (n->builtin == -1 && n->init) { genExpr(n->lhs); return; }
            genExpr(n->lhs);
            cast(n->lhs->ty, n->ty);
            return;
        case ND_MEMZERO: {
            a->lea(RDI_, M64::at(RBP_, n->var->offset));
            a->movImm(RCX, n->var->ty->size);
            a->alu(6, 4, RAX, RAX);
            a->repStosb();
            return;
        }
        case ND_COND: {
            int lElse = a->newLabel(), lEnd = a->newLabel();
            genExpr(n->cond);
            cmpZero(n->cond->ty);
            a->jcc(C_E, lElse);
            genExpr(n->then);
            a->jmp(lEnd);
            a->bind(lElse);
            genExpr(n->els);
            a->bind(lEnd);
            return;
        }
        case ND_NOT:
            genExpr(n->lhs);
            cmpZero(n->lhs->ty);
            a->setcc(C_E, RAX);
            a->extend(RAX, 1, false);
            return;
        case ND_LOGAND: case ND_LOGOR: {
            int lShort = a->newLabel(), lEnd = a->newLabel();
            bool andOp = n->kind == ND_LOGAND;
            genExpr(n->lhs);
            cmpZero(n->lhs->ty);
            a->jcc(andOp ? C_E : C_NE, lShort);
            genExpr(n->rhs);
            cmpZero(n->rhs->ty);
            a->jcc(andOp ? C_E : C_NE, lShort);
            a->movImm(RAX, andOp ? 1 : 0);
            a->jmp(lEnd);
            a->bind(lShort);
            a->movImm(RAX, andOp ? 0 : 1);
            a->bind(lEnd);
            return;
        }
        case ND_NEG:
            genExpr(n->lhs);
            if (isF(n->ty)) {
                if (fsz(n->ty) == 4) { a->movdRX(RAX, 0); a->aluImm(6, 4, RAX, (int)0x80000000); a->movdXR(0, RAX); }
                else { a->movqRX(RAX, 0); a->movImm(RDX, (long long)0x8000000000000000ULL); a->alu(6, 8, RAX, RDX); a->movqXR(0, RAX); }
            } else a->unary(3, isz(n->ty) < 4 ? 4 : isz(n->ty), RAX);
            return;
        case ND_BITNOT:
            genExpr(n->lhs);
            a->unary(2, isz(n->ty) < 4 ? 4 : isz(n->ty), RAX);
            return;
        case ND_FUNCALL: genCall(n); return;
        case ND_BUILTIN: genBuiltin(n); return;
        case ND_PSEUDOREG: unsupported(n, "Pseudo-register access");
        case ND_STMT_EXPR: for (Node* s : n->body) genStmt(s); return;
        default: break;
        }
        genBinary(n);
    }

    void loadFConst(double v, Type* t) {
        int sz = fsz(t);
        if (v == 0.0 && !std::signbit(v)) { a->xorps(0, 0); return; }
        a->movsLoad(sz, 0, M64::rip(fconstSym(v, sz)));
    }

    void genAssign(Node* n) {
        Node* lhs = n->lhs;
        if (lhs->kind == ND_PSEUDOREG) unsupported(n, "Pseudo-register access");
        if (lhs->kind == ND_MEMBER && lhs->member->bitWidth >= 0) {
            Member* m = lhs->member;
            int unit = tyInt->size;
            genAddr(lhs);
            push();
            genExpr(n->rhs);
            pop(RDI_);
            a->movImm(R10, (long long)bfMask(m));
            a->alu(4, 8, RAX, R10);           // value &= mask
            a->movRR(8, RDX, RAX);
            if (m->bitOffset) a->shiftImm(4, 8, RDX, m->bitOffset);
            a->loadExt(RCX, M64::at(RDI_), unit, false);
            a->movImm(R10, (long long)~(bfMask(m) << m->bitOffset));
            a->alu(4, 8, RCX, R10);
            a->alu(1, 8, RCX, RDX);
            a->store(unit, M64::at(RDI_), RCX);
            if (!m->ty->isUnsigned) {
                a->shiftImm(4, 8, RAX, 64 - m->bitWidth);
                a->shiftImm(7, 8, RAX, 64 - m->bitWidth);
            }
            return;
        }
        // simple variables: store directly without the operand stack
        M64 m;
        if (lhs->kind == ND_VAR && !isAgg(lhs->ty) && varMem(lhs->var, m)) {
            genExpr(n->rhs);
            if (isF(lhs->ty)) a->movsStore(fsz(lhs->ty), m, 0);
            else a->store(isz(lhs->ty), m, RAX);
            return;
        }
        genAddr(lhs);
        push();
        genExpr(n->rhs);
        store(lhs->ty);
    }

    void genBinary(Node* n) {
        Type* lt = n->lhs->ty;
        if (isF(lt)) {
            genExpr(n->rhs);
            pushF(n->rhs->ty);
            genExpr(n->lhs);
            popF(n->rhs->ty, 1);
            int sz = fsz(lt);
            switch (n->kind) {
            case ND_ADD: a->sseOp(0x58, sz, 0, 1); return;
            case ND_SUB: a->sseOp(0x5C, sz, 0, 1); return;
            case ND_MUL: a->sseOp(0x59, sz, 0, 1); return;
            case ND_DIV: a->sseOp(0x5E, sz, 0, 1); return;
            case ND_EQ: case ND_NE:
                a->ucomis(sz, 0, 1);
                if (n->kind == ND_EQ) { a->setcc(C_E, RAX); a->setcc(C_NP, RDX); a->alu(4, 1, RAX, RDX); }
                else { a->setcc(C_NE, RAX); a->setcc(C_P, RDX); a->alu(1, 1, RAX, RDX); }
                a->extend(RAX, 1, false);
                return;
            case ND_LT: case ND_LE:
                a->ucomis(sz, 1, 0);      // rhs vs lhs
                a->setcc(n->kind == ND_LT ? C_A : C_AE, RAX);
                a->extend(RAX, 1, false);
                return;
            default:
                errorAt(n->loc, "Illegal use of floating point");
            }
        }
        genExpr(n->rhs);
        push();
        genExpr(n->lhs);
        pop(RDI_);
        bool uns = isUns(lt);
        int sz = isz(lt);
        if (sz < 2) sz = 4;
        switch (n->kind) {
        case ND_ADD: a->alu(0, sz, RAX, RDI_); return;
        case ND_SUB: a->alu(5, sz, RAX, RDI_); return;
        case ND_BITAND: a->alu(4, sz, RAX, RDI_); return;
        case ND_BITOR: a->alu(1, sz, RAX, RDI_); return;
        case ND_BITXOR: a->alu(6, sz, RAX, RDI_); return;
        case ND_MUL: a->imul(sz, RAX, RDI_); return;
        case ND_DIV: case ND_MOD:
            if (uns) { a->alu(6, 4, RDX, RDX); a->unary(6, sz, RDI_); }
            else { a->cwdq(sz); a->unary(7, sz, RDI_); }
            if (n->kind == ND_MOD) a->movRR(8, RAX, RDX);
            return;
        case ND_SHL: case ND_SHR: {
            int s = isz(n->ty); if (s < 2) s = 4;
            a->movRR(8, RCX, RDI_);
            a->shiftCL(n->kind == ND_SHL ? 4 : (isUns(n->ty) ? 5 : 7), s, RAX);
            return;
        }
        case ND_EQ: case ND_NE: case ND_LT: case ND_LE: {
            a->alu(7, sz, RAX, RDI_);
            int cc = n->kind == ND_EQ ? C_E : n->kind == ND_NE ? C_NE : n->kind == ND_LT ? (uns ? C_B : C_L) : (uns ? C_BE : C_LE);
            a->setcc(cc, RAX);
            a->extend(RAX, 1, false);
            return;
        }
        default:
            errorAt(n->loc, "Internal: invalid expression (x64, kind %d)", n->kind);
        }
    }

    // ------------------------------------------------------------ calls
    void pushArg(Node* arg) {
        Type* t = arg->ty;
        genExpr(arg);
        if (isF(t)) { pushF(t); return; }
        if (isAgg(t)) {
            if (smallAgg(t)) loadSmallAgg(t->size);
            else {
                int tmp = allocTemp(t->size);
                a->lea(RDI_, M64::at(RBP_, tmp));
                copyStruct(RDI_, t->size);
                a->lea(RAX, M64::at(RBP_, tmp));
            }
        }
        push();
    }

    void genCall(Node* n) {
        Type* fty = n->funcTy;
        Type* rt = fty->base;
        bool hidden = isAgg(rt) && !smallAgg(rt);
        int nargs = (int)n->args.size() + (hidden ? 1 : 0);
        int nstack = nargs > 4 ? nargs - 4 : 0;
        int pad = ((depth + nstack) & 1) ? 1 : 0;
        if (pad) { a->aluImm(5, 8, RSP_, 8); depth++; }
        for (size_t i = n->args.size(); i-- > 0;) pushArg(n->args[i]);
        if (hidden) { a->lea(RAX, M64::at(RBP_, n->retBuf->offset)); push(); }
        // callee address (evaluated after the arguments, kept in R11)
        Node* f = n->fn;
        while (f->kind == ND_DEREF && f->ty->kind == TY_FUNC && f->lhs->ty->kind == TY_FUNC) f = f->lhs;
        bool direct = f->kind == ND_VAR && f->var->ty->kind == TY_FUNC;
        if (!direct) {
            Node* fp = f;
            if (fp->kind == ND_DEREF && fp->ty->kind == TY_FUNC) fp = fp->lhs;
            genExpr(fp);
            a->movRR(8, R11, RAX);
        }
        int nreg = nargs < 4 ? nargs : 4;
        for (int i = 0; i < nreg; i++) {
            pop(ARG_GPR[i]);
            Type* at = nullptr;
            int ai = i - (hidden ? 1 : 0);
            if (ai >= 0) at = n->args[ai]->ty;
            if (at && isF(at)) {
                if (fsz(at) == 4) a->movdXR(i, ARG_GPR[i]); else a->movqXR(i, ARG_GPR[i]);
            }
        }
        a->aluImm(5, 8, RSP_, 32);
        if (direct) a->call(f->var->asmName);
        else a->callR(R11);
        int cleanup = 32 + 8 * (nstack + pad);
        a->aluImm(0, 8, RSP_, cleanup);
        depth -= nstack + pad;
        if (isAgg(rt)) {
            if (!hidden) {
                M64 m = M64::at(RBP_, n->retBuf->offset);
                a->store(rt->size, m, RAX);
            }
            a->lea(RAX, M64::at(RBP_, n->retBuf->offset));
        }
    }

    // ------------------------------------------------------------ builtins
    void genBuiltin(Node* n) {
        switch (n->builtin) {
        case BI_FSQRT: genExpr(n->args[0]); a->sseOp(0x51, 8, 0, 0); return;
        case BI_FABS:
            genExpr(n->args[0]);
            a->movqRX(RAX, 0);
            a->shiftImm(4, 8, RAX, 1);
            a->shiftImm(5, 8, RAX, 1);
            a->movqXR(0, RAX);
            return;
        case BI_ALLOCA:
            genExpr(n->args[0]);
            a->extend(RAX, isz(n->args[0]->ty), false);
            a->aluImm(0, 8, RAX, 15);
            a->aluImm(4, 8, RAX, -16);
            a->alu(5, 8, RSP_, RAX);
            a->lea(RAX, M64::at(RSP_, 0));
            a->aluImm(0, 8, RAX, 32);        // above the shadow space of later calls
            a->aluImm(5, 8, RSP_, 32);
            return;
        case BI_ENABLE: case BI_DISABLE: return;
        default:
            unsupported(n, "This 8086-specific built-in");
        }
    }

    // ------------------------------------------------------------ statements
    std::vector<DbgLine> dbgLines;
    void dbgMark(const SrcLoc& loc) {
        if (!g_debugInfo || !loc.file || !a) return;
        int p = (int)a->b.size();
        if (!dbgLines.empty() && dbgLines.back().offset == p) dbgLines.back() = {p, loc.file, loc.line};
        else if (dbgLines.empty() || dbgLines.back().line != loc.line || dbgLines.back().file != loc.file) dbgLines.push_back({p, loc.file, loc.line});
    }

    void genStmt(Node* n) {
        if (!n) return;
        if (n->kind != ND_BLOCK) dbgMark(n->loc);
        switch (n->kind) {
        case ND_BLOCK: for (Node* s : n->body) genStmt(s); return;
        case ND_EXPR_STMT:
            if (n->lhs->kind == ND_CAST && n->lhs->builtin == -1 && n->lhs->init) genExpr(n->lhs->init);
            else genExpr(n->lhs);
            return;
        case ND_RETURN:
            if (n->lhs) {
                Type* rt = fn->ty->base;
                genExpr(n->lhs);
                if (isAgg(rt)) {
                    if (smallAgg(rt)) loadSmallAgg(rt->size);
                    else {
                        a->load(8, RDI_, M64::at(RBP_, fn->structRetPtr->offset));
                        copyStruct(RDI_, rt->size);
                        a->load(8, RAX, M64::at(RBP_, fn->structRetPtr->offset));
                    }
                }
            }
            a->jmp(retLabel);
            return;
        case ND_IF: {
            int lElse = a->newLabel(), lEnd = a->newLabel();
            genExpr(n->cond);
            cmpZero(n->cond->ty);
            a->jcc(C_E, lElse);
            genStmt(n->then);
            a->jmp(lEnd);
            a->bind(lElse);
            if (n->els) genStmt(n->els);
            a->bind(lEnd);
            return;
        }
        case ND_FOR: {
            if (n->init) genStmt(n->init);
            int lBegin = a->newLabel();
            int lBrk = L(n->brkLabel), lCont = L(n->contLabel);
            a->bind(lBegin);
            if (n->cond) {
                genExpr(n->cond);
                cmpZero(n->cond->ty);
                a->jcc(C_E, lBrk);
            }
            genStmt(n->then);
            a->bind(lCont);
            dbgMark(n->loc);              // the loop line again: increment and test
            if (n->inc) genExpr(n->inc);
            a->jmp(lBegin);
            a->bind(lBrk);
            return;
        }
        case ND_DO: {
            int lBegin = a->newLabel();
            int lBrk = L(n->brkLabel), lCont = L(n->contLabel);
            a->bind(lBegin);
            genStmt(n->then);
            a->bind(lCont);
            dbgMark(n->cond->loc);
            genExpr(n->cond);
            cmpZero(n->cond->ty);
            a->jcc(C_NE, lBegin);
            a->bind(lBrk);
            return;
        }
        case ND_SWITCH: {
            genExpr(n->cond);
            int sz = isz(n->cond->ty);
            if (sz < 4) { a->extend(RAX, sz, !isUns(n->cond->ty)); sz = 8; }
            for (Node* c : n->cases) {
                long long v = c->caseBegin;
                if (sz == 4) v = (int32_t)v;
                if (v >= INT32_MIN && v <= INT32_MAX) {
                    if (sz == 8) {
                        // the scrutinee was sign/zero extended; compare as 64-bit
                        long long ev = isUns(n->cond->ty) && isz(n->cond->ty) < 8 ? (long long)((unsigned long long)c->caseBegin & ((1ULL << (isz(n->cond->ty) * 8)) - 1))
                                                                                  : c->caseBegin;
                        if (isz(n->cond->ty) < 8 && !isUns(n->cond->ty)) {
                            int bits = isz(n->cond->ty) * 8;
                            ev = (long long)((unsigned long long)c->caseBegin << (64 - bits)) >> (64 - bits);
                        }
                        if (ev >= INT32_MIN && ev <= INT32_MAX) a->aluImm(7, 8, RAX, (int)ev);
                        else { a->movImm(RDX, ev); a->alu(7, 8, RAX, RDX); }
                    } else a->aluImm(7, sz, RAX, (int)v);
                } else {
                    a->movImm(RDX, v);
                    a->alu(7, 8, RAX, RDX);
                }
                a->jcc(C_E, L(c->uniqueLabel));
            }
            a->jmp(n->defaultCase ? L(n->defaultCase->uniqueLabel) : L(n->brkLabel));
            genStmt(n->then);
            a->bind(L(n->brkLabel));
            return;
        }
        case ND_CASE: a->bind(L(n->uniqueLabel)); genStmt(n->lhs); return;
        case ND_GOTO: a->jmp(L(n->uniqueLabel)); return;
        case ND_LABEL: a->bind(L(n->uniqueLabel)); genStmt(n->lhs); return;
        case ND_BREAK: case ND_CONTINUE: a->jmp(L(n->uniqueLabel)); return;
        case ND_ASM: unsupported(n, "16-bit inline assembly");
        default: genExpr(n); return;
        }
    }

    // ------------------------------------------------------------ functions
    void genFunction(Obj* f) {
        fn = f;
        g_curFunction = f->name;
        // interrupt handlers compile as ordinary functions on Windows (setvect() never installs them)
        labelMap.clear();
        byRefParams.clear();
        depth = 0;
        tempTop = 0;
        Type* rt = f->ty->base;
        bool hidden = isAgg(rt) && !smallAgg(rt);
        // parameter slots in the caller-provided home area: [rbp+16+8*i]
        int slot = 0;
        if (hidden) { f->structRetPtr->offset = 16; slot = 1; }
        std::vector<Obj*> slotParam(4, nullptr);
        if (hidden) slotParam[0] = f->structRetPtr;
        for (Obj* p : f->params) {
            p->offset = 16 + 8 * slot;
            if (isAgg(p->ty) && !smallAgg(p->ty)) byRefParams.insert(p);
            if (slot < 4) slotParam[slot] = p;
            slot++;
        }
        // locals below the saved rsi/rdi
        int off = 16;
        for (Obj* v : f->locals) {
            if (v->isParam || v == f->structRetPtr) continue;
            int al = std::max(1, std::min(16, v->ty->align));
            off = alignTo(off + v->ty->size, al);
            v->offset = -off;
        }
        localsEnd = alignTo(off, 16);

        Asm64 body;
        a = &body;
        retLabel = body.newLabel();
        dbgLines.clear();
        genStmt(f->body);
        body.bind(retLabel);
        if (f->endLoc.file) dbgMark(f->endLoc);
        body.load(8, RSI_, M64::at(RBP_, -8));
        body.load(8, RDI_, M64::at(RBP_, -16));
        body.movRR(8, RSP_, RBP_);
        body.pop(RBP_);
        body.ret();
        body.finish();
        int frame = alignTo(localsEnd + tempTop, 16);

        Asm64 pro;
        pro.push(RBP_);
        pro.movRR(8, RBP_, RSP_);
        if (frame >= 4096) {
            // touch each page of a large frame (Windows grows the stack one guard page at a time)
            int pages = frame / 4096;
            pro.movImm(R11, pages);
            int loop = pro.newLabel();
            pro.bind(loop);
            pro.aluImm(5, 8, RSP_, 4096);
            pro.test(8, RSP_, RSP_);
            pro.load(8, R10, M64::at(RSP_, 0));
            pro.aluImm(5, 8, R11, 1);
            pro.jcc(C_NE, loop);
            if (frame % 4096) pro.aluImm(5, 8, RSP_, frame % 4096);
        } else if (frame) pro.aluImm(5, 8, RSP_, frame);
        pro.store(8, M64::at(RBP_, -8), RSI_);
        pro.store(8, M64::at(RBP_, -16), RDI_);
        // spill register arguments to their home slots so every parameter lives in memory
        bool variadic = f->ty->variadic;
        for (int i = 0; i < 4; i++) {
            M64 home = M64::at(RBP_, 16 + 8 * i);
            if (i < slot) {
                Obj* p = slotParam[i];
                if (p && p != f->structRetPtr && isF(p->ty)) pro.movsStore(fsz(p->ty), home, i);
                else pro.store(8, home, ARG_GPR[i]);
            } else if (variadic) pro.store(8, home, ARG_GPR[i]);
        }
        pro.finish();

        Chunk c;
        c.sec = SEC_CODE;
        c.align = 16;
        c.bytes = pro.b;
        int shift = (int)pro.b.size();
        c.bytes.insert(c.bytes.end(), body.b.begin(), body.b.end());
        c.relocs = pro.relocs;
        for (auto r : body.relocs) { r.offset += shift; c.relocs.push_back(r); }
        c.syms.push_back({f->asmName, 0});
        c.comdat = f->isComdat;
        if (g_debugInfo) {
            c.dbg = std::make_shared<DbgInfo>();
            c.dbg->lines.push_back({4, f->loc.file, f->loc.line});     // after push rbp / mov rbp,rsp
            for (auto l : dbgLines) { l.offset += shift; c.dbg->lines.push_back(l); }
            DbgFunc df = makeDbgFunc(f, (int)c.bytes.size(), false);
            for (auto& v : df.vars) for (Obj* p : byRefParams) if (p->name == v.name && v.isParam) v.byRef = true;
            c.dbg->funcs.push_back(df);
        }
        mod->chunks.push_back(c);
        a = nullptr;
        fn = nullptr;
        g_curFunction.clear();
    }

    void genGlobal(Obj* v) {
        Chunk c;
        c.align = std::max(1, std::min(16, v->ty->align));
        if (v->ty->size >= 16) c.align = 16;
        c.syms.push_back({v->asmName, 0});
        c.comdat = v->isComdat;
        if (v->hasInit) {
            c.sec = SEC_DATA;
            c.bytes = v->initData;
            if ((int)c.bytes.size() < v->ty->size) c.bytes.resize(v->ty->size, 0);
            for (auto& r : v->relocs) {
                if (r.seg) continue;
                Reloc rr;
                rr.offset = r.offset;
                rr.kind = R_ABS64;
                rr.sym = r.sym;
                rr.addend = (int)r.addend;
                c.relocs.push_back(rr);
            }
        } else {
            c.sec = SEC_BSS;
            c.bssSize = v->ty->size;
            c.common = v->isTentative && !v->isStatic;
        }
        if (g_debugInfo && !v->isString && !v->name.empty()) {
            c.dbg = std::make_shared<DbgInfo>();
            c.dbg->globals.push_back({v->name, 0, v->ty, ""});
        }
        mod->chunks.push_back(c);
    }

    void run() {
        for (Obj* v : prog->globals) {
            if (v->isFunction) {
                if (v->isDefinition && v->body) genFunction(v);
                continue;
            }
            if (!v->isDefinition || v->isExtern) continue;
            genGlobal(v);
        }
    }
};

} // namespace

ObjModule* generateModule64(Program* prog) {
    ObjModule* m = new ObjModule();
    m->name = prog->moduleName;
    Gen64 g(prog, m);
    g.run();
    return m;
}
