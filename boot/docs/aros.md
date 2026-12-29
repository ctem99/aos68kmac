# AROS

ROM and system of AROS for m68k (AROS Research Operating System, The AROS Development Team, https://aros.sourceforge.io). No file of AROS is in this repository, in
the compiled parts or in the packed tool.

## Origin

| Subject | Data |
|---|---|
| Release | the nightly build for amiga-m68k; no numbered release and no snapshot for m68k (aros.sourceforge.io/download.html, sections "Nightly Builds" and "Snapshots"; the project's files on SourceForge; 2026-12-28) |
| Package | AROS-<date>-amiga-m68k-boot-iso.zip: aros-amiga-m68k.iso, LICENSE, ACKNOWLEDGEMENTS |
| List | https://sourceforge.net/projects/aros/rss?path=/nightly2: address, size and MD5 of each file. A build without a package for m68k: the builds before it, six at most |
| Checks | size, MD5, checksums of the zip archive |
| ROM | boot/amiga/aros-rom.bin at $F80000, boot/amiga/aros-ext.bin at $E00000 |
| Licence | AROS Public License 1.1: LICENSE of the package, https://aros.sourceforge.io/license.html |
| Source | https://github.com/aros-development-team/AROS at the revision that the ROM names ("Version Git") |

Program: ../aros.py. Command and drawer: ../../wrapper/README.md "AROS".

## ROM

The files are not modified. Stage 2 changes the copy in RAM before the start (stage2.c aros_patch), at places found by their words (arosfix.h). `wrapper.py` makes the same search
with the same table when a package is taken and when an image is made. A ROM without one of the places is refused, with the name of the place.

| Place | Change | Reason |
|---|---|---|
| cpu_detect, MOVEC to ITT0, ITT1, DTT0, DTT1 | NOP | the cartridge's MMU set-up |
| kernel.resource, two waits for CIA-A's TOD | branch removed | the TOD runs after the cartridge's start only |
| kernel.resource, DebugPutChar | jump to the cartridge's console | no Paula |
| expansion.library, ConfigChain | no Zorro III configuration read at $FF000000 | NuBus slot space |
| expansion.library, findmbram | no RAM scan above 16 MB | I/O of the Mac at $50000000 |
| cia.resource, two reads of ICR | call of the cartridge's routine that clears the flags read | as the 8520 does |
| RomTags mmu, audio.device, battclock.resource | disabled | modules of the cartridge in their place |
| RomTag trackdisk.device | start of the added code that mounts DF0: to DF3: | trackdisk.device of the cartridge |
| last 512 free bytes of aros-rom.bin | added code (stage2.S aros_blob) | |

Builds with every place: 2026-11-18 (4fc7c0b7f5), 2026-12-10 (79f9976d5b), 2026-12-28 (2272f8507b).

## System

FFS volume of the CD's files, with their names, protection bits and contents.

| Left out | Reason |
|---|---|
| Developer | files for programmers, 286 MB; with `--developer` included |
| boot, Emergency-Boot, Emergency-Boot.info, Emergency-Boot.adf | start of AROS from another Kickstart |
| .backdrop | icon of AROS's installer, for the drives of an Amiga, on the desktop |
| files with names of more than 30 characters | limit of FFS; ten font files in the build of 2026-12-28 |

Added: the line `Stack 65536` at the start of S:Startup-Sequence. Without it Wanderer has 8192 bytes of stack and writes below them while it draws its icons, into the stack of the
command that started it, which then returns to an invalid address (builds of 2026-11-18 and 2026-12-28).

Extras offered: Macintosh Tools, CD and Macintosh Volumes, Macintosh Software Support, Hardware Check, Macintosh Floppy Drive, Writing on HFS+ Volumes, Ethernet, BlueSCSI Wi-Fi, BlueSCSI Shared Folder, Kickstart Files.
Extras not offered, with the reason: ../extras.py AROS.

| Condition | Result |
|---|---|
| Kickstart other than the AROS ROM | refused for the boot partition: "None of the programs on this disk are expected to operate under any version of AmigaOS at this time" (README.txt of the package); 40.68: exception during the startup |
| installer CD | not accepted: the installer writes the CD's Kickstart to the hard drive |

## Runs

qemu, Quadra 800, build of 2026-12-28, 2026-12-28:

| Subject | Result |
|---|---|
| Desktop | 64 MB and 8 MB of RAM; 640x480 and 1152x870 |
| Input | mouse, double click, windows of drawers; a line typed in the Shell |
| Program from the desktop | Prefs/Appearance; 2026-12-29: a Mac program from its icon on a Mac volume, twice, ended by Quit (macintosh-software.md) |
| Volumes | AROS (FFS, read and written), the Mac volume AmigaOS (HFS, read) |
| Second start, Shut Down | desktop; the Mac off |
| Display | screen of the chip set in four colours. Mac.card with AROS's Picasso96 driver (p96gfx.hidd): no display |
