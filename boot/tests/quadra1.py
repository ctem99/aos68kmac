#!/usr/bin/env python3
"""quadra1.py: the test of the card for a run on the real Mac (bench/hwprobe/quadra1.py), in qemu with the Mac ROM.

usage: python3 -I tests/quadra1.py --card <folder> --work <folder> [--only clean|faults|person] [--set FILE]

<folder> of --card: the card (HD00_512.hda, "CD3 PDMA.iso"); each part runs on a copy in --work.
clean   the script started as the sheet says (Right Amiga E, "Execute S:Quadra1") runs to its end in one start: every
        measurement of S:Quadra1-Run started once and ended with return code 0, its report read back with reports.py and
        holding what it should, no alert or exception.
faults  the same with quadra1/fault.c in the place of four measurements: Speed_tick and PDMA hang the CPU with their report open,
        DAFB_default fails with return code 20, EASC crashes. After each stop qemu ends (the Mac switched off), starts
        again on the same image and the same line is typed: every other measurement has run once and has its report.
person  parts B to H of the sheet, typed and clicked as it says, each start a new qemu on the same image: the 50 Hz trial and
        the tones; a display mode of another depth chosen in Hardware Options with Save, used at the next start, then
        Automatic again; CPU Caches Write-Through and Data Only with Use and Boot, gone at the next start; the hardware test
        with D held; PDMA_slow; the interrupt button (monitor command nmi) three times in each window of HWProbe NMI and once
        after it; Chip Set CD32 and S:CD32, the sectors' checksum that of the CD image. Each report is read back. After it
        the Mac's parameter RAM (qemu's if=mtd file, filled by the Mac ROM in three starts) is as before, and so is a second disk at ID 4; of
        the card's blocks outside the AmigaOS partition only the settings, the reports, the scratch area and the HFS volume.
--set   a script of quadra1/ (Quadra1, Quadra1-Run or Quadra1-Step) put on the copy in place of the card's.
Exit status 0 when every part passes, else 1. A wait ends at a line of the guest's console; the times given to it
only end a run that has stopped."""
import argparse, hashlib, os, re, shutil, struct, subprocess, sys, time

HERE = os.path.dirname(os.path.abspath(__file__))
BOOT = os.path.dirname(HERE)
SRC = os.path.join(BOOT, 'bench', 'hwprobe', 'quadra1')
sys.path[:0] = [HERE, BOOT]
import amivol                    # starts this script again under the amitools venv when it has to
import qemu as Q
import reports

LIMIT = 3600                     # host seconds without a new step after which a run has stopped
KEYS = {' ': 'spc', ':': 'shift-semicolon', '-': 'minus', '\n': 'ret', ',': 'comma', '=': 'equal', '_': 'shift-minus', '"': 'shift-apostrophe',
        '.': 'dot', '/': 'slash'}
FAULTS = {'Speed_tick': 'hang', 'DAFB_default': 'fail', 'PDMA': 'hang', 'EASC': 'crash'}
# what each report must hold, in qemu
WANT = {
    'CART_adb': ['Transactions given up (no interrupt)', 'Unexpected interrupts by level', 'Trapped custom-register writes'],
    'Speed_tick': [r'^Tick.*: \d+ '],
    'Speed_workbench': [r'^BLTAFWM.*: \d+ ns', r'drag.*: \d+ us', r'^.*[Dd]rawer.*: \d+ us', r'CIA write time.*: \d+ ns per ms'],
    'Speed_blitter': [r': \d+ ns per word'],
    'Speed_cpu': [r'PFLUSHA.*: \d+ ns', r'CPUSHA BC.*: \d+ ns'],
    'Speed_render': [r'MOVE16 off: \d+', r'c2p.*: \d+ us'],
    'Speed_maccard': [r'fill 256 x 256, MOVE16 off: \d+', r'copy 256 x 256, MOVE16 off: \d+'],
    'Speed_scsi': [r'SCSI read 64 KB: \d+', r'SCSI read 512 bytes: \d+'],
    'Speed_paula': [r': \d+ '],
    'Speed_forms': [r'^Write form, .*: right', r'^Not run: '],
    'Extension': ['Unexpected interrupts by level', 'Page 0 write faults', 'MMU translation'],
    'DAFB_default': ['Mac ROM checksum: $F1ACAD13', 'MOVE16 VRAM to RAM, page mode on:'],
    'FPU': ['Trapped without 68040.library:', 'Put back: slot 11'],
    'Coherency': ['C1: run after CPUSHA BC: d0 = 1 (', 'MOVEC 0 to CACR'],
    'PDMA': ['Blind write, long moves: ', 'Blind write, word moves: ', 'Bytes different from the polled read: 0 in 0 commands'],
    'PDMA_CD': ['Bytes different from the polled read: 0 in 0 commands'],
    'PDMA_CD5': [r'^Not opened: '],
    'EASC': ['FIFO B refilled', 'Put back: '],
    'Forms': [r'^Write form, .*MOVE16.*: right', r'^Write form, .*TAS.*: right'],
    'Speed_vbr0': [r'VBR 0.*: \d+'],
    'Extension_end': ['Unexpected interrupts by level', 'Page 0 write faults'],
    'RAMLog': ['[quadra1] start Speed_vbr0'],
}


class Fail(Exception): pass


def check(ok, text):
    if not ok: raise Fail(text)


STEP = re.compile(r'^C:Execute S:Quadra1-Step (\S+) (.*)$', re.M)


def steps(run_file):
    return STEP.findall(open(run_file, encoding='latin-1').read())


def with_volume(img, fn, tmp):
    """fn(volume) on the image's AmigaOS partition, written back"""
    st, n = reports.ffs_part(img)
    part = os.path.join(tmp, 'part.hdf')
    with open(img, 'rb') as f, open(part, 'wb') as o:
        f.seek(st * 512); o.write(f.read(n * 512))
    with amivol.Volume(part) as v: r = fn(v)
    with open(part, 'rb') as f, open(img, 'r+b') as o:
        o.seek(st * 512); o.write(f.read())
    os.remove(part)
    return r


def bitmap_valid(img):
    """the root block's bitmap flag (512-byte blocks: long 78, -1 valid), from the middle of the partition"""
    st, n = reports.ffs_part(img)
    with open(img, 'rb') as f:
        f.seek((st + n // 2) * 512); r = struct.unpack('>128l', f.read(512))
    check(r[0] == 2 and r[127] == 1, 'Not found: the root block of the volume')      # T_HEADER, ST_ROOT
    return r[78] == -1


def fault_prog(d):
    """quadra1/fault.c built as the Makefile builds bench/reboot.c"""
    p = os.path.join(d, 'fault')
    run = lambda *c: subprocess.run([str(x) for x in c], check=True, cwd=BOOT)
    run('m68k-elf-gcc', '-mcpu=68040', '-O2', '-ffreestanding', '-fno-builtin', '-fno-tree-loop-distribute-patterns',
        '-fno-delete-null-pointer-checks', '-nostdlib', '-Wall', '-Wno-array-bounds', '-mpcrel', '-fomit-frame-pointer',
        '-c', os.path.join(SRC, 'fault.c'), '-o', p + '.o')
    run('m68k-elf-ld', '--no-warn-rwx-segments', '--defsym', 'BASE=0', '-T', 'stage2.ld', '-o', p + '.elf', p + '.o')
    run('m68k-elf-objcopy', '-O', 'binary', p + '.elf', p + '.bin')
    run(sys.executable, '-I', 'bench/mkhunk.py', p + '.bin', p)
    return open(p, 'rb').read()


def make_faulty(v, prog):
    """on volume v: S:Quadra1-Step starts C:<name>.p for a measurement, which is HWProbe or, for those of FAULTS, the fault
    program, its kind in S:Quadra1-Run in the place of HWProbe's command: the return code comes as from HWProbe"""
    step, runs, hwp = (v.read(p) for p in ('S/Quadra1-Step', 'S/Quadra1-Run', 'C/HWProbe'))
    old, new = b'\nC:HWProbe >NIL: {command} TO=T:{name}.txt\n', b'\nC:{name}.p >NIL: {command} TO=T:{name}.txt\n'
    check(step.count(old) == 1, 'Not found: the command line of Quadra1-Step')
    v.replace('S/Quadra1-Step', step.replace(old, new))
    runs = runs.decode('latin-1')
    for n, _ in STEP.findall(runs): v.write('C/%s.p' % n, prog if n in FAULTS else hwp)
    v.replace('S/Quadra1-Run', STEP.sub(lambda m: 'C:Execute S:Quadra1-Step %s %s' % (m.group(1), FAULTS.get(m.group(1), m.group(2))), runs).encode('latin-1'))


def start(q, d, n, text='Execute S:Quadra1\n'):
    """the Workbench up, then the line of the sheet typed as a person does"""
    check(q.wait_log(r'SetSwitch on', LIMIT), 'Not started: the Workbench of start %d' % n)
    fr = lambda: int((re.findall(r'\[hb\] t \S+ frame ([0-9a-f]+)', q.log()) or ['0'])[-1], 16)
    f0, end = fr(), time.time() + LIMIT
    while fr() < f0 + 1000 and time.time() < end: time.sleep(0.5)      # 20 s of the guest's frames: its disk work done
    q.sendkey('meta_l-e', 100); time.sleep(3)
    for c in text:
        q.sendkey(KEYS.get(c) or ('shift-' + c.lower() if c.isupper() else c), 60); time.sleep(0.4)


def wait_end(q, pattern):
    """the pattern's match on the console; None when no new line of the script comes for LIMIT seconds"""
    seen, t = 0, time.time()
    while q.alive():
        log = q.log()
        m = re.search(pattern, log)
        if m: return m.group(0)
        n = log.count('[quadra1]')
        if n != seen: seen, t = n, time.time()
        if time.time() - t > LIMIT: return None
        time.sleep(1)


def run(args, name, faults):
    d = os.path.join(args.work, name)
    shutil.rmtree(d, ignore_errors=True); os.makedirs(d)
    img, iso = os.path.join(d, 'HD00_512.hda'), os.path.join(args.card, 'CD3 PDMA.iso')
    shutil.copyfile(os.path.join(args.card, 'HD00_512.hda'), img)

    def change(v):
        for p in args.set: v.replace('S/' + os.path.basename(p), open(p, 'rb').read())
        if faults:
            make_faulty(v, fault_prog(d))
        runf = os.path.join(d, 'Quadra1-Run')
        with open(runf, 'wb') as f: f.write(v.read('S/Quadra1-Run'))
        return runf
    st = steps(with_volume(img, change, d))
    names = [n for n, _ in st]
    check(len(names) == len(set(names)) and set(names) == set(WANT), 'Not matched: the steps %s' % names)
    stops = [n for n in names if faults and FAULTS.get(n) in ('hang', 'crash')]
    qargs = ['-drive', 'if=none,id=hd0,file=%s,format=raw' % img, '-device', 'scsi-hd,scsi-id=0,drive=hd0',
             '-drive', 'if=none,id=cd3,file=%s,media=cdrom,readonly=on' % iso, '-device', 'scsi-cd,scsi-id=3,drive=cd3']
    logs = []
    for n in range(len(stops) + 1):
        sd = os.path.join(d, 'start%d' % (n + 1))
        with Q.Qemu('quadra1-%s-%d' % (name, n + 1), sd, qargs) as q:
            start(q, sd, n + 1)
            check(q.wait_log(r'\[quadra1\] (start|hung) ', LIMIT), 'Not started: S:Quadra1 at start %d' % (n + 1))
            want = r'\[fault\] (hang|crash)' if n < len(stops) else r'\[quadra1\] all done'
            got = wait_end(q, want)
            if not got or n == len(stops): q.screendump(os.path.join(sd, 'end.ppm'))
            check(got, 'Stopped: start %d without "%s"; last %s' % (n + 1, want, re.findall(r'\[quadra1\][^\n]*', q.log())[-1:]))
            time.sleep(3)
            logs.append(q.log())
        check(bitmap_valid(img), 'Not valid: the volume after start %d (its bitmap flag): the next start has to validate it' % (n + 1))
    bad = [l for g in logs for l in g.split('\n') if re.search(r'\[alert\]|\[exc\]|\[istack\]', l)]
    check(len(bad) == (1 if faults else 0), 'Alert or exception: %s' % bad[:3])
    pd = os.path.join(d, 'probe')
    check(subprocess.run([sys.executable, '-I', os.path.join(BOOT, 'reports.py'), img, '--probe', pd], stdout=subprocess.DEVNULL).returncode == 0,
          'Not read: S:Probe with reports.py')
    prog = open(os.path.join(pd, 'Progress.txt'), encoding='latin-1').read()
    for n, c in st:
        s = len(re.findall(r'^start %s HWProbe ' % n, prog, re.M))
        e = re.findall(r'^end %s return code (\d+) ' % n, prog, re.M)
        h = len(re.findall(r'^hung %s ' % n, prog, re.M))
        w = (1, [], 1) if n in stops else (1, ['20'], 0) if faults and n in FAULTS else (1, ['0'], 0)
        check((s, e, h) == w, 'Not matched: %s in Progress.txt started %d, ended %s, hung %d; expected %s' % ((n, s, e, h) + (w,)))
    order = re.findall(r'^start (\S+) ', prog, re.M)
    check(order == names, 'Not matched: the order %s' % order)
    check(len(re.findall(r'^all done ', prog, re.M)) == 1 and len(re.findall(r'^build ', prog, re.M)) == len(stops) + 1, 'Not complete: Progress.txt')
    miss = []
    for n in names:
        if faults and n in FAULTS: continue
        p = os.path.join(pd, n + '.txt')
        t = open(p, encoding='latin-1').read() if os.path.exists(p) else ''
        if len(t) < 60: miss.append('%s: %d bytes' % (n, len(t))); continue
        miss += ['%s: %s' % (n, w) for w in WANT[n] if not (w in t or re.search(w, t, re.M))]
        if n != 'RAMLog' and re.search(r': wrong at |access fault', t) and n not in ('CART_adb',): miss.append('%s: wrong or access fault' % n)
    check(not miss, 'Not in the reports: %s' % miss)
    return '%d measurements in %d start%s, %d reports' % (len(names), len(stops) + 1, 's' if stops else '', len(names) - (len(FAULTS) if faults else 0))


# ---- the parts a person does
def typed(q, text):
    for c in text:
        q.sendkey(KEYS.get(c) or ('shift-' + c.lower() if c.isupper() else c), 60); time.sleep(0.4)


def frames(q, n):
    """n frames of the guest's display (50 a second)"""
    fr = lambda: int((re.findall(r'\[hb\] t \S+ frame ([0-9a-f]+)', q.log()) or ['0'])[-1], 16)
    f0, end = fr(), time.time() + LIMIT
    while q.alive() and fr() < f0 + n and time.time() < end: time.sleep(0.3)


class Person:
    def __init__(self, args):
        self.d = d = os.path.join(args.work, 'person')
        shutil.rmtree(d, ignore_errors=True); os.makedirs(d)
        self.img, self.other, self.pram = (os.path.join(d, n) for n in ('HD00_512.hda', 'other.hda', 'pram.img'))
        self.iso = os.path.join(args.card, 'CD3 PDMA.iso')
        shutil.copyfile(os.path.join(args.card, 'HD00_512.hda'), self.img)
        with open(self.pram, 'wb') as f: f.write(bytes(256))
        # another disk of the Mac: the boot image's Mac volume without boot blocks, its payload partition of a type nobody starts
        with open(os.path.join(BOOT, 'out', 'HD00_512.hda'), 'rb') as f: b = bytearray(f.read())
        b[96 * 512:98 * 512] = bytes(1024)
        for i in range(1, 8):
            if b[i * 512:i * 512 + 2] == b'PM' and b'AOS31' in b[i * 512 + 48:i * 512 + 80]: b[i * 512 + 48:i * 512 + 80] = b'Apple_Scratch'.ljust(32, b'\0')
        with open(self.other, 'wb') as f: f.write(b)
        self.n = 0
        self.notes = []

    def mac(self):
        self.n += 1
        a = ['-drive', 'file=%s,format=raw,if=mtd' % self.pram]
        for i, p in ((0, self.img), (4, self.other)):
            a += ['-drive', 'if=none,id=hd%d,file=%s,format=raw' % (i, p), '-device', 'scsi-hd,scsi-id=%d,drive=hd%d' % (i, i)]
        a += ['-drive', 'if=none,id=cd3,file=%s,media=cdrom,readonly=on' % self.iso, '-device', 'scsi-cd,scsi-id=3,drive=cd3']
        self.sd = os.path.join(self.d, 'start%d' % self.n)
        return Q.Qemu('quadra1-person-%d' % self.n, self.sd, a)

    def state(self): return [hashlib.sha256(open(p, 'rb').read()).hexdigest() for p in (self.pram, self.other)]

    def shot(self, q, name): return q.screendump(os.path.join(self.sd, name + '.ppm'))

    def shell(self, q, start_=0):
        end = time.time() + LIMIT
        # the RTG Workbench is there (Mac.card's SetSwitch), or, in another depth than 8 bits, the chip set's (no SetSwitch)
        while not re.search(r'SetSwitch on|InitCard: Mac:\d+x\d+ depth 000000(?!08)', q.log()[start_:]):
            check(q.alive() and time.time() < end, 'Not started: the Workbench of start %d' % self.n); time.sleep(0.5)
        frames(q, 1000)
        q.sendkey('meta_l-e', 100); time.sleep(3)
        typed(q, 'NewShell\n'); frames(q, 300)

    def type(self, q, line, name, during=None, secs=LIMIT):
        """a line of the sheet in the Shell, until its "Saved: <name>" stands on the screen"""
        import run as R
        typed(q, line + '\n')
        if during: during()
        end = time.time() + secs
        while time.time() < end:
            check(q.alive(), 'Ended: qemu during %s: %s' % (line, open(os.path.join(self.sd, 'qemu.txt'), errors='replace').read()[:200]))
            if R.text_on(self.shot(q, name), 'Saved: ' + name): return
            time.sleep(3)
        raise Fail('Not seen: "Saved: %s" (%s)' % (name, os.path.join(self.sd, name + '.ppm')))

    def click(self, q, x, y, what):
        check(q.click(x, y, os.path.join(self.sd, 'p.ppm')), 'Not clicked: ' + what); time.sleep(1)

    def menu(self, q):
        import run as R
        R.menu_button(q)
        check(q.wait_log(r'Early Startup Control', 120), 'Not opened: Early Startup Control')
        q.mouse_button(0); time.sleep(2)

    def cycle(self, q, x, y, text, what):
        """a cycle gadget clicked until it shows the text"""
        import run as R
        for _ in range(12):
            if R.text_on(self.shot(q, 'gadget'), text): return
            self.click(q, x, y, what)
            q.move_to(20, 440, os.path.join(self.sd, 'p.ppm'))      # the pointer off the text
        raise Fail('Not offered: %s %s (%s)' % (what, text, self.sd))

    def boot(self, q):
        """Boot of the first page: the machine starts again; the log's length before"""
        n = len(q.log())
        self.click(q, 165, 355, 'Boot')
        check(q.wait_log(r'boot #02', 120, start=n), 'Not started again: Boot')
        return n

    def clean(self, q):
        bad = [l for l in q.log().split('\n') if re.search(r'\[alert\]|\[exc\]|\[istack\]', l)]
        check(not bad, 'Alert or exception in start %d: %s' % (self.n, bad[:3]))
        time.sleep(3)


def person(args):
    import run as R
    p = Person(args)
    # the Mac ROM fills an empty parameter RAM, and bytes $F0-$FF at the second and the third start, with and without the card
    for _ in range(3):
        with p.mac() as q: p.shell(q); p.clean(q)
    before, base = p.state(), open(p.img, 'rb').read(53344 * 512)
    check(open(p.pram, 'rb').read() != bytes(256), 'Not in use: the parameter RAM file')
    p.save_blocks, bad = [], []

    def part_b():
        with p.mac() as q:
            p.shell(q)
            p.type(q, 'Execute S:Q Display50 DISPLAY50', 'Display50')
            p.type(q, 'Execute S:Q EASC_listen EASC', 'EASC_listen')
            p.type(q, 'Execute S:Q DAFB_default DAFB', 'DAFB_default')    # of part A; its size is what part C asks for
            typed(q, 'C:Search S:Probe/DAFB_default.txt "Frame buffer"\n'); frames(q, 200)
            check(R.text_on(p.shot(q, 'size'), '640 x 480, 8 bit'), 'Not shown: size and depth of the running mode')
            p.clean(q)

    def part_c():
        b0 = open(p.img, 'rb').read(53344 * 512)
        with p.mac() as q:
            p.menu(q)
            p.click(q, 465, 118, 'Hardware Options...')
            p.cycle(q, 380, 310, '640x480 32 Bit', 'Display Mode')
            p.shot(q, 'hardware'); p.click(q, 320, 355, 'Save')
            m = q.wait_log(r'\[bootmenu\] settings (not )?saved[^\n]*\n', 30)
            check(m and not m.group(1), 'Not saved: %s' % (m.group(0) if m else 'no line'))
            p.shot(q, 'after_save'); time.sleep(3)
        b1 = open(p.img, 'rb').read(53344 * 512)
        p.save_blocks = [i for i in range(53344) if b0[i * 512:i * 512 + 512] != b1[i * 512:i * 512 + 512]]
        with p.mac() as q:
            m = q.wait_log(r'\[s2\] Display Mode 640x480x32: [^\n]*', 300)
            check(m and ': set, base' in m.group(0), 'Not set at the next start: %s' % (m and m.group(0)))
            p.shell(q); p.type(q, 'Execute S:Q DAFB_32 DAFB', 'DAFB_32'); p.clean(q)
        with p.mac() as q:
            p.menu(q)
            p.click(q, 465, 118, 'Hardware Options...')
            p.cycle(q, 380, 310, 'Automatic (Mac', 'Display Mode')
            p.shot(q, 'hardware'); p.click(q, 320, 355, 'Save')
            check(q.wait_log(r'\[bootmenu\] settings saved', 30), 'Not saved: Automatic'); time.sleep(3)

    def part_d():
        for text, name in (('Write-Through', 'Coherency_WT'), ('Data Only', 'Coherency_DO')):
            with p.mac() as q:
                p.menu(q)
                check('Display Mode 640' not in q.log(), 'Still set: the display mode after Automatic and Save')
                p.click(q, 465, 254, 'CPU Options...')
                p.cycle(q, 500, 156, text, 'CPU Caches')
                p.shot(q, 'cpu'); p.click(q, 111, 355, 'Use')
                n = p.boot(q)
                m = q.wait_log(r'CPU Options: CPU equipped, caches ([^,]*)', 120, start=n)
                check(m and m.group(1) == text, 'Not in effect: caches %s (%s)' % (text, m and m.group(1)))
                p.shell(q, n); p.type(q, 'Execute S:Q %s COHERENCY' % name, name); p.clean(q)

    def part_e():
        with p.mac() as q:
            check(q.wait_log(r'taking over', 300), 'Not reached: the countdown')
            for _ in range(6): q.sendkey('d', 600); time.sleep(0.4)
            check(q.wait_log(r'Return: start', 300), 'Not shown: the first screen of the hardware test')
            p.shot(q, 'first'); time.sleep(1); q.sendkey('ret', 200)
            check(q.wait_log(r'A key or the mouse button restarts the Mac', LIMIT), 'Not finished: the hardware test')
            p.shot(q, 'end'); n = len(q.log()); time.sleep(3); q.sendkey('spc', 300)
            check(q.wait_log(r'stage 2 loader', 300, start=n), 'Not restarted: the Mac after a key')
            m = q.wait_log(r'CPU Options: CPU equipped, caches ([^,]*)', 300, start=n)
            check(m and m.group(1) == 'Copyback', 'Not gone: the cache setting (%s)' % (m and m.group(1)))
            # F, G at the same start
            p.shell(q, n)
            p.type(q, 'Execute S:Q PDMA_slow PDMA WRITE SIZE=8192', 'PDMA_slow')
            p.type(q, 'Execute S:Q PDMA_CD_slow PDMA UNIT=3', 'PDMA_CD_slow')

            def button():
                for w in (1, 2):
                    end = time.time() + 600
                    while not R.text_on(p.shot(q, 'nmi'), 'Window %d, 15 s' % w):
                        check(q.alive() and time.time() < end, 'Not shown: window %d of HWProbe NMI' % w); time.sleep(0.2)
                    for _ in range(3): q.mon.cmd('nmi'); frames(q, 60)
            p.type(q, 'Execute S:Q NMI NMI', 'NMI', button)
            q.mon.cmd('nmi'); frames(q, 200)                            # once more with nobody waiting for it
            check(q.alive(), 'Ended: qemu at the interrupt button outside the windows')
            p.type(q, 'Execute S:Q After_NMI SPEED TICK', 'After_NMI')
            p.clean(q)

    def part_h():
        with p.mac() as q:
            p.menu(q)
            p.click(q, 465, 118, 'Hardware Options...')
            p.click(q, 38, 188, 'Chip Set CD32')
            p.shot(q, 'hardware'); p.click(q, 111, 355, 'Use')
            n = p.boot(q)
            check(q.wait_log(r'boot settings[^\n]*chip set CD32,', 120, start=n), 'Not in effect: Chip Set CD32')
            p.shell(q, n); p.type(q, 'Execute S:CD32', 'Akiko'); p.clean(q)

    for f in (part_b, part_c, part_d, part_e, part_h):
        try: f()
        except Fail as e: bad.append('%s: %s' % (f.__name__, e))         # the other parts run all the same
    check(not bad, '; '.join(bad))
    after, now = p.state(), open(p.img, 'rb').read(53344 * 512)
    check(before[0] == after[0], 'Changed: the parameter RAM (%s)' % p.pram)
    check(before[1] == after[1], 'Changed: the disk at ID 4')
    ch = [i for i in range(53344) if base[i * 512:i * 512 + 512] != now[i * 512:i * 512 + 512]]
    pd = os.path.join(p.d, 'probe')
    check(subprocess.run([sys.executable, '-I', os.path.join(BOOT, 'reports.py'), p.img, '--probe', pd, '--extract', os.path.join(p.d, 'hfs')],
                         stdout=subprocess.DEVNULL).returncode == 0, 'Not read: the card with reports.py')
    t = lambda n: open(os.path.join(pd, n + '.txt'), encoding='latin-1').read() if os.path.exists(os.path.join(pd, n + '.txt')) else ''
    names = ('Display50', 'EASC_listen', 'DAFB_32', 'Coherency_WT', 'Coherency_DO', 'PDMA_slow', 'PDMA_CD_slow', 'NMI', 'After_NMI', 'Akiko')
    miss = [n for n in names if len(t(n)) < 60]
    check(not miss, 'Not on the card: %s' % miss)
    check(os.path.exists(os.path.join(p.d, 'hfs', 'Hardware test.txt')), 'Not on the card: Hardware test.txt')
    check(len(re.findall(r'^Step \d: tone', t('EASC_listen'), re.M)) == 6, 'Not six tones: EASC_listen')
    want = 0
    with open(p.iso, 'rb') as f:
        f.seek(16 * 2048)
        for v in struct.unpack('>20480I', f.read(40 * 2048)): want = ((want << 1 | want >> 31) + v) & 0xFFFFFFFF
    ak = t('Akiko')
    check('BAD' not in ak and 'os end' in ak and len(re.findall(r'sectors(?: \w{8}){3} %08x ok' % want, ak)) == 2, 'Not right: Akiko: %s' % re.findall(r'\[akitest\][^\n]*', ak)[-6:])
    runs = []
    for i in ch:
        if runs and i == runs[-1][1] + 1: runs[-1][1] = i
        else: runs.append([i, i])
    return '%d starts, %d reports and Hardware test.txt, parameter RAM and the disk at ID 4 unchanged; Save wrote the blocks %s; blocks of the card changed below the AmigaOS partition: %s' % (
        p.n, len(names), p.save_blocks, ', '.join('%d-%d' % tuple(r) for r in runs))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--card', required=True)
    ap.add_argument('--work', required=True)
    ap.add_argument('--only', choices=('clean', 'faults', 'person'))
    ap.add_argument('--set', action='append', default=[])
    args = ap.parse_args()
    ok = True
    for name in ('clean', 'faults', 'person'):
        if args.only and name != args.only: continue
        t = time.time()
        try: print('PASS  %s: %s (%d s)' % (name, person(args) if name == 'person' else run(args, name, name == 'faults'), time.time() - t), flush=True)
        except Fail as e: ok = False; print('FAIL  %s: %s' % (name, e), flush=True)
    sys.exit(0 if ok else 1)


if __name__ == '__main__':
    main()
