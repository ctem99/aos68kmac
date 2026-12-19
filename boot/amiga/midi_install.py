#!/usr/bin/env python3
"""midi_install.py <hdf> [--camd LHA]: CAMD MIDI support on an AmigaOS volume image.
  LIBS:camd.library      camd.library 40.5 (Aminet mus/midi/camd40, camd40/camd.library), unchanged
  DEVS:Midi/macmidi      the CAMD driver for MIDI interfaces on the Mac serial ports (../out/macmidi:
                         make macmidi; amiga/macmidi.c)
camd.library loads every driver in DEVS:Midi when it is first opened. Programs then link to the
clusters macmidi.out.<n> and macmidi.in.<n> (ports: amiga/macmidi.c). The interface needs a MIDI Clock
for its serial port (Early Startup Control ▸ Serial Options).
Written in this process through amitools' Python modules (../amivol.py).
Usage: python3 -I amiga/midi_install.py work/test.hdf   (CAMD_LHA = the Aminet archive)"""
import argparse, os, shutil, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.append(os.path.dirname(HERE))
import amivol

AMINET = '/Volumes/osport/resources/soft/amigaos/m68k/aminet/'
CAMD = os.environ.get('CAMD_LHA', AMINET + 'camd40.lha')
LHA = os.environ.get('LHA', 'lha')
DRIVER = os.path.join(HERE, '..', 'out', 'macmidi')


def install(vol, camd=CAMD, driver=DRIVER):
    """vol: an open amivol.Volume (or an object with its methods); raises amivol.VolError"""
    if not os.path.exists(driver): raise amivol.VolError('Not found: %s (make macmidi)' % driver)
    if not os.path.exists(camd): raise amivol.VolError('Not found: %s (Aminet mus/midi/camd40.lha)' % camd)
    t = tempfile.mkdtemp(prefix='camd')
    try:
        r = subprocess.run([LHA, 'xqw=' + t, os.path.abspath(camd)], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        lib = os.path.join(t, 'camd40', 'camd.library')
        if r.returncode or not os.path.exists(lib):
            raise amivol.VolError('Not extracted: camd40/camd.library from %s (%s)' % (camd, r.stdout.strip()))
        vol.makedir('Devs/Midi')
        for src, dst in ((lib, 'Libs/camd.library'), (driver, 'Devs/Midi/macmidi')):
            with open(src, 'rb') as f: data = f.read()
            vol.delete(dst)
            vol.write(dst, data)
    finally:
        shutil.rmtree(t, ignore_errors=True)


def main():
    ap = argparse.ArgumentParser(description='Installs camd.library and the macmidi CAMD driver on a volume image.')
    ap.add_argument('hdf')
    ap.add_argument('--camd', default=CAMD)
    a = ap.parse_args()
    try:
        with amivol.Volume(a.hdf) as vol: install(vol, a.camd)
    except amivol.VolError as e:
        sys.exit(str(e))
    print('camd.library and Devs/Midi/macmidi written to %s' % a.hdf)


if __name__ == '__main__':
    main()
