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

Needs what the scripts install: make shutdown floppy p96 macfs (tests/run.py builds them). One line per
check; exit 0 when every check passes, else 1."""
import argparse, hashlib, importlib.util, os, shutil, struct, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
BOOT = os.path.dirname(HERE)
sys.path.append(BOOT)
import amivol                    # starts this script again under the venv's python when amitools is missing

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


PARTS = [('install', part_install)]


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
