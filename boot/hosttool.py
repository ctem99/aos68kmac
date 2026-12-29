"""hosttool.py: what the commands of the image tool, ../wrapper/wrapper.py, share. Its
window, ../wrapper/window.py, calls the same functions, so a file is taken, refused and named by one piece of code.
Standard library only; a volume image is opened through amivol.py (amitools) where a function needs one."""
import argparse, errno, os, re, shutil, signal, struct, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.append(os.path.join(os.path.dirname(HERE), 'wrapper'))          # lzh.py, the LhA reader
B = 512
HUNK_HEADER = b'\x00\x00\x03\xf3'
ICON_MAGIC = b'\xe3\x10'
CC = 'm68k-elf-gcc'                                # the Makefile's compiler


class Refused(Exception):
    """a file missing or not accepted, a step not done: the text is the message"""


def read(path, what):
    try:
        with open(path, 'rb') as f: return f.read()
    except OSError as e:
        raise Refused('Not read: %s (%s: %s)' % (path, what, e.strerror))


def version(data):
    """(major, minor) of a $VER string or a RomTag id string ("name 40.42 (18.2.94)"), else None"""
    m = re.search(rb'\$VER: \S+ (\d+)\.(\d+)', data) or re.search(rb'[\w.]+ (\d+)\.(\d+) \(\d+\.\d+\.\d+\)', data)
    return (int(m.group(1)), int(m.group(2))) if m else None


def rom_tag_version(data):
    """version of a library's or class's file: rt_Version of its RomTag (exec/resident.h: RTC_MATCHWORD $4AFC, rt_Version
    +11, rt_Type +12, NT_LIBRARY 9); 0 if there is none"""
    for i in range(0, len(data) - 25, 2):
        if data[i:i + 2] == b'\x4a\xfc' and data[i + 12] == 9: return data[i + 11]
    return 0


# ---- volume images
def volume_kind(path):
    """the DosType of the volume image at path, refused unless OFS or FFS (DOS\\0 to DOS\\7)"""
    try:
        size = os.path.getsize(path)
        with open(path, 'rb') as f: head = f.read(B)
    except OSError as e:
        raise Refused('Not read: %s (%s)' % (path, e.strerror))
    if size % B or size < 4 * B:
        raise Refused('Not accepted: %s (%d bytes, not whole 512-byte blocks of a volume)' % (path, size))
    if head[:4] == b'RDSK':
        raise Refused('Not accepted: %s (a hard disk image with a Rigid Disk Block; a volume image, one partition, '
                      'is taken)' % path)
    if head[:3] != b'DOS' or head[3] > 7:
        t = ('DosType %s\\%d' % (head[:3].decode('latin-1'), head[3]) if head[:3].isalpha()
             else 'no DosType: its first long is $%08X' % struct.unpack_from('>I', head)[0])
        raise Refused('Not accepted: %s (%s; an FFS or OFS volume, DOS\\0 to DOS\\7, is taken)' % (path, t))
    return 'FFS' if head[3] & 1 else 'OFS'


# ---- Picasso96 2.0
P96_RTG_MAJOR = 40          # rtg.library 40.3945 of Picasso96 2.0 (resources' Picasso96-2.0/_SOURCE.md)


def lha_files(path):
    """{path: data} of an LhA archive's files (../wrapper/lzh.py)"""
    import lzh
    try: return lzh.files(read(path, 'LhA archive'), os.path.basename(path))
    except lzh.LzhError as e: raise Refused(str(e))


def p96_files(path, names):
    """{name: data} of names (paths in the Picasso96Install drawer) from the archive or drawer at path; names
    are matched without regard to case, as AmigaDOS does"""
    entries = {}
    if os.path.isdir(path):
        for top, dirs, files in os.walk(path):
            dirs.sort()
            for f in sorted(files):
                full = os.path.join(top, f)
                entries[os.path.relpath(full, path).replace(os.sep, '/')] = full
        load = lambda key: read(entries[key], 'Picasso96 2.0')
    else:
        data = read(path, 'Picasso96 2.0')
        if len(data) < 22 or data[2:4] != b'-l' or data[6:7] != b'-':
            raise Refused('Not accepted: %s (neither the LhA archive nor a drawer of Picasso96 2.0)' % path)
        got = lha_files(path)
        entries = dict((k, k) for k in got)
        load = lambda key: got[key]
    low = {}
    for k in entries: low.setdefault(k.lower(), k)
    # the drawer the files lie in: the shortest prefix before Libs/Picasso96/rtg.library
    anchor = names[0].lower()
    tops = sorted((k[:len(k) - len(anchor)] for k in low if k == anchor or k.endswith('/' + anchor)), key=len)
    top = tops[0] if tops else ''
    out = {}
    for n in names:
        k = low.get((top + n).lower())
        if k is None:
            raise Refused('Not found: %s in %s (Picasso96 2.0: its Picasso96Install drawer has it)' % (n, path))
        out[n] = load(k)
        d = out[n]
        if n.endswith('.info'):
            if d[:2] != ICON_MAGIC: raise Refused('Not accepted: %s in %s (not a Workbench icon)' % (n, path))
        elif d[:4] != HUNK_HEADER:
            raise Refused('Not accepted: %s in %s (not an AmigaDOS load file)' % (n, path))
        if n.endswith('/rtg.library'):
            v = version(d)
            if not v or v[0] != P96_RTG_MAJOR:
                raise Refused('Not accepted: %s in %s (rtg.library %s; Picasso96 2.0 has rtg.library %d)'
                              % (n, path, '%d.%d' % v if v else 'without a version string', P96_RTG_MAJOR))
    return out


# ---- files the tools write
def room(path, need):
    """refuses when the drive of path (a file that is to be written) has less than need bytes free"""
    d = os.path.dirname(os.path.abspath(path))
    free = shutil.disk_usage(d).free
    if free < need: raise Refused('Not written: %s (%.0f MB needed, %.0f MB free)' % (path, need / (1 << 20), free / (1 << 20)))
    return free


def not_an_input(path, inputs):
    """refuses a file to be written that is one of the files read"""
    for p in inputs:
        if p and os.path.exists(path) and os.path.exists(p) and os.path.samefile(path, p):
            raise Refused('Not written: %s (it is one of the files the image is made from)' % path)


def free(path, replace=False):
    """refuses a file to be written that exists, unless it is to be replaced"""
    if not replace and os.path.lexists(path): raise Refused('Not written: %s (the file exists; --replace replaces it)' % path)


def give_names(files):
    """[(finished file, the name it gets)], on one volume: all get their names, or after an OSError none, and what had the names is there again. SIGTERM
    does not come between them. What is replaced goes with the drawer of the finished files"""
    was, undo = signal.signal(signal.SIGTERM, signal.SIG_IGN), []
    try:
        for i, (new, path) in enumerate(files):
            if os.path.isdir(path): raise IsADirectoryError(errno.EISDIR, os.strerror(errno.EISDIR), path)
            if i + 1 < len(files) and os.path.lexists(path):         # the last one is replaced in one step
                os.replace(path, new + '.replaced')
                undo.append((new + '.replaced', path))
                os.replace(new, path)
            else:
                os.replace(new, path)
                undo.append((None, path))
    except OSError:
        for old, path in reversed(undo): os.replace(old, path) if old else os.remove(path)
        raise
    finally: signal.signal(signal.SIGTERM, was)


def in_drawer(to, name):
    """the file that --to names: a drawer gets name"""
    if os.path.isdir(to): return os.path.abspath(os.path.join(to, name))
    if not os.path.isdir(os.path.dirname(os.path.abspath(to))):
        raise Refused('Not found: %s (the drawer of the image --to names)' % os.path.dirname(os.path.abspath(to)))
    return os.path.abspath(to)


# ---- the compiled parts
# The one list of them: wrapper.py, mkcd.py, mkdisk.py and mkimage.py take, ask for and tools/pack/pack.py packs what stands here.
# The modules that the cartridge loads from the disk beside the Early Startup Control, in the order of the module table (mkimage.py payload_part)
MODULES = ('drives.mod', 'folderfs/FolderFileSystem', 'macfs/MacFileSystem.boot', 'kickfile.mod', 'akiko.mod', 'chunky.mod', 'savestate.mod', 'chips.mod', 'pad.mod', 'diskcache.mod')
# what every image is made from ("make RELEASE=1 parts"): the boot disk's pieces and the port's files for the Amiga
PARTS = ('macdrv.bin', 'stage1.bin', 'stage2.bin', 'alloc.txt', 'cart.bin', 'bootmenu.mod', 'hwtest/hwtest.img') + MODULES + (
    'ShutDown', 'Floppy', 'LoadRecords', 'p96/Mac.card', 'macfs/MacFileSystem', 'macfs/MacFileSystem.hfsplus', 'macfs/MacFileSystem.iso',
    'macprog/NoMacProgram')
# further ("make RELEASE=1 cdparts"): the installer's programs, and what the additions are made from: extras.py says which one is not there when a part of it is missing
CD_PARTS = ('Install', 'InstallExtras')
EXTRAS = ('toolboxfs/ToolboxFileSystem', 'MacChipset', 'cd32/cd.device', 'cd32/freeanim.library', 'net/macether.device', 'net/daynaport.device', 'net/dhcpc', 'net/httpget',
          'macfloppy/macfloppy.device', 'macfloppy/EjectFloppy', 'net/macppp.device', 'net/MacPPP', 'MacSerial',
          'ahi/macsound.audio', 'ahi/MACSOUND', 'macfs/MacFileSystem.hfspluswrite', 'macprog/OpenMacProgram', 'macprog/MacProgramNames',
          'macprog/MacintoshCompatibility', 'macprog/MacintoshCompatibility.info')
BENCH = ('hwp/HWProbe', 'cdtest', 'macmidi')       # these beside the release build's drawer: one build for both


def lacking(build, names):
    """the path of the first of the parts names that is not in the drawer build; None: all are there"""
    return next((p for p in (os.path.join(build, n) for n in names) if not os.path.isfile(p)), None)


def need_parts(build, names, target):
    p = lacking(build, names)
    if p: raise Refused('Not found: %s (the compiled parts: make RELEASE=1 %s)' % (p, target))


def make_parts(target, build):
    """"make RELEASE=1 <target>", which compiles what is missing or older than its sources, when build is the release build's
    drawer and the compiler is there; else the parts are taken as they are"""
    if not os.path.isfile(os.path.join(HERE, 'Makefile')) or os.path.realpath(build) != os.path.realpath(os.path.join(HERE, 'out', 'release')): return
    if not (shutil.which(CC) and shutil.which('make')):
        print('Compiled parts: %s as they are (no %s)' % (build, CC if shutil.which('make') else 'make'), flush=True)
        return
    print('Compiled parts: make RELEASE=1 %s' % target, flush=True)
    r = subprocess.run(['make', '-s', '-C', HERE, '-j%d' % (os.cpu_count() or 1), 'RELEASE=1', target], stdin=subprocess.DEVNULL,
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors='replace')
    if r.returncode: raise Refused('Not made: the compiled parts (make RELEASE=1 %s, exit %d: %s)' % (target, r.returncode, r.stdout.strip()[-800:]))


# ---- the volume images of a command line
def images_option(ap):
    """--hdf HDF [NAME], any number of times; --name=NAME: the name of the one before it, for a name that begins with "-" """
    class Name(argparse.Action):
        def __call__(self, parser, space, value, option=None):
            if not space.hdf or len(space.hdf[-1]) > 1: parser.error('--name %s: no --hdf without a name before it' % value)
            space.hdf[-1].append(value)
    ap.add_argument('--hdf', nargs='+', action='append', default=[], metavar=('HDF', 'NAME'), help="a volume image (FFS or OFS), and what it is called (default: the volume's own name); any number of times")
    ap.add_argument('--name', action=Name, help='the name of the --hdf before it, as --name=NAME when it begins with "-"')


def images_given(ap, a):
    """[(path, name or None)] of the options --hdf"""
    for g in a.hdf:
        if len(g) > 2: ap.error('--hdf %s: one volume image and its name' % ' '.join(g))
    return [(g[0], g[1] if len(g) > 1 else None) for g in a.hdf]


# ---- a tool's run
def run(work):
    """work() as a command: its exit status; a refusal is one line on the error output and status 1. SIGTERM, which the window sends to end
    a build, unwinds the run, so that every temporary file goes (the default action would leave them)"""
    def end(sig, frame):
        signal.signal(signal.SIGTERM, signal.SIG_IGN)
        raise SystemExit(128 + sig)
    signal.signal(signal.SIGTERM, end)
    try:
        return work()
    except Refused as e:
        sys.stdout.flush()
        print(str(e), file=sys.stderr)
        return 1
