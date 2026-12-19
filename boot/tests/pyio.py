#!/usr/bin/env python3
"""pyio.py --hdf <hdf> [part ...]: the image build's writes done in Python (PLAN.md "Preview release" step 3)
against the host programs they replace. Parts (every part when none is named):

  install  amiga/install.py, p96/install.py and cdfs/install.py, run as mkcd.py add_tools runs them
           (diskimage/install.py left out), on two copies of each volume: <hdf> and, when it is there, the
           wb31.hdf beside it (the test volume before p96/install.py: the first install's paths). A: the
           scripts' command lines, amitools inside the script's process (../amivol.py), started by the
           python3 of /usr/bin with PATH=/usr/bin:/bin and XDFTOOL, ICONTOOL naming a missing file. B: the
           scripts' install() with every operation run by this host's xdftool and icontool (Xdf below), as
           the scripts wrote before. Checks: A and B hold the same files byte for byte (every file and
           drawer, its protection bits and comment) and the same number of free blocks; a block of A that
           differs from B's is a header block (root, drawer or file) and differs only in its dates and
           checksum; xdftool fsck finds no error on A.
  hfs      the HFS volume of the boot disk, written by ../hfswrite.py (mkimage.py hfs_volume; A) against the
           same files written by hfsutils' hformat, hcopy -r and hattrib as mkimage.py did before (B), the
           boot blocks and "Loader" of out/HD00_512.hda. Checks: fsck_hfs -n finds the HFS partition of
           out/HD00_512.hda and A clean (fsck below); hls -a -l -i (hfsutils) lists the same files, IDs,
           types, creators, flags and sizes on the partition, A and B; hcopy -r reads every file of A back
           as written; A and B differ only in the master directory block, its copy and the catalog B-tree
           (file data, bitmap and extents tree equal); the catalog's nodes are 512 bytes; "Loader" one
           extent holding stage 2; the report table block of A, of B and of the image (its words 0-5 and
           the file entries) equal. fsck: this host's /sbin/fsck_hfs on the volume attached without mounting;
           when it dies by a signal (macOS 27.0.1's hfs-751 on every HFS volume holding a file:
           /Volumes/osport/common/docs/Notes.md), fsck.hfs on PATH, else fsck.hfs of Ubuntu 24.04's
           hfsprogs (Apple's fsck_hfs 540.1, ported) in a container (docker; image FSCK_IMAGE, built once).

Needs what the scripts install: make shutdown floppy p96 macfs (tests/run.py builds them); hfs: make
(out/HD00_512.hda) and hfsutils. One line per check; exit 0 when every check passes, else 1."""
import argparse, hashlib, importlib.util, os, re, shutil, struct, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
BOOT = os.path.dirname(HERE)
sys.path.append(BOOT)
import amivol                    # starts this script again under the venv's python when amitools is missing
import mkimage as MK
import hfswrite as HW

OUT = os.path.join(BOOT, 'out')
XDF = os.path.join(amivol.VENV, 'bin', 'xdftool')
ICONTOOL = os.path.join(amivol.VENV, 'bin', 'icontool')
BS = 512


def load(rel):
    """an install script as a module (its main() is not run)"""
    spec = importlib.util.spec_from_file_location('inst_' + rel.split('/')[0], os.path.join(BOOT, rel))
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m


class Xdf:
    """amivol.Volume's operations, each one an xdftool or icontool run, as the install scripts did them"""

    def __init__(self, image):
        self.image, self.t = image, tempfile.mkdtemp(prefix='pyio')

    def close(self):
        shutil.rmtree(self.t)

    def _x(self, *a):
        return subprocess.run([XDF, self.image] + list(a), capture_output=True, text=True)

    def exists(self, path):
        return self._x('list', path).returncode == 0

    def read(self, path):
        p = os.path.join(self.t, 'read')
        r = self._x('read', path, p)
        if r.returncode: raise amivol.VolError('xdftool read %s: %s%s' % (path, r.stdout, r.stderr))
        data = open(p, 'rb').read()
        os.remove(p)
        return data

    def write(self, path, data):
        p = os.path.join(self.t, os.path.basename(path))
        open(p, 'wb').write(data)
        r = self._x('write', p, path)
        os.remove(p)
        if r.returncode: raise amivol.VolError('xdftool write %s: %s%s' % (path, r.stdout, r.stderr))

    def delete(self, path):
        return self._x('delete', path).returncode == 0

    def makedir(self, path):
        return self._x('makedir', path).returncode == 0

    def replace(self, path, data):
        bits = re.search(r' ([-hsparwed]{8}) ', self._x('list', path).stdout) if self.exists(path) else None
        self.delete(path)
        self.write(path, data)
        if bits: self._x('protect', path, bits.group(1).replace('-', '') or '-')

    def delete_tooltype(self, data, key):
        p = os.path.join(self.t, 'icon.info')
        open(p, 'wb').write(data)
        subprocess.run([ICONTOOL, '--delete', key, p], check=True, capture_output=True)
        data = open(p, 'rb').read()
        os.remove(p)
        return data


def tree(image):
    """{path: (kind, protect, comment, sha256 of the data)} of every file and drawer, and the free blocks"""
    res = {}
    with amivol.Volume(image) as v:
        def walk(d):
            for n in d.get_entries():
                mi = n.get_meta_info()
                path = n.get_node_path_name().get_unicode()
                if n.is_dir():
                    res[path] = ('dir', mi.get_protect(), mi.get_comment().get_unicode(), '')
                    walk(n)
                else:
                    res[path] = ('file', mi.get_protect(), mi.get_comment().get_unicode(),
                                 hashlib.sha256(n.get_file_data()).hexdigest())
        walk(v.vol.get_root_dir())
        return res, v.vol.get_free_blocks()


def date_only(a, b):
    """True when two 512-byte blocks are header blocks (T_HEADER 2; ST_ROOT 1, ST_USERDIR 2, ST_FILE -3)
    that differ only in their dates and checksum (amitools fs/block: the checksum at long 5; the
    modification date at longs 105-107 of 128; the root's disk change and creation dates at 118-123)"""
    la, lb = struct.unpack('>128i', a), struct.unpack('>128i', b)
    if la[0] != 2 or la[127] not in (1, 2, -3): return False
    skip = {5, 105, 106, 107} | (set(range(118, 124)) if la[127] == 1 else set())
    return all(la[i] == lb[i] for i in range(128) if i not in skip)


def blocks(a, b):
    """(blocks that differ, of them those that differ in more than dates and checksum)"""
    diff = bad = 0
    with open(a, 'rb') as fa, open(b, 'rb') as fb:
        while True:
            x, y = fa.read(1 << 20), fb.read(1 << 20)
            if not x and not y: break
            if x == y: continue
            for o in range(0, max(len(x), len(y)), BS):
                p, q = x[o:o + BS], y[o:o + BS]
                if p != q:
                    diff += 1
                    if len(p) != BS or len(q) != BS or not date_only(p, q): bad += 1
    return diff, bad


def clone(src, dst):
    if os.path.exists(dst): os.remove(dst)
    if subprocess.run(['cp', '-c', src, dst], stderr=subprocess.DEVNULL).returncode:
        shutil.copyfile(src, dst)


def part_install(args, d, check):
    card = os.path.join(OUT, 'p96', 'Mac.card')
    handler = os.path.join(OUT, 'macfs', 'MacFileSystem')
    for f in (card, handler, os.path.join(OUT, 'ShutDown')):
        if not os.path.exists(f): sys.exit('Not found: %s (make shutdown floppy p96 macfs)' % f)
    vols = [args.hdf]
    wb31 = os.path.join(os.path.dirname(os.path.abspath(args.hdf)), 'wb31.hdf')
    if os.path.exists(wb31) and os.path.abspath(wb31) != os.path.abspath(args.hdf): vols.append(wb31)
    env = {'PATH': '/usr/bin:/bin', 'HOME': os.environ.get('HOME', '/'), 'XDFTOOL': '/nonexistent/xdftool',
           'ICONTOOL': '/nonexistent/icontool', 'MAC_CARD': card}
    for name in ('xdftool', 'icontool'):
        check(not shutil.which(name, path=env['PATH']), '%s not on the scripts\' PATH (%s)' % (name, env['PATH']))
    p96, amiga, cdfs = load('p96/install.py'), load('amiga/install.py'), load('cdfs/install.py')
    for src in vols:
        tag = os.path.basename(src)
        a, b = os.path.join(d, 'A-' + tag), os.path.join(d, 'B-' + tag)
        clone(src, a); clone(src, b)
        log = []
        for cmd in (['p96/install.py', a], ['amiga/install.py', a], ['cdfs/install.py', a, '--handler', handler]):
            r = subprocess.run(['/usr/bin/python3', '-I', os.path.join(BOOT, cmd[0])] + cmd[1:], env=env,
                               capture_output=True, text=True)
            log.append(r.stdout)
            check(r.returncode == 0, '%s: %s, exit %d%s' % (tag, cmd[0], r.returncode,
                                                             '' if r.returncode == 0 else ' (%s)' % (r.stdout + r.stderr).strip()[-300:]))
        x = Xdf(b)
        try:
            out = sys.stdout
            sys.stdout = open(os.devnull, 'w')
            try:
                p96.install(x, card=card)
                amiga.install(x)
                cdfs.install(x, handler)
            finally:
                sys.stdout.close(); sys.stdout = out
        finally:
            x.close()
        written = [l.strip() for l in ''.join(log).splitlines() if l.startswith('  ')]
        ta, fa = tree(a)
        tb, fb = tree(b)
        same = sorted(p for p in set(ta) | set(tb) if ta.get(p) != tb.get(p))
        check(not same, '%s: %d files and drawers, the %d written by the scripts among them, the same on A and B%s'
              % (tag, len(ta), len(written), '' if not same else ' (differ: %s)' % ', '.join(same[:8])))
        names = {p.lower() for p in ta}                  # names on the volume are case-insensitive
        missing = [w for w in written if w.lower() not in names]
        check(not missing, '%s: every file the scripts name is on the volume%s'
              % (tag, '' if not missing else ' (not: %s)' % ', '.join(missing[:8])))
        check(fa == fb, '%s: free blocks A %d, B %d' % (tag, fa, fb))
        diff, bad = blocks(a, b)
        check(bad == 0, '%s: %d blocks differ between A and B, %d of them in more than dates and checksum'
              % (tag, diff, bad))
        r = subprocess.run([XDF, a, 'fsck'], capture_output=True, text=True)
        check(r.returncode == 0, '%s: xdftool fsck on A, exit %d%s' % (tag, r.returncode,
                                                                    '' if r.returncode == 0 else ' (%s)' % (r.stdout + r.stderr).strip()[-300:]))
        if not args.keep:
            os.remove(a); os.remove(b)


FSCK_IMAGE = 'aosmac-fsckhfs:ubuntu24.04'


def fsck(img):
    """(clean, the checker, its report) of fsck_hfs -n on the HFS volume image img (see the docstring)"""
    r = subprocess.run(['hdiutil', 'attach', '-nomount', '-imagekey', 'diskimage-class=CRawDiskImage', img],
                       capture_output=True, text=True) if shutil.which('hdiutil') else None
    m = r and re.search(r'^(/dev/disk\d+)', r.stdout, re.M)  # macOS 27's hdiutil puts a warning first
    if m:
        try:
            f = subprocess.run(['/sbin/fsck_hfs', '-fn', m.group(1)], capture_output=True, text=True)
        finally:
            subprocess.run(['hdiutil', 'detach', m.group(1)], capture_output=True)
        if f.returncode >= 0:
            return f.returncode == 0 and 'appears to be OK' in f.stdout, '/sbin/fsck_hfs', f.stdout
    if shutil.which('fsck.hfs'):
        f = subprocess.run(['fsck.hfs', '-fn', img], capture_output=True, text=True)
        return f.returncode == 0 and 'appears to be OK' in f.stdout, 'fsck.hfs', f.stdout + f.stderr
    if not shutil.which('docker'):
        return False, 'none (fsck_hfs %s, no fsck.hfs, no docker)' % ('died' if m else 'not run'), ''
    if subprocess.run(['docker', 'image', 'inspect', FSCK_IMAGE], capture_output=True).returncode:
        b = subprocess.run(['docker', 'build', '-q', '-t', FSCK_IMAGE, '-'], input='FROM ubuntu:24.04\n'
                           'RUN apt-get update -qq && DEBIAN_FRONTEND=noninteractive apt-get install -y -qq hfsprogs '
                           '&& rm -rf /var/lib/apt/lists/*\n', capture_output=True, text=True)
        if b.returncode: return False, 'docker build of %s' % FSCK_IMAGE, b.stdout + b.stderr
    d = os.path.dirname(os.path.abspath(img))
    f = subprocess.run(['docker', 'run', '--rm', '-v', '%s:/v:ro' % d, FSCK_IMAGE, 'sh', '-c',
                        'cp "/v/%s" /tmp/v && fsck.hfs -fn /tmp/v' % os.path.basename(img)],
                       capture_output=True, text=True)
    v = re.search(r'Executing fsck_hfs \(version ([^)]*)\)', f.stdout)
    return (f.returncode == 0 and 'appears to be OK' in f.stdout,
            'fsck_hfs %s (hfsprogs, %s)' % (v.group(1) if v else '?', FSCK_IMAGE), f.stdout + f.stderr)


def hfsutils_volume(path, blocks, name, files):
    """the HFS volume made by hfsutils as mkimage.py made it before hfswrite.py: hformat, then per file
    hcopy -r and hattrib (-t/-c for a type other than ????/UNIX, +i for an invisible one), humount"""
    td = tempfile.mkdtemp(prefix='pyio')
    env = dict(os.environ, HOME=td)                 # hfsutils keeps its mount state in $HOME/.hcwd
    def hfsu(*a): subprocess.run(list(a), check=True, stdout=subprocess.DEVNULL, env=env)
    try:
        with open(path, 'wb') as f: f.truncate(blocks * BS)
        hfsu('hformat', '-l', name.decode('mac_roman'), path)
        hfsu('hmount', path)
        for i, f in enumerate(files):
            lp = os.path.join(td, 'f%d' % i)
            with open(lp, 'wb') as o: o.write(f.data)
            mp = ':' + f.name.decode('mac_roman')
            hfsu('hcopy', '-r', lp, mp)
            if (f.type, f.creator) != (b'????', b'UNIX'):
                hfsu('hattrib', '-t', f.type.decode('mac_roman'), '-c', f.creator.decode('mac_roman'), mp)
            if f.flags & HW.INVISIBLE: hfsu('hattrib', '+i', mp)
        hfsu('humount')
    finally:
        shutil.rmtree(td)


def hls(path, d):
    """hfsutils' listing of every file (hls -a -l -i -U -N) without its dates: [(id, flags, type/creator,
    resource and data fork sizes, name)]; or the error"""
    env = dict(os.environ, HOME=d)
    r = subprocess.run(['hmount', path], env=env, capture_output=True, text=True)
    if r.returncode: return 'hmount: ' + (r.stdout + r.stderr).strip()
    try:
        r = subprocess.run(['hls', '-a', '-l', '-i', '-U', '-N'], env=env, capture_output=True, text=True)
    finally:
        subprocess.run(['humount'], env=env, capture_output=True)
    if r.returncode: return 'hls: ' + (r.stdout + r.stderr).strip()
    out = []
    for l in r.stdout.splitlines():
        m = re.match(r'\s*(\d+)\s+(\S+)\s+(\S+)\s+(\d+)\s+(\d+)\s+\w{3}\s+\d+\s+[\d:]+\s(.*)$', l)
        out.append(m.groups() if m else ('?', l))
    return out


def hcopy_out(path, name, d):
    """the data fork of the root file name as hfsutils reads it (hcopy -r)"""
    env = dict(os.environ, HOME=d)
    o = os.path.join(d, 'out')
    subprocess.run(['hmount', path], env=env, check=True, capture_output=True)
    try:
        subprocess.run(['hcopy', '-r', ':' + name.decode('mac_roman'), o], env=env, check=True, capture_output=True)
    finally:
        subprocess.run(['humount'], env=env, capture_output=True)
    data = open(o, 'rb').read()
    os.remove(o)
    return data


def cat_extent(vol):
    """(first sector, sectors) of the catalog file (MDB drAlBlkSiz, drAlBlSt, drCTExtRec; one extent) and its
    header record's node size (BTHeaderRec bthNodeSize)"""
    absz, alst = struct.unpack_from('>I', vol, 1024 + 20)[0], struct.unpack_from('>H', vol, 1024 + 28)[0]
    st, cnt = struct.unpack_from('>HH', vol, 1024 + 150)
    first = alst + st * absz // BS
    return first, cnt * absz // BS, struct.unpack_from('>H', vol, first * BS + 14 + 18)[0]


def part_hfs(args, d, check):
    img = os.path.join(OUT, 'HD00_512.hda')
    s2p = os.path.join(OUT, 'stage2.bin')
    for f in (img, s2p):
        if not os.path.exists(f): sys.exit('Not found: %s (make)' % f)
    for t in ('hformat', 'hmount', 'hcopy', 'hattrib', 'humount', 'hls'):
        if not shutil.which(t): sys.exit('Not found: %s (hfsutils)' % t)
    with open(img, 'rb') as f: head = f.read(MK.B * (MK.HFS_START + MK.HFS_BLOCKS))
    part = head[MK.HFS_START * MK.B:]
    name = part[1024 + 37:1024 + 37 + part[1024 + 36]]
    s1 = part[:1024]
    loader = MK.loader_file(open(s2p, 'rb').read())
    files = MK.hfs_files(loader)
    pa, pb, pp = (os.path.join(d, n) for n in ('hfs-A.hfs', 'hfs-B.hfs', 'hfs-image.hfs'))
    a, rpt_a = MK.hfs_volume(s1, name, hfs_blocks=MK.HFS_BLOCKS, hfs_start=MK.HFS_START, loader=loader)
    with open(pa, 'wb') as f: f.write(a)
    with open(pp, 'wb') as f: f.write(part)
    hfsutils_volume(pb, MK.HFS_BLOCKS, name, files)
    b = bytearray(open(pb, 'rb').read())
    b[0:1024] = s1
    with open(pb, 'wb') as f: f.write(b)
    rpt_b = MK.report_table(b)

    for tag, p in (('out/HD00_512.hda HFS partition', pp), ('A', pa)):
        ok, who, rep = fsck(p)
        check(ok, '%s: %s finds it clean%s' % (tag, who, '' if ok else ' (%s)' % ' / '.join(
            l.strip() for l in rep.splitlines() if l.strip() and not l.startswith('**'))[:300]))
    ok, who, rep = fsck(pb)
    errs = sorted(set(l.strip() for l in rep.splitlines() if l.startswith('   ') and not l.strip().startswith(
        ('Executing', 'The volume name', '('))))
    print('note B (hfsutils 3.2.6): %s: %s' % (who, 'clean' if ok else '; '.join(errs) or 'not clean'))

    ls = {t: hls(p, d) for t, p in (('image', pp), ('A', pa), ('B', pb))}
    for t in ('image', 'A'):
        check(isinstance(ls[t], list) and ls[t] == ls['B'] and len(ls['B']) == len(files),
              'hls: %s lists the %d files as B does (IDs, flags, type/creator, sizes)%s'
              % (t, len(files), '' if ls[t] == ls['B'] else ' (%s: %s; B: %s)' % (t, ls[t], ls['B'])))
    flags = ', '.join('%s %s %s' % (e[5], e[1], e[2]) for e in ls['B'] if len(e) == 6 and e[5] in ('Loader', 'Snapshot.txt', 'Diagnostics.bin'))
    print('     (%s)' % flags)
    bad = [f.name.decode('mac_roman') for f in files if hcopy_out(pa, f.name, d) != f.data]
    check(not bad, 'hcopy -r reads the %d files of A back as written%s' % (len(files), '' if not bad else ' (not: %s)' % ', '.join(bad)))

    cs, cn, nsz = cat_extent(a)
    diff = [i for i in range(MK.HFS_BLOCKS) if a[i * BS:(i + 1) * BS] != b[i * BS:(i + 1) * BS]]
    outside = [i for i in diff if not (i in (2, MK.HFS_BLOCKS - 2) or cs <= i < cs + cn)]
    check(not outside and cat_extent(b)[:2] == (cs, cn), 'A and B: %d sectors differ, all in the MDB, its copy and the catalog (sectors %d-%d)%s'
          % (len(diff), cs, cs + cn - 1, '' if not outside else ' (also: %s)' % outside[:10]))
    check(nsz == 512 and cat_extent(b)[2] == 512, 'catalog nodes of 512 bytes (A %d, B %d)' % (nsz, cat_extent(b)[2]))
    st, cnt = MK.hfs_extent(a, 'Loader')
    check(a[st * BS:st * BS + len(loader)] == loader and cnt * BS == len(loader) and a[:1024] == s1,
          'A: "Loader" one extent at sector %d, %d sectors holding stage 2; boot blocks = stage 1' % (st, cnt))

    with open(img, 'rb') as f:
        f.seek(MK.B)
        pm = f.read(63 * MK.B)
        ents = [pm[i * MK.B:(i + 1) * MK.B] for i in range(63) if pm[i * MK.B:i * MK.B + 2] == b'PM']
        pay = [e for e in ents if e[48:61] == b'AOS31_Payload']
        pst, pcnt = struct.unpack_from('>II', pay[0], 8)
        f.seek((pst + pcnt - 2) * MK.B)
        rpt_i = f.read(MK.B)
    body = lambda r: r[:24] + r[32:508]                  # words 6, 7 (the scratch area) and the checksum aside
    check(rpt_a == rpt_b and body(rpt_i) == body(rpt_b), 'report table: A and B equal, the image\'s equal apart from the scratch area words (block %d)' % (pst + pcnt - 2))
    if not args.keep:
        for p in (pa, pb, pp): os.remove(p)


PARTS = [('install', part_install), ('hfs', part_hfs)]


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--hdf', default=os.environ.get('TEST_HDF'), help='the test volume (docs/tests.md "Test volume")')
    ap.add_argument('--keep', action='store_true', help='keep the volumes made in out/tests/pyio')
    ap.add_argument('parts', nargs='*', help=', '.join(n for n, _ in PARTS))
    args = ap.parse_args()
    if not args.hdf or not os.path.exists(args.hdf): sys.exit('Not started: no test volume (--hdf or TEST_HDF)')
    names = args.parts or [n for n, _ in PARTS]
    unknown = [n for n in names if n not in dict(PARTS)]
    if unknown: sys.exit('Not a part: %s (parts: %s)' % (', '.join(unknown), ', '.join(n for n, _ in PARTS)))
    d = os.path.join(OUT, 'tests', 'pyio')
    os.makedirs(d, exist_ok=True)
    fails = []

    def check(ok, what):
        print('%s %s' % ('ok  ' if ok else 'FAIL', what), flush=True)
        if not ok: fails.append(what)
    for n, fn in PARTS:
        if n in names:
            print('%s:' % n, flush=True)
            fn(args, d, check)
    print('PASS' if not fails else 'FAIL: %d check(s)' % len(fails))
    return 1 if fails else 0


if __name__ == '__main__':
    sys.exit(main())
