// omf.h - OMF object files (.OBJ) and libraries (.LIB)
#pragma once
#include "obj.h"

// Read every module of an OMF object file or library.  Library modules are linked only when needed.
std::vector<ObjModule*> readOmfFile(const std::string& path);
// Write an assembler module as an OMF object file.
bool writeOmfFile(const ObjModule& m, const std::string& path, std::string* err);

struct OmfRawModule {
    std::string name;                    // THEADR name
    std::vector<std::string> publics;    // PUBDEF and COMDEF names
    std::vector<uint8_t> bytes;          // records THEADR .. MODEND
};
// Split an object file or library into its modules (raw records).
std::vector<OmfRawModule> omfSplitModules(const std::string& path);
// Write a library with a dictionary (TLIB / LIB compatible).
bool writeOmfLibrary(const std::string& path, const std::vector<OmfRawModule>& mods, int pageSize, bool caseSensitive, std::string* err);
