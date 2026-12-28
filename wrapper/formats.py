"""formats.py: the file formats of a disk image: raw (.hda, .img: the same bytes) and compressed (.gz, .zip, .xz), which the card
writers unpack. pack writes one, unpacked reads any of them as the raw bytes. The compressed files hold no date and no path, so the
same image gives the same file."""
import gzip, lzma, os, shutil, sys, zipfile, zlib

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(1, os.path.join(os.path.dirname(HERE), 'boot'))
from hosttool import Refused

RAW = ('.hda', '.img')
PACKED = ('.gz', '.zip', '.xz')
ENDINGS = RAW + tuple('.img' + p for p in PACKED)        # of the names the tool gives
CHUNK = 1 << 22
UNREADABLE = (EOFError, OSError, lzma.LZMAError, zipfile.BadZipFile, zlib.error)     # what a damaged compressed file raises when it is read
XZ_PRESET = 1                                             # an image is mostly free blocks: preset 6 made a volume of 350 MB 9 % smaller in 1.9 times the CPU time (one run, 2026-12-24)


def reason(e):
    """why a file cannot be read, in words: the system's, zipfile's for an encrypted file or a method that it does not know, else damaged"""
    return getattr(e, 'strerror', None) or (str(e) if isinstance(e, RuntimeError) else 'damaged')


def packed(path):
    """.gz, .zip or .xz when the name says that the image is compressed, else None"""
    e = os.path.splitext(path)[1].lower()
    return e if e in PACKED else None


def raw_name(path):
    """the file name of the image that a compressed file unpacks to"""
    n = os.path.splitext(os.path.basename(path))[0] if packed(path) else os.path.basename(path)
    return n if os.path.splitext(n)[1].lower() in RAW else n + '.img'


def pack(src, dst, name):
    """the raw image file src compressed as dst, in the format of name's ending"""
    with open(src, 'rb') as s: pack_stream(s, os.path.getsize(src), dst, name)


def pack_stream(s, size, dst, name):
    """the same from an open file with size bytes to come"""
    e = packed(name)
    with open(dst, 'wb') as d:
        if e == '.gz':
            with gzip.GzipFile(raw_name(name), 'wb', 6, d, mtime=0) as z: shutil.copyfileobj(s, z, CHUNK)
        elif e == '.xz':
            with lzma.LZMAFile(d, 'wb', preset=XZ_PRESET) as z: shutil.copyfileobj(s, z, CHUNK)
        elif e == '.zip':
            info = zipfile.ZipInfo(raw_name(name), (1980, 1, 1, 0, 0, 0))
            info.compress_type, info.external_attr = zipfile.ZIP_DEFLATED, 0o644 << 16
            info.file_size = size
            with zipfile.ZipFile(d, 'w') as z, z.open(info, 'w') as m: shutil.copyfileobj(s, m, CHUNK)
        else:
            shutil.copyfileobj(s, d, CHUNK)


def raw_size(path):
    """the bytes of the raw image in path; a compressed file is unpacked to count them"""
    e = packed(path)
    with unpacked(path) as f:
        try:
            if not e: return f.seek(0, 2)
            n = 0
            while True:
                d = f.read(CHUNK)
                if not d: return n
                n += len(d)
        except UNREADABLE as x: raise Refused('Not read: %s (%s)' % (path, reason(x)))


def unpacked(path):
    """an open binary file of the raw image in path"""
    e = packed(path)
    try:
        if e == '.gz': return gzip.open(path, 'rb')
        if e == '.xz': return lzma.open(path, 'rb')
        if e == '.zip':
            z = zipfile.ZipFile(path)
            names = [n for n in z.namelist() if not n.endswith('/')]
            if len(names) != 1: raise Refused('Not accepted: %s (%d files in it; a disk image is one)' % (path, len(names)))
            return z.open(names[0])
        return open(path, 'rb')
    except OSError as x: raise Refused('Not read: %s (%s)' % (path, reason(x)))
    except zipfile.BadZipFile: raise Refused('Not read: %s (no zip file)' % path)
    except RuntimeError as x: raise Refused('Not read: %s (%s)' % (path, x))      # encrypted, or a method that zipfile does not know
