#!/usr/bin/env python3
"""kssites.py: the Kickstart write sites to plain custom registers that cart/vecs.c patch_plain rewrites to the
cells' writable alias $DFE000, and the write sites to the custom page that vecs.c ks_aline makes
Line-A sites, found by rules in the image itself, whatever its version. mkimage.py calls tables() at image time on the ROM it is given and
puts the tables in the cartridge's ROM data (vecs.c struct ks_data). kickfile/kssites.h has the same rules in C, for a Kickstart file started on the Mac.

usage: python3 -I kssites.py [--rom cart/ks.rom]
  prints the sites: offset in the image, kind (abs, d16 or al), instruction

A plain register is one whose cell is the whole write (cart/chip.c cus_plain), so a write through the alias $DFE000 does
what the trapped write does, with no trap. The set here is the complement of custom_write's cases (SIDE, colours
$180-$1BE, sprite CTL/DATA); at boot patch_plain checks each site again against cus_plain, so a register that gets a
meaning there leaves the rewrite, and those of the display (DIWSTRT to DDFSTOP, BPLxPT to BPL2MOD, sprites, DIWHIGH,
FMODE), whose line on the screen counts, stay on the trap.

Plain sites, each a change of one word, the instruction's last (same length, flags and timing; no stub):
- abs.l: "move/clr ..., $00DFFxxx": the address's low word $Fxxx becomes $Exxx. Found by decoding every occurrence
  of 00DF Fxxx in the image as the end of a MOVE or CLR.
- d16(An): "move/clr ..., d16(An)" where An is the custom base on every path to the instruction: d16 becomes
  d16 - $1000. Found by following the code (branches both ways, calls that keep An) from each root until An is written.
The roots (roots):
- each "lea $DFF000,An" outside exec.library (exec's cold start and alert run before the cartridge has the machine);
- the return of a call to a subroutine that sets An so on every path (its LEA within its first NEAR bytes), and of a call to such a call;
- for Line-A sites alone: the return of a call that sets An on some path only (unless the instruction in front of the call reads through An: An is
  another pointer there, on the paths that leave it); a "movea.l d(A5),An" in a function whose local d(A5) is set to $DFF000.
The code followed from a root, its region, is taken for plain sites when it holds no computed jump, and when no word anywhere in the image that
reads as a branch, call or address, and no instruction in front that runs on, leads into it before a site from outside (the regions of the same An
count as inside); else its sites become Line-A sites.
Line-A sites (the opcode word becomes an A-line word at each start, cart/vbr.c aline_ks; cart.S aline_hook carries the
write out): "move.w/move.l Dn/An/#imm/d16(As),..." (cart/vbr.c al_word) that the alias rewrite leaves on the trap:
- to $00DFFxxx, a register with side effects (the DISABLE and ENABLE sites excepted: patch_intena makes them stubs);
- to d16(An), a custom register, from the roots: every register from a root for Line-A sites alone and in a region not taken; the registers with
  side effects in a region with a plain site. The handler takes the address at each write and completes a write elsewhere too, so
  these need no proof of An, only the evidence that the writes go to the custom page.
Not taken: an opcode word that is the last word of a page (aline_site refuses it), the other forms (CLR, (An) source),
and every site in a module that cart/devices/romdev.c hides (cart/kshidden.h's names; from the RomTag to its rt_EndSkip): its
code never runs, and the pages wholly inside it read zeros once they are fast RAM (vecs.c give_pages).
A site that is not found stays on the trap: slower, and right all the same."""
import argparse, os, re, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import m68kdis

BASE, SIZE = 0x00F80000, 0x80000
CUSTOM = 0x00DFF000
NEAR = 64                                          # kickfile/kssites.h KS_NEAR
DEEP = 4                                           # KSS_DEEP: subroutines followed within one another
SIDE = {0x024, 0x02A, 0x030, 0x032, 0x034, 0x036, 0x058, 0x05A, 0x05E, 0x096, 0x09A, 0x09C, 0x09E,
        0x098, 0x08E, 0x090, 0x1E4, 0x0A6, 0x0B6, 0x0C6, 0x0D6, 0x0A8, 0x0B8, 0x0C8, 0x0D8, 0x0AA, 0x0BA, 0x0CA, 0x0DA, 0x1DC}
CC = ('cc', 'cs', 'eq', 'ne', 'ge', 'gt', 'le', 'lt', 'hi', 'ls', 'mi', 'pl', 'vc', 'vs')
NEXT, RTS, END, JMP, BRA, BCC, CALL = range(7)     # how the code goes on after an instruction; END: RTE, RTR, RTD, ILLEGAL
AN = ['%a0', '%a1', '%a2', '%a3', '%a4', '%a5', '%fp', '%sp']


def plain1(o):
    return 0 <= o < 0x200 and not o & 1 and o not in SIDE and not 0x180 <= o < 0x1C0 \
        and not (0x140 <= o < 0x180 and (o & 6) in (2, 4))


def plain(o, size):
    return plain1(o) and plain1(o + 2) if size == 4 else plain1(o & ~1)


def s16(w): return w - 0x10000 if w & 0x8000 else w


def store(op):
    """(operand size, the destination's mode << 3 | register) of a MOVE or CLR; size 0: another instruction"""
    if 1 <= op >> 12 <= 3: return (1, 4, 2)[(op >> 12) - 1], (op >> 6 & 7) << 3 | op >> 9 & 7
    if op & 0xFF00 == 0x4200 and op >> 6 & 3 != 3: return 1 << (op >> 6 & 3), op & 0x3F
    return 0, 0


def al_word(op):
    """the A-line word of a MOVE (cart/vbr.c al_word): bits 2-0 Am, 6-3 the source register (D0-D7 0-7, A0-A7 8-15) or
    5-3 As, 7 an immediate source, 8 long, 9 abs.l, 10 a d16(As) source; 0: not a form"""
    w, dm, dr, sm, sr = 0x100 if op >> 12 == 2 else 0, (op >> 6) & 7, (op >> 9) & 7, (op >> 3) & 7, op & 7
    if op >> 12 not in (2, 3): return 0
    if dm == 5: w |= dr
    elif dm == 7 and dr == 1: w |= 0x200
    else: return 0
    if sm <= 1: w |= (sm * 8 + sr) << 3
    elif sm == 5: w |= 0x400 | sr << 3
    elif sm == 7 and sr == 4: w |= 0x80
    else: return 0
    return 0xA000 | w


def split_ops(ops):
    depth, cur, res = 0, '', []
    for ch in ops:
        depth += ch == '('
        depth -= ch == ')'
        if ch == ',' and not depth: res.append(cur.strip()); cur = ''
        else: cur += ch
    return res + [cur.strip()] if cur else res


def reglist(s):
    out = set()
    for part in s.split('/'):
        x, _, y = part.partition('-')
        out.update(m68kdis.REG[m68kdis.REG.index(x):m68kdis.REG.index(y or x) + 1])
    return out


class Ins:
    """an instruction: n bytes, mn and ops as m68kdis.py prints them, flow and to (the target; None computed), wr: the address registers it
    writes, saves and restores: the registers of a MOVEM to -(sp) and from (sp)+"""
    def __init__(self, n, text):
        self.n, (self.mn, self.ops) = n, m68kdis.fields(text)
        mn, o = self.mn, split_ops(self.ops)
        self.flow, self.to, self.saves, self.restores = NEXT, None, (), ()
        if mn == 'rts': self.flow = RTS
        elif mn in ('rte', 'rtr', 'rtd', 'illegal'): self.flow = END
        elif mn == 'jmp': self.flow = JMP
        elif mn == 'jsr' or mn.startswith('bsr'): self.flow = CALL
        elif mn.startswith('bra'): self.flow = BRA
        elif mn[0] == 'b' and mn[1:3] in CC and len(mn) <= 4 or mn.startswith('db') or re.match(r'f(db|b)', mn): self.flow = BCC
        if self.flow in (JMP, CALL, BRA, BCC):
            m = re.match(r'(?:%pc@\()?0x([0-9a-f]+)\)?$', o[-1])
            self.to = int(m.group(1), 16) if m else None
        self.wr = {r for r in AN if r + '@+' in self.ops or r + '@-' in self.ops}
        if mn.startswith('movem') and len(o) == 2 and '@' not in o[1] and not o[1].startswith('0x'):
            regs = reglist(o[1])
            self.wr |= regs & set(AN)
            if o[0] == '%sp@+': self.restores = regs
        elif mn.startswith('movem') and o[-1:] == ['%sp@-'] and o[0].startswith('%'): self.saves = reglist(o[0])
        elif mn == 'exg' or mn.startswith('link') or mn.startswith('unlk'): self.wr |= set(o) & set(AN)
        elif o and not mn.startswith('cmp') and not mn.startswith('tst'): self.wr |= {o[-1]} & set(AN)


class Region:
    """the code followed from start with An the custom base. at: the root's instruction, every: for Line-A sites alone; code: the instructions
    reached with An unchanged, kills: those that change it; sites: whether plain sites are among them"""
    def __init__(self, at, start, an, every):
        self.at, self.start, self.an, self.every = at, start, an, every


class Sites:
    """the write sites of a 512 KB image: plain {address of the word rewritten: (its instruction, long)}, al [addresses of the opcode words]"""
    def __init__(self, rom):
        assert len(rom) == SIZE, 'a Kickstart image of 512 KB'
        self.rom, self.ins, self.kept, self.left = rom, {}, {}, {}
        self.plain, self.al = {}, []
        self.tags()
        self.regions = self.roots()
        for r in self.regions:
            r.code, r.kills, r.sites, whole = self.region(r.start, r.an)
            if not whole: r.every = True
        self.closed()
        self.find()

    def w(self, a): return self.rom[a - BASE] << 8 | self.rom[a - BASE + 1]
    def l(self, a): return int.from_bytes(self.rom[a - BASE:a - BASE + 4], 'big')

    def get(self, a):
        """the instruction at a, None: none there"""
        if a not in self.ins:
            i = None
            if a is not None and not a & 1 and BASE <= a < BASE + SIZE:
                n, text = m68kdis.decode(self.rom, BASE, a)
                if n > 0 and not text.startswith('.short') and a + n <= BASE + SIZE: i = Ins(n, text)
            self.ins[a] = i
        return self.ins[a]

    def tags(self):
        """exec.library's end, and [tag, rt_EndSkip) of each module named in cart/kshidden.h ks_hidden[] (exec/resident.h: rt_MatchTag
        +2, rt_EndSkip +6, rt_Name +14)"""
        with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'cart', 'kshidden.h')) as f: src = f.read()
        names = set(re.findall(r'"([^"]+)"', re.search(r'ks_hidden\[\] = \{(.*?)\};', src, re.S).group(1)))
        self.exec_end, self.hidden, x = BASE, [], self.rom.find(b'\x4a\xfc')
        while 0 <= x < SIZE - 26:
            a = BASE + x
            if not x & 1 and self.l(a + 2) == a and BASE <= self.l(a + 14) <= BASE + SIZE - 32:
                name = self.rom[self.l(a + 14) - BASE:].split(b'\0', 1)[0].decode('latin-1')
                if name == 'exec.library': self.exec_end = self.l(a + 6)
                if name in names: self.hidden.append((a, self.l(a + 6)))
            x = self.rom.find(b'\x4a\xfc', x + 1)

    def live(self, a): return not any(lo <= a < hi for lo, hi in self.hidden)

    # ---- what a subroutine does to An
    def keeps(self, t, an, deep):
        """the subroutine at t returns with An unchanged: it never writes An, or it saves An with its first MOVEM and
        every RTS follows a MOVEM that restores it"""
        if deep > DEEP: return False
        if (t, an) in self.kept: return self.kept[t, an]
        self.kept[t, an] = False
        first = self.get(t)
        if not first: return False
        saved, seen, work, rets = AN[an] in first.saves, set(), [t], 0
        while work:
            a = work.pop()
            i = self.get(a)
            if not i: return False
            if a in seen: continue
            seen.add(a)
            if i.flow == RTS:
                rets += 1
                if saved and not (a - 4 in seen and self.get(a - 4).n == 4 and AN[an] in self.get(a - 4).restores): return False
                continue
            if not saved and AN[an] in i.wr or i.flow == END or i.flow == JMP and i.to is None: return False
            if i.flow in (JMP, BRA): work.append(i.to); continue
            if i.flow == BCC: work += [i.to, a + i.n]; continue
            if i.flow == CALL and not saved:
                if i.to is None:
                    if an < 2: return False
                elif not self.keeps(i.to, an, deep + 1): return False
            work.append(a + i.n)
        self.kept[t, an] = rets > 0
        return rets > 0

    def sets(self, t, an, deep):
        """what the subroutine at t leaves in An: 2 the custom base on every path, 1 on some, 0 on none"""
        if deep > DEEP: return 0
        if (t, an) in self.left: return self.left[t, an]
        self.left[t, an] = 0
        seen, work, every, some = set(), [(t, False)], True, False
        while work:
            a, cus = work.pop()
            i = self.get(a)
            if not i: every = False; continue
            if (a, cus) in seen: continue
            seen.add((a, cus))
            if self.w(a) == 0x41F9 | an << 9 and self.l(a + 2) == CUSTOM: work.append((a + 6, True)); continue
            if AN[an] in i.wr: cus = False
            if i.flow == RTS:
                if cus: some = True
                else: every = False
                continue
            if i.flow == END or i.flow == JMP and i.to is None: every = False; continue
            if i.flow in (JMP, BRA): work.append((i.to, cus)); continue
            if i.flow == BCC: work += [(i.to, cus), (a + i.n, cus)]; continue
            if i.flow == CALL:
                if i.to is None: cus = cus and an >= 2
                elif not self.keeps(i.to, an, deep + 1): cus = self.sets(i.to, an, deep + 1) == 2
            work.append((a + i.n, cus))
        self.left[t, an] = 2 if some and every else 1 if some else 0
        return self.left[t, an]

    # ---- the code from the roots
    def region(self, start, an):
        """(code, kills, whether a d16(An) MOVE or CLR to a plain register is in the code, whether the code is whole: no computed jump, an
        instruction wherever it goes). A library call (JSR d16(An)) is taken to keep A2-A7 and change A0, A1 (the calling convention)"""
        code, kills, work, sites, whole = set(), set(), [start], False, True
        while work:
            a = work.pop()
            i = self.get(a)
            if not i: whole = False; continue
            if a in code or a in kills: continue
            if AN[an] in i.wr: kills.add(a); continue
            code.add(a)
            size, dst = store(self.w(a))
            if size and dst == 0x28 | an and plain(self.w(a + i.n - 2), size): sites = True
            if i.flow in (RTS, END): continue
            if i.flow == JMP and i.to is None: whole = False; continue
            if i.flow in (JMP, BRA): work.append(i.to); continue
            if i.flow == BCC: work += [i.to, a + i.n]; continue
            if i.flow == CALL and (an < 2 if i.to is None else not self.keeps(i.to, an, 1) and self.sets(i.to, an, 1) != 2):
                code.remove(a); kills.add(a); continue
            work.append(a + i.n)
        return code, kills, sites, whole

    def roots(self):
        out = []

        def add(*r):
            if not BASE <= r[0] < self.exec_end: out.append(Region(*r))

        x = self.rom.find(b'\x00\xdf\xf0\x00', 2)
        while 0 <= x < SIZE - 6:
            a = BASE + x - 2
            if not a & 1:
                op = self.w(a)
                if op & 0xF1FF == 0x41F9 and op != 0x4FF9: add(a, a + 6, op >> 9 & 7, False)
                if op == 0x2B7C:                                        # move.l #$DFF000,d(a5)
                    for r in self.local(a, self.w(a + 6)): add(*r)
            x = self.rom.find(b'\x00\xdf\xf0\x00', x + 1)
        first = 0
        for _ in range(2):                                              # calls to a LEA, calls to those
            last = len(out)
            near = {}
            for r in out[first:last]:
                for t in range(max(BASE, r.at - NEAR), r.at + 1, 2): near.setdefault(t, r.an)
            for a in range(BASE, BASE + SIZE - 8, 2):
                op = self.w(a)
                if op & 0xFF00 != 0x6100 and op not in (0x4EB9, 0x4EBA): continue
                i = self.get(a)
                if not i or i.to not in near: continue
                an = near[i.to]
                k = self.sets(i.to, an, 0)
                if k == 1 and a >= BASE + 4 and self.w(a - 4) & 0x3F == 0x28 | an: continue
                if k: add(a, a + i.n, an, k != 2)
            first = last
        return out

    def local(self, a, d):
        """the "movea.l d(a5),An" after the "move.l #$DFF000,d(a5)" at a, in its function: from its LINK A5 to its UNLK A5, RTS"""
        t = a
        while t > BASE and a - t < 0x1000 and self.w(t) != 0x4E55: t -= 2
        if self.w(t) != 0x4E55: return
        e = self.rom.find(b'\x4e\x5d\x4e\x75', a - BASE)
        while e & 1 and e > 0: e = self.rom.find(b'\x4e\x5d\x4e\x75', e + 1)
        e = min(BASE + e if e > 0 else BASE + SIZE, a + 0x2000, BASE + SIZE - 4)
        while t < e:
            i = self.get(t)
            if i and self.w(t) & 0xF1FF == 0x206D and self.w(t + 2) == d and t > a: yield t, t + 4, self.w(t) >> 9 & 7, True
            t += i.n if i else 2

    def branch_words(self, targets):
        """{target: addresses of the words in the image that, read as a branch, a DBcc, a JSR/JMP abs.l or a PC-relative JSR/JMP/LEA/PEA, lead
        there}, for the targets (data words included: closed is the stricter for them). A word that is the low half of the address of a
        JSR or JMP abs.l into the image is that address and no branch"""
        out, w = {}, [self.rom[x] << 8 | self.rom[x + 1] for x in range(0, SIZE, 2)]
        for k in range(SIZE // 2 - 3):
            op, a = w[k], BASE + 2 * k
            if op & 0xF000 == 0x6000:
                if not op & 0xFF: t = a + 2 + s16(w[k + 1])
                elif op & 0xFF != 0xFF: t = a + 2 + ((op & 0xFF ^ 0x80) - 0x80)
                else: continue
            elif op & 0xF0F8 == 0x50C8 or op in (0x4EBA, 0x4EFA, 0x487A) or op & 0xF1FF == 0x41FA: t = a + 2 + s16(w[k + 1])
            elif op in (0x4EB9, 0x4EF9): t = w[k + 1] << 16 | w[k + 2]
            else: continue
            if t not in targets: continue
            if k >= 2 and w[k - 2] in (0x4EB9, 0x4EF9):
                h = w[k - 1] << 16 | op
                if not h & 1 and BASE <= h <= BASE + SIZE - 2: continue
            out.setdefault(t, []).append(a)
        return out

    def closed(self):
        """a region that a way from outside enters before one of its sites is for Line-A sites alone; until no more is found, as it is
        outside for the others then"""
        words = self.branch_words({a for r in self.regions if not r.every for a in r.code | r.kills})
        reach = {}

        def site_from(x, an):
            if (x, an) not in reach: reach[x, an] = self.region(x, an)[2]
            return reach[x, an]

        def entered(r):
            for x in sorted((r.code | r.kills) - {r.start}):
                for p in words.get(x, ()):
                    if p not in inside[r.an] and p not in cover and site_from(x, r.an): return True
                for p in range(max(x - 10, BASE), x, 2):                # an instruction that ends at x and goes on into it
                    i = self.get(p)
                    if i and p + i.n == x and i.flow not in (RTS, END, BRA, JMP) and p not in inside[r.an] and p not in cover and p != r.at \
                            and site_from(x, r.an): return True
            return False

        again = True
        while again:
            again, taken = False, [r for r in self.regions if not r.every]
            inside = {r.an: set() for r in taken}
            for r in taken: inside[r.an] |= r.code
            # the words inside the instructions (extension words) start no instruction
            cover = {x + k for r in taken for x in r.code | r.kills | {r.at} for k in range(2, self.get(x).n, 2)}
            for r in taken:
                if entered(r): r.every = again = True

    # ---- the sites
    def find(self):
        rom, al = self.rom, set()
        for r in self.regions:
            for x in () if r.every else r.code:
                size, dst = store(self.w(x))
                a = x + self.get(x).n - 2
                if size and dst == 0x28 | r.an and plain(self.w(a), size) and self.live(a): self.plain[a] = x, size == 4
        x = rom.find(b'\x00\xdf')
        while 0 <= x < SIZE - 4:
            if not x & 1 and rom[x + 2] & 0xF0 == 0xF0:                 # abs.l: decoded at each occurrence of the address
                off = self.w(BASE + x + 2) & 0xFFF
                for back in (2, 4, 6, 8):
                    a = BASE + x - back
                    i = self.get(a)
                    if not i or i.n != back + 4: continue
                    (size, dst), w = store(self.w(a)), al_word(self.w(a))
                    if size and dst == 0x39 and plain(off, size) and self.live(a + back + 2): self.plain.setdefault(a + back + 2, (a, size == 4))
                    if back == 8 or not w & 0x200 or plain(off, 4 if w & 0x100 else 2): continue
                    if rom[a - BASE:x + 4] in (bytes.fromhex('33FC400000DFF09A'), bytes.fromhex('33FCC00000DFF09A')): continue   # DISABLE, ENABLE
                    if a & 0xFFE != 0xFFE and self.live(a): al.add(a)
            x = rom.find(b'\x00\xdf', x + 1)
        for r in self.regions:
            for x in r.code | r.kills if r.every or r.sites else ():
                w = al_word(self.w(x))
                if not w or w & 0x200 or w & 7 != r.an: continue
                a = x + self.get(x).n - 2
                off = self.w(a)
                if off >= 0x200 or off & 1 or x & 0xFFE == 0xFFE or not self.live(x) or a in self.plain: continue
                if r.every or not plain(off, 4 if w & 0x100 else 2): al.add(x)
        self.al = sorted(al)

    def listed(self):
        """the sites as lines of text, in address order"""
        rows = [(a, 'abs' if store(self.w(x))[1] == 0x39 else 'd16', x) for a, (x, _) in self.plain.items()] + [(x, 'al', x) for x in self.al]
        return ['%06X %-4s %-6s %s' % (a - BASE, kind, self.get(x).mn, self.get(x).ops) for a, kind, x in sorted(rows)]


def tables(rom, room=None):
    """the tables as data (mkimage.py rom_data): (sites, the image's checksum longword, their bytes, Line-A sites, the hash of their words, their
    bytes), as cart/vecs.c patch_plain and ks_aline read them; no more sites than room bytes hold (None: all), the plain ones first: the rest stays on the trap.
    A plain site: the distance in words from the site before (the first from $F80000) to the word rewritten, and whether it writes a long: one byte
    distance * 2 + long below 128 words, else the byte long and the distance in two bytes, from 65536 words the byte 2 + long and the distance in
    three. A Line-A site: the distance to its opcode word: one byte 1-255, else 0 and the distance in three bytes. The hash: h = h * 31 + word"""
    s, site, al = Sites(rom), bytearray(), bytearray()
    fits = lambda: room is None or len(site) + len(al) + 4 <= room
    n, prev = 0, BASE
    for a in sorted(s.plain):
        if not fits(): break
        k, lg, prev = (a - prev) // 2, int(s.plain[a][1]), a
        site += bytes([k * 2 + lg] if 2 <= k < 128 else [lg, k >> 8, k & 0xFF] if k < 0x10000 else [2 + lg, k >> 16, k >> 8 & 0xFF, k & 0xFF])
        n += 1
    m, h, prev = 0, 0, BASE
    for a in s.al:
        if not fits(): break
        k, h, prev = (a - prev) // 2, (h * 31 + s.w(a)) & 0xFFFFFFFF, a
        al += bytes([k] if 0 < k < 256 else [0, k >> 16, k >> 8 & 0xFF, k & 0xFF])
        m += 1
    return n, s.l(BASE + SIZE - 24), bytes(site), m, h, bytes(al)


def main():
    ap = argparse.ArgumentParser(description='The write sites of a Kickstart image that the cartridge rewrites (cart/vecs.c patch_plain, ks_aline)')
    ap.add_argument('--rom', default='cart/ks.rom')
    with open(ap.parse_args().rom, 'rb') as f: print('\n'.join(Sites(f.read()).listed()))


if __name__ == '__main__':
    main()
