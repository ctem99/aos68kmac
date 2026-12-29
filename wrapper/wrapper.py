#!/usr/bin/env python3
r"""wrapper.py: the image tool: bootable disk images of AmigaOS for a 68040 Macintosh and installer CDs, built from the user's own files, and the copy of a
disk. This is the command line, and the only file of the tool that is run; aos68kmac.command and aos68kmac.bat beside it open its window.

usage: wrapper.py window
       wrapper.py aros [--download | --from PACKAGE] [--developer] [--offline]
       wrapper.py build [--kickstart ROM|AROS] [--hdf HDF | --aros] [--p96 ARCHIVE_OR_DRAWER] [--size MB] [--workbench MB] [--work MB]
                    [--kickstarts FILE...] [--media IMAGE... [--replace-media]] [--hfs-mb MB]
                    [--mac-rom ROM [--qemu PROGRAM] [--script]] [--to IMAGE] [--replace] [--format ENDING] [--scsi-id ID]
                    [--mac q800] [--parts DIR] [--make-parts]
       wrapper.py drive (--to IMAGE | --disk DISK --identifier TEXT)
                    [--volume IMAGE | --aros | --work | --mac | --unformatted]... [--none] [--media IMAGE... [--replace-media]]
                    [--size MB] [--sizes LIST] [--names NAME/NAME...] [--extras LIST[/LIST...]] [--start N]
                    [--ks ROM|AROS] [--p96 ARCHIVE_OR_DRAWER] [--archives DRAWER] [--kickstarts FILE...]
                    [--replace] [--format ENDING] [--scsi-id ID] [--build DIR] [--make-parts]
       wrapper.py cd --out ISO --ks ROM --hdf HDF [NAME] [--hdf HDF [NAME]]... --p96 ARCHIVE_OR_DRAWER --archives DRAWER
                    [--kickstarts FILE...] [--replace] [--build DIR] [--make-parts] [--work DIR] [--keep]
       wrapper.py copy --list
       wrapper.py copy --from FILE --to DISK --identifier TEXT
       wrapper.py copy --from DISK --to DISK --identifier TEXT
       wrapper.py copy --from DISK --to FILE [--replace]
       wrapper.py report DISK_OR_IMAGE [--to FILE] [--replace]
       wrapper.py qemu --mac-rom ROM (IMAGE | --cd ISO [--disk IMAGE] [--disk-mb MB]) [--floppy ADF] [--scsi-id ID]
                   [--qemu PROGRAM] [--script [--replace]] [--start]
       wrapper.py list FILE [--name NAME] [--free] [--dump ADDRESS [BYTES]] [--search TEXT] [--search-bytes HEX] [--compare FILE]
       wrapper.py export FILE --to FILE [--name NAME] [--adapted] [--size 256|512|1024] [--swap] [--pair] [--replace]
       wrapper.py edit FILE [--name NAME] CHANGE... [--extract MODULE FILE] [--save-changes FILE] [--to FILE] [--replace]

wrapper.py window opens the window for all of this (window.py); its builds and copies are the commands drive, cd and copy.

wrapper.py aros loads AROS for 68k Amigas, ROM and system, from the AROS project's latest release, found at the time, and keeps it in the drawer AROS beside this file
(../boot/aros.py; ../boot/docs/aros.md). Nothing of AROS comes with the tool. Without an option: what is kept, and the latest release.
  --download   loads it; --from: takes a package that is there; --developer: the system with its drawer Developer; --offline: no look at the network

wrapper.py build makes an image with one volume:
  --kickstart  a Kickstart image (../wrapper/README.md "Inputs"; kickstarts.py base): taken or refused by what is in it. AROS: the
               AROS ROM of the package kept (aros-rom.bin at $F80000, aros-ext.bin at $E00000). One of the two is needed, unless --aros is given
  --aros       the system of AROS in the place of --hdf, started with its ROM
  --hdf        an FFS or OFS volume image (DosType DOS\0 to DOS\7, no Rigid Disk Block). Read, never written: the image gets a copy. Any
               system is taken: what is on the volume is read from it and what the port adds is fitted to that (../boot/volumes.py); what keeps
               it from starting is said in a line. A volume that is too small for the port's files gets a larger partition.
               Without it the hard drive has no Workbench partition: with --size or --work the empty partition Work, else none. The
               Kickstart starts and boots from a floppy disk (../boot/docs/floppy.md "Disks at startup").
  --p96        Picasso96 2.0: its Aminet archive (an LhA archive, read by lzh.py) or a drawer of its files, either the
               archive's Picasso96Install drawer or a drawer above it. The files of P96_FILES are taken, with the
               port's Mac.card. Without it the image has the chip set display only.
  --size       the hard drive in MB of 1,048,576 bytes; --workbench: its Workbench partition; --work: the empty partition Work (0: none).
               With one of the three the volume is copied file by file into a partition of its own size, and what is not given
               is proposed as the installer does (../boot/layout.py). Without them the volume keeps its size and is the only partition.
  --hfs-mb     the size of the Mac volume on the image in MB (24 to 1000, default 24): room for systems in drawers and for files copied there
               from Mac OS (../boot/docs/drives.md "System folders").
  --kickstarts further Kickstarts for the volume's Devs/Kickstarts, where WHDLoad takes them from and the Mac can start from them
               (../boot/kickstarts.py): ROM images, their .RTB files, rom.key, drawers or LhA archives of them.
  --media      floppy images of 880 KB and one CD image, of a system's own installer or any other, in any order: what each is is read from it, and none is
               written (../boot/media.py). The first floppy image starts from DF0:, the others are changed on the Mac from the volume Floppies.
               A CD with raw sectors (alone, or by its .cue or .ccd) is written out in sectors of 2048 bytes; one with the files of a boot floppy
               disk, or with a startup of its own, gets that disk made. Without --hdf the hard drive gets the empty partitions Workbench and Work.
               The files are made beside the image; the command and the script of --mac-rom start them with it. One that exists is replaced
               with --replace-media only.
  --mac-rom    the Mac ROM of the model (its stored checksum, MODELS); with it the qemu command that runs the image is
               printed (wrapper/README.md "qemu": qemu 11.1.2 and the patch it needs). The image is built without it.
               --qemu: the qemu program in that command; --script: the command as a script beside the image (script_name).
  --to         the image file, or a drawer for HD00_512.hda (the default name: BlueSCSI's HDxy_512.hda, SCSI ID x,
               LUN y, 512-byte sectors; bluescsi.com/docs/Usage); default HD00_512.hda in the current drawer. A name that ends
               in .gz, .zip or .xz gives a compressed image (formats.py).
  --replace    replaces the image file, and the script of --script, when it exists; without it neither is changed.
  --format     the ending of the name in a drawer: .hda, .img (the same bytes), .img.gz, .img.zip, .img.xz.
  --scsi-id    the SCSI ID of the hard drive, 0 to 6: in the name in a drawer and in the qemu command; the port starts from each of them
               (boot/docs/loader.md "SCSI ID of the startup disk"). Without it the ID in the image's name (HDx), else 0.
  --mac        the Mac model (MODELS): q800, the Quadra 800 (also the Centris 650 and Quadra 650 ROM family; the port
               is tested on the Quadra 800 only).
  --parts      the compiled parts (PARTS): "make RELEASE=1 parts" puts them in boot/out/release, the default; the
               packed tool (../tools/pack.py) has its own. --make-parts: that make first, where the compiler is.

wrapper.py drive makes the hard drive that the installer CD makes, without its run on the Mac (../boot/mkdisk.py):
  --volume, --aros, --work, --mac, --unformatted   the partitions in the order of their numbers, each as often as wanted: a volume image, copied file by file; the system of AROS; an empty
                AmigaDOS volume; an empty HFS volume; a partition that AmigaOS asks to be formatted. Without one: a Work partition. --none: no partition
  --sizes       their MB, divided by commas; an empty place or left out: the installer's proposal (twice the files plus 100 MB, the empty ones the rest)
  --names       the names of the volumes, divided by "/"; an empty place: the image's own, Work, Macintosh
  --extras      the additions of the volumes that have a startup (S/Startup-Sequence), by their names in ../boot/extras.py, divided by commas, or ALL, RECOMMENDED
                (the choice at the start) or NONE, also when left out: the essential ones are always installed, and an addition brings the one it needs. One list is
                for each of these volumes; several, divided by "/", are for one each
  --start       the number of the boot partition; it becomes the first one of the drive. Default: the first volume with a startup
  --size        the MB of the hard drive in the image file (32 to 65536)
  --replace     replaces the image file when it exists; without it that one is not changed
  --media       floppy images and one CD image, of a system's own installer or any other (../boot/media.py): the drive gets the partition Floppies at its end, and
                the files that start them are made beside the image file. Without partitions given: the empty partitions Workbench and Work for the installer.
                One of these files that exists is replaced with --replace-media only
  --disk        the hard drive (disk5) instead of an image file: its size is the drive's. --identifier: "wrapper.py copy --list" shows it.
                It is written block by block, read back and compared as "wrapper.py copy" does; exit status 3 says that it is incomplete
  --ks          the Kickstart ROM image that the drive starts from (../boot/kickstarts.py base), or AROS for the AROS ROM, the default with --aros; not
                needed with Mac volumes only
  --p96, --archives, --kickstarts   what additions are made from; those whose files are missing are not among the ones that can be chosen

wrapper.py cd makes an installer CD (../boot/mkcd.py):
  --hdf        a volume image, a system of the CD; NAME: what the installer calls it, by default the volume's own name.
  --ks, --p96, --archives, --kickstarts   as for drive, without AROS; the first three are needed. --out: the image, or a drawer for it.

wrapper.py copy copies a disk block by block, reads it back and compares it (../boot/blockcopy.py):
  DISK          disk5 or /dev/disk5, a whole one; a file of such a name is given as ./disk5
  --identifier  the identifier of the disk that is written to (--list shows it): its brand and size, HITACHI_10GB. Nothing is written
                without it, letter for letter
  --entry, --from-entry  the numbers of the two disks in the I/O registry when they were chosen: a disk attached since is refused
  --replace     replaces FILE when it exists; without it that one is not changed
  --list        the disks that may be written to (../boot/hostdrives.py: never the system's, this program's, the source's), with their identifiers

wrapper.py qemu prints the command for an image, or for an install CD with a hard disk image to install on: --disk,
made empty with --disk-mb when it is not there (default: the CD's name with "-disk.hda"); --floppy: a floppy image for DF0:. --start runs it.

wrapper.py list, export and edit work on a Kickstart alone, without building an image (../boot/romedit.py). FILE: a ROM file (its rom.key beside it), a
disk image or install CD that these tools made, a volume image, or a disk image with volumes that have Kickstarts in Devs/Kickstarts, each also
compressed as .gz, .zip or .xz; --name says which one when there are several. A file that is read is never written, one that exists is replaced with --replace only.
  list         the Kickstarts in FILE; for one alone, or with --name, its header, checksum and modules. --free: the free room too; --dump: bytes in
               hexadecimal and text (default 256); --search, --search-bytes: the addresses of a text or of bytes; --compare: what differs in another file.
  export       the Kickstart as a file: as it is in FILE, decrypted, or with --adapted as an image starts from it. --size: in KB; --swap: the bytes of
               each word swapped; --pair: two files for two chips, NAME_hi with the first word of each long and NAME_lo with the second.
  edit         the changes in the order given, all of them or none, and the image in the form FILE has it written to --to. MODULE is a name or the address
               of a RomTag (0xF80000). A change:
                 --off MODULE, --on MODULE             switches a module off or on
                 --set MODULE FIELD VALUE              its version, type, priority, flags (numbers or names, COLDSTART+AUTOINIT), name or id
                 --header VERSION.REVISION [ADDRESS]   the version in the ROM header
                 --put ADDRESS HEX                     bytes
                 --remove MODULE; --move MODULE [ADDRESS]; --add FILE [ADDRESS]; --exchange MODULE FILE [ADDRESS]
                 --changes LIST                        the changes of a file from --save-changes
               --whole: modules that lie in the same room go with the one named; --raw: files are taken and extracted as raw bytes, not as load files.
               --extract: a module as a file, as it is after the changes; --save-changes: the changes as a file, for --changes.
               An edited image has another checksum. The limits of its own modules are known by the checksum of the original only, so from the written file
               they are no longer moved or extracted as load files: the original and the list of changes are what further work starts from.

The window (window.py) calls the functions of this file; what it asks before a build: kickstart, workbench, picasso96,
mac_rom, qemu_version, partitions, first_mb, needs, target; after it: use, qemu_files.

The volume copy gets the port's Amiga parts, as the install scripts put them on a volume (boot/amiga/install.py:
C:ShutDown, C:Floppy, C:LoadRecords and their Workbench tools; boot/cdfs/install.py: L:MacFileSystem with L:MacFileSystem.hfsplus and .iso, and the
DEVS:DOSDrivers entries CD0 and MAC0-MAC3; boot/p96/install.py with --p96: Picasso96 2.0 and Mac.card); every date
written on it is the volume's own last-change date (amivol.py fixed_dates), so the same inputs give the same bytes
apart from the dates of the HFS boot volume. Then one image as "make single" makes it
(mkimage.build_image): the Apple partition map, the driver, the HFS boot volume, the payload (stage 2, the
cartridge, the ROM with what the cartridge takes from it, the Early Startup Control module, the hardware test)
and the volume as the AOS31_FFS partition; with a size given the partitions of layout.write_drive.

Everything runs in this process (Python and amitools 0.10): no cross compiler, hfsutils, xdftool, icontool, lha or
other host program. Exit status 0: image written; 1: a file missing or not accepted (one line);
2: a usage error."""
import sys
if sys.version_info < (3, 7): sys.exit('Not started: Python 3.7 or later is needed (%s is %d.%d)' % ((sys.executable,) + sys.version_info[:2]))
sys.dont_write_bytecode = True                     # no __pycache__ in the tool's folder
import argparse, importlib, importlib.util, os, re, shlex, shutil, struct, subprocess, tempfile

PROGRAM = os.path.abspath(__file__)
HERE = os.path.dirname(PROGRAM)
LIB = os.path.join(HERE, 'lib')                    # in the packed tool (../tools/pack.py) the source tree's files and amitools; the source tree has none
PACKED = os.path.isdir(LIB)
ROOT = LIB if PACKED else os.path.dirname(HERE)
BOOT = os.path.join(ROOT, 'boot')
sys.path[:0] = [LIB] * PACKED + [os.path.join(ROOT, 'wrapper'), BOOT]
sys.modules.setdefault('wrapper', sys.modules[__name__])        # the modules that import this file get the running program
import amivol               # amitools
import aros, formats, hosttool, kickstarts, layout, media, romedit, volumes
from hosttool import Refused, read

PARTS = os.path.join(BOOT, 'out', 'release')
# Mac models: qemu machine, the ROM's stored checksum (its first long: the sum of its words from offset 4;
# the checksum of the Mac ROM), the RAM of the qemu command in MB (boot/qemu.py MEM)
MODELS = {'q800': dict(name='Quadra 800', machine='q800', rom_checksum=0xF1ACAD13, ram=64)}
NAME = 'HD%d0_512'            # BlueSCSI's name: SCSI ID, LUN 0, 512-byte sectors
DEFAULT_NAME = NAME % 0 + '.hda'
SCSI_IDS = tuple(range(7))    # 7 is the Mac's own
DRIVE_ID = 0                  # of a hard drive without --scsi-id and without one in its name
QEMU = 'qemu-system-m68k'
WORKBENCH = 'Workbench'       # the empty partition that an installer is to fill
DRIVE_MB = 512                # the size of the hard drive when --size does not say it
HFS_MB, HFS_MOST = 24, 1000   # the Mac volume of the image: the size without --hfs-mb (with the save states' files), and the largest (../boot/mkimage.py HFS_MB)
DISK_MB = 512                 # an empty hard disk for the installation in qemu: the systems of a CD and room for more
# the qemu patch the images need (wrapper/README.md "qemu"): the AROS ROM reads PCR with MOVEC at its start, which
# stock qemu 11.1.2 ends with "Unimplemented control register read 0x808"; the Kickstart image needs none
QEMU_PATCH = 'qemu-m68k-movec-68040.patch'
BLUESCSI_NAME_MAX = 64       # bluescsi.com/docs/Usage (2026-12-11): longer file names are refused
B = 512


def module(name, path):
    """boot's install scripts are all called install.py: each loaded under a name of its own"""
    spec = importlib.util.spec_from_file_location(name, path)
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m


# ---- the Kickstart
def kickstart(path):
    """(the ROM image for the payload, its name): a Kickstart (512 KB), or with aros.WORD the AROS ROM of the package kept, with its extension image (1 MB)"""
    if path is None: raise Refused('Not given: a Kickstart. A ROM file, or %s for the AROS ROM (%s)' % (aros.WORD, aros.HOW))
    return aros.rom() if path == aros.WORD else kickstarts.base(path)


# ---- the Workbench volume
def workbench(path):
    """what is on the volume image at path (volumes.Found), refused when it is no AmigaDOS volume"""
    return volumes.look(path)


# ---- Picasso96 2.0
def picasso96(path):
    """{name: data} of Picasso96 2.0 from its archive or a drawer of its files, for p96/install.py"""
    return hosttool.p96_files(path, module('p96_install', os.path.join(BOOT, 'p96', 'install.py')).P96_FILES)


# ---- the parts
def parts(d):
    hosttool.need_parts(d, hosttool.PARTS, 'parts')
    return d


def mac_rom(path, model='q800'):
    """what the Mac ROM at path is, refused unless it is the model's"""
    d = read(path, 'Macintosh ROM')
    if len(d) < 8: raise Refused('Not accepted: %s (%d bytes, not a Macintosh ROM)' % (path, len(d)))
    stored = struct.unpack_from('>I', d, 0)[0]
    summed = sum(struct.unpack_from('>%dH' % ((len(d) - 4) // 2), d, 4)) & 0xFFFFFFFF
    m = MODELS[model]
    if stored != summed:
        raise Refused('Not accepted: %s (stored checksum %08X, the sum of its words %08X)' % (path, stored, summed))
    if stored != m['rom_checksum']:
        raise Refused('Not accepted: %s (ROM checksum %08X; the %s ROM has %08X)' % (path, stored, m['name'], m['rom_checksum']))
    return '%s ROM, checksum %08X' % (m['name'], stored)


# ---- qemu
def find_qemu():
    """the qemu program: $QEMU, the project's build (boot/qemupatches/build_qemu.sh, its default prefix and README.md's), the one on PATH; None"""
    sys.path.insert(1, BOOT)
    try: import qemu
    except ImportError: qemu = None                # the packed tool is without it
    finally: del sys.path[1]
    for p in (os.environ.get('QEMU'), qemu and qemu.AOS_QEMU, os.path.expanduser('~/qemu-aosmac/bin/' + QEMU), shutil.which(QEMU)):
        if p and shutil.which(p): return shutil.which(p)
    return None


def qemu_version(path, model='q800'):
    """the version of the qemu program at path, refused when it does not have the model's machine"""
    try: r = subprocess.run([path, '-M', 'help'], stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors='replace', timeout=60)
    except (OSError, subprocess.TimeoutExpired) as e:
        raise Refused('Not started: %s (%s)' % (path, getattr(e, 'strerror', None) or 'no answer in 60 s'))
    if r.returncode or not any(l.split()[:1] == [MODELS[model]['machine']] for l in r.stdout.splitlines()):
        raise Refused('Not accepted: %s (no %s with the machine %s)' % (path, QEMU, MODELS[model]['machine']))
    v = subprocess.run([path, '--version'], stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, text=True, errors='replace').stdout.split('\n')[0]
    return v or 'a qemu without a version line'


def scsi_ids(image, cd=None, drive=None):
    """the SCSI IDs of the hard drive, the CD and the floppy image in qemu: the hard drive has drive, else the one in its name, else DRIVE_ID; the CD the
    one in its name, else media.beside's; one that is taken is passed over"""
    disc = media.name_id(cd, 'CD') if cd else None
    d = drive if drive is not None else media.name_id(image)
    if d is None: d = DRIVE_ID if disc != DRIVE_ID else DRIVE_ID + 1
    floppy, usual = media.beside(d)
    if disc is None or disc == d: disc = usual
    if floppy == disc: floppy = next(i for i in SCSI_IDS if i not in (d, disc))
    return d, disc, floppy


def drive_id(given, image):
    """the SCSI ID of a hard drive image: given (--scsi-id), else the one in its name, else DRIVE_ID; two that differ are refused"""
    named = media.name_id(image)
    if None not in (given, named) and given != named: raise Refused('Not accepted: --scsi-id %d with %s (SCSI ID %d in the name)' % (given, image, named))
    return next(i for i in (given, named, DRIVE_ID) if i is not None)


def qemu_args(model, rom, image, cd=None, qemu=QEMU, floppy=None, drive=None):
    """the command as a list: the disk image, the CD image and a floppy image as a disk, at scsi_ids. A comma in a file name is doubled (qemu's option syntax)"""
    m, (hd, disc, fd) = MODELS[model], scsi_ids(image, cd, drive)
    name = lambda p: os.path.abspath(p).replace(',', ',,')
    args = [qemu, '-M', m['machine'], '-m', str(m['ram']), '-bios', os.path.abspath(rom),
            '-device', 'scsi-hd,scsi-id=%d,drive=hd0' % hd, '-drive', 'if=none,id=hd0,file=%s,format=raw' % name(image)]
    if floppy: args += ['-device', 'scsi-hd,scsi-id=%d,drive=fd0' % fd, '-drive', 'if=none,id=fd0,file=%s,format=raw' % name(floppy)]
    if cd: args += ['-device', 'scsi-cd,scsi-id=%d,drive=cd0' % disc, '-drive', 'if=none,id=cd0,file=%s,format=raw,media=cdrom,readonly=on' % name(cd)]
    if sys.platform == 'darwin': args += ['-display', 'cocoa,zoom-to-fit=on']      # the picture fills the window at any size
    return args


def qemu_command(args):
    return subprocess.list2cmdline(args) if os.name == 'nt' else ' '.join(shlex.quote(a) for a in args)


def script_name(image):
    """the script beside an image that starts it in qemu; on the Mac .command, which the Finder opens in Terminal"""
    return os.path.splitext(image)[0] + '-qemu' + {'nt': '.bat'}.get(os.name, '.command' if sys.platform == 'darwin' else '.sh')


def disk_name(cd):
    """the hard disk image that an install CD installs on in qemu"""
    return os.path.splitext(cd)[0] + '-disk.hda'


def write_script(path, args):
    """the command of qemu_args as a script"""
    with open(path, 'w', encoding='utf-8', newline='') as f: f.write(script_text(args))      # script_text has the line ends
    os.chmod(path, 0o755)


def script_text(args):
    return ('rem aos68kmac in qemu\r\n%s\r\n' if os.name == 'nt' else '#!/bin/sh\n# aos68kmac in qemu\nexec %s\n') % qemu_command(args)


def same_script(path, args):
    """whether the file at path is the script of args"""
    try:
        with open(path, encoding='utf-8', errors='replace', newline='') as f: return f.read() == script_text(args)
    except OSError: return False


def qemu_files(rom, image=None, cd=None, disk_mb=DISK_MB, qemu=None, script=True, model='q800', floppy=None, replace=True, drive=None):
    """what a start in qemu needs, beside the image: (command as a list, script or None, notes). With cd, image is the disk to install on, by
    default disk_name's: one that is there stays as it is, else it is made empty with disk_mb MB. floppy: a floppy image for DF0:. drive: scsi_ids'. The script lies
    beside the image given, else beside the CD; replace: one that is there with another content is replaced"""
    mac_rom(rom, model)
    notes, given = [], image
    for p in (cd, floppy, None if cd else image):
        if p and not os.path.isfile(p): raise Refused('Not found: %s (the image to be started)' % p)
        if p and formats.packed(p): raise Refused('Not started: %s (compressed; %s is to be unpacked from it first)' % (p, formats.raw_name(p)))
    if floppy and media.look(floppy).kind != 'floppy': raise Refused('Not started: %s (no floppy image)' % floppy)
    if cd:
        s = media.Sectors(cd)
        s.f.close()
        if s.size != media.SECTOR: raise Refused('Not started: %s (raw sectors of %d bytes; build --media writes it out in sectors of %d)' % (cd, s.size, media.SECTOR))
        image = image or disk_name(cd)
    args, s = qemu_args(model, rom, image, cd, qemu or find_qemu() or QEMU, floppy, drive), script_name(given or cd) if script else None
    if s and not same_script(s, args): hosttool.free(s, replace)
    if cd:
        if os.path.exists(image): notes.append('Hard drive: %s, unchanged' % image)
        else:
            if not 64 <= disk_mb <= 65536: raise Refused('Not made: %s (%d MB; 64 to 65536 are taken)' % (image, disk_mb))
            with open(image, 'wb') as f: f.truncate(disk_mb << 20)
            notes.append('Hard drive: %s, empty, %d MB' % (image, disk_mb))
    if s: write_script(s, args)
    return args, s, notes


# ---- the image file
def image_name(scsi_id=DRIVE_ID, ending='.hda'):
    return NAME % scsi_id + ending


def target(to, scsi_id=None, ending='.hda'):
    """the image path of --to: a drawer gets image_name"""
    return hosttool.in_drawer(to or os.curdir, image_name(DRIVE_ID if scsi_id is None else scsi_id, ending))


def first_mb(parts=PARTS):
    """the MB at which the first partition starts, with the AROS ROM; 28 without it or without the compiled parts (measured)"""
    try: return -(-mac_part(parts, kickstart(aros.WORD)[0])[1]['total'] // layout.MB)
    except (Refused, OSError, ValueError): return 28


def mac_part(pd, ks, hfs_mb=HFS_MB):
    """(hfswrite.Volume, layout) of the drive's blocks before its partitions (mkimage.disk_parts): maps, driver, HFS boot volume of hfs_mb MB, payload"""
    import mkimage as MK
    return MK.disk_parts(pd, ks, hfs_blocks=hfs_mb * layout.MB)


def added_blocks(kicks, p96, pd=PARTS):
    """the blocks of what build puts on the Workbench volume, each file with its header: the Amiga parts, Picasso96 2.0 (picasso96's files), the Kickstart files"""
    names = ['ShutDown', 'Floppy', 'LoadRecords', 'macfs/MacFileSystem', 'macfs/MacFileSystem.hfsplus', 'macfs/MacFileSystem.iso'] + (['p96/Mac.card'] if p96 else [])
    sizes = [os.path.getsize(os.path.join(pd, n)) for n in names if os.path.isfile(os.path.join(pd, n))] + [len(d) for d in (p96 or {}).values()] + [len(i.data) for i in kicks if i.name]
    return sum(-(-s // B) + 1 for s in sizes)


def partitions(hdf, kicks=(), p96=None, pd=PARTS):
    """the partitions of the drive as layout.Part, without sizes: the Workbench volume with what is added to it, and Work"""
    found = volumes.look(hdf)
    out = [layout.Part(found.name, found.name, found.used + added_blocks(kicks, p96, pd)), layout.Part(layout.WORK, layout.WORK)]
    layout.names(out)
    out[1].title = out[1].name
    return out


def sizes(parts, first, drive=None, workbench=None, work=None):
    """(the partitions with their sizes set, the drive's MB): what is not given is proposed (layout.propose); work 0: no Work partition; left out beside a
    Workbench size, Work gets the rest"""
    drive = drive or DRIVE_MB
    wb, wk = parts
    if work == 0: parts = [wb]
    layout.propose(parts, drive, first)
    if workbench is not None: wb.mb = workbench
    if work: wk.mb = work
    if work is None and workbench is not None:
        wk.mb = min(layout.left([wb], drive, first), layout.PART_MB)
        if wk.mb < wk.least: parts = [wb]
    if work and workbench is None: wb.mb = max(wb.least, min(wb.default, layout.left([wk], drive, first)))
    layout.check(parts, drive, first)
    return parts, drive


def empty_drive(first, drive=None, work=None, workbench=None, given=None):
    """sizes, for a drive without a volume image: the partition Work, or none with work 0. For the images given (media.Media) the partition Workbench before
    it, for their installer; what is not given gets the rest"""
    drive = drive or DRIVE_MB
    parts = [] if work == 0 else [layout.Part(layout.WORK, layout.WORK)]
    if given: parts.insert(0, layout.Part(WORKBENCH, WORKBENCH))
    fixed = [(p, mb) for p, mb in ((parts[0] if given else None, workbench), (parts[-1] if parts else None, work)) if p and mb]
    rest = [p for p in parts if p not in [f for f, _ in fixed]]
    for p, mb in fixed: p.mb = mb
    layout.propose(rest, drive - sum(mb for _, mb in fixed), first)
    layout.check(parts, drive, first)
    return parts, drive


def with_floppies(parts, drive, first, given):
    """the partitions with Floppies at their end (media.partition), when the images given need it; an empty partition, or else the drive, makes the room"""
    if not given.mb: return parts, drive
    f = layout.Part(media.FLOPPIES, media.FLOPPIES, given.mb * layout.MB, given.mb, full=True)
    parts = parts + [f]
    over = -layout.left(parts, drive, first)
    big = max((p for p in parts if p.blocks is None), key=lambda p: p.mb, default=None)
    if over > 0 and big and big.mb - over >= big.least: big.mb -= over
    elif over > 0: drive += over
    layout.names(parts)
    layout.check(parts, drive, first)
    return parts, drive


def needs(parts, first):
    """the bytes that the image takes on the host's volume, to within a few MB: its unused blocks are holes, or compressed"""
    return sum(p.files + 2 for p in parts) + first << 20


def size(hdf, kicks=(), hfs_mb=HFS_MB):
    """the size of the raw image in MB (1,048,576 bytes), to within one: the Mac part, its HFS volume of hfs_mb MB, and the volume. The volume's size does not change with what is put on it"""
    import mkimage as MK
    return -(-(MK.HFS_START + hfs_mb * layout.MB) * B >> 20) + 2 + -(-os.path.getsize(hdf) >> 20)


def use(out, drive=DRIVE_ID):
    """what is done with the image, as lines; drive: its SCSI ID (drive_id)"""
    name = os.path.basename(out)
    lines = []
    if formats.packed(out):
        lines.append('Compressed: %s is to be unpacked from it before a BlueSCSI or qemu uses it.' % formats.raw_name(out))
        name = formats.raw_name(out)
    ok = len(name) <= BLUESCSI_NAME_MAX and media.name_id(name) is not None
    lines.append('BlueSCSI: %s in the root directory of the SD card. The hard drive has SCSI ID %d.' % (
        name + ' belongs' if ok else 'the file is to be named %s and belongs' % image_name(drive), drive))
    return lines


def build(a):
    if a.aros:
        if a.hdf: raise Refused('Not accepted: --aros with --hdf (one volume)')
        a.hdf, a.kickstart = aros.system(), a.kickstart or aros.WORD
    out = target(a.to, a.scsi_id, a.format)
    drive = drive_id(a.scsi_id, out)
    given = media.Media(a.media)
    inputs = [a.kickstart, a.hdf, a.p96, a.mac_rom, *a.kickstarts, *given.files]
    hosttool.not_an_input(out, inputs)
    hosttool.free(out, a.replace)
    if a.mac_rom and a.script and not formats.packed(out): hosttool.free(script_name(out), a.replace)
    if given and formats.packed(out): raise Refused('Not accepted: --media with %s (the hard drive that images start with is not compressed)' % out)
    media.free(given, out, a.replace_media, inputs)
    for o, v in (('--p96', a.p96), ('--kickstarts', a.kickstarts), ('--workbench', a.workbench and not given)):
        if v and not a.hdf: raise Refused('Not accepted: %s (without --hdf the hard drive has no Workbench partition)' % o)
    if not HFS_MB <= a.hfs_mb <= HFS_MOST: raise Refused('Not accepted: --hfs-mb %d (%d to %d)' % (a.hfs_mb, HFS_MB, HFS_MOST))
    ks, ks_what = kickstart(a.kickstart)
    found = volumes.look(a.hdf) if a.hdf else None
    if found and found.aros and not kickstarts.version(ks).aros: raise Refused('Not accepted: %s with this Kickstart (%s)' % (a.hdf, volumes.AROS_ONLY))
    if a.mac_rom: mac_rom(a.mac_rom, a.mac)
    kicks = kickstarts.collect(a.kickstarts)
    kickstarts.report(kicks)
    for l in given.lines(): print(l, flush=True)
    sized = bool(given) or any(v is not None for v in (a.size, a.workbench, a.work))
    if not sized: hosttool.room(out, size(a.hdf, hfs_mb=a.hfs_mb) << 20 if a.hdf and not formats.packed(out) else 0)
    if a.make_parts: hosttool.make_parts('parts', a.parts)
    pd = parts(a.parts)
    p96, display = None, 'chip set display only (no --p96)'
    if a.p96:
        P96I = module('p96_install', os.path.join(BOOT, 'p96', 'install.py'))
        p96 = hosttool.p96_files(a.p96, P96I.P96_FILES)
    if sized:
        mac, lay = mac_part(pd, ks, a.hfs_mb)
        first = -(-lay['total'] // layout.MB)
        if a.hdf: pt, drive = sizes(partitions(a.hdf, kicks, p96, pd), first, a.size, a.workbench, a.work)
        else: pt, drive = empty_drive(first, a.size, a.work, a.workbench, given)
        pt, drive = with_floppies(pt, drive, first, given)
        hosttool.room(out, needs(pt, first) + given.beside)
    if found:
        print('Volume: %s: %s' % (a.hdf, found), flush=True)
        for l in found.notes(kickstarts.version(ks)): print(l, flush=True)
    larger = None
    if a.hdf and not sized:                        # partitions are whole MB (cart/scsi.c mount_part1), and the port's files need room
        p, has = partitions(a.hdf, kicks, p96, pd)[0], -(-found.size // (layout.MB * B))
        if found.size % (layout.MB * B) or p.files > has:
            larger = max(has, p.least)
            print('Note: the partition gets %d MB (the volume has %d KB, the files need %d KB)' % (larger, found.size >> 10, p.blocks // 2), flush=True)
    import mkimage as MK
    AMI = module('amiga_install', os.path.join(BOOT, 'amiga', 'install.py'))
    CDFS = module('cdfs_install', os.path.join(BOOT, 'cdfs', 'install.py'))
    work, beside = tempfile.mkdtemp(prefix='aosmac-'), None
    try:
        beside = tempfile.mkdtemp(prefix='.aosmac-', dir=os.path.dirname(out))      # the image takes its name when it is whole
        vol_copy = os.path.join(work, 'volume.hdf')
        try:
            if sized:
                for p in pt: print('Partition: %s, %d MB' % (p.name, p.mb), flush=True)
            if not a.hdf: pass
            elif sized or larger:
                amivol.repack(a.hdf, vol_copy, mb=pt[0].mb if sized else larger, fixed_dates=True)
                print('Volume: copied file by file', flush=True)
            else:
                shutil.copyfile(a.hdf, vol_copy)
                os.chmod(vol_copy, 0o644)
                print('Volume: copied', flush=True)
            if a.hdf:
                with amivol.Volume(vol_copy, fixed_dates=True) as opened:
                    vol = volumes.Backed(opened, volumes.spares([a.hdf]))
                    print('Amiga parts:', flush=True)
                    AMI.install(vol, os.path.join(pd, 'ShutDown'), os.path.join(pd, 'Floppy'), os.path.join(pd, 'LoadRecords'))
                    CDFS.install(vol, os.path.join(pd, 'macfs', 'MacFileSystem'))
                    if p96 is not None:
                        print('Picasso96 2.0 (%s) with Mac.card:' % a.p96, flush=True)
                        P96I.install(vol, card=os.path.join(pd, 'p96', 'Mac.card'), p96=lambda n: p96[n])
                    elif opened.exists(volumes.CARD):
                        print('Picasso96 of the volume with this Mac.card:', flush=True)
                        with open(os.path.join(pd, 'p96', 'Mac.card'), 'rb') as f: vol.replace(volumes.CARD, f.read())
                        display = 'the Picasso96 of the volume with Mac.card'
                    elif opened.exists(volumes.RTG): print('Note: Picasso96 on %s has no Mac.card: the Macintosh display needs --p96' % a.hdf, flush=True)
                    if kickstarts.images(kicks):
                        print('Kickstarts:', flush=True)
                        kickstarts.install(vol, kicks)
        except amivol.VolError as e:
            raise Refused(str(e).replace(vol_copy, a.hdf))
        tmp = os.path.join(work if formats.packed(out) else beside, 'image.hda')
        print('Image: written', flush=True)
        if sized:
            images = [vol_copy] if a.hdf else []
            for i, p in enumerate(pt[len(images):]):
                images.append(os.path.join(work, 'work%d.hdf' % i))
                if p.full: media.partition(given.disks(os.path.join(pd, 'macfs')), os.path.join(pd, 'Floppy'), images[-1], p.name, p.mb, a.hdf)
                else: amivol.empty(images[-1], p.name, p.mb, a.hdf)
            layout.write_drive(tmp, mac, first, pt, images, drive)
            for p in images: os.remove(p)
            lay = dict(total=drive * layout.MB)
        else:
            lay = MK.build_disk(pd, ks, out=tmp, amiga=vol_copy if a.hdf else None, amiga_name=volumes.map_name(found.name) if found else b'',
                                hfs_blocks=a.hfs_mb * layout.MB)
            if a.hdf: os.remove(vol_copy)
        if formats.packed(out):
            print('Image: compressed (%s)' % formats.packed(out), flush=True)
            formats.pack(tmp, os.path.join(beside, 'packed'), out)
            tmp = os.path.join(beside, 'packed')
        placed = media.place(given, tmp, out, os.path.join(pd, 'macfs'), a.replace_media, inputs)
    except amivol.VolError as e:
        raise Refused(str(e))
    except OSError as e:
        raise Refused('Not written: %s (%s)' % (e.filename or out, e.strerror or e))
    finally:
        shutil.rmtree(work, ignore_errors=True)
        if beside: shutil.rmtree(beside, ignore_errors=True)
    print('Image: %s, %d blocks (%d MB); %s; %s; Macintosh model %s' % (
        out, lay['total'], -(-lay['total'] // layout.MB), ks_what,
        'Picasso96 2.0 with Mac.card' if p96 is not None else display if a.hdf else 'empty partitions' if given else 'no Workbench partition (no --hdf)', MODELS[a.mac]['name']))
    name = os.path.basename(out)
    if len(name) > BLUESCSI_NAME_MAX:
        print('Note: %s has %d characters; BlueSCSI takes file names of at most %d' % (name, len(name), BLUESCSI_NAME_MAX))
    for l in use(out, drive) + media.use(given, placed, out, drive): print(l)
    if a.mac_rom and not formats.packed(out): show_qemu(*qemu_files(a.mac_rom, out, placed.cd, qemu=a.qemu or QEMU, script=a.script, model=a.mac, floppy=placed.floppy, drive=drive))
    return 0


def show_qemu(args, script, notes):
    for n in notes: print(n)
    print('qemu 11.1.2 with boot/qemupatches/%s (wrapper/README.md "qemu"):' % QEMU_PATCH)
    print('  ' + qemu_command(args))
    if script: print('The command as a script: %s' % script)


def start(a):
    args, script, notes = qemu_files(a.mac_rom, a.disk if a.cd else a.image, a.cd, a.disk_mb, a.qemu, a.script, a.mac, a.floppy, a.replace, a.scsi_id)
    show_qemu(args, script, notes)
    if not a.start: return 0
    sys.stdout.flush()
    try: return subprocess.run(args).returncode
    except OSError as e: raise Refused('Not started: %s (%s)' % (args[0], e.strerror))


# ---- a Kickstart alone
def source_of(path, name=None):
    """the Kickstart in the file, by its name when there are several"""
    all_ = romedit.sources(path)
    l = [s for s in all_ if name is None or s.name.lower() == name.lower()]
    if not l: raise Refused('Not found: %s in %s (it has %s)' % (name, path, ', '.join(dict.fromkeys(s.name for s in all_))))
    if len(l) > 1: raise Refused('Not chosen: a Kickstart in %s (it has %d%s; --name says which one)' % (path, len(l), ' of this name' if name else ''))
    return l[0]


def module_line(m):
    """a module as a line of the list"""
    if m.name is None: return '$%06X %7d  %-7s %-9s %4s  %-6s %-5s %s' % (m.address, m.size, '', '', '', '', '', m.note)
    return '$%06X %7d  %-7d %-9s %4d  %-6s %-5s %s' % (m.address, m.size, m.version, m.type_name, m.priority, '$%02X' % m.flags, 'on' if m.on else 'off', romedit._shown(m.name)) + (' (%s)' % m.note if m.note else '')


def list_kickstart(a):
    found = romedit.sources(a.file)
    asked = a.free or a.dump or a.search is not None or a.search_bytes or a.compare
    if len(found) > 1 and not a.name and not asked:
        for s in found: print('%-32s %s' % (s.name, s.what))
        return 0
    s = source_of(a.file, a.name)
    k = romedit.opened_source(s)
    print('Kickstart: %s (%s)' % (s.name, s.what))
    for at, version, revision, start in k.headers: print('Header:    $%06X, version %d.%d, start address $%06X' % (at, version, revision, start))
    for at, sum_, right in k.checksums: print('Checksum:  %s' % ('$%06X, %s%s' % (at, '$%08X' % sum_, '' if right else ', wrong') if sum_ is not None else '$%06X, none' % at))
    for w in k.warnings(): print('Note: ' + w)
    if not asked or a.free:
        print('%-7s %7s  %-7s %-9s %4s  %-6s %-5s %s' % ('Address', 'Bytes', 'Version', 'Type', 'Pri', 'Flags', 'State', 'Module'))
        for m in sorted(k.modules + k.loose, key=lambda m: m.address): print(module_line(m))
    if a.free:
        for at, n in k.free: print('Free: $%06X %7d' % (at, n))
    if a.dump:
        if len(a.dump) > 2: raise Refused('Not accepted: --dump %s (an address and a number of bytes are taken)' % ' '.join(a.dump))
        try: n = int(a.dump[1], 0) if len(a.dump) > 1 else 256
        except ValueError: n = 0
        if n < 1: raise Refused('Not accepted: %s (a number of bytes is taken)' % a.dump[1])
        print('\n'.join(k.dump(romedit.address_of(a.dump[0]), n)))
    for what in [a.search] * (a.search is not None) + [romedit.hexbytes(x) for x in (a.search_bytes,) if x]:
        at = k.search(what)
        print('Found: %d%s' % (len(at), ''.join(' $%06X' % x for x in at)))
    if a.compare:
        o = romedit.opened_source(source_of(a.compare, a.compare_name))
        rows, runs = k.compare(o), k.difference(o)
        print('Compared: %s (%d modules differ, %d runs of bytes)' % (a.compare, len(rows), len(runs)))
        for name, x, y, what in rows: print('  %s: %s' % (romedit._shown(name), ', '.join(what) if x and y else 'only in %s' % (a.file if x else a.compare)))
    return 0


def written(files, sources, replace):
    """[(path, bytes)] written, none of them when one is refused"""
    for i, (p, _) in enumerate(files):
        hosttool.not_an_input(p, sources)
        if os.path.isdir(p): raise Refused('Not written: %s (a drawer has this name)' % p)
        hosttool.free(p, replace)
        if os.path.realpath(p) in [os.path.realpath(q) for q, _ in files[:i]]: raise Refused('Not written: %s (two files are given this name)' % p)
    for p, d in files:
        romedit.write(p, d, sources, replace)
        print('Written: %s (%d bytes)' % (p, len(d)))


def export_kickstart(a):
    s = source_of(a.file, a.name)
    stem, dot = os.path.splitext(a.to)
    written([(stem + e + dot, d) for e, d in romedit.export(s, a.adapted, a.size, a.swap, a.pair)], [s.path], a.replace)
    return 0


# the changes of "wrapper.py edit" in the order given: option, the names of its values (those from the second number on may be left out), the command line's help
CHANGES = (('off', ('MODULE',), 1, 'switches a module off'), ('on', ('MODULE',), 1, 'switches a module on'), ('set', ('MODULE', 'FIELD', 'VALUE'), 3, 'changes the version, type, priority, flags, name or id of a module'),
           ('header', ('VERSION.REVISION', 'ADDRESS'), 1, 'changes the version in the ROM header'), ('put', ('ADDRESS', 'HEX'), 2, 'changes bytes'), ('remove', ('MODULE',), 1, 'removes a module'),
           ('move', ('MODULE', 'ADDRESS'), 1, 'moves a module'), ('add', ('FILE', 'ADDRESS'), 1, 'adds a module from a file'), ('exchange', ('MODULE', 'FILE', 'ADDRESS'), 2, 'replaces a module by a file'),
           ('changes', ('LIST',), 1, 'makes the changes of a list'), ('extract', ('MODULE', 'FILE'), 2, 'writes a module to a file'))


def shown(names, least): return ' '.join(n if i < least else '[%s]' % n for i, n in enumerate(names))


class Help(argparse.HelpFormatter):
    """the help with the values of an option as the tool takes them: argparse has no form for a number of values between two limits"""

    def _format_args(self, a, default): return a.metavar if a.nargs == '+' and a.option_strings and a.metavar else super()._format_args(a, default)


class Change(argparse.Action):
    """an option of CHANGES, kept with the others in their order"""

    def __call__(self, ap, a, values, option=None):
        names, least = next((n, k) for o, n, k, _ in CHANGES if '--' + o == self.option_strings[0])
        if not least <= len(values) <= len(names): ap.error('%s: %s' % (self.option_strings[0], shown(names, least)))
        a.ops = (a.ops or []) + [(self.option_strings[0][2:], values)]


def edit_kickstart(a):
    s = source_of(a.file, a.name)
    k, read_, files, raw = romedit.opened_source(s), [s.path], [], True if a.raw else None

    def module(text): return romedit.address_of(text) if re.fullmatch(r'(\$|0[xX])[0-9a-fA-F]+', text) else text

    def given(path, what):
        read_.append(path)
        return read(path, what)
    extracts = []
    for op, v in a.ops or []:
        at = lambda n: romedit.address_of(v[n]) if len(v) > n else None
        before = len(k.changes)
        if op in ('on', 'off'): notes = k.switch(module(v[0]), op == 'on')
        elif op == 'set': notes = k.change(module(v[0]), v[1], romedit.value_of(v[1], v[2]))
        elif op == 'header': notes = k.set_header(*romedit.version_of(v[0]), at(1))
        elif op == 'put': notes = k.edit(at(0), romedit.hexbytes(v[1]))
        elif op == 'remove': notes = k.remove(module(v[0]), a.whole)
        elif op == 'move': notes = k.move(module(v[0]), at(1), a.whole)
        elif op == 'add': notes = k.add(given(v[0], 'module'), os.path.basename(v[0]), at(1), raw)
        elif op == 'exchange': notes = k.replace(module(v[0]), given(v[1], 'module'), os.path.basename(v[1]), at(2), raw, a.whole)
        elif op == 'changes': notes = k.apply(given(v[0], 'list of changes'), v[0])
        else: extracts.append(v); continue
        for l in k.changes[before:]: print(l)
        for n in notes: print('Note: ' + n)
    for ref, path in extracts:
        x = k.extract(module(ref), raw)
        files.append((path, x.data))
        print('Extracted: %s (%s)' % (', '.join(x.names) or ref, 'load file' if x.load else 'raw bytes for $%06X' % x.address))
    if a.save_changes: files.append((a.save_changes, k.change_list()))
    if a.to: files.append((a.to, k.file()))
    if not files: print('Note: no file is written (--to, --save-changes and --extract name one)')
    written(files, read_, a.replace)
    if a.to:
        for w in k.notes_of(a.to): print('Note: ' + w)
    return 0


# the commands of other modules, which are loaded when one is given: the module, what it does
OTHERS = {'window': ('window', 'opens the window for all of this'),
          'drive': ('mkdisk', 'makes a hard drive with any number of partitions, in an image file or on an attached disk'),
          'cd': ('mkcd', 'makes an installer CD'),
          'aros': ('aros', 'loads AROS, ROM and system, from the AROS project, and shows what is kept of it'),
          'copy': ('blockcopy', 'copies a disk block by block; lists the disks that may be written to'),
          'report': ('reportfile', 'makes the fault report from the reports on a startup disk, without personal data')}


def main(argv=None):
    argv = sys.argv[1:] if argv is None else argv
    if argv and argv[0] in OTHERS:
        if argv[0] == 'window':
            argparse.ArgumentParser(prog='wrapper.py window', description='Opens the window: hard drives, installer CDs, copies of disks, Kickstart export and editor.').parse_args(argv[1:])
            tk = importlib.import_module('_tkinter').TK_VERSION if importlib.util.find_spec('_tkinter') else ''
            if not tk or tuple(map(int, tk.split('.'))) < (8, 6):
                sys.exit('Not found: tkinter with Tk 8.6 or later for %s (Python %d.%d%s)' % ((sys.executable,) + sys.version_info[:2] + (', Tk ' + tk if tk else '',)))
            return importlib.import_module('window').main()
        return importlib.import_module(OTHERS[argv[0]][0]).main(argv[1:], 'wrapper.py ' + argv[0])
    ap = argparse.ArgumentParser(prog='wrapper.py', description='Builds bootable AmigaOS disk images for a 68040 Macintosh and installer CDs; copies disks; '
                                 'lists, exports and changes the Kickstart in a file. "wrapper.py COMMAND --help" shows the options of a command.')
    sub = ap.add_subparsers(dest='cmd', required=True, metavar='COMMAND')
    for name, (_, text) in OTHERS.items(): sub.add_parser(name, help=text)
    b = sub.add_parser('build', help='makes an image with one volume')
    b.add_argument('--kickstart', help='the Kickstart it starts from (512 KB), or AROS: the AROS ROM (wrapper.py aros); not needed with --aros')
    b.add_argument('--aros', action='store_true', help='the system of AROS (wrapper.py aros) as the volume')
    b.add_argument('--hdf', help='a volume image (FFS or OFS) for the Workbench partition; without it the hard drive has no Workbench partition')
    b.add_argument('--size', type=int, metavar='MB', help='the size of the hard drive in MB of 1,048,576 bytes (default with --workbench or --work: %d). '
                   'With one of the three the volume is copied file by file into a partition of its own size; without them it keeps its size and is the only partition' % DRIVE_MB)
    b.add_argument('--workbench', type=int, metavar='MB', help='the size of the Workbench partition (default: twice its files plus 100 MB)')
    b.add_argument('--work', type=int, metavar='MB', help='the size of the empty partition Work (default: the rest; 0: none)')
    b.add_argument('--p96', help='Picasso96 2.0: its LhA archive or a drawer of its files')
    b.add_argument('--kickstarts', nargs='+', default=[], metavar='FILE', help='Kickstart files for Devs/Kickstarts: ROM images, .RTB files, rom.key, drawers or LhA archives of them')
    b.add_argument('--media', nargs='+', default=[], metavar='IMAGE', help='floppy images and one CD image that start on the Macintosh as they are, with empty partitions (or beside --hdf); .cue and .ccd are taken')
    b.add_argument('--hfs-mb', type=int, default=HFS_MB, metavar='MB', help='the size of the Macintosh volume on the image in MB (default %(default)s): room for systems in drawers '
                   'and for files copied there from Mac OS')
    b.add_argument('--mac-rom', help='the Macintosh ROM: prints the qemu command that runs the image')
    b.add_argument('--qemu', help='the qemu program in that command (default: %s)' % QEMU)
    b.add_argument('--replace-media', action='store_true', help='with --media: replaces the floppy disk and the CD that exist beside the image')
    b.add_argument('--script', action='store_true', help='with --mac-rom: writes the command as a script beside the image')
    b.add_argument('--to', help='the image file, or a drawer for %s (default: %s here); .gz, .zip, .xz: compressed' % (DEFAULT_NAME, DEFAULT_NAME))
    b.add_argument('--replace', action='store_true', help='replaces the image file, and the script of --script, when it exists')
    b.add_argument('--format', choices=formats.ENDINGS, default='.hda', help="the ending of the image's name in a drawer (default %(default)s)")
    b.add_argument('--scsi-id', type=int, choices=SCSI_IDS, help="the SCSI ID of the hard drive, in the image's name in a drawer and in the qemu command (default: the one in the name, else 0)")
    b.add_argument('--mac', default='q800', help='the Macintosh model: %s' % ', '.join(MODELS))
    b.add_argument('--parts', default=PARTS, help='the compiled parts (default %(default)s)')
    b.add_argument('--make-parts', action='store_true', help='make RELEASE=1 parts first, where the compiler is')
    q = sub.add_parser('qemu', help='shows or runs the qemu command of an image or an installer CD')
    q.add_argument('image', nargs='?', help='the disk image')
    q.add_argument('--cd', help='an install CD image instead')
    q.add_argument('--disk', help='with --cd: the hard disk image to install on (default: the name of the CD image with -disk.hda)')
    q.add_argument('--disk-mb', type=int, default=DISK_MB, help='with --cd: its size in MB when it is made (default %(default)s)')
    q.add_argument('--floppy', help='a floppy image for DF0:')
    q.add_argument('--scsi-id', type=int, choices=SCSI_IDS, help='the SCSI ID of the hard drive (default: the one in its name, else 0)')
    q.add_argument('--mac-rom', required=True, help='the Macintosh ROM')
    q.add_argument('--qemu', help='the qemu program (default: the one found)')
    q.add_argument('--script', action='store_true', help='writes the command as a script beside the image')
    q.add_argument('--replace', action='store_true', help='with --script: replaces a script with another content')
    q.add_argument('--start', action='store_true', help='starts it')
    q.add_argument('--mac', default='q800', help='the Macintosh model: %s' % ', '.join(MODELS))
    l = sub.add_parser('list', formatter_class=Help, help='lists the Kickstarts in a file, and the modules of one')
    e = sub.add_parser('export', help='writes a Kickstart to a file, without building an image')
    c = sub.add_parser('edit', formatter_class=Help, help='changes a Kickstart, without building an image')
    for x in (l, e, c):
        x.add_argument('file', help='a ROM file, a disk image, an install CD or a volume image with Kickstarts')
        x.add_argument('--name', help='which Kickstart, when the file has several')
    l.add_argument('--free', action='store_true', help='lists the free room too')
    l.add_argument('--dump', nargs='+', metavar='ADDRESS [BYTES]', help='shows bytes in hexadecimal and text (default 256)')
    l.add_argument('--search', metavar='TEXT', help='shows where a text is, in either case')
    l.add_argument('--search-bytes', metavar='HEX', help='shows where bytes are')
    l.add_argument('--compare', metavar='FILE', help='shows what differs in another Kickstart')
    l.add_argument('--compare-name', metavar='NAME', help='with --compare: which Kickstart of that file')
    e.add_argument('--to', required=True, help='the file to write')
    e.add_argument('--adapted', action='store_true', help='exports the Kickstart as an image starts from it')
    e.add_argument('--size', type=int, choices=(256, 512, 1024), help='the size in KB (default: as it is)')
    e.add_argument('--swap', action='store_true', help='swaps the bytes of each word')
    e.add_argument('--pair', action='store_true', help='writes two files for two chips: _hi with the first word of each long, _lo with the second')
    e.add_argument('--replace', action='store_true', help='replaces a file that exists')
    c.set_defaults(ops=None)
    for o, names, least, text in CHANGES: c.add_argument('--' + o, nargs='+', action=Change, dest='ops', metavar=shown(names, least), help=text)
    c.add_argument('--whole', action='store_true', help='takes the modules that lie in the same room with the one named')
    c.add_argument('--raw', action='store_true', help='takes and extracts files as raw bytes, not as load files')
    c.add_argument('--save-changes', metavar='FILE', help='writes the changes as a list, for --changes')
    c.add_argument('--to', help='the file to write the changed Kickstart to')
    c.add_argument('--replace', action='store_true', help='replaces files that exist')
    if not argv:
        ap.print_help(sys.stderr)
        return 2
    a = ap.parse_args(argv)
    alone = {'list': list_kickstart, 'export': export_kickstart, 'edit': edit_kickstart}
    if a.cmd in alone: return hosttool.run(lambda: alone[a.cmd](a))
    if a.cmd == 'qemu' and bool(a.image) == bool(a.cd): ap.error('qemu: an image or --cd ISO')
    if a.mac not in MODELS:
        ap.error('--mac %s: not a known model (%s)' % (a.mac, ', '.join('%s, the %s' % (k, v['name']) for k, v in MODELS.items())))
    return hosttool.run(lambda: build(a) if a.cmd == 'build' else start(a))


if __name__ == '__main__':
    sys.exit(main())
