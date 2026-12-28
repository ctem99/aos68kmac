#!/usr/bin/env python3
"""install.py <hdf> [--write] [--build DIR]: the Macintosh's own floppy drive on an AmigaOS volume image, for PC and Macintosh disks.
  Devs/macfloppy.device            the drive as a trackdisk-like device (macfloppy.c)
  C/EjectFloppy                    the command that puts the disk out: the drive has no button for it (ejectfloppy.c)
  Tools/EjectFloppy (+ .info)      the same program as a Workbench tool, with the icon of the volume's
                                   System/NoFastMem.info (amiga/install.py tool_icon)
  Devs/DOSDrivers/PCFD (+ .info)   PC disks, by the system's own L:CrossDOSFileSystem
  Devs/DOSDrivers/MACFD (+ .info)  Macintosh disks, by L:MacFileSystem (cdfs/install.py puts it on the volume); QUIET: a disk without a
                                   Macintosh volume counts as no disk, so that a PC disk has one icon. Read only; with --write
                                   HFS disks take writes
The stock Startup-Sequence mounts the entries at every boot (C:Mount DEVS:DOSDrivers/~(#?.info)); Activate = 1 starts
each filesystem at mount, so a disk shows up on Workbench. On a Macintosh without such a drive, or in an emulator without
one, the device does not open and both stay without a disk. Icons of the entries: the disk's own
DEVS:DOSDrivers/PIPE.info without tooltypes. --build: the build directory (default ../out; make macfloppy).
Written in this process through amitools' Python modules (../amivol.py).
Usage: python3 -I install.py work/test.hdf"""
import importlib.util, os, sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.append(os.path.dirname(HERE))
import amivol

BUILD = os.path.join(os.path.dirname(HERE), 'out')
PIPE = 'DEVS/DOSDrivers/PIPE.info'

# the geometry is the one of a 1.44 MB disk; a smaller PC disk states its own in its boot sector, which CrossDOS takes. FORMAT makes a disk by this one
PCFD = [('FileSystem', 'L:CrossDOSFileSystem'), ('Device', 'macfloppy.device'), ('Unit', '0'), ('Flags', '0'),
        ('Surfaces', '2'), ('SectorsPerTrack', '18'), ('SectorSize', '512'), ('Reserved', '1'), ('Interleave', '0'),
        ('LowCyl', '0'), ('HighCyl', '79'), ('Buffers', '5'), ('BufMemType', '0'), ('StackSize', '4096'),
        ('Priority', '10'), ('GlobVec', '-1'), ('DosType', '0x4D534400'), ('Activate', '1')]

def macfd(write):
    """as the entries MAC0 to MAC3 (cdfs/install.py macfs): the geometry fields are not used"""
    return [('FileSystem', 'L:MacFileSystem'), ('Device', 'macfloppy.device'), ('Unit', '0'), ('Flags', '0'),
            ('Surfaces', '1'), ('BlocksPerTrack', '1'), ('Reserved', '0'), ('LowCyl', '0'), ('HighCyl', '0'),
            ('Buffers', '5'), ('BufMemType', '0'), ('StackSize', '8192'), ('Priority', '5'), ('GlobVec', '-1'),
            ('DosType', '0x4D414300'), ('Control', '"HFSFIRST QUIET%s"' % (' WRITE' if write else '')), ('Activate', '1')]

def entry_text(pairs):
    w = max(len(k) for k, _ in pairs)
    return ''.join('%s = %s\n' % (k.ljust(w), v) for k, v in pairs).encode()

def tools():
    """amiga/install.py, by its path: it has this script's name"""
    spec = importlib.util.spec_from_file_location('amiga_install', os.path.join(os.path.dirname(HERE), 'amiga', 'install.py'))
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m

def install(vol, build=BUILD, write=False):
    """vol: an open amivol.Volume (or an object with its methods); build: the directory with macfloppy/; raises
    amivol.VolError, or OSError for a host file that cannot be read"""
    def put(data, dst):
        vol.delete(dst); vol.write(dst, data); print('  %s' % dst)
    t = tools()
    for p, what in ((PIPE, 'icon template'), (t.TEMPLATE, 'icon template'), ('L/MacFileSystem', 'cdfs/install.py')):
        if not vol.exists(p): raise amivol.VolError('Not found: %s on %s (%s)' % (p, vol.image, what))
    device, eject = (os.path.join(build, 'macfloppy', n) for n in ('macfloppy.device', 'EjectFloppy'))
    for f in (device, eject):
        if not os.path.exists(f): raise amivol.VolError('Not found: %s (make macfloppy)' % f)
    icon = vol.delete_tooltype(vol.read(PIPE), 'ACTIVATE')
    print('Macintosh floppy drive%s:' % (', HFS disks writable' if write else ''))
    put(open(device, 'rb').read(), 'Devs/macfloppy.device')
    program = open(eject, 'rb').read()
    put(program, 'C/EjectFloppy')
    put(program, 'Tools/EjectFloppy')
    put(t.tool_icon(vol.read(t.TEMPLATE)), 'Tools/EjectFloppy.info')
    for name, pairs in (('PCFD', PCFD), ('MACFD', macfd(write))):
        put(entry_text(pairs), 'Devs/DOSDrivers/' + name)
        put(icon, 'Devs/DOSDrivers/%s.info' % name)

def main():
    argv = sys.argv[1:]
    if not argv or argv[0].startswith('-'): sys.exit(__doc__)
    build = argv[argv.index('--build') + 1] if '--build' in argv else BUILD
    try:
        with amivol.Volume(argv[0]) as vol: install(vol, build, '--write' in argv)
    except amivol.VolError as e:
        sys.exit(str(e))
    except OSError as e:
        sys.exit('Not read: %s (%s)' % (e.filename, e.strerror))

if __name__ == '__main__':
    main()
