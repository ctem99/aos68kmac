#!/usr/bin/env python3
"""install.py <hdf> [--handler <file>]: the shared folder of a BlueSCSI's SD card as a volume, on an AmigaOS volume
image. Copies the filesystem to L:ToolboxFileSystem (toolboxfs/, built by "make toolboxfs"; --handler names another
build's file) and writes the mount entry DEVS:DOSDrivers/SD0, which the stock Startup-Sequence mounts at every boot
(C:Mount DEVS:DOSDrivers/~(#?.info)); Activate = 1 starts the handler at mount, so the volume shows up on Workbench
at boot. The handler looks for the BlueSCSI itself (SCSI IDs 0 to 6); without one that has its Toolbox on, SD0: is not
mounted and the handler leaves memory. Icon: the disk's own DEVS:DOSDrivers/PIPE.info without tooltypes.
Written in this process through amitools' Python modules (../amivol.py).
Usage: python3 -I install.py work/test.hdf"""
import os, sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.append(os.path.dirname(HERE))
import amivol

HANDLER = os.path.join(os.path.dirname(HERE), 'out', 'toolboxfs', 'ToolboxFileSystem')
ENTRY = [('Handler', 'L:ToolboxFileSystem'), ('StackSize', '16384'), ('Priority', '5'), ('GlobVec', '-1'), ('Activate', '1')]

def install(vol, handler=HANDLER):
    """vol: an open amivol.Volume (or an object with its methods); raises amivol.VolError, or OSError for a host file
    that cannot be read"""
    def put(data, dst):
        vol.delete(dst); vol.write(dst, data); print('  %s' % dst)
    if not vol.exists('DEVS/DOSDrivers/PIPE.info'):
        raise amivol.VolError('Not found: DEVS/DOSDrivers/PIPE.info on %s (icon template)' % vol.image)
    icon = vol.delete_tooltype(vol.read('DEVS/DOSDrivers/PIPE.info'), 'ACTIVATE')
    if not os.path.exists(handler): raise amivol.VolError('Not found: %s (make toolboxfs)' % handler)
    print('ToolboxFileSystem:')
    put(open(handler, 'rb').read(), 'L/ToolboxFileSystem')
    put(''.join('%-9s = %s\n' % p for p in ENTRY).encode(), 'DEVS/DOSDrivers/SD0')
    put(icon, 'DEVS/DOSDrivers/SD0.info')

def main():
    argv = sys.argv[1:]
    if not argv or argv[0].startswith('-'): sys.exit(__doc__)
    handler = argv[argv.index('--handler') + 1] if '--handler' in argv else HANDLER
    try:
        with amivol.Volume(argv[0]) as vol: install(vol, handler)
    except amivol.VolError as e:
        sys.exit(str(e))
    except OSError as e:
        sys.exit('Not read: %s (%s)' % (e.filename, e.strerror))

if __name__ == '__main__':
    main()
