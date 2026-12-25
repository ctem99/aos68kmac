# CD-ROM, CD32 programs, Mac HFS volumes, the BlueSCSI's shared folder

CD-ROM units of macscsi.device and the CD filesystems, cd.device for CD32 programs and as a disc changer, Mac HFS partitions as
read-only volumes, the shared folder of a BlueSCSI's SD card as a volume. Index: ../README.md.

## CD-ROM

macscsi.device serves CD-ROM drives (peripheral device type 5) and mounts only the AOS31_FFS partitions
of a CD with an Apple partition map (the install CD, install.md "Install CD"); a CD filesystem mounts other
discs.

- Units: 0-6 = SCSI IDs; unit 7 = the first CD-ROM drive on the bus (lowest ID). Without a CD-ROM
  drive unit 7 opens as an empty drive, so a mounted CD0: stays empty and silent. Units 8-15: "Mac
  volumes" below; units 16-19: disk image files (drives.md).
- Removable media: 2048-byte logical blocks from READ CAPACITY; medium state from TEST UNIT READY and
  the sense data; TD_CHANGENUM, TD_CHANGESTATE, TD_PROTSTATUS (CD-ROM: write protected), TD_EJECT
  (command 23; io_Length 1 = eject, 0 = load), TD_ADDCHANGEINT/TD_REMCHANGEINT (medium checked every 2 s while a
  change interrupt is registered), HD_SCSICMD with SCSIF_AUTOSENSE for audio/TOC commands. Blocks past
  the end of a disc read as zeros (CD filesystems read ahead in 32 KB chunks).
- Filesystem: `python3 -I cdfs/install.py <hdf>` puts the filesystem handler ("Filesystem handler" below)
  on a Workbench volume image as L:MacFileSystem, with its back ends L:MacFileSystem.hfsplus and
  L:MacFileSystem.iso, and DEVS:DOSDrivers/CD0 (macscsi.device unit 7,
  Control = "LOWER", Activate = 1), mounted at every boot by the stock Startup-Sequence: ISO 9660 discs
  with Rock Ridge or Joliet names, HFS and HFS+ discs.
- `--write-hfsplus`: also L:MacFileSystem.hfspluswrite, the back end that writes on HFS+ volumes ("Writing HFS+" below);
  the extra HFSPlusWrite of install.md is the same file.
- `--amicdrom`: CD0 and MAC0-MAC3 with AmiCDROM 1.15 (Aminet disk/cdrom; ISO 9660, Rock Ridge, HFS) as
  L:cdrom-handler instead, for comparison.
- BlueSCSI v2: an image named "CD3 <name>.iso" (or .bin/.cue) on the SD card is a CD-ROM drive at ID 3;
  a folder CD3 with several images switches to the next image on eject, and on cd.device's CD_EJECT ("Disc changer" below).
- qemu: `-device scsi-cd,scsi-id=3,drive=cd0 -drive if=none,id=cd0,file=<iso>,media=cdrom,readonly=on`;
  monitor `eject -f cd0`, `change cd0 <iso> raw`.

## CD32 programs

`make cd32` builds out/cd32/cd.device, out/cd32/freeanim.library and out/cdtest; `python3 -I cd32/install.py <hdf>`
(after cdfs/install.py) puts them on a Workbench volume image as DEVS:cd.device, LIBS:freeanim.library and
C:cdtest and reports LIBS:lowlevel.library and LIBS:nonvolatile.library (both on the Workbench 3.1 disks). It also makes
the place for saved games, below.

A CD32 disc in the first CD-ROM drive at the start is the boot disk, as on the CD32: its own S:Startup-Sequence runs, with SYS:
on the disc, and nothing needs to be installed or chosen for it. To start from the hard disk with the disc in the drive: Early
Startup Control, Hard Disk Options, Boot Device "Hard Disk" (Save keeps it), or Boot Options for one start; an image
file or a system folder chosen there starts before the disc, too. Boot Device "Automatic" is the disc, when there is one, else the hard disk.

- The disc is known by what the CD32's own filesystem looks for (the trademark option 'TM' in the application use of the
  primary volume descriptor), never by its name. A CD without it, an audio disc or a data disc, starts nothing.
- drives/drives.c CdDisc makes the boot node CD0 on macscsi.device unit 7, boot priority 2 (a floppy disk in DF0: has 5, the hard disk 0).
  The handler is the boot disk's module of the filesystem handler (macfs/MacFileSystem.boot: with ISO 9660 in it, options LOWER).
- What the CD32 has in its ROM beside that comes from the same module when DOS is up (macfs/cdboot.c): cd.device and
  freeanim.library are made in memory; lowlevel.library and nonvolatile.library are opened from the Libs drawer of the volume that
  would have started without the disc, and stay, so that they come before any on the disc, as the ROM's do. Nothing else of the hard
  disk is in the disc's LIBS:, and VBR is 0 as on the CD32: a 68040.library that the disc's SetPatch found there would move it, and
  vectors a program puts into page 0 would do nothing. The display's DMA is on, as the CD32's boot animation leaves it: an
  introduction that shows its own View (cdgsxl) relies on it. Not there: the boot animation itself.
- The hard disk's volumes are mounted beside the disc; its Startup-Sequence does not run.

From a running system the disc's S:Startup-Sequence can be executed from a Shell on CD0:, or its program started directly with
the assigns that script makes.

- cd.device: the commands of devices/cd.h (CD32 cd.device V40) on macscsi.device unit 7, carried out by a
  device task. CD_READ at any byte offset (whole sectors straight into the buffer, the rest through a
  16-sector read-ahead); CD_READXL (each CDXL node filled in turn, its IntCode called with a1 = IntData and
  a2 = the node, paced at the CD_CONFIG XL speed, 75 or 150 sectors per second); CD_INFO; CD_CONFIG;
  CD_TOCLSN and CD_TOCMSF (READ TOC); CD_PLAYTRACK, CD_PLAYMSF and CD_PLAYLSN (the tracks
  read as data and mixed into the Mac's sound, or PLAY AUDIO(12) to the drive's analogue output: cartridge.md "Chip set CD32", CD Audio); CD_PAUSE; CD_QCODELSN and CD_QCODEMSF (READ SUB-CHANNEL); CD_CHANGENUM and
  CD_CHANGESTATE (macscsi.device's); CD_GETGEOMETRY; CD_GETNUMTRACKS. A drive that refuses both gets a
  timed play: the request completes after the tracks' length, and CD_QCODE reports the position from the
  elapsed time, without sound. CD_EJECT: "Disc changer" below. CD_ADDCHANGEINT: held until CD_REMCHANGEINT or AbortIO,
  its interrupt caused (exec Cause) after a disc is taken out or put in, at most 2 s later (one TD_ADDCHANGEINT
  request of macscsi.device's, kept from the first OpenDevice on). CD_ATTENUATE sets the level of
  a track mixed here, at once or over the sectors given; CD_SEARCH, CD_MOTOR and CD_SEEK are accepted without effect; CD_ADDFRAMEINT is held until removed and never called.
  `make -C cd32 CDDEBUG=1 O=../out/cd32dbg`: every command (CD_READ: the first 16) on the serial console.
  Its version is 40.23: SetPatch from 40.12 on, which many discs carry, opens cd.device and gives versions 40.0 to 40.22 an interrupt server
  that reads private fields of the CD32's own device; with 40.3 that server read a wild pointer on the first drive interrupt.
- Disc changer: CD_EJECT with io_Length 1 (door open) puts the next image of a BlueSCSI's folder CD<id> into the drive, by the
  Toolbox command SET_NEXT_CD ($D8); io_Length 0 does nothing, io_Actual is 0 (the door was closed). The facts below are
  those of BlueSCSI-v2 v2026.08.17 (src/BlueSCSI_Toolbox.cpp, src/BlueSCSI_disk.cpp); checked in qemu, not yet on a real card.
  - Only $D8 is sent, no START STOP UNIT: the card moves on by one image on an eject itself, and both would pass one over.
    The drive answers the next TEST UNIT READY with "no medium", then it has the new disc: TOC, CD_CHANGENUM, the volume on
    CD0: and the change interrupt follow as after a disc put in by hand. A play under way ends with CDERR_ABORTED.
  - "Next" is the card's own order at an eject: by name without case, the first image after the last. $D8 counts in the order of
    the folder, so the images are listed ($D7) at each change. The list has the first 32 characters of a name; images equal in
    those follow in the folder's order.
  - No command tells which image is in the drive. cd.device takes the one whose size is nearest to the disc's number of
    sectors (2048 bytes a sector for .iso, 2352 for .bin), so a change made by an eject, the card's button or a restart
    is followed. Images of one size: the one cd.device put in last, at the start the first.
  - The firmware leaves a .cue out of the list but counts it for $D8 when its name is longer than 32 characters
    (doCountFiles and get_file_from_index cut the name first). Then the disc's size after each $D8 tells whether the image was
    met, and the next index is tried: one change can take several switches of the card.
  - Nothing happens, with error 0, where the drive has no Toolbox (`EnableToolbox` in bluescsi.ini, mode page $31), where the folder
    CD<id> is missing or has one image, and with images in folders of their own (one with a .cue and several .bin files): $D7
    lists files only. An image folder of another name (`ImgDir`) is not known to the Toolbox.
  - bench/cdtest: `cdtest CHANGE n` (n changes, the disc and the interrupt after each, then one more after
    CD_REMCHANGEINT), `cdtest DRIVE` (TD_EJECT and load, without cd.device). Test cdchange.
- freeanim.library 40.1: the CD32 library a program opens to release the boot animation's memory; no
  functions.
- Saved games: a program that saves through nonvolatile.library has its data on the disk where a file names the place,
  SYS:Prefs/Env-Archive/Sys/nv_location: one line, the path of a drawer that exists. install.py writes `SYS:Nonvolatile` into it and
  makes that drawer, only where the volume has no such file, and so does InstallExtras; the library then keeps each item
  as the file Nonvolatile/<program>/<item>. To choose another place, change the line; to have none, delete the file. Where Akiko answers, an item that is in its NVRAM already
  (cartridge.md "Chip set CD32", NVRAM) goes on being saved there, and a new one goes to the disk. The Mac's own
  parameter RAM is not used: the Mac's system software has all of it.
- bench/cdtest: CD_INFO, the TOC, CD_READ of the primary volume descriptor and of 100 bytes at an odd
  offset, CD_READXL over three nodes, CD_PLAYTRACK with CD_QCODELSN, CD_PAUSE and AbortIO, on the console; PLAY and END: test cdda.
- Audio tracks: a real disc, a BlueSCSI "CD3 <name>.cue" image, or qemu's scsi-cd with `audio-tracks=<list>`
  (qemupatches/qemu-scsi-cd-audio.patch; tests/cue.py makes the list from a cue sheet).
- Discs that take over the machine: a program that reads the disc through Akiko's CD controller itself finds it with the
  chip sets AGA, the default, and CD32 (cartridge.md "Chip set CD32"). Last Ninja 3 (System 3, 1994) is one: its NINJA3, started by the
  disc's S:Startup-Sequence, writes $0 to address 4, sets SR to $2700 and loads NINJA.A with its own CD driver. The disc's
  data come from the first CD-ROM drive, as for CD0:. With OCS or ECS its screen stays black. The WHDLoad install LastNinja3CD32 runs
  the same game files (its Disk.1 and Disk.2 are the disc's NINJA.A and NINJA.B, byte for byte).
- The CD32 controller's serial protocol
  (programs that clock the pad through CIA-A PRA bit 7 and POTGO, WHDLoad CD32 installs among them) is on
  the joystick layer in layout CD32 (cart/adb.c "CD32 pad serial protocol").

## Mac volumes

macscsi.device scans the partition maps at boot: every Apple_HFS or Apple_HFSX partition with an HFS master
directory block or an HFS+ volume header, and every disk that is one bare volume, becomes a Mac partition
unit 8..15 (SCSI ID order, the boot disk first; listed on the serial console). A Mac partition unit is a
view of its disk whose block 1 is a one-entry partition map for that volume, so a handler that looks for
the first Apple_HFS entry finds each volume; it takes writes inside that volume only. cdfs/install.py
mounts units 8..11 as MAC0:..MAC3: with the filesystem handler (Control = "HFSFIRST"); units without a
volume stay empty. HFS volumes are read, and written when the mount entry has the WRITE option
(`cdfs/install.py <hdf> --write`; the installer of the install CD sets it on the Workbench partitions that it installs together with
a Mac volume, install.md "Installer"); HFS+ volumes are read, and written with the extra HFSPlusWrite ("Writing HFS+" below). A drive with blocks larger than 512 bytes gets no Mac partition unit. HFS and HFS+ CD-ROMs mount on CD0:.

## BlueSCSI shared folder

The folder that a BlueSCSI v2 shares from its SD card (`/shared`, or `ToolBoxSharedDir` of bluescsi.ini) is the volume
`shared:` on the Workbench, device SD0:. L:ToolboxFileSystem (toolboxfs/, `make toolboxfs`; install:
`python3 -I toolboxfs/install.py <hdf>`, which writes the mount entry DEVS:DOSDrivers/SD0 with it; nothing of it is in the
cartridge) sends the Toolbox commands of the card's firmware through macscsi.device (HD_SCSICMD). The firmware facts below
are those of BlueSCSI-v2 v2026.08.17, src/BlueSCSI_Toolbox.cpp; checked in qemu with qemupatches/qemu-bluescsi-toolbox.patch,
not yet on a real card.

- The Toolbox has to be on (`EnableToolbox` in bluescsi.ini). The handler looks for it at every start of the computer on SCSI
  IDs 0 to 6: mode page $31 with the BlueSCSI's text, then the capabilities ($D9/1). Any ID of the card serves the one
  folder; with more than one BlueSCSI the lowest ID is taken. Without one, SD0: is not mounted (error 218) and the handler
  leaves memory. The volume has the name of the folder's last part; a whole card shared as `/` is `BlueSCSI:`.
- Drawers need a firmware that can set the working directory (capability flag 4). With an older one the files of the
  shared folder itself are there, its drawers cannot be opened ("object name invalid").
- What works as on any disk: opening, reading at any place, copying in and out and within the folder, new drawers, several files
  open at once, notification, files up to 2 GB less 1 byte.
- Files are written from start to end straight to the card. The firmware has one open file and cannot write in the middle
  of one, so a file is kept in memory, whole, and written when it is closed, where a program seeks in a file it is
  writing, changes an existing one, or another file is read or written meanwhile. That takes as much free memory as the file
  is long; without it the request fails with error 103 (no free memory) and the file on the card is as it was. Copying within
  the folder is such a case. ACTION_FLUSH writes the files kept in memory too.
- After a write the file's size in a new listing is compared with what was sent, since the firmware does not report a failed
  sync; a read asks for one byte more than is due, since the firmware ends a failed read with status GOOD and 64 KB
  of old data. A failed read is tried once more, then it ends with a read error.
- A file that is not on the card whole when it is closed: Close() fails. C:Copy does not look at that, so a requester "Not
  saved completely" comes up, with Retry while the content is still in memory. No requester comes where a Write()
  already reported the error.
- The firmware has no command for deleting, renaming, protection bits, comments and dates. Delete ends with "object is
  protected from deletion", the others with "packet request type unknown", which Copy passes over with CLONE too. Every
  object shows no protection bits, no comment and the date 1 January 1978. Files are deleted and renamed with the SD card
  in another computer.
- The firmware does not tell how much room the card has. Info and the window's title show 1,024 MB free and nothing used, whatever the
  card holds; a card that is full ends a write with "disk is full".
- A drawer lists at most 100 objects, the first ones in the card's order. In a drawer with 100 or more no new object is made ("disk
  is full"), since it or another one would not be seen.
- Names: the listing cuts them at 32 characters, shows a character outside ASCII as "?", and leaves out names with a dot first or of 64
  and more characters. An object whose exact name is not known from that can be read but not written to, and such a drawer
  cannot be opened; where two names become equal the second gets "~2". New names: 1 to 31 ASCII characters,
  none of `" * / : < > ? \ |`, no dot or space first or last (else "object name invalid"). A path on the card has at most 63
  characters, `/shared` counted.
- The working directory is one for the whole card. The handler sets it before each command and sets it back to the
  shared folder after it. A program that uses the Toolbox at the same moment (HWProbe SCSI) can still come between; other SCSI
  commands to the card, as those of the system's own disk, cannot disturb a transfer (one command holds the bus to its end).
- Transfers are polled in macscsi.device: the fast pseudo-DMA path is chosen for READ and WRITE commands only
  (cart/scsi.c blind_cdb). In qemu a file of 1.5 MB is read in 4.7 s; on a Quadra not measured.

## Filesystem handler

L:MacFileSystem (macfs/, `make macfs`: out/macfs/MacFileSystem, 82,836 bytes, 75,440 in memory (release build), one copy for
every mount; the HFS+ and ISO 9660 back ends in load files of their own, below; "Code size" below;
docs/memory.md "MacFileSystem per mount"; loaded from the disk: nothing of it is in the cartridge; the same file is module 3 of the boot disk,
loaded before DOS for a system folder on the Mac's HFS partition (HFS is in this file, below), drives.md "System
folders") is one AmigaDOS handler for CD-ROMs and Mac volumes on macscsi.device units (and on any
device with CMD_READ and TD_GETGEOMETRY: diskimage.device's ICD0:). It is built on ported code:

| Volume | Code | Access |
|---|---|---|
| HFS | libhfs of hfsutils 3.2.6 (Robert Leslie), macfs/libhfs/, with the fixes below | read, write (option) |
| HFS+, HFSX, HFS wrapper | the NetBSD HFS+ library (sys/fs/hfs/libhfs.c, Yevgeny Binder, Dieter Baron) as hfsfuse carries it, macfs/hfsplus/; writing: macfs/hfspw.c | read, write (extra) |
| ISO 9660 | macfs/be_iso.c after FreeBSD stand/libsa/cd9660.c: Rock Ridge (NM with continuation areas, PX, TF, CL, RE, SL), the Amiga entry AS, Joliet | read |

macfs/vfs.c is the volume layer over the three (volume search, AmigaDOS paths, known objects, metadata
files), macfs/handler.c the packet side, macfs/libc.c the C library subset the ported code needs.

- Back ends loaded when used: HFS (libhfs) is in L:MacFileSystem, as MAC0 mounts the boot disk's own HFS
  partition at every start. HFS+ and ISO 9660 are load files of their own, L:MacFileSystem.hfsplus (out/macfs/
  MacFileSystem.hfsplus: be_hfsp.c and hfsplus/, 32,188 bytes, 30,228 in memory) and L:MacFileSystem.iso
  (be_iso.c, 7,792 bytes, 7,456 in memory), one hunk with RELOC32 each (macfs.ld, p96/elf2hunk.py), which
  cdfs/install.py takes from beside the handler's file (mkcd.py and aosmac.py with it). The volume search
  (vfs.c vol_mount) looks at the medium first (HFS+: the volume header's signature; ISO 9660: "CD001" at
  sector 16) and asks the server for the back end only for a volume of its type; the server LoadSegs the
  file then (handler.c be_get, on its process port, which no unit's packets use) and UnLoadSegs it at the
  end of the pass in which the last volume of that type was unmounted (be_trim), so a medium taken out
  unloads it and the next one loads it again. A file not there, or not of this handler: that volume is not
  mounted (another back end is tried, as for a hybrid disc), with a console line ("[fs]
  L:MacFileSystem.hfsplus not loaded: volume not mounted"). For HFS+ the server tries
  L:MacFileSystem.hfspluswrite first, a back end that also writes, and takes L:MacFileSystem.hfsplus where
  that file is not there (no console line) or is not of this handler (a line). What a back end takes from the core (libc.c's
  memory and copy functions, charset.c, vfs.c's reads and writes of the medium, the clock, the console) goes through a call table with a
  version (macfs/becalls.h; bemod.c the back end's side): the file starts with a JMP to its entry and
  'MFBE' at offset 8; the entry takes the table, writes its addresses into the file's own JMPs (one
  instruction per call more than within one file; the server clears the caches after it) and returns the
  back end's struct fsops; a file built for another version of the table and the shared structures answers
  0 and is unloaded. memcpy below 64 bytes, memset and memcmp are copies in the file: through the table
  the HFS+ library's calls of them made TREE 1.3 s slower (below).

- Mount entry: FileSystem = L:MacFileSystem, Device, Unit, GlobVec = -1, Control = options:

  | Option | Effect |
  |---|---|
  | WRITE | HFS volumes take writes (a write-protected medium stays read only); HFS+ volumes take them by the back end that is installed, with or without this option |
  | HFSFIRST | HFS and HFS+ are looked for before ISO 9660 (the Mac side of a hybrid disc) |
  | LOWER | plain ISO 9660 names without a lower-case letter are shown in lower case |
  | QUIET | a disk without a volume for the handler, or one that cannot be read, counts as no disk and gets no icon: for a drive that another filesystem has too (floppy.md "The Mac's floppy drive") |
  | NORR, NOJOLIET | Rock Ridge names, Joliet names not used |
  | PART=n | the n-th Apple_HFS partition of a disk opened by SCSI ID (units 0-6); 1 = the first |

- Volume search: the Apple partition map (512-byte or 2048-byte entries) or a bare volume for HFS and HFS+,
  the volume descriptors from sector 16 for ISO 9660. Names of an ISO 9660 disc: Rock Ridge when the root
  directory has NM entries; the ISO 9660 names as written when it has Amiga AS entries (Amiga mastering
  programs keep mixed-case names there); else Joliet; else ISO 9660 (without ";1"). A lock's fl_Key is the
  object's first sector there: CD programs take it to read the file by CD_READXL (Zool 2's animation player cdgsxl).
- Names are shown in ISO Latin-1: Mac Roman (HFS), decomposed UTF-16 (HFS+), UCS-2 (Joliet), UTF-8 or ISO
  Latin-1 (Rock Ridge). A character without an ISO Latin-1 code gets a look-alike or "_", "/" and ":" in a
  name become "_"; such an object is found by its shown name. Names on an HFS volume: up to 31 characters,
  every one with a Mac Roman code (else "invalid component name").
- Mac attributes: the resource fork of a file "name" is the file "name.rsrc", not listed, found when no
  object of that name exists; on a writable HFS or HFS+ volume it is written the same way, and deleting it empties
  it. Type and creator are the comment "TTTT/CCCC" of a file without a comment of its own (none for
  "????/????"); a comment of that form set on a file (Filenote) sets type and creator, so Copy ... CLONE
  carries them between two such volumes. A resource fork is copied by its own name.
- AmigaDOS attributes: protection bits and comments are kept in UAE metadata files, one "_UAEFSDB.___" per
  directory in the form WinUAE writes on a volume without file streams (fsdb.cpp): 600-byte records of
  valid (1 byte), protection bits (4 bytes, big-endian), AmigaDOS name (257), name in the directory (257),
  comment (81). A record exists only for an object whose bits are not 0, whose comment is not empty or
  whose two names differ; the file is not listed and goes with the last record. Dates are the volume's own
  modification dates (1 s), as WinUAE takes them from the host. A written file loses its archive bit. A
  metadata file on a read-only volume (a WinUAE directory on a CD or an HFS+ volume) is read as well;
  an Amiga CD's Rock Ridge AS entries give protection bits and comments. A new record starts with the bits the
  object shows, so a comment on a file locked on the Mac leaves it locked.
- Renaming an object that has such a record: a second record, under the new name, is written first, then the
  object is renamed, then the old record is cleared, each step on the medium before the next. Power that goes in
  between leaves the object with its bits and comment under either name; the record left over names nothing. On a full volume
  without room for the second record, and in a change of case alone, the one record is changed instead.
- Dates: HFS keeps local time, HFS+ keeps GMT except in the volume's creation date. For HFS+ the time zone of the Locale
  preferences is added when a date is read and subtracted when one is written. No preferences, and the preferences of the USA
  with 300 minutes to the east (locale.library's own default, with which it answers when there are none), count as "no
  zone set": GMT is shown as it is, and the zone is asked for again at the next mount and a second after the last
  access to a volume, and then holds for the mounted volumes too. Between these, a packet for an HFS+ volume asks for it as soon as
  locale.library has been given the preferences (its lb_SysPatches is then set), so the first listing after IPrefs has the right hours.
  Before that the handler does not call the library for a packet: OpenLocale waits for the lock that OpenCatalog holds while it reads
  a catalog, and the catalog can lie on a volume of this handler.
- The Mac's lock: a file or folder that is locked on an HFS+ volume (the Finder's Locked, chflags uchg or schg) shows the protection "not
  writable, not deletable", with writing installed or not; a file compressed by the Mac file system shows "not writable".
- A volume that takes no changes says why: at the first change that is refused since the mount a requester "Mac Volume" names the volume,
  the reason and what helps. The reasons (macfs/macfs.h RO_, texts in macfs/vfs.c ro_text):

  | Reason | What helps |
  |---|---|
  | its mount entry has no WRITE option (HFS) | WRITE in the Control line of the entry |
  | its disk is write protected (the device says so: TD_PROTSTATUS) | taking the protection off |
  | writing on HFS+ volumes is not installed | the extra HFSPlusWrite |
  | the extra that writes HFS+ is of another version | MacDisks and HFSPlusWrite from one CD |
  | it is locked | unlocking it on the Mac |
  | it was not unmounted cleanly (HFS+); it has faults, and it was not unmounted (HFS) | Disk First Aid or Disk Utility |
  | its journal holds unfinished changes, or is not set up yet (HFS+) | Disk First Aid or Disk Utility; a mount on the Mac |
  | its format is of an unknown version, its file numbers are used up, its volume header is damaged, its two volume headers differ, its catalog is not as expected (HFS+) | copying the files, or the check on the Mac |
  | a change could not be written | a backup and the check: the disk may be faulty or write protected |
  | there was too little free memory, a part of it could not be read | more free memory; a backup and the check |

  The requester is a process of its own (macfs/handler.c explain, ask_main), and the handler goes on serving every volume while it stands. One stands at
  a time, and none is shown for a CD, for a volume that is only read from, before Workbench's screen is there, or for a program that wants no
  requesters (pr_WindowPtr -1: Copy NOREQ, scripts of the startup; Workbench, which sets the protection of a file ".backdrop" on every volume it shows).
  Such a refusal does not count as the first. DOS shows its own requester "Volume ... is write protected" for the same change, with Retry and
  Cancel; ours opens a second later in the same corner and lies over it. A disk mounted in that second makes DOS open its own anew, which then lies on top.
  Run in qemu (2026-12-26, release build): eight of the reasons (no WRITE, not installed, another version, locked, not unmounted
  cleanly, faults, journal, a failed write), each shown once with its text read from the screen, none at a second change; another volume
  was read while each stood, and the disks not written on were unchanged to the byte.
- Packets: locks, Examine, ExNext and ExAll (from a snapshot of the directory, so deleting while listing
  loses no entry), files (read, write, seek, SetFileSize, the lock and handle conversions, ChangeMode),
  delete, rename (across directories, case changes), CreateDir, SetProtect, SetComment, SetDate, Info,
  Relabel, Flush, Inhibit, notification (StartNotify on a file or a directory), ACTION_GET_DISK_FSSM,
  ACTION_DIE (refused while a lock, a file or a notification request is open; the mount entry's unit gives
  back its change interrupt, devices and memory and ends, packets sent to it after ACTION_DIE fail with
  error 218, and the next use of the device starts it again).
  Links and record locks are not served.
- Paths: a name with a device or assign before the colon starts at the lock dos.library hands over with it (SYS:C, with
  SYS: assigned to a drawer of the CD, is that drawer's C), a name with a volume's own name at its root. A drawer
  missing in the middle of a path is "object not found" (205), as on FFS and RAM:: dos.library tries the next
  drawer of a multi-assign after that error alone (LIBS:gadgets/... in Libs, then Classes). The BlueSCSI's shared
  folder (toolboxfs) does the same. A boot floppy disk made from an installer CD's drawer (boot/media.py) needs both.
- Processes: one process and one copy of the code serve every mount entry of DosType 0x4D414300 (CD0,
  MAC0-MAC3, ICD0). The first handler dos.library starts becomes the server (macfs/handler.c
  handler_entry): before it answers its own startup packet it adds a public port "MacFileSystem" and a
  FileSystem.resource entry for the DosType (fse_PatchFlags $180: its seglist and GlobVec -1; the resource
  is made when there is none, which Kickstart 40.063 does not need: its filesysres module makes it), so
  Mount gives every later entry that seglist instead of loading a copy (3.1 source
  v40_src/workbench/c/mount/mount.c 539-570, with ForceLoad 0; Mount starts each handler before it reads
  the next entry, 1161-1162). A later process, on that seglist or on a copy loaded for an entry mounted
  before the resource entry existed or with ForceLoad, touches no static: it passes its startup packet
  to the server's port and ends; the copy is then unloaded and that DeviceNode takes the shared seglist
  (test cdfs: a ForceLoad entry). The server gives each entry a message port of its own (all on one
  signal), returned as its dn_Task (dos.library takes the startup packet's dp_Arg4 over the process's
  port: blib.c 977-991), so the process port stays free for the server's own calls; one 64 KB stack and
  one memory pool serve every entry. The server ends with its last unit, and the next start makes a new
  one. bench/fstest READ of a 24 MB file and TREE (330 objects, 26.7 MB) on CD0: (ISO 9660 with Joliet, the
  five mounts of cdfs/install.py) under qemu -icount shift=5,sleep=off, one run each (2026-12-17): READ
  74.06 s with a process per mount, 74.08 s with the server; TREE 96.40 s and 96.48 s. Packets of one entry wait while another's are served (one process: a slow medium delays the other
  volumes). What belongs to the entry (its device, volumes, locks, files, notification requests) is held
  per entry (macfs/handler.c struct unit); what is held for the whole process, and why it holds for
  several entries, is listed in handler.c "Process-wide state".
- Medium changes: the volume leaves the DOS list with its medium; while locks refer to it, its entry stays
  and its locks are valid again when the same volume (name and creation date) returns. A symbolic link of a
  Rock Ridge disc is an empty file with its target in the comment.
- Writing HFS: changes are flushed within a second of a write and by Flush, Inhibit and ShutDown; a
  flushed volume is marked unmounted (drAtrb bit 8), so a medium taken away between two writes is clean.
  The last allocation block of a volume is not used (below).
- The clean mark (macfs/be_hfs.c commit): before the first change after a flush the mark is taken off the
  medium; a flush writes the files, the B*-trees, the bitmap and the volume information without it, and then
  the volume information block alone with it. So the mark is the last write of a flush, and a volume whose
  power goes in between is left marked in use. A write cache in
  the drive is emptied before the mark is written and after it, on HFS and HFS+, by the SCSI command SYNCHRONIZE CACHE (10)
  through HD_SCSICMD. macscsi.device takes no raw command on a unit that shows one volume (from 8), so the
  handler sends it to the unit of the disk itself (0 to 6), found by the same block 2 of the volume. A
  device or a drive that does not know the command is left at that.
- A volume found marked in use is made whole when it is mounted with the WRITE option (macfs/libhfs/mend.c: what a power cut
  explains is mended from the leaves of the two trees; console line "hfs: volume was not unmounted, it was made whole and stays
  marked in use"), and is then writable. It keeps that mark through every flush and unmount, so a Mac still sees that it needs a check. A
  volume with a fault that no cut explains is left as it is and is read only until something else has repaired it (console line "hfs: volume
  was not unmounted and has faults that are not mended here, it is read only", and the fault). A volume a Mac or a check
  program has marked clean again is treated as clean at its next mount. Mounted without WRITE, nothing on it is changed.
- After a failed write (console line "hfs: write error, volume read only and left marked in use") the volume
  takes no more changes until it is mounted again, and is not marked clean. While changes are lost in this way every Flush
  answers with the write error, on HFS and HFS+.
- Power that goes while an HFS volume is written (macfs/libhfs: volume.c v_cycle, block.c rank, mend.c): changed tree nodes, bitmap and volume
  information stay in the cache and go out in cycles, each in this order: file data, into blocks that nothing on the medium names; the bitmap
  with the blocks newly used; the tree nodes, a new leaf before the one that hands records to it, a thread before its folder when it is
  made and after it when it goes, a renamed object under its new name before the old one goes, then the index from below and the header; last
  the bitmap with the blocks freed, which are given out again only from there on. A cycle ends early when a second node would split, when changes of
  opposite order meet, or when they fill the cache. So the leaves, read by their links forward, are whole at every cut, and the next
  mount with WRITE makes the rest from them. A power cut during that mending is mended by the mount after it.
  A check program sees less: fsck_hfs 540.1 makes no catalog of a plain HFS volume anew (SRebuildBTree.c), so it gives up on a cut between the
  nodes of a split, and it does not separate the two records of a rename (figures at "Cut test"). After a power cut the volume is
  mounted here with WRITE first, then checked. Run in qemu (2026-12-25): `fstest STRESS MAC1:T 7 3000` on a bare HFS disk of 40 MB leaves
  the 194 files, 30 folders and 6,023,521 bytes of fstool's round on the host, with the same manifest, and fsck_hfs -fn returns 0; two cut volumes
  (40 MB and 4 MB) were made whole at the mount, listed as on the host and written on, and -fn returns 0; one with a chain of leaves that
  runs in a circle was mounted read only, its listing ended with an error, and it was not changed by a byte. In memory the order takes up to 8 KB for each volume (the freed blocks) and 1.5 KB of the
  cache, which has 128 blocks as before; the mending takes tables for the time of the mount.
- Power that goes while an HFS+ volume is written (macfs/hfspw.c, comments at its head and at order, cat_move and
  node_out): a changed node of the catalog goes to the medium in more than one sector, and with only some of them there
  fsck_hfs gives up. So a leaf is copied into a free node first, its first sector is cleared, the others follow, and
  the first one comes last; in between the check builds the tree anew from its leaves and the copy. That needs as many
  free blocks as the catalog file has; on a fuller volume, and in the trees of extents and attributes, a node is written at once.
  After a cut `fsck_hfs -fy` can be needed twice: a folder on its way to another folder can end in lost+found, under
  its number, with all it holds. Two records of one file, which the check does not mend, can only come from a cut in the
  rename of a hard link, or of a file with extended attributes or more than eight extents in a fork; nothing is lost then either.
- Writing HFS+: the back end L:MacFileSystem.hfspluswrite (80,564 bytes, 76,496 in memory) reads and writes; it comes with the
  extra HFSPlusWrite (install.md "Extras") or `cdfs/install.py <hdf> --write-hfsplus`, and is used for every HFS+ and HFSX volume, in an
  HFS wrapper too, from the next start on. For the user:

  > Writing on HFS+ volumes is an extra, not chosen at the start. A volume with changes from AmigaOS is one that an older
  > system has written: the Mac starts its journal anew. A backup of the volume belongs before the first use. A volume that
  > was not unmounted cleanly, or whose journal still holds changes, is read only until Disk First Aid or Disk Utility has
  > checked it. Without L:MacFileSystem.hfspluswrite HFS+ volumes are read only: deleting that file, and a restart, takes writing back.

  - The file and L:MacFileSystem belong to one build. One of another build is not used (console line), and the volumes are
    read only with L:MacFileSystem.hfsplus. Installing MacDisks anew, by InstallExtras or `cdfs/install.py`, puts the writer of the same build
    on again where the system has one, and adds none where it has not.
  - Written are files with their resource forks, type and creator, folders, names, dates, and the metadata files with
    protection bits and comments, as on HFS. File data goes to the medium at once, the catalog and the counts within a second of a
    write and at Flush, Inhibit and ShutDown, the header with the mark "cleanly unmounted" last (hfspw.c, comment at its head).
  - A volume stays read only, with the console line "[fs] Not writable: <volume> (<reason>)" and the requester above, when it is locked, was not unmounted
    cleanly, has an unknown version, has used up its file numbers, has a journal with pending changes or one not set up yet, has a damaged header or
    a second header that differs from the first, or has a catalog of an unknown format. Release builds have no console lines, but the requester.
  - A volume with an empty journal is written without the journal.
  - Refused: deleting a hard link (delete protected), writing to a file compressed by the Mac file system (write
    protected), files over 2 GB.
  - Run in qemu (2026-12-25): the extra put on a system by InstallExtras, then `fstest STRESS MAC1:T 7 3000` on a bare HFS+ disk of 40 MB: 194
    files, 30 folders and 6,023,521 bytes, as in fstool's round of the same seed on the host, with the same manifest; fsck_hfs -fn returns 0; after a
    restart, and after another with the file deleted, TREE lists the same, the volume then read only. A disk not unmounted cleanly and one
    with a journal that is not empty were read, refused CreateDir and were not changed by a byte.
- libhfs fixes (found by the random operation test and macOS fsck_hfs): a record that became the first of
  a B*-tree while splitting the first node got its new node's index record in front of record 0 (keys out
  of order, the new node's records unreachable: btree.c insertx); freed nodes and the nodes of a grown tree
  file are erased ("Unused node is not erased"); filStBlk and filRStBlk stay 0 ("Reserved fields in the
  catalog record have incorrect data"); the last allocation block is not given out, because fsck_hfs
  rejects an extent that ends at the volume's last block (dfalib/SVerify2.c ChkExtRec, "Invalid extent
  entry"); a rename reserves its catalog node first and puts the old record back when the new one is not
  inserted.
- Not covered: files compressed by the Mac file system (decmpfs: an empty data fork); a
  journal with pending changes is not replayed, and one the Mac has not set up yet is left alone (a console line for each; the
  volume is read only); ISO 9660 files of several extents (the
  first extent), High Sierra, UDF, sessions after the first; raw 2352-byte CD images.
- Tests: macfs/host/fstool (`make macfs-host`: out/macfs/host-<arch>/fstool, one per host architecture) runs the volume layer and the back ends
  on a disk image of the host: `fstool <image> [-o <options>] tree|cat|check|script|stress`. bench/fstest
  does the same through dos.library on the Amiga side: STRESS (random create, write, append, SetFileSize,
  rename, delete, CreateDir, SetProtection, SetComment, SetFileDate against a model in memory, every object
  verified at the end, a manifest written), TREE (every object with CRC-32, size, protection bits, date and
  comment), READ (timing), WAIT, NOTIFY, DIE (ACTION_DIE to a device's handler). fstool is a test tool
  only: no image build (mkimage.py, mkcd.py, the install scripts, the Makefile's
  image targets) does.
- Write test: a round is a new HFS volume (hformat), some thousand random operations on it, then on the
  host fsck_hfs (the volume attached with hdiutil, not mounted), a listing by hfsutils, the manifest
  against the volume as machfs reads it (a Python HFS reader independent of libhfs: content, dates, and
  the metadata files' protection bits and comments) and against fstool. Rounds run with fstool on the
  host: 120 (3000 to 5000 operations each on volumes of 3, 4, 10 and 40 MB; the small ones run full some
  hundred times a round), every one clean. Rounds run in qemu with bench/fstest: 4 of 3000 operations on
  10 MB, 2 more of 3000 after the last change, and 5 of 4000 operations on 4 MB (500 to 660 writes into a
  full volume each), every one clean and with the same file and byte counts as the host's round of the
  same seed.
- Cut test: `fstool <image> -o WRITE -c <n> stress <dir> <seed> <operations> <bytes> <every>` lets the first n sectors
  reach the image, drops every later write and ends with 3; a flush and a manifest follow each <every> operations.
  FSTRACE=1 in the environment lists every write with the number of sectors before it, for the choice of n. Then
  fsck_hfs -fy, fsck_hfs -fn, and every file of the last flush that no later operation touched is compared. Rounds of
  600 operations, a flush after each 30:

  | Volume | Cuts | -fn returns 0 | Files of the last flush whole |
  |---|---|---|---|
  | HFS+, 40 MB, 2 rounds | 1400 | 1400 | 1400 |
  | HFS+ with a journal, 40 MB, 2 rounds | 400 | 400 | 400 |
  | HFS+, 4 MB, run full | 600 | 600 | 600 |
  | HFSX, 40 MB | 400 | 400 | 400 |
  | HFS, 40 MB, 3 rounds, after a mount with WRITE | 600 | 600 | 600 |
  | HFS, 40 MB, a flush after each 5 operations, the same | 200 | 200 | 200 |
  | HFS, 4 MB, run full, the same | 200 | 200 | 200 |
  | HFS, 40 MB, cuts at renames, the same | 100 | 100 | 100 |
  | HFS, the same 1100 cuts, fsck_hfs -fy in place of the mount | 1100 | 998 (91 %) | 997 |

  On HFS the cut volume is mounted by fstool with WRITE, which mends it (above, "Power that goes while an HFS volume is written"), and
  then only checked, with -fn. Before the order of the writes and the mending 345 of 600 (57 %) were mended by fsck_hfs -fy, and 150 of 200 (75 %)
  with a flush after each 5 operations. The checks on HFS are those of the Linux build of 540.1: 753.41.1 ends with a trap on
  the whole volumes that six rounds without a cut leave, with the writing of before the change too, and on 198 of 200 cut ones (it mended
  the other 2); the Debian build of 332.25 ends with a memory fault.
  100 more cut volumes (40 MB and 4 MB) were written again with 600 other operations before any check: -fn returned 0 on all 100, and the files
  of the first round were unchanged. 130 mendings were themselves cut, at every sector or at 12 places, and made again: -fn 0 and the
  same files in all. Every sector of the 30 renames below, 395 cuts: all whole after the mount; fsck_hfs -fy mends 288 of them, none with a
  renamed object missing. The one volume of the 1100 that the check called whole and that was not: fsck_hfs erased a new leaf that
  its neighbour named but no index node yet.

  The cuts on HFS+ lie spread over all sectors, inside catalog nodes, and between two writes. 500
  of them were checked by fsck_hfs 753.41.1, the others by the Linux build of 540.1, which aborts on one of them ("malloc():
  unaligned tcache chunk detected"); 753.41.1 mends that one. 12 of the 2800 needed `-fy` twice, and in 12 a file renamed
  within its directory had lost its protection bits and comment, because the metadata record was written after the rename.
  With the record for the new name written first, those 12 cuts and 200 more of one round (all mended by `-fy`) lose nothing.
  Every cut in 30 renames of objects with bits and comments, a flush after each, on 4 MB: on HFS+ 379 of 3403 cuts lost bits or
  a comment before and 0 of 2308 now; on HFS 217 of the 395 that the check mended and 0 of 265 now. (HFS now: below.) 600 more cuts, in the deletion of 600 files
  and in writing 200 files anew, were all mended.
  The order costs writes (40 MB, commands / sectors, before and after): copying 600 files 2263 / 10619 and 3192 / 10798,
  writing 200 files anew (write, delete, rename) 3088 / 17490 and 7962 / 30047, 200 renames 1131 / 9034 and
  4478 / 16396, deleting all 151 / 1129 and 707 / 2576. On HFS the same four: 1944 / 10268 and 3192 / 11977,
  1916 / 4816 and 1945 / 4957, 809 / 1032 and 946 / 948, 268 / 323 and 742 / 905. Copying costs HFS more than HFS+ in proportion (1.6 and
  1.4 times the commands) because each of the 300 leaves that split ends a cycle, with a write of the bitmap (581 in all) and of the header (307): in
  number it is what HFS+ takes. The time this takes on a disk is not measured.
  Before the order of the writes was changed 34 of 100 cuts inside a node could not be mended.
- Read test: images made by hdiutil (ISO 9660 with Joliet; HFS+ with a partition map, bare and journaled,
  HFSX; an HFS+ and ISO 9660 hybrid) and by xorriso (ISO 9660 level 1, Rock Ridge, Rock Ridge with
  Joliet, Joliet, a symbolic link) from one tree, every name, size and CRC-32 equal to the tree's, the
  resource fork included on HFS+; 26 disc images (AmigaOS 3.2 to 4.1, AROS, CD32
  titles, Mac OS 7.6 to 8.6 HFS discs and hybrids) read in full without an error.
- Speed against AmiCDROM 1.15 in qemu (-kernel bench, the same images, bench/fstest; two runs each):

  | Read | AmiCDROM 1.15 | Handler |
  |---|---|---|
  | ISO 9660 with Rock Ridge, a 24 MB file | 14.1 s, 12.3 s (1.7 to 2.0 MB/s) | 10.0 s, 9.4 s (2.4 to 2.6 MB/s) |
  | ISO 9660 with Rock Ridge, 323 files of 31.6 MB (TREE) | 42.8 s, 38.8 s | 16.9 s, 16.1 s |
  | HFS, a 24 MB file | 14.9 s, 13.5 s | 9.0 s, 8.7 s (2.7 MB/s) |
  | HFS, 323 files of 31.6 MB (TREE) | 48.1 s, 44.3 s | 16.5 s, 15.7 s |

  Writing HFS in qemu: 3000 random operations (5.6 MB of files left, about 30 MB written) in 220 to 290 s.
  Under -icount shift=5,sleep=off (2026-12-25; STRESS on the bare HFS disk of 40 MB): 600 operations take 25 s of guest time with the
  handler before the order of the writes and with the one that has it, 3000 operations 114 s with the latter.
- Code size (macfs/Makefile, 2026-12-11): out/macfs/macfs.elf .text 95,688 bytes; 93,848 before the server
  (one process for all mounts, handler.c handler_entry to handler_main: 1,840 bytes) (128,308 at -O2 with
  every function; measured below on the tree before the per-unit state, 127,244 -> 93,816). Functions
  and data that nothing calls or reads are left out (-ffunction-sections -fdata-sections, ld --gc-sections with
  the entry kept: macfs.ld): 110,120 bytes at -O2. Each object group is then built with -Os where the read
  timings hold, else -O2. By group after the gc, -O2 / -Os: core (start, handler, vfs, charset, libc) 38,212 /
  27,555, HFS (be_hfs, libhfs/) 37,324 / 31,428, HFS+ (be_hfsp, hfsplus/) 27,494 / 21,446, ISO 9660 (be_iso)
  7,088 / 4,890. Built: core and HFS -Os, libc.c -O2 (at -Os its byte loops cost ISO 9660 TREE 0.4 s, for
  288 bytes), HFS+ and ISO 9660 -O2. Timings: bench/fstest READ (a 24 MB file) and TREE (323 files of
  31.1 MB, the 24 MB file among them) on CD0: of the -kernel bench, three discs of one tree (ISO 9660 with
  Rock Ridge by xorriso, HFS by hfsutils, HFS+ by hdiutil makehybrid), and STRESS (600 random operations on
  a 10 MB HFS volume, seed 5), under qemu -icount shift=5,sleep=off (guest time from the instruction count:
  on the host clock, beside other qemu runs, one HFS READ took 5.0 s in one run and 31.1 s in the next), two
  runs each, in s:

  | | Before (-O2) | All -Os | Built |
  |---|---|---|---|
  | ISO 9660 with Rock Ridge, READ | 73.6, 73.5 | 73.6, 73.6 | 73.7, 73.8 |
  | ISO 9660 with Rock Ridge, TREE | 97.6, 97.6 | 98.3, 98.2 | 97.7, 97.8 |
  | HFS, READ | 73.8, 73.7 | 73.8, 73.7 | 73.8, 74.0 |
  | HFS, TREE | 97.3, 97.3 | 97.4, 97.4 | 97.3, 97.3 |
  | HFS+, READ | 73.7, 73.5 | 73.6, 73.5 | 73.5, 73.7 |
  | HFS+, TREE | 115.5, 115.4 | 119.4, 119.2 | 115.5, 115.5 |
  | HFS, STRESS | 24, 23 | 24, 24 | 23, 24 |

  READ takes the same time on the three discs: under -icount it is bound by the transfer (macscsi.device),
  not by the handler. With the gc alone (-O2) ISO 9660 TREE took 97.8 and 97.6 s; ISO 9660 at -Os added
  about 0.2 s (for 2,198 bytes), HFS+ at -Os 3.9 s. With the per-unit state (handler.c struct unit), the
  handler of the tree before and this build, two runs each beside other qemu runs (which moved a value by up
  to 0.5 s): TREE ISO 9660 97.9, 98.4 and 98.2, 98.1; HFS 97.5, 97.7 and 97.7, 98.1; HFS+ 115.6, 115.7 and
  115.7, 115.9; READ 73.6 to 74.2 in both; STRESS 24, 25 and 24, 24.
- Back ends in load files (2026-12-17): out/macfs/macfs.elf .text 60,208 bytes (95,688 before), hfsplus.elf
  29,740 (the HFS+ group's 27,494 bytes at -O2, libgcc's 64-bit division and the call table's JMPs), iso.elf
  7,436. bench/fstest READ (a 24 MB file) and TREE (330 objects, 26.7 MB) on CD0: of the -kernel bench, an
  ISO 9660 disc with Joliet and an HFS+ disc (hdiutil makehybrid -iso -joliet, -hfs) of one tree, the five
  mounts of cdfs/install.py, under qemu -icount shift=5,sleep=off, in s (the same figure in every run of a
  build, at most one 20 ms tick apart): READ 74.08 (ISO 9660) and 74.10 (HFS+) before and after; TREE ISO
  9660 96.48 before, 96.58 to 96.60 after; HFS+ 101.70 before, 101.82 to 101.84 after. Through the call table
  with a C function per call (three instructions each) HFS+ TREE took 103.02: the library calls memcpy,
  memset and memcmp about 12 million times; with those three in the file, 101.86; with the JMPs, 101.82.
  The back ends linked into the handler with the rest of this change took 101.70 and 96.48, as before: the
  0.1 s left comes with the code in a load file of its own: it stayed with the read cache's chunks aligned to
  16 bytes and with fstest's place in memory moved by a Resident command before it; the JMPs account for
  about 0.02 s of it (101.86 with three instructions per call for the calls left in the table).
