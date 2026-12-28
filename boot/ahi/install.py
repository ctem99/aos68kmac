#!/usr/bin/env python3
"""install.py <hdf> [--ahi LHA]: AHI with the driver of the Mac's sound chip on an AmigaOS volume image (../docs/ahi.md):
  DEVS:AHI/macsound.audio         the driver (../out/ahi/: make ahi)
  DEVS:AudioModes/MACSOUND        its mode file
and each of these only where the volume has none of its own (OWN):
  DEVS:ahi.device                 4.18, the version for 68020 and later (Aminet driver/audio/ahiusr_4.18.lha)
  SYS:Prefs/AHI, AHI.info         its preferences program, the one made with bgui.library
  LIBS:bgui.library               41.8, from the same archive
  ENVARC:Sys/ahi.prefs            AHI's settings: the Mac's mode for every unit (prefs)
Settings that are there stay: the mode is then chosen in SYS:Prefs/AHI. Not installed: the drivers and modes of Amiga cards,
the handler AUDIO:, catalogs and the guide.
Written in this process through amitools' Python modules (../amivol.py).
Usage: python3 -I ahi/install.py work/test.hdf   (AHI_LHA = the Aminet archive)"""
import argparse, os, struct, sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.append(os.path.dirname(HERE))
import amivol, hostpaths
from hosttool import Refused, lha_files

AHI = os.environ.get('AHI_LHA', hostpaths.AMINET + 'ahiusr_4.18.lha')
BUILD = os.path.join(HERE, '..', 'out', 'ahi')
DRIVER = (('macsound.audio', 'Devs/AHI/macsound.audio'), ('MACSOUND', 'Devs/AudioModes/MACSOUND'))
PREFS = 'Prefs/Env-Archive/Sys/ahi.prefs'
# kept where the system has it: the path, its file in the archive
FROM = (('Devs/ahi.device', 'AHI/User/Devs/ahi.device'), ('Prefs/AHI', 'AHI/User/Prefs/AHI_BGUI'), ('Prefs/AHI.info', 'AHI/User/Prefs/AHI.info'),
        ('Libs/bgui.library', 'AHI/BGUI/bgui.library'))
OWN = tuple(p for p, _ in FROM) + (PREFS,)

MODE, RATE = 0x4D430001, 22255          # the one mode of MACSOUND (modes.py) and its rate
UNITS = (0, 1, 2, 3, 255)               # 255, AHI_NO_UNIT: the programs that use AHI without a unit
CHANNELS = 4                            # the sounds that a unit plays at once; each gets a CHANNELS-th of the level (../docs/ahi.md "What is heard")


def prefs(channels=CHANNELS):
    """ENVARC:Sys/ahi.prefs, IFF FORM PREF (devices/ahi.h): PRHD, AHIG (struct AHIGlobalPrefs, 22 bytes: ahigp_MaxCPU 90 %, all else off) and one AHIU
    (struct AHIUnitPrefs, 32 bytes) per unit: output volume and input gain 1.0, no monitor volume, the first input and output"""
    chunk = lambda name, data: name + struct.pack('>I', len(data)) + data
    body = b'PREF' + chunk(b'PRHD', bytes(6)) + chunk(b'AHIG', struct.pack('>4HiHHiH', 0, 0, 0, 0, 0xE666, 0, 0, 0, 0))
    for u in UNITS: body += chunk(b'AHIU', struct.pack('>BBHIIiiiII', u, 0, channels, MODE, RATE, 0, 0x10000, 0x10000, 0, 0))
    return chunk(b'FORM', body)


def install(vol, build=BUILD, ahi=AHI):
    """vol: an open amivol.Volume (or an object with its methods); build: the drawer of the compiled driver; ahi: the archive; raises amivol.VolError"""
    out = {}
    for name, dst in DRIVER:
        p = os.path.join(build, name)
        if not os.path.exists(p): raise amivol.VolError('Not found: %s (make ahi)' % p)
        with open(p, 'rb') as f: out[dst] = f.read()
    if not os.path.exists(ahi): raise amivol.VolError('Not found: %s (Aminet driver/audio/ahiusr_4.18.lha)' % ahi)
    try: files = lha_files(ahi)
    except Refused as e: raise amivol.VolError(str(e))
    lack = next((m for _, m in FROM if m not in files), None)
    if lack: raise amivol.VolError('Not found: %s in %s' % (lack, ahi))
    own = {**{p: files[m] for p, m in FROM}, PREFS: prefs()}
    for p in OWN:
        if vol.exists(p): print('%s: kept' % p)
        else: out[p] = own[p]
    for p, data in out.items():
        parts = p.split('/')[:-1]
        for d in ['/'.join(parts[:i + 1]) for i in range(len(parts))]:
            if not vol.exists(d) and not vol.makedir(d): raise amivol.VolError('Not made: the drawer %s' % d)
        vol.delete(p)
        vol.write(p, data)
        print('%s: %d bytes' % (p, len(data)))


def main():
    ap = argparse.ArgumentParser(description="Installs AHI with the driver of the Macintosh's sound chip on a volume image.")
    ap.add_argument('hdf')
    ap.add_argument('--ahi', default=AHI, metavar='LHA')
    a = ap.parse_args()
    try:
        with amivol.Volume(a.hdf) as vol: install(vol, ahi=a.ahi)
    except amivol.VolError as e:
        sys.exit(str(e))


if __name__ == '__main__':
    main()
