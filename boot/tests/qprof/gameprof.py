#!/usr/bin/env python3
"""Where a frame's time goes in a program run: tests/games.py's
scripts run with the qprof plugin (tests/qprof/qprof.c), and each `measure` step of a script is profiled: the instructions
run in it by place (the cartridge's functions, Kickstart's modules, the program's RAM), the exceptions and interrupts taken,
per frame.

The script's steps run at the host's speed, without -icount and without the plugin (under -icount most scripts fail before
`measure`: loading takes the guest several times as long, so timed steps come too early). At `measure` qemu is stopped and
its state written by qemu's migration to a file; a second qemu takes the state on under -icount shift=5,sleep=off with the
plugin, --settle frames, then --windows windows of --frames frames, no input but a key named by --hold. There the guest's time is its instructions x 32
ns (the speed test's -icount shift) and the host's load changes nothing. --poke starts the same state with cells of the
cartridge changed, for two ways of one build side by side. What a figure stands for: work, in instructions, and the share of
the frame it takes on a CPU that runs every instruction in 32 ns. A 68040 does not: a MOVEM or MOVE16 counts as one
instruction, an exception's entry, a cache miss and the video memory's wait count nothing.

    sh tests/qprof/build.sh <dir>
    python3 -I tests/qprof/gameprof.py --hdf <hdf> --plugin <dir>/libqprof.dylib --out <dir> Lemmings ...
    python3 -I tests/qprof/gameprof.py --hdf <hdf> --plugin <dir>/libqprof.dylib --out <dir> --mem AlienBreed3D2 ...
    python3 -I tests/qprof/gameprof.py --summary <dir>/*/*.txt           # the finished tables, a line each
    python3 -I tests/qprof/gameprof.py --show <dir>/<name>/<measure>     # the table again from its snapshots
    python3 -I tests/qprof/gameprof.py --pages ... --out <dir> Lemmings ...   # with the whole pages copied or cleared
    python3 -I tests/qprof/gameprof.py --whole <dir>/*/*-blits.txt       # their table, a line each

Results: <out>/<name>/<measure>.txt (the table over all windows, with each group's spread between them), <measure>.0 to .<n>
(the plugin's snapshots), .png (the screen at the end; <measure>-at.png the one the state was taken at), with --blits blits.txt
(every blit's registers and every render, by frame: qprof.c), with --mem <measure>-loops.txt (the program's loops that
write planes shown: loops() below), with --cia <measure>-cia.txt (the reads of the CIAs: cia_reads() below), with --kept a line at the table's end: how much of what the
renderer converts is as it was when last converted, wherever it then stood on the screen (qprof.c conv=), the run's own files in
out/tests/games/<name>/ as tests/games.py leaves them. The groups (GROUPS below) are the cartridge's parts by source file
and line; vecs_render's own instructions include what the compiler inlined into it (the render's parts by the cartridge's
own clocks: diag.h D_RND_PART)."""
import argparse, bisect, collections, os, re, shutil, struct, subprocess, sys, time

HERE = os.path.dirname(os.path.abspath(__file__))
TESTS = os.path.dirname(HERE)
sys.path.insert(0, TESTS)
import run as R
import games as G
import qemu as Q

CART = os.path.join(R.BOOT, 'cart')
SHIFT, NS = 5, 32                        # -icount shift; ns an instruction
CELLS = ('frames_c ticks_c wfaults_c blits_c rnd_clk rnd_rows rnd_full rnd_scroll rnd_scrrows rnd_idle rnd_mlines renders').split()
MORE = 'rnd_flip rnd_fliphit rnd_chk rnd_chkbad rnd_chkrow ciardfaults_c'.split()       # read where the build has them

# the cartridge's parts: (file, first line, the line behind the last, each by its number or by a text in it, group); the first that holds a function's definition decides
GROUPS = [('vecs.c', 'void cia_write(', 'frame_len(', 'CIA writes'), ('vecs.c', 'int vecs_service(', 'int vecs_enable(', 'tick service'),
          ('vecs.c', 'static u32 pix24(', 'struct dx_ent dx_vecs', 'renderer, other'), ('sprite.c', 1, 99999, 'render: sprites'), ('chip.c', 'void chip_select(', 'void custom_write(', 'blitter'), ('chip.c', 'void custom_write(', 'u32 mmu_user_tables(', 'trapped writes'),
          ('chip.c', 'u32 mmu_user_tables(', 'int vs_rect(', 'M bits, MMU'), ('chip.c', 'int vs_rect(', 99999, 'RTG shadow'), ('paula.c', 1, 99999, 'sound'),
          ('audio.c', 1, 99999, 'sound'), ('vbr.c', 1, 99999, 'program interrupts (vbr.c)'), ('scsi.c', 1, 99999, 'SCSI'),
          ('adb.c', 1, 99999, 'ADB')]
# the renderer's parts by function; its other functions (vecs_render itself with what is inlined into it) stay "renderer, other"
RENDER = {'render: conversion': 'c2p_line c2p_kept line_px c2p_cl c2p_at c2p_place ham_tab ham_line dec8 dec32 map8 dpf_map ecs_shres_line pl_shift xm_dpf pf_blank pf_test',
          'render: rows to the screen': 'out_line out_rgb row_move row_span fill_span fill_rows m16_lines m16_fill scr_move put_px',
          'render: copper': 'copper_run cop_at cop_ix cop_lines cl_range cl_look cl_pick cl_kept cop_meet scr_sig line_cop line_col ci_run xm_used xm_build xm_mark xm_line',
          'render: signatures, M bits': 'row_sig line_m line_mod pg_look pg_written pg_steps pg_list pg_frame idl_sig idl_same line_rows'}
RENDER = {f: g for g, l in RENDER.items() for f in l.split()}
PLANE_READERS = ('c2p_line', 'row_sig')                  # --mem: what they read in chip RAM is a plane shown
SYMGROUP = {'acc_fault': 'trapped writes', 'l6_handler': 'tick service', 'l6_disp': 'tick service'}


def defs(path):
    """function name -> line of its definition in a C file"""
    d = {}
    for n, l in enumerate(open(path, encoding='latin-1'), 1):
        if l.startswith((' ', '\t', '#', '/', '*')) or ';' in l.split('{')[0] or '=' in l.split('(')[0]: continue
        names = [x for x in re.findall(r'(\w+)\s*\(', l) if x not in ('__attribute__', 'optimize', 'noinline', 'aligned', 'section', 'always_inline')]
        if names and re.match(r'[A-Za-z_]', l): d.setdefault(names[0], n)
    return d


def border(path, x):
    """the line number a border of GROUPS stands for: a number, or the first line with the text that is no declaration"""
    if isinstance(x, int): return x
    for n, l in enumerate(open(path, encoding='latin-1'), 1):
        if x in l and not l.startswith((' ', '\t', '/')) and not l.rstrip().endswith(';'): return n
    raise SystemExit('Not in %s: %s (GROUPS)' % (path, x))


class Syms:
    """the cartridge's text symbols (out/vecs.elf) with their file and group; Kickstart's modules (cart/ks.rom)"""
    def __init__(self, elf, rom):
        tab = subprocess.run(['m68k-elf-objdump', '-t', elf], capture_output=True, text=True, check=True).stdout
        fil, sy = None, []
        for l in tab.splitlines():
            m = re.match(r'([0-9a-f]{8}) (.)(.{6}) (\S+)\t[0-9a-f]{8} (\S+)$', l)
            if not m: continue
            a, scope, kind, sec, name = int(m.group(1), 16), m.group(2), m.group(3), m.group(4), m.group(5)
            if 'f' in kind and sec == '*ABS*': fil = name.replace('.o', '.S') if name.endswith('.o') else name; continue
            if sec.startswith('*') or not 0xF00000 <= a < 0xF4DC00: continue
            sy.append((a, name, fil if scope == 'l' else None))
        objs = {}
        for o in os.listdir(os.path.join(R.BOOT, 'out')):
            if o.endswith('.o'):
                for l in subprocess.run(['m68k-elf-nm', '--defined-only', os.path.join(R.BOOT, 'out', o)], capture_output=True, text=True).stdout.splitlines():
                    p = l.split()
                    if len(p) == 3 and p[1] == 'T': objs.setdefault(p[2], o[:-2] + '.c')
        src = {}
        for f in set(g[0] for g in GROUPS):
            p = os.path.join(CART, f) if os.path.exists(os.path.join(CART, f)) else os.path.join(CART, 'devices', f)
            src[f] = defs(p) if os.path.exists(p) else {}
        groups = [(f, border(os.path.join(CART, f), lo), border(os.path.join(CART, f), hi), g) for f, lo, hi, g in GROUPS]
        self.more = [k for k in MORE if re.search(r'\s%s$' % k, tab, re.M)]
        self.sy = sorted((a, n, f or objs.get(n, '?')) for a, n, f in sy)
        self.addr = [s[0] for s in self.sy]
        self.grp = {}
        for a, n, f in self.sy:
            b = n.split('.')[0]                          # the compiler's copies: scr_sig.constprop.0
            g = SYMGROUP.get(b) or RENDER.get(b)
            if not g:
                ln = src.get(f, {}).get(b)
                for gf, lo, hi, gg in groups:
                    if gf == f and ln and lo <= ln < hi: g = gg; break
            self.grp[n] = g or 'cartridge, other'
        self.mods = []                                   # (start, end, name) of Kickstart's residents
        d = open(rom, 'rb').read()
        base = 0x1000000 - len(d)
        for o in range(0, len(d) - 26, 2):
            if d[o:o + 2] == b'\x4a\xfc' and struct.unpack('>I', d[o + 2:o + 6])[0] == base + o:
                end, nm = struct.unpack('>I', d[o + 6:o + 10])[0], struct.unpack('>I', d[o + 14:o + 18])[0]
                name = d[nm - base:nm - base + 40].split(b'\0')[0].decode('latin-1').strip() if base <= nm < 0x1000000 else '?'
                self.mods.append((base + o, min(end, 0x1000000), name))
        self.mods.sort()

    def place(self, a, chip):
        """(group, name) of an address"""
        if 0xF00000 <= a < 0xF4DC00:
            i = bisect.bisect_right(self.addr, a) - 1
            n = self.sy[i][1] if i >= 0 else '?'
            return self.grp.get(n, 'cartridge, other'), n
        if 0xF80000 <= a < 0x1000000:
            i = bisect.bisect_right([m[0] for m in self.mods], a) - 1
            return 'Kickstart', self.mods[i][2] if i >= 0 else '(before the first module)'   # a module's code runs on past its rt_EndSkip
        if a < chip: return 'program, chip RAM', 'chip RAM'
        if 0xC00000 <= a < 0xDC0000: return 'program, $C00000 RAM', '$C00000 RAM'
        return 'program, fast RAM', 'fast RAM'


def snap(path):
    c = {'I': collections.Counter(), 'E': collections.Counter(), 'Q': collections.Counter()}
    for l in open(path):
        p = l.split()
        if p[0] == 'I': c['I'][int(p[1], 16)] = int(p[2])
        elif p[0] in 'EQ': c[p[0]][(int(p[1], 16), int(p[2], 16))] = int(p[3])
        elif p[0] == 'M': c.setdefault('M', {})[int(p[1], 16)] = [int(x) for x in p[2:8]] + [int(x, 16) for x in p[8:]]
        elif p[0] == 'B': c.setdefault('B', {})[int(p[1], 16)] = bytes.fromhex(p[2])
        elif p[0] == 'T': c.setdefault('T', {})[int(p[1], 16), int(p[2]), int(p[3], 16), int(p[4]), int(p[5])] = int(p[6])
        elif p[0] == 'K': c['K'] = [int(x) for x in p[1:]]
        elif p[0] == 'C': c['C'] = dict(zip(CELLS + SYMS.more, (int(x) for x in p[1:])))
    return c


def table(base, syms, title):
    """the profile of a measure step from its snapshots base.0 to base.<n>; base.info: the size of chip RAM, the host's load"""
    chip, load = (int(x) for x in open(base + '.info').read().split()[:2])
    sn, i = [], 0
    while os.path.exists('%s.%d' % (base, i)): sn.append(snap('%s.%d' % (base, i))); i += 1
    a, b = sn[0], sn[-1]
    c = {k: b['C'][k] - a['C'][k] for k in CELLS + syms.more if k in b['C']}
    fr = c['frames_c']
    d = {k: b[k] - a[k] for k in 'IEQ'}
    ms = c['ticks_c'] * G.TICK * G.VIA_US / 1000         # guest time of all windows
    tot = sum(d['I'].values())
    grp, fn, win = collections.Counter(), collections.Counter(), []
    for i in range(1, len(sn)):
        w, f = collections.Counter(), sn[i]['C']['frames_c'] - sn[i - 1]['C']['frames_c']
        for pc, n in sn[i]['I'].items():
            n -= sn[i - 1]['I'].get(pc, 0)
            if n: w[syms.place(pc, chip)[0]] += n / f
        win.append(w)
    own = collections.Counter()
    for pc, n in d['I'].items():
        g, f = syms.place(pc, chip)
        grp[g] += n; fn[(g, f)] += n
        if g.startswith('program'): own[pc] += n
    per = lambda k: c[k] / fr
    out = ['%s: %d frames, %.0f ms; %.1f M instructions: %.0f %% busy at %d ns each; load %d' % (
        title, fr, ms, tot / 1e6, 100 * tot * NS / 1e6 / ms, NS, load),
        'cells, a frame: %.2f renders (%.0f %% of the time), %.2f full redraws, %.2f scroll reuses (%.0f rows moved), %.2f idle, %.1f rows drawn, %.1f lines by M bits, %.1f trapped writes, %.1f blits' % (
            per('renders'), 100 * per('rnd_clk') / G.FRAME, per('rnd_full'), per('rnd_scroll'), per('rnd_scrrows'), per('rnd_idle'), per('rnd_rows'), per('rnd_mlines'), per('wfaults_c'), per('blits_c')),
        ', '.join('%s %d' % (k, c[k]) for k in syms.more if k in c),
        'group                              instr/frame  ms/frame  share of busy  spread between windows (instr/frame)']
    for g, n in grp.most_common():
        v = [w[g] for w in win]
        out.append('%-34s %11.0f %9.2f %6.1f %%          %.0f-%.0f' % (g, n / fr, n * NS / 1e6 / fr, 100 * n / tot, min(v), max(v)))
    if own:                                              # a wait is a few addresses run again and again
        hot, t = own.most_common(1)[0][0], sum(own.values())
        near = sum(n for pc, n in own.items() if hot - 32 <= pc <= hot + 32)
        out += ['', 'the program: %.0f %% of its instructions within 32 bytes of %08x' % (100 * near / t, hot)]
    out += ['', 'functions and places (top 40):']
    for (g, f), n in fn.most_common(40):
        out.append('  %-30s %-28s %10.0f/frame %5.1f %%' % (f, g, n / fr, 100 * n / tot))
    for k, what in (('E', 'exceptions'), ('Q', 'interrupts')):
        h, src = collections.Counter(), collections.Counter()
        for (f, t), n in d[k].items():
            if n <= 0: continue
            h[syms.place(t, chip)[1]] += n; src[(syms.place(t, chip)[1], syms.place(f, chip)[1], f)] += n
        out += ['', '%s a frame by handler: %s' % (what, ', '.join('%s %.1f' % (x, n / fr) for x, n in h.most_common(8)))]
        for (t, fname, f), n in src.most_common(12):
            out.append('  %-20s from %08x %-26s %8.1f/frame' % (t, f, fname, n / fr))
    if 'K' in b: out += ['', kept(a['K'], b['K'], fr, sum(n for (g, f), n in fn.items() if f == 'c2p_line'))]
    return '\n'.join(out) + '\n'


def kept(a, b, fr, conv):
    """--kept: the longs converted a frame and the shares of them that a chunky copy beside the screen would hold (qprof.c conv=);
    conv: the instructions of c2p_line"""
    k = [y - x for x, y in zip(a, b)]
    n = max(k[1], 1)
    share = lambda i: '%.1f %% (%.1f %% not empty)' % (100 * k[i] / n, 100 * k[i + 1] / n)
    return ('kept copy, a frame: %.1f lines converted, %.0f longs of 32 pixels (%.1f %% not empty; %.1f planes; %.1f instructions each); as when last converted %s; '
            'not written since %s; in no page written since %s; lines wholly as when last converted %.1f %%, with %.1f %% of the longs, not empty; found at the address in 2048 to 65536 entries, unaligned 4096 and 16384, closed up 4096 and 16384 %s %%; %.1f longs aligned, %.0f %% calls interleaved' % (
                k[0] / fr, k[1] / fr, 100 * k[2] / n, k[11] / n, conv / n, share(3), share(5), share(7), 100 * k[9] / max(k[0], 1), 100 * k[10] / n, ' '.join('%.1f' % (100 * x / n) for x in k[12:22]), k[22] / fr, 100 * k[23] / max(k[0], 1)))


def loops(base, syms):
    """the program's loops that write planes shown (snapshots with mem=): a loop is the code from a branch's target to the
    branch, where it goes back; its instructions are those run between the two addresses, routines it calls elsewhere left
    out. By loop: ms a frame, bytes a frame read from fast RAM, written to planes shown, read from and written to chip RAM
    that is not shown, read from planes shown, the ranges read and written, how deep it lies in other such loops. First the
    sums over the outermost ones: all, and those that read a quarter as much fast RAM as they write planes or more (a
    conversion reads as much as it writes with 8 planes, less with a buffer of pixels packed or doubled, more with fewer
    planes)"""
    import m68kdis
    sn, i = [], 0
    while os.path.exists('%s.%d' % (base, i)): sn.append(snap('%s.%d' % (base, i))); i += 1
    a, b = sn[0], sn[-1]
    fr = b['C']['frames_c'] - a['C']['frames_c']
    n = {pc: v - a['I'].get(pc, 0) for pc, v in b['I'].items() if pc < 0xF00000 and v > a['I'].get(pc, 0)}
    old = a.get('M', {})
    m = {pc: [x - y for x, y in zip(v[:6], old.get(pc, [0] * 6))] + v[6:] for pc, v in b.get('M', {}).items() if pc in n}
    pcs, back = sorted(n), {}
    for pc in pcs:
        t = m68kdis.decode(b['B'][pc] + bytes(24), pc, pc)[1]
        k = re.match(r'(?:b(?:ra|cc|cs|eq|ge|gt|hi|le|ls|lt|mi|ne|pl|vc|vs)|db\w+|fb\w+)[bwslx]? (?:%\w+,)?0x([0-9a-f]+)$', t)
        if k and int(k.group(1), 16) <= pc < int(k.group(1), 16) + 0x8000: back[int(k.group(1), 16)] = max(pc, back.get(int(k.group(1), 16), 0))
    res = []
    for lo, hi in back.items():
        own = pcs[bisect.bisect_left(pcs, lo):bisect.bisect_right(pcs, hi)]
        acc = [m[p] for p in own if p in m]
        s = [sum(x[k] for x in acc) / fr for k in range(6)]
        if s[3] < 16: continue
        rd, wr = [x for x in acc if x[0]], [x for x in acc if x[3]]
        res.append((lo, hi, sum(n[p] for p in own) * NS / 1e6 / fr, s, min((x[6] for x in rd), default=0), max((x[7] for x in rd), default=0),
                    min(x[8] for x in wr), max(x[9] for x in wr)))
    res.sort(key=lambda x: (x[0], -x[1]))
    top, end = [], -1
    for r in res:
        if r[0] > end: top.append(r); end = r[1]
        elif r[1] > end: end = r[1]                      # overlapping, none inside the other: counted by the first alone
    allw = sum(v[3] for v in m.values()) / fr
    conv = [r for r in top if r[3][0] * 4 >= r[3][3]]
    out = ['the program: %.2f ms a frame; %.0f bytes a frame written to planes shown, %.0f to other chip RAM' % (
        sum(n.values()) * NS / 1e6 / fr, allw, sum(v[5] for v in m.values()) / fr),
        'loops that write planes shown: %.2f ms, %.0f bytes; of these that read fast RAM: %.2f ms, %.0f bytes' % (
        sum(r[2] for r in top), sum(r[3][3] for r in top), sum(r[2] for r in conv), sum(r[3][3] for r in conv)),
        'loop                    ms/frame  rd fast  wr shown  rd shown  rd chip  wr chip  fast RAM read         planes written']
    for r in sorted(res, key=lambda x: -x[2])[:40]:
        deep = sum(1 for q in res if q is not r and q[0] <= r[0] and q[1] >= r[1])
        s = r[3]
        out.append('%-22s %8.2f %8.0f %9.0f %9.0f %8.0f %8.0f  %08x-%08x  %06x-%06x' % ('  ' * min(deep, 3) + '%x-%x' % r[:2], r[2], s[0], s[3], s[2], s[4], s[5], *r[4:]))
    return '\n'.join(out) + '\n'


COLS = (('conv', 'render: conversion'), ('rend', 'renderer, other'), ('rows', 'render: rows to the screen'), ('spr', 'render: sprites'),
        ('cop', 'render: copper'), ('sig', 'render: signatures, M bits'), ('blit', 'blitter'), ('trap', 'trapped writes'),
        ('tick', 'tick service'), ('snd', 'sound'))


def summary(paths):
    """one line a profile (its .txt): cells a frame, the groups' milliseconds of a 50 Hz frame, the program's own"""
    out = ['%-34s %4s %5s %5s %5s %5s %5s | %s %5s %5s %5s' % ('ms of a frame of 20 ms', 'rnd%', 'rend', 'full', 'rows', 'wr', 'blits',
           ' '.join('%5s' % c for c, _ in COLS), 'rest', 'prog', 'idle')]
    for p in paths:
        l = open(p).read().split('\n')
        c = {k: v for v, k in re.findall(r'([\d.]+) (renders|full|rows drawn|trapped|blits)', l[1])}
        g = {m.group(1).strip(): float(m.group(3)) for m in (re.match(r'(.{34}) +(\d+) +([\d.]+)', x) for x in l[4:l.index('', 4)]) if m}
        prog = sum(v for k, v in g.items() if k.startswith('program,') or k == 'Kickstart')
        known = sum(g.get(k, 0) for _, k in COLS)
        out.append('%-34s %4s %5s %5s %5s %5s %5s | %s %5.2f %5.2f %5.2f' % (l[0].split(':')[0][:34], re.search(r'\((\d+) % of', l[1]).group(1), c['renders'], c['full'],
                   c['rows drawn'], c['trapped'], c['blits'], ' '.join('%5.2f' % g.get(k, 0) for _, k in COLS), sum(g.values()) - known - prog, prog, max(0, 20.0 - sum(g.values()))))
    return '\n'.join(out)


def s16(x): return x - 65536 if x & 0x8000 else x


def blit_kind(r):
    """of a blit's registers BLTCON0 to BLTADAT: ('C', the one source channel) - D gets that channel's words as they are -, ('Z', the
    word) - D gets one word all over -, or None"""
    c0, c1 = r[0], r[1]
    if c1 & 0x19 or not c0 & 0x100: return None          # line, fill, nothing written
    on, dat, masks = c0 >> 9 & 7, (r[26], r[25], r[24]), r[2] == r[3] == 0xFFFF       # channels A 4, B 2, C 1; their data registers
    def f(a, b, c):
        v = 0
        for i in range(8):
            if c0 >> i & 1: v |= (a if i & 4 else ~a) & (b if i & 2 else ~b) & (c if i & 1 else ~c)
        return v & 0xFFFF
    x = [None if on & (4 >> i) else dat[i] for i in range(3)]
    vals = {f(*[v if v is not None else w for v, w in zip(x, t)]) for t in ((p, q, s) for p in (0, 0xFFFF) for q in (0, 0xFFFF) for s in (0, 0xFFFF))}
    if len(vals) == 1 and (on & 4 or masks or (c0 >> 4 & 15) == (c0 & 15)): return 'Z', vals.pop()
    for i in range(3):
        if on != 4 >> i: continue
        lo, hi = (f(*[w if k == i else x[k] for k in range(3)]) for w in (0, 0xFFFF))
        if lo == 0 and hi == 0xFFFF and (i == 2 or not (c0 if i == 0 else c1) >> 12) and (i or masks): return 'C', i
    return None


def whole(path):
    """the whole 4 KB pages that blits and the program's loops copied from the same place of another page, or cleared, from a file
    of --pages: (frames, blits, their instructions, per kind (pages, instructions)). "oneC", "oneZ": copied, cleared by one blit
    without modulos; "oneM": pages such a blit writes whole that cannot be remapped (from another place in a page, shifted,
    worked out from several channels); "joined": the page's words all copied from one page, or all cleared, by any number of blits
    of any shape, looked for when a frame ends; the blits may lie frames apart, so it is an upper bound, and it holds oneC and
    oneZ again; "pC pZ pM pG": the program's own (qprof.c).
    Instructions of a blit are shared out over its words"""
    fr, nb, ins, first, last = None, 0, 0.0, None, None
    n, t = collections.Counter(), collections.Counter()
    key, cost, new, b = {}, {}, set(), None              # page -> [per word its last writer's key], [its cost]
    def close():
        for pg in new:
            k = key[pg]
            if k[0] and k[0][0] in 'CZ' and k.count(k[0]) == 2048:
                n['joined'] += 1; t['joined'] += sum(cost[pg]); del key[pg]
        new.clear()
    for l in open(path):
        q = l.split()
        if q[0] in 'BRW' and len(q) > 1:
            f = int(q[1])
            if first is None: first = f
            if last is not None and f != last: close()
            last = f
        if q[0] == 'B' and len(q) == 31: b = int(q[2]), int(q[3]), [int(x, 16) for x in q[4:]]
        elif q[0] == 'W':
            n['p' + q[4]] += 1; t['p' + q[4]] += int(q[6])
        elif q[0] == 'E' and b:
            (h, w, r), e, b = b, int(q[1]), None
            nb += 1; ins += e
            if r[1] & 1 or not r[0] & 0x100: continue
            ptr = [(r[i] << 16 | r[i + 1]) & 0x1FFFFE for i in (8, 6, 4, 10)]            # A B C D
            mod = [s16(r[i]) & ~1 for i in (18, 17, 16, 19)]
            kd, down = blit_kind(r), bool(r[1] & 2)
            each, src = e / (h * w), None
            if kd and kd[0] == 'C':
                if (ptr[kd[1]] - ptr[3]) & 0xFFF == 0 and mod[kd[1]] == mod[3]: src = ('C', (ptr[kd[1]] - ptr[3]) >> 12)
                else: kd = None
            elif kd: src = kd
            if not mod[3] or h == 1:
                lo = ptr[3] - 2 * (h * w - 1) if down else ptr[3]
                pp = max(0, (lo + 2 * h * w) // 4096 - (lo + 4095) // 4096)
                one = 'one' + (src[0] if src else 'M')
                if pp: n[one] += pp; t[one] += pp * 2048 * each
            st = -1 if down else 1
            for y in range(h):
                a = ptr[3] + st * y * (2 * w + mod[3])
                if down: a -= 2 * (w - 1)
                a &= 0x1FFFFE; end = a + 2 * w
                while a < end:
                    pg, o = a >> 12, (a & 4095) >> 1
                    c = min(2048 - o, (end - a) >> 1)
                    if pg not in key: key[pg], cost[pg] = [None] * 2048, [0.0] * 2048
                    new.add(pg)
                    key[pg][o:o + c] = [src or ('G',)] * c
                    cost[pg][o:o + c] = [each] * c
                    a += 2 * c
    close()
    return (last or 0) - (first or 0) + 1, nb, ins, n, t


def whole_table(paths):
    """milliseconds of a frame of 20 (pages a frame) for each file of --pages"""
    cols = 'oneC oneZ joined oneM pC pZ pM pG'.split()
    out = ['%-36s %6s %6s %6s | %s' % ('ms of a frame of 20 (pages a frame)', 'frames', 'blits', 'ms', ' '.join('%12s' % c for c in cols))]
    for p in paths:
        fr, nb, ins, n, t = whole(p)
        ms = NS / 1e6 / fr
        out.append('%-36s %6d %6.1f %6.2f | %s' % ('/'.join(p.split('/')[-2:]).replace('-blits.txt', '')[:36], fr, nb / fr, ins * ms,
                   ' '.join('%5.2f (%4.1f)' % (t[c] * ms, n[c] / fr) for c in cols)))
    return '\n'.join(out)


def icount_state(src, dst):
    """a migration stream of a run without -icount made one that -icount takes: the section "timer" (qemu system/cpu-timers.c
    vmstate_timers: cpu_ticks_offset, 8 bytes unused, cpu_clock_offset) gets the subsection "timer/icount" (qemu_icount_bias,
    the virtual clock's time; qemu_icount), without which that clock starts at 0 and every timer lies in the far future"""
    head = re.compile(rb'\x04....\x05timer\0\0\0\0\0\0\0\x02', re.S)      # QEMU_VM_SECTION_FULL, id, name, instance 0, version 2
    d = open(src, 'rb').read()
    m = list(head.finditer(d))
    R.check(len(m) == 1, 'Not found once: the section "timer" in the state (%d)' % len(m))
    e = m[0].end() + 24
    R.check(d[e] == 0x7E, 'Not as expected: the section "timer" (no footer after its 24 bytes)')
    sub = b'\x05\x0ctimer/icount' + struct.pack('>Iqq', 1, struct.unpack('>q', d[e - 8:e])[0], 0)
    with open(dst, 'wb') as f: f.write(d[:e] + sub + d[e:])


class PRun(G.Run):
    """a games.py run whose measure steps are profiled on a second qemu that takes the run's state on"""
    def quit(self): pass                                 # the profiles are what counts here

    def do_moved(self, a):
        """said, not failed: how far an input took the program is the pictures' to show here"""
        try: G.Run.do_moved(self, a)
        except R.Fail: pass

    def do_measure(self, a):
        name = a.split()[0]
        base, st = os.path.join(self.pd, name), os.path.join(self.d, name)
        self.screen(name + '-at'); shutil.move(st + '-at.png', base + '-at.png')
        mon = self.q.mon
        mon.cmd('stop')
        mon.cmd('migrate -d file:%s.raw' % st)
        end = time.time() + 120
        while 'completed' not in mon.cmd('info migrate'):
            R.check(time.time() < end, 'Not written in 120 s: the state (%s)' % mon.cmd('info migrate'))
            time.sleep(0.3)
        icount_state(st + '.raw', st + '.state'); os.remove(st + '.raw')
        hdf = os.path.join(self.d, 'wb.hdf')
        for i, pk in enumerate(self.pokes or ['']): self.profile(name, base + ('-poke%d' % i if pk else ''), st + '.state', hdf, pk)
        if self.keep:
            shutil.move(st + '.state', base + '.state'); shutil.copyfile(hdf, base + '.hdf')
        else: os.remove(st + '.state')
        mon.cmd('cont')

    def profile(self, name, base, state, hdf, pk):
        for f in os.listdir(self.pd):
            if re.match(re.escape(os.path.basename(base)) + r'\.\d+$', f): os.remove(os.path.join(self.pd, f))
        pa = '%s,tick=%x,cells=%s,win=%d:%d:%d,snap=%s' % (self.plugin, self.sym['vecs_service'], ':'.join('%x' % self.sym[c] for c in CELLS + SYMS.more),
                                                          self.settle, self.frames, self.windows, base)
        if self.kept: pa += ',conv=%x:%x' % (self.sym['c2p_line'], self.chip)
        if pk: pa += ',poke=' + ':'.join('%x:%x' % (self.sym[k], int(v, 0)) for k, v in (x.split('=') for x in pk.split('+')))
        if self.blits: pa += ',blit=%x,render=%x,frames=%x,log=%s-blits.txt,bend=%s,pages=%d' % (
            self.sym['blit_start'], self.sym['vecs_render'], self.sym['frames_c'], base, ':'.join(blit_ends(self.sym)), self.pages)
        if self.mem: pa += ',mem=%x' % self.chip + ''.join(':%x:%x' % self.span[f] for f in PLANE_READERS)
        if self.cia: pa += ',cia=%x' % self.sym['trace_ipl']
        extra = ['-append', self.head['boot']] if self.head['boot'] else []
        load, last = os.getloadavg()[0], '%s.%d' % (base, self.windows)
        with open(base + '.info', 'w') as f: f.write('%d %.0f %s\n' % (self.chip, load, pk))
        with Q.Qemu('prof-' + self.name, os.path.join(self.d, 'prof'), R.bench_args(hdf) + extra + ['-snapshot', '-incoming', 'file:' + state,
                    '-plugin', pa, '-icount', 'shift=%d,align=off,sleep=off' % SHIFT], bios=False, console='A') as q:
            end = time.time() + self.limit
            while 'inmigrate' in q.mon.cmd('info status'): time.sleep(0.2)
            q.mon.cmd('cont')                            # the state was taken from a stopped qemu: this one waits, too
            if self.hold: q.mon.cmd('sendkey %s 600000' % self.hold)      # held in the guest's time, past the last window
            while not os.path.exists(last):
                R.check(q.alive(), 'Not running: qemu with the state (%s)' % open(os.path.join(self.d, 'prof', 'qemu.txt')).read()[-300:])
                R.check(time.time() < end, 'Not measured in %d s: %s' % (self.limit, name))
                time.sleep(0.2)
            q.mon.cmd('stop')
            img = q.screendump(base + '.ppm')
        G.png(base + '.png', img); os.remove(base + '.ppm')
        t = table(base, SYMS, '%s %s%s' % (self.name, name, ' ' + pk if pk else ''))
        open(base + '.txt', 'w').write(t)
        if self.mem:
            with open(base + '-loops.txt', 'w') as f: f.write(loops(base, SYMS))
        if self.cia:
            with open(base + '-cia.txt', 'w') as f: f.write(cia_reads(base, '%s %s' % (self.name, name)))
        self.figs.append(t.splitlines()[0])
        self.say('figure', True, t.splitlines()[0])


CIA_REGS = 'PRA PRB DDRA DDRB TALO TAHI TBLO TBHI TODLO TODMID TODHI - SDR ICR CRA CRB'.split()


def cia_reads(base, title):
    """the reads of the CIAs made outside the cartridge, a frame, from the first and the last snapshot of --cia: the timers' registers
    (at IPL 0-5, of these trapped; at IPL 6-7, of these trapped), all the others, the cartridge's own count of trapped reads; then each place that reads a timer"""
    n = max(int(f.rsplit('.', 1)[1]) for f in os.listdir(os.path.dirname(base)) if re.match(re.escape(os.path.basename(base)) + r'\.\d+$', f))
    a, b = snap(base + '.0'), snap('%s.%d' % (base, n))
    fr = b['C']['frames_c'] - a['C']['frames_c']
    d = {k: (v - a.get('T', {}).get(k, 0)) / fr for k, v in b.get('T', {}).items()}
    tm = lambda f: sum(v for k, v in d.items() if 4 <= k[2] <= 7 and f(k))
    out = ['%-34s %8.2f %8.2f %8.2f %8.2f %8.2f' % (title, tm(lambda k: k[3] < 6), tm(lambda k: k[3] < 6 and k[4]), tm(lambda k: k[3] > 5),
           tm(lambda k: k[3] > 5 and k[4]), sum(v for k, v in d.items() if not 4 <= k[2] <= 7)) + ' %8.2f' % ((b['C'].get('ciardfaults_c', 0) - a['C'].get('ciardfaults_c', 0)) / fr)]
    out += ['    %08x CIA-%s %s IPL %d%s %.2f' % (k[0], 'AB'[k[1]], CIA_REGS[k[2]], k[3], ' trapped' if k[4] else '', v)
            for k, v in sorted(d.items()) if 4 <= k[2] <= 7 and v]
    return '\n'.join(out) + '\n'


def blit_ends(sym):
    """the addresses in blit_start behind its work: where it counts the blit (blits_c++)"""
    d = subprocess.run(['m68k-elf-objdump', '-d', '--start-address=0x%x' % sym['blit_start'], '--stop-address=0x%x' % (sym['blit_start'] + 0x2000),
                        os.path.join(R.OUT, 'vecs.elf')], capture_output=True, text=True, check=True).stdout
    d = re.split(r'\n\n', d[d.index('<blit_start>:'):])[0]
    e = re.findall(r'^\s*([0-9a-f]+):.*addql #1,\S+ <blits_c>', d, re.M)
    R.check(0 < len(e) <= 4, 'Not found: blits_c++ in blit_start (%d)' % len(e))
    return e


def chip_of(head):
    m = re.search(r'chipram=(\d+)', head.get('boot', ''))
    return int(m.group(1)) * 0x100000 if m else 0x200000


SYMS = None


def main():
    global SYMS
    ap = argparse.ArgumentParser(description=__doc__.split('\n\n')[0])
    ap.add_argument('names', nargs='*')
    ap.add_argument('--hdf', default=os.environ.get('TEST_HDF'))
    ap.add_argument('--plugin')
    ap.add_argument('--out')
    ap.add_argument('--settle', type=int, default=100, help='frames before the first window')
    ap.add_argument('--windows', type=int, default=3)
    ap.add_argument('--frames', type=int, default=250, help='length of a window')
    ap.add_argument('--limit', type=int, default=900, help='seconds of the host for one profile')
    ap.add_argument('--poke', action='append', help='<cell>=<long>[+...]: the state run with these; given again: once more')
    ap.add_argument('--keep-state', action='store_true', help='<measure>.state and .hdf kept')
    ap.add_argument('--show')
    ap.add_argument('--blits', action='store_true', help='each blit and render into <out>/<name>/blits.txt (qprof log=)')
    ap.add_argument('--pages', action='store_true', help='--blits, and the 4 KB pages the program itself stores whole (qprof pages=)')
    ap.add_argument('--whole', action='store_true', help='names: files of --pages; the whole pages copied and cleared, one line each')
    ap.add_argument('--hold', help='a key of qemu\'s sendkey (left; kp_4 with the joystick layer; joined with "-"): held while the state runs, for a picture that moves')
    ap.add_argument('--mem', action='store_true', help="the program's data accesses too: its loops that write planes shown (slower)")
    ap.add_argument('--cia', action='store_true', help="the reads of the CIAs' registers, those of the timers by place and IPL")
    ap.add_argument('--kept', action='store_true', help='how much of what the renderer converts it had converted before (slower)')
    ap.add_argument('--summary', action='store_true', help='names: tables (.txt) of finished profiles, one line each')
    args = ap.parse_args()
    if args.summary: print(summary(args.names)); return 0
    if args.whole: print(whole_table(args.names)); return 0
    SYMS = Syms(os.path.join(R.OUT, 'vecs.elf'), os.path.join(CART, 'ks.rom'))
    if args.show:
        print(loops(args.show, SYMS) if args.mem else table(args.show, SYMS, args.show), end='')
        return 0
    R.check(args.plugin and args.out and args.hdf, 'Needed: --plugin, --out, --hdf')
    sym = {l.split()[2]: int(l.split()[0], 16) for l in subprocess.run(['m68k-elf-nm', os.path.join(R.OUT, 'vecs.elf')], capture_output=True, text=True).stdout.splitlines() if len(l.split()) == 3}
    size = {l.split()[3]: int(l.split()[1], 16) for l in subprocess.run(['m68k-elf-nm', '-S', os.path.join(R.OUT, 'vecs.elf')], capture_output=True, text=True).stdout.splitlines() if len(l.split()) == 4}
    res = []
    for n in args.names:
        pd = os.path.join(args.out, n)
        os.makedirs(pd, exist_ok=True)
        ga = argparse.Namespace(hdf=args.hdf, keep=False, verbose=True, j=1, icount=False)
        r = PRun(ga, n)
        r.pd, r.chip, r.sym, r.plugin, r.pokes, r.keep = pd, chip_of(r.head), sym, args.plugin, args.poke, args.keep_state
        r.settle, r.windows, r.frames, r.limit, r.blits = args.settle, args.windows, args.frames, args.limit, args.blits or args.pages
        r.pages = args.pages
        r.hold, r.cia, r.kept = args.hold, args.cia, args.kept
        r.mem, r.span = args.mem, {f: (sym[f], sym[f] + size[f]) for f in PLANE_READERS}
        res.append(r.go())
    print('%d of %d passed' % (sum(res), len(res)))
    return 0 if all(res) else 1


if __name__ == '__main__':
    try: sys.exit(main())
    except R.Fail as e: sys.exit(str(e))
