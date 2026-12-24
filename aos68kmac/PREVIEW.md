# aos68kmac preview

State of development, not a release: AmigaOS on a 68040 Macintosh, the Quadra 800. The pre-release holds the image
tool for the command line, `aosmac`, which builds a startup disk image from files supplied by the user, and the window
`aos68kmac`, which builds hard drives and installer CDs and copies disks. Neither the
pre-release nor the source holds a Kickstart, Workbench, Picasso96 or Mac ROM file.

## Subject

The Kickstart runs from RAM on a Mac without an Amiga chip set. The custom chips and CIAs are emulated at their Amiga
addresses under the 68040's MMU. Native Amiga screens are drawn into the Mac's frame buffer; RTG screens are drawn by
Picasso96 2.0 with the port's driver, Mac.card. SCSI, sound, serial and MIDI, CD-ROM, and Ethernet through the
BlueSCSI's DaynaPORT use the Mac's hardware (README.md).

`aosmac build` writes one image: the Mac part (partition map, disk driver, HFS volume with the loader and the
cartridge) and a copy of the volume supplied, with the port's additions.

## Files

| File | Use |
|---|---|
| aosmac-macos-arm64, aos68kmac-macos-arm64 | macOS on Apple silicon |
| aosmac-macos-x86_64, aos68kmac-macos-x86_64 | macOS on Intel |
| aosmac-linux-x86_64, aos68kmac-linux-x86_64 | Linux x86_64 (made by the GitHub Actions workflow aosmac.yml) |
| aosmac-windows-x86_64.exe, aos68kmac-windows-x86_64.exe | Windows x86_64 (made by the same workflow) |
| aosmac-parts.zip | the port's compiled parts, as in the executables; input of `aos68kmac/freeze.py --parts` on a host without the m68k compiler |

Each executable is one file with Python, amitools 0.10, the tool and the compiled parts; the window's also has tkinter with
Tcl/Tk. Sources: aos68kmac/aosmac.py, aos68kmac/aos68kmac.py. The window keeps its settings in the drawer aos68kmac-settings
beside its executable; its use: aos68kmac/README.md "aos68kmac, the window". Making of the executables: aos68kmac/README.md "Executables".

## Inputs

    aosmac build [--kickstart <rom>] [--hdf <volume.hdf>] [--p96 <archive or drawer>]
                 [--mac-rom <rom>] [--to <image or drawer>]

- `--kickstart`: a Kickstart ROM image, accepted or refused by its contents. Without it the image starts the AROS ROM
  (notice below).
- `--hdf`: an FFS or OFS volume image (DosType DOS\0 to DOS\7, no Rigid Disk Block). It is read, not written; the
  image holds a copy. Without it the hard drive has no Workbench partition.
- `--p96`: Picasso96 2.0, its Aminet LhA archive or a drawer of its files. Without it the image has the chip set
  display only.
- `--mac-rom`: the Quadra 800's ROM (stored checksum $F1ACAD13). Not needed for the image. With it the ROM is checked
  and the qemu command for the image is printed.
- `--to`: the image file, or a drawer for HD00_512.hda; default HD00_512.hda in the current drawer.

All options, partition sizes and further Kickstart files included: aos68kmac/README.md "Inputs". Exit status 1: a file
missing or not accepted, named in one line; 2: a usage error.

## Outputs

One image file, by default HD00_512.hda: BlueSCSI's name for SCSI ID 0, LUN 0, 512-byte sectors.

- Quadra 800: the image on the BlueSCSI's SD card as HD00_512.hda, with no other image at SCSI ID 0.
- qemu: version 11.1.2 with the patch boot/qemupatches/qemu-m68k-movec-68040.patch, which the AROS ROM and WHDLoad need. An
  image with a Kickstart also starts in unpatched qemu 11.1.2 (tested with Kickstart 40.063). The command, as printed
  with `--mac-rom`:

      qemu-system-m68k -M q800 -m 64 -bios <mac rom> -device scsi-hd,scsi-id=0,drive=hd0 \
          -drive if=none,id=hd0,file=<image>,format=raw

  The guest writes to the image as to a disk; with `,snapshot=on` in the `-drive` option the image is not changed.
  Build of qemu on macOS and Linux: aos68kmac/README.md "qemu".

## State

- **Machines.** Target: the Quadra 800. The Quadra and Centris 610 and 650 have the same ROM and are accepted by the
  loader, not tested. Every other Mac is returned to its ROM (README.md "Machines").
- **qemu.** The test suite of that time: 52 of 52 tests passed on 2026-12-17, on the source of that
  day. Test material: qemu 11.1.2 with the project's 9 patches (boot/qemupatches/build_qemu.sh), Kickstart 40.063, a
  Workbench 3.1 volume with Picasso96 2.0, 64 MB of RAM, a macOS arm64 host. Subjects: the start to Workbench on the
  Kickstart and on the AROS ROM; chip set display and Picasso96 screens; the Early Startup Control and its settings;
  sound, serial, MIDI and printer ports; SLIP; floppy images; CD-ROM and HFS volumes; folder disks and system
  folders; crash reports, Full Check and hardware test; free RAM and speed against their references; the image of
  `aosmac build`, its Workbench screen equal to the reference. Speed figures from qemu count instructions, not bus
  cycles, and are no measure of the machine.
- **Quadra 800.** No measurement on the machine recorded. Behaviour, speed and settings are known from qemu only.
  Pending: HWProbe (speed, display, cache coherency, FPU, SCSI pseudo-DMA, sound chip, interrupt button) and the
  hardware test.

## AROS ROM notice

The executables hold the AROS ROM with its files LICENSE, ACKNOWLEDGEMENTS and NOTICE.md (boot/rom/aros/ in the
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
