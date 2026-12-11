"""align.py: relocation-aware alignment of two Kickstart images (analysis/kickstart-compare.md section 2).

Both images are taken as words with every longword that addresses the image masked (roms.masked). Runs of equal masked
words are found from anchors (a 24-word masked sequence that occurs exactly once in each image) and extended both ways;
overlapping runs are merged. Each masked longword inside a run is then checked: the address in image A, carried through
the runs to image B, must be the address in image B ("relocation-consistent"); one that is not is a real difference.
What no run covers is a real difference too: inserted, removed or changed bytes.

usage: python3 -I align.py A B      (A, B: 063, A1200, A4000)"""
import sys, os, bisect
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from roms import *

K = 24


def runs(ma, mb):
    def grams(m):
        d = {}
        for i in range(len(m) - K):
            h = hash(tuple(m[i:i + K]))
            d[h] = -1 if h in d else i
        return d
    ga, gb = grams(ma), grams(mb)
    seeds = sorted((i, gb[h]) for h, i in ga.items() if i >= 0 and gb.get(h, -1) >= 0)
    out, cover = [], -1
    for i, j in seeds:
        if i < cover and out and out[-1][1] - out[-1][0] == j - i: continue     # inside the last run, same delta
        s = 0
        while i - s - 1 >= 0 and j - s - 1 >= 0 and ma[i - s - 1] == mb[j - s - 1]: s += 1
        e = 0
        while i + e < len(ma) and j + e < len(mb) and ma[i + e] == mb[j + e]: e += 1
        r = (i - s, j - s, s + e)
        if r not in out: out.append(r)
        cover = max(cover, i + e)
    out = sorted(set(out))
    # keep the longest run per A word (drop runs wholly inside a longer one in A)
    keep = []
    for r in sorted(out, key=lambda r: -r[2]):
        if not any(k[0] <= r[0] and r[0] + r[2] <= k[0] + k[2] for k in keep): keep.append(r)
    return sorted(keep)        # (A word index, B word index, words)


def clean(rs, ra, rb):
    """runs cut where they cross a RomTag of one image that the other image does not have at the same place under the
    same name (the RomTag pattern 4AFC + two masked longwords matches any RomTag); overlaps in A or B given to the longer
    run; runs below 8 words dropped"""
    ta = {(t['tag'] - BASE) // 2: t['name'] for t in romtags(ra)}
    tb = {(t['tag'] - BASE) // 2: t['name'] for t in romtags(rb)}
    out = []
    for x, y, n in rs:
        cuts = sorted({i for i in range(n) if (x + i in ta or y + i in tb) and ta.get(x + i) != tb.get(y + i)})
        lo = 0
        for c in cuts + [n]:
            if c > lo: out.append((x + lo, y + lo, c - lo))
            lo = c + 1
            while lo < n and lo - c < 5: lo += 1      # the RomTag's first 5 words belong to neither
    usedA, usedB, res = set(), set(), []
    for x, y, n in sorted(out, key=lambda r: -r[2]):
        i = 0
        while i < n:
            if x + i in usedA or y + i in usedB: i += 1; continue
            j = i
            while j < n and x + j not in usedA and y + j not in usedB: j += 1
            if j - i >= 8:
                res.append((x + i, y + i, j - i))
                usedA.update(range(x + i, x + j)); usedB.update(range(y + i, y + j))
            i = j
    return sorted(res)


class Map:
    def __init__(self, rs):
        self.rs = rs; self.k = [r[0] for r in rs]

    def __call__(self, a):
        """image address in A -> address in B, None when no run covers it"""
        w = (a - BASE) // 2
        i = bisect.bisect_right(self.k, w) - 1
        if i >= 0:
            x, y, n = self.rs[i]
            if x <= w < x + n: return a + 2 * (y - x)
        return None


def check(ra, rb, rs):
    """masked longwords inside runs whose addresses do not correspond: [(A addr, B addr, A value, B value)]"""
    m, bad = Map(rs), []
    for x, y, n in rs:
        for i in range(n - 1):
            a, b = 2 * (x + i), 2 * (y + i)
            va, vb = L(ra, a), L(rb, b)
            if 0x00F8 <= va >> 16 <= 0x00FF and va != vb:
                t = {m(va - k) + k for k in (0, 1, 2) if m(va - k) is not None}     # an end address: the word before
                if vb not in t: bad.append((BASE + a, BASE + b, va, vb))
    return bad


def gaps(rs, n, side):
    """word ranges of image side (0 A, 1 B) that no run covers"""
    iv = sorted((r[side], r[side] + r[2]) for r in rs)
    out, p = [], 0
    for lo, hi in iv:
        if lo > p: out.append((p, lo))
        p = max(p, hi)
    if p < n: out.append((p, n))
    return out


def owner(tags, a):
    """the module whose chunk (its RomTag up to the next RomTag) holds address a"""
    own = '(header)'
    for t in tags:
        if t['tag'] <= a: own = t['name'].strip()
    return own


if __name__ == '__main__':
    A, B = sys.argv[1], sys.argv[2]
    ra, rb = load(A), load(B)
    rs = clean(runs(masked(ra), masked(rb)), ra, rb)
    ta, tb = romtags(ra), romtags(rb)
    print('%s vs %s: %d runs, %d words of %s covered' % (A, B, len(rs), sum(r[2] for r in rs), A))
    for side, (nm, tg) in enumerate(((A, ta), (B, tb))):
        print('-- not covered in %s (address, bytes, module chunk):' % nm)
        for lo, hi in gaps(rs, len(ra) // 2, side):
            print('   %06X-%06X %6d  %s' % (BASE + 2 * lo, BASE + 2 * hi, 2 * (hi - lo), owner(tg, BASE + 2 * lo)))
    bad = check(ra, rb, rs)
    print('-- relocation-inconsistent longwords inside runs: %d' % len(bad))
    for a, b, va, vb in bad[:200]:
        print('   %s %06X=%08X  %s %06X=%08X  %s' % (A, a, va, B, b, vb, owner(ta, a)))
    print('-- bytes not covered, per module chunk:')
    for side, (nm, tg) in enumerate(((A, ta), (B, tb))):
        c = {}
        for lo, hi in gaps(rs, len(ra) // 2, side): c[owner(tg, BASE + 2 * lo)] = c.get(owner(tg, BASE + 2 * lo), 0) + 2 * (hi - lo)
        print('   %s: %s' % (nm, ', '.join('%s %d' % kv for kv in c.items())))
