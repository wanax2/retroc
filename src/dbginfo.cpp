// dbginfo.cpp - debug information for the IDE debugger (rcc -v writes NAME.RDB next to the program)
//
// NAME.RDB is a text file, one record per line, fields separated by tabs:
//   RDB1 <dos|win64> <model or i16/i32>
//   F <file#> <path>                                   source file
//   T <type#> <S|U> <size> <tag>                       structure / union
//   M <type#> <name> <offset> <bitoffset> <bitwidth> <type>   member
//   E <type#> <tag>      V <type#> <name> <value>      enumeration and its constants
//   G <name> <address> <type>                          global variable
//   P <name> <start> <end> <file#> <line> <endline> <flags>   function (flags: n near, f far, a assembler, i interrupt,
//                                                      s assembler code outside procedures: a whole segment)
//   L <name> <frame offset> <type> <p|l|r>             parameter / local / by-reference parameter of the last P
//   X <address> <file#> <line>                         first instruction of a source line
// Addresses are SSSS:OOOO (segment relative to the load image) for DOS and hexadecimal RVAs for Windows.
// Types: v void, c/C char, i<n>/u<n> integers, b bool, f4 f8 f10, e<#> enum, t<#> struct,
//        p<size>:<type> pointer (h4: huge), a<count>:<type> array, F function.
#include "ast.h"
#include "obj.h"
#include <filesystem>
#include <algorithm>

bool g_debugInfo = false;

DbgFunc makeDbgFunc(Obj* f, int size, bool far) {
    DbgFunc d;
    d.name = f->name;
    d.file = f->loc.file;
    d.line = f->loc.line;
    d.endLine = f->endLoc.line ? f->endLoc.line : f->loc.line;
    d.far = far;
    d.interrupt = f->ty->isInterrupt;
    d.size = size;
    for (Obj* p : f->params) d.vars.push_back({p->name, p->offset, p->ty, true, false, ""});
    for (Obj* v : f->locals) {
        if (v->isParam || v == f->structRetPtr || v->name.empty() || v->isPseudoReg) continue;
        d.vars.push_back({v->name, v->offset, v->ty, false, false, ""});
    }
    return d;
}

namespace {

struct TypeTable {
    std::map<Type*, int> ids;
    std::vector<Type*> order;
    int id(Type* t) {
        auto it = ids.find(t);
        if (it != ids.end()) return it->second;
        int n = (int)order.size() + 1;
        ids[t] = n;
        order.push_back(t);
        return n;
    }
    std::string str(Type* t, int depth = 0) {
        if (!t) return "v";
        if (depth > 20) return "v";
        switch (t->kind) {
        case TY_VOID: return "v";
        case TY_CHAR: return t->isBool ? "b" : t->isUnsigned ? "C" : "c";
        case TY_SHORT: case TY_INT: case TY_LONG: case TY_LLONG:
            if (t->isBool) return "b";
            return strfmt("%c%d", t->isUnsigned ? 'u' : 'i', t->size);
        case TY_FLOAT: return "f4";
        case TY_DOUBLE: return "f8";
        case TY_LDOUBLE: return strfmt("f%d", t->size >= 10 ? 10 : 8);
        case TY_ENUM: return strfmt("e%d", id(t));
        case TY_PTR:
            if (t->base && t->base->kind == TY_FUNC) return strfmt("p%d:F", t->size);
            return strfmt("%c%d:", t->pm == PM_HUGE ? 'h' : 'p', t->size) + str(t->base, depth + 1);
        case TY_ARRAY: return strfmt("a%d:", t->arrayLen < 0 ? 0 : t->arrayLen) + str(t->base, depth + 1);
        case TY_STRUCT: case TY_UNION: return strfmt("t%d", id(t));
        case TY_FUNC: return "F";
        }
        return "v";
    }
};

std::string clean(const std::string& s) {
    std::string r = s;
    for (auto& c : r) if (c == '\t' || c == '\n' || c == '\r') c = ' ';
    return r;
}

} // namespace

bool writeDebugInfo(const std::string& path, std::vector<ObjModule*>& mods, bool win64, std::string* err) {
    std::string out;
    out += strfmt("RDB1\t%s\t%s\n", win64 ? "win64" : "dos", win64 ? (g_target.intSize == 4 ? "i32" : "i16") : g_model.name);
    std::map<const std::string*, int> fileIds;
    std::vector<std::string> files;
    auto fileId = [&](const std::string* f) {
        if (!f) return 0;
        auto it = fileIds.find(f);
        if (it != fileIds.end()) return it->second;
        std::error_code ec;
        std::string abs = std::filesystem::absolute(*f, ec).lexically_normal().string();
        if (ec) abs = *f;
        // the same file reached through two spellings gets one number
        for (size_t k = 0; k < files.size(); k++) if (files[k] == abs) { fileIds[f] = (int)k + 1; return (int)k + 1; }
        files.push_back(abs);
        fileIds[f] = (int)files.size();
        return (int)files.size();
    };
    auto addr = [&](const Chunk* c, long off) -> std::string {
        if (win64) return strfmt("%lX", c->rva + off);
        return strfmt("%04X:%04X", c->segPara & 0xFFFF, (int)((c->base + off) & 0xFFFF));
    };
    TypeTable tt;
    std::string body;
    struct LineRec { long key; std::string a; int file, line; };
    std::vector<LineRec> lines;
    for (ObjModule* m : mods)
        for (Chunk& c : m->chunks) {
            if (!c.marked || !c.dbg) continue;
            if (win64 && c.rva < 0) continue;
            // a common symbol (tentative definition) may have been merged into another chunk
            if (!c.syms.empty()) {
                bool owner = true;
                for (ObjModule* m2 : mods) for (Chunk& c2 : m2->chunks)
                    if (&c2 != &c && c2.marked && !c2.syms.empty() && c2.syms[0].first == c.syms[0].first && c.common && !c2.common) owner = false;
                if (!owner) continue;
            }
            long chunkKey = win64 ? c.rva : (long)c.segPara * 16 + c.base;
            for (auto& g : c.dbg->globals)
                body += strfmt("G\t%s\t%s\t%s\n", clean(g.name).c_str(), addr(&c, g.offset).c_str(), g.asmType.empty() ? tt.str(g.ty).c_str() : g.asmType.c_str());
            for (auto& f : c.dbg->funcs) {
                long size = f.size ? f.size : c.size() - f.offset;
                std::string flags = f.far ? "f" : "n";
                if (f.isAsm) flags += "a";
                if (f.interrupt) flags += "i";
                if (f.isSegment) flags += "s";
                body += strfmt("P\t%s\t%s\t%s\t%d\t%d\t%d\t%s\n", clean(f.name).c_str(), addr(&c, f.offset).c_str(), addr(&c, f.offset + size).c_str(),
                               fileId(f.file), f.line, f.endLine, flags.c_str());
                for (auto& v : f.vars)
                    body += strfmt("L\t%s\t%d\t%s\t%c\n", clean(v.name).c_str(), v.offset, v.asmType.empty() ? tt.str(v.ty).c_str() : v.asmType.c_str(),
                                   v.byRef ? 'r' : v.isParam ? 'p' : 'l');
            }
            for (auto& l : c.dbg->lines) lines.push_back({chunkKey + l.offset, addr(&c, l.offset), fileId(l.file), l.line});
        }
    // type definitions (may grow while being written: members refer to more types)
    std::string types;
    for (size_t k = 0; k < tt.order.size(); k++) {
        Type* t = tt.order[k];
        int id = (int)k + 1;
        if (t->kind == TY_ENUM) {
            types += strfmt("E\t%d\t%s\n", id, clean(t->tag).c_str());
            continue;
        }
        types += strfmt("T\t%d\t%c\t%d\t%s\n", id, t->kind == TY_UNION ? 'U' : 'S', t->size, clean(t->tag).c_str());
        for (auto& mb : t->members) {
            if (mb.name.empty() && !mb.isBase) continue;
            std::string ts = tt.str(mb.ty);
            types += strfmt("M\t%d\t%s\t%d\t%d\t%d\t%s\n", id, mb.isBase ? (mb.ty && mb.ty->cls ? ("<" + mb.ty->cls->name + ">").c_str() : "<base>") : clean(mb.name).c_str(),
                            mb.offset, mb.bitWidth >= 0 ? mb.bitOffset : 0, mb.bitWidth, ts.c_str());
        }
    }
    for (size_t k = 0; k < files.size(); k++) out += strfmt("F\t%d\t%s\n", (int)k + 1, clean(files[k]).c_str());
    out += types;
    out += body;
    std::stable_sort(lines.begin(), lines.end(), [](const LineRec& a, const LineRec& b) { return a.key < b.key; });
    for (auto& l : lines) out += strfmt("X\t%s\t%d\t%d\n", l.a.c_str(), l.file, l.line);
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) { if (err) *err = "can't create " + path; return false; }
    fwrite(out.data(), 1, out.size(), f);
    fclose(f);
    return true;
}
