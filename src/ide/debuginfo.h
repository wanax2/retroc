// debuginfo.h - debug information written by rcc -v (NAME.RDB), as the debugger uses it
#pragma once
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace dbg {

struct TypeD {
    char kind = 'v';        // v void, c char, C uchar, i int, u unsigned, b bool, f float, e enum, p pointer,
                            // h huge pointer, a array, t struct/union, F function
    int size = 0;           // bytes (integers, floats, pointers); element count for arrays
    TypeD* base = nullptr;  // pointer target / array element
    int count = 0;          // array length
    int id = 0;             // struct / enum id
};

struct MemberD { std::string name; int offset = 0, bitOff = 0, bitWidth = -1; TypeD* type = nullptr; };
struct StructD { int id = 0; bool isUnion = false; int size = 0; std::string tag; std::vector<MemberD> members; };

struct VarD { std::string name; int offset = 0; TypeD* type = nullptr; char kind = 'l'; };   // p param, l local, r by reference
struct FuncD {
    std::string name;
    uint64_t start = 0, end = 0;
    int file = 0, line = 0, endLine = 0;
    bool far = false, isAsm = false, interrupt = false, isSegment = false;
    std::vector<VarD> vars;
};
struct GlobalD { std::string name; uint64_t addr = 0; TypeD* type = nullptr; uint16_t seg = 0, off = 0; };
struct LineD { uint64_t addr; int file; int line; };

class DebugInfo {
public:
    bool win64 = false;
    std::string model;
    std::vector<std::string> files;          // index 0 unused
    std::map<int, StructD> structs;
    std::vector<FuncD> funcs;                // sorted by start
    std::vector<GlobalD> globals;
    std::vector<LineD> lines;                // sorted by address

    // DOS: segments in the file are relative to loadSeg; Windows: addresses are RVAs from imageBase
    bool load(const std::string& path, uint16_t loadSeg, uint64_t imageBase, std::string* err);
    int typeSize(const TypeD* t) const;
    TypeD* parseType(const std::string& s);

    int fileIndex(const std::string& path) const;          // 0 if unknown
    const FuncD* funcAt(uint64_t addr) const;
    const LineD* lineAt(uint64_t addr) const;               // the line containing addr (within its function)
    bool isLineStart(uint64_t addr) const;
    std::vector<uint64_t> addrsOf(int file, int line) const;
    int nextCodeLine(int file, int line, int limit) const;  // first line >= line that has code (0 if none)
    const GlobalD* global(const std::string& name) const;

private:
    std::vector<std::unique_ptr<TypeD>> typeStore;
    std::map<std::string, TypeD*> typeCache;
};

bool samePath(const std::string& a, const std::string& b);

} // namespace dbg
