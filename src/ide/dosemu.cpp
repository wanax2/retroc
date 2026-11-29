// dosemu.cpp - DOS and BIOS services for the built-in 8086 machine
#include "dosemu.h"
#include <chrono>
#include <ctime>
#include <filesystem>
#include <algorithm>
#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace emu {

static const uint16_t ENV_SEG = 0x0F00, PSP_SEG = 0x0FF0, LOAD_SEG = 0x1000, TOP_SEG = 0x9FFF;

static long long nowMs() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

DosMachine::DosMachine() : memory(MEM_SIZE, 0) {
    cpu.mem = memory.data();
    cpu.trap = [this](int n) { trap(n); };
    cpu.portIn = [this](uint16_t p) -> uint8_t {
        if (p == 0x3DA) { static uint8_t t = 0; t ^= 9; return t; }   // VGA status: toggle retrace bits
        if (p == 0x60) return 0;
        if (p == 0x61) return 0;
        return 0xFF;
    };
    cpu.portOut = [](uint16_t, uint8_t) {};
}

DosMachine::~DosMachine() {
    for (auto& h : handles) if (h.second.f) fclose(h.second.f);
}

// ------------------------------------------------------------------ memory blocks (MCB chain)
void DosMachine::writeMcbs() {
    std::sort(blocks.begin(), blocks.end(), [](const Block& a, const Block& b) { return a.seg < b.seg; });
    struct M { uint16_t seg, paras, owner; };
    std::vector<M> all;
    uint16_t cur = memStart;
    for (auto& b : blocks) {
        if (b.seg - 1 > cur) all.push_back({(uint16_t)(cur + 1), (uint16_t)(b.seg - 1 - cur - 1), 0});
        all.push_back({b.seg, b.paras, b.owner});
        cur = (uint16_t)(b.seg + b.paras);
    }
    if (cur < TOP_SEG) all.push_back({(uint16_t)(cur + 1), (uint16_t)(TOP_SEG - cur - 1), 0});
    for (size_t i = 0; i < all.size(); i++) {
        uint32_t a = (uint32_t)(all[i].seg - 1) * 16;
        memory[a] = i + 1 == all.size() ? 'Z' : 'M';
        memory[a + 1] = (uint8_t)all[i].owner; memory[a + 2] = (uint8_t)(all[i].owner >> 8);
        memory[a + 3] = (uint8_t)all[i].paras; memory[a + 4] = (uint8_t)(all[i].paras >> 8);
    }
}

uint16_t DosMachine::freeAfter(uint16_t seg) {
    uint16_t nxt = TOP_SEG;
    for (auto& b : blocks) if (b.seg > seg && b.seg - 1 < nxt) nxt = (uint16_t)(b.seg - 1);
    return (uint16_t)(nxt - seg);
}

int DosMachine::memAlloc(uint16_t paras, uint16_t* largest) {
    std::sort(blocks.begin(), blocks.end(), [](const Block& a, const Block& b) { return a.seg < b.seg; });
    std::vector<std::pair<int, int>> gaps;
    int c = memStart;
    for (auto& b : blocks) { gaps.push_back({c + 1, b.seg - 1 - (c + 1)}); c = b.seg + b.paras; }
    gaps.push_back({c + 1, TOP_SEG - (c + 1)});
    int best = 0;
    for (auto& g : gaps) {
        if (g.second >= paras) {
            blocks.push_back({(uint16_t)g.first, paras, pspSeg});
            writeMcbs();
            return g.first;
        }
        best = std::max(best, g.second);
    }
    *largest = (uint16_t)std::max(0, best);
    return -1;
}

bool DosMachine::memResize(uint16_t seg, uint16_t paras, uint16_t* maxp) {
    for (auto& b : blocks) {
        if (b.seg != seg) continue;
        uint16_t m = freeAfter(seg);
        if (paras <= m) { b.paras = paras; writeMcbs(); return true; }
        *maxp = m;
        return false;
    }
    *maxp = 0;
    return false;
}

bool DosMachine::memFree(uint16_t seg) {
    for (size_t i = 0; i < blocks.size(); i++)
        if (blocks[i].seg == seg) { blocks.erase(blocks.begin() + i); writeMcbs(); return true; }
    return false;
}

// ------------------------------------------------------------------ loading
bool DosMachine::load(const std::string& path, const std::vector<std::string>& args, std::string* err) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) { *err = "Can't open " + path; return false; }
    std::vector<uint8_t> data;
    uint8_t buf[65536];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) data.insert(data.end(), buf, buf + n);
    fclose(f);
    std::fill(memory.begin(), memory.end(), 0);
    pspSeg = PSP_SEG;
    memStart = ENV_SEG - 2;
    blocks = {{ENV_SEG, 0x10, 8}, {PSP_SEG, (uint16_t)(TOP_SEG - PSP_SEG), PSP_SEG}};
    uint16_t ss, sp, cs, ip;
    if (data.size() < 2 || data[0] != 'M' || data[1] != 'Z') {
        isCom = true;
        if (data.size() > 0xFF00) { *err = "COM file too large"; return false; }
        std::copy(data.begin(), data.end(), memory.begin() + PSP_SEG * 16 + 0x100);
        ss = 0; sp = 0xFFFE; cs = 0; ip = 0x100;
        loadSeg = PSP_SEG;
    } else {
        isCom = false;
        auto w = [&](int o) { return (uint16_t)(data[o] | (data[o + 1] << 8)); };
        if (data.size() < 0x1C) { *err = "Bad EXE header"; return false; }
        uint16_t cblp = w(2), cp = w(4), crlc = w(6), cparhdr = w(8);
        ss = w(0x0E); sp = w(0x10); ip = w(0x14); cs = w(0x16);
        uint16_t lfarlc = w(0x18);
        size_t size = (size_t)cp * 512 - (cblp ? 512 - cblp : 0);
        if (size > data.size()) size = data.size();
        size_t hdr = (size_t)cparhdr * 16;
        if (hdr > size) { *err = "Bad EXE header"; return false; }
        if (size - hdr > (size_t)(TOP_SEG - LOAD_SEG) * 16) { *err = "Program too big to fit in memory"; return false; }
        std::copy(data.begin() + hdr, data.begin() + size, memory.begin() + LOAD_SEG * 16);
        for (int i = 0; i < crlc; i++) {
            size_t ro = lfarlc + 4 * i;
            if (ro + 4 > data.size()) break;
            uint16_t off = w((int)ro), seg = w((int)ro + 2);
            uint32_t a = ((uint32_t)(LOAD_SEG + seg) * 16 + off) & 0xFFFFF;
            uint16_t v = (uint16_t)(memory[a] | (memory[a + 1] << 8));
            v = (uint16_t)(v + LOAD_SEG);
            memory[a] = (uint8_t)v; memory[a + 1] = (uint8_t)(v >> 8);
        }
        loadSeg = LOAD_SEG;
    }
    // environment
    std::string prog = fs::path(path).filename().string();
    for (auto& c : prog) c = (char)toupper((unsigned char)c);
    std::string env = std::string("PATH=C:\\") + '\0' + "COMSPEC=C:\\COMMAND.COM" + '\0' + "RETRO=1" + '\0' + '\0' +
                      std::string("\x01\x00", 2) + "C:\\" + prog + '\0';
    std::copy(env.begin(), env.end(), memory.begin() + ENV_SEG * 16);
    // PSP
    uint32_t p = PSP_SEG * 16;
    memory[p] = 0xCD; memory[p + 1] = 0x20;
    memory[p + 2] = (uint8_t)TOP_SEG; memory[p + 3] = (uint8_t)(TOP_SEG >> 8);
    memory[p + 0x2C] = (uint8_t)ENV_SEG; memory[p + 0x2D] = (uint8_t)(ENV_SEG >> 8);
    std::string tail;
    for (auto& a : args) tail += " " + a;
    if (tail.size() > 126) tail.resize(126);
    memory[p + 0x80] = (uint8_t)tail.size();
    std::copy(tail.begin(), tail.end(), memory.begin() + p + 0x81);
    memory[p + 0x81 + tail.size()] = 0x0D;
    writeMcbs();
    // BIOS: interrupt vectors point at "F1 nn / IRET" stubs in ROM
    for (int i = 0; i < 256; i++) {
        uint32_t a = 0xF0000 + i * 4;
        memory[a] = 0xF1; memory[a + 1] = (uint8_t)i; memory[a + 2] = 0xCF; memory[a + 3] = 0x90;
        memory[i * 4] = (uint8_t)(i * 4); memory[i * 4 + 1] = (uint8_t)((i * 4) >> 8);
        memory[i * 4 + 2] = 0x00; memory[i * 4 + 3] = 0xF0;
    }
    // BIOS data area
    memory[0x410] = 0x23; memory[0x411] = 0x00;        // equipment: FPU, colour 80x25
    memory[0x413] = (uint8_t)640; memory[0x414] = (uint8_t)(640 >> 8);
    memory[0x449] = 3;
    memory[0x44A] = 80;
    memory[0x463] = 0xD4; memory[0x464] = 0x03;        // CRTC port
    memory[0x484] = 24;
    memory[0x485] = 16;
    videoMode = 3;
    for (int i = 0; i < 80 * 25; i++) { memory[0xB8000 + i * 2] = ' '; memory[0xB8000 + i * 2 + 1] = 0x07; }
    setCursor(0, 0);
    screenVersion++;
    // CPU
    cpu = Cpu();
    cpu.mem = memory.data();
    cpu.trap = [this](int n) { trap(n); };
    cpu.portIn = [](uint16_t pt) -> uint8_t { if (pt == 0x3DA) { static uint8_t t = 0; t ^= 9; return t; } return pt == 0x60 || pt == 0x61 ? 0 : 0xFF; };
    cpu.portOut = [](uint16_t, uint8_t) {};
    cpu.fpu.reset();
    uint16_t base = isCom ? PSP_SEG : LOAD_SEG;
    cpu.s[DS] = cpu.s[ES] = PSP_SEG;
    cpu.s[SS] = (uint16_t)(base + ss);
    cpu.r[SP] = sp;
    cpu.s[CS] = (uint16_t)(base + cs);
    cpu.ip = ip;
    cpu.flags = 0xF202;
    // files
    for (auto& h : handles) if (h.second.f) fclose(h.second.f);
    handles.clear();
    handles[0] = {nullptr, 1, ""};
    handles[1] = {nullptr, 2, ""};
    handles[2] = {nullptr, 2, ""};
    handles[3] = {nullptr, 3, ""};
    handles[4] = {nullptr, 4, ""};
    dtaSeg = PSP_SEG; dtaOff = 0x80;
    finds.clear();
    exited = false; exitCode = 0;
    waitingForKey = false;
    lineBuffer.clear(); lineReady = false;
    lastTickInstr = 0;
    startMs = nowMs();
    {
        time_t t = time(nullptr);
        struct tm* lt = localtime(&t);
        tickBase = (uint32_t)((lt->tm_hour * 3600 + lt->tm_min * 60 + lt->tm_sec) * 18.2065);
    }
    uint32_t tk = tickBase;
    memcpy(&memory[0x46C], &tk, 4);
    return true;
}

// ------------------------------------------------------------------ helpers
std::string DosMachine::readAsciiz(uint16_t seg, uint16_t off) {
    std::string s;
    for (int i = 0; i < 260; i++) {
        uint8_t c = cpu.rb(seg, (uint16_t)(off + i));
        if (!c) break;
        s += (char)c;
    }
    return s;
}

std::string DosMachine::hostPath(const std::string& dos) {
    std::string p = dos;
    for (auto& c : p) if (c == '\\') c = '/';
    if (p.size() > 1 && p[1] == ':') p = p.substr(2);
    std::string rel;
    if (!p.empty() && p[0] == '/') rel = p.substr(p.find_first_not_of('/') == std::string::npos ? p.size() : p.find_first_not_of('/'));
    else {
        std::string d = dosDir;
        for (auto& c : d) if (c == '\\') c = '/';
        rel = d.empty() ? p : d + "/" + p;
    }
    // resolve each component case-insensitively
    fs::path cur = hostDir.empty() ? fs::path(".") : fs::path(hostDir);
    size_t i = 0;
    while (i <= rel.size()) {
        size_t j = rel.find('/', i);
        if (j == std::string::npos) j = rel.size();
        std::string comp = rel.substr(i, j - i);
        i = j + 1;
        if (comp.empty() || comp == ".") continue;
        if (comp == "..") { cur = cur.parent_path(); continue; }
        fs::path next = cur / comp;
        std::error_code ec;
        if (!fs::exists(next, ec) && fs::is_directory(cur, ec)) {
            std::string lc = comp;
            for (auto& c : lc) c = (char)tolower((unsigned char)c);
            for (auto& e : fs::directory_iterator(cur, ec)) {
                std::string n = e.path().filename().string();
                std::string ln = n;
                for (auto& c : ln) c = (char)tolower((unsigned char)c);
                if (ln == lc) { next = e.path(); break; }
            }
        }
        cur = next;
    }
    return cur.string();
}

void DosMachine::scroll(int top, int left, int bottom, int right, int lines, uint8_t attr, bool up) {
    int nr = rows(), nc = cols();
    if (bottom >= nr) bottom = nr - 1;
    if (right >= nc) right = nc - 1;
    if (top > bottom || left > right) return;
    int height = bottom - top + 1;
    if (lines <= 0 || lines > height) lines = height;
    uint8_t* v = &memory[videoBase()];
    auto cell = [&](int r, int c) { return v + (r * nc + c) * 2; };
    if (up) {
        for (int r = top; r <= bottom - lines; r++)
            for (int c = left; c <= right; c++) { cell(r, c)[0] = cell(r + lines, c)[0]; cell(r, c)[1] = cell(r + lines, c)[1]; }
        for (int r = bottom - lines + 1; r <= bottom; r++)
            for (int c = left; c <= right; c++) { cell(r, c)[0] = ' '; cell(r, c)[1] = attr; }
    } else {
        for (int r = bottom; r >= top + lines; r--)
            for (int c = left; c <= right; c++) { cell(r, c)[0] = cell(r - lines, c)[0]; cell(r, c)[1] = cell(r - lines, c)[1]; }
        for (int r = top; r < top + lines; r++)
            for (int c = left; c <= right; c++) { cell(r, c)[0] = ' '; cell(r, c)[1] = attr; }
    }
    screenVersion++;
}

void DosMachine::ttyChar(uint8_t c, int attr) {
    if (graphicsMode()) return;
    int row = cursorRow(), col = cursorCol();
    int nr = rows(), nc = cols();
    uint8_t* v = &memory[videoBase()];
    switch (c) {
    case 7: return;
    case 8: if (col > 0) col--; break;
    case 10: row++; break;
    case 13: col = 0; break;
    default:
        if (row < nr && col < nc) {
            v[(row * nc + col) * 2] = c;
            if (attr >= 0) v[(row * nc + col) * 2 + 1] = (uint8_t)attr;
        }
        col++;
        if (col >= nc) { col = 0; row++; }
    }
    if (row >= nr) {
        uint8_t a = v[((nr - 1) * nc + nc - 1) * 2 + 1];
        if (!a) a = 7;
        scroll(0, 0, nr - 1, nc - 1, 1, a, true);
        row = nr - 1;
    }
    setCursor(row, col);
    screenVersion++;
}

void DosMachine::consoleOut(const std::string& s) {
    if (batch) {
        output += s;
        if (echoOutput) { fwrite(s.data(), 1, s.size(), stdout); fflush(stdout); }
    }
    for (char c : s) ttyChar((uint8_t)c);
}

bool DosMachine::getKey(uint16_t* k, bool remove) {
    if (batch) {
        if (stdinData.empty()) return false;
        uint8_t c = (uint8_t)stdinData[0];
        if (c == 0x0A) c = 0x0D;
        if (remove) stdinData.erase(0, 1);
        *k = c;
        return true;
    }
    if (keys.empty()) return false;
    *k = keys.front();
    if (remove) keys.pop_front();
    return true;
}

bool DosMachine::blockForKey() {
    if (batch) return false;
    cpu.ip -= 2;                      // re-execute the service trap when a key has arrived
    cpu.stop = Cpu::TRAPPED_STOP;
    waitingForKey = true;
    return true;
}

void DosMachine::updateTicks() {
    uint32_t tk;
    if (batch) tk = tickBase + (uint32_t)(cpu.icount / 50000);
    else tk = tickBase + (uint32_t)((nowMs() - startMs) * 182 / 10000);
    uint32_t old;
    memcpy(&old, &memory[0x46C], 4);
    if (tk == old) return;
    memcpy(&memory[0x46C], &tk, 4);
    // a program that hooked the timer gets its interrupt
    if (!cpu.flag(F_IF)) return;
    auto hooked = [&](int n) { return !(memory[n * 4 + 3] == 0xF0 && memory[n * 4 + 2] == 0 && memory[n * 4] == (uint8_t)(n * 4)); };
    if (hooked(8)) cpu.interrupt(8);
    else if (hooked(0x1C)) cpu.interrupt(0x1C);
}

int DosMachine::allocHandle() {
    int h = 5;
    while (handles.count(h)) h++;
    return h < 255 ? h : -1;
}

// ------------------------------------------------------------------ running
DosMachine::Result DosMachine::run(uint64_t maxInstr, const std::set<uint32_t>* breaks) {
    if (exited) return R_EXIT;
    if (cpu.stop == Cpu::TRAPPED_STOP && waitingForKey) {
        uint16_t k;
        if (!getKey(&k, false)) return R_WAITKEY;
        cpu.stop = Cpu::RUNNING;
        waitingForKey = false;
    }
    for (uint64_t i = 0; i < maxInstr; i++) {
        if ((cpu.icount & 1023) == 0) updateTicks();
        if (breaks && i > 0 && !breaks->empty() && breaks->count(Cpu::lin(cpu.s[CS], cpu.ip))) return R_BREAK;
        if (!cpu.step()) {
            if (exited) return R_EXIT;
            if (waitingForKey) return R_WAITKEY;
            if (cpu.stop == Cpu::HALTED) {
                if (cpu.flag(F_IF)) { cpu.stop = Cpu::RUNNING; cpu.ip = (uint16_t)(cpu.faultIP + 1); continue; }
                errorText = "The CPU halted with interrupts disabled";
            } else if (cpu.stop == Cpu::BAD_OPCODE) {
                char b[96];
                snprintf(b, sizeof b, "Invalid instruction %02X at %04X:%04X", cpu.rb(cpu.faultCS, cpu.faultIP), cpu.faultCS, cpu.faultIP);
                errorText = b;
            } else if (cpu.stop == Cpu::TRAPPED_STOP && !errorText.empty()) {
            } else errorText = "The program stopped";
            return R_ERROR;
        }
        if (ctrlBreak) { ctrlBreak = false; return R_BREAK; }
    }
    return R_LIMIT;
}

// ------------------------------------------------------------------ services
void DosMachine::trap(int n) {
    try {
        switch (n) {
        case 0x00:
            consoleOut("Divide error\r\n");
            exited = true; exitCode = 0xFF; cpu.stop = Cpu::TRAPPED_STOP;
            return;
        case 0x10: int10(); break;
        case 0x16: int16(); break;
        case 0x21: int21(); break;
        case 0x20: exited = true; exitCode = 0; cpu.stop = Cpu::TRAPPED_STOP; return;
        case 0x1A: {
            uint8_t a = ah();
            if (a == 0) {
                updateTicks();
                uint32_t tk; memcpy(&tk, &memory[0x46C], 4);
                cpu.r[CX] = (uint16_t)(tk >> 16); cpu.r[DX] = (uint16_t)tk; cpu.r[AX] &= 0xFF00;
            } else if (a == 2 || a == 4) {
                time_t t = time(nullptr);
                struct tm* lt = localtime(&t);
                auto bcd = [](int v) { return (uint8_t)(((v / 10) << 4) | (v % 10)); };
                if (a == 2) { cpu.r[CX] = (uint16_t)((bcd(lt->tm_hour) << 8) | bcd(lt->tm_min)); cpu.r[DX] = (uint16_t)(bcd(lt->tm_sec) << 8); }
                else { int y = lt->tm_year + 1900; cpu.r[CX] = (uint16_t)((bcd(y / 100) << 8) | bcd(y % 100)); cpu.r[DX] = (uint16_t)((bcd(lt->tm_mon + 1) << 8) | bcd(lt->tm_mday)); }
                setCF(false);
            }
            break;
        }
        case 0x11: cpu.r[AX] = 0x0023; break;
        case 0x12: cpu.r[AX] = 640; break;
        case 0x15:
            if (ah() == 0x86) setCF(false);
            else { setCF(true); cpu.r[AX] = (uint16_t)((0x86 << 8) | al()); }
            break;
        case 0x2F: if (ah() == 0x16 || ah() == 0x43) cpu.r[AX] = (uint16_t)(cpu.r[AX] & 0xFF00); else cpu.r[AX] &= 0xFF00; break;
        case 0x33: cpu.r[AX] = 0; break;
        case 0x23: exited = true; exitCode = 3; cpu.stop = Cpu::TRAPPED_STOP; return;
        case 0x24: cpu.r[AX] = (uint16_t)((cpu.r[AX] & 0xFF00) | 3); break;
        default: break;
        }
    } catch (std::exception& e) {
        errorText = std::string("Emulator error: ") + e.what();
        cpu.stop = Cpu::TRAPPED_STOP;
        return;
    }
    if (cpu.stop != Cpu::RUNNING) return;
    // IRET restores FLAGS from the stack: carry the service's CF and ZF into that copy
    uint16_t sp = cpu.r[SP];
    uint16_t saved = cpu.rw(cpu.s[SS], (uint16_t)(sp + 4));
    saved = (uint16_t)((saved & ~0x41) | (cpu.flags & 0x41));
    cpu.ww(cpu.s[SS], (uint16_t)(sp + 4), saved);
}

void DosMachine::int10() {
    uint8_t a = ah();
    int nc = cols();
    uint8_t* v = &memory[videoBase()];
    switch (a) {
    case 0x00: {
        int m = al() & 0x7F;
        videoMode = m;
        memory[0x449] = (uint8_t)m;
        memory[0x44A] = (uint8_t)(m <= 1 ? 40 : 80);
        memory[0x484] = 24;
        if (!(al() & 0x80) && !graphicsMode()) for (int i = 0; i < 80 * 25; i++) { v[i * 2] = ' '; v[i * 2 + 1] = 7; }
        setCursor(0, 0);
        screenVersion++;
        return;
    }
    case 0x01: return;
    case 0x02: setCursor(cpu.r[DX] >> 8, cpu.r[DX] & 0xFF); screenVersion++; return;
    case 0x03: cpu.r[DX] = (uint16_t)((cursorRow() << 8) | cursorCol()); cpu.r[CX] = 0x0607; return;
    case 0x05: return;
    case 0x06: case 0x07:
        scroll(cpu.r[CX] >> 8, cpu.r[CX] & 0xFF, cpu.r[DX] >> 8, cpu.r[DX] & 0xFF, al(), (uint8_t)(cpu.r[BX] >> 8), a == 0x06);
        return;
    case 0x08: {
        int row = cursorRow(), col = cursorCol();
        if (graphicsMode()) { cpu.r[AX] = 0; return; }
        cpu.r[AX] = (uint16_t)(v[(row * nc + col) * 2] | (v[(row * nc + col) * 2 + 1] << 8));
        return;
    }
    case 0x09: case 0x0A: {
        int row = cursorRow(), col = cursorCol();
        int cnt = cpu.r[CX];
        if (batch) {
            std::string s(cnt, (char)al());
            output += s;
            if (echoOutput) { fwrite(s.data(), 1, s.size(), stdout); fflush(stdout); }
        }
        if (graphicsMode()) return;
        for (int i = 0; i < cnt; i++) {
            int p = row * nc + col + i;
            if (p >= nc * rows()) break;
            v[p * 2] = al();
            if (a == 0x09) v[p * 2 + 1] = (uint8_t)cpu.r[BX];
        }
        screenVersion++;
        return;
    }
    case 0x0E:
        if (batch) {
            output += (char)al();
            if (echoOutput) { fputc(al(), stdout); fflush(stdout); }
        }
        ttyChar(al());
        return;
    case 0x0F: cpu.r[AX] = (uint16_t)((memory[0x44A] << 8) | videoMode); cpu.r[BX] &= 0x00FF; return;
    case 0x10: return;
    case 0x11:
        if (al() == 0x30) { cpu.s[ES] = 0xF000; cpu.r[BP] = 0xFA6E; cpu.r[CX] = 8; cpu.r[DX] = 24; }
        return;
    case 0x12:
        if ((cpu.r[BX] & 0xFF) == 0x10) { cpu.r[BX] = 0x0003; cpu.r[CX] = 0x0009; }
        return;
    case 0x1A: if (al() == 0) { cpu.r[AX] = 0x001A; cpu.r[BX] = 0x0008; } return;
    default: return;
    }
}

void DosMachine::int16() {
    uint8_t a = ah();
    uint16_t k;
    switch (a) {
    case 0x00: case 0x10:
        if (!getKey(&k, true)) {
            if (blockForKey()) return;
            k = 0x1B;      // batch mode, no more input: Esc
        }
        cpu.r[AX] = k;
        return;
    case 0x01: case 0x11:
        if (getKey(&k, false)) { cpu.setFlag(F_ZF, false); cpu.r[AX] = k; }
        else cpu.setFlag(F_ZF, true);
        return;
    case 0x02: case 0x12: cpu.r[AX] &= 0xFF00; return;
    default: return;
    }
}

static bool wildMatch(const std::string& pat, const std::string& name) {
    // DOS style: "*.*" matches everything, '?' one character, '*' the rest of the name / extension
    std::string P = pat, N = name;
    for (auto& c : P) c = (char)toupper((unsigned char)c);
    for (auto& c : N) c = (char)toupper((unsigned char)c);
    auto split = [](const std::string& s, std::string& b, std::string& e) {
        size_t d = s.rfind('.');
        if (d == std::string::npos) { b = s; e = ""; } else { b = s.substr(0, d); e = s.substr(d + 1); }
    };
    std::string pb, pe, nb, ne;
    split(P, pb, pe);
    split(N, nb, ne);
    if (P.find('.') == std::string::npos) pe = "";
    auto part = [](const std::string& p, const std::string& n) {
        size_t i = 0;
        for (; i < p.size(); i++) {
            if (p[i] == '*') return true;
            if (i >= n.size()) { if (p[i] != '?') return false; continue; }
            if (p[i] != '?' && p[i] != n[i]) return false;
        }
        return i >= n.size();
    };
    if (P == "*.*" || P == "*") return true;
    return part(pb, nb) && part(pe, ne);
}

bool DosMachine::findNext(uint32_t dta) {
    auto it = finds.find(dta);
    if (it == finds.end()) return false;
    FindState& st = it->second;
    while (st.next < st.names.size()) {
        std::string n = st.names[st.next], hp = st.paths[st.next];
        st.next++;
        std::error_code ec;
        bool dir = fs::is_directory(hp, ec);
        if (dir && !(st.attr & 0x10)) continue;
        uintmax_t size = dir ? 0 : fs::file_size(hp, ec);
        if (ec) size = 0;
        uint8_t* d = &memory[dta];
        memset(d + 21, 0, 22);
        d[21] = dir ? 0x10 : 0x20;
        std::string up = n;
        for (auto& c : up) c = (char)toupper((unsigned char)c);
        if (up.size() > 12) up = up.substr(0, 12);
        d[26] = (uint8_t)size; d[27] = (uint8_t)(size >> 8); d[28] = (uint8_t)(size >> 16); d[29] = (uint8_t)(size >> 24);
        // time and date of the file
        auto ft = fs::last_write_time(hp, ec);
        if (!ec) {
            auto sctp = std::chrono::time_point_cast<std::chrono::system_clock::duration>(ft - fs::file_time_type::clock::now() + std::chrono::system_clock::now());
            time_t tt = std::chrono::system_clock::to_time_t(sctp);
            struct tm* lt = localtime(&tt);
            if (lt) {
                uint16_t t = (uint16_t)((lt->tm_hour << 11) | (lt->tm_min << 5) | (lt->tm_sec / 2));
                uint16_t dd = (uint16_t)(((lt->tm_year - 80) << 9) | ((lt->tm_mon + 1) << 5) | lt->tm_mday);
                d[22] = (uint8_t)t; d[23] = (uint8_t)(t >> 8); d[24] = (uint8_t)dd; d[25] = (uint8_t)(dd >> 8);
            }
        }
        memcpy(d + 30, up.c_str(), up.size() + 1);
        return true;
    }
    finds.erase(it);
    return false;
}

void DosMachine::int21() {
    uint8_t a = ah();
    uint16_t bx = cpu.r[BX], cx = cpu.r[CX], dx = cpu.r[DX];
    uint16_t ds = cpu.s[DS], es = cpu.s[ES];
    uint16_t k;
    auto echo = [&](uint8_t c) { if (c == 0x0D) consoleOut("\r"); else consoleOut(std::string(1, (char)c)); };
    switch (a) {
    case 0x00: exited = true; exitCode = 0; cpu.stop = Cpu::TRAPPED_STOP; return;
    case 0x01: case 0x07: case 0x08:
        if (!getKey(&k, true)) {
            if (blockForKey()) return;
            k = 0x1A;
        }
        if (a == 0x01) echo((uint8_t)k);
        cpu.r[AX] = (uint16_t)((a << 8) | (k & 0xFF));
        return;
    case 0x02: case 0x05: consoleOut(std::string(1, (char)(dx & 0xFF))); return;
    case 0x03: case 0x04: return;
    case 0x06:
        if ((dx & 0xFF) == 0xFF) {
            if (getKey(&k, true)) { cpu.setFlag(F_ZF, false); cpu.r[AX] = (uint16_t)((a << 8) | (k & 0xFF)); }
            else { cpu.setFlag(F_ZF, true); cpu.r[AX] = (uint16_t)(a << 8); }
        } else consoleOut(std::string(1, (char)(dx & 0xFF)));
        return;
    case 0x09: {
        std::string s;
        for (int i = 0; i < 65536; i++) { uint8_t c = cpu.rb(ds, (uint16_t)(dx + i)); if (c == '$') break; s += (char)c; }
        consoleOut(s);
        return;
    }
    case 0x0A: {
        int maxlen = cpu.rb(ds, dx);
        if (batch) {
            std::string line;
            while (getKey(&k, true) && k != 0x0D) if ((int)line.size() < maxlen - 1) line += (char)k;
            cpu.wb(ds, (uint16_t)(dx + 1), (uint8_t)line.size());
            for (size_t i = 0; i < line.size(); i++) cpu.wb(ds, (uint16_t)(dx + 2 + i), (uint8_t)line[i]);
            cpu.wb(ds, (uint16_t)(dx + 2 + line.size()), 0x0D);
            return;
        }
        // interactive: edit a line as keys arrive
        while (getKey(&k, true)) {
            uint8_t c = (uint8_t)k;
            if (c == 0x0D) {
                consoleOut("\r");
                cpu.wb(ds, (uint16_t)(dx + 1), (uint8_t)lineBuffer.size());
                for (size_t i = 0; i < lineBuffer.size(); i++) cpu.wb(ds, (uint16_t)(dx + 2 + i), (uint8_t)lineBuffer[i]);
                cpu.wb(ds, (uint16_t)(dx + 2 + lineBuffer.size()), 0x0D);
                lineBuffer.clear();
                return;
            }
            if (c == 8) { if (!lineBuffer.empty()) { lineBuffer.pop_back(); consoleOut("\b \b"); } continue; }
            if (c == 0x1B) { while (!lineBuffer.empty()) { lineBuffer.pop_back(); consoleOut("\b \b"); } continue; }
            if (c == 0) continue;
            if ((int)lineBuffer.size() < maxlen - 1) { lineBuffer += (char)c; echo(c); }
        }
        blockForKey();
        return;
    }
    case 0x0B:
        cpu.r[AX] = (uint16_t)((a << 8) | (getKey(&k, false) ? 0xFF : 0));
        return;
    case 0x0C: {
        if (!batch) keys.clear();
        uint8_t f = al();
        if (f == 0x01 || f == 0x06 || f == 0x07 || f == 0x08 || f == 0x0A) { cpu.r[AX] = (uint16_t)(f << 8 | (dx & 0xFF)); int21(); }
        return;
    }
    case 0x0D: return;
    case 0x0E: cpu.r[AX] = (uint16_t)((a << 8) | 26); return;
    case 0x19: cpu.r[AX] = (uint16_t)((a << 8) | 2); return;
    case 0x1A: dtaSeg = ds; dtaOff = dx; return;
    case 0x2F: cpu.s[ES] = dtaSeg; cpu.r[BX] = dtaOff; return;
    case 0x25: cpu.ww(0, (uint16_t)(al() * 4), dx); cpu.ww(0, (uint16_t)(al() * 4 + 2), ds); return;
    case 0x35: cpu.r[BX] = cpu.rw(0, (uint16_t)(al() * 4)); cpu.s[ES] = cpu.rw(0, (uint16_t)(al() * 4 + 2)); return;
    case 0x2A: {
        time_t t = time(nullptr);
        struct tm* lt = localtime(&t);
        cpu.r[CX] = (uint16_t)(lt->tm_year + 1900);
        cpu.r[DX] = (uint16_t)(((lt->tm_mon + 1) << 8) | lt->tm_mday);
        cpu.r[AX] = (uint16_t)((a << 8) | lt->tm_wday);
        return;
    }
    case 0x2C: {
        auto now = std::chrono::system_clock::now();
        time_t t = std::chrono::system_clock::to_time_t(now);
        struct tm* lt = localtime(&t);
        int cs100 = (int)(std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count() % 1000 / 10);
        cpu.r[CX] = (uint16_t)((lt->tm_hour << 8) | lt->tm_min);
        cpu.r[DX] = (uint16_t)((lt->tm_sec << 8) | cs100);
        return;
    }
    case 0x2B: case 0x2D: case 0x2E: case 0x54: cpu.r[AX] = (uint16_t)(a << 8); return;
    case 0x30: cpu.r[AX] = 0x1606; cpu.r[BX] = 0; cpu.r[CX] = 0; return;
    case 0x33: if (al() == 0 || al() == 1) cpu.r[DX] &= 0xFF00; else if (al() == 5) cpu.r[DX] = (uint16_t)((cpu.r[DX] & 0xFF00) | 3); return;
    case 0x36: cpu.r[AX] = 64; cpu.r[BX] = 0x7FFF; cpu.r[CX] = 512; cpu.r[DX] = 0xFFFF; return;
    case 0x39: case 0x3A: case 0x3B: {
        std::string name = readAsciiz(ds, dx);
        std::string hp = hostPath(name);
        std::error_code ec;
        if (a == 0x39) { if (!fs::create_directory(hp, ec)) { fail(ec ? 3 : 5); return; } }
        else if (a == 0x3A) { if (!fs::remove(hp, ec) || ec) { fail(ec ? 5 : 3); return; } }
        else {
            if (!fs::is_directory(hp, ec)) { fail(3); return; }
            fs::path rel = fs::relative(fs::path(hp), fs::path(hostDir.empty() ? "." : hostDir), ec);
            std::string r = ec ? "" : rel.generic_string();
            if (r == ".") r = "";
            if (r.compare(0, 2, "..") == 0) r = "";
            for (auto& c : r) if (c == '/') c = '\\';
            dosDir = r;
        }
        ok(0);
        return;
    }
    case 0x3C: case 0x3D: case 0x5B: case 0x5A: case 0x6C: {
        std::string name;
        int mode = al() & 3;
        bool create = a != 0x3D;
        bool newOnly = a == 0x5B;
        if (a == 0x6C) {
            name = readAsciiz(ds, cpu.r[SI]);
            mode = bx & 3;
            int act = dx;
            std::string hp = hostPath(name);
            std::error_code ec;
            bool exists = fs::exists(hp, ec);
            if (exists && (act & 0x0F) == 0) { fail(80); return; }
            if (!exists && (act & 0xF0) == 0) { fail(2); return; }
            create = !exists || (act & 0x0F) == 2;
            cpu.r[CX] = exists ? (create ? 3 : 1) : 2;
        } else if (a == 0x5A) {
            std::string dir = readAsciiz(ds, dx);
            static int counter = 0;
            for (;;) {
                char nm[16];
                snprintf(nm, sizeof nm, "TMP%05d.$$$", (int)(++counter % 100000));
                std::string full = dir + ((dir.empty() || dir.back() == '\\' || dir.back() == '/') ? "" : "\\") + nm;
                std::error_code ec;
                if (!fs::exists(hostPath(full), ec)) {
                    for (size_t i = 0; i < strlen(nm) + 1; i++) cpu.wb(ds, (uint16_t)(dx + dir.size() + ((dir.empty() || dir.back() == '\\' || dir.back() == '/') ? 0 : 1) + i), (uint8_t)nm[i]);
                    if (!(dir.empty() || dir.back() == '\\' || dir.back() == '/')) cpu.wb(ds, (uint16_t)(dx + dir.size()), '\\');
                    name = full;
                    break;
                }
            }
            create = true;
        } else name = readAsciiz(ds, dx);
        std::string up = name;
        for (auto& c : up) c = (char)toupper((unsigned char)c);
        while (!up.empty() && (up.back() == ' ' || up.back() == ':')) up.pop_back();
        size_t sl = up.find_last_of("\\/");
        std::string base = sl == std::string::npos ? up : up.substr(sl + 1);
        int dev = base == "CON" ? 2 : base == "NUL" ? 5 : base == "PRN" || base == "LPT1" ? 4 : base == "AUX" || base == "COM1" ? 3 : 0;
        int h = allocHandle();
        if (h < 0) { fail(4); return; }
        if (dev) { handles[h] = {nullptr, dev == 2 && mode == 0 ? 1 : dev, ""}; ok(h); return; }
        std::string hp = hostPath(name);
        std::error_code ec;
        if (newOnly && fs::exists(hp, ec)) { fail(80); return; }
        if (!create && fs::is_directory(hp, ec)) { fail(5); return; }
        FILE* f = fopen(hp.c_str(), create ? "w+b" : mode == 0 ? "rb" : "r+b");
        if (!f && !create && mode != 0) f = fopen(hp.c_str(), "rb");
        if (!f) { fail(create ? 5 : (fs::exists(hp, ec) ? 5 : 2)); return; }
        handles[h] = {f, 0, hp};
        ok(h);
        return;
    }
    case 0x3E: {
        auto it = handles.find(bx);
        if (it == handles.end()) { fail(6); return; }
        if (it->second.f) {
            fclose(it->second.f);
            auto pt = pendingTimes.find(it->second.path);
            if (pt != pendingTimes.end()) {
                std::error_code ec;
                auto when = std::chrono::system_clock::from_time_t((time_t)pt->second);
                fs::last_write_time(it->second.path, fs::file_time_type::clock::now() + (when - std::chrono::system_clock::now()), ec);
                pendingTimes.erase(pt);
            }
        }
        handles.erase(it);
        ok(0);
        return;
    }
    case 0x3F: {
        auto it = handles.find(bx);
        if (it == handles.end()) { fail(6); return; }
        Handle& h = it->second;
        std::string data;
        if (h.dev == 1 || (h.dev == 2 && false)) {
            if (batch) {
                size_t n = std::min<size_t>(cx, stdinData.size());
                if (n) {
                    size_t nl = stdinData.find('\n');
                    if (nl != std::string::npos && nl < n) n = nl + 1;
                }
                std::string chunk = stdinData.substr(0, n);
                stdinData.erase(0, n);
                for (char c : chunk) { if (c == '\n') data += "\r\n"; else data += c; }
                if (data.size() > cx) data.resize(cx);
            } else {
                // cooked console input: collect a whole line with echo, then hand it out
                if (!lineReady) {
                    while (getKey(&k, true)) {
                        uint8_t c = (uint8_t)k;
                        if (c == 0x0D) { consoleOut("\r\n"); lineBuffer += "\r\n"; lineReady = true; break; }
                        if (c == 0x1A) { lineBuffer += (char)0x1A; lineReady = true; consoleOut("^Z"); break; }
                        if (c == 8) { if (!lineBuffer.empty()) { lineBuffer.pop_back(); consoleOut("\b \b"); } continue; }
                        if (c == 0 || c == 0x1B) continue;
                        if (lineBuffer.size() < 127) { lineBuffer += (char)c; echo(c); }
                    }
                    if (!lineReady) { blockForKey(); return; }
                }
                size_t z = lineBuffer.find((char)0x1A);
                if (z == 0) { lineBuffer.erase(0, 1); if (lineBuffer.empty()) lineReady = false; ok(0); return; }
                size_t n = std::min<size_t>(cx, z == std::string::npos ? lineBuffer.size() : z);
                data = lineBuffer.substr(0, n);
                lineBuffer.erase(0, n);
                if (lineBuffer.empty()) lineReady = false;
            }
        } else if (h.f) {
            data.resize(cx);
            size_t got = fread(&data[0], 1, cx, h.f);
            data.resize(got);
        }
        for (size_t i = 0; i < data.size(); i++) cpu.wb(ds, (uint16_t)(dx + i), (uint8_t)data[i]);
        ok((int)data.size());
        return;
    }
    case 0x40: {
        auto it = handles.find(bx);
        if (it == handles.end()) { fail(6); return; }
        Handle& h = it->second;
        std::string data(cx, '\0');
        for (int i = 0; i < cx; i++) data[i] = (char)cpu.rb(ds, (uint16_t)(dx + i));
        if (h.dev == 1 || h.dev == 2 || h.dev == 3 || h.dev == 4) consoleOut(data);
        else if (h.f) {
            if (cx == 0) {
                fflush(h.f);
                long pos = ftell(h.f);
#ifdef _WIN32
                _chsize(_fileno(h.f), pos);
#else
                if (ftruncate(fileno(h.f), pos) != 0) {}
#endif
            } else {
                fseek(h.f, 0, SEEK_CUR);
                fwrite(data.data(), 1, data.size(), h.f);
            }
        }
        ok(cx);
        return;
    }
    case 0x41: {
        std::error_code ec;
        if (fs::remove(hostPath(readAsciiz(ds, dx)), ec) && !ec) ok(0); else fail(2);
        return;
    }
    case 0x42: {
        auto it = handles.find(bx);
        if (it == handles.end()) { fail(6); return; }
        if (!it->second.f) { cpu.r[DX] = 0; ok(0); return; }
        long off = (long)(int32_t)(((uint32_t)cx << 16) | dx);
        int whence = al() == 0 ? SEEK_SET : al() == 1 ? SEEK_CUR : SEEK_END;
        if (fseek(it->second.f, off, whence) != 0) { fail(25); return; }
        long pos = ftell(it->second.f);
        cpu.r[DX] = (uint16_t)(pos >> 16);
        ok(pos & 0xFFFF);
        return;
    }
    case 0x43: {
        std::string hp = hostPath(readAsciiz(ds, dx));
        std::error_code ec;
        if (!fs::exists(hp, ec)) { fail(2); return; }
        if (al() == 0) cpu.r[CX] = fs::is_directory(hp, ec) ? 0x10 : 0x20;
        ok(0);
        return;
    }
    case 0x44: {
        auto it = handles.find(bx);
        if (al() == 0) {
            if (it == handles.end()) { fail(6); return; }
            int dev = it->second.dev;
            cpu.r[DX] = dev == 1 || dev == 2 ? 0x80D3 : dev ? 0x80C0 : 0x0002;
            ok(cpu.r[DX]);
            return;
        }
        if (al() == 1) { ok(0); return; }
        if (al() == 6 || al() == 7) { cpu.r[AX] = (uint16_t)((cpu.r[AX] & 0xFF00) | 0xFF); setCF(false); return; }
        if (al() == 8) { ok(1); return; }
        ok(0);
        return;
    }
    case 0x45: case 0x46: {
        auto it = handles.find(bx);
        if (it == handles.end()) { fail(6); return; }
        int nh = a == 0x45 ? allocHandle() : cx;
        if (nh < 0) { fail(4); return; }
        Handle copy = it->second;
        if (copy.f) {
            // share the host file through a second stream positioned at the same place
            FILE* f2 = fopen(copy.path.c_str(), "r+b");
            if (!f2) f2 = fopen(copy.path.c_str(), "rb");
            if (f2) { fflush(copy.f); fseek(f2, ftell(copy.f), SEEK_SET); }
            copy.f = f2;
        }
        if (a == 0x46) { auto old = handles.find(nh); if (old != handles.end() && old->second.f) fclose(old->second.f); }
        handles[nh] = copy;
        ok(nh);
        return;
    }
    case 0x47: {
        std::string d = dosDir;
        for (auto& c : d) { if (c == '/') c = '\\'; c = (char)toupper((unsigned char)c); }
        for (size_t i = 0; i <= d.size(); i++) cpu.wb(ds, (uint16_t)(cpu.r[SI] + i), i < d.size() ? (uint8_t)d[i] : 0);
        ok(0);
        return;
    }
    case 0x48: {
        uint16_t largest = 0;
        int seg = memAlloc(bx, &largest);
        if (seg < 0) { cpu.r[BX] = largest; fail(8); }
        else ok(seg);
        return;
    }
    case 0x49: if (memFree(es)) ok(0); else fail(9); return;
    case 0x4A: {
        uint16_t m = 0;
        if (memResize(es, bx, &m)) ok(0);
        else { cpu.r[BX] = m; fail(8); }
        return;
    }
    case 0x4B: fail(2); return;
    case 0x4C: exited = true; exitCode = al(); cpu.stop = Cpu::TRAPPED_STOP; return;
    case 0x4D: cpu.r[AX] = 0; return;
    case 0x4E: {
        std::string pat = readAsciiz(ds, dx);
        std::string dir, name = pat;
        size_t sl = pat.find_last_of("\\/:");
        if (sl != std::string::npos) { dir = pat.substr(0, sl + 1); name = pat.substr(sl + 1); }
        if (dir.size() == 2 && dir[1] == ':') dir = "";
        std::string hd = hostPath(dir.empty() ? "." : dir);
        FindState st;
        st.attr = cx;
        std::error_code ec;
        std::vector<std::pair<std::string, std::string>> found;
        for (auto& e : fs::directory_iterator(hd, ec)) {
            std::string n = e.path().filename().string();
            if (wildMatch(name, n)) found.push_back({n, e.path().string()});
        }
        std::sort(found.begin(), found.end());
        for (auto& f : found) { st.names.push_back(f.first); st.paths.push_back(f.second); }
        uint32_t dta = Cpu::lin(dtaSeg, dtaOff);
        finds[dta] = st;
        if (findNext(dta)) ok(0); else fail(18);
        return;
    }
    case 0x4F: if (findNext(Cpu::lin(dtaSeg, dtaOff))) ok(0); else fail(18); return;
    case 0x50: return;
    case 0x51: case 0x62: cpu.r[BX] = pspSeg; return;
    case 0x56: {
        std::error_code ec;
        fs::rename(hostPath(readAsciiz(ds, dx)), hostPath(readAsciiz(es, cpu.r[DI])), ec);
        if (ec) fail(5); else ok(0);
        return;
    }
    case 0x57: {
        auto it = handles.find(bx);
        if (it == handles.end()) { fail(6); return; }
        if (al() == 0) {
            if (it->second.f) {
                std::error_code ec;
                auto ft = fs::last_write_time(it->second.path, ec);
                time_t tt = time(nullptr);
                if (!ec) {
                    auto sctp = std::chrono::time_point_cast<std::chrono::system_clock::duration>(ft - fs::file_time_type::clock::now() + std::chrono::system_clock::now());
                    tt = std::chrono::system_clock::to_time_t(sctp);
                }
                struct tm* lt = localtime(&tt);
                cpu.r[CX] = (uint16_t)((lt->tm_hour << 11) | (lt->tm_min << 5) | (lt->tm_sec / 2));
                cpu.r[DX] = (uint16_t)(((lt->tm_year - 80) << 9) | ((lt->tm_mon + 1) << 5) | lt->tm_mday);
            } else { cpu.r[CX] = 0; cpu.r[DX] = 0; }
        } else if (al() == 1 && it->second.f) {
            struct tm t = {};
            t.tm_year = (dx >> 9) + 80; t.tm_mon = ((dx >> 5) & 15) - 1; t.tm_mday = dx & 31;
            t.tm_hour = cx >> 11; t.tm_min = (cx >> 5) & 63; t.tm_sec = (cx & 31) * 2; t.tm_isdst = -1;
            pendingTimes[it->second.path] = (long long)mktime(&t);
        }
        ok(0);
        return;
    }
    case 0x58: if (al() == 0) ok(0); else ok(0); return;
    case 0x59: cpu.r[AX] = 0; cpu.r[BX] = 0; cpu.r[CX] = 0; return;
    case 0x5C: ok(0); return;
    case 0x63: fail(1); return;
    case 0x65: case 0x66: fail(1); return;
    case 0x67: case 0x68: ok(0); return;
    case 0x29: cpu.r[AX] = (uint16_t)(cpu.r[AX] & 0xFF00); return;
    default:
        fail(1);
        return;
    }
}

} // namespace emu
