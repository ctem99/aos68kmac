"""tags.py: the RomTag list of each of the three ROMs (analysis/kickstart-compare.md section 1)."""
import hashlib, sys
sys.path.insert(0, __import__('os').path.dirname(__file__))
from roms import *

keys = sys.argv[1:] or list(ROMS)
for k in keys:
    r = load(k)
    base = BASES.get(k, BASE)
    print('== %s  sha256 %s  size %d  checksum $%08X  ver %d.%d (at $F8000C)' % (
        k, hashlib.sha256(r).hexdigest(), len(r), L(r, 0x7FFE8), W(r, 12), W(r, 14)))
    print('   reset SSP $%08X initial PC $%08X; $F80000 word $%04X' % (L(r, 0), L(r, 4), W(r, 0)))
    for t in romtags(r, base):
        ai = autoinit(r, t) if base == BASE else None
        print('  %06X %-22s %-48s %-26s pri %4d %-8s init %06X end %06X%s' % (
            t['tag'], t['name'], t['id'][:48], flagstr(t['flags']), t['pri'], TYPES.get(t['type'], t['type']),
            t['init'], t['end'], '  vectors %d' % len(ai['vecs']) if ai else ''))
