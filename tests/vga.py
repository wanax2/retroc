"""EGA/VGA/CGA video hardware emulation for dosrun.py (for testing graphics code).

Implements planar 16-colour memory with latches, write modes 0-3, map mask, bit mask,
set/reset, data rotate/function and read map select; mode 13h (chain-4 linear); CGA
modes 04h/05h/06h (interleaved at B800); mode 11h; text mode 03h. Can render the
current screen to a PNG.
"""
import os, struct

HERE = os.path.dirname(os.path.abspath(__file__))

EGA_DEFAULT = [0, 1, 2, 3, 4, 5, 20, 7, 56, 57, 58, 59, 60, 61, 62, 63]


def ega_rgb(c):
    """6-bit EGA colour (rgbRGB) to 8-bit RGB."""
    r = ((c >> 2) & 1) * 0xAA + ((c >> 5) & 1) * 0x55
    g = ((c >> 1) & 1) * 0xAA + ((c >> 4) & 1) * 0x55
    b = (c & 1) * 0xAA + ((c >> 3) & 1) * 0x55
    return (r, g, b)


MODES = {
    # mode: (kind, width, height, colours)
    0x03: ('text', 80, 25, 16), 0x02: ('text', 80, 25, 16), 0x07: ('text', 80, 25, 2),
    0x04: ('cga4', 320, 200, 4), 0x05: ('cga4', 320, 200, 4), 0x06: ('cga2', 640, 200, 2),
    0x0D: ('planar', 320, 200, 16), 0x0E: ('planar', 640, 200, 16), 0x10: ('planar', 640, 350, 16),
    0x12: ('planar', 640, 480, 16), 0x11: ('mono', 640, 480, 2), 0x13: ('linear', 320, 200, 256),
}


class VGA:
    def __init__(self, uc):
        self.uc = uc
        self.planes = [bytearray(0x10000) for _ in range(4)]
        self.linear = bytearray(0x10000)
        self.latch = [0, 0, 0, 0]
        self.seq = [0] * 8
        self.seq[2] = 0x0F
        self.gc = [0] * 9
        self.gc[8] = 0xFF
        self.gc[7] = 0x0F
        self.seq_index = 0
        self.gc_index = 0
        self.mode = 0x03
        self.pal = list(EGA_DEFAULT)              # attribute controller palette (16 entries, 6-bit EGA)
        self.dac = [ega_rgb(c) for c in range(64)] + [(0, 0, 0)] * 192
        self.init_dac256()
        self.dac_windex = 0
        self.dac_rindex = 0
        self.dac_comp = []
        self.cga_palette = 1
        self.cga_intense = 1
        self.cga_bg = 0
        self.attr_flip = False
        self.visual_page = 0
        self.page_size = 0
        self.shots = 0
        self.font8 = open(os.path.join(HERE, 'font8x8.bin'), 'rb').read() if os.path.exists(os.path.join(HERE, 'font8x8.bin')) else bytes(2048)
        self.font16 = open(os.path.join(HERE, 'font8x16.bin'), 'rb').read() if os.path.exists(os.path.join(HERE, 'font8x16.bin')) else bytes(4096)

    def init_dac256(self):
        # standard VGA mode 13h palette: first 16 = EGA colours, then greys, then a colour cube
        base = [ega_rgb(EGA_DEFAULT[i]) for i in range(16)]
        dac = base[:]
        for i in range(16):
            v = int(i * 255 / 15)
            dac.append((v, v, v))
        while len(dac) < 256:
            i = len(dac) - 32
            dac.append(((i * 37) & 255, (i * 91) & 255, (i * 53) & 255))
        self.dac256 = dac

    # ------------------------------------------------------------ memory access
    def read(self, off):
        if self.mode == 0x13:
            return self.linear[off & 0xFFFF]
        for p in range(4):
            self.latch[p] = self.planes[p][off]
        if self.gc[5] & 8:   # read mode 1: colour compare
            res = 0
            for bit in range(8):
                m = 1 << bit
                ok = True
                for p in range(4):
                    if not (self.gc[7] >> p) & 1:
                        continue
                    if bool(self.latch[p] & m) != bool((self.gc[2] >> p) & 1):
                        ok = False
                        break
                if ok:
                    res |= m
            return res
        return self.latch[self.gc[4] & 3]

    def write(self, off, val):
        if self.mode == 0x13:
            self.linear[off & 0xFFFF] = val
            return
        mode = self.gc[5] & 3
        rot = self.gc[3] & 7
        func = (self.gc[3] >> 3) & 3
        mask = self.gc[8]
        if rot:
            val = ((val >> rot) | (val << (8 - rot))) & 0xFF
        mapmask = self.seq[2]
        for p in range(4):
            if not (mapmask >> p) & 1:
                continue
            latch = self.latch[p]
            if mode == 1:
                self.planes[p][off] = latch
                continue
            if mode == 0:
                if (self.gc[1] >> p) & 1:
                    v = 0xFF if (self.gc[0] >> p) & 1 else 0
                else:
                    v = val
                m = mask
            elif mode == 2:
                v = 0xFF if (val >> p) & 1 else 0
                m = mask
            else:  # mode 3
                v = 0xFF if (self.gc[0] >> p) & 1 else 0
                m = val & mask
            if func == 1:
                v &= latch
            elif func == 2:
                v |= latch
            elif func == 3:
                v ^= latch
            self.planes[p][off] = (v & m) | (latch & ~m & 0xFF)

    # ------------------------------------------------------------ ports
    def port_out(self, port, val, size):
        if size == 2:
            self.port_out(port, val & 0xFF, 1)
            self.port_out(port + 1, (val >> 8) & 0xFF, 1)
            return
        if port == 0x3C4:
            self.seq_index = val & 7
        elif port == 0x3C5:
            self.seq[self.seq_index] = val
        elif port == 0x3CE:
            self.gc_index = val & 0x0F
        elif port == 0x3CF:
            if self.gc_index < 9:
                self.gc[self.gc_index] = val
        elif port == 0x3C8:
            self.dac_windex = val
            self.dac_comp = []
        elif port == 0x3C7:
            self.dac_rindex = val
            self.dac_comp = []
        elif port == 0x3C9:
            self.dac_comp.append(val & 63)
            if len(self.dac_comp) == 3:
                r, g, b = (c * 255 // 63 for c in self.dac_comp)
                self.dac256[self.dac_windex] = (r, g, b)
                if self.dac_windex < 64:
                    self.dac[self.dac_windex] = (r, g, b)
                self.dac_windex = (self.dac_windex + 1) & 255
                self.dac_comp = []
        elif port == 0x3C0:
            if not self.attr_flip:
                self.attr_index = val & 0x1F
            elif self.attr_index < 16:
                self.pal[self.attr_index] = val & 0x3F
            self.attr_flip = not self.attr_flip

    def port_in(self, port, size):
        if port == 0x3DA:
            self.attr_flip = False
            self.retrace = getattr(self, 'retrace', 0) ^ 0x09
            return self.retrace
        if port == 0x3C5:
            return self.seq[self.seq_index]
        if port == 0x3CF:
            return self.gc[self.gc_index] if self.gc_index < 9 else 0
        if port == 0x3C9:
            r, g, b = self.dac256[self.dac_rindex]
            comp = [r * 63 // 255, g * 63 // 255, b * 63 // 255]
            v = comp[len(self.dac_comp)]
            self.dac_comp.append(v)
            if len(self.dac_comp) == 3:
                self.dac_comp = []
                self.dac_rindex = (self.dac_rindex + 1) & 255
            return v
        return 0xFF

    # ------------------------------------------------------------ BIOS
    def set_mode(self, mode, clear=True):
        if self.mode in MODES and MODES[self.mode][0] != 'text' and mode != self.mode and self.screenshot_dir:
            self.save_shot()
        self.mode = mode
        self.pal = list(EGA_DEFAULT)
        self.visual_page = 0
        self.seq[2] = 0x0F
        self.gc = [0] * 9
        self.gc[8] = 0xFF
        self.gc[7] = 0x0F
        if clear:
            for p in self.planes:
                p[:] = bytes(0x10000)
            self.linear[:] = bytes(0x10000)
            kind = MODES.get(mode, ('text',))[0]
            if kind in ('cga4', 'cga2'):
                self.uc.mem_write(0xB8000, bytes(0x4000))
            if kind == 'text':
                self.uc.mem_write(0xB8000, b'\x20\x07' * 2000)
        if mode == 0x13:
            self.init_dac256()

    def put_pixel(self, x, y, c, page=0):
        kind, w, h, _ = MODES.get(self.mode, ('text', 0, 0, 0))
        if not (0 <= x < w and 0 <= y < h):
            return
        if kind == 'planar':
            off = page * self.page_bytes() + y * (w // 8) + x // 8
            bit = 0x80 >> (x & 7)
            for p in range(4):
                b = (c >> p) & 1
                if c & 0x80:
                    if b:
                        self.planes[p][off] ^= bit
                elif b:
                    self.planes[p][off] |= bit
                else:
                    self.planes[p][off] &= ~bit & 0xFF
        elif kind == 'linear':
            self.linear[y * 320 + x] = c & 0xFF
        elif kind in ('cga4', 'cga2', 'mono'):
            self.set_cga_pixel(kind, x, y, c)

    def page_bytes(self):
        return {0x0D: 0x2000, 0x0E: 0x4000, 0x10: 0x8000, 0x12: 0x10000}.get(self.mode, 0)

    def set_cga_pixel(self, kind, x, y, c):
        if kind == 'mono':
            off = y * 80 + x // 8
            bit = 0x80 >> (x & 7)
            v = self.read_plane0(off)
            v = (v | bit) if c & 1 else (v & ~bit)
            self.planes[0][off] = v & 0xFF
            for p in range(1, 4):
                self.planes[p][off] = self.planes[0][off]
            return
        if kind == 'cga4':
            addr = 0xB8000 + (y & 1) * 0x2000 + (y >> 1) * 80 + x // 4
            sh = 6 - 2 * (x & 3)
            v = self.uc.mem_read(addr, 1)[0]
            v = (v & ~(3 << sh)) | ((c & 3) << sh)
        else:
            addr = 0xB8000 + (y & 1) * 0x2000 + (y >> 1) * 80 + x // 8
            sh = 7 - (x & 7)
            v = self.uc.mem_read(addr, 1)[0]
            v = (v & ~(1 << sh)) | ((c & 1) << sh)
        self.uc.mem_write(addr, bytes([v & 0xFF]))

    def read_plane0(self, off):
        return self.planes[0][off]

    def get_pixel(self, x, y, page=0):
        kind, w, h, _ = MODES.get(self.mode, ('text', 0, 0, 0))
        if not (0 <= x < w and 0 <= y < h):
            return 0
        if kind == 'planar':
            off = page * self.page_bytes() + y * (w // 8) + x // 8
            bit = 0x80 >> (x & 7)
            return sum(1 << p for p in range(4) if self.planes[p][off] & bit)
        if kind == 'linear':
            return self.linear[y * 320 + x]
        if kind == 'mono':
            return 1 if self.planes[0][y * 80 + x // 8] & (0x80 >> (x & 7)) else 0
        if kind == 'cga4':
            v = self.uc.mem_read(0xB8000 + (y & 1) * 0x2000 + (y >> 1) * 80 + x // 4, 1)[0]
            return (v >> (6 - 2 * (x & 3))) & 3
        if kind == 'cga2':
            v = self.uc.mem_read(0xB8000 + (y & 1) * 0x2000 + (y >> 1) * 80 + x // 8, 1)[0]
            return (v >> (7 - (x & 7))) & 1
        return 0

    # ------------------------------------------------------------ rendering
    screenshot_dir = None

    def save_shot(self):
        if not self.screenshot_dir:
            return
        self.shots += 1
        path = os.path.join(self.screenshot_dir, 'shot%02d.png' % self.shots)
        self.render(path)

    def render(self, path):
        from PIL import Image
        kind, w, h, ncol = MODES.get(self.mode, ('text', 80, 25, 16))
        if kind == 'text':
            img = Image.new('RGB', (w * 8, h * 16))
            px = img.load()
            mem = self.uc.mem_read(0xB8000, 4000)
            for row in range(h):
                for col in range(w):
                    ch = mem[(row * w + col) * 2]
                    at = mem[(row * w + col) * 2 + 1]
                    fg = ega_rgb(EGA_DEFAULT[at & 15])
                    bg = ega_rgb(EGA_DEFAULT[(at >> 4) & 7])
                    for yy in range(16):
                        bits = self.font16[ch * 16 + yy]
                        for xx in range(8):
                            px[col * 8 + xx, row * 16 + yy] = fg if bits & (0x80 >> xx) else bg
            img.save(path)
            return
        img = Image.new('RGB', (w, h))
        px = img.load()
        if kind == 'planar':
            colors = [self.dac[self.pal[i] & 0x3F] for i in range(16)]
            base = self.visual_page * self.page_bytes()
            bpl = w // 8
            p0, p1, p2, p3 = self.planes
            for y in range(h):
                for xb in range(bpl):
                    o = base + y * bpl + xb
                    a, b, c, d = p0[o], p1[o], p2[o], p3[o]
                    for bit in range(8):
                        m = 0x80 >> bit
                        idx = (1 if a & m else 0) | (2 if b & m else 0) | (4 if c & m else 0) | (8 if d & m else 0)
                        px[xb * 8 + bit, y] = colors[idx]
        elif kind == 'linear':
            for y in range(h):
                for x in range(w):
                    px[x, y] = self.dac256[self.linear[y * 320 + x]]
        else:
            if kind == 'cga4':
                pals = {(0, 0): [2, 4, 6], (0, 1): [10, 12, 14], (1, 0): [3, 5, 7], (1, 1): [11, 13, 15]}
                cols = [ega_rgb(EGA_DEFAULT[self.cga_bg & 15])] + [ega_rgb(EGA_DEFAULT[c]) for c in pals[(self.cga_palette, self.cga_intense)]]
            else:
                cols = [(0, 0, 0), (255, 255, 255)]
            for y in range(h):
                for x in range(w):
                    px[x, y] = cols[self.get_pixel(x, y)]
        img.save(path)
