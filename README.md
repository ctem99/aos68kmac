# aos68kmac

A bare-metal port of AmigaOS to 68k Macintosh computers. The Mac's ROM reads the boot blocks from the SCSI
disk. Mac OS is not started. The Kickstart ROM image runs from RAM on
the Mac's 68040, and the Amiga's custom chips are emulated.

The port is bound to no AmigaOS release. The contents of a volume and of a Kickstart file are read from the
file, and the port's additions are fitted to them.

Target of the present build: the Quadra 800.

## Operation

- **Startup.** The Mac's ROM loads the boot blocks. The loader reads the payload, checks the machine and takes it
  over. The Kickstart is copied to RAM at $F80000, the cartridge (the port's code) to $F00000 (DESIGN.md D3, D4; boot/docs/loader.md).
- **Chip set.** The custom chips and the CIAs stand at their Amiga addresses as pages protected by the 68040's MMU.
  An access that needs the hardware's effect raises an access fault, and the cartridge carries it out: copper,
  blitter, sprites, Paula's audio, disk and serial, the CIA timers (DESIGN.md D2, D5; boot/docs/cartridge.md). The
  chip set is chosen in the Early Startup Control: OCS, ECS, AGA, CD32, which is AGA with Akiko, or SAGA, which is AGA with
  the chunky screens of the Vampire cards (boot/docs/cartridge.md "Chip set SAGA").
- **Display.** Native Amiga screens are drawn from the emulated chip set into the Mac's frame buffer. RTG screens are
  drawn by Picasso96 2.0 with the port's driver, Mac.card (boot/docs/p96.md).
- **Kickstart.** The ROM file is not changed. In the RAM copy, modules for hardware that a Mac lacks are disabled,
  modules for hardware that the Mac provides are replaced, and frequent chip register writes are redirected to the
  cartridge (DESIGN.md D3, D4).

## Functions

| Function | Extent | Document |
|---|---|---|
| Hard drives | SCSI drives and BlueSCSI images, through macscsi.device | boot/docs/devices.md |
| CD-ROM | data discs; CD32 programs through cd.device and freeanim.library, or through Akiko's CD controller; a CD32 disc in the drive starts by itself; change of the disc image on a BlueSCSI (qemu only) | boot/docs/cd-hfs.md |
| Mac volumes | HFS read and written; HFS+ read, and written with an extra that is not chosen at the start; ISO 9660 read | boot/docs/cd-hfs.md |
| BlueSCSI shared folder | files read and written, not deleted or renamed (qemu only) | boot/docs/cd-hfs.md |
| Floppy drives | DF0: to DF3: on ADF images in RAM | boot/docs/floppy.md |
| The Mac's floppy drive | PC and Mac disks of 1.44 MB, 720 KB and 800 KB in the built-in drive with a SWIM2 controller (tested in an emulator only) | boot/docs/floppy.md |
| Floppy and CD images | attached to the hard drive's image as they are, for a system's own installer on empty partitions or beside an installed system | boot/docs/floppy.md |
| Drives and folders | disk image files and Mac folders as Amiga volumes | boot/docs/drives.md |
| Input | ADB keyboard and mouse; ADB game pads (not yet tried on a real one); a joystick layer for games | boot/docs/devices.md |
| Sound, serial, MIDI | the Mac's sound chip; both serial ports; printing | boot/docs/serial-midi.md |
| Network | the Mac's Ethernet port; the Wi-Fi of a BlueSCSI | boot/docs/network.md |
| Early Startup Control | display, CPU, memory, floppy and sound settings; profiles; settings for single programs; the Kickstart started from | boot/docs/bootmenu.md |
| WHDLoad | programs that take over the machine; save states | boot/docs/cartridge.md |
| Diagnostics | HWProbe, machine reports, crash records, Full Check, a hardware test without AmigaOS | boot/docs/diagnostics.md |

"qemu only": tested in qemu, not on a BlueSCSI.

## Machines

| Machine | State |
|---|---|
| Quadra 800 | target of the present build |
| Quadra 610, 650; Centris 610, 650 | same ROM as the Quadra 800; accepted by the loader, not tested |
| other Macs | not supported; returned to the Mac's ROM with a message (boot/docs/loader.md "Other Macs") |

Planned, in this order: Quadra 700; Quadra 605 and LC 475; 68030 Macs, the SE/30 first; IIci and IIsi; 68020 and
68000 Macs.

Requirements (boot/docs/loader.md "Use"):

- at least 8 MB of RAM;
- the startup disk at SCSI ID 0 (on a BlueSCSI card: the file `HD00_512.hda`);
- no disk in the floppy drive at startup.

## Status

In development. No release.

- **qemu.** The test suite of that time: 82 of 83 tests passed on 2026-12-22, in qemu 11.1.2 with the project's patches
  (boot/docs/bench.md). The one that fails, ramfree, finds about 10 KB less free fast RAM than its reference. Test machine, earlier totals, speed and memory figures: boot/docs/test-results.md.
- **Quadra 800.** No measurement on the machine recorded. Behaviour and speed are known from qemu only. Speed
  figures from qemu count instructions, not bus cycles.

## Files not included

The repository holds no Kickstart, Workbench or Mac ROM. An image is built from files supplied by the user:

| File | Use |
|---|---|
| Kickstart ROM image | optional; without it the AROS ROM is used |
| AmigaDOS volume image (FFS or OFS) | optional for a hard drive, at least one for an installer CD |
| Picasso96 2.0, the Aminet archive | optional; RTG screens |
| Quadra 800 ROM image | needed for qemu only |

- **Volumes.** No volume is refused for its release. Name, size and version numbers are shown as read. A condition that keeps
  a volume from starting is reported, and the image is built (aos68kmac/README.md "What is read from a volume").
- **Kickstarts.** A Kickstart file is accepted or refused by its contents, a refusal with its reason
  (boot/docs/bootmenu.md "Kickstart files").
- **AROS ROM.** `boot/rom/aros/` holds the Kickstart replacement ROM of the AROS Development Team
  (https://aros.sourceforge.io), unmodified, under the AROS Public License 1.1. Licence, source and the changes made to its
  RAM copy: `boot/rom/aros/NOTICE.md`.

## Disk images and installer CDs

One tool, `aos68kmac/aosmac.py`. With its window: double-click `aos68kmac/aos68kmac.command` (macOS; Linux: `sh aos68kmac/aos68kmac.command`)
or `aos68kmac/aos68kmac.bat` (Windows), or

    python3 aos68kmac/aosmac.py window

The window builds a preinstalled hard drive (an image for a BlueSCSI or qemu, or an attached drive) or an installer
CD (ISO), and copies images to and from attached drives (aos68kmac/README.md "aos68kmac, the window").

On the command line:

    make -C boot RELEASE=1 parts
    python3 aos68kmac/aosmac.py build [--kickstart <rom>] [--hdf <volume.hdf>] [--p96 <archive or drawer>]
                                   [--kickstarts <file>...] [--mac-rom <rom>] [--to <image>] [--replace]

`aosmac.py build` writes a startup image with one volume: the Mac part (partition map, disk driver, HFS volume with the
loader and the cartridge) and a copy of the volume with the port's additions.

| Command | Output | Document |
|---|---|---|
| `aosmac.py drive` | hard drive with several partitions | boot/docs/install.md "Installation on the host" |
| `aosmac.py cd` | installer CD | boot/docs/install.md "Install CD" |
| `aosmac.py copy` | block copy of a disk or an image | aos68kmac/README.md "Copy" |

Use of the image:

- Quadra 800 with a BlueSCSI: the image on the SD card as `HD00_512.hda`.
- qemu: the build made by `boot/qemupatches/build_qemu.sh`; the command line for the image is printed with `--mac-rom`.

The tool packed with all that it needs, for every system in one archive: aos68kmac/README.md "The packed tool".

## Build

Requirements: m68k-elf-gcc and binutils; Python with amitools 0.10 (boot/README.md "Build").

    make -C boot                      # startup image: boot/out/HD00_512.hda
    make -C boot p96                  # Mac.card, the Picasso96 driver

## Contents

| Path | Contents |
|---|---|
| boot/ | the port: loader, cartridge, drivers, Mac.card, Amiga programs, tests; index in boot/README.md, topics in boot/docs/ |
| aos68kmac/ | the image tools and their build (aos68kmac/README.md) |
| tools/ | host tools: ROM comparison, preparation of the test volume, publishing |
| DESIGN.md | design decisions D1 to D6 with their reasons |
