"""libver.py: which library each module of an image names in a LEA to A0-A2 (PC-relative or absolute), and the
#n moved to D0 within the 6 instructions before or after it (the minimum version of an OpenLibrary/OpenResource/
OpenDevice, when the LEA feeds one) (analysis/kickstart-compare.md, mixing modules).

usage: python3 -I libver.py ROM"""
import os, re, sys, collections, struct
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from roms import *
from dis import Dis, module_ranges


def libstrings(r):
    out = {}
    for m in re.finditer(rb'[a-z0-9_.\-]+\.(library|device|resource)\x00', r):
        out[BASE + m.start()] = m.group(0)[:-1].decode()
    return out


def scan(key):
    d = Dis(key); r = d.rom
    mods = module_ranges(r)
    names = libstrings(r)
    out = collections.defaultdict(set)
    for o in range(0, len(r) - 6, 2):
        w = W(r, o)
        if w & 0xF1FF == 0x41FA and (w >> 9) & 7 <= 2: t = BASE + o + 2 + struct.unpack('>h', r[o + 2:o + 4])[0]; ln = 4
        elif w & 0xF1FF == 0x41F9 and (w >> 9) & 7 <= 2: t = L(r, o + 2); ln = 6
        else: continue
        if t not in names: continue
        a = BASE + o
        i = d.get(a)
        if not i or i[0] != ln: continue
        ver = None
        seq = []
        for s in range(a - 24, a, 2):      # a decoding that lands on a
            x, sq = s, []
            while x < a:
                j = d.get(x)
                if not j or j[1].startswith('.'): break
                sq.append(j); x += j[0]
            if x == a and len(sq) > len(seq): seq = sq
        x = a + ln
        after = []
        for _ in range(6):
            j = d.get(x)
            if not j: break
            after.append(j); x += j[0]
            if j[1].startswith('jsr') or j[1].startswith('bsr'): break
        for j in seq[-6:] + after:
            m = re.match(r'^(moveq|movel|movew) #(-?\d+),%d0$', j[1] + ' ' + j[2])
            if m: ver = int(m.group(2))
        mod = [tg['name'].strip() for tg, lo, hi in mods if lo <= a < hi]
        out[mod[0] if mod else '?'].add((names[t], ver))
    return out


if __name__ == '__main__':
    out = scan(sys.argv[1])
    for m in sorted(out):
        print('%-24s %s' % (m, '; '.join('%s%s' % (n, '' if v is None else ' v%d' % v) for n, v in sorted(out[m], key=lambda x: (x[0], x[1] or 0)))))
