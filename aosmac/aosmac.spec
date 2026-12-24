# -*- mode: python ; coding: utf-8 -*-
# aosmac.spec: the PyInstaller 6.22.3 spec of the aosmac executable, one file (aosmac/README.md "Executables").
# aosmac/freeze.py runs it:  python -I -m PyInstaller aosmac/aosmac.spec -- --parts <drawer> --name <name>
#
# The executable unpacks the files of the tree it needs under the folder it runs from (sys._MEIPASS) at their
# paths in the source (aosmac/..., boot/...), so every path a module takes from its own __file__ holds there as
# in the source. The project's modules go in as source files (datas) and are imported from those paths (aosmac.py
# puts aosmac/ and boot/ on sys.path, mkimage.py boot/tests/), not from the PYZ archive (excludes); what they
# import (amitools, the standard library) is collected by PyInstaller from hiddenimports, read here from their
# import statements.
import argparse, ast, importlib.util, os

ap = argparse.ArgumentParser(prog='aosmac.spec')
ap.add_argument('--parts', required=True, help='a drawer of the compiled parts, as in boot/out/release (freeze.py)')
ap.add_argument('--name', required=True, help="the executable's name")
opt = ap.parse_args()

ROOT = os.path.dirname(os.path.abspath(SPECPATH))
SCRIPT = 'aosmac/aosmac.py'
# the project's modules the tool imports, directly or through the install scripts aosmac.py loads by path
MODULES = ['aosmac/lzh.py', 'aosmac/formats.py', 'boot/amivol.py', 'boot/hosttool.py', 'boot/kickstarts.py', 'boot/layout.py', 'boot/volumes.py', 'boot/mkimage.py',
           'boot/hfswrite.py', 'boot/fontgen.py', 'boot/tests/kssites.py', 'boot/tests/m68kdis.py', 'boot/amiga/install.py', 'boot/cdfs/install.py',
           'boot/p96/install.py', 'boot/media.py', 'boot/romedit.py']
# the files they read: mkimage.py the report codes (report.h), kssites.py the names of the modules switched off (kshidden.h), aosmac.py the
# AROS ROM without --kickstart (with its licence, LICENSE and NOTICE.md, and the acknowledgements NOTICE.md names)
FILES = ['boot/report.h', 'boot/cart/kshidden.h'] + ['boot/rom/aros/' + n for n in
         ('aros-rom.bin', 'aros-ext.bin', 'LICENSE', 'NOTICE.md', 'ACKNOWLEDGEMENTS')]
LOCAL = sorted(set(os.path.splitext(os.path.basename(m))[0] for m in MODULES))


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


hidden = set()
for m in [SCRIPT] + MODULES: hidden |= imports(os.path.join(ROOT, m))
hidden = sorted(h for h in hidden if h.split('.')[0] not in LOCAL)
datas = [(os.path.join(ROOT, f), os.path.dirname(f)) for f in MODULES + FILES]
from PyInstaller.utils.hooks import collect_data_files
datas += collect_data_files('amitools.fs.block', includes=['bootcode/*'])     # the boot block of a floppy disk that media.py makes (amivol.floppy)
datas += collect_data_files('amitools', includes=['data/splitdata/*'])        # the limits and relocations of the modules of known Kickstarts (romedit.py)
for top, dirs, files in os.walk(opt.parts):
    dirs.sort()
    for f in sorted(files):
        rel = os.path.relpath(top, opt.parts)
        datas.append((os.path.join(top, f), os.path.normpath(os.path.join('boot', 'out', 'release', rel))))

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
    console=True,
    disable_windowed_traceback=False,
    argv_emulation=False,
    target_arch=None,
    codesign_identity=None,
    entitlements_file=None,
)
