#!/usr/bin/env python3
"""romfree.py: the compiled parts hold nothing of a ROM. "make parts" (Makefile: macdrv.bin, stage1.bin, stage2.bin with
alloc.txt, cart.bin, bootmenu.mod, drives.mod, kickfile.mod, akiko.mod, saga.mod, folderfs/FolderFileSystem, hwtest/hwtest.img, ShutDown, Floppy, LoadRecords, p96/Mac.card, macfs/MacFileSystem and its .hfsplus and .iso) is built
three times, as the dev build and with RELEASE=1 each:
  ks    with cart/ks.rom, an accepted Kickstart with site tables (tests/pins.py KS_ROMS, tests/kssites.py TABLES:
        40.068 A1200 or 40.063);
  aros  with the AROS ROM selected (KSROM=rom/aros/aros-rom.bin, its extension image rom/aros/aros-ext.bin);
  none  with no ROM file present: in a copy of this tree (git's tracked and new files of boot/) without cart/ks.rom
        and rom/aros/*.bin, checked to hold no file that starts as a Kickstart image ($1111 or $1114, then $4EF9);
in out/romfree/<dev|release>/<ks|aros|none>, and every part must be byte for byte the same in the three builds.
What the image takes from the ROM is made at image time by mkimage.py, so these areas are zeros in the parts:
the cartridge's ROM data area (cart/link.ld ks_data, named by its header, cart.S ks_data_slot, mkimage.py KSD_SLOT),
stage 2's message font (gate.c gate_font, named by stage2.S hdr_font, mkimage.py S2_FONT) and the hardware test's
font (hwtest/out.c ht_font, named by the image header's word 6, mkimage.py HW_FONT). Then mkimage.py's ROM data
(--romdata: the Kickstart with sites, the AROS ROM without) and fonts (font_bytes: every character from $21 to $7E has
pixels) of both ROMs. Last the images: mkimage.py run on the parts of "none" with each ROM gives the image make
builds with that ROM (the dev and the release image, ks and aros), equal by tests/imgcmp.py apart from the HFS
dates; with --amiga HDF also the single-disk image (make single, AMIGA_PART=HDF) made with the Kickstart.

usage: python3 -I tests/romfree.py [-j N] [--amiga HDF]
Exit status 1 on a difference, with the first differing offsets (in cart.bin the cartridge symbols they lie in)."""
import argparse, hashlib, os, shutil, struct, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
BOOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
sys.path.insert(1, BOOT)
import pins
import imgcmp
import mkimage as MK

KS, AROS, AROS_EXT = 'cart/ks.rom', 'rom/aros/aros-rom.bin', 'rom/aros/aros-ext.bin'
ROMS = (('ks', KS), ('aros', AROS), ('none', None))
VARIANTS = (('dev', ''), ('release', '1'))
PARTS = ['macdrv.bin', 'stage1.bin', 'stage2.bin', 'alloc.txt', 'cart.bin', 'bootmenu.mod', 'drives.mod',
         'kickfile.mod', 'akiko.mod', 'saga.mod', 'folderfs/FolderFileSystem', 'hwtest/hwtest.img',
         'ShutDown', 'Floppy', 'LoadRecords', 'p96/Mac.card', 'macfs/MacFileSystem', 'macfs/MacFileSystem.hfsplus',
         'macfs/MacFileSystem.iso']
SRC = os.path.join('out', 'romfree', 'src')         # the copy without ROM files, under BOOT


def symbol_at(elf, addr):
    """the symbol of cart.elf that addr lies in (nm -n: the last one at or below it)"""
    out = subprocess.run(['m68k-elf-nm', '-n', elf], capture_output=True, text=True, check=True).stdout
    best = None
    for l in out.splitlines():
        f = l.split()
        if len(f) == 3 and int(f[0], 16) <= addr: best = f[2]
    return best


def make(root, args, what):
    r = subprocess.run(['make', '-s', '-C', root] + args, capture_output=True, text=True)
    if r.returncode: raise SystemExit('romfree: %s failed:\n%s' % (what, (r.stdout + r.stderr)[-3000:]))


def rom_less_copy():
    """BOOT/out/romfree/src: boot/'s tracked and new files (git ls-files) as they are in this tree, without the ROM
    files; checked to hold no Kickstart image"""
    dst = os.path.join(BOOT, SRC)
    if os.path.exists(dst): shutil.rmtree(dst)
    files = subprocess.run(['git', '-C', BOOT, 'ls-files', '-z', '--cached', '--others', '--exclude-standard', '.'],
                           capture_output=True, check=True).stdout.decode().split('\0')
    for f in files:
        if not f or f in (KS, AROS, AROS_EXT) or not os.path.isfile(os.path.join(BOOT, f)): continue
        os.makedirs(os.path.dirname(os.path.join(dst, f)) or dst, exist_ok=True)
        shutil.copy2(os.path.join(BOOT, f), os.path.join(dst, f))
    roms = []
    for d, _, fs in os.walk(dst):
        for f in fs:
            with open(os.path.join(d, f), 'rb') as h: head = h.read(4)
            if head in (b'\x11\x11\x4e\xf9', b'\x11\x14\x4e\xf9'): roms.append(os.path.relpath(os.path.join(d, f), dst))
    if roms: raise SystemExit('romfree: the ROM-less copy holds Kickstart images: %s' % ', '.join(roms))
    return dst


def first_diffs(a, b, n=8):
    return [i for i in range(min(len(a), len(b))) if a[i] != b[i]][:n]


def main():
    ap = argparse.ArgumentParser(description='the compiled parts the same with the Kickstart, the AROS ROM and no ROM')
    ap.add_argument('-j', type=int, default=8)
    ap.add_argument('--amiga', help='an AmigaDOS volume image: also make single (AMIGA_PART) against mkimage.py')
    a = ap.parse_args()
    ks = os.path.join(BOOT, KS)
    if not os.path.exists(ks): raise SystemExit('romfree: no cart/ks.rom (an accepted Kickstart, tests/pins.py KS_ROMS)')
    ksn = pins.ks_rom(ks)[0]
    if not ksn: raise SystemExit('romfree: cart/ks.rom is not an accepted Kickstart (tests/pins.py KS_ROMS)')
    ksn = 'Kickstart ' + ksn
    if a.amiga and not os.path.isfile(a.amiga): raise SystemExit('romfree: not found: %s' % a.amiga)
    bad, lines = [], []
    src = rom_less_copy()
    built = {}                                       # (variant, rom) -> the build directory
    for var, rel in VARIANTS:
        for name, rom in ROMS:
            o = os.path.join('out', 'romfree', var, name)
            root = src if rom is None else BOOT
            args = ['-j%d' % a.j, 'O=' + o, 'RELEASE=' + rel, 'parts']
            # none: the Makefile's own choice, which names no file present (no cart/ks.rom, no rom/aros/)
            if rom: args.insert(2, 'KSROM=' + rom)
            make(root, args, 'make parts (%s, %s)' % (var, rom or 'no ROM file'))
            built[var, name] = os.path.join(root, o)
    for var, _ in VARIANTS:
        same, diff = [], []
        for p in PARTS:
            data = {name: open(os.path.join(built[var, name], p), 'rb').read() for name, _ in ROMS}
            if data['ks'] == data['aros'] == data['none']:
                same.append(p)
                continue
            for other in ('aros', 'none'):
                x, y = data['ks'], data[other]
                if x == y: continue
                at = first_diffs(x, y)
                if p == 'cart.bin':
                    elf = os.path.join(built[var, 'ks'], 'cart.elf')
                    where = ', '.join('+$%X (%s)' % (i, symbol_at(elf, MK.CART + i)) for i in at)
                else:
                    where = ', '.join('+$%X' % i for i in at)
                diff.append('%s: ks %d bytes, %s %d bytes; first differences at %s' % (p, len(x), other, len(y), where or 'the end'))
        lines.append('%s parts: %d of %d byte-identical with %s, the AROS ROM and no ROM file (%s)'
                     % (var, len(same), len(PARTS), ksn, ', '.join(same)))
        bad += ['%s: %s' % (var, d) for d in diff]
        # the areas filled at image time are zeros in the parts
        d = built[var, 'none']
        cart = open(os.path.join(d, 'cart.bin'), 'rb').read()
        s, e = struct.unpack_from('>II', cart, MK.KSD_SLOT)
        area = cart[s - MK.CART:e - MK.CART]
        s2 = open(os.path.join(d, 'stage2.bin'), 'rb').read()
        hw = open(os.path.join(d, 'hwtest', 'hwtest.img'), 'rb').read()
        so, ho = MK.s2_font_off(s2), 32 + struct.unpack_from('>I', hw, MK.HW_FONT)[0]
        for what, z in (('cartridge ROM data area $%X-$%X' % (s, e), area),
                        ('stage 2 font at +$%X' % so, MK.font_at(s2, so, 'stage 2')),
                        ('hardware test font at +$%X' % ho, MK.font_at(hw, ho, 'hardware test'))):
            if not z or any(z): bad.append('%s: %s not zeros' % (var, what))
        lines.append('%s: zeros in the parts: cartridge ROM data area $%X-$%X (%d bytes), stage 2 font at +$%X, '
                     'hardware test font at +$%X (760 bytes each)' % (var, s, e, e - s, so, ho))
    # the ROM data and fonts mkimage.py makes from each ROM
    cart = open(os.path.join(built['dev', 'none'], 'cart.bin'), 'rb').read()
    s, e = struct.unpack_from('>II', cart, MK.KSD_SLOT)
    data, fonts, images = {}, {}, {}
    for name, rom in ROMS[:2]:
        img = open(os.path.join(BOOT, rom), 'rb').read() + (open(os.path.join(BOOT, AROS_EXT), 'rb').read() if name == 'aros' else b'')
        images[name] = img
        d = MK.rom_data(img)
        data[name] = struct.unpack_from('>IIIIIHH', d)
        if len(d) > e - s: bad.append('%s: ROM data %d bytes, the area %d' % (rom, len(d), e - s))
        f = MK.font_bytes(img)
        blank = [c for c in range(0x21, 0x7F) if not any(f[(c - 0x20) * 8:(c - 0x1F) * 8])]
        if len(f) != MK.FONT_BYTES or blank or any(f[:8]):
            bad.append('%s: font of %d bytes, characters without pixels: %s' % (rom, len(f), ' '.join('$%02X' % c for c in blank)))
        fonts[name] = hashlib.sha256(f).hexdigest()[:12]
    if not data['ks'][5] or data['aros'][5] or data['aros'][6]:
        bad.append('sites: %s %d and %d, AROS %d and %d (the Kickstart has sites, the AROS ROM none)'
                   % (ksn, data['ks'][5], data['ks'][6], data['aros'][5], data['aros'][6]))
    lines.append('ROM data: %s %d sites, %d Line-A sites, topaz 8 at $%X; AROS ROM %d, %d, topaz 8 at $%X; '
                 'fonts (sha256): %s %s, AROS ROM %s'
                 % (ksn, data['ks'][5], data['ks'][6], data['ks'][0], data['aros'][5], data['aros'][6], data['aros'][0],
                    ksn, fonts['ks'], fonts['aros']))
    # the images: mkimage.py on the parts built with no ROM file against make's image with each ROM
    for var, rel in VARIANTS:
        none = built[var, 'none']
        for name, rom in ROMS[:2]:
            o = os.path.join('out', 'romfree', var, name)
            targets = [o + '/HD00_512.hda']
            if a.amiga and name == 'ks': targets.append(o + '/HD0_512-single.hda')
            make(BOOT, ['-j%d' % a.j, 'O=' + o, 'RELEASE=' + rel, 'KSROM=' + rom, 'AMIGA_PART=' + (a.amiga or '')] + targets,
                 'make %s (%s, %s)' % (' '.join(os.path.basename(t) for t in targets), var, rom))
            for t in targets:
                mine = os.path.join(BOOT, 'out', 'romfree', var, 'img-%s-%s' % (name, os.path.basename(t)))
                cmd = [sys.executable, '-I', os.path.join(BOOT, 'mkimage.py'), os.path.join(none, 'macdrv.bin'),
                       os.path.join(none, 'stage1.bin'), os.path.join(none, 'stage2.bin'), os.path.join(none, 'cart.bin'),
                       os.path.join(BOOT, rom), open(os.path.join(none, 'alloc.txt')).read().strip(), mine]
                if t.endswith('single.hda'): cmd.append(a.amiga)
                cmd += ['--menu', os.path.join(none, 'bootmenu.mod'), '--drives', os.path.join(none, 'drives.mod'),
                        '--folder', os.path.join(none, 'folderfs', 'FolderFileSystem'), '--macfs', os.path.join(none, 'macfs', 'MacFileSystem'),
                        '--kick', os.path.join(none, 'kickfile.mod'),
                        '--akiko', os.path.join(none, 'akiko.mod'), '--saga', os.path.join(none, 'saga.mod'), '--hwtest', os.path.join(none, 'hwtest', 'hwtest.img')]
                if name == 'aros': cmd += ['--ext', os.path.join(BOOT, AROS_EXT)]
                r = subprocess.run(cmd, capture_output=True, text=True)
                if r.returncode: raise SystemExit('romfree: mkimage.py (%s) failed:\n%s' % (mine, (r.stdout + r.stderr)[-3000:]))
                rep, ok = imgcmp.compare(os.path.join(BOOT, t), mine, quiet=True)
                lines.append('%s %s, %s: mkimage.py on the parts built with no ROM file against make\'s: %s'
                             % (var, os.path.basename(t), name, 'equal apart from the HFS dates (%d bytes)'
                                % os.path.getsize(mine) if ok else 'DIFFERENT'))
                if not ok: bad.append('%s %s %s: %s' % (var, name, os.path.basename(t), '; '.join(rep)))
                else:
                    os.remove(mine)
                    if t.endswith('single.hda'): os.remove(os.path.join(BOOT, t))     # 360 MB and more
    print('romfree:\n  ' + '\n  '.join(lines))
    if bad: raise SystemExit('romfree FAILED:\n  ' + '\n  '.join(bad))
    shutil.rmtree(os.path.join(BOOT, SRC))


if __name__ == '__main__':
    main()
