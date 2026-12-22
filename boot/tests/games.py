#!/usr/bin/env python3
"""Runs programs from their packages end to end in qemu, one command a program (docs/tests.md "Program runs"):

    python3 -I tests/games.py --hdf <hdf> Lemmings        # one or more names of tests/games/<name>.txt; none: all
    python3 -I tests/games.py --hdf <hdf> --batch 1       # the scripts whose "batch" line says 1
    python3 -I tests/games.py --list

A run: a copy of the test volume with WHDLoad 20.1 (the archive and the pin of test whdload), the package under SYS:Games,
amiga/whdload.py's settings, the Kickstart images the script names, then the program from S:User-Startup on the -kernel bench,
its sound in a WAV. The script says what is pressed and when a screen is taken. Results, always in this form, in
out/tests/games/<name>/: result.txt (one line per mark: start, title, play, sound, quit), each screen as <mark>.png,
A.log, sound.wav; the last line of result.txt goes to the console too. Exit 1 when a mark failed.

Script: lines "word arguments", "#" a comment. Before the line "---":
  title TEXT                 the program's name
  batch N                    its batch in analysis/whdload-rounds.md
  package PATH               the .lha below WHDownload
  slave PATH                 the Slave in the unpacked package: <drawer>/<file>
  options WORD...            further WHDLoad options
  kickstart NAME...          images for DEVS:Kickstarts, from KICK below
  run COMMAND                instead of slave: a Shell command, for programs of AmigaOS (Picasso96 screens: no takeover expected)
  files PATH                 with run: a file or drawer of this machine put under SYS:Games
  put ARCHIVE PATH DEST      with run: a file or drawer out of an .lha below AMINET, written to DEST on the volume; as often as needed
  cd PATH                    with run: the disc in the CD-ROM drive, CD0: (below RTG): an .iso, or a .bin of 2352-byte sectors (track 1)
  shell LINE                 with run: a Shell line before the command; as often as needed
  mac WxHxD                  the Mac's display (default 640x480x8)
  mem MB                     the Mac's RAM (default: the suite's)
  boot WORD...               words for the bench's command line (chipset=ecs chipram=4 agnus=ntsc)
  quit KEY                   the key that ends it (default f10); none: the steps end it (step workbench)
  joystick on                the joystick layer switched on before the start (a Slave that looks for a CD32 pad only then)
After it, the steps, in order:
  wait S                     S seconds
  key KEY [MS]               a key of qemu's sendkey, held MS ms (default 200); KEY-KEY: together
  joy WHAT [MS]              the joystick layer: up down left right fire blue, joined with "+"; the layer is switched on first
  mouse DX DY [N]            the mouse moved N times (default 1); button left|right [MS]: a button held
  click X Y [N]              the pointer (red) moved to X, Y and the left button clicked N times (default 1); point X Y: moved only
  type TEXT                  the characters of TEXT, one key each (US keymap)
  repeat N STEP              a step N times
  until S COND [: STEP [| STEP] [/ T]]
                             wait up to S seconds for COND, with STEP done again and again; with T, COND has T seconds after
                             each STEP before the next one (an input that is only late is not given twice); with "|" the
                             two in turn (down | up: a cursor that went one row too far comes back); COND one of
                               diw XXXX/XXXX   a frame logged with that DIWSTRT/DIWSTOP from here on
                               log REGEX       that in the console log from here on
                               change P        more than P % of the screen other than the last mark's
                               still P         less than P % of the screen other than 2 s before
                               colours N       more than N colours on the screen
                               area RRGGBB P   more than P % of the screen in that colour
                             the last four with "in X Y W H" behind them: that part of the screen only, in the Mac's pixels
  mark NAME [N] [: COND]     the screen NAME.png, with more than N colours (default 4) and other than the last mark's; with
                             COND (change, colours, area) that met by the same picture instead of "other than the last"
  moved NAME P [in X Y W H] [: COND]
                             the screen NAME.png, with more than P % other than the last mark's (the program followed a step)
  workbench S                wait up to S seconds for the Workbench's window title: the program returned to the Shell; the mark quit
  measure NAME S             S seconds (none of the steps' input): renderer, ticks, sound level of that time"""
import argparse, os, re, shlex, struct, subprocess, sys, threading, time, zlib

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import run as R
import qemu as Q
import pins as PIN

SCRIPTS = os.path.join(HERE, 'games')
GOUT = os.path.join(R.TOUT, 'games')
AMINET = '/Volumes/osport/resources/soft/amigaos/m68k/aminet-games'
RTG = '/Volumes/osport/resources/soft/amigaos/m68k/rtg-games'
DUMPS = '/Volumes/osport/resources/dumps/amiga/kickstarts'
JOY = {'up': 'kp_8', 'down': 'kp_5', 'left': 'kp_4', 'right': 'kp_6', 'fire': 'spc', 'blue': 'kp_0'}   # cart/adb.c joy_keys
BUTTON = {'left': 1, 'right': 2}                           # HMP mouse_button: bit 0 left, bit 1 right
SHIFTED = dict(zip('!@#$%^&*()_+:"?><|~', ('1', '2', '3', '4', '5', '6', '7', '8', '9', '0', 'minus', 'equal', 'semicolon', 'apostrophe', 'slash', 'dot', 'comma', 'backslash', 'grave_accent')))
NAMED = {' ': 'spc', '-': 'minus', '=': 'equal', '.': 'dot', ',': 'comma', '/': 'slash', ';': 'semicolon', "'": 'apostrophe', '\\': 'backslash', '`': 'grave_accent'}
VIA_US, TICK, FRAME = 1307 / 1024, 200, 15650              # VIA clock in us; VIA clocks of a tick and a 50 Hz frame (cart/vecs.c)
HB = re.compile(r'\[hb\] t (\w+) frame (\w+) [^\n]*? wr (\w+) [^\n]*? blit (\w+) [^\n]*? rnd (\w+)/(\w+)/(\w+)/(\w+)\n')


def read_script(name):
    """(settings, steps) of tests/games/<name>.txt; raises R.Fail on a line it does not know"""
    path = os.path.join(SCRIPTS, name + '.txt')
    R.check(os.path.exists(path), 'Not found: %s' % path)
    head, steps, body = {'options': '', 'boot': '', 'kickstart': '', 'quit': 'f10', 'title': name, 'batch': '', 'joystick': '',
                          'mac': '640x480x8', 'mem': '', 'cd': '', 'put': [], 'shell': []}, [], False
    for n, l in enumerate(open(path), 1):
        l = l.split('#')[0].strip()
        if not l: continue
        if l == '---': body = True; continue
        w, _, rest = l.partition(' ')
        ok = w in STEPS if body else w in ('title', 'batch', 'package', 'slave', 'options', 'kickstart', 'run', 'files', 'boot', 'quit', 'joystick',
                                              'mac', 'mem', 'cd', 'put', 'shell')
        R.check(ok, 'Not a line of a script: %s:%d: %s' % (path, n, l))
        if body: steps.append(l)
        elif w in ('put', 'shell'): head[w].append(rest.strip())
        else: head[w] = rest.strip()
    R.check(('slave' in head and 'package' in head) != ('run' in head), 'Neither a package with its slave nor a command: %s' % path)
    return head, steps


def png(path, img):
    w, h, px = img
    chunk = lambda t, d: struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d))
    rows = b''.join(b'\0' + px[y * w * 3:(y + 1) * w * 3] for y in range(h))
    with open(path, 'wb') as f:
        f.write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0)) + chunk(b'IDAT', zlib.compress(rows)) + chunk(b'IEND', b''))


def level(path, a, b):
    """(peak, share of the 20 ms windows with a peak above 500) of the WAV's bytes a to b, 16-bit stereo"""
    with open(path, 'rb') as f:
        rate = struct.unpack('<I', f.read(28)[24:28])[0]
        a = max(44, a - (a - 44) % 4)
        f.seek(a)
        d = f.read(max(0, b - a) // 4 * 4)
    x = struct.unpack('<%dh' % (len(d) // 2), d)
    w = rate // 50 * 2
    p = [max(max(x[i:i + w]), -min(x[i:i + w])) for i in range(0, len(x) - w + 1, w)]
    return (max(p), sum(1 for v in p if v > 500) / len(p)) if p else (0, 0.0)


def iso(src, dst):
    """the data of a track of 2352-byte sectors (mode 1: 16 bytes sync and header, 2048 of data) as an ISO image"""
    with open(src, 'rb') as f, open(dst, 'wb') as o:
        while True:
            b = f.read(2352 * 4096)
            if not b: break
            R.check(b[:12] == b'\0' + b'\xff' * 10 + b'\0' and b[15] == 1, 'Not a track of mode 1 sectors: %s' % src)
            o.write(b''.join(b[i + 16:i + 2064] for i in range(0, len(b), 2352)))
    return dst


def kickstart(name, d):
    """the files of DEVS:Kickstarts for WHDLoad's image name: the ROM and its .RTB (WHDLoad checks that the two belong together)"""
    rom, rtb = KICK[name]
    for p in (rom, rtb): R.check(os.path.exists(p), 'Not found: %s (Kickstart image %s)' % (p, name))
    return [(rom, 'Devs/Kickstarts/' + name), (rtb, 'Devs/Kickstarts/' + name + '.RTB')]


SKICK = os.environ.get('SKICK', '/Volumes/osport/resources/os/install/amigaos/AmigaOS-4.1-FE/Pegasos2InstallCD-53.54/_Dedump/lha_skick346/Kickstarts')
KICK = {'kick40068.A1200': (os.path.join(R.BOOT, 'cart', 'ks.rom'), os.path.join(SKICK, 'kick40068.A1200.RTB')),
        'kick34005.A500': (DUMPS + '/Kick13/Kickstart v1.3 r34.005 (1987-12)(Commodore)(A500-A1000-A2000-CDTV)[!].rom', os.path.join(SKICK, 'kick34005.A500.RTB'))}


class Run:
    """one program's run; its methods do_<word> are the steps"""
    def __init__(self, args, name):
        self.args, self.name = args, name
        self.head, self.steps = read_script(name)
        self.d = os.path.join(GOUT, name)
        self.lines, self.figs, self.joy, self.last, self.bad = [], [], False, None, None

    def say(self, mark, ok, text):
        self.lines.append('%-6s %-5s %6.1f s  %s' % (mark, 'ok' if ok else 'BAD', time.time() - self.t0, text))
        if self.args.verbose: print('%s: %s' % (self.name, self.lines[-1]), flush=True)

    # ---- the volume
    def volume(self):
        h, t, files = self.head, os.path.join(self.d, 'x'), []
        os.makedirs(t)
        if 'run' not in h:
            R.sh(['lha', 'xqw=' + t, R.WHDLOAD_LHA, 'WHDLoad/C/WHDLoad', 'WHDLoad/S/WHDLoad.prefs'])
            whd = os.path.join(t, 'WHDLoad', 'C', 'WHDLoad')
            R.check(PIN.sha256(whd) == [s for p, s, _ in PIN.VOLUME if p == 'C/WHDLoad'][0], 'Not the pinned WHDLoad: %s' % whd)
            files = [(whd, 'c/WHDLoad'), (os.path.join(t, 'WHDLoad', 'S', 'WHDLoad.prefs'), 's/WHDLoad.prefs')]
        hdf = R.prep_hdf(self.args, self.d, files)
        R.sh([R.XDF, hdf, 'makedir', 'Games'])
        if 'run' in h:
            if 'files' in h: R.sh([R.XDF, hdf, 'write', h['files'], 'Games/' + os.path.basename(h['files'])])
            for l in h['put']: self.put(hdf, t, *shlex.split(l))
            if h['cd']:
                src = os.path.join(RTG, h['cd'])
                self.disc = src if src.endswith('.iso') else iso(src, os.path.join(self.d, 'cd.iso'))
                R.fs_install(hdf)
            return hdf, h['shell'] + [h['run']]
        p = os.path.join(t, 'p')
        os.makedirs(p)
        R.sh(['lha', 'xqw=' + p, os.path.join(R.WHDOWNLOAD, h['package'])])
        drawer, slave = h['slave'].split('/')
        R.check(os.path.exists(os.path.join(p, drawer, slave)), 'Not in the package: %s' % h['slave'])
        for f in (drawer, drawer + '.info'):
            if os.path.exists(os.path.join(p, f)): R.sh([R.XDF, hdf, 'write', os.path.join(p, f), 'Games/' + f])
        if h['kickstart']:
            subprocess.run([R.XDF, hdf, 'makedir', 'Devs/Kickstarts'], capture_output=True)      # there already on some volumes
            for k in h['kickstart'].split():
                for src, dst in kickstart(k, t): R.sh([R.XDF, hdf, 'write', src, dst])
        R.sh(R.PY + [os.path.join(R.BOOT, 'amiga', 'whdload.py'), hdf])
        return hdf, ['cd SYS:Games/' + drawer, ('WHDLoad %s PRELOAD NoVBRMove SplashDelay=-1 %s' % (slave, h['options'])).strip()]

    def put(self, hdf, t, lha, path, dest):
        d = os.path.join(t, lha[:-4])
        if not os.path.isdir(d):
            os.makedirs(d)
            R.sh(['unar', '-q', '-D', '-o', d, os.path.join(AMINET, lha)])      # Latin-1 names whole; lha drops them on a Mac volume
        R.check(os.path.exists(os.path.join(d, path)), 'Not in %s: %s' % (lha, path))
        up = dest.split('/')[:-1]
        for i in range(len(up)): subprocess.run([R.XDF, hdf, 'makedir', '/'.join(up[:i + 1])], capture_output=True)    # there already
        R.sh([R.XDF, hdf, 'write', os.path.join(d, path), dest])

    # ---- screens and conditions
    def part(self, a):
        """the arguments before "in X Y W H" and that part of the screen, (x, y, w, h) or None"""
        a, _, p = a.partition(' in ')
        return a.strip(), tuple(int(x) for x in p.split()) if p else None

    def crop(self, img, p):
        if not p: return img
        x, y, w, h = p
        R.check(x + w <= img[0] and y + h <= img[1], 'Not on the screen of %d x %d: the part %d %d %d %d' % (img[:2] + p))
        return w, h, b''.join(img[2][(j * img[0] + x) * 3:(j * img[0] + x + w) * 3] for j in range(y, y + h))

    def screen(self, name=None):
        p = os.path.join(self.d, (name or 'now') + '.ppm')
        img = self.q.screendump(p)
        if name: png(p[:-4] + '.png', img); os.remove(p)
        return img

    def met(self, cond, at, old, img=None):
        """is the condition met? at: the log's length at the step's start; old: [screen of the test before, its time];
        img: the picture to look at, else the screen now"""
        w, _, arg = cond.partition(' ')
        if w == 'diw': return bool(re.search(r'\[vecs\] frame [^\n]* diw %s/' % re.escape(arg.lower()), self.q.log()[at:]))
        if w == 'log': return bool(re.search(arg, self.q.log()[at:]))
        arg, p = self.part(arg)
        img = self.crop(img or self.screen(), p)
        if w == 'change': return self.last is not None and 100 * Q.compare(img, self.crop(self.last, p)) > float(arg)
        if w == 'area':
            c, n = arg.split()
            one = img[:2] + (bytes.fromhex(c) * (img[0] * img[1]),)
            return 100 * (1 - Q.compare(img, one)) > float(n)
        if w == 'colours': return Q.colours(img) > int(arg)
        if w == 'still':
            if old and time.time() - old[1] < 2: return False
            r = bool(old) and 100 * Q.compare(img, old[0]) < float(arg)
            old[:] = [img, time.time()]
            return r
        raise R.Fail('Not a condition: %s' % cond)

    # ---- the steps
    def step(self, l):
        w, _, rest = l.partition(' ')
        getattr(self, 'do_' + w)(rest.strip())

    def do_wait(self, a): time.sleep(float(a))

    def do_key(self, a):
        k, _, ms = a.partition(' ')
        ms = int(ms or 200)
        # qemu waits MS after every press and every release of a sendkey (ui/input-legacy.c qmp_send_key) and queues what
        # comes in that time: keys sent faster than that arrive later and later (an "until" with fire, 10 s into the level)
        time.sleep(max(0, getattr(self, 'keys_end', 0) - time.time()))
        self.keys_end = time.time() + 2 * (k.count('-') + 1) * ms / 1000
        self.q.sendkey(k, ms)
        time.sleep(ms / 1000 + 0.15)

    def layer(self):
        for _ in range(3):                               # a key sent under a high host load can go missing (no ADB key event)
            at = len(self.q.log())
            self.q.sendkey('ctrl-meta_l-j')
            self.joy = bool(self.q.wait_log(r'\[vecs\] joystick layer on', 5, start=at))
            if self.joy: return
        raise R.Fail('Not switched on: the joystick layer')

    def do_joy(self, a):
        if not self.joy: self.layer()
        what, _, ms = a.partition(' ')
        self.do_key('-'.join(JOY[x] for x in what.split('+')) + (' ' + ms if ms else ''))

    def do_mouse(self, a):
        v = [int(x) for x in a.split()]
        for _ in range(v[2] if len(v) > 2 else 1):
            self.q.mouse_move(v[0], v[1])
            time.sleep(0.1 + max(map(abs, v[:2])) / 1000)    # a report moves 63 at most; two steps sent close together are one sum

    def do_button(self, a):
        b, _, ms = a.partition(' ')
        self.q.mouse_button(BUTTON[b])
        time.sleep(int(ms or 200) / 1000)
        self.q.mouse_button(0)
        time.sleep(0.15)

    def do_point(self, a):
        x, y = map(int, a.split())
        p = self.q.move_to(x, y, os.path.join(self.d, 'now.ppm'))
        R.check(p and abs(p[0] - x) < 5 and abs(p[1] - y) < 5, 'Not at %d, %d: the pointer (%s)' % (x, y, p))

    def do_click(self, a):
        v = [int(x) for x in a.split()]
        self.do_point('%d %d' % tuple(v[:2]))
        for _ in range(v[2] if len(v) > 2 else 1): self.do_button('left 120')

    def do_type(self, a):
        for c in a: self.do_key(('shift-' + c.lower() if c.isupper() else 'shift-' + SHIFTED[c] if c in SHIFTED else NAMED.get(c, c)) + ' 30')

    def do_workbench(self, a):
        end = time.time() + float(a)
        while not R.text_at(self.screen(), 'Workbench'):
            R.check(self.q.alive() and time.time() < end, 'Not back on the Workbench in %s s' % a)
            time.sleep(1)
        R.check(self.q.wait_log(r'\[hb\]', 20, start=len(self.q.log())), 'Not alive on the Workbench: no heartbeat')
        self.say('quit', True, 'the Workbench screen back (%d colours)' % Q.colours(self.screen('quit')))

    def do_repeat(self, a):
        n, _, l = a.partition(' ')
        for _ in range(int(n)): self.step(l)

    def do_until(self, a):
        s, _, rest = a.partition(' ')
        cond, _, l = rest.partition(' : ')
        l, _, gap = l.partition(' / ')
        ways = [x.strip() for x in l.split(' | ') if x.strip()]
        at, old, end, again = len(self.q.log()), [], time.time() + float(s), 0
        while not self.met(cond.strip(), at, old):
            R.check(self.q.alive(), 'Not running: qemu')
            R.check(time.time() < end, 'Not met in %s s: %s' % (s, cond.strip()))
            if ways and time.time() >= again:
                self.step(ways[0])
                ways.append(ways.pop(0))
                again = time.time() + float(gap or 0)
            else: time.sleep(0.3)

    def do_mark(self, a):
        a, _, cond = a.partition(' : ')
        name, _, n = a.strip().partition(' ')
        img = self.screen(name)
        c, off = Q.colours(img), 100 * Q.compare(img, self.last) if self.last else 100.0
        old, self.last = self.last, img
        ok = c > int(n or 4) and (off > 1 or bool(cond))
        self.say(name, ok, '%d colours, %.0f %% other than the mark before' % (c, off))
        R.check(ok, 'Not a screen of its own: %s (%d colours, %.1f %% other than the mark before)' % (name, c, off))
        self.shows(name, cond, img, old)

    def shows(self, name, cond, img, old):
        """the condition behind a mark, on the mark's own picture; "change" there is against the mark before (old)"""
        if not cond: return
        self.last, last = old, self.last
        ok = self.met(cond.strip(), 0, None, img)
        self.last = last
        if not ok: self.say(name, False, 'not met: %s' % cond.strip())
        R.check(ok, 'Not on the screen of %s: %s' % (name, cond.strip()))

    def do_moved(self, a):
        a, _, cond = a.partition(' : ')
        a, part = self.part(a)
        name, p = a.split()
        img = self.screen(name)
        off = 100 * Q.compare(self.crop(img, part), self.crop(self.last, part))
        old, self.last = self.last, img
        where = 'the screen' + (' at %d %d %d %d' % part if part else '')
        self.say(name, off > float(p), '%.0f %% of %s other after the input' % (off, where))
        R.check(off > float(p), 'Not followed: the input before %s (%.1f %% of %s other)' % (name, off, where))
        self.shows(name, cond, img, old)

    def hb(self):
        """the last heartbeat: ticks, frames, trapped writes, blits, the renderer's VIA clocks, rows, full redraws, longest"""
        m = HB.findall(self.q.log())
        return [int(x, 16) for x in m[-1]] if m else None

    def do_measure(self, a):
        """from the first heartbeat after the step's start to the last one of its S seconds (every 5 s)"""
        name, s = a.split()
        n = len(HB.findall(self.q.log()))
        end = time.time() + 12
        while len(HB.findall(self.q.log())) == n and time.time() < end: time.sleep(0.1)
        h0, w0 = self.hb(), os.path.getsize(self.wav)
        time.sleep(float(s))
        h1, w1 = self.hb(), os.path.getsize(self.wav)
        R.check(h0 and h1 and h1[1] > h0[1], 'Not measured: no heartbeat in %s s (%s)' % (s, name))
        fr = h1[1] - h0[1]
        tk = fr * FRAME / TICK
        peak, share = level(self.wav, w0, w1)
        self.sound = max(getattr(self, 'sound', (0, 0.0, '')), (peak, share, name))
        x = '%s: renderer %.0f %% of the time, longest %.1f ms, ticks lost %.0f %%, %.0f trapped writes and %.0f blits a frame, sound peak %d, %.0f %% of the time' % (
            name, 100 * (h1[4] - h0[4]) / (fr * FRAME), h1[7] * VIA_US / 1000, max(0, 100 * (1 - (h1[0] - h0[0]) / tk)), (h1[2] - h0[2]) / fr, (h1[3] - h0[3]) / fr, peak, 100 * share)
        self.figs.append(x)
        self.say('figure', True, x)

    # ---- the run
    def start(self):
        q, whd = self.q, 'run' not in self.head
        on = q.wait_log(r'SetSwitch on', 200)            # the Workbench screen WHDLoad's splash window opens; with run, the program's or Workbench's
        R.check(on, 'Not shown: a Workbench screen')
        time.sleep(4)
        shot = self.screen('splash' if whd else 'start')
        if self.head['joystick']: self.layer()
        if whd: self.last = shot                         # with run it may be the program's own already
        if whd:
            at, took = len(q.log()), None
            for _ in range(5):
                q.sendkey('ret')                         # answers the splash window
                took = q.wait_log(r'\[vecs\] VBR 0 virtual', 12, start=at)
                if took: break
            R.check(took, 'Not taken over: the machine, after Return in the splash window')
        self.say('start', True, 'taken over ("VBR 0 virtual")' if whd else 'the Workbench screen on')

    def quit(self):
        q, k = self.q, self.head['quit']
        at, back = len(q.log()), None
        for _ in range(3):
            q.sendkey(k, 300)
            if 'run' not in self.head: back = q.wait_log(r'SetSwitch on', 20, start=at)
            else:                                        # no takeover to come back from: another screen than the last mark's
                time.sleep(5)
                back = 100 * Q.compare(self.screen(), self.last) > 1
            if back: break
        R.check(back, 'Not back on the Workbench screen after %s' % k)
        R.check(q.wait_log(r'\[hb\]', 20, start=len(q.log())), 'Not alive after %s: no heartbeat' % k)
        time.sleep(6)                                    # LoadWB after the program's return
        img = self.screen('quit')
        self.say('quit', Q.colours(img) > 2, '%s, the Workbench screen back (%d colours)' % (k, Q.colours(img)))
        R.check(Q.colours(img) > 2, 'Not the Workbench after %s: one colour' % k)

    def go(self):
        import shutil
        if os.path.isdir(self.d): shutil.rmtree(self.d)
        os.makedirs(self.d)
        self.t0, self.wav = time.time(), os.path.join(self.d, 'sound.wav')
        try:
            hdf, lines = self.volume()
            us = os.path.join(self.d, 'User-Startup')
            with open(us, 'w') as f: f.write(''.join(l + '\n' for l in lines))
            subprocess.run([R.XDF, hdf, 'delete', 's/User-Startup'], capture_output=True)        # none on the test volume
            R.sh([R.XDF, hdf, 'write', us, 's/User-Startup'])
            extra = ['-append', self.head['boot']] if self.head['boot'] else []
            if self.args.icount: extra += ['-icount', R.SPEED_ICOUNT]
            if self.head['cd']: extra += R.cdrom(3, self.disc)
            with Q.Qemu('games-' + self.name, self.d, R.bench_args(hdf, self.head['mac']) + extra, mem=int(self.head['mem'] or 0) or None, bios=False, console='A', audio_wav=self.wav) as q:
                self.q, self.t0 = q, time.time()
                try:
                    self.start()
                    for l in self.steps:
                        try: self.step(l)
                        except R.Fail as e: raise R.Fail('%s (step "%s")' % (e, l))
                        R.no_bad(q)
                    if hasattr(self, 'sound'):
                        self.say('sound', self.sound[0] > 500, 'peak %d, %.0f %% of the time (%s)' % (self.sound[0], 100 * self.sound[1], self.sound[2]))
                    if self.head['quit'] != 'none': self.quit()
                    R.no_bad(q)
                    if hasattr(self, 'sound'): R.check(self.sound[0] > 500, 'Not heard: any sound in the measured times')
                except R.Fail:
                    try: self.screen('failed')
                    except Exception: pass
                    try: open(os.path.join(self.d, 'registers.txt'), 'w').write(q.mon.cmd('info registers'))
                    except Exception: pass
                    raise
        except Exception as e:
            self.bad = str(e) if isinstance(e, R.Fail) else 'Not completed: %r' % e
        if not self.args.keep:
            for f in ('wb.hdf', 'now.ppm', 'cd.iso'):
                if os.path.exists(os.path.join(self.d, f)): os.remove(os.path.join(self.d, f))
            shutil.rmtree(os.path.join(self.d, 'x'), ignore_errors=True)
        log = ''
        if os.path.exists(os.path.join(self.d, 'A.log')): log = open(os.path.join(self.d, 'A.log'), encoding='latin-1').read()
        said = re.findall(r'\[(?:alert|exc|crash|istack)\][^\r\n]*', log)
        self.lines += ['log    %s' % s for s in said[:10]]
        done = [l.split()[0] for l in self.lines if l.split()[1:2] == ['ok'] and not l.startswith('figure')]
        last = '%-22s %s  %s' % (self.name, 'FAIL' if self.bad else 'PASS', self.bad if self.bad else ', '.join(done))
        with open(os.path.join(self.d, 'result.txt'), 'w') as f: f.write('\n'.join([self.head['title']] + self.lines + [last]) + '\n')
        print(last, flush=True)
        return not self.bad


STEPS = [m[3:] for m in dir(Run) if m.startswith('do_')]


def main():
    ap = argparse.ArgumentParser(description='Runs programs from their packages end to end in qemu.')
    ap.add_argument('names', nargs='*')
    ap.add_argument('--hdf', default=os.environ.get('TEST_HDF'))
    ap.add_argument('--batch')
    ap.add_argument('--list', action='store_true')
    ap.add_argument('-j', type=int, default=1, help='runs beside each other (default 1: the figures of "measure" count only then)')
    ap.add_argument('--keep', action='store_true', help='keep the volume and the unpacked package')
    ap.add_argument('--icount', action='store_true', help='qemu counts instructions (32 ns each): figures that do not follow the host')
    ap.add_argument('-v', dest='verbose', action='store_true', help='each mark as it is reached')
    args = ap.parse_args()
    every = sorted(f[:-4] for f in os.listdir(SCRIPTS) if f.endswith('.txt'))
    if args.list:
        for n in every: h = read_script(n)[0]; print('%-22s %-3s %s' % (n, h['batch'], h['title']))
        return 0
    names = args.names or [n for n in every if not args.batch or read_script(n)[0]['batch'] == args.batch]
    if not args.hdf or not os.path.exists(args.hdf): print('Not started: no Workbench volume image (--hdf or TEST_HDF)'); return 2
    if not os.path.exists(os.path.join(R.OUT, 'vecs.elf')): print('Not started: no build (tests/run.py or make all p96)'); return 2
    runs, res = [Run(args, n) for n in names], []
    slots = threading.Semaphore(max(1, args.j))
    def one(r):
        with slots: res.append(r.go())
    th = [threading.Thread(target=one, args=(r,)) for r in runs]
    for t in th: t.start(); time.sleep(0.5)
    for t in th: t.join()
    print('%d of %d passed' % (sum(res), len(runs)))
    return 0 if all(res) else 1


if __name__ == '__main__':
    try: sys.exit(main())
    except R.Fail as e: sys.exit(str(e))
