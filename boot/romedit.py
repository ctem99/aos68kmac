"""romedit.py: the Kickstart export and the core of the Kickstart editor, without a window or a command line.

Export: sources(path) gives the Kickstarts in a file, export(source, ...) the bytes of one in the form asked for, write_export() the files.
Editor: opened(path) or Kickstart(data, name) gives an image; its modules, free room and bytes are read, and each change is a
method that returns a list of notes, or raises Refused and leaves the image as it was. Nothing is written but by write(), which refuses a file that
was read and, without replace, any file that is there.

What is known of a Kickstart image, and where from:
- A module is found by its RomTag as exec finds it (exec/resident.h struct Resident, 26 bytes): the match word $4AFC, rt_MatchTag, which
  points to the tag itself, rt_EndSkip, rt_Flags, rt_Version, rt_Type, rt_Pri, rt_Name, rt_IdString, rt_Init. With the match word 0 exec passes
  it over; the pointer to itself still shows where it is. That is how a module is switched off.
- The footer is the last 24 bytes: the checksum, the image's size, eight words of interrupt vectors.
- The split data of amitools (amitools/data/splitdata), chosen by the checksum, gives the exact limits of the modules of some images and the places
  in them that hold addresses. Only there, and for a load file added here, a module can be moved or extracted as a load file. In
  every other image a module's limits are its RomTag and its rt_EndSkip: code and data of it may lie outside them."""
import base64, collections, functools, io, json, os, re, shutil, struct, sys, tempfile, zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import amivol                                      # finds amitools, or starts the script again with it
import kickstarts as K
from hosttool import HUNK_HEADER, Refused, not_an_input, read
import formats, hosttool                                   # in ../aos68kmac, a folder that hosttool.py adds

FOOTER = 24
TAG = 26                                           # sizeof(struct Resident)
ON, OFF = b'\x4a\xfc', b'\0\0'
KB256, KB512 = 0x40000, 0x80000
EXTENDED = 0xE00000                                # the second 512 KB of a 1 MB image, unless its RomTags say otherwise
OPEN_MAX = 64 << 20                                # bytes of a file read whole
RUN_SPLIT, RUN = 16, 256                           # the shortest fill taken as free room: with split data, without
TYPES = {0: 'unknown', 1: 'task', 2: 'interrupt', 3: 'device', 8: 'resource', 9: 'library'}                     # exec/nodes.h NT_*
FLAGS = ((0x80, 'AUTOINIT'), (4, 'AFTERDOS'), (2, 'SINGLETASK'), (1, 'COLDSTART'))                               # exec/resident.h RTF_*, for a front end
EXEC = 'exec.library'

# A module as listed. address: its RomTag; start, size: its room; init: rt_Init; on: the match word is there; sure: its limits are known exactly;
# movable: its addresses are known too; header: the image's header lies in its room; names: every module in the same room; note: what to
# know of it, or ''. A piece without a RomTag has name None, address its start.
Module = collections.namedtuple('Module', 'name id version type type_name priority flags on address start size init sure movable header names name_room id_room note')
Extracted = collections.namedtuple('Extracted', 'data address load file_name names')            # load: a load file; else raw, for address
Source = collections.namedtuple('Source', 'path name what data key started')                   # one Kickstart that can be exported; started: the one a disk image starts from
Piece = collections.namedtuple('Piece', 'part start end relocs brelocs')                       # relocs None: not known
State = collections.namedtuple('State', 'pieces freed rooms')
Step = collections.namedtuple('Step', 'op text log before after notes')
New = collections.namedtuple('New', 'data relocs address bss')                                 # a file to be put in; relocs None: raw, for address


def _long(d, at): return struct.unpack_from('>I', d, at)[0]


def _shown(name): return ''.join(c if c.isprintable() else '?' for c in name)


def hexbytes(text):
    """the bytes of a text of hexadecimal digits, with or without blanks and $"""
    t = re.sub(r'[\s$]', '', text)
    if not t or len(t) % 2 or re.search(r'[^0-9a-fA-F]', t): raise Refused('Not accepted: %s (bytes as pairs of hexadecimal digits are taken)' % (_shown(text[:40]) or 'an empty text'))
    return bytes.fromhex(t)


def address_of(text):
    """the address in a text: hexadecimal digits, with or without $ or 0x"""
    t = text.strip()
    t = t[1:] if t.startswith('$') else t[2:] if t[:2] in ('0x', '0X') else t
    if not re.fullmatch(r'[0-9a-fA-F]{1,8}', t): raise Refused('Not accepted: %s (an address as hexadecimal digits is taken)' % (_shown(text.strip()[:40]) or 'an empty text'))
    return int(t, 16)


def flag_names(flags):
    """rt_Flags in words, the bits without a name in hexadecimal"""
    rest = flags & ~sum(b for b, _ in FLAGS)
    return '+'.join([n for b, n in FLAGS if flags & b] + ['$%02X' % rest] * bool(rest)) or '0'


def value_of(field, text):
    """what change() takes for a field, from a text: a number, decimal or hexadecimal with $ or 0x; the type and the flags by their names too"""
    if field not in SETS: return text
    t = text.strip()
    names = {n: k for k, n in TYPES.items()} if field == 'type' else {n.lower(): b for b, n in FLAGS} if field == 'flags' else {}
    out = 0
    for w in t.split('+') if field == 'flags' else [t]:
        w = w.strip().lower()
        n = names.get(w)
        if n is None:
            try: n = int(w[1:], 16) if re.fullmatch(r'\$[0-9a-f]+', w) else int(w, 16) if w.startswith('0x') else int(w)
            except ValueError: raise Refused('Not accepted: %s (%s: a number%s is taken)' % (_shown(t[:40]) or 'an empty text', field, ', or %s' % ', '.join(names) if names else ''))
        if n < 0 or field != 'flags': out = n; break
        out |= n
    return out


def version_of(text):
    """(version, revision) of a text such as 40.70"""
    m = re.fullmatch(r'\s*(\d{1,5})\.(\d{1,5})\s*', text)
    if not m: raise Refused('Not accepted: %s (a version and a revision with a point between them are taken)' % (_shown(text[:40]) or 'an empty text'))
    return int(m[1]), int(m[2])


def _tag(d, base):
    """offset of the first RomTag in d as it lies at address base, None without one"""
    a = d.find(ON)
    while a >= 0:
        if a + TAG <= len(d) and not (base + a) & 1 and _long(d, a + 2) == base + a and a + TAG <= _long(d, a + 6) - base <= len(d): return a
        a = d.find(ON, a + 1)


def _relocated(d, relocs, brelocs, by):
    """d with by added to the longs at relocs, and by / 4 to the BCPL addresses at brelocs"""
    out = bytearray(d)
    for a in relocs: struct.pack_into('>I', out, a, _long(d, a) + by & 0xFFFFFFFF)
    for a in brelocs: struct.pack_into('>I', out, a, _long(d, a) + by // 4 & 0xFFFFFFFF)
    return bytes(out)


# ---- load files
def _load_file(data, name):
    """a load file as New: its hunks one after another, relocated to address 0, and the places of the addresses in it"""
    from amitools.binfmt.BinImage import BIN_IMAGE_RELOC_32
    from amitools.binfmt.hunk import Hunk
    from amitools.binfmt.hunk.BinFmtHunk import BinFmtHunk
    from amitools.binfmt.hunk.HunkBlockFile import HunkBlockFile
    from amitools.binfmt.hunk.HunkLoadSegFile import HunkLoadSegFile
    no = lambda why: Refused('Not accepted: %s (%s)' % (name, why))
    try:
        blocks, file = HunkBlockFile(), HunkLoadSegFile()
        blocks.read(io.BytesIO(data), isLoadSeg=True)
        file.parse_block_file(blocks)
        overlay, segs = file.overlay_blk, BinFmtHunk().create_image_from_load_seg_file(file).get_segments()
        cut = overlay is None and blocks.blocks[-1].blk_id != Hunk.HUNK_END or any(b.blk_id in (Hunk.HUNK_CODE, Hunk.HUNK_DATA) and len(b.data) != 4 * b.size_longs for b in blocks.blocks)
    except Exception: raise no('a damaged load file, or one with a hunk that LoadSeg() does not take')            # amitools raises errors of many kinds
    if cut: raise no('a load file that is cut off')  # amitools reads one to its end
    if overlay is not None: raise no('a load file with overlays')
    total, starts = 0, {}
    for s in segs: starts[s.id] = total; total += s.size
    if total > KB512: raise no('a load file of %d bytes; an image has room for %d at most' % (total, KB512))
    out, relocs, bss = bytearray(total), set(), 0
    for s in segs:
        at, body = starts[s.id], s.data or b''
        if len(body) > s.size: raise no('a damaged load file: a hunk is longer than the size its header gives')
        out[at:at + len(body)] = body
        bss += s.size - len(body)
    for s in segs:
        at = starts[s.id]
        for to in s.get_reloc_to_segs():
            for r in s.get_reloc(to).get_relocs():
                o = at + r.get_offset()
                if r.get_offset() + 4 > s.size or o in relocs: raise no('a damaged load file: a relocation outside its hunk, or given twice')
                v = _long(out, o) + r.addend + starts[to.id]
                if r.get_type() == BIN_IMAGE_RELOC_32: relocs.add(o)
                else: v -= o                       # HUNK_RELRELOC32: the distance from the long itself, the same at every address
                struct.pack_into('>I', out, o, v & 0xFFFFFFFF)
    return New(bytes(out), tuple(sorted(relocs)), None, bss)


def _hunks(data, relocs):
    """a load file of one code hunk (dos/doshunks.h: HUNK_HEADER, HUNK_CODE, HUNK_RELOC32, HUNK_END) with data as it lies at address 0"""
    n = len(data) + 3 >> 2
    out = [HUNK_HEADER, struct.pack('>5I', 0, 1, 0, 0, n), struct.pack('>2I', 0x3E9, n), data.ljust(4 * n, b'\0')]
    if relocs: out.append(struct.pack('>3I', 0x3EC, len(relocs), 0) + struct.pack('>%dI' % len(relocs), *relocs) + bytes(4))
    return b''.join(out + [struct.pack('>I', 0x3F2)])


# ---- split data
@functools.lru_cache(1)
def _split_roms():
    """{(size, base, checksum field or None, checksum): modules} of amitools' split data; empty where a packed tool has none"""
    try:
        from amitools.rom.remusfile import RemusFileSet
        from amitools.util.DataDir import get_data_sub_dir
        s = RemusFileSet()
        s.load(get_data_sub_dir('splitdata'))
        roms = s.get_roms()
    except Exception: return {}                    # no data file, or one that is damaged: every image is then read by its RomTags
    return {(r.size, r.base_addr, r.sum_off != 0xFFFFFFFF, r.chk_sum): r.modules for r in roms}


def _split(d, base):
    """the pieces (start, end, relocs, brelocs) of an image that the split data describes, else None. The checksum is computed, not only read:
    a damaged dump still has the field of the whole one. A list of addresses is taken when every one of them points into its module"""
    mods = _split_roms().get((len(d), base, True, _long(d, len(d) - FOOTER))) if K.checksum(d) else _split_roms().get((len(d), base, False, ~K.rom_sum(d) & 0xFFFFFFFF))
    if not mods: return None
    out, at = [], 0
    for m in sorted(mods, key=lambda m: m.offset):
        s, n = m.offset, m.size
        if s < at or n <= 0 or s + n > len(d): return None
        rel, bcpl = tuple(sorted(set(m.extra.relocs))), tuple(sorted(set(m.extra.brelocs)))
        good = all(o + 4 <= n for o in rel + bcpl) and all(0 <= _long(d, s + o) - base - s <= n for o in rel) \
            and all(0 <= 4 * _long(d, s + o) - base - s <= n for o in bcpl)
        out.append((s, s + n, rel if good else None, bcpl if good else ()))
        at = s + n
    return out


# ---- an image
class Part:
    """a stretch of an image at one address: 256 or 512 KB; places: where it stands in the file, more than once when the file repeats it"""

    def __init__(self, base, data, places):
        self.base, self.first, self.data, self.places = base, bytes(data), bytearray(data), places
        blank = data.count(data[:1]) == len(data)
        self.refit = not blank and (_long(data, len(data) - 20) == len(data) or K.checksum(data))
        self.limit = len(data) - (FOOTER if self.refit else 0)                 # the bytes before the footer

    def fitted(self):
        """its bytes with the checksum refitted; as opened when nothing is changed"""
        d = bytearray(self.data)
        if self.refit and d != self.first:
            d[-FOOTER:4 - FOOTER] = bytes(4)
            struct.pack_into('>I', d, len(d) - FOOTER, ~K.rom_sum(d) & 0xFFFFFFFF)
        return bytes(d)


def _base_of(d):
    """the address d is linked for: what most of its RomTags' pointers to themselves say; else what the start address in its header says; else None"""
    votes = collections.Counter()
    a = d.find(ON)
    while a >= 0:
        if not a & 1 and a + TAG <= len(d):
            b = _long(d, a + 2) - a
            if b > 0 and b % KB256 == 0 and b + len(d) <= 1 << 32: votes[b] += 1
        a = d.find(ON, a + 1)
    if votes: return votes.most_common(1)[0][0]
    return (_long(d, 4) & -len(d) & 0xFFFFFFFF or None) if K.is_head(d) else None


def _image(d):
    """(image, what) of the first Kickstart in a file, as kickstarts.found, whatever the file's size"""
    if len(d) <= K.FILE_MAX: return K.found(d)
    first = None
    for at in range(0, len(d) - KB256 + 1, KB256):
        if not K.is_head(d[at:at + 4]) and not K.is_head(K.swapped(d[at:at + 4])): continue
        got = K.found(d[at:at + KB512])
        if got and not got[1].endswith('checksum wrong'): return got
        first = first or got
    return first


def _parts(d):
    """(parts, whether the bytes of each word are swapped, what) of the Kickstart in a file"""
    got = _image(d)
    if not got: return None
    img, what = got
    n = len(img)
    at = next((a for a in range(0, len(d) - n + 1, KB256) if d[a:a + n] == img), None)
    turned = at is None
    if turned: d = K.swapped(d); at = next(a for a in range(0, len(d) - n + 1, KB256) if d[a:a + n] == img)
    places = lambda x: [a for a in range(0, len(d) - len(x) + 1, len(x)) if d[a:a + len(x)] == x]
    default = lambda x: 0x1000000 - len(x)
    if n == KB512:
        a, b = img[:KB256], img[KB256:]
        if a == b: return [Part(_base_of(a) or default(a), a, places(a))], turned, what
        x, y = _base_of(a), _base_of(b)
        if x and y and y not in (x, x + KB256) and x != y + KB256 and K.is_head(a) and K.is_head(b) and K.checksum(a) and K.checksum(b):
            return [Part(x, a, places(a)), Part(y, b, places(b))], turned, what
    base = _base_of(img) or default(img)
    out = [Part(base, img, places(img))]
    if n == KB512 and K.SIZES[2] <= len(d) < K.SIZES[2] + KB256 and at in (0, KB512):
        other = d[KB512 - at:2 * KB512 - at]
        if other != img:
            b = _base_of(other) or EXTENDED
            if abs(b - base) >= KB512: out.append(Part(b, other, [KB512 - at])); what += ', and 512 KB for $%06X' % b
    return out, turned, what


def opened(path, key=None):
    """the Kickstart in the file at path, in every form kickstarts.base reads; key: the rom.key of an encrypted one, by default the one in its drawer"""
    d, k = _file(path, key)
    return Kickstart(d, path, k, path)


def opened_source(source):
    """the Kickstart of one of sources()"""
    return Kickstart(source.data, source.name, source.key, source.path)


def _file(path, key=None):
    """(bytes, key) of a file as it is"""
    try: size = os.path.getsize(path)
    except OSError as e: raise Refused('Not read: %s (Kickstart: %s)' % (path, e.strerror))
    if size > OPEN_MAX: raise Refused('Not accepted: %s (%d bytes; a Kickstart file of at most %d is read)' % (path, size, OPEN_MAX))
    d = read(path, 'Kickstart')
    if not d.startswith(K.CRYPTED): return d, None
    key = key or _key_beside(path)
    return d, read(key, 'rom.key') if key else None


def _key_beside(path):
    """the path of the rom.key in the drawer of a file, or None"""
    folder = os.path.dirname(path) or '.'
    return next((os.path.join(folder, n) for n in sorted(os.listdir(folder)) if n.lower() == 'rom.key'), None)


def _plain(d, name, key):
    """a file's bytes, decrypted"""
    if not d.startswith(K.CRYPTED): return d
    if not key: raise Refused('Not accepted: %s (an encrypted ROM file, AMIROMTYPE1, without a rom.key in its drawer)' % name)
    p = K.decrypted(d, key)
    if not K.is_head(p) and not K.is_head(K.swapped(p[:16])): raise Refused('Not accepted: %s (no Kickstart with this rom.key)' % name)
    return p


VERBS = {'switch': 'Not switched', 'set': 'Not changed', 'header': 'Not changed', 'bytes': 'Not changed', 'remove': 'Not removed', 'move': 'Not moved', 'add': 'Not added', 'replace': 'Not replaced'}
SETS = {'version': (11, 0, 255), 'type': (12, 0, 255), 'priority': (13, -128, 127), 'flags': (10, 0, 255)}      # offset in the RomTag, limits
# A change as a list of changes keeps it: its fields and their kinds; '?' marks one that may be null
FIELDS = {'switch': {'module': dict, 'on': bool}, 'set': {'module': dict, 'field': str, 'to': (int, str)}, 'header': {'at': int, 'to': list}, 'bytes': {'at': int, 'old': str, 'new': str},
          'remove': {'module': dict, 'whole': bool}, 'move': {'module': dict, 'whole': bool, 'at?': int}, 'add': {'file': str, 'data': str, 'at?': int, 'raw?': bool},
          'replace': {'module': dict, 'whole': bool, 'file': str, 'data': str, 'at?': int, 'raw?': bool}}
LIST = 'Kickstart changes'                         # the mark of a file of changes, and its version
LIST_VERSION = 1


class Kickstart:
    """a Kickstart image that is looked at and changed; the file it came from stays as it is"""

    def __init__(self, data, name='Kickstart', key=None, path=None):
        self.path, self.name, self.key, self.crypted = path, name, key, data.startswith(K.CRYPTED)
        self._raw = _plain(data, name, key)
        got = _parts(self._raw)
        if not got: raise Refused('Not accepted: %s (no Kickstart image in it, %d bytes)' % (name, len(data)))
        self.parts, self.swapped, self.what = got
        pieces = []
        for i, p in enumerate(self.parts):
            s = _split(p.first, p.base)
            p.split = s is not None
            pieces += [Piece(i, *x) for x in s or ()]
        self.state = State(tuple(pieces), (), {})
        self.done, self.undone, self._mark, self._seen = [], [], None, None

    # ---- what is in it
    def _where(self, address, size=1, verb='Not found', who=None):
        """(part number, offset) of an address"""
        for i, p in enumerate(self.parts):
            if p.base <= address and address + size <= p.base + len(p.data): return i, address - p.base
        raise Refused('%s: %s (%soutside the image, %s)' % (verb, who or '$%06X' % (address & 0xFFFFFFFF), 'at $%06X, ' % (address & 0xFFFFFFFF) if who else '',
                                                             ', '.join('$%06X to $%06X' % (p.base, p.base + len(p.data) - 1) for p in self.parts)))

    def _string(self, address):
        """(part number, offset, bytes) of the text at an address, up to its NUL; None when there is none of at most 255 bytes"""
        for i, p in enumerate(self.parts):
            o = address - p.base
            if 0 <= o < len(p.data):
                e = p.data.find(0, o, o + 256)
                return (i, o, bytes(p.data[o:e])) if e >= 0 else None

    def _look(self):
        """the modules and the pieces of every part, found anew after a change"""
        if self._seen: return self._seen
        mods, pieces, loose = [], list(self.state.pieces), []
        for i, p in enumerate(self.parts):
            d, base, own = bytes(p.data), p.base, [q for q in self.state.pieces if q.part == i]
            top = lambda x: re.escape(bytes([x >> 16 & 255]))
            own_address = re.escape(bytes([base >> 24])) + b'[' + top(base) + b'-' + top(base + len(d) - 1) + b']'
            tags, at = [], 0
            for a in sorted(m.start() for word in (ON, OFF) for m in re.finditer(re.escape(word) + own_address, d, re.S)):      # one search for each: some 20 times as fast
                if a < at or a & 1 or a + TAG > len(d) or _long(d, a + 2) != base + a: continue
                e = _long(d, a + 6) - base
                fine = a + TAG <= e <= len(d)
                tags.append((a, e if fine else a + TAG, fine))
                at = tags[-1][1]                   # exec goes on at rt_EndSkip
            found = {}
            for a, e, fine in tags:
                q = next((q for q in own if q.start <= a < q.end), None)
                if not q: q = Piece(i, a, e, None, ()); pieces.append(q)
                found.setdefault(q, []).append((a, fine))
            for q in own:
                if q not in found: loose.append(self._module(q, None, True, q in own, []))
            for q, l in found.items():
                names = [self._called(d, base, a) for a, _ in l]
                mods += [self._module(q, a, fine, q in own, names) for a, fine in l]
        mods.sort(key=lambda m: m.address)
        self._seen = mods, pieces, loose
        return self._seen

    def _called(self, d, base, a):
        s = self._string(_long(d, a + 14))
        return s[2].decode('latin-1').rstrip('\r\n') if s and s[2] else '$%06X' % (base + a)

    def _module(self, q, a, fine, sure, names):
        p = self.parts[q.part]
        d, start = p.data, p.base + q.start
        head = q.start == 0 and K.is_head(d)
        movable = q.relocs is not None and not head
        if a is None: return Module(None, '', None, None, '', None, None, None, start, start, q.end - q.start, None, sure, movable, head, [], 0, 0, 'no RomTag')
        n, s = self._string(_long(d, a + 14)), self._string(_long(d, a + 18))
        room = lambda x: self.state.rooms.get(x[:2], len(x[2])) if x else 0
        note = '' if sure else 'limits by its RomTag and rt_EndSkip; code and data of it may lie outside them'
        if not fine: note = 'its rt_EndSkip points to no place after it in the image'
        kind = d[a + 12]
        return Module(n[2].decode('latin-1').rstrip('\r\n') if n and n[2] else None, s[2].decode('latin-1').strip('\r\n ') if s else '', d[a + 11], kind, TYPES.get(kind, 'type %d' % kind),
                      struct.unpack_from('b', d, a + 13)[0], d[a + 10], d[a:a + 2] == ON, p.base + a, start, q.end - q.start, _long(d, a + 22), sure, movable, head, names, room(n), room(s), note)

    @property
    def modules(self):
        """[Module], by address"""
        return self._look()[0]

    @property
    def loose(self):
        """[Module] of the pieces without a RomTag"""
        return self._look()[2]

    def module(self, ref):
        """the Module of a Module, a name or an address (of its RomTag or of its room)"""
        if isinstance(ref, Module): ref = ref.address
        if isinstance(ref, dict): name, nth, at = ref.get('name'), ref.get('nth'), ref.get('at')
        else: name, nth, at = (ref, None, None) if isinstance(ref, str) else (None, None, ref)
        mods, _, loose = self._look()
        if name is not None:
            l = [m for m in mods if m.name == name]
            if not l: raise Refused('Not found: %s (no module of this name in the image)' % _shown(name))
            if nth is None and len(l) > 1: raise Refused('Not found: %s (%d modules have this name, at %s; the address says which)' % (_shown(name), len(l), ', '.join('$%06X' % m.address for m in l)))
            if (nth or 0) >= len(l) or (nth or 0) < 0: raise Refused('Not found: %s (%d in the image, number %d is asked for)' % (_shown(name), len(l), nth + 1))
            return l[nth or 0]
        m = next((m for m in mods if m.address == at), None) or next((m for m in mods + loose if m.start == at), None)
        if not m: raise Refused('Not found: a module at $%06X' % (at & 0xFFFFFFFF))
        return m

    def _ref(self, ref):
        """how a list of changes names a module: by its name, with its number when several have it; by its address without a name"""
        m = self.module(ref)
        if m.name is None: return {'at': m.address}
        l = [x.address for x in self.modules if x.name == m.name]
        return {'name': m.name} if len(l) == 1 else {'name': m.name, 'nth': l.index(m.address)}

    @property
    def headers(self):
        """[(address, version, revision, start address)] of the parts that begin with a ROM header"""
        return [(p.base,) + K.version(p.data) + (_long(p.data, 4),) for p in self.parts if K.is_head(p.data)]

    @property
    def checksums(self):
        """[(address, the checksum in the footer or None, whether the bytes as saved have the right one)] of the parts"""
        out = []
        for p in self.parts:
            d = p.fitted()
            out.append((p.base, _long(d, len(d) - FOOTER) if p.refit else None, K.checksum(d)))
        return out

    def _free(self):
        """[(part number, start, end)] of the free room: fill to the end of a run, and what the editor freed. Without split data only runs outside every
        module, of $FF anywhere, of $00 only up to the next module or the footer: a shorter one, or one of zeros inside, can be data"""
        pieces, out = self._look()[1], []
        for i, p in enumerate(self.parts):
            d, at = bytes(p.data), 0
            used = sorted((q.start, q.end) for q in pieces if q.part == i)
            runs = [(s, e) for k, s, e in self.state.freed if k == i]
            least = RUN_SPLIT if p.split else RUN
            for s, e in used + [(p.limit, p.limit)]:
                for m in re.finditer(rb'\xff{%d,}|\0{%d,}' % (least, least), d[at:max(at, s)]):
                    x, y = at + m.start(), at + m.end()
                    if p.split or d[x] == 0xFF or y == s: runs.append((x, y))
                at = max(at, e)
            last = None
            for s, e in sorted(runs):
                if last and s <= last[1]: last[1] = max(last[1], e)
                else: last = [s, e]; out.append((i, last))
        return [(i, s, e) for i, (s, e) in out]

    @property
    def free(self):
        """[(address, size)] of the free room"""
        return [(self.parts[i].base + s, e - s) for i, s, e in self._free()]

    @property
    def areas(self):
        """[(address, size, kind, names)] of the whole image: kind module, piece (no RomTag), free, footer, or unknown (in use, of no module known)"""
        out = []
        for i, p in enumerate(self.parts):
            pieces = {(q.start, q.end) for q in self._look()[1] if q.part == i}
            names = {(m.start - p.base, m.size): m.names for m in self.modules}
            l = [(s, e, 'module' if names.get((s, e - s)) else 'piece', names.get((s, e - s), [])) for s, e in pieces]
            l += [(s, e, 'free', []) for k, s, e in self._free() if k == i] + ([(p.limit, len(p.data), 'footer', [])] if p.refit else [])
            at = 0
            for s, e, kind, who in sorted(l) + [(len(p.data), len(p.data), '', [])]:
                if s > at: out.append((p.base + at, s - at, 'unknown', []))
                if kind: out.append((p.base + s, e - s, kind, who))
                at = max(at, e)
        return out

    def bytes(self, address, size):
        """size bytes at an address"""
        i, o = self._where(address, size)
        p = self.parts[i]
        return bytes(p.data[o:o + size]) if o + size <= p.limit else p.fitted()[o:o + size]

    def dump(self, address, size, width=16):
        """the bytes as lines: address, hexadecimal, text"""
        d = self.bytes(address, size)
        out = []
        for a in range(0, len(d), width):
            r = d[a:a + width]
            out.append('%06X  %-*s  %s' % (address + a, width * 9 // 4, ' '.join(r[i:i + 4].hex().upper() for i in range(0, len(r), 4)), ''.join(chr(c) if 32 <= c < 127 or c > 160 else '.' for c in r)))
        return out

    def search(self, what, case=False):
        """the addresses where bytes or a text are found; a text in either case, unless case"""
        w = what.encode('latin-1', 'replace') if isinstance(what, str) else bytes(what)
        if not w: raise Refused('Not accepted: an empty text to search for')
        pat = re.compile(b'(?=' + re.escape(w) + b')', re.S | (0 if case or not isinstance(what, str) else re.I))
        return sorted(p.base + m.start() for p in self.parts for m in pat.finditer(bytes(p.data)))

    # ---- changes
    def _put(self, i, o, new, verb, who):
        p = self.parts[i]
        if o + len(new) > p.limit: raise Refused('%s: %s (over the footer, the last %d bytes, which are refitted at each save)' % (verb, who, FOOTER))
        self._log.append((i, o, bytes(p.data[o:o + len(new)]), bytes(new)))
        p.data[o:o + len(new)] = new
        self._seen = None

    def _set(self, **k):
        self.state = self.state._replace(**k)
        self._seen = None

    def _back(self, log, state):
        for i, o, old, _ in reversed(log): self.parts[i].data[o:o + len(old)] = old
        self._set(**state._asdict())

    def _exec(self): return any(m.on and m.name == EXEC for m in self.modules)

    def _without(self, verb): return Refused('%s: %s (the image would be without %s)' % (verb, self._object, EXEC))

    def _run(self, op):
        """one change: done whole and entered for undo, or refused and nothing of it left"""
        before, had, self._log = self.state, self._exec(), []
        verb = VERBS[op['op']]
        try:
            text, notes = getattr(self, '_do_' + op['op'])(op, verb)
            if had and not self._exec(): raise self._without(verb + (' off' if op['op'] == 'switch' else ''))
        except BaseException:
            self._back(self._log, before)
            raise
        if any(old != new for _, _, old, new in self._log) or self.state != before:
            self.done.append(Step(op, text, self._log, before, self.state, notes))
            self.undone = []
        return notes

    def _of(self, op):
        m = self.module(op['module'])
        self._object = _shown(m.name) if m.name else '$%06X' % m.address
        return m, self._object

    def switch(self, ref, on):
        """a module switched on or off: its match word"""
        return self._run({'op': 'switch', 'module': self._ref(ref), 'on': bool(on)})

    def _do_switch(self, op, verb):
        m, who = self._of(op)
        word = 'on' if op['on'] else 'off'
        verb += ' ' + word
        if m.name is None and m.on is None: raise Refused('%s: %s (no RomTag in it)' % (verb, who))
        i, o = self._where(m.address)
        self._put(i, o, ON if op['on'] else OFF, verb, who)
        return '%s: switched %s' % (who, word), []

    def change(self, ref, field, to):
        """a module's version, type, priority or flags (numbers), its name or its ID string id (texts, in the room the first one had)"""
        return self._run({'op': 'set', 'module': self._ref(ref), 'field': field, 'to': to})

    def _do_set(self, op, verb):
        m, who = self._of(op)
        field, to = op['field'], op['to']
        if m.name is None and m.on is None: raise Refused('%s: %s (no RomTag in it)' % (verb, who))
        i, o = self._where(m.address)
        if field in SETS:
            at, low, high = SETS[field]
            if type(to) is not int or not low <= to <= high: raise Refused('%s: the %s of %s (%s; a number from %d to %d is taken)' % (verb, field, who, _shown(str(to))[:40], low, high))
            self._put(i, o + at, bytes([to & 255]), verb, who)
            return '%s: %s %s' % (who, field, '$%02X' % to if field == 'flags' else to), []
        if field not in ('name', 'id'): raise Refused('%s: %s (no field %s in a RomTag)' % (verb, who, _shown(field)[:40]))
        what = '%s of %s' % ({'name': 'the name', 'id': 'the ID string'}[field], who)
        d = self.parts[i].data
        own, other = (self._string(_long(d, o + x)) for x in ((14, 18) if field == 'name' else (18, 14)))
        if not own: raise Refused('%s: %s (it has none)' % (verb, what))
        try: new = to.encode('latin-1') if type(to) is str else None
        except UnicodeEncodeError: new = None
        if new is None or 0 in new: raise Refused('%s: %s (a text of ISO 8859-1 characters without NUL is taken)' % (verb, what))
        if field == 'name' and not new: raise Refused('%s: %s (an empty text)' % (verb, what))
        new = new.rstrip(b'\r\n') + re.search(rb'[\r\n]*\Z', own[2]).group()                 # the line end the first text has stays
        room = self.state.rooms.get(own[:2], len(own[2]))
        if len(new) > room: raise Refused('%s: %s (%d characters; it has room for %d)' % (verb, what, len(new), room))
        shared = other and other[:2] == own[:2]
        if other and not shared and other[0] == own[0] and own[1] < other[1] + len(other[2]) and other[1] < own[1] + room: raise Refused('%s: %s (its name and its ID string overlap)' % (verb, what))
        self._put(own[0], own[1], new.ljust(room, b'\0'), verb, what)
        self._set(rooms={**self.state.rooms, own[:2]: room})
        return '%s: %s %s' % (who, {'name': 'name', 'id': 'ID string'}[field], _shown(to.strip('\r\n'))), ['the name and the ID string of this module are one text: both are changed'] if shared else []

    def set_header(self, version, revision, address=None):
        """the version in a ROM header; address: which part's, by default the first"""
        heads = self.headers
        return self._run({'op': 'header', 'at': address if address is not None else heads[0][0] if heads else self.parts[0].base, 'to': [version, revision]})

    def _do_header(self, op, verb):
        self._object = who = 'the version in the header'
        to = op['to']
        if len(to) != 2 or any(type(x) is not int or not 0 <= x <= 0xFFFF for x in to): raise Refused('%s: %s (two numbers from 0 to 65535 are taken)' % (verb, who))
        if op['at'] not in [h[0] for h in self.headers]: raise Refused('%s: %s (no ROM header at $%06X)' % (verb, who, op['at'] & 0xFFFFFFFF))
        i, o = self._where(op['at'])
        self._put(i, o + 12, struct.pack('>HH', *to), verb, who)
        return 'Header: version %d.%d' % tuple(to), []

    def edit(self, address, new):
        """bytes at an address replaced by as many others"""
        new = bytes(new)
        if not new: raise Refused('Not changed: $%06X (no bytes are given)' % (address & 0xFFFFFFFF))
        self._where(address, len(new), 'Not changed', '%d bytes' % len(new))
        return self._run({'op': 'bytes', 'at': address, 'old': self.bytes(address, len(new)).hex(), 'new': new.hex()})

    def _do_bytes(self, op, verb):
        at, old, new = op['at'], hexbytes(op['old']), hexbytes(op['new'])
        self._object = who = '%d byte%s at $%06X' % (len(new), 's'[:len(new) > 1], at & 0xFFFFFFFF)
        if len(old) != len(new): raise Refused('%s: %s (the change names %d bytes to be replaced)' % (verb, who, len(old)))
        i, o = self._where(at, len(new), verb, who)
        now = self.bytes(at, len(new))
        if now != old:
            k = next(k for k in range(len(now)) if now[k] != old[k])
            raise Refused('%s: %s (at $%06X the image has $%02X, not $%02X as where the change was made)' % (verb, who, at + k, now[k], old[k]))
        self._put(i, o, new, verb, who)
        self._claim(i, o, o + len(new))
        d, base, pieces = self.parts[i].data, self.parts[i].base, []
        for q in self.state.pieces:                # an address that points out of its module after the change is none any more
            if q.part == i and q.relocs is not None and q.start < o + len(new) and o < q.end:
                inside = lambda r, k: not (q.start + r < o + len(new) and o < q.start + r + 4) or 0 <= k * _long(d, q.start + r) - base - q.start <= q.end - q.start
                q = q._replace(relocs=tuple(r for r in q.relocs if inside(r, 1)), brelocs=tuple(r for r in q.brelocs if inside(r, 4)))
            pieces.append(q)
        if tuple(pieces) != self.state.pieces: self._set(pieces=tuple(pieces))
        return '%s: %s' % (who, op['new'][:32].upper() + '...' * (len(new) > 16)), []

    def _claim(self, i, s, e):
        """room that is in use from now on"""
        out = []
        for k, x, y in self.state.freed:
            if k != i or y <= s or e <= x: out.append((k, x, y)); continue
            out += [(k, a, b) for a, b in ((x, s), (e, y)) if a < b]
        if tuple(out) != self.state.freed: self._set(freed=tuple(out))

    def _piece(self, m, whole, verb, who):
        """the piece of a module that is to go; refused for one with others in its room, unless whole"""
        if not whole and len(m.names) > 1:
            raise Refused('%s: %s (one piece with %s; they go together)' % (verb, who, ', '.join(sorted({_shown(n) for n in m.names} - {who})) or 'another of this name'))
        i, o = self._where(m.start)
        return next(q for q in self._look()[1] if (q.part, q.start) == (i, o))

    def _clear(self, q, verb, who):
        """a piece's room filled with $FF and free"""
        self._put(q.part, q.start, b'\xff' * (q.end - q.start), verb, who)
        self._set(pieces=tuple(x for x in self.state.pieces if x != q), freed=self.state.freed + ((q.part, q.start, q.end),),
                  rooms={k: v for k, v in self.state.rooms.items() if not (k[0] == q.part and q.start <= k[1] < q.end)})

    def _place(self, size, at, verb, who, even=4, prefer=None):
        """(part number, offset) for size bytes: at the address at, else at prefer when it fits, else in the smallest free room that is large enough, the part with exec.library first"""
        free = self._free()
        fits = lambda i, o: any(k == i and s <= o and o + size <= e for k, s, e in free)
        if at is not None:
            if at % even: raise Refused('%s: %s ($%06X is no multiple of %d)' % (verb, who, at & 0xFFFFFFFF, even))
            i, o = self._where(at, 1, verb, who)
            p = self.parts[i]
            if fits(i, o): return i, o
            if o + size > len(p.data): raise Refused('%s: %s (%d bytes at $%06X go beyond the end of the image, $%06X)' % (verb, who, size, at, p.base + len(p.data) - 1))
            if o + size > p.limit: raise Refused('%s: %s (%d bytes at $%06X go over the footer, the last %d bytes)' % (verb, who, size, at, FOOTER))
            over = [m for m in self.modules + self.loose if m.start < at + size and at < m.start + m.size]
            if over: raise Refused('%s: %s (%d bytes at $%06X go over %s)' % (verb, who, size, at, ', '.join(dict.fromkeys(_shown(m.name) if m.name else '$%06X' % m.address for m in over))))
            raise Refused('%s: %s (%d bytes at $%06X go over bytes in use, of no module known)' % (verb, who, size, at))
        if prefer and fits(*prefer): return prefer
        rooms = [(self.parts[i] is not self._main(), i, e - (s + 3 & -4), s + 3 & -4) for i, s, e in free]
        got = min((r for r in rooms if r[2] >= size), default=None)
        if not got: raise Refused('%s: %s (%d bytes; the largest free room has %d)' % (verb, who, size, max([r[2] for r in rooms] + [0])))
        return got[1], got[3]

    def _enter(self, i, o, new, verb, who):
        """a file put at its place"""
        data = _relocated(new.data, new.relocs or (), (), self.parts[i].base + o)
        self._put(i, o, data, verb, who)
        self._claim(i, o, o + len(data))
        self._set(pieces=self.state.pieces + (Piece(i, o, o + len(data), new.relocs, ()),))

    def remove(self, ref, whole=False):
        """a module taken out, its room free; whole: with the others that lie in the same room (Module.names)"""
        return self._run({'op': 'remove', 'module': self._ref(ref), 'whole': whole})

    def _do_remove(self, op, verb):
        m, who = self._of(op)
        if m.name == EXEC and m.on and sum(x.on and x.name == EXEC for x in self.modules) == 1: raise self._without(verb)
        if m.header: raise Refused('%s: %s (the header of the image lies in its room)' % (verb, who))
        q = self._piece(m, op['whole'], verb, who)
        self._clear(q, verb, who)
        return '%s: removed' % who, [] if m.sure else ['%s: removed from its RomTag to its rt_EndSkip; what of it lies outside stays' % who]

    def move(self, ref, address=None, whole=False):
        """a module moved to an address, or to the smallest free room that is large enough"""
        return self._run({'op': 'move', 'module': self._ref(ref), 'whole': whole, 'at': address})

    def _do_move(self, op, verb):
        m, who = self._of(op)
        if m.header: raise Refused('%s: %s (the header of the image lies in its room)' % (verb, who))
        q = self._piece(m, op['whole'], verb, who)
        if q.relocs is None: raise Refused('%s: %s (the places of its addresses are not known in this image)' % (verb, who))
        p, at = self.parts[q.part], op.get('at')
        if at == p.base + q.start: return '%s: not moved' % who, []
        data, rooms = bytes(p.data[q.start:q.end]), {k: v for k, v in self.state.rooms.items() if k[0] == q.part and q.start <= k[1] < q.end}
        if at is None: i, o = self._place(len(data), None, verb, who)          # another place than its own
        self._clear(q, verb, who)
        if at is not None: i, o = self._place(len(data), at, verb, who)
        by = self.parts[i].base + o - p.base - q.start
        self._put(i, o, _relocated(data, q.relocs, q.brelocs, by), verb, who)
        self._claim(i, o, o + len(data))
        self._set(pieces=self.state.pieces + (Piece(i, o, o + len(data), q.relocs, q.brelocs),), rooms={**self.state.rooms, **{(i, k[1] - q.start + o): v for k, v in rooms.items()}})
        start = self.parts[i].base + o
        if next((x.names for x in self.modules if x.start == start), []) != m.names: raise Refused('%s: %s (its RomTag is not among the addresses known in it)' % (verb, who))
        return '%s: moved to $%06X' % (who, start), []

    def _new(self, op, verb):
        """(New, name) of the file a change brings"""
        who = _shown(op['file']) or 'a file without a name'
        try: data = base64.b64decode(op['data'], validate=True)
        except ValueError: raise Refused('%s: %s (its contents in the list of changes are damaged)' % (verb, who))
        raw, at = op.get('raw'), op.get('at')
        if not data: raise Refused('%s: %s (an empty file)' % (verb, who))
        if raw is False or raw is None and data.startswith(HUNK_HEADER):
            if not data.startswith(HUNK_HEADER): raise Refused('%s: %s (no load file)' % (verb, who))
            new = _load_file(data, who)
            if _tag(_relocated(new.data, new.relocs, (), KB512), KB512) is None: raise Refused('%s: %s (a load file with no RomTag)' % (verb, who))
            return new, who
        if len(data) > KB512: raise Refused('%s: %s (%d bytes; an image has room for %d at most)' % (verb, who, len(data), KB512))
        linked, a = None, data.find(ON)
        while a >= 0 and linked is None:           # the address a RomTag in it is linked for
            if a + TAG <= len(data):
                b = _long(data, a + 2) - a
                if b >= 0 and not (b + a) & 1 and a + TAG <= _long(data, a + 6) - b <= len(data): linked = b
            a = data.find(ON, a + 1)
        if linked is None and at is None: raise Refused('%s: %s (neither a load file nor a raw piece with a RomTag; without one, the address it is linked for has to be given)' % (verb, who))
        if linked is not None and at not in (None, linked): raise Refused('%s: %s (a raw piece linked for $%06X, not for $%06X)' % (verb, who, linked, at & 0xFFFFFFFF))
        return New(data, None, linked if at is None else at, 0), who

    def _notes(self, new, i, o):
        """what to know of a file that was put in"""
        start = self.parts[i].base + o
        mine = next((m.names for m in self.modules if m.start == start), [])
        out = ['%s: another module of this name is in the image' % _shown(n) for n in dict.fromkeys(mine) if sum(m.name == n for m in self.modules) > 1]
        if new.bss: out.append('%d bytes of it are for data that starts as zeros (BSS); in the ROM they cannot be written' % new.bss)
        return out

    def add(self, data, name, address=None, raw=None):
        """a module put in from a file's bytes: a load file with a RomTag, relocated to address or to the free room it fits; or a raw piece at the address it is linked for,
        which its RomTag says or address. raw: which of the two, by default what the file is"""
        return self._run({'op': 'add', 'file': name, 'data': base64.b64encode(data).decode(), 'at': address, 'raw': raw})

    def _do_add(self, op, verb):
        self._object = _shown(op['file'])
        new, who = self._new(op, verb)
        i, o = self._place(len(new.data), op.get('at') if new.address is None else new.address, verb, who, 4 if new.address is None else 2)
        self._enter(i, o, new, verb, who)
        return '%s: added at $%06X, %d bytes' % (who, self.parts[i].base + o, len(new.data)), self._notes(new, i, o)

    def replace(self, ref, data, name, address=None, raw=None, whole=False):
        """a module taken out and a file put in, at the same place when it fits there and no address is given"""
        return self._run({'op': 'replace', 'module': self._ref(ref), 'whole': whole, 'file': name, 'data': base64.b64encode(data).decode(), 'at': address, 'raw': raw})

    def _do_replace(self, op, verb):
        m, who = self._of(op)
        if m.name == EXEC and not m.header: raise Refused('%s: %s (its limits are not known in this image, and the header starts it)' % (verb, who))
        q = self._piece(m, op['whole'], verb, who)
        new, file = self._new(op, verb)
        at, start = op.get('at') if new.address is None else new.address, self.parts[q.part].base + q.start
        if m.header:
            if not K.is_head(new.data): raise Refused('%s: %s (the header of the image lies in its room, and %s begins with none)' % (verb, who, file))
            if at not in (None, start): raise Refused('%s: %s (the header of the image lies in its room; it stays at $%06X)' % (verb, who, start))
            at = start
        self._clear(q, verb, who)
        i, o = self._place(len(new.data), at, verb, file, 4 if new.address is None else 2, (q.part, q.start + 3 & -4))
        self._enter(i, o, new, verb, file)
        notes = self._notes(new, i, o)
        if m.name and m.name not in [x.name for x in self.modules]: notes.append('%s: no module of this name is in the image any more' % who)
        if not m.sure: notes.append('%s: removed from its RomTag to its rt_EndSkip; what of it lies outside stays' % who)
        return '%s: replaced by %s at $%06X, %d bytes' % (who, file, self.parts[i].base + o, len(new.data)), notes

    def extract(self, ref, raw=None):
        """Extracted: a module as a load file where its addresses are known, else (or with raw) as raw bytes for its address"""
        m = self.module(ref)
        who, d = _shown(m.name) if m.name else '$%06X' % m.address, self.bytes(m.start, m.size)
        q = self._piece(m, True, 'Not extracted', who)
        why = 'the places of its addresses are not known in this image' if q.relocs is None else 'it has BCPL addresses, which a load file cannot carry' if q.brelocs else 'it has no RomTag' if m.on is None else None
        if raw is False and why: raise Refused('Not extracted: %s as a load file (%s; as raw bytes it can be)' % (who, why))
        load = not raw and not why
        name = re.sub(r'[^\x21-\x7e]|[:/\\*?"<>|]', '_', m.name or 'piece')
        return Extracted(_hunks(_relocated(d, q.relocs, (), -m.start), q.relocs), m.start, True, name, m.names) if load else Extracted(d, m.start, False, '%s_%06X.bin' % (name, m.start), m.names)

    # ---- undo, redo, the list of changes
    def undo(self):
        """the last change taken back; its text, None when there is none"""
        if not self.done: return None
        s = self.done.pop()
        self._back(s.log, s.before)
        self.undone.append(s)
        return s.text

    def redo(self):
        """the change taken back last done again; its text, None when there is none"""
        if not self.undone: return None
        s = self.undone.pop()
        for i, o, _, new in s.log: self.parts[i].data[o:o + len(new)] = new
        self._set(**s.after._asdict())
        self.done.append(s)
        return s.text

    @property
    def changes(self):
        """the texts of the changes, the first one first"""
        return [s.text for s in self.done]

    @property
    def unsaved(self):
        """whether the changes are others than at the last saved()"""
        return (self.done[-1] if self.done else None) is not self._mark

    def saved(self): self._mark = self.done[-1] if self.done else None

    def change_list(self):
        """the changes as the bytes of a file, which apply() takes for this image or another"""
        return (json.dumps({'kind': LIST, 'version': LIST_VERSION, 'changes': [s.op for s in self.done]}, indent=1) + '\n').encode()

    def apply(self, data, name='the list of changes'):
        """the changes of a file from change_list() made in this image, all of them or none; their notes"""
        ops, count, back, notes = _changes(data, name), len(self.done), self.undone, []
        for n, op in enumerate(ops):
            try: notes += self._run(op)
            except Refused as e:
                while len(self.done) > count: self.undo()
                self.undone = back
                raise Refused('Not applied: %s (change %d of %d: %s)' % (name, n + 1, len(ops), e))
        return notes

    def together(self, calls):
        """several changes (calls of the methods above), all of them or none; their notes"""
        count, back, notes = len(self.done), self.undone, []
        try:
            for call in calls: notes += call()
        except Refused:
            while len(self.done) > count: self.undo()
            self.undone = back
            raise
        return notes

    # ---- another image
    def difference(self, other):
        """[(address, bytes here, bytes there)] where two images differ, runs up to 3 equal bytes apart as one; a part only one of them has is given whole, with b'' for the other"""
        out, theirs = [], {p.base: p for p in other.parts}
        for p in self.parts:
            q = theirs.pop(p.base, None)
            a, b = p.fitted(), q.fitted() if q else b''
            n = min(len(a), len(b))
            x = (int.from_bytes(a[:n], 'big') ^ int.from_bytes(b[:n], 'big')).to_bytes(n, 'big')
            out += [(p.base + m.start(), a[m.start():m.end()], b[m.start():m.end()]) for m in re.finditer(rb'[^\0]+(?:\0{1,3}[^\0]+)*', x)]
            if len(a) != len(b): out.append((p.base + n, a[n:], b[n:]))
        return sorted(out + [(q.base, b'', q.fitted()) for q in theirs.values()])

    def compare(self, other):
        """[(name, Module here or None, Module there or None, [what differs])] of the modules that differ: the fields, 'address', 'size', 'contents'"""
        def keyed(k):
            seen, out = collections.Counter(), {}
            for m in k.modules:
                n = m.name or '$%06X' % m.address
                out[n, seen[n]] = m; seen[n] += 1
            return out

        def body(k, m):
            q = k._piece(m, True, '', '')
            d = k.bytes(m.start, m.size)
            return d if q.relocs is None else _relocated(d, q.relocs, q.brelocs, -m.start)
        mine, theirs, out = keyed(self), keyed(other), []
        for key in [*mine, *(x for x in theirs if x not in mine)]:
            a, b = mine.get(key), theirs.get(key)
            if not a or not b: out.append((key[0], a, b, [])); continue
            what = [f for f in ('id', 'version', 'type', 'priority', 'flags', 'on', 'address', 'size') if getattr(a, f) != getattr(b, f)]
            if a.size == b.size and body(self, a) != body(other, b): what.append('contents')
            if what: out.append((key[0], a, b, what))
        return out

    # ---- the result
    def warnings(self):
        """what keeps the port from starting from this image as it is now; it can be saved all the same, for an Amiga"""
        p = self._main()
        d = p.fitted()
        if p.base != 0x1000000 - len(d): why = 'it is linked for $%06X' % p.base
        elif not K.is_head(d): why = 'it begins with no ROM header'
        elif not K.checksum(d): why = 'its checksum is wrong'
        elif d[0x18:0x20] == b'AROS ROM': why = 'it is the AROS ROM, which the tools take from their own files only'
        else: why = K.lacks(d * (KB512 // len(d)))
        return ['The port does not start from this image: %s' % why] if why else []

    def main(self):
        """the part exec.library is in, without the extended half: 256 or 512 KB, plain, its checksum refitted"""
        return self._main().fitted()

    def _main(self): return next((self.parts[self._where(m.address)[0]] for m in self.modules if m.name == EXEC), self.parts[0])

    def image(self):
        """the image plain, its parts by their order in the file, each once, checksums refitted"""
        return b''.join(p.fitted() for p in sorted(self.parts, key=lambda p: p.places[0]))

    def file(self):
        """the image in the form of the file it came from: encrypted, its bytes swapped, in its place in a larger file, twice; the same bytes when nothing is changed"""
        d = bytearray(self._raw)
        for p in self.parts:
            f = K.swapped(p.fitted()) if self.swapped else p.fitted()
            for a in p.places: d[a:a + len(f)] = f
        return K.CRYPTED + K.decrypted(K.CRYPTED + bytes(d), self.key) if self.crypted else bytes(d)

    def notes_of(self, path):
        """what to know of the image written to path: warnings(), and that an encrypted one is read with its rom.key"""
        there = not self.crypted or any(n.lower() == 'rom.key' for n in os.listdir(os.path.dirname(os.path.abspath(path))))
        return self.warnings() + ([] if there else ['The image is encrypted as its file was: it is read with its rom.key in the same drawer'])

    def save(self, path, replace=False):
        """the image written in the form of its file; notes_of()"""
        write(path, self.file(), [self.path], replace)
        self.saved()
        return self.notes_of(path)


def _changes(data, name):
    """the changes in a file from change_list(), each one checked for its fields"""
    no = lambda why: Refused('Not accepted: %s (%s)' % (name, why))
    try: d = json.loads(data.decode('utf-8'))
    except (ValueError, RecursionError): raise no('no list of Kickstart changes, or a damaged one')
    if not isinstance(d, dict) or d.get('kind') != LIST or not isinstance(d.get('changes'), list): raise no('no list of Kickstart changes, or a damaged one')
    if d.get('version') != LIST_VERSION: raise no('a list of version %s; version %d is read' % (_shown(str(d.get('version')))[:20], LIST_VERSION))
    for n, op in enumerate(d['changes']):
        fields = FIELDS.get(op.get('op')) if isinstance(op, dict) and isinstance(op.get('op'), str) else None
        bad = fields is None or set(op) - {'op'} - {f.rstrip('?') for f in fields}
        for f, kind in (fields or {}).items():
            v = op.get(f.rstrip('?'))
            if v is None and f.endswith('?'): continue
            if not isinstance(v, kind) or isinstance(v, bool) and kind is not bool: bad = True
        if not bad and 'module' in op:
            m = op['module']
            bad = set(m) not in ({'name'}, {'name', 'nth'}, {'at'}) or any(type(v) is not (str if k == 'name' else int) for k, v in m.items())
        if bad: raise no('change %d is damaged' % (n + 1))
    return d['changes']


# ---- files
def write(path, data, sources=(), replace=False):
    """a file written whole or not at all; refused when it is one of sources, and when a file is there without replace"""
    not_an_input(path, sources)
    if os.path.isdir(path): raise Refused('Not written: %s (a drawer has this name)' % path)
    if os.path.lexists(path) and not replace: raise Refused('Not written: %s (a file of this name is there)' % path)
    path, temp = os.path.realpath(path), None
    try:
        f, temp = tempfile.mkstemp(prefix='.romedit', dir=os.path.dirname(path))
        with os.fdopen(f, 'wb') as f: f.write(data)
        mask = os.umask(0); os.umask(mask)
        os.chmod(temp, 0o666 & ~mask)              # mkstemp gives the file to its owner alone
        os.replace(temp, path)
    except OSError as e:
        if temp and os.path.exists(temp): os.unlink(temp)
        raise Refused('Not written: %s (%s)' % (path, e.strerror))


# ---- export
MAGIC = b'AOSB'                                    # stage2.S: the head of the payload, its longs +20 and +24 where the Kickstart is


def _partitions(f, size):
    """[(type, start, bytes)] of the partitions in a disk image: an Apple partition map in blocks of 512 or, on an install CD, 2048 bytes (mkimage.py, mkcd.py), or a Rigid Disk Block"""
    out = []
    for b in (512, 2048):
        for n in range(1, 64):
            f.seek(n * b)
            e = f.read(80)
            if e[:2] != b'PM' or len(e) < 80: break
            first, count = struct.unpack_from('>II', e, 8)
            p = e[48:80].split(b'\0')[0], first * b, min(count * b, size - first * b)
            if p[2] > 0 and p not in out: out.append(p)
    f.seek(0)
    return out or _rigid(f.read(16 * 512), f.name, size)


def _rigid(head, path, size):
    """the partitions of a disk with a Rigid Disk Block, which lies in one of its first 16 blocks (devices/hardblocks.h RDB_LOCATION_LIMIT)"""
    if not any(head[n:n + 4] == b'RDSK' for n in range(0, len(head), 512)): return []
    from amitools.fs.blkdev.RawBlockDevice import RawBlockDevice
    from amitools.fs.rdb.RDisk import RDisk
    dev, out = RawBlockDevice(path, read_only=True), []
    dev.open()
    try:
        disk = RDisk(dev)
        disk.open()
        for p in disk.parts:
            e = p.part_blk.dos_env
            track = e.surfaces * e.blk_per_trk * 512
            first, count = e.low_cyl * track, (e.high_cyl - e.low_cyl + 1) * track
            if 0 < first < size and count > 0: out.append((b'RDB', first, min(count, size - first)))
    except Exception: pass                         # a damaged one: amitools raises errors of many kinds; the partitions read before it stand
    finally: dev.close()
    return out


def _started(f, path, parts):
    """the Kickstart that a disk image or install CD of the tools starts from, [Source] or []"""
    for kind, at, room in parts:
        if kind != b'AOS31_Payload': continue
        f.seek(at)
        h = f.read(32)
        if h[4:8] != MAGIC or len(h) < 32: continue
        off, n = struct.unpack_from('>II', h, 20)
        if n not in K.SIZES or off + n > room: continue
        f.seek(at + off)
        d = f.read(n)
        got = _parts(d) if len(d) == n else None
        if not got: raise Refused('Not accepted: %s (the Kickstart it starts from is damaged)' % path)
        return [Source(path, os.path.basename(path), 'the Kickstart it starts from, ' + got[2], d, None, True)]
    return []


def _on_volume(path, at=None):
    """[Source] of Devs/Kickstarts on a volume: the image at path, or its partition at (start, bytes)"""
    with amivol.Volume(path, read_only=True, at=at) as vol:
        names, on = vol.names(K.DRAWER), ' on ' + str(vol.vol.get_volume_name()) if at else ''
        files = [(n, vol.read(K.DRAWER + '/' + n)) for n in sorted(names) if vol.exists(K.DRAWER + '/' + n)]
    key = next((d for n, d in files if n.lower() == 'rom.key'), None)
    out = []
    for n, d in files:
        if not d: continue
        try: got = K.found(_plain(d, n, key))
        except Refused: got = None
        if got: out.append(Source(path, n, 'a file of %s%s, %s' % (K.DRAWER, on, got[1]), d, key if d.startswith(K.CRYPTED) else None, False))
    return out


def sources(path):
    """[Source] of what can be exported from path: a ROM file; the Kickstart a disk image or install CD made by the tools starts from; the files of Devs/Kickstarts on a volume image
    and on the volumes (OFS or FFS) in a disk image. A compressed file (.gz, .zip, .xz) is unpacked into a temporary folder for the call: a Source holds the bytes"""
    if not formats.packed(path): return _sources(path)
    try:
        key = _key_beside(path)
        with tempfile.TemporaryDirectory(prefix='romedit') as t:
            p = _unpacked(path, t)
            try: return [s._replace(path=path) for s in _sources(p, key)]
            except Refused as e: raise Refused(str(e).replace(p, path))
    except OSError as e: raise Refused('Not read: %s (%s)' % (path, formats.reason(e)))


def _unpacked(path, folder):
    """the path of the file in the compressed file at path, unpacked into folder under its own name: in a .zip the one it has there, else the compressed file's without the ending"""
    with formats.unpacked(path) as f:
        inner, need = os.path.splitext(path)[0], 0
        if formats.packed(path) == '.zip':         # the only one of the three that states the size of a file of any length
            inner = f.name
            with zipfile.ZipFile(path) as z: need = z.getinfo(inner).file_size
        p = os.path.join(folder, re.sub(r'[\x00-\x1f\\:*?"<>|]', '_', os.path.basename(inner)))         # what a file name on Windows cannot hold
        hosttool.room(p, need)
        try:
            with open(p, 'wb') as to: shutil.copyfileobj(f, to, formats.CHUNK)
        except formats.UNREADABLE as e: raise Refused('Not read: %s (%s)' % (path, formats.reason(e)))
    return p


def _sources(path, key=None):
    """sources() of a file that is not compressed; key: the path of the rom.key of an encrypted one, by default the one in its drawer"""
    try:
        size = os.path.getsize(path)
        with open(path, 'rb') as f:
            head = f.read(4)
            parts = _partitions(f, size) if head[:3] != b'DOS' else []
            out = _started(f, path, parts)
            for kind, at, room in parts:
                f.seek(at)
                if f.read(3) != b'DOS': continue
                try: out += _on_volume(path, (at, room))
                except Exception: pass             # a damaged volume keeps nothing back of what the others hold
    except OSError as e: raise Refused('Not read: %s (%s)' % (path, e.strerror))
    if out: return out
    if parts: raise Refused('Not found: a Kickstart in %s (a disk image with no Kickstart to start from, and none in %s)' % (path, K.DRAWER))
    if head[:3] == b'DOS':
        try: out = _on_volume(path)
        except Exception: raise Refused('Not read: %s (a damaged volume, or none of OFS or FFS)' % path)          # amitools raises errors of many kinds
        if not out: raise Refused('Not found: a Kickstart in %s on %s' % (K.DRAWER, path))
        return out
    if size > OPEN_MAX: raise Refused('Not found: a Kickstart in %s (%d bytes, without a payload partition of the tools)' % (path, size))
    d, key = _file(path, key)
    got = _image(_plain(d, path, key))
    if not got: raise Refused('Not accepted: %s (no Kickstart image in it, %d bytes)' % (path, size))
    return [Source(path, os.path.basename(path), 'a ROM file, ' + got[1], d, key, False)]


def started(source):
    """what an image starts from with this Kickstart: the one in an image as it is there, else the 512 KB of kickstarts.base, which refuses one the port cannot start from"""
    if source.started: return source.data
    with tempfile.TemporaryDirectory(prefix='romedit') as t:                    # base reads a file, with the rom.key beside it
        p = os.path.join(t, 'rom')
        with open(p, 'wb') as f: f.write(source.data)
        if source.key:
            with open(os.path.join(t, 'rom.key'), 'wb') as f: f.write(source.key)
        try: return K.base(p)[0]
        except Refused as e: raise Refused(str(e).replace(os.path.join(t, 'rom.key'), 'rom.key').replace(p, source.name))


def export(source, adapted=False, size=None, swap=False, pair=False):
    """[(ending, bytes)] of a Kickstart. adapted: as an image starts from it (kickstarts.base), else as it is in the file, decrypted, its bytes in order. size: None as it is,
    or 256, 512 or 1024 (KB); up to 512 of a 1 MB image without its extended half. swap: the bytes of each word swapped. pair: two halves for a pair of chips, '_hi' the first word of each long, '_lo' the second; else one with the ending ''"""
    k = opened_source(source)
    return shaped(started(source) if adapted else k.main() if size in (256, 512) else k.image(), source.name, size, swap, pair)


def shaped(d, name, size=None, swap=False, pair=False):
    """[(ending, bytes)] of an image's bytes in the form asked for; see export"""
    if size is not None:
        n = size << 10 if type(size) is int else 0
        if n not in K.SIZES: raise Refused('Not accepted: a size of %s KB (256, 512 or 1024 is taken)' % size)
        while len(d) > n:
            if d[:len(d) // 2] != d[len(d) // 2:]: raise Refused('Not exported: %s in %d KB (its two halves of %d KB are not the same)' % (name, size, len(d) >> 11))
            d = d[:len(d) // 2]
        d *= n // len(d)
    if pair:
        out = [bytearray(len(d) // 2), bytearray(len(d) // 2)]
        for k in range(4): out[k // 2][k % 2::2] = d[k::4]
        out = [('_hi', bytes(out[0])), ('_lo', bytes(out[1]))]
    else: out = [('', d)]
    return [(e, K.swapped(x) if swap else x) for e, x in out]


def write_export(path, pieces, source, replace=False):
    """the files of export() written, the endings before the name's last dot; the paths. None is written when one is refused"""
    stem, dot = os.path.splitext(path)
    paths = [stem + e + dot for e, _ in pieces]
    for p in paths:
        not_an_input(p, [source.path])
        if os.path.lexists(p) and (not replace or os.path.isdir(p)): raise Refused('Not written: %s (a file of this name is there)' % p)
    for p, (_, d) in zip(paths, pieces): write(p, d, [source.path], replace)
    return paths
