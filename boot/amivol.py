"""amivol.py: an AmigaOS volume image (OFS/FFS, or PFS3) opened once and written in this process through
amitools' Python modules (amitools 0.10: amitools.fs, amitools.icon), for the install scripts
(amiga/install.py, p96/install.py, cdfs/install.py). Each operation does what the xdftool or icontool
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
except ImportError:
    py = os.path.join(VENV, 'bin', 'python')
    if os.path.abspath(sys.prefix) != VENV and os.path.exists(py):
        os.execv(py, [py, '-I', os.path.abspath(sys.argv[0])] + sys.argv[1:])
    sys.exit('Not found: amitools 0.10 for %s (Python %d.%d; amitools needs 3.11 or later), nor the venv %s'
             % (sys.executable, sys.version_info[0], sys.version_info[1], VENV))


class VolError(Exception):
    pass


def _err(e):
    return '%s' % e if isinstance(e, FSError) else '%s: %s' % (type(e).__name__, e)


class Volume:
    """the volume of an image file, open for writing until close(); every write goes to the file at once
    (ADFSNode.flush), the bitmap at close()"""

    def __init__(self, image):
        if not os.path.isfile(image): raise VolError('Not found: %s' % image)
        try:
            self.blkdev = BlkDevFactory().open(image, read_only=False)
            self.vol = open_volume(self.blkdev)
        except (FSError, IOError) as e:
            raise VolError('Not an AmigaOS volume image: %s (%s)' % (image, _err(e)))
        self.image = image

    def close(self):
        if self.vol: self.vol.close()
        if self.blkdev: self.blkdev.close()
        self.vol = self.blkdev = None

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

    @staticmethod
    def delete_tooltype(data, key):
        """icontool --delete KEY on a .info file's data: every form of the tool type removed; the data is
        returned unchanged when that changes nothing (icontool then does not write the file)"""
        icon = IconFile.from_bytes(bytes(data))
        before = icon.to_bytes()
        icon.tool_types.delete(key)
        new = icon.to_bytes()
        return bytes(data) if new == before or new == icon.original_bytes else new
