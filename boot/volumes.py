"""volumes.py: what a volume image holds, read from the volume itself (look), for the tools that put one on a hard drive or a CD (../wrapper/wrapper.py, mkcd.py,
mkdisk.py). A volume is not judged by the release of AmigaOS on it: each is taken, what the port adds is fitted to what is
found, and what keeps it from working is said in a line (notes). Refused is a file that cannot be read or is no AmigaDOS volume."""
import os, re, struct

import amivol, hosttool
from hosttool import Refused

VERSION, STARTUP, RTG, CARD = 'Libs/version.library', 'S/Startup-Sequence', 'Libs/Picasso96/rtg.library', 'Libs/Picasso96/Mac.card'
OWN_ROM = 46                   # a system from this version on asks for a Kickstart of its own version
# drawers that only a startup file makes work: the words by which one does
STARTED = (('Devs/Monitors', rb'monitors|loadmondrvs', 'the Macintosh display and the chip set monitors are not added at startup'),
           ('Devs/DOSDrivers', rb'dosdrivers', 'the CD-ROM drive and the Macintosh volumes are not mounted at startup'))
# the package's README.txt: "None of the programs on this disk are expected to operate under any version of AmigaOS at this time"
AROS_ONLY = 'AROS starts with the AROS ROM alone'
NAME_MAX = 27                  # of a volume's name, with room for "_2" (amiga/installer.c give_name)


def number(data):
    """(version, revision) of the file Libs/version.library, which has the system's: its version string, else its RomTag's version"""
    v = hosttool.version(data) or re.search(rb'(?:version ?lib(?:rary)?|mylib) (\d+)\.(\d+)', data)
    if v and not isinstance(v, tuple): v = int(v.group(1)), int(v.group(2))
    return v or (hosttool.rom_tag_version(data), 0)


class Found:
    """the volume in the image at path: its DosType in words, name, size and blocks in use, the version of its Libs/version.library (None without one),
    whether it has a Startup-Sequence, the drawers of STARTED that no file in S names, its links, files: the paths of its files in small letters,
    user_startup: the text of S:User-Startup; aros: it is AROS's system for m68k (its file AROS.boot); namesakes: the files of its startup and settings that name the volume itself, with the number of
    times"""

    def __init__(self, path, kind, vol):
        self.path, self.kind, self.name = path, kind, str(vol.vol.get_volume_name())
        self.size, self.used = os.path.getsize(path), vol.vol.get_used_blocks()
        self.version = number(vol.read(VERSION)) if vol.exists(VERSION) else None
        self.aros = vol.exists('AROS.boot') and vol.read('AROS.boot').strip() == b'm68k'
        self.starts, self.links, paths = vol.exists(STARTUP), vol.links(), vol.files()
        self.files = {f.lower() for f in paths}
        self.user_startup = vol.read('S/User-Startup').decode('latin-1') if vol.exists('S/User-Startup') else ''
        texts = {f: vol.read(f) for f in paths if f.lower().startswith(('s/', 'prefs/env-archive/'))}
        startup = b'\n'.join(d for f, d in texts.items() if f.lower().startswith('s/') and f.count('/') == 1)
        self.unstarted = [(d, why) for d, words, why in STARTED if not re.search(words, startup, re.I) and not (self.aros and d == 'Devs/Monitors')]       # AROS's ROM starts them itself, C:AROSMonDrvs
        own = re.compile(rb'(?<![\w.])' + re.escape(self.name.encode('latin-1', 'replace')) + rb':', re.I)
        self.namesakes = {f: n for f, n in ((f, len(own.findall(d))) for f, d in texts.items()) if n}

    @property
    def mb(self):
        """the MB of the smallest volume for its files (amivol.mbs)"""
        return amivol.mbs(self.used)

    def __str__(self):
        return '%s volume "%s", %d MB, %d MB in use%s' % (self.kind, self.name, -(-self.size >> 20), -(-self.used // amivol.ALIGN), ', version %d.%d' % self.version if self.version else '')

    def runs(self, kickstart):
        """whether the system runs on this Kickstart (kickstarts.Version): AROS on its own ROM alone, another when it is not made for a later one"""
        if self.aros or kickstart.aros: return kickstart.aros or not self.aros
        return not self.version or self.version[0] < OWN_ROM or self.version[0] <= kickstart[0]

    def notes(self, kickstart=None):
        """what keeps the system from starting with this Kickstart, (version, revision), or a part of the port from working on it: a line each"""
        out, of = [], ' on %s' % self.path
        if not self.starts: out.append('no %s%s: no Workbench is started from it' % (STARTUP, of))
        if kickstart and self.aros and not kickstart.aros: out.append(self.path + ': ' + AROS_ONLY)
        elif kickstart and not self.runs(kickstart):
            out.append('%s%s is version %d.%d and the Kickstart %d.%d: AmigaOS from version %d on is made for a Kickstart of its own version' % ((VERSION, of) + self.version + kickstart + (OWN_ROM,)))
        if self.starts: out += ['no file in S%s names %s: %s' % (of, d, why) for d, why in self.unstarted]
        if self.links: out.append('%d link%s%s: not copied (%s)' % (len(self.links), 's' if self.links[1:] else '', of, ', '.join(self.links[:3])))
        return ['Note: ' + l for l in out]


def look(path):
    """the Found of the volume image at path, refused when it cannot be read or is no AmigaDOS volume"""
    kind = hosttool.volume_kind(path)
    try:
        with amivol.Volume(path, read_only=True) as vol: return Found(path, kind, vol)
    except amivol.VolError as e: raise Refused(str(e))
    except amivol.DAMAGED: raise Refused('Not read: %s (damaged)' % path)


def names(founds, taken=()):
    """a name for each volume, no two alike and none in taken: its own, or with a number after it. Of several with one name the one whose own files name the
    volume most often keeps it"""
    out, used = [None] * len(founds), {t.lower() for t in taken}
    for i in sorted(range(len(founds)), key=lambda i: -sum(founds[i].namesakes.values())):
        own = re.sub(r'[:/]', '_', founds[i].name) or 'Volume'
        name, n = own, 2
        while name.lower() in used: name = '%s_%d' % (own[:NAME_MAX], n); n += 1
        used.add(name.lower())
        out[i] = name
    return out


def map_name(name):
    """a volume's name as the bytes of a partition map's entry (pmPartName, 32 bytes with the zero)"""
    return name.encode('latin-1', 'replace')[:31]


# ---- files that an install script makes another from, for a volume that has none
# each group: paths that serve alike, the first one found is taken (extras.py table, "Take")
SPARE = (('System/NoFastMem.info',), ('Devs/DOSDrivers/PIPE.info',), ('Storage/Monitors/Multiscan.info', 'Devs/Monitors/NTSC.info'),
         ('Storage/Printers/ImagewriterII', 'Devs/Printers/ImagewriterII'), ('Storage/Printers.info',))
WBDISK, WBDRAWER, WBTOOL, WBPROJECT = 1, 2, 3, 4              # workbench/workbench.h


def icon(kind, tool=None, types=(), at=(-0x80000000, -0x80000000), window=(50, 50, 400, 100)):
    """a plain icon of the port's own, in the four colours of Workbench: a frame with a bar (workbench/workbench.h DiskObject, DrawerData, intuition Image).
    at: its place in the window it lies in (none: where there is room); window: the left and top edge, width and height of its own"""
    w, h, own = 40, 20, kind in (WBDISK, WBDRAWER)
    dark = [[x in (0, w - 1) or y in (0, h - 1) for x in range(w)] for y in range(h)]
    blue = [[3 <= x < w - 3 and 3 <= y < 7 for x in range(w)] for y in range(h)]
    row = lambda bits: bytes(sum(b << (7 - k) for k, b in enumerate(bits[i:i + 8])) for i in range(0, w, 8)) + bytes(-(w // 8) % 2)
    planes = b''.join(row([a or b for a, b in zip(d, f)]) for d, f in zip(dark, blue)) + b''.join(row(f) for f in blue)
    gadget = struct.pack('>IhhhhHHHIIIiIHI', 0, 0, 0, w, h, 4, 3, 1, 1, 0, 0, 0, 0, 0, 1)      # GFLG_GADGIMAGE, GACT_RELVERIFY | IMMEDIATE, BOOLGADGET; UserData: revision 1
    head = struct.pack('>HH', 0xE310, 1) + gadget
    head += struct.pack('>BxIIiiIII', kind, bool(tool), bool(types), *at, 1 if own else 0, 0, 4096)
    # NewWindow: sizeable from 90 x 40, on the Workbench screen; dd_CurrentX, dd_CurrentY
    window = struct.pack('>hhhhBBIIIIIIIhhHHHii', *window, 255, 255, 0, 0x2407F, 0, 0, 0, 0, 0, 90, 40, 65535, 65535, 1, 0, 0) if own else b''
    out = head + window + struct.pack('>hhhhhIBBI', 0, 0, w, h, 2, 1, 3, 0, 0) + planes
    if tool: out += struct.pack('>I', len(tool) + 1) + tool.encode('latin-1') + b'\0'
    if types: out += struct.pack('>I', 4 * (len(types) + 1)) + b''.join(struct.pack('>I', len(t) + 1) + t.encode('latin-1') + b'\0' for t in types)
    if own: out += struct.pack('>IH', 0, 0)       # dd_Flags, dd_ViewModes
    return out


OWN = {'System/NoFastMem.info': lambda: icon(WBTOOL), 'Devs/DOSDrivers/PIPE.info': lambda: icon(WBPROJECT, 'C:Mount', ('ACTIVATE=1',)),
       'Storage/Monitors/Multiscan.info': lambda: icon(WBTOOL), 'Storage/Printers.info': lambda: icon(WBDRAWER)}


def spares(paths):
    """[(paths of a group of SPARE, the data)]: from the volume images at paths, the one of the lowest version first, whose files run on the later ones too;
    an icon that none has is the port's own"""
    vols, out = [], []
    try:
        for p in paths: vols.append(amivol.Volume(p, read_only=True))
        vols.sort(key=lambda v: number(v.read(VERSION)) if v.exists(VERSION) else (0, 0))
        for group in SPARE:
            data = next((v.read(p) for v in vols for p in group if v.exists(p)), None)
            if data is None and group[0] in OWN: data = OWN[group[0]]()
            if data is not None: out.append((group, bytes(data)))
    except amivol.VolError as e: raise Refused(str(e))
    finally:
        for v in vols: v.close()
    return out


class Backed:
    """an open amivol.Volume for the install scripts: it has the spares of the files it does not have itself (as amiga/extras.c Take), and a file's drawers are made
    where they are missing"""

    def __init__(self, vol, spare):
        self.vol_, self.spare = vol, {}
        for group, data in spare:
            if not any(vol.exists(p) for p in group): self.spare[group[0].lower()] = data

    def __getattr__(self, name): return getattr(self.vol_, name)
    def exists(self, path): return self.vol_.exists(path) or path.lower() in self.spare
    def read(self, path): return self.vol_.read(path) if self.vol_.exists(path) or path.lower() not in self.spare else self.spare[path.lower()]

    def drawers(self, path):
        parts = path.split('/')[:-1]
        for i in range(1, len(parts) + 1):
            if not self.vol_.exists('/'.join(parts[:i])): self.vol_.makedir('/'.join(parts[:i]))

    def write(self, path, data):
        self.drawers(path)
        self.vol_.write(path, data)

    def replace(self, path, data):
        self.drawers(path)
        self.vol_.replace(path, data)

    def makedir(self, path):
        self.drawers(path)
        return self.vol_.makedir(path)


class Blank:
    """a system with the spares and a Startup-Sequence alone, in the place of a volume that is only read: what an install script puts on it is all that it adds"""
    image = 'the volumes given'

    def __init__(self, spare, startup): self.data = {STARTUP.lower(): startup, **{group[0].lower(): data for group, data in spare}}
    def files(self): return list(self.data)
    def exists(self, path): return path.lower() in self.data or path.lower() in ('c', 'devs', 'l', 'libs', 's')
    def read(self, path):
        if path.lower() not in self.data: raise amivol.VolError('Not found: %s on %s' % (path, self.image))
        return self.data[path.lower()]
