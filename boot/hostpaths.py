"""hostpaths.py: where this project's hosts keep what the image tool and the install scripts take when no option names it. The packed tool
(../tools/pack.py) has the same names, all empty: there every file is the user's to name."""
import platform

VENV = '/Volumes/osport/common/venv' + ('-arm64' if platform.machine() == 'arm64' else '')      # this host's amitools
AMINET = '/Volumes/osport/resources/soft/amigaos/m68k/aminet/'                # the archives of Aminet
P96 = '/Volumes/osport/resources/soft/amigaos/m68k/Picasso96-2.0/Picasso96Install'
