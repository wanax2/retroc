// cxx_base.inc - C++ front end, part 1: types, names, mangling, class member lookup.
// Included inside class Parser (parse.cpp).  C++ is lowered to the C syntax tree the
// code generators already understand, the way cfront did it.

    struct TempD { Obj* obj; Node* dtor; };
    std::vector<TempD> tempDtors;              // temporaries of the current full expression
    std::vector<std::vector<Node*>> cleanups;  // destructor calls per open block (in construction order)

    // ---------------------------------------------------------- references and classes
    Type* refTo(Type* t) {
        Type* p = copyType(pointerTo(t));
        p->isRef = true;
        return p;
    }
    static bool isClassName(ClassInfo* c, const std::string& n) { return n == c->name || (c->tmpl && n == c->tmpl->name); }
    static bool isRefTy(Type* t) { return t && t->kind == TY_PTR && t->isRef; }
    static ClassInfo* classOf(Type* t) {
        if (!t) return nullptr;
        if (isRefTy(t)) t = t->base;
        return (t->kind == TY_STRUCT || t->kind == TY_UNION) ? t->cls : nullptr;
    }
    // value of a reference-typed expression: the referenced lvalue
    Node* derefRef(Node* n) {
        addType(n);
        if (isRefTy(n->ty)) {
            Node* d = newUnary(ND_DEREF, n, n->loc);
            addType(d);
            return d;
        }
        return n;
    }
    Type* stripConstCopy(Type* t) { return t; }

    // pointer of the data model's default size to class/obj type
    Type* ptrTo(Type* t) { return pointerTo(t); }

    Node* addrOf(Node* lv) {
        addType(lv);
        Node* n = newUnary(ND_ADDR, lv, lv->loc);
        addType(n);
        return n;
    }
    Node* derefP(Node* p) {
        addType(p);
        Node* n = newUnary(ND_DEREF, p, p->loc);
        addType(n);
        return n;
    }
    // p + off bytes, result of type rt (pointer)
    Node* ptrOffset(Node* p, int off, Type* rt) {
        addType(p);
        if (!p->ty) err("Internal: untyped pointer");
        if (off == 0) return newCast(p, rt);
        Type* cp = pointerTo(tyChar, p->ty->kind == TY_PTR ? p->ty->pm : PM_DEFAULT);
        if (p->ty->kind == TY_PTR && p->ty->size == 4 && !g_target.win64) cp = pointerTo(tyChar, p->ty->pm == PM_HUGE ? PM_HUGE : PM_FAR);
        Node* c = newCast(p, cp);
        Node* a = newAdd(c, newNum(off, p->loc), p->loc);
        return newCast(a, rt);
    }
    Node* comma(Node* a, Node* b) {
        if (!a) return b;
        if (!b) return a;
        Node* n = newBinary(ND_COMMA, a, b, b->loc);
        return n;
    }
    Node* exprStmtNode(Node* e) { Node* s = newNode(ND_EXPR_STMT, e->loc); s->lhs = e; return s; }

    Obj* newTemp(Type* ty) {
        if (!curLocals) err("Internal: temporary outside function");
        return newLVar("", ty);
    }

    // ---------------------------------------------------------- name mangling (Borland style)
    static std::string mangleOpName(const std::string& op) {
        static const std::map<std::string, std::string> m = {
            {"+", "add"}, {"-", "sub"}, {"*", "mul"}, {"/", "div"}, {"%", "mod"}, {"^", "xor"}, {"&", "and"}, {"|", "or"},
            {"~", "not"}, {"!", "lnot"}, {"=", "asg"}, {"<", "lss"}, {">", "gtr"}, {"+=", "rplu"}, {"-=", "rmin"},
            {"*=", "rmul"}, {"/=", "rdiv"}, {"%=", "rmod"}, {"^=", "rxor"}, {"&=", "rand"}, {"|=", "ror"},
            {"<<", "lsh"}, {">>", "rsh"}, {">>=", "rrsh"}, {"<<=", "rlsh"}, {"==", "eql"}, {"!=", "neq"},
            {"<=", "leq"}, {">=", "geq"}, {"&&", "land"}, {"||", "lor"}, {"++", "inc"}, {"--", "dec"},
            {",", "coma"}, {"->*", "arwm"}, {"->", "arow"}, {"()", "call"}, {"[]", "subs"}, {"new", "new"},
            {"delete", "dele"}, {"new[]", "nwa"}, {"delete[]", "dla"}};
        auto it = m.find(op);
        return it == m.end() ? "op" : it->second;
    }
    std::string mangleType(Type* t) {
        std::string s;
        if (t->isConst) s += "x";
        if (isRefTy(t)) return s + "r" + mangleType(t->base);
        switch (t->kind) {
        case TY_VOID: return s + "v";
        case TY_CHAR: return s + (t->isUnsigned ? "uc" : (t->tag == "signed" ? "zc" : "c"));
        case TY_SHORT: return s + (t->isUnsigned ? "us" : "s");
        case TY_INT: return s + (t->isUnsigned ? "ui" : "i");
        case TY_LONG: return s + (t->isUnsigned ? "ul" : "l");
        case TY_LLONG: return s + (t->isUnsigned ? "uj" : "j");
        case TY_FLOAT: return s + "f";
        case TY_DOUBLE: return s + "d";
        case TY_LDOUBLE: return s + "g";
        case TY_ENUM: case TY_STRUCT: case TY_UNION: {
            std::string n = t->cls ? t->cls->qname : t->tag;
            std::string r;
            size_t st = 0;
            for (;;) {
                size_t e = n.find("::", st);
                std::string part = n.substr(st, e == std::string::npos ? std::string::npos : e - st);
                r += std::to_string(part.size()) + part;
                if (e == std::string::npos) break;
                r += "@";
                st = e + 2;
            }
            return s + r;
        }
        case TY_PTR:
            if (!g_target.win64 && t->size == 4) return s + (t->pm == PM_HUGE ? "h" : "n") + "p" + mangleType(t->base);
            return s + "p" + mangleType(t->base);
        case TY_ARRAY: return s + "a" + std::to_string(t->arrayLen) + "$" + mangleType(t->base);
        case TY_FUNC: return s + "q" + mangleParams(t) + "$" + mangleType(t->base);
        }
        return s + "?";
    }
    std::string mangleParams(Type* f) {
        std::string s;
        size_t first = f->isMethod ? 1 : 0;
        if (f->params.size() <= first && !f->variadic) return "v";
        for (size_t i = first; i < f->params.size(); i++) s += mangleType(f->params[i]);
        if (f->variadic) s += "e";
        return s;
    }
    // qual: "A::B" (may be empty), name: plain / operator / $ctor / $dtor
    std::string mangleFn(const std::string& qual, const std::string& name, Type* f, bool constFn) {
        std::string r = "@";
        if (!qual.empty()) {
            size_t st = 0;
            for (;;) {
                size_t e = qual.find("::", st);
                r += qual.substr(st, e == std::string::npos ? std::string::npos : e - st) + "@";
                if (e == std::string::npos) break;
                st = e + 2;
            }
        }
        if (name == "$ctor") r += "$bctr";
        else if (name == "$dtor") r += "$bdtr";
        else if (name.compare(0, 8, "operator") == 0) {
            std::string op = name.substr(8);
            while (!op.empty() && op[0] == ' ') op.erase(0, 1);
            if (name == "operator $conv") r += "$o" + mangleType(f->base);
            else r += "$b" + mangleOpName(op);
        } else r += name;
        r += "$q";
        if (constFn) r += "x";
        r += mangleParams(f);
        return r;
    }
    std::string mangleVar(const std::string& qual, const std::string& name) {
        if (qual.empty()) return "_" + name;
        std::string r = "@";
        size_t st = 0;
        for (;;) {
            size_t e = qual.find("::", st);
            r += qual.substr(st, e == std::string::npos ? std::string::npos : e - st) + "@";
            if (e == std::string::npos) break;
            st = e + 2;
        }
        return r + name;
    }

    // ---------------------------------------------------------- signatures
    // same parameter list (overload identity); ignores top-level const of value params
    bool sameParams(Type* a, Type* b) {
        size_t fa = a->isMethod ? 1 : 0, fb = b->isMethod ? 1 : 0;
        if (a->params.size() - fa != b->params.size() - fb || a->variadic != b->variadic) return false;
        for (size_t i = 0; i < a->params.size() - fa; i++)
            if (!sameType(a->params[i + fa], b->params[i + fb])) return false;
        return true;
    }
    // same type, ignoring const at every level (C-style compatibility checks)
    bool sameTypeNoConst(Type* a, Type* b) {
        if (a == b) return true;
        if (a->kind != b->kind) return false;
        if (a->kind == TY_PTR) return a->size == b->size && sameTypeNoConst(a->base, b->base);
        if (a->kind == TY_ARRAY) return sameTypeNoConst(a->base, b->base);
        bool ca = a->isConst, cb = b->isConst;
        a->isConst = b->isConst = false;
        bool r = sameType(a, b);
        a->isConst = ca; b->isConst = cb;
        return r;
    }
    bool sameType(Type* a, Type* b) {
        if (a == b) return true;
        if (a->kind != b->kind || isRefTy(a) != isRefTy(b)) return false;
        switch (a->kind) {
        case TY_CHAR: case TY_SHORT: case TY_INT: case TY_LONG: case TY_LLONG:
            return a->isUnsigned == b->isUnsigned && (a->kind != TY_CHAR || a->tag == b->tag);
        case TY_FLOAT: case TY_DOUBLE: case TY_LDOUBLE: case TY_VOID: return true;
        case TY_PTR: return a->size == b->size && a->base->isConst == b->base->isConst && sameType(a->base, b->base);
        case TY_ARRAY: return sameType(a->base, b->base);
        case TY_FUNC:
            if (!sameType(a->base, b->base)) return false;
            if (a->params.size() != b->params.size() || a->variadic != b->variadic) return false;
            for (size_t i = 0; i < a->params.size(); i++) if (!sameType(a->params[i], b->params[i])) return false;
            return true;
        case TY_STRUCT: case TY_UNION: return a->cls && a->cls == b->cls;
        case TY_ENUM: return a == b || (!a->tag.empty() && a->tag == b->tag);
        }
        return false;
    }

    // ---------------------------------------------------------- class member lookup
    struct LookupResult {
        bool found = false;
        bool ambiguous = false;
        int offset = 0;                  // offset of the owner subobject (relative to viaVBase if set)
        ClassInfo* viaVBase = nullptr;   // the owner is reached through this virtual base
        ClassInfo* owner = nullptr;
        Member* member = nullptr;        // data member
        std::vector<Method*> methods;    // member functions
        VarScope* stat = nullptr;        // static member / nested type / enum constant
        std::vector<ClassInfo*> path;    // classes from the starting class down to the owner
    };

    bool lookupInClass(ClassInfo* c, const std::string& name, LookupResult& r, int off = 0) {
        // own members first
        for (auto& m : c->ty->members) {
            if (m.isBase || m.isVBase) continue;
            if (m.name.empty() && isAgg(m.ty) && !m.ty->cls) {
                int extra = 0;
                if (Member* mm = findMember(m.ty, name, &extra)) {
                    Member* nm = new Member(*mm);
                    nm->offset += m.offset + extra;
                    r.found = true; r.owner = c; r.offset = off; r.member = nm; r.path = {c};
                    return true;
                }
                continue;
            }
            if (m.name == name) { r.found = true; r.owner = c; r.offset = off; r.member = &m; r.path = {c}; return true; }
        }
        bool any = false;
        for (Method* m : c->methods) if (m->name == name) { r.methods.push_back(m); any = true; }
        if (any) { r.found = true; r.owner = c; r.offset = off; r.path = {c}; return true; }
        auto it = c->names.find(name);
        if (it != c->names.end()) { r.found = true; r.owner = c; r.offset = off; r.stat = it->second; r.path = {c}; return true; }
        // bases
        LookupResult best;
        for (auto& b : c->bases) {
            LookupResult sub;
            if (!lookupInClass(b.cls, name, sub, b.isVirtual ? 0 : off + b.offset)) continue;
            if (b.isVirtual && !sub.viaVBase) sub.viaVBase = b.cls;
            sub.path.insert(sub.path.begin(), c);
            if (!best.found) { best = sub; continue; }
            // the same static entity (or the same virtual base subobject) reached twice is not ambiguous
            if (sub.stat && sub.stat == best.stat) continue;
            bool sameSub = sub.offset == best.offset && sub.viaVBase == best.viaVBase;
            if (!sub.methods.empty() && !best.methods.empty() && sub.methods[0] == best.methods[0] && sameSub) continue;
            if (sub.member && best.member && sub.member == best.member && sameSub) continue;
            if (sub.methods.size() && best.methods.size() && sub.methods[0]->isStatic && sub.methods[0] == best.methods[0]) continue;
            // dominance: a name in a class derived from a (virtual) base hides the base's name
            if (sub.owner != best.owner && (sub.viaVBase || best.viaVBase)) {
                if (isBaseOf(sub.owner, best.owner)) continue;
                if (isBaseOf(best.owner, sub.owner)) { best = sub; continue; }
            }
            best.ambiguous = true;
        }
        if (best.found) { r = best; return true; }
        return false;
    }

    // where base class 'to' lies inside 'from': static offset, or offset inside a virtual base
    struct BasePath { bool ok = false; ClassInfo* vbase = nullptr; int offset = 0; int count = 0; };
    void findBase(ClassInfo* from, ClassInfo* to, int off, ClassInfo* vb, BasePath& r) {
        if (from == to) {
            if (!r.ok) { r.ok = true; r.vbase = vb; r.offset = off; }
            else if (!(r.vbase && r.vbase == vb && r.offset == off)) r.count++;
            return;
        }
        for (auto& b : from->bases) {
            if (b.isVirtual) findBase(b.cls, to, 0, b.cls, r);
            else findBase(b.cls, to, off + b.offset, vb, r);
        }
    }
    BasePath basePath(ClassInfo* from, ClassInfo* to) {
        BasePath r;
        findBase(from, to, 0, nullptr, r);
        return r;
    }
    bool baseOffset(ClassInfo* from, ClassInfo* to, int* off) {
        BasePath r = basePath(from, to);
        *off = r.offset;
        return r.ok;
    }
    bool isBaseOf(ClassInfo* base, ClassInfo* derived) {
        int o;
        return derived && base && baseOffset(derived, base, &o);
    }

    // VarScope for a name looked up inside a class scope (member function bodies, class bodies)
    VarScope* classLookupName(ClassInfo* c, const std::string& name) {
        LookupResult r;
        if (!lookupInClass(c, name, r)) return nullptr;
        if (r.stat) return r.stat;
        VarScope* v = new VarScope();
        v->memberOf = c;
        return v;
    }
