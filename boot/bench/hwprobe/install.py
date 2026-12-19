#!/usr/bin/env python3
"""install.py <hdf>: put the hardware probe on an AmigaOS volume image as C:HWProbe (docs/diagnostics.md "Hardware
probe") and the line "HWProbe VALIDATE PENDING" into S:User-Startup (docs/diagnostics.md "Full check": it runs
the Full Check's AmigaOS part only after the Mac part of the same Mac startup, and does nothing
otherwise; added once). The reports go to S:Probe/, which the program creates when it first writes one.
Written in this process through amitools' Python modules (../../amivol.py).
Usage: python3 -I bench/hwprobe/install.py work/test.hdf   (needs out/hwp/HWProbe: make hwprobe)"""
import os, sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.append(os.path.dirname(os.path.dirname(HERE)))
import amivol

PROG = os.path.join(HERE, '..', '..', 'out', 'hwp', 'HWProbe')
LINE = 'C:HWProbe VALIDATE PENDING'
STARTUP = 'S/User-Startup'


def install(vol, prog=PROG):
    """vol: an open amivol.Volume (or an object with its methods); raises amivol.VolError; returns the program's bytes"""
    if not os.path.exists(prog): raise amivol.VolError('Not installed: C:HWProbe (out/hwp/HWProbe not built: make hwprobe)')
    with open(prog, 'rb') as f: data = f.read()
    vol.delete('C/HWProbe')
    vol.write('C/HWProbe', data)
    old = vol.read(STARTUP).decode('latin-1') if vol.exists(STARTUP) else ''
    if LINE not in old:
        vol.replace(STARTUP, (old + ('' if not old or old.endswith('\n') else '\n') + LINE + '\n').encode('latin-1'))
    return len(data)


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    try:
        with amivol.Volume(sys.argv[1]) as vol: n = install(vol)
    except amivol.VolError as e:
        sys.exit(str(e))
    print('Installed: C:HWProbe on %s (%d bytes), S:User-Startup runs "%s"' % (sys.argv[1], n, LINE))


if __name__ == '__main__':
    main()
