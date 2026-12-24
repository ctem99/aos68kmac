#!/usr/bin/env python3
"""ksread.py: the write sites of three Kickstarts from roots read by hand in their disassembly, against those that boot/kssites.py finds by rule.

The tables here are the reference of boot/kssites.py's rules and of nothing else: no tool reads them. They name the instructions from which the
code is followed with An the custom base; kssites.py's own walk follows it. Each root is a LEA, a call or a MOVEA with that meaning, or the run stops.

usage: ksread.py ROM...              the two sets of sites of each image that has tables, every difference by address
       ksread.py --objdump ROM...    of any image: m68kdis.py's text against m68k-elf-objdump's at every address that kssites.py decoded"""
import hashlib, os, re, subprocess, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'boot'))
import kssites, m68kdis
from kssites import BASE, Region

# Kickstart 40.063's tables.
# the "lea $DFF000,An" whose regions are rewritten, as read in the disassembly (graphics.library unless named)
REGIONS = {
    0xF862AA: 'blitter setup (BltClear)', 0xF863EE: 'line draw, shares code with F864D4 (A0 set in both)',
    0xF864D4: 'line draw', 0xF86E0C: 'blitter', 0xF86EE4: 'blitter', 0xF87080: 'rectangle fill',
    0xF87180: 'blitter; A0 kept on the stack around the calls in its loops (move.l a0,-(sp) / move.l (sp)+,a0)',
    0xF88038: 'blitter, sites before the calls', 0xF8FF82: 'vertical blank server (beam registers, COP2LC), sites before A0 becomes a list pointer',
    0xF9BE2E: 'blitter', 0xF9BEE6: 'blitter', 0xF9C334: 'blitter (A4); the branches in end at its RTS',
    0xF9C436: 'blitter (A4)', 0xF9C522: 'blitter (A4)', 0xF9C588: 'blitter (A4)',
}
# calls to a subroutine that returns with An the custom base (sets()): the code after them, as read in the disassembly
CALLS = {0xF9C2AC: 'bsr $F9C51E (A4)', 0xF9C3A6: 'bsr $F9C584 (A4)', 0xF9C4BE: 'bsr $F9C51E (A4)', 0xF9C4F0: 'bsr $F9C584 (A4)'}
# not taken: F80174, F80408 (exec's cold start and its alert path: before the cartridge's hook); the others hold no
# plain-register site. Sites of the G1 site log left: F9C1D6-F9C242 (A4 from $F9C26C, which returns without setting it
# when its allocation fails), F8DE24/F8DE2A, F8DF68 (A0 from a structure).
# Line-A roots: the instruction after which An is taken as pointing into the custom page, as read in the disassembly and
# seen in G1's site log of the speed set (out/tests/speed/sites.txt); An is followed as in a region, until written
AL_ROOTS = {
    0xF8BF94: ('a3', 'sprite setup: lea $DFF000,a3, then SPRxPOS/SPRxCTL through a3 stepping by 8 (site log $F8BFA2, $F8BFA8)'),
    0xF9C182: ('a4', 'blitter: A4 from $F9C26C, which returns without setting it when its allocation fails (site log $F9C1D6-$F9C242)'),
}
# graphics.library's display setup at $F8DC84 (link a5,#-36): its local -20(a5) is set to $DFF000 at $F8DC98 and written
# nowhere else in it; each "movea.l -20(a5),a0" is a root (site log $F8DCD6, $F8DE0C-$F8DE70, $F8DF18, $F8DF70)
for _a in (0xF8DCD2, 0xF8DDE4, 0xF8DDEC, 0xF8DE20, 0xF8DE3E, 0xF8DE6C, 0xF8DE9C, 0xF8DF14, 0xF8DF64, 0xF8DF6C):
    AL_ROOTS[_a] = ('a0', 'movea.l -20(a5),a0 in the display setup at $F8DC84')
# Kickstart 40.068 A1200's tables: 40.063's addresses carried through the alignment
# (align.py), each read again in this ROM's disassembly: the same instructions and comments.
# Not taken, as in 40.063: exec's cold start and alert path (F80174, F80408: unchanged); sites of the site log left:
# F9B8EA-F9B956 (A4 from $F9B980), F8D538/F8D53E, F8D67C (A0 from a structure).
REGIONS_A1200 = {
    0xF86A22: 'blitter setup (BltClear)', 0xF86B66: 'line draw, shares code with F86C4C (A0 set in both)',
    0xF86C4C: 'line draw', 0xF87584: 'blitter', 0xF8765C: 'blitter', 0xF87800: 'rectangle fill',
    0xF87900: 'blitter; A0 kept on the stack around the calls in its loops (move.l a0,-(sp) / move.l (sp)+,a0)',
    0xF887B8: 'blitter, sites before the calls', 0xF8F696: 'vertical blank server (beam registers, COP2LC), sites before A0 becomes a list pointer',
    0xF9B542: 'blitter', 0xF9B5FA: 'blitter', 0xF9BA48: 'blitter (A4); the branches in end at its RTS',
    0xF9BB4A: 'blitter (A4)', 0xF9BC36: 'blitter (A4)', 0xF9BC9C: 'blitter (A4)',
}
CALLS_A1200 = {0xF9B9C0: 'bsr $F9BC32 (A4)', 0xF9BABA: 'bsr $F9BC98 (A4)', 0xF9BBD2: 'bsr $F9BC32 (A4)', 0xF9BC04: 'bsr $F9BC98 (A4)'}
AL_ROOTS_A1200 = {
    0xF8B6A8: ('a3', 'sprite setup: lea $DFF000,a3, then SPRxPOS/SPRxCTL through a3 stepping by 8'),
    0xF9B896: ('a4', 'blitter: A4 from $F9B980, which returns without setting it when its allocation fails'),
}
for _a in (0xF8D3E6, 0xF8D4F8, 0xF8D500, 0xF8D534, 0xF8D552, 0xF8D580, 0xF8D5B0, 0xF8D628, 0xF8D678, 0xF8D680):
    AL_ROOTS_A1200[_a] = ('a0', 'movea.l -20(a5),a0 in the display setup at $F8D398')
# Kickstart 40.068 A4000's tables: the same, carried through the alignment
# (align.py), each read again in this ROM's disassembly: the same instructions and comments (the bsr in
# the region at FA6E58 calls the same subroutine as 40.063's, 8 bytes nearer: FA7F88, A1200 F88A30). Not taken, as in
# 40.063: exec's cold start and alert path (F80118, F803E2); sites of the site log left: FBAE42-FBAEAE (A4 from
# $FBAED8), FACA90/FACA96, FACBD4 (A0 from a structure). card.resource is absent from this ROM (its two Line-A sites).
REGIONS_A4000 = {
    0xFA5F7A: 'blitter setup (BltClear)', 0xFA60BE: 'line draw, shares code with FA61A4 (A0 set in both)',
    0xFA61A4: 'line draw', 0xFA6ADC: 'blitter', 0xFA6BB4: 'blitter', 0xFA6D58: 'rectangle fill',
    0xFA6E58: 'blitter; A0 kept on the stack around the calls in its loops (move.l a0,-(sp) / move.l (sp)+,a0)',
    0xFA7D10: 'blitter, sites before the calls', 0xFAEBEE: 'vertical blank server (beam registers, COP2LC), sites before A0 becomes a list pointer',
    0xFBAA9A: 'blitter', 0xFBAB52: 'blitter', 0xFBAFA0: 'blitter (A4); the branches in end at its RTS',
    0xFBB0A2: 'blitter (A4)', 0xFBB18E: 'blitter (A4)', 0xFBB1F4: 'blitter (A4)',
}
CALLS_A4000 = {0xFBAF18: 'bsr $FBB18A (A4)', 0xFBB012: 'bsr $FBB1F0 (A4)', 0xFBB12A: 'bsr $FBB18A (A4)', 0xFBB15C: 'bsr $FBB1F0 (A4)'}
AL_ROOTS_A4000 = {
    0xFAAC00: ('a3', 'sprite setup: lea $DFF000,a3, then SPRxPOS/SPRxCTL through a3 stepping by 8'),
    0xFBADEE: ('a4', 'blitter: A4 from $FBAED8, which returns without setting it when its allocation fails'),
}
for _a in (0xFAC93E, 0xFACA50, 0xFACA58, 0xFACA8C, 0xFACAAA, 0xFACAD8, 0xFACB08, 0xFACB80, 0xFACBD0, 0xFACBD8):
    AL_ROOTS_A4000[_a] = ('a0', 'movea.l -20(a5),a0 in the display setup at $FAC8F0')
# by the sha256 of the 512 KB image: (REGIONS, CALLS, AL_ROOTS)
TABLES = {
    '8c8a0cf04f91b88eaf0c4f1126041987067e2286a8ee590bdbae447a8000c5ee': (REGIONS, CALLS, AL_ROOTS),
    '6d43840d4099a74170ea0f0425b6257c3891ebcaa39c4d1840075a9ab22b5707': (REGIONS_A1200, CALLS_A1200, AL_ROOTS_A1200),
    '71236ed62c85394a3ad7d0d8d65405bac7a10083e06ba6b82120dacc7a00fe9a': (REGIONS_A4000, CALLS_A4000, AL_ROOTS_A4000),
}


class Read(kssites.Sites):
    """the sites from the roots of the tables"""
    def roots(self):
        out = []
        regions, calls, al = TABLES[hashlib.sha256(self.rom).hexdigest()]
        for a, an, every in [(a, None, False) for a in regions] + [(a, int(calls[a][-2]), False) for a in calls] + [(a, int(al[a][0][1]), True) for a in al]:
            i = self.get(a)
            lea = i and i.mn == 'lea' and i.ops.startswith('0xdff000,')
            if lea and an is None: an = self.w(a) >> 9 & 7
            local = i and i.mn == 'moveal' and i.ops == '%%a5@(-20),%%a%s' % an
            if not (lea and self.w(a) >> 9 & 7 == an or i and i.flow == kssites.CALL and self.sets(i.to, an, 0) == (1 if every else 2) or every and local):
                raise SystemExit('ksread: no root at $%X: %s' % (a, i and i.mn + ' ' + i.ops))
            out.append(Region(a, a + i.n, an, every))
        self.taken = [r for r in out if not r.every]
        return out


def compare(path, rom):
    if hashlib.sha256(rom).hexdigest() not in TABLES: return print('%s: no table' % path)
    read, rule = Read(rom), kssites.Sites(rom)
    for r in read.taken:
        if r.every: raise SystemExit('ksread: region $%X is entered from outside before a site' % r.at)
    differ = [(BASE + int(l[:6], 16), side, l) for side, a, b in (('by the table alone', read, rule), ('by rule alone', rule, read)) for l in sorted(set(a.listed()) - set(b.listed()))]
    print('%s: by the table %d plain and %d Line-A sites, by rule %d and %d; %d differences' % (path, len(read.plain), len(read.al), len(rule.plain), len(rule.al), len(differ)))
    for a, side, l in sorted(differ): print('  $%X %s: %s' % (a, side, l[7:]))


LINE = re.compile(r'^\s*([0-9a-f]+):\t([0-9a-f ]+?)\s*\t(\S+)\s*(.*)$')


def objdump(path, rom):
    s, end = kssites.Sites(rom), BASE + len(rom)
    at = sorted(a for a, i in s.ins.items() if i)

    def run(a, b):
        p = subprocess.run(['m68k-elf-objdump', '-D', '-z', '-b', 'binary', '-m', 'm68k:68040', '--insn-width=%d' % m68kdis.MAXLEN, '--adjust-vma=0x%x' % BASE,
                            '--start-address=0x%x' % a, '--stop-address=0x%x' % b, path], capture_output=True, text=True, check=True).stdout
        return {int(m.group(1), 16): (len(m.group(2).replace(' ', '')) // 2, (m.group(3) + ' ' + m.group(4)).strip()) for m in map(LINE.match, p.split('\n')) if m}

    theirs = run(BASE, end)                        # one run over the whole image, then one from each address that it passes over
    for a in at:
        if a not in theirs: theirs.update({x: v for x, v in run(a, min(a + 24, end)).items() if x == a})
    bad = []
    for a in at:
        n, t = m68kdis.decode(rom, BASE, a)
        if a not in theirs or (n,) + tuple(m68kdis.fields(t)) != (theirs[a][0],) + tuple(m68kdis.fields(theirs[a][1])): bad.append((a, (n, t), theirs.get(a)))
    print('%s: %d addresses decoded, %d differ' % (path, len(at), len(bad)))
    for a, m, o in bad[:20]: print('  $%X: m68kdis %s, objdump %s' % (a, m, o))


if __name__ == '__main__':
    args = sys.argv[1:]
    what = objdump if args[:1] == ['--objdump'] else compare
    if what is objdump: args = args[1:]
    if not args: raise SystemExit(__doc__)
    for p in args:
        with open(p, 'rb') as f: what(p, f.read())
