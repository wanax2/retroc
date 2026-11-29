/* typeinfo.h - RetroC (Borland C++ 4.x compatible run-time type information) */
#ifndef __TYPEINFO_H
#define __TYPEINFO_H
#include <_defs.h>
#pragma pack(push, 1)
struct __rcc_baseinfo;
class type_info {
public:
    const char *__name;
    const type_info *__ptr;              /* pointee type (pointers) */
    const struct __rcc_baseinfo *__bases;
    int __kind;                          /* 0 other, 1 class, 2 pointer */
    int __nbases;
    const char *name() const { return __name; }
    int operator==(const type_info &o) const;
    int operator!=(const type_info &o) const { return !(*this == o); }
    int before(const type_info &o) const;
};
struct __rcc_baseinfo { const type_info *type; int offset; };
#pragma pack(pop)
class Bad_cast {};
class Bad_typeid {};
typedef Bad_cast bad_cast;
typedef Bad_typeid bad_typeid;
#endif
