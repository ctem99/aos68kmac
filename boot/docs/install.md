# Install CD and installer

mkcd.py, the CD layout, the extras and InstallExtras, the installer Install, the installation on the host, the stock volumes. Index: ../README.md.

## Install CD

The install CD (`aosmac.py cd`, ../aos68kmac; mkcd.py) is an image with an Apple partition map that a 68040 Mac boots like a Mac OS CD, and one
read-only AmigaOS partition per system, each sized to its files. It needs amitools (the venv python) and a build of the boot
pieces:

    make RELEASE=1 cd CD_ARGS='--hdf <volume image> ["<name>"] [--hdf <volume image> ["<name>"] ...]'
    # = python3 -I ../aos68kmac/aosmac.py cd --build out/release --out out/release/Install.iso --replace --hdf ... --scan

`make RELEASE=1 cdparts` makes the compiled parts alone; `aosmac.py cd --make-parts` runs it first. The window
of aosmac.py builds the CD without a command line (../aos68kmac/README.md "aos68kmac, the window").

- `--out`: the image, or a drawer for "CD3 AmigaOS Install.iso" (on a BlueSCSI card CD and the SCSI ID begin the name of a CD image, 64 characters at
  most: bluescsi.com/docs/Usage, 2026-12-21). The CD starts at every SCSI ID from 0 to 6 (loader.md "SCSI ID of the startup disk").
- `--replace`: an image that exists is replaced; without it the build is refused.
- `--ks`: the Kickstart the CD boots (../aos68kmac/README.md "Inputs", `--kickstart`); default cart/ks.rom.
- `--hdf <volume image> [<name>]`: a system of the CD, any number of times, in this order; the name is what the installer calls it, by default the
  volume's own. What is on it is read from the volume, and none is refused for its release (volumes.py; ../aos68kmac/README.md "What is read from a volume").
- `--p96`, `--archives`: Picasso96 2.0, and the drawer of the archives that extras are made from, where they are not at their usual places.
- `--kickstarts <file>...`: Kickstart files, which make the extra Kickstart Files ("Extras" below).
- The image gets its name when it is whole; what is there under that name is replaced then.

Python callers: `mkcd.build_cd(out, build, ks, systems, work, installer=..., kicks=...)` returns the layout;
`mkcd.repack()` makes a volume of a system's used size.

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
- The systems go on the CD as they are, without anything of the port: its additions are extras ("Extras" below), which the installer puts on.
- Two things of a system differ on the CD:
  - The volume's name, where another volume has it already, so that several on one disk are told apart: a number is added ("Workbench_2"). Of
    several with one name the volume whose own files in S and Prefs/Env-Archive name it most often keeps it (volumes.py names).
  - The file .backdrop, the icons "left out" on the Workbench, is named backdrop.install: Workbench shows those of every
    volume it finds, so the install system's would have those of every system all over it. The installer gives the file its name back
    on the disk.
- The install system is made from the first volume image that has the commands of its startup (mkcd.py INSTALLER_NEEDS) and starts with the
  Kickstart given; if none has them, the message names what each lacks. It keeps the drawers that AmigaOS itself has in its root, with a startup of its own and an
  empty WBStartup, and gets Picasso96 2.0 and the build's Mac.card (the Workbench on the Mac's own display),
  ShutDown, Floppy and LoadRecords (bootmenu.md "Program records"), the drawer Install (the installer, Mac Boot,
  Systems, and the port's additions: InstallExtras and Extras) and the installer in WBStartup (tool type DONOTWAIT).
- Every partition is the system copied file by file (amitools Repacker: names, protection bits, comments and dates) into
  a volume of its used size plus 1 % and 256 blocks, in whole MB.
- AmigaOS partitions start on a whole MB and have a size in whole MB: macscsi.device mounts every
  partition with cylinders of the largest power of two up to 2048 blocks that divides its start and size
  (tracks of up to 32 blocks), and FFS of Kickstart 3.1 takes at most 65535 cylinders (fs/init.asm
  multiplies the cylinder count with MULU.W: a 640 MB partition with 16-block cylinders has 78096 of them
  and reads as "Not a DOS disk").
- `--autorun <args>` makes the install system run `Install <args>` from S:User-Startup with its output on SER: (tests).
- `--scan` runs the trace scan (scan.py) on the CD up to its first system: the boot pieces and the install system. The systems after it are the user's.
  The extras lie in the install system and are scanned with it; what the word list matches in them
  without cause is in scan_allow.txt (the register name JOYTEST in HWProbe, a path in AmiTCP's help).

Size (release build of 2026-12-19 with the systems of the reference CD: Workbench 3.1 from its six disks, the others from boot/release/stock-os39,
stock-cwb-advsp and stock-cwb-os39, System.hdf each), in MB of 1,048,576 bytes:

| Partition | MB |
|---|---|
| Boot part: maps, driver, HFS boot volume, payload | 6 |
| Install, with the fourteen extras of that day | 14 |
| Workbench 3.1 | 4 |
| OS 3.9 | 24 |
| ClassicWB ADVSP | 96 |
| ClassicWB OS 3.9 | 96 |
| Total | 240 |

The whole image is 251,658,240 bytes, 122,880 blocks of 2048 bytes. It fits a 700 MB disc (80 minutes, 360,000 blocks) and an 800 MB
disc (90 minutes, 405,000 blocks); a CD image on the BlueSCSI has no size limit.

## Extras

The port's additions to a system, each once on the CD as an extra that the Amiga installs itself, on any of the CD's
systems: SYS:Install/Extras has one drawer per extra, SYS:Install/InstallExtras (amiga/extras.c, `make extras`) puts them
on a system. extras.py fills the drawers (mkcd.py install_extras) by running the host's install scripts into a recorder
instead of a volume, so files, entries and texts have one source; `extras.py <hdf> [--template <volume image>]` puts
both on any volume image.

| Drawer | Title in the installer | Group, level | KB | Writes | Host script |
|---|---|---|---|---|---|
| Graphics | Mac Graphics (Picasso96): Picasso96 2.0 with Mac.card | Workbench, recommended | 368 | LIBS:Picasso96, LIBS:Picasso96API.library, DEVS:Monitors/Mac, Mac2 to Mac5 (further displays: p96.md), SYS:Classes/DataTypes/picture.datatype (see Version), ENVARC:Picasso96, ENVARC:Sys/screenmode.prefs (640x480, 256 colours) | p96/install.py |
| Monitor | Mac Monitor Sizes: the chip set's monitor driver for the Mac displays | Essentials, essential | 9 | DEVS:Monitors/MacChipset | monitor/install.py |
| Tools | Mac Tools: ShutDown, Floppy, LoadRecords | Essentials, essential | 65 | C:, SYS:Shut Down, SYS:Tools/Floppy; a line in S:Startup-Sequence | amiga/install.py |
| HWProbe | Hardware Check | Workbench, recommended | 340 | C:HWProbe; a line in S:User-Startup | bench/hwprobe/install.py |
| MacDisks | CD-ROM and Mac Volumes | Essentials, essential | 116 | L:MacFileSystem and its two back ends, DEVS:DOSDrivers/CD0, MAC0-MAC3 | cdfs/install.py |
| DiskImages | Disk Image Files: diskimage.device 52.35; needs MacDisks | Workbench, recommended | 283 | DEVS:, DEVS:DiskImage, LIBS:, C:, DEVS:DOSDrivers/IDF0, ICD0 | diskimage/install.py |
| DiskImageGui | Disk Image Window: DiskImageGUI, the window for the drives of DiskImages (devices.md "Disk image files"); needs DiskImages and the system's ReAction or ClassAct classes (its lines Files) | Workbench, optional | 85 | SYS:System/DiskImageGUI, LOCALE:Catalogs, ENVARC:DiskImage; LIBS:screennotify.library, SYS:Classes/Images/titlebar.image and png.image where the system has none | diskimage/install.py install_gui |
| MacFloppy | Mac Floppy Drive: PC and Mac disks in the Mac's own floppy drive (floppy.md "The Mac's floppy drive"); needs MacDisks | Workbench, recommended | 34 | DEVS:macfloppy.device, C:EjectFloppy, SYS:Tools/EjectFloppy, DEVS:DOSDrivers/PCFD, MACFD | macfloppy/install.py |
| HFSPlusWrite | Writing on HFS+ Volumes: the Mac's HFS+ volumes take writes; a backup of them comes first (cd-hfs.md "Writing HFS+"); needs MacDisks | Workbench, optional | 80 | L:MacFileSystem.hfspluswrite | cdfs/install.py install_hfsplus_write |
| CD32 | CD32 Disc Support: cd.device, freeanim.library, cdtest, the place for saved games (cd-hfs.md "CD32 programs") | Software, optional | 35 | DEVS:, LIBS:, C:, SYS:Nonvolatile; ENVARC:Sys/nv_location where the system has none | cd32/install.py |
| Ethernet | Ethernet: the SANA-II driver of the Mac's own port (network.md) | Connections, recommended | 17 | DEVS:Networks/macether.device | net/install.py install_driver |
| WiFi | BlueSCSI Wi-Fi: its SANA-II driver | Connections, network | 13 | DEVS:Networks/daynaport.device | net/install.py install_driver |
| SharedFolder | BlueSCSI Shared Folder: the card's shared folder as the volume shared: (cd-hfs.md) | Connections, toolbox | 21 | L:ToolboxFileSystem, DEVS:DOSDrivers/SD0 | toolboxfs/install.py |
| AmiTCP | Internet (AmiTCP): AmiTCP/IP 3.0b2; its startnet takes the connection with a link, and ends where there is no driver (network.md) | Connections, recommended | 1375 | SYS:AmiTCP, LIBS:usergroup.library, DEVS:netinfo.device; a block in S:User-Startup | net/install.py install_amitcp |
| MIDI | Mac MIDI Ports: camd.library 40.5, DEVS:Midi/macmidi | Connections, optional | 69 | LIBS:, DEVS:Midi | amiga/midi_install.py |
| Printer | ImageWriter II on the modem port | Connections, optional | 10 | DEVS:Printers/ImagewriterII, ENVARC:Sys/printer.prefs | amiga/printer_prefs.py |
| Modem | Internet by Modem: MacPPP, PPP or SLIP over a serial port with dialling (serial-midi.md "Internet by Modem"); without a TCP/IP stack it makes no connection; the password stands in SYS:Modem/Settings as plain text; Settings that are there stay | Connections, optional | 55 | SYS:Modem, DEVS:Networks/macppp.device | net/install.py install_modem |
| Serial | Serial Ports: C:MacSerial, serial.device follows the Serial preferences; SER1:, the printer port (serial-midi.md) | Connections, optional | 9 | C:, DEVS:DOSDrivers/SER1; a line in S:User-Startup | amiga/serial_install.py |
| Kermit | Kermit File Transfer: C-Kermit 5A(188) (serial-midi.md "Kermit") | Connections, optional | 278 | C:kermit | amiga/kermit_install.py |
| AHI | AHI Sound: AHI 4.18 with the driver of the Mac's sound chip (ahi.md); an ahi.device, a preferences program and settings that the system has stay as they are | Software, recommended | 209 | DEVS:AHI/macsound.audio, DEVS:AudioModes/MACSOUND; DEVS:ahi.device, SYS:Prefs/AHI, LIBS:bgui.library and ENVARC:Sys/ahi.prefs where the system has none | ahi/install.py |

All twenty go on each system of the reference CD. WHDLoad itself is not among them, and it needs no option here (cartridge.md "WHDLoad"). A CD built with `--kickstarts` has a twenty-first, Kickstart Files
(Software, recommended): the user's Kickstart and .RTB files in DEVS:Kickstarts, under the names WHDLoad looks for (kickstarts.py).

### The drawers

Extras/List names the extras, one a line, in the order they are installed in; a program takes the list from it and not
from the directory. Extras/<name> holds:

- Extra: text, ISO 8859-1, one statement a line: a word and its fields, separated by TABs. A line that starts with ";" and
  an empty line are left out.
- Files: a tree that is copied onto the system as it is, with its protection bits and dates; an empty drawer in it is made.
- Spare: files that an action takes when the system does not have its own, and the ones of Version.
- Block: the lines of the action Block.

Extra describes the extra first:

| Line | Meaning |
|---|---|
| `Title` *text* | its name for the user |
| `Text` *text* | one sentence on what it is for |
| `Group` *name* *place* | the heading it stands under in the installer, and its place among all extras there (extras.py GROUPS) |
| `Level` *level* | `essential`: always installed by the installer; `recommended`: chosen at the start; `optional`: not; `network`: recommended where the SCSI bus shows a DaynaPORT (the BlueSCSI's Wi-Fi), else optional; `toolbox`: recommended where a SCSI ID answers MODE SENSE for page $31 as a BlueSCSI with its Toolbox on, else optional |
| `Beside` *text* *name*... | it is of use only with one of these extras beside it; *text* says so in the installer for a partition that has or gets it and none of them (an Unless that applies to one of them counts as that one). It is installed all the same, and choosing it chooses none of them |
| `Size` *n* | KB it takes on an FFS volume of 512-byte blocks (data and file headers) |
| `Mark` *path* | the extra counts as installed on a system that has this file |
| `Needs` *name* | this extra has to be on the system (its Mark), or be installed in the same call |
| `With` *name* | when this one is installed, the extra *name*, which stands later in List, is put on again if the system has it (its Mark): files of both that must be of one build. MacDisks has it for HFSPlusWrite |
| `Unless` *text* *reason* | not chosen at the start on a system with this text (any case) in S:User-Startup; *reason* says why. Several lines: any of them |
| `Files` *reason* *path*... | not chosen at the start on a system that lacks one of these files (at most 6 a line); *reason* says why. Several lines: any of them |

Then its actions, carried out after the copy of Files, in their order. Paths are relative to the system's root
("Devs/Monitors/Mac"), never with a device name:

| Line | Does |
|---|---|
| `Take` *path* *kind* *source*... | *path* is made from the first *source* that the system has, else from Spare/*file name of the first source*. With *path* itself as the first source a file that the system has stays as it is, and Spare has the one that the host script writes. Kinds: `Copy` as it is; `Tool` an icon as a tool without default tool and tool types, unplaced; `Text` the same as a project for SYS:Utilities/MultiView; `Drawer` an icon unplaced; `Mount` an icon without the tool type ACTIVATE. The picture of NewIcons and OS 3.5 icons stays |
| `Version` *path* *old* *new* | Spare/*file name* takes the place of the library or class *path*; one of version *new* or above stays, one below *old* is kept as *path*.old. OS 3.9's picture.datatype (45) stays, Workbench 3.1's (40) becomes .old, as Picasso96's installer does |
| `Line` *text* | the last line of S:User-Startup, when it is not in it yet |
| `Block` *begin* *end* [*command*] | the file Block in S:User-Startup: in the place of the block between these two marks, or of one between another `;BEGIN ` and `;END ` that has *command* in it, else at the end |
| `EnvLine` *text* | a command's line in S:Startup-Sequence after the copy of ENVARC: and the Assign of ENV:, and after the EndIF of the IFs these stand in (ClassicWB); when the command is there already, nothing. Without those two lines: nothing, and the note `Not added: the line ...` |
| `Drawer` *path* *file* | makes the drawer *path*, with those it lies in, only when the system does not have *file*. CD32's place for saved games: a system whose own nv_location names another drawer gets none |

S:User-Startup and S:Startup-Sequence keep their protection bits. A new extra is an entry in extras.py's table; a new kind of
change is an action in extras.c and here.

### InstallExtras

    InstallExtras TO <volume or drawer of the system> <extra> [<extra>...] [FROM <drawer>]
    InstallExtras TO <volume or drawer of the system> LIST [FROM <drawer>]

Template `TO/A/K,EXTRAS/M,FROM/K,LIST/S`; FROM is PROGDIR:Extras when left out. It runs from a Shell (or System(), as the
installer does), needs
dos.library 37 and takes a stack of its own. No requester opens: a full or missing volume is an error in the output. The
target need not be the running system. Extras are named as in List, in any case; they are installed in List's order,
whatever the order of the arguments, so one that another needs comes first. One that a With line puts on again has its line in the
output like the others.

LIST changes nothing and writes one line per extra, twelve fields separated by TABs: name, state, KB, title, text, the name
of the one it needs, place, group, level, the names of Beside (divided by commas), the text of Beside, the reason of
`open`; what does not apply is empty. State is `installed` (Mark is there), `open` (an Unless or a Files applies: not to be chosen at
the start) or `absent`. The installer knows the extras from these lines only.

An install writes one line per extra:

    Installed: <title>
    No change: <title>                     everything was as wanted already
    Not installed: <title> (<reason>)      "<path>: <AmigaDOS error text>", or "<title> is not on the partition" for Needs

and before them `Put back: the files of a run that was interrupted` when that was so.

| Return code | Meaning |
|---|---|
| 0 | every extra is installed, or was there already |
| 10 | one or more not installed; the system is as it was before each of these, the others are in |
| 20 | nothing done: arguments, an unknown name, the system or the extras not found (the reason in the output); or `Not put back: <path>`, a file of a failed extra that could not be put back |

Each extra is made whole or not at all. Its new files are written into the drawer Extras.tmp on the target first, only
those that differ from what is there (contents, protection bits; the archive bit does not count), so a full volume or a
read error shows before anything is changed, and the target needs room for them beside the old ones. Then the drawer is
renamed Extras.new and every file changes places by Rename, the old one into the drawer; a failure is undone from its list. At the
end it is renamed Extras.old and deleted. A run that a switched-off Mac ended in the middle leaves Extras.new: the next
call for that system undoes it first; one that ended while the drawer was deleted leaves nothing to undo. Control-C ends the extra at hand as a failure (return code 10). One second run
after another changes nothing.

## Installer

Install (amiga/installer.c, `make installer`; on the CD SYS:Install/Install, started from WBStartup) partitions hard drives and puts
the systems of the CD on them, each with its own extras (called additions in the window, whose words are those of
Commodore's HDSetup and HDToolBox). The window goes page by page; Proceed, Back, Help... and Abort Install are on each,
and nothing is written before Proceed With Install on the last one.

- Install: "Install Workbench on one or more hard drives", or "Add Compatibility to a Workbench partition", one of the AmigaDOS volumes
  with S/Startup-Sequence on the hard drives (not those of the CD). The second way partitions and formats nothing and goes to
  Compatibility with that partition alone; extras that are there already are put on again.
- Hard Drives: the disks of macscsi.device units 0-6: SCSI ID, what is on it (its mounted AmigaDOS
  volumes, its Mac volumes, "Unused", or what its first blocks show; nothing is written to find out), INQUIRY name, size. Those
  marked are partitioned anew, all others are kept: never written to. At the start the first unused one is marked, else the first one.
  A disk that cannot be used stays in the list, ghosted, without a mark, with the reason beside its size: "blocks of <n> bytes, not 512",
  "smaller than 32 MB", "not readable" (no capacity, or its first 4 KB fail), "no medium", "write-protected" (TD_PROTSTATUS, or the WP bit
  of MODE SENSE(6)), "holds the running Workbench" (the disk of SYS:), "not a hard drive" (SCSI device type 7, optical memory).
- Partitions: the proposal is Commodore's, a Workbench partition with the CD's first system and Work on the rest; a further drive
  gets Work. A bar shows the drive of the selected partition: the Mac part, its partitions (number, name, size, the part in use), what is
  unused, what lies above 4 GB; a partition's right edge can be dragged, in whole MB: larger takes what is unused, then from the partition beside it, smaller leaves it unused. The list has every partition of all
  drives with a number that it keeps on all pages; the list beside it sets the Contents of the selected one: Work (empty, for data), Mac (HFS, empty, for data) or a system of
  the CD, as often as wanted. New Partition, Delete Partition, Use Entire Drive (equal parts), Name, Size. A size
  that is too small or too large is told in its line and below, and Fit Sizes corrects it: what is too much is taken from Work and Mac, then from the other partitions, from the selected one last. The mark in the list is the boot partition: it becomes
  the first one of its drive. With several drives that have a Workbench partition the page names the one that is to be the Mac's startup disk.
- Sizes: a Workbench partition gets twice its files plus 100 MB, in 10 MB steps, at least its files and extras plus 1 % plus 2 MB; Work
  and Mac at least 2 MB. What a system on the CD has already is found by InstallExtras' LIST on its partition there.
- Compatibility: on the left the Workbench partitions, "All Workbench Partitions" first when there are more; on the right the extras by
  group. A click on the mark or the space bar changes it for what is selected on the left ("some": chosen for a part of them); All, None and
  Recommended do so for all extras. The essential ones are always chosen and cannot be taken off. An extra brings the one it needs.
  At the start the essential and the recommended ones are chosen, but none whose Unless applies: Internet (AmiTCP) is not chosen
  where the partition has a stack already (AmiTCP: or Miami: in S:User-Startup), and the text names that stack.
  Ethernet, BlueSCSI Wi-Fi and Internet (AmiTCP) are three extras of their own: a mark at one changes no other, and each can be installed
  alone, also later. The text below the lists says what is missing beside the one selected: a driver without TCP/IP, AmiTCP without a driver.
- Summary: per drive what is erased and what it gets, the drives that are kept, the boot partition. Then the progress: the bar counts the
  data copied, and the list tells per partition what is done. Then the result, with Restart and Continue, which goes back to the first page.
- The layout is computed from the screen's font and the window's size (size gadget); the smallest is 640x200 with topaz 8, and a font
  that the screen has no room for gives way to topaz 8. The lists scroll: the number of drives, partitions (63 in a drive's map less the
  Mac part's) and extras (32) does not change the window. Keys: the underlined letters, cursor up and down (with Shift a page), left
  and right or Tab for the list, the space bar for the mark.
- After a system is copied, InstallExtras puts its chosen extras on it. One that fails leaves the partition installed; the
  result names it: `Not installed: <extra> (<reason>)`. After a failure of the installation itself the same choice can be tried again in the window.
- With the CD in the drive and a disk that boots, the Mac ROM starts from the default startup device, else from the one with the higher SCSI ID
  (loader.md "SCSI ID of the startup disk"): from the disk with the disk at ID 0 and the CD at ID 3 (qemu). The install
  system is then started from the Early Startup Control: Boot Options..., under Select Boot Device the first partition of the
  CD (the device after the disks' partitions), Use, Boot.
- Partitioning: the Mac part (SYS:Install/Mac Boot: driver descriptor map, partition map, driver, HFS
  boot volume with the save states' slot files (cartridge.md "Save states"), payload, as mkimage.py builds a
  boot disk: 26 MB, written 64 KB at a time) to blocks 0..; the map grown by one AOS31_FFS
  entry per partition (named after its system, or itself), sbBlkCount set to the disk. The partitions start at the first
  1 MB boundary after the Mac part, each a whole number of MB, all below 4 GB (FFS of Kickstart 3.1 uses
  32-bit byte offsets). AmigaDOS devices of the disk as it was are inhibited first.
- Mac Boot leaves out the zeros of the four slot files (all but the first block of each: 4 x 10239 blocks,
  20,969,472 bytes; mkcd.py leave_out), which the installer writes itself, so the disk is block for block
  mkimage.py's. Its block 63, the map's last, which is cleared before the map is written, holds the table of
  what is left out: 'MBRL', version 1, the blocks of the whole Mac part, the number of runs, per run its first
  block and its blocks, and in the last long the complement of the sum of the others. A file whose table is
  missing, damaged or does not make up that length is refused before anything is written: `Not installed:
  Install (Install/Mac Boot not read)`.
- A Mac volume: an Apple_HFS partition (status $B7, as the boot volume's), formatted as HFS by the port's libhfs (amiga/machfs.c:
  hfs_format, whose writes are gathered to 64 KB a command; about 1/64 of the volume is written, its two trees), name in Mac
  Roman, at most 27 characters. It can stand beside Workbench and Work on one drive. A drive with Mac volumes only does not boot:
  it gets the partition map and the Mac disk driver without the rest of the Mac part, and its volumes start at 1 MB.
- Mac OS mounts each of these volumes through the driver of the drive (loader.md "Disk driver"), and the port's boot volume "AmigaOS" with them.
- AmigaOS has a Mac volume after a restart only, since macscsi.device looks for them when the port starts; the window, the summary and
  the result say so. The first four Mac volumes (those of the drive that the Mac started from, then by SCSI ID; boot volumes of the port
  counted) are MAC0: to MAC3: (cd-hfs.md). On the Workbench partitions installed together with a Mac volume the mount entries MAC0-MAC3 get the option WRITE
  (`Control = "HFSFIRST WRITE"`), so AmigaOS writes to Mac volumes there; Add Compatibility keeps it. Elsewhere they are read only as before.
- Each Workbench or Work partition: mounted as INSTn: (MakeDosNode, AddDosNode; the DosEnvec macscsi.device uses at boot),
  formatted (dos.library Format, FFS, the partition's name), then for a Workbench partition
  `Copy <partition on the CD>: TO INSTn: ALL CLONE QUIET` (names, dates, protection bits, comments), then
  backdrop.install renamed to .backdrop where the system has one ("Install CD" above).
  The source partitions are found among the macscsi.device DOS devices by their first block (SYS:Install/
  Systems).
- Bootable: the Mac ROM loads the driver and stage 1 from the disk, and the first AmigaDOS partition
  boots (DH0:). The CD is to be removed (or the disk chosen in the Startup Disk control panel) before the
  restart; Restart in the last requester calls ColdReboot.
- Shell: `Install DISK=<ID>[,<ID>...] SYSTEMS=<list>[/<list>...] [SIZES=<list>[/<list>...]] [EXTRAS=<list>[/<list>...]] [START=<n>] [RESTART]`.
  SYSTEMS has a list per drive, divided by "/": lines of SYS:Install/Systems (1 = the first), 0 for a Work partition, M for a Mac volume. SIZES: their MB, in
  the same form. EXTRAS: lines of SYS:Install/Extras/List, those they need with them, or ALL, RECOMMENDED (the window's
  choice at the start) or NONE, also when left out; the essential ones are always installed. One list is for every Workbench partition, several, divided by "/", are for one each, in the order of
  SYSTEMS. START: the number in SYSTEMS whose partition is the boot partition; left out, the first Workbench partition of each drive.
  Example: `Install DISK=0,1 SYSTEMS=1,2,0/0 SIZES=120,160,500/900 EXTRAS=RECOMMENDED/NONE START=2`
- Shell: `Install TO=<device or volume> EXTRAS=<list> [RESTART]`: extras only, on a Workbench partition that is there. A
  volume name that several have is refused; the device name then tells them apart.
- Shell: `Install FORMAT=<SCSI ID> AS=AMIGA|MAC NAME=<name> [SIZE=<MB>] [RESTART]`: one drive partitioned anew with a single empty
  volume, Work (AMIGA) or Mac, of SIZE MB, or as large as the drive allows. Not a SCSI low-level format (FORMAT UNIT).
  Example: `Install FORMAT=1 AS=MAC NAME="Mac Data" SIZE=500`
- The Shell forms write their progress, InstallExtras' lines included. Return code 0; 10 when an extra is not installed
  (RESTART is then left out); 20 when nothing was installed.
- Failures: `Not installed: <system or partition> (<reason>)` in the window or the Shell; a size too small:
  `(Size below <n> MB)`, before anything is written. With FORMAT: `Not formatted: <name or ID> (<reason>)`. A drive that cannot be used
  is refused in every form with its reason: `Not formatted: ID 2 (blocks of 1024 bytes, not 512)`.

Times in qemu on the development host (2026-12-19; release build, the CD with four of the reference CD's systems at SCSI ID 3, an empty 2 GB disk
at ID 0, all extras, twelve then, the default sizes; nothing beside it). The installer's window is ready 11 s after the Mac startup. From
Proceed With Install to the result: all four systems on 120, 160, 300 and 300 MB 114 and 115 s (two runs; 122 s with the
installer before this one). Each alone, with the installer before this one, one run each:

| System | Partition | Files with the extras | Install | The disk alone |
|---|---|---|---|---|
| Workbench 3.1 | 120 MB | 7 MB | 20 s | Workbench 3.1 with Picasso96 |
| OS 3.9 | 160 MB | 26 MB | 26 s | the OS 3.9 desktop with Picasso96 |
| ClassicWB ADVSP | 300 MB | 97 MB | 60 s | the Scalos desktop with Picasso96 |
| ClassicWB OS 3.9 | 300 MB | 98 MB | 60 s | the ClassicWB OS 3.9 desktop with Picasso96 |

Times on a real Macintosh are not measured. With several Workbench partitions on one disk, the Workbench that runs shows the icons that the
.backdrop files of the other volumes name as well (Run, Drawers, Shell, ClearRAM, CXHandler).

Block transfers of macscsi.device and their rates: devices.md "SCSI block transfers (macscsi.device)".

### Installation on the host

`aosmac.py drive` (mkdisk.py) makes the hard drive that the installer makes, without its run on the Mac: as an image file, or on a hard drive attached to this computer
(../aos68kmac/README.md "Hard drives").

    python3 -I ../aos68kmac/aosmac.py drive --to <image or drawer> --size 2048 --ks <rom> --p96 <drawer> \
        --volume <volume image> --volume <volume image> --work --mac \
        --sizes 300,400,,100 --names=Workbench/Second --extras RECOMMENDED/ALL --start 2

- The partitions stand in the order of their numbers, any number: `--volume` a volume image (FFS or OFS), copied file by file, `--work` an empty AmigaDOS
  volume, `--mac` an empty HFS volume, `--unformatted` a partition without a volume. `--none`: no partition. None of these: Work alone.
- What a volume image holds is read from it: name, blocks in use, version.library, whether it has a startup (S/Startup-Sequence). None is refused
  for its release; what keeps one from starting with the Kickstart given is said in a line (../aos68kmac/README.md "What is read from a volume").
- `--sizes`, `--names`: an empty place has the installer's proposal ("Sizes" above; layout.py has the rules once for both tools of the host).
- `--extras`: names of extras.py, ALL, RECOMMENDED or NONE; one list for all volumes that have a startup or one for each, divided by "/". The
  essential ones are always installed, and one that needs another brings it. What is on a volume already (the extra's Mark), what its S:User-Startup starts
  (Unless) and what an extra needs of it is looked up in its files; a file that an extra makes another from (Take) and that the volume lacks is taken from another
  of the volumes given, else it is an icon of the port's own.
- `--start`: the boot partition, a volume image, which lies first on the drive; default: the first volume with a startup.
- `--replace`: an image file that exists is replaced; without it the build is refused.
- `--disk <disk> --identifier <identifier>` in place of `--to` and `--size`: the attached hard drive; `aosmac.py copy --list` shows both.
- The extras are put on by their host scripts (extras.py rows), the volumes copied file by file into partitions of their size (amivol.py repack), Work and Mac
  volumes made empty (amivol.py empty, hfswrite.py), and the mount entries of the Mac volumes take writes where the drive has a Mac partition.

The result equals the installer's in its first block, its partition map (a volume's title there is its name, the installer's that of the CD), its Mac part, and in each partition's files, contents, protection bits, drawers and
name. It differs in the dates that the Mac's clock gives and in the places of the files. On a drive with Mac volumes only there is no boot part, as with the installer.

### A system's own installer

An installer that comes with a system on its CD runs on the Mac as on an Amiga: a disk with a Workbench partition is started, the CD goes into the CD-ROM
drive (on a BlueSCSI: an image "CD3 <name>.iso") and mounts as CD0: (cdfs/install.py: macscsi.device unit 7, the first CD-ROM drive), its installer is started
with that partition as the target, and the Mac is restarted. Picasso96 2.0 and Mac.card stay in LIBS:Picasso96 and DEVS:Monitors.

A replacement of Kickstart modules from a file (DEVS:"AmigaOS ROM Update", which SetPatch puts into RAM, with a ColdReboot after
it) works, one with an exec.library too. That exec starts anew from RAM after the ColdReboot and brings its own cold start code; the
cartridge finds it among the kept modules by its code words, not by a name or a version, and patches it as it patches
Kickstart's exec before it starts (memory.md "An exec.library kept in RAM"). The log has a line
`[vecs] exec kept in RAM at $...: patched as Kickstart's`. Tried with a file 44.57 (exec.library 45.20, console 44.8, ram 44.23,
filesystem 45.13, shell 45.7, filesystem.resource 45.10) and a file 44.26 (console.device 44.6, ram-handler 44.21, filesystem 45.9).

### The stock volumes

stockadvsp.py and stock39.py make the three systems of the user's reference CD that do not come from the Workbench 3.1 disks alone, in
qemu, as test material, with the systems' own installers driven through the monitor (steps, choices and coordinates: the scripts' headers and steps):

    make all macfs floppy
    <venv>/python -I stockadvsp.py --work <dir> --adfs <the six Workbench 3.1 ADFs> --wb31-pre <stockwb31.py's pre-install image>
        --package <ClassicWB_ADVSP_v28/System.hdf>
    <venv>/python -I stock39.py --work <dir> --adfs <the six Workbench 3.1 ADFs> --wb31-pre <stockwb31.py's pre-install image>
        --cd <AmigaOS3.9_InstallCD.img> --bags <folder of the Boing Bag archives> --package <ClassicWB_OS39_v28/System.hdf>

- stock-cwb-advsp.hdf: ClassicWB ADVSP v28 set up by its own installer, upgraded to Workbench 3.1 with the six disks. The
  installer runs in the package's startup and asks for one disk after the other in DF0:, so the Mac starts from a volume with
  C:Floppy and the ADFs, which makes the package SYS: and executes its S/Startup-Sequence; a Shell on the modem port
  changes the disks. Every file is compared with the package and the six disks.
- stock-os39.hdf: OS 3.9 as its CD installs it over Workbench 3.1, 500 MB, 23.2 MB in use. No Boing Bag, nothing
  of the port: the CD filesystem the installer read CD0: with is taken off again, every file compared with
  Workbench 3.1 and the CD.
- stock-cwb-os39.hdf: ClassicWB OS 3.9 v28 set up by Install_CWB39 from OS 3.9 with the Boing Bags 1 and 2. One change:
  the package's own file "AmigaOS ROM Update.OS39" (44.26) takes the place of DEVS:"AmigaOS ROM Update" (Boing Bag
  2's 44.57), as Boing Bag 2's installer leaves it by default; either starts (test keptexec). Boing Bag 2's stays beside it as ".BB39-2".

The reference CD is made of these three and of a Workbench 3.1 from its disks, all as any other volume image:

    <venv>/python -I stockwb31.py --adfs <the six Workbench 3.1 ADFs> --wb31-pre <pre-install image>.hdf.gz --out wb31.hdf
    make RELEASE=1 cd CD_ARGS='--hdf wb31.hdf "Workbench 3.1" --hdf <stock-os39> "OS 3.9" --hdf <stock-cwb-advsp> "ClassicWB ADVSP" --hdf <stock-cwb-os39> "ClassicWB OS 3.9"'

They are kept as System.hdf in boot/release/stock-cwb-advsp, stock-os39 and stock-cwb-os39 (not in the
repository), each with NOTES.md: the sources with their sha256, every choice, every change.
