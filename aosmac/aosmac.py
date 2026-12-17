#!/usr/bin/env python3
r"""aosmac: a bootable disk image of AmigaOS 3.1 for a 68040 Macintosh, built from the user's own files.

usage: aosmac build [--kickstart ROM] --hdf HDF [--p96 ARCHIVE_OR_DRAWER] [--mac-rom ROM] [--to IMAGE] [--mac q800]
                    [--parts DIR]

  --kickstart  Kickstart 3.1 40.063 (512 KB, the A500/A600/A2000 ROM), taken by its sha256 only (KS_SHA256). Without
               it the image boots the AROS ROM (AROS_DIR: aros-rom.bin at $F80000, aros-ext.bin at $E00000; its
               LICENSE and NOTICE.md in the same drawer).
  --hdf        an FFS or OFS volume image (DosType DOS\0 to DOS\7, no Rigid Disk Block) holding a Workbench 3.1
               System: the files of WB31_FILES. Read, never written: the image gets a copy.
  --p96        Picasso96 2.0: its Aminet archive (an LhA archive, read by lzh.py) or a drawer of its files, either the
               archive's Picasso96Install drawer or a drawer above it. The files of P96_FILES are taken, with the
               port's Mac.card. Without it the image has the chip set display only.
  --mac-rom    the Mac ROM of the model (its stored checksum, MODELS); with it the qemu command that runs the image is
               printed (aosmac/README.md "qemu": qemu 11.1.2 and the patch it needs). The image is built without it.
  --to         the image file, or a drawer for HD00_512.hda (the default name: BlueSCSI's HDxy_512.hda, SCSI ID x,
               LUN y, 512-byte sectors; bluescsi.com/docs/Usage); default HD00_512.hda in the current drawer.
  --mac        the Mac model (MODELS): q800, the Quadra 800 (also the Centris 650 and Quadra 650 ROM family; the port
               is tested on the Quadra 800 only).
  --parts      the compiled parts (PARTS): "make RELEASE=1 parts" puts them in boot/out/release, the default when
               the tool runs from the source; the executable (aosmac/freeze.py) holds its own, its default.

The volume copy gets the port's Amiga parts, as the install scripts put them on a volume (boot/amiga/install.py:
C:ShutDown, C:Floppy, C:LoadRecords and their Workbench tools; boot/cdfs/install.py: L:MacFileSystem with L:MacFileSystem.hfsplus and .iso, and the
DEVS:DOSDrivers entries CD0 and MAC0-MAC3; boot/p96/install.py with --p96: Picasso96 2.0 and Mac.card); every date
written on it is the volume's own last-change date (amivol.py fixed_dates), so the same inputs give the same bytes
apart from the dates of the HFS boot volume (tests/imgcmp.py). Then one image as "make single" makes it
(mkimage.build_image): the Apple partition map, the driver, the HFS boot volume, the payload (stage 2, the
cartridge, the ROM with what the cartridge takes from it, the Early Startup Control module, the hardware test)
and the volume as the AOS31_FFS partition.

Everything runs in this process (Python and amitools 0.10): no cross compiler, hfsutils, xdftool, icontool, lha or
other host program. Exit status 0: image written; 1: a file missing or not accepted (one line, LANGUAGE.md LR-06);
2: a usage error."""
import argparse, hashlib, importlib.util, os, re, shlex, shutil, struct, sys, tempfile

if getattr(sys, 'frozen', False):
    # the executable of aosmac/freeze.py: the tree's files it needs, the parts in boot/out/release among them, unpacked
    # at their source paths under sys._MEIPASS (aosmac/aosmac.spec)
    HERE = os.path.join(sys._MEIPASS, 'aosmac')
else:
    HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
BOOT = os.path.join(ROOT, 'boot')
sys.path.insert(0, HERE)
sys.path.insert(1, BOOT)
import lzh
import amivol               # amitools: started again under the amitools venv when this Python has none (amivol.py)

PARTS = os.path.join(BOOT, 'out', 'release')
AROS_DIR = os.path.join(BOOT, 'rom', 'aros')
# Kickstart 3.1 40.063 (A500/A600/A2000), 512 KB: the ROM the port is built and tested with (boot/tests/pins.py
# KS_SHA256, boot/cart/ks.rom)
KS_SHA256 = '8c8a0cf04f91b88eaf0c4f1126041987067e2286a8ee590bdbae447a8000c5ee'
KS_SIZE = 0x80000
# Mac models: qemu machine, the ROM's stored checksum (its first long: the sum of its words from offset 4;
# boot/tests/pins.py MAC_ROM_CHECKSUM), the RAM of the qemu command in MB (the test suite's, boot/tests/qemu.py MEM)
MODELS = {'q800': dict(name='Quadra 800', machine='q800', rom_checksum=0xF1ACAD13, ram=64)}
# the files that mark a Workbench 3.1 System, as Workbench 3.1's hard disk install leaves them (the test volume,
# boot/docs/tests.md "Test volume"): (path, what checks it); version.library 40 is the Workbench version
# (version.library 40.42 on Workbench 3.1), System/NoFastMem.info and Devs/DOSDrivers/PIPE.info are the icons the
# install scripts take as templates (amiga/install.py TEMPLATE, cdfs/install.py)
WB31_FILES = [('Libs/version.library', 'version 40'), ('C/LoadWB', 'load file'), ('S/Startup-Sequence', None),
              ('System/NoFastMem.info', 'icon'), ('Devs/DOSDrivers/PIPE.info', 'icon')]
# the compiled parts (Makefile PARTS, "make RELEASE=1 parts")
PART_FILES = ['macdrv.bin', 'stage1.bin', 'stage2.bin', 'alloc.txt', 'cart.bin', 'bootmenu.mod', 'hwtest/hwtest.img',
              'ShutDown', 'Floppy', 'LoadRecords', 'p96/Mac.card', 'macfs/MacFileSystem', 'macfs/MacFileSystem.hfsplus',
              'macfs/MacFileSystem.iso']
DEFAULT_NAME = 'HD00_512.hda'
# the qemu patch the images need (aosmac/README.md "qemu"): the AROS ROM reads PCR with MOVEC at its start, which
# stock qemu 11.1.2 ends with "Unimplemented control register read 0x808"; the Kickstart image needs none
QEMU_PATCH = 'qemu-m68k-movec-68040.patch'
BLUESCSI_NAME_MAX = 64       # bluescsi.com/docs/Usage (2026-12-11): longer file names are refused
B = 512
HUNK_HEADER = b'\x00\x00\x03\xf3'
ICON_MAGIC = b'\xe3\x10'


class Refused(Exception):
    """a file missing or not accepted: the text is the message (LANGUAGE.md LR-06)"""


def module(name, path):
    """boot's install scripts are all called install.py: each loaded under a name of its own"""
    spec = importlib.util.spec_from_file_location(name, path)
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m


def read(path, what):
    try:
        with open(path, 'rb') as f: return f.read()
    except OSError as e:
        raise Refused('Not read: %s (%s: %s)' % (path, what, e.strerror))


def version(data):
    """(major, minor) of a $VER string or a RomTag id string ("name 40.42 (18.2.94)"), else None"""
    m = re.search(rb'\$VER: \S+ (\d+)\.(\d+)', data) or re.search(rb'[\w.]+ (\d+)\.(\d+) \(\d+\.\d+\.\d+\)', data)
    return (int(m.group(1)), int(m.group(2))) if m else None


# ---- the Kickstart
def kickstart(path):
    """the ROM image for the payload: Kickstart 40.063 (512 KB), or the AROS ROM with its extension image (1 MB)"""
    if path is None:
        rom = read(os.path.join(AROS_DIR, 'aros-rom.bin'), 'the AROS ROM')
        ext = read(os.path.join(AROS_DIR, 'aros-ext.bin'), "the AROS ROM's extension image")
        if len(rom) != KS_SIZE or len(ext) != KS_SIZE:
            raise Refused('Not accepted: %s (the AROS ROM and its extension image are 512 KB each)' % AROS_DIR)
        return rom + ext, 'the AROS ROM (no --kickstart; %s, its licence in LICENSE and NOTICE.md there)' % AROS_DIR
    d = read(path, 'Kickstart')
    got = hashlib.sha256(d).hexdigest()
    if got == KS_SHA256: return d, 'Kickstart 3.1 40.063'
    want = 'Kickstart 3.1 40.063 (A500/A600/A2000, 512 KB, sha256 %s) is taken' % KS_SHA256
    if d[0x18:0x20] == b'AROS ROM' and len(d) >= 0x20:
        ver, rev = struct.unpack_from('>HH', d, 12)
        why = 'the AROS ROM %d.%d, taken when --kickstart is left out' % (ver, rev)
    elif d.startswith(b'AMIROMTYPE1'):
        why = 'an encrypted ROM file (AMIROMTYPE1)'
    elif len(d) == KS_SIZE and hashlib.sha256(bytes(d[i ^ 1] for i in range(len(d)))).hexdigest() == KS_SHA256:
        why = 'Kickstart 40.063 with the bytes of each word swapped'
    elif len(d) in (0x40000, 0x80000, 0x100000) and d[:2] in (b'\x11\x11', b'\x11\x14') and d[2:4] == b'\x4e\xf9':
        ver, rev = struct.unpack_from('>HH', d, 12)
        why = 'a ROM image of version %d.%d, %d KB' % (ver, rev, len(d) >> 10)
    else:
        why = 'not a Kickstart image, %d bytes' % len(d)
    raise Refused('Not accepted: %s (%s, sha256 %s; %s)' % (path, why, got, want))


# ---- the Workbench volume
def volume_kind(path):
    """the DosType of the volume image at path, refused unless OFS or FFS (DOS\\0 to DOS\\7)"""
    try:
        size = os.path.getsize(path)
        with open(path, 'rb') as f: head = f.read(B)
    except OSError as e:
        raise Refused('Not read: %s (%s)' % (path, e.strerror))
    if size % B or size < 4 * B:
        raise Refused('Not accepted: %s (%d bytes, not whole 512-byte blocks of a volume)' % (path, size))
    if head[:4] == b'RDSK':
        raise Refused('Not accepted: %s (a hard disk image with a Rigid Disk Block; a volume image, one partition, '
                      'is taken)' % path)
    if head[:3] != b'DOS' or head[3] > 7:
        t = ('DosType %s\\%d' % (head[:3].decode('latin-1'), head[3]) if head[:3].isalpha()
             else 'no DosType: its first long is $%08X' % struct.unpack_from('>I', head)[0])
        raise Refused('Not accepted: %s (%s; an FFS or OFS volume, DOS\\0 to DOS\\7, is taken)' % (path, t))
    return 'FFS' if head[3] & 1 else 'OFS'


def check_wb31(vol, name):
    """the files of WB31_FILES on the open volume"""
    for path, kind in WB31_FILES:
        if not vol.exists(path):
            raise Refused('Not found: %s on %s (a Workbench 3.1 System has it)' % (path, name))
        d = vol.read(path)
        if kind == 'version 40':
            v = version(d)
            if not v or v[0] != 40:
                raise Refused('Not accepted: %s (%s %s; Workbench 3.1 has version 40)'
                              % (name, path, '%d.%d' % v if v else 'without a version string'))
        elif kind == 'load file' and d[:4] != HUNK_HEADER:
            raise Refused('Not accepted: %s on %s (not an AmigaDOS load file)' % (path, name))
        elif kind == 'icon' and d[:2] != ICON_MAGIC:
            raise Refused('Not accepted: %s on %s (not a Workbench icon)' % (path, name))


# ---- Picasso96 2.0
P96_RTG_MAJOR = 40          # rtg.library 40.3945 of Picasso96 2.0 (resources' Picasso96-2.0/_SOURCE.md)


def p96_files(path, names):
    """{name: data} of names (paths in the Picasso96Install drawer) from the archive or drawer at path; names
    are matched without regard to case, as AmigaDOS does"""
    entries = {}
    if os.path.isdir(path):
        for top, dirs, files in os.walk(path):
            dirs.sort()
            for f in sorted(files):
                full = os.path.join(top, f)
                entries[os.path.relpath(full, path).replace(os.sep, '/')] = full
        load = lambda key: read(entries[key], 'Picasso96 2.0')
    else:
        data = read(path, 'Picasso96 2.0')
        if len(data) < 22 or data[2:4] != b'-l' or data[6:7] != b'-':
            raise Refused('Not accepted: %s (not an LhA archive nor a drawer; Picasso96 2.0 is taken as its Aminet '
                          'archive or a drawer of its files)' % path)
        try:
            got = lzh.files(data, os.path.basename(path))
        except lzh.LzhError as e:
            raise Refused(str(e))
        entries = dict((k, k) for k in got)
        load = lambda key: got[key]
    low = {}
    for k in entries: low.setdefault(k.lower(), k)
    # the drawer the files lie in: the shortest prefix before Libs/Picasso96/rtg.library
    anchor = names[0].lower()
    tops = sorted((k[:len(k) - len(anchor)] for k in low if k == anchor or k.endswith('/' + anchor)), key=len)
    top = tops[0] if tops else ''
    out = {}
    for n in names:
        k = low.get((top + n).lower())
        if k is None:
            raise Refused('Not found: %s in %s (Picasso96 2.0: its Picasso96Install drawer has it)' % (n, path))
        out[n] = load(k)
        d = out[n]
        if n.endswith('.info'):
            if d[:2] != ICON_MAGIC: raise Refused('Not accepted: %s in %s (not a Workbench icon)' % (n, path))
        elif d[:4] != HUNK_HEADER:
            raise Refused('Not accepted: %s in %s (not an AmigaDOS load file)' % (n, path))
        if n.endswith('/rtg.library'):
            v = version(d)
            if not v or v[0] != P96_RTG_MAJOR:
                raise Refused('Not accepted: %s in %s (rtg.library %s; Picasso96 2.0 has rtg.library %d)'
                              % (n, path, '%d.%d' % v if v else 'without a version string', P96_RTG_MAJOR))
    return out


# ---- the parts
def parts(d):
    for n in PART_FILES:
        if not os.path.isfile(os.path.join(d, n)):
            raise Refused('Not found: %s (the compiled parts: make RELEASE=1 parts)' % os.path.join(d, n))
    return d


def mac_rom(path, model):
    d = read(path, 'Mac ROM')
    if len(d) < 8: raise Refused('Not accepted: %s (%d bytes, not a Mac ROM)' % (path, len(d)))
    stored = struct.unpack_from('>I', d, 0)[0]
    summed = sum(struct.unpack_from('>%dH' % ((len(d) - 4) // 2), d, 4)) & 0xFFFFFFFF
    m = MODELS[model]
    if stored != summed:
        raise Refused('Not accepted: %s (stored checksum %08X, the sum of its words %08X)' % (path, stored, summed))
    if stored != m['rom_checksum']:
        raise Refused('Not accepted: %s (ROM checksum %08X; the %s ROM has %08X)' % (path, stored, m['name'], m['rom_checksum']))


def qemu_command(model, rom, image):
    m = MODELS[model]
    return ' '.join(shlex.quote(a) for a in [
        'qemu-system-m68k', '-M', m['machine'], '-m', str(m['ram']), '-bios', os.path.abspath(rom),
        '-device', 'scsi-hd,scsi-id=0,drive=hd0', '-drive', 'if=none,id=hd0,file=%s,format=raw' % os.path.abspath(image)])


def target(to):
    """the image path of --to: a drawer gets DEFAULT_NAME"""
    if to is None: return os.path.abspath(DEFAULT_NAME)
    if os.path.isdir(to): return os.path.abspath(os.path.join(to, DEFAULT_NAME))
    if not os.path.isdir(os.path.dirname(os.path.abspath(to))):
        raise Refused('Not found: %s (the drawer of the image --to names)' % os.path.dirname(os.path.abspath(to)))
    return os.path.abspath(to)


def build(a):
    out = target(a.to)
    ks, ks_what = kickstart(a.kickstart)
    pd = parts(a.parts)
    kind = volume_kind(a.hdf)
    if a.mac_rom: mac_rom(a.mac_rom, a.mac)
    p96 = None
    if a.p96:
        P96I = module('p96_install', os.path.join(BOOT, 'p96', 'install.py'))
        p96 = p96_files(a.p96, P96I.P96_FILES)
    import mkimage as MK
    AMI = module('amiga_install', os.path.join(BOOT, 'amiga', 'install.py'))
    CDFS = module('cdfs_install', os.path.join(BOOT, 'cdfs', 'install.py'))
    work = tempfile.mkdtemp(prefix='.aosmac-', dir=os.path.dirname(out))
    try:
        vol_copy = os.path.join(work, 'volume.hdf')
        print('Volume: %s (%s), copied' % (a.hdf, kind), flush=True)
        shutil.copyfile(a.hdf, vol_copy)
        try:
            with amivol.Volume(vol_copy, fixed_dates=True) as vol:
                check_wb31(vol, a.hdf)
                print('Amiga parts:', flush=True)
                AMI.install(vol, os.path.join(pd, 'ShutDown'), os.path.join(pd, 'Floppy'), os.path.join(pd, 'LoadRecords'))
                CDFS.install(vol, os.path.join(pd, 'macfs', 'MacFileSystem'))
                if p96 is not None:
                    print('Picasso96 2.0 (%s) with Mac.card:' % a.p96, flush=True)
                    P96I.install(vol, card=os.path.join(pd, 'p96', 'Mac.card'), p96=lambda n: p96[n])
        except amivol.VolError as e:
            raise Refused(str(e).replace(vol_copy, a.hdf))
        rd = lambda n: read(os.path.join(pd, n), 'compiled part')
        alloc = int(rd('alloc.txt').decode().strip(), 0)
        tmp = os.path.join(work, 'image.hda')
        img, lay = MK.build_image(os.path.join(pd, 'macdrv.bin'), rd('stage1.bin'), rd('stage2.bin'), rd('cart.bin'), ks,
                                  alloc, tmp, vol_copy, rd('bootmenu.mod'), hw=rd('hwtest/hwtest.img'))
        os.replace(tmp, out)
    finally:
        shutil.rmtree(work, ignore_errors=True)
    print('Image: %s, %d blocks (%.1f MB); %s; %s; Mac model %s' % (
        out, lay['total'], lay['total'] * B / 1e6, ks_what,
        'Picasso96 2.0 with Mac.card' if p96 is not None else 'chip set display only (no --p96)', MODELS[a.mac]['name']))
    name = os.path.basename(out)
    if len(name) > BLUESCSI_NAME_MAX:
        print('Note: %s has %d characters; BlueSCSI takes file names of at most %d' % (name, len(name), BLUESCSI_NAME_MAX))
    if a.mac_rom:
        print('qemu 11.1.2 with boot/tests/%s (aosmac/README.md "qemu"):' % QEMU_PATCH)
        print('  ' + qemu_command(a.mac, a.mac_rom, out))
    return 0


def main(argv=None):
    ap = argparse.ArgumentParser(prog='aosmac', description='Builds a bootable AmigaOS 3.1 disk image for a 68040 Macintosh.')
    sub = ap.add_subparsers(dest='cmd', required=True)
    b = sub.add_parser('build', help='build the image')
    b.add_argument('--kickstart', help='Kickstart 3.1 40.063 (512 KB); without it the AROS ROM')
    b.add_argument('--hdf', required=True, help='a Workbench 3.1 volume image (FFS or OFS)')
    b.add_argument('--p96', help='Picasso96 2.0: its LhA archive or a drawer of its files')
    b.add_argument('--mac-rom', help='the Mac ROM: prints the qemu command that runs the image')
    b.add_argument('--to', help='the image file, or a drawer for %s (default: %s here)' % (DEFAULT_NAME, DEFAULT_NAME))
    b.add_argument('--mac', default='q800', help='the Mac model: %s' % ', '.join(MODELS))
    b.add_argument('--parts', default=PARTS, help='the compiled parts (default %(default)s)')
    a = ap.parse_args(argv)
    if a.mac not in MODELS:
        ap.error('--mac %s: not a known model (%s)' % (a.mac, ', '.join('%s, the %s' % (k, v['name']) for k, v in MODELS.items())))
    try:
        return build(a)
    except Refused as e:
        print(str(e), file=sys.stderr)
        return 1


if __name__ == '__main__':
    sys.exit(main())
