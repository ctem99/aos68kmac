#!/usr/bin/env python3
"""m68kdis.py: a 68040 disassembler in Python that prints what GNU objdump 2.47 prints for "-b binary -m m68k:68040 -D"
(MIT syntax: "movel #14675968,%a5@(-20)", "lea 0xdff000,%a0", ".short 0x4afb"), so that tests/kssites.py needs nothing but
itself. A port of binutils 2.47 opcodes/m68k-dis.c (print_insn_m68k, m68k_scan_mask, match_insn_m68k, print_insn_arg,
print_indexed, fetch_arg, m68k_valid_ea) with its opcode table (opcodes/m68k-opc.c m68k_opcodes[], the entries whose
arch has m68040|m68881|m68851: bfd/cpu-m68k.c m68k_arch_features[bfd_mach_m68040]), and of the parts of
binutils/objdump.c disassemble_bytes that decide what a line holds: runs of zero bytes skipped (DEFAULT_SKIP_ZEROES 8,
DEFAULT_SKIP_ZEROES_AT_END 3), addresses printed "0x" + hex (objdump_print_addr without symbols, 32-bit vma), and with
-D no stop for reading inside the image (buffer_read_memory: stop_vma 0), a read past its end a memory error
(dis-buf.c perror_memory: "Address 0x... is out of bounds.").

The table below leaves out the entries m68k_scan_mask never prints with (a 'D' or 't' place: the divul/divsl and
FPU variants with one register in two places); the others are in m68k-opc.c's order, which decides between entries
that match the same words. Proved against m68k-elf-objdump 2.47 by tests/kssites.py --check.

decode(image, base, addr): (length, text) of the instruction at addr (image[0] at base), or (-1, text) on a memory
error (objdump stops there); text as objdump prints it after the raw words.
sweep(image, base, start, stop): the lines objdump -D --start-address --stop-address prints, as
(addr, length, mnemonic, operands); the length is the instruction's, not cut to --insn-width."""
import math, re

REG = ['%d0', '%d1', '%d2', '%d3', '%d4', '%d5', '%d6', '%d7', '%a0', '%a1', '%a2', '%a3', '%a4', '%a5', '%fp', '%sp', '%ps', '%pc']
REG_HALF = REG[:14] + ['%a6', '%a7', '%ps', '%pc']
FPCR = ['', '%fpiar', '%fpsr', '%fpiar/%fpsr', '%fpcr', '%fpiar/%fpcr', '%fpsr/%fpcr', '%fpiar/%fpsr/%fpcr']
CTRL = [('%sfc', 0x000), ('%dfc', 0x001), ('%cacr', 0x002), ('%tc', 0x003), ('%itt0', 0x004), ('%itt1', 0x005),
        ('%dtt0', 0x006), ('%dtt1', 0x007), ('%buscr', 0x008), ('%rgpiobar', 0x009), ('%acr4', 0x00c), ('%acr5', 0x00d),
        ('%acr6', 0x00e), ('%acr7', 0x00f), ('%usp', 0x800), ('%vbr', 0x801), ('%caar', 0x802), ('%msp', 0x803),
        ('%isp', 0x804), ('%pc', 0x80f), ('%rambar0', 0xc04), ('%rambar1', 0xc05), ('%mbar0', 0xc0e), ('%mbar1', 0xc0f),
        ('%mmusr', 0x805), ('%urp', 0x806), ('%srp', 0x807), ('%pcr', 0x808), ('%cac', 0xffe), ('%mbo', 0xfff)]
MMUREG = {2: '%tt0', 3: '%tt1', 0x10: '%tc', 0x11: '%drp', 0x12: '%srp', 0x13: '%crp', 0x14: '%cal', 0x15: '%val',
          0x16: '%scc', 0x17: '%ac', 0x18: '%psr', 0x19: '%pcsr'}
MAXLEN = 22
INVALID, OP_TABLE, MEMERR = -1, -2, -3


def _ea_mask(*n):
    return sum(b << i for i, b in enumerate(n))


EA = {'*': _ea_mask(1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1), '~': _ea_mask(0, 0, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0),
      '%': _ea_mask(1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0), ';': _ea_mask(1, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1),
      '@': _ea_mask(1, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0), '!': _ea_mask(0, 0, 1, 0, 0, 1, 1, 1, 1, 1, 1, 0),
      '&': _ea_mask(0, 0, 1, 0, 0, 1, 1, 1, 1, 0, 0, 0), '$': _ea_mask(1, 0, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0),
      '?': _ea_mask(1, 0, 1, 0, 0, 1, 1, 1, 1, 0, 0, 0), '/': _ea_mask(1, 0, 1, 0, 0, 1, 1, 1, 1, 1, 1, 0),
      '|': _ea_mask(0, 0, 1, 0, 0, 1, 1, 1, 1, 1, 1, 0), '>': _ea_mask(0, 0, 1, 0, 1, 1, 1, 1, 1, 0, 0, 0),
      '<': _ea_mask(0, 0, 1, 1, 0, 1, 1, 1, 1, 1, 1, 0), 'm': _ea_mask(1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0),
      'n': _ea_mask(0, 0, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0), 'o': _ea_mask(0, 0, 0, 0, 0, 0, 1, 1, 1, 0, 1, 1),
      'p': _ea_mask(1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0), 'q': _ea_mask(1, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0),
      'v': _ea_mask(1, 0, 1, 1, 1, 1, 0, 1, 1, 0, 0, 0), 'b': _ea_mask(1, 0, 1, 1, 1, 1, 0, 0, 0, 1, 0, 0),
      'w': _ea_mask(0, 0, 1, 1, 1, 1, 0, 0, 0, 1, 0, 0), 'y': _ea_mask(0, 0, 1, 0, 0, 1, 0, 0, 0, 0, 0, 0),
      'z': _ea_mask(0, 0, 1, 0, 0, 1, 0, 0, 0, 1, 0, 0), '4': _ea_mask(0, 0, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0)}


def _s8(v): return v - 0x100 if v & 0x80 else v
def _s16(v): return v - 0x10000 if v & 0x8000 else v
def _s32(v): return v - 0x100000000 if v & 0x80000000 else v
def _addr(v): return '0x%x' % (v & 0xFFFFFFFF)          # objdump_print_addr: a 32-bit vma, leading zeros left out
def _vma(v): return '%x' % (v & 0xFFFFFFFFFFFFFFFF)     # print_base and the outer displacement: PRIx64 of a bfd_vma


def _float(b, exp_len, bias, man_len, intbit):
    """libiberty floatformat_to_double for the big-endian formats (single, double, m68881 extended)"""
    total = len(b) * 8
    bits = int.from_bytes(b, 'big')
    field = lambda start, n: (bits >> (total - start - n)) & ((1 << n) - 1)
    man_start = total - man_len if total != 96 else 32
    exponent = field(1, exp_len)
    if exponent == (1 << exp_len) - 1:
        d = float('nan') if field(man_start, man_len) else float('inf')
        return -d if field(0, 1) else d
    left, off, d = man_len, man_start, 0.0
    if exponent == 0:
        exponent = 1 - bias
    else:
        exponent -= bias
        if not intbit: d = math.ldexp(1.0, exponent)
        else: exponent += 1
    while left > 0:
        n = min(left, 32)
        try: d += math.ldexp(float(field(off, n)), exponent - n)
        except OverflowError: d = float('inf')
        exponent -= n
        off += n
        left -= n
    return -d if field(0, 1) else d


def _g(v):
    """C printf %g"""
    if math.isnan(v): return 'nan'
    if math.isinf(v): return '-inf' if v < 0 else 'inf'
    return '%g' % v


class _Insn:
    """the instruction being decoded: buffer, the bytes fetched so far (struct private max_fetched), the text"""

    def __init__(self, image, base, addr):
        off = addr - base
        self.avail = max(0, min(MAXLEN, len(image) - off))
        self.buf = bytearray(image[off:off + self.avail]) + bytearray(MAXLEN - self.avail)
        self.addr, self.fetched, self.text = addr, 0, []

    def fetch(self, n):
        """FETCH_DATA: bytes [0, n) of the instruction readable; a memory error prints its message"""
        if n <= self.fetched: return True
        if n > self.avail:
            self.text.append('Address 0x%x is out of bounds.\n' % (self.addr + self.fetched))
            return False
        self.fetched = n
        return True


def _fetch_arg(ins, code, bits):
    b = ins.buf
    if code in 'kC123j789E':
        if not ins.fetch(3): return -1
    elif code in '456':
        if not ins.fetch(5): return -1
    if code == '/': v = b[3] >> 5
    elif code == 'G': v = ((b[3] >> 3) & 2) | ((~b[1] >> 7) & 1)
    elif code == 'H': v = ((b[3] >> 3) & 2) | ((b[1] >> 7) & 1)
    elif code == ']': v = b[0] >> 2
    elif code == 'I': v = b[2] >> 1
    elif code == 'F': v = b[0] >> 1
    elif code in 'fs': v = b[1]
    elif code == 'd': v = ((b[0] << 8) + b[1]) >> 9
    elif code == 'x': v = ((b[0] << 8) + b[1]) >> 6
    elif code == 'k': v = b[3] >> 4
    elif code == 'C': v = b[3]
    elif code == '1': v = ((b[2] << 8) + b[3]) >> 12
    elif code == '2': v = ((b[2] << 8) + b[3]) >> 6
    elif code in '3j': v = (b[2] << 8) + b[3]
    elif code == '4': v = ((b[4] << 8) + b[5]) >> 12
    elif code == '5': v = ((b[4] << 8) + b[5]) >> 6
    elif code == '6': v = (b[4] << 8) + b[5]
    elif code == '7': v = ((b[2] << 8) + b[3]) >> 7
    elif code == '8': v = ((b[2] << 8) + b[3]) >> 10
    elif code == '9': v = ((b[2] << 8) + b[3]) >> 5
    elif code == 'e': v = b[1] >> 6
    elif code == 'E': v = b[2] >> 1
    elif code == 'm': v = (8 if b[1] & 0x40 else 0) | ((b[0] >> 1) & 7) | (0x10 if b[3] & 0x80 else 0)
    elif code == 'n': v = (8 if b[1] & 0x40 else 0) | ((b[0] >> 1) & 7)
    elif code == 'o': v = (b[2] >> 4) | (0x10 if b[3] & 0x80 else 0)
    elif code == 'M': v = (b[1] & 0xf) | (0x10 if b[3] & 0x40 else 0)
    elif code == 'N': v = (b[3] & 0xf) | (0x10 if b[3] & 0x40 else 0)
    elif code == 'h': v = b[2] >> 2
    else: raise ValueError('fetch_arg %r' % code)
    return v & ((1 << bits) - 1)


class _Mem(Exception):
    pass


def _next(ins, p, n):
    """NEXTBYTE/NEXTWORD/NEXTLONG/NEXTULONG: (p + n, the value unsigned)"""
    p += n
    if not ins.fetch(p): raise _Mem
    return p, int.from_bytes(ins.buf[p - n:p], 'big')


def _index_reg(ext):
    s = '%s:%s' % (REG[(ext >> 12) & 0xf], 'l' if ext & 0x800 else 'w')
    return s + (':%d' % (1 << ((ext >> 9) & 3)) if (ext >> 9) & 3 else '')


def _base(regno, disp):
    if regno == -1: return '%pc@(' + _addr(disp)
    return {-3: '%zpc', -2: ''}.get(regno, REG[regno] if regno >= 0 else '') + '@(' + _vma(disp)


def _indexed(ins, basereg, p, addr, out):
    p, word = _next(ins, p, 2)
    if not word & 0x100:
        disp = _s8(word & 0xff)
        if basereg == -1: disp += addr
        out.append(_base(basereg, disp) + ',' + _index_reg(word) + ')')
        return p
    if word & 0o200: basereg = -3 if basereg == -1 else -2
    show = not word & 0o100
    disp = 0
    if (word >> 4) & 3 == 2: p, disp = _next(ins, p, 2); disp = _s16(disp)
    elif (word >> 4) & 3 == 3: p, disp = _next(ins, p, 4); disp = _s32(disp)
    if basereg == -1: disp += addr
    if not word & 7:
        out.append(_base(basereg, disp) + (',' + _index_reg(word) if show else '') + ')')
        return p
    outer = 0
    if word & 3 == 2: p, outer = _next(ins, p, 2); outer = _s16(outer)
    elif word & 3 == 3: p, outer = _next(ins, p, 4); outer = _s32(outer)
    s = _base(basereg, disp)
    if not word & 4 and show:
        s += ',' + _index_reg(word)
        show = False
    out.append(s + ')@(' + _vma(outer) + (',' + _index_reg(word) if show else '') + ')')
    return p


def _regs(val, n, names):
    s, r = [], 0
    while r < n:
        if val & (1 << r):
            first = r
            while val & (1 << (r + 1)): r += 1
            s.append(names(first) + ('-' + names(r) if r > first else ''))
        r += 1
    return '/'.join(s)


def _arg(ins, d, p0, addr, out):
    """print_insn_arg: the bytes the operand takes after p0, or INVALID, OP_TABLE, MEMERR; its text added to out"""
    k, place, b, p = d[0], d[1], ins.buf, p0

    def fa(bits, code=None):
        v = _fetch_arg(ins, place if code is None else code, bits)
        if v < 0: raise _Mem
        return v
    try:
        if k == 'c': out.append(('nc', 'dc', 'ic', 'bc')[fa(2)])
        elif k == 'a': out.append(REG[fa(3) + 8] + '@')
        elif k == '_':
            p, v = _next(ins, p, 4)
            out.append(_addr(v))
        elif k == 'C': out.append('%ccr')
        elif k == 'S': out.append('%sr')
        elif k == 'U': out.append('%usp')
        elif k == 'E': out.append('%acc')
        elif k == 'G': out.append('%macsr')
        elif k == 'H': out.append('%mask')
        elif k == 'J':
            v = fa(12)
            for name, value in reversed(CTRL):
                if value == v: out.append(name); break
            else: out.append('0x%x' % v)
        elif k == 'Q':
            v = fa(3)
            out.append('#%d' % (8 if v == 0 and place != 's' else v))
        elif k == 'x':
            v = fa(3)
            out.append('#%d' % (v or -1))
        elif k == 'j': out.append('#%d' % (fa(3) + 1))
        elif k == 'K': out.append('#%d' % fa(9))
        elif k == 'M':
            if place == 'h': out.append(('<<', '>>')[fa(1)])
            else: out.append('#%d' % _s8(fa(8)))
        elif k == 'T': out.append('#%d' % fa(4))
        elif k == 'D': out.append(REG[fa(3)])
        elif k == 'A': out.append(REG[fa(3) + 8])
        elif k == 'R': out.append(REG[fa(4)])
        elif k == 'r':
            r = fa(4)
            out.append(REG[r] + '@' if r > 7 else '@(' + REG[r] + ')')
        elif k == 'F': out.append('%%fp%d' % fa(3))
        elif k == 'O':
            v = fa(6)
            out.append(REG[v & 7] if v & 0x20 else '%d' % v)
        elif k == '+': out.append(REG[fa(3) + 8] + '@+')
        elif k == '-': out.append(REG[fa(3) + 8] + '@-')
        elif k == 'k':
            if place == 'k': out.append('{' + REG[fa(3)] + '}')
            elif place == 'C':
                v = fa(7)
                out.append('{#%d}' % (v - 128 if v > 63 else v))
            else: return INVALID
        elif k in '#^':
            p1 = 2 if k == '#' else 4
            if place == 's': v = fa(4)
            elif place == 'C': v = fa(7)
            elif place == '8': v = fa(3)
            elif place == '3': v = fa(8)
            elif place == 'b': v = _s8(_next(ins, p1, 2)[1] & 0xff)
            elif place in 'wW': v = _s16(_next(ins, p1, 2)[1])
            elif place == 'l': v = _s32(_next(ins, p1, 4)[1])
            else: return OP_TABLE
            out.append('#%d' % v)
        elif k == 'B':
            if place == 'b': p, v = _next(ins, p, 2); disp = _s8(v & 0xff)
            elif place == 'B': disp = _s8(b[1])
            elif place in 'wW': p, v = _next(ins, p, 2); disp = _s16(v)
            elif place in 'lLC': p, v = _next(ins, p, 4); disp = _s32(v)
            elif place == 'g':
                disp = _s8(_next(ins, 0, 2)[1] & 0xff)
                if disp == 0: p, v = _next(ins, p, 2); disp = _s16(v)
                elif disp == -1: p, v = _next(ins, p, 4); disp = _s32(v)
            elif place == 'c':
                if b[1] & 0x40: p, v = _next(ins, p, 4); disp = _s32(v)
                else: p, v = _next(ins, p, 2); disp = _s16(v)
            else: return OP_TABLE
            out.append(_addr(addr + disp))
        elif k == 'd':
            p, v = _next(ins, p, 2)
            out.append('%s@(%d)' % (REG[fa(3) + 8], _s16(v)))
        elif k == 's': out.append(FPCR[fa(3)])
        elif k == 'e': out.append('%%acc%d' % fa(2))
        elif k == 'g': out.append('%%accext%s' % ('01' if fa(1) == 0 else '23'))
        elif k == 'i':
            v = fa(2)
            if v == 1: out.append('<<')
            elif v == 3: out.append('>>')
            else: return INVALID
        elif k == 'I':
            v = fa(3, 'd')
            if v != 1: out.append('(cpid=%d) ' % v)
        elif k in EA:
            if place == 'd':
                v = fa(6, 'x')
                v = ((v & 7) << 3) + ((v >> 3) & 7)
            else: v = fa(6, 's')
            mode = (v >> 3) & 7
            if not EA[k] & (1 << (mode + (v & 7) if mode == 7 else mode)): return INVALID
            regno = (v & 7) + 8
            if mode == 0: out.append(REG[v])
            elif mode == 1: out.append(REG[regno])
            elif mode == 2: out.append(REG[regno] + '@')
            elif mode == 3: out.append(REG[regno] + '@+')
            elif mode == 4: out.append(REG[regno] + '@-')
            elif mode == 5:
                p, w = _next(ins, p, 2)
                out.append('%s@(%d)' % (REG[regno], _s16(w)))
            elif mode == 6: p = _indexed(ins, regno, p, addr, out)
            else:
                r = v & 7
                if r == 0:
                    p, w = _next(ins, p, 2)
                    out.append(_addr(_s16(w)))
                elif r == 1:
                    p, w = _next(ins, p, 4)
                    out.append(_addr(w))
                elif r == 2:
                    p, w = _next(ins, p, 2)
                    out.append('%pc@(' + _addr(addr + _s16(w)) + ')')
                elif r == 3: p = _indexed(ins, -1, p, addr, out)
                elif r == 4:
                    if place == 'b': p, w = _next(ins, p, 2); out.append('#%d' % _s8(w & 0xff))
                    elif place == 'w': p, w = _next(ins, p, 2); out.append('#%d' % _s16(w))
                    elif place == 'l': p, w = _next(ins, p, 4); out.append('#%d' % _s32(w))
                    elif place == 'f':
                        p += 4
                        if not ins.fetch(p): raise _Mem
                        out.append('#0e' + _g(_float(bytes(b[p - 4:p]), 8, 127, 23, False)))
                    elif place == 'F':
                        p += 8
                        if not ins.fetch(p): raise _Mem
                        out.append('#0e' + _g(_float(bytes(b[p - 8:p]), 11, 1023, 52, False)))
                    elif place == 'x':
                        p += 12
                        if not ins.fetch(p): raise _Mem
                        out.append('#0e' + _g(_float(bytes(b[p - 12:p]), 15, 0x3fff, 64, True)))
                    elif place == 'p':
                        p += 12
                        if not ins.fetch(p): raise _Mem
                        out.append('#0e0')
                    else: return INVALID
                else: return INVALID
            if place == '/' and fa(1): out.append(out.pop() + '&')
        elif k in 'Ll':
            if place == 'w':
                p1, v = _next(ins, 2, 2)
                p = max(p1, p)
                if v == 0: out.append('#0')
                else:
                    if k == 'l': v = sum(1 << r for r in range(16) if v & (0x8000 >> r))
                    out.append(_regs(v & 0xffff, 16, lambda r: REG[r]))
            elif place == '3':
                v = fa(8)
                if v == 0: out.append('#0')
                else:
                    if k == 'l': v = sum(1 << r for r in range(8) if v & (0x80 >> r))
                    out.append(_regs(v & 0xff, 8, lambda r: '%%fp%d' % r))
            elif place == '8': out.append(FPCR[fa(3)])
            else: return OP_TABLE
        elif k in 'XYZW0123':
            if k == 'X': place = '8'
            v = fa(5)
            if v in MMUREG: out.append(MMUREG[v])
            elif v in (0x1c, 0x1d): out.append('%%%s%d' % ('bad' if v == 0x1c else 'bac', (b[3] >> 2) & 7))
            else: out.append('<mmu register %d>' % v)
        elif k == 'f':
            fc = fa(5)
            out.append('%dfc' if fc == 1 else '%sfc' if fc == 0 else '<function code %d>' % fc)
        elif k == 'V': out.append('%val')
        elif k == 't': out.append('%d' % fa(3))
        elif k == 'u':
            r = fa(5)
            out.append(REG_HALF[r & 0xf] + ('u' if r & 0x10 else 'l'))
        else: return OP_TABLE
    except _Mem:
        return MEMERR
    return p - p0


def _match(ins, memaddr, opc):
    """match_insn_m68k: the instruction's length, 0 if the operands do not fit, -1 on a memory error"""
    name, opcode, match, args = opc
    p = 2
    for i in range(0, len(args), 2):
        k, pl = args[i], args[i + 1]
        if k == '#':
            if pl == 'l' and p < 6: p = 6
            elif p < 4 and pl not in 'C8': p = 4
        if k in 'Ll' and pl == 'w' and p < 4: p = 4
        if pl in '123789i' and p < 4: p = 4
        elif pl in '456' and p < 6: p = 6
    if p < 4 and match & 0xFFFF: p = 4                   # pflusha
    if p < 6 and match & 0xffff == 0xffff and args[:2] == '#w':       # lpstop
        p = 6
        if not ins.fetch(p): return -1
        ins.buf[2], ins.buf[3] = ins.buf[4], ins.buf[5]
    if not ins.fetch(p): return -1
    save = p
    for i in range(0, len(args), 2):                     # the first scan: errors only
        eaten = _arg(ins, args[i:i + 2], p, memaddr + p, [])
        if eaten >= 0: p += eaten
        elif eaten in (INVALID, MEMERR): return -1 if eaten == MEMERR else 0
        else:
            ins.text.append('<internal error in opcode table: %s %s>\n' % (name, args))
            return 2
    p, out = save, [name]
    if args: out.append(' ')
    for i in range(0, len(args), 2):
        parts = []
        p += _arg(ins, args[i:i + 2], p, memaddr + p, parts)
        out += parts
        if i + 2 < len(args) and args[i] != 'I' and args[i + 2] != 'k': out.append(',')
    ins.text.append(''.join(out))
    return p


def decode(image, base, addr):
    """print_insn_m68k for -m m68k:68040: (length, text); length -1 on a memory error"""
    ins = _Insn(image, base, addr)
    if not ins.fetch(2): return -1, ''.join(ins.text)
    b = ins.buf
    val = 0
    for opc in _BUCKETS[b[0] >> 4]:
        name, opcode, match, args = opc
        if (b[0] & (match >> 24)) != (opcode >> 24) & 0xff or (b[1] & (match >> 16) & 0xff) != (opcode >> 16) & 0xff:
            continue
        if match & 0xffff and not (ins.fetch(4) and (b[2] & (match >> 8) & 0xff) == (opcode >> 8) & 0xff
                                   and (b[3] & match & 0xff) == opcode & 0xff):
            continue
        skip = False
        for i in range(0, len(args), 2):
            if args[i] == 's' and args[i + 1] == '8':
                v = _fetch_arg(ins, '8', 3)
                if v < 0: return 2, ''.join(ins.text) + '.short 0x%04x' % ((b[0] << 8) + b[1])
                if v & (v - 1): skip = True; break
        if skip: continue
        if any(args[i] == 'I' and _fetch_arg(ins, 'd', 3) != 1 for i in range(0, len(args), 2)): continue
        val = _match(ins, addr, opc)
        if val: break
    if val == 0:
        ins.text.append('.short 0x%04x' % ((b[0] << 8) + b[1]))
        return 2, ''.join(ins.text)
    return val, ''.join(ins.text)


_LINE = re.compile(r'(\S+)\s*(.*)$')


def sweep(image, base, start, stop):
    """objdump.c disassemble_bytes with -D (no stop for reading inside the image), --disassemble-zeroes off: the
    lines (addr, length, mnemonic, operands); runs of zeros left out as objdump leaves them out ("...")"""
    out, x, end = [], start, base + len(image)
    stop = min(stop, end)
    while x < stop:
        z = 0
        while z < stop - x and image[x - base + z] == 0: z += 1
        if z >= 8 or (z == stop - x and z < 3):
            x += z if z == stop - x else z & ~3
            continue
        n, text = decode(image, base, x)
        if n < 1: break
        out.append((x, n) + fields(text))
        x += n
    return out


def fields(text):
    """(mnemonic, operands) as tests/kssites.py reads them from objdump's line: its first line, split at the first blank"""
    m = _LINE.match(text.split('\n')[0])
    return m.group(1), m.group(2).strip()


def _table():
    buckets = [[] for _ in range(16)]
    for line in _TABLE.strip().split('\n'):
        f = line.split(' ')
        opcode, match = (int(v, 16) << (16 if len(v) == 4 else 0) for v in f[1:3])
        buckets[opcode >> 28].append((f[0], opcode, match, f[3] if len(f) > 3 else ''))
    return buckets


# binutils 2.47 opcodes/m68k-opc.c m68k_opcodes[]: name, opcode, match (four hex digits: the low word zero), args
_TABLE = '''
abcd c100 f1f8 DsDd
abcd c108 f1f8 -s-d
addaw d0c0 f1c0 *wAd
addal d1c0 f1c0 *lAd
addib 0600 ffc0 #b$s
addiw 0640 ffc0 #w$s
addil 0680 ffc0 #l$s
addqb 5000 f1c0 Qd$b
addqw 5040 f1c0 Qd%w
addql 5080 f1c0 Qd%l
addb 5000 f1c0 Qd$b
addb 0600 ffc0 #b$s
addb d000 f1c0 ;bDd
addb d100 f1c0 Dd~b
addw 5040 f1c0 Qd%w
addw d0c0 f1c0 *wAd
addw 0640 ffc0 #w$s
addw d040 f1c0 *wDd
addw d140 f1c0 Dd~w
addl 5080 f1c0 Qd%l
addl 0680 ffc0 #l$s
addl d1c0 f1c0 *lAd
addl d080 f1c0 *lDd
addl d180 f1c0 Dd~l
addxb d100 f1f8 DsDd
addxb d108 f1f8 -s-d
addxw d140 f1f8 DsDd
addxw d148 f1f8 -s-d
addxl d180 f1f8 DsDd
addxl d188 f1f8 -s-d
andib 0200 ffc0 #b$s
andib 023c ffff #bCs
andiw 0240 ffc0 #w$s
andiw 027c ffff #wSs
andil 0280 ffc0 #l$s
andi 0240 ffc0 #w$s
andi 023c ffff #bCs
andi 027c ffff #wSs
andb 0200 ffc0 #b$s
andb 023c ffff #bCs
andb c000 f1c0 ;bDd
andb c100 f1c0 Dd~b
andw 0240 ffc0 #w$s
andw 027c ffff #wSs
andw c040 f1c0 ;wDd
andw c140 f1c0 Dd~w
andl 0280 ffc0 #l$s
andl c080 f1c0 ;lDd
andl c180 f1c0 Dd~l
and 0240 ffc0 #w$w
and 023c ffff #bCs
and 027c ffff #wSs
and c040 f1c0 ;wDd
and c140 f1c0 Dd~w
aslb e100 f1f8 QdDs
aslb e120 f1f8 DdDs
aslw e140 f1f8 QdDs
aslw e160 f1f8 DdDs
aslw e1c0 ffc0 ~s
asll e180 f1f8 QdDs
asll e1a0 f1f8 DdDs
asrb e000 f1f8 QdDs
asrb e020 f1f8 DdDs
asrw e040 f1f8 QdDs
asrw e060 f1f8 DdDs
asrw e0c0 ffc0 ~s
asrl e080 f1f8 QdDs
asrl e0a0 f1f8 DdDs
bhiw 6200 ffff BW
blsw 6300 ffff BW
bccw 6400 ffff BW
bcsw 6500 ffff BW
bnew 6600 ffff BW
beqw 6700 ffff BW
bvcw 6800 ffff BW
bvsw 6900 ffff BW
bplw 6a00 ffff BW
bmiw 6b00 ffff BW
bgew 6c00 ffff BW
bltw 6d00 ffff BW
bgtw 6e00 ffff BW
blew 6f00 ffff BW
bhil 62ff ffff BL
blsl 63ff ffff BL
bccl 64ff ffff BL
bcsl 65ff ffff BL
bnel 66ff ffff BL
beql 67ff ffff BL
bvcl 68ff ffff BL
bvsl 69ff ffff BL
bpll 6aff ffff BL
bmil 6bff ffff BL
bgel 6cff ffff BL
bltl 6dff ffff BL
bgtl 6eff ffff BL
blel 6fff ffff BL
bhis 6200 ff00 BB
blss 6300 ff00 BB
bccs 6400 ff00 BB
bcss 6500 ff00 BB
bnes 6600 ff00 BB
beqs 6700 ff00 BB
bvcs 6800 ff00 BB
bvss 6900 ff00 BB
bpls 6a00 ff00 BB
bmis 6b00 ff00 BB
bges 6c00 ff00 BB
blts 6d00 ff00 BB
bgts 6e00 ff00 BB
bles 6f00 ff00 BB
jhi 6200 ff00 Bg
jls 6300 ff00 Bg
jcc 6400 ff00 Bg
jcs 6500 ff00 Bg
jne 6600 ff00 Bg
jeq 6700 ff00 Bg
jvc 6800 ff00 Bg
jvs 6900 ff00 Bg
jpl 6a00 ff00 Bg
jmi 6b00 ff00 Bg
jge 6c00 ff00 Bg
jlt 6d00 ff00 Bg
jgt 6e00 ff00 Bg
jle 6f00 ff00 Bg
bchg 0140 f1c0 Dd$s
bchg 0840 ffc0 #b$s
bclr 0180 f1c0 Dd$s
bclr 0880 ffc0 #b$s
bfchg eac00000 ffc0f000 ?sO2O3
bfclr ecc00000 ffc0f000 ?sO2O3
bfexts ebc00000 ffc08000 /sO2O3D1
bfextu e9c00000 ffc08000 /sO2O3D1
bfffo edc00000 ffc08000 /sO2O3D1
bfins efc00000 ffc08000 D1?sO2O3
bfset eec00000 ffc0f000 ?sO2O3
bftst e8c00000 ffc0f000 /sO2O3
bkpt 4848 fff8 ts
braw 6000 ffff BW
bral 60ff ffff BL
bras 6000 ff00 BB
bset 01c0 f1c0 Dd$s
bset 08c0 ffc0 #b$s
bsrw 6100 ffff BW
bsrl 61ff ffff BL
bsrs 6100 ff00 BB
btst 0100 f1c0 Dd;b
btst 0800 ffc0 #b@s
cas2w 0cfc0000 ffff0e38 D3D6D2D5r1r4
cas2w 0cfc0000 ffff0e38 D3D6D2D5R1R4
cas2l 0efc0000 ffff0e38 D3D6D2D5r1r4
cas2l 0efc0000 ffff0e38 D3D6D2D5R1R4
casb 0ac00000 ffc0fe38 D3D2~s
casw 0cc00000 ffc0fe38 D3D2~s
casl 0ec00000 ffc0fe38 D3D2~s
chk2b 00c00800 ffc00fff !sR1
chk2w 02c00800 ffc00fff !sR1
chk2l 04c00800 ffc00fff !sR1
chkl 4100 f1c0 ;lDd
chkw 4180 f1c0 ;wDd
cinva f418 ff38 ce
cinvl f408 ff38 ceas
cinvp f410 ff38 ceas
cpusha f438 ff38 ce
cpushl f428 ff38 ceas
cpushp f430 ff38 ceas
clrb 4200 ffc0 $s
clrw 4240 ffc0 $s
clrl 4280 ffc0 $s
cmp2b 00c00000 ffc00fff !sR1
cmp2w 02c00000 ffc00fff !sR1
cmp2l 04c00000 ffc00fff !sR1
cmpaw b0c0 f1c0 *wAd
cmpal b1c0 f1c0 *lAd
cmpib 0c00 ffc0 #b@s
cmpiw 0c40 ffc0 #w@s
cmpil 0c80 ffc0 #l@s
cmpmb b108 f1f8 +s+d
cmpmw b148 f1f8 +s+d
cmpml b188 f1f8 +s+d
cmpb 0c00 ffc0 #b@s
cmpb b108 f1f8 +s+d
cmpb b000 f1c0 ;bDd
cmpw b0c0 f1c0 *wAd
cmpw 0c40 ffc0 #w@s
cmpw b148 f1f8 +s+d
cmpw b040 f1c0 *wDd
cmpl b1c0 f1c0 *lAd
cmpl 0c80 ffc0 #l@s
cmpl b188 f1f8 +s+d
cmpl b080 f1c0 *lDd
dbcc 54c8 fff8 DsBw
dbcs 55c8 fff8 DsBw
dbeq 57c8 fff8 DsBw
dbf 51c8 fff8 DsBw
dbge 5cc8 fff8 DsBw
dbgt 5ec8 fff8 DsBw
dbhi 52c8 fff8 DsBw
dble 5fc8 fff8 DsBw
dbls 53c8 fff8 DsBw
dblt 5dc8 fff8 DsBw
dbmi 5bc8 fff8 DsBw
dbne 56c8 fff8 DsBw
dbpl 5ac8 fff8 DsBw
dbt 50c8 fff8 DsBw
dbvc 58c8 fff8 DsBw
dbvs 59c8 fff8 DsBw
divsw 81c0 f1c0 ;wDd
divsl 4c400c00 ffc08ff8 ;lD3D1
divsll 4c400800 ffc08ff8 ;lD3D1
divuw 80c0 f1c0 ;wDd
divul 4c400400 ffc08ff8 ;lD3D1
divull 4c400000 ffc08ff8 ;lD3D1
eorib 0a00 ffc0 #b$s
eorib 0a3c ffff #bCs
eoriw 0a40 ffc0 #w$s
eoriw 0a7c ffff #wSs
eoril 0a80 ffc0 #l$s
eori 0a3c ffff #bCs
eori 0a7c ffff #wSs
eori 0a40 ffc0 #w$s
eorb 0a00 ffc0 #b$s
eorb 0a3c ffff #bCs
eorb b100 f1c0 Dd$s
eorw 0a40 ffc0 #w$s
eorw 0a7c ffff #wSs
eorw b140 f1c0 Dd$s
eorl 0a80 ffc0 #l$s
eorl b180 f1c0 Dd$s
eor 0a3c ffff #bCs
eor 0a7c ffff #wSs
eor 0a40 ffc0 #w$s
eor b140 f1c0 Dd$s
exg c140 f1f8 DdDs
exg c148 f1f8 AdAs
exg c188 f1f8 DdAs
exg c188 f1f8 AsDd
extw 4880 fff8 Ds
extl 48c0 fff8 Ds
extbl 49c0 fff8 Ds
fabsb f0005818 f1c0fc7f Ii;bF7
fabsd f0005418 f1c0fc7f Ii;FF7
fabsl f0004018 f1c0fc7f Ii;lF7
fabsp f0004c18 f1c0fc7f Ii;pF7
fabss f0004418 f1c0fc7f Ii;fF7
fabsw f0005018 f1c0fc7f Ii;wF7
fabsx f0000018 f1c0e07f IiF8F7
fabsx f0004818 f1c0fc7f Ii;xF7
fsabsb f0005858 f1c0fc7f Ii;bF7
fsabsd f0005458 f1c0fc7f Ii;FF7
fsabsl f0004058 f1c0fc7f Ii;lF7
fsabsp f0004c58 f1c0fc7f Ii;pF7
fsabss f0004458 f1c0fc7f Ii;fF7
fsabsw f0005058 f1c0fc7f Ii;wF7
fsabsx f0000058 f1c0e07f IiF8F7
fsabsx f0004858 f1c0fc7f Ii;xF7
fdabsb f000585c f1c0fc7f Ii;bF7
fdabsd f000545c f1c0fc7f Ii;FF7
fdabsl f000405c f1c0fc7f Ii;lF7
fdabsp f0004c5c f1c0fc7f Ii;pF7
fdabss f000445c f1c0fc7f Ii;fF7
fdabsw f000505c f1c0fc7f Ii;wF7
fdabsx f000005c f1c0e07f IiF8F7
fdabsx f000485c f1c0fc7f Ii;xF7
facosb f000581c f1c0fc7f Ii;bF7
facosd f000541c f1c0fc7f Ii;FF7
facosl f000401c f1c0fc7f Ii;lF7
facosp f0004c1c f1c0fc7f Ii;pF7
facoss f000441c f1c0fc7f Ii;fF7
facosw f000501c f1c0fc7f Ii;wF7
facosx f000001c f1c0e07f IiF8F7
facosx f000481c f1c0fc7f Ii;xF7
faddb f0005822 f1c0fc7f Ii;bF7
faddd f0005422 f1c0fc7f Ii;FF7
faddl f0004022 f1c0fc7f Ii;lF7
faddp f0004c22 f1c0fc7f Ii;pF7
fadds f0004422 f1c0fc7f Ii;fF7
faddw f0005022 f1c0fc7f Ii;wF7
faddx f0000022 f1c0e07f IiF8F7
faddx f0004822 f1c0fc7f Ii;xF7
fsaddb f0005862 f1c0fc7f Ii;bF7
fsaddd f0005462 f1c0fc7f Ii;FF7
fsaddl f0004062 f1c0fc7f Ii;lF7
fsaddp f0004c62 f1c0fc7f Ii;pF7
fsadds f0004462 f1c0fc7f Ii;fF7
fsaddw f0005062 f1c0fc7f Ii;wF7
fsaddx f0000062 f1c0e07f IiF8F7
fsaddx f0004862 f1c0fc7f Ii;xF7
fdaddb f0005866 f1c0fc7f Ii;bF7
fdaddd f0005466 f1c0fc7f Ii;FF7
fdaddl f0004066 f1c0fc7f Ii;lF7
fdaddp f0004c66 f1c0fc7f Ii;pF7
fdadds f0004466 f1c0fc7f Ii;fF7
fdaddw f0005066 f1c0fc7f Ii;wF7
fdaddx f0000066 f1c0e07f IiF8F7
fdaddx f0004866 f1c0fc7f Ii;xF7
fasinb f000580c f1c0fc7f Ii;bF7
fasind f000540c f1c0fc7f Ii;FF7
fasinl f000400c f1c0fc7f Ii;lF7
fasinp f0004c0c f1c0fc7f Ii;pF7
fasins f000440c f1c0fc7f Ii;fF7
fasinw f000500c f1c0fc7f Ii;wF7
fasinx f000000c f1c0e07f IiF8F7
fasinx f000480c f1c0fc7f Ii;xF7
fatanb f000580a f1c0fc7f Ii;bF7
fatand f000540a f1c0fc7f Ii;FF7
fatanl f000400a f1c0fc7f Ii;lF7
fatanp f0004c0a f1c0fc7f Ii;pF7
fatans f000440a f1c0fc7f Ii;fF7
fatanw f000500a f1c0fc7f Ii;wF7
fatanx f000000a f1c0e07f IiF8F7
fatanx f000480a f1c0fc7f Ii;xF7
fatanhb f000580d f1c0fc7f Ii;bF7
fatanhd f000540d f1c0fc7f Ii;FF7
fatanhl f000400d f1c0fc7f Ii;lF7
fatanhp f0004c0d f1c0fc7f Ii;pF7
fatanhs f000440d f1c0fc7f Ii;fF7
fatanhw f000500d f1c0fc7f Ii;wF7
fatanhx f000000d f1c0e07f IiF8F7
fatanhx f000480d f1c0fc7f Ii;xF7
fnop f2800000 ffffffff Ii
fbeq f081 f1ff IdBW
fbf f080 f1ff IdBW
fbge f093 f1ff IdBW
fbgl f096 f1ff IdBW
fbgle f097 f1ff IdBW
fbgt f092 f1ff IdBW
fble f095 f1ff IdBW
fblt f094 f1ff IdBW
fbne f08e f1ff IdBW
fbnge f09c f1ff IdBW
fbngl f099 f1ff IdBW
fbngle f098 f1ff IdBW
fbngt f09d f1ff IdBW
fbnle f09a f1ff IdBW
fbnlt f09b f1ff IdBW
fboge f083 f1ff IdBW
fbogl f086 f1ff IdBW
fbogt f082 f1ff IdBW
fbole f085 f1ff IdBW
fbolt f084 f1ff IdBW
fbor f087 f1ff IdBW
fbseq f091 f1ff IdBW
fbsf f090 f1ff IdBW
fbsne f09e f1ff IdBW
fbst f09f f1ff IdBW
fbt f08f f1ff IdBW
fbueq f089 f1ff IdBW
fbuge f08b f1ff IdBW
fbugt f08a f1ff IdBW
fbule f08d f1ff IdBW
fbult f08c f1ff IdBW
fbun f088 f1ff IdBW
fbeql f0c1 f1ff IdBC
fbfl f0c0 f1ff IdBC
fbgel f0d3 f1ff IdBC
fbgll f0d6 f1ff IdBC
fbglel f0d7 f1ff IdBC
fbgtl f0d2 f1ff IdBC
fblel f0d5 f1ff IdBC
fbltl f0d4 f1ff IdBC
fbnel f0ce f1ff IdBC
fbngel f0dc f1ff IdBC
fbngll f0d9 f1ff IdBC
fbnglel f0d8 f1ff IdBC
fbngtl f0dd f1ff IdBC
fbnlel f0da f1ff IdBC
fbnltl f0db f1ff IdBC
fbogel f0c3 f1ff IdBC
fbogll f0c6 f1ff IdBC
fbogtl f0c2 f1ff IdBC
fbolel f0c5 f1ff IdBC
fboltl f0c4 f1ff IdBC
fborl f0c7 f1ff IdBC
fbseql f0d1 f1ff IdBC
fbsfl f0d0 f1ff IdBC
fbsnel f0de f1ff IdBC
fbstl f0df f1ff IdBC
fbtl f0cf f1ff IdBC
fbueql f0c9 f1ff IdBC
fbugel f0cb f1ff IdBC
fbugtl f0ca f1ff IdBC
fbulel f0cd f1ff IdBC
fbultl f0cc f1ff IdBC
fbunl f0c8 f1ff IdBC
fjeq f081 f1bf IdBc
fjf f080 f1bf IdBc
fjge f093 f1bf IdBc
fjgl f096 f1bf IdBc
fjgle f097 f1bf IdBc
fjgt f092 f1bf IdBc
fjle f095 f1bf IdBc
fjlt f094 f1bf IdBc
fjne f08e f1bf IdBc
fjnge f09c f1bf IdBc
fjngl f099 f1bf IdBc
fjngle f098 f1bf IdBc
fjngt f09d f1bf IdBc
fjnle f09a f1bf IdBc
fjnlt f09b f1bf IdBc
fjoge f083 f1bf IdBc
fjogl f086 f1bf IdBc
fjogt f082 f1bf IdBc
fjole f085 f1bf IdBc
fjolt f084 f1bf IdBc
fjor f087 f1bf IdBc
fjseq f091 f1bf IdBc
fjsf f090 f1bf IdBc
fjsne f09e f1bf IdBc
fjst f09f f1bf IdBc
fjt f08f f1bf IdBc
fjueq f089 f1bf IdBc
fjuge f08b f1bf IdBc
fjugt f08a f1bf IdBc
fjule f08d f1bf IdBc
fjult f08c f1bf IdBc
fjun f088 f1bf IdBc
fcmpb f0005838 f1c0fc7f Ii;bF7
fcmpd f0005438 f1c0fc7f Ii;FF7
fcmpl f0004038 f1c0fc7f Ii;lF7
fcmpp f0004c38 f1c0fc7f Ii;pF7
fcmps f0004438 f1c0fc7f Ii;fF7
fcmpw f0005038 f1c0fc7f Ii;wF7
fcmpx f0000038 f1c0e07f IiF8F7
fcmpx f0004838 f1c0fc7f Ii;xF7
fcosb f000581d f1c0fc7f Ii;bF7
fcosd f000541d f1c0fc7f Ii;FF7
fcosl f000401d f1c0fc7f Ii;lF7
fcosp f0004c1d f1c0fc7f Ii;pF7
fcoss f000441d f1c0fc7f Ii;fF7
fcosw f000501d f1c0fc7f Ii;wF7
fcosx f000001d f1c0e07f IiF8F7
fcosx f000481d f1c0fc7f Ii;xF7
fcoshb f0005819 f1c0fc7f Ii;bF7
fcoshd f0005419 f1c0fc7f Ii;FF7
fcoshl f0004019 f1c0fc7f Ii;lF7
fcoshp f0004c19 f1c0fc7f Ii;pF7
fcoshs f0004419 f1c0fc7f Ii;fF7
fcoshw f0005019 f1c0fc7f Ii;wF7
fcoshx f0000019 f1c0e07f IiF8F7
fcoshx f0004819 f1c0fc7f Ii;xF7
fdbeq f0480001 f1f8ffff IiDsBw
fdbf f0480000 f1f8ffff IiDsBw
fdbge f0480013 f1f8ffff IiDsBw
fdbgl f0480016 f1f8ffff IiDsBw
fdbgle f0480017 f1f8ffff IiDsBw
fdbgt f0480012 f1f8ffff IiDsBw
fdble f0480015 f1f8ffff IiDsBw
fdblt f0480014 f1f8ffff IiDsBw
fdbne f048000e f1f8ffff IiDsBw
fdbnge f048001c f1f8ffff IiDsBw
fdbngl f0480019 f1f8ffff IiDsBw
fdbngle f0480018 f1f8ffff IiDsBw
fdbngt f048001d f1f8ffff IiDsBw
fdbnle f048001a f1f8ffff IiDsBw
fdbnlt f048001b f1f8ffff IiDsBw
fdboge f0480003 f1f8ffff IiDsBw
fdbogl f0480006 f1f8ffff IiDsBw
fdbogt f0480002 f1f8ffff IiDsBw
fdbole f0480005 f1f8ffff IiDsBw
fdbolt f0480004 f1f8ffff IiDsBw
fdbor f0480007 f1f8ffff IiDsBw
fdbseq f0480011 f1f8ffff IiDsBw
fdbsf f0480010 f1f8ffff IiDsBw
fdbsne f048001e f1f8ffff IiDsBw
fdbst f048001f f1f8ffff IiDsBw
fdbt f048000f f1f8ffff IiDsBw
fdbueq f0480009 f1f8ffff IiDsBw
fdbuge f048000b f1f8ffff IiDsBw
fdbugt f048000a f1f8ffff IiDsBw
fdbule f048000d f1f8ffff IiDsBw
fdbult f048000c f1f8ffff IiDsBw
fdbun f0480008 f1f8ffff IiDsBw
fdivb f0005820 f1c0fc7f Ii;bF7
fdivd f0005420 f1c0fc7f Ii;FF7
fdivl f0004020 f1c0fc7f Ii;lF7
fdivp f0004c20 f1c0fc7f Ii;pF7
fdivs f0004420 f1c0fc7f Ii;fF7
fdivw f0005020 f1c0fc7f Ii;wF7
fdivx f0000020 f1c0e07f IiF8F7
fdivx f0004820 f1c0fc7f Ii;xF7
fsdivb f0005860 f1c0fc7f Ii;bF7
fsdivd f0005460 f1c0fc7f Ii;FF7
fsdivl f0004060 f1c0fc7f Ii;lF7
fsdivp f0004c60 f1c0fc7f Ii;pF7
fsdivs f0004460 f1c0fc7f Ii;fF7
fsdivw f0005060 f1c0fc7f Ii;wF7
fsdivx f0000060 f1c0e07f IiF8F7
fsdivx f0004860 f1c0fc7f Ii;xF7
fddivb f0005864 f1c0fc7f Ii;bF7
fddivd f0005464 f1c0fc7f Ii;FF7
fddivl f0004064 f1c0fc7f Ii;lF7
fddivp f0004c64 f1c0fc7f Ii;pF7
fddivs f0004464 f1c0fc7f Ii;fF7
fddivw f0005064 f1c0fc7f Ii;wF7
fddivx f0000064 f1c0e07f IiF8F7
fddivx f0004864 f1c0fc7f Ii;xF7
fetoxb f0005810 f1c0fc7f Ii;bF7
fetoxd f0005410 f1c0fc7f Ii;FF7
fetoxl f0004010 f1c0fc7f Ii;lF7
fetoxp f0004c10 f1c0fc7f Ii;pF7
fetoxs f0004410 f1c0fc7f Ii;fF7
fetoxw f0005010 f1c0fc7f Ii;wF7
fetoxx f0000010 f1c0e07f IiF8F7
fetoxx f0004810 f1c0fc7f Ii;xF7
fetoxm1b f0005808 f1c0fc7f Ii;bF7
fetoxm1d f0005408 f1c0fc7f Ii;FF7
fetoxm1l f0004008 f1c0fc7f Ii;lF7
fetoxm1p f0004c08 f1c0fc7f Ii;pF7
fetoxm1s f0004408 f1c0fc7f Ii;fF7
fetoxm1w f0005008 f1c0fc7f Ii;wF7
fetoxm1x f0000008 f1c0e07f IiF8F7
fetoxm1x f0004808 f1c0fc7f Ii;xF7
fgetexpb f000581e f1c0fc7f Ii;bF7
fgetexpd f000541e f1c0fc7f Ii;FF7
fgetexpl f000401e f1c0fc7f Ii;lF7
fgetexpp f0004c1e f1c0fc7f Ii;pF7
fgetexps f000441e f1c0fc7f Ii;fF7
fgetexpw f000501e f1c0fc7f Ii;wF7
fgetexpx f000001e f1c0e07f IiF8F7
fgetexpx f000481e f1c0fc7f Ii;xF7
fgetmanb f000581f f1c0fc7f Ii;bF7
fgetmand f000541f f1c0fc7f Ii;FF7
fgetmanl f000401f f1c0fc7f Ii;lF7
fgetmanp f0004c1f f1c0fc7f Ii;pF7
fgetmans f000441f f1c0fc7f Ii;fF7
fgetmanw f000501f f1c0fc7f Ii;wF7
fgetmanx f000001f f1c0e07f IiF8F7
fgetmanx f000481f f1c0fc7f Ii;xF7
fintb f0005801 f1c0fc7f Ii;bF7
fintd f0005401 f1c0fc7f Ii;FF7
fintl f0004001 f1c0fc7f Ii;lF7
fintp f0004c01 f1c0fc7f Ii;pF7
fints f0004401 f1c0fc7f Ii;fF7
fintw f0005001 f1c0fc7f Ii;wF7
fintx f0000001 f1c0e07f IiF8F7
fintx f0004801 f1c0fc7f Ii;xF7
fintrzb f0005803 f1c0fc7f Ii;bF7
fintrzd f0005403 f1c0fc7f Ii;FF7
fintrzl f0004003 f1c0fc7f Ii;lF7
fintrzp f0004c03 f1c0fc7f Ii;pF7
fintrzs f0004403 f1c0fc7f Ii;fF7
fintrzw f0005003 f1c0fc7f Ii;wF7
fintrzx f0000003 f1c0e07f IiF8F7
fintrzx f0004803 f1c0fc7f Ii;xF7
flog10b f0005815 f1c0fc7f Ii;bF7
flog10d f0005415 f1c0fc7f Ii;FF7
flog10l f0004015 f1c0fc7f Ii;lF7
flog10p f0004c15 f1c0fc7f Ii;pF7
flog10s f0004415 f1c0fc7f Ii;fF7
flog10w f0005015 f1c0fc7f Ii;wF7
flog10x f0000015 f1c0e07f IiF8F7
flog10x f0004815 f1c0fc7f Ii;xF7
flog2b f0005816 f1c0fc7f Ii;bF7
flog2d f0005416 f1c0fc7f Ii;FF7
flog2l f0004016 f1c0fc7f Ii;lF7
flog2p f0004c16 f1c0fc7f Ii;pF7
flog2s f0004416 f1c0fc7f Ii;fF7
flog2w f0005016 f1c0fc7f Ii;wF7
flog2x f0000016 f1c0e07f IiF8F7
flog2x f0004816 f1c0fc7f Ii;xF7
flognb f0005814 f1c0fc7f Ii;bF7
flognd f0005414 f1c0fc7f Ii;FF7
flognl f0004014 f1c0fc7f Ii;lF7
flognp f0004c14 f1c0fc7f Ii;pF7
flogns f0004414 f1c0fc7f Ii;fF7
flognw f0005014 f1c0fc7f Ii;wF7
flognx f0000014 f1c0e07f IiF8F7
flognx f0004814 f1c0fc7f Ii;xF7
flognp1b f0005806 f1c0fc7f Ii;bF7
flognp1d f0005406 f1c0fc7f Ii;FF7
flognp1l f0004006 f1c0fc7f Ii;lF7
flognp1p f0004c06 f1c0fc7f Ii;pF7
flognp1s f0004406 f1c0fc7f Ii;fF7
flognp1w f0005006 f1c0fc7f Ii;wF7
flognp1x f0000006 f1c0e07f IiF8F7
flognp1x f0004806 f1c0fc7f Ii;xF7
fmodb f0005821 f1c0fc7f Ii;bF7
fmodd f0005421 f1c0fc7f Ii;FF7
fmodl f0004021 f1c0fc7f Ii;lF7
fmodp f0004c21 f1c0fc7f Ii;pF7
fmods f0004421 f1c0fc7f Ii;fF7
fmodw f0005021 f1c0fc7f Ii;wF7
fmodx f0000021 f1c0e07f IiF8F7
fmodx f0004821 f1c0fc7f Ii;xF7
fmoveb f0005800 f1c0fc7f Ii;bF7
fmoveb f0007800 f1c0fc7f IiF7$b
fmoved f0005400 f1c0fc7f Ii;FF7
fmoved f0007400 f1c0fc7f IiF7~F
fmovel f0004000 f1c0fc7f Ii;lF7
fmovel f0006000 f1c0fc7f IiF7$l
fmovel f000a000 f1c0e3ff Iis8%s
fmovel f0008000 f1c0e3ff Ii*ls8
fmovep f0004c00 f1c0fc7f Ii;pF7
fmovep f0006c00 f1c0fc00 IiF7~pkC
fmovep f0007c00 f1c0fc0f IiF7~pDk
fmoves f0004400 f1c0fc7f Ii;fF7
fmoves f0006400 f1c0fc7f IiF7$f
fmovew f0005000 f1c0fc7f Ii;wF7
fmovew f0007000 f1c0fc7f IiF7$w
fmovex f0000000 f1ffe07f IiF8F7
fmovex f0004800 f1c0fc7f Ii;xF7
fmovex f0006800 f1c0fc7f IiF7~x
fsmoveb f0005840 f1c0fc7f Ii;bF7
fsmoved f0005440 f1c0fc7f Ii;FF7
fsmovel f0004040 f1c0fc7f Ii;lF7
fsmoves f0004440 f1c0fc7f Ii;fF7
fsmovew f0005040 f1c0fc7f Ii;wF7
fsmovex f0000040 f1c0e07f IiF8F7
fsmovex f0004840 f1c0fc7f Ii;xF7
fsmovep f0004c40 f1c0fc7f Ii;pF7
fdmoveb f0005844 f1c0fc7f Ii;bF7
fdmoved f0005444 f1c0fc7f Ii;FF7
fdmovel f0004044 f1c0fc7f Ii;lF7
fdmoves f0004444 f1c0fc7f Ii;fF7
fdmovew f0005044 f1c0fc7f Ii;wF7
fdmovex f0000044 f1c0e07f IiF8F7
fdmovex f0004844 f1c0fc7f Ii;xF7
fdmovep f0004c44 f1c0fc7f Ii;pF7
fmovecrx f0005c00 f1fffc00 Ii#CF7
fmovemx f000f800 f1c0ff8f IiDk&s
fmovemx f020e800 f1f8ff8f IiDk-s
fmovemx f000d800 f1c0ff8f Ii&sDk
fmovemx f018d800 f1f8ff8f Ii+sDk
fmovemx f000f000 f1c0ff00 Idl3&s
fmovemx f000f000 f1c0ff00 Id#3&s
fmovemx f000d000 f1c0ff00 Id&sl3
fmovemx f000d000 f1c0ff00 Id&s#3
fmovemx f020e000 f1f8ff00 IdL3-s
fmovemx f020e000 f1f8ff00 Id#3-s
fmovemx f018d000 f1f8ff00 Id+sl3
fmovemx f018d000 f1f8ff00 Id+s#3
fmoveml f000a000 f1c0e3ff Iis8%s
fmoveml f000a000 f1c0e3ff IiL8~s
fmoveml f0008000 f1c0e3ff Ii*lL8
fmovem f020e000 f1f8ff00 IdL3-s
fmovem f000f000 f1c0ff00 Idl3&s
fmovem f018d000 f1f8ff00 Id+sl3
fmovem f000d000 f1c0ff00 Id&sl3
fmovem f020e000 f1f8ff00 Id#3-s
fmovem f020e800 f1f8ff8f IiDk-s
fmovem f000f000 f1c0ff00 Id#3&s
fmovem f000f800 f1c0ff8f IiDk&s
fmovem f018d000 f1f8ff00 Id+s#3
fmovem f018d800 f1f8ff8f Ii+sDk
fmovem f000d000 f1c0ff00 Id&s#3
fmovem f000d800 f1c0ff8f Ii&sDk
fmovem f000a000 f1c0e3ff Iis8%s
fmovem f0008000 f1c0e3ff Ii*ss8
fmovem f000a000 f1c0e3ff IiL8~s
fmovem f0008000 f2c0e3ff Ii*sL8
fmulb f0005823 f1c0fc7f Ii;bF7
fmuld f0005423 f1c0fc7f Ii;FF7
fmull f0004023 f1c0fc7f Ii;lF7
fmulp f0004c23 f1c0fc7f Ii;pF7
fmuls f0004423 f1c0fc7f Ii;fF7
fmulw f0005023 f1c0fc7f Ii;wF7
fmulx f0000023 f1c0e07f IiF8F7
fmulx f0004823 f1c0fc7f Ii;xF7
fsmulb f0005863 f1c0fc7f Ii;bF7
fsmuld f0005463 f1c0fc7f Ii;FF7
fsmull f0004063 f1c0fc7f Ii;lF7
fsmulp f0004c63 f1c0fc7f Ii;pF7
fsmuls f0004463 f1c0fc7f Ii;fF7
fsmulw f0005063 f1c0fc7f Ii;wF7
fsmulx f0000063 f1c0e07f IiF8F7
fsmulx f0004863 f1c0fc7f Ii;xF7
fdmulb f0005867 f1c0fc7f Ii;bF7
fdmuld f0005467 f1c0fc7f Ii;FF7
fdmull f0004067 f1c0fc7f Ii;lF7
fdmulp f0004c67 f1c0fc7f Ii;pF7
fdmuls f0004467 f1c0fc7f Ii;fF7
fdmulw f0005067 f1c0fc7f Ii;wF7
fdmulx f0000067 f1c0e07f IiF8F7
fdmulx f0004867 f1c0fc7f Ii;xF7
fnegb f000581a f1c0fc7f Ii;bF7
fnegd f000541a f1c0fc7f Ii;FF7
fnegl f000401a f1c0fc7f Ii;lF7
fnegp f0004c1a f1c0fc7f Ii;pF7
fnegs f000441a f1c0fc7f Ii;fF7
fnegw f000501a f1c0fc7f Ii;wF7
fnegx f000001a f1c0e07f IiF8F7
fnegx f000481a f1c0fc7f Ii;xF7
fsnegb f000585a f1c0fc7f Ii;bF7
fsnegd f000545a f1c0fc7f Ii;FF7
fsnegl f000405a f1c0fc7f Ii;lF7
fsnegp f0004c5a f1c0fc7f Ii;pF7
fsnegs f000445a f1c0fc7f Ii;fF7
fsnegw f000505a f1c0fc7f Ii;wF7
fsnegx f000005a f1c0e07f IiF8F7
fsnegx f000485a f1c0fc7f Ii;xF7
fdnegb f000585e f1c0fc7f Ii;bF7
fdnegd f000545e f1c0fc7f Ii;FF7
fdnegl f000405e f1c0fc7f Ii;lF7
fdnegp f0004c5e f1c0fc7f Ii;pF7
fdnegs f000445e f1c0fc7f Ii;fF7
fdnegw f000505e f1c0fc7f Ii;wF7
fdnegx f000005e f1c0e07f IiF8F7
fdnegx f000485e f1c0fc7f Ii;xF7
fremb f0005825 f1c0fc7f Ii;bF7
fremd f0005425 f1c0fc7f Ii;FF7
freml f0004025 f1c0fc7f Ii;lF7
fremp f0004c25 f1c0fc7f Ii;pF7
frems f0004425 f1c0fc7f Ii;fF7
fremw f0005025 f1c0fc7f Ii;wF7
fremx f0000025 f1c0e07f IiF8F7
fremx f0004825 f1c0fc7f Ii;xF7
frestore f140 f1c0 Id<s
fsave f100 f1c0 Id>s
fscaleb f0005826 f1c0fc7f Ii;bF7
fscaled f0005426 f1c0fc7f Ii;FF7
fscalel f0004026 f1c0fc7f Ii;lF7
fscalep f0004c26 f1c0fc7f Ii;pF7
fscales f0004426 f1c0fc7f Ii;fF7
fscalew f0005026 f1c0fc7f Ii;wF7
fscalex f0000026 f1c0e07f IiF8F7
fscalex f0004826 f1c0fc7f Ii;xF7
fseq f0400001 f1c0ffff Ii$s
fsf f0400000 f1c0ffff Ii$s
fsge f0400013 f1c0ffff Ii$s
fsgl f0400016 f1c0ffff Ii$s
fsgle f0400017 f1c0ffff Ii$s
fsgt f0400012 f1c0ffff Ii$s
fsle f0400015 f1c0ffff Ii$s
fslt f0400014 f1c0ffff Ii$s
fsne f040000e f1c0ffff Ii$s
fsnge f040001c f1c0ffff Ii$s
fsngl f0400019 f1c0ffff Ii$s
fsngle f0400018 f1c0ffff Ii$s
fsngt f040001d f1c0ffff Ii$s
fsnle f040001a f1c0ffff Ii$s
fsnlt f040001b f1c0ffff Ii$s
fsoge f0400003 f1c0ffff Ii$s
fsogl f0400006 f1c0ffff Ii$s
fsogt f0400002 f1c0ffff Ii$s
fsole f0400005 f1c0ffff Ii$s
fsolt f0400004 f1c0ffff Ii$s
fsor f0400007 f1c0ffff Ii$s
fsseq f0400011 f1c0ffff Ii$s
fssf f0400010 f1c0ffff Ii$s
fssne f040001e f1c0ffff Ii$s
fsst f040001f f1c0ffff Ii$s
fst f040000f f1c0ffff Ii$s
fsueq f0400009 f1c0ffff Ii$s
fsuge f040000b f1c0ffff Ii$s
fsugt f040000a f1c0ffff Ii$s
fsule f040000d f1c0ffff Ii$s
fsult f040000c f1c0ffff Ii$s
fsun f0400008 f1c0ffff Ii$s
fsgldivb f0005824 f1c0fc7f Ii;bF7
fsgldivd f0005424 f1c0fc7f Ii;FF7
fsgldivl f0004024 f1c0fc7f Ii;lF7
fsgldivp f0004c24 f1c0fc7f Ii;pF7
fsgldivs f0004424 f1c0fc7f Ii;fF7
fsgldivw f0005024 f1c0fc7f Ii;wF7
fsgldivx f0000024 f1c0e07f IiF8F7
fsgldivx f0004824 f1c0fc7f Ii;xF7
fsglmulb f0005827 f1c0fc7f Ii;bF7
fsglmuld f0005427 f1c0fc7f Ii;FF7
fsglmull f0004027 f1c0fc7f Ii;lF7
fsglmulp f0004c27 f1c0fc7f Ii;pF7
fsglmuls f0004427 f1c0fc7f Ii;fF7
fsglmulw f0005027 f1c0fc7f Ii;wF7
fsglmulx f0000027 f1c0e07f IiF8F7
fsglmulx f0004827 f1c0fc7f Ii;xF7
fsinb f000580e f1c0fc7f Ii;bF7
fsind f000540e f1c0fc7f Ii;FF7
fsinl f000400e f1c0fc7f Ii;lF7
fsinp f0004c0e f1c0fc7f Ii;pF7
fsins f000440e f1c0fc7f Ii;fF7
fsinw f000500e f1c0fc7f Ii;wF7
fsinx f000000e f1c0e07f IiF8F7
fsinx f000480e f1c0fc7f Ii;xF7
fsincosb f0005830 f1c0fc78 Ii;bF3F7
fsincosd f0005430 f1c0fc78 Ii;FF3F7
fsincosl f0004030 f1c0fc78 Ii;lF3F7
fsincosp f0004c30 f1c0fc78 Ii;pF3F7
fsincoss f0004430 f1c0fc78 Ii;fF3F7
fsincosw f0005030 f1c0fc78 Ii;wF3F7
fsincosx f0000030 f1c0e078 IiF8F3F7
fsincosx f0004830 f1c0fc78 Ii;xF3F7
fsinhb f0005802 f1c0fc7f Ii;bF7
fsinhd f0005402 f1c0fc7f Ii;FF7
fsinhl f0004002 f1c0fc7f Ii;lF7
fsinhp f0004c02 f1c0fc7f Ii;pF7
fsinhs f0004402 f1c0fc7f Ii;fF7
fsinhw f0005002 f1c0fc7f Ii;wF7
fsinhx f0000002 f1c0e07f IiF8F7
fsinhx f0004802 f1c0fc7f Ii;xF7
fsqrtb f0005804 f1c0fc7f Ii;bF7
fsqrtd f0005404 f1c0fc7f Ii;FF7
fsqrtl f0004004 f1c0fc7f Ii;lF7
fsqrtp f0004c04 f1c0fc7f Ii;pF7
fsqrts f0004404 f1c0fc7f Ii;fF7
fsqrtw f0005004 f1c0fc7f Ii;wF7
fsqrtx f0000004 f1c0e07f IiF8F7
fsqrtx f0004804 f1c0fc7f Ii;xF7
fssqrtb f0005841 f1c0fc7f Ii;bF7
fssqrtd f0005441 f1c0fc7f Ii;FF7
fssqrtl f0004041 f1c0fc7f Ii;lF7
fssqrtp f0004c41 f1c0fc7f Ii;pF7
fssqrts f0004441 f1c0fc7f Ii;fF7
fssqrtw f0005041 f1c0fc7f Ii;wF7
fssqrtx f0000041 f1c0e07f IiF8F7
fssqrtx f0004841 f1c0fc7f Ii;xF7
fdsqrtb f0005845 f1c0fc7f Ii;bF7
fdsqrtd f0005445 f1c0fc7f Ii;FF7
fdsqrtl f0004045 f1c0fc7f Ii;lF7
fdsqrtp f0004c45 f1c0fc7f Ii;pF7
fdsqrts f0004445 f1c0fc7f Ii;fF7
fdsqrtw f0005045 f1c0fc7f Ii;wF7
fdsqrtx f0000045 f1c0e07f IiF8F7
fdsqrtx f0004845 f1c0fc7f Ii;xF7
fsubb f0005828 f1c0fc7f Ii;bF7
fsubd f0005428 f1c0fc7f Ii;FF7
fsubl f0004028 f1c0fc7f Ii;lF7
fsubp f0004c28 f1c0fc7f Ii;pF7
fsubs f0004428 f1c0fc7f Ii;fF7
fsubw f0005028 f1c0fc7f Ii;wF7
fsubx f0000028 f1c0e07f IiF8F7
fsubx f0004828 f1c0fc7f Ii;xF7
fssubb f0005868 f1c0fc7f Ii;bF7
fssubd f0005468 f1c0fc7f Ii;FF7
fssubl f0004068 f1c0fc7f Ii;lF7
fssubp f0004c68 f1c0fc7f Ii;pF7
fssubs f0004468 f1c0fc7f Ii;fF7
fssubw f0005068 f1c0fc7f Ii;wF7
fssubx f0000068 f1c0e07f IiF8F7
fssubx f0004868 f1c0fc7f Ii;xF7
fdsubb f000586c f1c0fc7f Ii;bF7
fdsubd f000546c f1c0fc7f Ii;FF7
fdsubl f000406c f1c0fc7f Ii;lF7
fdsubp f0004c6c f1c0fc7f Ii;pF7
fdsubs f000446c f1c0fc7f Ii;fF7
fdsubw f000506c f1c0fc7f Ii;wF7
fdsubx f000006c f1c0e07f IiF8F7
fdsubx f000486c f1c0fc7f Ii;xF7
ftanb f000580f f1c0fc7f Ii;bF7
ftand f000540f f1c0fc7f Ii;FF7
ftanl f000400f f1c0fc7f Ii;lF7
ftanp f0004c0f f1c0fc7f Ii;pF7
ftans f000440f f1c0fc7f Ii;fF7
ftanw f000500f f1c0fc7f Ii;wF7
ftanx f000000f f1c0e07f IiF8F7
ftanx f000480f f1c0fc7f Ii;xF7
ftanhb f0005809 f1c0fc7f Ii;bF7
ftanhd f0005409 f1c0fc7f Ii;FF7
ftanhl f0004009 f1c0fc7f Ii;lF7
ftanhp f0004c09 f1c0fc7f Ii;pF7
ftanhs f0004409 f1c0fc7f Ii;fF7
ftanhw f0005009 f1c0fc7f Ii;wF7
ftanhx f0000009 f1c0e07f IiF8F7
ftanhx f0004809 f1c0fc7f Ii;xF7
ftentoxb f0005812 f1c0fc7f Ii;bF7
ftentoxd f0005412 f1c0fc7f Ii;FF7
ftentoxl f0004012 f1c0fc7f Ii;lF7
ftentoxp f0004c12 f1c0fc7f Ii;pF7
ftentoxs f0004412 f1c0fc7f Ii;fF7
ftentoxw f0005012 f1c0fc7f Ii;wF7
ftentoxx f0000012 f1c0e07f IiF8F7
ftentoxx f0004812 f1c0fc7f Ii;xF7
ftrapeq f07c0001 f1ffffff Ii
ftrapf f07c0000 f1ffffff Ii
ftrapge f07c0013 f1ffffff Ii
ftrapgl f07c0016 f1ffffff Ii
ftrapgle f07c0017 f1ffffff Ii
ftrapgt f07c0012 f1ffffff Ii
ftraple f07c0015 f1ffffff Ii
ftraplt f07c0014 f1ffffff Ii
ftrapne f07c000e f1ffffff Ii
ftrapnge f07c001c f1ffffff Ii
ftrapngl f07c0019 f1ffffff Ii
ftrapngle f07c0018 f1ffffff Ii
ftrapngt f07c001d f1ffffff Ii
ftrapnle f07c001a f1ffffff Ii
ftrapnlt f07c001b f1ffffff Ii
ftrapoge f07c0003 f1ffffff Ii
ftrapogl f07c0006 f1ffffff Ii
ftrapogt f07c0002 f1ffffff Ii
ftrapole f07c0005 f1ffffff Ii
ftrapolt f07c0004 f1ffffff Ii
ftrapor f07c0007 f1ffffff Ii
ftrapseq f07c0011 f1ffffff Ii
ftrapsf f07c0010 f1ffffff Ii
ftrapsne f07c001e f1ffffff Ii
ftrapst f07c001f f1ffffff Ii
ftrapt f07c000f f1ffffff Ii
ftrapueq f07c0009 f1ffffff Ii
ftrapuge f07c000b f1ffffff Ii
ftrapugt f07c000a f1ffffff Ii
ftrapule f07c000d f1ffffff Ii
ftrapult f07c000c f1ffffff Ii
ftrapun f07c0008 f1ffffff Ii
ftrapeqw f07a0001 f1ffffff Ii^w
ftrapfw f07a0000 f1ffffff Ii^w
ftrapgew f07a0013 f1ffffff Ii^w
ftrapglw f07a0016 f1ffffff Ii^w
ftrapglew f07a0017 f1ffffff Ii^w
ftrapgtw f07a0012 f1ffffff Ii^w
ftraplew f07a0015 f1ffffff Ii^w
ftrapltw f07a0014 f1ffffff Ii^w
ftrapnew f07a000e f1ffffff Ii^w
ftrapngew f07a001c f1ffffff Ii^w
ftrapnglw f07a0019 f1ffffff Ii^w
ftrapnglew f07a0018 f1ffffff Ii^w
ftrapngtw f07a001d f1ffffff Ii^w
ftrapnlew f07a001a f1ffffff Ii^w
ftrapnltw f07a001b f1ffffff Ii^w
ftrapogew f07a0003 f1ffffff Ii^w
ftrapoglw f07a0006 f1ffffff Ii^w
ftrapogtw f07a0002 f1ffffff Ii^w
ftrapolew f07a0005 f1ffffff Ii^w
ftrapoltw f07a0004 f1ffffff Ii^w
ftraporw f07a0007 f1ffffff Ii^w
ftrapseqw f07a0011 f1ffffff Ii^w
ftrapsfw f07a0010 f1ffffff Ii^w
ftrapsnew f07a001e f1ffffff Ii^w
ftrapstw f07a001f f1ffffff Ii^w
ftraptw f07a000f f1ffffff Ii^w
ftrapueqw f07a0009 f1ffffff Ii^w
ftrapugew f07a000b f1ffffff Ii^w
ftrapugtw f07a000a f1ffffff Ii^w
ftrapulew f07a000d f1ffffff Ii^w
ftrapultw f07a000c f1ffffff Ii^w
ftrapunw f07a0008 f1ffffff Ii^w
ftrapeql f07b0001 f1ffffff Ii^l
ftrapfl f07b0000 f1ffffff Ii^l
ftrapgel f07b0013 f1ffffff Ii^l
ftrapgll f07b0016 f1ffffff Ii^l
ftrapglel f07b0017 f1ffffff Ii^l
ftrapgtl f07b0012 f1ffffff Ii^l
ftraplel f07b0015 f1ffffff Ii^l
ftrapltl f07b0014 f1ffffff Ii^l
ftrapnel f07b000e f1ffffff Ii^l
ftrapngel f07b001c f1ffffff Ii^l
ftrapngll f07b0019 f1ffffff Ii^l
ftrapnglel f07b0018 f1ffffff Ii^l
ftrapngtl f07b001d f1ffffff Ii^l
ftrapnlel f07b001a f1ffffff Ii^l
ftrapnltl f07b001b f1ffffff Ii^l
ftrapogel f07b0003 f1ffffff Ii^l
ftrapogll f07b0006 f1ffffff Ii^l
ftrapogtl f07b0002 f1ffffff Ii^l
ftrapolel f07b0005 f1ffffff Ii^l
ftrapoltl f07b0004 f1ffffff Ii^l
ftraporl f07b0007 f1ffffff Ii^l
ftrapseql f07b0011 f1ffffff Ii^l
ftrapsfl f07b0010 f1ffffff Ii^l
ftrapsnel f07b001e f1ffffff Ii^l
ftrapstl f07b001f f1ffffff Ii^l
ftraptl f07b000f f1ffffff Ii^l
ftrapueql f07b0009 f1ffffff Ii^l
ftrapugel f07b000b f1ffffff Ii^l
ftrapugtl f07b000a f1ffffff Ii^l
ftrapulel f07b000d f1ffffff Ii^l
ftrapultl f07b000c f1ffffff Ii^l
ftrapunl f07b0008 f1ffffff Ii^l
ftstb f000583a f1c0fc7f Ii;b
ftstd f000543a f1c0fc7f Ii;F
ftstl f000403a f1c0fc7f Ii;l
ftstp f0004c3a f1c0fc7f Ii;p
ftsts f000443a f1c0fc7f Ii;f
ftstw f000503a f1c0fc7f Ii;w
ftstx f000003a f1c0e07f IiF8
ftstx f000483a f1c0fc7f Ii;x
ftwotoxb f0005811 f1c0fc7f Ii;bF7
ftwotoxd f0005411 f1c0fc7f Ii;FF7
ftwotoxl f0004011 f1c0fc7f Ii;lF7
ftwotoxp f0004c11 f1c0fc7f Ii;pF7
ftwotoxs f0004411 f1c0fc7f Ii;fF7
ftwotoxw f0005011 f1c0fc7f Ii;wF7
ftwotoxx f0000011 f1c0e07f IiF8F7
ftwotoxx f0004811 f1c0fc7f Ii;xF7
illegal 4afc ffff
jmp 4ec0 ffc0 !s
jra 6000 ff00 Bb
jra 4ec0 ffc0 !s
jsr 4e80 ffc0 !s
jbsr 6100 ff00 Bs
jbsr 4e80 ffc0 !s
lea 41c0 f1c0 !sAd
linkw 4e50 fff8 As#w
linkl 4808 fff8 As#l
link 4e50 fff8 As#W
link 4808 fff8 As#l
lslb e108 f1f8 QdDs
lslb e128 f1f8 DdDs
lslw e148 f1f8 QdDs
lslw e168 f1f8 DdDs
lslw e3c0 ffc0 ~s
lsll e188 f1f8 QdDs
lsll e1a8 f1f8 DdDs
lsrb e008 f1f8 QdDs
lsrb e028 f1f8 DdDs
lsrw e048 f1f8 QdDs
lsrw e068 f1f8 DdDs
lsrw e2c0 ffc0 ~s
lsrl e088 f1f8 QdDs
lsrl e0a8 f1f8 DdDs
moveal 2040 f1c0 *lAd
moveaw 3040 f1c0 *wAd
movec 4e7b ffff R1Jj
movec 4e7b ffff R1#j
movec 4e7a ffff JjR1
movec 4e7a ffff #jR1
movemw 4880 ffc0 Lw&s
movemw 48a0 fff8 lw-s
movemw 4880 ffc0 #w>s
movemw 4c80 ffc0 <sLw
movemw 4c80 ffc0 <s#w
moveml 48c0 ffc0 Lw&s
moveml 48e0 fff8 lw-s
moveml 48c0 ffc0 #w>s
moveml 4cc0 ffc0 <sLw
moveml 4cc0 ffc0 <s#w
movepw 0108 f1f8 dsDd
movepw 0188 f1f8 Ddds
movepl 0148 f1f8 dsDd
movepl 01c8 f1f8 Ddds
moveq 7000 f100 MsDd
moveq 7000 f100 #BDd
moveb 1000 f000 ;b$d
movew 3000 f000 *w%d
movew 40c0 ffc0 Ss$s
movew 42c0 ffc0 Cs$s
movew 44c0 ffc0 ;wCd
movew 46c0 ffc0 ;wSd
movel 7000 f100 MsDd
movel 2000 f000 *l%d
movel 4e60 fff8 AsUd
movel 4e68 fff8 UdAs
move 3000 f000 *w%d
move 40c0 ffc0 Ss$s
move 42c0 ffc0 Cs$s
move 44c0 ffc0 ;wCd
move 46c0 ffc0 ;wSd
move 4e60 fff8 AsUd
move 4e68 fff8 UdAs
movesb 0e000000 ffc00fff ~sR1
movesb 0e000800 ffc00fff R1~s
movesw 0e400000 ffc00fff ~sR1
movesw 0e400800 ffc00fff R1~s
movesl 0e800000 ffc00fff ~sR1
movesl 0e800800 ffc00fff R1~s
move16 f6208000 fff88fff +s+1
move16 f600 fff8 +s_L
move16 f608 fff8 _L+s
move16 f610 fff8 as_L
move16 f618 fff8 _Las
mulsw c1c0 f1c0 ;wDd
mulsl 4c000800 ffc08ff8 ;lD1
mulsl 4c000c00 ffc08ff8 ;lD3D1
muluw c0c0 f1c0 ;wDd
mulul 4c000000 ffc08ff8 ;lD1
mulul 4c000400 ffc08ff8 ;lD3D1
nbcd 4800 ffc0 $s
negb 4400 ffc0 $s
negw 4440 ffc0 $s
negl 4480 ffc0 $s
negxb 4000 ffc0 $s
negxw 4040 ffc0 $s
negxl 4080 ffc0 $s
nop 4e71 ffff
notb 4600 ffc0 $s
notw 4640 ffc0 $s
notl 4680 ffc0 $s
orib 0000 ffc0 #b$s
orib 003c ffff #bCs
oriw 0040 ffc0 #w$s
oriw 007c ffff #wSs
oril 0080 ffc0 #l$s
ori 003c ffff #bCs
ori 0040 ffc0 #w$s
ori 007c ffff #wSs
orb 0000 ffc0 #b$s
orb 003c ffff #bCs
orb 8000 f1c0 ;bDd
orb 8100 f1c0 Dd~s
orw 0040 ffc0 #w$s
orw 007c ffff #wSs
orw 8040 f1c0 ;wDd
orw 8140 f1c0 Dd~s
orl 0080 ffc0 #l$s
orl 8080 f1c0 ;lDd
orl 8180 f1c0 Dd~s
or 003c ffff #bCs
or 0040 ffc0 #w$s
or 007c ffff #wSs
or 8040 f1c0 ;wDd
or 8140 f1c0 Dd~s
pack 8140 f1f8 DsDd#w
pack 8148 f1f8 -s-d#w
pbac f087 ffbf Bc
pbacw f087 ffff BW
pbas f086 ffbf Bc
pbasw f086 ffff BW
pbbc f081 ffbf Bc
pbbcw f081 ffff BW
pbbs f080 ffbf Bc
pbbsw f080 ffff BW
pbcc f08f ffbf Bc
pbccw f08f ffff BW
pbcs f08e ffbf Bc
pbcsw f08e ffff BW
pbgc f08d ffbf Bc
pbgcw f08d ffff BW
pbgs f08c ffbf Bc
pbgsw f08c ffff BW
pbic f08b ffbf Bc
pbicw f08b ffff BW
pbis f08a ffbf Bc
pbisw f08a ffff BW
pblc f083 ffbf Bc
pblcw f083 ffff BW
pbls f082 ffbf Bc
pblsw f082 ffff BW
pbsc f085 ffbf Bc
pbscw f085 ffff BW
pbss f084 ffbf Bc
pbssw f084 ffff BW
pbwc f089 ffbf Bc
pbwcw f089 ffff BW
pbws f088 ffbf Bc
pbwsw f088 ffff BW
pdbac f0480007 fff8ffff DsBw
pdbas f0480006 fff8ffff DsBw
pdbbc f0480001 fff8ffff DsBw
pdbbs f0480000 fff8ffff DsBw
pdbcc f048000f fff8ffff DsBw
pdbcs f048000e fff8ffff DsBw
pdbgc f048000d fff8ffff DsBw
pdbgs f048000c fff8ffff DsBw
pdbic f048000b fff8ffff DsBw
pdbis f048000a fff8ffff DsBw
pdblc f0480003 fff8ffff DsBw
pdbls f0480002 fff8ffff DsBw
pdbsc f0480005 fff8ffff DsBw
pdbss f0480004 fff8ffff DsBw
pdbwc f0480009 fff8ffff DsBw
pdbws f0480008 fff8ffff DsBw
pea 4840 ffc0 !s
pflusha f518 fff8
pflusha f0002400 ffffffff
pflush f0003010 ffc0fe10 T3T9
pflush f0003810 ffc0fe10 T3T9&s
pflush f0003008 ffc0fe18 D3T9
pflush f0003808 ffc0fe18 D3T9&s
pflush f0003000 ffc0fe1e f3T9
pflush f0003800 ffc0fe1e f3T9&s
pflush f508 fff8 as
pflush f508 fff8 As
pflushan f510 fff8
pflushn f500 fff8 as
pflushn f500 fff8 As
pflushr f000a000 ffc0ffff |s
pflushs f0003410 fff8fe10 T3T9
pflushs f0003c10 fff8fe10 T3T9&s
pflushs f0003408 fff8fe18 D3T9
pflushs f0003c08 fff8fe18 D3T9&s
pflushs f0003400 fff8fe1e f3T9
pflushs f0003c00 fff8fe1e f3T9&s
ploadr f0002210 ffc0fff0 T3&s
ploadr f0002208 ffc0fff8 D3&s
ploadr f0002200 ffc0fffe f3&s
ploadw f0002010 ffc0fff0 T3&s
ploadw f0002008 ffc0fff8 D3&s
ploadw f0002000 ffc0fffe f3&s
pmove f0004000 ffc0ffff *l08
pmove f0005c00 ffc0ffff *w18
pmove f0004000 ffc0e3ff *b28
pmove f0004200 ffc0ffff 08%s
pmove f0005e00 ffc0ffff 18%s
pmove f0004200 ffc0e3ff 28%s
pmove f0004000 ffc0e3ff |sW8
pmove f0004200 ffc0e3ff W8~s
pmove f0006000 ffc0ffff *wY8
pmove f0006200 ffc0ffff Y8%s
pmove f0006600 ffc0ffff Z8%s
pmove f0006000 ffc0e3e3 *wX3
pmove f0006200 ffc0e3e3 X3%s
prestore f140 ffc0 <s
psave f100 ffc0 >s
psac f0400007 ffc0ffff $s
psas f0400006 ffc0ffff $s
psbc f0400001 ffc0ffff $s
psbs f0400000 ffc0ffff $s
pscc f040000f ffc0ffff $s
pscs f040000e ffc0ffff $s
psgc f040000d ffc0ffff $s
psgs f040000c ffc0ffff $s
psic f040000b ffc0ffff $s
psis f040000a ffc0ffff $s
pslc f0400003 ffc0ffff $s
psls f0400002 ffc0ffff $s
pssc f0400005 ffc0ffff $s
psss f0400004 ffc0ffff $s
pswc f0400009 ffc0ffff $s
psws f0400008 ffc0ffff $s
ptestr f0008210 ffc0e3f0 T3&st8
ptestr f0008310 ffc0e310 T3&st8A9
ptestr f0008208 ffc0e3f8 D3&st8
ptestr f0008308 ffc0e318 D3&st8A9
ptestr f0008200 ffc0e3fe f3&st8
ptestr f0008300 ffc0e31e f3&st8A9
ptestr f568 fff8 as
ptestw f0008010 ffc0e3f0 T3&st8
ptestw f0008110 ffc0e310 T3&st8A9
ptestw f0008008 ffc0e3f8 D3&st8
ptestw f0008108 ffc0e318 D3&st8A9
ptestw f0008000 ffc0e3fe f3&st8
ptestw f0008100 ffc0e31e f3&st8A9
ptestw f548 fff8 as
ptrapacw f07a0007 ffffffff #w
ptrapacl f07b0007 ffffffff #l
ptrapac f07c0007 ffffffff
ptrapasw f07a0006 ffffffff #w
ptrapasl f07b0006 ffffffff #l
ptrapas f07c0006 ffffffff
ptrapbcw f07a0001 ffffffff #w
ptrapbcl f07b0001 ffffffff #l
ptrapbc f07c0001 ffffffff
ptrapbsw f07a0000 ffffffff #w
ptrapbsl f07b0000 ffffffff #l
ptrapbs f07c0000 ffffffff
ptrapccw f07a000f ffffffff #w
ptrapccl f07b000f ffffffff #l
ptrapcc f07c000f ffffffff
ptrapcsw f07a000e ffffffff #w
ptrapcsl f07b000e ffffffff #l
ptrapcs f07c000e ffffffff
ptrapgcw f07a000d ffffffff #w
ptrapgcl f07b000d ffffffff #l
ptrapgc f07c000d ffffffff
ptrapgsw f07a000c ffffffff #w
ptrapgsl f07b000c ffffffff #l
ptrapgs f07c000c ffffffff
ptrapicw f07a000b ffffffff #w
ptrapicl f07b000b ffffffff #l
ptrapic f07c000b ffffffff
ptrapisw f07a000a ffffffff #w
ptrapisl f07b000a ffffffff #l
ptrapis f07c000a ffffffff
ptraplcw f07a0003 ffffffff #w
ptraplcl f07b0003 ffffffff #l
ptraplc f07c0003 ffffffff
ptraplsw f07a0002 ffffffff #w
ptraplsl f07b0002 ffffffff #l
ptrapls f07c0002 ffffffff
ptrapscw f07a0005 ffffffff #w
ptrapscl f07b0005 ffffffff #l
ptrapsc f07c0005 ffffffff
ptrapssw f07a0004 ffffffff #w
ptrapssl f07b0004 ffffffff #l
ptrapss f07c0004 ffffffff
ptrapwcw f07a0009 ffffffff #w
ptrapwcl f07b0009 ffffffff #l
ptrapwc f07c0009 ffffffff
ptrapwsw f07a0008 ffffffff #w
ptrapwsl f07b0008 ffffffff #l
ptrapws f07c0008 ffffffff
pvalid f0002800 ffc0ffff Vs&s
pvalid f0002c00 ffc0fff8 A3&s
reset 4e70 ffff
rolb e118 f1f8 QdDs
rolb e138 f1f8 DdDs
rolw e158 f1f8 QdDs
rolw e178 f1f8 DdDs
rolw e7c0 ffc0 ~s
roll e198 f1f8 QdDs
roll e1b8 f1f8 DdDs
rorb e018 f1f8 QdDs
rorb e038 f1f8 DdDs
rorw e058 f1f8 QdDs
rorw e078 f1f8 DdDs
rorw e6c0 ffc0 ~s
rorl e098 f1f8 QdDs
rorl e0b8 f1f8 DdDs
roxlb e110 f1f8 QdDs
roxlb e130 f1f8 DdDs
roxlw e150 f1f8 QdDs
roxlw e170 f1f8 DdDs
roxlw e5c0 ffc0 ~s
roxll e190 f1f8 QdDs
roxll e1b0 f1f8 DdDs
roxrb e010 f1f8 QdDs
roxrb e030 f1f8 DdDs
roxrw e050 f1f8 QdDs
roxrw e070 f1f8 DdDs
roxrw e4c0 ffc0 ~s
roxrl e090 f1f8 QdDs
roxrl e0b0 f1f8 DdDs
rtd 4e74 ffff #w
rte 4e73 ffff
rtr 4e77 ffff
rts 4e75 ffff
sbcd 8100 f1f8 DsDd
sbcd 8108 f1f8 -s-d
trapcc 54fc ffff
trapcs 55fc ffff
trapeq 57fc ffff
trapf 51fc ffff
trapge 5cfc ffff
trapgt 5efc ffff
traphi 52fc ffff
traple 5ffc ffff
trapls 53fc ffff
traplt 5dfc ffff
trapmi 5bfc ffff
trapne 56fc ffff
trappl 5afc ffff
trapt 50fc ffff
trapvc 58fc ffff
trapvs 59fc ffff
trapccw 54fa ffff #w
trapcsw 55fa ffff #w
trapeqw 57fa ffff #w
trapfw 51fa ffff #w
trapgew 5cfa ffff #w
trapgtw 5efa ffff #w
traphiw 52fa ffff #w
traplew 5ffa ffff #w
traplsw 53fa ffff #w
trapltw 5dfa ffff #w
trapmiw 5bfa ffff #w
trapnew 56fa ffff #w
trapplw 5afa ffff #w
traptw 50fa ffff #w
trapvcw 58fa ffff #w
trapvsw 59fa ffff #w
trapccl 54fb ffff #l
trapcsl 55fb ffff #l
trapeql 57fb ffff #l
trapfl 51fb ffff #l
trapgel 5cfb ffff #l
trapgtl 5efb ffff #l
traphil 52fb ffff #l
traplel 5ffb ffff #l
traplsl 53fb ffff #l
trapltl 5dfb ffff #l
trapmil 5bfb ffff #l
trapnel 56fb ffff #l
trappll 5afb ffff #l
traptl 50fb ffff #l
trapvcl 58fb ffff #l
trapvsl 59fb ffff #l
trapv 4e76 ffff
scc 54c0 ffc0 $s
scs 55c0 ffc0 $s
seq 57c0 ffc0 $s
sf 51c0 ffc0 $s
sge 5cc0 ffc0 $s
sgt 5ec0 ffc0 $s
shi 52c0 ffc0 $s
sle 5fc0 ffc0 $s
sls 53c0 ffc0 $s
slt 5dc0 ffc0 $s
smi 5bc0 ffc0 $s
sne 56c0 ffc0 $s
spl 5ac0 ffc0 $s
st 50c0 ffc0 $s
svc 58c0 ffc0 $s
svs 59c0 ffc0 $s
stop 4e72 ffff #w
subal 91c0 f1c0 *lAd
subaw 90c0 f1c0 *wAd
subib 0400 ffc0 #b$s
subiw 0440 ffc0 #w$s
subil 0480 ffc0 #l$s
subqb 5100 f1c0 Qd%s
subqw 5140 f1c0 Qd%s
subql 5180 f1c0 Qd%s
subb 5100 f1c0 Qd%s
subb 0400 ffc0 #b$s
subb 9000 f1c0 ;bDd
subb 9100 f1c0 Dd~s
subw 5140 f1c0 Qd%s
subw 0440 ffc0 #w$s
subw 90c0 f1c0 *wAd
subw 9040 f1c0 *wDd
subw 9140 f1c0 Dd~s
subl 5180 f1c0 Qd%s
subl 0480 ffc0 #l$s
subl 91c0 f1c0 *lAd
subl 9080 f1c0 *lDd
subl 9180 f1c0 Dd~s
subxb 9100 f1f8 DsDd
subxb 9108 f1f8 -s-d
subxw 9140 f1f8 DsDd
subxw 9148 f1f8 -s-d
subxl 9180 f1f8 DsDd
subxl 9188 f1f8 -s-d
swap 4840 fff8 Ds
swbeg 4afc ffff #w
swbegl 4afd ffff #l
tas 4ac0 ffc0 $s
trap 4e40 fff0 Ts
tstb 4a00 ffc0 ;b
tstb 4a00 ffc0 $b
tstw 4a40 ffc0 *w
tstw 4a40 ffc0 $w
tstl 4a80 ffc0 *l
tstl 4a80 ffc0 $l
unlk 4e58 fff8 As
unpk 8180 f1f8 DsDd#w
unpk 8188 f1f8 -s-d#w
'''
_BUCKETS = _table()
