#!/usr/bin/env python3
"""aosmac68k: the window of the image tools: a preinstalled hard drive (aosmac.py) and an installer CD (../boot/mkcd.py), as image files made from
the user's own files. aosmac/README.md "aosmac68k, the window".

usage: python3 aosmac/aosmac68k.py

It needs a Python with tkinter and amitools 0.10; started with another one it starts itself again under one that has both, or says in one
line what is missing. What a file is, which releases are taken, the Macintosh models, the size, the names and what is done with an image come from the
two tools' functions (fields below names them per field), so what the tools take later appears here by itself; every other text is in TEXT (LANGUAGE.md LR-10); the build is the tool's own command in a process beside the window, ended by SIGTERM, which
the tool answers by removing what it began (hosttool.py run). Nothing is written to a disk device: the images are files.
The paths are kept in settings_file()."""
import importlib.util, json, os, queue, re, shutil, signal, subprocess, sys, threading

HERE = os.path.dirname(os.path.abspath(__file__))
BOOT = os.path.join(os.path.dirname(HERE), 'boot')
sys.path.insert(0, HERE)
sys.path.insert(1, BOOT)

PROBE = 'import tkinter, amitools.fs.blkdev.BlkDevFactory'


def again(names):
    """this program started again under the first of these Pythons that has tkinter and amitools"""
    for name in names:
        py = shutil.which(name)
        if py and subprocess.run([py, '-I', '-c', PROBE], stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode == 0:
            os.execv(py, [py, '-I', os.path.abspath(__file__)] + sys.argv[1:])


tkinter_here = importlib.util.find_spec('_tkinter')
if __name__ == '__main__' and not (tkinter_here and importlib.util.find_spec('amitools')): again('python3.%d' % n for n in range(16, 10, -1))
import amivol               # without amitools it starts the program again under the amitools venv, or ends it with a line
if __name__ == '__main__' and not tkinter_here:
    again([os.path.join(amivol.VENV, 'bin', 'python')])
    sys.exit('Not found: tkinter for %s (Python %d.%d), nor another Python 3.11 or later with tkinter and amitools 0.10' % ((sys.executable,) + sys.version_info[:2]))
import tkinter as tk
import tkinter.font
from tkinter import filedialog, messagebox, ttk
import aosmac as A
import formats, hosttool, kickstarts, layout, mkcd as CD
from hosttool import Refused

NAME = 'aosmac68k'
TEXT = {
    # the kinds of image: their entry and what it is
    'drive': 'Preinstalled Hard Drive', 'drive.what': 'Hard drive image with a Workbench partition that boots',
    'cd': 'Installer CD', 'cd.what': 'ISO image with the installer and its Workbench partitions',
    # labels
    'model': 'Macintosh model:', 'source': 'Source', 'partitions': 'Workbench partitions on the CD', 'emulator': 'QEMU', 'image': 'Image file',
    'kickstarts': 'DEVS:Kickstarts', 'kickstart': 'Kickstart:', 'base': 'Workbench partition:', 'base.cd': "Installer's Workbench:", 'p96': 'Picasso96:', 'archives': 'Archives of the extras:',
    'macrom': 'Mac ROM:', 'program': 'QEMU program:', 'drawer': 'Drawer:', 'name': 'Name:', 'id': 'SCSI ID:', 'format': 'Format:', 'empty': 'Empty hard drive (MB):',
    'size': 'Size', 'drive.mb': 'Hard drive (MB):', 'part.mb': '%d %s (MB):',
    'also': "%s, as the installer's", 'unknown': 'Copy unknown Kickstarts', 'column.file': 'File', 'column.name': 'Name', 'column.what': 'Kickstart', 'system': '%s:',
    # gadgets and menu
    'file': 'File...', 'files': 'Files...', 'folder': 'Drawer...', 'remove': 'Remove', 'build': 'Build', 'stop': 'Stop', 'show': 'Show File', 'start': 'Start in QEMU', 'fit': 'Fit Sizes',
    'replace': 'Replace', 'end': 'End Build', 'cancel': 'Cancel', 'about': 'About %s', 'quit': 'Quit',
    # what a field takes, as long as it is empty
    'takes': 'Accepted: %s', 'takes.default': 'Accepted: %s. Default: %s', 'aros': 'AROS ROM', 'chipset': 'none, chip set display only', 'volume': '%s, volume image',
    'takes.p96': 'Picasso96 2.0, LhA archive or drawer', 'takes.system': 'volume image of %s', 'takes.macrom': 'ROM image of the %s', 'takes.qemu': '%s with the machine %s',
    'takes.kickstarts': 'Accepted: Kickstart images, .RTB files, rom.key, drawers and LhA archives of them',
    'p96.is': 'Picasso96 2.0, %d files',
    # the bar of the hard drive and what stands beside a size (the installer's words, boot/amiga/installer.c)
    'bar.mac': 'Mac part', 'bar.free': 'Unused', 'bar.lost': 'Above 4 GB, not for AmigaOS', 'bar.mb': '%d MB', 'bar.part': '%d %s',
    'part.files': '%d MB in use', 'part.empty': 'empty', 'part.none': 'no partition', 'left': '%d MB unused', 'nosize': 'not a number of MB',
    # states and messages
    'reading': 'Being read', 'measuring': 'Size: being calculated', 'plan': '%s\nSize: %d MB%s. Free: %d MB.%s', 'before': ' before compression', 'exists': ' The file exists.',
    'missing': 'Not given: %s', 'bad': 'Not accepted: %s', 'nodrawer': 'Not found: %s (drawer of the image)', 'notaname': 'Not accepted: %s (a file name without a drawer is taken)',
    'notcopied': 'Not copied: %s', 'notread': 'Not read: %s',
    'building': 'Being built: %s', 'ending': 'Being ended: %s', 'written': 'Written: %s (%d MB)', 'ended': 'Not written: %s (build ended)', 'failed': 'Not written: %s (exit %d)',
    'nostart': 'Not started: %s (%s)', 'started': 'Started: QEMU, by the command above. The command is in the script %s.', 'notrunning': 'Not running: QEMU (exit %d: %s)',
    'nomessage': 'no message', 'notmb': 'Not accepted: "%s" (hard drive size, a whole number of MB)', 'notkept': 'Not saved: %s (%s)', 'notshown': 'Not opened: %s (%s)',
    'ask.replace': '%s\n\nThe file exists. It is to be replaced when the new image is complete.', 'ask.script': '%s\n\nThe file exists. It is to be replaced by the script that starts this image.',
    'ask.end': 'The image is not complete. No image is written when the build is ended.',
    'about.text': 'Preinstalled hard drives and installer CDs of AmigaOS for 68k Macintosh computers',
}
FORMATS = {'.hda': '.hda (raw)', '.img': '.img (raw)', '.img.gz': '.img.gz (gzip)', '.img.zip': '.img.zip (zip)', '.img.xz': '.img.xz (xz)'}
GOOD, BAD, NOTE, HINT = '#2e8b57', '#d0342c', '#b36b00', '#808080'
WIDTH = 790                                        # of the window at first, in points
STOP_S = 20                                        # a tool that has not ended so long after SIGTERM is killed


def settings_file():
    if os.environ.get('AOSMAC_SETTINGS'): return os.environ['AOSMAC_SETTINGS']
    base = {'darwin': '~/Library/Application Support', 'win32': os.environ.get('APPDATA', '~')}.get(sys.platform, os.environ.get('XDG_CONFIG_HOME', '~/.config'))
    return os.path.join(os.path.expanduser(base), NAME, 'window.json')


# ---- the fields
BASE = CD.INSTALL_FROM                             # the releases of the installer's own partition: a tick, not a field
CARRIED = [k for k in CD.SYSTEMS if k not in BASE]


def label(text): return text.rstrip(':')


def fields(model):
    """per key: label, how it is chosen (file, folder or both), the tool's function that says what the file is or refuses it, the text shown while it is
    empty, the path it has before one is chosen (used when it exists). model(): the key of aosmac.MODELS chosen"""
    x, takes = TEXT, lambda t: TEXT['takes'] % t
    def p96(p): return x['p96.is'] % len(A.picasso96(p))
    f = {
        'cd.kickstart': (x['kickstart'], 'file', CD.kickstart, lambda: takes(kickstarts.takes(CD.KS_TAKEN)), os.path.join(BOOT, 'cart', 'ks.rom')),
        'cd.base': (x['base.cd'], 'both', lambda p: CD.installer_base(p)[1], lambda: takes(CD.installer_takes()), None),
        'cd.p96': (x['p96'], 'both', p96, lambda: takes(x['takes.p96']), A.module('p96_install', os.path.join(BOOT, 'p96', 'install.py')).P96),
        'archives': (x['archives'], 'folder', CD.archives, lambda: takes(', '.join(n for _, n in CD.ARCHIVES)), CD.ARCHIVES_AT),
        'hd.kickstart': (x['kickstart'], 'file', lambda p: A.kickstart(p)[1], lambda: x['takes.default'] % (kickstarts.takes(A.KS_TAKEN), x['aros']), None),
        'hd.base': (x['base'], 'file', A.workbench, lambda: takes(x['volume'] % ', '.join(A.RELEASES)), None),
        'hd.p96': (x['p96'], 'both', p96, lambda: x['takes.default'] % (x['takes.p96'], x['chipset']), None),
        'macrom': (x['macrom'], 'file', lambda p: A.mac_rom(p, model()), lambda: takes(x['takes.macrom'] % A.MODELS[model()]['name']), None),
        'qemu': (x['program'], 'file', lambda p: A.qemu_version(p, model()), lambda: takes(x['takes.qemu'] % (A.QEMU, A.MODELS[model()]['machine'])), A.find_qemu() or ''),
    }
    f['hd.p96'] = f['hd.p96'][:4] + (f['cd.p96'][4],)
    for k in CARRIED:
        title = CD.SYSTEMS[k][1]
        f[k] = (x['system'] % title, 'file', lambda p, title=title: CD.system(p, title)[0], lambda title=title: takes(x['takes.system'] % title), None)
    return f


# the kinds of image: their groups of fields (heading, keys) and the keys that a build is held back without
PAGES = {
    'drive': ([('source', ['hd.base', 'hd.kickstart', 'hd.p96']), ('emulator', ['macrom', 'qemu'])], ('hd.base',)),
    'cd': ([('source', ['cd.kickstart', 'cd.base', 'cd.p96', 'archives']), ('partitions', CARRIED), ('emulator', ['macrom', 'qemu'])], ('cd.kickstart', 'cd.base', 'cd.p96', 'archives')),
}
EMULATOR = ('macrom', 'qemu')


class Dialogs:
    """what the window asks: files and folders in the system's own dialogs; test gui puts answers in their place"""

    def file(self, title, folder): return filedialog.askopenfilename(title=title, initialdir=folder)
    def files(self, title, folder): return filedialog.askopenfilenames(title=title, initialdir=folder)
    def folder(self, title, folder): return filedialog.askdirectory(title=title, initialdir=folder, mustexist=True)

    def confirm(self, root, title, text, gadget):
        """a requester with two gadgets, the operation by its name and Cancel (LANGUAGE.md LR-15), which tk_messageBox does not have on the Mac"""
        d, said = tk.Toplevel(root), []
        d.title(title)
        d.transient(root)
        d.resizable(False, False)
        f = ttk.Frame(d, padding=16)
        f.pack()
        ttk.Label(f, text=text, wraplength=460, justify='left').pack(anchor='w')
        g = ttk.Frame(f)
        g.pack(anchor='e', pady=(14, 0))
        no = ttk.Button(g, text=TEXT['cancel'], command=d.destroy, default='active')
        no.pack(side='left', padx=6)
        ttk.Button(g, text=gadget, command=lambda: (said.append(True), d.destroy())).pack(side='left')
        d.bind('<Escape>', lambda _: d.destroy())
        d.bind('<Return>', lambda _: d.destroy())
        d.geometry('+%d+%d' % (root.winfo_rootx() + 80, root.winfo_rooty() + 80))
        d.wait_visibility()
        d.grab_set()
        no.focus_set()
        root.wait_window(d)
        return bool(said)


class Slot:
    """one value that a tool's function checks: its path, and what the function said"""

    def __init__(self, win, key, title, check, path=''):
        self.win, self.key, self.title, self.check = win, key, title, check
        self.var = tk.StringVar(win.root, path)
        self.state, self.text, self.shown = 'empty', '', []
        self.turn, self.timer = 0, None
        self.var.trace_add('write', lambda *_: self.changed(300))

    def changed(self, ms=0):
        self.turn += 1
        if self.timer: self.win.root.after_cancel(self.timer)
        self.put('reading' if self.value() else 'empty', TEXT['reading'])
        self.timer = self.win.root.after(ms, self.read)

    def value(self): return self.var.get().strip()

    def read(self):
        self.timer = None
        p = self.value()
        if p: self.win.work(self.turn, self, lambda: self.check(p))

    def answer(self, turn, ok, text):
        if turn == self.turn: self.put('ok' if ok else 'bad', text)

    def put(self, state, text):
        self.state, self.text = state, text
        for f in self.shown: f()
        if self.key in ('hd.base', 'hd.p96', 'kicks'): self.win.sizes.read()
        self.win.changed()


class Kicks(Slot):
    """the Kickstart files for DEVS:Kickstarts: a list, checked together (an .RTB file belongs to a Kickstart beside it)"""

    def __init__(self, win, paths, unknown):
        self.paths, self.items = list(paths), []
        self.unknown = tk.BooleanVar(win.root, unknown)
        super().__init__(win, 'kicks', TEXT['kickstarts'], None)
        self.unknown.trace_add('write', lambda *_: self.changed())

    def value(self): return list(self.paths)

    def read(self):
        self.timer = None
        paths, unknown = self.value(), self.unknown.get()
        if paths: self.win.work(self.turn, self, lambda: kickstarts.collect(paths, unknown))

    def answer(self, turn, ok, got):
        if turn != self.turn: return
        self.items = got if ok else []
        self.put('ok' if ok else 'bad', '' if ok else got)


class Sizes:
    """the sizes of the hard drive and its partitions: a row for each of parts, the bar, Fit Sizes. The rules are layout.py's. The partitions come from
    aosmac.partitions; until a size is typed they have the proposal"""

    def __init__(self, win, saved):
        self.win, self.parts, self.first, self.why, self.turn, self.setting, self.last = win, [], 0, '', 0, False, None
        self.busy, self.error = False, ''          # partitions being read; why they could not be
        self.own = bool(saved.get('own'))
        self.drive = tk.StringVar(win.root, str(saved.get('drive', A.DRIVE_MB)))
        self.mb = [tk.StringVar(win.root, str(v)) for v in (saved.get('parts') or ['', ''])]
        self.drive.trace_add('write', lambda *_: self.drive_set())
        for i, v in enumerate(self.mb): v.trace_add('write', lambda *_, i=i: self.typed(i))

    def saved(self): return dict(own=self.own, drive=self.drive.get(), parts=[v.get() for v in self.mb])

    def draw(self, f):
        ttk.Label(f, text=TEXT['drive.mb'], width=21).grid(row=0, column=0, sticky='w', pady=(4, 0))
        ttk.Entry(f, textvariable=self.drive, width=8).grid(row=0, column=1, sticky='w', pady=(4, 0))
        self.line = ttk.Label(f)
        self.line.grid(row=0, column=2, sticky='w', padx=8, pady=(4, 0))
        self.fit_gadget = ttk.Button(f, text=TEXT['fit'], command=self.fit, width=12)
        self.fit_gadget.grid(row=0, column=3, sticky='e', pady=(4, 0))
        self.rows = []
        for i, v in enumerate(self.mb):
            name, what = ttk.Label(f, width=21), ttk.Label(f)
            name.grid(row=i + 1, column=0, sticky='w', pady=(6, 0))
            ttk.Entry(f, textvariable=v, width=8).grid(row=i + 1, column=1, sticky='w', pady=(6, 0))
            what.grid(row=i + 1, column=2, columnspan=2, sticky='w', padx=8, pady=(6, 0))
            self.rows.append((name, what))
        f.columnconfigure(1, weight=0)
        f.columnconfigure(2, weight=1)
        self.bar = tk.Canvas(f, height=44, highlightthickness=0, background=ttk.Style(self.win.root).lookup('TFrame', 'background') or self.win.root['background'])
        self.bar.grid(row=len(self.mb) + 1, column=0, columnspan=4, sticky='ew', pady=(10, 2))
        self.bar.bind('<Configure>', lambda _: self.draw_bar())
        self.show()

    # ---- what they are made from
    def read(self):
        """the partitions anew, after a change of the files that go onto them"""
        w, s = self.win, self.win.slots
        self.turn += 1
        self.parts, self.busy, self.error = [], False, ''
        hdf, p96, items = s['hd.base'], s['hd.p96'], list(w.kicks.items) if w.kicks.value() else []
        if hdf.state == 'ok' and p96.state in ('ok', 'empty') and w.kicks.state != 'reading':
            self.busy = True
            v, q = hdf.value(), p96.value()
            w.work(self.turn, self, lambda: (A.partitions(v, items, A.picasso96(q) if q else None), A.first_mb()))
        self.show()

    def answer(self, turn, ok, got):
        if turn != self.turn: return
        self.busy = False
        if ok:
            self.parts, self.first = got
            if not self.own: self.propose()
        else: self.error = got
        self.show()
        self.win.changed()

    def number(self, var):
        try: return int(var.get())
        except ValueError: return -1

    def put(self):
        self.setting = True
        for p, v in zip(self.parts, self.mb): v.set(str(p.mb))
        self.setting = False

    def propose(self):
        if self.parts and self.number(self.drive) >= layout.LEAST_DRIVE:
            layout.propose(self.parts, self.number(self.drive), self.first)
            self.put()

    def drive_set(self):
        if not self.own: self.propose()
        self.show()
        self.win.changed()

    def typed(self, i):
        if self.setting: return
        self.own, self.last = True, i
        self.show()
        self.win.changed()

    def chosen(self):
        """(the partitions with the sizes in the fields, those of 0 MB left out but for the first, the drive's MB, the MB of the first partition)"""
        out = []
        for i, (p, v) in enumerate(zip(self.parts, self.mb)):
            p.mb = self.number(v)
            if not i or p.mb: out.append(p)
        return out, self.number(self.drive), self.first

    def fit(self):
        pt, drive, first = self.chosen()
        layout.fit(pt, drive, first, self.parts[self.last] if self.last is not None and self.parts[self.last] in pt else None)
        self.own = True
        self.put()
        self.show()
        self.win.changed()

    # ---- shown
    def show(self):
        if not hasattr(self, 'rows'): return
        self.why = ''
        pt, drive, first = self.chosen()
        bad = dict(zip(map(id, pt), layout.wrong(pt, drive, first)))
        for i, (name, what) in enumerate(self.rows):
            p = self.parts[i] if i < len(self.parts) else None
            title = p.name if p else (A.RELEASES[0], layout.WORK)[i > 0]
            name.configure(text=TEXT['part.mb'] % (i + 1, title))
            if not p: what.configure(text=''); continue
            no = TEXT['nosize'] if p.mb < 0 else bad.get(id(p))
            what.configure(text=no or (TEXT['part.none'] if not p.mb else TEXT['part.files'] % p.files if p.blocks is not None else TEXT['part.empty']), foreground=BAD if no else HINT)
            if no and not self.why: self.why = '%s (%s)' % (p.name, no)
        try:
            if pt and drive >= 0 and not self.why: layout.check(pt, drive, first)
            said = ''
        except Refused as e: said = str(e)
        if drive < 0: said = TEXT['nosize']
        if said and not self.why: self.why = '%s (%s)' % (label(TEXT['drive.mb']), said) if drive < 0 else said.partition(': ')[2]
        over = layout.left(pt, drive, first) if pt and drive >= 0 else 0
        self.line.configure(text=TEXT['nosize'] if drive < 0 else TEXT['left'] % over if over > 0 else '', foreground=BAD if drive < 0 else HINT)
        self.fit_gadget.configure(state='normal' if pt and self.why and drive >= layout.LEAST_DRIVE else 'disabled')
        self.draw_bar()

    def draw_bar(self):
        """the drive as blocks in their order, each as wide as its share and none narrower than 14; a partition has a strip for the part in use"""
        c = self.bar
        c.delete('all')
        pt, drive, first = self.chosen()
        width, h = c.winfo_width() - 1, 43
        if not pt or drive < first or width < 50 or any(p.mb < 0 for p in pt): return
        blocks = [(TEXT['bar.mac'], first, None, '#b8b8b8')] + [(TEXT['bar.part'] % (self.parts.index(p) + 1, p.name), p.mb, p.files, '#ffffff') for p in pt]
        free = layout.left(pt, drive, first)
        if free > 0: blocks.append((TEXT['bar.free'], free, None, '#e4e4e4'))
        if drive > layout.LIMIT_MB: blocks.append((TEXT['bar.lost'], drive - layout.LIMIT_MB, None, '#8c8c8c'))
        least, total = 14, sum(b[1] for b in blocks)
        thin = [b for b in blocks if b[1] * width < least * total]
        share = (width - least * len(thin)) / max(1, sum(b[1] for b in blocks if b not in thin))
        x, font = 0, tk.font.nametofont('TkSmallCaptionFont')
        for b in blocks:
            text, mb, files, fill = b
            w = least if b in thin else mb * share
            c.create_rectangle(x, 0, x + w, h, fill=fill, outline='#404040')
            if files is not None:
                c.create_rectangle(x, h - 7, x + w, h, fill='#ffffff', outline='#404040')
                if files and mb: c.create_rectangle(x, h - 7, x + w * min(1, files / mb), h, fill='#6688bb', outline='#404040')
            size = TEXT['bar.mb'] % mb
            for y, s in ((3, text), (18, size)):
                if font.measure(s) < w - 6: c.create_text(x + 4, y, text=s, anchor='nw', font=font, fill='#000000')
            x += w


class Window:
    def __init__(self, root, dialogs=None):
        self.root, self.ask = root, dialogs or Dialogs()
        self.jobs, self.answers = queue.Queue(), queue.Queue()
        self.child = self.emulator = self.plan = None
        self.ready = False                         # the gadgets are there
        self.stopping, self.planned, self.said = False, 0, []
        self.saved = self.load()
        s = self.saved
        root.title(NAME)
        self.menu()
        root.protocol('WM_DELETE_WINDOW', self.close)
        self.page = tk.StringVar(root, s.get('page') if s.get('page') in PAGES else 'drive')
        self.model = s.get('model') if s.get('model') in A.MODELS else next(iter(A.MODELS))
        self.slots, self.fields = {}, fields(lambda: self.model)
        for k, (title, _, check, _, first) in self.fields.items():
            p = s['paths'].get(k)
            self.slots[k] = Slot(self, k, label(title), check, p if p is not None else first if first and os.path.exists(first) else '')
        self.kicks = Kicks(self, s.get('kicks', []), bool(s.get('unknown')))
        self.also = tk.BooleanVar(root, s.get('also', True))
        ids = s.get('ids', {})
        self.scsi_id = {'drive': tk.IntVar(root, ids.get('drive', A.BOOT_ID)), 'cd': tk.IntVar(root, ids.get('cd', CD.CD_ID))}
        self.disk_mb = tk.StringVar(root, str(s.get('disk_mb', A.DISK_MB)))
        self.to = {k: tk.StringVar(root, s.get('to', {}).get(k, '')) for k in PAGES}
        self.name = {k: tk.StringVar(root, s.get('name', {}).get(k) or (CD.ISO_NAME if k == 'cd' else A.image_name())) for k in PAGES}
        self.ending = tk.StringVar(root, next((e for e in reversed(formats.ENDINGS) if self.name['drive'].get().endswith(e)), '.hda'))
        self.sizes = Sizes(self, s.get('sizes') or {})
        self.draw()
        for v in [self.also, *self.to.values(), *self.name.values()]: v.trace_add('write', lambda *_: self.changed())
        for k, v in self.scsi_id.items(): v.trace_add('write', lambda *_, k=k: self.name_id(k))
        self.ending.trace_add('write', lambda *_: self.name_ending())
        threading.Thread(target=self.worker, daemon=True).start()
        for slot in [*self.slots.values(), self.kicks]: slot.changed()
        self.show_page()
        self.poll()

    # ---- the settings
    def load(self):
        try:
            with open(settings_file(), encoding='utf-8') as f: d = json.load(f)
        except (OSError, ValueError):
            d = {}
        if not isinstance(d, dict): d = {}
        d.setdefault('paths', {})
        return d

    def save(self):
        try: mb = int(self.disk_mb.get())
        except ValueError: mb = A.DISK_MB
        d = dict(page=self.page.get(), paths={k: s.value() for k, s in self.slots.items()}, kicks=self.kicks.paths, unknown=self.kicks.unknown.get(), also=self.also.get(), model=self.model,
                 ids={k: v.get() for k, v in self.scsi_id.items()}, disk_mb=mb, sizes=self.sizes.saved(), to={k: v.get() for k, v in self.to.items()}, name={k: v.get() for k, v in self.name.items()})
        p = settings_file()
        try:
            os.makedirs(os.path.dirname(p), exist_ok=True)
            with open(p + '.new', 'w', encoding='utf-8') as f: json.dump(d, f, indent=1)
            os.replace(p + '.new', p)
        except OSError as e:
            self.say(TEXT['notkept'] % (p, e.strerror) + '\n')

    # ---- the tools' functions, one at a time beside the window (a volume image takes up to a second)
    def work(self, turn, slot, call): self.jobs.put((turn, slot, call))

    def worker(self):
        while True:
            turn, slot, call = self.jobs.get()
            try: self.answers.put((turn, slot, True, call()))
            except Refused as e: self.answers.put((turn, slot, False, str(e)))
            except Exception as e: self.answers.put((turn, slot, False, TEXT['notread'] % (getattr(e, 'strerror', None) or e)))

    def poll(self):
        try:
            while True:
                a = self.answers.get_nowait()
                if a[0] == 'line': self.say(a[1])
                elif a[0] == 'end': self.ended(a[1])
                elif a[0] == 'qemu': self.emulator_ended(a[1], a[2])
                else: a[1].answer(a[0], *a[2:])
        except queue.Empty:
            pass
        self.poller = self.root.after(60, self.poll)

    # ---- the window
    def menu(self):
        """the menu bar of the Mac: About in the application menu; elsewhere the window has none"""
        if self.root.tk.call('tk', 'windowingsystem') != 'aqua': return
        bar = tk.Menu(self.root)
        app = tk.Menu(bar, name='apple', tearoff=False)
        app.add_command(label=TEXT['about'] % NAME, command=self.about)
        bar.add_cascade(menu=app)
        self.root.configure(menu=bar)
        self.root.createcommand('tk::mac::Quit', self.close)

    def about(self):
        messagebox.showinfo(NAME, NAME, detail=TEXT['about.text'])

    def draw(self):
        root = self.root
        big, bold = ttk.Style(root), ('TkDefaultFont', 13, 'bold')
        big.configure('Kind.TRadiobutton', font=bold)
        root.columnconfigure(0, weight=1)
        root.rowconfigure(1, weight=1)
        top = ttk.Frame(root, padding=(16, 12, 16, 8))
        top.grid(row=0, column=0, sticky='ew')
        for i, k in enumerate(PAGES):
            top.columnconfigure(i, weight=1, uniform='kind')
            f = ttk.Frame(top, padding=4)
            f.grid(row=0, column=i, sticky='nsew', padx=4)
            ttk.Radiobutton(f, text=TEXT[k], value=k, variable=self.page, style='Kind.TRadiobutton', command=self.show_page).pack(anchor='w')
            ttk.Label(f, text=TEXT[k + '.what'], wraplength=350, justify='left').pack(anchor='w', pady=(4, 0))
        f = ttk.Frame(top, padding=4)
        f.grid(row=1, column=0, columnspan=len(PAGES), sticky='w', padx=4, pady=(6, 0))
        ttk.Label(f, text=TEXT['model']).pack(side='left')
        names = [m['name'] for m in A.MODELS.values()]
        self.models = ttk.Combobox(f, values=names, width=max(map(len, names)) + 4, state='readonly')
        self.models.current(list(A.MODELS).index(self.model))
        self.models.bind('<<ComboboxSelected>>', lambda _: self.choose_model(list(A.MODELS)[self.models.current()]))
        self.models.pack(side='left', padx=(6, 0))
        self.wraps = []                            # (label, the width of what stands beside it)
        self.pages = {k: self.scrolled(root) for k in PAGES}
        for k in PAGES: self.draw_page(k, self.pages[k][1])
        low = ttk.Frame(root, padding=(16, 8, 16, 12))
        low.grid(row=2, column=0, sticky='ew')
        low.columnconfigure(0, weight=1)
        self.targets = {}
        for k in PAGES:
            self.targets[k] = ttk.LabelFrame(low, text=TEXT['image'], padding=(10, 4, 10, 6))
            self.targets[k].columnconfigure(1, weight=1)
            self.draw_target(self.targets[k], k)
        self.summary = self.text(low, 200)
        self.summary.grid(row=1, column=0, sticky='w', pady=(6, 0))
        self.build_gadget = ttk.Button(low, text=TEXT['build'], command=self.build_or_stop, width=14)
        self.build_gadget.grid(row=1, column=1, sticky='ne', padx=(8, 0), pady=(6, 0))
        self.bar = ttk.Progressbar(low, mode='indeterminate')
        self.log = tk.Text(low, height=4, wrap='word', state='disabled', font='TkFixedFont', borderwidth=1, relief='solid')
        self.log.grid(row=3, column=0, columnspan=2, sticky='ew', pady=(6, 0))
        self.result = self.text(low, 40)
        self.result.grid(row=4, column=0, columnspan=2, sticky='w', pady=(6, 0))
        self.after = ttk.Frame(low)
        self.after.grid(row=5, column=0, columnspan=2, sticky='e', pady=(6, 0))
        self.show_gadget = ttk.Button(self.after, text=TEXT['show'], command=self.show_file)
        self.start_gadget = ttk.Button(self.after, text=TEXT['start'], command=self.start)
        self.show_gadget.pack(side='left', padx=4)
        self.start_gadget.pack(side='left')
        self.ready = True

    def text(self, parent, beside):
        """a text as wide as the window less beside"""
        l = ttk.Label(parent, wraplength=WIDTH - beside, justify='left')
        self.wraps.append((l, beside))
        return l

    def entry(self, parent, var):
        """a field for a path; without the cursor in it, it shows the path's end"""
        e = ttk.Entry(parent, textvariable=var)
        end = lambda *_: e.instate(['focus']) or e.after_idle(e.xview_moveto, 1)
        e.bind('<Configure>', end)
        var.trace_add('write', end)
        return e

    def wrap(self, width):
        for l, beside in self.wraps: l.configure(wraplength=max(200, width - beside))

    def scrolled(self, root):
        outer = ttk.Frame(root)
        c = tk.Canvas(outer, highlightthickness=0, borderwidth=0, width=WIDTH, height=400, background=ttk.Style(root).lookup('TFrame', 'background') or root['background'])
        bar = ttk.Scrollbar(outer, orient='vertical', command=c.yview)
        c.configure(yscrollcommand=bar.set)
        bar.pack(side='right', fill='y')
        c.pack(side='left', fill='both', expand=True)
        f = ttk.Frame(c, padding=(16, 0, 16, 8))
        w = c.create_window(0, 0, window=f, anchor='nw')
        f.bind('<Configure>', lambda e: c.configure(scrollregion=(0, 0, e.width, e.height)))
        c.bind('<Configure>', lambda e: (c.itemconfigure(w, width=e.width), self.wrap(e.width)))

        def wheel(e):
            if f.winfo_height() > c.winfo_height(): c.yview_scroll(-1 if e.delta > 0 or e.num == 4 else 1, 'units')

        def pad(e):                                # Tk 9: two deltas in one number
            dy = root.tk.call('tk::PreciseScrollDeltas', e.delta)[1]
            if dy and f.winfo_height() > c.winfo_height(): c.yview_moveto(c.yview()[0] - float(dy) / f.winfo_height())
        c.configure(yscrollincrement=20)
        outer.bind('<Enter>', lambda _: self.wheels(wheel, pad))
        return outer, f

    def wheels(self, wheel, pad):
        for ev in ('<MouseWheel>', '<Button-4>', '<Button-5>'): self.root.bind_all(ev, wheel)
        if tk.TkVersion >= 9: self.root.bind_all('<TouchpadScroll>', pad)

    def group(self, page, title):
        f = ttk.LabelFrame(page, text=title, padding=(10, 4, 10, 6))
        f.pack(fill='x', pady=(8, 0))
        f.columnconfigure(1, weight=1)
        return f

    def draw_page(self, kind, page):
        for title, keys in PAGES[kind][0]:
            f = self.group(page, TEXT[title])
            if title == 'partitions':
                ttk.Checkbutton(f, text=TEXT['also'] % ', '.join(CD.SYSTEMS[k][1] for k in BASE), variable=self.also).grid(row=0, column=1, columnspan=2, sticky='w')
            for k in keys: self.draw_field(f, k)
            if title == 'source' and kind == 'drive': self.sizes.draw(self.group(page, TEXT['size']))
            if title == 'emulator' and kind == 'cd':
                i = f.grid_size()[1]
                ttk.Label(f, text=TEXT['empty'], width=21).grid(row=i, column=0, sticky='w', pady=(6, 0))
                ttk.Entry(f, textvariable=self.disk_mb, width=7).grid(row=i, column=1, sticky='w', pady=(6, 0))
            if title == ('partitions' if kind == 'cd' else 'source'): self.draw_kicks(self.group(page, TEXT['kickstarts']))

    def draw_field(self, f, key):
        title, way, _, hint, _ = self.fields[key]
        slot, i = self.slots[key], f.grid_size()[1]
        ttk.Label(f, text=title, width=21).grid(row=i, column=0, sticky='w', pady=(6, 0))
        e = self.entry(f, slot.var)
        e.grid(row=i, column=1, sticky='ew', pady=(6, 0))
        g = ttk.Frame(f)
        g.grid(row=i, column=2, sticky='e', padx=(6, 0), pady=(6, 0))
        if way != 'folder': ttk.Button(g, text=TEXT['file'], width=8, command=lambda: self.choose(key, 'file')).pack(side='left')
        if way != 'file': ttk.Button(g, text=TEXT['folder'], width=8, command=lambda: self.choose(key, 'folder')).pack(side='left')
        text = self.text(f, 260)
        text.grid(row=i + 1, column=1, columnspan=2, sticky='w')

        def show():
            if slot.state == 'empty': text.configure(text=hint(), foreground=HINT)
            else:                                  # the path stands in the field already
                said = slot.text.replace(slot.value(), os.path.basename(slot.value()) or slot.value())
                text.configure(text=said[:1].upper() + said[1:], foreground={'ok': NOTE if 'Note:' in slot.text else GOOD, 'bad': BAD}.get(slot.state, HINT))
        slot.shown.append(show)

    def draw_kicks(self, f):
        f.columnconfigure(0, weight=1)
        f.columnconfigure(1, weight=0)
        t = ttk.Treeview(f, columns=('to', 'what'), height=3, selectmode='extended')
        for c, h, w in (('#0', TEXT['column.file'], 230), ('to', TEXT['column.name'], 160), ('what', TEXT['column.what'], 330)):
            t.heading(c, text=h, anchor='w')
            t.column(c, width=w, stretch=c == 'what')
        t.grid(row=0, column=0, sticky='ew')
        g = ttk.Frame(f)
        g.grid(row=0, column=1, sticky='n', padx=(6, 0))
        remove = lambda: self.kick_remove(sorted({self.kicks.paths[int(i.split(':')[0])] for i in t.selection()}))
        for text, call in ((TEXT['files'], self.kick_files), (TEXT['folder'], self.kick_folder), (TEXT['remove'], remove)): ttk.Button(g, text=text, width=8, command=call).pack()
        ttk.Checkbutton(f, text=TEXT['unknown'], variable=self.kicks.unknown).grid(row=1, column=0, sticky='w', pady=(4, 0))
        text = self.text(f, 70)
        text.grid(row=2, column=0, columnspan=2, sticky='w')
        def show():
            t.delete(*t.get_children())
            of = lambda p: next((i for i, q in enumerate(self.kicks.paths) if p == q or p.startswith((q + os.sep, q + ': '))), 0)
            rows = [(of(i.path), i.path, i.name or '-', i.text) for i in self.kicks.items] if self.kicks.state == 'ok' else [(n, p, '', '') for n, p in enumerate(self.kicks.paths)]
            for n, (k, p, name, what) in enumerate(rows): t.insert('', 'end', iid='%d:%d' % (k, n), text=os.path.basename(p), values=(name, what))
            t.configure(height=min(max(len(rows), 2), 8))
            left = [i for i in self.kicks.items if not i.name]
            if left and self.kicks.state == 'ok':
                text.configure(text=TEXT['notcopied'] % '; '.join('%s (%s)' % (os.path.basename(i.path), i.text.removesuffix('; not copied')) for i in left), foreground=NOTE)
            else: text.configure(text=self.kicks.text if self.kicks.state == 'bad' else TEXT['takes.kickstarts'], foreground=BAD if self.kicks.state == 'bad' else HINT)
        self.kicks.shown.append(show)

    def draw_target(self, f, kind):
        ttk.Label(f, text=TEXT['drawer'], width=8).grid(row=0, column=0, sticky='w', pady=(4, 0))
        self.entry(f, self.to[kind]).grid(row=0, column=1, sticky='ew', pady=(4, 0))
        ttk.Button(f, text=TEXT['folder'], width=8, command=lambda: self.choose_target(kind)).grid(row=0, column=2, padx=(6, 0), pady=(4, 0))
        ttk.Label(f, text=TEXT['name']).grid(row=1, column=0, sticky='w', pady=(6, 0))
        g = ttk.Frame(f)
        g.grid(row=1, column=1, columnspan=2, sticky='ew', pady=(6, 0))
        g.columnconfigure(0, weight=1)
        ttk.Entry(g, textvariable=self.name[kind]).grid(row=0, column=0, sticky='ew')
        g = ttk.Frame(f)
        g.grid(row=2, column=1, columnspan=2, sticky='w', pady=(6, 0))
        ttk.Label(g, text=TEXT['id']).pack(side='left')
        ttk.Combobox(g, textvariable=self.scsi_id[kind], values=A.SCSI_IDS, width=3, state='readonly').pack(side='left', padx=(4, 14))
        if kind == 'drive':
            ttk.Label(g, text=TEXT['format']).pack(side='left')
            c = ttk.Combobox(g, values=[FORMATS[e] for e in formats.ENDINGS], width=20, state='readonly')
            c.pack(side='left', padx=(4, 0))
            c.bind('<<ComboboxSelected>>', lambda _: self.ending.set(formats.ENDINGS[c.current()]))
            c.current(formats.ENDINGS.index(self.ending.get()))

    def show_page(self):
        for k, (outer, _) in self.pages.items():
            if k == self.page.get():
                outer.grid(row=1, column=0, sticky='nsew')
                self.targets[k].grid(row=0, column=0, columnspan=2, sticky='ew')
            else:
                outer.grid_forget()
                self.targets[k].grid_forget()
        self.result.configure(text='')
        self.changed()

    # ---- what is chosen
    def folder_of(self, key):
        """the folder a dialog opens in: that of the field's own path, else of the last one chosen"""
        for p in (self.slots[key].value() if key in self.slots else '', self.saved.get('last', '')):
            if p and os.path.exists(p): return p if os.path.isdir(p) else os.path.dirname(p)
        return os.path.expanduser('~')

    def choose_model(self, key):
        """the model decides the Mac ROM accepted, the qemu machine and --mac"""
        self.model = key
        for k in EMULATOR: self.slots[k].changed()

    def choose(self, key, way):
        p = getattr(self.ask, way)(self.slots[key].title, self.folder_of(key))
        if p:
            self.saved['last'] = p
            self.slots[key].var.set(p)

    def kick_files(self): self.kick_add(self.ask.files(TEXT['kickstarts'], self.folder_of('')))

    def kick_folder(self):
        p = self.ask.folder(TEXT['kickstarts'], self.folder_of(''))
        self.kick_add([p] if p else [])

    def kick_add(self, paths):
        new = [p for p in paths or () if p not in self.kicks.paths]
        if new:
            self.saved['last'] = new[-1]
            self.kicks.paths += new
            self.kicks.changed()

    def kick_remove(self, paths):
        self.kicks.paths = [p for p in self.kicks.paths if p not in paths]
        self.kicks.items = []
        self.kicks.changed()

    def choose_target(self, kind):
        p = self.ask.folder(TEXT['image'], self.to[kind].get() if os.path.isdir(self.to[kind].get()) else self.folder_of(''))
        if p: self.to[kind].set(p)

    def name_id(self, kind):
        """the SCSI ID in the name as a BlueSCSI reads it (HDx, CDx); a name without one becomes the tool's"""
        n, i = self.name[kind].get(), self.scsi_id[kind].get()
        if kind == 'cd': self.name[kind].set(re.sub(r'^(CD)\d', r'\g<1>%d' % i, n) if re.match(r'CD\d', n) else CD.ISO_TEXT % i)
        else: self.name[kind].set(re.sub(r'^(HD)\d', r'\g<1>%d' % i, n) if re.match(r'HD\d', n) else A.image_name(i, self.ending.get()))

    def name_ending(self):
        n, e = self.name['drive'].get(), self.ending.get()
        old = next((x for x in reversed(formats.ENDINGS) if n.lower().endswith(x)), '')
        self.name['drive'].set((n[:-len(old)] if old else n) + e)

    # ---- the size, the destination and what is missing
    def changed(self):
        """the summary is made again: from the fields at once what is missing, then from the tool the size and the room for it"""
        if not self.ready: return
        kind = self.page.get()
        self.planned += 1
        self.plan = None
        if not self.child: self.gadgets()
        keys, needed = [k for _, ks in PAGES[kind][0] for k in ks], PAGES[kind][1]
        slots = [self.slots[k] for k in keys] + [self.kicks]
        slots = [s for s in slots if s.key not in EMULATOR]        # they are for Start in QEMU
        bad = [s.title for s in slots if s.state == 'bad']
        missing = [self.slots[k].title for k in needed if self.slots[k].state == 'empty'] + [label(TEXT[n]) for n, v in (('drawer', self.to[kind]), ('name', self.name[kind])) if not v.get().strip()]
        if bad: return self.sum_up(TEXT['bad'] % ', '.join(bad), BAD)
        if kind == 'drive' and not missing and self.sizes.error: return self.sum_up(self.sizes.error, BAD)
        if kind == 'drive' and not missing and self.sizes.why: return self.sum_up(TEXT['bad'] % self.sizes.why, BAD)
        if missing: return self.sum_up(TEXT['missing'] % ', '.join(missing), NOTE)
        if any(s.state == 'reading' for s in slots) or kind == 'drive' and not self.sizes.parts: return self.sum_up(TEXT['reading'], HINT)
        self.sum_up(TEXT['measuring'], HINT)
        to, name, v = self.to[kind].get().strip(), self.name[kind].get().strip(), {k: self.slots[k].value() for k in keys}
        pt, drive, first = self.sizes.chosen() if kind == 'drive' else (None, 0, 0)
        items, kicks, also = self.kicks.items if self.kicks.value() else [], self.kicks.value(), self.also.get()

        def plan():
            if not os.path.isdir(to): raise Refused(TEXT['nodrawer'] % to)
            if os.path.basename(name) != name: raise Refused(TEXT['notaname'] % name)
            out = os.path.join(to, name)
            out = CD.target(out) if kind == 'cd' else A.target(out)
            read = [p for k, p in v.items() if p and k != 'qemu'] + kicks
            hosttool.not_an_input(out, read)
            base = None
            if kind == 'cd':
                base, _, args = CD.installer_base(v['cd.base'])
                systems = [k for k in CD.SYSTEMS if (also and k == base) or v.get(k)]
                mb = CD.size(systems, dict({k: v[k] for k in systems if k != base}, **({} if os.path.isdir(v['cd.base']) else {base: v['cd.base']})), items)
                base = args + ['--systems', ','.join(systems)]
                free = hosttool.room(out, mb << 20)
            else:
                layout.check(pt, drive, first)
                mb, free = drive, hosttool.room(out, A.needs(pt, first))
            return out, mb, free, base
        self.work(self.planned, self, plan)

    def answer(self, turn, ok, got):
        """plan's answer (work)"""
        if turn != self.planned: return
        if not ok: return self.sum_up(got, BAD)
        self.plan = got
        out, mb, free, _ = got
        self.sum_up(TEXT['plan'] % (out, mb, TEXT['before'] if formats.packed(out) else '', free >> 20, TEXT['exists'] if os.path.exists(out) else ''), '')

    def sum_up(self, text, colour):
        if not self.child: self.summary.configure(text=text, foreground=colour or '')
        self.gadgets()

    def gadgets(self):
        self.build_gadget.configure(text=TEXT['stop'] if self.child else TEXT['build'], state='normal' if self.child and not self.stopping or self.plan and not self.child else 'disabled')
        there = not self.child and self.plan and os.path.isfile(self.plan[0])
        self.show_gadget.configure(state='normal' if there else 'disabled')
        q = there and not formats.packed(self.plan[0]) and all(self.slots[k].state == 'ok' for k in EMULATOR) and not self.emulator
        self.start_gadget.configure(state='normal' if q else 'disabled')

    # ---- the build
    def command(self, out):
        """the tool's command line for the fields as they are"""
        kind, v = self.page.get(), {k: s.value() for k, s in self.slots.items()}
        kicks = (['--kickstarts'] + self.kicks.value() if self.kicks.value() else []) + (['--unknown-kickstarts'] if self.kicks.unknown.get() else [])
        opt = lambda o, k: [o, v[k]] if v[k] else []
        if kind == 'cd':
            return ([os.path.join(BOOT, 'mkcd.py'), '--make-parts', '--out', out, '--ks', v['cd.kickstart'], '--p96', v['cd.p96'], '--archives', v['archives']] + self.plan[3]
                    + [a for k in CARRIED for a in opt('--' + k, k)] + kicks)
        pt, drive, _ = self.sizes.chosen()
        return ([os.path.join(HERE, 'aosmac.py'), 'build', '--make-parts', '--to', out, '--mac', self.model, '--hdf', v['hd.base'], '--size', str(drive),
                 '--workbench', str(pt[0].mb), '--work', str(pt[1].mb if len(pt) > 1 else 0)] + opt('--kickstart', 'hd.kickstart') + opt('--p96', 'hd.p96') + kicks)

    def build_or_stop(self):
        self.stop() if self.child else self.build()

    def build(self):
        out = self.plan[0]
        if os.path.exists(out) and not self.ask.confirm(self.root, TEXT['build'], TEXT['ask.replace'] % out, TEXT['replace']): return
        self.save()
        self.built, self.stopping, self.said = (self.page.get(), out, self.plan[1]), False, []
        self.log.configure(state='normal'); self.log.delete('1.0', 'end'); self.log.configure(state='disabled')
        self.result.configure(text='')
        flags = {'start_new_session': True} if os.name == 'posix' else {}
        try:
            self.child = subprocess.Popen([sys.executable, '-I', '-u'] + self.command(out), stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                          text=True, encoding='utf-8', errors='replace', env=dict(os.environ, PYTHONIOENCODING='utf-8'), **flags)
        except OSError as e:
            return self.outcome(TEXT['nostart'] % (sys.executable, e.strerror), BAD)
        threading.Thread(target=self.reader, args=(self.child,), daemon=True).start()
        self.bar.grid(row=2, column=0, columnspan=2, sticky='ew', pady=(6, 0))
        self.bar.start(20)
        self.summary.configure(text=TEXT['building'] % out, foreground='')
        self.gadgets()

    def reader(self, p):
        for l in p.stdout: self.answers.put(('line', l))
        self.answers.put(('end', p.wait()))

    def say(self, text):
        self.said.append(text.rstrip('\n'))
        self.log.configure(state='normal')
        self.log.insert('end', text)
        self.log.see('end')
        self.log.configure(state='disabled')

    def signal(self, sig):
        try:
            if os.name == 'posix': os.killpg(self.child.pid, sig)
            else: self.child.terminate()
        except (OSError, AttributeError): pass

    def stop(self):
        if not self.child or self.stopping: return
        self.stopping = True
        self.summary.configure(text=TEXT['ending'] % self.built[1])
        self.gadgets()
        self.signal(signal.SIGTERM)
        p = self.child
        self.root.after(STOP_S * 1000, lambda: self.child is p and p.poll() is None and self.signal(getattr(signal, 'SIGKILL', signal.SIGTERM)))

    def ended(self, status):
        self.child = None
        self.bar.stop()
        self.bar.grid_forget()
        kind, out, mb = self.built
        if status == 0:
            mb = -(-os.path.getsize(out) >> 20)
            lines = [TEXT['written'] % (out, mb)]
            lines += CD.use(out, mb) if kind == 'cd' else A.use(out)
            self.outcome('\n'.join(lines), GOOD)
        elif self.stopping: self.outcome(TEXT['ended'] % out, NOTE)
        else: self.outcome(next((l for l in reversed(self.said) if l.strip()), TEXT['failed'] % (out, status)), BAD)
        self.stopping = False
        self.changed()

    def outcome(self, text, colour):
        self.result.configure(text=text, foreground=colour)
        self.gadgets()

    # ---- after it
    def show_file(self):
        p = self.plan[0]
        cmd = {'darwin': ['open', '-R', p], 'win32': ['explorer', '/select,', p]}.get(sys.platform, ['xdg-open', os.path.dirname(p)])
        try: subprocess.Popen(cmd, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        except OSError as e: self.outcome(TEXT['notshown'] % (os.path.dirname(p), e.strerror), BAD)

    def start(self):
        """the image, or the CD with its empty hard drive, in qemu"""
        p, cd = self.plan[0], self.page.get() == 'cd'
        try:
            try: mb = int(self.disk_mb.get())
            except ValueError: raise Refused(TEXT['notmb'] % self.disk_mb.get())
            rom, qemu, script = self.slots['macrom'].value(), self.slots['qemu'].value(), A.script_name(p)
            text = A.script_text(A.qemu_args(self.model, rom, A.disk_name(p) if cd else p, p if cd else None, qemu))
            if os.path.exists(script):
                with open(script, encoding='utf-8', errors='replace', newline='') as f: same = f.read() == text
                if not same and not self.ask.confirm(self.root, TEXT['start'], TEXT['ask.script'] % script, TEXT['replace']): return
            args, script, notes = A.qemu_files(rom, None if cd else p, p if cd else None, mb, qemu, model=self.model)
            self.emulator = subprocess.Popen(args, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors='replace')
        except (Refused, OSError) as e:
            return self.outcome(str(e) if isinstance(e, Refused) else TEXT['nostart'] % (self.slots['qemu'].value(), e.strerror), BAD)
        q = self.emulator
        threading.Thread(target=lambda: self.answers.put(('qemu', q.stdout.read(), q.wait())), daemon=True).start()
        self.save()
        self.say('%s\n' % A.qemu_command(args))
        self.outcome('\n'.join([TEXT['started'] % script] + notes), GOOD)

    def emulator_ended(self, text, status):
        self.emulator = None
        if status: self.outcome(TEXT['notrunning'] % (status, text.strip()[-600:] or TEXT['nomessage']), BAD)
        self.gadgets()

    def close(self):
        if self.child:
            if not self.ask.confirm(self.root, TEXT['quit'], TEXT['ask.end'], TEXT['end']): return
            self.stop()
            if self.child:
                try: self.child.wait(STOP_S)
                except subprocess.TimeoutExpired: self.signal(getattr(signal, 'SIGKILL', signal.SIGTERM))
        self.save()
        self.root.after_cancel(self.poller)
        self.root.destroy()


def name_process():
    """NAME in the menu bar of the Mac in the place of the Python program's: Cocoa takes the name from the main bundle's CFBundleName"""
    if sys.platform != 'darwin': return
    import ctypes, ctypes.util
    try:
        objc = ctypes.CDLL(ctypes.util.find_library('objc'))
        ctypes.CDLL(ctypes.util.find_library('Foundation'))
        for f in (objc.objc_getClass, objc.sel_registerName): f.restype, f.argtypes = ctypes.c_void_p, [ctypes.c_char_p]

        def send(to, what, *args):
            f = ctypes.CFUNCTYPE(ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p, *[ctypes.c_char_p if isinstance(a, bytes) else ctypes.c_void_p for a in args])(('objc_msgSend', objc))
            return f(to, objc.sel_registerName(what), *args)
        text = lambda b: send(objc.objc_getClass(b'NSString'), b'stringWithUTF8String:', b)
        info = send(send(objc.objc_getClass(b'NSBundle'), b'mainBundle'), b'infoDictionary')
        if info: send(info, b'setObject:forKey:', text(NAME.encode()), text(b'CFBundleName'))
    except (OSError, AttributeError): pass


def main():
    if len(sys.argv) > 1:
        print(__doc__)
        return 0 if sys.argv[1] in ('-h', '--help') else 2
    name_process()
    try: root = tk.Tk(className=NAME)
    except tk.TclError as e: sys.exit('Not opened: the window (%s)' % e)
    w = Window(root)
    signal.signal(signal.SIGTERM, lambda *_: root.after(0, w.close))
    root.minsize(root.winfo_reqwidth(), 560)
    root.maxsize(root.winfo_screenwidth(), root.winfo_screenheight() - 100)     # the menu bar and the title; the fields scroll
    root.mainloop()
    return 0


if __name__ == '__main__':
    sys.exit(main())
