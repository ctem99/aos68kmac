#!/usr/bin/env python3
"""check_sprtest.py ppm phase [clxdat ...]: compares a qemu screendump (PPM, 640x480, 8-bit Mac mode,
AGA build: exact colours) of bench/sprtest phase 1-5 with the expected colour of every display pixel
(lores 320x256 shown 2x wide, 256 -> 480 lines), and the CLXDAT values the program printed with the
expected ones (phase 1: CLXCON 0 and $1082; the others: CLXCON 0). Prints the mismatch count and the
first examples; exit status 1 on a mismatch.

The model follows the rules of the Amiga Hardware Reference Manual ("Sprite Hardware", "Interactions
Among Playfields and Sprites", "Collision Detection", "Dual-Playfield Mode") and the AGA additions
(BPLCON4 ESPRM/OSPRM, FMODE sprite width): it is written apart from cart/sprite.c on purpose. Sprite
positions are display pixels: the program writes HSTART $80 + x (HRM "Horizontal Position").
Phase 5 (moves within a line) is worked out pixel by pixel from its copper list: the copper's cycles
(beam5), then Denise's counter, comparators and shift registers (frame5), as WinUAE has them
(bench/sprtest_winuae.py: every pixel)."""
import sys

S16 = ([0xF0F0], [0x0FF0])


def col12(n):
    return (n & 15) << 8 | ((n >> 4) * 8 + 3) << 4 | (15 - (n & 15))


def rgb(ph, i):
    if ph == 5: return (((i >> 8) & 15) * 17, ((i >> 4) & 15) * 17, (i & 15) * 17)
    if ph == 4:
        return (i, 255 - i, (i * 7) & 255)
    c = col12(i)
    return (((c >> 8) & 15) * 17, ((c >> 4) & 15) * 17, (c & 15) * 17)


def pf(ph, x, y):
    """plane bits (plane n = bit n - 1) at display pixel (x, y)"""
    if ph == 3:
        p1 = (x >> 4) & 3
        xs = x - 4                         # playfield 2 scrolled 4 pixels right (BPLCON1 PF2H 4)
        p2 = ((xs >> 5) & 3) if ((y >> 3) & 1) and xs >= 0 else 0
        return (p1 & 1) | (p2 & 1) << 1 | (p1 & 2) << 1 | (p2 & 2) << 2
    return 5 if (x >> 3) & 1 else 0


def sprites(ph):
    """per sprite: list of (x, y0, y1, A words, B words), attach bit of the odd sprite"""
    L = [[] for _ in range(8)]
    att = [False] * 8
    if ph == 1:
        for n, x in enumerate((16, 24, 56, 96, 60, 136)):
            L[n] = [(x, y, y + 20) + S16 for y in (20, 100, 180)]
        L[6] = [(176, y, y + 20, [0x5555], [0x3333]) for y in (20, 100, 180)]
        L[7] = [(176, y, y + 20, [0x0F0F], [0x00FF]) for y in (20, 100, 180)]
        att[7] = True
    elif ph == 2:
        L[3] = [(100, 40, 60) + S16]
        L[5] = [(200, 0, 256) + S16]
    elif ph == 3:
        for n in range(8):
            L[n] = [(8 + 38 * n, y, y + 20) + S16 for y in (40, 170)]
    else:
        xs = (16, 24, 80, 80, 140, 190, 230, 270)
        for n in range(8):
            a, b = ([0x5555] * 2, [0x3333] * 2) if n == 2 else ([0x0F0F] * 2, [0x00FF] * 2) if n == 3 else ([0xF0F0] * 2, [0x0FF0] * 2)
            L[n] = [(xs[n], y, y + 30, a, b) for y in (30, 150, 200)]
        att[3] = True
    return L, att


def copper5():
    """bench/sprtest.c l5_list: ('w', y, hp) or (register, value)"""
    c = []
    m = lambda r, v: c.append((r, v & 0xFFFF))
    w = lambda y, hp: c.append(('w', 0x2C + y, hp & 0xFE))

    def line(y, pos, datb):
        w(y, 0x34 if datb else 0x30)
        m(0x1A2, 0xF00 | y)
        if not datb: m(0x146, 0); m(0x14E, 0)
        for i, p in enumerate(pos):
            r = 0x140 + 8 * (i & 1)
            if i in ((4, 6) if datb else (8,)): m(0x1A2, (0x0F0 if i == 6 else 0x00F) | y << 8)
            if datb: m(r + 6, 0x0FF0 >> (i & 3))
            m(r + 4, 0x9009 ^ (i * 0x0450) ^ (y << 5))
            m(r, p)

    def off(y): w(y, 6); m(0x142, 0); m(0x14A, 0)
    p12 = (0x50, 0x58, 0x60, 0x68, 0x80, 0x88, 0x90, 0x98, 0xAE, 0xB6, 0xBE, 0xC6)
    w(4, 6); m(0x18A, col12(5)); m(0x100, 0x5200)
    for y in range(8, 16): line(y, (0x54, 0x5D, 0x65, 0x88, 0x90, 0xB2, 0xBB, 0xC3), True)
    off(16)
    for y in range(20, 28): line(y, p12, False)
    off(28); m(0x100, 0x4200)
    for y in range(32, 40): line(y, p12, False)
    off(40)
    y = 44
    for k in range(4):
        for odd in range(2):
            for i in range(6):
                w(y, 6)
                m(0x152, odd); m(0x156, 0); m(0x154, 0xFFFF); m(0x150, 0x60)
                if k == 2: m(0x152, odd)
                w(y, 0x56 + 2 * i)
                m(*((0x154, 0xF0F0), (0x150, 0xA0), (0x154, 0xF0F0), (0x152, odd))[k])
                w(y, 0xC0)
                m(0x152, 0)
                y += 1
    for y in range(96, 104):
        w(y, 6)
        m(0x15A, 0); m(0x15E, 0xFFFF); m(0x15C, 0xFFFF); m(0x158, 0x60)
        w(y, 0x5E)
        m(0x15C, 0xF0F0); m(0x158, 0x66)
    w(104, 6); m(0x15A, 0)
    for y in range(108, 132):
        w(y, 6); m(0x18A, col12(5)); m(0x180, col12(0))
        w(y, 0x40 + 2 * (y & 31)); m(0x18A, 0xFF0); m(0x180, 0x0FF)
        w(y, 0x90 + (y & 7)); m(0x18A, 0xF0F)
    w(132, 6); m(0x18A, col12(5)); m(0x180, col12(0))
    for y in range(136, 144):
        w(y, 0x50 + 2 * (y & 7)); m(0x18A, 0xFF0); w(y, 6); m(0x18A, 0xF0F); w(y, 6); w(y, 6); m(0x18A, col12(5))
    for y in range(148, 164):
        w(y, 0x60); m(0x170, 0xA4 + y - 148)
        w(y, 0xB4); m(0x170, 0x54)
    for y in range(168, 176):
        w(y, 6); m(0x142, 0); m(0x146, 0x0FF0); m(0x144, 0xF0F0); m(0x140, 0xD0)
        w(y, 0x38)
        for i in range(24): m(0x140, 0x3C + 4 * i)
    w(176, 6); m(0x142, 0)
    for y in range(180, 188): w(y, 0xD8); m(0x0E4, 0); m(0x0E6, y & 1)              # plane 2: 0 plane 1's data, 1 its own zeros
    w(192, 6); m(0x092, 0x28); m(0x108, -4); m(0x10A, -4)
    w(200, 6); m(0x092, 0x38); m(0x108, 0); m(0x10A, 0)
    w(256, 6); m(0x18A, 0xF80)
    return c


def beam5():
    """the list's moves as (line, colour clock of the second word's read, register, value): the copper reads a word in each
    even colour clock that no bitplane fetch has (lores, DDF $38-$D0: 20 blocks of 8 clocks from $38, plane 5 in the 7th);
    a WAIT takes two more such clocks, the second at the earliest two before the position it waits for"""
    out, line, clk, planes = [], 0x2C, 0, 4

    def word():
        nonlocal line, clk
        while True:
            if clk >= 226: line += 1; clk = 0
            at, clk = clk, clk + 2
            if not (planes == 5 and 0x38 <= at < 0x38 + 160 and (at - 0x38) & 7 == 6): return at
    for i in copper5():
        word()
        at = word()
        if i[0] != 'w':
            out.append((line, at) + i)
            if i[0] == 0x100: planes = i[1] >> 12
            continue
        word()
        if line < i[1]: line, clk = i[1], max(0, i[2] - 2)
        elif clk < i[2] - 2: clk = i[2] - 2
        word()
    return out


def frame5():
    """the 12-bit colour of every display pixel. Denise's counter h is twice the colour clock of a register write; a colour
    shows from the pixel h; a sprite is compared at every h with the data written before h and the position, control and
    arming written before h - 1, and its first pixel is h + 1; the display window starts at h $81. A plane pointer written
    behind the line's last fetch is the next line's. A fetch from DDFSTRT $28 takes the slots of sprites 5 to 7 (HRM, DMA time
    slots): sprite 6, from line 194 on, shows from line 200 on. Colour 5 set below the window holds at the next frame's top"""
    ev = {}
    for l, at, r, v in beam5(): ev.setdefault(l, []).append((2 * at, r, v))
    pal, img = [col12(n) for n in range(32)], []
    pal[5] = 0xF80                         # the last move of the frame before
    two = 0                                # plane 2 has plane 1's data
    pos, ctl, arm, dat = [0] * 8, [0] * 8, [False] * 8, [[0, 0] for _ in range(8)]
    for y in range(256):
        q = [(h, 0, r, v) for h, r, v in ev.get(0x2C + y, []) if r >= 0x180]
        for h, r, v in ev.get(0x2C + y, []):
            if 0x140 <= r < 0x180:
                if r & 4: q.append((h + 1, 1, r, v))
                if r & 6 != 6: q.append((h + 2, 2, r, v))
        q.sort(key=lambda e: e[0])
        if y in (148, 200): pos[6], ctl[6], arm[6], dat[6] = 0x54, 0, True, [S16[0][0], S16[1][0]]    # DMA
        if y in (164, 210): arm[6] = False
        sh, row = [[0, 0] for _ in range(8)], []
        for h in range(2, 0x81 + 320):
            while q and q[0][0] <= h:
                _, w, r, v = q.pop(0)
                n = (r >> 3) & 7
                if w == 0: pal[(r - 0x180) >> 1] = v
                elif w == 1: dat[n][(r >> 1) & 1] = v
                elif r & 4: arm[n] = True
                elif r & 2: ctl[n] = v; arm[n] = False
                else: pos[n] = v & 0xFF
            c = pf(1, h - 0x81, y) if h >= 0x81 else 0
            if c: c |= two
            for n in range(7, -1, -1):
                v = sh[n][0] >> 15 | (sh[n][1] >> 15) << 1
                if v: c = 16 + 4 * (n >> 1) + v
                sh[n] = [(b << 1) & 0xFFFF for b in sh[n]]
                if arm[n] and h == pos[n] << 1 | ctl[n] & 1: sh[n] = list(dat[n])
            if h >= 0x81: row.append(pal[c])
        for _, w, r, v in q: assert False, 'a move behind the window: line %d' % y
        for h, r, v in ev.get(0x2C + y, []):
            if r == 0x0E6: assert h > 2 * 0xD8; two = 0 if v else 2
        img.append(row)
    return img


def con2(ph, y):
    if ph == 1:
        return 0x0024 if y < 80 else 0x0000 if y < 160 else 0x0010
    if ph == 3:
        return 0x0019 if y < 128 else 0x004B
    return 0 if ph == 4 and y >= 210 else 0x0024


def frame(ph, clxcon=0):
    """expected colour register of every display pixel (256 rows of 320) and CLXDAT"""
    if ph == 5: return frame5(), 0x8001 | 1 << 5 | 1 << 1 | 1 << 6 | 1 << 2 | 1 << 8 | 1 << 4
    L, att = sprites(ph)
    eb, ob = (128, 192) if ph == 4 else (16, 16)
    dpf = ph == 3
    en, mv = (clxcon >> 6) & 63, clxcon & 63
    mv &= en
    colmask = 0x55 | (0x80 if clxcon & 0x8000 else 0) | (0x20 if clxcon & 0x4000 else 0) | \
        (0x08 if clxcon & 0x2000 else 0) | (0x02 if clxcon & 0x1000 else 0)
    clx = 0x8000
    img = []
    for y in range(256):
        row = []
        c2 = con2(ph, y)
        p1, p2, pri2 = min(c2 & 7, 4), min((c2 >> 3) & 7, 4), bool(c2 & 0x40)
        for x in range(320):
            ap = pf(ph, x, y)
            brd = ph == 4 and y >= 196 and not 64 <= x < 288        # the border of the window there: colour 0, sprites
            if brd: ap = 0
            if not brd and (ap & en) == mv:
                clx |= 1
            # playfield colour
            if dpf:
                a = (ap & 1) | ((ap >> 1) & 2)
                b = ((ap >> 1) & 1) | ((ap >> 2) & 2)
                f2 = b != 0 if pri2 else (a == 0 and b != 0)
                pcol = (8 + b) if f2 else a
                code = 4 if ap == 0 else (p2 if f2 else p1)
            else:
                pcol = ap ^ (0x10 if ph == 4 and y >= 210 and not brd else 0)
                code = p2 if ap else 4
            # sprite values
            sv = [0] * 8
            for n in range(8):
                for (sx, y0, y1, A, B) in L[n]:
                    if y0 <= y < y1 and 0 <= x - sx < 16 * len(A):
                        d = x - sx
                        bit = 15 - (d & 15)
                        sv[n] = ((A[d >> 4] >> bit) & 1) | (((B[d >> 4] >> bit) & 1) << 1)
            c = sum(1 << n for n in range(8) if sv[n]) & colmask
            if c:
                g = [bool(c & (3 << (2 * k))) for k in range(4)]
                for (i, j, bit) in ((0, 1, 9), (0, 2, 10), (0, 3, 11), (1, 2, 12), (1, 3, 13), (2, 3, 14)):
                    if g[i] and g[j]:
                        clx |= 1 << bit
                grp = sum(1 << (k + 1) for k in range(4) if g[k])
                ev = (ap & en & 0xAA) == (mv & 0xAA)
                od = (ap & en & 0x55) == (mv & 0x55)
                if ev:
                    clx |= grp << 4
                if od and (ev or dpf):
                    clx |= grp
            out = pcol
            for k in range(4):
                pv = sv[2 * k] | (sv[2 * k + 1] << 2)
                if not pv:
                    continue
                if k < code:
                    if att[2 * k + 1]:
                        out = ob + pv
                    elif sv[2 * k]:
                        out = eb + 4 * k + sv[2 * k]
                    else:
                        out = ob + 4 * k + sv[2 * k + 1]
                break
            row.append(out)
        img.append(row)
    return img, clx


def check(path, ph, rows=None):
    """the pixels of display lines whose middle Mac row lies above rows (default: all) that differ from the model"""
    b = open(path, 'rb').read()
    parts = b.split(b'\n', 3)
    w, h = map(int, parts[1].split())
    d = parts[3]
    img, _ = frame(ph)
    bad, n = [], 0
    for y in range(256):
        Y = ((2 * y + 1) * h) // 512
        if rows is not None and Y >= rows: continue
        for x in range(320):
            e = rgb(ph, img[y][x])
            for X in (2 * x, 2 * x + 1):
                o = (Y * w + X) * 3
                got = tuple(d[o:o + 3])
                n += 1
                if got != e:
                    bad.append((x, y, X, Y, img[y][x], e, got))
    return bad, n


def expected_clx(ph):
    if ph == 1:
        return [frame(1, 0)[1], frame(1, 0x1082)[1]]
    return [frame(ph, 0)[1]]


if __name__ == '__main__':
    p, ph = sys.argv[1], int(sys.argv[2])
    bad, n = check(p, ph)
    print('%s phase %d: %d/%d pixels differ' % (p.split('/')[-1], ph, len(bad), n))
    for e in bad[:8]:
        print('  x %d y %d (X %d Y %d) colour %d want %s got %s' % e)
    fail = bool(bad)
    if len(sys.argv) > 3:
        got = [int(v, 16) for v in sys.argv[3:]]
        want = expected_clx(ph)
        print('CLXDAT got %s want %s' % (' '.join('%04x' % v for v in got), ' '.join('%04x' % v for v in want)))
        fail = fail or got != want
    sys.exit(1 if fail else 0)
