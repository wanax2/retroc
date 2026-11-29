// cxx_template.inc - C++ front end, part 6: templates, pointers to members, exceptions (filled in later)

    // ---------------------------------------------------------- templates
    struct TArg { Type* ty = nullptr; long long val = 0; };
    int tmplArgDepth = 0;           // > 0 while parsing template arguments: '>' ends an expression

    TemplateInfo* classTemplateNamed(const std::string& name) {
        VarScope* sc = findVar(name);
        return sc ? sc->classTemplate : nullptr;
    }
    bool isTemplateName(const std::string& name) {
        if (!g_lang.cxx || !g_lang.templates) return false;
        return classTemplateNamed(name) != nullptr;
    }
    // "X<int> y;" vs "X < y" in a block: a class template name always starts a declaration
    bool templateDeclLooksLikeDecl() {
        size_t save = pos;
        if (!isAt(pos + 1, "<")) return false;
        Type* t = templateIdType2(true);
        bool r = t && !is("(") && !is("::");
        pos = save;
        return r;
    }

    // ">" closing a template parameter/argument list (splits ">>")
    void closeAngle() {
        if (consume(">")) return;
        if (is(">>")) { tk[pos].text = ">"; return; }
        if (is(">=")) { tk[pos].text = "="; return; }
        if (is(">>=")) { tk[pos].text = ">="; return; }
        err("'>' expected");
    }
    void skipTemplateArgTokens() {
        int depth = 0;
        while (cur().kind != TK_EOF) {
            if (depth == 0 && (is(",") || is(">") || is(">>"))) return;
            if (is("(") || is("[") || is("<")) depth++;
            else if (is(")") || is("]")) depth--;
            else if (is(">")) depth--;
            pos++;
        }
    }
    std::vector<TmplParam> templateParams() {
        std::vector<TmplParam> ps;
        skip("<");
        if (is(">")) { pos++; return ps; }
        for (;;) {
            TmplParam p;
            if ((is("class") || is("typename")) && (peekTok().kind == TK_IDENT || isAt(pos + 1, ",") || isAt(pos + 1, ">") || isAt(pos + 1, "="))) {
                pos++;
                p.isType = true;
                if (cur().kind == TK_IDENT) p.name = getIdent();
            } else {
                VarAttr a;
                Type* t = declspec(&a);
                std::string n;
                t = declarator(t, &n, &a);
                p.isType = false; p.name = n; p.valType = t;
            }
            if (consume("=")) { p.defStart = pos; skipTemplateArgTokens(); p.defEnd = pos; }
            ps.push_back(p);
            if (!consume(",")) break;
        }
        closeAngle();
        return ps;
    }

    void skipToEndOfDecl() {
        while (cur().kind != TK_EOF) {
            if (is("{")) { pos++; skipBalanced("{", "}"); consume(";"); return; }
            if (is(";")) { pos++; return; }
            if (is("(")) { pos++; skipBalanced("(", ")"); continue; }
            pos++;
        }
    }

    // template <...> declaration at file scope
    void templateDecl() {
        size_t tpos = pos;
        skip("template");
        if (!is("<")) {
            // explicit instantiation: template class X<int>;
            VarAttr a;
            declspec(&a);
            while (!consume(";") && cur().kind != TK_EOF) pos++;
            return;
        }
        std::vector<TmplParam> ps = templateParams();
        size_t start = pos;
        if ((is("class") || is("struct") || is("union")) && peekTok().kind == TK_IDENT &&
            (isAt(pos + 2, "{") || isAt(pos + 2, ":") || isAt(pos + 2, ";"))) {
            pos++;
            std::string name = getIdent();
            TemplateInfo* t = classTemplateNamed(name);
            if (!t) {
                t = new TemplateInfo();
                t->name = name;
                t->isClass = true;
                declScope().vars[name].classTemplate = t;
            }
            if (consume(";")) { if (!t->hasBody) t->params = ps; return; }
            t->params = ps;
            t->declStart = start;
            while (!is("{") && cur().kind != TK_EOF) pos++;
            pos++;
            skipBalanced("{", "}");
            skip(";");
            t->declEnd = pos;
            t->hasBody = true;
            return;
        }
        // member of a class template defined outside the class, or a function template
        TemplateInfo* owner = nullptr;
        std::string fname;
        int depth = 0;
        for (size_t i = start; i < tk.size() && tk[i].kind != TK_EOF; i++) {
            if (tk[i].kind == TK_IDENT && depth == 0 && isAt(i + 1, "<")) {
                VarScope* sc = findVar(tk[i].text);
                if (sc && sc->classTemplate) {
                    // find the matching '>' and check for '::'
                    int d = 0;
                    size_t j = i + 1;
                    for (; j < tk.size(); j++) {
                        if (isAt(j, "<")) d++;
                        else if (isAt(j, ">")) { if (--d == 0) break; }
                        else if (isAt(j, ">>")) { d -= 2; if (d <= 0) break; }
                        else if (isAt(j, "(")) { int pd = 1; j++; while (j < tk.size() && pd) { if (isAt(j, "(")) pd++; else if (isAt(j, ")")) pd--; j++; } j--; }
                    }
                    if (isAt(j + 1, "::")) { owner = sc->classTemplate; break; }
                }
            }
            if (isAt(i, "(") && depth == 0) {
                if (i > start && tk[i - 1].kind == TK_IDENT && tk[i - 1].text != "operator") fname = tk[i - 1].text;
                else {
                    // operator name: find "operator" before
                    for (size_t k = i; k-- > start;) if (tk[k].kind == TK_IDENT && tk[k].text == "operator") {
                        std::string op;
                        for (size_t q = k + 1; q < i; q++) op += tk[q].text;
                        if (op.empty() && isAt(i + 1, ")") && isAt(i + 2, "(")) op = "()";
                        fname = "operator" + op;
                        break;
                    }
                }
                break;
            }
            if (isAt(i, ";") || isAt(i, "{")) break;
        }
        pos = start;
        skipToEndOfDecl();
        if (owner) {
            owner->memberDefs.push_back(tpos);
            for (ClassInfo* ci : std::vector<ClassInfo*>(owner->instanceList)) instantiateMemberDef(owner, tpos, ci);
            return;
        }
        if (fname.empty()) errorAt(tk[start].loc, "Declaration syntax error in template");
        TemplateInfo* t = new TemplateInfo();
        t->name = fname;
        t->isClass = false;
        t->params = ps;
        t->declStart = start;
        t->declEnd = pos;
        declScope().vars[fname].fnTemplates.push_back(t);
    }

    // ---- saved parser state around an instantiation
    struct InstState {
        size_t pos; std::vector<Scope> scopes; std::vector<ClassInfo*> classStack; FnState fn; int tad;
        bool aci; ClassInfo* dq; Type* ct; int ecd; std::vector<Deferred> deferred; Node* dret; size_t bd, cd;
        bool mnc; std::string curFunction;
    };
    InstState saveInst() {
        InstState s{pos, scopes, classStack, saveFn(), tmplArgDepth, allowCtorInit, declQual, convType, externCDepth, deferred, dtorReturn, brkDepth, contDepth, memberNameCtx, g_curFunction};
        return s;
    }
    void beginInst() {
        std::vector<Scope> g{scopes[0]};
        scopes.swap(g);
        // keep the global scope shared: copy back on restore (new globals may be added)
        classStack.clear();
        deferred.clear();
        curFn = nullptr; curLocals = nullptr;
        cleanups.clear(); tempDtors.clear();
        tmplArgDepth = 0; allowCtorInit = false; externCDepth = 0; dtorReturn = nullptr; memberNameCtx = false;
        enterScope();
    }
    void restoreInst(InstState& s) {
        Scope global = scopes[0];
        scopes = s.scopes;
        scopes[0] = global;
        pos = s.pos; classStack = s.classStack; restoreFn(s.fn); tmplArgDepth = s.tad; allowCtorInit = s.aci;
        declQual = s.dq; convType = s.ct; externCDepth = s.ecd; deferred = s.deferred; dtorReturn = s.dret;
        brkDepth = s.bd; contDepth = s.cd; memberNameCtx = s.mnc; g_curFunction = s.curFunction;
    }
    void bindParams(const std::vector<TmplParam>& ps, const std::vector<TArg>& args) {
        for (size_t i = 0; i < ps.size() && i < args.size(); i++) {
            if (ps[i].name.empty()) continue;
            VarScope& v = scopes.back().vars[ps[i].name];
            if (ps[i].isType) v.typeDef = args[i].ty;
            else { v.enumTy = ps[i].valType ? ps[i].valType : tyInt; v.enumVal = args[i].val; }
        }
    }
    std::string argKey(const std::vector<TArg>& args, const std::vector<TmplParam>& ps) {
        std::string k;
        for (size_t i = 0; i < args.size(); i++) {
            if (i) k += ",";
            if (i < ps.size() && !ps[i].isType) k += std::to_string(args[i].val);
            else k += args[i].ty ? cxxTypeName(args[i].ty) : "?";
        }
        return k;
    }
    bool isDependent(Type* t) {
        if (!t) return false;
        if (t->tparam >= 0 || t->depTmpl) return true;
        if (t->kind == TY_PTR || t->kind == TY_ARRAY) return isDependent(t->base);
        if (t->kind == TY_FUNC) { if (isDependent(t->base)) return true; for (Type* p : t->params) if (isDependent(p)) return true; }
        return false;
    }

    // template arguments "<...>" for template t (defaults filled in)
    std::vector<TArg> templateArgs(TemplateInfo* t, bool* dependent) {
        std::vector<TArg> args;
        skip("<");
        tmplArgDepth++;
        size_t i = 0;
        while (!is(">") && !is(">>")) {
            TArg a;
            bool isType = i < t->params.size() ? t->params[i].isType : isTypeStart();
            if (isType) { a.ty = typeName_(); if (isDependent(a.ty)) *dependent = true; }
            else {
                Node* e = conditional();
                addType(e);
                if (!isConstExpr(e)) *dependent = true;
                else a.val = eval(e);
            }
            args.push_back(a);
            i++;
            if (!consume(",")) break;
        }
        tmplArgDepth--;
        closeAngle();
        // defaults
        for (size_t k = args.size(); k < t->params.size(); k++) {
            const TmplParam& p = t->params[k];
            if (!p.defStart) err("Too few arguments for template '%s'", t->name.c_str());
            size_t save = pos;
            enterScope();
            bindParams(t->params, args);
            pos = p.defStart;
            TArg a;
            tmplArgDepth++;
            if (p.isType) a.ty = typeName_();
            else { Node* e = conditional(); addType(e); a.val = eval(e); }
            tmplArgDepth--;
            leaveScope();
            pos = save;
            args.push_back(a);
        }
        if (args.size() > t->params.size()) err("Too many arguments for template '%s'", t->name.c_str());
        return args;
    }

    Type* templateIdType() { return templateIdType2(false); }
    // Name<args> at pos: instance type (or a dependent pattern type); probe: don't report errors
    Type* templateIdType2(bool probe) {
        std::string name = getIdent();
        TemplateInfo* t = classTemplateNamed(name);
        if (!t) { if (probe) return nullptr; err("'%s' is not a template", name.c_str()); }
        bool dep = false;
        std::vector<TArg> args;
        if (probe) {
            try { args = templateArgs(t, &dep); } catch (CompileError&) { return nullptr; }
        } else args = templateArgs(t, &dep);
        if (dep) {
            Type* d = structType();
            d->tag = name + "<...>";
            d->depTmpl = t;
            for (auto& a : args) d->depArgs.push_back(a.ty);
            d->complete = true;
            return d;
        }
        if (probe) return t->instances.count(name + "<" + argKey(args, t->params) + ">") ? t->instances[name + "<" + argKey(args, t->params) + ">"] : structType();
        return instantiateClass(t, args);
    }
    ClassInfo* templateIdClass() {
        Type* t = templateIdType();
        if (!t->cls) err("Class name expected");
        return t->cls;
    }
    // in a nested-name-specifier: Name<args>::
    ClassInfo* templateClassAt() {
        if (cur().kind != TK_IDENT || !isTemplateName(cur().text) || !isAt(pos + 1, "<")) return nullptr;
        size_t save = pos;
        Type* t = templateIdType();
        if (!is("::") || !t->cls) { pos = save; return nullptr; }
        return t->cls;
    }

    Type* instantiateClass(TemplateInfo* t, const std::vector<TArg>& args) {
        std::string key = t->name + "<" + argKey(args, t->params) + ">";
        auto it = t->instances.find(key);
        if (it != t->instances.end()) return it->second;
        if (!t->hasBody) {
            // only declared so far: an incomplete class
            Type* ty = structType();
            ty->tag = key;
            ClassInfo* ci = new ClassInfo();
            ci->name = ci->qname = key; ci->ty = ty; ty->cls = ci;
            ci->tmpl = t;
            t->instances[key] = ty;
            return ty;
        }
        InstState st = saveInst();
        beginInst();
        bindParams(t->params, args);
        pos = t->declStart;
        bool isClassKw = is("class");
        TypeKind kind = is("union") ? TY_UNION : TY_STRUCT;
        pos++;
        getIdent();
        Type* ty = declareClassTag(kind, key, cur().loc, isClassKw);
        ClassInfo* ci = ty->cls;
        ci->tmpl = t;
        for (auto& a : args) { ci->targs.push_back(a.ty); ci->tvals.push_back(a.val); }
        scopes.back().vars[t->name].typeDef = ty;       // injected class name
        t->instances[key] = ty;
        t->instanceList.push_back(ci);
        classDefinition(ty, isClassKw);
        restoreInst(st);
        for (size_t d : std::vector<size_t>(t->memberDefs)) instantiateMemberDef(t, d, ci);
        return ty;
    }

    void instantiateMemberDef(TemplateInfo* t, size_t defPos, ClassInfo* ci) {
        std::string doneKey = ci->qname + "#" + std::to_string(defPos);
        if (t->memberDone.count(doneKey)) return;
        t->memberDone.insert(doneKey);
        InstState st = saveInst();
        beginInst();
        pos = defPos;
        skip("template");
        std::vector<TmplParam> ps = templateParams();
        std::vector<TArg> args;
        for (size_t i = 0; i < ci->targs.size(); i++) { TArg a; a.ty = ci->targs[i]; a.val = ci->tvals[i]; args.push_back(a); }
        bindParams(ps, args);
        VarAttr attr;
        Type* bt = declspec(&attr);
        if (attr.isTypedef) err("Typedef cannot be a template member");
        cxxTopLevel(bt, &attr);
        restoreInst(st);
    }

    // ---- function templates
    Type* fnPattern(TemplateInfo* t) {
        if (t->pattern) return t->pattern;
        InstState st = saveInst();
        beginInst();
        for (size_t i = 0; i < t->params.size(); i++) {
            VarScope& v = scopes.back().vars[t->params[i].name];
            if (t->params[i].isType) {
                Type* ph = copyType(tyInt);
                ph->tparam = (int)i;
                ph->tag = t->params[i].name;
                v.typeDef = ph;
            } else { v.enumTy = tyInt; v.enumVal = 1; }
        }
        pos = t->declStart;
        VarAttr a;
        Type* bt = declspec(&a);
        std::string name;
        declQual = nullptr;
        Type* ty = declarator(bt, &name, &a);
        restoreInst(st);
        if (ty->kind != TY_FUNC) errorAt(tk[t->declStart].loc, "Template '%s' is not a function", t->name.c_str());
        t->pattern = ty;
        return ty;
    }
    bool deduce(Type* pat, Type* arg, std::vector<Type*>& binds) {
        if (!pat || !arg) return false;
        if (pat->tparam >= 0) {
            Type*& b = binds[pat->tparam];
            if (!b) { b = arg; return true; }
            return sameType(b, arg) || sameTypeNoConst(b, arg);
        }
        if (isRefTy(pat)) return deduce(pat->base, isRefTy(arg) ? arg->base : arg, binds);
        if (pat->depTmpl) {
            ClassInfo* c = classOf(arg);
            if (!c || c->tmpl != pat->depTmpl) return false;
            for (size_t k = 0; k < pat->depArgs.size() && k < c->targs.size(); k++)
                if (pat->depArgs[k] && isDependent(pat->depArgs[k]) && !deduce(pat->depArgs[k], c->targs[k], binds)) return false;
            return true;
        }
        if (pat->kind == TY_PTR && isDependent(pat)) {
            if (arg->kind != TY_PTR && arg->kind != TY_ARRAY) return false;
            return deduce(pat->base, arg->base, binds);
        }
        if (pat->kind == TY_ARRAY && isDependent(pat)) {
            if (arg->kind != TY_ARRAY && arg->kind != TY_PTR) return false;
            return deduce(pat->base, arg->base, binds);
        }
        if (pat->kind == TY_FUNC && isDependent(pat)) {
            if (arg->kind != TY_FUNC || arg->params.size() != pat->params.size()) return false;
            if (!deduce(pat->base, arg->base, binds)) return false;
            for (size_t i = 0; i < pat->params.size(); i++) if (isDependent(pat->params[i]) && !deduce(pat->params[i], arg->params[i], binds)) return false;
            return true;
        }
        return true;     // not dependent: ordinary conversion
    }
    // try to make an instance of function template t for the call arguments
    Obj* deduceAndInstantiate(TemplateInfo* t, std::vector<Node*>& args) {
        Type* pat = fnPattern(t);
        if (args.size() > pat->params.size() && !pat->variadic) return nullptr;
        std::vector<Type*> binds(t->params.size(), nullptr);
        for (size_t i = 0; i < args.size() && i < pat->params.size(); i++) {
            Type* p = pat->params[i];
            if (!isDependent(p)) continue;
            addType(args[i]);
            Type* at = args[i]->ty;
            if (args[i]->kind == ND_OVERLOADSET) at = args[i]->fnset[0]->ty;
            if (!isRefTy(p)) {
                if (at->kind == TY_ARRAY) at = pointerTo(at->base);
                else if (at->kind == TY_FUNC) at = pointerTo(at);
                if (at->isConst && !isPtr(at)) { at = copyType(at); at->isConst = false; }
            }
            if (!deduce(p, at, binds)) return nullptr;
        }
        std::vector<TArg> targs;
        for (size_t i = 0; i < t->params.size(); i++) {
            if (!t->params[i].isType) return nullptr;
            if (!binds[i]) return nullptr;
            TArg a; a.ty = binds[i];
            targs.push_back(a);
        }
        return instantiateFn(t, targs);
    }
    Obj* instantiateFn(TemplateInfo* t, const std::vector<TArg>& args) {
        std::string key = argKey(args, t->params);
        auto it = t->fnInstances.find(key);
        if (it != t->fnInstances.end()) return it->second;
        InstState st = saveInst();
        beginInst();
        bindParams(t->params, args);
        pos = t->declStart;
        VarAttr attr;
        Type* bt = declspec(&attr);
        std::string name;
        SrcLoc nloc = cur().loc;
        declQual = nullptr;
        Type* ty = declarator(bt, &name, &attr, &nloc);
        Obj* f = new Obj();
        f->name = name;
        f->ty = ty;
        f->isFunction = true;
        f->isExtern = true;
        f->loc = nloc;
        f->asmName = mangleFn("", name, ty, false) + "$t";
        f->isComdat = true;
        prog->globals.push_back(f);
        t->fnInstances[key] = f;
        if (is("{")) cxxFunctionBody(f, nloc);
        restoreInst(st);
        return f;
    }
    // function templates named in an expression
    std::vector<TemplateInfo*> fnTemplatesNamed(const std::string& name) {
        VarScope* sc = findVar(name);
        if (sc && !sc->fnTemplates.empty()) return sc->fnTemplates;
        auto it = scopes[0].vars.find(name);
        if (it != scopes[0].vars.end()) return it->second.fnTemplates;
        return {};
    }
    // ---------------------------------------------------------- pointers to members
    bool isPtrToMemberStart() {
        if (cur().kind != TK_IDENT || !isAt(pos + 1, "::")) return false;
        size_t p = pos;
        while (p + 1 < tk.size() && tk[p].kind == TK_IDENT && isAt(p + 1, "::")) p += 2;
        if (!isAt(p, "*")) return false;
        Type* t = findTypedef(cur());
        return t && t->cls;
    }
    Type* memberPtrType(Type* ty, ClassInfo* c) {
        if (ty->kind == TY_FUNC) {
            Type* ft = copyType(ty);
            ft->params.insert(ft->params.begin(), pointerTo(c->ty));
            ft->paramNames.insert(ft->paramNames.begin(), "this");
            if (!ft->defaultArgs.empty()) ft->defaultArgs.insert(ft->defaultArgs.begin(), {0, 0});
            ft->isMethod = true;
            Type* p = copyType(pointerTo(ft));
            p->memberPtrOf = c;
            return p;
        }
        Type* t = copyType(g_target.win64 ? tyLLong : tyInt);
        t->memberPtrOf = c;
        t->base = ty;
        return t;
    }
    Type* ptrToMemberDecl(Type* ty) {
        bool global;
        ClassInfo* c = parseNestedNameSpecifier(&global);
        if (!c) err("Class name expected");
        skip("*");
        while (parseModifier(nullptr, nullptr)) {}
        return memberPtrType(ty, c);
    }
    static bool isMemberPtr(Type* t) { return t && t->memberPtrOf; }
    // &A::m / &A::f
    Node* memberPointerValue(Node* e, Type* target, const SrcLoc& loc) {
        if (e->builtin == -2) {
            Type* mt = copyType(g_target.win64 ? tyLLong : tyInt);
            mt->base = e->ty;
            mt->memberPtrOf = e->cls;
            return newNum(e->val + 1, loc, mt);
        }
        Method* m = e->methods[0];
        if (target && isMemberPtr(target) && target->kind == TY_PTR)
            for (Method* x : e->methods) if (sameType(x->fn->ty, target->base) || sameParams(x->fn->ty, target->base)) m = x;
        if (m->isStatic) return newUnary(ND_ADDR, newVarNode(m->fn, loc), loc);
        Obj* f = m->isVirtual ? vcallThunk(m) : m->fn;
        Node* a = newUnary(ND_ADDR, newVarNode(f, loc), loc);
        addType(a);
        Type* pt = copyType(pointerTo(m->fn->ty));
        pt->memberPtrOf = m->owner;
        return newCast(a, pt);
    }
    // virtual call thunk: R f(A* this, args) { return this->m(args); }
    std::map<Method*, Obj*> vcallThunks;
    Obj* vcallThunk(Method* m) {
        auto it = vcallThunks.find(m);
        if (it != vcallThunks.end()) return it->second;
        Obj* t = new Obj();
        t->name = m->fn->name + "$vcall";
        t->asmName = "@" + modName + "@$vc" + m->fn->asmName;
        t->ty = m->fn->ty;
        t->isFunction = true; t->isStatic = true;
        prog->globals.push_back(t);
        vcallThunks[m] = t;
        FnState st = saveFn();
        beginFn(t);
        SrcLoc loc = m->fn->loc;
        std::vector<Node*> rest;
        for (size_t i = 1; i < t->params.size(); i++) rest.push_back(newVarNode(t->params[i], loc));
        Node* call = virtualCallExpr(newVarNode(t->params[0], loc), m->owner, m, rest, loc);
        Node* body = newNode(ND_BLOCK, loc);
        if (t->ty->base->kind == TY_VOID) body->body.push_back(exprStmtNode(call));
        else { Node* r = newNode(ND_RETURN, loc); r->lhs = isRefTy(t->ty->base) ? addrOf(call) : call; body->body.push_back(r); }
        endFn(t, body);
        restoreFn(st);
        return t;
    }

    // obj.*pm / p->*pm
    Node* memberPointerAccess(Node* n) {
        SrcLoc loc = cur().loc;
        bool arrow = is("->*");
        pos++;
        Node* pm = cxxValue(unary());
        addType(pm);
        n = cxxValue(n);
        addType(n);
        Node* obj = arrow ? derefP(n) : n;
        ClassInfo* oc = classOf(obj->ty);
        if (!isMemberPtr(pm->ty) || !oc) errorAt(loc, "Pointer to member required on right side of .* or ->*");
        ClassInfo* mc = pm->ty->memberPtrOf;
        Node* op = toBasePtr(addrOf(obj), oc, mc, loc);
        if (pm->ty->kind != TY_PTR) {
            // data member: *(T *)((char *)obj + pm - 1)
            Type* cp = pointerTo(tyChar);
            Node* a = newAdd(newCast(op, cp), newBinary(ND_SUB, newCast(pm, tyPtrDiffOrInt()), newNum(1, loc), loc), loc);
            return derefRef(derefP(newCast(a, pointerTo(pm->ty->base))));
        }
        Node* b = newNode(ND_METHODREF, loc);
        b->builtin = -3;
        b->lhs = op;
        b->rhs = pm;
        b->ty = tyVoid;
        return b;
    }
    Type* tyPtrDiffOrInt() { return g_target.win64 ? tyLLong : tyInt; }
    // call through a bound pointer to member function
    Node* callMemberPointer(Node* b, std::vector<Node*>& args, const SrcLoc& loc) {
        Type* ft = b->rhs->ty->base;     // method type with 'this'
        Type* sig = copyType(ft);
        sig->params.erase(sig->params.begin());
        sig->paramNames.erase(sig->paramNames.begin());
        if (!sig->defaultArgs.empty()) sig->defaultArgs.erase(sig->defaultArgs.begin());
        sig->isMethod = false;
        std::vector<Node*> a{newCast(b->lhs, ft->params[0])};
        appendConvertedArgs(ft, 1, sig, args, a, loc);
        Type* plain = pointerTo(ft);
        Node* n = mkCallExpr(newCast(b->rhs, plain), ft, a, loc);
        return isRefTy(n->ty) ? derefRef(n) : n;
    }
