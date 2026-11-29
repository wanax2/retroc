#!/usr/bin/env python3
"""Minimal DOS environment for running RetroC-built .EXE files headlessly.

Emulates the 8086/8087 with unicorn, loads MZ executables, and services the
common DOS (INT 21h) and BIOS (INT 10h/16h/1Ah) calls. Console output goes to
stdout; stdin feeds keyboard and handle-0 reads.

usage: dosrun.py prog.exe [args...] [--stdin FILE] [--cwd DIR] [--max N]
"""
import sys, os, struct, time
from unicorn import Uc, UC_ARCH_X86, UC_MODE_16, UC_HOOK_INTR, UC_HOOK_CODE, UC_HOOK_INSN, UcError
from vga import VGA
from unicorn.x86_const import *

MEM = 0x110000
PSP_SEG = 0x0FF0
ENV_SEG = 0x0F00
LOAD_SEG = PSP_SEG + 0x10


class Dos:
    def __init__(self, exe, args, stdin_data, cwd):
        self.uc = Uc(UC_ARCH_X86, UC_MODE_16)
        # conventional memory, EGA/VGA window (emulated), rest of upper memory
        self.uc.mem_map(0, 0xA0000)
        self.vga = VGA(self.uc)
        self.uc.mmio_map(0xA0000, 0x10000, lambda uc, off, size, ud: self.vga_read(off, size), None,
                         lambda uc, off, size, val, ud: self.vga_write(off, size, val), None)
        self.uc.mem_map(0xB0000, MEM - 0xB0000)
        self.uc.hook_add(UC_HOOK_INSN, self.on_in, None, 1, 0, UC_X86_INS_IN)
        self.uc.hook_add(UC_HOOK_INSN, self.on_out, None, 1, 0, UC_X86_INS_OUT)
        self.ports = {}
        self.out = bytearray()
        self.stdin = bytearray(stdin_data)
        self.cwd = cwd
        self.dcwd = ''
        self.handles = {0: 'stdin', 1: 'stdout', 2: 'stderr', 3: 'aux', 4: 'prn'}
        self.exit_code = None
        self.cursor = [0, 0]
        self.video_mode = 3
        self.screen = [[' '] * 80 for _ in range(25)]
        self.load(exe, args)

    # ---------------------------------------------------------------- loading
    # ---------------------------------------------------------------- video hardware
    def vga_read(self, off, size):
        v = 0
        for i in range(size):
            v |= self.vga.read(off + i) << (8 * i)
        return v

    def vga_write(self, off, size, val):
        for i in range(size):
            self.vga.write(off + i, (val >> (8 * i)) & 0xFF)

    def on_in(self, uc, port, size, ud):
        if 0x3C0 <= port <= 0x3DF:
            return self.vga.port_in(port, size)
        if port == 0x60:
            return 0
        if port == 0x61:
            return self.ports.get(0x61, 0)
        return 0xFF if size == 1 else 0xFFFF

    def on_out(self, uc, port, size, value, ud):
        if 0x3C0 <= port <= 0x3DF:
            self.vga.port_out(port, value, size)
        else:
            self.ports[port] = value

    # ---------------------------------------------------------------- DOS memory (MCB chain)
    TOP_SEG = 0x9FFF

    def write_mcbs(self):
        self.blocks.sort()
        # free gaps are implicit; write an MCB in front of every block and every gap
        segs = []
        cur = self.mem_start
        for (seg, paras, owner) in self.blocks:
            if seg - 1 > cur:
                segs.append((cur + 1, seg - 1 - cur - 1, 0))
            segs.append((seg, paras, owner))
            cur = seg + paras
        if cur < self.TOP_SEG:
            segs.append((cur + 1, self.TOP_SEG - cur - 1, 0))
        for i, (seg, paras, owner) in enumerate(segs):
            kind = b'Z' if i == len(segs) - 1 else b'M'
            self.uc.mem_write((seg - 1) * 16, kind + struct.pack('<HH', owner, paras & 0xFFFF))

    def free_after(self, seg, paras):
        nxt = self.TOP_SEG
        for (s2, p2, o2) in self.blocks:
            if s2 > seg and s2 - 1 < nxt:
                nxt = s2 - 1
        return nxt - seg

    def mem_alloc(self, paras):
        cur = self.mem_start
        for (seg, p, o) in sorted(self.blocks):
            if seg - 1 - (cur + 1) >= paras:
                break
            cur = seg + p
        start = cur + 1
        avail = self.free_after(start - 1, 0) - 1 if False else None
        # compute largest free gap for error reporting
        gaps = []
        c = self.mem_start
        for (seg, p, o) in sorted(self.blocks):
            gaps.append((c + 1, seg - 1 - (c + 1)))
            c = seg + p
        gaps.append((c + 1, self.TOP_SEG - (c + 1)))
        for (gs, gp) in gaps:
            if gp >= paras:
                self.blocks.append((gs, paras, PSP_SEG))
                self.write_mcbs()
                return gs, None
        return None, max(gp for gs, gp in gaps)

    def mem_resize(self, seg, paras):
        for i, (s2, p2, o2) in enumerate(self.blocks):
            if s2 == seg:
                maxp = self.free_after(seg, 0)
                if paras <= maxp:
                    self.blocks[i] = (s2, paras, o2)
                    self.write_mcbs()
                    return True, paras
                return False, maxp
        return False, 0

    def mem_free(self, seg):
        for i, (s2, p2, o2) in enumerate(self.blocks):
            if s2 == seg:
                del self.blocks[i]
                self.write_mcbs()
                return True
        return False

    def load(self, path, args):
        data = open(path, 'rb').read()
        self.mem_start = ENV_SEG - 2
        self.blocks = [(ENV_SEG, 0x10, 8), (PSP_SEG, self.TOP_SEG - PSP_SEG, PSP_SEG)]
        if data[:2] != b'MZ':
            # .COM image
            self.uc.mem_write(PSP_SEG * 16 + 0x100, data)
            ss, sp, cs, ip = 0, 0xFFFE, 0, 0x100
            self.com = True
        else:
            self.com = False
            (cblp, cp, crlc, cparhdr, minalloc, maxalloc, ss, sp, csum, ip, cs, lfarlc) = struct.unpack('<12H', data[2:26])
            size = cp * 512 - (512 - cblp if cblp else 0)
            img = data[cparhdr * 16:size]
            self.uc.mem_write(LOAD_SEG * 16, bytes(img))
            for i in range(crlc):
                off, seg = struct.unpack('<HH', data[lfarlc + 4 * i:lfarlc + 4 * i + 4])
                addr = (LOAD_SEG + seg) * 16 + off
                v = struct.unpack('<H', self.uc.mem_read(addr, 2))[0]
                self.uc.mem_write(addr, struct.pack('<H', (v + LOAD_SEG) & 0xFFFF))
        # environment
        env = b'PATH=C:\\\x00COMSPEC=C:\\COMMAND.COM\x00RETRO=1\x00\x00\x01\x00C:\\' + os.path.basename(path).upper().encode() + b'\x00'
        self.uc.mem_write(ENV_SEG * 16, env)
        # PSP
        psp = bytearray(256)
        psp[0:2] = b'\xCD\x20'
        struct.pack_into('<H', psp, 2, 0x9FFF)
        struct.pack_into('<H', psp, 0x2C, ENV_SEG)
        tail = (' ' + ' '.join(args)).encode() if args else b''
        psp[0x80] = len(tail)
        psp[0x81:0x81 + len(tail)] = tail
        psp[0x81 + len(tail)] = 0x0D
        self.uc.mem_write(PSP_SEG * 16, bytes(psp))
        u = self.uc
        self.write_mcbs()
        base = PSP_SEG if self.com else LOAD_SEG
        u.reg_write(UC_X86_REG_DS, PSP_SEG)
        u.reg_write(UC_X86_REG_ES, PSP_SEG)
        u.reg_write(UC_X86_REG_SS, base + ss)
        u.reg_write(UC_X86_REG_SP, sp)
        u.reg_write(UC_X86_REG_CS, base + cs)
        u.reg_write(UC_X86_REG_IP, ip)
        self.entry = ((base + cs) * 16 + ip)
        # interrupt vector table: point each vector at an IRET stub in high memory
        stub_seg = 0xF000
        self.uc.mem_write(stub_seg * 16, b'\xCF' * 256)
        self.uc.mem_write(0xFFA6E, bytes(self.vga.font8[:1024]))
        # BIOS data area: 80 columns, rows-1 = 24
        self.uc.mem_write(0x44A, struct.pack('<H', 80))
        self.uc.mem_write(0x484, bytes([24]))
        ivt = b''.join(struct.pack('<HH', i, stub_seg) for i in range(256))
        self.uc.mem_write(0, ivt)
        u.hook_add(UC_HOOK_INTR, self.on_int)
        # chained calls into the original vectors (pushf; call far old) land on the IRET stubs
        u.hook_add(UC_HOOK_CODE, self.on_stub, begin=stub_seg * 16, end=stub_seg * 16 + 255)

    def on_stub(self, uc, address, size, user):
        intno = address - 0xF0000
        self.service(intno)
        # propagate CF/ZF into the FLAGS image that IRET will pop
        ss, sp = self.r(UC_X86_REG_SS), self.r(UC_X86_REG_SP)
        a = ss * 16 + sp + 4
        saved = struct.unpack('<H', uc.mem_read(a, 2))[0]
        fl = self.r(UC_X86_REG_EFLAGS)
        saved = (saved & ~0x41) | (fl & 0x41)
        uc.mem_write(a, struct.pack('<H', saved))

    # ---------------------------------------------------------------- helpers
    def r(self, reg):
        return self.uc.reg_read(reg)

    def w(self, reg, v):
        self.uc.reg_write(reg, v & 0xFFFF)

    def setcf(self, on):
        fl = self.r(UC_X86_REG_EFLAGS)
        fl = fl | 1 if on else fl & ~1
        # INT pushed flags onto the stack; IRET restores them, so patch the saved copy
        ss, sp = self.r(UC_X86_REG_SS), self.r(UC_X86_REG_SP)
        self.uc.reg_write(UC_X86_REG_EFLAGS, fl)
        return fl

    def lin(self, seg, off):
        return (seg * 16 + off) & 0xFFFFF

    def read_asciiz(self, seg, off):
        s = bytearray()
        a = self.lin(seg, off)
        while True:
            b = self.uc.mem_read(a, 1)[0]
            if b == 0:
                break
            s.append(b)
            a += 1
        return s.decode('latin-1')

    def host_path(self, dos):
        p = dos.replace('\\', '/')
        if len(p) > 1 and p[1] == ':':
            p = p[2:]
        if p.startswith('/'):
            p = p.lstrip('/')
        else:
            p = os.path.join(self.dcwd, p) if self.dcwd else p
        full = os.path.normpath(os.path.join(self.cwd, p))
        d, b = os.path.split(full)
        if os.path.isdir(d or '.'):
            for n in os.listdir(d or '.'):
                if n.lower() == b.lower():
                    return os.path.join(d, n)
        return full

    def emit(self, data):
        self.out += data
        sys.stdout.buffer.write(data)
        sys.stdout.buffer.flush()

    def ok(self, ax=None):
        if ax is not None:
            self.w(UC_X86_REG_AX, ax)
        self.carry(False)

    def fail(self, err):
        self.w(UC_X86_REG_AX, err)
        self.carry(True)

    def carry(self, on):
        # modify CF in the FLAGS image saved on the stack by INT (unicorn resumes after the int)
        fl = self.r(UC_X86_REG_EFLAGS)
        self.uc.reg_write(UC_X86_REG_EFLAGS, (fl | 1) if on else (fl & ~1))

    def setzf(self, on):
        fl = self.r(UC_X86_REG_EFLAGS)
        self.uc.reg_write(UC_X86_REG_EFLAGS, (fl | 0x40) if on else (fl & ~0x40))

    # ---------------------------------------------------------------- interrupts
    def on_int(self, uc, intno, user):
        # A vector the program installed itself (setvect): perform a real interrupt
        off, seg = struct.unpack('<HH', uc.mem_read(intno * 4, 4))
        if seg != 0xF000:
            sp = (self.r(UC_X86_REG_SP) - 6) & 0xFFFF
            ss = self.r(UC_X86_REG_SS)
            fl = self.r(UC_X86_REG_EFLAGS) & 0xFFFF
            uc.mem_write(ss * 16 + sp, struct.pack('<HHH', self.r(UC_X86_REG_IP), self.r(UC_X86_REG_CS), fl))
            self.w(UC_X86_REG_SP, sp)
            self.uc.reg_write(UC_X86_REG_EFLAGS, fl & ~0x0300)
            uc.reg_write(UC_X86_REG_CS, seg)
            uc.reg_write(UC_X86_REG_IP, off)
            return
        self.service(intno)

    def service(self, intno):
        uc = self.uc
        try:
            if intno == 0x21:
                self.int21()
            elif intno == 0x10:
                self.int10()
            elif intno == 0x16:
                self.int16()
            elif intno == 0x1A:
                t = int((time.time() % 86400) * 18.2065)
                self.w(UC_X86_REG_CX, t >> 16)
                self.w(UC_X86_REG_DX, t & 0xFFFF)
                self.w(UC_X86_REG_AX, 0)
            elif intno == 0x20:
                self.exit_code = 0
                uc.emu_stop()
            elif intno == 0x15:
                self.carry(True)
            elif intno == 0x11:
                self.w(UC_X86_REG_AX, 0x0023)
            elif intno == 0x12:
                self.w(UC_X86_REG_AX, 640)
            elif intno in (0x00,):
                self.emit(b'Divide error\r\n')
                self.exit_code = 0xFF
                uc.emu_stop()
            elif intno == 0x23 or intno == 0x1C or intno == 0x08 or intno == 0x09 or intno == 0x33:
                pass
            else:
                pass
        except Exception as e:
            sys.stderr.write('dosrun: exception in int %02Xh: %r\n' % (intno, e))
            uc.emu_stop()

    def int10(self):
        ah = self.r(UC_X86_REG_AH)
        al = self.r(UC_X86_REG_AL)
        v = self.vga
        if ah == 0x00:
            v.set_mode(al & 0x7F, clear=not (al & 0x80))
            self.video_mode = al & 0x7F
            return
        if ah == 0x0F:
            cols = 40 if v.mode in (0x00, 0x01, 0x04, 0x05, 0x0D, 0x13) else 80
            self.w(UC_X86_REG_AX, (cols << 8) | v.mode)
            self.w(UC_X86_REG_BX, (v.visual_page << 8) | (self.r(UC_X86_REG_BX) & 0xFF))
            return
        if ah == 0x0C:
            v.put_pixel(self.r(UC_X86_REG_CX), self.r(UC_X86_REG_DX), al, self.r(UC_X86_REG_BH))
            return
        if ah == 0x0D:
            c = v.get_pixel(self.r(UC_X86_REG_CX), self.r(UC_X86_REG_DX), self.r(UC_X86_REG_BH))
            self.w(UC_X86_REG_AX, (ah << 8) | c)
            return
        if ah == 0x05:
            v.visual_page = al
            return
        if ah == 0x0B:
            bh, bl = self.r(UC_X86_REG_BH), self.r(UC_X86_REG_BL)
            if bh == 0:
                v.cga_bg = bl & 15
                v.cga_intense = 1 if bl & 0x10 else 0
            else:
                v.cga_palette = bl & 1
            return
        if ah == 0x10:
            bl, bh = self.r(UC_X86_REG_BL), self.r(UC_X86_REG_BH)
            if al == 0x00 and bl < 16:
                v.pal[bl] = bh & 0x3F
            elif al == 0x02:
                es, dx = self.r(UC_X86_REG_ES), self.r(UC_X86_REG_DX)
                data = self.uc.mem_read(es * 16 + dx, 17)
                v.pal = [c & 0x3F for c in data[:16]]
            elif al == 0x10:
                idx = bl
                r, g, b = self.r(UC_X86_REG_DH), self.r(UC_X86_REG_CH), self.r(UC_X86_REG_CL)
                col = (r * 255 // 63, g * 255 // 63, b * 255 // 63)
                v.dac256[idx] = col
                if idx < 64:
                    v.dac[idx] = col
            elif al == 0x07:
                self.w(UC_X86_REG_BX, (v.pal[bl & 15] << 8) | bl)
            return
        if ah == 0x11 and al == 0x30:
            # font information: BH=3 -> 8x8 (chars 0-127), BH=4 -> 8x8 upper half
            bh = self.r(UC_X86_REG_BH)
            off = 0xFA6E if bh != 4 else 0xFA6E + 0x400
            self.uc.reg_write(UC_X86_REG_ES, 0xF000)
            self.w(UC_X86_REG_BP, off)
            self.w(UC_X86_REG_CX, 8)
            self.w(UC_X86_REG_DX, 24)
            return
        if ah == 0x12 and self.r(UC_X86_REG_BL) == 0x10:
            self.w(UC_X86_REG_BX, 0x0003)
            self.w(UC_X86_REG_CX, 0x0009)
            return
        if ah == 0x1A and al == 0x00:
            self.w(UC_X86_REG_AX, 0x001A)
            self.w(UC_X86_REG_BX, 0x0008)
            return
        if ah == 0x01:
            return
        if ah == 0x0E:
            self.emit(bytes([self.r(UC_X86_REG_AL)]))
        elif ah == 0x09 or ah == 0x0A:
            ch = self.r(UC_X86_REG_AL)
            cnt = self.r(UC_X86_REG_CX)
            row, col = self.cursor
            for i in range(cnt):
                if 0 <= row < 25 and 0 <= col + i < 80:
                    self.screen[row][col + i] = chr(ch)
            self.emit(bytes([ch]) * cnt)
        elif ah == 0x02:
            self.cursor = [self.r(UC_X86_REG_DH), self.r(UC_X86_REG_DL)]
        elif ah == 0x03:
            self.w(UC_X86_REG_DX, (self.cursor[0] << 8) | self.cursor[1])
            self.w(UC_X86_REG_CX, 0x0607)
        elif ah == 0x0F:
            self.w(UC_X86_REG_AX, (80 << 8) | self.video_mode)
            self.w(UC_X86_REG_BX, 0)
        elif ah == 0x00:
            self.video_mode = self.r(UC_X86_REG_AL) & 0x7F
        elif ah == 0x08:
            self.w(UC_X86_REG_AX, 0x0720)
        elif ah in (0x06, 0x07):
            pass

    def getkey(self):
        if self.vga.screenshot_dir and self.vga.mode in (0x04, 0x05, 0x06, 0x0D, 0x0E, 0x10, 0x11, 0x12, 0x13):
            self.vga.save_shot()
        if not self.stdin:
            return None
        c = self.stdin.pop(0)
        if c == 0x0A:
            c = 0x0D
        return c

    def int16(self):
        ah = self.r(UC_X86_REG_AH)
        if ah in (0x00, 0x10):
            c = self.getkey()
            if c is None:
                c = 0x1B
            self.w(UC_X86_REG_AX, c)
        elif ah in (0x01, 0x11):
            if self.stdin:
                self.setzf(False)
                c = self.stdin[0]
                self.w(UC_X86_REG_AX, 0x0D if c == 0x0A else c)
            else:
                self.setzf(True)
        elif ah == 0x02:
            self.w(UC_X86_REG_AX, 0)

    def int21(self):
        u = self.uc
        ah = self.r(UC_X86_REG_AH)
        al = self.r(UC_X86_REG_AL)
        bx, cx, dx = self.r(UC_X86_REG_BX), self.r(UC_X86_REG_CX), self.r(UC_X86_REG_DX)
        ds, es = self.r(UC_X86_REG_DS), self.r(UC_X86_REG_ES)
        if ah == 0x02 or ah == 0x05:
            self.emit(bytes([dx & 0xFF]))
        elif ah == 0x06:
            if (dx & 0xFF) == 0xFF:
                c = self.getkey()
                if c is None:
                    self.setzf(True); self.w(UC_X86_REG_AX, 0)
                else:
                    self.setzf(False); self.w(UC_X86_REG_AX, (ah << 8) | c)
            else:
                self.emit(bytes([dx & 0xFF]))
        elif ah in (0x01, 0x07, 0x08):
            c = self.getkey()
            if c is None:
                c = 0x1A
            if ah == 0x01:
                self.emit(bytes([c]) if c != 0x0D else b'\r')
            self.w(UC_X86_REG_AX, (ah << 8) | c)
        elif ah == 0x09:
            a = self.lin(ds, dx)
            s = bytearray()
            while True:
                b = u.mem_read(a, 1)[0]
                if b == ord('$'):
                    break
                s.append(b); a += 1
            self.emit(bytes(s))
        elif ah == 0x0A:
            maxlen = u.mem_read(self.lin(ds, dx), 1)[0]
            line = bytearray()
            while True:
                c = self.getkey()
                if c is None or c == 0x0D:
                    break
                if len(line) < maxlen - 1:
                    line.append(c)
            u.mem_write(self.lin(ds, dx + 1), bytes([len(line)]) + bytes(line) + b'\r')
        elif ah == 0x0B:
            self.w(UC_X86_REG_AX, (ah << 8) | (0xFF if self.stdin else 0))
        elif ah == 0x19:
            self.w(UC_X86_REG_AX, (ah << 8) | 2)
        elif ah == 0x25:
            u.mem_write((al & 0xFF) * 4, struct.pack('<HH', dx, ds))
        elif ah == 0x35:
            off, seg = struct.unpack('<HH', u.mem_read((al & 0xFF) * 4, 4))
            self.w(UC_X86_REG_BX, off)
            self.w(UC_X86_REG_ES, seg)
        elif ah == 0x2A:
            t = time.localtime()
            self.w(UC_X86_REG_CX, t.tm_year)
            self.w(UC_X86_REG_DX, (t.tm_mon << 8) | t.tm_mday)
            self.w(UC_X86_REG_AX, (t.tm_wday + 1) % 7)
        elif ah == 0x2C:
            t = time.time()
            lt = time.localtime(t)
            self.w(UC_X86_REG_CX, (lt.tm_hour << 8) | lt.tm_min)
            self.w(UC_X86_REG_DX, (lt.tm_sec << 8) | int((t % 1) * 100))
        elif ah == 0x30:
            self.w(UC_X86_REG_AX, 0x1606)  # DOS 6.22
            self.w(UC_X86_REG_BX, 0)
        elif ah == 0x33:
            self.w(UC_X86_REG_DX, 0)
        elif ah == 0x3C or ah == 0x3D or ah == 0x5B:
            name = self.read_asciiz(ds, dx)
            hp = self.host_path(name)
            try:
                if ah == 0x3D:
                    mode = {0: 'rb', 1: 'r+b', 2: 'r+b'}[al & 3]
                    f = open(hp, mode)
                else:
                    if ah == 0x5B and os.path.exists(hp):
                        self.fail(80); return
                    f = open(hp, 'w+b')
            except FileNotFoundError:
                self.fail(2); return
            except PermissionError:
                self.fail(5); return
            h = 5
            while h in self.handles:
                h += 1
            self.handles[h] = f
            self.ok(h)
        elif ah == 0x3E:
            f = self.handles.pop(bx, None)
            if f is None:
                self.fail(6); return
            if hasattr(f, 'close'):
                f.close()
                ts = getattr(self, 'pending_utime', {}).pop(getattr(f, 'name', None), None)
                if ts is not None:
                    os.utime(f.name, (ts, ts))
            self.ok(0)
        elif ah == 0x3F:
            f = self.handles.get(bx)
            if f is None:
                self.fail(6); return
            if f == 'stdin':
                n = min(cx, len(self.stdin))
                # console reads are line oriented: deliver up to newline
                if n:
                    idx = self.stdin.find(b'\n')
                    if 0 <= idx < n:
                        n = idx + 1
                data = bytes(self.stdin[:n]).replace(b'\n', b'\r\n')[:cx]
                del self.stdin[:n]
            elif isinstance(f, str):
                data = b''
            else:
                data = f.read(cx)
            u.mem_write(self.lin(ds, dx), data)
            self.ok(len(data))
        elif ah == 0x40:
            f = self.handles.get(bx)
            if f is None:
                self.fail(6); return
            data = bytes(u.mem_read(self.lin(ds, dx), cx))
            if f in ('stdout', 'stderr', 'aux', 'prn'):
                self.emit(data)
            elif isinstance(f, str):
                pass
            else:
                if cx == 0:
                    f.truncate()
                else:
                    f.write(data)
            self.ok(cx)
        elif ah == 0x41:
            try:
                os.remove(self.host_path(self.read_asciiz(ds, dx)))
                self.ok(0)
            except OSError:
                self.fail(2)
        elif ah == 0x42:
            f = self.handles.get(bx)
            if f is None or isinstance(f, str):
                if isinstance(f, str):
                    self.w(UC_X86_REG_DX, 0); self.ok(0); return
                self.fail(6); return
            off = (cx << 16) | dx
            if off & 0x80000000:
                off -= 1 << 32
            pos = f.seek(off, al)
            self.w(UC_X86_REG_DX, pos >> 16)
            self.ok(pos & 0xFFFF)
        elif ah == 0x43:
            p = self.host_path(self.read_asciiz(ds, dx))
            if os.path.exists(p):
                self.w(UC_X86_REG_CX, 0x10 if os.path.isdir(p) else 0x20)
                self.ok(0)
            else:
                self.fail(2)
        elif ah == 0x44:
            f = self.handles.get(bx)
            if al == 0:
                if f is None:
                    self.fail(6); return
                self.w(UC_X86_REG_DX, 0x80D3 if isinstance(f, str) else 0x0002)
                self.ok(self.r(UC_X86_REG_DX))
            else:
                self.ok(0)
        elif ah == 0x47:
            u.mem_write(self.lin(ds, self.r(UC_X86_REG_SI)), self.dcwd.replace('/', '\\').upper().encode() + b'\x00')
            self.ok(0)
        elif ah in (0x39, 0x3A, 0x3B):
            name = self.read_asciiz(ds, dx)
            hp = self.host_path(name)
            try:
                if ah == 0x39: os.mkdir(hp)
                elif ah == 0x3A: os.rmdir(hp)
                else:
                    if not os.path.isdir(hp): raise FileNotFoundError
                    rel = os.path.relpath(hp, self.cwd)
                    self.dcwd = '' if rel == '.' else rel
                self.ok(0)
            except OSError:
                self.fail(3)
        elif ah == 0x0E:
            self.w(UC_X86_REG_AX, (ah << 8) | 26)
        elif ah == 0x4B:
            self.fail(2)
        elif ah == 0x2B or ah == 0x2D or ah == 0x2E or ah == 0x54:
            self.w(UC_X86_REG_AX, (ah << 8))
        elif ah == 0x48:
            seg, largest = self.mem_alloc(bx)
            if seg is None:
                self.w(UC_X86_REG_BX, largest)
                self.fail(8)
            else:
                self.ok(seg)
        elif ah == 0x49:
            if self.mem_free(es): self.ok(0)
            else: self.fail(9)
        elif ah == 0x4A:
            ok, n = self.mem_resize(es, bx)
            if ok: self.ok(0)
            else:
                self.w(UC_X86_REG_BX, n)
                self.fail(8)
        elif ah == 0x4C:
            self.exit_code = al
            u.emu_stop()
        elif ah == 0x56:
            try:
                os.rename(self.host_path(self.read_asciiz(ds, dx)), self.host_path(self.read_asciiz(es, self.r(UC_X86_REG_DI))))
                self.ok(0)
            except OSError:
                self.fail(2)
        elif ah == 0x57:
            f = self.handles.get(bx)
            if al == 0 and f is not None and not isinstance(f, str):
                lt = time.localtime(os.fstat(f.fileno()).st_mtime)
                self.w(UC_X86_REG_CX, (lt.tm_hour << 11) | (lt.tm_min << 5) | (lt.tm_sec // 2))
                self.w(UC_X86_REG_DX, ((lt.tm_year - 1980) << 9) | (lt.tm_mon << 5) | lt.tm_mday)
            elif al == 0:
                self.w(UC_X86_REG_CX, 0); self.w(UC_X86_REG_DX, 0)
            elif al == 1 and f is not None and not isinstance(f, str):
                t, d = cx, dx
                try:
                    f.flush()
                    ts = time.mktime(((d >> 9) + 1980, (d >> 5) & 15, d & 31, t >> 11, (t >> 5) & 63, (t & 31) * 2, 0, 0, -1))
                    self.pending_utime = getattr(self, 'pending_utime', {})
                    self.pending_utime[f.name] = ts
                except Exception:
                    pass
            self.ok(0)
        elif ah == 0x59:
            self.w(UC_X86_REG_AX, 0)
        else:
            sys.stderr.write('dosrun: unhandled INT 21h AH=%02Xh\n' % ah)
            self.fail(1)

    def run(self, max_insns):
        # run in slices; between slices advance the BIOS tick count at 0040:006C
        # (about 18.2 ticks per emulated "second" of 1M instructions) and sample CS:IP
        SLICE = 50_000
        done = 0
        start = self.entry
        self.samples = {}
        tick = int((time.time() % 86400) * 18.2065)
        try:
            while self.exit_code is None and done < max_insns:
                n = min(SLICE, max_insns - done)
                self.uc.emu_start(start, 0xFFFFF, count=n)
                done += n
                if self.exit_code is not None:
                    break
                cs, ip = self.r(UC_X86_REG_CS), self.r(UC_X86_REG_IP)
                self.samples[(cs, ip)] = self.samples.get((cs, ip), 0) + 1
                start = cs * 16 + ip
                tick += 1
                self.uc.mem_write(0x46C, struct.pack('<I', tick & 0xFFFFFFFF))
        except UcError as e:
            cs, ip = self.r(UC_X86_REG_CS), self.r(UC_X86_REG_IP)
            sys.stderr.write('dosrun: CPU error %s at %04X:%04X\n' % (e, cs, ip))
            return 255
        if os.environ.get('DOSRUN_SAMPLES'):
            with open(os.environ['DOSRUN_SAMPLES'], 'w') as f:
                for (cs, ip), c in sorted(self.samples.items(), key=lambda x: -x[1])[:60]:
                    f.write('%04X:%04X %d\n' % (cs - LOAD_SEG, ip, c))
        if self.exit_code is None:
            cs, ip = self.r(UC_X86_REG_CS), self.r(UC_X86_REG_IP)
            sys.stderr.write('dosrun: instruction limit reached at %04X:%04X\n' % (cs, ip))
            return 254
        return self.exit_code


def main():
    argv = sys.argv[1:]
    stdin_data = b''
    cwd = os.getcwd()
    max_insns = 200_000_000
    shots = None
    rest = []
    i = 0
    while i < len(argv):
        if argv[i] == '--stdin':
            stdin_data = open(argv[i + 1], 'rb').read(); i += 2
        elif argv[i] == '--input':
            stdin_data = argv[i + 1].encode().decode('unicode_escape').encode('latin-1'); i += 2
        elif argv[i] == '--cwd':
            cwd = argv[i + 1]; i += 2
        elif argv[i] == '--max':
            max_insns = int(argv[i + 1]); i += 2
        elif argv[i] == '--shots':
            shots = argv[i + 1]; i += 2
        else:
            rest.append(argv[i]); i += 1
    if not rest:
        print(__doc__)
        return 2
    d = Dos(rest[0], rest[1:], stdin_data, cwd)
    if shots:
        os.makedirs(shots, exist_ok=True)
        d.vga.screenshot_dir = shots
    rc = d.run(max_insns)
    if shots and d.vga.mode != 0x03:
        d.vga.save_shot()
    return rc


if __name__ == '__main__':
    sys.exit(main())
