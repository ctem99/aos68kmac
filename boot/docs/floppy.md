# Floppy drives

| Subject | Code |
|---|---|
| trackdisk.device on disk images in RAM, drive lines, disk DMA | cart/floppy/ |
| Tracks of extended images | chips/chips.c |
| Floppy command | amiga/floppy.c |
| Floppy and CD images of an installer | media.py |
| The Mac's built-in floppy drive, EjectFloppy | macfloppy/ |

Index: ../README.md.

## Floppy drives

DF0: to DF3: are disk images in RAM (cart/floppy/): of 880 KB (ADF, 901120 bytes) or extended, with tracks of any format ("Extended images" below).
The Mac's built-in drive is not among them ("The Mac's floppy drive" below).

- trackdisk.device (cart/floppy/trackdisk.c) replaces Kickstart's, with the same commands, errors and public unit structure:

  | Group | Commands |
  |---|---|
  | Data | CMD_READ/WRITE, TD_FORMAT, TD_RAWREAD/TD_RAWWRITE with MFM |
  | Drive | TD_MOTOR, TD_SEEK, TD_GETDRIVETYPE, TD_GETNUMTRACKS, TD_GETGEOMETRY |
  | Disk change | TD_CHANGENUM, TD_CHANGESTATE, TD_PROTSTATUS, TD_REMOVE, TD_ADDCHANGEINT/TD_REMCHANGEINT, TD_EJECT |
  | Further forms | the ETD_ forms; TD_READ64, TD_WRITE64, TD_SEEK64, TD_FORMAT64 and their NSCMD_TD_ forms; NSCMD_DEVICEQUERY |

  Sector I/O is a copy from or to the image. A disk change (insert, eject, write protection) counts the change counter and runs the change
  interrupts at once.
- Device base (floppy/trackdisk.c struct tdbase), as Kickstart 3.1 has it (its trackdisk/internal.i "Device Structure"):

  | Offset | Contents |
  |---|---|
  | 34 | flags, 0 |
  | 36, 40, 44, 48 | units 0 to 3: address of the unit's structure from its first OpenDevice on, before that 0 |
  | 52, 56, 60 | ExecBase, 0 (graphics.library), disk.resource |

  Unit structure: the public part of devices/trackdisk.i. `unit_flags` is 0: a command is done when BeginIO returns. ProTracker 3.15 and 3.61
  read this table and wait until no unit has UNITF_ACTIVE.
- Kickstart's disk.resource stays. It reads the drive IDs from the emulated lines, strap mounts DFn: for each drive, and trackdisk.device
  allocates a unit with AllocUnit as Kickstart's does. Under the AROS ROM, whose trackdisk.device mounts them (no strap does), stage 2
  turns the RomTag of that device into "dfmount", which mounts DFn: for each drive that its disk.resource finds, with AROS's values
  (stage2.c aros_patch, stage2.S dfm_init).
- Number of drives: as many as disks are given at the start, at least DF0: and DF1:, unless Floppy Options sets it (HWINFO[17]
  bits 20-22: 1-4 drives; 0 = by the disks; settings block version 3 [14] bits 4-6). A third or fourth image adds DF2: and DF3:
  (trackdisk.c tdl_init); they stay across a ColdReboot while they hold a disk.

Lines and disk DMA for programs that drive the hardware directly (trackloaders), cart/floppy/drive.c:

| Line or register | Function |
|---|---|
| CIA-B PRB /MTR, /SELn, /SIDE, DIR, /STEP | motor, selection, side; movement of the heads |
| CIA-A PRA /RDY (with the drive ID), /TK0, /WPRO, /CHNG | answers of the drive, also at the PRA address mirrors |
| CIA-B FLG | index pulse, once a revolution (200 ms) |
| DSKLEN (two writes), DSKPT, DSKSYNC, ADKCON WORDSYNC, DSKBYTR, DSKBLK, DSKSYN | on AmigaDOS MFM tracks generated from the image: sync $4489, headers and sums as trackdisk writes them, 6250 words a track |

- Writing: a DMA write is decoded back into the image (every sector with correct sums). An 880 KB image holds only the 11 standard sectors
  of a track. Anything else is refused as a write error, TDERR_NotSpecified (20) from TD_RAWWRITE, and a program that reads its track back
  finds what the image holds.
- Speed: DMA runs at about 60 times the speed of a real drive (2048 words per VIA tick), because loaders time out on CPU loops tuned for a
  7 MHz 68000.
- Start of a transfer: the first word comes no earlier than a tick after the start, so a loader that clears INTREQ behind DSKLEN does not
  lose the DSKBLK. The index pulse comes when the track wraps in a transfer.
- End of a transfer: the last words and the DSKBLK wait for a tick that interrupts the program's main code: not amid a render, nor, for 32
  ticks (8 ms) at most, in a handler of level 3 to 5 or with a VERTB, COPER or BLIT about to be taken. A handler that ends with a move of
  INTREQR to INTREQ clears a DSKBLK that came in it, and a loader that polls for the bit would wait in vain.
- Rotation: the position moves on in real time between transfers, so a read without WORDSYNC starts wherever the disk is. Behind a
  transfer, which is ahead of a drive's time, it stands for four ticks, so a loader that takes a track sector by sector finds the next
  sector each time and not every second one.
- DSKSYN: raised for every DSKSYNC word that passes while the motor runs, with or without DMA (not in a write). The disk stops behind that
  word until one tick has interrupted the program's main code, so that a DMA started on DSKSYN gets the words behind the sync; it makes up for the time
  afterwards. On a track without the sync a WORDSYNC read never ends, as on a drive, and the disk turns on in real time.
- DSKBYTR: gives the next byte at each read that finds the last one taken. DSKBYT is set in it and clear in the read after; WORDEQUAL is
  set with the second byte of the sync word. The disk moves on with these reads, and in real time again four ticks after the last. No bytes
  come in write mode; without a disk they are 0.

### Extended images

An extended ADF holds each track in its form: sectors, or raw MFM of any format and length. The drives take both kinds (Floppy, and
Image File... of Floppy Options). Layout: the one that WinUAE's disk.cpp reads and writes (b6d970ca):

| "UAE-1ADF" | |
|---|---|
| 8 bytes | `UAE-1ADF` |
| word, word | 0; the number of tracks (WinUAE makes 166) |
| for each track 12 bytes | word 0; word "type, 0=normal AmigaDOS track, 1 = raw MFM (upper byte = disk revolutions - 1)"; long "available space for track in bytes (must be even)"; long "track length in bits" |
| then | the tracks one behind the other, each in its space |

The older `UAE--ADF` is read only: for each of 160 tracks a word sync (0: an AmigaDOS track) and a word length in bytes, then the
tracks. A raw track lies there without its first word, the sync.

- Memory: the file is kept in RAM unchanged, with the track under the head behind it (cart/floppy/fd.h FD_BUF_OF: 2.1 MB for one that WinUAE
  made), and stays across a ColdReboot. Changed tracks are written in place, so its size never changes and it goes back
  into its blocks like an 880 KB image, on AmigaDOS and on HFS.
- Code: the chips' module (chips/chips.c "the floppy disk's tracks"; cartridge.md "The chips' module"). Without the module
  such a disk is not taken; one that a ColdReboot kept has no tracks.
- Track length: each track has a separate length in bits. A revolution takes 200 ms at every length, and from one length to another the
  disk keeps its angle. DSKSYNC is met at any bit. With ADKCON WORDSYNC the words begin anew behind each sync, also amid a
  transfer, so sectors written one after the other at different bits are each read in their words. A track made from
  sectors equals WinUAE's, bit for bit: 6334 words, a gap of 350 before the first sector.
- Track written by a program:

  | Write | Result |
  |---|---|
  | 11 good sectors with empty labels | AmigaDOS track, as in WinUAE |
  | anything else | kept raw |
  | a whole revolution or more | the track becomes 101,344 bits long (6334 words, what a drive's 2 us cells give; WinUAE's FLOPPY_WRITE_LEN_PAL) |
  | less than a revolution | length unchanged (WinUAE gives every raw track it writes 101,344 bits) |
  | a track longer than its space in the file | refused as a write error, as above; WinUAE makes the space 12,784 bytes, some tools make 5632 for a track of sectors |

- trackdisk.device also reads the sectors that it finds on a raw track; one that is not there is TDERR_NoSecHdr (21). A write to a raw track
  with all 11 sectors makes an AmigaDOS track of it, as TD_FORMAT of a whole track does with any track.
- Not taken: tracks longer than 20,000 bytes (high density) and files over 4 MB. A track of another type than 0 and 1 reads as
  unformatted. The SCSI disks of "Disks at startup" below are 880 KB images only.
- Speed: a read runs in ticks like one of an 880 KB image and takes about half as long again (qemu, 32 ns an instruction, 6800 words: 7.6 ms
  against 5.0).

### Disks at run time

`Floppy` (amiga/floppy.c; C:Floppy and the Workbench tool Tools/Floppy by amiga/install.py):

    Floppy                         lists the drives and their disks
    Floppy DF0: Work:game.adf      inserts a copy of the file, 880 KB or extended (PROTECT: write protected)
    Floppy DF0: EJECT              ejects the disk
    Floppy DF0: SAVE [file]        writes the disk to its file (or to the file named)
    Floppy DF0: PROTECT|UNPROTECT  sets the write protection of the disk in the drive
    Floppy ... BOOT                restarts the machine afterwards (ColdReboot); the disks stay

- Changed disk: written back to its file before it leaves the drive (EJECT or another image), unless NOSAVE is given. The drive's filesystem is
  flushed first.
- Workbench: icons selected together with the tool go into DF0:, DF1:, ... Started alone, the tool opens a file requester for DF0:.
- Empty file as the project of an icon: empties the drive (the Eject icon of the volume Floppies, below).

### A system's installer from its floppy or CD images

Floppy and CD images are taken unmodified by the image tools (`wrapper.py build --media`, `wrapper.py drive --media`, tab Floppies and CD of the
window; boot/media.py). An image is identified by its contents; no release is known by name. The hard drive receives the empty partitions
Workbench and Work for the installer, and at its end the small partition Floppies. Beside the image file of the hard drive:

| Image | Attached as |
|---|---|
| first floppy image | SCSI disk with ID 1, or 2 beside a hard drive with ID 1 (on a BlueSCSI `HD10_512.hda`); in DF0: when the Mac starts ("Disks at startup" below) |
| CD image | SCSI CD-ROM with ID 3, or 4 beside a hard drive with ID 3 (`CD3 <volume>.iso`). Raw sectors (alone, by .cue or .ccd): the data track alone, written out in sectors of 2048 bytes. Sectors of 2048 bytes: used where the image is |

Kickstart has no CD filesystem, so a CD starts from a floppy disk. That disk is made from the files of the CD when they contain one:

| Found on the CD | Floppy disk made |
|---|---|
| a drawer with the tree of a floppy disk, whose S/Startup-Sequence goes on by the CD's volume name after a mount entry in DEVS:DOSDrivers that the drawer lacks | the drawer with that entry added: the port's, L:MacFileSystem on the first CD-ROM drive, under the name that the startup mounts |
| S/Startup-Sequence, C/Mount and C/Assign in the root: the CD is a system disk | a small disk that mounts the CD and hands over to it |
| neither | none; the CD is attached without one |

Volume Floppies:

- Contents: every floppy image (or the boot floppy disk made from the CD), each with an icon whose double click puts it into DF0: (by the
  tool Floppy beside them), and the icon Eject, which empties DF0:.
- Next disk of an installer: double click on the icon of that disk.
- Restart at the end of the installation: with DF0: emptied by Eject, the Mac starts from the hard drive. Without the SCSI disk of the floppy image
  it starts from the hard drive in any case.

Test: media.

### Disks at startup

No filesystem runs before DOS. Sources of an image before DOS:

- SCSI disk of exactly 1760 blocks of 512 bytes: an ADF image. On a BlueSCSI: the ADF file under an image name of the SCSI ID (a
  fixed drive HDn or a removable drive REn; the BlueSCSI Toolbox can switch the images of removable drives between starts).
  macscsi.device does not mount such disks. At a Mac startup the RomTag "trackdisk images" (priority 5, after macscsi.device and before
  strap mounts DFn:) reads them into the drives from DF0: on, in SCSI ID order, and adds a drive for a third and a fourth unless the
  number of drives is set.
- Early Startup Control ▸ Hardware Options ▸ Floppy Options...:

  | Entry | Values |
  |---|---|
  | Drives | Automatic or 1-4; used at the next start; saved with Save |
  | DF0: to DF3: | the disk in the drive, No Disk, the image of a SCSI disk of 1760 blocks, or Image File... (file picker "Floppy Disk Images") |
  | Write Protected | per drive |

- Picker "Floppy Disk Images":

  | | |
  |---|---|
  | Files listed | named .adf (880 KB or extended), or of 901120 bytes; with name, size, volume and drawer |
  | Partitions | the boot partition (the first macscsi.device partition, DH0:, OFS or FFS); the Mac's HFS boot partition (the first Apple_HFS partition of the startup disk; ADFs can be copied there from Mac OS) |
  | Search | Whole Disk, or Folder (a path from the root such as Floppies or Floppies/Games, default Floppies; ghosted with Whole Disk), with or without Subdirectories |
  | End of a search | after 10 seconds, 50000 block reads or 500 files, with a message on the page ("Folder is to be set") |
  | Search choice | stays across ColdReboot; Save writes it into the settings block (bootcfg.h) |

- Access to the partitions, without DOS: the cartridge finds them and writes files back (cart/floppy/adffile.c: the AmigaDOS root block; the
  HFS master directory block; an ADF file on HFS in any number of extents, along the list that the load left behind the image: 7 KB more for
  each disk in a drive). The menu's module walks them for the search and loads the file chosen (cart/floppy/adfsearch.c, built into it: hash tables
  and drawers; the HFS catalog's leaf nodes, the catalog file in any number of extents, and so the files, drives/hfscat.h). The
  picker (FilePick in cart/bootmenu/bootmenu.c) takes a title, a default folder and a file test, for use with other file lists.
- Write-back of a changed disk that came from a file, in place (the same blocks):

  | Place of the file | Written back |
  |---|---|
  | HFS | whenever the disk leaves the drive |
  | FFS | while DOS does not run (Floppy Options, the next start after a ColdReboot); afterwards by C:Floppy through DOS (the disk's name is the DOS path, for example DH0:Floppies/game.adf) |
  | OFS | not written; read only |

- ColdReboot (Floppy ... BOOT, Early Startup Control Boot, Ctrl-Amiga-Amiga): the disks stay in the drives. A record in the handoff page
  ($F7F400, zeroed by the loader at every Mac startup) keeps each drive's image buffer, which the next start leaves out of exec's memory.
  Images are allocated in the Mac's fast RAM for this. An image whose buffer was not kept comes back from its SCSI disk; one read from a
  file is lost.

Boot order: strap boots DF0: before the hard drive (boot priority 5 against 0), as on an Amiga. A disk with a valid boot block boots (games);
with a data disk the start goes on from DH0:. Not used: a reserved area on the startup disk (each disk change would write the startup disk).

### Limits

- An 880 KB image holds AmigaDOS sectors only: tracks that a program writes in another format (copy protection, custom save
  disks) keep only their valid sectors, and their write is refused; an extended image holds them.
- Not emulated: weak bits, more than one revolution of a track, cells of another length than the track's average.
- 3.5" DD only (no HD images, no 5.25" drives).
- The bytes of DSKBYTR come as fast as a program reads them, not every 16 us: a loader that reads something else between two bytes loses none;
  one that measures the time between them finds it too short.
- The Mac's built-in floppy drive takes no Amiga disks. Open: whether its SWIM can read them. The ISM reads IBM MFM sectors (PC disks) and
  flags the $A1 mark that an Amiga sync carries, but an Amiga sector has a shorter preamble than the ISM's start condition
  (diagnostics.md "Machine reports", floppy research, and HWProbe FLOPPY captures).

## The Mac's floppy drive

Built-in drive of a Mac with a SWIM2 floppy controller, for PC and Mac disks. Installation: the extra Macintosh Floppy Drive (install.md "Extras"); on a
volume image macfloppy/install.py after `make macfloppy`.

| File | Function |
|---|---|
| DEVS:macfloppy.device (macfloppy/macfloppy.c) | unit 0, with the commands of trackdisk.device |
| DEVS:DOSDrivers/PCFD | PC disks as PCFD:, by the L:CrossDOSFileSystem of the Workbench partition |
| DEVS:DOSDrivers/MACFD | Mac disks as MACFD:, by L:MacFileSystem of the extra CD and Macintosh Volumes (cd-hfs.md) |
| C:EjectFloppy and SYS:Tools/EjectFloppy | one program: the drive has no eject button |

| Disk | Recording | Read, write | Format |
|---|---|---|---|
| 1.44 MB | MFM | yes | yes |
| 720 KB | MFM | yes | Format's QUICK alone, on a formatted disk |
| 800 KB (Mac) | GCR | yes | no |
| 400 KB (Mac) | GCR | no | no |
| Amiga disks | MFM in the Amiga's track format | no | no |

- Start: both filesystems start with Workbench's startup and look at the drive independently. A disk is noticed within 2 s. Its motor stops 2 s after
  the last access.
- Icons: a PC disk has one icon, as the option QUIET in the Control line of MACFD reports a disk without a Mac volume as no disk. CrossDOS has
  no such option: a Mac disk has the icon PCFD:NDOS beside the icon of its volume.
- MACFD: is read only. Writing on HFS disks: WRITE in the Control line of DEVS:DOSDrivers/MACFD, or installation with
  `macfloppy/install.py <hdf> --write`.

### EjectFloppy

Every filesystem on the drive writes what it holds and is inhibited; then the disk is ejected. Shell: the text is printed; return code 0 for an ejected
disk, else 10. Workbench: a failure is shown in a requester.

| Text | Meaning |
|---|---|
| Floppy disk ejected | |
| Not ejected: floppy disk (no disk in the drive) | |
| Not ejected: floppy disk (a file is open for writing) | still open after 5 s; the disk can be ejected once the file is closed |
| Not ejected: floppy disk (refused by its filesystem) | the filesystem refuses to be inhibited, for a reason other than an open file |
| Not ejected: floppy disk (drive error) | |
| Not opened: macfloppy.device (no floppy drive found) | the Mac has no SWIM2, or no drive on it; so in qemu |
| Not opened: macfloppy.device (not found in DEVS:) | the extra is not installed |
| Not opened: macfloppy.device (not enough memory) | |

### Limits of the Mac's drive

- Without a SWIM2 controller or a drive the device does not open: PCFD: and MACFD: then stay without a filesystem, and nothing asks for a disk.
- The controller has no DMA and little time to spare: while a sector is moved the processor does nothing else. Sound may break and serial and
  MIDI input may lose bytes while a disk is read, written or formatted. The clock stays right.
- The disk drive's data path has run in an emulator only (MAME's Quadra 800).
