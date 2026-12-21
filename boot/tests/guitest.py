#!/usr/bin/env python3
"""guitest.py: drives the window of the image tools (../aosmac/aosmac68k.py) without a person, for test gui (run.py t_gui).

usage: <amitools venv>/bin/python -I tests/guitest.py D JOB.json

It puts paths into the window's fields and answers in the place of its dialogs, uses its gadgets, and reads what it shows. JOB: kickstart (the
one aosmac.py takes), cd_kickstart, wb31 (a volume without Picasso96), adfs, p96, mac_rom, qemu, second (a volume, as OS 3.9), kicks (files
and folders for DEVS:Kickstarts), unknown (a Kickstart that kickstarts.py does not know), crypted and key (an encrypted one with its rom.key).
sizes: (the hard drive, the Workbench partition, Work) in MB. The images go to D/drive, D/cd; the settings to D/window.json. The last line of the output is JSON: what t_gui checks further.
Exit 1 with a line "Not ..." at the first failure."""
import json, os, subprocess, sys, time

HERE = os.path.dirname(os.path.abspath(__file__))
BOOT = os.path.dirname(HERE)
D, JOB = sys.argv[1], json.load(open(sys.argv[2]))
os.environ['AOSMAC_SETTINGS'] = os.path.join(D, 'window.json')
sys.path[:0] = [os.path.join(os.path.dirname(BOOT), 'aosmac'), HERE]
import aosmac68k as G
import pins as PIN
import tkinter as tk

X = G.TEXT
AOSMAC, MKCD = os.path.join(G.HERE, 'aosmac.py'), os.path.join(BOOT, 'mkcd.py')


def check(ok, text):
    if not ok: sys.exit(text)


class Answers:
    """in the place of the dialogs: the next answer, and what was asked"""
    def __init__(self): self.next, self.asked = None, []
    def take(self, *what):
        self.asked.append(what)
        return self.next
    def file(self, title, folder): return self.take(title)
    def files(self, title, folder): return self.take(title)
    def folder(self, title, folder): return self.take(title)
    def confirm(self, root, title, text, gadget): return self.take(title, text, gadget)


class Hand:
    """one window with its answers"""

    def __init__(self):
        self.root, self.ask = tk.Tk(), Answers()
        self.w = G.Window(self.root, self.ask)
        self.settle()

    def until(self, cond, s, what):
        end = time.time() + s
        while not cond():
            check(time.time() < end, 'Not reached in %d s: %s' % (s, what))
            self.root.update()
            time.sleep(0.01)

    def settle(self):
        w = self.w
        self.root.update()
        self.until(lambda: all(s.state != 'reading' for s in [*w.slots.values(), w.kicks]) and not w.sizes.busy and w.summary.cget('text') not in
                   (X['measuring'], X['reading']), 120, 'the files read')

    def page(self, k):
        self.gadget(self.w.root, X[k]).invoke()
        self.settle()

    def gadget(self, top, text):
        """the gadget with that text"""
        todo = [top]
        while todo:
            x = todo.pop()
            if x.winfo_class() in ('TButton', 'TRadiobutton', 'TCheckbutton') and x.cget('text') == text: return x
            todo += x.winfo_children()
        sys.exit('Not in the window: %s' % text)

    def choose(self, key, path, way='file'):
        """a path by the field's gadget and the dialog"""
        self.ask.next = path
        self.w.choose(key, way)
        self.settle()

    def put(self, key, path):
        self.w.slots[key].var.set(path)
        self.settle()

    def target(self, kind, folder, name=None):
        os.makedirs(folder, exist_ok=True)
        self.ask.next = folder
        self.w.choose_target(kind)
        if name: self.w.name[kind].set(name)
        self.settle()

    def can_build(self): return str(self.w.build_gadget.cget('state')) == 'normal'

    def build(self, answer=None):
        """Build pressed, waited for; what the window says at its end"""
        w = self.w
        check(self.can_build(), 'Not to be built: %s' % w.summary.cget('text'))
        self.ask.next = answer
        w.build_gadget.invoke()
        self.until(lambda: not w.child, 900, 'the end of the build')
        self.settle()
        return w.result.cget('text')


def tool(*cmd):
    r = subprocess.run([sys.executable, '-I'] + list(cmd), stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    return r.returncode, r.stdout.strip().split('\n')[-1]


def refusals(h):
    """a wrong file in every field: Build (for the Mac ROM and qemu: Start in QEMU) is not to be used, and where the tool's command line refuses the same file, in the same words"""
    w, j, n = h.w, JOB, 0
    empty = os.path.join(D, 'nothing')
    os.makedirs(empty, exist_ok=True)
    for key, bad in (('cd.kickstart', j['unknown']), ('cd.base', empty), ('cd.base', j['cd_kickstart']), ('cd.p96', empty), ('hd.p96', j['kickstart']), ('archives', empty),
                     ('os39retail', j['kickstart']), ('advsp', empty + '/none.hdf'), ('os39', j['mac_rom']), ('hd.kickstart', j['mac_rom']), ('hd.base', j['kickstart']),
                     ('macrom', j['kickstart']), ('qemu', '/bin/ls')):
        was = w.slots[key].value()
        h.put(key, bad)
        s = w.slots[key]
        check(s.state == 'bad' and s.text.startswith('Not '), 'Not refused: %s as %s (%s)' % (bad, key, s.text))
        page = next(k for k in G.PAGES if any(key in keys for _, keys in G.PAGES[k][0]))
        h.page(page)
        if key in G.EMULATOR: check(h.can_build() and str(w.start_gadget.cget('state')) == 'disabled', 'Not held back: Start in QEMU alone, with a wrong %s' % key)
        else: check(not h.can_build() and s.title in w.summary.cget('text'), 'Not held back: Build with a wrong %s (%s)' % (key, w.summary.cget('text')))
        h.put(key, was)
        n += 1
    out = os.path.join(D, 'refused')
    os.makedirs(out, exist_ok=True)
    for key, bad, cmd in (('hd.kickstart', j['cd_kickstart'], [AOSMAC, 'build', '--to', out, '--hdf', j['wb31'], '--kickstart']),
                          ('hd.base', j['kickstart'], [AOSMAC, 'build', '--to', out, '--hdf']),
                          ('macrom', j['kickstart'], [AOSMAC, 'build', '--to', out, '--hdf', j['wb31'], '--mac-rom']),
                          ('hd.p96', empty, [AOSMAC, 'build', '--to', out, '--hdf', j['wb31'], '--p96']),
                          ('cd.kickstart', j['unknown'], [MKCD, '--out', out, '--adfs', j['adfs'], '--systems', 'wb31', '--ks']),
                          ('os39retail', j['kickstart'], [MKCD, '--out', out, '--adfs', j['adfs'], '--systems', 'os39retail', '--os39retail']),
                          ('cd.base', empty, [MKCD, '--out', out, '--systems', 'wb31', '--adfs'])):
        was = w.slots[key].value()
        h.put(key, bad)
        rc, said = tool(*cmd, bad)
        check(rc == 1 and said == w.slots[key].text, "Not the tool's words for %s: window %r, tool (exit %d) %r" % (key, w.slots[key].text, rc, said))
        h.put(key, was)
    check(not os.listdir(out), 'Not refused before a file was written: %s' % os.listdir(out))
    return n


def other_model(h):
    """a second entry in aosmac.py's MODELS, with another ROM and machine: the Mac ROM and qemu are read again for it, and --mac names it"""
    w, m = h.w, G.A.MODELS
    first, m['test'] = w.model, dict(m[w.model], name='Test', machine='q999', rom_checksum=1)
    w.choose_model('test'); h.settle()
    check(w.slots['macrom'].state == w.slots['qemu'].state == 'bad' and 'Test' in w.slots['macrom'].text and 'q999' in w.slots['qemu'].text, 'Not by the model: the Mac ROM and qemu accepted')
    h.page('drive')
    c = w.command('x')
    check(c[c.index('--mac') + 1] == 'test', 'Not by the model: --mac')
    w.choose_model(first); h.settle()
    del m['test']
    check(w.slots['macrom'].state == w.slots['qemu'].state == 'ok', 'Not taken again: the Mac ROM and qemu')


def sizes(h, want):
    """the proposal, the limits and Fit Sizes of the hard drive; then the sizes want"""
    w = h.w
    z = w.sizes
    h.page('drive')
    get = lambda: [int(v.get()) for v in z.mb]

    def put(drive, *mb):
        z.drive.set(str(drive))
        for v, n in reversed(list(zip(z.mb, mb))): v.set(str(n))        # the Workbench one last: Fit Sizes keeps it longest
        h.settle()
    wb = z.parts[0]
    check(get() == [2 * wb.files // 10 * 10 + 100 + (10 if 2 * wb.files % 10 else 0), 512 - z.first - get()[0]], 'Not proposed: twice the files plus 100 MB, Work on the rest (%s)' % get())
    z.drive.set('300'); h.settle()
    check(sum(get()) == 300 - z.first and h.can_build(), 'Not proposed anew: the sizes for another hard drive (%s)' % get())
    z.drive.set('9000'); h.settle()
    check(sum(get()) + z.first == 4095, 'Not below 4 GB: the partitions of a hard drive of 9000 MB (%s)' % get())
    put(256, 200, 100)
    check(not h.can_build() and 'MB too much' in w.summary.cget('text') and get() == [200, 100], 'Not told: sizes that are too much (%s)' % w.summary.cget('text'))
    z.fit_gadget.invoke(); h.settle()
    check(get() == [200, 256 - z.first - 200] and h.can_build(), 'Not taken from Work: what is too much, by Fit Sizes (%s)' % get())
    put(256, 1, 50)
    check(not h.can_build() and 'at least %d MB' % wb.least in w.summary.cget('text'), 'Not told: a size too small (%s)' % w.summary.cget('text'))
    z.fit_gadget.invoke(); h.settle()
    check(get() == [wb.least, 50] and h.can_build(), 'Not grown to the smallest size, by Fit Sizes (%s)' % get())
    put(20, 50, 50)
    check(not h.can_build(), 'Not told: a hard drive below 32 MB')
    put('x', 50, 50)
    check(not h.can_build(), 'Not told: a size that is no number')
    put(*want)
    check(h.can_build() and get() == list(want[1:]), 'Not taken: the sizes %s (%s)' % (want, w.summary.cget('text')))


def kick_list(h):
    """the list of Kickstarts: known ones by version and machine with their names, an unknown one only when wanted, an encrypted one with its key"""
    w, j = h.w, JOB
    rows = lambda: {i.path: i for i in w.kicks.items}
    h.ask.next = (j['unknown'], j['crypted'])
    w.kick_files(); h.settle()
    r = rows()
    check('not known' in r[j['unknown']].text and not r[j['unknown']].name, 'Not told: an unknown Kickstart (%s)' % r[j['unknown']].text)
    check('rom.key' in r[j['crypted']].text and not r[j['crypted']].name, 'Not told: a Kickstart without its rom.key (%s)' % r[j['crypted']].text)
    w.kicks.unknown.set(True); h.settle()
    check(rows()[j['unknown']].name, 'Not taken: an unknown Kickstart that is wanted')
    w.kicks.unknown.set(False)
    h.ask.next = (j['key'],)
    w.kick_files(); h.settle()
    check(rows()[j['crypted']].name and any(i.name == 'rom.key' for i in w.kicks.items), 'Not taken: an encrypted Kickstart with its rom.key (%s)' % rows()[j['crypted']].text)
    h.ask.next = (j['p96'] + '/none.rom',)
    w.kick_files(); h.settle()
    check(w.kicks.state == 'bad' and not h.can_build(), 'Not refused: a Kickstart file that is not there')
    w.kick_remove(list(w.kicks.paths)); h.settle()
    check(not w.kicks.paths and w.kicks.state == 'empty', 'Not removed: the Kickstart files')
    files = [p for p in j['kicks'] if os.path.isfile(p)]
    h.ask.next = files
    w.kick_files()
    for p in j['kicks']:
        if os.path.isdir(p): h.ask.next = p; w.kick_folder()
    h.settle()
    check(w.kicks.state == 'ok', 'Not taken: the Kickstart files (%s)' % w.kicks.text)
    return {i.name: PIN.sha256(i.path) for i in w.kicks.items if i.name}


def ended(h, kind, folder, line):
    """a build ended by Stop after the output line that begins with line: the folder is as it was, no process and no file of it left"""
    w = h.w
    was = {n: (os.path.getsize(os.path.join(folder, n)), os.stat(os.path.join(folder, n)).st_mtime_ns) for n in os.listdir(folder)}
    h.ask.next = True
    w.build_gadget.invoke()
    p = w.child
    check(p, 'Not started: the build to be ended (%s)' % w.summary.cget('text'))
    h.until(lambda: any(l.startswith(line) for l in w.said) or not w.child, 300, 'the line "%s"' % line)
    check(w.child, 'Not running any more at "%s": the build to be ended' % line)
    check(w.build_gadget.cget('text') == X['stop'], 'Not shown: Stop during a build')
    w.build_gadget.invoke()
    h.until(lambda: not w.child, G.STOP_S + 10, 'the end after Stop')
    h.settle()
    try: os.killpg(p.pid, 0); left = True
    except OSError: left = False
    check(not left, 'Not ended: a process of the build (%s)' % kind)
    now = {n: (os.path.getsize(os.path.join(folder, n)), os.stat(os.path.join(folder, n)).st_mtime_ns) for n in os.listdir(folder)}
    check(now == was, 'Not as before the build that was ended: %s (%s, was %s)' % (folder, sorted(now), sorted(was)))
    check(w.result.cget('text').startswith('Not written: ') and 'build ended' in w.result.cget('text'), 'Not said: that the build was ended (%s)' % w.result.cget('text'))


def main():
    j, res = JOB, {}
    check(set(G.CD.KS_TAKEN) == set(PIN.KS_ROMS), 'Not the ROMs of tests/pins.py KS_ROMS: mkcd.py KS_TAKEN')
    h = Hand()
    w = h.w
    check([X[k] for k in G.PAGES] == ['Preinstalled Hard Drive', 'Installer CD'], 'Not the two kinds of image')
    check(list(w.models.cget('values')) == [m['name'] for m in G.A.MODELS.values()] and w.models.get() == G.A.MODELS[w.model]['name'], 'Not the models of aosmac.py: %s' % (w.models.cget('values'),))
    h.page('drive')
    check(not h.can_build() and w.summary.cget('text').startswith('Not given: '), 'Not said: what is missing (%s)' % w.summary.cget('text'))
    h.choose('cd.kickstart', j['cd_kickstart']); h.choose('cd.base', j['adfs'], 'folder'); h.choose('cd.p96', j['p96'], 'folder'); h.choose('hd.p96', j['p96'], 'folder')
    h.choose('hd.kickstart', j['kickstart']); h.choose('hd.base', j['wb31']); h.choose('macrom', j['mac_rom']); h.choose('qemu', j['qemu'])
    h.choose('os39retail', j['second'])
    folder = {k: os.path.join(D, k) for k in G.PAGES}
    for k in folder: h.target(k, folder[k])
    for s in [*w.slots.values()]: check(s.state in ('ok', 'empty'), 'Not taken: %s (%s)' % (s.title, s.text))
    res['refused'] = refusals(h)
    other_model(h)
    res['kicks'] = kick_list(h)
    sizes(h, j['sizes'])
    # the two kinds
    res['size'] = {}
    for kind in ('drive', 'cd'):
        h.page(kind)
        for i in (2, {'drive': 0, 'cd': 3}[kind]):
            w.scsi_id[kind].set(i); h.settle()
            check(w.name[kind].get().startswith(('HD%d0_512.hda' if kind == 'drive' else 'CD%d ') % i), 'Not named for SCSI ID %d: %s' % (i, w.name[kind].get()))
        out, mb = w.plan[:2]
        check(out in w.summary.cget('text') and '%d MB' % mb in w.summary.cget('text'), 'Not shown: the file and its size (%s)' % w.summary.cget('text'))
        said = h.build()
        check(said.startswith('Written: %s (' % out) and os.path.isfile(out), 'Not built: %s (%s)' % (kind, said))
        real = -(-os.path.getsize(out) >> 20)
        check(real == mb if kind == 'drive' else abs(real - mb) <= 3, 'Not the size shown before the build: %s, %d MB, shown %d' % (kind, real, mb))
        res[kind], res['size'][kind] = out, [mb, real]
    check('SCSI ID 3' in said and 'burned' in said, 'Not said: what is done with the CD (%s)' % said)
    # an existing file: kept without the answer, and kept when the build is ended
    h.page('drive')
    was = PIN.sha256(res['drive'])
    h.ask.next, n = False, len(h.ask.asked)
    w.build_gadget.invoke()
    check(not w.child and len(h.ask.asked) == n + 1 and res['drive'] in h.ask.asked[-1][1] and h.ask.asked[-1][2] == X['replace'], 'Not asked: before a file is replaced')
    check(PIN.sha256(res['drive']) == was, 'Not kept: the file, with Cancel')
    ended(h, 'drive', folder['drive'], 'Volume')
    h.page('cd')
    ended(h, 'cd', folder['cd'], 'Workbench 3.1: copied')
    # the formats
    h.page('drive')
    res['formats'] = {}
    for e in ('.img', '.img.gz', '.img.zip', '.img.xz'):
        w.ending.set(e); h.settle()
        said = h.build()
        check(said.startswith('Written: '), 'Not built: %s (%s)' % (e, said))
        check(('unpacked' in said) == (e != '.img'), 'Not said: that a compressed image is unpacked first (%s)' % said)
        res['formats'][e] = w.plan[0]
    # qemu, by the window's gadget; a script that is there with another content is replaced after a question only
    w.ending.set('.hda'); h.settle()
    script = G.A.script_name(res['drive'])
    with open(script, 'w') as f: f.write('other')
    h.ask.next = False
    w.start_gadget.invoke()
    check(not w.emulator and open(script).read() == 'other' and script in h.ask.asked[-1][1], 'Not asked: before the script is replaced')
    h.ask.next = True
    w.start_gadget.invoke()
    check(w.emulator, 'Not started: qemu (%s)' % w.result.cget('text'))
    q, end = w.emulator, time.time() + 5
    h.until(lambda: time.time() > end, 10, '5 s of qemu')
    check(q.poll() is None, 'Not running after 5 s: qemu (%s)' % w.result.cget('text'))
    q.terminate()
    h.until(lambda: not w.emulator, 20, 'the end of qemu')
    res['script'] = script
    # the paths, in a second window
    w.close()
    h = Hand()
    got = {k: s.value() for k, s in h.w.slots.items()}
    want = dict(got, **{'cd.kickstart': j['cd_kickstart'], 'cd.base': j['adfs'], 'cd.p96': j['p96'], 'hd.p96': j['p96'], 'hd.kickstart': j['kickstart'], 'hd.base': j['wb31'], 'macrom': j['mac_rom'],
                        'qemu': j['qemu'], 'os39retail': j['second']})
    check(got == want and h.w.kicks.paths == [p for p in j['kicks'] if os.path.isfile(p)] + [p for p in j['kicks'] if os.path.isdir(p)] and h.w.page.get() == 'drive'
          and [h.w.sizes.drive.get()] + [v.get() for v in h.w.sizes.mb] == [str(n) for n in j['sizes']] and h.w.to['cd'].get() == folder['cd'], 'Not remembered: the paths (%s)' % got)
    h.w.close()
    print(json.dumps(res))


main()
