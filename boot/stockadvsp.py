#!/usr/bin/env python3
"""stockadvsp.py: makes the stock ClassicWB ADVSP volume of the install CD (CLAUDE.md D9) in qemu: the package's
System.hdf set up by its own installer (its S/Startup-Sequence) with the six Workbench 3.1 disks, driven through the
monitor as stock39.py does it; every screen is kept in <work>/shots. Nothing of the port is on the result.

The installer runs in the package's startup and asks for one disk after the other in DF0:. So the Mac starts from a
volume of its own (Start, DH0:: Workbench 3.1, C:Floppy, the six ADFs), whose Startup-Sequence opens a Shell on the modem
port (AUX:, a socket here), makes the package (DH1:) SYS: with all that a start assigns, and executes its
S/Startup-Sequence; the disks are changed from that Shell with "Floppy DF0: <ADF>". The package itself is not touched.

Steps (--steps, default all; each writes to <work>, the next ones read it from there):
  base    start.hdf
  cwb     stock-cwb-advsp.hdf: upgrade to Workbench 3.1 Yes, then CHOICES
  compare every file against the package and the six disks: what is as neither is printed
  check   a copy of the result started alone to its desktop: check-advsp.ppm; an [alert] or [exc] line in the log ends
          the script with status 1

Usage (amitools: the venv python; first make all macfs floppy):
  python -I stockadvsp.py --work DIR --adfs DIR --wb31-pre GZ --package HDF [--steps a,b]
The sources are only read."""
import argparse, os, socket, sys, time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.join(HERE, 'tests')]
import amivol, mkcd, stock39, stockwb31
import qemu as Q, run as R

DISKS = ('Workbench', 'Extras', 'Fonts', 'Install', 'Locale', 'Storage')      # in the order the installer asks for them
# its questions in their order: a text of the page before the requester, the gadget chosen
CHOICES = (('iGame Artwork:', 'Remove'), ('ClassicWB default Palette', 'Default 16'), ('Choose Theme:', 'None'), ('Old Look Icons:', 'Disable'),
           ('AGA Copper backgrounds', 'Disable'), ('Black Border:', 'Disable'), ('StackAttack:', 'Disable'), ('AntiClick', 'Enable'), ('FreeWheel', 'Enable'))
START = """DH0:C/SetPatch QUIET
DH0:C/MakeDir RAM:T RAM:ENV
DH0:C/Assign T: RAM:T
DH0:C/Assign ENV: RAM:ENV
DH0:C/Mount DH0:Storage/DOSDrivers/AUX
NewShell AUX:
Wait 3
""" + ''.join('DH0:C/Assign %s: DH1:%s\n' % a for a in (('C', 'C'), ('S', 'S'), ('L', 'L'), ('LIBS', 'Libs'), ('DEVS', 'Devs'), ('FONTS', 'Fonts'),
                                                       ('ENVARC', 'Prefs/Env-Archive'), ('SYS', ''))) + """CD SYS:
DH0:C/Execute S:Startup-Sequence
"""


def base(a, w):
    tmp = w('tmp')
    os.makedirs(tmp, exist_ok=True)
    os.replace(stockwb31.make(a.adfs, tmp, a.wb31_pre, size='24Mi'), w('start.hdf'))
    mkcd.xdf(w('start.hdf'), 'relabel', 'Start')
    with amivol.Volume(w('start.hdf')) as v:
        with open(os.path.join(a.build, 'Floppy'), 'rb') as f: v.write('C/Floppy', f.read())
        for n in DISKS:
            with open(os.path.join(a.adfs, 'amiga-wb31_%s.adf' % n.lower()), 'rb') as f: v.write('%s.adf' % n, f.read())
        v.replace('S/Startup-Sequence', START.encode('latin-1'))


class Run(stock39.Run):
    """stock39's, with the modem port as a socket and the screen's text read (Kickstart's topaz 8, each line of the chip
    set's screen two rows of the Mac's)"""
    def __init__(self, a, name, *vols):
        port = R.free_port()
        keep = Q.Qemu
        Q.Qemu = lambda *p: keep(*p, extra_serial=['-chardev', 'socket,id=sa,host=127.0.0.1,port=%d,server=on,wait=off' % port, '-serial', 'chardev:sa'])
        try: super().__init__(a, name, *vols)
        finally: Q.Qemu = keep
        self.sock, self.got = socket.create_connection(('127.0.0.1', port), timeout=10), b''
        self.sock.settimeout(0.5)

    def shell(self, line, want, limit=60):
        """a line for the Shell on the modem port; until want is in what it answers"""
        self.got = b''
        self.sock.sendall(line.encode('latin-1') + b'\r')
        end = time.time() + limit
        while want.encode('latin-1') not in self.got:
            if time.time() > end: self.fail('the Shell on AUX: answers %r to %s' % (self.got[-200:], line))
            try: self.got += self.sock.recv(4096)
            except socket.timeout: pass

    def at(self, text):
        """(x, y) of text on the Mac screen or None"""
        w, h, px = self.shot()
        for first in (0, 1):
            p = R.text_at((w, (h - first) // 2, b''.join(px[y * w * 3:(y + 1) * w * 3] for y in range(first, h - 1, 2))), text)
            if p: return p[0], 2 * p[1] + first
        return None

    def until(self, text, limit=120):
        end = time.time() + limit
        while True:
            p = self.at(text)
            if p: return p
            if time.time() > end: self.fail('not on the screen: "%s"' % text)
            time.sleep(0.5)


def cwb(a, w):
    out = w('stock-cwb-advsp.hdf')
    stock39.copy(a.package, out)
    os.chmod(out, 0o644)
    with Run(a, 'advsp', w('start.hdf'), out) as r:
        def disk(n): r.shell('DH0:C/Floppy DF0: DH0:%s.adf' % n, 'inserted')
        def page(text, limit=120): r.until(text, limit); r.until('RETURN' if 'RETURN' in text else 'Continue.', 30); r.n += 1; r.still(1)
        def ret(): r.q.sendkey('ret')
        page('Press RETURN to continue.', 240); ret()
        page('Press RETURN to begin.'); ret()
        r.until('Please Insert a Workbench 3.0 disk')
        disk(DISKS[0]); ret()
        r.until('Do you want to upgrade to Workbench 3.1?'); r.n += 1; r.shot()
        r.q.sendkey('y'); ret()
        for n in DISKS[1:]:
            r.until('Please Insert %s 3.1 disk' % n, 600); r.n += 1; r.shot()
            disk(n); ret()
        for text, gadget in CHOICES:
            r.until(text, 600)
            if text != 'Choose Theme:':         # its requester opens without a RETURN before it
                r.until('Press RETURN to choose.'); r.n += 1; r.shot()
                ret()
            r.until(gadget)
            r.still(2)
            x, y = r.at(gadget)
            r.click(x + 8, y + 6, secs=0)
            r.aim(580, 440)                     # off the next page's text
        r.until('Installation Complete!', 300); r.n += 1
        r.still(5)                              # the FFS writes its buffers back
        r.shell('DH0:C/Floppy DF0: EJECT', 'ejected')
        r.clean()
    with amivol.Volume(out) as v: v.delete(stock39.BOOTLOG)


def compare(a, w):
    def read(img):
        with amivol.Volume(img) as v: return stock39.files(v)
    stock39.copy(a.package, w('package.hdf')); os.chmod(w('package.hdf'), 0o644)
    t, p, d = read(w('stock-cwb-advsp.hdf')), read(w('package.hdf')), {}
    os.remove(w('package.hdf'))
    for n in DISKS:
        stock39.copy(os.path.join(a.adfs, 'amiga-wb31_%s.adf' % n.lower()), w('disk.adf')); os.chmod(w('disk.adf'), 0o644)
        for f, h in read(w('disk.adf')).items(): d.setdefault(h, '%s:%s' % (n, f))
    os.remove(w('disk.adf'))
    of_package = set(p.values())
    other = [f for f, h in sorted(t.items()) if p.get(f) != h and h not in d]
    print('stock-cwb-advsp: %d files, %d as the package, %d from the disks in place of the package\'s or new, %d as neither:' % (
        len(t), sum(p.get(f) == h for f, h in t.items()), sum(p.get(f) != h and h in d for f, h in t.items()), len(other)))
    print('  ' + ', '.join(f + (' (another file of the package)' if t[f] in of_package else '') for f in other))
    print('  of the package not there: ' + ', '.join(sorted(set(p) - set(t))))


def check(a, w):
    stock39.copy(w('stock-cwb-advsp.hdf'), w('check.hdf'))
    with stock39.Run(a, 'check-advsp', w('check.hdf')) as r:
        r.desktop(1)
        r.clean()
        r.q.screendump(w('check-advsp.ppm'))
    print(mkcd.sh([mkcd.XDF, w('stock-cwb-advsp.hdf'), 'info']).rstrip())
    os.remove(w('check.hdf'))


STEPS = {'base': base, 'cwb': cwb, 'compare': compare, 'check': check}


def main():
    p = argparse.ArgumentParser(description='The stock ClassicWB ADVSP volume.')
    p.add_argument('--work', required=True, help='folder of the volumes, the screens and the logs')
    for n, h in (('--adfs', 'the six Workbench 3.1 ADFs'), ('--wb31-pre', "stockwb31.py's pre-install image"), ('--package', "ClassicWB_ADVSP_v28's System.hdf")):
        p.add_argument(n, required=True, help=h)
    p.add_argument('--build', default=os.path.join(HERE, 'out'))
    p.add_argument('--steps', default=','.join(STEPS))
    a = p.parse_args()
    a.work = os.path.abspath(a.work)
    os.makedirs(a.work, exist_ok=True)
    for s in a.steps.split(','):
        t = time.time()
        STEPS[s](a, lambda f: os.path.join(a.work, f))
        print('%s: done, %d s' % (s, time.time() - t), flush=True)


if __name__ == '__main__': main()
