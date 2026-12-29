#!/usr/bin/env python3
"""Build the aos68kmac BlueSCSI disk image (Apple Partition Map, 512-byte blocks).

Layout (absolute blocks):
  0        DDM (from the donor disk, sbBlkCount updated)
  1..63    partition map: Apple_partition_map, Apple_Driver (donor), Apple_HFS, payload
  64..95   driver partition "Macintosh" (Apple_Driver): macdrv/macdrv.S, or the driver of a donor disk
  96..     Apple_HFS "AmigaOS" (hfswrite.py, boot blocks = stage1.bin; the invisible file "Loader" is a
           copy of stage 2 alone, read by stage 1 through the boot drive's driver when the SCSI Manager
           read of the payload fails; the save states' slot files "State 1" to "State 4", 5 MB each)
  ...      "AmigaOS Boot" (stage2 + cartridge + Kickstart), read by stage 1 with SCSI READ(10);
           then the Early Startup Control module (--menu) and the other modules (--drives, --folder, --macfs, --kick, --akiko, --chunky, --save, --chips, --pad, --diskcache);
           its last twenty blocks are 9 drives record blocks (drives.h: profiles 8-1, then the saved
           settings'), 8 profile blocks (zero = empty; written by the Early Startup Control's Profiles
           page), the module table, the report table (with the build's sum, build_sum) and the boot settings block (bootcfg.h; zero =
           nothing saved), written only by "Save" in the Early Startup Control (cart/bootmenu/)

usage: mkimage.py driver stage1.bin stage2.bin cart.bin ks.rom alloc_bytes out.hda [amiga_partition.hdf]
                  [--menu bootmenu.mod] [--drives drives.mod] [--folder FolderFileSystem] [--macfs MacFileSystem.boot] [--kick kickfile.mod] [--akiko akiko.mod] [--chunky chunky.mod] [--save savestate.mod] [--chips chips.mod] [--pad pad.mod] [--diskcache diskcache.mod]
                  [--hfs-mb N] [--hwtest hwtest.img] [--ext ext.rom]
       mkimage.py --romdata ks.rom out.bin [--ext ext.rom]

driver: the driver binary (out/macdrv.bin); or a disk image with a driver descriptor map whose driver
partition starts at block 64 (a donor disk, e.g. the A/UX 3.1 disk), copied with its map entry.
Python: build_image(), image_parts() and the helpers below take the same inputs (mkcd.py uses them).

ROM data (rom_data): what the cartridge takes from the ROM is made here, at image time, from the ROM given, so
that cart.bin is the same whatever ROM it is built with: the Kickstart write sites of vecs.c
patch_plain and ks_aline (kssites.py, found by rule in the ROM given) and where topaz 8 lies for the status overlay (fontgen.py location). They go
into the cartridge's ROM data area (cart/link.ld ks_data, named by the cartridge's header at +$12: its start and
end, cart.S ks_data_slot; zeros in cart.bin) in the payload; stage 2 copies them with the cartridge into the block. --romdata writes the same bytes
to a file: the -kernel bench (out/vecs.elf, cart/link_kernel.ld), which has no payload, links them in.
The fonts (rom_parts): Kickstart's topaz 8 (fontgen.py glyphs, characters $20-$7E, 8 row bytes each) goes into
the table stage 2's gate draws its message with (gate.c gate_font, named by stage2.S hdr_font at +60), in both
copies of stage 2: the payload's and the file "Loader", which stage 1's fallback reads alone; and into the
hardware test's table (hwtest/out.c ht_font, named by the image header's word 6, hwtest/mkimg.py). Both are
zeros in the compiled parts. So no compiled part is made from a ROM: the ROM (with the AROS ROM's extension
image, --ext) is this script's only ROM input ("make parts").

--hwtest: the hardware test program (hwtest/, image made by hwtest/mkimg.py) after the menu module in
the AOS31_Payload partition; stage 2 reads it from there when D or F is held at the Mac startup or the
report table asks for the Full Check (stage 1 does not load it). The partition also holds the scratch
area of the write tests after it (report.h RPT_SCRATCH_BLOCKS).

--menu: the Early Startup Control module (cart/bootmenu/bm_calls.h), an AmigaDOS load file. It goes
into the payload partition after the part stage 1 loads; the module table block (BMOD_TABLE = 2 blocks
before the settings block) records its blocks for the cartridge's stub. Without it the table block is
zero and the menu does not open.

--drives, --folder, --macfs, --kick, --akiko, --chunky, --save, --chips, --pad, --diskcache: the drives module (drives/drives.c), the folder filesystem (folderfs/), the
filesystem handler for Mac volumes (macfs/), the Kickstart file module (kickfile/), the CD32's Akiko (cd32/akiko.c),
the chunky plane (chunky/chunky.c), the save states (savestate/savestate.c), the custom chips' parts outside the
cartridge (chips/chips.c), an ADB game pad (pad/pad.c) and the disk cache (diskcache/diskcache.c), load files of the same form,
after the menu module; the module table records each (bm_calls.h BMOD_DRIVES, BMOD_FOLDER, BMOD_MACFS, BMOD_KICK, BMOD_AKIKO, BMOD_CHUNKY, BMOD_SAVE,
BMOD_CHIPS, BMOD_PAD, BMOD_DCACHE), the
blocks of the payload in front of them and the number of drives record blocks.
--hfs-mb N: the Apple_HFS partition with N MB instead of 24 (4 to 1000, the largest size tried; room for folders on the Mac's partition). Below
24 MB the volume has no slot files for save states, which take 20 MB.

Partition and HFS volume names: "AmigaOS" (the Apple_HFS partition and its volume) and "AmigaOS Boot" (the
payload partition); the partition types stay, macscsi.device and stage 1 look for them.

With amiga_partition.hdf the image also gets an "AOS31_FFS" partition holding that AmigaDOS
partition image byte for byte (start aligned to 2048 blocks); macscsi.device mounts it as DH0, like an
A/UX disk that carries both the Mac boot pieces and its own partitions.
Partition entry layout: Inside Macintosh: Devices, "Partition Map Entry" (pmSig 'PM', pmMapBlkCnt 4,
pmPyPartStart 8, pmPartBlkCnt 12, pmPartName 16, pmParType 48, pmLgDataStart 80, pmDataCnt 84,
pmPartStatus 88). DDM: sbSig 'ER', sbBlkSize 2, sbBlkCount 4.
"""
import hashlib, os, re, shutil, struct, sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import hfswrite as HW

B = 512
STATES, STATE_BLOCKS = 4, 10240           # save states' slot files "State 1" to "State 4" (savestate/savestate.c sv_file), 5 MB each
HFS_BASE = 8192                           # 4 MB: the HFS volume without them (the install CD's own, mkcd.py)
HFS_START, HFS_BLOCKS = 96, HFS_BASE + STATES * STATE_BLOCKS      # 24 MB HFS partition
HFS_MB = 4, 1000                          # --hfs-mb: the smallest and the largest size in MB (the largest one tried, not a limit of HFS)
DRV_START, DRV_BLOCKS = 64, 32            # driver partition
PROFILE_ROOM = 0x18000      # after the payload: buffers of the Mac profile (s2prof.c), part of stage 1's allocation
RESERVED = 20               # 9 drives records, 8 profiles, module table, report table, boot settings
DRV_RECORDS = 9             # drives.h: the saved settings' record and one per profile
SCRATCH_BLOCKS = 1024       # report.h RPT_SCRATCH_BLOCKS: the write tests' scratch area
KSD_SLOT = 0x12             # cart.S ks_data_slot: the ROM data area's start and end ($F00012, $F00016)
CART = 0x00F00000           # the cartridge's address (cart/link.ld)
_RPT_H = open(os.path.join(HERE, 'report.h')).read()
RPT_VERSION, RPT_HEAD, RPT_ENTLEN, RPT_FAULT, RPT_BUILD, RPT_PAYLOAD = (int(re.search(r'#define %s +(\d+)' % n, _RPT_H).group(1))   # the report table's
                                     for n in ('RPT_VERSION', 'RPT_HEAD3', 'RPT_ENTLEN', 'RPT_FAULT', 'RPT_BUILD', 'RPT_PAYLOAD'))   # version, lengths, places
with open(os.path.join(HERE, 'reportfile.txt'), encoding='ascii') as _f:
    FAULT = ('Fault report.txt', int(re.search(r'(?m)^size (\d+)', _f.read()).group(1)),       # the one report file for testers (reportfile.h)
             'Not written: fault report (Early Startup Control, Hardware Diagnostic..., Fault Report...; HWProbe FAULT)\n')


def rd(p):
    with open(p, 'rb') as f: return f.read()


def drv_checksum(data):
    """the ROM's driver checksum (SCSIBoot.a DoCksum): add each byte, rotate the word left by 1; 0 -> $FFFF"""
    s = 0
    for b in data:
        s = (s + b) & 0xFFFF
        s = ((s << 1) | (s >> 15)) & 0xFFFF
    return s or 0xFFFF


def pm_entry(start, count, name, typ, status, nparts, data=None):
    """partition map entry (Inside Macintosh: Devices, "Partition Map Entry")"""
    e = bytearray(B)
    e[0:2] = b'PM'
    struct.pack_into('>III', e, 4, nparts, start, count)
    e[16:16 + len(name)] = name
    e[48:48 + len(typ)] = typ
    struct.pack_into('>III', e, 80, 0, data if data is not None else count, status)
    return e


def driver_entry(drv, nparts, start=DRV_START, count=DRV_BLOCKS):
    """map entry of the driver partition "Macintosh" (Apple_Driver, the old-style driver the ROM enters with the
    SCSI ID): boot code at logical block 0, pmBootSize = the driver's length, pmBootCksum, processor 68000.
    Status $7F: valid, allocated, in use, boot code valid, readable, writable, position independent."""
    e = pm_entry(start, count, b'Macintosh', b'Apple_Driver', 0x7F, nparts)
    struct.pack_into('>IIIIIII', e, 92, 0, len(drv), 0, 0, 0, 0, drv_checksum(drv))
    e[120:125] = b'68000'
    return e


def ddm(total, blk_size=512, dd_block=DRV_START, dd_size=0):
    """driver descriptor map: sbSig 'ER', sbBlkSize, sbBlkCount, sbDevType 1, sbDevId 1, sbData 0,
    sbDrvrCount 1, then ddBlock, ddSize, ddType 1 (Mac OS) (SCSI.a sbSig..ddType)"""
    d = bytearray(B)
    struct.pack_into('>2sHIHHIH', d, 0, b'ER', blk_size, total, 1, 1, 0, 1)
    struct.pack_into('>IHH', d, 18, dd_block, dd_size, 1)
    return d


def load_driver(path):
    """(driver partition contents, its map entry, its DDM template) from the driver binary or a donor disk"""
    data = rd(path)
    if data[:2] == b'ER':
        head = data[:HFS_START * B]
        drv_entry = None
        for i in range(1, 64):
            e = head[i * B:(i + 1) * B]
            if e[0:2] != b'PM': break
            typ = e[48:80].split(b'\0')[0]
            if typ.startswith(b'Apple_Driver') and struct.unpack('>I', e[8:12])[0] == DRV_START:
                drv_entry = bytearray(e)
        assert drv_entry is not None, 'donor driver partition entry at block 64 not found'
        return bytes(head[DRV_START * B:HFS_START * B]), drv_entry, bytearray(head[0:B])
    assert len(data) <= DRV_BLOCKS * B, 'driver larger than its partition'
    part = data + bytes(DRV_BLOCKS * B - len(data))
    return part, driver_entry(data, 0), ddm(0, dd_size=(len(data) + B - 1) // B)


def text_file(size, slots, top):
    """Mac text of size bytes: slots equal parts, each spaces after top (first part; a list: one per
    part), ended with CR"""
    part = size // slots
    out = bytearray()
    for k in range(slots):
        t = top[k] if isinstance(top, list) else (top if k == 0 else '')
        t = t.replace('\n', '\r').encode('ascii')
        out += t + b' ' * (part - 1 - len(t)) + b'\r'
    return bytes(out)


REPORTS = [  # (kind, name, bytes, slots, text head or None for a binary file)
    (1, 'Mac profile.txt', 65536, 1, 'Macintosh profile (level 1: Macintosh ROM, before AmigaOS starts)\n\n'
        'Not collected: Macintosh profile (P not held at the Macintosh startup)\n'),
    (2, 'Mac profile.bin', 32768, 1, None),
    (3, 'Crash report.txt', 8 * 8192, 8, ''),
    (4, 'Crash report.bin', 8 * 8192, 8, None),
    (5, 'Diagnostics.txt', 32768, 1, 'Diagnostics (level 2: Kickstart extension, before DOS)\n\n'
        'Not run: diagnostics (Early Startup Control, Hardware Diagnostic...)\n'),
    (6, 'Diagnostics.bin', 65536, 1, None),
    (7, 'Snapshot.txt', 524288, 1, 'Snapshot (level 3: HWProbe under AmigaOS)\n\nNot taken: snapshot (HWProbe SNAPSHOT)\n'),
    (8, 'Full check.txt', 65536, 2, ['Full check, Macintosh part (before AmigaOS starts)\n\n'
        'Not run: Macintosh part (F not held at the Macintosh startup)\n',
        'Full check, AmigaOS part (HWProbe VALIDATE)\n\nNot run: AmigaOS part (HWProbe VALIDATE)\n']),
    (9, 'Hardware test.txt', 65536, 1, 'Hardware test (Macintosh hardware, without AmigaOS)\n\n'
        'Not run: hardware test (D not held at the Macintosh startup)\n'),
]


def hfs_record(vol, name):
    """the byte of vol at which the catalog's file record of a root file starts.
    HFS layout: Inside Macintosh: Files, "Data Organization on Volumes": master directory block at
    byte 1024 (drAlBlkSiz +20, drAlBlSt +28, drCTExtRec +150); catalog B-tree nodes of 512 bytes
    (node descriptor: ndFLink +0, ndType +8 (-1 leaf), ndNRecs +10; record offsets at the node end);
    header record at node 0 + 14 (bthFNode +10 = first leaf); leaf key: ckrKeyLen +0, ckrParID +2,
    ckrCName +6; file record: cdrType 2, filLgLen +26, filExtRec +74."""
    m = vol[1024:1024 + 512]
    absz, alst = struct.unpack('>I', m[20:24])[0], struct.unpack('>H', m[28:30])[0]
    ext = [struct.unpack('>HH', m[150 + 4 * i:154 + 4 * i]) for i in range(3)]
    def node(n):
        off = n * 512
        for st, cnt in ext:
            if off < cnt * absz:
                return (alst * 512) + st * absz + off
            off -= cnt * absz
        raise SystemExit('catalog node %d outside the catalog extents' % n)
    n = struct.unpack('>I', vol[node(0) + 24:node(0) + 28])[0]
    want = name.encode('mac_roman')
    while n:
        at = node(n)
        nd = vol[at:at + 512]
        if struct.unpack('b', nd[8:9])[0] == -1:
            for i in range(struct.unpack('>H', nd[10:12])[0]):
                r = struct.unpack('>H', nd[510 - 2 * i:512 - 2 * i])[0]
                kl = nd[r]
                cn = nd[r + 7:r + 7 + nd[r + 6]]
                d = r + 1 + kl
                d += d & 1
                if struct.unpack('>I', nd[r + 2:r + 6])[0] == 2 and cn == want and nd[d] == 2:
                    return at + d
        n = struct.unpack('>I', nd[0:4])[0]
    raise SystemExit('%s: not found in the catalog' % name)


def hfs_extent(vol, name):
    """(first block in the volume, blocks) of the data fork of a root file whose data fork is one extent"""
    absz, alst = struct.unpack('>I4xH', vol[1024 + 20:1024 + 30])
    d = hfs_record(vol, name)
    lg = struct.unpack('>I', vol[d + 26:d + 30])[0]
    st, cnt = struct.unpack('>HH', vol[d + 74:d + 78])
    if cnt * absz < lg: raise SystemExit('%s: more than one extent' % name)
    return alst + st * (absz // 512), lg // 512


def state_file():
    """an empty slot file of the save states (savestate/savestate.c struct sv_slot: 'AOSS', a version that is not looked at while the size is 0): savestate.c writes only
    into a file that starts so"""
    return struct.pack('>4sII', b'AOSS', 1, 0) + bytes(STATE_BLOCKS * B - 12)


def nvram_file():
    """the CD32's NVRAM (cd32/akiko.c nv_file, akiko.h AK_NVNAME: 'AKNV', version 1, 1024 bytes in the second and third
    block), empty: the module writes only into a file that starts so"""
    return struct.pack('>4sII', b'AKNV', 1, 1024) + bytes(3 * B - 12)


def hfs_files(loader=None, states=STATES):
    """the files of the HFS volume in order (hfswrite.File): the report files (text files TEXT/ttxt, binary
    ones ????/UNIX, as hcopy -r and hattrib made them), then "Loader" (stage 2 alone, whole blocks;
    invisible) when loader is given, then "CD32 NVRAM" and the save states' slot files "State 1" to "State <states>" """
    fs = []
    for kind, fname, size, slots, top in REPORTS:
        if top is not None:
            fs.append(HW.File(fname.encode('mac_roman'), text_file(size, slots, top), b'TEXT', b'ttxt'))
        else:
            fs.append(HW.File(fname.encode('mac_roman'), bytes(size)))
    fs.append(HW.File(FAULT[0].encode('ascii'), text_file(FAULT[1], 1, FAULT[2]), b'TEXT', b'ttxt'))
    if loader is not None:
        fs.append(HW.File(b'Loader', loader, flags=HW.INVISIBLE))
    fs.append(HW.File(b'CD32 NVRAM', nvram_file()))
    for i in range(states):
        fs.append(HW.File(b'State %d' % (i + 1), state_file()))
    return fs


def report_table(hfs, profile_always=False, hfs_start=HFS_START, hfs_blocks=HFS_BLOCKS):
    """the report table block (report.h, docs/diagnostics.md "Machine reports") of the HFS volume hfs: each
    report file's extent as absolute blocks (hfs_start + block)"""
    rpt = bytearray(B)
    hl, el = RPT_HEAD, RPT_ENTLEN
    assert hl + len(REPORTS) * el <= 508, 'report table: %d files' % len(REPORTS)
    struct.pack_into('>10I', rpt, 0, 0x52505454, RPT_VERSION, len(REPORTS), 1 if profile_always else 0, hfs_start, hfs_blocks, 0, 0, hl, el)
    for i, (kind, fname, size, slots, top) in enumerate(REPORTS):
        st, cnt = hfs_extent(hfs, fname)
        assert cnt * B == size, '%s: %d blocks' % (fname, cnt)
        struct.pack_into('>4I', rpt, hl + el * i, hfs_start + st, cnt, slots, kind)
        rpt[hl + el * i + 16:hl + el * i + 16 + len(fname)] = fname.encode('ascii')
    st, cnt = hfs_extent(hfs, FAULT[0])
    assert cnt * B == FAULT[1], '%s: %d blocks' % (FAULT[0], cnt)
    struct.pack_into('>2I', rpt, 4 * RPT_FAULT, hfs_start + st, cnt)
    struct.pack_into('>I', rpt, 508, ~sum(struct.unpack('>127I', rpt[:508])) & 0xFFFFFFFF)
    return rpt


def hfs_volume(s1, name, profile_always=False, hfs_blocks=HFS_BLOCKS, hfs_start=HFS_START, loader=None, states=STATES):
    """(HFS volume, hfswrite.Volume, with the reserved report files and the boot blocks s1, report table block) (report.h,
    docs/diagnostics.md "Machine reports"), written by hfswrite.py inside this process. Report file blocks
    are absolute: hfs_start + block. loader: stage 2 alone (whole blocks), stored as the invisible file
    "Loader" (stage1.S fallback; its extent: hfs_extent(hfs, 'Loader'))."""
    hfs = HW.volume(hfs_blocks, name, hfs_files(loader, states))
    assert hfs[0x400:0x402] == b'BD', 'no HFS MDB'
    hfs.put(0, s1)
    return hfs, report_table(hfs, profile_always, hfs_start, hfs_blocks)


def hw_room(hw):
    """bytes stage 2 needs for the hardware test image hw (hwtest/mkimg.py: 32-byte header 'MHWT', version,
    code bytes, bss bytes, relocation count, entry offset; code; relocation offsets): stage 2 loads it,
    relocates it and clears its bss in place, so header + code + the larger of relocations and bss, in
    whole 4 KB; 0 without it"""
    if not hw: return 0
    assert hw[:4] == b'MHWT', 'hwtest image magic'
    _, _, code, bss, nrel, _ = struct.unpack('>6I', hw[:24])
    assert len(hw) == 32 + code + 4 * nrel, 'hwtest image size'
    return (32 + code + max(4 * nrel, bss) + 4095) & ~4095


def rom_data(ks, room=None):
    """the cartridge's ROM data from the ROM image ks (512K; 1M: with the extension image after it), as cart/vecs.c
    struct ks_data: topaz 8's TextFont, tf_CharData and tf_Modulo (fontgen.py location); the sites' count and the
    image's checksum longword, the Line-A sites' count and KS_AL_SUM, the offset of ks_al in tab (kssites.py
    tables); then tab: ks_site, ks_al. room: the bytes there are for it (None: no limit); sites that do not fit are left out"""
    import fontgen, kssites
    rom, ext = bytes(ks[:0x80000]), bytes(ks[0x80000:]) or None
    tf, data, mod = fontgen.location(rom, ext)
    sn, ssum, site, an, asum, al = kssites.tables(rom, None if room is None else room - KSD_HEAD.size)
    return KSD_HEAD.pack(tf, data, mod, ssum, asum, sn, an, len(site), 0) + site + al


def cart_rom_data(cart, ks):
    """cart with the ROM data of ks in its ROM data area (cart.S ks_data_slot), which cart.bin holds as zeros"""
    a, e = struct.unpack_from('>II', cart, KSD_SLOT)
    o, n = a - CART, e - a
    assert KSD_SLOT + 8 <= o and 0 < n and o + n <= len(cart) and not any(cart[o:o + n]), \
        'cartridge: no empty ROM data area at the start and end its header names at +$12 (cart.S ks_data_slot)'
    d = rom_data(ks, n)
    assert len(d) <= n, 'ROM data %d bytes, the cartridge has room for %d (cart/link.ld ks_data)' % (len(d), n)
    c = bytearray(cart)
    c[o:o + len(d)] = d
    return c


KSD_HEAD = struct.Struct('>5I4H')                  # cart/vecs.c struct ks_data in front of its tab
KSD_ROOM = 480                                     # cart/link.ld, link_kernel.ld ks_data
FONT_BYTES = 95 * 8        # topaz 8: characters $20-$7E, 8 row bytes each (fontgen.py glyphs)
S2_FONT = 60               # stage2.S hdr_font: the offset of the message font (gate.c gate_font) in stage 2
HW_FONT = 24               # hwtest/mkimg.py header word 6: the offset of the font (hwtest/out.c ht_font) in the code


def font_bytes(ks):
    """topaz 8 of the ROM image ks (512K; 1M: with the extension image after it) as the parts' font tables hold it:
    characters $20-$7E, 8 row bytes each, MSB = leftmost pixel (fontgen.py glyphs)"""
    import fontgen
    rom, ext = bytes(ks[:0x80000]), bytes(ks[0x80000:]) or None
    return bytes(b for rows in fontgen.glyphs(rom, ext) for b in rows)


def font_at(part, off, what):
    """the font table of a part at off (checked to lie inside it)"""
    assert 0 < off and off + FONT_BYTES <= len(part), '%s: no font table at +%#x' % (what, off)
    return part[off:off + FONT_BYTES]


def fill_font(part, off, font, what):
    """part with font at off, where it holds zeros (as compiled) or this font already"""
    old = font_at(part, off, what)
    assert not any(old) or old == font, '%s: the font table at +%#x holds neither zeros nor this ROM\'s font' % (what, off)
    p = bytearray(part)
    p[off:off + FONT_BYTES] = font
    return p


def s2_font_off(s2):
    assert s2[4:8] == b'AOSB', 'stage2 header magic'
    return struct.unpack_from('>I', s2, S2_FONT)[0]


def rom_parts(s2, hw, ks):
    """(stage 2, hardware test image) with topaz 8 of the ROM image ks in their font tables (gate.c gate_font,
    hwtest/out.c ht_font), which the compiled parts hold as zeros; hw may be empty"""
    font = font_bytes(ks)
    s2 = fill_font(s2, s2_font_off(s2), font, 'stage 2')
    if hw:
        assert hw[:4] == b'MHWT', 'hwtest image magic'
        hw = bytes(fill_font(hw, 32 + struct.unpack_from('>I', hw, HW_FONT)[0], font, 'hardware test'))
    return s2, hw


def font_filled(s2):
    """stage 2 has its message font (rom_parts): the image is not made from stage 2 as compiled"""
    assert any(font_at(s2, s2_font_off(s2), 'stage 2')), 'stage 2 without its font: rom_parts first'


def payload(s2, cart, ks, alloc, hw=b''):
    """stage 2, then the cartridge and Kickstart after stage 2's bss (so stage 2's variables never overlap
    them); the header fields of stage2.S filled (cfg_lba and the hardware test's block later). Stage 1's
    allocation (header +8) holds the payload, the Mac profile's buffers after it and the room of the
    hardware test image hw after those. The cartridge gets the ROM data of ks (cart_rom_data); s2 and hw come with
    their fonts (rom_parts). Returns (bytearray, cart_off, ks_off)."""
    font_filled(s2)
    # 512K, or 1M: a ROM with an extension image (the AROS ROM: aros-rom.bin, then aros-ext.bin, which stage 2 maps at
    # $E00000; mkimage.py --ext)
    assert len(ks) in (0x80000, 0x100000), 'Kickstart must be 512K (with an extension image 1M)'
    def pad4(b): return b + b'\0' * (-len(b) % 4)
    cart_off = (alloc + 15) & ~15
    assert len(s2) <= cart_off
    p = bytearray(cart_off)
    p[:len(s2)] = s2
    p += pad4(cart_rom_data(cart, ks))
    ks_off = len(p)
    p += ks
    hw_off = ((len(p) + 15) & ~15) + PROFILE_ROOM
    room = hw_room(hw)
    struct.pack_into('>IIIIII', p, 8, hw_off + room + 16, cart_off, len(cart), ks_off, len(ks), len(p))
    s2_len, alloc2 = stage2_alone(s2, cart_off)
    struct.pack_into('>II', p, 36, s2_len, alloc2)
    # +44 hardware test: first block (absolute LBA, payload_part), image bytes, load offset, room
    struct.pack_into('>IIII', p, 44, 0, len(hw), hw_off if hw else 0, room)
    return p, cart_off, ks_off


def stage2_alone(s2, cart_off):
    """(bytes of the stage 2 copy on the HFS volume, whole blocks; stage 1's allocation when only it is
    read: its bss and the Mac profile's buffers) (stage1.S fallback)"""
    return (len(s2) + B - 1) // B * B, cart_off + 16 + PROFILE_ROOM


def loader_file(s2):
    """the contents of the file "Loader": stage 2 alone, whole blocks"""
    return bytes(s2) + bytes(-len(s2) % B)


def payload_part(pay, menu, pay_start, align=2048, end_align=None, hw=b'', mods=()):
    """payload partition contents from pay_start: payload, menu module, the modules mods (module table
    indices 1 up; None or empty = not on the disk), hardware test image hw and the scratch area of the
    write tests (with hw), module table, report table and settings block in its last three blocks; its
    size a multiple of align blocks, or (end_align) its end on a multiple of end_align blocks. Returns
    (bytearray of the partition, dict of block numbers)."""
    file_len = len(pay)
    pay_blocks = (file_len + B - 1) // B
    files = [menu or b''] + [m or b'' for m in mods]
    assert len(files) <= 29, 'module table: at most 29 modules'      # four longs each, from long 2 to bm_calls.h BMOD_PAY (119)
    padded = [m + b'\0' * (-len(m) % B) for m in files]
    menu_len = len(files[0])
    menu = b''.join(padded)
    mod_blocks = len(menu) // B
    hw_blocks = (len(hw) + B - 1) // B
    scratch = SCRATCH_BLOCKS if hw else 0
    need = pay_blocks + mod_blocks + hw_blocks + scratch + RESERVED
    if end_align:
        part_blocks = (pay_start + need + end_align - 1) // end_align * end_align - pay_start
    else:
        part_blocks = ((need + align - 1) // align) * align
    cfg = pay_start + part_blocks - 1
    lay = dict(start=pay_start, blocks=part_blocks, pay_blocks=pay_blocks, file_len=file_len, cfg=cfg,
               rpt=cfg - 1, modt=cfg - 2, mod=pay_start + pay_blocks, mod_blocks=mod_blocks,
               hw=pay_start + pay_blocks + mod_blocks if hw else 0, hw_len=len(hw),
               scratch=pay_start + pay_blocks + mod_blocks + hw_blocks if hw else 0, scratch_blocks=scratch,
               alloc=struct.unpack_from('>I', pay, 8)[0])
    modt = bytearray(B)
    if menu:
        struct.pack_into('>2I', modt, 0, 0x424D4F44, 1)
        at = lay['mod']
        for k, (m, p) in enumerate(zip(files, padded)):
            if m:
                assert m[:4] == struct.pack('>I', 0x3F3), 'module %d: not an AmigaDOS load file' % k
                struct.pack_into('>4I', modt, 8 + 16 * k, at, len(p) // B, len(m),
                                 ~sum(struct.unpack('>%dI' % (len(p) // 4), p)) & 0xFFFFFFFF)
            at += len(p) // B
        struct.pack_into('>II', modt, 4 * 119, pay_blocks, DRV_RECORDS)          # bm_calls.h BMOD_PAY, BMOD_DRV
        struct.pack_into('>I', modt, 508, ~sum(struct.unpack('>127I', modt[:508])) & 0xFFFFFFFF)
    p = bytearray(pay)
    struct.pack_into('>I', p, 32, cfg)
    struct.pack_into('>I', p, 44, lay['hw'])
    part = bytearray(part_blocks * B)
    part[:file_len] = p
    part[pay_blocks * B:pay_blocks * B + len(menu)] = menu
    if hw: part[(lay['hw'] - pay_start) * B:(lay['hw'] - pay_start) * B + len(hw)] = hw
    part[(lay['modt'] - pay_start) * B:(lay['modt'] - pay_start + 1) * B] = modt
    return part, lay


def stage1_params(s1, lba, blocks, alloc_bytes, s2_off=0, s2_len=0, alloc2=0):
    """stage1.S parameters from $3E4: p_s2off (byte offset of the file "Loader" in the HFS volume),
    p_s2len, p_alloc2, p_lba, p_blocks, p_alloc, p_unit (512-byte blocks)"""
    s1 = bytearray(s1)
    assert len(s1) == 1024 and s1[0:2] == b'LK', 'stage1 must be 1024 bytes of boot blocks'
    struct.pack_into('>IIIIIIH', s1, 0x3E4, s2_off, s2_len, alloc2, lba, blocks, alloc_bytes, 0)
    return s1


def build_sum(s1, s2, cart, menu, hw, mods):
    """the 16 digits that name a build (SHA-256, its first 64 bits): the compiled parts one after the other, each after its length, the font tables
    of stage 2 and the hardware test as zeros, so it does not depend on the Kickstart. A fault report has it (report.h RPT_BUILD)"""
    def plain(part, off): return bytes(part[:off]) + bytes(FONT_BYTES) + bytes(part[off + FONT_BYTES:])
    h = hashlib.sha256()
    for p in [bytes(s1), plain(s2, s2_font_off(s2)), bytes(cart), bytes(menu or b''),
              plain(hw, 32 + struct.unpack_from('>I', hw, HW_FONT)[0]) if hw else b''] + [bytes(m or b'') for m in mods]:
        h.update(struct.pack('>I', len(p)) + p)
    return h.hexdigest()[:16].upper()


def boot_volume(s1, s2, cart_off, lay, name, profile_always=False, hfs_blocks=HFS_BLOCKS, hfs_start=HFS_START, states=STATES, build=None):
    """(HFS volume, hfswrite.Volume, with the report files and "Loader", its boot blocks stage 1 with every parameter; report
    table block): the payload at lay['start'] (payload_part's layout); s2 with its font (rom_parts); build: build_sum's"""
    font_filled(s2)
    s2_len, alloc2 = stage2_alone(s2, cart_off)
    a1 = stage1_alloc(lay['file_len'], lay.get('alloc', 0))
    hfs, rpt = hfs_volume(stage1_params(s1, lay['start'], lay['pay_blocks'], a1),
                          name, profile_always, hfs_blocks, hfs_start, loader_file(s2), states)
    st, cnt = hfs_extent(hfs, 'Loader')
    assert cnt * B == s2_len and hfs[st * B:st * B + len(s2)] == bytes(s2), 'Loader: not one extent'
    hfs.put(0, stage1_params(s1, lay['start'], lay['pay_blocks'], a1, st * B, s2_len, alloc2))
    if lay.get('scratch'):                  # report table words 6, 7: the write tests' scratch area (report.h)
        struct.pack_into('>II', rpt, 24, lay['scratch'], lay['scratch_blocks'])
    struct.pack_into('>QI', rpt, 4 * RPT_BUILD, int(build or '0', 16), lay['start'])
    struct.pack_into('>I', rpt, 508, ~sum(struct.unpack('>127I', rpt[:508])) & 0xFFFFFFFF)
    return hfs, rpt


def stage1_alloc(file_len, alloc=0):
    """stage 1's allocation: the payload, or stage 2's whole allocation alloc (header +8: the Mac profile's
    buffers and the hardware test's room after the payload) when larger, rounded up to 4096 bytes (a drive
    with 2048- or 4096-byte blocks reads whole blocks), and 16 bytes for the alignment"""
    return (max(file_len, alloc) + 4095) // 4096 * 4096 + 16


def boot_parts(build, ks):
    """the boot pieces in the release build directory build (hosttool.py PARTS) and the Kickstart image ks as build_image and payload_part take them: (stage 1, stage 2,
    cartridge, ks, stage 1's allocation, menu module, hardware test, other modules), the fonts of stage 2 and the hardware test filled from the ROM"""
    import hosttool
    s1, s2, cart, alloc, menu, hw = (rd(os.path.join(build, n)) for n in ('stage1.bin', 'stage2.bin', 'cart.bin', 'alloc.txt', 'bootmenu.mod', 'hwtest/hwtest.img'))
    s2, hw = rom_parts(s2, hw, ks)
    return s1, s2, cart, ks, int(alloc.decode().strip(), 0), menu, hw, [rd(os.path.join(build, n)) for n in hosttool.MODULES]


def build_disk(build, ks, out, **options):
    """build_image from the release build directory build and the Kickstart image ks, with every module; options: build_image's"""
    s1, s2, cart, ks, alloc, menu, hw, mods = boot_parts(build, ks)
    return build_image(os.path.join(build, 'macdrv.bin'), s1, s2, cart, ks, alloc, out, menu=menu, hw=hw, mods=mods, **options)


def disk_parts(build, ks, **options):
    """image_parts from the same two, with every module: the Mac part of a disk, not written; options: image_parts'"""
    s1, s2, cart, ks, alloc, menu, hw, mods = boot_parts(build, ks)
    return image_parts(os.path.join(build, 'macdrv.bin'), s1, s2, cart, ks, alloc, menu=menu, hw=hw, mods=mods, **options)


def build_image(driver, s1, s2, cart, ks, alloc, out, amiga=None, **options):
    """the boot disk (README.md) as the image file out, the Amiga partition image file amiga after the rest: the file gets the size of what stands
    before that partition, then the parts at their places (hfswrite.Volume.write). Returns the layout. options: image_parts'"""
    img, lay = image_parts(driver, s1, s2, cart, ks, alloc, amiga, **options)
    with open(out, 'wb') as f:
        f.truncate(len(img))
        img.write(f)
        if amiga:
            f.seek(len(img))
            with open(amiga, 'rb') as a: shutil.copyfileobj(a, f, 1 << 20)
    return lay


def image_parts(driver, s1, s2, cart, ks, alloc, amiga=None, menu=None,
                profile_always=False, amiga_name=b'Workbench', hw=b'', mods=(), hfs_blocks=HFS_BLOCKS):
    """the boot disk without the contents of the Amiga partition: (hfswrite.Volume of the whole image up to there, layout dict)"""
    hfs_name, pay_name = b'AmigaOS', b'AmigaOS Boot'
    drv_part, drv_entry, ddm_blk = load_driver(driver)
    s2, hw = rom_parts(s2, hw, ks)
    named = build_sum(s1, s2, cart, menu, hw, mods)
    pay, cart_off, ks_off = payload(bytearray(s2), cart, ks, alloc, hw)
    pay_start = HFS_START + hfs_blocks
    part, lay = payload_part(pay, menu, pay_start, hw=hw, mods=mods)
    total = pay_start + lay['blocks']
    ami_start = ami_blocks = 0
    if amiga:
        asz = os.path.getsize(amiga)
        assert asz % B == 0, 'Amiga partition image must be whole 512-byte blocks'
        with open(amiga, 'rb') as f:
            assert f.read(3) == b'DOS', 'Amiga partition image must start with an AmigaDOS boot block'
        ami_start = (total + 2047) // 2048 * 2048
        ami_blocks = asz // B
        total = ami_start + ami_blocks
    hfs, rpt = boot_volume(s1, s2, cart_off, lay, hfs_name, profile_always, hfs_blocks,
                           states=STATES if hfs_blocks >= HFS_BLOCKS else 0, build=named)
    n = 5 if amiga else 4
    m = bytearray(63 * B)
    m[0:B] = pm_entry(1, 63, b'Apple', b'Apple_partition_map', 0x37, n)
    struct.pack_into('>I', drv_entry, 4, n)
    m[B:2 * B] = drv_entry
    m[2 * B:3 * B] = pm_entry(HFS_START, hfs_blocks, hfs_name, b'Apple_HFS', 0xB7, n)
    m[3 * B:4 * B] = pm_entry(pay_start, lay['blocks'], pay_name, b'AOS31_Payload', 0x33, n)
    if amiga:
        m[4 * B:5 * B] = pm_entry(ami_start, ami_blocks, amiga_name, b'AOS31_FFS', 0x33, n)
    struct.pack_into('>I', ddm_blk, 4, total)
    at = (lay['rpt'] - pay_start) * B
    part[at:at + B] = rpt
    img = HW.Volume((ami_start if amiga else total) * B, [(0, ddm_blk), (B, m), (DRV_START * B, drv_part)]
                    + [(HFS_START * B + p, d) for p, d in hfs.parts] + [(pay_start * B, part)])
    lay.update(total=total, cart_off=cart_off, ks_off=ks_off, cart_len=len(cart), ami_start=ami_start,
               ami_blocks=ami_blocks, driver_len=len(drv_part), hfs_blocks=hfs_blocks, build=named)
    return img, lay


def main(argv):
    argv = list(argv)
    if argv[1:2] == ['--romdata']:
        ext = rd(argv[argv.index('--ext') + 1]) if '--ext' in argv else b''
        d = rom_data(rd(argv[2]) + ext, KSD_ROOM)
        with open(argv[3], 'wb') as f: f.write(d)
        print('ROM data %s: %d bytes, %d sites, %d Line-A sites' % (argv[3], len(d), struct.unpack_from('>H', d, 20)[0],
                                                                     struct.unpack_from('>H', d, 22)[0]))
        return
    menu = None
    if '--menu' in argv:
        i = argv.index('--menu')
        menu = rd(argv[i + 1])
        del argv[i:i + 2]
    mods = []
    for opt in ('--drives', '--folder', '--macfs', '--kick', '--akiko', '--chunky', '--save', '--chips', '--pad', '--diskcache'):
        mods.append(None)
        if opt in argv:
            i = argv.index(opt)
            mods[-1] = rd(argv[i + 1])
            del argv[i:i + 2]
    hfs_blocks = HFS_BLOCKS
    if '--hfs-mb' in argv:
        i = argv.index('--hfs-mb')
        mb = ''.join(argv[i + 1:i + 2])
        if not (mb.isascii() and mb.isdigit() and HFS_MB[0] <= int(mb) <= HFS_MB[1]): sys.exit('Not accepted: --hfs-mb %s (%d to %d)' % ((mb,) + HFS_MB))
        hfs_blocks = int(mb) * 2048
        del argv[i:i + 2]
    hw = b''
    ext = b''
    if '--ext' in argv:
        i = argv.index('--ext')
        ext = rd(argv[i + 1])
        assert len(ext) == 0x80000, 'extension image must be 512K'
        del argv[i:i + 2]
    if '--hwtest' in argv:
        i = argv.index('--hwtest')
        hw = rd(argv[i + 1])
        del argv[i:i + 2]
    profile_always = '--profile-always' in argv
    argv = [a for a in argv if a != '--profile-always']
    driver, s1p, s2p, cartp, ksp, alloc_s, out = argv[1:8]
    amiga = argv[8] if len(argv) > 8 and argv[8] else None
    lay = build_image(driver, rd(s1p), rd(s2p), rd(cartp), rd(ksp) + ext, int(alloc_s, 0), out, amiga,
                      menu=menu, profile_always=profile_always, hw=hw, mods=mods, hfs_blocks=hfs_blocks)
    print('image %s: %d blocks (%.1f MB); HFS %d+%d; payload LBA %d, %d blocks, %d bytes; cart %d bytes at +%#x, ks at +%#x; menu module LBA %d, %d blocks; hwtest LBA %d, %d bytes; scratch LBA %d; report table LBA %d; settings LBA %d; build %s%s'
          % (out, lay['total'], lay['total'] * B / 1048576, HFS_START, lay['hfs_blocks'], lay['start'], lay['pay_blocks'], lay['file_len'],
             lay['cart_len'], lay['cart_off'], lay['ks_off'], lay['mod'], lay['mod_blocks'], lay['hw'], lay['hw_len'], lay['scratch'], lay['rpt'], lay['cfg'], lay['build'],
             ('; AOS31_FFS partition LBA %d, %d blocks' % (lay['ami_start'], lay['ami_blocks'])) if amiga else ''))


if __name__ == '__main__':
    main(sys.argv)