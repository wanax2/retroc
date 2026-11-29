// cxx_object.inc - C++ front end, part 3: construction, destruction, special member functions,
// virtual tables and thunks.

    // ---------------------------------------------------------- what a class needs
    bool memberNeeds(Type* t, int what) {
        while (t->kind == TY_ARRAY) t = t->base;
        ClassInfo* c = (t->kind == TY_STRUCT || t->kind == TY_UNION) ? t->cls : nullptr;
        if (!c) return false;
        switch (what) {
        case 0: return needsCtor(c);
        case 1: return needsDtor(c);
        case 2: return needsCopy(c);
        default: return needsAssign(c);
        }
    }
    bool needsCtor(ClassInfo* c) {
        if (c->userCtor || c->vptrOffset >= 0 || c->hasVBases) return true;
        for (auto& b : c->bases) if (needsCtor(b.cls)) return true;
        for (auto& m : c->ty->members) if (!m.isBase && !m.isVBase && memberNeeds(m.ty, 0)) return true;
        return false;
    }
    bool needsDtor(ClassInfo* c) {
        if (c->userDtor) return true;
        for (auto& b : c->bases) if (needsDtor(b.cls)) return true;
        for (auto& m : c->ty->members) if (!m.isBase && !m.isVBase && memberNeeds(m.ty, 1)) return true;
        return false;
    }
    bool needsCopy(ClassInfo* c) {
        if (c->userCopyCtor || c->vptrOffset >= 0 || c->hasVBases) return true;
        for (auto& b : c->bases) if (needsCopy(b.cls)) return true;
        for (auto& m : c->ty->members) if (!m.isBase && !m.isVBase && memberNeeds(m.ty, 2)) return true;
        return false;
    }
    bool needsAssign(ClassInfo* c) {
        if (c->userAssign || c->vptrOffset >= 0 || c->hasVBases) return true;
        for (auto& b : c->bases) if (needsAssign(b.cls)) return true;
        for (auto& m : c->ty->members) if (!m.isBase && !m.isVBase && memberNeeds(m.ty, 3)) return true;
        return false;
    }

    // ---------------------------------------------------------- building calls
    Node* mkCallExpr(Node* fnExpr, Type* fty, std::vector<Node*> args, const SrcLoc& loc) {
        Node* n = newNode(ND_FUNCALL, loc);
        n->fn = fnExpr;
        n->funcTy = fty;
        n->args = args;
        n->ty = fty->base;
        if (isAgg(n->ty)) {
            n->retBuf = newTemp(n->ty);
            if (ClassInfo* rc = n->ty->cls) if (needsDtor(rc)) addTempDtor(n->retBuf);
        }
        return n;
    }
    Node* mkCall(Obj* fn, std::vector<Node*> args, const SrcLoc& loc) {
        Node* f = newVarNode(fn, loc);
        Node* c = mkCallExpr(f, fn->ty, args, loc);
        // a call returning a reference yields the referenced lvalue
        return isRefTy(c->ty) ? derefRef(c) : c;
    }
    Obj* runtimeFn(const std::string& cname, Type* ret, std::vector<Type*> params, bool cxxName = false, const std::string& mangled = "") {
        std::string key = cxxName ? mangled : "_" + cname;
        auto it = runtimeFns.find(key);
        if (it != runtimeFns.end()) return it->second;
        Type* ft = funcType(ret);
        ft->hasProto = true;
        ft->params = params;
        ft->paramNames.assign(params.size(), "");
        ft->isFarFunc = g_model.farCode;
        Obj* f = new Obj();
        f->name = cname;
        f->asmName = key;
        f->ty = ft;
        f->isFunction = true;
        f->isExtern = true;
        prog->globals.push_back(f);
        runtimeFns[key] = f;
        return f;
    }
    std::map<std::string, Obj*> runtimeFns;

    Obj* thisParam() {
        if (!curFn || !curFn->method || curFn->method->isStatic) return nullptr;
        return curFn->params.empty() ? nullptr : curFn->params[0];
    }
    Node* thisNode(const SrcLoc& loc) {
        Obj* t = thisParam();
        if (!t) errorAt(loc, "'this' can only be used within a member function");
        return newVarNode(t, loc);
    }

    // address of the base subobject 'to' of the object at pointer 'p' (class 'from'), p not null
    Node* toBasePtr(Node* p, ClassInfo* from, ClassInfo* to, const SrcLoc& loc) {
        addType(p);
        if (from == to) return p;
        BasePath bp = basePath(from, to);
        if (!bp.ok) errorAt(loc, "'%s' is not a base of '%s'", to->qname.c_str(), from->qname.c_str());
        if (bp.count) errorAt(loc, "Ambiguous base class '%s'", to->qname.c_str());
        Type* rt = pointerTo(to->ty, p->ty && p->ty->kind == TY_PTR && p->ty->size == 4 && !g_target.win64 ? PM_FAR : PM_DEFAULT);
        if (bp.vbase) {
            Node* vp = vbasePtrOf(derefP(p), from, bp.vbase, loc);
            return ptrOffset(vp, bp.offset, rt);
        }
        return ptrOffset(p, bp.offset, rt);
    }
    // pointer to virtual base vb of object lvalue 'obj' (class c), read from the hidden pointer member
    Node* vbasePtrOf(Node* obj, ClassInfo* c, ClassInfo* vb, const SrcLoc& loc) {
        for (auto& m : c->ty->members) {
            if (m.name == "$vb_" + vb->qname) {
                Node* n = newUnary(ND_MEMBER, obj, loc);
                n->member = &m;
                addType(n);
                return n;
            }
        }
        errorAt(loc, "Internal: no virtual base pointer for '%s' in '%s'", vb->qname.c_str(), c->qname.c_str());
    }
    // lvalue of the subobject a member lookup found (owner part of 'obj')
    Node* ownerLvalue(Node* obj, ClassInfo* c, const LookupResult& r, const SrcLoc& loc) {
        Node* base = obj;
        if (r.viaVBase) base = derefP(vbasePtrOf(obj, c, r.viaVBase, loc));
        return base;
    }
    Node* memberLvalue(Node* obj, ClassInfo* c, const LookupResult& r, const SrcLoc& loc) {
        Node* base = ownerLvalue(obj, c, r, loc);
        Member* m = new Member(*r.member);
        m->offset += r.offset;
        Node* n = newUnary(ND_MEMBER, base, loc);
        n->member = m;
        addType(n);
        return derefRef(n);
    }
    // pointer to the owner subobject (class r.owner) of 'obj'
    Node* ownerPtr(Node* obj, ClassInfo* c, const LookupResult& r, const SrcLoc& loc) {
        Node* base = ownerLvalue(obj, c, r, loc);
        Node* p = addrOf(base);
        return ptrOffset(p, r.offset, pointerTo(r.owner->ty, p->ty->size == 4 && !g_target.win64 ? PM_FAR : PM_DEFAULT));
    }

    // ---------------------------------------------------------- functions built by the compiler
    struct FnState { Obj* fn; std::vector<Obj*>* locals; std::vector<Scope> scopes; std::vector<std::vector<Node*>> cleanups; std::vector<Obj*> temps; std::vector<TempD> tempDtors; int brk, cont; Node* sw; std::vector<Node*> gotos, labels; };
    std::vector<std::vector<Obj*>*> ownedLocals;
    FnState saveFn() {
        FnState s{curFn, curLocals, {}, cleanups, {}, tempDtors, brkLabel, contLabel, curSwitch, gotos, labels};
        return s;
    }
    void restoreFn(FnState& s) {
        curFn = s.fn; curLocals = s.locals; cleanups = s.cleanups; tempDtors = s.tempDtors;
        brkLabel = s.brk; contLabel = s.cont; curSwitch = s.sw; gotos = s.gotos; labels = s.labels;
    }
    // start the body of function fn: creates the parameter objects from fn->ty
    void beginFn(Obj* fn) {
        curFn = fn;
        fn->params.clear();
        auto* locals = new std::vector<Obj*>();
        curLocals = locals;
        cleanups.clear();
        tempDtors.clear();
        brkLabel = contLabel = 0;
        curSwitch = nullptr;
        gotos.clear(); labels.clear();
        enterScope();
        Type* ty = fn->ty;
        if (isAgg(ty->base)) fn->structRetPtr = newLVar("", pointerTo(ty->base));
        for (size_t i = 0; i < ty->params.size(); i++) {
            std::string pn = i < ty->paramNames.size() ? ty->paramNames[i] : "";
            Obj* p = newLVar(pn, ty->params[i]);
            p->isParam = true;
            fn->params.push_back(p);
        }
    }
    void endFn(Obj* fn, Node* body) {
        if (pos > 0 && tk[pos - 1].text == "}") fn->endLoc = tk[pos - 1].loc;
        leaveScope();
        resolveGotos();
        addType(body);
        fn->body = body;
        fn->locals = *curLocals;
        fn->isDefinition = true;
        fn->isExtern = false;
    }
    // module-local name for compiler-generated and inline functions
    void makeLocalFn(Obj* f) {
        if (f->asmName.compare(0, modName.size() + 2, "@" + modName + "@") != 0)
            f->asmName = "@" + modName + "@" + (f->asmName[0] == '@' ? f->asmName.substr(1) : f->asmName);
        f->isStatic = true;
    }

    Method* newImplicitMethod(ClassInfo* c, const std::string& name, Type* sig) {
        Method* m = new Method();
        m->name = name; m->sig = sig; m->owner = c; m->implicit = true; m->isInline = true;
        m->isCtor = name == "$ctor";
        m->isDtor = name == "$dtor";
        m->fn = makeMethodObj(c, m);
        makeLocalFn(m->fn);
        c->methods.push_back(m);
        return m;
    }

    // implicit default constructor (generated on first use)
    Method* implicitDefaultCtor(ClassInfo* c) {
        for (Method* m : c->methods) if (m->isCtor && m->implicit && m->sig->params.empty()) return m;
        Type* sig = funcType(tyVoid);
        sig->hasProto = true;
        Method* m = newImplicitMethod(c, "$ctor", sig);
        FnState st = saveFn();
        beginFn(m->fn);
        Node* body = newNode(ND_BLOCK, c->ty->loc);
        body->body.push_back(exprStmtOrNull(ctorPrologue(c, {}, c->ty->loc)));
        endFn(m->fn, body);
        restoreFn(st);
        return m;
    }
    void addMostDerivedParam(Type* sig) {
        sig->params.push_back(tyInt);
        sig->paramNames.push_back("$most");
        if (!sig->defaultArgs.empty()) sig->defaultArgs.push_back({0, 0});
    }
    Node* exprStmtOrNull(Node* e) { if (!e) return newNode(ND_BLOCK, SrcLoc()); return exprStmtNode(e); }

    // implicit copy constructor: memberwise copy
    Method* implicitCopyCtor(ClassInfo* c) {
        for (Method* m : c->methods) if (m->isCtor && m->implicit && m->sig->params.size() >= 1) return m;
        Type* sig = funcType(tyVoid);
        sig->hasProto = true;
        sig->params.push_back(refTo(c->ty));
        sig->paramNames.push_back("$src");
        Method* m = newImplicitMethod(c, "$ctor", sig);
        FnState st = saveFn();
        beginFn(m->fn);
        SrcLoc loc = c->ty->loc;
        Node* self = derefP(newVarNode(m->fn->params[0], loc));
        Node* src = derefP(newVarNode(m->fn->params[1], loc));
        Node* e = nullptr;
        Obj* most = c->hasVBases ? m->fn->params[2] : nullptr;
        // virtual bases (most derived only)
        if (c->hasVBases) {
            Node* vb = nullptr;
            vb = comma(vb, setVBasePtrs(c, addrOf(self), loc));
            for (auto& v : c->vbaseObjs) {
                Node* dst = vbaseObjPtr(addrOf(self), c, v.first, loc);
                Node* s = derefP(toBasePtr(addrOf(src), c, v.first, loc));
                vb = comma(vb, copyConstructAt(dst, v.first, s, loc, true));
            }
            if (vb) e = comma(e, condExpr(newVarNode(most, loc), vb, loc));
        }
        for (auto& b : c->bases) {
            if (b.isVirtual) continue;
            Node* dst = ptrOffset(addrOf(self), b.offset, pointerTo(b.cls->ty));
            Node* s = derefP(ptrOffset(addrOf(src), b.offset, pointerTo(b.cls->ty)));
            e = comma(e, copyConstructAt(dst, b.cls, s, loc, false));
        }
        e = comma(e, setVptrs(c, addrOf(self), most ? newVarNode(most, loc) : nullptr, loc));
        e = comma(e, memberwise(c, self, src, false, loc));
        Node* body = newNode(ND_BLOCK, loc);
        body->body.push_back(exprStmtOrNull(e));
        endFn(m->fn, body);
        restoreFn(st);
        return m;
    }

    // implicit operator=: memberwise assignment
    Method* implicitAssign(ClassInfo* c) {
        for (Method* m : c->methods) if (m->name == "operator=" && m->implicit) return m;
        Type* sig = funcType(refTo(c->ty));
        sig->hasProto = true;
        sig->params.push_back(refTo(c->ty));
        sig->paramNames.push_back("$src");
        Method* m = newImplicitMethod(c, "operator=", sig);
        FnState st = saveFn();
        beginFn(m->fn);
        SrcLoc loc = c->ty->loc;
        Node* self = derefP(newVarNode(m->fn->params[0], loc));
        Node* src = derefP(newVarNode(m->fn->params[1], loc));
        Node* e = nullptr;
        for (auto& b : c->bases) {
            if (b.isVirtual) continue;
            Node* d = derefP(ptrOffset(addrOf(self), b.offset, pointerTo(b.cls->ty)));
            Node* s = derefP(ptrOffset(addrOf(src), b.offset, pointerTo(b.cls->ty)));
            e = comma(e, assignObject(d, s, b.cls, loc));
        }
        for (auto& v : c->vbaseObjs) {
            Node* d = derefP(toBasePtr(addrOf(self), c, v.first, loc));
            Node* s = derefP(toBasePtr(addrOf(src), c, v.first, loc));
            e = comma(e, assignObject(d, s, v.first, loc));
        }
        e = comma(e, memberwise(c, self, src, true, loc));
        Node* body = newNode(ND_BLOCK, loc);
        if (e) body->body.push_back(exprStmtNode(e));
        Node* r = newNode(ND_RETURN, loc);
        r->lhs = newVarNode(m->fn->params[0], loc);
        body->body.push_back(r);
        endFn(m->fn, body);
        restoreFn(st);
        return m;
    }

    // implicit destructor
    Method* implicitDtor(ClassInfo* c) {
        for (Method* m : c->methods) if (m->isDtor) return m;
        Type* sig = funcType(tyVoid);
        sig->hasProto = true;
        Method* m = newImplicitMethod(c, "$dtor", sig);
        c->userDtor = false;
        // virtual if a base destructor is virtual
        for (auto& b : c->bases) if (b.cls->vptrOffset >= 0) for (Method* x : b.cls->vtbl) if (x->isDtor) m->isVirtual = true;
        FnState st = saveFn();
        beginFn(m->fn);
        Node* body = newNode(ND_BLOCK, c->ty->loc);
        body->body.push_back(exprStmtOrNull(dtorEpilogue(c, m->fn, c->ty->loc)));
        endFn(m->fn, body);
        restoreFn(st);
        return m;
    }
    Method* findDtor(ClassInfo* c) {
        for (Method* m : c->methods) if (m->isDtor) return m;
        return nullptr;
    }
    Method* dtorOf(ClassInfo* c) {
        if (Method* m = findDtor(c)) return m;
        if (!needsDtor(c)) return nullptr;
        return implicitDtor(c);
    }

    // copy assignment/construction of plain bytes [from, to) of an object
    Node* blockCopy(Node* dst, Node* src, int from, int to, const SrcLoc& loc) {
        if (to <= from) return nullptr;
        Type* blk = structType();
        blk->size = to - from; blk->align = 1; blk->complete = true; blk->tag = "$blk";
        Node* d = derefP(ptrOffset(addrOf(dst), from, pointerTo(blk)));
        Node* s = derefP(ptrOffset(addrOf(src), from, pointerTo(blk)));
        Node* a = newBinary(ND_ASSIGN, d, s, loc);
        addType(a);
        return a;
    }
    // memberwise copy (or assignment) of the data members of c (not bases, vptr or virtual base pointers)
    Node* memberwise(ClassInfo* c, Node* self, Node* src, bool assignOp, const SrcLoc& loc) {
        Node* e = nullptr;
        int runStart = -1, runEnd = -1;
        auto flush = [&]() { if (runStart >= 0) e = comma(e, blockCopy(self, src, runStart, runEnd, loc)); runStart = -1; };
        for (auto& m : c->ty->members) {
            if (m.isBase || m.isVBase || m.name == "$vptr" || m.name.compare(0, 4, "$vb_") == 0) { flush(); continue; }
            if (memberNeeds(m.ty, assignOp ? 3 : 2)) {
                flush();
                if (m.ty->kind == TY_ARRAY) {
                    Type* et = m.ty;
                    int n = 1;
                    while (et->kind == TY_ARRAY) { n *= et->arrayLen; et = et->base; }
                    for (int i = 0; i < n; i++) {
                        Node* dp = derefP(ptrOffset(addrOf(self), m.offset + i * et->size, pointerTo(et)));
                        Node* sp = derefP(ptrOffset(addrOf(src), m.offset + i * et->size, pointerTo(et)));
                        e = comma(e, assignOp ? assignObject(dp, sp, et->cls, loc) : copyConstructAt(addrOf(dp), et->cls, sp, loc, true));
                    }
                    continue;
                }
                Node* dm = newUnary(ND_MEMBER, self, loc); dm->member = &m; addType(dm);
                Node* sm = newUnary(ND_MEMBER, src, loc); sm->member = &m; addType(sm);
                e = comma(e, assignOp ? assignObject(dm, sm, m.ty->cls, loc) : copyConstructAt(addrOf(dm), m.ty->cls, sm, loc, true));
                continue;
            }
            int end = m.offset + (m.bitWidth >= 0 ? tyInt->size : m.ty->size);
            if (runStart < 0) runStart = m.offset;
            runEnd = std::max(runEnd, end);
        }
        flush();
        return e;
    }

    // ---------------------------------------------------------- construction
    std::vector<Method*> ctorsOf(ClassInfo* c) {
        std::vector<Method*> v;
        for (Method* m : c->methods) if (m->isCtor && !m->implicit) v.push_back(m);
        return v;
    }
    // construct an object of class c at pointer p with constructor arguments args
    Node* constructAt(Node* p, ClassInfo* c, std::vector<Node*> args, const SrcLoc& loc, bool mostDerived = true) {
        addType(p);
        std::vector<Method*> ctors = ctorsOf(c);
        if (ctors.empty()) {
            if (args.empty()) {
                if (!needsCtor(c)) return nullptr;
                Method* m = implicitDefaultCtor(c);
                std::vector<Node*> a{p};
                if (c->hasVBases) a.push_back(newNum(mostDerived ? 1 : 0, loc));
                return mkCall(m->fn, a, loc);
            }
            if (args.size() == 1) {
                Node* s = derefRef(args[0]);
                addType(s);
                ClassInfo* sc = classOf(s->ty);
                if (sc && (sc == c || isBaseOf(c, sc))) {
                    if (sc != c) s = derefP(toBasePtr(addrOf(s), sc, c, loc));
                    return copyConstructAt(p, c, s, loc, mostDerived);
                }
            }
            errorAt(loc, "Could not find a match for '%s::%s(%s)'", c->qname.c_str(), c->name.c_str(), argTypesText(args).c_str());
        }
        // implicit copy constructor alongside user constructors
        std::vector<Method*> cands = ctors;
        bool implicitCopy = !c->userCopyCtor;
        Method* m = selectMethod(cands, args, loc, c->name, implicitCopy ? c : nullptr);
        if (!m) {
            // copy from an object of the same class
            Node* s = derefRef(args[0]);
            ClassInfo* sc = classOf(s->ty);
            if (sc != c) s = derefP(toBasePtr(addrOf(s), sc, c, loc));
            return copyConstructAt(p, c, s, loc, mostDerived);
        }
        std::vector<Node*> a{p};
        appendConvertedArgs(m->fn->ty, 1, m->sig, args, a, loc);
        if (c->hasVBases) a.push_back(newNum(mostDerived ? 1 : 0, loc));
        return mkCall(m->fn, a, loc);
    }
    // copy-construct at p from lvalue src (same class)
    Node* copyConstructAt(Node* p, ClassInfo* c, Node* src, const SrcLoc& loc, bool mostDerived) {
        addType(p);
        Method* user = nullptr;
        for (Method* m : c->methods) if (m->isCtor && !m->implicit && isCopyCtorSig(c, m->sig)) { user = m; break; }
        if (user) {
            std::vector<Node*> a{p};
            appendConvertedArgs(user->fn->ty, 1, user->sig, {src}, a, loc);
            if (c->hasVBases) a.push_back(newNum(mostDerived ? 1 : 0, loc));
            return mkCall(user->fn, a, loc);
        }
        if (!needsCopy(c)) {
            Node* d = derefP(newCast(p, pointerTo(c->ty, p->ty->size == 4 && !g_target.win64 ? PM_FAR : PM_DEFAULT)));
            Node* a = newBinary(ND_ASSIGN, d, src, loc);
            addType(a);
            return a;
        }
        Method* m = implicitCopyCtor(c);
        std::vector<Node*> a{p, addrOf(src)};
        if (c->hasVBases) a.push_back(newNum(mostDerived ? 1 : 0, loc));
        return mkCall(m->fn, a, loc);
    }
    // assignment of lvalue src to lvalue dst, both of class c
    Node* assignObject(Node* dst, Node* src, ClassInfo* c, const SrcLoc& loc) {
        for (Method* m : c->methods) {
            if (m->name == "operator=" && !m->implicit && m->sig->params.size() == 1 && classOf(m->sig->params[0]) == c) {
                std::vector<Node*> a{addrOf(dst)};
                appendConvertedArgs(m->fn->ty, 1, m->sig, {src}, a, loc);
                return mkCall(m->fn, a, loc);
            }
        }
        if (!needsAssign(c)) {
            Node* a = newBinary(ND_ASSIGN, dst, src, loc);
            addType(a);
            return a;
        }
        Method* m = implicitAssign(c);
        return mkCall(m->fn, {addrOf(dst), addrOf(src)}, loc);
    }

    // destroy the object at pointer p (class c). flags: 1 = free memory, 2 = destroy virtual bases
    Node* destroyAt(Node* p, ClassInfo* c, int flags, bool virtualCall, const SrcLoc& loc) {
        Method* d = dtorOf(c);
        if (!d) return nullptr;
        if (virtualCall && d->isVirtual) return virtualCallExpr(p, c, d, {newNum(flags, loc)}, loc);
        return mkCall(d->fn, {p, newNum(flags, loc)}, loc);
    }

    // arrays of objects: construct/destroy each element through the runtime helpers
    Obj* vecHelper(bool ctor) {
        Type* vp = pointerTo(tyVoid);
        Type* fp = pointerTo(funcType(tyVoid));
        if (ctor) return runtimeFn("__rcc_vec_ctor", tyVoid, {vp, tySizeT, tySizeT, fp});
        return runtimeFn("__rcc_vec_dtor", tyVoid, {vp, tySizeT, tySizeT, fp});
    }
    // function constructing one element with no arguments: void f(T* this)
    Obj* elementCtorFn(ClassInfo* c) {
        std::vector<Method*> ctors = ctorsOf(c);
        Method* dflt = nullptr;
        for (Method* m : ctors) {
            bool ok = true;
            for (size_t i = 0; i < m->sig->params.size(); i++) if (i >= m->sig->defaultArgs.size() || !m->sig->defaultArgs[i].first) ok = false;
            if (ok) { dflt = m; break; }
        }
        if (!ctors.empty() && !dflt) errorAt(c->ty->loc, "Cannot find default constructor to initialize array element of type '%s'", c->qname.c_str());
        if (!dflt) dflt = implicitDefaultCtor(c);
        if (dflt->sig->params.empty() && !c->hasVBases) return dflt->fn;
        // wrapper supplying default arguments
        auto it = elemCtorWrappers.find(c);
        if (it != elemCtorWrappers.end()) return it->second;
        Obj* f = new Obj();
        f->name = c->qname + "::$vecctor";
        f->asmName = "@" + modName + "@" + c->qname + "@$vctr";
        f->ty = funcType(tyVoid); f->ty->hasProto = true;
        f->ty->params.push_back(pointerTo(c->ty)); f->ty->paramNames.push_back("this");
        f->ty->isFarFunc = g_model.farCode;
        f->isFunction = true; f->isStatic = true;
        prog->globals.push_back(f);
        elemCtorWrappers[c] = f;
        FnState st = saveFn();
        beginFn(f);
        SrcLoc loc = c->ty->loc;
        std::vector<Node*> a{newVarNode(f->params[0], loc)};
        appendConvertedArgs(dflt->fn->ty, 1, dflt->sig, {}, a, loc);
        if (c->hasVBases) a.push_back(newNum(1, loc));
        Node* body = newNode(ND_BLOCK, loc);
        body->body.push_back(exprStmtNode(mkCall(dflt->fn, a, loc)));
        endFn(f, body);
        restoreFn(st);
        return f;
    }
    std::map<ClassInfo*, Obj*> elemCtorWrappers;
    // void f(T* this) destroying one element (flags 2)
    Obj* elementDtorFn(ClassInfo* c) {
        Method* d = dtorOf(c);
        if (!d) return nullptr;
        auto it = elemDtorWrappers.find(c);
        if (it != elemDtorWrappers.end()) return it->second;
        Obj* f = new Obj();
        f->name = c->qname + "::$vecdtor";
        f->asmName = "@" + modName + "@" + c->qname + "@$vdtr";
        f->ty = funcType(tyVoid); f->ty->hasProto = true;
        f->ty->params.push_back(pointerTo(c->ty)); f->ty->paramNames.push_back("this");
        f->ty->isFarFunc = g_model.farCode;
        f->isFunction = true; f->isStatic = true;
        prog->globals.push_back(f);
        elemDtorWrappers[c] = f;
        FnState st = saveFn();
        beginFn(f);
        SrcLoc loc = c->ty->loc;
        Node* body = newNode(ND_BLOCK, loc);
        body->body.push_back(exprStmtNode(mkCall(d->fn, {newVarNode(f->params[0], loc), newNum(2, loc)}, loc)));
        endFn(f, body);
        restoreFn(st);
        return f;
    }
    std::map<ClassInfo*, Obj*> elemDtorWrappers;

    // construct each element of an array lvalue
    Node* constructArray(Node* arr, Type* at, const SrcLoc& loc) {
        Type* et = at;
        long n = 1;
        while (et->kind == TY_ARRAY) { n *= et->arrayLen; et = et->base; }
        ClassInfo* c = et->cls;
        if (!c || !needsCtor(c)) return nullptr;
        Obj* f = elementCtorFn(c);
        return mkCall(vecHelper(true), {newCast(addrOf(arr), pointerTo(tyVoid)), newNum(et->size, loc, tySizeT), newNum(n, loc, tySizeT),
                                        newCast(addrOf(newVarNode(f, loc)), pointerTo(funcType(tyVoid)))}, loc);
    }
    Node* destroyArray(Node* arr, Type* at, const SrcLoc& loc) {
        Type* et = at;
        long n = 1;
        while (et->kind == TY_ARRAY) { n *= et->arrayLen; et = et->base; }
        ClassInfo* c = et->cls;
        if (!c || !needsDtor(c)) return nullptr;
        Obj* f = elementDtorFn(c);
        return mkCall(vecHelper(false), {newCast(addrOf(arr), pointerTo(tyVoid)), newNum(et->size, loc, tySizeT), newNum(n, loc, tySizeT),
                                         newCast(addrOf(newVarNode(f, loc)), pointerTo(funcType(tyVoid)))}, loc);
    }

    // ---------------------------------------------------------- constructor/destructor bodies
    struct MemInit { ClassInfo* base = nullptr; Member* member = nullptr; std::vector<Node*> args; SrcLoc loc; };

    // base and member construction, vptr setup; 'inits' from the mem-initializer list
    Node* ctorPrologue(ClassInfo* c, const std::vector<MemInit>& inits, const SrcLoc& loc) {
        Obj* self = thisParam();
        Obj* most = nullptr;
        if (c->hasVBases) most = curFn->params.back();
        auto thisN = [&]() { return newVarNode(self, loc); };
        Node* e = nullptr;
        // virtual bases (only when constructing the most derived object)
        if (c->hasVBases) {
            Node* vb = setVBasePtrs(c, thisN(), loc);
            for (auto& v : c->vbaseObjs) {
                std::vector<Node*> args;
                for (auto& mi : inits) if (mi.base == v.first) args = mi.args;
                vb = comma(vb, constructAt(vbaseObjPtr(thisN(), c, v.first, loc), v.first, args, loc, false));
            }
            if (vb) e = comma(e, condExpr(newVarNode(most, loc), vb, loc));
        }
        for (auto& b : c->bases) {
            if (b.isVirtual) continue;
            std::vector<Node*> args;
            for (auto& mi : inits) if (mi.base == b.cls) args = mi.args;
            e = comma(e, constructAt(ptrOffset(thisN(), b.offset, pointerTo(b.cls->ty)), b.cls, args, loc, false));
        }
        e = comma(e, setVptrs(c, thisN(), most ? newVarNode(most, loc) : nullptr, loc));
        for (auto& m : c->ty->members) {
            if (m.isBase || m.isVBase || m.name.empty() || m.name == "$vptr" || m.name.compare(0, 4, "$vb_") == 0) continue;
            const MemInit* mi = nullptr;
            for (auto& x : inits) if (x.member && x.member->name == m.name) mi = &x;
            Node* lv = newUnary(ND_MEMBER, derefP(thisN()), loc);
            lv->member = &m;
            addType(lv);
            if (isRefTy(m.ty)) {
                if (!mi) { warnAt(loc, "Reference member '%s' is not initialized", m.name.c_str()); continue; }
                if (mi->args.size() != 1) errorAt(mi->loc, "Reference member '%s' needs a single initializer", m.name.c_str());
                Node* a = newBinary(ND_ASSIGN, lv, bindReference(mi->args[0], m.ty, mi->loc), mi->loc);
                addType(a);
                e = comma(e, a);
                continue;
            }
            ClassInfo* mc = classOf(m.ty);
            if (mc) { e = comma(e, constructAt(addrOf(lv), mc, mi ? mi->args : std::vector<Node*>{}, mi ? mi->loc : loc)); continue; }
            if (m.ty->kind == TY_ARRAY) { if (!mi) e = comma(e, constructArray(lv, m.ty, loc)); continue; }
            if (mi) {
                if (mi->args.size() > 1) errorAt(mi->loc, "Too many initializers for '%s'", m.name.c_str());
                if (mi->args.empty()) { Node* a = newBinary(ND_ASSIGN, lv, newNum(0, loc), loc); addType(a); e = comma(e, a); continue; }
                Node* v = convertTo(mi->args[0], m.ty, mi->loc);
                Node* a = newBinary(ND_ASSIGN, lv, v, mi->loc);
                addType(a);
                e = comma(e, a);
            }
        }
        return e;
    }

    // destruction of members and bases after the destructor body; frees the memory if flags & 1
    Node* dtorEpilogue(ClassInfo* c, Obj* fn, const SrcLoc& loc) {
        Obj* self = fn->params[0];
        Obj* flags = fn->params[1];
        auto thisN = [&]() { return newVarNode(self, loc); };
        Node* e = nullptr;
        // members in reverse order
        for (size_t i = c->ty->members.size(); i-- > 0;) {
            Member& m = c->ty->members[i];
            if (m.isBase || m.isVBase || m.name.empty() || m.name == "$vptr") continue;
            if (!memberNeeds(m.ty, 1)) continue;
            Node* lv = newUnary(ND_MEMBER, derefP(thisN()), loc);
            lv->member = &m;
            addType(lv);
            if (m.ty->kind == TY_ARRAY) e = comma(e, destroyArray(lv, m.ty, loc));
            else e = comma(e, destroyAt(addrOf(lv), m.ty->cls, 0, false, loc));
        }
        for (size_t i = c->bases.size(); i-- > 0;) {
            BaseSpec& b = c->bases[i];
            if (b.isVirtual) continue;
            e = comma(e, destroyAt(ptrOffset(thisN(), b.offset, pointerTo(b.cls->ty)), b.cls, 0, false, loc));
        }
        if (c->hasVBases) {
            Node* vb = nullptr;
            for (size_t i = c->vbaseObjs.size(); i-- > 0;)
                vb = comma(vb, destroyAt(vbaseObjPtr(thisN(), c, c->vbaseObjs[i].first, loc), c->vbaseObjs[i].first, 0, false, loc));
            if (vb) {
                Node* t = newBinary(ND_BITAND, newVarNode(flags, loc), newNum(2, loc), loc);
                e = comma(e, condExpr(t, vb, loc));
            }
        }
        // operator delete
        Node* t = newBinary(ND_BITAND, newVarNode(flags, loc), newNum(1, loc), loc);
        Node* del = callOperatorDelete(c, newCast(thisN(), pointerTo(tyVoid)), loc, false);
        e = comma(e, condExpr(t, del, loc));
        return e;
    }
    // cond ? e : (void)0
    Node* condExpr(Node* cond, Node* e, const SrcLoc& loc) {
        Node* n = newNode(ND_COND, loc);
        n->cond = cond;
        n->then = newCast(e, tyVoid);
        n->els = newCast(newNum(0, loc), tyVoid);
        n->ty = tyVoid;
        return n;
    }

    // ---------------------------------------------------------- virtual bases
    int vbaseObjOffset(ClassInfo* c, ClassInfo* vb) {
        for (auto& v : c->vbaseObjs) if (v.first == vb) return v.second;
        return 0;
    }
    Node* vbaseObjPtr(Node* p, ClassInfo* c, ClassInfo* vb, const SrcLoc& loc) {
        (void)loc;
        return ptrOffset(p, vbaseObjOffset(c, vb), pointerTo(vb->ty));
    }
    // most derived object: point every virtual base pointer (in c and in all its base subobjects) at the subobjects
    Node* setVBasePtrs(ClassInfo* c, Node* p, const SrcLoc& loc) {
        Node* e = nullptr;
        std::function<void(ClassInfo*, int)> walk = [&](ClassInfo* k, int off) {
            for (auto& vp : k->vbasePtrs) {
                Node* slot = derefP(ptrOffset(p, off + vp.second, pointerTo(pointerTo(vp.first->ty))));
                Node* a = newBinary(ND_ASSIGN, slot, vbaseObjPtr(p, c, vp.first, loc), loc);
                addType(a);
                e = comma(e, a);
            }
            for (auto& b : k->bases) walk(b.cls, b.isVirtual ? vbaseObjOffset(c, b.cls) : off + b.offset);
        };
        walk(c, 0);
        return e;
    }

    // ---------------------------------------------------------- virtual tables
    struct VtblInfo { int vptrOff; ClassInfo* layout; std::vector<std::pair<ClassInfo*, int>> path; ClassInfo* vbase; };
    void collectVtbls(ClassInfo* top, ClassInfo* c, int off, std::vector<std::pair<ClassInfo*, int>>& path, bool shared, ClassInfo* vb, std::vector<VtblInfo>& out) {
        path.push_back({c, off});
        if (c->vptrOffset >= 0 && !shared) out.push_back({off + c->vptrOffset, c, path, vb});
        for (auto& b : c->bases) {
            if (b.isVirtual) continue;
            collectVtbls(top, b.cls, off + b.offset, path, b.cls == c->primary, vb, out);
        }
        path.pop_back();
    }
    int vtblHeader() { return pointerTo(tyVoid)->size + tyInt->size; }
    std::vector<VtblInfo> vtablesOf(ClassInfo* c) {
        std::vector<VtblInfo> out;
        std::vector<std::pair<ClassInfo*, int>> path;
        collectVtbls(c, c, 0, path, false, nullptr, out);
        for (auto& v : c->vbaseObjs) {
            std::vector<std::pair<ClassInfo*, int>> p2{{c, 0}};
            collectVtbls(c, v.first, v.second, p2, false, v.first, out);
        }
        return out;
    }
    int primaryOffset(ClassInfo* c, ClassInfo* target) {
        int off = 0;
        while (c && c != target) {
            ClassInfo* p = c->primary;
            if (!p) break;
            for (auto& b : c->bases) if (b.cls == p && !b.isVirtual) { off += b.offset; break; }
            c = p;
        }
        return off;
    }
    bool declaresOverride(ClassInfo* x, Method* slot, Method** out) {
        for (Method* m : x->methods) if (m->isVirtual && sameVirtual(m, slot)) { *out = m; return true; }
        return false;
    }
    // offset of the subobject of class x inside a complete object of class top
    int subobjectOffset(ClassInfo* top, ClassInfo* x) {
        BasePath bp = basePath(top, x);
        if (bp.vbase) return vbaseObjOffset(top, bp.vbase) + bp.offset;
        return bp.offset;
    }
    // vtable object for one vptr of a complete object of class c (emitted once per module)
    Obj* vtableObj(ClassInfo* c, const VtblInfo& vi) {
        std::string key = std::to_string(vi.vptrOff);
        auto it = c->vtables.find(key);
        if (it != c->vtables.end()) return it->second;
        ClassInfo* L = vi.layout;
        size_t n = L->vtbl.size();
        Type* fp = pointerTo(funcType(tyVoid));
        Obj* v = new Obj();
        v->name = "";
        v->asmName = "@" + modName + "@" + c->qname + "@$vt" + key;
        // header: type_info pointer, offset of this vptr in the complete object; vptr points after it
        int H = vtblHeader();
        v->ty = arrayOf(tyChar, H + (int)(std::max<size_t>(n, 1) * fp->size));
        v->isDefinition = true; v->isStatic = true; v->hasInit = true;
        v->initData.assign(v->ty->size, 0);
        if (g_lang.exceptions) {
            Obj* ti = typeInfoObj(c->ty);
            addPtrReloc(v, 0, ti->asmName, pointerTo(tyVoid)->size);
        }
        {
            int dp = pointerTo(tyVoid)->size;
            long long off = vi.vptrOff;
            for (int b = 0; b < tyInt->size; b++) v->initData[dp + b] = (uint8_t)(off >> (8 * b));
        }
        prog->globals.push_back(v);
        c->vtables[key] = v;
        int layoutOff = vi.path.back().second;    // offset of L in c
        for (size_t i = 0; i < n; i++) {
            Method* slot = L->vtbl[i];
            ClassInfo* intro = L->vtblIntro[i];
            int introOff = layoutOff + primaryOffset(L, intro);
            Method* F = nullptr;
            int fOff = 0;
            if (!vi.vbase) {
                // walk the path from the top down to L: the first class overriding the slot wins
                for (auto& pc : vi.path) {
                    if (pc.first == L) break;
                    Method* o;
                    if (declaresOverride(pc.first, slot, &o)) { F = o; fOff = pc.second; break; }
                }
            } else {
                // virtual base: the most derived class (deriving from the base) that overrides the slot
                ClassInfo* best = nullptr;
                Method* bm = nullptr;
                std::vector<ClassInfo*> all;
                collectClasses(c, all);
                for (ClassInfo* x : all) {
                    if (x == L || !isBaseOf(L, x)) continue;
                    Method* o;
                    if (!declaresOverride(x, slot, &o)) continue;
                    if (!best || isBaseOf(best, x)) { best = x; bm = o; }
                }
                if (best) { F = bm; fOff = subobjectOffset(c, best); }
            }
            if (!F) { F = slot; fOff = layoutOff + primaryOffset(L, slot->owner); }
            std::string sym;
            if (F->isPure) sym = runtimeFn("__rcc_pure_virtual", tyVoid, {})->asmName;
            else {
                int delta = fOff - introOff;
                sym = delta == 0 ? F->fn->asmName : thunkFor(F, delta)->asmName;
                if (delta == 0) F->fn->isReferenced = true;
            }
            addPtrReloc(v, H + (int)(i * fp->size), sym, fp->size);
        }
        return v;
    }
    void collectClasses(ClassInfo* c, std::vector<ClassInfo*>& out) {
        if (std::find(out.begin(), out.end(), c) != out.end()) return;
        out.push_back(c);
        for (auto& b : c->bases) collectClasses(b.cls, out);
    }
    void addPtrReloc(Obj* v, int off, const std::string& sym, int size) {
        DataReloc r; r.offset = off; r.sym = sym; r.addend = 0;
        v->relocs.push_back(r);
        if (size == 4 && !g_target.win64) {
            DataReloc s; s.offset = off + 2; s.sym = sym; s.addend = 0; s.seg = true;
            v->relocs.push_back(s);
        }
    }
    std::map<std::string, Obj*> thunks;
    // this-adjusting thunk: calls F with this + delta
    Obj* thunkFor(Method* F, int delta) {
        std::string key = F->fn->asmName + "@" + std::to_string(delta);
        auto it = thunks.find(key);
        if (it != thunks.end()) return it->second;
        Obj* t = new Obj();
        t->name = F->fn->name + "$thunk";
        t->asmName = "@" + modName + "@$th" + std::to_string(thunks.size()) + F->fn->asmName;
        t->ty = F->fn->ty;
        t->isFunction = true; t->isStatic = true;
        prog->globals.push_back(t);
        thunks[key] = t;
        FnState st = saveFn();
        beginFn(t);
        SrcLoc loc = F->fn->loc;
        std::vector<Node*> a;
        a.push_back(ptrOffset(newVarNode(t->params[0], loc), delta, t->params[0]->ty));
        for (size_t i = 1; i < t->params.size(); i++) a.push_back(newVarNode(t->params[i], loc));
        Node* call = newNode(ND_FUNCALL, loc);
        call->fn = newVarNode(F->fn, loc);
        call->funcTy = F->fn->ty;
        call->args = a;
        call->ty = F->fn->ty->base;
        if (isAgg(call->ty)) call->retBuf = newLVar("", call->ty);
        Node* body = newNode(ND_BLOCK, loc);
        if (t->ty->base->kind == TY_VOID) body->body.push_back(exprStmtNode(call));
        else { Node* r = newNode(ND_RETURN, loc); r->lhs = call; body->body.push_back(r); }
        endFn(t, body);
        restoreFn(st);
        return t;
    }

    // set all vptrs of an object of class c at pointer p; mostFlag: if set, vptrs inside virtual bases only when nonzero
    Node* setVptrs(ClassInfo* c, Node* p, Node* mostFlag, const SrcLoc& loc) {
        Node* e = nullptr;
        Node* vbPart = nullptr;
        for (auto& vi : vtablesOf(c)) {
            Obj* vt = vtableObj(c, vi);
            Type* fp = pointerTo(funcType(tyVoid));
            Node* slot = derefP(ptrOffset(p, vi.vptrOff, pointerTo(pointerTo(fp))));
            Node* val = ptrOffset(addrOf(newVarNode(vt, loc)), vtblHeader(), pointerTo(fp));
            Node* a = newBinary(ND_ASSIGN, slot, val, loc);
            addType(a);
            if (vi.vbase) vbPart = comma(vbPart, a);
            else e = comma(e, a);
        }
        if (vbPart) e = comma(e, mostFlag ? condExpr(mostFlag, vbPart, loc) : vbPart);
        return e;
    }

    // call of virtual function m (declared in owner class) on the object at pointer p (static class c)
    Node* virtualCallExpr(Node* p, ClassInfo* c, Method* m, std::vector<Node*> extraArgs, const SrcLoc& loc) {
        ClassInfo* owner = m->owner;
        ClassInfo* intro = owner->vtblIntro[m->vindex];
        // this' = pointer to the introducing class subobject
        Node* op = toBasePtr(p, c, owner, loc);
        addType(op);
        Type* ipt = pointerTo(intro->ty, op->ty->size == 4 && !g_target.win64 ? PM_FAR : PM_DEFAULT);
        Node* ip = ptrOffset(op, primaryOffset(owner, intro), ipt);
        Obj* tmp = newTemp(ipt);
        Node* set = newBinary(ND_ASSIGN, newVarNode(tmp, loc), ip, loc);
        addType(set);
        Type* fp = pointerTo(funcType(tyVoid));
        Node* vptr = derefP(ptrOffset(newVarNode(tmp, loc), intro->vptrOffset, pointerTo(pointerTo(fp))));
        Node* entry = derefP(newAdd(vptr, newNum(m->vindex, loc), loc));
        Node* fnp = newCast(entry, pointerTo(m->fn->ty));
        std::vector<Node*> args{newCast(newVarNode(tmp, loc), m->fn->ty->params[0])};
        for (Node* a : extraArgs) args.push_back(a);
        Node* call = mkCallExpr(fnp, m->fn->ty, args, loc);
        Node* r = comma(set, call);
        addType(r);
        return isRefTy(r->ty) ? derefRef(r) : r;
    }

    // operator delete for class c (class-specific if declared)
    Node* callOperatorDelete(ClassInfo* c, Node* voidp, const SrcLoc& loc, bool array) {
        std::string nm = array ? "operator delete[]" : "operator delete";
        if (c) {
            LookupResult r;
            if (lookupInClass(c, nm, r) && !r.methods.empty()) {
                Method* m = r.methods[0];
                std::vector<Node*> a{voidp};
                if (m->sig->params.size() >= 2) a.push_back(newNum(c->ty->size, loc, tySizeT));
                return mkCall(m->fn, a, loc);
            }
        }
        return mkCall(globalOperatorFn(array ? "operator delete[]" : "operator delete", true), {voidp}, loc);
    }
    Obj* globalOperatorFn(const std::string& name, bool del) {
        // user-declared global operator new/delete, else the runtime's
        auto it = scopes[0].vars.find(name);
        if (it != scopes[0].vars.end() && it->second.var) {
            Obj* f = it->second.var;
            for (Obj* o : overloadSet(f)) if (o->ty->params.size() == 1) return o;
        }
        if (name == "operator new[]" ) return globalOperatorFn("operator new", false);
        if (name == "operator delete[]") return globalOperatorFn("operator delete", true);
        Type* sig = funcType(del ? tyVoid : pointerTo(tyVoid));
        sig->hasProto = true;
        sig->params.push_back(del ? pointerTo(tyVoid) : tySizeT);
        sig->paramNames.push_back("");
        return runtimeFn(name, sig->base, sig->params, true, mangleFn("", name, sig, false));
    }
