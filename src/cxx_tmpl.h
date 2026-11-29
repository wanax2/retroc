// cxx_tmpl.h - C++ template bookkeeping (parser internal)
#pragma once
#include "ast.h"

struct TmplParam {
    bool isType = true;
    std::string name;
    Type* valType = nullptr;
    size_t defStart = 0, defEnd = 0;     // default argument tokens
};

struct TemplateInfo {
    std::string name;
    bool isClass = false;
    std::vector<TmplParam> params;
    size_t declStart = 0, declEnd = 0;   // the declaration after "template <...>"
    bool hasBody = false;
    std::map<std::string, Type*> instances;
    std::vector<ClassInfo*> instanceList;
    std::map<std::string, Obj*> fnInstances;
    std::vector<size_t> memberDefs;      // out-of-class member definitions (index of their "template" token)
    std::set<std::string> memberDone;    // instance key + def index already instantiated
    Type* pattern = nullptr;             // function templates: signature with placeholder types
};
