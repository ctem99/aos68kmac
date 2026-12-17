#!/usr/bin/env python3
"""Kickstart's ROM font topaz 8 (8 x 8 pixels), read from the ROM image.

As a module: glyphs(rom, ext), characters $20-$7E as lists of 8 row bytes, MSB = leftmost pixel (mkimage.py
font_bytes: the message font of stage 2's gate and the hardware test's font, filled in at image time; tests/run.py
reads the status overlay with them; tests/models.py labels its sheet); location(rom, ext), where the glyphs lie in the
image at run time: the TextFont's address, tf_CharData and tf_Modulo, checked that characters $20-$7E are 8 bits wide
at bit offset (c - $20) * 8, so that row r of c is the byte tf_CharData + r * tf_Modulo + c - $20 (mkimage.py
rom_data: the status overlay's font, cart/vecs.c ovl_draw).

usage: fontgen.py ks.rom [--ext ext.rom]            prints the location and the characters as text (a check by eye)
       fontgen.py --where ks.rom [--ext ext.rom]    prints the location only

A ROM whose topaz.font lies in an extension image (AROS: aros-ext.bin, mapped at $E00000 by its README.txt) is read
from the extension image ext (--ext ext.rom).

The TextFont of topaz.font is found in the 512 KB Kickstart image mapped at $F80000: a structure whose
ln_Name (offset 10) points at a string "topaz.font" (any of them: in 40.068 A4000 the first is syscheck's, $F8BAD8,
not graphics.library's) and whose tf_YSize (+20) is 8 and tf_XSize (+24) is 8.
TextFont layout (graphics/text.h of the 3.1 NDK): tf_Message (Message, 20 bytes), tf_YSize +20,
tf_Style +22, tf_Flags +23, tf_XSize +24, tf_Baseline +26, tf_BoldSmear +28, tf_Accessors +30,
tf_LoChar +32, tf_HiChar +33, tf_CharData +34, tf_Modulo +38, tf_CharLoc +40 (per character: bit offset
and bit width, 16 bits each). The output holds the characters $20-$7E, 8 bytes each, MSB = leftmost pixel.
"""
import struct, sys

BASE = 0xF80000
EXT_BASE = 0xE00000


def textfont(rom, base=BASE):
    """offset of topaz 8's TextFont in the image, tf_LoChar, tf_HiChar, tf_CharData, tf_Modulo, tf_CharLoc (addresses)"""
    assert len(rom) == 0x80000, 'Kickstart must be 512K'
    names, i = set(), rom.find(b'topaz.font\0')
    while i >= 0:
        names.add(base + i)
        i = rom.find(b'topaz.font\0', i + 1)
    assert names, 'topaz.font not found'
    for o in range(0, len(rom) - 48, 2):
        if struct.unpack('>I', rom[o + 10:o + 14])[0] in names and struct.unpack('>H', rom[o + 20:o + 22])[0] == 8 \
                and struct.unpack('>H', rom[o + 24:o + 26])[0] == 8:
            return (o, rom[o + 32], rom[o + 33]) + struct.unpack('>IHI', rom[o + 34:o + 44])
    raise AssertionError('TextFont of topaz 8 not found')


def pick(rom, ext=None):
    """the image that holds topaz.font and its base address: the main image, else the extension image"""
    if b'topaz.font\0' in rom or ext is None: return rom, BASE
    return ext, EXT_BASE


def location(rom, ext=None):
    """(TextFont address, tf_CharData, tf_Modulo) of topaz 8 at run time, checked that characters $20-$7E are 8 bits
    wide at bit offset (c - $20) * 8 (the --where output; mkimage.py rom_data puts it in the cartridge)"""
    rom, base = pick(rom, ext)
    tf, lo, hi, data, mod, loc = textfont(rom, base)
    for c in range(0x20, 0x7F):
        off, w = struct.unpack('>HH', rom[loc - base + 4 * (c - lo):loc - base + 4 * (c - lo) + 4])
        assert lo <= 0x20 and (off, w) == ((c - 0x20) * 8, 8), 'topaz 8: character $%02X not at bit %d, 8 wide' % (c, (c - 0x20) * 8)
    return base + tf, data, mod


def glyphs(rom, ext=None):
    """characters $20-$7E: 8 row bytes each, MSB = leftmost pixel"""
    rom, base = pick(rom, ext)
    tf, lo, hi, data, mod, loc = textfont(rom, base)
    data -= base; loc -= base
    out = []
    for c in range(0x20, 0x7F):
        assert lo <= c <= hi
        off, w = struct.unpack('>HH', rom[loc + 4 * (c - lo):loc + 4 * (c - lo) + 4])
        rows = []
        for r in range(8):
            bits = 0
            for x in range(min(w, 8)):
                b = off + x
                if rom[data + r * mod + (b >> 3)] & (0x80 >> (b & 7)):
                    bits |= 0x80 >> x
            rows.append(bits)
        out.append(rows)
    return out


def main():
    ext = None
    where = '--where' in sys.argv
    if where: sys.argv.remove('--where')
    if '--ext' in sys.argv:
        i = sys.argv.index('--ext')
        ext = open(sys.argv[i + 1], 'rb').read()
        del sys.argv[i:i + 2]
    if len(sys.argv) != 2: sys.exit(__doc__)
    rom = open(sys.argv[1], 'rb').read()
    print('topaz 8: TextFont $%08X, tf_CharData $%08X, tf_Modulo %d' % location(rom, ext))
    if where: return
    for c, rows in zip(range(0x20, 0x7F), glyphs(rom, ext)):
        print('$%02X %r' % (c, chr(c)))
        for r in rows: print('    ' + ''.join('#' if r & (0x80 >> x) else '.' for x in range(8)))


if __name__ == '__main__':
    main()
