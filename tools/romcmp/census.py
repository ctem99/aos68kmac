"""census.py: instructions beyond the 68000 per module (analysis/kickstart-compare.md section 3), in the code dis.py
finds (classes R, J, H) and, apart, in the bytes it does not reach decoded linearly (class U: data, or code reached in
ways dis.py does not follow).

usage: python3 -I census.py ROM [--list]"""
import os, re, sys, collections
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from dis import analyse

MMU = ('pflush', 'ptest', 'pload', 'pmove', 'pvalid', 'prestore', 'psave', 'pdb', 'ps', 'ptrap', 'pb')


def kind(mn, ops):
    """the reason an instruction is beyond the 68000, or None"""
    if mn.startswith('bf'): return 'bitfield'
    if mn in ('mulsl', 'mulul', 'divsl', 'divul', 'divsll', 'divull'): return 'mul/div.l'
    if mn == 'extbl': return 'extb.l'
    if mn.startswith('chk2') or mn.startswith('cmp2'): return 'chk2/cmp2'
    if mn.startswith('cas'): return 'cas'
    if mn in ('pack', 'unpk'): return 'pack/unpk'
    if re.match(r'^trap(t|f|hi|ls|cc|cs|ne|eq|vc|vs|pl|mi|ge|lt|gt|le)[wl]?$', mn): return 'trapcc'
    if mn == 'linkl': return 'link.l'
    if mn in ('callm', 'rtm'): return 'callm/rtm'
    if mn == 'chkl': return 'chk.l'
    if re.match(r'^(b(ra|sr|hi|ls|cc|cs|ne|eq|vc|vs|pl|mi|ge|lt|gt|le))l$', mn): return 'bcc.l'
    if mn == 'movec': return 'movec ' + [o for o in re.findall(r'%(\w+)', ops) if not re.match(r'^[ad]\d$|^sp$|^fp$', o)][0]
    if mn.startswith('moves') or mn in ('rtd', 'bkpt'): return '68010'
    if mn.startswith('move') and '%ccr,' in ops: return 'move ccr (68010)'
    if mn.startswith('cinv') or mn.startswith('cpush'): return '68040 cache'
    if mn.startswith('move16'): return 'move16'
    if mn.startswith(MMU) and not mn.startswith('pea'): return 'MMU ' + mn
    if mn[0] == 'f': return 'FPU'
    if re.search(r':[248]\)', ops) or re.search(r':[wl]:[248]', ops): return 'scaled index'
    if ')@(' in ops or re.search(r'%z(pc|[ad]\d)', ops): return 'full EA'
    m = re.search(r'@\(([0-9a-f]+),%[ad]\d:[wl]', ops)          # objdump prints the index displacement in hex
    if m and '%pc@' not in ops:
        v = int(m.group(1), 16)
        if v >= 1 << 63: v -= 1 << 64
        if not -128 <= v <= 127: return 'full EA'
    if re.search(r'(^|,)@\(', ops): return 'full EA'
    if mn.startswith('tst') and (re.match(r'^%a\d$', ops) or ops.startswith('#') or '%pc@' in ops): return 'tst An/#/pc (68020)'
    if mn.startswith('cmpi') and '%pc@' in ops: return 'cmpi pc (68020)'
    return None


def census(key):
    res, d = analyse(key)
    out = []
    for m in res:
        cnt = collections.Counter(); ucnt = collections.Counter(); hits = []
        for a, c in m['code'].items():
            n, mn, ops = d.ins[a]
            k = kind(mn, ops)
            if k: cnt[k] += 1; hits.append((a, c, mn, ops, k))
        for lo, hi in m['unreached']:
            for a, n, mn, ops in d.linear(lo, hi):
                k = kind(mn, ops)
                if k: ucnt[k] += 1; hits.append((a, 'U', mn, ops, k))
        out.append((m, cnt, ucnt, sorted(hits)))
    return out, d


if __name__ == '__main__':
    key = sys.argv[1]
    out, d = census(key)
    for m, cnt, ucnt, hits in out:
        if not cnt and not ucnt: continue
        print('%-24s code: %s' % (m['tag']['name'].strip(), ', '.join('%s %d' % kv for kv in sorted(cnt.items())) or '-'))
        if ucnt: print('%-24s U:    %s' % ('', ', '.join('%s %d' % kv for kv in sorted(ucnt.items()))))
        if '--list' in sys.argv:
            for a, c, mn, ops, k in hits: print('    %06X %s %-10s %s' % (a, c, mn, ops))
