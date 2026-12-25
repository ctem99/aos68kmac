#!/usr/bin/env python3
"""install.py <hdf> [displayid-hex [depth [width height]]]: put Picasso96 2.0 + Mac.card on an AmigaOS volume image, the way
InstallPicasso96 (Picasso96 2.0) does for one board, and make Workbench use the card's mode.
  Libs/Picasso96/rtg.library, emulation.library, fastlayers.library, Mac.card; Libs/Picasso96API.library
  Devs/Monitors/Mac (+ .info: the installer's tooltypes, BOARDTYPE=Mac)   = the Picasso96 monitor driver
  Devs/Monitors/Mac2 to Mac5 (+ .info)            = the same program for the Mac's further displays: rtg.library sets up one
      board per monitor file; not in the display chain, and QUIET: a file without a display ends without a message
  Classes/DataTypes/picture.datatype (43.41; a V40 one is kept as picture.datatype.old, one of V44 or above, OS 3.5's
      and later, stays in its place: both as the installer does)
  Prefs/Env-Archive/Picasso96/*: the installer's defaults, but DoNotSetMMU = Yes (the cartridge owns the MMU;
      video is under DTT1)
  Prefs/Env-Archive/Sys/screenmode.prefs          = the card's 8-bit mode (displayid 50001000; the further displays
      have 50011000, 50021000, 50031000, 50041000 + the offset of their depth)
No Devs:Picasso96Settings: Mac.card sets BIF_INTERNALMODESONLY and registers its own mode, so rtg.library
neither loads a settings file nor adds the Picasso96Mode edit mode for this board (Picasso96Mode is not
installed for the same reason).
Usage: python3 -I install.py work/test.hdf   (needs ../out/p96/Mac.card: make -C p96; MAC_CARD = another
Mac.card, e.g. ../out/release/p96/Mac.card)
P96_INSTALL = the Picasso96Install drawer of the Picasso96 2.0 archive. Written in this process through amitools'
Python modules (../amivol.py)."""
import os, struct, sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.append(os.path.dirname(HERE))
import amivol, hostpaths
from hosttool import rom_tag_version as lib_version

P96 = os.environ.get('P96_INSTALL', hostpaths.P96)

# InstallPicasso96 P_InstallCard (new install): the shipped icon plus these tooltypes; SettingsFile is left
# out since no settings file is used
TOOLTYPES = ['(DisplayChain=Yes)', 'IgnoreMask=Yes', '(SoftSprite=Yes)', '(BigSprite=Yes)', '(BorderBlank=Yes)',
             'BoardType=Mac']
# the further displays (at most four: ../boards.h BRD_MAX), each on a monitor of its own
FURTHER = ['Mac%d' % n for n in range(2, 6)]
FURTHER_TOOLTYPES = ['DisplayChain=No'] + TOOLTYPES[1:] + ['QUIET']
# InstallPicasso96 P_Environment
ENV = [('AmigaVideo', '15kHz'), ('BlackSwitching', 'No'), ('DirectColorMask', 'No'), ('DoNotSetMMU', 'Yes'),
       ('ShowModes', 'Essential'), ('PlanarOnlyDIPFDBUF', 'No'), ('PlanesToFast', 'No'), ('EnableBootVGA', 'No'),
       ('DisableAmigaBlitter', 'No')]

def icon_with_tooltypes(src, tts):
    """src: the data of a .info file: workbench/workbench.h DiskObject (78 bytes; WBTOOL, no DrawerData), the
    gadget images, the default tool string, then the tooltype array (u32 (n+1)*4, per string u32 length with
    NUL + bytes): the array is replaced (created if missing), whatever follows it is kept."""
    d = bytes(src)
    assert d[:2] == b'\xe3\x10' and struct.unpack_from('>I', d, 66)[0] == 0
    def image_end(p):
        w, h, depth = struct.unpack_from('>hhh', d, p + 4)
        return p + 20 + (((w + 15) // 16) * 2 * h * depth if struct.unpack_from('>I', d, p + 10)[0] else 0)
    p = 78
    render, select = struct.unpack_from('>II', d, 22)
    if render: p = image_end(p)
    if select: p = image_end(p)
    if struct.unpack_from('>I', d, 50)[0]:
        p += 4 + struct.unpack_from('>I', d, p)[0]
    q = p
    if struct.unpack_from('>I', d, 54)[0]:
        n = struct.unpack_from('>I', d, q)[0] // 4 - 1
        q += 4
        for _ in range(n): q += 4 + struct.unpack_from('>I', d, q)[0]
    out = bytearray(d[:p])
    struct.pack_into('>I', out, 54, 1)
    out += struct.pack('>I', (len(tts) + 1) * 4)
    for t in tts:
        b = t.encode() + b'\0'
        out += struct.pack('>I', len(b)) + b
    return bytes(out + d[q:])

def screenmode_prefs(mode_id, w, h, depth):
    """prefs/screenmode.h: FORM PREF, PRHD (6 bytes), SCRM (ULONG reserved[4], DisplayID, UWORD width, height, depth, control)."""
    prhd = b'PRHD' + struct.pack('>I', 6) + bytes(6)
    scrm = b'SCRM' + struct.pack('>I', 28) + struct.pack('>4I I 4H', 0, 0, 0, 0, mode_id, w, h, depth, 0)
    body = b'PREF' + prhd + scrm
    return b'FORM' + struct.pack('>I', len(body)) + body

PDT_OLD, PDT_KEEP = 43, 44              # picture.datatype: below the first kept as .old, from the second on left alone

# the files taken from the archive's Picasso96Install drawer (paths in it)
P96_FILES = ['Libs/Picasso96/rtg.library', 'Libs/Picasso96/emulation.library', 'Libs/Picasso96/fastlayers.library',
             'Libs/Picasso96API.library', 'Devs/Monitors/Picasso96', 'Devs/Monitors/Picasso96.info',
             'Classes/DataTypes/picture.datatype']

def install(vol, mode_id=0x50001000, depth=8, width=640, height=480, card=None, p96=None):
    """vol: an open amivol.Volume (or an object with its methods); card: the Mac.card file (default MAC_CARD,
    else ../out/p96/Mac.card); p96: a function giving the data of each name of P96_FILES (default: the file of
    that name in the drawer P96); raises amivol.VolError, or OSError for a host file that cannot be read"""
    def host(name):
        assert name in P96_FILES
        if p96: return p96(name)
        return open(os.path.join(P96, name), 'rb').read()
    card = card or os.environ.get('MAC_CARD') or os.path.join(HERE, '../out/p96/Mac.card')
    files = [
        (host('Libs/Picasso96/rtg.library'), 'Libs/Picasso96/rtg.library'),
        (host('Libs/Picasso96/emulation.library'), 'Libs/Picasso96/emulation.library'),
        (host('Libs/Picasso96/fastlayers.library'), 'Libs/Picasso96/fastlayers.library'),
        (open(card, 'rb').read(), 'Libs/Picasso96/Mac.card'),
        (host('Libs/Picasso96API.library'), 'Libs/Picasso96API.library'),
        (host('Devs/Monitors/Picasso96'), 'Devs/Monitors/Mac'),
        (icon_with_tooltypes(host('Devs/Monitors/Picasso96.info'), TOOLTYPES), 'Devs/Monitors/Mac.info'),
        (host('Classes/DataTypes/picture.datatype'), 'Classes/DataTypes/picture.datatype'),
    ] + [f for n in FURTHER for f in (
        (host('Devs/Monitors/Picasso96'), 'Devs/Monitors/' + n),
        (icon_with_tooltypes(host('Devs/Monitors/Picasso96.info'), FURTHER_TOOLTYPES), 'Devs/Monitors/%s.info' % n))
    ] + [(v.encode(), 'Prefs/Env-Archive/Picasso96/' + n) for n, v in ENV] + [
        (screenmode_prefs(mode_id, width, height, depth), 'Prefs/Env-Archive/Sys/screenmode.prefs'),
    ]
    for d in ('Libs/Picasso96', 'Prefs/Env-Archive/Picasso96'):
        vol.makedir(d)
    # P_InstallPDT: an older (< V43) picture.datatype is kept as picture.datatype.old, a V44 one or above left alone
    pdt = 'Classes/DataTypes/picture.datatype'
    if vol.exists(pdt):
        old = vol.read(pdt)
        if lib_version(old) < PDT_OLD and not vol.exists(pdt + '.old'):
            vol.write(pdt + '.old', old)
            print('  %s.old' % pdt)
        if lib_version(old) >= PDT_KEEP: files = [f for f in files if f[1] != pdt]
    for data, dst in files:
        vol.delete(dst)
        vol.write(dst, data)
        print('  %s' % dst)

def main():
    a = sys.argv[1:]
    if not 1 <= len(a) <= 5 or a[0].startswith('-'): sys.exit(__doc__)
    mode_id = int(a[1], 16) if len(a) > 1 else 0x50001000
    depth = int(a[2]) if len(a) > 2 else 8
    width = int(a[3]) if len(a) > 3 else 640
    height = int(a[4]) if len(a) > 4 else 480
    try:
        with amivol.Volume(a[0]) as vol:
            install(vol, mode_id, depth, width, height)
    except amivol.VolError as e:
        sys.exit(str(e))
    except OSError as e:
        sys.exit('Not read: %s (%s)' % (e.filename, e.strerror))

if __name__ == '__main__':
    main()
