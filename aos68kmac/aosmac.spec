# -*- mode: python ; coding: utf-8 -*-
# aosmac.spec: the PyInstaller 6.22.3 spec of the two executables, one file each (aos68kmac/README.md "Executables"): the
# command line tool aosmac and the window aos68kmac. aos68kmac/freeze.py runs it:
#   python -I -m PyInstaller aos68kmac/aosmac.spec -- --tool aosmac|aos68kmac --parts <drawer> --name <name>
#
# An executable unpacks the files of the tree it needs under the folder it runs from (sys._MEIPASS) at their
# paths in the source (aos68kmac/..., boot/...), so every path a module takes from its own __file__ holds there as
# in the source. The project's modules go in as source files (datas) and are imported from those paths (the program
# puts aos68kmac/ and boot/ on sys.path, not an archive), not from the PYZ archive (excludes); they are found from the import statements,
# and what they import (amitools, tkinter with Tcl/Tk, the standard library) is collected by PyInstaller from hiddenimports.
import argparse, ast, importlib.util, os, sys

ap = argparse.ArgumentParser(prog='aosmac.spec')
ap.add_argument('--tool', required=True, choices=('aosmac', 'aos68kmac'))
ap.add_argument('--parts', required=True, help='a drawer of the compiled parts: those of boot/out/release, in amiga/ those of boot/out (freeze.py)')
ap.add_argument('--name', required=True, help="the executable's name")
opt = ap.parse_args()

ROOT = os.path.dirname(os.path.abspath(SPECPATH))
WINDOW = opt.tool == 'aos68kmac'
SCRIPT = 'aos68kmac/%s.py' % opt.tool
# what no import statement names: the install scripts, loaded by path (aosmac.py module, media.py, extras.py script), and the tools that the window
# runs in a process of their own
BY_PATH = ['boot/amiga/install.py', 'boot/cdfs/install.py', 'boot/p96/install.py']
if WINDOW:
    BY_PATH += ['boot/mkcd.py', 'boot/mkdisk.py', 'boot/blockcopy.py', 'boot/monitor/install.py', 'boot/bench/hwprobe/install.py', 'boot/diskimage/install.py',
                'boot/cd32/install.py', 'boot/net/install.py', 'boot/toolboxfs/install.py', 'boot/amiga/midi_install.py', 'boot/amiga/printer_prefs.py',
                'boot/amiga/whdload.py']
WITHOUT = {'qemu'}            # boot/qemu.py, for runs of the source tree: aosmac.py find_qemu does without it
# the files they read: mkimage.py the report codes (report.h), kssites.py the names of the modules switched off (kshidden.h), aosmac.py the
# AROS ROM without --kickstart (with its licence, LICENSE and NOTICE.md, and the acknowledgements NOTICE.md names)
FILES = ['boot/report.h', 'boot/cart/kshidden.h'] + ['boot/rom/aros/' + n for n in
         ('aros-rom.bin', 'aros-ext.bin', 'LICENSE', 'NOTICE.md', 'ACKNOWLEDGEMENTS')]
if WINDOW: FILES += ['boot/p96/macmodes.h', 'boot/monitor/macchipset.h']      # monitor/install.py: the sizes of the Mac displays


def is_module(name):
    try:
        return importlib.util.find_spec(name) is not None
    except (ImportError, ValueError):
        return False


def imports(path):
    """the modules path imports (absolute imports; for "from a import b" a, and a.b when b is a module)"""
    out = set()
    for n in ast.walk(ast.parse(open(path, encoding='utf-8').read(), path)):
        if isinstance(n, ast.Import):
            out.update(a.name for a in n.names)
        elif isinstance(n, ast.ImportFrom) and n.level == 0 and n.module:
            out.add(n.module)
            out.update(n.module + '.' + a.name for a in n.names if a.name != '*' and is_module(n.module + '.' + a.name))
    return out


def own(name):
    """the project's module of that name, by the order of sys.path in the programs; None: it is none"""
    return next((p for p in ('%s/%s.py' % (d, name) for d in ('aos68kmac', 'boot')) if os.path.isfile(os.path.join(ROOT, p))), None)


hidden, MODULES, todo = set(), set(), [SCRIPT] + BY_PATH
while todo:
    m = todo.pop()
    if m in MODULES: continue
    MODULES.add(m)
    for h in imports(os.path.join(ROOT, m)):
        name = h.split('.')[0]
        if own(name): todo += [own(name)] * (name not in WITHOUT)
        else: hidden.add(h)
MODULES = sorted(MODULES - {SCRIPT})
hidden = sorted(hidden)
LOCAL = sorted(set(os.path.splitext(os.path.basename(m))[0] for m in MODULES) | WITHOUT)
datas = [(os.path.join(ROOT, f), os.path.dirname(f)) for f in MODULES + FILES]
from PyInstaller.utils.hooks import collect_data_files
datas += collect_data_files('amitools.fs.block', includes=['bootcode/*'])     # the boot block of a floppy disk that media.py makes (amivol.floppy)
datas += collect_data_files('amitools', includes=['data/splitdata/*'])        # the limits and relocations of the modules of known Kickstarts (romedit.py)
for top, dirs, files in os.walk(opt.parts):
    dirs.sort()
    for f in sorted(files):
        rel = os.path.relpath(top, opt.parts).split(os.sep)
        rel = rel[1:] if rel[0] == 'amiga' else ['release'] + rel
        datas.append((os.path.join(top, f), os.path.normpath(os.path.join('boot', 'out', *rel))))

a = Analysis(
    [os.path.join(ROOT, SCRIPT)],
    pathex=[],
    binaries=[],
    datas=datas,
    hiddenimports=hidden,
    hookspath=[],
    hooksconfig={},
    runtime_hooks=[],
    excludes=LOCAL,
    noarchive=False,
    optimize=0,
)
pyz = PYZ(a.pure)

exe = EXE(
    pyz,
    a.scripts,
    a.binaries,
    a.datas,
    [],
    name=opt.name,
    debug=False,
    bootloader_ignore_signals=False,
    strip=False,
    upx=False,
    upx_exclude=[],
    runtime_tmpdir=None,
    console=not (WINDOW and sys.platform == 'win32'),          # Windows opens a console window for a program that has one
    disable_windowed_traceback=False,
    argv_emulation=False,
    target_arch=None,
    codesign_identity=None,
    entitlements_file=None,
)
