// tasm_dir.cpp - assembler directives: data, segments, procedures, macros, conditionals, structures
#include "tasm_int.h"

namespace tasm {

static std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && isspace((unsigned char)s[a])) a++;
    while (b > a && isspace((unsigned char)s[b - 1])) b--;
    return s.substr(a, b - a);
}

static std::string restOf(const std::string& line, std::vector<Tok>& t, size_t i) {
    if (t[i].t == 'e') return "";
    std::string r = line.substr(t[i].pos);
    // strip a trailing comment outside quotes and <>
    char q = 0; int depth = 0;
    for (size_t k = 0; k < r.size(); k++) {
        char c = r[k];
        if (q) { if (c == q) q = 0; continue; }
        if (c == '\'' || c == '"') q = c;
        else if (c == '<') depth++;
        else if (c == '>' && depth > 0) depth--;
        else if (c == ';' && depth == 0) { r = r.substr(0, k); break; }
    }
    return trim(r);
}

// ------------------------------------------------------------------ data
void Assembler::emitData(int size, const Val& v) {
    if (v.regKind) { error("Register not allowed in data"); for (int k = 0; k < size; k++) emitB(0); return; }
    if (v.base >= 0 || v.index >= 0) { error("Illegal use of indexed address in data"); for (int k = 0; k < size; k++) emitB(0); return; }
    if (v.isFloat) {
        uint8_t b[10];
        if (size == 4) { float f = (float)v.f; memcpy(b, &f, 4); }
        else if (size == 8) { double d = (double)v.f; memcpy(b, &d, 8); }
        else if (size == 10) real10(v.f, b);
        else { error("Real number not allowed with this data size"); memset(b, 0, sizeof b); }
        for (int k = 0; k < size; k++) emitB(k < 10 ? b[k] : 0);
        return;
    }
    if (v.rel != Val::NONE && v.sym) {
        if (size == 1) {
            if (v.rel == Val::SEGV) error("Segment value doesn't fit in a byte");
            emitReloc(R_LO8, v); emitB(0); return;
        }
        if (size == 2) { emitImm(v, 2); return; }
        if (size == 4) {
            if (v.rel == Val::SEGV) { emitReloc(R_SEG16, v); emitW(0); emitW(0); return; }
            emitImm(v, 4); return;
        }
        // larger: offset then zeros
        Val o = v;
        if (v.rel == Val::SEGV) { emitReloc(R_SEG16, v); emitW(0); }
        else { emitReloc(R_ABS16, o); emitW(0); }
        for (int k = 2; k < size; k++) emitB(0);
        return;
    }
    long long x = v.n;
    if (size == 1 && (x < -256 || x > 255) && !v.undefined) error("Value out of range");
    if (size == 2 && (x < -65536 || x > 65535) && !v.undefined) error("Value out of range");
    for (int k = 0; k < size; k++) emitB(k < 8 ? (int)((x >> (8 * k)) & 0xFF) : (x < 0 ? 0xFF : 0));
}

// one initializer: expr | ? | count DUP (items) | 'string' | <struct init>
void Assembler::dataItem(int size, std::vector<Tok>& t, size_t& i, int structIdx, int* count) {
    if (t[i].t == 'i' && t[i].s == "?") {
        i++;
        (*count)++;
        int n = size;
        if (curStruct >= 0) { for (int k = 0; k < n; k++) emitB(0); return; }
        // uninitialised: flush what we have and skip
        endStmt(false);
        reserve(n);
        beginStmt();
        return;
    }
    if (t[i].t == 's' && (t[i + 1].t == 'e' || t[i + 1].s == "," || t[i + 1].s == ")") && size == 1) {
        for (char c : t[i].s) emitB((unsigned char)c);
        (*count)++;                       // a string is one initializer for LENGTH / SIZE
        if (t[i].s.empty()) error("Empty string");
        i++;
        return;
    }
    Val v = expr(t, i);
    if (t[i].t == 'i' && t[i].u == "DUP") {
        i++;
        long long n = v.n;
        if (!v.isConst() && !v.undefined) error("Constant expected for DUP count");
        if (n < 0 || n > 0x100000) { error("Bad DUP count"); n = 0; }
        if (t[i].s != "(") fail("'(' expected after DUP");
        i++;
        size_t start = i;
        // fast path: n DUP (?)
        if (t[i].t == 'i' && t[i].s == "?" && t[i + 1].s == ")") {
            int total = (int)(n * size);
            (*count) += (int)n;
            if (curStruct >= 0) for (int k = 0; k < total; k++) emitB(0);
            else { endStmt(false); reserve(total); beginStmt(); }
            i += 2;
            return;
        }
        size_t endPos = start;
        int inner = 0;
        if (n == 0) {
            // skip to the matching ')'
            int depth = 1;
            while (t[i].t != 'e' && depth) { if (t[i].s == "(") depth++; else if (t[i].s == ")") depth--; i++; }
            return;
        }
        for (long long k = 0; k < n; k++) {
            i = start;
            for (;;) {
                dataItem(size, t, i, structIdx, &inner);
                if (t[i].s == ",") { i++; continue; }
                break;
            }
            if (t[i].s != ")") fail("')' expected");
            endPos = i + 1;
        }
        i = endPos;
        (*count) += (int)n;
        return;
    }
    (*count)++;
    if (v.hasStructInit) {
        if (structIdx >= 0) { structInstance(structIdx, v.structInit); return; }
        // record initializer
        error("Structure initializer not allowed here");
        return;
    }
    if (structIdx >= 0) { error("Structure initializer <...> expected"); return; }
    if (v.isStr && size > 1) {
        if ((int)v.str.size() > size) error("String too long");
        // strings in DW/DD are stored as numbers (first character in the high byte)
        Val w; w.n = v.n;
        emitData(size, w);
        return;
    }
    if (v.isStr && size == 1 && v.str.size() > 1) {
        for (char c : v.str) emitB((unsigned char)c);
        return;
    }
    emitData(size, v);
}

void Assembler::dataItems(int size, std::vector<Tok>& t, size_t i, int structIdx, int* count, int* firstCount) {
    bool first = true;
    while (t[i].t != 'e') {
        int c = 0;
        dataItem(size, t, i, structIdx, &c);
        if (first && firstCount) *firstCount = c;
        first = false;
        if (count) *count += c;
        if (t[i].t == 'e') break;
        if (t[i].s != ",") fail("Extra characters on line");
        i++;
    }
    if (first) error("Missing data initializer");
}

void Assembler::structInstance(int sidx, const std::string& init) {
    StructDef& sd = structs[sidx];
    std::vector<std::string> ov = splitArgs(init, false);
    int start = (int)ib.size();
    int lcStart = curSeg >= 0 ? segs[curSeg].lc : 0;
    (void)lcStart;
    size_t fi = 0;
    for (size_t k = 0; k < sd.fields.size(); k++) {
        Sym* f = sd.fields[k];
        int fsize = f->sizeAll;
        int fieldStart = start + (int)f->value;
        while ((int)ib.size() < fieldStart) { int b = (int)ib.size() - start; emitB(b < (int)sd.init.size() ? sd.init[b] : 0); }
        if (sd.isUnion && k > 0) break;
        std::string o = fi < ov.size() ? trim(ov[fi]) : "";
        fi++;
        int before = (int)ib.size();
        if (o.empty()) {
            for (int b = 0; b < fsize; b++) emitB(f->value + b < (long long)sd.init.size() ? sd.init[f->value + b] : 0);
        } else {
            if (f->structIdx < 0 && o.size() >= 2 && o[0] == '<' && o.back() == '>') o = o.substr(1, o.size() - 2);   // array field
            std::string saved = curLineText;
            curLineText = o;
            std::vector<Tok> tt = lex(o);
            curLineText = o;
            int cnt = 0;
            size_t ti = 0;
            int elem = f->type > 0 && f->type < 0xFF00 ? f->type : 1;
            if (f->structIdx >= 0) elem = structs[f->structIdx].size;
            while (tt[ti].t != 'e') {
                dataItem(elem, tt, ti, f->structIdx, &cnt);
                if (tt[ti].s == ",") { ti++; continue; }
                break;
            }
            curLineText = saved;
            int got = (int)ib.size() - before;
            if (got > fsize) { error("Initializer too large for field " + f->name); ib.resize(before + fsize); }
            // a shorter string fills the rest of the field with the default (blanks for strings)
            while ((int)ib.size() < before + fsize) {
                int b = (int)ib.size() - before;
                emitB(f->value + b < (long long)sd.init.size() ? (sd.init[f->value + b] ? ' ' : 0) : 0);
            }
        }
    }
    while ((int)ib.size() < start + sd.size) { int b = (int)ib.size() - start; emitB(b < (int)sd.init.size() ? sd.init[b] : 0); }
    if (fi < ov.size() && !(ov.size() == 1 && trim(ov[0]).empty())) {
        bool extra = false;
        for (size_t k = sd.fields.size(); k < ov.size(); k++) if (!trim(ov[k]).empty()) extra = true;
        if (extra) error("Too many initial values for structure " + sd.name);
    }
}

bool Assembler::dataDirective(const std::string& u, std::vector<Tok>& t, size_t i, const std::string& label) {
    int sidx = -1;
    int size = typeSizeOf(u, &sidx);
    if (size <= 0 || size >= 0xFF00) return false;
    bool isRecord = false;
    Sym* ts = findSym(u);
    if (ts && ts->kind == Sym::RECORD) isRecord = true;
    if (curStruct >= 0) {
        // field of a structure being defined
        StructDef& sd = structs[curStruct];
        Sym* f = nullptr;
        if (!label.empty()) {
            Sym* g = findSym(label);
            if (g && g->pass == pass && g->kind == Sym::FIELD && g->ownerStruct != curStruct) {
                symStore.emplace_back(new Sym());
                f = symStore.back().get();
                f->name = label;
                f->pass = pass;
                f->kind = Sym::FIELD;
                syms[upper(label) + "#S" + std::to_string(curStruct)] = f;
            } else f = defineSym(label, Sym::FIELD);
        }
        ib.clear(); ir.clear();
        int cnt = 0, first = 0;
        if (isRecord) {
            // record field inside a structure
            std::string init = t[i].t == 'o' && t[i].s == "<" ? "" : "";
            (void)init;
        }
        dataItems(size, t, i, sidx, &cnt, &first);
        if (!ir.empty()) error("Relocatable values are not allowed in structure defaults");
        int off = sd.isUnion ? 0 : structOffset;
        if ((int)sd.init.size() < off + (int)ib.size()) sd.init.resize(off + ib.size(), 0);
        for (size_t k = 0; k < ib.size(); k++) sd.init[off + k] = ib[k];
        if (f) {
            f->value = off; f->type = size; f->structIdx = sidx; f->length = first; f->sizeAll = (int)ib.size();
            f->ownerStruct = curStruct;
            sd.fields.push_back(f);
        }
        if (sd.isUnion) structOffset = std::max(structOffset, (int)ib.size());
        else structOffset += (int)ib.size();
        ib.clear(); ir.clear();
        return true;
    }
    needSeg();
    Sym* s = nullptr;
    if (!label.empty()) {
        defineLabel(label, size, false, sidx);
        s = findSym(label);
    }
    beginStmt();
    long long startLc = segs[curSeg].lc;
    int cnt = 0, first = 0;
    if (isRecord) {
        // record instance: name RECNAME <a,b,...> / ? / n DUP (<...>)
        RecordDef& rd = records[ts->idx];
        size_t k = i;
        while (t[k].t != 'e') {
            Val v = expr(t, k);
            long long reps = 1;
            std::string init;
            if (t[k].t == 'i' && t[k].u == "DUP") {
                k++;
                reps = v.n;
                if (t[k].s != "(") fail("'(' expected");
                k++;
                Val iv = expr(t, k);
                if (t[k].s != ")") fail("')' expected");
                k++;
                init = iv.structInit;
            } else init = v.structInit;
            std::vector<std::string> ov = splitArgs(init, false);
            long long val = 0;
            for (size_t f = 0; f < rd.fields.size(); f++) {
                Sym* fs = rd.fields[f];
                long long fv = fs->recDefault;
                if (f < ov.size() && !trim(ov[f]).empty()) fv = evalString(trim(ov[f])).n;
                val |= (fv & ((1LL << fs->recWidth) - 1)) << fs->recShift;
            }
            Val w; w.n = val;
            for (long long r = 0; r < reps; r++) emitData(size, w);
            cnt += (int)reps;
            if (!first) first = (int)reps;
            if (t[k].s == ",") { k++; continue; }
            break;
        }
    } else {
        dataItems(size, t, i, sidx, &cnt, &first);
    }
    endStmt(false);
    if (s) {
        s->length = first ? first : 1;
        s->sizeAll = (int)(segs[curSeg].lc - startLc);
    }
    return true;
}

// ------------------------------------------------------------------ segments
void Assembler::openSegment(const std::string& name, const std::string& cls, int align, int combine, const std::string& group, bool code) {
    std::string u = upper(name);
    Sym* s = findSym(name);
    int idx = -1;
    if (s && s->kind == Sym::SEG) idx = s->idx;
    else {
        for (size_t k = 0; k < segs.size(); k++) if (upper(segs[k].name) == u) idx = (int)k;
        if (idx < 0) {
            Segment sg;
            sg.name = name;
            segs.push_back(sg);
            idx = (int)segs.size() - 1;
        }
    }
    if (!s || s->kind != Sym::SEG || s->pass != pass) {
        s = defineSym(name, Sym::SEG);
        s->idx = idx;
        s->seg = idx;
        s->value = 0;
        segs[idx].sym = s;
        Segment& sg = segs[idx];
        sg.cls = cls; sg.align = align; sg.combine = combine; sg.isCode = code;
        sg.isAt = false;
    }
    if (!group.empty()) {
        Sym* g = findSym(group);
        int gi = -1;
        if (g && g->kind == Sym::GROUP) gi = g->idx;
        else {
            for (size_t k = 0; k < groups.size(); k++) if (upper(groups[k].name) == upper(group)) gi = (int)k;
            if (gi < 0) { Group gr; gr.name = upper(group); groups.push_back(gr); gi = (int)groups.size() - 1; }
            g = defineSym(group, Sym::GROUP);
            g->idx = gi;
            groups[gi].sym = g;
        }
        segs[idx].group = gi;
    }
    // a group that already lists this segment
    for (size_t k = 0; k < groups.size(); k++)
        for (auto& m : groups[k].members) if (upper(m) == u) segs[idx].group = (int)k;
    if (curSeg >= 0) segStack.push_back(curSeg);
    curSeg = idx;
}

static const char* modelNames[] = {"TINY", "SMALL", "MEDIUM", "COMPACT", "LARGE", "HUGE"};

void Assembler::setModel(std::vector<Tok>& t, size_t i) {
    if (t[i].t != 'i') fail("Memory model expected");
    std::string m = t[i].u;
    int md = -1;
    for (int k = 0; k < 6; k++) if (m == modelNames[k]) md = k;
    if (m == "TCHUGE") md = 5;
    if (m == "FLAT") fail("FLAT model (32-bit) is not supported; use TINY to HUGE");
    if (md < 0) fail("Unknown memory model: " + t[i].s);
    model = md;
    i++;
    while (t[i].t != 'e') {
        if (t[i].s == ",") { i++; continue; }
        std::string o = t[i].u;
        if (o == "C" || o == "CPP") lang = 1;
        else if (o == "PASCAL") lang = 2;
        else if (o == "BASIC") lang = 3;
        else if (o == "FORTRAN") lang = 4;
        else if (o == "PROLOG") lang = 5;
        else if (o == "STDCALL") lang = 6;
        else if (o == "SYSCALL") lang = 7;
        else if (o == "NOLANGUAGE") lang = 0;
        else if (o == "FARSTACK") farStack = true;
        else if (o == "NEARSTACK") farStack = false;
        else if (o == "OS_DOS" || o == "OS_OS2" || o == "USE16" || o == "DOS" || o == "NT" || o == "OS2") {}
        else warn("Unknown .MODEL option " + t[i].s + " ignored");
        i++;
    }
    // DGROUP and its usual members
    Sym* g = findSym("DGROUP");
    int gi = -1;
    for (size_t k = 0; k < groups.size(); k++) if (groups[k].name == "DGROUP") gi = (int)k;
    if (gi < 0) { Group gr; gr.name = "DGROUP"; groups.push_back(gr); gi = (int)groups.size() - 1; }
    if (!g || g->pass != pass) { g = defineSym("DGROUP", Sym::GROUP); g->idx = gi; groups[gi].sym = g; }
    for (const char* n : {"_DATA", "CONST", "_BSS", "STACK"}) {
        if (std::string(n) == "STACK" && farStack) continue;
        groups[gi].members.push_back(n);
        for (auto& sg : segs) if (upper(sg.name) == n) sg.group = gi;
    }
    if (md == 0) {
        groups[gi].members.push_back("_TEXT");
        for (auto& sg : segs) if (upper(sg.name) == "_TEXT") sg.group = gi;
    }
    assumeSym[3] = g;
    if (!farStack) assumeSym[2] = g;
    dosseg = true;
    Sym* ms = defineSym("@MODEL_N", Sym::NUM, true); ms->redef = true; ms->value = md;
}

void Assembler::simplifiedSegment(const std::string& w, const std::string& arg) {
    if (model < 0) fail(w + " needs a .MODEL first");
    bool farCode = model == 2 || model == 4 || model == 5;
    // close the previous simplified segment
    if (simplifiedSeg) { curSeg = -1; segStack.clear(); }
    else if (curSeg >= 0) { curSeg = -1; segStack.clear(); }
    if (w == ".CODE" || w == "CODESEG") {
        std::string n = !arg.empty() ? arg : farCode ? modStem + "_TEXT" : "_TEXT";
        openSegment(n, "CODE", 2, Chunk::C_PUBLIC, model == 0 ? "DGROUP" : "", true);
        Sym* g = model == 0 ? findSym("DGROUP") : segs[curSeg].sym;
        assumeSym[1] = g;
    } else if (w == ".DATA" || w == "DATASEG") openSegment("_DATA", "DATA", 2, Chunk::C_PUBLIC, "DGROUP", false);
    else if (w == ".CONST" || w == "CONST") openSegment("CONST", "CONST", 2, Chunk::C_PUBLIC, "DGROUP", false);
    else if (w == ".DATA?" || w == "UDATASEG") openSegment("_BSS", "BSS", 2, Chunk::C_PUBLIC, "DGROUP", false);
    else if (w == ".FARDATA" || w == "FARDATA") openSegment(arg.empty() ? "FAR_DATA" : arg, "FAR_DATA", 16, Chunk::C_PRIVATE, "", false);
    else if (w == ".FARDATA?" || w == "UFARDATA") openSegment(arg.empty() ? "FAR_BSS" : arg, "FAR_BSS", 16, Chunk::C_PRIVATE, "", false);
    simplifiedSeg = true;
}

// ------------------------------------------------------------------ procedures
static int langOf(const std::string& u) {
    if (u == "C" || u == "CPP") return 1;
    if (u == "PASCAL") return 2;
    if (u == "BASIC") return 3;
    if (u == "FORTRAN") return 4;
    if (u == "PROLOG") return 5;
    if (u == "STDCALL") return 6;
    if (u == "SYSCALL") return 7;
    if (u == "NOLANGUAGE") return 0;
    return -1;
}

void Assembler::procDirective(const std::string& name, std::vector<Tok>& t, size_t i) {
    needSeg();
    bool farCode = model == 2 || model == 4 || model == 5;
    bool far = farCode;
    int lng = lang;
    bool pub = false;
    ProcInfo p;
    while (t[i].t == 'i') {
        std::string o = t[i].u;
        int l = langOf(o);
        if (o == "NEAR" || o == "NEAR16") far = false;
        else if (o == "FAR" || o == "FAR16") far = true;
        else if (l >= 0 && t[i + 1].s != ":") lng = l;
        else if (o == "PUBLIC" || o == "EXPORT") pub = true;
        else if (o == "PRIVATE" || o == "WINDOWS" || o == "ODDNEAR" || o == "ODDFAR" || o == "NORMAL" || o == "LOADDS" || o == "FORCEFRAME") {}
        else if (o == "USES") {
            i++;
            while (t[i].t == 'i') {
                int k, r;
                if (!isRegName(t[i].u, &k, &r) || (k != 2 && k != 3)) break;
                p.uses.push_back(k == 3 ? 8 + r : r);
                i++;
                if (t[i].s == "," && t[i + 1].t == 'i' && isRegName(t[i + 1].u, &k, &r) && t[i + 2].s != ":") i++;
            }
            continue;
        } else break;
        i++;
    }
    defineLabel(name, far ? SZ_FAR : SZ_NEAR, true);
    Sym* s = findSym(name);
    p.sym = s; p.far = far; p.lang = lng;
    p.scopeId = ++procScope;
    p.file = curFile; p.line = curLine;
    if (pub) { s->isPublic = true; s->linkName = linkNameFor(name, lng); }
    else if (s->isPublic && lng != lang) s->linkName = linkNameFor(name, lng);
    procs.push_back(p);
    if (t[i].s == ",") i++;
    if (t[i].t == 'i') argsDirective(t, i, false);
}

// ARG / LOCAL / PROC parameters: name[:type][:count], ...
void Assembler::argsDirective(std::vector<Tok>& t, size_t i, bool locals) {
    if (procs.empty()) fail(std::string(locals ? "LOCAL" : "ARG") + " outside a procedure");
    ProcInfo& p = procs.back();
    bool farData = model == 3 || model == 4 || model == 5;
    struct A { std::string name; int size; int sidx; int count; };
    std::vector<A> list;
    while (t[i].t == 'i') {
        A a; a.name = t[i].s; a.size = 2; a.sidx = -1; a.count = 1;
        i++;
        if (t[i].s == ":") {
            i++;
            bool isFar = false, isNear = false, isPtr = false;
            for (;;) {
                if (t[i].t != 'i') break;
                std::string ty = t[i].u;
                if (ty == "FAR") { isFar = true; i++; continue; }
                if (ty == "NEAR") { isNear = true; i++; continue; }
                if (ty == "PTR") { isPtr = true; i++; continue; }
                int sidx;
                int sz = typeSizeOf(ty, &sidx);
                if (isPtr) { i++; continue; }      // PTR <type>: the pointee type does not matter here
                if (!sz) fail("Unknown type: " + t[i].s);
                a.size = sz; a.sidx = sidx;
                i++;
                break;
            }
            if (isPtr || isFar || isNear) a.size = isFar ? 4 : isNear ? 2 : (farData ? 4 : 2);
            if (t[i].s == ":") { i++; a.count = (int)constExpr(t, i); }
        }
        if (a.size >= 0xFF00) a.size = a.size == SZ_FAR ? 4 : 2;
        list.push_back(a);
        if (t[i].s == ",") { i++; continue; }
        break;
    }
    if (t[i].s == "=") {
        // "= sizesym" receives the total size
        i++;
        if (t[i].t == 'i') {
            std::string n = t[i].s;
            int total = 0;
            for (auto& a : list) total += ((a.size * a.count) + 1) & ~1;
            Sym* s = defineSym(n, Sym::NUM, true); s->redef = true; s->value = total;
        }
    }
    auto defineScoped = [&](const std::string& n, long long off, int size, int sidx, int count) {
        std::string key = (opt.caseSensitive ? n : upper(n)) + "#P" + std::to_string(p.scopeId);
        Sym* s;
        auto it = syms.find(key);
        if (it == syms.end()) { symStore.emplace_back(new Sym()); s = symStore.back().get(); s->name = n; syms[key] = s; }
        else s = it->second;
        if (s->pass == pass) fail("Symbol already defined: " + n);
        s->prevPass = s->pass; s->pass = pass;
        s->kind = Sym::STACKVAR; s->value = off; s->type = size; s->structIdx = sidx; s->length = count; s->sizeAll = size * count;
        s->isCode = !locals;           // (reused) marks a parameter for the debug information
        p.vars.push_back(s);
    };
    if (locals) {
        for (auto& a : list) {
            int bytes = a.size * a.count;
            p.localBytes += (bytes + 1) & ~1;
            defineScoped(a.name, -p.localBytes, a.size, a.sidx, a.count);
        }
        p.frame = true;
        return;
    }
    // arguments: C order (first at the lowest address) unless Pascal-style
    int base = p.far ? 6 : 4;
    bool reverse = p.lang == 2 || p.lang == 3 || p.lang == 4;
    std::vector<int> sizes;
    for (auto& a : list) sizes.push_back(((a.size * a.count) + 1) & ~1);
    if (!reverse) {
        int off = base + p.argBytes;
        for (size_t k = 0; k < list.size(); k++) { defineScoped(list[k].name, off, list[k].size, list[k].sidx, list[k].count); off += sizes[k]; }
    } else {
        int total = 0;
        for (int sz : sizes) total += sz;
        int off = base + p.argBytes + total;
        for (size_t k = 0; k < list.size(); k++) { off -= sizes[k]; defineScoped(list[k].name, off, list[k].size, list[k].sidx, list[k].count); }
    }
    for (int sz : sizes) p.argBytes += sz;
    if (!list.empty()) p.frame = true;
}

void Assembler::endpDirective() {
    if (procs.empty()) fail("ENDP without PROC");
    ProcInfo& p = procs.back();
    if (p.sym && p.sym->kind == Sym::LABEL && p.sym->seg == curSeg && curSeg >= 0)
        procList.push_back({p.sym->name, curSeg, p.sym->value, segs[curSeg].lc, p.far, p.file, p.line, curLine, p.vars});
    procs.pop_back();
    scopeId++;
}

// ------------------------------------------------------------------ macros
std::vector<std::string> Assembler::splitArgs(const std::string& s, bool spacesSplit) {
    std::vector<std::string> out;
    std::string cur;
    int depth = 0, paren = 0;
    char q = 0;
    bool any = false;
    for (size_t k = 0; k < s.size(); k++) {
        char c = s[k];
        if (q) { cur += c; if (c == q) q = 0; continue; }
        if (c == '!' && k + 1 < s.size() && depth > 0) { cur += c; cur += s[++k]; continue; }
        if (c == '\'' || c == '"') { q = c; cur += c; continue; }
        if (c == '<') depth++;
        if (c == '>' && depth > 0) depth--;
        if (c == '(') paren++;
        if (c == ')' && paren > 0) paren--;
        if (c == ';' && depth == 0) break;
        if (depth == 0 && paren == 0 && (c == ',' || (spacesSplit && isspace((unsigned char)c)))) {
            if (c == ',' || !trim(cur).empty()) { out.push_back(trim(cur)); cur.clear(); any = true; }
            continue;
        }
        cur += c;
    }
    if (!trim(cur).empty() || any) out.push_back(trim(cur));
    return out;
}

// macro argument text: <...> removes one level of brackets, !c is a literal c, %expr is evaluated
std::string Assembler::argText(const std::string& raw) {
    std::string a = trim(raw);
    auto num = [&](const std::string& e) {
        size_t nErr = errors.size();
        Val v;
        try { v = evalString(e); } catch (StmtAbort&) { v.undefined = true; }
        errors.resize(nErr);
        long long n = v.undefined ? 0 : v.n;
        return radix == 16 ? strfmt("%llX", n) : strfmt("%lld", n);
    };
    if (!a.empty() && a[0] == '%') return num(a.substr(1));
    if (a.find('%') != std::string::npos && (a.empty() || a[0] != '<')) {
        // %name or %(expr) inside an argument: ?z&%?i -> ?z5
        std::string out;
        char q = 0;
        for (size_t i = 0; i < a.size(); i++) {
            char c = a[i];
            if (q) { out += c; if (c == q) q = 0; continue; }
            if (c == '\'' || c == '"') { q = c; out += c; continue; }
            if (c == '&') continue;
            if (c != '%') { out += c; continue; }
            size_t j = i + 1;
            std::string e;
            if (j < a.size() && a[j] == '(') {
                int depth = 0;
                size_t k = j;
                for (; k < a.size(); k++) { if (a[k] == '(') depth++; else if (a[k] == ')' && --depth == 0) break; }
                e = a.substr(j, k - j + 1);
                i = k;
            } else {
                size_t k = j;
                while (k < a.size() && idChar(a[k])) k++;
                e = a.substr(j, k - j);
                i = k - 1;
            }
            out += num(e);
        }
        return out;
    }
    if (a.size() >= 2 && a[0] == '<' && a.back() == '>') {
        std::string in = a.substr(1, a.size() - 2), out;
        for (size_t k = 0; k < in.size(); k++) {
            if (in[k] == '!' && k + 1 < in.size()) { out += in[++k]; continue; }
            out += in[k];
        }
        return out;
    }
    return a;
}

static std::string substitute(const std::string& line, const std::vector<std::pair<std::string, std::string>>& params, bool cs) {
    std::string out;
    size_t n = line.size();
    char q = 0;
    for (size_t i = 0; i < n;) {
        char c = line[i];
        if (!q && c == ';' && i + 1 < n && line[i + 1] == ';') break;   // ;; macro comment
        if (!q && c == ';') { out += line.substr(i); break; }
        if (c == '\'' || c == '"') {
            if (!q) q = c; else if (q == c) q = 0;
            out += c; i++;
            continue;
        }
        if (!q && c == '&' && !(i + 1 < n && idStart(line[i + 1]))) { i++; continue; }   // a stray & disappears
        if (idStart(c) || (c == '&' && i + 1 < n && idStart(line[i + 1]))) {
            bool amp = c == '&';
            size_t s = amp ? i + 1 : i;
            size_t j = s;
            while (j < n && idChar(line[j])) j++;
            std::string w = line.substr(s, j - s);
            std::string wu = cs ? w : upper(w);
            const std::string* rep = nullptr;
            for (auto& p : params) if ((cs ? p.first : upper(p.first)) == wu) { rep = &p.second; break; }
            bool ampAfter = j < n && line[j] == '&';
            if (rep && (!q || amp || ampAfter)) {
                out += *rep;
                i = ampAfter ? j + 1 : j;
                continue;
            }
            if (amp) out += '&';
            out += w;
            i = j;
            continue;
        }
        if (isdigit((unsigned char)c)) {
            size_t j = i;
            while (j < n && isalnum((unsigned char)line[j])) j++;
            out += line.substr(i, j - i);
            i = j;
            continue;
        }
        out += c; i++;
    }
    return out;
}

void Assembler::startCapture(int kind, const std::string& label, const std::string& args) {
    capturing = true;
    captureDepth = 1;
    captureKind = kind;
    captureLabel = label;
    captureArgs = args;
    captureBody.clear();
}

void Assembler::finishCapture() {
    capturing = false;
    std::vector<std::string> body = captureBody;
    if (captureKind == 1) {
        Macro m;
        m.name = captureLabel;
        for (auto& a : splitArgs(captureArgs, false)) {
            if (trim(a).empty()) continue;
            Macro::Param p;
            std::string x = trim(a);
            size_t c = x.find(':');
            if (c != std::string::npos) {
                std::string attr = trim(x.substr(c + 1));
                p.name = trim(x.substr(0, c));
                std::string ua = upper(attr);
                if (ua == "REQ") p.req = true;
                else if (ua == "VARARG") p.vararg = true;
                else if (!attr.empty() && attr[0] == '=') p.def = argText(trim(attr.substr(1)));
            } else {
                // TASM / MASM 5 also separate parameters by blanks
                size_t sp = x.find_first_of(" \t");
                if (sp != std::string::npos) {
                    std::vector<std::string> more = splitArgs(x, true);
                    for (size_t k = 0; k + 1 < more.size(); k++) { Macro::Param q; q.name = more[k]; m.params.push_back(q); }
                    p.name = more.back();
                } else p.name = x;
            }
            m.params.push_back(p);
        }
        // LOCAL lines at the start of the body
        size_t k = 0;
        while (k < body.size()) {
            std::vector<Tok> t = lex(body[k]);
            if (t[0].t == 'e') { k++; continue; }
            if (t[0].t == 'i' && t[0].u == "LOCAL") {
                std::string r = body[k].substr(t[1].pos);
                for (auto& a : splitArgs(r, false)) if (!trim(a).empty()) m.locals.push_back(trim(a));
                k++;
                continue;
            }
            break;
        }
        m.body.assign(body.begin() + k, body.end());
        Sym* s = findSym(m.name);
        int idx = -1;
        if (s && s->kind == Sym::MACRO) idx = s->idx;
        s = defineSym(m.name, Sym::MACRO, true);
        s->redef = true;
        if (idx < 0) { macros.push_back(m); idx = (int)macros.size() - 1; }
        else macros[idx] = m;
        s->idx = idx;
        return;
    }
    Source src;
    src.kind = Source::REPEAT;
    if (captureKind == 2) {          // REPT n
        Val v = evalString(captureArgs);
        long long n = v.n;
        if (n < 0 || n > 100000) { error("Bad REPT count"); n = 0; }
        for (long long r = 0; r < n; r++) for (auto& l : body) src.lines.push_back(l);
    } else if (captureKind == 3 || captureKind == 4) {   // IRP / IRPC
        std::string a = captureArgs;
        size_t c = a.find(',');
        if (c == std::string::npos) { error("IRP needs a parameter and a list"); return; }
        std::string pname = trim(a.substr(0, c));
        std::string list = trim(a.substr(c + 1));
        std::vector<std::string> items;
        if (captureKind == 3) {
            std::string inner = list;
            if (inner.size() >= 2 && inner[0] == '<' && inner.back() == '>') inner = inner.substr(1, inner.size() - 2);
            items = splitArgs(inner, false);
            for (auto& it : items) it = argText(it);
        } else {
            std::string inner = list;
            if (inner.size() >= 2 && inner[0] == '<' && inner.back() == '>') inner = inner.substr(1, inner.size() - 2);
            for (char ch : inner) items.push_back(std::string(1, ch));
        }
        for (auto& it : items) {
            std::vector<std::pair<std::string, std::string>> ps = {{pname, it}};
            for (auto& l : body) src.lines.push_back(substitute(l, ps, opt.caseSensitive));
        }
    } else if (captureKind == 5) {   // WHILE
        src.kind = Source::WHILE;
        src.whileCond = captureArgs;
        src.lines = body;
        Val v = evalString(captureArgs);
        if (v.n == 0) return;
    }
    sources.push_back(src);
}

void Assembler::macroCall(int midx, const std::string& rest) {
    Macro& m = macros[midx];
    std::vector<std::string> args = splitArgs(rest, false);
    if (args.size() <= 1 && m.params.size() > 1) {
        std::vector<std::string> sp = splitArgs(rest, true);
        if (sp.size() > 1) args = sp;
    }
    std::vector<std::pair<std::string, std::string>> ps;
    for (size_t k = 0; k < m.params.size(); k++) {
        auto& p = m.params[k];
        std::string v;
        if (p.vararg) {
            for (size_t j = k; j < args.size(); j++) { if (j > k) v += ","; v += args[j]; }
        } else if (k < args.size()) v = argText(args[k]);
        if (trim(v).empty()) {
            if (p.req) error("Missing required macro argument " + p.name + " for " + m.name);
            v = p.def;
        }
        ps.push_back({p.name, v});
    }
    for (auto& l : m.locals) ps.push_back({l, strfmt("??%04X", localCounter++)});
    if (sources.size() > 200) fail("Macro expansion nested too deeply");
    Source src;
    src.kind = Source::MACRO;
    src.macroName = m.name;
    for (auto& l : m.body) src.lines.push_back(substitute(l, ps, opt.caseSensitive));
    sources.push_back(src);
}

// ------------------------------------------------------------------ conditionals
static std::string condArg(const std::string& s, size_t& k) {
    while (k < s.size() && isspace((unsigned char)s[k])) k++;
    std::string out;
    if (k < s.size() && s[k] == '<') {
        int depth = 0;
        size_t st = k;
        for (; k < s.size(); k++) {
            if (s[k] == '<') depth++;
            else if (s[k] == '>') { if (--depth == 0) { k++; break; } }
        }
        out = s.substr(st + 1, k - st - 2);
    } else {
        size_t st = k;
        while (k < s.size() && s[k] != ',' && s[k] != ';' && !isspace((unsigned char)s[k])) k++;
        out = s.substr(st, k - st);
    }
    while (k < s.size() && isspace((unsigned char)s[k])) k++;
    if (k < s.size() && s[k] == ',') k++;
    return out;
}

bool Assembler::condDirective(const std::string& u, std::vector<Tok>& t, size_t i, const std::string& line) {
    bool isIf = u.compare(0, 2, "IF") == 0 && (u == "IF" || u == "IFE" || u == "IFDEF" || u == "IFNDEF" || u == "IFB" ||
                u == "IFNB" || u == "IFIDN" || u == "IFIDNI" || u == "IFDIF" || u == "IFDIFI" || u == "IF1" || u == "IF2");
    bool isElseIf = u.compare(0, 6, "ELSEIF") == 0;
    bool isErr = u.compare(0, 4, ".ERR") == 0 || u.compare(0, 5, "ERRIF") == 0 || u == "ERR";
    if (!isIf && !isElseIf && u != "ELSE" && u != "ENDIF" && !isErr) return false;
    bool active = conds.empty() || conds.back().active;
    std::string rest = t[i].t == 'e' ? "" : line.substr(t[i].pos);
    auto test = [&](const std::string& kind) -> bool {
        if (kind == "" || kind == "E") {
            size_t k = i;
            Val v = expr(t, k);
            bool r = v.n != 0;
            return kind == "E" ? !r : r;
        }
        if (kind == "1") return true;
        if (kind == "2") return false;
        if (kind == "DEF" || kind == "NDEF") {
            bool d = false;
            if (t[i].t == 'i') {
                Sym* s = findSym(t[i].s);
                d = s && s->kind != Sym::UNDEF && s->pass == pass;
                if (!d) { int a, b; d = isRegName(t[i].u, &a, &b); }
            }
            return kind == "DEF" ? d : !d;
        }
        size_t k = 0;
        std::string a = condArg(rest, k);
        if (kind == "B") return trim(a).empty();
        if (kind == "NB") return !trim(a).empty();
        std::string b = condArg(rest, k);
        if (kind == "IDN") return a == b;
        if (kind == "IDNI") return upper(a) == upper(b);
        if (kind == "DIF") return a != b;
        if (kind == "DIFI") return upper(a) != upper(b);
        return false;
    };
    if (isErr) {
        if (!active) return true;
        std::string k = u[0] == '.' ? u.substr(4) : u.substr(u == "ERR" ? 3 : 5);
        bool fire;
        if (k.empty() || k == "1") fire = true;
        else if (k == "2") fire = false;
        else if (k == "E") fire = test("E");
        else if (k == "NZ") fire = !test("E");
        else fire = test(k);
        if (fire) {
            std::string msg = "Forced error";
            if (t[i].t != 'e') msg += ": " + trim(rest);
            error(msg);
        }
        return true;
    }
    if (isIf) {
        if (!active) { conds.push_back({false, true, false, false}); return true; }
        bool r = test(u.substr(2));
        conds.push_back({r, r, true, false});
        return true;
    }
    if (conds.empty()) { error(u + " without IF"); return true; }
    CondState& c = conds.back();
    if (u == "ENDIF") { conds.pop_back(); return true; }
    if (u == "ELSE") {
        if (c.seenElse) error("ELSE already seen");
        c.seenElse = true;
        c.active = c.parentActive && !c.done;
        c.done = true;
        return true;
    }
    // ELSEIFxx
    if (!c.parentActive || c.done) { c.active = false; return true; }
    bool r = test(u.substr(6));
    c.active = r;
    c.done = r;
    return true;
}

// ------------------------------------------------------------------ the directive dispatcher
bool Assembler::directive(const std::string& u, std::vector<Tok>& t, size_t i, const std::string& label, const std::string& line) {
    // ---- data
    if (dataDirective(u, t, i, label)) return true;
    {
        // TYPEDEF'd or record/struct types used as "name TYPE init"
        Sym* s = findSym(u);
        if (s && (s->kind == Sym::STRUCT) && s->pass == pass) {
            if (curStruct >= 0 || curSeg >= 0) return dataDirective(u, t, i, label);
        }
    }
    // ---- names
    if (u == "EQU" || u == "=" || u == "TEXTEQU" || u == "CATSTR" || u == "SUBSTR" || u == "SIZESTR" || u == "INSTR") {
        if (label.empty()) fail(u + " needs a name");
        std::string rest = restOf(line, t, i);
        if (u == "EQU" || u == "=") {
            if (u == "EQU" && !rest.empty() && rest[0] == '<' && rest.back() == '>') {
                Sym* s = findSym(label);
                if (s && s->pass == pass && s->kind != Sym::TEXT) fail("Symbol already defined: " + label);
                s = defineSym(label, Sym::TEXT, true); s->redef = true;
                s->text = argText(rest);
                return true;
            }
            size_t nErr = errors.size();
            Val v;
            bool ok = true;
            try {
                size_t k = i;
                v = expr(t, k);
                if (t[k].t != 'e') ok = false;
            } catch (StmtAbort&) { ok = false; }
            if (ok && (v.regKind || v.base >= 0 || v.index >= 0 || (v.isStr && v.str.size() > 2 && u == "EQU"))) ok = false;
            if (!ok) {
                errors.resize(nErr);
                if (u == "=") fail("Constant expression expected");
                Sym* s = defineSym(label, Sym::TEXT, true); s->redef = true;
                s->text = rest;
                return true;
            }
            Sym* old = findSym(label);
            if (u == "EQU" && old && old->pass == pass && old->kind == Sym::NUM && !old->redef && old->value != v.n) fail("Symbol already defined: " + label);
            if (u == "EQU" && old && old->pass == pass && old->kind == Sym::NUM && !old->redef) return true;
            Sym::Kind kind = v.isConst() && !v.isFloat && !v.sizeSet ? Sym::NUM : Sym::EQUADDR;
            if (v.undefined && v.rel == Val::OFF && v.sym && v.sym->kind == Sym::UNDEF) kind = Sym::NUM;
            Sym* s = defineSym(label, kind, true);
            bool wasRedef = s->redef;
            (void)wasRedef;
            s->redef = (u == "=");
            if (kind == Sym::NUM) {
                if (u == "EQU" && s->prevPass == pass - 1 && s->lastValue != v.n) changed = true;
                if (u == "EQU" && s->prevPass != pass - 1 && pass > 1 && s->prevPass >= 0) changed = true;
                s->value = v.n;
            } else {
                s->eq = v;
                if (v.sym && v.rel == Val::OFF) { s->type = v.size; }
            }
            if (v.undefined && u == "EQU") changed = true;
            return true;
        }
        if (u == "TEXTEQU" || u == "CATSTR") {
            std::string val;
            for (auto& a : splitArgs(rest, false)) {
                std::string x = trim(a);
                if (!x.empty() && x[0] == '<') val += argText(x);
                else if (!x.empty() && x[0] == '%') val += argText(x);
                else { Sym* s = findSym(x); if (s && s->kind == Sym::TEXT) val += s->text; else val += x; }
            }
            Sym* s = defineSym(label, Sym::TEXT, true); s->redef = true; s->text = val;
            return true;
        }
        std::vector<std::string> a = splitArgs(rest, false);
        auto textArg = [&](const std::string& x) -> std::string {
            std::string y = trim(x);
            if (!y.empty() && y[0] == '<') return argText(y);
            Sym* s = findSym(y);
            if (s && s->kind == Sym::TEXT) return s->text;
            return y;
        };
        if (u == "SIZESTR") {
            Sym* s = defineSym(label, Sym::NUM, true); s->redef = true;
            s->value = a.empty() ? 0 : (long long)textArg(a[0]).size();
            return true;
        }
        if (u == "SUBSTR") {
            if (a.size() < 2) fail("SUBSTR needs a string and a position");
            std::string txt = textArg(a[0]);
            long long p = evalString(a[1]).n;
            long long len = a.size() > 2 ? evalString(a[2]).n : (long long)txt.size() - p + 1;
            if (p < 1 || p > (long long)txt.size() + 1 || len < 0) fail("Bad SUBSTR position");
            Sym* s = defineSym(label, Sym::TEXT, true); s->redef = true; s->text = txt.substr(p - 1, len);
            return true;
        }
        // INSTR [start,] text, sub
        long long start = 1;
        size_t k = 0;
        if (a.size() == 3) { start = evalString(a[0]).n; k = 1; }
        if (a.size() < k + 2) fail("INSTR needs two strings");
        std::string txt = textArg(a[k]), sub = textArg(a[k + 1]);
        size_t f = start >= 1 ? txt.find(sub, start - 1) : std::string::npos;
        Sym* s = defineSym(label, Sym::NUM, true); s->redef = true; s->value = f == std::string::npos ? 0 : (long long)f + 1;
        return true;
    }
    if (u == "LABEL") {
        if (label.empty()) fail("LABEL needs a name");
        if (t[i].t != 'i') fail("Type expected");
        int sidx;
        int sz = typeSizeOf(t[i].u, &sidx);
        if (!sz) fail("Unknown type: " + t[i].s);
        if (curStruct >= 0) {
            Sym* f = defineSym(label, Sym::FIELD);
            f->value = structOffset; f->type = sz; f->structIdx = sidx; f->ownerStruct = curStruct; f->sizeAll = 0;
            return true;
        }
        defineLabel(label, sz, sz >= 0xFF00, sidx);
        return true;
    }
    if (u == "PROC") { if (label.empty()) fail("PROC needs a name"); procDirective(label, t, i); return true; }
    if (u == "ENDP") {
        if (procs.empty()) fail("ENDP without PROC");
        if (!label.empty() && upper(procs.back().sym->name) != upper(label) && !opt.caseSensitive)
            error("PROC/ENDP mismatch: " + label);
        endpDirective();
        return true;
    }
    if (u == "SEGMENT") {
        if (label.empty()) fail("SEGMENT needs a name");
        if (curStruct >= 0) fail("SEGMENT inside STRUC");
        int align = 16, combine = Chunk::C_PRIVATE;
        std::string cls;
        bool at = false; long long atv = 0;
        while (t[i].t != 'e') {
            if (t[i].t == 's') { cls = t[i].s; i++; continue; }
            std::string o = t[i].u;
            if (o == "BYTE") align = 1;
            else if (o == "WORD") align = 2;
            else if (o == "DWORD") align = 4;
            else if (o == "PARA") align = 16;
            else if (o == "PAGE") align = 256;
            else if (o == "PUBLIC" || o == "MEMORY") combine = Chunk::C_PUBLIC;
            else if (o == "STACK") combine = Chunk::C_STACK;
            else if (o == "COMMON") combine = Chunk::C_COMMON;
            else if (o == "PRIVATE") combine = Chunk::C_PRIVATE;
            else if (o == "USE16") {}
            else if (o == "USE32" || o == "FLAT") fail("32-bit segments are not supported");
            else if (o == "AT") { i++; at = true; atv = constExpr(t, i); continue; }
            else if (o == "READONLY" || o == "EXECUTE" || o == "ER" || o == "INFO" || o == "ALIAS") {}
            else fail("Unknown segment attribute: " + t[i].s);
            i++;
        }
        std::string uc = upper(cls);
        bool code = uc.size() >= 4 && uc.compare(uc.size() - 4, 4, "CODE") == 0;
        Sym* existing = findSym(label);
        bool reopen = existing && existing->kind == Sym::SEG && existing->pass == pass;
        simplifiedSeg = false;
        openSegment(label, cls, align, combine, "", code);
        if (code && !assumeSym[1]) assumeSym[1] = segs[curSeg].sym;     // MASM assumes CS for a code segment
        if (!reopen) {
            Segment& sg = segs[curSeg];
            sg.isAt = at; sg.atPara = (int)atv;
        }
        return true;
    }
    if (u == "ENDS") {
        if (curStruct >= 0) {
            StructDef& sd = structs[curStruct];
            if (!label.empty() && upper(label) != upper(sd.name)) error("STRUC/ENDS mismatch: " + label);
            sd.size = structOffset;
            if ((int)sd.init.size() < sd.size) sd.init.resize(sd.size, 0);
            if (!structStack.empty()) { curStruct = structStack.back(); structStack.pop_back(); }
            else curStruct = -1;
            return true;
        }
        if (curSeg < 0) fail("ENDS without SEGMENT");
        if (!label.empty() && upper(label) != upper(segs[curSeg].name)) error("Segment name mismatch: " + label);
        if (segStack.empty()) curSeg = -1;
        else { curSeg = segStack.back(); segStack.pop_back(); }
        return true;
    }
    if (u == "GROUP") {
        if (label.empty()) fail("GROUP needs a name");
        Sym* g = findSym(label);
        int gi = -1;
        for (size_t k = 0; k < groups.size(); k++) if (upper(groups[k].name) == upper(label)) gi = (int)k;
        if (gi < 0) { Group gr; gr.name = upper(label); groups.push_back(gr); gi = (int)groups.size() - 1; }
        if (!g || g->kind != Sym::GROUP || g->pass != pass) { g = defineSym(label, Sym::GROUP); g->idx = gi; groups[gi].sym = g; }
        while (t[i].t != 'e') {
            if (t[i].s == ",") { i++; continue; }
            if (t[i].t != 'i') fail("Segment name expected");
            std::string n = t[i].s;
            if (t[i].u == "SEG" ) { i++; continue; }
            groups[gi].members.push_back(n);
            for (auto& sg : segs) if (upper(sg.name) == upper(n)) sg.group = gi;
            i++;
        }
        return true;
    }
    if (u == "MACRO") {
        if (label.empty()) fail("MACRO needs a name");
        startCapture(1, label, restOf(line, t, i));
        return true;
    }
    if (u == "REPT" || u == "REPEAT") { startCapture(2, "", restOf(line, t, i)); return true; }
    if (u == "IRP" || u == "FOR") { startCapture(3, "", restOf(line, t, i)); return true; }
    if (u == "IRPC" || u == "FORC") { startCapture(4, "", restOf(line, t, i)); return true; }
    if (u == "WHILE") { startCapture(5, "", restOf(line, t, i)); return true; }
    if (u == "ENDM") { error("ENDM without MACRO/REPT"); return true; }
    if (u == "EXITM" || u == "GOTO") {
        for (auto it = sources.rbegin(); it != sources.rend(); ++it)
            if (it->kind != Source::FILE) { it->exitm = true; break; }
        return true;
    }
    if (u == "PURGE") {
        while (t[i].t == 'i') { Sym* s = findSym(t[i].s); if (s && s->kind == Sym::MACRO) s->kind = Sym::UNDEF; i++; if (t[i].s == ",") i++; }
        return true;
    }
    if (u == "STRUC" || u == "STRUCT" || u == "UNION") {
        if (label.empty()) fail(u + " needs a name");
        Sym* s = findSym(label);
        int idx = -1;
        if (s && s->kind == Sym::STRUCT) idx = s->idx;
        if (idx < 0) for (size_t k = 0; k < structs.size(); k++) if (upper(structs[k].name) == upper(label)) idx = (int)k;
        if (idx < 0) { StructDef sd; sd.name = label; structs.push_back(sd); idx = (int)structs.size() - 1; }
        s = defineSym(label, Sym::STRUCT);
        s->idx = idx;
        StructDef& sd = structs[idx];
        sd.fields.clear(); sd.init.clear(); sd.isUnion = u == "UNION";
        if (curStruct >= 0) structStack.push_back(curStruct);
        curStruct = idx;
        structOffset = 0;
        return true;
    }
    if (u == "RECORD") {
        if (label.empty()) fail("RECORD needs a name");
        Sym* s = findSym(label);
        int idx = -1;
        if (s && s->kind == Sym::RECORD) idx = s->idx;
        if (idx < 0) { RecordDef rd; rd.name = label; records.push_back(rd); idx = (int)records.size() - 1; }
        s = defineSym(label, Sym::RECORD);
        s->idx = idx;
        RecordDef& rd = records[idx];
        rd.fields.clear();
        std::vector<std::pair<std::string, std::pair<int, long long>>> fl;
        while (t[i].t == 'i') {
            std::string n = t[i].s;
            i++;
            if (t[i].s != ":") fail("':' expected in RECORD");
            i++;
            int w = (int)constExpr(t, i);
            long long def = 0;
            if (t[i].s == "=") { i++; def = constExpr(t, i); }
            fl.push_back({n, {w, def}});
            if (t[i].s == ",") { i++; continue; }
            break;
        }
        int total = 0;
        for (auto& f : fl) total += f.second.first;
        if (total > 16) error("Record wider than 16 bits");
        rd.width = total;
        int shift = total;
        for (auto& f : fl) {
            shift -= f.second.first;
            Sym* fs = defineSym(f.first, Sym::RFIELD);
            fs->recShift = shift; fs->recWidth = f.second.first; fs->recDefault = f.second.second;
            rd.fields.push_back(fs);
        }
        return true;
    }
    if (u == "TYPEDEF") {
        if (label.empty()) fail("TYPEDEF needs a name");
        std::string rest = restOf(line, t, i);
        std::string ty = upper(trim(rest));
        bool farData = model == 3 || model == 4 || model == 5;
        if (ty.compare(0, 3, "PTR") == 0 || ty.find(" PTR") != std::string::npos)
            ty = ty.compare(0, 3, "FAR") == 0 ? "DWORD" : ty.compare(0, 4, "NEAR") == 0 ? "WORD" : farData ? "DWORD" : "WORD";
        Sym* s = defineSym(label, Sym::TEXT, true); s->redef = true; s->text = ty;
        return true;
    }
    if (u == "PROTO") { return true; }
    if (u == "COMM") {
        bool far = false;
        int lng = lang;
        while (t[i].t == 'i') {
            if (t[i].u == "NEAR") { far = false; i++; continue; }
            if (t[i].u == "FAR") { far = true; i++; continue; }
            int l = langOf(t[i].u);
            if (l >= 0 && t[i + 1].s != ":") { lng = l; i++; continue; }
            std::string n = t[i].s;
            i++;
            if (t[i].s != ":") fail("':' expected");
            i++;
            int sidx;
            int sz = t[i].t == 'i' ? typeSizeOf(t[i].u, &sidx) : 0;
            if (!sz) fail("Type expected");
            i++;
            long long cnt = 1;
            if (t[i].s == ":") { i++; cnt = constExpr(t, i); }
            Sym* s = defineSym(n, Sym::COMM);
            s->type = sz; s->structIdx = sidx; s->sizeAll = (int)(sz * cnt); s->length = (int)cnt; s->value = far ? 1 : 0;
            s->linkName = linkNameFor(n, lng);
            if (t[i].s == ",") { i++; continue; }
            break;
        }
        return true;
    }
    if (!label.empty()) {
        Sym* s = findSym(u);
        if (s && s->kind == Sym::STRUCT) return dataDirective(u, t, i, label);
        return false;
    }

    // ---- directives without a name
    if (u == ".MODEL" || u == "MODEL") { setModel(t, i); return true; }
    if (u == ".CODE" || u == ".DATA" || u == ".DATA?" || u == ".CONST" || u == ".FARDATA" || u == ".FARDATA?" ||
        u == "CODESEG" || u == "DATASEG" || u == "UDATASEG" || u == "FARDATA" || u == "UFARDATA") {
        std::string arg = t[i].t == 'i' ? t[i].s : "";
        simplifiedSegment(u, arg);
        return true;
    }
    if (u == ".STACK" || (u == "STACK" && t[i].t == 'n')) {
        long long n = t[i].t == 'e' ? 1024 : constExpr(t, i);
        int saveSeg = curSeg;
        auto saveStack = segStack;
        bool saveSimp = simplifiedSeg;
        openSegment("STACK", "STACK", 16, Chunk::C_STACK, farStack ? "" : "DGROUP", false);
        reserve((int)n);
        curSeg = saveSeg; segStack = saveStack; simplifiedSeg = saveSimp;
        return true;
    }
    if (u == ".STARTUP" || u == "STARTUPCODE") {
        if (curSeg < 0) fail(".STARTUP outside a code segment");
        if (model == 0) {
            if (segs[curSeg].lc < 0x100 && segs[curSeg].lo < 0) { segs[curSeg].lc = 0x100; segs[curSeg].orgStart = true; }
            defineLabel("@Startup", SZ_NEAR, true);
            entrySeg = curSeg; entryOff = segs[curSeg].lc;
            return true;
        }
        defineLabel("@Startup", SZ_NEAR, true);
        entrySeg = curSeg; entryOff = segs[curSeg].lc;
        beginStmt();
        Sym* g = findSym("DGROUP");
        Val dg; dg.sym = g; dg.rel = Val::SEGV;
        emitB(0xBA); emitImm(dg, 2);          // mov dx, DGROUP
        emitB(0x8E); emitB(0xDA);             // mov ds, dx
        if (!farStack) {
            emitB(0x8C); emitB(0xD3);         // mov bx, ss
            emitB(0x2B); emitB(0xDA);         // sub bx, dx
            if (cpu >= CPU186) { emitB(0xC1); emitB(0xE3); emitB(4); }
            else for (int k = 0; k < 4; k++) { emitB(0xD1); emitB(0xE3); }   // shl bx, 1
            emitB(0xFA);                      // cli
            emitB(0x8E); emitB(0xD2);         // mov ss, dx
            emitB(0x03); emitB(0xE3);         // add sp, bx
            emitB(0xFB);                      // sti
        }
        endStmt();
        return true;
    }
    if (u == ".EXIT" || u == "EXITCODE") {
        beginStmt();
        if (t[i].t == 'e') { emitB(0xB4); emitB(0x4C); }
        else {
            size_t k = i;
            Val v = expr(t, k);
            if (v.isConst()) { emitB(0xB8); emitW((int)(0x4C00 + (v.n & 0xFF))); }
            else {
                // mov al, expr ; mov ah, 4Ch
                endStmt();
                std::vector<Tok> tt = lex("mov al," + restOf(line, t, i));
                instruction("MOV", tt, 0);
                beginStmt();
                emitB(0xB4); emitB(0x4C);
            }
        }
        emitB(0xCD); emitB(0x21);
        endStmt();
        return true;
    }
    if (u == ".8086" || u == "P8086") { cpu = CPU86; return true; }
    if (u == ".186" || u == "P186") { cpu = CPU186; return true; }
    if (u == ".286" || u == ".286C" || u == "P286" || u == "P286N") { cpu = CPU286; return true; }
    if (u == ".286P" || u == "P286P") { cpu = CPU286P; return true; }
    if (u == ".386" || u == ".386P" || u == ".486" || u == ".486P" || u == "P386" || u == "P386N" || u == "P386P" || u == "P486") {
        cpu = CPU386;
        warn("386 instructions are not supported; assembling as 286 code");
        return true;
    }
    if (u == ".8087" || u == "P8087") { fpu = 1; return true; }
    if (u == ".287" || u == "P287") { fpu = 2; return true; }
    if (u == ".387" || u == "P387") { fpu = 3; return true; }
    if (u == ".NO87" || u == "PNO87") { fpu = 0; return true; }
    if (u == "ASSUME") {
        while (t[i].t != 'e') {
            if (t[i].s == ",") { i++; continue; }
            if (t[i].t != 'i') fail("Segment register expected");
            if (t[i].u == "NOTHING") { for (auto& a : assumeSym) a = nullptr; i++; continue; }
            int r = sregNum(t[i].u);
            if (r < 0) {
                if (reg16Num(t[i].u) >= 0 || reg8Num(t[i].u) >= 0) {   // MASM 6 "assume bx:ptr x": ignore
                    i++;
                    while (t[i].t != 'e' && t[i].s != ",") i++;
                    continue;
                }
                fail("Segment register expected in ASSUME: " + t[i].s);
            }
            i++;
            if (t[i].s != ":") fail("':' expected in ASSUME");
            i++;
            if (t[i].t == 'i' && (t[i].u == "NOTHING" || t[i].u == "ERROR")) { assumeSym[r] = nullptr; i++; continue; }
            size_t k = i;
            Val v = expr(t, k);
            i = k;
            if (v.sym && (v.sym->kind == Sym::SEG || v.sym->kind == Sym::GROUP)) assumeSym[r] = v.sym;
            else if (v.sym && v.sym->kind == Sym::LABEL && v.sym->seg >= 0) assumeSym[r] = segs[v.sym->seg].sym;
            else if (v.sym && v.sym->kind == Sym::UNDEF) {
                // segment defined later in the file
                assumeSym[r] = v.sym;
            } else assumeSym[r] = nullptr;
        }
        return true;
    }
    if (u == "PUBLIC" || u == "PUBLICDLL" || u == "GLOBAL" || u == "EXTRN" || u == "EXTERN" || u == "EXTERNDEF") {
        bool isExt = u == "EXTRN" || u == "EXTERN";
        bool isGlobal = u == "GLOBAL" || u == "EXTERNDEF";
        int lng = lang;
        while (t[i].t != 'e') {
            if (t[i].s == ",") { i++; continue; }
            if (t[i].t != 'i') fail("Symbol name expected");
            int l = langOf(t[i].u);
            if (l >= 0 && t[i + 1].t == 'i') { lng = l; i++; continue; }
            std::string n = t[i].s;
            i++;
            int sz = 0, sidx = -1;
            long long cnt = 1;
            if (t[i].s == ":") {
                i++;
                if (t[i].t != 'i') fail("Type expected");
                if (t[i].u == "ABS") { sz = 0; i++; }
                else if (t[i].u == "PROC") { sz = (model == 2 || model == 4 || model == 5) ? SZ_FAR : SZ_NEAR; i++; }
                else {
                    std::string ty = t[i].u;
                    if (ty == "FAR" || ty == "NEAR") {
                        if (t[i + 1].t == 'i' && t[i + 1].u == "PTR") { sz = ty == "FAR" ? 4 : 2; i += 2; if (t[i].t == 'i' && t[i].s != ",") i++; goto typed; }
                    }
                    if (ty == "PTR") { sz = (model == 3 || model == 4 || model == 5) ? 4 : 2; i++; if (t[i].t == 'i') i++; goto typed; }
                    sz = typeSizeOf(ty, &sidx);
                    if (!sz) fail("Unknown type: " + t[i].s);
                    i++;
                }
            typed:
                if (t[i].s == ":") { i++; cnt = constExpr(t, i); }
            } else if (isExt) fail("Type expected for EXTRN " + n);
            Sym* s = lookup(n);
            if (isExt || (isGlobal && !(s->kind == Sym::LABEL && s->pass >= pass - 1) && s->kind != Sym::NUM && s->kind != Sym::EQUADDR)) {
                if (s->kind == Sym::LABEL && s->pass == pass) {
                    if (isExt) error("Symbol already defined: " + n);
                    s->isPublic = true; s->linkName = linkNameFor(n, lng);
                    continue;
                }
                if (!(s->kind == Sym::LABEL && s->pass == pass - 1 && isGlobal)) {
                    s = defineSym(n, Sym::EXTERN);
                    s->type = sz; s->structIdx = sidx; s->length = (int)cnt; s->sizeAll = (int)(sz * cnt);
                    s->seg = curSeg;
                    s->linkName = linkNameFor(n, lng);
                    s->isCode = sz == SZ_NEAR || sz == SZ_FAR;
                    if (isGlobal) s->isPublic = true;
                    continue;
                }
            }
            s->isPublic = true;
            s->linkName = linkNameFor(n, lng);
        }
        return true;
    }
    if (u == "END") {
        if (curStruct >= 0) error("Unterminated STRUC");
        if (t[i].t != 'e') {
            size_t k = i;
            Val v = expr(t, k);
            if (v.sym && v.sym->kind == Sym::LABEL) { entrySeg = v.sym->seg; entryOff = labelValue(v.sym) + v.n; }
            else if (v.sym && v.sym->kind == Sym::EXTERN) entryName = v.sym->linkName;
            else if (!v.undefined) error("Program entry point must be a label");
            else error("Undefined symbol: " + t[i].s);
        }
        ended = true;
        return true;
    }
    if (u == "ORG") {
        needSeg();
        size_t k = i;
        Val v = expr(t, k);
        long long off;
        if (v.isConst()) off = v.n;
        else if (v.rel == Val::OFF && v.sym && symSeg(v.sym) == curSeg) off = labelValue(v.sym) + v.n;
        else { error("ORG needs a constant or an address in the current segment"); return true; }
        Segment& sg = segs[curSeg];
        if (sg.lo < 0 && sg.lc == 0 && sg.relocs.empty()) sg.orgStart = true;
        sg.lc = (int)off;
        if (sg.lc > sg.size) sg.size = sg.lc;
        return true;
    }
    if (u == "EVEN" || u == "ALIGN" || u == "EVENDATA") {
        needSeg();
        long long n = 2;
        if (u == "ALIGN") n = t[i].t == 'e' ? 2 : constExpr(t, i);
        if (n <= 0 || (n & (n - 1))) { error("ALIGN needs a power of two"); return true; }
        Segment& sg = segs[curSeg];
        int pad = (int)((n - sg.lc % n) % n);
        if (!pad) return true;
        bool lastInit = sg.lc > 0 && sg.lc - 1 < (int)sg.init.size() && sg.init[sg.lc - 1];
        if (!lastInit && sg.lc > 0) { reserve(pad); return true; }   // after uninitialised data: no fill bytes
        beginStmt();
        if (sg.isCode) {
            // fill with instructions that do nothing, like MASM: 90 / 8B C0 / 2E 8B C0
            while (pad >= 3) { emitB(0x2E); emitB(0x8B); emitB(0xC0); pad -= 3; }
            if (pad == 2) { emitB(0x8B); emitB(0xC0); }
            else if (pad == 1) emitB(0x90);
        } else while (pad--) emitB(0);
        endStmt(false);
        return true;
    }
    if (u == "INCLUDE") {
        std::string rest = restOf(line, t, i);
        includeFile(rest);
        return true;
    }
    if (u == "INCLUDELIB") { includeLibs.push_back(restOf(line, t, i)); return true; }
    if (u == ".RADIX" || u == "RADIX") {
        int save = radix; radix = 10;
        std::vector<Tok> tt = lex(restOf(line, t, i));
        radix = save;
        if (tt[0].t != 'n' || (tt[0].v != 2 && tt[0].v != 8 && tt[0].v != 10 && tt[0].v != 16)) fail("Bad radix");
        radix = (int)tt[0].v;
        return true;
    }
    if (u == "%OUT" || u == "ECHO" || u == "DISPLAY") {
        std::string rest = restOf(line, t, i);
        if (u == "DISPLAY" && rest.size() >= 2 && (rest[0] == '"' || rest[0] == '\'')) rest = rest.substr(1, rest.size() - 2);
        messages.push_back(rest);
        return true;
    }
    if (u == "COMMENT") {
        std::string rest = t[i].t == 'e' ? "" : line.substr(t[i].pos);
        rest = trim(rest);
        if (rest.empty()) fail("COMMENT needs a delimiter");
        char d = rest[0];
        if (rest.find(d, 1) == std::string::npos) commentDelim = d;
        return true;
    }
    if (u == "ARG") { argsDirective(t, i, false); return true; }
    if (u == "LOCAL") { argsDirective(t, i, true); return true; }
    if (u == "USES") {
        if (procs.empty()) fail("USES outside a procedure");
        while (t[i].t == 'i') {
            int k, r;
            if (!isRegName(t[i].u, &k, &r) || (k != 2 && k != 3)) fail("Register expected in USES");
            procs.back().uses.push_back(k == 3 ? 8 + r : r);
            i++;
            if (t[i].s == ",") i++;
        }
        return true;
    }
    if (u == "DOSSEG" || u == ".DOSSEG") { dosseg = true; return true; }
    if (u == "IDEAL") fail("TASM IDEAL mode is not supported (use MASM mode)");
    if (u == "JUMPS") { jumps = true; return true; }
    if (u == "NOJUMPS") { jumps = true; return true; }   // out-of-range jumps are always extended
    if (u == "OPTION") {
        std::string rest = upper(restOf(line, t, i));
        if (rest.find("CASEMAP:NONE") != std::string::npos) opt.caseSensitive = true;
        if (rest.find("CASEMAP:ALL") != std::string::npos || rest.find("CASEMAP:NOTPUBLIC") != std::string::npos) opt.caseSensitive = false;
        return true;
    }
    static const char* ignored[] = {"TITLE", "SUBTTL", "PAGE", "NAME", ".LIST", ".XLIST", ".NOLIST", ".LALL", ".SALL",
        ".XALL", ".LISTALL", ".LISTIF", ".NOLISTIF", ".LISTMACRO", ".LISTMACROALL", ".NOLISTMACRO", ".CREF", ".XCREF",
        ".NOCREF", ".LFCOND", ".SFCOND", ".TFCOND", ".ALPHA", ".SEQ", "LOCALS", "NOLOCALS", "MASM", "MASM51", "NOMASM51",
        "QUIRKS", "SMART", "NOSMART", "WARN", "NOWARN", "MULTERRS", "NOMULTERRS", "EMUL", "NOEMUL", "VERSION", ".MSFLOAT",
        "SUBTITLE", ".PAGE", ".TITLE", "%LIST", "%NOLIST", "%CTLS", "%NOCTLS", "%MACS", "%NOMACS", "%SYMS", "%NOSYMS",
        "%TRUNC", "%NOTRUNC", "%PAGESIZE", "%TITLE", "%SUBTTL", "%BIN", "%TEXT", "%INCL", "%NOINCL", "%CONDS", "%NOCONDS",
        "%CREF", "%NOCREF", "%LINUM", "%DEPTH", "%PCNT", "%TABSIZE", "%PUSHLCTL", "%POPLCTL", "%NEWPAGE", "%XLIST",
        ".EXTERN", "PUBLICDLL", "SMALLSTACK", "LARGESTACK", nullptr};
    for (int k = 0; ignored[k]; k++) if (u == ignored[k]) return true;
    if (u.size() > 1 && u[0] == '%') return true;
    // structure instance without a name
    Sym* s = findSym(u);
    if (s && (s->kind == Sym::STRUCT || s->kind == Sym::RECORD) && s->pass == pass && curSeg >= 0) return dataDirective(u, t, i, "");
    return false;
}

} // namespace tasm
