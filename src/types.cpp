// types.cpp - type helpers (16-bit Turbo C data model)
#include "ast.h"

Type* newType(TypeKind k, int size, int align) {
    Type* t = new Type();
    t->kind = k; t->size = size; t->align = align;
    return t;
}

static Type* mk(TypeKind k, int size, bool u) { Type* t = newType(k, size, size > 1 ? 2 : 1); t->isUnsigned = u; return t; }

// Turbo C: char signed by default, int 16, long 32, near pointers 16
MemModel g_model;
Type* tyVoid = newType(TY_VOID, 1, 1);
Type* tyChar = mk(TY_CHAR, 1, false);
Type* tySChar = [] { Type* t = mk(TY_CHAR, 1, false); t->tag = "signed"; return t; }();
Type* tyUChar = mk(TY_CHAR, 1, true);
Type* tyShort = mk(TY_SHORT, 2, false);
Type* tyUShort = mk(TY_SHORT, 2, true);
Type* tyInt = mk(TY_INT, 2, false);
Type* tyUInt = mk(TY_INT, 2, true);
Type* tyLong = mk(TY_LONG, 4, false);
Type* tyULong = mk(TY_LONG, 4, true);
Type* tyFloat = mk(TY_FLOAT, 4, false);
Type* tyDouble = mk(TY_DOUBLE, 8, false);
Type* tyLDouble = mk(TY_LDOUBLE, 10, false);
Type* tyLLong = mk(TY_LONG, 4, false);     // DOS: long long == long
Type* tyULLong = mk(TY_LONG, 4, true);
Type* tySizeT = tyUInt;
Type* tyPtrDiff = tyInt;
Type* tyBool = [] { Type* t = mk(TY_CHAR, 1, true); t->isBool = true; return t; }();
TargetInfo g_target;
LangInfo g_lang;

void setupTarget() {
    if (!g_target.win64) return;
    auto set = [](Type* t, int size, int align) { t->size = size; t->align = align; };
    set(tyShort, 2, 2); set(tyUShort, 2, 2);
    set(tyInt, g_target.intSize, g_target.intSize); set(tyUInt, g_target.intSize, g_target.intSize);
    set(tyLong, 4, 4); set(tyULong, 4, 4);
    set(tyFloat, 4, 4); set(tyDouble, 8, 8); set(tyLDouble, 8, 8);
    tyLDouble->kind = TY_LDOUBLE;
    tyLLong->kind = TY_LLONG; set(tyLLong, 8, 8);
    tyULLong->kind = TY_LLONG; set(tyULLong, 8, 8);
    tySizeT = tyULLong;
    tyPtrDiff = tyLLong;
}

Type* copyType(Type* t) { Type* r = new Type(*t); return r; }

Type* pointerTo(Type* base, PtrMod pm) {
    if (base->kind == TY_FUNC && base->isInterrupt) pm = PM_FAR; // interrupt vectors are far
    int size;
    if (g_target.win64) {
        Type* t = newType(TY_PTR, 8, 8);
        t->base = base; t->pm = pm; t->isUnsigned = true;
        return t;
    }
    if (pm == PM_FAR || pm == PM_HUGE) size = 4;
    else if (pm == PM_NEAR) size = 2;
    else size = (base->kind == TY_FUNC ? g_model.farCode : g_model.farData) ? 4 : 2;
    Type* t = newType(TY_PTR, size, 2);
    t->base = base;
    t->pm = pm == PM_DEFAULT ? PM_DEFAULT : pm;
    t->isUnsigned = true;
    return t;
}

Type* arrayOf(Type* base, int len) {
    Type* t = newType(TY_ARRAY, len < 0 ? 0 : base->size * len, base->align);
    t->base = base;
    t->arrayLen = len;
    return t;
}

Type* funcType(Type* ret) {
    Type* t = newType(TY_FUNC, 1, 1);
    t->base = ret;
    t->isFarFunc = g_model.farCode;
    return t;
}

Type* enumType() { return newType(TY_ENUM, g_target.intSize, g_target.intSize); }

Type* structType() {
    Type* t = newType(TY_STRUCT, 0, 1);
    return t;
}

ValClass valClass(Type* t) {
    switch (t->kind) {
    case TY_VOID: return VC_VOID;
    case TY_CHAR: case TY_SHORT: case TY_INT: case TY_ENUM: return VC_W;
    case TY_LONG: return VC_DW;
    case TY_LLONG: return VC_QW;
    case TY_PTR: return t->size == 4 ? VC_DW : VC_W;
    case TY_FLOAT: case TY_DOUBLE: case TY_LDOUBLE: return VC_F;
    case TY_STRUCT: case TY_UNION: return VC_AGG;
    case TY_ARRAY: case TY_FUNC: return VC_W; // decays to address
    }
    return VC_W;
}

bool isCompatible(Type* a, Type* b) {
    if (a == b) return true;
    if (a->kind != b->kind) {
        if ((a->kind == TY_ENUM && b->kind == TY_INT) || (a->kind == TY_INT && b->kind == TY_ENUM)) return true;
        return false;
    }
    switch (a->kind) {
    case TY_CHAR: case TY_SHORT: case TY_INT: case TY_LONG: case TY_LLONG:
        return a->isUnsigned == b->isUnsigned;
    case TY_FLOAT: case TY_DOUBLE: case TY_LDOUBLE: case TY_VOID: return true;
    case TY_PTR:
        if (a->size != b->size) return false;
        return isCompatible(a->base, b->base);
    case TY_ARRAY:
        return isCompatible(a->base, b->base) && (a->arrayLen < 0 || b->arrayLen < 0 || a->arrayLen == b->arrayLen);
    case TY_FUNC:
        if (!isCompatible(a->base, b->base)) return false;
        if (!a->hasProto || !b->hasProto) return true;
        if (a->params.size() != b->params.size() || a->variadic != b->variadic) return false;
        for (size_t i = 0; i < a->params.size(); i++) if (!isCompatible(a->params[i], b->params[i])) return false;
        return true;
    case TY_STRUCT: case TY_UNION: case TY_ENUM:
        return false;
    }
    return false;
}

std::string typeName(Type* t) {
    switch (t->kind) {
    case TY_VOID: return "void";
    case TY_CHAR: return t->isUnsigned ? "unsigned char" : "char";
    case TY_SHORT: return t->isUnsigned ? "unsigned short" : "short";
    case TY_INT: return t->isUnsigned ? "unsigned int" : "int";
    case TY_LONG: return t->isUnsigned ? "unsigned long" : "long";
    case TY_LLONG: return t->isUnsigned ? "unsigned long long" : "long long";
    case TY_FLOAT: return "float";
    case TY_DOUBLE: return "double";
    case TY_LDOUBLE: return "long double";
    case TY_ENUM: return "enum " + t->tag;
    case TY_PTR: return typeName(t->base) + (t->pm == PM_HUGE ? " huge *" : t->size == 4 ? " far *" : " *");
    case TY_ARRAY: return typeName(t->base) + "[]";
    case TY_FUNC: return typeName(t->base) + " ()";
    case TY_STRUCT: return "struct " + t->tag;
    case TY_UNION: return "union " + t->tag;
    }
    return "?";
}
