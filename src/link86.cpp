// link86.cpp - linker producing DOS MZ executables (all models) and .COM files (tiny model)
#include "obj.h"
#include "ast.h"
#include <algorithm>
#include <functional>

// Init functions of the linked modules (library modules first), marking each one reachable.
std::vector<std::string> collectInits(std::vector<ObjModule*>& mods, const std::function<void(const std::string&)>& mark) {
    std::vector<ObjModule*> done;
    bool changed = true;
    while (changed) {
        changed = false;
        for (ObjModule* m : mods) {
            if (m->initFn.empty() || std::find(done.begin(), done.end(), m) != done.end()) continue;
            bool used = false;
            for (auto& c : m->chunks) if (c.marked) { used = true; break; }
            if (!used) continue;
            done.push_back(m);
            mark(m->initFn);
            changed = true;
        }
    }
    std::vector<std::string> r;
    for (ObjModule* m : mods) if (m->isLibrary && std::find(done.begin(), done.end(), m) != done.end()) r.push_back(m->initFn);
    for (ObjModule* m : mods) if (!m->isLibrary && std::find(done.begin(), done.end(), m) != done.end()) r.push_back(m->initFn);
    return r;
}

namespace {
struct SymDef { Chunk* chunk; int offset; ObjModule* mod; };
}

std::vector<uint8_t> linkExe(std::vector<ObjModule*>& mods, const std::string& entry, std::string* mapText, int stackSizeDefault) {
    std::map<std::string, SymDef> syms;
    // pass 1: definitions (user modules win over library modules)
    for (ObjModule* m : mods) {
        for (Chunk& c : m->chunks) {
            c.module = m->name;
            c.marked = false;
            for (auto& s : c.syms) {
                auto it = syms.find(s.first);
                if (it == syms.end()) { syms[s.first] = {&c, s.second, m}; continue; }
                SymDef& d = it->second;
                if (c.common && d.chunk->common) {
                    if (c.bssSize > d.chunk->bssSize) d.chunk->bssSize = c.bssSize;
                    continue;
                }
                if (c.common) continue;
                if (c.comdat && d.chunk->comdat) continue;          // identical template instance                       // existing real definition wins
                if (d.chunk->common) { d = {&c, s.second, m}; continue; }
                if (m->isLibrary && !d.mod->isLibrary) continue;      // user overrides library
                if (!m->isLibrary && d.mod->isLibrary) { d = {&c, s.second, m}; continue; }
                if (m->isLibrary && d.mod->isLibrary) continue;
                throw CompileError(strfmt("Linker Error: %s defined in module %s is duplicated in module %s",
                                          s.first.c_str(), d.mod->name.c_str(), m->name.c_str()));
            }
        }
    }
    // FIARQQ ... FJSRQQ: floating point emulator fixups in Microsoft / Borland object files.  The code
    // in such files is real 8087 code; with these symbols at 0 it stays 8087 code.
    auto isFpFixup = [](const std::string& s) {
        return s.size() == 6 && s[0] == 'F' && (s[1] == 'I' || s[1] == 'J') && s.compare(3, 3, "RQQ") == 0;
    };
    auto isSpecial = [&](const std::string& s) {
        return isFpFixup(s) || s == "DGROUP" || s == "_TEXT" || s == "STACK" || s == "__bss_start" || s == "__end" || s == "__edata" ||
               s.compare(0, 4, "SEG:") == 0 || s.compare(0, 4, "GRP:") == 0;
    };

    // pass 2: mark reachable chunks
    std::vector<Chunk*> work;
    std::vector<std::string> undefs;
    auto markSym = [&](const std::string& s, const std::string& from) {
        if (isSpecial(s)) return;
        auto it = syms.find(s);
        if (it == syms.end()) {
            std::string m = strfmt("Linker Error: Undefined symbol %s in module %s", s.c_str(), from.c_str());
            if (std::find(undefs.begin(), undefs.end(), m) == undefs.end()) undefs.push_back(m);
            return;
        }
        Chunk* c = it->second.chunk;
        if (!c->marked) { c->marked = true; work.push_back(c); }
    };
    markSym(entry, "startup");
    if (syms.count("__stklen") && entry == "__start") markSym("__stklen", "startup");
    auto drain = [&]() {
        for (;;) {
            while (!work.empty()) {
                Chunk* c = work.back(); work.pop_back();
                for (auto& r : c->relocs) markSym(r.sym, c->module);
            }
            // assembler and OMF modules are linked whole
            for (ObjModule* m : mods) {
                if (!m->wholeModule) continue;
                bool any = false;
                for (auto& c : m->chunks) if (c.marked) any = true;
                if (any) for (auto& c : m->chunks) if (!c.marked) { c.marked = true; work.push_back(&c); }
            }
            if (work.empty()) break;
        }
    };
    drain();
    if (!undefs.empty()) {
        // report every undefined symbol, like TLINK
        std::string all;
        for (size_t i = 0; i < undefs.size(); i++) all += (i ? "\n" : "") + undefs[i];
        throw CompileError(all);
    }
    // C++ static initialization: call the init function of every linked module that has one
    {
        std::vector<std::string> inits = collectInits(mods, [&](const std::string& s) { markSym(s, "startup"); drain(); });
        auto it = syms.find("__rcc_call_inits");
        if (it != syms.end() && !inits.empty()) {
            Asm a;
            for (auto& f : inits) { if (g_model.farCode) a.callFar(f); else a.call(f); }
            if (g_model.farCode) a.retf(); else a.ret();
            a.finish();
            it->second.chunk->bytes = a.b;
            it->second.chunk->relocs = a.relocs;
        }
    }

    // stack size: value of the (possibly user-overridden) _stklen variable
    int stackSize = stackSizeDefault;
    {
        auto it = syms.find("__stklen");
        if (it != syms.end() && it->second.chunk->sec == SEC_DATA && it->second.chunk->bytes.size() >= 2) {
            auto& b = it->second.chunk->bytes;
            stackSize = b[it->second.offset] | (b[it->second.offset + 1] << 8);
        }
        if (stackSize < 256) stackSize = 256;
        stackSize = (stackSize + 15) & ~15;
    }

    // pass 3: segments.  C modules give no segment names: they are derived from the section
    // and the memory model (_TEXT or MODULE_TEXT, _DATA and _BSS in DGROUP).  Assembler and
    // OMF modules name their segments, classes and groups.
    const bool tiny = g_model.tiny, farCode = g_model.farCode, farData = g_model.farData;
    struct Seg {
        std::string key, name, cls, group;
        int align = 16;
        std::vector<Chunk*> chunks;
        int start = 0, size = 0;        // byte position in the image, length
        int framePara = 0, frameOff = 0; // addressing frame (group base or the segment itself)
        int cat = 0, order = 0;
        bool bss = true;
    };
    std::vector<Seg> segs;
    std::map<std::string, int> segIndex;
    auto upper = [](std::string x) { for (auto& ch : x) ch = (char)toupper((unsigned char)ch); return x; };
    for (ObjModule* m : mods)
        for (Chunk& c : m->chunks) {
            if (!c.marked) continue;
            bool owner = false;
            for (auto& sy : c.syms) { auto it = syms.find(sy.first); if (it != syms.end() && it->second.chunk == &c) owner = true; }
            if (!owner && !c.syms.empty()) continue;
            std::string name = c.segName, cls = c.segClass, grp = c.group;
            if (name.empty()) {
                if (c.sec == SEC_CODE) {
                    // Borland names a module's code segment after the file: HELLO_TEXT
                    std::string stem = m->name.substr(0, m->name.rfind('.') == std::string::npos ? m->name.size() : m->name.rfind('.'));
                    name = (tiny || !farCode) ? "_TEXT" : stem + "_TEXT"; cls = "CODE"; grp = tiny ? "DGROUP" : "";
                }
                else if (c.sec == SEC_DATA) { name = "_DATA"; cls = "DATA"; grp = "DGROUP"; }
                else { name = "_BSS"; cls = "BSS"; grp = "DGROUP"; }
            }
            if (tiny && grp.empty()) grp = "DGROUP";
            std::string key = name + (c.combine == Chunk::C_PRIVATE ? "@" + m->name : std::string());
            auto it = segIndex.find(key);
            if (it == segIndex.end()) {
                Seg sg;
                sg.key = key; sg.name = name; sg.cls = upper(cls); sg.group = upper(grp);
                if (c.segAlign) sg.align = c.segAlign;
                else sg.align = sg.group.empty() ? 16 : 2;
                bool isCode = sg.cls.size() >= 4 && sg.cls.compare(sg.cls.size() - 4, 4, "CODE") == 0;
                bool isStack = sg.cls == "STACK" || c.combine == Chunk::C_STACK;
                bool isBss = sg.cls.find("BSS") != std::string::npos;
                if (tiny) sg.cat = isCode ? 0 : isStack ? 4 : isBss ? 3 : 2;
                else if (sg.group == "DGROUP") sg.cat = isStack ? 4 : isBss ? 3 : 2;
                else if (isCode) sg.cat = 0;
                else if (isStack) sg.cat = 5;
                else sg.cat = 1;
                sg.order = (int)segs.size();
                segIndex[key] = (int)segs.size();
                segs.push_back(sg);
                it = segIndex.find(key);
            }
            segs[it->second].chunks.push_back(&c);
            if (c.sec != SEC_BSS) segs[it->second].bss = false;
        }
    // order: code, far data (other groups kept together), DGROUP data, DGROUP BSS, DGROUP stack, stack
    std::vector<Seg*> order;
    for (auto& sg : segs) order.push_back(&sg);
    std::map<std::string, int> groupFirst;
    for (Seg* sg : order) if (!sg->group.empty() && !groupFirst.count(sg->group)) groupFirst[sg->group] = sg->order;
    bool cEntry = entry == "__start";
    bool dossegOrder = cEntry;
    for (ObjModule* m : mods) if (m->dosseg) for (auto& c : m->chunks) if (c.marked) { dossegOrder = true; break; }
    if (dossegOrder) {
        std::stable_sort(order.begin(), order.end(), [&](Seg* x, Seg* y) {
            if (x->cat != y->cat) return x->cat < y->cat;
            int gx = x->group.empty() ? x->order : groupFirst[x->group], gy = y->group.empty() ? y->order : groupFirst[y->group];
            if (gx != gy) return gx < gy;
            return x->order < y->order;
        });
    } else {
        // like TLINK without DOSSEG: segments in the order they first appear, those of one class together
        std::vector<std::string> classes;
        for (Seg* sg : order) if (std::find(classes.begin(), classes.end(), sg->cls) == classes.end()) classes.push_back(sg->cls);
        auto ci = [&](Seg* x) { return (int)(std::find(classes.begin(), classes.end(), x->cls) - classes.begin()); };
        std::stable_sort(order.begin(), order.end(), [&](Seg* x, Seg* y) {
            if (ci(x) != ci(y)) return ci(x) < ci(y);
            return x->order < y->order;
        });
    }
    // the startup code must come first in a .COM file; an assembler .COM program starts with ORG 100h itself
    int pos = tiny ? 0x100 : 0;
    if (tiny && !order.empty() && !order[0]->chunks.empty() && order[0]->chunks[0]->minOffset >= 0x100) pos = 0;
    std::map<std::string, int> groupBase;      // group -> paragraph
    std::map<std::string, std::string> groupLast;
    for (Seg* sg : order) {
        bool newFrame = sg->group.empty() || !groupBase.count(sg->group);
        if (newFrame) { if (pos % 16) pos += 16 - pos % 16; }
        else if (sg->align > 1 && pos % sg->align) pos += sg->align - pos % sg->align;
        if (!sg->group.empty() && newFrame) {
            groupBase[sg->group] = tiny ? 0 : pos / 16;
            // no object in DGROUP may have offset 0 (NULL); TLINK and Borland's startup do the same
            if (sg->group == "DGROUP" && !tiny && cEntry) pos += 16;
        }
        sg->start = pos;
        sg->framePara = sg->group.empty() ? pos / 16 : groupBase[sg->group];
        sg->frameOff = pos - sg->framePara * 16;
        int off = 0;
        for (Chunk* c : sg->chunks) {
            if (c->align > 1 && off % c->align) off += c->align - off % c->align;
            off += c->minOffset;          // ORG: the module's piece of the segment starts minOffset bytes earlier
            c->segPara = sg->framePara;
            c->base = sg->frameOff + off;
            off += c->size();
        }
        sg->size = off;
        pos += off;
        if (sg->frameOff + off > 0x10000)
            throw CompileError("Linker Error: " + (sg->group.empty() ? "Segment " + sg->name : "Group " + sg->group) + " exceeds 64K");
    }
    int dgroupPara = groupBase.count("DGROUP") ? groupBase["DGROUP"] : (pos + 15) / 16;
    if (!groupBase.count("DGROUP") && cEntry) { if (pos % 16) pos += 16 - pos % 16; pos += 16; }
    // DGROUP landmarks used by the startup code and the heap
    int dataOff = cEntry ? 16 : 0, bssStart = -1, bssEnd = cEntry ? 16 : 0;
    if (tiny) dataOff = bssEnd = 0x100;
    for (Seg* sg : order) {
        if (sg->group != "DGROUP") continue;
        int end = sg->frameOff + sg->size;
        if (sg->cat <= 2) { dataOff = std::max(dataOff, end); }
        else if (sg->cat == 3 && bssStart < 0) bssStart = sg->frameOff;
        bssEnd = std::max(bssEnd, end);
    }
    if (dataOff & 1) dataOff++;
    if (bssStart < 0) bssStart = dataOff;
    if (bssEnd & 1) bssEnd++;
    if (cEntry) {
        if (farData) {
            if (bssEnd > 0xFFF0) throw CompileError("Linker Error: Group DGROUP exceeds 64K");
        } else if (bssEnd + stackSize > 0xFFF0) {
            throw CompileError(tiny ? "Linker Error: Program too large for the tiny model (64K)" : "Linker Error: Group DGROUP exceeds 64K");
        }
    }
    int memTop = pos;                                   // end of all segments (bytes)
    int stackPara = (std::max(memTop, dgroupPara * 16 + bssEnd) + 15) / 16;

    // image: everything up to the last initialized byte
    int imageSize = 0;
    for (Seg* sg : order) if (!sg->bss) imageSize = std::max(imageSize, sg->start + sg->size);
    if (tiny && imageSize < 0x100) imageSize = 0x100;
    if (!tiny && cEntry && imageSize < dgroupPara * 16 + 16) imageSize = dgroupPara * 16 + 16;
    std::vector<uint8_t> image(imageSize, 0);
    for (Seg* sg : order)
        for (Chunk* c : sg->chunks)
            if (c->sec != SEC_BSS) {
                int at = c->segPara * 16 + c->base;
                if (at + (int)c->bytes.size() > imageSize) image.resize(at + c->bytes.size(), 0), imageSize = (int)image.size();
                std::copy(c->bytes.begin(), c->bytes.end(), image.begin() + at);
            }
    if (!tiny && groupBase.count("DGROUP") && cEntry) {
        static const char sig[] = "RetroC";
        for (int i = 0; i < 6; i++) image[dgroupPara * 16 + 4 + i] = (uint8_t)sig[i];
    }

    auto segParaOf = [&](const std::string& s, int* para) -> bool {
        // "SEG:name" / "GRP:name" / DGROUP / STACK / _TEXT
        std::string n = s;
        if (n.compare(0, 4, "SEG:") == 0) {
            n = n.substr(4);
            for (Seg* sg : order) if (sg->key == n || sg->name == n) { *para = sg->start / 16 - (sg->start % 16 ? 0 : 0); *para = sg->group.empty() ? sg->framePara : sg->framePara; return true; }
            *para = 0; return true;
        }
        if (n.compare(0, 4, "GRP:") == 0) { n = upper(n.substr(4)); *para = groupBase.count(n) ? groupBase[n] : 0; return true; }
        if (n == "DGROUP") { *para = dgroupPara; return true; }
        if (n == "STACK") { *para = stackPara; return true; }
        if (n == "_TEXT") { *para = 0; for (Seg* sg : order) if (sg->name == "_TEXT") { *para = sg->framePara; break; } return true; }
        return false;
    };
    auto symInfo = [&](const std::string& s, int* segPara, bool* isCode) -> int {
        *isCode = false;
        *segPara = dgroupPara;
        if (s == "__bss_start") return bssStart;
        if (isFpFixup(s)) return 0;
        if (s == "__end") return bssEnd;
        if (s == "__edata") return dataOff;
        if (s.compare(0, 4, "SEG:") == 0) {
            std::string n = s.substr(4);
            for (Seg* sg : order) if (sg->key == n || sg->name == n) { *segPara = sg->framePara; return sg->frameOff; }
        }
        SymDef& d = syms.find(s)->second;
        *isCode = d.chunk->sec == SEC_CODE;
        *segPara = d.chunk->segPara;
        return d.chunk->base + d.offset;
    };

    std::vector<std::pair<int, int>> mzRelocs;  // (offset, segment) of words to fix
    auto applyRelocs = [&](Chunk* c) {
        int chunkImage = c->segPara * 16 + c->base;
        for (auto& r : c->relocs) {
            int at = chunkImage + r.offset;
            int v;
            if (r.kind == R_SEG16) {
                if (tiny) throw CompileError("Linker Error: Segment fixup to " + r.sym + " in module " + c->module + " cannot be used in a .COM file (tiny model)");
                int sp = 0; bool ic;
                if (!segParaOf(r.sym, &sp)) symInfo(r.sym, &sp, &ic);
                v = sp + r.addend;
                mzRelocs.push_back({at & 0xF, at >> 4});
            } else {
                int sp; bool isCode;
                int t = symInfo(r.sym, &sp, &isCode);
                if (r.kind == R_ABS16) v = t + r.addend;
                else if (r.kind == R_LO8) { image[at] = (uint8_t)(t + r.addend); continue; }
                else if (r.kind == R_REL8) {
                    if (sp != c->segPara) throw CompileError("Linker Error: Fixup overflow in module " + c->module + ": short jump to " + r.sym + " in another segment");
                    int d = t - (c->base + r.offset + 1) + r.addend;
                    if (d < -128 || d > 127) throw CompileError("Linker Error: Fixup overflow in module " + c->module + ": short jump to " + r.sym + " out of range");
                    image[at] = (uint8_t)d;
                    continue;
                } else {
                    if (sp != c->segPara) throw CompileError("Linker Error: Fixup overflow in module " + c->module + ": near call to " + r.sym + " in another code segment (declare it far)");
                    v = t - (c->base + r.offset + 2) + r.addend;
                }
            }
            image[at] = (uint8_t)v;
            image[at + 1] = (uint8_t)(v >> 8);
        }
    };
    for (Seg* sg : order) for (Chunk* c : sg->chunks) if (c->sec != SEC_BSS) applyRelocs(c);

    int entrySeg; bool dummy;
    int entryIP = symInfo(entry, &entrySeg, &dummy);

    std::vector<uint8_t> exe;
    if (tiny) {
        if (entryIP != 0x100 || entrySeg != 0) throw CompileError("Linker Error: Tiny model entry point must be at 100h");
        exe.assign(image.begin() + 0x100, image.end());
    } else {
        int hdrSize = 0x1C + (int)mzRelocs.size() * 4;
        int hdrParas = (hdrSize + 15) / 16;
        if (hdrParas < 2) hdrParas = 2;
        int fileSize = hdrParas * 16 + imageSize;
        exe.assign(fileSize, 0);
        auto w16 = [&](int o, int v) { exe[o] = (uint8_t)v; exe[o + 1] = (uint8_t)(v >> 8); };
        exe[0] = 'M'; exe[1] = 'Z';
        w16(2, fileSize % 512);
        w16(4, (fileSize + 511) / 512);
        w16(6, (int)mzRelocs.size());
        w16(8, hdrParas);
        int memEnd;    // bytes needed beyond image start
        int ss, sp;
        Seg* stackSeg = nullptr;
        if (!cEntry) for (Seg* sg : order) if (sg->cat == 4 || sg->cat == 5) { stackSeg = sg; break; }
        if (stackSeg) {
            ss = stackSeg->framePara; sp = stackSeg->frameOff + stackSeg->size;
            memEnd = std::max(memTop, ss * 16 + sp);
        } else if (farData || !cEntry) { ss = stackPara; sp = stackSize; memEnd = stackPara * 16 + stackSize; }
        else { ss = dgroupPara; sp = 0xFFFE; memEnd = dgroupPara * 16 + 0x10000; }
        w16(0x0A, std::max(0, (memEnd - imageSize + 15) / 16));
        w16(0x0C, 0xFFFF);
        w16(0x0E, ss);
        w16(0x10, sp);
        w16(0x12, 0);
        w16(0x14, entryIP);
        w16(0x16, entrySeg);
        w16(0x18, 0x1C);
        w16(0x1A, 0);
        for (size_t i = 0; i < mzRelocs.size(); i++) {
            w16(0x1C + (int)i * 4, mzRelocs[i].first);
            w16(0x1C + (int)i * 4 + 2, mzRelocs[i].second);
        }
        std::copy(image.begin(), image.end(), exe.begin() + hdrParas * 16);
    }

    if (mapText) {
        std::string& s = *mapText;
        s += strfmt(" Memory model: %s\n\n", g_model.name);
        s += " Start  Stop   Length Name               Class\n\n";
        for (Seg* sg : order)
            s += strfmt(" %05XH %05XH %05XH %-18s %s\n", sg->start, sg->start + (sg->size ? sg->size - 1 : 0), sg->size, sg->name.c_str(), sg->cls.c_str());
        if (cEntry && farData) s += strfmt(" %05XH %05XH %05XH _STACK             STACK\n", stackPara * 16, stackPara * 16 + stackSize - 1, stackSize);
        if (!groupBase.empty()) {
            s += "\n Origin   Group\n";
            for (auto& g : groupBase) s += strfmt(" %04X:0   %s\n", g.second, g.first.c_str());
        }
        s += "\n  Address         Publics by Value\n\n";
        std::vector<std::pair<long, std::string>> list;
        for (auto& kv : syms) {
            if (!kv.second.chunk->marked || kv.first[0] == '@' || kv.first.find('$') != std::string::npos) continue;
            int sp; bool ic;
            int v = symInfo(kv.first, &sp, &ic);
            list.push_back({((long)sp << 16) + v, kv.first});
        }
        std::sort(list.begin(), list.end());
        for (auto& p : list) s += strfmt(" %04lX:%04lX       %s\n", p.first >> 16, p.first & 0xFFFF, p.second.c_str());
        s += strfmt("\nProgram entry point at %04X:%04X\n", entrySeg, entryIP);
    }
    return exe;
}
