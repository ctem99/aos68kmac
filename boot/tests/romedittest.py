"""romedittest.py: the Kickstart export and the core of the Kickstart editor (romedit.py), on the host alone: opened and written without a change, each change with its
undo, the list of changes, every refusal by its text, relocation against amitools' ROM builder, damaged input, the export's forms and sources.
usage: tests/romedittest.py
Images made here are always tested; cart/ks.rom and the ROM collection of the resources where they are, each skip with its reason. Exit status 1 on a failure."""
import base64, io, json, os, random, shutil, struct, subprocess, sys, tempfile, time, traceback

HERE = os.path.dirname(os.path.abspath(__file__))
BOOT = os.path.dirname(HERE)
sys.path[:0] = [BOOT, HERE]
import romedit as R
import kickstarts as K
import amivol
from hosttool import Refused

DUMPS = '/Volumes/osport/resources/dumps/amiga/kickstarts'
KSROM = os.path.join(BOOT, 'cart', 'ks.rom')
EXTENDED = 'Kick31/CD32 Extended-ROM r40.60 (1993)(Commodore)(CD32).rom'
failed = []


# ---- images and files made here
def piece(name, ident, version=40, kind=9, pri=0, flags=1, body=100, tag=8):
    """(bytes for address 0, places of the addresses in them) of a module: code, its RomTag at tag, a table of addresses, the texts"""
    texts = name.encode('latin-1') + b'\0' + ident.encode('latin-1') + b'\0'
    table = tag + 26 + 2
    at = table + 8 + body
    n = at + len(texts) + 3 & -4
    d = bytearray(b'\x4e\x75' * (n // 2))
    struct.pack_into('>HIIBBBbIII', d, tag, 0x4AFC, tag, n, flags, version, kind, pri, at, at + len(name) + 1, 0)
    struct.pack_into('>II', d, table, n, at)
    d[at:n] = texts.ljust(n - at, b'\0')
    return bytes(d), (tag + 2, tag + 6, tag + 14, tag + 18, tag + 22, table, table + 4)


def based(p, at): return R._relocated(p[0], p[1], (), at)


def image(kb, base, mods, version=(40, 7), exec_=True):
    """an image without split data: a ROM header, the modules (offset, piece), $FF between them, a footer"""
    n = kb << 10
    d = bytearray(b'\xff' * n)
    struct.pack_into('>HHIII', d, 0, 0x1111, 0x4EF9, base + 0xD2, 0, 0xFFFF)
    struct.pack_into('>HH', d, 12, *version)
    if exec_: mods = [(0x100, piece('exec.library', 'exec 40.7 (1.2.93)\r\n', pri=105))] + mods
    for at, p in mods: d[at:at + len(p[0])] = based(p, base + at)
    d[-24:] = struct.pack('>II8H', 0, n, *range(24, 32))
    struct.pack_into('>I', d, n - 24, ~K.rom_sum(d) & 0xFFFFFFFF)
    return bytes(d)


def hunkfile(hunks):
    """a load file of hunks (kind, data, longs of zeros after it, [(hunk, offsets)], id of the relocation hunk)"""
    out = [struct.pack('>5I', 0x3F3, 0, len(hunks), 0, len(hunks) - 1)] + [struct.pack('>I', len(d) // 4 + z) for _, d, z, _, _ in hunks]
    for kind, d, z, rel, rid in hunks:
        out.append(struct.pack('>II', kind, z if kind == 0x3EB else len(d) // 4) + d)
        if rel and rid == 0x3FD: out.append(struct.pack('>I', rid) + (b''.join(struct.pack('>HH%dH' % len(o), len(o), to, *o) for to, o in rel) + bytes(4))[:sum(4 + 2 * len(o) for _, o in rel) + 5 & -4])     # in words, to a long
        elif rel: out.append(struct.pack('>I', rid) + b''.join(struct.pack('>II', len(o), to) + struct.pack('>%dI' % len(o), *o) for to, o in rel) + bytes(4))
        out.append(struct.pack('>I', 0x3F2))
    return b''.join(out)


def three_hunks(name='pebble.resource'):
    """a load file of code, data and BSS that point to each other"""
    p, rel = piece(name, name + ' 3.1 (4.5.94)\r\n', 3, 8, 7)
    code = p + struct.pack('>II', 4, 8)
    return hunkfile([(0x3E9, code, 0, [(0, list(rel)), (1, [len(p)]), (2, [len(p) + 4])], 0x3EC), (0x3EA, struct.pack('>III', 8, 0, 4), 0, [(0, [0]), (2, [8])], 0x3EC), (0x3EB, b'', 5, [], 0)])


MODS = [(0x1000, piece('harbor.library', 'harbor 40.1 (3.4.93)\r\n')), (0x1100, piece('lantern.device', 'lantern 40.2 (3.4.93)\r\n', 41, 3, -5)), (0x1200, piece('quarry', 'quarry 40.3 (3.4.93)\r\n', kind=0))]
SMALL, LARGE = image(256, 0xFC0000, MODS), image(512, 0xF80000, MODS)
SECOND = image(512, 0xE00000, [(0x400, piece('meadow.device', 'meadow 40.4 (3.4.93)\r\n', 40, 3)), (0x600, piece('brook.library', 'brook 40.5 (3.4.93)\r\n'))], exec_=False)
SPLIT = {}                                          # the collection's images by name, once opened


def tree(folder, limit=1 << 62):
    for top, dirs, files in os.walk(folder):
        dirs.sort()
        for f in sorted(files):
            p = os.path.join(top, f)
            if os.path.getsize(p) <= limit: yield p


def data_of(p):
    with open(p, 'rb') as f: return f.read()


def refused(f, *a, **k):
    """the text f is refused with; '' when it is not"""
    try: f(*a, **k)
    except Refused as e: return str(e)
    return ''


# ---- the checks: each returns a text with its figures, or raises
class Skip(Exception): pass


def same_bytes():
    """opened and written without a change: the same bytes"""
    n, images = 0, [('256 KB', SMALL), ('512 KB', LARGE), ('1 MB', LARGE + SECOND), ('1 MB, extended half first', SECOND + LARGE), ('256 KB twice', SMALL * 2), ('swapped', K.swapped(LARGE)),
                    ('1 MB swapped', K.swapped(LARGE + SECOND)), ('longer file', LARGE + b'tail'), ('1 MB, the same half twice', LARGE * 2), ('encrypted', K.CRYPTED + K.decrypted(K.CRYPTED + LARGE, b'key12'))]
    for name, d in images:
        k = R.Kickstart(d, name, b'key12')
        assert k.file() == d, name
        want = {'1 MB': 6, '1 MB, extended half first': 6, '1 MB swapped': 6}.get(name, 4)
        assert len(k.modules) == want, '%s: %d modules' % (name, len(k.modules))
        k.switch('quarry', False)
        assert k.file() != d and all(ok for _, _, ok in k.checksums), name
        again = R.Kickstart(k.file(), name, b'key12')
        assert [m.on for m in again.modules if m.name == 'quarry'] == [False], name
        k.undo()
        assert k.file() == d, name
        n += 1
    return '%d images made here' % n


def collection():
    """the same for every image of the resources that opens"""
    if not os.path.isdir(DUMPS): raise Skip('no ROM collection at %s' % DUMPS)
    opened, shut, split, refit = 0, 0, 0, 0
    for p in tree(DUMPS):
        try: k = R.opened(p)
        except Refused as e: shut += 1; assert str(e).startswith('Not accepted: ' + p), e; continue
        d = data_of(p)
        assert k.file() == d, p
        areas = k.areas
        assert sum(a[1] for a in areas) == sum(len(x.data) for x in k.parts), 'areas of ' + p
        m = next((m for m in k.modules if m.name != R.EXEC), None)
        if m:
            k.change(m, 'priority', m.priority ^ 1)
            assert k.file() != d, p
            refit += all(ok for _, _, ok in k.checksums)
            k.undo()
            assert k.file() == d, 'undo in ' + p
        if any(x.split for x in k.parts): split += 1; SPLIT.setdefault(k.image(), p)
        opened += 1
    assert opened, 'no image of the collection opens'
    return '%d files open, %d with split data, %d hold no Kickstart that opens; checksum right after a change in %d' % (opened, split, shut, refit)


def real_images():
    """[(name, bytes)] of ROMs for the changes: 256 KB, 512 KB, 1 MB in either order"""
    out = []
    for p in (KSROM, os.path.join(DUMPS, EXTENDED)): out.append(data_of(p) if os.path.isfile(p) else None)
    ks, ext = out
    l = [('ks.rom', ks)] if ks else []
    if ks and ext: l += [('ks.rom and its extended half', ks + ext), ('the extended half and ks.rom', ext + ks)]
    if os.path.isdir(DUMPS):
        small = next((d for d in map(data_of, tree(os.path.join(DUMPS, 'Kick13'), 0x40000)) if len(d) == 0x40000 and K.checksum(d) and any(p.split for p in R.Kickstart(d).parts)), None)
        if small: l.append(('a 256 KB ROM', small))
    return l


def steps(k):
    """[(name, function)] of every kind of change for an image, chosen by what is in it"""
    mods = [m for m in k.modules if m.name not in (None, R.EXEC) and len(m.names) == 1 and not m.header and m.name_room > 3]
    a, b = mods[0].name, max(mods[1:], key=lambda m: m.size).name
    extra = [m for m in mods if m.address < 0xF00000]
    files = {}

    def raw_piece():
        at = max(k.free, key=lambda f: f[1])
        start = at[0] + 1 & -2
        k.add(based(piece('ford', 'ford 1.1\r\n', body=2), start), 'ford.bin')

    def back(): e = files[b]; k.add(e.data, e.file_name)

    def removed(): files[b] = k.extract(b); k.remove(b)

    def swap():                                    # its own load file or raw bytes, the version changed (a load file of one hunk has 32 bytes before the code)
        e, m = k.extract(a), k.module(a)
        d = bytearray(e.data); d[32 * e.load + m.address - m.start + 11] ^= 3
        k.replace(a, bytes(d), e.file_name)
    out = [('off', lambda: k.switch(a, False)), ('on', lambda: k.switch(a, True)), ('version', lambda: k.change(a, 'version', 99)), ('priority', lambda: k.change(a, 'priority', -100)), ('flags', lambda: k.change(a, 'flags', k.module(a).flags ^ 0x80)),
           ('type', lambda: k.change(a, 'type', k.module(a).type ^ 7)), ('ID string', lambda: k.change(a, 'id', 'x')), ('ID string longer', lambda: k.change(a, 'id', 'y' * (k.module(a).id_room - 2))),
           ('header', lambda: k.set_header(41, 2)), ('bytes', lambda: k.edit(k.module(a).address + 11, b'\x55')), ('removed', removed), ('load file', lambda: k.add(tiny(), 'reed')),
           ('moved', lambda: k.move('reed', room_end(k, k.module('reed').size))), ('raw piece', raw_piece), ('replaced by a load file', lambda: k.replace('reed', tiny('moss'), 'moss')), ('load file removed', lambda: k.remove('moss')),
           ('raw piece removed', lambda: k.remove('ford')), ('added again', back), ('replaced', swap), ('name', lambda: k.change(a, 'name', 'q')), ('name longer', lambda: k.change('q', 'name', 'q' * k.module('q').name_room if not k.module('q').id.startswith('q') else 'qq'))]
    if extra: out.append(('in the extended half', lambda: k.switch(extra[0].name if extra[0].name != a else k.module(extra[0].address), False)))
    return out


def tiny(name='reed'): d, rel = piece(name, name + ' 1.2\r\n', 1, 0, body=4); return hunkfile([(0x3E9, d, 0, [(0, list(rel))], 0x3EC)])


def room_end(k, size):
    """the last address in the largest free room where size bytes fit"""
    a, n = max(k.free, key=lambda f: f[1])
    return a + n - size & -4


def changes():
    """every kind of change on every size: undo, redo, all undone, the list of changes applied to the same image, the result opened again"""
    done = 0
    for name, d in [('256 KB', SMALL), ('512 KB', LARGE), ('1 MB', LARGE + SECOND), ('1 MB, extended half first', SECOND + LARGE)] + real_images():
        k = R.Kickstart(d, name)
        for what, f in steps(k):
            where = '%s, %s' % (name, what)
            before, state, n, mods = k.image(), k.state, len(k.done), k.modules
            f()
            after = k.image()
            assert len(k.done) == n + 1 and after != before, where + ': nothing changed'
            assert all(ok for _, _, ok in k.checksums), where + ': checksum'
            now = k.modules
            assert k.undo() and k.image() == before and k.state == state and k.modules == mods, where + ': undo'
            assert k.redo() and k.image() == after and k.modules == now, where + ': redo'
            done += 1
        final, l = k.file(), k.change_list()
        again = R.Kickstart(d, name)
        again.apply(l)
        assert again.file() == final and again.changes == k.changes, name + ': the list of changes'
        whole = R.Kickstart(final, name)
        fields = lambda m: m[:9] + (m.init,)
        assert [fields(m) for m in whole.modules] == [fields(m) for m in k.modules], name + ': opened again'
        while k.undo(): pass
        assert k.file() == d and not k.unsaved, name + ': all undone'
        while k.redo(): pass
        assert k.file() == final and k.unsaved, name + ': all done again'
    if done < 100: return '%d changes, on images made here alone: no cart/ks.rom nor ROM collection' % done
    return '%d changes' % done


def values():
    """what each change writes, where it is read again"""
    k = R.Kickstart(LARGE)
    k.switch('harbor.library', False)
    m = k.module('harbor.library')
    assert not m.on and k.bytes(m.address, 2) == b'\0\0' and k.bytes(m.address + 2, 4) == struct.pack('>I', m.address)
    for f, v in (('version', 77), ('priority', -128), ('flags', 0x84), ('type', 3)):
        k.change(m, f, v)
        assert getattr(k.module(m), f) == v, f
    k.change(m, 'id', 'harbor 77.1\r\n')
    s = k.bytes(struct.unpack('>I', k.bytes(m.address + 18, 4))[0], 23)
    assert s == b'harbor 77.1\r\n'.ljust(23, b'\0') and k.module(m).id_room == 22, s
    k.change(m, 'name', 'inlet.library')
    k.change('inlet.library', 'name', 'harbour.librar')
    assert k.module('harbour.librar').name_room == 14
    k.set_header(45, 0x101)
    assert k.headers == [(0xF80000, 45, 0x101, 0xF800D2)] and K.version(k.file()) == (45, 0x101)
    k.edit(0xF81100, b'ab')
    assert k.search('AB') == [0xF81100] and k.search('AB', case=True) == [] and k.search(R.hexbytes('61 62')) == [0xF81100]
    assert k.dump(0xF81100, 4) == ['F81100  61624E75%s  abNu' % (' ' * 28)], k.dump(0xF81100, 4)
    o = R.Kickstart(LARGE)
    assert (0xF81100, b'ab', b'Nu') in k.difference(o) and k.difference(k) == [] and len(k.difference(R.Kickstart(LARGE + SECOND))) >= len(k.difference(o)) + 1
    o.switch('quarry', False); o.remove('lantern.device'); o.add(tiny(), 'reed')
    got = {n: w for n, a, b, w in R.Kickstart(LARGE).compare(o)}
    assert got == {'quarry': ['on', 'contents'], 'lantern.device': [], 'reed': []}, got
    assert [(a, n) for a, n in k.free if n > 0x1000] == [(max(a for a, n in k.free if n > 0x1000), max(n for a, n in k.free))], k.free
    x = R.Kickstart(LARGE)
    r = max(x.free, key=lambda f: f[1])
    x.remove('quarry')
    q = max(x.free, key=lambda f: f[1])
    assert q[0] == 0xF81208 and sum(q) == sum(r), (r, q)      # its room, from the RomTag on, joins the fill after it
    x.add(three_hunks(), 'pebble', 0xF90000)
    p = x.module('pebble.resource')
    assert (p.start, p.sure, p.movable) == (0xF90000, True, True)
    code = len(piece('pebble.resource', 'pebble.resource 3.1 (4.5.94)\r\n')[0])
    data, bss = p.start + code + 8, p.start + code + 20
    assert struct.unpack('>5I', x.bytes(p.start + code, 20)) == (data + 4, bss + 8, p.start + 8, 0, bss + 4), x.dump(p.start + code, 20)
    x.move(p, 0xFA0004)
    p = x.module('pebble.resource')
    assert x.bytes(0xF90000, p.size) == b'\xff' * p.size and struct.unpack('>5I', x.bytes(p.start + code, 20)) == tuple(v and v + 0x10004 for v in (data + 4, bss + 8, 0xF90008, 0, bss + 4))
    e = x.extract(p)
    y = R.Kickstart(LARGE); y.add(e.data, e.file_name, 0xFA0004)
    assert e.load and y.bytes(p.start, p.size) == x.bytes(p.start, p.size)
    w = x.extract(p, raw=True)
    y = R.Kickstart(LARGE); y.add(w.data, w.file_name)
    assert not w.load and y.module('pebble.resource').start == 0xFA0004 and not y.module('pebble.resource').movable
    n = x.add(three_hunks(), 'pebble', 0xF90000)
    assert n == ['pebble.resource: another module of this name is in the image', '20 bytes of it are for data that starts as zeros (BSS); in the ROM they cannot be written'], n
    assert x.module({'name': 'pebble.resource', 'nth': 1}).start == 0xFA0004
    x.remove(0xFA0004)
    assert x.module('pebble.resource').start == 0xF90000
    return 'fields, texts, search, hexadecimal, differences, addresses of three hunks'


def relocation():
    """the modules of images with split data against amitools' ROM builder: at another address, and through the load file; and load files of three hunks"""
    from amitools.binfmt.Relocate import Relocate
    from amitools.binfmt.hunk.BinFmtHunk import BinFmtHunk
    from amitools.rom.rombuilder import RomEntryBinImg
    from amitools.rom.romsplitter import RomSplitter
    f = three_hunks()
    img = BinFmtHunk().load_image_fobj(io.BytesIO(f))
    new = R._load_file(f, 'pebble')
    for at in (0, 0xF80000, 0xE12344): assert R._relocated(new.data, new.relocs, (), at) == bytes(RomEntryBinImg('x', img).get_data(at)), 'three hunks at $%X' % at
    rel = hunkfile([(0x3E9, bytes(8) + struct.pack('>I', 4), 0, [(1, [8])], 0x3FD), (0x3EA, bytes(16), 0, [], 0)])                    # HUNK_RELRELOC32 in the first hunk
    new = R._load_file(rel, 'x')
    assert new.relocs == () and new.data == bytes(Relocate(BinFmtHunk().load_image_fobj(io.BytesIO(rel))).relocate_one_block(0xF80000)), 'relative relocation'
    if not SPLIT: raise Skip('three hunks the same; no image with split data')
    count = bcpl = longs = 0
    for d, path in SPLIT.items():
        k = R.Kickstart(d)
        for part in k.parts:
            if not part.split: continue
            rom = next(m for key, m in R._split_roms().items() if key[:2] == (len(part.first), part.base) and (key[3] == R._long(part.first, len(part.first) - 24) if key[2] else key[3] == ~K.rom_sum(part.first) & 0xFFFFFFFF))
            s = RomSplitter()
            s.rom_data, s.remus_rom = part.first, type('Rom', (), {'base_addr': part.base})
            for e in rom:
                q = next(q for q in k.state.pieces if k.parts[q.part] is part and q.start == e.offset)
                if q.relocs is None or q.brelocs: bcpl += 1; continue
                old, own = part.base + q.start, bytes(part.first[q.start:q.end])
                for at in (0xF84320, 0x200004): assert bytes(RomEntryBinImg('x', s.extract_bin_img(e)).get_data(at)) == R._relocated(own, q.relocs, (), at - old), '%s at $%X' % (path, old)
                f = R._hunks(R._relocated(own, q.relocs, (), -old), q.relocs)
                assert bytes(RomEntryBinImg('x', BinFmtHunk().load_image_fobj(io.BytesIO(f))).get_data(old)) == own, 'load file, %s at $%X' % (path, old)
                count += 1; longs += len(q.relocs)
    return '%d modules of %d images, %d addresses, the same; %d with BCPL or unknown addresses not compared' % (count, len(SPLIT), longs, bcpl)


def moved_real():
    """in an image with split data: every module that can be moved, moved away and back, gives the first bytes"""
    if not os.path.isfile(KSROM): raise Skip('no %s' % KSROM)
    d, n = data_of(KSROM), 0
    k = R.Kickstart(d + b'\xff' * 0x80000, 'ks.rom')       # an empty extended half, for the room
    assert [p.base for p in k.parts] == [0xF80000, 0xE00000], [hex(p.base) for p in k.parts]
    for m in k.modules:
        if not m.movable or m.address != m.start and k.module(m.start).address != m.address: continue
        k.move(m, 0xE00100, whole=True)
        there = k.module(0xE00100)
        assert there.names == m.names and there.size == m.size
        k.move(there, m.start, whole=True)
        n += 1
    if not n: raise Skip('its checksum is not in the split data')
    assert k.file() == d + b'\xff' * 0x80000
    return '%d modules' % n


def refusals():
    """every refusal by its text"""
    k = R.Kickstart(LARGE, 'made.rom')
    tag = tiny()
    big = image(512, 0xF80000, MODS)[:0x7FF00]
    pair = hunkfile([(0x3E9, piece('elm', 'elm 1.1\r\n')[0] + based(piece('oak', 'oak 1.1\r\n'), 0), 0, [], 0)])
    two_a, two_b = piece('elm', 'elm 1.1\r\n'), piece('oak', 'oak 1.1\r\n')
    n = len(two_a[0])
    two = hunkfile([(0x3E9, two_a[0] + based(two_b, n), 0, [(0, list(two_a[1]) + [n + o for o in two_b[1]])], 0x3EC)])
    k.add(two, 'grove', 0xF90000)
    k.add(tag, 'reed', 0xF91000)
    twice = R.Kickstart(LARGE); twice.add(tag, 'reed', 0xF90000); twice.add(tag, 'reed', 0xF91000)
    head = R.Kickstart(LARGE)
    l = lambda *ops, **more: json.dumps({'kind': 'Kickstart changes', 'version': 1, 'changes': list(ops), **more}).encode()
    size = len(R._load_file(tag, '')[0])
    largest = max(n - (-a & 3) for a, n in k.free)
    nul = image(512, 0xF80000, [(0x1000, piece('a', 'b'))])
    cases = [
        (lambda: k.switch('exec.library', False), 'Not switched off: exec.library (the image would be without exec.library)'),
        (lambda: k.remove('exec.library'), 'Not removed: exec.library (the image would be without exec.library)'),
        (lambda: k.change('exec.library', 'name', 'exec'), 'Not changed: exec.library (the image would be without exec.library)'),
        (lambda: k.edit(k.module('exec.library').address, b'\0'), 'Not changed: 1 byte at $F80108 (the image would be without exec.library)'),
        (lambda: k.replace('exec.library', tag, 'reed'), 'Not replaced: exec.library (its limits are not known in this image, and the header starts it)'),
        (lambda: k.move('exec.library'), 'Not moved: exec.library (the places of its addresses are not known in this image)'),
        (lambda: k.switch('nowhere', False), 'Not found: nowhere (no module of this name in the image)'),
        (lambda: k.switch(0xF80002, False), 'Not found: a module at $F80002'),
        (lambda: twice.remove('reed'), 'Not found: reed (2 modules have this name, at $F90008, $F91008; the address says which)'),
        (lambda: k.remove('elm'), 'Not removed: elm (one piece with oak; they go together)'),
        (lambda: k.move('oak'), 'Not moved: oak (one piece with elm; they go together)'),
        (lambda: k.replace('elm', tag, 'reed'), 'Not replaced: elm (one piece with oak; they go together)'),
        (lambda: k.move('harbor.library'), 'Not moved: harbor.library (the places of its addresses are not known in this image)'),
        (lambda: k.extract('harbor.library', raw=False), 'Not extracted: harbor.library as a load file (the places of its addresses are not known in this image; as raw bytes it can be)'),
        (lambda: k.move('reed', 0xF81100), 'Not moved: reed (%d bytes at $F81100 go over lantern.device)' % size),
        (lambda: k.move('reed', 0xF80000), 'Not moved: reed (%d bytes at $F80000 go over bytes in use, of no module known)' % size),
        (lambda: k.move('reed', 0xFFFFE0), 'Not moved: reed (%d bytes at $FFFFE0 go beyond the end of the image, $FFFFFF)' % size),
        (lambda: k.move('reed', 0xFFFFFC - (size + 3 & -4)), 'Not moved: reed (%d bytes at $%06X go over the footer, the last 24 bytes)' % (size, 0xFFFFFC - (size + 3 & -4))),
        (lambda: k.move('reed', 0xF92002), 'Not moved: reed ($F92002 is no multiple of 4)'),
        (lambda: k.move('reed', 0x1000), 'Not moved: reed (at $001000, outside the image, $F80000 to $FFFFFF)'),
        (lambda: k.add(tag, 'reed', 0xF81200), 'Not added: reed (%d bytes at $F81200 go over quarry)' % size),
        (lambda: k.add(tag, 'reed', 0xFFFFE8), 'Not added: reed (%d bytes at $FFFFE8 go beyond the end of the image, $FFFFFF)' % size),
        (lambda: k.add(pair.replace(b'\x4a\xfc', b'\x4e\x71'), 'elm'), 'Not added: elm (a load file with no RomTag)'),
        (lambda: k.add(pair[:60], 'elm'), 'Not accepted: elm (a load file that is cut off)'),
        (lambda: k.add(pair[:30], 'elm'), 'Not accepted: elm (a damaged load file, or one with a hunk that LoadSeg() does not take)'),
        (lambda: k.add(pair, 'elm'), 'Not added: elm (a load file with no RomTag)'),       # its RomTags' pointers are not relocated
        (lambda: k.add(b'\0' * 64, 'zeros'), 'Not added: zeros (neither a load file nor a raw piece with a RomTag; without one, the address it is linked for has to be given)'),
        (lambda: k.add(b'\0' * 64, 'zeros', raw=False), 'Not added: zeros (no load file)'),
        (lambda: k.add(b'', 'zeros'), 'Not added: zeros (an empty file)'),
        (lambda: k.add(based(piece('fern', 'x'), 0xF95000), 'fern', 0xF96000), 'Not added: fern (a raw piece linked for $F95000, not for $F96000)'),
        (lambda: k.add(b'abcd', 'four', 0xF95001), 'Not added: four ($F95001 is no multiple of 2)'),
        (lambda: k.add(based(piece('fern', 'x'), 0xF81000), 'fern'), 'Not added: fern (%d bytes at $F81000 go over harbor.library)' % len(piece('fern', 'x')[0])),
        (lambda: k.add(hunkfile([(0x3E9, piece('elm', 'x', body=0x7E000)[0], 0, [(0, list(piece('elm', 'x', body=0x7E000)[1]))], 0x3EC)]), 'elm'),
         'Not added: elm (%d bytes; the largest free room has %d)' % (len(piece('elm', 'x', body=0x7E000)[0]), largest)),
        (lambda: k.add(hunkfile([(0x3EB, b'', 0x30000, [], 0)]), 'elm'), 'Not accepted: elm (a load file of 786432 bytes; an image has room for 524288 at most)'),
        (lambda: k.add(bytes(0x80004), 'zeros', 0xF80000), 'Not added: zeros (524292 bytes; an image has room for 524288 at most)'),
        (lambda: k.change('quarry', 'version', 256), 'Not changed: the version of quarry (256; a number from 0 to 255 is taken)'),
        (lambda: k.change('quarry', 'priority', -129), 'Not changed: the priority of quarry (-129; a number from -128 to 127 is taken)'),
        (lambda: k.change('quarry', 'color', 1), 'Not changed: quarry (no field color in a RomTag)'),
        (lambda: k.change('quarry', 'name', 'quarryman'), 'Not changed: the name of quarry (9 characters; it has room for 6)'),
        (lambda: k.change('quarry', 'name', ''), 'Not changed: the name of quarry (an empty text)'),
        (lambda: k.change('quarry', 'name', '\u20ac'), 'Not changed: the name of quarry (a text of ISO 8859-1 characters without NUL is taken)'),
        (lambda: k.change('quarry', 'id', 'x' * 30), 'Not changed: the ID string of quarry (32 characters; it has room for 22)'),
        (lambda: k.set_header(70000, 1), 'Not changed: the version in the header (two numbers from 0 to 65535 are taken)'),
        (lambda: k.set_header(1, 1, 0xFC0000), 'Not changed: the version in the header (no ROM header at $FC0000)'),
        (lambda: k.edit(0xFFFFE8, b'x'), 'Not changed: 1 byte at $FFFFE8 (over the footer, the last 24 bytes, which are refitted at each save)'),
        (lambda: k.edit(0x1000000, b'x'), 'Not changed: 1 bytes (at $1000000, outside the image, $F80000 to $FFFFFF)'),
        (lambda: k.bytes(0xF7FFFF, 4), 'Not found: $F7FFFF (outside the image, $F80000 to $FFFFFF)'),
        (lambda: k.edit(0xF80000, b''), 'Not changed: $F80000 (no bytes are given)'),
        (lambda: R.hexbytes('4E7'), 'Not accepted: 4E7 (bytes as pairs of hexadecimal digits are taken)'),
        (lambda: k.search(''), 'Not accepted: an empty text to search for'),
        (lambda: k.apply(b'{', 'my.changes'), 'Not accepted: my.changes (no list of Kickstart changes, or a damaged one)'),
        (lambda: k.apply(l(version=9), 'my.changes'), 'Not accepted: my.changes (a list of version 9; version 1 is read)'),
        (lambda: k.apply(l({'op': 'switch', 'module': {'name': 'quarry'}, 'on': 1}), 'my.changes'), 'Not accepted: my.changes (change 1 is damaged)'),
        (lambda: k.apply(l({'op': 'set', 'module': {'name': 'quarry'}, 'field': 'version', 'to': 3}, {'op': 'bytes', 'at': 0xF81000, 'old': '00', 'new': '01'}), 'my.changes'),
         'Not applied: my.changes (change 2 of 2: Not changed: 1 byte at $F81000 (at $F81000 the image has $4E, not $00 as where the change was made))'),
        (lambda: k.apply(l({'op': 'remove', 'module': {'name': 'poppy'}, 'whole': False}), 'my.changes'), 'Not applied: my.changes (change 1 of 1: Not found: poppy (no module of this name in the image))'),
        (lambda: R.Kickstart(b'x' * 0x40000, 'x.rom'), 'Not accepted: x.rom (no Kickstart image in it, 262144 bytes)'),
        (lambda: R.Kickstart(K.CRYPTED + LARGE, 'x.rom'), 'Not accepted: x.rom (an encrypted ROM file, AMIROMTYPE1, without a rom.key in its drawer)'),
        (lambda: R.Kickstart(K.CRYPTED + LARGE, 'x.rom', b'no'), 'Not accepted: x.rom (no Kickstart with this rom.key)'),
        (lambda: R.opened('/nowhere/x.rom'), 'Not read: /nowhere/x.rom (Kickstart: No such file or directory)'),
        (lambda: R.shaped(LARGE, 'made.rom', 256), 'Not exported: made.rom in 256 KB (its two halves of 256 KB are not the same)'),
        (lambda: R.shaped(LARGE, 'made.rom', 300), 'Not accepted: a size of 300 KB (256, 512 or 1024 is taken)'),
    ]
    if os.path.isfile(KSROM):
        s = R.Kickstart(data_of(KSROM), 'ks.rom')
        if s.module(R.EXEC).header:
            cases += [(lambda: s.remove('exec.library'), 'Not removed: exec.library (the image would be without exec.library)'), (lambda: s.move('exec.library', whole=True), 'Not moved: exec.library (the header of the image lies in its room)'),
                      (lambda: s.replace('exec.library', tag, 'reed', whole=True), 'Not replaced: exec.library (the header of the image lies in its room, and reed begins with none)'),
                      (lambda: s.remove('alert.hook'), 'Not removed: alert.hook (the header of the image lies in its room)')]
    for n, (f, want) in enumerate(cases):
        at = [(x.file(), x.state, len(x.done)) for x in (k, twice)]
        got = refused(f)
        assert got == want, 'refusal %d:\n    %s\n  instead of\n    %s' % (n + 1, got or '(done)', want)
        assert [(x.file(), x.state, len(x.done)) for x in (k, twice)] == at, 'refusal %d changed the image: %s' % (n + 1, want)
    w = R.Kickstart(LARGE).warnings()
    assert w == ['The port does not start from this image: its cold start starts no extension at $F00000, where the cartridge is'], w
    if os.path.isfile(KSROM):
        s = R.Kickstart(data_of(KSROM))
        assert s.warnings() == [], s.warnings()
        s.change(R.EXEC, 'version', 33)
        assert s.warnings() == ['The port does not start from this image: its exec.library is version 33, and the cartridge calls functions of version 36'], s.warnings()
    return '%d texts, the image unchanged after each' % len(cases)


def replaced_exec():
    """in an image with split data: exec.library extracted as a load file and put in again with a change"""
    if not os.path.isfile(KSROM): raise Skip('no %s' % KSROM)
    d = data_of(KSROM)
    k = R.Kickstart(d)
    if not k.module(R.EXEC).header: raise Skip('its checksum is not in the split data')
    e = k.extract(R.EXEC)
    k.replace(R.EXEC, e.data, 'exec', whole=True)
    assert e.load and k.image() == d
    k.change(R.EXEC, 'version', 44)
    e = k.extract(R.EXEC, raw=True)
    j = R.Kickstart(d)
    j.replace(R.EXEC, e.data, e.file_name, whole=True)
    assert j.module(R.EXEC).version == 44 and j.image() == k.image()
    return 'as a load file and as raw bytes'


def exercise(k):
    """everything an image is asked for, and a change of every kind; refusals are results"""
    k.areas, k.checksums, k.headers, k.warnings(), k.search('exec')
    mods = k.modules
    for m in mods[:2] + mods[-2:]:
        for f in (lambda: k.switch(m, not m.on), lambda: k.change(m, 'name', 'z'), lambda: k.change(m, 'id', 'z'), lambda: k.extract(m), lambda: k.move(m, whole=True), lambda: k.replace(m, tiny(), 'reed', whole=True), lambda: k.remove(m, whole=True)):
            try: f()
            except Refused: pass
    try: k.add(tiny(), 'reed')
    except Refused: pass
    k.file(), k.change_list()
    while k.undo(): pass


def damaged():
    """cut files and changed bytes: a refusal or a result, no error of the program"""
    rnd = random.Random(68000)
    runs = {'images': 0, 'load files': 0, 'lists': 0}

    def attempt(kind, f, what):
        runs[kind] += 1
        try: f()
        except Refused as e: assert str(e).startswith('Not '), e
        except Exception: raise AssertionError('%s %s:\n%s' % (kind, what, traceback.format_exc()))
    tagged = [0x100 + 8] + [at + 8 for at, _ in MODS]
    for n in range(60):
        d = bytearray((SMALL, SMALL, LARGE + SECOND)[n % 3])
        at = [rnd.choice(tagged) + rnd.randrange(26) + (0 if rnd.random() < .8 else 26) for _ in range(rnd.randrange(1, 4))] + ([rnd.randrange(24)] if n % 5 == 0 else []) + ([len(d) - rnd.randrange(1, 25)] if n % 4 == 0 else [])
        for a in at: d[a] = rnd.randrange(256)
        attempt('images', lambda: exercise(R.Kickstart(bytes(d))), 'bytes at %s' % at)
    for n in (0, 1, 3, 11, 0x3FFFF, 0x40000, 0x40001, 0x60000, 0x7FFFF, 0x80001, 0xBFFFF, 0xC0000, 0xFFFFF):
        for d in (LARGE + SECOND, SMALL * 4, SECOND + LARGE): attempt('images', lambda: exercise(R.Kickstart(d[:n])), 'cut at %d' % n)
    for d in (bytes(0x80000), b'\xff' * 0x80000, LARGE[:0x10] + bytes(0x7FFF0), K.CRYPTED, K.CRYPTED + LARGE[:100]): attempt('images', lambda: exercise(R.Kickstart(d, key=b'k')), 'fill')
    if os.path.isfile(KSROM):
        rom = data_of(KSROM)
        for n in range(6):
            d = bytearray(rom); at = [rnd.randrange(len(d)) for _ in range(3)]
            for a in at: d[a] ^= 1 << rnd.randrange(8)
            attempt('images', lambda: exercise(R.Kickstart(bytes(d))), 'ks.rom, bytes at %s' % at)
    for whole in (three_hunks(), tiny()):
        k = R.Kickstart(SMALL)
        for n in range(0, len(whole)): attempt('load files', lambda: k.add(whole[:n], 'cut'), 'cut at %d' % n)
        for n in range(900):
            d = bytearray(whole); at = rnd.randrange(len(d)); d[at] = rnd.choice((0, 1, 0x7F, 0x80, 0xFF, rnd.randrange(256)))
            attempt('load files', lambda: k.add(bytes(d), 'changed'), 'byte %d is %d' % (at, d[at]))
            while k.undo(): pass
    k = R.Kickstart(SMALL)
    for _, f in steps(k)[:16]: f()
    text = k.change_list()
    k = R.Kickstart(SMALL)
    for n in range(300):
        d = bytearray(text); at = rnd.randrange(len(d)); d[at] = rnd.randrange(256)
        attempt('lists', lambda: k.apply(bytes(d) if n % 3 else text[:at]), 'at %d' % at)
        while k.undo(): pass
    ops = json.loads(text)
    for i, op in enumerate(ops['changes']):
        for f in list(op):
            for v in (None, True, -1, 1 << 70, 1.5, '', 'x', [], [1], [-1, 1 << 40], {}, {'name': 'quarry', 'nth': 9}, {'nth': 1}, {'name': 'quarry', 'nth': -1}, {'at': 1 << 70}, {'at': -5}, {'name': None}):
                l = {**ops, 'changes': [*ops['changes'][:i], {**op, f: v}]}
                attempt('lists', lambda: k.apply(json.dumps(l).encode()), 'change %d, %s: %r' % (i + 1, f, v))
                while k.undo(): pass
    attempt('lists', lambda: k.apply(b'[' * 100000), 'nested')
    assert k.file() == SMALL
    return ', '.join('%d %s' % (n, kind) for kind, n in runs.items())


def files():
    """written files: whole, refused over a source or without the word; the sources and the forms of the export"""
    t = tempfile.mkdtemp(prefix='romedittest')
    try:
        p = lambda n: os.path.join(t, n)
        def put(n, d):
            with open(p(n), 'wb') as f: f.write(d)
            return p(n)
        src = put('a.rom', K.swapped(LARGE))
        k = R.opened(src)
        k.switch('quarry', False)
        assert k.unsaved
        os.link(src, p('link.rom')); os.symlink(src, p('soft.rom'))
        for n in ('a.rom', 'link.rom', 'soft.rom'):
            got = refused(k.save, p(n), replace=True)
            assert got == 'Not written: %s (it is one of the files the image is made from)' % p(n), got
        put('b.rom', b'old')
        assert refused(k.save, p('b.rom')) == 'Not written: %s (a file of this name is there)' % p('b.rom') and data_of(p('b.rom')) == b'old'
        k.save(p('b.rom'), replace=True)
        assert data_of(p('b.rom')) == k.file() and K.swapped(k.file()) == k.image() and not k.unsaved and data_of(src) == K.swapped(LARGE)
        assert refused(k.save, p('no/b.rom')) == 'Not written: %s (No such file or directory)' % os.path.realpath(p('no/b.rom')) and refused(k.save, t, True) == 'Not written: %s (a drawer has this name)' % t
        # forms
        s, = R.sources(src)
        assert R.export(s) == [('', LARGE)] and R.export(s, swap=True) == [('', K.swapped(LARGE))] and R.export(s, size=1024) == [('', LARGE * 2)]
        hi, lo = (d for _, d in R.export(s, pair=True))
        assert hi == b''.join(LARGE[i:i + 2] for i in range(0, len(LARGE), 4)) and lo == b''.join(LARGE[i + 2:i + 4] for i in range(0, len(LARGE), 4))
        assert [d for _, d in R.export(s, pair=True, swap=True)] == [K.swapped(hi), K.swapped(lo)]
        assert R.write_export(p('c.rom'), R.export(s, pair=True), s) == [p('c_hi.rom'), p('c_lo.rom')] and data_of(p('c_lo.rom')) == lo
        os.unlink(p('c_hi.rom'))
        assert refused(R.write_export, p('c.rom'), R.export(s, pair=True), s) == 'Not written: %s (a file of this name is there)' % p('c_lo.rom') and not os.path.exists(p('c_hi.rom'))
        s, = R.sources(put('small.rom', SMALL * 2))
        assert R.export(s) == [('', SMALL)] and R.export(s, size=512) == [('', SMALL * 2)] and R.export(s, size=256) == [('', SMALL)]
        s, = R.sources(put('big.rom', SECOND + LARGE))
        assert R.export(s) == [('', SECOND + LARGE)] and R.export(s, size=512) == [('', LARGE)]
        put('rom.key', b'key12')
        s, = R.sources(put('locked.rom', K.CRYPTED + K.decrypted(K.CRYPTED + LARGE, b'key12')))
        assert R.export(s) == [('', LARGE)]
        got = refused(R.export, s, True)
        assert got == 'Not accepted: locked.rom (a ROM image of version 40.7, 512 KB: its cold start starts no extension at $F00000, where the cartridge is)', got
        # the payload of a disk image, in a map of 512 and of 2048 bytes to a block
        for b in (512, 2048):
            head = bytearray(32); head[4:8] = R.MAGIC
            struct.pack_into('>II', head, 20, 0x1000, 0x100000)
            entry = bytearray(b); entry[:2] = b'PM'; struct.pack_into('>III', entry, 4, 1, 8, (0x101000 + b - 1) // b); entry[48:61] = b'AOS31_Payload'
            disk = bytearray(8 * b) + bytes(head).ljust(0x1000, b'\0') + LARGE + SECOND
            disk[b:2 * b] = entry
            s, = R.sources(put('disk%d.img' % b, disk))
            assert s.started and R.export(s) == [('', LARGE + SECOND)] and R.export(s, adapted=True) == R.export(s), b
            for cut in (0, 3, b + 40, 2 * b, 8 * b + 10, 0x2000 + 8 * b, 0x80000):
                got = refused(R.sources, put('cut.img', disk[:cut]))
                assert got.startswith('Not '), (cut, got)
        volume(p)
        in_disks(p)
        if os.path.isfile(KSROM):
            s, = R.sources(KSROM)
            assert R.export(s, adapted=True) == [('', K.base(KSROM)[0])] and R.export(s) == [('', data_of(KSROM))]
        hda = os.path.join(BOOT, 'out', 'HD00_512.hda')
        real = ''
        if os.path.isfile(hda): s, = R.sources(hda); assert s.started and K.is_rom(s.data); real = ', out/HD00_512.hda'
        return 'forms, encrypted, disk images with maps of 512 and 2048 bytes%s, a volume' % (real or ' (out/HD00_512.hda absent)') + ', volumes in disk images'
    finally: shutil.rmtree(t)


def volume(p):
    """Kickstarts in Devs/Kickstarts of a volume image"""
    from amitools.fs.ADFSVolume import ADFSVolume
    from amitools.fs.blkdev.BlkDevFactory import BlkDevFactory
    from amitools.fs.FSString import FSString
    dev = BlkDevFactory().create(p('v.hdf'), options={'size': '3Mi'})
    v = ADFSVolume(dev)
    v.create(FSString('Meadow'), dos_type=0x444F5301)
    v.create_dir(FSString('Devs')); v.create_dir(FSString('Devs/Kickstarts'))
    for n, d in (('one', SMALL), ('two', K.CRYPTED + K.decrypted(K.CRYPTED + LARGE, b'key12')), ('rom.key', b'key12'), ('notes', b'text')): v.write_file(d, FSString('Devs/Kickstarts/' + n))
    v.close(); dev.close()
    got = R.sources(p('v.hdf'))
    assert [s.name for s in got] == ['one', 'two'] and [R.export(s) for s in got] == [[('', SMALL)], [('', LARGE)]], got
    d = data_of(p('v.hdf'))
    for cut in (512, 4096, len(d) // 2):
        with open(p('v2.hdf'), 'wb') as f: f.write(d[:cut])
        assert refused(R.sources, p('v2.hdf')).startswith('Not '), cut


def in_disks(p):
    """Kickstarts on the volumes inside a disk image: an Apple partition map with a payload before them, a Rigid Disk Block, and what is damaged or absent"""
    vol, b = data_of(p('v.hdf')), 512
    def put(n, d):
        with open(p(n), 'wb') as f: f.write(d)
        return p(n)
    def entry(kind, at, size):
        e = bytearray(b); e[:2] = b'PM'; struct.pack_into('>III', e, 4, 3, at // b, size // b); e[48:48 + len(kind)] = kind
        return bytes(e)
    head = bytearray(32); head[4:8] = R.MAGIC
    struct.pack_into('>II', head, 20, 0x1000, len(LARGE))
    pay, at = bytes(head).ljust(0x1000, b'\0') + LARGE, (1 << 20, 2 << 20, 6 << 20)
    def disk(payload, broken=b''):
        d = bytearray(at[2] + len(vol))
        d[b:4 * b] = entry(b'AOS31_Payload' if payload else b'Apple_Free', at[0], 1 << 20) + entry(b'AOS31_FFS', at[1], len(vol)) + entry(b'AOS31_FFS', at[2], len(vol))
        d[at[0]:at[0] + len(pay)] = pay
        d[at[1]:at[1] + len(vol)] = broken or vol
        d[at[2]:at[2] + len(vol)] = vol
        return bytes(d)
    got = R.sources(put('map.img', disk(True)))
    assert [(s.name, s.started) for s in got] == [('map.img', True)] + [('one', False), ('two', False)] * 2 and 'on Meadow' in got[1].what, got
    assert [R.export(s) for s in got] == [[('', LARGE)]] + [[('', SMALL)], [('', LARGE)]] * 2
    assert [s.name for s in R.sources(put('map.img', disk(False)))] == ['one', 'two'] * 2
    assert [s.name for s in R.sources(put('map.img', disk(False, b'DOS\1' + b'\xff' * (len(vol) - 4))))] == ['one', 'two']
    aros = b''.join(data_of(os.path.join(BOOT, 'rom', 'aros', n)) for n in ('aros-rom.bin', 'aros-ext.bin'))          # what an image made without a Kickstart starts from
    d = bytearray(at[2])
    struct.pack_into('>II', head, 20, 0x1000, len(aros))
    d[b:2 * b], d[at[0]:at[0] + 0x1000], d[at[0] + 0x1000:at[0] + 0x1000 + len(aros)] = entry(b'AOS31_Payload', at[0], 0x1000 + len(aros)), bytes(head).ljust(0x1000, b'\0'), aros
    s, = R.sources(put('aros.img', bytes(d)))
    assert s.what.endswith('512 KB, and 512 KB for $E00000') and R.export(s) == R.export(s, adapted=True) == [('', aros)], s.what
    assert 'AROS ROM' in R.opened_source(s).warnings()[0]
    bare = bytes(b)
    got = refused(R.sources, put('map.img', bare + entry(b'Apple_Free', at[0], 1 << 20) + bytes(3 << 20)))
    assert got == 'Not found: a Kickstart in %s (a disk image with no Kickstart to start from, and none in %s)' % (p('map.img'), K.DRAWER), got
    # the volume as the first partition behind a Rigid Disk Block: amitools makes the block, the bytes go into the cylinders it gives
    tool = os.path.join(os.path.dirname(sys.executable), 'rdbtool')
    if not os.path.isfile(tool): tool = os.path.join(R.amivol.VENV, 'bin', 'rdbtool')
    if os.path.exists(p('rigid.img')): os.remove(p('rigid.img'))
    r = subprocess.run([tool, p('rigid.img'), 'create', 'size=10Mi', '+', 'init', '+', 'add', 'size=3MiB', 'dostype=DOS1'], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    assert r.returncode == 0, r.stdout
    with open(p('rigid.img'), 'rb') as f: (kind, first, size), = R._partitions(f, os.path.getsize(p('rigid.img')))
    assert kind == b'RDB' and size >= 2 << 20 and first % b == 0, (kind, first, size)
    from amitools.fs.ADFSVolume import ADFSVolume
    from amitools.fs.blkdev.BlkDevFactory import BlkDevFactory
    from amitools.fs.FSString import FSString
    dev = BlkDevFactory().open(p('rigid.img'), options={'part': '0'})
    v = ADFSVolume(dev)
    v.create(FSString('Orchard'), dos_type=0x444F5301)
    v.create_dir(FSString('Devs')); v.create_dir(FSString('Devs/Kickstarts')); v.write_file(SMALL, FSString('Devs/Kickstarts/one'))
    v.close(); dev.close()
    s, = R.sources(p('rigid.img'))
    assert s.name == 'one' and 'on Orchard' in s.what and R.export(s) == [('', SMALL)], s
    d = data_of(p('rigid.img'))
    for cut in (512, 4096, first + 100, len(d) // 4): assert refused(R.sources, put('cut.img', d[:cut])).startswith('Not '), cut


def command_line():
    """aosmac list, export and edit: each change, the files written, what is refused and that nothing is written then"""
    tool, t = os.path.join(BOOT, '..', 'aosmac', 'aosmac.py'), tempfile.mkdtemp(prefix='romedittest')
    p = lambda n: os.path.join(t, n)

    def run(*a, status=0):
        r = subprocess.run([sys.executable, '-I', tool, *a], stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, encoding='utf-8')
        assert r.returncode == status, '%s: exit %d, %s' % (' '.join(a), r.returncode, r.stdout[-600:])
        return r.stdout
    try:
        for n, d in (('a.rom', LARGE), ('new.module', tiny('pasture.library'))):
            with open(p(n), 'wb') as f: f.write(d)
        k = R.opened(p('a.rom'))
        out = run('list', p('a.rom'), '--free')
        assert all(m.name in out for m in k.modules) and all('$%06X' % at in out for at, _ in k.free), out
        m, base = k.module('quarry'), k.headers[0][0]
        out = run('list', p('a.rom'), '--dump', '$%06X' % base, '32', '--search', 'QUARRY', '--search-bytes', '4a fc')
        assert k.dump(base, 32)[1] in out and all('$%06X' % x in out for x in k.search('quarry')), out
        # the changes in their order, and the same through the core
        edits = ['--off', 'quarry', '--set', '0x%06X' % m.address, 'priority', '-7', '--set', 'quarry', 'flags', 'COLDSTART+AUTOINIT', '--header', '41.5', '--add', p('new.module')]
        out = run('edit', p('a.rom'), *edits, '--to', p('b.rom'), '--save-changes', p('b.changes'), '--extract', 'pasture.library', p('out.module'))
        k.switch('quarry', False); k.change('quarry', 'priority', -7); k.change('quarry', 'flags', 0x81); k.set_header(41, 5)
        with open(p('new.module'), 'rb') as f: k.add(f.read(), 'new.module')
        assert data_of(p('b.rom')) == k.file() and data_of(p('b.changes')) == k.change_list() and data_of(p('out.module')) == k.extract('pasture.library').data, out
        assert all(c in out for c in k.changes), out
        run('edit', p('a.rom'), '--changes', p('b.changes'), '--to', p('c.rom'))
        assert data_of(p('c.rom')) == data_of(p('b.rom'))
        out = run('list', p('a.rom'), '--compare', p('b.rom'))
        assert 'quarry: priority, flags, on' in out and 'pasture.library: only in %s' % p('b.rom') in out, out
        run('edit', p('b.rom'), '--on', 'quarry', '--remove', 'pasture.library', '--put', '0x%06X' % (base + 16), 'DEAD BEEF', '--to', p('d.rom'))
        d = R.opened(p('d.rom'))
        assert d.module('quarry').on and 'pasture.library' not in [x.name for x in d.modules] and d.bytes(base + 16, 4) == b'\xde\xad\xbe\xef'
        # refused: a file that is there, a file that is read, an unknown module; no file is written then
        there = sorted(os.listdir(t)), data_of(p('b.rom'))
        assert run('edit', p('a.rom'), '--off', 'quarry', '--save-changes', p('z.changes'), '--to', p('b.rom'), status=1) == '%s: switched off\nNot written: %s (the file exists; --replace replaces it)\n' % ('quarry', p('b.rom'))
        assert 'it is one of the files the image is made from' in run('edit', p('a.rom'), '--to', p('a.rom'), '--replace', status=1)
        assert 'Not found: meadow (no module of this name in the image)' in run('edit', p('a.rom'), '--off', 'meadow', '--to', p('z.rom'), status=1)
        run('edit', p('a.rom'), '--set', 'quarry', 'version', status=2)
        assert (sorted(os.listdir(t)), data_of(p('b.rom'))) == there
        run('edit', p('a.rom'), '--to', p('b.rom'), '--replace')
        assert data_of(p('b.rom')) == LARGE
        # the export
        run('export', p('a.rom'), '--to', p('e.bin'), '--pair', '--swap')
        assert [data_of(p('e%s.bin' % e)) for e in ('_hi', '_lo')] == [d for _, d in R.export(R.sources(p('a.rom'))[0], swap=True, pair=True)]
        os.unlink(p('e_hi.bin'))
        run('export', p('a.rom'), '--to', p('e.bin'), '--pair', status=1)
        assert not os.path.exists(p('e_hi.bin'))
        run('export', p('a.rom'), '--to', p('e.bin'), '--size', '1024')
        assert data_of(p('e.bin')) == LARGE * 2
        volume(p)
        assert run('list', p('v.hdf')).splitlines()[0].split()[0] == 'one'
        assert '--name says which one' in run('export', p('v.hdf'), '--to', p('g.rom'), status=1)
        run('export', p('v.hdf'), '--name', 'two', '--to', p('g.rom'))
        assert data_of(p('g.rom')) == LARGE
        return 'list, export, edit'
    finally: shutil.rmtree(t)


def main():
    start = time.time()
    for name, f in (('opened and written', same_bytes), ('the ROM collection', collection), ('values', values), ('changes', changes), ('relocation', relocation), ('moved and back', moved_real), ('exec.library replaced', replaced_exec),
                    ('refusals', refusals), ('files and export', files), ('command line', command_line), ('damaged input', damaged)):
        at = time.time()
        try: print('ok    %s: %s (%.1f s)' % (name, f(), time.time() - at), flush=True)
        except Skip as e: print('skip  %s: %s' % (name, e), flush=True)
        except Exception as e:
            failed.append(name)
            print('FAIL  %s: %s' % (name, e if isinstance(e, AssertionError) and str(e) else traceback.format_exc()), flush=True)
    print('%s (%.0f s)' % ('failed: ' + ', '.join(failed) if failed else 'all passed', time.time() - start))
    return 1 if failed else 0


if __name__ == '__main__': sys.exit(main())
