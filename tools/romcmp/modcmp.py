"""modcmp.py: a module compared between two images as normalised instruction streams (analysis/kickstart-compare.md
section 2): moved code and relocated addresses are told apart from real changes.

Each image's module chunk becomes a token list: at an instruction start that dis.py's descent reached (R, J, H), the
instruction with every address inside the module (branch targets, PC-relative operands, absolute longs, decimal
immediates) replaced by "@"; elsewhere one token per word: the masked word (roms.masked). The two lists are aligned
with difflib.SequenceMatcher; a removed run that recurs whole inside an inserted run (or the other way) is moved code.
What is left is printed with addresses on both sides; a library's routine is named by its function table entry at or
before the address (LVO -6*(n+1); names from an .fd file when given).

usage: python3 -I modcmp.py A B module [--fd file.fd] [--ctx n]"""
import os, re, sys, difflib
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from roms import *
from dis import analyse, tables
from funcmp import fdnames

ADDR = re.compile(r'0x([0-9a-f]{5,8})\b')
IMM = re.compile(r'#(\d{7,8})\b')


def tokens(m, d):
    lo, hi = m['lo'], m['hi']
    mw = masked(d.rom)
    out, x = [], lo
    while x < hi:
        if x in m['code']:
            n, mn, ops = d.ins[x]
            o = IMM.sub(lambda q: '@' if lo <= int(q.group(1)) < hi else q.group(0), ops)
            o = ADDR.sub(lambda q: '@' if lo <= int(q.group(1), 16) < hi else q.group(0), o)
            o = re.sub(r'%pc@\([^)]*\)', '%pc@(@)', o) if '%pc@' in o else o
            out.append((x, n, 'i %s %s' % (mn, o), '%s %s' % (mn, ops)))
            x += n
        else:
            w = mw[(x - BASE) // 2]
            out.append((x, 2, 'w %04x' % w, 'dc.w $%04x' % W(d.rom, x - BASE)))
            x += 2
    return out


def namer(m, d, fd):
    ts = tables(d.rom, m['lo'], m['hi'], m['lo'], m['hi'])
    if not ts: return lambda a: ''
    t = max(ts, key=lambda t: len(t[1]))
    ent = sorted((e, k) for k, e in enumerate(t[1]))

    def f(a):
        best = None
        for e, k in ent:
            if e <= a: best = (e, k)
        if not best: return ''
        lvo = 6 * (best[1] + 1)
        return 'LVO -%d %s+$%X' % (lvo, fd.get(lvo, '#%d' % best[1]), a - best[0])
    return f


def compare(A, B, MOD, fd={}, ctx=0, out=print):
    ma, da = analyse(A, MOD); ma = ma[0]
    mb, db = analyse(B, MOD); mb = mb[0]
    ta, tb = tokens(ma, da), tokens(mb, db)
    sm = difflib.SequenceMatcher(None, [t[2] for t in ta], [t[2] for t in tb], autojunk=False)
    ops = [o for o in sm.get_opcodes() if o[0] != 'equal']
    dels = [(o, [t[2] for t in ta[o[1]:o[2]]]) for o in ops if o[2] > o[1]]
    ins = [(o, [t[2] for t in tb[o[3]:o[4]]]) for o in ops if o[4] > o[3]]

    def contains(big, small):
        if not small: return False
        n = len(small)
        return any(big[i:i + n] == small for i in range(len(big) - n + 1))
    na, nb = namer(ma, da, fd), namer(mb, db, fd)
    real = []
    for o in ops:
        tag, i1, i2, j1, j2 = o
        sa, sb = [t[2] for t in ta[i1:i2]], [t[2] for t in tb[j1:j2]]
        moved_a = sa and len(sa) >= 4 and any(contains(x, sa) for p, x in ins if p != o)
        moved_b = sb and len(sb) >= 4 and any(contains(x, sb) for p, x in dels if p != o)
        if (not sa or moved_a) and (not sb or moved_b):
            continue
        real.append(o)
    out('%s: %s %06X-%06X (%d tokens), %s %06X-%06X (%d tokens); %d differing runs, %d after moved code is set aside' % (
        MOD, A, ma['lo'], ma['hi'], len(ta), B, mb['lo'], mb['hi'], len(tb), len(ops), len(real)))
    for tag, i1, i2, j1, j2 in real:
        a0 = ta[i1][0] if i1 < len(ta) else ma['hi']; b0 = tb[j1][0] if j1 < len(tb) else mb['hi']
        a1 = ta[i2 - 1][0] + ta[i2 - 1][1] if i2 > i1 else a0; b1 = tb[j2 - 1][0] + tb[j2 - 1][1] if j2 > j1 else b0
        out('\n== %s: %s %06X-%06X (%d bytes) %s | %s %06X-%06X (%d bytes) %s' % (
            tag, A, a0, a1, a1 - a0, na(a0), B, b0, b1, b1 - b0, nb(b0)))
        for t in ta[max(0, i1 - ctx):i1]: out('        %06X  %s' % (t[0], t[3]))
        for t in ta[i1:i2]: out('   -    %06X  %s' % (t[0], t[3]))
        for t in tb[j1:j2]: out('   +    %06X  %s' % (t[0], t[3]))
        for t in ta[i2:i2 + ctx]: out('        %06X  %s' % (t[0], t[3]))
    return real


if __name__ == '__main__':
    A, B, MOD = sys.argv[1:4]
    fd = fdnames(sys.argv[sys.argv.index('--fd') + 1]) if '--fd' in sys.argv else {}
    ctx = int(sys.argv[sys.argv.index('--ctx') + 1]) if '--ctx' in sys.argv else 2
    compare(A, B, MOD, fd, ctx)
