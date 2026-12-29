#!/usr/bin/env python3
"""extras.py: the drawer Install/Extras of the install CD, one drawer per extra of the port, from the same build files
and by the same code as the host's install scripts: each script's install() writes to a Recorder, which keeps the files
in place of a volume. What depends on the system (an icon made from one of its own, a line of a startup file, a class
that may be newer there) is an action of the extra's file Extra, which the command InstallExtras (amiga/extras.c)
carries out on the Amiga; the Recorder checks that each such file is named by an action. Format: docs/install.md
"Extras". The Kickstart files of the user (kickstarts.py), when there are any, are one more extra.

Python: rows(build, amiga, kicks) are the extras, which mkdisk.py installs on a volume by their install functions;
drawers(build, amiga, spare, kicks) returns {path below Install: (data, protection bits)}, the command included; put(vol, ...)
writes them on an open amivol.Volume. spare: volumes.spares, the icons and the printer driver that an extra carries copies of for a system without them;
an extra whose file is not among them is left out. A Take whose first source is the path it makes needs none: its spare is the file that the
install function writes.
Usage: python3 -I extras.py work/wb.hdf [--build out/release] [--amiga DIR] [--template system.hdf]
puts SYS:Install with InstallExtras and Extras on a volume image (tests). --amiga: the directory of the programs that
have no release build (hwp/HWProbe, macmidi, cdtest; default out)"""
import argparse, contextlib, importlib.util, io, os, sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import amivol, kickstarts, volumes

TAB = '\t'
MOST = 32                      # amiga/extras.c MAXEXTRA
PATHS = 6                      # of a line Files: amiga/extras.c MAXFIELD without the word and the reason
# the Startup-Sequence that the install scripts find while the drawers are made: what is added to it is the text of an action (EnvLine)
STARTUP = b'C:Copy ENVARC: RAM:ENV ALL\nC:Assign ENV: RAM:ENV\n'
# the extras as the installer's page Compatibility shows them: by group, in this order (the file Extra's lines Group and
# Level); network and toolbox: recommended where the SCSI bus has the BlueSCSI's network device, a BlueSCSI with its Toolbox
# on, else optional
GROUPS = (('Essentials', (('Tools', 'essential'), ('MacDisks', 'essential'), ('Monitor', 'essential'))),
          ('Workbench', (('Graphics', 'recommended'), ('DiskImages', 'recommended'), ('DiskImageGui', 'optional'), ('MacFloppy', 'recommended'), ('HFSPlusWrite', 'optional'),
                         ('HWProbe', 'recommended'))),
          ('Software', (('MacPrograms', 'recommended'), ('AHI', 'recommended'), ('CD32', 'optional'))),
          ('Connections', (('AmiTCP', 'recommended'), ('Ethernet', 'recommended'), ('WiFi', 'network'), ('SharedFolder', 'toolbox'), ('MIDI', 'optional'), ('Printer', 'optional'),
                           ('Modem', 'optional'), ('Serial', 'optional'), ('Kermit', 'optional'))))


# the extras that are not offered for AROS, and why. Seen under its build of 2026-12-28: MacChipset reads at $2F00203C, through structures of graphics.library that AROS has not
AROS = {'Monitor': 'sets the monitors of AmigaOS, which AROS has not', 'Graphics': 'AROS has a driver of its own for Picasso96 cards, p96gfx.hidd',
        'DiskImages': 'AROS has a diskimage.device of its own', 'DiskImageGui': 'AROS has a program of its own for it', 'CD32': 'AROS has cd.device and lowlevel.library in its ROM',
        'AHI': 'AROS has an AHI of its own', 'AmiTCP': 'AROS has a TCP/IP stack of its own, AROSTCP', 'Modem': 'set up for AmiTCP', 'MIDI': 'AROS has a camd.library of its own',
        'Kermit': 'its program shows nothing under AROS', 'Printer': 'a driver for the printer.device of AmigaOS', 'Serial': 'AROS has SER1: and serial preferences of its own'}


KICKS = ('Software', 'Kickstarts', 'recommended')      # the group, name and level of the extra with the user's Kickstart files


def script(*path):
    """an install script of the host as a module (most are called install.py)"""
    spec = importlib.util.spec_from_file_location('_'.join(path).replace('.py', ''), os.path.join(HERE, *path))
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m


class Files(dict):
    """the files a Recorder keeps, by path; called, as amivol.Volume.files is: the paths of the template too"""

    def __init__(self, template): super().__init__(); self.template = template
    def __call__(self): return list(dict.fromkeys([*self.template.files(), *self]))


class Recorder:
    """amivol.Volume's methods over a template (volumes.Blank) that is only read; keeps what an install() writes. there: files
    that the install() is to find besides the template's"""

    def __init__(self, template, there=()):
        self.template, self.there, self.image = template, {p.lower() for p in there}, 'the extras'
        self.files, self.dirs, self.bits, self.used = Files(template), [], {}, []

    def _key(self, path):
        return next((p for p in self.files if p.lower() == path.lower()), None)

    def exists(self, path):
        return bool(self._key(path) or path.lower() in self.there or path.lower() in [d.lower() for d in self.dirs]
                    or self.template.exists(path))

    def read(self, path):
        k = self._key(path)
        if k: return self.files[k]
        if path not in self.used: self.used.append(path)
        return self.template.read(path)

    def write(self, path, data):
        self.files[path] = bytes(data)

    def replace(self, path, data):
        self.write(self._key(path) or path, data)

    def delete(self, path):
        k = self._key(path)
        if k: del self.files[k]; self.bits.pop(k, None)
        return bool(k)

    def makedir(self, path):
        if path.lower() not in [d.lower() for d in self.dirs]: self.dirs.append(path)
        return True

    def protect(self, path, bits):
        self.bits[path] = bits

    def protection(self, path):
        return self.bits.get(path, 0)

    delete_tooltype = staticmethod(amivol.Volume.delete_tooltype)


def table(build, amiga, p96_files=None):
    """the extras in the order they are installed in: (key, title, text, install function, further lines of the file
    Extra). An action's path (its first field, and those that it names besides: "Version" also <path>.old) is a file that
    the host script makes from the system's own. p96_files: Picasso96 2.0's files {name: data}, else those of $P96_INSTALL"""
    b = lambda *p: os.path.join(build, *p)
    a = lambda *p: os.path.join(amiga, *p)
    serial, kermit = script('amiga', 'serial_install.py'), script('amiga', 'kermit_install.py')
    p96, mon, tools, probe, cdfs, di, cd32, net, midi, prn, tbfs, mfd, ahi, prog = (
        script(*p) for p in (('p96', 'install.py'), ('monitor', 'install.py'), ('amiga', 'install.py'), ('bench', 'hwprobe', 'install.py'),
                             ('cdfs', 'install.py'), ('diskimage', 'install.py'), ('cd32', 'install.py'), ('net', 'install.py'),
                             ('amiga', 'midi_install.py'), ('amiga', 'printer_prefs.py'), ('toolboxfs', 'install.py'),
                             ('macfloppy', 'install.py'), ('ahi', 'install.py'), ('macprog', 'install.py')))
    fast, pipe = tools.TEMPLATE, 'Devs/DOSDrivers/PIPE.info'
    mount = lambda *names: [('Take', 'Devs/DOSDrivers/%s.info' % n, 'Mount', pipe) for n in names]
    driver = 'Devs/Printers/ImagewriterII'
    no_stack = ('Beside', 'Missing: a TCP/IP stack, Internet (AmiTCP) or another', 'AmiTCP')
    return [
        ('Graphics', 'Macintosh Graphics', 'Picasso96 driver, up to 16 million colors',
         lambda v: p96.install(v, card=b('p96', 'Mac.card'), p96=p96_files and p96_files.get),
         [('Mark', 'Libs/Picasso96/Mac.card'),
          ('Version', 'Classes/DataTypes/picture.datatype', str(p96.PDT_OLD), str(p96.PDT_KEEP))]),
        ('Monitor', 'Macintosh Monitor Sizes', 'Chip set modes in the sizes of the Macintosh displays',
         lambda v: mon.install(v, b('MacChipset')),
         [('Mark', mon.NAME), ('Take', mon.NAME + '.info', 'Copy') + mon.ICONS]),
        ('Tools', 'Macintosh Tools', 'Shut Down, Floppy (disk images), program records',
         lambda v: tools.install(v, b('ShutDown'), b('Floppy'), b('LoadRecords')),
         [('Mark', 'C/ShutDown'), ('Take', 'Shut Down.info', 'Tool', fast), ('Take', 'Tools/Floppy.info', 'Tool', fast),
          ('EnvLine', tools.RECORDS_LINE)]),
        ('HWProbe', 'Hardware Check', 'HWProbe: hardware report, AmigaOS part of the Full Check',
         lambda v: probe.install(v, a('hwp', 'HWProbe')),
         [('Mark', 'C/HWProbe'), ('Line', probe.LINE)]),
        ('MacDisks', 'CD and Macintosh Volumes', 'Read access to CDs and Macintosh volumes',
         lambda v: cdfs.install(v, b('macfs', 'MacFileSystem')),
         [('Mark', 'L/MacFileSystem'), ('With', 'HFSPlusWrite'), ('Take', cdfs.OPENER, 'Copy', cdfs.OPENER)] + mount('CD0', 'MAC0', 'MAC1', 'MAC2', 'MAC3')),
        ('DiskImages', 'Disk Image Files', 'ADF, HDF and ISO files as drives',
         lambda v: di.install(v),
         [('Mark', 'Devs/diskimage.device'), ('Needs', 'MacDisks')] + mount('IDF0', 'ICD0')),
        ('DiskImageGui', 'Disk Image Window', 'Window for the drives of Disk Image Files',
         lambda v: di.install_gui(v),
         [('Mark', di.GUI), ('Needs', 'DiskImages')] + [('Take', p, 'Copy', p) for p in di.GUI_LIBS]
         + [('Files', 'Missing on the partition: ReAction or ClassAct classes') + di.CLASSES[i:i + PATHS]
            for i in range(0, len(di.CLASSES), PATHS)]),
        ('MacFloppy', 'Macintosh Floppy Drive', 'PC and Macintosh disks in the internal floppy drive',
         lambda v: mfd.install(v, build),
         [('Mark', 'Devs/macfloppy.device'), ('Needs', 'MacDisks'), ('Take', 'Tools/EjectFloppy.info', 'Tool', fast)] + mount('PCFD', 'MACFD')),
        ('HFSPlusWrite', 'Writing on HFS+ Volumes', 'Write access to HFS+ volumes; a backup is to be made first',
         lambda v: cdfs.install_hfsplus_write(v, b('macfs', 'MacFileSystem' + cdfs.WRITER)),
         [('Mark', 'L/MacFileSystem' + cdfs.WRITER), ('Needs', 'MacDisks')]),
        ('MacPrograms', 'Macintosh Software Support', 'Programs for the 68k Mac OS, with a Mac OS of the user',
         lambda v: prog.install(v, b('macprog')),
         [('Mark', prog.MARK), ('Needs', 'MacDisks'), ('Line', prog.LINE)] + mount('DOC0')),
        ('CD32', 'CD32 Disc Support', 'cd.device and a drawer for saved games',
         lambda v: cd32.install(v, lambda f: a(f) if f == 'cdtest' else b(f)),
         [('Mark', 'Devs/cd.device'), ('Drawer', cd32.NV_DRAWER, cd32.NV_LOCATION), ('Take', cd32.NV_LOCATION, 'Copy', cd32.NV_LOCATION)]),
        ('Ethernet', 'Ethernet', 'Network driver for the built-in Ethernet port',
         lambda v: net.install_driver(v, b('net'), 'macether.device'),
         [('Mark', 'Devs/Networks/macether.device'), no_stack]),
        ('WiFi', 'BlueSCSI Wi-Fi', 'Network driver for the Wi-Fi of a BlueSCSI',
         lambda v: net.install_driver(v, b('net')),
         [('Mark', 'Devs/Networks/daynaport.device'), no_stack]),
        ('AmiTCP', 'Internet (AmiTCP)', 'TCP/IP stack, started at boot',
         lambda v: net.install_amitcp(v, b('net')),
         [('Mark', 'AmiTCP/AmiTCP'), ('Beside', 'Missing: a network driver, Ethernet or BlueSCSI Wi-Fi', 'Ethernet', 'WiFi'),
          ('Unless', 'AmiTCP:', 'The partition has a TCP/IP stack (AmiTCP: in S:User-Startup)'),
          ('Unless', 'Miami:', 'The partition has a TCP/IP stack (Miami: in S:User-Startup)'),
          ('Block', net.MARK_B, net.MARK_E, 'AmiTCP:bin/startnet')]),
        ('MIDI', 'Macintosh MIDI Ports', 'MIDI interfaces on the serial ports',
         lambda v: midi.install(v, driver=a('macmidi')),
         [('Mark', 'Devs/Midi/macmidi')]),
        ('Printer', 'ImageWriter II', 'Printer driver, set up for the modem port',
         lambda v: prn.install(v),
         [('Mark', driver), ('Take', driver, 'Copy', 'Storage/Printers/ImagewriterII', driver)]),
        ('Modem', 'Internet by Modem', 'PPP or SLIP over a serial port, with dialling',
         lambda v: net.install_modem(v, b('net')),
         [('Mark', net.MODEM + 'MacPPP'), ('Take', net.MODEM[:-1] + '.info', 'Drawer', 'Storage/Printers.info'),
          ('Take', net.MODEM + 'MacPPP.info', 'Tool', fast), ('Take', net.MODEM + 'Settings.info', 'Text', fast), ('Take', net.MODEM + 'ReadMe.info', 'Text', fast),
          ('Take', net.MODEM + 'Settings', 'Copy', net.MODEM + 'Settings'), no_stack]),
        ('Serial', 'Serial Ports', 'Serial preferences in effect, SER1: for the printer port',
         lambda v: serial.install(v, b('MacSerial')),
         [('Mark', 'C/MacSerial'), ('Line', serial.LINE)] + mount('SER1')),
        ('Kermit', 'Kermit File Transfer', 'File transfer over a null-modem cable',
         lambda v: kermit.install(v),
         [('Mark', 'C/kermit')]),
        ('SharedFolder', 'BlueSCSI Shared Folder', 'Shared folder on the SD card of a BlueSCSI as volume SD0:',
         lambda v: tbfs.install(v, b('toolboxfs', 'ToolboxFileSystem')),
         [('Mark', 'L/ToolboxFileSystem')] + mount('SD0')),
        ('AHI', 'AHI Sound', 'AHI driver for the Macintosh sound output, mixed with Paula',
         lambda v: ahi.install(v, b('ahi')),
         [('Mark', 'Devs/AHI/macsound.audio')] + [('Take', p, 'Copy', p) for p in ahi.OWN]),
    ], net


ACTIONS = ('Take', 'Version', 'Line', 'Block', 'EnvLine', 'Drawer')


def kick_extra(kicks):
    """the row of table() for the user's Kickstart files, kicks: kickstarts.collect's items"""
    files = [i for i in kicks if i.name]
    return (KICKS[1], 'Kickstart Files', 'Kickstarts for WHDLoad in DEVS:Kickstarts', lambda v: kickstarts.install(v, files),
            [('Mark', '%s/%s' % (kickstarts.DRAWER, kickstarts.images(files)[0]))])


def rows(build, amiga, kicks=(), p96=None):
    """the extras in the order they are installed in, [Row]; kicks: the Kickstart files that are an extra of their own (kick_extra); p96: table"""
    entries, net = table(build, amiga, p96)
    shown = [(k, g, level) for g, ks in GROUPS for k, level in ks]
    if kickstarts.images(kicks):
        entries.append(kick_extra(kicks))
        shown.insert(max(i for i, s in enumerate(shown) if s[1] == KICKS[0]) + 1, (KICKS[1], KICKS[0], KICKS[2]))
    if sorted(k for k, _, _ in shown) != sorted(e[0] for e in entries): raise amivol.VolError('GROUPS does not have each extra once')
    group = {k: (g, i + 1, level) for i, (k, g, level) in enumerate(shown)}
    return [Row(*e, *group[e[0]], net) for e in entries]


class Row:
    """an extra: key, title, text, install function, further lines of the file Extra (table), its group, its place among all, its level"""

    def __init__(self, key, title, text, install, lines, group, place, level, net):
        self.key, self.title, self.text, self.install, self.lines, self.group, self.place, self.level, self.net = key, title, text, install, lines, group, place, level, net

    def kb(self, vol):
        """the KB that the extra takes on the open volume, which is not changed; amivol.VolError when it cannot be installed there"""
        v = Recorder(vol, ['L/MacFileSystem'] * any(l[0] == 'Needs' and 'MacDisks' in l[1:] for l in self.lines))
        v.image = vol.image
        with contextlib.redirect_stdout(io.StringIO()): self.install(v)
        return (sum((len(d) + 511) // 512 + 1 for d in v.files.values()) + 1) // 2

    def lacks(self, spare):
        """the file that the extra is made from and that is not among the spares, None when it can be made"""
        have = {p.lower() for group, _ in spare for p in group}
        return next((l[3] for l in self.lines if l[0] == 'Take' and l[3].lower() not in have and l[3] != l[1]), None)

    def drawer(self, spare):
        """({path below Extras/<key>: (data, protection bits)} without the file Extra, the empty drawers, KB on an FFS volume)"""
        template, key, out = volumes.Blank(spare, STARTUP), self.key, {}
        v = Recorder(template, ['L/MacFileSystem'])
        with contextlib.redirect_stdout(io.StringIO()): self.install(v)
        made, spare = set(), {}
        for l in self.lines:
            if l[0] == 'Take': made.add(l[1]); spare[l[3].rsplit('/', 1)[-1]] = v.files[l[1]] if l[3] == l[1] else template.read(l[3])
            elif l[0] == 'Version':
                made |= {l[1], l[1] + '.old'}
                spare[l[1].rsplit('/', 1)[-1]] = v.files[l[1]]
            elif l[0] in ('Line', 'Block'): made.add('S/User-Startup')
            elif l[0] == 'EnvLine': made.add('S/Startup-Sequence')
            if l[0] == 'Block': out['Block'] = (self.net.start_block().encode('latin-1'), 0)
        low = {m.lower() for m in made}
        # the old class is kept, and a startup line added, only where the template has none yet
        missing = {m for m in low - {p.lower() for p in v.files} if not m.startswith('s/') and not m.endswith('.old')}
        if missing: raise amivol.VolError('Extra %s: an action for files its script does not write: %s' % (key, ', '.join(sorted(missing))))
        own = {l[1].lower() for l in self.lines if l[0] == 'Drawer'}       # made by the action, not with Files
        missing = own - {d.lower() for d in v.dirs}
        if missing: raise amivol.VolError('Extra %s: an action for drawers its script does not make: %s' % (key, ', '.join(sorted(missing))))
        size = 0
        for p, data in v.files.items():
            if p.lower() in low: size += (len(data) + 511) // 512 + 1; continue
            if p.lower().startswith('s/'): raise amivol.VolError('Extra %s: its script writes %s, and no action does' % (key, p))
            out['Files/%s' % p] = (data, v.bits.get(p, 0))
            size += (len(data) + 511) // 512 + 1                  # its blocks and its header
        for n, data in spare.items(): out['Spare/%s' % n] = (data, 0)
        return out, ['Files/%s' % d for d in v.dirs if d.lower() not in own], (size + 1) // 2


def drawers(build, amiga, spare, kicks=()):
    """{path below Install: (data, protection bits)} and the empty drawers the extras make; see above. kicks: rows"""
    out, empty, keys = {}, [], []
    for r in rows(build, amiga, kicks):
        lack = r.lacks(spare)
        if lack:
            print('Not on the CD: %s (%s: on none of the volumes given)' % (r.title, lack), flush=True)
            continue
        files, dirs, kb = r.drawer(spare)
        at = 'Extras/%s/' % r.key
        out.update((at + p, f) for p, f in files.items())
        empty += [at + d for d in dirs]
        info = [('Title', r.title), ('Text', r.text), ('Group', r.group, str(r.place)), ('Level', r.level), ('Size', str(kb))] + r.lines
        out[at + 'Extra'] = (''.join(TAB.join(l) + '\n' for l in info).encode('latin-1'), 0)
        keys.append(r.key)
    if len(keys) > MOST: raise amivol.VolError('%d extras, and InstallExtras has room for %d' % (len(keys), MOST))
    out['Extras/List'] = (''.join(k + '\n' for k in keys).encode('latin-1'), 0)
    with open(os.path.join(build, 'InstallExtras'), 'rb') as f: out['InstallExtras'] = (f.read(), 0)
    return out, empty


def put(vol, files, empty, top='Install'):
    """the drawers on an open amivol.Volume, below top"""
    done = set()
    def make(path):
        parts = path.split('/')
        for i in range(1, len(parts) + 1):
            d = '/'.join(parts[:i])
            if d.lower() not in done:
                if not vol.exists(d) and not vol.makedir(d): raise amivol.VolError('Not made: the drawer %s' % d)
                done.add(d.lower())
    for d in empty: make('%s/%s' % (top, d))
    for p, (data, bits) in sorted(files.items()):
        dst = '%s/%s' % (top, p)
        make(dst.rsplit('/', 1)[0])
        vol.delete(dst)
        vol.write(dst, data)
        if bits: vol.protect(dst, bits)


def main():
    ap = argparse.ArgumentParser(description='Puts InstallExtras and the extras on a volume image.')
    ap.add_argument('hdf')
    ap.add_argument('--build', default=os.path.join(HERE, 'out'))
    ap.add_argument('--amiga', default=os.path.join(HERE, 'out'))
    ap.add_argument('--template', help='a volume image whose icons and printer driver the extras carry copies of (default: the volume itself)')
    a = ap.parse_args()
    try:
        files, empty = drawers(a.build, a.amiga, volumes.spares([a.template or a.hdf]))
        with amivol.Volume(a.hdf) as vol: put(vol, files, empty)
    except (amivol.VolError, volumes.Refused) as e:
        sys.exit(str(e))
    except OSError as e:
        sys.exit('Not read: %s (%s)' % (e.filename, e.strerror))
    print('%s: Install/InstallExtras and %d extras, %d KB' % (a.hdf, len([p for p in files if p.endswith('/Extra')]),
                                                               sum(len(d) for d, _ in files.values()) // 1024))


if __name__ == '__main__':
    main()
