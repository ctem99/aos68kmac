# CD-ROM, CD32 programs, Mac HFS volumes, the BlueSCSI's shared folder

| Subject | Code |
|---|---|
| CD-ROM units and Mac partition units of macscsi.device | cart/scsi.c |
| cd.device, disc changer, CD audio, freeanim.library | cd32/ |
| Start of a CD32 disc | drives/drives.c CdDisc, macfs/cdboot.c |
| Filesystem handler: ISO 9660, HFS, HFS+ | macfs/ |
| Installation of the handler and of the mount entries | cdfs/install.py |
| Shared folder of a BlueSCSI's SD card as a volume | toolboxfs/ |

Index: ../README.md.

## CD-ROM

macscsi.device serves CD-ROM drives (peripheral device type 5) and mounts only the AOS31_FFS partitions of a CD with an Apple partition map
(the installer CD, install.md "Install CD"). A CD filesystem mounts other discs.

| Unit | Device |
|---|---|
| 0-6 | SCSI IDs |
| 7 | the first CD-ROM drive on the bus (lowest ID). Without a CD-ROM drive the unit opens as an empty drive, so a mounted CD0: stays empty, without a requester |
| 8-15 | Mac partitions ("Mac volumes" below) |
| 16-19 | disk image files (drives.md) |

- Removable media: 2048-byte logical blocks from READ CAPACITY; medium state from TEST UNIT READY and the sense data. Blocks past the end of a
  disc read as zeros (CD filesystems read ahead in 32 KB chunks).

  | Command | Behaviour |
  |---|---|
  | TD_CHANGENUM, TD_CHANGESTATE | state of the medium |
  | TD_PROTSTATUS | CD-ROM: write protected |
  | TD_EJECT (command 23) | io_Length 1 = eject, 0 = load |
  | TD_ADDCHANGEINT/TD_REMCHANGEINT | medium checked every 2 s while a change interrupt is registered |
  | HD_SCSICMD with SCSIF_AUTOSENSE | audio and TOC commands |

- Installation on a Workbench volume image: `python3 -I cdfs/install.py <hdf>`.

  | Installed | Contents |
  |---|---|
  | L:MacFileSystem | the filesystem handler ("Filesystem handler" below), with its back ends L:MacFileSystem.hfsplus and L:MacFileSystem.iso |
  | DEVS:DOSDrivers/CD0 | macscsi.device unit 7, Control = "LOWER", Activate = 1; mounted at every boot by the stock Startup-Sequence. ISO 9660 discs with Rock Ridge or Joliet names, HFS and HFS+ discs |

  | Option | Effect |
  |---|---|
  | `--write-hfsplus` | also L:MacFileSystem.hfspluswrite, the back end that writes on HFS+ volumes ("Writing HFS+" below); the extra HFSPlusWrite of install.md is the same file |
  | `--amicdrom` | CD0 and MAC0-MAC3 with AmiCDROM 1.15 (Aminet disk/cdrom; ISO 9660, Rock Ridge, HFS) as L:cdrom-handler instead, for comparison |

- BlueSCSI v2: an image named "CD3 <name>.iso" (or .bin/.cue) on the SD card is a CD-ROM drive at ID 3. A folder CD3 with several images
  switches to the next image on eject, and on cd.device's CD_EJECT ("Disc changer" below).
- qemu: `-device scsi-cd,scsi-id=3,drive=cd0 -drive if=none,id=cd0,file=<iso>,media=cdrom,readonly=on`;
  monitor `eject -f cd0`, `change cd0 <iso> raw`.

## CD32 programs

`make cd32` builds out/cd32/cd.device, out/cd32/freeanim.library and out/cdtest. `python3 -I cd32/install.py <hdf>` (after cdfs/install.py)
puts them on a Workbench volume image as DEVS:cd.device, LIBS:freeanim.library and C:cdtest, makes the place for saved games ("Saved games"
below), and reports LIBS:lowlevel.library and LIBS:nonvolatile.library (both on the Workbench 3.1 disks).

freeanim.library 40.1: the CD32 library that a program opens to release the memory of the boot animation; no functions.

### Start from the disc

A CD32 disc in the first CD-ROM drive at the start is the boot volume, as on the CD32: the disc's S:Startup-Sequence runs, with SYS: on the disc.
Installation or settings for it: none. Condition: exec version 39 or later (drives/drives.c dv_main).

| Start from | Setting |
|---|---|
| the disc, when there is one, else the hard drive | Hard Disk Options, Boot Device "Automatic" |
| the hard drive, with the disc in the drive | Early Startup Control, Hard Disk Options, Boot Device "Hard Disk" (Save keeps it), or Boot Options for one start |
| an image file or a system folder, before the disc | Hard Disk Options: the image as Boot Device, or System Folder |

- Identification: by what the CD32's filesystem looks for (the trademark option 'TM' in the application use of the primary volume
  descriptor), never by the name of the disc. A CD without it, an audio disc or a data disc, starts nothing.
- Boot node: CD0 on macscsi.device unit 7, made by drives/drives.c CdDisc, boot priority 2 (a floppy disk in DF0: has 5, the hard drive 0).
  Handler: the startup disk's module of the filesystem handler (macfs/MacFileSystem.boot: with ISO 9660 in it, options LOWER).
- Contents of the CD32's ROM beside the filesystem: from the same module when DOS is up (macfs/cdboot.c).

  | Part | Source |
  |---|---|
  | cd.device, freeanim.library | made in memory |
  | lowlevel.library, nonvolatile.library | opened from the Libs drawer of the volume that would have started without the disc; they stay, so that they come before any on the disc, as the ROM's do |
  | DMA of the display | on, as the CD32's boot animation leaves it: an introduction that shows a View without opening a screen (cdgsxl) relies on it |
  | boot animation | not there |

  Nothing else of the hard drive is in the disc's LIBS:, and VBR is 0 as on the CD32: a 68040.library that the disc's SetPatch found there
  would move VBR, and vectors that a program puts into page 0 would do nothing.
- The hard drive's volumes are mounted beside the disc; its Startup-Sequence does not run.
- Start from a running Workbench: the disc's S:Startup-Sequence can be executed from a Shell on CD0:, or its program started directly with the
  assigns that the script makes.

### cd.device

Commands of devices/cd.h (CD32 cd.device V40) on macscsi.device unit 7, carried out by a device task.

| Command | Function |
|---|---|
| CD_READ | at any byte offset: whole sectors straight into the buffer, the rest through a 16-sector read-ahead |
| CD_READXL | each CDXL node filled in turn, its IntCode called with a1 = IntData and a2 = the node; paced at the CD_CONFIG XL speed, 75 or 150 sectors per second |
| CD_INFO, CD_CONFIG, CD_GETGEOMETRY, CD_GETNUMTRACKS, CD_PAUSE | served |
| CD_TOCLSN, CD_TOCMSF | READ TOC |
| CD_PLAYTRACK, CD_PLAYMSF, CD_PLAYLSN | tracks read as data and mixed into the Mac's sound, or PLAY AUDIO(12) to the drive's analogue output (cartridge.md "Chip set CD32", CD Audio) |
| CD_QCODELSN, CD_QCODEMSF | READ SUB-CHANNEL |
| CD_CHANGENUM, CD_CHANGESTATE | macscsi.device's |
| CD_EJECT | "Disc changer" below |
| CD_ADDCHANGEINT | held until CD_REMCHANGEINT or AbortIO; its interrupt is caused (exec Cause) after a disc is taken out or put in, at most 2 s later (one TD_ADDCHANGEINT request of macscsi.device's, kept from the first OpenDevice on) |
| CD_ATTENUATE | sets the level of a track mixed into the Mac's sound, at once or over the sectors given |
| CD_SEARCH, CD_MOTOR, CD_SEEK | accepted without effect |
| CD_ADDFRAMEINT | held until removed, never called |

- A drive that refuses both ways of playing gets a timed play: the request completes after the tracks' length, and CD_QCODE reports the
  position from the elapsed time, without sound.
- Version 40.23: SetPatch from 40.12 on, which many discs carry, opens cd.device and gives versions 40.0 to 40.22 an interrupt server that reads
  private fields of the CD32's device. With version 40.3 that server read a wild pointer on the first drive interrupt.
- `make -C cd32 CDDEBUG=1 O=../out/cd32dbg`: every command (CD_READ: the first 16) on the serial console.
- Audio tracks: a real disc, a BlueSCSI "CD3 <name>.cue" image, or qemu's scsi-cd with `audio-tracks=<list>`
  (qemupatches/qemu-scsi-cd-audio.patch; form of the list: header of the patch).

bench/cdtest, output on the console:

| Call | Contents |
|---|---|
| cdtest | CD_INFO, the TOC, CD_READ of the primary volume descriptor and of 100 bytes at an odd offset, CD_READXL over three nodes, CD_PLAYTRACK with CD_QCODELSN, CD_PAUSE and AbortIO |
| PLAY, END | test cdda |
| `cdtest CHANGE n` | n changes, the disc and the interrupt after each, then one more after CD_REMCHANGEINT; test cdchange |
| `cdtest DRIVE` | TD_EJECT and load, without cd.device; test cdchange |

### Disc changer

CD_EJECT with io_Length 1 (door open) puts the next image of a BlueSCSI's folder CD<id> into the drive, by the Toolbox command
SET_NEXT_CD ($D8). io_Length 0 does nothing. io_Actual is 0 (the door was closed). Source of the firmware facts: BlueSCSI-v2
v2026.08.17 (src/BlueSCSI_Toolbox.cpp, src/BlueSCSI_disk.cpp). Checked in qemu; not tested on a real card.

- Only $D8 is sent, no START STOP UNIT: on an eject the card moves on by one image without $D8, and both would pass one over. The
  drive answers the next TEST UNIT READY with "no medium", then it has the new disc: TOC, CD_CHANGENUM, the volume on CD0: and the change
  interrupt follow as after a manual change of the disc. A play under way ends with CDERR_ABORTED.
- "Next" is the card's order at an eject: by name without case, the first image after the last. $D8 counts in the order of the folder, so the
  images are listed ($D7) at each change. The list has the first 32 characters of a name; images equal in those follow in the folder's order.
- No command tells which image is in the drive. cd.device takes the one whose size is nearest to the disc's number of sectors (2048 bytes a
  sector for .iso, 2352 for .bin), so a change made by an eject, the card's button or a restart is followed. Images of one size: the one that
  cd.device put in last; at the start the first.
- The firmware leaves a .cue out of the list but counts it for $D8 when its name is longer than 32 characters (doCountFiles and
  get_file_from_index cut the name first). In that case the disc's size after each $D8 tells whether the image was met, and the next index is
  tried: one change can take several switches of the card.
- No change, with error 0: the drive has no Toolbox (`EnableToolbox` in bluescsi.ini, mode page $31); the folder CD<id> is missing or has one
  image; the images are in separate folders (one with a .cue and several .bin files), as $D7 lists files only. An image folder of another
  name (`ImgDir`) is not known to the Toolbox.

### Saved games

- Place: a program that saves through nonvolatile.library has its data on the disk where a file names the place,
  SYS:Prefs/Env-Archive/Sys/nv_location: one line, the path of a drawer that exists. With `SYS:Nonvolatile` in it each item is the
  file Nonvolatile/<program>/<item>.
- Installation: install.py and InstallExtras write `SYS:Nonvolatile` into the file and make that drawer, only where the volume has no such
  file. Another place: another path in the line. No place: file deleted.
- Akiko: where Akiko answers, an item that is in its NVRAM (cartridge.md "Chip set CD32", NVRAM) goes on being saved there; a new one goes to
  the disk.
- The Mac's parameter RAM is not used: the Mac's system software has all of it.

### Discs that take over the machine

A program that reads the disc directly through Akiko's CD controller finds it with the chip sets AGA, the default, and CD32 (cartridge.md
"Chip set CD32"). The disc's data come from the first CD-ROM drive, as for CD0:.

Example: Last Ninja 3 (System 3, 1994). Its NINJA3, started by the disc's S:Startup-Sequence, writes $0 to address 4, sets SR to $2700 and
loads NINJA.A with a CD driver of the game. With OCS or ECS its screen stays black. The WHDLoad install LastNinja3CD32 runs the same game files
(its Disk.1 and Disk.2 are the disc's NINJA.A and NINJA.B, byte for byte).

Serial protocol of the CD32 controller (programs that clock the pad through CIA-A PRA bit 7 and POTGO, WHDLoad CD32 installs among them): on the
joystick layer in layout CD32 (cart/adb.c "CD32 pad serial protocol").

## Mac volumes

macscsi.device scans the partition maps at boot. Every Apple_HFS or Apple_HFSX partition with an HFS master directory block or an HFS+ volume
header, and every disk that is one bare volume, becomes a Mac partition unit 8..15 (SCSI ID order, the startup disk first; listed on the serial
console).

- Unit: a view of its disk whose block 1 is a one-entry partition map for that volume, so a handler that looks for the first Apple_HFS entry
  finds each volume. Writes are taken inside that volume only. A drive with blocks larger than 512 bytes gets no Mac partition unit.
- Mount entries: cdfs/install.py mounts units 8..11 as MAC0:..MAC3: with the filesystem handler (Control = "HFSFIRST"); units without a volume
  stay empty. HFS and HFS+ CD-ROMs mount on CD0:.

| Volume | Access |
|---|---|
| HFS | read; written when the mount entry has the WRITE option (`cdfs/install.py <hdf> --write`; set by the installer of the installer CD on the Workbench partitions that it installs together with a Mac volume, install.md "Installer") |
| HFS+ | read; written with the extra HFSPlusWrite ("Writing HFS+" below) |

## BlueSCSI shared folder

The folder that a BlueSCSI v2 shares from its SD card (`/shared`, or `ToolBoxSharedDir` of bluescsi.ini) is the volume `shared:` on the
Workbench, device SD0:. L:ToolboxFileSystem (toolboxfs/, `make toolboxfs`) sends the Toolbox commands of the card's firmware through
macscsi.device (HD_SCSICMD). Installation: `python3 -I toolboxfs/install.py <hdf>`, with the mount entry DEVS:DOSDrivers/SD0; no part of it
is in the cartridge.

Source of the firmware facts: BlueSCSI-v2 v2026.08.17, src/BlueSCSI_Toolbox.cpp. Checked in qemu with
qemupatches/qemu-bluescsi-toolbox.patch; not tested on a real card.

- Condition: Toolbox on (`EnableToolbox` in bluescsi.ini). The handler looks for it at every start of the computer on SCSI IDs 0 to 6: mode page
  $31 with the BlueSCSI's text, then the capabilities ($D9/1). Any ID of the card serves the one folder; with more than one BlueSCSI the lowest
  ID is taken. Without one, SD0: is not mounted (error 218) and the handler leaves memory.
- Volume name: the last part of the folder's path; a whole card shared as `/` is `BlueSCSI:`.
- Drawers need a firmware that can set the working directory (capability flag 4). With an older one the files of the shared folder are there and
  its drawers cannot be opened ("object name invalid").
- Served as on any disk: opening, reading at any place, copying in and out and within the folder, new drawers, several files open at once,
  notification, files up to 2 GB less 1 byte.
- Writing: files are written from start to end straight to the card. The firmware has one open file and cannot write in the middle of one. A
  file is therefore kept in memory, whole, and written when it is closed, where a program seeks in a file that it is writing, changes an
  existing one, or another file is read or written meanwhile. That takes as much free memory as the file is long. Without it the request fails
  with error 103 (no free memory) and the file on the card is unchanged. Copying within the folder is such a case. ACTION_FLUSH also writes the
  files kept in memory.
- Checks: after a write the file's size in a new listing is compared with what was sent, since the firmware does not report a failed sync. A read
  asks for one byte more than is due, since the firmware ends a failed read with status GOOD and 64 KB of old data. A failed read is
  tried once more, then it ends with a read error.
- A file that is not whole on the card when it is closed: Close() fails. C:Copy does not evaluate that, so a requester "Not saved completely"
  comes up, with Retry while the content is still in memory. No requester comes where a Write() has reported the error.
- Not in the firmware: commands for deleting, renaming, protection bits, comments and dates. Files are deleted and renamed with the SD card in
  another computer.

  | Operation | Result |
  |---|---|
  | Delete | "object is protected from deletion" |
  | the others | "packet request type unknown", which Copy passes over, also with CLONE |
  | listing | every object without protection bits and comment, with the date 1 January 1978 |

- Free space: not reported by the firmware. Info and the window's title show 1,024 MB free and nothing used, whatever the card holds. A full card
  ends a write with "disk is full".
- Size of a drawer: at most 100 objects are listed, the first ones in the card's order. In a drawer with 100 or more no new object is made ("disk
  is full"), since it or another one would not be seen.
- Names in the listing: cut at 32 characters; a character outside ASCII is shown as "?"; names with a dot first or of 64 and more characters are
  left out. An object whose exact name is not known from that can be read but not written to, and such a drawer cannot be opened. Where two
  names become equal the second gets "~2".
- New names: 1 to 31 ASCII characters, none of `" * / : < > ? \ |`, no dot or space first or last (else "object name invalid"). A path on the
  card has at most 63 characters, `/shared` counted.
- Working directory: one for the whole card. The handler sets it before each command and sets it back to the shared folder afterwards. A program
  that uses the Toolbox at the same moment (HWProbe SCSI) can come between. Other SCSI commands to the card, as those for the disk that AmigaOS
  runs from, cannot disturb a transfer (one command holds the bus to its end).
- Speed: transfers are polled in macscsi.device; the fast pseudo-DMA path is chosen for READ and WRITE commands only (cart/scsi.c blind_cdb). In
  qemu a file of 1.5 MB is read in 4.7 s; on a Quadra not measured.

## Filesystem handler

L:MacFileSystem (macfs/, `make macfs`): one AmigaDOS handler for CD-ROMs and Mac volumes on macscsi.device units, and on any device with CMD_READ
and TD_GETGEOMETRY (diskimage.device's ICD0:).

| | |
|---|---|
| File | out/macfs/MacFileSystem, 99,132 bytes, 90,548 in memory (release build); "Code size" below, memory.md "MacFileSystem per mount" |
| Copies in memory | one for every mount ("Processes" below) |
| Back ends for HFS+ and ISO 9660 | in separate load files ("Back ends loaded when used" below) |
| Loading | from the disk; no part of it is in the cartridge |
| Module 3 of the startup disk | MacFileSystem.boot, the same handler with ISO 9660 in it; loaded before DOS for a system folder on the Mac's HFS partition (drives.md "System folders") and for a CD32 disc |

| Volume | Code | Access |
|---|---|---|
| HFS | libhfs of hfsutils 3.2.6 (Robert Leslie), macfs/libhfs/, with the fixes of "libhfs fixes" below | read, write (option) |
| HFS+, HFSX, HFS wrapper | the NetBSD HFS+ library (sys/fs/hfs/libhfs.c, Yevgeny Binder, Dieter Baron) as hfsfuse carries it, macfs/hfsplus/; writing: macfs/hfspw.c | read, write (extra) |
| ISO 9660 | macfs/be_iso.c after FreeBSD stand/libsa/cd9660.c: Rock Ridge (NM with continuation areas, PX, TF, CL, RE, SL), the Amiga entry AS, Joliet | read |

| File | Function |
|---|---|
| macfs/vfs.c | volume layer over the three: volume search, AmigaDOS paths, known objects, metadata files |
| macfs/icons.c | icon files of Mac programs and documents ("Icons of Mac programs, documents and drawers" below) |
| macfs/handler.c | packets |
| macfs/libc.c | the C library subset that the ported code needs |

### Back ends loaded when used

| Back end | File | Bytes | In memory |
|---|---|---|---|
| HFS (libhfs) | in L:MacFileSystem, as MAC0 mounts the startup disk's HFS partition at every start | | |
| HFS+ (be_hfsp.c and hfsplus/) | L:MacFileSystem.hfsplus (out/macfs/MacFileSystem.hfsplus) | 32,508 | 30,532 |
| ISO 9660 (be_iso.c) | L:MacFileSystem.iso | 7,800 | 7,456 |

- Form: one hunk with RELOC32 each (macfs.ld, p96/elf2hunk.py). cdfs/install.py takes them from beside the handler's file (mkcd.py and
  wrapper.py with it).
- Loading: the volume search (vfs.c vol_mount) looks at the medium first (HFS+: the volume header's signature; ISO 9660: "CD001" at sector 16)
  and asks the server for the back end only for a volume of its type. The server LoadSegs the file then (handler.c be_get, on its process
  port, which no unit's packets use).
- Unloading: UnLoadSeg at the end of the pass in which the last volume of that type was unmounted (be_trim). A medium taken out unloads
  the file and the next one loads it again.
- A file that is not there, or not of this handler: that volume is not mounted (another back end is tried, as for a hybrid disc), with a console
  line ("[fs] L:MacFileSystem.hfsplus not loaded: volume not mounted").
- For HFS+ the server tries L:MacFileSystem.hfspluswrite first, a back end that also writes. It takes L:MacFileSystem.hfsplus where that file is
  not there (no console line) or is not of this handler (a line).
- Call table: what a back end takes from the core (libc.c's memory and copy functions, charset.c, vfs.c's reads and writes of the medium, the
  clock, the console) goes through a call table with a version (macfs/becalls.h; bemod.c the back end's side). The file starts with a JMP to its
  entry and has 'MFBE' at offset 8. The entry takes the table, writes its addresses into the file's JMPs (one instruction per call more than
  within one file; the server clears the caches afterwards) and returns the back end's struct fsops. A file built for another version of the table
  and the shared structures answers 0 and is unloaded.
- memcpy below 64 bytes, memset and memcmp are copies in the file: through the table the HFS+ library's calls of them made TREE 1.3 s slower
  ("Code size" below).

### Mount entry

FileSystem = L:MacFileSystem, Device, Unit, GlobVec = -1, Control = options:

| Option | Effect |
|---|---|
| WRITE | HFS volumes take writes (a write-protected medium stays read only); HFS+ volumes take them by the back end that is installed, with or without this option |
| HFSFIRST | HFS and HFS+ are looked for before ISO 9660 (the Mac side of a hybrid disc) |
| LOWER | plain ISO 9660 names without a lower-case letter are shown in lower case |
| NOICONS | Mac programs, documents and drawers get no icon files |
| QUIET | a disk without a volume for the handler, or one that cannot be read, counts as no disk and gets no icon: for a drive that another filesystem has too (floppy.md "The Mac's floppy drive") |
| NORR, NOJOLIET | Rock Ridge names, Joliet names not used |
| PART=n | the n-th Apple_HFS partition of a disk opened by SCSI ID (units 0-6); 1 = the first |

A Device with a path in it is an image file (macfs/filedev.c), a bare volume or a disk with a partition map, read and written through its filesystem:

| Subject | Behaviour |
|---|---|
| Example | macprog/DOC0: `Device = "SYS:Macintosh/Documents"`, `Control = "HFSFIRST WRITE"`, the volume Documents of the Mac programs |
| Path | absolute, up to 50 characters; Unit and Flags are not used |
| File absent, or open elsewhere for writing alone | an empty drive |
| Lock | the file is open for the handler alone while its disk is in the drive; Inhibit(drive, TRUE) takes the disk out and closes the file, Inhibit(drive, FALSE) looks for it again |
| Journal, the file's name with ".journal" (macprog/journal.h) | blocks that a stop kept from their places are written there before the first read |
| File on a volume of this handler | refused: empty drive |

### Volumes and names

- Volume search: the Apple partition map (512-byte or 2048-byte entries) or a bare volume for HFS and HFS+; the volume descriptors from sector 16
  for ISO 9660.
- Names of an ISO 9660 disc, the first that applies: Rock Ridge when the root directory has NM entries; the ISO 9660 names as written when it has
  Amiga AS entries (Amiga mastering programs keep mixed-case names there); Joliet; ISO 9660 (without ";1").
- fl_Key of a lock on an ISO 9660 disc: the first sector of the object. CD programs take it to read the file by CD_READXL (Zool 2's animation
  player cdgsxl).
- Characters: names are shown in ISO Latin-1, from Mac Roman (HFS), decomposed UTF-16 (HFS+), UCS-2 (Joliet), UTF-8 or ISO Latin-1 (Rock Ridge).
  A character without an ISO Latin-1 code gets a look-alike or "_"; "/" and ":" in a name become "_". Such an object is found by its shown name.
- Names on an HFS volume: up to 31 characters, every one with a Mac Roman code (else "invalid component name").
- Medium changes: the volume leaves the DOS list with its medium. While locks refer to it, its entry stays, and its locks are valid again when the
  same volume (name and creation date) returns.
- A symbolic link of a Rock Ridge disc is an empty file with its target in the comment.

### Attributes and dates

- Resource fork: the resource fork of a file "name" is the file "name.rsrc", not listed, found when no object of that name exists. On a
  writable HFS or HFS+ volume it is written the same way, and deleting it empties it. A resource fork is copied by its name.
- Type and creator: the comment "TTTT/CCCC" of a file without an AmigaDOS comment (none for "????/????"). A comment of that form set on a file
  (Filenote) sets type and creator, so Copy ... CLONE carries them between two such volumes.
- Protection bits and comments: kept in UAE metadata files, one "_UAEFSDB.___" per directory in the form WinUAE writes on a volume without file
  streams (fsdb.cpp).

  | Field of a 600-byte record | Bytes |
  |---|---|
  | valid | 1 |
  | protection bits, big-endian | 4 |
  | AmigaDOS name | 257 |
  | name in the directory | 257 |
  | comment | 81 |

  A record exists only for an object whose bits are not 0, whose comment is not empty or whose two names differ. The file is not listed and goes
  with the last record. A written file loses its archive bit. A metadata file on a read-only volume (a WinUAE directory on a CD or an HFS+ volume)
  is also read; an Amiga CD's Rock Ridge AS entries give protection bits and comments. A new record starts with the bits that the object
  shows, so a comment on a file locked on the Mac leaves it locked.
- Renaming an object that has such a record: a second record, under the new name, is written first, then the object is renamed, then the old
  record is cleared, each step on the medium before the next. A power cut in between leaves the object with its bits and comment under either
  name; the record left over names nothing. On a full volume without room for the second record, and in a change of case alone, the one record is
  changed instead.
- Dates: the volume's modification dates (1 s), as WinUAE takes them from the host. HFS keeps local time; HFS+ keeps GMT except in the volume's
  creation date. For HFS+ the time zone of the Locale preferences is added when a date is read and subtracted when one is written.
- No time zone set: no preferences, and the preferences of the USA with 300 minutes to the east (locale.library's default, with which it answers
  when there are none). GMT is then shown unchanged. The zone is asked for again at the next mount and a second after the last access to a
  volume, and then holds also for the mounted volumes. Between these, a packet for an HFS+ volume asks for it as soon as locale.library has been
  given the preferences (its lb_SysPatches is then set), so the first listing after IPrefs has the right hours. Before that the handler does not
  call the library for a packet: OpenLocale waits for the lock that OpenCatalog holds while it reads a catalog, and the catalog can lie on a
  volume of this handler.
- The Mac's lock: a file or folder that is locked on an HFS+ volume (the Finder's Locked, chflags uchg or schg) shows the protection "not writable,
  not deletable", with writing installed or not. A file compressed by the Mac file system shows "not writable".

### Icons of Mac programs, documents and drawers

On an HFS or HFS+ volume "name.info" is found and listed for each drawer, and each file with a type and a creator (not "????"), that is not invisible, where no object of
that name exists. The volume is not written for it. Code: macfs/icons.c; name and listing: macfs/vfs.c lookup_icon, list_icons.

| Element of a file's icon | Content |
|---|---|
| Kind | project, default tool C:OpenMacProgram, stack 65,536, no position |
| Tool type | MACFILE=<path of the file>: a copied icon still names the original |
| Picture, first part | the black and white icon in two planes: pen 1 black, pen 2 white |
| Picture, second part | IFF FORM ICON in the Mac's colours, read by icon.library from version 44 on |
| Size | 2,560 bytes for every file, so that a listing reads no resource |

| Source of the picture, the first that is there | Condition |
|---|---|
| icon family -16455 of the file | Finder flag hasCustomIcon |
| family that the file's bundle (BNDL, FREF) gives its type | a program, or Finder flag hasBundle |
| family that its program's bundle gives its type | a document; the program: the application of that creator on the volume with the most recent creation date |
| a sheet or a diamond of the port's | none of these |

| Drawer | Icon file |
|---|---|
| Finder flag hasCustomIcon | the family -16455 of the invisible file "Icon\r" in it, in the form above, as a drawer's icon with a window of 400 x 100 |
| any other | the running system's: ENV:sys/def_drawer.info as it is, without its position; where there is none, the picture of icon.library's GetDefDiskObject |
| no icon | in a drawer that holds icon files of its own, a drawer that no Mac's Finder has placed (flag hasBeenInited clear): C, S, Libs of an Amiga system on a Mac volume |

- The system's drawer icon is read by a process of its own (macfs/handler.c drawer_main), at the first listing with a drawer and again at a listing more than 5 s after that. The packets that
  need it wait; all others are served.
- C:OpenMacProgram: the extra Macintosh Software Support (macintosh-software.md). Without it cdfs/install.py puts a program there that names the extra as not installed (macprog/missing.c).
- Family: ICN# with its mask; colours from icl8, else icl4. Compressed resources ('dcmp'): method 3 is read, another counts as not there.
- Programs of a volume: read from the catalog file as a whole when the first document's icon is opened, once for each mount.
- An icon file that is written, copied or renamed to the name takes the place of the made one; deleted, the made one is back. Deleting the made one, its date, comment and
  protection have no effect and give no error. It stands before its file in a listing, so that Delete ALL and Workbench's Delete find both. Renaming it is refused (error 212); it follows its file's name.
- Names of more than 25 characters: icon.library before version 44 opens no icon for them (3.1 source kickstart/icon/entry.c 43). With such a library in memory the icon stands under the
  first 25 characters, a second one alike with "~2" at its end. The file is found by that name too; a lock on it gives its own name. In a window with all files shown the file then
  stands beside its icon.
- Names of more than 102 characters get no icon.

Time under qemu -icount shift=5,sleep=off, AOS_DISK_NS=30000, 2026-12-29, a drawer listed by ExNext, then each icon read by GetDiskObject (icon.library 40):

| Drawer | Listed before | Listed with icons | Icons read |
|---|---|---|---|
| HFS, 60 documents | 20 ms | 31 ms | 256 ms (4.3 each) |
| HFS+, 60 documents | 62 ms | 78 ms | 256 ms (4.3 each) |
| HFS, 8 programs and documents, 3 drawers (Utilities of a system CD) | 6 ms | 11 ms | 58 ms (5.3 each) |
| HFS, 1,000 documents | 303 ms | 504 ms | 4.4 s (4.4 each) |
| HFS+, 1,000 documents | 3.6 s | 3.8 s | 4.4 s (4.4 each) |
| for comparison: FFS, 16 icon files on the disk (SYS:Prefs) | 6 ms | 6 ms | 38 ms (2.4 each) |

- What a listing read of the files and drawers with icons is kept (macfs/icons.c struct seen), so no icon is searched in the catalog again: 49,176 bytes for the 1,000 documents. It goes with the
  last lock on the drawer, with the next drawer listed and with any change on the volume.
- Documents of one program and type share one finished picture (24 are kept, 2,112 bytes each).
- The first document's icon takes the reading of the catalog in addition: about 35 ms for the 1,000 objects of a system CD.

### Names of Mac programs in the Shell

macprog/hook.c, out/macprog/MacProgramNames (`make macprog`), run once from the startup: LoadSeg of dos.library is led through it by exec's SetFunction. A second start changes nothing.

| Step | Data |
|---|---|
| The Shell's tests of a typed name | the file is there, no drawer, bit s not set, bit e set (3.1 source kickstart/shell/shell.c testscript). A Mac program shows rwed and passes |
| LoadSeg | fails: no Amiga program |
| MacProgramNames, after that failure alone | a file with the comment "APPL/CCCC" and a resource fork, or a MacBinary file of type APPL: a segment that runs `C:OpenMacProgram "<whole path>" <rest of the line>` |
| Current drawer, search path, quotes, redirection | as for any command |
| A process without a Shell | LoadSeg's own answer |

A plain copy of a Mac program on an Amiga volume has lost its resource fork and is refused as before. `OpenMacProgram COPY <file> <to>` (macprog/copy.c) writes a MacBinary II file with both
forks, type and creator; its name opens the program like the original's.

### Volumes that take no changes

At the first change refused since the mount a requester "Macintosh Volume" names the volume, the reason and the remedy. Reasons: macfs/macfs.h RO_;
texts: macfs/vfs.c ro_text.

| Reason | Remedy |
|---|---|
| no WRITE option in its mount entry (HFS) | WRITE in the Control line of the entry, from the next start on |
| disk write protected (the device reports it: TD_PROTSTATUS) | protection taken off |
| writing on HFS+ volumes not installed | the extra HFSPlusWrite, from the next start on |
| the extra that writes HFS+ is of another version | MacDisks and HFSPlusWrite from one CD |
| volume locked | unlocking on the Mac |
| not unmounted cleanly (HFS+); faults in the volume, not unmounted (HFS) | Disk First Aid or Disk Utility |
| unfinished changes in its journal (HFS+) | Disk First Aid or Disk Utility |
| its journal is not set up (HFS+) | a mount on the Mac |
| unknown version of its format (HFS+) | none; its files can be read and copied |
| its file numbers are used up (HFS+) | its files copied to a new volume |
| its volume header is damaged, its two volume headers differ, unknown format of its catalog (HFS+) | Disk First Aid or Disk Utility |
| a change could not be written | a backup, then Disk First Aid or Disk Utility: the disk may be faulty or write protected |
| not enough free memory | more free memory, from the next start on |
| a part of it could not be read | a backup, then Disk First Aid or Disk Utility: the disk may be faulty or write protected |

- The requester is a separate process (macfs/handler.c explain, ask_main); the handler goes on serving every volume while it stands. One stands
  at a time.
- No requester: for a CD; for a volume that is only read from; before Workbench's screen is there; for a program that wants no requesters
  (pr_WindowPtr -1: Copy NOREQ, scripts of the startup; Workbench, which sets the protection of a file ".backdrop" on every volume it shows). Such
  a refusal does not count as the first.
- DOS shows the requester "Volume ... is write protected" for the same change, with Retry and Cancel. The requester "Macintosh Volume" opens a second
  later in the same corner and lies over it. A disk mounted in that second makes DOS open its requester anew, which then lies on top.
- Run in qemu (2026-12-26, release build): eight of the reasons (no WRITE, not installed, another version, locked, not unmounted cleanly, faults,
  journal, a failed write), each shown once with its text read from the screen, none at a second change. Another volume was read while each stood,
  and the disks not written on were unchanged to the byte.

### Packets and paths

| Packets | Extent |
|---|---|
| Locks, Examine, ExNext, ExAll | listing from a snapshot of the directory, so deleting while listing loses no entry |
| Files | read, write, seek, SetFileSize, the lock and handle conversions, ChangeMode |
| Objects | delete, rename (across directories, case changes), CreateDir, SetProtect, SetComment, SetDate |
| Volume | Info, Relabel, Flush, Inhibit, ACTION_GET_DISK_FSSM |
| Notification | StartNotify on a file or a directory |
| ACTION_DIE | refused while a lock, a file or a notification request is open. The mount entry's unit gives back its change interrupt, devices and memory and ends; packets sent to it after ACTION_DIE fail with error 218; the next use of the device starts it again |
| Links, record locks | not served |

- Paths: a name with a device or assign before the colon starts at the lock that dos.library hands over with it (SYS:C, with SYS: assigned to a
  drawer of the CD, is that drawer's C); a name with the name of a volume starts at the root of that volume.
- A drawer missing in the middle of a path is "object not found" (205), as on FFS and RAM:. dos.library tries the next drawer of a multi-assign
  after that error alone (LIBS:gadgets/... in Libs, then Classes). The BlueSCSI's shared folder (toolboxfs) does the same. A boot floppy disk
  made from an installer CD's drawer (boot/media.py) needs both.

### Processes

One process and one copy of the code serve every mount entry of DosType 0x4D414300 (CD0, MAC0-MAC3, ICD0).

- Server: the first handler that dos.library starts (macfs/handler.c handler_entry). Before it answers its startup packet it adds a public
  port "MacFileSystem" and a FileSystem.resource entry for the DosType (fse_PatchFlags $180: its seglist and GlobVec -1). The resource is made
  when there is none, which Kickstart 40.063 does not need: its filesysres module makes it. Mount then gives every later entry that seglist
  instead of loading a copy (3.1 source v40_src/workbench/c/mount/mount.c 539-570, with ForceLoad 0; Mount starts each handler before it reads the
  next entry, 1161-1162).
- Later process, on that seglist or on a copy loaded for an entry mounted before the resource entry existed or with ForceLoad: it touches no
  static, passes its startup packet to the server's port and ends. The copy is then unloaded and that DeviceNode takes the shared seglist
  (test cdfs: a ForceLoad entry).
- Ports: the server gives each entry a separate message port (all on one signal), returned as its dn_Task (dos.library takes the startup
  packet's dp_Arg4 over the process's port: blib.c 977-991), so the process port stays free for the server's calls.
- Memory: one 64 KB stack and one memory pool serve every entry.
- End: the server ends with its last unit, and the next start makes a new one.
- Order: packets of one entry wait while another's are served (one process: a slow medium delays the other volumes).
- State: what belongs to the entry (its device, volumes, locks, files, notification requests) is held per entry (macfs/handler.c struct unit).
  What is held for the whole process, and why it holds for several entries: handler.c "Process-wide state".

bench/fstest on CD0: (ISO 9660 with Joliet, the five mounts of cdfs/install.py) under qemu -icount shift=5,sleep=off, one run each (2026-12-17):

| Measurement | A process per mount | Server |
|---|---|---|
| READ, a 24 MB file | 74.06 s | 74.08 s |
| TREE, 330 objects, 26.7 MB | 96.40 s | 96.48 s |

### Writing HFS

- Flush: changes are flushed within a second of a write and by Flush, Inhibit and ShutDown. A flushed volume is marked unmounted (drAtrb bit
  8), so a medium taken away between two writes is clean. The last allocation block of a volume is not used ("libhfs fixes" below).
- Clean mark (macfs/be_hfs.c commit): before the first change after a flush the mark is taken off the medium. A flush writes the files, the
  B*-trees, the bitmap and the volume information without it, and then the volume information block alone with it. The mark is thus the last write
  of a flush, and a volume whose power goes in between is left marked in use.
- Write cache of the drive: emptied before the mark is written and after it, on HFS and HFS+, by the SCSI command SYNCHRONIZE CACHE (10) through
  HD_SCSICMD. macscsi.device takes no raw command on a unit that shows one volume (from 8), so the handler sends it to the unit of the whole disk
  (0 to 6), found by the same block 2 of the volume. With a
  device or a drive that does not know the command the mark is written without it.
- After a failed write (console line "hfs: write error, volume read only and left marked in use") the volume takes no more changes until it is
  mounted again, and is not marked clean. While changes are lost in this way every Flush answers with the write error, on HFS and HFS+.

### A volume found marked in use

- Mounted with the WRITE option: the volume is made whole (macfs/libhfs/mend.c: what a power cut explains is mended from the leaves of the two
  trees; console line "hfs: volume was not unmounted, it was made whole and stays marked in use") and is then writable. It keeps that mark
  through every flush and unmount, so a Mac still sees that it needs a check.
- Mounted with the WRITE option, with a fault that no cut explains: left unchanged, and read only until something else has repaired it (console line
  "hfs: volume was not unmounted and has faults that are not mended here, it is read only", and the fault).
- Marked clean again by a Mac or a check program: treated as clean at the next mount.
- Mounted without WRITE: nothing on it is changed.

### Power cut while HFS is written

Code: macfs/libhfs: volume.c v_cycle, block.c rank, mend.c. Changed tree nodes and the bitmap stay in the cache and go out in cycles. The volume
information block is no part of a cycle: it is written after one, by the flush or when a tree file grows. Order in each cycle:

| Step | Written |
|---|---|
| 1 | file data, into blocks that nothing on the medium names |
| 2 | the bitmap with the blocks newly used |
| 3 | the nodes of the extents tree, then those of the catalog; in each tree a new leaf before the one that hands records to it; a thread before its folder when it is made and after it when it goes; a renamed object under its new name before the old one goes |
| 3, in each tree after its leaves | the index from below, then the header (at a flush, and in a cycle in which a node was split or freed or got another first key) |
| 4 | last, the bitmap with the blocks freed, which are given out again only from there on |

A cycle ends early when a second node would split, when changes of opposite order meet, or when they fill the cache. The leaves, read by their
links forward, are therefore whole at every cut, and the next mount with WRITE makes the rest from them. A power cut during that mending is mended
by the mount after it.

- Check programs see less: fsck_hfs 540.1 makes no catalog of a plain HFS volume anew (SRebuildBTree.c), so it gives up on a cut between the nodes
  of a split, and it does not separate the two records of a rename (figures: "Cut test" below). After a power cut the volume is to be mounted
  here with WRITE first, then checked.
- Memory that the order takes: up to 8 KB for each volume (the freed blocks) and 1.5 KB of the cache, which has 128 blocks as before. The
  mending takes tables for the time of the mount.
- Run in qemu (2026-12-25): `fstest STRESS MAC1:T 7 3000` on a bare HFS disk of 40 MB leaves the 194 files, 30 folders and 6,023,521 bytes of
  fstool's round on the host, with the same manifest, and fsck_hfs -fn returns 0. Two cut volumes (40 MB and 4 MB) were made whole at the mount,
  listed as on the host and written on, and -fn returns 0. One with a chain of leaves that runs in a circle was mounted read only, its listing
  ended with an error, and it was not changed by a byte.

### Power cut while HFS+ is written

Code: macfs/hfspw.c, comments at its head and at order, cat_move and node_out. A changed node of the catalog goes to the medium in more than one
sector, and with only some of them there fsck_hfs gives up. A leaf is therefore copied into a free node first, its first sector is cleared, the
others follow, and the first one comes last; in between the check builds the tree anew from its leaves and the copy. That needs as many free
blocks as the catalog file has. On a fuller volume, and in the trees of extents and attributes, a node is written at once.

After a cut `fsck_hfs -fy` can be needed twice: a folder on its way to another folder can end in lost+found, under its number, with all it
holds. Two records of one file, which the check does not mend, can only come from a cut in the rename of a hard link, or of a file with
extended attributes or more than eight extents in a fork; nothing is lost then either.

### Writing HFS+

Back end: L:MacFileSystem.hfspluswrite (80,564 bytes, 76,496 in memory), reads and writes. Installation: the extra HFSPlusWrite (install.md
"Extras"; not chosen at the start) or `cdfs/install.py <hdf> --write-hfsplus`. Used for every HFS+ and HFSX volume, also in an HFS wrapper, from
the next start on.

- Before the first use a backup of the volume is to be made.
- Journal: a volume with an empty journal is written without the journal. To the Mac a volume with changes from AmigaOS is one that an older
  system has written: the Mac starts its journal anew.
- Removal: with L:MacFileSystem.hfspluswrite deleted, HFS+ volumes are read only from the next start on.
- Build: the file and L:MacFileSystem belong to one build. One of another build is not used (console line), and the volumes are read only with
  L:MacFileSystem.hfsplus. A new installation of MacDisks, by InstallExtras or `cdfs/install.py`, replaces an installed writer by that of the
  same build, and adds none where there is none.
- Written: files with their resource forks, type and creator, folders, names, dates, and the metadata files with protection bits and comments, as
  on HFS.
- Order: before the first write the header without the mark "cleanly unmounted"; file data goes to the medium at once; the catalog and the counts
  within a second of a write and at Flush, Inhibit and ShutDown; the header with the mark last (hfspw.c, comment at its head).
- Read only: a volume that is locked, was not unmounted cleanly, has an unknown version, has used up its file numbers, has a journal with pending
  changes or one not set up, has a damaged header or a second header that differs from the first, or has a catalog of an unknown format.
  Console line "[fs] Not writable: <volume> (<reason>)", and the requester of "Volumes that take no changes" above. Release builds have no console
  lines, but the requester. A volume that was not unmounted cleanly, or whose journal holds changes, stays read only until Disk First Aid or Disk
  Utility has checked it.
- Refused: deleting a hard link (delete protected), writing to a file compressed by the Mac file system (write protected), files over 2 GB.
- Run in qemu (2026-12-25): the extra installed by InstallExtras, then `fstest STRESS MAC1:T 7 3000` on a bare HFS+ disk of 40 MB:
  194 files, 30 folders and 6,023,521 bytes, as in fstool's round of the same seed on the host, with the same manifest; fsck_hfs -fn returns 0.
  After a restart, and after another with the file deleted, TREE lists the same, the volume then read only. A disk not unmounted cleanly and one
  with a journal that is not empty were read, refused CreateDir and were not changed by a byte.

### libhfs fixes

Found by the random operation test and macOS fsck_hfs:

- B*-tree insertion (btree.c insertx): a record that became the first of a B*-tree while splitting the first node got its new node's index
  record in front of record 0 (keys out of order, the new node's records unreachable).
- Freed nodes and the nodes of a grown tree file are erased ("Unused node is not erased").
- filStBlk and filRStBlk stay 0 ("Reserved fields in the catalog record have incorrect data").
- The last allocation block is not given out, because fsck_hfs rejects an extent that ends at the volume's last block (dfalib/SVerify2.c
  ChkExtRec, "Invalid extent entry").
- A rename reserves its catalog node first and puts the old record back when the new one is not inserted.

### Not covered

- Files compressed by the Mac file system (decmpfs): shown with an empty data fork.
- Journal: one with pending changes is not replayed, and one that the Mac has not set up is left alone (a console line for each; the volume is
  read only).
- ISO 9660 files of several extents: the first extent only. High Sierra, UDF, sessions after the first.
- Raw 2352-byte CD images.

### Test programs

macfs/host/fstool (`make macfs-host`: out/macfs/host-<arch>/fstool, one per host architecture) runs the volume layer and the back ends on a disk
image of the host: `fstool <image> [-o <options>] tree|cat|check|script|stress`. It is a test tool only: no image build (mkimage.py, mkcd.py, the
install scripts, the Makefile's image targets) uses it. bench/fstest does the same through dos.library on the Amiga side:

| Command | Function |
|---|---|
| STRESS | random create, write, append, SetFileSize, rename, delete, CreateDir, SetProtection, SetComment, SetFileDate against a model in memory; every object verified at the end, a manifest written |
| TREE | every object with CRC-32, size, protection bits, date and comment |
| READ | timing |
| WAIT | waits until a path can be locked (a volume after a disc change) |
| NOTIFY | StartNotify with a signal on a file and on its directory |
| DIE | ACTION_DIE to a device's handler |

Read test: every name, size and CRC-32 equal to the tree's, the resource fork included on HFS+.

| Images | Made by |
|---|---|
| ISO 9660 with Joliet; HFS+ with a partition map, bare and journaled, HFSX; an HFS+ and ISO 9660 hybrid | hdiutil, from one tree |
| ISO 9660 level 1, Rock Ridge, Rock Ridge with Joliet, Joliet, a symbolic link | xorriso, from the same tree |

26 disc images (AmigaOS 3.2 to 4.1, AROS, CD32 titles, Mac OS 7.6 to 8.6 HFS discs and hybrids) were read in full without an error.

Write test: a round is a new HFS volume (hformat), some thousand random operations on it, then on the host fsck_hfs (the volume attached with
hdiutil, not mounted), a listing by hfsutils, and the manifest against the volume as machfs reads it (a Python HFS reader independent of libhfs:
content, dates, and the metadata files' protection bits and comments) and against fstool.

| Rounds | Operations, volume | Result |
|---|---|---|
| 120 with fstool on the host | 3000 to 5000 each on volumes of 3, 4, 10 and 40 MB; the small ones run full some hundred times a round | every one clean |
| 4 in qemu with bench/fstest | 3000 on 10 MB | every one clean, with the same file and byte counts as the host's round of the same seed |
| 2 more in qemu after the last change | 3000 | the same |
| 5 in qemu | 4000 on 4 MB (500 to 660 writes into a full volume each) | the same |

### Cut test

`fstool <image> -o WRITE -c <n> stress <dir> <seed> <operations> <bytes> <every>` lets the first n sectors reach the image, drops every later write
and ends with 3; a flush and a manifest follow each <every> operations. FSTRACE=1 in the environment lists every write with the number of sectors
before it, for the choice of n. Then fsck_hfs -fy and fsck_hfs -fn run, and every file of the last flush that no later operation touched is
compared. Rounds of 600 operations, a flush after each 30:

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

HFS:

- The cut volume is mounted by fstool with WRITE, which mends it ("Power cut while HFS is written" above), and is then only checked, with -fn.
- Before the order of the writes and the mending, fsck_hfs -fy mended 345 of 600 (57 %), and 150 of 200 (75 %) with a flush after each 5
  operations.
- Check program: the Linux build of 540.1. 753.41.1 ends with a trap on the whole volumes that six rounds without a cut leave, also with the
  writing of before the change, and on 198 of 200 cut ones (it mended the other 2). The Debian build of 332.25 ends with a memory fault.
- 100 more cut volumes (40 MB and 4 MB) were written again with 600 other operations before any check: -fn returned 0 on all 100, and the files of
  the first round were unchanged.
- 130 mendings were cut in turn, at every sector or at 12 places, and made again: -fn 0 and the same files in all.
- Every sector of the 30 renames of the rename test below, 395 cuts: all whole after the mount. fsck_hfs -fy mends 288 of them, none with a
  renamed object missing.
- The one volume of the 1100 that the check called whole and that was not: fsck_hfs erased a new leaf that its neighbour named and no index
  node did.

HFS+:

- The cuts lie spread over all sectors, inside catalog nodes, and between two writes.
- Check program: fsck_hfs 753.41.1 for 500 of them, the Linux build of 540.1 for the others. The latter aborts on one of them ("malloc():
  unaligned tcache chunk detected"); 753.41.1 mends that one.
- 12 of the 2800 needed `-fy` twice. In 12 a file renamed within its directory had lost its protection bits and comment, because the metadata
  record was written after the rename. With the record for the new name written first, those 12 cuts and 200 more of one round (all mended by
  `-fy`) lose nothing.
- 600 more cuts, in the deletion of 600 files and in writing 200 files anew, were all mended.
- Before the order of the writes was changed 34 of 100 cuts inside a node could not be mended.

Rename test: every cut in 30 renames of objects with bits and comments, a flush after each, on 4 MB. Cuts that lost bits or a comment:

| Volume | Metadata record written after the rename | Record for the new name written first |
|---|---|---|
| HFS+ | 379 of 3403 | 0 of 2308 |
| HFS, before the present order of the writes (with it: the 395 cuts above) | 217 of the 395 that the check mended | 0 of 265 |

Cost of the order in writes (40 MB, commands / sectors):

| Operation | HFS+ before | HFS+ after | HFS before | HFS after |
|---|---|---|---|---|
| copying 600 files | 2263 / 10619 | 3192 / 10798 | 1944 / 10268 | 3192 / 11977 |
| writing 200 files anew (write, delete, rename) | 3088 / 17490 | 7962 / 30047 | 1916 / 4816 | 1945 / 4957 |
| 200 renames | 1131 / 9034 | 4478 / 16396 | 809 / 1032 | 946 / 948 |
| deleting all | 151 / 1129 | 707 / 2576 | 268 / 323 | 742 / 905 |

Copying costs HFS more than HFS+ in proportion (1.6 and 1.4 times the commands) because each of the 300 leaves that split ends a cycle, with a
write of the bitmap (581 in all) and of the header (307); in number it is what HFS+ takes. The time this takes on a disk is not measured.

### Speed

Against AmiCDROM 1.15 in qemu (-kernel bench, the same images, bench/fstest; two runs each):

| Read | AmiCDROM 1.15 | Handler |
|---|---|---|
| ISO 9660 with Rock Ridge, a 24 MB file | 14.1 s, 12.3 s (1.7 to 2.0 MB/s) | 10.0 s, 9.4 s (2.4 to 2.6 MB/s) |
| ISO 9660 with Rock Ridge, 323 files of 31.6 MB (TREE) | 42.8 s, 38.8 s | 16.9 s, 16.1 s |
| HFS, a 24 MB file | 14.9 s, 13.5 s | 9.0 s, 8.7 s (2.7 MB/s) |
| HFS, 323 files of 31.6 MB (TREE) | 48.1 s, 44.3 s | 16.5 s, 15.7 s |

Writing HFS in qemu: 3000 random operations (5.6 MB of files left, about 30 MB written) in 220 to 290 s.

Under -icount shift=5,sleep=off (2026-12-25; STRESS on the bare HFS disk of 40 MB): 600 operations take 25 s of guest time with the handler before
the order of the writes and with the one that has it, 3000 operations 114 s with the latter.

### Code size

.text of out/macfs/macfs.elf:

| State | Bytes |
|---|---|
| before the server | 93,848 |
| with the server (one process for all mounts, handler.c handler_entry to handler_main: 1,840 bytes), 2026-12-11 | 95,688; 128,308 at -O2 with every function |
| back ends in load files, 2026-12-17 | 60,208 |
| before the icons, 2026-12-29 | 75,440 |
| present release build | 87,764 |

Reduction (macfs/Makefile, 2026-12-11), measured on the tree before the per-unit state:

| Step | Bytes |
|---|---|
| -O2 with every function | 127,244 |
| functions and data that nothing calls or reads left out (-ffunction-sections -fdata-sections, ld --gc-sections with the entry kept: macfs.ld), -O2 | 110,120 |
| then each object group built with -Os where the read timings hold, else -O2 | 93,816 |

| Group, after the gc | -O2 | -Os | Built |
|---|---|---|---|
| core (start, handler, vfs, charset, libc) | 38,212 | 27,555 | -Os; libc.c -O2 (at -Os its byte loops cost ISO 9660 TREE 0.4 s, for 288 bytes) |
| HFS (be_hfs, libhfs/) | 37,324 | 31,428 | -Os |
| HFS+ (be_hfsp, hfsplus/) | 27,494 | 21,446 | -O2 |
| ISO 9660 (be_iso) | 7,088 | 4,890 | -O2 |

Timings: bench/fstest READ (a 24 MB file) and TREE (323 files of 31.1 MB, the 24 MB file among them) on CD0: of the -kernel bench, three discs of
one tree (ISO 9660 with Rock Ridge by xorriso, HFS by hfsutils, HFS+ by hdiutil makehybrid), and STRESS (600 random operations on a 10 MB HFS
volume, seed 5), under qemu -icount shift=5,sleep=off (guest time from the instruction count: on the host clock, beside other qemu runs, one HFS
READ took 5.0 s in one run and 31.1 s in the next), two runs each, in s:

| | Before (-O2) | All -Os | Built |
|---|---|---|---|
| ISO 9660 with Rock Ridge, READ | 73.6, 73.5 | 73.6, 73.6 | 73.7, 73.8 |
| ISO 9660 with Rock Ridge, TREE | 97.6, 97.6 | 98.3, 98.2 | 97.7, 97.8 |
| HFS, READ | 73.8, 73.7 | 73.8, 73.7 | 73.8, 74.0 |
| HFS, TREE | 97.3, 97.3 | 97.4, 97.4 | 97.3, 97.3 |
| HFS+, READ | 73.7, 73.5 | 73.6, 73.5 | 73.5, 73.7 |
| HFS+, TREE | 115.5, 115.4 | 119.4, 119.2 | 115.5, 115.5 |
| HFS, STRESS | 24, 23 | 24, 24 | 23, 24 |

- READ takes the same time on the three discs: under -icount it is bound by the transfer (macscsi.device), not by the handler.
- With the gc alone (-O2) ISO 9660 TREE took 97.8 and 97.6 s. ISO 9660 at -Os added about 0.2 s (for 2,198 bytes), HFS+ at -Os 3.9 s.

With the per-unit state (handler.c struct unit), two runs each beside other qemu runs (which moved a value by up to 0.5 s), in s:

| | Handler of the tree before | Build with the per-unit state |
|---|---|---|
| TREE, ISO 9660 | 97.9, 98.4 | 98.2, 98.1 |
| TREE, HFS | 97.5, 97.7 | 97.7, 98.1 |
| TREE, HFS+ | 115.6, 115.7 | 115.7, 115.9 |
| READ | 73.6 to 74.2 | 73.6 to 74.2 |
| STRESS | 24, 25 | 24, 24 |

Back ends in load files (2026-12-17), .text:

| File | Bytes |
|---|---|
| macfs.elf | 60,208 (95,688 before) |
| hfsplus.elf | 29,740 (the HFS+ group's 27,494 bytes at -O2, libgcc's 64-bit division and the call table's JMPs) |
| iso.elf | 7,436 |

bench/fstest READ (a 24 MB file) and TREE (330 objects, 26.7 MB) on CD0: of the -kernel bench, an ISO 9660 disc with Joliet and an HFS+ disc
(hdiutil makehybrid -iso -joliet, -hfs) of one tree, the five mounts of cdfs/install.py, under qemu -icount shift=5,sleep=off, in s (the same
figure in every run of a build, at most one 20 ms tick apart):

| | Before | After |
|---|---|---|
| READ, ISO 9660 | 74.08 | 74.08 |
| READ, HFS+ | 74.10 | 74.10 |
| TREE, ISO 9660 | 96.48 | 96.58 to 96.60 |
| TREE, HFS+ | 101.70 | 101.82 to 101.84 |

- HFS+ TREE by the form of the calls: 103.02 through the call table with a C function per call (three instructions each), as the library calls
  memcpy, memset and memcmp about 12 million times; 101.86 with those three in the file; 101.82 with the JMPs.
- The back ends linked into the handler with the rest of this change took 101.70 and 96.48, as before: the 0.1 s left comes with the code in a
  separate load file. It stayed with the read cache's chunks aligned to 16 bytes and with fstest's place in memory moved by a Resident command
  before it. The JMPs account for about 0.02 s of it (101.86 with three instructions per call for the calls left in the table).
