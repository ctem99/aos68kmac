"""dis.py: code/data separation and an instruction list per module of a Kickstart image (analysis/kickstart-compare.md
sections 2-5).

Code is found by recursive descent (m68k-elf-objdump -m m68k, all of 68000-68060 with FPU and 68851/68030 MMU, decodes
each instruction; an instruction's decoding depends only on the bytes at its address, so decodings are cached).
Entry points, in classes:
  R  rt_Init (AUTOINIT: the InitTable's init routine and its vectors), and the function tables found in the module's
     chunk: longword tables (4 or more longs into the chunk, ended by $FFFFFFFF) and word-offset tables ($FFFF, 4 or
     more words relative to the table, ended by $FFFF), as exec's MakeFunctions reads them (both forms).
  J  targets of a computed jump through a table right after it (JMP (d8,PC,Xn) with BRA entries, or word offsets
     read by MOVE.W (d,PC,Xn) from a table that the JMP adds).
  H  pointers in reached code (PC-relative LEA/PEA, absolute longs in operands) to an address in the module whose
     first 8 decoded instructions hold no invalid word.
What descent does not reach is data, or code reached only in ways not followed (other computed jumps); it is decoded
linearly as class U and kept apart.
usage: python3 -I dis.py ROM [module]   (ROM: 063, A1200, A4000) prints the class counts per module."""
import os, re, subprocess, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from roms import *

LINE = re.compile(r'^\s*([0-9a-f]+):\t([0-9a-f ]+?)\s*\t(\S+)\s*(.*)$')
CC = ('t', 'f', 'hi', 'ls', 'cc', 'cs', 'ne', 'eq', 'vc', 'vs', 'pl', 'mi', 'ge', 'lt', 'gt', 'le', 'ra', 'hs', 'lo')


class Dis:
    def __init__(self, key):
        self.key, self.path, self.rom, self.ins = key, ALL[key], load(key), {}

    def run(self, a, b):
        out = subprocess.run(['m68k-elf-objdump', '-b', 'binary', '-m', 'm68k', '-D', '--insn-width=22',
                              '--adjust-vma=0x%x' % BASE, '--start-address=0x%x' % a, '--stop-address=0x%x' % b,
                              self.path], capture_output=True, text=True, check=True).stdout
        for line in out.split('\n'):
            m = LINE.match(line)
            if m:
                x = int(m.group(1), 16)
                n = 2 * len(m.group(2).split())
                if x + 22 > b and b < BASE + len(self.rom): break
                self.ins.setdefault(x, (n, m.group(3), m.group(4).strip()))

    def get(self, a):
        if a is None or a & 1 or not BASE <= a < BASE + len(self.rom) - 2: return None
        if a not in self.ins: self.run(a, min(a + 0x400, BASE + len(self.rom)))
        return self.ins.get(a)

    def linear(self, a, b):
        """linear decoding of [a, b)"""
        out, x = [], a
        while x < b:
            i = self.get(x)
            if not i: break
            out.append((x,) + i); x += i[0]
        return out


def target(ops):
    m = re.search(r'0x([0-9a-f]+)$', ops) or re.search(r'%pc@\(0x([0-9a-f]+)\)$', ops)
    return int(m.group(1), 16) if m else None


def is_bcc(mn):
    return (mn[0] == 'b' and mn[1:-1] in CC and mn[-1] in 'swl') or mn in ('bras', 'braw', 'bral') or \
        (mn[0] == 'b' and mn[1:] in CC)


def invalid(mn): return mn.startswith('.') or mn == 'illegal'


def module_ranges(r):
    """per RomTag (in image order): its chunk [tag or $F80000 for the first, next tag)"""
    tags = romtags(r)
    out = []
    for i, t in enumerate(tags):
        lo = t['tag'] if i else BASE
        hi = tags[i + 1]['tag'] if i + 1 < len(tags) else BASE + len(r)
        out.append((t, lo, hi))
    return out


def tables(r, lo, hi, lo2, hi2):
    """function tables in [lo, hi) whose entries point into [lo2, hi2): (table address, [targets])"""
    out = []
    a = lo
    while a < hi - 8:
        o = a - BASE
        # longword table
        k, tg = o, []
        while k + 4 <= hi - BASE and lo2 <= L(r, k) < hi2 and not L(r, k) & 1: tg.append(L(r, k)); k += 4
        if len(tg) >= 4 and k + 4 <= len(r) and L(r, k) == 0xFFFFFFFF:
            out.append((a, tg)); a = BASE + k + 4; continue
        if True:
            k, tg = o + (2 if W(r, o) == 0xFFFF else 0), []
            while k + 2 <= hi - BASE and W(r, k) != 0xFFFF:
                t = a + struct.unpack('>h', r[k:k + 2])[0]
                if not (lo2 <= t < hi2) or t & 1: break
                tg.append(t); k += 2
            if (len(tg) >= 4 if W(r, o) == 0xFFFF else len(tg) >= 8) and W(r, k) == 0xFFFF:
                out.append((a, tg)); a = BASE + k + 2; continue
        a += 2
    return out


def plausible(d, a, n=8):
    x = a
    if W(d.rom, a - BASE) == 0 and W(d.rom, a - BASE + 2) == 0: return False
    for _ in range(n):
        i = d.get(x)
        if not i or invalid(i[1]): return False
        if i[1] in ('rts', 'rte', 'rtr') or i[1].startswith('jmp') or i[1] in ('bras', 'braw', 'bral'): return True
        x += i[0]
    return True


def descend(d, entries, lo, hi):
    """recursive descent from entries {addr: class} inside [lo, hi); returns {addr: class}, the set of computed jumps
    left unresolved, and the invalid words met"""
    code, todo, comp, bad = {}, list(entries.items()), [], []
    while todo:
        a, c = todo.pop()
        while True:
            if a in code or not lo <= a < hi: break
            i = d.get(a)
            if not i: break
            n, mn, ops = i
            if invalid(mn): bad.append(a); break
            code[a] = c
            nxt = a + n
            if mn in ('rts', 'rte', 'rtr', 'rtd', 'rtm') or mn.startswith('rtd'): break
            if mn.startswith('jmp') or mn.startswith('jsr'):
                t = target(ops)
                if t is not None and '%pc@(' not in ops or t is not None and re.match(r'^%pc@\(0x[0-9a-f]+\)$', ops):
                    todo.append((t, c))
                elif mn.startswith('jmp'):
                    jt = jumptable(d, a, ops, lo, hi)
                    if jt: todo += [(x, 'J') for x in jt]
                    else: comp.append(a)
                if mn.startswith('jmp'): break
                a = nxt; continue
            if mn.startswith('bsr') or (is_bcc(mn) and not mn.startswith('bra')) or mn.startswith('db') or \
                    (mn.startswith('fb') and mn[2:] not in ('ra',)) or mn.startswith('fdb'):
                t = target(ops)
                if t is not None: todo.append((t, c))
                a = nxt; continue
            if mn.startswith('bra'):
                t = target(ops)
                if t is not None: todo.append((t, c))
                break
            a = nxt
    return code, comp, bad


def jumptable(d, a, ops, lo, hi):
    """targets of a computed JMP through a table that follows it"""
    m = re.match(r'^%pc@\((?:0x)?([0-9a-f]+),%[ad]\d:[wl](?::\d)?\)$', ops)
    if not m: return None
    base = int(m.group(1), 16)
    out = []
    x = base                         # BRA entries
    while lo <= x < hi:
        w = W(d.rom, x - BASE)
        if w == 0x6000: out.append(x + 2 + struct.unpack('>h', d.rom[x - BASE + 2:x - BASE + 4])[0]); x += 4
        elif w & 0xFF00 == 0x6000 and w & 0xFF not in (0, 0xFF): out.append(x + 2 + struct.unpack('b', bytes([w & 0xFF]))[0]); x += 2
        else: break
    if out: return out
    # word offsets: move.w (base,pc,dX.w),dX before the jmp
    x = base
    while lo <= x < hi and len(out) < 256:
        t = base + struct.unpack('>h', d.rom[x - BASE:x - BASE + 2])[0]
        if not (lo <= t < hi) or t & 1 or t <= x and t >= base or not plausible(d, t, 3): break
        out.append(t); x += 2
    return out if len(out) >= 2 else None


def operand_ptrs(i, lo, hi):
    n, mn, ops = i
    out = []
    for m in re.finditer(r'(?<![\w@])0x([0-9a-f]{6,8})\b', ops):
        v = int(m.group(1), 16)
        if lo <= v < hi and not v & 1: out.append(v)
    return out


def analyse(key, only=None):
    """per module: dict(tag, lo, hi, code {addr: class}, comp, unreached [(lo, hi)])"""
    d = Dis(key)
    res = []
    for t, lo, hi in module_ranges(d.rom):
        if only and t['name'].strip() != only: continue
        # code of a module may lie before its RomTag (filesystem, ram-handler, shell): the chunk is widened to the
        # previous RomTag's rt_EndSkip when rt_Init lies before the tag
        lo2 = lo
        if t['init'] < lo: lo2 = max(BASE, t['init'] & ~1)
        ent = {}
        ai = autoinit(d.rom, t)
        if ai:
            if lo2 <= ai['init'] < hi: ent[ai['init']] = 'R'
            for v in ai['vecs']: ent[v] = 'R'
        else:
            ent[t['init']] = 'R'
        for ta, tg in tables(d.rom, lo2, hi, lo2, hi):
            for x in tg: ent.setdefault(x, 'R')
        code, comp, bad = descend(d, ent, lo2, hi)
        # heuristic pointers, repeated until nothing new
        for _ in range(6):
            new = {}
            for a in list(code):
                for p in operand_ptrs(d.ins[a], lo2, hi):
                    if p not in code and p not in new and plausible(d, p): new[p] = 'H'
            if not new: break
            c2, cp2, b2 = descend(d, new, lo2, hi)
            for a, c in c2.items(): code.setdefault(a, c)
            comp += cp2; bad += b2
        cov = set()
        for a in code: cov.update(range(a, a + d.ins[a][0], 2))
        un, x = [], lo2
        while x < hi:
            if x in cov: x += 2; continue
            y = x
            while y < hi and y not in cov: y += 2
            un.append((x, y)); x = y
        res.append(dict(tag=t, lo=lo2, hi=hi, code=code, comp=comp, bad=bad, unreached=un, dis=d))
    return res, d


if __name__ == '__main__':
    res, d = analyse(sys.argv[1], sys.argv[2] if len(sys.argv) > 2 else None)
    for m in res:
        nb = sum(d.ins[a][0] for a in m['code'])
        cls = {c: sum(1 for v in m['code'].values() if v == c) for c in 'RJH'}
        print('%-24s %06X-%06X %6d bytes, code %6d bytes (R %d J %d H %d instructions), computed jumps left %d, invalid words met %d' % (
            m['tag']['name'].strip(), m['lo'], m['hi'], m['hi'] - m['lo'], nb, cls['R'], cls['J'], cls['H'], len(m['comp']), len(m['bad'])))
