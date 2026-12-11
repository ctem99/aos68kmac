#!/usr/bin/env python3
"""romfree.py: the compiled parts hold nothing of a ROM. cart.bin is built twice, with the reference Kickstart 40.063
(cart/ks.rom, its sha256 tests/pins.py KS_SHA256) and with the AROS ROM selected (KSROM=rom/aros/aros-rom.bin, its
extension image rom/aros/aros-ext.bin), in out/romfree/ks and out/romfree/aros, and the two files must be byte for
byte the same. What the cartridge takes from the ROM is made at image time (mkimage.py rom_data) and put in its ROM
data area (cart/link.ld ks_data), which cart.bin holds as zeros: checked as well, through the area its header names
(cart.S ks_data_slot, mkimage.py KSD_SLOT). Then each build's ROM data from mkimage.py (--romdata): 40.063 with
sites, the AROS ROM without.

usage: python3 -I tests/romfree.py [-j N]
Exit status 1 on a difference, with the first differing offsets and the cartridge symbols they lie in."""
import argparse, hashlib, os, struct, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
BOOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
sys.path.insert(1, BOOT)
import pins
import mkimage as MK

ROMS = (('ks', 'cart/ks.rom'), ('aros', 'rom/aros/aros-rom.bin'))


def symbol_at(elf, addr):
    """the symbol of cart.elf that addr lies in (nm -n: the last one at or below it)"""
    out = subprocess.run(['m68k-elf-nm', '-n', elf], capture_output=True, text=True, check=True).stdout
    best = None
    for l in out.splitlines():
        f = l.split()
        if len(f) == 3 and int(f[0], 16) <= addr: best = f[2]
    return best


def main():
    ap = argparse.ArgumentParser(description='cart.bin the same with Kickstart 40.063 and with the AROS ROM')
    ap.add_argument('-j', type=int, default=8)
    a = ap.parse_args()
    ks = os.path.join(BOOT, 'cart', 'ks.rom')
    if not os.path.exists(ks): raise SystemExit('romfree: no cart/ks.rom (the reference Kickstart 40.063)')
    if hashlib.sha256(open(ks, 'rb').read()).hexdigest() != pins.KS_SHA256:
        raise SystemExit('romfree: cart/ks.rom is not the reference Kickstart 40.063 (tests/pins.py KS_SHA256)')
    bins, bad = {}, []
    for name, rom in ROMS:
        o = os.path.join('out', 'romfree', name)
        r = subprocess.run(['make', '-s', '-C', BOOT, '-j%d' % a.j, 'O=' + o, 'KSROM=' + rom, o + '/cart.bin', o + '/rom.sel'],
                           capture_output=True, text=True)
        if r.returncode: raise SystemExit('romfree: make with %s failed:\n%s' % (rom, (r.stdout + r.stderr)[-3000:]))
        sel = open(os.path.join(BOOT, o, 'rom.sel')).read().split()
        if sel[0] != rom: raise SystemExit('romfree: %s/rom.sel names %s, not %s' % (o, sel, rom))
        bins[name] = open(os.path.join(BOOT, o, 'cart.bin'), 'rb').read()
    c, x = bins['ks'], bins['aros']
    if c != x:
        diff = [i for i in range(min(len(c), len(x))) if c[i] != x[i]]
        elf = os.path.join(BOOT, 'out', 'romfree', 'ks', 'cart.elf')
        bad.append('cart.bin differs: %d and %d bytes, %d bytes differ; first at %s' % (
            len(c), len(x), len(diff), ', '.join('+$%X (%s)' % (i, symbol_at(elf, MK.CART + i)) for i in diff[:8])))
    s, e = struct.unpack_from('>II', c, MK.KSD_SLOT)
    area = c[s - MK.CART:e - MK.CART]
    if not area or any(area): bad.append('the ROM data area $%X-$%X is not zeros in cart.bin' % (s, e))
    data = {}
    for name, rom in ROMS:
        ext = os.path.join(BOOT, 'rom', 'aros', 'aros-ext.bin') if name == 'aros' else None
        d = MK.rom_data(open(os.path.join(BOOT, rom), 'rb').read() + (open(ext, 'rb').read() if ext else b''))
        data[name] = struct.unpack_from('>IIIIIHH', d)
        if len(d) > e - s: bad.append('%s: ROM data %d bytes, the area %d' % (rom, len(d), e - s))
    if not data['ks'][5] or data['aros'][5] or data['aros'][6]:
        bad.append('sites: 40.063 %d and %d, AROS %d and %d (40.063 has sites, the AROS ROM none)'
                   % (data['ks'][5], data['ks'][6], data['aros'][5], data['aros'][6]))
    print('romfree: cart.bin %s with 40.063 and with the AROS ROM (%d bytes); ROM data area $%X-$%X (%d bytes) zeros %s; '
          'ROM data: 40.063 %d sites, %d Line-A sites, topaz 8 at $%X; AROS ROM %d, %d, topaz 8 at $%X'
          % ('identical' if c == x else 'DIFFERENT', len(c), s, e, e - s, 'yes' if area and not any(area) else 'NO',
             data['ks'][5], data['ks'][6], data['ks'][0], data['aros'][5], data['aros'][6], data['aros'][0]))
    if bad: raise SystemExit('romfree FAILED:\n  ' + '\n  '.join(bad))


if __name__ == '__main__':
    main()
