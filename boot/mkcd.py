#!/usr/bin/env python3
"""mkcd.py: the install CD: a CD image with an Apple partition map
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
           the FFS in Kickstart takes at most 65535 cylinders)

Systems (System): the volume images given, any number, in their order. What is on one is read from the volume (volumes.py); none is refused for its release, and
none is needed for another. They go on the CD without anything of the port; two things differ from the source: the volume's name when another
one has it already (volumes.names), and the name of the file .backdrop (hide_backdrop).
The install system is made from the first of them that has what the installer needs (installer_base): a copy with the drawers of OWN alone and a startup of its own
(installer_system), with Picasso96 2.0 and this build's Mac.card (p96/install.py), ShutDown, Floppy and LoadRecords (amiga/install.py), plus the drawer Install:
Install (the installer, also in WBStartup), InstallExtras and Extras (the port's additions, one drawer each: extras.py), Mac Boot (without the
zeros of the save states' slot files, about 20 MB, which the installer writes: leave_out), Systems.
Partition images are copied file by file (amitools Repacker: names, protection bits, comments and dates kept)
into volumes of their used size plus 1 % and 256 blocks, in whole MB.

Usage (amitools: the venv python; a release build first: make RELEASE=1 cdparts, or --make-parts):
  python -I mkcd.py --out out/release/Install.iso --hdf HDF [NAME] [--hdf HDF [NAME] ...] [--ks ROM] [--p96 ARCHIVE_OR_DRAWER]
                    [--kickstarts FILE...] [--archives DRAWER] [--build out/release] [--make-parts] [--work DIR]
                    [--keep] [--autorun ARGS] [--scan]
  --hdf: a volume image, a system of the CD; NAME: what the installer calls it, by default the volume's own name.
Exit status 0: image written; 1: a file missing or not accepted (one line); 2: a usage error.
Python: build_cd(out, build, ks, systems, work) returns the layout (mkcd.Layout). What the window
(../aosmac/aos68kmac.py) asks before a build: kickstart, systems, installer_base, picasso96, archives, size, target; after it: use."""
import argparse, os, re, shutil, struct, subprocess, sys, tempfile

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

BACKDROP, HIDDEN = '.backdrop', 'backdrop.install'      # hide_backdrop; amiga/installer.c S_HIDDEN, S_BACKDROP
INSTALL = ('Install', 'Install')   # partition name, volume name
# the file's name when --out names a drawer: BlueSCSI's CDx for SCSI ID x (bluescsi.com/docs/Usage "Image Files", 2026-12-21)
ISO_TEXT, CD_ID = 'CD%d AmigaOS Install.iso', 3
ISO_NAME = ISO_TEXT % CD_ID
# what the extras are made from besides the build: the variable each install script takes its archive from, the archive
ARCHIVES = (('AMITCP_LHA', 'AmiTCP-bin-30b2.lha'), ('CAMD_LHA', 'camd40.lha'), ('DISKIMAGE_TBZ', 'diskimage.m68k-aos.tar.bz2'))
ARCHIVES_AT = '/Volumes/osport/resources/soft/amigaos/m68k/aminet'
# the compiled parts every CD has (Makefile cdparts); what an extra misses of the build, install_extras says
PART_FILES = ('macdrv.bin', 'stage1.bin', 'stage2.bin', 'cart.bin', 'alloc.txt', 'bootmenu.mod', 'p96/Mac.card', 'ShutDown', 'Floppy', 'LoadRecords',
              'Install', 'InstallExtras')
MB = ALIGN * B
BOOT_MB, INSTALL_MB = 6, 10    # docs/install.md "Size": the boot part, the Install partition beyond its system
TITLE_MAX = 47                 # of the installer's names (amiga/installer.c struct sys)
# the installer's own system (installer_system). Of the volume it is made from it keeps the drawers that AmigaOS itself has in its root, and needs the
# commands of its startup
OWN = ('c', 'classes', 'devs', 'expansion', 'fonts', 'l', 'libs', 'locale', 'prefs', 'rexxc', 's', 'storage', 'system', 't', 'tools', 'trashcan', 'utilities', 'wbstartup')
STARTUP = """; Startup of the installer's Workbench (mkcd.py)
C:SetPatch QUIET
FailAt 21
C:MakeDir RAM:T RAM:Clipboards RAM:ENV RAM:ENV/Sys
C:Copy >NIL: ENVARC: RAM:ENV ALL NOREQ
C:Assign >NIL: ENV: RAM:ENV
C:Assign >NIL: T: RAM:T
C:Assign >NIL: CLIPS: RAM:Clipboards
C:Assign >NIL: REXX: S:
C:Assign >NIL: PRINTERS: DEVS:Printers
C:Assign >NIL: KEYMAPS: DEVS:Keymaps
C:Assign >NIL: LOCALE: SYS:Locale
C:Assign >NIL: LIBS: SYS:Classes ADD
C:Assign >NIL: HELP: LOCALE:Help DEFER
DEVS:Monitors/Mac
C:IPrefs
Path >NIL: RAM: C: SYS:Utilities SYS:Rexxc SYS:System S: SYS:Prefs SYS:WBStartup SYS:Tools SYS:Tools/Commodities
IF EXISTS S:User-Startup
  C:Execute S:User-Startup
EndIF
C:LoadWB
EndCLI >NIL:
"""
COMMANDS = tuple(sorted(set(l.strip().split()[0] for l in STARTUP.split('\n') if l.strip().startswith('C:'))))
INSTALLER_NEEDS = tuple(c.replace(':', '/') for c in COMMANDS)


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
    """amivol.repack into the smallest whole number of MB"""
    import amivol
    try: return amivol.repack(src, dst, name)
    except amivol.VolError as e: raise Refused(str(e))


def add_tools(img, build):
    """what the install system has of the port: Picasso96 2.0 with this build's Mac.card, for a Workbench on the Mac's own
    display, whose size the installer's window needs; ShutDown, Floppy and LoadRecords"""
    import amivol, contextlib, extras, io, volumes
    p96, drawer = extras.script('p96', 'install.py'), os.environ.get('P96_INSTALL')

    def file(name):
        with open(os.path.join(drawer or p96.P96, name), 'rb') as f: return f.read()
    try:
        spare = volumes.spares([img])
        with contextlib.redirect_stdout(io.StringIO()), amivol.Volume(img) as v:
            vol = volumes.Backed(v, spare)
            p96.install(vol, card=os.path.join(build, 'p96', 'Mac.card'), p96=file)
            extras.script('amiga', 'install.py').install(vol, *(os.path.join(build, n) for n in ('ShutDown', 'Floppy', 'LoadRecords')))
    except amivol.VolError as e: raise Refused(str(e))
    except OSError as e: raise Refused('Not read: %s (%s)' % (e.filename, e.strerror))


class System:
    """a system of the CD: what is on its volume image (volumes.Found), what the installer calls it, its volume's name on the CD and the hard drives"""

    def __init__(self, found, title, volume): self.found, self.path, self.title, self.volume = found, found.path, title, volume

    @property
    def mb(self): return self.found.mb

    def __str__(self): return '%s, %d MB on the CD' % (self.found, self.mb)


def systems(given):
    """[System] of the volume images given as [(path, name or None)]; refused is one that cannot be read or is no AmigaDOS volume"""
    import volumes
    return named([volumes.look(p) for p, _ in given], [n for _, n in given])


def named(founds, titles):
    """[System] of volumes that have been looked at, with the names given (None or '': the volume's own); no two have the same name"""
    import volumes
    out, used = [], set()
    vols = volumes.names(founds, [INSTALL[1]])
    for f, title, vol in zip(founds, titles, vols):
        title = ' '.join((title or vol).split())
        try: title.encode('latin-1')
        except UnicodeEncodeError: raise Refused('Not accepted: the name "%s" (a character unknown to AmigaOS)' % title)
        name, n = title[:TITLE_MAX], 2
        while name.lower() in used: name = '%s %d' % (title[:TITLE_MAX - 3], n); n += 1
        used.add(name.lower())
        out.append(System(f, name, vol))
    return out


def hide_backdrop(img):
    """Workbench shows the icons that a volume's .backdrop names ("Leave Out") on its own backdrop, of every volume it finds:
    on the CD the file has another name, which the installer changes back on the disk (amiga/installer.c put_backdrop)"""
    import amivol
    with amivol.Volume(img) as v:
        if v.exists(BACKDROP): v.rename(BACKDROP, HIDDEN)


def own_blocks(vol):
    """the blocks that installer_system leaves in use on a volume like the open one"""
    def size(d):
        return sum(1 + (size(e) if e.is_dir() else -(-e.get_size() // B) if e.is_file() else 0) for e in d.get_entries())
    root = vol.vol.get_root_dir()
    return vol.vol.get_used_blocks() - sum(1 + size(e) for e in root.get_entries() if e.is_dir() and e.name.get_unicode_name().lower() not in OWN)


def installer_base(systems, kickstart=None):
    """(the first of the systems that has what the installer's own needs, the MB it takes of it), refused when none has; kickstart: the (version, revision) that the CD
    starts from. One that does not start with it (volumes.Found.notes) is passed over"""
    import amivol
    lacks = []
    for s in systems:
        if kickstart and not s.found.runs(kickstart):
            lacks.append('%s: version %d.%d, and the Kickstart is %d.%d' % ((s.path,) + s.found.version + kickstart)); continue
        try:
            with amivol.Volume(s.path, read_only=True) as v:
                missing = [p for p in INSTALLER_NEEDS if not v.exists(p)]
                if not missing: return s, amivol.mbs(own_blocks(v))
        except amivol.VolError as e: raise Refused(str(e))
        lacks.append('%s: %s' % (s.path, ', '.join(missing)))
    if not systems: raise Refused('Not given: a volume image for the CD (--hdf)')
    raise Refused("Not found: a Workbench for the installer (missing on each volume image given: %s)" % '; '.join(lacks))


def installer_system(img):
    """makes the volume img, a copy of installer_base's, the installer's own: the drawers of OWN with their icons, a startup of its own (STARTUP),
    which starts Workbench and nothing that the system was set up to start, and an empty WBStartup. Where LoadWB is a program without a version (the
    starter of another desktop) and C has LoadWB.orig with one, that one takes its place"""
    import amivol
    try:
        with amivol.Volume(img) as v:
            for n in v.names():
                low = n.lower()
                if low != 'disk.info' and (low[:-5] if low.endswith('.info') else low) not in OWN: v.delete(n, all=True)
            for n in v.names('WBStartup'): v.delete('WBStartup/' + n, all=True)
            v.makedir('WBStartup')
            v.delete('S/User-Startup')
            v.replace('S/Startup-Sequence', STARTUP.encode('latin-1'))
            if not hosttool.version(v.read('C/LoadWB')) and v.exists('C/LoadWB.orig'): v.replace('C/LoadWB', v.read('C/LoadWB.orig'))
    except amivol.VolError as e: raise Refused(str(e))


def tool_icon(img, tooltypes=()):
    """a Workbench tool icon with the tool types given: amiga/install.py tool_icon on the volume's System/NoFastMem.info, or on the port's own icon"""
    import extras, volumes
    ami = extras.script('amiga', 'install.py')
    return ami.tool_icon(dict((g[0], d) for g, d in volumes.spares([img]))[ami.TEMPLATE], tooltypes, 16384)


def install_extras(images, build, kicks=()):
    """the extras of the port and the command InstallExtras that puts them on a system (extras.py drawers), as
    make_install takes them; images: the volume images whose icons and printer driver they carry copies of, for a system without them (volumes.spares);
    kicks: the user's Kickstart files, an extra of their own"""
    import amivol
    import extras, volumes
    try: return extras.drawers(build, os.path.join(HERE, 'out'), volumes.spares(images), kicks)
    except amivol.VolError as e: raise Refused('Not made: the extras of the installer (%s)' % e)
    except OSError as e: raise Refused('Not made: the extras of the installer (%s: %s)' % (e.filename, e.strerror or e))


def make_install(base, work, installer, macboot, systems_txt, autorun=None, port=None):
    """the install system: a copy of base (installer_system, with add_tools) with the drawer Install (with the
    extras port: install_extras) and the installer in WBStartup; autorun (test images): S:User-Startup runs
    "Install <autorun>" with its output and return code on SER: instead"""
    img = os.path.join(work, 'install.hdf')
    clone(base, img)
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
    and the install system; what the word list matches in the files that this one has from the user's volume is theirs. Returns scan.py's exit status."""
    own_end = sum(layout['parts'][0][1:])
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
    """the boot pieces of the release build directory build and the Kickstart ks (its data, or a ROM file: kickstarts.base), as mkimage.build_image takes
    them: (stage 1, stage 2, cartridge, ROM, stage 1's allocation, menu module, hardware test, other modules), the
    fonts of stage 2 and the hardware test filled from the ROM"""
    rd = MK.rd
    s1, s2, cart = (rd(os.path.join(build, n)) for n in ('stage1.bin', 'stage2.bin', 'cart.bin'))
    menu = rd(os.path.join(build, 'bootmenu.mod'))
    mods = [rd(p) if os.path.exists(p) else None for p in (os.path.join(build, 'drives.mod'), os.path.join(build, 'folderfs', 'FolderFileSystem'),
                                                           os.path.join(build, 'macfs', 'MacFileSystem'), os.path.join(build, 'kickfile.mod'),
                                                           os.path.join(build, 'akiko.mod'), os.path.join(build, 'saga.mod'))]
    hwp = os.path.join(build, 'hwtest', 'hwtest.img')
    hw = rd(hwp) if os.path.exists(hwp) else b''
    alloc = int(open(os.path.join(build, 'alloc.txt')).read().strip(), 0)
    ksd = ks if isinstance(ks, bytes) else kickstarts.base(ks)[0]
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


def build_cd(out, build, ks, systems, work, installer=None, autorun=None, kicks=()):
    """the CD image at out. build: a release build directory (macdrv.bin, stage1.bin, stage2.bin, cart.bin,
    bootmenu.mod, drives.mod, folderfs/FolderFileSystem, macfs/MacFileSystem, kickfile.mod, akiko.mod and saga.mod when built, alloc.txt, p96/Mac.card, hwtest/hwtest.img when built,
    and what the extras are made from: extras.py table); ks: the Kickstart ROM file; systems: [System] in partition
    order; installer: the installer program or None; kicks: kickstarts.collect's items, an extra. Returns the layout."""
    os.makedirs(work, exist_ok=True)
    drv = MK.rd(os.path.join(build, 'macdrv.bin'))
    boot = boot_parts(build, ks)
    s1, s2, cart, ksd, alloc, menu, hw, mods = boot
    assert len(drv) <= CDB, 'driver larger than one 2048-byte block'

    macboot = leave_out(*mac_part(build, boot))

    # systems, full size first, then repacked
    own = installer_base(systems, kickstarts.version(boot[3]))[0]
    for i, s in enumerate(systems):
        print('%s: %s' % (s.title, s), flush=True)
        clone(s.path, os.path.join(work, 'system%d.hdf' % (i + 1)))
        os.chmod(os.path.join(work, 'system%d.hdf' % (i + 1)), 0o644)
    import volumes
    parts, sizes = [], {}
    for i, s in enumerate(systems):
        dst = os.path.join(work, 'system%d.min.hdf' % (i + 1))
        print('%s: copied file by file' % s.title, flush=True)
        blocks, used = repack(os.path.join(work, 'system%d.hdf' % (i + 1)), dst, s.volume)
        hide_backdrop(dst)
        parts.append((s, volumes.map_name(s.title).decode('latin-1'), dst, blocks))
        sizes[s] = used

    # partition starts (512-byte blocks, multiples of 4)
    hfs_start = HFS_AT * 4
    pay_start = hfs_start + MK.HFS_BASE         # the CD's own volume holds no slot files for save states
    pay, cart_off, ks_off = MK.payload(bytearray(s2), cart, ksd, alloc, hw)
    part, lay = MK.payload_part(pay, menu, pay_start, end_align=ALIGN, hw=hw, mods=mods)
    inst_start = pay_start + lay['blocks']
    # the install system needs the system starts (Systems file) before it is repacked; its size is that of
    # its system plus the drawer Install: it is built, repacked, and the others follow it
    def systems_file(first):
        lines, at = [], first
        for s, pname, path, blocks in parts:
            lines.append('%d %d %d %s\t%s\n' % (at, blocks, sizes[s] // 2, s.volume, s.title))
            at += blocks
        return ''.join(lines)
    # two passes: the install system's size depends on its files, the Systems file on its size (fixed width
    # numbers would also do; the second pass only changes digits inside the drawer)
    print('Install: its Workbench from %s, with the extras' % own.title, flush=True)
    inst_blocks, port = 0, install_extras([s.path for s in systems], build, kicks)
    base = os.path.join(work, 'install_base.hdf')
    clone(os.path.join(work, 'system%d.hdf' % (systems.index(own) + 1)), base)
    installer_system(base)
    add_tools(base, build)
    for _ in range(3):
        txt = systems_file(inst_start + inst_blocks)
        inst_full = make_install(base, work, installer, macboot, txt, autorun, port)
        nb, _ = repack(inst_full, os.path.join(work, 'install.min.hdf'), INSTALL[1])
        if nb == inst_blocks: break
        inst_blocks = nb
    else:
        raise Refused('Not completed: the size of the partition Install (no fixed point)')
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
    return kickstarts.base(path)[1]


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


def size(systems, kicks=(), kickstart=None):
    """the size of the CD in MB (1,048,576 bytes), to within a few; systems, kicks: as for build_cd; kickstart: installer_base's"""
    return BOOT_MB + INSTALL_MB + installer_base(systems, kickstart)[1] + sum(s.mb for s in systems) + -(-sum(len(i.data) for i in kicks) // MB)


def target(to):
    """the image path of --out: a drawer gets ISO_NAME"""
    return hosttool.in_drawer(to, ISO_NAME)


def use(out, mb):
    """what is done with the CD image, as lines"""
    name = os.path.basename(out)
    ok = len(name) <= 64 and name[:2].upper() == 'CD' and name[2:3] in tuple('0123456') and name.lower().endswith('.iso')
    return ['Disc: the file is to be burned as a disc image (%d MB%s).' % (mb, '' if mb <= 700 else '; a 700 MB disc is too small'),
            'BlueSCSI: the file %s in the root directory of the SD card. The CD-ROM drive has SCSI ID %s.' % (
                'belongs' if ok else 'is to be named %s and belongs' % ISO_NAME, name[2] if ok else ISO_NAME[2])]


def main():
    import amivol                                  # amitools, or this program started again under a Python that has it (amivol.py)
    return hosttool.run(command)


def command():
    ap = argparse.ArgumentParser(description='Builds the install CD image.')
    ap.add_argument('--out', required=True, help='the image file, or a drawer for "%s"' % ISO_NAME)
    ap.add_argument('--replace', action='store_true', help='replaces the image file when it exists')
    ap.add_argument('--build', default=os.path.join(HERE, 'out', 'release'))
    ap.add_argument('--ks', default=os.path.join(HERE, 'cart', 'ks.rom'))
    ap.add_argument('--make-parts', action='store_true', help='make RELEASE=1 cdparts first, where the compiler is')
    hosttool.images_option(ap)
    ap.add_argument('--p96', help='Picasso96 2.0: its LhA archive or a drawer of its files (default: $P96_INSTALL)')
    ap.add_argument('--kickstarts', nargs='+', default=[], metavar='FILE', help='Kickstart files for DEVS:Kickstarts, an extra: ROM images, .RTB files, rom.key, drawers or LhA archives of them')
    ap.add_argument('--archives', help='drawer of the archives the extras are made from: %s' % ', '.join(n for _, n in ARCHIVES))
    ap.add_argument('--installer', default=None, help='installer program (default: BUILD/Install)')
    ap.add_argument('--autorun', default=None, help='test images: arguments of Install, run from S:User-Startup')
    ap.add_argument('--work', default=None)
    ap.add_argument('--keep', action='store_true', help='keep the work drawer')
    ap.add_argument('--scan', action='store_true', help='trace scan of the CD up to its first Workbench partition')
    a = ap.parse_args()
    given = hosttool.images_given(ap, a)
    out = target(a.out)
    hosttool.not_an_input(out, [a.ks, a.p96] + [p for p, _ in given] + a.kickstarts)
    hosttool.free(out, a.replace)
    ks = kickstart(a.ks)
    version = kickstarts.version(kickstarts.base(a.ks)[0])
    on = systems(given)
    if len(on) + 5 > MAP_MAX: raise Refused('Not accepted: %d volume images (the CD has room for %d)' % (len(on), MAP_MAX - 5))
    for s in on:
        for l in s.found.notes(version): print(l, flush=True)
    p96 = picasso96(a.p96) if a.p96 else None
    archives(a.archives)
    kicks = kickstarts.collect(a.kickstarts)
    kickstarts.report(kicks)
    hosttool.room(out, size(on, kicks, version) * MB)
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
        L = build_cd(os.path.join(part, 'cd.iso'), a.build, a.ks, on, work, installer=a.installer or os.path.join(a.build, 'Install'), autorun=a.autorun, kicks=kicks)
        os.replace(os.path.join(part, 'cd.iso'), out)
        if a.scan: rc = scan_own(out, L, work)
    except OSError as e: raise Refused('Not written: %s (%s)' % (e.filename or out, e.strerror or e))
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
