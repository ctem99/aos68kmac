#!/usr/bin/env python3
"""install.py <hdf>: diskimage.device 52.35 (Fredrik Wikstrom, Aminet disk/misc/diskimage.m68k-aos.tar.bz2;
68020+, OS 3.0+) on an AmigaOS volume image, so that .adf/.hdf/.iso files on any mounted
volume can be used as drives:
  DEVS:diskimage.device, DEVS:DiskImage/<plugins>   the device and its format plugins (ADF, HDF and ISO
                                                    need none; DMS, NRG, CUE, ... use them)
  LIBS:z.library, LIBS:bzip2.library                compressed images (.adz, .gz, .bz2)
  C:MountDiskImage, C:MountHDF                      insert/eject an image; mount a single-partition .hdf
  DEVS:DOSDrivers/IDF0 (+ .info)                    unit 0: floppy-sized images (.adf), FFS
  DEVS:DOSDrivers/ICD0 (+ .info)                    unit 4: CD images (.iso), the filesystem of
                                                    cdfs/install.py (L:MacFileSystem; if that is
                                                    missing, L:cdrom-handler, L:CacheCDFS or
                                                    L:CDFileSystem)
Not installed: the DMG plugin's expat.library. The window for these drives, DiskImageGUI of the same archive, is an
extra of its own (install_gui, ../extras.py DiskImageGui):
  SYS:System/DiskImageGUI (+ .info), LOCALE:Catalogs/<language>/diskimagegui.catalog
  ENVARC:DiskImage/unit_4.xml, unit_5.xml           these units are CD drives
  SYS:Classes/Images/png.image, titlebar.image, LIBS:screennotify.library    where the system has none: the first from
                                                    the same archive, the others from Aminet dev/gui/titlebar_ic.lha
                                                    and util/libs/ScreenNotify10.lha
It opens with the ReAction or ClassAct classes of CLASSES alone, which are the system's.
The archive's IDF0/ICD0 entries take Device and Unit from their icons' tooltypes; here they are lines of
the entries, and the icons are the disk's own DEVS:DOSDrivers/PIPE.info without tooltypes. Both entries
are mounted at boot (Activate = 1) and stay empty until an image is inserted:
  MountDiskImage DRIVE IDF0: Work:Games/disk.adf
  MountDiskImage UNIT 4 Work:CDs/disc.iso      (DRIVE ICD0: answers "device not found": MountDiskImage
                                                asks the handler for ACTION_GET_DISK_FSSM / its FSSM)
  MountHDF UNIT 8 HDF Work:Images/partition.hdf
  MountDiskImage DRIVE IDF0: EJECT
Written in this process through amitools' Python modules (../amivol.py).
Usage: python3 -I install.py work/test.hdf   (DISKIMAGE_TBZ, SCREENNOTIFY_LHA, TITLEBAR_LHA = the Aminet archives)"""
import os, sys, tarfile

sys.path.append(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import amivol, hostpaths
from hosttool import Refused, lha_files

TBZ = os.environ.get('DISKIMAGE_TBZ', hostpaths.AMINET + 'diskimage.m68k-aos.tar.bz2')
SCREENNOTIFY = os.environ.get('SCREENNOTIFY_LHA', hostpaths.AMINET + 'ScreenNotify10.lha')
TITLEBAR = os.environ.get('TITLEBAR_LHA', hostpaths.AMINET + 'titlebar_ic.lha')
GUI = 'System/DiskImageGUI'
# what the window opens besides: kept where the system has it
GUI_LIBS = ('Libs/screennotify.library', 'Classes/Images/titlebar.image', 'Classes/Images/png.image')
# the system's classes that DiskImageGUI ends without ("Failed to open class")
CLASSES = tuple('Classes/' + c for c in ('window.class', 'requester.class', 'Gadgets/layout.gadget', 'Gadgets/button.gadget', 'Gadgets/speedbar.gadget',
                                         'Gadgets/chooser.gadget', 'Gadgets/listbrowser.gadget', 'Images/label.image', 'Images/bitmap.image'))

IDF0 = [('Device', 'diskimage.device'), ('Unit', '0'), ('Flags', '0'), ('Surfaces', '2'), ('BlocksPerTrack', '11'),
        ('Reserved', '2'), ('Mask', '0x7ffffffc'), ('MaxTransfer', '0x00200000'), ('Interleave', '0'),
        ('LowCyl', '0'), ('HighCyl', '79'), ('Buffers', '5'), ('BufMemType', '1'), ('StackSize', '4096'),
        ('Priority', '5'), ('GlobVec', '-1'), ('DosType', '0x444F5300'), ('Activate', '1')]

def icd0(fs):
    if fs == 'cdrom-handler':
        return [('Handler', 'L:cdrom-handler'), ('StackSize', '10000'), ('Priority', '5'), ('GlobVec', '-1'),
                ('Activate', '1'), ('Startup', '"DEVICE=diskimage.device UNIT=4 T F ML R MI"')]
    base = [('FileSystem', 'L:' + fs), ('Device', 'diskimage.device'), ('Unit', '4'), ('Flags', '0'),
            ('Surfaces', '1'), ('BlocksPerTrack', '1'), ('Reserved', '0'), ('LowCyl', '0'), ('HighCyl', '0'),
            ('Buffers', '5'), ('BufMemType', '0'), ('GlobVec', '-1'), ('Activate', '1')]
    if fs == 'MacFileSystem':
        return base + [('StackSize', '8192'), ('Priority', '5'), ('DosType', '0x4D414300'), ('Control', '"LOWER"')]
    if fs == 'CacheCDFS':
        return base + [('StackSize', '8192'), ('Priority', '10'), ('DosType', '0x43443031'), ('Control', '"MD=0 LC=1 DC=8"')]
    return base + [('StackSize', '4096'), ('Priority', '10'), ('DosType', '0x43443031')]

def entry_text(pairs):
    w = max(len(k) for k, _ in pairs)
    return ''.join('%s = %s\n' % (k.ljust(w), v) for k, v in pairs).encode()

def members(tbz):
    """{path below the archive's drawer: data}"""
    with tarfile.open(tbz) as tf:
        return {m.name.split('/', 1)[1]: tf.extractfile(m).read() for m in tf if m.isfile() and '/' in m.name}

def install(vol, tbz=TBZ):
    """vol: an open amivol.Volume (or an object with its methods); tbz: the Aminet archive; raises amivol.VolError, or
    OSError for an archive that cannot be read"""
    def put(data, dst):
        vol.delete(dst); vol.write(dst, data); print('  %s' % dst)
    if not vol.exists('DEVS/DOSDrivers/PIPE.info'):
        raise amivol.VolError('Not found: DEVS/DOSDrivers/PIPE.info on %s (icon template)' % vol.image)
    icon = vol.delete_tooltype(vol.read('DEVS/DOSDrivers/PIPE.info'), 'ACTIVATE')
    files = members(tbz)
    put(files['Devs/diskimage.device'], 'DEVS/diskimage.device')
    vol.makedir('DEVS/DiskImage')
    for f in sorted(files):
        if f.startswith('Devs/DiskImage/'): put(files[f], 'DEVS/DiskImage/' + f.rsplit('/', 1)[1])
    for f in ('z.library', 'bzip2.library'): put(files['Libs/' + f], 'LIBS/' + f)
    for f in ('MountDiskImage', 'MountHDF'): put(files['C/' + f], 'C/' + f)
    put(entry_text(IDF0), 'DEVS/DOSDrivers/IDF0')
    put(icon, 'DEVS/DOSDrivers/IDF0.info')
    fs = next((f for f in ('MacFileSystem', 'cdrom-handler', 'CacheCDFS', 'CDFileSystem') if vol.exists('L/' + f)), None)
    if fs:
        put(entry_text(icd0(fs)), 'DEVS/DOSDrivers/ICD0')
        put(icon, 'DEVS/DOSDrivers/ICD0.info')
    else:
        print('  no CD filesystem in L: (cdfs/install.py), ICD0 not installed')

def install_gui(vol, tbz=TBZ, screennotify=SCREENNOTIFY, titlebar=TITLEBAR):
    """DiskImageGUI, as install(); its icon keeps CX_POPUP=yes, without which it starts with no window, and loses DONOTWAIT, a
    word of WBStartup"""
    files = members(tbz)
    def loose(path, member):
        if not os.path.exists(path): raise amivol.VolError('Not found: %s' % path)
        try: data = lha_files(path).get(member)
        except Refused as e: raise amivol.VolError(str(e))
        if data is None: raise amivol.VolError('Not found: %s in %s' % (member, path))
        return data
    out = {GUI: files['DiskImageGUI'], GUI + '.info': vol.delete_tooltype(files['DiskImageGUI.info'], 'DONOTWAIT')}
    for f in sorted(files):
        if f.startswith('Catalogs/') and f.lower().endswith('/diskimagegui.catalog'): out['Locale/' + f] = files[f]
        elif f.startswith('ENVARC/'): out['Prefs/Env-Archive/' + f.split('/', 1)[1]] = files[f]
    libs = (loose(screennotify, 'ScreenNotify/libs/screennotify.library'), loose(titlebar, 'titlebar_ic/Classes/Images/titlebar.image'),
            files['Classes/Images/png.image'])
    out.update((p, data) for p, data in zip(GUI_LIBS, libs) if not vol.exists(p))
    for p, data in out.items():
        parts = p.split('/')[:-1]
        for d in ['/'.join(parts[:i + 1]) for i in range(len(parts))]:
            if not vol.exists(d) and not vol.makedir(d): raise amivol.VolError('Not made: the drawer %s' % d)
        vol.delete(p); vol.write(p, data); print('  %s' % p)


def main():
    if len(sys.argv) != 2: sys.exit(__doc__.split('\n')[-1])
    try:
        with amivol.Volume(sys.argv[1]) as vol: install(vol)
    except amivol.VolError as e:
        sys.exit(str(e))
    except OSError as e:
        sys.exit('Not read: %s (%s)' % (e.filename, e.strerror))


if __name__ == '__main__':
    main()
