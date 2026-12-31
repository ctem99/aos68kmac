# Loader: boot path, other Macs, disk driver

Stage 1, gate, stage 2, other Macs, Mac disk driver, restart, expected serial output, Shut Down. Index: ../README.md.

## Principles

- The Mac ROM starts the disk as it starts a Mac OS disk, through the driver partition and the boot blocks: no Mac OS is needed on the disk.
- The Kickstart's register write sites are rewritten in its RAM copy by the cartridge's early hook (cart/vecs.c vecs_early), so that they take no trap: DISABLE and ENABLE become a JSR to a
  stub, writes to plain registers go to the cells' alias, writes with side effects become Line-A sites. A CLR to a register with side effects, a "(An)" source and a write
  that the rules do not find stay on the trap (cartridge.md "Cartridge", "Line-A sites").

## Boot path

| Step | What runs | Source |
|---|---|---|
| ROM | Loads the driver partition (the disk driver, macdrv/macdrv.S) and runs the boot blocks of the Apple_HFS partition through it; when they return, goes on to the next startup device | Mac ROM (SuperMario StartBoot.a, SCSIBoot.a) |
| stage 1 | Boot blocks: NewPtr, READ CAPACITY(10) of the boot drive (2048-byte CD blocks served as 512), SCSI READ(10) of the payload (SCSI Manager, EMILE method); when that fails, stage 2 alone from the invisible file "Loader" of the HFS volume through the boot drive's driver; JSR to stage 2, return to the ROM when it returns | stage1.S |
| gate | 68000 code, first in stage 2: the model (Gestalt or the ROM checksum), CPU, MMU and ROM checksum from low memory, the ROM header and Gestalt. Supported family: 32-bit addressing set (PRAM, restart) when needed, then stage 2 goes on. Any other Mac or emulator: message on the screen, Macintosh profile when asked, return to the ROM ("Other Macs") | gate.c, stage2.S |
| stage 2 | Serial banner and machine facts, PTEST identity checks, physical RAM chunks (PTESTR per page, HWINFO[24..40]), memory layout and boot tables (memmap.h), CLUT, then takeover: interrupts off, VIA1/VIA2 quiet, GLUE A/UX mapping, caches and MMU off, copy into the block, chip RAM, $C00000 memory and Picasso96 board memory cleared ("Memory at the first start"), MMU on, jump $F800D2 | stage2.c, stage2.S, memmap.h |
| stage 2, further displays | After the main screen's mode is set: each other slot (0, 9-$E) with an enabled video sResource, at most four. The card's own driver is opened (_Open with an SEBlock, as the Mac ROM does for its startup screen) and set to the monitor's resolution at the deepest of 32 and 16 bits, or 8 bits where the colour chip is known; its interrupt is turned off, the picture cleared to black, and the record put into HWX[20], [21], [24..63]. A display that fails is left out with a log line; with 24-bit addressing none is opened. Nothing is written to PRAM or to a card | s2video.c, boards.h |
| stage 2, chip set display | With Chip Set Display: Second (bootmenu.md "Chip Set Display") and V (ADB $09) not held: the first further display becomes the screen the cartridge draws on (HWINFO[3..7], [43]; HWX[21]), and the main one, cleared to black, takes its record at HWX[24] with BRF_SWAPPED, in the mode it is in. Parameter RAM is not written | s2video.c, boards.h |
| stage 2, game pads | Last before the takeover, through the Mac's ADB Manager: the pads known by their handler ID and original address are looked for, switched to their pad mode and, where one holds the keyboard's address 2 or the mouse's 3 beside a second device of that kind, moved to a free address (8 to 14), the keyboard or mouse to its own. The first one found goes to the cartridge in HWINFO[22] bits 8-15 (address, type). The only keyboard and the only mouse are left as they are. Test build with a pad made of qemu's second mouse (`-device adb-mouse`): `make S2FLAGS=-DPADSIM=<type> O=out/s2pad` | s2pad.c, pad/pad.h |

- Parts that run after the takeover: cartridge.md "Cartridge".
- Kickstart started by stage 2: always the payload's, the built-in one. A file of Devs/Kickstarts saved as the choice is put in its place by the drives
  module before DOS, and exec restarts with it (bootmenu.md "Kickstart files").

## Use

| Requirement | Extent |
|---|---|
| Machine | Quadra 800, Quadra 610 or 650, Centris 610 or 650 (Gestalt machine types 35, 53, 36, 52, 30; 51 and 59, two more numbers of the same board in the ROM's table, not tested); every other Mac: message, return to the ROM ("Other Macs") |
| RAM | at least 8 MB: chip RAM, the 1 MB block and fast RAM (memory.md "Memory layout") |
| Image file name | HDxy_512.hda: SCSI ID x, LUN y, 512-byte sectors (BlueSCSI naming); installer CD: CDx at the beginning; x: 0 to 6 ("SCSI ID of the startup disk") |
| Floppy drive | empty |

- Mac in 24-bit mode: on the supported family only, the gate sets 32-bit addressing in PRAM ($8A |= 5, as EMILE does) and restarts the Mac once
  (ROMBase+$0A ReStart at interrupt level 7).
- Serial: 9600 8N1, the same text on both mini-DIN-8 ports (modem = SCC A, printer = SCC B).

Keys:

| Key | Held | Effect |
|---|---|---|
| P | at the Mac startup or during stage 2's 3 s countdown | Macintosh profile (diagnostics.md "Machine reports") |
| F | the same | Full Check, Macintosh part (diagnostics.md "Full check") |
| D | the same | hardware test (diagnostics.md "Hardware test") |
| M | at the Mac startup only: read once, at the start of stage 2, not in the countdown; goes before P, D and F | the Mac's next startup disk (Mac OS); neither the disk nor the startup disk chosen in PRAM is written, and the next startup without the key is AmigaOS again |

Countdown picture (s2boing.c; stage2.c splash_*): the ball of Commodore's demo Boing! (1984), bouncing in its room. Code: in stage 2 on the startup
disk alone. Drawn while the Mac ROM still runs.

| Subject | Data |
|---|---|
| Start | stage 1 reads stage 2 first (76 KB) and calls it after each further 32 KB (stage2.S, early): the picture is shown while the rest is read |
| End | 3 seconds after its first frame; until then beside the checks and the settings |
| Rate | one frame of the demo's per tick of the Mac's (60.15 a second for 60); a tick in which the ROM is busy is made up for at the next |
| Size | 480 x 360 on every screen, the room in the middle, one pixel of the picture one of the screen's, the wall continued round it; the demo's sphere, shadow and room worked out for that size at the start, not enlarged from its 320 x 200 |
| Work memory | behind the payload |
| Colours | seven places of the colour table changed, chosen through the driver's gamma table (cscGetGamma); a message box keeps its black and white |
| 1 bit a pixel | wall one black in four, shadow three in four, lines and the ball's red black; the same on black and white screens, without finer greys |
| 24-bit addressing | drawn until the gate restarts the Mac in 32-bit addressing, where it begins anew |
| Not begun | with M held; on a screen smaller than 480 x 360 |
| Sound | none |

Checked (2026-12-25), not on a real Mac:

- position, turn and colours against 240 frames of the running demo;
- the drawing alone on a 68k core at 1, 2, 4, 8, 16 and 32 bits (640x480) and at 512x384 to 1152x870, eight pictures each: equal to the pixel to a
  reference written apart from it;
- qemu at 640x480x8, under -icount shift=5 (32 ns an instruction): 174 of 179 frames drawn, each equal.

Without that picture stage 2 paints black bands near the top of the screen as it progresses:

| Band | State |
|---|---|
| 1 | screen found |
| 2 | checks passed |
| 3 | takeover |
| a fourth, below them | Macintosh profile written (diagnostics.md "Machine reports") |

A failed precondition (less than 8 MB of RAM, a memory map without identity-mapped RAM, a damaged payload) shows a message box
("Not started: Kickstart (...)"). The Mac then starts from its next disk; the serial output states the reason.

### SCSI ID of the startup disk

SCSI IDs of the startup disk, hard drive or installer CD: 0 to 6; 7 is the Mac's own. The disk that the Mac ROM started from is known by its driver:
BootDrive's drive queue element, its driver's reference number ~(32 + ID) (stage1.S). Stage 2 reads the settings block, the report table and the
hardware test from that ID and hands it on in HWINFO[16]. The cartridge and its modules use that ID:

- AmigaOS partitions of the startup disk: mounted first, DH0: on, at boot priority 0; those of the other disks follow in SCSI ID order at priority -10
  (cart/scsi.c boot_pri_for). A partition with the name and date of one on the startup disk is not mounted;
- its Mac volume: unit 8 of macscsi.device;
- the module table, the settings, profiles and drives records, the reports, the save states and the saved games of the chip set CD32: read and written
  there, on no other disk made by these tools.

Choice of the disk started from, by the Mac ROM (System 7.1 source, OS/StartMgr/StartSearch.a and OS/SCSIMgr/SCSIBoot.a; Inside Macintosh:
Operating System Utilities, 9-4):

| Order | Disk | Source |
|---|---|---|
| 1 | the floppy disk, and the default startup device: the driver reference number in parameter RAM $7A ($78-$7B, GetDefaultStartup), which the Startup Disk control panel sets (Operating System Utilities, 9-9) | EmbarkOnSearch, IsItFloppyOrDefault |
| 2 | with neither: any disk with a driver and boot blocks, from ID 6 down to 0, as the drivers were loaded | FindStartupDevice, SCSILoad |

- Parameter RAM that is not valid is initialised by the ROM with $FFFFFFDF at $78 (read in qemu): the default startup device is then ID 0. A disk at
  ID 0 without a Mac driver (an AmigaDOS volume without a partition map, an ADF image, an empty drive) is passed over.
- With no drive at the default ID the ROM waits for one for the time in parameter RAM $01, bits 0-4, 20 s when that is 0 (WaitForPollDrive), and
  then sets bit 7 there: the later starts do not wait.
- Two startup disks on one bus: the one named in the Startup Disk control panel is started from, whatever its ID.
- Command-Option-Shift-Delete held while the drivers are loaded: the driver of the default startup device is not loaded (LoadSCSIDrivers), and the
  search goes on with the other disks, from ID 6 down.
- Parameter RAM is not written by the loader for this.

Checked in qemu with the Quadra 800's ROM (2026-12-26), one start each:

| Drives | Default startup device | Result |
|---|---|---|
| one startup disk at ID 0, 1, 2, 3, 4, 5, 6 | ID 0 (blank parameter RAM) | started from; the Workbench picture the same in every pixel, the snapshot of HWProbe written to it |
| one at ID 0 to 6, a second three IDs on | the first | settings saved from the Early Startup Control on the first and read back at the next start, the second's Macintosh part unchanged |
| startup disks at 0 and 3 | ID 0; ID 3 | 0; 3 |
| startup disks at 2 and 5 | ID 0 (none there); ID 2 | 5; 2 |
| two copies of one disk at 1 and 4 | ID 4 | 4, the other's partition not mounted |
| an AmigaDOS volume at 0, an ADF image at 1, an empty drive at 2, a startup disk at 6 | ID 0 | 6 |
| the installer CD at 3, 0, 6, 1, the drive installed on at 0, 5, 2, 6 | ID 0; with a third startup disk on the bus the CD's | the CD; then the drive alone, and beside the CD as the default startup device |
| a startup disk without AmigaOS partitions at 5, volumes at 0 and 1 | ID 0 | 5; a save state written to its file "State 1" and loaded after a new start |

- Without a drive at the default ID the first start stands 20.6 s after the Mac's reset before the search goes on, the next one not at all.
- Keys in qemu: they do not reach the ROM's key map before the drivers are loaded. With the map set by the debugger where the ROM reads it (ROM offsets
  $1488 and $1562), a disk at ID 3 is started from instead of the default at ID 0, and the other way round.

### The restart

mac_restart (mactrap.inc) raises the interrupt level to 7 and jumps to ROMBase+$0A, as the ROM's own restart does (ShutDownMgr.a ShutRestart). Callers:
the gate (32-bit addressing), Display Mode. It quiets no device, because the ROM (checksum $F1ACAD13; addresses at $40800000) does so at level 7,
before it lowers the level for the first time at $40800848:

| Order | What the ROM does | Where |
|---|---|---|
| 1 | caches invalidated and off, MMU off, RESET (the reset line of the devices and NuBus cards) | $40804052, $4080009C |
| 2 | VIA1 and VIA2: ports, control registers, interrupts off (IER $7F); an ADB reset is preset in VIA1's shift register | Universal.a InitVIAs |
| 3 | SCC, which interrupts the processor without a VIA: hardware reset of both channels, its interrupts off (WR9 $C0, WR1 and WR15 0); then floppy, SCSI and sound chip | $40800A30, called with the others from $40804230 |
| 4 | VIA1 and VIA2 interrupts off once more; slots, SONIC, SCSI and sound reach the processor through VIA2 only | InterruptHandlers.a DisableIntSources, $40809F4C |
| 5 | timing calibration: the first code with interrupts open; it needs VIA1 timer 2 alone | StartInit.a SetUpTimeK, $40800800 |

Read in qemu:

| Place, condition | State |
|---|---|
| the gate's jump | VIA1 IER $27; VIA2 IER $02 with IFR $79 (interrupts allowed); SONIC in its software reset (CR $94, IMR 0) |
| the calibration that follows | both IER 0 |
| the SCC's interrupt line | down |
| the gate's jump, interrupts of the VIAs or of SONIC left on and pending by the debugger | the start goes on |
| the gate's jump, an SCC interrupt left on | the start stops with error 13 (uninstalled interrupt) |

Cause of the last row, in qemu: its RESET resets no device, and its SCC keeps the interrupt line up after WR9 $C0. On a Mac the line is expected to drop
(not tried there).

A start that stands before "stage 2 loader" with the ROM's error 1 (word at $AF0; the processor at $4080280E-$40802812) is a fault of qemu alone:

- The calibration's first loop, 65536 empty DBRA, lasts 6 ms on the Mac (derived from its TimeDBRA, $2A00 turns in 1 ms), and timer 2 ends it after 1 ms.
- In qemu the loop is over sooner. If timer 2's interrupt then comes before the next loop is set up, the ROM takes the wrong entry of its table and
  jumps to $40801576.
- Occurrence: rare, on a loaded host; possible at every start of the ROM, the one at power on included.
- Repair: qemupatches/qemu-via-timek-hold.patch holds timer 2 during that loop.

## Other Macs

Scope: every 68k Mac and emulator that starts from the disk; the disk is safe on each of them. The gate (gate.c) runs before any 68020 instruction and
before any hardware access. It reads low memory, the ROM and Gestalt (only where the ROM has the trap), and writes RAM and the frame buffer the ROM set
up. On a machine outside the supported family it draws, in Kickstart's topaz 8, a box in the middle of the screen:

    Macintosh IIci is not supported yet.
    Startup continues with the next disk.

- A third line, "The ROM differs from its checksum.", appears where the ROM in memory does not match its checksum (an emulator that patches the ROM).
- With P held at the Mac startup or the report table's flag set, the Macintosh profile is written before the message (diagnostics.md "Machine reports"; 68000
  code as well).
- The message stays 5 s, or until a key or the mouse button goes down (KeyMap, MBState). Then the boot blocks return to the ROM. The ROM gives up this
  disk (no System file on its HFS volume) and starts from the next startup device, as with a disk that does not start.
- Frame buffer: MainDevice's PixMap with Color QuickDraw, else ScrnBase. In 24-bit mode the address is
  drawn through its low 24 bits when they lie above 24-bit RAM (SE/30, Classic II, IIci, IIcx, IIsi, LC
  II: QuickDraw's own 24-bit address), through the slot's 24-bit window for $Fs000000-$Fs0FFFFF (Quadra
  700/900/950, IIfx), and otherwise after _SwapMMUMode to 32-bit with interrupts off, back to 24-bit
  before the wait.
- Model name: Gestalt machine type (gate.c table), or the ROM checksum on ROMs without Gestalt
  (Plus, SE, Classic, II, IIx/IIcx/SE/30, Portable).
- Stage 1 fallback: when the SCSI Manager read of the payload fails (an emulator without SCSI, a disk on another bus), stage 1 reads only stage 2 from
  "Loader" through the boot drive's driver; on the supported family the gate then shows "Not read: Kickstart (SCSI Manager error n).".
- Font: a table in stage 2's own bytes (gate.c gate_font, 95 characters of 8 bytes; stage2.S header +60 gives its
  offset), zeros in stage2.bin. mkimage.py fills it at image time with topaz 8 of the ROM the image is made with
  (rom_parts, fontgen.py glyphs), in the payload's stage 2 and in "Loader", so the fallback has it as well.

| n | Failed step |
|---|---|
| 101 | NewPtr |
| 102 | SCSIGet |
| 103 | SCSISelect |
| 104 | SCSI command/read |
| 105 | SCSI status |
| 106 | payload magic |

Status for test beds, in ApplScratch; the takeover clears it with chip RAM:

| Address | Contents |
|---|---|
| $A78 | 'S1' and stage 1's error, then 'S2' and the gate's status |
| $A7C | the Gestalt machine type ($FFFFFFFF without Gestalt) |
| $A80 | CPUFlag and the ROM version word |

| Status of the gate | State |
|---|---|
| 1 | identified |
| 2 | supported |
| 3 | restart for 32-bit addressing |
| 4 | message |
| 5 | Kickstart not read |
| 6 | returned |
| 7 | returned with the Macintosh profile |
| 8 | precondition failed |
| 9 | takeover |
| 10 | M held |

## Memory at the first start

The Mac ROM leaves its RAM test's pattern ($6DB6DB6D, $B6DB6DB6, $DB6DB6DB) in all RAM it did not use. A program that reads memory it never wrote then
follows addresses that lead nowhere. The first start after the Mac's therefore clears that memory:

| Memory | Cleared by |
|---|---|
| chip RAM, exec's $C00000 memory, Picasso96 board memory | stage2.S mmu_switch, the last step of the takeover: in the block, after the last copy out of the payload buffer and without a stack, because the payload buffer lies in chip RAM (qemu, 8 MB: $00022150-$00198CF0) |
| fast RAM | cart/vecs.c add_fast_ram: each range before exec gets it, also the part the fast RAM limit leaves out |

- Not cleared: with 24-bit addressing the memory above 16 MB, which that mode does not reach.
- Not at a ColdReboot, nor at the restart for a Kickstart file (boot count HWINFO[13] above 1): what exec finds again there (KickMemPtr, KickTagPtr,
  RAD:, floppy images) lies in this memory.
- Time: MOVE16, 8 clocks a line of 16 bytes (M68040 UM 10.5 note d), without wait states: calculated at 40 MHz 0.1 s for 8 MB, 0.5 s for 36 MB, 1.8 s
  for 136 MB.

## Disk driver

macdrv/macdrv.S (out/macdrv.bin, 1456 bytes): the driver in the driver partition. The Mac ROM loads it from the startup disk and from every other disk
whose map names it. The ROM, stage 2's Macintosh profile and Mac OS read and write the disk's Apple_HFS partitions through it.

Apple_HFS partition: made by hfswrite.py (mkimage.py hfs_volume: the report files, "Loader", the save states' slot files). The libhfs of hfsutils leaves
each fork's first allocation block in the catalog records (filStBlk, filRStBlk). hfswrite.py leaves both zero, since fsck_hfs otherwise reports the new
volume as corrupt ("Reserved fields in the catalog record have incorrect data").

- Driver partition: blocks 64-95 hold out/macdrv.bin as the "Macintosh" Apple_Driver. `make DRIVER=<disk image>` copies
  the driver partition of a disk image instead (Makefile DONOR: an A/UX 3.1 disk image).
- Entry (SuperMario OS/SCSIMgr/SCSIBoot.a OpenIt, OS/SCSIMgr4pt3/BootItt.c LoadDriver): an old-style "Apple_Driver" named "Macintosh", entered at its
  first byte with D5 = SCSI ID and A0 = the first Apple_HFS map entry. The Plus ROM passes the map's first entry instead (its buffer of block 1): an
  entry of another type makes the driver read the map (blocks 1 to pmMapBlkCnt) for the first Apple_HFS entry. Checksum: in the map entry (pmBootSize,
  pmBootCksum; mkimage.py drv_checksum). Assembled for the 68000 (the Plus, SE and Classic ROMs enter it as well).
- Installation: _DrvrInstall at refNum ~(32 + ID), the DCE pointing at the driver in the system heap,
  opened; the HFS partitions added to the drive queue (_AddDrive), each with a drive number above every one in
  use (at least 5), the one the ROM passed first, then the others in the order of the map (the map's blocks 1 to pmMapBlkCnt are read);
  Prime and Status take the partition from ioVRefNum, the drive number; write protected on a CD-ROM drive (INQUIRY peripheral type 5).
- Block size: READ CAPACITY(10). Drives with 1024-, 2048- or 4096-byte blocks (CD-ROM, magneto-optical)
  are served in 512-byte blocks: whole blocks straight to the caller's buffer, parts of a block through a
  bounce buffer (a write reads, changes and writes back the block). The map entry the ROM passes is in the
  drive's own blocks.
- Transfers: READ(10)/WRITE(10) of up to 128 logical blocks per command; SCSIRBlind/SCSIWBlind with a
  transfer instruction block of one scInc per logical block and scLoop, so the SCSI Manager waits for the
  target at every block boundary. A failing blind transfer switches the drive to SCSIRead/SCSIWrite, with
  one scInc of the whole count. The Plus ROM ($0075) gets polled transfers from the start: the Plus has no
  blind-transfer handshake, and in MAME's macplus a blind read loses a byte at the block boundary and the
  polled scLoop ends one byte short.
- CHECK CONDITION: REQUEST SENSE, then the command again (3 attempts).
- Mounting: the ROM mounts the volume it boots from. For every partition that no volume is mounted from, the driver posts a disk-inserted event the
  first time SystemTask calls it (accRun, dNeedTime in dCtlFlags, cleared then), and Mac OS mounts the volume. Seen in qemu with Mac OS 7.5.3: without
  that event no volume of a second disk with this driver was mounted; with it all are (test cdformat).
- Device Manager calls: Prime (read, write; 512-byte aligned positions and counts), Control killIO, Status drvStsCode; every other call answers
  controlErr/statusErr.

Measured against the A/UX 3.1 driver (qemu 11.1.2, Quadra 800 ROM, 64 MB; two runs each; `make S2FLAGS=-DDRVBENCH O=out/drvbench`: stage 2 reads the HFS
partition through the boot drive's driver, timed with Ticks); not measured on a Quadra 800:

| | A/UX 3.1 driver | macdrv |
|---|---|---|
| Size | 4994 bytes (10 blocks) | 1214 bytes when measured; present driver 1456 bytes (3 blocks) |
| Mac startup to stage 2 (Ticks) | 39 | 39 |
| Reads of 64 KB (16 MB) | 2254-2313 KB/s | 4915-5067 KB/s |
| Reads of 512 bytes (1 MB) | 1204-1228 KB/s | 1498-1536 KB/s |

macdrv with polled transfers (SCSIRead) reads 2254 KB/s in 64 KB requests and 1059 KB/s in 512-byte requests: the A/UX driver's figures match polled
transfers.

## Expected serial output

    ==== stage 2 loader v0 ...
    [s2] ... machine facts ...
    [s2] display: slot C sRsrc 80 mode 81 640x480x32 row 4096 at $FC001000 colours 0     (a line per further display; colours: boards.h BRK_*)
    [s2] Not used: display in slot C (no mode)      (one left out: no mode, no driver, open or mode with the error, address)
    [s2] Chip Set Display: Second, 640x480x32 at $FC001000; Main for Picasso96, at $F9001000      (with Second saved)
    [s2] Chip Set Display: Main (V held)            (Second saved, V held)
    [s2] ADB pad: none                              (or its name and address: Gravis Blackhawk, address 8)
    [s2] taking over in 3 s ......
    [vecs] cartridge early hook (exec coldstart), boot #01
    [vecs] ICR reads rewritten to read-clear stubs: 02, DISABLE/ENABLE to stubs: a1, plain-register writes to the alias: dd
    [vecs] resident init: fb ...
    [vecs] MMU on: custom-chip writes trapped (D2), blitter emulated
    [vecs] first VIA1 tick via vector offset 078 (level 6: GLUE A/UX mapping)
    [vecs] frame ... cop2 00035fe8 ...         (strap's insert-disk view)
    [hb] t ... frame ... wr ... blit ...       (every 5 s, up to 1 s later after a line that has not ended; sent a character a tick)

Screen after it: Kickstart 3.1's insert-disk picture (purple background, rainbow checkmark, disk going into the drive).
A boot # that keeps counting up: exec restarts repeatedly; reason in the [exc] / [alert] lines.

## Shut Down

| Subject | Data |
|---|---|
| Build | `make shutdown`: out/ShutDown (with O=, in that directory: out/release/ShutDown for "make RELEASE=1 parts") |
| Installation | `python3 -I amiga/install.py <hdf> [--build <dir>]`: on a Workbench volume as C:ShutDown and as the Workbench tool "Shut Down" in the root drawer |
| Function | flushes and inhibits every disk filesystem, then switches the Mac off through VIA2 port B bit 2 (soft power, as Linux via_shutdown and qemu's q800) |
| Mac without soft power | a plain screen with "The Macintosh can be switched off." after 2 s |
