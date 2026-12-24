#!/usr/bin/env python3
"""Runs programs from their packages end to end in qemu, one command a program (docs/tests.md "Program runs"):

    python3 -I tests/games.py --hdf <hdf> Lemmings        # one or more names of tests/games/<name>.txt; none: all
    python3 -I tests/games.py --hdf <hdf> --batch 1       # the scripts whose "batch" line says 1
    python3 -I tests/games.py --hdf <hdf> --times 5 -j 5 Lemmings   # five runs at once: every mark must be the same machine
    python3 -I tests/games.py --hdf <hdf> --collect       # every script to its end or failure, then the failures by kind
    python3 -I tests/games.py --hdf <hdf> --proof Lemmings          # each mark's steps without their input first: they must fail
    python3 -I tests/games.py --hdf <hdf> --mute Lemmings           # the whole script without its input: it must fail
    python3 -I tests/games.py --hdf <hdf> --find play Lemmings      # the memory cells that follow the input before the mark "play"
    python3 -I tests/games.py --open Lemmings regs mem:c0:32        # gdbrsp.py's commands on the machine a failed run left
    python3 -I tests/games.py --list

A run: a copy of the test volume with WHDLoad 20.1 (the archive and the pin of test whdload), the package under SYS:Games,
amiga/whdload.py's settings, the Kickstart images the script names, then the program from S:User-Startup on the -kernel bench,
its sound in a WAV. The machine is saved where the program takes over (out/tests/games-start/<name>, made again when the build,
the volume or the head of the script is another) and every run goes on from there in the guest's own time (guest.py): a step's
seconds are 50 frames of the machine each, whatever the host has to do, and the same input meets the same instruction in every
run. The script says what is pressed and when a screen is taken. Results, always in this form, in
out/tests/games/<name>/: result.txt (one line per mark: start, title, play, sound, quit; its second, eight digits for the registers
and the chip memory), A.log, sound.wav; the last line of result.txt goes to the console too. Exit 1 when a mark failed.
Each mark's screen is held against the picture that chipdraw.py draws from the chips' registers and memory; where they differ, the
screen (<mark>.png), the drawn one (<mark>.chips.png) and what the chips held (<mark>.chips) are kept; with --screens every mark's
screen is. A failed run leaves failed/: failed.txt (where the program was, registers, copper lists, the log's end), the screen, and
the machine for --open.

Script: lines "word arguments", "#" a comment. Before the line "---":
  title TEXT                 the program's name
  batch N                    the group it runs with (--batch N)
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
  speed N                    the processor's speed in million instructions a second: 31 (default), 62 or 125, for a program
                             that has too little time on the slower ones; the higher, the longer the run takes on the host
  boot WORD...               words for the bench's command line (chipset=ecs chipram=4 agnus=ntsc)
  quit KEY                   the key that ends it (default f10); none: the steps end it (step workbench)
  joystick on                the joystick layer switched on before the start (a Slave that looks for a CD32 pad only then)
After it, the steps, in order; S: seconds of the guest, MS: its milliseconds:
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
                               mem ADDR SIZE OP VALUE
                                               a cell of memory, b w or l wide, = != < > VALUE or with bits of it (&); numbers
                                               decimal or $hex; old, old+N, old-N: what the cell held at the last mark
                               change P        more than P % of the screen other than the last mark's
                               still P         less than P % of the screen other than 2 s before
                               colours N       more than N colours on the screen
                               area RRGGBB P   more than P % of the screen in that colour
                             the last four with "in X Y W H" behind them: that part of the screen only, in the Mac's pixels
                               mem, change, area and colours joined with "and": all of them, on one picture
  mark NAME [N] [: COND]     the screen, with more than N colours (default 4) and other than the last mark's; with
                             COND (mem, change, colours, area) that met as well instead of "other than the last"
  moved NAME [P [in X Y W H]] [: COND]
                             the screen, with more than P % other than the last mark's, or COND met: the program followed a step
  other N                    from here on up to N rows of a mark may differ from the picture drawn from the chips (the reason: a comment)
  workbench S                wait up to S seconds for the Workbench's window title: the program returned to the Shell; the mark quit
  measure NAME S             S seconds (none of the steps' input): renderer, ticks, sound level of that time"""
import argparse, fcntl, hashlib, json, multiprocessing, os, re, shlex, shutil, socket, struct, subprocess, sys, time, zlib

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import run as R
import qemu as Q
import guest as G
import chipdraw as D
import where as W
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


def read_script(name):
    """(settings, steps) of tests/games/<name>.txt; raises R.Fail on a line it does not know"""
    path = os.path.join(SCRIPTS, name + '.txt')
    R.check(os.path.exists(path), 'Not found: %s' % path)
    head, steps, body = {'options': '', 'boot': '', 'kickstart': '', 'quit': 'f10', 'title': name, 'batch': '', 'joystick': '',
                          'mac': '640x480x8', 'mem': '', 'speed': '31', 'cd': '', 'put': [], 'shell': []}, [], False
    for n, l in enumerate(open(path), 1):
        l = l.split('#')[0].strip()
        if not l: continue
        if l == '---': body = True; continue
        w, _, rest = l.partition(' ')
        ok = w in STEPS if body else w in ('title', 'batch', 'package', 'slave', 'options', 'kickstart', 'run', 'files', 'boot', 'quit', 'joystick',
                                              'mac', 'mem', 'speed', 'cd', 'put', 'shell')
        R.check(ok, 'Not a line of a script: %s:%d: %s' % (path, n, l))
        if body: steps.append(l)
        elif w in ('put', 'shell'): head[w].append(rest.strip())
        else: head[w] = rest.strip()
    R.check(('slave' in head and 'package' in head) != ('run' in head), 'Neither a package with its slave nor a command: %s' % path)
    R.check(head['speed'] in SPEEDS, 'Not a speed of the processor (%s): %s in %s' % (', '.join(SPEEDS), head['speed'], path))
    return head, steps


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
    def __init__(self, args, name, nr=1):
        self.args, self.name, self.keys_end = args, name, 0
        self.head, self.steps = read_script(name)
        self.d = os.path.join(GOUT, name + ('.%d' % nr if nr > 1 else ''))
        self.lines, self.figs, self.joy, self.last, self.bad = [], [], False, None, None
        self.mute, self.other, self.faults, self.pc = args.mute, 0, [], ''      # mute: the inputs take their time and are not given
        self.cells, self.old = sorted({self.cell_of(c) for l in self.steps for c in re.findall(r'\bmem (\S+ [bwl])\b', l)}), {}

    def say(self, mark, ok, text):
        self.lines.append('%-6s %-5s %6.1f s  %s  %s' % (mark, 'ok' if ok else 'BAD', (self.q.now - self.f0) / G.HZ, self.q.state(os.path.join(self.d, 'now.mem')), text))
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
        """the Mac's screen; with a name kept as <name>.png"""
        img = self.q.screendump(os.path.join(self.d, 'now.ppm'))
        if name: D.png(os.path.join(self.d, name + '.png'), img)
        return img

    def shown(self, name):
        """(the screen after the next render, a word on it): held against the picture drawn from the chips' registers and memory; where
        more rows differ than "other" allows, both pictures and what the chips held are kept, and the run fails at its end"""
        if self.mute: return self.screen(), ''
        img, chips = self.q.drawn(os.path.join(self.d, 'now.ppm'))
        if self.args.screens: D.png(os.path.join(self.d, name + '.png'), img)
        if self.value((BOARD, 4)): return img, ', not drawn beside it: the graphics board\'s screen'
        if not chips: return img, ', not drawn beside it: no picture of the chips'
        try: bad, coarse, mine = D.check(chips, img)
        except D.Unknown as e: return img, ', not drawn beside it: %s' % e
        half = ', %d rows with sprite pixels at the planes\' resolution' % coarse if coarse else ''
        if not bad: return img, ', every row as drawn from the chips' + half
        p = os.path.join(self.d, name)
        D.png(p + '.png', img); D.png(p + '.chips.png', mine)
        with open(p + '.chips', 'wb') as f: f.write(D.pack(chips))
        if len(bad) > self.other:
            self.faults.append('Not as drawn from the chips: %s, %d of %d rows' % (name, len(bad), img[1]))
            self.evidence(self.faults[-1])
        return img, ', %d of %d rows not as drawn from the chips%s%s' % (len(bad), img[1], ' (%d allowed)' % self.other if self.other else '', half)

    # ---- memory
    def cell_of(self, a):
        """(address, bytes) of "ADDR SIZE" """
        at, size = a.split()
        return int(at.replace('$', '0x'), 0), {'b': 1, 'w': 2, 'l': 4}[size]

    def value(self, c): return int.from_bytes(self.q.read(*c), 'big')

    def seen(self):
        """a mark: what "old" means from here on"""
        self.old = {c: self.value(c) for c in self.cells}

    def mem(self, arg):
        at, size, op, v = arg.split()
        c = self.cell_of(at + ' ' + size)
        m = re.fullmatch(r'old([+-]\S+)?|(\S+)', v)
        num = lambda t: int(t.replace('$', '0x'), 0)
        v = num(m[2]) if m[2] else self.old[c] + num(m[1] or '0')
        x = self.value(c)
        self.saw = 'mem %s %s is $%X, was $%X' % (at, size, x, self.old[c])
        return {'=': x == v, '!=': x != v, '<': x < v, '>': x > v, '&': bool(x & v)}[op]

    def met(self, cond, at, old, img=None):
        """is the condition met? at: the log's length at the step's start; old: [screen of the test before, its time];
        img: the picture to look at, else the screen now"""
        both = re.split(r' and (?=(?:mem|change|area|colours) )', cond)
        if len(both) > 1:
            img = img or self.screen()
            return all(self.met(c, at, old, img) for c in both)
        w, _, arg = cond.partition(' ')
        if w == 'diw': return bool(re.search(r'\[vecs\] frame [^\n]* diw %s/' % re.escape(arg.lower()), self.q.log()[at:]))
        if w == 'log': return bool(re.search(arg, self.q.log()[at:]))
        if w == 'mem': return self.mem(arg)
        arg, p = self.part(arg)
        img = self.crop(img or self.screen(), p)
        if w == 'change': return self.last is not None and 100 * Q.compare(img, self.crop(self.last, p)) > float(arg)
        if w == 'area':
            c, n = arg.split()
            one = img[:2] + (bytes.fromhex(c) * (img[0] * img[1]),)
            return 100 * (1 - Q.compare(img, one)) > float(n)
        if w == 'colours': return Q.colours(img) > int(arg)
        if w == 'still':
            if old and self.q.now - old[1] < 2 * G.HZ: return False
            r = bool(old) and 100 * Q.compare(img, old[0]) < float(arg)
            old[:] = [img, self.q.now]
            return r
        raise R.Fail('Not a condition: %s' % cond)

    # ---- the steps
    def step(self, l):
        w, _, rest = l.partition(' ')
        getattr(self, 'do_' + w)(rest.strip())

    def rest(self, s): self.q.run(round(s * G.HZ))         # seconds of the guest

    def do_wait(self, a): self.rest(float(a))

    def do_key(self, a):
        k, _, ms = a.partition(' ')
        ms = int(ms or 200)
        # qemu waits MS after every press and every release of a sendkey (ui/input.c qmp_send_key) and queues what
        # comes in that time: keys sent faster than that would arrive later and later
        if self.keys_end > self.q.now: self.q.run(self.keys_end - self.q.now)
        self.keys_end = self.q.now + 2 * (k.count('-') + 1) * ms * G.HZ // 1000 + 1
        if not self.mute: self.q.sendkey(k, ms)
        self.rest(ms / 1000 + 0.15)

    def layer(self):
        at = len(self.q.log())
        self.q.sendkey('ctrl-meta_l-j')
        self.joy = bool(self.q.wait_log(r'\[vecs\] joystick layer on', 5, start=at))
        R.check(self.joy, 'Not switched on: the joystick layer')
        self.keys_end = self.q.now + G.HZ

    def do_joy(self, a):
        if not self.joy and not self.mute: self.layer()
        what, _, ms = a.partition(' ')
        self.do_key('-'.join(JOY[x] for x in what.split('+')) + (' ' + ms if ms else ''))

    def do_mouse(self, a):
        v = [int(x) for x in a.split()]
        for _ in range(v[2] if len(v) > 2 else 1):
            if not self.mute: self.q.mouse_move(v[0], v[1])
            self.rest(0.1 + max(map(abs, v[:2])) / 1000)     # a report moves 63 at most; two steps sent close together are one sum

    def do_button(self, a):
        b, _, ms = a.partition(' ')
        if not self.mute: self.q.mouse_button(BUTTON[b])
        self.rest(int(ms or 200) / 1000)
        if not self.mute: self.q.mouse_button(0)
        self.rest(0.15)

    def do_point(self, a):
        """relative steps (Intuition's acceleration unknown) until the pointer, its red looked for on the screen, is there"""
        x, y = map(int, a.split())
        if self.mute: return
        for _ in range(25):
            p = Q.find_red(self.screen())
            R.check(p, 'Not seen: the pointer')
            d = [(t - c, max(-40, min(40, int((t - c) * 0.6) or (t > c) - (t < c)))) for t, c in ((x, p[0]), (y, p[1]))]
            if all(abs(far) <= 3 for far, _ in d): return
            self.q.mouse_move(*[by if abs(far) > 3 else 0 for far, by in d])
            self.rest(0.25)
        raise R.Fail('Not at %d, %d: the pointer (%s)' % (x, y, p))

    def do_click(self, a):
        v = [int(x) for x in a.split()]
        self.do_point('%d %d' % tuple(v[:2]))
        for _ in range(v[2] if len(v) > 2 else 1): self.do_button('left 120')

    def do_type(self, a):
        for c in a: self.do_key(('shift-' + c.lower() if c.isupper() else 'shift-' + SHIFTED[c] if c in SHIFTED else NAMED.get(c, c)) + ' 30')

    def do_workbench(self, a):
        end = self.q.now + float(a) * G.HZ
        while not R.text_at(self.screen(), 'Workbench'):
            R.check(self.q.alive() and self.q.now < end, 'Not back on the Workbench in %s s' % a)
            self.rest(1)
        R.check(self.q.wait_log(r'\[hb\]', 20, start=len(self.q.log())), 'Not alive on the Workbench: no heartbeat')
        self.say('quit', True, 'the Workbench screen back (%d colours)' % Q.colours(self.screen('quit' if self.args.screens else None)))

    def do_repeat(self, a):
        n, _, l = a.partition(' ')
        for _ in range(int(n)): self.step(l)

    def do_until(self, a):
        s, _, rest = a.partition(' ')
        cond, _, l = rest.partition(' : ')
        l, _, gap = l.partition(' / ')
        ways = [x.strip() for x in l.split(' | ') if x.strip()]
        at, old, end, again = len(self.q.log()), [], self.q.now + float(s) * G.HZ, 0
        while not self.met(cond.strip(), at, old):
            R.check(self.q.alive(), 'Not running: qemu')
            R.check(self.q.now < end, 'Not met in %s s: %s' % (s, cond.strip()))
            if ways and self.q.now >= again:
                self.step(ways[0])
                ways.append(ways.pop(0))
                again = self.q.now + float(gap or 0) * G.HZ
            else: self.rest(0.3)

    def do_other(self, a): self.other = int(a)

    def do_mark(self, a):
        a, _, cond = a.partition(' : ')
        name, _, n = a.strip().partition(' ')
        img, drawn = self.shown(name)
        c, off = Q.colours(img), 100 * Q.compare(img, self.last) if self.last else 100.0
        old, self.last = self.last, img
        ok = c > int(n or 4) and (off > 1 or bool(cond))
        self.say(name, ok, '%d colours, %.0f %% other than the mark before%s%s' % (c, off, self.shows(name, cond, img, old) if ok else '', drawn))
        R.check(ok, 'Not a screen of its own: %s (%d colours, %.1f %% other than the mark before)' % (name, c, off))
        self.seen()

    def shows(self, name, cond, img, old):
        """the condition behind a mark, on the mark's own picture; "change" there is against the mark before (old)"""
        if not cond: return ''
        self.last, last, self.saw = old, self.last, ''
        ok = self.met(cond.strip(), 0, None, img)
        self.last = last
        if not ok: self.say(name, ok, self.saw or 'not met: %s' % cond.strip())
        R.check(ok, 'Not followed: the input before %s (%s%s)' % (name, cond.strip(), '; ' + self.saw if self.saw else ''))
        return ', ' + (self.saw or cond.strip())

    def do_moved(self, a):
        a, _, cond = a.partition(' : ')
        a, part = self.part(a)
        name, _, p = a.partition(' ')
        R.check(p or cond, 'Not a line of a script: moved %s without a share or a condition' % name)
        img, drawn = self.shown(name)
        off = 100 * Q.compare(self.crop(img, part), self.crop(self.last, part))
        old, self.last = self.last, img
        where = 'the screen' + (' at %d %d %d %d' % part if part else '')
        ok = not p or off > float(p)
        self.say(name, ok, '%.0f %% of %s other after the input%s%s' % (off, where, self.shows(name, cond, img, old) if ok else '', drawn))
        R.check(ok, 'Not followed: the input before %s (%.1f %% of %s other)' % (name, off, where))
        self.seen()

    def figures(self):
        """ticks, frames, trapped writes, blits, the renderer's VIA clocks and its longest render, from the cartridge's cells"""
        return [self.q.cell(n) for n in ('ticks_c', 'frames_c', 'wfaults_c', 'blits_c', 'rnd_clk', 'rnd_max')] + [os.path.getsize(self.wav)]

    def do_measure(self, a):
        name, s = a.split()
        h0 = self.figures()
        self.rest(float(s))
        if self.mute: return
        h1 = self.figures()
        fr = h1[1] - h0[1]
        tk = fr * FRAME / TICK
        peak, share = level(self.wav, h0[6], h1[6])
        self.sound = max(getattr(self, 'sound', (0, 0.0, '')), (peak, share, name))
        x = '%s: renderer %.0f %% of the time, longest %.1f ms, ticks lost %.0f %%, %.0f trapped writes and %.0f blits a frame, sound peak %d, %.0f %% of the time' % (
            name, 100 * (h1[4] - h0[4]) / (fr * FRAME), h1[5] * VIA_US / 1000, max(0, 100 * (1 - (h1[0] - h0[0]) / tk)), (h1[2] - h0[2]) / fr, (h1[3] - h0[3]) / fr, peak, 100 * share)
        self.figs.append(x)
        self.say('figure', True, x)

    # ---- the run
    def key(self):
        """what the machine at the program's start is made of: the build, the volume, the script's head and what is put on the volume"""
        h, st = hashlib.sha256(), lambda p: '%s %d %d' % (p, os.path.getsize(p), os.stat(p).st_mtime_ns)
        for p in (os.path.join(R.OUT, 'vecs.elf'), os.path.join(R.OUT, 'Mac.card'), os.path.join(R.BOOT, 'amiga', 'whdload.py')):
            if os.path.exists(p): h.update(open(p, 'rb').read())
        src = [self.args.hdf, Q.QEMU] + [p for p in (os.path.join(R.WHDOWNLOAD, self.head.get('package', '-')), self.head.get('files', '-'), os.path.join(RTG, self.head['cd'])) if os.path.isfile(p)]
        h.update(json.dumps([self.head, R.SPEED_ICOUNT, Q.MEM, [st(p) for p in src]], sort_keys=True).encode())
        return h.hexdigest()[:16]

    def machine(self, name, d, disks, **kw):
        a = ['-kernel', os.path.join(d, 'vecs.elf'), '-g', self.head['mac']]
        for i, p in enumerate(disks): a += ['-device', 'scsi-hd,scsi-id=%d,drive=hd%d' % (i, i), '-drive', 'if=none,id=hd%d,file=%s,format=qcow2,cache=unsafe' % (i, p)]
        if self.head['boot']: a += ['-append', self.head['boot']]
        if self.head['cd']: a += R.cdrom(3, json.load(open(os.path.join(d, 'start.json')))['disc'])
        return G.Guest(name, kw.pop('out'), a, os.path.join(d, 'vecs.elf'), mem=int(self.head['mem'] or 0) or None, icount=SPEEDS[self.head['speed']], **kw)

    def start(self):
        """the machine saved where the program takes over (with run: where its screen is on), made when there is none for this key:
        its drawer, out/tests/games-start/<name>. The boot's disk answers at the host's moments; from the saved machine on every run is one"""
        d, key = os.path.join(R.TOUT, 'games-start', self.name), self.key()
        note = os.path.join(d, 'start.json')
        os.makedirs(os.path.dirname(d), exist_ok=True)
        with open(d + '.lock', 'w') as lock:
            fcntl.flock(lock, fcntl.LOCK_EX)
            if os.path.exists(note) and json.load(open(note)).get('key') == key and 'log' in json.load(open(note)) and os.path.exists(os.path.join(d, 'system.json')): return d
            shutil.rmtree(d, ignore_errors=True)
            os.makedirs(d)
            keep, self.d = self.d, d
            hdf, lines = self.volume()
            us = os.path.join(d, 'User-Startup')
            with open(us, 'w') as f: f.write(''.join(l + '\n' for l in lines))
            subprocess.run([R.XDF, hdf, 'delete', 's/User-Startup'], capture_output=True)        # none on the test volume
            R.sh([R.XDF, hdf, 'write', us, 's/User-Startup'])
            shutil.rmtree(os.path.join(d, 'x'), ignore_errors=True)
            R.clone(R.boot_img(), os.path.join(d, 'boot.hda'))
            R.clone(os.path.join(R.OUT, 'vecs.elf'), os.path.join(d, 'vecs.elf'))
            with open(note, 'w') as f: json.dump({'disc': getattr(self, 'disc', None), 'volume': hdf}, f)
            disks = [G.overlay(b, os.path.join(d, n)) for b, n in ((os.path.join(d, 'boot.hda'), 'hd0.qcow2'), (hdf, 'hd1.qcow2'))]
            with self.machine('start-' + self.name, d, disks, out=d, audio_wav=os.path.join(d, 'sound.wav')) as q:
                self.q, self.f0 = q, 0
                self.takeover()
                R.no_bad(q)
                q.save('start')
                x = {'key': key, 'log': len(q.log()), 'joy': self.joy, 'disc': getattr(self, 'disc', None), 'volume': hdf, 'frame': q.now}
            with open(note, 'w') as f: json.dump(x, f)
            self.d = keep
        return d

    def takeover(self):
        q, whd = self.q, 'run' not in self.head
        on = q.wait_log(r'SetSwitch on', 200)            # the Workbench screen WHDLoad's splash window opens; with run, the program's or Workbench's
        R.check(on, 'Not shown: a Workbench screen')
        self.rest(4)
        with open(os.path.join(self.d, 'system.json'), 'w') as f: json.dump(W.tables(q.read), f)
        Q.write_ppm(os.path.join(self.d, 'splash.ppm'), self.screen())
        if self.head['joystick']: self.layer()
        if whd:
            at, took = len(q.log()), None
            for _ in range(5):
                q.sendkey('ret')                         # answers the splash window
                took = q.wait_log(r'\[vecs\] VBR 0 virtual', 12, start=at)
                if took: break
            R.check(took, 'Not taken over: the machine, after Return in the splash window')

    def quit(self):
        q, k = self.q, self.head['quit']
        at, back = len(q.log()), None
        for _ in range(3):
            q.sendkey(k, 300)
            if 'run' not in self.head: back = q.wait_log(r'SetSwitch on', 20, start=at)
            else:                                        # no takeover to come back from: another screen than the last mark's
                self.rest(5)
                back = 100 * Q.compare(self.screen(), self.last) > 1
            if back: break
        R.check(back, 'Not back on the Workbench screen after %s' % k)
        R.check(q.wait_log(r'\[hb\]', 20, start=len(q.log())), 'Not alive after %s: no heartbeat' % k)
        self.rest(6)                                     # LoadWB after the program's return
        img = self.screen('quit' if self.args.screens else None)
        self.say('quit', Q.colours(img) > 2, '%s, the Workbench screen back (%d colours)' % (k, Q.colours(img)))
        R.check(Q.colours(img) > 2, 'Not the Workbench after %s: one colour' % k)

    def parts(self):
        """the steps cut behind each mark"""
        out = [[]]
        for l in self.steps:
            out[-1].append(l)
            if l.split()[0] in ('mark', 'moved', 'workbench'): out.append([])
        return [p for p in out if p]

    def play(self, part):
        for l in part:
            try: self.step(l)
            except R.Fail as e: raise R.Fail('%s (step "%s")' % (e, l))
            R.no_bad(self.q)

    def rewind(self, saved):
        """back to a saved machine, once qemu's queue of keys is empty: it is no part of what is saved"""
        if self.keys_end >= self.q.now: self.q.run(self.keys_end + 1 - self.q.now)
        self.q.load(saved)

    def proof(self, part):
        """the steps up to a mark without their input: they must fail; then back to the machine before them"""
        if not re.search(r'\b(?:%s) ' % '|'.join(INPUT), '\n'.join(part)): return
        name, keep = part[-1].split()[1], (self.joy, self.last, self.keys_end, dict(self.old), list(self.lines))
        if part[-1].split()[0] not in ('mark', 'moved'): return
        saved, self.mute, why = self.q.save('part'), True, None
        try: self.play(part)
        except R.Fail as e: why = str(e)
        self.mute = False
        self.rewind(saved)
        self.joy, self.last, self.keys_end, self.old, self.lines = keep
        self.lines.append('proof  %-5s %s without its input: %s' % ('ok' if why else 'BAD', name, why or 'passes as well'))
        if self.args.verbose: print('%s: %s' % (self.name, self.lines[-1]), flush=True)
        if not why: self.faults.append('Not proved: %s passes without its input' % name)

    def find(self, part):
        """cells of the memory that follow the input before a mark, in find.txt: played from one machine without it, whole, at half
        its length and the other way round. A cell counts that stays at rest without the input and after it, and goes one way with it:
        half as long no further, the other way round not the same way"""
        saved, back, got = self.q.save('part'), {'left': 'right', 'right': 'left', 'up': 'down', 'down': 'up'}, {}
        joy, end = self.joy, self.keys_end
        def words(): return self.q.memory(os.path.join(self.d, 'now.mem'), MEMORY)
        for way in ('none', 'whole', 'half', 'back'):
            self.rewind(saved)
            self.joy, self.keys_end, self.mute = joy, end, way == 'none'
            if way == 'none': got['before'] = words()
            t0 = self.q.now
            for l in part[:-1]:
                w, _, rest = l.partition(' ')
                after = None
                if w == 'until':                           # its input once, and the time it waits for the next
                    l, _, after = rest.partition(' : ')[2].partition(' / ')
                    w, _, rest = (l.split(' | ')[0].strip() or 'wait 1').partition(' ')
                v = rest.split()
                if way == 'back' and w == 'joy': v[0] = '+'.join(back.get(x, x) for x in v[0].split('+'))
                if way == 'back' and w == 'mouse': v[0], v[1] = str(-int(v[0])), str(-int(v[1]))
                if way == 'back' and w == 'key': v[0] = back.get(v[0], v[0])
                if way == 'half' and w in ('joy', 'key'): v = [v[0], str(int(v[1] if len(v) > 1 else 200) // 2)]
                if way == 'half' and w == 'mouse' and len(v) > 2: v[2] = str(max(1, int(v[2]) // 2))
                self.step(' '.join([w] + v))
                self.rest(float(after or 0))
            if way == 'none': span = self.q.now - t0
            self.q.run(max(1, span + SETTLE - (self.q.now - t0)))
            got[way] = words()
            if way == 'whole': self.q.run(10); got['later'] = words()
        self.mute, out = False, []
        s16 = lambda v: v - 0x10000 if v & 0x8000 else v
        ways = [got[k] for k in ('before', 'none', 'half', 'whole', 'back', 'later')]
        changed = (p + i for p in range(0, MEMORY, 4096) if ways[1][p:p + 4096] != ways[3][p:p + 4096] for i in range(0, 4096, 2))
        for i in changed:
            v = [w[i] << 8 | w[i + 1] for w in ways]
            if v[0] != v[1] or v[1] == v[3]: continue
            _, n, h, a, b, t = map(s16, v)
            if (a - n) * (h - n) >= 0 and abs(h - n) <= abs(a - n) and (b - n) * (a - n) <= 0 and (t - a) * (a - n) >= 0:
                out.append('$%06X w  none %04X  half %04X  whole %04X  back %04X' % (i, v[1], v[2], v[3], v[4]))
        if self.args.keep:
            for k, v in got.items(): open(os.path.join(self.d, 'find.%s.mem' % k), 'wb').write(v)
        with open(os.path.join(self.d, 'find.txt'), 'w') as f: f.write('\n'.join(out) + '\n')
        self.lines.append('find   ok    %d cells in find.txt' % len(out))

    def evidence(self, why):
        """what a failed run leaves in failed/, of its first fault: the machine (games.py --open) and, in failed.txt, its state in words"""
        if hasattr(self, 'kept'): return
        q, at, d = self.q, self.at, os.path.join(self.d, 'failed')
        os.makedirs(d, exist_ok=True)
        out, sym, system = ['%s: %s' % (self.name, why)], q.sym, json.load(open(os.path.join(at, 'system.json')))
        try:
            if 'No tick' not in why: q.run(1); pc = q.pc
            else: pc = q.g.regs_m68k()[1]['pc']
            self.pc = '$%X, %s' % (pc, W.name(pc, system, sym))
            out += ['the program at ' + self.pc, 'at IPL %d, %.1f s after its start' % (q.ipl, (q.now - self.f0) / G.HZ), '', q.mon.cmd('info registers').replace('\r', '').strip(), '']
            v = struct.unpack('>256H', q.read(0xDFE000, 512))
            out += ['the chips\' registers, $DFF000 on:'] + ['%03X  %s' % (2 * i, ' '.join('%04X' % x for x in v[i:i + 16])) for i in range(0, 256, 16)]
            for n, i in (('first', 0x40), ('second', 0x42)):
                a, l = (v[i] << 16 | v[i + 1]) & 0x1FFFFE, []
                w = struct.unpack('>800H', q.read(min(a, 0x200000 - 1600), 1600))
                for k in range(0, 800, 2):
                    l.append('%04X,%04X' % w[k:k + 2])
                    if w[k:k + 2] == (0xFFFF, 0xFFFE): break
                out += ['', 'the copper\'s %s list, $%X:' % (n, a)] + [' '.join(l[k:k + 12]) for k in range(0, len(l), 12)]
            self.screen('failed')
            os.replace(os.path.join(self.d, 'failed.png'), os.path.join(d, 'failed.png'))
            q.save('failed')
        except Exception as e: out.append('Not completed: %r' % e)
        out += ['', 'the log\'s end:'] + q.log().replace('\r', '').split('\n')[-40:]
        with open(os.path.join(d, 'failed.txt'), 'w') as f: f.write('\n'.join(out) + '\n')
        note = json.load(open(os.path.join(at, 'start.json')))
        for f in ('vecs.elf', 'boot.hda', os.path.basename(note['volume'])): R.clone(os.path.join(at, f), os.path.join(d, f))
        with open(os.path.join(d, 'start.json'), 'w') as f: json.dump(note, f)
        self.kept = d

    def open(self, cmds):
        """the machine a failed run left, for the commands of gdbrsp.py; it stays as it is and can be opened again"""
        d = os.path.join(self.d, 'failed')
        R.check(os.path.exists(os.path.join(d, 'hd0.qcow2')), 'Not kept: a failed run of %s (%s)' % (self.name, d))
        x = os.path.join(self.d, 'open')
        shutil.rmtree(x, ignore_errors=True)
        os.makedirs(x)
        disks = [os.path.join(x, n) for n in ('hd0.qcow2', 'hd1.qcow2')]
        for p in disks: R.clone(os.path.join(d, os.path.basename(p)), p)
        with self.machine('open-' + self.name, d, disks, out=x, load='failed', attach=False) as q:
            said = os.path.join(x, 'said.txt')
            r = subprocess.run([sys.executable, '-I', G.gdbrsp.__file__, str(q.port), said] + (cmds or ['regs']))
            print(open(said).read())
        for p in disks: os.remove(p)
        return r.returncode

    def go(self):
        if os.path.isdir(self.d): shutil.rmtree(self.d)
        os.makedirs(self.d)
        t0, self.wav = time.time(), os.path.join(self.d, 'sound.wav')
        try:
            at = self.at = self.start()
            t1, note = time.time(), json.load(open(os.path.join(at, 'start.json')))
            disks = [os.path.join(self.d, n) for n in ('hd0.qcow2', 'hd1.qcow2')]
            for p in disks: R.clone(os.path.join(at, os.path.basename(p)), p)
            with self.machine('games-' + self.name, at, disks, out=self.d, load='start', audio_wav=self.wav) as q:
                self.q, self.f0, self.joy, self.keys_end = q, q.now, note['joy'], q.now + G.HZ
                if 'run' not in self.head: self.last = Q.read_ppm(os.path.join(at, 'splash.ppm'))     # with run it may be the program's own already
                self.say('start', True, 'the Workbench screen on' if 'run' in self.head else 'taken over ("VBR 0 virtual")')
                self.seen()
                try:
                    for part in self.parts():
                        if self.args.proof: self.proof(part)
                        found = part[-1].split()[1:2] == [self.args.find]
                        if found: self.find(part); break
                        self.play(part)
                    if self.args.find:
                        R.check(found, 'Not in the script: the mark %s' % self.args.find)
                        self.faults, self.head['quit'] = [], 'none'
                    if hasattr(self, 'sound'):
                        self.say('sound', self.sound[0] > 500, 'peak %d, %.0f %% of the time (%s)' % (self.sound[0], 100 * self.sound[1], self.sound[2]))
                    if self.head['quit'] != 'none': self.quit()
                    R.no_bad(q)
                    if hasattr(self, 'sound') and not self.args.find: R.check(self.sound[0] > 500, 'Not heard: any sound in the measured times')
                    R.check(not self.faults, '; '.join(self.faults))
                except R.Fail as e:
                    if not self.args.mute: self.evidence(str(e))
                    raise
                finally: self.took = (t1 - t0, time.time() - t1, (q.now - self.f0) / G.HZ)
        except (EOFError, ConnectionError, socket.timeout) as e:   # qemu itself ended: "DOUBLE MMU FAULT" and the like
            said = open(os.path.join(self.d, 'qemu.txt'), errors='replace').read().split('\n') if os.path.exists(os.path.join(self.d, 'qemu.txt')) else []
            self.bad = 'Not running: qemu, %s' % (next((l for l in said if 'fatal' in l.lower() or 'fault' in l.lower()), repr(e)))
        except Exception as e:
            self.bad = str(e) if isinstance(e, R.Fail) else 'Not completed: %r' % e
        if hasattr(self, 'kept'):                          # the disks' files hold the saved machine
            for p in disks:
                R.sh([G.QEMU_IMG, 'rebase', '-u', '-F', 'raw', '-b', os.path.join(self.kept, 'boot.hda' if '0' in os.path.basename(p) else os.path.basename(note['volume'])), p])
                os.rename(p, os.path.join(self.kept, os.path.basename(p)))
        if not self.args.keep:
            for f in ('hd0.qcow2', 'hd1.qcow2', 'now.ppm', 'now.mem'):
                if os.path.exists(os.path.join(self.d, f)): os.remove(os.path.join(self.d, f))
        log = ''
        if os.path.exists(os.path.join(self.d, 'A.log')): log = open(os.path.join(self.d, 'A.log'), encoding='latin-1').read()
        said = re.findall(r'\[(?:alert|exc|crash|istack)\][^\r\n]*', log)
        self.lines += ['log    %s' % s for s in said[:10]]
        done = [l.split()[0] for l in self.lines if l.split()[1:2] == ['ok'] and not l.startswith('figure')]
        if self.pc: self.bad += '; the program at ' + self.pc
        last = '%-22s %s  %s' % (self.name, 'FAIL' if self.bad else 'PASS', self.bad if self.bad else ', '.join(done))
        with open(os.path.join(self.d, 'result.txt'), 'w') as f: f.write('\n'.join([self.head['title']] + self.lines + [last]) + '\n')
        print(last + ('  (%.0f s of the guest in %.0f s, start %.0f s)' % (self.took[2], self.took[1], self.took[0]) if hasattr(self, 'took') else ''), flush=True)
        # quit is left out: after the program the system writes to its disk again, whose answers follow the host
        return not self.bad, [l for l in self.lines if l[7:9] in ('ok', 'BA') and not l.startswith('quit')], self.bad or ''


STEPS = [m[3:] for m in dir(Run) if m.startswith('do_')]
MEMORY = 0xA00000                                          # what find looks through: chip memory and the fast memory behind it
SPEEDS = {'31': None, '62': 'shift=4,sleep=off', '125': 'shift=3,sleep=off'}     # qemu -icount: 2^shift ns an instruction (31: run.py SPEED_ICOUNT)
BOARD = 0xF7F118                                          # not 0: the graphics board's screen is shown (cart/vecs.c RTGINFO[6])
SETTLE = 25                                                # frames between an input's end and what find reads
INPUT = 'key', 'joy', 'mouse', 'button', 'point', 'click', 'type'
KINDS = [('alert or exception', 'Alert or exception'), ('the emulator ended', 'Not running'), ('the machine stands', 'No tick'), ('not started', 'Not taken over|Not shown'),
         ('input not followed', 'Not followed|Not at'), ('condition not met', 'Not met'), ('not a screen', 'Not a screen'), ('picture', 'Not as drawn'),
         ('no sound', 'Not heard'), ('not ended', 'Not back|Not alive|Not the Workbench'), ('not proved', 'Not proved'), ('the test itself', '')]


def table(runs, res):
    """the failures by kind, a line a run"""
    out, left = [], [(r, x[2]) for r, x in zip(runs, res) if not x[0]]
    for kind, rx in KINDS:
        got = [(r, why) for r, why in left if re.match(rx, why)]
        left = [x for x in left if x not in got]
        if got: out += ['%s: %d' % (kind, len(got))] + ['  %-22s %s' % (r.name, why[:200]) for r, why in got]
    return out


def main():
    ap = argparse.ArgumentParser(description='Runs programs from their packages end to end in qemu.')
    ap.add_argument('names', nargs='*')
    ap.add_argument('--hdf', default=os.environ.get('TEST_HDF'))
    ap.add_argument('--batch')
    ap.add_argument('--list', action='store_true')
    ap.add_argument('-j', type=int, default=1, help='runs beside each other (default 1)')
    ap.add_argument('--times', type=int, default=1, help='each script so many times; the marks of its runs must be the same machine')
    ap.add_argument('--keep', action='store_true', help='keep the volume and the unpacked package')
    ap.add_argument('--collect', action='store_true', help='a table of the failures by kind at the end, also in out/tests/games/collect.txt')
    ap.add_argument('--screens', action='store_true', help='keep each mark as <mark>.png, not only what differs or fails')
    ap.add_argument('--proof', action='store_true', help='play the steps before each mark without their input first: they must fail')
    ap.add_argument('--mute', action='store_true', help='the whole script without its input: it must fail')
    ap.add_argument('--find', metavar='MARK', help='list the memory cells that follow the input before MARK (find.txt)')
    ap.add_argument('--open', action='store_true', help='NAME COMMAND...: the commands of gdbrsp.py on the machine the failed run NAME left')
    ap.add_argument('-v', dest='verbose', action='store_true', help='each mark as it is reached')
    args = ap.parse_args()
    every = sorted(f[:-4] for f in os.listdir(SCRIPTS) if f.endswith('.txt'))
    if args.list:
        for n in every: h = read_script(n)[0]; print('%-22s %-3s %s' % (n, h['batch'], h['title']))
        return 0
    if args.open: return Run(args, args.names[0]).open(args.names[1:])
    names = args.names or [n for n in every if not args.batch or read_script(n)[0]['batch'] == args.batch]
    if not args.hdf or not os.path.exists(args.hdf): print('Not started: no Workbench volume image (--hdf or TEST_HDF)'); return 2
    if not os.path.exists(os.path.join(R.OUT, 'vecs.elf')): print('Not started: no build (tests/run.py or make all p96)'); return 2
    runs = [Run(args, n, i) for n in names for i in range(1, args.times + 1)]
    if args.j > 1 and len(runs) > 1:                       # a process each: comparing pictures is Python's own work
        with multiprocessing.get_context('fork').Pool(args.j) as pool: res = pool.map(Run.go, runs, 1)
    else: res = [r.go() for r in runs]
    print('%d of %d passed' % (sum(r[0] for r in res), len(runs)))
    if args.mute:
        good = [r.name for r, x in zip(runs, res) if x[0]]
        print('without input %s' % ('passes as well: ' + ', '.join(good) if good else 'every script fails, as it must'))
        return 1 if good else 0
    if args.collect:
        t = table(runs, res)
        with open(os.path.join(GOUT, 'collect.txt'), 'w') as f: f.write('\n'.join(t) + '\n')
        print('\n'.join(t))
    other = 0
    for i, n in enumerate(names if args.times > 1 else []):
        one, *more = [r[1] for r in res[i * args.times:(i + 1) * args.times]]
        off = [k for k, m in enumerate(more, 2) if m != one]
        other += bool(off)
        print('%-22s %d marks, %s' % (n, len(one), 'not the same in run ' + ', '.join(map(str, off)) if off else 'the same machine in %d runs' % args.times))
    return 0 if all(r[0] for r in res) and not other else 1


if __name__ == '__main__':
    try: sys.exit(main())
    except R.Fail as e: sys.exit(str(e))
