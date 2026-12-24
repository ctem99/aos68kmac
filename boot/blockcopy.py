#!/usr/bin/env python3
"""blockcopy.py: a disk copied block by block, read back and compared: from an image file (compressed ones too: ../aos68kmac/formats.py), a disk attached
to this computer or an image that is mounted, to an attached disk, a mounted image or, from a disk, a new image file. The window
../aos68kmac/aos68kmac.py runs it (../aos68kmac/README.md "Copy"); mkdisk.py calls copy() for an installation on a disk.

usage: python3 -I blockcopy.py --list
       python3 -I blockcopy.py --from FILE --to DISK --identifier TEXT
       python3 -I blockcopy.py --from DISK --to DISK --identifier TEXT
       python3 -I blockcopy.py --from DISK --to FILE [--replace]

  DISK          disk5 or /dev/disk5, a whole one; a file of such a name is given as ./disk5
  --identifier  the identifier of the disk that is written to (--list shows it): its brand and size, HITACHI_10GB. Nothing is written
                without it, letter for letter
  --entry, --from-entry  the numbers of the two disks in the I/O registry when they were chosen: a disk attached since is refused
  --replace     replaces FILE when it exists; without it that one is not changed
  --list        the disks that may be written to (hostdrives.py: never the system's, this program's, the source's), with their identifiers

A disk smaller than the source is refused before anything is written; on a larger one the rest stays as it is. An image of this project (a partition map
with AOS31 partitions) is fitted to a larger disk: its driver descriptor map gets the disk's size, and its last partition reaches to the end of the disk or
to 4 GB: an AmigaDOS volume is copied file by file into the larger one, an empty Mac volume formatted anew. A Mac volume with files stays as it is.
The volumes of both disks are unmounted first; macOS asks for an administrator when the user may not open a disk (hostdrives.by_dialog).
Right before the first block the disk is looked up again. SIGTERM ends the copy.
Exit status: 0: written, read back and equal; 1: refused, nothing written; 2: a usage error; 3: ended or failed after the first block: the disk is incomplete."""
import argparse, hashlib, os, re, shutil, struct, sys, tempfile, time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import hosttool                                    # and the path of formats.py
import formats, hostdrives, layout
from hosttool import Refused

B = 512
CHUNK = 1 << 20
MAP = 64 * B                                       # a drive's descriptor map and partition map
INCOMPLETE = 3                                     # the exit status when the disk is only partly written
# ---- what the tool says (the window reads PROGRESS and BEGUN from its output)
PROGRESS = 'Progress: %d %%'
BEGUN = 'Being written: %s'
TEXT = {
    'from': 'From: %s, %d bytes', 'to': 'To: %s', 'compare': 'Being compared: %s', 'fitted': 'Fitted to the hard drive: partition %s, %d MB', 'notfitted': 'Not fitted to the hard drive: partition %s, %d MB (%s)',
    'done': 'Written and compared: %s, %d blocks of %d bytes', 'rest': 'Unchanged: the last %d MB of %s', 'part': 'Not complete: %s (%s)',
    'ended': 'ended at block %d of %d', 'endedback': 'written, comparison ended at block %d of %d', 'notwritten': 'block %d not written: %s', 'notread': 'block %d of the source not read: %s', 'notback': 'block %d not read back: %s', 'differs': 'block %d read back with other contents',
    'eject': 'The hard drive is to be ejected in the Finder before it is detached.',
}


class Incomplete(Exception):
    """the copy ended after its first block was written"""


def is_disk(name): return bool(re.match(r'(/dev/r?)?disk\d+\Z', name))


# ---- what is read
class Chain:
    """files one after the other as one: parts [(open file, first byte in it, bytes)]"""

    def __init__(self, parts):
        self.parts, self.at, self.size = parts, 0, sum(n for _, _, n in parts)

    def seek(self, at): self.at = at

    def read(self, n):
        """n bytes, fewer at the end only"""
        out, base = [], 0
        n = min(n, self.size - self.at)
        for f, first, size in self.parts:
            while n > 0 and base <= self.at < base + size:
                f.seek(first + self.at - base)
                d = f.read(min(n, base + size - self.at))
                if not d: raise OSError(5, 'end of the file')
                out.append(d)
                self.at += len(d)
                n -= len(d)
            base += size
        return b''.join(out)


class Raw:
    """an open whole disk as a file: read from its raw device, which takes whole blocks at whole blocks"""

    def __init__(self, fd, block, size): self.fd, self.block, self.size, self.at = fd, block, size, 0

    def seek(self, at): self.at = at

    def read(self, n):
        n = min(n, self.size - self.at)
        first = self.at // self.block * self.block
        end = -(-(self.at + n) // self.block) * self.block
        d = os.pread(self.fd, end - first, first)[self.at - first:][:n]
        self.at += len(d)
        return d

    def close(self): os.close(self.fd)


class Stream:
    """an open file, a compressed one too, read from its start on and only where wanted again from an earlier place"""

    def __init__(self, f): self.f = f
    def seek(self, at):
        if self.f.tell() != at: self.f.seek(at)
    def read(self, n):
        try: return self.f.read(n)
        except formats.UNREADABLE as e: raise OSError(5, formats.reason(e))
    def close(self): self.f.close()


def partitions(head):
    """[(map block, type, name, first block, blocks)] of the partition map in a disk's first 32 KB, [] without one of 512-byte blocks"""
    if head[:2] != b'ER' or struct.unpack_from('>H', head, 2)[0] != B or head[B:B + 2] != b'PM': return []
    out = []
    for i in range(1, min(63, struct.unpack_from('>I', head, B + 4)[0]) + 1):
        e = head[i * B:(i + 1) * B]
        if e[:2] != b'PM': break
        out.append((i, e[48:80].split(b'\0')[0], e[16:48].split(b'\0')[0].decode('mac_roman')) + struct.unpack_from('>II', e, 8))
    return out


def ours(head):
    """is it an image of this project: a partition map with an AOS31 partition"""
    return any(t.startswith(b'AOS31_') for _, t, _, _, _ in partitions(head))


# ---- an image of this project on a larger drive
def grown(first, blocks, drive_blocks):
    """the blocks of a partition that begins at block first when it reaches to the end of the drive or to 4 GB, in whole MB"""
    return max(blocks, min(drive_blocks, layout.LIMIT_MB * layout.MB) // layout.MB * layout.MB - first)


def fitted(src, size, drive_blocks, work):
    """(Chain, lines) of the image src (size bytes, a file with seek and read) as it goes onto a drive of so many blocks: sbBlkCount the drive's, the last partition grown"""
    src.seek(0)
    head = bytearray(src.read(MAP))
    lines, parts = [], partitions(head)
    struct.pack_into('>I', head, 4, drive_blocks)
    i, kind, name, first, blocks = max(parts, key=lambda p: p[3])
    new, tail, why = grown(first, blocks, drive_blocks), None, None
    if new > blocks and kind in (b'AOS31_FFS', b'Apple_HFS') and (first + blocks) * B <= size and first % layout.MB == 0:
        old, tail = os.path.join(work, 'last.hdf'), os.path.join(work, 'fitted.hdf')
        with open(old, 'wb') as f:
            src.seek(first * B)
            left = blocks * B
            while left:
                d = src.read(min(left, CHUNK))
                if not d: raise OSError(5, 'end of the file')
                if any(d): f.write(d)
                else: f.seek(len(d), 1)
                left -= len(d)
            f.truncate(blocks * B)
        try: why = grow(kind, old, tail, new // layout.MB)
        finally: os.remove(old)
        if why: tail = None
    if not tail:
        if new > blocks and kind in (b'AOS31_FFS', b'Apple_HFS'): lines.append(TEXT['notfitted'] % (name, blocks // layout.MB, why or 'not at a whole MB'))
        return Chain([(Bytes(head), 0, MAP), (src, MAP, size - MAP)]), lines
    struct.pack_into('>I', head, i * B + 12, new)
    struct.pack_into('>I', head, i * B + 84, new)
    lines.append(TEXT['fitted'] % (name, new // layout.MB))
    return Chain([(Bytes(head), 0, MAP), (src, MAP, first * B - MAP), (Stream(open(tail, 'rb')), 0, new * B)]), lines


class Bytes:
    def __init__(self, d): self.d, self.at = bytes(d), 0
    def seek(self, at): self.at = at
    def read(self, n):
        d = self.d[self.at:self.at + n]
        self.at += len(d)
        return d


def grow(kind, old, new, mb):
    """the volume image old made anew in mb MB as new; the reason when it cannot be, else None"""
    if kind == b'Apple_HFS':
        with open(old, 'rb') as f: f.seek(2 * B); m = f.read(B)
        # Inside Macintosh: Files, "Master Directory Blocks": drSigWord, drCrDate +2, drVN +36, drFilCnt +84, drDirCnt +88
        if m[:2] != b'BD': return 'no HFS volume'
        if any(struct.unpack_from('>II', m, 84)): return 'a Mac volume with files'
        layout.mac_volume(new, m[37:37 + m[36]].decode('mac_roman'), mb, struct.unpack_from('>I', m, 2)[0])
        return None
    import amivol
    try:
        with amivol.Volume(old, read_only=True) as a:
            if a.links(): return 'a volume with links'
        amivol.repack(old, new, mb=mb, fixed_dates=True)
        with amivol.Volume(old, read_only=True) as a: was = [(p, a.protection(p)) for p in a.files()]
        with amivol.Volume(new, read_only=True) as b: now = [(p, b.protection(p)) for p in b.files()]
    except Exception as e: return str(e) if isinstance(e, amivol.VolError) else getattr(e, 'strerror', None) or 'not an AmigaDOS volume that can be copied'
    return None if sorted(was) == sorted(now) else 'its files not all copied'


# ---- the copy
class Meter:
    """PROGRESS lines, at most one per percent and a second"""

    def __init__(self, total): self.total, self.was, self.when = max(1, total), -1, 0

    def at(self, done):
        n = done * 100 // self.total
        if n != self.was and (n == 100 or time.time() - self.when >= 1):
            print(PROGRESS % n, flush=True)
            self.was, self.when = n, time.time()


def failed(e): return e.strerror or str(e)


def write_all(fd, d, at):
    while d:
        n = os.pwrite(fd, d, at)
        d, at = d[n:], at + n


def by_blocks(call, at, size, block, text):
    """call(first byte, bytes) block by block after it failed for all of them at once: the failure of the first block that fails, as Incomplete"""
    for a in range(at, at + size, block):
        try: call(a, min(block, at + size - a))
        except OSError as e: raise Incomplete(TEXT[text] % (a // block, failed(e)))


def read_source(src, at, n, block):
    try:
        src.seek(at)
        d = src.read(n)
        if len(d) != n: raise OSError(5, 'end of the file')
        return d
    except OSError:
        out = []
        by_blocks(lambda a, k: (src.seek(a), out.append(src.read(k))), at, n, block, 'notread')
        d = b''.join(out)
        if len(d) != n: raise Incomplete(TEXT['notread'] % ((at + len(d)) // block, 'end of the file'))
        return d


def copy_blocks(src, size, fd, block, name):
    """size bytes of src to the open disk fd, then read back and compared; Incomplete when that does not come to its end"""
    meter, sums, at, back = Meter(2 * size), [], 0, None
    try:
        while at < size:
            d = read_source(src, at, min(CHUNK, size - at), block)
            sums.append(hashlib.blake2b(d, digest_size=16).digest())
            try: write_all(fd, d, at)
            except OSError: by_blocks(lambda a, k: write_all(fd, d[a - at:a - at + k], a), at, len(d), block, 'notwritten')
            at += len(d)
            meter.at(at)
        hostdrives.settle(fd)
        print(TEXT['compare'] % name, flush=True)
        at, back = 0, Raw(fd, block, size)
        for s in sums:
            n = min(CHUNK, size - at)
            back.seek(at)
            try: d = back.read(n)
            except OSError: by_blocks(lambda a, k: (back.seek(a), back.read(k)), at, n, block, 'notback'); back.seek(at); d = back.read(n)
            if hashlib.blake2b(d, digest_size=16).digest() != s:
                want = read_source(src, at, n, block)
                raise Incomplete(TEXT['differs'] % next(((at + i) // block for i in range(0, n, block) if d[i:i + block] != want[i:i + block]), at // block))
            at += n
            meter.at(size + at)
    except SystemExit: raise Incomplete(TEXT['endedback' if back else 'ended'] % (at // block, size // block))
    except OSError as e: raise Incomplete(TEXT['notback'] % (at // block, failed(e)))


def to_drive(d, src, size, files, label, fit=True):
    """the image src (a file with seek and read) of size bytes onto the disk d, whose identifier the user has given: d looked up again, its volumes
    unmounted; files: what the copy reads, other disks among them; fit: an image of this project is fitted to a larger disk"""
    if size > d.size: raise Refused('Not written: %s (%d bytes; %s has %d)' % (d.identifier, d.size, label, size))
    if not size or size % d.block: raise Refused('Not written: %s (%s has %d bytes, not whole blocks of %d)' % (d.identifier, label, size, d.block))
    src.seek(0)
    own, lines, work = ours(src.read(MAP)), [], None
    if own and d.block != B: raise Refused('Not written: %s (blocks of %d bytes, not %d)' % (d.identifier, d.block, B))
    try:
        if own and fit and d.size > size:
            work = tempfile.mkdtemp(prefix='blockcopy-')
            src, lines = fitted(src, size, d.size // B, work)
            size = src.size
        for l in lines: print(l, flush=True)
        hostdrives.again(hostdrives.read_machine(), d, files)
        hostdrives.unmount(d)
        hostdrives.again(hostdrives.read_machine(), d, files)
        fd = hostdrives.open_drive(d, True)
        try:
            hostdrives.again(hostdrives.read_machine(), d, files)      # the system's dialog may have stood for any time
            print(BEGUN % ('%s (%s)' % (d.identifier, d.name)), flush=True)
            try: copy_blocks(src, size, fd, d.block, d.identifier)
            except Incomplete as e: raise Incomplete(TEXT['part'] % ('%s (%s)' % (d.identifier, d.name), e))
        finally: os.close(fd)
    finally:
        if work: shutil.rmtree(work, ignore_errors=True)
    print(TEXT['done'] % ('%s (%s)' % (d.identifier, d.name), size // d.block, d.block))
    if d.size > size: print(TEXT['rest'] % ((d.size - size) >> 20, d.identifier))
    if not d.is_image: print(TEXT['eject'])


class Summed:
    """a disk read from its start on for a new image file; keeps the sums of its chunks"""

    def __init__(self, src, size, block, meter): self.src, self.size, self.block, self.meter, self.at, self.sums, self.held = src, size, block, meter, 0, [], b''

    def read(self, n=-1):
        if not self.held and self.at < self.size:
            self.held = read_source(self.src, self.at, min(CHUNK, self.size - self.at), self.block)
            self.sums.append(hashlib.blake2b(self.held, digest_size=16).digest())
            self.at += len(self.held)
            self.meter.at(self.at)
        if n < 0: n = len(self.held)
        d, self.held = self.held[:n], self.held[n:]
        return d


def to_file(out, src, size, block, label):
    """the disk src as the new image file out, compressed when its name says so; it gets its name when it is read back and equal"""
    if not formats.packed(out): hosttool.room(out, size)
    beside = tempfile.mkdtemp(prefix='.blockcopy-', dir=os.path.dirname(out))
    try:
        part, meter = os.path.join(beside, os.path.basename(out)), Meter(2 * size)
        s = Summed(src, size, block, meter)
        print(BEGUN % out, flush=True)
        try:
            if formats.packed(out): formats.pack_stream(s, size, part, out)
            else:
                with open(part, 'wb') as f:
                    while True:
                        d = s.read()
                        if not d: break
                        if any(d): f.write(d)
                        else: f.seek(len(d), 1)
                    f.truncate(size)
        except Incomplete as e: raise Refused('Not written: %s (%s)' % (out, e))
        except OSError as e: raise Refused('Not written: %s (%s)' % (out, failed(e)))
        print(TEXT['compare'] % out, flush=True)
        at = 0
        with formats.unpacked(part) as f:
            for want in s.sums:
                try: d = f.read(min(CHUNK, size - at))
                except formats.UNREADABLE as e: raise Refused('Not written: %s (%s)' % (out, TEXT['notback'] % (at // block, formats.reason(e))))
                if hashlib.blake2b(d, digest_size=16).digest() != want: raise Refused('Not written: %s (read back with other contents from block %d on)' % (out, at // block))
                at += len(d)
                meter.at(size + at)
            if f.read(1): raise Refused('Not written: %s (longer than %s)' % (out, label))
        os.replace(part, out)
    finally: shutil.rmtree(beside, ignore_errors=True)
    print(TEXT['done'] % (out, size // block, block))


def in_words(call):
    """call(), its Incomplete as the last line of the output and INCOMPLETE as the exit status"""
    try: return call()
    except Incomplete as e:
        print(e, flush=True)
        return INCOMPLETE


def target(out, src, m, replace=False):
    """the path of the new image file, refused where it cannot be: on the disk that is read, or a file that is mounted"""
    out = hosttool.in_drawer(out, src.identifier + ('.img' if src.block == B else '.iso'))
    for d in m.drives.values():
        if d.image and hostdrives.same_file(d.image, out): raise Refused('Not written: %s (it is mounted as %s)' % (out, d.name))
    if src.name in hostdrives.under_path(m, os.path.dirname(out)): raise Refused('Not written: %s (it would lie on the disk that is read)' % out)
    hosttool.free(out, replace)
    return out


def copy(source, to, identifier='', entry=None, from_entry=None, replace=False):
    m = hostdrives.read_machine()
    from_disk, to_disk = is_disk(source), is_disk(to)
    s = hostdrives.find(m, source, entry=from_entry, write=False) if from_disk else None
    if not from_disk and not to_disk: raise Refused('Not copied: %s (an image file is copied to a disk only)' % source)
    d = None
    if to_disk:
        d = hostdrives.find(m, to, [source], entry)
        hostdrives.confirmed(d, identifier)
    else: out = target(to, s, m, replace)
    mounted = []
    try:
        if s:
            label, size = '%s (%s)' % (s.identifier, s.name), s.size
            if d and size > d.size: raise Refused('Not written: %s (%d bytes; %s has %d)' % (d.identifier, d.size, label, size))
            if any(at for _, at in s.volumes):
                hostdrives.unmount(s)
                mounted.append(s)
            hostdrives.again(hostdrives.read_machine(), s, write=False)
            src = Raw(hostdrives.open_drive(s, False), s.block, size)
        else:
            label = source
            if not os.path.isfile(source): raise Refused('Not found: %s (the image to be copied)' % source)
            size = formats.raw_size(source)
            src = Stream(formats.unpacked(source))
        try:
            print(TEXT['from'] % (label, size), flush=True)
            if d:
                for i, l in enumerate(hostdrives.described(d)): print(TEXT['to'] % l if not i else l, flush=True)
                to_drive(d, src, size, [source], label)
            else:
                print(TEXT['to'] % out, flush=True)
                to_file(out, src, size, s.block, label)
        finally: src.close()
    finally:
        for x in mounted: hostdrives.mount(x)
    return 0


def main():
    import amivol                                  # amitools, or this program started again under a Python that has it (amivol.py)
    ap = argparse.ArgumentParser(description='Copies a disk block by block, reads it back and compares it.')
    ap.add_argument('--list', action='store_true', help='the disks that may be written to, with their identifiers')
    ap.add_argument('--from', dest='source', metavar='FILE_OR_DISK', help='the image file (raw, .gz, .zip, .xz) or the disk (disk5) that is read')
    ap.add_argument('--to', metavar='DISK_OR_FILE', help='the disk that is written to or, from a disk, the new image file')
    ap.add_argument('--identifier', default='', help='the identifier of the disk that is written to, letter for letter')
    ap.add_argument('--entry', type=int, help='its number in the I/O registry when it was chosen')
    ap.add_argument('--from-entry', type=int, help='the same of the disk that is read')
    ap.add_argument('--replace', action='store_true', help='replaces the image file that is written when it exists')
    a = ap.parse_args()
    if a.list:
        def show():
            for d in hostdrives.destinations(hostdrives.read_machine()): print('\n  '.join(hostdrives.described(d)))
            return 0
        return hosttool.run(show)
    if not a.source or not a.to: ap.error('--list, or --from and --to')
    return hosttool.run(lambda: in_words(lambda: copy(a.source, a.to, a.identifier, a.entry, a.from_entry, a.replace)))


if __name__ == '__main__':
    sys.exit(main())
