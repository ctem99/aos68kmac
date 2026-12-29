#!/usr/bin/env python3
"""mkopener.py CODE.bin OUT: the opener's resource fork: CODE 0 with the jump table, CODE 1, SIZE -1 (formats: ../test/mkapp.py).
SIZE's flags (Inside Macintosh: Macintosh Toolbox Essentials, "The Size Resource"): suspend events, events in the background, activated by the
switch itself, Application Died events, 32-bit clean, Apple events."""
import struct, sys, os
sys.dont_write_bytecode = True
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'test'))
from mkapp import fork
code = open(sys.argv[1], 'rb').read()
jt = struct.pack('>HHHH', 0, 0x3F3C, 1, 0xA9F0)
c0 = struct.pack('>IIII', 32 + len(jt), 0x400, len(jt), 32) + jt
r = fork([(b'CODE', 0, 0x20, c0), (b'CODE', 1, 0x20, struct.pack('>HH', 0, 1) + code), (b'SIZE', -1, 0, struct.pack('>HII', 0x59C0, 160 << 10, 160 << 10))])
open(sys.argv[2], 'wb').write(r + b'\0' * (-len(r) % 512))
