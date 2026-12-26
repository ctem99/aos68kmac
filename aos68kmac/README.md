# aosmac.py: the image tool

One Python program, the command line `aosmac.py`: hard drives, installer CDs, copies of disks, Kickstart export and editor. Its window, called
aos68kmac, is opened by the start files beside it: a double click on `aos68kmac.command` (macOS) or `aos68kmac.bat` (Windows), `sh aos68kmac.command`
on Linux. No other file is started on its own.

`aosmac.py build` makes one startup disk image of AmigaOS for a 68040 Macintosh (the Quadra 800) from files supplied
by the user: a Kickstart ROM image, a volume image and Picasso96 2.0, each of them optional. The image is used on a
BlueSCSI card in the Mac, or in qemu's q800 machine with the Mac's ROM. No Amiga or Apple file is part of the tool.

## Use

Requirements: for the compiled parts m68k-elf-gcc and binutils (boot/README.md; boot/docs/release.md "Image tool"),
for the tool Python 3.7 or later with amitools 0.10 (boot/amivol.py), for its window also tkinter with Tk 8.6 or later. The packed tool
("The packed tool" below) holds the compiled parts and amitools and needs Python alone.

    make -C boot RELEASE=1 parts
    python3 aos68kmac/aosmac.py build [--kickstart <rom>] [--hdf <volume.hdf>] [--p96 <archive or drawer>]
                                   [--size <MB>] [--workbench <MB>] [--work <MB>] [--hfs-mb <MB>]
                                   [--kickstarts <file>...] [--media <floppy or CD image>... [--replace-media]]
                                   [--mac-rom <rom> [--qemu <program>] [--script]]
                                   [--to <image or drawer>] [--replace] [--scsi-id 0-6] [--format .hda|.img|.img.gz|.img.zip|.img.xz]
                                   [--mac q800] [--parts <drawer>] [--make-parts]
    python3 aos68kmac/aosmac.py window
    python3 aos68kmac/aosmac.py drive ...            # hard drive with any partitions: boot/docs/install.md "Installation on the host"
    python3 aos68kmac/aosmac.py cd ...               # installer CD: boot/docs/install.md "Install CD"
    python3 aos68kmac/aosmac.py copy ...             # copy of a disk: "Copy" below
    python3 aos68kmac/aosmac.py qemu --mac-rom <rom> (<image> | --cd <install CD> [--disk <image>] [--disk-mb <MB>]) [--scsi-id <ID>]
                                  [--qemu <program>] [--script [--replace]] [--start]
    python3 aos68kmac/aosmac.py list <file> [--name <name>] [--free] [--dump <address> [<bytes>]] [--search <text>]
                                  [--search-bytes <hex>] [--compare <file> [--compare-name <name>]]
    python3 aos68kmac/aosmac.py export <file> --to <file> [--name <name>] [--adapted] [--size 256|512|1024]
                                  [--swap] [--pair] [--replace]
    python3 aos68kmac/aosmac.py edit <file> [--name <name>] <change>... [--whole] [--raw] [--extract <module> <file>]
                                  [--save-changes <file>] [--to <file>] [--replace]

`--make-parts` makes the compiled parts before the image; the compiler is needed.

`list`, `export` and `edit` work on a Kickstart alone and need no compiled parts: "Kickstart export" and "Kickstart editor" below.

## aos68kmac, the window

    aos68kmac.command, aos68kmac.bat                # a double click
    python3 aos68kmac/aosmac.py window

The window builds a preinstalled hard drive, as an image file or on a hard drive attached to this computer, and an installer CD, and copies disks
block by block: the commands drive, cd and copy of aosmac.py, which it runs. The start files take the newest Python 3.7 or later that has
tkinter with Tk 8.6 or later; without one they end with a line that says so. The python3 of Apple's command line tools has Tk 8.5, whose windows stay
empty on a current macOS (27.2.1, 2026-12-24): it runs the command line, not the window.

- Preinstalled Hard Drive: made on this computer from any volume images, with the choices of the installer (boot/docs/install.md "Installation on the host").
  Installer CD: the ISO image that installs on hard drives.
  Either file is used on a BlueSCSI and in qemu with the same bytes; the SCSI ID in the name is that of the drive on a BlueSCSI and in the qemu command.
- Above the tabs: the kind of image, the Macintosh model, and Kickstart Export... and Kickstart Editor..., which open a window each and belong to no
  build. Below them: what is missing or not accepted, the progress, and Build. The tabs, in the order of the work:

  | Tab | Contents |
  |---|---|
  | Volumes | the volume images, one list for both kinds of image; the Kickstart started from |
  | Partitions (not for an installer CD) | sizes, contents and names, the bar |
  | Compatibility | Picasso96, the archives, the additions of each partition (for an installer CD the installer has that choice) |
  | Kickstarts | the files for DEVS:Kickstarts |
  | Floppies and CD (not for an installer CD) | floppy and CD images that start with the hard drive as they are |
  | Destination | an image file or a hard drive |
  | QEMU | Mac ROM, program, Start in QEMU |
  | Copy | disks copied block by block |

  A tab with something missing or wrong has a ! after its name, and a click on the message leads to the field that it names. Command-1 to Command-8 (Linux and
  Windows: Alt) lead to a tab, Control-Tab and Control-Shift-Tab to the next and the previous one. What was entered stays with another tab or kind of image.
- Macintosh model: the entries of aosmac.py MODELS. It sets the Mac ROM accepted and the qemu machine.
- Files: each is read when it is chosen. Below its field its contents are named, or the reason why it is not accepted, in the wording of the command line. An empty
  field shows what is accepted and its default. A Kickstart is shown with its version number. For a hard drive no file is needed.

  | Image | Fields without a default | Fields that may stay empty |
  |---|---|---|
  | Preinstalled Hard Drive | none | Kickstart (default: AROS ROM), Picasso96 and the archives (default: without the additions made from them), a volume image for each partition |
  | Installer CD | Kickstart, Picasso96, Additions, archives (boot/docs/install.md "Extras"), at least one volume image | none |

- Volume images: Files... adds images to the list, Up and Down set their order. The list shows what is read from each ("What is read from a volume" below);
  below it, a condition that keeps one from starting with the Kickstart chosen is named. An installer CD has all of them, in their order, each called by the field Name, by
  default as its volume; its installer runs on a Workbench made from the first one that has the files it needs, which the line beside Build names. On a hard drive
  an image gets a partition when it is added to the list; the partition is removed with it.
- Partitions: any number, each with its contents, name and size in MB of 1,048,576 bytes. Contents: a volume image of the list, another one (Volume Image..., or
  Add Image... for one or more further partitions; they are added to the list), Work or Mac, both empty for data, or nothing (not formatted). What is read from the volume image is shown for
  the partition selected, and the volume gives the partition its name. Boot
  marks the one that AmigaOS starts from. The proposal, the limits and the gadgets are the installer's (boot/docs/install.md "Installer", Sizes): each volume image
  with twice its files plus 100 MB, Work on the rest, all below 4 GB. New Partition, Delete Partition (the one selected, its number in bold), Use
  Entire Drive, Fit Sizes. The proposal follows the files until a partition is changed.
- A hard drive without a volume image: with empty partitions, or with none. The Kickstart starts and boots from a floppy disk, for example an install disk's ADF on a
  BlueSCSI (boot/docs/floppy.md "Disks at startup"). Without the floppy disk it shows its insert-disk picture; from an empty formatted partition (Work) AmigaDOS
  starts to its Shell.
- Compatibility: the additions of each volume that has a startup (S/Startup-Sequence), or of all of them at once: the essential ones are always installed, the recommended ones (*) chosen at the
  start. What is on a volume already and what an addition needs of it is found in its files. The line below them names what an addition is, what it needs, and why
  one cannot be chosen.
- Kickstarts: files for Devs/Kickstarts (`--kickstarts` below), with what is read from each; they are the addition Kickstart Files.
- Floppies and CD: floppy images and one CD image (`--media` below), with what is read from each; Up and Down set the order of the floppy disks, the first
  of which is in DF0: at the start. A hard drive without volumes gets the empty partitions Workbench and Work, and every one at its end Floppies; the bar shows it. An image file
  only, not compressed; Start in QEMU attaches the floppy disk and the CD made beside it.
- Destination, Image File: drawer and name. The drawer may be the mounted SD card of a BlueSCSI. SCSI ID and format change the name.
  Hard Drive: one from the list ("Hard drives" below); its size is used in place of the size set.
- Build: ghosted while something is not given or not accepted, with the reason beside it. The size of the image and the free space are shown there before the
  build. The output of the tool is shown; Stop ends the build. The image is given its name when it is complete: a failed or ended build leaves
  the drawer unchanged. An existing file is replaced after a requester, one for each: the image, the floppy disk and the CD beside it.
- Show File opens the image's drawer. Start in QEMU, with the Mac ROM and the QEMU program given, starts the image and saves the command as a script
  beside it; an installer CD gets an empty hard drive image of the size set, made beside it at the first start.

### Copy

The tab Copy copies disks block by block, without a build. Source: an image file (at first the one built last), raw or compressed, or a disk attached to this
computer (a SCSI disk in an adapter, a card, a CD, a mounted image). Destination: an attached hard drive or a mounted image, or, from a disk, a new image file,
compressed or not by its ending. The blocks written are read back and compared.

- A destination smaller than the source is refused before the first block. On a larger one the rest is not written; an image of this
  project has its driver descriptor map and its last partition fitted to the hard drive, as far as 4 GB.
- The same on the command line: `python3 aos68kmac/aosmac.py copy --list`, then `copy --from <file or disk> --to <disk or file> --identifier <identifier>`;
  an image file that exists is replaced only with `--replace`.

### Hard drives

- The list holds whole external or removable disks and mounted images. Excluded: the disk that this computer starts from, the one with this project, the one that is read,
  the one with a file that is read, and a mounted image that cannot be written to.
- Identifier: brand and size, as HITACHI_10GB. The brand is the vendor that the drive reports, else the first word of its model, else DISK; for a mounted
  image the name of its file. The size is in decimal units, as on the drive's label. Where two are equal, the device's name is
  added: HITACHI_10GB_disk5.
- Everything on the hard drive is erased. Build and Copy are ghosted until the identifier is typed into the field below the list, letter for letter. The field is
  empty at first, after each operation and after another selection.
- Its volumes are unmounted, and it is looked up again right before the first block: another disk in its place ends the operation. macOS requests an
  administrator's password in a separate dialog, for this operation only.
- An operation that was ended or failed after the first block leaves the hard drive incomplete: the list and the message state it, with the number of the block.
- Hard drives are read and written on macOS only.

Builds and copies are commands of aosmac.py. The paths and partitions are kept in
aos68kmac-settings/window.json beside aosmac.py (AOSMAC_SETTINGS names another file), so the tool's directory is to be writable;
an identifier is not kept.

## Kickstart export

A Kickstart is written straight to a file of this computer, without a disk image. In the window: Kickstart Export..., above the tabs. On the command line:

    python3 aos68kmac/aosmac.py export <file> --to <file>

Source: a ROM file, encrypted (rom.key in its drawer), with its bytes swapped or in a larger file too; a disk image or an installer CD made by these tools (the
Kickstart it starts from); a volume image, or a disk image with volumes, that has Kickstarts in Devs/Kickstarts. `--name` says which one when there are several;
`list <file>` names them. A .gz, .zip or .xz file (a .zip with one file in it) is unpacked into a temporary folder first, which needs the room of the
unpacked file and is gone afterwards; the rom.key of an encrypted ROM file lies beside the compressed one.

| Window | Option | Result |
|---|---|---|
| As in the file | none | the Kickstart of the file, decrypted and with its bytes in order |
| As a disk image starts from it | `--adapted` | with the changes that this port makes to it |
| Size | `--size` | 256, 512 or 1024 KB; default: as it is |
| Bytes of each word swapped | `--swap` | for an EPROM programmer that swaps them |
| Two files for two chips | `--pair` | _hi with the first word of each long, _lo with the second |

The source is not written to. A file that exists is replaced after a requester, on the command line with `--replace`.

## Kickstart editor

Changes a Kickstart of 256 KB, 512 KB or 1 MB, module by module and byte by byte. In the window: Kickstart Editor..., above the tabs; Open Selected Kickstart opens
the one of the tab Volumes. The sources are those of the export. The file opened is not written to; the changes are in memory until Save As....

| Tab | Contents |
|---|---|
| Modules | each module with address, size, version, type, priority, flags and state, and the free room; Switch Off and Switch On, the fields of its RomTag, Extract..., Replace..., Move, Remove, Add..., the version of the image |
| Bytes | the image in hexadecimal and text, bytes changed in either form, search for a text or for bytes |
| Comparison | the modules and the runs of bytes that differ from another file |
| Changes | the changes made, saved as a list and applied to another Kickstart |

- Undo and Redo take back and repeat each change. Keys: Command-Z, Command-Shift-Z, Command-S (Save As...), Command-O (Open...); on Linux and Windows Control.
- Checksum and footer are fitted at each save. What keeps this port from starting with the Kickstart is shown and does not hold the save back.
- Use for Image makes the saved Kickstart the one that an image starts from; Add to DEVS:Kickstarts puts it into the list of the tab Kickstarts.
- A requester comes before changes that are not saved are lost: at another file, at the closing of the editor and of the main window.
- Room is free where it is filled with $FF or $00, or where a module was removed. A module or a load file finds its place there when no address is given.
- Moved and extracted as load files are the modules of a Kickstart whose checksum amitools knows (its split data): only there are the places of their addresses known.
  Any other is extracted as raw bytes. A saved edited image has another checksum, so after it is opened again its original modules can no longer
  be moved or extracted as load files: the original and the list of changes are kept for further work.

On the command line the changes are made in the order given, all of them or none. A module is a name or the address of its RomTag:

    python3 aos68kmac/aosmac.py edit <file> --off <module> --exchange <module> <load file> --add <load file> --to <new file>

| Change | Effect |
|---|---|
| `--off <module>`, `--on <module>` | switched off, switched on |
| `--set <module> <field> <value>` | version, type, priority, flags, name or id |
| `--header <version.revision> [<address>]` | the version in the ROM header |
| `--put <address> <hex>` | bytes |
| `--remove <module>`, `--move <module> [<address>]` | removed, moved |
| `--add <file> [<address>]`, `--exchange <module> <file> [<address>]` | added, replaced by a file |
| `--changes <list>` | the changes of a list |

`--whole` takes the modules that lie in the same room with the one named, `--raw` takes and extracts files as raw bytes, `--extract <module> <file>` writes a module as it
is after the changes, `--save-changes <file>` writes the list.

## The packed tool

    make -C boot RELEASE=1 cdparts
    python3 tools/pack/pack.py --amitools <amitools-0.10.0.tar.gz> [--to <archive>]

pack.py writes one archive for every system, default boot/out/aos68kmac.zip. It needs the compiled parts and the source archive of amitools 0.10.0 from
pypi.org. The archive holds one folder, aos68kmac:

| Name | Contents |
|---|---|
| aosmac.py | the tool |
| aos68kmac.command, aos68kmac.bat | the start files of its window |
| README.txt | start, commands, what is written (tools/pack/README.txt) |
| lib | the modules, the compiled parts, the AROS ROM with its licence files, the part of amitools that is used with its licence (COPYING) and origin (ORIGIN.txt) |

After unpacking it needs neither a compiler nor other Python packages nor a network. aosmac.py finds amitools in lib before any other.

What it writes: the destination named, and beside aosmac.py the window's settings (aos68kmac-settings). Temporary files are removed at the end, and Python
is kept from writing `__pycache__`. The folder deleted, nothing of the tool is left. macOS itself keeps the size and the last directory of its file dialogs under the name of the Python
that runs the tool (~/Library/Preferences/org.python.python.plist), as for every Python program.

Python versions run with the packed tool on 2026-12-24, each with one hard drive image of 128 MB by `drive` and an equal one by the window's Build
(equal but for the HFS volume's dates):

| System | Python and Tk |
|---|---|
| macOS 27.2.1, arm64 | 3.13.18 with Tk 9.1, 3.9.25 with Tk 8.6.14; Apple's 3.9.6 with Tk 8.5.9 on the command line only |
| Linux (Debian, containers) | 3.14.11, 3.11.2, 3.9.25, 3.8.20 and 3.7.17, with Tk 8.6 |
| Windows programs under Wine 8.0 (linux/amd64 container) | 3.13.18 with Tk 8.6.15, the window opened by aos68kmac.bat; no run on Windows itself |

3.7 is the oldest that works: under 3.6 amitools does not load. Copies of disks run on macOS only.

## Inputs

- `--kickstart`: a Kickstart image, accepted or refused by the contents of the file, by the rules for a file of Devs/Kickstarts (boot/docs/bootmenu.md "Kickstart
  files": sizes, swapped bytes, encrypted with the rom.key in the same drawer, what is refused and why), not by its release. Every one is
  adapted in the same way (boot/kickstarts.py adapted), and its writes to the chips that need no trap are found by the same rules in its code
  (boot/kssites.py). It is shown by the version number in its header and its size. Without `--kickstart` the image starts the AROS ROM of boot/rom/aros (its licence in LICENSE and NOTICE.md there).
- `--hdf`: an FFS or OFS volume image (DosType DOS\0 to DOS\7, no Rigid Disk Block) with any contents ("What is read from a volume" below). It is read, not written; the image holds a copy. Without it the hard drive has no Workbench partition: with
  `--size` or `--work` the empty partition Work, else none; the Kickstart boots from a floppy disk (boot/docs/floppy.md "Disks at startup").
- `--size`, `--workbench`, `--work`: MB of the hard drive, of the Workbench partition and of the empty partition Work. With one of them the volume
  is copied file by file into a partition of that size, and values not given are proposed: a hard drive of 512 MB, Workbench with twice its files plus 100
  MB, Work on the rest (`--work 0`: none). Limits: boot/docs/install.md "Installer", Sizes. Without them the volume keeps its size and is the only
  partition; one that is no whole number of MB, or has no room for the port's files, gets a larger partition, with a note. The image's unused blocks are holes where the host's volume has them.
- `--hfs-mb`: MB of the Mac volume on the hard drive (HFS, read and written by Mac OS and by the Amiga): 24 to 1000, default 24. A larger one has room for
  whole systems in drawers that the Mac starts from (boot/docs/drives.md) and for disk images and files. It is written into the
  image piece by piece: the build needs no more memory for a larger one, and what is empty are holes where the host's volume has them, else zeros.
- `--p96`: Picasso96 2.0, its Aminet LhA archive or a drawer of its files. Without it the image has the chip set
  display only.
- `--kickstarts`: further Kickstart files for Devs/Kickstarts, where WHDLoad looks for them and the Mac can start from them (boot/docs/bootmenu.md "Kickstart files"): ROM images, their .RTB files (Aminet
  util/boot/skick346.lha), rom.key for encrypted images, drawers or LhA archives of them. A Kickstart is known by its sha256 and gets
  WHDLoad's name for it (boot/kickstarts.py WHDLOAD: kick34005.A500, kick40068.A1200 and others); an .RTB file is assigned to the Kickstart whose
  checksum it holds. Any other keeps its file's name. One with its bytes swapped, or in a larger file, is copied as it is; an encrypted one without its
  rom.key is named and left out.
- `--mac-rom`: the Mac's ROM (the Quadra 800's: stored checksum $F1ACAD13). Not needed for the image. With
  it the ROM is checked and the qemu command for the image is printed (below); `--script` writes it beside the image too.
- `--to`: the image file, or a drawer for HD00_512.hda; default HD00_512.hda in the current drawer. In a drawer `--scsi-id` (0 to 6) gives the
  name's first digit and `--format` its ending. The hard drive has the same ID in the qemu command; without the option it is the one in the image's name
  (HDx), else 0. The Mac starts from each of them (boot/docs/loader.md "SCSI ID of the startup disk"). .hda and .img are the same bytes; .gz, .zip and .xz hold them compressed: such a file is
  unpacked before a BlueSCSI or qemu uses it.
- `--replace`: a file that exists under the name of the image, or of the script of `--script`, is replaced; without it the build is refused.
- `--mac`: the Mac model; q800 (the Quadra 800) is the only one.
- `--parts`: the compiled parts; default boot/out/release.
- `--media`: floppy images (ADF, 901,120 bytes) and one CD image (sectors of 2048 bytes, or raw ones of 2352 alone or by their .cue or .ccd), taken for
  what is in them, of any release of AmigaOS: its own installer installs it on the empty partitions Workbench and Work. Beside the image file go the first floppy
  disk as SCSI ID 1 (`HD10_512.hda`, in DF0: when the Mac starts) and the CD as SCSI ID 3 (`CD3 <volume>.iso`), or as 2 and 4 where the hard drive has that ID; all floppy disks lie on the
  partition Floppies with an icon each that puts it into DF0:, and Eject. A CD with the files of a boot floppy disk gets one made from them
  (boot/docs/floppy.md "A system's installer from its floppy or CD images"). With `--hdf` they start beside its Workbench; without it the partitions are
  empty for an installer. A file that exists beside the image under one of these names is not replaced, and the build is refused; with
  `--replace-media` it is.

## What is read from a volume

boot/volumes.py looks at each volume image. A file that cannot be read, or that is no OFS or FFS volume, is refused; no other is. Shown are the filesystem,
the volume's name, its size, the MB in use and the version number of its Libs/version.library. No rule depends on the name of a release:

| Found | Result |
|---|---|
| no S/Startup-Sequence | note: no Workbench is started from it |
| version.library 46 or later, and later than the Kickstart | note with both versions: such a volume needs a Kickstart of the same version |
| no file in S that names DEVS:Monitors, or DEVS:DOSDrivers | note: the Mac display, or the CD-ROM drive and the Mac volumes, are not added at startup |
| no icon or printer driver that an addition makes another from | taken from another volume image given, else one of the port's own; the printer driver: that addition is left out, with a note |
| a drawer missing that an addition writes to | made |
| Picasso96 with Mac.card, and no `--p96` | its Mac.card is replaced by this build's |
| Picasso96 without Mac.card, and no `--p96` | note |
| links | note: they are not copied |
| the same volume name twice on a CD | a number after it; the volume whose own startup and settings name it keeps the name |
| the file .backdrop, on a CD | has another name there (boot/docs/install.md "Install CD") |

## Outputs

One image file (default HD00_512.hda: BlueSCSI's name for SCSI ID 0, LUN 0, 512-byte sectors). It holds the
Apple partition map, the Mac driver, an HFS boot volume, the port's payload (loader, cartridge, the ROM) and the
Workbench volume's copy with the port's Amiga parts (ShutDown, Floppy, LoadRecords, MacFileSystem and its
DOSDrivers entries; with `--p96` Picasso96 2.0 and Mac.card) as the AmigaOS partition; with a size given the empty partition Work after it. Exit status 0: image
written; 1: a file missing or not accepted, named in one line; 2: a usage error.

## qemu

The image runs in qemu 11.1.2 (https://download.qemu.org/qemu-11.1.2.tar.xz, sha256
731b5681e4bb18be313231579b8efd0296c5b015fa36dc533874b639ba838016) built with one patch from boot/qemupatches/:

- qemu-m68k-movec-68040.patch: MOVEC with a control register the 68040 lacks raises an illegal instruction
  exception, as on the CPU. Needed by the AROS ROM image: the AROS ROM reads PCR ($808) at its start, and stock
  qemu 11.1.2 stops there ("qemu: fatal: Unimplemented control register read 0x808"). The Kickstart image boots
  to Workbench in stock qemu 11.1.2 as well (measured 2026-12-17 on a macOS arm64 host: 15 of 15 boots; in 12 of
  them Workbench drawers opened, the screens then equal to the project's patched build's). WHDLoad needs the patch too (its CPU probe).

The other patches in boot/qemupatches/ (list: boot/qemupatches/build_qemu.sh) are not needed for the start. The change is
described in the header of each patch. Behaviour without them:

- qemu-m68k-fsave.patch: FSAVE writes an idle frame in the FPU reset state, so exec saves the FPU registers at
  every task switch and the ROM FastFileSystem's 512-byte stacks can overflow under file activity (seen in 8 of
  18 test boots with file activity before the patch; none in the 15 boots above).
- qemu-m68k-tlb-modified.patch: the 68040's modified (M) bit is missed after a read (qemu issue 3486); the port
  then draws chip set screens by a rolling band of lines, and a CPU write into a bitplane shows within 64 frames
  instead of at the next one (boot/docs/cartridge.md).
- qemu-darwin-poll.patch (macOS hosts): the main loop waits in whole milliseconds, so the Mac's VIA1 tick reaches
  the guest at about 22 % of its rate (97 % with the patch): the timing of games and of the emulated CIAs'
  interrupts.
- qemu-macfb-dafb-base.patch: the DAFB video base registers move the displayed picture (Mac.card's SetPanning:
  double-buffered Picasso96 screens).
- qemu-scsi-daynaport.patch, qemu-bluescsi-toolbox.patch: the BlueSCSI's DaynaPORT network device and its
  Toolbox commands.
- qemu-via-timek-hold.patch: on a loaded host a start of the Mac ROM ends in a system error now and then (seen once
  in 35 starts).
- qemu-m68k-pack-unpk.patch: PACK and UNPK, which a 68040 has, run as OR, and the word after them as an
  instruction. The start does not use them; a program that does goes wrong (a game that unpacks its score with
  UNPK ends with an access fault). For such programs the image needs this patch too.
- qemu-adb-end-of-read.patch: a key pressed while the processor is held up at the end of an ADB read can be lost.
  The image does not need it.
- qemu-m68k-illegal-00c0.patch: qemu ends itself ("insn_opsize: code should not be reached") when it meets one of the words
  $00C0-$00CF, $00D8-$00E7 and $00FC-$00FF, even as data behind a program's code; on the CPU they are illegal
  instructions. The start meets none; some games started from their disk do.
- qemu-m68k-interrupt-sr.patch: an interrupt that comes in a program with the trace bit set enters its handler traced, so the
  handler's instructions go to the program's trace vector. Only programs that trace themselves (a loader that decodes itself) need it.
- qemu-coreaudio-volume.patch, qemu-esp-pdma-stall.patch: for tests (sound output silent unless
  QEMU_AUDIO_VOLUME is set; SCSI pseudo-DMA stalls with bus errors for its fault tests).
- qemu-scsi-disk-guest-time.patch: for measurements (AOS_DISK_NS: a disk answers after a set time of the guest's clock;
  without the variable nothing changes).

On macOS (Xcode command line tools, glib, pixman, pkg-config and ninja from Homebrew, Python 3.11 or later),
boot/qemupatches/build_qemu.sh fetches, checks, patches and builds it into a separate prefix:

    QEMU_PATCHES=qemu-m68k-movec-68040.patch sh boot/qemupatches/build_qemu.sh $HOME/qemu-aosmac

or, with PACK and UNPK as well:

    QEMU_PATCHES="qemu-m68k-movec-68040.patch qemu-m68k-pack-unpk.patch" sh boot/qemupatches/build_qemu.sh $HOME/qemu-aosmac

On Linux, the steps of build_qemu.sh without the Cocoa display, in a separate drawer, after the packages
(Ubuntu 24.04 names: the minimal set of qemu's docs/devel/build-environment.rst with libslirp-dev for --enable-slirp;
without libfdt-dev configure stops at "Subproject dtc is buildable: NO"):

    sudo apt-get update
    sudo apt-get install build-essential curl xz-utils python3 python3-venv ninja-build pkg-config \
        libglib2.0-dev libpixman-1-dev libfdt-dev libslirp-dev
    curl -LO https://download.qemu.org/qemu-11.1.2.tar.xz
    echo "731b5681e4bb18be313231579b8efd0296c5b015fa36dc533874b639ba838016  qemu-11.1.2.tar.xz" | sha256sum -c
    tar -xJf qemu-11.1.2.tar.xz
    patch -d qemu-11.1.2 -p1 < <source>/boot/qemupatches/qemu-m68k-movec-68040.patch
    mkdir build && cd build
    ../qemu-11.1.2/configure --prefix=$HOME/qemu-aosmac --target-list=m68k-softmmu --enable-slirp \
        --disable-docs --disable-tools --disable-guest-agent --disable-werror
    make -j4 && make install

These lines were run as written in a linux/amd64 container of Ubuntu 24.04, with an image of this
tool booted there headless to Workbench (2026-12-17: the build 555-601 s on an arm64 Mac under
Rosetta, Workbench on the screen 16 s after the start). Built from these packages qemu has no window; the Mac's screen is shown over VNC
("VNC server running on ::1:5900", a VNC viewer on localhost:5900). With libgtk-3-dev among the packages it opens a
window (-display gtk; its build lists gtk in `-display help` and starts under Xvfb, 2026-12-17).

The command line (`--mac-rom <rom>` prints it for the image written):

    qemu-system-m68k -M q800 -m 64 -bios <mac rom> -device scsi-hd,scsi-id=0,drive=hd0 \
        -drive if=none,id=hd0,file=<image>,format=raw

`scsi-id` is the ID of `--scsi-id` or of the image's name. `-m 64` is the RAM the measurements were made with. The guest writes to the image as to a disk; with
`,snapshot=on` in the `-drive` option the image is not changed.
