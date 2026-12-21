#!/usr/bin/env python3
"""mkcd.py: the install CD (route B of analysis/roadmap_1.0.md, section 4): a CD image with an Apple partition map
that a 68040 Mac boots like a Mac OS CD, and one read-only AmigaOS partition per system, each sized to its files.

The Mac ROM loads the driver (macdrv/macdrv.S) and the boot blocks of the HFS partition (stage 1), stage 1 the
payload (stage 2, the Kickstart extension, Kickstart); macscsi.device mounts the AmigaOS partitions and DH0:,
the install system, boots. Its Workbench starts the installer (amiga/installer.c), which partitions a disk the
same way (the Mac part from the file "Mac Boot", then one partition per system) and copies the systems.

Layout (byte offsets; the CD has 2048-byte blocks, a drive may also be set to 512-byte blocks):
  0        driver descriptor map: sbBlkSize 512, sbBlkCount, one driver at block 64 (ddSize in 512-byte blocks)
  512      partition map of 512-byte blocks, entries 1-3: Apple_partition_map, Apple_Driver (block 64),
           Apple_HFS; read by the ROM on a drive set to 512-byte blocks
  2048     partition map of 2048-byte blocks, entry k at byte 2048 k (k = 1..15): Apple_partition_map,
           Apple_Driver (block 64), Apple_HFS, AOS31_Payload, AOS31_FFS for the install system and each system;
           read by the ROM on a drive with 2048-byte blocks, by macscsi.device and by the installer (as on
           Mac OS CDs, whose maps come in both block sizes)
  32768    the driver at 512-byte block 64
  131072   the driver at 2048-byte block 64. The ROM reads ddSize blocks of sbBlkSize bytes from block ddBlock
           in the drive's own blocks and ignores the rest of a larger block (OS/SCSIMgr/SCSIBoot.a SRead:
           SCSIComplete's phase error; OS/SCSIMgr4pt3/BootItt.c ScRead: data run error), so each drive finds
           a copy at block 64 of its block size
  163840   Apple_HFS boot volume (4 MB; boot blocks = stage 1; the report files of mkimage.py)
  ...      AOS31_Payload (stage 2, cartridge, Kickstart, Early Startup Control module, tables), then the
           AmigaOS partitions, each starting on a whole MB with a size in whole MB (cylinders of 2048 blocks;
           FFS of Kickstart 3.1 takes at most 65535 cylinders)

Systems (SYSTEMS): Workbench 3.1 installed from the six ADFs (tools/wb31_hdf_install.py), OS 3.9, ClassicWB ADVSP and
ClassicWB OS 3.9 from volume images of those systems (stock39.py, stockadvsp.py). They go on the CD without anything of
the port; two things differ from the source: the volume's name (SYSTEMS), so that several on one disk are told apart, and
the name of the file .backdrop (hide_backdrop). A ClassicWB package that its installer has not set up is refused.
The install system is the Workbench 3.1 system with Picasso96 2.0 and this build's Mac.card (p96/install.py), ShutDown,
Floppy and LoadRecords (amiga/install.py), plus the drawer Install: Install (the installer, also in WBStartup),
InstallExtras and Extras (the port's additions, one drawer each: extras.py), Mac Boot (without the
zeros of the save states' slot files, about 20 MB, which the installer writes: leave_out), Systems.
Partition images are copied file by file (amitools Repacker: names, protection bits, comments and dates kept)
into volumes of their used size plus 1 % and 256 blocks, in whole MB.

Usage (amitools: the venv python; a release build first: make RELEASE=1 cdparts, or --make-parts):
  python -I mkcd.py --out out/release/Install.iso (--adfs DIR | --wb31 HDF) [--os39retail HDF] [--advsp HDF] [--os39 HDF]
                    [--ks ROM] [--p96 ARCHIVE_OR_DRAWER] [--kickstarts FILE... [--unknown-kickstarts]] [--archives DRAWER]
                    [--build out/release] [--make-parts] [--systems wb31,os39retail,advsp,os39] [--wb31-pre GZ] [--work DIR]
                    [--keep] [--autorun ARGS]
Exit status 0: image written; 1: a file missing or not accepted (one line, LANGUAGE.md LR-06); 2: a usage error.
Python: build_cd(out, build, ks, systems, work, adfs=..., images={...}) returns the layout (mkcd.Layout). What the window
(../aosmac/aosmac_gui.py) asks before a build: kickstart, workbench_adfs, system, picasso96, archives, size, target; after it: use."""
import argparse, hashlib, os, shutil, struct, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import mkimage as MK
import hosttool, kickstarts
from hosttool import Refused

B = 512
CDB = 2048
XDF = os.environ.get('XDFTOOL', os.path.join(os.path.dirname(sys.executable), 'xdftool'))
PY = [sys.executable, '-I']
DRV_BLOCK = 64                 # ddBlock: 512-byte block 64 and 2048-byte block 64 hold the driver
HFS_AT = 80                    # 2048-byte block of the HFS boot volume
MAP_MAX = 15                   # entries of the 2048-byte map (blocks 1-15, below the driver at byte 32768)
ALIGN = 2048                   # AmigaDOS partitions: start and size in whole MB (cart/scsi.c mount_part1)

# key, partition name (map), title (installer), volume name. The last one is the source's own for Workbench 3.1 and
# ClassicWB OS 3.9, whose S:Minboot-Sequence has ENVARC: in S:Env-Archive, where AmiDock's programs are named "System:...";
# OS 3.9's source is "Workbench" too, ClassicWB ADVSP's "System": nothing that their startup runs names either
SYSTEMS = {
    'wb31': ('Workbench 3.1', 'Workbench 3.1', 'Workbench'),
    'os39retail': ('OS 3.9', 'OS 3.9', 'Workbench3.9'),
    'advsp': ('ClassicWB ADVSP', 'ClassicWB ADVSP', 'ClassicWB3.1'),
    'os39': ('ClassicWB OS 3.9', 'ClassicWB OS 3.9', 'System'),
}
VERSIONS = {'Workbench 3.1': 40, 'OS 3.9': 45, 'ClassicWB ADVSP': 40, 'ClassicWB OS 3.9': 45}      # of Libs/version.library, by title
BACKDROP, HIDDEN = '.backdrop', 'backdrop.install'      # hide_backdrop; amiga/installer.c S_HIDDEN, S_BACKDROP
INSTALL = ('Install', 'Install')   # partition name, volume name
# the file's name when --out names a drawer: BlueSCSI's CDx for SCSI ID x (bluescsi.com/docs/Usage "Image Files", 2026-12-21)
ISO_NAME = 'CD3 AmigaOS Install.iso'
# the Kickstarts the port is built and tested with (tests/pins.py KS_ROMS), by sha256
KS_TAKEN = ('6d43840d4099a74170ea0f0425b6257c3891ebcaa39c4d1840075a9ab22b5707', '71236ed62c85394a3ad7d0d8d65405bac7a10083e06ba6b82120dacc7a00fe9a',
            '8c8a0cf04f91b88eaf0c4f1126041987067e2286a8ee590bdbae447a8000c5ee')
# the six disks of Workbench 3.1: tools/wb31_hdf_install.py's name, the disk's volume name, the sha256 of the disk the port is tested with
# (rev 40.42, the dump verified in the disk collection, TOSEC's [!]), taken where a drawer has several of the name
DISKS = (('workbench', 'Workbench3.1', 'a8f167bad2897e8c7f2cfe73de7a9f8dad10c7a5b1f78ca17f818ab17278b985'),
         ('locale', 'Locale', '17afb13db1cc2f080880291b9b0a843c574c4a47a124498d694a2aa5702b5577'),
         ('extras', 'Extras3.1', '925827d324fdf231a6757d3483f38096c8e2e399f5e43f2ee94ed0eda977e97c'),
         ('fonts', 'Fonts', 'fb16055e4ab41ad044c51ce97cf808957ae5a0531b027e890f7f64912fbc1827'),
         ('storage', 'Storage3.1', 'b41a65b35779296a194da9a582165f94aad2f8085422a71ea41d60c3dd4f3539'),
         ('install', 'Install3.1', '8f54e735925d733719a321a0ddabd8fd6d1c1c3d3c0a516ed6b77dee89ac9e1e'))
# what the extras are made from besides the build: the variable each install script takes its archive from, the archive
ARCHIVES = (('AMITCP_LHA', 'AmiTCP-bin-30b2.lha'), ('CAMD_LHA', 'camd40.lha'), ('DISKIMAGE_TBZ', 'diskimage.m68k-aos.tar.bz2'))
ARCHIVES_AT = '/Volumes/osport/resources/soft/amigaos/m68k/aminet'
# the compiled parts every CD has (Makefile cdparts); what an extra misses of the build, install_extras says
PART_FILES = ('macdrv.bin', 'stage1.bin', 'stage2.bin', 'cart.bin', 'alloc.txt', 'bootmenu.mod', 'p96/Mac.card', 'ShutDown', 'Floppy', 'LoadRecords',
              'Install', 'InstallExtras')
MB = ALIGN * B
BOOT_MB, INSTALL_MB, WB31_MB = 6, 10, 4        # docs/install.md "Size": the boot part, the Install partition beyond its Workbench 3.1, that one
PRE = os.environ.get('WB31_PRE') or os.path.join(HERE, '..', 'analysis', 'evidence', 'wb31_hdf_install', 'WB31-CLEAN.pre-install.hdf.gz')


def sh(cmd, env=None):
    try: r = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, env=dict(os.environ, **(env or {})))
    except OSError as e: raise Refused('Not started: %s (%s)' % (cmd[0], e.strerror))
    if r.returncode:
        raise Refused('Not completed: %s (exit %d: %s)' % (' '.join(cmd[:4]), r.returncode, r.stdout.strip()[-800:]))
    return r.stdout


def clone(src, dst):
    if os.path.exists(dst): os.remove(dst)
    if subprocess.run(['cp', '-c', src, dst], stderr=subprocess.DEVNULL).returncode:
        shutil.copyfile(src, dst)


def xdf(img, *args):
    return sh([XDF, img] + list(args))


def repack(src, dst, name=None):
    """dst = the volume of src copied file by file into a volume of the used size plus 1 % and 256 blocks,
    in whole MB (2048 blocks: cylinders of 2048 blocks for macscsi.device, at most 65535 of them for FFS);
    name relabels it. Returns the blocks of dst and the blocks in use."""
    from amitools.fs.Repacker import Repacker
    r = Repacker(src)
    if not r.create_in(): raise Refused('Not read: %s (no AmigaDOS volume)' % src)
    used = r.in_volume.get_used_blocks()
    n = (used + used // 100 + 256 + ALIGN - 1) // ALIGN * ALIGN
    blk = r.create_out_blkdev(dst, options={'size': n * B})
    r.create_out_volume()
    r.repack()
    if name is not None:
        from amitools.fs.FSString import FSString
        r.out_volume.relabel(FSString(name))
    r.out_volume.close(); r.out_blkdev.close()
    r.in_volume.close(); r.in_blkdev.close()
    size = os.path.getsize(dst)
    assert size % (ALIGN * B) == 0, 'repacked volume not whole MB'
    return size // B, used


def add_tools(img, build):
    """what the install system has of the port: Picasso96 2.0 with this build's Mac.card, for a Workbench on the Mac's own
    display, whose size the installer's window needs; ShutDown, Floppy and LoadRecords"""
    sh(PY + [os.path.join(HERE, 'p96', 'install.py'), img], env={'MAC_CARD': os.path.join(build, 'p96', 'Mac.card')})
    sh(PY + [os.path.join(HERE, 'amiga', 'install.py'), img, '--build', build])


def mbs(used):
    """the MB of a partition for so many blocks in use (repack)"""
    return (used + used // 100 + 256 + ALIGN - 1) // ALIGN


def system(path, title):
    """(what the volume image at path is, the MB it takes on the CD), refused when it is no system. A ClassicWB package as
    downloaded starts its installer, which asks for disks or a second system, and no Workbench"""
    import amivol
    kind = hosttool.volume_kind(path)
    try:
        with amivol.Volume(path, read_only=True) as v:
            text, lib = v.read('S/Startup-Sequence'), v.read('Libs/version.library')
            name, used = v.vol.get_volume_name(), v.vol.get_used_blocks()
    except amivol.VolError as e:
        raise Refused('Not a system: %s (%s)' % (title, e))
    if text.startswith(b';Install ClassicWB'):
        raise Refused('Not set up: %s is the ClassicWB package as downloaded (its S/Startup-Sequence is its installer). Its own '
                         'installer has to run first: stockadvsp.py and stock39.py do it, docs/install.md "The stock volumes"' % title)
    v = hosttool.version(lib) or (0, 0)
    return '%s volume "%s", system version %d.%d, %d MB on the CD%s' % (kind, name, v[0], v[1], mbs(used), '' if v[0] == VERSIONS[title] else
        '. Note: %s has system version %d' % (title, VERSIONS[title])), mbs(used)


def hide_backdrop(img):
    """Workbench shows the icons that a volume's .backdrop names ("Leave Out") on its own backdrop, of every volume it finds:
    on the CD the file has another name, which the installer changes back on the disk (amiga/installer.c put_backdrop)"""
    import amivol
    with amivol.Volume(img) as v:
        if v.exists(BACKDROP): v.rename(BACKDROP, HIDDEN)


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


def wb31_disks(drawer):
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
    if missing: raise Refused('Not found: %s in %s (ADF files of the Workbench 3.1 disks, by volume name)' % (', '.join(missing), drawer))
    out, tested = {}, 0
    for k, v, want in DISKS:
        sums = {hashlib.sha256(hosttool.read(p, 'disk %s' % v)).hexdigest(): p for p in reversed(found[v])}
        if want not in sums and len(sums) > 1:
            raise Refused('Not accepted: %s (different disks with the name %s: %s)' % (drawer, v, ', '.join(os.path.basename(p) for p in found[v][:3])))
        tested += want in sums
        out[k] = sums.get(want) or found[v][0]
    return out, 'the six disks of Workbench 3.1%s' % (', rev 40.42' if tested == len(DISKS) else ' (%d of them other than the ones the port is tested with)' % (len(DISKS) - tested))


def workbench_adfs(drawer, pre=None):
    """what the disks in the drawer are, refused when Workbench 3.1 cannot be installed from them (make_wb31)"""
    text = wb31_disks(drawer)[1]
    if not os.path.isfile(pre or PRE):
        raise Refused('Not found: %s (the image with the Trashcan and the icon of Storage, for a Workbench 3.1 from its disks: DESIGN.md D6). '
                      'An installed Workbench 3.1 volume is taken without it' % os.path.normpath(pre or PRE))
    return text


def make_wb31(adfs, work, build, pre, size='64Mi'):
    """Workbench 3.1 installed from the six ADFs in the drawer adfs (wb31_disks) onto a volume of that size (xdftool's size):
    tools/wb31_hdf_prep.py puts the Trashcan and the Installer's Storage.info from the pre-install image pre (.gz) on the
    formatted volume, tools/wb31_hdf_install.py follows the hard disk path of Install3.1
    (DESIGN.md D6)"""
    img = os.path.join(work, 'wb31.hdf')
    if os.path.exists(img): os.remove(img)
    xdf(img, 'create', 'size=' + size, '+', 'format', SYSTEMS['wb31'][2], 'ffs')
    prep = os.path.join(work, 'wb31_pre.hdf')
    import gzip
    with gzip.open(pre, 'rb') as s, open(prep, 'wb') as d: shutil.copyfileobj(s, d, 1 << 22)
    sh(PY + [os.path.join(HERE, '..', 'tools', 'wb31_hdf_prep.py'), prep, img])
    os.remove(prep)
    disks = os.path.join(work, 'wb31_disks')
    shutil.rmtree(disks, ignore_errors=True)
    os.makedirs(disks)
    for k, p in wb31_disks(adfs)[0].items(): shutil.copyfile(p, os.path.join(disks, 'amiga-wb31_%s.adf' % k))
    sh(PY + [os.path.join(HERE, '..', 'tools', 'wb31_hdf_install.py'), 'install', disks, img,
             os.path.join(work, 'wb31_manifest.json'), os.path.join(work, 'wb31_install.txt')])
    shutil.rmtree(disks)
    return img


def tool_icon(img, tooltypes=()):
    """a Workbench tool icon (amiga/install.py tool_icon on the volume's System/NoFastMem.info) with the tool
    types given (workbench/workbench.h DiskObject: do_ToolTypes +54; the array after the gadget images: its
    size in bytes ((n + 1) * 4), then each string as its length with the NUL and its bytes)"""
    sys.path.insert(0, os.path.join(HERE, 'amiga'))
    t = tempfile.mkdtemp(prefix='cdicon')
    p = os.path.join(t, 'tpl.info')
    xdf(img, 'read', 'System/NoFastMem.info', p)
    d = open(p, 'rb').read()
    shutil.rmtree(t)
    assert d[:2] == b'\xe3\x10' and struct.unpack_from('>I', d, 66)[0] == 0
    def image_end(q):
        w, h, depth = struct.unpack_from('>hhh', d, q + 4)
        return q + 20 + (((w + 15) // 16) * 2 * h * depth if struct.unpack_from('>I', d, q + 10)[0] else 0)
    q = 78
    render, select = struct.unpack_from('>II', d, 22)
    if render: q = image_end(q)
    if select: q = image_end(q)
    out = bytearray(d[:q])
    out[48] = 3                                          # do_Type WBTOOL
    struct.pack_into('>II', out, 50, 0, 0)               # no default tool, no tool types
    struct.pack_into('>ii', out, 58, -0x80000000, -0x80000000)
    struct.pack_into('>I', out, 74, 16384)               # do_StackSize
    if tooltypes:
        struct.pack_into('>I', out, 54, 1)
        out += struct.pack('>I', (len(tooltypes) + 1) * 4)
        for t in tooltypes:
            b = t.encode('latin-1') + b'\0'
            out += struct.pack('>I', len(b)) + b
    return bytes(out)


def install_extras(wb31_img, build, kicks=()):
    """the extras of the port and the command InstallExtras that puts them on a system (extras.py drawers), as
    make_install takes them; kicks: the user's Kickstart files, an extra of their own"""
    import amivol
    import extras
    try:
        with amivol.Volume(wb31_img) as t: return extras.drawers(build, os.path.join(HERE, 'out'), t, kicks)
    except (amivol.VolError, OSError) as e:
        raise Refused('Not made: the extras of the install system (%s)' % e)


def make_install(wb31_img, work, installer, macboot, systems_txt, autorun=None, port=None):
    """the install system: a copy of the Workbench 3.1 system wb31_img (with add_tools) with the drawer Install (with the
    extras port: install_extras) and the installer in WBStartup; autorun (test images): S:User-Startup runs
    "Install <autorun>" with its output and return code on SER: instead"""
    img = os.path.join(work, 'install.hdf')
    clone(wb31_img, img)
    xdf(img, 'relabel', INSTALL[1])
    t = tempfile.mkdtemp(prefix='cdinst')
    icon = os.path.join(t, 'Install.info')
    open(icon, 'wb').write(tool_icon(img))
    wbicon = os.path.join(t, 'WBStartup.info')
    open(wbicon, 'wb').write(tool_icon(img, ['DONOTWAIT']))   # Workbench does not wait for it to return
    mb = os.path.join(t, 'Mac Boot'); open(mb, 'wb').write(macboot)
    st = os.path.join(t, 'Systems'); open(st, 'w', encoding='latin-1').write(systems_txt)
    xdf(img, 'makedir', 'Install')
    files = [(mb, 'Install/Mac Boot'), (st, 'Install/Systems')]
    if installer:
        files += [(installer, 'Install/Install'), (icon, 'Install/Install.info')]
        if autorun is None:
            files += [(installer, 'WBStartup/Install'), (wbicon, 'WBStartup/Install.info')]
        else:
            us = os.path.join(t, 'User-Startup')
            open(us, 'w').write('SYS:Install/Install %s >SER:\nEcho "Install return code $RC" >SER:\n' % autorun)
            files += [(us, 'S/User-Startup')]
    for src, dst in files:
        xdf(img, 'write', src, dst)
    shutil.rmtree(t)
    if port:
        import amivol
        import extras
        with amivol.Volume(img) as vol: extras.put(vol, *port)
    return img


class Layout(dict):
    pass


def scan_own(out, layout, work):
    """trace scan (tests/scan.py) of the CD's own parts: the maps, the driver, the HFS boot volume, the payload,
    the install system and Workbench 3.1, which end where the first carried system (ClassicWB) begins; the
    carried file trees hold third-party text the word list also matches. Returns scan.py's exit status."""
    own_end = layout['total']
    for pname, st, blocks in layout['parts']:
        if pname not in (INSTALL[0], SYSTEMS['wb31'][0]):
            own_end = min(own_end, st)
    part = os.path.join(work, 'own.img')
    with open(out, 'rb') as s, open(part, 'wb') as d:
        left = own_end * B
        while left:
            b = s.read(min(left, 1 << 22))
            if not b: break
            d.write(b); left -= len(b)
    r = subprocess.run([sys.executable, '-I', os.path.join(HERE, 'tests', 'scan.py'), part])
    os.remove(part)
    return r.returncode


def boot_parts(build, ks):
    """the boot pieces of the release build directory build and the Kickstart ROM file ks, as mkimage.build_image takes
    them: (stage 1, stage 2, cartridge, ROM, stage 1's allocation, menu module, hardware test, other modules), the
    fonts of stage 2 and the hardware test filled from the ROM"""
    rd = MK.rd
    s1, s2, cart = (rd(os.path.join(build, n)) for n in ('stage1.bin', 'stage2.bin', 'cart.bin'))
    menu = rd(os.path.join(build, 'bootmenu.mod'))
    mods = [rd(p) if os.path.exists(p) else None for p in (os.path.join(build, 'drives.mod'), os.path.join(build, 'folderfs', 'FolderFileSystem'),
                                                           os.path.join(build, 'macfs', 'MacFileSystem'))]
    hwp = os.path.join(build, 'hwtest', 'hwtest.img')
    hw = rd(hwp) if os.path.exists(hwp) else b''
    alloc = int(open(os.path.join(build, 'alloc.txt')).read().strip(), 0)
    ksd = rd(ks)
    s2, hw = MK.rom_parts(s2, hw, ksd)
    return s1, s2, cart, ksd, alloc, menu, hw, mods


def mac_part(build, parts):
    """(image, layout) of the Mac part of an installed disk: the boot disk of mkimage.py without an Amiga partition"""
    s1, s2, cart, ksd, alloc, menu, hw, mods = parts
    return MK.build_image(os.path.join(build, 'macdrv.bin'), s1, s2, cart, ksd, alloc, menu=menu, hw=hw, mods=mods)


def leave_out(img, lay):
    """the file "Mac Boot" from mac_part's image: without the blocks of zeros of the save states' slot files (all but
    the first block of each, its head: mkimage.state_file). The map's last block, which the installer clears before it
    writes the map, holds what is left out (amiga/installer.c read_runs): 'MBRL', version 1, the image's blocks, the
    number of runs, per run its first block and its blocks; last the complement of the sum of the longs before it"""
    at, n = MK.HFS_START, lay['hfs_blocks']
    vol = img[at * B:(at + n) * B]
    runs = []
    for i in range(MK.STATES if n >= MK.HFS_BLOCKS else 0):        # as mkimage.build_image
        st, cnt = MK.hfs_extent(vol, 'State %d' % (i + 1))
        runs.append((at + st + 1, cnt - 1))
    runs.sort()
    assert not any(img[63 * B:64 * B]), 'the last block of the partition map is in use'
    t = bytearray(B)
    struct.pack_into('>4s3I', t, 0, b'MBRL', 1, len(img) // B, len(runs))
    out, done = bytearray(), 0
    for k, (first, blocks) in enumerate(runs):
        assert not any(img[first * B:(first + blocks) * B]), 'a slot file holds more than its head'
        struct.pack_into('>2I', t, 16 + 8 * k, first, blocks)
        out += img[done * B:first * B]
        done = first + blocks
    out += img[done * B:]
    struct.pack_into('>I', t, 508, ~sum(struct.unpack('>127I', t[:508])) & 0xFFFFFFFF)
    out[63 * B:64 * B] = t
    return bytes(out)


def build_cd(out, build, ks, systems, work, adfs=None, images=None, installer=None, pre=None, autorun=None, kicks=()):
    """the CD image at out. build: a release build directory (macdrv.bin, stage1.bin, stage2.bin, cart.bin,
    bootmenu.mod, drives.mod, folderfs/FolderFileSystem and macfs/MacFileSystem when built, alloc.txt, p96/Mac.card, hwtest/hwtest.img when built,
    and what the extras are made from: extras.py table); ks: the Kickstart ROM file; systems: keys of SYSTEMS in partition
    order; images: {key: volume image} for the systems not built from ADFs; adfs: the ADF drawer for wb31 (and
    the install system); installer: the installer program or None; kicks: kickstarts.collect's items, an extra. Returns the layout."""
    images = images or {}
    os.makedirs(work, exist_ok=True)
    drv = MK.rd(os.path.join(build, 'macdrv.bin'))
    boot = boot_parts(build, ks)
    s1, s2, cart, ksd, alloc, menu, hw, mods = boot
    assert len(drv) <= CDB, 'driver larger than one 2048-byte block'

    macboot = leave_out(*mac_part(build, boot))

    # systems, full size first, then repacked
    for k in images: print('%s: %s' % (SYSTEMS[k][1], system(images[k], SYSTEMS[k][1])[0]), flush=True)
    for k in images:
        copy = os.path.join(work, k + '.hdf')
        clone(images[k], copy)
        os.chmod(copy, 0o644)
    wb31 = os.path.join(work, 'wb31.hdf')
    if 'wb31' not in images:
        print('Workbench 3.1: installed from its six disks in %s' % adfs, flush=True)
        make_wb31(adfs, work, build, pre or PRE)
    parts, sizes = [], {}
    for k in systems:
        dst = os.path.join(work, k + '.min.hdf')
        print('%s: copied file by file' % SYSTEMS[k][1], flush=True)
        blocks, used = repack(os.path.join(work, k + '.hdf'), dst, SYSTEMS[k][2])
        hide_backdrop(dst)
        parts.append((k, SYSTEMS[k][0], dst, blocks))
        sizes[k] = used

    # partition starts (512-byte blocks, multiples of 4)
    hfs_start = HFS_AT * 4
    pay_start = hfs_start + MK.HFS_BASE         # the CD's own volume holds no slot files for save states
    pay, cart_off, ks_off = MK.payload(bytearray(s2), cart, ksd, alloc, hw)
    part, lay = MK.payload_part(pay, menu, pay_start, end_align=ALIGN, hw=hw, mods=mods)
    inst_start = pay_start + lay['blocks']
    # the install system needs the system starts (Systems file) before it is repacked; its size is that of the
    # Workbench 3.1 system plus the drawer Install: it is built, repacked, and the others follow it
    def systems_file(first):
        lines, at = [], first
        for k, pname, path, blocks in parts:
            used_kb = sizes[k] // 2
            lines.append('%d %d %d %s\t%s\n' % (at, blocks, used_kb, SYSTEMS[k][2], SYSTEMS[k][1]))
            at += blocks
        return ''.join(lines)
    # two passes: the install system's size depends on its files, the Systems file on its size (fixed width
    # numbers would also do; the second pass only changes digits inside the drawer)
    print('Install: the install system with the extras', flush=True)
    inst_blocks, port = 0, install_extras(wb31, build, kicks)
    base = os.path.join(work, 'install_base.hdf')
    clone(wb31, base)
    import amivol
    with amivol.Volume(base) as v: v.delete(BACKDROP)
    add_tools(base, build)
    for _ in range(3):
        txt = systems_file(inst_start + inst_blocks)
        inst_full = make_install(base, work, installer, macboot, txt, autorun, port)
        nb, _ = repack(inst_full, os.path.join(work, 'install.min.hdf'), INSTALL[1])
        if nb == inst_blocks: break
        inst_blocks = nb
    else:
        raise Refused('Not completed: install system size (no fixed point)')
    allparts = [('install', INSTALL[0], os.path.join(work, 'install.min.hdf'), inst_blocks)] + parts
    starts, at = [], inst_start
    for k, pname, path, blocks in allparts:
        starts.append(at); at += blocks
    total = at
    assert total % 4 == 0

    hfs, rpt = MK.boot_volume(s1, s2, cart_off, lay, b'AmigaOS', hfs_blocks=MK.HFS_BASE, hfs_start=hfs_start, states=0)

    # partition maps
    n2 = 4 + len(allparts)
    assert n2 <= MAP_MAX, 'more partitions than the map of 2048-byte blocks holds'
    ddm = MK.ddm(total, 512, DRV_BLOCK, (len(drv) + B - 1) // B)
    m512 = [MK.pm_entry(1, 3, b'Apple', b'Apple_partition_map', 0x37, 3),
            MK.driver_entry(drv, 3, DRV_BLOCK, 4),
            MK.pm_entry(hfs_start, MK.HFS_BASE, b'AmigaOS', b'Apple_HFS', 0xB7, 3)]
    m2048 = [MK.pm_entry(1, MAP_MAX, b'Apple', b'Apple_partition_map', 0x37, n2),
             MK.driver_entry(drv, n2, DRV_BLOCK, 1),
             MK.pm_entry(HFS_AT, MK.HFS_BASE // 4, b'AmigaOS', b'Apple_HFS', 0xB7, n2),
             MK.pm_entry(pay_start // 4, lay['blocks'] // 4, b'AmigaOS Boot', b'AOS31_Payload', 0x33, n2)]
    for (k, pname, path, blocks), st in zip(allparts, starts):
        m2048.append(MK.pm_entry(st // 4, blocks // 4, pname.encode('latin-1'), b'AOS31_FFS', 0x33, n2))

    print('Image: %d MB' % (total // ALIGN), flush=True)
    with open(out, 'wb') as f:
        f.truncate(total * B)
        def put(off, data):
            f.seek(off); f.write(data)
        put(0, ddm)
        for i, e in enumerate(m512): put((i + 1) * B, e)
        for i, e in enumerate(m2048): put((i + 1) * CDB, e)
        put(DRV_BLOCK * B, drv)
        put(DRV_BLOCK * CDB, drv)
        put(hfs_start * B, hfs)
        put(pay_start * B, part)
        put(lay['rpt'] * B, rpt)
        for (k, pname, path, blocks), st in zip(allparts, starts):
            with open(path, 'rb') as src:
                f.seek(st * B)
                shutil.copyfileobj(src, f, 1 << 22)
    L = Layout(total=total, bytes=total * B, hfs=hfs_start, payload=pay_start, payload_blocks=lay['blocks'],
               cfg=lay['cfg'], parts=[(pname, st, blocks) for (k, pname, path, blocks), st in zip(allparts, starts)],
               macboot=len(macboot))
    return L


def kickstart(path):
    """what the Kickstart at path is, refused when the port does not start it"""
    return kickstarts.base(path, KS_TAKEN)[1]


def picasso96(path):
    """{name: data} of Picasso96 2.0 from its archive or a drawer of its files (hosttool.p96_files)"""
    import extras
    return hosttool.p96_files(path, extras.script('p96', 'install.py').P96_FILES)


def archives(drawer=None):
    """the archives of ARCHIVES in a drawer (None: where their install scripts look), refused when one is missing; the scripts take them from
    there from now on"""
    at = {v: os.path.join(drawer, n) if drawer else os.environ.get(v, os.path.join(ARCHIVES_AT, n)) for v, n in ARCHIVES}
    missing = [p for p in at.values() if not os.path.isfile(p)]
    if missing: raise Refused('Not found: %s (archives of AmiTCP, camd.library and diskimage.device, for the additions on the CD)' % ', '.join(missing))
    lha = os.environ.get('LHA', 'lha')
    if not shutil.which(lha): raise Refused('Not found: the program %s, which unpacks the archives of the additions' % lha)
    os.environ.update(at)
    return 'the archives of AmiTCP, camd.library and diskimage.device in %s' % (drawer or os.path.dirname(at['AMITCP_LHA']))


def size(systems, images, kicks=()):
    """the size of the CD in MB (1,048,576 bytes), to within a few; systems, images: as for build_cd"""
    if not systems: raise Refused('Not given: a system for the CD (%s)' % ', '.join(t for _, t, _ in SYSTEMS.values()))
    mb = {k: system(images[k], SYSTEMS[k][1])[1] if images.get(k) else WB31_MB for k in set(systems) | {'wb31'}}
    return BOOT_MB + INSTALL_MB + mb['wb31'] + sum(mb[k] for k in systems) + -(-sum(len(i.data) for i in kicks) // MB)


def target(to):
    """the image path of --out: a drawer gets ISO_NAME"""
    return hosttool.in_drawer(to, ISO_NAME)


def use(out, mb):
    """what is done with the CD image, as lines"""
    name = os.path.basename(out)
    ok = len(name) <= 64 and name[:2].upper() == 'CD' and name[2:3] in tuple('0123456') and name.lower().endswith('.iso')
    return ['To burn: written to a disc as an image by the burning program, not as a file on a data disc; %d MB, %s.' % (
                mb, 'a 700 MB disc holds it' if mb <= 700 else 'more than a 700 MB disc holds'),
            'BlueSCSI: %s in the root of the card; the CD-ROM drive has SCSI ID %s.' % (
                'the file' if ok else 'the file, named %s,' % ISO_NAME, name[2] if ok else ISO_NAME[2]),
            'The Mac starts from the CD into a Workbench with the installer.']


def main():
    import amivol                                  # amitools, or this program started again under a Python that has it (amivol.py)
    return hosttool.run(command)


def command():
    ap = argparse.ArgumentParser(description='Builds the install CD image.')
    ap.add_argument('--out', required=True, help='the image file, or a drawer for "%s"' % ISO_NAME)
    ap.add_argument('--build', default=os.path.join(HERE, 'out', 'release'))
    ap.add_argument('--ks', default=os.path.join(HERE, 'cart', 'ks.rom'))
    ap.add_argument('--make-parts', action='store_true', help='make RELEASE=1 cdparts first, where the compiler is')
    ap.add_argument('--adfs', help='drawer of the six Workbench 3.1 ADFs, known by their volume names')
    ap.add_argument('--wb31', help='an installed Workbench 3.1 volume image instead of the ADFs (test images)')
    ap.add_argument('--advsp', help='ClassicWB ADVSP volume image')
    ap.add_argument('--os39', help='ClassicWB OS 3.9 volume image')
    ap.add_argument('--os39retail', help='OS 3.9 volume image')
    ap.add_argument('--p96', help='Picasso96 2.0: its LhA archive or a drawer of its files (default: $P96_INSTALL)')
    ap.add_argument('--kickstarts', nargs='+', default=[], metavar='FILE', help='Kickstart files for DEVS:Kickstarts, an extra: ROM images, .RTB files, rom.key, drawers or LhA archives of them')
    ap.add_argument('--unknown-kickstarts', action='store_true', help='Kickstarts of --kickstarts that are not known are taken too')
    ap.add_argument('--archives', help='drawer of the archives the extras are made from: %s' % ', '.join(n for _, n in ARCHIVES))
    ap.add_argument('--systems', default=','.join(SYSTEMS))
    ap.add_argument('--wb31-pre', default=PRE, help='pre-install image of tools/wb31_hdf_prep.py (.gz)')
    ap.add_argument('--installer', default=None, help='installer program (default: BUILD/Install)')
    ap.add_argument('--autorun', default=None, help='test images: arguments of Install, run from S:User-Startup')
    ap.add_argument('--work', default=None)
    ap.add_argument('--keep', action='store_true', help='keep the work drawer')
    ap.add_argument('--scan', action='store_true', help='trace scan of the CD up to the first carried system')
    a = ap.parse_args()
    systems = [s for s in a.systems.split(',') if s]
    for s in systems:
        if s not in SYSTEMS: raise Refused('Not known: system %s (%s)' % (s, ', '.join(SYSTEMS)))
    if not systems: size(systems, {})
    images = {k: getattr(a, k) for k in SYSTEMS if k != 'wb31' and k in systems}
    for k, v in images.items():
        if not v: raise Refused('Not given: --%s (volume image of %s)' % (k, SYSTEMS[k][1]))
    if a.wb31: images['wb31'] = a.wb31
    elif not a.adfs: raise Refused('Not given: --adfs (the Workbench 3.1 ADFs) or --wb31')
    out = target(a.out)
    hosttool.not_an_input(out, [a.ks, a.p96] + list(images.values()) + a.kickstarts)
    ks = kickstart(a.ks)
    if 'wb31' not in images: workbench_adfs(a.adfs, a.wb31_pre)
    p96 = picasso96(a.p96) if a.p96 else None
    archives(a.archives)
    kicks = kickstarts.collect(a.kickstarts, a.unknown_kickstarts)
    kickstarts.report(kicks)
    hosttool.room(out, size(systems, images, kicks) * MB)
    if a.make_parts: hosttool.make_parts('cdparts', a.build)
    for n in PART_FILES:
        if not os.path.isfile(os.path.join(a.build, n)): raise Refused('Not found: %s (the compiled parts: make RELEASE=1 cdparts)' % os.path.join(a.build, n))
    print('Starts from: %s' % ks, flush=True)
    work = a.work or tempfile.mkdtemp(prefix='mkcd')
    rc, part = 0, tempfile.mkdtemp(prefix='.mkcd-', dir=os.path.dirname(out))      # the image takes its name when it is whole
    try:
        if p96:                                    # the install scripts take Picasso96 from a drawer
            for n, d in p96.items():
                os.makedirs(os.path.dirname(os.path.join(work, 'Picasso96Install', n)), exist_ok=True)
                with open(os.path.join(work, 'Picasso96Install', n), 'wb') as f: f.write(d)
            os.environ['P96_INSTALL'] = os.path.join(work, 'Picasso96Install')
        L = build_cd(os.path.join(part, 'cd.iso'), a.build, a.ks, systems, work, adfs=a.adfs, images=images,
                     installer=a.installer or os.path.join(a.build, 'Install'), pre=a.wb31_pre, autorun=a.autorun, kicks=kicks)
        os.replace(os.path.join(part, 'cd.iso'), out)
        if a.scan: rc = scan_own(out, L, work)
    finally:
        shutil.rmtree(part, ignore_errors=True)
        if not a.keep and not a.work: shutil.rmtree(work, ignore_errors=True)
    mb = -(-L['bytes'] // MB)
    print('CD image %s: %d bytes, %d MB of 1,048,576 bytes' % (out, L['bytes'], mb))
    print('  HFS boot volume at block %d, payload at %d (%d blocks)' % (L['hfs'], L['payload'], L['payload_blocks']))
    print('  %-18s %14s  %7d MB' % ('Boot part', '', L['parts'][0][1] // ALIGN))
    for pname, st, blocks in L['parts']:
        print('  %-18s block %8d  %7d MB' % (pname, st, blocks // ALIGN))
    for l in use(out, mb): print(l)
    return 1 if rc else 0


if __name__ == '__main__':
    sys.exit(main())
