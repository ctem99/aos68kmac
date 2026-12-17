# aosmac68k preview, 2026-12-17

A preview of the current state, not a release: AmigaOS 3.1 on a 68040 Macintosh, the Quadra 800. This
pre-release holds the image tool, `aosmac`, which builds a bootable disk image from your own files. No Kickstart,
Workbench, Picasso96 or Mac ROM file is in it, and none is in the source.

## What it is

aosmac68k boots stock Kickstart 3.1 (40.063) on a Mac with no Amiga chip set. The custom chips and CIAs are
emulated at their Amiga addresses under the 68040 MMU; native Amiga screens are drawn into the Mac's frame
buffer, and Picasso96 2.0 with the port's Mac.card draws RTG screens directly. SCSI, sound, serial and MIDI,
Ethernet over the BlueSCSI's DaynaPORT and CD-ROM run on the Mac's own hardware (README.md).

`aosmac build` writes one image that holds the Mac side (partition map, Mac driver, HFS boot volume with the
port's loader and cartridge) and a copy of your Workbench volume with the port's Amiga parts installed.

## Files

| File | For |
|---|---|
| aosmac-macos-arm64 | macOS on Apple silicon |
| aosmac-macos-x86_64 | macOS on Intel |
| aosmac-linux-x86_64 | Linux x86_64 (made by the GitHub Actions workflow aosmac.yml) |
| aosmac-windows-x86_64.exe | Windows x86_64 (made by the same workflow) |
| aosmac-parts.zip | the port's compiled parts, the ones inside the executables: aosmac/freeze.py --parts takes them to freeze the tool on a host without the m68k compiler (the workflow does so for Linux and Windows) |

Each executable is one file holding Python, amitools 0.10, the tool and the compiled parts. Source:
aosmac/aosmac.py; aosmac/README.md tells how the executables are made.

## Inputs

    aosmac build --kickstart <rom> --hdf <workbench.hdf> [--p96 <archive or drawer>]
                 [--mac-rom <rom>] [--to <image or drawer>] [--mac q800]

- `--kickstart`: Kickstart 3.1 40.063, the 512 KB A500/A600/A2000 ROM, accepted by its sha256 only. Without it
  the image boots the AROS ROM (its notice below).
- `--hdf`: a Workbench 3.1 volume image, FFS or OFS (DosType DOS\0 to DOS\7, no Rigid Disk Block). It is
  read, never written: the image gets a copy.
- `--p96`: Picasso96 2.0, its Aminet LhA archive or a drawer of its files. Without it the image has the chip
  set display only.
- `--mac-rom`: the Quadra 800's ROM (stored checksum $F1ACAD13). Not needed for the image; with it the tool
  checks the ROM and prints the qemu command for the image.
- `--to`: the image file, or a drawer for HD00_512.hda; default HD00_512.hda in the current drawer.
- `--mac`: the Mac model; q800 is the only one.

A missing or wrong file is named in one line; exit status 1. A usage error: exit status 2.

## Outputs

One image file, by default HD00_512.hda: BlueSCSI's name for SCSI ID 0, LUN 0, 512-byte sectors.

- On the Quadra 800: copy it to the BlueSCSI's SD card as HD00_512.hda (no other image at ID 0) and start the
  Mac from it.
- In qemu: qemu 11.1.2 with one patch, boot/tests/qemu-m68k-movec-68040.patch (needed by the AROS ROM image and
  by WHDLoad; the Kickstart image also boots in stock qemu 11.1.2). The command (`--mac-rom` prints it):

      qemu-system-m68k -M q800 -m 64 -bios <mac rom> -device scsi-hd,scsi-id=0,drive=hd0 \
          -drive if=none,id=hd0,file=<image>,format=raw

  The guest writes the image like a disk; `,snapshot=on` on the `-drive` option keeps it unchanged.
  aosmac/README.md "qemu" has the build steps for macOS and Linux.

## State

- Target: the Quadra 800. The loader also starts on the Quadra and Centris 610 and 650, which have the same
  ROM and are not tested on their own; every other Mac is turned back to its ROM (README.md).
- qemu: the test suite (`make test`, boot/tests/run.py; boot/docs/tests.md) passed 52 of 52 on 2026-12-17 on
  the source of this preview, in qemu 11.1.2 with the project's 9 patches (boot/tests/build_qemu.sh), Kickstart
  40.063, Workbench 3.1 with Picasso96 2.0, 64 MB, on a macOS arm64 host. It covers the boot to Workbench on
  Kickstart and on the AROS ROM, the chip set display and Picasso96 screens, the boot menu and its settings,
  sound, serial, MIDI and printer ports, SLIP, floppy images, CD-ROM and HFS volumes, the folder and system
  folder features, crash reports, the Full Check and the hardware test, free RAM and speed against their
  references, and test `aosmac`: the tool's image boots to Workbench, its screen equal to the reference.
  Speed figures from qemu count instructions, not bus cycles; they are no measure of the real machine.
- Real Quadra 800: no measurement from the real machine is recorded yet. The first real run (HWProbe's speed,
  display, cache coherency, FPU, SCSI pseudo-DMA, sound chip and interrupt button sets, and the hardware test)
  is prepared and waits; its results go into a later preview. Until then the port's behaviour, speed and
  settings on the Quadra 800 are those found in qemu only.

## AROS ROM notice

The executables carry the AROS ROM and these files: LICENSE, ACKNOWLEDGEMENTS, NOTICE.md (boot/rom/aros/ in the
source). The notice:

The two ROM images in this directory are the AROS Kickstart replacement ROM for m68k Amigas, made by
the AROS Development Team (https://aros.sourceforge.io, https://github.com/aros-development-team/AROS).
They are AROS Research Operating System software, Copyright (C) 1995-2026 The AROS Development Team,
licensed under the AROS Public License version 1.1: the file LICENSE here, also at
https://aros.sourceforge.io/license.html. The AROS distribution's acknowledgements of third-party code
are in ACKNOWLEDGEMENTS.

The images are not part of aosmac68k and are not covered by its terms. They are distributed here as
executables, unmodified, as the AROS project published them.

### Where they come from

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

### What aosmac68k does with them at run time

The files stay unmodified. When aosmac68k starts the AROS ROM on a Macintosh, its loader reads the two
images into RAM, changes these words of that copy (boot/stage2.c aros_patch, in this repository), adds code
in the free space at the end of the main ROM (boot/stage2.S aros_blob) and copies it to the ROM's addresses.
The changes are made because the Mac has no Amiga chipset:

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
