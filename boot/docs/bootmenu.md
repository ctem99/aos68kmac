# Early Startup Control

The menu module, its layout, the capability table, ghosting and Automatic, Paula levels, profiles, program records. Memory Options and
24-bit addressing: memory.md. Picasso96 Memory: p96.md. CPU Options: cartridge.md. Floppy Options:
floppy.md. Hard Disk Options: drives.md. Kickstart Options: "Kickstart files" below. Serial Options: serial-midi.md. Index: ../README.md.

## Early Startup Control and boot settings

With the mouse button held while Kickstart starts (from the loader's countdown on; stage 2 hands the
button state over in HWINFO[22]), the fork of Kickstart 3.1's Early Startup Control (cart/bootmenu/,
built from the v40 bootmenu.c with GCC, replacing the ROM's "bootmenu" module) opens. Its
own entries and words are Commodore's, the screen and the places the port's ("Layout"); added: Hardware Options (Chip Set OCS/ECS/AGA/CD32/Chunky (cartridge.md "Chip set CD32", "Chip set Chunky"), Agnus PAL/NTSC ("NTSC chip set"), CD Audio: a disc's music by Mac Sound or by the CD-ROM Drive (cartridge.md "Chip set CD32"), Memory: the
setting in effect and Memory Options..., Floppy Options..., Hard Disk Options..., Picasso96 Enabled/Disabled, Paula ("Paula levels"), Display Updates (Automatic (By Render Time), Every Frame or Every Second Frame: how
often the Amiga display is drawn onto the Mac screen, HWINFO[14], the cartridge's render divisor ("Display Updates Automatic"); the program's
frames, interrupts and beam position stay at 50 Hz), Display Mode: Mac Default or one of the Mac
video driver's resolution x depth modes with 8, 16 or 32 bits that fit in the video RAM, on a Mac with a further display Chip Set Display ("Chip Set Display" below); the line above the buttons says when
Chip Set CD32 is chosen and the boot disk has no file for its saved games: cartridge.md "Chip set CD32", NVRAM), Memory Options
(reached from Hardware Options; Use and Save return there), Joystick Options (keyboard joystick on port 2:
layer, Layout 1 Button/2 Buttons/CD32, keys, presets; Command-Control-J toggles it in AmigaOS;
lowlevel.library ReadJoyPort is redirected for port 1; in layout CD32 the pad's serial protocol answers
programs that clock the pad themselves, cart/adb.c; an ADB game pad needs no layer and uses the Layout, Command-Control-J
toggles the keys alone: devices.md "Game pads (ADB)"; the box Ports gives the pad and a second set of keys their places, "A
second stick, and sticks 3 and 4" there) and Serial Options (debug console, default
baud, Wi-Fi Link Peer, MIDI Clock, Paula Serial: serial-midi.md "MIDI and the serial ports", "Serial link over
Wi-Fi"). Use keeps them in the handoff page HWINFO; Boot ends with ColdReboot, which applies
them. Full Check... opens the Full Check page, whose Restart restarts the Mac into the
Full Check (diagnostics.md "Full check"). Save also writes them to the reserved last block of the AOS31_Payload partition (bootcfg.h),
which stage 2 reads at every Mac startup. Display Mode takes effect there: stage 2 sets the depth
through the video driver (cscSetMode); another resolution of the display's mode family (for example VGA /
SuperVGA) is set as the driver's default (cscSetDefaultMode) and the Mac restarts once into it. A mode
the driver does not offer, or a restart that did not select it, leaves the Mac's mode as it is.
Mac.card offers the mode the Mac runs in to Picasso96: 8 bits CLUT, 16 bits R5G5B5 or 32 bits
A8R8G8B8. With the debug console disabled, stage 2 and the
cartridge print nothing. The mouse button held through a ColdReboot (Boot included) opens the
menu again, as at any reset of an Amiga.

The menu is a module on the boot disk, not part of the cartridge:

- The cartridge keeps a resident stub, RomTag "bootmenu" (cart/bootmenu/bm_stub.c, bm_tag.S; priority
  -50, RTF_COLDSTART, as the ROM's). At cold start it reads the mouse button (CIA-A PRA bit 6) and looks
  for the RomTag the menu leaves for the start after its ColdReboot. With neither it returns, and no
  menu code is loaded.
- Otherwise it reads the module through macscsi.device (no DOS) and relocates it into allocated memory.
  The module is `$(O)/bootmenu.mod`: bootmenu.c linked at 0 (bm_mod.ld), an AmigaDOS load file of one
  HUNK_CODE with HUNK_RELOC32 (p96/elf2hunk.py), 104,056 bytes with its zeroed data (RELEASE=1 100,328).
- Code that only the menu runs is built into the module, not the cartridge (Makefile BMCOBJ): the
  Hardware Diagnostic (cart/diagrun.c) and the file picker's search and load (cart/floppy/adfsearch.c). They
  reach the extension through the call table (bm_calls.h version 8, bm_cart.h), so a menu that is
  not opened costs the cartridge nothing for them. A reboot into the menu (the button held, or the
  menu's own ColdReboot) loads the module with them.
- The stub then calls the module's entry (bm_main, the first byte) with a call table and frees the
  module when it returns. The menu's own path ends with ColdReboot.
- `mkimage.py --menu` puts the module into the payload partition after the part stage 1 loads. The
  module table block, 2 blocks before the settings block, records first block, block count, length
  and checksum of each module (cart/bootmenu/bm_calls.h: index 0 the menu, 1 the drives module of
  drives.md, loaded by the same stub code, 2 the folder filesystem and 3 the filesystem handler for Mac
  volumes, both loaded by the drives module when a system folder needs them, 4 the Kickstart file module, "Kickstart
  files" below, 5 Akiko and 6 the chunky plane, cartridge.md "Chip set CD32" and "Chip set Chunky"). A disk without the module boots on, with the log line
  `[bootmenu] Not loaded: menu module (no module table on the boot disk)`.
- Call table (struct bm_calls, bm_calls.h): everything the menu uses from the cartridge goes through it,
  so the module and the cartridge are built separately. It holds the handoff page (HWINFO), the
  RomTag name the menu leaves for the next start, block I/O on the boot disk (settings block), the
  console, the chip set, the joystick layer, the memory figures, Hardware Diagnostic, the floppy
  drives, the file picker's reader (cart/floppy/fdf.h) and, for the drives module,
  the file units of macscsi.device, the boot nodes' DiagArea and the module loader (version 7), and for the Kickstart
  file module exec's restart code (goaway, version 8). The table
  carries a version and its size.
  An entry is only added at the end, and BMC_VERSION counts up with it.
  A module refuses a table older than its own version.

Capability table (caps.h): what the machine has, for ghosting and the Automatic settings. Stage 2
fills it under the Mac ROM at every Mac startup (s2prof.c caps_fill, the Gestalt and Slot Manager code
of the Mac profile): machine, CPU, FPU, MMU, RAM, video RAM, sound chip (version register) and its
output bits, video chip (DrHW of the enabled video sResource), depths and largest mode, network
sResources, serial ports, floppy drives (.Sony drive queue entries), the monitor (the video sResource
the ROM chose from the sense lines). The takeover copies it to the handoff page at $F7F800, which
ColdReboot keeps. The cartridge adds the SCSI bus as macscsi.device finds it (IDs, peripheral types,
DaynaPORT devices). The menu reads it through the call table (version 2) and logs it on the console
when it opens.

### Ghosting and Automatic (helpers for every page)

What this machine or configuration cannot do is ghosted (cart/bootmenu/bootmenu.c, section
"aos68kmac: ghosting"). Helpers, for every page including later ones:

| Helper | Use |
|---|---|
| `GhostGadget(gd, gadget, ghost, label)` | a whole gadget: GA_Disabled, gadtools' own rendering; after CompletePage, or at creation with GA_Disabled |
| `GhostEntries(gd, gadget, kind, &ng, labels, mask, active)` | single entries of an MX_KIND or CYCLE_KIND gadget: bit n of mask = entry n; ng is the NewGadget the gadget was made from, active the entry it shows. Called right after the gadget is created, before CompletePage |
| `GhostEvent(gd, gadget, &code)` | called by EventLoop for every GADGETDOWN/GADGETUP: a ghosted MX entry is refused (the gadget returns to its entry, TRUE), a cycle gadget moves on to the next entry it can take in the direction it was turned (FALSE, code corrected) |
| `capVideo()`, `capSerial()` | capability checks on the capability table (no table: TRUE) |

- Single entries are drawn over with Intuition's ghost pattern ($8888/$2222, pen 1, JAM1). The pattern is
  drawn after every refresh of the page (CompletePage) and after every event on the gadget. PreparePage
  forgets the registrations of the page before (at most 8 per page).
- An entry that cannot be chosen is never shown as the active one: the page shows the entry that
  takes effect instead (Picasso96 without a video chip: Disabled).
- In use: Serial Options... without a serial port (whole gadget), Picasso96 Enabled without a video chip
  (single entry), Display Mode without the video driver's mode list (whole gadget).
- Every ghosting is logged on the console (`[bootmenu] ghosted: <label> (id <gadget id>)`), and every
  refused choice (`[bootmenu] refused: ghosted entry`).
- Test builds with faked capabilities: `make O=out/capsfake S2FLAGS=-DCAPS_FAKE=c[CAPS_SERIAL]=0,c[CAPS_VIDEO]=0`
  (stage 2 changes the table after caps_fill; test "ghost").

Every setting has an "Automatic" entry first, which shows what it resolves to on this machine, for
example "Automatic (AGA)". It is the default on a fresh disk. A manual choice overrides one setting;
Optimal Settings on the main page sets every setting back to Automatic (takes effect with Boot, like
Use). The resolution is one header for stage 2 and the menu (autocfg.h):

| Setting | Automatic resolves to |
|---|---|
| Chip Set | the cartridge build's chip set (AGA; OCS for `make ocs`) |
| Agnus | PAL |
| Memory | Maximum |
| Picasso96 | Enabled with a video chip and more than 512 KB of video RAM (the video sResource's MinorLength: 960 KB at 640x480 with 1 MB), else Disabled |
| Display Mode | Mac Default: the mode the ROM chose from the monitor sense lines |
| Floppy drives | as many as disks are given, at least 2 |
| Joystick Layer, Layout | Disabled, CD32 |
| Ports: Game Pad, Second Keys | Port 2, None |
| Debug Console, Baud Rate | Enabled (Disabled with a MIDI interface on the printer port), 9600 |
| MIDI Clock | per port the clock stage 2 measured on the TRxC pin (0.5, 1 or 2 MHz), else None |
| Paula Serial | the printer port when only it has a MIDI interface, else the modem port |
| Paula | the highest level within the CPU budget (Paula below) |
| Display Updates | By Render Time: every frame, every second frame while the renders take long ("Display Updates Automatic") |

- State: the automatic mask in HWX[2] (handoff page $F7F900, autocfg.h: one bit per setting, AUTO_*;
  bits 16-23 for CPU Options). HWINFO and HWX hold the resolved values, so the cartridge needs no
  knowledge of Automatic. Stage 2 resolves at every Mac startup, the menu on Use and Optimal Settings.
- Settings that do not fit this machine fall back to Automatic (auto_fit, stage 2): Picasso96 Enabled
  without a video chip, a fast RAM limit above the RAM, a Display Mode the video driver does not
  offer, a Paula level the machine cannot take. Stage 2 logs the mask
  (`[s2] automatic settings <mask>, Paula level <n>`).
- Measurements (stage 2, capability table [22..24], over 6 Ticks each): CPU index (iterations of a
  3-cycle subq/bne loop, 100 = a 25 MHz 68040), RAM read KB/s (64 KB summed), video RAM KB/s (64 KB
  read and written back); [25..26] the clock on the TRxC pin of the modem and the printer port in kHz
  (sccclk.h, before the first console text; a port with a MIDI interface gets no console text from
  stage 2).
- Settings block version 9 (bootcfg.h): [48] automatic mask, [49] Paula level, [50] their check sum
  (version 4), [9] bits 16-20, MIDI Clock and Paula Serial (version 5), [14] bit 16, Display Updates
  Every Second Frame (version 6), [55] the record's length in bytes, 512, with [56] its complement
  (version 7), [14] bit 17, Agnus NTSC (version 9). Versions 1-8 stay valid; their settings are manual choices, and the settings added since
  are Automatic. A later version keeps every field and adds only where the earlier ones hold 0: stage 2
  and the Early Startup Control read it (version 7 or later with a valid length) as the version they
  know, and leave what they do not know. The game pad's place, [14] bits 22-23 (HWINFO[17] bits 10-11), and the second keys', bits 24-25
  (HWINFO[17] bits 14-15; CFG_STICKS), have no version of their own: 0, port 2 and none, in blocks written before.

NTSC chip set: Hardware Options ▸ Agnus NTSC (HWINFO[17] bit 2; the -kernel bench's `qemu -append agnus=ntsc`) presents
an NTSC Agnus with the NTSC crystal (cart/vecs.c agnus_live): VPOSR's Agnus id $10 more ($10 OCS, $30 ECS, $33 AGA;
HRM hard_c:160-162 "8361 (regular NTSC) or 8370 (fat NTSC) = 10 for NTSC Agnus ... 20 for PAL, 30 for NTSC"),
BEAMCON0 $0000 at reset and OCS's fixed beam NTSC: 263 lines a field without LACE, 262 in a short one, of 227.5
colour clocks on average (hard_2: "In NTSC, the fields are 262, then 263 lines"; cartridge.md "The beam"), the colour clock 3,579,545 Hz (hard_2: "NTSC- 3,579,545 Hz / PAL - 3,546,895
Hz") for the line time, Paula's periods and SERPER, the E-clock .715909 MHz (hard_f: ".715909 Mhz for NTSC or
.709379 Mhz for PAL") and CIA-A TOD at 60 Hz. graphics then finds NTSC (by the id on ECS and AGA, by the 263 lines on
OCS: [V40] graphics/c/cpwrup.c get_pal 1076) and sets VBlankFrequency 60 (819-820); timer.device keeps its NTSC
E-clock, 715909, in EClockFrequency, as it does unless graphics says REALLY_PAL (kickstart/timer/main.asm 410-414,
439, 658). Measured (test ntsc): VERTB 59.80 Hz in the E-clock's seconds (59.83 computed), audtest's tone 1007.0 Hz
(1007.8 computed, PAL 997.8 measured).

| Helper (bootmenu.c, "aos68kmac: Automatic") | Use |
|---|---|
| `AutoLabels(out, labels, resolved, buf)` | label array for an MX or cycle gadget: "Automatic (resolved)" first (text in buf, AUTO_TEXT bytes), then labels |
| `AutoText(buf, resolved)` | the "Automatic (resolved)" text alone (a list built in place, as Memory Options does) |
| `AutoActive(bit, value)` | the entry to show: 0 while the setting is automatic, else value + 1 |
| `AutoTake(bit, active)` | on Use: -1 = Automatic chosen (bit set), else the manual value index (bit cleared) |
| `AutoResolve()` | the resolved values of every automatic setting into HWINFO and HWX; at the end of each Use |
| autocfg.h `auto_apply`, `auto_fit`, `paula_ghost`, `auto_paula` | the resolution itself, shared with stage 2 |

### Layout

The menu's screen is HIRESLACE, 640 x 400 in 2 bitplanes (64,000 bytes of Chip RAM while the menu is open), for every chip
set, PAL and NTSC: the cartridge draws an interlaced screen with a Mac pixel for a pixel, centred on the Mac's screen.
On a Mac screen of fewer than 400 rows (HWINFO[6]) the menu's screen has 384 (`Places`, `low`): on 512 x 384 a row for a row, none left
out. The page's buttons, the lines above them and the end of the body stand 16 higher there, a list as a page of its own is 196 high
(24 lines) in place of 212 (26), the lines of the Expansion Board Diagnostic 9 apart in place of 10. On a Mac screen of 512 columns the columns 64 to 575 are shown; they
are the screen's display clip (SA_DClip), which holds the pointer in them.
On a Mac screen narrower than 640 the body is laid out in the columns shown (`Places` in bootmenu.c, called when the menu opens; last column of
the table below, for 512): every box, field, list, label and line stands in them, the rows and the page's buttons keep their places. At 640 and wider nothing
depends on it. What has less room at 512: a field in a half column shows 26 characters (the longest entry, "Automatic (By Render Time)", has 26), a line of
the full-width lists 60 (an active device with a device name longer than 17 characters and a drawer longer than 17 are cut at the right), a
profile's line in its list 42. The lowest line above the buttons is broken in two when it is wider than the body (InfoLine).

Every page is made with the same values and helpers (bootmenu.c, "the common layout"): entries of one group stand in a box with its title,
the boxes in two half columns or over the full width, the body centred between the title and the buttons.

| Value | Pixels | On a Mac screen 512 wide |
|---|---|---|
| Title, line below it | baselines 18 and 32 (TITLE_Y, SUB_Y) | the same |
| Body | x 20, 600 wide, between y 40 and 354 (BODY_X, BODY_W, BODY_T, BODY_B; PageTop centres it) | x 66, 508 wide; at 384 rows to y 338 |
| Half columns | 292 wide at x 20 and 328 (COL_W, COL2_X) | 251 wide at x 66 and 323 |
| Box | title 12 below its top, first entry 20 below it; 10 to the entries at the sides (PAD), 6 below the last; 8 between two boxes (GAP), 6 on Hardware Options with Chip Set Display | 4 less at the sides (PAD 6); at 384 rows Hardware Options with Chip Set Display has GAP too, each half column with its own box heights |
| Field, button | 272 x 14 (FIELD_W), a step of 18 (ROW); with its label above it 30 (LROW) | 239 wide in a half column |
| MX entry, line of text | a step of 14 (LINE) | the same |
| Row over the full width | label left of x 166 (WideX), field (WIDE_W 272), a third entry at x 448 (EXTRA_X) | the field right of the longest label of its box (WideX), 272 wide; the third entry 6 right of it |
| List as a page of its own | y 52, 600 x 212, its head at baseline 48 (LIST_Y, LIST_H, HEAD_Y) | x 66, 508 wide; at 384 rows 196 |
| Lines above the buttons | baselines 344, 356 and 368 (INFO3_Y, INFO2_Y, INFO_Y; InfoLine) | the lowest: baselines 365 and 374 when broken in two |
| Buttons | 87 x 14 at y 378: x 68, 276 and 485 (USE_X, SAVE_X, CANCEL_X) | the same |

- A box's height comes from the number of its entries (BoxH: 26, 18 a field, 30 a field with its label above, 14 an MX entry or a line of text),
  so an entry is added with Row, LRow, WideRow or MxAt in its box and by one more in that box's BoxH.
- Main page: Startup (Boot Options..., Kickstart Options...), Hardware (Display Options..., Hardware Options..., CPU Options...,
  Joystick Options..., Serial Options...), Diagnostic (Expansion Board Diagnostic..., Hardware Diagnostic..., Full Check...),
  Settings (Profiles..., Optimal Settings). Hardware Options: Chip Set with Agnus, Display, Sound, Memory and Drives.
- The console (not with RELEASE=1) says where everything is, in pixels of the menu's screen, so a run finds an entry by its name:
  `[bootmenu] page <title>`, then `[bootmenu] box <x> <y> <width> <height> <title>` and
  `[bootmenu] gadget <id> <x> <y> <width> <height> <label>` ("-" for one without a title or label; an MX gadget is one line, its entries 14 apart), and
  `[bootmenu] page complete` when the page can be used.

### Chip Set Display

Hardware Options ▸ Chip Set Display: Main or Second, shown when stage 2 found a further display (HWX[20], boards.h). Main, the default: the chip
set's picture is on the Mac's main display and Picasso96's screens are on the further one (p96.md "Several displays"). Second: the other way round.

- HWINFO[17] bit 6, settings block [14] bit 21 (CFG_CHIP2, bootcfg.h; 0 in blocks written before the setting). It has no Automatic: Optimal
  Settings and the profile Automatic leave it as it is; a saved profile holds it.
- Like Display Mode it is used at the next Mac startup after Save, because the change is made by stage 2 (loader.md "stage 2, chip set display").
- V held during the Mac's startup, until the loader's countdown begins, keeps the chip set's picture on the main display for that startup: the way
  back when the second display is off or disconnected. The saved choice stays.
- Early Startup Control is part of the chip set's picture and is shown on the same display. Display Mode goes on naming the main display's modes.
- With 24-bit addressing (memory.md) no further display is opened: the setting is not shown and a saved Second is not used.

### Display Updates Automatic

Hardware Options ▸ Display Updates: Automatic (By Render Time), Every Frame, Every Second Frame; HWINFO[14] 3
(autocfg.h UPD_AUTO), 1, 2 (stage 2 bootcfg.c cfg_hwinfo and auto_apply; the menu's AutoResolve). The settings block
keeps the choice as before: the Automatic bit $4000 in the mask, [14] bit 16 for Every Second Frame.

- The cartridge (cart/vecs.c render_cur; diag.h D_RENDER_DIV holds 3, D_RENDER_CUR the divisor in effect) takes the
  mean render time of every 8 renders (rnd_clk, VIA clocks): above 7800 (about half a frame of 15692 VIA clocks,
  9.96 ms) every second frame is drawn, below 3900 (a quarter, 4.98 ms) every frame, between the two it stays. It
  starts at every frame. The program's frames, VERTB and the beam stay at 50 Hz, as with Every Second Frame.
- The values, measured (qemu -icount; HWProbe SPEED, tests/ref/40.063/speed.txt; test dispauto, 2026-12-17): an unchanged
  frame takes 208-361 us per render in every SPEED mode (1-2 % of a frame), so a still screen stays at every frame;
  a full frame 26.4 ms (hires 16 colours) to 137.6 ms (hires HAM8), every one longer than a frame, so a screen that
  changes whole each frame goes to every second frame within 8 renders. On hires HAM8 (dispauto): unchanged 362 us
  per render; 6 rows filled each frame 19.2 ms per render at every frame (the renderer's share of the time 941 per
  mille, the program at 50 frames in 51 beam frames) and 22.4 ms with Automatic at every second frame (578 per mille,
  50 in 50); moved each frame 143 ms per render, 1000 per mille either way (a render longer than two frames).
- The gap between the two values is the hysteresis: a render at every second frame takes at least as long as one
  at every frame (it draws two frames' changes), so a steady load that went to every second frame stays there and
  one that came back stays at every frame; in dispauto no phase switched in its 50 frames.
- A program record's Display Updates (Every Frame, Every Second Frame; "Program records") holds while the program
  runs; Automatic comes back after it. HWProbe SPEED sets the cell to 1 and 2 for its share values.

### Paula levels

Early Startup Control ▸ Hardware Options ▸ Paula (cart/paula.c, cart/devices/audio.c; HWX[3]; settings
block v4 [49]): Disabled, Minimum, Standard, Maximum, with Automatic first.

| Level | Output |
|---|---|
| Disabled | the channels run (DMA, interrupts, audio.device) and add nothing to the output |
| Minimum | 22254.5 Hz, the Paula sample current at each output sample, summed, through the LED filter (two-pole Butterworth, 3.3 kHz) while CIA-A PRA /LED is 0, and cut to 8 bits |
| Standard | DMA channels interpolated linearly between a sample and the next (manual-mode words unchanged), the 8-bit sample times 6-bit volume kept at full precision in the mix, the LED filter as at Minimum, then a triangular dither of one LSB to the sound chip's 8 bits |
| Maximum | Standard, with the A500's fixed low-pass (one pole, 4.9 kHz) on Paula's mix in front of the LED filter |

- 16-bit output: every sound chip audio.c drives (ASC, EASC; the capability table's sound output
  bits are 8 on all of them) has 8-bit FIFOs, so Standard and Maximum always dither to 8 bits. A
  16-bit path needs a driver for a 16-bit sound chip (AV Macs, AHI).
- AHI's sound (ahi.md) goes through the same mixer and the same 8 bits: dithered at Standard and Maximum, cut at Minimum, heard alone at
  Disabled. Paula's filters leave it as it is, and the cost measured below is Paula's alone.
- Ghosting (autocfg.h paula_ghost): without a sound chip every level but Disabled; otherwise a level
  whose cost exceeds half the CPU (CPU index from stage 2). Automatic takes the highest level that
  costs at most 20 % (auto_paula).
- Cost: audio.c counts the VIA clocks spent in the tick's sync of the channels and in paula_render while a channel plays and
  logs it after each stretch of at least 2 s (`[paula] level <name>: <n> per mille of the CPU over
  <samples> samples`), on qemu and on the Mac; the stretch ends when no channel plays, so a chunk measured
  at 0 clocks (rendered within one VIA tick of 1.277 us) still adds its samples. On qemu (test "paula",
  bench/paulatest; without -icount, so they follow the host): Disabled 4-5, Minimum 5-7, Standard 4-7,
  Maximum 7-10 per mille of qemu's CPU on x86_64 hosts; Disabled 0-1, Minimum 1, Standard 1, Maximum 2-6
  on an arm64 host (2026-12-10); qemu's CPU index (about 4000) makes them unusable as 25 MHz figures. The
  cost table (autocfg.h paula_cost: 50, 60, 85 per mille of a 25 MHz 68040) takes paula.c's estimate for
  Minimum and the measured ratios for the others; on a Quadra 800 every level is within the Automatic
  budget, so Automatic resolves to Maximum. A measurement on the Mac is to be made.
- Test "paula": one boot per level; qemu's WAV output of paulatest's segment A (554.2 Hz) is silent
  on the left at Disabled, at 554.3 Hz otherwise, and the high-frequency ratio (first-difference energy
  against a pure sine's) falls Minimum 1.20, Standard 1.03, Maximum 1.01.

### Profiles

Early Startup Control ▸ Profiles...: up to 8 named full configurations per disk (every setting of
every page, the automatic mask and the Paula level included), stored next to the settings block.

- Disk: profile n (1-8) is the block at the settings block's LBA - 2 - n (mkimage.py reserves 8 blocks
  before the module table). Each is a settings block of version 4 or later with its name at byte 128 (the settings a
  version does not hold are Automatic, as stage 2 reads the settings block); a block
  without 'AOSC' is an empty slot. The profile's drives record (drives.md "Drives record": Hard Disk
  Options) is the block at LBA - 11 - n; Save As writes it, Use and a number key put it in effect, Set As
  Default copies it to the saved record, and Automatic has an empty one.
- The list shows "Automatic" (built in: every setting automatic; it cannot be renamed or deleted, so
  Rename and Delete are ghosted while it is selected), then the profiles by number. "(Default)" marks
  the profile the settings block was set from, "(In Use)" the one in effect.
- Use: the selected profile's settings in effect, as Use on a settings page (Boot applies them).
  Save As: the settings in effect under the name typed into Name, in the first empty slot. Rename,
  Delete. Set As Default: the profile written into the settings block ([51] its number), which stage 2
  reads at the next Mac startup.
- A profile saved on another machine falls back to Automatic for what does not fit this one
  (autocfg.h auto_fit, as stage 2 does for the settings block).
- Number keys: a key 1-8 held at startup chooses that profile without opening the menu. Stage 2 reads
  the Mac's KeyMap at the takeover and hands the number over in HWX[5]. On a later cold start
  (ColdReboot), the stub reads keyboard.device's matrix. The stub loads the module, which puts the
  profile in effect and restarts with ColdReboot. An empty slot starts as usual, with a log line. The
  mouse button held as well opens the menu instead. A key still held after that ColdReboot is not
  taken again (HWX[4]: the profile in use).

### Kickstart files

Early Startup Control ▸ Kickstart Options...: the Kickstart the Amiga side starts from, the built-in one (the image's,
in the payload partition) or a file of Devs/Kickstarts on the AmigaDOS boot partition, WHDLoad's drawer. The file is only
read; the Mac adapts what it loaded, at every Mac startup.

- The page lists Built-In first, then every file of the drawer of 256 KB or more by name, each with the version the image
  holds (bytes 12-15; none shown when the file does not begin as a Kickstart, as an encrypted one without its rom.key does not), "(In Use)" at the one that
  runs. A file selected is read and checked at once: `Not usable: <file>` and the reason. Use, Save, Cancel as on every
  page; the choice is part of the drives record (drives.md "Drives record"), so the profiles hold it too.
- In effect: from the restart that Boot (or a profile's number key) ends with; saved, at every Mac startup, where the
  built-in Kickstart starts first, the drives module reads the choice before DOS and the restart with the file follows.
  Every later ColdReboot keeps the Kickstart in RAM and reads nothing. With the mouse button held the Kickstart that
  runs goes on, so the menu always opens.
- The module: kickfile/kickfile.c, `$(O)/kickfile.mod`, module 4 of the module table (mkimage.py --kick), loaded by the menu
  for its page and by the drives module for a saved choice (cart/bootmenu/bm_calls.h mod_load). The cartridge holds none of it.
- What is taken is decided by what is in the file, never by a list of releases. Accepted: an image of 512 KB or of 256 KB
  (then twice in the 512 KB), alone or inside a larger file; with its bytes swapped; encrypted (`AMIROMTYPE1`) with rom.key in the
  same drawer. Refused, with the reason shown:

  | Reason | What was found |
  |---|---|
  | not in Devs/Kickstarts; no drawer Devs/Kickstarts; no AmigaDOS boot partition; read error | the file is not there or not readable |
  | no Kickstart | no part of the file begins as a Kickstart ($1111, $1114 or $1116, then a JMP) |
  | damaged: checksum | exec's checksum over the image is not $FFFFFFFF |
  | linked for $xxxxxxxx | the image runs at another address than $F80000 or $FC0000 |
  | encrypted, no rom.key; not the Kickstart of rom.key | the key is missing, or the file decrypted by it is no Kickstart |
  | needs an extension ROM file | the image is one half of a pair |
  | starts no extension at $F00000 | its cold start does not look there: the port's cartridge would never run |
  | exec.library n, 36 is the lowest supported | the cartridge calls exec functions of version 36 |
  | did not come up at the last start; starts again and again | the file was started and its Kickstart stopped or restarted (below) |
  | no memory; not found on the boot disk; no room for it in the RAM | this machine or this boot disk |

- The adaptation. Most of it the cartridge does at every start by what it finds in the Kickstart (cart/vecs.c vecs_early,
  cart/devices/romdev.c). The rest is the ROM data area (cart/vecs.c struct ks_data: topaz 8's place, the write sites that become
  Line-A traps, the direct writes that go to the alias), which mkimage.py writes for the built-in Kickstart (kssites.py)
  and the module makes for a file by the same rules in C (kickfile/kssites.h, on the 68000 decoder kickfile/ksdis.h): they
  follow the code from each place where an address register is given $DFF000 until it is changed, and take the writes to registers
  that need no trap, or a cheaper one. What a
  rule does not find is not rewritten and goes through the MMU trap, slower and with the same effect.
- Before that the module changes in the loaded image, by the instructions themselves and in any version, what an Amiga board or
  a CPU's own MMU setup asks for and the Mac cannot give (kickfile.c Adapt): MOVEC writes to the MMU's registers, the
  bus error handler for a 68030, the RAM sizing from $08000000 of the A3000 and A4000, the configuration of Zorro III boards, and the
  modules of one board alone ("... bonus", a second SCSI controller's driver); the checksum is refitted.
- A Kickstart that does not come up is started once only. Before a saved file is started the saved record is marked (drives.h
  DRVF_TRY); the drives module clears the mark when the loaded Kickstart has come as far as the disks. A Mac startup that finds
  the mark starts the built-in Kickstart with the message, and the one after it tries the file again. One that comes as far
  and restarts, 4 starts less than 30 s apart, gives way to the built-in one the same way.
- The change (KfSwap): the Kickstart's pages given to fast RAM are taken back, the image and its ROM data written, and
  exec restarted as by ColdReboot; the cartridge counts this start as the first on this Kickstart (vecs.c cart_state). A floppy
  image kept in RAM in one of those pages is dropped.
- A saved or chosen file that cannot be started: the built-in Kickstart starts, and an alert names the file and the reason
  for 10 s (a mouse button ends it): `Not started: Kickstart file <file>`, `(<reason>)`, `The built-in Kickstart is in use.` It is
  shown once per Mac startup.
- Console: `[kick] ROM data: 207 and 118 of 207 and 118 write sites, ...`, `[kick] Kickstart <version> (<file>): in place, restart`,
  `[kick] Not started: <file> (<reason>)`, `[kick] Not usable: <file> (<reason>)`.
- State: handoff page $F7F788 (kickfile.h struct kf_state): the file that runs, the one refused and why.

### Program records

Settings per program, not per boot: one text file, ENVARC:Records (the Startup-Sequence copies ENVARC: to ENV:; any
text editor edits it), one record per program, applied while that program runs under the OS and while it has taken the
machine over (below).

- A line: the key, then the settings as `Name=Value` separated by commas; `;` starts a comment (outside double
  quotes); empty lines and comment lines are skipped. The key is the program's WHDLoad slave file name or its
  command name, as AmigaDOS names it, in double quotes when it holds a space, at most 31 characters. Names and values
  are compared without regard to case, a run of spaces as one space.

      ; ENVARC:Records
      Turrican2.slave     Display Updates=Every Second Frame, Paula=Minimum
      "Lotus Turbo.slave" Chip Set=ECS, MOVE16=Disabled

- Settings, in the words of Hardware Options (amiga/records.h; each a cell of the Kickstart extension, cart/diag.h):

  | Name | Values | Cell |
  |---|---|---|
  | Display Updates | Every Frame, Every Second Frame | D_RENDER_DIV (1, 2) |
  | Paula | Disabled, Minimum, Standard, Maximum | D_PAULA_LEVEL (autocfg.h PAULA_*) |
  | Chip Set | OCS, ECS, AGA, CD32, Chunky | D_CHIPSET (chip.c chip_set: 0-4) |
  | Agnus | PAL, NTSC | D_NTSC (chip.c chip_ntsc) |
  | MOVE16 | Enabled, Disabled | D_MOVE16 (not 0: off; no menu entry) |
  | Joystick Layer | Disabled, Enabled | D_JOY_ON (Joystick Options' Layer; cart/adb.c joy_set; bit 1 of the cell is a game pad's and no setting) |
  | Joystick Layout | 1 Button, 2 Buttons, CD32 | D_JOY_LAYOUT (Joystick Options' Layout) |

  Automatic has no place in a record: a setting the record does not name keeps the boot's value. The per-game write
  lists are to be entries of the same file: per write its address, the instruction's bytes and the form of the write.
- `C2P=` names the program's chunky-to-planar routine for the c2p shortcut (cartridge.md "c2p shortcut"; cart/diag.h
  struct rc_c2p and struct dx_c2p): its first 8 to 32 bytes in hex, then `name:value` parts separated by spaces
  (numbers decimal or hex after `$`, registers d0-d7 and a0-a7, `@n` the 4 bytes at offset n of the context,
  `@n.w` 2 bytes, `<<k` after either shifted left by k):

  | Name | Value |
  |---|---|
  | chunky | the register with the chunky buffer at the entry, or `@n` |
  | planes | the register with the first plane (with step: the bytes from plane to plane), or `(a0)`: the address of 8 plane pointers |
  | depth, planerow | the planes (1-8); the planes' bytes from row to row |
  | size | `<w>x<h>`: the largest copy in plane pixels and rows (w a multiple of 32); each record buffer holds w x h bytes |
  | records | the program's screen buffers, 1-4 (2 when not named) |
  | chunkrow | the chunky buffer's bytes from row to row (not named: the copy's width) |
  | context | `pc+<n>` (the routine's entry + n) or `<register>+<n>`: where the `@` values are read |
  | width, rows, offset | `@n`: the copy's width (plane pixels, a multiple of 16) and rows, the bytes from each plane's start to its first byte |
  | if | `@n&<mask>=<value>`: the call is taken only when the context's byte n has those bits |
  | wide, tall | `@n&<mask>` (the same byte as if): the chunky pixels doubled across (width then counts plane pixels), the rows doubled |
  | displaced | the bytes of whole instructions at the entry that a call not taken runs elsewhere before the routine's rest (even, at most 10) |

  LoadRecords puts the routine, its record buffers and the table in one block with the records. From the takeover
  on, the extension looks for the bytes near the code the program runs and makes the first match a c2p site (the
  console: `[vecs] c2p routine of the program record at $008F76E0: a site`); a call not taken (the if part fails,
  or the copy is larger than size) runs the routine itself. The return takes the site back. Breathless AGA
  (WHDownload B/Breathless_v1.1_AGA_0178.lha, its c2p at $B150 of hunk 0 of game/Breathless):

      BreathlessAGA.Slave C2P=48E73F3E45FA048A2F08202A00542C7A04E04EAEFEC2204A2468001808280000 chunky:@24 planes:(a0) depth:8 size:320x200 planerow:40 records:3 context:pc+$490 width:@32<<4 rows:@36 offset:@64 wide:@23&1 tall:@23&2 displaced:4
- C:LoadRecords (amiga/loadrecords.c, `make loadrecords`; amiga/install.py installs it with the line `C:LoadRecords`
  in S:Startup-Sequence after the copy of ENVARC: and the Assign of ENV:) reads ENV:Records (at most 1 MB). A line it
  cannot take is named on the console with its number and the reason, and skipped: `Not taken: ENV:Records line 5
  (unknown value "Every Third Frame" of Display Updates (Every Frame, Every Second Frame))`, in the Shell's window
  and, in development builds, on the extension's console. So is a line whose key an earlier line has. Return code 5
  then, else 0. No ENV:Records: no records, nothing shown.
- The table (cart/diag.h struct rc_tab, version 2: per record its key, its line, up to 8 settings as cell and
  value, its c2p routine) lies in MEMF_PUBLIC memory until the next start; its address is the extension's cell D_RECORDS (cart/vbr.c
  rec_tab), cleared at every start, ColdReboot included. LoadRecords run again (after ENV:Records changed) puts its
  table in place under Forbid and frees the one before; without ENV:Records it sets the cell to 0.
- `HWProbe RECORDS` shows the table the extension holds, each record as a line of ENV:Records reads
  (S:Probe/Records.txt; docs/diagnostics.md).
- Applied at a program's start under the OS (cart/vbr.c rec_hook): the extension patches three functions every
  program start and end passes, so no caller is changed (the 3.1 source, v40_src/kickstart): dos RunCommand, through
  which the Shell runs each command (shell/shell.c 1339; Execute, System and Run go through a Shell); exec AddTask,
  which adds the process Workbench starts a program in (wb/runtool.c CreateNewProc with the program's name, dos
  createproc.c AddTask); exec RemTask, with which every process ends (dos/doslib.asm, the FinalPC). The key: for a
  command its command name (cli_CommandName, which the Shell sets before RunCommand), for WHDLoad the Slave from its
  command line (as below); for a Workbench start the task name, the program's name (WHDLoad started from Workbench is
  "WHDLoad" then: its Slave is found at the takeover only). Only the settings that need no restart are applied: Display
  Updates, Paula, MOVE16, Joystick Layer and Layout; the Chip Set and Agnus wait for the takeover (programs started
  before would see them change under them; the memory layout needs a reboot and has no setting). Of Chip Set=CD32 and Chunky only the
  module is loaded here (cart/bootmenu/bm_stub.c cs_load): the takeover is found in a trap or at a tick, where no device can be asked. Several programs at once: for
  each cell the program started last that sets it wins; as one ends, the cells go to the values of the others still
  running, and a cell none of them sets any more gets the value it had before the first. A command's record ends when
  RunCommand returns (dos Exit returns there too), a Workbench program's when its process ends, and both when their
  task is removed (RemTask). The console names each (`[vecs] program record Zool2 (ENV:Records line 3): 2 settings at
  the command's start`, `... at the task's start`, `[vecs] program record: a program ended, 0 with records
  running`). Cost without ENV:Records: one test of the D_RECORDS cell per AddTask and RunCommand.
- Applied at the takeover (cart/vbr.c rec_take): when a program takes the Amiga's interrupts with vectors of its own, in page 0 or in a table it
  moved VBR to (cartridge.md "Vector table and interrupts of programs"), the extension finds the program's key and looks it up in the table, without regard to
  case: for WHDLoad the Slave's file name, from its command line when started from a Shell (dos pr_Arguments: the
  value of SLAVE=, else the first argument ending in ".slave", else the first argument) and from the copy WHDLoad
  keeps of it in its resident part when started from Workbench (the icon's Slave tooltype; vbr.c whd_kept names the
  form it is found by); for any other program its command name (cli_CommandName) or, started from Workbench, its
  task name. A path before the name (`Games/Zool2.Slave`, `Work:C/Game`) is not part of the key. Each setting of the
  record, the Chip Set and Agnus included, is written into its cell (Chip Set through chip.c chip_select, with DENISEID,
  Lisa's BPLCON3/BPLCON4 and the 8-bit CLUT following: vecs.c chip_live; Agnus through vecs.c agnus_live, with the
  clocks, VPOSR's id and on ECS and AGA BEAMCON0's PAL bit following, BEAMCON0 back at the return), the cell's value kept; when VBR goes back
  (WHDLoad's MOVEC of the system's table) or the next command starts, the kept values come back, the last first: for a
  program started under the OS with a record, its start's values, which go when it ends. A ColdReboot during the
  takeover starts with the boot's values, as every start builds the cells anew (vecs.c cart_state, boot settings).
  The extension's console names both (`[vecs] program record Zool2.Slave (ENV:Records line 3): 2 settings at the
  takeover`, `[vecs] program record: the values before the takeover back at the return`).
- A program with no vectors of its own has no takeover and gets its record at its start only, without the Chip Set and Agnus (a game
  that keeps the system's vector table, a program under the OS). WHDLoad given `*` as its
  Slave, or started from Workbench with a Slave whose name does not end in ".slave", gives no key at the takeover.
