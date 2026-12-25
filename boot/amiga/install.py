#!/usr/bin/env python3
"""install.py <hdf> [--build DIR]: put ShutDown, Floppy and LoadRecords on an AmigaOS Workbench volume image.
  C/ShutDown                the Shell command (../out/ShutDown: make shutdown)
  Shut Down, Shut Down.info  the same program as a Workbench tool in the volume's root drawer; the
                             icon is the volume's System/NoFastMem.info (a tool icon) without default tool
                             and tool types, unplaced (NO_ICON_POSITION), its picture kept (tool_icon)
  C/Floppy                  disk images into the floppy drives DF0:-DF3: (../out/Floppy: make floppy;
                             left out when not built)
  Tools/Floppy, Tools/Floppy.info  Floppy as a Workbench tool with the same icon: icons selected with it
                             go into DF0:, DF1:, ...; started alone it opens a file requester for DF0:
  C/LoadRecords             the program records of ENV:Records handed to the Kickstart extension (../out/LoadRecords:
                             make loadrecords; left out when not built); its line "C:LoadRecords" goes into
                             S:Startup-Sequence after both the copy of ENVARC: to RAM:ENV and the Assign of ENV:, once, and after the
                             EndIF of the IFs they stand in (ClassicWB: without them when L:env-handler is there)
                             (docs/bootmenu.md "Program records"); a Startup-Sequence without them is left as it is,
                             with a note
Written in this process through amitools' Python modules (../amivol.py).
--build DIR: ShutDown, Floppy and LoadRecords from that build directory (make O=DIR shutdown floppy loadrecords, as
"make RELEASE=1 parts" puts them in out/release) instead of ../out.
Usage: python3 -I install.py work/test.hdf [--build out/release]"""
import os, re, struct, sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.append(os.path.dirname(HERE))
import amivol

TEMPLATE = 'System/NoFastMem.info'
STARTUP = 'S/Startup-Sequence'
RECORDS_LINE = 'C:LoadRecords'
NEWICON = b"*** DON'T EDIT THE FOLLOWING LINES!! ***"


def startup_with_records(text):
    """the Startup-Sequence with RECORDS_LINE after the later of its ENVARC: copy and its "Assign ENV:" (Workbench 3.1:
    "C:Copy >NIL: ENVARC: RAM:ENV ALL NOREQ", then "Assign >NIL: ENV: RAM:ENV"); unchanged when a LoadRecords line is
    there; None when either line is missing. Lines inside an IF: after its EndIF, so that the line runs on every path"""
    lines = text.split('\n')
    if any(re.match(r'\s*(C:)?LoadRecords\b', l, re.I) for l in lines): return text
    copy = [i for i, l in enumerate(lines) if re.match(r'\s*(C:)?Copy\b.*\bENVARC:', l, re.I)]
    assign = [i for i, l in enumerate(lines) if re.match(r'\s*(C:)?Assign\s+(>\S+\s+)?ENV:\s', l, re.I)]
    if not copy or not assign: return None
    at = max(copy[0], assign[0]) + 1
    word = lambda l, w: bool(re.match(r'\s*(C:)?%s(\s|;|$)' % w, l, re.I))
    deep = 0
    for i, l in enumerate(lines):
        if i >= at and not deep: break
        deep = max(0, deep + word(l, 'IF') - word(l, 'EndIF'))
        at = max(at, i + 1)
    if deep: return None
    return '\n'.join(lines[:at] + [RECORDS_LINE] + lines[at:])


def tool_icon(d, more=(), stack=8192, project=b''):
    """workbench/workbench.h DiskObject (78 bytes, no DrawerData for a tool), then the gadget images, default tool,
    tool types and tool window, which are dropped, but for the picture that newer icons keep there: the tool types of
    NewIcons from their first line on, and the "FORM" of OS 3.5 after everything else (the gadget images of such an
    icon may be 4 x 4 pixels). more: tool types of its own; stack: do_StackSize; project: a
    project's icon instead, with this default tool."""
    assert d[:2] == b'\xe3\x10' and struct.unpack_from('>I', d, 66)[0] == 0
    def image_end(p):
        w, h, depth = struct.unpack_from('>hhh', d, p + 4)
        return p + 20 + (((w + 15) // 16) * 2 * h * depth if struct.unpack_from('>I', d, p + 10)[0] else 0)
    p = 78
    render, select = struct.unpack_from('>II', d, 22)
    if render: p = image_end(p)
    if select: p = image_end(p)
    out = bytearray(d[:p])
    has_tool, has_types, has_window = (struct.unpack_from('>I', d, o)[0] for o in (50, 54, 70))
    text_end = lambda q: q + 4 + struct.unpack_from('>I', d, q)[0]
    if has_tool: p = text_end(p)
    types = []
    if has_types:
        n, p = struct.unpack_from('>I', d, p)[0] // 4 - 1, p + 4
        for _ in range(n): types.append(d[p:text_end(p)]); p = text_end(p)
    if has_window: p = text_end(p)
    names = [t[4:].split(b'\0')[0] for t in types]
    types = types[max(0, names.index(NEWICON) - (names[names.index(NEWICON) - 1:names.index(NEWICON)] == [b' '])):] if NEWICON in names else []
    own = [t.encode('latin-1') + b'\0' for t in more]
    types = [struct.pack('>I', len(t)) + t for t in own] + types
    out[48] = 4 if project else 3                        # do_Type WBPROJECT, WBTOOL
    struct.pack_into('>II', out, 50, 1 if project else 0, 1 if types else 0)     # do_DefaultTool, do_ToolTypes
    if project: out += struct.pack('>I', len(project) + 1) + project + b'\0'
    struct.pack_into('>I', out, 70, 0)                   # do_ToolWindow
    struct.pack_into('>ii', out, 58, -0x80000000, -0x80000000)   # do_CurrentX/Y: NO_ICON_POSITION
    struct.pack_into('>I', out, 74, stack)               # do_StackSize
    if types: out += struct.pack('>I', 4 * (len(types) + 1)) + b''.join(types)
    if d[p:p + 4] == b'FORM': out += d[p:]
    return bytes(out)

def install(vol, prog=os.path.join(HERE, '../out/ShutDown'), floppy=os.path.join(HERE, '../out/Floppy'),
            records=os.path.join(HERE, '../out/LoadRecords')):
    """vol: an open amivol.Volume (or an object with its methods); raises amivol.VolError"""
    icon = tool_icon(vol.read(TEMPLATE))
    shutdown = open(prog, 'rb').read()
    files = [(shutdown, 'C/ShutDown'), (shutdown, 'Shut Down'), (icon, 'Shut Down.info')]
    if os.path.exists(floppy):
        fl = open(floppy, 'rb').read()
        files += [(fl, 'C/Floppy'), (fl, 'Tools/Floppy'), (icon, 'Tools/Floppy.info')]
    if os.path.exists(records):
        text = vol.read(STARTUP).decode('latin-1') if vol.exists(STARTUP) else ''
        new = startup_with_records(text)
        files.append((open(records, 'rb').read(), 'C/LoadRecords'))
        if new is None:                                  # C:LoadRecords then runs only when started by hand
            print('  Not added: the line %s (no copy of ENVARC: or Assign of ENV: in S:Startup-Sequence)' % RECORDS_LINE)
        elif new != text:
            files.append((new.encode('latin-1'), STARTUP))
    for data, dst in files:
        vol.replace(dst, data) if dst == STARTUP else (vol.delete(dst), vol.write(dst, data))
        print('  %s' % dst)

def main():
    argv = sys.argv[1:]
    build = os.path.join(HERE, '../out')
    if argv[1:2] == ['--build'] and len(argv) == 3: build = argv.pop(2); argv.pop(1)
    if len(argv) != 1 or argv[0].startswith('-'): sys.exit(__doc__)
    try:
        with amivol.Volume(argv[0]) as vol:
            install(vol, os.path.join(build, 'ShutDown'), os.path.join(build, 'Floppy'), os.path.join(build, 'LoadRecords'))
    except amivol.VolError as e:
        sys.exit(str(e))
    except FileNotFoundError as e:
        sys.exit('Not found: %s (make shutdown)' % e.filename)

if __name__ == '__main__':
    main()
