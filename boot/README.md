# boot/: startup image for the Mac

Output: out/HD00_512.hda. Topics: docs/ ("Topic files" below).

| Component | Function |
|---|---|
| Partition map | Apple partition map, for a SCSI start by the ROM of a 68040 Mac |
| Boot blocks | loading of the Kickstart and of the aos68kmac cartridge, start of exec (docs/loader.md "Principles") |

## Parts

Loader:

| Part | Contents |
|---|---|
| stage1.S | boot blocks: read of the payload, call of stage 2 |
| gate.c, divmul.c | 68000 code at the start of stage 2: model check, message on other Macs |
| stage2.c, stage2.S, stage2.ld, bootcfg.c, s2prof.c, mactrap.inc | stage 2: machine facts, boot settings, Macintosh profile, memory layout, takeover |
| s2video.c, s2video.h, boards.h | stage 2: opening and mode of the Mac's further displays; their records for Picasso96 and Hardware Options |
| s2pad.c, pad/pad.h | stage 2: search for ADB game pads, switch to pad mode; pad types, hand-over to the cartridge |
| s2boing.c | stage 2: countdown picture (docs/loader.md "Use") |
| memmap.h, autocfg.h, bootcfg.h, caps.h, report.h, hwctx.h, sccclk.h, espclk.h | shared formats: memory layout, Automatic settings, settings block, capability table, report table, hardware test hand-over, TRxC clock measurement, SCSI chip clock measurement |
| macdrv/ | Mac disk driver of the driver partition |
| hwtest/ | hardware test and Macintosh part of the Full Check, without AmigaOS |

Cartridge and modules. Modules: files on the startup disk, loaded into fast RAM.

| Part | Contents |
|---|---|
| cart/ | the cartridge at $F00000: virtual chips, MMU tables, devices, diagnostics |
| cart/bootmenu/ | Early Startup Control: menu module, resident stub |
| cart/floppy/ | trackdisk.device, drive lines, disk DMA, image file reader |
| cart/devices/ | audio.device, serial.device and other devices of the cartridge |
| drives/, drives.h | drives module: disk image files as hard drives before the start of DOS, device nodes of the system folder; HFS catalog and extents reader; drives record |
| kickfile/ | Kickstart file module: a file of Devs/Kickstarts in place of the built-in Kickstart, adapted on the Mac (docs/bootmenu.md "Kickstart files") |
| pad/pad.c | game pad module: pad replies as the joystick on port 2 (docs/devices.md "Game pads (ADB)") |
| chunky/ | module of the chip set Chunky: the chunky plane (docs/cartridge.md "Chip set Chunky") |
| diskcache/ | module with the disk cache of macscsi.device (docs/devices.md "Disk cache") |
| chips/ | module with parts of the custom chip emulation (docs/cartridge.md "The chips' module") |
| savestate/ | save state module (docs/cartridge.md "Save states") |
| folderfs/ | folder filesystem, L:FolderFileSystem: a drawer as a separate volume; module of the startup disk |
| macfs/ | MacFileSystem: HFS, HFS+ and ISO 9660 volumes (docs/cd-hfs.md "Filesystem handler") |

Amiga side:

| Part | Contents |
|---|---|
| p96/ | Mac.card, the Picasso96 board driver |
| move16.h, vsprite.h | shared by cartridge and Mac.card: MOVE16 copies and fills; virtual hardware sprite (docs/p96.md "Pointer") |
| monitor/ | MacChipset, the chip set's monitor driver with modes in the sizes of the Mac displays |
| net/ | macether.device, daynaport.device, macppp.device, dhcpc, httpget, network test programs, AmiTCP/IP installs, build checks chkautoinc.py and chkops.py |
| amiga/ | AmigaOS programs and installs: Floppy, ShutDown, LoadRecords, Install, InstallExtras, SystemFolder, macmidi, printer settings |
| cd32/, cdfs/, diskimage/ | cd.device and freeanim.library; CD filesystem install; diskimage.device install |
| macfloppy/ | macfloppy.device for the Mac's built-in floppy drive (SWIM2; MFM and GCR disks), EjectFloppy, install |
| ahi/ | macsound.audio, the AHI driver for the Mac's sound chip, with its mode file (docs/ahi.md) |
| macprog/ | Macintosh Software Support: OpenMacProgram, which runs a Mac OS in a task; opener/, the program in the Finder's place; MacProgramNames; NoMacProgram, C:OpenMacProgram without the extra; install |
| toolboxfs/ | ToolboxFileSystem: the shared folder on the SD card of a BlueSCSI as a volume; install |
| bench/, bench/hwprobe/ | test programs with their host scripts; HWProbe |

Host side:

| Part | Contents |
|---|---|
| mkimage.py | startup image; ROM data of the cartridge; topaz 8 for the message of stage 2 and the hardware test |
| fontgen.py | topaz 8 from the ROM image |
| hfswrite.py | HFS volume of the startup image |
| mkcd.py, extras.py | installer CD; the extras on it |
| mkdisk.py, layout.py | installation on the host; partitions of a hard drive |
| hostdrives.py, blockcopy.py | disks attached to the host; block copy |
| kickstarts.py, romedit.py | Kickstart files; Kickstart export and editor |
| volumes.py, media.py | contents of volume images; floppy and CD images |
| hosttool.py, hostpaths.py | functions shared by the commands of the image tool; default places of the build inputs on the project's hosts |
| amivol.py | AmigaOS volume writes, for the install scripts |
| stockwb31.py, stock39.py, stockadvsp.py | volumes of the test material (docs/install.md "The stock volumes") |
| reports.py | reader of the machine reports |
| serialcap.py, netlog.py, serlink_bridge.py | capture of USB serial adapters; receiver of the network console; serial link over Wi-Fi to an emulator |
| qemu.py, qemupatches/ | start of qemu; the qemu patches, build_qemu.sh |
| bench/nubusrom/ | declaration ROM of a second display for qemu (docs/bench.md) |
| scan.py, scan_words.txt, scan_allow.txt | trace scan with its lists (docs/release.md) |
| kssites.py, m68kdis.py | chip register write sites of a Kickstart; 68040 disassembler |
| aros.py, arosfix.h | AROS: download, package, volume; the places changed in the copy of its ROM (docs/aros.md) |
| Makefile, deps.mk | build; form of a compile rule |

## Build

    make            # needs m68k-elf-gcc/binutils; AGA chip set (Alice/Lisa)
    make ocs        # the same with the OCS chip set: out/ocs/HD00_512.hda, out/ocs/vecs.elf
    make p96        # out/p96/Mac.card (install: p96/install.py <hdf>)
    make macchipset # out/MacChipset (install: monitor/install.py <hdf>)
    make net        # out/net/macether.device, daynaport.device, dhcpc, httpget (install: net/install.py <hdf> --id <SCSI ID>)
    make macfloppy  # out/macfloppy/macfloppy.device, EjectFloppy (install: macfloppy/install.py <hdf>)
    make ahi        # out/ahi/macsound.audio, MACSOUND (places on the volume: docs/ahi.md)
    make macprog    # out/macprog/OpenMacProgram, MacProgramNames, NoMacProgram (install: macprog/install.py <hdf>)
    make folderfs   # out/folderfs/FolderFileSystem (install: folderfs/install.py <hdf> NAME=PATH)
    make macserial  # out/MacSerial (install: amiga/serial_install.py <hdf>)
    make parts      # the compiled parts alone, with no ROM file needed (RELEASE=1: the shipped ones)

| Subject | Data |
|---|---|
| ROM | cart/ks.rom, without it the AROS ROM of ../wrapper/AROS (`wrapper.py aros --download`); read by mkimage.py alone |
| Compiled parts | independent of the ROM |
| Image file | full size; maps, driver, HFS volume (hfswrite.py), payload and Amiga partition written at their places |
| Memory use of mkimage.py | independent of the size of the HFS volume (`--hfs-mb`) |
| Unused blocks | holes where the host's file system has them, else zeros |
| Kickstart from Devs/Kickstarts | selected in the Early Startup Control, in place of the image's Kickstart (docs/bootmenu.md "Kickstart files") |
| Further targets | hwprobe, installer, shutdown, floppy, macmidi, cd32, cd, the bench programs: topic file of the area, Makefile |
| Build variables | O=, S2FLAGS=, DRIVER=, KEYLOG=, AKLOG=, HTFLAGS=: topic file of the area, Makefile |
| Rebuild | outputs that use a changed header, compile flag, build variable or compiler, and no others; "make clean" not needed (deps.mk) |
| Record of a compile | flags, headers read |

Compiler: m68k-elf-gcc and GNU as for everything, the Early Startup Control's fork of the v40 bootmenu.c included. No 3.1 module is rebuilt with Commodore's tools. For a
byte-exact rebuild of a 3.1 assembler module, tools/asm-eval/ holds the route: CAPE 2.52 with hx68's immediate encodings as a source pre-pass, and vasm for the lines that CAPE
rejects. Of the 16 machine-independent exec sources, 11 come out identical to Commodore's hx68 objects; the other 5 shipped objects (memory, sad, semaphores, devices, interrupts)
come from another source revision. hx68 itself is not available.

## Release

    make RELEASE=1 && make RELEASE=1 p96          # out/release/, Mac.card in out/release/p96/
    make RELEASE=1 single AMIGA_PART=<hdf>        # out/release/HD0_512-single.hda
    make RELEASE=1 scan                           # trace scan of out/release again
    make RELEASE=1 cd CD_ARGS='--hdf <hdf> ...'   # install CD: docs/install.md "Install CD"
    make RELEASE=1 parts && python3 -I ../wrapper/wrapper.py build --kickstart <rom> --hdf <hdf> [--p96 <archive>]
                                                  # one image from the user's files: docs/release.md "Image tool"
    python3 -I ../wrapper/wrapper.py drive --to <image> ...
                                                  # installed on the host, with the installer's choices: docs/install.md "Installation on the host"
    python3 -I ../wrapper/wrapper.py copy --list # attached disks copied block by block: ../wrapper/README.md "Copy"
    python3 ../wrapper/wrapper.py window         # the window for these tools: ../wrapper/README.md "aos68kmac, the window"

Trace scan: every output of a release build. A hit fails the build (docs/release.md).

## Rules for every change

- Stage 2: position independent. Linked by the Makefile at two addresses; a difference between the two binaries fails the build.
- Rules of one area, in its topic file: call table of the menu (docs/bootmenu.md), report files (docs/diagnostics.md "Machine reports"),
  release builds and scan lists (docs/release.md), test volume image (docs/bench.md).
- A fact is stated in one topic file. Citation in other files: `<file>.md "Section"`. A section name cited in a code comment is not changed.

## Topic files

| File | Subject | Source and settings concerned |
|---|---|---|
| docs/loader.md | principles, boot path (ROM, stage 1, gate, stage 2), requirements, other Macs, disk driver, expected serial output, Shut Down | stage1.S, gate.c, stage2.*, macdrv/, startup keys, startup failures |
| docs/cartridge.md | principles of the emulated chip set and of the cartridge, parts of the cartridge, vector table and interrupts of programs, chip sets, WHDLoad, save states, 68000 compatibility, CPU Options | cart/vbr.c, cart/m68k.c, cart.S, chunky/, chips/, savestate/, exceptions, games and WHDLoad |
| docs/memory.md | memory layout, MMU tables, ColdReboot, RAM use by part, Memory Options, chip RAM size, 24-bit addressing | memmap.h, MMU, handoff page, RAM sizes, RAM use |
| docs/bootmenu.md | Early Startup Control, menu module and call table, capability table, ghosting, Automatic, settings block, Paula levels, profiles, Kickstart files, program records (ENVARC:Records, LoadRecords) | cart/bootmenu/, kickfile/, autocfg.h, bootcfg.h, caps.h, new settings and pages, sound output |
| docs/p96.md | Picasso96 Memory, board memory, DAFB video base, further displays, pointer | p96/, RTG display |
| docs/devices.md | ADB keyboard and mouse, ADB game pads, SCSI block transfers and disk cache of macscsi.device, diskimage.device | cart/adb.c, cart/scsi.c transfers, pad/, disk image files |
| docs/cd-hfs.md | CD-ROM units; CD32 programs: cd.device, disc changer, discs that take over the machine; Mac volumes; filesystem handler: HFS read and write, HFS+ read, HFS+ write with an extra, ISO 9660; shared folder of the BlueSCSI as a volume | cart/scsi.c units, macfs/, cdfs/, cd32/, toolboxfs/ |
| docs/floppy.md | trackdisk.device, drive lines and disk DMA, Floppy command, disks at startup, limits; the Mac's built-in floppy drive, EjectFloppy | cart/floppy/, macfloppy/, amiga/floppy.c, Floppy Options, trackloaders |
| docs/drives.md | disk image files as hard drives, drives record, drives module, folder disks, system folders | drives/, drives.h, folderfs/, amiga/sysfolder.c, cart/scsi.c file units, Hard Disk Options |
| docs/serial-midi.md | MIDI Clock, serial.device, Paula's serial port, CAMD driver, MacPPP, SLIP, MacSerial, Kermit, printing, serial link over Wi-Fi | cart/devices/serial.c, sccclk.h, amiga/macmidi.c, net/slip_install.py |
| docs/macintosh-software.md | programs for the 68k Mac OS: requirements, choice of the Mac OS, opening, documents, files kept, commands, programs tried, limits | macprog/ |
| docs/ahi.md | AHI output on the Mac's sound chip: driver, path to the mixer, buffer and rate, check | ahi/, the hook in cd32/cdda.h |
| docs/network.md | SANA-II drivers of the Ethernet port and of the BlueSCSI's Wi-Fi, choice between them, DP83932 facts, DMA and the data cache | net/, network drivers, AmiTCP |
| docs/install.md | installer CD layout (mkcd.py), extras, installer, installation on the host | mkcd.py, extras.py, mkdisk.py, amiga/extras.c, amiga/installer.c, install scripts |
| docs/diagnostics.md | HWProbe, machine reports (Macintosh profile, crash capture, diagnostic run, snapshot), Full Check, hardware test, status overlay, RAM log, network console | bench/hwprobe/, s2prof.c, cart/crash.c, cart/diagrun.c, hwtest/, report.h, reports.py, netlog.py |
| docs/bench.md | qemu build, test volume, bench command, second display | qemupatches/, qemu.py, bench/nubusrom/ |
| docs/test-results.md | test machine, test totals, speed and memory figures | |
| docs/release.md | -DRELEASE, trace scan, image tool, releases | release builds, scan.py and its lists |
