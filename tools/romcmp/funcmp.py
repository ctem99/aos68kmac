"""funcmp.py: a library compared function by function between two images (analysis/kickstart-compare.md section 2).

For each library vector (LVO -6 * (n + 1)) of the function table (the longest table dis.tables finds in the module;
the two images' tables must have the same length) the routine is followed from its entry: every instruction reached
through branches inside the module (calls are not followed into; their targets are named by a hash of the callee's
first 24 instructions). Each instruction is normalised: addresses inside the module become L+offset from the entry
(code of the routine) or a hash of the callee/data at the address (16 masked bytes for data). Two routines are the
same when their normalised instruction lists are equal.

usage: python3 -I funcmp.py A B module [--show n,n,...] [--fd file.fd]"""
import os, re, sys, difflib, hashlib
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from roms import *
from dis import analyse, tables, Dis, is_bcc, target, invalid

ADDR = re.compile(r'0x([0-9a-f]{5,8})\b')


def body(d, entry, lo, hi):
    seen, todo = {}, [entry]
    while todo:
        a = todo.pop()
        while lo <= a < hi and a not in seen:
            i = d.get(a)
            if not i or invalid(i[1]): break
            seen[a] = i
            n, mn, ops = i
            if mn in ('rts', 'rte', 'rtr') or mn.startswith('rtd'): break
            if mn.startswith('jmp'):
                t = target(ops)
                if t is not None and '%pc@(' not in ops and lo <= t < hi: todo.append(t)
                break
            if mn.startswith('bra'):
                t = target(ops)
                if t is not None: todo.append(t)
                break
            if (is_bcc(mn) and not mn.startswith('bsr')) or mn.startswith('db') or (mn.startswith('fb')):
                t = target(ops)
                if t is not None: todo.append(t)
            a += n
    return seen


IMM = re.compile(r'#(\d{7,8})\b')


def norm(d, entry, seen, lo, hi, depth=1, memo={}):
    out = []
    idx = {a: k for k, a in enumerate(sorted(seen))}
    for a in sorted(seen):
        n, mn, ops = seen[a]

        def rep(m):
            v = int(m.group(1), 16)
            if not lo <= v < hi: return m.group(0)
            if v in seen: return 'L%d' % idx[v]
            if depth > 0:
                key = (d.key, v)
                if key not in memo:
                    i = d.get(v)
                    if i and not invalid(i[1]):
                        memo[key] = 'F' + hashlib.md5('|'.join(norm(d, v, dict(list(sorted(body(d, v, lo, hi).items()))[:24]), lo, hi, 0)).encode()).hexdigest()[:8]
                    else:
                        memo[key] = 'D' + hashlib.md5(bytes(masked_bytes(d.rom, v, 16))).hexdigest()[:8]
                return memo[key]
            return 'X'
        ops2 = IMM.sub(lambda m: '0x%x' % int(m.group(1)) if lo <= int(m.group(1)) < hi else m.group(0), ops)
        out.append('%s %s' % (mn, ADDR.sub(rep, ops2)))
    return out


def masked_bytes(r, a, n):
    o = a - BASE
    w = list(r[o:o + n])
    return w


def fdnames(path):
    names, bias = [], 30
    for l in open(path, encoding='latin-1'):
        l = l.strip()
        if l.startswith('##bias'): bias = int(l.split()[1]); continue
        if l.startswith('##') or l.startswith('*') or not l: continue
        m = re.match(r'(\w+)\(', l)
        if m: names.append((bias, m.group(1))); bias += 6
    return {b: n for b, n in names}


if __name__ == '__main__':
    A, B, MOD = sys.argv[1:4]
    show = set(int(x) for x in sys.argv[sys.argv.index('--show') + 1].split(',')) if '--show' in sys.argv else set()
    fd = fdnames(sys.argv[sys.argv.index('--fd') + 1]) if '--fd' in sys.argv else {}
    res = {}
    for k in (A, B):
        m, d = analyse(k, MOD)
        m = m[0]
        t = max(tables(d.rom, m['lo'], m['hi'], m['lo'], m['hi']), key=lambda t: len(t[1]))
        res[k] = (m, d, t)
    (ma, da, ta), (mb, db, tb) = res[A], res[B]
    print('%s: %s table $%06X %d entries; %s table $%06X %d entries' % (MOD, A, ta[0], len(ta[1]), B, tb[0], len(tb[1])))
    same = diff = 0
    for n, (ea, eb) in enumerate(zip(ta[1], tb[1])):
        lvo = 6 * (n + 1)
        sa, sb = body(da, ea, ma['lo'], ma['hi']), body(db, eb, mb['lo'], mb['hi'])
        na, nb = norm(da, ea, sa, ma['lo'], ma['hi']), norm(db, eb, sb, mb['lo'], mb['hi'])
        if na == nb: same += 1; continue
        diff += 1
        sz = lambda s: sum(i[0] for i in s.values())
        bfa = sum(1 for i in sa.values() if i[1].startswith('bf')); bfb = sum(1 for i in sb.values() if i[1].startswith('bf'))
        print('#%-3d LVO -%-4d %-24s %s $%06X %4d instr %5d bytes bf %d | %s $%06X %4d instr %5d bytes bf %d' % (
            n, lvo, fd.get(lvo, ''), A, ea, len(sa), sz(sa), bfa, B, eb, len(sb), sz(sb), bfb))
        if n in show or '--all' in sys.argv:
            for l in difflib.unified_diff(na, nb, A, B, n=2, lineterm=''): print('      ' + l)
    print('same %d, different %d' % (same, diff))
