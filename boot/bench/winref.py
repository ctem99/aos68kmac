#!/usr/bin/env python3
"""winref.py winuae rom gdbrsp dir [program[-chip] ...]"""
import gzip, os, plistlib, re, shutil, socket, subprocess, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
HERE = os.path.dirname(os.path.abspath(__file__))
BOOT = os.path.dirname(HERE)
REF = os.path.join(BOOT, 'tests', 'ref', 'winuae')
# program: chip sets, the line that names a picture, the line of its end
PROGS = {'sprtest': (('ecs', 'aga'), r'\[sprtest\] phase (\d) ready', r'\[sprtest\] done'),
         'shrtest': (('ecs', 'aga'), r'\[shrtest\] phase (\d) ready', r'\[shrtest\] done'),
         'agatest': (('aga',), r'\[agatest\] phase (\d) ready', None),
         'wintest': (('aga',), r'\[wintest\] ([^\n]*)', r'\[wintest\] done'),
         'regtest': (('ecs', 'aga'), None, r'\[regs\] done'),
         'copdma': (('ocs', 'ecs', 'aga'), None, r'BLIT interrupts[^\n]*\n'),
         'beamtest': (('ecs', 'aga'), r'\[beamtest\] (\w+): shown', r'\[beamtest\] done')}


def run(exe, rom, gdbrsp, out, prog, chip, more=(), port=23450, limit=600):
    """-> the program's lines, [(name, file of the picture)]"""
    pic, end = PROGS[prog][1:]
    shutil.rmtree(out, ignore_errors=True)
    for x in ('sys/S', 'sys/C', 'home'): os.makedirs(os.path.join(out, x))
    for x in ('uaecon', prog): shutil.copyfile(os.path.join(BOOT, 'out', x), os.path.join(out, 'sys', 'C', x))
    with open(os.path.join(out, 'sys', 'S', 'Startup-Sequence'), 'w') as f: f.write('echo ""\nuaecon\n%s\n' % prog)      # the shell's window: a screen is open, its DMA on, as beside a Workbench
    cfg = ['use_gui=no', 'kickstart_rom_file=' + rom, 'chipset=' + {'ecs': 'ecs'}.get(chip, chip), 'cpu_model=68020', 'chipmem_size=4', 'fastmem_size=2',
           'cachesize=0', 'nr_floppies=0', 'ntsc=false', 'filesystem2=rw,DH0:SYS:%s,0' % os.path.join(out, 'sys'), 'addmem1=0xf70000,0x10000',
           'debugging_features=gdbserver', 'gdb_port=%d' % port, 'cpu_threaded=false', 'unix.serial_port=TCP://127.0.0.1:%d' % (port + 1),
           'gfx_resolution=superhires', 'gfx_linemode=none', 'gfx_width_windowed=1504', 'gfx_height_windowed=600',
           'gfx_autoresolution=0', 'gfx_overscanmode=overscan', 'collision_level=full', *more]
    text, seen, shots = '', 0, []
    with open(os.path.join(out, 'winuae.log'), 'wb') as log:
        p = subprocess.Popen([exe] + [x for c in cfg for x in ('-s', c)], env=dict(os.environ, SDL_VIDEODRIVER='dummy', SDL_AUDIODRIVER='dummy', HOME=os.path.join(out, 'home')),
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
                if not end and text and time.time() - quiet > 15: break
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
    return text, shots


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


def ppm(path):
    b = gzip.open(path).read() if path.endswith('.gz') else open(path, 'rb').read()
    _, wh, _, d = b.split(b'\n', 3)
    return (*map(int, wh.split()), d)


# WinUAE's picture: four columns to a lores pixel, the display window position $81 at column 152; beam line 25 in row 0
def compare(path, prog, chip, name, first=0x2C, count=256, hs=0x81, width=320, step=2, col=None, rows=None, skip=None):
    """a qemu screendump of the port against WinUAE's picture of the same frame -> (pixels that differ, as (X, Y, lores x,
    line, WinUAE's colour, the port's)), pixels compared). Beam lines first to first + count fill the screen's height; the
    window from hs, width lores pixels, stands in the middle at step super-hires pixels to a pixel of the Mac's (2: a lores
    pixel's colour is its last one's, since AGA shows a colour set within a line half a lores pixel late; 1: 1:1). col: what the port's colour table makes of a
    colour; rows: only the rows above it; skip(x, line): left out."""
    w, h, d = ppm(path)
    rw, rh, r = ppm(os.path.join(REF, '%s-%s-%s.ppm.gz' % (prog, chip, name)))
    ox, bad, n, memo = (w - width * 4 // step) // 2, [], 0, {}
    for Y in range(rows or h):
        line = first + ((Y + 1) * count - 1) // h
        y = line - 25
        if not 0 <= y < rh: continue
        for X in range(w):
            s = (X - ox) * step
            c = 152 + (hs - 0x81) * 4 + (s | 3 if step == 2 and width * 4 <= 1280 and prog != 'shrtest' else s)
            if not 0 <= c < rw or skip and skip(s // 4, line): continue
            o = (y * rw + c) * 3
            want = r[o:o + 3]
            if col:
                if want not in memo: memo[want] = bytes(col(tuple(want)))
                want = memo[want]
            n += 1
            o = (Y * w + X) * 3
            if d[o:o + 3] != want: bad.append((X, Y, s // 4, line, tuple(want), tuple(d[o:o + 3])))
    return bad, n


if __name__ == '__main__':
    exe, rom, gdbrsp, out = sys.argv[1:5]
    with open(os.path.join(os.path.dirname(os.path.dirname(exe)), 'Info.plist'), 'rb') as f: version = plistlib.load(f)['CFBundleShortVersionString']
    for x in sys.argv[5:]:
        prog, chip = x.split('-')
        text, shots = run(exe, rom, gdbrsp, os.path.join(out, x), prog, chip)
        store(prog, chip, text, shots, version)
        print(x, len(shots), 'pictures'); print(text)
