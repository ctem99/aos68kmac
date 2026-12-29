# Memory: layout and Memory Options

Memory layout in the Mac's RAM, MMU tables, ColdReboot, RAM use by part, Memory Options page (fast RAM limit, chip RAM size, Disk Cache, 24-bit addressing).
Index: ../README.md.

## Memory layout

Layout in the Mac's physical RAM: memmap.h. Mapping to the Amiga addresses: 68040 MMU, set up by stage 2 at the cold start and by the cartridge at a
ColdReboot and on the -kernel bench.

| Physical (low placement) | Amiga address | Contents |
|---|---|---|
| $000000 | $000000-$1FFFFF | chip RAM (2 MB) |
| $300000 | $F00000-$FFFFFF, and $300000-$3FFFFF read only | the block: cartridge $F00000, custom chip cells $F4E000, CIA-A cells $F4F000, CIA-B cells $F50000, zero page $F51000, scratch page $F52000, boot tables $F53000, full tables $F57000-$F7EFFF, handoff page $F7F000, Kickstart $F80000 |
| $200000, $400000 up | $200000-$2FFFFF and $400000-$9FFFFF, then $C00000-$DBFFFF, then 16 MB up | fast RAM; the second range is exec's $C00000 memory (whole 256 KB blocks), only when RAM is left after the first |
| $348000-$34CFFF (RELEASE=1 $33F000-$34CFFF) | after the last fast RAM (64 MB: $4440000-$4444FFF; RELEASE=1 to $444DFFF) | fast RAM: the cartridge's idle pages ("Idle cartridge pages given to fast RAM") |
| $3B6000-$3B7FFF, $3C5000-$3C5FFF | after those (64 MB: $4445000-$4447FFF; RELEASE=1 $444E000-$4450FFF) | fast RAM: the Kickstart pages of the modules switched off ("Kickstart pages given to fast RAM"; the pages of 40.063) |
| $353000-$356FFF | after those (64 MB: $4448000-$444BFFF; RELEASE=1 $4451000-$4454FFF) | fast RAM: the boot tables, lent from resident init up to the next ColdReboot ("Boot tables lent to fast RAM") |

### Mapping of chip pages, block and unused pages

| Amiga address | Mapping |
|---|---|
| $DFF000, $BFE000, $BFD000 | custom chip page and CIA pages: the cells in the block |
| $DFE000, $DFD000, $DFC000 | writable aliases of the cells |
| $DFA000 | page 0 |
| $DFB000 | the cartridge's vector table |
| $300000-$3FFFFF | the block at its own physical address (memmap.h MMX_VIEW; low placement, block below $A00000), with the attributes it has at $F00000; read only in the full tables, writes dropped and recorded ("Protected pages") |
| $BFF000-$BFFFFF | a page of RAM in the block (cart/link.ld cia_none_page) |
| every other page below 16 MB | the zero page: reads as 0, read only in the full tables; writes to it dropped by the cartridge (cart/chip.c) |

- View of the block at its physical address: read by programs that walk the MMU tables from the physical addresses in SRP and the table descriptors.
  WHDLoad with NoMMU checks the tables so; without the view it stops with "the current MMU setup does contain invalid descriptors" (James Pond 3 CD32).
- Distance of the block from chip RAM: 1 MB above the end of chip RAM and its mirror (2 MB at the least); that 1 MB is fast RAM. exec's chip RAM
  sizing writes at that end (coldstart.asm 862-879). Through a view there the write would reach the cartridge's first long, and the next ColdReboot
  would not find the cartridge.
- Addresses above 16 MB with nothing behind them: "Addresses with nothing behind them".
- Zero page: Kickstart's probes of the Gayle, clock and autoconfig addresses read zeros.
- $BFF000-$BFFFFF is decoded by neither CIA (CIA-A is selected while A12 is low, CIA-B while A13 is low). A supervisor stack that reaches the page
  (Turrican 3 under WHDLoad 18.2, SSP $BFF008) takes exception frames there.

### Protected pages

Write protected in the full tables. A write by a program that has gone astray is dropped, in user and supervisor mode alike, and the program goes on.

| Pages | Protected | Written rightly |
|---|---|---|
| Kickstart, $F80000-$FFFFFF; an extension ROM, $E00000-$E7FFFF | from the end of the resident init (vecs.c vecs_init, chip.c prot_set) to the next ColdReboot | before that by the port's changes of the copy, the Line-A sites the last of them; at a ColdReboot, which runs on the boot tables (cart.S goaway); by a Kickstart file, whose module lifts the protection first (kickfile/kickfile.c KfSwap) |
| Cartridge, whole pages of code and constants, $F00000 up to the page in which its data begin (link.ld cart_data) | the same | the branch to Akiko in the access fault handler (chip.c prot_w) |
| View of the block, $300000-$3FFFFF | always | by nothing |
| Page 0, $0-$2F and $60-$BF: address 0, ExecBase, vectors | while the system runs | a vector: a word or long that leaves an even address in RAM or ROM there; 0 at address 0 |

Not protected:

| Memory | Reason |
|---|---|
| Cartridge data, from the page of cart_data on (that page's last code and constants too) | variables written at every tick |
| Full tables, handoff page | descriptors changed at every trap; values of Mac.card and the drivers |
| Rest of page 0 | nobody's: with a 68040 exec's chip memory list begins at $1000 (exec/coldstart.asm, LOWEST_USABLE_040), so no chip RAM in use shares the page. A program that writes there uses the page as its memory |
| Page 0 of a program that has the machine | games, WHDLoad: a takeover (cartridge.md "Vector table and interrupts of programs"), INTENA's master bit clear, or IPL 7 |

- "The system runs": INTENA's master bit set, the writer below IPL 7, no takeover (chip.c low_fault). exec's Alert clears the master bit before it writes 'HELP' to address 0.
- Page 0 opens at a vector written rightly, at the first write into its rest, or, after a write dropped there, at the 64th; it is protected again at the next program's
  start. While it is open nothing is dropped there.
- Mark in the descriptor: W, and UR (bit 11), which "are reserved for use by the user" (M68040 User's Manual 3.2.2.3; memmap.h MM_PROT).
- A MOVEM, MOVE16, TAS or CAS (on qemu every write) runs once, traced, with the scratch page in place of the protected one, a copy of it (chip.c void_fault). The handlers
  lie in such pages themselves: the descriptor is changed as the last step before the instruction and put back before the handler's first (cart.S prot_go,
  prot_v2, prot_v9).
- User mode on tables of a program's own (Macintosh Software Support): its faults are its own (chip.c prot_seen).
- Record: one entry of the crash report for a start, a line for each place (diagnostics.md "Machine reports"); console `[prot] write dropped: address ADDRESS, pc PC`.

### Addresses with nothing behind them

Above 16 MB: past the last RAM, and what the Mac answers with a bus error from $40000000 on. Below 16 MB: the zero page.

| Access | Result | Code |
|---|---|---|
| Data read by a program or the system | 0, no exception | vecs.c nothing_there, chip.c nothing_take |
| Data write | dropped, no exception | the same |
| Instruction fetch | exception $02 | exec's handler, crash record |
| MOVE16 | exception $02 | the same |
| Any, with a handler of the program's own in vector 2 (WHDLoad, MMU tools) | that handler | cart.S acc_fault |
| Any, by a task whose trap code has the long $42455252 before it | exception $02 for that trap code: the probes of HWProbe and macether.device | vecs.c TRAP_MARK |
| By the cartridge's code, or in one of its handlers | exception $02, crash record, restart | vecs.c exc_report |
| In a system function that the cartridge called (development builds) | exception $02, crash record: a return address into the cartridge (behind a JSR or BSR of its code) in the 96 bytes from the stack pointer on | vecs.c nothing_there |

The first 16 are in the log: `[mmu] nothing at ADDRESS: pc PC ssw SSW task NAME`. A driver of the port on the disk (Mac.card, macether.device) counts as a
program: its wild access is in the log alone.

What the machines do:

| Machine | An access that nothing answers | Source |
|---|---|---|
| A1200 | "The A1200 terminates all cycles normally, except for issuing _BEER on some PCMCIA access cycles". Its address space is 24 bits; a processor board "must hide accesses outside the 24-bit space", and how a board ends those is in no document read | Commodore, A1200 Functional Specification 1.6, Appendix B |
| Machines with Gayle | DTACK is generated for every address range without a rule of its own | Gayle Specification, 14.0 "DTACK Generation" |
| A3000, A4000 after RESET | After about 9 microseconds Fat Gary "asserts both DSACKs to terminate the cycle": no bus error. Bit 7 of $DE0000 set: *BERR after about 250 ms | Fat Gary Specification, 6-54 "Bus Timeout" |
| A3000, A4000 under their own ROM | Bus error. exec clears bit 7 of $DE0000 at its start, expansion.library sets it (`move.b #$80,$DE0000`) at the end of the configuration | 3.1 source exec/coldstart.asm, expansion/config.asm; the instruction is in the ROMs 40.068 and 40.070 (A4000) and 40.055 (A3000), and in no A1200 ROM |

Passages:

| Source | Text |
|---|---|
| Fat Gary Specification, 6-54 | "Writing a 0 to this bit enables DSACK timeout, and a 1 enables BERR timeout (after a RESET, DSACK timeout is enabled). DSACK timeout counts for 32 C1 pulses (approximately 9 usecs), and then asserts both DSACKs to terminate the cycle. BERR timeout takes much longer, counting for approximately 250 msecs before asserting the *BERR signal." |
| the same | "The purpose of the timeout is to keep the system from getting hung up if an address is asserted that selects nothing. [...] This mode [DSACK] was made the default because of compatibility issues. [...] The idea is to get everything running, and then change over to BERR mode." |
| Gayle Specification, 14.0 | "for any address ranges not covered in other sections (such as expansion space), DTACK works as follows: 1. If -OVR or XRDY are not asserted, DTACK is generated at the beginning of S4" |
| 3.1 source, expansion/config.asm | "Enable Bus Timeout. Our choices are: 0 - DSACK after 9 uSecs (default), 1 - BERR after 250 mSecs. Some hardware chokes on 9 uSec timeout (too fast)." |

- Reads and writes: the passages speak of the bus cycle and make no difference between them. A cycle ended without *BERR is complete for the processor: a
  write has gone nowhere, a read takes what is on the data lines.
- The cartridge follows the A1200, for which its Kickstart is made; a write to $DE0000 has no effect, under an A4000 ROM either.
- Value of the data read: in none of these documents. 0, as below 16 MB.
- WinUAE has the registers $DE0000 and $DE0001 the other way round (gayle.cpp mbres_write: $DE0001 enables the bus error).
- An instruction that reads such an address and writes the frame buffer or a Mac register writes nothing: DTT0 and DTT1 are off for that instruction.
- Write-backs of a real 68040 after a write (M68040 User's Manual 8.4.6.7, cases 3 and 5): not run on a Mac; qemu restarts the instruction instead.

### exec's $C00000 memory

Its memory header, which exec puts at $C00000, is moved into a piece of the same memory at the start (vecs.c move_ext_header). A header at $C00000 marks the
internal expansion of an A500, which an ECS Agnus shows as chip RAM at $80000 too; QuadraComposer looks for it and gives Paula addresses below $200000
for samples there. No machine with a 68040 has that memory.

### Kickstart pages given to fast RAM

- Modules: switched off by name in cart/devices/romdev.c: those the cartridge replaces, and scsi.device, card.resource and carddisk.device, for
  hardware a Mac does not have.
- Pages: every 4 KB page wholly inside one such module, from its RomTag to its rt_EndSkip (and its rt_Init there), with no other module's RomTag or
  rt_Init in the page.
- Effect: the page is left out of the block's extent, and its physical page is added to fast RAM after the end of the last fast extent (memmap.h
  mm_give). The layout record keeps the pages (give[]) for every later layout. The Kickstart address of the page maps the zero page and reads as 0;
  the checksum is refitted with that value.
- Search: RomTag scan of the running ROM at the first start of a Mac boot (vecs.c give_pages, which also builds the boot tables again). Valid for any
  3.1 ROM; not done under the AROS ROM.
- Kickstart's write sites inside these modules are not rewritten (left out by kssites.py and kickfile/kssites.h).

| Kickstart | Pages | Bytes | Addresses |
|---|---|---|---|
| 40.068 A1200 | 2 | 8192 | $FB6000-$FB6FFF in scsi.device, $FC5000-$FC5FFF in trackdisk.device |
| 40.063 | 3 | 12288 | $FB6000-$FB7FFF in scsi.device, $FC5000-$FC5FFF in trackdisk.device |
| 40.068 A4000 | 3 | 12288 | $F88000-$F89FFF in scsi.device, $FCC000-$FCCFFF in trackdisk.device |

The other modules hold no whole page.

### Idle cartridge pages given to fast RAM

- Pages: the whole pages from the end of vbr_tab's page up to .hibss at $F4D000, which hold nothing ("The 1 MB block"). vecs.c idle_pages sets them in
  give[] beside the Kickstart pages, at the first start of a Mac boot and of the -kernel bench, also under the AROS ROM. They come first after the last
  fast extent (memmap.h mm_give).
- Count: from the cart/link.ld symbols vbr_tab and hibss, so it follows the cartridge's size.

| Build (2026-12-29) | Pages | Addresses |
|---|---|---|
| development | 5 | $F48000-$F4CFFF |
| RELEASE=1 | 14 | $F3F000-$F4CFFF |

- RELEASE=1 links without the RAM log ring (link.ld BLOG_RING 0): nothing in that build writes or reads it, and the link stops if an object names blog_buf.
- The link-time room (cart_room, the floor of make layouttest) stays the cartridge's: added code takes its pages from this count.
- Their Amiga addresses map the zero page. A ColdReboot touches none of them: cart_state copies .data back and clears .bss and .hibss, below them and
  above them.
- Memory Options shows them as fast RAM, and the cartridge as the block's pages below the boot tables without them (vecs.c add_fast_ram).

### Cold start

1. Stage 2 builds the layout record (handoff page $F7FC00) and the boot tables.
2. The takeover copies cartridge, tables, handoff page and Kickstart into the block. A payload buffer that overlaps the block is moved first.
3. Translation is switched on from the handoff page at its own physical address, which the boot tables map as well; jump to $F800D2.
4. The cartridge's early hook makes the MOVECs to the TT registers in exec's TypeOfCPU NOPs before TypeOfCPU runs. They would set the TT registers over
   the whole address space (exceptions.asm 518-530).

Kickstart's exec writes `move.b #1,$DA8000` right after the early hook (40.068 A1200; a PCMCIA register there). Here $DA8000 is RAM that exec sizes as
$C00000 memory, where kept modules may lie: the write is replaced by NOPs.

### An exec.library kept in RAM

- Origin: SetPatch puts the modules of DEVS:"AmigaOS ROM Update" on ExecBase's KickMemPtr list and calls ColdReboot. An exec among them (45.20) starts
  through ColdCapture: Kickstart's exec calls the cartridge's early hook, then ColdCapture, and the kept exec runs its own cold start without a call of
  $F00000.
- Patches: the early hook patches the kept exec as Kickstart's (cart/vecs.c kept_exec): TypeOfCPU's TT registers, GoAway (cart.S goaway), the sizes of
  chip RAM and of $C00000, DISABLE and ENABLE, and with a CPU chosen in CPU Options its reads of AttnFlags (cart/m68k.c).
- Search: on the list, by TypeOfCPU's words; each address must lie in the layout's RAM.
- Checksum: SetPatch sums the modules at the next start (Alert $01000003 when one changed). A longword behind GoAway's JMP, which no code reaches, takes
  the difference.

### Boot tables lent to fast RAM

- Use: the boot tables (no write protection) run exec's cold start up to the cartridge's resident init, which builds the full tables and switches to
  them. A ColdReboot goes back to the boot tables (cart.S goaway), so the mapping stays. In between nothing uses them.
- Lending: from the full tables on their 4 pages are fast RAM (memmap.h mm_give, extent MMX_LENT), after the Kickstart pages, mapped first above 16 MB so
  that the table room always holds them. vecs.c add_fast_ram makes them a memory list of their own at priority -6, below every other fast RAM list and
  above chip RAM's -10: taken last of the fast RAM. The full tables then map the zero page at $F53000-$F56FFF.
- Every switch back builds them again first, through their fast RAM address:

| Switch | Code |
|---|---|
| exec's GoAway, where ColdReboot and CrashReset (a dead-end Alert()) end | cart.S goaway: on the cartridge's own stack (the caller's may lie in those pages), with the data cache pushed and off and the full tables' root loaded, calls vecs.c boot_rebuild |
| the Early Startup Control's Full Check | bootmenu.c bm_tables: builds its tables there in supervisor mode (the 24-bit user tables do not map them) |

- Condition: at the first start of a Mac boot and of the -kernel bench, when goaway is in place (vecs.c patch_goaway found exec's GoAway: not under the
  AROS ROM). The record keeps them lent across a ColdReboot and a relayout (Memory Options).
- A floppy image kept across a ColdReboot (floppy/drive.c) never lies there: an image does not fit in their 16 KB list. Test reboot writes $FFFFFFFF
  over that list before its ColdReboot.

### Placement and table room

| Placement (parameter of memmap.h mm_layout) | Position | Used |
|---|---|---|
| low | the table under "Memory layout" | cold start |
| top of RAM | chip RAM, the block and the fast RAM asked for at the top of the highest RAM range | test build `make S2FLAGS=-DMMTOP=<fast bytes>` |
| fixed | the block where it is | ColdReboot; -kernel bench, where qemu loads it at $F00000 and the cartridge keeps a copy of the bootinfo at $F7FA00 |

Table room: the full tables take 512 bytes per 32 MB and 256 bytes per 256 KB touched; the 160 KB area holds about 140 MB of RAM. RAM past that stays
unmapped (logged; "Not Mapped" on Memory Options).

### ColdReboot

The early hook enters exec like a cold boot and refits the Kickstart checksum; the cartridge rebuilds its own data (vecs.c cart_state).
Not covered: starting Mac OS from another disk. Needed for it: the Mac's SCSI probing, the xPRAM startup device written from the Amiga side, a jump back
into the Mac ROM.

### Programs that take the MMU

The MMU tables and the TT registers, and with them the Mac I/O mapping and the custom-page traps, belong to the cartridge. Two hooks keep them.

exec Supervisor() (cart.S super_hook):

- **MMU probe of 68040.library.** Versions 37.30 (Workbench 3.1) and 44.2 (OS 3.5 and 3.9, Extras/Libs; one file, sha256 f8334ed9…). A supervisor
  routine that starts `movec dtt1,d1; and.b #$9f,d1` (4E7A 1007 C23C 009F; 37.30 at $5EE, 44.2 at $5F8) is answered 0 ("no MMU"). The library then never
  installs its own tables (37.30 at $646, 44.2 at $650) and runs as on a 68EC040 with its FPU emulation. The heartbeat's `mmuprobe` counts the
  answers: 1 per start with such a library.
- **SetPatch 44.38 (OS 3.9 with Boing Bag 2).** The supervisor routine that it runs before the ColdReboot of its ROM update is left out:
  `move.w AttnFlags(a6),d1` first, then VBR 0 and, on a 68040, DTT0 $0000C040 (4E7B 1006 at 28; file offset $50A8), which makes the low 16 MB
  untranslated for data. With it run, the cartridge's data, its stack and the fast RAM at $C00000 were the RAM of other addresses: access faults in
  goaway's boot_rebuild and no second start. SetPatch 44.13 and 44.17 have no such routine. ColdReboot of exec.library 45.20 runs the same one; the hook
  compares its first word only, as the read may be of the copy of AttnFlags (CPU Options).

exec InitResident() (cart.S ires_hook, vecs.c ires_check):

- Condition: a module loaded from disk (a seglist given, ramlib's path for every library and device opened from LIBS: or DEVS:) whose code writes TC,
  URP, SRP, ITT0/1 or DTT0/1 by MOVEC and has no copy of that probe.
- Effect: the module is not started. InitResident returns 0, ramlib unloads it and the open fails, as with a missing file.
- Report: a recoverable alert names the module for 10 s (intuition TimedDisplayAlert, 500 frames; either mouse button ends it earlier). Console line:
  `[mmu] not started, writes the MMU registers: <its id string>`. Count: the heartbeat's `mmuref`.
- A Supervisor() routine alone could not be checked: mmu.library writes the registers in subroutines that its supervisor routines call.
- Extent of the check: every even-aligned word of the segments, data included. $4E7B followed by a word whose low 12 bits name one of those registers
  counts wherever it lies.
- Not checked: programs that are not resident modules (Enforcer, MuForce, WHDLoad). Their MOVECs are rerouted where they are found (cartridge.md
  "Rerouted instructions"), so the values they write are kept for them and the cartridge's tables stay.

| Module refused | Origin |
|---|---|
| 68040.library 47.1 (its own MMU set-up clears the TT registers) | MMULib |
| mmu.library 47.12 (21.11.2026) | MMULib.lha; used by Picasso96 when it is present (MMULib ReadMe) |
| 68040new.library 43.1 | Phase 5, P5 system disk 4.31 |

| Files with such words | Kind |
|---|---|
| 68040.library 37.30 | the only one of the test volume's load files; has the probe |
| the project's menu module | loaded by the stub, not by InitResident |
| the project's HWProbe | a program; two data words of a table at $3AA42 and $3AAE6 of the file, no such instruction |

## RAM use

Conditions: 64 MB in qemu, Kickstart 40.063, the test volume (bench.md "Test volume"), 2026-12-11 at commit 681fd52, unless a date stands beside the
figure. A figure from one run of an image names the run.

| Source | Data |
|---|---|
| ramfree | the Memory, Tasks and Libraries sections of HWProbe SYSTEM at the desktop, written by a former automatic test of that name (removed with its reference files on 2026-12-24; its figures are kept here) |
| nm | m68k-elf-nm on out/cart.elf (development build) and out/release/cart.elf (RELEASE=1): the cart/link.ld symbols |
| hunks | the hunk header of the file on the test volume or in out/: LoadSeg takes each hunk's size plus 8 bytes, in exec's 8-byte steps |

### Free at the desktop

2026-12-24, one run each, bytes:

| Image, Kickstart | Free chip | Free fast | Largest fast block | Free fast below 681fd52 |
|---|---|---|---|---|
| bench: -kernel, 40.063 | 2,078,904 | 62,191,144 | 53,755,872 | 67,808 |
| release: RELEASE=1, single image, 40.063 | 2,078,904 | 62,251,032 | 54,861,792 | 63,008 |
| bench, 40.068 A1200 | 2,078,904 | 62,187,048 | 53,751,776 | |
| release, 40.068 A1200 | 2,078,904 | 62,246,936 | 54,857,696 | |

- Kickstart pages given to fast RAM: 40.068 A1200 2, 40.063 3; difference 4,096 bytes.
- The images rom, aros and macfs were not run again; they make the same allocations.
- Before the renderer's per-line tables were made for 312 lines and the two kept copper lists shared one buffer, free fast RAM was 161,352 bytes less in
  each of the four ("What the renderer and the cartridge took since").

Commit 681fd52 (2026-12-17), the smallest of three runs, bytes. Spread: the largest minus the smallest; for the free fast RAM of rom, bench, release and
aros, which hold no MacFileSystem, of six runs.

| Image | Free chip | Free fast | Largest fast block | Spread (chip, fast) |
|---|---|---|---|---|
| rom: Mac ROM path, single image (as wb_rom) | 2,078,904 | 62,258,920 | 54,833,120 | 0, 512 |
| bench: -kernel (as wb_bench) | 2,078,904 | 62,258,952 | 53,784,544 | 0, 512 |
| release: RELEASE=1, single image | 2,078,904 | 62,314,040 | 54,886,368 | 0, 0 |
| aros: the AROS ROM (Workbook) | 2,043,688 | 62,821,792 | 54,296,544 | 0, 1,792 |
| macfs: rom with L:MacFileSystem on CD0, MAC0-MAC3, ICD0 | 2,078,696 | 61,781,096 | 54,833,120 | 0, 0 |

- Both tables: free fast RAM with HWProbe's code added back (284,520 bytes in memory, hunks of out/hwp/HWProbe), so that a changed HWProbe leaves the
  figures as they are. Not added back: HWProbe's 32 KB stack (bench/hwprobe/rt.S STK) and the background shell running S:RamFree.
- Changes contained in the figures of 681fd52:

| Change | Effect on free fast RAM, bytes |
|---|---|
| renderer's tables in exec memory (cart/vecs.c rnd_alloc) | 18,592 taken at resident init |
| MacFileSystem's state per mount entry | not stated |
| MacFileSystem's smaller code | the macfs image: more; figure not stated |
| Hardware Diagnostic and file search in the menu module | none at the desktop |
| boot tables lent to fast RAM | every image but aros: 16,352 more |
| one MacFileSystem process for all mounts | the macfs image: 838,136 more (retaken 2026-12-17) |
| M-bit collector's bitmap in exec memory (vecs.c mb_alloc) | every Kickstart image: 576 less (retaken 2026-12-17); aros: 504 less, within its spread, line kept |
| MacFileSystem's HFS+ and ISO 9660 back ends in load files of their own | the macfs image: 35,480 more (retaken 2026-12-17) |
| the cartridge's idle pages given to fast RAM | every image: 32,768 more, release 86,016 (retaken 2026-12-17) |

The bytes in use at the desktop below hold the renderer's tables. The boot shell's run ("Kickstart, the cartridge and the boot shell") was made before
they moved: that shell holds 18,592 bytes more since.

The Mac's 64 MB in the rom image at 681fd52 (ramfree, Memory section):

| Memory | Range | Remark |
|---|---|---|
| chip RAM | $001000-$1FFFFF | exec's list from $1020 (2,093,024 bytes); below $1000 the CPU's exception vectors and exec's start |
| the 1 MB block | | "The 1 MB block" |
| fast RAM, list 1 | $200020-$2FFFFF | |
| fast RAM, list 2 | $400020-$9FFFFF | |
| fast RAM, list 3 | $1000020-$444AFFF | at its end the 8 cartridge pages idle at that commit and the 3 Kickstart pages |
| fast RAM, list 4 | $C00020-$DBFFFF | exec's $C00000 memory, priority -5 |
| fast RAM, list 5 | $444B020-$444EFFF | the boot tables lent, priority -6; free as a whole at the desktop: 16,352 bytes more free fast RAM in every image but aros, whose ROM does not end in exec's GoAway |

- In use at the desktop: 14,120 bytes of chip RAM and 2,049,440 bytes of fast RAM (rom and bench alike; release 2,047,568), HWProbe's code and stack and
  the renderer's tables, 18,592 bytes (cart/vecs.c rnd_alloc), among them (System.txt as it is).
- The memory in use lies in the first two lists. The top list is free as a whole and is the largest fast block: 54,833,120 bytes; bench 53,784,544,
  where the block lies where qemu loaded it, at $F00000, and the first list runs $200020-$9FFFFF.

### What the renderer and the cartridge took since

Free fast RAM at the desktop below 681fd52, 40.063, by what holds it, in bytes. The sums are the measured differences. Idle page: a whole 4 KB page of
the cartridge's room given to fast RAM.

| Held by | bench | release | Why it stays |
|---|---|---|---|
| idle cartridge pages that code took: 6, RELEASE=1 4 (2 and 17 are left, link map of 2026-12-25) | 24,576 | 16,384 | ReadEClock, the serial link, the virtual sprite, the c2p shortcut and others; a page comes back when cart_room reaches the next multiple of 4,096 |
| the lines kept for CLXDAT (cart/vecs.h SPR_CQ) and their fields in struct rtab | 25,888 | 25,888 | collisions are worked out only when a program reads CLXDAT, not at every line of every frame; such programs run where exec cannot be called, so the memory is taken at the start |
| per-line tables, 312 lines (43,208 against 40,664; 42,256 since 2026-12-26) | 2,544 | 2,544 | the line records' second key and the sprite signatures of the lines |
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
  uses 312. They start with 312 and grow when a beam has more lines (cartridge.md "The beam").
- 65,280: the second kept copper list had a buffer of its own for 10,880 moves. Both share one (cartridge.md "Copper
  list reuse").

### The 1 MB block

The block's parts ("Memory layout"; memmap.h; cart/link.ld), in bytes, development build and RELEASE=1 (nm, 2026-12-29):

| Address | Part | Development | RELEASE=1 |
|---|---|---|---|
| $F00000 | cartridge code and constants (cart_start to ks_data) | 218,776 | 198,180 |
| | the ROM data area (ks_data, filled at image time) | 480 | 480 |
| | data (cart_data to cart_data_end, .cartbss with it) | 452 | 396 |
| | bss (to cart_bss_end) | 32,464 | 32,364 |
| | data copy for ColdReboot (cart_copy) | 452 | 396 |
| | RAM log ring (blog_buf, vecs.h BLOG_SIZE; link.ld BLOG_RING) | 16,384 | none |
| | crash record (crash_buf, crash.c struct crec) | 16,448 | 16,448 |
| | alignment (16-byte steps, then to the page) | 1,264 | 1,592 |
| $F46000 (RELEASE=1 $F3D000) | the page behind $BFF000 (cia_none_page) | 4,096 | 4,096 |
| $F47000 (RELEASE=1 $F3E000) | the CPU's vector table (vbr_tab) | 4,096 | 4,096 |
| $F48000 (RELEASE=1 $F3F000) | pages holding nothing, up to $F4D000: given to fast RAM ("Memory layout") | 20,480 (5 pages) | 57,344 (14 pages) |
| $F4D000 | .hibss (vecs.h HIBSS), of 3,072 | 2,860 | 544 |
| $F4DC00 | the Mac ROM's exception vectors (memmap.h MM_ROMVEC) | 1,024 | 1,024 |
| $F4E000 | custom chip cells, CIA-A cells, CIA-B cells, zero page, scratch page | 20,480 | 20,480 |
| $F53000 | boot tables (MM_BOOT_TAB to MM_FULL_TAB), lent to fast RAM ("Memory layout") | 16,384 | 16,384 |
| $F57000 | full tables, 163,840 reserved; used at 64 MB (the console's "[mmu] full tables" line): rom, macfs 69,632, bench 68,608, aros 69,376 (release: no console) | 163,840 | 163,840 |
| $F7F000 | handoff page | 4,096 | 4,096 |
| $F80000 | Kickstart (12,288 of it, 3 pages, given to fast RAM: "Memory layout") | 524,288 | 524,288 |

The cartridge's room (cart_room, the build's "bytes free" line): 4,608 bytes, RELEASE=1 40,032 on 2026-12-29 with the places and the events of the crash record
(diagnostics.md "Events"), which take 1,152 bytes in a development build; the ring of RELEASE=1 1,024. Before: 21,728 and 58,928 on the same day, from 5,360 and 58,928 before the RAM log ring went from
32 to 16 KB (diagnostics.md "RAM log"); earlier figures, first 34,240 and 88,976 (the
renderer's tables are in exec memory, cart/vecs.c rnd_alloc; the Hardware Diagnostic and the file
search are the menu module's, docs/bootmenu.md; the blitter's fast paths, CN1, about 1.7 KB for copies and 1.1 KB for D-only blits, and the longs with the copies' planner 1.4 KB more; RELEASE=1
links without the RAM log ring; 4,352 and 66,560 with the save states' file slots, CN7, after the load of a picked
ADF file went into the menu module; 4,560 and 66,448 with the save states' load, CN7, which took 224 bytes after Paula's
manual-mode queues, 2,048 bytes, went to the renderer's tables in exec memory: 2,048 bytes less free fast RAM in every
image; 4,256 and 64,576 on 2026-12-24, after memmap.h's mm_build, which vecs.c and chip.c each held, was made one: mm_full;
12,016 and 70,928 from 5,344 and 65,616 on 2026-12-25, after the save states became a module of the boot disk, which takes
7,884 bytes of fast RAM, RELEASE=1 6,004, from WHDLoad's first start on (8,428 and 6,404 since WHDLoad's place is in their key, 9,672 and 7,680
since the clocks go on during their copies and a refused state says why, for 64 bytes of the cartridge, RELEASE=1 48: 13,248 and 66,624):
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
  line does not have are read from the zero page, not from 256 zeros in .hibss (vecs.c c2p_zero);
- 1,024: the sector buffer of scsi_init serves floppy/adffile.c after it (blk), whose other one went into .hibss; the layout record that relayout
  makes at a start lies in the crash record's sector buffers (crash_sec);
- 1,820: scsi.c with its blocks laid out without copies of their ends (Makefile). In HWProbe SPEED (qemu, whose disk takes no time of its own) reads and writes of 64 KB
  are 1.0 and 1.3 % slower, single blocks 0.5 %;
- the rest, development build only: console lines of several texts and numbers go through one call (vecs.c logf_), 60 lines, and the heartbeat's counters through a table. The
  text on the console is the same.

| Later addition | Room taken, development | RELEASE=1 | Room after it | Other memory |
|---|---|---|---|---|
| per-line tables of a program that has the machine (cartridge.md "The beam") | 480 | 480 | | no idle page |
| extended floppy images (floppy.md) | 144 | 208 | 13,664 and 67,024 | 8,632 of the chips' module; an extended image in a drive holds 2.1 MB of fast RAM as WinUAE makes them, an 880 KB one 888 KB as before |

At run time the room is the idle pages': fast RAM until code takes them. Of the block, exec's lists hold the idle cartridge pages, the 3 Kickstart
pages and the 4 pages of the boot tables, and nothing else.

### Kickstart, the cartridge and the boot shell

One run of the rom image whose S:Startup-Sequence holds only `MakeDir S:Probe` and HWProbe SYSTEM and SOFTWARE (no SetPatch, Picasso96, IPrefs or
Workbench; a scratch run of 2026-12-11, not a suite test, made before the renderer's tables, 18,592 bytes, were taken from exec's memory):

| Memory | Free, bytes | In use, bytes |
|---|---|---|
| fast RAM | 63,376,480 | 598,816 |
| chip RAM | 2,041,656 | 51,368 (37,248 more than at the desktop: the boot shell's screen is a native one here) |

Without HWProbe (284,520 bytes of code, 32,768 of stack) about 281,500 bytes of fast RAM remain for exec, the Kickstart modules, the cartridge's
devices, dos.library with its handlers and the boot shell. Of them 32,928 bytes are the tasks' stacks (Tasks section):

| Task | Stack, bytes |
|---|---|
| console.device, input.device | 4,096 each |
| macscsi.device | 8,192 |
| DF0, DF1, DH0 | 2,400 each |
| ramlib | 2,048 |
| CON | 3,200 |
| "Boot log" of cart/bootlog.c, development builds only; ends 10-12 s after the Workbench process exists | 4,096 |

exec keeps no owner per allocation: the rest is not split further.

### Loaded from disk at the desktop

The rom image's desktop held 1,432,032 bytes of fast RAM more than that shell (2,030,848 - 598,816, both before the renderer's tables were taken from
exec's memory, which adds to both).

Code loaded from the test volume, part of that figure (hunks). Files: those named in the Libraries and Tasks sections and not held by the ROM's resident
list in Software.txt. The volume's S:Startup-Sequence runs C:SetPatch, the monitor files of DEVS:Monitors (p96/install.py adds Mac), C:IPrefs and
C:ConClip before LoadWB.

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

- cybergraphics.library 41.4, cgxvideo.library 41.6 and vilintuisup.library 2.9 are in the Libraries list without a file of those names on the volume
  (which file adds them is not determined).
- Process stacks added by the desktop (Tasks section, the size each was given): Picasso96 4,000, ConClip 3,000, IPrefs 3,500, Workbench 6,000 (the
  ROM's workbench.library). The rom image's 13 tasks hold 76,100 bytes of stack in all, HWProbe's 32,768 among them.
- The rest, about 1,071,500 bytes: allocated at run time by these programs, the Startup-Sequence's commands (ENV: and T: in the RAM disk) and the
  Workbench; not split further, as exec keeps no owner per allocation.
- Picasso96 board memory, with Picasso96 Memory Automatic (the default): the video RAM (1,966,080 bytes on qemu's Quadra 800: System.txt "Picasso96",
  Board 0), none of it system RAM. Each "+ n MB" choice puts the video RAM's size plus n MB in system RAM at MM_P96_WIN (p96.md "Picasso96 Memory",
  memmap.h mm_p96_bytes).

Other images against rom, at commit 681fd52:

| Image | Free fast RAM | Causes |
|---|---|---|
| release | 55,120 bytes more | 13 idle cartridge pages more (no RAM log ring linked); 1,872 bytes less in use (2,047,568). Its other block parts differ as shown under "The 1 MB block"; none of them is in exec's lists |
| aros | top fast list ends at $43C7FFF against $444AFFF: 536,576 bytes less | the extension image takes 512 KB of RAM after chip RAM (memmap.h MM_ROMX, MM_ROMX_SIZE; stage 2 copies aros-ext.bin there); no Kickstart pages given to fast RAM (3 pages); the 8 idle cartridge pages are given |

AROS, in use at its Workbook in one run: 915,080 bytes of fast RAM, 49,368 of chip RAM, 18 tasks with 161,796 bytes of stack. Its figures vary (spread
under "Free at the desktop").

### MacFileSystem per mount

One process and one copy of the code serve every mount entry of DosType 0x4D414300 (cd-hfs.md "Filesystem handler", Processes). The first handler
started is the server. Its FileSystem.resource entry gives every later mount its seglist (3.1 source v40_src/workbench/c/mount/mount.c 539-570), so
dos.library loads no further copy (blib.c 894-913). A later mount's process passes its startup packet to the server and ends, its 8,192-byte stack
with it.

| Part | Bytes | Source |
|---|---|---|
| code, data and bss, one hunk (macfs.ld), once | 87,772 | hunks (out/macfs/macfs.elf .text 87,764, release build; cd-hfs.md "Code size") |
| the HFS+ back end, L:MacFileSystem.hfsplus, once while an HFS+ volume is mounted | 30,540 | hunks (out/macfs/hfsplus.elf .text 30,532; cd-hfs.md "Back ends loaded when used") |
| in its place with the extra HFSPlusWrite: the back end that also writes, L:MacFileSystem.hfspluswrite | 76,776, and the nodes of the volume's trees that it holds: those changed, and up to 64 others (16 where they come to more than 256 KB) | hunks (out/macfs/hfspluswrite.elf .text 76,496; macfs/hfspw.c cache_trim) |
| the ISO 9660 back end, L:MacFileSystem.iso, once while an ISO 9660 volume is mounted | 7,464 | hunks (out/macfs/iso.elf .text 7,456, release build of 2026-12-26) |
| the server's own stack, once | 65,536 (AllocVec) | macfs/handler.c handler_entry |
| the server process's stack from its mount entry, once | 8,192 | cdfs/install.py macfs() StackSize |
| the memory pool, once | puddles of 65,536 bytes, taken as malloc needs them (none while no volume is mounted); requests above 16,384 bytes on their own | handler.c handler_main CreatePool, libc.c 20 |
| per mount entry: its struct unit with its message port | 184 (AllocVec of 176 bytes) | macfs/handler.c unit_open |
| per mounted volume of a back end in a load file of its own: the read cache | up to 8 chunks of 32 KB, 262,144 bytes, each taken when first read | macfs.h 137-139 NCHUNK, CH_SIZE; vfs.c 37 |
| per mounted HFS or HFS+ volume, once a drawer with Mac files is listed or an icon opened: what the listing read, while the drawer is locked; the pictures of documents; the volume's programs | in steps of 8 KB, 49,176 for 1,000 files with names of 13 characters; up to 24 pictures of 2,112; 48 for each creator | macfs/icons.c struct seen, NKEPT, struct app; measured with AvailMem, 2026-12-29 |
| the system's drawer icon, once a drawer's icon is needed | the length of its file, 1,906 with the one of a present system | macfs/handler.c drawer_main |
| per mounted HFS volume: libhfs's block cache | 69,776 (one bcache: 128 buckets of 32 bytes, 32 hash slots, 128 blocks of 512 bytes; sizeof with m68k-elf-gcc) | libhfs/libhfs.h 76-90, block.c 49 |

Measured with no medium in any drive (ramfree):

| macfs image | Free fast RAM | Below rom, bytes |
|---|---|---|
| six mounts (CD0, MAC0-MAC3, ICD0) with diskimage.device | 61,748,328 in three runs | 477,824 |
| the same with the HFS+ and ISO 9660 back ends in the handler's code | 61,712,848 | 513,304 |
| the same with a process and a copy of the code per mount | | 1,351,440 |
| before the per-unit state and the smaller code: five mounts, without diskimage/install.py (one scratch run of 2026-12-11, not a suite test) | | 1,146,936 |

- One process: HWProbe SYSTEM lists one process "MacFileSystem" with the 65,536-byte stack.
- Back ends in load files, not loaded with no such volume: 35,480 bytes saved, the core's .text being 35,480 bytes smaller (95,688 to 60,208).
- One process for all mounts: 838,136 bytes saved. Parts: five times the code (93,856 bytes then), the 65,536-byte stack and the 8,192-byte process
  stack (837,920), less the 1,840 bytes the server adds to the code, plus the five processes' own structures.
- Five mounts: 229,387 bytes per mount, of which code and the two stacks made 200,984.
- Sixth mount, at that state: the other 403,952 bytes, taken by the mount with diskimage.device (26,400 bytes of code, hunks of the Aminet archive's
  Devs/diskimage.device), its two unit processes (32,768-byte stacks each) and IDF0 (DosType DOS\0, a 4,096-byte stack), the mount's own copy of the
  handler's code among them.

## Memory Options

List of the installed RAM, from the cartridge's own accounting (cart/vecs.c add_fast_ram, struct mem_info):

- every RAM range the Mac reported (HWINFO[24..40]);
- the totals: chip RAM, fast RAM in use, fast RAM not used under the limit, reserved;
- every part of that RAM by physical address: chip RAM, the block (Extension, MMU Tables, Handoff Block, Kickstart), fast RAM and fast RAM not used, a
  frame buffer in RAM, RAM the MMU does not map.

| Choice | Fast RAM limit (HWINFO[18]) |
|---|---|
| Maximum (size) | all ($FFFFFFFF) |
| Two tiers | the largest power of two not above half, and not above a quarter, of the maximum; each at least 1 MB, equal tiers merged (64 MB of RAM: 16 MB and 8 MB; 20 MB: 4 MB and 2 MB) |
| Custom | the Custom Size slider: 512 KB steps below 4 MB, 1 MB steps above, the maximum as its last step |
| Chip Only | 0 |

Saved limit (settings block): 0 (all), 1 (8 MB), 2 (Chip Only) or any other limit in bytes.

exec's $C00000 memory:

- The limit counts it first. exec does not size it (cart/vecs.c patch_extmem): the call of sizeExtMem becomes `lea` of its end, the layout's or the limit
  in whole 256 KB blocks, and with Chip Only "none".
- AROS ROM: its test of $C00000 (arch/m68k-amiga/boot/rom_init.S) ends at the same address, by its bound. Without RAM there (8 MB) nothing is tested: the
  boot tables have the zero page at $C00000, writable, and the test took it for 256 KB of memory.
- Reason: sizeExtMem looks for a mirror of the custom chips with INTENA writes at $F09A in each block, also at every ColdReboot. It left $7FFF at $DBF09A
  inside the ROM update modules of OS 3.9 that SetPatch had put on KickMemPtr, and SetPatch 44.38, which sums them, raised Alert $01000003.

Chip RAM (cycle gadget below the list; HWINFO[17] bits 29-31, settings block [14] bits 13-15):

| Subject | Data |
|---|---|
| Values | Automatic (2 MB), 512 KB, 1 MB, 2 MB, 4 MB, 8 MB |
| Ghosted | sizes that leave less than the 1 MB block and 1 MB of fast RAM |
| Next ColdReboot | the memory is laid out again around the block where it is (cart/vecs.c relayout); floppy images kept across that ColdReboot come back from their SCSI disks |
| Next Mac startup | a saved size places the block above it |
| Below 2 MB | chip RAM mirrored up to 2 MB, as Agnus wraps chip addresses; exec's sizing stops at the mirror |
| Above 2 MB | exec's sizing bound raised by the cartridge (coldstart.asm LOC_MEM_UPPER); the custom chips' DMA pointers address the whole chip RAM (vecs.h chip_mask) |
| AROS ROM | tests chip RAM up to 2 MB as well (arch/m68k-amiga/boot/rom_init.S, after its call of the cartridge at $F00000); that bound is raised too (cart/vecs.c patch_locmem) |
| Test build | `make S2FLAGS=-DMMCHIP=<bytes>`; on the -kernel bench `-append chipram=<MB>` |

Picasso96 Memory (cycle gadget on the same page): p96.md "Picasso96 Memory".

Disk Cache (cycle gadget on the same page; On, Off): devices.md "Disk cache". HWX[7] bit 9, settings block [53] bit 9, 1 off; 0 in blocks written before
the setting. No Automatic. In effect from the next ColdReboot on.

### Chip RAM above 2 MB: results

Runs of the removed suite (bench.md, opening) in qemu, 64 MB of RAM; bytes:

| Subject | 4 MB (tests/run.py --chip 4, 2026-12-17) | 8 MB (tests/run.py --chip 8, 2026-12-19) |
|---|---|---|
| Result | 52 of 52: 50 in the whole run, auto and ramfree after the two test repairs below; default size 52 of 52 | all but ramfree |
| Layout line of every boot (cart/vecs.c add_fast_ram; run.py chip_seen) | "chip RAM 4096 KB (exec: 4096 KB)"; exec's MaxLocMem $00400000 | "chip RAM 8192 KB (exec: 8192 KB)" |
| Free chip RAM at the Workbench (HWProbe SYSTEM and SOFTWARE, ramfree) | 4,176,056: 4 MB minus the 18,248 the system holds there, as with 2 MB (2,078,904) | 8,370,360: 8 MB minus the same 18,248 |
| Free fast RAM against the default size | 2,097,152 + 544 less | 6 MB + 1,632 less |
| M-bit collector's part of it (cart/vecs.c mb_alloc: a byte per 4 KB page and a pointer per 256 KB of chip RAM) | 544: 1,120 against 576 | 1,632: 2,208 against 576 |
| Largest fast block | unchanged (all five images) | smaller: rom and release 1,295,696, macfs 1,592,008, bench 312,648, aros 32,840 |

8 MB:

- Fit: 8 MB of chip RAM and the 2 MB beside it fit in 64 MB (mm_chip_fits); no test needed 128 MB.
- ramfree falls short of its reference, the figures of 681fd52, by the same bytes as at the default size: rom free fast 99,992 bytes short at 8 MB,
  100,024 at the default size, the other images alike within 32. That memory: what the renderer takes at every start, cartridge pages no longer idle, and
  Mac.card's code. Against the same build's figures at the default size free fast is 0 to 32 bytes above what the sizes give.
- Largest fast block: the fast RAM below $A00000 is then $800000-$8FFFFF beside the block's view at $900000 (memmap.h, low placement; 7 MB with 2 MB of
  chip RAM). The desktop's fast allocations that no longer fit there come out of the largest block. ramfree compares it with its reference less at most
  the chip RAM added.

The renderer's lines past 311 (a programmed beam, an interlaced picture's second field; cartridge.md "The beam", "Interlace") take RAM only once a picture has them: 2,632
bytes and 127 a line, 42,256 for the 312 lines of the start, 69,436 for 526 lines, 81,880 for an interlaced picture of 312 a field, 132,680 for 1,024 (cart/vecs.c ln_set, ln_fit).
Nothing is set aside for a program that has the machine for itself: its larger tables come from exec's lists when its beam
has the lines, beside the start's 42,256 bytes, and go back when it ends. Set aside at every start they would be 27,180 bytes for 526 lines, 90,424 for 1,024.
The lines kept for CLXDAT (cartridge.md "Collisions on demand") take 24,576 bytes behind the copper's moves and 288 in struct rtab. The
chips' module has 2,048 bytes for the collisions of each line (chips/chips.c cx_hit).

DMA above 4 MB (test dmahigh, every run of the suite: -append chipram=8 on the -kernel bench). bench/dmahigh takes 64 KB chip blocks until one starts
at $400000 or above ($402608, after 64 blocks).

| Part | Check | Result |
|---|---|---|
| blitter | a plain copy, a D-only fill and an A-shifted A-B-C blit in that block | every D word reads back as its model; pointer cells at their end addresses ($406DD8, $407F68, $408EA0) |
| Paula channel 0 | a sine played from the block by DMA | 1000 Hz (998.6) in every 20 ms window of the tone in qemu's WAV output (49 windows, 999 cycles at a low load) |
| counter-check | a build with the pointers cut to 22 bits | fails: every D word still $DEAD, the WAV silent |

A Paula buffer shorter than the 30 ms that the channel renders at once shared its end interrupt with the next (cart/paula.c wrap): 1001 interrupts of
32-sample buffers took 2.5 s, so dmahigh plays 111 ms buffers. Since 2026-12-25 each buffer has its own interrupt (cartridge.md).

Faults found in these runs, repaired:

| Run | Fault | Repair |
|---|---|---|
| 4 MB | AROS saw 2048 KB of a 4096 KB layout | the AROS ROM's bound raised (above) |
| 4 MB | ramfree's --chip reference without the M-bit collector's growth | reference corrected |
| 4 MB | auto pressed the mouse button only after stage 2's automatic-mask line, which follows the countdown; in both runs the menu stub (bm_stub.c) looked at the button before it arrived (no "[bootmenu] menu module" line) | button pressed during the countdown, as in the other menu tests |
| 8 MB | the 68000 compatibility's rewrite of a hand-built 68000 interrupt frame (cart/m68k.c m68k_patch_handler) took chip RAM programs below 2 MB only | bound: the end of chip RAM (dmahigh's handler at $40C608 rewritten; with the 2 MB bound its RTE ended in an access fault) |
| 8 MB | ramfree's --chip reference for the largest fast block | reference corrected: less at most the chip RAM added (above) |
| 8 MB | log waits whose pattern ended open ("[^\n]*") matched a line half written (blitcheck read "[vecs] boot settings (saved on" at a load of 55) | waits for the line's end |
| both sizes, 2026-12-19 | vram512: its automatic masks without Agnus, which a block before version 9 gets | test corrected |
| both sizes, 2026-12-19 | pdmafault: the Mac ROM ran into a pseudo-DMA stall in its own reads of the CD-ROM | the disc goes in once stage 2 runs |
| both sizes, 2026-12-19 | seriallink started from a shell's background job, where SIGINT is ignored | serlink_bridge.py ended with SIGTERM |

Failures under host load that passed when run again at a lower one:

| Test | Failure |
|---|---|
| hwtest | VIA2 timer 1 one-shot at a load of 55; the restart after a key missed twice at 112 |
| traps | CIA-B TOD on VBR 0 at IPL 7: 0 carries, load 32 |
| sound | 933.7 and 976.1 Hz |
| joystick, menu | a key or button missed |
| speed | SCSI read 512 bytes 15-30 % slow, load 32 |
| dmahigh | 819.9 Hz over the whole span: the 1000 Hz tone with parts missing; at a load of 89 twice, 689.2 and 580.8 Hz. The pitch is measured per 20 ms window since |
| whdload | Turrican 3 back on the Workbench right after the takeover, no exception logged |
| sprites | phase 3 not reached in time |
| seriallink | the DaynaPORT not found in time |

### 24-bit addressing

| Subject | Data |
|---|---|
| Setting | HWX[7] bit 8, settings block [53] bit 8; set by the CPU Options page with a 68000, 68010 or 68EC020 choice |
| User mode | every 16 MB of the address space mapped onto the low 16 MB (cart/chip.c mmu_user_tables): programs that keep flags in the top byte of addresses run as on those CPUs |
| Supervisor mode | the full tables; the TT registers become supervisor only |
| Own addresses kept in user mode | the Mac I/O and video pages the task-level drivers use: $50F00000-$50F3FFFF, $F9000000-$F91FFFFF, $F9800000-$F983FFFF |
| Not used | fast RAM above 16 MB |
| Test build | `make S2FLAGS=-DMMA24` |
