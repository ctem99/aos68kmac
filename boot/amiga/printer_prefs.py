#!/usr/bin/env python3
"""printer_prefs.py <hdf> [--driver NAME] [--unit N] [--parallel]: a serial printer on an AmigaOS 3.1 volume
image: the driver copied from Storage/Printers to Devs/Printers (Workbench 3.1 keeps the drivers
there, ImagewriterII among them), and Prefs/Env-Archive/Sys/printer.prefs, which the Startup-Sequence
copies to ENV: and IPrefs hands to printer.device: IFF FORM PREF with PRHD, PTXT (struct PrinterTxtPrefs:
the driver, serial port, US letter fanfold, 66 lines, pica, 6 lpi, margins 5-75, draft) and PUNT (struct
PrinterUnitPrefs: the serial.device unit, 0 modem port, 1 printer port with the debug console off);
v40 include/prefs/printertxt.h, prefs/prefhdr.h. Written in this process through amitools' Python modules (../amivol.py).
Usage: python3 -I amiga/printer_prefs.py work/test.hdf --driver ImagewriterII --unit 1"""
import argparse, os, struct, sys

sys.path.append(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import amivol

def prefs(driver, serial=True, unit=0):
    def chunk(i, b): return i + struct.pack('>I', len(b)) + b + (b'\0' if len(b) & 1 else b'')
    prhd = struct.pack('>BBI', 0, 0, 0)
    ptxt = bytes(16) + driver.encode().ljust(30, b'\0') + bytes([1 if serial else 0, 0]) + struct.pack('>8H', 0, 0, 66, 0, 0, 5, 75, 0)
    punt = bytes(16) + struct.pack('>iI', unit, 0) + bytes(32)
    body = b'PREF' + chunk(b'PRHD', prhd) + chunk(b'PTXT', ptxt) + chunk(b'PUNT', punt)
    return b'FORM' + struct.pack('>I', len(body)) + body

def install(vol, driver='ImagewriterII', serial=True, unit=0):
    """vol: an open amivol.Volume (or an object with its methods); raises amivol.VolError"""
    src = next((p + driver for p in ('Storage/Printers/', 'Devs/Printers/') if vol.exists(p + driver)), None)
    if not src: raise amivol.VolError('Not found: printer driver %s in Storage/Printers or Devs/Printers' % driver)
    for data, dst in ((vol.read(src), 'Devs/Printers/' + driver), (prefs(driver, serial, unit), 'Prefs/Env-Archive/Sys/printer.prefs')):
        vol.delete(dst)
        vol.write(dst, data)

def main():
    ap = argparse.ArgumentParser(description='Sets up a serial printer driver and its preferences on a volume image.')
    ap.add_argument('hdf'); ap.add_argument('--driver', default='ImagewriterII')
    ap.add_argument('--unit', type=int, default=0); ap.add_argument('--parallel', action='store_true')
    a = ap.parse_args()
    try:
        with amivol.Volume(a.hdf) as vol: install(vol, a.driver, not a.parallel, a.unit)
    except amivol.VolError as e:
        sys.exit(str(e))
    print('%s: printer driver %s, %s port, unit %d' % (a.hdf, a.driver, 'parallel' if a.parallel else 'serial', a.unit))

if __name__ == '__main__':
    main()
