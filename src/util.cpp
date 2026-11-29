#include "util.h"
#include <sys/stat.h>
#include <algorithm>
#ifndef _WIN32
#include <dirent.h>
#include <strings.h>
#endif

int g_warnCount = 0;
bool g_warnings = true;
std::string g_curFunction;

std::string vstrfmt(const char* fmt, va_list ap) {
    char buf[1024];
    va_list ap2;
    va_copy(ap2, ap);
    int n = vsnprintf(buf, sizeof buf, fmt, ap2);
    va_end(ap2);
    if (n < (int)sizeof buf) return std::string(buf, n < 0 ? 0 : n);
    std::string s(n + 1, '\0');
    vsnprintf(&s[0], n + 1, fmt, ap);
    s.resize(n);
    return s;
}

std::string strfmt(const char* fmt, ...) {
    va_list ap; va_start(ap, fmt);
    std::string s = vstrfmt(fmt, ap);
    va_end(ap);
    return s;
}

static std::string locStr(const SrcLoc& loc) {
    std::string f = loc.file ? *loc.file : "<unknown>";
    return strfmt("%s %d", f.c_str(), loc.line);
}

void errorAt(const SrcLoc& loc, const char* fmt, ...) {
    va_list ap; va_start(ap, fmt);
    std::string m = vstrfmt(fmt, ap);
    va_end(ap);
    std::string s = "Error " + locStr(loc) + ": " + m;
    if (!g_curFunction.empty()) s += " in function " + g_curFunction;
    throw CompileError(s);
}

void warnAt(const SrcLoc& loc, const char* fmt, ...) {
    if (!g_warnings) return;
    va_list ap; va_start(ap, fmt);
    std::string m = vstrfmt(fmt, ap);
    va_end(ap);
    std::string s = "Warning " + locStr(loc) + ": " + m;
    if (!g_curFunction.empty()) s += " in function " + g_curFunction;
    fflush(stdout);
    fprintf(stderr, "%s\n", s.c_str());
    g_warnCount++;
}

void fatal(const char* fmt, ...) {
    va_list ap; va_start(ap, fmt);
    std::string m = vstrfmt(fmt, ap);
    va_end(ap);
    throw CompileError("Fatal: " + m);
}

const std::string* internStr(const std::string& s) {
    static std::set<std::string> pool;
    return &*pool.insert(s).first;
}

bool readFile(const std::string& path, std::string& out) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    out.clear();
    char buf[65536];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, n);
    fclose(f);
    return true;
}

std::string dirName(const std::string& path) {
    size_t p = path.find_last_of("/\\");
    if (p == std::string::npos) return ".";
    if (p == 0) return "/";
    return path.substr(0, p);
}

std::string baseName(const std::string& path) {
    size_t p = path.find_last_of("/\\");
    return p == std::string::npos ? path : path.substr(p + 1);
}

bool fileExists(const std::string& path) {
    struct stat st;
    return stat(path.c_str(), &st) == 0 && (st.st_mode & S_IFMT) == S_IFREG;
}

std::string toUpper(std::string s) { for (auto& c : s) c = (char)toupper((unsigned char)c); return s; }
std::string toLower(std::string s) { for (auto& c : s) c = (char)tolower((unsigned char)c); return s; }

bool findFileCI(const std::string& pathIn, std::string& found) {
    std::string path = pathIn;
    std::replace(path.begin(), path.end(), '\\', '/');
    if (fileExists(path)) { found = path; return true; }
#ifndef _WIN32
    // walk components case-insensitively
    std::vector<std::string> parts;
    size_t i = 0;
    std::string cur = path[0] == '/' ? "/" : ".";
    if (path[0] == '/') i = 1;
    while (i <= path.size()) {
        size_t j = path.find('/', i);
        if (j == std::string::npos) j = path.size();
        if (j > i) parts.push_back(path.substr(i, j - i));
        i = j + 1;
    }
    for (size_t k = 0; k < parts.size(); k++) {
        const std::string& want = parts[k];
        std::string next = (cur == "/" ? "/" : cur + "/") + want;
        struct stat st;
        if (want == "." || want == ".." || stat(next.c_str(), &st) == 0) { cur = next; continue; }
        DIR* d = opendir(cur.c_str());
        if (!d) return false;
        bool ok = false;
        while (dirent* e = readdir(d)) {
            if (strcasecmp(e->d_name, want.c_str()) == 0) {
                cur = (cur == "/" ? "/" : cur + "/") + e->d_name;
                ok = true; break;
            }
        }
        closedir(d);
        if (!ok) return false;
    }
    if (fileExists(cur)) { found = cur; return true; }
#endif
    return false;
}
