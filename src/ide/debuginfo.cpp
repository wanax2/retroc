// debuginfo.cpp - reading NAME.RDB (see src/dbginfo.cpp for the format)
#include "debuginfo.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>

namespace dbg {

bool samePath(const std::string& a, const std::string& b) {
    std::error_code ec;
    std::string x = std::filesystem::absolute(a, ec).lexically_normal().string();
    std::string y = std::filesystem::absolute(b, ec).lexically_normal().string();
#ifdef _WIN32
    if (x.size() != y.size()) return false;
    for (size_t i = 0; i < x.size(); i++) {
        char c = x[i], d = y[i];
        if (c == '/') c = '\\';
        if (d == '/') d = '\\';
        if (tolower((unsigned char)c) != tolower((unsigned char)d)) return false;
    }
    return true;
#else
    return x == y;
#endif
}

static std::vector<std::string> splitTabs(const std::string& line) {
    std::vector<std::string> f;
    size_t s = 0;
    for (;;) {
        size_t t = line.find('\t', s);
        f.push_back(line.substr(s, t == std::string::npos ? std::string::npos : t - s));
        if (t == std::string::npos) break;
        s = t + 1;
    }
    return f;
}

TypeD* DebugInfo::parseType(const std::string& s) {
    auto it = typeCache.find(s);
    if (it != typeCache.end()) return it->second;
    typeStore.emplace_back(new TypeD());
    TypeD* t = typeStore.back().get();
    typeCache[s] = t;
    if (s.empty()) return t;
    char k = s[0];
    t->kind = k;
    switch (k) {
    case 'c': case 'C': case 'b': t->size = 1; break;
    case 'i': case 'u': case 'f': t->size = atoi(s.c_str() + 1); break;
    case 'e': t->id = atoi(s.c_str() + 1); t->size = win64 ? 4 : 2; break;
    case 't': t->id = atoi(s.c_str() + 1); break;
    case 'p': case 'h': {
        size_t c = s.find(':');
        t->size = atoi(s.c_str() + 1);
        t->base = parseType(c == std::string::npos ? "v" : s.substr(c + 1));
        break;
    }
    case 'a': {
        size_t c = s.find(':');
        t->count = atoi(s.c_str() + 1);
        t->base = parseType(c == std::string::npos ? "u1" : s.substr(c + 1));
        break;
    }
    default: break;
    }
    return t;
}

int DebugInfo::typeSize(const TypeD* t) const {
    if (!t) return 0;
    switch (t->kind) {
    case 'a': return t->count * typeSize(t->base);
    case 't': { auto it = structs.find(t->id); return it == structs.end() ? 0 : it->second.size; }
    case 'v': case 'F': return 0;
    default: return t->size;
    }
}

bool DebugInfo::load(const std::string& path, uint16_t loadSeg, uint64_t imageBase, std::string* err) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) { *err = "No debug information (" + path + ").\nRebuild the program with source debugging on."; return false; }
    std::string text;
    char buf[65536];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) text.append(buf, n);
    fclose(f);
    files.assign(1, "");
    structs.clear(); funcs.clear(); globals.clear(); lines.clear();
    typeStore.clear(); typeCache.clear();
    auto addr = [&](const std::string& a) -> uint64_t {
        if (win64) return imageBase + strtoull(a.c_str(), nullptr, 16);
        size_t c = a.find(':');
        unsigned seg = (unsigned)strtoul(a.substr(0, c).c_str(), nullptr, 16);
        unsigned off = c == std::string::npos ? 0 : (unsigned)strtoul(a.c_str() + c + 1, nullptr, 16);
        return ((uint64_t)((seg + loadSeg) & 0xFFFF) << 4) + off;
    };
    size_t pos = 0;
    bool header = false;
    while (pos < text.size()) {
        size_t e = text.find('\n', pos);
        if (e == std::string::npos) e = text.size();
        std::string line = text.substr(pos, e - pos);
        pos = e + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        std::vector<std::string> f = splitTabs(line);
        const std::string& r = f[0];
        if (r == "RDB1") { header = true; win64 = f.size() > 1 && f[1] == "win64"; model = f.size() > 2 ? f[2] : ""; continue; }
        if (!header) { *err = path + " is not a RetroC debug information file"; return false; }
        if (r == "F" && f.size() >= 3) {
            int i = atoi(f[1].c_str());
            if ((int)files.size() <= i) files.resize(i + 1);
            files[i] = f[2];
        } else if (r == "T" && f.size() >= 4) {
            StructD& s = structs[atoi(f[1].c_str())];
            s.id = atoi(f[1].c_str()); s.isUnion = f[2] == "U"; s.size = atoi(f[3].c_str()); s.tag = f.size() > 4 ? f[4] : "";
        } else if (r == "M" && f.size() >= 7) {
            MemberD m;
            m.name = f[2]; m.offset = atoi(f[3].c_str()); m.bitOff = atoi(f[4].c_str()); m.bitWidth = atoi(f[5].c_str());
            m.type = parseType(f[6]);
            structs[atoi(f[1].c_str())].members.push_back(m);
        } else if (r == "G" && f.size() >= 4) {
            GlobalD g;
            g.name = f[1]; g.addr = addr(f[2]); g.type = parseType(f[3]);
            if (!win64) { size_t c = f[2].find(':'); g.seg = (uint16_t)(strtoul(f[2].c_str(), nullptr, 16) + loadSeg); g.off = (uint16_t)strtoul(f[2].c_str() + c + 1, nullptr, 16); }
            globals.push_back(g);
        } else if (r == "P" && f.size() >= 8) {
            FuncD fn;
            fn.name = f[1]; fn.start = addr(f[2]); fn.end = addr(f[3]);
            fn.file = atoi(f[4].c_str()); fn.line = atoi(f[5].c_str()); fn.endLine = atoi(f[6].c_str());
            fn.far = f[7].find('f') != std::string::npos;
            fn.isAsm = f[7].find('a') != std::string::npos;
            fn.interrupt = f[7].find('i') != std::string::npos;
            fn.isSegment = f[7].find('s') != std::string::npos;
            funcs.push_back(fn);
        } else if (r == "L" && f.size() >= 5 && !funcs.empty()) {
            VarD v;
            v.name = f[1]; v.offset = atoi(f[2].c_str()); v.type = parseType(f[3]); v.kind = f[4].empty() ? 'l' : f[4][0];
            funcs.back().vars.push_back(v);
        } else if (r == "X" && f.size() >= 4) {
            lines.push_back({addr(f[1]), atoi(f[2].c_str()), atoi(f[3].c_str())});
        }
    }
    std::sort(funcs.begin(), funcs.end(), [](const FuncD& a, const FuncD& b) { return a.start < b.start; });
    std::stable_sort(lines.begin(), lines.end(), [](const LineD& a, const LineD& b) { return a.addr < b.addr; });
    return true;
}

int DebugInfo::fileIndex(const std::string& path) const {
    for (size_t i = 1; i < files.size(); i++) if (!files[i].empty() && samePath(files[i], path)) return (int)i;
    return 0;
}

const FuncD* DebugInfo::funcAt(uint64_t a) const {
    // the innermost function containing a; an assembler segment range only when no procedure does
    auto it = std::upper_bound(funcs.begin(), funcs.end(), a, [](uint64_t x, const FuncD& f) { return x < f.start; });
    const FuncD* seg = nullptr;
    int n = 0;
    while (it != funcs.begin() && n++ < 256) {
        --it;
        if (a >= it->start && a < it->end) {
            if (!it->isSegment) return &*it;
            if (!seg) seg = &*it;
        }
    }
    return seg;
}

const LineD* DebugInfo::lineAt(uint64_t a) const {
    const FuncD* fn = funcAt(a);
    auto it = std::upper_bound(lines.begin(), lines.end(), a, [](uint64_t x, const LineD& l) { return x < l.addr; });
    if (it == lines.begin()) return nullptr;
    --it;
    if (fn && it->addr < fn->start) return nullptr;
    if (!fn) return nullptr;
    return &*it;
}

bool DebugInfo::isLineStart(uint64_t a) const {
    auto it = std::lower_bound(lines.begin(), lines.end(), a, [](const LineD& l, uint64_t x) { return l.addr < x; });
    return it != lines.end() && it->addr == a;
}

std::vector<uint64_t> DebugInfo::addrsOf(int file, int line) const {
    std::vector<uint64_t> r;
    for (auto& l : lines) if (l.file == file && l.line == line) r.push_back(l.addr);
    return r;
}

int DebugInfo::nextCodeLine(int file, int line, int limit) const {
    int best = 0;
    for (auto& l : lines)
        if (l.file == file && l.line >= line && l.line <= limit && (!best || l.line < best)) best = l.line;
    return best;
}

const GlobalD* DebugInfo::global(const std::string& name) const {
    for (auto& g : globals) if (g.name == name) return &g;
    return nullptr;
}

} // namespace dbg
