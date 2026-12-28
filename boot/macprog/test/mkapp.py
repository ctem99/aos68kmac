#!/usr/bin/env python3
"""mkapp.py CODE.bin OUT.bin [NAME]: a Mac application (MacBinary) of one code segment, its entry at the start: resources CODE 0, CODE 1, SIZE -1.
Formats: Inside Macintosh: More Macintosh Toolbox, "Resource File Format"; Processes, "The Jump Table"."""
import struct, sys

def fork(res):
    """res: (type, id, attributes, data)"""
    data, refs, types = b'', {}, []
    for t, i, a, d in res:
        refs.setdefault(t, []).append((i, a, len(data))); data += struct.pack('>I', len(d)) + d
    tl = struct.pack('>H', len(refs) - 1); rl = b''; base = 2 + 8 * len(refs)
    for t, l in refs.items():
        tl += t + struct.pack('>HH', len(l) - 1, base + len(rl))
        for i, a, o in l: rl += struct.pack('>hhI', i, -1, a << 24 | o) + b'\0' * 4
    m = b'\0' * 24 + struct.pack('>HH', 28, 28 + len(tl) + len(rl)) + tl + rl
    h = struct.pack('>IIII', 256, 256 + len(data), len(data), len(m))
    return h + b'\0' * 240 + data + m

def application(code):
    jt = struct.pack('>HHHH', 0, 0x3F3C, 1, 0xA9F0)
    c0 = struct.pack('>IIII', 32 + len(jt), 0x400, len(jt), 32) + jt
    size = struct.pack('>HII', 0x5880, 384 << 10, 384 << 10)      # SIZE: takes suspend events, 32-bit clean
    return fork([(b'CODE', 0, 0x20, c0), (b'CODE', 1, 0x20, struct.pack('>HH', 0, 1) + code), (b'SIZE', -1, 0, size)])

def macbinary(name, typ, creator, rsrc):
    h = bytearray(128); h[1] = len(name); h[2:2 + len(name)] = name; h[65:69] = typ; h[69:73] = creator
    struct.pack_into('>II', h, 83, 0, len(rsrc)); h[122] = h[123] = 129
    crc = 0
    for b in h[:124]:
        crc ^= b << 8
        for _ in range(8): crc = (crc << 1 ^ 0x1021 if crc & 0x8000 else crc << 1) & 0xFFFF
    struct.pack_into('>H', h, 124, crc)
    return bytes(h) + rsrc + b'\0' * (-len(rsrc) % 128)

if __name__ == '__main__':
    r = application(open(sys.argv[1], 'rb').read())
    open(sys.argv[2], 'wb').write(macbinary((sys.argv[3] if len(sys.argv) > 3 else 'Hello').encode('mac_roman'), b'APPL', b'????', r))
    open(sys.argv[2] + '.rsrc', 'wb').write(r)
