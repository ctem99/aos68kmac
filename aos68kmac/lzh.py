"""lzh.py: an LhA archive read in Python (stdlib only): the entries' paths and data, as the archivers on the Amiga
(LhA) and on other hosts (LHa for UNIX, Lhasa) write them.

Headers (LHa for UNIX header.doc.md, the format's description; the same layout in Lhasa lib/lha_file_header.c):
  level 0  +0 header size H (the bytes after the first two), +1 checksum (the sum of those H bytes), +2 method
           ("-lh5-"), +7 packed size, +11 original size, +15 MS-DOS date, +19 attribute, +20 level 0, +21 name length
           N, +22 name, +22+N CRC-16 of the data; the data follows the H + 2 bytes
  level 1  as level 0 up to the CRC, then +24+N the OS id, +25+N the size of the first extended header; +7 counts the
           extended headers that follow the base header with the data
  level 2  +0 the header's whole size (16 bits), +2 method, +7 packed size, +11 original size, +15 time, +20 level 2,
           +21 CRC-16, +23 OS id, +24 the size of the first extended header
  extended headers: each its size (16 bits, the size field of the next one included), a type byte, the data:
           $01 the file name, $02 the drawer name (parts separated by $FF)
All numbers little-endian. A level 0 or 1 name may carry the Amiga file comment after a NUL; path parts are separated
by "/" or "\\".
Methods: -lh0- (stored), -lhd- (a drawer), -lh4-, -lh5-, -lh6-, -lh7- (LZSS with static Huffman codes: dictionary 4,
8, 32 and 64 KB). Each block: its code count (16 bits), the code lengths of the length table (5-bit count), the
character and length table (9-bit count, its lengths through the first table, runs of zeros as codes 0-2), the
offset table (4-bit count for -lh4- and -lh5-, 5-bit for -lh6- and -lh7-); then the codes: a character below 256,
else a match of code - 253 bytes at the distance the offset code gives (the canonical codes of LHa for UNIX
maketbl.c, shorter codes first, in symbol order within a length). CRC-16: polynomial $A001 (reflected), start 0.

Errors: LzhError with the text "Not read: <what> (<reason>)"."""
import struct

METHODS = {b'-lh4-': (4, 14), b'-lh5-': (4, 14), b'-lh6-': (5, 16), b'-lh7-': (5, 17)}   # offset table: count bits, codes
NC, NT, CBIT, TBIT = 510, 19, 9, 5


class LzhError(Exception):
    pass


def _crc_table():
    t = []
    for i in range(256):
        c = i
        for _ in range(8):
            c = (c >> 1) ^ 0xA001 if c & 1 else c >> 1
        t.append(c)
    return t


CRC = _crc_table()


def crc16(data):
    c = 0
    for b in data:
        c = CRC[(c ^ b) & 0xFF] ^ (c >> 8)
    return c


class _Bits:
    """bits from the most significant end of each byte"""

    def __init__(self, data):
        self.d, self.p, self.buf, self.n = data, 0, 0, 0

    def peek(self, k):
        while self.n < k:
            self.buf = (self.buf << 8) | (self.d[self.p] if self.p < len(self.d) else 0)
            self.p += 1
            self.n += 8
        return (self.buf >> (self.n - k)) & ((1 << k) - 1)

    def skip(self, k):
        self.n -= k
        self.buf &= (1 << self.n) - 1

    def get(self, k):
        if not k: return 0
        v = self.peek(k)
        self.skip(k)
        return v


def _table(lengths, what):
    """(lookup of 2**16 entries: symbol by the next 16 bits, its code length) of canonical codes"""
    look = [0] * 65536
    code = 0
    for ln in range(1, 17):
        for sym, l in enumerate(lengths):
            if l == ln:
                a = code << (16 - ln)
                b = (code + 1) << (16 - ln)
                if b > 65536: raise LzhError('Not read: %s (a Huffman table over its code room)' % what)
                look[a:b] = [sym] * (b - a)
                code += 1
        code <<= 1
    return look, lengths


def _single(sym, nsym):
    lengths = [0] * nsym
    look = [sym] * 65536
    return look, lengths


def _decode(bits, tab):
    look, lengths = tab
    s = look[bits.peek(16)]
    bits.skip(lengths[s])
    return s


def _read_lengths(bits, nsym, nbit, special, what):
    n = bits.get(nbit)
    if n == 0:
        return _single(bits.get(nbit), nsym)
    if n > nsym: raise LzhError('Not read: %s (%d code lengths, at most %d)' % (what, n, nsym))
    lengths = [0] * nsym
    i = 0
    while i < n:
        c = bits.get(3)
        if c == 7:
            while bits.get(1): c += 1
            if c > 16: raise LzhError('Not read: %s (a code length over 16)' % what)
        lengths[i] = c
        i += 1
        if i == special:
            i += bits.get(2)
    return _table(lengths, what)


def _read_c(bits, tt, what):
    n = bits.get(CBIT)
    if n == 0:
        return _single(bits.get(CBIT), NC)
    if n > NC: raise LzhError('Not read: %s (%d character codes, at most %d)' % (what, n, NC))
    lengths = [0] * NC
    i = 0
    while i < n:
        c = _decode(bits, tt)
        if c <= 2:
            k = 1 if c == 0 else bits.get(4) + 3 if c == 1 else bits.get(CBIT) + 20
            i += k
        else:
            lengths[i] = c - 2
            i += 1
    return _table(lengths, what)


def unpack(data, size, method, what):
    """the size bytes packed in data by method (-lh4- to -lh7-)"""
    pbit, np = METHODS[method]
    bits = _Bits(data)
    out = bytearray()
    while len(out) < size:
        count = bits.get(16)
        if not count: raise LzhError('Not read: %s (an empty block)' % what)
        tt = _read_lengths(bits, NT, TBIT, 3, what)
        ct = _read_c(bits, tt, what)
        pt = _read_lengths(bits, np, pbit, -1, what)
        clook, clen = ct
        plook, plen = pt
        for _ in range(count):
            c = clook[bits.peek(16)]
            bits.skip(clen[c])
            if c < 256:
                out.append(c)
                continue
            n = c - 253
            p = plook[bits.peek(16)]
            bits.skip(plen[p])
            if p > 1: p = (1 << (p - 1)) + bits.get(p - 1)
            dist = p + 1
            if dist > len(out): raise LzhError('Not read: %s (a match before the start of the file)' % what)
            st = len(out) - dist
            if dist >= n:
                out += out[st:st + n]
            else:
                for k in range(n):
                    out.append(out[st + k])
        if bits.p > len(data) + 2: raise LzhError('Not read: %s (the packed data ends early)' % what)
    if len(out) < size: raise LzhError('Not read: %s (%d of %d bytes)' % (what, len(out), size))
    return bytes(out[:size])


def _path(parts):
    out = []
    for p in parts:
        for q in p.replace(b'\\', b'/').replace(b'\xff', b'/').split(b'/'):
            if q and q != b'.': out.append(q.decode('latin-1'))
    return '/'.join(out)


def entries(data, name='archive'):
    """[(path, method, packed bytes, original size, CRC-16)] of the archive's data; name for the messages"""
    try: return _entries(data, name)
    except (IndexError, struct.error): raise LzhError('Not read: %s (a header cut off or damaged)' % name)


def _entries(data, name):
    out = []
    p = 0
    while p < len(data) and data[p] != 0:
        if p + 22 > len(data): raise LzhError('Not read: %s (a header cut off at byte %d)' % (name, p))
        level = data[p + 20]
        method = bytes(data[p + 2:p + 7])
        if not (method[:3] == b'-lh' and method[4:5] == b'-' or method[:3] == b'-lz'):
            raise LzhError('Not read: %s (no LhA header at byte %d)' % (name, p))
        packed, size = struct.unpack_from('<II', data, p + 7)
        dirname, fname = b'', b''
        crc = None
        if level in (0, 1):
            h = data[p]
            if (sum(data[p + 2:p + 2 + h]) & 0xFF) != data[p + 1]:
                raise LzhError('Not read: %s (header checksum wrong at byte %d)' % (name, p))
            nl = data[p + 21]
            fname = bytes(data[p + 22:p + 22 + nl]).split(b'\0')[0]
            crc = struct.unpack_from('<H', data, p + 22 + nl)[0]
            q = p + 2 + h
            if level == 1:
                nxt = struct.unpack_from('<H', data, q - 2)[0]
                ext = 0
                while nxt:
                    t, body = data[q], bytes(data[q + 1:q + nxt - 2])
                    if t == 1: fname = body
                    elif t == 2: dirname = body
                    ext += nxt
                    q += nxt
                    nxt = struct.unpack_from('<H', data, q - 2)[0]
                packed -= ext
            start = q
        elif level == 2:
            total = struct.unpack_from('<H', data, p)[0]
            crc = struct.unpack_from('<H', data, p + 21)[0]
            q = p + 24
            nxt = struct.unpack_from('<H', data, q)[0]
            q += 2
            while nxt:
                t, body = data[q], bytes(data[q + 1:q + nxt - 2])
                if t == 1: fname = body
                elif t == 2: dirname = body
                q += nxt
                nxt = struct.unpack_from('<H', data, q - 2)[0]
            start = p + total
        else:
            raise LzhError('Not read: %s (header level %d at byte %d; levels 0, 1 and 2 are read)' % (name, level, p))
        if packed < 0 or start <= p: raise LzhError('Not read: %s (header damaged at byte %d)' % (name, p))
        if start + packed > len(data): raise LzhError('Not read: %s (an entry cut off at byte %d)' % (name, p))
        out.append((_path([dirname, fname]), method, bytes(data[start:start + packed]), size, crc))
        p = start + packed
    return out


def files(data, name='archive'):
    """{path: data} of the archive's files (drawers left out); every file unpacked and its CRC-16 checked"""
    got = {}
    for path, method, packed, size, crc in entries(data, name):
        what = '%s in %s' % (path, name)
        if method == b'-lhd-':
            continue
        if method == b'-lh0-' or method == b'-lz4-':
            body = packed[:size]
            if len(body) < size: raise LzhError('Not read: %s (%d of %d bytes)' % (what, len(body), size))
        elif method in METHODS:
            body = unpack(packed, size, method, what)
        else:
            raise LzhError('Not read: %s (method %s; -lh0-, -lh4- to -lh7- are read)' % (what, method.decode('latin-1')))
        if crc is not None and crc16(body) != crc:
            raise LzhError('Not read: %s (CRC-16 wrong)' % what)
        got[path] = body
    return got
