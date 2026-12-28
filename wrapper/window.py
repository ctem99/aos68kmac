"""window.py: the window of wrapper.py ("wrapper.py window"), called aos68kmac: a preinstalled hard drive (../boot/mkdisk.py), as an image file or on a hard
drive attached to this computer, an installer CD (../boot/mkcd.py), both made from the user's own files, and the copy of a disk block by block
(../boot/blockcopy.py). A Kickstart alone
is exported and edited in two windows of their own (kickwin.py). README.md "aos68kmac, the window".

What a file is, what is on a volume image, the Macintosh models, the partitions with their sizes and additions, the names, the
hard drives that may be written to and what is done with an image come from the tool's functions (fields below names them per field), so what the
tool takes later appears here by itself; every other text is in TEXT. A build or a copy is the command drive, cd or copy of wrapper.py in a process
beside the window, ended by SIGTERM, which it answers by removing what it began (hosttool.py run). A hard drive is written to only by such a command, which
the window starts when the user has typed the drive's identifier into an empty field; the tool checks it again (hostdrives.py).
The paths and the partitions are kept in settings_file(), in a directory beside wrapper.py, an identifier or a hard drive never."""
import json, os, queue, re, shutil, signal, struct, subprocess, sys, tempfile, threading
import tkinter as tk
import tkinter.font
from tkinter import filedialog, messagebox, ttk
import wrapper as A
import aros, blockcopy, formats, hostdrives, hosttool, kickstarts, kickwin, layout, media, mkcd as CD, mkdisk as D, volumes
from hosttool import Refused

NAME = 'aos68kmac'
TEXT = {
    # the kinds of image: their entry and what it is
    'drive': 'Preinstalled Hard Drive', 'drive.what': 'Hard drive with partitions from volume images, for data and for the Macintosh, made on this computer',
    'cd': 'Installer CD', 'cd.what': 'ISO image with the installer and its Workbench partitions',
    # labels
    'tab.volumes': 'Volumes', 'tab.media': 'Floppies and CD', 'tab.partitions': 'Partitions', 'tab.compat': 'Compatibility', 'tab.kicks': 'Kickstarts', 'tab.target': 'Destination', 'tab.emulator': 'QEMU',
    'tab.copy': 'Copy', 'marked': '%s !',
    'model': 'Macintosh model:', 'volumes': 'Volume images', 'image': 'Image file',
    'kickstarts': 'DEVS:Kickstarts', 'kickstart': 'Kickstart:', 'p96': 'Picasso96:', 'archives': 'Additions, archives:',
    'macrom': 'Macintosh ROM:', 'program': 'QEMU program:', 'drawer': 'Drawer:', 'name': 'Name:', 'id': 'SCSI ID:', 'format': 'Format:', 'empty': 'Empty hard drive (MB):',
    'drive.mb': 'Hard drive (MB):', 'compat': 'Additions for this Macintosh (* recommended)',
    'column.boot': 'Boot', 'column.contents': 'Contents', 'column.volume': 'Name', 'column.size': 'Size (MB)',
    'column.file': 'File', 'column.name': 'Name', 'column.what': 'Kickstart', 'column.volume.is': 'Volume', 'image.name': 'Name:',
    # where it goes
    'to.file': 'Image File', 'to.drive': 'Hard Drive', 'destination': 'Destination', 'copy.source': 'Source', 'copy.path': 'Image file:', 'identifier': 'Identifier:',
    'column.id': 'Identifier', 'column.bytes': 'Size', 'column.bus': 'Connection', 'column.volumes': 'Volumes',
    # gadgets and menu
    'file': 'File...', 'files': 'Files...', 'folder': 'Drawer...', 'remove': 'Remove', 'up': 'Up', 'down': 'Down', 'build': 'Build', 'stop': 'Stop', 'show': 'Show File', 'start': 'Start in QEMU',
    'new': 'New Partition', 'delete': 'Delete Partition', 'whole': 'Use Entire Drive', 'fit': 'Fit Sizes', 'all': 'All', 'none': 'None', 'recommended': 'Recommended', 'update': 'Update List',
    'replace': 'Replace', 'end': 'End Build', 'endcopy': 'End Copy', 'cancel': 'Cancel', 'about': 'About %s', 'quit': 'Quit', 'copy': 'Copy',
    # what a field takes, as long as it is empty
    'takes': 'Accepted: %s', 'takes.default': 'Accepted: %s. Default: %s', 'noadditions': 'none, without %s', 'graphics': 'Macintosh Graphics', 'archived': 'Internet (AmiTCP), Macintosh MIDI Ports, Kermit File Transfer, Disk Image Files, Disk Image Window and AHI Sound',
    'takes.p96': 'Picasso96 2.0, LhA archive or drawer', 'takes.kickstart': 'Kickstart image', 'takes.kickstart.drive': 'Accepted: Kickstart image; %s: the ROM of AROS (below)', 'takes.macrom': 'ROM image of the %s', 'takes.qemu': '%s with the machine %s',
    # AROS (../boot/aros.py)
    'aros': 'AROS', 'aros.none': 'Not there: AROS for 68k Amigas, ROM and system. Accepted: its latest release, by download from the AROS project; its package, AROS-...-amiga-m68k-boot-iso.zip',
    'aros.is': '%s. Package: %s', 'aros.latest': 'Latest Release...', 'aros.package': 'Package...', 'aros.use': 'Use for Image', 'aros.developer': 'Drawer Developer (for programmers, about 300 MB)',
    'aros.asked': 'Latest release: being looked for', 'aros.same': '%s\nThe latest release: %s', 'aros.ask': '%s\n\nROM and system are loaded into %s.', 'aros.ask.newer': '%s\n\nIt takes the place of the one there: %s, in %s.',
    'aros.download': 'Download', 'aros.busy': 'AROS: being loaded', 'aros.taking': 'AROS: being read', 'aros.stopped': 'Not loaded: AROS (ended)', 'aros.cd': 'Not accepted: AROS for an installer CD (the installer gives the hard drive the Kickstart of the CD)',
    'takes.volumes': 'Accepted: volume images (FFS or OFS)', 'media': 'Floppy and CD images', 'column.media.is': 'Contents',
    'takes.media': 'Accepted: floppy images of 880 KB, raw or compressed, and one CD image (2048-byte or raw sectors, alone or by its .cue or .ccd). '
                   'The first floppy image is in DF0: when the Macintosh starts; all lie on the partition Floppies, from which they are changed. A CD gets a boot floppy disk where its files have one',
    'media.drive': 'Not accepted: Floppy and CD images on a hard drive (the files that start them are made beside an image file)',
    'media.packed': 'Not accepted: Floppy and CD images with a compressed image file (the hard drive that they start with is not compressed)', 'plan.own': "\nInstaller's own Workbench: from %s",
    'takes.kickstarts': 'Accepted: Kickstart images, .RTB files, rom.key, drawers and LhA archives of them', 'takes.image': 'disk image, raw or compressed (.gz, .zip, .xz)',
    'p96.is': 'Picasso96 2.0, %d files',
    # the partitions, in the installer's words (boot/amiga/installer.c)
    'volume': 'Volume Image...', 'work': 'Work (empty, for data)', 'mac': 'Macintosh (HFS, for data)', 'unformatted': 'Not formatted', 'addimage': 'Add Image...',
    'volume.file': 'Volume image', 'volume.is': '%s (%s)', 'part.text': 'Partition %d: %s\n%s', 'part.none': 'not formatted',
    'bar.mac': 'Macintosh part', 'bar.free': 'Unused', 'bar.lost': 'Above 4 GB, not for AmigaOS', 'bar.mb': '%d MB', 'bar.part': '%d %s',
    'part.files': '%d MB in use', 'part.empty': 'empty', 'part.mac': 'Macintosh volume, empty', 'left': '%d MB unused', 'nosize': 'not a number of MB', 'unread': 'Volume image: not read', 'part': 'partition %d (%s)',
    'boots': '%s. Boot partition: %s',  'macwrites': 'The volumes with a startup write to the Macintosh volumes.',
    # the additions
    'allparts': 'All Volumes', 'star': '%s *', 'needs': '%s. Needs: %s', 'always': '%s. Always installed', 'lacks': '%s. %s', 'is.in': '%s. On the volume already',
    'nowb': 'No volume with a startup', 'numbered': '%d %s',
    # the hard drives
    'nodrives': 'No hard drive that can be written to is attached', 'nosources': 'No disk that can be read is attached', 'choose': 'Hard drive: to be selected in the list',
    'erased': '%s (%s): %s bytes, %s. Erased: %s', 'novolumes': 'all blocks, no volume known to macOS', 'readfrom': '%s (%s): %s bytes, %s. Volumes: %s', 'novolume': 'none known to macOS',
    'confirm': 'To be typed: the identifier, as in the list', 'mounted': 'mounted image', 'incomplete': '%s, incomplete',
    'plan.drive': '%s (%s): partitions of %d MB. Everything on the hard drive is erased.', 'unconfirmed': 'Not given: Identifier',
    # Copy
    'copy.isfile': 'Image of %s bytes%s', 'copy.ours': ', partitions fitted to a larger hard drive', 'copy.small': 'Not accepted: %s (%s bytes; the source has %s)', 'copy.blocks': 'Not accepted: %s (blocks of %d bytes, not 512)', 'copy.ready': 'From: %s\nTo: %s',
    'copying': 'Being copied: %s', 'copy.ended': 'Not written: %s (copy ended)',
    # Kickstart Export and Kickstart Editor (kickwin.py)
    'export': 'Kickstart Export', 'editor': 'Kickstart Editor', 'export.open': 'Kickstart Export...', 'editor.open': 'Kickstart Editor...', 'kick.file': 'File:',
    'takes.sources': 'Kickstart file, volume image (DEVS:Kickstarts) or disk image, raw or compressed (.gz, .zip, .xz)', 'nodrawer.file': 'Not found: %s (drawer of the file)', 'file.written': 'Written: %s',
    'ask.file': '%s\n\nThe file exists. It is to be replaced.',
    'export.form': 'Contents', 'export.asis': 'As in the file', 'export.adapted': 'As a disk image starts from it (decrypted, in byte order, with the changes of this port)', 'export.size': 'Size:',
    'export.size.None': 'As it is', 'export.size.256': '256 KB', 'export.size.512': '512 KB', 'export.size.1024': '1024 KB', 'export.swap': 'Bytes of each word swapped, for an EPROM programmer',
    'export.pair': 'Two files for two chips: the first word of each long (_hi) and the second (_lo)', 'export.name': 'Kickstart-%d.%d.rom', 'export.plan': 'To: %s, %s bytes.', 'export.do': 'Export', 'export.writing': 'Being written',
    'edit.open': 'Open...', 'edit.used': 'Open Selected Kickstart', 'edit.undo': 'Undo', 'edit.redo': 'Redo', 'edit.undo.done': 'Undone: %s', 'edit.redo.done': 'Made again: %s', 'edit.close': 'Close',
    'edit.discard': 'Discard Changes', 'ask.unsaved': 'The image has %s. What is not saved is lost.',
    'edit.header': '$%06X: version %d.%d, start address $%06X', 'edit.right': 'checksum right', 'edit.wrong': 'checksum wrong', 'edit.nosum': 'no checksum', 'edit.unsaved': ', not saved',
    'edit.tab.modules': 'Modules', 'edit.tab.bytes': 'Bytes', 'edit.tab.compare': 'Comparison', 'edit.tab.changes': 'Changes',
    'edit.column.module': 'Module', 'edit.column.address': 'Address', 'edit.column.bytes': 'Bytes', 'edit.column.version': 'Version', 'edit.column.type': 'Type', 'edit.column.priority': 'Priority',
    'edit.column.flags': 'Flags', 'edit.column.state': 'State', 'edit.column.id': 'ID string', 'edit.piece': '(no RomTag)', 'edit.free': '(free)', 'edit.state.on': 'On', 'edit.state.off': 'Off',
    'edit.off': 'Switch Off', 'edit.on': 'Switch On', 'edit.extract': 'Extract...', 'edit.replace': 'Replace...', 'edit.move': 'Move', 'edit.remove': 'Remove', 'edit.add': 'Add...', 'edit.tobytes': 'Show Bytes',
    'edit.target': 'Address for Move, Replace and Add:', 'edit.whole': 'Whole piece, with all modules in it', 'edit.raw': 'Raw bytes, no load file', 'edit.fields': 'RomTag',
    'edit.name.field': 'Name:', 'edit.id.field': 'ID string:', 'edit.version.field': 'Version:', 'edit.type.field': 'Type:', 'edit.priority.field': 'Priority:', 'edit.change': 'Change',
    'edit.version.header': 'Version of the image:', 'edit.sethead': 'Set Version', 'edit.shares': 'In one piece with: %s', 'edit.fixed': 'Not movable (the places of its addresses are not known)',
    'edit.same': 'Not changed: the fields hold what the image has',
    'edit.extracted': 'Written: %s (load file)', 'edit.extracted.raw': 'Written: %s (raw bytes, linked for $%06X)',
    'edit.address': 'Address:', 'edit.show': 'Show', 'edit.previous': 'Previous', 'edit.next': 'Next', 'edit.search.for': 'Search for:', 'edit.astext': 'Text', 'edit.ashex': 'Hexadecimal', 'edit.search': 'Search',
    'edit.found': 'Next Match', 'edit.hits': 'Found: %s (%s)', 'edit.nohit': 'Not found: %s', 'edit.outside': 'Not shown: $%06X (outside the image)', 'edit.spot': '$%06X: %s (from $%06X, %s)',
    'edit.spot.module': 'module', 'edit.spot.piece': 'piece without a RomTag', 'edit.spot.free': 'free', 'edit.spot.footer': 'footer with size and checksum', 'edit.spot.unknown': 'of no module known',
    'edit.bytes': 'Bytes from the address', 'edit.hex': 'Hexadecimal:', 'edit.text': 'Text:', 'edit.length': 'Not changed: the bytes (%s of text for %s)',
    'edit.with': 'Compared with:', 'edit.compare': 'Compare With...', 'edit.column.what': 'Difference', 'edit.column.here': 'Image', 'edit.column.there': 'Compared file', 'edit.absent': 'none',
    'edit.modules.differ': '%s different', 'edit.runs.differ': '%s of different bytes', 'edit.first': 'Listed: the first %d runs', 'edit.equal': 'No difference', 'edit.only.here': 'only in the image', 'edit.only.there': 'only in the compared file',
    'edit.differs.id': 'ID string', 'edit.differs.version': 'version', 'edit.differs.type': 'type', 'edit.differs.priority': 'priority', 'edit.differs.flags': 'flags', 'edit.differs.on': 'state', 'edit.differs.address': 'address',
    'edit.differs.size': 'size', 'edit.differs.contents': 'contents',
    'edit.savelist': 'Save List...', 'edit.apply': 'Apply List...', 'edit.undone': '%s (undone)',
    'edit.limit': 'A saved image has a checksum of its own. When it is opened again, its modules can no longer be moved or extracted as load files, as the places of their addresses are found by the checksum of the original. '
                  'The original file and the list of changes keep both.',
    'edit.save': 'Save As...', 'edit.name': '%s-edited.rom', 'edit.use': 'Use for Image', 'edit.list': 'Add to DEVS:Kickstarts', 'edit.first.saved': '%s...',
    'edit.in.use': 'Kickstart of the image to be built: %s', 'edit.in.list': 'In the list of DEVS:Kickstarts: %s',
    'count.byte.one': '%s byte', 'count.byte.many': '%s bytes', 'count.change.one': '%s change', 'count.change.many': '%s changes', 'count.place.one': '%s place', 'count.place.many': '%s places',
    'count.module.one': '%s module', 'count.module.many': '%s modules', 'count.run.one': '%s run', 'count.run.many': '%s runs', 'count.character.one': '%s character', 'count.character.many': '%s characters',
    # states and messages
    'reading': 'Being read', 'measuring': 'Size: being calculated', 'plan': '%s\nSize: %d MB%s. Free: %d MB.%s', 'before': ' before compression', 'exists': ' The file exists.',
    'missing': 'Not given: %s', 'bad': 'Not accepted: %s', 'nodrawer': 'Not found: %s (drawer of the image)', 'notaname': 'Not accepted: %s (a file name without a drawer is taken)',
    'notcopied': 'Not copied: %s', 'notopened': 'Not opened: the window (%s)', 'notread': 'Not read: %s',
    'building': 'Being built: %s', 'ending': 'Being ended: %s', 'written': 'Written: %s (%d MB)', 'ended': 'Not written: %s (build ended)', 'failed': 'Not written: %s (exit %d)',
    'nostart': 'Not started: %s (%s)', 'started': 'Started: QEMU, by the command above. The command is in the script %s.', 'notrunning': 'Not running: QEMU (exit %d: %s)',
    'nomessage': 'no message', 'notbuilt': 'not made yet: Build', 'notmb': 'Not accepted: "%s" (hard drive size, a whole number of MB)', 'notkept': 'Not saved: %s (%s)', 'notshown': 'Not opened: %s (%s)',
    'ask.replace': '%s\n\nThe file exists. It is to be replaced when the new image is complete.', 'ask.script': '%s\n\nThe file exists. It is to be replaced by the script that starts this image.',
    'ask.end': 'The image is not complete. No image is written when the build is ended.', 'ask.enddrive': '%s\n\nThe hard drive is not complete. It is left incomplete when the operation is ended.',
    'about.text': 'Preinstalled hard drives and installer CDs of AmigaOS for 68k Macintosh computers',
}
FORMATS = {'.hda': '.hda (raw)', '.img': '.img (raw)', '.img.gz': '.img.gz (gzip)', '.img.zip': '.img.zip (zip)', '.img.xz': '.img.xz (xz)'}
GOOD, BAD, NOTE, HINT = '#2e8b57', '#d0342c', '#b36b00', '#808080'
WIDTH = 800                                        # of the window at first, in points
STOP_S = 20                                        # a tool that has not ended so long after SIGTERM is killed


def settings_file():
    if os.environ.get('AOSMAC_SETTINGS'): return os.environ['AOSMAC_SETTINGS']
    return os.path.join(A.HERE, NAME + '-settings', 'window.json')        # beside wrapper.py, nowhere else


# ---- the fields
def label(text): return text.rstrip(':')


def fields(model):
    """per key: label, how it is chosen (file, folder or both), the tool's function that says what the file is or refuses it, the text shown while it is
    empty, the path it has before one is chosen (used when it exists); label and text by the kind of image. model(): the key of wrapper.MODELS chosen"""
    x, takes = TEXT, lambda t: lambda kind: TEXT['takes'] % (t() if callable(t) else t)
    either = lambda text, without: lambda kind: x['takes.default'] % (text, without) if kind == 'drive' else x['takes'] % text
    same = lambda text: lambda kind: text
    names = ', '.join(n for _, n in CD.ARCHIVES)
    f = {
        'kickstart': (same(x['kickstart']), 'file', lambda p: A.kickstart(p)[1], lambda kind: x['takes.kickstart.drive'] % aros.WORD if kind == 'drive' else x['takes'] % x['takes.kickstart'], CD.KS),
        'p96': (same(x['p96']), 'both', lambda p: x['p96.is'] % len(CD.picasso96(p)), either(x['takes.p96'], x['noadditions'] % x['graphics']), A.module('p96_install', os.path.join(A.BOOT, 'p96', 'install.py')).P96),
        'archives': (same(x['archives']), 'folder', CD.archives, either(names, x['noadditions'] % x['archived']), CD.ARCHIVES_AT),
        'macrom': (same(x['macrom']), 'file', lambda p: A.mac_rom(p, model()), takes(lambda: x['takes.macrom'] % A.MODELS[model()]['name']), None),
        'qemu': (same(x['program']), 'file', lambda p: A.qemu_version(p, model()), takes(lambda: x['takes.qemu'] % (A.QEMU, A.MODELS[model()]['machine'])), A.find_qemu() or ''),
    }
    return f


EMULATOR = ('macrom', 'qemu')
MADE_OF = ('kickstart', 'p96', 'archives', 'volumes', 'kicks')        # what the partitions and their additions are read from
# the kinds of image and what a build of each is held back without
PAGES = {'drive': ('kickstart',), 'cd': ('kickstart', 'p96', 'archives', 'volumes')}
# the tabs in the order of the work: the kinds of image that each has a meaning for, and its fields
TABS = {'volumes': (('drive', 'cd'), ('kickstart',)), 'media': (('drive',), ()), 'partitions': (('drive',), ()), 'compat': (('drive', 'cd'), ('p96', 'archives')), 'kicks': (('drive', 'cd'), ()),
        'target': (('drive', 'cd'), ()), 'emulator': (('drive', 'cd'), EMULATOR), 'copy': (('drive', 'cd'), ())}
READ = [k for _, keys in TABS.values() for k in keys if k not in EMULATOR]        # the fields that a build reads


def whole_number(text):
    try: return int(text)
    except ValueError: return -1


def grouped(n): return '{:,}'.format(n)


class Dialogs:
    """what the window asks: files and folders in the system's own dialogs"""

    def file(self, title, folder): return filedialog.askopenfilename(title=title, initialdir=folder)
    def files(self, title, folder): return filedialog.askopenfilenames(title=title, initialdir=folder)
    def folder(self, title, folder): return filedialog.askdirectory(title=title, initialdir=folder, mustexist=True)

    def save(self, title, folder, name):
        """a file to be written; the system's dialog asks before one that exists is replaced"""
        return filedialog.asksaveasfilename(title=title, initialdir=folder, initialfile=name)

    def confirm(self, root, title, text, gadget):
        """a requester with two gadgets, the operation by its name and Cancel, which tk_messageBox does not have on the Mac"""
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

    def __init__(self, win, paths):
        self.paths, self.items = list(paths), []
        super().__init__(win, 'kicks', TEXT['kickstarts'], None)

    def value(self): return list(self.paths)

    def read(self):
        self.timer = None
        paths = self.value()
        if paths: self.win.work(self.turn, self, lambda: kickstarts.collect(paths))

    def answer(self, turn, ok, got):
        if turn != self.turn: return
        self.items = got if ok else []
        self.put('ok' if ok else 'bad', '' if ok else got)


class Disks(Slot):
    """the floppy and CD images for the installer of a system, a list in the user's order: read together (media.Media), as one CD is taken and the first
    floppy image goes into DF0:; taken: the Media, which the partitions get"""

    def __init__(self, win, paths):
        self.paths, self.taken = list(paths), media.Media()
        super().__init__(win, 'media', TEXT['media'], None)

    def value(self): return list(self.paths)

    def read(self):
        self.timer = None
        paths = self.value()
        if paths: self.win.work(self.turn, self, lambda: media.Media(paths))

    def answer(self, turn, ok, got):
        if turn != self.turn: return
        self.taken = got if ok else media.Media()
        self.put('ok' if ok else 'bad', '' if ok else got)

    def put(self, state, text):
        if state == 'empty': self.taken = media.Media()
        if state != 'reading': self.win.sizes.media_set(self.taken)
        super().put(state, text)

    def add(self, paths):
        new = [p for p in paths or () if p not in self.paths]
        if new:
            self.win.saved['last'] = new[-1]
            self.paths += new
            self.changed()

    def remove(self, paths):
        self.paths = [p for p in self.paths if p not in paths]
        self.changed()

    def move(self, path, by):
        at = self.paths.index(path)
        if 0 <= at + by < len(self.paths):
            self.paths.insert(at + by, self.paths.pop(at))
            self.changed()


class Volumes(Slot):
    """the volume images, a list in the user's order: [path, name or '']; one image is one row. systems: mkcd.System of those that can be read. An installer CD has them all; on a
    hard drive each gets a partition when it comes into the list, which goes with it"""

    def __init__(self, win, images):
        self.images, self.systems, self.wrong = [list(i) for i in images], [], {}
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
        """([System], {path: why it is not taken}). In the worker's thread"""
        good, wrong = [], {}
        for p, name in given:
            i = self.win.made.image(p)
            if isinstance(i, D.Image): good.append((i.found, name))
            else: wrong[p] = i
        return CD.named([f for f, _ in good], [n for _, n in good]), wrong

    def answer(self, turn, ok, got):
        if turn != self.turn: return
        if ok: self.systems, self.wrong = got
        self.put('ok' if ok and not self.wrong else 'bad', got if not ok else '\n'.join(self.wrong.values()))

    def notes(self):
        """what keeps a system from starting with the Kickstart chosen, or a part of the port from working on it"""
        return [l for s in self.systems for l in s.found.notes(self.win.kickstart_version())] if self.state == 'ok' else []

    def arguments(self): return [a for p, n in self.images for a in ['--hdf', p] + ['--name=' + n] * bool(n)]

    # ---- changed by the user
    def add(self, paths):
        new = [p for p in paths or () if p not in self.paths()]
        if new:
            self.win.saved['last'] = new[-1]
            self.images += [[p, ''] for p in new]
            self.win.sizes.attached(new)
            self.changed()

    def remove(self, paths):
        self.images = [i for i in self.images if i[0] not in paths]
        self.win.sizes.removed(paths)
        self.changed()

    def entry(self, path):
        """an image in the list of what a partition can hold: the name of its volume and its file"""
        s = next((s for s in self.systems if s.path == path), None)
        return TEXT['volume.is'] % (s.title, os.path.basename(path)) if s else os.path.basename(path)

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
        """the MB before the first partition; as measured without a Kickstart or the compiled parts"""
        if not ks or hosttool.lacking(D.BUILD, hosttool.PARTS): return 28 if ks == aros.WORD else 27
        at = (self.stamp(aros.need().rom if ks == aros.WORD else ks), self.stamp(os.path.join(D.BUILD, 'cart.bin')))
        if at not in self.parts: self.parts[at] = D.mac_part(D.BUILD, ks)[1]
        return self.parts[at]

    def read(self, paths, ks, p96, archives, kicks):
        """({path: Image or why there is none}, [Addition], MB of the Mac part)"""
        images = {p: self.image(p) for p in paths}
        return images, D.additions([i for i in images.values() if isinstance(i, D.Image)], p96 and CD.picasso96(p96), archives, kicks)[0], self.first(ks)


class Partitions:
    """the partitions of the hard drive (mkdisk.Plan, whose rules are the installer's): a row for each, the bar, the gadgets below it; and the additions of the
    volumes with a startup. Until the user changes one they are the proposal"""

    def __init__(self, win, saved):
        self.win, self.made, self.turn, self.setting = win, win.made, 0, False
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
        now = [{'kicks': w.kicks, 'volumes': w.volumes}.get(k) or s[k] for k in MADE_OF]
        if any(x.state == 'reading' for x in now): return
        v = {k: s[k].value() if s[k].state == 'ok' else '' for k in MADE_OF if k in s}
        paths, items = self.paths(), list(w.kicks.items) if w.kicks.state == 'ok' else []
        w.work(self.turn, self, lambda: self.made.read(paths, v['kickstart'], v['p96'], v['archives'], items))

    def paths(self):
        """the volume images in the list and those of the partitions, each once"""
        return list(dict.fromkeys(self.win.volumes.paths() + [p.path for p in self.plan.parts if p.volume and p.path]))

    def media_set(self, taken):
        """other floppy and CD images: the partition Floppies, and in the proposal the empty partition Workbench for their installer"""
        if taken is self.plan.media: return
        self.plan.media = taken
        self.read()

    def answer(self, turn, ok, got):
        if turn != self.turn: return
        self.busy = False
        if not ok: self.error = got
        else:
            images, adds, self.plan.full = got
            self.plan.rom = self.win.kickstart_version()
            self.refused = {p: i for p, i in images.items() if not isinstance(i, D.Image)}
            self.plan.use([i for i in images.values() if isinstance(i, D.Image)], adds)
            for p, on in zip(self.plan.parts, self.kept):
                if not p.workbench: continue
                self.plan.level([p], 'NONE')
                for k in on:
                    if k in self.plan.add: self.plan.choose(p, k, True)
            self.kept = []
            if not self.touched:                   # the proposal: a partition for each volume image and Work
                self.plan.propose()
                for p in self.win.volumes.paths():
                    if p in self.plan.images: self.plan.new(D.VOLUME, p)
            self.plan.auto()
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
        self.field = self.drive_entry              # that of what is wrong first
        self.line = ttk.Label(top)
        self.line.pack(side='left', padx=8, pady=(4, 0))
        outer, self.table, self.rows_seen = self.win.scrolled(f, 150)
        outer.pack(fill='both', expand=True, pady=(6, 0))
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
        self.about = self.win.text(f, 75)
        self.about.pack(anchor='w', pady=(6, 0))
        self.note = self.win.text(f, 75)
        self.note.pack(anchor='w', pady=(6, 0))
        self.draw_rows()

    def contents_text(self, p):
        """what a partition holds"""
        return self.win.volumes.entry(p.path) if p.volume else TEXT[KINDS[p.contents]]

    def entries(self):
        """[(entry, contents, path)] for a partition: each volume image in the list, another one, Work, Mac, nothing"""
        v = self.win.volumes
        return [(v.entry(p), D.VOLUME, p) for p in v.paths()] + [(TEXT[t], k, '') for k, t in KINDS.items()]

    def draw_rows(self):
        """the rows anew: a partition more or less, or other contents"""
        if not hasattr(self, 'table'): return
        t = self.table
        for x in t.winfo_children(): x.destroy()
        for c, k in enumerate(('column.boot', None, 'column.contents', 'column.volume', 'column.size')):
            if k: ttk.Label(t, text=TEXT[k], foreground=HINT).grid(row=0, column=c, sticky='w', padx=(0, 8))
        self.rows, entries = [], self.entries()
        for i, p in enumerate(self.plan.parts):
            r = dict(part=p, name=tk.StringVar(t, p.name), mb=tk.StringVar(t, str(p.mb)))
            r['boot'] = ttk.Radiobutton(t, variable=self.boot, value=i, command=self.boot_set)
            r['number'] = ttk.Label(t, text='%d' % (i + 1), width=3, anchor='e')
            r['contents'] = ttk.Combobox(t, state='readonly', width=24, values=[e[0] for e in entries])
            r['contents'].set(self.contents_text(p))
            r['contents'].bind('<<ComboboxSelected>>', lambda _, r=r: self.contents_set(r, *entries[r['contents'].current()][1:]))
            r['entry'], r['size'] = ttk.Entry(t, textvariable=r['name'], width=18), ttk.Entry(t, textvariable=r['mb'], width=7)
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
        self.win.root.after_idle(self.in_view)

    def in_view(self):
        """the row of the partition selected into view"""
        r = next((r for r in self.rows if r['part'] is self.sel), None)
        if r and r['size'].winfo_exists(): self.rows_seen(r['size'])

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
        self.field, boot = self.drive_entry, p.starter()
        self.boot.set(p.parts.index(boot) if boot else -1)
        for i, (r, no, l) in enumerate(zip(self.rows, wrong, sizes)):
            x = r['part']
            if x.mb < 0: no = TEXT['nosize']
            if x.volume and not x.image: no = TEXT['reading' if self.busy else 'unread']
            r['state'].configure(text=no or (TEXT['part.files'] % l.files if x.volume else TEXT[{layout.MAC: 'part.mac', layout.WORK: 'part.empty'}.get(x.contents, 'part.none')]), foreground=BAD if no else HINT)
            r['boot'].configure(state='normal' if x.volume else 'disabled')
            r['number'].configure(font=('TkDefaultFont', 13, 'bold') if x is self.sel else 'TkDefaultFont')
            if no and not self.why: self.why, self.field = self.refused.get(x.path) or TEXT['part'] % (i + 1, no), r['contents' if x.volume and not x.image else 'size']
        left = p.left() if p.drive >= 0 else 0
        self.line.configure(text=TEXT['nosize'] if p.drive < 0 else TEXT['left'] % left if left > 0 else '', foreground=BAD if p.drive < 0 else HINT)
        self.drive_entry.configure(state='disabled' if self.fixed is not None else 'normal')
        if p.drive < 0: self.why, self.field = '%s (%s)' % (label(TEXT['drive.mb']), TEXT['nosize']), self.drive_entry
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
        self.about.configure(text=TEXT['part.text'] % (p.parts.index(x) + 1, *about) if about else '\n', foreground=BAD if about and x.path in self.refused else GOOD)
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
        f = plan.floppies()
        if f: blocks.append((TEXT['bar.part'] % (len(plan.parts) + 1, f.name), f.mb, f.mb, '#ffffff', None))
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

    def contents_set(self, r, kind, path):
        """another content; a volume image that is not in the list is chosen in a requester and comes into it, and without a file the content stays"""
        p = self.sel = r['part']
        other = kind == D.VOLUME and not path
        if other: path = self.win.ask.file(TEXT['volume.file'], self.win.folder_of(p.path))
        if other and not path or (kind, path) == (p.contents, p.path):
            r['contents'].set(self.contents_text(p))
            return self.show()
        self.plan.set_contents(p, kind, path)
        self.touched = True
        if other: self.win.volumes.add([path])
        self.edited(True)

    def add_image(self):
        """further volume images into the list, each with a partition"""
        self.win.volumes.add(self.win.ask.files(TEXT['volume.file'], self.win.folder_of('')))

    def attached(self, paths):
        """volume images that came into the list: a partition for each that none is made from, before the empty ones"""
        if not self.touched: return
        for p in paths:
            if self.plan.can_add() and not any(x.path == p for x in self.plan.parts): self.sel = self.plan.new(D.VOLUME, p)
        self.plan.auto()
        self.draw_rows()

    def removed(self, paths):
        """volume images that went out of the list: their partitions with them"""
        for p in [p for p in self.plan.parts if p.volume and p.path in paths]: self.plan.drop(p)
        if self.sel not in self.plan.parts: self.sel = self.plan.parts[0] if self.plan.parts else None
        self.plan.auto()
        self.draw_rows()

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
        self.text = self.win.text(f, 110)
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
        self.show()

    def names(self):
        if not hasattr(self, 'list'): return
        rows, plan = self.listed(), self.parts.plan
        self.list.delete(0, 'end')
        for p in rows: self.list.insert('end', TEXT['allparts'] if p is None else TEXT['numbered'] % (plan.parts.index(p) + 1, p.name))
        if rows: self.list.selection_set(rows.index(self.at))

    def offered(self):
        """the additions made for what is on one of the volumes selected at least (mkdisk.Plan shown)"""
        plan, parts = self.parts.plan, self.chosen()
        return [a for a in plan.adds if not parts or any(a in plan.shown(p) for p in parts)]

    def draw_marks(self, keys):
        for x in self.frame.winfo_children(): x.destroy()
        self.marks, self.drawn = {}, keys
        adds = sorted(self.offered(), key=lambda a: a.place)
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
        keys = tuple((a.key, a.title) for a in self.offered())
        if keys != self.drawn: self.draw_marks(keys)
        for k, m in self.marks.items():
            of = [p for p in parts if plan.add[k] in plan.shown(p)]
            a, on = plan.add[k], sum(k in p.on for p in of)
            m.state(['!alternate', 'selected' if on == len(of) and on else '!selected'])
            if 0 < on < len(of): m.state(['alternate'])
            m.state(['disabled' if a.essential or not parts or all(plan.missing(p, k) for p in parts) else '!disabled'])
        for g in self.gadget.values(): g.configure(state='normal' if parts and self.marks else 'disabled')
        self.tell(self.key)

    def tell(self, key):
        """the text of an addition, with what it needs, what is missing beside it or why it cannot be chosen (installer.c)"""
        self.key, plan, parts = key, self.parts.plan, self.chosen()
        a = plan.add.get(key) if key in self.marks else None
        if a: parts = [p for p in parts if a in plan.shown(p)]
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
        for c, h, n in (('#0', TEXT['column.id'], 230), ('size', TEXT['column.bytes'], 90), ('bus', TEXT['column.bus'], 150), ('volumes', TEXT['column.volumes'], 120)):
            t.heading(c, text=h, anchor='w')
            t.column(c, width=n, stretch=c == 'volumes')
        win.listed(t).grid(row=0, column=0, sticky='nsew')
        t.bind('<<TreeviewSelect>>', lambda _: self.picked())
        ttk.Button(f, text=TEXT['update'], width=10, command=self.read).grid(row=0, column=1, sticky='n', padx=(6, 0))
        self.text = win.text(f, 110)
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
        self.result = win.text(f, 75)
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
    """the tab Copy: a source (an image file, a disk attached or mounted), a destination (a disk attached or mounted; from a disk a new image file too),
    Copy (blockcopy.py). Its output is the window's; the disks are read when the tab is seen first"""

    def __init__(self, win, f):
        self.win, self.ready, self.built, self.seen, self.go, self.out = win, False, None, False, None, win.out
        t = win.root
        f.columnconfigure(0, weight=1)
        s, self.bytes = win.saved.get('copy') or {}, {}
        self.source, self.to = tk.StringVar(t, 'file'), tk.StringVar(t, 'drive')
        self.slot = Slot(win, 'copy', label(TEXT['copy.path']), self.image, s.get('path', '') if os.path.isfile(s.get('path', '')) else '')
        self.offered = ''                          # the image built last, the source until another one is chosen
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
        self.path_text = win.text(g, 220)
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
        self.ready = True
        for v in (self.drawer, self.name): v.trace_add('write', lambda *_: self.changed())
        self.from_radio.show(False)
        self.to_radio.show(False)
        self.slot.changed()

    def show(self):
        """the tab is seen"""
        if self.seen: return
        self.seen = True
        self.from_drives.read()
        self.to_drives.read()

    def offer(self, path):
        if self.slot.value() in ('', self.offered): self.slot.var.set(path)
        self.offered = path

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
        if self.seen: self.to_drives.follow()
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
        there = not d and os.path.lexists(to)
        if there and not self.win.ask.confirm(self.win.root, TEXT['copy'], TEXT['ask.replace'] % to, TEXT['replace']): return
        self.built = self.go
        self.win.launch(['copy'] + args + ['--replace'] * there, self)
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


class Aros:
    """AROS for an image, on the tab Volumes: what of it is kept beside the tool (../boot/aros.py), its latest release, a package that is there. ROM and system are taken from
    the same package; the network is used when Latest Release is chosen, and nothing is loaded before the user has seen what and from where"""

    def __init__(self, win, page):
        self.win, self.turn, self.frame = win, 0, ttk.LabelFrame(page, text=TEXT['aros'], padding=(10, 4, 10, 6))
        self.text = win.text(self.frame, 95)
        self.text.pack(anchor='w')
        g = ttk.Frame(self.frame)
        g.pack(anchor='w', pady=(6, 0))
        self.gadget = {k: ttk.Button(g, text=TEXT['aros.' + k], command=c) for k, c in (('use', self.use), ('latest', self.latest), ('package', self.package))}
        for b in self.gadget.values(): b.pack(side='left', padx=(0, 6))
        self.developer = tk.BooleanVar(win.root)
        self.mark = ttk.Checkbutton(g, text=TEXT['aros.developer'], variable=self.developer, command=self.remake)
        self.mark.pack(side='left', padx=(6, 0))
        self.asking = False
        self.read()

    @property
    def out(self): return self.win.out

    def read(self):
        self.kept = k = aros.kept()
        self.developer.set(bool(k and k.developer))
        self.text.configure(text=TEXT['aros.is'] % (k, k.name) if k else TEXT['aros.none'], foreground=GOOD if k else HINT)
        self.gadgets()

    def gadgets(self):
        mine, free = self.win.child and self.win.owner is self, not self.win.child and not self.asking
        for k, b in self.gadget.items(): b.configure(state='normal' if free and (k != 'use' or self.kept) else 'disabled')
        self.mark.configure(state='normal' if free and self.kept and os.path.isfile(self.kept.package) else 'disabled')
        self.gadget['latest'].configure(text=TEXT['stop'] if mine else TEXT['aros.latest'], state='normal' if mine and not self.win.stopping or free else 'disabled')

    def use(self):
        """the system as a volume image of the list, with its ROM"""
        self.win.slots['kickstart'].var.set(aros.WORD)
        self.win.volumes.add([self.kept.volume])

    def latest(self):
        if self.win.child: return self.win.stop()
        self.asking, self.turn = True, self.turn + 1
        self.win.outcome(TEXT['aros.asked'], HINT)
        self.gadgets()
        self.win.work(self.turn, self, aros.latest)

    def answer(self, turn, ok, got):
        self.asking = False
        self.gadgets()
        if not ok: return self.win.outcome(got, BAD)
        lines, k = '\n'.join(got.lines()), self.kept
        if k and k.name == got.name: return self.win.outcome(TEXT['aros.same'] % (k, got.name), GOOD)
        self.win.outcome('', '')
        ask = TEXT['aros.ask.newer'] % (lines, k, aros.drawer()) if k else TEXT['aros.ask'] % (lines, aros.drawer())
        if not self.win.child and self.win.ask.confirm(self.win.root, TEXT['aros'], ask, TEXT['aros.download']): self.start(['--download'], 'aros.busy')

    def package(self):
        p = self.win.ask.file(TEXT['aros'], self.win.folder_of(''))
        if p: self.start(['--from', p], 'aros.taking')

    def remake(self):
        """the volume again with or without Developer, from the package kept"""
        self.start(['--from', self.kept.package], 'aros.taking')

    def start(self, args, text):
        self.built = None, TEXT['aros'], None, None
        self.win.launch(['aros'] + args + ['--developer'] * self.developer.get(), self)
        if self.win.child: self.outcome(TEXT[text], HINT)
        self.gadgets()

    def now_stopping(self): self.gadgets()

    def ended(self, status, stopped):
        self.read()
        self.outcome(*((str(self.kept), GOOD) if status == 0 else (TEXT['aros.stopped'], NOTE) if stopped else (self.out.last() or TEXT['failed'] % (TEXT['aros'], status), BAD)))
        w = self.win
        if w.slots['kickstart'].value() == aros.WORD: w.slots['kickstart'].changed()
        if self.kept and self.kept.volume in w.volumes.paths(): w.volumes.changed()

    def outcome(self, text, colour): self.win.outcome(text, colour)


class Window:
    def __init__(self, root, dialogs=None):
        self.root, self.ask = root, dialogs or Dialogs()
        self.jobs, self.answers = queue.Queue(), queue.Queue()
        self.child = self.owner = self.emulator = self.plan = self.copy = None      # child: the tool that runs; owner: the window whose it is
        self.words, self.colours, self.grouped = TEXT, dict(ok=GOOD, bad=BAD, note=NOTE, hint=HINT), grouped      # for kickwin.py
        self.export = self.editor = None           # its windows, None while they are not open
        self.ready = False                         # the gadgets are there
        self.made, self.at, self.fault = Made(), {}, None      # at: {what the message can name: (its tab, its field)}; fault: the one that the message shown names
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
        self.kicks = Kicks(self, s.get('kicks', []))
        self.disks = Disks(self, [p for p in s.get('media') or [] if isinstance(p, str)])
        self.volumes = Volumes(self, [i for i in s.get('volumes') or [] if isinstance(i, list) and len(i) == 2 and all(isinstance(x, str) for x in i)])
        ids = s.get('ids', {})
        self.scsi_id = {'drive': tk.IntVar(root, ids.get('drive', A.DRIVE_ID)), 'cd': tk.IntVar(root, ids.get('cd', CD.CD_ID))}
        self.disk_mb = tk.StringVar(root, str(s.get('disk_mb', A.DISK_MB)))
        self.to = {k: tk.StringVar(root, s.get('to', {}).get(k, '')) for k in PAGES}
        self.name = {k: tk.StringVar(root, s.get('name', {}).get(k) or (CD.ISO_NAME if k == 'cd' else A.image_name())) for k in PAGES}
        self.ending = tk.StringVar(root, next((e for e in reversed(formats.ENDINGS) if self.name['drive'].get().endswith(e)), '.hda'))
        self.tab = tk.StringVar(root, s.get('tab') if s.get('tab') in TABS else next(iter(TABS)))
        self.sizes = Partitions(self, s.get('partitions') if isinstance(s.get('partitions'), dict) else {})
        self.volumes.images += [[p, ''] for p in self.sizes.paths() if p not in self.volumes.paths()]
        self.dest = tk.StringVar(root, 'file')     # where the hard drive goes: always an image file at first
        self.draw()
        for v in [*self.to.values(), *self.name.values()]: v.trace_add('write', lambda *_: self.changed())
        for k, v in self.scsi_id.items(): v.trace_add('write', lambda *_, k=k: self.name_id(k))
        self.ending.trace_add('write', lambda *_: self.name_ending())
        threading.Thread(target=self.worker, daemon=True).start()
        for slot in [*self.slots.values(), self.volumes, self.kicks, self.disks]: slot.changed()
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
        d = dict(page=self.page.get(), tab=self.tab.get(), paths={k: s.value() for k, s in self.slots.items()}, kicks=self.kicks.paths, media=self.disks.paths, volumes=self.volumes.images, model=self.model,
                 ids={k: v.get() for k, v in self.scsi_id.items()}, disk_mb=mb, partitions=self.sizes.saved(), copy=self.copy.saved(), export=self.export.saved() if self.export else self.saved.get('export') or {}, to={k: v.get() for k, v in self.to.items()}, name={k: v.get() for k, v in self.name.items()})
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
            except Exception as e: self.answers.put((turn, slot, False, TEXT['notread'] % ('%s (%s)' % (e.filename, e.strerror) if getattr(e, 'filename', None) else e)))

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
        f = ttk.Frame(top, padding=4)
        f.grid(row=1, column=1, sticky='e', padx=4, pady=(6, 0))
        for k, call in (('editor.open', self.open_editor), ('export.open', self.open_export)): ttk.Button(f, text=TEXT[k], command=call).pack(side='right', padx=(6, 0))
        self.slots['kickstart'].shown.append(lambda: self.editor and self.editor.gadgets())
        self.wraps = []                            # (label, the width of what stands beside it)
        low = ttk.Frame(root, padding=(16, 8, 16, 12))
        low.grid(row=2, column=0, sticky='ew')
        low.columnconfigure(0, weight=1)
        self.summary = self.text(low, 200)
        self.summary.grid(row=0, column=0, sticky='w')
        self.summary.bind('<Button-1>', lambda _: self.go())
        self.build_gadget = ttk.Button(low, text=TEXT['build'], command=self.build_or_stop, width=14)
        self.build_gadget.grid(row=0, column=1, sticky='ne', padx=(8, 0))
        self.out = Output(self, low, 4)
        self.out.frame.grid(row=1, column=0, sticky='ew')
        self.result = self.out.result
        self.show_gadget = ttk.Button(low, text=TEXT['show'], command=self.show_file, width=14)
        self.show_gadget.grid(row=1, column=1, sticky='ne', padx=(8, 0), pady=(6, 0))
        n = self.tabs = ttk.Notebook(root, width=WIDTH)
        n.grid(row=1, column=0, sticky='nsew', padx=12)
        self.frames = {k: ttk.Frame(n, padding=(12, 8, 12, 8)) for k in TABS}
        for k, f in self.frames.items():
            n.add(f, text=TEXT['tab.' + k], sticky='nsew')
            f.columnconfigure(0, weight=1)
            getattr(self, 'draw_' + k)(f)
        n.enable_traversal()                       # Control-Tab, Control-Shift-Tab; the arrow keys when the tabs have the focus
        for i in range(1, len(TABS) + 1): root.bind('<%s-Key-%d>' % ('Command' if root.tk.call('tk', 'windowingsystem') == 'aqua' else 'Alt', i), lambda _, i=i: self.turn_to(i))
        n.bind('<<NotebookTabChanged>>', lambda _: self.tab_seen())
        n.bind('<Configure>', lambda e: self.wrap(e.width))
        low.bind('<Configure>', lambda _: root.after_idle(self.least))
        self.ready = True

    # ---- a Kickstart alone
    def open_export(self):
        if not self.export: self.export = kickwin.Export(self, self.saved['export'] if isinstance(self.saved.get('export'), dict) else {})
        self.export.show()

    def open_editor(self):
        if not self.editor: self.editor = kickwin.Editor(self)
        self.editor.show()

    # ---- the tabs
    def shown(self): return [k for k, (kinds, _) in TABS.items() if self.page.get() in kinds]

    def turn_to(self, n):
        """the n-th of the tabs shown"""
        if n <= len(self.shown()): self.select(self.shown()[n - 1])
        return 'break'

    def select(self, tab): self.tabs.select(self.frames[tab])

    def tab_seen(self):
        self.tab.set(next(k for k, f in self.frames.items() if str(f) == self.tabs.select()))
        if self.tab.get() == 'copy': self.copy.show()

    def go(self):
        """to the field that the message names"""
        if self.fault not in self.at: return
        tab, field = self.at[self.fault]
        self.select(tab)
        field().focus_set()
        self.sizes.in_view()

    def least(self):
        """the window is never smaller than all that the tab and the message need, as far as the screen goes"""
        r = self.root
        if r.winfo_exists(): r.minsize(min(r.winfo_reqwidth(), r.winfo_screenwidth()), min(r.winfo_reqheight(), r.winfo_screenheight() - 100))

    def draw_volumes(self, f):
        self.draw_list(self.group(f, TEXT['volumes'], True))
        g = ttk.Frame(f)
        g.pack(fill='x')
        g.columnconfigure(1, weight=1)
        self.draw_field(g, 'kickstart', 'volumes')
        self.aros = Aros(self, f)

    def draw_partitions(self, f):
        self.sizes.draw(f)
        self.at['partitions'] = 'partitions', lambda: self.sizes.field

    def draw_compat(self, f):
        g = ttk.Frame(f)
        g.pack(fill='x')
        g.columnconfigure(1, weight=1)
        for k in TABS['compat'][1]: self.draw_field(g, k, 'compat')
        self.additions_frame = self.group(f, TEXT['compat'], True)
        self.sizes.additions.draw(self.additions_frame)

    def draw_target(self, f):
        self.targets = {k: ttk.Frame(f) for k in PAGES}
        for k, box in self.targets.items():
            if k == 'cd':
                box.columnconfigure(1, weight=1)
                self.draw_file(box, k)
                continue
            box.columnconfigure(0, weight=1)
            g = ttk.Frame(box)
            g.columnconfigure(1, weight=1)
            self.draw_file(g, k)
            self.drives = Drives(self, box, True, self.reads, self.changed)
            self.at['drives'] = 'target', lambda: self.drives.entry if self.drives.chosen() else self.drives.tree
            self.radio = Radio(box, self.dest, {'file': g, 'drive': self.drives.frame}, self.dest_set)
            self.radio.row.grid(row=0, column=0, sticky='w')
            for x in (g, self.drives.frame): x.grid(row=1, column=0, sticky='ew')
            self.radio.show(False)

    def draw_emulator(self, f):
        g = ttk.Frame(f)
        g.pack(fill='x')
        g.columnconfigure(1, weight=1)
        for k in EMULATOR: self.draw_field(g, k, 'emulator')
        h = self.empty_drive = ttk.Frame(f)
        ttk.Label(h, text=TEXT['empty'], width=21).pack(side='left')
        ttk.Entry(h, textvariable=self.disk_mb, width=7).pack(side='left')
        self.start_gadget = ttk.Button(f, text=TEXT['start'], command=self.start)
        self.start_gadget.pack(anchor='e', pady=(10, 0))

    def draw_copy(self, f): self.copy = BlockCopy(self, f)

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

    def listed(self, tree):
        """a list with its bar, as high as it is made; its frame"""
        f = tree.master
        g = ttk.Frame(f)
        bar = ttk.Scrollbar(g, orient='vertical', command=tree.yview)
        tree.configure(yscrollcommand=bar.set)
        bar.pack(side='right', fill='y')
        tree.pack(in_=g, side='left', fill='both', expand=True)
        tree.lift()
        return g

    def scrolled(self, parent, height):
        """a frame of rows, of which height is seen: (the frame around it, the frame, the function that brings a row into view)"""
        root, outer = self.root, ttk.Frame(parent)
        c = tk.Canvas(outer, highlightthickness=0, borderwidth=0, width=WIDTH - 60, height=height, background=ttk.Style(root).lookup('TFrame', 'background') or root['background'])
        bar = ttk.Scrollbar(outer, orient='vertical', command=c.yview)
        c.configure(yscrollcommand=bar.set)
        bar.pack(side='right', fill='y')
        c.pack(side='left', fill='both', expand=True)
        ttk.Frame(c).place(relwidth=1, relheight=1)            # the ground of the tab below the last row
        f = ttk.Frame(c)
        w = c.create_window(0, 0, window=f, anchor='nw')
        f.bind('<Configure>', lambda e: c.configure(scrollregion=(0, 0, e.width, e.height)))
        c.bind('<Configure>', lambda e: c.itemconfigure(w, width=e.width))

        def wheel(e):
            if f.winfo_height() > c.winfo_height(): c.yview_scroll(-1 if e.delta > 0 or e.num == 4 else 1, 'units')

        def pad(e):                                # Tk 9: two deltas in one number
            dy = root.tk.call('tk::PreciseScrollDeltas', e.delta)[1]
            if dy and f.winfo_height() > c.winfo_height(): c.yview_moveto(c.yview()[0] - float(dy) / f.winfo_height())

        def see(row):
            f.update_idletasks()
            top, end, high = row.winfo_y(), row.winfo_y() + row.winfo_height(), max(1, f.winfo_height())
            if top < c.canvasy(0): c.yview_moveto(top / high)
            elif end > c.canvasy(c.winfo_height()): c.yview_moveto((end - c.winfo_height()) / high)
        c.configure(yscrollincrement=20)
        outer.bind('<Enter>', lambda _: self.wheels(wheel, pad))
        outer.bind('<Leave>', lambda e: e.detail == 'NotifyInferior' or self.wheels())
        return outer, f, see

    def wheels(self, wheel=None, pad=None):
        """the wheel for the rows below the pointer, without them for the lists"""
        for ev, call in [(e, wheel) for e in ('<MouseWheel>', '<Button-4>', '<Button-5>')] + [('<TouchpadScroll>', pad)] * (tk.TkVersion >= 9):
            if call: self.root.bind_all(ev, call)
            else: self.root.unbind_all(ev)

    def group(self, page, title, grows=False):
        f = ttk.LabelFrame(page, text=title, padding=(10, 4, 10, 6))
        f.pack(fill='both' if grows else 'x', expand=grows, pady=(0, 8))
        f.columnconfigure(1, weight=1)
        return f

    def draw_field(self, f, key, tab):
        title, way, _, hint, _ = self.fields[key]
        slot, i = self.slots[key], f.grid_size()[1]
        ttk.Label(f, text=title(self.page.get()), width=21).grid(row=i, column=0, sticky='w', pady=(6, 0))
        e = self.entry(f, slot.var)
        self.at[key] = tab, lambda: e
        e.grid(row=i, column=1, sticky='ew', pady=(6, 0))
        g = ttk.Frame(f)
        g.grid(row=i, column=2, sticky='e', padx=(6, 0), pady=(6, 0))
        if way != 'folder': ttk.Button(g, text=TEXT['file'], width=8, command=lambda: self.choose(key, 'file')).pack(side='left')
        if way != 'file': ttk.Button(g, text=TEXT['folder'], width=8, command=lambda: self.choose(key, 'folder')).pack(side='left')
        text = self.text(f, 280)
        text.grid(row=i + 1, column=1, columnspan=2, sticky='w')

        def show():
            if slot.state == 'empty': text.configure(text=hint(self.page.get()), foreground=HINT)
            else:                                  # the path stands in the field already
                said = slot.text.replace(slot.value(), os.path.basename(slot.value()) or slot.value())
                text.configure(text=said[:1].upper() + said[1:], foreground={'ok': NOTE if 'Note:' in slot.text else GOOD, 'bad': BAD}.get(slot.state, HINT))
        slot.shown.append(show)

    def draw_list(self, f):
        """the list of the volume images: what is read from each, their order, a name for the one selected"""
        v = self.volumes
        f.columnconfigure(0, weight=1)
        f.columnconfigure(1, weight=0)
        f.rowconfigure(0, weight=1)
        t = ttk.Treeview(f, columns=('name', 'what'), height=5, selectmode='extended')
        for c, h, w in (('#0', TEXT['column.file'], 170), ('name', TEXT['column.name'], 150), ('what', TEXT['column.volume.is'], 280)):
            t.heading(c, text=h, anchor='w')
            t.column(c, width=w, stretch=c == 'what')
        self.listed(t).grid(row=0, column=0, sticky='nsew')
        self.at['volumes'] = 'volumes', lambda: t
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
        text = self.text(f, 95)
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
            notes, s = v.notes(), next((s for s in v.systems if s.path == p), None)
            text.configure(text=v.text if v.state == 'bad' else '\n'.join(([str(s.found)] if s else []) + notes) or TEXT['takes.volumes'], foreground=BAD if v.state == 'bad' else NOTE if notes else GOOD if s else HINT)

        def show():
            chosen, by = [p for p in t.selection() if p in v.paths()], {s.path: s for s in v.systems}
            t.delete(*t.get_children())
            for p, n in v.images:
                s = by.get(p) if v.state != 'reading' else None
                t.insert('', 'end', iid=p, text=os.path.basename(p), values=(s.title if s else n, s.found if s else v.wrong.get(p, '') if v.state == 'bad' else TEXT['reading']))
            t.selection_set(chosen)
            picked()
        name.trace_add('write', lambda *_: None if busy or not one() else v.call(one(), name.get()))
        t.bind('<<TreeviewSelect>>', picked)
        v.shown.append(show)
        self.slots['kickstart'].shown.append(show)
        show()
        f.table, f.name, f.gadget = t, name, gadget
        self.volume_list, self.volume_name = f, n

    def draw_media(self, f):
        """the list of the floppy and CD images: what is read from each, their order"""
        d, f = self.disks, self.group(f, TEXT['media'], True)
        f.columnconfigure(0, weight=1)
        f.columnconfigure(1, weight=0)
        f.rowconfigure(0, weight=1)
        t = ttk.Treeview(f, columns=('what',), height=8, selectmode='extended')
        for c, h, w in (('#0', TEXT['column.file'], 260), ('what', TEXT['column.media.is'], 320)):
            t.heading(c, text=h, anchor='w')
            t.column(c, width=w, stretch=c == 'what')
        self.listed(t).grid(row=0, column=0, sticky='nsew')
        self.at['media'] = 'media', lambda: t
        g = ttk.Frame(f)
        g.grid(row=0, column=1, sticky='n', padx=(6, 0))
        one = lambda: t.selection()[0] if len(t.selection()) == 1 else None
        calls = {'files': lambda: d.add(self.ask.files(TEXT['media'], self.folder_of(''))), 'remove': lambda: d.remove(t.selection()),
                 'up': lambda: d.move(one(), -1), 'down': lambda: d.move(one(), 1)}
        gadget = {k: ttk.Button(g, text=TEXT[k], width=8, command=c) for k, c in calls.items()}
        for b in gadget.values(): b.pack()
        text = self.text(f, 95)
        text.grid(row=1, column=0, columnspan=2, sticky='w', pady=(4, 0))

        def picked(_=None):
            p = one()
            for k, on in (('remove', t.selection()), ('up', p and p != d.paths[0]), ('down', p and p != d.paths[-1])): gadget[k].configure(state='normal' if on else 'disabled')

        def show():
            chosen, by = [p for p in t.selection() if p in d.paths], {x: str(m) for x, m in zip(d.taken.paths, d.taken.all)}
            t.delete(*t.get_children())
            for p in d.paths: t.insert('', 'end', iid=p, text=os.path.basename(p), values=(by.get(p, TEXT['reading'] if d.state == 'reading' else ''),))
            t.selection_set(chosen)
            notes = d.taken.notes() if d.state == 'ok' else []
            text.configure(text=d.text if d.state == 'bad' else '\n'.join(n.removeprefix('Note: ') for n in notes) or TEXT['takes.media'], foreground=BAD if d.state == 'bad' else NOTE if notes else HINT)
            picked()
        t.bind('<<TreeviewSelect>>', picked)
        d.shown.append(show)
        f.table, f.gadget = t, gadget
        self.media_list = f

    def draw_kicks(self, f):
        f = self.group(f, TEXT['kickstarts'], True)
        f.columnconfigure(0, weight=1)
        f.columnconfigure(1, weight=0)
        f.rowconfigure(0, weight=1)
        t = ttk.Treeview(f, columns=('to', 'what'), height=8, selectmode='extended')
        for c, h, w in (('#0', TEXT['column.file'], 230), ('to', TEXT['column.name'], 160), ('what', TEXT['column.what'], 210)):
            t.heading(c, text=h, anchor='w')
            t.column(c, width=w, stretch=c == 'what')
        self.listed(t).grid(row=0, column=0, sticky='nsew')
        self.at['kicks'] = 'kicks', lambda: t
        g = ttk.Frame(f)
        g.grid(row=0, column=1, sticky='n', padx=(6, 0))
        remove = lambda: self.kick_remove(sorted({self.kicks.paths[int(i.split(':')[0])] for i in t.selection()}))
        for text, call in ((TEXT['files'], self.kick_files), (TEXT['folder'], self.kick_folder), (TEXT['remove'], remove)): ttk.Button(g, text=text, width=8, command=call).pack()
        text = self.text(f, 95)
        text.grid(row=2, column=0, columnspan=2, sticky='w')
        def show():
            t.delete(*t.get_children())
            of = lambda p: next((i for i, q in enumerate(self.kicks.paths) if p == q or p.startswith((q + os.sep, q + ': '))), 0)
            rows = [(of(i.path), i.path, i.name or '-', i.text) for i in self.kicks.items] if self.kicks.state == 'ok' else [(n, p, '', '') for n, p in enumerate(self.kicks.paths)]
            for n, (k, p, name, what) in enumerate(rows): t.insert('', 'end', iid='%d:%d' % (k, n), text=os.path.basename(p), values=(name, what))
            left = [i for i in self.kicks.items if not i.name]
            if left and self.kicks.state == 'ok':
                text.configure(text=TEXT['notcopied'] % '; '.join('%s (%s)' % (os.path.basename(i.path), i.text.removesuffix('; not copied')) for i in left), foreground=NOTE)
            else: text.configure(text=self.kicks.text if self.kicks.state == 'bad' else TEXT['takes.kickstarts'], foreground=BAD if self.kicks.state == 'bad' else HINT)
        self.kicks.shown.append(show)

    def draw_file(self, f, kind):
        ttk.Label(f, text=TEXT['drawer'], width=8).grid(row=0, column=0, sticky='w', pady=(4, 0))
        to = self.entry(f, self.to[kind])
        to.grid(row=0, column=1, sticky='ew', pady=(4, 0))
        ttk.Button(f, text=TEXT['folder'], width=8, command=lambda: self.choose_target(kind)).grid(row=0, column=2, padx=(6, 0), pady=(4, 0))
        ttk.Label(f, text=TEXT['name']).grid(row=1, column=0, sticky='w', pady=(6, 0))
        g = ttk.Frame(f)
        g.grid(row=1, column=1, columnspan=2, sticky='ew', pady=(6, 0))
        g.columnconfigure(0, weight=1)
        name = ttk.Entry(g, textvariable=self.name[kind])
        name.grid(row=0, column=0, sticky='ew')
        self.at.update({('drawer', kind): ('target', lambda: to), ('name', kind): ('target', lambda: name)})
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
        """the kind of image is another: its tabs, and the fields that only it has"""
        kind, there = self.page.get(), self.shown()
        for k, f in self.targets.items(): f.pack(fill='x') if k == kind else f.pack_forget()
        for f, on, how in ((self.additions_frame, kind == 'drive', dict(fill='both', expand=True, pady=(8, 0))), (self.empty_drive, kind == 'cd', dict(fill='x', pady=(8, 0), before=self.start_gadget))):
            f.pack(**how) if on else f.pack_forget()
        self.aros.frame.pack(fill='x', pady=(8, 0)) if kind == 'drive' else self.aros.frame.pack_forget()
        self.volume_name.grid() if kind == 'cd' else self.volume_name.grid_remove()       # the installer's name for a volume
        at = self.tab.get() if self.tab.get() in there else there[0]
        for k, f in self.frames.items(): self.tabs.tab(f, state='normal' if k in there else 'hidden')
        self.select(at)
        for s in self.slots.values():
            for show in s.shown: show()
        self.result.configure(text='')
        self.changed()

    # ---- what is chosen
    def folder_of(self, key):
        """the folder a dialog opens in: that of the field's own path (key: a field, or a path), else of the last one chosen"""
        for p in (self.slots[key].value() if key in self.slots else key, self.saved.get('last', '')):
            if p and os.path.exists(p): return p if os.path.isdir(p) else os.path.dirname(p)
        return os.path.expanduser('~')

    def kickstart_version(self):
        """the kickstarts.Version of the Kickstart chosen; None when none is or it cannot be read"""
        s = self.slots['kickstart']
        try: return kickstarts.version(A.kickstart(s.value())[0]) if s.state == 'ok' else None
        except hosttool.Refused: return None

    def kickstart_file(self):
        """the file in the field Kickstart, '' for the AROS ROM"""
        p = self.slots['kickstart'].value()
        return '' if p == aros.WORD else p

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

    def drive_id(self, out):
        """the SCSI ID of the hard drive: the one in the image's name, else the one chosen"""
        i = media.name_id(out)
        return self.scsi_id['drive'].get() if i is None else i

    def name_ending(self):
        n, e = self.name['drive'].get(), self.ending.get()
        old = next((x for x in reversed(formats.ENDINGS) if n.lower().endswith(x)), '')
        self.name['drive'].set((n[:-len(old)] if old else n) + e)

    # ---- the size, the destination and what is missing
    def title(self, key): return label(self.fields[key][0](self.page.get())) if key in self.fields else self.slots[key].title

    def reads(self):
        """the files that a build of the page reads"""
        return [self.slots[k].value() for k in READ if self.slots[k].value()] + self.volumes.paths() + self.kicks.value() + (list(dict.fromkeys(self.disks.value() + self.disks.taken.files)) if self.page.get() == 'drive' else [])

    def dest_set(self):
        """Image File or Hard Drive: the partitions follow the size of the one chosen"""
        if self.dest.get() == 'drive' and self.page.get() == 'drive': self.drives.follow()
        self.changed()

    def on_drive(self): return self.page.get() == 'drive' and self.dest.get() == 'drive'

    def changed(self):
        """the summary is made again: from the fields at once what is missing, then from the tool the size and the room for it"""
        if not self.ready: return
        self.copy.gadgets()
        kind, disk = self.page.get(), None
        self.planned += 1
        self.plan = None
        if self.on_drive():
            self.drives.follow()
            disk = self.drives.chosen()
        self.sizes.fix(disk.size >> 20 if disk else None)
        if not self.child: self.gadgets()
        lists, sizes, on = {'volumes': self.volumes, 'kicks': self.kicks, **({'media': self.disks} if kind == 'drive' else {})}, self.sizes, kind == 'drive'
        state = {**{k: self.slots[k].state for k in READ}, **{k: s.state for k, s in lists.items()}}
        bad, missing = [k for k, s in state.items() if s == 'bad'], [k for k in PAGES[kind] if state[k] == 'empty' and not (kind == 'drive' and self.sizes.plan.bare)]
        if not self.on_drive(): missing += [(n, kind) for n, v in (('drawer', self.to[kind]), ('name', self.name[kind])) if not v.get().strip()]
        elif not disk and not self.drives.busy: missing.append('drives')
        wrong = ['partitions'] if on and not sizes.busy and (sizes.error or sizes.why) else []
        self.mark_tabs(bad + missing + wrong + [k for k in EMULATOR if self.slots[k].state == 'bad'])
        said = lambda ks: ', '.join(TEXT['to.drive'] if k == 'drives' else label(TEXT[k[0]]) if isinstance(k, tuple) else self.title(k) if k in self.fields else lists[k].title for k in ks)
        if bad: return self.sum_up(TEXT['bad'] % said(bad), BAD, bad[0])
        if missing: return self.sum_up(TEXT['missing'] % said(missing), NOTE, missing[0])
        for k, on_cd in (('kickstart', self.slots['kickstart'].value() == aros.WORD), ('volumes', any(s.found.aros for s in self.volumes.systems))):
            if kind == 'cd' and on_cd: return self.sum_up(TEXT['aros.cd'], BAD, k)
        if 'reading' in state.values() or on and sizes.busy or self.on_drive() and not disk: return self.sum_up(TEXT['reading'], HINT)
        if wrong: return self.sum_up(sizes.error or (sizes.why if sizes.why in sizes.refused.values() else TEXT['bad'] % sizes.why), BAD, 'partitions')
        self.sum_up(TEXT['measuring'], HINT)
        to, name, read = self.to[kind].get().strip(), self.name[kind].get().strip(), self.reads()
        items, systems, version = self.kicks.items if self.kicks.value() else [], list(self.volumes.systems), self.kickstart_version()
        need, mb = (D.needs(self.sizes.plan), self.sizes.plan.drive) if kind == 'drive' else (0, 0)
        given = on and bool(self.disks.taken)

        def plan():
            if given and disk: return 'media', TEXT['media.drive']
            if given and formats.packed(name): return 'media', TEXT['media.packed']
            if disk: return None, mb, hosttool.room(os.path.join(tempfile.gettempdir(), 'x'), need), disk
            if not os.path.isdir(to): raise Refused(TEXT['nodrawer'] % to)
            if os.path.basename(name) != name: raise Refused(TEXT['notaname'] % name)
            out = os.path.join(to, name)
            out = CD.target(out) if kind == 'cd' else A.target(out)
            hosttool.not_an_input(out, read)
            if kind == 'drive': return out, mb, hosttool.room(out, need), None
            try: size, own = CD.size(systems, items, version), CD.installer_base(systems, version)[0].title
            except Refused as e: return 'volumes', str(e)
            return out, size, hosttool.room(out, size << 20), own
        self.work(self.planned, self, plan)

    def answer(self, turn, ok, got):
        """plan's answer (work)"""
        if turn != self.planned: return
        kind = self.page.get()
        if not ok or len(got) == 2:                # the folder, the name or the room for it; or (what is wrong, why)
            at, why = got if ok else ('drives' if self.on_drive() else ('drawer', kind), got)
            self.mark_tabs([at] + [k for k in EMULATOR if self.slots[k].state == 'bad'])
            return self.sum_up(why, BAD, at)
        out, mb, free, more = got
        if not out:                                # a hard drive: it can be written to when its identifier stands in the field
            self.plan = got if self.drives.confirmed() else None
            text = TEXT['plan.drive'] % (more.identifier, more.name, mb)
            return self.sum_up(text if self.plan else '%s\n%s' % (text, TEXT['unconfirmed']), '' if self.plan else NOTE, None if self.plan else 'drives')
        self.plan = got
        self.sum_up(TEXT['plan'] % (out, mb, TEXT['before'] if formats.packed(out) else '', free >> 20, TEXT['exists'] if os.path.exists(out) else '') + (TEXT['plan.own'] % more if more else ''), '')

    def mark_tabs(self, wrong):
        """the tabs of what is missing or wrong"""
        tabs = {self.at[k][0] for k in wrong} | ({'copy'} if self.copy.slot.state == 'bad' else set())
        for k, f in self.frames.items(): self.tabs.tab(f, text=TEXT['marked'] % TEXT['tab.' + k] if k in tabs else TEXT['tab.' + k])

    def sum_up(self, text, colour, at=None):
        """the message; at: what it names, where a click on it goes"""
        if not self.building():
            self.fault = at
            hand = 'pointinghand' if self.root.tk.call('tk', 'windowingsystem') == 'aqua' else 'hand2'
            self.summary.configure(text=text, foreground=colour or '', cursor=hand if at else '')
        self.gadgets()

    def building(self): return self.child and self.owner is self

    def gadgets(self):
        self.build_gadget.configure(text=TEXT['stop'] if self.building() else TEXT['build'],
                                    state='normal' if self.building() and not self.stopping or self.plan and not self.child else 'disabled')
        there = not self.child and self.plan and self.plan[0] and os.path.isfile(self.plan[0])
        self.show_gadget.configure(state='normal' if there else 'disabled')
        q = there and not formats.packed(self.plan[0]) and all(self.slots[k].state == 'ok' for k in EMULATOR) and not self.emulator
        self.start_gadget.configure(state='normal' if q else 'disabled')
        self.copy.gadgets()
        self.aros.gadgets()

    # ---- the build
    def command(self, out):
        """the tool's command line for the fields as they are; out: the image file, None: the hard drive selected"""
        kind, v = self.page.get(), {k: s.value() for k, s in self.slots.items()}
        kicks = ['--kickstarts'] + self.kicks.value() if self.kicks.value() else []
        opt = lambda o, k: [o, v[k]] if v[k] else []
        more = opt('--ks', 'kickstart') + opt('--p96', 'p96') + opt('--archives', 'archives')
        if kind == 'cd': return ['cd', '--make-parts', '--out', out] + more + self.volumes.arguments() + kicks
        plan = self.sizes.plan
        if out: to = ['--to', out, '--size', str(plan.drive)]
        else:
            d = self.plan[3]
            to = ['--disk', d.name, '--identifier', self.drives.typed.get(), '--entry', str(d.entry)]
        return ['drive', '--make-parts'] + to + plan.arguments() + more + kicks

    def build_or_stop(self):
        self.stop() if self.building() else self.build()

    def build(self):
        out, mb, _, disk = self.plan
        if self.on_drive(): what = disk.identifier
        else: what, disk = out, None
        there = bool(out) and os.path.lexists(out)
        if there and not self.ask.confirm(self.root, TEXT['build'], TEXT['ask.replace'] % out, TEXT['replace']): return
        beside = media.existing(self.sizes.plan.media, out) if out and self.page.get() != 'cd' and self.sizes.plan.media else []       # the floppy disk and the CD
        for x in beside:
            if not self.ask.confirm(self.root, TEXT['build'], TEXT['ask.replace'] % x, TEXT['replace']): return
        self.save()
        command = self.command(out) + ['--replace'] * there + ['--replace-media'] * bool(beside)
        self.built = self.page.get(), out, mb, disk, what
        self.built_media = self.sizes.plan.media
        self.launch(command, self)
        self.drives.forget()                       # the identifier is to be typed again each time
        if self.building(): self.summary.configure(text=TEXT['building'] % what, foreground='')

    def launch(self, command, owner):
        """a command of wrapper.py in a process beside the window; owner: the window whose output, stopping and ended it uses"""
        self.owner, self.stopping = owner, False
        owner.out.begin()
        flags = {'start_new_session': True} if os.name == 'posix' else {}
        try:
            self.child = subprocess.Popen([sys.executable, '-I', '-B', '-u', '-X', 'utf8', A.PROGRAM] + command, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                          text=True, encoding='utf-8', errors='replace', **flags)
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
            lines += CD.use(out, mb) if kind == 'cd' else A.use(out, self.drive_id(out)) + media.use(self.built_media, media.placed(self.built_media, out), out, self.drive_id(out)) if not self.sizes.plan.bare else []
            self.outcome('\n'.join(lines), GOOD)
            self.copy.offer(out)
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
            beside = media.placed(self.disks.taken, p) if not cd else media.Placed()      # the files that start the floppy and CD images
            for x in (beside.floppy, beside.cd):
                if x and not os.path.isfile(x): raise Refused(TEXT['nostart'] % (x, TEXT['notbuilt']))
            text = A.script_text(A.qemu_args(self.model, rom, A.disk_name(p) if cd else p, p if cd else beside.cd, qemu, beside.floppy, None if cd else self.drive_id(p)))
            if os.path.exists(script):
                with open(script, encoding='utf-8', errors='replace', newline='') as f: same = f.read() == text
                if not same and not self.ask.confirm(self.root, TEXT['start'], TEXT['ask.script'] % script, TEXT['replace']): return
            args, script, notes = A.qemu_files(rom, None if cd else p, p if cd else beside.cd, mb, qemu, model=self.model, floppy=beside.floppy, drive=None if cd else self.drive_id(p))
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
        if self.editor and self.editor.at_work(): return self.root.after(60, self.close)
        if self.editor and not self.editor.let_go(TEXT['quit']): return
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
    name_process()
    names = os.path.expanduser('~/Library/Caches/com.tcltk.appnames')      # Tk 9 on macOS lists its programs there and leaves the empty file
    others = sys.platform != 'darwin' or os.path.exists(names)
    try: root = tk.Tk(className=NAME)
    except tk.TclError as e: sys.exit(TEXT['notopened'] % e)
    w = Window(root)
    signal.signal(signal.SIGTERM, lambda *_: root.after(0, w.close))
    root.maxsize(root.winfo_screenwidth(), root.winfo_screenheight() - 100)     # the menu bar and the title
    root.mainloop()
    if not others and os.path.exists(names) and not os.path.getsize(names): os.remove(names)
    return 0
