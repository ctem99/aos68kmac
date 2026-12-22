#!/usr/bin/env python3
"""quadra1.py: the test card for a run on the real Mac (quadra1/sheet.md): a single image that starts a Workbench
with Picasso96, Mac.card, C:HWProbe, C:akitest and the script S:Quadra1 (quadra1/), and a CD image for HWProbe PDMA.

usage: python3 -I bench/hwprobe/quadra1.py --hdf <volume> --out <folder>

<volume>: an AmigaOS volume image (copied, never written); Picasso96 and Mac.card are installed into the copy.
<folder>: gets HD00_512.hda (SCSI ID 0), "CD3 PDMA.iso" (SCSI ID 3, 8 MB of random data) and Sheet.txt; it must not
hold them yet. S:Quadra1-Build on the volume names the commit the image was built from.
Builds with make first (all, p96, hwprobe, akitest)."""
import argparse, os, shutil, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
BOOT = os.path.dirname(os.path.dirname(HERE))
sys.path.append(BOOT)
import amivol                    # starts this script again under the amitools venv when it has to: before any work
SCRIPTS = ('Quadra1', 'Quadra1-Run', 'Quadra1-Step', 'Q', 'CD32')


def sh(cmd, **kw):
    subprocess.run([str(c) for c in cmd], check=True, **kw)


def commit():
    g = lambda *a: subprocess.run(['git', '-C', BOOT] + list(a), check=True, capture_output=True, text=True).stdout.strip()
    base = subprocess.run(['git', '-C', BOOT, 'merge-base', 'HEAD', 'bugs'], capture_output=True, text=True).stdout.strip()
    return 'build %s%s%s' % (g('rev-parse', '--short=12', 'HEAD'), ', from bugs ' + base[:12] if base else '',
                             ', with uncommitted changes' if g('status', '--porcelain') else '')


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--hdf', required=True)
    ap.add_argument('--out', required=True)
    a = ap.parse_args()
    out = os.path.abspath(a.out)
    img, iso, wb = (os.path.join(out, n) for n in ('HD00_512.hda', 'CD3 PDMA.iso', 'wb.hdf'))
    for p in (img, iso, wb):
        if os.path.exists(p): sys.exit('Not built: %s exists' % p)
    os.makedirs(out, exist_ok=True)
    build = commit()
    sh(['make', '-s', '-C', BOOT, '-j4', 'all', 'p96', 'hwprobe', 'akitest'])
    shutil.copyfile(a.hdf, wb)
    sh([sys.executable, '-I', os.path.join(BOOT, 'p96', 'install.py'), wb])
    sh([sys.executable, '-I', os.path.join(HERE, 'install.py'), wb])
    with amivol.Volume(wb) as vol:
        for n in SCRIPTS:
            with open(os.path.join(HERE, 'quadra1', n), 'rb') as f: vol.write('S/' + n, f.read())
        with open(os.path.join(BOOT, 'out', 'akitest'), 'rb') as f: vol.write('C/akitest', f.read())
        vol.write('S/Quadra1-Build', (build + '\n').encode())
    sh(['make', '-s', '-C', BOOT, 'single', 'AMIGA_PART=' + wb, 'SINGLE=' + img])
    os.remove(wb)
    tree = os.path.join(out, 'cd')
    os.makedirs(tree, exist_ok=True)
    with open(os.path.join(tree, 'random.dat'), 'wb') as f: f.write(os.urandom(8 << 20))
    sh(['hdiutil', 'makehybrid', '-quiet', '-iso', '-iso-volume-name', 'PDMA', '-o', iso, tree])
    shutil.rmtree(tree)
    shutil.copyfile(os.path.join(HERE, 'quadra1', 'sheet.md'), os.path.join(out, 'Sheet.txt'))
    print('%s: %s, %s, Sheet.txt' % (out, os.path.basename(img), os.path.basename(iso)))
    print(build)


if __name__ == '__main__':
    main()
