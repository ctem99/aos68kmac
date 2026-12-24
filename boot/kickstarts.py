"""kickstarts.py: the Kickstart files a user supplies: the one an image starts from (base) and the further ones for the drawer
Devs/Kickstarts of its systems (collect, install), which WHDLoad reads and the Mac can start from (docs/bootmenu.md "Kickstart files"):
every Kickstart is copied. WHDLoad's name for one is known by its sha256, never by the file's name.

DEVS:Kickstarts as WHDLoad 20.1's guide has it (Docs/en/need.html "Kickstart Emulation"): kick33180.A500 (1.2), kick34005.A500 (1.3),
kick40063.A600, kick40068.A1200 and kick40068.A4000 (3.1), each with the relocation file of the same name and .RTB (Aminet
util/boot/skick346.lha); an encrypted image of the Amiga Forever CDs with their rom.key beside it. kick37175.A500 and
kick39106.A1200 are the names that archive's .RTB files have.
- An .RTB file begins with the checksum of its Kickstart, the long 24 bytes before the ROM's end (all seven of them measured
  against the ROMs of KNOWN).
- An encrypted image is "AMIROMTYPE1", then the ROM with rom.key repeated over it by exclusive or (measured: the encrypted
  dumps of 1.2, 1.3, 2.04, 3.0 and 3.1 against the plain ones, a key of 2069 bytes)."""
import functools, hashlib, os, re, struct, sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from hosttool import Refused, read

DRAWER = 'Devs/Kickstarts'
RTB_FROM = 'Aminet util/boot/skick346.lha'
CRYPTED = b'AMIROMTYPE1'
SIZES = (0x40000, 0x80000, 0x100000)
FILE_MAX = 0x100000 + 8192                         # the largest file that kickfile/kickfile.c reads
NAME_MAX = 30                                      # a file name on an OFS or FFS volume
# sha256: (version, machines, the name in DEVS:Kickstarts). The dumps marked as verified in the ROM collection
# (TOSEC's [!]); the ones without the mark are the contents of the encrypted Amiga Forever files, which the guide gives the same names
KNOWN = {
    '87cddb1f499e32758de20145e73031a84bab299e3f6e5c8487e76d02b2ee9d16': ('33.180', 'A500/A1000/A2000', 'kick33180.A500'),
    'ee05862d8102a08436ac4056da7d549db31625c7d47b24dfb7b3c9a5c113ca53': ('34.005', 'A500/A1000/A2000/CDTV', 'kick34005.A500'),
    '77e887932c8dc94782bbaebe3bc4e7e9f4dac318195db9709a695723a894072d': ('33.180', 'Amiga Forever, 512 KB', 'kick33180.A500'),
    'fafb349f6137eaac97aa54cef2251247d1770b8da90b41266682cf6a82fbe3ec': ('34.005', 'Amiga Forever', 'kick34005.A500'),
    '36fd3939d9703670f5ddf122cc64a55f65ec530fbc874192ca241ed3ad9d0ded': ('34.005', 'Amiga Forever, 512 KB', 'kick34005.A500'),
    'd0b70e8a1772614b897f92c33cb299bed3fc8e3de488fc12f67f97fc2486eb79': ('37.175', 'A500+', 'kick37175.A500'),
    '293beea59d7de4caab3e07223d66e844ad5268eb06a04f405b523a0a1543d64c': ('39.106', 'A1200', 'kick39106.A1200'),
    '8c8a0cf04f91b88eaf0c4f1126041987067e2286a8ee590bdbae447a8000c5ee': ('40.063', 'A500/A600/A2000', 'kick40063.A600'),
    '6d43840d4099a74170ea0f0425b6257c3891ebcaa39c4d1840075a9ab22b5707': ('40.068', 'A1200', 'kick40068.A1200'),
    '71236ed62c85394a3ad7d0d8d65405bac7a10083e06ba6b82120dacc7a00fe9a': ('40.068', 'A4000', 'kick40068.A4000'),
    'a591a46f69d02875e4ff6e8efe8c7e90b63e3ca41ca7cf5715bf7b3b9a25e241': ('40.068', 'A4000, Amiga Forever', 'kick40068.A4000'),
}
# the first long of the .RTB file for each name
RTB_SUM = {'kick33180.A500': 0x56F2E2A6, 'kick34005.A500': 0x15267DB3, 'kick37175.A500': 0x000B927C, 'kick39106.A1200': 0x8B56E930,
           'kick40063.A600': 0x9FDEEEF6, 'kick40068.A1200': 0x87BA7A3E, 'kick40068.A4000': 0x45C3145E}


def sha(data):
    return hashlib.sha256(data).hexdigest()


def named(entry):
    return 'Kickstart %s (%s)' % entry[:2]


def is_rom(d):
    """a Kickstart image: 256 KB, 512 KB or 1 MB that begin with $1111, $1114 or $1116 and a JMP (exec's start)"""
    return len(d) in SIZES and d[:2] in (b'\x11\x11', b'\x11\x14', b'\x11\x16') and d[2:4] == b'\x4e\xf9'


def rom_text(d):
    """a ROM image that is not in KNOWN, by its header (version and revision at byte 12)"""
    return 'a ROM image of version %d.%d, %d KB' % (version(d) + (len(d) >> 10,))


# ---- the Kickstart an image starts from
EXEC_MIN = 36                                      # kickfile/kickfile.c
FAST = 'the cartridge has no write tables for it: slower, as all writes to the chips go through the MMU'


def base(path, aros=False):
    """(data, name) of the Kickstart at path as the image takes it: 512 KB, plain. Decided by what is in the file, by the rules
    of the Kickstart file module (kickfile/kickfile.c Shape, Needs), never by its release: an image of 512 KB, or of 256 KB, then twice, alone or in a
    larger file; with its bytes swapped; encrypted with a rom.key in its drawer. One the cartridge has write tables for (tests/kssites.py
    TABLES, by sha256) stays as it is, any other is adapted (adapted), with a note in the name. aros: the AROS ROM is what the image has without a --kickstart"""
    st = os.stat(path) if os.path.isfile(path) else None
    return _base(path, aros, st and (st.st_size, st.st_mtime_ns))


@functools.lru_cache(4)
def _base(path, aros, _):
    if os.path.join(HERE, 'tests') not in sys.path: sys.path.insert(1, os.path.join(HERE, 'tests'))
    import fontgen, kssites
    d = read(path, 'Kickstart')
    no = lambda why: Refused('Not accepted: %s (%s)' % (path, why))
    if d.startswith(CRYPTED):
        key = next((os.path.join(os.path.dirname(path), n) for n in sorted(os.listdir(os.path.dirname(path) or '.')) if n.lower() == 'rom.key'), None)
        if not key: raise no('an encrypted ROM file, AMIROMTYPE1, without a rom.key in its drawer')
        d = decrypted(d, read(key, 'rom.key'))
        if not is_head(d) and not is_head(swapped(d[:16])): raise no('no Kickstart with this rom.key: %s' % key)
    if d[0x18:0x20] == b'AROS ROM':
        raise no('the AROS ROM %d.%d%s' % (version(d) + (': it is taken when --kickstart is left out' if aros else '',)))
    d = shape(d, no)
    why = lacks(d)
    if why: raise no('%s: %s' % (known(d), why))
    name = known(d)
    if sha(d) not in kssites.TABLES: d, name = adapted(d), '%s; %s' % (name, FAST)
    try: fontgen.glyphs(d)
    except (AssertionError, ValueError, IndexError, struct.error, SystemExit): raise no('%s: no font topaz 8 in it' % known(d))
    return d, name


def known(d):
    if d[:len(d) // 2] == d[len(d) // 2:] and sha(d) not in KNOWN: d = d[:len(d) // 2]             # 256 KB, taken twice
    return named(KNOWN[sha(d)]) if sha(d) in KNOWN else rom_text(d)


def is_head(d):
    return d[:2] in (b'\x11\x11', b'\x11\x14', b'\x11\x16') and d[2:4] == b'\x4e\xf9'


def rom_sum(d):
    """exec's checksum over an image: $FFFFFFFF for a whole one"""
    s = sum(struct.unpack('>%dI' % (len(d) // 4), d))
    while s >> 32: s = (s & 0xFFFFFFFF) + (s >> 32)
    return s


def shape(d, no):
    """the first whole Kickstart in d as 512 KB (kickfile.c Shape)"""
    damaged = link = None
    for at in range(0, len(d) - 0x3FFFF, 0x40000):
        for n in (0x80000, 0x40000):
            b = d[at:at + n]
            if len(b) < n: continue
            if is_head(swapped(b[:16])): b = swapped(b)
            if not is_head(b): continue
            start = struct.unpack_from('>I', b, 4)[0]
            if start & -n & 0xFFFFFFFF != 0x1000000 - n: link = link or (b, start)
            elif rom_sum(b) != 0xFFFFFFFF: damaged = damaged or b
            else: return b * (0x80000 // n)
    if damaged: raise no('%s, damaged: its checksum is wrong' % rom_text(damaged))
    if link: raise no('%s, linked for $%08X' % (rom_text(link[0]), link[1]))
    raise no('not a Kickstart image, %d bytes, sha256 %s' % (len(d), sha(d)))


def tags(d):
    """(offset, name) of the RomTags of a 512 KB image"""
    a = d.find(b'\x4a\xfc')
    while 0 <= a < 0x7FFE0:
        at, name = struct.unpack_from('>I', d, a + 2)[0], struct.unpack_from('>I', d, a + 14)[0] - 0xF80000
        if not a & 1 and at == 0xF80000 + a and 0 <= name < 0x80000: yield a, d[name:d.index(b'\0', name) if 0 in d[name:] else None]
        a = d.find(b'\x4a\xfc', a + 1)


def lacks(d):
    """what the port needs and the image has not (kickfile.c Needs), None: nothing"""
    hook = re.search(rb'\x43\xf9\x00\xf0\x00\x00(?:..){0,8}?\x0c\x51\x11\x11(?:..){0,2}?\x4e\xe9\x00\x02', d[:0x440], re.S)
    if not hook or hook.start() & 1: return 'its cold start starts no extension at $F00000, where the cartridge is'
    ver = next((d[a + 11] for a, n in tags(d) if n == b'exec.library'), 0)
    return 'its exec.library is version %d, and the cartridge calls functions of version %d' % (ver, EXEC_MIN) if ver < EXEC_MIN else None


def adapted(d):
    """the image d without what an Amiga board or a CPU's own MMU setup asks for and the Mac cannot give, by the instructions (kickfile.c Adapt,
    which does the same to a file of Devs/Kickstarts); the checksum refitted"""
    w = list(struct.unpack('>262144H', d))
    i = 0
    while i < 0x40000 - 0x100:
        c = w[i + 1] & 0xFFF
        if w[i] == 0x4E7B and (3 <= c <= 7 or c in (0x806, 0x807)): w[i] = w[i + 1] = 0x4E71
        elif i < 0x800 and w[i] == 0x21FC and w[i + 1] & 0xFFF8 == 0x00F8 and w[i + 3] == 8: w[i] = 0x6006
        elif w[i:i + 3] == [0x207C, 0x0800, 0]:
            j = next((j for j in range(i + 3, i + 0x60) if w[j:j + 4] == [0x13FC, 0x80, 0xDE, 0]), None)
            if j: w[i], w[i + 1], i = 0x6000, 2 * (j + 4 - i) - 2, j + 3
        elif w[i:i + 5] == [0x41F9, 0xFF00, 0, 0x4EAE, 0xFFBE]: w[i + 1] = 0x00E8
        i += 1
    for a, n in list(tags(d)):
        n = n.rstrip(b'\r\n ').lower()
        if any(n.endswith(e) and n != e for e in (b'bonus', b'scsi.device')) and not (n[:1] == b'a' and n[1:2] == b'4' and len(n) == 11): w[a // 2] = 0
    out = bytearray(struct.pack('>262144H', *w))
    out[0x7FFE8:0x7FFEC] = bytes(4)
    struct.pack_into('>I', out, 0x7FFE8, ~rom_sum(out) & 0xFFFFFFFF)
    return bytes(out)


def decrypted(d, key):
    body = d[len(CRYPTED):]
    n = len(body)
    return (int.from_bytes(body, 'big') ^ int.from_bytes((key * (n // max(len(key), 1) + 1))[:n], 'big')).to_bytes(n, 'big')


def version(d):
    """(version, revision) in the header of a ROM image, bytes 12 to 15"""
    return struct.unpack_from('>HH', d, 12)


def swapped(d):
    d = d[:len(d) & ~1]
    out = bytearray(len(d))
    out[0::2], out[1::2] = d[1::2], d[0::2]
    return bytes(out)


def found(d):
    """(image, what) of the first Kickstart in a file as kickfile/kickfile.c Shape looks for one, whole at a multiple of 256 KB, in either byte order; None without one"""
    if not SIZES[0] <= len(d) <= FILE_MAX: return None
    head, first = lambda b: b[:2] in (b'\x11\x11', b'\x11\x14', b'\x11\x16') and b[2:4] == b'\x4e\xf9', None
    for at in range(0, len(d) - SIZES[0] + 1, SIZES[0]):
        for b, order in ((d[at:at + SIZES[1]], ''), (swapped(d[at:at + SIZES[1]]), ', the bytes of each word swapped')):
            for n in (SIZES[1], SIZES[0]):
                if len(b) < n or not head(b): continue
                got = b[:n], ('without a version number' if version(b) == (0xFFFF, 0xFFFF) else 'version %d.%d' % version(b)) + ', %d KB' % (n >> 10) + order
                if checksum(got[0]): return got
                first = first or (got[0], got[1] + ', its checksum wrong')
    return first


def checksum(d):
    """exec's: the longs added, each carry added again, give $FFFFFFFF"""
    return sum(struct.unpack('>%dI' % (len(d) // 4), d)) % 0xFFFFFFFF == 0


# ---- the files for Devs/Kickstarts
class Item:
    """one of the files given: path (as given, or inside the drawer or archive given), what it is, and its name in Devs/Kickstarts with its
    data (name None: not copied, text says why)"""

    def __init__(self, path, text, name=None, data=b''):
        self.path, self.text, self.name, self.data = path, text, name, data


def amiga_name(path):
    """a host file's name as an Amiga file name"""
    n = re.sub(r'[^\x20-\x7e\xa1-\xff]|[:/]', '_', re.split(r'[/\\]', path)[-1])
    return n if len(n) <= NAME_MAX else re.sub(r'\.(rom|bin)$', '', n, flags=re.I)[:NAME_MAX].rstrip()


def sources(path):
    """[(path, data)] of what path names: a file, or the files of a drawer or of an LhA archive; and whether it is one of the two"""
    if os.path.isdir(path):
        out = []
        for top, dirs, files in os.walk(path):
            dirs.sort()
            for f in sorted(files):
                p = os.path.join(top, f)
                if os.path.getsize(p) <= FILE_MAX: out.append((p, read(p, 'Kickstart file')))
        return out, True
    d = read(path, 'Kickstart file')
    if len(d) > 22 and d[2:4] == b'-l' and d[6:7] == b'-':
        import lzh
        try: return sorted(('%s: %s' % (path, n), x) for n, x in lzh.files(d, os.path.basename(path)).items()), True
        except lzh.LzhError as e: raise Refused(str(e))
    return [(path, d)], False


def collect(paths):
    """[Item] of the files at paths: Kickstart images, .RTB files, rom.key; of a drawer or an LhA archive what it holds of them, its other
    files passed over. A Kickstart that is not in KNOWN is copied under its .RTB file's name or its own, with a number when two would
    have the same one"""
    roms, rtbs, key, crypted, items = [], [], None, [], []
    for path in paths:
        got, many = sources(path)
        n = 0
        for p, d in got:
            low = p.lower()
            if re.split(r'[/\\ ]', low)[-1] == 'rom.key': key = key or (p, d)
            elif low.endswith('.rtb') and len(d) > 8: rtbs.append((p, d, path if many else None))
            elif d.startswith(CRYPTED): crypted.append((p, d))
            elif sha(d) in KNOWN: roms.append((p, d, d, ''))
            elif found(d): roms.append((p, d) + found(d))
            elif many: continue
            else: raise Refused('Not accepted: %s (no Kickstart image, .RTB file, rom.key, drawer or LhA archive of them; %d bytes)' % (p, len(d)))
            n += 1
        if not n: raise Refused('Not accepted: %s (no Kickstart image, .RTB file or rom.key in it)' % path)
    for p, d in crypted:
        if not key: items.append(Item(p, 'an encrypted ROM file, AMIROMTYPE1, without its rom.key among the files given; not copied')); continue
        plain = decrypted(d, key[1])
        if not is_rom(plain): raise Refused('Not accepted: %s (no Kickstart with this rom.key: %s)' % (p, key[0]))
        roms.append((p, d, plain, '' if sha(plain) in KNOWN else found(plain)[1]))
    if key: items.append(Item(key[0], 'the key of the encrypted Kickstarts', 'rom.key', key[1]))
    names, plains, used, taken = {}, {}, set(), []
    for p, d, plain, what in roms:
        entry = KNOWN.get(sha(plain)) if not what else None
        total = RTB_SUM[entry[2]] if entry else struct.unpack_from('>I', plain, len(plain) - 24)[0]
        rtb = next((i for i, r in enumerate(rtbs) if struct.unpack_from('>I', r[1])[0] == total), None)
        name = entry[2] if entry else amiga_name(rtbs[rtb][0][:-4] if rtb is not None else p)
        text = named(entry) if entry else 'Kickstart ' + what
        if sha(d) in names.values(): continue
        k, own = 1, name
        while not entry and name.lower() in names: k += 1; name = '%s_%d' % (own[:NAME_MAX - 3], k)
        if name.lower() in names:
            if plains[name.lower()] != sha(plain): items.append(Item(p, '%s; another file given has its name %s; not copied' % (text, name)))
            continue
        names[name.lower()], plains[name.lower()] = sha(d), sha(plain)
        if entry and rtb is None: text += '; for WHDLoad without its file %s.RTB (%s)' % (name, RTB_FROM)
        items.append(Item(p, text, name, d))
        if rtb is not None:
            used.add(total)
            taken.append(Item(rtbs[rtb][0], 'relocation file of %s' % name, name + '.RTB', rtbs[rtb][1]))
    for path in dict.fromkeys(r[2] for r in rtbs if r[2]):
        if not any(r[2] == path and struct.unpack_from('>I', r[1])[0] in used for r in rtbs):
            items.append(Item(path, 'its .RTB files belong to none of the Kickstarts copied; not copied'))
    for p, d, many in rtbs:
        if not many and struct.unpack_from('>I', d)[0] not in used:
            items.append(Item(p, 'the .RTB file of none of the Kickstarts copied; not copied'))
    return items + taken


def install(vol, items):
    """the items copied into Devs/Kickstarts on an open amivol.Volume (or an object with its methods)"""
    items = [i for i in items if i.name]
    if items and not vol.exists(DRAWER): vol.makedir(DRAWER)
    for i in items:
        dst = '%s/%s' % (DRAWER, i.name)
        vol.delete(dst)
        vol.write(dst, i.data)
        print('  %s: %s' % (dst, i.text), flush=True)


def images(items):
    """the names in Devs/Kickstarts of the Kickstarts among the items"""
    return [i.name for i in items if i.name and i.name != 'rom.key' and not i.name.endswith('.RTB')]


def report(items):
    """the lines of a tool's output about the files that are not copied"""
    for i in items:
        if not i.name: print('Not copied: %s (%s)' % (i.path, i.text), flush=True)
