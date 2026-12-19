#!/usr/bin/env python3
"""hfscat_test.py: drives/hfscat.h against an HFS volume made by hfsutils (make hfscat-test; part of the
suite's build). The volume (8 MB, 512-byte allocation blocks) gets
  - 30 drawers of 40 files each, written drawer by drawer, so the catalog file grows between the files'
    blocks: more than 3 extents, the further ones in the extents overflow file;
  - files of 16 KB in HDF until less than 200 KB are free, every second of the last 60 deleted, and
    HDF/big.hdf, 500 KB written into these holes: more than 3 extents as well.
out/hfscat_test (tests/hfscat_test.c, the host's cc) then finds every file by its path and reads it through
hcat_fork; sizes and CRC-32 equal the files written.
Usage: python3 -I tests/hfscat_test.py <hfscat_test binary>"""
import os, random, shutil, struct, subprocess, sys, tempfile, zlib


def main():
    if len(sys.argv) != 2: sys.exit(__doc__)
    tool = sys.argv[1]
    d = tempfile.mkdtemp(prefix='hfscat')
    env = dict(os.environ, HOME=d)
    img, src = os.path.join(d, 'frag.img'), os.path.join(d, 'src')
    os.mkdir(src)
    def h(*a):
        r = subprocess.run(list(a), env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        if r.returncode: sys.exit('Not completed: %s (%s)' % (' '.join(a[:3]), r.stdout.strip()))
    rnd = random.Random(7)
    want = {}
    def mk(path, size):
        p = os.path.join(src, os.path.basename(path))
        data = rnd.randbytes(size)
        with open(p, 'wb') as f: f.write(data)
        want[path] = (size, zlib.crc32(data))
        return p
    with open(img, 'wb') as f: f.truncate(8 << 20)
    h('hformat', '-l', 'Frag', img)
    h('hmount', img)
    def mdb():
        with open(img, 'rb') as f:
            f.seek(1024); return f.read(512)
    for b in range(30):
        h('hmkdir', ':D%02d' % b)
        h('hcopy', '-r', *[mk('D%02d/c%02d-%02d-a-long-file-name-here' % (b, b, i), 600) for i in range(40)], ':D%02d:' % b)
    h('hmkdir', ':HDF')
    ab = struct.unpack_from('>I', mdb(), 20)[0]
    n = 0
    while struct.unpack_from('>H', mdb(), 34)[0] * ab > 200 * 1024:      # drFreeBks
        h('hcopy', '-r', *[mk('HDF/s%03d' % i, 16000) for i in range(n, n + 10)], ':HDF:')
        n += 10
    gone = range(n - 60, n, 2)
    h('hdel', *[':HDF:s%03d' % i for i in gone])
    for i in gone: del want['HDF/s%03d' % i]
    h('hcopy', '-r', mk('HDF/big.hdf', 500 * 1024), ':HDF:')
    h('humount')
    m = mdb()
    ct_size, ct_ext = struct.unpack_from('>I', m, 146)[0], struct.unpack_from('>6H', m, 150)
    if ct_size <= sum(ct_ext[1::2]) * ab: sys.exit('Not made: a catalog file in more than 3 extents (%d bytes, extents %s)' % (ct_size, ct_ext))
    lst = os.path.join(d, 'list')
    with open(lst, 'w') as f: f.write(''.join(p + '\n' for p in sorted(want)))
    r = subprocess.run([tool, img, '0', lst], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    got = {}
    for line in r.stdout.split('\n'):
        w = line.split('\t')
        if len(w) == 5: got[w[0]] = (int(w[1]), int(w[2]), int(w[3], 16))
    bad = [p for p in sorted(want) if p not in got or (got[p][0], got[p][2]) != want[p]]
    if r.returncode or bad:
        sys.exit('Not equal: %d of %d files (%s); %s' % (len(bad), len(want), ', '.join(bad[:5]), r.stdout.strip().split('\n')[-1][:200]))
    runs = got['HDF/big.hdf'][1]
    if runs <= 3: sys.exit('Not made: HDF/big.hdf in more than 3 extents (%d)' % runs)
    shutil.rmtree(d)
    print('hfscat: %d files found and read equal; HDF/big.hdf in %d extents; catalog file of %d blocks, %d in its first 3 extents'
          % (len(want), runs, ct_size // ab, sum(ct_ext[1::2])))


main()
