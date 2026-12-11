"""kssmap.py: boot/tests/kssites.py's 40.063 addresses (REGIONS, CALLS, AL_ROOTS, AL_FRAME and its roots) carried to
another image through the alignment (align.py), and kssites.py run on that image with them (analysis/kickstart-
compare.md section 6). kssites.py itself is not changed: a copy with the mapped constants and without the 40.063
check is written to the output directory and run there with --list; the sites are counted per module.

usage: python3 -I kssmap.py ROM outdir [--skip ADDR,...]     (ROM: 063, A1200, A4000)"""
import os, re, sys, subprocess, collections
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from roms import *
from align import runs, clean, Map
from dis import module_ranges

KSS = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'boot', 'tests', 'kssites.py')
key, out = sys.argv[1], sys.argv[2]
os.makedirs(out, exist_ok=True)
src = open(KSS).read()
r0, r1 = load('063'), load(key)
m = Map(clean(runs(masked(r0), masked(r1)), r0, r1)) if key != '063' else (lambda a: a)
# every 0xF8xxxx-0xFFxxxx constant in the code part of kssites.py (not the docstring)
body = src[src.index('BASE = 0x00F80000'):]
consts = sorted(set(int(x, 16) for x in re.findall(r'0x(F[89A-F][0-9A-F]{4})\b', body)))
mp, bad = {}, []
for c in consts:
    t = m(c)
    mp[c] = t
    if t is None: bad.append(c)
print('%s: %d addresses of kssites.py mapped, %d not found: %s' % (key, len(consts) - len(bad), len(bad), ' '.join('%06X' % c for c in bad)))
for c in consts: print('   %06X -> %s' % (c, '%06X' % mp[c] if mp[c] else '-'))
if bad: sys.exit(1)
new = src[:src.index('BASE = 0x00F80000')] + re.sub(r'0x(F[89A-F][0-9A-F]{4})\b', lambda q: '0x%06X' % mp[int(q.group(1), 16)], body)
new = new.replace("rom[12:16] != bytes([0, 0x28, 0, 0x3F])", "False")
# --skip ADDR,...: words that the safety check takes for a branch into a region but that are the operand of an
# instruction (read in the disassembly); left out of the check in the copy only
if '--skip' in sys.argv:
    sk = [int(x, 16) for x in sys.argv[sys.argv.index('--skip') + 1].split(',')]
    new = new.replace("if p not in inner[An] and p not in covered and region(d, x, An, seen)[0]:",
                      "if p not in inner[An] and p not in covered and p not in %r and region(d, x, An, seen)[0]:" % sk)
new = new.replace("os.path.dirname(os.path.abspath(__file__)), '..', 'cart'", "%r, 'cart'" % os.path.join(os.path.dirname(KSS), '..'))
p = os.path.join(out, 'kssites_%s.py' % key)
open(p, 'w').write(new)
res = subprocess.run([sys.executable, '-I', p, '--rom', ROMS[key], '--list'], capture_output=True, text=True)
if res.returncode:
    print(res.stdout[-2000:], res.stderr[-2000:]); sys.exit(1)
open(os.path.join(out, 'sites_%s.txt' % key), 'w').write(res.stdout)
mods = module_ranges(r1)
cnt = collections.Counter()
for l in res.stdout.split('\n'):
    if not l.strip(): continue
    a = int(l.split()[0], 16) + BASE; k = l.split()[1]
    name = [t['name'].strip() for t, lo, hi in mods if lo <= a < hi][0]
    cnt[(name, k)] += 1
tot = collections.Counter()
for (n, k), v in cnt.items(): tot[k] += v
print('%s sites: %s' % (key, ', '.join('%s %d' % kv for kv in sorted(tot.items()))))
for n in sorted(set(n for n, k in cnt)):
    print('   %-22s abs %3d  d16 %3d  al %3d' % (n, cnt[(n, 'abs')], cnt[(n, 'd16')], cnt[(n, 'al')]))
