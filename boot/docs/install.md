# Install CD and installer

mkcd.py, the CD layout, the installer Install, OS 3.9. Index: ../README.md.

## Install CD

mkcd.py builds the install CD: an image with an Apple partition map that a 68040 Mac boots like a Mac OS CD, and one read-only AmigaOS partition per system,
each sized to its files. It needs amitools (the venv python) and a build of the boot pieces:

    make RELEASE=1 cd CD_ADFS=<drawer of the six ADFs> [CD_ADVSP=<volume image>] [CD_OS39=<volume image>]
    # = <venv>/python -I mkcd.py --build out/release --out out/release/Install.iso --adfs ... --scan

Python callers (the host tool): `mkcd.build_cd(out, build, ks, systems, work, adfs=..., images={...},
installer=...)` returns the layout; `mkcd.repack()` makes a volume of a system's used size.

| Offset | Contents |
|---|---|
| 0 | driver descriptor map: sbBlkSize 512, one driver at block 64 |
| 512 | partition map of 512-byte blocks, entries 1-3: map, driver (block 64), Apple_HFS |
| 2048 | partition map of 2048-byte blocks, entry k at byte 2048 k (up to 15): map, driver (block 64), Apple_HFS, AOS31_Payload, one AOS31_FFS per system |
| 32768 | the driver at 512-byte block 64 |
| 131072 | the driver at 2048-byte block 64 |
| 163840 | Apple_HFS boot volume (4 MB, mkimage.py HFS_BASE: without the save states' slot files, which a CD could not take; boot blocks = stage 1), then the payload and the AmigaOS partitions, each on a 2048-byte block |

- The ROM reads ddSize blocks of sbBlkSize bytes from block ddBlock in the drive's own blocks and drops
  the rest of a larger block (SCSIBoot.a SRead ignores SCSIComplete's phase error, BootItt.c ScRead the
  data run error), and reads the map at the drive's own block numbers. So a drive with 2048-byte blocks
  finds the driver at byte 131072 and the map of 2048-byte blocks, a drive set to 512-byte blocks the
  driver at byte 32768 and the map of 512-byte blocks: CD-ROM drives of any make boot it, as do Apple's.
- Stage 1 reads the drive's block size with READ CAPACITY(10) and the payload in whole logical blocks;
  stage 2 reads the settings and report table blocks as 512-byte parts of a logical block (bootcfg.c
  blk512). On the CD nothing can be saved: Save of the Early Startup Control and the machine reports
  answer as for a write-protected disk.
- macscsi.device reads the map of 2048-byte blocks on a CD-ROM drive (on a disk: the drive's own blocks)
  and mounts every AOS31_FFS partition with 512-byte blocks; requests of 512-byte blocks on a drive with
  larger blocks go through a bounce buffer (scsi.c rw512). The partitions of the boot CD are mounted first,
  so DH0:, the install system, boots.
- Systems: Workbench 3.1 installed from the six ADFs (tools/wb31_hdf_install.py, as on the test volume),
  ClassicWB ADVSP and ClassicWB OS 3.9 from volume images (volume name System). Each gets Picasso96 2.0
  with the build's Mac.card, ShutDown, Floppy and LoadRecords (bootmenu.md "Program records"); Workbench 3.1 also the CD filesystems and
  diskimage.device. The install system is Workbench 3.1 with the drawer Install (the installer, Mac Boot,
  Systems) and the installer in WBStartup (tool type DONOTWAIT). Every partition is the system copied file
  by file (amitools Repacker: names, protection bits, comments and dates) into a volume of its used size
  plus 1 % and 256 blocks, in whole MB.
- AmigaOS partitions start on a whole MB and have a size in whole MB: macscsi.device mounts every
  partition with cylinders of the largest power of two up to 2048 blocks that divides its start and size
  (tracks of up to 32 blocks), and FFS of Kickstart 3.1 takes at most 65535 cylinders (fs/init.asm
  multiplies the cylinder count with MULU.W: a 640 MB partition with 16-block cylinders has 78096 of them
  and reads as "Not a DOS disk").
- `--wb31 <volume image>` takes an installed Workbench 3.1 instead of the ADFs (tests); `--autorun <args>`
  makes the install system run `Install <args>` from S:User-Startup with its output on SER: (tests).
- `--scan` runs the trace scan (tests/scan.py) on the CD up to the first ClassicWB partition: the
  ClassicWB file trees carry third-party text that the word list matches (Directory Opus, the gcc guides,
  source code), 6266 hits in the trees of the test build, none in the boot pieces, the install system or
  Workbench 3.1.

Size (release build of 2026-12-19; Workbench 3.1 from the six ADFs, ClassicWB ADVSP from resources'
ClassicWB_ADVSP_v28/System.hdf, OS 3.9 from a volume with 633 MB in use), read from the image's map of
2048-byte blocks:

| Partition | MB |
|---|---|
| Maps, driver, HFS boot volume, payload | 6.3 |
| Install | 11.5 |
| Workbench 3.1 | 5.2 |
| ClassicWB ADVSP | 125.8 |
| ClassicWB OS 3.9 | 640.7 |
| Total | 789.6 |

The whole CD is 789,577,728 bytes (753.0 MiB, 385,536 blocks of 2048 bytes). It does not fit a 700 MB disc
(80 minutes, 360,000 blocks, 703 MiB); it fits an 800 MB disc (90 minutes, 405,000 blocks, 829,440,000 bytes)
with 39.9 MB left, and a CD image on the BlueSCSI has no size limit. Without ClassicWB OS 3.9 it is 148.9 MB
and fits either disc.

## Installer

Install (amiga/installer.c, `make installer`; on the CD SYS:Install/Install, started from WBStartup) puts
the systems of the CD on a disk:

- Window "Install": Disk: the disks of macscsi.device units 0-6 with 512-byte blocks (SCSI ID, INQUIRY
  name, size); a checkbox per system with Size (MB): and its files; Free:; Status:; Install... (requester
  "All data on SCSI ID n (name) is to be erased.", Install|Cancel) and Cancel. Default size: twice the
  files plus 100 MB, in 10 MB steps, for the systems that fit in order.
- Partitioning: the Mac part (SYS:Install/Mac Boot: driver descriptor map, partition map, driver, HFS
  boot volume with the save states' slot files (cartridge.md "Save states"), payload, as mkimage.py builds a
  boot disk: 26 MB, written 64 KB at a time) to blocks 0..; the map grown by one AOS31_FFS
  entry per system (named after the system), sbBlkCount set to the disk. The partitions start at the first
  1 MB boundary after the Mac part, each a whole number of MB, all below 4 GB (FFS of Kickstart 3.1 uses
  32-bit byte offsets). AmigaDOS devices of the disk as it was are inhibited first.
- Mac Boot leaves out the zeros of the four slot files (all but the first block of each: 4 x 10239 blocks,
  20,969,472 bytes; mkcd.py leave_out), which the installer writes itself, so the disk is block for block
  mkimage.py's. Its block 63, the map's last, which is cleared before the map is written, holds the table of
  what is left out: 'MBRL', version 1, the blocks of the whole Mac part, the number of runs, per run its first
  block and its blocks, and in the last long the complement of the sum of the others. A file whose table is
  missing, damaged or does not make up that length is refused before anything is written: `Not installed:
  Install (Install/Mac Boot not read)`.
- After a failure the window stays and Install... can be chosen again (another size, another disk).
- Each partition: mounted as INSTn: (MakeDosNode, AddDosNode; the DosEnvec macscsi.device uses at boot),
  formatted (dos.library Format, FFS, the system's volume name), then
  `Copy <partition on the CD>: TO INSTn: ALL CLONE QUIET` (names, dates, protection bits, comments).
  The source partitions are found among the macscsi.device DOS devices by their first block (SYS:Install/
  Systems).
- Bootable: the Mac ROM loads the driver and stage 1 from the disk, and the first AmigaDOS partition
  boots (DH0:). The CD is to be removed (or the disk chosen in the Startup Disk control panel) before the
  restart; Restart in the last requester calls ColdReboot.
- Shell: `Install DISK=<SCSI ID> SYSTEMS=<n>[,<n>...] [SIZES=<MB>[,<MB>...]] [RESTART]` (SYSTEMS: lines
  of SYS:Install/Systems, 1 = the first; output in the Shell, return code 20 on a failure).
- Failures: `Not installed: <system> (<reason>)` in a requester or the Shell.

Tests in qemu (dev build with all three systems on the CD at SCSI ID 3, an empty disk at ID 0, Install DISK=0
SYSTEMS=n from S:User-Startup with the default size; then the disk alone; Workbench 3.1 on a 1 GB disk,
the others on 2 GB):

| System | Partition | Install (from the Mac startup) | The disk alone |
|---|---|---|---|
| Workbench 3.1 | 110 MB | 2 min, 5 MB copied | Workbench 3.1 with Picasso96 |
| ClassicWB ADVSP | 360 MB | 24 min, 133 MB copied | the Scalos desktop with Picasso96 |
| ClassicWB OS 3.9 | 1330 MB | 84 min, 633 MB copied | the ClassicWB OS 3.9 desktop with Picasso96 |

Block transfers of macscsi.device and their rates: devices.md "SCSI block transfers (macscsi.device)".

### OS 3.9

OS 3.9 itself is installed by its own installer from the OS 3.9 CD, as on an Amiga:

1. Workbench 3.1 is installed with Install, on a partition with room for OS 3.9 (Size 300 MB or more).
2. That disk is started. The OS 3.9 CD goes into the CD-ROM drive (on a BlueSCSI: an image
   "CD3 <name>.iso"). It mounts as CD0: (cdfs/install.py: macscsi.device unit 7, the first CD-ROM drive).
3. The OS 3.9 installer in the drawer OS-Version3.9 of CD0: is started, with the Workbench 3.1 partition
   as the target.
4. The Mac is restarted. Picasso96 2.0 and Mac.card stay in LIBS:Picasso96 and DEVS:Monitors.

Boing Bag 2 asks whether its ROM update is to be installed: "Do NOT install" (the default) is the choice for
this port. Its "AmigaOS ROM Update" 44.57 brings an exec.library 45.20, which starts anew from RAM after SetPatch's
reset, outside everything the cartridge patched in Kickstart's exec: its own TypeOfCPU writes the TT registers
(DTT0 $0000C040, the others $00FFC000), the low 16 MB become untranslated and the Mac stops with a double MMU
fault. OS 3.9's own ROM update (44.26: console.device 44.6, ram-handler 44.21, filesystem 45.9) stays and works;
SetPatch needs no NOROMUPDATE.

### The stock OS 3.9 volumes

stock39.py makes the two OS 3.9 systems of the install CD in qemu, with the systems' own installers driven through
the monitor (steps, choices and coordinates: the script's header and steps):

    make all macfs
    <venv>/python -I stock39.py --work <dir> --adfs <the six Workbench 3.1 ADFs> --wb31-pre <mkcd.py's --wb31-pre>
        --cd <AmigaOS3.9_InstallCD.img> --bags <folder of the Boing Bag archives> --package <ClassicWB_OS39_v28/System.hdf>

- stock-os39.hdf: OS 3.9 as its CD installs it over Workbench 3.1, 500 MB, 23.2 MB in use. No Boing Bag, nothing
  of the port: the CD filesystem the installer read CD0: with is taken off again, every file compared with
  Workbench 3.1 and the CD.
- stock-cwb-os39.hdf: ClassicWB OS 3.9 v28 set up by Install_CWB39 from OS 3.9 with the Boing Bags 1 and 2. One change:
  the package's own file "AmigaOS ROM Update.OS39" (44.26) takes the place of DEVS:"AmigaOS ROM Update" (Boing Bag
  2's 44.57, above), as Boing Bag 2's installer leaves it by default. Boing Bag 2's stays beside it as ".BB39-2".

They are kept as boot/release/stock-os39/System.hdf and boot/release/stock-cwb-os39/System.hdf (not in the
repository), each with NOTES.md: the sources with their sha256, every choice, every change.
