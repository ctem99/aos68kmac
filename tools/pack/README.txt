aos68kmac: image tool for AmigaOS on a 68040 Macintosh
======================================================

Functions      bootable hard drives (image files for a BlueSCSI or qemu, or an attached drive), installer CDs, block copy of
               disks, export and change of the Kickstart in a file
Input          files supplied by the user
Not contained  Kickstart, Workbench, Picasso96, Mac ROM, AROS
Network        used only by the download of AROS, when it is chosen


Start of the window
-------------------

macOS     double click on aos68kmac.command
Windows   double click on aos68kmac.bat
Linux     sh aos68kmac.command

Requirements   Python 3.7 or later with tkinter and Tk 8.6 or later (python.org; on Linux the package python3-tk)
Not needed     compiler, other Python packages

Python 3 of Apple's command line tools: Tk 8.5; command line only, not the window.

Start in Terminal, for a downloaded aos68kmac.command that macOS does not open:

    sh aos68kmac.command


Command line
------------

    python3 wrapper.py                   the commands
    python3 wrapper.py COMMAND --help    the options of one command

    build     an image with one volume
    drive     a hard drive with any number of partitions, in an image file or on an attached disk
    cd        an installer CD
    aros      AROS for 68k Amigas, ROM and system: download from the AROS project, or a package that is there
    copy      a copy of a disk; copy --list: the disks that may be written to
    qemu      the qemu command of an image or an installer CD
    list, export, edit    the Kickstart in a file

Attached hard drives: macOS only. Image files: every host.


Files written
-------------

Destination       the files named by the user
AROS              the drawer AROS beside wrapper.py, made by its download
Settings          the drawer aos68kmac-settings beside wrapper.py, made when the window first saves its settings
Temporary files   removed at the end
Removal           deletion of this drawer


The drawer lib
--------------

Needed by wrapper.py; no file in it is started separately.

    lib/wrapper, lib/boot    the modules of the tool and the compiled parts for the Mac
    lib/amitools               part of amitools, with its licence (COPYING) and origin (ORIGIN.txt)

Source, documents and state of the project: https://github.com/ctem99/aos68kmac
