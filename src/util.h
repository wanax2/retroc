// RetroC - a Turbo C / Borland C++ compatible compiler
// util.h - common definitions and diagnostics
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdarg>
#include <string>
#include <vector>
#include <map>
#include <set>
#include <unordered_map>
#include <memory>
#include <stdexcept>

struct SrcLoc {
    const std::string* file = nullptr;
    int line = 0;
};

// Thrown on the first fatal compile error (Turbo C style message already formatted).
struct CompileError : std::runtime_error {
    explicit CompileError(const std::string& m) : std::runtime_error(m) {}
};

std::string strfmt(const char* fmt, ...);
std::string vstrfmt(const char* fmt, va_list ap);

[[noreturn]] void errorAt(const SrcLoc& loc, const char* fmt, ...);
void warnAt(const SrcLoc& loc, const char* fmt, ...);
[[noreturn]] void fatal(const char* fmt, ...);

extern int g_warnCount;
extern bool g_warnings;          // -w- disables
extern std::string g_curFunction; // for "in function xxx" messages

// Interned strings (file names live forever)
const std::string* internStr(const std::string& s);

bool readFile(const std::string& path, std::string& out);
std::string dirName(const std::string& path);
std::string baseName(const std::string& path);
bool fileExists(const std::string& path);
// Case-insensitive lookup (DOS sources on case-sensitive filesystems)
bool findFileCI(const std::string& path, std::string& found);
std::string toUpper(std::string s);
std::string toLower(std::string s);
