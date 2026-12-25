# aos68kmac

A bare-metal port of AmigaOS to 68k Macintosh computers. The Mac's ROM reads the boot blocks from the SCSI
disk. Mac OS is not started. The Kickstart ROM image runs from RAM on the Mac's processor, and the Amiga's
custom chips are emulated.

The port is bound to no AmigaOS release. The contents of a volume and of a Kickstart file are read from the
file, and the port's additions are fitted to them.

Version 0.1 is the first release. It covers the Quadra 800 and, of the compact Macintosh models, the SE/30 with
its built-in black-and-white display. This document describes version 0.1. "Pending" marks what the present
source does not hold yet.

## Machines

| Machine | Processor | Display | State |
|---|---|---|---|
| Quadra 800 | 68040, 33 MHz | colour; the built-in video and further display cards | target of the present build; run in qemu |
| Quadra 610, 650; Centris 610, 650 | 68040 or 68LC040 | as the Quadra 800 | same ROM as the Quadra 800; accepted by the loader, not tested |
| SE/30 (compact Macintosh) | 68030, 16 MHz | built-in black-and-white display, 512 x 342, 1 bit a pixel | pending |
| other Macs | | | not supported; returned to the Mac's ROM with a message (boot/docs/loader.md "Other Macs") |

Planned after version 0.1: Quadra 700; Quadra 605 and LC 475; the other 68030 Macs, IIci and IIsi first; 68020 and 68000 Macs.

Requirements (boot/docs/loader.md "Use"):

- at least 8 MB of RAM;
- the startup disk at SCSI ID 0 (on a BlueSCSI card: the file `HD00_512.hda`);
- no disk in the floppy drive at startup.

## Operation

- **Startup.** The Mac's ROM loads the boot blocks. The loader reads the payload, checks the machine and takes it
  over. The Kickstart is copied to RAM at $F80000, the cartridge (the port's code) to $F00000 (DESIGN.md D3, D4; boot/docs/loader.md).
  A Mac in 24-bit addressing is set to 32-bit addressing and restarted once.
- **Chip set.** The custom chips and the CIAs stand at their Amiga addresses as pages protected by the processor's MMU.
  An access that needs the hardware's effect raises an access fault, and the cartridge carries it out (DESIGN.md D2, D5;
  boot/docs/cartridge.md).
- **Display.** Native Amiga screens are drawn from the emulated chip set into the Mac's frame buffer. RTG screens are
  drawn by Picasso96 2.0 with the port's driver, Mac.card (boot/docs/p96.md).
- **Kickstart.** The ROM file is not changed. In the RAM copy, modules for hardware that a Mac lacks are disabled,
  modules for hardware that the Mac provides are replaced, and frequent chip register writes are redirected to the
  cartridge (DESIGN.md D3, D4).
- **Modules.** Code that is needed in some starts only is loaded from the boot disk into fast RAM: the Early Startup
  Control, drives, Kickstart files, Akiko, SAGA, save states, game pads and parts of the renderer.

## Functions

Functions apply to every machine of version 0.1 unless a machine is named. The SE/30's are pending as a whole.

### Chip set

Document: boot/docs/cartridge.md.

| Part | Extent |
|---|---|
| Chip set | OCS, ECS, AGA; CD32, which is AGA with Akiko; SAGA, which is AGA with the chunky screens of the Vampire cards; Agnus PAL or NTSC |
| Copper | WAIT, SKIP and MOVE with the blitter-finished bit; register changes at their beam position; lists that change between frames |
| Blitter | copy, fill and line modes with all minterms; the chip's time for BBUSY, BZERO and the BLIT interrupt; interrupts of the program served during a long blit |
| Bitplanes | up to 8 planes; dual playfield, HAM6, HAM8, EHB; lores, hires and super-hires; scroll delays, modulos, FMODE; interlace |
| Beam | display window and data fetch by their registers; programmed beams (VARBEAMEN); beam position, line and vertical blank interrupts |
| Sprites | eight channels, attached pairs, DMA and manual mode, AGA widths and resolutions, sprites on lines without bitplanes, priorities |
| Collisions | CLXCON, CLXCON2 and CLXDAT between sprites and playfields |
| Processor writes | writes to display, colour and sprite registers take effect at the line of the write |
| Paula, audio | four channels by DMA and by hand, volume and period modulation, LED filter, interrupts at the end of a sample |
| Paula, disk | MFM read and write by DMA, DSKSYNC, WORDSYNC, DSKBYTR, index pulse |
| Paula, serial | SERDAT, SERDATR and SERPER on one of the Mac's serial ports |
| CIAs | timers A and B, TOD with alarm, serial register with the keyboard's handshake, port lines, ICR cleared by a read |
| Interrupts | all sources by their levels and at their beam time |
| Akiko | chunky-to-planar conversion, CD controller, NVRAM |

### Processor and memory

Documents: boot/docs/cartridge.md "68000 compatibility", "CPU Options"; boot/docs/memory.md.

| Function | Extent |
|---|---|
| 68000 compatibility | MOVE from SR in user mode, 6-byte exception frames, vectors written at address 0 |
| Vector tables | VBR 0 and tables of a program's own, with the Mac's interrupts kept apart from the program's |
| MMU registers | writes of a program to TC, URP, SRP and the transparent translation registers are kept and read back; the port's tables stay |
| CPU presented | 68000, 68010, 68EC020, 68020, 68030 or 68040 in exec's flags; not above the processor equipped |
| Caches | Copyback, Write-Through, Data Only, Instruction Only, Disabled |
| Chip RAM | 512 KB, 1, 2, 4 or 8 MB |
| Fast RAM | $200000-$9FFFFF, $C00000 memory, and RAM from 16 MB up; limit adjustable |
| 24-bit addressing | for programs that keep flags in the top byte of an address |

### Display

Documents: boot/docs/cartridge.md, boot/docs/p96.md.

| Function | Extent |
|---|---|
| Native screens | every chip set mode on every depth of the Mac's display; centred, doubled or scaled to the Mac's rows |
| Update rate | every frame, every second frame, or by the time a render takes |
| Mac.card | Picasso96 driver for 8, 16 and 32 bits a pixel; board memory in the video RAM, or with 1 to 8 MB of system RAM added |
| Several displays | up to four further displays, each a Picasso96 board of its own; the chip set's picture on the main or on the first further display |
| MacChipset | monitor driver: chip set modes of 512 x 384, 640 x 480, 640 x 870, 800 x 600, 832 x 624, 1024 x 768 and 1152 x 870, also with HAM8 |
| Display Mode | the resolution and depth of the Mac's built-in video, set at startup |
| Built-in black-and-white display (SE/30) | 1 bit a pixel; the most frequent colour and those far from it in brightness as solid black and white, the others by ordered dither; a chip set mode of 512 x 342 |

### Sound

Documents: boot/docs/bootmenu.md "Paula levels", boot/docs/ahi.md.

| Level of Paula's output | Processing |
|---|---|
| Disabled | the channels run and add nothing to the output |
| Minimum | 22254.5 Hz, channels summed, LED filter, cut to 8 bits |
| Standard | samples interpolated, mix at full precision, LED filter, dither |
| Maximum | Standard with the fixed low-pass filter of the A500 |

- audio.device plays through the Mac's sound chip.
- A CD's audio tracks are played by the drive or mixed by the port.
- AHI 4.18 with the driver macsound.audio: one mode, 22255 Hz, 8 bits, stereo, beside Paula and CD audio.

### Drives and file systems

Documents: boot/docs/devices.md, drives.md, cd-hfs.md, floppy.md.

| Function | Extent |
|---|---|
| macscsi.device | hard drives, removable drives, CD-ROM drives, BlueSCSI images; 64-bit commands, HD_SCSICMD; drives with blocks above 512 bytes read and written in 512-byte blocks |
| Disk image files | up to four HDF files as units, with one partition or a Rigid Disk Block; found before DOS runs |
| Folder disks | a drawer of a mounted volume as a volume of its own |
| System folders | several AmigaOS systems on one partition, one of them started |
| HFS | read and written; volumes damaged by an interrupted write are repaired when mounted for writing |
| HFS+, HFSX | read; written with the extra Writing on HFS+ Volumes |
| ISO 9660 | read, with Rock Ridge and Joliet names |
| Read-only Mac volumes | the reason shown once a mount at the first refused change |
| BlueSCSI shared folder | volume `shared:`; files read and written, not deleted or renamed |
| Image files at run time | diskimage.device: ADF, HDF and ISO files |

Floppy drives DF0: to DF3: hold disk images of 880 KB in RAM. trackdisk.device and programs that drive the hardware
themselves read and write them. A changed image is written back to its file.

| Image | Extent |
|---|---|
| ADF, 901,120 bytes | read and written |
| extended ADF (`UAE-1ADF`), tracks of any format and length | pending |

The Mac's built-in floppy drive, with the extra Mac Floppy Drive (SWIM2 controller):

| Disk | Read, write | Format |
|---|---|---|
| 1.44 MB, MFM | yes | yes |
| 720 KB, MFM | yes | quick format of a formatted disk |
| 800 KB, GCR | read; written with an option | no |
| 400 KB GCR, Amiga disks | no | no |

### Input

Document: boot/docs/devices.md.

| Device | Extent |
|---|---|
| ADB keyboard | Command is Right Amiga, Option is Alt, F11 is Left Amiga |
| ADB mouse | Control-click or a second button is the right mouse button |
| ADB game pads | Gravis GamePad, MouseStick II, Blackhawk, Firebird; MacAlly JoyStick; Microsoft SideWinder 3D Pro; Pippin controller |
| Joystick layer | joystick with one or two buttons, or CD32 pad, on keys of the keyboard; assignable |
| Ports | sticks in port 2, port 1 and both places of the four-player adapter; paddles by the mouse |

| Keys | Effect |
|---|---|
| Control, Command and F11 | restart, also in programs that have taken the machine over |
| Command-Control-J | joystick layer on or off |
| Command-Control-O | status overlay on or off |
| Command-Control-S, -L | save state in RAM: save, load |
| Command-Control-Shift-1 to -4 | save state into a file on the boot disk |
| Command-Control-1 to -4 | save state from that file |

### Serial ports, MIDI, printing, network

Documents: boot/docs/serial-midi.md, boot/docs/network.md.

| Function | Extent |
|---|---|
| serial.device | both serial ports; receive interrupt; SER1: for the printer port |
| MIDI | interfaces that supply a clock of 0.5, 1 or 2 MHz; CAMD driver macmidi |
| Serial link over Wi-Fi | two machines, or a machine and a program, joined through the BlueSCSI's Wi-Fi in place of a null-modem cable |
| Kermit | C-Kermit 5A(188) |
| Printing | ImageWriter II on the modem port |
| macether.device | SANA-II driver of the Quadra 800's Ethernet port |
| daynaport.device | SANA-II driver of the BlueSCSI v2's Wi-Fi |
| macppp.device | SANA-II driver for PPP and SLIP over a serial port with dialling |
| AmiTCP/IP 3.0b2 | started at boot over the first connection with a DHCP lease |

### Programs

Document: boot/docs/cartridge.md, cd-hfs.md "CD32 programs".

| Function | Extent |
|---|---|
| WHDLoad | runs with its defaults; no option of the port's own |
| Save states | the installed program under WHDLoad: one state in RAM, four in files on the boot disk, which load after a restart of the Mac too |
| CD32 | a CD32 disc in the drive starts by itself; cd.device, freeanim.library; saved games in the emulated NVRAM and by nonvolatile.library |
| Program records | settings for single programs in ENVARC:Records, by preference; no program needs one |

### Early Startup Control

Opened with the mouse button held during startup. Document: boot/docs/bootmenu.md.

| Page | Contents |
|---|---|
| Boot Options | boot device, boot with or without Startup-Sequence |
| Display Options | chip set and PAL or NTSC for one start |
| Hardware Options | chip set, Agnus, CD audio, Picasso96, Paula, Display Updates, Display Mode, Chip Set Display |
| Memory Options | fast RAM limit, chip RAM, Picasso96 Memory, with the memory map |
| CPU Options | CPU presented, caches, compatibility |
| Floppy Options | number of drives, disk images, write protection |
| Hard Disk Options | disk image files, boot device, system folder |
| Joystick Options | layer, layout, keys, ports |
| Serial Options | debug console, default baud, MIDI Clock, Paula Serial, Wi-Fi Link Peer |
| Kickstart Options | the built-in Kickstart or a file of Devs/Kickstarts; plain, byte-swapped, or encrypted with rom.key |
| Profiles | up to eight named configurations; one chosen by a number key at startup |
| Hardware Diagnostic, Full Check | checks of the Mac |

A setting on Automatic follows the machine. Entries without effect on the machine are ghosted.

### Extras

Installed by the installer CD, by the image tool, or with `InstallExtras`. Document: boot/docs/install.md "Extras".

| Extra | Group | Selection |
|---|---|---|
| Mac Tools | Essentials | always |
| CD-ROM and Mac Volumes | Essentials | always |
| Mac Monitor Sizes | Essentials | always |
| Mac Graphics (Picasso96) | Workbench | recommended |
| Disk Image Files | Workbench | recommended |
| Disk Image Window | Workbench | optional |
| Hardware Check | Workbench | recommended |
| Mac Floppy Drive | Workbench | recommended |
| Writing on HFS+ Volumes | Workbench | optional |
| CD32 Disc Support | Software | optional |
| AHI Sound | Software | recommended |
| Internet (AmiTCP) | Connections | recommended |
| Ethernet | Connections | recommended |
| BlueSCSI Wi-Fi | Connections | recommended where the hardware is found |
| BlueSCSI Shared Folder | Connections | recommended where the hardware is found |
| Internet by Modem | Connections | optional |
| Serial Ports | Connections | optional |
| Kermit File Transfer | Connections | optional |
| Mac MIDI Ports | Connections | optional |
| ImageWriter II | Connections | optional |
| Kickstart Files | Software | recommended; on a CD built with Kickstart files |

### Diagnostics

Document: boot/docs/diagnostics.md.

| Function | Output |
|---|---|
| Mac profile | description of the Mac, written before AmigaOS starts (P held at startup) |
| Crash records | registers and stack of a failed program or system, written to the boot disk; restart of the machine |
| Hardware Diagnostic | checks before DOS |
| HWProbe | hardware, memory, disk, sound, display and speed measurements under AmigaOS |
| Full Check | all checks in one run, each PASS, FAIL or CHECK with its value (F held at startup, or from the Early Startup Control) |
| Hardware test | test of the Mac without AmigaOS (D held at startup) |
| Status overlay | counters of the cartridge over the picture |

Reports are files on the HFS partition of the boot disk, readable under Mac OS and on another computer.

## Disk images and installer CDs

One tool, `aos68kmac/aosmac.py`: a Python program for macOS, Linux and Windows, run from its folder. With its window:
double-click `aos68kmac/aos68kmac.command` (macOS; Linux: `sh aos68kmac/aos68kmac.command`) or `aos68kmac/aos68kmac.bat` (Windows), or

    python3 aos68kmac/aosmac.py window

Requirements: Python 3.7 or later; for the window tkinter with Tk 8.6 or later. The packed tool holds the compiled parts and
amitools (aos68kmac/README.md "The packed tool").

| Command | Output | Document |
|---|---|---|
| `aosmac.py window` | the window for drives, installer CDs, copies and Kickstarts | aos68kmac/README.md "aos68kmac, the window" |
| `aosmac.py build` | startup image with one volume | aos68kmac/README.md "Use" |
| `aosmac.py drive` | hard drive with several partitions, as an image file or on an attached drive | boot/docs/install.md "Installation on the host" |
| `aosmac.py cd` | installer CD | boot/docs/install.md "Install CD" |
| `aosmac.py copy` | block copy of a disk or an image | aos68kmac/README.md "Copy" |
| `aosmac.py qemu` | the qemu command for an image or an installer CD | aos68kmac/README.md |
| `aosmac.py list` | the Kickstarts in a file and the modules of one | aos68kmac/README.md "Kickstart export" |
| `aosmac.py export` | a Kickstart as a file: 256, 512 or 1024 KB, byte-swapped or as a pair for EPROMs | aos68kmac/README.md "Kickstart export" |
| `aosmac.py edit` | a changed Kickstart: modules switched off, replaced, added, moved or removed; bytes changed | aos68kmac/README.md "Kickstart editor" |

Image formats: .hda, .img, .img.gz, .img.zip, .img.xz. A startup image holds the Mac part (partition map, disk driver, HFS volume with
the loader and the cartridge) and a copy of the volume with the port's additions.

The installer CD starts the Mac as a Mac OS CD does and holds one read-only partition a system. Its installer partitions one or
more hard drives of at least 32 MB, puts any system of the CD on any Workbench partition, each with its own extras, or adds extras to
a system that is installed already. Drives that are not marked are not written to.

Use of an image:

- Quadra 800 with a BlueSCSI: the image on the SD card as `HD00_512.hda`.
- qemu: the build made by `boot/qemupatches/build_qemu.sh`; the command line for the image is printed by `aosmac.py qemu`.

Pending: one startup disk and one installer CD for the Quadra 800 and the SE/30.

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

## Limits

- The processor carries out the custom chips' work. The time of a trapped access and of the renderer is taken from the program;
  frames are left out of the display where a render takes longer than a frame.
- Instructions run at the Mac processor's speed. A processor presented below it changes exec's flags, not the timing.
- Floppy data comes faster than from a drive.
- The Mac's floppy drive reads no Amiga disks.
- Programs for the 68080 or for PowerPC processors do not run.

## Status

In development. Version 0.1 is not released.

- **qemu.** Every function above without "Pending" has run in qemu 11.1.2 with the project's patches (boot/docs/bench.md), with the exceptions
  named in its document. Speed and memory figures: boot/docs/test-results.md and the documents of each function.
- **Quadra 800.** No measurement on the machine recorded. Speed figures from qemu count instructions, not bus cycles.
- **Not run on their hardware.** BlueSCSI shared folder and Wi-Fi, ADB game pads, MIDI interfaces, modems, printers, the Ethernet port, the built-in
  floppy drive (run in an emulator of the controller), further display cards.
- **SE/30.** The cartridge starts a Kickstart up to its insert-disk screen in an emulator; disk driver, sound, floppy drive and the
  renderer for the display are to be made.

## Build

Requirements: m68k-elf-gcc and binutils; Python with amitools 0.10 (boot/README.md "Build").

    make -C boot                      # startup image: boot/out/HD00_512.hda
    make -C boot p96                  # Mac.card, the Picasso96 driver
    make -C boot RELEASE=1 cdparts    # the compiled parts of a release, for aosmac.py

## Contents

| Path | Contents |
|---|---|
| boot/ | the port: loader, cartridge, drivers, Mac.card, Amiga programs; index in boot/README.md, topics in boot/docs/ |
| aos68kmac/ | the image tool (aos68kmac/README.md) |
| tools/ | host tools: ROM comparison, preparation of the test volume, packing, publishing |
| DESIGN.md | design decisions D1 to D6 with their reasons |
