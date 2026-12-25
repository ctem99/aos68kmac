#!/usr/bin/env python3
"""kermit_install.py <hdf> [--kermit LHA]: file transfer over a serial port on an AmigaOS volume image.
  C:kermit      C-Kermit 5A(188) (Aminet comm/misc/C-Kermit-5A, kermit/bin/ckiker.exe), unchanged
It uses serial.device unit 0, the modem port, where no other is named (docs/serial-midi.md "Kermit").
Written in this process through amitools' Python modules (../amivol.py).
Usage: python3 -I amiga/kermit_install.py work/test.hdf   (KERMIT_LHA = the Aminet archive)"""
import argparse, os, sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.append(os.path.dirname(HERE))
import amivol, hostpaths
from hosttool import Refused, lha_files

KERMIT = os.environ.get('KERMIT_LHA', hostpaths.AMINET + 'C-Kermit-5A.lha')
MEMBER = 'kermit/bin/ckiker.exe'


def install(vol, kermit=KERMIT):
    """vol: an open amivol.Volume (or an object with its methods); raises amivol.VolError; returns the program's bytes"""
    if not os.path.exists(kermit): raise amivol.VolError('Not found: %s (Aminet comm/misc/C-Kermit-5A.lha)' % kermit)
    try: data = lha_files(kermit).get(MEMBER)
    except Refused as e: raise amivol.VolError(str(e))
    if data is None: raise amivol.VolError('Not found: %s in %s' % (MEMBER, kermit))
    vol.delete('C/kermit')
    vol.write('C/kermit', data)
    return len(data)


def main():
    ap = argparse.ArgumentParser(description='Installs C-Kermit on a volume image.')
    ap.add_argument('hdf')
    ap.add_argument('--kermit', default=KERMIT)
    a = ap.parse_args()
    try:
        with amivol.Volume(a.hdf) as vol: n = install(vol, a.kermit)
    except amivol.VolError as e:
        sys.exit(str(e))
    print('C/kermit (%d bytes) written to %s' % (n, a.hdf))


if __name__ == '__main__':
    main()
