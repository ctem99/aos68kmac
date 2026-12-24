"""hostdrives.py: the disks attached to the computer the tools run on, and the images it has mounted: what they are, which of them may be
written to, the identifier that the user types before one is. blockcopy.py copies to and
from them, mkdisk.py installs on them, the window ../aosmac/aos68kmac.py lists them. macOS only: read_machine asks diskutil(8), ioreg(8)
and hdiutil(1), none of which changes anything; every rule is a function of the Machine it returns (tests/drivetest.py: recorded forms).

Never offered to be written to (why_not): a disk inside the computer without removable media; the disks under the running system, the
user's home folder, this program, the folder for temporary files, the image or disk that is read and any other file the operation needs; a disk that macOS makes of others
(an APFS container's, a RAID's); one that cannot be written to; a mounted image that is read only. A volume in a mounted image lies on that image and on the disk that the
image's file lies on, and so on down (under). Where that cannot be found out for one of these, no disk is offered.
Identifier: brand and size, HITACHI_10GB (identify). Standard library only."""
import os, plistlib, re, socket, struct, subprocess, sys, tempfile, time, unicodedata

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from hosttool import Refused

AUTHOPEN = '/usr/libexec/authopen'                 # authopen(1): the system's dialog for the right to open one file
ONLY = 'AOSMAC_DRIVES_ONLY'                        # environment: a folder; only mounted images whose files lie in it are offered (tests)
WHOLE = re.compile(r'(?:/dev/)?r?(disk\d+)(?:s\d+)*\Z')
IMAGE_BUS = 'Disk Image'
ANSWER_S = 300                                     # diskutil takes minutes while macOS attends to other disks


def whole(dev):
    """disk5 of disk5, /dev/disk5s2, /dev/rdisk5; None when it is no disk's name"""
    m = WHOLE.match(dev or '')
    return m and m.group(1)


class Drive:
    """one whole disk. entry: its number in the I/O registry, which each disk gets anew when it is attached or its medium changed; made_of: the
    partitions it is made of (an APFS container's disk); image: the file of a mounted image; volumes: [(name, place in the file system or '')]"""

    def __init__(self, name, **k):
        self.name = name
        self.entry = self.size = 0
        self.block, self.vendor, self.model, self.bus = 512, '', '', ''
        self.internal = self.removable = self.writable = self.virtual = False
        self.made_of, self.image, self.volumes, self.identifier = [], None, [], ''
        for a, v in k.items():
            if not hasattr(self, a): raise TypeError(a)
            setattr(self, a, v)

    @property
    def is_image(self): return self.bus == IMAGE_BUS and not self.made_of

    @property
    def derived(self):
        """made of other disks by the system"""
        return bool(self.made_of) or self.virtual and not self.is_image

    @property
    def state(self):
        """what tells this disk from another one under the same name"""
        return self.entry, self.size, self.block, self.vendor, self.model, self.bus, self.image, self.writable


class Machine:
    """the disks at one moment. of_path(path): the device (/dev/disk3s5) of the volume that a file lies on, None on a network's"""

    def __init__(self, drives, of_path):
        self.drives, self.of_path = {d.name: d for d in drives}, of_path
        identify([d for d in drives if not d.derived])
        for d in drives:                           # the volumes of a container on it are its own
            for part in d.made_of:
                base = self.drives.get(whole(part))
                if base: base.volumes = base.volumes + [v for v in d.volumes if v not in base.volumes]


# ---- the identifier
def size_text(size):
    """as on a drive's label: decimal GB, in MB below 1 GB, in TB from 1000 GB (one decimal where it is not a whole number)"""
    near = lambda unit: int(size / unit + 0.5)
    if near(1e6) < 1000: return '%dMB' % near(1e6)
    if near(1e9) < 1000: return '%dGB' % near(1e9)
    return ('%.1f' % (size / 1e12)).removesuffix('.0') + 'TB'


def brand(d):
    """the vendor, else the first word of the model, in capitals; of a mounted image its file's name without the ending; DISK without any"""
    text = os.path.splitext(os.path.basename(d.image.rstrip('/')))[0] if d.image else d.vendor.strip() or (d.model.split() or [''])[0]
    text = unicodedata.normalize('NFKD', text.replace('ı', 'i')).upper()
    text = ''.join(c for c in text if not unicodedata.combining(c))
    return re.sub(r'[^A-Z0-9.\-]+', '_', text).strip('_-.') or 'DISK'


def identify(drives):
    """sets the identifier of each; those that would have the same one get their device's name after it"""
    for d in drives: d.identifier = '%s_%s' % (brand(d), size_text(d.size))
    seen = [d.identifier for d in drives]
    for d, i in zip(drives, list(seen)):
        if seen.count(i) > 1: d.identifier = '%s_%s' % (i, d.name)


# ---- what may be written to
def under(m, dev, seen=()):
    """the names of the whole disks that the device lies on: its own, those a container is made of, the one with the file of a mounted image, and so
    on down; refused where that cannot be found out"""
    name = whole(dev)
    if name in seen: return set()
    d = m.drives.get(name)
    if not d: raise Refused('Not determined: the disk of %s (no hard drive is offered)' % dev)
    out, seen = {name}, tuple(seen) + (name,)
    if d.made_of:
        for p in d.made_of: out |= under(m, p, seen)
    elif d.is_image:
        if not d.image: raise Refused('Not determined: the file of the mounted image %s (no hard drive is offered)' % name)
        out |= under_path(m, d.image, seen)
    elif d.derived: raise Refused('Not determined: the disks that %s is made of (no hard drive is offered)' % name)
    return out


def under_path(m, path, seen=()):
    """the same for a file or folder; none on a network's volume"""
    dev = m.of_path(path)
    return under(m, dev, seen) if dev else set()


def kept(m, files=()):
    """the names of the disks that are never written to: those under the system, the user's home folder, this program, the
    folder for temporary files and the files; and what is mounted
    as a part of the system"""
    out = set()
    program = [HERE] + [sys.executable] * getattr(sys, 'frozen', False)            # an executable runs from its folder for temporary files
    for p in ['/', os.path.expanduser('~'), *program, tempfile.gettempdir(), *[f for f in files if f]]:
        out |= under_path(m, p)
    for d in m.drives.values():
        if any(at == '/' or at.startswith(('/System/', '/private/var/')) for _, at in d.volumes):
            out.add(d.name)
            out |= {whole(p) for p in d.made_of}
    return out


def why_not(m, d, keep):
    """why the disk is not one to be written to, None when it is; keep: kept()"""
    if d.derived: return 'made of other disks'
    if d.name in keep: return 'in use by this computer, this program or the files that are read'
    if d.is_image:
        if not d.image or not os.path.exists(d.image): return 'a mounted image without a file'
        if not d.writable: return 'mounted image, read only'
    else:
        if d.internal and not d.removable: return 'inside the computer'
        if not d.writable: return 'write-protected'
    only = os.environ.get(ONLY)
    if only is not None and not (d.is_image and inside(d.image, only)): return 'not in the folder of %s' % ONLY
    if d.size < d.block: return 'no medium'
    return None


def inside(path, folder):
    path, folder = os.path.realpath(path), os.path.realpath(folder)
    return os.path.isdir(folder) and os.path.commonpath([path, folder]) == folder


def destinations(m, files=()):
    """the disks that may be written to; files: the paths and devices that are read"""
    paths = [f for f in files if f and not whole(f)]
    keep = kept(m, paths)
    for f in files:
        if whole(f): keep |= under(m, f)
    return [d for d in m.drives.values() if not why_not(m, d, keep) and not (d.image and any(same_file(d.image, p) for p in paths))]


def same_file(a, b):
    try: return os.path.samefile(a, b)
    except OSError: return False


def sources(m):
    """the disks that may be read: every whole one but the system's own"""
    keep = under_path(m, '/')
    return [d for d in m.drives.values() if not d.derived and d.name not in keep and d.size >= d.block]


def described(d):
    """a disk as lines: identifier and device, exact size, connection, volumes"""
    names = ', '.join('"%s"' % n for n, _ in d.volumes) or 'none known to macOS'
    return ['%s (%s), %d bytes, %s' % (d.identifier, d.name, d.size, d.image or ' '.join(filter(None, (d.bus, d.vendor.strip(), d.model.strip())))), 'Volumes: %s' % names]


def find(m, name, files=(), entry=None, write=True):
    """the disk of that name, refused unless it may be written to (write False: read); entry: the registry number it had when it was chosen"""
    d, what = m.drives.get(whole(name)), 'Not written' if write else 'Not read'
    if not d: raise Refused('%s: %s (not attached)' % (what, name))
    if entry and d.entry != entry: raise Refused('%s: %s (another disk since it was chosen)' % (what, name))
    if d.name not in [x.name for x in (destinations(m, files) if write else sources(m))]:
        why = (why_not(m, d, set()) or 'in use by this computer, this program or the files that are read') if write else 'the disk that this computer starts from'
        raise Refused('%s: %s (%s)' % (what, name, why))
    return d


def confirmed(d, text):
    """refused unless the text is the disk's identifier, letter for letter"""
    if text != d.identifier: raise Refused('Not written: %s (the identifier given is "%s", its own %s)' % (d.name, text or '', d.identifier))


def again(m, was, files=(), write=True):
    """the disk looked up anew in m, refused unless it is still the one that was chosen"""
    what = 'Not written' if write else 'Not read'
    d = m.drives.get(was.name)
    if not d: raise Refused('%s: %s (%s is no longer attached)' % (what, was.identifier, was.name))
    if d.state != was.state: raise Refused('%s: %s (another disk in its place on %s)' % (what, was.identifier, was.name))
    return find(m, was.name, files, write=write)


# ---- the disks of this computer
def said(*cmd):
    """the property list that a command of the system writes"""
    try: r = subprocess.run(cmd, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=ANSWER_S)
    except (OSError, subprocess.TimeoutExpired) as e: raise Refused('Not read: the disks of this computer (%s: %s)' % (cmd[0], getattr(e, 'strerror', None) or 'no answer in %d s' % ANSWER_S))
    if r.returncode: raise Refused('Not read: the disks of this computer (%s, exit %d)' % (' '.join(cmd[:2]), r.returncode))
    try: return plistlib.loads(r.stdout) if r.stdout.strip() else {}
    except (plistlib.InvalidFileException, ValueError): raise Refused('Not read: the disks of this computer (%s: no property list)' % ' '.join(cmd[:2]))


def registry(tree):
    """{whole disk: (entry, vendor, model)} from "ioreg -a -r -l -c IOBlockStorageDevice": the device's characteristics, and below it the media"""
    out = {}

    def walk(n, vendor, model):
        c = n.get('Device Characteristics') or {}
        vendor, model = c.get('Vendor Name', vendor), c.get('Product Name', model)
        if n.get('Whole') and whole(n.get('BSD Name')): out[n['BSD Name']] = (n.get('IORegistryEntryID', 0), vendor, model)
        for k in n.get('IORegistryEntryChildren') or (): walk(k, vendor, model)
    for n in tree or (): walk(n, '', '')
    return out


def drives_of(listing, infos, tree, images):
    """[Drive] from what diskutil list, diskutil info per whole disk, ioreg and hdiutil info say"""
    reg, files, out = registry(tree), {}, []
    for i in (images or {}).get('images', ()):
        for e in i.get('system-entities', ()):
            n = whole(e.get('dev-entry'))
            if n: files.setdefault(n, (i.get('image-path') or None, bool(i.get('writeable'))))
    entries = {e.get('DeviceIdentifier'): e for e in listing.get('AllDisksAndPartitions', ())}
    for name in listing.get('WholeDisks', ()):
        i, e = infos.get(name), entries.get(name, {})
        if not i: continue                         # taken out since it was listed
        entry, vendor, model = reg.get(name, (0, '', ''))
        bus = i.get('BusProtocol') or ''
        made_of = [s.get('APFSPhysicalStore') or s.get('DeviceIdentifier') or '' for s in i.get('APFSPhysicalStores') or ()]
        image, writes = files.get(name, (None, False)) if bus == IMAGE_BUS and not made_of else (None, True)
        vols = [(p['VolumeName'], p.get('MountPoint') or '') for p in [e, *e.get('Partitions', ()), *e.get('APFSVolumes', ())] if p.get('VolumeName')]
        out.append(Drive(name, entry=entry, size=i.get('Size') or i.get('TotalSize') or 0, block=i.get('DeviceBlockSize') or 512, vendor=vendor or '', model=model or i.get('MediaName') or '',
                         bus=bus, internal=bool(i.get('Internal', True)), removable=bool(i.get('RemovableMedia')), writable=bool(i.get('WritableMedia')) and writes,
                         virtual=i.get('VirtualOrPhysical') == 'Virtual', made_of=made_of, image=image, volumes=vols))
    return out


def of_path(path):
    """the device of the volume that path (or, when it is not there, the folder it would be in) lies on, by df(1); None when it is a network's"""
    path = os.path.realpath(path)
    while not os.path.exists(path) and os.path.dirname(path) != path: path = os.path.dirname(path)
    r = subprocess.run(['/bin/df', '-P', path], stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True)
    lines = r.stdout.splitlines()
    if r.returncode or len(lines) < 2: raise Refused('Not determined: the disk of %s (no hard drive is offered)' % path)
    dev = lines[-1].split()[0]
    return dev if whole(dev) else None


def read_machine():
    if sys.platform != 'darwin': raise Refused('Not listed: the disks of this computer (they are read and written on macOS only)')
    for _ in range(6):                             # while disks come and go, diskutil or hdiutil leaves one out for some seconds
        there = {n for n in os.listdir('/dev') if whole(n) == n}
        listing, infos = said('/usr/sbin/diskutil', 'list', '-plist'), {}
        for n in listing.get('WholeDisks', ()):
            try: infos[n] = said('/usr/sbin/diskutil', 'info', '-plist', n)
            except Refused: pass
        drives = drives_of(listing, infos, said('/usr/sbin/ioreg', '-a', '-r', '-l', '-c', 'IOBlockStorageDevice'), said('/usr/bin/hdiutil', 'info', '-plist'))
        if there <= set(infos) and all(d.image for d in drives if d.is_image): break
        time.sleep(1)
    return Machine(drives, of_path)


# ---- a disk opened
def unmount(d):
    """the volumes of the disk unmounted, refused when one stays"""
    r = subprocess.run(['/usr/sbin/diskutil', 'unmountDisk', d.name], stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    left = [n for n, at in read_machine().drives.get(d.name, d).volumes if at]
    if r.returncode or left: raise Refused('Not unmounted: %s (%s)' % (d.identifier, ', '.join(left) + ' in use' if left else r.stdout.strip().split('\n')[-1]))


def mount(d):
    """the volumes of the disk mounted again, as far as macOS knows them"""
    try: subprocess.run(['/usr/sbin/diskutil', 'mountDisk', d.name], stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=60)
    except subprocess.TimeoutExpired: pass         # the copy is complete all the same


def by_dialog(path, flags):
    """the file opened by authopen, which has the system ask for an administrator and hands over the open file through its output (SCM_RIGHTS)"""
    ours, its = socket.socketpair()
    with ours:
        try: p = subprocess.Popen([AUTHOPEN, '-stdoutpipe', '-o', str(flags), path], stdin=subprocess.DEVNULL, stdout=its, stderr=subprocess.PIPE, text=True, errors='replace')
        except OSError as e: raise Refused('Not opened: %s (%s: %s)' % (path, AUTHOPEN, e.strerror))
        finally: its.close()
        try:
            _, fds, _, _ = socket.recv_fds(ours, 1024, 1)
            why = p.communicate()[1].strip().split('\n')[-1]
        finally:
            if p.poll() is None: p.kill()
    if not fds: raise Refused('Not opened: %s (%s)' % (path, why or 'administrator rights not given'))
    os.set_inheritable(fds[0], False)
    return fds[0]


def open_drive(d, write):
    """the open file of the whole disk (its raw device), of the size expected; the system asks for an administrator when the user may not open it"""
    import fcntl
    path, flags = '/dev/r' + d.name, os.O_RDWR if write else os.O_RDONLY
    try: fd = os.open(path, flags)
    except PermissionError: fd = by_dialog(path, flags)
    except OSError as e: raise Refused('Not opened: %s (%s)' % (d.identifier, e.strerror))
    try:
        # sys/disk.h: DKIOCGETBLOCKSIZE _IOR('d', 24, uint32_t), DKIOCGETBLOCKCOUNT _IOR('d', 25, uint64_t)
        block = struct.unpack('=I', fcntl.ioctl(fd, 0x40046418, bytes(4)))[0]
        count = struct.unpack('=Q', fcntl.ioctl(fd, 0x40086419, bytes(8)))[0]
        if (block, block * count) != (d.block, d.size): raise Refused('Not opened: %s (%d bytes in blocks of %d now)' % (d.identifier, block * count, block))
        if os.fstat(fd).st_rdev != os.stat(path).st_rdev: raise Refused('Not opened: %s (another disk in its place)' % d.identifier)
    except OSError as e:
        os.close(fd)
        raise Refused('Not opened: %s (%s)' % (d.identifier, e.strerror))
    except BaseException:
        os.close(fd)
        raise
    return fd


def settle(fd):
    """what the drive holds back in its cache written out (sys/disk.h DKIOCSYNCHRONIZECACHE _IO('d', 22)); a drive without the command has none"""
    import fcntl
    try: fcntl.ioctl(fd, 0x20006416)
    except OSError: pass


if __name__ == '__main__':
    try: m = read_machine()
    except Refused as e: sys.exit(str(e))
    for d in destinations(m): print('\n  '.join(described(d)))
