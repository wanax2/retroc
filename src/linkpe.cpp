// linkpe.cpp - linker producing Windows x64 PE32+ executables, and the x64 runtime module
#include "obj.h"
#include "ast.h"
#include "x64.h"
#include <algorithm>
#include <functional>

// Windows API functions the runtime library (or user code) may import, by DLL
static const char* kKernel32[] = {
    "ExitProcess", "GetStdHandle", "WriteFile", "ReadFile", "CreateFileA", "CloseHandle", "SetFilePointer",
    "GetFileType", "DeleteFileA", "MoveFileA", "GetFileAttributesA", "SetEndOfFile", "DuplicateHandle",
    "GetCurrentProcess", "GetCommandLineA", "GetEnvironmentStringsA", "FreeEnvironmentStringsA",
    "GetModuleFileNameA", "HeapAlloc", "HeapFree", "HeapReAlloc", "GetProcessHeap", "HeapSize",
    "VirtualAlloc", "VirtualFree", "GetLastError", "SetLastError", "Sleep", "GetTickCount", "GetLocalTime",
    "GetSystemTime", "SetLocalTime", "Beep", "GetConsoleScreenBufferInfo", "SetConsoleCursorPosition",
    "SetConsoleTextAttribute", "FillConsoleOutputCharacterA", "FillConsoleOutputAttribute",
    "WriteConsoleOutputCharacterA", "WriteConsoleOutputAttribute", "ReadConsoleOutputA", "WriteConsoleOutputA",
    "ReadConsoleInputA", "PeekConsoleInputA", "GetNumberOfConsoleInputEvents", "SetConsoleMode", "GetConsoleMode",
    "SetConsoleCursorInfo", "GetConsoleCursorInfo", "ScrollConsoleScreenBufferA", "SetConsoleTitleA",
    "WriteConsoleA", "ReadConsoleA", "FlushConsoleInputBuffer", "SetConsoleOutputCP", "SetConsoleCP",
    "FindFirstFileA", "FindNextFileA", "FindClose", "GetCurrentDirectoryA", "SetCurrentDirectoryA",
    "CreateDirectoryA", "RemoveDirectoryA", "GetDiskFreeSpaceA", "GetLogicalDrives", "GetFileSize",
    "GetFileTime", "SetFileTime", "FileTimeToLocalFileTime", "FileTimeToDosDateTime", "DosDateTimeToFileTime",
    "LocalFileTimeToFileTime", "SystemTimeToFileTime", "FileTimeToSystemTime", "GetTimeZoneInformation",
    "CreateThread", "WaitForSingleObject", "CreateEventA", "SetEvent", "ResetEvent", "InitializeCriticalSection",
    "EnterCriticalSection", "LeaveCriticalSection", "DeleteCriticalSection", "QueryPerformanceCounter",
    "QueryPerformanceFrequency", "GetModuleHandleA", "LoadLibraryA", "GetProcAddress", "FreeLibrary",
    "GlobalMemoryStatus", "GetVersion", "GetTempPathA", "GetTempFileNameA", "SetEnvironmentVariableA",
    "GetEnvironmentVariableA", "CreateProcessA", "GetExitCodeProcess", "TerminateProcess", "OutputDebugStringA",
    "MultiByteToWideChar", "WideCharToMultiByte", "GetConsoleWindow", "SetConsoleCtrlHandler",
    "SetStdHandle", "FlushFileBuffers", "LockFile", "UnlockFile", "GetCurrentThreadId", "ExitThread",
    "SetConsoleScreenBufferSize", "SetConsoleWindowInfo", "GetLargestConsoleWindowSize", "SetConsoleActiveScreenBuffer",
    "CreateConsoleScreenBuffer", "GetSystemTimeAsFileTime", "SetFileAttributesA", nullptr};
static const char* kUser32[] = {
    "MessageBoxA", "RegisterClassA", "RegisterClassExA", "CreateWindowExA", "DefWindowProcA", "DestroyWindow",
    "ShowWindow", "UpdateWindow", "GetMessageA", "PeekMessageA", "TranslateMessage", "DispatchMessageA",
    "PostMessageA", "SendMessageA", "PostQuitMessage", "GetDC", "ReleaseDC", "BeginPaint", "EndPaint",
    "InvalidateRect", "LoadCursorA", "LoadIconA", "SetTimer", "KillTimer", "AdjustWindowRect", "AdjustWindowRectEx",
    "GetClientRect", "SetWindowTextA", "GetSystemMetrics", "SetForegroundWindow", "GetAsyncKeyState",
    "GetKeyState", "MapVirtualKeyA", "ToAscii", "SetCursor", "ShowCursor", "ClientToScreen", "ScreenToClient",
    "GetCursorPos", "SetCursorPos", "IsWindow", "MsgWaitForMultipleObjects", "WaitMessage", "PostThreadMessageA",
    "GetWindowRect", "MoveWindow", "SetWindowPos", "GetForegroundWindow", "FillRect", "wsprintfA", nullptr};
static const char* kGdi32[] = {
    "StretchDIBits", "SetDIBitsToDevice", "CreateCompatibleDC", "CreateDIBSection", "SelectObject", "DeleteObject",
    "DeleteDC", "BitBlt", "StretchBlt", "GetStockObject", "SetStretchBltMode", "CreateSolidBrush", "TextOutA",
    "SetTextColor", "SetBkColor", "SetBkMode", nullptr};

static const char* importDll(const std::string& name) {
    for (int i = 0; kKernel32[i]; i++) if (name == kKernel32[i]) return "KERNEL32.dll";
    for (int i = 0; kUser32[i]; i++) if (name == kUser32[i]) return "USER32.dll";
    for (int i = 0; kGdi32[i]; i++) if (name == kGdi32[i]) return "GDI32.dll";
    return nullptr;
}

std::vector<std::string> collectInits(std::vector<ObjModule*>& mods, const std::function<void(const std::string&)>& mark);

namespace {
struct SymDef { Chunk* chunk; int offset; ObjModule* mod; };
enum { S_TEXT, S_RDATA, S_DATA, S_RELOC };
}

std::vector<uint8_t> linkPE(std::vector<ObjModule*>& mods, const std::string& entry, std::string* mapText) {
    const uint64_t imageBase = 0x140000000ULL;
    std::map<std::string, SymDef> syms;
    for (ObjModule* m : mods) {
        for (Chunk& c : m->chunks) {
            c.module = m->name;
            c.marked = false;
            for (auto& s : c.syms) {
                auto it = syms.find(s.first);
                if (it == syms.end()) { syms[s.first] = {&c, s.second, m}; continue; }
                SymDef& d = it->second;
                if (c.common && d.chunk->common) { if (c.bssSize > d.chunk->bssSize) d.chunk->bssSize = c.bssSize; continue; }
                if (c.common) continue;
                if (c.comdat && d.chunk->comdat) continue;          // identical template instance
                if (d.chunk->common) { d = {&c, s.second, m}; continue; }
                if (m->isLibrary && !d.mod->isLibrary) continue;
                if (!m->isLibrary && d.mod->isLibrary) { d = {&c, s.second, m}; continue; }
                if (m->isLibrary && d.mod->isLibrary) continue;
                throw CompileError(strfmt("Linker Error: %s defined in module %s is duplicated in module %s",
                                          s.first.c_str(), d.mod->name.c_str(), m->name.c_str()));
            }
        }
    }

    // imports: symbol -> thunk chunk
    ObjModule* impMod = new ObjModule();
    impMod->name = "IMPORTS";
    impMod->chunks.reserve(8192);
    struct Import { std::string sym, name, dll; Chunk* thunk; };
    std::vector<Import> imports;

    std::vector<Chunk*> work;
    std::vector<std::string> undefs;
    auto markSym = [&](const std::string& s, const std::string& from) {
        if (s.compare(0, 6, "__imp_") == 0) return;
        auto it = syms.find(s);
        if (it == syms.end()) {
            std::string nm = s[0] == '_' ? s.substr(1) : s;
            const char* dll = importDll(nm);
            if (!dll) {
                std::string m = strfmt("Linker Error: Undefined symbol %s in module %s", s.c_str(), from.c_str());
                if (std::find(undefs.begin(), undefs.end(), m) == undefs.end()) undefs.push_back(m);
                return;
            }
            impMod->chunks.emplace_back();
            Chunk& c = impMod->chunks.back();
            c.sec = SEC_CODE; c.align = 8; c.module = "IMPORTS";
            c.bytes = {0xFF, 0x25, 0, 0, 0, 0};         // jmp [rip + __imp_name]
            c.relocs.push_back({2, R_REL32, "__imp_" + nm, 0});
            c.syms.push_back({s, 0});
            c.marked = true;
            syms[s] = {&c, 0, impMod};
            imports.push_back({s, nm, dll, &c});
            return;
        }
        Chunk* c = it->second.chunk;
        if (!c->marked) { c->marked = true; work.push_back(c); }
    };
    markSym(entry, "startup");
    auto drain = [&]() {
        while (!work.empty()) {
            Chunk* c = work.back(); work.pop_back();
            for (auto& r : c->relocs) markSym(r.sym, c->module);
        }
    };
    drain();
    if (!undefs.empty()) {
        std::string all;
        for (size_t i = 0; i < undefs.size(); i++) all += (i ? "\n" : "") + undefs[i];
        throw CompileError(all);
    }
    // C++ static initialization: call the init function of every linked module that has one
    {
        std::vector<std::string> inits = collectInits(mods, [&](const std::string& s) { markSym(s, "startup"); drain(); });
        auto it = syms.find("__rcc_call_inits");
        if (it != syms.end() && !inits.empty()) {
            Asm64 a;
            a.aluImm(5, 8, RSP_, 40);
            for (auto& f : inits) a.call(f);
            a.aluImm(0, 8, RSP_, 40);
            a.ret();
            a.finish();
            it->second.chunk->bytes = a.b;
            it->second.chunk->relocs = a.relocs;
        }
    }

    std::vector<Chunk*> code, data, bss;
    for (ObjModule* m : mods)
        for (Chunk& c : m->chunks) {
            if (!c.marked) continue;
            bool owner = false;
            for (auto& s : c.syms) { auto it = syms.find(s.first); if (it != syms.end() && it->second.chunk == &c) owner = true; }
            if (!owner && !c.syms.empty()) continue;
            if (c.sec == SEC_CODE) code.push_back(&c);
            else if (c.sec == SEC_DATA) data.push_back(&c);
            else bss.push_back(&c);
        }
    for (Chunk& c : impMod->chunks) code.push_back(&c);

    // ---- section layout (RVAs)
    const int SA = 0x1000, FA = 0x200;
    auto alignUp = [](int v, int a) { return (v + a - 1) / a * a; };
    int textRVA = SA;
    int off = 0;
    for (Chunk* c : code) { off = alignUp(off, std::max(1, c->align)); c->base = off; off += c->size(); }
    int textSize = off;

    // .rdata: import directory, ILT, IAT, hint/name table
    std::vector<std::string> dlls;
    for (auto& im : imports) if (std::find(dlls.begin(), dlls.end(), im.dll) == dlls.end()) dlls.push_back(im.dll);
    int rdataRVA = alignUp(textRVA + std::max(textSize, 1), SA);
    std::vector<uint8_t> rdata;
    int idtOff = 0, idtSize = (int)(dlls.size() + 1) * 20;
    int pos = idtSize;
    std::map<std::string, int> iltOff, iatOff;
    for (auto& d : dlls) {
        int n = 0;
        for (auto& im : imports) if (im.dll == d) n++;
        iltOff[d] = pos; pos += (n + 1) * 8;
    }
    int iatStart = pos;
    for (auto& d : dlls) {
        int n = 0;
        for (auto& im : imports) if (im.dll == d) n++;
        iatOff[d] = pos; pos += (n + 1) * 8;
    }
    int iatSize = pos - iatStart;
    std::map<std::string, int> hintOff, dllNameOff;
    for (auto& im : imports) { hintOff[im.name] = pos; pos += 2 + (int)im.name.size() + 1; if (pos & 1) pos++; }
    for (auto& d : dlls) { dllNameOff[d] = pos; pos += (int)d.size() + 1; }
    rdata.assign(alignUp(std::max(pos, 1), 16), 0);
    auto w32 = [](std::vector<uint8_t>& v, int o, uint32_t x) { for (int i = 0; i < 4; i++) v[o + i] = (uint8_t)(x >> (8 * i)); };
    auto w64 = [](std::vector<uint8_t>& v, int o, uint64_t x) { for (int i = 0; i < 8; i++) v[o + i] = (uint8_t)(x >> (8 * i)); };
    std::map<std::string, int> impSlotRVA;   // "__imp_name" -> RVA of IAT slot
    for (size_t di = 0; di < dlls.size(); di++) {
        const std::string& d = dlls[di];
        w32(rdata, idtOff + (int)di * 20 + 0, rdataRVA + iltOff[d]);
        w32(rdata, idtOff + (int)di * 20 + 12, rdataRVA + dllNameOff[d]);
        w32(rdata, idtOff + (int)di * 20 + 16, rdataRVA + iatOff[d]);
        int k = 0;
        for (auto& im : imports) {
            if (im.dll != d) continue;
            uint64_t hn = (uint64_t)(rdataRVA + hintOff[im.name]);
            w64(rdata, iltOff[d] + k * 8, hn);
            w64(rdata, iatOff[d] + k * 8, hn);
            impSlotRVA["__imp_" + im.name] = rdataRVA + iatOff[d] + k * 8;
            k++;
        }
        memcpy(&rdata[dllNameOff[d]], d.c_str(), d.size() + 1);
    }
    for (auto& im : imports) memcpy(&rdata[hintOff[im.name] + 2], im.name.c_str(), im.name.size() + 1);

    // .data (+ .bss as uninitialized tail)
    int dataRVA = alignUp(rdataRVA + (int)rdata.size(), SA);
    off = 0;
    for (Chunk* c : data) { off = alignUp(off, std::max(1, c->align)); c->base = off; off += c->size(); }
    int dataInit = off;
    for (Chunk* c : bss) { off = alignUp(off, std::max(1, c->align)); c->base = off; off += c->size(); }
    int dataVirt = std::max(off, 16);

    auto secRVA = [&](Chunk* c) { return c->sec == SEC_CODE ? textRVA : dataRVA; };
    auto symRVA = [&](const std::string& s) -> long long {
        auto ii = impSlotRVA.find(s);
        if (ii != impSlotRVA.end()) return ii->second;
        auto it = syms.find(s);
        if (it == syms.end()) throw CompileError("Linker Error: Undefined symbol " + s);
        return secRVA(it->second.chunk) + it->second.chunk->base + it->second.offset;
    };

    std::vector<uint8_t> text(textSize, 0xCC), dataBytes(dataInit, 0);
    for (Chunk* c : code) c->rva = secRVA(c) + c->base;
    for (Chunk* c : data) c->rva = secRVA(c) + c->base;
    for (Chunk* c : bss) c->rva = secRVA(c) + c->base;
    for (Chunk* c : code) std::copy(c->bytes.begin(), c->bytes.end(), text.begin() + c->base);
    for (Chunk* c : data) std::copy(c->bytes.begin(), c->bytes.end(), dataBytes.begin() + c->base);

    std::vector<int> absRelocRVAs;
    auto apply = [&](Chunk* c, std::vector<uint8_t>& buf) {
        int baseRVA = secRVA(c) + c->base;
        for (auto& r : c->relocs) {
            int at = c->base + r.offset;
            long long t = symRVA(r.sym);
            if (r.kind == R_REL32) {
                long long v = t + r.addend - (baseRVA + r.offset + 4);
                w32(buf, at, (uint32_t)(int32_t)v);
            } else if (r.kind == R_ABS64) {
                w64(buf, at, imageBase + t + r.addend);
                absRelocRVAs.push_back(baseRVA + r.offset);
            } else throw CompileError("Linker Error: 16-bit fixup in a Windows module");
        }
    };
    for (Chunk* c : code) apply(c, text);
    for (Chunk* c : data) apply(c, dataBytes);

    // .reloc
    std::sort(absRelocRVAs.begin(), absRelocRVAs.end());
    std::vector<uint8_t> reloc;
    for (size_t i = 0; i < absRelocRVAs.size();) {
        int page = absRelocRVAs[i] & ~0xFFF;
        std::vector<uint16_t> ents;
        while (i < absRelocRVAs.size() && (absRelocRVAs[i] & ~0xFFF) == page) { ents.push_back((uint16_t)(0xA000 | (absRelocRVAs[i] & 0xFFF))); i++; }
        if (ents.size() & 1) ents.push_back(0);
        int blk = 8 + 2 * (int)ents.size();
        size_t o = reloc.size();
        reloc.resize(o + blk);
        w32(reloc, (int)o, page);
        w32(reloc, (int)o + 4, blk);
        for (size_t k = 0; k < ents.size(); k++) { reloc[o + 8 + 2 * k] = (uint8_t)ents[k]; reloc[o + 9 + 2 * k] = (uint8_t)(ents[k] >> 8); }
    }
    if (reloc.empty()) { reloc.assign(12, 0); w32(reloc, 0, textRVA); w32(reloc, 4, 12); }
    int relocRVA = alignUp(dataRVA + dataVirt, SA);
    int imageSize = alignUp(relocRVA + (int)reloc.size(), SA);

    // ---- file layout
    struct Sec { const char* name; int rva, vsize, raw, rawSize; uint32_t ch; std::vector<uint8_t>* bytes; };
    std::vector<Sec> secs = {
        {".text", textRVA, std::max(textSize, 1), 0, 0, 0x60000020, &text},
        {".rdata", rdataRVA, (int)rdata.size(), 0, 0, 0x40000040, &rdata},
        {".data", dataRVA, dataVirt, 0, 0, 0xC0000040, &dataBytes},
        {".reloc", relocRVA, (int)reloc.size(), 0, 0, 0x42000040, &reloc}};
    int hdrSize = alignUp(0x80 + 4 + 20 + 240 + 40 * (int)secs.size(), FA);
    int filePos = hdrSize;
    for (auto& s : secs) {
        s.rawSize = alignUp((int)s.bytes->size(), FA);
        s.raw = s.rawSize ? filePos : 0;
        filePos += s.rawSize;
    }
    std::vector<uint8_t> f(filePos, 0);
    auto W16 = [&](int o, int v) { f[o] = (uint8_t)v; f[o + 1] = (uint8_t)(v >> 8); };
    auto W32 = [&](int o, uint32_t v) { for (int i = 0; i < 4; i++) f[o + i] = (uint8_t)(v >> (8 * i)); };
    auto W64 = [&](int o, uint64_t v) { for (int i = 0; i < 8; i++) f[o + i] = (uint8_t)(v >> (8 * i)); };
    // DOS stub
    f[0] = 'M'; f[1] = 'Z';
    W16(2, 0x90); W16(4, 3); W16(8, 4); W16(0x0C, 0xFFFF); W16(0x10, 0xB8); W16(0x18, 0x40);
    W32(0x3C, 0x80);
    static const uint8_t stub[] = {0x0E, 0x1F, 0xBA, 0x0E, 0x00, 0xB4, 0x09, 0xCD, 0x21, 0xB8, 0x01, 0x4C, 0xCD, 0x21};
    memcpy(&f[0x40], stub, sizeof stub);
    const char* msg = "This program requires Windows.\r\r\n$";
    memcpy(&f[0x4E], msg, strlen(msg));
    // PE header
    int p = 0x80;
    f[p] = 'P'; f[p + 1] = 'E';
    int coff = p + 4;
    W16(coff + 0, 0x8664);
    W16(coff + 2, (int)secs.size());
    W32(coff + 4, 0);
    W16(coff + 16, 240);
    W16(coff + 18, 0x0022);
    int opt = coff + 20;
    W16(opt + 0, 0x20B);
    f[opt + 2] = 1; f[opt + 3] = 0;
    W32(opt + 4, secs[0].rawSize);
    W32(opt + 8, secs[1].rawSize + secs[2].rawSize + secs[3].rawSize);
    W32(opt + 12, dataVirt - dataInit);
    long long entryRVA = symRVA(entry);
    W32(opt + 16, (uint32_t)entryRVA);
    W32(opt + 20, textRVA);
    W64(opt + 24, imageBase);
    W32(opt + 32, SA);
    W32(opt + 36, FA);
    W16(opt + 40, 6); W16(opt + 42, 0);         // OS version
    W16(opt + 44, 0); W16(opt + 46, 0);         // image version
    W16(opt + 48, 6); W16(opt + 50, 0);         // subsystem version
    W32(opt + 56, imageSize);
    W32(opt + 60, hdrSize);
    W16(opt + 68, g_target.gui ? 2 : 3);
    W16(opt + 70, 0x8160);                       // dynamic base, high-entropy VA, NX, terminal-server aware
    W64(opt + 72, 0x100000); W64(opt + 80, 0x1000);
    W64(opt + 88, 0x100000); W64(opt + 96, 0x1000);
    W32(opt + 108, 16);
    int dd = opt + 112;
    if (!dlls.empty()) {
        W32(dd + 8, rdataRVA + idtOff); W32(dd + 12, idtSize);            // import table
        W32(dd + 12 * 8, rdataRVA + iatStart); W32(dd + 12 * 8 + 4, iatSize);   // IAT
    }
    W32(dd + 5 * 8, relocRVA); W32(dd + 5 * 8 + 4, (uint32_t)reloc.size());  // base relocations
    int sh = opt + 240;
    for (size_t i = 0; i < secs.size(); i++) {
        int o = sh + (int)i * 40;
        memcpy(&f[o], secs[i].name, strlen(secs[i].name));
        W32(o + 8, secs[i].vsize);
        W32(o + 12, secs[i].rva);
        W32(o + 16, secs[i].rawSize);
        W32(o + 20, secs[i].raw);
        W32(o + 36, secs[i].ch);
        if (secs[i].rawSize) std::copy(secs[i].bytes->begin(), secs[i].bytes->end(), f.begin() + secs[i].raw);
    }

    if (mapText) {
        std::string& s = *mapText;
        s += " Target: Windows x64 (PE32+)\n\n";
        s += strfmt(" .text   RVA %08X  size %08X\n .rdata  RVA %08X  size %08X\n .data   RVA %08X  size %08X (initialized %08X)\n\n",
                    textRVA, textSize, rdataRVA, (int)rdata.size(), dataRVA, dataVirt, dataInit);
        s += "  Address              Publics by Value\n\n";
        std::vector<std::pair<long long, std::string>> list;
        for (auto& kv : syms) {
            if (!kv.second.chunk->marked || kv.first[0] == '@') continue;
            list.push_back({(long long)imageBase + symRVA(kv.first), kv.first});
        }
        std::sort(list.begin(), list.end());
        for (auto& pr : list) s += strfmt(" %016llX     %s\n", pr.first, pr.second.c_str());
        s += "\n Imports:\n";
        for (auto& im : imports) s += strfmt("   %-14s %s\n", im.dll.c_str(), im.name.c_str());
    }
    return f;
}

// ------------------------------------------------------------------ x64 runtime module
static void addChunk64(ObjModule* m, Asm64& a, const std::string& name) {
    a.finish();
    Chunk c;
    c.sec = SEC_CODE;
    c.align = 16;
    c.bytes = a.b;
    c.relocs = a.relocs;
    c.syms.push_back({name, 0});
    m->chunks.push_back(c);
}

ObjModule* buildRuntimeModule64() {
    ObjModule* m = new ObjModule();
    m->name = "C0W64";
    m->isLibrary = true;
    {
        Asm64 a;   // C++ static initialization (filled in by the linker)
        a.ret();
        addChunk64(m, a, "__rcc_call_inits");
    }
    {
        Asm64 a;   // entry: align the stack, run the C startup, exit with its result
        a.aluImm(5, 8, RSP_, 40);
        a.call("__c0main");
        a.movRR(4, RCX, RAX);
        a.call("_ExitProcess");
        addChunk64(m, a, "__start");
    }
    {
        Asm64 a;   // int setjmp(jmp_buf b): rbx rbp rsi rdi r12-r15 rsp rip
        int regs[] = {RBX, RBP_, RSI_, RDI_, R12, R13, R14, R15};
        for (int i = 0; i < 8; i++) a.store(8, M64::at(RCX, i * 8), regs[i]);
        a.lea(RDX, M64::at(RSP_, 8));
        a.store(8, M64::at(RCX, 64), RDX);
        a.load(8, RDX, M64::at(RSP_, 0));
        a.store(8, M64::at(RCX, 72), RDX);
        a.alu(6, 4, RAX, RAX);
        a.ret();
        addChunk64(m, a, "_setjmp");
    }
    {
        Asm64 a;   // void longjmp(jmp_buf b, int v)
        int regs[] = {RBX, RBP_, RSI_, RDI_, R12, R13, R14, R15};
        a.movRR(4, RAX, RDX);
        int isz = tyInt->size;
        if (isz == 2) a.extend(RAX, 2, false);
        int ok = a.newLabel();
        a.test(4, RAX, RAX);
        a.jcc(C_NE, ok);
        a.movImm(RAX, 1);
        a.bind(ok);
        for (int i = 0; i < 8; i++) a.load(8, regs[i], M64::at(RCX, i * 8));
        a.load(8, RSP_, M64::at(RCX, 64));
        a.load(8, RDX, M64::at(RCX, 72));
        a.jmpR(RDX);
        addChunk64(m, a, "_longjmp");
    }
    return m;
}
