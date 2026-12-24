"""amivol.py: an AmigaOS volume image (OFS/FFS, or PFS3) opened once and written in this process through
amitools' Python modules (amitools 0.10: amitools.fs, amitools.icon), for the install scripts
(amiga/, p96/, cdfs/, monitor/, net/install.py and the others; extras.py). Each operation does what the xdftool or icontool
command of the same name does (amitools/tools/xdftool.py OpenCmd, ReadCmd, WriteCmd, DeleteCmd,
MakeDirCmd, ListCmd; amitools/tools/icontool.py --delete), without a program of its own.

amitools needs Python 3.11 or later (its Requires-Python); macOS's /usr/bin/python3 is 3.9 and has none.
A script started by an interpreter without amitools (never an executable of aos68kmac/freeze.py) starts itself again, with the same arguments, under the
python of this host's amitools venv (/Volumes/osport/common/docs/Notes.md "Host": venv/ on x86_64,
venv-arm64/ on arm64); without that venv it stops and says what is missing."""
import os, platform, struct, sys

VENV = '/Volumes/osport/common/venv' + ('-arm64' if platform.machine() == 'arm64' else '')  # this host's amitools
try:
    from amitools.fs.blkdev.BlkDevFactory import BlkDevFactory
    from amitools.fs.VolumeFactory import open_volume
    from amitools.fs.FSString import FSString
    from amitools.fs.FSError import FSError
    from amitools.icon import IconFile
    from amitools.fs.MetaInfo import MetaInfo
    from amitools.fs.RootMetaInfo import RootMetaInfo
    from amitools.fs.TimeStamp import TimeStamp
except ImportError:
    py = os.path.join(VENV, 'bin', 'python')
    if not getattr(sys, 'frozen', False) and os.path.abspath(sys.prefix) != VENV and os.path.exists(py):
        os.execv(py, [py, '-I', os.path.abspath(sys.argv[0])] + sys.argv[1:])
    sys.exit('Not found: amitools 0.10 for %s (Python %d.%d; amitools needs 3.11 or later), nor the venv %s'
             % (sys.executable, sys.version_info[0], sys.version_info[1], VENV))


class VolError(Exception):
    pass


DAMAGED = (IndexError, ValueError, struct.error)          # what amitools raises besides FSError where a block's fields hold no valid values


# Dates: amitools gives each file, drawer and the root block it writes the time of the run (MetaInfo and RootMetaInfo
# set_current_as_*_time: time.localtime). A Volume opened with fixed_dates gives them its own last-change date instead
# (the root block's disk-altered date as opened, AmigaDOS days, minutes and ticks as stored), so the same volume and
# files give the same bytes on every run, in every time zone.
_stamp = None


def _fixed(orig, setter):
    def f(self):
        if _stamp is None: return orig(self)
        getattr(self, setter)(TimeStamp(*_stamp))
    return f


MetaInfo.set_current_as_mod_time = _fixed(MetaInfo.set_current_as_mod_time, 'set_mod_ts')
RootMetaInfo.set_current_as_create_time = _fixed(RootMetaInfo.set_current_as_create_time, 'set_create_ts')
RootMetaInfo.set_current_as_disk_time = _fixed(RootMetaInfo.set_current_as_disk_time, 'set_disk_ts')
RootMetaInfo.set_current_as_mod_time = _fixed(RootMetaInfo.set_current_as_mod_time, 'set_mod_ts')


def _err(e):
    """the reason in words: amitools' own, the system's, or that the blocks are damaged"""
    return 'damaged' if isinstance(e, DAMAGED) else getattr(e, 'strerror', None) or str(e)


class Slice:
    """a run of bytes of a file, read as a file of its own"""

    def __init__(self, path, start, size): self.f, self.start, self.size, self.at = open(path, 'rb'), start, size, 0
    def seek(self, to, whence=0): self.at = to + (0, self.at, self.size)[whence]; return self.at
    def tell(self): return self.at
    def close(self): self.f.close()

    def read(self, n=-1):
        self.f.seek(self.start + self.at)
        d = self.f.read(max(0, self.size - self.at if n < 0 else min(n, self.size - self.at)))
        self.at += len(d)
        return d


class Volume:
    """the volume of an image file, open for writing (read_only: for reading) until close(); every write goes to the file at once
    (ADFSNode.flush), the bitmap at close(). fixed_dates: every date written is the volume's last-change date
    (see _stamp above), until close(); one such volume open at a time. at: (start, size) in bytes of the
    partition it lies in, in the image of a disk; such a volume is read only."""

    def __init__(self, image, fixed_dates=False, read_only=False, at=None):
        global _stamp
        self.vol = self.blkdev = None
        if not os.path.isfile(image): raise VolError('Not found: %s' % image)
        try:
            self.blkdev = BlkDevFactory().open(image, read_only=True, options={'type': 'hdf'}, fobj=Slice(image, *at)) if at else BlkDevFactory().open(image, read_only=read_only)
            self.vol = open_volume(self.blkdev)
        except (FSError, IOError) + DAMAGED as e:
            if self.blkdev: self.blkdev.close()
            raise VolError('Not accepted: %s (no AmigaOS volume: %s)' % (image, _err(e)))
        self.image = image
        self.fixed = fixed_dates
        if fixed_dates:
            ts = self.vol.get_meta_info().get_disk_ts()
            _stamp = (ts.days, ts.mins, ts.ticks)

    def close(self):
        global _stamp
        try:
            if self.vol: self.vol.close()
            if self.blkdev: self.blkdev.close()
        finally:
            self.vol = self.blkdev = None
            if self.fixed: _stamp = None

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()

    def _as_opened(self):
        """the search for free blocks starts where it starts on a fresh open (amitools fs/ADFSBitmap.py
        __init__: find_start_off, the bitmap long of the root block), as in each xdftool run; kept from the
        last allocation, it passes over the blocks a delete just freed, and the files land elsewhere"""
        bm = getattr(self.vol, 'bitmap', None)
        if bm is not None and hasattr(bm, 'find_start_off'):
            bm.find_start_off = (bm.root_blk.blk_num - bm.blkdev.reserved) // 32

    def _node(self, path):
        try:
            return self.vol.get_path_name(FSString(path))
        except FSError:
            return None

    def relabel(self, name):
        """xdftool relabel <name>"""
        self._as_opened()
        try: self.vol.relabel(FSString(name))
        except FSError as e: raise VolError('Not named: %s (%s)' % (name, _err(e)))

    def exists(self, path):
        """xdftool list <path> ending with 0"""
        return self._node(path) is not None

    def read(self, path):
        """a file's data (xdftool read); VolError when there is no such file"""
        node = self._node(path)
        if node is None or not node.is_file(): raise VolError('Not found: %s on %s' % (path, self.image))
        data = node.get_file_data()
        node.flush()
        return data

    def write(self, path, data):
        """a new file (xdftool write; a file of that name must not exist: delete() first)"""
        self._as_opened()
        try:
            self.vol.write_file(bytes(data), FSString(path))
        except (FSError, IOError) as e:
            raise VolError('Not written: %s (%s)' % (path, _err(e)))

    def delete(self, path, all=False):
        """xdftool delete <path> [all]: True when it was deleted, False when it could not be (missing); all: a drawer with what is in it"""
        self._as_opened()
        try:
            self.vol.delete(FSString(path), all=all)
            return True
        except FSError:
            return False

    def makedir(self, path):
        """xdftool makedir <path>: True when made, False when it could not be (it exists, no parent)"""
        self._as_opened()
        try:
            self.vol.create_dir(FSString(path))
            return True
        except FSError:
            return False

    def rename(self, path, new):
        """xdftool rename <path> <new>: a file or drawer under another name or in another drawer; its date, protection bits
        and comment stay"""
        self._as_opened()
        try:
            self.vol.rename(FSString(path), FSString(new))
        except FSError as e:
            raise VolError('Not renamed: %s (%s)' % (path, _err(e)))

    def protection(self, path):
        """the protection bits of a file or drawer (dos/dos.h FIBB_*), None when there is none of that name"""
        node = self._node(path)
        return None if node is None else node.get_meta_info().get_protect()

    def protect(self, path, bits):
        """xdftool protect <path>, the bits as a number (FIBF_SCRIPT 64)"""
        node = self._node(path)
        if node is None: raise VolError('Not found: %s on %s' % (path, self.image))
        node.change_protect(bits)

    def replace(self, path, data):
        """the file's contents changed, its protection bits kept; a new file when there is none"""
        bits = self.protection(path)
        self.delete(path)
        self.write(path, data)
        if bits: self.protect(path, bits)

    def files(self):
        """the paths of the volume's files, no links"""
        out = []
        def walk(d, p):
            for e in d.get_entries():
                n = p + e.name.get_unicode_name()
                if e.is_dir(): walk(e, n + '/')
                elif e.is_file(): out.append(n)
        walk(self.vol.get_root_dir(), '')
        return out

    def names(self, drawer=''):
        """the names of the files and drawers in a drawer, by default the root; none when there is no such drawer"""
        d = self._node(drawer) if drawer else self.vol.get_root_dir()
        return [e.name.get_unicode_name() for e in d.get_entries()] if d is not None and (not drawer or d.is_dir()) else []

    def links(self):
        """the paths of its hard and soft links, which repack does not copy"""
        out = []
        def walk(d, p):
            for e in d.get_entries():
                n = p + e.name.get_unicode_name()
                if e.is_dir(): walk(e, n + '/')
                elif not e.is_file(): out.append(n)
        walk(self.vol.get_root_dir(), '')
        return out

    @staticmethod
    def delete_tooltype(data, key):
        """icontool --delete KEY on a .info file's data: every form of the tool type removed; the data is
        returned unchanged when that changes nothing (icontool then does not write the file)"""
        icon = IconFile.from_bytes(bytes(data))
        before = icon.to_bytes()
        icon.tool_types.delete(key)
        new = icon.to_bytes()
        return bytes(data) if new == before or new == icon.original_bytes else new


# ---- volumes made anew
ALIGN = 2048                   # blocks of a MB: a partition is a whole number of them (docs/install.md "Install CD")


def mbs(used):
    """the MB of the smallest volume for so many blocks in use: 1 % and 256 blocks more"""
    return (used + used // 100 + 256 + ALIGN - 1) // ALIGN


def repack(src, dst, name=None, mb=None, fixed_dates=False, ffs=False):
    """dst = the volume of src copied file by file into a volume of mb MB, by default mbs of its used blocks (whole MB: cylinders of 2048
    blocks for macscsi.device, at most 65535 of them for FFS); name relabels it; fixed_dates: Volume's; ffs: an FFS volume (DOS\\1)
    whatever src is. Returns the blocks of dst and the blocks in use."""
    from amitools.fs.Repacker import Repacker
    from amitools.fs.VolumeFactory import create_volume
    from amitools.fs import DosType
    hold = Volume(src, True, True) if fixed_dates else None
    try:
        r = Repacker(src)
        if not r.create_in(): raise VolError('Not read: %s (no AmigaDOS volume)' % src)
        used = r.in_volume.get_used_blocks()
        n = (mb or mbs(used)) * ALIGN
        r.create_out_blkdev(dst, options={'size': n * 512})
        if ffs:
            iv = r.in_volume
            r.out_volume = create_volume(r.out_blkdev, iv.get_volume_name(), meta_info=iv.get_meta_info(), dos_type=DosType.DOS_FFS)
        else: r.create_out_volume()
        r.repack()
        if name is not None: r.out_volume.relabel(FSString(name))
        r.out_volume.close(); r.out_blkdev.close()
        r.in_volume.close(); r.in_blkdev.close()
    except (FSError, IOError) + DAMAGED as e:
        raise VolError('Not copied: %s (%s)' % (src, _err(e)))
    finally:
        if hold: hold.close()
    if os.path.getsize(dst) != n * 512: raise VolError('Not copied: %s (%d bytes, not whole MB)' % (src, os.path.getsize(dst)))
    return n, used


def file_date(paths):
    """the date of the newest of these files, in UTC as (days, minutes, ticks): for a volume made beside them, so that the same files give the same bytes"""
    t = max(0, int(max(os.path.getmtime(p) for p in paths)) - 252460800)          # 1978-01-01
    return t // 86400, t % 86400 // 60, t % 60 * 50


def empty(dst, name, mb, dates_of=None):
    """dst = an empty FFS volume (DOS\\1) of mb MB; dates_of: a volume image whose last-change date it gets (Volume's fixed_dates), or the date itself,
    (days, minutes, ticks); None: the time of the run"""
    global _stamp
    from amitools.fs.VolumeFactory import create_volume
    from amitools.fs import DosType
    hold = Volume(dates_of, True, True) if isinstance(dates_of, str) else None
    if isinstance(dates_of, tuple): _stamp = dates_of
    try:
        dev = BlkDevFactory().create(dst, options={'size': mb * ALIGN * 512})
        vol = create_volume(dev, FSString(name), dos_type=DosType.DOS_FFS)
        vol.close(); dev.close()
    except (FSError, IOError) as e:
        raise VolError('Not formatted: %s (%s)' % (name, _err(e)))
    finally:
        if hold: hold.close()
        if isinstance(dates_of, tuple): _stamp = None


def floppy(dst, name, stamp=(0, 0, 0)):
    """dst = an empty FFS volume (DOS\\1) of 880 KB that boots, dated stamp: days, minutes and ticks"""
    global _stamp
    from amitools.fs.VolumeFactory import create_volume
    from amitools.fs import DosType
    import amitools.fs.block.BootBlock as boot
    _stamp = stamp
    try:
        dev = BlkDevFactory().create(dst, options={'size': 1760 * 512})
        vol = create_volume(dev, FSString(name), dos_type=DosType.DOS_FFS)
        vol.close()
        with open(os.path.join(os.path.dirname(boot.__file__), 'bootcode', 'boot2x3x.bin'), 'rb') as f: code = f.read()
        block = boot.BootBlock(dev)
        block.create(DosType.DOS_FFS, None, code)
        block.write()
        dev.close()
    except (FSError, IOError) as e:
        raise VolError('Not formatted: %s (%s)' % (name, _err(e)))
    finally: _stamp = None
