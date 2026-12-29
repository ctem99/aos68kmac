# aos68kmac

AmigaOS port for 68k Macintosh computers. Bare metal, SCSI boot, Kickstart in RAM, custom chips and CIAs by MMU trapping.

| | |
|---|---|
| Version | 0.1, prerelease |
| Machines | Quadra 800, Macintosh SE/30 |
| Kickstart, volumes | any release; identified by content |
| Pending for version 0.1 | Macintosh SE/30; one startup disk and one installer CD for both machines |

## Machines

| Machine | Processor | Display | State |
|---|---|---|---|
| Quadra 800 | 68040, 33 MHz (boot/docs/test-results.md) | built-in colour video, further display cards | target of the present build |
| Quadra 610, 650; Centris 610, 650 | 68040 or 68LC040 | built-in colour video | same ROM as the Quadra 800; accepted by the loader, not tested |
| Macintosh SE/30 | 68030, 15.7 MHz [GMFH p. 22] | built-in black-and-white display, 512 x 342 pixels, 1 bit per pixel [GMFH p. 399, 409] | pending |
| other Macs | | | not supported; returned to the Mac's ROM with a message (boot/docs/loader.md "Other Macs") |

[GMFH] Apple Computer, *Guide to the Macintosh Family Hardware*, 2nd edition, 1990.

Requirements (boot/docs/loader.md "Use"):

- at least 8 MB of RAM;
- the startup disk at any SCSI ID from 0 to 6 (boot/docs/loader.md "SCSI ID of the startup disk");
- no disk in the Mac's floppy drive at startup.

## Operation

| Stage | Function | Document |
|---|---|---|
| Boot blocks | loaded by the Mac ROM; read the payload | boot/docs/loader.md |
| Loader | machine check, 32-bit addressing, memory layout, takeover | boot/docs/loader.md |
| Kickstart | RAM copy at $F80000; modules without hardware disabled, modules for Mac hardware replaced, frequent chip register writes redirected | DESIGN.md D3, D4 |
| Cartridge | $F00000; access fault handling of the custom chip and CIA pages, interrupts, devices | DESIGN.md D2, D5; boot/docs/cartridge.md |
| Renderer | native screens to the frame buffer | boot/docs/cartridge.md |
| Mac.card | RTG screens, Picasso96 2.0 | boot/docs/p96.md |
| Modules | loaded from the startup disk into fast RAM on demand: Early Startup Control, drives, Kickstart files, Akiko, Chunky, save states, game pads, renderer extensions | boot/docs/bootmenu.md, boot/docs/cartridge.md |

## Functions

Scope: both machines, unless one is named. SE/30: pending.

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
| AmigaDOS partitions | up to 4 GB each, at any place on a hard drive of up to 2 TB |
| Disk cache | blocks read kept in fast RAM, blocks that follow a read in order read ahead; writes to the drive at once; memory given back when a program needs it |
| Disk image files | up to four HDF files as units, with one partition or a Rigid Disk Block; mounted before DOS starts |
| Folder disks | a drawer of a mounted volume as a separate volume |
| System folders | several AmigaOS installations in drawers of one partition, one of them started |
| HFS | read and written; a volume left by an interrupted write is repaired at the mount for writing |
| HFS+, HFSX | read; written with the extra Writing on HFS+ Volumes |
| ISO 9660 | read, with Rock Ridge and Joliet names |
| Read-only Mac volumes | a requester with the reason, at the first refused change of each mount |
| BlueSCSI shared folder | volume `shared:`; files read and written, not deleted or renamed |
| Disk images under AmigaOS | diskimage.device: ADF, HDF and ISO files |

DF0: to DF3: hold disk images in RAM. Access: trackdisk.device, emulated floppy controller. Changed images: written back to their files.

| Image | Extent |
|---|---|
| ADF, 901,120 bytes | read and written |
| extended ADF (`UAE-1ADF`), tracks of any format and length | read and written |

The Mac's built-in floppy drive, with the extra Macintosh Floppy Drive (SWIM2 controller):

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
| Control-Tab | from the screen of the Mac programs to the Workbench and back |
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
| Printing | printer.device with the printer drivers of the Workbench, for printers with a serial port; ImageWriter II set up by an extra |
| macether.device | SANA-II driver of the Quadra 800's Ethernet port |
| daynaport.device | SANA-II driver of the BlueSCSI v2's Wi-Fi |
| macppp.device | SANA-II driver for PPP and SLIP over a serial port with dialling |
| AmiTCP/IP 3.0b2 | started at boot over the first connection with a DHCP lease |

### Programs

Documents: boot/docs/cartridge.md, boot/docs/cd-hfs.md "CD32 programs", boot/docs/macintosh-software.md.

| Function | Extent |
|---|---|
| WHDLoad | default settings; no option specific to the port |
| Save states | under WHDLoad: one state in RAM, four in files on the startup disk |
| CD32 | start of a CD32 disc in the drive; cd.device, freeanim.library; saved games in the emulated NVRAM and through nonvolatile.library |
| Program records | ENVARC:Records; optional |
| Programs for the 68k Mac OS | "Macintosh Software Support" below |

### Macintosh Software Support

Extra for programs of the 68k Mac OS on AmigaOS. Document: boot/docs/macintosh-software.md.

| Subject | Extent |
|---|---|
| Execution | the program's code on the Mac's processor; calls answered by the Mac's ROM and a Mac OS supplied by the user, in a task of AmigaOS |
| Mac OS | 7.6.1, on a Mac partition, a CD or in an image file; not written |
| Processor, ROM | 68040 with MMU; ROM of the Quadra 610, 650 and 800 |
| Memory | more than 7 MB free, 4 MB of it in one piece |
| Start of a program | its icon or that of its document on a Mac volume; its name in the Shell; several programs at a time |
| Display | a screen of its own in the size of the Workbench; 256 colours with Picasso96, 16 on the chip set |
| Documents | saved on the volume Documents (SYS:Macintosh/Documents); changes to other Mac volumes kept in files under SYS:Macintosh |
| Crash of a program | the program ended, a requester with its name and the error; the other Mac programs run on |
| Not contained | sound, serial ports, network, clipboard shared with AmigaOS, extensions of the Mac OS |

### Early Startup Control

Access: mouse button held during startup. Document: boot/docs/bootmenu.md.

| Page | Contents |
|---|---|
| Boot Options | boot device, active devices, CPU caches |
| Display Options | display type (PAL, NTSC), chip type |
| Hardware Options | chip set, Agnus, CD audio, Picasso96, Paula, Display Updates, Display Mode, Chip Set Display |
| Memory Options | fast RAM limit, chip RAM, Picasso96 Memory, Disk Cache, with the memory map |
| CPU Options | CPU presented, caches, compatibility |
| Floppy Options | number of drives, disk images, write protection |
| Hard Disk Options | disk image files, boot device, system folder |
| Joystick Options | layer, layout, keys, ports |
| Serial Options | debug console, default baud, MIDI Clock, Paula Serial, Wi-Fi Link Peer |
| Kickstart Options | the built-in Kickstart or a file of Devs/Kickstarts; plain, byte-swapped, or encrypted with rom.key |
| Profiles | up to eight named configurations; one chosen by a number key at startup |
| Hardware Diagnostic, Fault Report, Full Check | "Diagnostics", "Fault reports" below |

Main page: Boot, Boot With No Startup-Sequence. Automatic: value set from the capability table. Entries not available on the machine: ghosted.

### Extras

Installation: installer CD, image tool, `InstallExtras`. Document: boot/docs/install.md "Extras".

| Extra | Group | Selection |
|---|---|---|
| Macintosh Tools | Essentials | essential |
| CD and Macintosh Volumes | Essentials | essential |
| Macintosh Monitor Sizes | Essentials | essential |
| Macintosh Graphics | Workbench | recommended |
| Disk Image Files | Workbench | recommended |
| Disk Image Window | Workbench | optional |
| Hardware Check | Workbench | recommended |
| Macintosh Floppy Drive | Workbench | recommended |
| Writing on HFS+ Volumes | Workbench | optional |
| Macintosh Software Support | Software | recommended |
| CD32 Disc Support | Software | optional |
| AHI Sound | Software | recommended |
| Internet (AmiTCP) | Connections | recommended |
| Ethernet | Connections | recommended |
| BlueSCSI Wi-Fi | Connections | recommended where the hardware is found |
| BlueSCSI Shared Folder | Connections | recommended where the hardware is found |
| Internet by Modem | Connections | optional |
| Serial Ports | Connections | optional |
| Kermit File Transfer | Connections | optional |
| Macintosh MIDI Ports | Connections | optional |
| ImageWriter II | Connections | optional |
| Kickstart Files | Software | recommended; only on a CD built with `--kickstarts` |

### Diagnostics

Document: boot/docs/diagnostics.md.

| Function | Output |
|---|---|
| Macintosh profile | description of the Mac, written before the start of AmigaOS; P held at startup |
| Crash records | registers and stack at the exception, written to the startup disk |
| Hardware Diagnostic | checks before the start of DOS |
| HWProbe | hardware, memory, disk, sound, display and speed measurements under AmigaOS |
| Full Check | every check in one run, each with PASS, FAIL or CHECK and its value; F held at startup, or from the Early Startup Control |
| Hardware test | test of the Mac without AmigaOS; D held at startup |
| Status overlay | counters of the cartridge over the picture |

Location of the reports: HFS partition of the startup disk.

### Fault reports

One text file, made from the reports on the startup disk, for publication with the description of a fault:
https://github.com/ctem99/aos68kmac/issues.

| State of the Macintosh | Way to the file |
|---|---|
| The Workbench starts | `HWProbe FAULT` in a Shell (extra Hardware Check). Files: S:Probe/Fault report.txt, and Fault report.txt on the volume AmigaOS |
| The Early Startup Control opens | Hardware Diagnostic..., then Fault Report..., then Save. File: Fault report.txt on the volume AmigaOS, readable from Mac OS and by the next way |
| Neither | the startup disk or its image file on another computer: `python3 wrapper/wrapper.py report DISK_OR_IMAGE --to FILE` (wrapper/README.md "Fault report") |

| Subject | Data |
|---|---|
| Contents | sum of the build, Kickstart version and checksum, boot settings, Macintosh profile, Hardware Diagnostic, Full Check, hardware test, crash records, versions and counters under AmigaOS |
| Not contained | names of volumes, files, programs, networks and users; serial numbers; Ethernet, Wi-Fi and IP addresses; parameter RAM; keys pressed; contents of memory |
| Rule | a line comes into the file only when it is in the list boot/reportfile.txt |
| Display | the whole file, before it is written |
| Transmission | by the user only; the port and the tool send nothing |
| Before the file is made | Full Check, for the measurements; the fault once more, for its crash record |
| With the file | the program and its version, the steps to the fault, what is seen and what is expected |

## Disk images and installer CDs

`wrapper/wrapper.py`: Python program for macOS, Linux and Windows. Window:

| Host | Start |
|---|---|
| macOS | double click on `wrapper/aos68kmac.command` |
| Windows | double click on `wrapper/aos68kmac.bat` |
| Linux | `sh wrapper/aos68kmac.command` |
| any | `python3 wrapper/wrapper.py window` |

Requirements: Python 3.7 or later; window: tkinter with Tk 8.6 or later. Packed tool, with the compiled parts and amitools: wrapper/README.md
"The packed tool".

| Command | Output | Document |
|---|---|---|
| `wrapper.py window` | the window for drives, installer CDs, copies and Kickstarts | wrapper/README.md "aos68kmac, the window" |
| `wrapper.py report` | the fault report of a startup disk | wrapper/README.md "Fault report" |
| `wrapper.py build` | startup image with one volume | wrapper/README.md "Use" |
| `wrapper.py drive` | hard drive with several partitions, as an image file or on an attached drive | boot/docs/install.md "Installation on the host" |
| `wrapper.py cd` | installer CD | boot/docs/install.md "Install CD" |
| `wrapper.py aros` | AROS, ROM and system: download of the latest release, or its package; list of what is kept of it | boot/docs/aros.md |
| `wrapper.py copy` | block copy of a disk or an image | wrapper/README.md "Copy" |
| `wrapper.py qemu` | the qemu command for an image or an installer CD | wrapper/README.md |
| `wrapper.py list` | the Kickstarts in a file and the modules of one | wrapper/README.md "Kickstart export" |
| `wrapper.py export` | a Kickstart as a file: 256, 512 or 1024 KB, byte-swapped or as a pair for EPROMs | wrapper/README.md "Kickstart export" |
| `wrapper.py edit` | a changed Kickstart: with modules switched off, replaced, added, moved or removed, or with bytes changed | wrapper/README.md "Kickstart editor" |

| Subject | Extent |
|---|---|
| Image formats | .hda, .img, .img.gz, .img.zip, .img.xz |
| Startup image | Macintosh part: partition map, disk driver, HFS volume with loader and cartridge; copy of the volume with the port's extras |
| Installer CD | bootable; one read-only partition per AmigaDOS volume |
| Installer | partitioning of hard drives of at least 32 MB; volumes of the CD to Workbench partitions, extras per partition; extras on an existing Workbench partition; drives not marked: no write access |
| BlueSCSI | image name `HDx0_512.hda`, x: SCSI ID (bluescsi.com/docs/Usage) |
| qemu | build by `boot/qemupatches/build_qemu.sh`, command line by `wrapper.py qemu` |

## Files not included

| File | Use |
|---|---|
| Kickstart ROM image | needed, unless the drive starts AROS |
| AROS, ROM and system | optional; download of the latest release from the AROS project by the image tool |
| AmigaDOS volume image (FFS or OFS) | optional for a hard drive, at least one for an installer CD |
| Picasso96 2.0, the Aminet archive | optional; RTG screens |
| Quadra 800 ROM image | needed for qemu only |
| Mac OS 7.6.1 | optional; Macintosh Software Support |

- **Volumes.** Accepted regardless of release; name, size and version numbers as read; conditions that prevent a start reported
  (wrapper/README.md "What is read from a volume").
- **Kickstarts.** Accepted or refused by content, with the reason (boot/docs/bootmenu.md "Kickstart files").
- **AROS.** ROM and system of the AROS Development Team (https://aros.sourceforge.io), AROS Public License 1.1: loaded by the user with `wrapper.py aros --download`
  or from the window. Origin, checks, changes to the RAM copy of the ROM: boot/docs/aros.md.

## Limits

- Processor time: shared by program, trapped accesses and renderer. Display: frames omitted when a render exceeds the frame time.
- Instruction timing: that of the Mac's processor, independent of the CPU presented.
- Disk DMA: about 60 times the speed of a drive (boot/docs/floppy.md).
- Not supported: PowerPC programs.
- Macintosh Software Support: boot/docs/macintosh-software.md "Limits", "Programs tried".

## Status

| Subject | State |
|---|---|
| Release | prerelease of version 0.1 |
| qemu 11.1.2 with the project's patches | test machine (boot/docs/bench.md); results in the document of each function; speed and memory figures in boot/docs/test-results.md, counted in instructions, not bus cycles |
| Quadra 800 | earlier version, before the custom chip emulation: Workbench reached (date not recorded); present version: no run recorded |
| BlueSCSI, ADB game pads, MIDI interfaces, modems, printers, Ethernet, built-in floppy drive, further display cards | no run recorded on the hardware |
| Macintosh Software Support | qemu only |
| WHDLoad packages, games on disk images, CD32 discs | not run on the prerelease's version |
| SE/30 | insert-disk screen in an emulator; pending: disk driver, sound, floppy drive, renderer for the black-and-white display |

## Build

Requirements: m68k-elf-gcc and binutils; Python with amitools 0.10 (boot/README.md "Build").

    make -C boot                      # startup image: boot/out/HD00_512.hda
    make -C boot p96                  # Mac.card, the Picasso96 driver
    make -C boot RELEASE=1 cdparts    # the compiled parts of a release, for wrapper.py

## Contents

| Path | Contents |
|---|---|
| boot/ | the port: loader, cartridge, drivers, Mac.card, Amiga programs; index in boot/README.md, topics in boot/docs/ |
| wrapper/ | the image tool (wrapper/README.md) |
| tools/ | host tools: ROM comparison, preparation of the test volume, packing, publishing |
| DESIGN.md | design decisions D1 to D6 with their reasons |
