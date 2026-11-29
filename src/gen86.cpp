// gen86.cpp - 8086/8087 code generator for all Turbo C memory models
#include "ast.h"
#include "obj.h"

DbgFunc makeDbgFunc(Obj* f, int size, bool far);
#include <algorithm>
#include <functional>
#include <cmath>

std::vector<uint8_t> assembleInline(const std::string& text, Node* n, std::function<bool(const std::string&, Mem&, Type*&)> lookup,
                                    std::vector<Reloc>& relocs, int basePos);

namespace {

int align2(int n) { return (n + 1) & ~1; }

enum Rel { R_LT, R_LE, R_GT, R_GE, R_EQ, R_NE };
// Where a computed address lives: near in DS, near in SS (stack), near in CS, or far (segment in DX)
enum AK { AK_DS = 0, AK_SS, AK_CS, AK_FAR };
Rel invertRel(Rel r) { switch (r) { case R_LT: return R_GE; case R_LE: return R_GT; case R_GT: return R_LE; case R_GE: return R_LT; case R_EQ: return R_NE; default: return R_EQ; } }
Rel mirrorRel(Rel r) { switch (r) { case R_LT: return R_GT; case R_LE: return R_GE; case R_GT: return R_LT; case R_GE: return R_LE; default: return r; } }
int ccFor(Rel r, bool uns) {
    switch (r) {
    case R_LT: return uns ? C_B : C_L;
    case R_LE: return uns ? C_BE : C_LE;
    case R_GT: return uns ? C_A : C_G;
    case R_GE: return uns ? C_AE : C_GE;
    case R_EQ: return C_E;
    default: return C_NE;
    }
}

class Gen {
public:
    Program* prog;
    ObjModule* mod;
    Asm* a = nullptr;
    Obj* fn = nullptr;
    int retLabel = 0;
    std::map<int, int> labelMap;
    int scratch = 0;          // bp offset of 12-byte scratch area
    bool usesAlloca = false;
    int fdepth = 0;           // pending values on the 8087 register stack
    int fconstCount = 0;
    std::map<std::string, std::string> fconsts;
    std::string modName;

    Gen(Program* p, ObjModule* m) : prog(p), mod(m) { modName = p->moduleName; }

    int L(int unique) {
        auto it = labelMap.find(unique);
        if (it != labelMap.end()) return it->second;
        int l = a->newLabel();
        labelMap[unique] = l;
        return l;
    }

    // ----------------------------------------------------------- helpers
    Mem scr(int d = 0) { return Mem::bp(scratch + d); }
    // [bx] after "mov bx, sp" must address the stack segment
    Mem spMem() { return g_model.farData ? Mem::bx().withSeg(SS) : Mem::bx(); }
    // struct/union values are passed around as full segment:offset addresses (DX:AX) in every model
    bool aggFar() const { return true; }

    void segToDX(AK k) {
        if (k == AK_FAR) return;
        a->movRS(DX, k == AK_SS ? SS : k == AK_CS ? CS : DS);
    }
    // memory operand [bx+disp] for an address of kind k (BX holds the offset, ES the segment if far)
    Mem bxMem(AK k, int disp) {
        Mem m = Mem::bx(disp);
        if (k == AK_FAR) return m.withSeg(ES);
        if (k == AK_SS && g_model.farData) return m.withSeg(SS);
        if (k == AK_CS) return m.withSeg(CS);
        return m;
    }
    void callHelper(const std::string& sym) { if (g_model.farCode) a->callFar(sym); else a->call(sym); }
    void funcSegToDX(Node* f) {
        if (f && f->kind == ND_VAR && f->var->ty->kind == TY_FUNC && g_model.farCode && !g_model.tiny) a->movRSeg(DX, f->var->asmName);
        else a->movRS(DX, CS);
    }

    bool isFarLv(Node* n) {
        switch (n->kind) {
        case ND_DEREF: return isFarPtr(n->lhs->ty);
        case ND_MEMBER: return isFarLv(n->lhs);
        case ND_COMMA: return isFarLv(n->rhs);
        default: return false;
        }
    }

    bool varMem(Obj* v, Mem& m) {
        if (v->isLocal) { m = Mem::bp(v->offset); return true; }
        m = Mem::abs(v->asmName);
        return true;
    }

    // A node whose value lives in directly addressable memory
    bool simpleMem(Node* n, Mem& m) {
        if (n->kind == ND_VAR && n->var->ty->kind != TY_FUNC) return varMem(n->var, m);
        if (n->kind == ND_MEMBER && n->member->bitWidth < 0 && simpleMem(n->lhs, m)) {
            m.disp += n->member->offset;
            return true;
        }
        if (n->kind == ND_DEREF) {
            Node* p = n->lhs;
            long long c = 0;
            if ((p->kind == ND_ADD || p->kind == ND_SUB) && isPtr(p->ty) && !isHugePtr(p->ty) && isConstInt(p->rhs, &c)) {
                if (p->kind == ND_SUB) c = -c;
                p = p->lhs;
            }
            if (p->kind == ND_CAST && p->lhs->ty->kind == TY_ARRAY && p->ty->kind == TY_PTR && !isHugePtr(p->ty)) p = p->lhs;
            if (p->ty->kind == TY_ARRAY && simpleMem(p, m)) { m.disp += (int)c; return true; }
        }
        return false;
    }

    bool hasCall(Node* n) {
        if (!n) return false;
        if (n->kind == ND_FUNCALL) return true;
        if (n->kind == ND_CAST && isFlonum(n->lhs->ty) && !isFlonum(n->ty)) return true;
        if ((n->kind == ND_MUL || n->kind == ND_DIV || n->kind == ND_MOD || n->kind == ND_SHL || n->kind == ND_SHR) && n->ty && n->ty->size == 4 && isInteger(n->ty)) return true;
        if ((n->kind == ND_ADD || n->kind == ND_SUB) && n->ty && isHugePtr(n->ty)) return true;
        if (n->kind == ND_BUILTIN && n->builtin == BI_HUGEDIFF) return true;
        if (hasCall(n->lhs) || hasCall(n->rhs) || hasCall(n->cond) || hasCall(n->then) || hasCall(n->els)) return true;
        for (Node* x : n->args) if (hasCall(x)) return true;
        for (Node* x : n->body) if (hasCall(x)) return true;
        return false;
    }

    // simple expression: evaluating it touches only AX/DX/FPU (never BX/CX/ES)
    bool isSimple(Node* n) {
        Mem m;
        switch (n->kind) {
        case ND_NUM: case ND_FNUM: return true;
        case ND_VAR: return true;
        case ND_MEMBER: return simpleMem(n, m);
        case ND_CAST:
            if (isAgg(n->ty) || n->lhs->ty->kind == TY_ARRAY || n->lhs->ty->kind == TY_FUNC) return isSimple(n->lhs) && n->lhs->kind == ND_VAR;
            return isSimple(n->lhs);
        case ND_PSEUDOREG: return n->val != 3 && n->val != 1 && n->val != 11 && n->val != 15 && n->val != 9 && n->val != 13 && n->val != 16;
        default: return false;
        }
    }

    static long long truncInt(long long x, Type* t) {
        int sz = t->size;
        if (sz == 1) return t->isUnsigned ? (long long)(uint8_t)x : (long long)(int8_t)x;
        if (sz == 2) return t->isUnsigned ? (long long)(uint16_t)x : (long long)(int16_t)x;
        if (sz == 4) return t->isUnsigned ? (long long)(uint32_t)x : (long long)(int32_t)x;
        return x;
    }

    bool isConstInt(Node* n, long long* v) {
        long long x, y;
        if (!n->ty || !(isInteger(n->ty) || (isPtr(n->ty) && n->kind != ND_VAR))) return false;
        switch (n->kind) {
        case ND_NUM: *v = n->val; return true;
        case ND_CAST:
            if (n->builtin == -1) return false;
            if (!(isInteger(n->lhs->ty) || isPtr(n->lhs->ty))) return false;
            if (isPtr(n->ty) && n->ty->size == 4) return false;
            if (!isConstInt(n->lhs, &x)) return false;
            *v = truncInt(x, n->ty);
            return true;
        case ND_ADD: case ND_SUB: case ND_MUL: case ND_SHL: case ND_BITAND: case ND_BITOR: case ND_BITXOR:
            if (isPtr(n->ty)) return false;
            if (!isConstInt(n->lhs, &x) || !isConstInt(n->rhs, &y)) return false;
            switch (n->kind) {
            case ND_ADD: x += y; break;
            case ND_SUB: x -= y; break;
            case ND_MUL: x *= y; break;
            case ND_SHL: x <<= (y & 31); break;
            case ND_BITAND: x &= y; break;
            case ND_BITOR: x |= y; break;
            default: x ^= y; break;
            }
            *v = truncInt(x, n->ty);
            return true;
        case ND_NEG:
            if (!isConstInt(n->lhs, &x)) return false;
            *v = truncInt(-x, n->ty);
            return true;
        default:
            return false;
        }
    }

    void extendAL(Type* t) {
        if (t->isUnsigned) a->movRI8(AH, 0); else a->cbw();
    }

    // load a value of type t from memory operand m
    void loadMem(Type* t, const Mem& m) {
        switch (t->kind) {
        case TY_CHAR: a->movRM8(AL, m); extendAL(t); return;
        case TY_SHORT: case TY_INT: case TY_ENUM: a->movRM(AX, m); return;
        case TY_PTR:
            if (t->size == 4) { a->movRM(AX, m); a->movRM(DX, m.plus(2)); }
            else a->movRM(AX, m);
            return;
        case TY_LONG: a->movRM(AX, m); a->movRM(DX, m.plus(2)); return;
        case TY_FLOAT: case TY_DOUBLE: case TY_LDOUBLE: a->fldM(t->size, m); return;
        default: {
            // aggregate/array/function: produce address
            AK k = addrOfMem(m);
            if (isAgg(t) && aggFar()) segToDX(k);
            return;
        }
        }
    }

    AK addrOfMem(const Mem& m) {
        if (m.rm < 0) { a->movRSym(AX, m.sym, m.disp); return AK_DS; }
        if (m.seg == ES) { a->lea(AX, m); a->movRS(DX, ES); return AK_FAR; }
        a->lea(AX, m);
        if (m.seg == SS || m.rm == 2 || m.rm == 3 || m.rm == 6) return AK_SS;
        if (m.seg == CS) return AK_CS;
        return AK_DS;
    }

    void storeMem(Type* t, const Mem& m, bool keep) {
        switch (t->kind) {
        case TY_CHAR: a->movMR8(m, AL); return;
        case TY_SHORT: case TY_INT: case TY_ENUM: a->movMR(m, AX); return;
        case TY_PTR:
            a->movMR(m, AX);
            if (t->size == 4) a->movMR(m.plus(2), DX);
            return;
        case TY_LONG: a->movMR(m, AX); a->movMR(m.plus(2), DX); return;
        case TY_FLOAT: case TY_DOUBLE:
            if (keep) a->fstM(t->size, m); else a->fstpM(t->size, m);
            return;
        case TY_LDOUBLE:
            a->fstpM(10, m);
            if (keep) a->fldM(10, m);
            return;
        case TY_STRUCT: case TY_UNION: {
            // source address in AX (DX:AX in far-data models)
            bool bpBased = m.rm == 2 || m.rm == 3 || m.rm == 6;
            if (m.seg != ES) {
                if (m.seg == SS || (bpBased && m.seg < 0)) a->pushS(SS); else if (m.seg == CS) a->pushS(CS); else a->pushS(DS);
                a->popS(ES);
            }
            a->lea(DI, m);
            a->movRR(SI, AX);
            if (aggFar()) { a->pushS(DS); a->movSR(DS, DX); }
            copyBytes(t->size);
            if (aggFar()) a->popS(DS);
            a->lea(AX, m);
            if (aggFar() || m.seg == ES) a->movRS(DX, ES);
            return;
        }
        default: errorAt(SrcLoc(), "Internal: bad store type %s", typeName(t).c_str());
        }
    }

    void copyBytes(int size) {
        a->db(0xFC); // cld
        if (size % 2 == 0) { a->movRI(CX, size / 2); a->db(0xF3); a->db(0xA5); }
        else { a->movRI(CX, size); a->db(0xF3); a->db(0xA4); }
    }

    // ----------------------------------------------------------- addresses
    // computes address of lvalue: near -> AX, far -> DX:AX. Returns true if far.
    AK genAddr(Node* n) {
        int disp = 0;
        AK k = genAddrD(n, &disp);
        if (disp) a->aluRI(A_ADD, AX, disp);
        return k;
    }

    // address = AX (DX:AX if far) + *disp
    AK genAddrD(Node* n, int* disp) {
        Mem sm;
        if (n->ty && n->ty->kind != TY_FUNC && simpleMem(n, sm) && n->kind != ND_VAR) return addrOfMem(sm);
        if (n->kind == ND_DEREF) {
            Node* p = n->lhs;
            long long c;
            if ((p->kind == ND_ADD || p->kind == ND_SUB) && isPtr(p->ty) && !isHugePtr(p->ty) && isConstInt(p->rhs, &c) && p->lhs->ty->kind != TY_ARRAY) {
                genExpr(p->lhs);
                *disp += (int)(p->kind == ND_SUB ? -c : c);
                return isFarPtr(p->ty) ? AK_FAR : AK_DS;
            }
        }
        if (n->kind == ND_MEMBER) {
            AK k = genAddrD(n->lhs, disp);
            *disp += n->member->offset;
            return k;
        }
        switch (n->kind) {
        case ND_VAR: {
            Mem m; varMem(n->var, m);
            if (n->var->ty->kind == TY_FUNC) { a->movRSym(AX, n->var->asmName); return AK_CS; }
            return addrOfMem(m);
        }
        case ND_DEREF: {
            Type* pt = n->lhs->ty;
            if (pt->kind == TY_ARRAY) return genAddr(n->lhs);
            genExpr(n->lhs);
            if (pt->kind == TY_FUNC) return AK_CS;
            return isFarPtr(pt) ? AK_FAR : AK_DS;
        }
        case ND_COMMA:
            genDiscard(n->lhs);
            return genAddrD(n->rhs, disp);
        case ND_CAST:
            if (isAgg(n->ty)) return genAddr(n->lhs);
            break;
        default:
            break;
        }
        if (isAgg(n->ty)) { genExpr(n); return aggFar() ? AK_FAR : AK_DS; }
        errorAt(n->loc, "Lvalue required");
    }

    // ----------------------------------------------------------- conversions
    void convert(Type* from, Type* to, Node* src) {
        if (to->kind == TY_VOID) { if (valClass(from) == VC_F) a->fpop(); return; }
        if (from->kind == TY_FUNC) {
            // function designator: offset in AX
            if (valClass(to) == VC_DW) funcSegToDX(src);
            else if (valClass(to) == VC_W && to->size == 1) extendAL(to);
            return;
        }
        if (from->kind == TY_ARRAY) {
            // handled in genExpr(ND_CAST) where the address kind is known
            if (valClass(to) == VC_W && to->size == 1) extendAL(to);
            return;
        }
        ValClass fc = valClass(from), tc = valClass(to);
        if (fc == VC_AGG || tc == VC_AGG) return;
        if (fc == VC_W && tc == VC_W) {
            if (to->size == 1 && !(from->size == 1 && from->isUnsigned == to->isUnsigned)) extendAL(to);
            return;
        }
        if (fc == VC_W && tc == VC_DW) {
            if (to->kind == TY_PTR) {
                if (from->kind == TY_PTR) {
                    if (from->base && from->base->kind == TY_FUNC) a->movRS(DX, CS);
                    else a->movRS(DX, DS);
                } else a->aluRR(A_XOR, DX, DX);
                return;
            }
            if (from->kind == TY_PTR) { a->movRS(DX, (from->base && from->base->kind == TY_FUNC) ? CS : DS); return; }
            if (from->isUnsigned || from->kind == TY_PTR) a->aluRR(A_XOR, DX, DX); else a->cwd();
            return;
        }
        if (fc == VC_DW && tc == VC_W) { if (to->size == 1) extendAL(to); return; }
        if (fc == VC_DW && tc == VC_DW) return;
        if (fc == VC_W && tc == VC_F) {
            a->movMR(scr(), AX);
            if (from->isUnsigned) { a->movMI(scr(2), 0); a->fildD(scr()); }
            else a->fildW(scr());
            return;
        }
        if (fc == VC_DW && tc == VC_F) {
            a->movMR(scr(), AX); a->movMR(scr(2), DX);
            if (from->isUnsigned) { a->movMI(scr(4), 0); a->movMI(scr(6), 0); a->fildQ(scr()); }
            else a->fildD(scr());
            return;
        }
        if (fc == VC_F && (tc == VC_W || tc == VC_DW)) {
            callHelper("__ftol");
            if (tc == VC_W && to->size == 1) extendAL(to);
            return;
        }
        if (fc == VC_F && tc == VC_F) {
            if (to->kind == TY_FLOAT && from->kind != TY_FLOAT) { a->fstpM(4, scr()); a->fldM(4, scr()); }
            else if (to->kind == TY_DOUBLE && from->kind == TY_LDOUBLE) { a->fstpM(8, scr()); a->fldM(8, scr()); }
            return;
        }
        if (tc == VC_VOID) return;
        errorAt(src ? src->loc : SrcLoc(), "Internal: unsupported conversion %s -> %s", typeName(from).c_str(), typeName(to).c_str());
    }

    // ----------------------------------------------------------- floating constants
    std::string fconstSym(double v, int size) {
        std::vector<uint8_t> bytes(size);
        if (size == 4) { float f = (float)v; memcpy(bytes.data(), &f, 4); }
        else memcpy(bytes.data(), &v, 8);
        std::string key((char*)bytes.data(), size);
        auto it = fconsts.find(key);
        if (it != fconsts.end()) return it->second;
        std::string sym = strfmt("@%s@F%d", modName.c_str(), fconstCount++);
        Chunk c;
        c.sec = SEC_DATA; c.bytes = bytes; c.align = 2;
        c.syms.push_back({sym, 0});
        mod->chunks.push_back(c);
        fconsts[key] = sym;
        return sym;
    }

    void loadFConst(double v, Type* t) {
        if (v == 0.0 && !std::signbit(v)) { a->fpu2(0xD9, 0xEE); return; }  // fldz
        if (v == 1.0) { a->fpu2(0xD9, 0xE8); return; }                       // fld1
        int sz = t->kind == TY_FLOAT ? 4 : 8;
        if (sz == 8 && (double)(float)v == v) sz = 4;
        a->fldM(sz, Mem::abs(fconstSym(v, sz)));
    }

    // ----------------------------------------------------------- pseudo registers
    void readPseudo(int r) {
        if (r < 8) a->movRR(AX, r);
        else if (r < 16) {
            int r8 = r - 8;
            if (r8 == AH) a->movRR8(AL, AH);
            else a->movRR8(AL, r8);
            a->movRI8(AH, 0);
        } else if (r < 20) a->movRS(AX, r - 16);
        else { a->db(0x9C); a->pop(AX); }
    }

    void genPseudoAssign(Node* n, bool wantValue) {
        int r = (int)n->lhs->val;
        Node* rhs = n->rhs;
        long long v;
        Mem m;
        Node* inner = rhs;
        while (inner->kind == ND_CAST && isInteger(inner->ty) && (isInteger(inner->lhs->ty) || isPtr(inner->lhs->ty)) && inner->lhs->ty->size <= 2) inner = inner->lhs;
        if (isConstInt(rhs, &v)) {
            if (r < 8) a->movRI(r, (int)v);
            else if (r < 16) a->movRI8(r - 8, (int)v);
            else if (r < 20) { a->movRI(AX, (int)v); a->movSR(r - 16, AX); }
            else { a->movRI(AX, (int)v); a->push(AX); a->db(0x9D); }
        } else if (inner->kind == ND_PSEUDOREG && inner->val < 8 && r < 8) {
            a->movRR(r, (int)inner->val);
        } else if (inner->kind == ND_PSEUDOREG && inner->val >= 16 && inner->val < 20 && r < 8) {
            a->movRS(r, (int)inner->val - 16);
        } else if (inner->kind == ND_PSEUDOREG && inner->val < 8 && r >= 16 && r < 20) {
            a->movSR(r - 16, (int)inner->val);
        } else if (simpleMem(inner, m) && inner->ty->size == 2 && (r < 8 || (r >= 16 && r < 20))) {
            if (r < 8) a->movRM(r, m); else a->movSM(r - 16, m);
        } else if (simpleMem(inner, m) && r >= 8 && r < 16) {
            a->movRM8(r - 8, m);
        } else {
            genExpr(rhs);
            if (r < 8) a->movRR(r, AX);
            else if (r < 16) { if (r - 8 != AL) a->movRR8(r - 8, AL); }
            else if (r < 20) a->movSR(r - 16, AX);
            else { a->push(AX); a->db(0x9D); }
        }
        if (wantValue) readPseudo(r);
    }

    // ----------------------------------------------------------- bitfields
    void loadBitfield(Member* mb, const Mem& m) {
        a->movRM(AX, m);
        int w = mb->bitWidth;
        if (mb->ty->isUnsigned || w == 16) {
            if (mb->bitOffset) { a->movRI8(CL, mb->bitOffset); a->shrCL(AX); }
            if (w < 16) a->aluRI(A_AND, AX, (1 << w) - 1);
        } else {
            int left = 16 - w - mb->bitOffset;
            if (left) { a->movRI8(CL, left); a->shlCL(AX); }
            if (16 - w) { a->movRI8(CL, 16 - w); a->sarCL(AX); }
        }
    }

    // ----------------------------------------------------------- expressions
    void genDiscard(Node* n) {
        if (n->kind == ND_CAST && n->builtin == -1 && n->init) { genDiscard(n->init); return; }
        if (n->kind == ND_ASSIGN && n->lhs->kind == ND_PSEUDOREG) { genPseudoAssign(n, false); return; }
        if (n->kind == ND_COMMA) { genDiscard(n->lhs); genDiscard(n->rhs); return; }
        if (n->kind == ND_ASSIGN && tryIncDec(n)) return;
        if (n->kind == ND_ASSIGN && tryStorePseudo(n)) return;
        if (n->kind == ND_CAST && n->ty->kind == TY_VOID) { genDiscard(n->lhs); return; }
        genExpr(n);
        if (valClass(n->ty) == VC_F) a->fpop();
    }

    // var = _REG  ->  mov [var], reg   (Turbo C semantics: does not disturb other registers)
    bool tryStorePseudo(Node* n) {
        Mem m;
        if (!simpleMem(n->lhs, m)) return false;
        Node* r = n->rhs;
        while (r->kind == ND_CAST && r->ty->size == r->lhs->ty->size && (isInteger(r->ty) || isPtr(r->ty))) r = r->lhs;
        if (r->kind != ND_PSEUDOREG) return false;
        int reg = (int)r->val;
        int sz = n->lhs->ty->size;
        if (sz == 2 && reg < 8) { a->movMR(m, reg); return true; }
        if (sz == 2 && reg >= 16 && reg < 20) { a->movMS(m, reg - 16); return true; }
        if (sz == 1 && reg >= 8 && reg < 16) { a->movMR8(m, reg - 8); return true; }
        return false;
    }

    // x = x +/- const  ->  add/sub word [x], const  (statement context)
    bool tryIncDec(Node* n) {
        Mem m;
        if (!simpleMem(n->lhs, m)) return false;
        Type* t = n->lhs->ty;
        if (!(isInteger(t) || (isPtr(t) && t->size == 2)) || t->size > 2) {
            if (!(isInteger(t) && t->size == 4)) return false;
        }
        Node* r = n->rhs;
        if (r->kind == ND_CAST && r->ty->size == t->size) r = r->lhs;
        if (r->kind == ND_CAST && isInteger(r->ty) && r->ty->size >= 2) r = r->lhs;
        if ((r->kind != ND_ADD && r->kind != ND_SUB)) return false;
        Node* x = r->lhs;
        while (x->kind == ND_CAST) x = x->lhs;
        Mem m2;
        if (!simpleMem(x, m2) || x->kind != n->lhs->kind || m2.rm != m.rm || m2.disp != m.disp || m2.sym != m.sym) return false;
        if (x->ty->size != t->size) return false;
        long long c;
        if (!isConstInt(r->rhs, &c)) return false;
        if (r->kind == ND_SUB) c = -c;
        if (t->size == 1) {
            if (c == 1) a->incM(m, false); else if (c == -1) a->decM(m, false); else a->aluMI8(A_ADD, m, (int)c);
        } else if (t->size == 2) {
            if (c == 1) a->incM(m, true); else if (c == -1) a->decM(m, true); else a->aluMI(A_ADD, m, (int)c);
        } else {
            a->aluMI(A_ADD, m, (int)(c & 0xFFFF));
            a->aluMI(A_ADC, m.plus(2), (int)((c >> 16) & 0xFFFF));
        }
        return true;
    }

    void genExpr(Node* n) {
        switch (n->kind) {
        case ND_NULL_EXPR: return;
        case ND_NUM: {
            ValClass c = valClass(n->ty);
            if (c == VC_F) { loadFConst((double)n->val, n->ty); return; }
            int lo = (int)(n->val & 0xFFFF), hi = (int)((n->val >> 16) & 0xFFFF);
            if (lo == 0) a->aluRR(A_XOR, AX, AX); else a->movRI(AX, lo);
            if (c == VC_DW) { if (hi == 0) a->aluRR(A_XOR, DX, DX); else a->movRI(DX, hi); }
            return;
        }
        case ND_FNUM: loadFConst(n->fval, n->ty); return;
        case ND_VAR: {
            Mem m; varMem(n->var, m);
            if (n->var->ty->kind == TY_FUNC) { a->movRSym(AX, n->var->asmName); return; }
            loadMem(n->ty, m);
            return;
        }
        case ND_PSEUDOREG: readPseudo((int)n->val); return;
        case ND_MEMBER: {
            Mem m;
            if (n->member->bitWidth >= 0) {
                AK k = genAddr(n);
                a->movRR(BX, AX);
                if (k == AK_FAR) a->movSR(ES, DX);
                loadBitfield(n->member, bxMem(k, 0));
                return;
            }
            if (simpleMem(n, m)) { loadMem(n->ty, m); return; }
            int disp = 0;
            AK k = genAddrD(n, &disp);
            loadVia(n->ty, k, disp);
            return;
        }
        case ND_DEREF: {
            if (n->ty->kind == TY_FUNC) { genExpr(n->lhs); return; }
            Mem m;
            if (simpleMem(n, m)) { loadMem(n->ty, m); return; }
            int disp = 0;
            AK k = genAddrD(n, &disp);
            loadVia(n->ty, k, disp);
            return;
        }
        case ND_ADDR: {
            Node* l = n->lhs;
            AK k = genAddr(l);
            if (n->ty->size == 4 && k != AK_FAR) {
                if (l->ty->kind == TY_FUNC) funcSegToDX(l); else segToDX(k);
            }
            return;
        }
        case ND_ASSIGN: genAssign(n); return;
        case ND_COMMA: genDiscard(n->lhs); genExpr(n->rhs); return;
        case ND_CAST: {
            if (n->builtin == -1 && n->init) {
                // post increment/decrement used as a value
                genExpr(n->lhs);
                return;
            }
            Type* from = n->lhs->ty;
            if (isAgg(n->ty)) { genExpr(n->lhs); return; }
            if (from->kind == TY_ARRAY) {
                AK k = genAddr(n->lhs);
                if (valClass(n->ty) == VC_DW) { if (k != AK_FAR) segToDX(k); }
                else if (n->ty->size == 1) extendAL(n->ty);
                return;
            }
            genExpr(n->lhs);
            convert(from, n->ty, n->lhs);
            return;
        }
        case ND_MEMZERO: {
            Mem m; varMem(n->var, m);
            a->lea(DI, m);
            a->pushS(SS); a->popS(ES);
            a->aluRR(A_XOR, AX, AX);
            a->db(0xFC);
            int sz = n->var->ty->size;
            if (sz % 2 == 0) { a->movRI(CX, sz / 2); a->db(0xF3); a->db(0xAB); }
            else { a->movRI(CX, sz); a->db(0xF3); a->db(0xAA); }
            return;
        }
        case ND_COND: {
            int lElse = a->newLabel(), lEnd = a->newLabel();
            genCond(n->cond, lElse, false);
            if (n->ty->kind == TY_VOID) genDiscard(n->then); else genExpr(n->then);
            a->jmp(lEnd);
            a->bind(lElse);
            if (n->ty->kind == TY_VOID) genDiscard(n->els); else genExpr(n->els);
            a->bind(lEnd);
            return;
        }
        case ND_NOT: case ND_LOGAND: case ND_LOGOR: case ND_EQ: case ND_NE: case ND_LT: case ND_LE:
            boolValue(n);
            return;
        case ND_NEG: {
            genExpr(n->lhs);
            switch (valClass(n->ty)) {
            case VC_W: a->neg(AX); break;
            case VC_DW: a->neg(DX); a->neg(AX); a->aluRI(A_SBB, DX, 0); break;
            case VC_F: a->fpu2(0xD9, 0xE0); break;
            default: break;
            }
            return;
        }
        case ND_BITNOT:
            genExpr(n->lhs);
            a->not_(AX);
            if (valClass(n->ty) == VC_DW) a->not_(DX);
            return;
        case ND_FUNCALL: genCall(n); return;
        case ND_BUILTIN: genBuiltin(n); return;
        case ND_STMT_EXPR:
            for (Node* s : n->body) genStmt(s);
            return;
        default:
            break;
        }
        genBinary(n);
    }

    void loadVia(Type* t, AK k, int disp = 0) {
        // address in AX (DX:AX if far) + disp
        if (t->kind == TY_ARRAY || t->kind == TY_FUNC || isAgg(t)) {
            if (disp) a->aluRI(A_ADD, AX, disp);
        }
        if (t->kind == TY_ARRAY || t->kind == TY_FUNC) return;  // address is the value
        if (isAgg(t)) {
            segToDX(k);
            return;
        }
        a->movRR(BX, AX);
        if (k == AK_FAR) a->movSR(ES, DX);
        loadMem(t, bxMem(k, disp));
    }

    void genAssign(Node* n) {
        Node* lhs = n->lhs;
        Node* rhs = n->rhs;
        Type* t = lhs->ty;
        if (lhs->kind == ND_PSEUDOREG) { genPseudoAssign(n, true); return; }
        Mem m;
        if (lhs->kind == ND_MEMBER && lhs->member->bitWidth >= 0) {
            Member* mb = lhs->member;
            AK k = genAddr(lhs);
            bool far = k == AK_FAR;
            if (far) a->push(DX);
            a->push(AX);
            genExpr(rhs);
            a->pop(BX);
            if (far) a->popS(ES);
            Mem bm = bxMem(k, 0);
            int w = mb->bitWidth;
            unsigned mask = w >= 16 ? 0xFFFF : ((1u << w) - 1);
            if (w < 16) a->aluRI(A_AND, AX, (int)mask);
            a->push(AX);
            if (mb->bitOffset) { a->movRI8(CL, mb->bitOffset); a->shlCL(AX); }
            a->movRM(DX, bm);
            a->aluRI(A_AND, DX, (int)(~(mask << mb->bitOffset) & 0xFFFF));
            a->aluRR(A_OR, DX, AX);
            a->movMR(bm, DX);
            a->pop(AX);
            if (!mb->ty->isUnsigned && w < 16) { a->movRI8(CL, 16 - w); a->shlCL(AX); a->sarCL(AX); }
            return;
        }
        if (simpleMem(lhs, m)) {
            genExpr(rhs);
            storeMem(t, m, true);
            return;
        }
        if (isSimple(rhs) && !isAgg(t)) {
            int disp = 0;
            AK k = genAddrD(lhs, &disp);
            a->movRR(BX, AX);
            if (k == AK_FAR) a->movSR(ES, DX);
            genExpr(rhs);
            storeMem(t, bxMem(k, disp), true);
            return;
        }
        int disp = 0;
        AK k = genAddrD(lhs, &disp);
        bool far = k == AK_FAR;
        if (far) a->push(DX);
        a->push(AX);
        genExpr(rhs);
        a->pop(BX);
        if (far) a->popS(ES);
        storeMem(t, bxMem(k, disp), true);
    }

    void boolValue(Node* n) {
        int lF = a->newLabel(), lEnd = a->newLabel();
        genCond(n, lF, false);
        a->movRI(AX, 1);
        a->jmpShort(lEnd);
        a->bind(lF);
        a->aluRR(A_XOR, AX, AX);
        a->bind(lEnd);
    }

    // second operand for W-class binary ops
    struct Operand { enum { IMM, MEM, REG } kind; long long imm; Mem m; };

    Operand wOperand(Node* r) {
        Operand o;
        long long v;
        Mem m;
        if (isConstInt(r, &v)) { o.kind = Operand::IMM; o.imm = v; return o; }
        if (simpleMem(r, m) && r->ty->size == 2 && valClass(r->ty) == VC_W) { o.kind = Operand::MEM; o.m = m; return o; }
        if (r->kind == ND_CAST && isPtr(r->ty) && r->ty->size == 2 && simpleMem(r->lhs, m) && r->lhs->ty->size == 2 && valClass(r->lhs->ty) == VC_W) {
            o.kind = Operand::MEM; o.m = m; return o;
        }
        o.kind = Operand::REG;
        return o;
    }

    // evaluate lhs into AX and rhs into CX (or operand)
    Operand prepW(Node* n) {
        Operand o = wOperand(n->rhs);
        if (o.kind != Operand::REG) { genExpr(n->lhs); return o; }
        if (isSimple(n->lhs) && !hasCall(n->rhs)) {
            genExpr(n->rhs);
            a->movRR(CX, AX);
            genExpr(n->lhs);
            return o;
        }
        genExpr(n->lhs);
        a->push(AX);
        genExpr(n->rhs);
        a->movRR(CX, AX);
        a->pop(AX);
        return o;
    }

    void aluOperand(int op, const Operand& o) {
        if (o.kind == Operand::IMM) a->aluRI(op, AX, (int)o.imm);
        else if (o.kind == Operand::MEM) a->aluRM(op, AX, o.m);
        else a->aluRR(op, AX, CX);
    }
    void toCX(const Operand& o) {
        if (o.kind == Operand::IMM) a->movRI(CX, (int)o.imm);
        else if (o.kind == Operand::MEM) a->movRM(CX, o.m);
    }

    // DW: lhs -> DX:AX, rhs -> CX:BX
    bool prepDW(Node* n, long long* cval) {
        long long v;
        if (isConstInt(n->rhs, &v)) { genExpr(n->lhs); *cval = v; return true; }
        Mem m;
        if (simpleMem(n->rhs, m) && valClass(n->rhs->ty) == VC_DW) {
            genExpr(n->lhs);
            a->movRM(BX, m); a->movRM(CX, m.plus(2));
            return false;
        }
        genExpr(n->lhs);
        a->push(DX); a->push(AX);
        genExpr(n->rhs);
        a->movRR(BX, AX); a->movRR(CX, DX);
        a->pop(AX); a->pop(DX);
        return false;
    }

    // F: both operands on FPU stack. returns true if ST0 = lhs, ST1 = rhs
    bool prepF(Node* n, bool* memOp, Mem* m, int* msize) {
        *memOp = false;
        Node* r = n->rhs;
        // direct memory operand for float/double variables
        Mem mm;
        if (simpleMem(r, mm) && (r->ty->kind == TY_FLOAT || r->ty->kind == TY_DOUBLE)) {
            genExpr(n->lhs);
            *memOp = true; *m = mm; *msize = r->ty->size;
            return true;
        }
        if (r->kind == ND_CAST && simpleMem(r->lhs, mm) && (r->lhs->ty->kind == TY_FLOAT || r->lhs->ty->kind == TY_DOUBLE) && isFlonum(r->ty)) {
            genExpr(n->lhs);
            *memOp = true; *m = mm; *msize = r->lhs->ty->size;
            return true;
        }
        if (r->kind == ND_FNUM && r->fval != 0.0 && r->fval != 1.0) {
            genExpr(n->lhs);
            int sz = r->ty->kind == TY_FLOAT || (double)(float)r->fval == r->fval ? 4 : 8;
            *memOp = true; *m = Mem::abs(fconstSym(r->fval, sz)); *msize = sz;
            return true;
        }
        genExpr(n->lhs);
        if (hasCall(r) || fdepth >= 4) {
            a->aluRI(A_SUB, SP, 10);
            a->movRR(BX, SP);
            a->fstpM(10, spMem());
            genExpr(r);
            a->movRR(BX, SP);
            a->fldM(10, spMem());
            a->aluRI(A_ADD, SP, 10);
            return true;   // ST0 = lhs, ST1 = rhs
        }
        fdepth++;
        genExpr(r);
        fdepth--;
        return false;      // ST0 = rhs, ST1 = lhs
    }

    void genBinary(Node* n) {
        ValClass vc = valClass(n->ty);
        if (vc == VC_F) { genBinaryF(n); return; }
        if (vc == VC_DW) {
            if (isHugePtr(n->ty) && (n->kind == ND_ADD || n->kind == ND_SUB)) {
                // huge pointer +/- long: normalized segment arithmetic
                genExpr(n->lhs);
                a->push(DX); a->push(AX);
                genExpr(n->rhs);
                if (valClass(n->rhs->ty) == VC_W) { if (n->rhs->ty->isUnsigned) a->aluRR(A_XOR, DX, DX); else a->cwd(); }
                if (n->kind == ND_SUB) { a->neg(DX); a->neg(AX); a->aluRI(A_SBB, DX, 0); }
                a->movRR(BX, AX); a->movRR(CX, DX);
                a->pop(AX); a->pop(DX);
                callHelper("__hpadd");
                return;
            }
            if (isPtr(n->ty) && (n->kind == ND_ADD || n->kind == ND_SUB)) {
                // far pointer +/- offset (offset part only)
                Operand o = wOperand(n->rhs);
                if (o.kind == Operand::REG || valClass(n->rhs->ty) != VC_W) {
                    genExpr(n->lhs);
                    a->push(DX); a->push(AX);
                    genExpr(n->rhs);
                    a->movRR(CX, AX);
                    a->pop(AX); a->pop(DX);
                    a->aluRR(n->kind == ND_ADD ? A_ADD : A_SUB, AX, CX);
                    return;
                }
                genExpr(n->lhs);
                aluOperand(n->kind == ND_ADD ? A_ADD : A_SUB, o);
                return;
            }
            genBinaryDW(n);
            return;
        }
        bool uns = n->ty->isUnsigned;
        switch (n->kind) {
        case ND_ADD: case ND_SUB: case ND_BITAND: case ND_BITOR: case ND_BITXOR: {
            Operand o = prepW(n);
            int op = n->kind == ND_ADD ? A_ADD : n->kind == ND_SUB ? A_SUB : n->kind == ND_BITAND ? A_AND : n->kind == ND_BITOR ? A_OR : A_XOR;
            if (o.kind == Operand::IMM && (op == A_ADD || op == A_SUB) && (o.imm == 1 || o.imm == -1 || o.imm == 2 || o.imm == -2)) {
                int k = (int)(op == A_ADD ? o.imm : -o.imm);
                for (int i = 0; i < std::abs(k); i++) { if (k > 0) a->inc(AX); else a->dec(AX); }
                return;
            }
            aluOperand(op, o);
            return;
        }
        case ND_MUL: {
            Operand o = prepW(n);
            if (o.kind == Operand::IMM) {
                long long v = o.imm & 0xFFFF;
                if (v && (v & (v - 1)) == 0) {
                    int sh = 0; while ((1LL << sh) != v) sh++;
                    if (sh <= 3) for (int i = 0; i < sh; i++) a->shl1(AX);
                    else { a->movRI8(CL, sh); a->shlCL(AX); }
                    return;
                }
            }
            toCX(o);
            if (uns) a->mul(CX); else a->imul(CX);
            return;
        }
        case ND_DIV: case ND_MOD: {
            Operand o = prepW(n);
            if (o.kind == Operand::IMM && uns) {
                long long v = o.imm & 0xFFFF;
                if (v && (v & (v - 1)) == 0) {
                    if (n->kind == ND_MOD) { a->aluRI(A_AND, AX, (int)(v - 1)); return; }
                    int sh = 0; while ((1LL << sh) != v) sh++;
                    if (sh == 0) return;
                    if (sh == 1) a->shr1(AX); else { a->movRI8(CL, sh); a->shrCL(AX); }
                    return;
                }
            }
            toCX(o);
            if (uns) { a->aluRR(A_XOR, DX, DX); a->div(CX); }
            else { a->cwd(); a->idiv(CX); }
            if (n->kind == ND_MOD) a->movRR(AX, DX);
            return;
        }
        case ND_SHL: case ND_SHR: {
            long long v;
            if (isConstInt(n->rhs, &v)) {
                genExpr(n->lhs);
                v &= 31;
                if (v >= 16) { if (n->kind == ND_SHL || uns) a->aluRR(A_XOR, AX, AX); else { a->movRI8(CL, 15); a->sarCL(AX); } return; }
                if (v <= 2) {
                    for (int i = 0; i < v; i++) { if (n->kind == ND_SHL) a->shl1(AX); else if (uns) a->shr1(AX); else a->sar1(AX); }
                    return;
                }
                a->movRI8(CL, (int)v);
            } else {
                Operand o = prepW(n);
                toCX(o);
            }
            if (n->kind == ND_SHL) a->shlCL(AX); else if (uns) a->shrCL(AX); else a->sarCL(AX);
            return;
        }
        default:
            errorAt(n->loc, "Internal: invalid expression (kind %d)", n->kind);
        }
    }

    void genBinaryDW(Node* n) {
        bool uns = n->ty->isUnsigned;
        if (n->kind == ND_SHL || n->kind == ND_SHR) {
            long long v;
            if (isConstInt(n->rhs, &v)) {
                genExpr(n->lhs);
                v &= 31;
                if (v >= 16) {
                    if (n->kind == ND_SHL) { a->movRR(DX, AX); a->aluRR(A_XOR, AX, AX); }
                    else if (uns) { a->movRR(AX, DX); a->aluRR(A_XOR, DX, DX); }
                    else { a->movRR(AX, DX); a->cwd(); }
                    v -= 16;
                }
                if (v > 4) { a->movRI8(CL, (int)v); callHelper(n->kind == ND_SHL ? "__lshl" : uns ? "__lshr" : "__lsar"); return; }
                for (int i = 0; i < v; i++) {
                    if (n->kind == ND_SHL) { a->shl1(AX); a->rcl1(DX); }
                    else if (uns) { a->shr1(DX); a->rcr1(AX); }
                    else { a->sar1(DX); a->rcr1(AX); }
                }
                return;
            }
            genExpr(n->lhs);
            a->push(DX); a->push(AX);
            genExpr(n->rhs);
            a->movRR(CX, AX);
            a->pop(AX); a->pop(DX);
            callHelper(n->kind == ND_SHL ? "__lshl" : uns ? "__lshr" : "__lsar");
            return;
        }
        long long c = 0;
        bool imm = prepDW(n, &c);
        int lo = (int)(c & 0xFFFF), hi = (int)((c >> 16) & 0xFFFF);
        switch (n->kind) {
        case ND_ADD:
            if (imm) { a->aluRI(A_ADD, AX, lo); a->aluRI(A_ADC, DX, hi); }
            else { a->aluRR(A_ADD, AX, BX); a->aluRR(A_ADC, DX, CX); }
            return;
        case ND_SUB:
            if (imm) { a->aluRI(A_SUB, AX, lo); a->aluRI(A_SBB, DX, hi); }
            else { a->aluRR(A_SUB, AX, BX); a->aluRR(A_SBB, DX, CX); }
            return;
        case ND_BITAND: case ND_BITOR: case ND_BITXOR: {
            int op = n->kind == ND_BITAND ? A_AND : n->kind == ND_BITOR ? A_OR : A_XOR;
            if (imm) {
                if (!(op == A_AND && lo == 0xFFFF) && !(op != A_AND && lo == 0)) a->aluRI(op, AX, lo);
                if (!(op == A_AND && hi == 0xFFFF) && !(op != A_AND && hi == 0)) a->aluRI(op, DX, hi);
                if (op == A_AND && lo == 0) {}
            } else { a->aluRR(op, AX, BX); a->aluRR(op, DX, CX); }
            return;
        }
        case ND_MUL: case ND_DIV: case ND_MOD:
            if (imm) { a->movRI(BX, lo); a->movRI(CX, hi); }
            if (n->kind == ND_MUL) callHelper("__lmul");
            else if (n->kind == ND_DIV) callHelper(uns ? "__uldiv" : "__ldiv");
            else callHelper(uns ? "__ulmod" : "__lmod");
            return;
        default:
            errorAt(n->loc, "Internal: invalid long expression");
        }
    }

    void genBinaryF(Node* n) {
        bool memOp; Mem m; int ms = 0;
        bool lhsTop = prepF(n, &memOp, &m, &ms);
        if (memOp) {
            int op = ms == 4 ? 0xD8 : 0xDC;
            int reg = n->kind == ND_ADD ? 0 : n->kind == ND_MUL ? 1 : n->kind == ND_SUB ? 4 : 6;
            if (n->kind != ND_ADD && n->kind != ND_MUL && n->kind != ND_SUB && n->kind != ND_DIV) errorAt(n->loc, "Illegal use of floating point");
            a->fpuM(op, reg, m);
            return;
        }
        switch (n->kind) {
        case ND_ADD: a->fpu2(0xDE, 0xC1); return;                 // faddp st1
        case ND_MUL: a->fpu2(0xDE, 0xC9); return;                 // fmulp st1
        case ND_SUB: a->fpu2(0xDE, lhsTop ? 0xE1 : 0xE9); return; // lhs - rhs
        case ND_DIV: a->fpu2(0xDE, lhsTop ? 0xF1 : 0xF9); return; // lhs / rhs
        default: errorAt(n->loc, "Illegal use of floating point");
        }
    }

    // ----------------------------------------------------------- conditions
    void genCond(Node* n, int label, bool jumpIfTrue) {
        switch (n->kind) {
        case ND_NOT: genCond(n->lhs, label, !jumpIfTrue); return;
        case ND_LOGAND:
            if (jumpIfTrue) {
                int skip = a->newLabel();
                genCond(n->lhs, skip, false);
                genCond(n->rhs, label, true);
                a->bind(skip);
            } else {
                genCond(n->lhs, label, false);
                genCond(n->rhs, label, false);
            }
            return;
        case ND_LOGOR:
            if (jumpIfTrue) {
                genCond(n->lhs, label, true);
                genCond(n->rhs, label, true);
            } else {
                int skip = a->newLabel();
                genCond(n->lhs, skip, true);
                genCond(n->rhs, label, false);
                a->bind(skip);
            }
            return;
        case ND_NUM: {
            if ((n->val != 0) == jumpIfTrue) a->jmp(label);
            return;
        }
        case ND_EQ: case ND_NE: case ND_LT: case ND_LE: {
            Rel r = n->kind == ND_EQ ? R_EQ : n->kind == ND_NE ? R_NE : n->kind == ND_LT ? R_LT : R_LE;
            if (!jumpIfTrue) r = invertRel(r);
            Type* t = n->lhs->ty;
            ValClass vc = valClass(t);
            if (vc == VC_W) {
                Operand o = prepW(n);
                if (o.kind == Operand::IMM && o.imm == 0 && (r == R_EQ || r == R_NE)) a->test(AX, AX);
                else aluOperand(A_CMP, o);
                a->jcc(ccFor(r, t->isUnsigned), label);
                return;
            }
            if (vc == VC_DW) {
                long long c = 0;
                bool imm = prepDW(n, &c);
                int lo = (int)(c & 0xFFFF), hi = (int)((c >> 16) & 0xFFFF);
                auto cmpHi = [&]() { if (imm) a->aluRI(A_CMP, DX, hi); else a->aluRR(A_CMP, DX, CX); };
                auto cmpLo = [&]() { if (imm) a->aluRI(A_CMP, AX, lo); else a->aluRR(A_CMP, AX, BX); };
                bool uns = t->isUnsigned;
                if (r == R_EQ) {
                    int skip = a->newLabel();
                    cmpHi(); a->jcc(C_NE, skip);
                    cmpLo(); a->jcc(C_E, label);
                    a->bind(skip);
                } else if (r == R_NE) {
                    cmpHi(); a->jcc(C_NE, label);
                    cmpLo(); a->jcc(C_NE, label);
                } else {
                    int skip = a->newLabel();
                    Rel strict = (r == R_LT || r == R_LE) ? R_LT : R_GT;
                    cmpHi();
                    a->jcc(ccFor(strict, uns), label);
                    a->jcc(C_NE, skip);
                    cmpLo();
                    a->jcc(ccFor(r, true), label);
                    a->bind(skip);
                }
                return;
            }
            if (vc == VC_F) {
                bool memOp; Mem m; int ms = 0;
                bool lhsTop = prepF(n, &memOp, &m, &ms);
                if (memOp) {
                    a->fpuM(ms == 4 ? 0xD8 : 0xDC, 3, m);   // fcomp mem: compare ST0(lhs) with mem
                } else {
                    a->fpu2(0xDE, 0xD9);                    // fcompp
                    if (!lhsTop) r = mirrorRel(r);
                }
                a->fstsw(scr(8));
                a->fw();
                a->movRM(AX, scr(8));
                a->db(0x9E); // sahf
                if (r == R_EQ || r == R_NE) a->jcc(r == R_EQ ? C_E : C_NE, label);
                else a->jcc(ccFor(r, true), label);
                return;
            }
            errorAt(n->loc, "Illegal structure operation");
        }
        default:
            break;
        }
        // generic: evaluate and test against zero
        genExpr(n);
        switch (valClass(n->ty)) {
        case VC_W:
            a->test(AX, AX);
            break;
        case VC_DW:
            a->aluRR(A_OR, AX, DX);
            break;
        case VC_F:
            a->fpu2(0xD9, 0xE4);  // ftst
            a->fstsw(scr(8));
            a->fpop();
            a->fw();
            a->movRM(AX, scr(8));
            a->db(0x9E);
            break;
        default:
            errorAt(n->loc, "Illegal structure operation");
        }
        a->jcc(jumpIfTrue ? C_NE : C_E, label);
    }

    // ----------------------------------------------------------- calls
    int pushArg(Node* arg) {
        Type* t = arg->ty;
        switch (valClass(t)) {
        case VC_W: genExpr(arg); a->push(AX); return 2;
        case VC_DW: genExpr(arg); a->push(DX); a->push(AX); return 4;
        case VC_F: {
            genExpr(arg);
            int sz = t->size;
            a->aluRI(A_SUB, SP, sz);
            a->movRR(BX, SP);
            a->fstpM(sz, spMem());
            return sz;
        }
        case VC_AGG: {
            genExpr(arg);   // address in AX (DX:AX far)
            int sz = align2(t->size);
            a->aluRI(A_SUB, SP, sz);
            a->movRR(SI, AX);
            a->movRR(DI, SP);
            a->pushS(SS); a->popS(ES);
            if (aggFar()) { a->pushS(DS); a->movSR(DS, DX); }
            copyBytes(sz);
            if (aggFar()) a->popS(DS);
            return sz;
        }
        default:
            errorAt(arg->loc, "Not an allowed type");
        }
    }

    void genCall(Node* n) {
        Type* fty = n->funcTy;
        int bytes = 0;
        if (fty->cc == CALL_PASCAL) {
            for (Node* arg : n->args) bytes += pushArg(arg);
        } else {
            for (size_t i = n->args.size(); i-- > 0;) bytes += pushArg(n->args[i]);
        }
        if (n->retBuf) {
            if (g_model.farData) { a->pushS(SS); bytes += 2; }
            a->lea(AX, Mem::bp(n->retBuf->offset));
            a->push(AX);
            bytes += 2;
        }
        Node* f = n->fn;
        while (f->kind == ND_DEREF && f->ty->kind == TY_FUNC && f->lhs->ty->kind == TY_FUNC) f = f->lhs;
        if (f->kind == ND_VAR && f->var->ty->kind == TY_FUNC && !fty->isInterrupt) {
            if (f->var->ty->isFarFunc && g_model.tiny) { a->pushS(CS); a->call(f->var->asmName); }   // far call within the one segment
            else if (f->var->ty->isFarFunc) a->callFar(f->var->asmName);
            else a->call(f->var->asmName);
        } else {
            Node* fp = f;
            if (fp->kind == ND_DEREF && fp->ty->kind == TY_FUNC) fp = fp->lhs;
            genExpr(fp);
            bool far = fp->ty->kind == TY_PTR && fp->ty->size == 4;
            if (fp->ty->kind == TY_FUNC) {
                if (fty->isInterrupt || fp->ty->isFarFunc) { funcSegToDX(fp); far = true; }
            }
            if (far) {
                a->movMR(scr(0), AX);
                a->movMR(scr(2), DX);
                if (fty->isInterrupt) a->db(0x9C); // pushf: emulate INT
                a->callFarM(scr(0));
            } else {
                a->movRR(BX, AX);
                a->callR(BX);
            }
        }
        if (fty->cc != CALL_PASCAL && bytes) a->aluRI(A_ADD, SP, bytes);
        if (n->retBuf) { a->lea(AX, Mem::bp(n->retBuf->offset)); a->movRS(DX, SS); }
    }

    // ----------------------------------------------------------- builtins
    void genBuiltin(Node* n) {
        switch (n->builtin) {
        case BI_GENINT: a->int_((int)n->val & 0xFF); return;
        case BI_EMIT: for (uint8_t c : n->asmBytes) a->db(c); return;
        case BI_INPORTB: genExpr(n->args[0]); a->movRR(DX, AX); a->db(0xEC); a->movRI8(AH, 0); return;
        case BI_INPORT: genExpr(n->args[0]); a->movRR(DX, AX); a->db(0xED); return;
        case BI_OUTPORTB: case BI_OUTPORT:
            genExpr(n->args[1]); a->push(AX);
            genExpr(n->args[0]); a->movRR(DX, AX);
            a->pop(AX);
            a->db(n->builtin == BI_OUTPORTB ? 0xEE : 0xEF);
            return;
        case BI_ENABLE: a->db(0xFB); return;
        case BI_DISABLE: a->db(0xFA); return;
        case BI_FSQRT: genExpr(n->args[0]); a->fpu2(0xD9, 0xFA); return;
        case BI_FABS: genExpr(n->args[0]); a->fpu2(0xD9, 0xE1); return;
        case BI_FRNDINT: genExpr(n->args[0]); a->fpu2(0xD9, 0xFC); return;
        case BI_F2XM1: genExpr(n->args[0]); a->fpu2(0xD9, 0xF0); return;
        case BI_FPTAN: genExpr(n->args[0]); a->fpu2(0xD9, 0xF2); a->fpu2(0xDE, 0xF9); return;
        case BI_FPATAN: genF2(n->args[0], n->args[1]); a->fpu2(0xD9, 0xF3); return;
        case BI_FYL2X: genF2(n->args[0], n->args[1]); a->fpu2(0xD9, 0xF1); return;
        case BI_FSCALE: genF2(n->args[1], n->args[0]); a->fpu2(0xD9, 0xFD); a->fpu2(0xDD, 0xD9); return;
        case BI_FPREM: {
            genF2(n->args[1], n->args[0]);
            int l = a->newLabel();
            a->bind(l);
            a->fpu2(0xD9, 0xF8);
            a->fstsw(scr(8)); a->fw();
            a->movRM(AX, scr(8)); a->db(0x9E);
            a->jccShort(C_P, l);
            a->fpu2(0xDD, 0xD9);
            return;
        }
        case BI_ALLOCA:
            genExpr(n->args[0]);
            a->inc(AX);
            a->aluRI8(A_AND, AL, 0xFE);
            a->aluRR(A_SUB, SP, AX);
            a->movRR(AX, SP);
            if (n->ty->size == 4) a->movRS(DX, SS);
            usesAlloca = true;
            return;
        case BI_FLDCW: genExpr(n->args[0]); a->movMR(scr(8), AX); a->fldcw(scr(8)); return;
        case BI_HUGEDIFF:
            genExpr(n->args[0]);
            a->push(DX); a->push(AX);
            genExpr(n->args[1]);
            a->movRR(BX, AX); a->movRR(CX, DX);
            a->pop(AX); a->pop(DX);
            callHelper("__hpdiff");
            return;
        case BI_FSTCW: a->fstcw(scr(8)); a->fw(); a->movRM(AX, scr(8)); return;
        }
        errorAt(n->loc, "Internal: unknown builtin");
    }
    void genF2(Node* first, Node* second) {
        genExpr(first);
        if (hasCall(second) || fdepth >= 4) {
            a->aluRI(A_SUB, SP, 10); a->movRR(BX, SP); a->fstpM(10, spMem());
            genExpr(second);
            a->movRR(BX, SP); a->fldM(10, spMem()); a->aluRI(A_ADD, SP, 10);
            a->fpu2(0xD9, 0xC9); // fxch: ST0 = second, ST1 = first
        } else { fdepth++; genExpr(second); fdepth--; }
    }

    // ----------------------------------------------------------- statements
    std::vector<DbgLine> dbgLines;
    void dbgMark(const SrcLoc& loc) {
        if (!g_debugInfo || !loc.file || !a) return;
        int p = a->pos();
        if (!dbgLines.empty() && dbgLines.back().offset == p) dbgLines.back() = {p, loc.file, loc.line};
        else if (dbgLines.empty() || dbgLines.back().line != loc.line || dbgLines.back().file != loc.file) dbgLines.push_back({p, loc.file, loc.line});
    }

    void genStmt(Node* n) {
        if (!n) return;
        if (n->kind != ND_BLOCK) dbgMark(n->loc);
        switch (n->kind) {
        case ND_BLOCK: for (Node* s : n->body) genStmt(s); return;
        case ND_EXPR_STMT: genDiscard(n->lhs); return;
        case ND_RETURN:
            if (n->lhs) {
                Type* rt = fn->ty->base;
                if (rt->kind == TY_VOID) genDiscard(n->lhs);
                else if (isAgg(rt)) {
                    genExpr(n->lhs);
                    a->movRR(SI, AX);
                    Mem rp = Mem::bp(fn->structRetPtr->offset);
                    if (fn->structRetPtr->ty->size == 4) a->les(DI, rp);
                    else { a->movRM(DI, rp); a->pushS(SS); a->popS(ES); }
                    a->pushS(DS); a->movSR(DS, DX);
                    copyBytes(rt->size);
                    a->popS(DS);
                    a->movRM(AX, rp);
                    if (fn->structRetPtr->ty->size == 4) a->movRM(DX, rp.plus(2)); else a->movRS(DX, SS);
                } else genExpr(n->lhs);
            }
            a->jmp(retLabel);
            return;
        case ND_IF: {
            int lElse = a->newLabel(), lEnd = a->newLabel();
            genCond(n->cond, lElse, false);
            genStmt(n->then);
            if (n->els) {
                a->jmp(lEnd);
                a->bind(lElse);
                genStmt(n->els);
                a->bind(lEnd);
            } else a->bind(lElse);
            return;
        }
        case ND_FOR: {
            if (n->init) genStmt(n->init);
            int lBody = a->newLabel(), lTest = a->newLabel();
            int lBrk = L(n->brkLabel), lCont = L(n->contLabel);
            if (n->cond) a->jmp(lTest);
            a->bind(lBody);
            genStmt(n->then);
            a->bind(lCont);
            dbgMark(n->loc);              // the loop line again: increment and test
            if (n->inc) genDiscard(n->inc);
            a->bind(lTest);
            if (n->cond) genCond(n->cond, lBody, true);
            else a->jmp(lBody);
            a->bind(lBrk);
            return;
        }
        case ND_DO: {
            int lBody = a->newLabel();
            int lBrk = L(n->brkLabel), lCont = L(n->contLabel);
            a->bind(lBody);
            genStmt(n->then);
            a->bind(lCont);
            if (n->cond) dbgMark(n->cond->loc);
            genCond(n->cond, lBody, true);
            a->bind(lBrk);
            return;
        }
        case ND_SWITCH: {
            genExpr(n->cond);
            bool dw = valClass(n->cond->ty) == VC_DW;
            int lBrk = L(n->brkLabel);
            // jump table for dense 16-bit switches
            if (!dw && n->cases.size() >= 5) {
                long long lo = n->cases[0]->caseBegin, hi = lo;
                for (Node* c : n->cases) { lo = std::min(lo, c->caseBegin); hi = std::max(hi, c->caseBegin); }
                long long range = hi - lo + 1;
                if (range <= (long long)n->cases.size() * 3 && range < 1024) {
                    int lDef = n->defaultCase ? L(n->defaultCase->uniqueLabel) : lBrk;
                    if (lo) a->aluRI(A_SUB, AX, (int)lo);
                    a->aluRI(A_CMP, AX, (int)(range - 1));
                    a->jcc(C_A, lDef);
                    a->shl1(AX);
                    a->movRR(BX, AX);
                    // jmp cs:[bx + table]
                    a->db(0x2E); a->db(0xFF); a->db(0xA7);
                    int tablePosFix = a->pos();
                    a->dw(0);
                    int lAfter = a->newLabel();
                    a->jmp(lAfter);  // never executed; keeps table out of the instruction stream
                    // table: we need its offset in the code segment -> reloc against function symbol
                    int tableOff = a->pos();
                    a->relocs.push_back({tablePosFix, R_ABS16, fn->asmName, tableOff});
                    std::vector<int> targets(range, lDef);
                    for (Node* c : n->cases) targets[c->caseBegin - lo] = L(c->uniqueLabel);
                    for (int t : targets) {
                        a->relocs.push_back({a->pos(), R_ABS16, fn->asmName, 0});
                        a->fixes.push_back({a->pos(), t, false});
                        a->dw(0);
                        // mark as absolute-within-function label: handled in finish via negative label trick
                        a->fixes.back().label = -(t + 1);
                    }
                    a->bind(lAfter);
                    genStmt(n->then);
                    a->bind(lBrk);
                    return;
                }
            }
            for (Node* c : n->cases) {
                int lc = L(c->uniqueLabel);
                if (dw) {
                    int skip = a->newLabel();
                    a->aluRI(A_CMP, DX, (int)((c->caseBegin >> 16) & 0xFFFF));
                    a->jccShort(C_NE, skip);
                    a->aluRI(A_CMP, AX, (int)(c->caseBegin & 0xFFFF));
                    a->jcc(C_E, lc);
                    a->bind(skip);
                } else {
                    a->aluRI(A_CMP, AX, (int)(c->caseBegin & 0xFFFF));
                    a->jcc(C_E, lc);
                }
            }
            if (n->defaultCase) a->jmp(L(n->defaultCase->uniqueLabel));
            else a->jmp(lBrk);
            genStmt(n->then);
            a->bind(lBrk);
            return;
        }
        case ND_CASE:
            a->bind(L(n->uniqueLabel));
            genStmt(n->lhs);
            return;
        case ND_GOTO: a->jmp(L(n->uniqueLabel)); return;
        case ND_LABEL: a->bind(L(n->uniqueLabel)); genStmt(n->lhs); return;
        case ND_BREAK: case ND_CONTINUE: a->jmp(L(n->uniqueLabel)); return;
        case ND_ASM: genAsm(n); return;
        default:
            genDiscard(n);
            return;
        }
    }

    void genAsm(Node* n) {
        auto lookup = [&](const std::string& name, Mem& m, Type*& ty) -> bool {
            for (auto& p : n->asmVars) {
                if (p.first == name) { varMem(p.second, m); ty = p.second->ty; return true; }
            }
            return false;
        };
        std::vector<Reloc> rel;
        int base = a->pos();
        std::vector<uint8_t> code = assembleInline(n->label, n, lookup, rel, base);
        for (auto& r : rel) { r.offset += base; a->relocs.push_back(r); }
        for (uint8_t c : code) a->db(c);
    }

    // ----------------------------------------------------------- functions
    void genFunction(Obj* f) {
        fn = f;
        g_curFunction = f->name;
        Asm as;
        a = &as;
        labelMap.clear();
        usesAlloca = false;
        bool intr = f->ty->isInterrupt;
        // parameter offsets
        if (intr) {
            int off = 0;
            for (Obj* p : f->params) { p->offset = off; off += 2; }
        } else {
            int off = f->ty->isFarFunc ? 6 : 4;
            if (f->structRetPtr) { f->structRetPtr->offset = off; off += f->structRetPtr->ty->size; }
            if (f->ty->cc == CALL_PASCAL) {
                int total = 0;
                for (Obj* p : f->params) total += align2(p->ty->size);
                int o = off + total;
                for (Obj* p : f->params) { o -= align2(p->ty->size); p->offset = o; }
            } else {
                for (Obj* p : f->params) { p->offset = off; off += align2(p->ty->size); }
            }
        }
        int paramBytes = 0;
        for (Obj* p : f->params) paramBytes += align2(p->ty->size);
        if (f->structRetPtr) paramBytes += f->structRetPtr->ty->size;
        // locals
        int off = 0;
        for (Obj* v : f->locals) {
            if (v->isParam || v == f->structRetPtr) continue;
            off += align2(v->ty->size);
            v->offset = -off;
        }
        off += 12;
        scratch = -off;
        int frame = off;

        if (intr) {
            for (int r : {AX, BX, CX, DX}) as.push(r);
            as.pushS(ES); as.pushS(DS);
            as.push(SI); as.push(DI); as.push(BP);
            if (g_model.tiny) as.movRS(BP, CS); else as.movRSeg(BP, "DGROUP");
            as.movSR(DS, BP);
            as.movRR(BP, SP);
            as.db(0xFC);
        } else {
            as.push(BP);
            as.movRR(BP, SP);
        }
        int framePos = as.pos();          // the function's own line: BP is set up from here on
        as.db(0x81); as.modrr(5, SP);     // sub sp, imm16
        as.dw(frame);
        if (!intr) { as.push(SI); as.push(DI); }
        retLabel = as.newLabel();
        dbgLines.clear();
        if (g_debugInfo) dbgLines.push_back({framePos, f->loc.file, f->loc.line});
        genStmt(f->body);
        as.bind(retLabel);
        if (f->endLoc.file) dbgMark(f->endLoc);
        if (intr) {
            as.movRR(SP, BP);
            as.pop(BP); as.pop(DI); as.pop(SI);
            as.popS(DS); as.popS(ES);
            for (int r : {DX, CX, BX, AX}) as.pop(r);
            as.iret();
        } else {
            if (usesAlloca) as.lea(SP, Mem::bp(-frame - 4));
            as.pop(DI); as.pop(SI);
            as.movRR(SP, BP);
            as.pop(BP);
            int popBytes = f->ty->cc == CALL_PASCAL ? paramBytes : 0;
            if (f->ty->isFarFunc) as.retf(popBytes); else as.ret(popBytes);
        }
        as.finish();
        Chunk c;
        c.sec = SEC_CODE;
        c.bytes = as.b;
        c.relocs = as.relocs;
        c.syms.push_back({f->asmName, 0});
        c.comdat = f->isComdat;
        for (auto& s : as.localSyms) c.syms.push_back(s);
        if (g_debugInfo) {
            c.dbg = std::make_shared<DbgInfo>();
            c.dbg->lines = dbgLines;
            c.dbg->funcs.push_back(makeDbgFunc(f, (int)c.bytes.size(), f->ty->isFarFunc));
        }
        mod->chunks.push_back(c);
        a = nullptr;
        fn = nullptr;
        g_curFunction.clear();
    }

    void genGlobal(Obj* v) {
        Chunk c;
        c.align = (v->ty->align > 1 || v->ty->size >= 2) && !v->isString ? 2 : 1;
        c.syms.push_back({v->asmName, 0});
        c.comdat = v->isComdat;
        if (v->hasInit) {
            c.sec = SEC_DATA;
            c.bytes = v->initData;
            if ((int)c.bytes.size() < v->ty->size) c.bytes.resize(v->ty->size, 0);
            for (auto& r : v->relocs) {
                Reloc rr;
                rr.offset = r.offset;
                rr.kind = r.seg ? R_SEG16 : R_ABS16;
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

void Asm::finish() {
    for (auto& f : fixes) {
        if (f.label < 0) {
            // absolute code offset of a label within this chunk (jump tables): reloc addend
            int l = -f.label - 1;
            if (labels[l] < 0) throw CompileError("Internal: unbound label");
            for (auto& r : relocs) if (r.offset == f.pos && r.kind == R_ABS16) { r.addend = labels[l]; break; }
            continue;
        }
        int target = labels[f.label];
        if (target < 0) throw CompileError("Internal: unbound label");
        if (f.shortJmp) {
            int d = target - (f.pos + 1);
            if (d < -128 || d > 127) throw CompileError("Internal: short jump out of range");
            b[f.pos] = (uint8_t)d;
        } else {
            int d = target - (f.pos + 2);
            b[f.pos] = (uint8_t)d;
            b[f.pos + 1] = (uint8_t)(d >> 8);
        }
    }
}

ObjModule* generateModule(Program* prog) {
    ObjModule* m = new ObjModule();
    m->name = prog->moduleName;
    Gen g(prog, m);
    g.run();
    return m;
}
