#!/usr/bin/env python3
"""install.py <hdf>: Macintosh Software Support (../docs/macintosh-software.md) on an AmigaOS volume image:
  C/OpenMacProgram        opens the programs and documents of Mac volumes, whose icons name it (../macfs/icons.c)
  C/MacProgramNames       names of Mac programs in the Shell (hook.c)
  S/User-Startup          the line "C:MacProgramNames" (added once)
  Prefs/Macintosh Compatibility, .info    the preferences program (../amiga/macprefs.c)
  Devs/DOSDrivers/DOC0    the mount entry of DOC0:, the volume Documents (documents.c), + .info: the volume's own PIPE.info without its tool type ACTIVATE,
                          left out without one
L/MacFileSystem has to be there (../cdfs/install.py). What the programs keep is made by themselves: SYS:Macintosh, ENVARC:Macintosh. The way back:
OpenMacProgram REMOVE on the system itself (remove.c).
Written in this process through amitools' Python modules (../amivol.py).
Usage: python3 -I macprog/install.py work/test.hdf"""
import os, sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.append(os.path.dirname(HERE))
import amivol

BUILD = os.path.join(HERE, 'out')
MARK = 'C/MacProgramNames'              # C/OpenMacProgram can be the program that says what is missing (missing.c)
LINE = 'C:MacProgramNames'
STARTUP = 'S/User-Startup'
ENTRY = 'Devs/DOSDrivers/DOC0'
ICON = 'Devs/DOSDrivers/PIPE.info'
PREFS = 'Prefs/Macintosh Compatibility'


def install(vol, build=BUILD):
    """vol: an open amivol.Volume (or an object with its methods); build: the drawer of the programs; raises amivol.VolError, or OSError for a host file
    that cannot be read; returns the bytes written"""
    if not vol.exists('L/MacFileSystem'): raise amivol.VolError('Not found: L/MacFileSystem on %s (cdfs/install.py)' % vol.image)
    put = []
    for name, to in (('OpenMacProgram', 'C/OpenMacProgram'), ('MacProgramNames', 'C/MacProgramNames'), ('MacintoshCompatibility', PREFS), ('MacintoshCompatibility.info', PREFS + '.info')):
        path = os.path.join(build, name)
        if not os.path.exists(path): raise amivol.VolError('Not found: %s (make macprog)' % path)
        with open(path, 'rb') as f: put.append((to, f.read()))
    with open(os.path.join(HERE, 'DOC0'), 'rb') as f: put.append((ENTRY, f.read()))
    if vol.exists(ICON): put.append((ENTRY + '.info', vol.delete_tooltype(vol.read(ICON), 'ACTIVATE')))
    for path, data in put:
        vol.delete(path)
        vol.write(path, data)
        print('  %s' % path)
    old = vol.read(STARTUP).decode('latin-1') if vol.exists(STARTUP) else ''
    if LINE not in old:
        vol.replace(STARTUP, (old + ('' if not old or old.endswith('\n') else '\n') + LINE + '\n').encode('latin-1'))
        print('  %s: %s' % (STARTUP, LINE))
    return sum(len(d) for _, d in put)


def main():
    if len(sys.argv) != 2 or sys.argv[1].startswith('-'): sys.exit(__doc__)
    try:
        with amivol.Volume(sys.argv[1]) as vol: install(vol)
    except amivol.VolError as e: sys.exit(str(e))
    except OSError as e: sys.exit('Not read: %s (%s)' % (e.filename, e.strerror))


if __name__ == '__main__':
    main()
