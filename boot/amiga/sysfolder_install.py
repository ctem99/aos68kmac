#!/usr/bin/env python3
"""sysfolder_install.py <hdf>: the SystemFolder command on an AmigaOS volume image.
  C/SystemFolder          the command (../out/SystemFolder: make sysfolder)
  S/Startup-Sequence      "C:SystemFolder" as its first line (left as it is when it has it)
With a system folder of this partition, or of the Macintosh's HFS partition on the boot disk, chosen in the Early
Startup Control (Hard Disk Options, System Folder) and no folder filesystem on the boot disk, the command assigns
SYS:, C:, S:, L:, LIBS:, DEVS:, FONTS:, LOCALE:, HELP: and ENVARC: to the folder and goes on in the folder's
S:Startup-Sequence; without a folder to start it returns and the partition's own Startup-Sequence goes on.
Usage: python3 -I sysfolder_install.py work/test.hdf"""
import os, platform, shutil, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
VENV = '/Volumes/osport/common/venv' + ('-arm64' if platform.machine() == 'arm64' else '')  # this host's amitools
XDF = os.environ.get('XDFTOOL', VENV + '/bin/xdftool')
LINE = b'C:SystemFolder\n'

def main():
    if len(sys.argv) != 2 or sys.argv[1].startswith('-'): sys.exit(__doc__)
    hdf = sys.argv[1]
    prog = os.path.join(HERE, '../out/SystemFolder')
    if not os.path.exists(prog): sys.exit('Not found: %s (make sysfolder)' % prog)
    t = tempfile.mkdtemp(prefix='sysfolder')
    def x(*a, ok=False):
        r = subprocess.run([XDF, hdf] + list(a), capture_output=True, text=True)
        if r.returncode and not ok: sys.exit('Not completed: xdftool %s (%s%s)' % (' '.join(a), r.stdout, r.stderr))
        return r.returncode == 0
    ss = os.path.join(t, 'ss')
    if not x('read', 'S/Startup-Sequence', ss, ok=True): sys.exit('Not read: S/Startup-Sequence of %s' % hdf)
    text = open(ss, 'rb').read()
    x('delete', 'C/SystemFolder', ok=True); x('write', prog, 'C/SystemFolder'); print('  C/SystemFolder')
    if text.split(b'\n', 1)[0].strip().lower() != LINE.strip().lower():
        with open(ss, 'wb') as f: f.write(LINE + text)
        x('delete', 'S/Startup-Sequence'); x('write', ss, 'S/Startup-Sequence'); print('  S/Startup-Sequence')
    shutil.rmtree(t)

main()
