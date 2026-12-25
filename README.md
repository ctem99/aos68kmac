# aos68kmac

A bare-metal port of AmigaOS to 68k Macintosh computers. The Kickstart runs from RAM on the Mac's processor. The custom chips and
CIAs are emulated. Mac OS is not started.

The port is bound to no AmigaOS release. The contents of a volume and of a Kickstart file are read from the
file, and the port's additions are fitted to them.

Version 0.1 covers two machines: the Quadra 800 and the Macintosh SE/30. "Pending" marks a function that the present source
does not contain.

## Machines

| Machine | Processor | Display | State |
|---|---|---|---|
| Quadra 800 | 68040, 33 MHz (boot/docs/test-results.md) | built-in colour video, further display cards | target of the present build |
| Quadra 610, 650; Centris 610, 650 | 68040 or 68LC040 | built-in colour video | same ROM as the Quadra 800; accepted by the loader, not tested |
| Macintosh SE/30 (compact Macintosh [GMFH p. 8]) | 68030, 15.7 MHz [GMFH p. 22] | built-in black-and-white display, 512 x 342 pixels, 1 bit per pixel [GMFH p. 399, 409] | pending |
| other Macs | | | not supported; returned to the Mac's ROM with a message (boot/docs/loader.md "Other Macs") |

[GMFH] Apple Computer, *Guide to the Macintosh Family Hardware*, 2nd edition, 1990.

Planned after version 0.1: Quadra 700; Quadra 605 and LC 475; the other 68030 Macs, IIci and IIsi first; 68020 and 68000 Macs.

Requirements (boot/docs/loader.md "Use"):

- at least 8 MB of RAM;
- the startup disk at any SCSI ID from 0 to 6 (pending; the present build is documented for ID 0);
- no disk in the Mac's floppy drive at startup.

## Operation

- **Startup.** The Mac's ROM loads the boot blocks. The loader reads the payload, checks the machine and takes it
  over. The Kickstart is copied to RAM at $F80000, the cartridge to $F00000 (DESIGN.md D3, D4; boot/docs/loader.md).
  A Mac in 24-bit addressing is set to 32-bit addressing and restarted once.
- **Chip set.** The custom chips and the CIAs stand at their Amiga addresses as pages protected by the processor's MMU.
  An access that needs the hardware's effect raises an access fault, and the cartridge carries it out (DESIGN.md D2, D5;
  boot/docs/cartridge.md).
- **Display.** Native Amiga screens are drawn from the emulated chip set into the Mac's frame buffer. RTG screens are
  drawn by Picasso96 2.0 with the port's driver, Mac.card (boot/docs/p96.md).
- **Kickstart.** The ROM file is not changed. In the RAM copy, modules for hardware that a Mac lacks are disabled,
  modules for hardware that the Mac provides are replaced, and frequent chip register writes are redirected to the
  cartridge (DESIGN.md D3, D4).
- **Modules.** Loaded from the startup disk into fast RAM on demand: Early Startup Control, drives, Kickstart files, Akiko, Chunky, save
  states, game pads, renderer extensions.

## Functions

A function applies to both machines of version 0.1 unless one is named. On the SE/30 every function is pending.

### Chip set

Document: boot/docs/cartridge.md.

| Part | Extent |
|---|---|
| Chip set | OCS, ECS, AGA, CD32, Chunky; PAL, NTSC |
| Copper | WAIT, SKIP and MOVE with the blitter-finished bit; register changes at their beam position; lists changed between frames |
| Blitter | copy, fill and line modes with all minterms; BBUSY and the BLIT interrupt after the chip's time; the program's interrupts served during a long blit |
| Bitplanes | up to 8 planes; dual playfield, HAM6, HAM8, EHB; lores, hires and super-hires; scroll delays, modulos, FMODE; interlace |
| Beam | display window and data fetch as the registers set them; programmed beams (VARBEAMEN); beam position, line and vertical blank interrupts |
| Sprites | eight channels, attached pairs, DMA and manual mode, AGA widths and resolutions, display on lines without bitplanes, priority against the playfields |
| Collisions | CLXCON, CLXCON2 and CLXDAT between sprites and playfields |
| Processor writes | writes to display, colour and sprite registers take effect at the line of the write |
| Paula, audio | four channels by DMA or by processor writes, volume and period modulation, LED filter, channel interrupts |
| Paula, disk | MFM read and write by DMA, DSKSYNC, WORDSYNC, DSKBYTR, index pulse |
| Paula, serial | SERDAT, SERDATR and SERPER on one of the Mac's serial ports |
| CIAs | timers A and B, TOD with alarm, serial register with the keyboard's handshake, port lines, ICR cleared by a read |
| Interrupts | every source at its level and beam position |
| Akiko | chunky-to-planar conversion, CD controller, NVRAM |

### Processor and memory

Documents: boot/docs/cartridge.md "68000 compatibility", "CPU Options"; boot/docs/memory.md.

| Function | Extent |
|---|---|
| 68000 compatibility | MOVE from SR in user mode, 6-byte exception frames, vectors written at address 0 |
| Vector tables | VBR 0 and a program's own table; the Mac's interrupts separate from the program's |
| MMU registers | a program's writes to TC, URP, SRP and the transparent translation registers kept and read back, without effect on the port's tables |
| CPU presented | 68000, 68010, 68EC020, 68020, 68030 or 68040 in exec's AttnFlags, up to the processor equipped |
| Caches | Copyback, Write-Through, Data Only, Instruction Only, Disabled |
| Chip RAM | 512 KB, 1 MB, 2 MB, 4 MB or 8 MB |
| Fast RAM | $200000-$9FFFFF, $C00000 memory, and RAM from 16 MB up; limit adjustable |
| 24-bit addressing | user mode |

### Display

Documents: boot/docs/cartridge.md, boot/docs/p96.md.

| Function | Extent |
|---|---|
| Native screens | 8, 16 or 32 bits per pixel on the Mac's display; a picture centred, doubled or scaled to the Mac's rows |
| Update rate | every frame, every second frame, or set by the render time |
| Mac.card | Picasso96 driver for 8, 16 and 32 bits per pixel; board memory in the video RAM, or with 1 MB, 2 MB, 4 MB or 8 MB of system RAM added |
| Several displays | up to four further displays, each a separate Picasso96 board; the chip set's picture on the main display or on the first further one |
| MacChipset | monitor driver: chip set modes of 512 x 384, 640 x 480, 640 x 870, 800 x 600, 832 x 624, 1024 x 768 and 1152 x 870 pixels, each also with HAM8 |
| Display Mode | resolution and depth of the Mac's built-in video, set at startup |
| Built-in black-and-white display (SE/30) | 1 bit per pixel; the most frequent colour and those of distant brightness in solid black or white, the others in ordered dither; a chip set mode of 512 x 342 pixels |

### Sound

Documents: boot/docs/bootmenu.md "Paula levels", boot/docs/ahi.md.

| Level of Paula's output | Processing |
|---|---|
| Disabled | channels active, no output |
| Minimum | 22254.5 Hz, LED filter, 8 bits |
| Standard | Minimum with linear interpolation, full-precision mix, dither |
| Maximum | Standard with the fixed low-pass filter, 4.9 kHz |

- audio.device: output through the Mac's sound chip.
- CD audio: from the drive or through the Mac's sound chip.
- AHI 4.18, driver macsound.audio: one mode, 22255 Hz, 8 bits, stereo, mixed with Paula and CD audio.

### Drives and file systems

Documents: boot/docs/devices.md, boot/docs/drives.md, boot/docs/cd-hfs.md, boot/docs/floppy.md.

| Function | Extent |
|---|---|
| macscsi.device | hard drives, removable drives, CD-ROM drives, BlueSCSI images; 64-bit commands, HD_SCSICMD; 512-byte requests on drives with larger blocks |
| Disk image files | up to four HDF files as units, with one partition or a Rigid Disk Block; mounted before DOS starts |
| Folder disks | a drawer of a mounted volume as a separate volume |
| System folders | several AmigaOS installations in drawers of one partition, one of them started |
| HFS | read and written; a volume left by an interrupted write is repaired at the mount for writing |
| HFS+, HFSX | read; written with the extra Writing on HFS+ Volumes |
| ISO 9660 | read, with Rock Ridge and Joliet names |
| Read-only Mac volumes | a requester with the reason, at the first refused change of each mount |
| BlueSCSI shared folder | volume `shared:`; files read and written, not deleted or renamed |
| Disk images under AmigaOS | diskimage.device: ADF, HDF and ISO files |

DF0: to DF3: are disk images of 880 KB in RAM, served by trackdisk.device and by the emulated floppy controller. A changed image is
written back to its file.

| Image | Extent |
|---|---|
| ADF, 901,120 bytes | read and written |
| extended ADF (`UAE-1ADF`), tracks of any format and length | pending |

The Mac's built-in floppy drive, with the extra Mac Floppy Drive (SWIM2 controller):

| Disk | Read | Write | Format |
|---|---|---|---|
| 1.44 MB, MFM | yes | yes | yes |
| 720 KB, MFM | yes | yes | QUICK, on a formatted disk |
| 800 KB, GCR | yes | with the option WRITE | no |
| 400 KB, GCR | no | no | no |
| Amiga disks | no | no | no |

### Input

Document: boot/docs/devices.md.

| Device | Extent |
|---|---|
| ADB keyboard | Right Amiga on Command, Alt on Option, Left Amiga on F11 |
| ADB mouse | right mouse button by Control-click or a second button |
| ADB game pads | Gravis GamePad, MouseStick II, Blackhawk, Firebird; MacAlly JoyStick; Microsoft SideWinder 3D Pro; Pippin controller |
| Joystick layer | joystick with one or two buttons, or CD32 pad, on assignable keys |
| Ports | joysticks in port 2, in port 1 and as sticks 3 and 4 of the four-player adapter; paddles from the mouse |

| Keys | Effect |
|---|---|
| Control-Command-F11 | restart, also while a program has taken over the machine |
| Command-Control-J | joystick layer on or off |
| Command-Control-O | status overlay on or off |
| Command-Control-S | save state written to RAM |
| Command-Control-L | save state loaded from RAM |
| Command-Control-Shift-1 to -4 | save state written to file 1 to 4 on the startup disk |
| Command-Control-1 to -4 | save state loaded from file 1 to 4 |

### Serial ports, MIDI, printing, network

Documents: boot/docs/serial-midi.md, boot/docs/network.md.

| Function | Extent |
|---|---|
| serial.device | both serial ports; receive interrupt; SER1: for the printer port |
| MIDI | interfaces that supply a clock of 0.5 MHz, 1 MHz or 2 MHz; CAMD driver macmidi |
| Serial link over Wi-Fi | UDP connection between two machines or a machine and a host program |
| Kermit | C-Kermit 5A(188) |
| Printing | ImageWriter II on the modem port |
| macether.device | SANA-II driver of the Quadra 800's Ethernet port |
| daynaport.device | SANA-II driver of the BlueSCSI v2's Wi-Fi |
| macppp.device | SANA-II driver for PPP and SLIP over a serial port with dialling |
| AmiTCP/IP 3.0b2 | started at boot over the first connection with a DHCP lease |

### Programs

Documents: boot/docs/cartridge.md, boot/docs/cd-hfs.md "CD32 programs".

| Function | Extent |
|---|---|
| WHDLoad | default settings; no option specific to the port |
| Save states | under WHDLoad: one state in RAM, four in files on the startup disk |
| CD32 | start of a CD32 disc in the drive; cd.device, freeanim.library; saved games in the emulated NVRAM and through nonvolatile.library |
| Program records | ENVARC:Records; optional |

### Early Startup Control

Opened with the mouse button held during startup. Document: boot/docs/bootmenu.md.

| Page | Contents |
|---|---|
| Boot Options | boot device, active devices, CPU caches |
| Display Options | display type (PAL, NTSC), chip type |
| Hardware Options | chip set, Agnus, CD audio, Picasso96, Paula, Display Updates, Display Mode, Chip Set Display |
| Memory Options | fast RAM limit, chip RAM, Picasso96 Memory, with the memory map |
| CPU Options | CPU presented, caches, compatibility |
| Floppy Options | number of drives, disk images, write protection |
| Hard Disk Options | disk image files, boot device, system folder |
| Joystick Options | layer, layout, keys, ports |
| Serial Options | debug console, default baud, MIDI Clock, Paula Serial, Wi-Fi Link Peer |
| Kickstart Options | the built-in Kickstart or a file of Devs/Kickstarts; plain, byte-swapped, or encrypted with rom.key |
| Profiles | up to eight named configurations; one chosen by a number key at startup |
| Hardware Diagnostic, Full Check | "Diagnostics" below |

Main page: Boot, Boot With No Startup-Sequence. Automatic: value set from the capability table. Entries not available on the machine are ghosted.

### Extras

Installed from the installer CD, by the image tool or with `InstallExtras`. Document: boot/docs/install.md "Extras".

| Extra | Group | Selection |
|---|---|---|
| Mac Tools | Essentials | essential |
| CD-ROM and Mac Volumes | Essentials | essential |
| Mac Monitor Sizes | Essentials | essential |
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
| Kickstart Files | Software | recommended; only on a CD built with `--kickstarts` |

### Diagnostics

Document: boot/docs/diagnostics.md.

| Function | Output |
|---|---|
| Mac profile | description of the Mac, written before the start of AmigaOS; P held at startup |
| Crash records | registers and stack at the exception, written to the startup disk |
| Hardware Diagnostic | checks before the start of DOS |
| HWProbe | hardware, memory, disk, sound, display and speed measurements under AmigaOS |
| Full Check | every check in one run, each with PASS, FAIL or CHECK and its value; F held at startup, or from the Early Startup Control |
| Hardware test | test of the Mac without AmigaOS; D held at startup |
| Status overlay | counters of the cartridge over the picture |

Location of the reports: HFS partition of the startup disk.

## Disk images and installer CDs

`aos68kmac/aosmac.py` is a Python program for macOS, Linux and Windows. Its window is opened by one of:

| Host | Start |
|---|---|
| macOS | double click on `aos68kmac/aos68kmac.command` |
| Windows | double click on `aos68kmac/aos68kmac.bat` |
| Linux | `sh aos68kmac/aos68kmac.command` |
| any | `python3 aos68kmac/aosmac.py window` |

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
| `aosmac.py edit` | a changed Kickstart: with modules switched off, replaced, added, moved or removed, or with bytes changed | aos68kmac/README.md "Kickstart editor" |

Image formats: .hda, .img, .img.gz, .img.zip, .img.xz. A startup image holds the Mac part (partition map, disk driver, HFS volume with
the loader and the cartridge) and a copy of the volume with the port's additions.

The Mac boots from the installer CD. The CD holds one read-only partition for each AmigaDOS volume given. The installer partitions hard drives of at
least 32 MB, copies a volume of the CD to each Workbench partition with the extras chosen for it, or installs extras on an existing Workbench
partition. A drive that is not marked is not written to.

Use of an image:

- Quadra 800 with a BlueSCSI: the image on the SD card under the name `HDx0_512.hda`, x being the SCSI ID (bluescsi.com/docs/Usage).
- qemu: the build made by `boot/qemupatches/build_qemu.sh`, with the command line that `aosmac.py qemu` prints.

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

- Processor time is shared between the program, the trapped accesses and the renderer. Frames are omitted from the display when a render exceeds the frame time.
- Instruction timing: that of the Mac's processor, independent of the CPU presented.
- Disk DMA: about 60 times the speed of a drive (boot/docs/floppy.md).
- Not supported: 68080 instructions, PowerPC programs.

## Status

In development. Version 0.1 is not released.

- **qemu.** The port is run in qemu 11.1.2 with the project's patches (boot/docs/bench.md). What was run of a function, and with what result, is stated in
  its document. Speed and memory figures: boot/docs/test-results.md. qemu counts instructions, not bus cycles.
- **Quadra 800.** No run on the machine is recorded.
- **Peripherals.** No run is recorded with a BlueSCSI, an ADB game pad, a MIDI interface, a modem, a printer, an Ethernet network on the built-in port, a disk in the
  built-in floppy drive or a further display card.
- **SE/30.** In an emulator the cartridge starts a Kickstart up to its insert-disk screen. Disk driver, sound, floppy drive and the renderer for the
  black-and-white display are to be written.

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
