#!/usr/bin/env python3
"""pack.py: packs the image tool for every system into one archive, which needs Python alone (../../aos68kmac/README.md "The packed tool").

usage: make -C boot RELEASE=1 cdparts
       python3 -I tools/pack/pack.py --amitools amitools-0.10.0.tar.gz [--build boot/out/release] [--to boot/out/aos68kmac.zip]

The archive has one folder, aos68kmac: aosmac.py, the start files and README.txt, and in lib/ the files of the source tree that aosmac.py
needs, at their paths in the tree: the modules (found by the import statements), the compiled parts, the AROS ROM with its licence files; and the
modules of amitools that they import. The same inputs give the same bytes. Nothing is downloaded: --amitools is the source archive of PyPI (AMITOOLS)."""
import argparse, ast, hashlib, io, os, sys, tarfile, zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.dont_write_bytecode = True
sys.path[:0] = [os.path.join(ROOT, 'boot')]
import hostpaths

NAME = 'aos68kmac'
AMITOOLS = ('https://files.pythonhosted.org/packages/98/13/77cca7a74f8c1f503bcab2f20e1b0cbdbcc5aae013869934a7abda219d0e/amitools-0.10.0.tar.gz',
            '0d78cf7c7ddda3991fbedef9850641a595f22d3ce9c88d856bbaa33edc7f67dd')
TOP = {'aosmac.py': 'aos68kmac/aosmac.py', 'aos68kmac.command': 'aos68kmac/aos68kmac.command', 'aos68kmac.bat': 'aos68kmac/aos68kmac.bat',
       'README.txt': 'tools/pack/README.txt'}
# what no import statement names: the commands of aosmac.py (OTHERS) and the install scripts, loaded by path (aosmac.py module, media.py, extras.py script)
BY_PATH = ['aos68kmac/window.py'] + ['boot/%s.py' % n for n in (
    'mkdisk', 'mkcd', 'blockcopy', 'amiga/install', 'amiga/midi_install', 'amiga/printer_prefs', 'amiga/whdload', 'bench/hwprobe/install', 'cd32/install',
    'cdfs/install', 'diskimage/install', 'monitor/install', 'net/install', 'p96/install', 'toolboxfs/install')]
WITHOUT = {'qemu'}            # boot/qemu.py, for runs of the source tree: aosmac.py find_qemu does without it
# the files that the modules read: mkimage.py report.h, kssites.py kshidden.h, monitor/install.py the two others; the AROS ROM
FILES = ['boot/report.h', 'boot/cart/kshidden.h', 'boot/p96/macmodes.h', 'boot/monitor/macchipset.h'] + [
    'boot/rom/aros/' + n for n in ('aros-rom.bin', 'aros-ext.bin', 'LICENSE', 'NOTICE.md', 'ACKNOWLEDGEMENTS')]
# the compiled parts: of the release build beside aosmac.py's PART_FILES, and of boot/out
RELEASE = ['drives.mod', 'kickfile.mod', 'akiko.mod', 'saga.mod', 'folderfs/FolderFileSystem', 'toolboxfs/ToolboxFileSystem', 'Install', 'InstallExtras', 'MacChipset',
           'cd32/cd.device', 'cd32/freeanim.library', 'net/macether.device', 'net/daynaport.device', 'net/dhcpc', 'net/httpget']
BENCH = ['hwp/HWProbe', 'cdtest', 'macmidi']
# the files that amitools reads: the boot block of a floppy disk (amivol.floppy), the limits and relocations of known Kickstart modules (romedit.py)
DATA = ('amitools/fs/block/bootcode/', 'amitools/data/splitdata/')
ORIGIN = """amitools 0.10.0 by Christian Vogelgsang, https://github.com/cnvogelg/amitools
GNU General Public License, version 2 or later: COPYING

Taken unchanged from %s
sha256 %s
Only the modules and data files that aosmac.py uses are here; amitools' own programs are left out.
"""


def imports(source, package):
    """the modules that a source imports, and the names it takes from them, which may be modules too"""
    for n in ast.walk(ast.parse(source)):
        if isinstance(n, ast.Import): yield from (a.name for a in n.names)
        elif isinstance(n, ast.ImportFrom):
            base = package.split('.')[:len(package.split('.')) - n.level + 1] if n.level else []
            base = '.'.join(base + [n.module] * bool(n.module))
            yield base
            yield from (base + '.' + a.name for a in n.names)


def own_modules():
    """the project's modules that aosmac.py needs, and what they take from amitools"""
    found, amitools, todo = set(), set(), ['aos68kmac/aosmac.py'] + BY_PATH
    while todo:
        path = todo.pop()
        if path in found: continue
        found.add(path)
        for name in imports(read(path), ''):
            if name.split('.')[0] == 'amitools': amitools.add(name)
            here = [p for p in ('%s/%s.py' % (d, name) for d in ('aos68kmac', 'boot')) if os.path.isfile(os.path.join(ROOT, p))]
            if name not in WITHOUT: todo += here[:1]
    return found - {'aos68kmac/aosmac.py', 'boot/hostpaths.py'}, amitools


def amitools_files(archive, names):
    """the files of amitools that names need: {path: bytes}"""
    data = read(archive)
    if hashlib.sha256(data).hexdigest() != AMITOOLS[1]: sys.exit('Not accepted: %s (sha256 %s is needed: %s)' % ((archive,) + AMITOOLS[::-1]))
    with tarfile.open(fileobj=io.BytesIO(data)) as t:
        files = {m.name.split('/', 1)[1]: t.extractfile(m).read() for m in t if m.isfile() and '/amitools/' in m.name}
    out, todo = {p: d for p, d in files.items() if p.startswith(DATA)}, sorted(names)
    while todo:
        name = todo.pop()
        base = name.replace('.', '/')
        path = next((p for p in (base + '/__init__.py', base + '.py') if p in files), None)
        if not path or path in out: continue
        out[path] = files[path]
        parent = name.rpartition('.')[0]
        todo += [parent] + [n for n in imports(files[path], name if path.endswith('__init__.py') else parent) if n.startswith('amitools')]
    return out


def read(path):
    with open(os.path.join(ROOT, path), 'rb') as f: return f.read()


def main():
    ap = argparse.ArgumentParser(description='Packs the image tool for every system into one archive.')
    ap.add_argument('--amitools', required=True, metavar='ARCHIVE', help=AMITOOLS[0])
    ap.add_argument('--build', default=os.path.join(ROOT, 'boot', 'out', 'release'), help='the compiled parts (default %(default)s)')
    ap.add_argument('--to', default=os.path.join(ROOT, 'boot', 'out', NAME + '.zip'), help='the archive (default %(default)s)')
    a = ap.parse_args()
    build = os.path.abspath(a.build)
    modules, names = own_modules()
    parts = next(n.value for n in ast.parse(read('aos68kmac/aosmac.py')).body if isinstance(n, ast.Assign) and ast.unparse(n.targets[0]) == 'PART_FILES')
    out = {name: read(path) for name, path in TOP.items()}
    out.update({'lib/' + p: read(p) for p in sorted(modules) + FILES})
    out['lib/boot/hostpaths.py'] = b'"""hostpaths.py: empty in the packed tool: every file is the user\'s to name."""\nVENV = AMINET = P96 = \'\'\n'
    out.update({'lib/boot/out/release/' + p: read(os.path.join(build, p)) for p in ast.literal_eval(parts) + RELEASE})
    out.update({'lib/boot/out/' + p: read(os.path.join(os.path.dirname(build), p)) for p in BENCH})
    out.update({'lib/' + p: d for p, d in amitools_files(os.path.abspath(a.amitools), names).items()})
    out['lib/amitools/COPYING'] = read('tools/pack/amitools-COPYING')
    out['lib/amitools/ORIGIN.txt'] = (ORIGIN % AMITOOLS).encode()
    # no path of this computer, no ROM image of Commodore or Apple
    for path, data in out.items():
        for text in (os.path.expanduser('~'), ROOT, *(p.rstrip('/') for p in (hostpaths.VENV, hostpaths.AMINET, hostpaths.P96)), 'AMIGA ROM Operating System'):
            if text.encode() in data: sys.exit('Not packed: %s holds "%s"' % (path, text))
    with zipfile.ZipFile(a.to, 'w', zipfile.ZIP_DEFLATED) as z:
        for path in sorted(out):
            entry = zipfile.ZipInfo(NAME + '/' + path, (2026, 1, 1, 0, 0, 0))
            entry.create_system, entry.compress_type = 3, zipfile.ZIP_DEFLATED            # 3: Unix, with the mode in the upper half
            entry.external_attr = (0o100755 if path in ('aosmac.py', 'aos68kmac.command') else 0o100644) << 16
            z.writestr(entry, out[path])
    print('%s: %d files, %d bytes, sha256 %s' % (a.to, len(out), os.path.getsize(a.to), hashlib.sha256(open(a.to, 'rb').read()).hexdigest()))


if __name__ == '__main__': main()
