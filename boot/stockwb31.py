"""stockwb31.py: a volume made from the six disks of Workbench 3.1, test material for the suite (tests/run.py) and the ground on which stock39.py and
stockadvsp.py install the systems of the user's reference CD. No tool that builds a hard drive or a CD uses it.
Usage: <venv>/bin/python -I stockwb31.py --adfs <the six disks as ADF files> --out <volume image> --wb31-pre <image.gz, or WB31_PRE> [--size 64Mi]"""
import argparse, gzip, hashlib, os, shutil, struct, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import hosttool, mkcd
from hosttool import Refused, read

B = 512
VOLUME = 'Workbench'
PRE = os.environ.get('WB31_PRE')          # the pre-install image, gzipped (docs/tests.md "Test volume"); not in the repository
# the six disks of Workbench 3.1: tools/wb31_hdf_install.py's name, the disk's volume name, the sha256 of the disk the port is tested with
# (rev 40.42, the dump verified in the disk collection, TOSEC's [!]), taken where a drawer has several of the name
DISKS = (('workbench', 'Workbench3.1', 'a8f167bad2897e8c7f2cfe73de7a9f8dad10c7a5b1f78ca17f818ab17278b985'),
         ('locale', 'Locale', '17afb13db1cc2f080880291b9b0a843c574c4a47a124498d694a2aa5702b5577'),
         ('extras', 'Extras3.1', '925827d324fdf231a6757d3483f38096c8e2e399f5e43f2ee94ed0eda977e97c'),
         ('fonts', 'Fonts', 'fb16055e4ab41ad044c51ce97cf808957ae5a0531b027e890f7f64912fbc1827'),
         ('storage', 'Storage3.1', 'b41a65b35779296a194da9a582165f94aad2f8085422a71ea41d60c3dd4f3539'),
         ('install', 'Install3.1', '8f54e735925d733719a321a0ddabd8fd6d1c1c3d3c0a516ed6b77dee89ac9e1e'))


def adf_volume(path):
    """the volume name of a double density disk image, None when it is none: its root block 880 (type T_SHORT 2 at 0, secondary type ST_ROOT 1
    at 508), the name as length and text at byte 432"""
    try:
        if os.path.getsize(path) != 1760 * B: return None
        with open(path, 'rb') as f: f.seek(880 * B); d = f.read(B)
    except OSError:
        return None
    if struct.unpack_from('>I', d)[0] != 2 or struct.unpack_from('>I', d, 508)[0] != 1: return None
    return d[433:433 + min(d[432], 30)].decode('latin-1')


def find(drawer):
    """({disk of DISKS: path}, what they are) of the ADFs of Workbench 3.1 in a drawer, known by their volume names whatever the files are
    called. Of several with one name the one of DISKS is taken; without it two that differ are refused"""
    try: names = sorted(os.listdir(drawer))
    except OSError as e: raise Refused('Not read: %s (the disks of Workbench 3.1: %s)' % (drawer, e.strerror))
    found = {}
    for n in names:
        p = os.path.join(drawer, n)
        v = adf_volume(p) if os.path.isfile(p) and not n.startswith('.') else None
        if v: found.setdefault(v, []).append(p)
    missing = [v for _, v, _ in DISKS if v not in found]
    if missing: raise Refused('Not found: %s in %s (Workbench 3.1 disks as ADF files, by volume name)' % (', '.join(missing), drawer))
    out, tested = {}, 0
    for k, v, want in DISKS:
        sums = {hashlib.sha256(read(p, 'disk %s' % v)).hexdigest(): p for p in reversed(found[v])}
        if want not in sums and len(sums) > 1:
            raise Refused('Not accepted: %s (different disks with the name %s: %s)' % (drawer, v, ', '.join(os.path.basename(p) for p in found[v][:3])))
        tested += want in sums
        out[k] = sums.get(want) or found[v][0]
    return out, 'the six disks of Workbench 3.1%s' % (', rev 40.42' if tested == len(DISKS) else ' (%d of them other than the ones the port is tested with)' % (len(DISKS) - tested))


def make(adfs, work, pre=None, size='64Mi'):
    """Workbench 3.1 installed from the six ADFs in the drawer adfs (find) onto a volume of that size (xdftool's size):
    tools/wb31_hdf_prep.py puts the Trashcan and the Installer's Storage.info from the pre-install image pre (.gz, default PRE) on the
    formatted volume, tools/wb31_hdf_install.py follows the hard disk path of Install3.1
    (docs/tests.md "Test volume")"""
    os.makedirs(work, exist_ok=True)
    img = os.path.join(work, 'wb31.hdf')
    if os.path.exists(img): os.remove(img)
    mkcd.xdf(img, 'create', 'size=' + size, '+', 'format', VOLUME, 'ffs')
    prep = os.path.join(work, 'wb31_pre.hdf')
    with gzip.open(pre or PRE, 'rb') as s, open(prep, 'wb') as d: shutil.copyfileobj(s, d, 1 << 22)
    mkcd.sh(mkcd.PY + [os.path.join(HERE, '..', 'tools', 'wb31_hdf_prep.py'), prep, img])
    os.remove(prep)
    disks = os.path.join(work, 'wb31_disks')
    shutil.rmtree(disks, ignore_errors=True)
    os.makedirs(disks)
    for k, p in find(adfs)[0].items(): shutil.copyfile(p, os.path.join(disks, 'amiga-wb31_%s.adf' % k))
    mkcd.sh(mkcd.PY + [os.path.join(HERE, '..', 'tools', 'wb31_hdf_install.py'), 'install', disks, img,
             os.path.join(work, 'wb31_manifest.json'), os.path.join(work, 'wb31_install.txt')])
    shutil.rmtree(disks)
    return img


def main():
    ap = argparse.ArgumentParser(description='Workbench 3.1 on a volume image from its six disks.')
    ap.add_argument('--adfs', required=True); ap.add_argument('--out', required=True)
    ap.add_argument('--wb31-pre', default=PRE); ap.add_argument('--size', default='64Mi')
    a = ap.parse_args()
    if not a.wb31_pre: raise Refused('Not given: the pre-install image (--wb31-pre <image.gz> or WB31_PRE; docs/tests.md "Test volume")')
    if not os.path.isfile(a.wb31_pre): raise Refused('Not found: %s (the pre-install image: --wb31-pre)' % a.wb31_pre)
    with tempfile.TemporaryDirectory(prefix='stockwb31-') as d: shutil.move(make(a.adfs, d, a.wb31_pre, a.size), a.out)
    print(a.out)
    return 0


if __name__ == '__main__':
    import amivol                                  # amitools, or this program started again under a Python that has it
    sys.exit(hosttool.run(main))
