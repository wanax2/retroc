// cxx_stmt.inc - C++ front end, part 5: parameters, declarations, statements, function definitions,
// global objects and static initialization.

    // ---------------------------------------------------------- parameters
    Type* cxxFuncParams(Type* fn) {
        fn->hasProto = true;
        if (consume(")")) { cxxFnSuffix(fn); return fn; }
        if (is("void") && isAt(pos + 1, ")")) { pos += 2; cxxFnSuffix(fn); return fn; }
        for (;;) {
            if (consume("...")) { fn->variadic = true; skip(")"); break; }
            VarAttr pattr;
            Type* bt = declspec(&pattr);
            std::string name;
            ClassInfo* dq = declQual;
            Type* ct = convType;
            Type* pt = declarator(bt, &name, &pattr);
            declQual = dq;
            convType = ct;
            if (pt->kind == TY_ARRAY) pt = pointerTo(pt->base);
            else if (pt->kind == TY_FUNC) pt = pointerTo(pt);
            if (pt->kind == TY_VOID) err("Parameter cannot be void");
            fn->params.push_back(pt);
            fn->paramNames.push_back(name);
            if (consume("=")) {
                size_t start = pos;
                int depth = 0;
                while (cur().kind != TK_EOF) {
                    if (depth == 0 && (is(",") || is(")"))) break;
                    if (is("(") || is("[")) depth++;
                    else if (is(")") || is("]")) depth--;
                    pos++;
                }
                fn->defaultArgs.resize(fn->params.size(), {0, 0});
                fn->defaultArgs.back() = {start, pos};
            } else if (!fn->defaultArgs.empty()) {
                fn->defaultArgs.resize(fn->params.size(), {0, 0});
            }
            if (consume(")")) break;
            if (consume("...")) { fn->variadic = true; skip(")"); break; }
            skip(",");
        }
        if (!fn->defaultArgs.empty()) fn->defaultArgs.resize(fn->params.size(), {0, 0});
        cxxFnSuffix(fn);
        return fn;
    }
    void cxxFnSuffix(Type* fn) {
        for (;;) {
            if (consume("const") || consume("__const")) { fn->isConst = true; continue; }
            if (consume("volatile") || consume("__volatile")) continue;
            if (is("throw")) { pos++; skip("("); skipBalanced("(", ")"); continue; }
            break;
        }
    }

    // ---------------------------------------------------------- functions (overloading, linkage)
    int externCDepth = 0;
    Obj* declareFunction(const std::string& name, Type* ty, VarAttr* attr, const SrcLoc& loc, bool global = true) {
        (void)global;
        VarScope& vs = declScope().vars[name];
        Obj* first = (vs.var && vs.var->isFunction) ? vs.var : nullptr;
        if (vs.var && !vs.var->isFunction) errorAt(loc, "Multiple declaration for '%s'", name.c_str());
        if (first) {
            for (Obj* o : overloadSet(first)) {
                if (!sameParams(o->ty, ty)) continue;
                if (!sameType(o->ty->base, ty->base) && !(o->ty->base->kind == TY_INT && ty->base->kind == TY_INT))
                    errorAt(loc, "Type mismatch in redeclaration of '%s'", name.c_str());
                // keep default arguments from either declaration
                if (!ty->defaultArgs.empty() && o->ty->defaultArgs.empty()) o->ty->defaultArgs = ty->defaultArgs;
                if (attr->ccSet) o->ty->cc = attr->cc;
                return o;
            }
            if (first->externC && (externCDepth || attr->externC))
                errorAt(loc, "Overloaded function '%s' cannot have C linkage", name.c_str());
        }
        Obj* f = new Obj();
        f->name = name;
        f->ty = ty;
        f->isFunction = true;
        f->isExtern = true;
        f->loc = loc;
        if (attr->ccSet) ty->cc = attr->cc;
        if (attr->isInterrupt) ty->isInterrupt = true;
        f->externC = externCDepth > 0 || attr->externC || ((name == "main" || name == "WinMain") && nsStack.empty());
        if (f->externC) f->asmName = ty->cc == CALL_PASCAL ? toUpper(name) : "_" + name;
        else f->asmName = mangleFn(nsStack.empty() ? "" : nsStack.back()->qname, name, ty, false);
        if (attr->isStatic) { f->isStatic = true; makeLocalFn(f); }
        if (first) {
            if (first->overloads.empty()) first->overloads.push_back(first);
            first->overloads.push_back(f);
        } else vs.var = f;
        prog->globals.push_back(f);
        return f;
    }
    // method named by a qualified declarator (A::f) with the given type
    Method* findMethodDecl(ClassInfo* c, const std::string& rawName, Type* ty, const SrcLoc& loc) {
        std::string name = rawName;
        if (isClassName(c, name)) name = "$ctor";
        else if (name[0] == '~' && isClassName(c, name.substr(1))) name = "$dtor";
        bool conv = name == "operator $conv";
        for (Method* m : c->methods) {
            if (m->name != name || m->implicit) continue;
            if (conv) { if (sameType(m->sig->base, convType)) return m; continue; }
            if (sameParams(m->sig, ty) && m->isConst == ty->isConst) return m;
        }
        for (Method* m : c->methods) if (m->name == name && !m->implicit && sameParams(m->sig, ty)) return m;
        errorAt(loc, "'%s' is not a member of '%s'", rawName.c_str(), c->qname.c_str());
    }

    // ---------------------------------------------------------- function bodies
    Node* dtorReturn = nullptr;     // label node returns in a destructor body jump to
    size_t brkDepth = 0, contDepth = 0;

    // parse a function body at pos (mem-initializers, "{"), for fn (member or not)
    void cxxFunctionBody(Obj* fn, const SrcLoc& loc, std::vector<ClassInfo*>* extraScopes = nullptr) {
        FnState st = saveFn();
        Node* savedDtorRet = dtorReturn;
        size_t sbd = brkDepth, scd = contDepth;
        Method* m = fn->method;
        // class scopes (outermost first) so member names resolve
        std::vector<ClassInfo*> chain;
        if (m) for (ClassInfo* c = m->owner; c; c = c->outer) chain.insert(chain.begin(), c);
        if (extraScopes) chain = *extraScopes;
        for (ClassInfo* c : chain) { enterScope(); scopes.back().cls = c; }
        if (fn->isDefinition && fn->body) errorAt(loc, "Body has already been defined for function '%s'", fn->name.c_str());
        beginFn(fn);
        g_curFunction = fn->name;
        Node* body = newNode(ND_BLOCK, loc);
        std::vector<MemInit> inits;
        if (consume(":")) {
            if (!m || !m->isCtor) err("Only constructors can have initializers");
            do {
                MemInit mi;
                mi.loc = cur().loc;
                bool global;
                ClassInfo* q = parseNestedNameSpecifier(&global);
                std::string nm = getIdent();
                ClassInfo* bc = q ? nestedClass(q, nm) : nullptr;
                if (!bc && !q) {
                    // a member name, or a base class name
                    bool isMember = false;
                    for (auto& mm : m->owner->ty->members) if (mm.name == nm) { mi.member = &mm; isMember = true; }
                    if (!isMember) {
                        bc = classByTypeName(nm);
                        if (!bc && isTemplateName(nm)) { pos--; bc = templateIdClass(); }
                    }
                }
                if (bc) {
                    bool ok = false;
                    for (auto& b : m->owner->bases) if (b.cls == bc) ok = true;
                    for (auto& v : m->owner->vbaseObjs) if (v.first == bc) ok = true;
                    if (!ok) errorAt(mi.loc, "'%s' is not a base class of '%s'", bc->qname.c_str(), m->owner->qname.c_str());
                    mi.base = bc;
                } else if (!mi.member) errorAt(mi.loc, "'%s' is not a member of '%s'", nm.c_str(), m->owner->qname.c_str());
                skip("(");
                if (!is(")")) for (;;) { mi.args.push_back(assign()); if (consume(")")) break; skip(","); }
                else skip(")");
                inits.push_back(mi);
            } while (consume(","));
        }
        if (m && m->isCtor) {
            Node* pro = ctorPrologue(m->owner, inits, loc);
            if (pro) body->body.push_back(exprStmtNode(fullExpr(pro, false)));
        }
        // destructors of by-value class parameters run when the function returns
        cleanups.push_back({});
        size_t firstParam = (m && !m->isStatic) ? 1 : 0;
        for (size_t i = firstParam; i < fn->params.size(); i++) {
            Obj* p = fn->params[i];
            if (ClassInfo* pc = classOf(p->ty)) if (!isRefTy(p->ty)) if (Node* d = destroyAt(addrOf(newVarNode(p, loc)), pc, 2, false, loc)) cleanups.back().push_back(d);
        }
        Node* endLabel = nullptr;
        if (m && m->isDtor) {
            endLabel = newNode(ND_LABEL, loc);
            endLabel->uniqueLabel = ++labelCounter;
            endLabel->label = "$dtor_end";
            endLabel->lhs = newNode(ND_BLOCK, loc);
            dtorReturn = endLabel;
            // virtual calls inside the destructor use this class's functions
            Node* sv = setVptrs(m->owner, newVarNode(fn->params[0], loc), nullptr, loc);
            if (sv) body->body.push_back(exprStmtNode(sv));
        } else dtorReturn = nullptr;
        brkDepth = contDepth = 0;
        if (is("try")) body->body.push_back(tryStmt(true));
        else { skip("{"); body->body.push_back(compoundStmt(loc)); }
        Node* pc = cleanupCalls(cleanups.size() - 1);
        cleanups.pop_back();
        if (pc) body->body.push_back(exprStmtNode(pc));
        if (endLabel) {
            body->body.push_back(endLabel);
            Node* ep = dtorEpilogue(m->owner, fn, loc);
            if (ep) body->body.push_back(exprStmtNode(ep));
        }
        endFn(fn, body);
        for (size_t i = 0; i < chain.size(); i++) leaveScope();
        dtorReturn = savedDtorRet;
        brkDepth = sbd; contDepth = scd;
        restoreFn(st);
        g_curFunction = curFn ? curFn->name : "";
    }

    // ---------------------------------------------------------- statements
    // is the current token the start of a declaration (in a block)?
    bool isDeclStart() {
        if (!isTypename(cur())) return false;
        if (isAt(pos + 1, ":") && !isAt(pos + 1, "::")) return false;
        if (!g_lang.cxx) return true;
        if (cur().kind == TK_IDENT && isTemplateName(cur().text)) return templateDeclLooksLikeDecl();
        if (findTypedef(cur()) && isAt(pos + 1, "::")) {
            size_t save = pos;
            Type* t = tryQualifiedType();
            bool r = t && !is("(") && !is("::");
            pos = save;
            return r;
        }
        if (findTypedef(cur()) && (isAt(pos + 1, "(") || isAt(pos + 1, ".") || isAt(pos + 1, "->"))) {
            // T(...) : functional cast, unless "T (*name)" / "T (&name)" style declarator
            if (isAt(pos + 2, "*") || isAt(pos + 2, "&")) return true;
            return false;
        }
        return true;
    }

    Node* cxxCompound(const SrcLoc& loc) {
        Node* n = newNode(ND_BLOCK, loc);
        enterScope();
        cleanups.push_back({});
        while (!consume("}")) {
            if (cur().kind == TK_EOF) errorAt(loc, "Compound statement missing }");
            if (pragmaPack()) continue;
            if (consume(";")) continue;
            if (g_lang.bc5 && is("using")) { usingDecl(); continue; }
            if (isDeclStart()) {
                VarAttr attr;
                Type* bt = declspec(&attr);
                if (attr.isTypedef) { parseTypedef(bt, &attr); continue; }
                if (attr.isExtern) { globalDeclInBlock(bt, &attr); continue; }
                n->body.push_back(cxxDeclaration(bt, &attr));
                continue;
            }
            n->body.push_back(stmt());
        }
        Node* d = cleanupCalls(cleanups.size() - 1);
        if (d) n->body.push_back(exprStmtNode(d));
        cleanups.pop_back();
        leaveScope();
        return n;
    }

    // local declaration (C++): constructors, references, dynamic initializers
    Node* cxxDeclaration(Type* bt, VarAttr* attr) {
        Node* block = newNode(ND_BLOCK, cur().loc);
        bool first = true;
        while (!consume(";")) {
            if (!first && !is(",")) errorAt(prevLoc(), "Declaration missing ;");
            if (!first) skip(",");
            first = false;
            std::string name;
            SrcLoc nloc = cur().loc;
            allowCtorInit = true;
            declQual = nullptr;
            Type* ty = declarator(bt, &name, attr, &nloc);
            allowCtorInit = false;
            if (ty->kind == TY_VOID) errorAt(nloc, "Variable '%s' cannot be void", name.c_str());
            if (name.empty()) {
                if (isAgg(bt) || bt->kind == TY_ENUM) continue;
                errorAt(nloc, "Declaration syntax error");
            }
            if (ty->kind == TY_FUNC) {
                Obj* f = declareFunction(name, ty, attr, nloc);
                pushScope(name).var = declScope().vars[name].var;
                (void)f;
                continue;
            }
            ClassInfo* c = classOf(ty);
            if (attr->isStatic) { block->body.push_back(staticLocal(name, ty, attr, nloc)); continue; }
            if (scopes.back().vars.count(name) && scopes.back().vars[name].var) errorAt(nloc, "Multiple declaration for '%s'", name.c_str());
            if (isRefTy(ty)) {
                Obj* v = newLVar(name, ty);
                v->loc = nloc;
                if (!consume("=")) errorAt(nloc, "Reference variable '%s' must be initialized", name.c_str());
                Node* e = assign();
                Node* a = newBinary(ND_ASSIGN, newVarNode(v, nloc), bindReference(e, ty, nloc), nloc);
                addType(a);
                // a temporary bound to a reference lives as long as the reference
                std::vector<TempD> keep;
                for (auto& t : tempDtors) keep.push_back(t);
                tempDtors.clear();
                block->body.push_back(exprStmtNode(a));
                for (auto& t : keep) cleanups.back().push_back(t.dtor);
                continue;
            }
            Obj* v = newLVar(name, ty);
            v->loc = nloc;
            if (attr->isConst && isInteger(ty)) v->isConstObj = true;
            Node* init = nullptr;
            if (c) {
                if (!ty->complete) errorAt(nloc, "Size of '%s' is unknown or zero", name.c_str());
                if (c->abstract) errorAt(nloc, "Cannot create instance of abstract class '%s'", c->qname.c_str());
                if (consume("(")) {
                    std::vector<Node*> args;
                    if (!is(")")) for (;;) { args.push_back(assign()); if (consume(")")) break; skip(","); }
                    else skip(")");
                    init = constructAt(addrOf(newVarNode(v, nloc)), c, args, nloc);
                } else if (consume("=")) {
                    if (is("{") && !needsCtor(c)) {
                        init = lvarInitializer(v, nloc);
                    } else {
                        Node* e = assign();
                        e = derefRef(e);
                        addType(e);
                        if (e->kind == ND_FUNCALL && e->retBuf && classOf(e->ty) == c) {
                            // construct the result directly in the variable
                            cancelTempDtor(e->retBuf);
                            e->retBuf = v;
                            init = e;
                        } else init = initObject(v, c, e, nloc);
                    }
                } else init = constructAt(addrOf(newVarNode(v, nloc)), c, {}, nloc);
                if (init) block->body.push_back(exprStmtNode(fullExpr(init, false)));
                if (Node* d = destroyAt(addrOf(newVarNode(v, nloc)), c, 2, false, nloc)) {
                    Node* push;
                    Node* pop = registerUnwind(addrOf(newVarNode(v, nloc)), c, &push, nloc);
                    if (push) block->body.push_back(exprStmtNode(push));
                    cleanups.back().push_back(pop ? comma(pop, d) : d);
                }
                continue;
            }
            if (ty->kind == TY_ARRAY && ty->arrayLen < 0 && !is("=")) errorAt(nloc, "Size of '%s' is unknown or zero", name.c_str());
            Type* et = ty;
            while (et->kind == TY_ARRAY) et = et->base;
            ClassInfo* ec = classOf(et);
            if (ec && ty->kind == TY_ARRAY) {
                if (consume("=")) {
                    // A a[] = { A(1), 2, ... }
                    skip("{");
                    std::vector<Node*> elems;
                    while (!consumeEnd()) { if (!elems.empty()) skip(","); if (consumeEnd()) break; elems.push_back(assign()); }
                    if (ty->arrayLen < 0) { ty = arrayOf(et, (int)elems.size()); v->ty = ty; }
                    Node* e = nullptr;
                    for (int i = 0; i < ty->arrayLen; i++) {
                        Node* ep = ptrOffset(addrOf(newVarNode(v, nloc)), i * et->size, pointerTo(et));
                        if (i < (int)elems.size()) {
                            Obj* tmp = newTemp(pointerTo(et));
                            Node* set = newBinary(ND_ASSIGN, newVarNode(tmp, nloc), ep, nloc);
                            addType(set);
                            Node* ex = derefRef(elems[i]);
                            addType(ex);
                            Node* ci = constructAt(newVarNode(tmp, nloc), ec, {ex}, nloc);
                            e = comma(e, comma(set, ci));
                        } else e = comma(e, constructAt(ep, ec, {}, nloc));
                    }
                    if (e) block->body.push_back(exprStmtNode(fullExpr(e, false)));
                } else if (Node* ca = constructArray(newVarNode(v, nloc), ty, nloc)) block->body.push_back(exprStmtNode(ca));
                if (Node* d = destroyArray(newVarNode(v, nloc), ty, nloc)) cleanups.back().push_back(d);
                continue;
            }
            if (consume("=")) {
                if (is("{") || ty->kind == TY_ARRAY) {
                    block->body.push_back(exprStmtNode(lvarInitializer(v, nloc)));
                } else {
                    Node* e = assign();
                    addType(e);
                    if (v->isConstObj && isConstExpr(e)) { v->hasConstVal = true; v->constVal = eval(e); }
                    Node* a = newBinary(ND_ASSIGN, newVarNode(v, nloc), convertTo(e, ty, nloc), nloc);
                    addType(a);
                    block->body.push_back(exprStmtNode(fullExpr(a, false)));
                }
            } else if (consume("(")) {
                // int x(5);
                Node* e = assign();
                skip(")");
                Node* a = newBinary(ND_ASSIGN, newVarNode(v, nloc), convertTo(e, ty, nloc), nloc);
                addType(a);
                block->body.push_back(exprStmtNode(fullExpr(a, false)));
            }
            if (v->ty->size == 0 && v->ty->kind != TY_ARRAY) errorAt(nloc, "Size of '%s' is unknown or zero", name.c_str());
            if (v->ty->kind == TY_ARRAY && v->ty->arrayLen < 0) errorAt(nloc, "Size of '%s' is unknown or zero", name.c_str());
        }
        return block;
    }

    // static local: constant initializer as in C, otherwise initialized on first execution
    Node* staticLocal(const std::string& name, Type* ty, VarAttr* attr, const SrcLoc& nloc) {
        (void)attr;
        Obj* v = new Obj();
        v->name = name; v->ty = ty; v->isStatic = true; v->isDefinition = true;
        v->asmName = strfmt("@%s@%s@%d", modName.c_str(), name.c_str(), uniqueId++);
        v->loc = nloc;
        pushScope(name).var = v;
        prog->globals.push_back(v);
        ClassInfo* c = classOf(ty);
        Type* et = ty; while (et->kind == TY_ARRAY) et = et->base;
        ClassInfo* ec = classOf(et);
        Node* init = nullptr;
        if (c && !isRefTy(ty)) {
            if (consume("(")) {
                std::vector<Node*> args;
                if (!is(")")) for (;;) { args.push_back(assign()); if (consume(")")) break; skip(","); }
                else skip(")");
                init = constructAt(addrOf(newVarNode(v, nloc)), c, args, nloc);
            } else if (consume("=")) {
                if (is("{") && !needsCtor(c)) { gvarInitializer(v); return newNode(ND_BLOCK, nloc); }
                init = initObject(v, c, assign(), nloc);
            } else init = constructAt(addrOf(newVarNode(v, nloc)), c, {}, nloc);
            if (!init && !needsDtor(c)) return newNode(ND_BLOCK, nloc);
            init = comma(init, registerGlobalDtor(v, nloc));
        } else if (ec && ty->kind == TY_ARRAY) {
            init = comma(constructArray(newVarNode(v, nloc), ty, nloc), registerGlobalDtor(v, nloc));
            if (!init) return newNode(ND_BLOCK, nloc);
        } else {
            if (!consume("=")) return newNode(ND_BLOCK, nloc);
            if (is("{")) { gvarInitializer(v); return newNode(ND_BLOCK, nloc); }
            size_t save = pos;
            Node* e = assign();
            if (isStaticInit(e, ty)) { pos = save; gvarInitializer(v); return newNode(ND_BLOCK, nloc); }
            if (isRefTy(ty)) init = newBinary(ND_ASSIGN, newVarNode(v, nloc), bindReference(e, ty, nloc), nloc);
            else init = newBinary(ND_ASSIGN, newVarNode(v, nloc), convertTo(e, ty, nloc), nloc);
            addType(init);
        }
        // guard flag
        Obj* g = new Obj();
        g->name = ""; g->ty = tyChar; g->isStatic = true; g->isDefinition = true;
        g->asmName = strfmt("@%s@%s@g%d", modName.c_str(), name.c_str(), uniqueId++);
        prog->globals.push_back(g);
        Node* n = newNode(ND_IF, nloc);
        n->cond = newUnary(ND_NOT, newVarNode(g, nloc), nloc);
        Node* setg = newBinary(ND_ASSIGN, newVarNode(g, nloc), newNum(1, nloc), nloc);
        addType(setg);
        n->then = exprStmtNode(fullExpr(comma(setg, init), false));
        return n;
    }
    bool isStaticInit(Node* e, Type* ty) {
        try {
            addType(e);
            if (isAgg(e->ty) || classOf(e->ty)) return false;
            std::string l;
            Node* c = isRefTy(ty) ? addrOf(e) : newCast(e, ty);
            if (isFlonum(ty)) { evalDouble(c); return true; }
            eval2(c, &l);
            return true;
        } catch (CompileError&) {
            return false;
        }
    }

    // ---------------------------------------------------------- global objects
    Obj* initFnObj = nullptr;
    std::vector<Obj*>* initLocals = nullptr;
    std::vector<Node*> initStmts;
    struct InitCtx { Obj* fn; std::vector<Obj*>* locals; std::vector<TempD> temps; };
    InitCtx enterInit() {
        if (!initFnObj) {
            initFnObj = new Obj();
            initFnObj->name = "$sinit";
            initFnObj->asmName = "@" + modName + "@$sinit";
            initFnObj->ty = funcType(tyVoid);
            initFnObj->ty->hasProto = true;
            initFnObj->ty->isFarFunc = g_model.farCode;
            initFnObj->isFunction = true;
            initLocals = new std::vector<Obj*>();
        }
        InitCtx c{curFn, curLocals, tempDtors};
        curFn = initFnObj;
        curLocals = initLocals;
        tempDtors.clear();
        return c;
    }
    void leaveInit(InitCtx& c) { curFn = c.fn; curLocals = c.locals; tempDtors = c.temps; }
    void addInit(Node* e) { if (e) initStmts.push_back(exprStmtNode(fullExpr(e, false))); }

    Type* dtorLinkType() {
        if (dtorLinkTy) return dtorLinkTy;
        Type* t = structType();
        t->tag = "__dtorlink";
        Member a; a.name = "next"; a.ty = pointerTo(tyVoid);
        Member b; b.name = "fn"; b.ty = pointerTo(funcType(tyVoid));
        t->members = {a, b};
        int saved = g_target.packing;
        packStack.push_back(g_target.win64 ? 8 : 2);
        layoutStruct(t);
        packStack.pop_back();
        (void)saved;
        t->complete = true;
        dtorLinkTy = t;
        return t;
    }
    Type* dtorLinkTy = nullptr;
    // expression registering the destructor of static object v to run at exit
    Node* registerGlobalDtor(Obj* v, const SrcLoc& loc) {
        Type* ty = v->ty;
        Node* d;
        FnState st = saveFn();
        Obj* th = new Obj();
        th->name = "";
        th->asmName = strfmt("@%s@$gd%d", modName.c_str(), uniqueId++);
        th->ty = funcType(tyVoid); th->ty->hasProto = true; th->ty->isFarFunc = g_model.farCode;
        th->isFunction = true; th->isStatic = true;
        beginFn(th);
        if (ty->kind == TY_ARRAY) d = destroyArray(newVarNode(v, loc), ty, loc);
        else d = destroyAt(addrOf(newVarNode(v, loc)), classOf(ty), 2, false, loc);
        Node* body = newNode(ND_BLOCK, loc);
        if (d) body->body.push_back(exprStmtNode(d));
        endFn(th, body);
        restoreFn(st);
        if (!d) return nullptr;
        prog->globals.push_back(th);
        Type* lt = dtorLinkType();
        Obj* link = new Obj();
        link->name = "";
        link->asmName = strfmt("@%s@$dl%d", modName.c_str(), uniqueId++);
        link->ty = lt;
        link->isDefinition = true; link->isStatic = true; link->hasInit = true;
        link->initData.assign(lt->size, 0);
        addPtrReloc(link, lt->members[1].offset, th->asmName, lt->members[1].ty->size);
        prog->globals.push_back(link);
        Obj* reg = runtimeFn("__rcc_regdtor", tyVoid, {pointerTo(tyVoid)});
        return mkCall(reg, {newCast(addrOf(newVarNode(link, loc)), pointerTo(tyVoid))}, loc);
    }

    // a global variable definition with C++ initialization; returns true if handled
    bool cxxGlobalInit(Obj* v, const SrcLoc& nloc) {
        Type* ty = v->ty;
        ClassInfo* c = classOf(ty);
        Type* et = ty; while (et->kind == TY_ARRAY) et = et->base;
        ClassInfo* ec = classOf(et);
        if (c && !isRefTy(ty)) {
            if (!ty->complete) errorAt(nloc, "Size of '%s' is unknown or zero", v->name.c_str());
            if (c->abstract) errorAt(nloc, "Cannot create instance of abstract class '%s'", c->qname.c_str());
            v->isDefinition = true; v->isExtern = false; v->isTentative = false;
            InitCtx ic = enterInit();
            Node* init = nullptr;
            if (consume("(")) {
                std::vector<Node*> args;
                if (!is(")")) for (;;) { args.push_back(assign()); if (consume(")")) break; skip(","); }
                else skip(")");
                init = constructAt(addrOf(newVarNode(v, nloc)), c, args, nloc);
            } else if (consume("=")) {
                if (is("{") && !needsCtor(c)) { leaveInit(ic); gvarInitializer(v); return true; }
                init = initObject(v, c, assign(), nloc);
            } else init = constructAt(addrOf(newVarNode(v, nloc)), c, {}, nloc);
            addInit(init);
            addInit(registerGlobalDtor(v, nloc));
            leaveInit(ic);
            return true;
        }
        if (ec && ty->kind == TY_ARRAY && (needsCtor(ec) || needsDtor(ec))) {
            v->isDefinition = true; v->isExtern = false; v->isTentative = false;
            InitCtx ic = enterInit();
            if (consume("=")) {
                skip("{");
                std::vector<Node*> elems;
                while (!consumeEnd()) { if (!elems.empty()) skip(","); if (consumeEnd()) break; elems.push_back(assign()); }
                if (ty->arrayLen < 0) { ty = arrayOf(et, (int)elems.size()); v->ty = ty; }
                for (int i = 0; i < ty->arrayLen; i++) {
                    Node* ep = ptrOffset(addrOf(newVarNode(v, nloc)), i * et->size, pointerTo(et));
                    addInit(constructAt(ep, ec, i < (int)elems.size() ? std::vector<Node*>{elems[i]} : std::vector<Node*>{}, nloc));
                }
            } else addInit(constructArray(newVarNode(v, nloc), ty, nloc));
            addInit(registerGlobalDtor(v, nloc));
            leaveInit(ic);
            return true;
        }
        if (!is("=") && !is("(")) return false;
        if (is("=") && isAt(pos + 1, "{")) return false;
        // scalar: static initializer if constant, otherwise computed at startup
        bool paren = is("(");
        pos++;
        size_t save = pos;
        InitCtx ic = enterInit();
        Node* e = assign();
        if (paren) skip(")");
        bool isStatic = isStaticInit(e, ty);
        if (isStatic && !paren) {
            leaveInit(ic);
            pos = save;
            v->isExtern = false; v->isDefinition = true; v->isTentative = false;
            if (isRefTy(ty)) {
                // global reference bound to a static object: store its address
                Node* a = addrOf(derefRef(assign()));
                std::string l;
                long long val = eval2(a, &l);
                v->initData.assign(ty->size, 0);
                if (!l.empty()) addPtrReloc(v, 0, l, ty->size);
                (void)val;
                v->hasInit = true;
                return true;
            }
            gvarInitializer(v);
            if (v->isConstObj && isInteger(ty)) { v->hasConstVal = true; v->constVal = evalConstInit(v); }
            return true;
        }
        v->isExtern = false; v->isDefinition = true; v->isTentative = true;
        Node* a = newBinary(ND_ASSIGN, newVarNode(v, nloc), isRefTy(ty) ? bindReference(e, ty, nloc) : convertTo(e, ty, nloc), nloc);
        addType(a);
        addInit(a);
        leaveInit(ic);
        return true;
    }
    long long evalConstInit(Obj* v) {
        long long r = 0;
        for (int i = 0; i < v->ty->size && i < 8; i++) r |= (long long)v->initData[i] << (8 * i);
        int sh = 64 - 8 * v->ty->size;
        if (sh > 0 && !v->ty->isUnsigned) r = (r << sh) >> sh;
        return r;
    }

    void finishInitFn() {
        if (initStmts.empty()) return;
        Node* body = newNode(ND_BLOCK, SrcLoc());
        body->body = initStmts;
        initFnObj->body = body;
        initFnObj->locals = *initLocals;
        initFnObj->isDefinition = true;
        prog->globals.push_back(initFnObj);
        prog->initFn = initFnObj->asmName;
    }

    // ---------------------------------------------------------- statements
    // value of an expression statement / operand: no dangling member function names
    Node* cxxValue(Node* e) {
        if (!e) return e;
        if (e->kind == ND_METHODREF) errorAt(e->loc, "Member function must be called or its address taken");
        if (e->kind == ND_OVERLOADSET) return newVarNode(e->fnset[0], e->loc);
        return derefRef(e);
    }

    Node* cxxReturn(const SrcLoc& loc) {
        pos++;
        Node* n = newNode(ND_RETURN, loc);
        Node* blk = newNode(ND_BLOCK, loc);
        if (dtorReturn) {
            if (!consume(";")) { Node* e = expr(); skip(";"); blk->body.push_back(exprStmtNode(fullExpr(cxxValue(e), false))); }
            if (Node* d = cleanupCalls(0)) blk->body.push_back(exprStmtNode(d));
            Node* g = newNode(ND_GOTO, loc);
            g->uniqueLabel = dtorReturn->uniqueLabel;
            g->label = "$dtor_end";
            blk->body.push_back(g);
            return blk;
        }
        if (consume(";")) {
            if (Node* d = cleanupCalls(0)) { blk->body = {exprStmtNode(d), n}; return blk; }
            return n;
        }
        Node* e = expr();
        skip(";");
        Type* rt = curFn->ty->base;
        if (rt->kind == TY_VOID) {
            warnAt(loc, "Void functions may not return a value");
            blk->body.push_back(exprStmtNode(fullExpr(cxxValue(e), false)));
            if (Node* d = cleanupCalls(0)) blk->body.push_back(exprStmtNode(d));
            blk->body.push_back(n);
            return blk;
        }
        ClassInfo* c = classOf(rt);
        if (c && !isRefTy(rt)) {
            // construct the result in the caller's buffer, then run the destructors
            Node* rp = newVarNode(curFn->structRetPtr, loc);
            e = derefRef(cxxValue(e));
            addType(e);
            Node* init;
            if (classOf(e->ty) == c && !needsCopy(c)) {
                Node* a = newBinary(ND_ASSIGN, derefP(rp), e, loc);
                addType(a);
                init = a;
            } else {
                ClassInfo* ec = classOf(e->ty);
                if (ec && ec != c && !isBaseOf(c, ec)) {
                    int r;
                    if (Method* cv = findConversion(ec, c->ty, &r)) e = convCall(e, ec, cv, loc);
                }
                init = constructAt(newVarNode(curFn->structRetPtr, loc), c, {e}, loc);
            }
            if (init) blk->body.push_back(exprStmtNode(fullExpr(init, false)));
            if (Node* d = cleanupCalls(0)) blk->body.push_back(exprStmtNode(d));
            n->lhs = derefP(newVarNode(curFn->structRetPtr, loc));
            blk->body.push_back(n);
            return blk;
        }
        Node* v = convertTo(e, rt, loc);
        v = fullExpr(v, true);
        Node* d = cleanupCalls(0);
        if (!d) { n->lhs = v; return n; }
        addType(v);
        Obj* t = newTemp(v->ty);
        Node* a = newBinary(ND_ASSIGN, newVarNode(t, loc), v, loc);
        addType(a);
        blk->body.push_back(exprStmtNode(a));
        blk->body.push_back(exprStmtNode(d));
        n->lhs = newVarNode(t, loc);
        blk->body.push_back(n);
        return blk;
    }

    Node* cxxFor(const SrcLoc& loc) {
        pos++;
        skip("(");
        Node* outer = newNode(ND_BLOCK, loc);
        Node* n = newNode(ND_FOR, loc);
        // Turbo C++ / Borland C++ 3.x: a variable declared in the for-init statement belongs to the
        // enclosing block; Borland C++ 4.0 and later scope it to the loop (unless -Vd)
        bool newScope = g_lang.newForScope;
        if (newScope) { enterScope(); cleanups.push_back({}); }
        if (isDeclStart()) {
            VarAttr attr;
            Type* bt = declspec(&attr);
            outer->body.push_back(cxxDeclaration(bt, &attr));
        } else {
            if (!is(";")) { Node* e = newNode(ND_EXPR_STMT, loc); e->lhs = fullExpr(cxxValue(expr()), false); n->init = e; }
            skip(";");
        }
        int brk = brkLabel, cont = contLabel;
        size_t bd = brkDepth, cd = contDepth;
        brkDepth = contDepth = cleanups.size();
        brkLabel = n->brkLabel = ++labelCounter;
        contLabel = n->contLabel = ++labelCounter;
        if (!is(";")) n->cond = condExprFull(expr());
        skip(";");
        if (!is(")")) n->inc = fullExpr(cxxValue(expr()), false);
        skip(")");
        n->then = stmt();
        brkLabel = brk; contLabel = cont;
        brkDepth = bd; contDepth = cd;
        outer->body.push_back(n);
        if (newScope) {
            if (Node* d = cleanupCalls(cleanups.size() - 1)) outer->body.push_back(exprStmtNode(d));
            cleanups.pop_back();
            leaveScope();
        }
        return outer;
    }

    // ---------------------------------------------------------- file scope
    void setDefParamNames(Obj* fn, Type* defTy) {
        Method* m = fn->method;
        size_t first = (m && !m->isStatic) ? 1 : 0;
        for (size_t i = 0; i < defTy->paramNames.size() && i + first < fn->ty->paramNames.size(); i++)
            fn->ty->paramNames[i + first] = defTy->paramNames[i];
    }

    void cxxTopLevel(Type* bt, VarAttr* attr) {
        for (;;) {
            declQual = nullptr;
            convType = nullptr;
            allowCtorInit = true;
            std::string name;
            SrcLoc nloc = cur().loc;
            Type* ty = declarator(bt, &name, attr, &nloc);
            allowCtorInit = false;
            ClassInfo* q = declQual;
            if (name.empty()) errorAt(nloc, "Declaration syntax error");
            if (q && q->isNamespace) {
                // N::f / N::x defined outside the namespace body
                LookupResult r;
                if (!lookupInClass(q, name, r) || !r.stat || !r.stat->var) errorAt(nloc, "'%s' is not a member of '%s'", name.c_str(), q->qname.c_str());
                Obj* target = nullptr;
                if (ty->kind == TY_FUNC) { for (Obj* o : overloadSet(r.stat->var)) if (sameParams(o->ty, ty)) target = o; }
                else target = r.stat->var;
                if (!target) errorAt(nloc, "'%s' is not a member of '%s'", name.c_str(), q->qname.c_str());
                if (ty->kind == TY_FUNC) {
                    if (is("{")) {
                        setDefParamNames(target, ty);
                        std::vector<ClassInfo*> chain;
                        for (ClassInfo* c = q; c; c = c->outer) chain.insert(chain.begin(), c);
                        cxxFunctionBody(target, nloc, &chain);
                        return;
                    }
                } else {
                    target->isExtern = false; target->isDefinition = true;
                    if (!cxxGlobalInit(target, nloc)) { if (consume("=")) gvarInitializer(target); }
                }
                if (consume(",")) continue;
                skip(";");
                return;
            }
            if (ty->kind == TY_FUNC) {
                Obj* fn;
                if (q) {
                    Method* m = findMethodDecl(q, name, ty, nloc);
                    fn = m->fn;
                    if (attr->isInline) { fn->isComdat = true; m->isInline = true; }
                } else {
                    if (name.compare(0, 8, "operator") == 0 && name == "operator $conv") errorAt(nloc, "Conversion function must be a member");
                    fn = declareFunction(name, ty, attr, nloc);
                    if (attr->isInline) fn->isComdat = true;
                }
                fn->loc = nloc;
                if (is("{") || is(":") || is("try")) {
                    setDefParamNames(fn, ty);
                    cxxFunctionBody(fn, nloc);
                    return;
                }
            } else if (q) {
                // static data member definition
                LookupResult r;
                if (!lookupInClass(q, name, r) || !r.stat || !r.stat->var) errorAt(nloc, "'%s' is not a member of '%s'", name.c_str(), q->qname.c_str());
                Obj* v = r.stat->var;
                if (v->isDefinition && v->hasInit) errorAt(nloc, "Multiple declaration for '%s::%s'", q->qname.c_str(), name.c_str());
                v->ty = ty->kind == TY_ARRAY && ty->arrayLen >= 0 ? ty : v->ty;
                v->isExtern = false;
                v->isDefinition = true;
                if (!cxxGlobalInit(v, nloc)) {
                    if (consume("=")) gvarInitializer(v);
                    else v->isTentative = false;
                }
            } else {
                if (ty->kind == TY_VOID) errorAt(nloc, "Variable '%s' cannot be void", name.c_str());
                Obj* v = nullptr;
                auto it = declScope().vars.find(name);
                if (it != declScope().vars.end() && it->second.var) {
                    v = it->second.var;
                    if (v->isFunction) errorAt(nloc, "Multiple declaration for '%s'", name.c_str());
                    if (v->ty->kind == TY_ARRAY && ty->kind == TY_ARRAY && v->ty->arrayLen < 0) v->ty = ty;
                } else {
                    v = newGVar(name, ty);
                    v->loc = nloc;
                    if (!nsStack.empty()) v->asmName = mangleVar(nsStack.back()->qname, name);
                    prog->globals.push_back(v);
                    // const objects have internal linkage in C++
                    if (attr->isConst && !attr->isExtern && !isRefTy(ty)) {
                        v->isStatic = true;
                        v->asmName = strfmt("@%s@%s", modName.c_str(), name.c_str());
                    }
                    if (attr->isConst) v->isConstObj = true;
                }
                if (attr->isStatic) { v->isStatic = true; v->asmName = strfmt("@%s@%s", modName.c_str(), name.c_str()); }
                if (attr->isExtern && !is("=")) { if (!v->isDefinition) v->isExtern = true; }
                else if (!cxxGlobalInit(v, nloc)) {
                    if (consume("=")) {
                        if (v->hasInit) errorAt(nloc, "Variable '%s' is initialized more than once", name.c_str());
                        v->isExtern = false; v->isDefinition = true; v->isTentative = false;
                        gvarInitializer(v);
                    } else if (!v->isDefinition) {
                        v->isDefinition = true;
                        v->isExtern = false;
                        v->isTentative = !v->isStatic;
                    }
                }
            }
            if (consume(",")) continue;
            if (!is(";")) errorAt(prevLoc(), "Declaration missing ;");
            skip(";");
            return;
        }
    }

    // ---------------------------------------------------------- namespaces (Borland C++ 5)
    std::vector<ClassInfo*> nsStack;
    std::vector<size_t> nsScopeIndex;
    std::vector<char> blockKinds;            // 'C' extern "C" { ... }, 'N' namespace { ... }
    bool isNamespaceName(const std::string& n) {
        if (!g_lang.bc5) return false;
        VarScope* sc = findVar(n);
        return sc && sc->typeDef && sc->typeDef->cls && sc->typeDef->cls->isNamespace;
    }
    Scope& declScope() { return nsScopeIndex.empty() ? scopes[0] : scopes[nsScopeIndex.back()]; }

    void namespaceDecl() {
        skip("namespace");
        std::string name;
        if (cur().kind == TK_IDENT) name = getIdent();
        else name = strfmt("$anon_ns_%s", modName.c_str());
        if (consume("=")) {
            // namespace alias
            bool global;
            ClassInfo* q = parseNestedNameSpecifier(&global);
            std::string target = getIdent();
            ClassInfo* t = q ? nestedClass(q, target) : classByTypeName(target);
            if (!t || !t->isNamespace) err("Namespace name expected");
            declScope().vars[name].typeDef = t->ty;
            skip(";");
            return;
        }
        skip("{");
        ClassInfo* ns = nullptr;
        auto it = declScope().vars.find(name);
        if (it != declScope().vars.end() && it->second.typeDef && it->second.typeDef->cls && it->second.typeDef->cls->isNamespace) ns = it->second.typeDef->cls;
        if (!ns) {
            ns = new ClassInfo();
            ns->isNamespace = true;
            ns->name = name;
            ns->qname = nsStack.empty() ? name : nsStack.back()->qname + "::" + name;
            ns->outer = nsStack.empty() ? nullptr : nsStack.back();
            ns->ty = structType();
            ns->ty->cls = ns;
            ns->ty->complete = true;
            ns->complete = true;
            declScope().vars[name].typeDef = ns->ty;
        }
        enterScope();
        scopes.back().cls = ns;
        if (name.compare(0, 9, "$anon_ns_") == 0) scopes[scopes.size() - 2].usings.push_back(ns);
        nsStack.push_back(ns);
        nsScopeIndex.push_back(scopes.size() - 1);
        blockKinds.push_back('N');
    }
    void closeNamespace() {
        ClassInfo* ns = nsStack.back();
        for (auto& kv : scopes.back().vars) ns->names[kv.first] = new VarScope(kv.second);
        for (auto& kv : scopes.back().tags) if (!ns->names.count(kv.first)) { VarScope* v = new VarScope(); v->typeDef = kv.second; ns->names[kv.first] = v; }
        leaveScope();
        nsStack.pop_back();
        nsScopeIndex.pop_back();
    }
    void usingDecl() {
        skip("using");
        if (consume("namespace")) {
            bool global;
            ClassInfo* q = parseNestedNameSpecifier(&global);
            std::string n = getIdent();
            ClassInfo* ns = q ? nestedClass(q, n) : classByTypeName(n);
            if (!ns || !ns->isNamespace) {
                if (n == "std") { skip(";"); return; }
                err("Namespace name expected");
            }
            scopes.back().usings.push_back(ns);
            skip(";");
            return;
        }
        bool global;
        ClassInfo* q = parseNestedNameSpecifier(&global);
        std::string n = getIdent();
        skip(";");
        if (!q) return;
        LookupResult r;
        if (!lookupInClass(q, n, r)) err("'%s' is not a member of '%s'", n.c_str(), q->qname.c_str());
        if (r.stat) scopes.back().vars[n] = *r.stat;
    }
