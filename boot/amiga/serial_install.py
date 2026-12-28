#!/usr/bin/env python3
"""serial_install.py <hdf>: the Macintosh's serial ports under the system's own settings, on an AmigaOS volume image:
  C/MacSerial             the command (../out/MacSerial: make macserial; macserial.c): serial.device follows the
                          Serial preferences; MacSerial PRINTER 0|1 sets the port of a serial printer
  Devs/DOSDrivers/SER1    the mount entry of SER1:, the printer port as SER: is the modem port (+ .info: the volume's
                          own Devs/DOSDrivers/PIPE.info, left out without one)
  S/User-Startup          the line "C:MacSerial QUIET" (added once)
The entry goes through L:Port-Handler, which takes device, unit, rate and format from a FileSysStartupMsg; Mount makes
one for "EHandler =", none for "Handler =", and for "FileSystem =" only with a disk's geometry in the entry (3.1
source c/mount/mount.c). GlobVec 0: the handler has a BCPL header (l/port-handler/bcpl.asm); StackSize counts
longwords for it (kickstart/dos/cli_init.c). ForceLoad: no filesystem of the same DosType is taken instead of it.
Written in this process through amitools' Python modules (../amivol.py).
Usage: python3 -I amiga/serial_install.py work/test.hdf"""
import os, sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.append(os.path.dirname(HERE))
import amivol

PROG = os.path.join(HERE, '..', 'out', 'MacSerial')
LINE = 'C:MacSerial QUIET'
STARTUP = 'S/User-Startup'
DRIVERS = 'Devs/DOSDrivers/'
ENTRY = '''/* SER1: the Mac's printer port (serial.device unit 1) */

EHandler	= L:Port-Handler
Device		= serial.device
Unit		= 1
Flags		= 0
Baud		= 9600
Control		= "8N1"
StackSize	= 2000
Priority	= 5
GlobVec		= 0
ForceLoad	= 1
Activate	= 0
'''


def install(vol, macserial=PROG):
    """vol: an open amivol.Volume (or an object with its methods); raises amivol.VolError; returns the program's bytes"""
    if not os.path.exists(macserial): raise amivol.VolError('Not installed: C:MacSerial (out/MacSerial not built: make macserial)')
    with open(macserial, 'rb') as f: data = f.read()
    put = [('C/MacSerial', data), (DRIVERS + 'SER1', ENTRY.encode('latin-1'))]
    if vol.exists(DRIVERS + 'PIPE.info'): put.append((DRIVERS + 'SER1.info', vol.read(DRIVERS + 'PIPE.info')))
    for path, content in put:
        vol.delete(path)
        vol.write(path, content)
    old = vol.read(STARTUP).decode('latin-1') if vol.exists(STARTUP) else ''
    if LINE not in old:
        vol.replace(STARTUP, (old + ('' if not old or old.endswith('\n') else '\n') + LINE + '\n').encode('latin-1'))
    return len(data)


def main():
    if len(sys.argv) != 2 or sys.argv[1].startswith('-'): sys.exit(__doc__)
    try:
        with amivol.Volume(sys.argv[1]) as vol: n = install(vol)
    except amivol.VolError as e:
        sys.exit(str(e))
    print('Installed: C:MacSerial (%d bytes), SER1: in DEVS:DOSDrivers on %s, S:User-Startup runs "%s"' % (n, sys.argv[1], LINE))


if __name__ == '__main__':
    main()
