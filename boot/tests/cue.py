#!/usr/bin/env python3
"""A cue sheet's audio tracks for the test's drive (tests/qemu-scsi-cd-audio.patch): cue.py <disc.cue> <list> [<iso>]
writes the list for scsi-cd's audio-tracks=<list>, one line "<start> <first> <end> <offset> <file>" per audio track,
and prints the data track's file, the drive's medium. A data track stored as 2352-byte sectors (MODE1/2352,
MODE2/2352) is written to <iso> as 2048-byte ones. Addresses are logical blocks, 75 a second; PREGAP is time that is in
no file, INDEX 00 a pregap that is in it. Files are BINARY (16-bit little endian) or WAVE (44100 Hz, 16-bit stereo)."""
import os, re, struct, sys

RAW = 2352


def msf(t):
    m, s, f = (int(x) for x in t.split(':'))
    return (m * 60 + s) * 75 + f


def wave(path):
    """(offset, bytes) of a WAV file's samples"""
    size = os.path.getsize(path)
    with open(path, 'rb') as f:
        h = f.read(12)
        if h[:4] != b'RIFF' or h[8:] != b'WAVE': sys.exit('Not a WAV file: ' + path)
        while True:
            k = f.read(8)
            if len(k) < 8: sys.exit('No samples: ' + path)
            n = struct.unpack('<I', k[4:])[0]
            if k[:4] == b'fmt ':
                form = f.read(16)
                if struct.unpack('<HHI', form[:8]) != (1, 2, 44100) or struct.unpack('<H', form[14:])[0] != 16:
                    sys.exit('Not 44100 Hz, 16-bit stereo: ' + path)
                f.seek(n + (n & 1) - 16, 1)
            elif k[:4] == b'data': return f.tell(), min(n, size - f.tell())
            else: f.seek(n + (n & 1), 1)


def tracks(cue):
    """[(number, kind, start, first, end, offset, file, bytes a sector)] of a cue sheet"""
    files, here = [], os.path.dirname(os.path.abspath(cue))
    with open(cue, encoding='latin-1') as f: text = f.read()
    for l in text.splitlines():
        w = l.split()
        if not w: continue
        if w[0] == 'FILE':
            m = re.match(r'\s*FILE\s+(?:"([^"]*)"|(\S+))\s+(\S+)', l)
            files.append((os.path.join(here, m.group(1) or m.group(2)), m.group(3), []))
        elif w[0] == 'TRACK': files[-1][2].append({'n': int(w[1]), 'kind': w[2], 'gap': 0, 'i': {}})
        elif w[0] == 'PREGAP': files[-1][2][-1]['gap'] = msf(w[1])
        elif w[0] == 'INDEX': files[-1][2][-1]['i'][int(w[1])] = msf(w[2])
    out, lba = [], 0                                    # lba: the disc's address of the file's next sector
    for path, form, trk in files:
        off, size = wave(path) if form == 'WAVE' else (0, os.path.getsize(path))
        for k, t in enumerate(trk):
            sec = int(t['kind'].split('/')[1]) if '/' in t['kind'] else RAW
            a = min(t['i'].values())                    # its first sector, counted in the file
            if k + 1 < len(trk): n = min(trk[k + 1]['i'].values()) - a
            else: n = (size + sec - 1) // sec if t['kind'] == 'AUDIO' else size // sec
            lba += t['gap']
            out.append((t['n'], t['kind'], lba + t['i'][1] - a, lba, lba + n, off, path, sec))
            lba += n; off += n * sec; size -= n * sec
    return out


def main(cue, lst, iso=None):
    t = tracks(cue)
    data = t[0]
    if data[1] == 'AUDIO': sys.exit('Not a data track: track 1')
    medium = data[6]
    if data[7] != 2048:
        if not iso: sys.exit('Sectors of %d bytes: name the file for the data track' % data[7])
        skip = 16 if data[1].startswith('MODE1') else 24        # sync and header; MODE2 form 1: the subheader too
        with open(medium, 'rb') as f, open(iso, 'wb') as o:
            f.seek(data[5])
            for _ in range(data[4] - data[3]): o.write(f.read(RAW)[skip:skip + 2048])
        medium = iso
    with open(lst, 'w', encoding='latin-1') as f:
        for x in t[1:]:
            if x[1] == 'AUDIO': f.write('%d %d %d %d %s\n' % x[2:7])
    return medium


if __name__ == '__main__':
    if len(sys.argv) not in (3, 4): sys.exit(__doc__)
    print(main(*sys.argv[1:]))
