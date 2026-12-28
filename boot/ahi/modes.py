#!/usr/bin/env python3
"""modes.py <file>: writes AHI's mode file for macsound.audio (DEVS:AudioModes/MACSOUND): FORM AHIM with the driver's name in
AUDN and one AUDM per mode, a tag list whose strings are offsets into the chunk (devices/ahi.h, the tags AHIDB_#?)."""
import struct, sys

MODE = 0x4D430001       # 'MC': the mode's number in AHI's settings; the driver itself does not read it


def chunk(name, data):
    return name + struct.pack('>I', len(data)) + data + b'\0' * (len(data) & 1)


def mode(ident, name):
    tags = [(0x80000064, ident), (0x80000067, 1), (0x80000068, 1), (0x80000069, 1), (0x8000006A, 0)]     # Volume, Panning, Stereo, HiFi
    tags.append((0x8000806D, 8 * (len(tags) + 1) + 4))                                                   # Name, behind the 4 bytes of TAG_DONE
    data = b''.join(struct.pack('>II', *t) for t in tags) + bytes(4) + name + b'\0'
    return chunk(b'AUDM', data + b'\0' * (len(data) & 1))


form = b'AHIM' + chunk(b'AUDN', b'macsound\0') + mode(MODE, b'Macintosh sound chip:8 bit stereo')
with open(sys.argv[1], 'wb') as f:
    f.write(chunk(b'FORM', form))
