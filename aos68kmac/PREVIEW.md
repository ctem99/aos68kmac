# aos68kmac preview

AmigaOS port for 68k Macintosh computers. Prerelease of version 0.1, state of development.

| Subject | Data |
|---|---|
| Machine | Quadra 800 |
| Contents | image tool `aosmac.py` with its window; the port's compiled parts; AROS ROM |
| Output | preinstalled hard drives, installer CDs, block copies of disks, Kickstart files |
| Input | files supplied by the user |
| Not contained | Kickstart, Workbench, Picasso96 and Mac ROM files |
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
| Programs | WHDLoad, save states, CD32 discs |
| Settings | Early Startup Control, profiles, extras chosen per partition |
| Diagnostics | HWProbe, Full Check, hardware test, crash records, status overlay |

## Files

`aos68kmac.zip`: one archive for macOS, Linux and Windows. Contents: the drawer aos68kmac:

| Name | Use |
|---|---|
| aos68kmac.command | start of the window: double click on macOS, `sh aos68kmac.command` on Linux |
| aos68kmac.bat | start of the window on Windows |
| aosmac.py | the tool; list of the commands: `python3 aosmac.py` |
| README.txt | start, commands, files written |
| lib | modules, the port's compiled parts, AROS ROM, amitools 0.10 |

| Subject | Data |
|---|---|
| Requirements | Python 3.7 or later; window: tkinter with Tk 8.6 or later |
| Installation | none |
| Settings of the window | drawer aos68kmac-settings beside aosmac.py |

## Commands

| Command | Output | Document |
|---|---|---|
| `window` | the window for the commands below | aos68kmac/README.md "aos68kmac, the window" |
| `build` | hard drive image with one volume | aos68kmac/README.md "Use", "Inputs" |
| `drive` | hard drive with several partitions, as an image file or on an attached drive | boot/docs/install.md "Installation on the host" |
| `cd` | installer CD | boot/docs/install.md "Install CD" |
| `copy` | block copy of a disk or an image | aos68kmac/README.md "Copy" |
| `qemu` | qemu command for an image or an installer CD | aos68kmac/README.md "qemu" |
| `list`, `export` | Kickstarts of a file, their modules; one Kickstart as a file | aos68kmac/README.md "Kickstart export" |
| `edit` | changed Kickstart | aos68kmac/README.md "Kickstart editor" |

| File supplied | Condition | Without the file |
|---|---|---|
| Kickstart ROM image | accepted or refused by content; needed for an installer CD | AROS ROM |
| Volume images, FFS or OFS (DosType DOS\0 to DOS\7, no Rigid Disk Block) | read, not written; needed for an installer CD | no Workbench partition |
| Picasso96 2.0, Aminet LhA archive | needed for an installer CD | chip set display only |
| ROM of the Quadra 800 (stored checksum $F1ACAD13) | qemu only | no start in qemu |

## Use of an image

| Host of the image | Conditions |
|---|---|
| BlueSCSI in the Quadra 800 | file name HDx0_512.hda on the SD card, x: SCSI ID 0 to 6; no other image at the same SCSI ID |
| qemu | version 11.1.2 with patches; build, patches and command line: aos68kmac/README.md "qemu" |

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

## AROS ROM notice

Contained in the archive: AROS ROM with its files LICENSE, ACKNOWLEDGEMENTS and NOTICE.md (boot/rom/aros/ in the
source). Text of NOTICE.md:

The two ROM images in this directory are the AROS Kickstart replacement ROM for m68k Amigas, made by
the AROS Development Team (https://aros.sourceforge.io, https://github.com/aros-development-team/AROS).
They are AROS Research Operating System software, Copyright (C) 1995-2026 The AROS Development Team,
licensed under the AROS Public License version 1.1: the file LICENSE here, also at
https://aros.sourceforge.io/license.html. The AROS distribution's acknowledgements of third-party code
are in ACKNOWLEDGEMENTS.

The images are not part of aos68kmac and are not covered by its terms. They are distributed here as
executables, unmodified, as the AROS project published them.

### Origin

| File | sha256 |
|---|---|
| aros-rom.bin (main ROM, mapped at $F80000) | f765a8b82a558d25b46a2da9a86606d62f9403dee6d614df71bc0cbcb84b7146 |
| aros-ext.bin (extension ROM, mapped at $E00000) | e943b5c56ff8c8d2a638282af1bd625a9c2950b7f786894e2a9df70839674f84 |
| LICENSE, ACKNOWLEDGEMENTS | as in the package below |

- Package: AROS nightly build 20261210, AROS-20261210-amiga-m68k-boot-iso.zip
  (https://sourceforge.net/projects/aros/files/nightly2/20261210/Binaries/AROS-20261210-amiga-m68k-boot-iso.zip/download;
  sha256 1870d621b927cd2ebd2ad5c2eddba2b585bd890a4d9a05da8d8ace4e9022de2f). The images are
  boot/amiga/aros-rom.bin and boot/amiga/aros-ext.bin of the package's aros-amiga-m68k.iso; LICENSE and
  ACKNOWLEDGEMENTS are at the top of the package.
- Source code: the Source Code of these executables is available under the terms of the AROS Public
  License from the AROS project's repository, https://github.com/aros-development-team/AROS, at commit
  79f9976d5b1ae5303d9dc292329456253b0acae1 (2026-12-09), the revision the ROM names ("Version Git
  79f9976d5b"). The m68k Amiga parts are in arch/m68k-amiga/.

### Changes at run time

The files are not modified. At the start of the AROS ROM on a Macintosh, the loader of aos68kmac reads the two
images into RAM, changes the words listed below in that copy (boot/stage2.c aros_patch, in this repository), adds
code in the free space at the end of the main ROM (boot/stage2.S aros_blob) and copies it to the ROM's addresses.
Reason for the changes: a Mac has no Amiga chip set.

- arch/m68k-amiga/boot/cpu_detect.S: the four MOVECs to the transparent translation registers become
  NOPs (the cartridge's MMU set-up keeps its own);
- arch/m68k-amiga/boot/rom_init.S: the bounds of the memory tests at $C00000 and of chip RAM become the ends of
  the RAM that the memory layout has there (boot/cart/vecs.c patch_extmem, patch_locmem);
- arch/m68k-amiga/kernel/kernel_timer.c: the two waits for the CIA-A TOD tick lose their branch;
- arch/m68k-amiga/kernel debug output: its character routine jumps to the cartridge's console;
- arch/m68k-amiga/expansion/configchain.c: no Zorro III configuration read at $FF000000 and no
  motherboard RAM scan above 16 MB;
- arch/m68k-amiga/cia (cia_interrupt.c, seticr.c): the two reads of the CIA interrupt control register
  call the cartridge's routine that clears the flags read, as the chip does;
- the RomTags of mmu, audio.device, battclock.resource and card.resource are disabled, and the cartridge's own
  modules replace audio.device and battclock.resource; trackdisk.device's RomTag starts the added code that mounts DF0:-DF3: for the
  cartridge's own trackdisk.device (as AROS's trackdisk.device does).

The code that makes these changes is in this repository (first written 2026-12-10).

### Warranty

The AROS Public License, section 7: the Covered Code is provided "AS IS", without warranty of any kind.
