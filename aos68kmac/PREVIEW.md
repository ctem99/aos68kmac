# aos68kmac preview

AmigaOS port for 68040 Macintosh computers (Quadra 800). Prerelease, state of development.

| Subject | Data |
|---|---|
| Contents | image tool, Python program `aosmac.py` |
| Output | startup images, hard drives, installer CDs, copies of disks |
| Operation | command line, window |
| Input | files supplied by the user |
| Not contained, in the prerelease and in the source | Kickstart, Workbench, Picasso96 and Mac ROM files |

## Subject

| Part | Function |
|---|---|
| Kickstart | in RAM, on a Mac without an Amiga chip set |
| Custom chips, CIAs | emulated at their Amiga addresses under the MMU of the 68040 |
| Native Amiga screens | drawn into the Mac's frame buffer |
| RTG screens | Picasso96 2.0 with the port's driver, Mac.card |
| Mac hardware used | SCSI, sound, serial ports and MIDI, CD-ROM, Ethernet through the DaynaPORT of the BlueSCSI (README.md) |

Image of `aosmac.py build`: Mac part (partition map, disk driver, HFS volume with the loader and the cartridge); copy of the volume supplied, with
the port's extras.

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
| Window | aos68kmac/README.md "aos68kmac, the window" |
| Making of the archive | aos68kmac/README.md "The packed tool" |

## Inputs

    python3 aosmac.py build [--kickstart <rom>] [--hdf <volume.hdf>] [--p96 <archive or drawer>]
                            [--mac-rom <rom>] [--to <image or drawer>]

| Option | Value | Without the option |
|---|---|---|
| `--kickstart` | Kickstart ROM image, accepted or refused by content | AROS ROM (notice below) |
| `--hdf` | FFS or OFS volume image (DosType DOS\0 to DOS\7, no Rigid Disk Block); read, not written; the image holds a copy | no Workbench partition |
| `--p96` | Picasso96 2.0: Aminet LhA archive or drawer of its files | chip set display only |
| `--mac-rom` | ROM of the Quadra 800 (stored checksum $F1ACAD13); the ROM is checked and the qemu command for the image is printed | not needed for the image |
| `--to` | image file, or drawer for HD00_512.hda | HD00_512.hda in the current drawer |
| `--scsi-id` | SCSI ID of the hard drive, 0 to 6; in a drawer the name begins with it (HDx0_512.hda) | 0 |

All options, partition sizes and further Kickstart files included: aos68kmac/README.md "Inputs".

| Exit status | Meaning |
|---|---|
| 1 | a file missing or not accepted, named in one line |
| 2 | usage error |

## Outputs

One image file, default HD00_512.hda. BlueSCSI name: HDxy_512.hda for SCSI ID x, LUN y, 512-byte sectors.

- Quadra 800: the image on the SD card of the BlueSCSI as HDx0_512.hda, x from 0 to 6; no other image at the same SCSI ID.
- qemu: version 11.1.2 with the patch boot/qemupatches/qemu-m68k-movec-68040.patch, needed by the AROS ROM and by WHDLoad. An
  image with a Kickstart also starts in unpatched qemu 11.1.2 (tested with Kickstart 40.063). Command, as printed
  with `--mac-rom`:

      qemu-system-m68k -M q800 -m 64 -bios <mac rom> -device scsi-hd,scsi-id=0,drive=hd0 \
          -drive if=none,id=hd0,file=<image>,format=raw

  The guest writes to the image; with `,snapshot=on` in the `-drive` option the image is not changed.
  Build of qemu on macOS and Linux: aos68kmac/README.md "qemu".

## State

| Machine | State |
|---|---|
| Quadra 800 | target; no measurement on the machine recorded; behaviour, speed and settings known from qemu only |
| Quadra 610, 650; Centris 610, 650 | same ROM; accepted by the loader, not tested |
| other Macs | returned to their ROM (README.md "Machines") |

Pending on the Quadra 800: HWProbe (speed, display, cache coherency, FPU, SCSI pseudo-DMA, sound chip, interrupt button), hardware test.

Test suite in qemu, 2026-12-17, source of that date: 52 of 52 tests passed.

| Subject | Data |
|---|---|
| Emulator | qemu 11.1.2 with the project's 9 patches (boot/qemupatches/build_qemu.sh), 64 MB of RAM |
| Host | macOS, arm64 |
| Test material | Kickstart 40.063; a Workbench 3.1 volume with Picasso96 2.0 |
| Start | to Workbench, with the Kickstart and with the AROS ROM |
| Display | chip set display, Picasso96 screens |
| Settings | Early Startup Control |
| Ports | sound, serial, MIDI and printer ports; SLIP |
| Drives | floppy images, CD-ROM and HFS volumes, folder disks, system folders |
| Diagnostics | crash reports, Full Check, hardware test |
| Measurements | free RAM and speed against their references; speed in instructions counted, not in bus cycles, and no measure of the machine |
| Image tool | image of `aosmac.py build`; its Workbench screen equal to the reference |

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
