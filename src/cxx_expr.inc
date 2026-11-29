// cxx_expr.inc - C++ front end, part 4: overload resolution, conversions, calls, operators,
// new/delete, temporaries.

    // ---------------------------------------------------------- temporaries and cleanups

    void addTempDtor(Obj* t) {
        ClassInfo* c = classOf(t->ty);
        if (!c) return;
        Node* d = destroyAt(addrOf(newVarNode(t, t->loc)), c, 2, false, t->loc);
        if (d) tempDtors.push_back({t, d});
    }
    void cancelTempDtor(Obj* t) {
        for (size_t i = 0; i < tempDtors.size(); i++) if (tempDtors[i].obj == t) { tempDtors.erase(tempDtors.begin() + i); return; }
    }
    // wrap a full expression so its temporaries are destroyed afterwards
    Node* fullExpr(Node* e, bool valueNeeded) {
        if (!g_lang.cxx || tempDtors.empty() || !e) return e;
        addType(e);
        std::vector<TempD> ds;
        ds.swap(tempDtors);
        Node* d = nullptr;
        for (size_t i = ds.size(); i-- > 0;) d = comma(d, ds[i].dtor);
        if (!valueNeeded || e->ty->kind == TY_VOID) {
            Node* r = comma(newCast(e, tyVoid), d);
            addType(r);
            return r;
        }
        Obj* t = newTemp(isAgg(e->ty) ? e->ty : e->ty->kind == TY_ARRAY ? pointerTo(e->ty->base) : e->ty);
        Node* save = newBinary(ND_ASSIGN, newVarNode(t, e->loc), e, e->loc);
        addType(save);
        Node* r = comma(comma(save, d), newVarNode(t, e->loc));
        addType(r);
        return r;
    }
    Node* cleanupCalls(size_t fromDepth) {
        Node* e = nullptr;
        for (size_t lvl = cleanups.size(); lvl-- > fromDepth;)
            for (size_t i = cleanups[lvl].size(); i-- > 0;) e = comma(e, cleanups[lvl][i]);
        return e;
    }

    // ---------------------------------------------------------- argument conversion ranking
    bool isNullConst(Node* e) {
        addType(e);
        if (!isInteger(e->ty)) return false;
        if (!isConstExpr(e)) return false;
        return eval(e) == 0;
    }
    bool cxxIsLvalue(Node* n) {
        switch (n->kind) {
        case ND_VAR: return n->var->ty->kind != TY_FUNC;
        case ND_DEREF: case ND_MEMBER: return true;
        case ND_COMMA: return cxxIsLvalue(n->rhs) && n->rhs->kind == ND_VAR;
        default: return false;
        }
    }
    static bool isPromotion(Type* from, Type* to) {
        if (to->kind == TY_INT && !to->isUnsigned && (from->kind == TY_CHAR || from->kind == TY_SHORT || from->kind == TY_ENUM)) {
            if (from->kind == TY_SHORT && from->isUnsigned && from->size == to->size) return false;
            return true;
        }
        if (to->kind == TY_INT && to->isUnsigned && from->kind == TY_SHORT && from->isUnsigned && from->size == to->size) return true;
        if (to->kind == TY_DOUBLE && from->kind == TY_FLOAT) return true;
        return false;
    }
    // conversion function of class c to a type usable as 'to' (null if none)
    Method* findConversion(ClassInfo* c, Type* to, int* rankOut) {
        std::vector<Method*> convs;
        collectConversions(c, convs);
        Method* best = nullptr;
        int br = 99;
        for (Method* m : convs) {
            Type* rt = m->sig->base;
            int r;
            if (isRefTy(rt)) rt = rt->base;
            if (sameType(rt, to)) r = 0;
            else if (isArith(rt) && isArith(to)) r = isPromotion(rt, to) ? 1 : 2;
            else if (isPtr(rt) && isPtr(to) && (to->base->kind == TY_VOID || sameType(rt->base, to->base) || isBaseOf(classOf(to->base), classOf(rt->base)))) r = 2;
            else if (isPtr(rt) && to->kind == TY_INT && false) r = 2;
            else continue;
            if (r < br) { br = r; best = m; }
        }
        if (rankOut) *rankOut = br;
        return best;
    }
    void collectConversions(ClassInfo* c, std::vector<Method*>& out) {
        for (Method* m : c->methods) if (m->isConv) out.push_back(m);
        for (auto& b : c->bases) collectConversions(b.cls, out);
    }
    // converting constructor of class c usable with a single argument a
    bool hasConvertingCtor(ClassInfo* c, Node* a) {
        for (Method* m : ctorsOf(c)) {
            if (m->sig->params.empty()) continue;
            bool restDefault = true;
            for (size_t i = 1; i < m->sig->params.size(); i++) if (i >= m->sig->defaultArgs.size() || !m->sig->defaultArgs[i].first) restDefault = false;
            if (!restDefault) continue;
            Type* p = m->sig->params[0];
            if (isRefTy(p) && classOf(p) == c) continue;   // copy constructor
            int r = rankStd(a, p);
            if (r >= 0) return true;
        }
        return false;
    }
    // rank of a standard (non user-defined) conversion; -1 if none
    int rankStd(Node* a, Type* p) {
        addType(a);
        Type* t = a->ty;
        if (a->kind == ND_OVERLOADSET) {
            if (isPtr(p) && p->base->kind == TY_FUNC) for (Obj* f : a->fnset) if (sameType(f->ty, p->base)) return 0;
            return -1;
        }
        if (isRefTy(p)) {
            Type* u = p->base;
            ClassInfo* uc = classOf(u), *tc = classOf(t);
            bool lv = cxxIsLvalue(a);
            if (sameType(t, u) || (u->isConst && sameTypeNoConst(t, u))) return lv ? 0 : 1;
            if (uc && tc && isBaseOf(uc, tc)) return 2;
            int r = rankStd(a, u);
            if (r < 0) return -1;
            return std::max(r, 1) + (u->isConst ? 0 : 0);
        }
        ClassInfo* pc = classOf(p), *tc = classOf(t);
        if (pc || tc) {
            if (pc && tc && pc == tc) return 0;
            if (pc && tc && isBaseOf(pc, tc)) return 2;
            return -1;
        }
        if (sameType(t, p)) return 0;
        if (sameTypeNoConst(t, p) && !isPtr(t)) return 0;
        if (t->kind == TY_ARRAY && isPtr(p) && (sameType(t->base, p->base) || (p->base->isConst && sameTypeNoConst(t->base, p->base)) || p->base->kind == TY_VOID)) return p->base->kind == TY_VOID ? 2 : 0;
        if (t->kind == TY_FUNC && isPtr(p) && sameType(t, p->base)) return 0;
        if (isArith(t) && isArith(p)) {
            if (isPromotion(t, p)) return 1;
            if (p->isBool) return 2;
            return 2;
        }
        if (isPtr(p)) {
            if (isInteger(t) && isNullConst(a)) return 2;
            Type* tb = t->kind == TY_ARRAY ? t->base : isPtr(t) ? t->base : nullptr;
            if (!tb) return -1;
            if (sameType(tb, p->base)) return 0;
            if (p->base->isConst && sameTypeNoConst(tb, p->base)) return 1;   // adding const
            if (p->base->kind == TY_VOID && tb->kind != TY_FUNC) return 2;
            ClassInfo* bc = classOf(p->base), *dc = classOf(tb);
            if (bc && dc && isBaseOf(bc, dc)) return 2;
            // pointers to integers of the same size (char* / unsigned char*) are not interchangeable in C++
            return -1;
        }
        if (p->isBool && isPtr(t)) return 2;
        return -1;
    }
    // full rank including user-defined conversions (3); -1 if not viable
    int rankConv(Node* a, Type* p) {
        int r = rankStd(a, p);
        if (r >= 0) return r;
        addType(a);
        Type* u = isRefTy(p) ? p->base : p;
        ClassInfo* uc = classOf(u), *tc = classOf(a->ty);
        if (uc && hasConvertingCtor(uc, a)) return 3;
        if (tc) {
            int cr;
            if (findConversion(tc, u, &cr)) return 3;
        }
        return -1;
    }

    // ---------------------------------------------------------- overload resolution
    struct Cand { Obj* fn = nullptr; Method* m = nullptr; Type* sig = nullptr; Node* obj = nullptr; bool member = false; bool tmpl = false; };

    static int argCountMin(Type* sig) {
        int n = (int)sig->params.size();
        while (n > 0 && (size_t)(n - 1) < sig->defaultArgs.size() && sig->defaultArgs[n - 1].first) n--;
        return n;
    }
    // ranks of candidate c for the explicit argument list (for members, args exclude the object)
    bool candRanks(Cand& c, std::vector<Node*>& args, std::vector<int>& ranks) {
        Type* sig = c.sig;
        if ((int)args.size() < argCountMin(sig)) return false;
        if (args.size() > sig->params.size() && !sig->variadic && sig->hasProto) return false;
        ranks.clear();
        for (size_t i = 0; i < args.size(); i++) {
            int r;
            if (i < sig->params.size()) r = rankConv(args[i], sig->params[i]);
            else r = 4;
            if (r < 0) return false;
            ranks.push_back(r);
        }
        return true;
    }
    int pickBest(std::vector<Cand>& cands, std::vector<Node*>& args, std::vector<std::vector<Node*>>* argsPer = nullptr) {
        std::vector<std::vector<int>> ranks(cands.size());
        std::vector<bool> viable(cands.size());
        for (size_t i = 0; i < cands.size(); i++) viable[i] = candRanks(cands[i], argsPer ? (*argsPer)[i] : args, ranks[i]);
        int best = -1;
        for (size_t i = 0; i < cands.size(); i++) {
            if (!viable[i]) continue;
            if (best < 0) { best = (int)i; continue; }
            // i better than best?
            bool better = false, worse = false;
            auto& a = ranks[i]; auto& b = ranks[best];
            for (size_t k = 0; k < a.size() && k < b.size(); k++) { if (a[k] < b[k]) better = true; if (a[k] > b[k]) worse = true; }
            if (better && !worse) best = (int)i;
            else if (!better && !worse) {
                // tie: prefer the non-template / fewer default arguments / non-variadic
                if (cands[best].tmpl && !cands[i].tmpl) best = (int)i;
                else if (cands[best].sig->variadic && !cands[i].sig->variadic) best = (int)i;
            } else if (better && worse) {
                int sa = 0, sb = 0;
                for (int x : a) sa += x;
                for (int x : b) sb += x;
                if (sa < sb) best = (int)i;
            }
        }
        return best;
    }
    std::string argTypesText(const std::vector<Node*>& args) {
        std::string s;
        for (size_t i = 0; i < args.size(); i++) {
            addType(args[i]);
            if (i) s += ",";
            s += args[i]->kind == ND_OVERLOADSET ? "<function>" : cxxTypeName(args[i]->ty);
        }
        return s;
    }
    std::string cxxTypeName(Type* t) {
        if (isRefTy(t)) return cxxTypeName(t->base) + " &";
        if (t->cls) return t->cls->qname;
        if (t->kind == TY_PTR) return cxxTypeName(t->base) + " *";
        return typeName(t);
    }
    // choose among member functions (methods of one class); implicitCopyOf: also consider the implicit copy ctor
    Method* selectMethod(std::vector<Method*>& ms, std::vector<Node*>& args, const SrcLoc& loc, const std::string& name, ClassInfo* implicitCopyOf) {
        std::vector<Cand> cands;
        for (Method* m : ms) { Cand c; c.m = m; c.fn = m->fn; c.sig = m->sig; cands.push_back(c); }
        if (implicitCopyOf) {
            Cand c; c.sig = funcType(tyVoid); c.sig->hasProto = true; c.sig->params.push_back(refTo(implicitCopyOf->ty));
            cands.push_back(c);
        }
        if (cands.size() == 1 && cands[0].m) {
            Method* m = cands[0].m;
            if ((int)args.size() < argCountMin(m->sig) || (args.size() > m->sig->params.size() && !m->sig->variadic))
                errorAt(loc, "Could not find a match for '%s(%s)'", name.c_str(), argTypesText(args).c_str());
            return m;
        }
        int b = pickBest(cands, args);
        if (b < 0) errorAt(loc, "Could not find a match for '%s(%s)'", name.c_str(), argTypesText(args).c_str());
        return cands[b].m;
    }
    std::vector<Obj*> overloadSet(Obj* f) {
        if (f->overloads.empty()) return {f};
        return f->overloads;
    }
    // like selectFunction; candidates from index nplain on are template instances (lose ties)
    Obj* selectFunctionT(const std::vector<Obj*>& fns, size_t nplain, std::vector<Node*>& args, const SrcLoc& loc, const std::string& name) {
        if (fns.size() == 1) return fns[0];
        std::vector<Cand> cands;
        for (size_t i = 0; i < fns.size(); i++) { Cand c; c.fn = fns[i]; c.sig = fns[i]->ty; c.tmpl = i >= nplain; cands.push_back(c); }
        int b = pickBest(cands, args);
        if (b < 0) errorAt(loc, "Could not find a match for '%s(%s)'", name.c_str(), argTypesText(args).c_str());
        return cands[b].fn;
    }
    Obj* selectFunction(const std::vector<Obj*>& fns, std::vector<Node*>& args, const SrcLoc& loc, const std::string& name) {
        if (fns.size() == 1) return fns[0];
        std::vector<Cand> cands;
        for (Obj* f : fns) { Cand c; c.fn = f; c.sig = f->ty; cands.push_back(c); }
        int b = pickBest(cands, args);
        if (b < 0) errorAt(loc, "Could not find a match for '%s(%s)'", name.c_str(), argTypesText(args).c_str());
        return cands[b].fn;
    }

    // re-parse the default argument i of sig at the call site
    Node* defaultArgExpr(Type* sig, size_t i, const SrcLoc& loc) {
        if (i >= sig->defaultArgs.size() || !sig->defaultArgs[i].first) errorAt(loc, "Too few parameters in call");
        size_t save = pos;
        pos = sig->defaultArgs[i].first;
        Node* e = assign();
        pos = save;
        addType(e);
        return e;
    }
    // convert explicit args to sig's parameters (with default arguments), appending to out
    void appendConvertedArgs(Type* fullTy, size_t first, Type* sig, std::vector<Node*> args, std::vector<Node*>& out, const SrcLoc& loc) {
        (void)fullTy; (void)first;
        size_t np = sig->params.size();
        for (size_t i = 0; i < np; i++) {
            Node* a = i < args.size() ? args[i] : defaultArgExpr(sig, i, loc);
            out.push_back(convertTo(a, sig->params[i], a->loc));
        }
        for (size_t i = np; i < args.size(); i++) out.push_back(variadicArg(args[i]));
    }
    Node* variadicArg(Node* a) {
        a = derefRef(a);
        addType(a);
        if (a->kind == ND_OVERLOADSET) a = newVarNode(a->fnset[0], a->loc);
        if (a->ty->kind == TY_FLOAT) return newCast(a, tyDouble);
        if (a->ty->kind == TY_CHAR || a->ty->kind == TY_SHORT || a->ty->kind == TY_ENUM) return newCast(a, intPromote(a->ty));
        if (a->ty->kind == TY_ARRAY) return newCast(a, pointerTo(a->ty->base, isHugeLvalue(a) ? PM_HUGE : isFarLvalue(a) ? PM_FAR : PM_DEFAULT));
        if (a->ty->kind == TY_FUNC) return newCast(a, pointerTo(a->ty));
        return a;
    }

    // ---------------------------------------------------------- conversions
    Node* bindReference(Node* e, Type* rt, const SrcLoc& loc) {
        Type* u = rt->base;
        e = derefRef(e);
        addType(e);
        if (e->kind == ND_OVERLOADSET) e = newVarNode(e->fnset[0], loc);
        ClassInfo* uc = classOf(u), *tc = classOf(e->ty);
        if (e->kind == ND_COND) {
            Node* t = derefRef(e->then), *f = derefRef(e->els);
            addType(t); addType(f);
            if (cxxIsLvalue(t) && cxxIsLvalue(f) && sameType(t->ty, f->ty)) {
                Node* c = newNode(ND_COND, loc);
                c->cond = e->cond;
                c->then = bindReference(t, rt, loc);
                c->els = bindReference(f, rt, loc);
                addType(c);
                return c;
            }
        }
        bool lv = cxxIsLvalue(e) || (e->kind == ND_COMMA && cxxIsLvalue(e->rhs));
        if (lv && (sameType(e->ty, u) || (isInteger(e->ty) && isInteger(u) && e->ty->size == u->size) || (uc && uc == tc)))
            return newCast(addrOf(e), rt);
        if (lv && uc && tc && isBaseOf(uc, tc)) return newCast(toBasePtr(addrOf(e), tc, uc, loc), rt);
        if (e->kind == ND_FUNCALL && e->retBuf && uc && tc) {
            Node* p = tc == uc ? addrOf(newVarNode(e->retBuf, loc)) : toBasePtr(addrOf(newVarNode(e->retBuf, loc)), tc, uc, loc);
            return newCast(comma(e, p), rt);
        }
        if (uc && tc && e->kind == ND_COMMA && e->rhs->kind == ND_VAR && isBaseOf(uc, tc)) {
            return newCast(comma(e->lhs, toBasePtr(addrOf(e->rhs), tc, uc, loc)), rt);
        }
        // bind to a temporary
        if (lv && !uc) warnAt(loc, "Temporary used to initialize reference");
        Obj* t = newTemp(u);
        Node* init;
        if (uc) init = initObject(t, uc, e, loc);
        else { init = newBinary(ND_ASSIGN, newVarNode(t, loc), convertTo(e, u, loc), loc); addType(init); }
        if (uc) addTempDtor(t);
        return newCast(comma(init, addrOf(newVarNode(t, loc))), rt);
    }
    // initialize object t (class c) from a single expression (copy, converting constructor, conversion operator)
    Node* initObject(Obj* t, ClassInfo* c, Node* e, const SrcLoc& loc) {
        e = derefRef(e);
        addType(e);
        ClassInfo* ec = classOf(e->ty);
        if (ec && ec != c && !isBaseOf(c, ec)) {
            int r;
            if (Method* cv = findConversion(ec, c->ty, &r)) {
                Node* v = convCall(e, ec, cv, loc);
                return constructAt(addrOf(newVarNode(t, loc)), c, {v}, loc);
            }
        }
        return constructAt(addrOf(newVarNode(t, loc)), c, {e}, loc);
    }
    // call conversion function cv on object lvalue e (class ec)
    Node* convCall(Node* e, ClassInfo* ec, Method* cv, const SrcLoc& loc) {
        Node* p = toBasePtr(addrOf(e), ec, cv->owner, loc);
        if (cv->isVirtual) return virtualCallExpr(p, cv->owner, cv, {}, loc);
        return mkCall(cv->fn, {p}, loc);
    }
    // apply a conversion function to get a non-class value (conditions, arithmetic)
    Node* toScalar(Node* e) {
        if (!g_lang.cxx) return e;
        e = derefRef(e);
        addType(e);
        if (e->kind == ND_OVERLOADSET) return newVarNode(e->fnset[0], e->loc);
        ClassInfo* c = classOf(e->ty);
        if (!c) return e;
        std::vector<Method*> convs;
        collectConversions(c, convs);
        if (convs.empty()) return e;
        Method* pick = convs[0];
        for (Method* m : convs) if (isInteger(m->sig->base) || isPtr(m->sig->base)) { pick = m; break; }
        return derefRef(convCall(e, c, pick, e->loc));
    }

    // convert expression e to type p (argument passing, initialization, return)
    Node* convertTo(Node* e, Type* p, const SrcLoc& loc) {
        if (isRefTy(p)) return bindReference(e, p, loc);
        e = derefRef(e);
        addType(e);
        if (e->kind == ND_OVERLOADSET) {
            Obj* f = e->fnset[0];
            if (isPtr(p) && p->base->kind == TY_FUNC) for (Obj* o : e->fnset) if (sameType(o->ty, p->base)) f = o;
            e = newVarNode(f, loc);
            addType(e);
        }
        ClassInfo* pc = classOf(p), *ec = classOf(e->ty);
        if (pc) {
            if (ec == pc || (ec && isBaseOf(pc, ec))) {
                Node* src = e;
                if (ec != pc) src = derefP(toBasePtr(addrOf(e), ec, pc, loc));
                if (!needsCopy(pc) && !(ec != pc)) return e;
                if (!needsCopy(pc)) return src;
                Obj* t = newTemp(pc->ty);
                Node* init = copyConstructAt(addrOf(newVarNode(t, loc)), pc, src, loc, true);
                return comma(init, newVarNode(t, loc));
            }
            Obj* t = newTemp(pc->ty);
            Node* init = initObject(t, pc, e, loc);
            return comma(init, newVarNode(t, loc));
        }
        if (ec) {
            int r;
            Method* cv = findConversion(ec, p, &r);
            if (!cv) errorAt(loc, "Cannot convert '%s' to '%s'", cxxTypeName(e->ty).c_str(), cxxTypeName(p).c_str());
            return convertTo(convCall(e, ec, cv, loc), p, loc);
        }
        // derived* -> base*
        if (isPtr(p) && (isPtr(e->ty) || e->ty->kind == TY_ARRAY)) {
            ClassInfo* bc = classOf(p->base), *dc = classOf(e->ty->base);
            if (bc && dc && bc != dc && isBaseOf(bc, dc)) return upcastPtr(e, dc, bc, p, loc);
        }
        if (p->isBool) return boolValue(e);
        checkAssignCompatCxx(p, e, loc);
        return newCast(e, p);
    }
    // derived pointer to base pointer with a null check when the offset is not zero
    Node* upcastPtr(Node* e, ClassInfo* dc, ClassInfo* bc, Type* p, const SrcLoc& loc) {
        BasePath bp = basePath(dc, bc);
        if (bp.count) errorAt(loc, "Ambiguous base class '%s'", bc->qname.c_str());
        if (!bp.vbase && bp.offset == 0) return newCast(e, p);
        Type* et = e->ty->kind == TY_ARRAY ? pointerTo(e->ty->base) : e->ty;
        Obj* t = newTemp(et);
        Node* set = newBinary(ND_ASSIGN, newVarNode(t, loc), e, loc);
        addType(set);
        Node* c = newNode(ND_COND, loc);
        c->cond = newVarNode(t, loc);
        c->then = newCast(toBasePtr(newVarNode(t, loc), dc, bc, loc), p);
        c->els = newCast(newNum(0, loc), p);
        Node* r = comma(set, c);
        addType(r);
        return r;
    }
    // base pointer to derived pointer (explicit cast)
    Node* downcastPtr(Node* e, ClassInfo* bc, ClassInfo* dc, Type* p, const SrcLoc& loc) {
        BasePath bp = basePath(dc, bc);
        if (bp.vbase) errorAt(loc, "Cannot cast from virtual base class '%s'", bc->qname.c_str());
        if (bp.offset == 0) return newCast(e, p);
        Obj* t = newTemp(e->ty);
        Node* set = newBinary(ND_ASSIGN, newVarNode(t, loc), e, loc);
        addType(set);
        Node* c = newNode(ND_COND, loc);
        c->cond = newVarNode(t, loc);
        c->then = ptrOffset(newVarNode(t, loc), -bp.offset, p);
        c->els = newCast(newNum(0, loc), p);
        Node* r = comma(set, c);
        addType(r);
        return r;
    }
    void checkAssignCompatCxx(Type* lt, Node* r, const SrcLoc& loc) {
        Type* rt = r->ty;
        if (isPtr(lt) && (isPtrLike(rt) || rt->kind == TY_FUNC)) {
            Type* rb = rt->kind == TY_FUNC ? rt : rt->base;
            if (lt->base->kind != TY_VOID && !sameType(lt->base, rb) && !(isInteger(lt->base) && isInteger(rb) && lt->base->size == rb->size && lt->base->kind == rb->kind)) {
                if (rb->kind == TY_VOID) errorAt(loc, "Cannot convert 'void *' to '%s'", cxxTypeName(lt).c_str());
                warnAt(loc, "Suspicious pointer conversion");
            }
            return;
        }
        checkAssignCompat(lt, r, loc);
    }
    Node* boolValue(Node* e) {
        e = toScalar(e);
        addType(e);
        Node* n = newBinary(ND_NE, e, newNum(0, e->loc), e->loc);
        addType(n);
        return newCast(n, tyBool);
    }

    // ---------------------------------------------------------- calls
    // call through an ND_METHODREF (lhs: pointer to the owner subobject) or ND_OVERLOADSET
    Node* cxxCall(Node* fn, std::vector<Node*>& args, const SrcLoc& loc) {
        if (fn->kind == ND_OVERLOADSET) {
            std::vector<Obj*> cands = fn->fnset;
            size_t nplain = cands.size();
            for (TemplateInfo* t : fn->tmpls) if (Obj* f = deduceAndInstantiate(t, args)) cands.push_back(f);
            if (cands.empty()) errorAt(loc, "Could not find a match for '%s(%s)'", fn->tmpls.empty() ? "?" : fn->tmpls[0]->name.c_str(), argTypesText(args).c_str());
            Obj* f = selectFunctionT(cands, nplain, args, loc, cands[0]->name);
            std::vector<Node*> a;
            appendConvertedArgs(f->ty, 0, f->ty, args, a, loc);
            return mkCall(f, a, loc);
        }
        // member function
        std::string nm = fn->methods[0]->owner->qname + "::" + fn->methods[0]->name;
        Method* m = selectMethod(fn->methods, args, loc, nm, nullptr);
        std::vector<Node*> a;
        if (m->isStatic) {
            if (fn->lhs && hasSideEffects(fn->lhs)) a.push_back(nullptr);
            a.clear();
            appendConvertedArgs(m->fn->ty, 0, m->sig, args, a, loc);
            return mkCall(m->fn, a, loc);
        }
        if (!fn->lhs) errorAt(loc, "Use . or -> to call '%s'", nm.c_str());
        Node* p = fn->lhs;   // pointer to the owner subobject (class of the candidates)
        ClassInfo* oc = classOf(p->ty->base);
        if (m->owner != oc) p = toBasePtr(p, oc, m->owner, loc);
        std::vector<Node*> rest;
        appendConvertedArgs(m->fn->ty, 1, m->sig, args, rest, loc);
        if (m->isVirtual && !fn->qualified) return virtualCallExpr(p, m->owner, m, rest, loc);
        a.push_back(newCast(p, m->fn->ty->params[0]));
        for (Node* x : rest) a.push_back(x);
        return mkCall(m->fn, a, loc);
    }
    bool hasSideEffects(Node* n) { (void)n; return false; }

    // ND_METHODREF for methods ms (from class owner at pointer p)
    Node* methodRef(Node* p, std::vector<Method*> ms, bool qualified, const SrcLoc& loc) {
        Node* n = newNode(ND_METHODREF, loc);
        n->lhs = p;
        n->methods = ms;
        n->qualified = qualified;
        n->ty = tyVoid;
        return n;
    }
    Node* overloadSetNode(Obj* f, const SrcLoc& loc) {
        std::vector<Obj*> s = overloadSet(f);
        if (s.size() == 1) return newVarNode(f, loc);
        Node* n = newNode(ND_OVERLOADSET, loc);
        n->fnset = s;
        for (Obj* o : s) o->isReferenced = true;
        n->ty = s[0]->ty;
        return n;
    }

    // member access obj.name (obj: lvalue of class c)
    Node* cxxMemberAccess(Node* obj, const std::string& name, const SrcLoc& loc, bool qualified = false, ClassInfo* qualClass = nullptr) {
        addType(obj);
        ClassInfo* c = classOf(obj->ty);
        if (!c) errorAt(loc, "Structure required on left side of . or .*");
        if (!c->complete) errorAt(loc, "Undefined structure '%s'", c->qname.c_str());
        ClassInfo* lc = qualClass ? qualClass : c;
        Node* base = obj;
        if (qualClass && qualClass != c) base = derefP(toBasePtr(addrOf(obj), c, qualClass, loc));
        LookupResult r;
        if (name == "~") {   // explicit destructor call obj.~X()
            Method* d = dtorOf(lc);
            if (!d) return methodRef(addrOf(base), {implicitDtorStub(lc)}, true, loc);
            return methodRef(addrOf(base), {d}, qualified, loc);
        }
        if (!lookupInClass(lc, name, r)) errorAt(loc, "'%s' is not a member of '%s'", name.c_str(), lc->qname.c_str());
        if (r.ambiguous) errorAt(loc, "Member is ambiguous: '%s::%s'", lc->qname.c_str(), name.c_str());
        if (r.member) return memberLvalue(base, lc, r, loc);
        if (!r.methods.empty()) return methodRef(ownerPtr(base, lc, r, loc), r.methods, qualified, loc);
        if (r.stat) {
            if (r.stat->var) { Node* v = newVarNode(r.stat->var, loc); return derefRef(v); }
            if (r.stat->enumTy) return newNum(r.stat->enumVal, loc, r.stat->enumTy->kind == TY_ENUM ? r.stat->enumTy : tyInt);
        }
        errorAt(loc, "Improper use of '%s'", name.c_str());
    }
    Method* implicitDtorStub(ClassInfo* c) {
        // trivial destructor call: generate an empty destructor so the call is valid
        return implicitDtor(c);
    }

    // ---------------------------------------------------------- operators
    bool isClassOperand(Node* n) { addType(n); return classOf(n->ty) != nullptr; }

    // find and call an overloaded operator; returns null to use the built-in operator
    Node* overloadOp(const std::string& op, std::vector<Node*> ops, const SrcLoc& loc, bool postfixInc = false) {
        if (!g_lang.cxx) return nullptr;
        bool anyClass = false;
        for (auto& o : ops) { o = derefRef(o); if (classOf(o->ty)) anyClass = true; }
        if (!anyClass) return nullptr;
        std::string name = "operator" + op;
        std::vector<Cand> cands;
        std::vector<std::vector<Node*>> argsPer;
        std::vector<Node*> explicitArgs(ops.begin() + 1, ops.end());
        if (postfixInc) explicitArgs.push_back(newNum(0, loc));
        // member candidates of the first operand's class
        if (ClassInfo* c = classOf(ops[0]->ty)) {
            LookupResult r;
            if (lookupInClass(c, name, r)) {
                for (Method* m : r.methods) {
                    Cand cd; cd.m = m; cd.fn = m->fn; cd.sig = m->sig; cd.member = true;
                    cd.obj = ops[0];
                    cands.push_back(cd);
                    argsPer.push_back(explicitArgs);
                }
            }
        }
        // non-member candidates
        std::vector<Node*> all = ops;
        if (postfixInc) all.push_back(newNum(0, loc));
        if (VarScope* sc = findVarGlobalFn(name)) {
            for (Obj* f : overloadSet(sc->var)) {
                Cand cd; cd.fn = f; cd.sig = f->ty;
                cands.push_back(cd);
                argsPer.push_back(all);
            }
        }
        if (cands.empty()) return nullptr;
        int b = pickBest(cands, all, &argsPer);
        if (b < 0) return nullptr;
        Cand& cd = cands[b];
        if (cd.member) {
            ClassInfo* c = classOf(ops[0]->ty);
            Node* p = toBasePtr(addrOf(ops[0]), c, cd.m->owner, loc);
            std::vector<Node*> rest;
            appendConvertedArgs(cd.m->fn->ty, 1, cd.m->sig, explicitArgs, rest, loc);
            if (cd.m->isVirtual) return virtualCallExpr(p, cd.m->owner, cd.m, rest, loc);
            std::vector<Node*> a{newCast(p, cd.m->fn->ty->params[0])};
            for (Node* x : rest) a.push_back(x);
            return mkCall(cd.m->fn, a, loc);
        }
        std::vector<Node*> a;
        appendConvertedArgs(cd.fn->ty, 0, cd.fn->ty, all, a, loc);
        return mkCall(cd.fn, a, loc);
    }
    VarScope* findVarGlobalFn(const std::string& name) {
        VarScope* sc = findVar(name);
        if (sc && sc->var && sc->var->isFunction) return sc;
        auto it = scopes[0].vars.find(name);
        if (it != scopes[0].vars.end() && it->second.var && it->second.var->isFunction) return &it->second;
        return nullptr;
    }

    // binary operator: overloaded, or built-in after applying conversion functions
    Node* binOp(const std::string& op, Node* l, Node* r, const SrcLoc& loc) {
        if (Node* o = overloadOp(op, {l, r}, loc)) return o;
        if (g_lang.cxx) {
            l = toScalar(l); r = toScalar(r);
            addType(l); addType(r);
            if (isAgg(l->ty) || isAgg(r->ty)) errorAt(loc, "Illegal structure operation");
        }
        return nullptr;
    }

    // class assignment a = b
    Node* classAssign(Node* l, Node* r, const SrcLoc& loc) {
        l = derefRef(l);
        r = derefRef(r);
        addType(l); addType(r);
        ClassInfo* c = classOf(l->ty);
        LookupResult lr;
        bool hasUser = false;
        if (lookupInClass(c, "operator=", lr) && !lr.methods.empty() && lr.owner == c) {
            for (Method* m : lr.methods) if (!m->implicit) hasUser = true;
        }
        if (hasUser) {
            if (Node* o = overloadOp("=", {l, r}, loc)) return o;
        }
        ClassInfo* rc = classOf(r->ty);
        if (rc && (rc == c || isBaseOf(c, rc))) {
            Node* src = rc == c ? r : derefP(toBasePtr(addrOf(r), rc, c, loc));
            if (src->kind == ND_FUNCALL || !cxxIsLvalue(src)) {
                if (!needsAssign(c)) { Node* a = newBinary(ND_ASSIGN, l, src, loc); addType(a); return a; }
                Obj* t = newTemp(c->ty);
                Node* st = newBinary(ND_ASSIGN, newVarNode(t, loc), src, loc);
                addType(st);
                return comma(st, assignObject(l, newVarNode(t, loc), c, loc));
            }
            return assignObject(l, src, c, loc);
        }
        // converting constructor / conversion function to a temporary, then assign
        Obj* t = newTemp(c->ty);
        Node* init = initObject(t, c, r, loc);
        addTempDtor(t);
        return comma(init, assignObject(l, newVarNode(t, loc), c, loc));
    }

    // ---------------------------------------------------------- new / delete
    Node* newExpr(const SrcLoc& loc, bool global) {
        std::vector<Node*> placement;
        if (is("(") && !isTypeAt(pos + 1)) {
            pos++;
            if (!is(")")) for (;;) { placement.push_back(assign()); if (consume(")")) break; skip(","); }
            else skip(")");
        }
        Type* ty;
        Node* count = nullptr;
        if (is("(") && isTypeAt(pos + 1)) {
            pos++;
            ty = typeName_();
            skip(")");
        } else {
            VarAttr a;
            ty = declspec(&a);
            ty = pointers(ty, nullptr, a.ptrMod);
            if (consume("[")) {
                count = expr();
                skip("]");
                while (consume("[")) { long long n = constExpr(); skip("]"); ty = arrayOf(ty, (int)n); }
            }
        }
        if (ty->kind == TY_ARRAY && !count) { count = newNum(ty->arrayLen, loc); ty = ty->base; }
        std::vector<Node*> args;
        bool hasInit = false;
        if (!count && consume("(")) {
            hasInit = true;
            if (!is(")")) for (;;) { args.push_back(assign()); if (consume(")")) break; skip(","); }
            else skip(")");
        }
        ClassInfo* c = classOf(ty);
        Type* pty = pointerTo(ty);
        if (count) {
            count = toScalar(count);
            Node* n = newCast(count, tySizeT);
            if (c && (needsCtor(c) || needsDtor(c))) {
                Obj* vn = runtimeFn("__rcc_vec_new", pointerTo(tyVoid), {tySizeT, tySizeT, pointerTo(funcType(tyVoid)), tyInt});
                Node* cf = needsCtor(c) ? newCast(addrOf(newVarNode(elementCtorFn(c), loc)), pointerTo(funcType(tyVoid))) : newCast(newNum(0, loc), pointerTo(funcType(tyVoid)));
                return newCast(mkCall(vn, {n, newNum(ty->size, loc, tySizeT), cf, newNum(needsDtor(c) ? 1 : 0, loc)}, loc), pty);
            }
            Node* sz = newBinary(ND_MUL, n, newNum(ty->size, loc, tySizeT), loc);
            return newCast(callOperatorNew(nullptr, sz, placement, loc, true, global), pty);
        }
        Node* size = newNum(ty->size, loc, tySizeT);
        Node* mem = newCast(callOperatorNew(global ? nullptr : c, size, placement, loc, false, global), pty);
        if (!c && !hasInit) return mem;
        if (c && !hasInit && !needsCtor(c)) return mem;
        Obj* t = newTemp(pty);
        Node* set = newBinary(ND_ASSIGN, newVarNode(t, loc), mem, loc);
        addType(set);
        Node* init;
        if (c) init = constructAt(newVarNode(t, loc), c, args, loc);
        else {
            if (args.size() > 1) errorAt(loc, "Too many initializers");
            Node* v = args.empty() ? newNum(0, loc) : convertTo(args[0], ty, loc);
            init = newBinary(ND_ASSIGN, derefP(newVarNode(t, loc)), v, loc);
            addType(init);
        }
        Node* cnd = newNode(ND_COND, loc);
        cnd->cond = newVarNode(t, loc);
        cnd->then = newCast(init ? init : newNum(0, loc), tyVoid);
        cnd->els = newCast(newNum(0, loc), tyVoid);
        cnd->ty = tyVoid;
        Node* r = comma(comma(set, cnd), newVarNode(t, loc));
        addType(r);
        return r;
    }
    bool isTypeAt(size_t p) {
        size_t save = pos;
        pos = p;
        bool r = isTypeStart();
        pos = save;
        return r;
    }
    Node* callOperatorNew(ClassInfo* c, Node* size, std::vector<Node*>& placement, const SrcLoc& loc, bool array, bool global) {
        std::vector<Node*> args{size};
        for (Node* p : placement) args.push_back(p);
        if (c && !global) {
            LookupResult r;
            if (lookupInClass(c, array ? "operator new[]" : "operator new", r) && !r.methods.empty()) {
                Method* m = selectMethod(r.methods, args, loc, "operator new", nullptr);
                std::vector<Node*> a;
                appendConvertedArgs(m->fn->ty, 0, m->sig, args, a, loc);
                return mkCall(m->fn, a, loc);
            }
        }
        std::string nm = array ? "operator new[]" : "operator new";
        VarScope* sc = findVarGlobalFn(nm);
        if (!sc && array) sc = findVarGlobalFn("operator new");
        if (sc) {
            Obj* f = selectFunction(overloadSet(sc->var), args, loc, nm);
            std::vector<Node*> a;
            appendConvertedArgs(f->ty, 0, f->ty, args, a, loc);
            return mkCall(f, a, loc);
        }
        if (!placement.empty()) errorAt(loc, "Could not find a match for 'operator new(%s)' (include new.h)", argTypesText(args).c_str());
        Obj* f = globalOperatorFn("operator new", false);
        return mkCall(f, {newCast(size, tySizeT)}, loc);
    }
    Node* deleteExpr(const SrcLoc& loc, bool global) {
        bool array = false;
        if (consume("[")) { if (!is("]")) expr(); skip("]"); array = true; }
        Node* p = castExpr();
        p = toScalar(p);
        addType(p);
        if (!isPtr(p->ty)) errorAt(loc, "Pointer required for delete");
        ClassInfo* c = classOf(p->ty->base);
        Node* vp;
        if (array && c && needsDtor(c)) {
            Obj* vd = runtimeFn("__rcc_vec_delete", tyVoid, {pointerTo(tyVoid), tySizeT, pointerTo(funcType(tyVoid))});
            Node* df = newCast(addrOf(newVarNode(elementDtorFn(c), loc)), pointerTo(funcType(tyVoid)));
            return mkCall(vd, {newCast(p, pointerTo(tyVoid)), newNum(p->ty->base->size, loc, tySizeT), df}, loc);
        }
        if (c && needsDtor(c) && !array) {
            Obj* t = newTemp(p->ty);
            Node* set = newBinary(ND_ASSIGN, newVarNode(t, loc), p, loc);
            addType(set);
            Node* d = destroyAt(newVarNode(t, loc), c, 3, true, loc);
            return comma(set, condExpr(newVarNode(t, loc), d, loc));
        }
        vp = newCast(p, pointerTo(tyVoid));
        return callOperatorDelete(global ? nullptr : c, vp, loc, array);
    }
