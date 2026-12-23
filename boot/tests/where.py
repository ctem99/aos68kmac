"""The function an address lies in (tests/games.py, a failed run's evidence): the cartridge's by its symbols, the system's by the jump
tables of the libraries, devices and resources of a running system, read once while it runs, and by the RomTags of its ROM.
A name is given with the distance from its start, and none further than FAR. Stdlib only."""
import bisect, os, struct

FD = os.environ.get('AMIGA_FD', '/Volumes/osport/resources/os/src/amigaos/amiga-os-src-3.1/v40/fd')     # <name>_lib.fd: ##bias, then a function a line
FAR = 0x1000
# offsets of the structures of exec (NDK v40 include, offsetof by m68k-elf-gcc)
LISTS = {'LibList': 378, 'DeviceList': 350, 'ResourceList': 336}
LN_NAME, NEGSIZE = 10, 16
RT_MATCHWORD, RT_MATCHTAG, RT_NAME = 0x4AFC, 2, 14
ROM = 0xF80000, 0x80000


def functions(lib):
    """{offset: name} of the .fd file of a library ("graphics.library")"""
    path, out, at = os.path.join(FD, lib.split('.')[0] + '_lib.fd'), {-6: 'Open', -12: 'Close', -18: 'Expunge', -24: 'ExtFunc'}, 30
    if lib == 'exec.library': out = {}
    if not os.path.exists(path): return out
    for l in open(path, encoding='latin-1'):
        if l.startswith('##bias'): at = int(l.split()[1])
        elif '(' in l and l[0] not in '*#': out[-at] = l.split('(')[0].strip(); at += 6
    return out


def tables(read):
    """[[address, name]] of the system that runs; read(address, length) gives its memory"""
    long = lambda a: struct.unpack('>I', read(a, 4))[0]
    def text(a):
        t = b''
        while a and b'\0' not in t and len(t) < 64: t += read(a + len(t), 16)
        return t.split(b'\0')[0].decode('latin-1')
    out, exec_ = {}, long(4)
    for off in LISTS.values():
        node = long(exec_ + off)
        for _ in range(200):
            if not long(node): break                       # the list's tail
            name, neg = text(long(node + LN_NAME)), struct.unpack('>H', read(node + NEGSIZE, 2))[0]
            if off != LISTS['ResourceList'] and 0 < neg < 0x4000:
                fn, t = functions(name), read(node - neg, neg)
                for i in range(6, neg + 1, 6):
                    op, to = struct.unpack('>HI', t[neg - i:neg - i + 6])
                    if op == 0x4EF9: out.setdefault(to, '%s %s' % (name, fn.get(-i, -i)))     # JMP
            node = long(node)
    base, n = ROM
    rom = read(base, n)
    at = rom.find(b'\x4a\xfc')
    while at >= 0:
        if not at & 1 and struct.unpack('>I', rom[at + RT_MATCHTAG:at + RT_MATCHTAG + 4])[0] == base + at:
            p = struct.unpack('>I', rom[at + RT_NAME:at + RT_NAME + 4])[0] - base
            if 0 <= p < n: out.setdefault(base + at, 'module ' + rom[p:p + 64].split(b'\0')[0].decode('latin-1').strip())
        at = rom.find(b'\x4a\xfc', at + 2)
    return sorted([a, t] for a, t in out.items())


def name(pc, system, symbols):
    """the function pc lies in: system: tables(); symbols: {name: address} of the cartridge"""
    start = symbols['cart_start']                          # below it only constants: offsets, vectors, registers
    own = sorted((a, 'the cartridge\'s ' + n) for n, a in symbols.items() if start <= a < ROM[0])
    for t, last in ((own, ROM[0]), (system, 1 << 32)):
        i = bisect.bisect_right([a for a, _ in t], pc) - 1
        if i >= 0 and pc < last and pc - t[i][0] < FAR: return '%s + $%X' % (t[i][1], pc - t[i][0])
    return 'the program\'s' if pc < start else 'no name within $%X' % FAR
