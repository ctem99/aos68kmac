#!/usr/bin/env python3
"""aosmac68k: the window of the image tools: an install CD (../boot/mkcd.py), a hard disk image for a BlueSCSI and one for qemu
(aosmac.py), from the user's own files. aosmac/README.md "aosmac68k, the window".

usage: python3 aosmac/aosmac68k.py

It needs a Python with tkinter and amitools 0.10; started with another one it starts itself again under one that has both, or says in one
line what is missing. What a file is and whether it is taken, the size, the names and what is done with an image come from the two tools'
functions (PAGES below names them per field); the build is the tool's own command in a process beside the window, ended by SIGTERM, which
the tool answers by removing what it began (hosttool.py run). Nothing is written to a disk device: the images are files.
The paths are kept in settings_file()."""
import importlib.util, json, os, queue, shutil, signal, subprocess, sys, threading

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
from tkinter import filedialog, messagebox, ttk
import aosmac as A
import formats, hosttool, kickstarts, mkcd as CD
from hosttool import Refused

NAME = 'aosmac68k'
ABOUT = 'Install CDs and hard drive images of AmigaOS for the 68k Macintosh, from your own files.'
GOOD, BAD, NOTE, HINT = '#2e8b57', '#d0342c', '#b36b00', '#808080'
WIDTH = 790                                        # of the window at first, in points
STOP_S = 20                                        # a tool that has not ended so long after SIGTERM is killed


def settings_file():
    if os.environ.get('AOSMAC_SETTINGS'): return os.environ['AOSMAC_SETTINGS']
    base = {'darwin': '~/Library/Application Support', 'win32': os.environ.get('APPDATA', '~')}.get(sys.platform, os.environ.get('XDG_CONFIG_HOME', '~/.config'))
    return os.path.join(os.path.expanduser(base), NAME, 'window.json')


# ---- the fields: per key its title, what it is for, how it is chosen (file, folder or both), the tool's function that says what the
# file is or refuses it, and the path it has before one is chosen (used when it exists)
def cd_system(key):
    return lambda p: CD.system(p, CD.SYSTEMS[key][1])[0]


def cd_workbench(p):
    return CD.workbench_adfs(p) if os.path.isdir(p) else cd_system('wb31')(p)


def p96_text(p):
    return 'Picasso96 2.0, %d files taken' % len(A.picasso96(p))


FIELDS = {
    'cd.kickstart': ('Kickstart 3.1', 'The ROM image that the CD starts from: 40.068 of the A1200 or A4000, or 40.063.', 'file', CD.kickstart, os.path.join(BOOT, 'cart', 'ks.rom')),
    'cd.workbench': ('Workbench 3.1', 'The folder with its six disks (ADF files), or the image of an installed volume. The CD itself runs on it.', 'both', cd_workbench, None),
    'p96': ('Picasso96 2.0', 'Its Aminet archive, or the folder of its files: the screen modes of the Mac\'s own display.', 'both', p96_text,
            A.module('p96_install', os.path.join(BOOT, 'p96', 'install.py')).P96),
    'os39retail': ('OS 3.9', 'The image of an installed volume.', 'file', cd_system('os39retail'), None),
    'advsp': ('ClassicWB ADVSP', 'The image of a volume that ClassicWB\'s own installer has set up.', 'file', cd_system('advsp'), None),
    'os39': ('ClassicWB OS 3.9', 'The image of a volume that ClassicWB\'s own installer has set up.', 'file', cd_system('os39'), None),
    'archives': ('Archives of the additions', 'The folder with %s from Aminet.' % ', '.join(n for _, n in CD.ARCHIVES), 'folder', CD.archives, CD.ARCHIVES_AT),
    'hd.kickstart': ('Kickstart 3.1', 'The ROM image that the drive starts from: 40.063 of the A500, A600 and A2000. Without it, the free AROS ROM is used.', 'file',
                     lambda p: A.kickstart(p)[1], None),
    'hd.workbench': ('Workbench 3.1', 'The image of an installed volume (one partition, .hdf). It is copied, not changed.', 'file', A.workbench, None),
    'macrom': ('Mac ROM', 'The ROM image of a Quadra 800, 1 MB.', 'file', A.mac_rom, None),
    'qemu': ('QEMU', 'The program %s, version 11.1.2 with the project\'s patch (aosmac/README.md "qemu").' % A.QEMU, 'file', A.qemu_version, A.find_qemu() or ''),
}

# ---- the three kinds of image: title, what it is, its groups of fields (heading, needed, keys)
PAGES = {
    'cd': ('Install CD', 'Starts the Mac and installs AmigaOS on its hard drives. The ISO file is burned, or used from the card of a BlueSCSI.',
           [('Needed', True, ['cd.kickstart', 'cd.workbench', 'p96', 'archives']), ('Further systems on the CD (optional)', False, ['os39retail', 'advsp', 'os39'])]),
    'bluescsi': ('BlueSCSI hard drive', 'A drive with AmigaOS as a file for the SD card of a BlueSCSI. The Mac starts from it without an installation.',
                 [('Needed', True, ['hd.workbench']), ('Optional', False, ['hd.kickstart', 'p96'])]),
    'qemu': ('QEMU hard drive', 'The same drive for the emulator QEMU on this computer, with the command that starts it.',
             [('Needed', True, ['hd.workbench', 'macrom', 'qemu']), ('Optional', False, ['hd.kickstart', 'p96'])]),
}
TRY = ('To try the CD in QEMU (optional)', False, ['macrom', 'qemu'])
FORMATS = {'.hda': '.hda (BlueSCSI, QEMU)', '.img': '.img (raw image, the same bytes)', '.img.gz': '.img.gz (compressed)', '.img.zip': '.img.zip (compressed)',
           '.img.xz': '.img.xz (compressed)'}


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
        no = ttk.Button(g, text='Cancel', command=d.destroy, default='active')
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
        self.put('reading' if self.value() else 'empty', 'Being read')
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
        self.win.changed()


class Kicks(Slot):
    """the Kickstart files for DEVS:Kickstarts: a list, checked together (an .RTB file belongs to a Kickstart beside it)"""

    def __init__(self, win, paths, unknown):
        self.paths, self.items = list(paths), []
        self.unknown = tk.BooleanVar(win.root, unknown)
        super().__init__(win, 'kicks', 'Kickstarts', None)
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
        self.page = tk.StringVar(root, s.get('page') if s.get('page') in PAGES else 'cd')
        self.slots = {}
        for k, (title, _, _, check, first) in FIELDS.items():
            p = s['paths'].get(k)
            self.slots[k] = Slot(self, k, title, check, p if p is not None else first if first and os.path.exists(first) else '')
        self.kicks = Kicks(self, s.get('kicks', []), bool(s.get('unknown')))
        self.wb31 = tk.BooleanVar(root, s.get('wb31', True))
        self.scsi_id = tk.IntVar(root, s.get('scsi_id', A.BOOT_ID))
        self.disk_mb = tk.StringVar(root, str(s.get('disk_mb', A.DISK_MB)))
        self.to = {k: tk.StringVar(root, s.get('to', {}).get(k, '')) for k in PAGES}
        self.name = {k: tk.StringVar(root, s.get('name', {}).get(k) or self.default_name(k)) for k in PAGES}
        self.ending = {k: tk.StringVar(root, next((e for e in reversed(A.formats.ENDINGS) if self.name[k].get().endswith(e)), '.hda')) for k in ('bluescsi', 'qemu')}
        self.draw()
        for v in [self.wb31, *self.to.values(), *self.name.values()]: v.trace_add('write', lambda *_: self.changed())
        self.scsi_id.trace_add('write', lambda *_: self.rename('bluescsi'))
        for k, v in self.ending.items(): v.trace_add('write', lambda *_, k=k: self.rename(k))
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
        d = dict(page=self.page.get(), paths={k: s.value() for k, s in self.slots.items()}, kicks=self.kicks.paths, unknown=self.kicks.unknown.get(), wb31=self.wb31.get(),
                 scsi_id=self.scsi_id.get(), disk_mb=mb, to={k: v.get() for k, v in self.to.items()}, name={k: v.get() for k, v in self.name.items()})
        p = settings_file()
        try:
            os.makedirs(os.path.dirname(p), exist_ok=True)
            with open(p + '.new', 'w', encoding='utf-8') as f: json.dump(d, f, indent=1)
            os.replace(p + '.new', p)
        except OSError as e:
            self.say('Not kept: the paths (%s: %s)\n' % (p, e.strerror))

    # ---- the tools' functions, one at a time beside the window (a volume image takes up to a second)
    def work(self, turn, slot, call): self.jobs.put((turn, slot, call))

    def worker(self):
        while True:
            turn, slot, call = self.jobs.get()
            try: self.answers.put((turn, slot, True, call()))
            except Refused as e: self.answers.put((turn, slot, False, str(e)))
            except Exception as e: self.answers.put((turn, slot, False, 'Not read: %s' % (e or type(e).__name__)))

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
        app.add_command(label='About %s' % NAME, command=self.about)
        bar.add_cascade(menu=app)
        self.root.configure(menu=bar)
        self.root.createcommand('tk::mac::Quit', self.close)

    def about(self):
        messagebox.showinfo(NAME, NAME, detail=ABOUT)

    def draw(self):
        root = self.root
        big, bold = ttk.Style(root), ('TkDefaultFont', 13, 'bold')
        big.configure('Kind.TRadiobutton', font=bold)
        root.columnconfigure(0, weight=1)
        root.rowconfigure(1, weight=1)
        top = ttk.Frame(root, padding=(16, 12, 16, 8))
        top.grid(row=0, column=0, sticky='ew')
        for i, (k, (title, text, _)) in enumerate(PAGES.items()):
            top.columnconfigure(i, weight=1, uniform='kind')
            f = ttk.Frame(top, padding=4)
            f.grid(row=0, column=i, sticky='nsew', padx=4)
            ttk.Radiobutton(f, text=title, value=k, variable=self.page, style='Kind.TRadiobutton', command=self.show_page).pack(anchor='w')
            ttk.Label(f, text=text, wraplength=235, justify='left').pack(anchor='w', pady=(4, 0))
        self.wraps = []                            # (label, the width of what stands beside it)
        self.pages = {k: self.scrolled(root) for k in PAGES}
        for k in PAGES: self.draw_page(k, self.pages[k][1])
        low = ttk.Frame(root, padding=(16, 8, 16, 12))
        low.grid(row=2, column=0, sticky='ew')
        low.columnconfigure(0, weight=1)
        self.targets = {}
        for k in PAGES:
            self.targets[k] = ttk.LabelFrame(low, text='The image file', padding=(10, 4, 10, 6))
            self.targets[k].columnconfigure(1, weight=1)
            self.draw_target(self.targets[k], k)
        self.summary = self.text(low, 200)
        self.summary.grid(row=1, column=0, sticky='w', pady=(6, 0))
        self.build_gadget = ttk.Button(low, text='Build', command=self.build_or_stop, width=14)
        self.build_gadget.grid(row=1, column=1, sticky='ne', padx=(8, 0), pady=(6, 0))
        self.bar = ttk.Progressbar(low, mode='indeterminate')
        self.log = tk.Text(low, height=5, wrap='word', state='disabled', font='TkFixedFont', borderwidth=1, relief='solid')
        self.log.grid(row=3, column=0, columnspan=2, sticky='ew', pady=(6, 0))
        self.result = self.text(low, 40)
        self.result.grid(row=4, column=0, columnspan=2, sticky='w', pady=(6, 0))
        self.after = ttk.Frame(low)
        self.after.grid(row=5, column=0, columnspan=2, sticky='e', pady=(6, 0))
        self.show_gadget = ttk.Button(self.after, text='Show the File', command=self.show_file)
        self.start_gadget = ttk.Button(self.after, text='Start in QEMU', command=self.start)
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
        c = tk.Canvas(outer, highlightthickness=0, borderwidth=0, width=WIDTH, height=330, background=ttk.Style(root).lookup('TFrame', 'background') or root['background'])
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
        for title, needed, keys in PAGES[kind][2]:
            f = self.group(page, title)
            for k in keys: self.draw_field(f, k, needed)
            if kind == 'cd' and needed:
                i = f.grid_size()[1]
                ttk.Checkbutton(f, text='Workbench 3.1 is also a system that the CD installs', variable=self.wb31).grid(row=i, column=1, columnspan=3, sticky='w', pady=(4, 0))
        self.draw_kicks(self.group(page, 'Kickstarts for WHDLoad, into DEVS:Kickstarts (optional)'), kind)
        if kind == 'cd':
            f = self.group(page, TRY[0])
            for k in TRY[2]: self.draw_field(f, k, False)
            i = f.grid_size()[1]
            ttk.Label(f, text='Empty hard drive:').grid(row=i, column=0, sticky='w', pady=(6, 0))
            g = ttk.Frame(f)
            g.grid(row=i, column=1, columnspan=3, sticky='w', pady=(6, 0))
            ttk.Entry(g, textvariable=self.disk_mb, width=7).pack(side='left')
            ttk.Label(g, text='MB, made beside the CD image at the first start, to install on').pack(side='left', padx=6)

    def draw_field(self, f, key, needed):
        title, hint, way, _, _ = FIELDS[key]
        slot, i = self.slots[key], f.grid_size()[1]
        ttk.Label(f, text=title + ':', width=21).grid(row=i, column=0, sticky='w', pady=(6, 0))
        e = self.entry(f, slot.var)
        e.grid(row=i, column=1, sticky='ew', pady=(6, 0))
        g = ttk.Frame(f)
        g.grid(row=i, column=2, sticky='e', padx=(6, 0), pady=(6, 0))
        if way != 'folder': ttk.Button(g, text='File...', width=7, command=lambda: self.choose(key, 'file')).pack(side='left')
        if way != 'file': ttk.Button(g, text='Folder...', width=7, command=lambda: self.choose(key, 'folder')).pack(side='left')
        text = self.text(f, 260)
        text.grid(row=i + 1, column=1, columnspan=2, sticky='w')

        def show():
            if slot.state == 'empty': text.configure(text=hint, foreground=HINT)
            else:                                  # the path stands in the field already
                said = slot.text.replace(slot.value(), os.path.basename(slot.value()) or slot.value())
                text.configure(text=said[:1].upper() + said[1:], foreground={'ok': NOTE if 'Note:' in slot.text else GOOD, 'bad': BAD}.get(slot.state, HINT))
        slot.shown.append(show)

    def draw_kicks(self, f, kind):
        f.columnconfigure(0, weight=1)
        f.columnconfigure(1, weight=0)
        t = ttk.Treeview(f, columns=('to', 'what'), height=3, selectmode='extended')
        for c, h, w in (('#0', 'File', 230), ('to', 'In DEVS:Kickstarts', 160), ('what', 'What it is', 330)):
            t.heading(c, text=h, anchor='w')
            t.column(c, width=w, stretch=c == 'what')
        t.grid(row=0, column=0, sticky='ew')
        g = ttk.Frame(f)
        g.grid(row=0, column=1, sticky='n', padx=(6, 0))
        remove = lambda: self.kick_remove(sorted({self.kicks.paths[int(i.split(':')[0])] for i in t.selection()}))
        for text, call in (('Files...', self.kick_files), ('Folder...', self.kick_folder), ('Remove', remove)): ttk.Button(g, text=text, width=8, command=call).pack()
        ttk.Checkbutton(f, text='Kickstarts that are not known are copied too', variable=self.kicks.unknown).grid(row=1, column=0, sticky='w', pady=(4, 0))
        text = self.text(f, 70)
        text.grid(row=2, column=0, columnspan=2, sticky='w')
        hint = 'ROM images with their .RTB files; rom.key for encrypted ones; a folder or LhA archive of them, such as skick346.lha. ' + (
            'On the CD they are an addition that the installer offers for each system.' if kind == 'cd' else 'They go onto the drive.')

        def show():
            t.delete(*t.get_children())
            of = lambda p: next((i for i, q in enumerate(self.kicks.paths) if p == q or p.startswith((q + os.sep, q + ': '))), 0)
            rows = [(of(i.path), i.path, i.name or '-', i.text) for i in self.kicks.items] if self.kicks.state == 'ok' else [(n, p, '', '') for n, p in enumerate(self.kicks.paths)]
            for n, (k, p, name, what) in enumerate(rows): t.insert('', 'end', iid='%d:%d' % (k, n), text=os.path.basename(p), values=(name, what))
            t.configure(height=min(max(len(rows), 2), 8))
            left = [i for i in self.kicks.items if not i.name]
            if left and self.kicks.state == 'ok':
                text.configure(text='Not copied: %s' % '; '.join('%s (%s)' % (os.path.basename(i.path), i.text.removesuffix('; not copied')) for i in left), foreground=NOTE)
            else: text.configure(text=self.kicks.text if self.kicks.state == 'bad' else hint, foreground=BAD if self.kicks.state == 'bad' else HINT)
        self.kicks.shown.append(show)

    def draw_target(self, f, kind):
        ttk.Label(f, text='Folder:', width=8).grid(row=0, column=0, sticky='w', pady=(4, 0))
        self.entry(f, self.to[kind]).grid(row=0, column=1, sticky='ew', pady=(4, 0))
        ttk.Button(f, text='Folder...', width=8, command=lambda: self.choose_target(kind)).grid(row=0, column=2, padx=(6, 0), pady=(4, 0))
        ttk.Label(f, text='Name:').grid(row=1, column=0, sticky='w', pady=(6, 0))
        g = ttk.Frame(f)
        g.grid(row=1, column=1, columnspan=2, sticky='ew', pady=(6, 0))
        g.columnconfigure(0, weight=1)
        ttk.Entry(g, textvariable=self.name[kind]).grid(row=0, column=0, sticky='ew')
        hint = {'cd': 'On the card of a BlueSCSI the name begins with CD and the SCSI ID.', 'bluescsi': 'A folder on this computer, or the SD card itself: the file belongs in its root.',
                'qemu': 'The script that starts it is written beside it.'}[kind]
        if kind != 'cd':
            g = ttk.Frame(f)
            g.grid(row=2, column=1, columnspan=2, sticky='w', pady=(6, 0))
            if kind == 'bluescsi':
                ttk.Label(g, text='SCSI ID:').pack(side='left')
                ttk.Combobox(g, textvariable=self.scsi_id, values=A.SCSI_IDS, width=3, state='readonly').pack(side='left', padx=(4, 14))
            ttk.Label(g, text='Format:').pack(side='left')
            ends = [e for e in formats.ENDINGS if kind != 'qemu' or not formats.packed(e)]       # qemu reads a raw image
            c = ttk.Combobox(g, values=[FORMATS[e] for e in ends], width=32, state='readonly')
            c.pack(side='left', padx=(4, 0))
            c.bind('<<ComboboxSelected>>', lambda _: self.ending[kind].set(ends[c.current()]))
            c.current(ends.index(self.ending[kind].get()) if self.ending[kind].get() in ends else 0)
        t = self.text(f, 150)
        t.configure(text=hint, foreground=HINT)
        t.grid(row=3, column=1, columnspan=2, sticky='w')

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

    def choose(self, key, way):
        p = getattr(self.ask, way)(self.slots[key].title, self.folder_of(key))
        if p:
            self.saved['last'] = p
            self.slots[key].var.set(p)

    def kick_files(self): self.kick_add(self.ask.files('Kickstarts', self.folder_of('')))

    def kick_folder(self):
        p = self.ask.folder('Kickstarts', self.folder_of(''))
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
        p = self.ask.folder('Folder for the image', self.to[kind].get() if os.path.isdir(self.to[kind].get()) else self.folder_of(''))
        if p: self.to[kind].set(p)

    def default_name(self, kind):
        return CD.ISO_NAME if kind == 'cd' else A.image_name()

    def rename(self, kind):
        """the tool's name for the SCSI ID and the format chosen; in qemu the disk has ID 0"""
        self.name[kind].set(A.image_name(self.scsi_id.get() if kind == 'bluescsi' else A.BOOT_ID, self.ending[kind].get()))

    def systems(self):
        return [k for k in CD.SYSTEMS if (self.wb31.get() if k == 'wb31' else self.slots[k].value())]

    # ---- the size, the destination and what is missing
    def changed(self):
        """the summary is made again: from the fields at once what is missing, then from the tool the size and the room for it"""
        if not self.ready: return
        kind = self.page.get()
        self.planned += 1
        self.plan = None
        if not self.child: self.gadgets()
        keys = [(k, needed) for _, needed, ks in PAGES[kind][2] + ([TRY] if kind == 'cd' else []) for k in ks]
        slots = [(self.slots[k], n) for k, n in keys] + [(self.kicks, False)]
        bad = [s.title for s, _ in slots if s.state == 'bad']
        missing = [s.title for s, n in slots if n and s.state == 'empty']
        if not self.to[kind].get().strip(): missing.append('the folder for the image')
        if not self.name[kind].get().strip(): missing.append('the name of the image')
        if bad: return self.sum_up('Not accepted: %s (the reason stands below the field)' % ', '.join(bad), BAD)
        if missing: return self.sum_up('Missing: %s' % ', '.join(missing), NOTE)
        if any(s.state == 'reading' for s, _ in slots): return self.sum_up('The files are being read.', HINT)
        self.sum_up('The size is being worked out.', HINT)
        to, name, v = self.to[kind].get().strip(), self.name[kind].get().strip(), {k: self.slots[k].value() for k, _ in keys}
        systems, items, kicks = self.systems(), self.kicks.items if self.kicks.value() else [], self.kicks.value()

        def plan():
            if not os.path.isdir(to): raise Refused('Not found: %s (the folder for the image)' % to)
            if os.path.basename(name) != name: raise Refused('Not accepted: %s (the name of a file is taken, without a folder)' % name)
            if kind == 'qemu' and formats.packed(name): raise Refused('Not accepted: %s (QEMU does not read a compressed image)' % name)
            out = os.path.join(to, name)
            out = CD.target(out) if kind == 'cd' else A.target(out)
            read = [p for k, p in v.items() if p and k != 'qemu'] + kicks
            hosttool.not_an_input(out, read)
            if kind == 'cd':
                mb = CD.size(systems, dict({k: v[k] for k in systems if k != 'wb31'}, **({} if os.path.isdir(v['cd.workbench']) else {'wb31': v['cd.workbench']})), items)
            else: mb = A.size(v['hd.workbench'])
            free = hosttool.room(out, 0 if formats.packed(out) else mb << 20)
            return out, mb, free
        self.work(self.planned, self, plan)

    def answer(self, turn, ok, got):
        """plan's answer (work)"""
        if turn != self.planned: return
        if not ok: return self.sum_up(got, BAD)
        self.plan = got
        out, mb, free = got
        self.sum_up('%s\nAbout %d MB%s. Free there: %d MB.%s' % (out, mb, ' before the compression' if formats.packed(out) else '', free >> 20,
                                                              ' The file exists.' if os.path.exists(out) else ''), '')

    def sum_up(self, text, colour):
        if not self.child: self.summary.configure(text=text, foreground=colour or '')
        self.gadgets()

    def gadgets(self):
        self.build_gadget.configure(text='Stop' if self.child else 'Build', state='normal' if self.child and not self.stopping or self.plan and not self.child else 'disabled')
        there = not self.child and self.plan and os.path.isfile(self.plan[0])
        self.show_gadget.configure(state='normal' if there else 'disabled')
        q = there and self.page.get() != 'bluescsi' and all(self.slots[k].state == 'ok' for k in TRY[2]) and not self.emulator
        self.start_gadget.configure(state='normal' if q else 'disabled')

    # ---- the build
    def command(self, out):
        """the tool's command line for the fields as they are"""
        kind, v = self.page.get(), {k: s.value() for k, s in self.slots.items()}
        kicks = (['--kickstarts'] + self.kicks.value() if self.kicks.value() else []) + (['--unknown-kickstarts'] if self.kicks.unknown.get() else [])
        opt = lambda o, k: [o, v[k]] if v[k] else []
        if kind == 'cd':
            return [os.path.join(BOOT, 'mkcd.py'), '--make-parts', '--out', out, '--ks', v['cd.kickstart'], '--adfs' if os.path.isdir(v['cd.workbench']) else '--wb31', v['cd.workbench'],
                    '--p96', v['p96'], '--archives', v['archives'], '--systems', ','.join(self.systems())] + opt('--os39retail', 'os39retail') + opt('--advsp', 'advsp') + opt('--os39', 'os39') + kicks
        return ([os.path.join(HERE, 'aosmac.py'), 'build', '--make-parts', '--to', out, '--hdf', v['hd.workbench']] + opt('--kickstart', 'hd.kickstart') + opt('--p96', 'p96')
                + (['--mac-rom', v['macrom'], '--qemu', v['qemu'], '--script'] if kind == 'qemu' else []) + kicks)

    def build_or_stop(self):
        self.stop() if self.child else self.build()

    def build(self):
        out = self.plan[0]
        there = [p for p in (out, A.script_name(out) if self.page.get() == 'qemu' else None) if p and os.path.exists(p)]
        if there and not self.ask.confirm(self.root, 'File Exists', '%s\n\nReplaced when the new image is whole.' % '\n'.join(there), 'Replace'): return
        self.save()
        self.built, self.stopping, self.said = (self.page.get(), out, self.plan[1]), False, []
        self.log.configure(state='normal'); self.log.delete('1.0', 'end'); self.log.configure(state='disabled')
        self.result.configure(text='')
        flags = {'start_new_session': True} if os.name == 'posix' else {}
        try:
            self.child = subprocess.Popen([sys.executable, '-I', '-u'] + self.command(out), stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                          text=True, encoding='utf-8', errors='replace', env=dict(os.environ, PYTHONIOENCODING='utf-8'), **flags)
        except OSError as e:
            return self.outcome('Not started: the build (%s)' % e.strerror, BAD)
        threading.Thread(target=self.reader, args=(self.child,), daemon=True).start()
        self.bar.grid(row=2, column=0, columnspan=2, sticky='ew', pady=(6, 0))
        self.bar.start(20)
        self.summary.configure(text='Being built: %s' % out, foreground='')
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
        self.summary.configure(text='Being ended.')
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
            lines = ['Done: %s, %d MB.' % (out, mb)]
            if kind == 'cd': lines += CD.use(out, mb)
            elif kind == 'bluescsi': lines += A.use(out)
            else: lines += ['Started by Start in QEMU, by the script %s, or by the command above.' % A.script_name(out)]
            self.outcome('\n'.join(lines), GOOD)
        elif self.stopping: self.outcome('Ended before the image was whole. Nothing was written to %s.' % out, NOTE)
        else: self.outcome(next((l for l in reversed(self.said) if l.strip()), 'Not built (exit %d)' % status), BAD)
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
        except OSError as e: self.outcome('Not opened: %s (%s)' % (os.path.dirname(p), e.strerror), BAD)

    def start(self):
        """the image, or the CD with its empty hard drive, in qemu"""
        p, cd = self.plan[0], self.page.get() == 'cd'
        try:
            try: mb = int(self.disk_mb.get())
            except ValueError: raise Refused('Not accepted: "%s" MB for the empty hard drive (a whole number is taken)' % self.disk_mb.get())
            args, script, notes = A.qemu_files(self.slots['macrom'].value(), None if cd else p, p if cd else None, mb, self.slots['qemu'].value())
            self.emulator = subprocess.Popen(args, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors='replace')
        except (Refused, OSError) as e:
            return self.outcome(str(e) if isinstance(e, Refused) else 'Not started: QEMU (%s)' % e.strerror, BAD)
        q = self.emulator
        threading.Thread(target=lambda: self.answers.put(('qemu', q.stdout.read(), q.wait())), daemon=True).start()
        self.save()
        self.say('%s\n' % A.qemu_command(args))
        self.outcome('\n'.join(['Started in QEMU by the command above.', 'The command as a script: %s' % script] + notes), GOOD)

    def emulator_ended(self, text, status):
        self.emulator = None
        if status: self.outcome('Not kept running: QEMU (exit %d: %s)' % (status, text.strip()[-600:] or 'no message'), BAD)
        self.gadgets()

    def close(self):
        if self.child:
            if not self.ask.confirm(self.root, 'Build Not Finished', 'The image is not whole yet. Without the rest of the build no image is written.', 'End Build'): return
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
