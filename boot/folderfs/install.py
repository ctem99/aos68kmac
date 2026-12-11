#!/usr/bin/env python3
"""install.py <hdf> NAME=PATH [NAME=PATH ...] [--handler <file>]: folder disks on an AmigaOS volume image.
Copies the folder filesystem to L:FolderFileSystem (folderfs/, built by "make folderfs"; --handler names
another build's file) and writes a mount entry DEVS:DOSDrivers/NAME for each NAME=PATH: the device NAME:
shows the drawer PATH (a DOS path with a device name, DH0:Work/Disk; "PATH|Volume" names the volume) as
a volume of its own. The stock Startup-Sequence mounts the entries at every start (C:Mount
DEVS:DOSDrivers/~(#?.info)); the handler starts at the first use of NAME: or of the volume's name once it
ran. Icons: the disk's own DEVS:DOSDrivers/PIPE.info.
Usage: python3 -I install.py work/test.hdf FD1=DH0:Folders/One"""
import os, platform, shutil, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
VENV = '/Volumes/osport/common/venv' + ('-arm64' if platform.machine() == 'arm64' else '')  # this host's amitools
XDF = os.environ.get('XDFTOOL', VENV + '/bin/xdftool')
HANDLER = os.path.join(os.path.dirname(HERE), 'out', 'folderfs', 'FolderFileSystem')

def entry(path):
    """Mount entry of a filesystem (dos/filehandler.h DosEnvec): the handler reads Control only"""
    pairs = [('FileSystem', 'L:FolderFileSystem'), ('Device', 'macscsi.device'), ('Unit', '0'), ('Flags', '0'),
             ('Surfaces', '1'), ('BlocksPerTrack', '1'), ('Reserved', '0'), ('LowCyl', '0'), ('HighCyl', '0'),
             ('Buffers', '1'), ('BufMemType', '0'), ('StackSize', '16384'), ('Priority', '10'), ('GlobVec', '-1'),
             ('DosType', '0x464F4C44'), ('Control', '"%s"' % path), ('Activate', '0')]
    w = max(len(k) for k, _ in pairs)
    return ''.join('%s = %s\n' % (k.ljust(w), v) for k, v in pairs).encode('latin-1')

def main():
    argv = sys.argv[1:]
    if len(argv) < 2 or argv[0].startswith('-'): sys.exit(__doc__)
    hdf = argv[0]
    handler = HANDLER
    if '--handler' in argv:
        i = argv.index('--handler'); handler = argv[i + 1]; del argv[i:i + 2]
    if not os.path.exists(handler): sys.exit('Not found: %s (make folderfs)' % handler)
    t = tempfile.mkdtemp(prefix='folderinst')
    def x(*a, ok=False):
        r = subprocess.run([XDF, hdf] + list(a), capture_output=True, text=True)
        if r.returncode and not ok: sys.exit('Not completed: xdftool %s (%s%s)' % (' '.join(a), r.stdout, r.stderr))
        return r.returncode == 0
    def put(src, dst):
        x('delete', dst, ok=True); x('write', src, dst); print('  %s' % dst)
    icon = os.path.join(t, 'icon.info')
    have_icon = x('read', 'DEVS/DOSDrivers/PIPE.info', icon, ok=True)
    put(handler, 'L/FolderFileSystem')
    for a in argv[1:]:
        name, _, path = a.partition('=')
        if not name or ':' not in path: sys.exit('Not a folder disk: %s (NAME=PATH, PATH with a device name)' % a)
        p = os.path.join(t, name)
        with open(p, 'wb') as f: f.write(entry(path))
        put(p, 'DEVS/DOSDrivers/' + name)
        if have_icon: put(icon, 'DEVS/DOSDrivers/%s.info' % name)
    shutil.rmtree(t)

main()
