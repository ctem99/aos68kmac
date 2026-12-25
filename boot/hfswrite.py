"""hfswrite.py: a new HFS volume with files in its root folder, written in Python (mkimage.py hfs_volume, in
place of hfsutils' hformat, hcopy and hattrib).

The volume is laid out as libhfs of hfsutils 3.2.6 formats one (macfs/libhfs/hfs.c hfs_format: allocation
block size, volume bitmap at block 3, first allocation block, clump sizes; file.c f_alloc: each B-tree
file one clump) and as hcopy fills it: the extents and catalog B-tree files first, then the files in the
order given, each in one extent right after the previous one. Structures and constants: the macOS SDK's
hfs/hfs_format.h (HFSMasterDirectoryBlock, BTNodeDescriptor, BTHeaderRec, HFSCatalogKey, HFSCatalogFolder,
HFSCatalogThread, HFSCatalogFile, kHFSVolumeUnmountedMask). Catalog keys as libhfs makes them (record.c
r_makecatkey: key length padded so that the key with its length byte is even), ordered by parent ID, then
by name in the Mac OS order (data.c hfs_charorder, d_relstring). Index records hold keys of the maximum
length (37, the catalog's bthKeyLen) and the child's node number. B-tree nodes are 512 bytes.
Unlike stock hfsutils 3.2.6: filStBlk stays 0 (macOS fsck_hfs: "Reserved fields in the catalog record
have incorrect data"), the volume's last allocation block is not given out (fsck_hfs rejects an extent
ending there) and the alternate master directory block equals the primary one (docs/cd-hfs.md, the libhfs
fixes). Stdlib only."""
import struct, time

B = 512                     # sector and B-tree node size
MAC_EPOCH = 2082844800      # seconds from 1904-01-01 to 1970-01-01 (libhfs data.c TIMEDIFF)

# Mac OS name order (libhfs data.c hfs_charorder): case-insensitive, diacritics after the plain letter
ORDER = bytes((
    0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f,
    0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1a, 0x1b, 0x1c, 0x1d, 0x1e, 0x1f,
    0x20, 0x22, 0x23, 0x28, 0x29, 0x2a, 0x2b, 0x2c, 0x2f, 0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36,
    0x37, 0x38, 0x39, 0x3a, 0x3b, 0x3c, 0x3d, 0x3e, 0x3f, 0x40, 0x41, 0x42, 0x43, 0x44, 0x45, 0x46,
    0x47, 0x48, 0x58, 0x5a, 0x5e, 0x60, 0x67, 0x69, 0x6b, 0x6d, 0x73, 0x75, 0x77, 0x79, 0x7b, 0x7f,
    0x8d, 0x8f, 0x91, 0x93, 0x96, 0x98, 0x9f, 0xa1, 0xa3, 0xa5, 0xa8, 0xaa, 0xab, 0xac, 0xad, 0xae,
    0x54, 0x48, 0x58, 0x5a, 0x5e, 0x60, 0x67, 0x69, 0x6b, 0x6d, 0x73, 0x75, 0x77, 0x79, 0x7b, 0x7f,
    0x8d, 0x8f, 0x91, 0x93, 0x96, 0x98, 0x9f, 0xa1, 0xa3, 0xa5, 0xa8, 0xaf, 0xb0, 0xb1, 0xb2, 0xb3,
    0x4c, 0x50, 0x5c, 0x62, 0x7d, 0x81, 0x9a, 0x55, 0x4a, 0x56, 0x4c, 0x4e, 0x50, 0x5c, 0x62, 0x64,
    0x65, 0x66, 0x6f, 0x70, 0x71, 0x72, 0x7d, 0x89, 0x8a, 0x8b, 0x81, 0x83, 0x9c, 0x9d, 0x9e, 0x9a,
    0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0x95, 0xbb, 0xbc, 0xbd, 0xbe, 0xbf, 0xc0, 0x52, 0x85,
    0xc1, 0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9, 0xca, 0xcb, 0x57, 0x8c, 0xcc, 0x52, 0x85,
    0xcd, 0xce, 0xcf, 0xd0, 0xd1, 0xd2, 0xd3, 0x26, 0x27, 0xd4, 0x20, 0x4a, 0x4e, 0x83, 0x87, 0x87,
    0xd5, 0xd6, 0x24, 0x25, 0x2d, 0x2e, 0xd7, 0xd8, 0xa7, 0xd9, 0xda, 0xdb, 0xdc, 0xdd, 0xde, 0xdf,
    0xe0, 0xe1, 0xe2, 0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea, 0xeb, 0xec, 0xed, 0xee, 0xef,
    0xf0, 0xf1, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8, 0xf9, 0xfa, 0xfb, 0xfc, 0xfd, 0xfe, 0xff))

INVISIBLE = 0x4000          # Finder flag fdFlags kIsInvisible (hattrib +i)
ROOT_PARENT, ROOT = 1, 2    # kHFSRootParentID, kHFSRootFolderID
FIRST_CNID = 16             # kHFSFirstUserCatalogNodeID
CAT_KEYLEN, EXT_KEYLEN = 0x25, 0x07     # bthKeyLen of the catalog and extents trees (hfs_format)
RUN = 0x10000               # Volume.write: the bytes looked at for zeros at a time


class Volume:
    """the bytes of a volume, or of an image that holds one, as what is in it besides zeros: size bytes, parts [(byte, data)], none over
    another. A slice is read as from bytes, the zeros included"""
    def __init__(self, size, parts=()):
        self.size, self.parts = size, list(parts)

    def __len__(self): return self.size

    def __getitem__(self, k):
        first, end, step = k.indices(self.size)
        assert step == 1, 'whole slices only'
        out = bytearray(max(0, end - first))
        for at, d in self.parts:
            a, b = max(at, first), min(at + len(d), end)
            if a < b: out[a - first:b - first] = memoryview(d)[a - at:b - at]
        return out

    def put(self, at, data):
        """data at byte at, in place of the part that is there"""
        self.parts = [p for p in self.parts if p[0] != at] + [(at, data)]

    def write(self, f, at=0, first=0):
        """the volume from byte first on into the open file f, its start at byte at; f has its size already and reads as zeros there: zeros are not
        written, which leaves holes where the host's file system has them"""
        for p, d in sorted(self.parts, key=lambda p: p[0]):
            assert p >= first or p + len(d) <= first, 'a part begins before the first byte'
            if p < first: continue
            for i in range(0, len(d), RUN):
                n = min(RUN, len(d) - i)
                if d.count(0, i, i + n) < n: f.seek(at + p + i); f.write(memoryview(d)[i:i + n])


class File:
    """a file of the root folder: name (Mac Roman, 1-31 characters, no colon), data fork, Finder type and
    creator (4 bytes each; hcopy -r gives '????' and 'UNIX'), Finder flags (INVISIBLE)"""
    def __init__(self, name, data, type=b'????', creator=b'UNIX', flags=0):
        self.name, self.data, self.type, self.creator, self.flags = name, bytes(data), type, creator, flags


def mac_now():
    """the current local time in Mac OS seconds (libhfs data.c d_mtime(time(0)))"""
    t = int(time.time())
    return (t + time.localtime(t).tm_gmtoff + MAC_EPOCH) & 0xFFFFFFFF


def cat_key(parent, name):
    """packed catalog key (record.c r_makecatkey, r_packcatkey): key length, reserved, parent ID, name"""
    n = len(name)
    kl = 5 + (n + 1) + ((n + 1) & 1)
    k = bytearray(1 + kl)
    k[0] = kl
    struct.pack_into('>I', k, 2, parent)
    k[6] = n
    k[7:7 + n] = name
    return bytes(k)


def sort_key(parent, name):
    return parent, bytes(ORDER[c] for c in name)


def btree(records, clump, keylen, ab=1):
    """a B-tree file of whole clumps of clump nodes, at most the whole allocation blocks of ab nodes that
    the header node's map record covers (2048 nodes; no map nodes): header node 0, the leaf nodes from node 1 with the
    sorted records (key, data) packed in order, then the index levels up to the root; returns its bytes"""
    def node(kind, height, recs):
        nd = bytearray(B)
        struct.pack_into('>bBH', nd, 8, kind, height, len(recs))
        off = 14
        for i, r in enumerate(recs):
            struct.pack_into('>H', nd, B - 2 - 2 * i, off)
            nd[off:off + len(r)] = r
            off += len(r)
        struct.pack_into('>H', nd, B - 2 - 2 * len(recs), off)
        assert off <= B - 2 - 2 * len(recs), 'B-tree node overflow'
        return nd

    def pack(recs):
        """records into nodes in order, each node as full as it goes: [[record, ...], ...]"""
        out, cur, used = [], [], 14 + 2
        for r in recs:
            if cur and used + len(r) + 2 > B:
                out.append(cur)
                cur, used = [], 14 + 2
            cur.append(r)
            used += len(r) + 2
        if cur: out.append(cur)
        return out

    nodes = [None]                          # node 0: the header node
    first = last = root = depth = 0
    if records:
        level = []                          # (first key, node number) of the level below
        leaves = pack([k + (b'\0' if len(k) & 1 else b'') + d for k, d in records])
        at = 0
        for recs in leaves:
            level.append((records[at][0], len(nodes)))
            nodes.append(node(-1, 1, recs))
            at += len(recs)
        first, last = 1, len(nodes) - 1
        for n in range(first, last + 1):    # fLink, bLink of the leaf chain
            struct.pack_into('>II', nodes[n], 0, n + 1 if n < last else 0, n - 1 if n > first else 0)
        height = 1
        while len(level) > 1:
            height += 1
            idx = []
            for k, n in level:
                ik = bytearray(1 + keylen)
                ik[1:len(k)] = k[1:]
                ik[0] = keylen
                idx.append((bytes(ik), n))
            groups = pack([k + struct.pack('>I', n) for k, n in idx])
            nxt, at = [], 0
            lo = len(nodes)
            for recs in groups:
                nxt.append((level[at][0], len(nodes)))
                nodes.append(node(0, height, recs))
                at += len(recs)
            for n in range(lo, len(nodes)):
                struct.pack_into('>II', nodes[n], 0, n + 1 if n < len(nodes) - 1 else 0, n - 1 if n > lo else 0)
            level = nxt
        root, depth = level[0][1], height
    used = len(nodes)
    total = min((used + clump - 1) // clump * clump, 2048 // ab * ab)
    assert used <= total, 'B-tree file: %d nodes, more than its header node maps' % used
    hdr = bytearray(B)
    struct.pack_into('>bBH', hdr, 8, 1, 0, 3)                     # header node: 3 records
    struct.pack_into('>HIIIIHHII', hdr, 14, depth, root, len(records), first, last, B, keylen, total,
                     total - used)
    for i, off in enumerate((14, 0x78, 0xF8, 0x1F8)):            # header, user data (128), map (256)
        struct.pack_into('>H', hdr, B - 2 - 2 * i, off)
    for n in range(used): hdr[0xF8 + (n >> 3)] |= 0x80 >> (n & 7)
    nodes[0] = hdr
    return b''.join(nodes) + bytes((total - used) * B)


def volume(blocks, name, files, date=None):
    """an HFS volume of blocks 512-byte sectors named name (Mac Roman, 1-27 characters) with files (File)
    in its root folder, each in one extent; boot blocks (sectors 0-1) zero: a Volume. date: creation and
    modification date of the volume and every file (Mac OS seconds; default the current local time)"""
    return Volume(blocks * B, [(at * B, data) for at, data in pieces(blocks, name, files, date)])


def pieces(blocks, name, files=(), date=None):
    """what volume() holds besides zeros: [(sector, bytes)], for a volume too large for memory"""
    assert 1 <= len(name) <= 27 and b':' not in name, 'HFS volume name'
    date = mac_now() if date is None else date
    lpa = 1 + ((blocks - 6) >> 16)                          # sectors per allocation block
    absz = lpa * B
    vbmsz = (blocks // lpa + 0xFFF) >> 12                   # volume bitmap sectors
    vbmst, alblst = 3, 3 + vbmsz
    nmal = (blocks - 2 - alblst) // lpa
    clump = nmal // 128 * absz                              # drXTClpSiz = drCTClpSiz (f_alloc: a clump at a time)
    assert clump, 'volume too small'
    ext = btree([], clump // B, EXT_KEYLEN, lpa)            # the extents tree: empty
    tree_ab = len(ext) // absz
    out = []

    def put(ab, data): out.append((alblst + ab * lpa, data))                # data at allocation block ab

    for f in files:
        assert 1 <= len(f.name) <= 31 and b':' not in f.name, 'HFS file name %r' % f.name
        assert len(f.type) == 4 and len(f.creator) == 4
    keys = [sort_key(ROOT, f.name) for f in files]
    assert len(set(keys)) == len(keys), 'two files of the same name'

    def catalog(starts):
        """the catalog B-tree with the files' data forks at starts (allocation blocks)"""
        recs = []
        for i, f in enumerate(files):
            cnt = (len(f.data) + absz - 1) // absz
            d = bytearray(102)                              # HFSCatalogFile
            struct.pack_into('>bBBx4s4sH', d, 0, 2, 0, 0, f.type, f.creator, f.flags)
            struct.pack_into('>IHII', d, 20, FIRST_CNID + i, 0, len(f.data), cnt * absz)
            struct.pack_into('>III', d, 44, date, date, 0)
            struct.pack_into('>HH', d, 74, starts[i] if cnt else 0, cnt)
            recs.append((keys[i], cat_key(ROOT, f.name), bytes(d)))
        d = bytearray(70)                                   # HFSCatalogFolder: the root folder
        struct.pack_into('>bBHHIIII', d, 0, 1, 0, 0, len(files), ROOT, date, date, 0)
        recs.append((sort_key(ROOT_PARENT, name), cat_key(ROOT_PARENT, name), bytes(d)))
        d = bytearray(46)                                   # HFSCatalogThread of the root folder
        struct.pack_into('>bB8xIB', d, 0, 3, 0, ROOT_PARENT, len(name))
        d[15:15 + len(name)] = name
        recs.append((sort_key(ROOT, b''), cat_key(ROOT, b''), bytes(d)))
        recs.sort(key=lambda r: r[0])
        return btree([(k, d) for _, k, d in recs], clump // B, CAT_KEYLEN, lpa)

    # allocation: extents tree, catalog tree (as many clumps as its records need; the node count does
    # not depend on where the files lie), then the files in order; the last block stays free
    cat_ab = len(catalog([0] * len(files))) // absz
    nxt, starts = tree_ab + cat_ab, []
    for f in files:
        starts.append(nxt)
        nxt += (len(f.data) + absz - 1) // absz
    assert nxt <= nmal - 1, 'volume full: %d allocation blocks needed, %d there' % (nxt, nmal - 1)
    cat = catalog(starts)
    put(0, ext)
    put(tree_ab, cat)
    for f, st in zip(files, starts): put(st, f.data)

    bm = bytearray(vbmsz * B)                               # volume bitmap: blocks 0 .. nxt-1 in use
    for a in range(nxt): bm[a >> 3] |= 0x80 >> (a & 7)
    out.append((vbmst, bm))

    m = bytearray(B)                                        # HFSMasterDirectoryBlock
    struct.pack_into('>2sIIHHHHHIIHIH', m, 0, b'BD', date, date, 0x0100, len(files), vbmst, nxt, nmal,
                     absz, 4 * absz, alblst, FIRST_CNID + len(files), nmal - nxt)
    m[36] = len(name)
    m[37:37 + len(name)] = name
    struct.pack_into('>IHIIIHII', m, 64, 0, 0, 0, clump, clump, 0, len(files), 0)
    struct.pack_into('>I6H', m, 130, len(ext), 0, tree_ab, 0, 0, 0, 0)
    struct.pack_into('>I6H', m, 146, len(cat), tree_ab, cat_ab, 0, 0, 0, 0)
    return out + [(2, m), (blocks - 2, m)]                  # the alternate MDB in the last sector but one
