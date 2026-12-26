# Memory: layout and Memory Options

Where AmigaOS's memory lies in the Mac's RAM, the MMU tables, ColdReboot, what takes the RAM part by part,
and the Memory Options page (fast RAM limit, chip RAM size, 24-bit addressing). Index: ../README.md.

## Memory layout

AmigaOS's memory lies in the Mac's physical RAM as memmap.h lays it out, and the 68040 MMU presents it
at the Amiga addresses (stage 2 at the cold start, the cartridge at a ColdReboot and on the -kernel
bench):

| Physical (low placement) | Amiga address | Contents |
|---|---|---|
| $000000 | $000000-$1FFFFF | chip RAM (2 MB) |
| $300000 | $F00000-$FFFFFF, and $300000-$3FFFFF read only | the block: cartridge $F00000, custom chip cells $F4E000, CIA-A cells $F4F000, CIA-B cells $F50000, zero page $F51000, scratch page $F52000, boot tables $F53000, full tables $F57000-$F7EFFF, handoff page $F7F000, Kickstart $F80000 |
| $200000, $400000 up | $200000-$2FFFFF and $400000-$9FFFFF, then $C00000-$DBFFFF, then 16 MB up | fast RAM; the second range is exec's $C00000 memory (whole 256 KB blocks), only when RAM is left after the first |
| $345000-$34CFFF (RELEASE=1 $338000-$34CFFF) | after the last fast RAM (64 MB: $4440000-$4447FFF; RELEASE=1 to $4454FFF) | fast RAM: the cartridge's idle pages (below) |
| $3B6000-$3B7FFF, $3C5000-$3C5FFF | after those (64 MB: $4448000-$444AFFF; RELEASE=1 $4455000-$4457FFF) | fast RAM: the Kickstart pages of the modules switched off (below) |
| $353000-$356FFF | after those (64 MB: $444B000-$444EFFF; RELEASE=1 $4458000-$445BFFF) | fast RAM: the boot tables, lent from resident init up to the next ColdReboot (below) |

- The custom chip page $DFF000 and the CIA pages $BFE000/$BFD000 map the cells in the block, with
  writable aliases $DFE000, $DFD000, $DFC000 ($DFA000: page 0; $DFB000: the cartridge's vector table).
- The block also lies at its own physical address ($300000-$3FFFFF; memmap.h MMX_VIEW; low placement,
  block below $A00000), with the attributes it has at $F00000, read only in the full tables. Programs
  that walk the MMU tables from the physical addresses in SRP and the table descriptors read them
  there: WHDLoad with NoMMU checks the tables so, and without the view it stops with "the current
  MMU setup does contain invalid descriptors" (James Pond 3 CD32). The block lies 1 MB above the end
  of chip RAM and its mirror (2 MB at the least), and that 1 MB is fast RAM: exec's chip RAM sizing
  writes at that end (coldstart.asm 862-879). Through a view there that write reaches the cartridge's
  first long, and the next ColdReboot does not find the cartridge.
- Every other page below 16 MB maps the zero page: it reads as 0, and the full tables make it read
  only; the cartridge drops writes to it (cart/chip.c). Kickstart's probes of the Gayle, clock and
  autoconfig addresses read zeros there. Exception: $BFF000-$BFFFFF, which neither CIA
  decodes (CIA-A is selected while A12 is low, CIA-B while A13 is low), is a page of RAM in the block
  (cart/link.ld cia_none_page): a supervisor stack that reaches it (Turrican 3 under WHDLoad 18.2,
  SSP $BFF008) takes exception frames there.
- Kickstart pages given to fast RAM: cart/devices/romdev.c switches Kickstart modules off by name (the ones
  the cartridge replaces, and scsi.device, card.resource and carddisk.device, for hardware a Mac does not have).
  Every 4 KB page lying wholly inside one of them, from its RomTag to its rt_EndSkip (and its rt_Init there;
  no other module's RomTag or rt_Init in the page), is left out of the block's extent and its physical page
  added to fast RAM after the end of the last fast extent (memmap.h mm_give; the layout record keeps the
  pages, give[], for every later layout). The Kickstart address of such a page then maps the zero page and reads
  as 0, which is what the checksum is refitted with. Found by a RomTag scan of the running ROM at the first
  start of a Mac boot (vecs.c give_pages, which also builds the boot tables again), so it holds for any 3.1
  ROM; not under the AROS ROM. 40.068 A1200: 2 pages, 8192 bytes ($FB6000-$FB6FFF in scsi.device,
  $FC5000-$FC5FFF in trackdisk.device); 40.063: 3 pages, 12288 bytes ($FB6000-$FB7FFF in scsi.device,
  $FC5000-$FC5FFF in trackdisk.device); the other modules hold no whole page. 40.068 A4000: 3 pages
  (12288 bytes; $F88000-$F89FFF in scsi.device, $FCC000-$FCCFFF in trackdisk.device). Kickstart's write sites
  inside these modules are not rewritten (kssites.py and kickfile/kssites.h leave them out).
- The cartridge's idle pages given to fast RAM: the whole pages from the end of vbr_tab's page up to .hibss at
  $F4D000 hold nothing ("The 1 MB block" below), so vecs.c idle_pages sets them in give[] beside the Kickstart
  pages at the first start of a Mac boot and of the -kernel bench, under the AROS ROM too; they come first after
  the last fast extent (memmap.h mm_give). The count is taken from the cart/link.ld symbols (vbr_tab, hibss), so
  it follows the cartridge's size: 3 pages in the development build ($F4A000-$F4CFFF), 16 with RELEASE=1
  ($F3D000-$F4CFFF; 2026-12-26), which links without the RAM log ring (link.ld BLOG_RING 0: nothing in that build writes or
  reads it, and the link stops if an object names blog_buf). The link-time room (cart_room, make layouttest's
  floor) stays the cartridge's: code the ideas rows add takes its pages from this count. Their Amiga addresses
  map the zero page then; a ColdReboot touches none of them (cart_state copies .data back and clears .bss and
  .hibss, below them and above them). Memory Options shows them as fast RAM, the extension as the block's
  pages below the boot tables but those (vecs.c add_fast_ram).
- The cold start: stage 2 builds the layout record (handoff page $F7FC00) and the boot tables, and
  takeover copies cartridge, tables, handoff page and Kickstart into the block (the payload buffer
  first moves out of the way when it overlaps the block), switches translation on from the handoff
  page at its own physical address (the boot tables map that page there too) and jumps to $F800D2.
  exec's TypeOfCPU would set the TT registers over the whole address space (exceptions.asm 518-530):
  the cartridge's early hook makes those MOVECs NOPs before TypeOfCPU runs.
- An exec.library kept in RAM. SetPatch puts the modules of DEVS:"AmigaOS ROM Update" on ExecBase's KickMemPtr list and calls ColdReboot;
  an exec among them (45.20) starts through ColdCapture: Kickstart's exec calls the cartridge's early hook, then ColdCapture, and the
  kept exec runs its own cold start without a call of $F00000. So the early hook patches it as Kickstart's (cart/vecs.c
  kept_exec): TypeOfCPU's TT registers, GoAway (cart.S goaway), the sizes of chip RAM and of $C00000, DISABLE and ENABLE, and with a CPU chosen in CPU Options
  its reads of AttnFlags (cart/m68k.c). It is found on the list by TypeOfCPU's words; each address must lie in the layout's RAM. SetPatch sums the
  modules at the next start (Alert $01000003 when one changed): a longword behind GoAway's JMP, which no code reaches, takes the difference.
- Kickstart's exec writes `move.b #1,$DA8000` right after the early hook (40.068 A1200; a PCMCIA register there). Here $DA8000 is RAM
  exec sizes as $C00000 memory, where kept modules may lie: NOPs.
- The boot tables (no write protection) run exec's cold start up to the cartridge's resident init,
  which builds the full tables and switches to them. A ColdReboot goes back to the boot tables
  (cart.S goaway), so the mapping stays.
- Boot tables lent to fast RAM: in between nothing uses the boot tables, so from the full tables on their 4
  pages are fast RAM (memmap.h mm_give, extent MMX_LENT: after the Kickstart pages, mapped first above
  16 MB so that the table room always holds them; vecs.c add_fast_ram: a memory list of its own at
  priority -6, below every other fast RAM list and above chip RAM's -10, so taken last of the fast RAM).
  The full tables map the zero page at $F53000-$F56FFF then. Every switch back builds them again first,
  through their fast RAM address: exec's GoAway, where ColdReboot and CrashReset (a dead-end Alert()) end,
  is cart.S goaway, which on the cartridge's own stack (the caller's may lie in those pages), with the
  data cache pushed and off and the full tables' root loaded, calls vecs.c boot_rebuild; the Early Startup
  Control's Full Check builds its tables there in supervisor mode (bootmenu.c bm_tables: the 24-bit user
  tables do not map them). Lent at the first start of a Mac boot and of the -kernel bench when goaway is
  in place (vecs.c patch_goaway found exec's GoAway: not under the AROS ROM); the record keeps them across
  a ColdReboot and a relayout (Memory Options). A floppy image kept across a ColdReboot (floppy/drive.c)
  never lies there: an image does not fit in their 16 KB list. Test reboot writes $FFFFFFFF over that
  list before its ColdReboot.
- Placement is a parameter of memmap.h mm_layout: low (above), top of RAM (chip RAM, the block and the
  fast RAM asked for at the top of the highest RAM range; test build `make S2FLAGS=-DMMTOP=<fast
  bytes>`), or fixed (the block where it is: a ColdReboot, and the -kernel bench, where qemu loads it at
  $F00000 and the cartridge keeps a copy of the bootinfo at $F7FA00).
- Table room: the full tables take 512 bytes per 32 MB and 256 bytes per 256 KB touched; the 160 KB
  area holds about 140 MB of RAM. RAM past that stays unmapped (logged; "Not Mapped" on Memory
  Options).

ColdReboot: the early hook enters exec like a cold boot and refits the Kickstart checksum;
the cartridge rebuilds its own data (vecs.c cart_state). Not covered: starting Mac OS from another
disk (would need the Mac's SCSI probing and xPRAM startup device written from the Amiga side, then
a jump back into the Mac ROM).

### Programs that take the MMU

The MMU tables, the TT registers and with them the Mac I/O mapping and the custom-page traps belong to
the cartridge. Two hooks keep them:

- exec Supervisor() (cart.S super_hook): the MMU probe of 68040.library 37.30 (Workbench 3.1) and 44.2
  (OS 3.5 and 3.9, Extras/Libs; one file, sha256 f8334ed9…), a supervisor routine that starts
  `movec dtt1,d1; and.b #$9f,d1` (4E7A 1007 C23C 009F; 37.30 at $5EE, 44.2 at $5F8), is answered 0 ("no
  MMU"), so the library never installs its own tables (37.30 at $646, 44.2 at $650) and runs as on a
  68EC040 with its FPU emulation. The heartbeat's `mmuprobe` counts the answers: 1 per start with such a
  library.
- The same hook leaves out the supervisor routine SetPatch 44.38 (OS 3.9 with Boing Bag 2) runs before the
  ColdReboot of its ROM update: `move.w AttnFlags(a6),d1` first, then VBR 0 and, on a 68040, DTT0 $0000C040
  (4E7B 1006 at 28; file offset $50A8), which makes the low 16 MB untranslated for data. With it run, the
  cartridge's data, its stack and the fast RAM at $C00000 were the RAM of other addresses: access faults in
  goaway's boot_rebuild and no second start. SetPatch 44.13 and 44.17 have no such routine. ColdReboot of exec.library 45.20
  runs the same one; the hook compares its first word only, as the read may be of the copy of AttnFlags (CPU Options).
- exec InitResident() (cart.S ires_hook, vecs.c ires_check): a module loaded from disk (a seglist given,
  ramlib's path for every library and device opened from LIBS: or DEVS:) whose code writes TC, URP, SRP,
  ITT0/1 or DTT0/1 by MOVEC and has no copy of that probe is not started: InitResident returns 0, ramlib
  unloads it and the open fails, as with a missing file. A recoverable alert names it for 10 s (intuition
  TimedDisplayAlert, 500 frames; either mouse button ends it earlier), the console logs
  `[mmu] not started, writes the MMU registers: <its id string>`, the heartbeat's `mmuref` counts them.
  Such modules: MMULib's 68040.library 47.1 (its own MMU set-up clears the TT registers itself) and
  mmu.library 47.12 (21.11.2026) of MMULib.lha (Picasso96 uses mmu.library when it is present, MMULib ReadMe),
  Phase 5's 68040new.library 43.1 (P5 system disk 4.31). A Supervisor() routine alone could not be
  checked: mmu.library writes the registers in subroutines its supervisor routines call.
- The check reads every even-aligned word of the segments, data included: $4E7B followed by a word whose
  low 12 bits name one of those registers counts wherever it lies. Of the test volume's load files only 68040.library 37.30 (with the probe) has such words;
  of the project's own, the menu module (loaded by the stub, not by InitResident) and HWProbe (a
  program; two data words of a table at $3AA42 and $3AAE6 of the file, no such instruction). Programs that
  are not resident modules (Enforcer, MuForce, WHDLoad) are not checked: their MOVECs are rerouted where they are found (cartridge.md
  "Rerouted instructions"), so the values they write are kept for them and the cartridge's tables stay.

## RAM use

What takes the Mac's RAM, part by part, at 64 MB in qemu with Kickstart 40.063 and the test volume
(bench.md "Test volume"), measured 2026-12-11 at commit 681fd52 unless a date stands beside it. Sources: "ramfree" = the
Memory, Tasks and Libraries sections of HWProbe SYSTEM at the desktop, written by a former automatic test of that name
(removed with its reference files on 2026-12-24; its figures are kept here); "nm" = m68k-elf-nm on out/cart.elf (development
build) and out/release/cart.elf (RELEASE=1), the cart/link.ld symbols; "hunks" = the hunk header of the file on the
test volume or in out/: LoadSeg takes each hunk's size plus 8 bytes, in exec's 8-byte steps. A figure from one run of an
image names the run.

### Free at the desktop

Now (2026-12-24, one run each):

| Image, Kickstart | Free chip | Free fast | Largest fast block | Free fast below 681fd52 |
|---|---|---|---|---|
| bench: -kernel, 40.063 | 2,078,904 | 62,191,144 | 53,755,872 | 67,808 |
| release: RELEASE=1, single image, 40.063 | 2,078,904 | 62,251,032 | 54,861,792 | 63,008 |
| bench, 40.068 A1200 | 2,078,904 | 62,187,048 | 53,751,776 | |
| release, 40.068 A1200 | 2,078,904 | 62,246,936 | 54,857,696 | |

40.068 A1200 gives 2 Kickstart pages to fast RAM, 40.063 gives 3: 4,096 bytes. The images rom, aros and macfs were not run
again; they make the same allocations. Free fast RAM was 161,352 bytes less in each of the four before the renderer's
per-line tables were made for 312 lines and the two kept copper lists shared one buffer ("What the renderer and the
cartridge took since", below).

At commit 681fd52 (2026-12-17; the smallest of three runs; the spread is the largest minus the smallest; rom, bench,
release and aros, which hold no MacFileSystem: the free fast spreads of six runs) the table below.
Free fast is given with HWProbe's code added back (284,520 bytes in memory, hunks of out/hwp/HWProbe), so a
changed HWProbe leaves the figures as they are (the same for the figures above); what the measurement holds besides stays in them: HWProbe's
32 KB stack (bench/hwprobe/rt.S STK) and the background shell running S:RamFree.

| Image | Free chip | Free fast | Largest fast block | Spread (chip, fast) |
|---|---|---|---|---|
| rom: Mac ROM path, single image (as wb_rom) | 2,078,904 | 62,258,920 | 54,833,120 | 0, 512 |
| bench: -kernel (as wb_bench) | 2,078,904 | 62,258,952 | 53,784,544 | 0, 512 |
| release: RELEASE=1, single image | 2,078,904 | 62,314,040 | 54,886,368 | 0, 0 |
| aros: the AROS ROM (Workbook) | 2,043,688 | 62,821,792 | 54,296,544 | 0, 1,792 |
| macfs: rom with L:MacFileSystem on CD0, MAC0-MAC3, ICD0 | 2,078,696 | 61,781,096 | 54,833,120 | 0, 0 |

Taken after the renderer's tables moved into exec memory (cart/vecs.c rnd_alloc: 18,592 bytes of fast RAM
at resident init), RAM 2, RAM 4 (MacFileSystem's smaller code: the macfs image), RAM 7 (no change at the
desktop), RAM 8 (the boot tables lent to fast RAM: 16,352 bytes more free fast RAM, but aros) and RAM 3
(one MacFileSystem process for all mounts: the macfs image, 838,136 bytes more; retaken 2026-12-17, when every
Kickstart image had 576 bytes less free fast RAM since CN8, the M-bit collector's bitmap in exec memory, vecs.c
mb_alloc; aros, 504 less, within its spread, keeps its line) and RAM 5 (MacFileSystem's HFS+ and ISO 9660 back
ends in load files of their own: the macfs image, 35,480 bytes more; its lines retaken 2026-12-17) and RAM 6 (the
cartridge's idle pages given to fast RAM: 32,768 bytes more in every image, release 86,016; retaken 2026-12-17). The bytes in use at the desktop below hold the tables; the boot shell's run ("Kickstart, the
extension and the boot shell") was made before they moved, so that shell holds 18,592 bytes more now.

The Mac's 64 MB in the rom image (ramfree, Memory section): chip RAM $001000-$1FFFFF, exec's list from
$1020 (2,093,024 bytes; below $1000 the CPU's exception vectors and exec's start); the 1 MB block (below);
fast RAM in five lists: $200020-$2FFFFF, $400020-$9FFFFF, $1000020-$444AFFF (the 8 idle cartridge pages and the
3 Kickstart pages of "Memory layout" at its end), exec's $C00000 memory $C00020-$DBFFFF (priority -5) and the
boot tables lent, $444B020-$444EFFF (priority -6; free as a whole at the desktop: 16,352 bytes more free fast RAM
in every image but aros, whose ROM does not end in exec's GoAway).
At the desktop 14,120 bytes of chip RAM and 2,049,440 bytes of fast RAM are in use, HWProbe's code and stack
among them, and the renderer's tables, 18,592 bytes (cart/vecs.c rnd_alloc; System.txt as it is; rom and
bench alike; release 2,047,568). The memory in use lies in the
first two lists; the top list is free as a whole and is the largest fast block (54,833,120 bytes; bench
53,784,544, where the block lies where qemu loaded it, at $F00000, and the first list runs $200020-$9FFFFF).

### What the renderer and the cartridge took since

Free fast RAM at the desktop below 681fd52, 40.063, by what holds it (bytes; the sums are the measured differences; an
idle page is a whole 4 KB page of the cartridge's room given to fast RAM):

| Held by | bench | release | Why it stays |
|---|---|---|---|
| idle cartridge pages that code took: 6, RELEASE=1 4 (2 and 17 are left, link map of 2026-12-25) | 24,576 | 16,384 | ReadEClock, the serial link, the virtual sprite, the c2p shortcut and others; a page comes back when cart_room reaches the next multiple of 4,096 |
| the lines kept for CLXDAT (cart/vecs.h SPR_CQ) and their fields in struct rtab | 25,888 | 25,888 | a program that reads CLXDAT gets its collisions worked out only when it reads it, not at every line of every frame; such programs run where exec cannot be called, so the memory is taken at the start |
| per-line tables, 312 lines (43,208 against 40,664) | 2,544 | 2,544 | the line records' second key and the sprite signatures of the lines |
| the second kept copper list: its ci moves, two records | 2,312 | 2,312 | programs that switch between two lists (interlace, double buffering) have neither read again |
| the copper interrupt moves (ci, 256 of 8 bytes) | 2,048 | 2,048 | moved out of the cartridge, which has no room for them |
| Paula's output ring, 2048 stereo samples | 8,192 | 8,192 | the same |
| the sprite entries of a line | 2,144 | 2,144 | the same |
| Mac.card's code | 2,152 | 1,448 | WHDLoad without NoReq, the virtual sprite, the overlay, later repairs |
| sum | 69,856 | 60,960 | |

Taken on 2026-12-26, 69,912 bytes in every image: room for 17,920 of the copper's moves (10,880 before) and 4,096 that act (512 before) of the two
kept lists, so that no list a frame has time for is cut off (cartridge.md "Copper list reuse"); struct rtab gave back 1,024. With chip RAM
alone the block is 62,816 bytes, for 4,096 and 512 moves.

Taken back on 2026-12-24, 161,352 bytes in every image:
- 96,072: the per-line tables (cart/vecs.c struct rsig) had 1,024 lines from the start, for a programmed beam; the desktop
  uses 312. They start with 312 now and grow when a beam has more lines (cartridge.md "The beam").
- 65,280: the second kept copper list had a buffer of its own for 10,880 moves. Both share one now (cartridge.md "Copper
  list reuse").

### The 1 MB block

The block's parts (memory.md "Memory layout"; memmap.h; cart/link.ld), in bytes, development build and
RELEASE=1 (nm, 2026-12-26):

| Address | Part | Development | RELEASE=1 |
|---|---|---|---|
| $F00000 | cartridge code and constants (cart_start to ks_data) | 209,788 | 189,252 |
| | the ROM data area (ks_data, filled at image time) | 480 | 480 |
| | data (cart_data to cart_data_end, .cartbss with it) | 616 | 560 |
| | bss (to cart_bss_end) | 32,440 | 32,344 |
| | data copy for ColdReboot (cart_copy) | 616 | 560 |
| | RAM log ring (blog_buf, vecs.h BLOG_SIZE; link.ld BLOG_RING) | 32,768 | none |
| | crash record (crash_buf, crash.c struct crec) | 16,448 | 16,448 |
| | alignment (16-byte steps, then to the page) | 1,756 | 2,020 |
| $F48000 (RELEASE=1 $F3B000) | the page behind $BFF000 (cia_none_page) | 4,096 | 4,096 |
| $F49000 (RELEASE=1 $F3C000) | the CPU's vector table (vbr_tab) | 4,096 | 4,096 |
| $F4A000 (RELEASE=1 $F3D000) | pages holding nothing, up to $F4D000: given to fast RAM ("Memory layout") | 12,288 (3 pages) | 65,536 (16 pages) |
| $F4D000 | .hibss (vecs.h HIBSS), of 3,072 | 2,860 | 544 |
| $F4DC00 | the Mac ROM's exception vectors (memmap.h MM_ROMVEC) | 1,024 | 1,024 |
| $F4E000 | custom chip cells, CIA-A cells, CIA-B cells, zero page, scratch page | 20,480 | 20,480 |
| $F53000 | boot tables (MM_BOOT_TAB to MM_FULL_TAB), lent to fast RAM ("Memory layout") | 16,384 | 16,384 |
| $F57000 | full tables, 163,840 reserved; used at 64 MB (the console's "[mmu] full tables" line): rom, macfs 69,632, bench 68,608, aros 69,376 (release: no console) | 163,840 | 163,840 |
| $F7F000 | handoff page | 4,096 | 4,096 |
| $F80000 | Kickstart (12,288 of it, 3 pages, given to fast RAM: "Memory layout") | 524,288 | 524,288 |

The cartridge's room (cart_room, the build's "bytes free" line): 34,240 bytes, RELEASE=1 88,976 (the
renderer's tables are in exec memory, cart/vecs.c rnd_alloc; the Hardware Diagnostic and the file
search are the menu module's, docs/bootmenu.md; the blitter's fast paths, CN1, about 1.7 KB for copies and 1.1 KB for D-only blits, and the longs with the copies' planner 1.4 KB more; RELEASE=1
links without the RAM log ring; 4,352 and 66,560 with the save states' file slots, CN7, after the load of a picked
ADF file went into the menu module; 4,560 and 66,448 with the save states' load, CN7, which took 224 bytes after Paula's
manual-mode queues, 2,048 bytes, went to the renderer's tables in exec memory: 2,048 bytes less free fast RAM in every
image; 4,256 and 64,576 on 2026-12-24, after memmap.h's mm_build, which vecs.c and chip.c each held, was made one: mm_full;
12,016 and 70,928 from 5,344 and 65,616 on 2026-12-25, after the save states became a module of the boot disk, which takes
7,884 bytes of fast RAM, RELEASE=1 6,004, from WHDLoad's first start on (8,428 and 6,404 since WHDLoad's place is in their key):
cartridge.md "Save states";
11,696 and 70,624 with the calls of the chips' module, which takes 20,432 bytes of fast RAM, RELEASE=1 20,380, 15,944 of them
tables, from every cold start on: cartridge.md "The chips' module"; 12,480 and 71,296 with what was merged that day;
10,048 and 68,928 with the display window at its place and what was merged before it; the window took 352 bytes, RELEASE=1 256, and
832 of the chips' module; a CLXDAT that is read by the line took 224 bytes more, RELEASE=1 288, and 3,636 of the module: cartridge.md
"The chips' module", the collisions; the sprites on lines without bitplanes, the playfield written there and the sprites finer than
the playfield took 752 bytes, RELEASE=1 736, and 3,008 of the module: 7,328 and 66,176 with what was merged before them).
14,032 and 67,552 from 4,192 and 63,088 on 2026-12-26, with nothing changed in what the port does. In bytes of the development build, those of RELEASE=1 the same unless said:

- 1,792: four buffers of the renderer moved from the .bss to its tables in exec memory (chips/chips.h struct rtab: clut, r, dpf; raw32 from .hibss): 3,872 bytes
  less free fast RAM in every image. Before the tables exist the CLUT's colours are not kept, so the first load after them is a whole one;
- 2,316 (RELEASE=1 none, it has no such counts): the counts of trapped writes (chip.c trap_tab, cia_tab) lie in .hibss, where raw32 was. The planes that a
  line does not have are read from the zero page and no longer from 256 zeros there (vecs.c c2p_zero);
- 1,024: the sector buffer of scsi_init serves floppy/adffile.c after it (blk), whose other one went into .hibss; the layout record that relayout
  makes at a start lies in the crash record's sector buffers (crash_sec);
- 1,820: scsi.c with its blocks laid out without copies of their ends (Makefile). In HWProbe SPEED (qemu, whose disk takes no time of its own) reads and writes of 64 KB
  are 1.0 and 1.3 % slower, single blocks 0.5 %;
- the rest, development build only: console lines of several texts and numbers go through one call (vecs.c logf_), 60 lines, and the heartbeat's counters through a table. The
  text on the console is the same.

The per-line tables of a program that has the machine (cartridge.md "The beam") took 480 bytes of it, RELEASE=1 480, and no idle page.
Extended floppy images (floppy.md) took 144 bytes, RELEASE=1 208, and 8,632 of the chips' module: 13,664 and 67,024. An
extended image in a drive holds 2.1 MB of fast RAM as WinUAE makes them, an 880 KB one 888 KB as before.
The room is the idle pages' at run time: they are fast RAM until code takes them. None of the block is in exec's lists but the idle cartridge pages, the 3 Kickstart pages and the 4 pages
of the boot tables.

### Kickstart, the extension and the boot shell

One run of the rom image whose S:Startup-Sequence holds only `MakeDir S:Probe` and HWProbe SYSTEM and
SOFTWARE (no SetPatch, Picasso96, IPrefs or Workbench; a scratch run of 2026-12-11, not a suite test, made
before the renderer's tables, 18,592 bytes, were taken from exec's memory):
free fast 63,376,480, chip 2,041,656 bytes, so 598,816 bytes of fast RAM and 51,368 of chip RAM in use
(37,248 bytes of chip RAM more than at the desktop: the boot shell's screen is a native one here).
Without HWProbe (284,520 bytes of code, 32,768 of stack) about 281,500 bytes of fast RAM remain for exec,
the Kickstart modules, the extension's devices, dos.library with its handlers and the boot shell; of them
32,928 bytes are the tasks' stacks (Tasks section: console.device and input.device 4,096 each,
macscsi.device 8,192, DF0, DF1 and DH0 2,400 each, ramlib 2,048, CON 3,200, and in development builds the
process "Boot log" of cart/bootlog.c 4,096, which ends 10-12 s after the Workbench process exists). exec
keeps no owner per allocation, so the rest is not split further.

### Loaded from disk at the desktop

The rom image's desktop held 1,432,032 bytes of fast RAM more than that shell (2,030,848 - 598,816, both
before the renderer's tables were taken from exec's memory, which adds to both).
Of it, code loaded from the test volume (hunks; the files the Libraries and Tasks sections name, which the
ROM's resident list in Software.txt does not hold; the volume's S:Startup-Sequence runs C:SetPatch, the
monitor files of DEVS:Monitors (p96/install.py adds Mac), C:IPrefs and C:ConClip before LoadWB):

| Part | Bytes in memory |
|---|---|
| LIBS:68040.library 37.30 | 41,240 |
| LIBS:locale.library 40.4 | 17,448 |
| LIBS:iffparse.library 40.1 | 6,680 |
| LIBS:Picasso96/rtg.library 40.3945 | 204,400 |
| LIBS:Picasso96/emulation.library 40.389 | 37,824 |
| LIBS:Picasso96/fastlayers.library 40.48 | 1,344 |
| LIBS:Picasso96/Mac.card 1.0 (this build, out/p96/Mac.card) | 19,256 |
| C:IPrefs | 13,456 |
| C:ConClip | 2,384 |
| sum | 344,032 |

cybergraphics.library 41.4, cgxvideo.library 41.6 and vilintuisup.library 2.9 are in the Libraries list
without a file of those names on the volume (which file adds them is not determined). Process stacks the
desktop adds (Tasks section, the size each was given): Picasso96 4,000, ConClip 3,000, IPrefs 3,500,
Workbench 6,000 (the ROM's workbench.library); the rom image's 13 tasks hold 76,100 bytes of stack in all,
HWProbe's 32,768 among them. The rest, about 1,071,500 bytes, is allocated at run time by these programs, the
Startup-Sequence's commands (ENV: and T: in the RAM disk) and the Workbench; exec keeps no owner per
allocation, so it is not split further. Picasso96 board memory: with Picasso96 Memory Automatic
(the default) the board's memory is the video RAM (1,966,080 bytes on qemu's Quadra 800: System.txt
"Picasso96", Board 0), none of it system RAM; each "+ n MB" choice puts the video RAM's size plus n MB in system RAM at
MM_P96_WIN (p96.md "Picasso96 Memory", memmap.h mm_p96_bytes).

The release image has 55,120 bytes more fast RAM free than rom: 13 idle cartridge pages more (it links without
the RAM log ring) and 1,872 bytes less in use (2,047,568); its other block parts differ as the table above
shows, none of which is in exec's lists. The AROS ROM: its extension image takes 512 KB
of RAM after chip RAM (memmap.h MM_ROMX, MM_ROMX_SIZE; stage 2 copies aros-ext.bin there), and no
Kickstart pages are given to fast RAM there (the 8 idle cartridge pages are): its top fast list ends at $43C7FFF
against $444AFFF, 536,576 bytes (the 512 KB and the 3 pages) less; in use at its Workbook in one run 915,080 bytes of fast RAM and
49,368 of chip RAM, 18 tasks with 161,796 bytes of stack (the spread above: AROS's figures vary).

### MacFileSystem per mount

One process and one copy of the code serve every mount entry of DosType 0x4D414300 (cd-hfs.md
"Filesystem handler", Processes): the first handler started is the server, and its FileSystem.resource
entry gives every later mount its seglist (3.1 source v40_src/workbench/c/mount/mount.c 539-570), so
dos.library loads no further copy (blib.c 894-913). A later mount's process passes its startup packet to
the server and ends, its 8,192-byte stack with it.

| Part | Bytes | Source |
|---|---|---|
| code, data and bss, one hunk (macfs.ld), once | 75,448 | hunks (out/macfs/macfs.elf .text 75,440, release build; cd-hfs.md "Code size") |
| the HFS+ back end, L:MacFileSystem.hfsplus, once while an HFS+ volume is mounted | 30,236 | hunks (out/macfs/hfsplus.elf .text 30,228; cd-hfs.md "Back ends loaded when used") |
| in its place with the extra HFSPlusWrite: the back end that also writes, L:MacFileSystem.hfspluswrite | 76,504, and the nodes of the volume's trees that it holds: those changed, and up to 64 others (16 where they come to more than 256 KB) | hunks (out/macfs/hfspluswrite.elf .text 76,496; macfs/hfspw.c cache_trim) |
| the ISO 9660 back end, L:MacFileSystem.iso, once while an ISO 9660 volume is mounted | 7,456 | hunks (out/macfs/iso.elf .text 7,448) |
| the server's own stack, once | 65,536 (AllocVec) | macfs/handler.c handler_entry |
| the server process's stack from its mount entry, once | 8,192 | cdfs/install.py macfs() StackSize |
| the memory pool, once | puddles of 65,536 bytes, taken as malloc needs them (none while no volume is mounted); requests above 16,384 bytes on their own | handler.c handler_main CreatePool, libc.c 20 |
| per mount entry: its struct unit with its message port | 184 (AllocVec of 176 bytes) | macfs/handler.c unit_open |
| per mounted volume of a back end in a load file of its own: the read cache | up to 8 chunks of 32 KB, 262,144 bytes, each taken when first read | macfs.h 137-139 NCHUNK, CH_SIZE; vfs.c 37 |
| per mounted HFS volume: libhfs's block cache | 69,776 (one bcache: 128 buckets of 32 bytes, 32 hash slots, 128 blocks of 512 bytes; sizeof with m68k-elf-gcc) | libhfs/libhfs.h 76-90, block.c 49 |

Measured with no medium in any drive (ramfree): the macfs image, six mounts (CD0, MAC0-MAC3, ICD0) with
diskimage.device, has 477,824 bytes less fast RAM free than rom (61,748,328 in three runs; HWProbe SYSTEM
lists one process "MacFileSystem" with the 65,536-byte stack); with the HFS+ and ISO 9660 back ends in its
code it had 513,304 bytes less (61,712,848): the load files, not loaded with no such volume, save 35,480
bytes, the core's .text 35,480 bytes smaller (95,688 to 60,208). With a process and a copy of the code per
mount it had 1,351,440 bytes less: one process saves 838,136 bytes, five times the code (93,856 bytes
then), the 65,536-byte stack and the 8,192-byte process stack (837,920), less the 1,840 bytes the server
adds to the code, plus the five processes' own structures. Before the per-unit state and the smaller
code, one run of the image without diskimage/install.py, five mounts (a scratch run of 2026-12-11, not a
suite test), had 1,146,936 bytes less than rom: 229,387 bytes per mount, of which code and the two
stacks made 200,984. The sixth mount with diskimage.device (26,400 bytes of code, hunks of the Aminet
archive's Devs/diskimage.device), its two unit processes (32,768-byte stacks each) and IDF0 (DosType
DOS\0, a 4,096-byte stack) took the other 403,952 bytes then, its own copy of the handler's code among
them.

## Memory Options

Memory Options shows the installed RAM in a list: every RAM range the Mac reported (HWINFO[24..40]),
the totals (chip RAM, fast RAM in use, fast RAM not used under the limit, reserved), then every part
of that RAM by physical address, from the extension's own accounting (cart/vecs.c add_fast_ram, struct
mem_info): chip RAM, the block (Extension, MMU Tables, Handoff Block, Kickstart), fast RAM and fast RAM
not used, a frame buffer in RAM, RAM the MMU does not map. Memory choices:

| Choice | Fast RAM limit (HWINFO[18]) |
|---|---|
| Maximum (size) | all ($FFFFFFFF) |
| Two tiers | the largest power of two not above half, and not above a quarter, of the maximum; each at least 1 MB, equal tiers merged (64 MB of RAM: 16 MB and 8 MB; 20 MB: 4 MB and 2 MB) |
| Custom | the Custom Size slider: 512 KB steps below 4 MB, 1 MB steps above, the maximum as its last step |
| Chip Only | 0 |

Chip RAM (cycle gadget below the list; HWINFO[17] bits 29-31, settings block [14] bits 13-15):
Automatic (2 MB), 512 KB, 1 MB, 2 MB, 4 MB, 8 MB. Sizes that leave less than the 1 MB block and 1 MB
of fast RAM are ghosted. The next ColdReboot lays the memory out again around the block where it is
(cart/vecs.c relayout; floppy images kept across that ColdReboot come back from their SCSI disks);
a saved size places the block above it at the next Mac startup. Below 2 MB chip RAM is mirrored up to
2 MB, as Agnus wraps chip addresses, and exec's sizing stops at the mirror; above 2 MB the cartridge
raises exec's sizing bound (coldstart.asm LOC_MEM_UPPER) and the custom chips' DMA pointers address
the whole chip RAM (vecs.h chip_mask). The AROS ROM tests chip RAM up to 2 MB as well (arch/m68k-amiga/boot/
rom_init.S, after its call of the cartridge at $F00000); the cartridge raises that bound too (cart/vecs.c
patch_locmem). Test build: `make S2FLAGS=-DMMCHIP=<bytes>`; on the -kernel bench `-append chipram=<MB>`.

With 4 MB of chip RAM (tests/run.py --chip 4, 64 MB of RAM, qemu, 2026-12-17) the suite passes 52 of 52: 50 in the
whole run, auto and ramfree after the two test fixes below (at the default size the same suite passes 52 of 52).
Exec's MaxLocMem is $00400000 and every boot's layout line reads "chip RAM 4096 KB (exec: 4096 KB)" (cart/vecs.c
add_fast_ram's line; run.py chip_seen). Free chip RAM at the Workbench (HWProbe SYSTEM and SOFTWARE, ramfree) is
4,176,056 bytes, 4 MB minus the 18,248 bytes the system holds there, as with 2 MB (2,078,904); free fast RAM is
2,097,152 + 544 bytes less, the 544 the M-bit collector's growth (cart/vecs.c mb_alloc: a byte per 4 KB page and a
pointer per 256 KB of chip RAM, 1,120 bytes against 576); the largest fast block is unchanged (all five images).
Found on the way and fixed: the AROS ROM's bound above (AROS saw 2048 KB of a 4096 KB layout); ramfree's --chip
reference without the collector's growth; auto pressed the mouse button only after stage 2's automatic-mask line,
which follows the countdown, and in both runs at 4 MB the menu stub (bm_stub.c) looked at the button before it
arrived (no "[bootmenu] menu module" line): the test presses it during the countdown now, as the other menu tests do.

With 8 MB of chip RAM (tests/run.py --chip 8, 64 MB of RAM, qemu, 2026-12-19; mm_chip_fits: 8 MB of chip RAM and the 2
MB beside it fit in 64 MB, no test needed 128) the suite passes but for ramfree, which falls short of
its reference by the same bytes as at the default size (the figures of 681fd52: rom free fast
99,992 bytes short at 8 MB, 100,024 at the default size, the other images alike within 32; it is
memory the renderer takes at every start, cartridge pages no longer idle, and Mac.card's code); against the same build's figures at the default size free fast is
0 to 32 bytes above what the sizes give. Every boot's layout line reads "chip RAM 8192 KB (exec: 8192 KB)". Free chip
RAM at the Workbench is 8,370,360 bytes, 8 MB minus the same 18,248; free fast RAM is 6 MB + 1,632 bytes less (the
M-bit collector: 2,208 bytes against 576). The largest fast block shrinks: the fast RAM below $A00000 is then
$800000-$8FFFFF beside the block's view at $900000 (memmap.h, low placement; 7 MB with 2 MB of chip RAM), and the
desktop's fast allocations that no longer fit there come out of the largest block: rom and release 1,295,696 bytes
less, macfs 1,592,008, bench 312,648, aros 32,840 (ramfree compares it with its reference less at most the chip RAM
added).
The renderer's lines past 311 (a programmed beam, cartridge.md "The beam") take fast RAM only once a beam has them: 1,088
bytes and 135 a line, 43,208 for the 312 lines of the start, 72,100 for 526 lines, 139,328 for 1,024 (cart/vecs.c ln_set, ln_fit).
Nothing is set aside for a program that has the machine for itself: its larger tables come from exec's lists when its beam
has the lines, beside the start's 43,208 bytes, and go back when it ends. Set aside at every start they would be 28,892 bytes for 526 lines, 96,120 for 1,024.
The lines kept for CLXDAT (cartridge.md "Collisions on demand") take 24,576 bytes behind the copper's moves and 288 in struct rtab. The
chips' module has 2,048 bytes for the collisions of each line (chips/chips.c cx_hit).
DMA above 4 MB (test dmahigh, every run of the suite: -append chipram=8 on the -kernel bench): bench/dmahigh takes 64
KB chip blocks until one starts at $400000 or above ($402608, after 64 blocks), blits there (a plain copy, a D-only
fill, an A-shifted A-B-C blit) and reads every D word back as its model, the pointer cells at their end addresses
($406DD8, $407F68, $408EA0); Paula channel 0 plays a sine from the block by DMA: 1000 Hz (998.6) in every 20 ms window
of the tone in qemu's WAV output (49 windows, 999 cycles at a low load). A build with the pointers cut to 22 bits
fails it (every D word still $DEAD, the WAV silent).
Found on the way and fixed: the 68000 compatibility's rewrite of a hand-built 68000 interrupt frame (cart/m68k.c
m68k_patch_handler) took chip RAM programs below 2 MB only; its bound is the end of chip RAM now (dmahigh's handler at
$40C608 rewritten; with the 2 MB bound its RTE ended in an access fault); ramfree's --chip reference for the largest
fast block (above); log waits whose pattern ended open ("[^\n]*") matched a line half written (blitcheck read "[vecs]
boot settings (saved on" at a load of 55): they wait for the line's end now. A Paula buffer shorter than the 30 ms the
channel renders at once shares its end interrupt with the next (cart/paula.c wrap): 1001 interrupts of 32-sample
buffers took 2.5 s, so dmahigh plays 111 ms buffers (since 2026-12-25 each buffer has its own interrupt: cartridge.md). Three tests failed at both sizes and were mended (2026-12-19):
vram512 (its automatic masks without Agnus, which a block before version 9 gets), pdmafault (the Mac ROM ran into a
pseudo-DMA stall in its own reads of the CD-ROM: the disc goes in once stage 2 runs), seriallink started from a
shell's background job (SIGINT is ignored there: serlink_bridge.py is ended with SIGTERM). Failures under host load
that passed when run again at a lower one: hwtest (VIA2 timer 1 one-shot at a load of 55; the restart after a key
missed twice at 112), traps (CIA-B TOD on VBR 0 at IPL 7: 0 carries, load 32), sound (933.7 and 976.1 Hz), joystick
and menu (a key or button missed), speed (SCSI read 512 bytes 15-30 % slow, load 32), dmahigh (819.9 Hz over the whole
span: the 1000 Hz tone with parts missing; at a load of 89 twice, 689.2 and 580.8 Hz, so it measures the pitch per 20
ms window now), whdload (Turrican 3 back on the Workbench right after the takeover, no exception logged), sprites
(phase 3 not reached in time), seriallink (the DaynaPORT not found in time).

The limit counts exec's $C00000 memory first. Exec does not size that memory (cart/vecs.c patch_extmem): the
call of sizeExtMem becomes `lea` of its end, the layout's or the limit in whole 256 KB blocks, and with Chip
Only "none". sizeExtMem looks for a mirror of the custom chips with INTENA writes at $F09A in each block, at
every ColdReboot too: it left $7FFF at $DBF09A inside the ROM update modules of OS 3.9 that SetPatch had put on
KickMemPtr, and SetPatch 44.38, which sums them, raised Alert $01000003. The settings block holds the limit as 0 (all),
1 (8 MB), 2 (Chip Only) or any other limit in bytes.

Picasso96 Memory (cycle gadget on the same page): p96.md "Picasso96 Memory".

### 24-bit addressing

24-bit addressing (HWX[7] bit 8, settings block [53] bit 8; set by the CPU Options page with a
68000, 68010 or 68EC020 choice): the user-mode tables map every 16 MB of the address space onto the
low 16 MB, so programs that keep flags in the top byte of addresses run as on those CPUs (cart/chip.c
mmu_user_tables). Supervisor mode keeps the full tables; the TT registers become supervisor only. The
Mac I/O and video pages the task-level drivers use ($50F00000-$50F3FFFF, $F9000000-$F91FFFFF,
$F9800000-$F983FFFF) keep their own addresses in user mode; fast RAM above 16 MB is not used. Test
build: `make S2FLAGS=-DMMA24`.
