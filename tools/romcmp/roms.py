"""roms.py: the three Kickstart 3.1 ROM files compared in analysis/kickstart-compare.md, and RomTag parsing.

struct Resident (exec/resident.h, 3.1 NDK): rt_MatchWord $4AFC +0, rt_MatchTag +2, rt_EndSkip +6, rt_Flags +10,
rt_Version +11, rt_Type +12, rt_Pri +13, rt_Name +14, rt_IdString +18, rt_Init +22. RTF_AUTOINIT $80, RTF_AFTERDOS $04,
RTF_SINGLETASK $02, RTF_COLDSTART $01. Types (exec/nodes.h): NT_DEVICE 3, NT_RESOURCE 8, NT_LIBRARY 9, NT_UNKNOWN 0."""
import os, struct

DIR = '/Volumes/osport/resources/dumps/amiga/kickstarts/Kick31/'
ROMS = {
    '063': DIR + 'Kickstart v3.1 r40.063 (1993-07)(Commodore)(A500-A600-A2000)[!].rom',
    'A1200': DIR + 'Kickstart v3.1 r40.068 (1993-12)(Commodore)(A1200)[!].rom',
    'A4000': DIR + 'Kickstart v3.1 r40.068 (1993-12)(Commodore)(A4000)[!].rom',
}
K = '/Volumes/osport/resources/dumps/amiga/kickstarts/'
MORE = {      # further ROMs (the wider comparison); the CD32 extended ROM is mapped at $E00000
    'CD32': DIR + 'Kickstart v3.1 r40.060 (1993-05)(Commodore)(CD32)[!].rom',
    'CD32ext': DIR + 'CD32 Extended-ROM r40.60 (1993)(Commodore)(CD32).rom',
    '323A1200': K + 'Kick323/Kickstart v3.2.3 r47.115 (2025-04)(Hyperion)(A1200).rom',
    '323A3000': K + 'Kick323/Kickstart v3.2.3 r47.115 (2025-04)(Hyperion)(A3000).rom',
    '323A4000': K + 'Kick323/Kickstart v3.2.3 r47.115 (2025-04)(Hyperion)(A4000).rom',
}
ALL = dict(ROMS, **MORE)
BASES = {'CD32ext': 0xE00000}
BASE = 0xF80000
TYPES = {0: 'unknown', 3: 'device', 8: 'resource', 9: 'library'}


def load(k):
    return open(ALL[k], 'rb').read()


def L(r, o): return struct.unpack('>I', r[o:o + 4])[0]
def W(r, o): return struct.unpack('>H', r[o:o + 2])[0]


def cstr(r, a, base=None):
    o = a - (BASE if base is None else base)
    if not 0 <= o < len(r): return None
    e = r.index(b'\0', o)
    return r[o:e].decode('latin-1')


def romtags(r, base=BASE):
    out = []
    for o in range(0, len(r) - 26, 2):
        if r[o:o + 2] == b'\x4a\xfc' and L(r, o + 2) == base + o:
            t = dict(tag=base + o, end=L(r, o + 6), flags=r[o + 10], ver=r[o + 11], type=r[o + 12],
                     pri=struct.unpack('b', r[o + 13:o + 14])[0], name=cstr(r, L(r, o + 14), base),
                     id=(cstr(r, L(r, o + 18), base) or '').strip(), init=L(r, o + 22))
            out.append(t)
    return out


def flagstr(f):
    s = [n for b, n in ((0x80, 'AUTOINIT'), (0x04, 'AFTERDOS'), (0x02, 'SINGLETASK'), (0x01, 'COLDSTART')) if f & b]
    if f & 0x78: s.append('$%02X' % (f & 0x78))
    return '|'.join(s) or '0'


def spans(r):
    """per module name: (tag, next tag or end of image): the module's bytes in the image, RomTag to the next RomTag.
    The first module also gets the bytes from $F80000 up to its tag (exec's header and cold start lie there)."""
    tags = romtags(r)
    out = {}
    for i, t in enumerate(tags):
        lo = t['tag'] if i else BASE
        hi = tags[i + 1]['tag'] if i + 1 < len(tags) else BASE + len(r)
        out[t['name']] = (lo, hi, t)
    return out


def autoinit(r, t):
    """for an RTF_AUTOINIT module: (dSize, vectors address, data table, init routine) and the vector addresses"""
    if not t['flags'] & 0x80: return None
    a = t['init'] - BASE
    size, vec, data, init = L(r, a), L(r, a + 4), L(r, a + 8), L(r, a + 12)
    v = vec - BASE
    vecs = []
    if W(r, v) == 0xFFFF:                   # short (word offset) form
        v += 2
        while W(r, v) != 0xFFFF:
            off = struct.unpack('>h', r[v:v + 2])[0]
            vecs.append(vec + off); v += 2
    else:
        while L(r, v) != 0xFFFFFFFF:
            vecs.append(L(r, v)); v += 4
    return dict(size=size, vec=vec, data=data, init=init, vecs=vecs)


def masked(r):
    """the image as words with each longword that addresses the image ($00F80000-$00FFFFFF, at any even offset) made
    $00F8 0000: equal masked words mean equal bytes up to where the module and its references lie"""
    w = list(struct.unpack('>%dH' % (len(r) // 2), r))
    out = list(w)
    for i in range(len(w) - 1):
        if 0x00F8 <= w[i] <= 0x00FF:
            out[i] = 0x00F8; out[i + 1] = 0
    return out


def fwd(ma, mb, a, b):
    """words equal (masked) from byte offsets a, b on"""
    i, a, b = 0, a // 2, b // 2
    while a + i < len(ma) and b + i < len(mb) and ma[a + i] == mb[b + i]: i += 1
    return 2 * i


def bwd(ma, mb, a, b):
    i, a, b = 0, a // 2, b // 2
    while a - i - 1 >= 0 and b - i - 1 >= 0 and ma[a - i - 1] == mb[b - i - 1]: i += 1
    return 2 * i
