// pp.cpp - tokenizer and preprocessor
#include "pp.h"
#include <ctime>

// ---------------------------------------------------------------- tokenizer

static const char* kPuncts[] = {
    "<<=", ">>=", "...", "->*", "==", "!=", "<=", ">=", "->", "++", "--", "<<", ">>",
    "&&", "||", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", "##", "::", ".*", nullptr
};

static bool isIdent1(int c) { return isalpha(c) || c == '_' || c == '$'; }
static bool isIdent2(int c) { return isalnum(c) || c == '_' || c == '$'; }

// Remove CRs, ^Z, and backslash-newline splices (keeping line numbers right).
static std::string cleanSource(const std::string& in) {
    std::string s;
    s.reserve(in.size() + 2);
    for (size_t i = 0; i < in.size(); i++) {
        char c = in[i];
        if (c == 0x1A) break;           // DOS end-of-file
        if (c == '\r') continue;
        s += c;
    }
    std::string out;
    out.reserve(s.size() + 2);
    int pending = 0;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '\\' && i + 1 < s.size() && s[i + 1] == '\n') { i++; pending++; continue; }
        if (s[i] == '\n') { out += '\n'; while (pending > 0) { out += '\n'; pending--; } continue; }
        out += s[i];
    }
    while (pending-- > 0) out += '\n';
    if (out.empty() || out.back() != '\n') out += '\n';
    return out;
}

std::vector<Token> tokenizeBuffer(const std::string& raw, const std::string* file) {
    std::string src = cleanSource(raw);
    std::vector<Token> toks;
    int line = 1;
    bool bol = true, space = false;
    size_t i = 0, n = src.size();
    auto add = [&](TokKind k, size_t start, size_t end) {
        Token t;
        t.kind = k;
        t.text = src.substr(start, end - start);
        t.loc.file = file;
        t.loc.line = line;
        t.bol = bol;
        t.space = space;
        toks.push_back(std::move(t));
        bol = false; space = false;
    };
    while (i < n) {
        char c = src[i];
        if (c == '\n') { line++; i++; bol = true; space = false; continue; }
        if (c == ' ' || c == '\t' || c == '\f' || c == '\v') { i++; space = true; continue; }
        if (c == '/' && i + 1 < n && src[i + 1] == '/') {
            while (i < n && src[i] != '\n') i++;
            space = true; continue;
        }
        if (c == '/' && i + 1 < n && src[i + 1] == '*') {
            size_t j = src.find("*/", i + 2);
            SrcLoc l{file, line};
            if (j == std::string::npos) errorAt(l, "Unterminated comment");
            for (size_t k = i; k < j; k++) if (src[k] == '\n') line++;
            i = j + 2; space = true; continue;
        }
        // numbers (pp-number)
        if (isdigit((unsigned char)c) || (c == '.' && i + 1 < n && isdigit((unsigned char)src[i + 1]))) {
            size_t s = i++;
            for (;;) {
                if (i + 1 < n && strchr("eEpP", src[i]) && (src[i + 1] == '+' || src[i + 1] == '-')) { i += 2; continue; }
                if (i < n && (isIdent2((unsigned char)src[i]) || src[i] == '.')) { i++; continue; }
                break;
            }
            add(TK_NUM, s, i);
            continue;
        }
        // string / char literal (optional L prefix)
        if (c == '"' || c == '\'' || ((c == 'L') && i + 1 < n && (src[i + 1] == '"' || src[i + 1] == '\''))) {
            size_t s = i;
            if (c == 'L') i++;
            char q = src[i++];
            bool bad = false;
            while (i < n && src[i] != q) {
                if (src[i] == '\n') { bad = true; break; }
                if (src[i] == '\\' && i + 1 < n && src[i + 1] != '\n') i++;
                i++;
            }
            if (bad) {
                // lenient: may be inside #if 0 text; parser reports if it matters
                i = s + (c == 'L' ? 2 : 1);
                add(TK_PUNCT, i - 1, i);
                toks.back().text = std::string(1, q) + "\x02"; // marker for unterminated literal
                continue;
            }
            i++;
            add(q == '"' ? TK_STR : TK_CHAR, s, i);
            continue;
        }
        if (isIdent1((unsigned char)c)) {
            size_t s = i;
            while (i < n && isIdent2((unsigned char)src[i])) i++;
            add(TK_IDENT, s, i);
            continue;
        }
        bool matched = false;
        for (int k = 0; kPuncts[k]; k++) {
            size_t len = strlen(kPuncts[k]);
            if (src.compare(i, len, kPuncts[k]) == 0) {
                add(TK_PUNCT, i, i + len);
                i += len; matched = true; break;
            }
        }
        if (matched) continue;
        if (strchr("+-*/%&|^~!=<>?:;,.()[]{}#", c)) { add(TK_PUNCT, i, i + 1); i++; continue; }
        if ((unsigned char)c >= 0x80 || c == '@' || c == '`' || c == '\\') {
            // stray character - keep as punct so parser reports it in context
            add(TK_PUNCT, i, i + 1); i++; continue;
        }
        SrcLoc l{file, line};
        errorAt(l, "Illegal character '%c' (0x%02x)", c, (unsigned char)c);
    }
    return toks;
}

// ---------------------------------------------------------------- helpers

std::string stringifyTokens(const std::vector<Token>& toks) {
    std::string s;
    for (size_t i = 0; i < toks.size(); i++) {
        if (i > 0 && toks[i].space) s += ' ';
        s += toks[i].text;
    }
    return s;
}

static Token makeTok(TokKind k, const std::string& text, const SrcLoc& loc) {
    Token t; t.kind = k; t.text = text; t.loc = loc; return t;
}

static HideSet hsAdd(const HideSet& h, const std::string& name) {
    auto s = std::make_shared<std::set<std::string>>();
    if (h) *s = *h;
    s->insert(name);
    return s;
}
static HideSet hsIntersect(const HideSet& a, const HideSet& b) {
    if (!a || !b) return nullptr;
    auto s = std::make_shared<std::set<std::string>>();
    for (auto& x : *a) if (b->count(x)) s->insert(x);
    return s;
}
static HideSet hsUnion(const HideSet& a, const HideSet& b) {
    if (!a) return b;
    if (!b) return a;
    auto s = std::make_shared<std::set<std::string>>(*a);
    s->insert(b->begin(), b->end());
    return s;
}
static bool hsHas(const HideSet& h, const std::string& n) { return h && h->count(n); }

void Preprocessor::define(const std::string& name, const std::string& value) {
    static const std::string cmdline = "<command line>";
    Macro m;
    m.body = tokenizeBuffer(value, internStr(cmdline));
    for (auto& t : m.body) t.bol = false;
    macros[name] = m;
}

void Preprocessor::undefine(const std::string& name) { macros.erase(name); }

// Read tokens to end of current line (stops at next bol token).
std::vector<Token> Preprocessor::readLine(TokStack& in) {
    std::vector<Token> line;
    while (!in.empty() && !in.peek().bol && in.peek().kind != TK_EOF) line.push_back(in.pop());
    return line;
}

bool Preprocessor::readMacroArgs(TokStack& in, const Macro& m, const std::string& name,
                                 std::vector<std::vector<Token>>& args, Token& rparen) {
    // assumes '(' already consumed
    std::vector<Token> cur;
    int depth = 0;
    for (;;) {
        if (in.empty() || in.peek().kind == TK_EOF) {
            SrcLoc l = cur.empty() ? SrcLoc{} : cur.back().loc;
            errorAt(l, "Unterminated macro argument list for '%s'", name.c_str());
        }
        Token t = in.pop();
        if (t.is("#") && t.bol) {
            // directive inside macro args - just treat as token (rare)
        }
        if (depth == 0 && t.is(")")) { rparen = t; args.push_back(cur); break; }
        if (depth == 0 && t.is(",") && !(m.variadic && args.size() == m.params.size() - 1)) {
            args.push_back(cur); cur.clear(); continue;
        }
        if (t.is("(")) depth++;
        if (t.is(")")) depth--;
        t.bol = false;
        cur.push_back(t);
    }
    if (m.params.empty() && args.size() == 1 && args[0].empty()) args.clear();
    if (m.variadic && args.size() == m.params.size() - 1) args.push_back({});
    if (args.size() != m.params.size()) {
        errorAt(rparen.loc, args.size() < m.params.size() ? "Too few parameters in call to macro '%s'"
                                                         : "Too many parameters in call to macro '%s'", name.c_str());
    }
    return true;
}

std::vector<Token> Preprocessor::fullyExpand(const std::vector<Token>& toks) {
    TokStack st;
    Token eof; eof.kind = TK_EOF;
    st.push(eof);
    st.pushFront(toks);
    std::vector<Token> out;
    while (st.peek().kind != TK_EOF) {
        Token t = st.pop();
        if (expandMacro(st, t)) continue;
        out.push_back(t);
    }
    return out;
}

static Token pasteTokens(const Token& a, const Token& b) {
    std::string s = a.text + b.text;
    std::vector<Token> r = tokenizeBuffer(s, a.loc.file);
    if (r.size() != 1) errorAt(a.loc, "Pasting \"%s\" and \"%s\" does not give a valid token", a.text.c_str(), b.text.c_str());
    Token t = r[0];
    t.loc = a.loc; t.space = a.space; t.bol = false; t.hide = a.hide;
    return t;
}

std::vector<Token> Preprocessor::substitute(const Macro& m, const std::vector<std::vector<Token>>& args, const SrcLoc& loc) {
    auto paramIndex = [&](const Token& t) -> int {
        if (t.kind != TK_IDENT) return -1;
        for (size_t i = 0; i < m.params.size(); i++) if (m.params[i] == t.text) return (int)i;
        return -1;
    };
    std::vector<Token> out;
    const auto& body = m.body;
    for (size_t i = 0; i < body.size(); i++) {
        const Token& t = body[i];
        // # param
        if (t.is("#") && i + 1 < body.size() && paramIndex(body[i + 1]) >= 0) {
            const auto& a = args[paramIndex(body[i + 1])];
            std::string s = stringifyTokens(a), q = "\"";
            for (char c : s) { if (c == '"' || c == '\\') q += '\\'; q += c; }
            q += '"';
            Token st = makeTok(TK_STR, q, loc);
            st.space = t.space;
            out.push_back(st);
            i++;
            continue;
        }
        // ## handling
        if (t.is("##")) {
            if (out.empty() || i + 1 >= body.size()) errorAt(loc, "'##' cannot appear at either end of a macro definition");
            const Token& rhs = body[i + 1];
            int pi = paramIndex(rhs);
            if (pi >= 0) {
                const auto& a = args[pi];
                if (!a.empty()) {
                    out.back() = pasteTokens(out.back(), a[0]);
                    for (size_t k = 1; k < a.size(); k++) out.push_back(a[k]);
                }
                // GNU-style ", ## __VA_ARGS__" with empty args: drop the comma
                else if (m.variadic && pi == (int)m.params.size() - 1 && out.back().is(",")) out.pop_back();
            } else {
                out.back() = pasteTokens(out.back(), rhs);
            }
            i++;
            continue;
        }
        int pi = paramIndex(t);
        if (pi >= 0) {
            const auto& a = args[pi];
            bool nextIsPaste = i + 1 < body.size() && body[i + 1].is("##");
            if (nextIsPaste) {
                if (a.empty()) {
                    // placemarker: if next after ## is a param, its raw tokens follow
                    if (i + 2 < body.size()) {
                        int pj = paramIndex(body[i + 2]);
                        if (pj >= 0) { for (auto& x : args[pj]) out.push_back(x); }
                        else out.push_back(body[i + 2]);
                        i += 2;
                    }
                    continue;
                }
                size_t start = out.size();
                for (auto& x : a) out.push_back(x);
                if (start < out.size()) out[start].space = t.space;
                continue;
            }
            std::vector<Token> e = fullyExpand(a);
            size_t start = out.size();
            for (auto& x : e) out.push_back(x);
            if (start < out.size()) out[start].space = t.space;
            continue;
        }
        out.push_back(t);
    }
    return out;
}

bool Preprocessor::expandMacro(TokStack& in, Token& tok) {
    if (tok.kind != TK_IDENT) return false;
    if (hsHas(tok.hide, tok.text)) return false;
    auto it = macros.find(tok.text);
    if (it == macros.end()) return false;
    const Macro& m = it->second;
    if (m.builtin == 1) {
        Token t = makeTok(TK_NUM, std::to_string(tok.loc.line), tok.loc);
        t.space = tok.space; t.bol = tok.bol;
        in.push(t);
        tok.bol = false;
        // push back as non-macro token
        in.v.back().hide = hsAdd(nullptr, "__LINE__");
        return true;
    }
    if (m.builtin == 2) {
        std::string f = tok.loc.file ? *tok.loc.file : "";
        std::string q = "\"";
        for (char c : f) { if (c == '\\' || c == '"') q += '\\'; q += c; }
        q += '"';
        Token t = makeTok(TK_STR, q, tok.loc);
        t.space = tok.space; t.bol = tok.bol;
        t.hide = hsAdd(nullptr, "__FILE__");
        in.push(t);
        return true;
    }
    if (!m.funcLike) {
        HideSet hs = hsAdd(tok.hide, tok.text);
        std::vector<Token> body = substitute(m, {}, tok.loc);
        for (auto& t : body) { t.hide = hsUnion(t.hide, hs); t.loc = tok.loc; t.bol = false; }
        if (!body.empty()) { body[0].space = tok.space; body[0].bol = tok.bol; }
        else if (tok.bol && !in.empty()) { /* keep line structure */ }
        in.pushFront(body);
        return true;
    }
    // function-like: need '(' next
    if (in.empty() || !in.peek().is("(")) return false;
    in.pop();
    std::vector<std::vector<Token>> args;
    Token rparen;
    readMacroArgs(in, m, tok.text, args, rparen);
    HideSet hs = hsAdd(hsIntersect(tok.hide, rparen.hide), tok.text);
    if (!tok.hide && !rparen.hide) hs = hsAdd(nullptr, tok.text);
    std::vector<Token> body = substitute(m, args, tok.loc);
    for (auto& t : body) { t.hide = hsUnion(t.hide, hs); t.loc = tok.loc; t.bol = false; }
    if (!body.empty()) { body[0].space = tok.space; body[0].bol = tok.bol; }
    in.pushFront(body);
    return true;
}

// ---------------------------------------------------------------- #if

namespace {
struct IfEval {
    std::vector<Token> t;
    size_t p = 0;
    SrcLoc loc;
    struct V { long long v; bool u; };
    const Token* peek() { return p < t.size() ? &t[p] : nullptr; }
    bool accept(const char* s) { if (p < t.size() && t[p].kind == TK_PUNCT && t[p].text == s) { p++; return true; } return false; }
    V primary() {
        if (accept("(")) { V v = cond(); if (!accept(")")) errorAt(loc, "')' expected in #if"); return v; }
        if (accept("-")) { V v = primary(); v.v = -v.v; return v; }
        if (accept("+")) return primary();
        if (accept("!")) { V v = primary(); return {!v.v, false}; }
        if (accept("~")) { V v = primary(); v.v = ~v.v; return v; }
        const Token* k = peek();
        if (!k) errorAt(loc, "Expression syntax in #if");
        p++;
        if (k->kind == TK_NUM) {
            const char* s = k->text.c_str();
            char* end;
            unsigned long long v = strtoull(s, &end, 0);
            bool u = false;
            for (; *end; end++) if (*end == 'u' || *end == 'U') u = true;
            return {(long long)v, u};
        }
        if (k->kind == TK_CHAR) {
            const char* s = k->text.c_str();
            if (*s == 'L') s++;
            s++;
            long long v;
            if (*s == '\\') {
                s++;
                switch (*s) {
                case 'n': v = 10; break; case 't': v = 9; break; case 'r': v = 13; break;
                case '0': case '1': case '2': case '3': case '4': case '5': case '6': case '7': v = strtol(s, nullptr, 8); break;
                case 'x': v = strtol(s + 1, nullptr, 16); break;
                case 'a': v = 7; break; case 'b': v = 8; break; case 'f': v = 12; break; case 'v': v = 11; break;
                default: v = (unsigned char)*s;
                }
            } else v = (signed char)*s;
            return {v, false};
        }
        if (k->kind == TK_IDENT) return {0, false};
        errorAt(loc, "Expression syntax in #if");
    }
    V binop(int prec);
    V cond() {
        V c = binop(0);
        if (accept("?")) {
            V a = cond();
            if (!accept(":")) errorAt(loc, "':' expected in #if");
            V b = cond();
            return c.v ? a : b;
        }
        return c;
    }
};
int precOf(const std::string& s) {
    static const std::map<std::string, int> m = {
        {"||", 1}, {"&&", 2}, {"|", 3}, {"^", 4}, {"&", 5}, {"==", 6}, {"!=", 6},
        {"<", 7}, {">", 7}, {"<=", 7}, {">=", 7}, {"<<", 8}, {">>", 8}, {"+", 9}, {"-", 9},
        {"*", 10}, {"/", 10}, {"%", 10}};
    auto it = m.find(s);
    return it == m.end() ? -1 : it->second;
}
IfEval::V IfEval::binop(int minPrec) {
    V l = primary();
    for (;;) {
        const Token* k = peek();
        if (!k || k->kind != TK_PUNCT) return l;
        int pr = precOf(k->text);
        if (pr < 0 || pr <= minPrec - 1 || pr < minPrec) return l;
        std::string op = k->text;
        p++;
        V r = binop(pr + 1);
        bool u = l.u || r.u;
        unsigned long long a = l.v, b = r.v;
        long long v = 0;
        if (op == "||") { v = l.v || r.v; u = false; }
        else if (op == "&&") { v = l.v && r.v; u = false; }
        else if (op == "|") v = l.v | r.v;
        else if (op == "^") v = l.v ^ r.v;
        else if (op == "&") v = l.v & r.v;
        else if (op == "==") { v = l.v == r.v; u = false; }
        else if (op == "!=") { v = l.v != r.v; u = false; }
        else if (op == "<") { v = u ? a < b : l.v < r.v; u = false; }
        else if (op == ">") { v = u ? a > b : l.v > r.v; u = false; }
        else if (op == "<=") { v = u ? a <= b : l.v <= r.v; u = false; }
        else if (op == ">=") { v = u ? a >= b : l.v >= r.v; u = false; }
        else if (op == "<<") v = l.v << r.v;
        else if (op == ">>") v = u ? (long long)(a >> b) : l.v >> r.v;
        else if (op == "+") v = l.v + r.v;
        else if (op == "-") v = l.v - r.v;
        else if (op == "*") v = l.v * r.v;
        else if (op == "/" || op == "%") {
            if (r.v == 0) errorAt(loc, "Division by zero in #if");
            if (op == "/") v = u ? (long long)(a / b) : l.v / r.v;
            else v = u ? (long long)(a % b) : l.v % r.v;
        }
        l = {v, u};
    }
}
} // namespace

long long Preprocessor::evalIf(std::vector<Token> line, const SrcLoc& loc) {
    // replace defined X / defined(X)
    std::vector<Token> pre;
    for (size_t i = 0; i < line.size(); i++) {
        if (line[i].kind == TK_IDENT && line[i].text == "defined") {
            bool paren = false;
            size_t j = i + 1;
            if (j < line.size() && line[j].is("(")) { paren = true; j++; }
            if (j >= line.size() || line[j].kind != TK_IDENT) errorAt(loc, "Bad 'defined' syntax in #if");
            bool d = macros.count(line[j].text) > 0;
            if (paren) { j++; if (j >= line.size() || !line[j].is(")")) errorAt(loc, "')' expected"); }
            pre.push_back(makeTok(TK_NUM, d ? "1" : "0", loc));
            i = j;
            continue;
        }
        pre.push_back(line[i]);
    }
    std::vector<Token> ex = fullyExpand(pre);
    IfEval e;
    e.t = ex; e.loc = loc;
    if (ex.empty()) errorAt(loc, "#if expression expected");
    long long v = e.cond().v;
    if (e.p != e.t.size()) errorAt(loc, "Expression syntax in #if");
    return v;
}

// ---------------------------------------------------------------- directives

void Preprocessor::pushFile(TokStack& in, const std::string& path) {
    std::string src;
    if (!readFile(path, src)) fatal("Unable to open input file '%s'", path.c_str());
    dependencies.push_back(path);
    std::vector<Token> toks = tokenizeBuffer(src, internStr(path));
    if (!toks.empty()) toks[0].bol = true;
    in.pushFront(toks);
}

void Preprocessor::includeFile(TokStack& in, std::vector<Token> line, const Token& at) {
    if (line.empty()) errorAt(at.loc, "Bad file name format in include directive");
    std::string name;
    bool sys = false;
    if (line[0].kind == TK_STR) {
        name = line[0].text.substr(1, line[0].text.size() - 2);
    } else if (line[0].is("<")) {
        for (size_t i = 1; i < line.size() && !line[i].is(">"); i++) {
            if (i > 1 && line[i].space) name += ' ';
            name += line[i].text;
        }
        sys = true;
    } else {
        std::vector<Token> e = fullyExpand(line);
        if (e.empty()) errorAt(at.loc, "Bad file name format in include directive");
        includeFile(in, e, at);
        return;
    }
    for (auto& c : name) if (c == '\\') c = '/';
    std::string found;
    bool ok = false;
    if (!name.empty() && (name[0] == '/' || (name.size() > 1 && name[1] == ':'))) {
        std::string n = name;
        if (n.size() > 1 && n[1] == ':') n = n.substr(2);
        ok = findFileCI(n, found);
    }
    if (!ok && !sys) {
        std::string dir = at.loc.file ? dirName(*at.loc.file) : ".";
        ok = findFileCI(dir + "/" + name, found);
    }
    if (!ok) for (auto& d : userIncludeDirs) if ((ok = findFileCI(d + "/" + name, found))) break;
    if (!ok) for (auto& d : sysIncludeDirs) if ((ok = findFileCI(d + "/" + name, found))) break;
    if (!ok) errorAt(at.loc, "Unable to open include file '%s'", name.c_str());
    if (onceFiles.count(found)) return;
    if (++includeDepth > 64) errorAt(at.loc, "Include files nested too deep");
    // marker token to track depth
    Token endMark; endMark.kind = TK_PUNCT; endMark.text = "\x01INCEND"; endMark.bol = true; endMark.loc = at.loc;
    in.push(endMark);
    pushFile(in, found);
}

void Preprocessor::directive(TokStack& in, const Token& hash, std::vector<Token>& out) {
    (void)out;
    if (in.empty() || in.peek().bol || in.peek().kind == TK_EOF) return; // null directive
    Token d = in.pop();
    std::string name = d.text;
    // conditionals are processed even in inactive regions
    if (name == "if" || name == "ifdef" || name == "ifndef") {
        std::vector<Token> line = readLine(in);
        bool parent = currentActive();
        bool v = false;
        if (parent) {
            if (name == "if") v = evalIf(line, d.loc) != 0;
            else {
                if (line.empty() || line[0].kind != TK_IDENT) errorAt(d.loc, "Macro name expected");
                v = macros.count(line[0].text) > 0;
                if (name == "ifndef") v = !v;
            }
        }
        conds.push_back({parent && v, v, false, parent});
        return;
    }
    if (name == "elif") {
        std::vector<Token> line = readLine(in);
        if (conds.empty()) errorAt(d.loc, "Misplaced elif directive");
        CondState& c = conds.back();
        if (c.inElse) errorAt(d.loc, "Misplaced elif directive");
        if (c.anyTaken || !c.parentActive) { c.active = false; return; }
        bool v = evalIf(line, d.loc) != 0;
        c.active = v; c.anyTaken = v;
        return;
    }
    if (name == "else") {
        readLine(in);
        if (conds.empty()) errorAt(d.loc, "Misplaced else directive");
        CondState& c = conds.back();
        if (c.inElse) errorAt(d.loc, "Misplaced else directive");
        c.inElse = true;
        c.active = c.parentActive && !c.anyTaken;
        c.anyTaken = true;
        return;
    }
    if (name == "endif") {
        readLine(in);
        if (conds.empty()) errorAt(d.loc, "Misplaced endif directive");
        conds.pop_back();
        return;
    }
    if (!currentActive()) { readLine(in); return; }

    if (name == "define") {
        if (in.empty() || in.peek().bol || in.peek().kind != TK_IDENT) errorAt(d.loc, "Macro name expected");
        Token nm = in.pop();
        Macro m;
        if (!in.empty() && !in.peek().bol && in.peek().is("(") && !in.peek().space) {
            in.pop();
            m.funcLike = true;
            for (;;) {
                if (in.empty() || in.peek().bol) errorAt(d.loc, "Bad macro parameter list");
                Token p = in.pop();
                if (p.is(")") && m.params.empty()) break;
                if (p.is("...")) { m.variadic = true; m.params.push_back("__VA_ARGS__"); p = in.pop(); if (!p.is(")")) errorAt(d.loc, "')' expected"); break; }
                if (p.kind != TK_IDENT) errorAt(p.loc, "Identifier expected in macro parameter list");
                m.params.push_back(p.text);
                Token q = in.pop();
                if (q.is(")")) break;
                if (q.is("...")) { m.variadic = true; if (!in.pop().is(")")) errorAt(d.loc, "')' expected"); break; }
                if (!q.is(",")) errorAt(q.loc, "',' expected in macro parameter list");
            }
        }
        m.body = readLine(in);
        if (!m.body.empty()) m.body[0].space = false;
        macros[nm.text] = m;
        return;
    }
    if (name == "undef") {
        std::vector<Token> line = readLine(in);
        if (line.empty() || line[0].kind != TK_IDENT) errorAt(d.loc, "Macro name expected");
        macros.erase(line[0].text);
        return;
    }
    if (name == "include") { includeFile(in, readLine(in), d); return; }
    if (name == "error") {
        std::vector<Token> line = readLine(in);
        errorAt(d.loc, "Error directive: %s", stringifyTokens(line).c_str());
    }
    if (name == "warning") {
        std::vector<Token> line = readLine(in);
        warnAt(d.loc, "%s", stringifyTokens(line).c_str());
        return;
    }
    if (name == "pragma") {
        std::vector<Token> line = readLine(in);
        if (!line.empty() && line[0].text == "once" && d.loc.file) onceFiles.insert(*d.loc.file);
        // #pragma pack(...) and #pragma option -a / -a- / -aN reach the parser as __pragma_pack(...)
        auto emitPack = [&](std::vector<Token> args) {
            Token t = d; t.kind = TK_IDENT; t.text = "__pragma_pack"; t.bol = false; t.hide = nullptr;
            out.push_back(t);
            Token lp = t; lp.kind = TK_PUNCT; lp.text = "("; out.push_back(lp);
            for (auto& a : args) { a.bol = false; out.push_back(a); }
            Token rp = lp; rp.text = ")"; out.push_back(rp);
        };
        if (!line.empty() && line[0].text == "pack") {
            std::vector<Token> args;
            size_t i = 1;
            if (i < line.size() && line[i].is("(")) i++;
            for (; i < line.size() && !line[i].is(")"); i++) args.push_back(line[i]);
            emitPack(fullyExpand(args));
        }
        if (line.size() >= 3 && line[0].text == "option") {
            for (size_t i = 1; i + 1 < line.size(); i++) {
                if (line[i].is("-") && line[i + 1].kind == TK_IDENT && line[i + 1].text[0] == 'a') {
                    std::string o = line[i + 1].text;
                    bool minus = i + 2 < line.size() && line[i + 2].is("-") && !line[i + 2].space;
                    Token n = line[i + 1]; n.kind = TK_NUM;
                    if (minus) n.text = "1";
                    else if (o.size() > 1) n.text = o.substr(1);
                    else n.text = "2";
                    if (i + 2 < line.size() && line[i + 2].kind == TK_NUM && !line[i + 2].space) n.text = line[i + 2].text;
                    emitPack({n});
                }
            }
        }
        // #pragma startup f [prio] / #pragma exit f [prio] -> __pragma_startup(f, prio) for the parser
        if (line.size() >= 2 && (line[0].text == "startup" || line[0].text == "exit") && line[1].kind == TK_IDENT) {
            Token t = d; t.kind = TK_IDENT; t.text = line[0].text == "startup" ? "__pragma_startup" : "__pragma_exit"; t.bol = false; t.hide = nullptr;
            out.push_back(t);
            Token lp = t; lp.kind = TK_PUNCT; lp.text = "("; out.push_back(lp);
            Token f = line[1]; f.bol = false; out.push_back(f);
            Token cm = lp; cm.text = ","; out.push_back(cm);
            Token pr = line[1]; pr.kind = TK_NUM; pr.text = line.size() >= 3 && line[2].kind == TK_NUM ? line[2].text : "100"; pr.bol = false;
            out.push_back(pr);
            Token rp = lp; rp.text = ")"; out.push_back(rp);
        }
        return; // #pragma inline/warn/argsused etc. are accepted
    }
    if (name == "line" || name == "ident" || name == "sccs") { readLine(in); return; }
    if (d.kind == TK_NUM) { readLine(in); return; } // # 123 "file"
    errorAt(d.loc, "Illegal preprocessor directive '%s'", name.c_str());
    (void)hash;
}

std::vector<Token> Preprocessor::run(const std::string& path) {
    // builtin macros
    Macro ml; ml.builtin = 1; macros["__LINE__"] = ml;
    Macro mf; mf.builtin = 2; macros["__FILE__"] = mf;
    time_t now = time(nullptr);
    struct tm* tmv = localtime(&now);
    char buf[64];
    strftime(buf, sizeof buf, "\"%b %d %Y\"", tmv);
    if (buf[5] == '0') buf[5] = ' ';
    define("__DATE__", buf);
    strftime(buf, sizeof buf, "\"%H:%M:%S\"", tmv);
    define("__TIME__", buf);

    TokStack in;
    Token eof; eof.kind = TK_EOF;
    in.push(eof);
    pushFile(in, path);
    std::vector<Token> out;
    for (;;) {
        Token t = in.pop();
        if (t.kind == TK_EOF) break;
        if (t.kind == TK_PUNCT && t.text == "\x01INCEND") { includeDepth--; continue; }
        if (t.bol && t.is("#") && !t.hide) { directive(in, t, out); continue; }
        if (!currentActive()) continue;
        if (expandMacro(in, t)) continue;
        out.push_back(std::move(t));
    }
    if (!conds.empty()) {
        SrcLoc l; l.file = internStr(path); l.line = 0;
        errorAt(l, "Unexpected end of file in conditional");
    }
    Token e; e.kind = TK_EOF;
    e.loc = out.empty() ? SrcLoc{internStr(path), 1} : out.back().loc;
    out.push_back(e);
    return out;
}
