#!/usr/bin/env python3
"""chipref.py [--part sprites,paula,cia] [--n N] [--seed S] [--faults] [--minimig DIR]: the cartridge's sprites (cart/sprite.c),
Paula (cart/paula.c) and CIA timers and TOD (cart/vecs.c), compiled as the cartridge is and run on an emulated 68040 (machine68k),
against Minimig-AGA_MiSTer's in simulation (Verilator: denise.sv, paula.sv, cia.sv with their .cpp; the harness of the C code:
denise.c, paula.c, cia.c).

  sprites  N lines of sprites 0-7 at every resolution over one and two playfields: colour, priorities, attached pairs, CLXDAT with
           CLXCON and CLXCON2; N with sprite registers moved within the line; N/10 fields of 48 lines with the sprites' DMA
  paula    N/5 pieces of music by DMA and N/20 by hand: the samples in their order and time, volume, interrupts
  cia      N runs of 120 accesses: timers A and B (one-shot, continuous, the cascade), latches, ICR, TOD, alarm, the read latch

What the two do differently on purpose, or where Minimig differs from the Hardware Reference Manual, is taken out in the .cpp
files, each with its reason there. --faults: every fault of PARTS put into the cartridge's code in turn; its comparison must find
it. Prints the counts and the first cases that differ; exit status 1 on a difference, or on a fault not found. Needs verilator,
m68k-elf-gcc and machine68k (pip, in the Python that runs this). Output in out/chipref/."""
import argparse, bisect, collections, contextlib, io, os, random, shutil, struct, subprocess, sys
import machine68k

HERE = os.path.dirname(os.path.abspath(__file__))
BOOT = os.path.dirname(os.path.dirname(HERE))
OUT = os.path.join(BOOT, 'out', 'chipref')
MINIMIG = '/Volumes/osport/resources/tools/amiga/Minimig-AGA_MiSTer'
VERILATE = ('verilator', '--cc', '--exe', '--build', '--no-timing', '-j', '4', '-O3', '--public-flat-rw', '-Wno-fatal', '-Wno-lint', '--top-module', 'top',
            '-CFLAGS', '-O2', '-MAKEFLAGS', 'OPT_FAST=-O2')
GCC = ('m68k-elf-gcc', '-mcpu=68040', '-O2', '-ffreestanding', '-fno-builtin', '-fno-tree-loop-distribute-patterns', '-fno-delete-null-pointer-checks',
       '-nostdlib', '-Wall', '-Wno-array-bounds', '-Wno-unused-function', '-Werror=sequence-point')


def sh(*a, **k): subprocess.run(a, check=True, **k)


def words(v): return struct.pack('>%dH' % len(v), *v)


class Cart:
    """a part of the cartridge, compiled with its harness, on machine68k's 68040; 16 MB of plain memory"""
    IN, OUTP, STACK, END = 0x800000, 0xC00000, 0x7F0000, 0x7F8000

    def __init__(self, name, defs, tag=''):
        d = os.path.join(OUT, 'm68k'); os.makedirs(d, exist_ok=True)
        base = os.path.join(d, name + tag)
        lib = subprocess.run(['m68k-elf-gcc', '-mcpu=68040', '-print-libgcc-file-name'], capture_output=True, text=True, check=True).stdout.strip()
        sh(*GCC, '-I' + os.path.join(BOOT, 'cart'), '-I' + BOOT, *defs, '-c', os.path.join(HERE, name + '.c'), '-o', base + '.o')
        sh('m68k-elf-ld', '-Ttext', '0x600000', '-e', 'init', '-o', base + '.elf', base + '.o', lib, stderr=subprocess.DEVNULL)
        sh('m68k-elf-objcopy', '-O', 'binary', base + '.elf', base + '.bin')
        nm = subprocess.run(['m68k-elf-nm', base + '.elf'], capture_output=True, text=True, check=True).stdout
        self.sym = {l.split()[2]: int(l.split()[0], 16) for l in nm.splitlines() if len(l.split()) == 3}
        self.m = machine68k.Machine(machine68k.CPUType.M68040, 16384)
        self.end = self.m.create_execute_end('end'); self.done = False
        self.m.mem.w_block(0x600000, open(base + '.bin', 'rb').read())
        self.m.mem.w16(self.END, 0xA000 | self.m.traps.alloc(self.stop))          # where a call returns to
        self.call('init')

    def stop(self, op, pc):
        self.done = True
        return self.end

    def call(self, f, *args):
        cpu, mem = self.m.cpu, self.m.mem
        sp = self.STACK - 4 * len(args) - 4
        mem.w32(sp, self.END)
        for i, a in enumerate(args): mem.w32(sp + 4 + 4 * i, a)
        cpu.w_sr(0x2700); cpu.w_sp(sp); cpu.w_pc(self.sym[f])
        self.done = False
        for _ in range(4000):
            self.m.execute(10000000)
            if self.done: return
        sys.exit('Not completed: %s, at $%x' % (f, cpu.r_pc()))

    def batch(self, f, data, size, outsize):
        """the records of data, size bytes each, through f(in, out, n); -> outsize bytes for each"""
        per, out = min(0x400000 // size, 0x1F0000 // outsize), []
        for i in range(0, len(data) // size, per):
            n = min(per, len(data) // size - i)
            self.m.mem.w_block(self.IN, data[i * size:(i + n) * size])
            self.call(f, self.IN, self.OUTP, n)
            out.append(bytes(self.m.mem.r_block(self.OUTP, n * outsize)))
        return b''.join(out)


def verilate(name, mm, rtl):
    d = os.path.join(OUT, name)
    with open(d + '.log', 'w') as log:
        try: sh(*VERILATE, '-Mdir', d, os.path.join(HERE, name + '.sv'), *(os.path.join(mm, 'rtl', x + '.v') for x in rtl), os.path.join(HERE, name + '.cpp'), stdout=log, stderr=log)
        except subprocess.CalledProcessError: sys.exit('Not built: ' + d + '.log')


RAN = {}                                 # Minimig's answers: the same cases again (--faults) are not simulated again


def simulate(name, mode, data, tag):
    k = (name, mode, data)
    if k in RAN: return RAN[k]
    f = [os.path.join(OUT, '%s_%s_%d.%s' % (name, tag, os.getpid(), x)) for x in ('in', 'out')]
    open(f[0], 'wb').write(data)
    sh(os.path.join(OUT, name, 'Vtop'), mode, *f)
    r = open(f[1], 'rb').read()
    for x in f: os.remove(x)
    RAN[k] = r
    return r


def faulted(src, fault):
    """a file of cart/, with one replacement (old, new) made in it"""
    s = open(os.path.join(BOOT, 'cart', src)).read()
    if fault:
        if s.count(fault[0]) != 1: sys.exit('Not found once in cart/%s: %s' % (src, fault[0]))
        s = s.replace(*fault)
    return s


# ---------------------------------------------------------------- sprites, priorities, collisions

LINE, FIELD, LINES = 464, 32 + 48 + 48 * 34 + 160 + 4096, 48


def con2(R): return R.choice([0, 0x24, 0x12, 0x40, 0x64, R.randrange(128), R.randrange(128)]) if R.random() < .9 else R.randrange(5) | R.randrange(5) << 3


def clxcon(R, aga):
    a, b = R.randrange(65536), R.randrange(256) if aga else 0
    k = R.random()
    if k < .3: a &= 0xF000; b &= 3                                        # no plane enabled
    elif k < .7: a &= 0xF000 | (lambda m: m << 6 | m)(1 << R.randrange(6) | 1 << R.randrange(6)); b &= R.choice([0, 0x41, 0x82])
    return a, b


def pixels(R, n, top):
    """playfield pixels: runs of random length, many of them 0"""
    v = bytearray()
    while len(v) < n:
        c, k = R.choice([0, 0, R.randrange(top), 1 << R.randrange(top.bit_length() - 1)]), R.choice([1, 2, 3, 8, 20])
        v += bytes([c]) * k if R.random() < .7 else R.randbytes(k).translate(bytes(i % top for i in range(256)))
    return bytes(v[:n])


def data16(R): return R.choice([0xFFFF, 0, R.randrange(65536), R.randrange(65536), 0x8001, R.randrange(65536) & R.randrange(65536)])


def line_case(R, moves):
    aga = R.random() < .5
    flags = 3 if aga else R.randrange(2)
    res = R.randrange(3 if aga else 2)
    spres = R.choice([0, 1] + [2] * (res >= 1) + [3] * (res == 2)) if aga else 0
    unit, dpf = 4 >> res, R.random() < .4
    sscan = aga and R.random() < .15
    if sscan and res == 2: sscan = 0
    X0, wl = R.randrange(0x60, 0x180), R.randrange(16, (320 >> res) + 1)
    if sscan: wl = min(wl, 180)                                            # both of a sprite's places seen: sprite.c, the head
    if X0 + wl > 0x1C0: X0 = 0x1C0 - wl
    w = wl << res
    strt, stop, op, g0, g1 = X0, X0 + wl, 0, 0, 0
    if wl > 40 and R.random() < .15:                                      # a window whose stop lies left of its start
        a, b = sorted(R.sample(range(1, wl), 2))
        strt, stop, op, g0, g1 = X0 + b, X0 + a, 1, a << res, b << res
    cx = clxcon(R, aga)
    c = [flags, res, spres, con2(R), R.randrange(65536) if aga else 0x11, *cx, int(dpf), X0, w, g0, g1, strt, stop, op, 0, R.randrange(256) | R.randrange(256), 0x8000 if sscan else 0, 0, 0]
    spr, base = [], X0 + R.randrange(-20, wl)
    for n in range(8):
        h = max(0, min(0x1BF, (base + R.randrange(-20, 21)) if R.random() < .7 else X0 + R.randrange(-70, wl + 10)))
        ctl = h & 1 | (0x80 if R.random() < .4 and (n & 1 or aga) else 0) | R.randrange(256) << 8
        if aga: ctl |= {4: 0, 2: R.choice([0, 0x10]), 1: R.choice([0, 0x10, 0x08, 0x18])}[unit]
        wb = R.choice([2, 2, 4, 8]) if aga else 2
        d = [data16(R) for _ in range(8)]
        spr += [R.randrange(256) << 8 | h >> 1 & 255, ctl, wb] + [d[i] if 2 * (i & 3) < wb else 0 for i in range(8)]
    mv, at = [], [(spr[11 * n] & 255) << 1 | spr[11 * n + 1] & 1 for n in range(8)]
    if moves:
        p, focus = X0 - 40 + R.randrange(30), R.sample(range(8), R.choice([1, 2, 4]))
        for _ in range(R.randrange(1, 13)):
            n = R.choice(focus); s = spr[11 * n:11 * n + 11]; r = R.choice([0, 0, 0, 2, 4, 4, 6]); near = p + R.randrange(-4, 40)
            near = max(0, min(0x1BF, near))
            v = {0: R.randrange(256) << 8 | near >> 1 & 255, 2: R.randrange(256) << 8 | near & 1 | s[1] & 0x98}.get(r, R.randrange(65536))
            if p < 4 or p >= X0 + wl: break
            at[n] = (at[n] & 1 | (v & 255) << 1) if r == 0 else (at[n] & ~1 | v & 1) if r == 2 else at[n]
            if r >= 4 and at[n] == p and s[1] & 0x18: continue               # a race within a quarter of a pixel, which no paper decides
            mv += [0x140 + 8 * n + r, v, p]
            p += R.choice([8, 8, 8, 10, 16, 32, R.randrange(4, 60)])
        c[15] = len(mv) // 3
        for n in range(8):                                                # a move writes 16 bits: FMODE's wide ones are the DMA's
            spr[11 * n + 2] = 2
            for k in (4, 5, 6, 8, 9, 10): spr[11 * n + k] = 0
    px = pixels(R, w, 256 if aga else 64)
    return words(c + spr + (mv + [0] * 36)[:36]) + words(px + bytes(320 - w))


def field_case(R, late=1):
    aga = R.random() < .5
    flags = 3 if aga else R.randrange(2)
    fm = R.choice([0, 4, 8, 12]) if aga else 0
    sscan = aga and R.random() < .25
    if sscan: fm |= 0x8000
    fw = {0: 1, 12: 4}.get(fm & 12, 2)
    vbe = R.choice([25, 25, 20] + [R.randrange(10, 40)] * bool(flags))
    y0, X0 = vbe - 2, R.randrange(0x75, 0xA0)
    c = [flags, fm, 0, con2(R), R.randrange(65536) if aga else 0x11, *clxcon(R, aga), int(R.random() < .4), y0, vbe, R.randrange(256) if R.random() < .3 else 0, X0]
    mem, spr = [R.randrange(65536) for _ in range(4096)], []

    def h():
        while 1:
            v = R.randrange(0x75, X0 + 170)
            if not sscan or (v & 255) >= 0x75: return v

    def posctl(n, y, z, x):
        ecs9 = R.randrange(4) << 5 if R.random() < .04 else 0
        p = (y & 255) << 8 | x >> 1 & 255
        if sscan and R.random() < .5: p ^= 0x80
        return p, (z & 255) << 8 | (y >> 8 & 1) << 2 | (z >> 8 & 1) << 1 | x & 1 | ecs9 | (0x80 if R.random() < .3 and (n & 1 or aga) else 0)

    for n in range(8):
        a = n * 512 + 4 * R.randrange(16); y = vbe + R.choice([0, 1, 1, 2, R.randrange(20)]); q = a
        for _ in range(R.randrange(1, 5)):                                # the list: position and control, the lines, the next one
            z = y + R.choice([0, 1, 2, R.randrange(1, 14)])
            if R.random() < .05: z = y - R.randrange(3)
            if q + 2 * fw + 2 * fw * max(0, z - y) > (n + 1) * 512 - 16: break
            mem[q], mem[q + fw] = posctl(n, y, z, h()); q += 2 * fw * (1 + max(0, z - y))
            y = z + R.choice([0, 1, 1, 2, R.randrange(1, 9)])
        if R.random() < .9: mem[q] = mem[q + fw] = 0
        p = posctl(n, R.randrange(y0 - 3, y0 + 40), R.randrange(y0, y0 + 44), h())
        spr += [0, 2 * a, *p, data16(R), data16(R)]
    lines, on, p_on = [], R.random() < .9, R.choice([0, 0, 0, .1])
    for y in range(LINES):
        if R.random() < p_on: on = not on
        ev = []
        if late and R.random() < .12:                                              # the copper: in front of the sprites' slots, behind them
            for t in sorted(R.sample(range(6, 0x2C, 4), R.randrange(1, 4))):
                n = R.randrange(8); r = R.choice([0x120 + 4 * n + 2, 0x140 + 8 * n, 0x142 + 8 * n, 0x144 + 8 * n, 0x146 + 8 * n])
                q = posctl(n, y0 + y + R.randrange(-2, 6), y0 + y + R.randrange(-1, 12), h())
                ev.append((r, 2 * (n * 512 + 4 * R.randrange(16)) if r < 0x140 else q[0] if not r & 6 else q[1] if r & 6 == 2 else R.randrange(65536), t, 0))
        if late and R.random() < .15:
            for t in sorted(R.sample(range(0x74, 0x140, 8), R.randrange(1, 5))):
                n = R.randrange(8); r = R.choice([0x120 + 4 * n + 2, 0x140 + 8 * n, 0x142 + 8 * n, 0x144 + 8 * n, 0x146 + 8 * n])
                q = posctl(n, y0 + y + R.randrange(-2, 6), y0 + y + R.randrange(-1, 12), h())
                ev.append((r, 2 * (n * 512 + 4 * R.randrange(16)) if r < 0x140 else q[0] if not r & 6 else q[1] if r & 6 == 2 else R.randrange(65536), t, 1 if r < 0x140 else 2))
        if fm & 12: ev = [e for e in ev if e[0] < 0x140 or e[0] & 6 < 4]    # a move writes 16 bits of a wide register: line cases
        ev = ev[:8]
        lines += [int(on), len(ev)] + sum(map(list, ev), []) + [0] * (32 - 4 * len(ev))
    if flags == 1: mem = [v & ~0x10 for v in mem]                         # 70 ns positions of an ECS Denise, which Minimig has not: WinUAE's shrtest
    return words(c + [0] * (32 - len(c)) + spr + lines) + words(pixels(R, 160, 256 if aga else 64)) + words(mem)


def denise_compare(kind, name, cases, cart):
    """-> number of lines that differ"""
    rec, res, lines, w = (LINE * 2, 322 * 2, 1, 320) if kind == 'line' else (FIELD * 2, 161 * 2 * LINES, LINES, 160)
    data = b''.join(cases)
    a, b = simulate('denise', kind, data, name), cart.batch(kind, data, rec, res)
    hd, n, bad, shown, paper, part, same, moved, why = 2 if kind == 'line' else 1, 0, [], 0, 0, 0, 0, 0, collections.Counter()
    ls = (hd + w) * 2
    for i in range(0, len(a), ls):
        n += 1
        x, y = struct.unpack_from('>%dH' % (hd + w), a, i), struct.unpack_from('>%dH' % (hd + w), b, i)
        shown += sum(v >> 8 & 1 for v in x[hd:]); paper += sum(v >> 9 & 1 for v in x[hd:])
        if x == y: continue
        fine = [j for j in range(w) if x[hd + j] & 0x400]
        if x[hd] & 0x800: moved += 1; continue
        k = [j for j in range(w) if x[hd + j] & 0x5FF != y[hd + j]]
        if fine:
            part += len(fine); same += sum(x[hd + j] & 0x1FF == y[hd + j] for j in fine)
            k = [j for j in k if not x[hd + j] & 0x400]
            if not k: continue
        if k: why['pixels'] += 1; bad.append((i // ls, 'pixel %d: $%03x for $%03x, %d differ' % (k[0], y[hd + k[0]], x[hd + k[0]] & 0x5FF, len(k))))
        elif x[:hd] != y[:hd]: why['CLXDAT'] += 1; bad.append((i // ls, 'CLXDAT ' + ' '.join('$%04x for $%04x' % z for z in zip(y[:hd], x[:hd]))))
    print('%s: %d cases, %d lines, %d sprite pixels; %d lines differ%s; %d pixels by the manual against Minimig, %d parted (%d of them the same), %d lines left out' % (
        name, len(cases), n, shown, len(bad), ' (%s)' % ', '.join('%s %d' % v for v in why.items()) if why else '', paper, part, same, moved))
    for i, t in bad[:6]:
        c = struct.unpack('>464H', cases[i][:928]) if kind == 'line' else struct.unpack('>32H', cases[i // LINES][:64])
        print('  case %d%s: %s; %s' % (i // lines, ', line %d' % (i % lines) if lines > 1 else '', t, ' '.join('%x' % v for v in c[:20])))
    return len(bad)


def part_cart(name, src, fault=None, tag='', parts=()):
    """the harness name.c on cart/src, or on the parts of it (from, up to), as the macro NAME_C or SRC_C"""
    os.makedirs(os.path.join(OUT, 'm68k'), exist_ok=True)
    f, s = os.path.join(OUT, 'm68k', (name if parts else src[:-2]) + tag + '_part.c'), faulted(src, fault)
    if parts:
        for a, b in parts:
            if s.count(a) != 1 or b not in s[s.index(a):]: sys.exit('Not found once in cart/%s: %s' % (src, a))
        s = ''.join(s[s.index(a):s.index(b, s.index(a))] for a, b in parts)
    open(f, 'w').write(s)
    return Cart(name, ['-D%s_C="%s"' % ((name if parts else src[:-2]).upper(), f)], tag)


# ---------------------------------------------------------------- Paula's channels

PLAY, EVENTS, PMEM, OUTS = 16 + 40 * 3 + 2048, 40, 2048, 1024                # words a case; its events and chip RAM (words); output samples


def cps(ntsc): return (3579545 if ntsc else 3546895) / 22254.5            # colour clocks an output sample


def volume(v): return min(v & 127, 64)


def play_case(R, manual=0):
    """a channel by DMA (length, period, volume and buffer changed on the way, the DMA off and on), or word by word from its interrupt"""
    ntsc, c = R.randrange(2), R.randrange(4)
    k, n = cps(ntsc), R.randrange(300, OUTS + 1)
    per = R.choice([130, R.randrange(130, 200), R.randrange(130, 500), R.randrange(400, 1200), R.randrange(1000, 6000), R.choice([0, 65535, 20000])] if not manual else [R.randrange(200, 500), R.randrange(400, 1200)])
    vol = lambda: R.choice([64, 64, 127, 65, 0, R.randrange(65), R.randrange(65536)])
    mem = [R.choice([R.randrange(65536), 0x7F80, 0x8000]) if R.random() < .95 else 0 for _ in range(PMEM)]
    v0, length = vol(), R.choice([1, 2, 3, R.randrange(2, 30), R.randrange(2, 200), R.randrange(30, 500)])
    lc, ev = 2 * R.randrange(PMEM - 1 - length), []
    delay = 0
    if manual:
        delay = R.randrange(0, max(1, int(2 * per / k / 2) - 1)); ev.append((2, 10, mem[0]))
        mem = [mem[i] if i else mem[0] for i in range(PMEM)]
        if v0 & 127 == 0: v0 = 64
    else:
        i, p, hold = R.randrange(6), per or 65536, 0; on, lag = i, 0                    # hold: how long a word of the period before lasts
        ev.append((i, 0x96, 1)); left, nxt, since = length * 2 * p, length, 0
        delay = R.randrange(3)
        while len(ev) < EVENTS - 3:                                       # steps of output samples, the buffer's rest known (colour clocks)
            st = R.choice([1, 2, 5, 20, 60, 100]); i += st
            if i >= n - 4: break
            left -= st * k; since += st * k
            while left <= 0: left += nxt * 2 * p; since = nxt * 2 * p - left
            r = R.random()
            if r < .15: ev.append((i, 8, vol()))
            elif r < .25 and not ev[-1][1] == 6 and i - on > (2 * p + 900) / k:                          # the period: the word in hand's rest follows it
                q = R.choice([130, R.randrange(130, 400), R.randrange(400, 3000)]); ev.append((i, 6, q)); hold = max(hold, i * k + p); lag += p; left = left / p * q; p = q; since = 0
            elif r < .45 and since > 900 + lag and left > 6 * p + 700 + lag:          # a new buffer, far from where either side takes it
                nxt = R.choice([1, 2, R.randrange(2, 60), R.randrange(2, 400)]); ev += [(i, 2, 2 * R.randrange(PMEM - 1 - nxt)), (i, 4, nxt)]; since = 0
            elif r < .5:
                ev.append((i, 0x96, 0)); i = int((max(hold, i * k) + 2.2 * p + 900) / k) + 3
                if i >= n - 4: break
                ev.append((i, 0x96, 1)); left, since, on, lag = nxt * 2 * p, 0, i, 0
    c = [c, manual, n, len(ev), delay, per, v0, lc, length, R.randrange(454), ntsc, R.choice([1, 1, 7, 48]) if not manual else R.choice([1, 48]), R.randrange(2), 0, 0, 0]
    return words(c + sum(map(list, ev), []) + [0] * (3 * (EVENTS - len(ev))) + mem)


def play_check(case, sim, out):
    """sim: (clocks, bytes, interrupts) of Minimig's channel; out: the cartridge's samples and interrupts -> None or what differs.
    The channel begins up to three lines later than the cartridge's, which begins at once, and takes a new period at the
    next sample, not in the one in hand: its place against the cartridge's (D) is looked for at each start and period."""
    c = struct.unpack('>%dH' % PLAY, case); n, k = c[2], cps(c[10]); ev = [c[16 + 3 * i:19 + 3 * i] for i in range(c[3])]
    t, b, irq = sim
    vols, v, per, seg = [], c[6], c[5] or 65536, []
    cur = None
    j = 0
    for i in range(n):
        while j < len(ev) and ev[j][0] <= i:
            _, r, x = ev[j]; j += 1
            if r == 8: v = x
            elif r == 6:
                q = x or 65536
                if cur: seg.append((*cur, i)); cur = [i, per, q, 0]
                per = q
            elif r == 0x96:
                if cur: seg.append((*cur, i))
                cur = [i, per, per, 1] if x else None
            elif r == 10: cur = [i, per, per, 1]
        vols.append(volume(v))
    if cur: seg.append((*cur, n))
    his = [x + 0.0 for x in irq]; mine = [x * k for x in out[OUTS + 2:OUTS + 2 + min(out[OUTS], 62)]]
    places = [0]
    for z, (i0, p0, p1, start, i1) in enumerate(seg):
        lo, hi = (0, 1800) if start else (min(places) * p1 / p0 - max(p0, p1) - 60, max(places) * p1 / p0 + max(p0, p1) + 60)
        if c[1]: lo, hi = -40000, 1800                                    # by hand the cartridge plays from a queue
        # by hand from the first sound; after a change of the period from the next sample on
        first = next((i for i in range(i0, i1) if out[i]), i1) if c[1] else i0 if start else i0 + int(max(p0, p1) / k) + 2
        far, places, dd, end = first - 1, [], lo, i1 * k - 200            # end: what ends the part reaches the cartridge first
        while dd <= hi:
            for i in range(first, i1):
                a = i * k + dd
                if a > end: i = i1; break
                if vols[i]:
                    tol = 30 + (i - i0) * p1 / 65536                      # the step's 16 bits of fraction
                    x, y = bisect.bisect_right(t, a - tol) - 1, bisect.bisect_right(t, a + tol)
                    if not any(b[m] * vols[i] == out[i] for m in range(max(x, 0), max(y, 1))): break
                elif out[i]: break
            else: i = i1
            if i >= i1:
                places.append(dd)
                if c[1]: break
            far = max(far, i); dd += 40
        if not places: return 'sample %d (part %d from %d, period %d, after %d): %d for volume %d' % (far, z, i0, p1, p0, out[far], vols[far])
        # the interrupts: Minimig's at the last word's begin, the cartridge's at its end, two samples later
        if not c[1] and c[11] == 1 and c[8] * 2 * p1 > (c[4] + 4) * k + 700 and not any(e[1] == 4 for e in ev):
            a0, a1 = i0 * k + 4 * max(p0, p1) + 1000, i1 * k - 4 * p1 - 1000
            if out[OUTS] >= 62: a1 = min(a1, mine[-1] - 1)                # no more are recorded
            def alone(D):
                h = [x - D + 2 * p1 for x in his]
                return next((x / k for u, v in ((mine, h), (h, mine)) for x in u if a0 < x < a1 and not any(abs(x - y) < 3 * k for y in v)), None)
            w = [alone(D) for D in places]
            if None not in w: return 'interrupt at sample %.1f alone, period %d' % (w[0], p1)
            places = [D for D, x in zip(places, w) if x is None]
    if c[1] and not -2 <= out[OUTS] - len(irq) <= min(21280 // c[5] + 4, 200) + c[11] * k / 2 / c[5] + 2:     # the queue holds that many words
        return '%d interrupts for %d' % (out[OUTS], len(irq))


def play_compare(name, cases, cart):
    data = b''.join(cases)
    a, b, p, bad, high, shown = simulate('paula', 'play', data, name), cart.batch('play', data, 2 * PLAY, 2 * (OUTS + 64)), 0, [], 0, 0
    for i, case in enumerate(cases):
        n, = struct.unpack_from('>I', a, p); p += 4
        z = struct.unpack_from('>' + 'IBb' * n, a, p); p += 6 * n
        m, = struct.unpack_from('>I', a, p); irq = struct.unpack_from('>%dI' % m, a, p + 4); p += 4 + 4 * m
        off, = struct.unpack_from('>I', a, p); p += 4; high += off
        o = struct.unpack_from('>%dh' % (OUTS + 64), b, i * 2 * (OUTS + 64)); shown += sum(map(bool, o[:OUTS]))
        w = play_check(case, (z[0::3], z[2::3], irq), o)
        if w: bad.append((i, w))
    print('%s: %d cases, %d samples heard; %d cases differ; Minimig\'s mixer off sample x volume at %d clocks' % (name, len(cases), shown, len(bad), high))
    for i, w in bad[:6]: print('  case %d: %s; %s' % (i, w, ' '.join('%x' % v for v in struct.unpack('>13H', cases[i][:26]))))
    return len(bad)


# ---------------------------------------------------------------- the CIAs' timers, time of day, interrupt control

CIA_EV, CIA = 120, 8 + 5 * 120
CIA_PARTS = (('/* ---- virtual CIA v0 ----', 'void vecs_render(void);'), ('#define CIA_STEP', '/* A CIA-page or custom-page read on VBR 0'))


def cia_case(R):
    """120 events (E-clocks and lines gone by, 1 read or 2 write or 0 a tick alone, register, byte)"""
    b, rmode, ntsc = R.randrange(2), R.randrange(2), R.randrange(2)
    casc = R.random() < .25; small = casc or R.random() < .4                        # casc: timer B on timer A's underflows, both short
    cr, held, todo, ev = [0, 0], 0, [], []
    lat = lambda t: R.randrange(1, 7) if casc and t else R.randrange(1, 100) if casc else R.choice([R.randrange(1, 20), R.randrange(1, 300), R.randrange(200, 3000)] if small else [R.randrange(1, 400), R.randrange(1000, 30000), 0xFFFF, 0x100, R.randrange(65536)])
    span = lambda: (R.choice([0, 1, R.randrange(60), 181, R.randrange(170, 200), R.randrange(1500)] + [R.randrange(8193)] * (not small)), R.choice([0, 0, 1, R.randrange(5), R.randrange(300)]))
    count = R.choice([R.randrange(1 << 24), R.randrange(1 << 12) << 12 | R.randrange(0xF00, 0x1000), 0xFFFFFF - R.randrange(200), R.randrange(1 << 16) << 8 | R.randrange(200, 256)])
    todo += [(2, 15, 0x80)] + [(2, r, (count + R.choice([1, 2, 5, 100, 300]) & 0xFFFFFF) >> 8 * (r - 8) & 255) for r in R.sample((8, 9, 10), 3)] + [(2, 15, 0)]
    todo += [(2, 13, 0x80 | R.randrange(32))] + [(2, r, count >> 8 * (r - 8) & 255) for r in (10, 9, 8)]
    while len(ev) < CIA_EV:
        d, n = span()
        if todo:
            if len(ev) < 14: d = n = 0
            elif todo[0][1] in (8, 9, 10): d, n = R.choice([0, 100, 181]), R.choice([0, 1, 3])
            ev.append((d, n, *todo.pop(0))); continue
        k, t = R.random(), R.randrange(2)
        if k < .2: ev.append((d, n, 0, 0, 0))
        elif k < .45: v = R.choice([4, 5]) + 2 * t; ev += [(d, n, 1, v, 0), (0, 0, 1, v ^ 1, 0)]
        elif k < .53: ev.append((d, n, 1, 14 + t, 0))
        elif k < .63: ev.append((d, n, 1, 13, 0))
        elif k < .66: ev.append((d, n, 2, 13, R.choice([0x80, 0]) | R.randrange(32)))
        elif k < .74: v = lat(t); ev.append((d, n, 2, 4 + 2 * t, v & 255)); ev += [(R.choice([0, 0, d]), 0, 2, 5 + 2 * t, v >> 8)] * (R.random() < .8)
        elif k < .9:                                                      # a control register; another INMODE, and one-shot, with the timer loaded: at 0 the port's underflow is told already
            mode = cr[t] & 0x60
            if casc: mode = 0x40 * t
            elif R.random() < .4: mode = R.choice([0, 0, 0x20]) if not t else R.choice([0, 0x40, 0x40, 0x60, 0x20])
            v = mode | R.choice([0, 1, 1, 1]) | R.choice([0, 0, 8]) | (cr[t] & 0x80 if t else 0)
            if (v ^ cr[t]) & 0x60 or v & ~cr[t] & 8 or R.random() < .2: v |= 0x10
            cr[t] = v & ~0x10; ev.append((d, n, 2, 14 + t, v))
        elif not rmode or k < .95: todo += [(1, 10, 0), (1, 9, 0), (1, 8, 0)]       # the time of day read; written; a new alarm
        else:
            v = R.randrange(1 << 24) if R.random() < .5 else None
            w = [(2, r, (R.randrange(256) if v is None else v >> 8 * (r - 8)) & 255) for r in (10, 9, 8)]
            todo += w if R.random() < .5 else [(2, 15, cr[1] | 0x80)] + R.sample(w, R.randrange(1, 4)) + [(1, 9, 0), (1, 8, 0), (2, 15, cr[1])]
    return words([b, rmode, 0x000A, 0xD303 if not ntsc else 0xEC85, 60 if ntsc else 50, 0, 0, 0] + sum(map(list, ev[:CIA_EV]), []))


def cia_compare(name, cases, cart):
    data = b''.join(cases)
    a, b, bad, reads = simulate('cia', 'run', data, name), cart.batch('run', data, 2 * CIA, 8 * CIA_EV), [], 0
    for i, case in enumerate(cases):
        c = struct.unpack('>%dH' % CIA, case)
        x, y = (struct.unpack_from('>' + 'HHI' * CIA_EV, z, i * 8 * CIA_EV) for z in (a, b))
        hold, tods = 0, []
        for j in range(CIA_EV):
            d, n, op, r, v = c[8 + 5 * j:13 + 5 * j]
            tods.append(x[3 * j + 2]); w = None
            if op == 1:
                p, q = x[3 * j], y[3 * j]; reads += 1
                if r == 14: p &= 0x7F; q &= 0x7F
                if not c[1] and 8 <= r <= 10:                             # a plain read: the three bytes are one count, at most three ticks old
                    hold = (hold & ~(255 << 8 * (r - 8)) | q << 8 * (r - 8)) if r != 10 else q << 16
                    if r == 8 and j >= 2 and c[8 + 5 * (j - 2) + 3] == 10 and c[8 + 5 * (j - 2) + 2] == 1:
                        lo = tods[max(0, j - 6)]
                        if any(c[8 + 5 * z + 2] == 2 and 8 <= c[8 + 5 * z + 3] <= 10 for z in range(max(0, j - 6), j)): lo = tods[j - 2]
                        if (hold - lo) & 0xFFFFFF > (tods[j] - lo) & 0xFFFFFF: w = 'time of day $%06x, not from $%06x to $%06x' % (hold, lo, tods[j])
                elif p != q: w = 'register %X read $%02x, not $%02x' % (r, q, p)
            if not w and x[3 * j + 1] != y[3 * j + 1]: w = 'IRQ %d' % y[3 * j + 1]
            if not w and x[3 * j + 2] != y[3 * j + 2]: w = 'time of day $%06x, not $%06x' % (y[3 * j + 2], x[3 * j + 2])
            if w: bad.append((i, j, w)); break
    print('%s: %d cases, %d reads; %d cases differ' % (name, len(cases), reads, len(bad)))
    for i, j, w in bad[:6]:
        c = struct.unpack('>%dH' % CIA, cases[i])
        print('  case %d (CIA-%s%s), event %d: %s; before it %s' % (i, 'AB'[c[0]], ', VBR 0' if c[1] else '', j, w,
              ' '.join('%d/%d%s' % (c[8 + 5 * z], c[9 + 5 * z], '' if not c[10 + 5 * z] else (' %X' if c[10 + 5 * z] == 1 else ' %X=%02x') % c[11 + 5 * z:12 + 5 * z + (c[10 + 5 * z] == 2)]) for z in range(max(0, j - 14), j + 1))))
    return len(bad)


# ---------------------------------------------------------------- the parts, and a fault put into each

def sprites(R, n, fault=None, tag=''):
    k = part_cart('denise', 'sprite.c', fault, tag)
    return (denise_compare('line', 'lines', [line_case(R, 0) for _ in range(n)], k) + denise_compare('line', 'moves', [line_case(R, 1) for _ in range(n)], k)
            + denise_compare('field', 'fields', [field_case(R) for _ in range(n // 10)], k))


def paula(R, n, fault=None, tag=''):
    k = part_cart('paula', 'paula.c', fault, tag)
    return play_compare('dma', [play_case(R) for _ in range(n // 5)], k) + play_compare('by hand', [play_case(R, 1) for _ in range(n // 20)], k)


def cia(R, n, fault=None, tag=''):
    return cia_compare('cia', [cia_case(R) for _ in range(n)], part_cart('cia', 'vecs.c', fault, tag, CIA_PARTS))


PARTS = {   # the comparison, its module and Minimig's files, the cases of a run with a fault, the faults (what, old, new)
    'sprites': (sprites, 'denise', ['denise'] + ['denise_' + x for x in 'sprites sprites_shifter playfields spritepriority collision colortable hamgenerator'.split()] + ['agnus_spritedma'], 1500, (
        ('VSTART not compared behind a control word fetched', 's->armed = 0; spr_now(s, y);', 's->armed = 0;'),
        ('VSTOP not compared behind a move', 'ctlpos(s); spr_now(s, spr_ln);', 'ctlpos(s);'),
        ('a sprite used again not ended at the new position', 'end = s->t ? a + s->t : 0x7FFF;', 'end = 0x7FFF;'),
        ('a doubled sprite moved in the line at its other place', '(spr_x(s, s->n, spr_wx, 4) + spr_wx) >> 2', '((s->pos & 0xFF) << 1) | (s->ctl & 1)'),
        ('attached by the even sprite', 'int att = S[n | 1].ctl & 0x80, i', 'int att = S[n & ~1].ctl & 0x80, i'),
        ('PF2PRI the other way round', '(u32)(pf2pri ? (f2', '(u32)(!pf2pri ? (f2'),
        ('of two sprite pixels in one playfield pixel the second one\'s colour', 'for (b = 7; b >= 0; b--, d0 >>= 1, d1 >>= 1) {\n\t\t\t\t\tu32 v = (d0 & 1) | (d1 & 1) << 1;', 'for (b = 0; b < 8; b++, d0 <<= 1, d1 <<= 1) {\n\t\t\t\t\tu32 v = (d0 >> 7 & 1) | (d1 >> 7 & 1) << 1;'),
        ('collision of a sprite beyond its new position', 'end = end ? a + end : 0x7FFF;', 'end = 0x7FFF;'),
        ('collision without the planes\' enable', '*p ^ q->am) & q->en)', '*p ^ q->am))'),
        ('collision with the odd planes at the even ones\' place', '(k & 1 ? q->o2 : q->o1)', 'q->o1'))),
    'paula': (paula, 'paula', ['paula_audio', 'paula_audio_channel', 'paula_audio_mixer', 'paula_audio_volume', 'agnus_audiodma'], 1000, (
        ('volume above 64', "p->vol = v > 64 ? 64 : v;", 'p->vol = v;'),
        ('the next buffer without an interrupt', '\tlatch(p, c);\n\traise_irq(c);\n\tlen', '\tlatch(p, c);\n\tlen'),
        ('a buffer a word short', 'p->end = p->pos + (len ? len : 65536) * 2;', 'p->end = p->pos + (len > 1 ? len - 1 : len ? len : 65536) * 2;'),
        ('a period one too long', 'case 6: p->per = v ? v : 65536;', 'case 6: p->per = v ? v + 1 : 65536;'))),
    'cia': (cia, 'cia', ['cia_int', 'cia_timera', 'cia_timerb', 'cia_timerd'], 400, (
        ('a period one short at 0', 'v = q ? p - q : 0;', 'v = q ? p - q : t->lat;'),
        ('an underflow told twice', 'over / p + (v != 0)', 'over / p + 1'),
        ('the cascade one underflow early', 'if (v < ua) {', 'if (v <= ua) {'),
        ('one-shot not stopped', '{ t->run = 0; *cr &= (u8)~1; v = t->lat; }', 'v = t->lat;'),
        ('the alarm one count late', '((t->alarm - was - 1) & 0xFFFFFF) < n', '((t->alarm - was) & 0xFFFFFF) < n'),
        ('TODHI read without the latch', 'tod_lat[b] = 2; tod[b].age = 0;', 'tod[b].age = 0;')))}


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--part', default=','.join(PARTS)); ap.add_argument('--n', type=int, default=3000); ap.add_argument('--seed', type=int, default=1)
    ap.add_argument('--faults', action='store_true'); ap.add_argument('--minimig', default=MINIMIG)
    a, bad = ap.parse_args(), 0
    for t in ('verilator', 'm68k-elf-gcc'):
        if not shutil.which(t): sys.exit('Not found: ' + t)
    if not os.path.isdir(os.path.join(a.minimig, 'rtl')): sys.exit('Not found: Minimig\'s rtl in ' + a.minimig)
    os.makedirs(OUT, exist_ok=True)
    for part in a.part.split(','):
        f, module, rtl, few, faults = PARTS[part]
        verilate(module, a.minimig, rtl)
        if not a.faults: bad += f(random.Random(a.seed), a.n); continue
        for i, (what, *change) in enumerate(faults):
            with contextlib.redirect_stdout(io.StringIO()): d = f(random.Random(a.seed), few, change, '_f%d' % i)
            print('%s, fault put in (%s): %s' % (part, what, '%d differ' % d if d else 'NOT FOUND'), flush=True)
            bad += not d
    sys.exit(1 if bad else 0)


if __name__ == '__main__': main()
