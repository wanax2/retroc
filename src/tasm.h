// tasm.h - the built-in TASM/MASM compatible assembler (8086/186/286 + 8087/287)
#pragma once
#include "obj.h"

struct AsmOptions {
    std::vector<std::string> includeDirs;
    std::vector<std::pair<std::string, std::string>> defines;   // /D name=value
    bool caseSensitive = false;   // /ml: all symbols case sensitive (default: only publics keep their case, /mx)
    int modelHint = -1;           // memory model from the command line when the source has no .MODEL (-1 none)
    std::string listingFile;      // write a listing when non-empty
};

struct AsmLineInfo { int seg; int offset; const std::string* file; int line; };

struct AsmResult {
    ObjModule* mod = nullptr;
    int model = -1;               // .MODEL given in the source: 0 tiny 1 small 2 medium 3 compact 4 large 5 huge
    bool hasEntry = false;
    int entryOffset = -1;         // offset of the END label in its segment (used to recognise .COM programs)
    bool entryOrg100 = false;     // the entry segment starts with ORG 100h
    std::vector<std::string> includeLibs;
    int warnings = 0;
};

// Assemble one source file.  Throws CompileError with every error found ("Error FILE LINE: message" lines).
AsmResult assembleFile(const std::string& path, const AsmOptions& opt);
