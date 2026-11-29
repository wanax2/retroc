// tasm.cpp - built-in TASM/MASM compatible assembler: passes, source reading, lexer, symbols, statements
//
// The assembler runs the whole source repeatedly.  Each pass uses the label values found by the
// previous one for forward references; it stops when a pass changes no symbol and no statement size.
// Statements never shrink between passes (a shorter encoding is padded with NOPs), so this ends.
// Errors are only reported from the last pass.
#include "tasm_int.h"
#include <cmath>
#include <ctime>

namespace tasm {

std::string upper(std::string s) { for (auto& c : s) c = (char)toupper((unsigned char)c); return s; }

int reg16Num(const std::string& u) {
    static const char* n[] = {"AX", "CX", "DX", "BX", "SP", "BP", "SI", "DI"};
    for (int i = 0; i < 8; i++) if (u == n[i]) return i;
    return -1;
}
int reg8Num(const std::string& u) {
    static const char* n[] = {"AL", "CL", "DL", "BL", "AH", "CH", "DH", "BH"};
    for (int i = 0; i < 8; i++) if (u == n[i]) return i;
    return -1;
}
int sregNum(const std::string& u) {
    static const char* n[] = {"ES", "CS", "SS", "DS"};
    for (int i = 0; i < 4; i++) if (u == n[i]) return i;
    return -1;
}
static int reg32Num(const std::string& u) {
    static const char* n[] = {"EAX", "ECX", "EDX", "EBX", "ESP", "EBP", "ESI", "EDI", "FS", "GS"};
    for (int i = 0; i < 10; i++) if (u == n[i]) return i;
    return -1;
}

bool Assembler::isRegName(const std::string& u, int* kind, int* num) {
    int r;
    if ((r = reg16Num(u)) >= 0) { *kind = 2; *num = r; return true; }
    if ((r = reg8Num(u)) >= 0) { *kind = 1; *num = r; return true; }
    if ((r = sregNum(u)) >= 0) { *kind = 3; *num = r; return true; }
    if (u == "ST") { *kind = 4; *num = 0; return true; }
    if ((r = reg32Num(u)) >= 0) { *kind = 5; *num = r; return true; }
    return false;
}

long double parseReal(const std::string& s) {
    std::string t = s;
    if (!t.empty() && (t.back() == 'r' || t.back() == 'R')) {
        // hexadecimal encoding of a real: 3F800000r
        unsigned long long bits = strtoull(t.substr(0, t.size() - 1).c_str(), nullptr, 16);
        if (t.size() - 1 <= 9) { uint32_t b = (uint32_t)bits; float f; memcpy(&f, &b, 4); return f; }
        double d; memcpy(&d, &bits, 8); return d;
    }
    return strtold(t.c_str(), nullptr);
}

void real10(long double v, uint8_t* out) {
    memset(out, 0, 10);
#if defined(__x86_64__) || defined(__i386__)
    if (sizeof(long double) >= 10) { memcpy(out, &v, 10); return; }
#endif
    // portable conversion from double
    double d = (double)v;
    if (d == 0) { if (std::signbit(d)) out[9] = 0x80; return; }
    int sign = d < 0; if (sign) d = -d;
    int e; double m = frexp(d, &e);            // d = m * 2^e, 0.5 <= m < 1
    unsigned long long mant = (unsigned long long)ldexp(m, 64);
    int exp = e - 1 + 16383;
    for (int i = 0; i < 8; i++) out[i] = (uint8_t)(mant >> (8 * i));
    out[8] = (uint8_t)exp; out[9] = (uint8_t)((exp >> 8) | (sign << 7));
}

// ------------------------------------------------------------------ diagnostics
void Assembler::dbgChange(const char* why, const std::string& what) {
    static bool on = getenv("RCC_ASMDEBUG") != nullptr;
    if (on && pass > 2) fprintf(stderr, "pass %d: %s: %s (line %d)\n", pass, why, what.c_str(), curLine);
}

void Assembler::error(const std::string& m) {
    std::string f = curFile ? *curFile : mainFile;
    std::string s = strfmt("Error %s %d: %s", f.c_str(), curLine, m.c_str());
    if (std::find(errors.begin(), errors.end(), s) == errors.end()) errors.push_back(s);
}
void Assembler::warn(const std::string& m) {
    std::string f = curFile ? *curFile : mainFile;
    warnings.push_back(strfmt("Warning %s %d: %s", f.c_str(), curLine, m.c_str()));
}
void Assembler::fail(const std::string& m) { error(m); throw StmtAbort(); }

// ------------------------------------------------------------------ lexer

static const char* kDotDirectives[] = {
    ".MODEL", ".CODE", ".DATA", ".DATA?", ".CONST", ".STACK", ".FARDATA", ".FARDATA?", ".STARTUP", ".EXIT",
    ".8086", ".8087", ".186", ".286", ".286C", ".286P", ".287", ".386", ".386P", ".387", ".486", ".486P", ".NO87",
    ".RADIX", ".LIST", ".XLIST", ".NOLIST", ".LALL", ".SALL", ".XALL", ".LISTALL", ".LISTIF", ".NOLISTIF",
    ".LISTMACRO", ".LISTMACROALL", ".NOLISTMACRO", ".CREF", ".XCREF", ".NOCREF", ".LFCOND", ".SFCOND", ".TFCOND",
    ".ALPHA", ".SEQ", ".DOSSEG", ".ERR", ".ERR1", ".ERR2", ".ERRE", ".ERRNZ", ".ERRB", ".ERRNB", ".ERRDEF",
    ".ERRNDEF", ".ERRIDN", ".ERRIDNI", ".ERRDIF", ".ERRDIFI", ".MSFLOAT", ".TYPE", ".PAGE", ".TITLE", nullptr};

std::vector<Tok> Assembler::lex(const std::string& line) {
    std::vector<Tok> out;
    size_t i = 0, n = line.size();
    while (i < n) {
        char c = line[i];
        if (isspace((unsigned char)c) || (c >= 0 && c < 32)) { i++; continue; }   // NUL padding of old files too
        if (c == ';') break;
        Tok t; t.pos = i;
        if (c == '.' && i + 1 < n && isalnum((unsigned char)line[i + 1]) &&
            (out.empty() || (out.size() <= 2 && (out.back().s == ":" || out.back().t == 'i')))) {
            size_t j = i + 1;
            while (j < n && idChar(line[j])) j++;
            std::string w = upper(line.substr(i, j - i));
            if ((w == ".DATA" || w == ".FARDATA") && j < n && line[j] == '?') { w += "?"; j++; }
            bool known = false;
            for (int k = 0; kDotDirectives[k]; k++) if (w == kDotDirectives[k]) known = true;
            if (known) { t.t = 'i'; t.s = line.substr(i, j - i); t.u = w; t.end = j; out.push_back(t); i = j; continue; }
        }
        if (c == '%' && out.empty() && i + 1 < n && isalpha((unsigned char)line[i + 1])) {
            size_t j = i + 1;
            while (j < n && idChar(line[j])) j++;
            t.t = 'i'; t.s = line.substr(i, j - i); t.u = upper(t.s); t.end = j;
            out.push_back(t); i = j; continue;
        }
        if (c == '%' && out.empty()) { i++; continue; }      // "% line": expansion operator (text macros are always expanded)
        if (idStart(c)) {
            size_t j = i;
            while (j < n && idChar(line[j])) j++;
            t.t = 'i'; t.s = line.substr(i, j - i); t.u = upper(t.s); t.end = j;
            out.push_back(t); i = j; continue;
        }
        if (isdigit((unsigned char)c)) {
            size_t j = i;
            while (j < n && isalnum((unsigned char)line[j])) j++;
            bool real = false;
            if (j < n && line[j] == '.' && (j + 1 >= n || !isalpha((unsigned char)line[j + 1]) || toupper(line[j + 1]) == 'E')) {
                // real number: digits '.' digits [E[+-]digits]
                real = true;
                j++;
                while (j < n && isdigit((unsigned char)line[j])) j++;
                if (j < n && toupper(line[j]) == 'E') {
                    j++;
                    if (j < n && (line[j] == '+' || line[j] == '-')) j++;
                    while (j < n && isdigit((unsigned char)line[j])) j++;
                }
            }
            t.s = line.substr(i, j - i); t.end = j;
            if (real) { t.t = 'f'; out.push_back(t); i = j; continue; }
            std::string u = upper(t.s);
            t.t = 'n';
            char last = u.back();
            int base = radix;
            std::string digits = u;
            if (last == 'H') { base = 16; digits.pop_back(); }
            else if (last == 'O' || last == 'Q') { base = 8; digits.pop_back(); }
            else if (last == 'T') { base = 10; digits.pop_back(); }
            else if (last == 'Y') { base = 2; digits.pop_back(); }
            else if (last == 'R' && u.size() > 1) { t.t = 'f'; out.push_back(t); i = j; continue; }
            else if (radix <= 10 && last == 'B' && u.find_first_not_of("01B") == std::string::npos && u.size() > 1) { base = 2; digits.pop_back(); }
            else if (radix <= 10 && last == 'D' && u.size() > 1) { base = 10; digits.pop_back(); }
            unsigned long long v = 0;
            bool bad = digits.empty();
            for (char d : digits) {
                int dv = isdigit((unsigned char)d) ? d - '0' : (d >= 'A' && d <= 'Z') ? d - 'A' + 10 : 99;
                if (dv >= base) { bad = true; break; }
                v = v * base + dv;
            }
            if (bad) error("Illegal number: " + t.s);
            t.v = (long long)v;
            out.push_back(t); i = j; continue;
        }
        if (c == '\'' || c == '"') {
            size_t j = i + 1;
            std::string body;
            bool closed = false;
            while (j < n) {
                if (line[j] == c) {
                    if (j + 1 < n && line[j + 1] == c) { body += c; j += 2; continue; }
                    closed = true; j++; break;
                }
                body += line[j++];
            }
            if (!closed) error("Unterminated string");
            t.t = 's'; t.s = body; t.end = j;
            out.push_back(t); i = j; continue;
        }
        t.t = 'o';
        if (c == ':' && i + 1 < n && line[i + 1] == ':') { t.s = "::"; t.end = i + 2; out.push_back(t); i += 2; continue; }
        t.s = std::string(1, c); t.u = t.s; t.end = i + 1;
        out.push_back(t); i++;
    }
    Tok e; e.t = 'e'; e.pos = e.end = n;
    out.push_back(e);
    return out;
}

// ------------------------------------------------------------------ symbols
std::string Assembler::keyOf(const std::string& u) {
    if (u.size() > 2 && u[0] == '@' && u[1] == '@') return u + "#" + std::to_string(scopeId);
    return u;
}

Sym* Assembler::findSym(const std::string& name) {
    std::string u = opt.caseSensitive ? name : upper(name);
    if (!procs.empty()) {
        auto it = syms.find(u + "#P" + std::to_string(procs.back().scopeId));
        if (it != syms.end() && it->second->pass >= pass - 1 && it->second->kind != Sym::UNDEF) return it->second;
    }
    auto it = syms.find(keyOf(u));
    return it == syms.end() ? nullptr : it->second;
}

Sym* Assembler::lookup(const std::string& name, bool create) {
    Sym* s = findSym(name);
    if (s || !create) return s;
    std::string u = opt.caseSensitive ? name : upper(name);
    symStore.emplace_back(new Sym());
    s = symStore.back().get();
    s->name = name;
    syms[keyOf(u)] = s;
    return s;
}

// Define (or redefine in a later pass) a symbol of the given kind.
Sym* Assembler::defineSym(const std::string& name, Sym::Kind k, bool redef) {
    std::string u = opt.caseSensitive ? name : upper(name);
    std::string key = keyOf(u);
    Sym* s;
    auto it = syms.find(key);
    if (it == syms.end()) {
        symStore.emplace_back(new Sym());
        s = symStore.back().get();
        s->name = name;
        syms[key] = s;
    } else s = it->second;
    if (s->pass == pass && !(redef && s->redef) && !(s->kind == Sym::EXTERN && k == Sym::LABEL)) {
        // MASM 6: code labels are local to their procedure; a name used again in another procedure
        // gets a procedure-scoped symbol
        if (!procs.empty() && k == Sym::LABEL && s->kind == Sym::LABEL) {
            std::string pk = u + "#P" + std::to_string(procs.back().scopeId);
            auto pit = syms.find(pk);
            if (pit == syms.end()) {
                symStore.emplace_back(new Sym());
                Sym* p = symStore.back().get();
                p->name = name;
                syms[pk] = p;
                pit = syms.find(pk);
            }
            if (pit->second->pass != pass) { s = pit->second; goto ok; }
        }
        error("Symbol already defined: " + name);
        throw StmtAbort();
    }
ok:
    if (s->kind == Sym::EXTERN && k == Sym::LABEL && s->pass == pass) {
        // EXTRN followed by a definition in this module (GLOBAL style) - becomes public
        s->isPublic = true;
    }
    if (s->pass != pass) {
        s->lastValue = s->value; s->lastSeg = s->seg; s->lastKind = s->kind; s->lastType = s->type;
        s->prevPass = s->pass;
    }
    s->pass = pass;
    s->kind = k;
    s->redef = redef;
    return s;
}

long long Assembler::labelValue(const Sym* s) const {
    if (!s) return 0;
    if (s->kind == Sym::LABEL) return s->value;
    return 0;
}

int Assembler::symSeg(const Sym* s) const {
    if (!s) return -1;
    if (s->kind == Sym::LABEL) return s->seg;
    if (s->kind == Sym::SEG) return s->idx;
    return -1;
}

std::string Assembler::linkNameFor(const std::string& name, int lng) {
    switch (lng) {
    case 1: case 6: return "_" + name;        // C, STDCALL
    case 2: case 3: case 4: return upper(name); // PASCAL BASIC FORTRAN
    default: return name;
    }
}

void Assembler::defineLabel(const std::string& name, int type, bool code, int structIdx, int length, int sizeAll, bool global) {
    needSeg();
    Sym* s = defineSym(name, Sym::LABEL);
    long long v = segs[curSeg].lc;
    int sg = curSeg;
    if (s->prevPass == pass - 1 && (s->lastValue != v || s->lastSeg != sg || s->lastType != type)) { changed = true; dbgChange("label moved", name); }
    if (s->prevPass != pass - 1 && pass > 1) { changed = true; dbgChange("label new", name); }
    s->value = v; s->seg = sg; s->type = type; s->isCode = code; s->structIdx = structIdx;
    s->length = length; s->sizeAll = sizeAll;
    (void)global;
    // a non-local label starts a new scope for @@ labels
    if (!(name.size() > 2 && name[0] == '@' && name[1] == '@')) scopeId++;
}

// ------------------------------------------------------------------ source reading
static void splitLines(const std::string& text, std::vector<std::string>& out) {
    std::string cur;
    for (size_t i = 0; i < text.size(); i++) {
        char c = text[i];
        if (c == '\r') {
            if (i + 1 < text.size() && text[i + 1] == '\n') continue;
            out.push_back(cur); cur.clear(); continue;       // a lone CR also ends a line
        }
        if (c == '\n') { out.push_back(cur); cur.clear(); continue; }
        if (c == 0x1A) break;      // DOS end of file
        cur += c;
    }
    if (!cur.empty()) out.push_back(cur);
}

void Assembler::includeFile(const std::string& name) {
    std::string n = name;
    while (!n.empty() && isspace((unsigned char)n.back())) n.pop_back();
    if (n.size() >= 2 && (n[0] == '<' || n[0] == '"' || n[0] == '\'')) n = n.substr(1, n.size() - 2);
    std::vector<std::string> cands;
    std::string here = curFile ? dirName(*curFile) : dirName(mainFile);
    if (!n.empty() && (n[0] == '/' || n[0] == '\\' || (n.size() > 1 && n[1] == ':'))) cands.push_back(n);
    else {
        cands.push_back(here + "/" + n);
        cands.push_back(n);
        for (auto& d : opt.includeDirs) cands.push_back(d + "/" + n);
    }
    std::string found;
    for (auto& c : cands) {
        std::string cc = c;
        for (auto& ch : cc) if (ch == '\\') ch = '/';
        if (fileExists(cc)) { found = cc; break; }
        std::string f2;
        if (findFileCI(cc, f2)) { found = f2; break; }
    }
    if (found.empty()) fail("Can't locate file: " + n);
    if (sources.size() > 40) fail("Include files nested too deeply");
    auto it = fileCache.find(found);
    if (it == fileCache.end()) {
        std::string text;
        if (!readFile(found, text)) fail("Can't read file: " + found);
        std::vector<std::string> lines;
        splitLines(text, lines);
        it = fileCache.emplace(found, lines).first;
    }
    Source s;
    s.kind = Source::FILE;
    s.fileLines = &it->second;
    s.file = internStr(found);
    sources.push_back(s);
}

bool Assembler::nextLine(Line& out) {
    while (!sources.empty()) {
        Source& s = sources.back();
        const std::vector<std::string>& L = s.kind == Source::FILE ? *s.fileLines : s.lines;
        if (s.exitm || s.idx >= L.size()) {
            if (s.kind == Source::WHILE && !s.exitm) {
                // re-test the condition
                const std::string* f = curFile; int ln = curLine;
                Val v = evalString(s.whileCond);
                curFile = f; curLine = ln;
                if (v.n != 0 && ++s.whileCount < 65536) { s.idx = 0; continue; }
            }
            sources.pop_back();
            continue;
        }
        std::string text = L[s.idx++];
        if (s.kind == Source::FILE) {
            curFile = s.file;
            curLine = (int)s.idx;
            // line continuation: a backslash at the end of the line
            while (!text.empty() && text.back() == '\\' && s.idx < L.size()) {
                size_t sc = text.find(';');
                if (sc != std::string::npos) break;
                text.pop_back();
                text += " " + L[s.idx++];
            }
        }
        out.text = text;
        out.file = curFile;
        out.line = curLine;
        return true;
    }
    return false;
}

// ------------------------------------------------------------------ text macros
std::string Assembler::expandText(const std::string& line, int depth) {
    if (depth > 20) return line;
    std::string out;
    bool any = false;
    size_t i = 0, n = line.size();
    // leave the name being defined by EQU / TEXTEQU / = / CATSTR alone
    size_t skipEnd = 0;
    {
        size_t a = 0;
        while (a < n && isspace((unsigned char)line[a])) a++;
        size_t b = a;
        while (b < n && idChar(line[b])) b++;
        size_t c2 = b;
        while (c2 < n && isspace((unsigned char)line[c2])) c2++;
        size_t d = c2;
        while (d < n && (idChar(line[d]) || line[d] == '=')) { if (line[d] == '=' ) { d++; break; } d++; }
        std::string w = upper(line.substr(c2, d - c2));
        if (b > a && (w == "EQU" || w == "TEXTEQU" || w == "=" || w == "CATSTR" || w == "SUBSTR" || w == "SIZESTR" ||
                      w == "INSTR" || w == "MACRO" || w == "STRUC" || w == "STRUCT" || w == "ENDS" || w == "PROC" ||
                      w == "ENDP" || w == "LABEL" || w == "SEGMENT" || w == "RECORD" || w == "UNION" || w == "GROUP"))
            skipEnd = b;
        std::string first = upper(line.substr(a, b - a));
        if (first == "IFDEF" || first == "IFNDEF" || first == "PURGE" || first == ".ERRDEF" || first == ".ERRNDEF" ||
            first == "ELSEIFDEF" || first == "ELSEIFNDEF" || first == "ERRIFDEF" || first == "ERRIFNDEF" ||
            first == "%OUT" || first == "COMMENT")
            return line;
    }
    while (i < n) {
        char c = line[i];
        if (c == ';') { out += line.substr(i); break; }
        if (c == '\'' || c == '"') {
            size_t j = i + 1;
            while (j < n && line[j] != c) j++;
            out += line.substr(i, j + 1 - i);
            i = j + 1;
            continue;
        }
        if (idStart(c) && (i == 0 || !idChar(line[i - 1]))) {
            size_t j = i;
            while (j < n && idChar(line[j])) j++;
            std::string w = line.substr(i, j - i);
            if (i >= skipEnd) {
                Sym* s = findSym(w);
                if (s && s->kind == Sym::TEXT && s->pass == pass) {
                    out += s->text;
                    any = true;
                    i = j;
                    continue;
                }
            }
            out += w;
            i = j;
            continue;
        }
        if (isdigit((unsigned char)c)) {      // don't expand inside numbers like 0FFh
            size_t j = i;
            while (j < n && isalnum((unsigned char)line[j])) j++;
            out += line.substr(i, j - i);
            i = j;
            continue;
        }
        out += c;
        i++;
    }
    return any ? expandText(out, depth + 1) : out;
}

// ------------------------------------------------------------------ emission
void Assembler::needSeg() {
    if (curSeg < 0) fail("Code or data emission to undeclared segment");
}

void Assembler::beginStmt() {
    needSeg();
    ib.clear();
    ir.clear();
    stmtStart = segs[curSeg].lc;
}

void Assembler::emitReloc(RelKind k, const Val& v) {
    PR p; p.off = (int)ib.size(); p.kind = k; p.v = v;
    ir.push_back(p);
}

void Assembler::emitImm(const Val& v, int size) {
    if (v.rel != Val::NONE && v.sym) {
        if (v.rel == Val::SEGV) {
            if (size != 2) error("Segment value must be a word");
            emitReloc(R_SEG16, v); emitW(0);
            for (int k = 2; k < size; k++) emitB(0);
            return;
        }
        if (size == 1) { emitReloc(R_LO8, v); emitB(0); return; }
        if (size == 4) {
            // far pointer: offset and segment
            emitReloc(R_ABS16, v); emitW(0);
            Val s = v; s.rel = Val::SEGV; s.n = 0;
            emitReloc(R_SEG16, s); emitW(0);
            return;
        }
        emitReloc(R_ABS16, v); emitW(0);
        for (int k = 2; k < size; k++) emitB(0);
        return;
    }
    long long x = v.n;
    if (size == 1 && (x < -256 || x > 255)) error("Value out of range");
    if (size == 2 && (x < -65536 || x > 65535)) error("Value out of range");
    for (int k = 0; k < size; k++) emitB((int)(x >> (8 * k)) & 0xFF);
}

void Assembler::endStmt(bool pad) {
    Segment& sg = segs[curSeg];
    int ms = minSize();
    if (pad && (int)ib.size() < ms) {
        while ((int)ib.size() < ms) ib.push_back(0x90);
    }
    if (ib.size() > 0 || ms > 0) {
        stmtSizeCur[stmtIdx] = (int)ib.size();
        if (ms != (int)ib.size()) { changed = true; dbgChange("size", curLineText); }
        stmtIdx++;
    }
    int at = sg.lc;
    if (sg.isAt) {
        if (!ib.empty()) error("Can't emit code or data in an AT segment");
        sg.lc += (int)ib.size();
        if (sg.lc > sg.size) sg.size = sg.lc;
        return;
    }
    for (size_t k = 0; k < ib.size(); k++) sg.put(at + (int)k, ib[k]);
    for (auto& p : ir) {
        const Val& v = p.v;
        Sym* s = v.sym;
        int off = at + p.off;
        auto putConst = [&](long long x) {
            int w = (p.kind == R_LO8 || p.kind == R_REL8) ? 1 : 2;
            for (int k = 0; k < w; k++) sg.put(off + k, (uint8_t)(x >> (8 * k)));
        };
        if (!s) { putConst(v.n); continue; }
        if (s->kind == Sym::UNDEF || (s->kind == Sym::LABEL && s->pass < pass - 1)) {
            error("Undefined symbol: " + s->name);
            continue;
        }
        Segment::R r; r.off = off; r.kind = p.kind; r.targetSeg = -1; r.addend = v.n;
        if (s->kind == Sym::LABEL || s->kind == Sym::SEG) {
            int ts = symSeg(s);
            if (ts >= 0 && segs[ts].isAt) {
                if (p.kind == R_SEG16) putConst(segs[ts].atPara);
                else putConst(labelValue(s) + v.n);
                continue;
            }
            if (p.kind != R_SEG16) r.addend = labelValue(s) + v.n;
            else r.addend = 0;
            r.targetSeg = ts;
        } else if (s->kind == Sym::GROUP) {
            if (p.kind != R_SEG16) { putConst(v.n); continue; }
            r.target = "GRP:" + upper(s->name);
            r.addend = 0;
        } else if (s->kind == Sym::EXTERN || s->kind == Sym::COMM) {
            r.target = s->linkName;
            if (p.kind == R_SEG16) r.addend = 0;
        } else if (s->kind == Sym::NUM) {
            putConst(s->value + v.n);
            continue;
        } else {
            error("Illegal use of symbol " + s->name);
            continue;
        }
        sg.relocs.push_back(r);
    }
    sg.lc += (int)ib.size();
    if (sg.lc > sg.size) sg.size = sg.lc;
    if (!ib.empty() && curFile) lineInfo.push_back({curSeg, at, curFile, curLine});
    ib.clear(); ir.clear();
}

void Assembler::reserve(int n) {
    needSeg();
    Segment& sg = segs[curSeg];
    sg.lc += n;
    if (sg.lc > sg.size) sg.size = sg.lc;
}

// ------------------------------------------------------------------ statements
static const char* kNameDirectives[] = {
    "DB", "DW", "DD", "DF", "DP", "DQ", "DT", "BYTE", "SBYTE", "WORD", "SWORD", "DWORD", "SDWORD", "FWORD", "QWORD",
    "TBYTE", "REAL4", "REAL8", "REAL10", "EQU", "=", "LABEL", "PROC", "ENDP", "SEGMENT", "ENDS", "GROUP", "MACRO",
    "STRUC", "STRUCT", "UNION", "RECORD", "TEXTEQU", "CATSTR", "SUBSTR", "INSTR", "SIZESTR", "TYPEDEF", "COMM",
    "PROTO", nullptr};

static bool isNameDirective(const std::string& u) {
    for (int k = 0; kNameDirectives[k]; k++) if (u == kNameDirectives[k]) return true;
    return false;
}

void Assembler::processLine(const std::string& raw) {
    curLineText = raw;
    stmtIdx = (++lineSeq) << 20;
    if (commentDelim) {
        if (raw.find(commentDelim) != std::string::npos) commentDelim = 0;
        return;
    }
    // macro / repeat block capture
    if (capturing) {
        // the first two words decide (a macro's name may contain & substitutions: "?&s macro";
        // "&endm" in a macro that defines macros still counts - the & disappears on expansion)
        std::string a, b;
        {
            size_t i = 0, n = raw.size();
            std::string w[2];
            for (int k = 0; k < 2; k++) {
                while (i < n && isspace((unsigned char)raw[i])) i++;
                if (i < n && raw[i] == ';') break;
                size_t st = i;
                while (i < n && !isspace((unsigned char)raw[i]) && raw[i] != ';' && raw[i] != ',') i++;
                w[k] = raw.substr(st, i - st);
                while (!w[k].empty() && w[k][0] == '&') w[k].erase(0, 1);
                if (!w[k].empty() && w[k].back() == ':') w[k].pop_back();
                w[k] = upper(w[k]);
            }
            a = w[0]; b = w[1];
        }
        std::vector<Tok> t = lex(raw);
        if (a == "REPT" || a == "IRP" || a == "IRPC" || a == "FOR" || a == "FORC" || a == "WHILE" || b == "MACRO" ||
            a == "REPEAT")
            captureDepth++;
        else if (a == "ENDM" || (b == "ENDM" && t.size() > 2 && t[2].t == 'e')) {
            if (--captureDepth == 0) { finishCapture(); return; }
        } else if (a == "EXITM" && captureDepth == 1 && false) {}
        captureBody.push_back(raw);
        return;
    }
    bool active = conds.empty() || conds.back().active;
    if (!active) {
        std::vector<Tok> t = lex(raw);
        if (t[0].t == 'i' && !(t[1].t == 'o' && (t[1].s == ":" || t[1].s == "::"))) condDirective(t[0].u, t, 1, raw);
        return;
    }
    std::string line = expandText(raw);
    if (curSeg >= 0) stmtStart = segs[curSeg].lc;
    std::vector<Tok> t = lex(line);
    if (t[0].t == 'e') return;
    bool isLabel = t[1].t == 'o' && (t[1].s == ":" || t[1].s == "::");
    if (t[0].t == 'i' && !isLabel && condDirective(t[0].u, t, 1, line)) return;
    statement(t, line);
}

void Assembler::statement(std::vector<Tok>& t, const std::string& line) {
    size_t i = 0;
    std::string label;
    // "name:" / "name::" label
    if (t[0].t == 'i' && t.size() > 1 && t[1].t == 'o' && (t[1].s == ":" || t[1].s == "::")) {
        int k, r;
        if (isRegName(t[0].u, &k, &r) && k == 3) {
            // segment override prefix on its own: "es:"
            beginStmt(); emitB(0x26 + 8 * r); endStmt();
            i = 2;
        } else {
            label = t[0].s;
            i = 2;
            // a label followed by a data definition becomes a variable of that type
            std::string nx = t[i].t == 'i' ? t[i].u : "";
            bool dataNext = nx == "DB" || nx == "DW" || nx == "DD" || nx == "DQ" || nx == "DT" || nx == "DF" || nx == "DP" ||
                            nx == "BYTE" || nx == "WORD" || nx == "DWORD" || nx == "QWORD" || nx == "TBYTE";
            if (dataNext) {
                if (dataDirective(nx, t, i + 1, label)) return;
            }
            if (label == "@@") {
                // anonymous label, referenced as @B / @F
                needSeg();
                Sym* s = defineSym("??ANON" + std::to_string(anonCount++), Sym::LABEL);
                long long v = segs[curSeg].lc;
                if (s->prevPass == pass - 1 && (s->lastValue != v || s->lastSeg != curSeg)) changed = true;
                s->value = v; s->seg = curSeg; s->type = SZ_NEAR; s->isCode = true;
            } else
            defineLabel(label, SZ_NEAR, true, -1, 1, 0, t[1].s == "::");
            if (t[i].t == 'e') return;
        }
    }
    if (t[i].t == 'e') return;
    if (t[i].t != 'i') { error("Syntax error"); return; }
    std::string u = t[i].u;
    // "name DIRECTIVE ..." forms (not after directives that take free text: SUBTTL SEGMENT DECLARATIONS)
    static const char* textDirs[] = {"TITLE", "SUBTTL", "SUBTITLE", "NAME", "%OUT", "ECHO", "DISPLAY", "COMMENT", "INCLUDE",
                                     "INCLUDELIB", "PAGE", ".TITLE", "%TITLE", "%SUBTTL", nullptr};
    bool textDir = false;
    for (int k = 0; textDirs[k]; k++) if (u == textDirs[k]) textDir = true;
    if (label.empty() && t[i + 1].t != 'e' && !textDir) {
        std::string u2 = t[i + 1].t == 'i' ? t[i + 1].u : t[i + 1].s;
        bool nameForm = isNameDirective(u2) && !(t[i + 1].t == 'i' && t[i + 2].t == 'i' && t[i + 2].u == "PTR" && isInstruction(u));
        if (!nameForm && t[i + 1].t == 'i') {
            Sym* s = findSym(t[i + 1].s);
            Sym* m = findSym(t[i].s);
            bool isMacro = m && m->kind == Sym::MACRO && m->pass == pass;
            if (s && (s->kind == Sym::STRUCT || s->kind == Sym::RECORD) && s->pass == pass && !isInstruction(u) && !isMacro) nameForm = true;
        }
        if (nameForm && !(u2 == "=" && false)) {
            if (directive(u2, t, i + 2, t[i].s, line)) return;
        }
    }
    if (directive(u, t, i + 1, "", line)) return;
    if (isInstruction(u)) { instruction(u, t, i); return; }
    Sym* s = findSym(t[i].s);
    if (s && s->kind == Sym::MACRO && s->pass == pass) {
        std::string rest = line.substr(t[i].end);
        macroCall(s->idx, rest);
        return;
    }
    if (s && (s->kind == Sym::STRUCT || s->kind == Sym::RECORD) && s->pass == pass) {
        // anonymous structure instance: "point <1,2>"
        if (directive(u, t, i + 1, "", line)) return;
    }
    error("Illegal instruction: " + t[i].s);
}

// ------------------------------------------------------------------ passes
void Assembler::doPass() {
    errors.clear(); warnings.clear(); messages.clear();
    stmtSizePrev = stmtSizeCur;
    stmtSizeCur.clear();
    stmtIdx = 0; lineSeq = 0;
    changed = false;
    for (auto& s : segs) { s.lc = 0; s.size = 0; s.data.clear(); s.init.clear(); s.relocs.clear(); s.lo = -1; s.orgStart = false; }
    segStack.clear(); curSeg = -1;
    procs.clear(); scopeId = 0; procScope = 0;
    anonPrev = anonCur; anonCur.clear(); anonSegPrev = anonSegCur; anonSegCur.clear(); anonCount = 0;
    localCounter = 0; radix = 10; cpu = CPU86; fpu = 1; jumps = true;
    model = -1; lang = 0; farStack = false; dosseg = false;
    entryName.clear(); entrySeg = -1; entryOff = 0;
    conds.clear(); sources.clear(); includeLibs.clear(); lineInfo.clear(); procList.clear();
    ended = false;
    for (int k = 0; k < 4; k++) assumeSym[k] = nullptr;
    capturing = false; captureDepth = 0;
    curStruct = -1; structStack.clear();
    for (auto& g : groups) g.members.clear();
    for (auto& s : segs) s.group = -1;
    commentDelim = 0; simplifiedSeg = false;
    for (auto& s : symStore) s->used = false;

    // predefined symbols
    auto setText = [&](const std::string& n, const std::string& v) { Sym* s = defineSym(n, Sym::TEXT, true); s->redef = true; s->text = v; };
    auto setNum = [&](const std::string& n, long long v) { Sym* s = defineSym(n, Sym::NUM, true); s->redef = true; s->value = v; };
    setNum("??VERSION", 0x0400);
    setNum("@VERSION", 510);
    setText("@FILENAME", modStem);
    setText("??FILENAME", modStem);
    {
        time_t now = time(nullptr);
        struct tm* lt = localtime(&now);
        char b[32];
        strftime(b, sizeof b, "'%m/%d/%y'", lt); setText("??DATE", b);
        strftime(b, sizeof b, "'%H:%M:%S'", lt); setText("??TIME", b);
        strftime(b, sizeof b, "%m/%d/%y", lt); setText("@DATE", b);
        strftime(b, sizeof b, "%H:%M:%S", lt); setText("@TIME", b);
    }
    setNum("@CPU", 0x0101);
    setNum("@WORDSIZE", 2);
    for (auto& d : opt.defines) {
        size_t nErr = errors.size();
        Val v;
        try { v = evalString(d.second.empty() ? "1" : d.second); } catch (StmtAbort&) { v.undefined = true; }
        errors.resize(nErr);
        if (v.isConst() && !v.undefined) setNum(d.first, v.n);
        else setText(d.first, d.second);
    }
    curFile = internStr(mainFile); curLine = 0;
    includeFile(mainFile);
    Line ln;
    listing.clear();
    while (!ended && nextLine(ln)) {
        int seg0 = curSeg, lc0 = curSeg >= 0 ? segs[curSeg].lc : 0;
        bool exp = sources.back().kind != Source::FILE;
        try {
            processLine(ln.text);
        } catch (StmtAbort&) {
            ib.clear(); ir.clear();
        }
        if (!opt.listingFile.empty()) {
            ListEntry e;
            e.seg = seg0; e.start = lc0; e.end = (curSeg == seg0 && seg0 >= 0) ? segs[seg0].lc : lc0;
            if (e.seg < 0 && curSeg >= 0) { e.seg = curSeg; e.start = e.end = segs[curSeg].lc; }
            e.text = ln.text; e.expansion = exp; e.line = ln.line;
            listing.push_back(e);
        }
    }
    if (capturing) error("Missing ENDM");
    if (!conds.empty()) error("Missing ENDIF");
    if (!procs.empty()) { error("Unterminated PROC: " + procs.back().sym->name); }
    if (curStruct >= 0) error("Unterminated STRUC: " + structs[curStruct].name);
    if (!segStack.empty() && curSeg >= 0 && !segStack.empty()) {
        // simplified segments need no ENDS; explicit ones do
    }
    // symbols that disappeared since the previous pass
    for (auto& s : symStore)
        if (s->pass == pass - 1 && s->kind != Sym::UNDEF && s->kind != Sym::EXTERN) { changed = true; dbgChange("vanished", s->name); }
    if (anonCur != anonPrev) changed = true;
}

AsmResult Assembler::run(const std::string& path) {
    mainFile = path;
    for (auto& c : mainFile) if (c == '\\') c = '/';
    modName = toUpper(baseName(mainFile));
    modStem = modName.substr(0, modName.rfind('.') == std::string::npos ? modName.size() : modName.rfind('.'));
    for (pass = 1; pass <= 30; pass++) {
        doPass();
        if (pass >= 2 && !changed) { finalPass = true; break; }
    }
    if (!finalPass) errors.push_back(strfmt("Error %s 0: Unable to resolve forward references (too many passes)", mainFile.c_str()));
    // undefined symbols referenced but never defined are reported by the statements that use them
    for (auto& w : warnings) { if (g_warnings) { fflush(stdout); fprintf(stderr, "%s\n", w.c_str()); } }
    for (auto& m : messages) printf("%s\n", m.c_str());
    if (!opt.listingFile.empty()) writeListing();      // with errors too: the listing helps to find them
    if (!errors.empty()) {
        std::string all;
        for (size_t k = 0; k < errors.size() && k < 100; k++) all += (k ? "\n" : "") + errors[k];
        throw CompileError(all);
    }
    if (const char* raw = getenv("RCC_ASM_RAW")) writeRaw(raw);   // testing aid: segments as a flat binary
    buildModule();
    res.warnings = (int)warnings.size();
    return res;
}

void Assembler::writeRaw(const char* path) {
    // segments in definition order, each aligned to its alignment, offsets resolved relative to the segment
    std::vector<uint8_t> out;
    std::vector<int> start(segs.size(), 0);
    bool first = true;
    int skip = 0;
    std::vector<int> ord;
    for (size_t k = 0; k < segs.size(); k++) ord.push_back((int)k);
    if (dosseg || model >= 0) {
        auto cat = [&](int k) {
            Segment& sg = segs[k];
            std::string c = upper(sg.cls);
            if (sg.isCode || (c.size() >= 4 && c.compare(c.size() - 4, 4, "CODE") == 0)) return 0;
            if (sg.group < 0) return 1;
            if (c == "STACK") return 4;
            if (c.find("BSS") != std::string::npos) return 3;
            return 2;
        };
        std::stable_sort(ord.begin(), ord.end(), [&](int a, int b) { return cat(a) < cat(b); });
    }
    for (size_t kk = 0; kk < ord.size(); kk++) {
        size_t k = ord[kk];
        Segment& sg = segs[k];
        if (sg.isAt) continue;
        int pos = (int)out.size() + skip;
        int al = sg.align > 0 ? sg.align : 1;
        if (pos % al) pos += al - pos % al;
        int lo = first && sg.orgStart ? sg.lo : 0;
        if (first) skip = lo;
        start[k] = pos - lo;
        int end = std::max(sg.size, (int)sg.data.size());
        bool anyInit = false;
        for (auto b : sg.init) if (b) anyInit = true;
        if (!anyInit) { bool later = false; for (size_t q = kk + 1; q < ord.size(); q++) for (auto b : segs[ord[q]].init) if (b) later = true; if (!later) break; }
        out.resize(std::max((int)out.size(), pos - skip + (end - lo)), 0);
        for (int o = lo; o < (int)sg.data.size(); o++) out[pos - skip + o - lo] = sg.data[o];
        first = false;
    }
    for (size_t k = 0; k < segs.size(); k++) {
        for (auto& r : segs[k].relocs) {
            int at = start[k] + r.off - skip;
            if (at < 0 || at >= (int)out.size()) continue;
            long long v = r.kind == R_SEG16 ? (r.targetSeg >= 0 ? (start[r.targetSeg] + skip) / 16 : 0) : r.addend;
            if (r.kind == R_REL16 && r.targetSeg >= 0) v = r.addend - (r.off + 2);
            if (r.kind == R_REL8 && r.targetSeg >= 0) v = r.addend - (r.off + 1);
            out[at] = (uint8_t)v;
            if (r.kind != R_LO8 && r.kind != R_REL8 && at + 1 < (int)out.size()) out[at + 1] = (uint8_t)(v >> 8);
        }
    }
    FILE* f = fopen(path, "wb");
    if (f) { fwrite(out.data(), 1, out.size(), f); fclose(f); }
}

void Assembler::writeListing() {
    FILE* f = fopen(opt.listingFile.c_str(), "w");
    if (!f) return;
    fprintf(f, "RetroC Assembler listing of %s\n\n", mainFile.c_str());
    for (auto& e : listing) {
        std::string hex;
        int n = 0;
        if (e.seg >= 0) {
            Segment& sg = segs[e.seg];
            bool any = false;
            for (int o = e.start; o < e.end; o++) if (o < (int)sg.init.size() && sg.init[o]) any = true;
            for (int o = e.start; o < e.end && n < 8 && any; o++, n++) {
                if (o < (int)sg.data.size() && sg.init[o]) hex += strfmt("%02X", sg.data[o]);
                else hex += "??";
            }
            if (any && e.end - e.start > 8) hex += "+";
            if (!any && e.end > e.start) hex = strfmt("(%d)", e.end - e.start);
        }
        std::string text = e.text;
        for (auto& c : text) if (c == '\t') c = ' ';
        if (e.seg >= 0 && (e.end > e.start || !hex.empty())) fprintf(f, "%5d%c %04X %-17s %s\n", e.line, e.expansion ? '+' : ' ', e.start, hex.c_str(), text.c_str());
        else fprintf(f, "%5d%c %4s %-17s %s\n", e.line, e.expansion ? '+' : ' ', "", "", text.c_str());
    }
    fprintf(f, "\nSegments:\n");
    for (auto& sg : segs)
        fprintf(f, "  %-16s %04X  class '%s'%s%s\n", sg.name.c_str(), sg.size, sg.cls.c_str(),
                sg.group >= 0 ? (" group " + groups[sg.group].name).c_str() : "", sg.isAt ? strfmt(" AT %04Xh", sg.atPara).c_str() : "");
    fclose(f);
}

void Assembler::buildModule() {
    ObjModule* m = new ObjModule();
    m->name = modName;
    m->wholeModule = true;
    // chunk per segment
    std::vector<int> chunkOf(segs.size(), -1);
    std::vector<int> segLo(segs.size(), 0);
    auto anchor = [&](int s) { return modName + "$S" + std::to_string(s); };
    for (size_t k = 0; k < segs.size(); k++) {
        Segment& s = segs[k];
        if (s.isAt) continue;
        Chunk c;
        c.segName = s.name;
        c.segClass = s.cls;
        c.group = s.group >= 0 ? groups[s.group].name : "";
        c.combine = (Chunk::Combine)s.combine;
        c.segAlign = s.align;
        c.align = 1;
        bool anyInit = false;
        for (auto b : s.init) if (b) { anyInit = true; break; }
        int lo = anyInit ? s.lo : 0;
        if (s.orgStart == false && lo > 0 && !s.isCode) lo = 0;
        if (lo > 0 && !s.orgStart) lo = 0;
        segLo[k] = lo;
        c.minOffset = lo;
        if (!anyInit) {
            c.sec = SEC_BSS;
            c.bssSize = s.size;
        } else {
            c.sec = s.isCode ? SEC_CODE : SEC_DATA;
            int end = std::max(s.size, (int)s.data.size());
            c.bytes.assign(end - lo, 0);
            for (int o = lo; o < (int)s.data.size(); o++) c.bytes[o - lo] = s.data[o];
        }
        c.syms.push_back({anchor((int)k), 0});
        chunkOf[k] = (int)m->chunks.size();
        m->chunks.push_back(c);
    }
    if (m->chunks.empty()) {
        // a module with no segments still has to exist for its EQUs; give it an empty data chunk
        Chunk c; c.sec = SEC_DATA; c.segName = "_DATA"; c.segClass = "DATA"; c.group = "DGROUP"; c.combine = Chunk::C_PUBLIC; c.segAlign = 2;
        c.syms.push_back({modName + "$EMPTY", 0});
        m->chunks.push_back(c);
    }
    for (size_t k = 0; k < segs.size(); k++) {
        if (chunkOf[k] < 0) continue;
        Chunk& c = m->chunks[chunkOf[k]];
        for (auto& r : segs[k].relocs) {
            Reloc rr;
            rr.offset = r.off - segLo[k];
            rr.kind = r.kind;
            if (r.targetSeg >= 0) {
                rr.sym = anchor(r.targetSeg);
                rr.addend = (int)(r.addend - (r.kind == R_SEG16 ? 0 : segLo[r.targetSeg]));
            } else { rr.sym = r.target; rr.addend = (int)r.addend; }
            c.relocs.push_back(rr);
        }
    }
    // publics
    for (auto& sp : symStore) {
        Sym* s = sp.get();
        if (!s->isPublic || s->pass != pass) continue;
        if (s->kind == Sym::LABEL) {
            if (s->seg < 0 || chunkOf[s->seg] < 0) { continue; }
            m->chunks[chunkOf[s->seg]].syms.push_back({s->linkName, (int)(s->value - segLo[s->seg])});
        } else if (s->kind == Sym::NUM) {
            // absolute public: give it a tiny chunk in an absolute "segment" is not supported by the linker;
            // keep it as a data word so C code can at least read the value
            Chunk c; c.sec = SEC_DATA; c.segName = "_DATA"; c.segClass = "DATA"; c.group = "DGROUP"; c.combine = Chunk::C_PUBLIC; c.segAlign = 2;
            c.bytes = {(uint8_t)s->value, (uint8_t)(s->value >> 8)};
            c.syms.push_back({s->linkName, 0});
            m->chunks.push_back(c);
        }
    }
    // communal variables
    for (auto& sp : symStore) {
        Sym* s = sp.get();
        if (s->kind != Sym::COMM || s->pass != pass) continue;
        Chunk c; c.sec = SEC_BSS; c.common = true; c.bssSize = s->sizeAll; c.align = 2;
        if (s->value) { c.segName = "FAR_BSS"; c.segClass = "FAR_BSS"; c.combine = Chunk::C_PRIVATE; c.segAlign = 16; }
        c.syms.push_back({s->linkName, 0});
        m->chunks.push_back(c);
    }
    if (g_debugInfo) {
        auto typeStr = [&](int size, int count, int sidx) {
            std::string e = size == 1 ? "u1" : size == 2 ? "u2" : size == 4 ? "u4" : size == 8 ? "u8" : size == 10 ? "f10" : strfmt("a%d:u1", size);
            if (sidx >= 0) e = strfmt("a%d:u1", structs[sidx].size);
            if (count > 1) return strfmt("a%d:", count) + e;
            return e;
        };
        for (size_t k = 0; k < segs.size(); k++) {
            if (chunkOf[k] < 0) continue;
            Chunk& c = m->chunks[chunkOf[k]];
            c.dbg = std::make_shared<DbgInfo>();
            for (auto& l : lineInfo) if (l.seg == (int)k) c.dbg->lines.push_back({l.offset - segLo[k], l.file, l.line});
            // code outside procedures belongs to the segment
            if (!c.dbg->lines.empty() && segs[k].isCode) {
                DbgFunc f;
                f.name = segs[k].name; f.isAsm = true; f.isSegment = true;
                f.file = c.dbg->lines[0].file; f.line = c.dbg->lines[0].line; f.endLine = c.dbg->lines.back().line;
                f.offset = 0; f.size = (int)c.bytes.size();
                f.far = model == 2 || model == 4 || model == 5;
                c.dbg->funcs.push_back(f);
            }
            for (auto& p : procList) {
                if (p.seg != (int)k) continue;
                DbgFunc f;
                f.name = p.name; f.file = p.file; f.line = p.line; f.endLine = p.endLine; f.far = p.far; f.isAsm = true;
                f.offset = (int)(p.start - segLo[k]); f.size = (int)(p.end - p.start);
                for (Sym* v : p.vars) f.vars.push_back({v->name, (int)v->value, nullptr, v->isCode, false, typeStr(v->type, v->length, v->structIdx)});
                c.dbg->funcs.push_back(f);
            }
        }
        for (auto& sp : symStore) {
            Sym* s = sp.get();
            if (s->kind != Sym::LABEL || s->pass != pass || s->isCode || s->seg < 0 || chunkOf[s->seg] < 0) continue;
            if (s->name.compare(0, 6, "??ANON") == 0) continue;
            if (s->type <= 0 || s->type >= 0xFF00) continue;
            int count = s->type > 0 && s->sizeAll > s->type ? s->sizeAll / s->type : 1;
            m->chunks[chunkOf[s->seg]].dbg->globals.push_back({s->name, (int)(s->value - segLo[s->seg]), nullptr, typeStr(s->type, count, s->structIdx)});
        }
    }
    if (!entryName.empty() || entrySeg >= 0) {
        if (entrySeg >= 0 && chunkOf[entrySeg] >= 0) {
            m->entry = modName + "$START";
            m->chunks[chunkOf[entrySeg]].syms.push_back({m->entry, (int)(entryOff - segLo[entrySeg])});
            res.hasEntry = true;
            res.entryOffset = (int)entryOff;
            res.entryOrg100 = segs[entrySeg].orgStart && entryOff == 0x100;
        } else if (!entryName.empty()) {
            m->entry = entryName;      // external entry point
            res.hasEntry = true;
        }
    }
    m->dosseg = dosseg || model >= 0;
    res.mod = m;
    res.model = model;
    res.includeLibs = includeLibs;
}

} // namespace tasm

AsmResult assembleFile(const std::string& path, const AsmOptions& opt) {
    tasm::Assembler a;
    a.opt = opt;
    return a.run(path);
}
