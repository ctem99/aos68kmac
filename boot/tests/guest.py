"""A qemu run driven in the guest's time (tests/games.py; docs/tests.md "Program runs"): the machine stands still at every look
and every input, so what a script does depends on the machine alone and not on the host's load.

The clock is qemu's instruction counter (run.py SPEED_ICOUNT). The alarm is the cartridge's own: cart/vecs.c vecs_service1 calls
heartbeat() in the first tick with frames_c - hb_frame >= 250; the driver writes hb_frame so that this is the frame it waits
for, and a breakpoint at heartbeat stops the machine there, at one instruction. The call is taken back (PC and A7 as after its
return), but for one every 250 frames, which writes the heartbeat's line as ever. Not driven: a program that holds IPL 7 for good.

An input is given with "cont", the input and "stop" in one datagram to a monitor of its own: qemu drops what comes to a machine
that stands (ui/input.c qemu_input_event_send), and between the three no instruction runs, since a datagram is worked off in one
call of qemu's main loop, which holds its lock (chardev/char-udp.c udp_chr_flush_buffer; a socket's monitor takes one byte a
turn, the gdb stub's one line a packet). A key's release is qemu's own timer, on the guest's clock.

What is left to the host: the moment a disk answers. A machine saved after the last read (save, Guest(load=...)) goes on the
same each time. Stdlib only."""
import hashlib, os, re, socket, struct, subprocess, sys, time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, '/Volumes/osport/common/tools/gdb']
import run as R
import qemu as Q
import gdbrsp
from gdbrsp import RSP

HZ = 50                                                    # frames_c: 50 a second
BEAT = 250                                                 # frames between two heartbeats
QEMU_IMG = os.environ.get('QEMU_IMG', 'qemu-img')


class Gdb(RSP):
    """the stub without acknowledgements (one that comes while the machine runs would stop it), several commands in one write"""
    def __init__(self, port):
        super().__init__(port)
        self.s.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)

    def _read_packet(self, timeout):
        self.s.settimeout(timeout)
        while True:
            i = self.buf.find(b'$')
            j = self.buf.find(b'#', i) if i >= 0 else -1
            if j >= 0 and len(self.buf) >= j + 3:
                d, self.buf = self.buf[i + 1:j], self.buf[j + 3:]
                if d[:1] == b'O' and d != b'OK': continue  # the monitor's answer to qRcmd
                return d.decode('latin-1')
            b = self.s.recv(1 << 20)
            if not b: raise EOFError('gdb stub closed')
            self.buf += b

    def pipe(self, cmds, timeout=60):
        self.s.sendall(b''.join(b'$%s#%02x' % (c.encode(), sum(c.encode()) & 0xff) for c in cmds))
        return [self._read_packet(timeout) for _ in cmds]


def symbols(elf, seen={}):
    if elf not in seen:
        t = subprocess.run(['m68k-elf-nm', '-n', elf], capture_output=True, text=True, check=True).stdout
        seen[elf] = {re.sub(r'\.\d+$', '', l.split()[2]): int(l.split()[0], 16) for l in t.splitlines() if len(l.split()) == 3}
    return seen[elf]


def overlay(base, path):
    """an empty qcow2 file over the raw image: takes the run's writes and the saved machine"""
    if os.path.exists(path): os.remove(path)
    R.sh([QEMU_IMG, 'create', '-q', '-f', 'qcow2', '-b', base, '-F', 'raw', path])
    return path


class Guest(Q.Qemu):
    """a -kernel bench run that stands at its start and after each call. args: R.bench_args and the like, without -icount"""
    def __init__(self, name, out, args, elf, load=None, attach=True, icount=None, **kw):
        """icount: another processor's speed than run.py SPEED_ICOUNT; attach: False: the gdb server at .port is left to another client, and the machine stands"""
        s = socket.socket(); s.bind(('127.0.0.1', 0)); port = s.getsockname()[1]; s.close()
        self.u = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); self.u.bind(('127.0.0.1', 0)); self.u.settimeout(60)
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); s.bind(('127.0.0.1', 0)); self.up = s.getsockname()[1]; s.close()
        self.port, self.sym = port, symbols(elf)
        args = list(args) + ['-chardev', 'udp,id=inp,host=127.0.0.1,port=%d,localaddr=127.0.0.1,localport=%d' % (self.u.getsockname()[1], self.up), '-mon', 'chardev=inp,mode=readline']
        super().__init__(name, out, list(args) + ['-icount', icount or R.SPEED_ICOUNT, '-S', '-gdb', 'tcp:127.0.0.1:%d' % port] + (['-loadvm', load] if load else []),
                         bios=False, console='A', **kw)
        try:
            self._run = False                              # no "info status" beside the steps
            self.now = self.beat = self.pc = self.ipl = 0  # pc, ipl: what the alarm's tick interrupted
            if not attach: return
            self.g = Gdb(port)
            self.g.pipe(['?', 'Z0,%x,2' % self.sym['heartbeat']])
            if load: self.now = self.beat = self.cell('frames_c')
        except Exception:
            self.stop(); raise

    # ---- memory
    def read(self, a, n):
        """n bytes at the logical address a"""
        out = b''
        for at in range(a, a + n, 0x4000):
            r = self.g.pipe(['m%x,%x' % (at, min(0x4000, a + n - at))])[0]
            R.check(not r.startswith('E'), 'Not readable: $%X' % at)
            out += bytes.fromhex(r)
        return out

    def cell(self, name): return struct.unpack('>I', self.read(self.sym[name], 4))[0]

    def write(self, a, b): self.g.pipe(['M%x,%x:%s' % (a, len(b), b.hex())])

    # ---- time
    def run(self, n, timeout=300):
        """n frames on (one more where ticks were lost); self.now: frames_c"""
        s, to, before = self.sym, self.now + max(1, n), []
        while self.now < to:
            at = min(to, self.now + BEAT)
            go, ticks = before + ['M%x,4:%08x' % (s['hb_frame'], (at - BEAT) & 0xffffffff), 'c'], None
            while go:
                try: r, go = self.g.pipe(go, timeout)[-1], None
                except (socket.timeout, TimeoutError):          # a busy host is slow: the machine stands when its ticks do
                    self.g.s.sendall(b'\x03')
                    self.g._read_packet(60)
                    was, ticks, go = ticks, self.cell('ticks_c'), ['c']
                    R.check(ticks != was, 'No tick of the cartridge in %d s of the host: the machine stands' % timeout)
            R.check(r[:3] == 'T05', 'Not at the alarm: %s' % r)
            regs, fr = self.g.pipe(['g', 'm%x,4' % s['frames_c']])
            self.now = int(fr, 16)
            sp = struct.unpack('>I', bytes.fromhex(regs)[60:64])[0]
            f = self.g.pipe(['m%x,c' % sp])[0]              # the return address, then heartbeat(pc, ipl)'s two
            self.pc, self.ipl = int(f[8:16], 16), int(f[16:24], 16)
            if self.now - self.beat >= BEAT:
                self.beat, before = self.now, []
                self.g.pipe(['s'])                         # off the breakpoint: the line is written
            else: self.g.pipe(['Pf=%08x' % (sp + 4), 'P11=' + f[:8]])

    def wait_log(self, pattern, seconds, ch=None, start=0, every=5):
        """as Qemu.wait_log, in seconds of the guest"""
        rx, end = re.compile(pattern), self.now + seconds * HZ
        while True:
            m = rx.search(self.log(ch), start)
            if m or self.now >= end or not self.alive(): return m
            self.run(every)

    # ---- input: at this instruction
    def give(self, *lines):
        self.u.sendto('\n'.join(('cont',) + lines + ('stop', 'info status\n')).encode(), ('127.0.0.1', self.up))
        t = ''
        while not re.search(r'VM status: \w+', t): t += self.u.recv(65536).decode('latin-1')
        R.check('VM status: paused' in t and 'invalid' not in t and 'unknown' not in t, 'Not taken by the monitor: %s (%s)' % (lines, t))

    def sendkey(self, k, hold_ms=None): self.give('sendkey %s%s' % (k, '' if hold_ms is None else ' %d' % hold_ms))
    def mouse_move(self, dx, dy): self.give('mouse_move %d %d' % (dx, dy))
    def mouse_button(self, state): self.give('mouse_button %d' % state)

    # ---- screen and state
    def screendump(self, path):
        self.mon.cmd('screendump ' + path)
        return Q.read_ppm(path)

    def drawn(self, path, wait=100):
        """the Mac's screen right after the next render, and what the chips held right before it: (picture, (memory, register
        cells, palette)); without a render in so many frames (picture, None)"""
        s, f0 = self.sym, self.now
        def on(at):
            self.g.pipe(['Z0,%x,2' % at])
            r = self.g.pipe(['M%x,4:%08x' % (s['hb_frame'], (f0 + wait - BEAT) & 0xffffffff), 'c'], 300)[-1]
            R.check(r[:3] == 'T05', 'Not at the renderer: %s' % r)
            regs = bytes.fromhex(self.g.pipe(['g', 'z0,%x,2' % at])[0])
            self.now = self.cell('frames_c')
            return struct.unpack('>I', regs[68:72])[0], struct.unpack('>I', self.read(struct.unpack('>I', regs[60:64])[0], 4))[0]
        pc, ret = on(s['vecs_render'])
        if pc != s['vecs_render']:                         # the alarm: its return as in run
            sp = struct.unpack('>I', bytes.fromhex(self.g.pipe(['g'])[0])[60:64])[0]
            self.g.pipe(['Pf=%08x' % (sp + 4), 'P11=%08x' % ret])
            return self.screendump(path), None
        mem = self.memory(path + '.mem')
        chips = mem, struct.unpack('>256H', self.read(0xDFE000, 512)), struct.unpack('>256I', self.read(s['aga_pal'], 1024))
        f0 = self.now
        on(ret)
        return self.screendump(path), chips

    def memory(self, path, n=0x200000):
        self.mon.cmd('memsave 0 %d "%s"' % (n, path))
        b = open(path, 'rb').read()
        os.remove(path)
        return b

    def state(self, path, n=0x200000):
        """eight digits for the registers and the first n bytes of memory: equal in two runs that did the same"""
        regs = self.g.pipe(['g'])[0]
        return hashlib.sha256(regs.encode() + self.memory(path, n)).hexdigest()[:8]

    def save(self, name):
        r = self.mon.cmd('savevm ' + name)
        R.check('rror' not in r, 'Not saved: the machine (%s)' % r.strip())
        return name, self.now, self.beat

    def load(self, saved):
        """back to what save gave; the logs and the sound go on behind what they hold"""
        name, self.now, self.beat = saved
        r = self.mon.cmd('loadvm ' + name)
        R.check('rror' not in r, 'Not loaded: the machine (%s)' % r.strip())
