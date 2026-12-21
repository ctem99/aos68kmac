#!/usr/bin/env python3
"""stock39.py: makes the two stock AmigaOS 3.9 volumes of the install CD (CLAUDE.md D9) in qemu, each system's own
installer driven through the monitor (mouse and keys; every screen is kept in <work>/shots):

  stock-os39.hdf      AmigaOS 3.9 retail: Workbench 3.1 from the six ADFs on 500 MB, then the installer of the
                      OS 3.9 CD from CD0:; no Boing Bag, nothing of the port
  stock-cwb-os39.hdf  ClassicWB OS 3.9 v28: the package's System.hdf as DH1: beside OS 3.9 with the Boing Bags 1
                      and 2 as DH0:, its own installer Install_CWB39

Steps (--steps, default all; each writes its volume to <work>, the next ones read it from there):
  base   wb31.hdf: Workbench 3.1 (stockwb31.py), with the CD filesystem (cdfs/install.py) for the installer;
         os39cd.iso: the CD's raw 2352-byte sectors as 2048-byte ones; work.hdf: the Boing Bag drawers
  os39   os39.hdf: "OS3.9 full installation over OS3.0 or empty HD"; no printer, American keymap, English, backdrops
  retail stock-os39.hdf: without the CD filesystem and the cartridge's S/Boot.log; every file compared with
         Workbench 3.1 and the CD: what is as neither is printed
  bb     bb.hdf: Boing Bag 1 (no further language) and 2 (Intermediate User, "Do NOT install" the ROM update: the
         installer's default) on a copy of it with the CD filesystem (Boing Bag 1 asks for the CD); only DH0: of
         the next step
  cwb    stock-cwb-os39.hdf: iGame artwork Remove, Palette Default 16, Theme None, Copper, Black border and
         StackAttack Disable, AntiClick, CyberBugFix, FreeWheel and MyClock Enable; then its one change: DEVS:
         "AmigaOS ROM Update" is the package's own ".OS39" file, not Boing Bag 2's, whose exec 45.20 starts anew
         outside the cartridge's patches (docs/install.md "A system's own installer")
  check  a copy of each result started alone to its desktop: check-os39.ppm, check-cwb.ppm; an [alert] or [exc]
         line in the log ends the script with status 1

Usage (amitools: the venv python; first make all macfs; host tools: unar):
  python -I stock39.py --work DIR --adfs DIR --wb31-pre GZ --cd IMG --bags DIR --package HDF [--steps a,b]
--bags: BoingBag39-1.lha, BB3.9-2.lha, BB3.9-2-Contribution.lha. The sources are only read."""
import argparse, hashlib, os, shutil, struct, subprocess, sys, time, unicodedata

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.join(HERE, 'tests')]
import amivol, mkcd, stockwb31
import qemu as Q

BAGS = ('BoingBag39-1', 'BB3.9-2', 'BB3.9-2-Contribution')
CDFS = ['L/MacFileSystem', 'L/MacFileSystem.hfsplus', 'L/MacFileSystem.iso'] + [
    'Devs/DOSDrivers/' + n + x for n in ('CD0', 'MAC0', 'MAC1', 'MAC2', 'MAC3') for x in ('', '.info')]
BOOTLOG = 'S/Boot.log'                  # written by the development build's cartridge at every start
ROMUPD = 'Devs/AmigaOS ROM Update'
SCROLL, ICON = 2, (326, 276)           # clicks on the Workbench window's down arrow, Install_CWB39 then
nfc = lambda s: unicodedata.normalize('NFC', s)


def copy(src, dst):
    if os.path.exists(dst): os.remove(dst)
    subprocess.run(['/bin/cp', '-c', src, dst], check=True)


class Run:
    """qemu with the boot disk at SCSI ID 0, the volumes at 1 and 2 (DH0:, DH1:) and the CD at 3"""
    def __init__(self, a, name, *vols, cd=None):
        self.name, self.n, self.shots = name, 0, os.path.join(a.work, 'shots')
        os.makedirs(self.shots, exist_ok=True)
        boot = os.path.join(a.work, 'boot.hda')
        copy(os.path.join(a.build, 'HD00_512.hda'), boot)
        args = []
        for i, f in enumerate((boot,) + vols):
            args += ['-device', 'scsi-hd,scsi-id=%d,drive=hd%d' % (i, i), '-drive', 'if=none,id=hd%d,format=raw,file=%s' % (i, f)]
        if cd: args += ['-device', 'scsi-cd,scsi-id=3,drive=cd0', '-drive', 'if=none,id=cd0,media=cdrom,readonly=on,format=raw,file=' + cd]
        self.q = Q.Qemu('stock39 ' + name, os.path.join(a.work, 'run-' + name), args)

    def __enter__(self): return self
    def __exit__(self, *x): self.q.stop()

    def fail(self, what): sys.exit('%s, step %d: %s (%s)' % (self.name, self.n, what, self.shots))

    def shot(self):
        if not self.q.alive(): self.fail('qemu ended: ' + self.q.log()[-200:])
        return self.q.screendump(os.path.join(self.shots, '%s-%02d.ppm' % (self.name, self.n)))

    def still(self, secs=3, limit=60):
        """until the screen has not changed for secs"""
        end, last, t = time.time() + limit, None, time.time()
        while time.time() < end:
            h = self.shot()[2]
            if h != last: last, t = h, time.time()
            elif time.time() - t >= secs: return h
            time.sleep(0.5)
        self.fail('the screen does not come to rest in %d s' % limit)

    def desktop(self, start, secs=12, limit=240):
        """the start of that number of this run (SetPatch's ROM update starts OS 3.9 a second time), then a still screen"""
        if not self.q.wait_log(r'boot #%02d' % start, limit): self.fail('no start %d' % start)
        if not self.q.wait_log(r'RAM summary(?s:.*)boot #%02d(?s:.*)RAM summary' % start if start > 1 else 'RAM summary', 60): self.fail('start %d stops early' % start)
        self.still(secs, limit)

    def pointer(self):
        """the Workbench pointer's tip: the first two pixels of its colour (the installers' screens hold other reds)"""
        w, _, px = self.shot()
        i = px.find(b'\xee\x44\x44\xee\x44\x44')
        while i >= 0 and i % 3: i = px.find(b'\xee\x44\x44\xee\x44\x44', i + 1)
        return None if i < 0 else (i // 3 % w, i // 3 // w)

    def aim(self, x, y):
        """the pointer moved to x, y"""
        for _ in range(40):
            p = self.pointer()
            if p is None: self.fail('no pointer')
            d = (x - p[0], y - p[1])
            if max(map(abs, d)) <= 2: break
            self.q.mouse_move(*[0 if abs(v) <= 2 else max(-60, min(60, int(v * 0.6) or (1 if v > 0 else -1))) for v in d])
            time.sleep(0.12)
        else: self.fail('pointer at %s, not at %d,%d' % (p, x, y))

    def click(self, x, y, times=1, secs=3, limit=60, same=False):
        """the pointer moved to x, y, the button, then a still screen, which must have changed (unless same)"""
        self.aim(x, y)
        before = self.shot()[2]
        self.n += 1
        for _ in range(times):
            self.q.mouse_button(1); time.sleep(0.1); self.q.mouse_button(0); time.sleep(0.1)
        if secs and self.still(secs, limit) == before and not same: self.fail('no change after the click at %d,%d' % (x, y))

    def ret(self, secs=2, limit=60):
        before = self.shot()[2]
        self.n += 1
        self.q.sendkey('ret')
        if self.still(secs, limit) == before: self.fail('no change after RETURN')

    def clean(self):
        bad = [l for l in self.q.log().splitlines() if '[alert]' in l or '[exc]' in l]
        if bad: self.fail('in the log: ' + ' | '.join(bad[:3]))


# ---- the sources
def cd_sectors(src, dst):
    """a raw image (2352-byte sectors, mode 1: 12 sync, 4 header, 2048 data, 288 EDC/ECC) as 2048-byte sectors"""
    with open(src, 'rb') as f, open(dst, 'wb') as o:
        while True:
            b = f.read(2352 * 4096)
            if not b: return
            o.write(b''.join(b[i + 16:i + 2064] for i in range(0, len(b), 2352)))


def iso_hashes(iso):
    """sha1 of every file of an ISO 9660 image (primary volume descriptor; directory records)"""
    out = set()
    with open(iso, 'rb') as f:
        def read(lba, n): f.seek(lba * 2048); return f.read(n)
        def walk(lba, size):
            d, i = read(lba, size), 0
            while i < size:
                n = d[i]
                if not n: i = (i // 2048 + 1) * 2048; continue
                at, ln, flags = struct.unpack('>I', d[i + 6:i + 10])[0], struct.unpack('>I', d[i + 14:i + 18])[0], d[i + 25]
                if d[i + 33:i + 33 + d[i + 32]] not in (b'\0', b'\1'):
                    if flags & 2: walk(at, ln)
                    else: out.add(hashlib.sha1(read(at, ln)).hexdigest())
                i += n
        root = read(16, 2048)[156:190]
        walk(struct.unpack('>I', root[6:10])[0], struct.unpack('>I', root[14:18])[0])
    return out


def files(v):
    """path -> sha1 of a volume's files"""
    r = {}
    def walk(d, p):
        for e in d.get_entries():
            n = p + e.name.get_unicode_name()
            if e.is_dir(): walk(e, n + '/')
            else: r[nfc(n).lower()] = hashlib.sha1(e.get_file_data()).hexdigest(); e.flush()
    walk(v.vol.get_root_dir(), '')
    return r


def cdfs(a, img):
    """the port's CD filesystem (CD0:) for an installer that reads the CD"""
    mkcd.sh(mkcd.PY + [os.path.join(HERE, 'cdfs', 'install.py'), img, '--handler', os.path.join(a.build, 'macfs', 'MacFileSystem')])


# ---- the steps
def base(a, w):
    tmp = w('tmp')
    os.makedirs(tmp, exist_ok=True)
    os.replace(stockwb31.make(a.adfs, tmp, a.wb31_pre, size='500Mi'), w('wb31.hdf'))
    copy(w('wb31.hdf'), w('os39.hdf'))
    cdfs(a, w('os39.hdf'))
    cd_sectors(a.cd, w('os39cd.iso'))
    if os.path.exists(w('work.hdf')): os.remove(w('work.hdf'))
    mkcd.xdf(w('work.hdf'), 'create', 'size=64Mi', '+', 'format', 'Work', 'ffs')
    with amivol.Volume(w('work.hdf')) as v:
        for b in BAGS:
            top = os.path.join(tmp, b)
            if os.path.isdir(top): shutil.rmtree(top)
            subprocess.run(['unar', '-q', '-D', '-e', 'iso-8859-1', '-o', top, os.path.join(a.bags, b + '.lha')], check=True)
            for r, ds, fs in os.walk(top):
                ds.sort()
                rel = '' if r == top else nfc(os.path.relpath(r, top)) + '/'
                for x in ds:
                    if not v.exists(rel + nfc(x)): v.makedir(rel + nfc(x))
                for x in sorted(fs):
                    if v.exists(rel + nfc(x)): continue
                    with open(os.path.join(r, x), 'rb') as f: v.write(rel + nfc(x), f.read())


def os39(a, w):
    with Run(a, 'os39', w('os39.hdf'), cd=w('os39cd.iso')) as r:
        r.desktop(1, 8)
        r.click(84, 260, 2)                     # the CD
        r.click(146, 190, 2)                    # OS-Version3.9
        r.click(280, 170, 2)                    # OS3.9-Installation
        r.click(224, 322)                       # OS3.9 full installation over OS3.0 or empty HD
        r.click(300, 432)                       # Proceed
        r.click(300, 459)                       # the emergency disk
        r.click(300, 459)                       # the introduction
        r.click(300, 432)                       # the licence: Accept
        r.click(300, 432)                       # Install for Real, Log File None
        r.click(290, 246, same=True)            # DH0: (Workbench)
        r.click(266, 405)                       # Proceed
        r.click(266, 432)                       # languages: English
        r.click(266, 432)                       # printers: none
        r.click(266, 432)
        r.click(266, 432)                       # keymap: American
        r.click(266, 432, secs=20, limit=600)   # backdrops: Yes; the files
        r.clean()
        r.click(300, 459, secs=0)               # "installation of Release 3.9 is now complete": Proceed, a reset
        if not r.q.wait_log('boot #02', 60): r.fail('no reset at the end')


def retail(a, w):
    copy(w('os39.hdf'), w('stock-os39.hdf'))
    with amivol.Volume(w('stock-os39.hdf')) as v:
        for p in CDFS + [BOOTLOG]: v.delete(p)
        t = files(v)
    with amivol.Volume(w('wb31.hdf')) as v: b = files(v)
    cd = iso_hashes(w('os39cd.iso'))
    other = [p for p, h in sorted(t.items()) if b.get(p) != h and h not in cd]
    print('stock-os39: %d files, %d as Workbench 3.1, %d as on the CD, %d changed by the installer:' % (
        len(t), sum(b.get(p) == h for p, h in t.items()), sum(b.get(p) != h and h in cd for p, h in t.items()), len(other)))
    print('  ' + ', '.join(other))
    gone = sorted(set(b) - set(t))
    print('  of Workbench 3.1 not there: %d files of the languages not chosen; %s' % (
        sum(p.startswith('locale/') for p in gone), ', '.join(p for p in gone if not p.startswith('locale/')) or 'no other'))


def bb(a, w):
    copy(w('stock-os39.hdf'), w('bb.hdf'))
    cdfs(a, w('bb.hdf'))                        # Boing Bag 1 asks for the OS 3.9 CD
    with Run(a, 'bb1', w('bb.hdf'), w('work.hdf'), cd=w('os39cd.iso')) as r:
        r.desktop(2)
        r.click(120, 100, 2)                    # Work
        r.click(126, 170, 2)                    # BoingBag3.9-1
        r.click(156, 260, 2)                    # Installation
        r.click(200, 370)
        r.click(200, 344)                       # Install for Real, Log File None
        r.click(174, 318, same=True)            # Workbench:
        r.click(174, 370)
        r.click(174, 344, secs=12, limit=300)   # no further language; the files
        r.clean()
        r.click(174, 370, same=True)
    with Run(a, 'bb2', w('bb.hdf'), w('work.hdf'), cd=w('os39cd.iso')) as r:
        r.desktop(2)
        r.click(120, 100, 2)                    # Work
        r.click(282, 170, 2)                    # BoingBag3.9-2
        r.click(116, 380, 2)                    # Installation
        r.click(200, 370)
        r.click(174, 344)                       # Intermediate User
        r.click(174, 344)                       # Install for Real, Log File None
        r.click(174, 318, same=True)            # Workbench:
        r.click(174, 370)
        r.click(200, 344, secs=12, limit=300)   # ROM update: Do NOT install; the files
        r.clean()
        r.click(200, 370, same=True)


def cwb(a, w):
    out = w('stock-cwb-os39.hdf')
    copy(a.package, out)
    os.chmod(out, 0o644)
    copy(w('bb.hdf'), w('cwb-dh0.hdf'))
    with Run(a, 'cwb', w('cwb-dh0.hdf'), out) as r:
        r.desktop(2)
        for _ in range(SCROLL): r.click(630, 450, secs=0)
        r.still()
        r.click(*ICON, times=2)                 # Install_CWB39, left out on the Workbench
        r.ret(6)                                # the version check: Boing Bags 1 and 2 found
        r.ret(12, 600)                          # the files of DH0:; the first question
        for x in (136,                          # iGame artwork: Remove
                  56,                           # palette: Default 16
                  0,                            # theme (a requester without RETURN before it): None
                  130, 130, 130,                # Copper, Black border, StackAttack: Disable
                  44, 44, 44, 44):              # AntiClick, CyberBugFix, FreeWheel, MyClock: Enable
            if x: r.ret()
            r.click(x or 40, 86, secs=6)
        r.clean()
    with amivol.Volume(out) as v:
        d = v.read(ROMUPD + '.OS39')
        v.delete(ROMUPD)
        v.write(ROMUPD, d)


def check(a, w):
    for name, img, start in (('os39', 'stock-os39.hdf', 2), ('cwb', 'stock-cwb-os39.hdf', 2)):
        copy(w(img), w('check.hdf'))
        with Run(a, 'check-' + name, w('check.hdf')) as r:
            r.desktop(start)
            r.clean()
            r.q.screendump(w('check-%s.ppm' % name))
        print(img + '\n' + mkcd.sh([mkcd.XDF, w(img), 'info']).rstrip())
    os.remove(w('check.hdf'))


STEPS = {'base': base, 'os39': os39, 'retail': retail, 'bb': bb, 'cwb': cwb, 'check': check}


def main():
    p = argparse.ArgumentParser(description='The stock AmigaOS 3.9 volumes: retail and ClassicWB.')
    p.add_argument('--work', required=True, help='folder of the volumes, the screens and the logs')
    for n, h in (('--adfs', 'the six Workbench 3.1 ADFs'), ('--wb31-pre', "stockwb31.py's pre-install image"), ('--cd', 'the OS 3.9 CD, raw 2352-byte sectors'),
                 ('--bags', 'folder of the Boing Bag archives'), ('--package', "ClassicWB_OS39_v28's System.hdf")):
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
