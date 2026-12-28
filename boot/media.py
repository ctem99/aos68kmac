"""media.py: floppy and CD images that the user attaches as they are, for ../wrapper/wrapper.py and mkdisk.py: what an image is and how it starts is read
from what is in it (look), never from a release or a file's name, and the files that a BlueSCSI or qemu takes are made beside the hard drive
image (place); no file given is written.

A floppy image has 880 KB (cart/floppy/: 1760 blocks of 512 bytes), raw or compressed. The first one given is a SCSI disk of its own, which goes into DF0:
when the Mac starts (docs/floppy.md "Disks at startup"). All of them lie on the small partition Floppies too (partition), each with an icon that puts it
into DF0: (amiga/floppy.c), so they are changed while a program asks for them, and one more icon empties DF0: for the start from the hard drive.

A CD image has sectors of 2048 bytes, or raw ones, alone or with its .cue or .ccd: the data track is then written out in sectors of 2048 bytes. Kickstart
has no CD filesystem, so a CD starts from a floppy disk. That is made from the CD's own files (boot_floppy) where it has one of these:
  a drawer    that holds a floppy disk's tree: with an S/Startup-Sequence that goes on with files on the CD, by the CD's volume name, after a mount entry
              in DEVS:DOSDrivers that the drawer lacks, since it depends on the computer. An installer writes such a disk; the entry is the port's
  a startup   in the root, S/Startup-Sequence with C/Mount and C/Assign: the CD is a system's disk itself. The floppy disk mounts it and hands over
The mount entry is the port's CD0 (cdfs/install.py: L:MacFileSystem on macscsi.device's first CD-ROM drive)."""
import importlib.util, os, re, shutil, struct, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import hosttool, layout
import amivol, volumes
import formats
from hosttool import Refused

B, SECTOR = 512, 2048
FLOPPY = 1760 * B                                  # of a double density disk (cart/floppy/trackdisk.c)
FLOPPY_ID, CD_ID = 1, 3                            # the SCSI IDs beside a hard drive with another one (beside)
FLOPPIES, EJECT = 'Floppies', 'Eject'              # the partition's name, and its icon that empties DF0:
STARTUP = 's/startup-sequence'
FORMS = ((2048, 0), (2352, 16), (2352, 24), (2448, 16), (2448, 24), (2336, 8))    # bytes of a sector in the file, and where its data starts: plain, raw mode 1 and
SYNC = b'\0' + b'\xff' * 10 + b'\0'                                               # mode 2, these with subchannels, mode 2 without sync and header
COLUMNS, CELL = 3, (108, 40)                       # of the icons in the window of the volume Floppies
HANDLER = ('MacFileSystem', 'MacFileSystem.iso')   # of the port, for a CD


# ---- floppy images
class Floppy:
    """a floppy image: data, its volume's name ('' without an AmigaDOS volume), whether its boot block starts"""
    kind = 'floppy'

    def __init__(self, path, data):
        self.path, self.data, self.name = path, data, ''
        root = data[880 * B:881 * B]
        if data[:3] == b'DOS' and struct.unpack_from('>I', root)[0] == 2 and 0 < root[432] < 31: self.name = root[433:433 + root[432]].decode('latin-1')
        self.boots = boots(data)

    @property
    def title(self): return self.name or os.path.splitext(os.path.basename(self.path))[0]

    def __str__(self):
        return 'floppy disk %s, %s' % ('"%s"' % self.name if self.name else 'without an AmigaDOS volume', 'boots' if self.boots else 'does not boot')


def boots(data):
    """whether Kickstart starts the boot block: DOS and the sum of its 256 longs, carries added"""
    n = 0
    for v in struct.unpack_from('>256I', data): n = (n + v) % 0xFFFFFFFF
    return data[:3] == b'DOS' and n == 0


# ---- CD images
def cue_track(path, text):
    """(file, offset) of the first track that a .cue names, refused when that is no data track"""
    name = re.search(r'^\s*FILE\s+(?:"([^"]*)"|(\S+))', text, re.M | re.I)
    track = re.search(r'^\s*TRACK\s+\d+\s+(\S+)', text, re.M | re.I)
    if not name or not track: raise Refused('Not accepted: %s (no FILE or no TRACK in it)' % path)
    if not track.group(1).upper().startswith('MODE'): raise Refused('Not accepted: %s (its first track is %s, not a data track)' % (path, track.group(1)))
    name = name.group(1) or name.group(2)
    return beside(path, name)


def beside(path, name):
    """the file that a .cue or .ccd belongs to: as named in it, or, when the files were renamed, with its own name"""
    d, own = os.path.dirname(os.path.abspath(path)), os.path.splitext(path)[0]
    for p in ([os.path.join(d, re.split(r'[\\/]', name)[-1])] if name else []) + [own + e for e in ('.img', '.bin', '.iso', '.IMG', '.BIN', '.ISO')]:
        if os.path.isfile(p): return p
    raise Refused('Not found: %s (the image that %s names)' % (name or os.path.basename(own) + '.img', path))


class Sectors:
    """the data track of a CD image as sectors of 2048 bytes: size and skip, a sector's bytes in the file and where its data starts; count"""

    def __init__(self, path):
        self.path, self.f = path, open(path, 'rb')
        n = os.fstat(self.f.fileno()).st_size
        for self.size, self.skip in FORMS:
            if self.read(16)[1:6] == b'CD001': break
        else:                                      # no ISO 9660 volume: an Apple partition map or a bare Mac volume
            for self.size, self.skip in FORMS:
                if self.read(0)[:2] == b'ER' or self.read(0)[1024:1026] in (b'BD', b'H+'): break
            else:
                self.f.close()
                raise Refused('Not accepted: %s (no floppy image of %d bytes, and no CD image: no ISO 9660 volume, Apple partition map or Macintosh volume in it)' % (path, FLOPPY))
        self.count = n // self.size
        self.audio = 0
        if self.size >= 2352 and not self.data(self.count - 1):          # audio tracks after the data
            low, high = 0, self.count - 1
            while high - low > 1:
                m = (low + high) // 2
                if self.data(m): low = m
                else: high = m
            self.audio, self.count = self.count - high, high

    def data(self, at):
        self.f.seek(at * self.size)
        return self.f.read(12) == SYNC

    def read(self, at, n=SECTOR):
        """n bytes from sector at on"""
        out = b''
        while len(out) < n:
            self.f.seek(at * self.size + (0 if self.size == SECTOR else self.skip))
            d = self.f.read(n - len(out) if self.size == SECTOR else SECTOR)
            if not d: break
            out += d
            if len(d) % SECTOR: break            # the image ends inside a sector
            at += len(d) // SECTOR
        return out[:n]

    def write(self, out):
        """the sectors as an image of 2048-byte ones"""
        self.f.seek(0)
        left, many = self.count, 4096
        with open(out, 'wb') as o:
            while left:
                d, n = self.f.read(self.size * min(many, left)), min(many, left)
                o.write(b''.join(d[i * self.size + self.skip:i * self.size + self.skip + SECTOR] for i in range(n)))
                left -= n


class Entry:
    """a file of the CD: its path, sector, size, and protection bits, None where the CD has none (Rock Ridge's field AS)"""
    def __init__(self, path, at, size, bits): self.path, self.at, self.size, self.bits = path, at, size, bits


class CD:
    """a CD image: name, its volume's ('' without one); files: Entry by path in small letters; drawers: the paths of its drawers; floppies: the files on it that are floppy images; tree: the drawer that
    is a floppy disk's (None: none), entry: the mount entry it lacks; own: it is a system's disk; mac: it has an Apple partition map"""
    kind = 'cd'

    def __init__(self, path, given=None):
        self.path, self.given = path, given or path
        self.sectors = s = Sectors(path)
        self.mac, self.files, self.drawers, self.name, self.stamp = s.read(0)[:2] == b'ER', {}, [], '', b'\0' * 7
        self.tree, self.entry = None, None
        try:
            if s.read(16)[1:6] == b'CD001': self._volume()
        except (struct.error, IndexError, RecursionError): raise Refused('Not accepted: %s (its ISO 9660 directories are damaged)' % path)
        self.floppies = [e for e in self.files.values() if e.size == FLOPPY and s.read(e.at, 3) == b'DOS']
        self._find_tree()
        self.own = all(f in self.files for f in (STARTUP, 'c/mount', 'c/assign')) and bool(self.name)

    @property
    def plain(self): return self.sectors.size == SECTOR

    def _volume(self):
        root, joliet = None, None
        for at in range(16, 48):
            d = self.sectors.read(at)
            if d[1:6] != b'CD001' or d[0] == 255: break
            if d[0] == 1 and not root: root, self.name = d[156:190], d[40:72].decode('latin-1').rstrip(' \0')
            if d[0] == 2 and d[88:91] in (b'%/@', b'%/C', b'%/E') and not joliet: joliet = d[156:190]
        if not root: raise Refused('Not accepted: %s (no primary volume in its ISO 9660 descriptors)' % self.path)
        self.stamp = root[18:25]
        at, size = struct.unpack_from('>I', root, 6)[0], struct.unpack_from('>I', root, 14)[0]
        first = self.sectors.read(at)
        ridge = b'SP\x07\x01\xbe\xef' in first[:first[0]]
        if joliet and not ridge: at, size = struct.unpack_from('>I', joliet, 6)[0], struct.unpack_from('>I', joliet, 14)[0]
        self._walk(at, size, '', bool(joliet) and not ridge, ridge, set())

    def _walk(self, at, size, path, wide, ridge, seen):
        if at in seen: return
        seen.add(at)
        d, i = self.sectors.read(at, size), 0
        while i < len(d):
            n = d[i]
            if not n: i = (i // SECTOR + 1) * SECTOR; continue
            r = d[i:i + n]
            i += n
            name = r[33:33 + r[32]]
            if name in (b'\0', b'\1'): continue
            text, bits = name.decode('utf-16-be' if wide else 'latin-1', 'replace').split(';')[0], None
            if text.endswith('.') and not ridge: text = text[:-1]
            if ridge: text, bits = self._ridge(r[33 + r[32] + (r[32] + 1) % 2:], text)
            sector, length = struct.unpack_from('>I', r, 6)[0], struct.unpack_from('>I', r, 14)[0]
            if r[25] & 2:
                self.drawers.append(path + text)
                self._walk(sector, length, path + text + '/', wide, ridge, seen)
            else: self.files.setdefault((path + text).lower(), Entry(path + text, sector, length, bits))

    def _ridge(self, d, text):
        """the name (NM) and the Amiga's protection bits (AS) of a directory record's system use fields"""
        name, bits, more, seen = b'', None, [d], set()
        while more:
            d = more.pop(0)
            while len(d) >= 4 and d[2] >= 4:
                f, d = d[:d[2]], d[d[2]:]
                if f[:2] == b'NM': name += f[5:]
                elif f[:2] == b'AS' and f[4] & 1: bits = struct.unpack_from('>I', f, 5)[0]
                elif f[:2] == b'CE':
                    at, off, n = (struct.unpack_from('>I', f, k)[0] for k in (8, 16, 24))
                    if (at, off) not in seen and len(seen) < 64: more.append(self.sectors.read(at, off + n)[off:])       # one that leads back to itself ends
                    seen.add((at, off))
        return name.decode('latin-1') or text, bits

    def read(self, path):
        e = self.files[path.lower()]
        d = self.sectors.read(e.at, e.size)
        if len(d) < e.size: raise Refused('Not read: %s on %s (the image ends inside the file)' % (e.path, self.path))
        return d

    def _find_tree(self):
        for f in sorted(self.files):
            if not f.endswith('/' + STARTUP) or not self.name: continue
            top = f[:-len(STARTUP)]
            text = self.read(f).decode('latin-1')
            text = '\n'.join(l for l in text.split('\n') if not l.lstrip().startswith(';'))
            asked = [m for m in re.findall(r'devs[:/]dosdrivers/([\w.-]+)', text, re.I) if top + 'devs/dosdrivers/' + m.lower() not in self.files]
            if not asked or self.name.lower() + ':' not in text.lower() or sum(-(-e.size // B) + 1 for e in self.under(top)) > FLOPPY // B: continue
            self.tree, self.entry = self.files[f].path[:-len(STARTUP) - 1], asked[0]
            return

    def under(self, top): return [e for f, e in self.files.items() if f.startswith(top.lower())]

    @property
    def starts(self): return bool(self.tree or self.own)

    def __str__(self):
        s = self.sectors
        out = 'CD %s, %d MB' % ('"%s"' % self.name if self.name else 'without an ISO 9660 volume', -(-s.count * SECTOR >> 20))
        if not self.plain: out += ', raw sectors of %d bytes' % s.size
        if self.tree: out += '; boot floppy disk from its drawer %s' % self.tree
        elif self.own: out += '; has a startup of its own'
        return out

    def notes(self):
        out = []
        if self.sectors.audio: out.append('%d sectors of audio tracks on %s are left out: the image written has its data track alone' % (self.sectors.audio, self.given))
        if not self.starts and not self.mac: out.append('nothing on %s starts from a boot floppy disk: no drawer with the tree of one, and no S/Startup-Sequence with C/Mount and C/Assign' % self.given)
        start = [e.path for e in self.floppies if boots(self.sectors.read(e.at, 1024))]
        if start: out.append('%d floppy image%s on %s, bootable: %s%s' % (len(self.floppies), 's' if self.floppies[1:] else '', self.given, ', '.join(start[:4]), ' and %d more' % (len(start) - 4) if start[4:] else ''))
        return ['Note: ' + l for l in out]


# ---- what the user gives
def look(path):
    """the Floppy or CD in the file at path"""
    try:
        with open(path, 'rb') as f: head = f.read(4096)
        size = os.path.getsize(path)
        packed = formats.packed(path) or head[:2] == b'\x1f\x8b' and '.gz'
        if packed:
            if packed == '.gz':
                import gzip
                stream = gzip.open(path, 'rb')
            else: stream = formats.unpacked(path)
            with stream as f: data = f.read(FLOPPY + 1)
            if len(data) == FLOPPY: return Floppy(path, data)
            raise Refused('Not accepted: %s (compressed, and no floppy image of %d bytes in it; a CD image is to be unpacked first)' % (path, FLOPPY))
        if size == FLOPPY:
            with open(path, 'rb') as f: return Floppy(path, f.read())
        if size < 1 << 16 and b'\0' not in head:
            text = head.decode('latin-1')
            if re.search(r'^\s*TRACK\s+\d', text, re.M | re.I): return CD(cue_track(path, text), path)
            if '[clonecd]' in text.lower(): return CD(beside(path, None), path)
        with open(path, 'rb') as f:
            f.seek(16 * SECTOR)
            iso = f.read(6)[1:] == b'CD001'
        if not iso and not head.startswith(SYNC) and (head[:8] in (b'UAE--ADF', b'UAE-1ADF') or size < FLOPPY + 2 * SECTOR * 22):
            raise Refused('Not accepted: %s (%d bytes; a floppy image has %d, the sectors of a disk with 880 KB)' % (path, size, FLOPPY))
        return CD(path)
    except formats.UNREADABLE as e: raise Refused('Not read: %s (%s)' % (path, formats.reason(e)))


class Media:
    """the images given, in their order: floppies, the first of which goes into DF0:, and cd (None: none)"""

    def __init__(self, paths=()):
        found = [look(p) for p in paths]
        self.floppies, cds = [m for m in found if m.kind == 'floppy'], [m for m in found if m.kind == 'cd']
        if len(cds) > 1: raise Refused('Not accepted: %s (one CD image is taken, %s is given already)' % (cds[1].given, cds[0].given))
        self.cd = cds[0] if cds else None
        self.all, self.made = found, []

    def __bool__(self): return bool(self.all)

    @property
    def paths(self): return [getattr(m, 'given', m.path) for m in self.all]

    def on_floppies(self):
        """what lies on the partition Floppies, in words"""
        if self.floppies: return 'floppy disks %s' % ', '.join(f.title for f in self.floppies)
        return 'the boot floppy disk of the CD %s' % (self.cd.name or os.path.basename(self.cd.given)) if self.mb else ''

    @property
    def files(self): return [p for m in self.all for p in dict.fromkeys((m.path, getattr(m, 'given', m.path)))]

    def notes(self):
        out = self.cd.notes() if self.cd else []
        if self.floppies and not self.floppies[0].boots:
            other = next((f for f in self.floppies if f.boots), None)
            out.append('Note: %s does not boot, and the first floppy image goes into DF0:%s' % (self.floppies[0].path, '; %s boots' % other.path if other else ''))
        return out

    @property
    def beside(self):
        """the bytes of the files that place writes beside the image"""
        return (FLOPPY if self.mb else 0) + (self.cd.sectors.count * SECTOR if self.cd and not self.cd.plain else 0)

    def lines(self): return ['%s: %s' % (getattr(m, 'given', m.path), m) for m in self.all] + self.notes()

    @property
    def mb(self):
        """the size of the partition Floppies, 0 when nothing goes into DF0:"""
        n = len(self.floppies) or int(bool(self.cd and self.cd.starts))
        return amivol.mbs(n * (FLOPPY // B + 30) + 300) if n else 0

    def disks(self, handler):
        """the floppy disks, the first of which goes into DF0:: those given, or else the one that starts the CD, made with the CD filesystem in the drawer
        handler (out/release/macfs)"""
        if not self.made and not self.floppies and self.cd and self.cd.starts: self.made = [boot_floppy(self.cd, handler)]
        return self.floppies or self.made


# ---- what is made from them
def cdfs():
    """the install script of the CD filesystem, for its mount entry"""
    spec = importlib.util.spec_from_file_location('cdfs_install', os.path.join(HERE, 'cdfs', 'install.py'))
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m


OWN_STARTUP = """; Starts AmigaOS from the CD: made by aos68kmac from the CD's own files
C:Mount >NIL: DEVS:DOSDrivers/%(entry)s
C:Assign >NIL: SYS: "%(cd)s:"
C:Assign >NIL: C: SYS:C
%(assigns)sCD SYS:
Execute S:Startup-Sequence
"""


def boot_floppy(cd, handler):
    """the Floppy that starts the CD, from the CD's files and the CD filesystem in the drawer handler (out/release/macfs)"""
    if cd.tree:
        name, entry, top = cd.tree.split('/')[-1], cd.entry, cd.tree.lower() + '/'
        put = [(e.path[len(top):], cd.sectors.read(e.at, e.size), e.bits) for e in cd.under(top)]
    else:
        name, entry = cd.name[:25] + ' Boot', 'CD0'
        dirs = {f.split('/')[0] for f in cd.files if '/' in f}
        assigns = ''.join('C:Assign >NIL: %s: SYS:%s\n' % (n.upper(), n) for n in ('S', 'L', 'Libs', 'Devs', 'Fonts') if n.lower() in dirs)
        put = [('C/Mount', cd.read('c/mount'), None), ('C/Assign', cd.read('c/assign'), None),
               ('S/Startup-Sequence', (OWN_STARTUP % dict(entry=entry, cd=cd.name, assigns=assigns)).encode('latin-1'), None)]
    port, work = cdfs(), tempfile.mkdtemp(prefix='aosmac-')
    try:
        out = os.path.join(work, 'boot.adf')       # amitools knows a floppy image by this ending
        for n in HANDLER: put.append(('L/' + n, hosttool.read(os.path.join(handler, n), 'compiled part'), None))
        put.append(('Devs/DOSDrivers/' + entry, port.entry_text(port.macfs(7, 'LOWER')), None))
        amivol.floppy(out, name[:30], iso_date(cd.stamp))
        with amivol.Volume(out, fixed_dates=True) as v:
            for path, data, bits in put:
                parts = path.split('/')
                for i in range(1, len(parts)):
                    if not v.exists('/'.join(parts[:i])): v.makedir('/'.join(parts[:i]))
                v.write(path, data)
                if bits: v.protect(path, bits & 0xFF)
        return look(out)
    except amivol.VolError as e: raise Refused('Not made: the boot floppy disk of %s (%s)' % (cd.given, e))
    finally: shutil.rmtree(work, ignore_errors=True)


def iso_date(d):
    """the seven bytes of an ISO 9660 date as AmigaDOS days, minutes and ticks"""
    import datetime
    try: t = datetime.datetime(1900 + d[0], d[1], d[2], d[3], d[4], d[5]) - datetime.datetime(1978, 1, 1)
    except ValueError: return 0, 0, 0
    return max(t.days, 0), t.seconds // 60, t.seconds % 60 * 50


def partition(disks, floppy, out, name, mb, dates_of=None):
    """out = the volume Floppies (name) of mb MB: every floppy disk (Media.disks) as a file with an icon that puts it into DF0:, the tool (amiga/floppy.c at
    floppy), an icon that empties DF0:; its window shows all of nine on a screen of 200 lines"""
    try:
        amivol.empty(out, name, mb, dates_of)
        with amivol.Volume(out, fixed_dates=True) as v:
            tool = name + ':Floppy'
            v.write('Floppy', hosttool.read(floppy, 'compiled part'))
            files = [('%d %s' % (i + 1, re.sub(r'[:/\x00-\x1f]', '_', f.title.encode('latin-1', 'replace').decode('latin-1'))[:16]), f.data)
                     for i, f in enumerate(disks)] + [(EJECT, b'')]
            rows = -(-len(files) // COLUMNS)
            v.write('Disk.info', volumes.icon(volumes.WBDISK, window=(270, 50, COLUMNS * CELL[0] + 40, min(rows * CELL[1] + 30, 180))))
            for i, (file, data) in enumerate(files):
                v.write(file, data)
                v.write(file + '.info', volumes.icon(volumes.WBPROJECT, tool, at=(i % COLUMNS * CELL[0] + 44, i // COLUMNS * CELL[1] + 4)))
    except amivol.VolError as e: raise Refused('Not made: the partition %s (%s)' % (FLOPPIES, e))


class Placed:
    """the files beside a hard drive image: floppy, cd (None: none)"""
    def __init__(self): self.floppy = self.cd = None


def name_id(path, kind='HD'):
    """the SCSI ID in the name of an image as a BlueSCSI reads it (HDx; kind CD: CDx), None in one without"""
    m = re.match(kind + '([0-6])', os.path.basename(path), re.I)
    return int(m.group(1)) if m else None


def beside(drive):
    """the SCSI IDs of the floppy and the CD image beside a hard drive with the ID drive: the next one where the drive has theirs"""
    return FLOPPY_ID + (drive == FLOPPY_ID), CD_ID + (drive == CD_ID)


def names(image, cd=''):
    """the names of the floppy and the CD image beside a hard drive image: a BlueSCSI's, when that has one, else after its own"""
    d, n = os.path.split(os.path.abspath(image))
    base = os.path.splitext(formats.raw_name(n))[0]
    if name_id(n) is not None:
        floppy, disc = beside(name_id(n))
        return os.path.join(d, 'HD%d0_512.hda' % floppy), os.path.join(d, 'CD%d %s.iso' % (disc, re.sub(r'[^\w. -]', '_', cd or 'CD')[:40]))
    return os.path.join(d, base + '-floppy.hda'), os.path.join(d, base + '-cd.iso')


def placed(media, image):
    """the Placed that place makes, without a file written"""
    out = Placed()
    floppy, cd = names(image, media.cd.name if media.cd else '')
    out.floppy = floppy if media.mb else None
    out.cd = (media.cd.path if media.cd.plain else cd) if media.cd else None
    return out


def written(media, image):
    """the files that place writes: a CD image with sectors of 2048 bytes is used where it is"""
    p = placed(media, image)
    return [x for x in (p.floppy, None if media.cd and media.cd.plain else p.cd) if x]


def existing(media, image):
    """the files that place would replace"""
    return [x for x in written(media, image) if os.path.lexists(x)]


def free(media, image, replace=False, files=()):
    """refuses an image whose files beside it exist, unless they are to be replaced, or are among files, those that are read"""
    for x in written(media, image): hosttool.not_an_input(x, [*media.files, *files])
    there = [] if replace else existing(media, image)
    if there: raise Refused('Not written: %s (the file exists; --replace-media replaces it)' % ', '.join(there))


def place(media, whole, image, handler, replace=False, files=()):
    """gives the finished hard drive image whole its name image, and with it what the images given need beside it: the disk for DF0:, the CD's data track when
    its sectors are raw. All are written in the drawer of whole first and get their names together (hosttool.give_names). files: free's. Returns the Placed"""
    free(media, image, replace, files)
    out, work, made = placed(media, image), os.path.dirname(whole), []
    def make(path, write):
        made.append((os.path.join(work, 'beside%d' % len(made)), path))
        try: write(made[-1][0])
        except OSError as e: raise Refused('Not written: %s (%s)' % (path, e.strerror))
    def put(tmp):
        with open(tmp, 'wb') as f: f.write(media.disks(handler)[0].data)
    if out.floppy: make(out.floppy, put)
    if media.cd and not media.cd.plain: make(out.cd, media.cd.sectors.write)
    hosttool.give_names(made + [(whole, image)])
    return out


def use(media, placed, image, drive=0):
    """what is done with the files, as lines; drive: the hard drive's SCSI ID"""
    out, (floppy, disc) = [], beside(drive)
    if placed.floppy:
        what = media.floppies[0].path if media.floppies else 'made from the files of %s' % media.cd.given
        out.append('Floppy disk: %s (%s). As the disk with SCSI ID %d it is in DF0: when the Macintosh starts.' % (placed.floppy, what, floppy))
        out.append('Floppy disks: also on the volume %s; a double click on one puts it into DF0:, on %s empties DF0:.' % (FLOPPIES, EJECT))
    if placed.cd: out.append('CD: %s. On a BlueSCSI its name begins with CD%d.' % (placed.cd, disc))
    if placed.floppy: out.append('After the installation %s, before its restart, lets the Macintosh start from the hard drive. Later it does so without the disk with SCSI ID %d.' % (EJECT, floppy))
    return out
