# Drives and folders

Disk image files as hard disks before DOS starts, the drives record, the drives module. Early Startup
Control pages: bootmenu.md. Floppy disk images and the file picker: floppy.md. Index: ../README.md.

## Disk image files

A disk image file (HDF) on a partition the Kickstart extension can read before DOS runs becomes a hard
disk of its own: a macscsi.device unit whose blocks are the file's blocks, read and written in place.

- Where: the AmigaDOS boot partition (the first macscsi.device partition of a drive, FFS) or the Mac's HFS
  boot partition (the first Apple_HFS partition of the boot disk). The file picker's default folder is HDF;
  any drawer can be searched (floppy.md "Disks at startup").
- What: an image of one AmigaDOS partition (block 0 starts with "DOS"; a WinUAE hardfile), or an image
  of a whole disk with a Rigid Disk Block in blocks 0-15 (devices/hardblocks.h) and any number of
  partitions.
- Early Startup Control ▸ Hardware Options ▸ Hard Disk Options...: Disk 1 to Disk 4, each No Disk or
  Image File... (the file picker "Hard Disk Images": files named .hdf), Write Protected, and Boot Device:
  Hard Disk, or the image whose bootable partition boots before the hard disk. Use keeps the choices for
  the start after Boot, Save also writes them to the boot disk, and a profile holds them with the other
  settings (bootmenu.md "Profiles").
- Units: Disk 1-4 are macscsi.device units 16-19 (cart/scsi.c scsi_file_unit, rw_file): CMD_READ,
  CMD_WRITE, TD_READ64, TD_WRITE64, TD_GETGEOMETRY and TD_PROTSTATUS; no HD_SCSICMD. A unit holds the
  file's block list as runs (first block of the file, block on the drive); a request is carried out run by
  run on the drive the file lies on. An FFS file of n blocks has about n / 72 runs (an extension block
  follows every 72 data blocks), an HFS file one run per extent.
- One AmigaDOS partition: mounted whole as the next free DHn, with the geometry rule of cart/scsi.c
  mount_part1 (cylinders of a power of two blocks) and the ROM filesystem.
- Rigid Disk Block: every partition block without the no-mount flag is mounted under its drive name (a
  name already on the mount list gets its number counted up). The filesystem comes from
  FileSystem.resource by DosType; the image's own (FileSysHeaderBlock with LoadSegBlocks) is loaded and
  added to the resource when it is the only one or the newer one, and its patch flags are applied to the
  device node, as Kickstart's scsi.device does (scsidisk/mountstuff.asm). A partition whose DosType has no
  filesystem is not mounted. Tested with FFS and with PFS3 (pfs3aio 19.2 in the image).
- Boot priority: the first bootable partition of the Boot Device image gets 2 (the hard disk's
  partitions have 0, the floppy drive 5). Every other bootable partition of an image gets -11 minus its
  disk number (0-3), below every drive of the bus, and stays in Kickstart's Boot Options list. A partition
  marked not bootable in its Rigid Disk Block is mounted only.

### Drives record

The choices are one 512-byte record (drives.h): per disk the partition kind (AmigaDOS or HFS), the file's
header block (AmigaDOS) or parent directory ID (HFS), its name and flags; a field for the system folder
(PLAN.md "Drives and folders").

| Place | Use |
|---|---|
| handoff page, $F7F200 | the record in effect; zeroed at a Mac startup, kept across ColdReboot |
| block 11 before the settings block | the saved record (Save); read at the first cold start after a Mac startup |
| blocks 12-19 before the settings block | the records of profiles 1-8 |

mkimage.py reserves the nine blocks and writes their count into the module table (bm_calls.h BMOD_DRV);
the menu writes no record to a boot disk without them.

### Drives module

drives/drives.c, `$(O)/drives.mod`: an AmigaDOS load file of one hunk, module 1 of the module table
(mkimage.py --drives), built and loaded like the menu module (bootmenu.md).

- The extension's RomTag "disk image units" (cart/bootmenu/bm_stub.c dv_stub_init; priority 4: after
  macscsi.device and "trackdisk images", before the strap) loads it at the first cold start after a Mac
  startup and, after that, only while the record names something. The module is freed when it returns.
- Per image file it finds the file again (AmigaDOS: header block with the file's key, type and name; HFS:
  parent directory ID and name in the catalog, drives/hfscat.h), reads its block list through the
  extension (cart/floppy/adffile.c fdf_blocks), makes the runs, gets the unit and mounts the partitions.
- Call table version 5 (bm_calls.h): fdf_blocks, file_unit, diag_area (the boot nodes' DiagArea) and
  mod_load.
- Console lines: `[hdf] <file>: unit <n>, <blocks> blocks in <runs> runs on unit <id>`, one line per
  partition, `[hdf] Not attached: <file> (<reason>)`, `[hdf] Not mounted: <name> (<reason>)`.

### Limits

- An image file is not to be changed through the volume that holds it while it is attached (deleted,
  written, copied over): the unit keeps the block list it read at the start.
- AmigaDOS: FFS partitions only (OFS data blocks carry headers). HFS: a file in at most 3 extents; a file
  copied to a volume with enough free space in one piece is one extent.
- Sizes: whole 512-byte blocks; the bytes after the last whole block are not part of the disk.
- An image that is a copy of a mounted volume (same name and creation date) is mounted as it is; DOS then
  asks for one of the two.
- The block list is read at every cold start: one block read per 72 blocks of an FFS file.
