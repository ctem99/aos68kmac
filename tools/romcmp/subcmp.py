"""subcmp.py: two address ranges of a module (each a list of ranges) compared as normalised token streams (modcmp.py),
for code that one image moved and changed at once.

usage: python3 -I subcmp.py A B module 'lo-hi,lo-hi' 'lo-hi,...' [--fd file.fd]"""
import os, sys, difflib
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from modcmp import tokens, namer
from dis import analyse
from funcmp import fdnames

A, B, MOD, RA, RB = sys.argv[1:6]
fd = fdnames(sys.argv[sys.argv.index('--fd') + 1]) if '--fd' in sys.argv else {}
rng = lambda s: [tuple(int(x, 16) for x in p.split('-')) for p in s.split(',')]
ma, da = analyse(A, MOD); ma = ma[0]
mb, db = analyse(B, MOD); mb = mb[0]
ta = [t for t in tokens(ma, da) if any(lo <= t[0] < hi for lo, hi in rng(RA))]
tb = [t for t in tokens(mb, db) if any(lo <= t[0] < hi for lo, hi in rng(RB))]
na, nb = namer(ma, da, fd), namer(mb, db, fd)
sm = difflib.SequenceMatcher(None, [t[2] for t in ta], [t[2] for t in tb], autojunk=False)
eq = sum(i2 - i1 for tag, i1, i2, j1, j2 in sm.get_opcodes() if tag == 'equal')
print('%s %s: %d tokens; %s %s: %d tokens; %d equal' % (A, RA, len(ta), B, RB, len(tb), eq))
for tag, i1, i2, j1, j2 in sm.get_opcodes():
    if tag == 'equal':
        print('   = %d tokens  %s %06X %s | %s %06X %s' % (i2 - i1, A, ta[i1][0], na(ta[i1][0]), B, tb[j1][0], nb(tb[j1][0])))
        continue
    a0 = ta[i1][0] if i1 < len(ta) else 0; b0 = tb[j1][0] if j1 < len(tb) else 0
    print('\n== %s %s %06X %s | %s %06X %s' % (tag, A, a0, na(a0), B, b0, nb(b0)))
    for t in ta[i1:i2]: print('   -    %06X  %s' % (t[0], t[3]))
    for t in tb[j1:j2]: print('   +    %06X  %s' % (t[0], t[3]))
