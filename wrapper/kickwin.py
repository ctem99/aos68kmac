"""kickwin.py: the two windows for a Kickstart alone, opened from window.py: Kickstart Export and Kickstart Editor, on ../boot/romedit.py.

Neither needs a build or a field of the main window. Every call of romedit.py runs in the main window's worker thread, one at a time, and gives what the window
shows (View); while one runs, the gadgets are ghosted. The texts are in TEXT of window.py, the messages of a refusal are romedit.py's."""
import collections, os, tkinter as tk, tkinter.font
from tkinter import ttk

import hosttool, romedit
from hosttool import Refused

ROWS, WIDE = 20, 16                                # of the byte view: lines, bytes in a line
RUNS = 1000                                        # runs of different bytes listed of a comparison
SIZES = (None, 256, 512, 1024)                     # KB, None: as it is

# what the editor shows of an image, read after each change; parts: [(address, bytes)]; spots: romedit.Kickstart.areas
View = collections.namedtuple('View', 'what modules loose free headers checksums parts spots changes undone unsaved warnings')


def view(k):
    return View(k.what, k.modules, k.loose, k.free, k.headers, k.checksums, [(p.base, len(p.data)) for p in k.parts], k.areas, k.changes, [s.text for s in reversed(k.undone)], k.unsaved, k.warnings())


def hexed(d): return ' '.join('%02X' % b for b in d)


def text_of(d): return ''.join(chr(c) if 32 <= c < 127 or c > 160 else '.' for c in d)


class Tool:
    """a window beside the main one: its frame, its line for results, its work in the main window's worker"""
    wide, key = 760, None

    def __init__(self, win, title):
        self.win, self.x, self.busy, self.wraps = win, win.words, False, []
        t = self.top = tk.Toplevel(win.root)
        t.title(title)
        t.protocol('WM_DELETE_WINDOW', self.close)
        f = self.frame = ttk.Frame(t, padding=(16, 12, 16, 12))
        f.pack(fill='both', expand=True)
        f.columnconfigure(0, weight=1)
        f.bind('<Configure>', lambda e: [l.configure(wraplength=max(200, e.width - 40 - beside)) for l, beside in self.wraps])

    def text(self, parent, beside=0):
        """a text as wide as the window less beside"""
        l = ttk.Label(parent, justify='left', wraplength=self.wide - beside)
        self.wraps.append((l, beside))
        return l

    def say(self, text, state=''): self.result.configure(text=text, foreground=self.win.colours.get(state, ''))

    def work(self, call, done):
        """call in the worker's thread, then done with what it gives; a refusal is shown"""
        self.busy = True
        self.gadgets()
        self.win.work(done, self, call)

    def answer(self, done, ok, got):
        self.busy = False
        if not self.top.winfo_exists(): return
        if ok: done(got)
        else: self.refused(got)
        self.gadgets()

    def refused(self, text): self.say(text, 'bad')

    def show(self):
        self.top.update_idletasks()
        self.top.minsize(self.top.winfo_reqwidth(), self.top.winfo_reqheight())
        self.top.deiconify()
        self.top.lift()
        self.top.focus_set()

    def close(self):
        setattr(self.win, self.key, None)
        self.top.destroy()


class Export(Tool):
    """Kickstart Export: a source, what is taken of it and its form, a destination"""
    key = 'export'

    def __init__(self, win, saved):
        super().__init__(win, win.words['export'])
        x, f, t = self.x, self.frame, self.top
        self.found, self.pieces, self.paths, self.turn, self.timer, self.fitting = [], None, [], 0, None, False
        flag = lambda k: tk.BooleanVar(t, saved.get(k) is True)
        self.path, self.name = tk.StringVar(t, ''), tk.StringVar(t, '')
        self.drawer = tk.StringVar(t, saved.get('to') if isinstance(saved.get('to'), str) else '')
        self.adapted, self.swap, self.pair, self.named = flag('adapted'), flag('swap'), flag('pair'), False
        self.size = tk.StringVar(t, x['export.size.%s' % (saved.get('size') if saved.get('size') in SIZES else None)])
        a = ttk.LabelFrame(f, text=x['copy.source'], padding=(10, 4, 10, 6))
        a.grid(sticky='ew')
        a.columnconfigure(1, weight=1)
        ttk.Label(a, text=x['kick.file'], width=12).grid(row=0, column=0, sticky='w')
        win.entry(a, self.path).grid(row=0, column=1, sticky='ew')
        ttk.Button(a, text=x['file'], width=8, command=self.choose_file).grid(row=0, column=2, padx=(6, 0))
        ttk.Label(a, text=x['kickstart'], width=12).grid(row=1, column=0, sticky='w', pady=(6, 0))
        self.which = ttk.Combobox(a, state='readonly')
        self.which.grid(row=1, column=1, columnspan=2, sticky='ew', pady=(6, 0))
        self.which.bind('<<ComboboxSelected>>', lambda _: self.changed())
        self.source_text = self.text(a, 100)
        self.source_text.grid(row=2, column=1, columnspan=2, sticky='w')
        b = ttk.LabelFrame(f, text=x['export.form'], padding=(10, 4, 10, 6))
        b.grid(sticky='ew', pady=(8, 0))
        for v in (False, True): ttk.Radiobutton(b, text=x['export.adapted' if v else 'export.asis'], value=v, variable=self.adapted, command=self.changed).grid(sticky='w', columnspan=2)
        ttk.Label(b, text=x['export.size']).grid(row=2, column=0, sticky='w', pady=(6, 0))
        self.sizes = ttk.Combobox(b, textvariable=self.size, values=[x['export.size.%s' % n] for n in SIZES], state='readonly', width=14)
        self.sizes.grid(row=2, column=1, sticky='w', pady=(6, 0))
        self.sizes.bind('<<ComboboxSelected>>', lambda _: self.changed())
        ttk.Checkbutton(b, text=x['export.swap'], variable=self.swap, command=self.changed).grid(sticky='w', columnspan=2, pady=(6, 0))
        ttk.Checkbutton(b, text=x['export.pair'], variable=self.pair, command=self.changed).grid(sticky='w', columnspan=2)
        c = ttk.LabelFrame(f, text=x['destination'], padding=(10, 4, 10, 6))
        c.grid(sticky='ew', pady=(8, 0))
        c.columnconfigure(1, weight=1)
        ttk.Label(c, text=x['drawer'], width=12).grid(row=0, column=0, sticky='w')
        win.entry(c, self.drawer).grid(row=0, column=1, sticky='ew')
        ttk.Button(c, text=x['folder'], width=8, command=self.choose_drawer).grid(row=0, column=2, padx=(6, 0))
        ttk.Label(c, text=x['name'], width=12).grid(row=1, column=0, sticky='w', pady=(6, 0))
        ttk.Entry(c, textvariable=self.name).grid(row=1, column=1, columnspan=2, sticky='ew', pady=(6, 0))
        low = ttk.Frame(f)
        low.grid(sticky='ew', pady=(8, 0))
        low.columnconfigure(0, weight=1)
        self.summary = self.text(low, 150)
        self.summary.grid(row=0, column=0, sticky='w')
        self.gadget = ttk.Button(low, text=x['export.do'], width=14, command=self.export)
        self.gadget.grid(row=0, column=1, sticky='ne', padx=(8, 0))
        self.result = self.text(f)
        self.result.grid(sticky='w', pady=(6, 0))
        self.path.trace_add('write', lambda *_: self.later(self.read, 300))
        self.drawer.trace_add('write', lambda *_: self.sum_up())
        self.name.trace_add('write', lambda *_: self.name_set())
        old = saved.get('path')
        self.path.set(old if isinstance(old, str) and os.path.isfile(old) else win.kickstart_file())

    def saved(self):
        return dict(path=self.path.get().strip(), to=self.drawer.get().strip(), adapted=self.adapted.get(), swap=self.swap.get(), pair=self.pair.get(), size=self.kb())

    def close(self):
        self.win.saved['export'] = self.saved()
        if self.timer: self.top.after_cancel(self.timer)
        super().close()

    def kb(self): return SIZES[[self.x['export.size.%s' % n] for n in SIZES].index(self.size.get())]

    def later(self, call, ms):
        if self.timer: self.top.after_cancel(self.timer)
        self.found, self.pieces = [], None
        self.sum_up()
        self.timer = self.top.after(ms, call)

    def choose_file(self):
        p = self.win.ask.file(self.x['copy.source'], self.win.folder_of(self.path.get().strip()))
        if p:
            self.win.saved['last'] = p
            self.path.set(p)

    def choose_drawer(self):
        p = self.win.ask.folder(self.x['destination'], self.win.folder_of(self.drawer.get().strip()))
        if p: self.drawer.set(p)

    def name_set(self):
        if not self.fitting: self.named = bool(self.name.get().strip())
        self.sum_up()

    # ---- the source and what is exported of it
    def read(self):
        self.timer = None
        p = self.path.get().strip()
        self.turn += 1
        self.source_text.configure(text=self.x['takes'] % self.x['takes.sources'], foreground=self.win.colours['hint'])
        self.which.configure(values=())
        self.which.set('')
        if not p: return self.sum_up()
        turn = self.turn
        self.source_text.configure(text=self.x['reading'])
        self.work(lambda: (turn, tried(lambda: romedit.sources(p))), self.found_set)

    def found_set(self, got):
        turn, (found, why) = got
        if turn != self.turn: return
        self.found = found or []
        self.source_text.configure(text=why or '', foreground=self.win.colours['bad'])
        self.which.configure(values=['%s (%s)' % (s.name, s.what) for s in self.found])
        if self.found:
            self.which.current(0)
            self.changed()
        else: self.sum_up()

    def changed(self):
        """the Kickstart or its form is another: the bytes are made again, by the worker"""
        self.pieces, self.why = None, ''
        self.turn += 1
        if not self.found: return self.sum_up()
        s, turn, form = self.found[self.which.current()], self.turn, (self.adapted.get(), self.kb(), self.swap.get(), self.pair.get())
        self.source_text.configure(text=self.x['reading'], foreground=self.win.colours['hint'])
        self.work(lambda: (turn, s, tried(lambda: (romedit.export(s, *form), romedit.opened_source(s).headers))), self.pieces_set)

    def pieces_set(self, got):
        turn, s, (made, why) = got
        if turn != self.turn: return
        self.source_text.configure(text=why or s.what[:1].upper() + s.what[1:], foreground=self.win.colours['bad' if why else 'ok'])
        if made:
            self.pieces, heads = made
            if not self.named:
                self.fitting = True
                self.name.set(self.x['export.name'] % heads[-1][1:3] if heads else os.path.splitext(s.name)[0] + '.rom')
                self.fitting = False
        self.sum_up()

    def sum_up(self):
        """what is missing or wrong, else what is written where"""
        x, to, name = self.x, self.drawer.get().strip(), self.name.get().strip()
        self.paths = []
        missing = [x[k].rstrip(':') for k, v in (('kick.file', self.path.get().strip()), ('drawer', to), ('name', name)) if not v]
        if missing: text, state = x['missing'] % ', '.join(missing), 'note'
        elif not self.pieces: text, state = '', ''
        elif not os.path.isdir(to): text, state = x['nodrawer.file'] % to, 'bad'
        elif os.path.basename(name) != name: text, state = x['notaname'] % name, 'bad'
        else:
            stem, dot = os.path.splitext(os.path.join(to, name))
            self.paths = [stem + e + dot for e, _ in self.pieces]
            text, state = '\n'.join(x['export.plan'] % (p, self.win.grouped(len(d))) + (x['exists'] if os.path.lexists(p) else '') for p, (_, d) in zip(self.paths, self.pieces)), ''
        self.summary.configure(text=text, foreground=self.win.colours.get(state, ''))
        self.gadgets()

    def gadgets(self): self.gadget.configure(state='normal' if self.paths and self.pieces and not self.busy else 'disabled')

    def export(self):
        s, pieces, path = self.found[self.which.current()], self.pieces, os.path.join(self.drawer.get().strip(), self.name.get().strip())
        there = [p for p in self.paths if os.path.lexists(p)]
        for p in there:
            if not self.win.ask.confirm(self.top, self.x['export.do'], self.x['ask.file'] % p, self.x['replace']): return
        self.say(self.x['export.writing'], 'hint')
        self.work(lambda: romedit.write_export(path, pieces, s, bool(there)), self.written)

    def written(self, paths):
        self.say('\n'.join(self.x['file.written'] % p for p in paths), 'ok')
        self.sum_up()

    def refused(self, text):
        super().refused(text)
        self.sum_up()


def tried(call):
    """(what call gives, None), or (None, why it is refused)"""
    try: return call(), None
    except Refused as e: return None, str(e)


class Editor(Tool):
    """Kickstart Editor: one Kickstart, its modules, its bytes, the comparison with another file and the changes made. The image itself (k) is used in the worker's
    thread alone; the window has its View (v)"""
    wide, key = 940, 'editor'

    def __init__(self, win):
        super().__init__(win, win.words['editor'])
        self.k = self.v = self.path = None         # path: the file that holds the image as it is, None while there is none
        self.found, self.at, self.hits, self.shown_bytes, self.setting = [], 0, [], b'', False
        # start: the first line shown of the bytes; waiting: the one that the bar asks for; rest: of a line, by the touchpad
        self.drawn, self.compared, self.start, self.waiting, self.rest = {}, None, -1, None, 0
        x, f, t = self.x, self.frame, self.top
        f.rowconfigure(2, weight=1)
        a = ttk.Frame(f)
        a.grid(row=0, column=0, sticky='ew')
        a.columnconfigure(1, weight=1)
        ttk.Label(a, text=x['kickstart'], width=11).grid(row=0, column=0, sticky='w')
        self.which = ttk.Combobox(a, state='disabled')
        self.which.grid(row=0, column=1, sticky='ew')
        self.which.bind('<<ComboboxSelected>>', lambda _: self.choose_source())
        self.g = {}
        for i, (k, call) in enumerate((('edit.open', self.open), ('edit.used', self.open_used), ('edit.undo', lambda: self.back('undo')), ('edit.redo', lambda: self.back('redo')))):
            self.g[k] = ttk.Button(a, text=x[k], command=call)
            self.g[k].grid(row=0, column=2 + i, padx=(6, 0))
        self.about = self.text(f)
        self.about.grid(row=1, column=0, sticky='w', pady=(4, 6))
        n = self.tabs = ttk.Notebook(f, width=self.wide)
        n.grid(row=2, column=0, sticky='nsew')
        self.pages = {}
        for k in ('modules', 'bytes', 'compare', 'changes'):
            p = self.pages[k] = ttk.Frame(n, padding=(12, 8, 12, 8))
            n.add(p, text=x['edit.tab.' + k], sticky='nsew')
            getattr(self, 'draw_' + k)(p)
        n.enable_traversal()
        low = ttk.Frame(f)
        low.grid(row=3, column=0, sticky='ew', pady=(8, 0))
        low.columnconfigure(0, weight=1)
        self.result = self.text(low, 440)
        self.result.grid(row=0, column=0, sticky='nw')
        for i, (k, call) in enumerate((('edit.save', self.save), ('edit.use', lambda: self.take(self.use)), ('edit.list', lambda: self.take(self.enlist)))):
            self.g[k] = ttk.Button(low, text=x[k], command=call)
            self.g[k].grid(row=0, column=1 + i, sticky='ne', padx=(6, 0))
        key = 'Command' if t.tk.call('tk', 'windowingsystem') == 'aqua' else 'Control'
        for k, name in (('z', 'edit.undo'), ('Shift-Z', 'edit.redo'), ('s', 'edit.save'), ('o', 'edit.open')): t.bind('<%s-%s>' % (key, k), lambda _, name=name: (self.g[name].invoke(), 'break')[1])
        self.say(x['takes'] % x['takes.sources'], 'hint')
        self.gadgets()

    # ---- the file
    def let_go(self, title):
        """whether the changes that are not saved can be lost"""
        return not self.v or not self.v.unsaved or self.win.ask.confirm(self.top, title, self.x['ask.unsaved'] % count(self.x, 'change', len(self.v.changes)), self.x['edit.discard'])

    def open(self):
        if not self.let_go(self.x['edit.open'].rstrip('.')): return
        p = self.win.ask.file(self.x['edit.open'].rstrip('.'), self.win.folder_of(''))
        if p:
            self.win.saved['last'] = p
            self.read(p)

    def open_used(self):
        """the Kickstart that the main window's image starts from"""
        if self.let_go(self.x['edit.used']): self.read(self.win.kickstart_file())

    def read(self, path):
        def call():
            found = romedit.sources(path)
            k = romedit.opened_source(found[0])
            return found, 0, k, view(k)
        self.say(self.x['reading'], 'hint')
        self.work(call, self.opened)

    def choose_source(self):
        """another Kickstart of the same file"""
        i = self.which.current()
        if self.found[i] is self.source: return
        if not self.let_go(self.x['edit.open'].rstrip('.')): return self.which.current(self.found.index(self.source))

        def call():
            k = romedit.opened_source(self.found[i])
            return self.found, i, k, view(k)
        self.work(call, self.opened)

    def opened(self, got):
        self.found, i, self.k, v = got
        s = self.source = self.found[i]
        self.path = s.path if len(self.found) == 1 and not s.started and self.is_file(s) else None
        self.which.configure(values=['%s (%s)' % (s.name, s.what) for s in self.found], state='readonly')
        self.which.current(i)
        self.at, self.hits, self.compared, self.start, self.drawn = v.parts[0][0], [], None, -1, {}
        self.other.set('')
        self.rows.delete(*self.rows.get_children())
        self.compare_text.configure(text='')
        self.say('')
        self.put(v)

    @staticmethod
    def is_file(s):
        """whether the Kickstart is a file of its own, not one on a volume or in a disk image"""
        try: return os.path.getsize(s.path) == len(s.data)
        except OSError: return False

    def put(self, v):
        """the window shows another state of the image"""
        x, self.v = self.x, v
        words = ['%s, %s, %s' % (x['edit.header'] % (h[0], h[1], h[2], h[3]), x['edit.right' if ok else 'edit.wrong' if s is not None else 'edit.nosum'], count(x, 'byte', n))
                 for (at, n), (_, s, ok) in zip(v.parts, v.checksums) for h in [next((h for h in v.headers if h[0] == at), None)] if h]
        words += [count(x, 'change', len(v.changes)) + (x['edit.unsaved'] if v.unsaved else '')] if v.changes or v.unsaved else []
        self.about.configure(text='\n'.join(words + v.warnings), foreground=self.win.colours['note'] if v.warnings else '')
        self.show_modules()
        self.show_bytes(self.at)
        self.show_changes()
        self.gadgets()

    def run(self, *calls):
        """changes of the image, all or none; their notes and warnings are shown"""
        k = self.k

        def call():
            before = len(k.changes)
            notes = k.together(calls)
            return k.changes[before:], notes, view(k)
        self.work(call, self.ran)

    def ran(self, got):
        said, notes, v = got
        self.put(v)
        self.say('\n'.join(said + notes) or self.x['edit.same'], 'note' if notes else 'ok' if said else 'hint')

    def back(self, way):
        k = self.k
        self.work(lambda: (getattr(k, way)(), view(k)), lambda got: (self.put(got[1]), self.say(self.x['edit.%s.done' % way] % got[0] if got[0] else '', 'hint')))

    def refused(self, text):
        super().refused(text)
        if self.v and self.found: self.which.current(self.found.index(self.source))

    # ---- the modules
    def draw_modules(self, f):
        x = self.x
        f.columnconfigure(0, weight=1)
        f.rowconfigure(0, weight=1)
        cols = (('#0', 'module', 190, 'w'), ('address', 'address', 75, 'w'), ('size', 'bytes', 65, 'e'), ('version', 'version', 60, 'e'), ('type', 'type', 75, 'w'), ('priority', 'priority', 60, 'e'),
                ('flags', 'flags', 150, 'w'), ('state', 'state', 50, 'w'), ('id', 'id', 200, 'w'))
        t = self.tree = ttk.Treeview(f, columns=[c for c, *_ in cols[1:]], height=12, selectmode='browse')
        for c, k, w, side in cols:
            t.heading(c, text=x['edit.column.' + k], anchor=side)
            t.column(c, width=w, anchor=side, stretch=c == 'id')
        for tag, colour in (('off', 'note'), ('free', 'hint'), ('piece', 'hint')): t.tag_configure(tag, foreground=self.win.colours[colour])
        self.win.listed(t).grid(row=0, column=0, sticky='nsew')
        t.bind('<<TreeviewSelect>>', lambda _: self.picked())
        g = ttk.Frame(f)
        g.grid(row=0, column=1, sticky='n', padx=(6, 0))
        for k, call in (('edit.off', self.switch), ('edit.extract', self.extract), ('edit.replace', self.exchange), ('edit.move', self.move), ('edit.remove', self.remove), ('edit.add', self.add), ('edit.tobytes', self.to_bytes)):
            self.g[k] = ttk.Button(g, text=x[k], width=13, command=call)
            self.g[k].pack()
        h = ttk.Frame(f)
        h.grid(row=1, column=0, columnspan=2, sticky='ew', pady=(6, 0))
        self.address, self.whole, self.raw = tk.StringVar(self.top), tk.BooleanVar(self.top), tk.BooleanVar(self.top)
        ttk.Label(h, text=x['edit.target']).pack(side='left')
        ttk.Entry(h, textvariable=self.address, width=10).pack(side='left', padx=(6, 14))
        ttk.Checkbutton(h, text=x['edit.whole'], variable=self.whole).pack(side='left', padx=(0, 14))
        ttk.Checkbutton(h, text=x['edit.raw'], variable=self.raw).pack(side='left')
        b = ttk.LabelFrame(f, text=x['edit.fields'], padding=(10, 4, 10, 6))
        b.grid(row=2, column=0, columnspan=2, sticky='ew', pady=(8, 0))
        b.columnconfigure(1, weight=1)
        b.columnconfigure(3, weight=1)
        self.field = {k: tk.StringVar(self.top) for k in ('name', 'id', 'version', 'type', 'priority')}
        self.bits = {n: tk.BooleanVar(self.top) for n in (n for _, n in romedit.FLAGS)}
        self.inputs = []
        for i, k in enumerate(('name', 'id')):
            ttk.Label(b, text=x['edit.%s.field' % k]).grid(row=0, column=2 * i, sticky='w', padx=(12 * i, 6))
            self.inputs.append(ttk.Entry(b, textvariable=self.field[k]))
            self.inputs[-1].grid(row=0, column=2 * i + 1, sticky='ew')
        r = ttk.Frame(b)
        r.grid(row=1, column=0, columnspan=4, sticky='ew', pady=(6, 0))
        for k in ('version', 'type', 'priority'):
            ttk.Label(r, text=x['edit.%s.field' % k]).pack(side='left', padx=(0, 4))
            self.inputs.append(ttk.Combobox(r, textvariable=self.field[k], values=list(romedit.TYPES.values()), width=9) if k == 'type' else ttk.Entry(r, textvariable=self.field[k], width=4))
            self.inputs[-1].pack(side='left', padx=(0, 8))
        for n, v in self.bits.items():
            self.inputs.append(ttk.Checkbutton(r, text=n, variable=v))
            self.inputs[-1].pack(side='left', padx=(0, 6))
        self.g['edit.change'] = ttk.Button(r, text=x['edit.change'], command=self.change)
        self.g['edit.change'].pack(side='right')
        self.module_text = self.text(f, 80)
        self.module_text.grid(row=3, column=0, columnspan=2, sticky='w', pady=(4, 0))
        c = ttk.Frame(f)
        c.grid(row=4, column=0, columnspan=2, sticky='w', pady=(6, 0))
        self.header = tk.StringVar(self.top)
        ttk.Label(c, text=x['edit.version.header']).pack(side='left')
        self.head = ttk.Combobox(c, width=10, state='readonly')
        self.head.bind('<<ComboboxSelected>>', lambda _: self.head_set())
        self.head.pack(side='left', padx=(6, 6))
        ttk.Entry(c, textvariable=self.header, width=10).pack(side='left', padx=(0, 6))
        self.g['edit.sethead'] = ttk.Button(c, text=x['edit.sethead'], command=self.set_header)
        self.g['edit.sethead'].pack(side='left')

    def show_modules(self):
        """the modules, the pieces without a RomTag and the free room by their addresses; the one selected stays so, and one that came is selected"""
        x, t, v, old = self.x, self.tree, self.v, {m.address for m in self.drawn.values()}
        chosen, self.drawn = self.chosen(), {}
        t.delete(*t.get_children())
        for m in sorted(v.modules + v.loose, key=lambda m: m.address):
            i = 'm%X' % m.address
            self.drawn[i] = m
            tagged = m.name is not None or m.on is not None
            t.insert('', 'end', iid=i, text=romedit._shown(m.name or '') or x['edit.piece'], tags=() if m.on else ('off',) if tagged else ('piece',),
                     values=('$%06X' % m.address, m.size) + ((m.version, m.type_name, m.priority, romedit.flag_names(m.flags), x['edit.state.on' if m.on else 'edit.state.off'], romedit._shown((m.id or '').strip())) if tagged else ('',) * 6))
        rows = sorted([(m.address, i) for i, m in self.drawn.items()] + [(at, 'f%X' % at) for at, _ in v.free])
        for at, n in v.free: t.insert('', [i for _, i in rows].index('f%X' % at), iid='f%X' % at, text=x['edit.free'], tags=('free',), values=('$%06X' % at, n))
        new = [i for i, m in self.drawn.items() if m.address not in old]
        pick = new[0] if old and 0 < len(new) < 3 else 'm%X' % chosen.address if chosen and 'm%X' % chosen.address in self.drawn else None
        t.selection_set((pick,) if pick else ())
        if pick: t.see(pick)
        heads = ['$%06X' % h[0] for h in v.headers]
        self.head.configure(values=heads)
        if self.head.get() not in heads: self.head.set(heads[0] if heads else '')
        self.head_set()
        self.picked()

    def head_set(self): self.header.set(next(('%d.%d' % h[1:3] for h in self.v.headers if '$%06X' % h[0] == self.head.get()), ''))

    def chosen(self): return self.drawn.get(next(iter(self.tree.selection()), None))

    def picked(self):
        m, x = self.chosen(), self.x
        tagged = bool(m) and (m.name is not None or m.on is not None)
        for k, v in self.field.items(): v.set('' if not tagged else {'name': m.name or '', 'id': (m.id or '').rstrip('\r\n'), 'type': m.type_name}.get(k, str(getattr(m, k))))
        for b, n in romedit.FLAGS: self.bits[n].set(tagged and bool(m.flags & b))
        others = [n for n in m.names if n != m.name] if m else []
        words = [m.note[:1].upper() + m.note[1:]] * bool(m.note) + [x['edit.shares'] % ', '.join(others)] * bool(others) + [x['edit.fixed']] * (not m.movable) if m else []
        self.module_text.configure(text='. '.join(words), foreground=self.win.colours['hint'])
        self.gadgets()

    def where(self): return romedit.address_of(self.address.get()) if self.address.get().strip() else None

    def tries(self, make):
        """make gives the calls of a change; what the fields hold is refused in words"""
        calls, why = tried(make)
        if why: self.say(why, 'bad')
        elif calls: self.run(*calls)
        else: self.say(self.x['edit.same'], 'hint')

    def switch(self):
        m = self.chosen()
        self.run(lambda: self.k.switch(m.address, not m.on))

    def change(self):
        m, k = self.chosen(), self.k

        def make():
            to = {f: romedit.value_of(f, v.get()) for f, v in self.field.items()}
            to['flags'] = m.flags & ~sum(b for b, _ in romedit.FLAGS) | sum(b for b, n in romedit.FLAGS if self.bits[n].get())
            now = {'name': m.name or '', 'id': (m.id or '').rstrip('\r\n')}
            return [lambda f=f, n=n: k.change(m.address, f, n) for f, n in to.items() if n != now.get(f, getattr(m, f))]
        self.tries(make)

    def remove(self):
        m, whole = self.chosen(), self.whole.get()
        self.run(lambda: self.k.remove(m.address, whole))

    def move(self):
        m, whole = self.chosen(), self.whole.get()

        def make():
            at = self.where()
            return [lambda: self.k.move(m.address, at, whole)]
        self.tries(make)

    def file_in(self, m=None):
        """a file is added, or takes the place of m"""
        x, raw, whole, k = self.x, self.raw.get() or None, self.whole.get(), self.k
        at, why = tried(self.where)
        if why: return self.say(why, 'bad')
        p = self.win.ask.file(x['edit.replace' if m else 'edit.add'].rstrip('.'), self.win.folder_of(''))
        if not p: return
        self.win.saved['last'] = p
        name = os.path.basename(p)
        self.run(lambda: k.replace(m.address, hosttool.read(p, 'module'), name, at, raw, whole) if m else k.add(hosttool.read(p, 'module'), name, at, raw))

    def add(self): self.file_in()

    def exchange(self): self.file_in(self.chosen())

    def extract(self):
        m, raw, k, x = self.chosen(), self.raw.get() or None, self.k, self.x

        def ready(e):
            p = self.win.ask.save(x['edit.extract'].rstrip('.'), self.win.folder_of(''), e.file_name)
            if p: self.write(p, lambda: e.data, lambda: x['edit.extracted' if e.load else 'edit.extracted.raw'] % ((p,) if e.load else (p, e.address)))
        self.work(lambda: k.extract(m.address, raw), ready)

    def write(self, path, data, text):
        """a file beside the image; the dialog that gave its name has asked before one that exists is replaced"""
        self.win.saved['last'] = path
        source = self.k.path
        self.work(lambda: romedit.write(path, data(), [source], True), lambda _: self.say(text(), 'ok'))

    def set_header(self):
        def make():
            to, at = romedit.version_of(self.header.get()), romedit.address_of(self.head.get())
            return [lambda: self.k.set_header(*to, at)] if to != next(h[1:3] for h in self.v.headers if h[0] == at) else []
        self.tries(make)

    def to_bytes(self):
        t = self.tree.selection()
        if t:
            self.show_bytes(int(t[0][1:], 16))
            self.tabs.select(self.pages['bytes'])

    # ---- the bytes
    def draw_bytes(self, f):
        x = self.x
        f.columnconfigure(0, weight=1)
        f.rowconfigure(1, weight=1)
        rows = ttk.Frame(f)
        rows.grid(row=0, column=0, columnspan=2, sticky='ew', pady=(0, 6))
        a, c = ttk.Frame(rows), ttk.Frame(rows)
        a.pack(fill='x')
        c.pack(fill='x', pady=(6, 0))
        self.go, self.what, self.kind = tk.StringVar(self.top), tk.StringVar(self.top), tk.StringVar(self.top, x['edit.astext'])
        ttk.Label(a, text=x['edit.address'], width=10).pack(side='left')
        e = ttk.Entry(a, textvariable=self.go, width=10)
        e.pack(side='left', padx=(6, 6))
        e.bind('<Return>', lambda _: self.goto())

        def gadget(parent, k, call):
            self.g[k] = ttk.Button(parent, text=x[k], command=call)
            self.g[k].pack(side='left', padx=(0, 6))
        gadget(a, 'edit.show', self.goto)
        gadget(a, 'edit.previous', lambda: self.page(-1))
        gadget(a, 'edit.next', lambda: self.page(1))
        ttk.Label(c, text=x['edit.search.for'], width=10).pack(side='left')
        e = ttk.Entry(c, textvariable=self.what, width=40)
        e.pack(side='left', padx=(6, 6))
        e.bind('<Return>', lambda _: self.search())
        ttk.Combobox(c, textvariable=self.kind, values=(x['edit.astext'], x['edit.ashex']), state='readonly', width=12).pack(side='left', padx=(0, 6))
        gadget(c, 'edit.search', self.search)
        gadget(c, 'edit.found', self.next_found)
        t = self.dump = tk.Text(f, font='TkFixedFont', height=ROWS, width=4 + 8 + 3 * WIDE + WIDE, wrap='none', state='disabled', cursor='arrow', borderwidth=0, padx=6, pady=4)
        t.grid(row=1, column=0, sticky='nsew')
        self.bar = ttk.Scrollbar(f, orient='vertical', command=self.roll)
        self.bar.grid(row=1, column=1, sticky='ns')
        for ev in ('<MouseWheel>', '<Button-4>', '<Button-5>'): t.bind(ev, lambda e: (self.roll('scroll', -3 if e.delta > 0 or e.num == 4 else 3), 'break')[1])
        if tk.TkVersion >= 9: t.bind('<TouchpadScroll>', self.pad)
        t.tag_configure('at', background='#3b6fb5', foreground='#ffffff')
        t.bind('<Button-1>', self.clicked)
        t.bind('<Next>', lambda _: self.page(1))
        t.bind('<Prior>', lambda _: self.page(-1))
        self.spot = self.text(f, 80)
        self.spot.grid(row=2, column=0, sticky='w', pady=(4, 0))
        b = ttk.LabelFrame(f, text=x['edit.bytes'], padding=(10, 4, 10, 6))
        b.grid(row=3, column=0, sticky='ew', pady=(6, 0))
        b.columnconfigure(1, weight=1)
        self.hex, self.chars = tk.StringVar(self.top), tk.StringVar(self.top)
        for i, (k, v) in enumerate((('edit.hex', self.hex), ('edit.text', self.chars))):
            ttk.Label(b, text=x[k], width=13).grid(row=i, column=0, sticky='w', pady=(6 * i, 0))
            ttk.Entry(b, textvariable=v, font='TkFixedFont').grid(row=i, column=1, sticky='ew', pady=(6 * i, 0))
        self.g['edit.put'] = ttk.Button(b, text=x['edit.change'], command=self.edit)
        self.g['edit.put'].grid(row=1, column=2, padx=(6, 0))
        self.hex.trace_add('write', lambda *_: self.hex_set())
        self.chars.trace_add('write', lambda *_: self.chars_set())

    def show_bytes(self, address):
        """the lines around an address, with the bytes from it to the end of its line in the fields below"""
        if not self.v: return
        base, size = next(((b, n) for b, n in self.v.parts if b <= address < b + n), (None, 0))
        if base is None: return self.say(self.x['edit.outside'] % address, 'bad')
        full = ROWS * WIDE
        start = self.start
        if not (base <= start <= address < start + full): start = base + (address - base) // WIDE * WIDE
        self.at, self.start = address, start
        k, n, line = self.k, min(full, base + size - start), min(WIDE - (address - base) % WIDE, base + size - address)
        self.work(lambda: (address, start, k.bytes(start, n), k.bytes(address, line)), self.lines)

    def lines(self, got):
        address, start, d, own = got
        self.draw_lines(start, d)
        self.go.set('%06X' % address)
        self.shown_bytes = own
        self.setting = True
        self.hex.set(hexed(own))
        self.chars.set(text_of(own))
        self.setting = False
        at, size, kind, names = next(s for s in self.v.spots if s[0] <= address < s[0] + s[1])
        self.spot.configure(text=self.x['edit.spot'] % (address, ', '.join(romedit._shown(n or '') for n in names) or self.x['edit.spot.' + kind], at, count(self.x, 'byte', size)))

    def draw_lines(self, start, d):
        address, t = self.at, self.dump
        t.configure(state='normal')
        t.delete('1.0', 'end')
        for i in range(0, len(d), WIDE): t.insert('end', '%06X  %-*s  %s\n' % (start + i, 3 * WIDE - 1, hexed(d[i:i + WIDE]), text_of(d[i:i + WIDE])))
        row, col = divmod(address - start, WIDE)
        if 0 <= row < ROWS:
            for c, n in ((8 + 3 * col, 2), (8 + 3 * WIDE + 1 + col, 1)): t.tag_add('at', '%d.%d' % (row + 1, c), '%d.%d' % (row + 1, c + n))
        t.configure(state='disabled')
        whole, first = sum(n for _, n in self.v.parts), self.line_of(start)
        self.bar.set(first / whole, min(1, (first + len(d)) / whole))

    def line_of(self, address):
        """how many bytes of the image lie before an address, its parts taken one after the other"""
        i = next(i for i, (b, n) in enumerate(self.v.parts) if b <= address < b + n)
        return sum(n for _, n in self.v.parts[:i]) + address - self.v.parts[i][0]

    def roll(self, how, by, what='units'):
        """the bar and the wheel: other lines, the address and its bytes stay; the last place asked for while the worker reads is taken after it"""
        if not self.v or self.start < 0: return
        whole = sum(n for _, n in self.v.parts)
        now = self.line_of(self.start) if self.waiting is None else self.waiting
        to = float(by) * whole if how == 'moveto' else now + int(by) * WIDE * (ROWS - 1 if what == 'pages' else 1)
        self.waiting = max(0, min(int(to) // WIDE * WIDE, whole - ROWS * WIDE))
        if not self.busy: self.roll_on()

    def roll_on(self):
        to, self.waiting = self.waiting, None
        for b, n in self.v.parts:
            if to < n: break
            to -= n
        start, k = b + min(to, n - ROWS * WIDE), self.k

        def drawn(d):
            self.start = start
            self.draw_lines(start, d)
            if self.waiting is not None: self.roll_on()
        self.work(lambda: k.bytes(start, ROWS * WIDE), drawn)

    def clicked(self, e):
        self.dump.focus_set()
        row, col = map(int, self.dump.index('@%d,%d' % (e.x, e.y)).split('.'))
        i = (col - 8) // 3 if 8 <= col < 8 + 3 * WIDE else col - 9 - 3 * WIDE if 9 + 3 * WIDE <= col < 9 + 4 * WIDE else 0
        if self.v and not self.busy: self.show_bytes(min(self.start + (row - 1) * WIDE + i, next(b + n for b, n in self.v.parts if b <= self.start < b + n) - 1))

    def pad(self, e):
        """Tk 9: two deltas in one number, in points"""
        self.rest -= float(self.top.tk.call('tk::PreciseScrollDeltas', e.delta)[1])
        high = tkinter.font.nametofont('TkFixedFont', self.top).metrics('linespace')
        by = int(self.rest / high)
        if by:
            self.rest -= by * high
            self.roll('scroll', by)
        return 'break'

    def goto(self):
        at, why = tried(lambda: romedit.address_of(self.go.get()))
        if why: self.say(why, 'bad')
        else: self.show_bytes(at)

    def page(self, by):
        """the lines before or after those shown, into the next part of the image at an end"""
        if not self.v or self.busy: return 'break'
        i = next(i for i, (b, n) in enumerate(self.v.parts) if b <= self.start < b + n)
        (b, n), to = self.v.parts[i], self.start + by * ROWS * WIDE
        if to < b: to = b if self.start > b or not i else sum(self.v.parts[i - 1]) - ROWS * WIDE
        elif to >= b + n: to = self.v.parts[i + 1][0] if i + 1 < len(self.v.parts) else self.start
        self.start = -1
        self.show_bytes(to)
        return 'break'

    def hex_set(self):
        """the text follows the bytes typed"""
        if self.setting: return
        d, why = tried(lambda: romedit.hexbytes(self.hex.get()))
        self.setting = True
        if d is not None:
            self.shown_bytes = d
            self.chars.set(text_of(d))
        self.setting = False

    def chars_set(self):
        """the bytes follow the text typed; a character left as it was keeps its byte, also one that is shown as a point"""
        if self.setting: return
        d, old = self.chars.get(), self.shown_bytes
        shown = text_of(old)
        self.setting = True
        if len(d) == len(old) and all(ord(c) < 256 for c in d): self.hex.set(hexed(bytes(o if c == s else ord(c) for c, s, o in zip(d, shown, old))))
        self.setting = False

    def edit(self):
        at, k = self.at, self.k

        def put(at, new, old):
            """what differs of the bytes typed, from the first to the last"""
            differs = [i for i, b in enumerate(new) if i >= len(old) or b != old[i]]
            return k.edit(at + differs[0], new[differs[0]:differs[-1] + 1]) if differs else []

        def make():
            d = romedit.hexbytes(self.hex.get())
            n = len(self.chars.get())
            if n != len(d): raise Refused(self.x['edit.length'] % (count(self.x, 'character', n), count(self.x, 'byte', len(d))))
            base, size = next(p for p in self.v.parts if p[0] <= at < sum(p))
            return [lambda: put(at, d, k.bytes(at, min(len(d), base + size - at)))]
        self.tries(make)

    def search(self):
        k, what = self.k, self.what.get()
        want, why = tried(lambda: romedit.hexbytes(what) if self.kind.get() == self.x['edit.ashex'] else what)
        if why: return self.say(why, 'bad')
        self.work(lambda: k.search(want), self.hits_set)

    def hits_set(self, hits):
        self.hits = hits
        self.say(self.x['edit.hits'] % (count(self.x, 'place', len(hits)), ', '.join('$%06X' % a for a in hits[:8]) + (', ...' if len(hits) > 8 else '')) if hits else self.x['edit.nohit'] % self.what.get(), '' if hits else 'note')
        if hits: self.show_bytes(hits[0])

    def next_found(self): self.show_bytes(next((a for a in self.hits if a > self.at), self.hits[0]))

    # ---- the comparison
    def draw_compare(self, f):
        x = self.x
        f.columnconfigure(0, weight=1)
        f.rowconfigure(1, weight=1)
        a = ttk.Frame(f)
        a.grid(row=0, column=0, sticky='ew', pady=(0, 6))
        a.columnconfigure(1, weight=1)
        self.other = tk.StringVar(self.top)
        ttk.Label(a, text=x['edit.with']).grid(row=0, column=0, sticky='w')
        l = self.text(a, 340)
        l.configure(textvariable=self.other)
        l.grid(row=0, column=1, sticky='w', padx=(6, 0))
        self.g['edit.compare'] = ttk.Button(a, text=x['edit.compare'], command=self.compare)
        self.g['edit.compare'].grid(row=0, column=2)
        t = self.rows = ttk.Treeview(f, columns=('here', 'there'), height=16, selectmode='browse')
        for c, k, w in (('#0', 'what', 330), ('here', 'here', 270), ('there', 'there', 270)):
            t.heading(c, text=x['edit.column.' + k], anchor='w')
            t.column(c, width=w)
        self.win.listed(t).grid(row=1, column=0, sticky='nsew')
        for ev in ('<Double-Button-1>', '<Return>'): t.bind(ev, lambda _: self.to_run())
        self.compare_text = self.text(f, 80)
        self.compare_text.grid(row=2, column=0, sticky='w', pady=(4, 0))

    def compare(self):
        p, k = self.win.ask.file(self.x['edit.compare'].rstrip('.'), self.win.folder_of('')), self.k
        if not p: return
        self.win.saved['last'] = p

        def call():
            s = romedit.sources(p)[0]
            o = romedit.opened_source(s)
            return p, s, k.compare(o), k.difference(o)
        self.work(call, self.compare_set)

    def compare_set(self, got):
        p, s, mods, runs = got
        x, t = self.x, self.rows
        self.compared = got
        self.other.set('%s (%s)' % (p, s.what))
        t.delete(*t.get_children())
        of = lambda m: '$%06X, %s' % (m.address, count(x, 'byte', m.size)) if m else x['edit.absent']
        what = lambda a, b, l: ', '.join(x['edit.differs.' + w] for w in l) if a and b else x['edit.only.here' if a else 'edit.only.there']
        cut = lambda d: hexed(d[:12]) + (' ...' if len(d) > 12 else '') if d else x['edit.absent']
        if mods:
            t.insert('', 'end', iid='mods', text=x['edit.modules.differ'] % count(x, 'module', len(mods)), open=True)
            for n, (name, a, b, l) in enumerate(mods): t.insert('mods', 'end', iid='c%d' % n, text='%s: %s' % (romedit._shown(name), what(a, b, l)), values=(of(a), of(b)))
        if runs:
            t.insert('', 'end', iid='runs', text=x['edit.runs.differ'] % count(x, 'run', len(runs)), open=len(runs) <= RUNS)
            for n, (at, a, b) in enumerate(runs[:RUNS]): t.insert('runs', 'end', iid='r%d' % n, text='$%06X, %s' % (at, count(x, 'byte', max(len(a), len(b)))), values=(cut(a), cut(b)))
        self.compare_text.configure(text=x['edit.first'] % RUNS if len(runs) > RUNS else '' if runs or mods else x['edit.equal'], foreground=self.win.colours['hint'])

    def to_run(self):
        """from a row to its bytes"""
        i = next(iter(self.rows.selection()), '')
        at = self.compared[3][int(i[1:])][0] if i[:1] == 'r' and i != 'runs' else getattr(self.compared[2][int(i[1:])][1], 'address', None) if i[:1] == 'c' else None
        if at is not None and any(b <= at < b + n for b, n in self.v.parts):
            self.show_bytes(at)
            self.tabs.select(self.pages['bytes'])

    # ---- the changes
    def draw_changes(self, f):
        x = self.x
        f.columnconfigure(0, weight=1)
        f.rowconfigure(0, weight=1)
        t = self.log = ttk.Treeview(f, columns=(), show='tree', height=14, selectmode='browse')
        t.tag_configure('undone', foreground=self.win.colours['hint'])
        self.win.listed(t).grid(row=0, column=0, sticky='nsew')
        g = ttk.Frame(f)
        g.grid(row=0, column=1, sticky='n', padx=(6, 0))
        for k, call in (('edit.savelist', self.save_list), ('edit.apply', self.apply)):
            self.g[k] = ttk.Button(g, text=x[k], width=16, command=call)
            self.g[k].pack()
        self.limit = self.text(f, 80)
        self.limit.configure(text=x['edit.limit'], foreground=self.win.colours['hint'])
        self.limit.grid(row=1, column=0, columnspan=2, sticky='w', pady=(4, 0))

    def show_changes(self):
        t = self.log
        t.delete(*t.get_children())
        for l in self.v.changes: t.insert('', 'end', text=l)
        for l in self.v.undone: t.insert('', 'end', text=self.x['edit.undone'] % l, tags=('undone',))
        if t.get_children(): t.see(t.get_children()[max(0, len(self.v.changes) - 1)])

    def save_list(self):
        p = self.win.ask.save(self.x['edit.savelist'].rstrip('.'), self.win.folder_of(''), os.path.splitext(self.source.name)[0] + '.changes')
        if p: self.write(p, self.k.change_list, lambda: self.x['file.written'] % p)

    def apply(self):
        p = self.win.ask.file(self.x['edit.apply'].rstrip('.'), self.win.folder_of(''))
        if p:
            self.win.saved['last'] = p
            self.run(lambda: self.k.apply(hosttool.read(p, 'list of changes'), os.path.basename(p)))

    # ---- the result
    def save(self, then=None):
        stem = os.path.splitext(self.source.name)[0]
        p = self.win.ask.save(self.x['edit.save'].rstrip('.'), self.win.folder_of(''), self.x['edit.name'] % stem)
        if not p: return
        k = self.k
        self.win.saved['last'] = p

        def done(got):
            notes, v = got
            self.path = p
            self.put(v)
            self.say('\n'.join([self.x['file.written'] % p] + notes), 'note' if notes else 'ok')
            if then: then()
        self.work(lambda: (k.save(p, replace=True), view(k)), done)

    def take(self, then):
        """then with the file of the image; one that has changes, or no file of its own, is saved first"""
        if self.path and not self.v.unsaved: then()
        else: self.save(then)

    def told(self, text):
        self.say('\n'.join([text % self.path] + self.v.warnings), 'note' if self.v.warnings else 'ok')

    def use(self):
        self.win.slots['kickstart'].var.set(self.path)
        self.told(self.x['edit.in.use'])

    def enlist(self):
        self.win.kick_add([self.path])
        self.told(self.x['edit.in.list'])

    # ---- the window
    def gadgets(self):
        v, m, on = self.v, self.chosen() if self.v else None, not self.busy
        tagged = bool(m) and (m.name is not None or m.on is not None)
        state = {k: bool(v) for k in self.g}
        state.update({'edit.open': True, 'edit.used': self.win.slots['kickstart'].state == 'ok' and bool(self.win.kickstart_file()), 'edit.undo': v and v.changes, 'edit.redo': v and v.undone, 'edit.off': tagged, 'edit.change': tagged,
                      'edit.found': self.hits, 'edit.savelist': v and v.changes, 'edit.sethead': v and v.headers, 'edit.tobytes': v and self.tree.selection()})
        state.update({k: m for k in ('edit.extract', 'edit.replace', 'edit.move', 'edit.remove')})
        for k, b in self.g.items(): b.configure(state='normal' if on and state[k] else 'disabled')
        for k in ('edit.use', 'edit.list'): self.g[k].configure(text=self.x[k] if not v or self.path and not v.unsaved else self.x['edit.first.saved'] % self.x[k])
        self.g['edit.off'].configure(text=self.x['edit.on' if tagged and not m.on else 'edit.off'])
        self.which.configure(state='readonly' if on and self.found else 'disabled')
        for e in self.inputs: e.configure(state='normal' if tagged else 'disabled')

    def at_work(self): return self.busy and self.k is not None

    def close(self):
        if self.at_work(): self.top.after(60, self.close)
        elif self.let_go(self.x['edit.close']): super().close()


def count(x, what, n):
    """a number with its word, which agrees with it"""
    return x['count.%s.%s' % (what, 'one' if n == 1 else 'many')] % '{:,}'.format(n)
