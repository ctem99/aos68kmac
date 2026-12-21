#!/usr/bin/env python3
"""mkdisk.py: the installation on the host: a hard drive that starts without the installer's run on the Mac, equal to one that the installer of the
install CD made (amiga/installer.c; docs/install.md "Installer"): the Mac part, then any number of partitions, each a release of
AmigaOS (a Workbench partition), Work or Mac, empty for data, and on each Workbench partition its choice of the additions (the CD's extras:
extras.py), which the window calls Compatibility. It goes into an image file or onto a hard drive attached to this computer.

usage: python3 -I mkdisk.py (--to IMAGE | --disk DISK --identifier TEXT)
                 [--adfs DRAWER | --wb31 HDF] [--os39retail HDF] [--advsp HDF] [--os39 HDF]
                 [--size MB] [--partitions LIST] [--sizes LIST] [--names NAME/NAME...] [--extras LIST[/LIST...]] [--start N]
                 [--ks ROM] [--p96 ARCHIVE_OR_DRAWER] [--archives DRAWER] [--kickstarts FILE... [--unknown-kickstarts]]
                 [--format ENDING] [--scsi-id ID] [--build out/release] [--make-parts]

  --adfs, --wb31, --os39retail, --advsp, --os39   the releases, as mkcd.py takes them; those are needed that --partitions names
  --partitions  in the order of their numbers: wb31, os39retail, advsp, os39, work, mac, divided by commas, or none; default: the first release
                given and work, without one work alone
  --sizes       their MB; an empty place or left out: the installer's proposal (twice the files plus 100 MB, Work and Mac the rest)
  --names       the names of the volumes, divided by "/"; an empty place: the proposal
  --extras      the additions of the Workbench partitions, by their names in extras.py, divided by commas, or ALL, RECOMMENDED (the choice at the start)
                or NONE, also when left out: the essential ones are always installed, and an addition brings the one it needs. One list is for every
                Workbench partition; several, divided by "/", are for one each
  --start       the number of the boot partition; it becomes the first one of the drive. Default: the first Workbench partition
  --size        the MB of the hard drive in the image file (32 to 65536)
  --disk        the hard drive (disk5) instead of an image file: its size is the drive's. --identifier: hostdrives.py; blockcopy.py --list shows it.
                It is written block by block, read back and compared as blockcopy.py does, whose exit status 3 says that it is incomplete
  --ks          the Kickstart 3.1 that the drive starts from (mkcd.py KS_TAKEN); without it the AROS ROM
  --p96, --archives, --kickstarts   what additions are made from; those whose files are missing are not among the ones that can be chosen

Python: read_source and additions say what is there; Plan holds the choice and its rules (the window ../aosmac/aosmac68k.py shows one); build makes the drive.
Differences from a drive that the installer made: the dates of volumes and of files that are made here (amivol.py fixed_dates: the release's own
last-change date), and the free blocks and the places of files, which the filesystem of the Mac chose there. Test: tests/run.py gui."""
import argparse, contextlib, io, os, shutil, struct, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import hosttool, layout                            # and the path of aosmac.py and formats.py
import amivol
import aosmac as A
import extras, formats, hostdrives, kickstarts
import mkcd as CD
from hosttool import Refused
from layout import MAC, MB, WORK

BUILD = os.path.join(HERE, 'out', 'release')
AMIGA = os.path.join(HERE, 'out')                  # the programs without a release build (extras.py)
NAME_MAX, MAC_NAME = 30, 27                        # characters of a volume's name: AmigaDOS, HFS (installer.c)
STARTUP = 'S/User-Startup'
# a drive without a Workbench partition: with the Mac part the Kickstart starts, and with Mac volumes only nothing does
NO_WORKBENCH, NO_BOOT = 'No Workbench partition: AmigaOS boots from a floppy disk', 'Mac volumes only: the hard drive does not boot'
HFSFIRST, HFSWRITE = b'"HFSFIRST"', b'"HFSFIRST WRITE"'       # Control of the mount entries of the Mac volumes: installer.c mac_writes
LEVELS = ('NONE', 'RECOMMENDED', 'ALL')
# what a partition's size, name or contents can have wrong, as the installer says it (S_...)
TEXT = {
    'noname': 'no name', 'badname': '":" or "/" in the name', 'long': 'name longer than %d characters', 'badchar': 'character unknown to %s', 'twice': 'name used twice',
}


# ---- the releases
class Source:
    """a release that a Workbench partition can be made from: its key of mkcd.SYSTEMS, the volume image or the drawer of its disks (installed makes an image of
    it), what it is, the blocks in use, the MB it takes on a CD (which the installer's proposal doubles), the Marks of the additions that are on it, its S:User-Startup"""

    def __init__(self, key, path, text, blocks, cd):
        self.key, self.path, self.text, self.blocks, self.cd = key, path, text, blocks, cd
        self.title, self.volume = CD.SYSTEMS[key][1:]
        self.startup, self.has = '', lambda path: False


def read_source(key, path, pre=None):
    """the Source at path, refused as mkcd.py refuses it"""
    if key in CD.INSTALL_FROM and os.path.isdir(path):
        return Source(key, path, CD.workbench_adfs(path, pre), 0, 0)
    text = CD.installer_base(path)[1] if key in CD.INSTALL_FROM else CD.system(path, CD.SYSTEMS[key][1])[0]
    try:
        with amivol.Volume(path, read_only=True) as v:
            links, used = v.links(), v.vol.get_used_blocks()
            s = Source(key, path, text, used, amivol.mbs(used))
            low = {p.lower() for p in v.files()}
            if v.exists(STARTUP): s.startup = v.read(STARTUP).decode('latin-1')
    except amivol.VolError as e: raise Refused(str(e))
    if links: raise Refused('Not accepted: %s (links on the volume, which are not copied: %s)' % (path, ', '.join(links[:3])))
    s.has = lambda p: p.lower() in low
    return s


def installed(source, work, build=BUILD, pre=None):
    """the Source of the drawer of disks as the volume image that the release is installed on from them, in the drawer work"""
    s = read_source(source.key, CD.make_wb31(source.path, work, build, pre or CD.PRE))
    s.text = source.text
    return s


def template(sources):
    """the volume image that the additions take their icons from where a release has none of its own, None without one: of the
    release with the lowest version, whose files run on the later ones too"""
    return next((s.path for s in sorted(sources, key=lambda s: CD.VERSIONS[s.title])), None)


def option(key): return '--adfs or --%s' % key if key in CD.INSTALL_FROM else '--' + key


def argument(key, path):
    """the release at path as arguments of this program"""
    return ['--adfs' if os.path.isdir(path) else '--' + key, path]


# ---- the additions
class Addition:
    """one of extras.rows with what the choice needs: KB on the volume; need, beside: keys; unless: [(text, reason)]; missing: why it cannot be had, or None"""

    def __init__(self, row, kb, missing=None):
        one = lambda word: [l[1:] for l in row.lines if l[0] == word]
        self.row, self.key, self.title, self.text, self.group, self.place, self.kb, self.missing = row, row.key, row.title, row.text, row.group, row.place, kb, missing
        self.essential, self.recommended = row.level == 'essential', row.level in ('essential', 'recommended')     # network and toolbox: seen on the SCSI bus only
        self.mark, self.unless = one('Mark')[0][0], one('Unless')
        self.need = [k for l in one('Needs') for k in l]
        self.lack, self.beside = (lambda b: (b[0][0], list(b[0][1:])) if b else ('', []))(one('Beside'))


def spares(rows, template):
    """[(candidates of a Take line, the first one's data)]: the files that an addition makes others from, for a release without them"""
    out = []
    for r in rows:
        for l in r.lines:
            if l[0] == 'Take' and l[3] != l[1]: out.append(([p.lower() for p in l[3:]], template.read(l[3])))
    return out


def additions(template, p96=None, archives=None, kicks=(), build=BUILD, amiga=AMIGA):
    """([Addition] in the order they are installed in, spares) for the files given: template, a volume image with Workbench; p96: Picasso96 2.0's files (mkcd.picasso96), else
    none of it; archives: a drawer, None: where the install scripts look, '': none of the additions made from them. An addition made of a compiled part that is not there yet has 0 KB"""
    hidden = []
    if archives == '': hidden.append('Not given: %s' % ', '.join(n for _, n in CD.ARCHIVES))
    try: CD.archives(archives) if not hidden else None
    except Refused as e:
        if archives: raise
        hidden.append(str(e))
    rows, out = extras.rows(build, amiga, kicks, p96), []
    try:
        with amivol.Volume(template, read_only=True) as v:
            for r in rows:
                kb, why = 0, None
                if r.key == 'Graphics' and not p96: why = 'Not given: Picasso96 2.0'
                elif hidden and r.key in ('AmiTCP', 'MIDI', 'DiskImages'): why = hidden[0]
                else:
                    try: kb = r.drawer(v, newer=True)[2]
                    except (OSError, amivol.VolError):
                        if all(os.path.isfile(os.path.join(build, n)) for n in CD.PART_FILES): raise
                out.append(Addition(r, kb, why))
            return out, spares(rows, v)
    except amivol.VolError as e: raise Refused('Not made: the additions (%s)' % e)
    except OSError as e: raise Refused('Not read: %s (the additions: %s)' % (e.filename, e.strerror))


class Backed:
    """an open amivol.Volume that has the spares of the files it does not have itself (extras.c Take)"""

    def __init__(self, vol, spare):
        self.vol_, self.spare = vol, {}
        for names, data in spare:
            if not any(vol.exists(n) for n in names): self.spare[names[0]] = data

    def __getattr__(self, name): return getattr(self.vol_, name)
    def exists(self, path): return self.vol_.exists(path) or path.lower() in self.spare
    def read(self, path): return self.vol_.read(path) if self.vol_.exists(path) or path.lower() not in self.spare else self.spare[path.lower()]


# ---- the choice: the rules of amiga/installer.c
class Part:
    """one partition: contents (a key of mkcd.SYSTEMS, WORK or MAC), the name of its volume, whether the user gave it, MB, the keys of the additions chosen, and those that
    are on the release already (in) or not chosen at the start there, with the reason (open)"""

    def __init__(self, contents, mb=0):
        self.contents, self.name, self.named, self.mb, self.on, self.have, self.open = contents, '', False, mb, set(), set(), {}
        self.wish = {}                             # the choice for each addition that could be had once, for when its files are given again

    @property
    def workbench(self): return self.contents not in (WORK, MAC)


class Plan:
    """the hard drive that is to be made. drive: its MB; full: the MB before the first partition, with the whole Mac part; own: the user set a size, so none is proposed again"""

    def __init__(self, sources=(), adds=(), drive=A.DRIVE_MB, full=27):
        self.sources, self.adds, self.drive, self.full = {s.key: s for s in sources}, list(adds), drive, full
        self.parts, self.own, self.boot = [], False, None
        self.add = {a.key: a for a in self.adds}

    # the additions
    def states(self, p):
        """what is on the release of p, and the choice at the start"""
        s = self.sources.get(p.contents)
        p.have, p.open, p.on = set(), {}, set()
        if not s: return
        p.have = {a.key for a in self.adds if s.has(a.mark)}
        for a in self.adds:
            why = next((r for t, r in a.unless if t.lower() in s.startup.lower()), None)
            if why: p.open[a.key] = why
        self.level([p], 'RECOMMENDED')

    def choose(self, p, key, on):
        """an addition chosen brings what it needs, one no longer chosen takes away those that need it; the essential ones stay (installer.c choose)"""
        a = self.add[key]
        if on:
            if a.missing: return
            p.on.add(key)
            if a.need and not p.on & set(a.need): self.choose(p, a.need[0], True)
        else:
            p.on.discard(key)
            for k in list(p.on):
                b = self.add[k]
                if k in p.on and b.need and not p.on & set(b.need): self.choose(p, k, False)
            p.on |= {b.key for b in self.adds if b.essential}

    def level(self, parts, which):
        """NONE, RECOMMENDED or ALL for the partitions (installer.c choose_level)"""
        for p in parts:
            was, p.on = p.on, {a.key for a in self.adds if a.essential}
            for a in self.adds:
                if which == 'NONE' or which == 'RECOMMENDED' and not a.recommended: continue
                if a.key not in p.open or which == 'ALL' and a.key in was: self.choose(p, a.key, True)

    def lacks(self, p, key):
        """what is missing beside an addition for its use, None when nothing is (installer.c lacks)"""
        a, there = self.add[key], p.on | p.have | set(p.open)
        return a.lack if key in p.on | p.have and a.beside and not there & set(a.beside) else None

    def kb(self, p): return sum(self.add[k].kb for k in p.on - p.have)

    # the partitions
    @property
    def bare(self):
        """Mac volumes only: the drive gets no boot part"""
        return bool(self.parts) and all(p.contents == MAC for p in self.parts)

    @property
    def first(self): return layout.MAC_FIRST if self.bare else self.full

    def title(self, p):
        """a partition in the messages and in the map: its release, or its own name where more than one gets that release (installer.c part_title)"""
        if not p.workbench or any(q is not p and q.contents == p.contents for q in self.parts): return p.name
        return CD.SYSTEMS[p.contents][1]

    def lay(self, parts=None):
        """the partitions as layout.Part, in their order here"""
        out = []
        for p in self.parts if parts is None else parts:
            s = self.sources.get(p.contents)
            more = 2 * self.kb(p) if s else 0
            out.append(layout.Part(p.name, self.title(p), None if not p.workbench else (s.blocks if s else 0) // 2 * 2 + more, p.mb, p.contents == MAC, None if not s else s.cd * MB + more))
        return out

    def _sizes(self, rule):
        lay = self.lay()
        rule(lay)
        for p, l in zip(self.parts, lay): p.mb = l.mb

    def auto(self):
        """the sizes proposed, unless the user set one"""
        if not self.own and self.parts: self._sizes(lambda l: layout.propose(l, self.drive, self.first))

    def fit(self, last=None):
        if self.parts: self._sizes(lambda l: layout.fit(l, self.drive, self.first, l[self.parts.index(last)] if last in self.parts else None))
        self.own = True

    def whole(self):
        if self.parts: self._sizes(lambda l: layout.whole(l, self.drive, self.first))
        self.own = True

    def left(self): return layout.left(self.lay(), self.drive, self.first)

    def give_name(self, p, name):
        base, n = name[:MAC_NAME - 3 if p.contents == MAC else 27], 2
        p.name = base
        while any(q is not p and q.name.lower() == p.name.lower() for q in self.parts): p.name = '%s_%d' % (base, n); n += 1

    def set_contents(self, p, contents):
        p.contents, p.wish = contents, {}
        self.states(p)
        if not p.named: self.give_name(p, CD.SYSTEMS[contents][2] if p.workbench else contents)
        self.starter()

    def starter(self):
        """the boot partition: the one chosen, else the first Workbench partition"""
        if self.boot not in self.parts or not self.boot.workbench: self.boot = next((p for p in self.parts if p.workbench), None)
        return self.boot

    def can_add(self):
        """installer.c can_add: on a drive whose sizes are the user's what is unused, else a part of Work's"""
        if len(self.parts) + (2 if self.bare else 4) >= layout.MAPPED: return False
        if self.own: return self.left() >= layout.EMPTY_MB
        return layout.EMPTY_MB + sum(l.least for l in self.lay()) <= layout.room(self.drive, self.first)

    def new(self, contents=WORK, mb=None):
        p = Part(contents, mb if mb is not None else self.left() if self.own else layout.EMPTY_MB)
        self.parts.append(p)
        self.set_contents(p, contents)
        return p

    def drop(self, p):
        self.parts.remove(p)
        self.starter()

    def propose(self):
        """a Workbench partition with the first release, when there is one and it has room, and Work on the rest (installer.c propose)"""
        self.parts, self.own, self.boot = [], False, None
        for k in CD.SYSTEMS:
            if k in self.sources:
                p = self.new(k)
                if self.lay([p])[0].least + layout.EMPTY_MB > layout.room(self.drive, self.full): self.drop(p)
                break
        self.new()
        self.auto()

    def use(self, sources, adds):
        """other files for the same choice: the partitions stay; one whose release is another gets the choice at the start, and so does an addition that is new"""
        was = {k: (s.path, s.blocks) for k, s in self.sources.items()}
        old, had = {k for k, a in self.add.items() if not a.missing}, bool(self.adds)
        self.sources, self.adds = {s.key: s for s in sources}, list(adds)
        self.add = {a.key: a for a in self.adds}
        for p in self.parts:
            p.wish.update({k: k in p.on for k in old})
            self.states(p)
            s = self.sources.get(p.contents)
            if not s or not had: continue
            if was.get(p.contents, (s.path, s.blocks)) != (s.path, s.blocks): p.wish = {}; continue
            start, p.on = p.on, {a.key for a in self.adds if a.essential}
            for k in self.add:
                if p.wish.get(k, k in start): self.choose(p, k, True)

    def order(self):
        """the partitions as they lie on the drive: the boot partition first (installer.c order)"""
        b = self.starter()
        return ([b] if b else []) + [p for p in self.parts if p is not b]

    def wrong(self, sel=None):
        """[what is wrong with each partition, or None] (installer.c wrong); sel: the one that has the message when all together are too large"""
        lay, out = self.lay(), []
        if not lay: return out
        sizes = [('at least %d MB' % l.least) if l.mb < l.least else None for l in lay]
        for p, size in zip(self.parts, sizes): out.append(self.name_wrong(p) or size)
        all_ = layout.wrong(lay, self.drive, self.first)[-1]
        at = self.parts.index(sel) if sel in self.parts else len(lay) - 1
        if self.left() < 0 and not out[at]: out[at] = all_ if sizes[-1] is None else 'no room for it' if sum(l.least for l in lay) > layout.room(self.drive, self.first) else '%d MB too much' % -self.left()
        return out

    def name_wrong(self, p):
        mac = p.contents == MAC
        if not p.name: return TEXT['noname']
        if ':' in p.name or '/' in p.name: return TEXT['badname']
        if len(p.name) > (MAC_NAME if mac else NAME_MAX): return TEXT['long'] % (MAC_NAME if mac else NAME_MAX)
        try:
            if min(p.name.encode('latin-1')) < 32: raise ValueError
            if mac: p.name.encode('mac_roman')
        except ValueError: return TEXT['badchar'] % ('Mac OS' if mac else 'AmigaOS')
        if any(q is not p and q.name.lower() == p.name.lower() for q in self.parts): return TEXT['twice']
        return None

    def problem(self):
        """the first thing that keeps the drive from being made, None when nothing does"""
        if not layout.LEAST_DRIVE <= self.drive <= layout.MOST_DRIVE and not self.fixed: return 'Not accepted: hard drive of %d MB (%d to %d MB are taken)' % (self.drive, layout.LEAST_DRIVE, layout.MOST_DRIVE)
        if self.drive < layout.LEAST_DRIVE: return 'Not accepted: hard drive of %d MB (smaller than %d MB)' % (self.drive, layout.LEAST_DRIVE)
        for p in self.parts:
            if p.workbench and p.contents not in self.sources: return 'Not given: %s for partition %d' % (CD.SYSTEMS[p.contents][1], self.parts.index(p) + 1)
        for i, (p, why) in enumerate(zip(self.parts, self.wrong())):
            if why: return 'Not accepted: partition %d, %s, %d MB (%s)' % (i + 1, p.name, p.mb, why)
        return None

    fixed = False                                  # the size is an attached hard drive's

    def arguments(self):
        """the choice as arguments of this program"""
        p = self.parts
        if not p: return ['--partitions', 'none']
        wb = [x for x in p if x.workbench]
        out = ['--partitions', ','.join(x.contents.lower() for x in p), '--sizes', ','.join('%d' % x.mb for x in p), '--names=' + '/'.join(x.name for x in p)]
        if wb: out += ['--extras', '/'.join(','.join(a.key for a in self.adds if a.key in x.on and not a.essential) or 'NONE' for x in wb), '--start', '%d' % (p.index(self.starter()) + 1)]
        return out


# ---- the drive
def mac_part(build, ks):
    """(bytes of the Mac part, MB before the first partition) from the Kickstart file ks, None: the AROS ROM"""
    with tempfile.TemporaryDirectory(prefix='mkdisk-') as d:
        if ks is None:
            ks = os.path.join(d, 'ks')
            with open(ks, 'wb') as f: f.write(A.kickstart(None)[0])
        try: img, lay = CD.mac_part(build, CD.boot_parts(build, ks))
        except OSError as e: raise Refused('Not read: %s (compiled part: %s)' % (e.filename, e.strerror))
    return img, -(-len(img) // (MB * layout.B))


def kickstart(path):
    """what the Kickstart at path is, refused when the port does not start it; None: the AROS ROM"""
    return A.kickstart(None)[1] if path is None else kickstarts.base(path, CD.KS_TAKEN, aros=True)[1]


def needs(plan):
    """the bytes that the image takes on the host's volume, to within a few MB: what is unused are holes"""
    return sum(l.files + 2 for l in plan.lay()) + plan.first << 20


def put_additions(vol, plan, p, spare):
    """the additions of partition p on its open volume, in the order of extras.py"""
    v = Backed(vol, spare)
    for a in plan.adds:
        if a.key not in p.on: continue
        try:
            with contextlib.redirect_stdout(io.StringIO()): a.row.install(v)
        except amivol.VolError as e: raise Refused('Not installed: %s on %s (%s)' % (a.title, p.name, e))
        except OSError as e: raise Refused('Not installed: %s on %s (%s: %s)' % (a.title, p.name, e.filename, e.strerror))
        print('Installed: %s' % a.title, flush=True)


def mac_writes(vol, name):
    """the mount entries of the Mac volumes take writes (installer.c mac_writes)"""
    done = 0
    for n in range(4):
        path = 'Devs/DOSDrivers/MAC%d' % n
        d = vol.read(path) if vol.exists(path) else b''
        if HFSFIRST in d: vol.replace(path, d.replace(HFSFIRST, HFSWRITE, 1)); done += 1
    if done < 4: print('Not set: writing to Mac volumes (%s)' % name)


def volumes(plan, order, spare, work):
    """the volume images of the partitions in work, in their order on the drive"""
    out, dated = [], next((plan.sources[p.contents].path for p in order if p.workbench), None)
    for i, (p, l) in enumerate(zip(order, plan.lay(order))):
        img = os.path.join(work, 'part%d.hdf' % i)
        out.append(img)
        print('Partition %d of %d: %s, %d MB' % (i + 1, len(order), p.name, p.mb), flush=True)
        if p.contents == MAC: layout.mac_volume(img, p.name, p.mb); continue
        if p.contents == WORK: amivol.empty(img, p.name, p.mb, dated); continue
        s = plan.sources[p.contents]
        print('%s: copied file by file' % s.title, flush=True)
        amivol.repack(s.path, img, p.name, p.mb, fixed_dates=True, ffs=True)
        with amivol.Volume(img, fixed_dates=True) as v:
            put_additions(v, plan, p, spare)
            if any(q.contents == MAC for q in plan.parts): mac_writes(v, p.name)
    return out


def build(plan, spare, out, ks=None, parts=BUILD, disk=None, files=()):
    """the drive of the plan as the image file out (compressed when its name says so), or on the attached hard drive disk (hostdrives.Drive), whose identifier the user has given;
    files: those that are read. Each source is a volume image (installed)"""
    if plan.problem(): raise Refused(plan.problem())
    order, work, beside = plan.order(), tempfile.mkdtemp(prefix='mkdisk-'), None
    try:
        mac, first = mac_part(parts, ks)
        if first != plan.full: raise Refused('Not completed: the Mac part (%d MB, %d expected)' % (first, plan.full))
        images = volumes(plan, order, spare, work)
        if out: beside = tempfile.mkdtemp(prefix='.mkdisk-', dir=os.path.dirname(out))      # the image takes its name when it is whole
        tmp = os.path.join(beside if out and not formats.packed(out) else work, 'image.hda')
        print('Image: written' if out else 'Hard drive: its blocks put together', flush=True)
        layout.write_drive(tmp, mac, plan.first, plan.lay(order), images, plan.drive, disk and disk.size // layout.B)
        for p in images: os.remove(p)
        if disk:
            import blockcopy
            with open(tmp, 'rb') as f: blockcopy.to_drive(disk, blockcopy.Stream(f), os.path.getsize(tmp), files, 'the installation', fit=False)
            return
        if formats.packed(out):
            print('Image: compressed (%s)' % formats.packed(out), flush=True)
            formats.pack(tmp, os.path.join(beside, 'packed'), out)
            tmp = os.path.join(beside, 'packed')
        os.replace(tmp, out)
    except amivol.VolError as e: raise Refused(str(e))
    except OSError as e: raise Refused('Not written: %s (%s)' % (e.filename or out or disk.identifier, e.strerror or e))
    finally:
        shutil.rmtree(work, ignore_errors=True)
        if beside: shutil.rmtree(beside, ignore_errors=True)


# ---- the command
def choice(a, plan):
    """the plan with the partitions of the arguments"""
    kinds = [] if (a.partitions or '').lower() == 'none' else [k for k in (a.partitions or '').lower().split(',') if k] or [k for k in CD.SYSTEMS if k in plan.sources][:1] + ['work']
    known = {**{k: k for k in CD.SYSTEMS}, 'work': WORK, 'mac': MAC}
    for k in kinds:
        if k not in known: raise Refused('Not known: partition %s (%s)' % (k, ', '.join(known)))
        if k in CD.SYSTEMS and k not in plan.sources: raise Refused('Not given: %s (%s)' % (option(k), CD.SYSTEMS[k][1]))
    for k in kinds: plan.new(known[k])
    names = a.names.split('/') if a.names else []
    sizes = a.sizes.split(',') if a.sizes else []
    for what, l in (('--names', names), ('--sizes', sizes)):
        if len(l) > len(plan.parts): raise Refused('Not accepted: %s (%d, and %d partitions)' % (what, len(l), len(plan.parts)))
    for p, n in zip(plan.parts, names):
        if n: p.name, p.named = n, True
    wb = [p for p in plan.parts if p.workbench]
    lists = (a.extras or 'NONE').split('/')
    if len(lists) not in (1, len(wb)): raise Refused('Not accepted: --extras (%d lists, and %d Workbench partitions)' % (len(lists), len(wb)))
    keys = {x.key.lower(): x.key for x in plan.adds}
    for p, l in zip(wb, lists * len(wb) if len(lists) == 1 else lists):
        plan.level([p], l.upper() if l.upper() in LEVELS else 'NONE')
        for k in [] if l.upper() in LEVELS else [k for k in l.split(',') if k]:
            if k.lower() not in keys: raise Refused('Not known: addition %s (%s)' % (k, ', '.join(keys.values())))
            x = plan.add[keys[k.lower()]]
            if x.missing: raise Refused('Not available: %s (%s)' % (x.title, x.missing))
            plan.choose(p, x.key, True)
    if a.start is not None:
        if not 1 <= a.start <= len(plan.parts) or not plan.parts[a.start - 1].workbench: raise Refused('Not accepted: --start %d (no Workbench partition has this number)' % a.start)
        plan.boot = plan.parts[a.start - 1]
    plan.auto()
    given = [int(s) if s.strip().isdigit() else None for s in sizes]
    if any(g is None and s.strip() for g, s in zip(given, sizes)): raise Refused('Not accepted: --sizes %s (MB, divided by commas)' % a.sizes)
    if any(g is not None for g in given):
        for p, g in zip(plan.parts, given):
            if g is not None: p.mb = g
        plan.own = True
    return plan


def said(plan):
    """the drive as lines"""
    lines = ['Hard drive: %d MB, %d MB of them the Mac part, %d MB unused' % (plan.drive, plan.first, plan.left())]
    for i, p in enumerate(plan.order()):
        lines.append('  %d %s: %s, %d MB%s' % (i + 1, p.name, CD.SYSTEMS[p.contents][1] if p.workbench else p.contents, p.mb, '' if not p.workbench else ', additions: ' + (', '.join(a.title for a in plan.adds if a.key in p.on) or 'none')))
    lines.append('Boot partition: %s' % plan.boot.name if plan.boot else NO_BOOT if plan.bare else NO_WORKBENCH)
    return lines


def command():
    ap = argparse.ArgumentParser(description='Installs AmigaOS on a hard drive image, or on a hard drive attached to this computer.')
    ap.add_argument('--to', help='the image file, or a drawer for %s; .gz, .zip, .xz: compressed' % A.DEFAULT_NAME)
    ap.add_argument('--disk', help='an attached hard drive instead (disk5; blockcopy.py --list)')
    ap.add_argument('--identifier', default='', help='with --disk: its identifier, letter for letter')
    ap.add_argument('--entry', type=int, help='with --disk: its number in the I/O registry when it was chosen')
    ap.add_argument('--adfs', help='drawer of the ADF files of %s, known by their volume names' % CD.SYSTEMS[CD.INSTALL_FROM[0]][1])
    for k in CD.SYSTEMS: ap.add_argument('--' + k, help='%s volume image' % CD.SYSTEMS[k][1])
    ap.add_argument('--size', type=int, metavar='MB', help='the size of the hard drive in the image file (default %d)' % A.DRIVE_MB)
    ap.add_argument('--partitions', help='%s, work, mac, divided by commas, or none' % ', '.join(CD.SYSTEMS))
    ap.add_argument('--sizes', help='their MB, divided by commas')
    ap.add_argument('--names', help='their names, divided by "/"')
    ap.add_argument('--extras', help='additions, divided by commas, or ALL, RECOMMENDED, NONE; a list for each Workbench partition, divided by "/"')
    ap.add_argument('--start', type=int, metavar='N', help='the number of the boot partition')
    ap.add_argument('--ks', help='Kickstart 3.1; without it the AROS ROM')
    ap.add_argument('--p96', help='Picasso96 2.0: its LhA archive or a drawer of its files')
    ap.add_argument('--archives', help='drawer of the archives: %s' % ', '.join(n for _, n in CD.ARCHIVES))
    ap.add_argument('--kickstarts', nargs='+', default=[], metavar='FILE', help='Kickstart files for DEVS:Kickstarts, an addition: ROM images, .RTB files, rom.key, drawers or LhA archives of them')
    ap.add_argument('--unknown-kickstarts', action='store_true', help='Kickstarts of --kickstarts that are not known are taken too')
    ap.add_argument('--wb31-pre', help='pre-install image of tools/wb31_hdf_prep.py (.gz), read with --adfs')
    ap.add_argument('--format', choices=formats.ENDINGS, default='.hda', help="the ending of the image's name in a drawer (default %(default)s)")
    ap.add_argument('--scsi-id', type=int, choices=A.SCSI_IDS, default=A.BOOT_ID, help="the SCSI ID in the image's name in a drawer (default %(default)s)")
    ap.add_argument('--build', default=BUILD, help='the compiled parts (default %(default)s)')
    ap.add_argument('--make-parts', action='store_true', help='make RELEASE=1 cdparts first, where the compiler is')
    a = ap.parse_args()
    if bool(a.to) == bool(a.disk): ap.error('--to or --disk')
    if a.disk and a.size: ap.error('--size: the hard drive has its own')
    given = {k: getattr(a, k) for k in CD.SYSTEMS if getattr(a, k)}
    disks = CD.INSTALL_FROM[0]                     # the release that --adfs has the disks of
    if a.adfs and disks in given: ap.error(option(disks))
    if a.adfs: given = {disks: a.adfs, **given}
    files = [p for p in [a.ks, a.p96, a.archives, *given.values(), *a.kickstarts] if p]
    disk = out = None
    if a.disk:
        disk = hostdrives.find(hostdrives.read_machine(), a.disk, files, a.entry)
        hostdrives.confirmed(disk, a.identifier)
        if disk.block != layout.B: raise Refused('Not written: %s (blocks of %d bytes, not %d)' % (disk.identifier, disk.block, layout.B))
    else:
        out = A.target(a.to, a.scsi_id, a.format)
        hosttool.not_an_input(out, files)
    ks = kickstart(a.ks)
    p96 = CD.picasso96(a.p96) if a.p96 else None
    kicks = kickstarts.collect(a.kickstarts, a.unknown_kickstarts)
    kickstarts.report(kicks)
    if a.make_parts: hosttool.make_parts('cdparts', a.build)
    for n in CD.PART_FILES:
        if not os.path.isfile(os.path.join(a.build, n)): raise Refused('Not found: %s (the compiled parts: make RELEASE=1 cdparts)' % os.path.join(a.build, n))
    cache = tempfile.mkdtemp(prefix='mkdisk-')
    try:
        sources = [read_source(k, given[k], a.wb31_pre) for k in CD.SYSTEMS if k in given]
        for s in sources: print('%s: %s' % (s.title, s.text), flush=True)
        print('Starts from: %s' % ks, flush=True)
        for i, s in enumerate(sources):
            if not os.path.isdir(s.path): continue
            print('%s: installed from its disks in %s' % (s.title, s.path), flush=True)
            sources[i] = installed(s, cache, a.build, a.wb31_pre)
        adds, spare = additions(template(sources), p96, a.archives, kicks, a.build) if sources else ([], [])
        plan = Plan(sources, adds, disk.size >> 20 if disk else a.size or A.DRIVE_MB, mac_part(a.build, a.ks)[1])
        plan.fixed = bool(disk)
        choice(a, plan)
        if plan.problem(): raise Refused(plan.problem())
        hosttool.room(out or os.path.join(tempfile.gettempdir(), 'x'), needs(plan))
        for l in said(plan): print(l, flush=True)
        build(plan, spare, out, a.ks, a.build, disk, files)
    finally: shutil.rmtree(cache, ignore_errors=True)
    if out:
        print('Image: %s, %d blocks (%d MB)' % (out, plan.drive * MB, plan.drive))
        if not plan.bare:
            for l in A.use(out): print(l)
    return 0


def main():
    import blockcopy
    return hosttool.run(lambda: blockcopy.in_words(command))


if __name__ == '__main__':
    sys.exit(main())
