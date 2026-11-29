// omf.cpp - Intel/Microsoft OMF object modules: reading .OBJ and .LIB files, writing .OBJ files
#include "obj.h"
#include "omf.h"
#include <algorithm>
#include <functional>

namespace {

struct Reader {
    const std::vector<uint8_t>& d;
    size_t p, end;
    std::string file;
    Reader(const std::vector<uint8_t>& data, size_t from, size_t to, const std::string& f) : d(data), p(from), end(to), file(f) {}
    [[noreturn]] void bad(const std::string& m) { throw CompileError("Fatal: " + file + ": bad object file (" + m + ")"); }
    int u8() { if (p >= end) bad("record too short"); return d[p++]; }
    int u16() { int a = u8(); return a | (u8() << 8); }
    long u32() { long a = u16(); return a | ((long)u16() << 16); }
    int index() { int a = u8(); if (a & 0x80) a = ((a & 0x7F) << 8) | u8(); return a; }
    std::string name() { int n = u8(); std::string s; for (int i = 0; i < n; i++) s += (char)u8(); return s; }
    bool more() const { return p < end; }
};

struct SegInfo {
    std::string name, cls;
    int chunk = -1;           // index into module chunks (-1: absolute segment)
    long length = 0;
    bool absolute = false; int frame = 0;
    bool hasData = false;
    std::vector<uint8_t> data;
    std::string group;
};

struct Thread { int method = 0; int index = 0; bool set = false; };

static long comdefLen(Reader& r) {
    int b = r.u8();
    if (b <= 0x80) return b;
    if (b == 0x81) return r.u16();
    if (b == 0x84) { long v = r.u16(); return v | ((long)r.u8() << 16); }
    if (b == 0x88) return r.u32();
    r.bad("communal length");
}

// One module starting at 'pos'.  Returns the position after its MODEND.
static size_t readModule(const std::vector<uint8_t>& d, size_t pos, const std::string& file, bool isLib, ObjModule*& out) {
    ObjModule* m = new ObjModule();
    m->wholeModule = true;
    m->isLibrary = isLib;
    std::vector<std::string> lnames(1);
    std::vector<SegInfo> segs(1);
    std::vector<std::pair<std::string, std::vector<int>>> grps(1);
    std::vector<std::string> exts(1);
    struct Pub { std::string name; int seg; long off; };
    std::vector<Pub> pubs;
    struct Fix { int seg; long off; RelKind kind; std::string target; int targetSeg; long disp; bool addExisting; };
    std::vector<Fix> fixes;
    std::vector<std::pair<std::string, std::pair<long, bool>>> commons;   // name, size, far
    Thread frameT[4], targetT[4];
    int lastSeg = -1; long lastOff = 0;
    std::string modName;
    std::string uid = strfmt("%s@%zx", toUpper(baseName(file)).c_str(), pos);
    bool done = false;
    struct Entry { bool set = false; int seg = 0; long off = 0; std::string ext; } entry;
    while (!done) {
        if (pos + 3 > d.size()) throw CompileError("Fatal: " + file + ": unexpected end of object file");
        int type = d[pos];
        int len = d[pos + 1] | (d[pos + 2] << 8);
        size_t recEnd = pos + 3 + len;
        if (recEnd > d.size()) throw CompileError("Fatal: " + file + ": truncated object record");
        Reader r(d, pos + 3, recEnd - 1, file);    // without the checksum byte
        bool is32 = type & 1;
        switch (type & ~1) {
        case 0x80: case 0x82:          // THEADR / LHEADR
            modName = r.name();
            break;
        case 0x88: break;              // COMENT
        case 0x96: case 0xCA:          // LNAMES / LLNAMES
            while (r.more()) lnames.push_back(r.name());
            break;
        case 0x98: {                   // SEGDEF
            int acbp = r.u8();
            SegInfo s;
            int a = acbp >> 5, c = (acbp >> 2) & 7;
            if (a == 0) { s.absolute = true; s.frame = r.u16(); r.u8(); }
            s.length = is32 ? r.u32() : r.u16();
            if ((acbp & 2) && !is32) s.length = 0x10000;
            int ni = r.index(), ci = r.index(); r.index();
            s.name = ni < (int)lnames.size() ? lnames[ni] : "";
            s.cls = ci < (int)lnames.size() ? lnames[ci] : "";
            if (!s.absolute) {
                Chunk ch;
                ch.segName = s.name; ch.segClass = s.cls;
                ch.segAlign = a == 1 ? 1 : a == 2 ? 2 : a == 3 ? 16 : a == 4 ? 256 : a == 5 ? 4 : 16;
                ch.combine = c == 0 ? Chunk::C_PRIVATE : c == 5 ? Chunk::C_STACK : c == 6 ? Chunk::C_COMMON : Chunk::C_PUBLIC;
                std::string u = toUpper(s.cls);
                ch.sec = u.size() >= 4 && u.compare(u.size() - 4, 4, "CODE") == 0 ? SEC_CODE : SEC_DATA;
                s.chunk = (int)m->chunks.size();
                m->chunks.push_back(ch);
            }
            segs.push_back(s);
            break;
        }
        case 0x9A: {                   // GRPDEF
            int ni = r.index();
            std::vector<int> mem;
            while (r.more()) { int t = r.u8(); int si = r.index(); if (t == 0xFF) mem.push_back(si); }
            std::string gn = ni < (int)lnames.size() ? lnames[ni] : "";
            for (int si : mem) if (si > 0 && si < (int)segs.size()) segs[si].group = gn;
            grps.push_back({gn, mem});
            break;
        }
        case 0x8C: case 0xB4:          // EXTDEF / LEXTDEF
            while (r.more()) {
                std::string n = r.name(); r.index();
                exts.push_back((type & ~1) == 0xB4 ? uid + "$" + n : n);
            }
            break;
        case 0xBC:                     // CEXTDEF (COMDAT external)
            while (r.more()) { int ni = r.index(); r.index(); exts.push_back(ni < (int)lnames.size() ? lnames[ni] : ""); }
            break;
        case 0xB0: case 0xB8:          // COMDEF / LCOMDEF
            while (r.more()) {
                std::string n = r.name(); r.index();
                if ((type & ~1) == 0xB8) n = uid + "$" + n;
                int dt = r.u8();
                long size;
                bool far = dt == 0x61;
                if (far) { long cnt = comdefLen(r); long el = comdefLen(r); size = cnt * el; }
                else size = comdefLen(r);
                exts.push_back(n);
                commons.push_back({n, {size, far}});
            }
            break;
        case 0x90: case 0xB6: {        // PUBDEF / LPUBDEF
            int gi = r.index(); int si = r.index();
            (void)gi;
            int frame = 0;
            if (si == 0) frame = r.u16();
            while (r.more()) {
                std::string n = r.name();
                long off = is32 ? r.u32() : r.u16();
                r.index();
                if ((type & ~1) == 0xB6) n = uid + "$" + n;
                if (si == 0) {
                    // absolute public: an address frame:offset - kept as a constant word for C code
                    Pub p; p.name = n; p.seg = -(frame + 1); p.off = off; pubs.push_back(p);
                } else pubs.push_back({n, si, off});
            }
            break;
        }
        case 0xA0: case 0xA2: {        // LEDATA / LIDATA
            int si = r.index();
            long off = is32 ? r.u32() : r.u16();
            if (si <= 0 || si >= (int)segs.size()) r.bad("data for an unknown segment");
            SegInfo& s = segs[si];
            std::vector<uint8_t> bytes;
            if ((type & ~1) == 0xA0) { while (r.more()) bytes.push_back((uint8_t)r.u8()); }
            else {
                std::function<void(std::vector<uint8_t>&)> block = [&](std::vector<uint8_t>& o) {
                    long rep = is32 ? r.u32() : r.u16();
                    int cnt = r.u16();
                    std::vector<uint8_t> one;
                    if (cnt == 0) { int n = r.u8(); for (int k = 0; k < n; k++) one.push_back((uint8_t)r.u8()); }
                    else for (int k = 0; k < cnt; k++) block(one);
                    for (long k = 0; k < rep; k++) o.insert(o.end(), one.begin(), one.end());
                };
                while (r.more()) block(bytes);
            }
            if ((long)s.data.size() < off + (long)bytes.size()) s.data.resize(off + bytes.size(), 0);
            std::copy(bytes.begin(), bytes.end(), s.data.begin() + off);
            s.hasData = true;
            lastSeg = si; lastOff = off;
            break;
        }
        case 0x9C: {                   // FIXUPP
            while (r.more()) {
                int b = r.u8();
                if (!(b & 0x80)) {
                    // THREAD
                    int method = (b >> 2) & 7, num = b & 3;
                    int idx = 0;
                    if (b & 0x40) { if (method < 3) idx = r.index(); frameT[num] = {method, idx, true}; }
                    else { if (method < 4) idx = r.index(); targetT[num] = {method & 3, idx, true}; }
                    continue;
                }
                int locat = (b << 8) | r.u8();
                bool segRel = (locat >> 14) & 1;
                int loc = (locat >> 10) & 0xF;
                int dataOff = locat & 0x3FF;
                int fd = r.u8();
                int fmethod, fidx = 0;
                if (fd & 0x80) { Thread& t = frameT[(fd >> 4) & 3]; fmethod = t.method; fidx = t.index; }
                else { fmethod = (fd >> 4) & 7; if (fmethod < 3) fidx = r.index(); }
                (void)fmethod; (void)fidx;
                int tmethod, tidx;
                if (fd & 0x08) { Thread& t = targetT[fd & 3]; tmethod = t.method; tidx = t.index; }
                else { tmethod = fd & 3; tidx = r.index(); }
                long disp = 0;
                if (!(fd & 0x04)) disp = is32 ? r.u32() : r.u16();
                if (lastSeg < 0) r.bad("fixup without data");
                Fix f;
                f.seg = lastSeg; f.off = lastOff + dataOff; f.disp = disp; f.targetSeg = -1; f.addExisting = true;
                if (tmethod == 0) {
                    if (tidx <= 0 || tidx >= (int)segs.size()) r.bad("fixup to an unknown segment");
                    f.targetSeg = tidx;
                } else if (tmethod == 1) {
                    f.target = "GRP:" + toUpper(tidx < (int)grps.size() ? grps[tidx].first : "");
                } else if (tmethod == 2) {
                    if (tidx <= 0 || tidx >= (int)exts.size()) r.bad("fixup to an unknown external");
                    f.target = exts[tidx];
                } else r.bad("unsupported fixup target");
                switch (loc) {
                case 0: f.kind = segRel ? R_LO8 : R_REL8; break;
                case 1: case 5: f.kind = segRel ? R_ABS16 : R_REL16; break;
                case 2: f.kind = R_SEG16; break;
                case 3: {
                    f.kind = R_ABS16; fixes.push_back(f);
                    Fix g = f; g.off += 2; g.kind = R_SEG16; g.disp = 0; fixes.push_back(g);
                    continue;
                }
                default:
                    throw CompileError(strfmt("Fatal: %s: unsupported fixup type %d (32-bit or high byte)", file.c_str(), loc));
                }
                fixes.push_back(f);
            }
            break;
        }
        case 0x8A: {                   // MODEND
            int mt = r.u8();
            if ((mt & 0xC0) == 0xC0) {
                int fd = r.u8();
                int fm = (fd >> 4) & 7;
                if (!(fd & 0x80) && fm < 3) r.index();
                int tm = fd & 3; int ti = r.index();
                long disp = 0;
                if (!(fd & 0x04)) disp = is32 ? r.u32() : r.u16();
                entry.set = true;
                if (tm == 0) { entry.seg = ti; entry.off = disp; }
                else if (tm == 2 && ti > 0 && ti < (int)exts.size()) entry.ext = exts[ti];
            }
            done = true;
            break;
        }
        case 0x8E: case 0x94: case 0xC4: case 0xCC: case 0xCE: case 0xF0: case 0xF1:
            break;                     // TYPDEF, LINNUM, LINSYM, VERNUM, VENDEXT: ignored
        case 0xC2:
            throw CompileError("Fatal: " + file + ": COMDAT records are not supported");
        case 0xB2: case 0xC8:
            throw CompileError("Fatal: " + file + ": BAKPAT records are not supported");
        default:
            throw CompileError(strfmt("Fatal: %s: unknown object record %02Xh", file.c_str(), type));
        }
        pos = recEnd;
    }
    // build chunks
    std::string anchorBase = uid + "$S";
    for (size_t si = 1; si < segs.size(); si++) {
        SegInfo& s = segs[si];
        if (s.chunk < 0) continue;
        Chunk& c = m->chunks[s.chunk];
        c.group = toUpper(s.group);
        if (s.hasData) {
            c.bytes = s.data;
            if ((long)c.bytes.size() < s.length) c.bytes.resize(s.length, 0);
        } else {
            c.sec = SEC_BSS;
            c.bssSize = (int)s.length;
        }
        c.syms.push_back({anchorBase + std::to_string(si), 0});
    }
    for (auto& p : pubs) {
        if (p.seg < 0) {
            // absolute symbol: a word holding the offset
            Chunk c; c.sec = SEC_DATA; c.segName = "_DATA"; c.segClass = "DATA"; c.group = "DGROUP"; c.combine = Chunk::C_PUBLIC; c.segAlign = 2;
            c.bytes = {(uint8_t)p.off, (uint8_t)(p.off >> 8)};
            c.syms.push_back({p.name, 0});
            m->chunks.push_back(c);
            continue;
        }
        if (p.seg >= (int)segs.size() || segs[p.seg].chunk < 0) continue;
        m->chunks[segs[p.seg].chunk].syms.push_back({p.name, (int)p.off});
    }
    for (auto& f : fixes) {
        SegInfo& s = segs[f.seg];
        if (s.chunk < 0) continue;
        Chunk& c = m->chunks[s.chunk];
        int w = (f.kind == R_LO8 || f.kind == R_REL8) ? 1 : 2;
        long existing = 0;
        if (f.off + w <= (long)c.bytes.size()) {
            existing = c.bytes[f.off] | (w == 2 ? c.bytes[f.off + 1] << 8 : 0);
            if (w == 1 && existing >= 0x80 && f.kind == R_REL8) existing -= 0x100;
            if (w == 2 && f.kind == R_REL16 && existing >= 0x8000) existing -= 0x10000;
            for (int k = 0; k < w; k++) c.bytes[f.off + k] = 0;
        }
        Reloc rr;
        rr.offset = (int)f.off;
        rr.kind = f.kind;
        long add = f.disp + (f.kind == R_SEG16 ? 0 : existing);
        if (f.targetSeg >= 0) {
            SegInfo& t = segs[f.targetSeg];
            if (t.absolute) {
                long v = f.kind == R_SEG16 ? t.frame : add;
                if (f.off + w <= (long)c.bytes.size()) for (int k = 0; k < w; k++) c.bytes[f.off + k] = (uint8_t)(v >> (8 * k));
                continue;
            }
            rr.sym = anchorBase + std::to_string(f.targetSeg);
        } else rr.sym = f.target;
        rr.addend = (int)add;
        c.relocs.push_back(rr);
    }
    for (auto& cm : commons) {
        Chunk c; c.sec = SEC_BSS; c.common = true; c.bssSize = (int)cm.second.first; c.align = 2;
        if (cm.second.second) { c.segName = "FAR_BSS"; c.segClass = "FAR_BSS"; c.combine = Chunk::C_PRIVATE; c.segAlign = 16; }
        c.syms.push_back({cm.first, 0});
        m->chunks.push_back(c);
    }
    if (entry.set) {
        if (!entry.ext.empty()) m->entry = entry.ext;
        else if (entry.seg > 0 && entry.seg < (int)segs.size() && segs[entry.seg].chunk >= 0) {
            m->entry = uid + "$START";
            m->chunks[segs[entry.seg].chunk].syms.push_back({m->entry, (int)entry.off});
        }
    }
    m->name = modName.empty() ? toUpper(baseName(file)) : toUpper(modName);
    m->dosseg = true;
    out = m;
    return pos;
}

} // namespace

std::vector<ObjModule*> readOmfFile(const std::string& path) {
    std::string text;
    if (!readFile(path, text)) throw CompileError("Fatal: Unable to open " + path);
    std::vector<uint8_t> d(text.begin(), text.end());
    std::vector<ObjModule*> mods;
    if (d.empty()) throw CompileError("Fatal: " + path + " is empty");
    if (d[0] == 0xF0) {
        // library: modules on page boundaries after the header record
        int len = d[1] | (d[2] << 8);
        size_t page = len + 3;
        size_t pos = page;
        while (pos < d.size() && d[pos] != 0xF1) {
            if (d[pos] != 0x80 && d[pos] != 0x82) { pos++; continue; }
            ObjModule* m = nullptr;
            pos = readModule(d, pos, path, true, m);
            mods.push_back(m);
            if (pos % page) pos += page - pos % page;
        }
        return mods;
    }
    if (d[0] != 0x80 && d[0] != 0x82) throw CompileError("Fatal: " + path + " is not an OMF object file");
    size_t pos = 0;
    while (pos < d.size() && (d[pos] == 0x80 || d[pos] == 0x82)) {
        ObjModule* m = nullptr;
        pos = readModule(d, pos, path, false, m);
        mods.push_back(m);
    }
    return mods;
}

// ------------------------------------------------------------------ writer
namespace {
struct Writer {
    std::vector<uint8_t> out;
    std::vector<uint8_t> rec;
    void begin() { rec.clear(); }
    void b(int v) { rec.push_back((uint8_t)v); }
    void w(int v) { b(v & 0xFF); b((v >> 8) & 0xFF); }
    void idx(int v) { if (v < 0x80) b(v); else { b(0x80 | (v >> 8)); b(v & 0xFF); } }
    void name(const std::string& s) { b((int)std::min<size_t>(s.size(), 255)); for (size_t k = 0; k < s.size() && k < 255; k++) b((uint8_t)s[k]); }
    void end(int type) {
        out.push_back((uint8_t)type);
        int len = (int)rec.size() + 1;
        out.push_back((uint8_t)len); out.push_back((uint8_t)(len >> 8));
        int sum = type + (len & 0xFF) + (len >> 8);
        for (auto c : rec) { out.push_back(c); sum += c; }
        out.push_back((uint8_t)(-sum & 0xFF));
    }
};
}

bool writeOmfFile(const ObjModule& m, const std::string& path, std::string* err) {
    Writer W;
    W.begin(); W.name(m.name); W.end(0x80);
    W.begin(); W.b(0); W.b(0); for (char c : std::string("RetroC")) W.b(c); W.end(0x88);
    // names
    std::vector<std::string> names = {""};
    auto nameIdx = [&](const std::string& s) {
        for (size_t k = 1; k < names.size(); k++) if (names[k] == s) return (int)k;
        names.push_back(s);
        return (int)names.size() - 1;
    };
    std::vector<const Chunk*> segChunks;
    std::vector<std::string> groups;
    std::map<std::string, int> anchorSeg;
    for (auto& c : m.chunks) {
        if (c.common) continue;
        if (c.segName.empty()) { if (err) *err = "only assembler modules can be written as OBJ files"; return false; }
        nameIdx(c.segName); nameIdx(c.segClass.empty() ? std::string("") : c.segClass);
        if (!c.group.empty()) { nameIdx(c.group); if (std::find(groups.begin(), groups.end(), c.group) == groups.end()) groups.push_back(c.group); }
        segChunks.push_back(&c);
        if (!c.syms.empty()) anchorSeg[c.syms[0].first] = (int)segChunks.size();
    }
    W.begin();
    for (size_t k = 1; k < names.size(); k++) W.name(names[k]);
    if (names.size() > 1) W.end(0x96);
    for (auto* c : segChunks) {
        int a = c->segAlign == 1 ? 1 : c->segAlign == 2 ? 2 : c->segAlign == 4 ? 5 : c->segAlign == 256 ? 4 : 3;
        int cb = c->combine == Chunk::C_PRIVATE ? 0 : c->combine == Chunk::C_STACK ? 5 : c->combine == Chunk::C_COMMON ? 6 : 2;
        long len = c->minOffset + c->size();
        W.begin();
        W.b((a << 5) | (cb << 2) | (len == 0x10000 ? 2 : 0));
        W.w((int)(len & 0xFFFF));
        W.idx(nameIdx(c->segName)); W.idx(nameIdx(c->segClass)); W.idx(1);
        W.end(0x98);
    }
    for (auto& g : groups) {
        W.begin();
        W.idx(nameIdx(g));
        for (size_t k = 0; k < segChunks.size(); k++) if (segChunks[k]->group == g) { W.b(0xFF); W.idx((int)k + 1); }
        W.end(0x9A);
    }
    // externals: reloc targets not defined here
    std::set<std::string> defined;
    for (auto& c : m.chunks) for (auto& s : c.syms) defined.insert(s.first);
    std::vector<std::string> exts = {""};
    auto extIdx = [&](const std::string& s) {
        for (size_t k = 1; k < exts.size(); k++) if (exts[k] == s) return (int)k;
        return -1;
    };
    for (auto& c : m.chunks)
        for (auto& r : c.relocs)
            if (!defined.count(r.sym) && r.sym.compare(0, 4, "GRP:") != 0 && r.sym.compare(0, 4, "SEG:") != 0 && extIdx(r.sym) < 0) exts.push_back(r.sym);
    if (exts.size() > 1) {
        W.begin();
        for (size_t k = 1; k < exts.size(); k++) { W.name(exts[k]); W.idx(0); }
        W.end(0x8C);
    }
    // communal variables
    for (auto& c : m.chunks) {
        if (!c.common) continue;
        W.begin();
        W.name(c.syms[0].first); W.idx(0);
        bool far = c.segName == "FAR_BSS";
        auto len = [&](long v) { if (v < 0x80) W.b((int)v); else if (v < 0x10000) { W.b(0x81); W.w((int)v); } else { W.b(0x84); W.w((int)(v & 0xFFFF)); W.b((int)(v >> 16)); } };
        if (far) { W.b(0x61); len(c.bssSize); len(1); } else { W.b(0x62); len(c.bssSize); }
        W.end(0xB0);
        exts.push_back(c.syms[0].first);
    }
    // publics (not the internal anchor / entry symbols)
    for (size_t k = 0; k < segChunks.size(); k++) {
        const Chunk* c = segChunks[k];
        for (size_t s = 1; s < c->syms.size(); s++) {
            const std::string& n = c->syms[s].first;
            if (n.find('$') != std::string::npos) continue;
            W.begin();
            int gi = 0;
            for (size_t g = 0; g < groups.size(); g++) if (groups[g] == c->group) gi = (int)g + 1;
            W.idx(gi); W.idx((int)k + 1);
            W.name(n); W.w(c->minOffset + c->syms[s].second); W.idx(0);
            W.end(0x90);
        }
    }
    // data and fixups
    for (size_t k = 0; k < segChunks.size(); k++) {
        const Chunk* c = segChunks[k];
        if (c->sec == SEC_BSS) continue;
        size_t at = 0;
        while (at < c->bytes.size()) {
            size_t n = std::min<size_t>(1024, c->bytes.size() - at);
            // don't split a fixup across records
            for (auto& r : c->relocs) {
                int w = (r.kind == R_LO8 || r.kind == R_REL8) ? 1 : 2;
                if (r.offset < (int)(at + n) && r.offset + w > (int)(at + n) && r.offset > (int)at) n = r.offset - at;
            }
            W.begin();
            W.idx((int)k + 1); W.w(c->minOffset + (int)at);
            for (size_t q = 0; q < n; q++) W.b(c->bytes[at + q]);
            W.end(0xA0);
            std::vector<const Reloc*> rs;
            for (auto& r : c->relocs) if (r.offset >= (int)at && r.offset < (int)(at + n)) rs.push_back(&r);
            if (!rs.empty()) {
                W.begin();
                for (auto* r : rs) {
                    bool segRel = !(r->kind == R_REL16 || r->kind == R_REL8);
                    int loc = r->kind == R_SEG16 ? 2 : (r->kind == R_LO8 || r->kind == R_REL8) ? 0 : 1;
                    int dataOff = r->offset - (int)at;
                    W.b(0x80 | (segRel ? 0x40 : 0) | (loc << 2) | (dataOff >> 8));
                    W.b(dataOff & 0xFF);
                    long disp = r->addend;
                    int tmethod, tidx;
                    auto ai = anchorSeg.find(r->sym);
                    if (ai != anchorSeg.end()) {
                        tmethod = 0; tidx = ai->second;
                        disp += segChunks[ai->second - 1]->minOffset;
                    } else if (r->sym.compare(0, 4, "GRP:") == 0) {
                        tmethod = 1; tidx = 0;
                        for (size_t g = 0; g < groups.size(); g++) if (groups[g] == r->sym.substr(4)) tidx = (int)g + 1;
                        if (!tidx) { if (err) *err = "group " + r->sym.substr(4) + " is not defined in this module"; return false; }
                    } else if (defined.count(r->sym)) {
                        // a public of this module: its segment and offset
                        tmethod = 0; tidx = 0;
                        for (size_t q = 0; q < segChunks.size(); q++)
                            for (auto& s : segChunks[q]->syms) if (s.first == r->sym) { tidx = (int)q + 1; disp += segChunks[q]->minOffset + s.second; }
                        if (!tidx) { if (err) *err = "symbol " + r->sym + " can't be written"; return false; }
                    } else { tmethod = 2; tidx = extIdx(r->sym); }
                    if (r->kind == R_SEG16) disp = 0;
                    // frame: the target's own frame (F5)
                    W.b((5 << 4) | (disp == 0 ? 0x04 : 0) | tmethod);
                    W.idx(tidx);
                    if (disp != 0) W.w((int)(disp & 0xFFFF));
                }
                W.end(0x9C);
            }
            at += n;
        }
    }
    // MODEND with the start address
    W.begin();
    if (!m.entry.empty()) {
        W.b(0xC1);
        int seg = 0; long off = 0;
        for (size_t q = 0; q < segChunks.size(); q++)
            for (auto& s : segChunks[q]->syms) if (s.first == m.entry) { seg = (int)q + 1; off = segChunks[q]->minOffset + s.second; }
        if (seg) { W.b(0x50); W.idx(seg); W.w((int)off); }
        else { int ei = extIdx(m.entry); if (ei < 0) { exts.push_back(m.entry); } W.b(0x52); W.idx(extIdx(m.entry)); W.w(0); }
    } else W.b(0x00);
    W.end(0x8A);
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) { if (err) *err = "can't create " + path; return false; }
    fwrite(W.out.data(), 1, W.out.size(), f);
    fclose(f);
    return true;
}

// ------------------------------------------------------------------ libraries
std::vector<OmfRawModule> omfSplitModules(const std::string& path) {
    std::string text;
    if (!readFile(path, text)) throw CompileError("Fatal: Unable to open " + path);
    std::vector<uint8_t> d(text.begin(), text.end());
    std::vector<OmfRawModule> out;
    size_t pos = 0, page = 0;
    if (!d.empty() && d[0] == 0xF0) { page = (d[1] | (d[2] << 8)) + 3; pos = page; }
    else if (d.empty() || (d[0] != 0x80 && d[0] != 0x82)) throw CompileError("Fatal: " + path + " is not an OMF object file or library");
    while (pos + 3 <= d.size()) {
        if (d[pos] == 0xF1) break;
        if (d[pos] != 0x80 && d[pos] != 0x82) { if (page) { pos++; continue; } break; }
        OmfRawModule m;
        size_t start = pos;
        for (;;) {
            if (pos + 3 > d.size()) throw CompileError("Fatal: " + path + ": truncated module");
            int type = d[pos];
            int len = d[pos + 1] | (d[pos + 2] << 8);
            size_t recEnd = pos + 3 + len;
            if (recEnd > d.size()) throw CompileError("Fatal: " + path + ": truncated record");
            Reader r(d, pos + 3, recEnd - 1, path);
            switch (type & ~1) {
            case 0x80: case 0x82: m.name = r.name(); break;
            case 0x90: {
                r.index(); int si = r.index(); if (si == 0) r.u16();
                while (r.more()) { m.publics.push_back(r.name()); if (type & 1) r.u32(); else r.u16(); r.index(); }
                break;
            }
            case 0xB0:
                while (r.more()) {
                    m.publics.push_back(r.name()); r.index();
                    int dt = r.u8();
                    if (dt == 0x61) { comdefLen(r); comdefLen(r); } else comdefLen(r);
                }
                break;
            }
            pos = recEnd;
            if ((type & ~1) == 0x8A) break;
        }
        m.bytes.assign(d.begin() + start, d.begin() + pos);
        if (m.name.empty()) m.name = toUpper(baseName(path));
        out.push_back(m);
        if (page && pos % page) pos += page - pos % page;
    }
    return out;
}

static uint16_t rol16(uint16_t x, int n) { return (uint16_t)((x << n) | (x >> (16 - n))); }
static uint16_t ror16(uint16_t x, int n) { return (uint16_t)((x >> n) | (x << (16 - n))); }

// The library dictionary hash (Microsoft OMF specification, appendix 2)
static void libHash(const std::string& name, int nblocks, int& blk, int& blkd, int& bkt, int& bktd) {
    std::vector<uint8_t> b;
    b.push_back((uint8_t)name.size());
    for (char c : name) b.push_back((uint8_t)c);
    int len = (int)name.size();
    size_t pb = 0, pe = (size_t)len;
    uint16_t bx = (uint16_t)(len | 0x20), bd = 0, kx = 0, kd = (uint16_t)(len | 0x20);
    for (int n = len;;) {
        uint16_t c = b[pe--] | 0x20;
        kx = ror16(kx, 2) ^ c;
        bd = rol16(bd, 2) ^ c;
        if (--n == 0) break;
        c = b[++pb] | 0x20;
        bx = rol16(bx, 2) ^ c;
        kd = ror16(kd, 2) ^ c;
    }
    blk = bx % nblocks; blkd = bd % nblocks; if (!blkd) blkd = 1;
    bkt = kx % 37; bktd = kd % 37; if (!bktd) bktd = 1;
}

static bool buildDictionary(const std::vector<std::pair<std::string, int>>& entries, int nblocks, std::vector<uint8_t>& dict) {
    dict.assign(nblocks * 512, 0);
    std::vector<int> freePos(nblocks, 38);
    for (auto& e : entries) {
        int blk, blkd, bkt, bktd;
        libHash(e.first, nblocks, blk, blkd, bkt, bktd);
        int need = 1 + (int)e.first.size() + 2;
        need += need & 1;
        bool placed = false;
        int bkt0 = bkt;
        for (int tb = 0; tb < nblocks && !placed; tb++) {
            uint8_t* B = &dict[blk * 512];
            bkt = bkt0;
            int b0 = bkt;
            for (int tk = 0; tk < 37; tk++) {
                if (B[bkt] == 0) {
                    if (freePos[blk] + need > 512) break;     // block full: next block
                    int at = freePos[blk];
                    B[bkt] = (uint8_t)(at / 2);
                    B[at] = (uint8_t)e.first.size();
                    memcpy(&B[at + 1], e.first.data(), e.first.size());
                    B[at + 1 + e.first.size()] = (uint8_t)e.second;
                    B[at + 2 + e.first.size()] = (uint8_t)(e.second >> 8);
                    freePos[blk] = at + need;
                    placed = true;
                    break;
                }
                bkt = (bkt + bktd) % 37;
                if (bkt == b0) break;
            }
            if (!placed) { blk = (blk + blkd) % nblocks; }
        }
        if (!placed) return false;
    }
    for (int k = 0; k < nblocks; k++) dict[k * 512 + 37] = freePos[k] >= 512 ? 0xFF : (uint8_t)(freePos[k] / 2);
    return true;
}

bool writeOmfLibrary(const std::string& path, const std::vector<OmfRawModule>& mods, int pageSize, bool caseSensitive, std::string* err) {
    std::vector<uint8_t> out(pageSize, 0);
    std::vector<std::pair<std::string, int>> entries;
    for (auto& m : mods) {
        if (out.size() / pageSize > 0xFFFF) { if (err) *err = "library too large for the page size (use a larger /P)"; return false; }
        int pageNo = (int)(out.size() / pageSize);
        for (auto& p : m.publics) entries.push_back({p, pageNo});
        entries.push_back({m.name + "!", pageNo});
        out.insert(out.end(), m.bytes.begin(), m.bytes.end());
        while (out.size() % pageSize) out.push_back(0);
    }
    // end record padded so the dictionary starts on a 512-byte boundary
    size_t endPos = out.size();
    out.push_back(0xF1);
    size_t dictPos = ((endPos + 3 + 511) / 512) * 512;
    int len = (int)(dictPos - endPos - 3);
    out.push_back((uint8_t)len); out.push_back((uint8_t)(len >> 8));
    out.resize(dictPos, 0);
    static const int primes[] = {2, 3, 5, 7, 11, 13, 17, 19, 23, 29, 31, 37, 41, 43, 47, 53, 59, 61, 67, 71, 73, 79, 83, 89, 97,
                                 101, 103, 107, 109, 113, 127, 131, 137, 139, 149, 151, 157, 163, 167, 173, 179, 181, 191,
                                 193, 197, 199, 211, 223, 227, 229, 233, 239, 241, 251};
    std::vector<uint8_t> dict;
    int nb = 0;
    for (int p : primes) { if (buildDictionary(entries, p, dict)) { nb = p; break; } }
    if (!nb) { if (err) *err = "too many public symbols for the library dictionary"; return false; }
    out.insert(out.end(), dict.begin(), dict.end());
    // header
    out[0] = 0xF0;
    out[1] = (uint8_t)(pageSize - 3); out[2] = (uint8_t)((pageSize - 3) >> 8);
    out[3] = (uint8_t)dictPos; out[4] = (uint8_t)(dictPos >> 8); out[5] = (uint8_t)(dictPos >> 16); out[6] = (uint8_t)(dictPos >> 24);
    out[7] = (uint8_t)nb; out[8] = (uint8_t)(nb >> 8);
    out[9] = caseSensitive ? 1 : 0;
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) { if (err) *err = "can't create " + path; return false; }
    fwrite(out.data(), 1, out.size(), f);
    fclose(f);
    return true;
}
