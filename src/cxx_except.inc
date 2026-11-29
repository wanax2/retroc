// cxx_except.inc - C++ front end, part 8: run-time type information and exceptions (Borland C++ 4.x)

    // ---------------------------------------------------------- type descriptors (type_info objects)
    std::map<std::string, Obj*> typeInfos;
    Type* stripCv(Type* t) {
        if (isRefTy(t)) t = t->base;
        if (t->isConst) { t = copyType(t); t->isConst = false; }
        return t;
    }
    std::string typeKeyName(Type* t) {
        t = stripCv(t);
        if (t->kind == TY_PTR) return typeKeyName(t->base) + " *";
        if (t->cls) return t->cls->qname;
        if (t->kind == TY_ENUM && !t->tag.empty()) return t->tag;
        if (t->isBool) return "bool";
        if (t->kind == TY_CHAR && t->tag == "signed") return "signed char";
        return typeName(t);
    }
    Obj* stringObj(const std::string& sv) {
        Obj* s = newAnonGVar(arrayOf(tyChar, (int)sv.size() + 1));
        s->isString = true;
        s->initData.assign(sv.begin(), sv.end());
        s->initData.push_back(0);
        s->hasInit = true;
        return s;
    }
    void collectBaseInfo(ClassInfo* top, ClassInfo* c, int off, std::vector<std::pair<ClassInfo*, int>>& out) {
        for (auto& b : c->bases) {
            int o = b.isVirtual ? vbaseObjOffset(top, b.cls) : off + b.offset;
            bool dup = false;
            for (auto& e : out) if (e.first == b.cls && e.second == o) dup = true;
            if (!dup) out.push_back({b.cls, o});
            collectBaseInfo(top, b.cls, o, out);
        }
    }
    Obj* typeInfoObj(Type* t) {
        t = stripCv(t);
        if (t->kind == TY_ARRAY) t = pointerTo(t->base);
        std::string nm = typeKeyName(t);
        auto it = typeInfos.find(nm);
        if (it != typeInfos.end()) return it->second;
        int dp = pointerTo(tyVoid)->size, is = tyInt->size;
        Obj* v = new Obj();
        v->name = "";
        std::string sym;
        for (char ch : nm) sym += (isalnum((unsigned char)ch) || ch == '_') ? ch : ch == '*' ? 'P' : '$';
        v->asmName = "@$ti$" + sym;
        v->ty = arrayOf(tyChar, 3 * dp + 2 * is);
        v->isDefinition = true; v->hasInit = true; v->isComdat = true;
        v->initData.assign(v->ty->size, 0);
        typeInfos[nm] = v;
        prog->globals.push_back(v);
        Obj* str = stringObj(nm);
        addPtrReloc(v, 0, str->asmName, dp);
        int kind = 0, nb = 0;
        if (t->kind == TY_PTR) {
            kind = 2;
            Obj* pt = typeInfoObj(t->base);
            addPtrReloc(v, dp, pt->asmName, dp);
        } else if (ClassInfo* c = classOf(t)) {
            kind = 1;
            std::vector<std::pair<ClassInfo*, int>> bl;
            if (c->complete) collectBaseInfo(c, c, 0, bl);
            nb = (int)bl.size();
            if (nb) {
                Obj* arr = new Obj();
                arr->name = "";
                arr->asmName = "@$tb$" + sym;
                arr->ty = arrayOf(tyChar, nb * (dp + is));
                arr->isDefinition = true; arr->hasInit = true; arr->isComdat = true;
                arr->initData.assign(arr->ty->size, 0);
                prog->globals.push_back(arr);
                for (int i = 0; i < nb; i++) {
                    Obj* bt = typeInfoObj(bl[i].first->ty);
                    addPtrReloc(arr, i * (dp + is), bt->asmName, dp);
                    for (int k = 0; k < is; k++) arr->initData[i * (dp + is) + dp + k] = (uint8_t)(bl[i].second >> (8 * k));
                }
                addPtrReloc(v, 2 * dp, arr->asmName, dp);
            }
        }
        for (int k = 0; k < is; k++) { v->initData[3 * dp + k] = (uint8_t)(kind >> (8 * k)); v->initData[3 * dp + is + k] = (uint8_t)(nb >> (8 * k)); }
        return v;
    }
    Type* typeInfoClassType(const SrcLoc& loc) {
        ClassInfo* c = classByTypeName("type_info");
        if (!c) errorAt(loc, "type_info is not declared: include typeinfo.h");
        return c->ty;
    }
    Node* typeInfoAddr(Type* t, const SrcLoc& loc) {
        return newCast(addrOf(newVarNode(typeInfoObj(t), loc)), pointerTo(tyVoid));
    }

    // typeid(type) / typeid(expr)
    Node* typeidExpr(const SrcLoc& loc) {
        pos++;
        skip("(");
        Type* tic = typeInfoClassType(loc);
        Node* p;
        if (isTypeStart() && !(cur().kind == TK_IDENT && isAt(pos + 1, "("))) {
            Type* t = typeName_();
            skip(")");
            p = typeInfoAddr(t, loc);
        } else {
            Node* e = cxxValue(expr());
            skip(")");
            addType(e);
            ClassInfo* c = classOf(e->ty);
            if (c && c->vptrOffset >= 0) {
                Obj* f = runtimeFn("__rcc_typeid", pointerTo(tyVoid), {pointerTo(tyVoid), tyInt});
                p = mkCall(f, {newCast(addrOf(e), pointerTo(tyVoid)), newNum(c->vptrOffset, loc)}, loc);
            } else p = typeInfoAddr(e->ty, loc);
        }
        return derefP(newCast(p, pointerTo(tic)));
    }

    // dynamic_cast<T>(e)
    Node* dynamicCast(Node* e, Type* ty, const SrcLoc& loc) {
        e = cxxValue(e);
        addType(e);
        bool ref = isRefTy(ty);
        Type* target = ref ? ty->base : (isPtr(ty) ? ty->base : nullptr);
        if (!target) errorAt(loc, "dynamic_cast needs a pointer or reference type");
        Node* src = ref ? addrOf(e) : e;
        addType(src);
        if (!isPtr(src->ty)) errorAt(loc, "dynamic_cast needs a pointer or reference operand");
        ClassInfo* sc = classOf(src->ty->base);
        ClassInfo* tc = classOf(target);
        if (sc && tc && (sc == tc || isBaseOf(tc, sc))) return ref ? derefP(convertTo(src, pointerTo(target), loc)) : convertTo(src, ty, loc);
        if (!sc || sc->vptrOffset < 0) errorAt(loc, "dynamic_cast source must be a polymorphic class");
        bool toVoid = target->kind == TY_VOID;
        if (!tc && !toVoid) errorAt(loc, "dynamic_cast target must be a class or void");
        Obj* f = runtimeFn("__rcc_dyncast", pointerTo(tyVoid), {pointerTo(tyVoid), tyInt, pointerTo(tyVoid), tyInt});
        Node* call = mkCall(f, {newCast(src, pointerTo(tyVoid)), newNum(sc->vptrOffset, loc),
                                toVoid ? newCast(newNum(0, loc), pointerTo(tyVoid)) : typeInfoAddr(target, loc), newNum(toVoid, loc)}, loc);
        if (!ref) return newCast(call, ty);
        Obj* t = newTemp(pointerTo(target));
        Node* set = newBinary(ND_ASSIGN, newVarNode(t, loc), newCast(call, pointerTo(target)), loc);
        addType(set);
        Node* chk = condExpr(newUnary(ND_NOT, newVarNode(t, loc), loc), mkCall(runtimeFn("__rcc_bad_cast", tyVoid, {}), {}, loc), loc);
        return comma(comma(set, chk), derefP(newVarNode(t, loc)));
    }

    // ---------------------------------------------------------- throw
    Node* throwExpr(const SrcLoc& loc) {
        pos++;
        if (is(";") || is(")") || is(",") || is(":") || is("]")) return mkCall(runtimeFn("__rcc_rethrow", tyVoid, {}), {}, loc);
        Node* e = cxxValue(assign());
        addType(e);
        Type* t = e->ty;
        if (t->kind == TY_ARRAY) t = pointerTo(t->base);
        else if (t->kind == TY_FUNC) t = pointerTo(t);
        t = stripCv(t);
        if (isAgg(t) && !classOf(t)) errorAt(loc, "Cannot throw this type");
        Obj* p = newTemp(pointerTo(t));
        Obj* xa = runtimeFn("__rcc_xalloc", pointerTo(tyVoid), {tyULong});
        Node* set = newBinary(ND_ASSIGN, newVarNode(p, loc), newCast(mkCall(xa, {newNum(t->size, loc, tyULong)}, loc), pointerTo(t)), loc);
        addType(set);
        Node* init;
        ClassInfo* c = classOf(t);
        if (c) init = constructAt(newVarNode(p, loc), c, {e}, loc);
        else { init = newBinary(ND_ASSIGN, derefP(newVarNode(p, loc)), convertTo(e, t, loc), loc); addType(init); }
        Type* dfp = pointerTo(funcType(tyVoid));
        Node* dtor = newCast(newNum(0, loc), dfp);
        if (c) if (Method* d = dtorOf(c)) dtor = newCast(addrOf(newVarNode(d->fn, loc)), dfp);
        Obj* th = runtimeFn("__rcc_throw", tyVoid, {pointerTo(tyVoid), pointerTo(tyVoid), dfp});
        Node* call = mkCall(th, {newCast(newVarNode(p, loc), pointerTo(tyVoid)), typeInfoAddr(t, loc), dtor}, loc);
        Node* r = comma(comma(set, init), call);
        addType(r);
        return newCast(r, tyVoid);
    }

    // ---------------------------------------------------------- try / catch
    Node* tryStmt(bool fnBody) {
        (void)fnBody;
        SrcLoc loc = cur().loc;
        skip("try");
        int frameSize = g_target.win64 ? 256 : 96;
        Obj* fr = newTemp(arrayOf(tyChar, frameSize));
        auto frp = [&]() { return newCast(addrOf(newVarNode(fr, loc)), pointerTo(tyVoid)); };
        Type* vp = pointerTo(tyVoid);
        Node* blk = newNode(ND_BLOCK, loc);
        blk->body.push_back(exprStmtNode(mkCall(runtimeFn("__rcc_try_enter", tyVoid, {vp}), {frp()}, loc)));
        // setjmp as a statement of its own: nothing may be on the operand stack when it returns twice
        blk->body.push_back(exprStmtNode(mkCall(runtimeFn("setjmp", tyInt, {vp}), {frp()}, loc)));
        Node* ifn = newNode(ND_IF, loc);
        ifn->cond = newUnary(ND_NOT, mkCall(runtimeFn("__rcc_try_thrown", tyInt, {vp}), {frp()}, loc), loc);
        // try body: leaving it (normally, by return, break...) pops the frame
        cleanups.push_back({mkCall(runtimeFn("__rcc_try_leave", tyVoid, {vp}), {frp()}, loc)});
        Node* tb = newNode(ND_BLOCK, loc);
        skip("{");
        tb->body.push_back(cxxCompound(loc));
        if (Node* d = cleanupCalls(cleanups.size() - 1)) tb->body.push_back(exprStmtNode(d));
        cleanups.pop_back();
        ifn->then = tb;
        // handlers
        Node** next = &ifn->els;
        if (!is("catch")) err("'catch' expected");
        while (is("catch")) {
            SrcLoc hl = cur().loc;
            pos++;
            skip("(");
            Type* ht = nullptr;
            std::string name;
            if (!consume("...")) {
                VarAttr a;
                Type* bt = declspec(&a);
                ht = declarator(bt, &name, &a);
            }
            skip(")");
            Node* h = newNode(ND_IF, hl);
            h->cond = mkCall(runtimeFn("__rcc_catch", tyInt, {vp, vp}), {frp(), ht ? typeInfoAddr(ht, hl) : newCast(newNum(0, hl), vp)}, hl);
            Node* hb = newNode(ND_BLOCK, hl);
            enterScope();
            cleanups.push_back({mkCall(runtimeFn("__rcc_catch_end", tyVoid, {vp}), {frp()}, hl)});
            if (ht && !name.empty()) {
                Node* adj = mkCall(runtimeFn("__rcc_catch_adj", vp, {vp}), {frp()}, hl);
                if (isRefTy(ht)) {
                    Obj* v = newLVar(name, ht);
                    Node* a = newBinary(ND_ASSIGN, newVarNode(v, hl), newCast(adj, ht), hl);
                    addType(a);
                    hb->body.push_back(exprStmtNode(a));
                } else if (ClassInfo* c = classOf(ht)) {
                    Obj* v = newLVar(name, ht);
                    hb->body.push_back(exprStmtNode(copyConstructAt(addrOf(newVarNode(v, hl)), c, derefP(newCast(adj, pointerTo(ht))), hl, true)));
                    if (Node* d = destroyAt(addrOf(newVarNode(v, hl)), c, 2, false, hl)) cleanups.back().push_back(d);
                } else {
                    Obj* v = newLVar(name, ht);
                    Node* a = newBinary(ND_ASSIGN, newVarNode(v, hl), derefP(newCast(adj, pointerTo(ht))), hl);
                    addType(a);
                    hb->body.push_back(exprStmtNode(a));
                }
            }
            skip("{");
            hb->body.push_back(cxxCompound(hl));
            if (Node* d = cleanupCalls(cleanups.size() - 1)) hb->body.push_back(exprStmtNode(d));
            cleanups.pop_back();
            leaveScope();
            h->then = hb;
            *next = h;
            next = &h->els;
        }
        *next = exprStmtNode(mkCall(runtimeFn("__rcc_rethrow_from", tyVoid, {vp}), {frp()}, loc));
        blk->body.push_back(ifn);
        return blk;
    }

    // register a constructed automatic object so a throw destroys it; returns the matching unregister call
    Node* registerUnwind(Node* objAddr, ClassInfo* c, Node** pushOut, const SrcLoc& loc) {
        *pushOut = nullptr;
        if (!g_lang.exceptions || !curFn) return nullptr;
        Method* d = dtorOf(c);
        if (!d) return nullptr;
        int ps = pointerTo(tyVoid)->size;
        Obj* node = newTemp(arrayOf(tyChar, 3 * std::max(ps, pointerTo(funcType(tyVoid))->size)));
        Type* vp = pointerTo(tyVoid);
        Type* dfp = pointerTo(funcType(tyVoid));
        *pushOut = mkCall(runtimeFn("__rcc_xpush", tyVoid, {vp, vp, dfp}),
                          {newCast(addrOf(newVarNode(node, loc)), vp), newCast(objAddr, vp), newCast(addrOf(newVarNode(d->fn, loc)), dfp)}, loc);
        return mkCall(runtimeFn("__rcc_xpop", tyVoid, {vp}), {newCast(addrOf(newVarNode(node, loc)), vp)}, loc);
    }
