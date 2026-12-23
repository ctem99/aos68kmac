#!/usr/bin/env python3
"""winref.py: the chips' bench programs in WinUAE, kept as references, and the port compared with them.

  python3 -I bench/winref.py <WinUAE program> <Kickstart ROM> <gdbrsp.py> <directory> [program[-chip set] ...]

runs each program (default: all of PROGS) with WinUAE's window and sound off and stores what it printed and showed in
tests/ref/winuae: <program>-<chip set>.txt, its lines under a head with WinUAE's version, and
<program>-<chip set>-<name>.ppm.gz, a picture for each line the program holds one at. The programs are the port's own
(make uaecon and the program first): bench/uaecon gives them the console they print on. gdbrsp.py: a client of WinUAE's
GDB server that takes "<port> <log> mon:<command> detach". Exit 1 when a program did not come to its end.

tests/run.py compares with the references (tests windows, sprites, shres, ham, regs, copdma, paula). What is left out, since WinUAE
and the port differ there and the Hardware Reference Manual does not decide against the port, or since the picture holds
other memory, stands at the entries of WINTEST and AGATEST with both values.

Not recorded: montest (the Mac's monitors), eclocktest (the VIA's E-clock), ntsctest (reads the port's diagnostic table),
beamtest (its lines a frame: WinUAE 313, 525 and 800 for BEAMCON0 VARBEAMEN with VTOTAL 312, 524 and 799 beside 506 for 504;
the port takes VTOTAL + 1 as the manual states it), paulatest's other segments (in D audio.device waits for its interrupt for ever)."""
import gzip, os, plistlib, re, shutil, socket, struct, subprocess, sys, time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
BOOT = os.path.dirname(HERE)
REF = os.path.join(BOOT, 'tests', 'ref', 'winuae')
# program: chip sets, the line that names a picture, the line of its end (None: 15 s without a line), its argument
PROGS = {'sprtest': (('ecs', 'aga'), r'\[sprtest\] phase (\d) ready', r'\[sprtest\] done', ''),
         'shrtest': (('ecs', 'aga'), r'\[shrtest\] phase (\d) ready', r'\[shrtest\] done', ''),
         'agatest': (('aga',), r'\[agatest\] phase (\d) ready', None, ''),
         'wintest': (('aga',), r'\[wintest\] ([^\n]*)', r'\[wintest\] done', ''),
         'regtest': (('ecs', 'aga'), None, r'\[regs\] done[^\n]*\n', ''),
         'copdma': (('ocs', 'ecs', 'aga'), None, r'BLIT interrupts[^\n]*\n', ''),      # behind it a BLIT request is never cleared
         'paulatest': (('aga',), None, r'\[pt\] paulatest end', ' attach')}
SOUND = ['sound_output=exact', 'sound_frequency=44100', 'sound_channels=stereo', 'sound_stereo_separation=10', 'sound_interpol=none', 'sound_filter=off']

# bench/wintest's pictures, tests/run.py's windows-<name>.ppm: WinUAE's name, how compare() reads them
WINTEST = {
    '': ('shown', dict(first=0x1E, count=270, skip=lambda x, y: x >= 307 and 96 <= y <= 103)),      # a colour set 8 colour clocks before the window's right edge: WinUAE at once, the port from the next line (docs/cartridge.md)
    'wrapped': ('wrapped', {}),
    'wrapped-sprites': ('wrapped-sprites', dict(skip=lambda x, y: y == 44 and x < 32)),             # the window's first line, left of its stop: WinUAE open (its flip-flop set at $C1 of line 43), the port closed
    'gradient': ('gradient', {}), 'gradient-over': ('gradient-too-many', dict(rgb332=True)),
    'rewritten': ('rewritten-list', {}), 'rewritten-changed': ('rewritten-list-changed', {}),
    'two': ('two-lists', {}), 'two-changed': ('two-lists-changed', {}), 'loop': ('copper-loop', {}),
    'idle': ('idle', {}), 'idle-colour': ('idle-colour', {}), 'idle-sprite': ('idle-sprite', {}),
    'idle-sprite-moved': ('idle-sprite-moved', {}), 'idle-sprite-data': ('idle-sprite-data', {}),
    'idle-sprite-data-moved': ('idle-sprite-data-moved', {}), 'idle-window': ('idle-window', {}),
    'idle-window-changed': ('idle-window-changed', dict(hs=0x91)),
    'sprite-data-alone': ('sprite-data-alone', {}), 'border': ('border', dict(hs=0x91)),
    'border-blank': ('border-blank', dict(hs=0x91, skip=lambda x, y: x in (15, 303))),              # BRDRBLNK: WinUAE's black begins and ends a lores pixel before the port's at both edges of the window
    'overscan': ('overscan-window', dict(hs=0x71)), 'scrolled': ('scrolled-window', {}), 'tall': ('tall-window', {}),
    'stop-above': ('stop-above-start', dict(count=268)),
    'stop-passed': ('stop-passed', dict(count=268, skip=lambda x, y: y > 300)),                     # below: past the bitmap's end, other memory
    'dma-on': ('bitplane-DMA-on', {}), 'dma-off': ('bitplane-DMA-off', {}),
    'dma-list': ('bitplane-DMA-in-a-list', dict(skip=lambda x, y: y > 107)),                        # below: past the bitmap's end, other memory
    'ntsc-sprite': ('ntsc-sprite', dict(first=0x15, count=223, top=20)),
    'buffer': ('new-buffer', {}), 'buffer-written': ('new-buffer-written', {}),
    'buffer-shown': ('new-buffer-written-while-shown', {}), 'buffer-frames': ('new-buffer-each-frame', {})}
# bench/agatest's phases that are not a window of 320 from $81. Phase 7 writes BPLCON4 below the picture: the next frame's
# lines 44-171 have BPLAM $00 in the port, as last written, and $0F in WinUAE
AGATEST = {6: dict(hs=0xC1, width=256), 7: dict(skip=lambda x, y: y < 172)}


def run(exe, rom, gdbrsp, out, prog, chip, port=23450, limit=600):
    """-> the program's lines, [(name, file of the picture)], whether it came to its end"""
    pic, end, arg = PROGS[prog][1:]
    raw = os.path.join(out, 'sound.raw')
    shutil.rmtree(out, ignore_errors=True)
    for x in ('sys/S', 'sys/C', 'home'): os.makedirs(os.path.join(out, x))
    for x in ('uaecon', prog): shutil.copyfile(os.path.join(BOOT, 'out', x), os.path.join(out, 'sys', 'C', x))
    with open(os.path.join(out, 'sys', 'S', 'Startup-Sequence'), 'w') as f: f.write('echo ""\nuaecon\n%s%s\n' % (prog, arg))      # echo opens the shell's window: a screen, its DMA on
    cfg = ['use_gui=no', 'kickstart_rom_file=' + rom, 'chipset=' + chip, 'cpu_model=68020', 'chipmem_size=4', 'fastmem_size=2',
           'cachesize=0', 'nr_floppies=0', 'ntsc=false', 'filesystem2=rw,DH0:SYS:%s,0' % os.path.join(out, 'sys'), 'addmem1=0xf70000,0x10000',
           'debugging_features=gdbserver', 'gdb_port=%d' % port, 'cpu_threaded=false', 'unix.serial_port=TCP://127.0.0.1:%d' % (port + 1),
           'gfx_resolution=superhires', 'gfx_linemode=none', 'gfx_width_windowed=1504', 'gfx_height_windowed=600',
           'gfx_autoresolution=0', 'gfx_overscanmode=overscan', 'collision_level=full'] + SOUND
    text, seen, shots = '', 0, []
    env = dict(os.environ, SDL_VIDEODRIVER='dummy', SDL_AUDIODRIVER='dummy', HOME=os.path.join(out, 'home'))
    if prog == 'paulatest': env.update(SDL_AUDIODRIVER='disk', SDL_AUDIO_DISK_OUTPUT_FILE=raw)
    with open(os.path.join(out, 'winuae.log'), 'wb') as log:
        p = subprocess.Popen([exe] + [x for c in cfg for x in ('-s', c)], env=env,
                             cwd=out, stdin=subprocess.DEVNULL, stdout=log, stderr=subprocess.STDOUT)
        try:
            s, stop = None, time.time() + 30
            while not s:
                try: s = socket.create_connection(('127.0.0.1', port + 1), timeout=2)
                except OSError:
                    if time.time() > stop or p.poll() is not None: raise SystemExit('Not connected: WinUAE serial port (TCP %d)' % (port + 1))
                    time.sleep(0.3)
            s.settimeout(0.2); stop = time.time() + limit; quiet = time.time()
            while time.time() < stop and p.poll() is None and not (end and re.search(end, text)):
                try:
                    text += s.recv(4096).decode('latin-1').replace('\r', ''); quiet = time.time()
                    with open(os.path.join(out, 'serial.txt'), 'w') as f: f.write(text)
                except socket.timeout: pass
                if not end and shots and time.time() - quiet > 15: break
                m = [x for x in re.finditer(pic + r'[^\n]*\n', text)] if pic else []
                if len(m) > seen:
                    seen = len(m); name = re.sub(r'\W+', '-', m[-1].group(1)); png = os.path.join(out, name + '.png')
                    time.sleep(1)
                    subprocess.run([sys.executable, '-I', gdbrsp, str(port), os.path.join(out, 'gdb.txt'), 'mon:screenshot ' + png, 'detach'], stdout=subprocess.DEVNULL, timeout=60)
                    if name not in [x[0] for x in shots]: shots.append((name, png))
        finally:
            p.terminate()
            try: p.wait(10)
            except subprocess.TimeoutExpired: p.kill()
    with open(os.path.join(out, 'serial.txt'), 'w') as f: f.write(text)
    ok = bool(re.search(end, text) if end else shots)
    if ok and prog == 'paulatest': text = text.rstrip('\n') + '\n[attach] ' + ' '.join('%.3f' % v for v in attach(44100, *recorded(raw))) + '\n'
    return text, shots, ok


def recorded(raw):
    """SDL's file of WinUAE's sound (16 bits, stereo) -> left, right: without the blocks of 1024 zeros that SDL writes when
    WinUAE has nothing ready"""
    d = open(raw, 'rb').read()
    d = b''.join(x for x in (d[i:i + 4096] for i in range(0, len(d) - 4095, 4096)) if any(x))
    a = struct.unpack('<%dh' % (len(d) // 2), d)
    return a[::2], a[1::2]


def attach(rate, left, right):
    """bench/paulatest's E1 and E2 in a recording that holds E1 as its last sound on the right -> [E1: ms from one start of the
    envelope to the next, its level at 1/8, 3/8, 5/8 and 7/8 of that time to its highest; E2: ms a cycle of each period, ms each
    period lasts]"""
    from statistics import mean, median
    w = round(rate * 32 * 254 / 3546895)                     # a cycle of E1's sine; a channel can rest on its last value: swing, not height
    swing = lambda x: [max(x[i:i + w]) - min(x[i:i + w]) for i in range(0, len(x) - w, w // 4)]
    def stretch(lv, a, step):                                # from a on, until 0.2 s without sound
        quiet = 0
        while 0 <= a < len(lv) and quiet * (w // 4) < 0.2 * rate:
            quiet = quiet + 1 if lv[a] < 600 else 0
            a += step
        return a - step * quiet
    r, l = swing(right), swing(left)
    last = max(i for i, v in enumerate(r) if v >= 600)
    e1 = r[max(stretch(r, last, -1), 0):last]
    top = max(e1)
    turns = [i for i in range(4, len(e1)) if e1[i] < top / 4 and e1[i - 4] > top * 3 / 4]
    turns = [i for i, was in zip(turns, [-99] + turns) if i - was > 8]
    turn = mean(b - a for a, b in zip(turns, turns[1:]))
    at = [mean(e1[round(a + turn * (k + 0.5) / 4)] for a in turns[:-1]) / top for k in range(4)]
    b = next(i for i in range(last + 20, len(l)) if l[i] >= 600)
    x = left[b * (w // 4):stretch(l, b, 1) * (w // 4)]
    deep = min(x[:4 * w]) / 4
    up, low = [], False                                      # zeros crossed upwards, each after a swing well below
    for i in range(1, len(x)):
        low = low or x[i] < deep
        if low and x[i - 1] < 0 <= x[i]: up.append(i - 1 + x[i - 1] / (x[i - 1] - x[i])); low = False
    cyc = [(q - p) * 1000 / rate for p, q in zip(up, up[1:])]
    mid = (min(cyc) + max(cyc)) / 2
    cuts = [i for i in range(1, len(cyc)) if (cyc[i] > mid) != (cyc[i - 1] > mid)]
    runs = [cyc[p:q] for p, q in zip(cuts, cuts[1:])]
    fast, slow = [c for c in runs if c[0] < mid], [c for c in runs if c[0] > mid]
    return [turn * (w // 4) * 1000 / rate, *at] + [median(v for c in part for v in c) for part in (fast, slow)] + [mean(map(sum, part)) for part in (fast, slow)]


def store(prog, chip, text, shots, version):
    """the run's lines and pictures as references: tests/ref/winuae/<prog>-<chip>.txt, <prog>-<chip>-<name>.ppm.gz"""
    from shrtest_winuae import read_png
    os.makedirs(REF, exist_ok=True)
    base = os.path.join(REF, '%s-%s' % (prog, chip))
    with open(base + '.txt', 'w') as f:
        f.write('# bench/%s in WinUAE %s by bench/winref.py: chipset=%s, PAL, 68020, 4 MB chip RAM, collision_level=full\n' % (prog, version, chip))
        f.write(''.join(x + '\n' for x in text.split('\n') if x.startswith('[')))
    for name, png in shots:
        w, h, rows = read_png(png)
        with open('%s-%s.ppm.gz' % (base, name), 'wb') as f:
            f.write(gzip.compress(b'P6\n%d %d\n255\n' % (w, h) + b''.join(bytes(c) for r in rows for c in r), 9, mtime=0))


def lines(prog, chip):
    """the stored lines of a program, without the head"""
    return [x for x in open(os.path.join(REF, '%s-%s.txt' % (prog, chip))).read().split('\n') if x.startswith('[')]


def numbers(prog, chip, rx):
    """what rx's group matches in the stored lines, as hexadecimal numbers"""
    return [int(m, 16) for m in re.findall(rx, '\n'.join(lines(prog, chip)))]


def ppm(path):
    b = gzip.open(path).read() if path.endswith('.gz') else open(path, 'rb').read()
    _, wh, _, d = b.split(b'\n', 3)
    return (*map(int, wh.split()), d)


def compare(path, prog, chip, name, first=0x2C, count=256, hs=0x81, width=320, step=2, half=False, rgb332=False, rows=None, skip=None, top=25):
    """a screendump of the port against WinUAE's picture of the same frame -> (the pixels that differ, as (X, Y, lores x,
    line, WinUAE's colour, the port's)), how many were compared). The port shows the beam lines first to first + count on the
    screen's height and the window, from hs and width lores pixels wide, in the middle, step super-hires pixels a pixel. WinUAE's picture
    has four columns a lores pixel, position $81 at column 152, and beam line top (PAL 25, NTSC 20) in row 0. A lores pixel's
    colour is its last column's (a colour set within a line shows half a lores pixel late on AGA); half: the column itself, for
    finer pixels. rgb332: the port shows 256 colours; rows: only the rows above it; skip(x, line): left out."""
    from check_shrtest import rgb332 as table
    w, h, d = ppm(path)
    rw, rh, r = ppm(os.path.join(REF, '%s-%s-%s.ppm.gz' % (prog, chip, name)))
    ox, bad, n, memo = (w - width * 4 // step) // 2, [], 0, {}
    cols = []                                                # X, lores x, WinUAE's column
    for X in range(w):
        s = (X - ox) * step
        c = 152 + (hs - 0x81) * 4 + (s if half else s | 3)
        if 0 <= c < rw: cols.append((X, s // 4, c * 3))
    a, b = cols[0][0] * 3, cols[-1][0] * 3 + 3
    for Y in range(rows or h):
        line = first + ((Y + 1) * count - 1) // h
        if not 0 <= line - top < rh: continue
        row = r[(line - top) * rw * 3:(line - top + 1) * rw * 3]
        if row not in memo:
            memo[row] = b''.join(bytes(table(tuple(row[c:c + 3]))) if rgb332 else row[c:c + 3] for _, _, c in cols)
        want, got = memo[row], d[Y * w * 3 + a:Y * w * 3 + b]
        left = [i for i, (_, x, _) in enumerate(cols) if skip and skip(x, line)]
        n += len(cols) - len(left)
        if want == got: continue
        bad += [(cols[i][0], Y, cols[i][1], line, tuple(want[i * 3:i * 3 + 3]), tuple(got[i * 3:i * 3 + 3]))
                for i in sorted(set(range(len(cols))) - set(left)) if want[i * 3:i * 3 + 3] != got[i * 3:i * 3 + 3]]
    return bad, n


def main():
    if len(sys.argv) < 5: sys.exit(__doc__)
    exe, rom, gdbrsp, out = sys.argv[1:5]
    with open(os.path.join(os.path.dirname(os.path.dirname(exe)), 'Info.plist'), 'rb') as f: version = plistlib.load(f)['CFBundleShortVersionString']
    bad = 0
    for x in sys.argv[5:] or list(PROGS):
        prog, _, chip = x.partition('-')
        for chip in [chip] if chip else PROGS[prog][0]:
            text, shots, ok = run(exe, rom, gdbrsp, os.path.join(out, prog + '-' + chip), prog, chip)
            if ok: store(prog, chip, text, shots, version)
            print('%s-%s: %s, %d lines, %d pictures' % (prog, chip, 'stored' if ok else 'NOT AT ITS END, nothing stored', text.count('\n'), len(shots)), flush=True)
            bad += not ok
    sys.exit(1 if bad else 0)


if __name__ == '__main__': main()
