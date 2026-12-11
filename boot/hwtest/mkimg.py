#!/usr/bin/env python3
"""mkimg.py in.elf out.img: the hardware test (hwtest/) as stage 2 loads it (stage2.c hwtest_run).
in.elf: linked at 0 with --emit-relocs (hwtest.ld: .text = code, read-only data and data, the entry first;
.bss after it, not in the file). out.img: 32-byte header ('MHWT', version 1, code bytes, bss bytes,
relocation count, entry offset 0, offset of the font ht_font in the code, 0), the code, then the offset of every
32-bit absolute relocation (R_68K_32) in the code; stage 2 adds the load address to each. PC-relative relocations
need nothing; any other type is an error. The font (hwtest/out.c ht_font, 95 x 8 bytes) is zeros in the code;
mkimage.py hwtest_font fills it from the ROM the image is made with."""
import struct, sys

R_68K_32 = 1
PCREL = {4, 5, 6}            # R_68K_PC32, PC16, PC8

e = open(sys.argv[1], 'rb').read()
assert e[:6] == b'\x7fELF\x01\x02', 'not a big-endian ELF32'
shoff, = struct.unpack_from('>I', e, 32)
shentsize, shnum, shstrndx = struct.unpack_from('>HHH', e, 46)
sh = [struct.unpack_from('>10I', e, shoff + i * shentsize) for i in range(shnum)]
stroff = sh[shstrndx][4]
name = lambda s: e[stroff + s[0]:e.index(b'\0', stroff + s[0])].decode()
text = next(i for i, s in enumerate(sh) if name(s) == '.text')
bss = [s for s in sh if name(s) == '.bss']
_, _, _, addr, off, size = sh[text][:6]
assert addr == 0, '.text must be linked at 0'
code = bytearray(e[off:off + size])
code += b'\0' * (-len(code) % 16)
bss_size = 0
if bss:
    assert bss[0][3] == len(code), '.bss must follow .text (at %#x, code ends %#x)' % (bss[0][3], len(code))
    bss_size = bss[0][5]
relocs = []
for s in sh:
    if s[1] == 4 and s[7] == text:          # SHT_RELA for .text
        for o in range(s[4], s[4] + s[5], 12):
            r_off, r_info, r_add = struct.unpack_from('>IIi', e, o)
            t = r_info & 0xff
            if t == R_68K_32: relocs.append(r_off)
            elif t not in PCREL and t != 0: sys.exit('unsupported relocation type %d at %#x' % (t, r_off))
relocs.sort()
# the font's offset: symbol ht_font of the symbol table (SHT_SYMTAB 2; Elf32_Sym: st_name, st_value, st_size,
# st_info, st_other, st_shndx), in .text
symtab = next(s for s in sh if s[1] == 2)
strs = sh[symtab[6]][4]
font = None
for o in range(symtab[4], symtab[4] + symtab[5], 16):
    st_name, st_value, st_size, _, _, st_shndx = struct.unpack_from('>IIIBBH', e, o)
    if e[strs + st_name:e.index(b'\0', strs + st_name)] == b'ht_font': font = (st_value, st_size, st_shndx)
assert font and font[1] == 95 * 8 and font[2] == text, 'ht_font: not 760 bytes in .text (%s)' % (font,)
assert not any(code[font[0]:font[0] + font[1]]), 'ht_font: not zeros'
hdr = struct.pack('>4s7I', b'MHWT', 1, len(code), bss_size, len(relocs), 0, font[0], 0)
open(sys.argv[2], 'wb').write(hdr + bytes(code) + b''.join(struct.pack('>I', r) for r in relocs))
print('%s: %d bytes code, %d bytes bss, %d relocations, font at +%#x' % (sys.argv[2], len(code), bss_size, len(relocs), font[0]))
