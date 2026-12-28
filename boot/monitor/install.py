#!/usr/bin/env python3
"""install.py <hdf> [--driver FILE] [--workbench WxH [DEPTH]]: put MacChipset, the chip set's monitor driver with modes
of the Macintosh displays' sizes (macchipset.c), on an AmigaOS volume image.
  Devs/Monitors/MacChipset        the driver (../out/MacChipset: make macchipset; --driver: another one, e.g.
                                  ../out/release/MacChipset); S:Startup-Sequence runs what is in DEVS:Monitors
  Devs/Monitors/MacChipset.info   the icon of the volume's Storage/Monitors/Multiscan, else of Devs/Monitors/NTSC; a
                                  volume with neither gets none, with a note
  --workbench                     also Prefs/Env-Archive/Sys/screenmode.prefs: the Workbench on the driver's mode of that
                                  size (the Macintosh display's or a smaller Macintosh size), DEPTH planes (2 when left out)
Picasso96 and Mac.card (p96/install.py: Devs/Monitors/Mac) stay as they are.
Written in this process through amitools' Python modules (../amivol.py).
Usage: python3 -I install.py work/test.hdf"""
import os, re, sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.append(os.path.dirname(HERE))
import amivol

NAME = 'Devs/Monitors/MacChipset'
ICONS = ('Storage/Monitors/Multiscan.info', 'Devs/Monitors/NTSC.info')


def sizes():
    """the Mac displays' sizes in the order of the driver's monitors (../p96/macmodes.h)"""
    with open(os.path.join(HERE, '../p96/macmodes.h')) as f:
        return [(int(w), int(h)) for w, h in re.findall(r'^\t\{ *(\d+), *(\d+),', f.read(), re.M)]


def mode_id(w, h, key='MC_MODE_KEY'):
    """the display ID of the mode of size w x h (macchipset.h MC_ID)"""
    with open(os.path.join(HERE, 'macchipset.h')) as f: d = dict(re.findall(r'#define (MC_\w+)\s+(0x\w+)', f.read()))
    n = sizes()
    return int(d['MC_MONITOR_NUM'], 16) + 1 + (n.index((w, h)) if (w, h) in n else -1) << 16 | int(d[key], 16)


def install(vol, driver=os.path.join(HERE, '../out/MacChipset'), workbench=None):
    """vol: an open amivol.Volume (or an object with its methods); workbench: None or (width, height, depth); raises
    amivol.VolError, or OSError for a driver that cannot be read"""
    with open(driver, 'rb') as f: files = [(f.read(), NAME)]
    icon = next((i for i in ICONS if vol.exists(i)), None)
    if icon: files.append((vol.read(icon), NAME + '.info'))
    else: print('  Not added: %s.info (no icon %s)' % (NAME, ' or '.join(ICONS)))
    if workbench:
        import importlib.util
        spec = importlib.util.spec_from_file_location('p96_install', os.path.join(HERE, '../p96/install.py'))
        p96 = importlib.util.module_from_spec(spec); spec.loader.exec_module(p96)
        files.append((p96.screenmode_prefs(mode_id(*workbench[:2]), *workbench), 'Prefs/Env-Archive/Sys/screenmode.prefs'))
    for data, dst in files:
        vol.delete(dst)
        vol.write(dst, data)
        print('  %s' % dst)


def main():
    a, driver, wb = sys.argv[1:], os.path.join(HERE, '../out/MacChipset'), None
    if '--workbench' in a:
        i = a.index('--workbench')
        m = re.fullmatch(r'(\d+)x(\d+)', a[i + 1]) if len(a) > i + 1 else None
        if not m: sys.exit(__doc__)
        n = 3 if len(a) > i + 2 and a[i + 2].isdigit() else 2
        wb = (int(m.group(1)), int(m.group(2)), int(a[i + 2]) if n == 3 else 2)
        del a[i:i + n]
    if '--driver' in a:
        i = a.index('--driver')
        if len(a) < i + 2: sys.exit(__doc__)
        driver = a[i + 1]; del a[i:i + 2]
    if len(a) != 1 or a[0].startswith('-'): sys.exit(__doc__)
    try:
        with amivol.Volume(a[0]) as vol:
            install(vol, driver, wb)
    except amivol.VolError as e:
        sys.exit(str(e))
    except FileNotFoundError as e:
        sys.exit('Not found: %s (make macchipset)' % e.filename)


if __name__ == '__main__':
    main()
