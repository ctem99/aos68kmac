#!/usr/bin/env python3
"""mkdisk.py: the installation on the host: a hard drive that starts without the installer's run on the Mac, equal to one that the installer of the
install CD made (amiga/installer.c; docs/install.md "Installer"): the Mac part, then any number of partitions, each a volume image that the user gives,
Work or Mac, empty for data, or not formatted, and on each volume with a startup its choice of the additions (the CD's extras: extras.py), which the window calls
Compatibility. It goes into an image file or onto a hard drive attached to this computer. What an image holds is read from it; none is refused for its
release, and no release is known here by name.

usage: python3 -I mkdisk.py (--to IMAGE | --disk DISK --identifier TEXT)
                 [--volume IMAGE | --work | --mac | --unformatted]... [--none] [--media IMAGE...]
                 [--size MB] [--sizes LIST] [--names NAME/NAME...] [--extras LIST[/LIST...]] [--start N]
                 [--ks ROM] [--p96 ARCHIVE_OR_DRAWER] [--archives DRAWER] [--kickstarts FILE...]
                 [--replace] [--format ENDING] [--scsi-id ID] [--build out/release] [--make-parts]

  --volume, --work, --mac, --unformatted   the partitions in the order of their numbers, each as often as wanted: a volume image, copied file by file; an empty
                AmigaDOS volume; an empty HFS volume; a partition that AmigaOS asks to be formatted. Without one: a Work partition. --none: no partition
  --sizes       their MB, divided by commas; an empty place or left out: the installer's proposal (twice the files plus 100 MB, the empty ones the rest)
  --names       the names of the volumes, divided by "/"; an empty place: the image's own, Work, Mac
  --extras      the additions of the volumes that have a startup (S/Startup-Sequence), by their names in extras.py, divided by commas, or ALL, RECOMMENDED
                (the choice at the start) or NONE, also when left out: the essential ones are always installed, and an addition brings the one it needs. One list is
                for each of these volumes; several, divided by "/", are for one each
  --start       the number of the boot partition; it becomes the first one of the drive. Default: the first volume with a startup
  --size        the MB of the hard drive in the image file (32 to 65536)
  --replace     replaces the image file when it exists; without it that one is not changed
  --media       floppy images and one CD image, of a system's own installer or any other (media.py): the drive gets the partition Floppies at its end, and
                the files that start them are made beside the image file. Without partitions given: the empty partitions Workbench and Work for the installer.
                One of these files that exists is replaced with --replace-media only
  --disk        the hard drive (disk5) instead of an image file: its size is the drive's. --identifier: hostdrives.py; blockcopy.py --list shows it.
                It is written block by block, read back and compared as blockcopy.py does, whose exit status 3 says that it is incomplete
  --ks          the Kickstart ROM image that the drive starts from (kickstarts.py base); without it the AROS ROM
  --p96, --archives, --kickstarts   what additions are made from; those whose files are missing are not among the ones that can be chosen

Python: read_image and additions say what is there; Plan holds the choice and its rules (the window ../aosmac/aos68kmac.py shows one); build makes the drive.
Differences from a drive that the installer made: the dates of volumes and of files that are made here (amivol.py fixed_dates: the image's own
last-change date, or that of the floppy and CD images' files), and the free blocks and the places of files, which the filesystem of the Mac chose there. Test: tests/run.py gui."""
import argparse, contextlib, io, os, shutil, struct, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import hosttool, layout                            # and the path of aosmac.py and formats.py
import amivol
import aosmac as A
import extras, formats, hostdrives, kickstarts, media
import mkcd as CD
import volumes
from hosttool import Refused
from layout import MAC, MB, WORK

BUILD = os.path.join(HERE, 'out', 'release')
AMIGA = os.path.join(HERE, 'out')                  # the programs without a release build (extras.py)
NAME_MAX, MAC_NAME = 30, 27                        # characters of a volume's name: AmigaDOS, HFS (installer.c)
VOLUME, NONE = 'Volume', 'Empty'                   # what a partition holds, beside WORK and MAC: a volume image; nothing, not formatted
# a drive without a volume that has a startup: with the Mac part the Kickstart starts, and with Mac volumes only nothing does
NO_WORKBENCH, NO_BOOT = 'No volume with a startup: AmigaOS boots from a floppy disk', 'Mac volumes only: the hard drive does not boot'
HFSFIRST, HFSWRITE = b'"HFSFIRST"', b'"HFSFIRST WRITE"'       # Control of the mount entries of the Mac volumes: installer.c mac_writes
LEVELS = ('NONE', 'RECOMMENDED', 'ALL')
# what a partition's size, name or contents can have wrong, as the installer says it (S_...)
TEXT = {
    'noname': 'no name', 'badname': '":" or "/" in the name', 'long': 'name longer than %d characters', 'badchar': 'character unknown to %s', 'twice': 'name used twice',
}


# ---- the volume images
class Image:
    """a volume image that a partition is made from: found (volumes.look), its volume's name, the blocks in use, the MB of the smallest volume for them (which the
    installer's proposal doubles), whether it has a startup and so gets additions, its S:User-Startup, has(path)"""

    def __init__(self, path):
        self.found = f = volumes.look(path)
        self.path, self.name, self.blocks, self.cd, self.boots, self.startup, self.text = path, f.name, f.used, f.mb, f.starts, f.user_startup, str(f)

    def has(self, path): return path.lower() in self.found.files


# ---- the additions
class Addition:
    """one of extras.rows with what the choice needs: KB on the volume; need, beside: keys; unless: [(text, reason)]; missing: why it cannot be had, or None; lacking: {path of
    a volume image: why it cannot be put on that one}"""

    def __init__(self, row, kb, missing=None, lacking=None):
        one = lambda word: [l[1:] for l in row.lines if l[0] == word]
        self.row, self.key, self.title, self.text, self.group, self.place, self.kb, self.missing = row, row.key, row.title, row.text, row.group, row.place, kb, missing
        self.essential, self.recommended = row.level == 'essential', row.level in ('essential', 'recommended')     # network and toolbox: seen on the SCSI bus only
        self.lacking, self.mark, self.unless = lacking or {}, one('Mark')[0][0], one('Unless')
        self.need = [k for l in one('Needs') for k in l]
        self.lack, self.beside = (lambda b: (b[0][0], list(b[0][1:])) if b else ('', []))(one('Beside'))


def additions(images, p96=None, archives=None, kicks=(), build=BUILD, amiga=AMIGA):
    """([Addition] in the order they are installed in, volumes.spares) for the files given and the images (Image) with a startup, each tried on each of them without a change to it; p96:
    Picasso96 2.0's files (mkcd.picasso96), else none of it; archives: a drawer, None: where the install scripts look, '': none of the additions made from
    them. An addition made of a compiled part that is not there yet has 0 KB"""
    images, hidden = [i for i in images if i.boots], []
    if not images: return [], []
    if archives == '': hidden.append('Not given: %s' % ', '.join(n for _, n in CD.ARCHIVES))
    try: CD.archives(archives) if not hidden else None
    except Refused as e:
        if archives: raise
        hidden.append(str(e))
    whole = all(os.path.isfile(os.path.join(build, n)) for n in CD.PART_FILES)
    rows, out, vols, spare = extras.rows(build, amiga, kicks, p96), [], [], volumes.spares([i.path for i in images])
    try:
        for i in images: vols.append(amivol.Volume(i.path, read_only=True))
        for r in rows:
            why, kbs, lacking = None, [], {}
            if r.key == 'Graphics' and not p96: why = 'Not given: Picasso96 2.0'
            elif hidden and r.key in ('AmiTCP', 'MIDI', 'DiskImages'): why = hidden[0]
            for i, v in zip(images, vols) if not why else ():
                try: kbs.append(r.kb(volumes.Backed(v, spare)))
                except amivol.VolError as e: lacking[i.path] = str(e)
                except OSError as e:
                    if whole: raise
            out.append(Addition(r, max(kbs, default=0), why, lacking))
        return out, spare
    except amivol.VolError as e: raise Refused('Not made: the additions (%s)' % e)
    except OSError as e: raise Refused('Not read: %s (the additions: %s)' % (e.filename, e.strerror))
    finally:
        for v in vols: v.close()


# ---- the choice: the rules of amiga/installer.c
class Part:
    """one partition: contents (VOLUME, WORK, MAC or NONE), the path of its volume image and the Image once it is read, the name of its volume, whether the user gave it,
    MB, the keys of the additions chosen, and those that are on the volume already (have) or not chosen at the start there, with the reason (open)"""

    def __init__(self, contents, mb=0, path=''):
        self.contents, self.path, self.image, self.name, self.named, self.mb = contents, path, None, '', False, mb
        self.on, self.have, self.open = set(), set(), {}
        self.lost = set()                          # additions that could not be had when the files were read last
        self.wish = {}                             # the choice for each addition that could be had once, for when its files are given again

    @property
    def volume(self): return self.contents == VOLUME

    @property
    def workbench(self):
        """it gets additions: a volume with a startup"""
        return bool(self.image and self.image.boots)


class Plan:
    """the hard drive that is to be made. drive: its MB; full: the MB before the first partition, with the whole Mac part; own: the user set a size, so none is proposed again"""

    def __init__(self, images=(), adds=(), drive=A.DRIVE_MB, full=27, given=None):
        self.images, self.adds, self.drive, self.full = {i.path: i for i in images}, list(adds), drive, full
        self.media = given or media.Media()        # floppy and CD images: the partition Floppies at the end of the drive
        self.parts, self.own, self.boot = [], False, None
        self.add = {a.key: a for a in self.adds}

    # the additions
    def states(self, p):
        """what is on the volume of p, and the choice at the start"""
        p.have, p.open, p.on = set(), {}, set()
        if not p.workbench: return
        p.have, p.lost = {a.key for a in self.adds if p.image.has(a.mark)}, {k for k in self.add if self.missing(p, k)}
        for a in self.adds:
            why = next((r for t, r in a.unless if t.lower() in p.image.startup.lower()), None)
            if why: p.open[a.key] = why
        self.level([p], 'RECOMMENDED')

    def missing(self, p, key):
        """why the addition cannot be put on the volume of p, or None"""
        a = self.add[key]
        return a.missing or p.image and a.lacking.get(p.image.path)

    def musts(self, p): return {a.key for a in self.adds if a.essential and p.workbench and not self.missing(p, a.key)}

    def choose(self, p, key, on):
        """an addition chosen brings what it needs, one no longer chosen takes away those that need it; the essential ones stay (installer.c choose)"""
        a = self.add[key]
        if on:
            if not p.workbench or self.missing(p, key): return
            p.on.add(key)
            if a.need and not p.on & set(a.need):
                self.choose(p, a.need[0], True)
                if not p.on & set(a.need): p.on.discard(key)
        else:
            p.on.discard(key)
            for k in list(p.on):
                b = self.add[k]
                if k in p.on and b.need and not p.on & set(b.need): self.choose(p, k, False)
            p.on |= self.musts(p)

    def level(self, parts, which):
        """NONE, RECOMMENDED or ALL for the partitions (installer.c choose_level)"""
        for p in parts:
            was, p.on = p.on, self.musts(p)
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

    def lay(self, parts=None):
        """the partitions as layout.Part, in their order here"""
        out = []
        for p in self.parts if parts is None else parts:
            i = p.image
            more = 2 * self.kb(p)
            out.append(layout.Part(p.name, p.name, None if not p.volume else (i.blocks if i else 0) // 2 * 2 + more, p.mb, p.contents == MAC, i and i.cd * MB + more))
        return out

    def _sizes(self, rule):
        lay = self.lay()
        rule(lay)
        for p, l in zip(self.parts, lay): p.mb = l.mb

    def auto(self):
        """the sizes proposed, unless the user set one"""
        if not self.own and self.parts: self._sizes(lambda l: layout.propose(l, self.space, self.first))

    def fit(self, last=None):
        if self.parts: self._sizes(lambda l: layout.fit(l, self.space, self.first, l[self.parts.index(last)] if last in self.parts else None))
        self.own = True

    def whole(self):
        if self.parts: self._sizes(lambda l: layout.whole(l, self.space, self.first))
        self.own = True

    def left(self): return layout.left(self.lay(), self.space, self.first)

    @property
    def space(self):
        """the MB of the drive that the partitions here have: all but those of Floppies"""
        return self.drive - self.media.mb

    def floppies(self):
        """the partition Floppies as a layout.Part, None without images that need it"""
        mb = self.media.mb
        return layout.Part(media.FLOPPIES, media.FLOPPIES, mb * MB, mb, full=True) if mb else None

    def give_name(self, p, name):
        base, n = name[:MAC_NAME - 3 if p.contents == MAC else 27], 2
        p.name = base
        while any(q is not p and q.name.lower() == p.name.lower() for q in self.parts): p.name = '%s_%d' % (base, n); n += 1

    def set_contents(self, p, contents, path=''):
        p.contents, p.path, p.wish = contents, path, {}
        p.image = self.images.get(path) if contents == VOLUME else None
        self.states(p)
        if not p.named: self.give_name(p, (p.image.name if p.image else os.path.splitext(os.path.basename(path))[0]) if p.volume else contents)
        self.starter()

    def starter(self):
        """the boot partition: the one chosen, else the first volume with a startup"""
        if self.boot not in self.parts or not self.boot.volume: self.boot = None
        return self.boot or next((p for p in self.parts if p.workbench), None)

    def can_add(self):
        """installer.c can_add: on a drive whose sizes are the user's what is unused, else a part of Work's"""
        if len(self.parts) + (2 if self.bare else 4) + bool(self.media.mb) >= layout.MAPPED: return False
        if self.own: return self.left() >= layout.EMPTY_MB
        return layout.EMPTY_MB + sum(l.least for l in self.lay()) <= layout.room(self.space, self.first)

    def new(self, contents=WORK, path='', mb=None):
        """a partition more; a volume image before the empty partitions at the end"""
        p, at = Part(contents, mb if mb is not None else self.left() if self.own else layout.EMPTY_MB), len(self.parts)
        while contents == VOLUME and at and not self.parts[at - 1].volume: at -= 1
        self.parts.insert(at, p)
        self.set_contents(p, contents, path)
        return p

    def drop(self, p):
        self.parts.remove(p)
        self.starter()

    def propose(self):
        """a Work partition on the whole drive, which the images given then take their room from (installer.c propose); with floppy or CD images
        the empty partition Workbench before it, for their installer"""
        self.parts, self.own, self.boot = [], False, None
        self.empties()
        self.auto()

    def empties(self):
        """the empty partitions that a drive without others gets"""
        if self.media: self.give_name(self.new(), A.WORKBENCH)
        self.new()

    def use(self, images, adds):
        """other files for the same choice: the partitions stay; one whose volume is another gets the choice at the start, and so does an addition that is new"""
        was = {k: i.blocks for k, i in self.images.items()}
        old, had = {k for k, a in self.add.items() if not a.missing}, bool(self.adds)
        self.images, self.adds = {i.path: i for i in images}, list(adds)
        self.add = {a.key: a for a in self.adds}
        for p in self.parts:
            before = p.image
            if p.workbench: p.wish.update({k: k in p.on for k in old if k not in p.lost})
            p.image = self.images.get(p.path) if p.volume else None
            if p.image and not p.named and (not before or before.name != p.image.name): self.give_name(p, p.image.name)
            self.states(p)
            if not p.workbench: continue
            if before and was.get(p.path) != p.image.blocks: p.wish = {}
            start, p.on = p.on, self.musts(p)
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
        all_ = layout.wrong(lay, self.space, self.first)[-1]
        at = self.parts.index(sel) if sel in self.parts else len(lay) - 1
        if self.left() < 0 and not out[at]: out[at] = all_ if sizes[-1] is None else 'no room for it' if sum(l.least for l in lay) > layout.room(self.space, self.first) else '%d MB too much' % -self.left()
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
        if self.media and self.bare: return 'Not accepted: floppy and CD images with Mac volumes only (the hard drive does not start)'
        for i, p in enumerate(self.parts):
            if p.volume and not p.image: return 'Not read: %s (volume image of partition %d)' % (p.path or 'no file', i + 1)
        for i, (p, why) in enumerate(zip(self.parts, self.wrong())):
            if why: return 'Not accepted: partition %d, %s, %d MB (%s)' % (i + 1, p.name, p.mb, why)
        return None

    fixed = False                                  # the size is an attached hard drive's

    def arguments(self):
        """the choice as arguments of this program"""
        p, out = self.parts, []
        if not p: return ['--none']
        for x in p: out += ['--volume', os.path.abspath(x.path)] if x.volume else [OPTIONS[x.contents]]
        out += ['--sizes', ','.join('%d' % x.mb for x in p), '--names=' + '/'.join(x.name for x in p)]
        wb = [x for x in p if x.workbench]
        if wb: out += ['--extras', '/'.join(','.join(a.key for a in self.adds if a.key in x.on and not a.essential) or 'NONE' for x in wb)]
        if self.starter(): out += ['--start', '%d' % (p.index(self.starter()) + 1)]
        if self.media: out += ['--media'] + [os.path.abspath(x) for x in self.media.paths]
        return out


OPTIONS = {WORK: '--work', MAC: '--mac', NONE: '--unformatted'}      # the contents without a file as arguments


# ---- the drive
def mac_part(build, ks):
    """(bytes of the Mac part, MB before the first partition) from the Kickstart file ks, None: the AROS ROM"""
    try: img, lay = CD.mac_part(build, CD.boot_parts(build, A.kickstart(ks)[0]))
    except OSError as e: raise Refused('Not read: %s (compiled part: %s)' % (e.filename, e.strerror))
    return img, -(-len(img) // (MB * layout.B))


def kickstart(path):
    """((version, revision), what it is) of the Kickstart at path, refused when the port does not start it; None: the AROS ROM"""
    data, name = A.kickstart(None) if path is None else kickstarts.base(path, aros=True)
    return kickstarts.version(data), name


def needs(plan):
    """the bytes that the image and the files beside it take on the host's volume, to within a few MB: what is unused are holes"""
    return (sum(l.files + 2 for l in plan.lay()) + plan.first << 20) + plan.media.beside


def put_additions(vol, plan, p, spare):
    """the additions of partition p on its open volume, in the order of extras.py"""
    v = volumes.Backed(vol, spare)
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


def filled(plan, order, spare, work, parts=BUILD):
    """the volume images of the partitions in work, in their order on the drive, then that of Floppies"""
    out, dated = [], next((p.path for p in order if p.volume), None) or (amivol.file_date(plan.media.files) if plan.media else None)
    for i, (p, l) in enumerate(zip(order, plan.lay(order))):
        img = os.path.join(work, 'part%d.hdf' % i)
        out.append(img if p.contents != NONE else None)
        print('Partition %d of %d: %s, %d MB' % (i + 1, len(order), p.name, p.mb), flush=True)
        if p.contents == MAC: layout.mac_volume(img, p.name, p.mb)
        elif p.contents == WORK: amivol.empty(img, p.name, p.mb, dated)
        if not p.volume: continue
        print('Volume: %s, copied file by file' % p.path, flush=True)
        amivol.repack(p.path, img, p.name, p.mb, fixed_dates=True, ffs=True)
        if not p.workbench: continue
        with amivol.Volume(img, fixed_dates=True) as v:
            put_additions(v, plan, p, spare)
            if any(q.contents == MAC for q in plan.parts): mac_writes(v, p.name)
    f = plan.floppies()
    if f:
        out.append(os.path.join(work, 'floppies.hdf'))
        print('Partition %s, %d MB' % (f.name, f.mb), flush=True)
        media.partition(plan.media.disks(os.path.join(parts, 'macfs')), os.path.join(parts, 'Floppy'), out[-1], f.name, f.mb, dated)
    return out


def build(plan, spare, out, ks=None, parts=BUILD, disk=None, files=(), replace=False):
    """the drive of the plan as the image file out (compressed when its name says so), or on the attached hard drive disk (hostdrives.Drive), whose identifier the user has given;
    files: those that are read; replace: the files beside out that exist. Returns the media.Placed of the floppy and CD images, made beside out"""
    if plan.problem(): raise Refused(plan.problem())
    order, work, beside = plan.order(), tempfile.mkdtemp(prefix='mkdisk-'), None
    try:
        mac, first = mac_part(parts, ks)
        if first != plan.full: raise Refused('Not completed: the Mac part (%d MB, %d expected)' % (first, plan.full))
        images = filled(plan, order, spare, work, parts)
        if out: beside = tempfile.mkdtemp(prefix='.mkdisk-', dir=os.path.dirname(out))      # the image takes its name when it is whole
        tmp = os.path.join(beside if out and not formats.packed(out) else work, 'image.hda')
        print('Image: written' if out else 'Hard drive: its blocks put together', flush=True)
        layout.write_drive(tmp, mac, plan.first, plan.lay(order) + [f for f in [plan.floppies()] if f], images, plan.drive, disk and disk.size // layout.B)
        for p in images:
            if p: os.remove(p)
        if disk:
            import blockcopy
            with open(tmp, 'rb') as f: blockcopy.to_drive(disk, blockcopy.Stream(f), os.path.getsize(tmp), files, 'the installation', fit=False)
            return media.Placed()
        if formats.packed(out):
            print('Image: compressed (%s)' % formats.packed(out), flush=True)
            formats.pack(tmp, os.path.join(beside, 'packed'), out)
            tmp = os.path.join(beside, 'packed')
        return media.place(plan.media, tmp, out, os.path.join(parts, 'macfs'), replace, files)
    except amivol.VolError as e: raise Refused(str(e))
    except OSError as e: raise Refused('Not written: %s (%s)' % (e.filename or out or disk.identifier, e.strerror or e))
    finally:
        shutil.rmtree(work, ignore_errors=True)
        if beside: shutil.rmtree(beside, ignore_errors=True)


# ---- the command
class Contents(argparse.Action):
    """--volume, --work, --mac and --unformatted in the order they are given"""
    KINDS = {'--volume': VOLUME, **{o: k for k, o in OPTIONS.items()}}

    def __call__(self, parser, space, value, option=None):
        space.partitions = (space.partitions or []) + [(self.KINDS[option], value or '')]


def choice(a, plan):
    """the plan with the partitions of the arguments"""
    for kind, path in a.partitions or []:
        plan.parts.append(Part(kind))
        plan.set_contents(plan.parts[-1], kind, path)
    if not a.partitions and not a.none: plan.empties()
    names = a.names.split('/') if a.names else []
    sizes = a.sizes.split(',') if a.sizes else []
    for what, l in (('--names', names), ('--sizes', sizes)):
        if len(l) > len(plan.parts): raise Refused('Not accepted: %s (%d given; partitions: %d)' % (what, len(l), len(plan.parts)))
    for p, n in zip(plan.parts, names):
        if n: p.name, p.named = n, True
    wb = [p for p in plan.parts if p.workbench]
    lists = (a.extras or 'NONE').split('/')
    if len(lists) not in (1, len(wb)) or a.extras and not wb: raise Refused('Not accepted: --extras (lists: %d; volumes with a startup: %d)' % (len(lists), len(wb)))
    keys = {x.key.lower(): x.key for x in plan.adds}
    for p, l in zip(wb, lists * len(wb) if len(lists) == 1 else lists):
        plan.level([p], l.upper() if l.upper() in LEVELS else 'NONE')
        for k in [] if l.upper() in LEVELS else [k for k in l.split(',') if k]:
            if k.lower() not in keys: raise Refused('Not known: addition %s (%s)' % (k, ', '.join(keys.values())))
            x = plan.add[keys[k.lower()]]
            if plan.missing(p, x.key): raise Refused('Not available: %s (%s)' % (x.title, plan.missing(p, x.key)))
            plan.choose(p, x.key, True)
    if a.start is not None:
        if not 1 <= a.start <= len(plan.parts) or not plan.parts[a.start - 1].volume: raise Refused('Not accepted: --start %d (no volume image has this number)' % a.start)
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
        lines.append('  %d %s: %s, %d MB%s' % (i + 1, p.name, p.path if p.volume else p.contents, p.mb, '' if not p.workbench else ', additions: ' + (', '.join(a.title for a in plan.adds if a.key in p.on) or 'none')))
        for a in plan.adds:
            if p.workbench and a.essential and a.key not in p.on: lines.append('     Not available: %s (%s)' % (a.title, plan.missing(p, a.key)))
    f = plan.floppies()
    if f: lines.append('  %d %s: %s, %d MB' % (len(plan.parts) + 1, f.name, plan.media.on_floppies(), f.mb))
    lines.append('Boot partition: %s' % plan.starter().name if plan.starter() else NO_BOOT if plan.bare else NO_WORKBENCH)
    return lines


def command():
    ap = argparse.ArgumentParser(description='Installs AmigaOS on a hard drive image, or on a hard drive attached to this computer.')
    ap.add_argument('--to', help='the image file, or a drawer for %s; .gz, .zip, .xz: compressed' % A.DEFAULT_NAME)
    ap.add_argument('--disk', help='an attached hard drive instead (disk5; blockcopy.py --list)')
    ap.add_argument('--identifier', default='', help='with --disk: its identifier, letter for letter')
    ap.add_argument('--entry', type=int, help='with --disk: its number in the I/O registry when it was chosen')
    ap.add_argument('--volume', dest='partitions', action=Contents, metavar='IMAGE', help='a partition from a volume image (FFS or OFS), copied file by file; in order with the next three')
    ap.add_argument('--work', dest='partitions', action=Contents, nargs=0, help='an empty AmigaDOS partition, for data')
    ap.add_argument('--mac', dest='partitions', action=Contents, nargs=0, help='an empty Mac partition (HFS)')
    ap.add_argument('--unformatted', dest='partitions', action=Contents, nargs=0, help='a partition without a volume, to be formatted on the Mac')
    ap.add_argument('--none', action='store_true', help='no partition (without this and the four above: a Work partition)')
    ap.add_argument('--media', nargs='+', default=[], metavar='IMAGE', help="floppy images and one CD image (media.py), of an AmigaOS installer or any other")
    ap.add_argument('--size', type=int, metavar='MB', help='the size of the hard drive in the image file (default %d)' % A.DRIVE_MB)
    ap.add_argument('--sizes', help='their MB, divided by commas')
    ap.add_argument('--names', help='their names, divided by "/"')
    ap.add_argument('--extras', help='additions, divided by commas, or ALL, RECOMMENDED, NONE; a list for each volume with a startup, divided by "/"')
    ap.add_argument('--start', type=int, metavar='N', help='the number of the boot partition')
    ap.add_argument('--ks', help='the Kickstart ROM image; without it the AROS ROM')
    ap.add_argument('--p96', help='Picasso96 2.0: its LhA archive or a drawer of its files')
    ap.add_argument('--archives', help='drawer of the archives: %s' % ', '.join(n for _, n in CD.ARCHIVES))
    ap.add_argument('--kickstarts', nargs='+', default=[], metavar='FILE', help='Kickstart files for DEVS:Kickstarts, an addition: ROM images, .RTB files, rom.key, drawers or LhA archives of them')
    ap.add_argument('--replace', action='store_true', help='replaces the image file when it exists')
    ap.add_argument('--format', choices=formats.ENDINGS, default='.hda', help="the ending of the image's name in a drawer (default %(default)s)")
    ap.add_argument('--replace-media', action='store_true', help='with --media: replaces the floppy disk and the CD that exist beside the image')
    ap.add_argument('--scsi-id', type=int, choices=A.SCSI_IDS, default=A.BOOT_ID, help="the SCSI ID in the image's name in a drawer (default %(default)s)")
    ap.add_argument('--build', default=BUILD, help='the compiled parts (default %(default)s)')
    ap.add_argument('--make-parts', action='store_true', help='make RELEASE=1 cdparts first, where the compiler is')
    a = ap.parse_args()
    if bool(a.to) == bool(a.disk): ap.error('--to or --disk')
    if a.disk and a.size: ap.error('--size: the hard drive has its own')
    if a.none and a.partitions: ap.error('--none or partitions')
    given = list(dict.fromkeys(p for k, p in a.partitions or () if k == VOLUME))
    taken = media.Media(a.media)
    files = [p for p in [a.ks, a.p96, a.archives, *given, *a.kickstarts, *taken.files] if p]
    if taken and a.disk: raise Refused('Not accepted: --media with --disk (the files that start the images are made beside an image file)')
    out = A.target(a.to, a.scsi_id, a.format) if a.to else None
    if taken and formats.packed(out): raise Refused('Not accepted: --media with %s (the hard drive that images start with is not compressed)' % out)
    for l in taken.lines(): print(l, flush=True)
    disk = None
    if a.disk:
        disk = hostdrives.find(hostdrives.read_machine(), a.disk, files, a.entry)
        hostdrives.confirmed(disk, a.identifier)
        if disk.block != layout.B: raise Refused('Not written: %s (blocks of %d bytes, not %d)' % (disk.identifier, disk.block, layout.B))
    else:
        hosttool.not_an_input(out, files)
        hosttool.free(out, a.replace)
        media.free(taken, out, a.replace_media, files)
    rom, ks = kickstart(a.ks)
    p96 = CD.picasso96(a.p96) if a.p96 else None
    kicks = kickstarts.collect(a.kickstarts)
    kickstarts.report(kicks)
    if a.make_parts: hosttool.make_parts('cdparts', a.build)
    for n in CD.PART_FILES:
        if not os.path.isfile(os.path.join(a.build, n)): raise Refused('Not found: %s (the compiled parts: make RELEASE=1 cdparts)' % os.path.join(a.build, n))
    images = [Image(p) for p in given]
    for i in images: print('\n'.join(['Volume: %s: %s' % (i.path, i.text)] + i.found.notes(rom)), flush=True)
    print('Starts from: %s' % ks, flush=True)
    adds, spare = additions(images, p96, a.archives, kicks, a.build)
    plan = Plan(images, adds, disk.size >> 20 if disk else a.size or A.DRIVE_MB, mac_part(a.build, a.ks)[1], taken)
    plan.fixed = bool(disk)
    choice(a, plan)
    if plan.problem(): raise Refused(plan.problem())
    hosttool.room(out or os.path.join(tempfile.gettempdir(), 'x'), needs(plan))
    for l in said(plan): print(l, flush=True)
    placed = build(plan, spare, out, a.ks, a.build, disk, files, a.replace_media)
    if out:
        print('Image: %s, %d blocks (%d MB)' % (out, plan.drive * MB, plan.drive))
        if not plan.bare:
            for l in A.use(out) + media.use(taken, placed, out): print(l)
    return 0


def main():
    import blockcopy
    return hosttool.run(lambda: blockcopy.in_words(command))


if __name__ == '__main__':
    sys.exit(main())
