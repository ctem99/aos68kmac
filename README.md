# aosmac68k

A bare-metal port of AmigaOS, up to AmigaOS 3.9, to 68k Macintosh computers. No Mac OS runs underneath:
the Mac's ROM only reads the boot blocks from SCSI, and from then on the machine belongs to AmigaOS. The
Amiga's own ROM, Kickstart 3.1 (40.063), runs unchanged on the Mac's 68040, with no Amiga chip set in the
machine.

The current build is for the Quadra 800. It is built on Kickstart 3.1 (40.063) and tested with Workbench 3.1.
Kickstart 3.1 40.068, in its A1200 and A4000 ROMs, is to become the ROM it is built on, with 40.063 still
accepted (PLAN.md "Kickstart 40.068 for the Quadra 800 build").

## The names used here

- **AmigaOS** is the whole system: the Kickstart ROM and the Workbench disks.
- **Kickstart 3.1 (40.063)** is the ROM part: exec, graphics, intuition, dos and the other resident
  modules. Every AmigaOS version this port runs, 3.1 up to 3.9, runs on this one Kickstart.
- **Workbench 3.1** is the disk part of AmigaOS 3.1, installed from its six floppy disks. It is the system
  the test suite runs on; nothing in the port is built from it.
- **AmigaOS 3.9** is installed on top of a Workbench 3.1 partition by its own installer from the OS 3.9 CD,
  as on an Amiga. It runs on the same Kickstart 3.1.
- **aosmac68k** is this project: the loader, the cartridge and the drivers that let AmigaOS run on the Mac.
  It is not a version of AmigaOS and adds none of its own.
- **aosmac** is the project's image tool, which builds a bootable disk image from your own files.

## How it works

A 68k Mac has none of the Amiga's custom chips. The port supplies them in software and runs AmigaOS
directly on the Mac's hardware (DESIGN.md D1-D6):

- **Boot.** The disk's boot blocks are loaded by the Mac ROM. They read the port's payload, check the
  machine, and take it over: Mac OS is never started. Kickstart is copied into RAM at its Amiga address
  $F80000 and the port's cartridge to $F00000, where exec finds it by itself (DESIGN.md D3, D4;
  boot/docs/loader.md).
- **The chip set.** The Amiga's custom chips and CIAs are emulated at their Amiga addresses under the
  68040's MMU. A read from a chip register is a plain memory access; a write traps into the cartridge, which
  gives it its hardware meaning: copper, blitter, sprites, Paula's audio, disk and serial, the CIA timers
  (DESIGN.md D2, D5; boot/docs/cartridge.md). The default build presents the AGA chip set; an OCS build is
  available (`make ocs`).
- **The display.** Native Amiga screens are drawn from the emulated chip set into the Mac's frame buffer.
  Picasso96 2.0 with the port's Mac.card driver draws RTG screens straight into the Mac's video memory
  (boot/docs/p96.md).
- **Kickstart is not changed on disk.** The ROM image is the stock 40.063. At load time the port disables
  the modules for hardware a Mac lacks and replaces those that drive Mac hardware with its own; nothing in
  Kickstart is rebuilt (DESIGN.md D3).

## What runs on the Mac's own hardware

- SCSI disks and BlueSCSI images, through macscsi.device; CD-ROM drives, with CD32 programs through
  cd.device and freeanim.library; a program's CD_EJECT changes the disc to the next image of a BlueSCSI's CD
  folder, tried in qemu only (boot/docs/devices.md, boot/docs/cd-hfs.md).
- Mac volumes and discs through the port's filesystem handler: HFS read and written, HFS+ and ISO 9660
  read (boot/docs/cd-hfs.md "Filesystem handler").
- The shared folder of a BlueSCSI's SD card as the disk shared: files read and written, none deleted or
  renamed; tried in qemu only (boot/docs/cd-hfs.md "BlueSCSI shared folder").
- Floppy drives DF0: to DF3: on ADF images held in RAM (boot/docs/floppy.md).
- ADB keyboard and mouse, with a joystick layer for games (boot/docs/devices.md).
- Sound through the Mac's sound chip; serial and MIDI on the Mac's two serial ports; printing
  (boot/docs/serial-midi.md).
- Network through the Mac's own Ethernet port or a BlueSCSI's Wi-Fi (boot/docs/network.md).
- Early Startup Control, the boot menu: display, CPU, memory, floppy and sound settings, profiles, and
  settings kept per program (boot/docs/bootmenu.md).
- WHDLoad games, with the CPU's vector table and interrupts handled for programs that take the machine
  over (boot/docs/cartridge.md "WHDLoad").
- Diagnostics: HWProbe, machine reports, crash capture, the Full Check and a hardware test that runs
  without AmigaOS (boot/docs/diagnostics.md).

## Machines

- **Quadra 800:** the current target.
- **Quadra and Centris 610 and 650:** the same ROM as the Quadra 800. The loader starts on them, but they
  are not tested on their own.
- Every other Mac is turned back to its ROM with a message (boot/docs/loader.md "Other Macs").

Requirements: at least 8 MB of RAM, and the boot disk at SCSI ID 0 (on a BlueSCSI card: `HD00_512.hda`).
The floppy drive is to be empty at startup (boot/docs/loader.md "Use").

Other 68k Macs follow, in this order: the Quadra 700, the Quadra 605 and LC 475, 68030 Macs (the SE/30
first), the IIci and IIsi, then 68020 and 68000 Macs (LATER.md section 1).

## Systems

- **Workbench 3.1:** the system the whole test suite runs on, installed from the six Workbench 3.1 disks
  (DESIGN.md D6). The image tool takes it today.
- **AmigaOS 3.9:** installed on a Workbench 3.1 partition of 300 MB or more by the OS 3.9 installer from
  the OS 3.9 CD, then started like any disk. Picasso96 and Mac.card stay in place. In qemu the installer runs
  from the CD to its end and the system starts to its desktop (boot/docs/install.md "OS 3.9").
- **ClassicWB ADVSP and ClassicWB OS 3.9:** both install from the port's install CD and boot to their
  desktops with Picasso96 in qemu (boot/docs/install.md).
- **Planned** (PLAN.md "Systems the user supplies"): every AmigaOS system that runs on Kickstart 3.1,
  supplied by the user as an installed volume image, install disks, or the OS 3.5/3.9 CD with its boot
  disk: Workbench 3.0 and 3.1, AmigaOS 3.5 and 3.9. Workbench 1.x and 2.x are not accepted. Systems that
  need another Kickstart (AmigaOS 3.1.4, 3.2) come after the Quadra 800 build (FURTHER.md section 3).

## Status

In development; no release yet.

- **qemu:** the test suite passed 52 of 52 on 2026-12-17, in qemu 11.1.2 with the project's patches,
  Kickstart 40.063, Workbench 3.1 with Picasso96 2.0 and 64 MB of RAM (aosmac/PREVIEW.md "State";
  boot/docs/tests.md). It covers the boot to Workbench, chip set and Picasso96 screens, the boot menu,
  sound, serial, MIDI, SLIP, floppy images, CD-ROM and HFS volumes, crash reports, the Full Check and the
  hardware test, free RAM and speed.
- **Real Quadra 800:** no measurement from the real machine is recorded yet. Until the first real run, the
  port's behaviour and speed are known from qemu only. Speed figures from qemu count instructions, not bus
  cycles.

## What you need

No Kickstart, Workbench or Mac ROM is in this repository, and none is shipped. You provide:

- a Kickstart 3.1 (40.063) ROM image;
- a Workbench 3.1 volume image, or the six Workbench 3.1 disks;
- optionally, Picasso96 2.0 (its Aminet archive);
- for qemu only, a Quadra 800 ROM image. On the real Mac, its own ROM is used.

Without a Kickstart image the build boots the AROS ROM in `boot/rom/aros/`: the AROS Kickstart
replacement ROM by the AROS Development Team (https://aros.sourceforge.io), unmodified, under the AROS Public
License 1.1. Its licence, its source and the changes the port makes to its RAM copy at run time are in
`boot/rom/aros/NOTICE.md`. On the AROS ROM the port reaches AROS's desktop; the port's compatibility is
measured on Kickstart 3.1 only.

## Making a disk image or an install CD

aosmac68k builds a preinstalled hard drive (an image for a BlueSCSI and for qemu, or a hard drive attached to this computer) or an installer CD (ISO) in a
window, and copies disks block by block:

    python3 aosmac/aosmac68k.py

aosmac/README.md "aosmac68k, the window" describes it. On the command line, `boot/mkcd.py` builds the CD (boot/docs/install.md "Install
CD"), `boot/mkdisk.py` the hard drive (boot/docs/install.md "Installation on the host"), `boot/blockcopy.py` copies disks, and `aosmac build` makes an
image of one volume.

`aosmac build` writes one bootable image from your files: the Mac side (partition map, Mac driver, an HFS
boot volume with the loader and the cartridge) and a copy of your Workbench volume with the port's Amiga
parts installed.

    make -C boot RELEASE=1 parts
    python3 aosmac/aosmac.py build --kickstart <rom> --hdf <workbench.hdf> [--p96 <archive or drawer>]
                                   [--kickstarts <file>...] [--mac-rom <rom>] [--to <image>]

- On the Quadra 800: copy the image to the BlueSCSI's SD card as `HD00_512.hda` and start the Mac.
- In qemu: qemu 11.1.2 with `boot/tests/qemu-m68k-movec-68040.patch`. `--mac-rom` prints the command
  line for the image.

aosmac/README.md has the inputs, the outputs, the qemu build for macOS and Linux, and how the stand-alone
executables for macOS, Linux and Windows are made.

## Building from source

Needs m68k-elf-gcc and binutils, and Python with amitools 0.10 (boot/README.md "Build").

    make -C boot                      # the boot image, AGA chip set: boot/out/HD00_512.hda
    make -C boot p96                  # Mac.card, the Picasso96 driver
    make -C boot test TEST_HDF=<hdf>  # the test suite in qemu

`boot/README.md` is the index of the source: its parts, every build target, the test suite and the
release build. The topic files are in `boot/docs/`.

## Files in this repository

| Path | Holds |
|---|---|
| boot/ | the port: loader, cartridge, drivers, Mac.card, AmigaOS programs, tests (boot/README.md) |
| aosmac/ | the image tool, the window of the image tools, the tool's build (aosmac/README.md) |
| DESIGN.md | the design decisions D1-D6 and why |
| PLAN.md, NEXT.md | the plan for the Quadra 800 build and its work queue |
| FURTHER.md, LATER.md | the steps after it: further features, other Macs, distribution |
| analysis/ | research: Kickstart comparison, machine data, measurements |
| tools/ | host tools: the Workbench 3.1 volume install, ROM comparison, publishing |
