#!/usr/bin/env python3
"""freeze.py: the aosmac executable, one file, frozen by PyInstaller 6.22.3 from aosmac/aosmac.spec: the tool, its
Python modules (amitools 0.10, the HFS writer, the LhA reader), the compiled parts and the AROS ROM with its LICENSE
and NOTICE.md inside (aosmac/README.md "Executables").

usage: freeze.py [--python PY] [--parts DRAWER_OR_ZIP] [--dist DRAWER]

  --python  the Python that freezes it, with pyinstaller==6.22.3 and amitools==0.10.0 (a venv). PyInstaller is not a
            cross-compiler: the executable is for that Python's system and architecture,
            aosmac-<macos|linux|windows>-<arm64|x86_64> (.exe on Windows). Default: the Python running freeze.py.
  --parts   the compiled parts (aosmac.py PART_FILES): a drawer ("make -C boot RELEASE=1 parts" leaves them in
            boot/out/release, the default) or an aosmac-parts.zip. From a drawer they are also packed as
            <dist>/aosmac-parts.zip, for a host without the m68k compiler.
  --dist    the drawer for the executable and aosmac-parts.zip; default aosmac/dist.

Exit status 0: executable written; 1: a part, the Python or its PyInstaller missing or not accepted (one line)."""
import argparse, ast, hashlib, os, shutil, subprocess, sys, tempfile, zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
SPEC = os.path.join(HERE, 'aosmac.spec')
PYINSTALLER = '6.22.3'
AMITOOLS = '0.10.0'
PARTS_ZIP = 'aosmac-parts.zip'
SYSTEMS = {'darwin': 'macos', 'linux': 'linux', 'win32': 'windows'}
ARCHS = {'x86_64': 'x86_64', 'amd64': 'x86_64', 'arm64': 'arm64', 'aarch64': 'arm64'}
PROBE = ('import sys, platform, importlib.metadata as m; '
         'print(sys.platform, platform.machine(), sys.version.split()[0], '
         '*(m.version(p) if any(True for _ in m.distributions(name=p)) else "-" for p in ("pyinstaller", "amitools")))')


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
    """the parts in stage: copied from the drawer src (and packed as dist/PARTS_ZIP) or unpacked from the zip src"""
    if os.path.isdir(src):
        for n in names:
            if not os.path.isfile(os.path.join(src, n)):
                raise Refused('Not found: %s (the compiled parts: make -C boot RELEASE=1 parts)' % os.path.join(src, n))
        for n in names:
            os.makedirs(os.path.dirname(os.path.join(stage, n)), exist_ok=True)
            shutil.copyfile(os.path.join(src, n), os.path.join(stage, n))
        out = os.path.join(dist, PARTS_ZIP)
        with zipfile.ZipFile(out + '.tmp', 'w', zipfile.ZIP_DEFLATED) as z:
            for n in names: z.write(os.path.join(src, n), n)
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
                raise Refused('Not found: %s in %s (%s holds the parts of make -C boot RELEASE=1 parts)' % (n, src, PARTS_ZIP))
        for n in names:
            os.makedirs(os.path.dirname(os.path.join(stage, n)), exist_ok=True)
            with open(os.path.join(stage, n), 'wb') as f: f.write(z.read(n))
    return None


def rosetta_tools(plat, mach, work):
    """the environment for an x86_64 Python on an arm64 Mac (under Rosetta), else None. PyInstaller thins its universal2
    bootloader with lipo (PyInstaller/utils/osx.py convert_binary_to_thin_arch); /usr/bin/lipo started from the x86_64
    process runs as x86_64 and stops at xcrun, whose libxcrun.dylib of an arm64 host's Command Line Tools has no x86_64
    code ("missing compatible architecture (have 'arm64,arm64e', need 'x86_64')", 2026-12-17). So lipo runs as arm64,
    by a lipo of its own first on PATH."""
    if plat != 'darwin' or mach != 'x86_64': return None
    r = subprocess.run(['/usr/sbin/sysctl', '-n', 'hw.optional.arm64'], stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True)
    if r.stdout.strip() != '1': return None
    tools = os.path.join(work, 'bin')
    os.makedirs(tools)
    with open(os.path.join(tools, 'lipo'), 'w') as f: f.write('#!/bin/sh\nexec /usr/bin/arch -arm64 /usr/bin/lipo "$@"\n')
    os.chmod(os.path.join(tools, 'lipo'), 0o755)
    return dict(os.environ, PATH=tools + os.pathsep + os.environ.get('PATH', '/usr/bin:/bin'))


def main(argv=None):
    ap = argparse.ArgumentParser(prog='freeze.py', description='Freezes the aosmac tool into one executable (PyInstaller %s).' % PYINSTALLER)
    ap.add_argument('--python', default=sys.executable, help='the Python with pyinstaller==%s and amitools==%s (default: this one)' % (PYINSTALLER, AMITOOLS))
    ap.add_argument('--parts', default=os.path.join(ROOT, 'boot', 'out', 'release'), help='a drawer of the parts or %s (default %%(default)s)' % PARTS_ZIP)
    ap.add_argument('--dist', default=os.path.join(HERE, 'dist'), help='where the executable goes (default %(default)s)')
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
        name = 'aosmac-%s-%s' % (SYSTEMS[plat], ARCHS[mach.lower()])
        os.makedirs(a.dist, exist_ok=True)
        work = tempfile.mkdtemp(prefix='aosmac-freeze-')
        try:
            stage = os.path.join(work, 'parts')
            packed = stage_parts(a.parts, part_files(), stage, a.dist)
            print('Freezing %s: Python %s (%s), PyInstaller %s, parts from %s' % (name, pyver, a.python, pyi, a.parts), flush=True)
            r = subprocess.run([a.python, '-I', '-m', 'PyInstaller', '--noconfirm', '--clean', '--log-level', 'WARN',
                                '--distpath', a.dist, '--workpath', os.path.join(work, 'build'), SPEC,
                                '--', '--parts', stage, '--name', name], cwd=work, env=rosetta_tools(plat, mach, work))
            if r.returncode: raise Refused('Not frozen: %s (PyInstaller exit %d)' % (name, r.returncode))
        finally:
            shutil.rmtree(work, ignore_errors=True)
        exe = os.path.join(a.dist, name + ('.exe' if plat == 'win32' else ''))
        r = subprocess.run([exe, 'build', '--help'], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        if r.returncode or 'usage: aosmac build' not in r.stdout:
            raise Refused('Not run: %s build --help (exit %d: %s)' % (exe, r.returncode, r.stdout.strip()[-200:]))
        data = open(exe, 'rb').read()
        print('Executable: %s, %d bytes, sha256 %s' % (exe, len(data), hashlib.sha256(data).hexdigest()))
        if packed: print('Parts: %s' % packed)
        return 0
    except Refused as e:
        print(str(e), file=sys.stderr)
        return 1


if __name__ == '__main__':
    sys.exit(main())
