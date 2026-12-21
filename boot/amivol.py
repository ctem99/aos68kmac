"""amivol.py: an AmigaOS volume image (OFS/FFS, or PFS3) opened once and written in this process through
amitools' Python modules (amitools 0.10: amitools.fs, amitools.icon), for the install scripts
(amiga/, p96/, cdfs/, monitor/, net/install.py and the others; extras.py). Each operation does what the xdftool or icontool
command of the same name does (amitools/tools/xdftool.py OpenCmd, ReadCmd, WriteCmd, DeleteCmd,
MakeDirCmd, ListCmd; amitools/tools/icontool.py --delete), without a program of its own.

amitools needs Python 3.11 or later (its Requires-Python); macOS's /usr/bin/python3 is 3.9 and has none.
A script started by an interpreter without amitools starts itself again, with the same arguments, under the
python of this host's amitools venv (/Volumes/osport/common/docs/Notes.md "Host": venv/ on x86_64,
venv-arm64/ on arm64); without that venv it stops and says what is missing."""
import os, platform, sys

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
    if os.path.abspath(sys.prefix) != VENV and os.path.exists(py):
        os.execv(py, [py, '-I', os.path.abspath(sys.argv[0])] + sys.argv[1:])
    sys.exit('Not found: amitools 0.10 for %s (Python %d.%d; amitools needs 3.11 or later), nor the venv %s'
             % (sys.executable, sys.version_info[0], sys.version_info[1], VENV))


class VolError(Exception):
    pass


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
    return '%s' % e if isinstance(e, FSError) else '%s: %s' % (type(e).__name__, e)


class Volume:
    """the volume of an image file, open for writing (read_only: for reading) until close(); every write goes to the file at once
    (ADFSNode.flush), the bitmap at close(). fixed_dates: every date written is the volume's last-change date
    (see _stamp above), until close(); one such volume open at a time."""

    def __init__(self, image, fixed_dates=False, read_only=False):
        global _stamp
        self.vol = self.blkdev = None
        if not os.path.isfile(image): raise VolError('Not found: %s' % image)
        try:
            self.blkdev = BlkDevFactory().open(image, read_only=read_only)
            self.vol = open_volume(self.blkdev)
        except (FSError, IOError) as e:
            if self.blkdev: self.blkdev.close()
            raise VolError('Not an AmigaOS volume image: %s (%s)' % (image, _err(e)))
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

    def delete(self, path):
        """xdftool delete <path>: True when it was deleted, False when it could not be (missing)"""
        self._as_opened()
        try:
            self.vol.delete(FSString(path))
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

    @staticmethod
    def delete_tooltype(data, key):
        """icontool --delete KEY on a .info file's data: every form of the tool type removed; the data is
        returned unchanged when that changes nothing (icontool then does not write the file)"""
        icon = IconFile.from_bytes(bytes(data))
        before = icon.to_bytes()
        icon.tool_types.delete(key)
        new = icon.to_bytes()
        return bytes(data) if new == before or new == icon.original_bytes else new
