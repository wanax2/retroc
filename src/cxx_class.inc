// cxx_class.inc - C++ front end, part 2: class definitions, member functions, virtual tables.

    std::vector<ClassInfo*> classStack;        // classes whose bodies are being parsed
    ClassInfo* declQual = nullptr;             // qualifier of the last declarator name (A:: in A::f)
    Type* convType = nullptr;                  // target type of the last "operator T" name
    bool allowCtorInit = false;                // declarator may stop at "(" (object initializer)
    struct Deferred { Method* m = nullptr; Obj* fn = nullptr; size_t start = 0, end = 0; std::vector<ClassInfo*> scopesCls; };
    std::vector<Deferred> deferred;            // inline member function bodies parsed after the class

    ClassInfo* curClass() { return classStack.empty() ? nullptr : classStack.back(); }

    // class named by a type name (typedef or tag)
    ClassInfo* classByTypeName(const std::string& name) {
        VarScope* sc = findVar(name);
        if (sc && sc->typeDef && sc->typeDef->cls && !sc->var) return sc->typeDef->cls;
        Type* t = findTag(name);
        if (t && t->cls) return t->cls;
        return nullptr;
    }
    ClassInfo* nestedClass(ClassInfo* c, const std::string& name) {
        if (isClassName(c, name)) return c;
        LookupResult r;
        if (lookupInClass(c, name, r) && r.stat && r.stat->typeDef && r.stat->typeDef->cls) return r.stat->typeDef->cls;
        return nullptr;
    }
    Type* nestedType(ClassInfo* c, const std::string& name) {
        if (isClassName(c, name)) return c->ty;
        LookupResult r;
        if (lookupInClass(c, name, r) && r.stat && r.stat->typeDef) return r.stat->typeDef;
        return nullptr;
    }

    // "A::B::" prefix (and a leading "::"); returns the innermost class, pos at the final component
    ClassInfo* parseNestedNameSpecifier(bool* global) {
        *global = false;
        if (is("::")) { pos++; *global = true; }
        ClassInfo* c = nullptr;
        for (;;) {
            if (cur().kind != TK_IDENT) break;
            if (isAt(pos + 1, "<") && !c && isTemplateName(cur().text)) {
                ClassInfo* n = templateClassAt();
                if (!n) break;
                c = n;
                skip("::");
                continue;
            }
            if (!isAt(pos + 1, "::")) break;
            ClassInfo* n = nullptr;
            if (c) n = nestedClass(c, cur().text);
            else if (*global) { auto it = scopes[0].vars.find(cur().text); if (it != scopes[0].vars.end() && it->second.typeDef) n = it->second.typeDef->cls; if (!n) { auto t = scopes[0].tags.find(cur().text); if (t != scopes[0].tags.end()) n = t->second->cls; } }
            else n = classByTypeName(cur().text);
            if (!n) break;
            c = n;
            pos += 2;
        }
        return c;
    }

    // At "X::..." or "::X" in a declaration specifier: consume and return the type if the qualified
    // name denotes a type; otherwise consume nothing and return null.
    Type* tryQualifiedType() {
        size_t save = pos;
        bool global;
        ClassInfo* c = parseNestedNameSpecifier(&global);
        if (cur().kind == TK_IDENT) {
            Type* t = nullptr;
            if (c) {
                bool ctorName = isClassName(c, cur().text) && isAt(pos + 1, "(");
                if (!ctorName) t = nestedType(c, cur().text);
            } else if (global) {
                auto it = scopes[0].vars.find(cur().text);
                if (it != scopes[0].vars.end() && it->second.typeDef && !it->second.var) t = it->second.typeDef;
            }
            if (t) { pos++; return t; }
        }
        pos = save;
        return nullptr;
    }

    // operator name after "operator": returns "operator+", "operator()", "operator $conv" (convType set) ...
    std::string parseOperatorName() {
        skip("operator");
        static const char* ops[] = {"+=", "-=", "*=", "/=", "%=", "^=", "&=", "|=", "<<=", ">>=", "<<", ">>", "==", "!=",
                                    "<=", ">=", "&&", "||", "++", "--", "->*", "->", ",", "+", "-", "*", "/", "%", "^",
                                    "&", "|", "~", "!", "=", "<", ">", nullptr};
        if (consume("(")) { skip(")"); return "operator()"; }
        if (consume("[")) { skip("]"); return "operator[]"; }
        if (is("new") || is("delete")) {
            std::string w = tk[pos++].text;
            if (consume("[")) { skip("]"); w += "[]"; }
            return "operator " + w;
        }
        for (int i = 0; ops[i]; i++) if (consume(ops[i])) return std::string("operator") + ops[i];
        // conversion function: operator type
        VarAttr a;
        Type* t = declspec(&a);
        t = pointers(t, nullptr, a.ptrMod);
        if (cxxRefSuffix()) t = refTo(t);
        convType = t;
        return "operator $conv";
    }
    bool cxxRefSuffix() { return g_lang.cxx && consume("&"); }

    // ---------------------------------------------------------- class definition
    Type* classSpecifier(TypeKind kind, bool isClassKw) {
        std::string tag;
        SrcLoc loc = cur().loc;
        if (cur().kind == TK_IDENT) tag = getIdent();
        if (!tag.empty() && !is("{") && !is(":")) {
            // reference to an existing class or a forward declaration
            Type* t = findTag(tag);
            if (!t) { VarScope* sc = findVar(tag); if (sc && sc->typeDef && sc->typeDef->cls) t = sc->typeDef; }
            if (t && !(is(";") && !scopes.back().tags.count(tag) && scopes.size() > 1 && false)) return t;
            return declareClassTag(kind, tag, loc, isClassKw);
        }
        Type* ty = nullptr;
        if (!tag.empty()) {
            auto it = scopes.back().tags.find(tag);
            if (it != scopes.back().tags.end() && !it->second->complete && it->second->kind == kind) ty = it->second;
        }
        if (!ty) ty = declareClassTag(kind, tag, loc, isClassKw);
        classDefinition(ty, isClassKw);
        return ty;
    }

    // base clause and body of a class whose type exists (also used for template instances)
    void classDefinition(Type* ty, bool isClassKw) {
        ClassInfo* ci = ty->cls;
        ci->isStruct = !isClassKw;
        // base classes
        if (consume(":")) {
            do {
                int access = isClassKw ? 2 : 0;
                bool virt = false;
                for (;;) {
                    if (consume("public")) access = 0;
                    else if (consume("protected")) access = 1;
                    else if (consume("private")) access = 2;
                    else if (consume("virtual")) virt = true;
                    else break;
                }
                bool global;
                ClassInfo* q = parseNestedNameSpecifier(&global);
                ClassInfo* b = nullptr;
                if (cur().kind == TK_IDENT) {
                    std::string bn = getIdent();
                    if (q) b = nestedClass(q, bn);
                    else b = classByTypeName(bn);
                    if (!b && isTemplateName(bn)) { pos--; b = templateIdClass(); }
                    if (!b) errorAt(prevLoc(), "Undefined structure '%s'", bn.c_str());
                } else err("Base class name expected");
                if (!b->complete) errorAt(prevLoc(), "Undefined structure '%s'", b->name.c_str());
                BaseSpec bs;
                bs.cls = b; bs.isVirtual = virt; bs.access = access;
                ci->bases.push_back(bs);
                if (virt) ci->hasVBases = true;
                if (b->hasVBases) ci->hasVBases = true;
            } while (consume(","));
        }
        skip("{");
        classBody(ci, isClassKw ? 2 : 0);
    }

    Type* declareClassTag(TypeKind kind, const std::string& tag, const SrcLoc& loc, bool isClassKw) {
        Type* ty = structType();
        ty->kind = kind; ty->tag = tag; ty->loc = loc;
        ClassInfo* ci = new ClassInfo();
        ci->name = tag.empty() ? strfmt("$anon%d", uniqueId++) : tag;
        ci->outer = curClass();
        ci->qname = ci->outer ? ci->outer->qname + "::" + ci->name : !nsStack.empty() ? nsStack.back()->qname + "::" + ci->name : ci->name;
        ci->ty = ty;
        ci->isUnion = kind == TY_UNION;
        ci->isStruct = !isClassKw;
        ty->cls = ci;
        if (!tag.empty()) {
            scopes.back().tags[tag] = ty;
            VarScope& vs = scopes.back().vars[tag];
            if (!vs.var) vs.typeDef = ty;
        }
        return ty;
    }

    void classBody(ClassInfo* ci, int defaultAccess) {
        Type* ty = ci->ty;
        classStack.push_back(ci);
        enterScope();
        scopes.back().cls = ci;
        int access = defaultAccess;
        std::vector<Member> dataMembers;
        while (!consume("}")) {
            if (cur().kind == TK_EOF) err("Declaration terminated incorrectly");
            if (pragmaPack()) continue;
            if (consume(";")) continue;
            if (consume("public")) { skip(":"); access = 0; continue; }
            if (consume("protected")) { skip(":"); access = 1; continue; }
            if (consume("private")) { skip(":"); access = 2; continue; }
            if (is("template")) { templateDecl(); continue; }
            if (consume("friend")) { friendDecl(ci); continue; }
            if (is("using")) { while (!consume(";")) pos++; continue; }
            VarAttr attr;
            Type* bt = declspec(&attr);
            if (attr.isTypedef) { parseTypedef(bt, &attr); continue; }
            if (isAgg(bt) && consume(";")) {
                // anonymous union/struct member (or a nested class declaration)
                if (bt->tag.empty() || (bt->cls && bt->cls->name.compare(0, 5, "$anon") == 0)) {
                    Member m; m.ty = bt; m.loc = prevLoc(); m.access = access;
                    if (bt->cls) bt->cls = nullptr;     // plain aggregate, members found through it
                    dataMembers.push_back(m);
                }
                continue;
            }
            if (bt->kind == TY_ENUM && consume(";")) continue;
            bool first = true;
            while (!consume(";")) {
                if (!first) skip(",");
                first = false;
                Member m;
                m.loc = cur().loc;
                m.access = access;
                if (is(":")) m.ty = bt;
                else {
                    allowCtorInit = false;
                    declQual = nullptr;
                    m.ty = declarator(bt, &m.name, &attr);
                }
                if (m.ty->kind == TY_FUNC) {
                    Method* me = declareMethod(ci, m.name, m.ty, attr, access, m.loc);
                    if (consume("=")) {
                        // pure virtual "= 0"
                        if (cur().kind == TK_NUM && cur().text == "0") { pos++; me->isPure = true; me->isVirtual = true; ci->abstract = true; }
                        else err("Declaration syntax error");
                    }
                    if (is("{") || is(":") || is("try")) {
                        // inline body: parsed after the class is complete
                        Deferred d;
                        d.m = me; d.fn = me->fn;
                        d.start = pos;
                        if (consume(":")) { while (!is("{") && cur().kind != TK_EOF) { if (consume("(")) skipBalanced("(", ")"); else pos++; } }
                        skip("{");
                        skipBalanced("{", "}");
                        d.end = pos;
                        me->isInline = true;
                        me->hasBody = true;
                        me->fn->isComdat = true;
                        deferred.push_back(d);
                        break;
                    }
                    continue;
                }
                if (attr.isStatic) {
                    // static data member: declared here, defined (once) at file scope
                    Obj* v = new Obj();
                    v->name = m.name; v->ty = m.ty;
                    v->asmName = mangleVar(ci->qname, m.name);
                    v->isExtern = true;
                    if (ci->tmpl) v->isComdat = true;
                    v->loc = m.loc;
                    if (consume("=")) {
                        Node* e = assign();
                        addType(e);
                        if (isInteger(m.ty) && isConstExpr(e)) { v->hasConstVal = true; v->constVal = eval(e); }
                    }
                    VarScope& vs = scopes.back().vars[m.name];
                    vs.var = v;
                    prog->globals.push_back(v);
                    continue;
                }
                if (consume(":")) {
                    m.bitWidth = (int)constExpr();
                    if (m.bitWidth < 0 || m.bitWidth > tyInt->size * 8) errorAt(m.loc, "Bit field too large");
                    if (!isInteger(m.ty)) errorAt(m.loc, "Bit fields must be signed or unsigned int");
                }
                if (m.ty->kind == TY_VOID) errorAt(m.loc, "Member '%s' cannot be void", m.name.c_str());
                if (isAgg(m.ty) && !m.ty->complete) errorAt(m.loc, "Undefined structure '%s'", m.ty->tag.c_str());
                dataMembers.push_back(m);
            }
        }
        // class-scope names (typedefs, enum constants, nested classes, static members)
        for (auto& kv : scopes.back().vars) {
            VarScope* v = new VarScope(kv.second);
            ci->names[kv.first] = v;
        }
        for (auto& kv : scopes.back().tags) {
            if (!ci->names.count(kv.first)) { VarScope* v = new VarScope(); v->typeDef = kv.second; ci->names[kv.first] = v; }
        }
        leaveScope();
        classStack.pop_back();
        finishClass(ci, dataMembers);
        if (classStack.empty()) parseDeferredBodies();
    }

    void skipBalanced(const char* open, const char* close) {
        int depth = 1;
        while (depth > 0) {
            if (cur().kind == TK_EOF) err("Unexpected end of file");
            if (is(open)) depth++;
            else if (is(close)) depth--;
            pos++;
        }
    }

    void friendDecl(ClassInfo* ci) {
        if (consume("class") || consume("struct") || consume("union")) {
            // friend class X;  (access checking is not enforced)
            while (!consume(";")) pos++;
            return;
        }
        VarAttr attr;
        Type* bt = declspec(&attr);
        declQual = nullptr;
        std::string name;
        SrcLoc nloc = cur().loc;
        allowCtorInit = false;
        Type* ty = declarator(bt, &name, &attr, &nloc);
        ClassInfo* q = declQual;
        if (ty->kind != TY_FUNC) { skip(";"); return; }
        if (q) { skip(";"); return; }   // friend A::f(); - member of another class, nothing to declare
        // a friend function is a global function
        size_t nm = name.find_last_of(':');
        if (nm != std::string::npos) name = name.substr(nm + 1);
        Obj* fn = declareFunction(name, ty, &attr, nloc, true);
        if (is("{")) {
            Deferred d;
            d.fn = fn;
            d.start = pos;
            skip("{");
            skipBalanced("{", "}");
            d.end = pos;
            d.scopesCls = classStack;
            fn->isInline = true;
            fn->isComdat = true;
            deferred.push_back(d);
            return;
        }
        skip(";");
        (void)ci;
    }

    // Declare a member function (from the class body)
    Method* declareMethod(ClassInfo* ci, std::string name, Type* fty, VarAttr& attr, int access, const SrcLoc& loc) {
        Method* m = new Method();
        if (isClassName(ci, name)) { name = "$ctor"; m->isCtor = true; }
        else if (name[0] == '~' && isClassName(ci, name.substr(1))) { name = "$dtor"; m->isDtor = true; }
        else if (name[0] == '~') errorAt(loc, "Destructor name must match the class name");
        else if (name == "operator $conv") { m->isConv = true; fty = copyType(fty); fty->base = convType; }
        if (name == "operator new" || name == "operator delete" || name == "operator new[]" || name == "operator delete[]") attr.isStatic = true;
        m->name = name;
        m->sig = fty;
        m->owner = ci;
        m->access = access;
        m->isVirtual = attr.isVirtual;
        m->isStatic = attr.isStatic;
        m->isConst = fty->isConst;
        m->isInline = attr.isInline;
        // redeclaration?
        for (Method* o : ci->methods) if (o->name == name && sameParams(o->sig, fty) && o->isConst == m->isConst) return o;
        m->fn = makeMethodObj(ci, m);
        ci->methods.push_back(m);
        if (m->isCtor) {
            ci->userCtor = true;
            if (isCopyCtorSig(ci, fty)) ci->userCopyCtor = true;
        }
        if (m->isDtor) ci->userDtor = true;
        if (name == "operator=" && fty->params.size() == 1) {
            Type* p = fty->params[0];
            if (classOf(p) == ci) ci->userAssign = true;
        }
        return m;
    }

    bool isCopyCtorSig(ClassInfo* ci, Type* sig) {
        size_t n = sig->params.size();
        if (n < 1) return false;
        Type* p = sig->params[0];
        if (!isRefTy(p) || classOf(p) != ci) return false;
        for (size_t i = 1; i < n; i++) if (i >= sig->defaultArgs.size() || sig->defaultArgs[i].first == 0) return false;
        return true;
    }

    // function object for a method: 'this' (and the destructor's flags) become ordinary parameters
    Obj* makeMethodObj(ClassInfo* ci, Method* m) {
        Type* ft = copyType(m->sig);
        ft->hasProto = true;
        if (m->isCtor || m->isDtor) ft->base = tyVoid;
        if (!m->isStatic) {
            ft->params.insert(ft->params.begin(), ptrTo(ci->ty));
            ft->paramNames.insert(ft->paramNames.begin(), "this");
            if (!ft->defaultArgs.empty()) ft->defaultArgs.insert(ft->defaultArgs.begin(), {0, 0});
            ft->isMethod = true;
        }
        if (m->isDtor) {
            ft->params.push_back(tyInt);
            ft->paramNames.push_back("$flags");
        }
        if (m->isCtor && ci->hasVBases) {
            ft->params.push_back(tyInt);
            ft->paramNames.push_back("$most");
        }
        Obj* f = new Obj();
        f->name = ci->qname + "::" + (m->isCtor ? ci->name : m->isDtor ? "~" + ci->name : m->name);
        f->ty = ft;
        f->isFunction = true;
        f->isExtern = true;
        f->method = m;
        f->asmName = mangleFn(ci->qname, m->name, m->sig, m->isConst);
        if (ci->tmpl) f->isComdat = true;
        prog->globals.push_back(f);
        return f;
    }

    // layout and virtual table of a finished class
    void finishClass(ClassInfo* ci, std::vector<Member>& dataMembers) {
        Type* ty = ci->ty;
        // ---- virtual functions
        ClassInfo* primary = nullptr;
        for (auto& b : ci->bases) if (!b.isVirtual && b.cls->vptrOffset >= 0) { primary = b.cls; break; }
        ci->primary = primary;
        if (primary) { ci->vtbl = primary->vtbl; ci->vtblIntro = primary->vtblIntro; }
        for (Method* m : ci->methods) {
            if (m->isStatic || m->isCtor) continue;
            bool overrides = false;
            for (auto& b : ci->bases) if (findVirtualIn(b.cls, m)) overrides = true;
            if (!m->isVirtual && !overrides) continue;
            m->isVirtual = true;
            int slot = -1;
            for (size_t i = 0; i < ci->vtbl.size(); i++) if (sameVirtual(ci->vtbl[i], m)) { slot = (int)i; break; }
            if (slot >= 0) { ci->vtbl[slot] = m; m->vindex = slot; }
            else { m->vindex = (int)ci->vtbl.size(); ci->vtbl.push_back(m); ci->vtblIntro.push_back(ci); }
            m->vowner = ci;
        }
        // ---- layout: non-virtual bases, vptr, data members, virtual bases
        std::vector<Member> mem;
        for (size_t i = 0; i < ci->bases.size(); i++) {
            BaseSpec& b = ci->bases[i];
            if (b.isVirtual) continue;
            Member m; m.ty = baseViewOf(b.cls); m.isBase = true; m.name = ""; m.loc = ty->loc;
            b.memberIndex = (int)mem.size();
            mem.push_back(m);
        }
        bool ownVptr = !primary && !ci->vtbl.empty();
        int vptrIndex = -1;
        if (ownVptr) {
            Member m;
            m.name = "$vptr";
            m.ty = pointerTo(pointerTo(funcType(tyVoid)));
            vptrIndex = (int)mem.size();
            mem.push_back(m);
        }
        // virtual base pointers (one per virtual base reachable from this class)
        std::vector<ClassInfo*> vbases;
        collectVirtualBases(ci, vbases);
        std::vector<int> vbPtrIndex;
        for (ClassInfo* vb : vbases) {
            Member m;
            m.name = "$vb_" + vb->qname;
            m.ty = pointerTo(vb->ty);
            vbPtrIndex.push_back((int)mem.size());
            mem.push_back(m);
        }
        for (auto& m : dataMembers) mem.push_back(m);
        // virtual base subobjects at the end (only used when this class is the most derived object)
        std::vector<int> vbIndex;
        for (ClassInfo* vb : vbases) {
            Member m; m.ty = vb->ty; m.isVBase = true; m.name = "";
            vbIndex.push_back((int)mem.size());
            mem.push_back(m);
        }
        ty->members = mem;
        layoutStruct(ty);
        if (ty->size == 0) { ty->size = 1; }
        for (auto& b : ci->bases) if (!b.isVirtual) b.offset = ty->members[b.memberIndex].offset;
        if (ownVptr) ci->vptrOffset = ty->members[vptrIndex].offset;
        else if (primary) { for (auto& b : ci->bases) if (b.cls == primary && !b.isVirtual) ci->vptrOffset = b.offset + primary->vptrOffset; }
        ci->vbasePtrs.clear();
        for (size_t i = 0; i < vbases.size(); i++) ci->vbasePtrs.push_back({vbases[i], ty->members[vbPtrIndex[i]].offset});
        ci->vbaseObjs.clear();
        for (size_t i = 0; i < vbases.size(); i++) ci->vbaseObjs.push_back({vbases[i], ty->members[vbIndex[i]].offset});
        // size of the class when it is a base subobject (without its virtual bases)
        ci->baseSize = ty->size;
        if (!vbases.empty()) {
            int end = 0;
            for (auto& m : ty->members) if (!m.isVBase) end = std::max(end, m.offset + m.ty->size);
            ci->baseSize = end ? end : 1;
        }
        ty->complete = true;
        ci->complete = true;
        for (Method* m : ci->methods) if (m->isPure) ci->abstract = true;
    }

    Type* baseViewOf(ClassInfo* c) {
        if (c->baseSize == c->ty->size) return c->ty;
        if (!c->baseView) { c->baseView = copyType(c->ty); c->baseView->size = c->baseSize; }
        return c->baseView;
    }

    // virtual bases of c (direct or indirect), each once
    void collectVirtualBases(ClassInfo* c, std::vector<ClassInfo*>& out) {
        for (auto& b : c->bases) {
            if (b.isVirtual && std::find(out.begin(), out.end(), b.cls) == out.end()) out.push_back(b.cls);
            collectVirtualBases(b.cls, out);
        }
    }

    bool sameVirtual(Method* a, Method* b) {
        if (a->isDtor && b->isDtor) return true;
        if (a->isDtor || b->isDtor) return false;
        if (a->isConv && b->isConv) return sameType(a->sig->base, b->sig->base);
        return a->name == b->name && sameParams(a->sig, b->sig) && a->isConst == b->isConst;
    }
    Method* findVirtualIn(ClassInfo* c, Method* m) {
        for (Method* x : c->vtbl) if (sameVirtual(x, m)) return x;
        for (auto& b : c->bases) if (Method* r = findVirtualIn(b.cls, m)) return r;
        return nullptr;
    }

    void parseDeferredBodies() {
        while (!deferred.empty()) {
            std::vector<Deferred> list;
            list.swap(deferred);
            for (auto& d : list) {
                size_t save = pos;
                pos = d.start;
                if (d.m) cxxFunctionBody(d.m->fn, d.fn->loc);
                else {
                    // friend function defined in a class: class names are visible in its body
                    cxxFunctionBody(d.fn, d.fn->loc, &d.scopesCls);
                }
                pos = save;
            }
        }
    }
