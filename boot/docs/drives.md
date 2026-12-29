# Drives and folders

| Subject | Code |
|---|---|
| Disk image files, drives record, drives module | drives/drives.c, drives.h, cart/scsi.c |
| Folder disks | folderfs/handler.c |
| System folders | drives/drives.c, cart/bootmenu/bootmenu.c, amiga/sysfolder.c |

Early Startup Control pages: bootmenu.md. Floppy disk images, file picker: floppy.md. Index: ../README.md.

## Disk image files

Disk image file (HDF) on a partition that the cartridge can read before DOS runs: a hard drive, a macscsi.device unit
whose blocks are the blocks of the file, read and written in place.

| | |
|---|---|
| Place of the file | AmigaDOS boot partition (the first macscsi.device partition of a drive, FFS, at any place on it), or the Mac's HFS boot partition (the first Apple_HFS partition of the startup disk). Default folder of the file picker: HDF; any drawer can be searched (floppy.md "Disks at startup") |
| Image of one partition | one AmigaDOS partition: block 0 starts with "DOS" (a WinUAE hardfile) |
| Image of a whole drive | Rigid Disk Block in blocks 0-15 (devices/hardblocks.h), any number of partitions |

Early Startup Control ▸ Hardware Options ▸ Hard Disk Options...:

| Entry | Values |
|---|---|
| Disk 1 to Disk 4 | No Disk, or Image File... (file picker "Hard Disk Images": files named .hdf) |
| Write Protected | per disk |
| Boot Device | Automatic: a CD32 disc in the CD-ROM drive (cd-hfs.md "CD32 programs"), else the hard drive. Hard Disk. An image: its bootable partition boots before the hard drive |
| System Folder | "System folders" below |

Use: choices kept for the start after Boot. Save: choices also written to the startup disk. A profile holds them with the other settings
(bootmenu.md "Profiles").

- Units: Disk 1-4 are macscsi.device units 16-19 (cart/scsi.c scsi_file_unit, rw_file). Commands: CMD_READ, CMD_WRITE, TD_READ64,
  TD_WRITE64, TD_GETGEOMETRY, TD_PROTSTATUS; no HD_SCSICMD.
- Block list: held by the unit as runs (first block of the file, block on the drive). A request is carried out run by run on the drive
  that holds the file. FFS file of n blocks: about n / 72 runs (an extension block follows every 72 data blocks). HFS file: one run per
  extent.
- One AmigaDOS partition: mounted whole as the next free DHn, with the geometry rule of cart/scsi.c mount_part1 (cylinders of a power of
  two blocks) and the ROM filesystem.
- Rigid Disk Block: every partition block without the no-mount flag is mounted under its drive name; the number of a name that is on the
  mount list is counted up. Filesystem: from FileSystem.resource by DosType. The image's filesystem (FileSysHeaderBlock with
  LoadSegBlocks) is loaded and added to the resource when it is the only one or the newer one, and its patch flags are applied to the
  device node, as Kickstart's scsi.device does (scsidisk/mountstuff.asm). A partition whose DosType has no filesystem is not mounted.
  Tested with FFS, PFS3 (pfs3aio 19.2) and SFS (SmartFilesystem 1.279) in one image.

Boot priorities:

| Partition or drive | Priority |
|---|---|
| Floppy drive | 5 |
| First bootable partition of the Boot Device image | 2 |
| Partitions of the hard drive | 0 |
| Every other bootable partition of an image | -11 minus its disk number (0-3): below every drive of the bus; listed in Kickstart's Boot Options |
| Partition marked not bootable in its Rigid Disk Block | none; mounted only |

### Drives record

One 512-byte record (drives.h):

| Contents | Fields |
|---|---|
| per disk | partition kind (AmigaDOS or HFS), header block of the file (AmigaDOS) or parent directory ID (HFS), name, flags |
| system folder ("System folders" below) | partition kind, path from the root of the partition |
| Kickstart file | name (flag DRVF_KICK and kick; bootmenu.md "Kickstart files") |
| Boot Device Hard Disk | flag DRVF_HARD |

| Place | Use |
|---|---|
| handoff page, $F7F200 | the record in effect; zeroed at a Mac startup, kept across ColdReboot |
| block 11 before the settings block | the saved record (Save); read at the first cold start after a Mac startup |
| blocks 12-19 before the settings block | the records of profiles 1-8 |

mkimage.py reserves the nine blocks and writes their count into the module table (bm_calls.h BMOD_DRV). On a startup disk without them the
menu writes no record.

### Drives module

drives/drives.c, `$(O)/drives.mod`: AmigaDOS load file of one hunk, module 1 of the module table (mkimage.py --drives), built and loaded
like the menu module (bootmenu.md).

- Loading: by the cartridge's stub (cart/bootmenu/bm_stub.c dv_stub_init), which the RomTag "trackdisk images" (cart/floppy/fd_tag.S;
  priority 5: after macscsi.device, before the strap) calls after its other work. Loaded at the first cold start after a Mac startup; after
  that, only while the record names something or a disc is in the CD-ROM drive. Freed when it returns.
- First step: start of the Kickstart file that the record names, when it is not the running one (Kickstart(); bootmenu.md "Kickstart
  files").
- Per image file: the file is found again (AmigaDOS: header block with the file's key, type and name; HFS: parent directory ID and name
  in the catalog, drives/hfscat.h). Its block list is read (AmigaDOS: the data block tables of its header and extension blocks; HFS: the
  file's extents, hfscat.h hcat_fork). The runs are made, the unit is obtained, the partitions are mounted.
- Call table (bm_calls.h): file_unit, diag_area (DiagArea of the boot nodes), mod_load (the folder filesystem, module 2; the filesystem
  handler for Mac volumes, module 3).
- Console lines: `[hdf] <file>: unit <n>, <blocks> blocks in <runs> runs on unit <id>`, one line per partition, `[hdf] Not attached: <file> (<reason>)`,
  `[hdf] Not mounted: <name> (<reason>)`.

### Limits

- An attached image file is not to be changed (deleted, written, copied over) through the volume that holds it: the unit keeps the block
  list read at the start.
- AmigaDOS: FFS partitions only (OFS data blocks carry headers). HFS: a file in any number of extents (the three of its catalog record,
  the further ones from the extents overflow file: drives/hfscat.h hcat_fork), one run each; the catalog file is read the same way.
- Sizes: whole 512-byte blocks. The bytes after the last whole block are not part of the disk.
- An image that is a copy of a mounted volume (same name and creation date) is mounted unchanged; DOS then asks for one of the two.
- The block list is read at every cold start: one block read per 72 blocks of an FFS file.

## Folder disks

Drawer of a mounted volume as a separate volume, with a device name, a volume name and a disk icon on Workbench. The folder filesystem
(folderfs/handler.c, `$(O)/folderfs/FolderFileSystem`, `make folderfs`) passes every packet on to the filesystem that holds the drawer.
The drawer can therefore lie on any filesystem that DOS has mounted; protection bits, dates, comments and links are those of that filesystem.

- Mount entry (folderfs/install.py `<hdf> NAME=PATH ...`: L:FolderFileSystem and DEVS:DOSDrivers/NAME): FileSystem = L:FolderFileSystem,
  GlobVec = -1, Control = "PATH" or "PATH|Volume". PATH: DOS path of the drawer with a device name (DH0:Work/Disk, MAC1:Drawer). Volume:
  name of the volume; default: the name of the drawer. The partition underneath is mounted at the first use of the folder disk.
- Before DOS: for the system folder of the drives record the drives module makes the device node FD0 (drives.c Folder). Handler: module 2 of
  the startup disk (mkimage.py --folder). Boot priority 3, above an image file's 2 and the hard drive's 0. The folder is then the
  boot volume: SYS: and the assigns of the start are locks on it, its S:Startup-Sequence runs, and the partition appears as a second disk.
  Place of the system folder: AmigaDOS boot partition or the Mac's HFS boot partition ("System folders" below).
- Ports: clients send to a separate port of the handler (dn_Task, fl_Task), so the process's port stays free for the dos.library
  calls of the handler. Packets for the filesystem underneath go out from the handler's packet and come back at a third port. One
  packet is carried out at a time.
- Locks: a client's lock holds the lock of the filesystem underneath. The zero lock and the root are the drawer. ACTION_PARENT of the root
  is zero. The FileInfoBlock of the root has ST_ROOT and the name of the volume.
- Names: passed on unchanged, without the part before ":". A name that steps to a parent ("/" at its start, "//") is walked step by step;
  a step above the root gives ERROR_OBJECT_NOT_FOUND.
- Files: each open file has a FileHandle of the handler, which the filesystem underneath fills.
- Volume packets:

  | Packet | Result |
  |---|---|
  | ACTION_INFO, ACTION_DISK_INFO | figures of the volume underneath with the volume node of the folder |
  | ACTION_INHIBIT | answered without effect |
  | ACTION_FORMAT, ACTION_SERIALIZE_DISK, ACTION_WRITE_PROTECT, ACTION_DIE | refused: they would act on the whole volume underneath |
  | ACTION_RENAME_DISK | volume entry renamed until the next start; the name of the drawer is unchanged |

- Notification: for each request of a client the handler starts a request on the same object below the drawer and passes the messages on
  in the client's form (signal or message).
- Start as the boot volume: dos.library gives the device nodes of the boot list their default filesystem only after the boot volume's
  handler runs (dos cli_init.c startup()), and the first packets for the boot volume come before that. The handler applies the same rule
  to the device node that holds its drawer (handler.c default_fs) before it asks for the drawer.
- Console lines: `[folder] <path>: volume made`, `[folder] <path>: not locked`, `[hdf] FD0: system folder <path>, boot priority 3`,
  `[hdf] Not started: system folder <path> (<reason>)`,
  `[hdf] MAC<n>: unit <n>, the Mac volume at block <n>, filesystem handler of <n> bytes from the boot disk`.

Limits:

- The volume underneath stays mounted and shows the same files under the path of the drawer.
- A link that leads out of the drawer is followed by the filesystem underneath.
- Creation date of the folder volume: the time of its mount.
- A folder volume and another volume of the same name are told apart by DOS only through their dates.

## System folders

Several AmigaOS installations on one partition, each in a drawer with a full system tree (C, S, L, Libs, Devs, Fonts, Prefs, System, ...), for
example DH0:Storage/WB31, DH0:Storage/CWB-ADVSP and DH0:Storage/OS39. The system folder chosen is started as a folder disk ("Folder disks"
above, "Before DOS"): its volume has the name of the drawer, SYS: and the assigns of the start are locks on it, and Workbench shows it as a
disk, with the partition as a second disk.

- Early Startup Control ▸ Hardware Options ▸ Hard Disk Options... ▸ System Folder:

  | Value | Effect |
  |---|---|
  | None | start of the installation in the root of the partition |
  | Folder... | opens the picker "System Folders" |

  Use: choice kept for the start after Boot. Save: also written to the startup disk. A profile holds it with the other settings
  (bootmenu.md "Profiles"): the number key of a profile, held at startup, starts its system folder.
- Picker "System Folders": the drawers of one folder that hold S/Startup-Sequence, on the AmigaDOS boot partition and on the Mac's HFS boot
  partition, each with its partition and folder. Folder: default Storage; the text field takes another path, empty for the root.
  Whole Disk and Subdirectories: ghosted. The folder typed is kept with the folders of the other pickers (bootmenu.c "File picker":
  slot 2).
- Search (bootmenu.c SysSearch): the partitions are read block by block through macscsi.device.

  | Partition | Method |
  |---|---|
  | AmigaDOS | hash table of the folder; each drawer is looked up for S, and S for Startup-Sequence; names hashed as the ROM filesystem does (international from DOS\2 on) |
  | HFS | directories of the folder from the catalog (drives/hfscat.h hcat_dirs, the first 48), each looked up the same way |

- Record: partition kind and path of the folder from the root of the partition (drives.h sys_kind, sys_path: up to 93 characters).
- A partition without a system in its root: the start is the same. The folder disk is the boot volume; a Startup-Sequence of the partition
  is not needed.
- On the Mac's HFS boot partition: the drives module (drives.c MacNode) first makes the device node MAC<n> for that partition:

  | Part | Value |
  |---|---|
  | Unit | macscsi.device's unit of the volume (8-15, cd-hfs.md "Mac volumes") |
  | Handler | filesystem handler for Mac volumes from the startup disk (module 3, mkimage.py --macfs; cd-hfs.md "Filesystem handler"); loaded only for such a folder or for a CD32 disc; 99,060 bytes in memory (release build) |
  | Mount entry | that of cdfs/install.py --write (Control "HFSFIRST WRITE") |

  FD0 is then on MAC<n>:<path>, and DOS starts the handler when the folder filesystem asks for the folder. The installation reads and
  writes its files on the HFS volume. Protection bits and comments are in the handler's metadata files, so an installation is to be copied
  there through the handler (Copy ... ALL CLONE), which writes them. A mount entry MAC<n> of the installation started finds the device
  mounted.
- Size: the HFS partition of the startup disk has 24 MB, 20 of them for the slot files of the save states (cartridge.md "Save states").

  | Command | Size of the HFS partition |
  |---|---|
  | `make out/HD00_512-hfs<N>.hda` (mkimage.py --hfs-mb N) | N MB, 4 to 1000; below 24 MB without the slot files |
  | `wrapper.py build --hfs-mb N` | N MB, 24 to 1000, in an image from given files |

  1000 MB is the largest size tried, not a limit of HFS.
- Without the folder filesystem (a startup disk without module 2, or the handler not started): C:SystemFolder (amiga/sysfolder.c,
  `make sysfolder`; amiga/sysfolder_install.py `<hdf>` puts it on a volume image as the first line of S/Startup-Sequence). When the
  partition's root is the boot volume and the record names a folder on it or on the Mac's HFS partition (MAC<n>:<path>: the device is there
  without the folder filesystem), the command assigns SYS:, C:, S:, L:, LIBS:, DEVS:, FONTS:, LOCALE:, HELP: and ENVARC: to those drawers
  of the folder that exist and makes the folder's S:Startup-Sequence the command file of the Shell (return code 0). Without a folder to start
  it returns 5, and the Startup-Sequence that called it goes on. It also returns 5, without a message, when a folder's
  Startup-Sequence calls it with the folder disk as the boot volume (SYS: on a device node with the DosType 'FOLD') or after the assigns
  (SYS: is the folder).
- Console lines: `[bootmenu] system folders in <folder>: <n>`, `[bootmenu] system folder: <path>` (or None), the lines of the folder disk
  ("Folder disks" above). In the Shell: `Not found: system folder <path>`.

Tested:

| Start | Test material |
|---|---|
| from a folder of the AmigaDOS partition (sysfolder) | Workbench 3.1, ClassicWB ADVSP and ClassicWB OS 3.9, each from its folder |
| from a folder of the Mac's HFS partition (macfolder) | Workbench 3.1 |
| from two folders of one HFS partition of 700 MB (2026-12-25, qemu) | two installations of some 90 MB each |
| through C:SystemFolder, startup disk without the folder filesystem, from a folder of either partition (2026-12-25, qemu) | a small installation |

Limits:

- Through C:SystemFolder the partition is the disk on Workbench and SYS: an assign; programs that ask for the name of the boot volume get
  that of the partition.
- An installation that names its volume in its scripts (not SYS:) needs a drawer with the name of that volume.
