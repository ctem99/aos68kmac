"""The Amiga's picture drawn by the host from the chip memory and the chip registers of a stopped machine, to be held against the
Mac's screen (compare). It shares nothing with the cartridge's renderer: the rules are those of the Hardware Reference Manual
(resources/docs/amiga/AmigaDevDocs: hard_2 copper, hard_3 playfields, hard_4 sprites, hard_a registers) and of the AA chip set's
specification of 06/07/91 (AA, page of the PDF; resources/tools/amiga/amiga_replacement_project).

A frame is gone through line by line: the copper's moves with their place on the line, the bitplanes' fetch (DDFSTRT, DDFSTOP, FMODE,
modulos), the window as a flip-flop, one playfield, two, half-bright, HAM6 and HAM8, eight sprites (attached, wide, used again
further down), the palette of 256 colours of 24 bits. A colour changed inside a line is drawn a little before its place, and once
more COP_LATE pixels further on: the copper's cycles taken by planes, sprites and the blitter are not counted, so any place between
passes. What the cartridge shows otherwise by design is followed: a window's place on the screen (column), whole pixels of a finer
scroll, a pointer written during the fetch, the fixed colour table of an 8-bit screen (fixed), a line on which the copper sets more
colours than the cartridge draws at their places (MANY).
Not drawn, and said so (Unknown): interlace, scan doubling, super-hires. Memory and registers are those at the start of the
cartridge's drawing; no program runs until it is done, so nothing changes meanwhile.

    python3 -I tests/chipdraw.py <kept chips> <out.png>    # draws again what tests/games.py kept of a mark (<mark>.chips)"""
import math, struct, sys, zlib

COP_LATE, COP_SOON = 48, 8                                 # hires pixels: 12 and 2 colour clocks
INTO = 24                                                  # colour clocks: a register (no colour) written this far into the fetch counts as before it
FETCH0, SPR0 = 0x18, 25                                    # first colour clock of a fetch (hard_3); first line of the sprites' DMA (hard_4), PAL

MANY, MANY0 = 8, 56                                        # docs/cartridge.md "Moves within a line": more colour moves than these from this colour clock on


class Unknown(Exception): pass


SPREAD = [int.from_bytes(bytes((v >> (7 - i)) & 1 for i in range(8)), 'big') for v in range(256)]    # a plane's byte as eight pixels
BYTES = [[(s << p).to_bytes(8, 'big') for s in SPREAD] for p in range(8)]


def chunky(rows):
    """[(plane's number, its bytes)] of one length as a byte a pixel"""
    n, v = 0, 0
    for p, r in rows:
        t = BYTES[p]
        n, v = len(r) * 8, v | int.from_bytes(b''.join([t[b] for b in r]), 'big')
    return v.to_bytes(n, 'big')


class Frame:
    """mem: the chip memory; cus: the 256 register cells as words; pal: the 256 colours, 24 bits; aga: Alice and Lisa there"""
    def __init__(self, mem, cus, pal, aga, lines=312):
        self.mem, self.mask, self.r, self.pal, self.aga, self.lines = mem, len(mem) - 2, list(cus), list(pal), aga, lines
        self.d2, self.runs = False, [False] * 8
        self.pt = [self.long(0xE0 + 4 * p) for p in range(8)]
        self.sp = [self.long(0x120 + 4 * n) for n in range(8)]
        self.spr = [None] * 8                              # [vstart, vstop, x, attached, data A, data B, width] of a sprite armed
        self.dma = self.reg(0x002)                         # DMACONR: the bits set, not the last word written
        self.at = []                                       # of each line, the pixel at the screen's left edge
        self.many = {}                                     # line: its ways with one palette for the whole line, after each of its colour moves
        self.half = []                                     # as out, the sprites' pixels at the planes' resolution where that differs
        for v in [e[2] for ev in self.copper() for e in ev if e[1] == 0x096]:      # the frame begins as the list's own moves left it in the one before
            self.dma = self.dma | v & 0x7FFF if v & 0x8000 else self.dma & ~v
        self.out = [self.line(y, ev) for y, ev in enumerate(self.copper())]

    def reg(self, a): return self.r[a >> 1]
    def long(self, a): return self.r[a >> 1] << 16 | self.r[(a >> 1) + 1]
    def word(self, a): a &= self.mask; return self.mem[a] << 8 | self.mem[a + 1]

    # ---- the copper: [(colour clock from which it acts, register, value, colour clock of the write)] of each line
    def copper(self):
        ev = [[] for _ in range(self.lines)]
        if self.dma & 0x0280 != 0x0280: return ev
        pc, y, h, n = self.long(0x080), 0, 0, 0
        lc1, lc2 = pc, self.long(0x084)
        own = {a: self.reg(a) for a in (0x08E, 0x090, 0x092, 0x094, 0x100, 0x1FC)}       # as the list leaves them: they say which cycles the planes take
        dma, got = self.dma, None
        def step(y, h):
            """the copper's next cycle: every other colour clock but those in which planes are fetched (hard_3, figure of the DMA time
            slots: lores 8 4 6 2 7 3 5 1, hires 4 2 3 1 twice, the copper's the 1st, 3rd, 5th, 7th; a wider fetch leaves the rest of its round free, AA 21)"""
            h += 2
            if h >= 226: y, h = y + 1, h - 226
            a, b, u, take = got
            while a <= y & 511 < b and h >= u[0] and h < u[1] and (h - u[0]) % u[2] >> 1 in take: h += 2
            return y, h
        def slots():
            a, b, c0, fm = own[0x08E], own[0x090], own[0x100], own[0x1FC] if self.aga else 0
            hires, np = c0 >> 15, c0 >> 12 & 7 | (c0 & 0x10 if self.aga else 0) >> 1
            strt, stop = max(own[0x092] & 0xFE, FETCH0), min(own[0x094] & 0xFE, 0xD8)
            if self.aga and own[0x094] & 0xFE > 0xE2: strt = FETCH0        # as in line()
            unit = max(8, (4 if hires else 8) * (1, 2, 2, 4)[fm & 3])
            take = [i for i, p in enumerate((4, 3, 4, 3) if hires and unit == 8 and not fm & 3 else (8, 6, 7, 5)) if p <= np] if dma & 0x0300 == 0x0300 else []
            return a >> 8, b >> 8 | (0 if b & 0x8000 else 0x100), (strt, strt + ((max(0, stop - strt) + unit - 1) // unit + 1) * unit, unit), take
        got = slots()
        while y < self.lines and n < 30000:
            n += 1
            a, b = self.word(pc), self.word(pc + 2)
            pc += 4
            y0, at = step(y, h)                            # a move: two memory cycles, every other colour clock (hard_2); the second at `at`
            y, h = step(y0, at)
            if y > y0: at = 0
            if y >= self.lines: break
            if not a & 1:
                reg = a & 0x1FE
                if reg < 0x40 and not (self.reg(0x02E) & 2 and (self.aga or reg >= 0x10)): break       # COPCON's CDANG (hard_2)
                if reg == 0x088: pc = lc1; continue
                if reg == 0x08A: pc = lc2; continue
                if reg == 0x080: lc1 = lc1 & 0xFFFF | b << 16
                if reg == 0x082: lc1 = lc1 & 0xFFFF0000 | b
                if reg == 0x084: lc2 = lc2 & 0xFFFF | b << 16
                if reg == 0x086: lc2 = lc2 & 0xFFFF0000 | b
                ev[y].append((h, reg, b, at))
                if reg in own or reg == 0x096:
                    if reg in own: own[reg] = b
                    else: dma = dma | b & 0x7FFF if b & 0x8000 else dma & ~b
                    got = slots()
                continue
            if (a, b) == (0xFFFF, 0xFFFE): break
            vp, hp, ve, he = a >> 8, a & 0xFE, b >> 8 & 0x7F | 0x80, b & 0xFE
            past = lambda y, h: ((y & ve & 255) << 8 | h & he) >= ((vp & ve) << 8 | hp & he)
            if b & 1:                                      # SKIP
                if past(y, h): pc += 4
                continue
            y, h = step(*step(y, h))                       # WAIT
            if past(y, h): continue
            while y < self.lines:
                if (y & ve & 255) < (vp & ve): y, h = y + 1, 0; continue
                while h < 227 and not past(y, h): h += 2
                if h < 227: break
                y, h = y + 1, 0
            y, h = step(y, max(h - 2, 0))                  # its last cycle: the first free one from there on
        return ev

    # ---- registers
    def setcol(self, pal, n, v):
        c3 = self.reg(0x106) if self.aga else 0
        n |= (c3 >> 13) << 5
        c = (v >> 8 & 15) << 16 | (v >> 4 & 15) << 8 | v & 15
        pal[n] = pal[n] & 0xF0F0F0 | c if c3 & 0x200 else c * 17         # LOCT: the low four bits of each gun (AA 17)

    def write(self, reg, v):
        old, self.r[reg >> 1] = self.r[reg >> 1], v
        if 0x180 <= reg < 0x1C0: self.setcol(self.pal, (reg - 0x180) >> 1, v)
        elif 0x0E0 <= reg < 0x100: self.pt[(reg - 0x0E0) >> 2] = self.long(reg & ~3)
        elif 0x120 <= reg < 0x140: self.sp[(reg - 0x120) >> 2] = self.long(reg & ~3)
        elif reg == 0x096: self.dma = self.dma | v & 0x7FFF if v & 0x8000 else self.dma & ~v
        elif reg in (0x08E, 0x090): self.d2 = False
        elif reg == 0x1E4: self.d2 = True
        elif 0x140 <= reg < 0x180:                         # a sprite's registers written by the copper
            n, k = (reg - 0x140) >> 3, reg & 6
            s = self.spr[n]
            if k in (0, 2):                                # VSTART and VSTOP are compared all through the line, the old ones first
                new, self.r[reg >> 1] = v, old
                self.meet(n)
                self.r[reg >> 1] = new
                self.meet(n)
            if k == 2 and s: s[6] = 0                      # CTL disarms, DATA arms (hard_4)
            elif k == 4: self.arm(n, None, v)
            if s and k in (0, 2): s[2] = self.sprx(n)
            if s and k == 6: s[5] = v << 48

    def ends(self, n):
        pos, ctl = self.r[(0x140 >> 1) + 4 * n], self.r[(0x142 >> 1) + 4 * n]
        return pos >> 8 | (ctl & 4) << 6 | (ctl & 0x40) << 3, ctl >> 8 | (ctl & 2) << 7 | (ctl & 0x20) << 4       # VSTART, VSTOP (AA 8, 9)

    def meet(self, n):
        a, b = self.ends(n)
        if self.y == a: self.runs[n] = True
        if self.y == b: self.runs[n] = False

    def sprx(self, n):
        pos, ctl = self.r[(0x140 >> 1) + 4 * n], self.r[(0x142 >> 1) + 4 * n]
        x = (pos & 255) << 3 | (ctl & 1) << 2 | (ctl >> 4 & 1) | (ctl >> 3 & 1) << 1       # SH10 to SH0 in 35 ns (AA 9)
        return (x >> 1) + 2                                # in hires pixels; one lores pixel later than the window's count

    def arm(self, n, a, v):
        self.spr[n] = [0, 0, self.sprx(n), self.r[(0x142 >> 1) + 4 * n] >> 7 & 1, v << 48, self.r[(0x146 >> 1) + 4 * n] << 48, 16]

    # ---- sprites' DMA of a line
    def sprites(self, y, first):
        fm = self.reg(0x1FC) if self.aga else 0
        wide = (1, 2, 2, 4)[fm >> 2 & 3]                   # words of a fetch (AA 23)
        on = self.dma & 0x0220 == 0x0220 and y >= SPR0
        if fm & 0x8000 and on: raise Unknown('sprites scan-doubled')
        for n in range(8):
            if not on or 0x15 + 4 * n + 2 >= first:            # the planes' fetch took its cycles (hard_3, figure of the DMA time slots)
                self.meet(n)
                continue
            p = self.sp[n] & ~(2 * wide - 1)
            get = lambda q: int.from_bytes(b''.join(self.mem[(q + 2 * i) & self.mask:((q + 2 * i) & self.mask) + 2] for i in range(wide)), 'big') << 16 * (4 - wide)
            if y == SPR0 or y == self.ends(n)[1]:       # the stop: the next two control words
                self.r[(0x140 >> 1) + 4 * n], self.r[(0x142 >> 1) + 4 * n] = self.word(p), self.word(p + 2 * wide)
                self.sp[n], self.spr[n], self.runs[n] = p + 4 * wide, None, False
                continue
            self.meet(n)
            if self.runs[n]:
                self.spr[n] = [0, 0, self.sprx(n), self.r[(0x142 >> 1) + 4 * n] >> 7 & 1, get(p), get(p + 2 * wide), 16 * wide]
                self.sp[n] = p + 4 * wide

    def pieces(self, moves):
        """[[what sprite n shows on the line, from left to right]]: its data are taken when the beam meets its position, so a sprite moved
        by the copper behind that shows again further on (hard_4, sprites reused)"""
        out, last = [[] for _ in range(8)], [0] * 8
        def met(n, to):
            s = self.spr[n]
            if s and s[6] and last[n] <= s[2] - 2 < to: out[n].append(list(s))
        for h, reg, v, at in moves:                        # the counter's pixel two colour clocks' half behind the write (WinUAE 6.1.0, bench/sprtest_winuae.py)
            n = (reg - 0x140) >> 3
            x = 4 * at + 4 - (2 if reg & 4 and self.spr[n] and self.spr[n][6] else 0)
            met(n, x)
            last[n] = x
            self.write(reg, v)
        for n in range(8): met(n, 9999)
        return out

    # ---- a line: [(R, G, B rows)] in hires pixels, one or two ways
    def line(self, y, ev):
        aga = self.aga
        strt = self.reg(0x092) & (0xFE if aga else 0xFC)
        self.y, f0 = y, max(strt, FETCH0)
        # a plane pointer written while the line is fetched: the whole line's, as in the cartridge
        end = self.reg(0x094) & 0xFE
        moves = [e for e in ev if 0x140 <= e[1] < 0x180 and e[0] >= 0x17 + 4 * (e[1] - 0x140 >> 3)]       # behind the sprite's DMA
        late = [e for e in ev if 0x120 <= e[1] < 0x140 and e[0] >= 0x15 + 4 * (e[1] - 0x120 >> 2)]        # a pointer: the next line's
        ev = [e for e in ev if e not in moves and e not in late]
        first = [e[0] < (f0 - 4 if 0x180 <= e[1] < 0x1C0 or e[1] == 0x106 else end if 0x0E0 <= e[1] < 0x100 else f0 + INTO) for e in ev]
        con3 = [e[2] for e in ev if e[1] == 0x106 and e[0] < f0 + INTO]        # for the colours behind it in the list at once, for the picture the line's
        for e, now in zip(ev, first):
            if now: self.write(*e[1:3])
        ev = [e for e, now in zip(ev, first) if not now]
        c0, c1, c2 = self.reg(0x100), self.reg(0x102), self.reg(0x104)
        c3, c4, fm = (con3[-1] if con3 else self.reg(0x106), self.reg(0x10C), self.reg(0x1FC)) if aga else (0x0C00, 0x0011, 0)
        hires, np = c0 >> 15, c0 >> 12 & 7 | (c0 & 0x10 if aga else 0) >> 1
        if c0 & 4: raise Unknown('interlace')
        # the window (hard_3; DIWHIGH: AA 7)
        a, b, hi = self.reg(0x08E), self.reg(0x090), self.reg(0x1E4)
        vs, ve = a >> 8, b >> 8 | (0 if b & 0x8000 else 0x100)
        hs, he = (a & 255) * 2, (b & 255) * 2 + 512
        if self.d2:
            vs, ve = a >> 8 | (hi & 7) << 8, b >> 8 | (hi & 0x700)
            hs, he = hs + (hi >> 5 & 1) * 512, (b & 255) * 2 + (hi >> 13 & 1) * 512
        if he > 910: hs, he = hs if y == vs else 4, 912      # a stop past 455 is never met: open on to the next line (Minimig Denise.v)
        self.at.append(self.at[-1] if self.at else 258)
        if y == 0: self.open = False
        if y == vs: self.open = True
        if y == ve: self.open = False
        fetch = self.open and np and self.dma & 0x0300 == 0x0300
        self.sprites(y, max(self.reg(0x092) & 0xFE, FETCH0) if fetch else 0xFF)
        for e in late: self.write(*e[1:3])
        self.show = self.pieces(moves)
        W = 1024
        idx, rgb, draws = bytearray(W), None, []
        if fetch:
            if c0 & 0x40 and aga: raise Unknown('super-hires')
            if fm & 0x4000: raise Unknown('planes scan-doubled')
            strt = self.reg(0x092) & (0xFE if aga else 0xFC)
            stop = min(self.reg(0x094) & (0xFE if aga else 0xFC), 0xD8)
            # ECS and AGA: a start past $18 with a stop past $E2 is met only in the line after, so the fetch goes on from $18
            # (cart/vecs.c ddf_start)
            if aga and strt > FETCH0 and self.reg(0x094) & 0xFE > 0xE2: strt = FETCH0
            strt = max(strt, FETCH0)
            wide = (1, 2, 2, 4)[fm & 3]
            unit = 8 * wide if not hires else max(8, 4 * wide)         # colour clocks of one round of fetches (AA 21)
            words = ((max(0, stop - strt) + unit - 1) // unit + 1) * (unit >> (2 if hires else 3))
            nbyte, rows = 2 * words, []
            if np > 8: raise Unknown('%d planes' % np)
            for p in range(np):
                q = self.pt[p] & self.mask & ~(2 * wide - 1)
                rows.append((p, (self.mem[q:q + nbyte] + bytes(nbyte))[:nbyte]))
                self.pt[p] = (q + nbyte + struct.unpack('>h', struct.pack('>H', self.reg(0x10A if p & 1 else 0x108) & 0xFFFE))[0]) & 0xFFFFFFFF
            # the first pixel: 8.5 colour clocks after DDFSTRT in lores, 4.5 in hires (hard_3), 8.5 again in hires with wide
            # fetches (cart/vecs.c lead), in hires pixels, the window's count
            x0 = 4 * strt + (18 if hires and wide == 1 else 34)
            late = lambda v: (v >> 8 & 3 | (v & 15) << 2 | (v >> 10 & 3) << 6) if aga else (v & 15) << 2     # 35 ns (AA 16)
            sh = [late(c1 & 0x0F0F), late(c1 >> 4 & 0x0F0F)]
            lim = (64 * wide >> hires) - 1                 # no further than a round's pixels
            # the shifters load at places a round apart counted from $18, not from DDFSTRT (WinUAE drawing.cpp delayoffset)
            # The cartridge shows whole pixels: of a finer scroll the part of a pixel is left out at the window's start
            wait = (sh[0] - (strt - FETCH0) * 8 & lim & ~63) // 2      # whole 16 lores pixels before the first fetched one
            border = aga and c0 & 1 and c3 & 0x22 == 2      # BRDSPRT: sprites show in the border, too (AA, BPLCON3)
            q, w0 = 1 if hires else 2, min(hs, 0x102) if border else hs
            sh = [w0 - x0 - q * int(((w0 - x0) * 2 - (s - (strt - FETCH0) * 8 & lim)) / (2 * q)) for s in sh]
            px = 1 if hires else 2
            dual, ham = c0 & 0x400 and not c0 & 0x800, c0 & 0x800
            field = []
            for k in (0, 1):
                part = [(p, r) for p, r in rows if p & 1 == k]
                c = chunky(part) if part else bytes(nbyte * 8)
                if px == 2:
                    t = bytearray(2 * len(c)); t[0::2] = c; t[1::2] = c; c = bytes(t)
                f = bytes(max(0, x0 + sh[k])) + c[max(0, -x0 - sh[k]):]
                field.append((f + bytes(W))[:W])
            lo, hx = max(0, hs), min(W, he)
            self.at[-1] = self.column(4 if he == 912 else hs, he, x0, 8 * nbyte * px + wait, hires, border)
            one, two = field[0][lo:hx], field[1][lo:hx]
            if border:
                a, b = min(lo, 0x102), max(hx, 0x102 + 640)
                one, two = (bytes(lo - a) + f + bytes(b - hx) for f in (one, two)); lo, hx = a, b
            ebit = bytes([0]) + bytes([1]) * 255
            if dual:
                n1 = bytes((v & 1) | (v >> 1 & 2) | (v >> 2 & 4) | (v >> 3 & 8) for v in range(256))
                of = (0, 2, 4, 8, 16, 32, 64, 128)[c3 >> 10 & 7]
                n2 = bytes(0 if not v & 0xAA else ((v >> 1 & 1) | (v >> 2 & 2) | (v >> 3 & 4) | (v >> 4 & 8)) + of & 255 for v in range(256))
                p1, p2 = one.translate(n1), two.translate(n2)
                front, back = (p2, p1) if c2 & 0x40 else (p1, p2)
                pix = bytes([f or g for f, g in zip(front, back)])
                m1, m2 = p1, p2
            else:
                pix = (int.from_bytes(one, 'big') | int.from_bytes(two, 'big')).to_bytes(hx - lo, 'big')
                m1, m2 = bytes(hx - lo), pix               # one playfield: PF2P rules (hard_4)
            xor = c4 >> 8
            idx[lo:hx] = pix.translate(bytes(v ^ xor for v in range(256))) if xor else pix
            if ham: rgb = self.hold(idx, lo, hx, 1 if hires else 2, np)
            for k in (0, px if any(self.show) else 0):
                try: over = self.over(lo, hx, m1, m2, c2, c3, c4, k)
                except Unknown: over = None                # 35 ns: only at the planes' resolution
                if k and over == draws[0][2]: continue
                i2, rgb2 = bytearray(idx), rgb and list(rgb)
                for x, c in (over or {}).items():
                    i2[x] = c
                    if rgb: rgb2[x] = self.pal[c]
                draws.append((i2, rgb2, over))
        else: lo, hx, draws = 0, 0, [(idx, None, {})]
        ehb = fetch and np == 6 and not hires and not c0 & 0xC00 and not (aga and c2 & 0x200)
        # colours inside the line
        def drawn(idx, rgb, cuts):
            if ehb:
                for _, _, pal in cuts: pal[32:64] = [c >> 1 & 0x7F7F7F for c in pal[:32]]
            way = [bytearray(), bytearray(), bytearray()]
            for g, s in enumerate((16, 8, 0)):
                for x, to, pal in cuts: way[g] += idx[x:to].translate(bytes(c >> s & 255 for c in pal))
                if rgb: way[g][lo:hx] = bytes(c >> s & 255 for c in rgb[lo:hx])
                if c0 & 1 and c3 & 0x20: way[g][:lo], way[g][hx:] = bytes(lo), bytes(W - hx)     # BRDRBLNK
            return way
        ways, half, start = [], [], list(self.pal)
        cols = [e for e in ev if 0x180 <= e[1] < 0x1C0 or e[1] == 0x106]
        for late in ((-COP_SOON, COP_LATE) if cols else (0,)):
            self.pal[:] = start
            keep, cuts, x, pals, n = self.reg(0x106), [], 0, [list(start)], 0
            for h, reg, v, _ in cols:
                to = max(0, min(W, 4 * h + late))
                if to > x: cuts.append((x, to, list(self.pal))); x = to
                if reg == 0x106: self.r[0x106 >> 1] = v
                else: self.setcol(self.pal, (reg - 0x180) >> 1, v)
                if self.pal != pals[-1]:
                    pals.append(list(self.pal))
                    n += h >= MANY0
            cuts.append((x, W, list(self.pal)))
            self.r[0x106 >> 1] = keep
            for k, (i2, rgb2, over) in enumerate(draws):
                if over is not None: (half if k else ways).append(drawn(i2, rgb2, cuts))
            if n > MANY: self.many[y] = lambda: ([drawn(i2, rgb2, [(0, W, list(p))])] for p in pals[::-1] for i2, rgb2, over in draws if over is not None)
        for e in ev:
            if not 0x180 <= e[1] < 0x1C0: self.write(*e[1:3])
        self.half.append(half)
        return ways

    @staticmethod
    def column(hs, he, x0, n, hires, border):
        """the hires pixel at the screen's left edge: the cartridge shows a window in the screen's middle, one wider than the screen
        without its pixels beside the n from the fetch's start to its last, and cuts what is still too wide on both sides (cart/vecs.c, the line's
        layout). border: sprites show in the border, the normal display's 320 pixels at least are shown"""
        if border: hs, he = min(hs, 0x102), max(he, 0x102 + 640)
        elif he - hs > 640: hs = max(hs, x0); he = min(he, x0 + n)
        over = he - hs - 640
        return hs + (over // 2 if hires or over < 0 else over // 4 * 2)

    def hold(self, idx, lo, hx, px, np):
        """hold and modify (hard_3; eight planes: AA 30, the two control bits in planes 1 and 2)"""
        out, c, eight = [0] * 1024, self.pal[0], np == 8
        for x in range(lo, hx):
            if (x - lo) % px == 0 or x == lo:
                v = idx[x]
                k, d = (v & 3, v >> 2) if eight else (v >> 4 & 3, v & 15)
                if k == 0: c = self.pal[d]
                else:
                    s = (0, 0, 16, 8)[k]                   # 1 blue, 2 red, 3 green
                    c = c & ~(0xFC << s) | d << 2 + s if eight else c & ~(0xFF << s) | d * 17 << s
            out[x] = c
        return out

    def over(self, lo, hx, m1, m2, c2, c3, c4, unit=0):
        """{x: colour register} of the sprites that show in front of the playfields (BPLCON2: hard_4). unit: a plane's pixel in
        hires ones, into which finer sprite pixels go, the first that shows of each (the cartridge's, sprite.c spr_pixels)"""
        got, sp = {}, self.show
        if not any(sp): return got
        px = (2, 2, 1, .5)[c3 >> 6 & 3]
        if not unit and px < 1: raise Unknown('sprites of 35 ns')
        def bits(n):
            d = {}
            for j, s in enumerate(sp[n]):
                a, b, new, end = s[4], s[5], {}, sp[n][j + 1][2] if j + 1 < len(sp[n]) else 9999
                for i in range(s[6]):
                    v = a >> 63 - i & 1 | (b >> 63 - i & 1) << 1
                    x = s[2] + i * px
                    if not v or x >= end: continue
                    if unit:                               # every plane's pixel that it touches
                        for k in range(int(x - lo) // unit * unit, math.ceil((min(x + px, end) - lo) / unit) * unit): new.setdefault(lo + k, v)
                    else:
                        for k in range(px): new[x + k] = v
                d.update(new)
            return d
        for pair in range(4):
            e, o = bits(2 * pair), bits(2 * pair + 1)
            if sp[2 * pair + 1] and sp[2 * pair + 1][0][3]:
                lay = {x: (e.get(x, 0) | o.get(x, 0) << 2) + (c4 & 15) * 16 for x in {*e, *o}}
            else:
                lay = {x: v + 4 * pair + (c4 & 15) * 16 for x, v in o.items()}
                lay.update({x: v + 4 * pair + (c4 >> 4 & 15) * 16 for x, v in e.items()})
            f1, f2 = pair < (c2 & 7), pair < (c2 >> 3 & 7)
            for x, c in lay.items():
                if lo <= x < hx and x not in got:
                    got[x] = c if (f1 or not m1[x - lo]) and (f2 or not m2[x - lo]) else -1
        return {x: c for x, c in got.items() if c >= 0}


def compare(frame, img):
    """(rows of the screen that are none of the picture's lines near their place, rows that are one with the sprites at the
    planes' resolution). Each row is held against the lines that may follow the ones the row before may be: the same one, the
    next, the one after"""
    w, h, px = img
    def row(y, ways, s):
        ox = frame.at[y]
        if any(all(x[g][ox:ox + w] == s[g] for g in range(3)) for x in ways): return True
        if len(ways) < 2: return False
        a, b = ways                                        # a change inside the line: each pixel one of the two ways
        return all(p == q or p == t for g in range(3) for p, q, t in zip(s[g], a[g][ox:ox + w], b[g][ox:ox + w]))
    coarse, bad, may = 0, [], set(range(frame.lines))
    for r in range(h):
        s = [px[r * w * 3 + g:(r + 1) * w * 3:3] for g in range(3)]
        now = {y for y in may if row(y, frame.out[y], s)}
        if not now:
            now = {y for y in may if frame.half[y] and row(y, frame.half[y], s)}
            coarse += bool(now)
        if not now:
            for y in may & set(frame.many):
                if callable(frame.many[y]): frame.many[y] = list(frame.many[y]())        # drawn when first asked for
            now = {y for y in may & set(frame.many) if any(row(y, x, s) for x in frame.many[y])}
        if not now:
            bad.append(r)
            may = {y + k for y in may for k in (0, 1, 2) if y + k < frame.lines}
            if len(may) > 40: may = set(range(frame.lines))
        else: may = {y + k for y in now for k in (0, 1, 2) if y + k < frame.lines}
    return bad, coarse


# The cartridge's fixed colour table on an 8-bit screen, for HAM and for more colours in a frame than a table holds: 3 bits of red
# and green, 2 of blue (cart/vecs.c pix24, rgb332)
RG3, B2 = bytes((v >> 5) * 255 // 7 for v in range(256)), bytes((v >> 6) * 85 for v in range(256))


def fixed(frame, img):
    """the frame's lines in the colours of the fixed table, when the screen has no others; else False"""
    w, h, px = img
    if not all(set(px[g::3]) <= set(t) for g, t in enumerate((RG3, RG3, B2))): return False
    table = lambda ways: [[bytes(l).translate(t) for l, t in zip(x, (RG3, RG3, B2))] for x in ways]
    for ways in frame.out + [x for x in frame.half if x]: ways[:] = table(ways)
    frame.many = {y: lambda f=f: [table(ways) for ways in (f() if callable(f) else f)] for y, f in frame.many.items()}
    return True


def check(chips, img):
    """(rows other, rows with the sprites at the planes' resolution, the picture drawn at the screen's size) for the screen img and
    guest.py's chips; Unknown when it cannot be drawn or held against that screen"""
    mem, cus, pal = chips
    if img[0] != 640: raise Unknown('a screen %d pixels wide' % img[0])
    f = Frame(mem, cus, pal, (cus[2] >> 8 & 0x7F) >= 0x22)
    bad, coarse = compare(f, img)
    if bad and fixed(f, img): bad, coarse = compare(f, img)
    return bad, coarse, picture(f, img[0]) if bad else None


def picture(f, w=640):
    out = bytearray()
    for y in range(26, f.lines):
        b = bytearray(3 * w)
        for g in range(3): b[g::3] = f.out[y][0][g][f.at[y]:f.at[y] + w]
        out += b * 2
    return w, 2 * (f.lines - 26), bytes(out)


def pack(chips): return struct.pack('>I', len(chips[0])) + chips[0] + struct.pack('>256H256I', *chips[1], *chips[2])


def unpack(b):
    n = struct.unpack('>I', b[:4])[0]
    v = struct.unpack('>256H256I', b[4 + n:4 + n + 1536])
    return b[4:4 + n], v[:256], v[256:]


def png(path, img):
    w, h, px = img
    chunk = lambda t, d: struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d))
    rows = b''.join(b'\0' + px[y * w * 3:(y + 1) * w * 3] for y in range(h))
    with open(path, 'wb') as f:
        f.write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0)) + chunk(b'IDAT', zlib.compress(rows)) + chunk(b'IEND', b''))


if __name__ == '__main__':
    mem, cus, pal = unpack(open(sys.argv[1], 'rb').read())
    png(sys.argv[2], picture(Frame(mem, cus, pal, (cus[2] >> 8 & 0x7F) >= 0x22)))
