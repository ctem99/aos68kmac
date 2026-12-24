#!/usr/bin/env python3
"""freeze.py: the two executables, one file each, frozen by PyInstaller 6.22.3 from aos68kmac/aosmac.spec: the command line tool aosmac
and the window aos68kmac. Each has its Python modules (amitools 0.10, the HFS writer, the LhA reader), the compiled parts and the AROS ROM with
its LICENSE and NOTICE.md inside, the window also tkinter with Tcl/Tk (aos68kmac/README.md "Executables").

usage: freeze.py [--python PY] [--parts DRAWER_OR_ZIP] [--dist DRAWER]

  --python  the Python that freezes them, with tkinter, pyinstaller==6.22.3 and amitools==0.10.0 (a venv). PyInstaller is not a
            cross-compiler: the executables are for that Python's system and architecture,
            <aosmac|aos68kmac>-<macos|linux|windows>-<arm64|x86_64> (.exe on Windows). Default: the Python running freeze.py.
  --parts   the compiled parts (aosmac.py PART_FILES, WINDOW_FILES and AMIGA_FILES here): a drawer ("make -C boot RELEASE=1 cdparts" leaves
            them in boot/out/release, the default, and in the drawer above it) or an aosmac-parts.zip. From a drawer they are also packed as
            <dist>/aosmac-parts.zip, for a host without the m68k compiler.
  --dist    the drawer for the executables and aosmac-parts.zip; default aos68kmac/dist.

Exit status 0: executables written; 1: a part, the Python or its PyInstaller missing or not accepted (one line)."""
import argparse, ast, hashlib, os, shutil, subprocess, sys, tempfile, zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
SPEC = os.path.join(HERE, 'aosmac.spec')
PYINSTALLER = '6.22.3'
AMITOOLS = '0.10.0'
PARTS_ZIP = 'aosmac-parts.zip'
# the parts that the window takes beside aosmac.py PART_FILES, for mkcd.py, mkdisk.py and the additions (extras.py)
WINDOW_FILES = ['drives.mod', 'kickfile.mod', 'akiko.mod', 'saga.mod', 'folderfs/FolderFileSystem', 'toolboxfs/ToolboxFileSystem', 'Install', 'InstallExtras',
                'MacChipset', 'cd32/cd.device', 'cd32/freeanim.library', 'net/macether.device', 'net/daynaport.device', 'net/dhcpc', 'net/httpget']
# its programs without a release build (boot/out, mkdisk.py AMIGA); in the zip in AMIGA/
AMIGA = 'amiga'
AMIGA_FILES = ['hwp/HWProbe', 'cdtest', 'macmidi']
SYSTEMS = {'darwin': 'macos', 'linux': 'linux', 'win32': 'windows'}
ARCHS = {'x86_64': 'x86_64', 'amd64': 'x86_64', 'arm64': 'arm64', 'aarch64': 'arm64'}
PROBE = ('import sys, platform, importlib.metadata as m; '
         'print(sys.platform, platform.machine(), sys.version.split()[0], '
         '*(m.version(p) if any(True for _ in m.distributions(name=p)) else "-" for p in ("pyinstaller", "amitools")))')
TK = 'import tkinter; print(tkinter.Tcl().call("info", "patchlevel"))'


class Refused(Exception):
    pass


def part_files():
    """aosmac.py PART_FILES, read from its source (importing it needs amitools)"""
    tree = ast.parse(open(os.path.join(HERE, 'aosmac.py'), encoding='utf-8').read())
    for n in tree.body:
        if isinstance(n, ast.Assign) and any(getattr(t, 'id', None) == 'PART_FILES' for t in n.targets):
            return ast.literal_eval(n.value)
    raise Refused('Not found: PART_FILES in %s' % os.path.join(HERE, 'aosmac.py'))


def stage_parts(src, names, stage, dist):
    """the parts in stage: copied from the drawer src (and packed as dist/PARTS_ZIP) or unpacked from the zip src; names: {name in the zip:
    its path from a drawer src}"""
    if os.path.isdir(src):
        for n, at in names.items():
            at = os.path.normpath(os.path.join(src, at))
            if not os.path.isfile(at): raise Refused('Not found: %s (the compiled parts: make -C boot RELEASE=1 cdparts)' % at)
            os.makedirs(os.path.dirname(os.path.join(stage, n)), exist_ok=True)
            shutil.copyfile(at, os.path.join(stage, n))
        out = os.path.join(dist, PARTS_ZIP)
        with zipfile.ZipFile(out + '.tmp', 'w', zipfile.ZIP_DEFLATED) as z:
            for n in names: z.write(os.path.join(stage, n), n)
        os.replace(out + '.tmp', out)
        return out
    try:
        z = zipfile.ZipFile(src)
    except (OSError, zipfile.BadZipFile) as e:
        raise Refused('Not accepted: %s (neither a drawer of the parts nor %s: %s)' % (src, PARTS_ZIP, e))
    with z:
        have = set(z.namelist())
        for n in names:
            if n not in have:
                raise Refused('Not found: %s in %s (%s holds the parts of make -C boot RELEASE=1 cdparts)' % (n, src, PARTS_ZIP))
        for n in names:
            os.makedirs(os.path.dirname(os.path.join(stage, n)), exist_ok=True)
            with open(os.path.join(stage, n), 'wb') as f: f.write(z.read(n))
    return None


def frozen(python, tool, name, parts, dist, work, env):
    """one executable frozen and started once: a line with its size"""
    r = subprocess.run([python, '-I', '-m', 'PyInstaller', '--noconfirm', '--clean', '--log-level', 'WARN',
                        '--distpath', dist, '--workpath', os.path.join(work, 'build-' + tool), SPEC,
                        '--', '--tool', tool, '--parts', parts, '--name', name], cwd=work, env=env)
    if r.returncode: raise Refused('Not frozen: %s (PyInstaller exit %d)' % (name, r.returncode))
    exe = os.path.join(dist, name + ('.exe' if os.name == 'nt' else ''))
    ask, usage = (['build', '--help'], 'usage: aosmac build') if tool == 'aosmac' else (['--tool', 'mkdisk.py', '--help'], 'usage: mkdisk')     # the window as it runs a tool
    r = subprocess.run([exe] + ask, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, encoding='utf-8', errors='replace')
    if r.returncode or usage not in r.stdout:
        raise Refused('Not run: %s %s (exit %d: %s)' % (exe, ' '.join(ask), r.returncode, r.stdout.strip()[-200:]))
    with open(exe, 'rb') as f: data = f.read()
    return 'Executable: %s, %d bytes, sha256 %s' % (exe, len(data), hashlib.sha256(data).hexdigest())


def rosetta_tools(plat, mach, work, env):
    """env, changed for an x86_64 Python on an arm64 Mac (under Rosetta). PyInstaller thins its universal2
    bootloader with lipo (PyInstaller/utils/osx.py convert_binary_to_thin_arch); /usr/bin/lipo started from the x86_64
    process runs as x86_64 and stops at xcrun, whose libxcrun.dylib of an arm64 host's Command Line Tools has no x86_64
    code ("missing compatible architecture (have 'arm64,arm64e', need 'x86_64')", 2026-12-17). So lipo runs as arm64,
    by a lipo of its own first on PATH."""
    if plat != 'darwin' or mach != 'x86_64': return env
    r = subprocess.run(['/usr/sbin/sysctl', '-n', 'hw.optional.arm64'], stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True)
    if r.stdout.strip() != '1': return env
    tools = os.path.join(work, 'bin')
    os.makedirs(tools)
    with open(os.path.join(tools, 'lipo'), 'w') as f: f.write('#!/bin/sh\nexec /usr/bin/arch -arm64 /usr/bin/lipo "$@"\n')
    os.chmod(os.path.join(tools, 'lipo'), 0o755)
    return dict(env, PATH=tools + os.pathsep + env.get('PATH', '/usr/bin:/bin'))


def main(argv=None):
    ap = argparse.ArgumentParser(prog='freeze.py', description='Freezes the command line tool aosmac and the window aos68kmac into one executable each (PyInstaller %s).' % PYINSTALLER)
    ap.add_argument('--python', default=sys.executable, help='the Python with tkinter, pyinstaller==%s and amitools==%s (default: this one)' % (PYINSTALLER, AMITOOLS))
    ap.add_argument('--parts', default=os.path.join(ROOT, 'boot', 'out', 'release'), help='a drawer of the parts or %s (default %%(default)s)' % PARTS_ZIP)
    ap.add_argument('--dist', default=os.path.join(HERE, 'dist'), help='where the executables go (default %(default)s)')
    a = ap.parse_args(argv)
    try:
        try:
            r = subprocess.run([a.python, '-I', '-c', PROBE], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        except OSError as e:
            raise Refused('Not run: %s (%s)' % (a.python, e.strerror))
        if r.returncode or len(r.stdout.split()) != 5:
            raise Refused('Not run: %s (exit %d: %s)' % (a.python, r.returncode, r.stdout.strip()[-200:]))
        plat, mach, pyver, pyi, ami = r.stdout.split()
        if pyi != PYINSTALLER or ami != AMITOOLS:
            raise Refused('Not accepted: %s (PyInstaller %s, amitools %s; pip install pyinstaller==%s amitools==%s)'
                          % (a.python, pyi, ami, PYINSTALLER, AMITOOLS))
        if plat not in SYSTEMS or mach.lower() not in ARCHS:
            raise Refused('Not accepted: %s (system %s, machine %s: no executable name for it)' % (a.python, plat, mach))
        r = subprocess.run([a.python, '-I', '-c', TK], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        if r.returncode: raise Refused('Not accepted: %s (without tkinter, which the window needs: %s)' % (a.python, r.stdout.strip()[-200:]))
        tcl = r.stdout.strip()
        target = '%s-%s' % (SYSTEMS[plat], ARCHS[mach.lower()])
        os.makedirs(a.dist, exist_ok=True)
        dist = os.path.abspath(a.dist)
        work = tempfile.mkdtemp(prefix='aosmac-freeze-')
        try:
            own = {n: n for n in part_files()}
            every = dict(own, **{n: n for n in WINDOW_FILES}, **{AMIGA + '/' + n: os.path.join('..', n) for n in AMIGA_FILES})
            stage = {'aos68kmac': os.path.join(work, 'parts'), 'aosmac': os.path.join(work, 'parts-aosmac')}
            packed = stage_parts(a.parts, every, stage['aos68kmac'], dist)
            for n in own:
                os.makedirs(os.path.dirname(os.path.join(stage['aosmac'], n)), exist_ok=True)
                shutil.copyfile(os.path.join(stage['aos68kmac'], n), os.path.join(stage['aosmac'], n))
            print('Freezing for %s: Python %s (%s), Tcl/Tk %s, PyInstaller %s, parts from %s' % (target, pyver, a.python, tcl, pyi, a.parts), flush=True)
            # a cache of its own: --clean empties PyInstaller's cache, which a second freeze.py running beside this one would be reading
            env = rosetta_tools(plat, mach, work, dict(os.environ, PYINSTALLER_CONFIG_DIR=os.path.join(work, 'cache')))
            for tool in ('aosmac', 'aos68kmac'): print(frozen(a.python, tool, '%s-%s' % (tool, target), stage[tool], dist, work, env), flush=True)
        finally:
            shutil.rmtree(work, ignore_errors=True)
        if packed: print('Parts: %s' % packed)
        return 0
    except Refused as e:
        print(str(e), file=sys.stderr)
        return 1


if __name__ == '__main__':
    sys.exit(main())
