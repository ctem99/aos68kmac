#!/usr/bin/env python3
"""imgcmp.py: two boot disk images compared byte for byte, apart from the dates of their HFS volumes.

usage: python3 -I tests/imgcmp.py A.hda B.hda [-q]

The dates are the only bytes that change from one build of the same parts to the next: hfswrite.py gives the
volume and every file the time of the run (hfswrite.py volume, mac_now). Each image's Apple partition map (block 1
on: Inside Macintosh: Devices, "Partition Map Entry": pmSig 'PM', pmMapBlkCnt +4, pmPyPartStart +8, pmPartBlkCnt +12,
pmPartName +16, pmParType +48) gives its Apple_HFS partitions; in each, read through the volume's own structures
(Inside Macintosh: Files, "Data Organization on Volumes"):
  - the master directory block at byte 1024 (drSigWord 'BD'): drCrDate +2, drLsMod +6, drVolBkUp +64; the
    alternate one in the partition's second-to-last block, the same fields;
  - the catalog file (drAlBlkSiz +20, drAlBlSt +28, its extents drCTExtRec +150, three of start and count): the
    header node's bthFNode (first leaf, header record +10) and bthNodeSize (+18); each leaf node (ndType -1 at +8,
    ndNRecs +10, record offsets from the node's end, ndFLink +0 to the next) and in it, after the key (keyLength
    byte, rounded to even), directory records (cdrType 1): dirCrDat +10, dirMdDat +14, dirBkDat +18; file records
    (cdrType 2): filCrDat +44, filMdDat +48, filBkDat +52.
These 4-byte fields are skipped (their offsets are listed, unless -q), every other byte of both images compared.
The two images must have the same size, the same partition map and the dates at the same offsets.
Exit status 0: equal apart from the dates; 1: a difference (the first offsets, with the partition and block they
lie in)."""
import os, struct, sys

B = 512
CHUNK = 1 << 20


def partitions(f):
    """[(name, type, first block, blocks)] of the Apple partition map, [] without one"""
    f.seek(B)
    first = f.read(B)
    if first[:2] != b'PM': return []
    n = struct.unpack_from('>I', first, 4)[0]
    f.seek(B)
    pm = f.read(n * B)
    out = []
    for i in range(n):
        e = pm[i * B:(i + 1) * B]
        if e[:2] != b'PM': break
        out.append((e[16:48].split(b'\0')[0].decode('mac_roman'), e[48:80].split(b'\0')[0].decode('mac_roman'),
                    struct.unpack_from('>I', e, 8)[0], struct.unpack_from('>I', e, 12)[0]))
    return out


def hfs_dates(f, start, blocks, pname):
    """[(absolute byte offset, field name)] of the date fields of the HFS volume at block start"""
    base = start * B
    f.seek(base + 1024)
    mdb = f.read(B)
    if mdb[:2] != b'BD': return []
    out = []
    for blk, what in ((2, 'MDB'), (blocks - 2, 'alternate MDB')):
        f.seek(base + blk * B)
        if f.read(2) != b'BD': continue
        for off, field in ((2, 'drCrDate'), (6, 'drLsMod'), (64, 'drVolBkUp')):
            out.append((base + blk * B + off, '%s %s %s' % (pname, what, field)))
    absz = struct.unpack_from('>I', mdb, 20)[0]
    alst = struct.unpack_from('>H', mdb, 28)[0]
    ext = [struct.unpack_from('>HH', mdb, 150 + 4 * i) for i in range(3)]

    def cat(off, n):
        """n bytes at byte off of the catalog file, with their absolute offset"""
        for st, cnt in ext:
            if off < cnt * absz:
                p = base + alst * B + st * absz + off
                f.seek(p)
                return p, f.read(n)
            off -= cnt * absz
        raise SystemExit('imgcmp: %s: catalog byte %d outside its extents' % (pname, off))

    _, head = cat(0, B)
    nsz = struct.unpack_from('>H', head, 14 + 18)[0]
    node = struct.unpack_from('>I', head, 14 + 10)[0]
    seen = set()
    while node and node not in seen:
        seen.add(node)
        p, nd = cat(node * nsz, nsz)
        if struct.unpack_from('b', nd, 8)[0] != -1: break
        for i in range(struct.unpack_from('>H', nd, 10)[0]):
            r = struct.unpack_from('>H', nd, nsz - 2 - 2 * i)[0]
            d = r + 1 + nd[r]
            d += d & 1
            name = nd[r + 7:r + 7 + nd[r + 6]].decode('mac_roman', 'replace')
            if nd[d] == 1:
                fields = ((10, 'dirCrDat'), (14, 'dirMdDat'), (18, 'dirBkDat'))
            elif nd[d] == 2:
                fields = ((44, 'filCrDat'), (48, 'filMdDat'), (52, 'filBkDat'))
            else:
                continue
            for off, field in fields:
                out.append((p + d + off, '%s "%s" %s' % (pname, name or '(root)', field)))
        node = struct.unpack_from('>I', nd, 0)[0]
    return out


def dates(path):
    """(partition map, [(offset, field)]) of the image at path"""
    with open(path, 'rb') as f:
        parts = partitions(f)
        out = []
        for name, typ, start, blocks in parts:
            if typ == 'Apple_HFS': out += hfs_dates(f, start, blocks, 'partition "%s" (Apple_HFS, block %d)' % (name, start))
    return parts, sorted(out)


def where(parts, off):
    blk = off // B
    for name, typ, start, blocks in parts:
        if start <= blk < start + blocks: return 'block %d, partition "%s" (%s) +%d' % (blk, name, typ, off - start * B)
    return 'block %d (partition map or outside the partitions)' % blk


def compare(a, b, quiet=False):
    """the report lines and whether the images are equal apart from the HFS dates"""
    lines = []
    sa, sb = os.path.getsize(a), os.path.getsize(b)
    pa, da = dates(a)
    pb, db = dates(b)
    if sa != sb: return ['sizes differ: %d and %d bytes' % (sa, sb)], False
    if pa != pb: return ['partition maps differ: %s / %s' % (pa, pb)], False
    if [o for o, _ in da] != [o for o, _ in db]:
        return ['the HFS dates lie at different offsets (%d and %d fields)' % (len(da), len(db))], False
    skip = {}
    for o, field in da:
        skip[o] = field
    if not quiet:
        lines.append('skipped: %d HFS date fields of 4 bytes:' % len(da))
        lines += ['  %#010x  %s' % (o, field) for o, field in da]
    diff, pos = [], 0
    with open(a, 'rb') as fa, open(b, 'rb') as fb:
        while True:
            x, y = fa.read(CHUNK), fb.read(CHUNK)
            if not x: break
            if x != y:
                for i in range(len(x)):
                    if x[i] != y[i]:
                        o = pos + i
                        if not any(o - k in skip for k in range(4)): diff.append(o)
                        if len(diff) >= 1000: break
            if len(diff) >= 1000: break
            pos += len(x)
    if diff:
        lines.append('DIFFERENT: %s%d bytes differ apart from the HFS dates; first at:' % ('at least ' if len(diff) >= 1000 else '', len(diff)))
        lines += ['  %#010x %s' % (o, where(pa, o)) for o in diff[:10]]
        return lines, False
    lines.append('equal apart from the HFS dates: %s and %s (%d bytes, %d date fields)' % (a, b, sa, len(da)))
    return lines, True


def main():
    args = [x for x in sys.argv[1:] if x != '-q']
    if len(args) != 2: sys.exit(__doc__)
    for p in args:
        if not os.path.isfile(p): sys.exit('imgcmp: not found: %s' % p)
    lines, ok = compare(args[0], args[1], '-q' in sys.argv)
    print('\n'.join(lines))
    sys.exit(0 if ok else 1)


if __name__ == '__main__':
    main()
