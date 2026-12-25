# Drives and folders

Disk image files as hard disks before DOS starts, the drives record, the drives module, folder disks,
system folders.
Early Startup Control pages: bootmenu.md. Floppy disk images and the file picker: floppy.md. Index:
../README.md.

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
  Automatic (a CD32 disc in the CD-ROM drive, cd-hfs.md "CD32 programs", else the hard disk), Hard Disk, or the image whose bootable partition boots before the hard disk. Use keeps the choices for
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
  filesystem is not mounted. Tested with FFS, PFS3 (pfs3aio 19.2) and SFS (SmartFilesystem 1.279) in one image.
- Boot priority: the first bootable partition of the Boot Device image gets 2 (the hard disk's
  partitions have 0, the floppy drive 5). Every other bootable partition of an image gets -11 minus its
  disk number (0-3), below every drive of the bus, and stays in Kickstart's Boot Options list. A partition
  marked not bootable in its Rigid Disk Block is mounted only.

### Drives record

The choices are one 512-byte record (drives.h): per disk the partition kind (AmigaDOS or HFS), the file's
header block (AmigaDOS) or parent directory ID (HFS), its name and flags; the system folder ("Folder
disks" below): the partition kind and the folder's path from the partition's root; the Kickstart file's name
(flag DRVF_KICK and kick; bootmenu.md "Kickstart files"); the flag DRVF_HARD when the Boot Device is Hard Disk.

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

- The extension's stub (cart/bootmenu/bm_stub.c dv_stub_init), called by the RomTag "trackdisk images"
  (cart/floppy/fd_tag.S; priority 5: after macscsi.device, before the strap) after its own work, loads it at the first cold start after a Mac
  startup and, after that, only while the record names something. The module is freed when it returns.
- Per image file it finds the file again (AmigaDOS: header block with the file's key, type and name; HFS:
  parent directory ID and name in the catalog, drives/hfscat.h), reads its block list (AmigaDOS: the data
  block tables of its header and extension blocks; HFS: the file's extents, hfscat.h hcat_fork), makes the
  runs, gets the unit and mounts the partitions.
- Before anything else it starts the Kickstart file the record names, when that is not the one that runs (Kickstart();
  bootmenu.md "Kickstart files").
- Call table (bm_calls.h): file_unit, diag_area (the boot nodes' DiagArea) and
  mod_load (the folder filesystem, module 2; the filesystem handler for Mac volumes, module 3).
- Console lines: `[hdf] <file>: unit <n>, <blocks> blocks in <runs> runs on unit <id>`, one line per
  partition, `[hdf] Not attached: <file> (<reason>)`, `[hdf] Not mounted: <name> (<reason>)`.

### Limits

- An image file is not to be changed through the volume that holds it while it is attached (deleted,
  written, copied over): the unit keeps the block list it read at the start.
- AmigaDOS: FFS partitions only (OFS data blocks carry headers). HFS: a file in any number of extents
  (the three of its catalog record, the further ones from the extents overflow file: drives/hfscat.h
  hcat_fork), one run each; the catalog file itself is read the same way.
- Sizes: whole 512-byte blocks; the bytes after the last whole block are not part of the disk.
- An image that is a copy of a mounted volume (same name and creation date) is mounted as it is; DOS then
  asks for one of the two.
- The block list is read at every cold start: one block read per 72 blocks of an FFS file.

## Folder disks

A drawer of a mounted volume as a volume of its own: its device name, its volume name and its disk icon on
Workbench. The folder filesystem (folderfs/handler.c, `$(O)/folderfs/FolderFileSystem`, `make folderfs`)
passes every packet on to the filesystem that holds the drawer, so the drawer can lie on any filesystem
DOS has mounted, and protection bits, dates, comments and links are that filesystem's own.

- Mount entry (folderfs/install.py `<hdf> NAME=PATH ...`: L:FolderFileSystem and DEVS:DOSDrivers/NAME):
  FileSystem = L:FolderFileSystem, GlobVec = -1, Control = "PATH" or "PATH|Volume". PATH is the drawer's
  DOS path with a device name (DH0:Work/Disk, MAC1:Drawer). The volume has the drawer's name unless one is
  given. The partition underneath is mounted when the folder disk is first used.
- Before DOS: the drives module makes the device node FD0 for the system folder of the drives record
  (drives.c Folder: module 2 of the boot disk is the handler, mkimage.py --folder; boot priority 3, above
  an image file's 2 and the hard disk's 0). The folder is then the boot volume: SYS: and the assigns of
  the start are locks on it, its S:Startup-Sequence runs, and the partition appears as a second disk.
  The system folder is on the AmigaDOS boot partition or on the Mac's HFS boot partition ("System
  folders" below: "On the Mac's partition").
- Ports: clients send to a port of the handler's own (dn_Task, fl_Task), so the process's port stays free
  for the handler's own dos.library calls; packets for the filesystem underneath go out from the
  handler's own packet and come back at a third port. One packet is carried out at a time.
- Locks: a client's lock holds the lock of the filesystem underneath. The zero lock and the root are the
  drawer; ACTION_PARENT of the root is zero; the root's FileInfoBlock has ST_ROOT and the volume's name.
- Names: passed on as they are, without the part before ":". A name that steps to a parent ("/" at its
  start, "//") is walked step by step, and a step above the root gives ERROR_OBJECT_NOT_FOUND.
- Files: each open file has a FileHandle of the handler's own, which the filesystem underneath fills.
- Volume: ACTION_INFO and ACTION_DISK_INFO give the figures of the volume underneath with the folder's
  volume node. ACTION_INHIBIT is answered without effect. ACTION_FORMAT, ACTION_SERIALIZE_DISK,
  ACTION_WRITE_PROTECT and ACTION_DIE are refused: they would act on the whole volume underneath.
  ACTION_RENAME_DISK renames the volume entry until the next start; the drawer keeps its name.
- Notification: for each request of a client the handler starts one of its own on the same object below
  the drawer and passes its messages on as the client asked (signal or message).
- Start as the boot volume: dos.library gives the device nodes of the boot list their default filesystem
  only after the boot volume's handler runs (dos cli_init.c startup()), and the first packets for the
  boot volume come before that. The handler applies the same rule to the device node its drawer is on
  (handler.c default_fs) before it asks for the drawer.
- Console lines: `[folder] <path>: volume made`, `[folder] <path>: not locked`,
  `[hdf] FD0: system folder <path>, boot priority 3`, `[hdf] Not started: system folder <path> (<reason>)`,
  `[hdf] MAC<n>: unit <n>, the Mac volume at block <n>, filesystem handler of <n> bytes from the boot disk`.

Limits:

- The volume underneath stays mounted and shows the same files under the drawer's path.
- A link that leads out of the drawer is followed by the filesystem underneath.
- The folder volume's creation date is the time of its mount.
- A folder volume and another volume of the same name are told apart by DOS only through their dates.

## System folders

Several systems on one partition, each a drawer with a full system tree (C, S, L, Libs, Devs, Fonts,
Prefs, System, ...), for example DH0:Storage/WB31, DH0:Storage/CWB-ADVSP and DH0:Storage/OS39. The system
folder chosen is started as a folder disk ("Folder disks" above: "Before DOS"), so each system is a disk
of its own: its volume has the drawer's name, SYS: and the assigns of the start are locks on it, and
Workbench shows it as the disk, with the partition as a second disk.

- Early Startup Control ▸ Hardware Options ▸ Hard Disk Options... ▸ System Folder: None (the system in the
  partition's root), or Folder..., which opens the picker "System Folders". Use keeps the choice for the
  start after Boot, Save also writes it to the boot disk, and a profile holds it with the other settings
  (bootmenu.md "Profiles"): a profile's number key held at startup starts its system.
- Picker "System Folders": the drawers of one folder (default Storage; the text field takes another
  path, empty for the root) that hold S/Startup-Sequence, on the AmigaDOS boot partition and on the Mac's
  HFS boot partition, each with the partition and folder it is in. Whole Disk and Subdirectories are
  ghosted. The folder typed is kept with the other pickers' folders (bootmenu.c "File picker": slot 2).
- Search (bootmenu.c SysSearch): the partitions are read block by block through macscsi.device. AmigaDOS:
  the folder's hash table, each drawer looked up for S and S for Startup-Sequence, names hashed as the ROM
  filesystem does (international from DOS\2 on). HFS: the folder's directories from the catalog
  (drives/hfscat.h hcat_dirs, the first 48), each looked up the same way.
- Record: the partition kind and the folder's path from the partition's root (drives.h sys_kind,
  sys_path: up to 93 characters).
- A partition whose root holds no system starts as well: the folder disk is the boot volume, and the
  partition's own Startup-Sequence is not needed.
- On the Mac's partition: for a system folder on the Mac's HFS boot partition the drives module (drives.c
  MacNode) first makes the device node MAC<n> for that partition: macscsi.device's unit of the volume
  (8-15, cd-hfs.md "Mac volumes"), the filesystem handler for Mac volumes from the boot disk (module 3,
  mkimage.py --macfs; cd-hfs.md "Filesystem handler") and the mount entry of cdfs/install.py --write
  (Control "HFSFIRST WRITE"); FD0 is then on MAC<n>:<path>, and DOS starts the handler when the folder
  filesystem asks for the folder. The system reads and writes its files on the HFS volume; protection
  bits and comments are in the handler's metadata files, so a system is to be copied there through the
  handler (Copy ... ALL CLONE), which writes them. A mount entry MAC<n> of the started system finds the
  device mounted. The handler is loaded only for such a folder (a segment of 127 KB).
- Room: the boot disk's HFS partition has 24 MB, 20 of them the save states' slot files (cartridge.md "Save
  states"); `make out/HD00_512-hfs<N>.hda` (mkimage.py --hfs-mb N, 4 to 1000) builds the boot disk with N MB,
  below 24 MB without the slot files, and `aosmac.py build --hfs-mb N` (24 to 1000) an image from the user's files. 1000 MB is the largest size tried,
  not a limit of HFS.
- Without the folder filesystem (a boot disk without module 2, or the handler not started): C:SystemFolder
  (amiga/sysfolder.c, `make sysfolder`; amiga/sysfolder_install.py `<hdf>` puts it on a volume image as the
  first line of S/Startup-Sequence). When the partition's root is the boot volume and the record names a
  folder on it or on the Mac's HFS partition (MAC<n>:<path>: the device is there without the folder
  filesystem), the command assigns SYS:, C:, S:, L:, LIBS:, DEVS:, FONTS:, LOCALE:, HELP: and ENVARC: to
  the folder's drawers that exist and makes the folder's S:Startup-Sequence the Shell's command file
  (return code 0). Without a folder to start it returns 5 and the Startup-Sequence that called it goes
  on; the same, without a message, when a folder's own Startup-Sequence calls it with the folder disk as
  the boot volume (SYS: on a device node with the DosType 'FOLD') or after the assigns (SYS: is the
  folder).
- Console lines: `[bootmenu] system folders in <folder>: <n>`, `[bootmenu] system folder: <path>` (or
  None), the folder disk's lines ("Folder disks"), `Not found: system folder <path>` in the Shell.
- Tested: Workbench 3.1, ClassicWB ADVSP and ClassicWB OS 3.9, each started from
  its folder on the AmigaDOS partition (sysfolder); Workbench 3.1 from a folder on the Mac's HFS partition
  (macfolder); two systems of some 90 MB each from two folders of one HFS
  partition of 700 MB (2026-12-25, qemu); through C:SystemFolder, on a boot disk without the folder filesystem, a small
  system from a folder of either partition (2026-12-25, qemu).

Limits:

- Through C:SystemFolder the partition is the disk on Workbench and SYS: an assign; programs that ask for
  the boot volume's name get the partition's.
- A system that names its own volume in its scripts (not SYS:) needs the drawer named like that volume.
