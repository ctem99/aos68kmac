"""The second test bed: MAME's Quadra 800 (macqd800), driven as tests/qemu.py drives qemu's (docs/tests.md "MAME's Quadra 800").
MAME emulates the DAFB, the EASC, the VIAs, the ADB modem, the SCC and the 53C96 on its own, so a test that passes on both says
something about the chips' programmer's view and not about one emulator; where they differ, the chip's document decides.

Every wait here is in seconds of the machine: it stands still between two steps (mame.lua), and the host's load changes nothing
but how long the run takes. Stdlib only."""
import os, re, select, shutil, subprocess, tempfile, time

import qemu as Q

HERE = os.path.dirname(os.path.abspath(__file__))
MAME = os.environ.get('MAME') or shutil.which('mame') or '/opt/homebrew/bin/mame'
ROMPATH = os.environ.get('MAME_ROMPATH', '/Volumes/osport/resources/dumps/mame-macintosh/roms_nm')
LUA = os.path.join(HERE, 'mame.lua')
RAM = (8, 16, 32, 64, 96, 128, 192, 256, 320, 384, 512, 640)   # macquadra800.cpp, set_extra_options
STEP = 0.1                                                 # seconds of the machine between two looks at a log
STUCK = 600                                                # host seconds without an answer: MAME hangs
KEYS = {'spc': 'space', 'ret': 'return', 'shift': 'shift', 'esc': 'esc', 'ctrl': 'control'}


class Mame(Q.Qemu):
    """One run. disks: {SCSI ID: image}, written to (give copies); cd: an image for the drive at ID 3, which is always there;
    sound: a WAV file for what the speaker gets. A.log and B.log: the modem and the printer port, 9600 8N1."""
    HOLD = 0.08        # seconds a key is held: the keyboard is looked at when it is polled alone (macadb.cpp adb_talk), up to 51 ms apart (cart/adb.c adb_tick)

    def __init__(self, name, out, disks, cd=None, sound=None, mem=None, args=()):
        self.name, self.out, self.console, self.now = name, out, 'B', 0.0
        os.makedirs(out, exist_ok=True)
        self.alog, self.blog = os.path.join(out, 'A.log'), os.path.join(out, 'B.log')
        for f in (self.alog, self.blog): open(f, 'wb').close()
        self.dir, self.mouse = tempfile.mkdtemp(prefix='aosm', dir='/tmp'), [0, 0]      # the counters' start (macadb.cpp)
        ram = mem or Q.MEM
        if ram not in RAM: raise ValueError('MAME has no Quadra 800 with %d MB' % ram)
        cmd = [MAME, 'macqd800', '-noreadconfig', '-rompath', ROMPATH, '-ramsize', '%dM' % ram]
        for o in ('cfg', 'nvram', 'diff', 'snapshot', 'state', 'input', 'comment', 'share'): cmd += ['-%s_directory' % o, os.path.join(self.dir, o)]
        cmd += ['-video', 'none', '-sound', 'none', '-nothrottle', '-skip_gameinfo', '-autoboot_delay', '0', '-autoboot_script', LUA]
        if sound: cmd += ['-wavwrite', sound, '-samplerate', '44100']
        cmd += ['-modem', 'null_modem', '-printer', 'null_modem', '-bitb1', self.alog, '-bitb2', self.blog]
        if 6 not in disks: cmd += ['-scsi:6', '']
        for i in sorted(disks): cmd += ['-scsi:%d' % i, 'harddisk']
        for k, i in enumerate(sorted(disks)):              # -hard1: the disk of the lowest ID; the name's end says raw image
            p = os.path.join(self.dir, 'id%d.hd' % i)
            os.symlink(os.path.abspath(disks[i]), p)
            cmd += ['-hard%d' % (k + 1) if len(disks) > 1 else '-hard', p]
        if cd: cmd += ['-cdrom', cd]
        self.cmdline = cmd = cmd + list(args)
        with open(os.path.join(out, 'cmdline.txt'), 'w') as f: f.write(' '.join(c or "''" for c in cmd) + '\n')
        fi, fo = os.path.join(self.dir, 'in'), os.path.join(self.dir, 'out')
        os.mkfifo(fi); os.mkfifo(fo)
        # no descriptor of the FIFOs in the child: the machine's read ends when this process does
        self.fi, self.fo, self.buf = os.open(fi, os.O_RDWR | os.O_CLOEXEC), os.open(fo, os.O_RDWR | os.O_CLOEXEC), b''
        self.stderr = open(os.path.join(out, 'mame.txt'), 'wb')
        self.t0 = time.time()
        self.p = subprocess.Popen(cmd, stdin=subprocess.DEVNULL, stdout=self.stderr, stderr=subprocess.STDOUT, cwd=self.dir,
                                  env=dict(os.environ, MAME_BED_IN=fi, MAME_BED_OUT=fo))
        try: self.now = float(self._answer())
        except Exception:
            self.stop(); raise

    # ---- the machine
    def _answer(self):
        end = time.time() + STUCK
        while b'\n' not in self.buf:
            if select.select([self.fo], [], [], 0.5)[0]: self.buf += os.read(self.fo, 65536)
            elif self.p.poll() is not None: raise EOFError('MAME ended, exit %d: %s' % (self.p.returncode, self.said()))
            elif time.time() > end: raise TimeoutError('MAME gives no answer')
        l, self.buf = self.buf.split(b'\n', 1)
        return l.decode('latin-1')

    def said(self):
        with open(os.path.join(self.out, 'mame.txt'), encoding='latin-1') as f: return ' '.join(f.read().split())[-300:]

    def lua(self, line):
        """one line of Lua run while the machine stands (mame.lua's bed, m, cpu, sp); the text of what it returns"""
        os.write(self.fi, line.encode() + b'\n')
        r = self._answer()
        if r[:1] == '!': raise RuntimeError('MAME: %s (%s)' % (r[1:], line[:100]))
        return r

    def sleep(self, s):
        """s seconds of the machine on"""
        os.write(self.fi, b'run %.6f\n' % s)
        self.now = float(self._answer())

    def stop(self):
        if self.p.poll() is None:
            try: os.write(self.fi, b'exit\n')              # a WAV file is whole only when MAME ends by itself
            except OSError: pass
            try: self.p.wait(30)
            except subprocess.TimeoutExpired:
                self.p.kill(); self.p.wait()
        for f in (self.fi, self.fo): os.close(f)
        self.stderr.close()
        shutil.rmtree(self.dir, ignore_errors=True)

    # ---- waits
    def wait(self, cond, seconds, every=STEP):
        """the first true result of cond(), looked at every so many seconds of the machine; None after seconds of them"""
        end = self.now + seconds
        while True:
            r = cond()
            if r or self.now >= end: return r or None
            self.sleep(every)

    def wait_log(self, pattern, timeout, ch=None, start=0, step=STEP):
        rx = re.compile(pattern)
        return self.wait(lambda: rx.search(self.log(ch), start), timeout, step)

    def read(self, a, n): return bytes.fromhex(self.lua('return bed.read(0x%x,%d)' % (a, n)))
    def write(self, a, b): self.lua('bed.write(0x%x,"%s")' % (a, b.hex()))
    def regs(self): return {k: int(v, 16) for k, v in (x.split('=') for x in self.lua('return bed.regs()').split())}

    # ---- input
    def key(self, k, down): self.lua('bed.key("%s",%d)' % (KEYS.get(k, k), down))

    def sendkey(self, k, hold_ms=None):
        for x in k.split('-'): self.key(x, 1)
        self.sleep((hold_ms or 100) / 1000)
        for x in reversed(k.split('-')): self.key(x, 0)

    def mouse_move(self, dx, dy):
        """in steps of at most 63: the mouse sends 7 bits and MAME cuts a longer move (macadb.cpp adb_accummouse, adb_talk).
        A counter that passes its end (0 or 255) is seen going the other way by what it moved on (the same place, "check for
        wrap"): it goes over from end to end, seen as 1 back, and that is made up for"""
        left = [dx, dy]
        while any(left):
            for i in (0, 1):
                c, n, d = self.mouse[i], self.mouse[i] + max(-63, min(63, left[i])), left[i]
                if d > 0 and c == 255: n, d = 0, -1
                elif d < 0 and c == 0: n, d = 255, 1
                else:
                    n = max(0, min(255, n)); d = n - c
                self.mouse[i] = n; left[i] -= d
            self.lua('bed.mouse(%d,%d)' % tuple(self.mouse)); self.sleep(0.05)

    def mouse_button(self, state): self.lua('bed.button(%d)' % state)

    # ---- screen
    def screendump(self, path):
        raw = path + '.raw'
        w, h = (int(v) for v in self.lua('return bed.picture("%s")' % raw).split())
        with open(raw, 'rb') as f: b = f.read()
        os.remove(raw)
        px = bytearray(w * h * 3)
        px[0::3], px[1::3], px[2::3] = b[2::4], b[1::4], b[0::4]
        Q.write_ppm(path, (w, h, bytes(px)))
        return w, h, bytes(px)
