# Memory: layout and Memory Options

Where AmigaOS's memory lies in the Mac's RAM, the MMU tables, ColdReboot, and the Memory Options page (fast
RAM limit, chip RAM size, 24-bit addressing). Index: ../README.md.

## Memory layout

AmigaOS's memory lies in the Mac's physical RAM as memmap.h lays it out, and the 68040 MMU presents it
at the Amiga addresses (stage 2 at the cold start, the cartridge at a ColdReboot and on the -kernel
bench):

| Physical (low placement) | Amiga address | Contents |
|---|---|---|
| $000000 | $000000-$1FFFFF | chip RAM (2 MB) |
| $300000 | $F00000-$FFFFFF, and $300000-$3FFFFF read only | the block: cartridge $F00000, custom chip cells $F4E000, CIA-A cells $F4F000, CIA-B cells $F50000, zero page $F51000, scratch page $F52000, boot tables $F53000, full tables $F57000-$F7EFFF, handoff page $F7F000, Kickstart $F80000 |
| $200000, $400000 up | $200000-$2FFFFF and $400000-$9FFFFF, then $C00000-$DBFFFF, then 16 MB up | fast RAM; the second range is exec's $C00000 memory (whole 256 KB blocks), only when RAM is left after the first |
| $3B6000-$3B7FFF, $3C5000-$3C5FFF | after the last fast RAM (64 MB: $4440000-$4442FFF) | fast RAM: the Kickstart pages of the modules switched off (below) |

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
  added to fast RAM after the end of the last fast extent (memmap.h mm_ksgive; the layout record keeps the
  pages, ksfree, for every later layout). The Kickstart address of such a page then maps the zero page and reads
  as 0, which is what the checksum is refitted with. Found by a RomTag scan of the running ROM at the first
  start of a Mac boot (vecs.c ks_free, which also builds the boot tables again), so it holds for any 3.1
  ROM; not under the AROS ROM. 40.063: 3 pages, 12288 bytes ($FB6000-$FB7FFF in scsi.device,
  $FC5000-$FC5FFF in trackdisk.device; the other modules hold no whole page); the same rule on the 40.068
  ROM file: 3 pages too ($F88000-$F89FFF, $FCC000-$FCCFFF). Kickstart's write sites inside these modules are not rewritten
  (tests/kssites.py leaves them out).
- The cold start: stage 2 builds the layout record (handoff page $F7FC00) and the boot tables, and
  takeover copies cartridge, tables, handoff page and Kickstart into the block (the payload buffer
  first moves out of the way when it overlaps the block), switches translation on from the handoff
  page at its own physical address (the boot tables map that page there too) and jumps to $F800D2.
  exec's TypeOfCPU would set the TT registers over the whole address space (exceptions.asm 518-530):
  the cartridge's early hook makes those MOVECs NOPs before TypeOfCPU runs.
- The boot tables (no write protection) run exec's cold start up to the cartridge's resident init,
  which builds the full tables and switches to them. A ColdReboot goes back to the boot tables
  (cart.S goaway), so the mapping stays.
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
a jump back into the Mac ROM), CD32 pad serial protocol (programs clocking the pad themselves).

### Programs that take the MMU

The MMU tables, the TT registers and with them the Mac I/O mapping and the custom-page traps belong to
the cartridge. Two hooks keep them:

- exec Supervisor() (cart.S super_hook): the MMU probe of 68040.library 37.30 (Workbench 3.1) and 44.2
  (OS 3.5 and 3.9, Extras/Libs; one file, sha256 f8334ed9…), a supervisor routine that starts
  `movec dtt1,d1; and.b #$9f,d1` (4E7A 1007 C23C 009F; 37.30 at $5EE, 44.2 at $5F8), is answered 0 ("no
  MMU"), so the library never installs its own tables (37.30 at $646, 44.2 at $650) and runs as on a
  68EC040 with its FPU emulation. The heartbeat's `mmuprobe` counts the answers: 1 per start with such a
  library.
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
  are not resident modules (Enforcer, MuForce, WHDLoad without NoMMU) are not checked.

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
the whole chip RAM (vecs.h chip_mask). Test build: `make S2FLAGS=-DMMCHIP=<bytes>`.

The limit counts exec's $C00000 memory first: below the size of that memory the extension sets the
upper bound of exec's sizing of it to the limit in whole 256 KB blocks, and Chip Only skips the
sizing (cart/vecs.c patch_extmem). The settings block holds the limit as 0 (all),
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
