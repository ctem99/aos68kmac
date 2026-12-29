#!/usr/bin/env python3
"""install.py <hdf> [--write] [--write-hfsplus] [--handler <file>] [--amicdrom]: the filesystem for CD-ROMs and Macintosh volumes
on an AmigaOS volume image. Mount entries in DEVS:DOSDrivers, which the stock Startup-Sequence mounts at
every boot (C:Mount DEVS:DOSDrivers/~(#?.info)); Activate = 1 starts each handler at mount, so a volume
shows up on Workbench at boot. Icons: the disk's own DEVS:DOSDrivers/PIPE.info without tooltypes.

macscsi.device units (cart/scsi.c): 7 = the first CD-ROM drive, 8..15 = Macintosh partition units (the k-th HFS
or HFS+ volume found at boot: partitions of the partition maps in SCSI ID order, then bare volumes); a unit
without a drive or volume opens as an empty drive, so its entry stays empty and silent.

Handler: L:MacFileSystem (macfs/, built by "make macfs"; --handler names another build's file): ISO 9660
with Rock Ridge and Joliet, HFS and HFS+. Its back ends for HFS+ and ISO 9660 are load files of their own,
L:MacFileSystem.hfsplus and L:MacFileSystem.iso, which the handler loads while such a volume is mounted
(macfs/becalls.h); they are taken from beside the handler's file. C:OpenMacProgram, which the icons of Mac programs name, is put there where the
volume has none: a program that says what is missing (macprog/missing.c, NoMacProgram in the drawer macprog beside the handler's). Options in the Control field (macfs/macfs.h):
  CD0:        unit 7, "LOWER" (plain ISO 9660 names in lower case; ISO 9660 before HFS on a hybrid disc)
  MAC0..MAC3: units 8..11, "HFSFIRST"; with --write "HFSFIRST WRITE": HFS volumes take writes
Without --write every HFS volume is read only.
--write-hfsplus: L:MacFileSystem.hfspluswrite too, the back end that the handler takes in place of
L:MacFileSystem.hfsplus where it is there: HFS+ volumes take writes (../docs/cd-hfs.md "Writing HFS+"). Without that
file they are read only; it is an extra of its own (../extras.py HFSPlusWrite), and deleting it is the way back. A volume
that has the file gets the one of this build without the option too: the handler takes none of another build.

--amicdrom: AmiCDROM 1.15 instead (Frank Munkert, Aminet disk/cdrom/AmiCDROM-1.15.lha) as L:cdrom-handler,
for comparison: CD0 "T F ML R MI", MAC0..MAC3 "T F MI HF" (ISO 9660, Rock Ridge, HFS; read only).
Written in this process through amitools' Python modules (../amivol.py).
Usage: python3 -I install.py work/test.hdf"""
import os, shutil, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.append(os.path.dirname(HERE))
import amivol, hostpaths

AMICDROM_LHA = os.environ.get('AMICDROM_LHA', hostpaths.AMINET + 'AmiCDROM-1.15.lha')
HANDLER = os.path.join(os.path.dirname(HERE), 'out', 'macfs', 'MacFileSystem')
BACK_ENDS = ('.hfsplus', '.iso')      # L:MacFileSystem.hfsplus, L:MacFileSystem.iso: the handler's file name and these
OPENER = 'C/OpenMacProgram'           # what the icons of Mac programs name (macfs/icons.c): without the extra Macintosh Software Support a program that says so (macprog/missing.c)
WRITER = '.hfspluswrite'              # L:MacFileSystem.hfspluswrite, the HFS+ back end that also writes: install_hfsplus_write

def amicdrom(unit, opts):
    return [('Handler', 'L:cdrom-handler'), ('StackSize', '10000'), ('Priority', '5'), ('GlobVec', '-1'),
            ('Activate', '1'), ('Startup', '"DEVICE=macscsi.device UNIT=%d %s"' % (unit, opts))]

def macfs(unit, control):
    """Mount entry of a filesystem on a device (dos/filehandler.h DosEnvec); the geometry fields are not used"""
    return [('FileSystem', 'L:MacFileSystem'), ('Device', 'macscsi.device'), ('Unit', str(unit)), ('Flags', '0'),
            ('Surfaces', '1'), ('BlocksPerTrack', '1'), ('Reserved', '0'), ('LowCyl', '0'), ('HighCyl', '0'),
            ('Buffers', '5'), ('BufMemType', '0'), ('StackSize', '8192'), ('Priority', '5'), ('GlobVec', '-1'),
            ('DosType', '0x4D414300'), ('Control', '"%s"' % control), ('Activate', '1')]

def entry_text(pairs):
    w = max(len(k) for k, _ in pairs)
    return ''.join('%s = %s\n' % (k.ljust(w), v) for k, v in pairs).encode()

def install(vol, handler=HANDLER, write=False, old=False):
    """vol: an open amivol.Volume (or an object with its methods); old: AmiCDROM (--amicdrom) instead of
    MacFileSystem; raises amivol.VolError, or OSError for a host file that cannot be read"""
    def put(data, dst):
        vol.delete(dst); vol.write(dst, data); print('  %s' % dst)
    if not vol.exists('DEVS/DOSDrivers/PIPE.info'):
        raise amivol.VolError('Not found: DEVS/DOSDrivers/PIPE.info on %s (icon template)' % vol.image)
    icon = vol.delete_tooltype(vol.read('DEVS/DOSDrivers/PIPE.info'), 'ACTIVATE')
    if old:
        t = tempfile.mkdtemp(prefix='cdfsinst')
        try:
            subprocess.run(['lha', '-xqw=' + t, AMICDROM_LHA], check=True)
            print('AmiCDROM 1.15:')
            put(open(os.path.join(t, 'AmiCDROM/l/cdrom-handler'), 'rb').read(), 'L/cdrom-handler')
        finally:
            shutil.rmtree(t)
        entries = [('CD0', amicdrom(7, 'T F ML R MI'))] + [('MAC%d' % k, amicdrom(8 + k, 'T F MI HF')) for k in range(4)]
    else:
        for f in [handler] + [handler + s for s in BACK_ENDS]:
            if not os.path.exists(f): raise amivol.VolError('Not found: %s (make macfs)' % f)
        print('MacFileSystem%s:' % (', HFS volumes writable' if write else ''))
        put(open(handler, 'rb').read(), 'L/MacFileSystem')
        for s in BACK_ENDS:
            put(open(handler + s, 'rb').read(), 'L/MacFileSystem' + s)
        if not vol.exists(OPENER):
            missing = os.path.join(os.path.dirname(os.path.dirname(handler)), 'macprog', 'NoMacProgram')
            if not os.path.exists(missing): raise amivol.VolError('Not found: %s (make macprog)' % missing)
            with open(missing, 'rb') as f: put(f.read(), OPENER)
        if vol.exists('L/MacFileSystem' + WRITER): install_hfsplus_write(vol, handler + WRITER)      # of one build with the handler
        mac = 'HFSFIRST WRITE' if write else 'HFSFIRST'
        entries = [('CD0', macfs(7, 'LOWER'))] + [('MAC%d' % k, macfs(8 + k, mac)) for k in range(4)]
    for name, pairs in entries:
        put(entry_text(pairs), 'DEVS/DOSDrivers/' + name)
        put(icon, 'DEVS/DOSDrivers/%s.info' % name)

def install_hfsplus_write(vol, file=HANDLER + WRITER):
    """vol: as install(); file: the back end that writes HFS+, put beside the handler that install() writes"""
    if not os.path.exists(file): raise amivol.VolError('Not found: %s (make macfs)' % file)
    print('MacFileSystem%s, HFS+ volumes writable:' % WRITER)
    dst = 'L/MacFileSystem' + WRITER
    with open(file, 'rb') as f: data = f.read()
    vol.delete(dst); vol.write(dst, data); print('  %s' % dst)

def main():
    argv = sys.argv[1:]
    if not argv or argv[0].startswith('-'): sys.exit(__doc__)
    handler = argv[argv.index('--handler') + 1] if '--handler' in argv else HANDLER
    try:
        with amivol.Volume(argv[0]) as vol:
            install(vol, handler, '--write' in argv, '--amicdrom' in argv)
            if '--write-hfsplus' in argv: install_hfsplus_write(vol, handler + WRITER)
    except amivol.VolError as e:
        sys.exit(str(e))
    except OSError as e:
        sys.exit('Not read: %s (%s)' % (e.filename, e.strerror))

if __name__ == '__main__':
    main()
