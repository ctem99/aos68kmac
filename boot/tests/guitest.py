#!/usr/bin/env python3
"""guitest.py: drives the window of the image tools (../aosmac/aos68kmac.py) without a person, for test gui (run.py t_gui).

usage: <amitools venv>/bin/python -I tests/guitest.py D JOB.json

It puts paths into the window's fields and answers in the place of its dialogs, uses its gadgets, and reads what it shows. JOB: kickstart, images (two volume
images with their names on the CD, '' for none; the first without Picasso96), empty (a volume without a file), p96, mac_rom, qemu, kicks (files and folders for
DEVS:Kickstarts), unknown (a Kickstart that WHDLoad has no name for and no image starts from), crypted and key (an encrypted one with its rom.key), drive (the MB of the hard drive),
sizes (of its partitions: the two volumes, Work and Mac), media (two floppy images, a CD image by its .cue, a second CD image). The images go to D/drive, D/cd; the settings to D/window.json. Hard drives: images that drivetest.py makes in the folder drives of JOB (in /private/tmp) and attaches, checked by it
before each trial; the window is offered no other (AOSMAC_DRIVES_ONLY). The last line of the output is JSON: what t_gui checks further.
Exit 1 with a line "Not ..." at the first failure."""
import json, os, subprocess, sys, time

HERE = os.path.dirname(os.path.abspath(__file__))
BOOT = os.path.dirname(HERE)
D, JOB = sys.argv[1], json.load(open(sys.argv[2]))
sys.argv[1:] = [JOB['drives']]                     # drivetest.py's folder, DT.D
os.environ['AOSMAC_SETTINGS'] = os.path.join(D, 'window.json')
sys.path[:0] = [os.path.join(os.path.dirname(BOOT), 'aosmac'), HERE]
import aos68kmac as G
import drivetest as DT                             # sets AOSMAC_DRIVES_ONLY to its folder
import pins as PIN
import romedit as R
import romedittest as RT
import tkinter as tk

X = G.TEXT
MKDISK, MKCD = os.path.join(BOOT, 'mkdisk.py'), os.path.join(BOOT, 'mkcd.py')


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
    def save(self, title, folder, name): return self.take(title, name)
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
        self.until(lambda: all(s.state != 'reading' for s in [*w.slots.values(), w.volumes, w.kicks, w.disks]) and not w.sizes.busy and not w.drives.busy
                   and not (w.copy.slot.state == 'reading' or w.copy.to_drives.busy or w.copy.from_drives.busy)
                   and not any(k and (k.busy or getattr(k, 'timer', None)) for k in (w.export, w.editor)) and w.summary.cget('text') not in (X['measuring'], X['reading']), 600, 'the files read')

    def tab(self, k):
        self.w.select(k)
        self.settle()

    def marked(self):
        """the tabs with something missing or wrong"""
        w = self.w
        return [k for k in w.shown() if w.tabs.tab(w.frames[k], 'text') == X['marked'] % X['tab.' + k]]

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

    def list(self):
        """the list of the volume images"""
        return self.w.volume_list

    def add(self, *paths):
        """volume images by the gadget Files... of their list"""
        self.ask.next = paths
        self.list().gadget['files'].invoke()
        self.settle()

    def pick(self, *paths):
        t = self.list().table
        t.selection_set(paths); t.event_generate('<<TreeviewSelect>>')
        self.settle()

    def remove(self, *paths):
        self.pick(*paths)
        self.list().gadget['remove'].invoke()
        self.settle()

    def notes(self): return next(x for x in self.list().winfo_children() if x.winfo_class() == 'TLabel').cget('text')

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


def entry(h, i, kind, path=None):
    """the contents of partition i: kind, an entry's key in TEXT or a volume image of the list; path: the volume image chosen in the dialog"""
    h.ask.next = path
    c, attached = h.w.sizes.rows[i]['contents'], h.w.volumes.paths()
    c.current((attached + list(G.KINDS.values())).index(kind)); c.event_generate('<<ComboboxSelected>>'); h.settle()


def tabs(h):
    """the tabs of each kind of image, the marks, a click on the message, the keys; what was entered stays, and at the window's smallest size nothing is cut off"""
    w = h.w
    r, all_of = w.root, list(G.TABS)
    names = lambda: [w.tabs.tab(f, 'text') for f in w.frames.values() if w.tabs.tab(f, 'state') != 'hidden']
    h.page('drive')
    check([n.split(' !')[0] for n in names()] == ['Volumes', 'Floppies and CD', 'Partitions', 'Compatibility', 'Kickstarts', 'Destination', 'QEMU', 'Copy'], 'Not the tabs of a hard drive: %s' % names())
    h.page('cd')
    check(w.shown() == [k for k in all_of if k not in ('partitions', 'media')] and len(names()) == 6, 'Not the tabs of an installer CD: %s' % names())
    check(h.marked() == ['volumes'] + ['compat'] * any(w.slots[k].state == 'empty' for k in ('p96', 'archives')) + ['target'], 'Not marked: the tabs with something missing (%s)' % h.marked())
    # the message leads to its field
    for kind, start, tab, is_it in (('drive', 'copy', 'target', lambda x: x.winfo_class() == 'TEntry' and str(x.cget('textvariable')) == str(w.to['drive'])), ('cd', 'target', 'volumes', lambda x: x is w.volume_list.table)):
        h.page(kind); h.tab(start)
        w.summary.event_generate('<Button-1>'); h.settle()
        at = r.focus_lastfor()
        check(w.tab.get() == tab and is_it(at), 'Not at its field: a click on "%s" (%s, %s)' % (w.summary.cget('text'), w.tab.get(), at))
    # the keys, by the tabs shown; a tab that goes with the kind of image
    aqua = r.tk.call('tk', 'windowingsystem') == 'aqua'
    for kind in G.PAGES:
        h.page(kind)
        for i, k in enumerate(w.shown(), 1):
            check(r.bind('<%s-Key-%d>' % ('Command' if aqua else 'Alt', i)), 'Not bound: the key %d' % i)
            w.turn_to(i); h.settle()
            check(w.tab.get() == k and w.tabs.select() == str(w.frames[k]), 'Not by its key: the tab %s' % k)
    h.page('drive'); h.tab('partitions'); h.page('cd')
    check(w.tab.get() == 'volumes', 'Not at a tab of the installer CD: %s' % w.tab.get())
    # what was entered
    name = w.name['cd'].get()
    w.disk_mb.set('77'); w.name['cd'].set('Kept.iso'); w.sizes.drive.set('300'); h.settle()
    for kind in ('drive', 'cd', 'drive', 'cd'):
        h.page(kind)
        for k in w.shown(): h.tab(k)
    check((w.disk_mb.get(), w.name['cd'].get(), w.sizes.drive.get()) == ('77', 'Kept.iso', '300'), 'Not kept: what was entered, with other tabs and kinds')
    w.disk_mb.set('512'); w.sizes.drive.set('512'); w.name['cd'].set(name); h.settle()
    fits(h)
    h.page('drive')


def fits(h):
    """at the smallest size of the window each tab has the room that it asks for"""
    w, r, was = h.w, h.w.root, h.w.page.get()
    for kind in G.PAGES:
        h.page(kind)
        w.least(); r.geometry('%dx%d' % r.minsize()); h.settle()
        check(r.winfo_reqheight() <= r.winfo_height() and r.winfo_reqwidth() <= r.winfo_width(), 'Not all in view: the window asks for %d x %d, its smallest size is %d x %d' % (
            r.winfo_reqwidth(), r.winfo_reqheight(), r.winfo_width(), r.winfo_height()))
        for k in w.shown():
            h.tab(k)
            f = w.frames[k]
            check(f.winfo_reqheight() <= f.winfo_height() and f.winfo_reqwidth() <= f.winfo_width(), 'Not all in view: the tab %s asks for %d x %d and has %d x %d' % (
                k, f.winfo_reqwidth(), f.winfo_reqheight(), f.winfo_width(), f.winfo_height()))
            for l, _ in w.wraps:                   # a text that goes on over lines stays inside its frame, however long
                if not str(l).startswith(str(f) + '.') or not l.winfo_ismapped(): continue
                text = l.cget('text')
                l.configure(text='i ' * 400); r.update_idletasks()
                over = l.winfo_rootx() + l.winfo_reqwidth() - l.master.winfo_rootx() - l.master.winfo_width()
                l.configure(text=text); r.update_idletasks()
                check(over <= 0, 'Not all in view: a long text in the tab %s, %d points (%s)' % (k, over, text))
    r.geometry('')
    h.page(was)


def refusals(h):
    """a wrong file in every field: Build (for the Mac ROM and qemu: Start in QEMU) is not to be used on each page that has it, and where the tool's command line refuses the same file, in the same words"""
    w, j, n = h.w, JOB, 0
    empty = os.path.join(D, 'nothing')
    os.makedirs(empty, exist_ok=True)
    for key, bad in (('kickstart', j['unknown']), ('p96', empty), ('archives', empty), ('macrom', j['kickstart']), ('qemu', '/bin/ls')):
        was = w.slots[key].value()
        h.put(key, bad)
        s = w.slots[key]
        check(s.state == 'bad' and s.text.startswith('Not '), 'Not refused: %s as %s (%s)' % (bad, key, s.text))
        for page in G.PAGES:
            h.page(page)
            check(h.marked() == [next(t for t, (_, keys) in G.TABS.items() if key in keys)], 'Not marked: the tab with a wrong %s alone (%s)' % (key, h.marked()))
            if key in G.EMULATOR: check(h.can_build() and str(w.start_gadget.cget('state')) == 'disabled', 'Not held back: Start in QEMU alone, with a wrong %s (%s)' % (key, w.summary.cget('text')))
            else: check(not h.can_build() and w.title(key) in w.summary.cget('text'), 'Not held back: Build with a wrong %s (%s)' % (key, w.summary.cget('text')))
        h.put(key, was)
        n += 1
    out = os.path.join(D, 'refused')
    os.makedirs(out, exist_ok=True)
    first = j['images'][0][0]
    disk, cd = [MKDISK, '--to', out, '--volume', first], [MKCD, '--out', out, '--hdf', first]
    h.page('cd')
    for bad in (j['kickstart'], j['mac_rom'], empty + '/none.hdf'):           # in the list, beside one that is taken
        h.add(bad)
        check(w.volumes.state == 'bad' and w.volumes.wrong.get(bad, '').startswith('Not ') and len(w.volumes.systems) == 1, 'Not refused: %s as a volume image (%s)' % (bad, w.volumes.text))
        check(not h.can_build() and X['volumes'] in w.summary.cget('text'), 'Not held back: Build with a wrong volume image (%s)' % w.summary.cget('text'))
        rc, said = tool(*cd, '--hdf', bad)
        check(rc == 1 and said == w.volumes.text, "Not the tool's words for %s: window %r, tool (exit %d) %r" % (bad, w.volumes.text, rc, said))
        check(h.marked() == ['volumes'], 'Not marked: the tab with a wrong volume image alone (%s)' % h.marked())
        h.page('drive')
        check(not h.can_build() and [x.path for x in w.sizes.plan.parts] == [first, ''], 'Not held back: a hard drive with a wrong volume image in the list (%s)' % [x.path for x in w.sizes.plan.parts])
        h.page('cd')
        h.remove(bad)
        n += 1
    for key, bad, cmd in (('kickstart', j['unknown'], disk + ['--ks']), ('p96', empty, disk + ['--p96']), ('p96', j['cut'], disk + ['--p96']), ('archives', empty, disk + ['--archives']), ('kickstart', j['unknown'], cd + ['--ks'])):
        was = w.slots[key].value()
        h.put(key, bad)
        rc, said = tool(*cmd, bad)
        check(rc == 1 and said == w.slots[key].text, "Not the tool's words for %s: window %r, tool (exit %d) %r" % (key, w.slots[key].text, rc, said))
        h.put(key, was)
    # a volume image of a partition
    h.page('drive')
    z, p = w.sizes, w.sizes.plan
    for bad in (j['kickstart'], j['p96'] if os.path.isfile(j['p96']) else j['mac_rom']):
        entry(h, 1, 'volume', bad)
        rc, said = tool(MKDISK, '--to', out, '--volume', bad)
        check(rc == 1 and z.refused.get(bad) == said and said in z.about.cget('text'), "Not the tool's words for a volume image: window %r, tool (exit %d) %r" % (z.about.cget('text'), rc, said))
        check(not h.can_build() and X['unread'] in z.rows[1]['state'].cget('text') and X['volumes'] in w.summary.cget('text'), 'Not held back: Build with a wrong volume image (%s)' % w.summary.cget('text'))
        h.remove(bad)
        check([x.path for x in p.parts] == [first], 'Not gone with its volume image: a partition (%s)' % [x.path for x in p.parts])
        z.touched = False; z.read(); h.settle()
        n += 1
    check(h.can_build(), 'Not to be built: with the wrong volume images away again (%s)' % w.summary.cget('text'))
    check(not os.listdir(out), 'Not refused before a file was written: %s' % os.listdir(out))
    return n


def image_list(h):
    """the list of the volume images: what is read from each, names, the order; one without a system is taken, with a line that says what it lacks, and the installer's own is made
    from the first that has what it needs"""
    w, v, j = h.w, h.w.volumes, JOB
    (one, name), (two, _) = j['images']
    row = lambda p: h.list().table.item(p, 'values')
    h.page('cd')
    check(v.state == 'ok' and str(G.volumes.look(one)) == row(one)[1] and row(one)[0] == G.volumes.look(one).name, 'Not shown: what is on the volume image (%s)' % (row(one),))
    # the one without a system alone, then before the other
    h.remove(one); h.add(j['empty'])
    rc, said = tool(MKCD, '--out', D, '--hdf', j['empty'])
    check(v.state == 'ok' and 'S/Startup-Sequence' in h.notes() and not h.can_build() and w.summary.cget('text') == said and said.startswith('Not found: a Workbench for the installer') and rc == 1,
          'Not said: that no volume image has a Workbench for the installer (%s, %s)' % (w.summary.cget('text'), h.notes()))
    h.add(one)
    check(h.can_build() and X['plan.own'].strip() % G.volumes.look(one).name in w.summary.cget('text'), 'Not from the first that has what it needs: the installer (%s)' % w.summary.cget('text'))
    h.remove(j['empty']); h.add(two)
    check(len({s.title for s in v.systems}) == len({s.volume for s in v.systems}) == 2, 'Not told apart: two volumes (%s)' % [(s.title, s.volume) for s in v.systems])
    h.pick(two); h.list().gadget['up'].invoke(); h.settle()
    check(v.paths() == [two, one] and str(h.list().gadget['up'].cget('state')) == 'disabled', 'Not moved: a volume image by Up')
    h.list().gadget['down'].invoke(); h.settle()
    check(v.paths() == [one, two], 'Not moved: a volume image by Down')
    h.pick(one); h.list().name.set(name); h.settle()
    check([s.title for s in v.systems][0] == name and row(one)[0] == name and v.images == j['images'], 'Not named: a volume image (%s)' % v.images)
    ks = w.slots['kickstart'].value()
    h.page('drive')
    h.put('kickstart', '')
    check(h.can_build() and w.kickstart_version() != G.kickstarts.version(open(ks, 'rb').read(16)), 'Not without a Kickstart: a hard drive with the AROS ROM (%s)' % w.summary.cget('text'))
    h.put('kickstart', ks)


def other_model(h):
    """a second entry in aosmac.py's MODELS, with another ROM and machine: the Mac ROM and qemu are read again for it"""
    w, m = h.w, G.A.MODELS
    first, m['test'] = w.model, dict(m[w.model], name='Test', machine='q999', rom_checksum=1)
    w.choose_model('test'); h.settle()
    check(w.slots['macrom'].state == w.slots['qemu'].state == 'bad' and 'Test' in w.slots['macrom'].text and 'q999' in w.slots['qemu'].text, 'Not by the model: the Mac ROM and qemu accepted')
    w.choose_model(first); h.settle()
    del m['test']
    check(w.slots['macrom'].state == w.slots['qemu'].state == 'ok', 'Not taken again: the Mac ROM and qemu')


def no_volume(h, folder, res):
    """a hard drive without a volume image: Work alone is proposed, and it is built with that partition, with one that is not formatted, and with none"""
    w, z, p = h.w, h.w.sizes, h.w.sizes.plan
    check([x.contents for x in p.parts] == ['Work'] and h.can_build(), 'Not to be built: a hard drive with an empty partition alone (%s)' % w.summary.cget('text'))
    check(G.D.NO_WORKBENCH in z.note.cget('text'), 'Not said: how AmigaOS starts from it (%s)' % z.note.cget('text'))
    check(z.additions.text.cget('text') == X['nowb'] and str(z.additions.gadget['all'].cget('state')) == 'disabled', 'Not held back: the additions without a volume with a startup')
    z.drive.set('64'); h.settle()
    for k, n in (('work', 1), ('unformatted', 1), ('none', 0)):
        if k == 'unformatted': entry(h, 0, 'unformatted')
        if not n: z.select(p.parts[0]); z.gadget['delete'].invoke(); h.settle()
        check(len(p.parts) == n and h.can_build(), 'Not to be built: a hard drive without a volume image: %s (%s)' % (k, w.summary.cget('text')))
        said = h.build()
        out = w.built[1]
        check(said.startswith('Written: ') and 'BlueSCSI' in said and os.path.getsize(out) == 64 << 20, 'Not built: a hard drive without a volume image: %s (%s)' % (k, said))
        res[k] = os.path.join(D, 'bare-%s.hda' % k)
        os.replace(out, res[k]); h.settle()
    z.touched = False
    z.drive.set('512'); z.read(); h.settle()


def floppies_and_cd(h, res):
    """floppy images and a CD image by its .cue in the list, each shown as the tool reads it; a second CD refused in the tool's words; the empty partitions Workbench
    and Work proposed, Floppies at the end of the bar; held back with a compressed image file; the hard drive built, equal to the command line's with the same choice,
    the first floppy image and the CD's data track beside it"""
    w, d, (one, two, cue, other) = h.w, h.w.disks, JOB['media']
    p, z, out = h.w.sizes.plan, h.w.sizes, os.path.join(D, 'media')
    os.makedirs(out, exist_ok=True)
    h.page('drive'); h.tab('media')
    h.ask.next = (one, two, cue)
    w.media_list.gadget['files'].invoke(); h.settle()
    t = w.media_list.table
    check(d.state == 'ok' and [t.item(x, 'values')[0] for x in (one, two, cue)] == [str(G.media.look(x)) for x in (one, two, cue)], 'Not shown: what each floppy and CD image is (%s)' % [t.item(x, 'values') for x in t.get_children()])
    check([(x.contents, x.name) for x in p.parts] == [('Work', 'Workbench'), ('Work', 'Work')] and p.floppies().mb == d.taken.mb > 0, 'Not proposed: Workbench and Work beside Floppies (%s)' % [(x.contents, x.name) for x in p.parts])
    check(h.can_build() and G.D.NO_WORKBENCH in z.note.cget('text'), 'Not to be built: a hard drive with floppy and CD images (%s)' % w.summary.cget('text'))
    h.ask.next = (other,)
    w.media_list.gadget['files'].invoke(); h.settle()
    rc, said = tool(MKDISK, '--to', out, '--media', one, two, cue, other)
    check(d.state == 'bad' and rc == 1 and said == d.text and not h.can_build() and h.marked() == ['media'], "Not refused in the tool's words: a second CD image (window %r, tool %r, %s)" % (d.text, said, h.marked()))
    t.selection_set((other,)); t.event_generate('<<TreeviewSelect>>'); w.media_list.gadget['remove'].invoke(); h.settle()
    w.ending.set('.img.gz'); h.settle()
    check(not h.can_build() and w.summary.cget('text') == X['media.packed'], 'Not held back: floppy and CD images with a compressed image file (%s)' % w.summary.cget('text'))
    w.ending.set('.hda'); h.settle()
    said = h.build()
    image = w.built[1]
    beside = G.media.placed(d.taken, image)
    check(said.startswith('Written: ') and beside.floppy in said and beside.cd in said, 'Not said: the files beside the image (%s)' % said)
    check(PIN.sha256(beside.floppy) == PIN.sha256(one), 'Not the first floppy image: %s' % beside.floppy)
    cmd = [x for x in w.command(os.path.join(out, os.path.basename(image))) if x != '--make-parts']
    rc, said = tool(*cmd)
    check(rc == 0, 'Not built: the command line of the window (%s)' % said)
    r = subprocess.run([sys.executable, '-I', os.path.join(HERE, 'imgcmp.py'), image, os.path.join(out, os.path.basename(image)), '-q'], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    check(r.returncode == 0, "Not equal to the command line's: the hard drive with floppy and CD images (%s)" % r.stdout.strip()[-300:])
    there = G.media.placed(d.taken, os.path.join(out, os.path.basename(image)))
    before = PIN.sha256(there.floppy)
    with open(there.floppy, 'r+b') as f: f.write(b'KEPT')
    kept = PIN.sha256(there.floppy)
    mine, was = os.path.join(out, os.path.basename(image)), PIN.sha256(os.path.join(out, os.path.basename(image)))
    rc, said = tool(*cmd)
    check(rc == 1 and said.endswith('--replace replaces it)') and mine in said and PIN.sha256(mine) == was, 'Not refused: an image that exists (%s)' % said)
    rc, said = tool(*cmd, '--replace')
    check(rc == 1 and '--replace-media' in said and there.floppy in said and PIN.sha256(there.floppy) == kept, 'Not refused: a floppy disk beside the image that exists (%s)' % said)
    raw = os.path.splitext(cue)[0] + '.bin'        # the file that the .cue names is an input too
    has = PIN.sha256(raw)
    rc, said = tool(MKDISK, '--to', raw, '--media', cue, '--replace')
    check(rc == 1 and said.startswith('Not ') and PIN.sha256(raw) == has, 'Not refused: an image in the place of the CD image it is made from (%s)' % said)
    os.rename(there.cd, there.cd + '.aside'); os.mkdir(there.cd)          # one of the three cannot get its name: the other two stay
    rc, said = tool(*cmd, '--replace', '--replace-media')
    check(rc != 0 and (PIN.sha256(there.floppy), PIN.sha256(mine)) == (kept, was) and os.path.isdir(there.cd), 'Not as before a build that failed: the drawer (%s)' % said)
    os.rmdir(there.cd); os.rename(there.cd + '.aside', there.cd)
    check(sorted(os.listdir(out)) == sorted(os.path.basename(x) for x in (mine, there.floppy, there.cd)), 'Not as before a build that failed: %s' % os.listdir(out))
    rc, said = tool(*cmd, '--replace', '--replace-media')
    check(rc == 0 and PIN.sha256(there.floppy) == before, 'Not replaced with --replace-media: the floppy disk beside the image (%s)' % said)
    aside, h.ask.next, n = image + '.aside', None, len(h.ask.asked)
    os.replace(image, aside)
    w.build(); h.settle()
    check(not w.building() and h.ask.asked[n:] == [(X['build'], X['ask.replace'] % beside.floppy, X['replace'])], 'Not asked for: the floppy disk beside the image that exists (%s)' % h.ask.asked[n:])
    os.replace(aside, image)
    check(PIN.sha256(beside.cd) == PIN.sha256(there.cd) and PIN.sha256(beside.floppy) == PIN.sha256(there.floppy), "Not equal to the command line's: the files beside the image")
    res['media'] = dict(image=image, floppy=beside.floppy, cd=beside.cd, args=cmd)
    for f in (beside.floppy, beside.cd, there.floppy, there.cd, os.path.join(out, os.path.basename(image))): os.remove(f)
    os.replace(image, os.path.join(D, 'media.hda')); res['media']['image'] = os.path.join(D, 'media.hda')
    t.selection_set(t.get_children()); t.event_generate('<<TreeviewSelect>>'); w.media_list.gadget['remove'].invoke(); h.settle()
    check(d.state == 'empty' and [x.name for x in p.parts] == ['Work'] and not p.floppies(), 'Not as before: the hard drive without floppy and CD images (%s)' % [x.name for x in p.parts])


def partitions(h):
    """the proposal, the limits, the gadgets and the names of the partitions as the installer has them; then the four of the job, with their additions"""
    w = h.w
    z, p = w.sizes, w.sizes.plan
    h.page('drive')
    h.remove(JOB['images'][1][0])
    get = lambda: [x.mb for x in p.parts]
    said = lambda: w.summary.cget('text')

    def put(i, mb): z.rows[i]['mb'].set(str(mb)); h.settle()

    def drive(mb): z.drive.set(str(mb)); h.settle()

    def ghosted(k): return str(z.gadget[k].cget('state')) == 'disabled'
    wb, own = p.lay()[0], [G.D.Image(x) for x, _ in JOB['images']]
    kinds = lambda: [(x.contents, x.path) for x in p.parts]
    first, second = [('Volume', x) for x, _ in JOB['images']]
    check(kinds() == [first, ('Work', '')] and get() == [wb.default, 512 - p.first - wb.default], 'Not proposed: the volume image, twice its files plus 100 MB, and Work on the rest (%s)' % get())
    check([x.name for x in p.parts] == [own[0].name, 'Work'] and p.starter() is p.parts[0], 'Not named: the partitions proposed')
    drive(300)
    check(sum(get()) == 300 - p.first and h.can_build(), 'Not proposed anew: the sizes for another hard drive (%s)' % get())
    drive(9000)
    check(sum(get()) + p.first == 4095, 'Not below 4 GB: the partitions of a hard drive of 9000 MB (%s)' % get())
    drive(20)
    check(not h.can_build(), 'Not told: a hard drive below 32 MB')
    drive('x')
    check(not h.can_build() and X['nosize'] in said(), 'Not told: a size that is no number (%s)' % said())
    drive(256); put(1, 100); put(0, 200)
    check(not h.can_build() and 'MB too much' in said() and get() == [200, 100], 'Not told: sizes that are too much (%s)' % said())
    z.gadget['fit'].invoke(); h.settle()
    check(get() == [200, 256 - p.first - 200] and h.can_build() and ghosted('fit'), 'Not taken from Work: what is too much, by Fit Sizes (%s)' % get())
    put(1, 50); put(0, 1)
    check(not h.can_build() and 'at least %d MB' % wb.least in said(), 'Not told: a size too small (%s)' % said())
    z.gadget['fit'].invoke(); h.settle()
    check(get() == [wb.least, 50] and h.can_build(), 'Not grown to the smallest size, by Fit Sizes (%s)' % get())
    z.gadget['whole'].invoke(); h.settle()
    check(sum(get()) == 256 - p.first and abs(get()[0] - get()[1]) <= 1 and ghosted('new'), 'Not in equal parts: Use Entire Drive (%s)' % get())
    # names
    for name, why in (('', 'no name'), ('a:b', 'in the name'), ('Work', 'name used twice'), ('x' * 31, 'longer than 30'), ('\u0141', 'unknown to AmigaOS')):
        z.rows[0]['name'].set(name); h.settle()
        check(not h.can_build() and why in said(), 'Not told: the name "%s" (%s)' % (name, said()))
    z.rows[0]['name'].set('First'); h.settle()
    # a further one with each kind of contents
    drive(JOB['drive']); z.gadget['new'].invoke(); h.settle(); z.gadget['new'].invoke(); h.settle()
    check([x.name for x in p.parts] == ['First', 'Work', 'Work_2'] and p.left() == 0 and ghosted('new'), 'Not of all that is unused: New Partition (%s)' % get())
    put(2, 100); z.gadget['new'].invoke(); h.settle()
    values = list(z.rows[0]['contents'].cget('values'))
    check(values == [X['volume.is'] % (JOB['images'][0][1], os.path.basename(first[1]))] + [X[k] for k in ('volume', 'work', 'mac', 'unformatted')], 'Not the contents that can be had: %s' % values)
    entry(h, 1, 'volume', '')
    check(kinds()[1] == ('Work', '') and z.rows[1]['contents'].get() == X['work'], 'Not kept: the contents, with the dialog cancelled')
    entry(h, 1, 'volume', second[1]); entry(h, 3, 'mac')
    check(h.w.volumes.images == JOB['images'], 'Not in the list: the volume image of a partition (%s)' % h.w.volumes.images)
    entry(h, 2, second[1]); check(kinds()[1] == kinds()[2] == second, 'Not set: a volume image of the list (%s)' % kinds()); entry(h, 2, 'work'); z.rows[2]['name'].set('Work_2'); h.settle()
    check(kinds() == [first, second, ('Work', ''), ('Mac', '')] and [x.name for x in p.parts] == ['First', own[1].name, 'Work_2', 'Mac'], 'Not the contents set: %s' % [(x.contents, x.name) for x in p.parts])
    z.select(p.parts[1])
    check(own[1].text in z.about.cget('text'), 'Not shown: what the volume image holds (%s)' % z.about.cget('text'))
    z.select(p.parts[2]); z.gadget['delete'].invoke(); h.settle()
    check([x.name for x in p.parts] == ['First', own[1].name, 'Mac'], 'Not deleted: the partition selected (%s)' % [x.name for x in p.parts])
    z.rows[2]['name'].set('x' * 28); h.settle()
    check(not h.can_build() and 'longer than 27' in said(), 'Not told: a name too long for a Mac volume (%s)' % said())
    z.gadget['delete'].invoke(); h.settle()
    h.remove(second[1])
    check(kinds() == [first], 'Not gone with its volume image: a partition (%s)' % kinds())
    h.add(second[1])
    check(kinds() == [first, second], 'Not made: a partition for a volume image that comes into the list (%s)' % kinds())
    for k in ('work', 'mac'):
        put(len(p.parts) - 1, 100)
        z.gadget['new'].invoke(); h.settle()
        entry(h, len(p.parts) - 1, k)
    for i, mb in enumerate(JOB['sizes']): put(i, mb)
    z.rows[1]['name'].set('Second'); h.settle()
    check(get() == list(JOB['sizes']) and [x.name for x in p.parts] == ['First', 'Second', 'Work', 'Mac'] and h.can_build(), 'Not taken: the partitions of the job (%s, %s)' % ([(x.name, x.mb) for x in p.parts], said()))
    z.rows[1]['boot'].invoke(); h.settle()
    check(p.order()[0].name == 'Second' and 'Boot partition: Second' in z.note.cget('text'), 'Not the first of the drive: the boot partition')
    z.rows[0]['boot'].invoke(); h.settle()


def additions(h):
    """Compatibility: the choice at the start, the essential ones fixed, All, None and Recommended, one that brings another, what is missing beside one, a mark for all partitions; then the job's"""
    a, p = h.w.sizes.additions, h.w.sizes.plan
    keys = lambda i: p.parts[i].on
    must = {x.key for x in p.adds if x.essential}
    start = {x.key for x in p.adds if x.recommended}
    check(must == {'Monitor', 'Tools', 'MacDisks'} and start > must and 'Kickstarts' in start, 'Not the levels of extras.py: %s, %s' % (sorted(must), sorted(start)))
    check(keys(0) == start and all(a.marks[k].instate(['disabled']) for k in must), 'Not chosen at the start: the recommended additions (%s)' % sorted(keys(0)))
    check(a.list.size() == 3 and a.list.get(0) == X['allparts'], 'Not listed: the volumes with a startup, all of them first')

    def pick(i):
        a.list.selection_clear(0, 'end'); a.list.selection_set(i); a.list.event_generate('<<ListboxSelect>>'); h.settle()
    pick(0)
    a.gadget['none'].invoke(); h.settle()
    check(keys(0) == keys(1) == must, 'Not the essential ones alone: None (%s)' % sorted(keys(0)))
    pick(1)
    a.marks['AmiTCP'].invoke(); h.settle()
    check('AmiTCP' in keys(0) and 'AmiTCP' not in keys(1) and 'No network driver' in a.text.cget('text'), 'Not said: what is missing beside Internet (AmiTCP) (%s)' % a.text.cget('text'))
    pick(0)
    check(a.marks['AmiTCP'].instate(['alternate']), 'Not marked as chosen for some: an addition of one of two partitions')
    a.marks['AmiTCP'].invoke(); h.settle()
    check('AmiTCP' in keys(0) & keys(1), 'Not chosen for all: a mark on All Volumes')
    a.gadget['all'].invoke(); h.settle()
    check(keys(0) == {x.key for x in p.adds}, 'Not all of them: All')
    a.gadget['recommended'].invoke(); h.settle()
    check(keys(0) == start, 'Not the choice at the start: Recommended')
    pick(1)
    a.gadget['none'].invoke()
    for k in ('Graphics', 'Kickstarts'): a.marks[k].invoke()
    h.settle()
    check(keys(0) == must | {'Graphics', 'Kickstarts'} and keys(1) == start, 'Not each on its own: the additions of two partitions')
    # without the files that additions are made from
    for key, gone in (('p96', ('Graphics',)), ('archives', ('AmiTCP', 'MIDI', 'DiskImages'))):
        was = h.w.slots[key].value()
        h.put(key, '')
        check(all(a.marks[k].instate(['disabled']) and p.add[k].missing and k not in keys(1) for k in gone), 'Not held back: the additions made from %s' % key)
        h.put(key, was)
        check(all(not p.add[k].missing for k in gone) and all(k in keys(1) for k in gone if k in start), 'Not had again: the additions made from %s' % key)
    if 'Graphics' not in keys(0): pick(1); a.marks['Graphics'].invoke(); h.settle()
    check(keys(0) == must | {'Graphics', 'Kickstarts'} and keys(1) == start, 'Not as before: the additions (%s, %s)' % (sorted(keys(0)), sorted(keys(1))))


def kick_list(h):
    """the list of Kickstarts: known ones by version and machine with their names, any other by its version under its file's name, an encrypted one with its key"""
    w, j = h.w, JOB
    rows = lambda: {i.path: i for i in w.kicks.items}
    with open(j['kickstart'], 'rb') as f: rom = f.read()
    mixed, bad = os.path.join(D, 'swapped.rom'), os.path.join(D, 'damaged.rom')
    for p, d in ((mixed, G.kickstarts.swapped(rom)), (bad, rom[:4096] + bytes([rom[4096] ^ 1]) + rom[4097:])):
        with open(p, 'wb') as f: f.write(d)
    h.ask.next = (j['unknown'], j['crypted'], mixed, bad)
    w.kick_files(); h.settle()
    r = rows()
    for p, what in ((j['unknown'], 'Kickstart version 39.115, 512 KB'), (mixed, 'version 40.68, 512 KB, the bytes of each word swapped'), (bad, 'checksum wrong')):
        check(what in r[p].text and r[p].name == G.kickstarts.amiga_name(p) and r[p].data == open(p, 'rb').read(), 'Not taken as it is: the Kickstart %s (%s, %s)' % (p, r[p].name, r[p].text))
    check('rom.key' in r[j['crypted']].text and not r[j['crypted']].name, 'Not told: a Kickstart without its rom.key (%s)' % r[j['crypted']].text)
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


def whole(h, top, what):
    """every element of a window that is seen has the room it asks for and lies in its parent, as the window comes and at its smallest"""
    r = h.root
    for size in ('', '%dx%d' % (top.winfo_reqwidth(), top.winfo_reqheight())):
        top.geometry(size)
        for _ in range(3): r.update()
        todo = [top]
        while todo:
            x = todo.pop()
            todo += x.winfo_children()
            if x is top or not x.winfo_ismapped(): continue
            p = x.master
            over = max(x.winfo_rootx() + x.winfo_width() - p.winfo_rootx() - p.winfo_width(), x.winfo_rooty() + x.winfo_height() - p.winfo_rooty() - p.winfo_height())
            short = x.winfo_class() in ('TLabel', 'TButton', 'TCheckbutton', 'TRadiobutton') and (x.winfo_reqwidth() > x.winfo_width() or x.winfo_reqheight() > x.winfo_height())
            check(over <= 0 and not short, 'Not whole in the window: %s (%s, %d x %d, asked %d x %d) of %s' % (x, x.cget('text') if short else '', x.winfo_width(), x.winfo_height(), x.winfo_reqwidth(), x.winfo_reqheight(), what))


def kick_export(h, folder):
    """the window Kickstart Export: what it writes is what romedit.py gives; nothing is written over a file without the answer"""
    w, src = h.w, JOB['kickstart']
    h.gadget(w.root, X['export.open']).invoke()
    h.settle()
    e = w.export
    check(e.top.title() + '...' == X['export.open'] and e.path.get() == w.slots['kickstart'].value(), 'Not shown: the selected Kickstart in the export (%s)' % e.path.get())
    e.path.set(src)
    e.drawer.set('')
    h.settle()
    check(str(e.gadget.cget('state')) == 'disabled' and e.summary.cget('text') == X['missing'] % X['drawer'].rstrip(':'), 'Not said: that the drawer is missing (%s)' % e.summary.cget('text'))
    h.ask.next = folder
    e.choose_drawer()
    h.settle()
    source = R.sources(src)[0]
    for swap, pair, size, adapted in ((False, False, None, False), (True, True, 1024, False), (False, False, None, True)):
        e.swap.set(swap); e.pair.set(pair); e.size.set(X['export.size.%s' % size]); e.adapted.set(adapted)
        e.changed()
        h.settle()
        want = R.export(source, adapted=adapted, size=size, swap=swap, pair=pair)
        e.name.set('export%d.rom' % swap)
        h.settle()
        there, n, h.ask.next = any(os.path.exists(q) for q in e.paths), len(h.ask.asked), True
        check(len(e.paths) == len(want), 'Not shown: the files of the export (%s)' % e.summary.cget('text'))
        paths = list(e.paths)
        e.gadget.invoke()
        h.settle()
        check([open(q, 'rb').read() for q in paths] == [d for _, d in want], 'Not exported: %s (%s)' % (paths, e.result.cget('text')))
        check((len(h.ask.asked) > n) == there, 'Not asked, or asked without need: before a file is replaced')
    h.ask.next, was = False, open(paths[0], 'rb').read()
    e.adapted.set(False); e.changed()
    h.settle()
    e.gadget.invoke()
    h.settle()
    check(open(paths[0], 'rb').read() == was, 'Not kept: the file, with Cancel')
    e.path.set(__file__)
    h.settle()
    check(str(e.gadget.cget('state')) == 'disabled' and e.source_text.cget('text').startswith('Not '), 'Not refused: a file with no Kickstart (%s)' % e.source_text.cget('text'))
    e.path.set(src)
    h.settle()
    whole(h, e.top, 'the export')
    e.close()
    check(w.export is None, 'Not closed: the export')


def kick_editor(h, folder):
    """the window Kickstart Editor: every change by its gadget, against the same made with romedit.py; undo, redo, the list of changes, the comparison, the bytes, the question before changes are lost"""
    w, src, at = h.w, JOB['kickstart'], lambda n: os.path.join(folder, n)
    h.gadget(w.root, X['editor.open']).invoke()
    h.settle()
    e, k = w.editor, R.opened(src)
    said = lambda: e.result.cget('text')

    def use(name, answer=None, refused=False):
        """a gadget of the editor with the answer of its dialog"""
        h.ask.next = answer
        check(str(e.g[name].cget('state')) == 'normal', 'Not offered: %s' % X.get(name, name))
        e.g[name].invoke()
        h.settle()
        check(said().startswith('Not ') == refused, 'Refused, or not refused: %s (%s)' % (name, said()))

    def pick(ref):
        e.tree.selection_set('m%X' % k.module(ref).address)
        h.root.update()

    def same(what):
        check(e.k.image() == k.image() and e.v.modules == k.modules and len(e.v.changes) == len(k.changes), 'Not the same as by romedit.py: %s (%s)' % (what, said()))
    use('edit.open', src)
    same('opened')
    check(len(e.tree.get_children()) == len(k.modules) + len(k.loose) + len(k.free) and str(e.g['edit.undo'].cget('state')) == 'disabled', 'Not shown: the modules')
    # a module that is alone in its piece and can be moved, and another one
    alone = sorted((m for m in k.modules if m.movable and not m.header and m.names == [m.name] and m.on), key=lambda m: m.size)
    one, two, three, four = (m.name for m in [*alone[:3], alone[-1]])
    pick(one)
    use('edit.off'); k.switch(one, False); same('switched off')
    check(e.g['edit.off'].cget('text') == X['edit.on'] and e.tree.set('m%X' % k.module(one).address, 'state') == X['edit.state.off'], 'Not shown: that the module is off')
    use('edit.off'); k.switch(one, True); same('switched on')
    e.field['priority'].set('-9'); e.bits['AFTERDOS'].set(True)
    use('edit.change')
    k.change(one, 'priority', -9); k.change(one, 'flags', k.module(one).flags | 4); same('changed')
    e.field['priority'].set('700'); e.field['type'].set('library')
    use('edit.change', refused=True); same('a change refused')
    pick(two)
    use('edit.extract', at('two.module'))
    x = k.extract(two)
    check(open(at('two.module'), 'rb').read() == x.data and h.ask.asked[-1][1] == x.file_name, 'Not extracted: %s (%s)' % (two, said()))
    use('edit.remove'); k.remove(two); same('removed')
    use('edit.add', at('two.module')); k.add(x.data, 'two.module'); same('added')
    check(e.chosen() == k.module(two), 'Not selected: the module added')
    pick(four)
    use('edit.remove'); k.remove(four); same('another removed')
    room = max(k.free, key=lambda r: r[1])
    to = (room[0] + room[1] - k.module(two).size) & ~15
    pick(two)
    e.address.set('$%X' % to)
    use('edit.move'); k.move(two, to); same('moved')
    e.address.set('')
    with open(at('new.module'), 'wb') as f: f.write(RT.tiny('pasture.library'))
    pick(three)
    use('edit.replace', at('new.module')); k.replace(three, open(at('new.module'), 'rb').read(), 'new.module'); same('replaced')
    e.header.set('47.11')
    use('edit.sethead'); k.set_header(47, 11, int(e.head.get()[1:], 16)); same('the version of the image')
    # the bytes: by the address, by the text, by a click; the search
    spot = k.module(one).address
    line = spot & ~15
    pick(one)
    e.to_bytes()
    h.settle()
    check(e.tabs.select() == str(e.pages['bytes']) and e.go.get() == '%06X' % spot and e.dump.get('1.0', '1.end') == '%06X  %s  %s' % (line, G.kickwin.hexed(k.bytes(line, 16)), G.kickwin.text_of(k.bytes(line, 16)))
          and e.hex.get() == G.kickwin.hexed(k.bytes(spot, line + 16 - spot)), 'Not shown: the bytes')
    free = max(k.free, key=lambda r: r[1])[0] + 15 & ~15
    e.go.set('%X' % free); use('edit.show')
    e.chars.set('Meadow' + e.chars.get()[6:])
    check(e.hex.get().startswith('4D 65 61 64 6F 77'), 'Not followed: the bytes by the text (%s)' % e.hex.get())
    use('edit.put'); k.edit(free, b'Meadow'); same('the bytes changed')
    e.hex.set('00 01'); e.chars.set('abc')
    use('edit.put', refused=True); same('a change of bytes refused')
    e.what.set('MEADOW'); use('edit.search')
    check(e.hits == k.search('MEADOW') and free in e.hits and e.at == e.hits[0], 'Not found: the text')
    e.kind.set(X['edit.ashex']); e.what.set('4A FC'); use('edit.search')
    check(e.hits == k.search(b'\x4a\xfc'), 'Not found: the bytes')
    first = e.at
    use('edit.found')
    check(e.at == e.hits[1] > first, 'Not shown: the next match')
    e.roll('moveto', '1.0'); h.settle()
    check(e.start + 320 == sum(e.v.parts[-1]) and e.at == e.hits[1], 'Not at the end: the bar')
    # undo and redo
    use('edit.undo'); k.undo(); same('undone')
    check(len(e.log.get_children()) == len(e.v.changes) + 1, 'Not shown: the change undone')
    use('edit.redo'); k.redo(); same('redone')
    # the comparison with the original
    use('edit.compare', src)
    o = R.opened(src)
    check(len(e.rows.get_children('mods')) == len(k.compare(o)) and len(e.rows.get_children('runs')) == min(len(k.difference(o)), G.kickwin.RUNS), 'Not compared')
    for t, page in e.pages.items():
        e.tabs.select(page)
        whole(h, e.top, 'the editor, ' + t)
    # the list of changes; the question before they are lost; the list applied
    use('edit.savelist', at('edited.changes'))
    check(open(at('edited.changes'), 'rb').read() == k.change_list(), 'Not saved: the list of changes')
    n = len(h.ask.asked)
    h.ask.next = False
    e.close(); h.settle()
    w.close()
    check(w.editor is e and len(h.ask.asked) == n + 2 and all(a[2] == X['edit.discard'] for a in h.ask.asked[-2:]), 'Not asked: before changes are lost')
    e.open(); h.settle()
    check(len(h.ask.asked) == n + 3, 'Not asked: before another file is opened')
    while e.v.changes: use('edit.undo')
    use('edit.apply', at('edited.changes')); same('the list applied')
    # saved, for the image and for DEVS:Kickstarts
    was, kicks = w.slots['kickstart'].value(), list(w.kicks.paths)
    use('edit.use', src, refused=True)
    use('edit.use', at('edited.rom'))
    check(open(at('edited.rom'), 'rb').read() == k.file() and w.slots['kickstart'].value() == at('edited.rom') and not e.v.unsaved, 'Not saved, or not taken for the image (%s)' % said())
    check(all(t in said() for t in k.warnings()) and w.slots['kickstart'].state in ('ok', 'bad'), 'Not said: what the image lacks')
    use('edit.list')
    check(w.kicks.paths == kicks + [at('edited.rom')], 'Not in the list: the edited image')
    w.kick_remove([at('edited.rom')])
    h.settle()
    use('edit.used')
    check(e.source.path == at('edited.rom') and e.v.modules == [m._replace(movable=False) for m in e.v.modules], 'Not opened: the image saved')
    w.slots['kickstart'].var.set(was)
    h.settle()
    r = e.top
    r.update()
    check(r.winfo_reqheight() <= r.winfo_screenheight() - 100 and r.winfo_reqwidth() <= r.winfo_screenwidth(), 'Not on the screen: the editor, %d x %d' % (r.winfo_reqwidth(), r.winfo_reqheight()))
    e.close()
    check(w.editor is None, 'Not closed: the editor')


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


def listed(h, drives, *devs):
    """the list once macOS names these images: one attached or written to a moment ago may be missing until Update List"""
    for _ in range(30):
        if {d.name for d in drives.items} >= set(devs): return
        time.sleep(1)
        drives.read(); h.settle()
    sys.exit('Not in the list of the disks after 30 readings: %s (%s, %s)' % (devs, [d.name for d in drives.items], drives.error))


def pick_drive(h, drives, dev):
    listed(h, drives, dev)
    drives.tree.selection_set(dev)
    drives.tree.event_generate('<<TreeviewSelect>>')
    h.settle()


def like(name, mb, folder, seed=1):
    """an image made here and attached: (device, file); its first MB is random"""
    p = os.path.join(DT.D, folder, name)
    os.makedirs(os.path.dirname(p), exist_ok=True)
    with open(p, 'wb') as f:
        f.write(DT.random.Random(seed).randbytes(1 << 20))
        f.truncate(mb << 20)
    return DT.attach(p), p


def unchanged(p, seed=1):
    with open(p, 'rb') as f: check(f.read(1 << 20) == DT.random.Random(seed).randbytes(1 << 20), 'Written to: %s' % p)


def held_back(h, drives, gadget, own, others):
    """the gadget is ghosted for each text but the identifier; the field was empty"""
    off = lambda: str(gadget.cget('state')) == 'disabled'
    check(drives.typed.get() == '' and off(), 'Not empty: the field for the identifier')
    for t in ['', own.lower(), own[:-1], own + ' ', ' ' + own, *others]:
        drives.typed.set(t); h.settle()
        check(off(), 'Not ghosted: the gadget with "%s" typed for %s' % (t, own))
    drives.typed.set(own); h.settle()
    check(not off(), 'Not to be used: the gadget with the identifier %s typed (%s)' % (own, h.w.summary.cget('text')))


def installed_on_drive(h):
    """the same hard drive built on an attached one: two alike in the list, the identifier typed, another one in its place refused; the file of the one written"""
    w, z = h.w, h.w.drives
    a, pa = like('TARGET.hda', JOB['drive'], 'one')
    b, pb = like('TARGET.hda', JOB['drive'], 'two', 2)
    w.radio.gadget['drive'].invoke(); h.settle()
    z.read(); h.settle(); listed(h, z, a, b)
    mb = JOB['drive'] * 1048576 / 1e6
    ids = {d.name: d.identifier for d in z.items}
    check(ids == {x: 'TARGET_%dMB_%s' % (mb + .5, x) for x in (a, b)}, 'Not the two images of this test alone, told apart: %s %s' % (ids, z.error))
    check(not h.can_build() and X['to.drive'] in w.summary.cget('text'), 'Not said: that no hard drive is selected (%s)' % w.summary.cget('text'))
    pick_drive(h, z, b); z.typed.set(ids[b]); h.settle(); check(h.can_build(), 'Not to be built: on %s' % b)
    pick_drive(h, z, a)
    check(z.typed.get() == '' and w.sizes.plan.drive == JOB['drive'], 'Not empty again: the field after another hard drive is selected')
    held_back(h, z, w.build_gadget, ids[a], [ids[b], 'TARGET_%dMB' % (mb + .5), a])
    # the drive taken out, another one in under its name: the tool refuses, nothing is written
    DT.detach(a)
    c, pc = like('TARGET.hda', JOB['drive'], 'three', 3)
    if c == a:
        said = h.build()
        check('another disk since it was chosen' in said, 'Not refused: another hard drive in the place of the one chosen (%s)' % said)
        unchanged(pc, 3)
    z.read(); h.settle(); listed(h, z, b, c)
    ids = {d.name: d.identifier for d in z.items}
    pick_drive(h, z, c); z.typed.set(ids[c]); h.settle()
    DT.mine(c)
    said = h.build()
    check('Written and compared: ' in said and ids[c] in said, 'Not built: on a hard drive (%s)' % said)
    check(z.typed.get() == '' and not h.can_build(), 'Not empty again: the field after a build')
    unchanged(pb, 2); unchanged(pa)
    DT.detach(c); DT.detach(b)
    w.radio.gadget['file'].invoke(); h.settle()
    check(w.sizes.plan.drive == JOB['drive'] and h.can_build(), 'Not the size in its field: after Image File again')
    os.remove(pa); os.remove(pb)
    return pc


def block_copy(h, image, last):
    """the tab Copy: an image file to a hard drive, that to an image file; one too small and an incomplete one said"""
    w = h.w
    h.tab('copy')
    c = w.copy
    check(c.slot.value() == last and h.marked() == [], 'Not proposed: the image built last as the source (%s, %s)' % (c.slot.value(), h.marked()))
    off = lambda: str(c.gadget.cget('state')) == 'disabled'
    said = lambda: c.summary.cget('text')

    def done():
        h.until(lambda: not w.child, 900, 'the end of the copy')
        h.settle()
        return c.out.result.cget('text')
    dst, p = like('COPY.hda', JOB['drive'], 'copy')
    small, ps = like('SMALL.hda', 40, 'copy')
    c.slot.var.set(image); h.settle()
    c.to_drives.read(); h.settle(); listed(h, c.to_drives, dst, small)
    ids = {d.name: d.identifier for d in c.to_drives.items}
    check(sorted(ids) == sorted((dst, small)) and str(c.to_radio.gadget['file'].cget('state')) == 'disabled', 'Not offered: the two images of this test alone (%s)' % ids)
    pick_drive(h, c.to_drives, small); c.to_drives.typed.set(ids[small]); h.settle()
    check(off() and 'the source has' in said(), 'Not said: a hard drive smaller than the source (%s)' % said())
    pick_drive(h, c.to_drives, dst)
    held_back(h, c.to_drives, c.gadget, ids[dst], [ids[small]])
    DT.mine(dst)
    c.gadget.invoke()                              # ended in the middle: incomplete, in the list too
    check(w.child and str(w.build_gadget.cget('state')) == 'disabled', 'Not alone: a copy and a build')
    h.until(lambda: c.out.begun() or not w.child, 120, 'the first block')
    c.gadget.invoke()
    end = done()
    check(end.startswith('Not complete: ') or 'Written and compared' in end, 'Not said: that the hard drive is incomplete (%s)' % end)
    listed(h, c.to_drives, dst)
    if end.startswith('Not complete: '): check('incomplete' in c.to_drives.tree.item(dst, 'text'), 'Not marked: the incomplete hard drive (%s)' % c.to_drives.tree.item(dst, 'text'))
    check(c.to_drives.typed.get() == '' and off(), 'Not empty again: the field after a copy')
    pick_drive(h, c.to_drives, dst); c.to_drives.typed.set(ids[dst]); h.settle(); DT.mine(dst)
    c.gadget.invoke()
    end = done()
    listed(h, c.to_drives, dst)
    check('Written and compared: ' in end and 'incomplete' not in c.to_drives.tree.item(dst, 'text'), 'Not copied: an image file to a hard drive (%s)' % end)
    # from the drive to a compressed image file
    c.from_radio.gadget['drive'].invoke(); h.settle()
    pick_drive(h, c.from_drives, dst)
    check(dst not in [d.name for d in c.to_drives.items], 'Offered: the source as the destination')
    c.to_radio.gadget['file'].invoke()
    back = os.path.join(DT.D, 'copy', 'back.img.gz')
    c.drawer.set(os.path.dirname(back)); c.name.set(os.path.basename(back)); h.settle()
    check(not off(), 'Not to be used: Copy from a hard drive to an image file (%s)' % said())
    c.gadget.invoke()
    end = done()
    check('Written and compared: ' in end and os.path.isfile(back), 'Not copied: a hard drive to an image file (%s)' % end)
    unchanged(ps)
    DT.detach(dst); DT.detach(small)
    os.remove(ps)
    return p, back


def main():
    j, res = JOB, {}
    G.messagebox.showinfo = lambda *a, **k: None
    h = Hand()
    w = h.w
    check([X[k] for k in G.PAGES] == ['Preinstalled Hard Drive', 'Installer CD'], 'Not the two kinds of image')
    check(list(w.models.cget('values')) == [m['name'] for m in G.A.MODELS.values()] and w.models.get() == G.A.MODELS[w.model]['name'], 'Not the models of aosmac.py: %s' % (w.models.cget('values'),))
    h.page('drive')
    check(not h.can_build() and w.summary.cget('text').startswith('Not given: '), 'Not said: what is missing (%s)' % w.summary.cget('text'))
    tabs(h)
    h.choose('kickstart', j['kickstart']); h.choose('p96', j['p96'], 'folder'); h.choose('macrom', j['mac_rom']); h.choose('qemu', j['qemu'])
    folder = {k: os.path.join(D, k) for k in G.PAGES}
    for k in folder: h.target(k, folder[k])
    no_volume(h, folder['drive'], res)
    floppies_and_cd(h, res)
    h.ask.next = (j['images'][0][0],)
    w.sizes.gadget['addimage'].invoke(); h.settle()
    check(w.volumes.paths() == [j['images'][0][0]], 'Not in the list: a volume image by Add Image...')
    h.page('cd')
    for s in [*w.slots.values()]: check(s.state in ('ok', 'empty'), 'Not taken: %s (%s)' % (s.title, s.text))
    res['refused'] = refusals(h)
    image_list(h)
    other_model(h)
    res['kicks'] = kick_list(h)
    partitions(h)
    additions(h)
    fits(h)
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
    ended(h, 'drive', folder['drive'], 'Installed: ')
    h.page('cd')
    ended(h, 'cd', folder['cd'], JOB['images'][0][1] + ': copied')
    # a Kickstart alone: the export and the editor
    own = os.path.join(D, 'kickstart')
    os.mkdir(own)
    kick_export(h, own)
    kick_editor(h, own)
    # the formats
    h.page('drive')
    res['formats'] = {}
    for e in ('.img', '.img.gz', '.img.zip', '.img.xz'):
        w.ending.set(e); h.settle()
        said = h.build()
        check(said.startswith('Written: '), 'Not built: %s (%s)' % (e, said))
        check(('unpacked' in said) == (e != '.img'), 'Not said: that a compressed image is unpacked first (%s)' % said)
        res['formats'][e] = w.plan[0]
    # onto an attached hard drive, and copied block by block
    w.ending.set('.hda'); h.settle()
    if sys.platform == 'darwin':
        DT.alone()
        res['disk'] = installed_on_drive(h)
        res['copies'] = block_copy(h, res['drive'], res['formats']['.img.xz'])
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
    # the paths and the partitions, in a second window; nothing of a hard drive
    h.tab('kicks')
    state = lambda w: ([(p.contents, p.path, p.name, p.mb, sorted(p.on)) for p in w.sizes.plan.parts], w.sizes.plan.parts.index(w.sizes.plan.starter()), w.sizes.drive.get())
    res['args'], res['images'], before, images = w.sizes.plan.arguments(), w.volumes.arguments(), state(w), list(w.volumes.images)
    w.close()
    with open(os.path.join(D, 'window.json')) as f: kept = f.read()
    check('TARGET_' not in kept and 'COPY_' not in kept, 'Kept: an identifier, in the settings')
    h = Hand()
    got = {k: s.value() for k, s in h.w.slots.items()}
    want = dict(got, **{'kickstart': j['kickstart'], 'p96': j['p96'], 'macrom': j['mac_rom'], 'qemu': j['qemu']})
    check(got == want and h.w.volumes.images == images and h.w.kicks.paths == [p for p in j['kicks'] if os.path.isfile(p)] + [p for p in j['kicks'] if os.path.isdir(p)] and h.w.page.get() == 'drive' and h.w.tab.get() == 'kicks'
          and h.w.to['cd'].get() == folder['cd'], 'Not remembered: the paths (%s)' % got)
    check(state(h.w) == before and h.w.dest.get() == 'file', 'Not remembered: the partitions (%s, were %s)' % (state(h.w), before))
    # without AOSMAC_SETTINGS they lie in a directory beside the program, made when they are first saved
    own, here = os.environ.pop('AOSMAC_SETTINGS'), G.HERE
    rel = os.path.join(G.NAME + '-settings', 'window.json')
    check(G.settings_file() == os.path.join(os.path.dirname(os.path.abspath(G.__file__)), rel), 'Not beside the program: the settings (%s)' % G.settings_file())
    G.HERE = os.path.join(D, 'program')
    h.w.save()
    check(os.path.isfile(os.path.join(G.HERE, rel)) and h.w.load() == json.load(open(own)), 'Not saved or not read beside the program: the settings')
    os.environ['AOSMAC_SETTINGS'], G.HERE = own, here
    h.w.close()
    print(json.dumps(res))


if __name__ == '__main__': main()
