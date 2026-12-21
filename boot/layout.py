"""layout.py: the partitions of a hard drive made on the host: their sizes by the rules of the installer (amiga/installer.c, docs/install.md
"Installer", Partitions and Sizes) and the drive's image from the Mac part and the partitions' volumes. aosmac.py builds with it, the window
aosmac68k shows and sets sizes with it.

The first partition starts at the first whole MB after the Mac part, each is a whole number of MB, all lie below 4 GB (FFS of Kickstart 3.1
has 32-bit byte offsets). MB: 1,048,576 bytes, 2048 blocks."""
import os, struct, sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import mkimage
from hosttool import Refused

B, MB = 512, 2048                                  # bytes of a block, blocks of a MB
EMPTY_MB = 2                                       # the smallest empty partition (installer.c EMPTY_MB)
LIMIT_MB = 4095                                    # the end of the last partition (installer.c room_mb)
LEAST_DRIVE, MOST_DRIVE = 32, 65536                # MB of a drive: the installer takes none below 32
WORK = 'Work'
CHUNK = 1 << 20


class Part:
    """one partition: the name of its volume, its title in the partition map, the blocks its files take (None: Work, empty), its size in MB"""

    def __init__(self, name, title, blocks=None, mb=0):
        self.name, self.title, self.blocks, self.mb = name, title, blocks, mb

    @property
    def files(self):
        """MB of its files (installer.c need_mb)"""
        return 0 if self.blocks is None else -(-self.blocks // MB)

    @property
    def least(self):
        """the smallest size: 1 % for the bitmap and the extension blocks, 2 MB for what is replaced until it is deleted (installer.c smallest_mb)"""
        return EMPTY_MB if self.blocks is None else self.files + self.files // 100 + 2

    @property
    def default(self):
        """twice the files plus 100 MB, in 10 MB steps (installer.c default_mb)"""
        return EMPTY_MB if self.blocks is None else (2 * self.files + 100 + 9) // 10 * 10


def room(drive, first):
    """MB of a drive of that size for partitions, the first of which starts at MB first (installer.c room_mb)"""
    return max(0, min(drive, LIMIT_MB) - first)


def left(parts, drive, first):
    """MB that are unused, below 0 when the partitions take too much"""
    return room(drive, first) - sum(p.mb for p in parts)


def propose(parts, drive, first):
    """the sizes at the start (installer.c auto_sizes): the default ones for the Workbench partitions and the rest in equal parts for Work;
    where that is too much, the smallest ones and a part of the rest, as large as what each lacks"""
    have, want, least = room(drive, first), sum(p.default for p in parts), sum(p.least for p in parts)
    works = sum(p.blocks is None for p in parts)
    rest = max(0, have - want)
    for p in parts:
        if p.blocks is None:
            p.mb = p.least + rest // works
            rest -= rest // works
            works -= 1
        elif want <= have: p.mb = p.default
        elif least >= have: p.mb = p.least
        else: p.mb = p.least + (p.default - p.least) * (have - least) // (want - least)


def fit(parts, drive, first, last=None):
    """Fit Sizes (installer.c fit_sizes): too small ones get the smallest size; what is too much is taken from Work, then from the others, from last,
    whose size was set last, at the end"""
    for p in parts: p.mb = max(p.mb, p.least)
    over = -left(parts, drive, first)
    order = [p for p in reversed(parts) if p.blocks is None and p is not last] + [p for p in reversed(parts) if p.blocks is not None and p is not last]
    for p in order + ([last] if last else []):
        if over <= 0: break
        take = min(over, p.mb - p.least)
        p.mb -= take
        over -= take


def wrong(parts, drive, first):
    """[what is wrong with the size of each partition, or None], as the installer says it; the last one has what is wrong with all"""
    out = ['at least %d MB' % p.least if p.mb < p.least else None for p in parts]
    over = -left(parts, drive, first)
    if over > 0 and parts:
        out[-1] = out[-1] or ('%d MB too much' % over if sum(p.least for p in parts) <= room(drive, first) else 'no room for it')
    return out


def check(parts, drive, first):
    """refuses sizes that cannot be built"""
    if not LEAST_DRIVE <= drive <= MOST_DRIVE: raise Refused('Not accepted: hard drive of %d MB (%d to %d MB are taken)' % (drive, LEAST_DRIVE, MOST_DRIVE))
    for p, why in zip(parts, wrong(parts, drive, first)):
        if why: raise Refused('Not accepted: %s, %d MB (%s; hard drive of %d MB, %d MB of them the Mac part)' % (p.name, p.mb, why, drive, first))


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


def write_drive(out, mac, first, parts, volumes, drive):
    """the drive of so many MB at out: mac, the Mac part (mkimage.build_image without a partition), its map grown by an AOS31_FFS entry for each of parts (installer.c
    partition), then the volume images. A size may be more than the partitions take; the rest of the drive is unused"""
    img = bytearray(mac)
    n = struct.unpack_from('>I', img, B + 4)[0]
    if n + len(parts) > 62: raise Refused('Not written: %s (%d partitions)' % (out, len(parts)))
    struct.pack_into('>I', img, 4, drive * MB)     # sbBlkCount
    at = first
    for i, p in enumerate(parts):
        e = (1 + n + i) * B
        title = p.title.encode('mac_roman', 'replace')[:31]
        img[e:e + B] = mkimage.pm_entry(at * MB, p.mb * MB, title, b'AOS31_FFS', 0x33, 0)
        at += p.mb
    for i in range(n + len(parts)): struct.pack_into('>I', img, (1 + i) * B + 4, n + len(parts))
    with open(out, 'wb') as f:
        f.write(img)
        at = first
        for p, v in zip(parts, volumes):
            f.seek(at * MB * B)
            copy_sparse(v, f)
            at += p.mb
        f.truncate(drive * MB * B)
