// rlib.cpp - object library manager with TLIB-compatible commands
//
//   rlib libname [/C] [/E] [/P<size>] [commands] [, listfile]
//   commands:  +file   add a module (file.obj, or every module of another library)
//              -name   remove a module
//              *name   extract a module to name.obj
//              -+name  +-name   replace a module
//              -*name  *-name   extract and remove
//              @file   read further arguments from a response file
#include "omf.h"
#include <algorithm>

static std::string stemUpper(const std::string& f) {
    std::string b = baseName(f);
    size_t dot = b.rfind('.');
    if (dot != std::string::npos) b = b.substr(0, dot);
    return toUpper(b);
}

static bool hasExt(const std::string& f) {
    std::string b = baseName(f);
    return b.find('.') != std::string::npos;
}

int main(int argc, char** argv) {
    std::vector<std::string> args;
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        if (!a.empty() && a[0] == '@') {
            std::string text;
            if (!readFile(a.substr(1), text)) { fprintf(stderr, "Unable to open response file %s\n", a.c_str() + 1); return 1; }
            std::string cur;
            for (char c : text) {
                if (isspace((unsigned char)c) || c == '&') { if (!cur.empty()) args.push_back(cur); cur.clear(); }
                else cur += c;
            }
            if (!cur.empty()) args.push_back(cur);
        } else args.push_back(a);
    }
    printf("RetroC Librarian (TLIB compatible commands)\n");
    if (args.empty()) {
        printf("Syntax: rlib libname [/C] [/E] [/P<size>] commands [, listfile]\n"
               "  +name  add module       -name  remove module    *name  extract module\n"
               "  -+name replace module   -*name extract and remove\n"
               "  /C case-sensitive library   /P<n> page size (16..32768)\n");
        return 1;
    }
    std::string lib = args[0];
    if (!hasExt(lib)) lib += ".lib";
    int pageSize = 16;
    bool caseSens = false;
    std::string listFile;
    std::vector<std::pair<std::string, std::string>> cmds;   // op, name
    for (size_t i = 1; i < args.size(); i++) {
        std::string a = args[i];
        // a list file follows a comma
        size_t comma = a.find(',');
        if (comma != std::string::npos) {
            std::string after = a.substr(comma + 1);
            a = a.substr(0, comma);
            if (after.empty() && i + 1 < args.size()) after = args[++i];
            listFile = after;
            if (a.empty()) continue;
        }
        if (a.size() > 1 && a[0] == '/') {
            char o = (char)toupper((unsigned char)a[1]);
            if (o == 'C') caseSens = true;
            else if (o == 'P') { pageSize = atoi(a.c_str() + 2); if (pageSize < 16 || (pageSize & (pageSize - 1))) { fprintf(stderr, "Bad page size\n"); return 1; } }
            else if (o == 'E' || o == '0') {}
            continue;
        }
        // split "+a+b-c" style runs
        size_t k = 0;
        while (k < a.size()) {
            std::string op;
            while (k < a.size() && (a[k] == '+' || a[k] == '-' || a[k] == '*')) op += a[k++];
            size_t e = k;
            while (e < a.size() && a[e] != '+' && a[e] != '-' && a[e] != '*') e++;
            std::string name = a.substr(k, e - k);
            k = e;
            if (name.empty()) continue;
            if (op.empty()) op = "+";
            cmds.push_back({op, name});
        }
    }
    try {
        std::vector<OmfRawModule> mods;
        if (fileExists(lib)) mods = omfSplitModules(lib);
        auto find = [&](const std::string& n) {
            std::string u = stemUpper(n);
            for (size_t k = 0; k < mods.size(); k++) if (stemUpper(mods[k].name) == u) return (int)k;
            return -1;
        };
        bool changed = false;
        for (auto& c : cmds) {
            const std::string& op = c.first;
            std::string name = c.second;
            bool add = op.find('+') != std::string::npos, rem = op.find('-') != std::string::npos, ext = op.find('*') != std::string::npos;
            if (ext) {
                int k = find(name);
                if (k < 0) { fprintf(stderr, "Warning: %s not found in library\n", name.c_str()); continue; }
                std::string of = stemUpper(name);
                for (auto& ch : of) ch = (char)tolower((unsigned char)ch);
                of += ".obj";
                FILE* f = fopen(of.c_str(), "wb");
                if (!f) { fprintf(stderr, "Can't create %s\n", of.c_str()); return 1; }
                fwrite(mods[k].bytes.data(), 1, mods[k].bytes.size(), f);
                fclose(f);
            }
            if (rem) {
                int k = find(name);
                if (k >= 0) { mods.erase(mods.begin() + k); changed = true; }
                else if (!add) fprintf(stderr, "Warning: %s not found in library\n", name.c_str());
            }
            if (add) {
                std::string file = name;
                if (!hasExt(file)) file += ".obj";
                std::vector<OmfRawModule> in = omfSplitModules(file);
                for (auto& m : in) {
                    if (find(m.name) >= 0 && !rem) { fprintf(stderr, "Warning: %s already in library, use -+ to replace it\n", m.name.c_str()); continue; }
                    mods.push_back(m);
                    changed = true;
                }
            }
        }
        // check for duplicate publics
        std::map<std::string, std::string> owner;
        for (auto& m : mods)
            for (auto& p : m.publics) {
                std::string key = caseSens ? p : toUpper(p);
                if (owner.count(key) && owner[key] != m.name) fprintf(stderr, "Warning: %s is defined in both %s and %s\n", p.c_str(), owner[key].c_str(), m.name.c_str());
                else owner[key] = m.name;
            }
        if (changed || !fileExists(lib)) {
            std::string err;
            if (!writeOmfLibrary(lib, mods, pageSize, caseSens, &err)) { fprintf(stderr, "Error: %s\n", err.c_str()); return 1; }
        }
        if (!listFile.empty()) {
            FILE* f = listFile == "con" || listFile == "CON" ? stdout : fopen(listFile.c_str(), "w");
            if (!f) { fprintf(stderr, "Can't create %s\n", listFile.c_str()); return 1; }
            fprintf(f, "Publics by module\n\n");
            for (auto& m : mods) {
                fprintf(f, "%-20s size = %u\n", m.name.c_str(), (unsigned)m.bytes.size());
                for (auto& p : m.publics) fprintf(f, "\t%s\n", p.c_str());
                fprintf(f, "\n");
            }
            if (f != stdout) fclose(f);
        }
    } catch (CompileError& e) {
        fprintf(stderr, "%s\n", e.what());
        return 1;
    }
    return 0;
}
