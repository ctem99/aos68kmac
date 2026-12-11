"""hw.py: absolute hardware addresses per module of a Kickstart image (analysis/kickstart-compare.md section 4).

Every longword at an even offset whose value lies in a hardware range is taken; the instruction that holds it is
found by decoding at the 1-4 words before it (the decoding whose operands name the value; preferred: one that
dis.py's descent reached). With an instruction, the access is classed: W (the value is the destination of a MOVE,
CLR, logic or bit op), R (source, TST, CMP, BTST), B (LEA, MOVE.L #, MOVEA: the base of later d16(An) accesses, listed
from the linear code after it until An is written or the flow ends). Without one: D (data: a table entry).

usage: python3 -I hw.py ROM [module]"""
import os, re, sys, collections
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from roms import *
from dis import analyse, module_ranges

RANGES = [
    (0xDFF000, 0xDFF200, 'custom'), (0xBFD000, 0xBFF000, 'CIA'), (0xDA0000, 0xDB0000, 'Gayle IDE/PCMCIA $DA'),
    (0xDE0000, 0xDF0000, 'Gary/Ramsey/Gayle ID $DE'), (0xDC0000, 0xDD0000, 'RTC $DC'), (0xDD0000, 0xDE0000, '$DD (A3000 SDMAC / A4000 IDE)'),
    (0xD80000, 0xDA0000, '$D8-$D9'), (0xDB0000, 0xDC0000, '$DB'), (0xB80000, 0xB90000, 'Akiko $B8'),
    (0xE80000, 0xF00000, 'autoconfig $E8'), (0xF00000, 0xF80000, 'cartridge/diag $F0'), (0xE00000, 0xE80000, 'ext ROM $E0'),
    (0xA00000, 0xA80000, 'PCMCIA attr/IO $A0'), (0x600000, 0xA00000, 'PCMCIA common $60-$9F'),
    (0xC00000, 0xD80000, 'slow RAM $C0'), (0xFF000000, 0xFF010000, 'Zorro III config $FF00'),
]
WR = ('move', 'clr', 'and', 'or', 'eor', 'not', 'neg', 'add', 'sub', 'bset', 'bclr', 'bchg', 'st', 'sf', 's', 'tas', 'movep')


def rng(v):
    for lo, hi, n in RANGES:
        if lo <= v < hi: return n
    return None


def ops_split(ops):
    d, cur, res = 0, '', []
    for ch in ops:
        d += ch == '('; d -= ch == ')'
        if ch == ',' and not d: res.append(cur); cur = ''
        else: cur += ch
    return res + [cur]


def access(mn, ops, v):
    o = ops_split(ops)
    hx = '0x%x' % v
    if mn.startswith('lea') or mn.startswith('pea') or (mn.startswith('move') and o[0].startswith('#') and o[-1].startswith('%a')) \
            or (mn.startswith('movea')):
        return 'B'
    if mn.startswith(('tst', 'cmp', 'btst')): return 'R'
    if o[-1].strip() == hx or o[-1].startswith(hx):
        if mn.startswith('jsr') or mn.startswith('jmp'): return 'J'
        return 'W'
    if o[0].startswith('#'): return 'I'          # an immediate value
    return 'R'


def follow(d, a, an, limit=60):
    """d16(An) operands in the linear code after a until An is written or the flow ends"""
    out, x = [], a
    rn = '%' + an
    for _ in range(limit):
        i = d.get(x)
        if not i: break
        n, mn, ops = i
        o = ops_split(ops)
        for k, op in enumerate(o):
            m = re.match(re.escape(rn) + r'@(?:\((-?\d+)\))?$', op.strip())
            if m:
                rw = 'W' if k == len(o) - 1 and mn.startswith(WR) and not mn.startswith(('tst', 'cmp', 'btst')) else 'R'
                out.append((int(m.group(1) or 0), rw, mn))
        if o and o[-1].strip() in (rn, rn + '@+', rn + '@-') and not mn.startswith(('tst', 'cmp')): break
        if mn in ('rts', 'rte', 'rtr') or mn.startswith('jmp') or mn.startswith('bra'): break
        x += n
    return out


def scan(key, only=None):
    res, d = analyse(key, only)
    r = d.rom
    out = []
    for m in res:
        name = m['tag']['name'].strip()
        hits = []
        for x in range(m['lo'] - BASE, m['hi'] - BASE - 3, 2):
            v = L(r, x)
            n = rng(v)
            if not n: continue
            best = None
            for back in (2, 4, 6, 8):
                a = BASE + x - back
                i = d.get(a)
                if i and a + i[0] >= BASE + x + 4 and re.search(r'(?<![0-9a-fx])0x%x\b' % v, i[2]):
                    if best is None or a in m['code']: best = (a, i)
            if best:
                a, (ln, mn, ops) = best
                k = access(mn, ops, v)
                cls = m['code'].get(a, 'U')
                extra = ''
                if k == 'B':
                    an = ops_split(ops)[-1].strip().lstrip('%')
                    an = {'fp': 'a6', 'sp': 'a7'}.get(an, an)
                    if re.match(r'^a\d$', an):
                        f = follow(d, a + ln, an)
                        extra = ' '.join('%s%+d' % (rw, off) for off, rw, mn2 in f)
                hits.append((BASE + x, v, n, k, cls, a, mn, ops, extra))
            else:
                hits.append((BASE + x, v, n, 'D', 'U', None, '', '', ''))
        out.append((name, m, hits))
    return out, d


if __name__ == '__main__':
    out, d = scan(sys.argv[1], sys.argv[2] if len(sys.argv) > 2 else None)
    for name, m, hits in out:
        if not hits: continue
        c = collections.Counter((h[2], h[3]) for h in hits)
        print('%-24s %s' % (name, ', '.join('%s %s %d' % (k[0], k[1], v) for k, v in sorted(c.items()))))
        for at, v, n, k, cls, a, mn, ops, extra in hits:
            print('    %06X %08X %s %s %s %s' % (at, v, k, cls, ('%06X %s %s' % (a, mn, ops)) if a else 'data', ('| ' + extra) if extra else ''))
