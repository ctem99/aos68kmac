"""aros.py: AROS for m68k, its ROM and its system, from the AROS project's latest release: the download, the package kept beside the tool, and what an image takes
from it. No file of AROS comes with this project.

The project's release for m68k is its nightly build: https://aros.sourceforge.io/download.html names "Nightly Builds" ("done, as the name implies, every night,
directly from the Git repository") and "Snapshots"; the page of the nightly builds has the m68k one for "m68k Amigas or WinUAE" as amiga-m68k-boot-iso, a zip on SourceForge, and
the snapshots have none (2026-12-28). A build is not there every night. LISTING is the file host's own list of the project's files, the newest first, with the size and MD5 of each; no address
of one build stands here.

The package: a zip with aros-amiga-m68k.iso, LICENSE and ACKNOWLEDGEMENTS. The CD image has the ROM (boot/amiga/aros-rom.bin and aros-ext.bin) and the system.
The drawer (drawer()) lies beside wrapper.py and has the package as it was downloaded and, in READY, what images are made from: the two ROM files, the system as
a volume image, the two texts, and STATE. All of it is replaced in one step, or stays as it was.

ROM: stage 2 changes AROS's code at places that it finds by their words (arosfix.h); places() makes the same search, and a ROM without one of them is refused."""
import hashlib, json, os, re, shutil, struct, sys, tempfile, urllib.error, urllib.request, zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import amivol, blockcopy, hosttool, media
from hosttool import Refused

WORD = 'AROS'                                      # in place of a file: the ROM or the system of the package kept
HOST = 'https://sourceforge.net/projects/aros'
FOLDER = '/nightly2'
LISTING, PAGE = HOST + '/rss?path=', HOST + '/files' + FOLDER + '/'
PACKAGE = re.compile(r'%s/(\d{8})/Binaries/(AROS-\1-amiga-m68k-boot-iso\.zip)' % FOLDER)
NIGHTS = 6                                         # nightly builds looked through for the latest with a package for m68k
WAIT = 60                                          # seconds without an answer
ISO, ROM, EXT = 'aros-amiga-m68k.iso', 'aros-rom.bin', 'aros-ext.bin'
READY, STATE, VOLUME, TEXTS = 'Ready', 'package.json', 'AROS.hdf', ('LICENSE', 'ACKNOWLEDGEMENTS')
FORM = 2                                           # of what is in READY: another number, and it is made again from the package
HALF = 0x80000
# what the system's volume does not get from the CD, drawers and files in the root, and why
LEFT_OUT = (('developer', 'files for programmers, on request only'),
            ('boot', 'starts AROS from another Kickstart; the image starts from its ROM'),
            ('.backdrop', "puts AROS's installer for the drives of an Amiga on the desktop"),
            ('emergency-boot', 'the same as a floppy disk'), ('emergency-boot.info', 'its icon'), ('emergency-boot.adf', 'the same as an image'))
NAME_MAX = 30                                      # characters of a file name on FFS
# AROS gives a program of the startup 8192 bytes of stack. Its desktop, Wanderer, uses more while it draws its icons (build of 2026-12-28: it wrote below its stack, into that of
# the command that had started it, which returned to $000000F1): the first line of the startup makes the stack larger
STARTUP, STACK = 'S/Startup-Sequence', b'Stack 65536\n'


# ---- the places in the ROM (arosfix.h)
def _table(name, text):
    """the entries of the table name in arosfix.h: [(place, times, [numbers])]"""
    body = re.search(r'\b%s(?:\[\w*\])+ = \{(.*?)\};' % name, text, re.S).group(1)
    words, out = {'AF_ALL': 0x8000, 'AF_ANY': 0xFFFF}, []
    for place, times, numbers in re.findall(r'AF_PLACE\("([^"]*)", (\d+)\)([^"]*?)(?=AF_PLACE|$)', body, re.S):
        out.append((place, int(times), [sum(words[w] if w in words else int(w, 0) for w in re.findall(r'\w+', n)) for n in numbers.split(',') if re.search(r'\w', n)]))
    return out


def _places():
    """([(place, times, pattern as a regular expression)], [RomTags], bytes of free room) of arosfix.h"""
    text = re.sub(r'/\*.*?\*/', '', hosttool.read(os.path.join(HERE, 'arosfix.h'), 'the places in the AROS ROM').decode('ascii'), flags=re.S)
    code = lambda words: re.compile(b'(?=' + b''.join(b'..' if w == 0xFFFF else re.escape(struct.pack('>H', w)) for w in words) + b')', re.S)
    found = [(p, n, code(e[1:1 + (e[0] & 0xFF)])) for p, n, e in _table('aros_fix', text)] + [(p, n, code(e)) for p, n, e in _table('aros_icr', text)]
    names = lambda table: re.findall(r'"([^"]+)"', re.search(r'\b%s(?:\[\w*\])+ = ([^;]*);' % table, text).group(1))
    return found, names('aros_off'), names('aros_mount'), int(re.search(r'#define AROS_ROOM (\w+)', text).group(1), 0)


def _tags(half, at):
    """the names of the RomTags in one of the two images, mapped at the address at"""
    out = []
    for m in re.finditer(rb'(?=\x4a\xfc)', half):
        i = m.start()
        if i & 1 or i + 18 > HALF or struct.unpack_from('>I', half, i + 2)[0] != at + i: continue
        name = struct.unpack_from('>I', half, i + 14)[0] - at
        if 0 <= name < HALF - 1: out.append(half[name:half.index(b'\0', name) if b'\0' in half[name:] else HALF].decode('latin-1'))
    return out


def places(rom):
    """[(place, how often it was found, how often it is to be there)] in the 1 MB of the ROM and its extension image, as stage 2 finds them"""
    found, off, mount, room = _places()
    main, ext = rom[:HALF], rom[HALF:]
    out = [(place, sum(1 for m in code.finditer(main) if not m.start() & 1), n) for place, n, code in found]
    first, second = _tags(main, 0xF80000), _tags(ext, 0xE00000)
    out += [('the module %s' % n, (first + second).count(n), 1) for n in off] + [('the module %s' % n, first.count(n), 1) for n in mount]
    end = HALF - 0x18
    at = (len(main[:end].rstrip(b'\xff')) + 15) & ~15
    return out + [('%d free bytes at the end of %s' % (room, ROM), int(end - at >= room), 1)]


def check_rom(rom, of):
    """refuses a ROM that stage 2 cannot start; of: what it is from"""
    if len(rom) != 2 * HALF: raise Refused('Not accepted: %s (%s and %s have %d bytes together, not 1 MB)' % (of, ROM, EXT, len(rom)))
    if rom[0x18:0x20] != b'AROS ROM': raise Refused('Not accepted: %s (%s is not the AROS ROM)' % (of, ROM))
    lacks = ['%s (found: %d, needed: %d)' % (p, n, least) for p, n, least in places(rom) if n < least]
    if lacks: raise Refused('Not accepted: %s (its ROM does not start on a Macintosh with this version of the tool. Not found in it: %s)' % (of, '; '.join(lacks)))


def built(rom):
    """(the day the ROM was built as 2026-12-28, the revision of AROS's sources it names or '')"""
    day = re.search(rb'exec\.library [^(\0]*\((\d+)\.(\d+)\.(\d{4})\)', rom)
    revision = re.search(rb'Version Git (\w+)', rom)
    return '%s-%02d-%02d' % (day.group(3).decode(), int(day.group(2)), int(day.group(1))) if day else '', revision.group(1).decode() if revision else ''


# ---- the release
class Release:
    """a package on the file host: its name, day (2026-12-28), address, bytes and MD5"""

    def __init__(self, name, day, url, size, md5): self.name, self.day, self.url, self.size, self.md5 = name, day, url, size, md5
    def lines(self): return ['Release: %s, %s' % (self.name, self.day), 'Source: %s' % self.url, 'Size: %.0f MB (%d bytes)' % (self.size / 1e6, self.size)]


def _reason(e):
    e = getattr(e, 'reason', None) or e
    return 'no answer in %d s' % WAIT if isinstance(e, TimeoutError) or 'timed out' in str(e) else getattr(e, 'strerror', None) or str(e) or type(e).__name__


def _open(url):
    try:
        r = urllib.request.urlopen(urllib.request.Request(url, headers={'User-Agent': 'aos68kmac'}), timeout=WAIT)
    except (OSError, ValueError) as e:             # URLError, HTTPError and SSLError are OSErrors
        raise Refused('Not loaded: %s (%s)' % (url, 'HTTP status %d' % e.code if isinstance(e, urllib.error.HTTPError) else _reason(e)))
    if not r.geturl().startswith('https://'):
        r.close()
        raise Refused('Not loaded: %s (it leads to %s, not https)' % (url, r.geturl()))
    return r


def _text(url):
    import http.client
    try:
        with _open(url) as r: return r.read(1 << 24)
    except (OSError, http.client.HTTPException) as e: raise Refused('Not loaded: %s (%s)' % (url, _reason(e)))


def _releases(data, url):
    """the packages for m68k in a list of files (RSS with Media RSS's content and hash)"""
    import xml.etree.ElementTree as ET
    media_ = '{http://video.search.yahoo.com/mrss/}'
    try: items = ET.fromstring(data).findall('channel/item')
    except ET.ParseError as e: raise Refused('Not read: %s (the list of files: %s)' % (url, e))
    out = []
    for i in items:
        m, c = PACKAGE.fullmatch((i.findtext('title') or '').strip()), i.find(media_ + 'content')
        if not m: continue
        h = c.find(media_ + 'hash') if c is not None else None
        link, size, md5 = i.findtext('link') or '', c.get('filesize', '') if c is not None else '', h.text if h is not None and h.get('algo') == 'md5' else ''
        if not link.startswith('https://') or not size.isdigit() or not re.fullmatch('[0-9a-f]{32}', md5 or ''): raise Refused('Not read: %s (the list of files has no address, size and MD5 of %s)' % (url, m.group(2)))
        out.append(Release(m.group(2), '-'.join((m.group(1)[:4], m.group(1)[4:6], m.group(1)[6:])), link, int(size), md5))
    return out, len(items)


def latest():
    """the latest Release for m68k, found now"""
    url = LISTING + FOLDER
    out, items = _releases(_text(url), url)
    if not out:                                    # the list has the newest files of all systems: a build without a package for m68k can fill it
        days = sorted(set(re.findall(r'/files%s/(\d{8})/' % FOLDER, _text(PAGE).decode('utf-8', 'replace'))), reverse=True)[:NIGHTS]
        if not items and not days: raise Refused('Not found: a release of AROS (%s has no files)' % url)
        for d in days:
            url = LISTING + '%s/%s/Binaries' % (FOLDER, d)
            out = _releases(_text(url), url)[0]
            if out: break
        else: raise Refused('Not found: a package of AROS for m68k (looked through at %s: %s)' % (PAGE, ', '.join(days) or 'no nightly builds'))
    return max(out, key=lambda r: r.day)


# ---- the package kept
def drawer():
    """where it is kept: beside wrapper.py, or what $AOSMAC_AROS names"""
    import wrapper
    return os.environ.get('AOSMAC_AROS') or os.path.join(wrapper.HERE, 'AROS')


class Kept:
    """the package in the drawer: name, day, revision, developer (its volume has the Developer drawer), url or '', rom and volume: paths, note: what the volume lacks"""

    def __init__(self, at, d):
        self.at, self.name, self.day, self.revision, self.developer, self.url, self.left = at, d['name'], d['day'], d['revision'], d['developer'], d.get('url', ''), d.get('left', [])
        self.package = d['package'] if os.path.isabs(d['package']) else os.path.join(at, d['package'])
        self.rom, self.ext, self.volume = (os.path.join(at, READY, n) for n in (ROM, EXT, VOLUME))

    def __str__(self): return 'AROS %s%s%s' % (self.day, ', revision %s' % self.revision if self.revision else '', ', with Developer' if self.developer else '')


def kept():
    """the Kept of the drawer, None without one"""
    at = drawer()
    try:
        with open(os.path.join(at, READY, STATE), encoding='utf-8') as f: d = json.load(f)
        k = Kept(at, d)
        return k if d['form'] == FORM and all(os.path.isfile(p) for p in (k.rom, k.ext, k.volume)) else None
    except (OSError, ValueError, KeyError, TypeError): return None


HOW = 'wrapper.py aros --download loads ROM and system from the AROS project'


def need():
    k = kept()
    if not k: raise Refused('Not there: AROS (%s; --from takes a package that is there)' % HOW)
    return k


def rom():
    """(the ROM with its extension image, what it is)"""
    k = need()
    d = hosttool.read(k.rom, 'the AROS ROM') + hosttool.read(k.ext, "the AROS ROM's extension image")
    check_rom(d, k.name)
    return d, 'the ROM of %s' % k


def system(): return need().volume


# ---- what is made of a package
def _progress(what, share):
    print(blockcopy.PROGRESS % share, what, flush=True)


def _iso(path, work):
    """the CD image of the package at path, unpacked into work when it lies in a zip; and its texts"""
    if not zipfile.is_zipfile(path): return path, {}
    try:
        with zipfile.ZipFile(path) as z:
            names = {n.rsplit('/', 1)[-1]: n for n in z.namelist()}
            if ISO not in names: raise Refused('Not accepted: %s (no %s in it)' % (path, ISO))
            hosttool.room(os.path.join(work, ISO), z.getinfo(names[ISO]).file_size)
            with z.open(names[ISO]) as i, open(os.path.join(work, ISO), 'wb') as o: shutil.copyfileobj(i, o, 1 << 20)
            return os.path.join(work, ISO), {n: z.read(names[n]) for n in TEXTS if n in names}
    except (zipfile.BadZipFile, zipfile.zlib.error, EOFError, NotImplementedError) as e: raise Refused('Not read: %s (damaged: %s)' % (path, e))


def _volume(cd, out, developer):
    """out = the system of the CD as an FFS volume; returns the names of the files that FFS cannot hold"""
    from amitools.fs.FSString import FSString
    leave = {n for n, _ in LEFT_OUT if n != 'developer' or not developer}
    keep = [e for f, e in sorted(cd.files.items()) if f.split('/')[0] not in leave]
    long_ = [e.path for e in keep if max(map(len, e.path.split('/'))) > NAME_MAX]
    keep = [e for e in keep if e.path not in set(long_)]
    drawers = {}
    for p in [e.path.rsplit('/', 1)[0] for e in keep if '/' in e.path] + [d for d in cd.drawers if d.split('/')[0].lower() not in leave and max(map(len, d.split('/'))) <= NAME_MAX]:
        parts = p.split('/')
        for i in range(1, len(parts) + 1): drawers.setdefault('/'.join(parts[:i]).lower(), '/'.join(parts[:i]))
    used = sum(-(-e.size // 512) + 1 + e.size // (512 * 72) for e in keep) + len(drawers)
    mb = amivol.mbs(used + 64)
    hosttool.room(out, mb << 20)
    amivol.empty(out, 'AROS', mb, media.iso_date(cd.stamp))
    with amivol.Volume(out, fixed_dates=True) as v:
        for d in sorted(drawers.values(), key=lambda d: (d.count('/'), d.lower())): v.vol.create_dir(FSString(d))
        for n, e in enumerate(keep):
            if n % (len(keep) // 10 + 1) == 0: _progress('System', 100 * n // len(keep))
            d = cd.read(e.path)
            v.vol.write_file(STACK + d if e.path.lower() == STARTUP.lower() else d, FSString(e.path))
            if e.bits: v.protect(e.path, e.bits)
    return long_


def take(path, developer=False, url='', move=False):
    """the package at path (the zip, or its CD image) becomes the one kept: its ROM looked through, its system made a volume. move: path is a download in the drawer, and stays
    there; another file stays where it is and is asked for again only when the volume is to be made anew. The one kept before goes when all is done"""
    at, was = drawer(), kept()
    if not os.path.isfile(path): raise Refused('Not found: %s (a package of AROS)' % path)
    if was and os.path.abspath(path) == was.package: url = url or was.url
    move = move or os.path.dirname(os.path.abspath(path)) == os.path.abspath(at)
    try:
        os.makedirs(at, exist_ok=True)
        work = tempfile.mkdtemp(prefix='.work-', dir=at)
    except OSError as e: raise Refused('Not written: %s (%s)' % (at, e.strerror))
    try:
        iso, texts = _iso(path, work)
        cd = media.CD(iso)
        try:
            lacks = [f for f in ('boot/amiga/' + ROM, 'boot/amiga/' + EXT, 'aros.boot', STARTUP.lower()) if f not in cd.files]
            if lacks: raise Refused('Not accepted: %s (no AROS for m68k: %s is not in it)' % (path, lacks[0]))
            one, two = cd.read('boot/amiga/' + ROM), cd.read('boot/amiga/' + EXT)
            check_rom(one + two, os.path.basename(path))
            new = os.path.join(work, READY)
            os.mkdir(new)
            print('System: made a volume from %s' % os.path.basename(iso), flush=True)
            left = _volume(cd, os.path.join(new, VOLUME), developer)
        finally: cd.sectors.f.close()
        day, revision = built(one)
        for n, d in {ROM: one, EXT: two, **texts}.items():
            with open(os.path.join(new, n), 'wb') as f: f.write(d)
        with open(os.path.join(new, STATE), 'w', encoding='utf-8') as f:
            json.dump(dict(form=FORM, name=os.path.basename(path), package=os.path.basename(path) if move else os.path.abspath(path), url=url, day=day, revision=revision, developer=developer, left=left), f, indent=1)
        old = os.path.join(at, READY)
        if os.path.isdir(old): os.replace(old, os.path.join(work, 'old'))
        try: os.replace(new, old)
        except OSError:
            if os.path.isdir(os.path.join(work, 'old')): os.replace(os.path.join(work, 'old'), old)
            raise
        for n in os.listdir(at):                   # the package of the download before
            if PACKAGE.fullmatch('%s/%s/Binaries/%s' % (FOLDER, n[5:13], n)) and not (move and n == os.path.basename(path)): os.remove(os.path.join(at, n))
    except amivol.VolError as e: raise Refused(str(e))
    except OSError as e: raise Refused('Not written: %s (%s)' % (e.filename or at, e.strerror or e))
    finally: shutil.rmtree(work, ignore_errors=True)
    return kept()


def _md5(path):
    out = hashlib.md5()
    with open(path, 'rb') as f:
        for d in iter(lambda: f.read(1 << 20), b''): out.update(d)
    return out.hexdigest()


def download(r, developer=False):
    """the Release r loaded, compared with its size and MD5, and taken; a download that ends early leaves nothing"""
    import http.client
    at = drawer()
    try: os.makedirs(at, exist_ok=True)
    except OSError as e: raise Refused('Not written: %s (%s)' % (at, e.strerror))
    path, part, md5, n, shown = os.path.join(at, r.name), os.path.join(at, r.name + '.part'), hashlib.md5(), 0, -1
    if os.path.isfile(path) and os.path.getsize(path) == r.size and _md5(path) == r.md5: return take(path, developer, r.url, True)
    hosttool.room(path, 5 * r.size)                # the package, its CD image and the volume, for a time together
    try:
        try:
            with _open(r.url) as i, open(part, 'wb') as o:
                while True:
                    d = i.read(1 << 18)
                    if not d: break
                    if not n and d[:2] != b'PK': raise Refused('Not loaded: %s (the answer is no zip archive: %s)' % (r.url, i.headers.get('Content-Type')))
                    o.write(d); md5.update(d); n += len(d)
                    if n * 20 // r.size > shown: shown = n * 20 // r.size; _progress('Download', min(100, shown * 5))
        except (OSError, http.client.HTTPException) as e: raise Refused('Not loaded: %s (ended after %d of %d bytes: %s)' % (r.name, n, r.size, _reason(e)))
        if n != r.size: raise Refused('Not loaded: %s (ended after %d of %d bytes)' % (r.name, n, r.size))
        if md5.hexdigest() != r.md5: raise Refused('Not accepted: %s (MD5 %s; the list of files has %s)' % (r.name, md5.hexdigest(), r.md5))
        os.replace(part, path)
        try: k = take(path, developer, r.url, True)
        except BaseException:
            was = kept()
            if not was or was.package != path: os.remove(path)
            raise
        return k
    finally:
        if os.path.exists(part): os.remove(part)


# ---- the command
def command(argv, prog):
    import argparse
    ap = argparse.ArgumentParser(prog=prog, description='AROS for m68k, ROM and system: loads the latest release of the AROS project, or takes a package that is there, and keeps it beside the tool. '
                                 'Without an option: what is kept, and what the latest release is.')
    ap.add_argument('--download', action='store_true', help='loads the latest release (%s), when it is not the one kept' % (HOST + '/files' + FOLDER))
    ap.add_argument('--from', dest='file', metavar='FILE', help='takes a package that is there: AROS-...-amiga-m68k-boot-iso.zip or its %s' % ISO)
    ap.add_argument('--developer', action='store_true', help='the system with its drawer Developer (about 300 MB); alone: the package kept, made anew with it')
    ap.add_argument('--offline', action='store_true', help='shows what is kept, and does not ask for the latest release')
    a = ap.parse_args(argv)
    if a.download and a.file: ap.error('--download or --from')
    k = kept()
    if a.file:
        k = take(a.file, a.developer)
    elif a.download:
        r = latest()
        for l in r.lines(): print(l, flush=True)
        if k and k.name == r.name and k.developer == a.developer: print('Kept already: %s' % k.name)
        else: k = download(r, a.developer)
    elif a.developer and k and not k.developer: k = remake(k, True)
    elif a.developer and not k: need()
    for l in lines(k): print(l, flush=True)
    if not (a.file or a.download or a.developer or a.offline):
        r = latest()
        for l in ['Latest release: %s' % ('the one kept' if k and k.name == r.name else 'wrapper.py aros --download loads it')] + r.lines(): print(l)
    return 0


def remake(k, developer):
    """the volume of the package kept with or without Developer"""
    if not os.path.isfile(k.package): raise Refused('Not found: %s (the package that the system is made from)' % k.package)
    return take(k.package, developer)


def lines(k):
    """what is kept, as lines"""
    if not k: return ['Kept: no AROS (%s)' % drawer()]
    out = ['Kept: %s (%s)' % (k, k.name), 'ROM: %s and %s' % (k.rom, EXT), 'System: %s, %d MB' % (k.volume, os.path.getsize(k.volume) >> 20)]
    if k.left: out.append('Note: %d files of the system are left out (names of more than %d characters): %s' % (len(k.left), NAME_MAX, ', '.join(k.left[:3]) + (' and %d more' % (len(k.left) - 3) if k.left[3:] else '')))
    return out


def main(argv, prog): return hosttool.run(lambda: command(argv, prog))
