# aos68kmac preview

AmigaOS port for 68k Macintosh computers. Prerelease of version 0.1, state of development.

| Subject | Data |
|---|---|
| Machine | Quadra 800 |
| Contents | image tool `wrapper.py` with its window; the port's compiled parts |
| Output | preinstalled hard drives, installer CDs, block copies of disks, Kickstart files |
| Input | files supplied by the user |
| Not contained | Kickstart, Workbench, Picasso96, Mac ROM, Mac OS and AROS files |
| Pending for version 0.1 | Macintosh SE/30; one startup disk and one installer CD for both machines |

## Functions

Extent of each function: README.md "Functions".

| Part | Functions |
|---|---|
| Chip set | OCS, ECS, AGA, CD32, Chunky; PAL, NTSC; copper, blitter, bitplanes, sprites, collisions, Paula, CIAs, Akiko |
| Processor and memory | 68000 compatibility, CPU presented, caches, chip RAM up to 8 MB |
| Display | native screens in the Mac's frame buffer; Picasso96 2.0 with Mac.card; up to four further displays |
| Sound | Paula, audio.device, CD audio, AHI 4.18 |
| Drives | SCSI drives, CD-ROM, disk image files, ADF and extended ADF, the Mac's built-in floppy drive |
| File systems | HFS, HFS+, HFSX, ISO 9660, folder disks, system folders, shared folder of the BlueSCSI |
| Input | ADB keyboard, mouse and game pads; joystick layer on the keyboard |
| Connections | serial ports, MIDI, Kermit, ImageWriter II; built-in Ethernet, Wi-Fi of the BlueSCSI, PPP and SLIP by modem, AmiTCP/IP |
| Programs | WHDLoad, save states, CD32 discs; programs for the 68k Mac OS (extra Macintosh Software Support, with a Mac OS 7.6.1 of the user) |
| Settings | Early Startup Control, profiles, extras chosen per partition |
| Diagnostics | HWProbe, Full Check, hardware test, crash records, status overlay |

## Files

`aos68kmac.zip`: one archive for macOS, Linux and Windows. Contents: the drawer aos68kmac:

| Name | Use |
|---|---|
| aos68kmac.command | start of the window: double click on macOS, `sh aos68kmac.command` on Linux |
| aos68kmac.bat | start of the window on Windows |
| wrapper.py | the tool; list of the commands: `python3 wrapper.py` |
| README.txt | start, commands, files written |
| lib | modules, the port's compiled parts, amitools 0.10 |

| Subject | Data |
|---|---|
| Requirements | Python 3.7 or later; window: tkinter with Tk 8.6 or later |
| Installation | none |
| Settings of the window | drawer aos68kmac-settings beside wrapper.py |

## Commands

| Command | Output | Document |
|---|---|---|
| `window` | the window for the commands below | wrapper/README.md "aos68kmac, the window" |
| `build` | hard drive image with one volume | wrapper/README.md "Use", "Inputs" |
| `drive` | hard drive with several partitions, as an image file or on an attached drive | boot/docs/install.md "Installation on the host" |
| `cd` | installer CD | boot/docs/install.md "Install CD" |
| `copy` | block copy of a disk or an image | wrapper/README.md "Copy" |
| `report` | fault report of a startup disk, without personal data | wrapper/README.md "Fault report" |
| `qemu` | qemu command for an image or an installer CD | wrapper/README.md "qemu" |
| `list`, `export` | Kickstarts of a file, their modules; one Kickstart as a file | wrapper/README.md "Kickstart export" |
| `edit` | changed Kickstart | wrapper/README.md "Kickstart editor" |

| File supplied | Condition | Without the file |
|---|---|---|
| Kickstart ROM image | accepted or refused by content | none; not needed with AROS |
| AROS, ROM and system | download of the latest release by the tool, or its package | none |
| Volume images, FFS or OFS (DosType DOS\0 to DOS\7, no Rigid Disk Block) | read, not written; needed for an installer CD | no Workbench partition |
| Picasso96 2.0, Aminet LhA archive | needed for an installer CD | chip set display only |
| ROM of the Quadra 800 (stored checksum $F1ACAD13) | qemu only | no start in qemu |

## Use of an image

| Host of the image | Conditions |
|---|---|
| BlueSCSI in the Quadra 800 | file name HDx0_512.hda on the SD card, x: SCSI ID 0 to 6; no other image at the same SCSI ID |
| qemu | version 11.1.2 with patches; build, patches and command line: wrapper/README.md "qemu" |

At least 8 MB of RAM; no disk in the Mac's floppy drive at startup. Order of the startup disks: boot/docs/loader.md "SCSI ID of the startup disk".

## State

| Subject | State |
|---|---|
| Quadra 800 | earlier version, before the custom chip emulation: Workbench reached (date not recorded); present version: no run recorded |
| Quadra 610, 650; Centris 610, 650 | same ROM; accepted by the loader, not tested |
| other Macs | not supported; returned to their ROM with a message |
| BlueSCSI, ADB game pads, MIDI interfaces, modems, printers, Ethernet, built-in floppy drive, further display cards | no run recorded on the hardware |
| qemu 11.1.2 with the project's patches | test machine; results in the document of each function; speed and memory figures: boot/docs/test-results.md |
| Speed | known from qemu only, in instructions counted, not in bus cycles |

Pending on the Quadra 800: HWProbe (speed, display, cache coherency, FPU, SCSI pseudo-DMA, sound chip, interrupt button), hardware test.
Limits: README.md "Limits".

## Macintosh Software Support

| Subject | Data |
|---|---|
| Requirements | ROM of the Quadra 610, 650 or 800; Mac OS 7.6.1 on a Mac partition, a CD or in an image file; more than 7 MB of free memory |
| Start of a program | its icon on a Mac volume; its name in the Shell |
| Written | the volume Documents (SYS:Macintosh/Documents); no Mac volume |
| Missing | sound, serial ports, network, clipboard shared with AmigaOS |
| Runs | qemu only |
| Document, programs tried | boot/docs/macintosh-software.md in the source |

## AROS

Not contained in the archive. ROM and system: `wrapper.py aros --download`, or `Latest Release...` on the tab Volumes; from the AROS project (https://aros.sourceforge.io), AROS
Public License 1.1. Source, checks and the changes to the copy of the ROM in RAM: boot/docs/aros.md in the source.

