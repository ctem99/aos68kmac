#!/usr/bin/env python3
"""aosmac68k: the window of the image tools: a preinstalled hard drive (../boot/mkdisk.py), as an image file or on a hard drive attached to this
computer, an installer CD (../boot/mkcd.py), both made from the user's own files, and the copy of a disk block by block (../boot/blockcopy.py).
aosmac/README.md "aosmac68k, the window".

usage: python3 aosmac/aosmac68k.py

It needs a Python with tkinter and amitools 0.10; started with another one it starts itself again under one that has both, or says in one
line what is missing. What a file is, what is on a volume image, the Macintosh models, the partitions with their sizes and additions, the names, the
hard drives that may be written to and what is done with an image come from the tools' functions (fields below names them per field), so what the
tools take later appears here by itself; every other text is in TEXT (LANGUAGE.md LR-10). A build or a copy is the tool's own command in a process
beside the window, ended by SIGTERM, which the tool answers by removing what it began (hosttool.py run). A hard drive is written to only by such a command, which
the window starts when the user has typed the drive's identifier into an empty field; the tool checks it again (hostdrives.py).
The paths and the partitions are kept in settings_file(), an identifier or a hard drive never."""
import importlib.util, json, os, queue, re, shutil, signal, struct, subprocess, sys, tempfile, threading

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
import blockcopy, formats, hostdrives, hosttool, kickstarts, layout, mkcd as CD, mkdisk as D, volumes
from hosttool import Refused

NAME = 'aosmac68k'
TEXT = {
    # the kinds of image: their entry and what it is
    'drive': 'Preinstalled Hard Drive', 'drive.what': 'Hard drive with partitions from volume images, for data and for the Mac, made on this computer',
    'cd': 'Installer CD', 'cd.what': 'ISO image with the installer and its Workbench partitions',
    # labels
    'model': 'Macintosh model:', 'source': 'Source', 'volumes': 'Volume images', 'emulator': 'QEMU', 'image': 'Image file',
    'kickstarts': 'DEVS:Kickstarts', 'kickstart': 'Kickstart:', 'p96': 'Picasso96:', 'archives': 'Additions, archives:',
    'macrom': 'Mac ROM:', 'program': 'QEMU program:', 'drawer': 'Drawer:', 'name': 'Name:', 'id': 'SCSI ID:', 'format': 'Format:', 'empty': 'Empty hard drive (MB):',
    'partitions': 'Partitions', 'drive.mb': 'Hard drive (MB):', 'compat': 'Compatibility: additions for this Mac (* recommended)',
    'column.boot': 'Boot', 'column.contents': 'Contents', 'column.volume': 'Name', 'column.size': 'Size (MB)',
    'unknown': 'Copy unknown Kickstarts', 'column.file': 'File', 'column.name': 'Name', 'column.what': 'Kickstart', 'column.volume.is': 'Volume', 'image.name': 'Name:',
    # where it goes
    'to.file': 'Image File', 'to.drive': 'Hard Drive', 'destination': 'Destination', 'copy.source': 'Source', 'copy.path': 'Image file:', 'identifier': 'Identifier:',
    'column.id': 'Identifier', 'column.bytes': 'Size', 'column.bus': 'Connection', 'column.volumes': 'Volumes',
    # gadgets and menu
    'file': 'File...', 'files': 'Files...', 'folder': 'Drawer...', 'remove': 'Remove', 'up': 'Up', 'down': 'Down', 'build': 'Build', 'stop': 'Stop', 'show': 'Show File', 'start': 'Start in QEMU',
    'new': 'New Partition', 'delete': 'Delete Partition', 'whole': 'Use Entire Drive', 'fit': 'Fit Sizes', 'all': 'All', 'none': 'None', 'recommended': 'Recommended', 'update': 'Update List',
    'replace': 'Replace', 'end': 'End Build', 'endcopy': 'End Copy', 'cancel': 'Cancel', 'about': 'About %s', 'quit': 'Quit', 'copy': 'Copy', 'blockcopy': 'Block Copy',
    # what a field takes, as long as it is empty
    'takes': 'Accepted: %s', 'takes.default': 'Accepted: %s. Default: %s', 'aros': 'AROS ROM', 'noadditions': 'none, without %s', 'graphics': 'Mac Graphics', 'archived': 'Internet (AmiTCP), Mac MIDI Ports and Disk Image Files',
    'takes.p96': 'Picasso96 2.0, LhA archive or drawer', 'takes.kickstart': 'Kickstart image, 512 KB', 'takes.macrom': 'ROM image of the %s', 'takes.qemu': '%s with the machine %s',
    'takes.volumes': 'Accepted: volume images (FFS or OFS), one for each system', 'plan.own': "\nInstaller's own system: from %s",
    'takes.kickstarts': 'Accepted: Kickstart images, .RTB files, rom.key, drawers and LhA archives of them', 'takes.image': 'disk image, raw or compressed (.gz, .zip, .xz)',
    'p96.is': 'Picasso96 2.0, %d files',
    # the partitions, in the installer's words (boot/amiga/installer.c)
    'volume': 'Volume Image...', 'work': 'Work (empty, for data)', 'mac': 'Mac (HFS, for data)', 'unformatted': 'Not formatted', 'addimage': 'Add Image...',
    'volume.file': 'Volume image', 'part.text': 'Partition %d: %s\n%s', 'part.none': 'not formatted',
    'bar.mac': 'Mac part', 'bar.free': 'Unused', 'bar.lost': 'Above 4 GB, not for AmigaOS', 'bar.mb': '%d MB', 'bar.part': '%d %s',
    'part.files': '%d MB in use', 'part.empty': 'empty', 'part.mac': 'Mac volume, empty', 'left': '%d MB unused', 'nosize': 'not a number of MB', 'unread': 'Volume image: not read', 'part': 'partition %d (%s)',
    'boots': '%s. Boot partition: %s',  'macwrites': 'The volumes with a startup write to the Mac volumes.',
    # the additions
    'allparts': 'All Volumes', 'star': '%s *', 'needs': '%s. Needs: %s', 'always': '%s. Always installed', 'lacks': '%s. %s', 'is.in': '%s. On the volume already',
    'nowb': 'No volume with a startup', 'numbered': '%d %s',
    # the hard drives
    'nodrives': 'No hard drive that can be written to is attached', 'nosources': 'No disk that can be read is attached', 'choose': 'Hard drive: to be selected in the list',
    'erased': '%s (%s): %s bytes, %s. Erased: %s', 'novolumes': 'all blocks, no volume known to macOS', 'readfrom': '%s (%s): %s bytes, %s. Volumes: %s', 'novolume': 'none known to macOS',
    'confirm': 'To be typed: the identifier, as in the list', 'mounted': 'mounted image', 'incomplete': '%s, incomplete',
    'plan.drive': '%s (%s): partitions of %d MB. Everything on the hard drive is erased.', 'unconfirmed': 'Not given: Identifier',
    # Block Copy
    'copy.isfile': 'Image of %s bytes%s', 'copy.ours': ', partitions fitted to a larger hard drive', 'copy.small': 'Not accepted: %s (%s bytes; the source has %s)', 'copy.blocks': 'Not accepted: %s (blocks of %d bytes, not 512)', 'copy.ready': 'From: %s\nTo: %s',
    'copying': 'Being copied: %s', 'copy.ended': 'Not written: %s (copy ended)',
    # states and messages
    'reading': 'Being read', 'measuring': 'Size: being calculated', 'plan': '%s\nSize: %d MB%s. Free: %d MB.%s', 'before': ' before compression', 'exists': ' The file exists.',
    'missing': 'Not given: %s', 'bad': 'Not accepted: %s', 'nodrawer': 'Not found: %s (drawer of the image)', 'notaname': 'Not accepted: %s (a file name without a drawer is taken)',
    'notcopied': 'Not copied: %s', 'notread': 'Not read: %s',
    'building': 'Being built: %s', 'ending': 'Being ended: %s', 'written': 'Written: %s (%d MB)', 'ended': 'Not written: %s (build ended)', 'failed': 'Not written: %s (exit %d)',
    'nostart': 'Not started: %s (%s)', 'started': 'Started: QEMU, by the command above. The command is in the script %s.', 'notrunning': 'Not running: QEMU (exit %d: %s)',
    'nomessage': 'no message', 'notmb': 'Not accepted: "%s" (hard drive size, a whole number of MB)', 'notkept': 'Not saved: %s (%s)', 'notshown': 'Not opened: %s (%s)',
    'ask.replace': '%s\n\nThe file exists. It is to be replaced when the new image is complete.', 'ask.script': '%s\n\nThe file exists. It is to be replaced by the script that starts this image.',
    'ask.end': 'The image is not complete. No image is written when the build is ended.', 'ask.enddrive': '%s\n\nThe hard drive is not complete. It is left incomplete when the operation is ended.',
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
def label(text): return text.rstrip(':')


def fields(model):
    """per key: label, how it is chosen (file, folder or both), the tool's function that says what the file is or refuses it, the text shown while it is
    empty, the path it has before one is chosen (used when it exists); label and text by the kind of image. model(): the key of aosmac.MODELS chosen"""
    x, takes = TEXT, lambda t: lambda kind: TEXT['takes'] % (t() if callable(t) else t)
    either = lambda text, without: lambda kind: x['takes.default'] % (text, without) if kind == 'drive' else x['takes'] % text
    same = lambda text: lambda kind: text
    names = ', '.join(n for _, n in CD.ARCHIVES)
    f = {
        'kickstart': (same(x['kickstart']), 'file', CD.kickstart, either(x['takes.kickstart'], x['aros']), os.path.join(BOOT, 'cart', 'ks.rom')),
        'p96': (same(x['p96']), 'both', lambda p: x['p96.is'] % len(CD.picasso96(p)), either(x['takes.p96'], x['noadditions'] % x['graphics']), A.module('p96_install', os.path.join(BOOT, 'p96', 'install.py')).P96),
        'archives': (same(x['archives']), 'folder', CD.archives, either(names, x['noadditions'] % x['archived']), CD.ARCHIVES_AT),
        'macrom': (same(x['macrom']), 'file', lambda p: A.mac_rom(p, model()), takes(lambda: x['takes.macrom'] % A.MODELS[model()]['name']), None),
        'qemu': (same(x['program']), 'file', lambda p: A.qemu_version(p, model()), takes(lambda: x['takes.qemu'] % (A.QEMU, A.MODELS[model()]['machine'])), A.find_qemu() or ''),
    }
    return f


EMULATOR = ('macrom', 'qemu')
MADE_OF = ('kickstart', 'p96', 'archives', 'kicks')         # what the partitions and their additions are read from, beside the volume images
# the kinds of image: their groups of fields (heading, keys) and the keys that a build is held back without
PAGES = {
    'drive': ([('source', ['kickstart', 'p96', 'archives']), ('emulator', list(EMULATOR))], ()),
    'cd': ([('source', ['kickstart', 'p96', 'archives']), ('volumes', []), ('emulator', list(EMULATOR))], ('kickstart', 'p96', 'archives', 'volumes')),
}


def whole_number(text):
    try: return int(text)
    except ValueError: return -1


def grouped(n): return '{:,}'.format(n)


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
        if self.key in MADE_OF: self.win.sizes.read()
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


class Volumes(Slot):
    """the volume images, a list in the user's order: [path, name or '']; one image is one row. systems: mkcd.System of those that can be read"""

    def __init__(self, win, images):
        self.images, self.systems, self.wrong, self.seen = [list(i) for i in images], [], {}, {}
        super().__init__(win, 'volumes', TEXT['volumes'], None)

    def value(self): return [tuple(i) for i in self.images]
    def paths(self): return [p for p, _ in self.images]

    def read(self):
        self.timer = None
        given = self.value()
        if given: self.win.work(self.turn, self, lambda: self.look(given))

    def put(self, state, text):
        if state == 'empty': self.systems, self.wrong = [], {}
        super().put(state, text)

    def look(self, given):
        """([System], {path: why it is not taken}); an image is looked at again when its file has changed. In the worker's thread"""
        good, wrong = [], {}
        for p, name in given:
            try:
                at = Made.stamp(p)
                if at not in self.seen: self.seen[at] = volumes.look(p)
                good.append((self.seen[at], name))
            except Refused as e: wrong[p] = str(e)
            except OSError as e: wrong[p] = TEXT['notread'] % '%s (%s)' % (p, e.strerror)
        return CD.named([f for f, _ in good], [n for _, n in good]), wrong

    def answer(self, turn, ok, got):
        if turn != self.turn: return
        if ok: self.systems, self.wrong = got
        self.put('ok' if ok and not self.wrong else 'bad', got if not ok else '\n'.join(self.wrong.values()))

    def notes(self):
        """what keeps a system from starting with the Kickstart chosen, or a part of the port from working on it"""
        return [l for s in self.systems for l in s.found.notes(self.win.kickstart_version())] if self.state == 'ok' else []

    def arguments(self): return [a for p, n in self.images for a in ['--hdf', p] + [n] * bool(n)]

    # ---- changed by the user
    def add(self, paths):
        new = [p for p in paths or () if p not in self.paths()]
        if new:
            self.win.saved['last'] = new[-1]
            self.images += [[p, ''] for p in new]
            self.changed()

    def remove(self, paths):
        self.images = [i for i in self.images if i[0] not in paths]
        self.changed()

    def move(self, path, by):
        at = self.paths().index(path)
        if 0 <= at + by < len(self.images):
            self.images.insert(at + by, self.images.pop(at))
            self.changed()

    def call(self, path, name):
        """the name that the user gives an image; without one it has its volume's"""
        i = next(i for i in self.images if i[0] == path)
        if i[1] != name.strip(): i[1] = name.strip(); self.changed(300)


# the contents of a partition (mkdisk.py) and their entries
KINDS = {D.VOLUME: 'volume', layout.WORK: 'work', layout.MAC: 'mac', D.NONE: 'unformatted'}


class Made:
    """what the partitions are made from, read once per file: the volume images (mkdisk.Image), the additions, the MB of the Mac part. In the worker's thread"""

    def __init__(self): self.images, self.parts = {}, {}

    @staticmethod
    def stamp(path):
        st = os.stat(path)
        return path, st.st_mtime_ns, st.st_size

    def image(self, path):
        """the Image at path, or in words why it is not accepted"""
        try:
            at = self.stamp(path)
            if at not in self.images: self.images[at] = D.Image(path)
            return self.images[at]
        except Refused as e: return str(e)
        except OSError as e: return TEXT['notread'] % '%s (%s)' % (path, e.strerror)

    def first(self, ks):
        """the MB before the first partition; as measured without the compiled parts"""
        if not all(os.path.isfile(os.path.join(D.BUILD, n)) for n in CD.PART_FILES): return 27 if ks else 28
        at = (ks and self.stamp(ks), self.stamp(os.path.join(D.BUILD, 'cart.bin')))
        if at not in self.parts: self.parts[at] = D.mac_part(D.BUILD, ks or None)[1]
        return self.parts[at]

    def read(self, paths, ks, p96, archives, kicks):
        """({path: Image or why there is none}, [Addition], MB of the Mac part)"""
        images = {p: self.image(p) for p in paths}
        return images, D.additions([i for i in images.values() if isinstance(i, D.Image)], p96 and CD.picasso96(p96), archives, kicks)[0], self.first(ks)


class Partitions:
    """the partitions of the hard drive (mkdisk.Plan, whose rules are the installer's): a row for each, the bar, the gadgets below it; and the additions of the
    volumes with a startup. Until the user changes one they are the proposal"""

    def __init__(self, win, saved):
        self.win, self.made, self.turn, self.setting = win, Made(), 0, False
        self.busy, self.error, self.why, self.sel, self.rows = False, '', '', None, []
        self.plan = D.Plan(drive=whole_number(saved.get('drive', A.DRIVE_MB)))
        self.drive = tk.StringVar(win.root, str(saved.get('drive', A.DRIVE_MB)))
        self.fixed = None                          # the MB of the attached hard drive chosen as the destination
        self.boot = tk.IntVar(win.root, 0)
        self.touched, self.kept, self.refused = False, [], {}      # refused: {path: why it is no volume image}
        try:
            for s in saved.get('parts') or []:
                if s['contents'] not in KINDS: raise ValueError
                p = D.Part(s['contents'], int(s['mb']), str(s['path']))
                p.name, p.named = str(s['name']), bool(s['named'])
                self.plan.parts.append(p)
                self.kept.append(list(map(str, s['on'])))
            self.plan.own, self.touched = bool(saved.get('own')), 'parts' in saved
            if isinstance(saved.get('boot'), int): self.plan.boot = self.plan.parts[saved['boot']]
        except (KeyError, TypeError, ValueError, IndexError): self.plan.parts, self.kept, self.touched = [], [], False
        if self.plan.parts: self.sel = self.plan.parts[0]
        self.drive.trace_add('write', lambda *_: self.drive_set())
        self.additions = Additions(win, self)

    def saved(self):
        p = self.plan
        if not self.touched: return dict(drive=self.drive.get())
        return dict(drive=self.drive.get(), own=p.own, boot=p.parts.index(p.boot) if p.boot in p.parts else None,
                    parts=[dict(contents=x.contents, path=x.path, name=x.name, named=x.named, mb=x.mb, on=sorted(x.on)) for x in p.parts])

    # ---- what they are made from
    def read(self):
        """the volume images and the additions anew, after a change of the files"""
        w, s = self.win, self.win.slots
        self.turn += 1
        self.busy, self.error = True, ''
        now = [w.kicks if k == 'kicks' else s[k] for k in MADE_OF]
        if any(x.state == 'reading' for x in now): return
        v = {k: s[k].value() if s[k].state == 'ok' else '' for k in MADE_OF if k != 'kicks'}
        paths, items = self.paths(), list(w.kicks.items) if w.kicks.state == 'ok' else []
        w.work(self.turn, self, lambda: self.made.read(paths, v['kickstart'], v['p96'], v['archives'], items))

    def paths(self):
        """the volume images of the partitions, each once"""
        return list(dict.fromkeys(p.path for p in self.plan.parts if p.volume and p.path))

    def answer(self, turn, ok, got):
        if turn != self.turn: return
        self.busy = False
        if not ok: self.error = got
        else:
            images, adds, self.plan.full = got
            self.refused = {p: i for p, i in images.items() if not isinstance(i, D.Image)}
            self.plan.use([i for i in images.values() if isinstance(i, D.Image)], adds)
            for p, on in zip(self.plan.parts, self.kept):
                if not p.workbench: continue
                self.plan.level([p], 'NONE')
                for k in on:
                    if k in self.plan.add: self.plan.choose(p, k, True)
            self.kept = []
            if not self.touched: self.plan.propose()
            else: self.plan.auto()
            if self.sel not in self.plan.parts: self.sel = self.plan.parts[0] if self.plan.parts else None
        self.draw_rows()
        self.win.changed()

    # ---- shown
    def draw(self, f):
        for c in range(2): f.columnconfigure(c, weight=0)
        top = ttk.Frame(f)
        top.pack(fill='x')
        ttk.Label(top, text=TEXT['drive.mb'], width=21).pack(side='left', pady=(4, 0))
        self.drive_entry = ttk.Entry(top, textvariable=self.drive, width=8)
        self.drive_entry.pack(side='left', pady=(4, 0))
        self.line = ttk.Label(top)
        self.line.pack(side='left', padx=8, pady=(4, 0))
        self.table = ttk.Frame(f)
        self.table.pack(fill='x', pady=(6, 0))
        self.table.columnconfigure(5, weight=1)
        self.bar = tk.Canvas(f, height=44, highlightthickness=0, background=ttk.Style(self.win.root).lookup('TFrame', 'background') or self.win.root['background'])
        self.bar.pack(fill='x', pady=(10, 2))
        self.bar.bind('<Configure>', lambda _: self.draw_bar())
        g = ttk.Frame(f)
        g.pack(fill='x', pady=(4, 0))
        self.gadget = {}
        for k, call in (('addimage', self.add_image), ('new', self.new), ('delete', self.delete), ('whole', self.whole), ('fit', self.fit)):
            self.gadget[k] = ttk.Button(g, text=TEXT[k], command=call)
            self.gadget[k].pack(side='left', padx=(0, 6))
        self.about = self.win.text(f, 60)
        self.about.pack(anchor='w', pady=(6, 0))
        self.note = self.win.text(f, 60)
        self.note.pack(anchor='w', pady=(6, 0))
        self.draw_rows()

    @staticmethod
    def contents_text(p):
        """what a partition holds: a volume image by the name of its file"""
        return os.path.basename(p.path) if p.volume else TEXT[KINDS[p.contents]]

    def draw_rows(self):
        """the rows anew: a partition more or less, or other contents"""
        if not hasattr(self, 'table'): return
        t = self.table
        for x in t.winfo_children(): x.destroy()
        for c, k in enumerate(('column.boot', None, 'column.contents', 'column.volume', 'column.size')):
            if k: ttk.Label(t, text=TEXT[k], foreground=HINT).grid(row=0, column=c, sticky='w', padx=(0, 8))
        self.rows = []
        for i, p in enumerate(self.plan.parts):
            r = dict(part=p, name=tk.StringVar(t, p.name), mb=tk.StringVar(t, str(p.mb)))
            r['boot'] = ttk.Radiobutton(t, variable=self.boot, value=i, command=self.boot_set)
            r['number'] = ttk.Label(t, text='%d' % (i + 1), width=3, anchor='e')
            r['contents'] = ttk.Combobox(t, state='readonly', width=22, values=[TEXT[k] for k in KINDS.values()])
            r['contents'].set(self.contents_text(p))
            r['contents'].bind('<<ComboboxSelected>>', lambda _, r=r: self.contents_set(r, list(KINDS)[r['contents'].current()]))
            r['entry'], r['size'] = ttk.Entry(t, textvariable=r['name'], width=22), ttk.Entry(t, textvariable=r['mb'], width=8)
            r['state'] = ttk.Label(t)
            for c, k in enumerate(('boot', 'number', 'contents', 'entry', 'size', 'state')):
                r[k].grid(row=i + 1, column=c, sticky='w', padx=(0, 8), pady=(4, 0))
                r[k].bind('<FocusIn>', lambda _, p=p: self.select(p), add=True)
                r[k].bind('<Button-1>', lambda _, p=p: self.select(p), add=True)
            r['name'].trace_add('write', lambda *_, r=r: self.name_set(r))
            r['mb'].trace_add('write', lambda *_, r=r: self.mb_set(r))
            self.rows.append(r)
        self.additions.partitions()
        self.show()

    def put(self):
        """the names and sizes of the plan into the fields"""
        self.setting = True
        for r in self.rows:
            p = r['part']
            if r['name'].get() != p.name: r['name'].set(p.name)
            if whole_number(r['mb'].get()) != p.mb: r['mb'].set(str(p.mb))
        self.setting = False

    def number(self): return self.fixed if self.fixed is not None else whole_number(self.drive.get())

    def show(self):
        """what is wrong and what is unused, the bar, the gadgets"""
        if not self.rows and not hasattr(self, 'table'): return
        p = self.plan
        p.drive, p.fixed = self.number(), self.fixed is not None
        if not p.own and p.drive >= layout.LEAST_DRIVE: p.auto()
        self.put()
        wrong, sizes, self.why = p.wrong(self.sel) if p.drive >= 0 else [None] * len(p.parts), p.lay(), ''
        boot = p.starter()
        self.boot.set(p.parts.index(boot) if boot else -1)
        for i, (r, no, l) in enumerate(zip(self.rows, wrong, sizes)):
            x = r['part']
            if x.mb < 0: no = TEXT['nosize']
            if x.volume and not x.image: no = TEXT['reading' if self.busy else 'unread']
            r['state'].configure(text=no or (TEXT['part.files'] % l.files if x.volume else TEXT[{layout.MAC: 'part.mac', layout.WORK: 'part.empty'}.get(x.contents, 'part.none')]), foreground=BAD if no else HINT)
            r['boot'].configure(state='normal' if x.volume else 'disabled')
            r['number'].configure(font=('TkDefaultFont', 13, 'bold') if x is self.sel else 'TkDefaultFont')
            if no and not self.why: self.why = self.refused.get(x.path) or TEXT['part'] % (i + 1, no)
        left = p.left() if p.drive >= 0 else 0
        self.line.configure(text=TEXT['nosize'] if p.drive < 0 else TEXT['left'] % left if left > 0 else '', foreground=BAD if p.drive < 0 else HINT)
        self.drive_entry.configure(state='disabled' if self.fixed is not None else 'normal')
        if p.drive < 0: self.why = '%s (%s)' % (label(TEXT['drive.mb']), TEXT['nosize'])
        if not self.why and not self.busy: self.why = (p.problem() or '').partition(': ')[2]
        fits = p.drive >= layout.LEAST_DRIVE and bool(p.parts) and not any(x.mb < 0 for x in p.parts)
        room = p.drive >= layout.LEAST_DRIVE and p.can_add()
        for k, on in (('addimage', room), ('new', room), ('delete', self.sel in p.parts), ('whole', fits),
                      ('fit', fits and (left < 0 or any(x.mb < l.least for x, l in zip(p.parts, sizes))))):
            self.gadget[k].configure(state='normal' if on else 'disabled')
        said = TEXT['left'] % max(0, left)
        said = TEXT['boots'] % (said, boot.name) if boot else '%s. %s' % (said, D.NO_BOOT if p.bare else D.NO_WORKBENCH)
        if boot and any(x.contents == layout.MAC for x in p.parts): said += '. ' + TEXT['macwrites']
        self.note.configure(text=said, foreground=HINT)
        x = self.sel
        about = x in p.parts and x.volume and (x.path, self.refused.get(x.path) or x.image and x.image.text or TEXT['reading'])
        notes = x.image.found.notes(self.win.kickstart_version()) if about and x.image else []
        self.about.configure(text='\n'.join([TEXT['part.text'] % (p.parts.index(x) + 1, *about)] + notes) if about else '', foreground=BAD if about and x.path in self.refused else NOTE if notes else GOOD)
        self.draw_bar()

    def draw_bar(self):
        """the drive as blocks in their order on it, each as wide as its share and none narrower than 14; a partition has a strip for the part in use"""
        c, plan = self.bar, self.plan
        c.delete('all')
        width, h = c.winfo_width() - 1, 43
        if plan.drive < plan.first or width < 50 or any(p.mb < 0 for p in plan.parts): return
        files = {id(p): l.files for p, l in zip(plan.parts, plan.lay())}
        blocks = [(TEXT['bar.mac'], plan.first, None, '#b8b8b8', None)]
        blocks += [(TEXT['bar.part'] % (plan.parts.index(p) + 1, p.name), p.mb, files[id(p)], '#ffffff', p) for p in plan.order()]
        free = plan.left()
        if free > 0: blocks.append((TEXT['bar.free'], free, None, '#e4e4e4', None))
        if plan.drive > layout.LIMIT_MB: blocks.append((TEXT['bar.lost'], plan.drive - layout.LIMIT_MB, None, '#8c8c8c', None))
        least, total = 14, sum(b[1] for b in blocks)
        thin = [b for b in blocks if b[1] * width < least * total]
        share = max(0, width - least * len(thin)) / max(1, sum(b[1] for b in blocks if b not in thin))
        x, font = 0, tk.font.nametofont('TkSmallCaptionFont')
        for b in blocks:
            text, mb, used, fill, part = b
            w = least if b in thin else mb * share
            c.create_rectangle(x, 0, x + w, h, fill=fill, outline='#404040', width=2 if part and part is self.sel else 1)
            if used is not None:
                c.create_rectangle(x, h - 7, x + w, h, fill='#ffffff', outline='#404040')
                if used and mb: c.create_rectangle(x, h - 7, x + w * min(1, used / mb), h, fill='#6688bb', outline='#404040')
            for y, s in ((3, text), (18, TEXT['bar.mb'] % mb)):
                if font.measure(s) < w - 6: c.create_text(x + 4, y, text=s, anchor='nw', font=font, fill='#000000')
            x += w

    # ---- changed by the user
    def select(self, p):
        if p is not self.sel and p in self.plan.parts: self.sel = p; self.show()

    def edited(self, rows=False):
        self.touched = True
        if rows: self.draw_rows()
        else: self.show()
        self.win.changed()

    def drive_set(self):
        if self.fixed is not None: return
        self.show()
        self.win.changed()

    def fix(self, mb):
        """the size of the attached hard drive chosen, None for an image file"""
        if mb != self.fixed:
            self.fixed = mb
            self.show()
            self.additions.show()

    def boot_set(self):
        self.plan.boot = self.plan.parts[self.boot.get()]
        self.edited()

    def contents_set(self, r, kind):
        """another content; a volume image is chosen in a requester, and without a file the content stays"""
        p = self.sel = r['part']
        path = self.win.ask.file(TEXT['volume.file'], self.win.folder_of(p.path)) if kind == D.VOLUME else ''
        if kind == D.VOLUME and not path or (kind, path) == (p.contents, p.path):
            r['contents'].set(self.contents_text(p))
            return self.show()
        self.plan.set_contents(p, kind, path)
        self.touched = True
        self.read()
        self.edited(True)

    def add_image(self):
        """a partition for each volume image chosen, before the empty ones"""
        for path in self.win.ask.files(TEXT['volume.file'], self.win.folder_of('')):
            if not self.plan.can_add(): break
            self.sel = self.plan.new(D.VOLUME, path)
            self.win.saved['last'] = os.path.dirname(path)
            self.touched = True
        self.read()
        self.plan.auto()
        self.edited(True)

    def name_set(self, r):
        if self.setting: return
        r['part'].name, r['part'].named = r['name'].get(), True
        self.edited()
        self.additions.names()

    def mb_set(self, r):
        if self.setting: return
        self.sel, self.plan.own = r['part'], True
        r['part'].mb = whole_number(r['mb'].get())
        self.edited()

    def new(self):
        self.sel = self.plan.new()
        self.plan.auto()
        self.edited(True)

    def delete(self):
        at = self.plan.parts.index(self.sel)
        self.plan.drop(self.sel)
        self.sel = self.plan.parts[min(at, len(self.plan.parts) - 1)] if self.plan.parts else None
        self.plan.auto()
        self.edited(True)

    def whole(self):
        self.plan.whole()
        self.edited()

    def fit(self):
        self.plan.fit(self.sel)
        self.edited()


class Additions:
    """the installer's page Compatibility: the volumes with a startup on the left, all of them first when there are more; on the right the additions by group,
    with a mark that acts on what is selected on the left"""

    def __init__(self, win, parts):
        self.win, self.parts, self.marks, self.at, self.many, self.key, self.drawn = win, parts, {}, None, False, None, None

    def draw(self, f):
        f.columnconfigure(0, weight=0)
        self.list = tk.Listbox(f, height=6, width=26, exportselection=False, activestyle='none')
        self.list.grid(row=0, column=0, sticky='ns', pady=(4, 0))
        self.list.bind('<<ListboxSelect>>', lambda _: self.pick())
        self.frame = ttk.Frame(f)
        self.frame.grid(row=0, column=1, sticky='nsew', padx=(12, 0), pady=(4, 0))
        for c in range(2): self.frame.columnconfigure(c, weight=1, uniform='group')
        g = ttk.Frame(f)
        g.grid(row=1, column=1, sticky='w', padx=(12, 0), pady=(6, 0))
        self.gadget = {}
        for k in ('all', 'none', 'recommended'):
            self.gadget[k] = ttk.Button(g, text=TEXT[k], command=lambda k=k: self.level(k.upper()))
            self.gadget[k].pack(side='left', padx=(0, 6))
        self.text = self.win.text(f, 60)
        self.text.grid(row=2, column=0, columnspan=2, sticky='w', pady=(6, 0))
        self.partitions()

    def listed(self):
        """[None for all, then the volumes with a startup]"""
        wb = [p for p in self.parts.plan.parts if p.workbench]
        return ([None] if len(wb) > 1 else []) + wb

    def chosen(self): return [p for p in self.parts.plan.parts if p.workbench] if self.at is None else [self.at]

    def partitions(self):
        """the lists anew"""
        if not hasattr(self, 'list'): return
        rows = self.listed()
        if self.at not in rows or None in rows and not self.many: self.at = rows[0] if rows else None
        self.many = None in rows
        self.names()
        keys = tuple((a.key, a.title) for a in self.parts.plan.adds)
        if keys != self.drawn: self.draw_marks(keys)
        self.show()

    def names(self):
        if not hasattr(self, 'list'): return
        rows, plan = self.listed(), self.parts.plan
        self.list.delete(0, 'end')
        for p in rows: self.list.insert('end', TEXT['allparts'] if p is None else TEXT['numbered'] % (plan.parts.index(p) + 1, p.name))
        if rows: self.list.selection_set(rows.index(self.at))

    def draw_marks(self, keys):
        for x in self.frame.winfo_children(): x.destroy()
        self.marks, self.drawn = {}, keys
        adds = sorted(self.parts.plan.adds, key=lambda a: a.place)
        groups = list(dict.fromkeys(a.group for a in adds))
        for n, g in enumerate(groups):
            f = ttk.Frame(self.frame)
            f.grid(row=n // 2, column=n % 2, sticky='nw', pady=(0, 6))
            ttk.Label(f, text=g, foreground=HINT).pack(anchor='w')
            for a in adds:
                if a.group != g: continue
                m = ttk.Checkbutton(f, text=TEXT['star'] % a.title if a.recommended and not a.essential else a.title, command=lambda a=a: self.turn(a.key))
                m.pack(anchor='w')
                m.bind('<Enter>', lambda _, a=a: self.tell(a.key))
                m.bind('<FocusIn>', lambda _, a=a: self.tell(a.key))
                self.marks[a.key] = m

    def show(self):
        if not hasattr(self, 'list'): return
        parts, plan = self.chosen(), self.parts.plan
        for k, m in self.marks.items():
            a, on = plan.add[k], sum(k in p.on for p in parts)
            m.state(['!alternate', 'selected' if on == len(parts) and on else '!selected'])
            if 0 < on < len(parts): m.state(['alternate'])
            m.state(['disabled' if a.essential or not parts or all(plan.missing(p, k) for p in parts) else '!disabled'])
        for g in self.gadget.values(): g.configure(state='normal' if parts and self.marks else 'disabled')
        self.tell(self.key)

    def tell(self, key):
        """the text of an addition, with what it needs, what is missing beside it or why it cannot be chosen (installer.c)"""
        self.key, plan, parts = key, self.parts.plan, self.chosen()
        a = plan.add.get(key)
        if not a: return self.text.configure(text='' if parts else TEXT['nowb'], foreground=HINT)
        lack = next((x for p in parts for x in [plan.lacks(p, key)] if x), None)
        why = next((p.open[key] for p in parts if key in p.open and key not in p.on), None)
        gone = a.missing or next((x for p in parts for x in [plan.missing(p, key)] if x), None)
        if gone: text, colour = TEXT['lacks'] % (a.text, gone), NOTE
        elif a.essential: text, colour = TEXT['always'] % a.text, HINT
        elif lack or why: text, colour = TEXT['lacks'] % (a.text, lack or why), NOTE
        elif parts and all(key in p.have for p in parts): text, colour = TEXT['is.in'] % a.text, HINT
        elif a.need: text, colour = TEXT['needs'] % (a.text, ', '.join(plan.add[k].title for k in a.need)), HINT
        else: text, colour = a.text + '.', HINT
        self.text.configure(text=text, foreground=colour)

    # ---- changed by the user
    def pick(self):
        i = self.list.curselection()
        if i: self.at = self.listed()[i[0]]; self.show()

    def changed(self):
        self.show()
        self.parts.edited()

    def turn(self, key):
        parts = self.chosen()
        on = not all(key in p.on or self.parts.plan.missing(p, key) for p in parts)
        for p in parts: self.parts.plan.choose(p, key, on)
        self.key = key
        self.changed()

    def level(self, which):
        self.parts.plan.level(self.chosen(), which)
        self.changed()


class Drives:
    """the disks attached to this computer, in a list: write: those that may be written to (hostdrives.destinations), with the empty field for the identifier of the one
    selected; else those that can be read. files(): what is read, whose disks are not offered"""
    incomplete = set()                             # the entries (hostdrives.Drive) of those that an operation left incomplete

    def __init__(self, win, parent, write, files, changed):
        self.win, self.write, self.files, self.changed, self.turn, self.busy, self.error, self.items, self.read_for = win, write, files, changed, 0, False, '', [], None
        f = self.frame = ttk.Frame(parent)
        f.columnconfigure(0, weight=1)
        t = self.tree = ttk.Treeview(f, columns=('size', 'bus', 'volumes'), height=3, selectmode='browse')
        for c, h, n in (('#0', TEXT['column.id'], 230), ('size', TEXT['column.bytes'], 90), ('bus', TEXT['column.bus'], 150), ('volumes', TEXT['column.volumes'], 230)):
            t.heading(c, text=h, anchor='w')
            t.column(c, width=n, stretch=c == 'volumes')
        t.grid(row=0, column=0, sticky='ew')
        t.bind('<<TreeviewSelect>>', lambda _: self.picked())
        ttk.Button(f, text=TEXT['update'], width=10, command=self.read).grid(row=0, column=1, sticky='n', padx=(6, 0))
        self.text = win.text(f, 60)
        self.text.grid(row=1, column=0, columnspan=2, sticky='w', pady=(4, 0))
        self.typed, self.was = tk.StringVar(win.root, ''), None
        if write:
            g = ttk.Frame(f)
            g.grid(row=2, column=0, columnspan=2, sticky='ew', pady=(4, 0))
            ttk.Label(g, text=TEXT['identifier']).pack(side='left')
            self.entry = ttk.Entry(g, textvariable=self.typed, width=34)
            self.entry.pack(side='left', padx=6)
            ttk.Label(g, text=TEXT['confirm'], foreground=HINT).pack(side='left')
            self.typed.trace_add('write', lambda *_: self.changed())

    def read(self):
        """the list anew; the field is empty again"""
        self.turn += 1
        self.busy, files = True, tuple(self.files())
        self.read_for = files
        self.forget()
        choose = (lambda m: hostdrives.destinations(m, files)) if self.write else hostdrives.sources
        self.win.work(self.turn, self, lambda: choose(hostdrives.read_machine()))
        self.show()

    def follow(self):
        """the list anew when other files are read than it was made for"""
        if self.read_for != tuple(self.files()): self.read()

    def answer(self, turn, ok, got):
        if turn != self.turn: return
        self.busy, self.error = False, '' if ok else got
        was, self.items = self.was, got if ok else []
        self.tree.delete(*self.tree.get_children())
        for d in self.items:
            name = TEXT['incomplete'] % d.identifier if d.entry in self.incomplete else d.identifier
            self.tree.insert('', 'end', iid=d.name, text=name, values=(hostdrives.size_text(d.size), TEXT['mounted'] if d.is_image else d.bus, ', '.join(n for n, _ in d.volumes)))
        self.tree.configure(height=min(max(len(self.items), 2), 6))
        d = next((d for d in self.items if was and d.state == was.state), None)
        self.was = d
        if d: self.tree.selection_set(d.name)
        self.show()
        self.changed()

    def picked(self):
        d = self.chosen()
        if self.was is None or d is None or d.state != self.was.state: self.forget()
        self.was = d
        self.show()
        self.changed()

    def chosen(self):
        at = self.tree.selection()
        return next((d for d in self.items if at and d.name == at[0]), None)

    def confirmed(self):
        """the one selected, when the text in the field is its identifier, letter for letter"""
        d = self.chosen()
        return d if d and self.write and self.typed.get() == d.identifier else None

    def forget(self):
        if self.typed.get(): self.typed.set('')

    def show(self):
        d = self.chosen()
        if self.busy: text, colour = TEXT['reading'], HINT
        elif self.error: text, colour = self.error, BAD
        elif not self.items: text, colour = TEXT['nodrives' if self.write else 'nosources'], NOTE
        elif not d: text, colour = TEXT['choose'], HINT
        else:
            what = os.path.basename(d.image.rstrip('/')) if d.image else ' '.join(x for x in (d.bus, d.vendor.strip(), d.model.strip()) if x)
            names = ', '.join(n for n, _ in d.volumes) or TEXT['novolumes' if self.write else 'novolume']
            text, colour = TEXT['erased' if self.write else 'readfrom'] % (d.identifier, d.name, grouped(d.size), what, names), BAD if self.write else HINT
        self.text.configure(text=text, foreground=colour)


class Output:
    """the output of a tool below its gadget: the bar, the lines, the result"""

    def __init__(self, win, parent, height):
        self.said, f = [], ttk.Frame(parent)
        self.frame = f
        f.columnconfigure(0, weight=1)
        self.bar = ttk.Progressbar(f, mode='indeterminate')
        self.log = tk.Text(f, height=height, wrap='word', state='disabled', font='TkFixedFont', borderwidth=1, relief='solid')
        self.log.grid(row=1, column=0, sticky='ew', pady=(6, 0))
        self.result = win.text(f, 40)
        self.result.grid(row=2, column=0, sticky='w', pady=(6, 0))

    def begin(self):
        self.said = []
        self.log.configure(state='normal'); self.log.delete('1.0', 'end'); self.log.configure(state='disabled')
        self.result.configure(text='')
        self.bar.configure(mode='indeterminate')
        self.bar.grid(row=0, column=0, sticky='ew', pady=(6, 0))
        self.bar.start(20)

    def line(self, text):
        """a line of the tool; one that says how far it is moves the bar"""
        m = re.match(PROGRESS, text)
        if not m: return self.say(text)
        self.bar.stop()
        self.bar.configure(mode='determinate', value=int(m.group(1)))

    def say(self, text):
        self.said.append(text.rstrip('\n'))
        self.log.configure(state='normal')
        self.log.insert('end', text)
        self.log.see('end')
        self.log.configure(state='disabled')

    def end(self):
        self.bar.stop()
        self.bar.grid_forget()

    def last(self): return next((l for l in reversed(self.said) if l.strip()), '')
    def begun(self): return any(l.startswith(BEGUN) for l in self.said)


PROGRESS, BEGUN = blockcopy.PROGRESS.replace('%d %%', r'(\d+) %'), blockcopy.BEGUN.replace('%s', '')


class Radio:
    """Image File and Hard Drive: two radio buttons and what stands below the one chosen"""

    def __init__(self, parent, var, frames, changed):
        self.var, self.frames, self.changed = var, frames, changed
        self.row = ttk.Frame(parent)
        self.gadget = {}
        for k in ('file', 'drive'):
            self.gadget[k] = ttk.Radiobutton(self.row, text=TEXT['to.' + k], value=k, variable=var, command=self.show)
            self.gadget[k].pack(side='left', padx=(0, 16))

    def show(self, tell=True):
        for k, f in self.frames.items():
            if k == self.var.get(): f.grid()
            else: f.grid_remove()
        if tell: self.changed()


class BlockCopy:
    """the window Block Copy: a source (an image file, a disk attached or mounted), a destination (a disk attached or mounted; from a disk a new image file too),
    Copy (blockcopy.py)"""

    def __init__(self, win):
        self.win, self.planned, self.ready, self.built = win, 0, False, None
        t = self.top = tk.Toplevel(win.root)
        t.title(TEXT['blockcopy'])
        t.columnconfigure(0, weight=1)
        t.protocol('WM_DELETE_WINDOW', self.close)
        f = ttk.Frame(t, padding=(16, 12, 16, 12))
        f.grid(sticky='nsew')
        f.columnconfigure(0, weight=1)
        s, self.bytes = win.saved.get('copy') or {}, {}
        self.source, self.to = tk.StringVar(t, 'file'), tk.StringVar(t, 'drive')
        built = win.plan[0] if win.plan and win.plan[0] and os.path.isfile(win.plan[0]) else ''
        self.slot = Slot(win, 'copy', label(TEXT['copy.path']), self.image, built or s.get('path', ''))
        self.slot.shown.append(self.path_shown)
        self.drawer, self.name = tk.StringVar(t, s.get('to', '')), tk.StringVar(t, s.get('name', ''))
        self.named = bool(self.name.get())
        a = ttk.LabelFrame(f, text=TEXT['copy.source'], padding=(10, 4, 10, 6))
        a.grid(sticky='ew')
        a.columnconfigure(0, weight=1)
        g = ttk.Frame(a)
        g.columnconfigure(1, weight=1)
        ttk.Label(g, text=TEXT['copy.path'], width=12).grid(row=0, column=0, sticky='w')
        win.entry(g, self.slot.var).grid(row=0, column=1, sticky='ew')
        ttk.Button(g, text=TEXT['file'], width=8, command=self.choose_file).grid(row=0, column=2, padx=(6, 0))
        self.path_text = win.text(g, 200)
        self.path_text.grid(row=1, column=1, columnspan=2, sticky='w')
        self.from_drives = Drives(win, a, False, lambda: (), self.changed)
        self.from_radio = Radio(a, self.source, {'file': g, 'drive': self.from_drives.frame}, self.source_set)
        b = ttk.LabelFrame(f, text=TEXT['destination'], padding=(10, 4, 10, 6))
        b.grid(sticky='ew', pady=(8, 0))
        b.columnconfigure(0, weight=1)
        h = ttk.Frame(b)
        h.columnconfigure(1, weight=1)
        ttk.Label(h, text=TEXT['drawer'], width=12).grid(row=0, column=0, sticky='w')
        win.entry(h, self.drawer).grid(row=0, column=1, sticky='ew')
        ttk.Button(h, text=TEXT['folder'], width=8, command=self.choose_drawer).grid(row=0, column=2, padx=(6, 0))
        ttk.Label(h, text=TEXT['name'], width=12).grid(row=1, column=0, sticky='w', pady=(6, 0))
        ttk.Entry(h, textvariable=self.name).grid(row=1, column=1, columnspan=2, sticky='ew', pady=(6, 0))
        self.to_drives = Drives(win, b, True, self.reads, self.changed)
        self.to_radio = Radio(b, self.to, {'file': h, 'drive': self.to_drives.frame}, self.changed)
        for r, box, frames in ((self.from_radio, a, (g, self.from_drives.frame)), (self.to_radio, b, (h, self.to_drives.frame))):
            r.row.grid(in_=box, row=0, column=0, sticky='w', pady=(0, 6))
            for x in frames: x.grid(in_=box, row=1, column=0, sticky='ew')
        low = ttk.Frame(f)
        low.grid(sticky='ew', pady=(8, 0))
        low.columnconfigure(0, weight=1)
        self.summary = win.text(low, 200)
        self.summary.grid(row=0, column=0, sticky='w')
        self.gadget = ttk.Button(low, text=TEXT['copy'], width=14, command=self.copy_or_stop)
        self.gadget.grid(row=0, column=1, sticky='ne', padx=(8, 0))
        self.out = Output(win, f, 5)
        self.out.frame.grid(sticky='ew')
        self.ready = True
        for v in (self.drawer, self.name): v.trace_add('write', lambda *_: self.changed())
        self.from_radio.show(False)
        self.to_radio.show(False)
        self.slot.changed()
        self.from_drives.read()
        self.to_drives.read()

    # ---- what is chosen
    def image(self, path):
        """what the image file is; its bytes are kept for the comparison with the destination"""
        n = formats.raw_size(path)
        with formats.unpacked(path) as f: own = blockcopy.ours(f.read(blockcopy.MAP))
        self.bytes[path] = n
        return TEXT['copy.isfile'] % (grouped(n), TEXT['copy.ours'] if own else '')

    def path_shown(self):
        s = self.slot
        self.path_text.configure(text=s.text.replace(s.value(), os.path.basename(s.value())) if s.state != 'empty' else TEXT['takes'] % TEXT['takes.image'], foreground={'ok': GOOD, 'bad': BAD}.get(s.state, HINT))
        self.changed()

    def reads(self):
        """the source, as hostdrives.py takes it: a path or a disk"""
        if self.source.get() == 'file': return [self.slot.value()] if self.slot.value() else []
        d = self.from_drives.chosen()
        return [d.name] if d else []

    def source_set(self):
        if self.source.get() == 'file': self.to.set('drive')
        self.to_radio.show()

    def choose_file(self):
        p = self.win.ask.file(self.slot.title, self.win.folder_of(''))
        if p: self.slot.var.set(p)

    def choose_drawer(self):
        p = self.win.ask.folder(TEXT['image'], self.drawer.get() if os.path.isdir(self.drawer.get()) else self.win.folder_of(''))
        if p: self.drawer.set(p)

    def changed(self):
        """what is missing or wrong, else from where to where"""
        if not self.ready: return
        self.to_radio.gadget['file'].configure(state='normal' if self.source.get() == 'drive' else 'disabled')
        self.to_drives.follow()
        self.go = None
        text, colour = self.why()
        if not self.win.child: self.summary.configure(text=text, foreground=colour)
        self.gadgets()

    def why(self):
        """(text, colour); sets go, (source, destination, their arguments), when Copy can be used"""
        s, d = self.from_drives.chosen(), self.to_drives.chosen()
        if self.source.get() == 'file':
            if self.slot.state in ('empty', 'reading', 'bad'): return {'empty': (TEXT['missing'] % self.slot.title, NOTE), 'reading': (TEXT['reading'], HINT), 'bad': (TEXT['bad'] % self.slot.title, BAD)}[self.slot.state]
            size, name, args = self.bytes.get(self.slot.value(), 0), self.slot.value(), ['--from', os.path.abspath(self.slot.value())]
        else:
            if not s: return TEXT['missing'] % TEXT['copy.source'], NOTE
            size, name, args = s.size, '%s (%s)' % (s.identifier, s.name), ['--from', s.name, '--from-entry', str(s.entry)]
        if self.to.get() == 'file':
            to, n = self.drawer.get().strip(), self.name.get().strip()
            missing = [label(TEXT[k]) for k, v in (('drawer', to), ('name', n)) if not v]
            if missing: return TEXT['missing'] % ', '.join(missing), NOTE
            if not os.path.isdir(to): return TEXT['nodrawer'] % to, BAD
            if os.path.basename(n) != n: return TEXT['notaname'] % n, BAD
            out = os.path.abspath(os.path.join(to, n))
            self.go = (name, out, args + ['--to', out], None)
            return TEXT['copy.ready'] % (name, out) + (TEXT['exists'] if os.path.exists(out) else ''), ''
        if self.to_drives.busy: return TEXT['reading'], HINT
        if not d: return TEXT['missing'] % TEXT['destination'], NOTE
        if d.size < size: return TEXT['copy.small'] % (d.identifier, grouped(d.size), grouped(size)), BAD
        if size % d.block: return TEXT['copy.blocks'] % (d.identifier, d.block), BAD
        if not self.to_drives.confirmed(): return TEXT['unconfirmed'], NOTE
        self.go = (name, d.identifier, args + ['--to', d.name, '--identifier', self.to_drives.typed.get(), '--entry', str(d.entry)], d)
        return TEXT['copy.ready'] % (name, '%s (%s)' % (d.identifier, d.name)), ''

    def gadgets(self):
        mine = self.win.child and self.win.owner is self
        self.gadget.configure(text=TEXT['stop'] if mine else TEXT['copy'], state='normal' if mine and not self.win.stopping or not self.win.child and self.go else 'disabled')

    # ---- the copy
    def copy_or_stop(self):
        if self.win.child: return self.win.stop()
        name, to, args, d = self.go
        if not d and os.path.exists(to) and not self.win.ask.confirm(self.top, TEXT['copy'], TEXT['ask.replace'] % to, TEXT['replace']): return
        self.built = self.go
        self.win.launch([os.path.join(BOOT, 'blockcopy.py')] + args, self)
        self.to_drives.forget()
        if self.win.child: self.summary.configure(text=TEXT['copying'] % name, foreground='')

    def now_stopping(self): self.summary.configure(text=TEXT['ending'] % self.built[1])

    def ended(self, status, stopped):
        _, to, _, d = self.built
        if d: self.win.mark(d, status, self.out)
        if status == 0: self.outcome('\n'.join(self.out.said[-3:] if d else self.out.said[-1:]), GOOD)
        elif stopped and not (d and self.out.begun()): self.outcome(TEXT['copy.ended'] % to, NOTE)
        else: self.outcome(self.out.last() or TEXT['failed'] % (to, status), BAD)
        self.from_drives.read()
        self.to_drives.read()
        self.changed()

    def outcome(self, text, colour): self.out.result.configure(text=text, foreground=colour)

    def saved(self): return dict(path=self.slot.value(), to=self.drawer.get(), name=self.name.get())

    def close(self):
        if self.win.child and self.win.owner is self: return
        self.win.saved['copy'] = self.saved()
        self.win.copy = None
        self.top.destroy()


class Window:
    def __init__(self, root, dialogs=None):
        self.root, self.ask = root, dialogs or Dialogs()
        self.jobs, self.answers = queue.Queue(), queue.Queue()
        self.child = self.owner = self.emulator = self.plan = self.copy = None      # child: the tool that runs; owner: the window whose it is
        self.ready = False                         # the gadgets are there
        self.stopping, self.planned = False, 0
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
            self.slots[k] = Slot(self, k, label(title('drive')), check, p if p is not None else first if first and os.path.exists(first) else '')
        self.kicks = Kicks(self, s.get('kicks', []), bool(s.get('unknown')))
        self.volumes = Volumes(self, [i for i in s.get('volumes') or [] if isinstance(i, list) and len(i) == 2 and all(isinstance(x, str) for x in i)])
        ids = s.get('ids', {})
        self.scsi_id = {'drive': tk.IntVar(root, ids.get('drive', A.BOOT_ID)), 'cd': tk.IntVar(root, ids.get('cd', CD.CD_ID))}
        self.disk_mb = tk.StringVar(root, str(s.get('disk_mb', A.DISK_MB)))
        self.to = {k: tk.StringVar(root, s.get('to', {}).get(k, '')) for k in PAGES}
        self.name = {k: tk.StringVar(root, s.get('name', {}).get(k) or (CD.ISO_NAME if k == 'cd' else A.image_name())) for k in PAGES}
        self.ending = tk.StringVar(root, next((e for e in reversed(formats.ENDINGS) if self.name['drive'].get().endswith(e)), '.hda'))
        self.sizes = Partitions(self, s.get('partitions') if isinstance(s.get('partitions'), dict) else {})
        self.dest = tk.StringVar(root, 'file')     # where the hard drive goes: always an image file at first
        self.draw()
        for v in [*self.to.values(), *self.name.values()]: v.trace_add('write', lambda *_: self.changed())
        for k, v in self.scsi_id.items(): v.trace_add('write', lambda *_, k=k: self.name_id(k))
        self.ending.trace_add('write', lambda *_: self.name_ending())
        threading.Thread(target=self.worker, daemon=True).start()
        for slot in [*self.slots.values(), self.volumes, self.kicks]: slot.changed()
        self.show_page()
        self.poll()

    # ---- the settings
    def load(self):
        try:
            with open(settings_file(), encoding='utf-8') as f: d = json.load(f)
        except (OSError, ValueError):
            d = {}
        if not isinstance(d, dict): d = {}
        if not isinstance(d.get('paths'), dict): d['paths'] = {}
        for k in ('kickstart', 'p96', 'archives'):         # the names of an earlier version
            old = d['paths'].get('cd.' + k)
            if old and k not in d['paths']: d['paths'][k] = old
        return d

    def save(self):
        try: mb = int(self.disk_mb.get())
        except ValueError: mb = A.DISK_MB
        d = dict(page=self.page.get(), paths={k: s.value() for k, s in self.slots.items()}, kicks=self.kicks.paths, unknown=self.kicks.unknown.get(), volumes=self.volumes.images, model=self.model,
                 ids={k: v.get() for k, v in self.scsi_id.items()}, disk_mb=mb, partitions=self.sizes.saved(), copy=self.copy.saved() if self.copy else self.saved.get('copy') or {}, to={k: v.get() for k, v in self.to.items()}, name={k: v.get() for k, v in self.name.items()})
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
                if a[0] == 'line': self.owner.out.line(a[1])
                elif a[0] == 'end': self.finished(a[1])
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
        f.grid(row=1, column=0, sticky='w', padx=4, pady=(6, 0))
        ttk.Label(f, text=TEXT['model']).pack(side='left')
        names = [m['name'] for m in A.MODELS.values()]
        self.models = ttk.Combobox(f, values=names, width=max(map(len, names)) + 4, state='readonly')
        self.models.current(list(A.MODELS).index(self.model))
        self.models.bind('<<ComboboxSelected>>', lambda _: self.choose_model(list(A.MODELS)[self.models.current()]))
        self.models.pack(side='left', padx=(6, 0))
        self.copy_gadget = ttk.Button(top, text=TEXT['blockcopy'] + '...', command=self.block_copy)
        self.copy_gadget.grid(row=1, column=1, sticky='e', padx=4, pady=(6, 0))
        self.wraps = []                            # (label, the width of what stands beside it)
        self.pages = {k: self.scrolled(root) for k in PAGES}
        for k in PAGES: self.draw_page(k, self.pages[k][1])
        low = ttk.Frame(root, padding=(16, 8, 16, 12))
        low.grid(row=2, column=0, sticky='ew')
        low.columnconfigure(0, weight=1)
        self.targets = {}
        for k in PAGES:
            self.targets[k] = ttk.LabelFrame(low, text=TEXT['image' if k == 'cd' else 'destination'], padding=(10, 4, 10, 6))
            if k == 'cd':
                self.targets[k].columnconfigure(1, weight=1)
                self.draw_target(self.targets[k], k)
                continue
            f, box = ttk.Frame(self.targets[k]), self.targets[k]
            box.columnconfigure(0, weight=1)
            f.columnconfigure(1, weight=1)
            self.draw_target(f, k)
            self.drives = Drives(self, box, True, self.reads, self.changed)
            self.radio = Radio(box, self.dest, {'file': f, 'drive': self.drives.frame}, self.dest_set)
            self.radio.row.grid(row=0, column=0, sticky='w')
            for x in (f, self.drives.frame): x.grid(row=1, column=0, sticky='ew')
            self.radio.show(False)
        self.summary = self.text(low, 200)
        self.summary.grid(row=1, column=0, sticky='w', pady=(6, 0))
        self.build_gadget = ttk.Button(low, text=TEXT['build'], command=self.build_or_stop, width=14)
        self.build_gadget.grid(row=1, column=1, sticky='ne', padx=(8, 0), pady=(6, 0))
        self.out = Output(self, low, 4)
        self.out.frame.grid(row=2, column=0, columnspan=2, sticky='ew')
        self.result = self.out.result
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
            for k in keys: self.draw_field(f, k, kind)
            if title == 'emulator' and kind == 'cd':
                i = f.grid_size()[1]
                ttk.Label(f, text=TEXT['empty'], width=21).grid(row=i, column=0, sticky='w', pady=(6, 0))
                ttk.Entry(f, textvariable=self.disk_mb, width=7).grid(row=i, column=1, sticky='w', pady=(6, 0))
            if title == 'volumes': self.draw_volumes(f)
            if title == ('volumes' if kind == 'cd' else 'source'): self.draw_kicks(self.group(page, TEXT['kickstarts']))
            if title == 'source' and kind == 'drive':
                self.sizes.draw(self.group(page, TEXT['partitions']))
                self.sizes.additions.draw(self.group(page, TEXT['compat']))

    def draw_field(self, f, key, kind):
        title, way, _, hint, _ = self.fields[key]
        slot, i = self.slots[key], f.grid_size()[1]
        ttk.Label(f, text=title(kind), width=21).grid(row=i, column=0, sticky='w', pady=(6, 0))
        e = self.entry(f, slot.var)
        e.grid(row=i, column=1, sticky='ew', pady=(6, 0))
        g = ttk.Frame(f)
        g.grid(row=i, column=2, sticky='e', padx=(6, 0), pady=(6, 0))
        if way != 'folder': ttk.Button(g, text=TEXT['file'], width=8, command=lambda: self.choose(key, 'file')).pack(side='left')
        if way != 'file': ttk.Button(g, text=TEXT['folder'], width=8, command=lambda: self.choose(key, 'folder')).pack(side='left')
        text = self.text(f, 260)
        text.grid(row=i + 1, column=1, columnspan=2, sticky='w')

        def show():
            if slot.state == 'empty': text.configure(text=hint(kind), foreground=HINT)
            else:                                  # the path stands in the field already
                said = slot.text.replace(slot.value(), os.path.basename(slot.value()) or slot.value())
                text.configure(text=said[:1].upper() + said[1:], foreground={'ok': NOTE if 'Note:' in slot.text else GOOD, 'bad': BAD}.get(slot.state, HINT))
        slot.shown.append(show)

    def draw_volumes(self, f):
        """the list of the volume images: what is read from each, their order, a name for the one selected"""
        v = self.volumes
        f.columnconfigure(0, weight=1)
        f.columnconfigure(1, weight=0)
        t = ttk.Treeview(f, columns=('name', 'what'), height=3, selectmode='extended')
        for c, h, w in (('#0', TEXT['column.file'], 170), ('name', TEXT['column.name'], 150), ('what', TEXT['column.volume.is'], 400)):
            t.heading(c, text=h, anchor='w')
            t.column(c, width=w, stretch=c == 'what')
        t.grid(row=0, column=0, sticky='ew')
        g = ttk.Frame(f)
        g.grid(row=0, column=1, sticky='n', padx=(6, 0))
        one = lambda: t.selection()[0] if len(t.selection()) == 1 else None
        calls = {'files': lambda: v.add(self.ask.files(TEXT['volumes'], self.folder_of(''))), 'remove': lambda: v.remove(t.selection()),
                 'up': lambda: v.move(one(), -1), 'down': lambda: v.move(one(), 1)}
        gadget = {k: ttk.Button(g, text=TEXT[k], width=8, command=c) for k, c in calls.items()}
        for b in gadget.values(): b.pack()
        n = ttk.Frame(f)
        n.grid(row=1, column=0, sticky='w', pady=(4, 0))
        ttk.Label(n, text=TEXT['image.name']).pack(side='left')
        name = tk.StringVar(self.root)
        e = ttk.Entry(n, textvariable=name, width=30)
        e.pack(side='left', padx=(6, 0))
        text = self.text(f, 70)
        text.grid(row=2, column=0, columnspan=2, sticky='w')
        busy = []

        def picked(_=None):
            p, all_ = one(), v.paths()
            for k, on in (('remove', t.selection()), ('up', p and p != all_[0]), ('down', p and p != all_[-1])): gadget[k].configure(state='normal' if on else 'disabled')
            e.configure(state='normal' if p else 'disabled')
            busy.append(True)
            given = next((n for q, n in v.images if q == p), '')
            if name.get().strip() != given or not p: name.set(given)
            busy.pop()

        def show():
            chosen, by = [p for p in t.selection() if p in v.paths()], {s.path: s for s in v.systems}
            t.delete(*t.get_children())
            for p, n in v.images:
                s = by.get(p) if v.state != 'reading' else None
                t.insert('', 'end', iid=p, text=os.path.basename(p), values=(s.title if s else n, s.found if s else v.wrong.get(p, '') if v.state == 'bad' else TEXT['reading']))
            t.selection_set(chosen)
            t.configure(height=min(max(len(v.images), 3), 8))
            notes = v.notes()
            text.configure(text=v.text if v.state == 'bad' else '\n'.join(notes) or TEXT['takes.volumes'], foreground=BAD if v.state == 'bad' else NOTE if notes else HINT)
            picked()
        name.trace_add('write', lambda *_: None if busy or not one() else v.call(one(), name.get()))
        t.bind('<<TreeviewSelect>>', picked)
        v.shown.append(show)
        self.slots['kickstart'].shown.append(show)
        show()
        f.table, f.name, f.gadget = t, name, gadget       # for test gui
        self.volume_list = f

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
        """the folder a dialog opens in: that of the field's own path (key: a field, or a path), else of the last one chosen"""
        for p in (self.slots[key].value() if key in self.slots else key, self.saved.get('last', '')):
            if p and os.path.exists(p): return p if os.path.isdir(p) else os.path.dirname(p)
        return os.path.expanduser('~')

    def kickstart_version(self):
        """(version, revision) of the Kickstart chosen, without one of the AROS ROM; None when it cannot be read"""
        s = self.slots['kickstart']
        try:
            with open(s.value() if s.value() else os.path.join(A.AROS_DIR, 'aros-rom.bin'), 'rb') as f: return kickstarts.version(f.read(16)) if s.state in ('ok', 'empty') else None
        except (OSError, struct.error): return None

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
    def title(self, key): return label(self.fields[key][0](self.page.get())) if key in self.fields else self.slots[key].title

    def reads(self):
        """the files that a build of the page reads"""
        keys = [k for g in PAGES[self.page.get()][0] for k in g[1] if k != 'qemu']
        return [self.slots[k].value() for k in keys if self.slots[k].value()] + self.kicks.value() + (self.sizes if self.page.get() == 'drive' else self.volumes).paths()

    def dest_set(self):
        """Image File or Hard Drive: the partitions follow the size of the one chosen"""
        if self.dest.get() == 'drive' and self.page.get() == 'drive': self.drives.follow()
        self.changed()

    def on_drive(self): return self.page.get() == 'drive' and self.dest.get() == 'drive'

    def changed(self):
        """the summary is made again: from the fields at once what is missing, then from the tool the size and the room for it"""
        if self.copy: self.copy.gadgets()
        if not self.ready: return
        kind, disk = self.page.get(), None
        self.planned += 1
        self.plan = None
        if self.on_drive():
            self.drives.follow()
            disk = self.drives.chosen()
        self.sizes.fix(disk.size >> 20 if disk else None)
        if not self.child: self.gadgets()
        keys, needed = [k for _, ks in PAGES[kind][0] for k in ks if k not in EMULATOR], PAGES[kind][1]        # those of qemu are for Start in QEMU
        lists = [self.kicks] if kind == 'drive' else [self.volumes, self.kicks]
        bad = [self.title(k) for k in keys if self.slots[k].state == 'bad'] + [s.title for s in lists if s.state == 'bad']
        missing = [self.title(k) for k in needed if k in self.slots and self.slots[k].state == 'empty'] + [self.volumes.title] * ('volumes' in needed and self.volumes.state == 'empty')
        if not self.on_drive(): missing += [label(TEXT[n]) for n, v in (('drawer', self.to[kind]), ('name', self.name[kind])) if not v.get().strip()]
        if bad: return self.sum_up(TEXT['bad'] % ', '.join(bad), BAD)
        if missing: return self.sum_up(TEXT['missing'] % ', '.join(missing), NOTE)
        if any(self.slots[k].state == 'reading' for k in keys) or 'reading' in [s.state for s in lists] or kind == 'drive' and self.sizes.busy: return self.sum_up(TEXT['reading'], HINT)
        if kind == 'drive' and self.sizes.error: return self.sum_up(self.sizes.error, BAD)
        if self.on_drive() and not disk: return self.sum_up(TEXT['reading'] if self.drives.busy else TEXT['missing'] % TEXT['to.drive'], HINT if self.drives.busy else NOTE)
        if kind == 'drive' and self.sizes.why: return self.sum_up(self.sizes.why if self.sizes.why in self.sizes.refused.values() else TEXT['bad'] % self.sizes.why, BAD)
        self.sum_up(TEXT['measuring'], HINT)
        to, name, read = self.to[kind].get().strip(), self.name[kind].get().strip(), self.reads()
        items, systems, version = self.kicks.items if self.kicks.value() else [], list(self.volumes.systems), self.kickstart_version()
        need, mb = (D.needs(self.sizes.plan), self.sizes.plan.drive) if kind == 'drive' else (0, 0)

        def plan():
            if disk: return None, mb, hosttool.room(os.path.join(tempfile.gettempdir(), 'x'), need), disk
            if not os.path.isdir(to): raise Refused(TEXT['nodrawer'] % to)
            if os.path.basename(name) != name: raise Refused(TEXT['notaname'] % name)
            out = os.path.join(to, name)
            out = CD.target(out) if kind == 'cd' else A.target(out)
            hosttool.not_an_input(out, read)
            if kind == 'drive': return out, mb, hosttool.room(out, need), None
            size = CD.size(systems, items, version)
            return out, size, hosttool.room(out, size << 20), CD.installer_base(systems, version)[0].title
        self.work(self.planned, self, plan)

    def answer(self, turn, ok, got):
        """plan's answer (work)"""
        if turn != self.planned: return
        if not ok: return self.sum_up(got, BAD)
        out, mb, free, more = got
        if not out:                                # a hard drive: it can be written to when its identifier stands in the field
            self.plan = got if self.drives.confirmed() else None
            text = TEXT['plan.drive'] % (more.identifier, more.name, mb)
            return self.sum_up(text if self.plan else '%s\n%s' % (text, TEXT['unconfirmed']), '' if self.plan else NOTE)
        self.plan = got
        self.sum_up(TEXT['plan'] % (out, mb, TEXT['before'] if formats.packed(out) else '', free >> 20, TEXT['exists'] if os.path.exists(out) else '') + (TEXT['plan.own'] % more if more else ''), '')

    def sum_up(self, text, colour):
        if not self.building(): self.summary.configure(text=text, foreground=colour or '')
        self.gadgets()

    def building(self): return self.child and self.owner is self

    def gadgets(self):
        self.build_gadget.configure(text=TEXT['stop'] if self.building() else TEXT['build'],
                                    state='normal' if self.building() and not self.stopping or self.plan and not self.child else 'disabled')
        there = not self.child and self.plan and self.plan[0] and os.path.isfile(self.plan[0])
        self.show_gadget.configure(state='normal' if there else 'disabled')
        q = there and not formats.packed(self.plan[0]) and all(self.slots[k].state == 'ok' for k in EMULATOR) and not self.emulator
        self.start_gadget.configure(state='normal' if q else 'disabled')
        if self.copy: self.copy.gadgets()

    def block_copy(self):
        """the window Block Copy, one of it"""
        if not self.copy: self.copy = BlockCopy(self)
        self.copy.top.lift()

    # ---- the build
    def command(self, out):
        """the tool's command line for the fields as they are; out: the image file, None: the hard drive selected"""
        kind, v = self.page.get(), {k: s.value() for k, s in self.slots.items()}
        kicks = (['--kickstarts'] + self.kicks.value() if self.kicks.value() else []) + (['--unknown-kickstarts'] if self.kicks.unknown.get() else [])
        opt = lambda o, k: [o, v[k]] if v[k] else []
        more = opt('--ks', 'kickstart') + opt('--p96', 'p96') + opt('--archives', 'archives')
        if kind == 'cd': return [os.path.join(BOOT, 'mkcd.py'), '--make-parts', '--out', out] + more + self.volumes.arguments() + kicks
        plan = self.sizes.plan
        if out: to = ['--to', out, '--size', str(plan.drive)]
        else:
            d = self.plan[3]
            to = ['--disk', d.name, '--identifier', self.drives.typed.get(), '--entry', str(d.entry)]
        return [os.path.join(BOOT, 'mkdisk.py'), '--make-parts'] + to + plan.arguments() + more + kicks

    def build_or_stop(self):
        self.stop() if self.building() else self.build()

    def build(self):
        out, mb, _, disk = self.plan
        if self.on_drive(): what = disk.identifier
        else: what, disk = out, None
        if out and os.path.exists(out) and not self.ask.confirm(self.root, TEXT['build'], TEXT['ask.replace'] % out, TEXT['replace']): return
        self.save()
        command = self.command(out)
        self.built = self.page.get(), out, mb, disk, what
        self.launch(command, self)
        self.drives.forget()                       # the identifier is to be typed again each time
        if self.building(): self.summary.configure(text=TEXT['building'] % what, foreground='')

    def launch(self, command, owner):
        """a tool in a process beside the window; owner: the window whose output, stopping and ended it uses"""
        self.owner, self.stopping = owner, False
        owner.out.begin()
        flags = {'start_new_session': True} if os.name == 'posix' else {}
        try:
            self.child = subprocess.Popen([sys.executable, '-I', '-u'] + command, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                          text=True, encoding='utf-8', errors='replace', env=dict(os.environ, PYTHONIOENCODING='utf-8'), **flags)
        except OSError as e:
            owner.out.end()
            return owner.outcome(TEXT['nostart'] % (sys.executable, e.strerror), BAD)
        threading.Thread(target=self.reader, args=(self.child,), daemon=True).start()
        self.gadgets()

    def reader(self, p):
        for l in p.stdout: self.answers.put(('line', l))
        self.answers.put(('end', p.wait()))

    @property
    def said(self): return self.out.said

    def say(self, text): self.out.say(text)

    def signal(self, sig):
        try:
            if os.name == 'posix': os.killpg(self.child.pid, sig)
            else: self.child.terminate()
        except (OSError, AttributeError): pass

    def stop(self):
        if not self.child or self.stopping: return
        self.stopping = True
        self.owner.now_stopping()
        self.gadgets()
        self.signal(signal.SIGTERM)
        p = self.child
        self.root.after(STOP_S * 1000, lambda: self.child is p and p.poll() is None and self.signal(getattr(signal, 'SIGKILL', signal.SIGTERM)))

    def now_stopping(self): self.summary.configure(text=TEXT['ending'] % self.built[4])

    def finished(self, status):
        """the tool's end, for the window that started it"""
        owner, stopped = self.owner, self.stopping
        self.child, self.stopping = None, False
        owner.out.end()
        owner.ended(status, stopped)
        self.changed()

    @staticmethod
    def mark(disk, status, out):
        """a hard drive that an operation began to write to and did not end well is incomplete, until one does"""
        if status == 0: Drives.incomplete.discard(disk.entry)
        elif out.begun(): Drives.incomplete.add(disk.entry)

    def ended(self, status, stopped):
        kind, out, mb, disk, what = self.built
        if disk:
            self.mark(disk, status, self.out)
            self.drives.read()
        if status == 0 and disk: self.outcome('\n'.join(l for l in self.said[-3:]), GOOD)
        elif status == 0:
            mb = -(-os.path.getsize(out) >> 20)
            lines = [TEXT['written'] % (out, mb)]
            lines += CD.use(out, mb) if kind == 'cd' else A.use(out) if not self.sizes.plan.bare else []
            self.outcome('\n'.join(lines), GOOD)
        elif stopped and not (disk and self.out.begun()): self.outcome(TEXT['ended'] % what, NOTE)
        else: self.outcome(self.out.last() or TEXT['failed'] % (what, status), BAD)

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
            if self.owner is self: disk, what, gadget = self.built[3], self.built[4], TEXT['end']
            else: disk, what, gadget = self.owner.built[3], self.owner.built[1], TEXT['endcopy']
            if not self.ask.confirm(self.root, TEXT['quit'], TEXT['ask.enddrive'] % what if disk else TEXT['ask.end'], gadget): return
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
