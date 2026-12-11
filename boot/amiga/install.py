#!/usr/bin/env python3
"""install.py <hdf> [--build DIR]: put ShutDown, Floppy and LoadRecords on an AmigaOS Workbench volume image.
  C/ShutDown                the Shell command (../out/ShutDown: make shutdown)
  Shut Down, Shut Down.info  the same program as a Workbench tool in the volume's root drawer; the
                             icon is the volume's System/NoFastMem.info (Workbench 3.1, a tool icon)
                             without default tool and tool types, unplaced (NO_ICON_POSITION)
  C/Floppy                  disk images into the floppy drives DF0:-DF3: (../out/Floppy: make floppy;
                             left out when not built)
  Tools/Floppy, Tools/Floppy.info  Floppy as a Workbench tool with the same icon: icons selected with it
                             go into DF0:, DF1:, ...; started alone it opens a file requester for DF0:
  C/LoadRecords             the program records of ENV:Records handed to the Kickstart extension (../out/LoadRecords:
                             make loadrecords; left out when not built); its line "C:LoadRecords" goes into
                             S:Startup-Sequence after both the copy of ENVARC: to RAM:ENV and the Assign of ENV:, once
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


def startup_with_records(text):
    """the Startup-Sequence with RECORDS_LINE after the later of its ENVARC: copy and its "Assign ENV:" (Workbench 3.1:
    "C:Copy >NIL: ENVARC: RAM:ENV ALL NOREQ", then "Assign >NIL: ENV: RAM:ENV"); unchanged when a LoadRecords line is
    there; None when either line is missing"""
    lines = text.split('\n')
    if any(re.match(r'\s*(C:)?LoadRecords\b', l, re.I) for l in lines): return text
    copy = [i for i, l in enumerate(lines) if re.match(r'\s*(C:)?Copy\b.*\bENVARC:', l, re.I)]
    assign = [i for i, l in enumerate(lines) if re.match(r'\s*(C:)?Assign\s+(>\S+\s+)?ENV:\s', l, re.I)]
    if not copy or not assign: return None
    at = max(copy[0], assign[0]) + 1
    return '\n'.join(lines[:at] + [RECORDS_LINE] + lines[at:])


def tool_icon(d):
    """workbench/workbench.h DiskObject (78 bytes, no DrawerData for a tool), then the gadget images;
    the default tool and tool type data that follow are dropped."""
    assert d[:2] == b'\xe3\x10' and struct.unpack_from('>I', d, 66)[0] == 0
    def image_end(p):
        w, h, depth = struct.unpack_from('>hhh', d, p + 4)
        return p + 20 + (((w + 15) // 16) * 2 * h * depth if struct.unpack_from('>I', d, p + 10)[0] else 0)
    p = 78
    render, select = struct.unpack_from('>II', d, 22)
    if render: p = image_end(p)
    if select: p = image_end(p)
    out = bytearray(d[:p])
    out[48] = 3                                          # do_Type WBTOOL
    struct.pack_into('>II', out, 50, 0, 0)               # do_DefaultTool, do_ToolTypes
    struct.pack_into('>ii', out, 58, -0x80000000, -0x80000000)   # do_CurrentX/Y: NO_ICON_POSITION
    struct.pack_into('>I', out, 74, 8192)                # do_StackSize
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
        text = vol.read(STARTUP).decode('latin-1')
        new = startup_with_records(text)
        files.append((open(records, 'rb').read(), 'C/LoadRecords'))
        if new is None:                                  # C:LoadRecords then runs only when started by hand
            print('  Not added: the line %s (no copy of ENVARC: or Assign of ENV: in S:Startup-Sequence)' % RECORDS_LINE)
        elif new != text:
            files.append((new.encode('latin-1'), STARTUP))
    for data, dst in files:
        vol.delete(dst)
        vol.write(dst, data)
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
