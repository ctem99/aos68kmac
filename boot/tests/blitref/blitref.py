#!/usr/bin/env python3
"""blitref.py [--n N] [--seed S] [--minimig DIR]: the cartridge's blitter (cart/chip.c, compiled as the cartridge is)
against Minimig-AGA_MiSTer's (rtl/agnus_blitter*.v) in simulation.

Each blit runs three ways on the same 256 KB of chip RAM: Minimig's module in Verilator (top.sv, sim.cpp: every bus slot
free), the general loop (blit_gen) and blit_start with its fast paths, both on an emulated 68040 (unicorn). Memory, the
pointers and BZERO must agree, between general loop and fast paths also the dirty range. The blits: bench/blitpat.c's
cases, N random ones (shapes, shifts, masks, minterms, overlaps, fills, both directions, one in five with odd modulos) and N/2 random lines. Prints
the counts, the first cases that differ and the instructions a word of common shapes; exit status 1 on a difference.

Two things are set so that the two start alike: BLTBDAT is 0 for Minimig when B is read (its shifter takes a BLTBDAT
written before as the word before the first one; here, as in WinUAE blitter.cpp 2019, that word is 0), and A's and D's
pointers are not compared after a line. Needs verilator, unicorn (pip, in the Python that runs this) and m68k-elf-gcc;
unicorn has no MOVE16: M16_OFF is set (test blitcheck covers the MOVE16 rows). Output in out/blitref/."""
import argparse, collections, os, random, re, shutil, struct, subprocess, sys, zlib
from unicorn import Uc, UcError, UC_ARCH_M68K, UC_MODE_BIG_ENDIAN, UC_HOOK_CODE
from unicorn.m68k_const import UC_CPU_M68K_M68040, UC_M68K_REG_A7, UC_M68K_REG_D0, UC_M68K_REG_PC, UC_M68K_REG_SR

HERE = os.path.dirname(os.path.abspath(__file__))
BOOT = os.path.dirname(os.path.dirname(HERE))
OUT = os.path.join(BOOT, 'out', 'blitref')
MINIMIG = '/Volumes/osport/resources/tools/amiga/Minimig-AGA_MiSTer'
SZ = 262144
REGS = (0x40, 0x42, 0x44, 0x46, 0x74, 0x72, 0x70, 0x50, 0x52, 0x4c, 0x4e, 0x48, 0x4a, 0x54, 0x56, 0x64, 0x62, 0x60, 0x66, 0x5c, 0x5e)
HEAD = r"""
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned int u32; typedef short s16; typedef int s32;
#define CR(off)  (*(volatile u16 *)((u32)cw + (off)))
#define CRL(off) (*(volatile u32 *)((u32)cw + (off)))
#define CW(off) (cw[(off) >> 1])
#define CWL(off, v) do { u32 _v = (v); CW(off) = (u16)(_v >> 16); CW((off) + 2) = (u16)_v; } while (0)
#define M16_DEFINE
#include "move16.h"
volatile u16 *cw = (volatile u16 *)0x00DFF000; u32 chip_mask = 0x1FFFFE, blits_c; u16 intreq, dmacon = 0x200;
static u16 sr_raise(void) { return 0; }
static void sr_restore(u16 s) { (void)s; }
"""
TAIL = r"""
void init(void) { build_filltab(); }
static void even(void) { CWL(0x060, CRL(0x060) & 0xFFFEFFFEu); CWL(0x064, CRL(0x064) & 0xFFFEFFFEu); }   /* as blit_start */
void gen(void)
{
	struct bres o; u16 c0 = CR(0x40), c1 = CR(0x42);
	dr_n = 0; even();
	if (c1 & 1) { blit_line(c0, c1, CR(0x5c)); return; }
	blit_gen(c0, c1, CR(0x5c), CR(0x5e), &o);
	CWL(0x050, o.apt); CWL(0x04C, o.bpt); CWL(0x048, o.cpt); CWL(0x054, o.dpt); dmacon = o.zero ? 0x2000 : 0;
	if (o.dirty) dirty_add(o.dlo, o.dhi);
}
int kind(void)
{
	struct fplan p; struct bres o; u16 c0 = CR(0x40), c1 = CR(0x42);
	if (c1 & 1) return 4;
	even();
	return !fast_plan(c0, c1, CR(0x5c), CR(0x5e), &p, &o) ? 0 : p.fill + 1;
}
void run(void) { dr_n = 0; blit_start(CR(0x5c), CR(0x5e)); }
"""
KINDS = ('general loop', 'copies', 'D only', 'longs', 'lines')
# name: BLTCON0, BLTCON1, words, rows
SHAPES = {'cookie cut 32 x 16': (0x0FCA, 0, 32, 16), 'bob 2 x 8, shift': (0x3FCA, 0x3000, 2, 8), 'bob 3 x 16, shift': (0x7FCA, 0x7000, 3, 16),
          'bob 5 x 32, shift': (0x9FCA, 0x9000, 5, 32), 'A and C 1 x 8': (0x4BCA, 0, 1, 8), 'A and C 2 x 8': (0x4BCA, 0, 2, 8),
          'C, A held 20 x 64': (0x03CA, 0, 20, 64), 'shift 20 x 64': (0x19F0, 0, 20, 64), 'B and C 5 x 32': (0x57CA, 0x5000, 5, 32),
          'area fill 20 x 64': (0x09F0, 0x0012, 20, 64), 'A xor B 10 x 16': (0x0D3C, 0, 10, 16), 'A or C 3 x 16, shift': (0x5BFA, 0, 3, 16)}


def sh(*a, **k): subprocess.run(a, check=True, **k)


def build(mm):
    os.makedirs(OUT, exist_ok=True)
    rtl = [os.path.join(mm, 'rtl', 'agnus_blitter%s.v' % x) for x in ('', '_adrgen', '_barrelshifter', '_fill', '_minterm')]
    with open(os.path.join(OUT, 'verilator.log'), 'w') as log:
        sh('verilator', '--cc', '--exe', '--build', '--no-timing', '-j', '4', '-O3', '--public-flat-rw', '-Wno-fatal', '-Wno-lint', '--top-module', 'top',
           '-Mdir', os.path.join(OUT, 'sim'), '-CFLAGS', '-O2', '-LDFLAGS', '-lz', os.path.join(HERE, 'top.sv'), *rtl, os.path.join(HERE, 'sim.cpp'), stdout=log, stderr=log)
    s = open(os.path.join(BOOT, 'cart', 'chip.c')).read()
    a, b = s.index('/* ---------------- dirty ranges for the renderer'), s.index("/* Paula's audio channels: paula.c")
    c, o, e = (os.path.join(OUT, 'blit.' + x) for x in ('c', 'o', 'elf'))
    open(c, 'w').write(HEAD + s[a:b] + TAIL)
    sh('m68k-elf-gcc', '-mcpu=68040', '-O2', '-ffreestanding', '-fno-builtin', '-fno-tree-loop-distribute-patterns', '-fno-delete-null-pointer-checks',
       '-nostdlib', '-Wall', '-Wno-array-bounds', '-Wno-unused-function', '-Werror=sequence-point', '-I' + BOOT, '-c', c, '-o', o)
    lib = subprocess.run(['m68k-elf-gcc', '-mcpu=68040', '-print-libgcc-file-name'], capture_output=True, text=True, check=True).stdout.strip()
    sh('m68k-elf-ld', '-Ttext', '0x600000', '-e', 'init', '-o', e, o, lib, stderr=subprocess.DEVNULL)
    sh('m68k-elf-objcopy', '-O', 'binary', e, e + '.bin')


MT=[0xCA,0xF0,0xCC,0xAA,0xFC,0x3C,0x5A,0x0A,0xC0,0xA0,0xEA,0x6A,0x4A,0xFA,0x0C,0x30]
def case(R, lines):
    h=R.choice([1,1,2,3,5,8,13,16,33]); w=R.choice([1,1,2,2,3,4,5,6,7,9,16,20,21,40,64,65,127,128,130]); desc=R.random()<.45
    con0=R.randrange(16)<<12 if R.random()<.7 else 0; con0|=R.choice([0xF,0xF,0xF,0xD,0xD,0xB,0xB,0x9,0x5,0x7,0x3,0x1,0xA,0xC,0xE,8,0])<<8
    con0|=R.choice(MT) if R.random()<.6 else R.randrange(256)
    con1=(R.randrange(16)<<12 if R.random()<.7 else 0)|(2 if desc else 0)
    if R.random()<(.3 if desc else .08): con1|=R.choice([8,8,16,16,24])|R.choice([0,4])
    if lines:
        # graphics' Draw: A off the pointer (accumulator), C and D on the same plane
        dx,dy=R.randrange(1,200),R.randrange(0,200); a,b=max(dx,dy),min(dx,dy); h=R.randrange(1,a+2); w=2
        con0=R.randrange(16)<<12|0xB00|R.choice([0xCA,0x4A,0xCA,0x0A,0xEA,0xFA,R.randrange(256)])
        con1=R.randrange(16)<<12|R.randrange(8)<<2|1|R.choice([0,0,2]); e=4*b-2*a
        if e<0: con1|=0x40
        p=[e&0xFFFF,0,SZ // 2+R.randrange(-2000,2000)*2,0]; p[3]=p[2]; m=[4*(b-a),4*b,80,80]
        return [con0,con1,0xFFFF,0xFFFF,0x8000,R.choice([0xFFFF,R.randrange(65536)]),0]+sum([[x>>16,x&0xFFFF] for x in p],[])+[x&0xFFFF for x in m]+[h,w]
    mods=[R.choice([0,0,2,4,40,36,-2,2*R.randrange(-20,60)]) for _ in range(4)]
    p=[0x8000+2*R.randrange((SZ-0x10000)//2) for _ in range(4)]
    k=R.random()
    if k<.35: p[2]=p[3]; mods[2]=mods[3]                                  # C = D
    if .25<k<.5: mods[0]=mods[3]; p[0]=p[3]+2*R.randrange(-45,46)          # A over D
    if .45<k<.6: mods[1]=mods[3]; p[1]=p[3]+2*R.randrange(-45,46)          # B over D
    if .6<k<.65: p[R.randrange(3)]=p[3]+(-2 if desc else 2)*R.choice([w,w+1,1])*R.choice([1,-1])
    for i in range(4):                                                        # rows inside the memory
        st=2*w+mods[i]; ext=abs(st)*h+2*w+8
        if ext>0x7000: mods[i]=mods[i]%8*2//2*0
    if k<.35: mods[2]=mods[3]
    if R.random()<.2: mods=[m|R.choice([0,1]) for m in mods]                  # bit 0 is no part of a modulo
    fw,lw=[R.choice([0xFFFF,0xFFFF,R.randrange(65536)]) for _ in '12']
    return [con0,con1,fw,lw]+[R.choice([0xFFFF,0x8000,R.randrange(65536)]) for _ in range(3)]+sum([[x>>16,x&0xFFFF] for x in p],[])+[m&0xFFFF for m in mods]+[h,w]


def blitpat():
    """bench/blitpat.c's table: the offsets from the middle of the memory"""
    t = open(os.path.join(BOOT, 'bench', 'blitpat.c')).read()
    out = []
    for l in re.findall(r'^\t\{ (.*?) \},', t[t.index('ks[] = {'):t.index('#define NK')], re.M):
        c0, c1, a, b, c, d, am, bm, cm, dm, w, h, fw, lw = (int(x, 0) for x in l.split(',')[:-1])
        p = [SZ // 2 + x for x in (a, b, c, d)]
        out.append([c0, c1, fw, lw, 0xA5A5, 0x5A5A, 0x1234] + sum([[x >> 16, x & 0xFFFF] for x in p], []) + [m & 0xFFFF for m in (am, bm, cm, dm)] + [h, w])
    return out


class Cart:
    """the compiled blitter on unicorn's 68040"""
    def __init__(self, base):
        e = os.path.join(OUT, 'blit.elf')
        self.sym = {l.split()[2]: int(l.split()[0], 16) for l in subprocess.run(['m68k-elf-nm', e], capture_output=True, text=True, check=True).stdout.splitlines()}
        self.base, self.n = base, 0
        u = self.uc = Uc(UC_ARCH_M68K, UC_MODE_BIG_ENDIAN)
        u.ctl_set_cpu_model(UC_CPU_M68K_M68040)
        for a, n in ((0, 0x200000), (0x600000, 0x200000), (0xDFF000, 0x1000), (0xF7F000, 0x1000)): u.mem_map(a, n)
        u.mem_write(0x600000, open(e + '.bin', 'rb').read())
        u.mem_write(0xF7F140, b'\0\0\0\1')                   # move16.h M16_OFF
        self.call('init')

    def call(self, f, count=False):
        u, hk = self.uc, None
        u.reg_write(UC_M68K_REG_SR, 0x2700); u.reg_write(UC_M68K_REG_A7, 0x7F0000); u.mem_write(0x7F0000, struct.pack('>I', 0x7F8000))
        if count:
            u.ctl_flush_tb(); self.n = 0
            hk = u.hook_add(UC_HOOK_CODE, lambda *a: setattr(self, 'n', self.n + 1))
        try: u.emu_start(self.sym[f], 0x7F8000)
        except UcError as x: sys.exit('Not run: %s, %s at $%x' % (f, x, u.reg_read(UC_M68K_REG_PC)))
        if hk: u.hook_del(hk); u.ctl_flush_tb()
        return u.reg_read(UC_M68K_REG_D0)

    def regs(self, c):
        r = bytearray(0x80)
        for o, v in zip(REGS, c): struct.pack_into('>H', r, o, v)
        self.uc.mem_write(0xDFF000, bytes(r))

    def blit(self, c, f, count=False):
        """-> memory, its CRC, the four pointers, BZERO, the first dirty range"""
        u = self.uc
        u.mem_write(0, self.base); self.regs(c); self.call(f, count)
        g = u.mem_read(0xDFF000, 0x80); m = bytes(u.mem_read(0, SZ)); L = lambda s: struct.unpack('>I', u.mem_read(self.sym[s], 4))[0]
        return m, zlib.crc32(m), tuple(struct.unpack_from('>I', g, o)[0] for o in (0x50, 0x4c, 0x48, 0x54)), L('dmacon') >> 29 & 1, (L('dr_lo'), L('dr_hi')) if L('dr_n') else None


def compare(name, cs, seed):
    d = os.path.join(OUT, name); os.makedirs(d, exist_ok=True)
    R = random.Random(seed); b = bytearray(R.randbytes(SZ))
    for _ in range(40): a = R.randrange(SZ // 2048) * 2048; b[a:a + 2048] = bytes(2048)      # zeros for BZERO
    f = [os.path.join(d, x) for x in ('base', 'cases', 'out')]
    open(f[0], 'wb').write(b)
    open(f[1], 'wb').write(b''.join(struct.pack('>21H6x', *(c[:5] + [0] + c[6:] if c[0] & 0x400 and not c[1] & 1 else c)) for c in cs))
    sim = subprocess.Popen([os.path.join(OUT, 'sim', 'Vtop')] + f)
    cart, kinds, res, bad = Cart(bytes(b)), collections.Counter(), [], []
    for i, c in enumerate(cs):
        g, r = cart.blit(c, 'gen'), cart.blit(c, 'run')
        if g[1:] != r[1:]: bad.append(('fast path against general loop', i, next((a for a in range(SZ) if g[0][a] != r[0][a]), None)))
        cart.regs(c); kinds[KINDS[cart.call('kind')]] += 1
        res.append(g[1:])
    if sim.wait(): sys.exit('Not completed: the simulation')
    o = open(f[2], 'rb').read()
    for i, c in enumerate(cs):
        v, g, line = struct.unpack_from('<7I', o, 28 * i), res[i], c[1] & 1
        if v[0] != g[0]: bad.append(('memory, Minimig against general loop', i, None))
        elif any(v[1 + j] != g[1][j] & 0x1FFFFE for j in ((1, 2) if line else range(4))): bad.append(('pointers, Minimig against general loop', i, None))
        elif not line and v[5] != g[2]: bad.append(('BZERO, Minimig against general loop', i, None))
    print('%s: %d blits (%s), %d differ' % (name, len(cs), ', '.join('%s %d' % k for k in kinds.most_common()), len({i for _, i, _ in bad})))
    for w, i, at in bad[:8]: print('  %s: case %d%s: %s' % (w, i, '' if at is None else ' at $%x' % at, ' '.join('%04x' % x for x in cs[i])))
    return len(bad), cart


def main():
    ap = argparse.ArgumentParser(); ap.add_argument('--n', type=int, default=4000); ap.add_argument('--seed', type=int, default=1); ap.add_argument('--minimig', default=MINIMIG)
    a = ap.parse_args()
    if not shutil.which('verilator'): sys.exit('Not found: verilator')
    build(a.minimig)
    R = random.Random(a.seed)
    bad = compare('blitpat', blitpat(), a.seed)[0]
    bad += compare('random', [case(R, 0) for _ in range(a.n)], a.seed)[0]
    n, cart = compare('lines', [case(R, 1) for _ in range(a.n // 2)], a.seed)
    print('instructions a word, general loop and blit_start:')
    for name, (c0, c1, w, h) in SHAPES.items():
        p = [x + (2 * w * h if c1 & 2 else 0) for x in (0x9000, 0x12000, 0x1A000, 0x1A000)]
        c = [c0, c1, 0xFFFF, 0 if c0 >> 12 and w > 1 else 0xFFFF, 0xFFFF, 0x5555, 0] + sum([[x >> 16, x & 0xFFFF] for x in p], []) + [0, 0, 0, 0, h, w]
        cart.blit(c, 'gen', True); g = cart.n
        cart.blit(c, 'run', True); print('  %-24s %6.1f %6.1f' % (name, g / w / h, cart.n / w / h))
    sys.exit(1 if bad + n else 0)


if __name__ == '__main__': main()
