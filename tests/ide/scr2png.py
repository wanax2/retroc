"""Render an IDE screen dump (.scr from rcide --script 'shot') to PNG with the VGA 8x16 font."""
import sys, os, struct, zlib

HERE = os.path.dirname(os.path.abspath(__file__))
FONT = open(os.path.join(HERE, '..', 'font8x16.bin'), 'rb').read()
PAL = [(0, 0, 0), (0, 0, 170), (0, 170, 0), (0, 170, 170), (170, 0, 0), (170, 0, 170), (170, 85, 0), (170, 170, 170),
       (85, 85, 85), (85, 85, 255), (85, 255, 85), (85, 255, 255), (255, 85, 85), (255, 85, 255), (255, 255, 85), (255, 255, 255)]


def render(src, dst, scale=1):
    d = open(src, 'rb').read()
    w, h = struct.unpack('<HH', d[:4])
    cx, cy = d[4], d[5]
    cells = d[6:]
    W, H = w * 9, h * 16
    rows = []
    for y in range(H):
        row = bytearray()
        cyc, fy = divmod(y, 16)
        for x in range(w):
            ch, at = cells[(cyc * w + x) * 2], cells[(cyc * w + x) * 2 + 1]
            fg, bg = PAL[at & 15], PAL[(at >> 4) & 7]
            bits = FONT[ch * 16 + fy]
            if cx == x and cy == cyc and fy >= 14:
                bits = 0xFF
            for b in range(9):
                if b < 8:
                    on = (bits >> (7 - b)) & 1
                else:
                    on = (bits & 1) if 0xC0 <= ch <= 0xDF else 0
                row += bytes(fg if on else bg)
        rows.append(bytes(row))
    raw = b''.join(b'\x00' + r for r in rows)

    def chunk(t, data):
        c = struct.pack('>I', len(data)) + t + data
        return c + struct.pack('>I', zlib.crc32(t + data) & 0xffffffff)
    png = b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', W, H, 8, 2, 0, 0, 0)) + chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b'')
    open(dst, 'wb').write(png)


if __name__ == '__main__':
    render(sys.argv[1], sys.argv[2])
