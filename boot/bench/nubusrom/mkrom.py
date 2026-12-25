#!/usr/bin/env python3
"""mkrom.py driver.elf out.rom drhw modes: declaration ROM of a test display card for qemu's nubus-macfb.

driver.elf: declrom.S assembled, its .text the driver. drhw: the sRsrcType's hardware id (decimal or 0x...).
modes: 1 (8 bits) or 2 (8 and 32 bits). out.rom: 32 KB, byte lanes 0-3, the format block in its last 20 bytes.

Layout as Apple's declaration ROMs have it (Designing Cards and Drivers for the Macintosh Family, "NuBus Card
Firmware"; names from ROMEqu.a and Video.a): lists of 4-byte entries, an id and a signed 24-bit offset from the
entry itself (or 24 bits of data), closed by $FF000000."""
import struct, sys

SIZE = 0x8000
TESTPATTERN, LANES = 0x5A932BC7, 0x0F
END = struct.pack('>I', 0xFF000000)


class Rom:
    """Blocks laid out one after another; a list comes after what it points to, so its offsets are known."""

    def __init__(self):
        self.b = bytearray()

    def block(self, data):
        self.b += bytes(-len(self.b) % 4)
        at = len(self.b)
        self.b += data
        return at

    def sblock(self, data):              # its long size counts itself
        return self.block(struct.pack('>I', len(data) + 4) + data)

    def list(self, *entries):            # (id, 'at', address) or (id, 'data', value)
        at = self.block(b'')
        for i, (ident, kind, v) in enumerate(entries):
            if kind == 'at':
                v -= at + 4 * i
            self.b += struct.pack('>I', ident << 24 | v & 0xFFFFFF)
        self.b += END
        return at


def text(elf):
    e = open(elf, 'rb').read()
    assert e[:6] == b'\x7fELF\x01\x02', 'not a big-endian ELF32'
    shoff, = struct.unpack_from('>I', e, 32)
    entsize, num, strndx = struct.unpack_from('>HHH', e, 46)
    sh = [struct.unpack_from('>10I', e, shoff + i * entsize) for i in range(num)]
    name = lambda s: e[sh[strndx][4] + s[0]:e.index(b'\0', sh[strndx][4] + s[0])]
    assert not [s for s in sh if s[1] in (4, 9) and s[5]], 'the driver must need no relocation'
    s = next(s for s in sh if name(s) == b'.text')
    return e[s[4]:s[4] + s[5]]


def vpblock(rowbytes, pixeltype, bits, count, size):
    return struct.pack('>IH4hHHIIIHHHHI', 0x1000, rowbytes, 0, 0, 480, 640, 0, 0, 0,
                       72 << 16, 72 << 16, pixeltype, bits, count, size, 0)


def crc(rom, length):
    s = 0
    for i, c in enumerate(rom[-length:]):
        if length - 12 <= i < length - 8:        # the CRC itself counts as 0
            c = 0
        s = ((s << 1 | s >> 31) + c) & 0xFFFFFFFF
    return s


def main(elf, out, drhw, modes):
    r = Rom()
    board = r.list((1, 'at', r.block(struct.pack('>4H', 1, 0, 0, 0))),               # sRsrcType: board
                   (2, 'at', r.block(b'Test display card\0')),                       # sRsrcName
                   (32, 'data', 0x7777))                                             # boardId
    driver = r.list((2, 'at', r.sblock(text(elf))))                                  # sMacOS68020
    entries = [(1, 'at', r.block(struct.pack('>4H', 3, 1, 1, drhw))),                # display, video, Apple's calls
               (2, 'at', r.block(b'Display_Video_Test\0')),
               (4, 'at', driver),                                                    # sRsrcDrvrDir
               (7, 'data', 6),                                                       # sRsrcFlags: open at start, 32-bit base
               (8, 'data', 1),                                                       # sRsrcHWDevId
               (10, 'at', r.block(struct.pack('>I', 0))),                            # minorBaseOS
               (11, 'at', r.block(struct.pack('>I', 0x400000)))]                     # minorLength
    # 8 bits indexed; 32 bits direct, three components of 8
    for i, (vp, devtype) in enumerate([(vpblock(0x400, 0, 8, 1, 8), 0), (vpblock(0x1000, 16, 32, 3, 8), 2)][:modes]):
        entries.append((0x80 + i, 'at', r.list((1, 'at', r.sblock(vp)),              # mVidParams
                                               (3, 'data', 1),                       # mPageCnt
                                               (4, 'data', devtype))))               # mDevType
    video = r.list(*entries)
    directory = r.list((1, 'at', board), (0x80, 'at', video))
    length = len(r.b) + 20
    rom = bytearray(SIZE - length) + r.b
    rom += struct.pack('>IIIBBIBB', directory - (length - 20) & 0xFFFFFF, length, 0, 1, 1, TESTPATTERN, 0, LANES)
    struct.pack_into('>I', rom, SIZE - 12, crc(rom, length))
    open(out, 'wb').write(rom)
    print('%s: %d bytes used of %d, CRC %08X, DrHW %#x, %d mode(s)' % (out, length, SIZE, crc(rom, length), drhw, modes))


if __name__ == '__main__':
    if len(sys.argv) != 5:
        sys.exit(__doc__)
    main(sys.argv[1], sys.argv[2], int(sys.argv[3], 0), int(sys.argv[4]))
