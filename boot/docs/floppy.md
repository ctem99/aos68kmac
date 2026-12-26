# Floppy drives

trackdisk.device on ADF images in RAM, the drive lines and disk DMA for trackloaders, the Floppy command,
disks at startup, limits; the Mac's own floppy drive for PC and Mac disks. Index: ../README.md.

## Floppy drives

DF0:-DF3: are disk images in RAM (cart/floppy/): of 880 KB (ADF, 901120 bytes) or extended, with tracks of any format ("Extended images" below). The Mac's own drive is not among
them: "The Mac's floppy drive" below.

- trackdisk.device (cart/floppy/trackdisk.c) replaces Kickstart's: the same commands, errors and public
  unit structure (CMD_READ/WRITE, TD_FORMAT, TD_RAWREAD/TD_RAWWRITE with MFM, TD_MOTOR, TD_SEEK,
  TD_CHANGENUM, TD_CHANGESTATE, TD_PROTSTATUS, TD_GETDRIVETYPE, TD_GETNUMTRACKS, TD_GETGEOMETRY,
  TD_REMOVE, TD_ADDCHANGEINT/TD_REMCHANGEINT, TD_EJECT, the ETD_ forms, TD_READ64, TD_WRITE64, TD_SEEK64,
  TD_FORMAT64 and their NSCMD_TD_ forms, and NSCMD_DEVICEQUERY). Sector I/O is a copy from or to the image. A disk change (insert, eject, write
  protection) counts the change counter and runs the change interrupts at once.
- Kickstart's disk.resource stays. It reads the drive IDs from the emulated lines, strap mounts DFn:
  for each drive, and trackdisk.device allocates a unit with AllocUnit as Kickstart's does. Under the
  AROS ROM, whose own trackdisk.device mounts them (no strap does), stage 2 turns that device's RomTag
  into "dfmount", which mounts DFn: for each drive its disk.resource finds, with AROS's values
  (stage2.c aros_patch, stage2.S dfm_init).
- Drives: as many as disks are given at the start, at least DF0: and DF1:, unless Floppy Options says
  otherwise (HWINFO[17] bits 20-22: 1-4 drives; 0 = by the disks; settings block version 3 [14] bits
  4-6). A third or fourth image adds DF2: and DF3: (trackdisk.c tdl_init); they stay across a
  ColdReboot while they hold a disk.
- Programs that drive the hardware themselves (trackloaders) find the lines and Paula's disk DMA
  (cart/floppy/drive.c). CIA-B PRB /MTR, /SELn, /SIDE, DIR and /STEP move the heads; CIA-A PRA /RDY
  (with the drive ID), /TK0, /WPRO and /CHNG answer, also at the PRA address mirrors. CIA-B FLG is the
  index pulse, once a revolution (200 ms). DSKLEN (two writes), DSKPT, DSKSYNC, ADKCON WORDSYNC, DSKBYTR,
  DSKBLK and DSKSYN work on AmigaDOS MFM tracks generated from the image: sync $4489, headers and
  sums as trackdisk writes them, 6250 words a track. A DMA write is decoded back into the image
  (every sector with correct sums). What is not 11 standard sectors an 880 KB image cannot hold: it is refused as a write
  error, TDERR_NotSpecified (20) from TD_RAWWRITE, and a program that reads its track back finds what the image holds. DMA runs at about 60 times a real drive's speed (2048 words per
  VIA tick), because loaders time out on CPU loops tuned for a 7 MHz 68000. Its first word comes no
  earlier than a tick after the start, so a loader that clears INTREQ behind DSKLEN does not lose the
  DSKBLK, and the index pulse comes when the track wraps in a transfer. Its last words and the DSKBLK
  wait for a tick that interrupts the program itself: not amid a render, nor, for 32 ticks (8 ms) at
  most, in a handler of level 3 to 5 or with a VERTB, COPER or BLIT about to be taken. A handler that
  ends with a move of INTREQR to INTREQ clears a DSKBLK that came in it, and a loader that polls for
  the bit would wait in vain. The rotation position moves on
  in real time between transfers, so a read without WORDSYNC starts wherever the disk is; behind a
  transfer, which is ahead of a drive's time, it stands for four ticks, so a loader that takes a track
  sector by sector finds the next one each time and not every second one.
- DSKSYN comes for every DSKSYNC word that passes while the motor runs, with or without DMA (not in a
  write). The disk stops behind that word for a tick of the program's own, so that a DMA started on DSKSYN
  gets the words behind the sync, and makes up for the time after it. On a track without the sync a
  WORDSYNC read never ends, as on a drive, and the disk turns on in real time.
- DSKBYTR gives the next byte at each read that finds the last one taken: DSKBYT is set in it and clear
  in the read after, WORDEQUAL is set with the second byte of the sync word. The disk moves on with
  these reads and in real time again four ticks after the last. No bytes come in write mode; without a
  disk they are 0.

### Extended images

An extended ADF holds each track as it is: sectors, or raw MFM of any format and length. The drives take both kinds (Floppy, and
Image File... of Floppy Options); the layout is the one WinUAE's disk.cpp reads and writes (b6d970ca):

| "UAE-1ADF" | |
|---|---|
| 8 bytes | `UAE-1ADF` |
| word, word | 0; the number of tracks (WinUAE makes 166) |
| for each track 12 bytes | word 0; word "type, 0=normal AmigaDOS track, 1 = raw MFM (upper byte = disk revolutions - 1)"; long "available space for track in bytes (must be even)"; long "track length in bits" |
| then | the tracks one behind the other, each in its space |

The older `UAE--ADF` is read only: for each of 160 tracks a word sync (0: an AmigaDOS track) and a word length in bytes, then the
tracks; a raw one lies there without its first word, the sync.

- The file is kept in RAM as it is, with the track under the head behind it (cart/floppy/fd.h FD_BUF_OF: 2.1 MB for one that WinUAE
  made), and stays across a ColdReboot. Changed tracks are written in place, so its size never changes and it goes back
  into its blocks like an 880 KB image, on AmigaDOS and on HFS.
- The work is the chips' module's (chips/chips.c "the floppy disk's tracks"; cartridge.md "The chips' module"). Without the module
  such a disk is not taken; one that a ColdReboot kept has no tracks.
- Each track has its own length in bits; a revolution takes 200 ms whatever it is, and from one length to another the
  disk keeps its angle. DSKSYNC is met at any bit. With ADKCON WORDSYNC the words begin anew behind each sync, also amid a
  transfer, so sectors written one after the other at different bits are each read in their words. A track made from
  sectors is WinUAE's, bit for bit: 6334 words, a gap of 350 before the first sector.
- A track a program writes: 11 good sectors with empty labels become an AmigaDOS track, as in WinUAE; everything else is kept
  raw. A write of a whole revolution or more makes the track 101,344 bits long (6334 words, what a drive's 2 us cells give; WinUAE's
  FLOPPY_WRITE_LEN_PAL), a shorter one leaves its length as it is (WinUAE gives every raw track it writes 101,344 bits). A
  track longer than its space in the file is refused as above; WinUAE makes the space 12,784 bytes, some tools make 5632 for
  a track of sectors.
- trackdisk.device reads the sectors it finds on a raw track, too; one that is not there is TDERR_NoSecHdr (21). A write to a raw track with all 11 sectors
  makes an AmigaDOS track of it, as TD_FORMAT of a whole track does with any.
- Not taken: tracks longer than 20,000 bytes (high density) and files over 4 MB. A track of another type than 0 and 1 reads as
  unformatted. The SCSI disks below are 880 KB images only.
- A read runs in ticks like one of an 880 KB image and takes about half as long again (qemu, 32 ns an instruction, 6800 words: 7.6 ms
  against 5.0).

### Disks at run time

`Floppy` (amiga/floppy.c; C:Floppy and the Workbench tool Tools/Floppy by amiga/install.py):

    Floppy                         lists the drives and their disks
    Floppy DF0: Work:game.adf      inserts a copy of the file, 880 KB or extended (PROTECT: write protected)
    Floppy DF0: EJECT              ejects the disk
    Floppy DF0: SAVE [file]        writes the disk to its file (or to the file named)
    Floppy DF0: PROTECT|UNPROTECT  sets the write protection of the disk in the drive
    Floppy ... BOOT                restarts the machine afterwards (ColdReboot); the disks stay

A disk that was written to goes back to its file before it leaves the drive (EJECT or another
image), unless NOSAVE; the drive's filesystem is flushed first. From Workbench, icons selected
together with the tool go into DF0:, DF1:, ...; started alone, the tool opens a file requester for
DF0:.
An empty file as the project of an icon empties the drive: the Eject icon of the volume Floppies (below).

### A system's installer from its floppy or CD images

The image tools take floppy and CD images as they are (`aosmac.py build --media`, `aosmac.py drive --media`, the window's
tab Floppies and CD; boot/media.py). What each image is comes from what is in it: no release is known
by name. The drive gets the empty partitions Workbench and Work for the installer, and at its end the small
partition Floppies; beside the drive's image file:

- the first floppy image as the SCSI disk with ID 1, or 2 beside a hard drive with ID 1 (on a BlueSCSI `HD10_512.hda`): in DF0: when the Mac starts
  (Disks at startup);
- a CD image as the SCSI CD-ROM with ID 3, or 4 beside a hard drive with ID 3 (`CD3 <volume>.iso`): one of raw sectors (alone, by its .cue or .ccd)
  written out in sectors of 2048 bytes, its data track alone; one of 2048-byte sectors is used where it is.

Kickstart has no CD filesystem, so a CD starts from a floppy disk. It is made from the CD's own files when they have
one: a drawer with a floppy disk's tree, whose S/Startup-Sequence goes on by the CD's volume name after a mount
entry in DEVS:DOSDrivers that the drawer lacks (the entry made is the port's, L:MacFileSystem on the first CD-ROM
drive, under the name the startup mounts); or a CD that is a system disk itself (S/Startup-Sequence, C/Mount,
C/Assign in its root), which a small disk mounts and hands over to. A CD with neither is attached without one.

The volume Floppies holds every floppy image (or the boot disk made from the CD), each with an icon whose double
click puts it into DF0: (the tool Floppy beside them), and the icon Eject, which empties DF0:. When an installer
asks for the next disk, its icon is double-clicked; before the restart at the end, Eject lets the Mac start from
the hard drive. Without the SCSI disk of the floppy image the Mac starts from it anyway. Test media.

### Disks at startup

Before DOS runs there is no filesystem, so an image reaches the drives in one of these ways:

- A SCSI disk of exactly 1760 blocks of 512 bytes is an ADF image: on a BlueSCSI the ADF file itself
  under an image name of the SCSI ID (a fixed drive HDn or a removable drive REn; the BlueSCSI Toolbox
  can switch the images of removable drives between starts). macscsi.device does not mount such
  disks. At a Mac startup the RomTag "trackdisk images" (priority 5, after macscsi.device and before
  strap mounts DFn:) reads them into the drives from DF0: on, in SCSI ID order, and adds a drive for
  a third and a fourth unless the number of drives is set.
- Early Startup Control ▸ Hardware Options ▸ Floppy Options...: Drives (Automatic or 1-4, used at
  the next start; saved with Save) and per drive DF0:-DF3: the disk in it, No Disk, the image of a SCSI disk of 1760
  blocks, or Image File..., which opens the file picker "Floppy Disk Images". The picker lists files
  named .adf (880 KB or extended) or of 901120 bytes (name, size, the volume and drawer) on the boot partition (the first
  macscsi.device partition, DH0:, OFS or FFS) and on the Mac's HFS boot partition (the first Apple_HFS
  partition of the boot disk; ADFs can be copied there from Mac OS). Search: Whole Disk, or Folder (a
  path from the root such as Floppies or Floppies/Games, default Floppies; ghosted with Whole Disk)
  with or without Subdirectories. A search ends after 10 seconds, 50000 block reads or 500 files and
  the page says so ("choose a Folder"). The search choice stays across ColdReboot and Save writes it
  into the settings block (bootcfg.h). The partitions are read without DOS: the cartridge finds them
  and writes files back (cart/floppy/adffile.c: the AmigaDOS root block; the HFS master directory
  block; an ADF file on HFS in any number of extents, along the list the load left behind the image: 7 KB more
  for each disk in a drive), the menu's module walks them for the search and loads the file chosen (cart/floppy/
  adfsearch.c, built into it: hash tables and drawers; the HFS catalog's leaf nodes, the catalog file in
  any number of extents, and so the files, drives/hfscat.h). The picker (FilePick in cart/bootmenu/bootmenu.c) takes a
  title, a default folder and a file test, so that other file lists can use it. Write Protected. A disk
  from a file that was written to goes back into its file in place (the same blocks): on HFS whenever
  it leaves the drive, on FFS while DOS does not run (Floppy Options, the next start after a
  ColdReboot); afterwards C:Floppy writes it back through DOS (its name is the DOS path, for
  example DH0:Floppies/game.adf). OFS files are read only.
- The disks in the drives stay across a ColdReboot (Floppy ... BOOT, Early Startup Control Boot,
  Ctrl-Amiga-Amiga): a record in the handoff page ($F7F400, zeroed by the loader at every Mac
  startup) keeps each drive's image buffer, which the next start leaves out of exec's memory. Images
  are allocated in the Mac's fast RAM for this; an image whose buffer was not kept comes back from its
  SCSI disk, one read from a file is lost.

Strap boots DF0: before the hard disk (boot priority 5 against 0), as on an Amiga: a disk with a
valid boot block boots (games), a data disk falls through to DH0:. Considered and not used: a
reserved area on the boot disk (each disk change would write the boot disk).

### Limits

- An 880 KB image holds AmigaDOS sectors only: tracks a program writes in another format (copy protection, custom save
  disks) keep only their valid sectors, and their write is refused; an extended image holds them. Weak bits, more
  than one revolution of a track and cells of another length than the track's average are not there. 3.5" DD only (no HD images, no 5.25" drives).
- The bytes of DSKBYTR come as fast as a program reads them, not every 16 us: a loader that reads
  something else between two bytes loses none, one that measures the time between them finds it too
  short.
- The Mac's own floppy drive takes no Amiga disks. Whether its SWIM can read them is open: the ISM
  reads IBM MFM sectors (PC disks), and it flags the $A1 mark an Amiga sync carries, but an Amiga
  sector has a shorter preamble than the ISM's start condition (diagnostics.md "Machine reports", floppy research,
  and HWProbe FLOPPY captures). If it reads them, a driver could fill the images here from real disks.

## The Mac's floppy drive

The drive built into a Mac with a SWIM2 floppy controller reads and writes PC disks and reads Mac disks. The extra Mac Floppy Drive
(install.md "Extras"; on a volume image macfloppy/install.py after `make macfloppy`) puts in:

- DEVS:macfloppy.device (macfloppy/macfloppy.c), unit 0, with the commands of trackdisk.device.
- DEVS:DOSDrivers/PCFD, PC disks as PCFD: by the system's own L:CrossDOSFileSystem.
- DEVS:DOSDrivers/MACFD, Mac disks as MACFD: by L:MacFileSystem of the extra CD-ROM and Mac Volumes (cd-hfs.md).
- C:EjectFloppy and SYS:Tools/EjectFloppy, one program: the drive has no eject button.

| Disk | Recording | Read, write | Format |
|---|---|---|---|
| 1.44 MB | MFM | yes | yes |
| 720 KB | MFM | yes | Format's QUICK alone, on a disk that is formatted already |
| 800 KB (Mac) | GCR | yes | no |
| 400 KB (Mac), Amiga disks | GCR, MFM of its own | no | no |

Both filesystems start with the system and look at the drive on their own; a disk is noticed within 2 s, and its motor stops 2 s after the
last access. Each takes what it knows: a PC disk has one icon, as the option QUIET in MACFD's Control line reports a disk without
a Mac volume as no disk. CrossDOS has no such option: a Mac disk has the icon PCFD:NDOS beside its own.

MACFD: is read only. For writing on HFS disks add WRITE to the Control line of DEVS:DOSDrivers/MACFD, or install with
`macfloppy/install.py <hdf> --write`.

### EjectFloppy

It has every filesystem on the drive write what it holds and leave the drive alone, then puts the disk out. In the
Shell the text is printed and the return code is 0 for an ejected disk, else 10; started from Workbench it shows a failure in a requester.

| Text | Meaning |
|---|---|
| Floppy disk ejected | |
| Not ejected: floppy disk (no disk in the drive) | |
| Not ejected: floppy disk (a file is open for writing) | still so after 5 s: close the file, then again |
| Not ejected: floppy disk (refused by its filesystem) | the filesystem does not leave the drive alone, for a reason other than an open file |
| Not ejected: floppy disk (drive error) | |
| Not opened: macfloppy.device (no floppy drive found) | the Mac has no SWIM2, or no drive on it; so in qemu |
| Not opened: macfloppy.device (not found in DEVS:) | the extra is not installed |
| Not opened: macfloppy.device (not enough memory) | |

### Limits of the Mac's drive

- Without a SWIM2 controller or a drive the device does not open: PCFD: and MACFD: then stay without a filesystem, and nothing asks for a disk.
- The controller has no DMA and little time to spare: while a sector is moved the processor does nothing else. Sound may break and serial and MIDI
  input may lose bytes while a disk is read, written or formatted. The clock stays right.
- The disk drive's data path has run in an emulator only (MAME's Quadra 800).
