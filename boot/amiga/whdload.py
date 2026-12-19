#!/usr/bin/env python3
"""whdload.py <hdf>: the WHDLoad options the cartridge needs, on an AmigaOS volume image.
  NoMMU      WHDLoad leaves the MMU as it finds it: the cartridge's translation tables carry the
             custom-chip and CIA write trap (cart/chip.c); WHDLoad's own tables map those pages as
             plain memory. Set in S:WHDLoad.prefs (read at every WHDLoad start) and as a tool type.
  NoVBRMove  the installed program runs with VBR 0, on the vector table at address 0, whose access
             fault, trace and Mac interrupt slots the cartridge guards (cart/vbr.c); with WHDLoad's
             own vector table the Mac interrupts went through it to the program's vectors before
             the program had set them. WHDLoad 18.2 and 20.1 do not take this option from S:WHDLoad.prefs
             ("error parsing global configuration file"; WHDLoad's Docs/en/opt.html: Local only), so it
             goes into the tool types.
On every volume:
  Storage/WHDLoad (+ .info)      WHDLoad.prefs with NoMMU, and ReadMe, which says where both options go: for a
                                 system that gets WHDLoad later. Icons: the volume's Storage/Printers.info, and for
                                 the two texts System/NoFastMem.info's picture with MultiView (text_icon)
On a volume with C/WHDLoad also:
  S/WHDLoad.prefs                a commented-out ";NoMMU" is switched on in place, a missing one added at the
                                 end, a missing file is the one of Storage/WHDLoad
  tool types                     every project icon on the volume whose default tool is WHDLoad gets both options (a
                                 commented-out "(NoMMU)" style entry is left alone and the option added)
Games started from a Shell need the options on the command line ("WHDLoad Game.slave NoVBRMove").
Icon layout: workbench/workbench.h DiskObject (78 bytes), OldDrawerData (56 bytes) for drawers, the
gadget images, default tool, tool types, tool window, DrawerData2 (revision 1 drawers), then
anything else (NewIcon/GlowIcon data) kept as it is.
Written in this process through amitools' Python modules (../amivol.py).
Usage: python3 -I whdload.py work/games.hdf"""
import importlib.util, os, struct, sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.append(os.path.dirname(HERE))
import amivol

PROGRAM = 'C/WHDLoad'
PREFS = 'S/WHDLoad.prefs'
STORE = 'Storage/WHDLoad'
TOOLTYPES = ('NoMMU', 'NoVBRMove')
PREFS_TEXT = '; global configuration file for WHDLoad, searched as "S:whdload.prefs"\nNoMMU\n'
README = """WHDLoad on this system

WHDLoad needs two options here: NoMMU and NoVBRMove.

1. Copy the file WHDLoad.prefs of this drawer to S:, or add the line NoMMU to the
   S:WHDLoad.prefs you have. NoVBRMove is not taken there: WHDLoad refuses the file.
2. Add both options to the tool types of the icon of each program that WHDLoad
   starts. From a Shell: WHDLoad Game.slave NoMMU NoVBRMove

"WHDLoad settings" among the extras of the install CD does both, for every icon that
is on the system at that time. Use it again after new programs have been added.
"""


def parse_icon(d):
    """(fields, end of the parsed part) or None; fields: offsets of default tool / tool types"""
    if len(d) < 78 or d[:2] != b'\xe3\x10': return None
    p = 78
    dtool, ttypes, drawer, toolwin = (struct.unpack_from('>I', d, o)[0] for o in (50, 54, 66, 70))
    if drawer: p += 56
    def image_end(q):
        w, h, depth = struct.unpack_from('>hhh', d, q + 4)
        return q + 20 + (((w + 15) // 16) * 2 * h * depth if struct.unpack_from('>I', d, q + 10)[0] else 0)
    render, select = struct.unpack_from('>II', d, 22)
    if render: p = image_end(p)
    if select: p = image_end(p)
    def string(q):
        n = struct.unpack_from('>I', d, q)[0]
        if q + 4 + n > len(d): raise ValueError('string past the end of the icon')
        return d[q + 4:q + 4 + n].split(b'\0')[0].decode('latin-1'), q + 4 + n
    tool = ''
    if dtool: tool, p = string(p)
    types, tstart = [], p
    if ttypes:
        n = struct.unpack_from('>I', d, p)[0] // 4 - 1
        p += 4
        for _ in range(n):
            s, p = string(p)
            types.append(s)
    return {'tool': tool, 'types': types, 'tstart': tstart, 'tend': p, 'had_types': bool(ttypes)}


def with_types(d, info, types):
    blob = struct.pack('>I', 4 * (len(types) + 1))
    for s in types:
        b = s.encode('latin-1') + b'\0'
        blob += struct.pack('>I', len(b)) + b
    out = bytearray(d[:info['tstart']]) + blob + d[info['tend']:]
    if not info['had_types']: struct.pack_into('>I', out, 54, 1)   # do_ToolTypes: present
    return bytes(out)


def text_icon(d):
    """a project icon for a text, opened with MultiView, with the picture of the tool icon d (install.py tool_icon)"""
    spec = importlib.util.spec_from_file_location('amiga_install', os.path.join(HERE, 'install.py'))
    tools = importlib.util.module_from_spec(spec); spec.loader.exec_module(tools)
    out = bytearray(tools.tool_icon(d))
    at, tool = parse_icon(bytes(out))['tstart'], b'SYS:Utilities/MultiView\0'
    out[48] = 4                                          # do_Type WBPROJECT
    struct.pack_into('>I', out, 50, 1)                   # do_DefaultTool
    return bytes(out[:at]) + struct.pack('>I', len(tool)) + tool + bytes(out[at:])


def drawer_icon(d):
    """a drawer's icon, unplaced (NO_ICON_POSITION)"""
    out = bytearray(d)
    struct.pack_into('>II', out, 58, 0x80000000, 0x80000000)
    return bytes(out)


def store(vol):
    vol.makedir('Storage')
    vol.makedir(STORE)
    text = text_icon(vol.read('System/NoFastMem.info'))
    for dst, data in ((STORE + '.info', drawer_icon(vol.read('Storage/Printers.info'))),
                      (STORE + '/WHDLoad.prefs', PREFS_TEXT.encode('latin-1')), (STORE + '/WHDLoad.prefs.info', text),
                      (STORE + '/ReadMe', README.encode('latin-1')), (STORE + '/ReadMe.info', text)):
        vol.delete(dst)
        vol.write(dst, data)
        print('  %s' % dst)


def icons(vol):
    done = 0
    for p in vol.files():
        if not p.lower().endswith('.info'): continue
        d = vol.read(p)
        try:
            info = parse_icon(d)
        except (struct.error, ValueError):
            print('  %s: not read (icon layout outside workbench/workbench.h DiskObject)' % p)
            continue
        if not info or os.path.basename(info['tool'].replace(':', '/')).lower() != 'whdload': continue
        have = [s.split('=')[0].strip().lower() for s in info['types']]
        add = [o for o in TOOLTYPES if o.lower() not in have]
        if not add:
            print('  %s: set' % p)
            continue
        vol.replace(p, with_types(d, info, add + info['types']))
        print('  %s: %s added' % (p, ', '.join(add)))
        done += 1
    return done


def prefs(vol):
    if not vol.exists(PREFS):
        vol.write(PREFS, PREFS_TEXT.encode('latin-1'))
        print('%s: not on the volume, created' % PREFS)
        return
    old = vol.read(PREFS).decode('latin-1')
    lines = old.split('\n')
    if lines[-1] == '': lines.pop()
    word = lambda l: (l.split(';')[0].split() or [''])[0].lower()
    lines = [l for l in lines if word(l) != 'novbrmove']   # refused there
    opt, off = 'NoMMU', None
    if any(word(l) == opt.lower() for l in lines): state = 'set'
    else:
        off = next((i for i, l in enumerate(lines) if l.strip().startswith(';') and word(l.strip()[1:]) == opt.lower()), None)
        if off is None: lines.append(opt)
        else: lines[off] = lines[off].replace(';', '', 1)
        state = 'added' if off is None else 'switched on'
    new = '\n'.join(lines) + '\n'
    if state != 'set' or len(lines) < old.count('\n'): vol.replace(PREFS, new.encode('latin-1'))
    print('%s: %s %s' % (PREFS, opt, state))


def install(vol):
    """vol: an open amivol.Volume (or an object with its methods); raises amivol.VolError; returns the icons changed, None
    on a volume without WHDLoad"""
    store(vol)
    if not vol.exists(PROGRAM): return None
    prefs(vol)
    return icons(vol)


def main():
    if len(sys.argv) != 2: sys.exit(__doc__.split('\n')[-1])
    try:
        with amivol.Volume(sys.argv[1]) as vol: n = install(vol)
    except amivol.VolError as e:
        sys.exit(str(e))
    print('WHDLoad icons changed: %d' % n if n is not None else 'Not on the volume: %s; its settings are in %s' % (PROGRAM, STORE))


if __name__ == '__main__':
    main()
