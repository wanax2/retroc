// cxx_pexpr.inc - C++ front end, part 7: expression parsing (primary, postfix, unary, casts).

    bool memberNameCtx = false;     // parsing the operand of '&': A::m names a member, not this->m

    // value of a looked-up name
    Node* nameValue(VarScope* sc, const std::string& name, const SrcLoc& loc) {
        if (sc->memberOf) return implicitMember(sc->memberOf, name, loc);
        if (sc->var) {
            Obj* v = sc->var;
            if (v->isFunction) return overloadSetNode(v, loc);
            if (v->hasConstVal && !isRefTy(v->ty)) { Node* n = newVarNode(v, loc); return n; }
            return derefRef(newVarNode(v, loc));
        }
        if (sc->enumTy) return newNum(sc->enumVal, loc, sc->enumTy->kind == TY_ENUM ? sc->enumTy : tyInt);
        errorAt(loc, "Improper use of typedef symbol '%s'", name.c_str());
    }
    // a member of class c named without an object: this->name, or a static member
    Node* implicitMember(ClassInfo* c, const std::string& name, const SrcLoc& loc) {
        LookupResult r;
        lookupInClass(c, name, r);
        if (r.ambiguous) errorAt(loc, "Member is ambiguous: '%s::%s'", c->qname.c_str(), name.c_str());
        Obj* self = thisParam();
        ClassInfo* tc = self ? classOf(self->ty->base) : nullptr;
        if (!r.methods.empty()) {
            bool allStatic = true;
            for (Method* m : r.methods) if (!m->isStatic) allStatic = false;
            if (!self || (tc != c && !isBaseOf(c, tc))) {
                if (!allStatic && !self) errorAt(loc, "Use . or -> to call '%s::%s'", c->qname.c_str(), name.c_str());
                Node* n = methodRef(nullptr, r.methods, false, loc);
                if (self && !allStatic) n->lhs = ownerPtr(derefP(toBasePtr(newVarNode(self, loc), tc, c, loc)), c, r, loc);
                return n;
            }
            Node* obj = derefP(toBasePtr(newVarNode(self, loc), tc, c, loc));
            return methodRef(ownerPtr(obj, c, r, loc), r.methods, false, loc);
        }
        if (r.member) {
            if (!self) errorAt(loc, "Member '%s' cannot be used without an object", name.c_str());
            Node* obj = derefP(toBasePtr(newVarNode(self, loc), tc, c, loc));
            return memberLvalue(obj, c, r, loc);
        }
        if (r.stat) return nameValue(r.stat, name, loc);
        errorAt(loc, "Undefined symbol '%s'", name.c_str());
    }

    // A::name, ::name, A::B::f(...)
    Node* qualifiedPrimary(const SrcLoc& loc) {
        bool global;
        ClassInfo* q = parseNestedNameSpecifier(&global);
        std::string name;
        if (is("operator")) name = parseOperatorName();
        else if (is("~") && peekTok().kind == TK_IDENT) { pos++; name = "~" + getIdent(); }
        else name = getIdent();
        if (!q) {
            auto it = scopes[0].vars.find(name);
            if (it == scopes[0].vars.end()) errorAt(loc, "Undefined symbol '::%s'", name.c_str());
            return nameValue(&it->second, name, loc);
        }
        if (name[0] == '~' && isClassName(q, name.substr(1))) {
            Obj* self = thisParam();
            if (!self) errorAt(loc, "Use . or -> to call '%s::~%s'", q->qname.c_str(), q->name.c_str());
            ClassInfo* tc = classOf(self->ty->base);
            return cxxMemberAccess(derefP(newVarNode(self, loc)), "~", loc, true, q != tc ? q : nullptr);
        }
        if (isClassName(q, name) && is("(")) {
            // A::A(...) used as a functional cast
            return functionalCast(q->ty, loc);
        }
        LookupResult r;
        if (!lookupInClass(q, name, r)) errorAt(loc, "'%s' is not a member of '%s'", name.c_str(), q->qname.c_str());
        if (r.stat) {
            if (r.stat->typeDef) return functionalCast(r.stat->typeDef, loc);
            return nameValue(r.stat, name, loc);
        }
        Obj* self = thisParam();
        ClassInfo* tc = self ? classOf(self->ty->base) : nullptr;
        bool related = tc && (tc == q || isBaseOf(q, tc)) && !memberNameCtx;
        if (!r.methods.empty()) {
            if (!related) {
                Node* n = methodRef(nullptr, r.methods, true, loc);
                return n;
            }
            Node* obj = derefP(toBasePtr(newVarNode(self, loc), tc, q, loc));
            return methodRef(ownerPtr(obj, q, r, loc), r.methods, true, loc);
        }
        if (r.member) {
            if (!related) {
                // &A::m (pointer to member) handled by the caller
                Node* n = newNode(ND_METHODREF, loc);
                n->member = r.member;
                n->val = r.offset + r.member->offset;
                n->ty = r.member->ty;
                n->qualified = true;
                n->builtin = -2;       // marks a data member name without object
                n->cls = q;
                return n;
            }
            Node* obj = derefP(toBasePtr(newVarNode(self, loc), tc, q, loc));
            return memberLvalue(obj, q, r, loc);
        }
        errorAt(loc, "Improper use of '%s::%s'", q->qname.c_str(), name.c_str());
    }

    // T(args): functional cast / temporary object
    Node* functionalCast(Type* ty, const SrcLoc& loc) {
        skip("(");
        std::vector<Node*> args;
        if (!is(")")) for (;;) { args.push_back(assign()); if (consume(")")) break; skip(","); }
        else skip(")");
        return makeValueOfType(ty, args, loc);
    }
    Node* makeValueOfType(Type* ty, std::vector<Node*>& args, const SrcLoc& loc) {
        ClassInfo* c = classOf(ty);
        if (c) {
            if (c->abstract) errorAt(loc, "Cannot create instance of abstract class '%s'", c->qname.c_str());
            Obj* t = newTemp(c->ty);
            Node* init;
            if (args.size() == 1) init = initObject(t, c, args[0], loc);
            else init = constructAt(addrOf(newVarNode(t, loc)), c, args, loc);
            addTempDtor(t);
            Node* r = comma(init, newVarNode(t, loc));
            addType(r);
            return r;
        }
        if (args.empty()) return newCast(newNum(0, loc), ty);
        if (args.size() > 1) errorAt(loc, "Too many initializers");
        return castTo(args[0], ty, loc);
    }

    Node* cxxPrimary() {
        Token& t = cur();
        SrcLoc loc = t.loc;
        if (t.kind == TK_IDENT) {
            const std::string& s = t.text;
            if (s == "this") { pos++; return thisNode(loc); }
            if (g_lang.bc5 && (s == "true" || s == "false")) { pos++; return newNum(s == "true", loc, tyBool); }
            if (s == "operator") {
                std::string name = parseOperatorName();
                VarScope* sc = findVar(name);
                if (!sc) errorAt(loc, "Undefined symbol '%s'", name.c_str());
                return nameValue(sc, name, loc);
            }
            if (g_lang.exceptions && s == "throw") return throwExpr(loc);
            if (g_lang.exceptions && (s == "static_cast" || s == "const_cast" || s == "reinterpret_cast" || s == "dynamic_cast")) return newStyleCast(loc);
            if (g_lang.exceptions && s == "typeid") return typeidExpr(loc);
            if (isAt(pos + 1, "::") && (findTypedef(t) || isTemplateName(s) || isNamespaceName(s))) return qualifiedPrimary(loc);
            if (isTemplateName(s) && isAt(pos + 1, "<")) {
                // T<args>(...) or a function template with explicit arguments
                size_t save = pos;
                Type* ty = templateIdType();
                if (is("(")) return functionalCast(ty, loc);
                if (is("::")) { pos = save; return qualifiedPrimary(loc); }
                err("Expression syntax");
            }
            Type* td = findTypedef(t);
            if (td && isAt(pos + 1, "(")) { pos++; return functionalCast(td, loc); }
            if ((s == "int" || s == "char" || s == "long" || s == "double" || s == "float" || s == "short" || s == "unsigned" || s == "signed" || (g_lang.bc5 && s == "bool"))
                && isAt(pos + 1, "(")) {
                VarAttr a;
                Type* ty = declspec(&a);
                return functionalCast(ty, loc);
            }
            VarScope* sc = findVar(s);
            if (sc && !sc->memberOf && !sc->fnTemplates.empty() && (!sc->var || sc->var->isFunction)) {
                pos++;
                Node* n = newNode(ND_OVERLOADSET, loc);
                if (sc->var) n->fnset = overloadSet(sc->var);
                n->tmpls = sc->fnTemplates;
                n->ty = n->fnset.empty() ? tyInt : n->fnset[0]->ty;
                return n;
            }
            if (sc && (sc->var || sc->enumTy || sc->memberOf)) {
                bool builtin = !sc->memberOf && sc->var && !sc->var->isFunction ? false : true;
                (void)builtin;
                pos++;
                return nameValue(sc, s, loc);
            }
        }
        if (is("::")) return qualifiedPrimary(loc);
        return nullptr;   // fall back to the C primary expression
    }

    // args of a call: list up to ")"
    std::vector<Node*> callArgs() {
        std::vector<Node*> args;
        if (consume(")")) return args;
        for (;;) {
            Node* a = assign();
            if (a->kind != ND_OVERLOADSET && a->kind != ND_METHODREF) a = derefRef(a);
            addType(a);
            args.push_back(a);
            if (consume(")")) break;
            skip(",");
        }
        return args;
    }

    Node* cxxFuncall(Node* fn, const SrcLoc& loc) {
        std::vector<Node*> args = callArgs();
        if (fn->kind == ND_METHODREF && fn->builtin == -2) errorAt(loc, "Call of nonfunction");
        if (fn->kind == ND_METHODREF && fn->builtin == -3) return callMemberPointer(fn, args, loc);
        if (fn->kind == ND_METHODREF || fn->kind == ND_OVERLOADSET) return cxxCall(fn, args, loc);
        fn = derefRef(fn);
        addType(fn);
        if (classOf(fn->ty)) {
            std::vector<Node*> ops{fn};
            for (Node* a : args) ops.push_back(a);
            if (Node* o = overloadOp("()", ops, loc)) return o;
            errorAt(loc, "Call of nonfunction");
        }
        Type* fty = nullptr;
        if (fn->ty->kind == TY_FUNC) fty = fn->ty;
        else if (fn->ty->kind == TY_PTR && fn->ty->base->kind == TY_FUNC) fty = fn->ty->base;
        else errorAt(loc, "Call of nonfunction");
        if (fty->isMethod) errorAt(loc, "Use .* or ->* to call a pointer to member function");
        std::string fname = fn->kind == ND_VAR ? fn->var->name : "";
        if ((int)args.size() < argCountMin(fty)) errorAt(loc, "Too few parameters in call%s", fname.empty() ? "" : (" to '" + fname + "'").c_str());
        if (args.size() > fty->params.size() && !fty->variadic && fty->hasProto) errorAt(loc, "Extra parameter in call%s", fname.empty() ? "" : (" to '" + fname + "'").c_str());
        std::vector<Node*> a;
        appendConvertedArgs(fty, 0, fty, args, a, loc);
        Node* n = mkCallExpr(fn, fty, a, loc);
        return isRefTy(n->ty) ? derefRef(n) : n;
    }

    Node* cxxPostfixOps(Node* n) {
        for (;;) {
            SrcLoc loc = cur().loc;
            if (consume("(")) { n = cxxFuncall(n, loc); continue; }
            if (consume("[")) {
                Node* idx = expr();
                skip("]");
                n = cxxValue(n);
                if (Node* o = overloadOp("[]", {n, idx}, loc)) { n = o; continue; }
                n = toScalar(n);
                idx = toScalar(cxxValue(idx));
                addType(n); addType(idx);
                if (!isPtrLike(n->ty) && !isPtrLike(idx->ty)) errorAt(loc, "Invalid indirection");
                n = newUnary(ND_DEREF, newAdd(n, idx, loc), loc);
                addType(n);
                continue;
            }
            if (consume(".") || is("->")) {
                bool arrow = false;
                if (consume("->")) arrow = true;
                n = cxxValue(n);
                addType(n);
                if (arrow) {
                    // operator-> on class objects
                    int guard = 0;
                    while (classOf(n->ty) && guard++ < 16) {
                        Node* o = overloadOp("->", {n}, loc);
                        if (!o) errorAt(loc, "Pointer to structure required on left side of -> or ->*");
                        n = derefRef(o);
                        addType(n);
                    }
                    if (!isPtrLike(n->ty)) errorAt(loc, "Pointer to structure required on left side of -> or ->*");
                    n = derefP(n);
                }
                if (!classOf(n->ty)) {
                    if (isAgg(n->ty)) { n = structRef(n, loc); continue; }
                    errorAt(loc, "Structure required on left side of . or .*");
                }
                // member name: name, ~name, operator..., Base::name
                bool global;
                ClassInfo* q = nullptr;
                if (cur().kind == TK_IDENT && isAt(pos + 1, "::")) q = parseNestedNameSpecifier(&global);
                std::string name;
                if (is("operator")) name = parseOperatorName();
                else if (consume("~")) { getIdent(); name = "~"; }
                else name = getIdent();
                n = cxxMemberAccess(n, name, loc, q != nullptr, q);
                continue;
            }
            if (is(".*") || is("->*")) { n = memberPointerAccess(n); continue; }
            if (is("++") || is("--")) {
                std::string op = cur().text;
                pos++;
                n = cxxValue(n);
                if (Node* o = overloadOp(op, {n}, loc, true)) { n = o; continue; }
                n = newIncDec(n, op == "++" ? 1 : -1, loc);
                continue;
            }
            return n;
        }
    }

    // unary operators in C++: new/delete, overloaded operators
    Node* cxxUnary() {
        SrcLoc loc = cur().loc;
        if (is("::") && (isAt(pos + 1, "new") || isAt(pos + 1, "delete"))) {
            pos++;
            if (consume("new")) return newExpr(loc, true);
            pos++;
            return deleteExpr(loc, true);
        }
        if (consume("new")) return newExpr(loc, false);
        if (consume("delete")) return deleteExpr(loc, false);
        static const char* uops[] = {"-", "+", "!", "~", "*", "&", "++", "--", nullptr};
        for (int i = 0; uops[i]; i++) {
            if (!is(uops[i])) continue;
            std::string op = uops[i];
            pos++;
            bool saveMN = memberNameCtx;
            memberNameCtx = op == "&" && ((cur().kind == TK_IDENT && isAt(pos + 1, "::")) || is("::"));
            Node* e = (op == "++" || op == "--") ? unary() : castExpr();
            memberNameCtx = saveMN;
            if (op == "&" && (e->kind == ND_METHODREF || e->kind == ND_OVERLOADSET)) return addressOfMember(e, loc);
            e = cxxValue(e);
            if (Node* o = overloadOp(op, {e}, loc)) return o;
            if (op == "&") {
                addType(e);
                if (e->kind == ND_COMMA && e->rhs->kind == ND_VAR) return comma(e->lhs, addrOf(e->rhs));
                if (e->kind == ND_FUNCALL && e->retBuf) return comma(e, addrOf(newVarNode(e->retBuf, loc)));
                return unaryBuiltin(op, e, loc);
            }
            e = toScalar(e);
            return unaryBuiltin(op, e, loc);
        }
        return nullptr;
    }
    Node* addressOfMember(Node* e, const SrcLoc& loc) {
        if (e->kind == ND_OVERLOADSET) return e;   // resolved by the target type
        if (e->kind == ND_METHODREF && (e->builtin == -2 || (e->qualified && !e->lhs))) return memberPointerValue(e, nullptr, loc);
        if (e->kind == ND_METHODREF && e->lhs) {
            // &obj.f is not allowed; &this->f / &f inside a member: pointer to member (Borland accepted it)
            Node* n = methodRef(nullptr, e->methods, true, loc);
            return memberPointerValue(n, nullptr, loc);
        }
        errorAt(loc, "Must take address of a memory location");
    }
    // built-in unary operator on an already parsed operand
    Node* unaryBuiltin(const std::string& op, Node* e, const SrcLoc& loc) {
        addType(e);
        if (op == "-") { if (!isArith(e->ty)) errorAt(loc, "Illegal use of pointer"); return newUnary(ND_NEG, e, loc); }
        if (op == "+") { if (!isArith(e->ty)) errorAt(loc, "Illegal use of pointer"); return newCast(e, intPromote(e->ty)); }
        if (op == "!") return newUnary(ND_NOT, e, loc);
        if (op == "~") { if (!isInteger(e->ty)) errorAt(loc, "Illegal use of floating point"); return newUnary(ND_BITNOT, e, loc); }
        if (op == "*") {
            if (e->ty->kind == TY_FUNC) return e;
            if (!isPtrLike(e->ty)) errorAt(loc, "Invalid indirection");
            return derefRef(newUnary(ND_DEREF, e, loc));
        }
        if (op == "&") {
            if (e->kind == ND_MEMBER && e->member->bitWidth >= 0) errorAt(loc, "Cannot take address of bit field");
            if (e->kind == ND_VAR && e->var->ty->kind == TY_FUNC) return newUnary(ND_ADDR, e, loc);
            if (!isLvalue(e) && e->kind != ND_STMT_EXPR && e->kind != ND_DEREF && e->kind != ND_MEMBER) errorAt(loc, "Must take address of a memory location");
            return newUnary(ND_ADDR, e, loc);
        }
        if (op == "++") return toAssign(newBinary(ND_ADD, e, newNum(1, loc), loc));
        if (op == "--") return toAssign(newBinary(ND_SUB, e, newNum(1, loc), loc));
        errorAt(loc, "Expression syntax");
    }

    // (T)e and T(e) conversions in C++
    Node* castTo(Node* e, Type* ty, const SrcLoc& loc) {
        if (e->kind == ND_OVERLOADSET) {
            Obj* f = e->fnset[0];
            if (isPtr(ty) && ty->base->kind == TY_FUNC) for (Obj* o : e->fnset) if (sameType(o->ty, ty->base)) f = o;
            e = newVarNode(f, loc);
        }
        e = cxxValue(e);
        addType(e);
        if (ty->kind == TY_VOID) return newCast(e, ty);
        if (isRefTy(ty)) {
            ClassInfo* tc = classOf(ty->base), *ec = classOf(e->ty);
            if (tc && ec && tc != ec) {
                if (isBaseOf(tc, ec)) return derefP(toBasePtr(addrOf(e), ec, tc, loc));
                if (isBaseOf(ec, tc)) return derefP(downcastPtr(addrOf(e), ec, tc, pointerTo(tc->ty), loc));
            }
            if (cxxIsLvalue(e)) return derefP(newCast(addrOf(e), pointerTo(ty->base)));
            return derefP(bindReference(e, ty, loc));
        }
        ClassInfo* tc = classOf(ty);
        if (tc) {
            std::vector<Node*> args{e};
            ClassInfo* ec = classOf(e->ty);
            if (ec == tc) return e;
            if (ec && isBaseOf(tc, ec)) return derefP(toBasePtr(addrOf(e), ec, tc, loc));
            return makeValueOfType(ty, args, loc);
        }
        if (classOf(e->ty)) return convertTo(e, ty, loc);
        if (isPtr(ty) && (isPtr(e->ty) || e->ty->kind == TY_ARRAY)) {
            ClassInfo* bc = classOf(ty->base), *dc = classOf(e->ty->base);
            if (bc && dc && bc != dc) {
                if (isBaseOf(bc, dc)) return upcastPtr(e, dc, bc, ty, loc);
                if (isBaseOf(dc, bc)) return downcastPtr(e, dc, bc, ty, loc);
            }
        }
        if (ty->isBool) return boolValue(e);
        if (isAgg(e->ty)) errorAt(loc, "Illegal structure operation");
        return newCast(e, ty);
    }

    Node* newStyleCast(const SrcLoc& loc) {
        std::string kind = getIdent();
        skip("<");
        Type* ty = typeName_();
        skip(">");
        skip("(");
        Node* e = expr();
        skip(")");
        if (kind == "dynamic_cast") return dynamicCast(e, ty, loc);
        return castTo(e, ty, loc);
    }
