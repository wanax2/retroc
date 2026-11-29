// parse.cpp - recursive-descent parser and type checker for Turbo C (C89 + Borland extensions)
#include "ast.h"
#include "cxx_tmpl.h"
#include <cmath>
#include <algorithm>
#include <functional>

namespace {

struct Scope {
    std::map<std::string, VarScope> vars;
    std::map<std::string, Type*> tags;
    ClassInfo* cls = nullptr;      // C++: class scope (class bodies, member function bodies) or namespace
    std::vector<ClassInfo*> usings;   // C++: namespaces made visible by "using namespace"
};

struct VarAttr {
    bool isTypedef = false, isStatic = false, isExtern = false, isInline = false, isRegister = false;
    PtrMod ptrMod = PM_DEFAULT;     // modifier seen in declspec (applies to first '*')
    CallConv cc = CALL_CDECL;
    bool ccSet = false;
    bool isInterrupt = false;
    bool farFunc = false;
    bool nearFunc = false;
    // C++
    bool isVirtual = false, isFriend = false, isConst = false, noType = false, isExplicit = false, externC = false;
};

class Parser {
public:
    std::vector<Token>& tk;
    size_t pos = 0;
    Program* prog;
    std::vector<Scope> scopes;
    Obj* curFn = nullptr;
    std::vector<Obj*>* curLocals = nullptr;
    std::vector<Node*> gotos, labels;
    int brkLabel = 0, contLabel = 0;
    Node* curSwitch = nullptr;
    int labelCounter = 0;
    int uniqueId = 0;
    std::string modName;

    Parser(std::vector<Token>& t, Program* p) : tk(t), prog(p) {}

    // ---------------------------------------------------------- token helpers
    Token& cur() { return tk[pos]; }
    Token& peekTok(int n = 1) { return tk[std::min(pos + n, tk.size() - 1)]; }
    bool is(const char* s) { return (tk[pos].kind == TK_PUNCT || tk[pos].kind == TK_IDENT) && tk[pos].text == s; }
    bool isAt(size_t p, const char* s) { return p < tk.size() && (tk[p].kind == TK_PUNCT || tk[p].kind == TK_IDENT) && tk[p].text == s; }
    bool consume(const char* s) { if (is(s)) { pos++; return true; } return false; }
    void skip(const char* s) {
        if (!consume(s)) {
            Token& t = cur();
            if (t.kind == TK_EOF) errorAt(t.loc, "Unexpected end of file, '%s' expected", s);
            if (!strcmp(s, ";")) errorAt(prevLoc(), "Statement missing ;");
            errorAt(t.loc, "'%s' expected", s);
        }
    }
    SrcLoc prevLoc() { return pos > 0 ? tk[pos - 1].loc : tk[pos].loc; }
    [[noreturn]] void err(const char* fmt, ...) {
        va_list ap; va_start(ap, fmt);
        std::string m = vstrfmt(fmt, ap);
        va_end(ap);
        errorAt(cur().loc, "%s", m.c_str());
    }
    std::string getIdent() {
        if (cur().kind != TK_IDENT) err("Identifier expected");
        return tk[pos++].text;
    }

    // ---------------------------------------------------------- scopes
    void enterScope() { scopes.emplace_back(); }
    void leaveScope() { scopes.pop_back(); }
    VarScope* findVar(const std::string& name) {
        for (size_t i = scopes.size(); i-- > 0;) {
            auto it = scopes[i].vars.find(name);
            if (it != scopes[i].vars.end()) return &it->second;
            if (scopes[i].cls) { if (VarScope* r = classLookupName(scopes[i].cls, name)) return r; }
            for (ClassInfo* u : scopes[i].usings) if (VarScope* r = classLookupName(u, name)) return r;
        }
        return nullptr;
    }
    Type* findTag(const std::string& name) {
        for (size_t i = scopes.size(); i-- > 0;) {
            auto it = scopes[i].tags.find(name);
            if (it != scopes[i].tags.end()) return it->second;
        }
        return nullptr;
    }
    VarScope& pushScope(const std::string& name) { return scopes.back().vars[name]; }

    Type* findTypedef(const Token& t) {
        if (t.kind != TK_IDENT) return nullptr;
        VarScope* sc = findVar(t.text);
        if (sc && g_lang.cxx && (sc->var || sc->memberOf || sc->enumTy)) return nullptr;
        if (sc && sc->typeDef && sc->typeDef->cls && sc->typeDef->cls->isNamespace) return nullptr;
        return sc ? sc->typeDef : nullptr;
    }

    // ---------------------------------------------------------- node builders
    Node* newNode(NodeKind k, const SrcLoc& loc) { Node* n = new Node(); n->kind = k; n->loc = loc; return n; }
    Node* newBinary(NodeKind k, Node* l, Node* r, const SrcLoc& loc) { Node* n = newNode(k, loc); n->lhs = l; n->rhs = r; return n; }
    Node* newUnary(NodeKind k, Node* e, const SrcLoc& loc) { Node* n = newNode(k, loc); n->lhs = e; return n; }
    Node* newNum(long long v, const SrcLoc& loc, Type* ty = tyInt) { Node* n = newNode(ND_NUM, loc); n->val = v; n->ty = ty; return n; }
    Node* newVarNode(Obj* v, const SrcLoc& loc) { Node* n = newNode(ND_VAR, loc); n->var = v; v->isReferenced = true; return n; }
    Node* newCast(Node* e, Type* ty) {
        addType(e);
        Node* n = newNode(ND_CAST, e->loc);
        n->lhs = e;
        n->ty = ty;
        return n;
    }

    Obj* newLVar(const std::string& name, Type* ty) {
        Obj* v = new Obj();
        v->name = name; v->ty = ty; v->isLocal = true;
        if (!name.empty()) pushScope(name).var = v;
        curLocals->push_back(v);
        return v;
    }
    Obj* newGVar(const std::string& name, Type* ty) {
        Obj* v = new Obj();
        v->name = name; v->ty = ty;
        v->asmName = "_" + name;
        // global scope is scopes[0] (C++: the namespace being defined)
        declScope().vars[name].var = v;
        return v;
    }
    std::string newUniqueName() { return strfmt("@%s@%d", modName.c_str(), uniqueId++); }
    Obj* newAnonGVar(Type* ty) {
        Obj* v = new Obj();
        v->name = ""; v->asmName = newUniqueName(); v->ty = ty;
        v->isDefinition = true; v->isStatic = true;
        prog->globals.push_back(v);
        return v;
    }

    // ---------------------------------------------------------- type helpers
    static Type* intPromote(Type* t) {
        if (t->kind == TY_CHAR || t->kind == TY_ENUM) return tyInt;
        if (t->kind == TY_SHORT) return (t->isUnsigned && t->size == tyInt->size) ? tyUInt : tyInt;
        return t;
    }
    Type* commonType(Type* a, Type* b) {
        if (a->base && a->kind != TY_FUNC && !isArith(a)) return pointerTo(a->base, a->kind == TY_PTR ? a->pm : PM_DEFAULT);
        if (a->kind == TY_FUNC) return pointerTo(a);
        if (b->kind == TY_FUNC) return pointerTo(b);
        if (a->kind == TY_LDOUBLE || b->kind == TY_LDOUBLE) return tyLDouble;
        if (a->kind == TY_DOUBLE || b->kind == TY_DOUBLE) return tyDouble;
        if (a->kind == TY_FLOAT || b->kind == TY_FLOAT) return (a->kind == TY_FLOAT && b->kind == TY_FLOAT) ? tyFloat : tyDouble;
        a = intPromote(a); b = intPromote(b);
        if (a->size != b->size) return a->size > b->size ? a : b;
        if (b->isUnsigned) return b;
        return a;
    }
    void usualArith(Node*& l, Node*& r) {
        Type* t = commonType(l->ty, r->ty);
        l = newCast(l, t);
        r = newCast(r, t);
    }

    void addType(Node* n) {
        if (!n) return;
        bool had = n->ty != nullptr;
        addType(n->lhs); addType(n->rhs); addType(n->cond); addType(n->then); addType(n->els);
        addType(n->init); addType(n->inc); addType(n->fn);
        for (Node* b : n->body) addType(b);
        for (Node* a : n->args) addType(a);
        if (had) return;
        switch (n->kind) {
        case ND_NUM: n->ty = tyInt; return;
        case ND_FNUM: n->ty = tyDouble; return;
        case ND_ADD: case ND_SUB: case ND_MUL: case ND_DIV: case ND_MOD:
        case ND_BITAND: case ND_BITOR: case ND_BITXOR:
            usualArith(n->lhs, n->rhs);
            n->ty = n->lhs->ty;
            return;
        case ND_NEG: {
            Type* t = commonType(tyInt, n->lhs->ty);
            n->lhs = newCast(n->lhs, t);
            n->ty = t;
            return;
        }
        case ND_ASSIGN:
            if (n->lhs->ty->kind == TY_ARRAY) errorAt(n->loc, "Lvalue required");
            if (n->lhs->ty->kind != TY_STRUCT && n->lhs->ty->kind != TY_UNION) n->rhs = newCast(n->rhs, n->lhs->ty);
            n->ty = n->lhs->ty;
            return;
        case ND_EQ: case ND_NE: case ND_LT: case ND_LE:
            if (isPtrLike(n->lhs->ty) || isPtrLike(n->rhs->ty) || n->lhs->ty->kind == TY_FUNC || n->rhs->ty->kind == TY_FUNC) {
                // pointer comparison: compare at the wider pointer size
                Type* lt = n->lhs->ty, *rt = n->rhs->ty;
                Type* t;
                bool lfar = (isPtr(lt) && lt->size == 4) || (isInteger(lt) && lt->size == 4) || (lt->kind == TY_ARRAY && (isFarLvalue(n->lhs) || g_model.farData));
                bool rfar = (isPtr(rt) && rt->size == 4) || (isInteger(rt) && rt->size == 4) || (rt->kind == TY_ARRAY && (isFarLvalue(n->rhs) || g_model.farData));
                if (g_target.win64) t = tyULLong;
                else if (lfar || rfar) t = tyULong; else t = tyUInt;
                n->lhs = newCast(n->lhs, t);
                n->rhs = newCast(n->rhs, t);
            } else usualArith(n->lhs, n->rhs);
            n->ty = tyInt;
            return;
        case ND_FUNCALL: if (!n->ty) n->ty = tyInt; return;
        case ND_NOT: case ND_LOGOR: case ND_LOGAND: n->ty = tyInt; return;
        case ND_BITNOT: case ND_SHL: case ND_SHR:
            n->lhs = newCast(n->lhs, intPromote(n->lhs->ty));
            if (n->rhs) n->rhs = newCast(n->rhs, tyInt);
            n->ty = n->lhs->ty;
            return;
        case ND_VAR: n->ty = n->var->ty; return;
        case ND_COND:
            if (n->then->ty->kind == TY_VOID || n->els->ty->kind == TY_VOID) n->ty = tyVoid;
            else if (isAgg(n->then->ty)) n->ty = n->then->ty;
            else if (isPtrLike(n->then->ty) || n->then->ty->kind == TY_FUNC) {
                n->ty = commonType(n->then->ty, n->els->ty);
                n->then = newCast(n->then, n->ty); n->els = newCast(n->els, n->ty);
            } else if (isPtrLike(n->els->ty) || n->els->ty->kind == TY_FUNC) {
                n->ty = commonType(n->els->ty, n->then->ty);
                n->then = newCast(n->then, n->ty); n->els = newCast(n->els, n->ty);
            } else {
                usualArith(n->then, n->els);
                n->ty = n->then->ty;
            }
            return;
        case ND_COMMA: n->ty = n->rhs->ty; return;
        case ND_MEMBER: n->ty = n->member->ty; return;
        case ND_ADDR: {
            Type* t = n->lhs->ty;
            PtrMod pm = isHugeLvalue(n->lhs) ? PM_HUGE : isFarLvalue(n->lhs) ? PM_FAR : PM_DEFAULT;
            if (t->kind == TY_ARRAY) n->ty = pointerTo(t->base, pm);
            else n->ty = pointerTo(t, pm);
            return;
        }
        case ND_DEREF:
            if (n->lhs->ty->kind == TY_FUNC) { n->ty = n->lhs->ty; return; } // *func == func
            if (!n->lhs->ty->base || n->lhs->ty->kind == TY_FUNC) errorAt(n->loc, "Invalid indirection");
            if (n->lhs->ty->base->kind == TY_VOID) errorAt(n->loc, "Not an allowed type");
            n->ty = n->lhs->ty->base;
            return;
        case ND_STMT_EXPR:
            n->ty = n->body.empty() ? tyVoid : (n->body.back()->kind == ND_EXPR_STMT ? n->body.back()->lhs->ty : tyVoid);
            return;
        case ND_PSEUDOREG: return;
        case ND_MEMZERO: case ND_NULL_EXPR: n->ty = tyVoid; return;
        default: return;
        }
    }

    bool isHugeLvalue(Node* n) {
        switch (n->kind) {
        case ND_DEREF: return isHugePtr(n->lhs->ty);
        case ND_MEMBER: return isHugeLvalue(n->lhs);
        case ND_COMMA: return isHugeLvalue(n->rhs);
        default: return false;
        }
    }

    // Is this lvalue reached through a far pointer?
    bool isFarLvalue(Node* n) {
        switch (n->kind) {
        case ND_DEREF: return isFarPtr(n->lhs->ty);
        case ND_MEMBER: return isFarLvalue(n->lhs);
        case ND_COMMA: return isFarLvalue(n->rhs);
        default: return false;
        }
    }

    // ---------------------------------------------------------- declarations
    bool isTypename(const Token& t) {
        static const std::set<std::string> kw = {
            "void", "char", "short", "int", "long", "float", "double", "signed", "unsigned",
            "struct", "union", "enum", "typedef", "static", "extern", "auto", "register",
            "const", "volatile", "near", "far", "huge", "cdecl", "pascal", "interrupt",
            "_near", "_far", "_huge", "_cdecl", "_pascal", "__near", "__far", "__huge", "__cdecl", "__pascal",
            "_interrupt", "__interrupt", "_cs", "_ds", "_es", "_ss", "_seg", "__cs", "__ds", "__es", "__ss", "__seg",
            "_loadds", "__loadds", "_saveregs", "__saveregs", "_export", "__export", "inline", "__inline", "_fastcall", "__fastcall",
            "signed", "__signed__", "__const", "__volatile", "_Bool", "__int64", "_int64", "__declspec", "__stdcall", "_stdcall", "__export"};
        if (t.kind != TK_IDENT) return false;
        if (kw.count(t.text)) return true;
        if (g_lang.cxx) {
            static const std::set<std::string> ckw = {"class", "virtual"};
            static const std::set<std::string> ckw5 = {"explicit", "mutable", "bool", "typename"};
            if (ckw.count(t.text) || (g_lang.bc5 && ckw5.count(t.text))) return true;
            if (isTemplateName(t.text)) return true;
            if (isNamespaceName(t.text)) {
                size_t idx = &t - &tk[0];
                if (idx < tk.size() && isAt(idx + 1, "::")) {
                    size_t save = pos;
                    pos = idx;
                    Type* q = tryQualifiedType();
                    pos = save;
                    return q != nullptr;
                }
            }
        }
        return findTypedef(t) != nullptr;
    }

    static bool isModifierKw(const std::string& s) {
        static const std::set<std::string> m = {
            "near", "far", "huge", "cdecl", "pascal", "interrupt", "_near", "_far", "_huge", "_cdecl", "_pascal",
            "__near", "__far", "__huge", "__cdecl", "__pascal", "_interrupt", "__interrupt", "_fastcall", "__fastcall",
            "_loadds", "__loadds", "_saveregs", "__saveregs", "_export", "__export"};
        return m.count(s) > 0;
    }

    // Parse a TC modifier keyword; returns true if consumed
    bool parseModifier(VarAttr* attr, PtrMod* pm) {
        const std::string& s = cur().text;
        if (cur().kind != TK_IDENT) return false;
        if (s == "near" || s == "_near" || s == "__near" || s == "_cs" || s == "_ds" || s == "_es" || s == "_ss" ||
            s == "__cs" || s == "__ds" || s == "__es" || s == "__ss" || s == "_seg" || s == "__seg") { if (pm) *pm = PM_NEAR; pos++; return true; }
        if (s == "far" || s == "_far" || s == "__far") { if (pm) *pm = PM_FAR; pos++; return true; }
        if (s == "huge" || s == "_huge" || s == "__huge") { if (pm) *pm = PM_HUGE; pos++; return true; }
        if (s == "cdecl" || s == "_cdecl" || s == "__cdecl") { if (attr) { attr->cc = CALL_CDECL; attr->ccSet = true; } pos++; return true; }
        if (s == "pascal" || s == "_pascal" || s == "__pascal") { if (attr) { attr->cc = CALL_PASCAL; attr->ccSet = true; } pos++; return true; }
        if (s == "_fastcall" || s == "__fastcall" || s == "__stdcall" || s == "_stdcall") { pos++; return true; }
        if (s == "__declspec") {
            pos++;
            if (consume("(")) { int depth = 1; while (depth && cur().kind != TK_EOF) { if (is("(")) depth++; else if (is(")")) depth--; pos++; } }
            return true;
        }
        if (s == "interrupt" || s == "_interrupt" || s == "__interrupt") { if (attr) attr->isInterrupt = true; pos++; return true; }
        if (s == "_loadds" || s == "__loadds" || s == "_saveregs" || s == "__saveregs" || s == "_export" || s == "__export") { pos++; return true; }
        if (s == "const" || s == "volatile" || s == "__const" || s == "__volatile") { pos++; return true; }
        return false;
    }

    Type* declspec(VarAttr* attr) {
        enum { VOID = 1 << 0, CHAR = 1 << 2, SHORT = 1 << 4, INT = 1 << 6, LONG = 1 << 8, FLOAT = 1 << 10,
               DOUBLE = 1 << 12, OTHER = 1 << 14, SIGNED = 1 << 16, UNSIGNED = 1 << 17 };
        Type* ty = tyInt;
        int counter = 0;
        bool sawAny = false;
        while (isTypename(cur())) {
            sawAny = true;
            const std::string& s = cur().text;
            if (g_lang.cxx && (s == "virtual" || s == "explicit" || s == "mutable" || s == "typename")) {
                if (attr && s == "virtual") attr->isVirtual = true;
                if (attr && s == "explicit") attr->isExplicit = true;
                pos++;
                continue;
            }
            if (g_lang.cxx && s == "extern" && pos + 1 < tk.size() && tk[pos + 1].kind == TK_STR) {
                // extern "C" declaration
                pos += 2;
                if (attr) { attr->externC = true; attr->isExtern = true; }
                continue;
            }
            if (s == "typedef" || s == "static" || s == "extern" || s == "auto" || s == "register" || s == "inline" || s == "__inline") {
                if (!attr) err("Storage class is not allowed here");
                if (s == "typedef") attr->isTypedef = true;
                else if (s == "static") attr->isStatic = true;
                else if (s == "extern") attr->isExtern = true;
                else if (s == "register") attr->isRegister = true;
                else if (s == "inline" || s == "__inline") attr->isInline = true;
                pos++;
                continue;
            }
            PtrMod pm = PM_DEFAULT;
            VarAttr dummy;
            if (g_lang.cxx && (s == "const" || s == "__const") && attr) attr->isConst = true;
            if (parseModifier(attr ? attr : &dummy, &pm)) {
                if (pm != PM_DEFAULT && attr) attr->ptrMod = pm;
                continue;
            }
            Type* td = findTypedef(cur());
            if (g_lang.cxx) {
                // qualified type names (A::B), constructors (A::A, or A( inside class A), templates (T<...>)
                if ((td || isNamespaceName(s)) && isAt(pos + 1, "::")) {
                    Type* qt = tryQualifiedType();
                    if (!qt) { if (!counter && attr) attr->noType = true; break; }
                    if (counter) { break; }
                    ty = qt; counter += OTHER;
                    continue;
                }
                if (td && td->cls && !counter && isAt(pos + 1, "(") && curClass() && td->cls == curClass()) {
                    if (attr) attr->noType = true;
                    break;
                }
                if (!td && isTemplateName(s)) {
                    if (counter) break;
                    ty = templateIdType();
                    counter += OTHER;
                    continue;
                }
                if (s == "class") {
                    if (counter) break;
                    pos++;
                    ty = classSpecifier(TY_STRUCT, true);
                    counter += OTHER;
                    continue;
                }
                if (s == "bool") {
                    pos++;
                    if (counter) err("Too many types in declaration");
                    ty = tyBool; counter += OTHER;
                    continue;
                }
            }
            if (s == "struct" || s == "union" || s == "enum" || td) {
                if (counter) break;
                if (s == "struct") { pos++; ty = g_lang.cxx ? classSpecifier(TY_STRUCT, false) : structUnionDecl(TY_STRUCT); }
                else if (s == "union") { pos++; ty = g_lang.cxx ? classSpecifier(TY_UNION, false) : structUnionDecl(TY_UNION); }
                else if (s == "enum") { pos++; ty = enumSpecifier(); }
                else { ty = td; pos++; }
                counter += OTHER;
                continue;
            }
            if (s == "void") counter += VOID;
            else if (s == "_Bool") counter += CHAR;
            else if (s == "char") counter += CHAR;
            else if (s == "short") counter += SHORT;
            else if (s == "int") counter += INT;
            else if (s == "long") counter += LONG;
            else if (s == "__int64" || s == "_int64") counter += LONG + LONG;
            else if (s == "float") counter += FLOAT;
            else if (s == "double") counter += DOUBLE;
            else if (s == "signed" || s == "__signed__") counter |= SIGNED;
            else if (s == "unsigned") counter |= UNSIGNED;
            else err("Unexpected '%s'", s.c_str());
            pos++;
            switch (counter) {
            case VOID: ty = tyVoid; break;
            case CHAR: ty = tyChar; break;
            case SIGNED + CHAR: ty = tySChar; break;
            case UNSIGNED + CHAR: ty = tyUChar; break;
            case SHORT: case SHORT + INT: case SIGNED + SHORT: case SIGNED + SHORT + INT: ty = tyShort; break;
            case UNSIGNED + SHORT: case UNSIGNED + SHORT + INT: ty = tyUShort; break;
            case INT: case SIGNED: case SIGNED + INT: ty = tyInt; break;
            case UNSIGNED: case UNSIGNED + INT: ty = tyUInt; break;
            case LONG: case LONG + INT: case SIGNED + LONG: case SIGNED + LONG + INT: ty = tyLong; break;
            case LONG + LONG: case LONG + LONG + INT: case SIGNED + LONG + LONG: case SIGNED + LONG + LONG + INT: ty = tyLLong; break;
            case UNSIGNED + LONG: case UNSIGNED + LONG + INT: ty = tyULong; break;
            case UNSIGNED + LONG + LONG: case UNSIGNED + LONG + LONG + INT: ty = tyULLong; break;
            case FLOAT: ty = tyFloat; break;
            case DOUBLE: ty = tyDouble; break;
            case LONG + DOUBLE: ty = tyLDouble; break;
            case LONG + FLOAT: ty = tyDouble; break;
            default: errorAt(prevLoc(), "Too many types in declaration");
            }
        }
        (void)sawAny;
        if (g_lang.cxx && attr && attr->isConst && !isAgg(ty) && !ty->isConst && ty->kind != TY_VOID) {
            ty = copyType(ty);
            ty->isConst = true;
        }
        return ty;
    }

    Type* funcParams(Type* ty, VarAttr* attr) {
        Type* fn = funcType(ty);
        fn->isFarFunc = g_model.farCode;
        if (attr) {
            fn->cc = attr->cc; fn->isInterrupt = attr->isInterrupt;
            if (attr->farFunc) fn->isFarFunc = true;
            if (attr->nearFunc) fn->isFarFunc = false;
        }
        if (g_lang.cxx) return cxxFuncParams(fn);
        if (consume(")")) { fn->hasProto = false; return fn; }
        if (is("void") && isAt(pos + 1, ")")) { pos += 2; fn->hasProto = true; return fn; }
        // K&R identifier list?
        if (cur().kind == TK_IDENT && !isTypename(cur()) && (isAt(pos + 1, ",") || isAt(pos + 1, ")"))) {
            for (;;) {
                fn->paramNames.push_back(getIdent());
                if (consume(")")) break;
                skip(",");
            }
            fn->hasProto = false;
            return fn;
        }
        fn->hasProto = true;
        for (;;) {
            if (consume("...")) { fn->variadic = true; skip(")"); break; }
            VarAttr pattr;
            Type* bt = declspec(&pattr);
            std::string name;
            Type* pt = declarator(bt, &name, &pattr);
            if (pt->kind == TY_ARRAY) pt = pointerTo(pt->base);
            else if (pt->kind == TY_FUNC) pt = pointerTo(pt);
            if (pt->kind == TY_VOID) err("Parameter cannot be void");
            fn->params.push_back(pt);
            fn->paramNames.push_back(name);
            if (consume(")")) break;
            skip(",");
        }
        return fn;
    }

    Type* arrayDims(Type* ty, VarAttr* attr) {
        if (consume("]")) {
            ty = typeSuffix(ty, attr);
            return arrayOf(ty, -1);
        }
        long long n = constExpr();
        if (n < 0) err("Invalid array size");
        skip("]");
        ty = typeSuffix(ty, attr);
        if (ty->kind == TY_ARRAY && ty->arrayLen < 0) err("Size of the type is unknown or zero");
        Type* a = arrayOf(ty, (int)n);
        if (!g_target.win64 && (long long)ty->size * n > 0xFFFF) err("Array size too large");
        if ((long long)ty->size * n > 0x7FFFFFFF) err("Array size too large");
        return a;
    }

    Type* typeSuffix(Type* ty, VarAttr* attr) {
        if (is("(")) {
            if (g_lang.cxx && allowCtorInit && !looksLikeParams(pos + 1)) return ty;
            pos++;
            bool save = allowCtorInit;
            allowCtorInit = false;
            Type* r = funcParams(ty, attr);
            allowCtorInit = save;
            return r;
        }
        if (consume("[")) return arrayDims(ty, attr);
        return ty;
    }
    // after "(": a parameter list rather than constructor arguments?
    bool looksLikeParams(size_t p) {
        if (isAt(p, ")") || isAt(p, "...")) return true;
        size_t save = pos;
        pos = p;
        bool r = isTypeStart() && !(cur().kind == TK_IDENT && isAt(pos + 1, "(") && findTypedef(cur()) && findTypedef(cur())->cls);
        if (r && cur().kind == TK_IDENT && isAt(pos + 1, "::")) { Type* t = tryQualifiedType(); r = t != nullptr; }
        pos = save;
        return r;
    }

    Type* pointers(Type* ty, VarAttr* attr, PtrMod declspecMod) {
        for (;;) {
            PtrMod pm = PM_DEFAULT;
            size_t save = pos;
            while (parseModifier(attr, &pm)) {}
            if (consume("*")) {
                if (pm == PM_DEFAULT) pm = declspecMod;
                declspecMod = PM_DEFAULT;
                ty = pointerTo(ty, pm);
                while (parseModifier(attr, nullptr)) {}
                continue;
            }
            if (g_lang.cxx && consume("&")) {
                if (pm == PM_DEFAULT) pm = declspecMod;
                declspecMod = PM_DEFAULT;
                ty = copyType(pointerTo(ty, pm));
                ty->isRef = true;
                while (parseModifier(attr, nullptr)) {}
                continue;
            }
            if (g_lang.cxx && isPtrToMemberStart()) {
                ty = ptrToMemberDecl(ty);
                continue;
            }
            // modifier not followed by '*' (e.g. "void far f()" or "int near g()")
            if (pm == PM_DEFAULT) pm = declspecMod;
            if (attr && pm != PM_DEFAULT) {
                if (pm == PM_FAR || pm == PM_HUGE) { attr->farFunc = true; attr->nearFunc = false; }
                else if (pm == PM_NEAR) { attr->nearFunc = true; attr->farFunc = false; }
            }
            (void)save;
            break;
        }
        return ty;
    }

    // declarator: returns final type, sets *name (may be empty for abstract declarators)
    Type* declarator(Type* ty, std::string* name, VarAttr* attr, SrcLoc* nameLoc = nullptr) {
        PtrMod dm = attr ? attr->ptrMod : PM_DEFAULT;
        VarAttr local;
        if (!attr) attr = &local;
        ty = pointers(ty, attr, dm);
        if (is("(") && !isAt(pos + 1, ")") &&
            (!isTypename(peekTok()) || isModifierKw(peekTok().text) ||
             (g_lang.cxx && isAt(pos + 2, "::") && [&] { size_t sv = pos; pos++; bool r = isPtrToMemberStart(); pos = sv; return r; }()))) {
            // nested declarator: parse it once to skip, apply suffix, then reparse
            size_t start = ++pos;
            std::string dummy;
            VarAttr inner;
            declarator(tyInt, &dummy, &inner);
            skip(")");
            ty = typeSuffix(ty, attr);
            size_t end = pos;
            pos = start;
            VarAttr inner2 = *attr;
            inner2.ptrMod = PM_DEFAULT;
            if (ty->kind == TY_FUNC) {
                // "void interrupt (*getvect(int))()": modifiers from the declaration specifiers
                // belong to the innermost function type (built by typeSuffix above), not to the
                // function or pointer being declared
                inner2.isInterrupt = false;
                inner2.ccSet = false;
                inner2.cc = CALL_CDECL;
                attr->isInterrupt = false;
                attr->ccSet = false;
            }
            Type* r = declarator(ty, name, &inner2, nameLoc);
            if (inner2.ccSet) { attr->cc = inner2.cc; attr->ccSet = true; if (r->kind == TY_PTR && r->base->kind == TY_FUNC) r->base->cc = inner2.cc; }
            if (inner2.isInterrupt) { attr->isInterrupt = true; if (r->kind == TY_PTR && r->base->kind == TY_FUNC) { r->base->isInterrupt = true; } }
            skip(")");
            pos = end;
            return r;
        }
        if (g_lang.cxx) {
            if (cxxDeclaratorName(name, attr, nameLoc)) {
                // A::f(...): the parameter list sees the names of class A
                ClassInfo* q = declQual;
                std::vector<ClassInfo*> chain;
                for (ClassInfo* c = q; c; c = c->outer) chain.insert(chain.begin(), c);
                for (ClassInfo* c : chain) { enterScope(); scopes.back().cls = c; }
                Type* r = typeSuffix(ty, attr);
                for (size_t i = 0; i < chain.size(); i++) leaveScope();
                declQual = q;
                return r;
            }
        } else if (cur().kind == TK_IDENT && !isTypename(cur())) {
            if (nameLoc) *nameLoc = cur().loc;
            *name = tk[pos++].text;
        }
        return typeSuffix(ty, attr);
    }

    // C++ declarator-id: qualified names, ~X, operator names; sets declQual
    bool cxxDeclaratorName(std::string* name, VarAttr* attr, SrcLoc* nameLoc) {
        size_t save = pos;
        if (nameLoc) *nameLoc = cur().loc;
        bool global = false;
        ClassInfo* q = nullptr;
        if ((cur().kind == TK_IDENT && (isAt(pos + 1, "::") || (isAt(pos + 1, "<") && isTemplateName(cur().text)))) || is("::"))
            q = parseNestedNameSpecifier(&global);
        if (is("operator")) {
            *name = parseOperatorName();
            declQual = q;
            return true;
        }
        if (is("~") && peekTok().kind == TK_IDENT) {
            pos++;
            *name = "~" + getIdent();
            declQual = q;
            return true;
        }
        // after a complete declaration specifier any identifier is the declarator name (struct fcb *fcb)
        if (cur().kind == TK_IDENT && !isModifierKw(cur().text) && cur().text != "const" && cur().text != "volatile") {
            *name = tk[pos++].text;
            declQual = q;
            return true;
        }
        if (q) err("Declaration syntax error");
        pos = save;
        return false;
    }

    Type* abstractDeclarator(Type* ty) {
        std::string name;
        VarAttr a;
        return declarator(ty, &name, &a);
    }

    Type* typeName_() {
        VarAttr a;
        Type* t = declspec(&a);
        std::string name;
        return declarator(t, &name, &a);
    }

    Type* enumSpecifier() {
        Type* ty = enumType();
        std::string tag;
        if (cur().kind == TK_IDENT) {
            tag = getIdent();
            ty->tag = tag;
        }
        if (!tag.empty() && !is("{")) {
            Type* t = findTag(tag);
            if (t) { if (t->kind != TY_ENUM) err("Not an enum tag: '%s'", tag.c_str()); return t; }
            scopes.back().tags[tag] = ty;
            if (g_lang.cxx && !scopes.back().vars[tag].var) scopes.back().vars[tag].typeDef = ty;
            return ty;
        }
        skip("{");
        long long val = 0;
        bool first = true;
        while (!consume("}")) {
            if (!first) { skip(","); if (consume("}")) break; }
            first = false;
            std::string nm = getIdent();
            if (consume("=")) val = constExpr();
            VarScope& sc = pushScope(nm);
            sc.enumTy = ty; sc.enumVal = val++;
        }
        if (!tag.empty()) scopes.back().tags[tag] = ty;
        if (g_lang.cxx && !tag.empty() && !scopes.back().vars[tag].var) scopes.back().vars[tag].typeDef = ty;
        return ty;
    }

    // #pragma startup / exit: functions run before main / at exit, by priority (64..255, default 100)
    struct PragmaFn { bool startup; std::string name; int prio; SrcLoc loc; };
    std::vector<PragmaFn> pragmaFns;
    bool pragmaStartup() {
        if (!is("__pragma_startup") && !is("__pragma_exit")) return false;
        PragmaFn p;
        p.startup = is("__pragma_startup");
        p.loc = cur().loc;
        pos++;
        skip("(");
        p.name = getIdent();
        skip(",");
        p.prio = (int)strtol(tk[pos++].text.c_str(), nullptr, 0);
        skip(")");
        pragmaFns.push_back(p);
        return true;
    }
    void finishStartupPragmas() {
        std::stable_sort(pragmaFns.begin(), pragmaFns.end(), [](const PragmaFn& a, const PragmaFn& b) { return a.prio < b.prio; });
        for (auto& p : pragmaFns) {
            auto it = scopes[0].vars.find(p.name);
            if (it == scopes[0].vars.end() || !it->second.var || !it->second.var->isFunction) errorAt(p.loc, "Undefined symbol '%s'", p.name.c_str());
            Obj* f = it->second.var;
            InitCtx ic = enterInit();
            if (p.startup) addInit(mkCall(f, {}, p.loc));
            else {
                // exit functions: registered like the destructors of static objects (highest priority first)
                Type* lt = dtorLinkType();
                Obj* link = new Obj();
                link->name = "";
                link->asmName = strfmt("@%s@$px%d", modName.c_str(), uniqueId++);
                link->ty = lt;
                link->isDefinition = true; link->isStatic = true; link->hasInit = true;
                link->initData.assign(lt->size, 0);
                addPtrReloc(link, lt->members[1].offset, f->asmName, lt->members[1].ty->size);
                prog->globals.push_back(link);
                Obj* reg = runtimeFn("__rcc_regdtor", tyVoid, {pointerTo(tyVoid)});
                addInit(mkCall(reg, {newCast(addrOf(newVarNode(link, p.loc)), pointerTo(tyVoid))}, p.loc));
            }
            leaveInit(ic);
        }
    }

    // __pragma_pack(n) | (push[, n]) | (pop) | ()
    bool pragmaPack() {
        if (!is("__pragma_pack")) return false;
        pos++;
        skip("(");
        if (consume(")")) { packStack.clear(); return true; }
        if (cur().kind == TK_IDENT && cur().text == "push") {
            pos++;
            int n = curPack();
            if (consume(",")) { if (cur().kind == TK_IDENT) { pos++; consume(","); } if (cur().kind == TK_NUM) n = (int)strtol(tk[pos++].text.c_str(), nullptr, 0); }
            packStack.push_back(n);
        } else if (cur().kind == TK_IDENT && cur().text == "pop") {
            pos++;
            while (!is(")") && cur().kind != TK_EOF) pos++;
            if (!packStack.empty()) packStack.pop_back();
        } else if (cur().kind == TK_NUM) {
            int n = (int)strtol(tk[pos++].text.c_str(), nullptr, 0);
            if (packStack.empty()) packStack.push_back(n); else packStack.back() = n;
        }
        while (!is(")") && cur().kind != TK_EOF) pos++;
        skip(")");
        return true;
    }

    void structMembers(Type* ty) {
        std::vector<Member> mem;
        while (!consume("}")) {
            if (pragmaPack()) continue;
            VarAttr attr;
            Type* bt = declspec(&attr);
            bool first = true;
            if ((bt->kind == TY_STRUCT || bt->kind == TY_UNION) && consume(";")) {
                // anonymous struct/union member
                Member m; m.ty = bt; m.loc = prevLoc();
                mem.push_back(m);
                continue;
            }
            while (!consume(";")) {
                if (!first) skip(",");
                first = false;
                Member m;
                m.loc = cur().loc;
                if (is(":")) { m.ty = bt; }
                else m.ty = declarator(bt, &m.name, &attr);
                if (consume(":")) {
                    m.bitWidth = (int)constExpr();
                    if (m.bitWidth < 0 || m.bitWidth > tyInt->size * 8) errorAt(m.loc, "Bit field too large");
                    if (!isInteger(m.ty)) errorAt(m.loc, "Bit fields must be signed or unsigned int");
                }
                mem.push_back(m);
            }
        }
        ty->members = mem;
    }

    int curPack() const { return packStack.empty() ? g_target.packing : packStack.back(); }
    std::vector<int> packStack;

    void layoutStruct(Type* ty) {
        // bit-field storage units are ints (16 or 32 bits)
        const int unitBits = tyInt->size * 8, unitBytes = tyInt->size;
        int pack = curPack();
        auto alignOf = [&](Type* t) { int a = t->align; return a < pack ? a : pack; };
        int off = 0, maxAlign = 1;
        int bitUnitOff = -1, bitPos = unitBits;
        if (ty->kind == TY_UNION) {
            int sz = 0;
            for (auto& m : ty->members) {
                m.offset = 0;
                if (m.bitWidth >= 0) { m.bitOffset = 0; sz = std::max(sz, unitBytes); maxAlign = std::max(maxAlign, std::min(unitBytes, pack)); continue; }
                if (m.ty->size == 0 && m.ty->kind != TY_ARRAY) errorAt(m.loc, "Size of '%s' is unknown or zero", m.name.c_str());
                sz = std::max(sz, m.ty->size);
                maxAlign = std::max(maxAlign, alignOf(m.ty));
            }
            if (sz % maxAlign) sz += maxAlign - sz % maxAlign;
            ty->size = sz; ty->align = maxAlign;
            return;
        }
        for (auto& m : ty->members) {
            if (m.bitWidth >= 0) {
                if (m.bitWidth == 0) { bitPos = unitBits; continue; }
                if (bitUnitOff < 0 || bitPos + m.bitWidth > unitBits) {
                    int al = std::min(unitBytes, pack);
                    if (off % al) off += al - off % al;
                    bitUnitOff = off; bitPos = 0; off += unitBytes;
                    maxAlign = std::max(maxAlign, al);
                }
                m.offset = bitUnitOff; m.bitOffset = bitPos;
                bitPos += m.bitWidth;
                continue;
            }
            bitUnitOff = -1;
            if (m.ty->size == 0 && !(m.ty->kind == TY_ARRAY && &m == &ty->members.back()))
                if (m.ty->kind != TY_ARRAY || m.ty->arrayLen != 0) errorAt(m.loc, "Size of '%s' is unknown or zero", m.name.c_str());
            int al = alignOf(m.ty);
            if (al > 1 && (off % al)) off += al - off % al;
            m.offset = off;
            off += m.ty->size;
            maxAlign = std::max(maxAlign, al);
        }
        if (off % maxAlign) off += maxAlign - off % maxAlign;
        ty->size = off; ty->align = maxAlign;
    }

    Type* structUnionDecl(TypeKind kind) {
        std::string tag;
        SrcLoc loc = cur().loc;
        if (cur().kind == TK_IDENT) tag = getIdent();
        if (!tag.empty() && !is("{")) {
            Type* t = findTag(tag);
            if (t) return t;
            Type* ty = structType();
            ty->kind = kind; ty->tag = tag; ty->loc = loc;
            scopes.back().tags[tag] = ty;
            return ty;
        }
        skip("{");
        Type* ty = nullptr;
        if (!tag.empty()) {
            auto it = scopes.back().tags.find(tag);
            if (it != scopes.back().tags.end() && !it->second->complete && it->second->kind == kind) ty = it->second;
        }
        if (!ty) { ty = structType(); ty->kind = kind; ty->tag = tag; ty->loc = loc; }
        if (!tag.empty()) scopes.back().tags[tag] = ty;
        structMembers(ty);
        layoutStruct(ty);
        ty->complete = true;
        return ty;
    }

    Member* findMember(Type* ty, const std::string& name, int* extraOff) {
        for (auto& m : ty->members) {
            if (m.name.empty() && isAgg(m.ty)) {
                int o = 0;
                Member* r = findMember(m.ty, name, &o);
                if (r) { *extraOff += m.offset + o; return r; }
                continue;
            }
            if (m.name == name) return &m;
        }
        return nullptr;
    }

    Node* structRef(Node* lhs, const SrcLoc& loc) {
        addType(lhs);
        if (!isAgg(lhs->ty)) errorAt(loc, "Structure required on left side of . or .*");
        if (!lhs->ty->complete) errorAt(loc, "Undefined structure '%s'", lhs->ty->tag.c_str());
        std::string name = getIdent();
        int extra = 0;
        Member* m = findMember(lhs->ty, name, &extra);
        if (!m) errorAt(loc, "'%s' is not a member of '%s'", name.c_str(), lhs->ty->tag.empty() ? "struct" : lhs->ty->tag.c_str());
        if (extra) {
            // anonymous member path: synthesize a member with adjusted offset
            Member* nm = new Member(*m);
            nm->offset += extra;
            m = nm;
        }
        Node* n = newUnary(ND_MEMBER, lhs, loc);
        n->member = m;
        return n;
    }

    // ---------------------------------------------------------- constant evaluation
    bool isConstExpr(Node* n) {
        addType(n);
        switch (n->kind) {
        case ND_ADD: case ND_SUB: case ND_MUL: case ND_DIV: case ND_BITAND: case ND_BITOR: case ND_BITXOR:
        case ND_SHL: case ND_SHR: case ND_EQ: case ND_NE: case ND_LT: case ND_LE: case ND_LOGAND: case ND_LOGOR: case ND_MOD:
            return isConstExpr(n->lhs) && isConstExpr(n->rhs);
        case ND_COND:
            if (!isConstExpr(n->cond)) return false;
            return isConstExpr(eval(n->cond) ? n->then : n->els);
        case ND_COMMA: return isConstExpr(n->rhs);
        case ND_NEG: case ND_NOT: case ND_BITNOT: return isConstExpr(n->lhs);
        case ND_CAST: return isConstExpr(n->lhs);
        case ND_NUM: case ND_FNUM: return true;
        default: return false;
        }
    }

    long long eval(Node* n) { std::string l; long long v = eval2(n, nullptr); (void)l; return v; }

    // label: symbol name for address constants
    long long eval2(Node* n, std::string* label) {
        addType(n);
        if (isFlonum(n->ty)) return (long long)evalDouble(n);
        long long v;
        switch (n->kind) {
        case ND_ADD: v = eval2(n->lhs, label) + eval(n->rhs); break;
        case ND_SUB: v = eval2(n->lhs, label) - eval(n->rhs); break;
        case ND_MUL: v = eval(n->lhs) * eval(n->rhs); break;
        case ND_DIV: {
            long long r = eval(n->rhs);
            if (r == 0) errorAt(n->loc, "Divide by zero");
            if (n->ty->isUnsigned) v = (long long)(truncU(eval(n->lhs), n->ty->size) / truncU(r, n->ty->size));
            else v = eval(n->lhs) / r;
            break;
        }
        case ND_MOD: {
            long long r = eval(n->rhs);
            if (r == 0) errorAt(n->loc, "Divide by zero");
            if (n->ty->isUnsigned) v = (long long)(truncU(eval(n->lhs), n->ty->size) % truncU(r, n->ty->size));
            else v = eval(n->lhs) % r;
            break;
        }
        case ND_NEG: v = -eval(n->lhs); break;
        case ND_BITAND: v = eval(n->lhs) & eval(n->rhs); break;
        case ND_BITOR: v = eval(n->lhs) | eval(n->rhs); break;
        case ND_BITXOR: v = eval(n->lhs) ^ eval(n->rhs); break;
        case ND_SHL: v = eval(n->lhs) << eval(n->rhs); break;
        case ND_SHR:
            if (n->ty->isUnsigned) v = (long long)(truncU(eval(n->lhs), n->ty->size) >> eval(n->rhs));
            else v = eval(n->lhs) >> eval(n->rhs);
            break;
        case ND_EQ: v = eval(n->lhs) == eval(n->rhs); break;
        case ND_NE: v = eval(n->lhs) != eval(n->rhs); break;
        case ND_LT:
            if (n->lhs->ty->isUnsigned) v = truncU(eval(n->lhs), n->lhs->ty->size) < truncU(eval(n->rhs), n->lhs->ty->size);
            else v = eval(n->lhs) < eval(n->rhs);
            break;
        case ND_LE:
            if (n->lhs->ty->isUnsigned) v = truncU(eval(n->lhs), n->lhs->ty->size) <= truncU(eval(n->rhs), n->lhs->ty->size);
            else v = eval(n->lhs) <= eval(n->rhs);
            break;
        case ND_COND: return eval(n->cond) ? eval2(n->then, label) : eval2(n->els, label);
        case ND_COMMA: return eval2(n->rhs, label);
        case ND_NOT: v = !eval(n->lhs); break;
        case ND_BITNOT: v = ~eval(n->lhs); break;
        case ND_LOGAND: v = eval(n->lhs) && eval(n->rhs); break;
        case ND_LOGOR: v = eval(n->lhs) || eval(n->rhs); break;
        case ND_CAST: {
            long long x = eval2(n->lhs, label);
            if (isInteger(n->ty) || isPtr(n->ty)) {
                if (label && !label->empty()) return x;
                return truncTo(x, n->ty);
            }
            return x;
        }
        case ND_ADDR: return evalRval(n->lhs, label);
        case ND_MEMBER:
            if (!label) errorAt(n->loc, "Constant expression required");
            if (n->ty->kind != TY_ARRAY) errorAt(n->loc, "Invalid initializer");
            return evalRval(n->lhs, label) + n->member->offset;
        case ND_VAR:
            if (!label) errorAt(n->loc, "Constant expression required");
            if (n->var->ty->kind != TY_ARRAY && n->var->ty->kind != TY_FUNC) errorAt(n->loc, "Constant expression required");
            if (n->var->isLocal) errorAt(n->loc, "Constant expression required");
            *label = n->var->asmName;
            return 0;
        case ND_NUM: return n->val;
        default: errorAt(n->loc, "Constant expression required");
        }
        return truncTo(v, n->ty);
    }

    static unsigned long long truncU(long long v, int size) {
        if (size == 1) return (uint8_t)v;
        if (size == 2) return (uint16_t)v;
        if (size == 4) return (uint32_t)v;
        return (unsigned long long)v;
    }
    static long long truncTo(long long v, Type* t) {
        if (!(isInteger(t) || isPtr(t))) return v;
        int sz = t->size;
        if (t->isUnsigned) return (long long)truncU(v, sz);
        if (sz == 1) return (int8_t)v;
        if (sz == 2) return (int16_t)v;
        if (sz == 4) return (int32_t)v;
        return v;
    }

    long long evalRval(Node* n, std::string* label) {
        switch (n->kind) {
        case ND_VAR:
            if (n->var->isLocal) errorAt(n->loc, "Constant expression required");
            *label = n->var->asmName;
            return 0;
        case ND_DEREF: return eval2(n->lhs, label);
        case ND_MEMBER: return evalRval(n->lhs, label) + n->member->offset;
        default: errorAt(n->loc, "Invalid initializer");
        }
    }

    double evalDouble(Node* n) {
        addType(n);
        if (isInteger(n->ty)) {
            if (n->ty->isUnsigned) return (double)truncU(eval(n), n->ty->size);
            return (double)eval(n);
        }
        switch (n->kind) {
        case ND_ADD: return evalDouble(n->lhs) + evalDouble(n->rhs);
        case ND_SUB: return evalDouble(n->lhs) - evalDouble(n->rhs);
        case ND_MUL: return evalDouble(n->lhs) * evalDouble(n->rhs);
        case ND_DIV: return evalDouble(n->lhs) / evalDouble(n->rhs);
        case ND_NEG: return -evalDouble(n->lhs);
        case ND_COND: return eval(n->cond) ? evalDouble(n->then) : evalDouble(n->els);
        case ND_COMMA: return evalDouble(n->rhs);
        case ND_CAST:
            if (isFlonum(n->lhs->ty)) {
                double d = evalDouble(n->lhs);
                if (n->ty->kind == TY_FLOAT) return (float)d;
                return d;
            }
            if (n->lhs->ty->isUnsigned) return (double)truncU(eval(n->lhs), n->lhs->ty->size);
            return (double)eval(n->lhs);
        case ND_FNUM: return n->fval;
        default: errorAt(n->loc, "Constant expression required");
        }
    }

    long long constExpr() { Node* n = conditional(); addType(n); return eval(n); }

    // ---------------------------------------------------------- initializers
    struct Init {
        Type* ty = nullptr;
        Node* expr = nullptr;
        std::vector<Init*> children;
        bool flexible = false;
    };

    Init* newInit(Type* ty, bool flexible) {
        Init* in = new Init();
        in->ty = ty;
        if (ty->kind == TY_ARRAY) {
            if (flexible && ty->arrayLen < 0) { in->flexible = true; return in; }
            for (int i = 0; i < ty->arrayLen; i++) in->children.push_back(newInit(ty->base, false));
        } else if (isAgg(ty)) {
            for (auto& m : ty->members) {
                bool last = &m == &ty->members.back();
                in->children.push_back(newInit(m.ty, flexible && last && ty->kind == TY_STRUCT));
            }
        }
        return in;
    }

    void skipExcessElement() {
        if (consume("{")) { skipExcessElement(); skip("}"); return; }
        assign();
    }

    int countArrayInitElements(Type* ty) {
        size_t save = pos;
        Init* dummy = newInit(ty->base, false);
        int i = 0;
        bool first = true;
        while (!is("}") && cur().kind != TK_EOF) {
            if (!first) { skip(","); if (is("}")) break; }
            first = false;
            initializer2(dummy);
            i++;
        }
        pos = save;
        return i;
    }

    bool isEndOfInit() { return is("}") || (is(",") && isAt(pos + 1, "}")); }
    bool consumeEnd() { if (consume("}")) return true; if (is(",") && isAt(pos + 1, "}")) { pos += 2; return true; } return false; }

    void stringInit(Init* in) {
        Token& t = cur();
        std::string s = stringLiteralBytes();
        (void)t;
        if (in->flexible) { *in = *newInit(arrayOf(in->ty->base, (int)s.size() + 1), false); }
        int len = in->ty->arrayLen;
        for (int i = 0; i < len && i <= (int)s.size(); i++) {
            in->children[i]->expr = newNum(i < (int)s.size() ? (signed char)s[i] : 0, cur().loc);
        }
    }

    void arrayInit1(Init* in) {
        skip("{");
        if (in->flexible) {
            int len = countArrayInitElements(in->ty);
            *in = *newInit(arrayOf(in->ty->base, len), false);
        }
        bool first = true;
        for (int i = 0; !consumeEnd(); i++) {
            if (!first) skip(",");
            first = false;
            if (i < in->ty->arrayLen) initializer2(in->children[i]);
            else skipExcessElement();
        }
    }
    void arrayInit2(Init* in) {
        if (in->flexible) {
            int len = countArrayInitElements(in->ty);
            *in = *newInit(arrayOf(in->ty->base, len), false);
        }
        for (int i = 0; i < in->ty->arrayLen && !isEndOfInit(); i++) {
            if (i > 0) skip(",");
            initializer2(in->children[i]);
        }
    }
    void structInit1(Init* in) {
        skip("{");
        size_t i = 0;
        bool first = true;
        while (!consumeEnd()) {
            if (!first) skip(",");
            first = false;
            if (i < in->children.size()) initializer2(in->children[i++]);
            else skipExcessElement();
        }
    }
    void structInit2(Init* in) {
        bool first = true;
        for (size_t i = 0; i < in->children.size() && !isEndOfInit(); i++) {
            if (!first) skip(",");
            first = false;
            initializer2(in->children[i]);
        }
    }
    void unionInit(Init* in) {
        if (in->children.empty()) err("Invalid union initializer");
        if (consume("{")) { initializer2(in->children[0]); consume(","); skip("}"); }
        else initializer2(in->children[0]);
    }

    void initializer2(Init* in) {
        if (in->ty->kind == TY_ARRAY && cur().kind == TK_STR && in->ty->base->kind == TY_CHAR) { stringInit(in); return; }
        if (in->ty->kind == TY_ARRAY && is("{") && isAt(pos + 1, "") ) {}
        if (in->ty->kind == TY_ARRAY) {
            if (is("{")) {
                // "{ "string" }" for char arrays
                if (in->ty->base->kind == TY_CHAR && peekTok().kind == TK_STR) {
                    pos++; stringInit(in); consume(","); skip("}"); return;
                }
                arrayInit1(in);
            } else arrayInit2(in);
            return;
        }
        if (in->ty->kind == TY_STRUCT) {
            if (is("{")) { structInit1(in); return; }
            // struct initialized from expression of same type
            size_t save = pos;
            Node* e = assign();
            addType(e);
            if (e->ty->kind == TY_STRUCT) { in->expr = e; return; }
            pos = save;
            structInit2(in);
            return;
        }
        if (in->ty->kind == TY_UNION) {
            if (!is("{")) {
                size_t save = pos;
                Node* e = assign();
                addType(e);
                if (e->ty->kind == TY_UNION) { in->expr = e; return; }
                pos = save;
            }
            unionInit(in);
            return;
        }
        if (consume("{")) { initializer2(in); consume(","); skip("}"); return; }
        in->expr = assign();
    }

    Init* initializer(Type* ty, Type** newTy) {
        Init* in = newInit(ty, true);
        initializer2(in);
        if (isAgg(ty) && !ty->members.empty() && ty->members.back().ty->kind == TY_ARRAY && ty->members.back().ty->arrayLen < 0) {
            // flexible array member: size adjusts (rare in TC code)
            *newTy = ty;
            return in;
        }
        *newTy = in->ty;
        return in;
    }

    // Local initializer -> assignment expressions
    struct InitDesg { InitDesg* next; int idx; Member* member; Obj* var; };
    Node* initDesgExpr(InitDesg* d, const SrcLoc& loc) {
        if (d->var) return newVarNode(d->var, loc);
        if (d->member) {
            Node* n = newUnary(ND_MEMBER, initDesgExpr(d->next, loc), loc);
            n->member = d->member;
            return n;
        }
        Node* lhs = initDesgExpr(d->next, loc);
        Node* rhs = newNum(d->idx, loc);
        return newUnary(ND_DEREF, newAdd(lhs, rhs, loc), loc);
    }
    Node* createLVarInit(Init* in, Type* ty, InitDesg* d, const SrcLoc& loc) {
        if (ty->kind == TY_ARRAY) {
            Node* n = newNode(ND_NULL_EXPR, loc);
            for (int i = 0; i < ty->arrayLen; i++) {
                InitDesg d2{d, i, nullptr, nullptr};
                Node* rhs = createLVarInit(in->children[i], ty->base, &d2, loc);
                n = newBinary(ND_COMMA, n, rhs, loc);
            }
            return n;
        }
        if (ty->kind == TY_STRUCT && !in->expr) {
            Node* n = newNode(ND_NULL_EXPR, loc);
            for (size_t i = 0; i < ty->members.size(); i++) {
                InitDesg d2{d, 0, &ty->members[i], nullptr};
                Node* rhs = createLVarInit(in->children[i], ty->members[i].ty, &d2, loc);
                n = newBinary(ND_COMMA, n, rhs, loc);
            }
            return n;
        }
        if (ty->kind == TY_UNION && !in->expr) {
            InitDesg d2{d, 0, &ty->members[0], nullptr};
            return createLVarInit(in->children[0], ty->members[0].ty, &d2, loc);
        }
        if (!in->expr) return newNode(ND_NULL_EXPR, loc);
        Node* lhs = initDesgExpr(d, loc);
        return newBinary(ND_ASSIGN, lhs, in->expr, loc);
    }

    Node* lvarInitializer(Obj* var, const SrcLoc& loc) {
        Type* nt;
        Init* in = initializer(var->ty, &nt);
        var->ty = nt;
        InitDesg d{nullptr, 0, nullptr, var};
        Node* lhs = newNode(ND_MEMZERO, loc);
        lhs->var = var;
        bool needZero = isAgg(var->ty) || var->ty->kind == TY_ARRAY;
        Node* rhs = createLVarInit(in, var->ty, &d, loc);
        if (!needZero) return rhs;
        return newBinary(ND_COMMA, lhs, rhs, loc);
    }

    // Global initializer -> bytes
    void writeBuf(std::vector<uint8_t>& buf, int off, unsigned long long v, int sz) {
        for (int i = 0; i < sz; i++) buf[off + i] = (uint8_t)(v >> (8 * i));
    }
    void writeGvarData(Obj* var, Init* in, Type* ty, int off) {
        auto& buf = var->initData;
        if (ty->kind == TY_ARRAY) {
            for (int i = 0; i < ty->arrayLen; i++) writeGvarData(var, in->children[i], ty->base, off + ty->base->size * i);
            return;
        }
        if (ty->kind == TY_STRUCT && !in->expr) {
            for (size_t i = 0; i < ty->members.size(); i++) {
                Member& m = ty->members[i];
                if (m.bitWidth >= 0) {
                    if (!in->children[i]->expr) continue;
                    long long v = eval(in->children[i]->expr);
                    int ub = g_target.intSize;
                    unsigned long long old = 0;
                    for (int k = 0; k < ub; k++) old |= (unsigned long long)buf[off + m.offset + k] << (8 * k);
                    unsigned long long mask = (m.bitWidth >= 32 ? 0xFFFFFFFFull : ((1ull << m.bitWidth) - 1));
                    old |= ((unsigned long long)v & mask) << m.bitOffset;
                    writeBuf(buf, off + m.offset, (long long)old, ub);
                } else writeGvarData(var, in->children[i], m.ty, off + m.offset);
            }
            return;
        }
        if (ty->kind == TY_UNION && !in->expr) { writeGvarData(var, in->children[0], ty->members[0].ty, off); return; }
        if (!in->expr) return;
        addType(in->expr);
        if (isAgg(ty)) errorAt(in->expr->loc, "Constant expression required");
        if (ty->kind == TY_FLOAT) { float f = (float)evalDouble(in->expr); uint32_t u; memcpy(&u, &f, 4); writeBuf(buf, off, u, 4); return; }
        if (ty->kind == TY_DOUBLE) { double d = evalDouble(in->expr); uint64_t u; memcpy(&u, &d, 8); writeBuf(buf, off, u, 8); return; }
        if (ty->kind == TY_LDOUBLE) { double d = evalDouble(in->expr); writeLDouble(&buf[off], d); return; }
        std::string label;
        Node* e = newCast(in->expr, ty);
        long long v = eval2(e, &label);
        if (label.empty()) { writeBuf(buf, off, (unsigned long long)v, ty->size); return; }
        if (ty->size < 2) errorAt(in->expr->loc, "Constant expression required");
        DataReloc r; r.offset = off; r.sym = label; r.addend = (long)v;
        var->relocs.push_back(r);
        writeBuf(buf, off, 0, ty->size);
        if (ty->size == 4) {
            DataReloc s; s.offset = off + 2; s.sym = label; s.addend = 0; s.seg = true;
            var->relocs.push_back(s);
        }
    }
    static void writeLDouble(uint8_t* p, double d) {
        // convert double to 80-bit extended
        uint64_t u; memcpy(&u, &d, 8);
        int sign = (int)(u >> 63);
        int exp = (int)((u >> 52) & 0x7FF);
        uint64_t mant = u & ((1ULL << 52) - 1);
        uint64_t m80; int e80;
        if (exp == 0 && mant == 0) { m80 = 0; e80 = 0; }
        else if (exp == 0x7FF) { e80 = 0x7FFF; m80 = (1ULL << 63) | (mant << 11); }
        else if (exp == 0) { // denormal
            int sh = 0; while (!(mant & (1ULL << 52))) { mant <<= 1; sh++; }
            e80 = 1 - 1023 + 16383 - sh; m80 = mant << 11;
        } else { e80 = exp - 1023 + 16383; m80 = (1ULL << 63) | (mant << 11); }
        memcpy(p, &m80, 8);
        uint16_t se = (uint16_t)(e80 | (sign << 15));
        memcpy(p + 8, &se, 2);
    }

    void gvarInitializer(Obj* var) {
        Type* nt;
        Init* in = initializer(var->ty, &nt);
        var->ty = nt;
        var->initData.assign(var->ty->size, 0);
        writeGvarData(var, in, var->ty, 0);
        var->hasInit = true;
    }

    // ---------------------------------------------------------- string literals
    // Concatenate adjacent string tokens and decode escapes; returns bytes (no terminator)
    std::string stringLiteralBytes() {
        std::string out;
        if (cur().kind != TK_STR) err("String expected");
        while (cur().kind == TK_STR) {
            const std::string& s = cur().text;
            size_t i = s[0] == 'L' ? 2 : 1;
            size_t end = s.size() - 1;
            while (i < end) {
                if (s[i] != '\\') { out += s[i++]; continue; }
                i++;
                out += (char)readEscape(s, i, cur().loc);
            }
            pos++;
        }
        return out;
    }

    int readEscape(const std::string& s, size_t& i, const SrcLoc& loc) {
        char c = s[i++];
        switch (c) {
        case 'n': return 10; case 't': return 9; case 'r': return 13; case 'a': return 7;
        case 'b': return 8; case 'f': return 12; case 'v': return 11; case 'e': return 27;
        case 'x': case 'X': {
            int v = 0, n = 0;
            while (i < s.size() && isxdigit((unsigned char)s[i]) && n < 3) {
                v = v * 16 + (isdigit((unsigned char)s[i]) ? s[i] - '0' : (tolower(s[i]) - 'a' + 10));
                i++; n++;
            }
            if (n == 0) errorAt(loc, "Invalid hex escape");
            return v & 0xFF;
        }
        default:
            if (c >= '0' && c <= '7') {
                int v = c - '0', n = 1;
                while (n < 3 && i < s.size() && s[i] >= '0' && s[i] <= '7') { v = v * 8 + (s[i] - '0'); i++; n++; }
                return v & 0xFF;
            }
            return (unsigned char)c;
        }
    }

    Node* stringLiteralNode() {
        SrcLoc loc = cur().loc;
        std::string bytes = stringLiteralBytes();
        Type* ty = arrayOf(tyChar, (int)bytes.size() + 1);
        Obj* v = newAnonGVar(ty);
        v->isString = true;
        v->initData.assign(bytes.begin(), bytes.end());
        v->initData.push_back(0);
        v->hasInit = true;
        return newVarNode(v, loc);
    }

    // ---------------------------------------------------------- numbers
    Node* numberNode(Token& t) {
        const std::string& s = t.text;
        // integer?
        const char* p = s.c_str();
        bool isFloat = false;
        if (s.find_first_of(".") != std::string::npos) isFloat = true;
        else if (!(s.size() > 1 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) && s.find_first_of("eE") != std::string::npos) isFloat = true;
        if (!isFloat) {
            int base = 10;
            const char* q = p;
            if (q[0] == '0' && (q[1] == 'x' || q[1] == 'X')) { base = 16; q += 2; }
            else if (q[0] == '0' && (q[1] == 'b' || q[1] == 'B')) { base = 2; q += 2; }
            else if (q[0] == '0') base = 8;
            char* end;
            unsigned long long v = strtoull(q, &end, base);
            const char* suffix = end;
            bool l = false, u = false;
            for (; *end; end++) {
                if (*end == 'l' || *end == 'L') l = true;
                else if (*end == 'u' || *end == 'U') u = true;
                else if ((*end == 'i' || *end == 'I') && (!strcmp(end + 1, "64") || !strcmp(end + 1, "32") || !strcmp(end + 1, "16") || !strcmp(end + 1, "8"))) break;
                else errorAt(t.loc, "Invalid number '%s'", s.c_str());
            }
            Type* ty;
            unsigned long long imax = tyInt->size == 2 ? 0x7FFFULL : 0x7FFFFFFFULL;
            unsigned long long umax = tyInt->size == 2 ? 0xFFFFULL : 0xFFFFFFFFULL;
            bool ll = false;
            {
                const char* sfx = suffix;
                int nl = 0;
                for (; *sfx; sfx++) if (*sfx == 'l' || *sfx == 'L') nl++;
                if (nl >= 2 || strstr(suffix, "i64") || strstr(suffix, "I64")) ll = true;  // LL or i64 suffix
            }
            if (ll && g_target.win64) ty = (u || v > 0x7FFFFFFFFFFFFFFFULL) ? tyULLong : tyLLong;
            else if (base == 10) {
                if (u) ty = (!l && v <= umax) ? tyUInt : (v <= 0xFFFFFFFFULL || !g_target.win64) ? tyULong : tyULLong;
                else if (l) ty = v <= 0x7FFFFFFF ? tyLong : (v <= 0xFFFFFFFFULL || !g_target.win64) ? tyULong : tyLLong;
                else if (v <= imax) ty = tyInt;
                else if (v <= 0x7FFFFFFF) ty = tyLong;
                else if (v <= 0xFFFFFFFFULL || !g_target.win64) ty = tyULong;
                else ty = tyLLong;
            } else {
                if (u) ty = (!l && v <= umax) ? tyUInt : (v <= 0xFFFFFFFFULL || !g_target.win64) ? tyULong : tyULLong;
                else if (l) ty = v <= 0x7FFFFFFF ? tyLong : (v <= 0xFFFFFFFFULL || !g_target.win64) ? tyULong : tyLLong;
                else if (v <= imax) ty = tyInt;
                else if (v <= umax) ty = tyUInt;
                else if (v <= 0x7FFFFFFF) ty = tyLong;
                else if (v <= 0xFFFFFFFFULL || !g_target.win64) ty = tyULong;
                else ty = tyLLong;
            }
            if (v > 0xFFFFFFFFULL && !g_target.win64) warnAt(t.loc, "Constant is long");
            return newNum((long long)truncTo((long long)v, ty), t.loc, ty);
        }
        char* end;
        double d = strtod(p, &end);
        Type* ty = tyDouble;
        if (*end == 'f' || *end == 'F') { ty = tyFloat; end++; }
        else if (*end == 'l' || *end == 'L') { ty = tyLDouble; end++; }
        if (*end) errorAt(t.loc, "Invalid floating point constant '%s'", s.c_str());
        Node* n = newNode(ND_FNUM, t.loc);
        n->fval = d; n->ty = ty;
        return n;
    }

    // ---------------------------------------------------------- expressions
    Node* expr() {
        Node* n = assign();
        while (is(",")) {
            SrcLoc loc = cur().loc; pos++;
            n = newBinary(ND_COMMA, n, assign(), loc);
        }
        return n;
    }

    bool isLvalue(Node* n) {
        switch (n->kind) {
        case ND_VAR: return n->var->ty->kind != TY_FUNC;
        case ND_DEREF: case ND_MEMBER: case ND_PSEUDOREG: return true;
        case ND_CAST: return false;
        default: return false;
        }
    }

    Node* toAssign(Node* binary) {
        addType(binary->lhs);
        addType(binary->rhs);
        SrcLoc loc = binary->loc;
        Node* lhs = binary->lhs;
        if (!isLvalue(lhs)) errorAt(loc, "Lvalue required");
        // simple cases: no side effects in lhs
        if (lhs->kind == ND_VAR || lhs->kind == ND_PSEUDOREG ||
            (lhs->kind == ND_MEMBER && lhs->lhs->kind == ND_VAR)) {
            Node* copy = new Node(*lhs);
            if (copy->kind != ND_PSEUDOREG) copy->ty = nullptr;
            Node* op = newBinary(binary->kind, copy, binary->rhs, loc);
            if (binary->kind == ND_ADD || binary->kind == ND_SUB) op = fixPtrArith(op);
            return newBinary(ND_ASSIGN, lhs, op, loc);
        }
        // bitfield via struct pointer temp:  tmp = &A.struct, tmp->m = tmp->m op B
        if (lhs->kind == ND_MEMBER) {
            Obj* tmp = newLVar("", pointerTo(lhs->lhs->ty, isFarLvalue(lhs->lhs) ? PM_FAR : PM_DEFAULT));
            Node* e1 = newBinary(ND_ASSIGN, newVarNode(tmp, loc), newUnary(ND_ADDR, lhs->lhs, loc), loc);
            auto mk = [&]() { Node* m = newUnary(ND_MEMBER, newUnary(ND_DEREF, newVarNode(tmp, loc), loc), loc); m->member = lhs->member; return m; };
            Node* op = newBinary(binary->kind, mk(), binary->rhs, loc);
            if (binary->kind == ND_ADD || binary->kind == ND_SUB) op = fixPtrArith(op);
            Node* e2 = newBinary(ND_ASSIGN, mk(), op, loc);
            return newBinary(ND_COMMA, e1, e2, loc);
        }
        // tmp = &A, *tmp = *tmp op B
        Obj* tmp = newLVar("", pointerTo(lhs->ty, isFarLvalue(lhs) ? PM_FAR : PM_DEFAULT));
        Node* e1 = newBinary(ND_ASSIGN, newVarNode(tmp, loc), newUnary(ND_ADDR, lhs, loc), loc);
        Node* op = newBinary(binary->kind, newUnary(ND_DEREF, newVarNode(tmp, loc), loc), binary->rhs, loc);
        if (binary->kind == ND_ADD || binary->kind == ND_SUB) op = fixPtrArith(op);
        Node* e2 = newBinary(ND_ASSIGN, newUnary(ND_DEREF, newVarNode(tmp, loc), loc), op, loc);
        return newBinary(ND_COMMA, e1, e2, loc);
    }

    Node* fixPtrArith(Node* op) {
        // op is ND_ADD/ND_SUB with unprocessed operands: route through newAdd/newSub
        if (op->kind == ND_ADD) return newAdd(op->lhs, op->rhs, op->loc);
        return newSub(op->lhs, op->rhs, op->loc);
    }

    Node* assign() {
        if (g_lang.cxx && g_lang.exceptions && is("throw")) return throwExpr(cur().loc);
        Node* n = conditional();
        SrcLoc loc = cur().loc;
        if (g_lang.cxx) return cxxAssign(n, loc);
        if (is("=")) {
            pos++;
            Node* r = assign();
            addType(n);
            if (!isLvalue(n)) errorAt(loc, "Lvalue required");
            addType(r);
            checkAssignCompat(n->ty, r, loc);
            return newBinary(ND_ASSIGN, n, r, loc);
        }
        static const std::pair<const char*, NodeKind> ops[] = {
            {"+=", ND_ADD}, {"-=", ND_SUB}, {"*=", ND_MUL}, {"/=", ND_DIV}, {"%=", ND_MOD},
            {"&=", ND_BITAND}, {"|=", ND_BITOR}, {"^=", ND_BITXOR}, {"<<=", ND_SHL}, {">>=", ND_SHR}};
        for (auto& o : ops) {
            if (is(o.first)) {
                pos++;
                Node* r = assign();
                return toAssign(newBinary(o.second, n, r, loc));
            }
        }
        return n;
    }

    Node* cxxAssign(Node* n, const SrcLoc& loc) {
        static const char* ops[] = {"=", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", "<<=", ">>=", nullptr};
        static const NodeKind kinds[] = {ND_ASSIGN, ND_ADD, ND_SUB, ND_MUL, ND_DIV, ND_MOD, ND_BITAND, ND_BITOR, ND_BITXOR, ND_SHL, ND_SHR};
        for (int i = 0; ops[i]; i++) {
            if (!is(ops[i])) continue;
            pos++;
            Node* r = assign();
            n = cxxValue(n);
            if (n->kind == ND_METHODREF) errorAt(loc, "Lvalue required");
            addType(n);
            if (i == 0) {
                if (classOf(n->ty)) return classAssign(n, r, loc);
                if (!isLvalue(n)) errorAt(loc, "Lvalue required");
                return newBinary(ND_ASSIGN, n, convertTo(r, n->ty, loc), loc);
            }
            r = cxxValue(r);
            if (Node* o = overloadOp(ops[i], {n, r}, loc)) return o;
            if (classOf(n->ty)) errorAt(loc, "Illegal structure operation");
            r = toScalar(r);
            if (n->ty->isBool) {
                Node* v = newBinary(kinds[i], newCast(n, tyInt), r, loc);
                return newBinary(ND_ASSIGN, n, boolValue(v), loc);
            }
            return toAssign(newBinary(kinds[i], n, r, loc));
        }
        return n;
    }

    void checkAssignCompat(Type* lt, Node* r, const SrcLoc& loc) {
        Type* rt = r->ty;
        if (isAgg(lt)) {
            if (lt != rt) errorAt(loc, "Type mismatch in assignment");
            return;
        }
        if (isPtr(lt)) {
            if (isPtrLike(rt) || rt->kind == TY_FUNC) {
                Type* rb = rt->kind == TY_FUNC ? rt : rt->base;
                if (lt->base->kind != TY_VOID && rb->kind != TY_VOID && !isCompatible(lt->base, rb) &&
                    !(isInteger(lt->base) && isInteger(rb) && lt->base->size == rb->size))
                    warnAt(loc, "Suspicious pointer conversion");
                return;
            }
            if (isInteger(rt)) {
                if (!(r->kind == ND_NUM && r->val == 0) && !(r->kind == ND_CAST)) {
                    if (lt->size == 2 || rt->size != 4) warnAt(loc, "Nonportable pointer conversion");
                }
                return;
            }
            errorAt(loc, "Cannot convert '%s' to '%s'", typeName(rt).c_str(), typeName(lt).c_str());
        }
        if (isArith(lt)) {
            if (isPtrLike(rt) && isInteger(lt)) { warnAt(loc, "Nonportable pointer conversion"); return; }
            if (!isArith(rt)) errorAt(loc, "Cannot convert '%s' to '%s'", typeName(rt).c_str(), typeName(lt).c_str());
        }
    }

    Node* conditional() {
        Node* c = logor();
        if (!is("?")) return c;
        SrcLoc loc = cur().loc; pos++;
        Node* n = newNode(ND_COND, loc);
        n->cond = g_lang.cxx ? toScalar(cxxValue(c)) : c;
        n->then = expr();
        skip(":");
        n->els = g_lang.cxx ? assign() : conditional();
        if (g_lang.cxx) {
            n->then = cxxValue(n->then); n->els = cxxValue(n->els);
            addType(n->then); addType(n->els);
            ClassInfo* a = classOf(n->then->ty), *b = classOf(n->els->ty);
            if (a != b) { if (a) n->then = toScalar(n->then); if (b) n->els = toScalar(n->els); }
            // both arms lvalues of the same type: the result is an lvalue (no conversions)
            addType(n->then); addType(n->els);
            if (cxxIsLvalue(n->then) && cxxIsLvalue(n->els) && sameType(n->then->ty, n->els->ty) && !isAgg(n->then->ty) && n->then->ty->kind != TY_ARRAY && n->then->ty->kind != TY_FUNC) n->ty = n->then->ty;
        }
        return n;
    }

    // C++: overloaded binary operator, or conversion of class operands for the built-in one
    Node* cxxBinOp(const char* op, Node*& l, Node*& r, const SrcLoc& loc) {
        if (!g_lang.cxx) return nullptr;
        l = cxxValue(l); r = cxxValue(r);
        if (Node* o = overloadOp(op, {l, r}, loc)) return o;
        l = toScalar(l); r = toScalar(r);
        addType(l); addType(r);
        if (isAgg(l->ty) || isAgg(r->ty)) errorAt(loc, "Illegal structure operation");
        return nullptr;
    }
    Node* logor() {
        Node* n = logand();
        while (is("||")) { SrcLoc l = cur().loc; pos++; Node* r = logand(); if (Node* o = cxxBinOp("||", n, r, l)) { n = o; continue; } n = newBinary(ND_LOGOR, n, r, l); }
        return n;
    }
    Node* logand() {
        Node* n = bitor_();
        while (is("&&")) { SrcLoc l = cur().loc; pos++; Node* r = bitor_(); if (Node* o = cxxBinOp("&&", n, r, l)) { n = o; continue; } n = newBinary(ND_LOGAND, n, r, l); }
        return n;
    }
    Node* bitor_() {
        Node* n = bitxor_();
        while (is("|")) { SrcLoc l = cur().loc; pos++; Node* r = bitxor_(); if (Node* o = cxxBinOp("|", n, r, l)) { n = o; continue; } n = checkInt(newBinary(ND_BITOR, n, r, l)); }
        return n;
    }
    Node* bitxor_() {
        Node* n = bitand_();
        while (is("^")) { SrcLoc l = cur().loc; pos++; Node* r = bitand_(); if (Node* o = cxxBinOp("^", n, r, l)) { n = o; continue; } n = checkInt(newBinary(ND_BITXOR, n, r, l)); }
        return n;
    }
    Node* bitand_() {
        Node* n = equality();
        while (is("&") && !(g_lang.cxx && isAt(pos + 1, "&"))) { SrcLoc l = cur().loc; pos++; Node* r = equality(); if (Node* o = cxxBinOp("&", n, r, l)) { n = o; continue; } n = checkInt(newBinary(ND_BITAND, n, r, l)); }
        return n;
    }
    Node* checkInt(Node* n) {
        addType(n->lhs); addType(n->rhs);
        if (!isInteger(n->lhs->ty) || !isInteger(n->rhs->ty)) errorAt(n->loc, "Illegal use of %s", isPtrLike(n->lhs->ty) || isPtrLike(n->rhs->ty) ? "pointer" : "floating point");
        return n;
    }
    Node* equality() {
        Node* n = relational();
        for (;;) {
            SrcLoc l = cur().loc;
            if (consume("==")) { Node* r = relational(); if (Node* o = cxxBinOp("==", n, r, l)) n = o; else n = newBinary(ND_EQ, n, r, l); }
            else if (consume("!=")) { Node* r = relational(); if (Node* o = cxxBinOp("!=", n, r, l)) n = o; else n = newBinary(ND_NE, n, r, l); }
            else return n;
        }
    }
    Node* relational() {
        Node* n = shift();
        for (;;) {
            SrcLoc l = cur().loc;
            if (tmplArgDepth > 0 && (is(">") || is(">>") || is(">="))) return n;
            if (consume("<")) { Node* r = shift(); if (Node* o = cxxBinOp("<", n, r, l)) n = o; else n = newBinary(ND_LT, n, r, l); }
            else if (consume("<=")) { Node* r = shift(); if (Node* o = cxxBinOp("<=", n, r, l)) n = o; else n = newBinary(ND_LE, n, r, l); }
            else if (consume(">")) { Node* r = shift(); if (Node* o = cxxBinOp(">", n, r, l)) n = o; else n = newBinary(ND_LT, r, n, l); }
            else if (consume(">=")) { Node* r = shift(); if (Node* o = cxxBinOp(">=", n, r, l)) n = o; else n = newBinary(ND_LE, r, n, l); }
            else return n;
        }
    }
    Node* shift() {
        Node* n = add();
        for (;;) {
            SrcLoc l = cur().loc;
            if (tmplArgDepth > 0 && is(">>")) return n;
            if (consume("<<")) { Node* r = add(); if (Node* o = cxxBinOp("<<", n, r, l)) n = o; else n = checkInt(newBinary(ND_SHL, n, r, l)); }
            else if (consume(">>")) { Node* r = add(); if (Node* o = cxxBinOp(">>", n, r, l)) n = o; else n = checkInt(newBinary(ND_SHR, n, r, l)); }
            else return n;
        }
    }

    Node* newAdd(Node* l, Node* r, const SrcLoc& loc) {
        addType(l); addType(r);
        if (l->ty->kind == TY_FUNC || r->ty->kind == TY_FUNC) errorAt(loc, "Illegal use of pointer");
        if (isArith(l->ty) && isArith(r->ty)) return newBinary(ND_ADD, l, r, loc);
        if (isPtrLike(l->ty) && isPtrLike(r->ty)) errorAt(loc, "Invalid pointer addition");
        if (!isPtrLike(l->ty) && isPtrLike(r->ty)) std::swap(l, r);
        if (!isInteger(r->ty)) errorAt(loc, "Illegal use of floating point");
        Type* pty = l->ty->kind == TY_ARRAY ? pointerTo(l->ty->base, isFarLvalue(l) ? PM_FAR : PM_DEFAULT) : l->ty;
        if (pty->base->kind == TY_VOID) errorAt(loc, "Size of the type is unknown or zero");
        int sz = pty->base->size;
        if (sz == 0) errorAt(loc, "Size of the type is unknown or zero");
        Type* it = g_target.win64 ? tyPtrDiff : (pty->pm == PM_HUGE ? tyLong : tyInt);
        Node* idx = newCast(r, it);
        if (sz != 1) idx = newBinary(ND_MUL, idx, newNum(sz, loc, it), loc);
        Node* n = newBinary(ND_ADD, newCast(l, pty), idx, loc);
        n->ty = pty;
        return n;
    }
    Node* newSub(Node* l, Node* r, const SrcLoc& loc) {
        addType(l); addType(r);
        if (isArith(l->ty) && isArith(r->ty)) return newBinary(ND_SUB, l, r, loc);
        if (isPtrLike(l->ty) && isInteger(r->ty)) {
            Type* pty = l->ty->kind == TY_ARRAY ? pointerTo(l->ty->base, isFarLvalue(l) ? PM_FAR : PM_DEFAULT) : l->ty;
            int sz = pty->base->size;
            if (sz == 0) errorAt(loc, "Size of the type is unknown or zero");
            Type* it = g_target.win64 ? tyPtrDiff : (pty->pm == PM_HUGE ? tyLong : tyInt);
            Node* idx = newCast(r, it);
            if (sz != 1) idx = newBinary(ND_MUL, idx, newNum(sz, loc, it), loc);
            Node* n = newBinary(ND_SUB, newCast(l, pty), idx, loc);
            n->ty = pty;
            return n;
        }
        if (isPtrLike(l->ty) && isPtrLike(r->ty) && (isHugePtr(l->ty) || isHugePtr(r->ty))) {
            int sz = l->ty->base->size ? l->ty->base->size : 1;
            Node* n = newNode(ND_BUILTIN, loc);
            n->builtin = BI_HUGEDIFF;
            n->args.push_back(newCast(l, pointerTo(l->ty->base, PM_FAR)));
            n->args.push_back(newCast(r, pointerTo(r->ty->base, PM_FAR)));
            n->ty = tyLong;
            if (sz != 1) return newBinary(ND_DIV, n, newNum(sz, loc, tyLong), loc);
            return n;
        }
        if (isPtrLike(l->ty) && isPtrLike(r->ty) && g_target.win64) {
            int sz = l->ty->base->size ? l->ty->base->size : 1;
            Node* n = newBinary(ND_SUB, newCast(l, tyLLong), newCast(r, tyLLong), loc);
            if (sz != 1) n = newBinary(ND_DIV, n, newNum(sz, loc, tyLLong), loc);
            return n;
        }
        if (isPtrLike(l->ty) && isPtrLike(r->ty)) {
            Type* lb = l->ty->base;
            int sz = lb->size ? lb->size : 1;
            bool far = (isPtr(l->ty) && l->ty->size == 4);
            Type* dt = far && l->ty->pm == PM_HUGE ? tyLong : tyInt;
            // subtract offsets as integers
            Node* a = newCast(l, far ? tyULong : tyUInt);
            Node* b = newCast(r, far ? tyULong : tyUInt);
            if (far && l->ty->pm != PM_HUGE) { a = newCast(newCast(l, tyULong), tyUInt); b = newCast(newCast(r, tyULong), tyUInt); }
            Node* n = newBinary(ND_SUB, a, b, loc);
            n = newCast(n, dt);
            if (sz != 1) n = newBinary(ND_DIV, n, newNum(sz, loc, dt), loc);
            return n;
        }
        errorAt(loc, "Illegal use of pointer");
    }

    Node* add() {
        Node* n = mul();
        for (;;) {
            SrcLoc l = cur().loc;
            if (consume("+")) { Node* r = mul(); if (Node* o = cxxBinOp("+", n, r, l)) n = o; else n = newAdd(n, r, l); }
            else if (consume("-")) { Node* r = mul(); if (Node* o = cxxBinOp("-", n, r, l)) n = o; else n = newSub(n, r, l); }
            else return n;
        }
    }
    Node* mul() {
        Node* n = castExpr();
        for (;;) {
            SrcLoc l = cur().loc;
            if (consume("*")) { Node* r = castExpr(); if (Node* o = cxxBinOp("*", n, r, l)) n = o; else n = checkArith(newBinary(ND_MUL, n, r, l)); }
            else if (consume("/")) { Node* r = castExpr(); if (Node* o = cxxBinOp("/", n, r, l)) n = o; else n = checkArith(newBinary(ND_DIV, n, r, l)); }
            else if (consume("%")) { Node* r = castExpr(); if (Node* o = cxxBinOp("%", n, r, l)) n = o; else n = checkInt(newBinary(ND_MOD, n, r, l)); }
            else return n;
        }
    }
    Node* checkArith(Node* n) {
        addType(n->lhs); addType(n->rhs);
        if (!isArith(n->lhs->ty) || !isArith(n->rhs->ty)) errorAt(n->loc, "Illegal use of pointer");
        return n;
    }

    bool isTypeStart() { return isTypename(cur()) && !(cur().kind == TK_IDENT && isStorageOnly(cur().text)); }
    bool isStorageOnly(const std::string& s) { return s == "typedef" || s == "static" || s == "extern" || s == "auto" || s == "register"; }

    Node* castExpr() {
        if (g_lang.cxx && is("(") && isTypename(peekTok()) && !(findTypedef(peekTok()) && isAt(pos + 2, "("))) {
            size_t save = pos;
            SrcLoc loc = cur().loc;
            pos++;
            if (findTypedef(cur()) && isAt(pos + 1, "::") && !tryQualifiedTypeLookahead()) { pos = save; return unary(); }
            Type* ty = typeName_();
            if (!is(")")) { pos = save; return unary(); }
            skip(")");
            Node* e = castExpr();
            return castTo(e, ty, loc);
        }
        if (is("(") && isTypename(peekTok())) {
            size_t save = pos;
            SrcLoc loc = cur().loc;
            pos++;
            Type* ty = typeName_();
            skip(")");
            if (is("{")) { pos = save; return unary(); } // compound literal (not C89) - fallthrough
            Node* e = castExpr();
            addType(e);
            if (ty->kind != TY_VOID && !isScalar(ty) && !(isAgg(ty) && ty == e->ty)) errorAt(loc, "Illegal cast");
            if (isAgg(ty)) return e;
            if (ty->kind != TY_VOID && isAgg(e->ty)) errorAt(loc, "Illegal structure operation");
            Node* n = newCast(e, ty);
            n->loc = loc;
            return n;
        }
        return unary();
    }

    bool tryQualifiedTypeLookahead() {
        size_t save = pos;
        Type* t = tryQualifiedType();
        pos = save;
        return t != nullptr;
    }
    Node* unary() {
        SrcLoc loc = cur().loc;
        if (g_lang.cxx) if (Node* n = cxxUnary()) return n;
        if (consume("+")) { Node* e = castExpr(); addType(e); if (!isArith(e->ty)) errorAt(loc, "Illegal use of pointer"); return newCast(e, intPromote(e->ty)); }
        if (consume("-")) { Node* e = castExpr(); addType(e); if (!isArith(e->ty)) errorAt(loc, "Illegal use of pointer"); return newUnary(ND_NEG, e, loc); }
        if (consume("&")) {
            Node* e = castExpr();
            addType(e);
            if (e->kind == ND_MEMBER && e->member->bitWidth >= 0) errorAt(loc, "Cannot take address of bit field");
            if (e->kind == ND_PSEUDOREG) errorAt(loc, "Must take address of a memory location");
            if (e->kind == ND_VAR && e->var->ty->kind == TY_FUNC) return newUnary(ND_ADDR, e, loc);
            if (!isLvalue(e) && e->kind != ND_STMT_EXPR) {
                if (e->kind == ND_DEREF || e->kind == ND_MEMBER) {}
                else errorAt(loc, "Must take address of a memory location");
            }
            return newUnary(ND_ADDR, e, loc);
        }
        if (consume("*")) {
            Node* e = castExpr();
            addType(e);
            if (e->ty->kind == TY_FUNC) return e;
            if (!isPtrLike(e->ty)) errorAt(loc, "Invalid indirection");
            return newUnary(ND_DEREF, e, loc);
        }
        if (consume("!")) return newUnary(ND_NOT, castExpr(), loc);
        if (consume("~")) { Node* e = castExpr(); addType(e); if (!isInteger(e->ty)) errorAt(loc, "Illegal use of floating point"); return newUnary(ND_BITNOT, e, loc); }
        if (consume("++")) return toAssign(newBinary(ND_ADD, unary(), newNum(1, loc), loc));
        if (consume("--")) return toAssign(newBinary(ND_SUB, unary(), newNum(1, loc), loc));
        if (is("sizeof")) {
            pos++;
            if (is("(") && isTypename(peekTok())) {
                pos++;
                Type* ty = typeName_();
                skip(")");
                if (isRefTy(ty)) ty = ty->base;
                if (ty->kind == TY_VOID || (ty->size == 0 && !(ty->kind == TY_ARRAY))) errorAt(loc, "Size of the type is unknown or zero");
                return newNum(ty->size, loc, tySizeT);
            }
            Node* e = unary();
            addType(e);
            if (e->ty->kind == TY_FUNC) errorAt(loc, "Not an allowed type");
            if (e->kind == ND_MEMBER && e->member->bitWidth >= 0) errorAt(loc, "Illegal use of bit field");
            return newNum(e->ty->size, loc, tySizeT);
        }
        return postfix();
    }

    Node* newIncDec(Node* n, int addend, const SrcLoc& loc) {
        addType(n);
        Node* a = toAssign(newBinary(ND_ADD, n, newNum(addend, loc), loc));
        Node* back = newAdd(a, newNum(-addend, loc), loc);
        Node* c = newCast(back, n->ty);
        c->builtin = -1;  // marks post-inc: value discardable -> just do assignment
        c->init = a;
        return c;
    }

    Node* postfix() {
        if (g_lang.cxx) return cxxPostfixOps(primary());
        Node* n = primary();
        for (;;) {
            SrcLoc loc = cur().loc;
            if (is("(")) {
                pos++;
                n = funcall(n, loc);
                continue;
            }
            if (consume("[")) {
                Node* idx = expr();
                skip("]");
                addType(n); addType(idx);
                if (!isPtrLike(n->ty) && !isPtrLike(idx->ty)) errorAt(loc, "Invalid indirection");
                n = newUnary(ND_DEREF, newAdd(n, idx, loc), loc);
                continue;
            }
            if (consume(".")) { n = structRef(n, loc); continue; }
            if (consume("->")) {
                addType(n);
                if (!isPtrLike(n->ty)) errorAt(loc, "Pointer to structure required on left side of -> or ->*");
                n = newUnary(ND_DEREF, n, loc);
                n = structRef(n, loc);
                continue;
            }
            if (consume("++")) { n = newIncDec(n, 1, loc); continue; }
            if (consume("--")) { n = newIncDec(n, -1, loc); continue; }
            return n;
        }
    }

    Node* funcall(Node* fn, const SrcLoc& loc) {
        addType(fn);
        Type* fty = nullptr;
        if (fn->ty->kind == TY_FUNC) fty = fn->ty;
        else if (fn->ty->kind == TY_PTR && fn->ty->base->kind == TY_FUNC) fty = fn->ty->base;
        else errorAt(loc, "Call of nonfunction");
        std::vector<Node*> args;
        size_t pi = 0;
        bool first = true;
        while (!consume(")")) {
            if (!first) skip(",");
            first = false;
            Node* a = assign();
            addType(a);
            if (fty->hasProto && pi < fty->params.size()) {
                Type* pt = fty->params[pi];
                if (isAgg(pt)) { if (a->ty != pt) errorAt(a->loc, "Type mismatch in parameter %d", (int)pi + 1); }
                else {
                    if (isAgg(a->ty)) errorAt(a->loc, "Type mismatch in parameter %d", (int)pi + 1);
                    checkAssignCompat(pt, a, a->loc);
                    a = newCast(a, pt);
                }
            } else if (fty->hasProto && !fty->variadic) {
                errorAt(a->loc, "Extra parameter in call%s", fn->kind == ND_VAR ? (" to '" + fn->var->name + "'").c_str() : "");
            } else {
                // default argument promotions
                if (a->ty->kind == TY_FLOAT) a = newCast(a, tyDouble);
                else if (a->ty->kind == TY_CHAR || a->ty->kind == TY_SHORT || a->ty->kind == TY_ENUM) a = newCast(a, intPromote(a->ty));
                else if (a->ty->kind == TY_ARRAY) a = newCast(a, pointerTo(a->ty->base, isHugeLvalue(a) ? PM_HUGE : isFarLvalue(a) ? PM_FAR : PM_DEFAULT));
                else if (a->ty->kind == TY_FUNC) a = newCast(a, pointerTo(a->ty));
            }
            args.push_back(a);
            pi++;
        }
        std::string fname = (fn->kind == ND_VAR) ? " to '" + fn->var->name + "'" : "";
        if (fty->hasProto && pi < fty->params.size()) errorAt(loc, "Too few parameters in call%s", fname.c_str());
        Node* n = newNode(ND_FUNCALL, loc);
        n->fn = fn;
        n->funcTy = fty;
        n->args = args;
        n->ty = fty->base;
        if (isAgg(n->ty)) n->retBuf = newLVar("", n->ty);
        return n;
    }

    static int pseudoRegCode(const std::string& s) {
        static const std::map<std::string, int> m = {
            {"_AX", 0}, {"_CX", 1}, {"_DX", 2}, {"_BX", 3}, {"_SP", 4}, {"_BP", 5}, {"_SI", 6}, {"_DI", 7},
            {"_AL", 8}, {"_CL", 9}, {"_DL", 10}, {"_BL", 11}, {"_AH", 12}, {"_CH", 13}, {"_DH", 14}, {"_BH", 15},
            {"_ES", 16}, {"_CS", 17}, {"_SS", 18}, {"_DS", 19}, {"_FLAGS", 20}};
        auto it = m.find(s);
        return it == m.end() ? -1 : it->second;
    }

    Node* builtinCall(const std::string& name, const SrcLoc& loc) {
        static const std::map<std::string, std::pair<int, Type*>> bi = {
            {"__int__", {BI_GENINT, nullptr}}, {"__emit__", {BI_EMIT, nullptr}},
            {"__inportb__", {BI_INPORTB, nullptr}}, {"__inport__", {BI_INPORT, nullptr}},
            {"__outportb__", {BI_OUTPORTB, nullptr}}, {"__outport__", {BI_OUTPORT, nullptr}},
            {"__enable__", {BI_ENABLE, nullptr}}, {"__disable__", {BI_DISABLE, nullptr}},
            {"__fsqrt__", {BI_FSQRT, nullptr}}, {"__fabs__", {BI_FABS, nullptr}}, {"__frndint__", {BI_FRNDINT, nullptr}},
            {"__fpatan__", {BI_FPATAN, nullptr}}, {"__fptan__", {BI_FPTAN, nullptr}}, {"__fyl2x__", {BI_FYL2X, nullptr}},
            {"__f2xm1__", {BI_F2XM1, nullptr}}, {"__fscale__", {BI_FSCALE, nullptr}}, {"__fprem__", {BI_FPREM, nullptr}},
            {"__alloca__", {BI_ALLOCA, nullptr}}, {"__fldcw__", {BI_FLDCW, nullptr}}, {"__fstcw__", {BI_FSTCW, nullptr}}};
        auto it = bi.find(name);
        if (it == bi.end()) return nullptr;
        skip("(");
        Node* n = newNode(ND_BUILTIN, loc);
        n->builtin = it->second.first;
        bool first = true;
        while (!consume(")")) {
            if (!first) skip(",");
            first = false;
            Node* a = assign();
            addType(a);
            n->args.push_back(a);
        }
        auto needArgs = [&](size_t k) { if (n->args.size() != k) errorAt(loc, "Wrong number of arguments to %s", name.c_str()); };
        switch (n->builtin) {
        case BI_GENINT: needArgs(1); if (!isConstExpr(n->args[0])) errorAt(loc, "Constant expression required"); n->val = eval(n->args[0]); n->ty = tyVoid; break;
        case BI_EMIT:
            for (Node* a : n->args) {
                addType(a);
                if (!isConstExpr(a)) errorAt(a->loc, "Constant expression required");
                long long v = eval(a);
                // Turbo C: a constant that fits in a byte is emitted as a byte, otherwise as a word
                if (v >= -128 && v <= 255) n->asmBytes.push_back((uint8_t)v);
                else { n->asmBytes.push_back((uint8_t)v); n->asmBytes.push_back((uint8_t)(v >> 8)); }
            }
            n->ty = tyVoid; break;
        case BI_INPORTB: needArgs(1); n->args[0] = newCast(n->args[0], tyUInt); n->ty = tyUChar; break;
        case BI_INPORT: needArgs(1); n->args[0] = newCast(n->args[0], tyUInt); n->ty = tyInt; break;
        case BI_OUTPORTB: needArgs(2); n->args[0] = newCast(n->args[0], tyUInt); n->args[1] = newCast(n->args[1], tyUChar); n->ty = tyVoid; break;
        case BI_OUTPORT: needArgs(2); n->args[0] = newCast(n->args[0], tyUInt); n->args[1] = newCast(n->args[1], tyUInt); n->ty = tyVoid; break;
        case BI_ENABLE: case BI_DISABLE: needArgs(0); n->ty = tyVoid; break;
        case BI_FSQRT: case BI_FABS: case BI_FRNDINT: case BI_F2XM1: case BI_FPTAN:
            needArgs(1); n->args[0] = newCast(n->args[0], tyDouble); n->ty = tyDouble; break;
        case BI_FPATAN: case BI_FYL2X: case BI_FSCALE: case BI_FPREM:
            needArgs(2); n->args[0] = newCast(n->args[0], tyDouble); n->args[1] = newCast(n->args[1], tyDouble); n->ty = tyDouble; break;
        case BI_ALLOCA: needArgs(1); n->args[0] = newCast(n->args[0], tyUInt); n->ty = pointerTo(tyVoid); break;
        case BI_FLDCW: needArgs(1); n->args[0] = newCast(n->args[0], tyUInt); n->ty = tyVoid; break;
        case BI_FSTCW: needArgs(0); n->ty = tyUInt; break;
        }
        return n;
    }

    Node* primary() {
        if (g_lang.cxx) if (Node* n = cxxPrimary()) return n;
        Token& t = cur();
        SrcLoc loc = t.loc;
        if (consume("(")) {
            int tad = tmplArgDepth;
            tmplArgDepth = 0;
            Node* n = expr();
            tmplArgDepth = tad;
            skip(")");
            return n;
        }
        if (t.kind == TK_NUM) { pos++; return numberNode(t); }
        if (t.kind == TK_CHAR) {
            pos++;
            const std::string& s = t.text;
            size_t i = s[0] == 'L' ? 2 : 1;
            long long v = 0;
            int count = 0;
            while (i < s.size() - 1) {
                int c;
                if (s[i] == '\\') { i++; c = readEscape(s, i, loc); }
                else c = (unsigned char)s[i++];
                if (count == 0) v = (signed char)c;
                else v = (v & 0xFF) | (c << 8);    // Turbo C two-char constants
                count++;
            }
            if (count == 0) errorAt(loc, "Character constant must be one or two characters long");
            if (count > 2) errorAt(loc, "Character constant too long");
            if (g_lang.cxx && count == 1) return newNum(v, loc, tyChar);   // C++: 'x' has type char
            return newNum(count == 2 ? (int16_t)v : v, loc);
        }
        if (t.kind == TK_STR) return stringLiteralNode();
        if (t.kind == TK_PUNCT && t.text.size() == 2 && t.text[1] == '\x02') errorAt(loc, "Unterminated string or character constant");
        if (t.kind == TK_IDENT) {
            if (t.text == "sizeof") return unary();
            std::string name = t.text;
            VarScope* sc = findVar(name);
            bool shadowed = sc && (sc->var || sc->enumTy);
            if (!shadowed && isAt(pos + 1, "(")) {
                pos++;
                if (Node* b = builtinCall(name, loc)) return b;
                pos--;
            }
            pos++;
            if (sc) {
                if (sc->var) {
                    if (sc->var->isPseudoReg) { Node* n = newNode(ND_PSEUDOREG, loc); n->val = sc->var->pseudoReg; n->ty = sc->var->ty; return n; }
                    return newVarNode(sc->var, loc);
                }
                if (sc->enumTy) return newNum(sc->enumVal, loc);
                if (sc->typeDef) errorAt(loc, "Improper use of typedef symbol '%s'", name.c_str());
            }
            int pr = pseudoRegCode(name);
            if (pr >= 0) {
                Node* n = newNode(ND_PSEUDOREG, loc);
                n->val = pr;
                n->ty = (pr >= 8 && pr < 16) ? tyUChar : tyUInt;
                return n;
            }
            if (is("(")) {
                // implicit function declaration
                if (g_lang.cxx) errorAt(loc, "Function '%s' should have a prototype", name.c_str());
                warnAt(loc, "Call to function '%s' with no prototype", name.c_str());
                Type* ft = funcType(tyInt);
                Obj* f = newGVar(name, ft);
                f->isFunction = true;
                f->isExtern = true;
                prog->globals.push_back(f);
                return newVarNode(f, loc);
            }
            errorAt(loc, "Undefined symbol '%s'", name.c_str());
        }
        if (t.kind == TK_EOF) errorAt(loc, "Unexpected end of file");
        errorAt(loc, "Expression syntax");
    }

    // ---------------------------------------------------------- statements
    Node* compoundStmt(const SrcLoc& loc) {
        if (g_lang.cxx) return cxxCompound(loc);
        Node* n = newNode(ND_BLOCK, loc);
        enterScope();
        while (!consume("}")) {
            if (cur().kind == TK_EOF) errorAt(loc, "Compound statement missing }");
            if (pragmaPack()) continue;
            if (isTypename(cur()) && !isAt(pos + 1, ":")) {
                VarAttr attr;
                Type* bt = declspec(&attr);
                if (attr.isTypedef) { parseTypedef(bt, &attr); continue; }
                if (attr.isExtern || (attr.isStatic && false)) { globalDeclInBlock(bt, &attr); continue; }
                n->body.push_back(declaration(bt, &attr));
                continue;
            }
            n->body.push_back(stmt());
        }
        leaveScope();
        return n;
    }

    void globalDeclInBlock(Type* bt, VarAttr* attr) {
        bool first = true;
        while (!consume(";")) {
            if (!first) skip(",");
            first = false;
            std::string name;
            Type* ty = declarator(bt, &name, attr);
            // look up existing global
            auto it = scopes[0].vars.find(name);
            Obj* v;
            if (it != scopes[0].vars.end() && it->second.var) v = it->second.var;
            else {
                v = new Obj(); v->name = name; v->ty = ty; v->asmName = "_" + name; v->isExtern = true;
                if (ty->kind == TY_FUNC) { v->isFunction = true; applyFuncAttrs(v, ty, attr); }
                scopes[0].vars[name].var = v;
                prog->globals.push_back(v);
            }
            pushScope(name).var = v;
        }
    }

    void parseTypedef(Type* bt, VarAttr* attr) {
        bool first = true;
        while (!consume(";")) {
            if (!first) skip(",");
            first = false;
            std::string name;
            Type* ty = declarator(bt, &name, attr);
            if (name.empty()) err("Typedef name expected");
            if (ty->kind == TY_FUNC && attr->ccSet) ty->cc = attr->cc;
            pushScope(name).typeDef = ty;
        }
    }

    Node* declaration(Type* bt, VarAttr* attr) {
        Node* block = newNode(ND_BLOCK, cur().loc);
        bool first = true;
        while (!consume(";")) {
            if (!first && !is(",")) errorAt(prevLoc(), "Declaration missing ;");
            if (!first) skip(",");
            first = false;
            std::string name;
            SrcLoc nloc = cur().loc;
            Type* ty = declarator(bt, &name, attr, &nloc);
            if (ty->kind == TY_VOID) errorAt(nloc, "Variable '%s' cannot be void", name.c_str());
            if (name.empty()) {
                if (isAgg(bt) || bt->kind == TY_ENUM) continue; // "struct foo;"
                errorAt(nloc, "Declaration syntax error");
            }
            if (ty->kind == TY_FUNC) {
                // local function prototype
                auto it = scopes[0].vars.find(name);
                Obj* v;
                if (it != scopes[0].vars.end() && it->second.var) v = it->second.var;
                else {
                    v = newGVar(name, ty);
                    v->isFunction = true; v->isExtern = true;
                    applyFuncAttrs(v, ty, attr);
                    prog->globals.push_back(v);
                }
                pushScope(name).var = v;
                continue;
            }
            if (attr->isStatic) {
                Obj* v = new Obj();
                v->name = name; v->ty = ty; v->isStatic = true; v->isDefinition = true;
                v->asmName = strfmt("@%s@%s@%d", modName.c_str(), name.c_str(), uniqueId++);
                v->loc = nloc;
                pushScope(name).var = v;
                prog->globals.push_back(v);
                if (consume("=")) gvarInitializer(v);
                else if (ty->kind == TY_ARRAY && ty->arrayLen < 0) errorAt(nloc, "Size of '%s' is unknown or zero", name.c_str());
                continue;
            }
            for (auto& sc : scopes.back().vars) { (void)sc; }
            if (scopes.back().vars.count(name) && scopes.back().vars[name].var) errorAt(nloc, "Multiple declaration for '%s'", name.c_str());
            Obj* v = newLVar(name, ty);
            v->loc = nloc;
            if (consume("=")) {
                Node* e = newNode(ND_EXPR_STMT, nloc);
                e->lhs = lvarInitializer(v, nloc);
                block->body.push_back(e);
            }
            if (v->ty->size == 0 && v->ty->kind != TY_ARRAY) errorAt(nloc, "Size of '%s' is unknown or zero", name.c_str());
            if (v->ty->kind == TY_ARRAY && v->ty->arrayLen < 0) errorAt(nloc, "Size of '%s' is unknown or zero", name.c_str());
            if (isAgg(v->ty) && !v->ty->complete) errorAt(nloc, "Size of '%s' is unknown or zero", name.c_str());
        }
        return block;
    }

    Node* exprStmt() {
        SrcLoc loc = cur().loc;
        if (consume(";")) return newNode(ND_BLOCK, loc);
        Node* n = newNode(ND_EXPR_STMT, loc);
        n->lhs = expr();
        if (g_lang.cxx) n->lhs = fullExpr(cxxValue(n->lhs), false);
        skip(";");
        return n;
    }
    // condition of if/while/for/?: (C++: conversion functions, temporaries)
    Node* condExprFull(Node* e) {
        if (!g_lang.cxx) return e;
        e = toScalar(cxxValue(e));
        return fullExpr(e, true);
    }

    Node* stmt() {
        SrcLoc loc = cur().loc;
        if (is("return") && g_lang.cxx) return cxxReturn(loc);
        if (is("return")) {
            pos++;
            Node* n = newNode(ND_RETURN, loc);
            if (consume(";")) {
                return n;
            }
            Node* e = expr();
            skip(";");
            addType(e);
            Type* rt = curFn->ty->base;
            if (rt->kind == TY_VOID) { warnAt(loc, "Void functions may not return a value"); n->lhs = e; return n; }
            if (!isAgg(rt)) { checkAssignCompat(rt, e, loc); e = newCast(e, rt); }
            else if (e->ty != rt) errorAt(loc, "Type mismatch in return value");
            n->lhs = e;
            return n;
        }
        if (is("if")) {
            pos++;
            Node* n = newNode(ND_IF, loc);
            skip("(");
            n->cond = condExprFull(expr());
            skip(")");
            n->then = stmt();
            if (consume("else")) n->els = stmt();
            return n;
        }
        if (is("switch")) {
            pos++;
            Node* n = newNode(ND_SWITCH, loc);
            skip("(");
            n->cond = condExprFull(expr());
            skip(")");
            addType(n->cond);
            if (!isInteger(n->cond->ty)) errorAt(loc, "Switch selection expression must be of integral type");
            n->cond = newCast(n->cond, intPromote(n->cond->ty));
            Node* sw = curSwitch;
            curSwitch = n;
            int brk = brkLabel;
            size_t bd = brkDepth;
            brkDepth = cleanups.size();
            brkLabel = n->brkLabel = ++labelCounter;
            n->then = stmt();
            curSwitch = sw;
            brkLabel = brk;
            brkDepth = bd;
            return n;
        }
        if (is("case")) {
            if (!curSwitch) err("Case statement missing :");
            pos++;
            long long v = constExpr();
            skip(":");
            Node* n = newNode(ND_CASE, loc);
            n->uniqueLabel = ++labelCounter;
            n->caseBegin = n->caseEnd = v;
            for (Node* c : curSwitch->cases) if (c->caseBegin == v) errorAt(loc, "Duplicate case");
            n->lhs = stmt();
            curSwitch->cases.push_back(n);
            return n;
        }
        if (is("default")) {
            if (!curSwitch) err("Default outside of switch");
            pos++;
            skip(":");
            Node* n = newNode(ND_CASE, loc);
            n->uniqueLabel = ++labelCounter;
            if (curSwitch->defaultCase) errorAt(loc, "Too many default cases");
            n->lhs = stmt();
            curSwitch->defaultCase = n;
            return n;
        }
        if (is("for") && g_lang.cxx) return cxxFor(loc);
        if (is("for")) {
            pos++;
            Node* n = newNode(ND_FOR, loc);
            skip("(");
            enterScope();
            int brk = brkLabel, cont = contLabel;
            brkLabel = n->brkLabel = ++labelCounter;
            contLabel = n->contLabel = ++labelCounter;
            if (!is(";")) { Node* e = newNode(ND_EXPR_STMT, loc); e->lhs = expr(); n->init = e; }
            skip(";");
            if (!is(";")) n->cond = expr();
            skip(";");
            if (!is(")")) n->inc = expr();
            skip(")");
            n->then = stmt();
            leaveScope();
            brkLabel = brk; contLabel = cont;
            return n;
        }
        if (is("while")) {
            pos++;
            Node* n = newNode(ND_FOR, loc);
            skip("(");
            n->cond = condExprFull(expr());
            skip(")");
            int brk = brkLabel, cont = contLabel;
            size_t bd = brkDepth, cd = contDepth;
            brkDepth = contDepth = cleanups.size();
            brkLabel = n->brkLabel = ++labelCounter;
            contLabel = n->contLabel = ++labelCounter;
            n->then = stmt();
            brkLabel = brk; contLabel = cont;
            brkDepth = bd; contDepth = cd;
            return n;
        }
        if (is("do")) {
            pos++;
            Node* n = newNode(ND_DO, loc);
            int brk = brkLabel, cont = contLabel;
            size_t bd = brkDepth, cd = contDepth;
            brkDepth = contDepth = cleanups.size();
            brkLabel = n->brkLabel = ++labelCounter;
            contLabel = n->contLabel = ++labelCounter;
            n->then = stmt();
            brkLabel = brk; contLabel = cont;
            brkDepth = bd; contDepth = cd;
            if (!consume("while")) err("Do-while statement missing while");
            skip("(");
            n->cond = condExprFull(expr());
            skip(")");
            skip(";");
            return n;
        }
        if (is("goto")) {
            pos++;
            Node* n = newNode(ND_GOTO, loc);
            n->label = getIdent();
            gotos.push_back(n);
            skip(";");
            return n;
        }
        if (is("break")) {
            pos++;
            if (!brkLabel) errorAt(loc, "Misplaced break");
            Node* n = newNode(ND_BREAK, loc);
            n->uniqueLabel = brkLabel;
            skip(";");
            if (g_lang.cxx) if (Node* d = cleanupCalls(brkDepth)) { Node* b = newNode(ND_BLOCK, loc); b->body = {exprStmtNode(d), n}; return b; }
            return n;
        }
        if (is("continue")) {
            pos++;
            if (!contLabel) errorAt(loc, "Misplaced continue");
            Node* n = newNode(ND_CONTINUE, loc);
            n->uniqueLabel = contLabel;
            skip(";");
            if (g_lang.cxx) if (Node* d = cleanupCalls(contDepth)) { Node* b = newNode(ND_BLOCK, loc); b->body = {exprStmtNode(d), n}; return b; }
            return n;
        }
        if (is("asm") || is("_asm") || is("__asm")) return asmStmt();
        if (g_lang.cxx && g_lang.exceptions && is("try")) return tryStmt(false);
        if (cur().kind == TK_IDENT && isAt(pos + 1, ":") && !isTypename(cur())) {
            Node* n = newNode(ND_LABEL, loc);
            n->label = getIdent();
            pos++;
            n->uniqueLabel = ++labelCounter;
            for (Node* l : labels) if (l->label == n->label) errorAt(loc, "Label '%s' is already defined", n->label.c_str());
            labels.push_back(n);
            n->lhs = is("}") ? newNode(ND_BLOCK, loc) : stmt();
            return n;
        }
        if (consume("{")) return compoundStmt(loc);
        return exprStmt();
    }

    // Inline assembly: collected as token lines, assembled by the code generator.
    Node* asmStmt() {
        SrcLoc loc = cur().loc;
        pos++;
        Node* n = newNode(ND_ASM, loc);
        auto readLineToks = [&](bool inBrace) {
            std::vector<Token> line;
            int startLine = cur().loc.line;
            const std::string* f = cur().loc.file;
            while (cur().kind != TK_EOF) {
                if (cur().loc.line != startLine || cur().loc.file != f) break;
                if (is(";")) { pos++; break; }
                if (inBrace && is("}")) break;
                line.push_back(tk[pos++]);
            }
            return line;
        };
        auto lineText = [&](const std::vector<Token>& line) {
            std::string s;
            for (size_t i = 0; i < line.size(); i++) { if (i && line[i].space) s += ' '; s += line[i].text; }
            return s;
        };
        if (consume("{")) {
            while (!consume("}")) {
                if (cur().kind == TK_EOF) errorAt(loc, "Compound statement missing }");
                auto l = readLineToks(true);
                if (!l.empty()) { n->body.push_back(nullptr); n->label += lineText(l) + "\n"; }
            }
        } else {
            auto l = readLineToks(false);
            n->label = lineText(l) + "\n";
        }
        // record C variables referenced by the assembly text
        {
            std::vector<Token> toks = tokenizeBuffer(n->label, loc.file);
            for (auto& t : toks) {
                if (t.kind != TK_IDENT) continue;
                VarScope* sc = findVar(t.text);
                if (sc && sc->var && !sc->var->isPseudoReg) { sc->var->isReferenced = true; n->asmVars.push_back({t.text, sc->var}); }
                else if (sc && sc->enumTy) n->asmConsts.push_back({t.text, sc->enumVal});
            }
        }
        return n;
    }

    void resolveGotos() {
        for (Node* g : gotos) {
            bool found = false;
            for (Node* l : labels) if (l->label == g->label) { g->uniqueLabel = l->uniqueLabel; found = true; break; }
            if (!found) errorAt(g->loc, "Undefined label '%s'", g->label.c_str());
        }
        gotos.clear(); labels.clear();
    }

    // ---------------------------------------------------------- top level
    void applyFuncAttrs(Obj* f, Type* ty, VarAttr* attr) {
        if (attr->ccSet) ty->cc = attr->cc;
        if (attr->isInterrupt) ty->isInterrupt = true;
        if (ty->cc == CALL_PASCAL) f->asmName = toUpper(f->name);
        else f->asmName = "_" + f->name;
    }

    void function(Type* ty, VarAttr* attr, const std::string& name, const SrcLoc& loc) {
        Obj* fn = nullptr;
        auto it = scopes[0].vars.find(name);
        if (it != scopes[0].vars.end() && it->second.var) {
            fn = it->second.var;
            if (!fn->isFunction) errorAt(loc, "'%s' is not a function", name.c_str());
            if (fn->isDefinition && is("{")) errorAt(loc, "Body has already been defined for function '%s'", name.c_str());
            if (!isCompatible(fn->ty, ty) && fn->ty->hasProto && ty->hasProto) errorAt(loc, "Type mismatch in redeclaration of '%s'", name.c_str());
            // prefer prototyped type
            if (ty->hasProto || !fn->ty->hasProto || is("{")) {
                Type* old = fn->ty;
                if (!ty->hasProto && old->hasProto && is("{")) { /* keep proto for K&R def */ }
                else fn->ty = ty;
                if (old->cc == CALL_PASCAL && !attr->ccSet) fn->ty->cc = CALL_PASCAL;
                if (old->isInterrupt) fn->ty->isInterrupt = true;
            }
        } else {
            fn = newGVar(name, ty);
            fn->isFunction = true;
            prog->globals.push_back(fn);
        }
        fn->loc = loc;
        if (attr->isStatic) fn->isStatic = true;
        applyFuncAttrs(fn, fn->ty, attr);
        if (attr->isStatic) fn->asmName = strfmt("@%s@%s", modName.c_str(), name.c_str());
        if (consume(";")) { fn->isExtern = !fn->isDefinition; return; }

        // K&R parameter declarations
        Type* defTy = ty;
        std::map<std::string, Type*> krTypes;
        bool kr = !ty->hasProto && !ty->paramNames.empty();
        if (!ty->hasProto) {
            while (!is("{")) {
                VarAttr pa;
                Type* bt = declspec(&pa);
                bool first = true;
                while (!consume(";")) {
                    if (!first) skip(",");
                    first = false;
                    std::string pn;
                    Type* pt = declarator(bt, &pn, &pa);
                    if (std::find(ty->paramNames.begin(), ty->paramNames.end(), pn) == ty->paramNames.end())
                        errorAt(prevLoc(), "'%s' is not a parameter", pn.c_str());
                    if (pt->kind == TY_ARRAY) pt = pointerTo(pt->base);
                    else if (pt->kind == TY_FUNC) pt = pointerTo(pt);
                    krTypes[pn] = pt;
                }
            }
        }

        fn->isDefinition = true;
        fn->isExtern = false;
        curFn = fn;
        g_curFunction = name;
        std::vector<Obj*> locals;
        curLocals = &locals;
        enterScope();
        // hidden struct-return pointer
        if (isAgg(ty->base)) fn->structRetPtr = newLVar("", pointerTo(ty->base));
        for (size_t i = 0; i < defTy->paramNames.size(); i++) {
            Type* pt;
            if (kr) {
                auto k = krTypes.find(defTy->paramNames[i]);
                pt = k == krTypes.end() ? tyInt : k->second;
                if (pt->kind == TY_FLOAT) pt = tyDouble;  // K&R: float params arrive as double
            } else pt = defTy->params[i];
            if (defTy->paramNames[i].empty()) {
                Obj* p = newLVar("", pt);
                p->isParam = true;
                fn->params.push_back(p);
                continue;
            }
            Obj* p = newLVar(defTy->paramNames[i], pt);
            p->isParam = true;
            fn->params.push_back(p);
        }
        if (kr && !fn->ty->hasProto) {
            // record the parameter types so callers in later code can see them (no prototype though)
            fn->ty->params.clear();
            for (Obj* p : fn->params) fn->ty->params.push_back(p->ty);
        }
        skip("{");
        Node* body = compoundStmt(loc);
        fn->endLoc = tk[pos - 1].loc;
        addType(body);
        leaveScope();
        resolveGotos();
        fn->body = body;
        fn->locals = locals;
        curLocals = nullptr;
        curFn = nullptr;
        g_curFunction.clear();
    }

    void globalVariable(Type* bt, VarAttr* attr, std::string name, Type* ty, SrcLoc nloc) {
        bool first = true;
        for (;;) {
            if (!first) {
                if (!consume(",")) break;
                ty = declarator(bt, &name, attr, &nloc);
            }
            first = false;
            if (name.empty()) errorAt(nloc, "Declaration syntax error");
            if (ty->kind == TY_FUNC) {
                // prototype in a declaration list
                VarAttr a2 = *attr;
                auto it = scopes[0].vars.find(name);
                if (it == scopes[0].vars.end() || !it->second.var) {
                    Obj* f = newGVar(name, ty);
                    f->isFunction = true; f->isExtern = true; f->loc = nloc;
                    applyFuncAttrs(f, ty, &a2);
                    if (attr->isStatic) { f->isStatic = true; f->asmName = strfmt("@%s@%s", modName.c_str(), name.c_str()); }
                    prog->globals.push_back(f);
                } else if (ty->hasProto) {
                    Obj* f = it->second.var;
                    if (f->ty->hasProto && !isCompatible(f->ty, ty)) errorAt(nloc, "Type mismatch in redeclaration of '%s'", name.c_str());
                    CallConv cc = f->ty->cc;
                    f->ty = ty;
                    if (!attr->ccSet) ty->cc = cc;
                    applyFuncAttrs(f, ty, &a2);
                    if (f->isStatic || attr->isStatic) { f->isStatic = true; f->asmName = strfmt("@%s@%s", modName.c_str(), name.c_str()); }
                }
                continue;
            }
            if (ty->kind == TY_VOID) errorAt(nloc, "Variable '%s' cannot be void", name.c_str());
            Obj* v = nullptr;
            auto it = scopes[0].vars.find(name);
            if (it != scopes[0].vars.end() && it->second.var) {
                v = it->second.var;
                if (v->isFunction) errorAt(nloc, "Multiple declaration for '%s'", name.c_str());
                if (v->ty->kind == TY_ARRAY && ty->kind == TY_ARRAY && v->ty->arrayLen < 0) v->ty = ty;
            } else {
                v = newGVar(name, ty);
                v->loc = nloc;
                prog->globals.push_back(v);
            }
            if (attr->isStatic) { v->isStatic = true; v->asmName = strfmt("@%s@%s", modName.c_str(), name.c_str()); }
            if (consume("=")) {
                if (v->hasInit) errorAt(nloc, "Variable '%s' is initialized more than once", name.c_str());
                v->isExtern = false;
                v->isDefinition = true;
                v->isTentative = false;
                gvarInitializer(v);
                continue;
            }
            if (attr->isExtern) { if (!v->isDefinition) v->isExtern = true; continue; }
            if (!v->isDefinition) {
                v->isDefinition = true;
                v->isExtern = false;
                v->isTentative = !attr->isStatic;
            }
        }
        if (!is(";")) errorAt(prevLoc(), "Declaration missing ;");
        skip(";");
    }

#include "cxx_base.inc"
#include "cxx_class.inc"
#include "cxx_object.inc"
#include "cxx_expr.inc"
#include "cxx_stmt.inc"
#include "cxx_template.inc"
#include "cxx_pexpr.inc"
#include "cxx_except.inc"

public:
    Program* run() {
        enterScope();
        if (g_lang.cxx) {
            // implicitly declared: void *operator new(size_t); void operator delete(void *);
            VarAttr a;
            Type* nt = funcType(pointerTo(tyVoid)); nt->hasProto = true; nt->params.push_back(tySizeT); nt->paramNames.push_back("");
            declareFunction("operator new", nt, &a, SrcLoc());
            Type* dt = funcType(tyVoid); dt->hasProto = true; dt->params.push_back(pointerTo(tyVoid)); dt->paramNames.push_back("");
            declareFunction("operator delete", dt, &a, SrcLoc());
        }
        // pseudo registers are handled in primary()
        while (cur().kind != TK_EOF) {
            if (consume(";")) continue;
            if (pragmaPack()) continue;
            if (pragmaStartup()) continue;
            if (is("asm") || is("_asm") || is("__asm")) err("Inline assembly is only supported inside functions");
            if (g_lang.cxx) {
                if (is("extern") && peekTok().kind == TK_STR && isAt(pos + 2, "{")) { pos += 3; externCDepth++; blockKinds.push_back('C'); continue; }
                if (!blockKinds.empty() && consume("}")) {
                    char k = blockKinds.back();
                    blockKinds.pop_back();
                    if (k == 'C') externCDepth--; else closeNamespace();
                    continue;
                }
                if (is("template")) { templateDecl(); continue; }
                if (g_lang.bc5 && is("namespace")) { namespaceDecl(); continue; }
                if (g_lang.bc5 && is("using")) { usingDecl(); continue; }
            }
            VarAttr attr;
            SrcLoc loc = cur().loc;
            bool hadType = isTypename(cur());
            Type* bt = declspec(&attr);
            if (g_lang.cxx) {
                if (!hadType && !attr.noType && cur().kind != TK_IDENT && !is("*") && !is("(") && !is("~") && !is("::") && !is("&")) err("Declaration syntax error");
                if (attr.isTypedef) { parseTypedef(bt, &attr); continue; }
                if (consume(";")) continue;
                cxxTopLevel(bt, &attr);
                continue;
            }
            if (!hadType && cur().kind != TK_IDENT && !is("*") && !is("(")) err("Declaration syntax error");
            if (attr.isTypedef) { parseTypedef(bt, &attr); continue; }
            if (consume(";")) continue; // struct/enum declaration only
            std::string name;
            SrcLoc nloc = cur().loc;
            Type* ty = declarator(bt, &name, &attr, &nloc);
            if (ty->kind == TY_FUNC && (is("{") || (!ty->hasProto && !is(";") && !is(",") && !is("=")))) {
                if (name.empty()) errorAt(nloc, "Declaration syntax error");
                function(ty, &attr, name, nloc);
                continue;
            }
            if (ty->kind == TY_FUNC && is(";")) {
                function(ty, &attr, name, nloc);
                continue;
            }
            globalVariable(bt, &attr, name, ty, nloc);
            (void)loc;
        }
        finishStartupPragmas();
        finishInitFn();
        // tentative arrays with unknown size become 1 element
        for (Obj* v : prog->globals) {
            if (!v->isFunction && v->isDefinition && v->ty->kind == TY_ARRAY && v->ty->arrayLen < 0) v->ty = arrayOf(v->ty->base, 1);
        }
        return prog;
    }
};

} // namespace



Program* parseProgram(std::vector<Token>& toks, const std::string& moduleName) {
    Program* p = new Program();
    p->moduleName = moduleName;
    Parser ps(toks, p);
    ps.modName = moduleName;
    Program* r = ps.run();
    return r;
}
