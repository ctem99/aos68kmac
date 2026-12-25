# boot/: startup image for the Mac

Source of out/HD00_512.hda, a disk image with an Apple partition map that a 68040 Mac's ROM starts from SCSI. Its
boot blocks load the Kickstart and the aos68kmac cartridge and start exec (../DESIGN.md D3, D4).

Index of the source. Details: the topic files in docs/.

## Parts

| Part | Contents |
|---|---|
| stage1.S | boot blocks: reads the payload, calls stage 2 |
| gate.c, divmul.c | 68000 code first in stage 2: model check, message on other Macs |
| stage2.c, stage2.S, stage2.ld, bootcfg.c, s2prof.c, mactrap.inc | stage 2: machine facts, boot settings, Mac profile, memory layout, takeover |
| s2video.c, s2video.h, boards.h | stage 2: the Mac's further displays opened and set; their records for Picasso96 and Hardware Options |
| s2pad.c, pad/pad.h | stage 2: ADB game pads looked for and switched to their pad mode; the pad types and the hand-over to the cartridge |
| pad/pad.c | the pad's replies turned into the joystick on port 2, a module of the boot disk (docs/devices.md "Game pads (ADB)") |
| memmap.h, autocfg.h, bootcfg.h, caps.h, report.h, hwctx.h, sccclk.h | shared formats: memory layout, Automatic settings, settings block, capability table, report table, hardware test hand-over, TRxC clock measurement |
| macdrv/ | Mac disk driver of the driver partition |
| cart/ | the cartridge at $F00000: virtual chips, MMU tables, devices, diagnostics |
| cart/bootmenu/ | Early Startup Control (menu module and resident stub) |
| drives/, drives.h | drives module (disk image files as hard disks before DOS, the system folder's device nodes), HFS catalog and extents reader, drives record |
| kickfile/ | Kickstart file module: a file of Devs/Kickstarts in place of the built-in Kickstart, adapted on the Mac (docs/bootmenu.md "Kickstart files") |
| folderfs/ | folder filesystem: a drawer as a volume of its own (L:FolderFileSystem; module of the boot disk) |
| cart/floppy/ | trackdisk.device, drive lines, disk DMA, image file reader |
| cart/devices/ | audio.device, serial.device and other devices of the cartridge |
| p96/ | Mac.card, the Picasso96 board driver |
| monitor/ | MacChipset, the chip set's monitor driver with modes of the Mac displays' sizes |
| net/ | macether.device and daynaport.device, dhcpc, httpget, the network tests' programs, the AmiTCP/IP installs, the build checks chkautoinc.py and chkops.py |
| amiga/ | AmigaOS programs and installs: Floppy, ShutDown, LoadRecords, Install, InstallExtras, SystemFolder, macmidi, printer and WHDLoad settings |
| saga/ | the chip set SAGA's chunky plane, a module of the boot disk (docs/cartridge.md "Chip set SAGA") |
| chips/ | parts of the custom chips' emulation outside the cartridge, a module of the boot disk (docs/cartridge.md "The chips' module") |
| cd32/, cdfs/, diskimage/ | cd.device and freeanim.library, CD filesystem install, diskimage.device install |
| macfloppy/ | macfloppy.device, the Mac's own floppy drive (SWIM2; MFM and GCR disks), EjectFloppy, their install |
| ahi/ | macsound.audio, the driver of the audio system AHI for the Mac's sound chip, with its mode file (docs/ahi.md) |
| toolboxfs/ | ToolboxFileSystem: the shared folder of a BlueSCSI's SD card as a volume, with its install |
| hwtest/ | hardware test and the Full Check's Mac part, without AmigaOS |
| bench/, bench/hwprobe/ | test programs with their host scripts, HWProbe |
| bench/nubusrom/ | declaration ROM of a second display for qemu (docs/bench.md) |
| qemupatches/ | the qemu patches and build_qemu.sh; beside the folders: qemu.py (starts qemu), scan.py (trace scan), kssites.py, m68kdis.py |
| mkimage.py, fontgen.py, hfswrite.py, mkcd.py, extras.py, kickstarts.py, layout.py, hosttool.py, volumes.py, hostpaths.py, stockwb31.py, stock39.py, stockadvsp.py, reports.py, serialcap.py, amivol.py | boot disk image (with the data made from the ROM: the cartridge's ROM data, topaz 8 for stage 2's message and the hardware test), its HFS volume written in Python, install CD, the extras on it, report reader, capture of USB serial adapters, this host's places of the build inputs (hostpaths.py), AmigaOS volume writes in Python (the install scripts) |

## Build

    make            # needs m68k-elf-gcc/binutils; AGA chip set (Alice/Lisa)
    make ocs        # the same with the OCS chip set: out/ocs/HD00_512.hda, out/ocs/vecs.elf
    make p96        # out/p96/Mac.card (install: p96/install.py <hdf>)
    make macchipset # out/MacChipset (install: monitor/install.py <hdf>)
    make net        # out/net/macether.device, daynaport.device, dhcpc, httpget (install: net/install.py <hdf> --id <SCSI ID>)
    make macfloppy  # out/macfloppy/macfloppy.device, EjectFloppy (install: macfloppy/install.py <hdf>)
    make ahi        # out/ahi/macsound.audio, MACSOUND (places on the volume: docs/ahi.md)
    make folderfs   # out/folderfs/FolderFileSystem (install: folderfs/install.py <hdf> NAME=PATH)
    make macserial  # out/MacSerial (install: amiga/serial_install.py <hdf>)
    make parts      # the compiled parts alone, with no ROM file needed (RELEASE=1: the shipped ones)

The ROM (cart/ks.rom, else the AROS ROM of rom/aros/) is read by mkimage.py alone, which makes the image from the
compiled parts and the ROM. No compiled part is made from a ROM. It makes the image file at its full size and writes the
maps, the driver, the pieces of the HFS volume (hfswrite.py), the payload and the Amiga partition at their places: the
memory it takes does not grow with the volume (--hfs-mb), and what stays empty are holes where the host's file system
has them, else zeros.
A file of Devs/Kickstarts, chosen in the Early Startup Control, is started in place of the image's Kickstart
(docs/bootmenu.md "Kickstart files").

Further targets (hwprobe, installer, shutdown, floppy, macmidi, cd32, cd, the bench programs) and the
build variables (O=, S2FLAGS=, DRIVER=, KEYLOG=, AKLOG=, HTFLAGS=) are named in the topic file of their
area and in the Makefile.

A changed header, compile flag, build variable or compiler rebuilds the outputs that use it, and no others. Each
compile records its flags and the headers read; "make clean" is not needed (deps.mk, with the form of a compile
rule).

## Release

    make RELEASE=1 && make RELEASE=1 p96          # out/release/, Mac.card in out/release/p96/
    make RELEASE=1 single AMIGA_PART=<hdf>        # out/release/HD0_512-single.hda
    make RELEASE=1 scan                           # trace scan of out/release again
    make RELEASE=1 cd CD_ARGS='--hdf <hdf> ...'   # install CD: docs/install.md "Install CD"
    make RELEASE=1 parts && python3 -I ../aos68kmac/aosmac.py build --kickstart <rom> --hdf <hdf> [--p96 <archive>]
                                                  # one image from the user's files: docs/release.md "Image tool"
    python3 -I ../aos68kmac/aosmac.py drive --to <image> ...
                                                  # installed on the host, with the installer's choices: docs/install.md "Installation on the host"
    python3 -I ../aos68kmac/aosmac.py copy --list # attached disks copied block by block: ../aos68kmac/README.md "Copy"
    python3 ../aos68kmac/aosmac.py window         # the window for these tools: ../aos68kmac/README.md "aos68kmac, the window"

The output of a release build is scanned for the words of the trace scan; a hit fails the build (docs/release.md).

## Rules for every change

- Stage 2 is position independent. The Makefile links it at two addresses; a difference between the two
  binaries fails the build.
- The rules of one area are in its topic file: the menu's call table (docs/bootmenu.md), the report files
  (docs/diagnostics.md "Machine reports"), release builds and the scan lists (docs/release.md), the test
  volume image (docs/bench.md).
- A fact is stated in one topic file. Other files cite it as `<file>.md "Section"`. A section name cited in a
  code comment is not changed.

## Topic files

| File | Subject | Source and settings concerned |
|---|---|---|
| docs/loader.md | boot path (ROM, stage 1, gate, stage 2), use and requirements, other Macs, disk driver, expected serial output, Shut Down | stage1.S, gate.c, stage2.*, macdrv/, startup keys, startup failures |
| docs/cartridge.md | parts of the cartridge, vector table and interrupts of programs, WHDLoad, 68000 compatibility, CPU Options | cart/vbr.c, cart/m68k.c, cart.S, exceptions, games and WHDLoad |
| docs/memory.md | memory layout, MMU tables, ColdReboot, RAM use by part, Memory Options, chip RAM size, 24-bit addressing | memmap.h, the MMU, the handoff page, RAM sizes, cutting RAM use |
| docs/bootmenu.md | Early Startup Control, menu module and call table, capability table, ghosting, Automatic, settings block, Paula levels, profiles, program records (ENVARC:Records, LoadRecords) | cart/bootmenu/, autocfg.h, bootcfg.h, caps.h, a new setting or page, sound output |
| docs/p96.md | Picasso96 Memory, board memory, DAFB video base, further displays | p96/, RTG display |
| docs/devices.md | ADB keyboard and mouse, ADB game pads, SCSI block transfers of macscsi.device, diskimage.device | cart/adb.c, cart/scsi.c transfers, disk image files |
| docs/cd-hfs.md | CD-ROM units, CD32 programs (cd.device, disc changer, discs that take over), Mac volumes, the filesystem handler (HFS read/write, HFS+ read, with an extra also written, ISO 9660), the BlueSCSI's shared folder as a volume | cart/scsi.c units, macfs/, cdfs/, cd32/, toolboxfs/ |
| docs/floppy.md | trackdisk.device, drive lines and disk DMA, Floppy command, disks at startup, limits; the Mac's own floppy drive, EjectFloppy | cart/floppy/, macfloppy/, amiga/floppy.c, Floppy Options, trackloaders |
| docs/drives.md | disk image files as hard disks, drives record, drives module, folder disks, system folders | drives/, drives.h, folderfs/, amiga/sysfolder.c, cart/scsi.c file units, Hard Disk Options |
| docs/serial-midi.md | MIDI Clock, serial.device, Paula's serial port, CAMD driver, MacPPP, SLIP, MacSerial, Kermit, printing | cart/devices/serial.c, sccclk.h, amiga/macmidi.c, net/slip_install.py |
| docs/ahi.md | AHI programs through the Mac's sound chip: the driver, its way to the mixer, buffer and rate, the check | ahi/, the hook in cd32/cdda.h |
| docs/network.md | the Ethernet port's and the BlueSCSI Wi-Fi's SANA-II drivers, the choice between them, DP83932 facts, DMA and the data cache | net/, network drivers, AmiTCP |
| docs/install.md | install CD layout (mkcd.py), the port's additions as extras, installer, installation on the host | mkcd.py, extras.py, amiga/extras.c, amiga/installer.c, any install script |
| docs/diagnostics.md | HWProbe, machine reports (Mac profile, crash capture, diagnostic run, snapshot), Full Check, hardware test, status overlay, RAM log, network console | bench/hwprobe/, s2prof.c, cart/crash.c, cart/diagrun.c, hwtest/, report.h, reports.py, netlog.py |
| docs/bench.md | the qemu build, the test volume, the bench command, a second display | qemupatches/, qemu.py, bench/nubusrom/ |
| docs/test-results.md | test machine, totals of the suite, earlier speed and memory figures | |
| docs/release.md | -DRELEASE, trace scan, releases | release builds, scan.py and its lists |
