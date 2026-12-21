"""kickfile_test.py: the write sites kickfile/kssites.h finds in a Kickstart image by rules (out/kickfile_test) against
the tables of tests/kssites.py, which were read by hand, for the ROMs of tests/pins.py KS_ROMS: the same sites, hash and
encoding. Every other Kickstart image (linked for $F80000 or $FC0000) of the ROM collection: the rules end, no list runs out, and the tables fit in the
cartridge's ROM data area (cart/link.ld ks_data).

usage: python3 -I tests/kickfile_test.py out/kickfile_test [folder of ROM images ...]
Without a folder: the ROM collection of tests/run.py (KICK_DUMPS). Exit status 1 on a difference; no collection on this machine: nothing compared, status 0."""
import os, re, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import kssites
import pins

DUMPS = '/Volumes/osport/resources/dumps/amiga/kickstarts'


def room():
    """bytes of struct ks_data's tab (cart/link.ld: the area's length less the 28 bytes in front)"""
    t = open(os.path.join(os.path.dirname(HERE), 'cart', 'link.ld')).read()
    return int(re.search(r'ks_data = \.;.*?\. \+= (\d+)', t, re.S).group(1)) - 28


def main(prog, folders):
    seen, known, other, bad = set(), [], [], []
    tab = room()
    for folder in folders or [DUMPS]:
        for r, _, fs in os.walk(folder):
            for p in (os.path.join(r, n) for n in sorted(fs)):
                if os.path.getsize(p) not in (0x40000, 0x80000): continue
                with open(p, 'rb') as f: rom = f.read()
                if rom[:1] != b'\x11' or rom[2:4] != b'\x4e\xf9' or not 0xF8 <= rom[5] <= 0xFF or pins.sha256(p) in seen: continue
                sha = pins.sha256(p); seen.add(sha)
                out = subprocess.run([prog, p], capture_output=True, text=True)
                if out.returncode: bad.append('%s: %s' % (os.path.basename(p), out.stderr.strip())); continue
                ns, na, h, full, site, al = (out.stdout.rstrip('\n').split(' ') + ['', ''])[:6]
                if sha in pins.KS_ROMS:
                    sn, _, wsite, an, wsum, wal = kssites.tables(rom)
                    same = (int(ns), int(na), int(h), bytes.fromhex(site), bytes.fromhex(al)) == (sn, an, wsum, bytes(wsite), bytes(wal))
                    known.append('%s: %s and %s sites' % (pins.KS_ROMS[sha][0], ns, na))
                    if not same: bad.append('%s: %s and %s sites, the tables of tests/kssites.py %d and %d, or others' % (pins.KS_ROMS[sha][0], ns, na, sn, an))
                else:
                    other.append((len(site) + len(al)) // 2)
                    if int(full) or other[-1] > tab: bad.append('%s: %d bytes of tables, room for %d, lists full %s' % (os.path.basename(p), other[-1], tab, full))
    print('kickfile_test: equal to tests/kssites.py: %s; %d other images: at most %d of %d bytes' % ('; '.join(sorted(known)) or 'none found', len(other), max(other or [0]), tab))
    for b in bad: print('  DIFFERENT ' + b)
    return 1 if bad or (known == [] and os.path.isdir((folders or [DUMPS])[0])) else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1], sys.argv[2:]))
