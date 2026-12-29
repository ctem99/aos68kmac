# Devices: keyboard and mouse, game pads, SCSI transfers, disk cache, disk image files

ADB keyboard and mouse mapping, block transfers and disk cache of macscsi.device, diskimage.device. CD-ROM and Mac HFS units of macscsi.device: cd-hfs.md. Index:
../README.md.

## Keyboard and mouse (ADB)

| Mac | Amiga |
|---|---|
| Command | Right Amiga (ADB keyboards send one code for both Command keys) |
| Option | Alt |
| F11 | Left Amiga |
| Help | Help |
| Del (forward delete) | Del |
| F1-F10, keypad | the same |
| Control-click; second mouse button (two-button ADB mice, qemu) | right mouse button |

| Keys | Function | Document |
|---|---|---|
| Command-Control-J | joystick layer on and off | bootmenu.md |
| Command-Control-O | status overlay | diagnostics.md |
| Command-Control-S, Command-Control-L | state saved and loaded, under WHDLoad | cartridge.md "Save states" |
| Command-Control-Shift-1 to -4 | state saved into a file on the startup disk | cartridge.md "Save states" |
| Command-Control-1 to -4 | state loaded from there | cartridge.md "Save states" |
| Control, Command and F11 held together (Ctrl-Amiga-Amiga) | restart | below |

The J, O, S, L or digit press and its release do not reach the Amiga. Test cartridge that logs every key and mouse-button change on the console
(cart/adb.c): `make KEYLOG=1 O=out/keylog`.

Ctrl-Amiga-Amiga restarts the machine as a ColdReboot does: the disks in the drives and RAD: stay. The cartridge does it in its VIA1 tick (cart/adb.c
key_event, adb_tick; cart.S goaway), so it works in every program, also one that has taken the machine over; only one that keeps the processor at
interrupt level 7 holds it off. A SCSI command under way ends first. Where it does not end within 2 seconds, because a program has stopped the task it
belongs to, the SCSI bus is reset and given 500 ms. A file being written at that moment is cut off, as on an Amiga. A program gets no warning before
the reset (the keyboard's code $78).

An ADB transaction goes on only with VIA1's shift register interrupt. One that gets none for 64 ticks (16.3 ms) is given up and the polling starts
again (cart/adb.c ADB_WAIT; the longest real Talk takes 11.2 ms). Keys and buttons held stay as they are; what the transaction carried is lost.
`HWProbe CART` shows the count, "Transactions given up (no interrupt)"; in qemu it stays 0 (test adblost makes one on purpose).

## Game pads (ADB)

An ADB game pad or joystick connected at the Mac startup is the joystick on the Amiga's port 2, without a setting.

| Subject | Data |
|---|---|
| Read by | programs under AmigaOS and those that take over the machine: JOY1DAT, CIA-A PRA bit 7, POTINP, the CD32 pad's serial protocol, lowlevel.library's ReadJoyPort(1) |
| Buttons | by the Joystick Layout (bootmenu.md, Joystick Options): 1 Button red; 2 Buttons red and blue; CD32 all |
| Keyboard | the keys stay keyboard keys; the joystick layer's keys work beside the pad when that is on (Command-Control-J) |
| Stick | a direction from half of the way on |
| Pippin's trackball | not a mouse here |
| Source of the replies | https://github.com/lampmerchant/tashnotes, macintosh/adb/protocols, measured on the devices by its authors |
| Not tested | every pad on a real Mac |

| Pad | Directions | Red | Blue | Green | Yellow | Play | Forward | Reverse |
|---|---|---|---|---|---|---|---|---|
| Gravis GamePad | pad | red | blue | green | yellow | | | |
| Gravis MouseStick II | stick | trigger | top circular button | bottom circular button | left button atop | right button atop | | |
| Gravis Blackhawk | stick | trigger | thumb button | lower button | base button | | | |
| Gravis Firebird | stick or hat | trigger | middle button | upper button | lower button | | | |
| MacAlly JoyStick | stick | front trigger | top trigger | | | | | |
| Microsoft SideWinder 3D Pro | stick or hat | trigger | top button | top side button | bottom side button | top left base button | top right base button | bottom right base button |
| Pippin controller | pad | red | blue | green | yellow | circle | right shoulder button | left shoulder button |

- Found by stage 2 (s2pad.c) while the Mac's ADB Manager runs, and switched to its pad mode there. A pad that imitates a mouse or a keyboard (all but
  the MacAlly and the SideWinder) counts only when a second device of that kind is connected: a pad that is the Mac's only pointing device stays its
  mouse. The first pad found is taken; a further one is not looked for.
- Addresses: the cartridge's driver asks the keyboard at address 2 and the mouse at 3. A pad there goes to a free address of 8 to 14, and the keyboard
  or mouse that the Mac ROM had moved away for it goes back to 2 or 3. Console: "[s2] ADB pad: <name>,
  address <n>", "[s2] ADB pad: none", or "[s2] ADB pad: none (no answer from the ADB Manager)". HWINFO[22] bits 8-11
  hold the address, bits 12-15 the type (pad/pad.h).
- Read by a module of the startup disk, pad/pad.c, loaded only when a pad was found (cartridge.md "Game pad module"). Mouse, pad and keyboard are asked
  in turn, then there is a pause of 24 ticks from the keyboard's Talk on (6.1 ms; cart/adb.c PAD_WAIT). A reply without data leaves everything as it
  is.

## A second stick, and sticks 3 and 4

Setting: box Ports of the Joystick Options (bootmenu.md), a place for the game pad and one for a second set of keys. Default: the pad on port 2, no
second keys.

| Place | Where a program reads it |
|---|---|
| Port 2 | JOY1DAT, CIA-A PRA bit 7, POTINP bit 14; the pad's serial protocol and ReadJoyPort(1) |
| Port 1 | JOY0DAT, CIA-A PRA bit 6, POTINP bit 10, instead of the mouse: from the stick's first press until a mouse button is pressed |
| Stick 3 | the four-player adapter on the parallel port: CIA-A PRB bits 0-3 (up, down, left, right), fire on SEL (CIA-B PRA bit 2) |
| Stick 4 | the same adapter: CIA-A PRB bits 4-7, fire on BUSY (CIA-B PRA bit 0) |

| Second key | Function |
|---|---|
| W | up |
| S | down |
| A | left |
| D | right |
| left Option | red |
| left Shift | blue |

- The second keys are joystick keys while the joystick layer is on (Command-Control-J), and keyboard keys otherwise.
- The adapter has one button a stick; its lines are low while held (adapter: FourPlayerGames_EN.pdf on Aminet). With nothing held its lines read 1, as
  those of a port with nothing on it.
- Paddles: POTGO's START bit counts POT0DAT up, a line a count, to the place of the mouse (0 to 255 each way, kept at the ends). Port 2 has no paddles;
  POT1DAT stays 0.

## SCSI chip clock (53C96)

Clock conversion factor and selection timeout registers: set by the chip's clock, measured once per start at the chip's first set-up, before the drives
are searched (espclk.h; macscsi.device and the hardware test).

| Subject | Data |
|---|---|
| Rule | "All timings longer than 400 ns depend on this register correctly agreeing with the CLK frequency" (NCR 53C94/95/96 data sheet, February 1990, "Clock Conversion") |
| Quadra 800, board | 20 MHz through R103 or 40 MHz through R101, one of the two fitted (drawing 051-0063 rev. C, sheet 16) |
| Quadra 800, ROM $F1ACAD13 | factor 5, timeout register 167, the values for 25 MHz ($D1E3C, $D1E42; Mac OS source SCSIMgrHW96BIOS.a) |
| Linux mac_esp.c, NetBSD | 16.5 MHz |
| Values the ROM leaves in the chip | not readable: both registers are write-only (data sheet, table 7) |
| Measure | selection of ID 7, the Mac's own ID, with factor 5 and timeout register 16: 655,360 periods of the chip's clock until the timeout, timed on VIA1 timer 2 |
| Duration | 40 ms at 16.5 MHz, 33 at 20, 26 at 25, 16 at 40; bus held: given up after 60 ms; blurred by an interrupt of the processor for more than 0.5 ms: repeated, 3 runs at most |
| No sensible result | the ROM's values |
| Report | console line `[scsi] chip clock`; `HWProbe SCSI`, `HWProbe CART`; hardware test, item "53C96 clock" |
| In qemu | the chip ends a selection without an answer at once, whatever the registers hold: no result, the ROM's values |

| Clock measured | Factor (register 9) | Timeout register | Configuration 3 | Selection timeout | Factor x period |
|---|---|---|---|---|---|
| 14 to 19 MHz | 4 | 126 | $00 | 250 ms at 16.5 MHz | 242 ns |
| 19 to 23.5 MHz | 4 | 153 | $00 | 251 ms at 20 MHz | 200 ns |
| 23.5 to 32 MHz | 5 | 153 | $00 | 251 ms at 25 MHz | 200 ns |
| 32 to 48 MHz | 0 (8) | 153 | $08 (FASTCLK) | 251 ms at 40 MHz | 200 ns |
| none | 5 | 167 | $00 | 415, 342, 274, 171 ms at 16.5, 20, 25, 40 MHz | 303, 250, 200, 125 ns |

Limits of the data sheets: selection timeout 250 ms recommended; factor x period 200 ns or more; Reset SCSI Bus (130 x factor x period) 25 us or more; clock 25 MHz at
most for the 53C96, 40 MHz for the 53CF96, above 25 MHz with FASTCLK set (53CF94/96-2 data manual, Configuration 3).

## SCSI block transfers (macscsi.device)

Block data: blind transfer (cart/scsi.c esp_blind: the 53C96's pseudo-DMA port at $50F10100, a wait for the target at every 512-byte boundary, as
macdrv's SCSIRBlind/SCSIWBlind).

| Case | Transfer |
|---|---|
| Buffer long-aligned | a long at a time, as the Quadra 800 ROM's SCSI Manager does (ROM $408D1FB6 "move.l (a1),(a2)+", $408D20CA "move.l (a2)+,(a1)") |
| Buffer not long-aligned | a word at a time |
| Odd lengths, phase changes, non-block devices, every other phase | polled |
| Block command that fails blind | sent again polled; the drive stays polled |
| HD_SCSICMD | sent once either way; blind only for READ/WRITE (6), (10), (12) to a block device with scsi_Length equal to the blocks named |

Measured in qemu at 64 MB:

| | Polled | Blind |
|---|---|---|
| HWProbe SCSI READ(10), 512 bytes | 120-141 KB/s | 200-211 KB/s |
| HWProbe SCSI READ(10), 8 KB | 232-268 KB/s | 1580 KB/s |
| HWProbe SCSI READ(10), 64 KB | 255-291 KB/s | 2467-2659 KB/s |
| CMD_READ 64 KB | 256-278 KB/s | 2479-2868 KB/s |
| cdinstall test (Workbench 3.1 from the CD, 512 MB disk), qemu start to the return code | 111 s | 58-61 s |
| boot to the CD's DH0 | 9 s | 9 s |

Long moves against word moves, HWProbe SPEED SCSI:

| | Word moves | Long moves |
|---|---|---|
| qemu -icount, CMD_READ 64 KB | 33672 KB/s | 60478 KB/s |
| qemu -icount, CMD_WRITE | 36817 KB/s | 66214 KB/s |
| qemu -icount, 512-byte reads | 11885 per second | 12778 per second |
| host clock (a loaded host, runs alternated), CMD_READ | 630-756 KB/s | 1091-1339 KB/s |
| host clock (the same), CMD_WRITE | 660-951 KB/s | 1087-1172 KB/s |

## Partition units

Unit of macscsi.device that shows blocks of a drive as a disk of its own, block 0 the first of them (cart/scsi.c part_unit, partunit.h).

| Subject | Data |
|---|---|
| Use | AmigaDOS partition (AOS31_FFS entry of the partition map) that ends past the first 4 GB of its drive; the drive has up to 2 TB |
| Reason | FFS of Kickstart 3.1: byte offsets from the start of the unit, 32 bits |
| Unit number | n x 100 + SCSI ID, n from 1 on in the order of the partition map: 100, 200 (ID 0), 103 (ID 3) |
| Mount entry | LowCyl 0, HighCyl from the partition's size; device name DHn as for any other partition |
| Partition that ends within the first 4 GB | the drive's unit (0-6), LowCyl = its place, as before |
| Size of an FFS partition | up to 4 GB |
| Partition map | unchanged: places on the drive |
| Commands | CMD_READ, CMD_WRITE, TD_READ64, TD_WRITE64: offsets from the partition's start; a request that leaves the partition: error 26, nothing moved. TD_GETGEOMETRY: 512-byte blocks of the partition. Medium state, change interrupts, write protection: the drive's |
| HD_SCSICMD | error -3: SCSI commands address the whole drive (units 0-6) |
| Disk image files, Kickstart files and system folders on such a partition | read and written through its unit |
| Other filesystems | 64-bit commands on the drive's unit (0-6), on an image file's unit (16-19) and on a partition unit |

Commands of macscsi.device alone (partunit.h), in 512-byte blocks:

| Command | Unit | Function |
|---|---|---|
| $8001 PU_MAKE | 0-6 | unit of the io_Length blocks from block io_Offset on; its number in io_Actual. The same place: the same unit. Error -4: blocks not on the drive, or no whole blocks of it |
| $8002 PU_PLACE | partition unit | first block on the drive in io_Actual, number of blocks in io_Length |

## 512-byte blocks on drives with larger blocks

Blocks: 512 bytes in the AmigaDOS partitions of the installer CD, 2048 bytes on the CD-ROM drive. macscsi.device (cart/scsi.c rw512) serves such
requests through two read windows of up to 64 KB each (8 KB in all when 128 KB is not free).

- A part of a logical block that no window holds fills the window used longest ago from that logical block on, in one READ(10).
- Size of the fill: what the request needs, at least one logical block, where no window ends there; at least twice the last fill of the window that
  ends there, up to 64 KB.
- Whole logical blocks that no window holds go straight into the caller's buffer.
- A write to the unit, an HD_SCSICMD and a change of the unit's change count drop the unit's windows.

Requests of the cdinstall test (boot from the CD and Install DISK=0 SYSTEMS=1), counted at the device: 2652 reads, 2022 of one 512-byte block, 193 of
72 blocks (the data blocks that one FastFileSystem file header lists), the rest between 2 and 70 blocks; 1976 start inside a 2048-byte block.

| | Before the windows | After |
|---|---|---|
| READ(10) commands to the CD-ROM drive (qemu trace scsi_req_parsed) | 3493 | 797 |
| of them one 2048-byte block | 3066 | 411 |
| Bytes read | 17031168 | 14651392 |
| Copy (modem port "Copying Workbench 3.1" to "Installed") | 5.6-6.1 s (five runs) | 5.1-6.1 s (four runs) |

In qemu the emulated drive has no seek and almost no command time.

## Disk cache

diskcache/diskcache.c, a module of the startup disk (cartridge.md "The chips' module" describes the form), loaded at each cold start by
cart/bootmenu/bm_stub.c dv_stub_init. Setting: Early Startup Control ▸ Memory Options ▸ Disk Cache (memory.md "Memory Options").

| Subject | Data |
|---|---|
| Place | below the units of macscsi.device (cart/scsi.c rw_unit), in blocks of the drive: one copy for the whole drive, its partitions, its Mac volumes and image files on it |
| Unit of memory | lines of 4 KB, a bit for each block of the drive in it; the line used longest ago is taken for new blocks |
| Read | blocks held are copied; the rest of the request is one command, and its blocks are kept |
| Read-ahead | a request of up to 8 KB that begins where one of the last 8 requests ended takes 4 KB more, then 8, 16 and 32 KB; none when that is less than the request still reads itself |
| Past the cache, straight into the caller's memory | a request of 64 KB or more; one of more than 8 KB in a read in order that has gone beyond a quarter of the cache |
| Write | to the drive at once; blocks held are changed after the command has succeeded and dropped after it has failed |
| Background work | none |

What drops the blocks of a drive, before the next one is served (scsi.c dc_stale):

| Event | Place |
|---|---|
| Every command not known to leave the medium as it is: HD_SCSICMD of a program, crash records, save states, the CD32's NVRAM, START STOP UNIT | scsi.c esp_cmd_dir, cdb_keeps |
| CHECK CONDITION: a changed medium, a reset of the drive | scsi.c esp_cmd_dir |
| CMD_CLEAR, CMD_RESET | scsi.c perform |

A drive with a removable medium is asked with TEST UNIT READY once a second while it is read.

Memory:

| Subject | Data |
|---|---|
| Size | a sixteenth of the free fast RAM at the first read, 128 KB to 8 MB in steps of 64 KB; with 64 MB of RAM 3.75 MB; under 2 MB of free fast RAM none |
| Place | the top of a memory region (MEMF_REVERSE), so that the largest free block stays in one piece |
| exec 39 and later | given back whole by a low memory handler (AddMemHandler, priority 50, before libraries are expunged) when an AllocMem of fast RAM finds nothing; taken again 30 s later at the earliest, by the free memory of that time |
| exec 37 | no low memory handlers: a 32nd of the free fast RAM, given back at the next read from a drive when less than its size is free |
| C:Avail | shows the memory as used; Avail FLUSH gives it back |
| WHDLoad | its flush of the memory at the start gives the cache back (without NoFlushMem); nothing is read or written while a program has the machine |
| Save states | not in them (sav.c own_add) |

Counters and switch: the cell D_DCACHE of the diagnostic table (cart/diag.h; HWProbe CART). HWProbe SPEED SCSI measures the drive with the cache
off, and the 512-byte reads a second time with it.

Measured in qemu, 64 MB of RAM, cache of 3.75 MB, one run each, 2026-12-29. Volume: 500 MB, FastFileSystem with 30 buffers, a Workbench with additions; READ
commands to the drive and data read (qemu, AOS_DISK_LOG). The reads that the file system's own buffers answer reach neither column.

| Part | Without | With |
|---|---|---|
| Start, up to S:User-Startup | 2236, 2321 KB | 520, 2495 KB |
| Further, 60 s | 736, 1345 KB | 219, 1469 KB |
| Drawer with 102 icons, first opening | 857, 485 KB | 18, 276 KB |
| The same drawer, second opening | 837, 469 KB | 0 |
| Program of 1.1 MB, first start | 225, 1282 KB | 71, 1350 KB |
| The same program, second start | 161, 1116 KB | 2, 118 KB |

Processor, a loop of CMD_READ from a task, `-icount shift=5`, AOS_DISK_NS=30000; instructions for a request, the wait for the drive (about 940)
included:

| Request | Cache off | Cache on |
|---|---|---|
| 512 bytes, held | 4101 | 2673 |
| 512 bytes, not held, not in order | 4101 | 4755 |
| 512 bytes, in order (8000 requests, 127 commands) | 4090 | 3027 |
| 4 KB, held | 5561 | 4253 |
| 32 KB, held | 18175 | 17800 |
| 36 KB, in order, 3.5 MB | 20026 | 25531: about 38000 up to a quarter of the cache, then as without it |

Size of the limit for long reads: the second start of the program is made of requests of up to 63.5 KB. With all requests above 36 KB past the cache it would
have read 967 KB of its 1116 KB again (the recorded requests worked out on the host).

Time of the guest under `-icount shift=5` with AOS_DISK_NS=1000000, each command answered after 1 ms whatever its length, one run each: from the volume's first
request to S:User-Startup 13.1 s without the cache and 11.4 s with it; from the call that opens a program to its last disk request 0.43 s and 0.30 s at the
first start, 0.26 s and 0.07 s at the second.

Seconds on a real drive: not measured; HWProbe SPEED SCSI gives the drive's and the cache's part.

## Disk image files

Installation: `python3 -I diskimage/install.py <hdf>` (after cdfs/install.py), diskimage.device 52.35 (Aminet
disk/misc/diskimage.m68k-aos.tar.bz2).

| Subject | Data |
|---|---|
| Files | DEVS:diskimage.device and plugins, LIBS:z.library and bzip2.library, C:MountDiskImage and C:MountHDF |
| IDF0: | unit 0, floppy-sized FFS images |
| ICD0: | unit 4, CD images with the filesystem handler |
| Both entries | mounted at boot, empty until an image is inserted |

    MountDiskImage DRIVE IDF0: Work:disk.adf
    MountHDF UNIT 8 HDF Work:partition.hdf      (mounts IHD8:, geometry from the file size)
    MountDiskImage UNIT 4 Work:disc.iso

DiskImageGUI, the window for these units, is a separate extra (install.md "Extras", DiskImageGui; diskimage/install.py install_gui):

| Files | Condition |
|---|---|
| SYS:System/DiskImageGUI of the same archive, with its catalogs; ENVARC:DiskImage/unit_4.xml and unit_5.xml | always |
| SYS:Classes/Images/png.image, titlebar.image (Aminet dev/gui/titlebar_ic); LIBS:screennotify.library (Aminet util/libs/ScreenNotify10) | where the volume has none |

- Window: the units of the mounted entries, one a line. With a line selected, the first two buttons insert an image (through a file requester) and
  eject it.
- Requirement: the volume's ReAction or ClassAct classes (diskimage/install.py CLASSES). Without requester.class the program ends with "Failed to open
  class 'requester.class'" (qemu, 2026-12-25). InstallExtras gives the extra as `open` there.
- The tool type CX_POPUP=yes of its icon opens the window. Started without the icon beside it the program stays hidden until its hot key,
  ctrl alt d. DONOTWAIT is taken out of the icon: nothing starts it at boot.
- expat.library, which its guide asks for, is not installed. The window, inserting and ejecting work without it; its settings for a unit and the
  plugin for DMG images need it.
- With FBlit 3.79 running its window opens and stays (qemu, 2026-12-25). fblit.library 1.0 reads the BitMap of every ClipRect of the layer, also of
  those without one, and takes the previous contents of the memory. With the Mac ROM's pattern there the program ended in an access fault, so memory is
  cleared at the first start (loader.md "Memory at the first start").
