// tasm_int.h - internal declarations shared by the assembler source files
#pragma once
#include "tasm.h"
#include <functional>
#include <algorithm>

namespace tasm {

struct StmtAbort {};
inline bool idStart(char c) { return isalpha((unsigned char)c) || c == '_' || c == '@' || c == '$' || c == '?'; }
inline bool idChar(char c) { return isalnum((unsigned char)c) || c == '_' || c == '@' || c == '$' || c == '?'; }

enum { SZ_NEAR = 0xFF01, SZ_FAR = 0xFF02 };          // TYPE of code labels

// CPU levels
enum { CPU86 = 0, CPU186 = 1, CPU286 = 2, CPU286P = 3, CPU386 = 4 };

struct Tok {
    char t = 'e';            // i identifier, n integer, f real, s string, o operator, e end of line
    std::string s;           // text as written
    std::string u;           // upper case (identifiers)
    long long v = 0;         // integer value
    size_t pos = 0, end = 0; // span in the line
};

struct Sym;

// value of an expression / operand
struct Val {
    long long n = 0;              // constant, or displacement added to sym
    Sym* sym = nullptr;           // label / extern / segment / group the value is relative to
    enum { NONE, OFF, SEGV } rel = NONE;  // OFF: address (offset of sym + n), SEGV: segment (paragraph) of sym
    bool mem = false;             // memory reference
    int base = -1, index = -1;    // BX/BP and SI/DI inside brackets
    int segOv = -1;               // explicit segment register override
    Sym* frame = nullptr;         // segment or group named in "name:expr"
    int size = 0;                 // operand size in bytes, or SZ_NEAR / SZ_FAR
    int structIdx = -1;           // struct type of the operand
    bool sizeSet = false;         // size came from PTR
    int dist = 0;                 // 1 SHORT, 2 NEAR PTR, 3 FAR PTR
    bool undefined = false;       // refers to a symbol that is not defined (yet)
    bool forward = false;         // refers to a symbol defined later in this pass
    int reg = -1, regKind = 0;    // register operand: 1 r8, 2 r16, 3 sreg, 4 st(i), 5 32-bit register
    bool isFloat = false; long double f = 0;
    bool isStr = false; std::string str;
    bool isOffsetOp = false;      // OFFSET operator applied
    bool hasStructInit = false; std::string structInit;   // <...> initializer text
    bool lo8 = false;
    bool typeName = false;        // a structure name (its size), or the base of TYPE.field
    bool isConst() const { return rel == NONE && !mem && regKind == 0 && base < 0 && index < 0; }
};

struct Sym {
    enum Kind { UNDEF, LABEL, NUM, EQUADDR, TEXT, MACRO, STRUCT, SEG, GROUP, EXTERN, FIELD, RECORD, RFIELD, STACKVAR, COMM } kind = UNDEF;
    std::string name;             // as first written
    long long value = 0;          // offset (labels), number (NUM), bp displacement (STACKVAR), field offset
    int seg = -1;                 // segment index of a label; segment an EXTRN was declared in
    int type = 0;                 // 0, 1 2 4 6 8 10, struct size, SZ_NEAR, SZ_FAR
    int structIdx = -1;           // struct type
    int length = 1;               // LENGTH: count of the first initializer
    int sizeAll = 0;              // SIZEOF: total bytes
    int pass = -1;                // pass that defined it
    int prevPass = -1;
    bool redef = false;           // defined with '='
    bool isPublic = false;
    bool isCode = false;          // code label (jmp/call target)
    std::string linkName;         // public / extern name given to the linker
    std::string text;             // TEXT
    Val eq;                       // EQUADDR
    int idx = -1;                 // macro / struct / segment / group / record index
    int ownerStruct = -1;         // FIELD: struct it belongs to
    int recWidth = 0, recShift = 0;   // RFIELD / RECORD
    long long recDefault = 0;
    bool used = false;
    // for change detection between passes
    long long lastValue = 0; int lastSeg = -2; int lastKind = -1; int lastType = 0;
};

struct Segment {
    std::string name, cls;
    int align = 16;               // bytes
    int combine = Chunk::C_PRIVATE;
    int group = -1;
    bool isAt = false; int atPara = 0;
    bool isCode = false;
    int lc = 0;                   // location counter
    int size = 0;                 // highest location reached
    std::vector<uint8_t> data;
    std::vector<uint8_t> init;    // 1 where initialized
    int lo = -1;                  // lowest offset written
    bool orgStart = false;        // first statement was ORG
    struct R { int off; RelKind kind; std::string target; int targetSeg; long long addend; };
    std::vector<R> relocs;
    Sym* sym = nullptr;
    void put(int off, uint8_t b) {
        if (off < 0) return;
        if ((int)data.size() <= off) { data.resize(off + 1, 0); init.resize(off + 1, 0); }
        data[off] = b; init[off] = 1;
        if (lo < 0 || off < lo) lo = off;
    }
};

struct Group { std::string name; std::vector<std::string> members; Sym* sym = nullptr; };

struct StructDef {
    std::string name;
    bool isUnion = false;
    int size = 0;
    std::vector<Sym*> fields;
    std::vector<uint8_t> init;    // default contents
    std::vector<std::string> fieldInit;   // default initializer text per field
};

struct RecordDef { std::string name; std::vector<Sym*> fields; int width = 0; };

struct Macro {
    std::string name;
    struct Param { std::string name; std::string def; bool req = false, vararg = false; };
    std::vector<Param> params;
    std::vector<std::string> locals;
    std::vector<std::string> body;
};

struct ProcInfo {
    Sym* sym = nullptr;
    bool far = false;
    int lang = 0;                 // 0 none, 1 C, 2 PASCAL, 3 BASIC, 4 FORTRAN, 5 PROLOG, 6 STDCALL, 7 SYSCALL
    std::vector<int> uses;        // registers (0-7 r16, 8+ sreg)
    int argBytes = 0, localBytes = 0;
    bool frame = false;           // push bp / mov bp,sp
    bool prologueDone = false;
    int scopeId = 0;
    std::vector<std::pair<Sym*, Sym*>> hidden;  // args/locals symbols (for cleanup)
    const std::string* file = nullptr;
    int line = 0;
    std::vector<Sym*> vars;       // ARG / LOCAL symbols (debug information)
};

struct AsmProc { std::string name; int seg; long start, end; bool far; const std::string* file; int line, endLine; std::vector<Sym*> vars; };

struct Line { std::string text; const std::string* file; int line; };

struct Source {
    enum Kind { FILE, MACRO, REPEAT, WHILE } kind = FILE;
    std::vector<std::string> lines;
    const std::vector<std::string>* fileLines = nullptr;
    size_t idx = 0;
    const std::string* file = nullptr;
    std::string whileCond;
    int whileCount = 0;
    std::string macroName;
    bool exitm = false;
};

struct CondState { bool active; bool done; bool parentActive; bool seenElse; };

class Assembler {
public:
    AsmOptions opt;
    AsmResult res;
    std::string modName;          // upper-case file name used for local link names
    std::string modStem;
    std::string mainFile;

    // ---- symbols
    std::unordered_map<std::string, Sym*> syms;
    std::vector<std::unique_ptr<Sym>> symStore;
    std::vector<Segment> segs;
    std::vector<Group> groups;
    std::vector<StructDef> structs;
    std::vector<RecordDef> records;
    std::vector<Macro> macros;

    // ---- state of the current pass
    int pass = 0;
    bool finalPass = false;
    bool changed = false;
    std::vector<std::string> errors;
    std::vector<std::string> warnings;
    std::vector<std::string> messages;   // %OUT / ECHO
    std::vector<int> segStack;
    int curSeg = -1;
    std::vector<ProcInfo> procs;
    int scopeId = 0;              // @@ local label scope
    int procScope = 0;
    int anonCount = 0;
    std::vector<long long> anonPrev, anonCur;
    std::vector<int> anonSegPrev, anonSegCur;
    int localCounter = 0;         // ??0000 macro locals
    char commentDelim = 0;        // inside COMMENT
    bool simplifiedSeg = false;   // current segment was opened by .CODE / .DATA ...
    int radix = 10;
    int cpu = CPU86;
    int fpu = 1;                  // 0 none, 1 8087, 2 287, 3 387
    bool jumps = true;
    int model = -1;               // 0..5
    int lang = 0;
    bool farStack = false;
    bool dosseg = false;
    std::string entryName;
    int entrySeg = -1; long long entryOff = 0;
    std::vector<CondState> conds;
    std::vector<Source> sources;
    std::map<std::string, std::vector<std::string>> fileCache;
    std::vector<std::string> includeLibs;
    std::vector<AsmLineInfo> lineInfo;
    std::vector<AsmProc> procList;
    struct ListEntry { int seg; int start, end; std::string text; bool expansion; int line; };
    std::vector<ListEntry> listing;
    void writeListing();
    void writeRaw(const char* path);
    bool ended = false;
    int assume[4] = {-1, -1, -1, -1};     // sreg -> symbol index into assumeSyms (segment/group) ; -1 nothing
    Sym* assumeSym[4] = {nullptr, nullptr, nullptr, nullptr};
    std::unordered_map<long long, int> stmtSizePrev, stmtSizeCur;
    long long stmtIdx = 0;
    long long lineSeq = 0;
    // macro definition capture
    bool capturing = false; int captureDepth = 0; Macro captureMacro; int captureKind = 0;
    std::string captureArgs; std::vector<std::string> captureBody; std::string captureLabel;
    // struct definition
    int curStruct = -1;
    std::vector<int> structStack;
    int structOffset = 0;
    // current statement location
    const std::string* curFile = nullptr;
    int curLine = 0;
    int stmtStart = 0;            // location counter at the start of the statement
    std::string curLineText;

    // ---- core (tasm.cpp)
    AsmResult run(const std::string& path);
    void doPass();
    bool nextLine(Line& out);
    void processLine(const std::string& raw);
    void statement(std::vector<Tok>& t, const std::string& line);
    std::string expandText(const std::string& line, int depth = 0);
    std::vector<Tok> lex(const std::string& line);
    void error(const std::string& m);
    void dbgChange(const char* why, const std::string& what);
    void warn(const std::string& m);
    [[noreturn]] void fail(const std::string& m);
    Sym* lookup(const std::string& name, bool create = true);
    Sym* findSym(const std::string& name);
    std::string keyOf(const std::string& u);
    Sym* defineSym(const std::string& name, Sym::Kind k, bool redef = false);
    void defineLabel(const std::string& name, int type, bool code, int structIdx = -1, int length = 1, int sizeAll = 0, bool global = false);
    std::string linkNameFor(const std::string& name, int lng);
    bool isRegName(const std::string& u, int* kind, int* num);

    // expressions (tasm_expr.cpp)
    Val expr(std::vector<Tok>& t, size_t& i, int prec = 0);
    Val primary(std::vector<Tok>& t, size_t& i);
    Val evalTokens(std::vector<Tok>& t, size_t from, size_t to);
    Val evalString(const std::string& s);
    long long constExpr(std::vector<Tok>& t, size_t& i, const char* what = "Constant expected");
    long long labelValue(const Sym* s) const;
    int symSeg(const Sym* s) const;
    int typeSizeOf(const std::string& u, int* structIdx);   // BYTE WORD ... struct names
    void addVals(Val& a, const Val& b, int sign);

    // emission
    std::vector<uint8_t> ib;      // bytes of the current statement
    struct PR { int off; RelKind kind; Val v; };
    std::vector<PR> ir;
    void beginStmt();
    void endStmt(bool pad = true);
    void emitB(int b) { ib.push_back((uint8_t)b); }
    void emitW(int w) { ib.push_back((uint8_t)w); ib.push_back((uint8_t)(w >> 8)); }
    void emitImm(const Val& v, int size);       // size 1/2/4 with relocation
    void emitReloc(RelKind k, const Val& v);
    void reserve(int n);                        // uninitialised space
    void needSeg();
    int minSize() const { auto it = stmtSizePrev.find(stmtIdx); return it == stmtSizePrev.end() ? 0 : it->second; }

    // instructions (tasm_ins.cpp)
    bool isInstruction(const std::string& u);
    void instruction(const std::string& mn, std::vector<Tok>& t, size_t i);
    std::vector<Val> operands(std::vector<Tok>& t, size_t i);
    void modrm(int regField, const Val& m);
    void segPrefix(const Val& m);
    int defaultSegFor(const Val& m);
    void prologue();
    void epilogue();
    void requireCpu(int level, const std::string& mn);

    // directives (tasm_dir.cpp)
    bool directive(const std::string& u, std::vector<Tok>& t, size_t i, const std::string& label, const std::string& line);
    bool dataDirective(const std::string& u, std::vector<Tok>& t, size_t i, const std::string& label);
    void dataItems(int size, std::vector<Tok>& t, size_t i, int structIdx, int* count, int* firstCount);
    void dataItem(int size, std::vector<Tok>& t, size_t& i, int structIdx, int* count);
    void emitData(int size, const Val& v);
    void structInstance(int sidx, const std::string& init);
    void openSegment(const std::string& name, const std::string& cls, int align, int combine, const std::string& group, bool code);
    void simplifiedSegment(const std::string& which, const std::string& arg);
    void setModel(std::vector<Tok>& t, size_t i);
    void procDirective(const std::string& name, std::vector<Tok>& t, size_t i);
    void endpDirective();
    void argsDirective(std::vector<Tok>& t, size_t i, bool locals);
    void macroCall(int midx, const std::string& rest);
    void startCapture(int kind, const std::string& label, const std::string& args);
    void finishCapture();
    bool condDirective(const std::string& u, std::vector<Tok>& t, size_t i, const std::string& line);
    std::vector<std::string> splitArgs(const std::string& s, bool spacesSplit);
    std::string argText(const std::string& raw);
    void includeFile(const std::string& name);
    void buildModule();
};

int reg16Num(const std::string& u);
int reg8Num(const std::string& u);
int sregNum(const std::string& u);
std::string upper(std::string s);
long double parseReal(const std::string& s);
void real10(long double v, uint8_t* out);

} // namespace tasm
