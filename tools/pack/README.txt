aos68kmac: AmigaOS on a 68040 Macintosh, the image tool
=======================================================

The tool makes bootable hard drives (image files for a BlueSCSI or qemu, or an attached drive) and installer CDs from files
that you supply, copies disks block by block, and exports and changes the Kickstart in a file. None of the files you supply is
part of this folder: no Kickstart, no Workbench, no Picasso96, no Mac ROM.


Start of the window
-------------------

macOS     double-click aos68kmac.command
Windows   double-click aos68kmac.bat
Linux     sh aos68kmac.command

Needed: Python 3.9 or later with tkinter and Tk 8.6 or later (python.org; on Linux the package python3-tk). The python3 that
comes with Apple's command line tools has Tk 8.5: it runs the command line below, not the window. A compiler, other Python
packages and a network are not needed.

If macOS does not open a downloaded aos68kmac.command, start the window in Terminal:

    sh aos68kmac.command


Command line
------------

    python3 aosmac.py                   the commands
    python3 aosmac.py COMMAND --help    the options of one command

    build     an image with one volume
    drive     a hard drive with any number of partitions, in an image file or on an attached disk
    cd        an installer CD
    copy      a copy of a disk; copy --list shows the disks that may be written to
    qemu      the qemu command of an image or an installer CD
    list, export, edit    the Kickstart in a file

Hard drives are read and written on macOS only; image files on every system.


What it writes
--------------

The files that you name as the destination, and the window's settings: the folder aos68kmac-settings beside aosmac.py, made when
the window saves them first. Temporary files are removed at the end. To remove the tool, delete this folder.


The folder lib
--------------

What aosmac.py needs, nothing in it is started on its own:

    lib/aos68kmac, lib/boot    the modules of the tool and the compiled parts for the Mac
    lib/boot/rom/aros          the AROS ROM, used without a Kickstart, with its licence (LICENSE, NOTICE.md, ACKNOWLEDGEMENTS)
    lib/amitools               part of amitools, with its licence (COPYING) and origin (ORIGIN.txt)

Source, documents and state of the project: https://github.com/ctem99/aos68kmac
