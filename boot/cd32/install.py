#!/usr/bin/env python3
"""install.py <hdf>: put the CD32 parts on an AmigaOS volume image, for CD32 programs run from a disc in
the first CD-ROM drive (macscsi.device unit 7, mounted as CD0: by cdfs/install.py):
  DEVS:cd.device             out/cd32/cd.device (CD32 cd.device commands on macscsi.device)
  LIBS:freeanim.library      out/cd32/freeanim.library (the CD32 library with no functions)
  C:cdtest                   out/cdtest (cd.device check on the serial console)
  ENVARC:Sys/nv_location     the place where nonvolatile.library keeps programs' saved data: the drawer SYS:Nonvolatile,
                             made with it. A volume that has the file keeps it, and gets no drawer
LIBS:lowlevel.library and LIBS:nonvolatile.library come with the system; their presence is reported.
Written in this process through amitools' Python modules (../amivol.py).
Usage: python3 -I cd32/install.py work/wb.hdf"""
import os, sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.append(os.path.dirname(HERE))
import amivol

OUT = os.path.join(HERE, '..', 'out')
FILES = (('cd32/cd.device', 'DEVS/cd.device'), ('cd32/freeanim.library', 'LIBS/freeanim.library'), ('cdtest', 'C/cdtest'))
# nonvolatile.library reads it as SYS:prefs/env-archive/sys/nv_location: a path that it can lock, up to the first control character
NV_LOCATION, NV_DRAWER = 'Prefs/Env-Archive/Sys/nv_location', 'Nonvolatile'


def install(vol, find=lambda f: os.path.join(OUT, f)):
    """vol: an open amivol.Volume (or an object with its methods); find: the host path of a file of FILES; raises
    amivol.VolError"""
    for src, dst in FILES:
        p = find(src)
        if not os.path.exists(p): raise amivol.VolError('Not installed: %s (not built: make cd32)' % dst)
        with open(p, 'rb') as f: data = f.read()
        vol.delete(dst)
        vol.write(dst, data)
        print('%s: %d bytes' % (dst, len(data)))
    if vol.exists(NV_LOCATION):
        print('%s: kept' % NV_LOCATION)
        return
    parts = NV_LOCATION.split('/')[:-1]
    for d in ['/'.join(parts[:i + 1]) for i in range(len(parts))] + [NV_DRAWER]:
        if not vol.exists(d) and not vol.makedir(d): raise amivol.VolError('Not made: the drawer %s' % d)
    vol.write(NV_LOCATION, b'SYS:%s\n' % NV_DRAWER.encode('latin-1'))
    print('%s: SYS:%s' % (NV_LOCATION, NV_DRAWER))


def main():
    if len(sys.argv) != 2: sys.exit(__doc__.split('\n')[-1])
    try:
        with amivol.Volume(sys.argv[1]) as vol:
            install(vol)
            for lib in ('lowlevel.library', 'nonvolatile.library'):
                print('LIBS/%s: %s' % (lib, 'present' if vol.exists('LIBS/' + lib) else 'missing on the volume'))
    except amivol.VolError as e:
        sys.exit(str(e))


if __name__ == '__main__':
    main()
