#!/usr/bin/env python3
"""drivetest.py: hostdrives.py and blockcopy.py without a person, for test gui (run.py t_gui).

usage: <amitools venv>/bin/python -I tests/drivetest.py D [part...]      D: a folder in /private/tmp for its images; parts: rules, trials (default both), or
trials by name (TRIALS)

rules: what may be written to, the identifiers and the look-up, on made-up descriptions in the forms of diskutil, ioreg and hdiutil (recorded on macOS 27,
the names invented): nothing of this computer is asked.
trials: copies on images that it makes in D and attaches with "hdiutil attach -nomount". SAFETY: AOSMAC_DRIVES_ONLY is D in every process, so the tools offer
nothing else; before each trial the device is checked to be the one that hdiutil gives for the image made here (mine); only these are detached. No other disk
is written to, unmounted or ejected. The program that would ask for an administrator is replaced by one of this test.
Exit 1 with a line "Not ..." at the first failure; the last line says what was done."""
import atexit, contextlib, hashlib, io, os, plistlib, random, re, shutil, signal, struct, subprocess, sys, tempfile, time

HERE = os.path.dirname(os.path.abspath(__file__))
BOOT = os.path.dirname(HERE)
D = os.path.realpath(sys.argv[1]) if len(sys.argv) > 1 else sys.exit(__doc__)
os.makedirs(D, exist_ok=True)
os.environ['AOSMAC_DRIVES_ONLY'] = D
sys.path[:0] = [BOOT]
import amivol
import blockcopy as BC, formats, hfswrite, hostdrives as H, layout, mkimage as MK
from hosttool import Refused

COPY = [sys.executable, '-I', os.path.join(BOOT, 'blockcopy.py')]
MB = 1 << 20


def check(ok, text):
    if not ok: sys.exit(text)


def refused(call, *words):
    """call() is refused with a message that has the words"""
    try: call()
    except Refused as e:
        check(str(e).startswith('Not ') and all(w in str(e) for w in words), 'Not the reason: %s (wanted: %s)' % (e, ', '.join(words)))
        return str(e)
    sys.exit('Not refused: %s' % ', '.join(words))


# ---- made-up computers
class Made:
    """a computer in the forms of the system's commands"""

    def __init__(self): self.whole, self.entries, self.infos, self.tree, self.images, self.paths = [], [], {}, [], [], {}

    def disk(self, name, size, vendor='', model='', bus='USB', internal=False, removable=False, writable=True, block=512, virtual='Physical', parts=(), apfs=(), stores=(), image=None, image_rw=True, entry=None, tree=True):
        entry = entry or 4294970000 + 10 * len(self.whole)
        self.whole.append(name)
        e = {'DeviceIdentifier': name, 'Size': size, 'Content': 'GUID_partition_scheme', 'Partitions': [dict(DeviceIdentifier='%ss%d' % (name, i + 1), VolumeName=n, MountPoint=at) for i, (n, at) in enumerate(parts)]}
        if apfs: e['APFSVolumes'] = [dict(DeviceIdentifier='%ss%d' % (name, i + 1), VolumeName=n, MountPoint=at) for i, (n, at) in enumerate(apfs)]
        self.entries.append(e)
        i = dict(BusProtocol=bus, Internal=internal, RemovableMedia=removable, RemovableMediaOrExternalDevice=removable or not internal, MediaName=model, WritableMedia=writable, Writable=writable,
                 Size=size, TotalSize=size, DeviceBlockSize=block, VirtualOrPhysical=virtual, WholeDisk=True)
        if stores: i['APFSPhysicalStores'] = [{'APFSPhysicalStore': s} for s in stores]
        self.infos[name] = i
        media = {'IOObjectClass': 'IOMedia', 'BSD Name': name, 'Whole': True, 'IORegistryEntryID': entry, 'Size': size, 'IORegistryEntryChildren': []}
        if tree: self.tree.append({'IOObjectClass': 'IOBlockStorageServices', 'Device Characteristics': dict({'Product Name': model}, **({'Vendor Name': vendor} if vendor is not None else {})),
                                   'IORegistryEntryChildren': [{'IOObjectClass': 'IOBlockStorageDriver', 'IORegistryEntryChildren': [media]}]})
        if image: self.images.append({'image-path': image, 'writeable': image_rw, 'system-entities': [{'dev-entry': '/dev/' + name}, {'dev-entry': '/dev/%ss1' % name}]})
        return self

    def machine(self):
        """through a property list, as the commands write it"""
        listing, infos, tree, images = (plistlib.loads(plistlib.dumps(x)) for x in ({'WholeDisks': self.whole, 'AllDisksAndPartitions': self.entries}, self.infos, self.tree, {'images': self.images}))

        def of_path(p):
            hit = [k for k in self.paths if p == k or p.startswith(k.rstrip('/') + '/')]
            return self.paths[max(hit, key=len)] if hit else '/dev/disk3s5'
        return H.Machine(H.drives_of(listing, infos, tree, images), of_path)


def computer(d):
    """a Mac with its system in an APFS container on disk0, the project's volume in a mounted image that lies on the USB disk4, and one of each kind beside them"""
    files = {n: os.path.join(d, n) for n in ('project.sparsebundle', 'read only.hda', 'HD00_512.hda', 'ünlü disk.img')}
    for p in files.values(): open(p, 'w').close()
    m = Made()
    m.disk('disk0', 1000555581440, '', 'APPLE SSD AP1024R', 'Apple Fabric', True, block=4096)
    m.disk('disk1', 524288000, '', 'APPLE SSD AP1024R', 'Apple Fabric', True, virtual='Virtual', apfs=[('iSCPreboot', '/System/Volumes/iSCPreboot')], stores=['disk0s1'], tree=False)
    m.disk('disk3', 994662584320, '', 'APPLE SSD AP1024R', 'Apple Fabric', True, virtual='Virtual', apfs=[('System', '/'), ('Data', '/System/Volumes/Data'), ('VM', '/System/Volumes/VM')], stores=['disk0s2'], tree=False)
    m.disk('disk4', 4000787030016, 'ASMT', 'ASM236X NVME', parts=[('Archive', '/Volumes/Archive')])
    m.disk('disk5', 536870912000, 'Apple', 'Disk Image', H.IMAGE_BUS, False, True, virtual='Virtual', parts=[('EFI', '')], image=files['project.sparsebundle'])
    m.disk('disk6', 536661155840, 'Apple', 'Disk Image', H.IMAGE_BUS, False, True, virtual='Virtual', apfs=[('project', '/Volumes/project')], stores=['disk5s2'], tree=False)
    m.disk('disk7', 10056130560, 'HITACHI ', 'DK23AA-1 ', parts=[('Work', '/Volumes/Work'), ('Old', '')])
    m.disk('disk8', 31914983424, 'Apple', 'Built In SDXC Reader', 'Secure Digital', True, True, parts=[('CARD', '/Volumes/CARD')])
    m.disk('disk9', 681984000, 'MATSHITA', 'CD-ROM CR-8005', 'SCSI', False, True, False, 2048)
    m.disk('disk10', 262144000, 'Apple', 'Disk Image', H.IMAGE_BUS, False, True, virtual='Virtual', image=files['read only.hda'], image_rw=False)
    m.disk('disk11', 314572800, 'Apple', 'Disk Image', H.IMAGE_BUS, False, True, virtual='Virtual', image=files['HD00_512.hda'])
    m.disk('disk12', 2000398934016, None, '')
    m.disk('disk13', 500107862016, None, 'ST500DM002-1BD142', 'SATA', True)
    m.disk('disk14', 8000000000000, None, 'RAID', 'USB', virtual='Virtual', parts=[('Pool', '/Volumes/Pool')])
    m.disk('disk15', 1500301910016, 'Generic-', 'USB3.0 CRW-SD')
    m.disk('disk16', 0, 'Generic-', 'empty reader', removable=True)
    m.disk('disk17', 536870912, 'Apple', 'Disk Image', H.IMAGE_BUS, False, True, virtual='Virtual', image='ram://1048576')
    m.disk('disk18', 734003200, 'Apple', 'Disk Image', H.IMAGE_BUS, False, True, virtual='Virtual', image=files['ünlü disk.img'])
    m.disk('disk19', 256060514304, 'WD', 'My Passport', virtual='Physical')
    m.disk('disk20', 255851888640, 'WD', 'My Passport', virtual='Virtual', apfs=[('Photos', '/Volumes/Photos')], stores=['disk19s2'], tree=False)
    m.paths = {'/': '/dev/disk3s1s1', os.path.expanduser('~'): '/dev/disk3s5', H.HERE: '/dev/disk6s1', d: '/dev/disk3s5', files['project.sparsebundle']: '/dev/disk4s1',
               '/Volumes/Photos': '/dev/disk20s1', '/Volumes/Work': '/dev/disk7s1', '/Volumes/server': None}
    return m, files


def rules(d):
    only = os.environ.pop('AOSMAC_DRIVES_ONLY')
    n = 0
    made, files = computer(d)
    m = made.machine()
    names = lambda ds: [x.name for x in ds]
    check(H.under(m, 'disk6s1') == {'disk6', 'disk5', 'disk4'}, 'Not the disks under the volume of the project: %s' % sorted(H.under(m, 'disk6s1')))
    check(H.kept(m) >= {'disk0', 'disk1', 'disk3', 'disk4', 'disk5', 'disk6'}, 'Not kept: the disks of the system and the project (%s)' % sorted(H.kept(m)))
    offered = names(H.destinations(m))
    check(offered == ['disk7', 'disk8', 'disk11', 'disk12', 'disk15', 'disk18', 'disk19'], 'Not the disks that may be written to: %s' % offered)
    check(names(H.sources(m)) == ['disk4', 'disk5', 'disk7', 'disk8', 'disk9', 'disk10', 'disk11', 'disk12', 'disk13', 'disk15', 'disk17', 'disk18', 'disk19'], 'Not the disks that may be read: %s' % names(H.sources(m)))
    # each that is not offered is refused by name too, with its reason
    for name, why in (('disk0', 'in use'), ('disk3', 'made of other disks'), ('disk1', 'made of other disks'), ('disk4', 'in use'), ('disk5', 'in use'), ('disk6', 'made of other disks'), ('disk9', 'write-protected'),
                      ('disk10', 'read only'), ('disk13', 'inside the computer'), ('disk14', 'made of other disks'), ('disk16', 'no medium'), ('disk17', 'without a file'), ('disk20', 'made of'), ('disk99', 'not attached')):
        if name in ('disk0', 'disk4', 'disk5'): why = {'disk0': 'inside the computer'}.get(name, why)
        refused(lambda: H.find(m, name), name, why); n += 1
    refused(lambda: H.find(m, 'disk0', write=False), 'the disk that this computer starts from')
    # the source, by device, by the volume its file lies on, and as the file that is mounted
    for f in ('disk7', '/dev/disk7', '/Volumes/Work/x.img'): check('disk7' not in names(H.destinations(m, [f])), 'Offered: the disk of the source %s' % f)
    check('disk11' not in names(H.destinations(m, [files['HD00_512.hda']])), 'Offered: the source, which is mounted')
    check('disk19' not in names(H.destinations(m, ['/Volumes/Photos/x.img'])), 'Offered: the disk under the container of the source file')
    check(names(H.destinations(m, ['/Volumes/server/x.img'])) == offered, 'Not offered: the disks for a source on a network')
    # the identifiers
    ids = {x.name: x.identifier for x in m.drives.values() if x.identifier}
    want = {'disk4': 'ASMT_4TB', 'disk7': 'HITACHI_10GB', 'disk8': 'APPLE_32GB', 'disk9': 'MATSHITA_682MB', 'disk11': 'HD00_512_315MB', 'disk12': 'DISK_2TB', 'disk13': 'ST500DM002-1BD142_500GB', 'disk15': 'GENERIC_1.5TB',
            'disk18': 'UNLU_DISK_734MB', 'disk19': 'WD_256GB'}
    check({k: ids[k] for k in want} == want, 'Not the identifiers: %s' % ids)
    check(all(re.fullmatch(r'[A-Z0-9._-]+', i) for i in ids.values()), 'Not to be typed: %s' % sorted(ids.values()))
    for size, text in ((999499999, '999MB'), (999500000, '1GB'), (1e9, '1GB'), (31914983424, '32GB'), (999499999999, '999GB'), (999500000000, '1TB'), (1000204886016, '1TB'), (4e12, '4TB'), (1.5e12, '1.5TB')):
        check(H.size_text(int(size)) == text, 'Not %s: the size of %d bytes (%s)' % (text, size, H.size_text(int(size))))
    check([v for v, _ in m.drives['disk19'].volumes] == ['Photos'], 'Not shown: the volumes of the container on a disk')
    # two alike
    made.disk('disk21', 10056130560, 'Hitachi', 'DK23AA-1')
    two = made.machine()
    a, b = two.drives['disk7'], two.drives['disk21']
    check((a.identifier, b.identifier) == ('HITACHI_10GB_disk7', 'HITACHI_10GB_disk21'), 'Not told apart: two disks of one brand and size (%s, %s)' % (a.identifier, b.identifier))
    # the confirmation
    x = m.drives['disk7']
    H.confirmed(x, 'HITACHI_10GB')
    for t in ('', None, 'hitachi_10gb', 'HITACHI_10G', 'HITACHI_10GB ', ' HITACHI_10GB', 'HITACHI', 'WD_256GB', 'HITACHI_10GB_disk7', 'disk7'): refused(lambda: H.confirmed(x, t), 'disk7', 'HITACHI_10GB'); n += 1
    refused(lambda: H.confirmed(a, 'HITACHI_10GB'), 'HITACHI_10GB_disk7'); refused(lambda: H.confirmed(a, b.identifier))
    # another disk in between: every property that tells it, and none there
    H.again(m, x)
    for k, v in (('entry', 7), ('size', x.size + 512), ('block', 4096), ('vendor', 'IBM'), ('model', 'DJNA'), ('bus', 'SATA'), ('writable', False)):
        other = made.machine()
        setattr(other.drives['disk7'], k, v)
        refused(lambda: H.again(other, x), 'HITACHI_10GB', 'another disk in its place'); n += 1
    gone = made.machine(); del gone.drives['disk7']
    refused(lambda: H.again(gone, x), 'no longer attached')
    refused(lambda: H.find(m, 'disk7', entry=x.entry + 1), 'another disk since it was chosen')
    H.find(m, 'disk7', entry=x.entry)
    # the system started from it meanwhile
    moved = made.machine(); was = moved.of_path
    moved.of_path = lambda p: '/dev/disk7s1' if p == H.HERE else was(p)
    refused(lambda: H.again(moved, x), 'in use')
    # what cannot be found out: nothing is offered
    for change in (lambda q: q.paths.update({'/': '/dev/disk77s1'}), lambda q: q.images.pop(0), lambda q: q.paths.update({H.HERE: '/dev/disk14s1'}), lambda q: q.infos.pop('disk4')):
        q, _ = computer(d)
        change(q)
        refused(lambda: H.destinations(q.machine()), 'no hard drive is offered'); n += 1
    # a home folder on an external disk; a program on a network
    q, _ = computer(d); q.paths[os.path.expanduser('~')] = '/dev/disk7s1'
    check('disk7' not in names(H.destinations(q.machine())), 'Offered: the disk of the home folder')
    # the folder of the trials
    os.environ['AOSMAC_DRIVES_ONLY'] = d
    check(names(H.destinations(m)) == ['disk11', 'disk18'], 'Not only the images in the folder of AOSMAC_DRIVES_ONLY')
    os.environ['AOSMAC_DRIVES_ONLY'] = only
    return n


# ---- images attached
attached = {}                                      # device: the image file made here


def alone():
    """waits until no other run on this computer, of another work tree too, has images like these attached: two alike have other identifiers. Until the program ends. Then the
    images of a run that was cut off are detached (left_over); this one, ended by a signal, detaches its own (all_detached)"""
    import fcntl
    LOCK.append(open(os.path.join(tempfile.gettempdir(), 'aos68kmac-drivetest.lock'), 'w'))
    fcntl.flock(LOCK[-1], fcntl.LOCK_EX)
    for n in (signal.SIGTERM, signal.SIGHUP): signal.signal(n, lambda *_: sys.exit('Not ended: stopped by a signal'))
    left_over()


LOCK = []


def info():
    """{disk: image} of hdiutil; an image that is being attached or detached has no device for a moment"""
    r = subprocess.run(['hdiutil', 'info', '-plist'], stdout=subprocess.PIPE, check=True)
    return {H.whole(e['dev-entry']): i for i in plistlib.loads(r.stdout).get('images', ()) for e in i.get('system-entities', ()) if e.get('dev-entry')}


FOLDER = r'/private/tmp/aosmac-drives-[^/]+/'        # of the images that run.py's gui has attached


def left_over():
    """with the lock held no other run has an image attached: those in a folder of FOLDER but not in D are of one that was cut off. Told by the file's path alone, asked for again
    right before; the folder may be gone. How many were detached"""
    def cut(dev):
        path = (info().get(dev) or {}).get('image-path') or ''
        return re.match(FOLDER, path) and not H.inside(path, D)
    n = 0
    for dev in list(info()):
        if cut(dev) and subprocess.run(['hdiutil', 'detach', dev], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode == 0: n += 1
    return n


def mine(dev):
    """the device is the one that hdiutil gives for the image made here; else the test ends, before anything is tried on it"""
    path = attached.get(dev)
    for _ in range(20):                            # hdiutil leaves one out for a moment while others are attached and detached on this computer
        i = info().get(dev)
        if i or not path: break
        time.sleep(1)
    if not i or not path or not os.path.samefile(i['image-path'], path) or not H.inside(path, D): sys.exit('Not tried: %s is not the image %s of this test' % (dev, path))
    return dev


def attach(path, *more):
    check(os.path.realpath(path).startswith('/private/tmp/'), 'Not attached: %s (to be in /private/tmp: with images on a volume that is a mounted image itself, diskutil did not answer)' % path)
    r = subprocess.run(['hdiutil', 'attach', '-nomount', '-imagekey', 'diskimage-class=CRawDiskImage', *more, path], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    m = re.search(r'^/dev/(disk\d+)\s', r.stdout, re.M)
    check(r.returncode == 0 and m, 'Not attached: %s (%s)' % (path, r.stdout.strip()))
    attached[m.group(1)] = path
    return mine(m.group(1))


def detach(dev):
    mine(dev)
    for _ in range(10):
        if subprocess.run(['hdiutil', 'detach', dev], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode == 0: break
        time.sleep(1)
    else: sys.exit('Not detached: %s' % dev)
    return attached.pop(dev)


@atexit.register
def all_detached():
    for dev in list(attached):
        with contextlib.suppress(SystemExit, OSError, subprocess.SubprocessError, plistlib.InvalidFileException): detach(dev)


def filled(name, mb, seed=1, folder=None):
    """an image of random bytes"""
    p = os.path.join(folder or D, name)
    os.makedirs(os.path.dirname(p), exist_ok=True)
    with open(p, 'wb') as f: f.write(random.Random(seed).randbytes(mb * MB))
    return p


def data(p, n=None):
    with open(p, 'rb') as f: return f.read() if n is None else f.read(n)


def drive(dev):
    """the disk, once macOS has it in its list, with its image"""
    for _ in range(60):
        d = H.read_machine().drives.get(dev)
        if d and d.image: return d
        time.sleep(1)
    sys.exit('Not in the list of the disks after 60 s: %s' % dev)


def ident(dev): return drive(dev).identifier


def run(source, to, *more, end=None):
    """blockcopy.py as a program; end: SIGTERM after the output line that begins so. (exit status, output)"""
    for x in (source, to):
        if BC.is_disk(x): mine(H.whole(x))
    p = subprocess.Popen(COPY + ['--from', source, '--to', to, *more], stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    out = []
    for l in p.stdout:
        out.append(l)
        if end and l.startswith(end): p.send_signal(signal.SIGTERM); end = None
    return p.wait(), ''.join(out)


def inside(source, to, *words, **k):
    """blockcopy.copy in this process, where a step is replaced: what it says at its end"""
    for x in (source, to):
        if BC.is_disk(x): mine(H.whole(x))
    out = io.StringIO()
    with contextlib.redirect_stdout(out):
        try: BC.copy(source, to, **k); said = 'done'
        except (Refused, BC.Incomplete) as e: said = '%s: %s' % (type(e).__name__, e)
    check(all(w in said for w in words), 'Not as expected: %s (wanted: %s)' % (said, ', '.join(words)))
    return said


@contextlib.contextmanager
def replaced(of, name, what):
    was = getattr(of, name)
    setattr(of, name, what)
    try: yield was
    finally: setattr(of, name, was)


def written(rc, out, dst, want, before):
    """the copy ended well: the destination has the source at its start and its own bytes after it"""
    check(rc == 0 and 'Written and compared: ' in out, 'Not copied: exit %d (%s)' % (rc, out.strip()[-400:]))
    got = data(dst)
    check(got[:len(want)] == want, 'Not the bytes of the source: %s' % dst)
    check(got[len(want):] == before[len(want):], 'Not left as it was: the rest of %s' % dst)


def copies():
    """each source to each destination"""
    src = filled('source.hda', 7, 2)
    want, n = data(src), 0
    packs = [src]
    for e in ('.img', '.img.gz', '.img.zip', '.img.xz'):
        packs.append(os.path.join(D, 'source' + e))
        formats.pack(src, packs[-1], packs[-1])
    s = attach(filled('mounted.hda', 9, 3))
    small, big = data(attached[s]), None
    for mb in (9, 12):                             # of the size of the mounted source and larger
        p = filled('to%d.hda' % mb, mb, 4)
        was, dev = data(p), attach(p)
        for f in packs:
            rc, out = run(f, dev, '--identifier', ident(dev))
            written(rc, out, p, want, was); n += 1
        rc, out = run('/dev/' + s, dev, '--identifier', ident(dev))
        written(rc, out, p, small, was); n += 1
        detach(dev)
    folder = os.path.join(D, 'files')
    os.makedirs(folder, exist_ok=True)
    for e in ('.hda', '.img.gz', '.img.zip', '.img.xz'):
        p = os.path.join(folder, 'new' + e)
        rc, out = run(s, p)
        with formats.unpacked(p) as f: got = f.read()
        check(rc == 0 and got == small, 'Not the bytes of the mounted image: %s (exit %d, %s)' % (p, rc, out[-300:])); n += 1
    rc, out = run(s, folder)
    check(rc == 0 and data(os.path.join(folder, 'MOUNTED_9MB.img')) == small, 'Not named after the disk: the image in a folder (%s)' % out[-300:])
    # the source's own file, and one that is compressed and damaged
    refused(lambda: BC.copy(mine(s), attached[s]), 'mounted as')
    p = os.path.join(D, 'cut.img.gz')
    with open(p, 'wb') as f: f.write(data(packs[2])[:-2000])
    dst = attach(filled('to.hda', 9, 5)); was = data(attached[dst])
    refused(lambda: BC.copy(p, mine(dst), ident(dst)), 'Not read: ')
    check(data(attached[dst]) == was, 'Written to: the disk, from a damaged file')
    detach(dst); detach(s)
    check(data(os.path.join(D, 'mounted.hda')) == small, 'Written to: the source')
    return n


def held():
    """nothing is written without the identifier, to another disk than the chosen one, to one too small or one that is not offered"""
    src, n = filled('source.hda', 7, 2), 0
    a, b = attach(filled('like.hda', 8, 6, os.path.join(D, 'a'))), attach(filled('like.hda', 8, 7, os.path.join(D, 'b')))
    other, tiny = attach(filled('other.hda', 9, 8)), attach(filled('tiny.hda', 6, 9))
    was = {x: data(attached[x]) for x in (a, b, other, tiny)}
    ia, ib, io_, it = ident(a), ident(b), ident(other), ident(tiny)
    check((ia, ib, io_) == ('LIKE_8MB_' + a, 'LIKE_8MB_' + b, 'OTHER_9MB'), 'Not told apart: two like images (%s, %s, %s)' % (ia, ib, io_))
    for text in ([], ['--identifier', ''], ['--identifier', 'LIKE_8MB'], ['--identifier', ib], ['--identifier', io_], ['--identifier', ia.lower()], ['--identifier', ia + ' ']):
        rc, out = run(src, a, *text)
        check(rc == 1 and 'Not written: ' in out and 'the identifier given is' in out, 'Not refused: %s for %s (exit %d, %s)' % (text, ia, rc, out[-300:])); n += 1
    rc, out = run(src, tiny, '--identifier', it)
    check(rc == 1 and '6291456 bytes' in out, 'Not refused: a disk smaller than the source (exit %d, %s)' % (rc, out[-300:])); n += 1
    rc, out = run(other, a, '--identifier', ia)
    check(rc == 1 and '8388608 bytes' in out, 'Not refused: a disk smaller than the disk read (exit %d, %s)' % (rc, out[-300:])); n += 1
    rc, out = run(a, a, '--identifier', ia)
    check(rc == 1 and 'in use' in out, 'Not refused: the source as the destination (exit %d, %s)' % (rc, out[-300:])); n += 1
    rc, out = run(attached[a], a, '--identifier', ia)
    check(rc == 1 and 'in use' in out, 'Not refused: the file that is mounted (exit %d, %s)' % (rc, out[-300:])); n += 1
    entry = drive(a).entry
    rc, out = run(src, a, '--identifier', ia, '--entry', str(entry + 1))
    check(rc == 1 and 'another disk since it was chosen' in out, 'Not refused: a disk attached since (exit %d, %s)' % (rc, out[-300:])); n += 1

    # another one in its place: right before the volumes are unmounted, and while the right to open it is given
    def swap(*_):
        path = detach(other)
        new = attach(filled('swapped.hda', 9, 10))
        check(new == other, 'Not tried: another image in its place (%s, %s)' % (new, other))
        was['swapped'] = data(attached[new])
        return path
    real, opened = H.unmount, H.open_drive
    with replaced(H, 'unmount', lambda d: (swap(), real(d))): inside(src, other, 'Refused', 'another disk in its place', identifier=io_)
    check(data(attached[other]) == was['swapped'], 'Written to: the disk put in the place of the chosen one'); n += 1
    path = detach(other); back = attach(os.path.join(D, 'other.hda'))
    check(back == other, 'Not tried: the first image in its place again')

    def late(d, write):
        fd = opened(d, write)
        made = H.read_machine
        def read(): m = made(); m.drives[d.name].entry += 1; return m
        H.read_machine = read
        return fd
    made = H.read_machine
    try:
        with replaced(H, 'open_drive', late): inside(src, other, 'Refused', 'another disk in its place', identifier=io_)
    finally: H.read_machine = made
    n += 1
    for x in (a, b, other, tiny): check(data(attached[x]) == was[x], 'Written to: %s' % attached[x])
    detach(tiny)
    # read only: neither offered nor written
    for x in (a, b, other): detach(x)
    p = os.path.join(D, 'other.hda')
    x = attach(p, '-readonly')
    rc, out = run(src, x, '--identifier', ident(x))
    check(rc == 1 and 'read only' in out and data(p) == was[other], 'Not refused: an image mounted read only (exit %d, %s)' % (rc, out[-300:])); n += 1
    detach(x)
    r = subprocess.run(COPY + ['--from', src, '--to', os.path.join(D, 'x.img')], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    check(r.returncode == 1 and 'to a disk only' in r.stdout, 'Not refused: a file to a file'); n += 1
    return n


def broken():
    """a copy that ends in the middle, and one that cannot be written, read or compared at one block"""
    src = filled('large.hda', 300, 11)
    dev = attach(filled('to.hda', 301, 12))
    name = ident(dev)
    rc, out = run(src, dev, '--identifier', name, end='Progress: ')
    check(rc == BC.INCOMPLETE and re.search(r'^Not complete: %s \(%s\) \(.*ended at block \d+ of 614400\)$' % (name, dev), out, re.M), 'Not told: a copy that was ended (exit %d, %s)' % (rc, out[-300:]))
    detach(dev)
    src, p = filled('source.hda', 7, 2), filled('to.hda', 8, 12)
    dev = attach(p)
    name, bad = ident(dev), 5000
    write, read, real = os.pwrite, os.pread, {}

    def no_write(fd, d, at):
        if at <= bad * 512 < at + len(d): raise OSError(5, 'Input/output error')
        return write(fd, d, at)
    with replaced(os, 'pwrite', no_write): inside(src, dev, 'Incomplete', name, 'block %d not written: Input/output error' % bad, identifier=name)

    def no_read(fd, n, at):
        if at <= bad * 512 < at + n: raise OSError(5, 'Input/output error')
        return read(fd, n, at)
    with replaced(os, 'pread', no_read): inside(src, dev, 'Incomplete', name, 'block %d not read back: Input/output error' % bad, identifier=name)

    def other(fd, n, at):
        d = read(fd, n, at)
        k = bad * 512 + 100 - at
        return d[:k] + bytes([d[k] ^ 1]) + d[k + 1:] if 0 <= k < n else d
    with replaced(os, 'pread', other): inside(src, dev, 'Incomplete', name, 'block %d read back with other contents' % bad, identifier=name)
    s = attach(filled('mounted.hda', 7, 3))
    was = data(p)
    with replaced(os, 'pread', no_read): inside(s, dev, 'Incomplete', name, 'block %d of the source not read: Input/output error' % bad, identifier=name)
    new = os.path.join(D, 'files', 'broken.img')
    with replaced(os, 'pread', no_read): inside(s, new, 'Refused', 'block %d of the source not read' % bad)
    check(not os.path.exists(new) and not [f for f in os.listdir(os.path.dirname(new)) if f.startswith('.')], 'Not removed: the image file of a copy that failed')
    detach(s); detach(dev)
    return 6


def dialog():
    """the way of authopen: the program of this test hands over the open file as authopen does, or refuses"""
    src, p = filled('source.hda', 7, 2), filled('to.hda', 8, 13)
    was, dev = data(p), attach(p)
    helper, log = os.path.join(D, 'authopen'), os.path.join(D, 'authopen.txt')
    if os.path.exists(log + '.no'): os.remove(log + '.no')          # of an earlier run in the same drawer
    with open(helper, 'w') as f:
        f.write('#!%s -I\nimport os, socket, sys\nopen(%r, "w").write(repr(sys.argv[1:]))\ns = socket.socket(fileno=os.dup(1))\n'
                'if os.path.exists(%r): sys.stderr.write("cancelled\\n"); sys.exit(1)\nfd = os.open(sys.argv[4], int(sys.argv[3]))\nsocket.send_fds(s, [b"\\0"], [fd])\n' % (sys.executable, log, log + '.no'))
    os.chmod(helper, 0o755)
    opened = os.open

    def not_mine(path, flags, *a, **k):
        if path == '/dev/r' + dev: raise PermissionError(13, 'Permission denied')
        return opened(path, flags, *a, **k)
    with replaced(H, 'AUTHOPEN', helper), replaced(os, 'open', not_mine):
        inside(src, dev, 'done', identifier=ident(dev))
        check(data(log).decode() == repr(['-stdoutpipe', '-o', str(os.O_RDWR), '/dev/r' + dev]), 'Not the call of authopen: %s' % data(log))
        check(data(p)[:7 * MB] == data(src) and data(p)[7 * MB:] == was[7 * MB:], 'Not written: the disk through the file handed over')
        was = data(p)
        open(log + '.no', 'w').close()
        inside(filled('source.hda', 7, 14), dev, 'Refused', 'Not opened', 'cancelled', identifier=ident(dev))
        check(data(p) == was, 'Written to: the disk without the right to it')
    detach(dev)
    return 2


def mounts():
    """a disk with a mounted volume, as the destination and as the source: unmounted for the copy; the source's mounted again is macOS's affair. With the image and
    the mount point on a volume that is a mounted image itself, diskutil(8) did not answer any program for minutes (twice, 2026-12-21): not tried there; nor in /private/var, where a mounted volume counts as the system's"""
    check(os.stat(D).st_dev == os.stat(tempfile.gettempdir()).st_dev and not os.path.realpath(D).startswith('/private/var/'), 'Not tried: a volume mounted in %s (to be a folder in /private/tmp)' % D)
    p = os.path.join(D, 'mount.img')
    if os.path.exists(p): os.remove(p)
    with open(p, 'wb') as f: f.truncate(12 * MB)
    dev, at = attach(p), os.path.join(D, 'mnt')
    os.makedirs(at, exist_ok=True)
    r = subprocess.run(['/sbin/newfs_hfs', '-v', 'TRIAL', '/dev/r' + mine(dev)], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    check(r.returncode == 0, 'Not formatted: the image of this test (%s)' % r.stdout[-200:])
    detach(dev); dev = attach(p)
    r = subprocess.run(['/usr/sbin/diskutil', 'mount', '-mountPoint', at, mine(dev)], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=300)
    check(r.returncode == 0 and os.path.ismount(at), 'Not mounted: the volume of this test (%s)' % r.stdout[-200:])
    check('TRIAL' in '\n'.join(H.described(drive(dev))), 'Not shown: the volume that is erased')
    src = filled('source.hda', 7, 2)
    rc, out = run(src, dev, '--identifier', ident(dev))
    check(rc == 0 and not os.path.ismount(at) and data(p)[:7 * MB] == data(src), 'Not unmounted and written: a disk with a mounted volume (exit %d, %s)' % (rc, out[-300:]))
    detach(dev)
    return 1


def entries(d):
    head = data(d, 64 * 512)
    return struct.unpack_from('>I', head, 4)[0], BC.partitions(head)


def ours():
    """an image of this project on larger disks: the descriptor map and the last partition reach to the end; another image stays as it is"""
    n = 0
    mac = bytearray(2 * MB)
    mac[:512] = MK.ddm(0)
    for i, (typ, first, blocks) in enumerate(((b'Apple_partition_map', 1, 63), (b'Apple_Driver', 64, 32), (b'Apple_HFS', 96, 1000), (b'AOS31_Payload', 1096, 1000))):
        mac[(1 + i) * 512:(2 + i) * 512] = MK.pm_entry(first, blocks, b'x', typ, 0x33, 4)
    wb = os.path.join(D, 'wb.hdf')
    amivol.empty(wb, 'Workbench', 6)
    with amivol.Volume(wb) as v:
        v.makedir('S')
        v.write('S/Startup-Sequence', b'Echo\n' * 1000); v.protect('S/Startup-Sequence', 64)
    work, hfs = os.path.join(D, 'work.hdf'), os.path.join(D, 'mac.hfs')
    amivol.empty(work, 'Work', 4)
    layout.mac_volume(hfs, 'Mac', 4)
    full = os.path.join(D, 'full.hfs')
    with open(full, 'wb') as f: f.write(hfswrite.volume(4 * 2048, b'Full', [hfswrite.File(b'a', b'b')]))
    P = layout.Part
    cases = (('Workbench last', [P('Workbench', 'Workbench 3.1', 100, 6)], [wb], 'grown'), ('Work last', [P('Workbench', 'Workbench 3.1', 100, 6), P('Work', 'Work', None, 4)], [wb, work], 'grown'),
             ('Mac last', [P('Workbench', 'Workbench 3.1', 100, 6), P('Mac', 'Mac', None, 4, mac=True)], [wb, hfs], 'grown'), ('Mac with files last', [P('Workbench', 'Workbench 3.1', 100, 6), P('Full', 'Full', None, 4, mac=True)], [wb, full], 'kept'))
    for name, parts, vols, want in cases:
        img = os.path.join(D, 'ours.hda')
        layout.write_drive(img, mac, 2, parts, vols, 2 + sum(p.mb for p in parts) + 1)
        packed = img + '.gz'; formats.pack(img, packed, packed)
        for f in (img, packed):
            p = filled('to.hda', 40, 15); dev = attach(p)
            rc, out = run(f, dev, '--identifier', ident(dev))
            check(rc == 0, 'Not copied: %s (exit %d, %s)' % (name, rc, out[-300:]))
            detach(dev)
            count, got = entries(p)
            check(count == 40 * 2048, 'Not the size of the disk: sbBlkCount %d, %s' % (count, name))
            last, was = got[-1], entries(img)[1][-1]
            if want == 'kept':
                check(got == entries(img)[1] and 'a Mac volume with files' in out and data(p)[last[3] * 512:(last[3] + last[4]) * 512] == data(full), 'Not left as it is: %s (%s)' % (name, out[-300:]))
            else:
                check(got[:-1] == entries(img)[1][:-1] and last[3] == was[3] and last[3] + last[4] == 40 * 2048 and 'Fitted to the hard drive' in out, 'Not to the end of the disk: %s (%s)' % (name, got))
                vol = os.path.join(D, 'last.hdf')
                with open(p, 'rb') as s, open(vol, 'wb') as t: s.seek(last[3] * 512); t.write(s.read(last[4] * 512))
                if name == 'Mac last': check(data(vol) == bytes(hfswrite.volume(last[4], b'Mac', [], struct.unpack_from('>I', data(hfs, 1100), 1026)[0])), 'Not an empty Mac volume of the size: %s' % name)
                else:
                    with amivol.Volume(vol, read_only=True) as v:
                        files = [(x, v.read(x), v.protection(x)) for x in v.files()]
                        check(files == ([('S/Startup-Sequence', b'Echo\n' * 1000, 64)] if name == 'Workbench last' else []) and str(v.vol.get_volume_name()) == parts[-1].name, 'Not its files: %s (%s)' % (name, [x[0] for x in files]))
            first = got[4][3] * 512
            if len(parts) > 1: check(data(p)[first:first + 6 * MB] == data(wb), 'Not left as it is: the first partition, %s' % name)
            n += 1
    # of the same size: the same bytes
    p = filled('to.hda', os.path.getsize(img) // MB, 15); dev = attach(p)
    rc, out = run(img, dev, '--identifier', ident(dev))
    check(rc == 0 and data(p) == data(img), 'Not the same bytes: an image of this project on a disk of its size (%s)' % out[-300:])
    detach(dev)
    # 4 GB: no partition beyond
    check(BC.grown(100 * 2048, 2048, 8000 * 2048) == 3995 * 2048 and BC.grown(100 * 2048, 2048, 200 * 2048 + 100) == 100 * 2048 and BC.grown(100 * 2048, 2048, 101 * 2048) == 2048, 'Not below 4 GB and in whole MB: the partition on a larger disk')
    return n + 1


def missing():
    """a disk that diskutil leaves out of its list once, has no information for once, or whose image hdiutil leaves out once: there all the same"""
    dev, real, n = attach(filled('to.hda', 8, 12)), H.said, 0
    drive(dev)
    for tool, word in (('diskutil', 'list'), ('diskutil', 'info'), ('hdiutil', 'info')):
        left = [1]

        def said(*cmd):
            got = real(*cmd)
            if not left or os.path.basename(cmd[0]) != tool or cmd[1] != word or word == 'info' and tool == 'diskutil' and cmd[-1] != dev: return got
            left.pop()
            if tool == 'hdiutil': return dict(got, images=[])
            if word == 'info': raise Refused('Not read: %s' % dev)
            return dict(got, WholeDisks=[x for x in got['WholeDisks'] if x != dev])
        with replaced(H, 'said', said): d = H.read_machine().drives.get(dev)
        check(not left and d and d.image and d.identifier == ident(dev), 'Not there: a disk that %s %s left out once' % (tool, word))
        n += 1
    detach(dev)
    return n


def cut_off():
    """an image of a run that was cut off, its folder gone: detached by left_over; one of this run stays"""
    check(re.match(FOLDER, D + '/'), 'Not tried: %s is not named as the folders of test gui' % D)
    here, old = attach(filled('to.hda', 8, 12)), os.path.realpath(tempfile.mkdtemp(prefix='aosmac-drives-', dir='/private/tmp'))
    p = filled('left.hda', 3, 2, old)
    try: r = subprocess.run(['hdiutil', 'attach', '-nomount', '-imagekey', 'diskimage-class=CRawDiskImage', p], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    finally: shutil.rmtree(old)
    there = lambda: [d for d, i in info().items() if i.get('image-path') == p]
    check(r.returncode == 0 and there(), 'Not attached: %s (%s)' % (p, r.stdout.strip()))
    check(left_over() == 1 and not there(), 'Not detached: the image of a run that was cut off (%s)' % p)
    mine(here)
    detach(here)
    return 1


TRIALS = ((cut_off, '%d of a run cut off detached'), (copies, '%d copies equal'), (held, '%d refused without a byte written'), (broken, '%d broken copies told by their block'), (dialog, '%d by the way of authopen'),
          (missing, '%d left out once'), (mounts, '%d with a mounted volume'), (ours, '%d fitted'))


def main():
    parts = sys.argv[2:] or ['rules', 'trials']
    said = []
    if 'rules' in parts:
        d = os.path.join(D, 'rules')
        os.makedirs(d, exist_ok=True)
        said.append('%d refusals on made-up computers' % rules(d))
    if parts != ['rules']: alone()
    for call, text in TRIALS:
        if 'trials' not in parts and call.__name__ not in parts: continue
        check(sys.platform == 'darwin', 'Not tried: hdiutil is on macOS only')
        said.append(text % call())
    for n in os.listdir(D):
        if n.endswith(('.hda', '.img', '.hdf', '.hfs', '.gz', '.zip', '.xz')): os.remove(os.path.join(D, n))
    print('drives: ' + ', '.join(said))


if __name__ == '__main__': main()
