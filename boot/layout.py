"""layout.py: the partitions of a hard drive made on the host: their sizes by the rules of the installer (amiga/installer.c, docs/install.md
"Installer", Partitions and Sizes) and the drive's image from the Mac part and the partitions' volumes. wrapper.py and mkdisk.py build with it, the
window aos68kmac shows and sets sizes with it.

The first partition starts at the first whole MB after the Mac part, each is a whole number of MB, anywhere on the drive and none larger than
4 GB (the FFS in Kickstart has 32-bit byte offsets; ../boot/partunit.h). MB: 1,048,576 bytes, 2048 blocks."""
import os, struct, sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import mkimage
from hosttool import Refused

B, MB = 512, 2048                                  # bytes of a block, blocks of a MB
EMPTY_MB = 2                                       # the smallest empty partition (installer.c EMPTY_MB)
PART_MB = 4095                                     # the largest partition: 4 GB, 1 MB less (installer.c PART_MB)
LEAST_DRIVE, MOST_DRIVE = 32, 65536                # MB of a drive: the installer takes none below 32
WORK, MAC = 'Work', 'Macintosh'
CHUNK = 1 << 20
MAC_FIRST = 1                                      # MB before the volumes of a drive with Mac volumes only (installer.c head_blocks)
MAPPED = 63                                        # the most entries of a drive's partition map (installer.c room_for_one)


class Part:
    """one partition: the name of its volume, its title in the partition map, the blocks its files take (None: Work or Mac, empty), its size in MB.
    mac: a Mac volume; cd: the blocks that the proposal doubles, its volume's on an install CD with the additions (None: blocks); full: a volume to which nothing
    is added, of its smallest size"""

    def __init__(self, name, title, blocks=None, mb=0, mac=False, cd=None, full=False):
        self.name, self.title, self.blocks, self.mb, self.mac, self.cd, self.full = name, title, blocks, mb, mac, cd, full

    @property
    def files(self):
        """MB of its files (installer.c need_mb)"""
        return 0 if self.blocks is None else -(-self.blocks // MB)

    @property
    def least(self):
        """the smallest size: 1 % for the bitmap and the extension blocks, 2 MB for what is replaced until it is deleted (installer.c smallest_mb)"""
        return EMPTY_MB if self.blocks is None else self.files if self.full else self.files + self.files // 100 + 2

    @property
    def default(self):
        """twice the files plus 100 MB, in 10 MB steps (installer.c default_mb)"""
        if self.full: return self.least
        return EMPTY_MB if self.blocks is None else max(self.least, min(PART_MB, (2 * -(-(self.cd or self.blocks) // MB) + 100 + 9) // 10 * 10))


def room(drive, first):
    """MB of a drive of that size for partitions, the first of which starts at MB first (installer.c room_mb)"""
    return max(0, drive - first)


def left(parts, drive, first):
    """MB that are unused, below 0 when the partitions take too much"""
    return room(drive, first) - sum(p.mb for p in parts)


def propose(parts, drive, first):
    """the sizes at the start (installer.c auto_sizes): the default ones for the Workbench partitions and the rest in equal parts for Work,
    none above PART_MB; where that is too much, the smallest ones and a part of the rest, as large as what each lacks"""
    have, want, least = room(drive, first), sum(p.default for p in parts), sum(p.least for p in parts)
    works = sum(p.blocks is None for p in parts)
    rest = max(0, have - want)
    for p in parts:
        if p.blocks is None:
            p.mb = min(PART_MB, p.least + rest // works)
            rest -= rest // works
            works -= 1
        elif want <= have: p.mb = p.default
        elif least >= have: p.mb = p.least
        else: p.mb = p.least + (p.default - p.least) * (have - least) // (want - least)


def fit(parts, drive, first, last=None):
    """Fit Sizes (installer.c fit_sizes): too small ones get the smallest size, too large ones PART_MB; what is too much is taken from Work, then from the others, from last,
    whose size was set last, at the end"""
    for p in parts: p.mb = max(min(p.mb, PART_MB), p.least)
    over = -left(parts, drive, first)
    order = [p for p in reversed(parts) if p.blocks is None and p is not last] + [p for p in reversed(parts) if p.blocks is not None and p is not last]
    for p in order + ([last] if last else []):
        if over <= 0: break
        take = min(over, p.mb - p.least)
        p.mb -= take
        over -= take


def whole(parts, drive, first):
    """Use Entire Drive (installer.c whole_disk): the room in equal parts, none below its smallest size, none above PART_MB"""
    have, todo = min(room(drive, first), PART_MB * len(parts)), list(parts)
    while True:
        big = next((p for p in todo if p.least > have // len(todo)), None)
        if not big: break
        big.mb = big.least
        have = max(0, have - big.mb)
        todo.remove(big)
        if not todo: return
    for i, p in enumerate(todo):
        p.mb = -(-have // (len(todo) - i))
        have -= p.mb


def size_wrong(p):
    """what is wrong with the size of the partition p by itself, or None"""
    return 'at least %d MB' % p.least if p.mb < p.least else 'at most %d MB' % PART_MB if p.mb > PART_MB else None


def wrong(parts, drive, first):
    """[what is wrong with the size of each partition, or None], as the installer says it; the last one has what is wrong with all"""
    out = [size_wrong(p) for p in parts]
    over = -left(parts, drive, first)
    if over > 0 and parts:
        out[-1] = out[-1] or ('%d MB too much' % over if sum(p.least for p in parts) <= room(drive, first) else 'no room for it')
    return out


def check(parts, drive, first):
    """refuses sizes that cannot be built"""
    if not LEAST_DRIVE <= drive <= MOST_DRIVE: raise Refused('Not accepted: hard drive of %d MB (%d to %d MB are taken)' % (drive, LEAST_DRIVE, MOST_DRIVE))
    for p, why in zip(parts, wrong(parts, drive, first)):
        if why: raise Refused('Not accepted: %s, %d MB (%s; hard drive of %d MB, %d MB of them the Macintosh part)' % (p.name, p.mb, why, drive, first))


def names(parts):
    """a second volume of a name gets _2 and so on (installer.c give_name)"""
    seen = set()
    for p in parts:
        base, n = p.name[:27], 1
        while p.name.lower() in seen: n += 1; p.name = '%s_%d' % (base, n)
        seen.add(p.name.lower())


# ---- the image
def copy_sparse(src, f):
    """the file src to the open file f at its position; chunks of zeros are passed over, which leaves holes in a new file"""
    with open(src, 'rb') as s:
        while True:
            d = s.read(CHUNK)
            if not d: break
            if d.count(0) == len(d): f.seek(len(d), 1)
            else: f.write(d)


def write_drive(out, mac, first, parts, volumes, drive, blocks=None):
    """the drive of so many MB at out: mac, the Mac part (mkimage.disk_parts), its map grown by an entry for each of parts, AOS31_FFS or
    Apple_HFS (installer.c partition), then the volume images. A size may be more than the partitions take; the rest of the drive is unused. blocks: those
    of the hard drive that the image is to be written to, whose map gets them; the image then ends with the last partition. A drive with Mac volumes
    only has the maps and the Mac disk driver of the Mac part, without the entries of its boot volume and payload"""
    img, size = mac[:mkimage.HFS_START * B], len(mac)       # the maps and the driver; the Mac part's bytes
    n = struct.unpack_from('>I', img, B + 4)[0]
    entries = [bytes(img[(1 + i) * B:(2 + i) * B]) for i in range(n)]
    if parts and all(p.mac for p in parts):
        entries = [e for e in entries if e[48:80].split(b'\0')[0] not in (b'Apple_HFS', b'AOS31_Payload')]
        size = len(img)
    if len(entries) + len(parts) > MAPPED: raise Refused('Not written: %s (%d partitions)' % (out, len(parts)))
    struct.pack_into('>I', img, 4, blocks or drive * MB)     # sbBlkCount
    at = first
    for p in parts:
        title = p.title.encode('latin-1', 'replace')[:31]
        entries.append(mkimage.pm_entry(at * MB, p.mb * MB, title, b'Apple_HFS' if p.mac else b'AOS31_FFS', 0xB7 if p.mac else 0x33, 0))
        at += p.mb
    img[B:64 * B] = bytes(63 * B)
    for i, e in enumerate(entries):
        img[(1 + i) * B:(2 + i) * B] = e
        struct.pack_into('>I', img, (1 + i) * B + 4, len(entries))
    with open(out, 'wb') as f:
        f.truncate(size)
        f.write(img)
        if size > len(img): mac.write(f, first=len(img))
        at = first
        for p, v in zip(parts, volumes):               # None: a partition without a volume, its blocks zero
            f.seek(at * MB * B)
            if v: copy_sparse(v, f)
            at += p.mb
        f.truncate((at if blocks else drive) * MB * B)


def mac_volume(out, name, mb, date=None):
    """out = an empty HFS volume of mb MB (hfswrite.py), as the installer formats a Mac partition (amiga/machfs.c)"""
    import hfswrite
    with open(out, 'wb') as f:
        for at, d in hfswrite.pieces(mb * MB, name.encode('mac_roman'), date=date): f.seek(at * B); f.write(d)
        f.truncate(mb * MB * B)
