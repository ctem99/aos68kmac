"""reportfile.py: the one report file for testers ("Fault report"; docs/diagnostics.md "Fault report"), made from the list of what may be in it,
reportfile.txt. The list is read here for two uses: make() writes the file from a startup disk or its image (the command "wrapper.py report":
main(); ../wrapper/README.md "Fault report"), and --tables writes the list as C tables for reportfile.c, which does the same on the Mac. Both take the same forms in the same order, so
the same disk gives the same file.

usage: python3 -I reportfile.py --tables OUT        out/reportfile.inc (Makefile); checks the messages of cart/events.h against the sources

Nothing is written to the disk. Fields: reportfile.txt has their meaning; match() is reportfile.c's rf_match, step by step."""
import argparse, os, re, struct, sys

HERE = os.path.dirname(os.path.abspath(__file__))
B = 512
RPTT, AOSC, AOSB = 0x52505454, 0x414F5343, b'AOSB'
LINE = 255                                         # the longest line taken; a longer one is left out
CRASH = 3                                          # report.h RK_CRASH
DIGITS, HEX = '0123456789', '0123456789ABCDEFabcdef'
FIELD = re.compile(r'~|\{([^}]*)\}')


class NoTable(Exception):
    """no report table: no startup disk of the port"""


class Spec:
    """reportfile.txt: text, lists {name: [(match, given)]} with the longest first, settings, files [(kind, slot, title, forms)], size, version"""

    def __init__(self, path=os.path.join(HERE, 'reportfile.txt')):
        self.text, self.lists, self.settings, self.files, self.size, self.version = {}, {}, [], [], 0, 0
        with open(path, encoding='ascii') as f: lines = f.read().split('\n')
        for no, l in enumerate(lines, 1):
            if l.startswith(':'): self.files[-1][3].append(self.form(l[1:], no)); continue
            word, _, rest = l.partition(' ')
            if not l or l[0] == '#' or word == 'out': continue
            if word == 'text': k, _, v = rest.partition(' '); self.text[k] = v
            elif word == 'list':
                k, _, v = rest.partition(' ')
                for e in v.split('|'):
                    n, eq, t = e.partition('=')
                    self.lists.setdefault(k, []).append((n, t) if eq and n.isdigit() else (e, e))
            elif word == 'settings': self.settings += [int(n) for n in rest.split()]
            elif word == 'size': self.size = int(rest)
            elif word == 'report': self.version = int(rest)
            elif word == 'file':
                kind, slot, title = rest.split(' ', 2)
                self.files.append((int(kind), None if slot == '-' else int(slot), title, []))
            else: raise SystemExit('reportfile.txt:%d: %s' % (no, l))
        for v in self.lists.values(): v.sort(key=lambda e: -len(e[0]))
        for _, _, _, forms in self.files:
            for f in forms:
                for kind, arg in f:
                    if kind in ('word', 'must', 'may') and arg not in self.lists: raise SystemExit('reportfile.txt: no list %s' % arg)

    def form(self, s, no):
        """a form as steps (kind, argument)"""
        out, at = [], 0
        for m in FIELD.finditer(s):
            if m.start() > at: out.append(('text', s[at:m.start()]))
            at, f = m.end(), m.group(1)
            if m.group() == '~': out.append(('blanks', None))
            elif f in ('d', 'x', 'a', 'xs', 'v', '-', '.'): out.append((f, None))
            elif f.startswith('n:'): out.append(('n', tuple(tuple(int(v) for v in (r.split('-') * 2)[:2]) for r in f[2:].split(','))))
            elif f[:1] == '!': out.append(('must', f[1:]))
            elif f[:1] == '?': out.append(('may', f[1:]))
            elif f: out.append(('word', f))
            else: raise SystemExit('reportfile.txt:%d: %s' % (no, s))
        if at < len(s): out.append(('text', s[at:]))
        return tuple(out)


# ---- a line and a form
def number(s, i):
    """the end of a decimal number at i, or -1"""
    j = i + (s[i:i + 1] in ('+', '-') and s[i:i + 1] != '')
    k = j
    while k < len(s) and s[k] in DIGITS: k += 1
    if not 0 < k - j <= 10: return -1
    if s[k:k + 1] == '.':
        e = k + 1
        while e < len(s) and s[e] in DIGITS: e += 1
        if 0 < e - k - 1 <= 6: k = e
    return k


def hexnumber(s, i):
    j = i + 1
    while j < len(s) and s[j] in HEX: j += 1
    return j if s[i:i + 1] == '$' and 0 < j - i - 1 <= 8 else -1


def value(spec, s):
    """whether s holds numbers and words of the list "value" only; words end at a blank, a comma or a bracket, a : or ;, or /s, at their end apart"""
    words = {e[0] for e in spec.lists['value']}
    for w in re.split('[ ,()]', s):
        if w[-1:] in (':', ';'): w = w[:-1]
        if w[-2:] == '/s' and w not in words: w = w[:-2]
        if not w or w in words or hexnumber(w, 0) == len(w): continue
        if any(c not in DIGITS + '+-.x%/' for c in w) or not 0 < sum(c in DIGITS for c in w) <= 10 and w not in ('%', 'x', '+', '-'): return False
    return True


def match(spec, form, k, s, i):
    """the text given for s from i on by the steps of form from k on, or None"""
    if k == len(form): return '' if i == len(s) else None
    kind, arg = form[k]
    if kind == 'text':
        if not s.startswith(arg, i): return None
        r = match(spec, form, k + 1, s, i + len(arg))
        return None if r is None else arg + r
    if kind in ('blanks', 'd', 'x', 'a', 'xs', 'n', 'v'):
        given = None
        if kind == 'blanks':
            j = i
            while j < len(s) and s[j] == ' ': j += 1
            if j == i: return None
        elif kind == 'd': j = number(s, i)
        elif kind == 'x': j = hexnumber(s, i)
        elif kind == 'a':
            j = hexnumber(s, i)
            if j > 0 and not (int(s[i + 1:j], 16) < 0x1000 or 0xBF0000 <= int(s[i + 1:j], 16) < 0x1000000): given = '-'
        elif kind == 'n':
            j = i
            while j < len(s) and s[j] in DIGITS: j += 1
            if not 0 < j - i <= 5 or not any(a <= int(s[i:j]) <= b for a, b in arg): return None
        elif kind == 'xs':
            j = hexnumber(s, i)
            while j > 0 and s[j:j + 1] == ' ' and hexnumber(s, j + 1) > 0: j = hexnumber(s, j + 1)
            if j > 0 and s.startswith(' ...', j): j += 4
        else:
            j = s.find('  ', i)
            if j < 0: j = len(s)
            if j == i: return None
            if not value(spec, s[i:j]): given = '-'
        if j < 0: return None
        r = match(spec, form, k + 1, s, j)
        return None if r is None else (s[i:j] if given is None else given) + r
    if kind in ('word', 'must', 'may'):
        for w, t in spec.lists[arg]:
            if s.startswith(w, i):
                r = match(spec, form, k + 1, s, i + len(w))
                if r is not None: return t + r
        if kind == 'must': return None
        if kind == 'may': return match(spec, form, k + 1, s, i)
    given, wide = {'word': 'other', '-': '-', '.': ''}[kind], k + 1 < len(form) and form[k + 1][0] == 'blanks'
    for j in range(i, len(s) + 1):
        if wide and s[j:j + 1] != ' ': continue
        r = match(spec, form, k + 1 + wide, s, j if not wide else len(s) - len(s[j:].lstrip(' ')))
        if r is not None: return given + '  ' * wide + r         # two blanks: the width of a column would tell the length of a name
    return None


def shown(spec, forms, s):
    """the line s as the file has it, or None"""
    if len(s) > LINE: return None
    for f in forms:
        r = match(spec, f, 0, s, 0)
        if r is not None: return r
    return None


# ---- the file
class Disk:
    """a startup disk or its image, read only: f an open file; blocks of 512 bytes"""

    def __init__(self, f):
        self.f, self.cfg = f, 0
        for blk in range(1, 64):
            e = self.read(blk, 1)
            if e[:2] != b'PM': break
            if e[48:80].split(b'\0')[0] == b'AOS31_Payload':
                first, count = struct.unpack('>II', e[8:16])
                self.cfg = first + count - 1
                break
        if not self.cfg: raise NoTable()

    def read(self, lba, n):
        self.f.seek(lba * B)
        d = self.f.read(n * B)
        if len(d) != n * B: raise OSError(5, 'end of the disk')
        return d


def make(disk, spec=None):
    """(the text of the file, LF line ends; (first block, blocks) of "Fault report.txt" or None) from disk: read(lba, blocks) and cfg, the block of the
    boot settings. NoTable without a report table"""
    spec = spec or Spec()
    x, out = spec.text, []
    t = disk.read(disk.cfg - 1, 1)
    w = struct.unpack('>128I', t)
    if w[0] != RPTT or w[127] != ~sum(w[:127]) & 0xFFFFFFFF or w[1] < 2 or w[8] + w[2] * w[9] > 508 or w[8] < 40 or w[9] < 48: raise NoTable()
    entries = [struct.unpack_from('>4I', t, w[8] + w[9] * i) for i in range(w[2])]
    more = w[8] >= 60                              # report.h, version 3: the file's place, the build's sum, the payload
    out += [x['title'], x['about'], '', '%s %08X%08X' % (x['build'], w[12], w[13]) if more else x['nobuild']]
    if more:
        def bytes_at(at, n):
            d = disk.read(w[14] + at // B, 2)
            return d[at % B:at % B + n]
        h = bytes_at(0, 32)
        if h[4:8] == AOSB:
            off, size = struct.unpack_from('>II', h, 20)
            v = struct.unpack('>HH', bytes_at(off + 12, 4))
            out.append('%s %s %d.%d, %d %s $%08X' % ((x['kick'], x['kickver']) + v + (size >> 10, x['kicksize'], struct.unpack('>I', bytes_at(off + 0x80000 - 24, 4))[0])))
    out += ['', x['set']]
    s = struct.unpack('>128I', disk.read(disk.cfg, 1))
    out += ['[%d] $%08X' % (n, s[n]) for n in spec.settings] if s[0] == AOSC else [x['noset']]
    for kind, slot, title, forms in spec.files:
        out += ['', '==== %s ====' % title]
        e = next((e for e in entries if e[3] == kind), None)
        if not e or not e[2]:
            out.append('%s %s' % (x['notread'], title))
            continue
        size = e[1] // e[2]
        try:
            parts = [disk.read(e[0] + k * size, size) for k in (range(e[2]) if slot is None else [slot])]
        except OSError:
            out.append('%s %s' % (x['notread'], title))
            continue
        if slot is None:
            numbered = [(int(p[13:19]), n, p) for n, p in enumerate(parts) if re.match(rb'Crash report \d{6}', p)]
            parts = [p for _, _, p in sorted(numbered)]
        left = 0
        for p in parts:
            blank = False
            if slot is None and out[-1] != '': out.append('')
            for l in p.decode('latin-1').split('\r'):
                l = l.split('\0')[0].rstrip(' ')
                if not l: blank = True; continue
                r = shown(spec, forms, l)
                if r is None: left += 1; continue
                if blank and out[-1] != '': out.append('')
                blank = False
                out.append(r)
        out.append('%s %d' % (x['left'], left))
    out += ['', x['end']]
    room, text = spec.size - 160, ''               # reportfile.c put_line: the last lines have their room kept
    for l in out[:-2]:
        if len(text) + len(l) + 1 > room: text += x['cut'] + '\n'; break
        text += l + '\n'
    return text + '\n' + x['end'] + '\n', (w[10], w[11]) if more and w[10] else None


# ---- the C tables (reportfile.c)
def c(s): return '"' + ''.join(ch if ' ' <= ch <= '~' and ch not in '"\\?' else '\\%03o' % ord(ch) for ch in s) + '"'


CODE = {'a': 16, 'blanks': 1, 'd': 2, 'x': 3, 'xs': 4, 'n': 5, 'v': 6, 'word': 7, 'must': 8, 'may': 11, '-': 14, '.': 15}      # reportfile.c enum rf_step


def tables(spec):
    """reportfile.inc: a form is its text with a byte of CODE for a field, before a list or a set of numbers the byte 32 + its index"""
    names, sets, out = list(spec.lists), [], ['/* made by reportfile.py from reportfile.txt */']

    def step(kind, arg):
        if kind == 'text': return arg
        if kind == 'n' and arg not in sets: sets.append(arg)
        return chr(CODE[kind]) + (chr(32 + (sets if kind == 'n' else names).index(arg)) if arg is not None else '')
    for i, n in enumerate(names):
        for j, side in enumerate('mg'):
            if side == 'g' and all(e[0] == e[1] for e in spec.lists[n]): continue
            out.append('static const char *const rf_%s%d[] = { %s, 0 };   /* %s */' % (side, i, ', '.join(c(e[j]) for e in spec.lists[n]), n))
    out.append('static const struct rf_list rf_lists[] = { %s };' % ', '.join(
        '{ rf_m%d, rf_%s%d }' % (i, 'm' if all(e[0] == e[1] for e in spec.lists[n]) else 'g', i) for i, n in enumerate(names)))
    for i, (_, _, _, forms) in enumerate(spec.files):
        out.append('static const char *const rf_f%d[] = {\n%s\n\t0 };' % (i, '\n'.join('\t%s,' % c(''.join(step(*s) for s in f)) for f in forms)))
    out.append('static const struct rf_file rf_files[] = { %s };' % ', '.join(
        '{ %d, %d, %s, rf_f%d }' % (k, -1 if s is None else s, c(t), i) for i, (k, s, t, _) in enumerate(spec.files)))
    out.append('static const unsigned short rf_sets[][2] = { %s };' % ', '.join('{ %d, %d }' % p for s in sets for p in s + ((1, 0),)))
    first = [sum(len(s) + 1 for s in sets[:i]) for i in range(len(sets))]
    out.append('static const unsigned char rf_set0[] = { %s };' % ', '.join(str(n) for n in first))
    out.append('static const unsigned char rf_longs[] = { %s };' % ', '.join(str(n) for n in spec.settings))
    out += ['#define RF_%s %s' % (k.upper(), c(v)) for k, v in spec.text.items()]
    out += ['#define RF_VALUE %d' % names.index('value'), '#define RF_SIZE %d' % spec.size]
    return '\n'.join(out) + '\n'


def events_checked():
    """the texts of cart/events.h EVT_TEXTS that no source writes any more"""
    with open(os.path.join(HERE, 'cart', 'events.h'), encoding='utf-8') as f: texts = re.findall(r'X\(EVT_\w+, ("(?:[^"\\]|\\.)*")\)', f.read())
    sources = ''
    for n in ('vecs', 'chip', 'scsi', 'sav'):
        with open(os.path.join(HERE, 'cart', n + '.c'), encoding='utf-8') as f: sources += f.read()
    return [t for t in texts if 'puts_(' + t + ')' not in sources]


# ---- the command
class Device:
    """a whole disk of Linux or Windows as a file: read in blocks of 4096 bytes at such places, as raw devices take it"""

    def __init__(self, path): self.f, self.at = open(path, 'rb', buffering=0), 0

    def seek(self, at): self.at = at

    def read(self, n):
        first = self.at // 4096 * 4096
        self.f.seek(first)
        d = self.f.read(-(-(self.at + n - first) // 4096) * 4096)[self.at - first:][:n]
        self.at += len(d)
        return d

    def close(self): self.f.close()


def opened(name):
    """the disk or image file of that name, open for reading only: a disk of macOS (disk5), a device of Linux (/dev/sdb) or Windows
    (\\\\.\\PhysicalDrive2), an image file, compressed ones too"""
    import blockcopy, formats, hostdrives
    from hosttool import Refused
    if blockcopy.is_disk(name):
        d = hostdrives.find(hostdrives.read_machine(), name, write=False)
        return blockcopy.Raw(hostdrives.open_drive(d, False), d.block, d.size)
    if name.startswith(('/dev/', '\\\\.\\')):
        try: return Device(name)
        except OSError as e: raise Refused('Not opened: %s (%s)' % (name, e.strerror))
    if not os.path.isfile(name): raise Refused('Not found: %s (a disk or a disk image)' % name)
    return blockcopy.Stream(formats.unpacked(name))


def report(name, to=None, replace=False):
    import hosttool
    from hosttool import Refused
    if to: hosttool.free(to, replace)
    f = opened(name)
    try: text = make(Disk(f))[0]
    except NoTable: raise Refused('Not read: %s (no report table: not the startup disk of this port, or one made by an earlier version)' % name)
    except OSError as e: raise Refused('Not read: %s (%s)' % (name, e.strerror or e))
    finally: f.close()
    sys.stdout.write(text)
    sys.stdout.flush()
    if not to: return 0
    if sys.stdin and sys.stdin.isatty() and sys.stdout.isatty():
        print('\nWrite this file to %s? (y/n) ' % to, end='', flush=True)
        if sys.stdin.readline().strip().lower() not in ('y', 'yes'):
            print('Not written: %s' % to)
            return 0
    with open(to, 'w', encoding='ascii', newline='\n') as g: g.write(text)
    print('Written: %s, %d bytes' % (to, len(text)), file=sys.stderr)
    return 0


def main(argv, prog):
    import hosttool
    ap = argparse.ArgumentParser(prog=prog, description='Makes the fault report from the reports on a startup disk, without personal data, and shows it whole. '
                                 'The disk is only read.')
    ap.add_argument('disk', metavar='DISK_OR_IMAGE', help='the image file (raw, .gz, .zip, .xz) or the disk (macOS: disk5; Linux: /dev/sdb; Windows: \\\\.\\PhysicalDrive2)')
    ap.add_argument('--to', metavar='FILE', help='the file it is written to, after it is shown')
    ap.add_argument('--replace', action='store_true', help='replaces the file when it exists')
    a = ap.parse_args(argv)
    return hosttool.run(lambda: report(a.disk, a.to, a.replace))


if __name__ == '__main__':
    if len(sys.argv) != 3 or sys.argv[1] != '--tables': raise SystemExit(__doc__)
    gone = events_checked()
    if gone: raise SystemExit('Not found: message of cart/events.h EVT_TEXTS in a source: %s' % ', '.join(gone))
    with open(sys.argv[2], 'w', encoding='ascii') as out_: out_.write(tables(Spec()))
