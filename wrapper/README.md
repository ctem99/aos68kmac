# wrapper.py: the image tool

Python program, command line `wrapper.py`: hard drives, installer CDs, copies of disks, Kickstart export and editor.

| Subject | Data |
|---|---|
| Target | 68040 Macintosh (Quadra 800); BlueSCSI card, or the machine q800 of qemu with the Mac's ROM |
| Input | files supplied by the user: Kickstart ROM image, volume images, Picasso96 2.0; each optional for a hard drive |
| Window | aos68kmac: double click on `aos68kmac.command` (macOS) or `aos68kmac.bat` (Windows), `sh aos68kmac.command` (Linux) |
| Not contained | Amiga ROM or Workbench files, Apple files |

## Use

| Requirement | Scope |
|---|---|
| Python 3.7 or later with amitools 0.10 (boot/amivol.py) | every command |
| tkinter with Tk 8.6 or later | window |
| m68k-elf-gcc and binutils (boot/README.md; boot/docs/release.md "Image tool") | compiled parts |

Packed tool ("The packed tool" below): compiled parts and amitools contained; requirement: Python.

    make -C boot RELEASE=1 parts
    python3 wrapper/wrapper.py build [--kickstart <rom>|AROS] [--hdf <volume.hdf>|--aros] [--p96 <archive or drawer>]
                                   [--size <MB>] [--workbench <MB>] [--work <MB>] [--hfs-mb <MB>]
                                   [--kickstarts <file>...] [--media <floppy or CD image>... [--replace-media]]
                                   [--mac-rom <rom> [--qemu <program>] [--script]]
                                   [--to <image or drawer>] [--replace] [--scsi-id 0-6] [--format .hda|.img|.img.gz|.img.zip|.img.xz]
                                   [--mac q800] [--parts <drawer>] [--make-parts]
    python3 wrapper/wrapper.py window
    python3 wrapper/wrapper.py drive ...            # hard drive with any partitions: boot/docs/install.md "Installation on the host"
    python3 wrapper/wrapper.py cd ...               # installer CD: boot/docs/install.md "Install CD"
    python3 wrapper/wrapper.py copy ...             # copy of a disk: "Copy" below
    python3 wrapper/wrapper.py report ...           # fault report of a startup disk: "Fault report" below
    python3 wrapper/wrapper.py qemu --mac-rom <rom> (<image> | --cd <install CD> [--disk <image>] [--disk-mb <MB>]) [--floppy <ADF>] [--scsi-id <ID>]
                                  [--qemu <program>] [--script [--replace]] [--start] [--mac q800]
    python3 wrapper/wrapper.py list <file> [--name <name>] [--free] [--dump <address> [<bytes>]] [--search <text>]
                                  [--search-bytes <hex>] [--compare <file> [--compare-name <name>]]
    python3 wrapper/wrapper.py export <file> --to <file> [--name <name>] [--adapted] [--size 256|512|1024]
                                  [--swap] [--pair] [--replace]
    python3 wrapper/wrapper.py edit <file> [--name <name>] <change>... [--whole] [--raw] [--extract <module> <file>]
                                  [--save-changes <file>] [--to <file>] [--replace]

`--make-parts`: compiled parts made before the image; needs the compiler. `list`, `export`, `edit`: no compiled parts needed ("Kickstart export",
"Kickstart editor" below).

## aos68kmac, the window

    aos68kmac.command, aos68kmac.bat                # a double click
    python3 wrapper/wrapper.py window

| Subject | Data |
|---|---|
| Functions | commands drive, cd and copy of wrapper.py |
| Python used by the start files | the newest of 3.7 or later that has tkinter with Tk 8.6 or later; without one: message and end |
| Python 3 of Apple's command line tools | Tk 8.5, empty windows on macOS 27.2.1 (2026-12-24); command line only |
| Above the tabs | kind of image, `Macintosh model:`, `Kickstart Export...`, `Kickstart Editor...` |
| Below the tabs | what is missing or not accepted, progress, `Build` |

| Kind of image | Output |
|---|---|
| Preinstalled Hard Drive | hard drive made on the host from volume images, with the choices of the installer (boot/docs/install.md "Installation on the host"); image file or attached hard drive |
| Installer CD | ISO image with the installer (boot/docs/install.md "Installer") |

Both files: the same bytes on a BlueSCSI and in qemu. SCSI ID in the file name: ID of the drive on a BlueSCSI and in the qemu command.

| Tab | Contents |
|---|---|
| Volumes | volume images, one list for both kinds of image; Kickstart started from; AROS |
| Floppies and CD (not for an installer CD) | floppy and CD images attached unmodified |
| Partitions (not for an installer CD) | sizes, contents, names; bar |
| Compatibility | Picasso96, archives, extras per partition; for an installer CD the extras are chosen in the installer |
| Kickstarts | files for DEVS:Kickstarts |
| Destination | image file or hard drive |
| QEMU | Macintosh ROM, QEMU program, `Start in QEMU` |
| Copy | block copy of disks |

- Mark `!` after the name of a tab: a field is missing or not accepted. A click on the message selects the field named.
- Keys: Command-1 to Command-8 (Linux and Windows: Alt) for the tabs; Control-Tab and Control-Shift-Tab for the next and the previous tab.
- Entries are kept at a change of tab or kind of image.
- Macintosh model: the entries of wrapper.py MODELS; determines the Mac ROM accepted and the qemu machine.
- Files: read when chosen. Shown below the field: contents, or the reason of a refusal in the wording of the command line. Empty field: what is
  accepted, and the default. Kickstart: version number.

  | Image | Fields without a default | Fields that may stay empty |
  |---|---|---|
  | Preinstalled Hard Drive | Kickstart (file, or `AROS`; not with Mac volumes only) | Picasso96 and the archives (default: without the extras made from them); a volume image for each partition |
  | Installer CD | Kickstart, Picasso96, archives (boot/docs/install.md "Extras"), at least one volume image | none |

- Volume images: `Files...` adds images, `Up` and `Down` set their order. Shown for each: what is read from it ("What is read from a volume" below),
  and a condition that prevents a start with the Kickstart chosen.
  - Installer CD: every image, in the order of the list, under the name in the field Name (default: name of the volume). Workbench of the
    installer: the first image with the files needed, named in the line beside `Build`.
  - Hard drive: one partition per image, added and removed with it.
- Partitions: any number, each with contents, name and size in MB of 1,048,576 bytes.

  | Contents | Result |
  |---|---|
  | a volume image of the list | copy of the volume; the volume names the partition |
  | `Volume Image...` | a further volume image, added to the list |
  | `Add Image...` | further partitions, one per volume image, added to the list |
  | `Work (empty)` | empty AmigaDOS volume |
  | `Macintosh (HFS)` | empty HFS volume |
  | `Not formatted` | partition without a volume |

  `Boot`: mark of the partition that AmigaOS starts from. Gadgets: `New Partition`, `Delete Partition` (the partition selected, its number in bold),
  `Use Entire Drive`, `Fit Sizes`. Proposal, limits and gadgets: as in the installer (boot/docs/install.md "Installer", Sizes). Proposal: each
  volume image with twice its files plus 100 MB, Work on the rest, up to 4 GB (4095 MB) per partition. The proposal follows the files until a partition is changed.
- Hard drive without a volume image: empty partitions, or none. The Kickstart boots from a floppy disk, for example the ADF of an install disk on a
  BlueSCSI (boot/docs/floppy.md "Disks at startup"). Without the floppy disk: insert-disk picture; with an empty formatted partition (Work): AmigaDOS
  Shell.
- Compatibility: extras for each volume with a startup (S/Startup-Sequence), or for all of them (`All Volumes`). Essential extras: always installed.
  Recommended extras (*): preselected, Macintosh Software Support (boot/docs/macintosh-software.md) among them. Installed extras and missing requirements are determined from the files of the volume. Shown for an extra: contents,
  requirements, the reason why it cannot be chosen.
- Kickstarts: files for Devs/Kickstarts (`--kickstarts` below), with what is read from each. They form the extra Kickstart Files.
- Floppies and CD: floppy images and one CD image (`--media` below), with what is read from each. `Up` and `Down` set the order of the floppy disks; the
  first one is in DF0: at startup. Added partitions: Floppies at the end of the drive; Workbench and Work, both empty, on a hard drive without
  volumes. Condition: destination an uncompressed image file. `Start in QEMU` attaches the floppy disk and the CD made beside the image.
- Destination, `Image File`: drawer and name, also on the mounted SD card of a BlueSCSI. SCSI ID and format change the name.
  `Hard Drive`: selection from the list ("Hard drives" below); the size of the drive replaces the size set.
- `Build`: ghosted while a field is missing or not accepted, with the reason beside it. Shown before the build: size of the image, free space.
  `Stop` ends the build. The image receives its name when complete; a failed or ended build leaves the drawer unchanged. Replacement of
  an existing image, floppy disk or CD: one requester for each file.
- `Show File` opens the drawer of the image. `Start in QEMU`, with Mac ROM and QEMU program given, starts the image and saves the command as a script
  beside it. Installer CD: empty hard drive image of the size set, made beside it at the first start.

### Copy

Tab `Copy`: block copy of disks, without a build. The blocks written are read back and compared.

| Side | Accepted |
|---|---|
| Source | image file, raw or compressed (default: the image built last); disk attached to the host: SCSI disk in an adapter, card, CD, mounted image |
| Destination | attached hard drive; mounted image; with a disk as source also a new image file, compressed according to its ending |

- Destination smaller than the source: refused before the first block.
- Destination larger than the source: the rest is not written. In an image of this project the driver descriptor map and the last partition are fitted
  to the hard drive, the partition up to 4 GB (4095 MB).
- Command line: `python3 wrapper/wrapper.py copy --list`, then `copy --from <file or disk> --to <disk or file> --identifier <identifier>`.
  Replacement of an existing image file: `--replace`.

### Hard drives

| Subject | Data |
|---|---|
| Host | macOS |
| Listed | whole external or removable disks, mounted images |
| Excluded | startup disk of the host; the disk with this project; the disk that is read; a disk with a file that is read; a mounted image without write access |
| Identifier | brand and size, as HITACHI_10GB |
| Brand | vendor reported by the drive, else the first word of its model, else DISK; mounted image: name of its file |
| Size | decimal units, as on the label of the drive |
| Equal identifiers | device name added: HITACHI_10GB_disk5 |

- The operation erases the entire hard drive. `Build` and `Copy` are ghosted until the identifier is typed into the field below the list, letter for letter.
  The field is empty at first, after each operation and after another selection.
- The volumes of the drive are unmounted. The drive is identified again before the first block is written; another disk in its place ends the operation.
- macOS requests an administrator's password in a separate dialog, for one operation.
- An operation ended or failed after the first block leaves the hard drive incomplete. The list and the message state it, with the number of the block.

Settings: paths and partitions, in aos68kmac-settings/window.json beside wrapper.py (another file: AOSMAC_SETTINGS). The drawer of the tool is to be
writable. An identifier is not kept.

## Kickstart export

Output: a Kickstart as a file on the host. Window: `Kickstart Export...`. Command line:

    python3 wrapper/wrapper.py export <file> --to <file>

| Source | Kickstart |
|---|---|
| ROM file | the image in it; also encrypted (rom.key in the same drawer), byte-swapped, or within a larger file |
| disk image or installer CD of these tools | the Kickstart started from |
| volume image, or disk image with volumes | the files in Devs/Kickstarts |

- Several Kickstarts in one file: selection by `--name`, names by `list <file>`.
- .gz, .zip or .xz file (a .zip with one file in it): unpacked to a temporary file, which needs the room of the unpacked file and is removed at the end.
  rom.key of an encrypted ROM file: beside the compressed file.

| Window | Option | Result |
|---|---|---|
| `As in the file` | none | the Kickstart of the file, decrypted, in byte order |
| `As in a disk image (decrypted, in byte order, with the changes of this port)` | `--adapted` | with the changes of this port |
| `Size:` | `--size` | 256 KB, 512 KB or 1024 KB; default: size in the file |
| `Bytes of each word swapped` | `--swap` | bytes of each word swapped |
| `Two files: first word of each long (_hi), second word (_lo)` | `--pair` | _hi: first word of each long; _lo: second word |

The source is not written to. Replacement of an existing file: requester; on the command line `--replace`.

## Kickstart editor

Changes to a Kickstart of 256 KB, 512 KB or 1 MB, by module and by byte. Window: `Kickstart Editor...`; `Open Selected Kickstart` opens the Kickstart of
the tab Volumes. Sources: those of the export. The file opened is not written to; changes are held in memory until `Save As...`.

| Tab | Contents |
|---|---|
| Modules | per module: address, size, version, type, priority, flags, state; free room; `Switch Off`, `Switch On`, RomTag fields, `Extract...`, `Replace...`, `Move`, `Remove`, `Add...`; version of the image |
| Bytes | image in hexadecimal and text, changes in either form, search for text or bytes |
| Comparison | modules and runs of bytes that differ from another file |
| Changes | list of the changes; saved, and applied to another Kickstart |

- `Undo`, `Redo`: one change each. Keys: Command-Z, Command-Shift-Z, Command-S (`Save As...`), Command-O (`Open...`); on Linux and Windows Control.
- Checksum and footer: fitted at each save. A condition that prevents a start with the port is shown; the file is saved.
- `Use for Image`: the saved Kickstart becomes the one started from. `Add to DEVS:Kickstarts`: entry in the list of the tab Kickstarts.
- Unsaved changes: requester before another file is opened and before the editor or the main window is closed.
- Free room: areas filled with $FF or $00, areas of removed modules. A module or load file without an address is placed there.
- Move, and extraction as a load file: modules of a Kickstart whose checksum is known to amitools (split data), as only there the places of the addresses
  are known. Other modules: extraction as raw bytes. A saved edited image has another checksum, and its original modules can no longer be moved or
  extracted as load files; the original file and the list of changes keep both.

Command line: changes made in the order given, all or none. Module: name, or address of its RomTag.

    python3 wrapper/wrapper.py edit <file> --off <module> --exchange <module> <load file> --add <load file> --to <new file>

| Change | Effect |
|---|---|
| `--off <module>`, `--on <module>` | switched off, switched on |
| `--set <module> <field> <value>` | version, type, priority, flags, name or id |
| `--header <version.revision> [<address>]` | version in the ROM header |
| `--put <address> <hex>` | bytes |
| `--remove <module>`, `--move <module> [<address>]` | removed, moved |
| `--add <file> [<address>]`, `--exchange <module> <file> [<address>]` | added, replaced by a file |
| `--changes <list>` | the changes of a list |

| Option | Effect |
|---|---|
| `--whole` | includes the modules in the same piece as the one named |
| `--raw` | files taken and extracted as raw bytes |
| `--extract <module> <file>` | module written to a file, with the changes made |
| `--save-changes <file>` | list of the changes written to a file |

## Fault report

    python3 wrapper/wrapper.py report <disk or image> [--to <file>] [--replace]

The one report file for testers, from the reports on a startup disk (../boot/docs/diagnostics.md "Fault report"): the same file as `HWProbe FAULT` and the
Early Startup Control make on the Macintosh. The disk is only read.

| Subject | Data |
|---|---|
| Image file | raw, .gz, .zip, .xz |
| Disk | macOS: `disk5` (administrator rights are asked for); Linux: `/dev/sdb`; Windows: `\\.\PhysicalDrive2`, from a command prompt with administrator rights |
| Output | the whole text |
| `--to` | written after the text is shown; in a terminal after an answer |
| `--replace` | replaces a file that exists |
| Contents, and what is left out | ../README.md "Fault reports"; the list: ../boot/reportfile.txt |

## The packed tool

    make -C boot RELEASE=1 cdparts
    python3 tools/pack/pack.py --amitools <amitools-0.10.0.tar.gz> [--to <archive>]

Output: one archive for every host, default boot/out/aos68kmac.zip. Input: the compiled parts, the source archive of amitools 0.10.0 from pypi.org.
Contents: one drawer, aos68kmac:

| Name | Contents |
|---|---|
| wrapper.py | the tool |
| aos68kmac.command, aos68kmac.bat | start files of the window |
| README.txt | start, commands, files written (tools/pack/README.txt) |
| lib | modules; compiled parts; part of amitools with its licence (COPYING) and origin (ORIGIN.txt) |

| Subject | Data |
|---|---|
| Not needed | compiler, other Python packages, network |
| amitools | from lib, before any other installed |
| Files written | the destination named; settings of the window (aos68kmac-settings beside wrapper.py) |
| Temporary files | removed at the end; `__pycache__` not written |
| Removal | deletion of the drawer aos68kmac |
| Written by macOS | size and last drawer of the file dialogs, under the name of the Python in use (~/Library/Preferences/org.python.python.plist) |

Runs of the packed tool on 2026-12-24, with each Python one hard drive image of 128 MB by `drive` and one by `Build` in the window; the two images equal
except for the dates of the HFS volume:

| Host | Python and Tk |
|---|---|
| macOS 27.2.1, arm64 | 3.13.18 with Tk 9.1, 3.9.25 with Tk 8.6.14; Apple's 3.9.6 with Tk 8.5.9 on the command line only |
| Linux (Debian, containers) | 3.14.11, 3.11.2, 3.9.25, 3.8.20 and 3.7.17, with Tk 8.6 |
| Windows programs under Wine 8.0 (linux/amd64 container) | 3.13.18 with Tk 8.6.15, window opened by aos68kmac.bat; no run on Windows recorded |

Python 3.6: amitools does not load. Copies of disks: macOS only.

## Inputs

- `--kickstart`: Kickstart image, accepted or refused by content, regardless of release, by the rules for a file of Devs/Kickstarts (boot/docs/bootmenu.md "Kickstart
  files": sizes, swapped bytes, encryption with the rom.key in the same drawer, reasons of a refusal). Adaptation: the same for every Kickstart
  (boot/kickstarts.py adapted). Chip register writes that need no trap: found in the code by rules (boot/kssites.py). Shown: version number of the
  header, size. `AROS`: the AROS ROM ("AROS" below); a file of this name: `./AROS`. Without the option, and without `--aros`: refused.
- `--aros`: the system of AROS as the volume, started with its ROM.
- `--hdf`: FFS or OFS volume image (DosType DOS\0 to DOS\7, no Rigid Disk Block) with any contents ("What is read from a volume" below). Read, not written;
  the image holds a copy. Without it no Workbench partition: with `--size` or `--work` the empty partition Work, else no partition; the Kickstart boots
  from a floppy disk (boot/docs/floppy.md "Disks at startup").
- `--size`, `--workbench`, `--work`: MB of the hard drive, of the Workbench partition, of the empty partition Work. With one of them the volume
  is copied file by file into a partition of that size. Proposal for values not given: hard drive 512 MB, Workbench twice its files plus 100
  MB, Work the rest (`--work 0`: none). Limits: boot/docs/install.md "Installer", Sizes. Without the three options the volume keeps its size and is the only
  partition; a volume whose size is no whole number of MB, or without room for the port's files, receives a larger partition, with a note. Unused blocks
  of the image: holes where the host's volume has them.
- `--hfs-mb`: MB of the Mac volume on the hard drive (HFS, read and written by Mac OS and by AmigaOS): 24 to 1000, default 24. Use of a larger volume:
  system folders (boot/docs/drives.md), disk images, files. Memory use of the build: independent of the size. Unused blocks: holes
  where the host's volume has them, else zeros.
- `--p96`: Picasso96 2.0, Aminet LhA archive or drawer of its files. Without it: chip set display only.
- `--kickstarts`: further Kickstart files for Devs/Kickstarts, for WHDLoad and for the Kickstart Options (boot/docs/bootmenu.md "Kickstart files"): ROM images, their .RTB files (Aminet
  util/boot/skick346.lha), rom.key for encrypted images, drawers or LhA archives of them. Names: a Kickstart with a known sha256 receives
  WHDLoad's name (boot/kickstarts.py WHDLOAD: kick34005.A500, kick40068.A1200 and others); an .RTB file is assigned to the Kickstart whose
  checksum it holds; any other Kickstart keeps the name of its file. A byte-swapped image, or one within a larger file, is copied unmodified. An encrypted image
  without its rom.key is named and not copied.
- `--mac-rom`: ROM of the Mac (Quadra 800: stored checksum $F1ACAD13). Not needed for the image. The ROM is checked and the qemu command for the
  image is printed ("qemu" below); with `--script` it is written beside the image.
- `--to`: image file, or drawer for HD00_512.hda; default HD00_512.hda in the current drawer. In a drawer `--scsi-id` (0 to 6) sets the
  first digit of the name and `--format` its ending. SCSI ID in the qemu command: `--scsi-id`, else the one in the image's name
  (HDx), else 0. Startup is possible from each ID (boot/docs/loader.md "SCSI ID of the startup disk"). .hda and .img: the same bytes. .gz, .zip and .xz: compressed, to be
  unpacked for a BlueSCSI and for qemu.
- `--replace`: replaces an existing file under the name of the image, or of the script of `--script`. Without it the build is refused.
- `--mac`: Mac model; accepted: q800 (Quadra 800).
- `--parts`: compiled parts; default boot/out/release.
- `--media`: floppy images (ADF, 901,120 bytes) and one CD image (sectors of 2048 bytes, or raw sectors of 2352 bytes, alone or by .cue or .ccd), identified
  by content, regardless of release, for the installation by the AmigaOS installer in them.

  | Output | Extent |
  |---|---|
  | first floppy disk | `HD10_512.hda` beside the image file, SCSI ID 1, or 2 where the hard drive has ID 1; in DF0: at startup |
  | CD | `CD3 <volume>.iso` beside the image file, SCSI ID 3, or 4 where the hard drive has ID 3 |
  | partition Floppies | every floppy disk, each with an icon for its insertion into DF0:; the icon Eject |
  | boot floppy disk | made from the files of a CD that holds those of one (boot/docs/floppy.md "A system's installer from its floppy or CD images") |
  | partitions Workbench and Work | empty, for the installer; with `--hdf` the volume given as Workbench |

  An existing file under one of these names is replaced with `--replace-media`; without it the build is refused.

## AROS

ROM and system from one package of the AROS project. Origin, checks, what the volume holds: boot/docs/aros.md.

    python3 wrapper/wrapper.py aros                      what is kept, and the latest release
    python3 wrapper/wrapper.py aros --download           latest release
    python3 wrapper/wrapper.py aros --from <package>     AROS-...-amiga-m68k-boot-iso.zip, or its aros-amiga-m68k.iso
    python3 wrapper/wrapper.py drive --to <image> --aros [--work ...]
    python3 wrapper/wrapper.py build --to <image> --aros

| Subject | Data |
|---|---|
| Release | found in the list of files of the AROS project at each call; shown before the download: name, date, address, size |
| Drawer | `AROS` beside wrapper.py: the package, in `Ready` the ROM, the volume and the licence files. $AOSMAC_AROS: another drawer |
| Newer release | shown by `aros` and in the window; loaded with `--download` only. The package before it is replaced when the new one is complete and its ROM accepted |
| Failed download | reason; no file left; the package kept before stays |
| Room | five times the package during the download; afterwards package and volume |
| `--developer` | volume with the drawer Developer |
| `--offline` | without the latest release |
| `--ks AROS`, `--kickstart AROS` | the ROM alone, for another volume or none |

Window: group AROS on the tab Volumes. `Latest Release...`: release with a requester before the download. `Package...`: package that is there. `Use for Image`: volume and ROM
for the image.

## What is read from a volume

Source: boot/volumes.py. Refused: a file that cannot be read, a file that is no OFS or FFS volume. Shown: filesystem, name of the volume, size, MB in use,
version number of Libs/version.library. No rule depends on the name of a release.

| Found | Result |
|---|---|
| no S/Startup-Sequence | note: no Workbench is started from it |
| AROS.boot for m68k | the system of AROS: extras made for it; refused for the boot partition with a Kickstart other than the AROS ROM |
| version.library 46 or later, and later than the Kickstart | note with both versions: such a volume needs a Kickstart of the same version |
| no file in S that names DEVS:Monitors, or DEVS:DOSDrivers | note: the Mac display, or the CD-ROM drive and the Mac volumes, are not added at startup |
| no icon or printer driver that an extra makes another from | taken from another volume image given; else an icon of the port, or for the printer driver a note and the extra omitted |
| no drawer that an extra writes to | drawer made |
| Picasso96 with Mac.card, and no `--p96` | Mac.card replaced by that of this build |
| Picasso96 without Mac.card, and no `--p96` | note |
| links | note: not copied |
| two volumes of one name on a CD | number added to the name; the volume named most often by its own startup and settings keeps the name |
| the file .backdrop, on a CD | other name on the CD (boot/docs/install.md "Install CD") |

## Outputs

One image file, default HD00_512.hda (BlueSCSI name for SCSI ID 0, LUN 0, 512-byte sectors):

| Part | Contents |
|---|---|
| Macintosh part | Apple partition map, Mac driver, HFS boot volume |
| Payload | loader, cartridge, ROM |
| AmigaOS partition | copy of the Workbench volume; ShutDown, Floppy, LoadRecords, MacFileSystem with its DOSDrivers entries and the C:OpenMacProgram that names Macintosh Software Support as not installed; with `--p96` Picasso96 2.0 and Mac.card |
| Work | empty partition; with a size given |

| Exit status | Meaning |
|---|---|
| 0 | image written |
| 1 | a file missing or not accepted, named in one line |
| 2 | usage error |

## qemu

Version: qemu 11.1.2 (https://download.qemu.org/qemu-11.1.2.tar.xz, sha256
731b5681e4bb18be313231579b8efd0296c5b015fa36dc533874b639ba838016) with one patch from boot/qemupatches/:

- qemu-m68k-movec-68040.patch: MOVEC with a control register absent from the 68040 raises an illegal instruction
  exception, as on the CPU. Needed by the AROS ROM, which reads PCR ($808) at its start; stock qemu 11.1.2 ends there
  ("qemu: fatal: Unimplemented control register read 0x808"). Needed by WHDLoad (CPU probe). Not needed by an image with a Kickstart: 15 of 15 starts to
  Workbench in stock qemu 11.1.2 (2026-12-17, macOS arm64 host); in 12 of them Workbench drawers opened, the screens equal to those of the
  project's patched build.

Not needed for the start: the other patches of boot/qemupatches/ (list: boot/qemupatches/build_qemu.sh; description: header of each patch).

| Patch | Behaviour without it |
|---|---|
| qemu-m68k-fsave.patch | FSAVE writes an idle frame in the FPU reset state; exec saves the FPU registers at every task switch, and the 512-byte stacks of the ROM FastFileSystem can overflow under file activity (8 of 18 starts with file activity; with the patch 0 of the 15 starts above) |
| qemu-m68k-tlb-modified.patch | the modified (M) bit of the 68040 is missed after a read (qemu issue 3486); chip set screens are drawn by a rolling band of lines, and a CPU write into a bitplane is displayed within 64 frames instead of at the next one (boot/docs/cartridge.md) |
| qemu-darwin-poll.patch (macOS hosts) | the main loop waits in whole milliseconds; the VIA1 tick reaches the guest at about 22 % of its rate (97 % with the patch), which alters the timing of games and of the emulated CIAs' interrupts |
| qemu-macfb-dafb-base.patch | the DAFB video base registers do not move the displayed picture (SetPanning of Mac.card: double-buffered Picasso96 screens) |
| qemu-scsi-daynaport.patch, qemu-bluescsi-toolbox.patch | no DaynaPORT network device, no Toolbox commands of the BlueSCSI |
| qemu-scsi-cd-audio.patch | no audio tracks on a CD-ROM drive |
| qemu-via-timek-hold.patch | rare system error at the start of the Mac ROM on a loaded host (1 of 35 starts) |
| qemu-m68k-pack-unpk.patch | PACK and UNPK run as OR, and the word after them as an instruction. Needed for programs that use them; a game that unpacks its score with UNPK ends with an access fault |
| qemu-m68k-cpush.patch | after CPUSH or CINV the instructions translated before are executed; code that changes instructions further on in its block runs the old ones once |
| qemu-adb-end-of-read.patch | a key pressed while the processor is held up at the end of an ADB read can be lost |
| qemu-m68k-illegal-00c0.patch | qemu ends ("insn_opsize: code should not be reached") at one of the words $00C0-$00CF, $00D8-$00E7 and $00FC-$00FF, also in data behind a program's code; illegal instructions on the CPU. Met by some games started from their disk, not by the start |
| qemu-m68k-interrupt-sr.patch | an interrupt in a program with the trace bit set enters its handler traced; the instructions of the handler go to the program's trace vector. Needed for programs that trace themselves, such as a loader that decodes its code |
| qemu-m68k-stop.patch | a program in STOP goes on at an interrupt that its mask holds back |
| qemu-m68k-precise-smc.patch | a program that writes instructions just ahead of itself runs the old ones and can end with an error |
| qemu-m68k-packed-decimal.patch | a program that uses packed decimal numbers of the FPU stands still at the first one |
| qemu-tcg-code-map.patch, qemu-mutex-spin.patch | lower speed of qemu (boot/docs/bench.md "The qemu build") |
| qemu-tcg-full-buffer.patch | rare crash of qemu when its translation buffer is full |
| qemu-icount-warp.patch | with `-icount sleep=off` two runs from one start can differ on a loaded host |
| qemu-coreaudio-volume.patch, qemu-esp-pdma-stall.patch | for tests: sound output silent unless QEMU_AUDIO_VOLUME is set; SCSI pseudo-DMA stalls with bus errors |
| qemu-scsi-disk-guest-time.patch | for measurements: AOS_DISK_NS, a disk answers after a set time of the guest's clock; no change without the variable |

Build on macOS: boot/qemupatches/build_qemu.sh fetches, checks, patches and builds qemu into a separate prefix. Requirements: Xcode command line tools;
glib, pixman, pkg-config and ninja from Homebrew; Python 3.11 or later.

    QEMU_PATCHES=qemu-m68k-movec-68040.patch sh boot/qemupatches/build_qemu.sh $HOME/qemu-aosmac

With PACK and UNPK:

    QEMU_PATCHES="qemu-m68k-movec-68040.patch qemu-m68k-pack-unpk.patch" sh boot/qemupatches/build_qemu.sh $HOME/qemu-aosmac

Build on Linux: the steps of build_qemu.sh without the Cocoa display, in a separate drawer. Packages: Ubuntu 24.04 names, the minimal set of qemu's
docs/devel/build-environment.rst with libslirp-dev for --enable-slirp; without libfdt-dev configure ends at "Subproject dtc is buildable: NO".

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

Run of these lines: linux/amd64 container of Ubuntu 24.04 on an arm64 Mac under Rosetta, 2026-12-17; build 555-601 s; an image of this
tool started headless, Workbench on the screen 16 s after the start.

| Display | Condition |
|---|---|
| VNC, localhost:5900 ("VNC server running on ::1:5900") | the packages above |
| window, -display gtk | libgtk-3-dev among the packages; listed in `-display help`, start under Xvfb (2026-12-17) |

Command line, printed by `--mac-rom <rom>` for the image written:

    qemu-system-m68k -M q800 -m 64 -bios <mac rom> -device scsi-hd,scsi-id=0,drive=hd0 \
        -drive if=none,id=hd0,file=<image>,format=raw

| Argument | Data |
|---|---|
| `scsi-id` | ID of `--scsi-id`, or of the image's name |
| `-m 64` | RAM in MB, as in the measurements |
| `,snapshot=on` in the `-drive` option | image not changed; without it the guest writes to the image |
