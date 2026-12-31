# Cartridge: parts, vector table, WHDLoad, 68000 compatibility

The parts of the cartridge at $F00000, the vector table and interrupts of programs, WHDLoad,
the 68000 rules and CPU Options. Index: ../README.md.

## Principles

- A 68k Mac has no OCS, ECS or AGA chip set. The chips are emulated in software, and the display comes from the Mac's own video hardware, by two paths: native Amiga
  screens, converted from the bitplanes in chip RAM to the frame buffer by the renderer, and RTG screens, drawn by Picasso96 with Mac.card (p96.md).
  graphics.library is not patched to draw into the frame buffer.
- The registers exist at their Amiga addresses, so that code written for them runs as it is. Reason: exec's interrupt model is Paula's INTENA and INTREQ (exec/interrupts.asm). DISABLE and ENABLE
  write $DFF09A directly (exec/ables.i 33-61) and are compiled into ROM modules and applications; Cause() works through an INTREQ bit (tasks.asm 822); interrupt
  servers expect A0 = $DFF000 (interrupts.asm 1115). tools/hwscan.py and tools/hwscan2.py list where the Kickstart 3.1 source touches the chips, per module.
- The custom page $DFF000 and the CIA pages $BFE000 and $BFD000 are RAM cells, mapped invalid. A read raises an access fault that brings VPOSR and VHPOSR to the beam's
  position, or the CIAs' timers and TODs to their counts, and lets the instruction read the cells once. A write raises an access fault (format $7 frame); the handler completes
  the pending write-backs through custom_write() and cia_write(), which give the registers their hardware meaning (cart/chip.c, cart/vecs.c). A MOVEM to a page runs once with
  the page writable under trace, and the changed cells are replayed.
- Interrupts of the Mac (VIA1 tick, SCC, sound chip) arrive on the cartridge's own vector table (cart/vbr.c) and set bits of a software INTREQ; enabled bits are delivered
  through exec's IntVects as Amiga interrupt levels. exec is the stock one.
- The Mac layer is a cartridge because exec provides for one: it scans $F00000-$F7FFFF for RomTags (romconstants.i CART_LOWER and CART_UPPER, coldstart.asm 1043-1059) and, when the
  word at $F00000 is $1111, jumps to $F00002 early in its cold start (coldstart.asm 428-441). The cartridge is $1111, a JMP to the early hook, and residents with RomTags
  (cart/cart.S); one that replaces a Kickstart module has that module's name.
- The Kickstart is an unchanged ROM image, copied to RAM at $F80000: the one built into the disk image, or a file of Devs/Kickstarts (bootmenu.md "Kickstart files"), accepted or refused
  by its contents. Changes are made to the RAM copy only, at load time ("Cartridge" below); exec's MOVECs to the TT registers become NOPs.
- Chip RAM is ordinary Mac RAM, and video RAM holds only the converted frame, so the size of the video RAM does not limit the Amiga modes. The limits are the processor's time
  for each converted pixel and the write speed of the video RAM.
- The OS offers AGA screen modes only after SetPatch has called SetChipRev (graphics/c/great.c); a program that drives the AGA registers itself needs no SetPatch.

## Cartridge

| Part | What runs | Source |
|---|---|---|
| trackdisk.device | Floppy drives DF0:-DF3: on ADF images in RAM, the drive lines and Paula's disk DMA for trackloaders (floppy.md "Floppy drives") | cart/floppy/ |
| macscsi.device | Second RomTag in the cartridge: 53C96 driver (block data by blind transfer, the rest polled), device task, mounts "DOS" disks as DHn for booting; CD-ROM units (unit 7 = first CD-ROM drive) for a CD filesystem | cart/scsi.c |
| cartridge | $F00000: virtual ECS/CIA (VIA1 T1 tick, T2 real-time clock), 040 MMU tables of the memory layout (memmap.h), all fast RAM of the layout on exec's list, custom-page write trap through the 040 MMU, blitter, copper interpreter and renderer, diagnostics (exceptions, Alert(), Mac interrupts, 5 s heartbeat) | cart/ (vecs.c, chip.c, cart.S) |

Kickstart modules switched off (cart/kshidden.h, for cart/devices/romdev.c and kickfile/kssites.h; RT_MATCHWORD cleared at the first start, before
exec scans for RomTags): battclock.resource, audio.device, bootmenu and trackdisk.device, which the cartridge
replaces under the same name, and scsi.device (the A600/A1200/A4000 IDE driver; disks: macscsi.device),
card.resource and carddisk.device (PCMCIA), for hardware a Mac does not have: opening one of these three fails
as it does on an Amiga without that hardware (nothing of the port opens them; the self test build,
DEVFLAGS=-DDEV_SELFTEST, reports card.resource and carddisk.device as not found). Their whole pages become fast
RAM (memory.md "Kickstart pages given to fast RAM"). The same step gives the requesters of Intuition 39 and 40 a stack of 3072 bytes for 2400
(p96.md "Stack").

A request that a program sends again while it waits in a device of the cartridge keeps its one place and is answered once (cart/devices/romdev.c
dev_waits): audio.device ADCMD_ALLOCATE, CMD_WRITE and ADCMD_WAITCYCLE, serial.device's reads, writes and breaks, TD_ADDCHANGEINT of trackdisk.device
and macscsi.device.

Kickstart's register writes rewritten at load time (cart/vecs.c vecs_early, before exec goes on; found again
rewritten at a ColdReboot, the checksum refitted): its CIA reads to read-clear stubs (ICR) and the cells' alias pages ("The CIAs'
registers" below), DISABLE and ENABLE to the stubs
intena_off and intena_on (cart.S), and its writes to plain custom registers, whose cell is the whole write
(cart/chip.c cus_plain), to the cells' writable alias $DFE000, where they need no trap: 191 sites, all of graphics.library (blitter,
line drawing, the vertical blank server; 16 more, to display registers, stay on the trap: "CPU writes at their line" below;
POTGO, BEAMCON0 and VPOSW have side effects, their sites in potgo.resource, syscheck and graphics are Line-A sites), none in a module switched off (above), one word each (the address $00DFFxxx becomes $00DFExxx, or the displacement from $DFF000 in an address register
becomes the displacement - $1000). The sites are found by kssites.py at image time, by rules, in the ROM the image is made
with ("ROM data" below; the counts here are those of three ROMs of version 40, another has its own); the hook
rewrites them at the first start of a Mac boot, only in the image whose checksum longword ($FFFFE8) they were found
with, and keeps a site whose register is not plain. The serial line "plain-register writes to the alias" gives the
sites rewritten (00 at a ColdReboot, -- for another image).

An interrupt pending and enabled at an ENABLE is taken at once, as on an Amiga, where the CPU takes it after the
INTENA write: intena_on's A-line word (cart.S intena_al) enters aline_hook, which dispatches it when its level is above
the caller's IPL (cart/vecs.c vecs_enable), as it does after an INTENA write with SET at a Line-A site. Left to the next
VIA1 tick, a caller that sits in Disable() most of the time (ReadEClock called back to back) was found disabled by
nearly every tick, and timer.device's E-clock went back (tests.md eclock). A program's own write of INTENA or INTREQ with SET, which
traps or is a Line-A site, does the same one instruction later (cart/chip.c irq_new, cart/vecs.c vecs_enable; cart.S trap_irq, aline_hook):
the chips' request reaches the CPU only after the write is over. WinUAE 6.1.0 (custom.cpp doint_delay_intena) has the IPL lines change half a
colour clock after it, and a 68000 needs one clock more; a 68040 takes a request held for two clocks (M68040 UM 7.5) and goes on with the
next instructions before a write is over (UM 7.7). So the instruction behind the write is let through with trace on at IPL 7, as one of a trap
is (chip.c trace_one), and the interrupt comes at its end, also when that instruction took the bit out of INTENA or INTREQ again; a
Line-A site there looks itself. Before an instruction with SR or CCR, TRAP, STOP, RTE, CHK, a division, one of the FPU, one at the start of
a page, in the ROM, and in a program that traces, the interrupt comes at once. Agony enables VERTB, one pending, and writes DMACON
in the next instruction; its handler, with fire held, puts another address into its frame and never goes back there. With the interrupt
between the two the blitter's DMA stayed off, and since a blit without DMA waits ("The end of a blit" below) the program's wait for BBUSY had no end:
fire held for some seconds while the title loads stopped the game. Bench traptest counts both ways of asking. trap_irq makes the level's format 0 frame of the end of the trap's own (format 7, or format 2 after a
traced instruction, or the one that enters a program's trace handler), so a handler finds the stack an Amiga gives it; an access fault frame whose SSW has CP, CU, CT or
CM set stays, and the tick dispatches. Alien Breed II asks for its COPER handler by INTREQ and turns COPER off in INTENA two
instructions on; with the tick alone the handler, which copies the drawn map into both display buffers by blits,
mostly never ran, and a level began with garbage in half the map (test traps, soft_ints).

Kickstart's writes to the custom page that this leaves on the trap become Line-A sites (below;
cart/vecs.c ks_aline): 118 MOVE.W/MOVE.L of the forms the handler takes (a source register, an immediate or
d16(As); the destination $00DFFxxx or d16(An)), 70 with an absolute address to a register with side effects (INTREQ,
INTENA other than DISABLE and ENABLE, DMACON, BLTSIZE, BLTSIZH, ADKCON, SERDAT, SERPER, DSKLEN, DIWSTRT, DIWSTOP, COLOR00; exec's
interrupt server dispatch "move.w $E(a1),$DFF09C" among them) and 48 through an address register: the registers with
side effects in the regions above, and every custom register where the address register is loaded from a structure
or kept from a call that can leave it unset (graphics.library's display and sprite setup, a blitter loop), as the trap's
site log (cart/chip.c trap_note) found them writing the custom page. Found by kssites.py with the alias sites (ROM data ks_al). They
are made at every start in vecs_init, once the handler, its slot $28 on VBR 0 and the trap are in place (until then
exec runs on its own Line-A handler), and the A-line words a start before left are put back in the early hook first;
both only in the image whose original words hash to the table's value, the checksum longword following each change.
The serial lines "Line-A words put back" (the early hook: 00 at the first start, the sites at a ColdReboot) and
"Kickstart writes made Line-A sites" give the counts. They have no entry in the site set: an A-line word in the
Kickstart image is taken as one of them (Kickstart holds no A-line instruction of its own), so the set stays for
programs. Not taken: CLR to a register with side effects, a source "(An)" (graphics.library's "move.l (a5),$40(a4)").

ROM data: cart.bin holds nothing of a ROM, so it is the same whatever ROM it is built with. What
the cartridge takes from the ROM, the two site tables above and where topaz 8 lies for the status overlay
(diagnostics.md "Status overlay"), is made by mkimage.py at image time from the ROM the image is made with
(rom_data: kssites.py tables, fontgen.py location) and written into the payload's
copy of the cartridge, in its ROM data area (cart/link.ld ks_data, 480 bytes, zeros in cart.bin; the cartridge's
header names its start and end at $F00012, cart.S ks_data_slot). Stage 2 copies it into the block with the cartridge;
cart/vecs.c reads it as struct ks_data. The -kernel bench (out/vecs.elf), which has no payload, links in the same
bytes (mkimage.py --romdata, cart/link_kernel.ld). The 53 Kickstarts measured take 473 of the
480 bytes at most; sites that do not fit stay on the trap. The AROS ROM has 118 alias sites and 52 Line-A sites.
HWProbe SPEED on a Kickstart 39.106 (211 and 111 sites), without and with them, two runs each in qemu 11.1.2 (-icount), 2026-12-24: trapped
writes per second with the Workbench idle 262 and 0, during a window drag about 7,100 and 36; a drag step 13.0-17.8 and 8.7-12.4 ms; the AROS ROM, idle: 125 and 0.

Blitter: a blit's data are moved inside the trapped BLTSIZE or BLTSIZH write (cart/chip.c blit_start), every blitted word CPU
time; that it is over is told when the chip would be through ("The end of a blit" below). A long one lets
interrupts in between its rows ("The rows of a long blit" below).
The general loop (blit_gen) works a blit word by word, the minterm worked out per word. fast_plan takes a blit off it
when the result stays the general loop's, which writes D one word late: memory, the pointer cells, BZERO, the dirty
range and the gaps between rows (blit_gap: every 32 rows at least, where the serial FIFOs are drained). Its conditions: even pointers (bit 0 of the modulos is dropped at the blit's
start, as the registers have none: Minimig agnus_blitter_adrgen.v bltmod [15:1], WinUAE custom.cpp 3860-3891; Turrican II
blits with BLTDMOD $0021), every range in chip RAM with a
word to spare, and each channel read apart from D, or with D's modulo (not below 0) and D behind it or the same in the
blit's direction. Plain copies (D = A: minterm $F0, no A shift, both A masks $FFFF; D = B: $CC, no B shift; no fill) go
by MOVE16 lines (move16.h) or longs (fast_run). The others of 12 words or more go through the blitter's own stages on
32 bits (long_run; the stages read from Minimig-AGA_MiSTer 375e344, rtl/agnus_blitter*.v): the shift as a rotate joined
with the long before, the minterm as the sum modulo 2 of its products, the area fill (descending) as a carry chain;
the cookie cut $CA from A, B and C has its own loop. Instructions a word (bench shapes on an emulated 68040,
tests/blitref): a 3 x 16 word bob with a shift 144 -> 43, 5 x 32 133 -> 28, 32 x 16 122 -> 17, a shifted scroll 104 ->
32, an area fill 127 -> 43. Lines (blit_line): 101 -> 67 a pixel; with one dot a line (BLTCON1 bit 1) nothing is
written for the line's other pixels, and both fill bits at once fill exclusively, as Minimig and WinUAE have it
(blitter.cpp 1144-1146, 1232). A line's first pixel goes to BLTDPT, the others where BLTCPT is ([HRM] hard_6 has both hold the
word of the first pixel), and BZERO tells whether a line wrote any bit, as for an area: some 1.4 instructions a pixel more. HWProbe SPEED "Blitter cookie-cut, A, B and C to D": 3830 -> 506 ns
per word (qemu -icount).
D-only blits (A, B and C off: clears and fills) take a
second fast path (fill_plan, fill_run): no line or fill mode, a D modulo not below 0, D in chip RAM as above; every D
word is then one of five values worked out once (BLTADAT with the first and last word's masks and the A shift, B and
C held): a row's first word (another in the blit's first row), its second, its last, and the run between, which goes
by MOVE16 lines (move16.h m16_fill) or longs, 32 rows a call at most. HWProbe SPEED "Blitter fill, D only": 3110 -> 58 ns
per word (qemu -icount). The Workbench's start already takes it (test blitcheck: 32 or more such blits before
blitpat starts). The cross-check build (make BLITCHECK=1
O=out/blitcheck) runs every blit a fast path takes through the general loop as well, on a copy of D, and logs a
difference ("[blitcheck] mismatch"); test blitcheck boots it through bench/blitpat (26 copy shapes, 13 D-only ones,
18 for the longs and 3 with odd modulos against a model of the general loop) and the native-screen benches. tests/blitref compares the compiled
blitter with Minimig's in simulation on random blits and lines.

## Vector table and interrupts of programs

The CPU runs on the cartridge's own vector table (VBR = vbr_tab, cart/vbr.c); programs see "the Amiga
table", at address 0 as on a 68000.

- Slots of the cartridge: access fault (2) and trace (9) for the custom-chip and CIA write trap, Line-A (10)
  for the Line-A sites (below), the error vectors 3-8, 10 (an A-line word that is no site), 11, 14 and 24 (an
  exception is reported on the console while the Amiga table still holds exec's handler for it, then goes on to
  the Amiga table's handler), and the Mac interrupt
  levels: 4 (SCC: serial.device's receive interrupt), 5 (sound chip), 6 (VIA1 tick) and, on the real
  Mac, 1-3. Every other slot jumps to the same
  slot of the Amiga table, with the exception frame unchanged.
- An instruction that the CPU restarts after a fault on the custom page writes the cells itself, traced, and its writes are
  then replayed through cart.S cpu_write: for a MOVEM the whole page where the SSW has CM (a 68040), the cells
  of its registers on qemu, which sets no CM (cart/chip.c movem_range; Xenon 2 loads COLOR00-15 with one MOVEM.L: test traps).
- A program that traces itself (T1; a loader that decodes itself in its trace handler) gets its own trace of every instruction, trapped or
  not, in order, as the CPU gives it: "The execution of a traced instruction is not complete until trace exception processing is
  complete" (M68040 UM 8.2.6). The cartridge's trace keeps the program's T1 and T0 beside its IPL (trace_one: T0 off meanwhile, both set
  is undefined), and at its end the program's vector 9 is entered with the trace's frame (format 2) at the program's IPL,
  supervisor, no trace (cart/chip.c trace_give: a second frame on it, left by RTE). The same after a write that a Line-A site
  carried out, whose frame becomes one of format 2, and after an instruction that exc_report carried out (MOVEC, MOVE from SR).
  With T0 alone the instructions that change the flow are traced (JSR, BSR, returns, MOVE to SR, CAS, MOVES). An interrupt that the write
  let through comes behind the trace, before the first instruction of the trace handler. A blit by a traced instruction moves its rows at
  once. Cost: a trace of a program's own with a handler of 12 instructions 5 us in qemu's speed set-up (2.6 before, entered at IPL 7); a trapped write without T1 is no slower, a
  Line-A site takes one instruction more (3,096 to 3,130 ns).
- An instruction let through and traced can end in another exception: an A-line, F-line or illegal word fetched from the custom page (a
  program gone astray), DIVU or DIVS by 0 and CHK with the operand on a trapped page, an access fault on a page that is not the
  cartridge's. The trace ends there (cart/chip.c trace_off, called by exc_report and by acc_fault_c for a fault that goes on to the old
  vector): the page is closed again, the frame gets the program's own SR. Without it the page stayed readable, the frame held T1 and IPL 7,
  and a wait for the beam in the handler had no end (WHDLoad's at IPL 7, before its message). A 68040 takes the trace behind the forced exception (M68040 UM
  8.2.6), before the handler's first instruction; trace_c leaves it to exc_hook then. qemu gives none: that path has not run. Cost (HWProbe SPEED, qemu,
  32 ns an instruction, one run each): a read of VHPOSR 11.39 -> 11.50 us, an A-line exception with RTE 6.91 -> 6.98 us, the tick 26.07 us as before.
- While a restarted instruction writes the vector table itself, the CPU's VBR points to a copy of it (chip.c vbr_cpu): the
  instruction may write slot 9, and its trace has to come to the cartridge.
- The access fault slot's contract (cart/chip.c acc_fault_c): what it does not take
  goes on to the Amiga table's handler, and so does a fault that comes back 16 times in a row with the same PC,
  address and SSW while the instruction it restarted is still traced (the instruction never completes; a fault
  repeated 256 times with no trace pending has that instruction traced once to tell a loop from a hang); such a
  fault is in the crash report with a "Fault loop" line (diag.h D_FAULT_LOOPS counts them). Every invalid
  descriptor of the tables (the custom and CIA pages, empty table entries) carries the physical address
  $7FFFF000, which nothing maps (memmap.h MM_NEVER: MC68040 erratum 12).
- A descriptor that the trap paths change (the custom, CIA, page-0 and vector-table pages) is flushed from the ATCs
  by its own page, PFLUSH (An) once with DFC 1 (user entries) and once with DFC 5 (supervisor entries; M68000 PRM
  6-35), the interrupted code's DFC put back; a descriptor rewritten with its old value is not flushed (cart/chip.c
  atc_flush, pte_put). PFLUSHA stays with 24-bit user tables (every page below 16 MB has a
  user alias), for a page with nothing behind it (its descriptor may be in the page table all empty spans share),
  for more than 8 RTG pages at once (rtg_shadow), and while bit 0 of the diagnostic cell "flush all" (diag.h
  D_FLUSH_ALL) is set: HWProbe SPEED sets it to measure both ways in one start. With 24-bit user tables
  mmu_enable sets bit 1 of that cell.
- Modified pages, one owner for the M bits (cart/chip.c mb_take): the 68040 sets M
  in a page descriptor at the first write through the page, and a user that cleared M itself took it from every
  other user of the page. Each user (vecs.h MBU_*: the renderer, the diagnostic table's collector, rtg_shadow, the
  copper list reuse, the idle frames' sprite pages, the save states; ids 6-7 free) has a bitmap over the collector's regions, kept as a byte per page with a bit per user, in exec memory
  (vecs.c mb_alloc at resident init, MEMF_PUBLIC; "[vecs] M-bit collector: <n> bytes" on the console): chip RAM
  with its mirrors below 2 MB (512 bytes at 2 MB of chip RAM, 2048 at 8 MB) and the Picasso96 board memory in
  system RAM (a byte per 4 KB), with a pointer per 256 KB of chip RAM to its page table, taken once (mb_tables).
  mb_take(id, lo, hi, bm) reads the descriptors of [lo, hi) in an asm walk (10 instructions a page not written): an
  M that is set is cleared (BCLR), the page flushed (more than 8 at once: PFLUSHA), so that the next write sets M
  again, and the page's byte set for every other user; else the page counts as written when id's own bit was set
  (cleared by BCLR). Pages outside the regions, or without that memory: M alone, as before. chip_mod_pages(lo, hi, bm) is
  mb_take for the diagnostic table's user: bench/traptest and HWProbe SPEED reach it there (D_FN_MOD_PAGES) and
  take no page from the renderer or rtg_shadow.
- When a frame is drawn (cart/vecs.c render_ok, the VIA1 tick): once a frame, or with frames left out (Display Updates;
  Automatic by the render time: docs/bootmenu.md "Display Updates Automatic"), at a tick that
  interrupted code below Amiga level 3 with VERTB taken (after graphics' VBlank server: laced views), and only once
  the program the vertical blank woke has changed its copper list: the CPU waits in STOP (exec's idle loop; the word
  before the stacked PC is $4E72) or as many lines have gone by since VERTB was taken as the last frame's display
  starts below the top (on an Amiga the copper reads the plane pointers there); a frame whose wait passed undrawn
  (code at level 3 or above to its end) lets the next one draw without it. The first tick behind a level 3 handler leaves
  the picture to the next tick (l3_seen): drawn right behind the handler's RTE, a picture that lasts into the next blank lets two handlers
  follow each other, and a program that waits for its count of blanks to equal 1 misses it. Agony, on the way to its title: 5 of 180 passes stood, 0 of 270 since. The renderer reads the copper list when
  it draws: drawn at the first tick after VERTB it caught graphics' ScrollVPort writing the plane pointer moves one
  by one ($F86162-$F86208 in 40.063, $F868DA-$F86980 in 40.068 A1200, $FA5E32-$FA5ED8 in A4000) and showed some planes moved and the others not, a frame whose lines no scroll
  reuse could match, and the frame after it again; which frames that hit depended on the memory layout (HWProbe
  SPEED's hires HAM8 scrolling frame 31085-35429 or 93817-97023 us at 56-128 MB). Since, 31007-31092 us at
  56-128 MB, and every render of a line scroll is reused in every mode (a record of each render's reuse decision).
- A program that waits for a line of the beam (VPOSR, VHPOSR) below level 3 (cart/vecs.c beam_see, beam_lag; rnd_go, RND_PART). Renders, ticks, fillings of
  the sound chip and the blits of a handler, which the CPU does here, stop the program for up to several frames. The position it reads stops with it:

  | Subject | Rule |
  |---|---|
  | position read | the beam less the time the program stood still since it began to poll |
  | catching up | each round of the loop (a read at the PC of the one before or above it) finds the beam at least a line further, so no line is left out; a frame behind, it goes on at the same line of the next one |
  | end of the poll | half a millisecond of the program's own time and four ticks below level 3 without a read: the beam as it is |
  | render over such a program, or one that polls INTREQR | in parts of 24 lines (1.5 ms); the next one when the program has caught up, after 40 lines at most; none in a frame's last 48 lines, where a program writes what is for the next frame |
  | code at level 3 or above; a program's own beam (VARBEAMEN) | the beam as it is |

  Lines are read late by a part of a render, not left out. Frames of CIA-A's TOD for 200 waits (qemu, -icount shift=5, 640 x 480 in 8 bits, each frame drawn whole):

  | Wait | hires, 4 planes, before | now | hires HAM8, before | now |
  |---|---|---|---|---|
  | line $90, no interrupts | 453 | 200 | 1,371 | 200 |
  | line $90, VERTB served | 642 | 200 | 781 | 201 |
  | a line change followed by line 0 | 719 | 200 | 1,552 | 200 |
  | V8 set, then clear | 417 | 200 | 691 | 201 |
  | VERTB in INTREQR | 298 | 200 | 1,299 | 200 |
  | line 290 | 550 | 200 | 701 | 201 |
  | lines 128-143, three blits of 100 lines in every second VERTB handler (100 waits) | 201 | 100 | 395 | 100 |

  Line $90 is read 5 to 24 lines late on the average and 43 at most, line 290 one line at most. With word-long loops on four channels (started from the
  Mac ROM) 200 waits for line 240 take 201 frames, 315 before; of 60,000 lines read one after the other none is left out.
  A read of VHPOSR takes 14.7 us in qemu, 12.0 before (HWProbe SPEED).
- LOF in VPOSR goes over with the line: at line 0 also before the tick has ended the frame, and for a program behind the beam at its own line 0 (cart/vecs.c
  LOF_OTHER). Before, 137 of 331 frames of an interlaced picture began with the last one's LOF for a program that read VPOSR in a loop.
- The beam (cart/vecs.c beam_set; HRM Appendix C "New BEAMCON0 Register", "Multi-Sync and Bi-Sync Monitors"): PAL,
  313 lines of 227 colour clocks (a long field: VPOSR LOF set, below), 50.135 VIA clocks a line (49.92 Hz), unless an ECS
  or AGA Agnus is presented and BEAMCON0 says otherwise. BEAMCON0 takes effect when written (custom_write); its PAL
  bit clear gives NTSC's 263 lines (262 in a short field of an interlaced frame); VARBEAMEN gives HTOTAL + 1 colour
  clocks a line and VTOTAL + 1 lines a field (up to 2048), one more in a long interlaced field, re-read at each frame's start (graphics' vertical
  blank server writes VTOTAL every frame); a colour clock is 1/3,546,895 s, a line kept in VIA clocks x 65536, a frame at least 1/300 s. The modes of the
  Mac display's own monitor driver scale that unit (below). An NTSC Agnus
  (bootmenu.md "NTSC chip set") has the NTSC colour clock (14342/65536 VIA clocks), BEAMCON0 $0000 at reset and, on OCS,
  the fixed NTSC beam: 263 lines of 227.5 colour clocks on average (59.83 Hz). The beam
  sets VPOSR (V8-V10) and VHPOSR, the VERTB rate, the copper's lines (it runs over the whole frame, WAITs past lines
  255 and 511 keep the high bits) and CIA-B TOD (one count a line). A custom-page read that finds the beam in the next
  frame before the tick has ended this one finishes the frame's copper moves itself, and the tick then does not
  again (vecs.c ci_frame: before, both did, and a copper MOVE to INTREQ came twice a frame). frames_c stays a 50 Hz count of real time (crash
  records, the heartbeat, the overlay's rates). The renderer goes through a variable beam's lines (VARBEAMEN: those of its
  long field) up to 1024 (cart/vecs.c beam_nl, MAXLN), else lines 0-311: PAL
  and NTSC frames as before. Its per-line tables (struct rsig) have room for 312 lines at the start. A beam with more sets
  ln_due (beam_set), an interlaced picture (twice the lines: a half for each field) too (fld_take), and ln_fit takes larger tables for exactly its lines from exec's fast RAM (chip RAM without fast RAM) and gives the old ones back:
  at the end of the trap of the program's own write in user mode, or, where graphics' vertical blank server wrote BEAMCON0, in the first
  tick that interrupts a task or exec's idle loop with neither Forbid nor Disable in effect ("[vecs] per-line tables: n lines").
  They stay that large until the next start. A program that has the machine for itself (VBR 0) gets them too, though Forbid
  and Disable stay in effect and address 4 may be its own: at the end of the trap of its own write in user mode, else in the first tick that interrupts its
  code in user mode, or after 256 ticks in a row that interrupt its code in supervisor mode or an interrupt's. exec's memory
  lists are then taken as they lie behind the start's ExecBase, looked through region by region up to the first that does
  not stand (ln_lists: every header and free piece, the pieces' sum against mh_Free): chip RAM's region, whose header a program with chip RAM
  from address 0 writes over, comes last. The start's tables stay allocated meanwhile; they are in use again, and the larger ones back with exec, when
  the program gives the machine back, and before a state is saved or loaded, which holds exec's lists as they were at the
  takeover. In qemu a still picture of 480 lines on a beam of 525 or 625 lines takes 0.8 ms a render at most (101.9 ms drawn whole), and
  the program gets every vertical blank (104 of 199 before).
  Until it has them, without memory, or where no region of fast RAM stands, a frame with more lines than the tables have is drawn whole
  every time: the same picture, slower. Graphics writes BEAMCON0 from the View's monitor (3.1 source graphics/c/loadview.c; the
  vertical blank server, c/misc.asm _vbasm). A screen of the default monitor in front gets pal.monitor ($0020, 313
  lines): the Workbench on the chip set display, with or without Devs/Monitors/NTSC (its modes only become
  available: workbench/monitors/addmonitor.c; the Workbench's default mode is the default monitor's, intuition
  iprefs.c, which is PAL when graphics finds a PAL Agnus, cpwrup.c get_pal). An RTG screen in front (the test
  volume's Workbench on the Mac.card) gets the MonitorSpec rtg.library made for its mode ("Mac:640x480",
  REQUEST_SPECIAL, BeamCon0 $0000): LoadView writes $0000 (loadview.c "stub error hardcode", or the monitor's
  do_monitor), so the chip set runs on NTSC's 263 lines (59.57 Hz) while that screen is in front. WinUAE 6.1.0
  (arm64 release, AGA, Kickstart 40.063, Picasso96 2.0 with its built-in uaegfx.card, 2026-12-11) gives the same:
  a uaegfx screen in front, "P96-0:UAE: 640x 400" with BeamCon0 $0000, highest line 262 of 263; a default-monitor
  Workbench with Devs/Monitors/NTSC, pal.monitor, highest line 312 of 313. Devs/Monitors/NTSC plays no part in
  either. LoadView(NULL) sets PAL again (graphics defras: beamconpal()). The Early Startup Control's NTSC/PAL key
  (bootmenu.c) now changes the beam as well. bench/beamtest measures it.
  Lines a field without LACE: 313 (PAL) and 263 (NTSC), a long field, since 2026-12-17 (312 and 262 before). The
  field's length follows the frame flop, VPOSR LOF, laced or not; LACE only toggles it at each field's end.
  Commodore's Agnus specification 390544 ("IC, LSI, DMA CONTROLLER HIRES, FAT AGNUS, 8375", the ECS Agnus whose
  VPOSR ids $20 PAL and $30 NTSC the 8372A has too, MAME 0.289 amiga.cpp 741 "AGNUS_HR_PAL;  // 8372A" for the
  CDTV and 766 "AGNUS_HR_PAL;  // 8375 (390544-01)" for the A500+), sheet 43, figure 17 "Agnus/Denise Vertical Sync Timing": interlace long field 313 lines,
  short field 312 (NTSC 263 and 262), and "In non-interlace mode the system may default at either long or short
  field."; sheet 33: VPOSW "Write vertical most significant bits (and frame flop)", "LOF long frame (auto toggle
  control bit in BPLCON0)". Alice: "Alice is based directly on the 2MB ECS Agnus chip" (Commodore's A1200 Functional
  Specification, revision 1.6, 1992-10-28, 2.5.1). Which field a non-laced display gets is the software's: 3.1
  graphics keeps it long, c/cpwrup.c MakeLongFrame ("This code ensures that the frame is Long ... leaving the system
  in a permanent ShortFrame mode") and the vertical blank server, c/misc.asm ("So make sure it's Long": VPOSW with
  LOF set when the view is not laced and LOF is clear). LOF is set from the start and stays as VPOSW writes it (vecs.c lof);
  with LACE it is toggled at each frame's end, whoever wrote LACE: the BPLCON0 cell keeps LACE as the list left it (cop_keep,
  vecs_render's end). So the non-laced fields are long, as WinUAE 6.1.0's (custom.cpp: a field ends at maxvpos + lof_store; log "PAL mode
  V=49,9204Hz ... (227x312+1)"; highest line 312 under pal.monitor, 262 under rtg.library's BeamCon0 $0000, VPOSR
  $A300). With VARBEAMEN a non-laced field has VTOTAL + 1 lines whatever LOF is (hard_c VTOTAL: "the number of lines
  in a field(+1)", laced "the long field (+2)"; the 8375 specification, BEAMCON0 VARVSYEN: "short fields (all field
  are short if LACE =1)", printed so, read LACE = 0 as its next words "every other field if LACE = 1" ask); WinUAE
  adds LOF there too (VTOTAL + 2), and this port follows the manuals. The HRM's text (hard_2 "Vertical Beam
  Position", hard_3: "PAL has 312 lines normally") gives the short field; its VPOSR entry "PAL line counts (313)"
  (hard_7). MAME 0.289 settles nothing here: it toggles LOF with LACE only (amiga_v.cpp 498-500) and raises VERTB
  once per 625 rows of 908 pixels at 28.375 MHz (amiga.h 489, 504-505; amiga_m.cpp 234-239), 312.5 lines a field.
  The documents: from
  amiga.serveftp.net the 390544 specification, from github.com/MiSTer-devel/Minimig-AGA_MiSTer the A1200 one
  (doc/amiga/aga/A1200FuncSpec.txt; from
  github.com/nonarkitten/amiga_replacement_project Commodore's AA chip set specification of 06/07/91, 31 scanned pages, a
  preliminary Alice (8374) specification of March 13, 1991 without a part number, 35 scanned pages, and Lisa 391227 of
  08/15/91: marked confidential, cited by page of the file and not kept in this repository). The Alice specification
  391010-01 on the first server did not come down (cut at 180 s).
- ERSY (BPLCON0 bit 1, "External resync", HRM hard_a): no genlock is fitted, so with ERSY set the beam counters stand
  (VPOSR, VHPOSR keep their values, the CIA TODs count nothing; cart/vecs.c beam_live). Graphics' genlock test
  (cpwrup.c get_genloc) then finds none, as on WinUAE: DisplayFlags $0014 (PAL, REALLY_PAL), system_bplcon0 $0200.
  Before, the moving counters made it find a genlock ($0016, $0302: ERSY and GAUD in every display's BPLCON0, and
  the modes of an added monitor without DIPF_IS_GENLOCK marked not available, addmonitor.c db_avail).
- A copper move shows on the line it is made on, for the whole line; one made less than 8 colour clocks (16 lores pixels)
  before the window's right edge, or after it, shows from the next line (cart/vecs.c cop_lines). These moves show
  from the pixel the beam is at instead (cart/vecs.c "Moves within a line"):
  - SPRxPOS, SPRxCTL, SPRxDATA and SPRxDATB after the sprite's DMA slots: the sprite as it stood stays where its position
    was met before the move (cart/sprite.c spr_cut), as many pieces as moves fit on a line (56). Battle Squadron's score panel is sprites
    0 and 1 moved up to twelve times along each line.
  - Colours, however many of them a line has, in every mode (HAM, half colours, two playfields, ECS super-hires) and in the border
    too, up to the line's end (chips/chips.c "colours within a line" and "the border"; "The chips' module" below). Battle Squadron's
    panel has three gradients in colour 17 on each line; Shadow of the Beast's sky sets COLOR00 to $678 at HP $40 and to 0 at HP $D0,
    with the window's edge at $D8; a copper chunky picture has some 40 moves a line. Without the module, or on a machine with chip RAM
    alone, a line shows the last value of each.
  The beam's place comes from the copper's cycles beside the bitplane fetches (cop_at, cop_ix), measured in WinUAE 6.1.0;
  bench/sprtest phase 5 checks it. Beside a fetch of 32 or 64 bits the planes take their cycles in the first 8 clocks of each block.
  - BPLCON0 to 4, FMODE, the modulos, DDFSTRT, DDFSTOP, CLXCON, BPLxDAT and a sprite pair's attach bit (chips/chips.c "registers within
    a line"; "The chips' module" below). One value a line, the last: without the module; ECS super-hires, scan doubling (FMODE), a beam of the
    program's own; a plane pointer and DMACON at any place.
- Plane registers and DMACON written behind a line's last bitplane fetch count for the next line (cart/vecs.c plm); a sprite's
  move is never put off. Phase 5 has a plane pointer moved at HP $D8.
- Colours set at the end of a frame, behind its last drawn line, are the next frame's at its top (cart/vecs.c last_gen).
  SuperStardust's play and GloomCD32 had the former ones there. Phase 5 sets colour 5 so.
- A line's bitplane fetch takes the DMA slots of the sprites it reaches: sprite n's are at colour clocks $15 + 4n and two behind
  (WinUAE custom.cpp bprun). With DDFSTRT $28 sprites 5 to 7 have no DMA on the lines of the window (Worms' landscape
  showed freed memory as sprite 5); phase 5, lines 192 to 199.
- The border, above, below and beside the window and on every line without bitplanes, has COLOR00 line by line (chips/chips.c
  The border, "The chips' module" below; HRM 3, The Background Color: COLOR00 "is also displayed outside the defined display
  window, in the border area"). Lemmings' list sets COLOR00 to $003 at line $20 and to 0 further down: the rows below its window
  are black. A colour set within a line shows from its place on, left and right of the picture and on a line without bitplanes, in
  steps of 8 lores pixels; so do BRDRBLNK and the other registers that change the border. A programmed beam has the
  colour of the line's start on the left and that of its end on the right.
  On an 8-bit screen whose CLUT the cartridge loads, a border colour that the picture has not takes an entry no line shows; with
  none free the nearest colour is shown (a picture of 256 colours with bars in the border).
  Without the module the border has one colour a frame, COLOR00 at line $20 (cart/vecs.c s_bg24, bord_px).
- CPU writes at their line (chips/chips.c, "The chips' module" below; HRM 2, The Copper and the 680x0: "you can interrupt the 680x0
  and use its instruction set instead"; HRM 4, Manual Mode: a sprite is moved by SPRxPOS "at any time"): a write to DIWSTRT to
  DDFSTOP, BPLxPT to BPL2MOD, a sprite's registers, a colour, DIWHIGH or FMODE while the beam is in the picture counts from its
  line on, for the whole of that line. The picture is drawn in one go, mostly before the frame's own writes come: the list drawn has
  those of the frame before, for each register that was written at the same lines (8 at most between two frames) in two frames or more,
  and where that makes a difference. A write that comes once, or at another line in each frame, holds for the
  whole frame, as one in the vertical blank does. A COPER handler's write on the line of the copper's INTREQ move comes behind the copper's moves of that
  line: where the copper moves the same register there past the line's start, it shows from the next line on. A handler that comes late counts from the line of its COPER, or from line 0 for
  VERTB, by the VIA clock since it was entered. Writes that follow one another within 89 us are a burst and count from the line of its
  first, until a register comes again: a trapped write takes about 20 us, many times an Amiga's, so a palette loaded by a handler
  would come over a hundred lines. A write of the program's main code whose line a redraw hides is no evidence, and the last
  known lines stand.
  No rows are moved for such a frame ("Scrolling" below), and it is no idle one. Without the module every write holds for the
  whole frame.
- What eight AGA games needed (2026-12-21; each in cart/vecs.c or cart/sprite.c
  at the comment that names the game):
  - A line's bitplane fetch loads the shifters on the grid of its fetch width (64 pixels with FMODE 3, from colour clock
    $18), not at DDFSTRT: a start off the grid shows the pixels at the next place of the scroll value (Banshee's 256
    pixels from DDFSTRT $48). Test ham phase 6.
  - The display registers keep what the list wrote last until the CPU writes them, so a list that sets its display up
    below the picture has it at the top of the next frame (Slam Tilt's intro); CLXCON and CLXCON2 as well; not BPLCON0's ERSY and LACE,
    and nothing from a list read with the copper's DMA off, which need not be one (Agony, Zool 2).
    The renderer keeps them at its end. For a list that no render has kept, vecs.c cop_keep does it from the moves read, the
    colours with them: at the end of the list's frame (ci_end), and when the copper's DMA goes off (cop_stop), up to
    the beam's line. WHDLoad puts the registers back by a list that runs once, the DMA on for a few lines, and
    Ghouls 'n Ghosts leaves BPL2MOD to it: lost between two renders, the system's $FFFE stayed and planes 2 and 4 were slanted.
    The bitplane pointers ($0E0-$0FE) and the sprites' registers ($120-$17E) that such a list writes are kept with them only
    while BPLEN, for the sprites SPREN, is off as the list ends or the copper stops: the chips hold what was written last then
    (HRM hard_4 "Manual Mode": a sprite armed by SPRxDATA shows on every line, "even when the sprite DMA is turned off"). With
    the DMA on they do not: it moves the pointers on (hard_3: "once the data fetch begins, the pointers are continuously
    incremented"; hard_4 "Resetting the Address Pointers") and loads SPRxPOS to SPRxDATB itself, and the list's values in the
    cells, where the renderer begins each frame, would show the picture from its top again, which no Amiga does. They are kept
    from a list that no render has kept, and in the first frame after the copper's DMA came on also when a render fell into
    it; not from one that runs on for longer: it writes them itself in every frame, and to keep them at each switch of two lists
    would cost every double-buffered program time. A sprite armed so whose two data words are 0 shows nothing and meets nothing:
    it counts for no line (cart/sprite.c spr_dma). Ghouls 'n Ghosts' list arms all eight that way; taken for sprites with
    pixels they kept the renderer at every line, and the game ran at about a third of its speed.
    A DMACON move found in such a list counts as little (cart/vecs.c dma_start): Shadow of the Beast III loads over its list
    with the DMA off, a word there switched it on, and BPLCON4 kept a value that no list had set.
    The values at the top of a register that the list moves before the first line with bitplanes are left out of the redraw
    signatures (vecs.c EARLY_BIT, TOPREG): counted, each new list was two full redraws (test speed, the full frame values). The
    registers themselves are kept all the same: not kept, Banshee's score panel had wrong colours.
  - FMODE's sprite width and SSCAN2 hold from the line of the copper's move on, not for the frame (XTreme Racing, Brian the
    Lion: 64 pixel sprites over a panel with 16). A sprite pointer moved behind its sprite's slots of the line (SPR_LATE)
    counts for the next line (Brian the Lion). Test sprites phase 4.
  - Sprites in the border: BPLCON3 BRDSPRT with BPLCON0 ECSENA and without BRDRBLNK shows them left and right of the window
    on lines that fetch (vecs_render, bs_edge; the rule: WinUAE drawing.cpp bordersprite), Banshee's score panel, and on
    every line without bitplanes, above, below and within the window ("The chips' module", the sprites). Such a line is not
    reused by scrolling. Not modelled: on a programmed beam the lines without bitplanes.
  - The place of a sprite does not depend on the playfield's resolution (AA specification p. 17, BPLCON3 SPRES): where a lores
    pixel is two of the Mac's, a line whose sprites are hires or super-hires, or start between two lores pixels (AGA, SPRxCTL
    bits 4 and 3), is drawn at twice the playfield's pixels (vecs_render, fs). Of two sprite pixels on one of the Mac's the first that shows
    counts, of an attached pair's the first with a bit of either sprite (spr_pixels). On an ECS Denise SPRxCTL bit 4 counts in super-hires alone ([HRM] C, "only available in SuperHires mode").
  - SPRxDATA and SPRxDATB written by the CPU or the copper with a wide FMODE (AGA) fill the sprite's 32 or 64 pixels with the
    word (sprite.c spr_put; WinUAE custom.cpp, the Commodore papers say nothing). What bit 3 of FMODE adds there is not
    modelled.
  - Only the list's last MOVE to COP1LC and to COP2LC is kept (Brian the Lion moves COP1LC on every line).
  - A sprite moved away behind its pixels on a line keeps the attach bit its pair had there (sprite.c spr_piece; Super Stardust clears SPR4CTL and
    SPR5CTL behind them); changed while the pair shows, it counts from its pixel on (chips/chips.c rg_draw).
  - BPLCON4 moved within a line: the sprites' colour banks count from half a lores pixel before the move's place on, BPLAM's from two behind that
    (chips/chips.c rg_draw); Shaq Fu's portraits at the left and the right have a bank each.
  - A MOVE whose second word takes the line's last copper cycle belongs to that line (copper_run). Counted on the next one, Beast III's move of a
    sprite's VSTOP came behind the comparison with the old value, and the sprite was a line late.
  - A WAIT for a place past $E2, which no line has, is met as the next line begins (cop_meet). Taken as met behind the line's end, Turrican 2's
    moves for its panel, WAIT $EB,$F0, came 12 colour clocks late.
- Which list the copper runs, and from where (cart/vecs.c cop_st, cop_s, ci_end, cop_go):
  - A list that goes on from frame to frame: the moves before its first WAIT, on lines 0 and 1, have the values the memory held as the frame began (cop_top; behind a
    render that the frame began in). The picture is drawn later in the frame, and a program that has changed them by then meant the next one:
    Shadow of the Beast's BPLCON1. The moves of the lines from there to the drawing have the values of the drawing.
  - COP1LC is taken at line 0 ([HRM] hard_2 "About Copper restart": "At the start of each vertical blanking interval, COP1LC is
    automatically used to start the program counter") and at no other time. Written later, by the CPU or by the list, it is the next
    frame's. Before, a write of the CPU's counted at once: the old list's moves to come were lost and the picture came a frame
    early. graphics.library loses nothing: it writes COP1LC once, at its start, and its first list jumps through COP2LC behind a WAIT that
    "will allow the vertical blank routine time to set up cop2ptr" (graphics/c/cpwrup.c, copinit_end).
  - COP2LC keeps what the list wrote, as COP1LC does; a list read again in the same frame begins with the value before it (cop_2).
    Past the frame too: the long field's list of a laced view ends with a MOVE of the short field's list to COP2LC.
  - A frame that begins in a render (cart/vecs.c ci_turn): no list can be read into the room the render draws from. The acting moves are those of
    the kept list with the frame's COP1LC and COP2LC; for one that is not kept the render is left before its next line and the tick reads it into the other
    list's room (cop_read). A list has no such room beside one of more than half of it, or without M bits: no move until the render's end. With the last list's moves made again, two lists that name each other ran in the wrong field from then on.
  - A write or a read of COPJMP1 and COPJMP2 by the CPU (hard_a: "any register which responds to either a read or a write, (for example
    copjmp2)"; hard_2 starts the copper with a read) starts the list at COP1LC or COP2LC on the beam's line, and the old list's moves to
    come are not made (Worms' ends with the bitplane DMA off; its loader starts another list and writes DMACON behind it). The line is the
    handler's own where a long redraw made it late (chips/chips.c cw_line). A line above 20 (no picture there, no sprite fetched) counts as the frame's top: a program whose
    vertical blank handler strobes has the same list in each frame, whatever line it comes to.
  - A frame has a table of the CPU's strobes in the picture (cop_s: list, line, place on the line; 16 at most; behind the 16th that has come the table begins anew, with nothing drawn above it). copper_run runs the frame's
    list from the top to the first start's place, that one's list from there to the next, and so on (vAmigaTS Agnus/Copper/oldJump jump4: COPJMP1 at lines 100, 172 and
    246). The acting moves (ci) have a mark at each start (CI_ST).
  - Strobes in the picture mostly come behind the redraw. One that came in two frames at the same line, 8 at most between them, is
    expected there in the next (chips/chips.c cw_line, cop_j; cart/vecs.c cop_next): it is in the table from the frame's beginning, its moves that act wait for the strobe, and 8 lines
    behind its line without one it is taken out. It keeps its line when it is off by one, and gets another one after two strobes there.
    After 4 frames without one it is forgotten; fewer do not count, a long redraw can keep the program from its line for some frames. Without the module a strobe always counts from the top.
  - A strobe just behind a redraw that hid its line is the one expected next; with none expected it starts its list at the frame's top, and changes nothing when that list runs already.
    An expected start waits longer by beam_lag for a program that waits for its line by reads of the beam.
  - A write of the CPU that follows a strobe at once has the start's line ("CPU writes at their line"), before the moves of the list started (oldJump jump5: COPJMP1, then COLOR00).
  - The place on the line is copper cycle 29, behind the CPU's writes on it. A COPER handler's strobe on the line of the move that raised the interrupt has its place 12 cycles
    behind that move, the 44 clocks of a 68000 to the handler's first instruction (M68000UM, table 8-15): before it the move ran again, and the interrupt with it.
  - With the copper's DMA off a start, by a frame's line 0 or by a strobe, waits for the DMA and is made with what the location
    register holds then; a DMA that was off and on again within the frame lets the copper go on where it stood (the photographs of
    vAmigaTS Agnus/Copper/lc lc1 to lc4, an A500 with ECS). From the start that waits on there is no list (cop_idle, cop_lc): the copper stands ([HRM] hard_2
    "Stopping the Copper"), and the renderer neither reads what COP1LC names nor draws by it. Brian the Lion unpacks its next part
    over the list, WHDLoad fills the memory with $CC as it takes over (read as a list that was 10880 moves, read twice, and a render of
    100 ms). In the frame the DMA goes off the picture waits for it (render_ok), for a program that has it off for some lines while it changes its list.
  - The renderer reads a list at one moment, mostly some 40 lines into the frame. A list the frame begins with, or that a strobe
    starts, is read then too, and its first moves, which the beam has passed already, keep the values they had (struct cslot, top):
    a program with two lists in turn changes the one on screen as soon as its top is done.
  - Cost (HWProbe SPEED, qemu, 32 ns an instruction, 2026-12-26): a tick 25.06 -> 25.28 us, a read of VHPOSR 11.23 -> 11.41, a write of INTREQ at
    a Line-A site 5.96 -> 6.09; an unchanged frame 215 -> 217 us (lores 32 colours), 377 -> 381 (hires interlace), of it copper and signatures 136 -> 137
    to 140.
- WAIT and SKIP compare the bits their second word enables (cart/vecs.c cop_meet; V7 always, [HRM] hard_2 "Copper"). With the
  "blitter finished disable" bit clear the copper waits for the blitter as well: what the list shows after such a WAIT comes at
  the end of the list's own last blit (cop_be, by the cycles below, as the list is read; behind the frame's last line none is made), and the
  moves that act wait for whatever blit is under way (ci_apply). For a blit of the CPU's, or one that goes on from the frame before, the chips'
  module puts the display's moves behind the WAIT at the blit's end (chips/chips.c bf_hold; the WAIT stands among the moves as one to NO-OP, $1FE):

  | Blit | Held |
  |---|---|
  | waits for its DMA | at once, all moves behind the WAIT |
  | under way for more than a frame | at once |
  | any other | the lines of the last blit, once two came within 8 lines of each other; kept for 8 frames without another; within 3 lines the place stays |

  The frame is drawn before most of its blits begin, so a blit is expected at its lines of the frames before. Of several blits in a frame the last one
  begun counts. Without the module the display's moves do not wait. Measured: a blit of lines 23 to 136, WAIT for line 88: COLOR00 from line 136 on (before 88), the frames
  after it idle. Pinball Illusions' dot matrix is a loop of one block of moves: WAITs for the lowest
  line bits only, and a SKIP over its COPJMP2 that ends it. Test windows, "copper loop".
- The words fetched a line (cart/vecs.c ddf_n, for the renderer and for the copper's free cycles alike): one unit more than those begun from
  DDFSTRT to DDFSTOP, so a stop off the grid counts as the next place on it (hires $3C to $D6: 42 words a plane). Bits 7-1 of the registers
  count, on OCS bits 7-2.
- DDFSTOP: one below DDFSTRT or past $D8 is not met, and the fetch ends at the hard stop
  $D8, unless VARBEAMEN or HARDDIS (BEAMCON0) or super-hires switches it off (ECS and AGA). Aladdin writes $0100.
- DDFSTRT below $18: ECS and AGA fetch from the hard start $18. OCS fetches from the value written, on every second line only: the end of a
  line's fetch leaves it shut until the beam is at $18 again (vecs_render, bsc). DDFSTRT = DDFSTOP: from there to the hard stop on OCS, from $18
  to the stop on ECS and AGA. The photographs of vAmigaTS Agnus/DDF/DDF hwstop1 to hwstop5 show each of these. They also show two
  fetches a line for a DDFSTRT past DDFSTOP on ECS and AGA ($B0 to $80: $18 to $80 and $B0 to $D8); the port draws one, DDFSTRT to $D8.
- Seven planes in lores on OCS and ECS (nplanes, PL_DMA): Agnus fetches four, Denise shows six, planes 5 and 6 being the word in BPL5DAT and
  BPL6DAT over and over (vecs_render, pl_dat; the photograph of vAmigaTS Denise/Registers/BPLCON0 invplanes1 on an A500 with ECS).
- The cost of these (HWProbe SPEED in qemu, 32 ns an instruction, two runs before, two after): an unchanged frame with the rolling band
  3.13 -> 3.17 ms, a scrolled hires frame 17.03 -> 17.11; the frames drawn whole within 0.2 %.
- DDFSTRT on ECS and AGA sets a flag that a DDFSTOP met on the line clears. One past the line's end ($E4 on) is never met:
  the flag stands, and each line's fetch starts at the hard start $18. Super Street Fighter II (DDFSTRT $30, DDFSTOP $F0) scrolls
  0-63 pixels on it; its chip RAM and list shown by WinUAE 6.1.0 at scrolls 1, 23 and 49 have the picture in place. Test ham phase 8.
- Shadow of the Beast's energy display is not cut by the port: its sprites start in line $2C (the heart) and $2D (the 12 and
  the flasks), the first lines of the display (chip RAM dump in play, 2026-12-21). WinUAE shows no sprite on a line before
  BPL1DAT is written there (drawing.cpp hstart_new, bpl1dat_enable_sprites), so lines above $2C would not show.
- BPLCON3's BANK and LOCT are the last writer's, by the beam (cart/vecs.c con3_see). The picture is drawn before its list has run, so only the
  bits of the display go into the cell with it; the list's last move to BPLCON3 is one of the moves that act (below) and sets BANK
  and LOCT at its line. While a row of the CPU's writes is under way it waits: until 2 ms after the CPU's last write to BPLCON3, renders not
  counted, since 256 colours take about 60 lines here and 8 on an Amiga; a CPU write 0.5 ms or more after the one before is no part
  of the row and stands until the next frame's move. Before, the CPU's BANK and LOCT stayed for ever: WHDLoad reads the colours at a
  program's end and leaves bank 7 with LOCT, and from the second start in one boot on the colours of a program that does not write BPLCON3
  went into the low bits of 224-255 (Turrican II, Lotus 2, Chuck Rock 2, Quiksilver Pinball).
- The copper's moves that act (cart/vecs.c ci_apply): the display model reads the list once a frame (copper_run) and
  keeps the moves to INTREQ, INTENA, DMACON, ADKCON, the blitter ($040-$07E) and Paula's audio channels ($0A0-$0DA), up to 4,091
  a frame (507 without fast RAM: rnd_alloc), each with the address of its move in the list. They are carried out as CPU writes (custom_write) when the
  beam reaches their line, in the tick or at a read of the custom page, with the list's words of that moment (where
  another instruction stands meanwhile, the list is read again, once, and gone on with behind the moves made: ci_again); so a BLTSIZE or BLTSIZH there starts the blit at that line, whose end
  counts from the line's start (ci_clk),
  and AUDxLC/LEN/PER/VOL with a DMACON move start a channel. The blitter's range goes by COPCON CDANG: OCS only with
  it set ([HRM] hard_2 "Control Register"), ECS and AGA also with it clear ([HRM] hard_c 663-668); WinUAE and MAME
  let the copper below $080 only with CDANG on ECS too (vecs.c says where), the manual is followed here. At a MOVE to a
  register it may not write (cop_low) the copper halts until the next frame, as in WinUAE, MAME and Minimig: the moves
  behind it are not made. A graphics.library can rely on it: one's vertical blank server sets COP2LC behind the first
  list's end marker, at zeros (MOVE to $000); until 2026-12-24 the reading went on through what lies behind, a DMACON move
  found there cleared DMAEN, and the chip set display stayed grey.
  A list that a program has freed: graphics' vertical blank server, entered late (a program in Disable), leaves COP2LC
  as it was ("too far?", VERTB taken later than line 21), and it can name an interlaced view's list that the program has freed since. Its first words are a
  free chunk's header, at which the copper halts. The picture stays for such a frame, not twice in a row; after an interlaced picture for every
  frame whose VERTB came that late or that began in a render without a VERTB interrupt (Interlace, below).
  A frame that starts with another COP1LC reads the new list in the tick. bench/copdma checks it.
  A MOVE to COP1LC or COP2LC in the list is kept with them too and sets the register at its line.
  Turrican 2 starts its display through a list of MOVE COP1LC, MOVE COLOR00 and the end; read again at once, every
  frame ran that list, its display list's COPER never came and the game waited on a black screen.
  A list read again within its frame (its page written, another key) goes on behind the line of the last move carried out
  (vecs.c ci_done, ci_go). Before, it went on at the same place in the row of moves: with a move put in or taken out by the
  program meanwhile one was left out or carried out twice. The Secret of Monkey Island goes from list to list with MOVE
  COP1LC and COPJMP1 and at the end sets COP1LC back; with the pair's first half left out COP1LC pointed into nothing, the
  garbage there switched VERTB off, and about one start in four hung (test copdma, phase changed).
- Copper list reuse (cart/vecs.c "Copper list reuse"): copper_run keeps the moves and ci moves of the last two lists it
  read, each with its key (its address, COP2LC, the number and a hash of the CPU's starts in the frame, BPLCON0, FMODE, DDFSTRT/STOP, DIWSTRT/STOP, DMACON's bitplane DMA bits, the
  chip set, COPCON's CDANG, the frame's lines and colour clocks) and the runs of bytes the copper read (up to 8: its start and each
  jump), and the renderer keeps its signatures of those moves with them. At every read the M-bit collector's user
  MBU_COP looks at the pages of the runs of the list with that key (below 2 MB of chip RAM also their mirrors), of both
  lists when none has it: a page written since drops every kept list that reads it, and one that is not looked at stays
  marked until the key of its list comes; a list with the same key and no page written gives its moves and signatures again,
  and its ci moves are carried out each frame as before. The two share the buffer of 17,920 moves in fast RAM (a PAL frame has time for 17,684 instructions; the block with all that lies in it is 174,432 bytes): the first
  list's from its start, the second's from its half on; the ci moves of both and their records, 2 x 144 bytes, lie before it. The
  one not used last is replaced. A list with more than 8,960 moves, or 2,048 that act, is always the first and leaves no room for a second: of two
  lists shown in turn, one of them that long, each is read every frame. Without
  the collector or M bits, for a list that reads page 0 (written through an alias while it is
  write-protected) and while bit 2 of the diagnostic cell D_RND_BAND is set (A/B), every frame reads the list as
  before. The suite's test windows rewrites a list in place with COP1LC kept, and two lists in one page switched
  every frame (bench/wintest).
- Idle frames (cart/vecs.c "Idle frames"): a render that finds the last drawn frame again draws nothing and goes
  through no line; that frame's collisions count again for CLXDAT, and it draws the status overlay. The frame is the
  same when the renderer is on the M bits, the copper list was reused (the same kept list as the last drawn frame's),
  no full redraw is due (display setup, CLUT, the colours shown, the background), the sprite registers (pointers,
  POS, CTL, DATA, DATB and the CPU's arming), CLXCON, CLXCON2 and DMACON are as then, no c2p copy is newer than the one drawn, of an interlaced picture the last drawn frame of the same field (and no program reads CLXDAT there), and no chip RAM page the
  frame reads was written since: the pages of its plane rows (the renderer's page list of the line layout, taken as
  a frame that is not redrawn takes them) and the pages the sprite DMA read in the last drawn frame (up to 16;
  looked at by the same user of the M-bit collector). A page found written that the frame does
  not show costs one render. While older frames' places still move the picture ("Place of a line"), the 16th idle frame goes through its
  lines (idl_left). Such a render still counts (renders per second, the overlay); the diagnostic cell
  D_RND_IDLE counts them, and bit 3 of D_RND_BAND switches them off (A/B). The suite's test windows changes a frame after unchanged ones by CPU writes alone: COLOR01,
  SPR2POS of an armed sprite, a DMA sprite's POS word in chip RAM, DIWSTRT with DDFSTRT (bench/wintest); test sprites
  reads CLXDAT after a CLXCON write and the status overlay's rates over unchanged frames (bench/sprtest).
- Bitplane DMA by line (cart/vecs.c dma_set, dma_start): a copper MOVE to DMACON that changes BPLEN or DMAEN holds from its
  line on, or from the next one when it comes after the line's fetch has begun; a line without the DMA shows colour 0 and
  moves no plane pointer on. The frame starts with the state its list's own moves leave, and that state is in the frame's
  signature. Guardian CD32's second list has it off for two lines below the score, and the view under it was shifted by them.
  The copper's cycles start from it too (planes whose DMA is off take none), and when the frame starts with it off, the rows span the
  lines from the first shown one to the last: Worms: The Director's Cut opens its window over the whole frame (DIWSTRT
  $0081, DIWSTOP $70C1) and has the DMA on lines $2C-$12B, in play in bands from line $1E on. Test windows, "copper loop".
- Border blank: with BPLCON3 bit 5 and BPLCON0 bit 0 on an ECS or AGA chip set the border is black, not
  COLOR00 (Rise of the Robots), from the line on where the copper sets them (chips/chips.c bd_runs; without the chips' module as
  they stand at line $20, cart/vecs.c s_bb).
- A sprite's POS/CTL fetch falls on its own line (the vertical blank's last, or VSTOP): with the DMA off there it is lost,
  not made up for later (cart/sprite.c spr_dma; WinUAE custom.cpp generate_sprites). A list that moves POS and CTL itself,
  points SPRxPT at the data and turns SPREN on below line 25 shows its sprite so (Worms' pointer).
- A sprite used again in a line ends where the new one starts, on the 35 ns unit; VSTART and VSTOP are compared all through the
  line, so a control word that names the line it comes in starts or ends the data's DMA with it; with SSCAN2 a move within the
  line works on the doubled sprite where it is shown (cart/sprite.c).
- Collisions on demand (cart/sprite.c "Collisions on demand"): no pixel is gone through for CLXDAT while a frame is
  rendered. Each shown line that can add to it, drawn or not, is kept: per sprite that takes part in CLXDAT (the even
  ones, the odd ones CLXCON's ENSPx enables) with a pixel set, its position, control word and data, and with planes
  enabled in CLXCON where those planes' bits lie. They are kept in 24 KB behind the copper's moves (rnd_alloc); a line that finds no room has the kept ones worked out first. The program's
  first read of CLXDAT after the render (the custom page traps every read; an access that covers $DFF00E or $DFF00F)
  works them out, the planes read as they stand then; a frame whose CLXDAT nobody reads before the next render does not pay
  for them. A program that has read CLXDAT once since the takeover may read it again after it has drawn over the planes: from then
  on lines with planes enabled are worked out at the end of each render, and every line's collisions are kept by themselves ("The
  chips' module", collisions). It goes by words of 32 pixels: a word of each sprite group's pixels, one of
  where the even planes match and one of where the odd planes do, and an AND for each pair. The line's converted pixels take
  the place of its planes in ECS super-hires, and after a first read where a c2p copy stands for them; before it such planes count
  as they are in chip RAM. The suite's tests sprites and shres read CLXDAT with CLXCON 0 and with planes enabled.
- The renderer on the M bits (cart/vecs.c "Render policy"): a line is drawn in a frame
  that is not a full redraw when its sprites changed, or one of its plane rows
  lies in a chip RAM page written since the last frame, by the program or a blit, and that row's 32-bit signature changed. Each page is looked
  at once a frame (mb_take, the renderer's user MBU_RND, MBU_RND2 for a short field; below 2 MB of chip RAM also its mirrors, which have descriptors of their own);
  a plane's rows are looked up only where they reach another page. The pages a line layout shows are listed, so
  that a frame with the same layout reads only their descriptors and does no work per
  line when none was written. The signatures (312 lines x 8 planes, more for a programmed beam: "The beam"), the page bitmaps and the line records of the frame reuse
  for scrolling (below) are in exec memory (MEMF_PUBLIC, 42,256 bytes for 312 lines, 81,880 for an interlaced picture; taken at the start with the copper's buffer; the cartridge has no room for them),
  and so are the renderer's line of 24-bit pixels (8 KB, behind the copper's moves in their fast RAM block, rnd_alloc)
  and its tables (struct rtab, 31,004 bytes: the frame's palettes, the line palette's pixels, the columns each Mac row
  holds, the line's sprite pixels, its line of chunky pixels and registers, the CLUT's colours, the ECS super-hires table, Paula's ring; MEMF_PUBLIC and cleared,
  fast RAM first) with the frame CLUT behind them (3,104 bytes; 34,108 in all). Without fast RAM (Memory Options Chip
  Only) the moves' block is 62,816 bytes of chip RAM with room for 4,096 moves; until 2026-12-26 it was 458 moves, and no frame CLUT. The
  cartridge holds none of these (cart/link.ld cart_room); before the allocation at resident init (and when it fails,
  "no memory for the renderer's tables") the renderer draws nothing. A new
  layout makes every signature unknown: a written page then draws its lines once. A full redraw takes no
  signatures and looks at no line's pages; it clears the M bits of the old layout's listed pages. The rolling band
  (every 64th line each frame) is used instead when the start's M bit check failed or while
  bit 0 of the diagnostic cell D_RND_BAND is set (HWProbe SPEED measures both); then the lines in the ranges the blits wrote (chip.c dr_lo/dr_hi, 32 of them) are drawn as well, and with bit 5 with M bits too (A/B); D_RND_MPAGES and D_RND_MLINES count the
  written pages found and the lines drawn for a changed signature. A CPU write into a bitplane shows at the next
  frame instead of within 64. At every start,
  after the MMU is on, mbit_check clears M on the page at $BFF000, reads it, writes the value back and reads the
  descriptor after each: "[mmu] M bit after a read: clear, after a write: set (right)" on the console and in the
  RAM log, the result in the diagnostic cell D_MBIT_SELF (1 right, 2 no M after a read then a write, 3 M set by
  the read). Stock qemu 11.1.2 gives 2 (qemu issue 3486); the project's qemu build, with
  qemupatches/qemu-m68k-tlb-modified.patch, gives 1.
- Frame reuse for scrolling (cart/vecs.c "Scrolling", scr_move): a frame whose display differs from the last drawn
  one only in the plane pointers and BPLCON1 (ScrollVPort, a game's scroll) keeps its drawn rows. The frame's lines
  are worked out twice: the first pass records each shown line (plane 0's bit address, a key of its mapping, its
  advance), scr_move gives each line the rows of the line before with the same key a whole number of lines
  away and moves them in the frame buffer (by MOVE16 lines when source and destination lie a multiple of 16 bytes
  apart, else MOVEM.L; top down then bottom up, so that no source is overwritten first), or shifts them sideways when the address differs by less than the line's width (one fetch for all planes,
  no HAM, no ECS super-hires, 8 bits a pixel or more), and the second pass draws only the exposed strip, the lines
  with no source, and the lines a write, blit or sprite changed (M bits; the moved lines keep their row
  signatures and sprite signatures). A new row mapping, a line layout change or the rolling band make it a full
  redraw; the Mac.card display base (SetPanning) is not used, since a line spans no whole number of rows (256
  lines on 480). D_RND_SCROLL and D_RND_SCRROWS count the reused renders and the moved rows; bit 1 of D_RND_BAND
  turns the reuse off (HWProbe SPEED measures both, there with bit 4 set too: every frame drawn whole).
- A new buffer (cart/vecs.c line_f): a frame that differs from the last drawn one only in the plane pointers and BPLCON1,
  and of which no row can be moved, comes from a program that draws one bitmap while it shows another. Each line's row
  signatures are taken from the new bitmap, and a line with the signatures, the key and the place in the fetch of the line
  shown there is not drawn. The M bits of the bitmap's pages are cleared before its bytes are read, so that the next frame
  with the same pointers draws what was written since; before, it found every page written and drew the whole screen a second time.
  Where a new buffer comes with every frame its pages are not looked at, and where less than an eighth of the lines stay as well, the
  next 60 new buffers are drawn without signatures. Bit 4 of D_RND_BAND draws a new buffer whole (the A/B); make RNDCHECK=1 builds a
  renderer that draws every 8th frame that left rows as they were whole again and counts the frames with unlike rows. Check: test windows ("new buffer").
- Row signatures (cart/vecs.c row_sig): 32 bits of two running values, one that rotates by 5 and combines by EOR, and the sum of its
  states. The first alone takes 8 pixels moved by 27 for the same row.
- Rows of a line (cart/vecs.c vecs_render, the row mapping): a non-interlaced frame's lines are as high as the
  normal display's lines, which fill the Mac screen's height (PAL lines $2C-$12B, 256 on 480 rows; NTSC $2C-$F3, 200;
  HRM "Display window", normal DIWSTRT $2C81, DIWSTOP $2CC1 or $F4C1); lines with bitplanes outside that
  range widen it (Monkey Island's window is open on lines $05-$13F, its planes on lines $2C-$F3 alone: the normal height),
  except in the vertical blank: planes show from line $1D on (PAL; NTSC $15), whatever DIWSTRT says (HRM 3, Table 3-13:
  "No data can be displayed in the vertical blanking area"; their rows are fetched, so the pointers move on; a programmed beam
  has its own blank). A shorter window is a band at its own lines, the rest of the screen the border's
  colours, line by line, as on the Amiga's monitor: intuition's 52-line alert (View DyOffset $2C) takes the top 97 rows (test
  lib040), a 200-line view at $2C on a PAL beam the top 375. Under a variable beam (VARBEAMEN: a programmed frame) the window is
  drawn 1:1 and centred when its lines fit the Mac screen's rows (Multiscan's 480 lines on 480 rows; 400 lines on 480:
  40 rows of border above and below; test beam, tests/ref/beam480 and beam400), else it fills the height; each line is shown on two rows where
  its pixels are that shape ("3.1 monitor drivers"); an interlaced frame is drawn 1:1 and centred when its field lines fit
  twice (NTSC 400 in 480), else scaled.
- Interlace (cart/vecs.c fld_take, fld_ok; [HRM] hard_3 "Interlaced Mode", hard_a VPOSR "LOF=Long frame (auto toggle control bit in BPLCON0)"):
  | Subject | Data |
  |---|---|
  | Field | that of the frame drawn, by LOF: the long one on the upper row of each two, the short one on the lower; from its own copper list, with its own sprites, colours and window |
  | The other field's rows | stand |
  | State kept for each field | signatures, page list and M bits, line records, sprite pages, rows shown (fld_v); exchanged when the field changes |
  | Beginning and end of LACE | screen filled, both fields drawn anew |
  | LOF standing (lof_w): LACE off at the frame's end, whatever the list set further up, or LOF written back by VPOSW in every frame | as without LACE: all fields lie on the same rows |
  | Frame left undrawn, the next one due in its place, two in a row at most | begun in a render with VERTB's interrupt off; VERTB taken later than line 21; the field drawn last again |
  | 8-bit screen, fields with colours of their own | one palette made for both (fld_clut, "Colours on 8-bit video"); with the same colours the CLUT. A palette change that reaches the two fields one after the other: CLUT |
  | Border colours | rows of both fields from the list of the frame drawn (chips/chips.c bd_draw) |
  Measured (HWProbe SPEED, hires 16 colours, qemu -icount, two runs a build, 2026-12-26; before: both fields drawn in each render from one list):
  | Render | Before | After, a field |
  |---|---|---|
  | unchanged | 0.38 ms | 0.43 ms |
  | full frame | 94.0 ms | 45.7 to 49.1 ms |
  | scrolling frame | 42.7 ms | 18.8 to 21.7 ms |
  | sideways | 45.6 ms | 24.6 ms |
  | scrolling frame, no reuse | 97.8 ms | 47.5 ms |
- Place of a line (chips/chips.c dw_line, dw_end): the Mac screen's middle column is colour clock position $81 + 160 lores
  pixels, the middle of the normal display ("A starting position of ($81,$2C) centers a normal size display", HRM 3), and each
  line starts as far from it as its window does, so that windows of one frame stand to each other as on the Amiga's monitor:
  $81-$1C1 above, $91-$1C1 below is an edge 32 Mac pixels further right. What reaches past the Mac screen's side moves the
  whole picture as far as it needs, a picture wider than the screen is cropped evenly (368 lores pixels at most are looked
  at, HRM 3, Table 3-14). The move is one for all lines, worked out from the last 8 to 16 frames drawn, so that lists shown
  in turn do not shake; 16 idle frames in a row end the older ones, too. A change of it draws the frame again whole. Under a variable beam, and without the module, each line stands in
  the middle by its own width, as all did before.
- Pixels of a line: lores is doubled on a screen of 640 pixels or more, also when the window is wider than the normal 320
  (overscan: Sensible World of Soccer 336, Alien Breed II 330): the sides are cropped ("Place of a line"). At
  one Mac pixel a lores pixel, as before, such a game was half as wide as it should be.
- CLXDAT bit 0 (bitplane collision) from every shown line, also the lines a frame does not draw: with no plane
  enabled in CLXCON every shown line sets it; else each line is kept for it (Collisions on demand) and looked at
  when CLXDAT is read, until one matches. A frame that draws no line (M bits) thus still sets it. A pixel of the
  open window behind the fetch is 0 and counts; lines without bitplane fetch, and the window before the line's first BPL1DAT, do not (vAmigaTS
  Denise/Sprites/collision sprcollbrd1 and sprcollbrd2, six photographs of an A500, an A500+ and an A1200; WinUAE drawing.cpp, bpl1dat_trigger). A line
  whose window lies beside the Mac's picture has its collisions once the program has read CLXDAT; before that nothing is spent on it.
- Two playfields with a scroll of their own (BPLCON1 PF1H and PF2H differ): the rows of the even planes are shifted by longs
  into line with the odd ones (cart/vecs.c pl_shift), and one conversion makes the line; no second conversion and no merge of
  the two pixel by pixel. The shifted rows stand in the renderer's line of 24-bit pixels, which is not in use yet. With a
  frame CLUT the step from the planes' bits to the playfields' colours (dpf_map) and that to the CLUT's entries are one table
  (xm_dpf), except on a line whose colours change within it. Conversion and the renderer's own part
  in instructions a line: Agony 16,200 before, 8,700 now; Brian the Lion 18,600 and 10,400.
- Display window under a scroll delay (cart/vecs.c vecs_render, the line's layout; games batch 2, 2026-12-21): a window that
  fits the Mac screen (lores: doubled) is shown whole. The pixels before the place of the first fetched one without a delay are the border:
  COLOR00, black with BRDRBLNK (the photographs of vAmigaTS Agnus/DDF/AGADDF agaddf1, 5, 7 and 12). Those of BPLCON1's delay
  and those after the last are colour 0 of the playfield, BPLAM applied (cart/vecs.c pf_blank). Sprites show from the same place
  on, as Denise opens them with the line's first write of BPL1DAT (Minimig rtl/denise.v 117-123 display_ena; WinUAE
  drawing.cpp sprites_hidden). Before, the window was narrowed by the delay: with DDFSTRT $38 and scroll 15 (Cannon
  Fodder in play, DIW $3081/$10C1, BPLCON1 $00FF) 15 pixels were cut off at the left, and a third of the 48-pixel side panel of
  sprites 2-7 at H $80, $90 and $A0 with them, and a scroll moved the window instead of the pixels. A window wider than the
  screen, or open to the line's end, is shown whole too: colour 0 of the playfield and sprites behind the fetch, as far as the
  screen has room. Its place and scale go by the fetched part (whole words of delay and the wait for the fetch grid kept at its right), so that
  a scroll does not move the picture; what lies behind that and right of the screen is not made. Under a variable beam, and without the module,
  the window ends with the fetched part. On a screen of 640 pixels or more every lores window is doubled, one wider than half the screen cropped evenly, as hires
  overscan is (games batches 2 and 3); before, Project-X (334 pixels) and Agony's title (343) stood 1:1 on half the screen. Lines with blank pixels are
  reused by Scrolling in place only. Check: test windows ("scrolled window", "overscan window").
- Display window edges (chips/chips.c dw_scan): a flip-flop, set where the horizontal counter, 2 to 455 lores pixels on a line, equals
  the start, cleared where it equals the stop, the start first at one place, and left as it is at a line's end (Minimig rtl/denise.v
  307-318, WinUAE drawing.cpp do_hstrt_aga, do_hstop_aga). A stop at or below the start, or past 455, is not met after the start: the
  window runs to the line's end and on the next line from 2 up to the stop (past 455: the whole line), the vertical window's first line
  included. A start of 0, 1 or past 455 opens nothing, but on OCS: Denise's counter is not set back on the first lines of a frame there and meets
  each value, so that DIWSTRT $2801 with DIWSTOP $30FF is open from line to line (Minimig rtl/agnus.v 512; vAmigaTS Agnus/DIW/OLDDIW diw10).
  DIWSTRT, DIWSTOP and DIWHIGH count from the colour clock behind their move's (`ev_clk`; vAmigaTS Denise/DIW/DIWH minmax3).
  dw_scan follows the flip-flop through the lines of a scanned frame and notes each window that differs from that of the line before
  (dw_run, 640 at most); vecs_render lays a line out by it. A closed part is colour 0 without sprites; a line with more than one is drawn by rg_draw. Cost: 0.08 ms
  a scanned frame of 300 moves. Without the module a line has its own registers' window, open to its end. A screen wider than its display
  gets such a stop: Intuition's DIWSTOP past $1FF, its H8 cleared by DIWHIGH (HWProbe SPEED's scrolling screens:
  DIWSTRT $2C81, DIWSTOP $390A, DIWHIGH $0100). The " diw " of the "[vecs] frame" line also shows DIWHIGH's cell, the
  "[vecs] aga line" DIWSTRT/DIWSTOP of the first shown line.
- DIWHIGH counts from its write until the next write of DIWSTRT or DIWSTOP, either of them, the CPU's as the list's and over
  the end of the frame: "If this register is written last in a sequence of setting the display window, it sets direct start &
  stop positions" (AA p. 22). Bit 15 of its cell, which the register has no use for, says that it counts (cart/vecs.h
  DIWH_ON; cart/chip.c custom_write; without ECS the cell stays 0). A write to either of the two by the CPU therefore traps.
- MOVE16 lines (boot/move16.h m16_copy, m16_lines, m16_fill): the renderer's rows of a line shown on
  more than one row (row_put: the line's pixels are made at the offset in their buffer that the first row's
  destination has in its 16-byte line), its row moves for scrolling, its row fills (fill_rows) and rtg_shadow's
  page copies go by MOVE16 when source and destination lie a multiple of 16 bytes apart and the run is 48 bytes or
  more; the bytes before the first whole line and after the last go as bytes and longs, with a NOP before the first
  MOVE16 (as Apple's BlockMove68040). MOVE16 allocates no cache line and invalidates a hit on write (M68040 UM
  4.3.3), so no push goes with it; its limits (NXP MC68040DE_D items 4, 5, 12; UM 3.2.1) are in move16.h. On the
  DAFB II a line write is a burst (11 clocks for 16 bytes against 20); the gain is to be measured on the Quadra. The
  frame buffer of a card (a slot space, $90000000 up but for the built-in video's $F9) gets none: how a card answers a line
  transfer is not known (move16.h m16_fb, as Mac.card's line_ok). The
  diagnostic cell D_MOVE16 (RTGINFO[16], $00F7F140, set to 0 at each start) not 0 turns it off for the renderer,
  rtg_shadow and Mac.card at their next call (HWProbe SPEED measures both).
- At every exec cold start after a reset the extension quiets the VIAs and turns the SCC's interrupts off (WR9
  master enable, WR1 of both channels) before exec lowers the IPL: exec's own level 4 handler cannot clear an SCC
  interrupt that Paula's serial port or serial.device left on.
- Amiga interrupt level n: while the Amiga table holds exec's handler at $60 + 4n, the interrupt goes
  through exec's IntVects under Kickstart; under the AROS ROM, whose level handlers clear INTREQ themselves
  (its server chains do not), its level handler is entered as a program's (vecs.c disp_set); when a
  program put its own handler there, that handler is entered as the
  CPU enters an autovector (format 0 frame, vector offset $60 + 4n, the SR of the interrupted code
  stacked, the level's IPL; EXTER at IPL 5 so the VIA1 tick can nest, except a program's own level 6
  handler that has the machine, entered at IPL 6 as on an Amiga: the stack note below). A handler entered through IntVects
  returns to cart.S .Lexit: an interrupt it raised itself by writing INTREQ (chip.c irq_soft: a bit INTREQR showed
  clear), enabled and above the interrupted code's IPL, is dispatched then, as the CPU takes it at the RTE, and only
  then follows exec's ExitIntr. graphics' blitter interrupt raises the end of a blit queue's node so; dispatched at the
  next tick instead, it came after the task's WaitBlit had returned and the node's memory was given back (a jump through
  old memory). The end of a program's own handler (its RTE is its own) is not seen: what waits behind it, or was raised in it,
  comes by VIA2 ("An interrupt that waits behind a handler" below).
- Writes into vbr_tab (a program that reads VBR with MOVEC and writes, for example, $6C(VBR)): the page is
  write protected; each long written goes into the same slot of the Amiga table and vbr_tab keeps its
  value. Writing back a value read from vbr_tab restores the handler the Amiga table had at start.
  The slot itself holds that value all the time, so writing it back changes no cell: chip.c vbr_took goes by the words
  that the access wrote for certain (a MOVE, a MOVEM's registers, a MOVE16 line, a pending write-back), and restores
  the handler in a slot that got a value of a program's own this way before (vbr_prog). A slot that a program only
  saved and wrote back, with the whole table for instance, keeps the handler that the Amiga table holds now, which
  another program may have written there itself.
- A program that moves VBR (MOVEC to VBR, M68040 UM 8.1) to page 0 or to a table of its own: its MOVEC is rerouted ("Rerouted
  instructions" below), the CPU stays on vbr_tab, and the program's table is the Amiga table from then on, whatever it holds at $78 or
  any other slot; slots of it that hold the cartridge's values get the previous Amiga table's handlers.
- A handler that calls the one before it: a program that read an error vector from vbr_tab holds the address of exc_hook.
  68040.library passes a Line-F word that it does not emulate on to it (a program that looks for a 68080 runs one behind a
  tc_TrapCode of its own); taken for a new exception, it went back to 68040.library, without end (Kobo Deluxe). So from the
  adoption, or the program's write into the slot, on the CPU enters exc_hook2, and an entry at exc_hook goes to the handler
  that the Amiga table had until then (vbr.c chained, vbr_chain; one such program a slot). Check: test cpu.
- The cartridge's slots in page 0 (access fault, trace, the Mac interrupt levels) hold its handlers too, so that the Mac's interrupts
  reach it on a VBR 0 set by a MOVEC that was not found. A long a program writes into such a slot becomes the Amiga table's value of
  the slot; writing the cartridge's own value back changes nothing (WHDLoad swaps low chip memory between the operating system and
  the installed program and writes back what it read). Other cells of page 0 take writes as they come (but for memory.md "Protected pages").
- A vector changed in place: a program may add to a vector instead of writing it (Naughty Ones' replayer adds 48 to its
  level 6 vector and takes them off again), and what it reads there, in page 0 or in vbr_tab, can be the cartridge's
  handler. A value in the cartridge's range is therefore the handler the program had in the slot and the same
  difference (vbr.c vbr_own). A vector copied from another slot is told from it by the handler the slot had: while that
  is the ROM's, another slot's handler leads to that slot (its stub); once it is the program's, the value is a
  difference, since the cartridge's handlers lie tens of bytes apart as a program's own do.
- A handler that goes on to the vector it read: a program that saves a level's vector from page 0, puts its own handler there
  and jumps to the saved one from it (Legends' keyboard handler at level 2) has saved an entry of the cartridge's for the
  Mac's interrupts. Its frame tells it there from an interrupt of the Mac's: the vector offset in a frame made for a program's
  handler is odd (vecs.c disp_set), one the CPU writes never is, and RTE does not look at it (M68040 User's Manual 8.4.1). A
  marked frame goes to the handler the ROM had in the slot (cart.S .Lchain; levels 1 to 6). Without it the entry counted as an
  interrupt of the Mac's, the request stayed pending and the level came back at every tick. Under WHDLoad no frame is marked:
  its handler finds the program's by the offset, and it writes all the vectors of page 0 itself.
- Rerouted instructions (vbr.c vbr_search, vbr_movec). No 68040 traps a MOVEC in supervisor mode, so a program's are changed
  before they run: the control register's number becomes one the 68040 does not have, and the instruction is an illegal one (UM 8.2.4:
  "a MOVEC instruction with an undefined register specification field in the first extension word"), which vecs.c exc_report has vbr_movec carry out.
  No file is changed.

  | Instruction | Rerouted number | What it does |
  |---|---|---|
  | MOVEC VBR | $FFF | the program's table becomes the Amiga table; read back as set |
  | MOVEC TC, ITT0, ITT1, DTT0, DTT1 | $FF3-$FF7 | the value is kept and read back; the cartridge's tables stay |
  | MOVEC URP, SRP | $FFC, $FFD | the same |
  | RESET with JMP (A0) behind it in one long | $FFA (MOVEC A0) | the restart code of the Hardware Reference Manual: goaway, as a jump to the ROM's start |

  A MOVEC of the MMU's registers with "MMUK" before it stays ("A task's own exceptions").
  Before a program's first write the MMU registers read as the CPU's own. MMUSR, CACR and the stack pointers are not touched.
- Where they are looked for: 96 KB on each side of an address of the program's code, once for each address and program start, at
  most 8 addresses. The addresses: where a program goes on in supervisor mode through exec's Supervisor or SuperState (its code is
  unpacked and in place by then; a short routine that ends with RTE and writes none of these registers is not searched around); its first
  write into page 0 (boot blocks that enter supervisor mode by a vector); the code that a tick interrupts when it finds VBR moved.
  Left out is the port's own exec memory, whatever lies in it (sav.c own: every module of the boot disk from before its code is copied until it is
  freed, the renderer's tables, what a module takes for itself; vecs.c vecs_prog_ram), as for a Line-A site and the search for a c2p routine. A page that a
  module shares with a program is searched for the program's part. Drivers on the disk have "MMUK" before such a MOVEC (net/macether.c).
  Searched are pages of a program's RAM only (chip, fast and extension RAM, vecs.c vecs_exec_ram): the block's read-only view
  (memmap.h MMX_VIEW) holds the cartridge's own MOVEC to VBR, and WHDLoad loaded at the top of the fast RAM lies within 96 KB of it
  (Alien Breed 3D: a write fault there).
- Data must not change: a pair of words that looks like such a MOVEC counts only with a privileged instruction or an RTS or RTE near it
  (128 bytes for VBR, 32 for the MMU's), and the MMU's only when a write to one of them is in the range. Random data gives a hit in
  about one search of 10,000 (computed; 7 in 10,000 for the word pair alone).
- Page 0 is a program's memory: its first write there, a vector or not, makes the page writable (chip.c low_open; a write over ExecBase or a vector
  that is none is dropped while the system runs: memory.md "Protected pages"), and so does an
  instruction in the searched range that loads SP with an address in it; a supervisor stack can then lie in it (a boot block's at $400; on a
  write protected page the exception frame is a second fault while the first is taken, and the 68040 halts: UM 7.6.3). The guarded cells
  hold the cartridge's handlers until the program writes them. The start of the next program (dos RunCommand, exec AddTask) protects the page
  again (vbr.c low_start), so that its first write is seen too. The ROM's writes below $400 leave the page as it is.
- A takeover (vbr.c virt_on): the program has the machine. It begins with VBR 0, or with a table of the program's own from the moment
  one of its interrupt levels has another handler than the system's table. It ends when the program puts back the VBR it had read, or
  when the next command starts. A library that moves VBR to a copy of the table (68040.library) begins none.
- Cache modes in a takeover (chip.c mmu_modes): a page of chip RAM that the program's own tables (URP, TC with E set) make noncachable is so
  in the cartridge's too, at the write of TC and at the tick that finds the program's descriptor of page $1000 changed; the end brings the mode of
  the setting back. WHDLoad's tables make the installed program's memory noncachable and leave the caches on, so that code the
  program writes there runs with no push. qemu has no caches: there only the descriptors were checked (Lemmings, chip RAM's first 256 KB:
  copyback before, noncachable in the takeover, copyback after the return).
- Not covered: a MOVEC decrypted or unpacked after the last of these moments, or more than 96 KB from each address: the program runs on
  its own table until the next tick, and stands if that table sends the Mac's level 6 elsewhere; supervisor mode entered by a TRAP or
  tc_TrapCode without a write into page 0 before; RESET alone, or with another jump behind it, resets the Mac's chips.
- Program records (bootmenu.md "Program records"): the
  takeover's start applies them; the
  record of its key goes into the cells then, and the values before it come back at its end. Under
  the OS a program's start and end are seen at exec AddTask and RemTask and dos RunCommand, patched with SetFunction
  (cart.S addtask_hook, remtask_hook, runcmd_hook; vbr.c rec_hook): the record without the Chip Set holds while
  the program runs.
- Hooks for programs that manage vectors themselves (cart/vecs.h): vbr_amiga (the Amiga table),
  vbr_adopt(table), vbr_ours(slot, value), vbr_get/vbr_put(slot), vbr_tab.
- The interrupt and exception handlers run their C code on a 16 KB stack of their own (cart.S ISTACKM); only the
  exception frame is on the interrupted one. A trapped custom-chip or CIA
  access puts its format 7 frame (60 bytes) there, where a 68000 stacks nothing: Turrican 3's sound
  mixer points sp at a volume table with its saved sp 148 bytes below, and its level 6 handler uses
  80 of them. A VIA1 tick or SCC interrupt taken before the first instruction of the access fault or
  trace handler (which raises the IPL to 7) dispatches nothing into the Amiga level (cart.S
  FIRSTINSN): the next tick does, so no Amiga handler runs on the interrupted stack under the fault
  frame. Such a tick still stacks its own 8-byte frame under the fault frame (M68040 UM 8.3, 8.4.6:
  no CPU mode keeps it off the active stack). Turrican 3's level 6 handler, entered at IPL 5, took
  that tick over its own fault frame and overran the mixer's 148 bytes (qemu "DOUBLE MMU FAULT" in 2
  of 8 runs). So a level 6 handler runs at IPL 6 (vecs.c disp_set), exec's and a program's, where the tick
  cannot nest: 20 of 20 runs reach the first level. A custom-page read moves the beam
  (beam_live), so a raster wait in such a handler ends, and at IPL 6 or 7 it also counts the CIA timers and TODs up to
  now and sets ICR and INTREQ as the tick would (vecs.c cia_live, on a T2 time base of their own), so a handler, or
  WHDLoad's kernel at IPL 7, that polls INTREQR for an underflow sees it. A read of the CIAs' own registers does so at any level (below).
  Such a read past the frame's end ends the frame as the tick does (vecs.c cus_late, frame_end): VERTB in INTREQR, LOF, the copper's
  rest and restart, the render due; the tick counts no part of it again. Battle Command waits for VERTB at IPL 7 (btst #5,$DFF01F): 200
  of 200 frames seen at IPL 7 and at IPL 6, before 0. The time of T2 is taken over there too, so the beam keeps its pace over any wait
  with a look at the chips every 76 ms: 200 frames in 3,138,384 VIA clocks (3,138,404 by the beam), before a jump at each wrap of T2 (84 ms). Code
  at IPL 6 or 7 that reads neither the custom page nor a CIA register from TALO on for 84 ms loses whole wraps of T2. The floppy
  drives move in cia_live too, a tick's time at once (cart/floppy/drive.c fd_tick), so a loader with every level masked
  that polls INTREQR for DSKBLK or DSKSYN sees them. A regular tick with no drive in use spends 49 of its some 945 instructions
  there, with the call 6 more than when the disk stood still but for its DMA and index (0.19 us of 258; counted in a qemu trace).
- The tick comes when an interrupt is due (cart/vecs.c ev_next, ev_set, ev_due). VIA1 timer 1 runs at a period of 202 clocks
  (258 us, 3,878 ticks a second); where a CIA timer's underflow, a TOD alarm, a copper move that sets an INTREQ bit or the
  vertical blank comes before the next one and INTENA (for a CIA its mask too) lets it through, the timer is set to that
  moment, no nearer than 50 us. The same for a blit's end, at the start of the blit and as near as 6 us (ev_blit: the next one needs
  another write). The time is worked out at a tick's end, when INTENA enables a source and after a write to a CIA.
  Such a tick counts the chips up to itself and dispatches; the sound, the disk, the keyboard and the counts of ticks keep to
  the regular ones. With the regular tick alone an interrupt came up to 4 lines late and a timer shorter than it gave one
  interrupt a tick: a CIA timer of 100 E-clocks 3,722 entries of its handler in 50 frames, now 6,726 (7,094 on an Amiga); a
  COPER handler ran 549 colour clocks after its line's start on average, now 138 (qemu, -icount). A regular tick costs
  23.7-24.5 us (HWProbe SPEED "Tick cost"; 21.8-21.9 before): the clock's sum and the two tests, for a regular tick and for
  an event near, are some 55 instructions more. An interrupt whose handler lasts longer than the time to the next one leaves
  the interrupted program some instructions: every third tick in a row that finds it at one place, each behind a tick that
  dispatched an interrupt, gives it 80 us, or the regular period (ev_due). Paula's channel interrupts are events of the same
  kind (cart/paula.c paula_next; next entry), and an interrupt due in a render has it left (next entry but one).
- Interrupts while a frame is drawn (cart/vecs.c "A render beside the program", rnd_go, rnd_park, rnd_co; cart/cart.S co_new, co_sw). The vertical blank
  "causes an interrupt at line 0" ([HRM] hard_7), whatever the display DMA fetches. A render runs as a coroutine on a part of the handlers' stack
  of its own. Ticks nest in it at IPL 3 and dispatch nothing; one that finds an interrupt due above the interrupted program's IPL, or a frame begun with
  another copper list, asks for the way out, taken before the render's next line. The tick the render was begun in ends there and
  dispatches as any other: the handler has the program's stack and frame, and may switch tasks or never return. A later tick goes on with
  the render: below level 3 with nothing due, after 8 lines all the same, and at level 3 or above after 320 lines. Before that the program has a tick's
  time behind each level 3 handler (l3_seen). Code that INTENA's master bit is off for (exec's Disable(), which timer.device calls at each GetSysTime) has up to
  32 lines to switch it on before a render is begun or gone on with (vecs.c vb_wait, DIS_MAX): no interrupt can be let in there. Drawn at once, one render after
  another found the code at the same instruction, and in ProTracker 3.15 and 3.61 a level 6 interrupt came up to 126 and 166 ms late, a tone 160 and 180 ms. A program that waits for a line, or polls INTREQR, has the render in parts ("A program that waits for a line").

  | Shared with the program's code meanwhile | Rule |
  |---|---|
  | registers, palette, sprites, the CPU's writes at their line | copies from the render's start; a later write counts for the next frame |
  | display registers as the copper leaves them | in the cells before the first way out (rnd_keep); a later write of the CPU stands |
  | copper list drawn | keeps its place; a list read meanwhile goes into the room of the other list kept (cl_rd, cl_pick); with a list over half the room, or without M bits, it makes no move until the render is through |
  | memory drawn from | a page written behind the look at it has its M bit set again; the next render draws its lines |
  | CLXDAT read | the lines drawn have this frame's hits, the others those of the frame drawn before (chips/chips.c cx_old) |
  | CIA timers | counted in the render while INTENA lets PORTS or EXTER through, else owed until its end (cia_count) |
  | per-line tables, save state, screen gone to a graphics card | exchanged after the render; a save, a load and such a screen end it, and the next one draws the frame whole |

  | Way out | Place |
  |---|---|
  | beginning | between two lines of the frame scan; none in a frame with the CPU's writes among the copper's moves |
  | picture | before each line |
  | none | copper list, signatures, rows moved by a scroll, end |

  Bit 6 of the diagnostic cell D_RND_BAND keeps a render to its end (A/B). The render counters (D_RENDERS, D_RND_ROWS, D_RND_CLK) count a render when it is through.

  Measured with a program of its own handlers (qemu, -icount shift=5, 640 x 480 in 8 bits, 500 frames of CIA-A's TOD, every frame drawn whole), without the chips' module:

  | Picture | Interrupt | Before | Now |
  |---|---|---|---|
  | hires, 4 planes | VERTB served | 258 | 501 |
  | | its line, mean | 126 | 1.5 |
  | hires, 4 planes, two lists in turn | COPER at line $90 served | 269 | 500 |
  | | lines late, mean | 108 | 1.4 |
  | hires HAM8 | VERTB served | 119 | 499 |
  | | COPER served | 117 | 499 |
  | hires HAM8, sound and a timer besides | AUD0 each 2.89 ms, 3,464 due | 269 | 3,464 |
  | | CIA-B timer A each 1.0 ms, 10,000 due | 909 | 9,983 |

  With the module (started from the Mac ROM) VERTB 187 before and 499 now with hires HAM8. The program's own loop ran 1.8 times as far beside hires pictures.
  A count of COPER at line $22, or of VERTB, seen by the main loop beside the hires picture drawn whole, of 400: more than 20 lines late 280 and 318 before, 0 now; 3 and 5 lines at most.
  In play (WHDLoad, the default settings): of 500 vertical blanks of Alien Breed 3D II 125 came while the one before still waited, now 0 to 2; Shadow of the
  Beast III was given 466 to 471 of 500, now 500. The ticks it loses, 20 % before and 19 % now, are WHDLoad's own stretches of 1 to 5 ms at IPL 7: they come in right behind
  its MOVE to SR that ends one.
  Cost (HWProbe SPEED, qemu -icount): a whole frame 0.8 to 1.4 % (hires, 16 colours: 47.29 to 47.72 ms), an unchanged one 1 to 12 us of 222 to 427,
  most of it in a tick that falls into it, a tick 0.8 us of 26.1. The time a render is left does not count as its own.
- An interrupt that waits behind a handler is taken at the handler's RTE, as on the chips (cart/vecs.c wait_for, wait_take). A tick or
  a trapped write dispatches only a bit whose level lies above the interrupted code's IPL. For the others a real interrupt is asked
  for: VIA2 interrupts at level 2 of the CPU, the flag of its timer 1 stands always (wait_init: free-running, so that a read of
  its counter takes the flag for 84 ms at the most), and its enable bit (IER $C0 on, $40 off) is the switch. It is set when an
  enabled INTREQ bit is left and a handler of level 2 or more is entered or goes on; the CPU takes the interrupt by itself when the
  IPL falls below 2, and macirq_hook dispatches what is due and sets the switch again when more is left. The program's stack, frame and
  SR stay as they are, and nothing is written while nothing waits. The same serves a program that lowers its IPL from 7 with a request open.
  Measured with a program of its own handlers (qemu, -icount, 200 frames; colour clocks from the RTE of a level 3 handler of
  12 lines to the entry of the next): level 2 253 on average, 856 at the most before, now 79 and 114; level 1 behind that 750 and 1,327,
  now 76 and 181 (one frame of 600 above 77: a tick was due too). A request made at IPL 7: 665 on average after the IPL's fall before,
  now 117, 143 of 199 within 77. A regular tick costs 0.46 us more for it (24.99 to 25.45). Over 10,000 and more of each level, all six at once: none lost, none doubled.
  The interrupted code gets on: at one place each bit is taken so once until a tick finds code below IPL 2 (wait_did),
  unless a write raised it. Limits: behind a level 1 handler, and over code that itself runs at IPL 2 or more (a level 3 handler in
  which a level 6 handler raises level 4), the tick dispatches as before. On a Mac whose VIA2 timer flag does not come the
  switch stays off, with a line in the log. That the flag raises level 2 on the real Quadra is unverified; if it does not, the tick dispatches.
- A program in STOP stands there until an interrupt of its own (cart/vecs.c "A program in STOP": stop_hold, stop_wake, stop_trace). M68000PM, STOP: it "stops the
  fetching and executing of instructions. A trace, interrupt, or reset exception causes the processor to resume instruction execution". The
  Mac's interrupts resume it too, 3,900 a second and more.
  - An interrupt of the Mac's that dispatches nothing puts the program back on its STOP: PC of the frame less 4 (cart.S .Lheld, for VIA1, the SCC and macirq_hook).
    The code is in STOP when a STOP lies before the PC and the frame's SR is the word it loads.
  - The frame of a handler entered over a STOP has the PC behind it, as on the chips, and T1 set. A tick at the handler's RTE, before the next instruction, so
    finds another SR than the STOP's, and the program goes on. The trace of that instruction takes T1 away (chip.c trace_c); an access fault, a Line-A site or
    another exception of it does so before (acc_fault_c, cart.S .Lal_tr, vbr_common, exc_report). A BRA behind the STOP is carried out in the frame, without a trace: exec's idle loop.
  - A loop that begins behind the STOP (a branch back to there within 64 words) is left to run on at a tick, as its first instruction cannot be told from the STOP's end.
  - Limits: T1 is seen by a handler that reads the SR in its frame, and by a MOVE from SR behind the STOP. A program with a trace vector of its own whose handler goes back to another
    place than the STOP's gets one trace.
  - Measured (qemu, -icount): a loop with a STOP, 100 passes in 2 vertical blanks before, now 100 in 100; 11 lengths of a handler at IPL 7, 0.1 to 20 ms, 250 to 400 passes each with
    a tick waiting at the RTE: none lost, none doubled.
- Paula's channels run on the machine's clock, not at the sound chip's pace (cart/paula.c). Each has the output sample it has come to
  (22254.5 Hz). A write to $0A0-$0DA, DMACON, ADKCON or a clear in INTREQ first brings the channel, and those that modulate it, to the
  sample at which it comes, then takes effect; a copper's move has the time of its line. A channel's interrupt is raised when its own
  clock says so, by the tick set to that moment; a read of INTREQR brings the channels up to it too. By DMA a channel takes two samples
  a line at most, so a period below 113.5 plays as 113.5 ([HRM] hard_5 "Limitations on Selection of Sampling Period"); a channel fed
  by the CPU modulates the next one as one by DMA does. The LED's low-pass filter works at every level that is heard, not at Maximum alone.
  A channel that ends holds its last sample, as the chip does, and fades in 92 ms.
- The way to the sound chip: a ring of 2048 stereo samples in exec memory, held at 256 (11.5 ms) by the length of an output sample,
  which moves by 0.16 % at most (3 cents). The mixer takes from it what the chip asks for. A chip that asks for more than has been
  made (qemu's does for seconds after the first sound, when its sound output is behind) waits on its FIFO for up to 8 ms
  (paula_short). What a tick held off for up to 76 ms has to make up for finds room in the ring; at 512 samples a blit of 12 ms cut the
  sound off for tenths of a second.
  Measured in qemu with -icount (before: writes and interrupts at the edges of blocks of 2.2 ms):

  | Case | Now | Before |
  |---|---|---|
  | volume written by the copper on every second line, 15,600 writes in 100 frames | its tone of 500 Hz with 99 % of the power | no tone |
  | 200 frames of buffers of 1.0026 ms (3,996) and of 0.5013 ms (7,992) | 3,996 and 7,755 interrupts | 1,793 and 1,810 |
  | loop of 1,024 words at period 60 for 400 frames (122 at 113.5) | 122 interrupts | 231 |
  | words of 1 ms in AUD0DAT on channel 1's volume | tone of 500 Hz | silence |
  | tone of 8 kHz, the LED on against off | 21 % at Minimum, 17 % at Standard, 23 % at Maximum | 100 %, 100 %, nothing left |
  | a sine by DMA in 345 pieces of 8 to 100 words from the interrupt | no step above 0.004 cycles (a word is 0.031), 0.17 % off the pitch | steps of up to 0.96 cycles |
  | sounds of 64 to 1,000 words, periods 124 to 428, volumes 64, 32, 7 | as long as demanded within 3 samples of 22254.5 Hz, silence between; a volume written before the DMA lets the held sample be heard until it starts | within 1 |
  | the same sounds beside a redraw a frame and blits of 12 ms | within 4 samples or 0.17 %; one of 4.5 ms plays twice where the program is held up for longer than that | the same |

  Words by hand for each of which an interrupt is taken come late below about 250 us a word in qemu (period 300: 7,900 of 11,842 in 100
  frames); each then plays once and the tone is lower. Time in qemu's instructions: four samples at once take 10.6 % of the processor at Minimum
  (8.6 before), 14.8 at Standard (14.5) and 16.4 at Maximum (17.8), the LED's filter 3.4 more; a tick without sound 25.0 us (24.2).
- timer.device's ReadEClock and GetSysTime (LVO -60 and -66) are led by SetFunction through cart.S clk_eclock and
  clk_systime (vecs.c clk_hook, as dos.library comes): the CIAs are counted up to now first (cia_now, by a Line-A word at
  any IPL; the tick leaves out what was counted), an interrupt due by that is taken, then the original reads its timer. The
  tick alone moves the count every 183 E-clocks (3,878 Hz), so two calls one after the other mostly gave the same
  time; WolfPac's frame limiter divides by the difference and ended at a divide by zero. No two calls give the same
  time now, as each reads the timer three times on an Amiga. The underflow is told with the count after 0, not at 0
  (tick_timer; so in Minimig's cia_timera.v): ReadEClock adds a period for a pending one, so told at 0 the time was 92 ms ahead
  there and the next one below it, by which WolfPac's divisor became 0 too. Test eclock.
- The end of a blit (cart/chip.c struct blt, blit_start, blit_look; cart/vecs.c EV_BLIT, blit_tick). The data are moved at once; BBUSY
  falls, BLIT comes and a copper's wait for the blitter ends when the chip would be through: 2 colour clocks a word with A, D or both, one more
  with B, one more with C and D both, 4 a pixel of a line ([HRM] hard_6 "Blitter Speed", table 6-2, a free bus; blit_cc). A read of
  DMACONR or INTREQR, at any level, compares with the clock (blit_rd), so a wait is no longer than the chip's, or than the move of
  the data where that takes more. The interrupt has an event of its own (above). The end is a state apart from the request:
  INTREQ $0040 written while a blit runs clears an older request, not the blit's own. A blit written with BLTEN or DMAEN off shows BBUSY
  and starts, with the registers of that moment, in the write of DMACON that has both on (blit_dma). One of them cleared amid a blit stops it:
  BBUSY stays, no BLIT comes, and the time left runs from the write that sets both again, the CPU's or the copper's. The data are there at the
  stop already, the rows of a long blit moved then. BBUSY of a stopped blit is inferred from "Blitter DMA enable" ([HRM] A, DMACON) and "This flag is set when a blit is in
  progress" ([HRM] hard_6 "Blitter Done Flag"). Measured: 100 x 64 words, 62 lines, stopped for 50: 118 lines with BLTEN, 121 with DMAEN (before 96, not stopped). Measured (qemu -icount, a throwaway program): BBUSY of
  1024 x 64 words from D alone 131,324 colour clocks (chip 131,072; before: never seen); the interrupt after A to D of 20 x 64 words
  2,778 on average (chip 2,560), after 20 x 1 words 363 (chip 40): the trap and the tick; a queue of 300 blits of 4 x 4 by interrupts
  1.6 to 2.1 frames (before 4.0).
  graphics.library waits for the blitter between two planes and before the next call, so its drawing on a native screen keeps the chip's
  pace now. Four planes, before and now, ms a call: SetRast of 640 x 256 3.2 and 23.3 (chip 23.1), Text of 64 characters 6.7 and 7.1, of
  one 0.96 and 1.03, BltBitMap of 32 x 32 1.99 and 2.09, RectFill of 64 x 64 2.24 and 2.28, a line of 300 pixels 2.97 and 3.02,
  ScrollRaster of 640 x 200 38.9 and 39.0. A wait is longer than the chip's where the move is, as before: 2,000 words of D alone with a
  modulo below 0 (blit_gen) 7,204 colour clocks for 4,000, a line of 500 pixels 4,088 for 2,000.
  Where the write itself took longer than the chip, the interrupt comes when the program has run on for the blit's time, at most 50 us. A
  tick that finds the program at the instruction after the write still puts it off (blt.hold, 4 times at most): Banshee sets the count
  its level 3 handler goes by in that instruction and waited for ever.
  Code below level 3 that reads DMACONR or INTREQR with an enabled BLIT due sees BBUSY set and BLIT clear once more, and the
  interrupt is taken right after the instruction (trace_c): a 68000 takes it before it comes to the read. SuperStardust's
  intro waits for BBUSY and sets up its next blit; BLIT came amid that, its handler's own blit left its control words
  behind, and the program's BLTSIZH filled downwards over the copper list and the vectors. So too for a BLIT left pending by a
  program's level 3 handler that serves VERTB, whose RTE the cartridge does not see.
- The rows of a long blit (cart/chip.c blit_long, blit_step, blit_park; cart/vecs.c blit_gaps; cart/cart.S co_new, co_sw, blt_al). On the
  chip the processor goes on beside the blitter; here the rows are the CPU's work, and a blit of more than 32 rows and 512 words, or
  of more than 2,048 words, lets interrupts in between them. The loop that moves them runs as a coroutine on a stack of its own and gives
  way after 1,024 words of a copy or a fill, 128 of another blit in longs, 32 of the general loop, one row at least: some 60 to 200 us.
  The write's trap has ended by then. blit_gaps, called where a trap's end asks for the interrupts that wait, opens the program's level
  for an instruction, so that the tick comes in; an Amiga interrupt due above that level goes to its handler as after any
  trapped write, on the program's stack, with the PC of a Line-A word in the cartridge in its frame (blt_al: eight, for the blits
  of several tasks): the handler's RTE leads to the next rows. The registers the blit started with are the loop's own; BLTxPT show
  their last values from the start.
  A handler, or another task, that writes BLTSIZE or reads DMACONR has the rows left moved first (blit_rest), and BBUSY falls at the
  blit's end, as on the chip; reads of INTREQR past that end move some at a time. A handler that never comes back (it leaves
  by another stack) leaves the rows to the ticks from the blit's end on (blit_tick), or to the next one who comes to the blitter.
  Measured (qemu -icount, a throwaway program), blits of 1,024 x 64 words before and now: a program's interrupts from a CIA-B timer of 1 ms that came
  in the write, the regular ticks lost in it, and the write's time without that timer:

  | Blit | Handlers | Ticks lost | Write, ms |
  |---|---|---|---|
  | D | 1, 4 | 11, 0 | 3.3, 3.7 |
  | A to D | 1, 5 | 15, 1 | 4.2, 4.6 |
  | A, B and C to D, in longs | 2, 49 | 126, 1 | 33.5, 37.2 |
  | A and B to D, general loop | 2, 111 | 282, 31 | 74.1, 83.0 |

  The longest time from one of these handlers to the next was 1.0 to 1.6 ms, 1.8 to 2.3 in an area fill. The write takes 11 to 14 % longer because the
  ticks that were lost are served in it (24 us each), and longer by the handlers' own time: with them the third blit takes 49 ms, on the chip
  74 (4 colour clocks a word), the fourth 113 for 55. HWProbe SPEED "Blitter cookie-cut, A, B and C to D" 501 -> 570 ns per word, "Blitter copy, A to D"
  80 -> 87, D only 60 -> 61; a blit that is not long costs 0.6 to 2.5 us more.
  Not as on the chip: no gap in a line (2.4 ms at most), in a blit the copper starts, in one written at IPL 6 or 7 or by an instruction
  whose access fault has more to complete than the write, nor within a row (64 words of the general loop take 283 us);
  the program's instructions behind the write have not run when these handlers come;
  a handler that reads the PC in its frame finds the cartridge's there.
- The CIAs' ICR shows every flag, bit 7 and the interrupt line only one the mask enables (vecs.c icr_out): XTreme Racing
  ends its music by taking timer A out of CIA-B's mask while the timer runs on. Test traps.
  A flag whose interrupt was taken raises PORTS or EXTER again only for code below that interrupt's level: Foundation's
  Waste's level 2 handler clears PORTS first and reads the ICR after; a tick between the two left PORTS set, and the
  interrupt came again when the program had put WHDLoad's own handler back.
- A program that polls INTREQR for VERTB sees it once a frame although the tick takes the interrupt first (vecs.c vb_poll):
  with VERTB enabled, or COPER alone, whose handler can start in the same tick and clear both (Foundation's Waste).
- Vectors no 68040 takes on a Mac (16-23, 64-255) and the FPU's (48-63) are zero in a program's page 0 once WHDLoad has
  put its own handler into all of them (vbr.c vbr_res_clear), as they are when WHDLoad moves the VBR: Brian the Lion's
  loader keeps its table there.
- Turrican 3's WHDLoad requester "Line 1111 Emulator at $4" is the game's own race: its main loop
  tests the per-frame routine pointer at $7BE2 ($AEA tst.l), loads it again two instructions later
  ($AF4 movea.l, $AF8 jsr (a0)), and its level 6 handler can change the intro state in between
  ($FD6 calls $BC2; state $C14 has no per-frame routine, $7BE2 0). The jump to 0 runs the ORI there
  and stops at the $F000 word at 4. Seen only with a gdb client stopping qemu at every interrupt
  taken before acc_fault's first instruction (3 of 97 runs, with and without the IPL 6 change), in
  none of 85 runs without it.
- Limits: a handler entered through a frame a program builds by hand for a 68000 (6 bytes, then RTE)
  fails on this CPU as on any 68010 or later; chaining to a value read from vbr_tab, from a handler
  installed through vbr_tab, loops.

### 3.1 monitor drivers

The monitor drivers of the Workbench 3.1 Storage disk (Storage/Monitors), copied to Devs/Monitors, work on the chip set
display. [V40] is the 3.1 source (v40_src); a driver's values are
those of [V40] workbench/monitors/<driver>.h, put into a MonitorSpec by addmonitor.c InitMonitor. The beam is the one
the console names ("[vecs] beam: ..."): TOTROWS + 1 lines of TOTCLKS + 1 colour clocks, BEAMCON0 $1B88 (Euro36 $1B80); the
rate is computed from them with the port's colour clock (cart/vecs.c beam_set), a field's for Super72.

| Driver | Mode | Display ID | Screen | Beam (lines x colour clocks) | Hz | On the Mac screen |
|---|---|---|---|---|---|---|
| Multiscan | Productivity | $39024 | 640 x 480 | 506 x 122 | 57.5 | 640 x 480, 1:1 |
| VGAOnly + Multiscan | Productivity | $39024 | 640 x 480 | 525 x 114 | 59.3 | 640 x 480, 1:1 |
| DblNTSC | High Res No Flicker | $99004 | 640 x 400 | 478 x 130 | 57.1 | 1:1, 40 rows of border above and below |
| DblNTSC | High Res (scan-doubled) | $99000 | 640 x 200 | 478 x 130 | 57.1 | each row twice: 400 rows, as above |
| DblNTSC | Low Res (scan-doubled) | $91000 | 320 x 200 | 478 x 130 | 57.1 | each pixel on 2 x 2: 640 x 400, as above |
| DblPAL | High Res No Flicker | $A9004 | 640 x 512 | 574 x 130 | 47.5 | 800 x 600: 1:1, centred; 640 x 480: scaled to 480 rows |
| Euro36 | 36Hz High Res | $79000 | 640 x 200 | 217 x 227 | 72.0 | each line on two rows: 400 rows, as DblNTSC |
| Euro72 | 72Hz Productivity | $69024 | 640 x 400 | 426 x 122 | 68.2 | 1:1, 40 rows of border above and below |
| Super72 | Super-High Res Laced | $89024 | 800 x 600 | 328 x 154 | 70.2 | 800 x 600: 1:1; 640 x 480: every second pixel, 400 wide, scaled to 480 rows |

- The AA totals: graphics sets GfxBase->Bugs BUG_ALICE_LHS_PROG when it finds a Lisa ([V40] kickstart/graphics/c/cpwrup.c
  618), and Multiscan, DblNTSC, DblPAL, Euro72 and Super72 then take 8 colour clocks a line more and fewer lines (AATOTCLKS,
  AATOTROWS, AAMINROW). Their pictures are whole with them. VGAOnly (vgaonly.c) only clears that bit; the
  Startup-Sequence runs it before the others, which then take their standard totals (Multiscan 525 x 114). Euro36 has one
  set of totals and leaves BEAMCON0 bit 3 out with BUG_ALICE_LHS.
- Pixel shape (vecs.c vecs_render, the line's output and the row mapping): the drivers lay their screens out in super-hires
  pixels (PIX_RES_X, 35 ns), so under a variable beam a hires pixel is shown on two Mac pixels and a lores one on four when
  that fits (Multiscan Low Res $39004, 320 wide, and Extra-Low Res $31004, 160 wide, on the 640 of Productivity). A
  line is shown on two rows when they fit and it is about twice as high as the shown pixels are wide: Euro36 (a hires pixel of
  22 x 44) and Super72 without interlace (17 x 40; 800 x 300 on 600 rows), worked out from the beam alone, as a 4:3
  monitor would show it: colour clocks a line x Mac pixels on four super-hires pixels x 5 >= lines x 7.
- PAL and NTSC are the beams of "The beam" above: PAL changes nothing on a PAL Agnus, NTSC ($19000) gives 263 lines; both
  pictures fill the Mac screen's height.
- Scan doubling (AGA FMODE; graphics sets it for these monitors: c/buildvp.c MakeAABplcon): BSCAN2 shows each row of a
  DOUBLESCAN mode on two lines (vecs.c "AGA": the modulos by line, not by plane). SSCAN2 comes with every mode of
  Multiscan, DblNTSC, DblPAL and Euro72 (MSF_DOUBLE_SPRITES): SPRxPOS bit 7 is then a sprite's doubling bit and H8 counts
  for none (sprite.c). Commodore's AA specification states both: p. 3 and 16 the modulus by the beam's and DIWSTRT's V0,
  shared by both playfields, p. 4 and 28 the sprite's DMA only on lines of SPRxPOS's V0, its SH10 (bit 7, H8 here) the
  enable and left out of Lisa's comparison, start and stop of one parity; the Alice (8374) specification p. 1 items 6 and 7
  the same in short. Read as H8 it put the pointer 256 lores pixels to the right, off the screen, and without BSCAN2 a
  doubled mode showed plane 1 from the wrong rows and no plane 2.
- The sprites' first line: a programmed vertical blank (BEAMCON0 VARVBEN) ends at VBSTOP, where the sprite DMA reads the
  first SPRxPOS/SPRxCTL (sprite.c vbe), not at line 25: Euro36's screen starts on line 16, Super72's on line 24, and a
  pointer at their top was lost.
- The A2024 (A2024:10Hz $41000, 15Hz $49000; 1024 x 1024 on PAL) stays on the PAL beam: its driver shows a panel of
  the screen per frame, 6 in turn at 10 Hz, 4 at 15 Hz, two pixels of two bits in the colour bits of each hires pixel, with
  a control line of one hires plane above ([V40] workbench/monitors/a2024driver.asm _A2024BuildColours, convert_to_hedley,
  _A2024vbasm), and the A2024 monitor puts them together. The port has no such part: the Mac screen shows the coded panels one
  after the other.

### The Mac display's own monitor driver

DEVS:Monitors/MacChipset (monitor/macchipset.c, `make macchipset`; `python3 -I monitor/install.py <hdf>` puts it on a volume,
with `--workbench WxH` the Workbench on its mode of that size; no image gets it by itself) adds modes of the Mac displays'
sizes to the display database, drawn by the chip set. It is built from the 3.1 sources' way ([V40] workbench/monitors
addmonitor.c, makeentry.c, monitorstuff.h, multiscan.h) with m68k-elf-gcc (../README.md "Build").

- The sizes: the running Mac mode's (RTGINFO[3] and [4], cart/vecs.c, when the driver runs in S:Startup-Sequence) and every
  size of p96/macmodes.h, Mac.card's table, that fits in it: 512 x 384, 640 x 480, 640 x 870, 800 x 600, 832 x 624,
  1024 x 768, 1152 x 870. A smaller one shows 1:1 in the middle of the Mac screen. Each size is a monitor with its own totals;
  where no extension runs nothing is added, nor a monitor whose name or number is there already.
- The modes of a size: 35 ns pixels, not interlaced, 8 planes on AGA, 2 on ECS ("MacChipset:640x480"), and the same with HAM
  ("MacChipset:640x480 HAM": HAM8; below AGA's 4x fetches not available, DI_AVAIL_NOCHIPS, OpenScreen gives OSERR_NOCHIPS, as
  both modes on OCS). Display IDs (macchipset.h MC_ID): $4D01 and up for the sizes in the table's order, $4D00 for a Mac
  display of another size, then $9024, with HAM $9824: 640 x 480 is $4D029024, 1152 x 870 $4D079024. A Picasso96 mode of the
  Mac's size is faster ("Mac:640x480"): these are for programs that need the chip set.
- The totals: TOTCLKS = the first fetch's end ($28 with BUG_ALICE_LHS_PROG, $20 on AGA after VGAOnly, $1D on ECS) + the width
  (640 at least) counted up to the next 64 pixels / 8 + 1; TOTROWS = 25 + the height (Multiscan's first row). At 640 x 480 they
  are Multiscan's own (121, 505). A fetch cycle brings 64 pixels at 35 ns ([V40] kickstart/graphics/c/buildvp.c
  CalcDataFetch), and one that would end past the line is cut off: with 800 counted as 800 DDFSTOP would lose the cycle that
  scrolling needs. In the 25 rows above the display the copper writes 256 colours in two halves and the plane pointers: with
  the 106 colour clocks a line that 512 pixels need, the display came up a row late. HTOTAL has 8 bits, VTOTAL 11: 1152 x 870
  needs 185 and 895.
- VERTB: where the totals at the Amiga's colour clock give a lower rate than the Mac display of that size has (p96/macmodes.h),
  the beam's time unit is scaled to the Mac display's rate (macchipset.c line_time). The MonitorSpec's BeamCon0 has bit 15 set,
  which [HRM] hard_c leaves without a use, and its hsync start is the line's time in VIA clocks x 256; graphics writes them into
  BEAMCON0 and HSSTRT (loadview.c, misc.asm _vbasm), and beam_set takes HSSTRT as the line's time while bit 15 and VARBEAMEN
  are set. All that counts lines or colour clocks follows: VERTB, VPOSR and VHPOSR, the copper, CIA-B TOD. The CIA timers, CIA-A
  TOD and Paula keep their time, and every other beam, Multiscan's with the same totals too, is as before. The
  renderer's wait after VERTB (render_line) keeps the time it has at the Amiga's colour clock, so that programs run as long
  between two long renders: counted in the shorter lines, montest's pattern took 75 s to draw at 1152 x 870 instead of 56.
  Measured over 3 s of E-clock in qemu -icount, as computed within 1 %:

| Size | Chip set | Beam (lines x colour clocks) | Own rate Hz | Mac display Hz | VERTB Hz |
|---|---|---|---|---|---|
| 512 x 384 | AGA | 410 x 122 | 70.9 | 60.15 | 70.91 (computed) |
| 640 x 480 | AGA | 506 x 122 | 57.5 | 66.67 | 66.67 |
| 640 x 480 | ECS | 506 x 111 | 63.2 | 66.67 | 66.68 |
| 640 x 870 | AGA | 896 x 122 | 32.4 | 75.00 | 75.00 |
| 800 x 600 | AGA | 626 x 146 | 38.8 | 60.32 | 60.32 |
| 832 x 624 | AGA | 650 x 146 | 37.4 | 74.55 | 74.56 |
| 1024 x 768 | AGA | 794 x 170 | 26.3 | 74.93 | 74.95 |
| 1152 x 870 | AGA | 896 x 186 | 21.3 | 75.06 | 75.08 |

- Graphics takes such totals as they are: MakeVPort's result is 0 at every size, DDFSTRT/DDFSTOP $20/$70 at 640, $20/$88 at 800 and
  $20/$B0 at 1152, DIWSTRT to DIWSTOP the width and the height (the stops' high bits in DIWHIGH), and the Mac screen shows
  the screen 1:1.
- A full frame of 1152 x 870 takes the renderer many frames of the beam (370 ms with 256 colours, 645 ms with HAM8 in qemu
  -icount; tests/ref/40.063/speed.txt): programs that redraw the whole screen are slow there. While such renders follow each other the
  virtual CIAs owe counts (cart/vecs.c cia_owed) and pay them back after, so the E-clock stands back and then runs
  fast, at either time unit. CIA-A's TOD counts the counts paid (cia_count), so it keeps step with the timers.
  The ticks between two accesses of a program to a timer or a TOD pay 8,192 counts (11.5 ms) together ("The CIAs' registers", polled timers).

### Line-A sites

A custom-register write can be made a Line-A site (cart/cart.S aline_hook, cart/vbr.c
aline_site): the opcode word of "move.w/move.l Dn/An/#imm/d16(As),d16(Am)" or "move.w/move.l Dn/An/#imm/d16(As),abs.l"
becomes an A-line word $A000-$A7FF (bits 2-0 Am, 6-3 the source register, D0-D7 0-7 and A0-A7 8-15, 7 an immediate
source, 8 long, 9 abs.l, 10 a d16(As) source with As in bits 5-3; bit 11 0, the other values free for other
forms). Its extension words stay (a d16(As) source's before the destination's), so the instruction keeps its
length and one word of the program changes. The CPU then takes an A-line exception (a format 0 frame, 8 bytes on
the program's stack) instead of the write trap's access fault (format 7, 60 bytes) and trace.

- The handler (vector 10, IPL 7 from its first instruction, its registers on istack: ISTACKM slot al_sp) looks the
  stacked PC up in the site set and checks that the word there is the entry's (a PC in the Kickstart image needs no
  entry: an A-line word $A000-$A7FF there is one of Kickstart's sites, above); it takes the operands from the
  program's registers (a7: USP, or the sp before the frame), a d16(As) source from memory (read in supervisor mode;
  from user mode with 24-bit addressing at the low 24 bits), the immediate and the address from the extension
  words, steps the PC past them and sets N and Z of the stacked SR as the MOVE does (V and C clear, X kept). A
  plain register (chip.c cus_plain) is written through the cells' alias $DFE000, a register with side effects
  or of the display through cart.S cpu_write (a long as two words), any other address (an address register that does not hold $DFF000)
  as the trap completes a write-back (chip.c aline_wb: CIA pages, page 0, the vector table, empty pages by their
  rules, RAM plainly; from user mode with 24-bit addressing the low 24 bits). An A-line word that is no site goes on
  to exc_hook as it came, at its IPL: reported while exec's handler is in the Amiga table, then that table's
  handler.
- The site set: 256 entries {PC, A-line word << 16 | the original opcode word} in vbr_tab's page behind the 256
  slots (cart/vecs.h AL_SET; write protected like the slots), at (PC >> 1 ^ PC >> 9) & 255 or the next free entry
  after it; emptied at every cold start (vbr_init). exec's handlers at start (vbr_exec_tab) are in the last 1 KB of
  that page.
- aline_site(pc, on), supervisor mode, through the diagnostic table (diag.h D_FN_ALINE): on 1 makes the write at
  pc a site, 0 puts the original word back; refused for another form, for an address outside the RAM a program
  owns (Kickstart's sites are made without it, above), for an opcode word that is the last word of a page (an A-line word there is not
  taken at once when the next page is not resident: M68040 UM 3.5) and with the
  set full. Both caches are pushed after a change. D_ALINE_N counts the writes carried out (Kickstart's too),
  D_ALINE_SITES the sites in the set.
- On a VBR 0 that no search has found ("Rerouted instructions"), until the next tick, the CPU takes the A-line exception through page 0: its slot $28 is guarded like the trap's slots
  (cart/vbr.c vbr_guard_low), and a program's handler written there is the one an A-line word that is no site goes
  to.
- Cost in qemu (-icount, HWProbe SPEED, 2026-12-08): a BLTAFWM word write as a site 2.68 us against 16.6 us
  trapped, an INTREQ write (custom_write) 4.72 us against 17.2 us for a trapped INTENA write; the bare A-line
  exception with RTE 95 ns (since the MOVEC to VBR is rerouted the item measures the way to a handler in the program's own table, 8.4 us).
  With the Kickstart range check and the d16(As) form, a program's site costs
  four instructions more (2.82 and 4.85 us); a Kickstart site skips the set. The figures of a real 68040
  are to be measured.

### A task's own exceptions

A program may mark its code for the cartridge with a long; without the mark nothing changes. Both marks are for a program that runs another system's code
in a task (../macprog).

| Mark | Place | Effect |
|---|---|---|
| "TRAP" ($54524150) | the long before the task's tc_TrapCode | every exception of the task in user mode goes to exec's handler, and so to tc_TrapCode: no instruction is carried out for a 68000 program, no address without memory is answered, no report is written. Not for a PC in $F00000-$FFFFFF: Kickstart's sites and the cartridge |
| "MMUK" ($4D4D554B) | in the 96 bytes before a MOVEC of URP, SRP, TC, ITT0, ITT1, DTT0, DTT1 | the instruction is not rerouted ("Rerouted instructions"). The program leaves supervisor mode and every other task the cartridge's tables: it changes them in tc_Launch and tc_Switch |

- Vectors 4, 8 and 10 (illegal instruction, privilege violation, A-line word) come thousands of times a second in such a task. vecs.c exc_report finds the mark at the first
  exception (own_take), and vbr.c own_on puts own_ill, own_priv and own_aline (cart.S OWNTASK) into the three slots. They compare ExecBase, ThisTask and tc_TrapCode with the
  values kept and go to exec's handler. The first such exception of another task puts the usual entries back (own_off).
- Cost without such a task (qemu -icount, HWProbe SPEED, 2026-12-29): Line-A sites, trapped writes and the tick as before; an A-line word that is no site, with
  a program's own handler, 7.26 us against 7.10 us. The same figures were measured beside a running task of this kind.

### c2p shortcut

A program's chunky-to-planar routine can be made a site of its own (cart/vecs.c
c2p_site, c2p_call, c2p_at; diag.h struct dx_c2p): its first word becomes the A-line word $A800 (bit 11 of the
Line-A forms above), so a call of the routine lands in the extension instead of converting.

- c2p_site(pc, t), supervisor mode, through the diagnostic table (diag.h D_FN_C2P): t is a table in the program's
  memory, kept until it is taken back with t = 0 (which puts the routine's word back): the registers that hold the
  chunky buffer and the planes at the routine's entry (the planes as the first plane and the bytes from plane to
  plane, or as the address of 8 plane pointers, struct BitMap's Planes), the planes (1-8), the width in pixels (a
  multiple of 32), rows, chunky and plane bytes from row to row, and 1 to 4 records, each with a buffer of
  width x rows bytes (16-byte aligned) of the program's. One table at a time; refused for a depth or record count
  out of range, and as aline_site refuses (the word the last of a page, outside a program's RAM, the set full).
- A call (cart.S aline_hook, then vecs.c c2p_call): the record whose first plane is the one given (else the record
  with the oldest copy) takes the planes and a copy of the chunky buffer, row by row (MOVE16 lines when buffer and
  record lie a multiple of 16 bytes apart, move16.h), at the IPL the program ran at; the copy is numbered. Then the
  routine's RTS: the return address popped from the program's stack (USP, or the supervisor stack under the frame,
  which moves up by its 4 bytes), every register as at the entry. The planes are not written.
- The test for the form is made for a site from the set only (a program's); Kickstart's sites skip it. A program's
  write site pays its two instructions: "BLTAFWM word write, Line-A" 2830 -> 2893 ns (qemu -icount, 2026-12-11).
- The renderer (vecs_render): a line whose plane pointers lie in one record's planes at one offset, at or past the
  record's first byte and inside its rows and width, takes its pixels from that record's copy instead of converting
  the planes (c2p_line), the fetch past the copy's width from the planes; such a line is drawn when its record holds
  a copy newer than the one the renderer last drew (each drawn frame marks the copies drawn), else as any line (a
  changed display setup draws it whole, from the copy). Not from the copy: a line whose odd and even planes are fetched apart (dual playfield scrolling); it shows
  the planes. An interlaced
  picture's lines with a copy are drawn in every frame: the mark is one for both fields.
- What the planes do not get: a program that draws into the planes after the routine (a status panel over the
  view), reads them back, or blits from them gets what the planes held before. Such a program is not for this
  shortcut. Nor does a change of the program's own to another routine reach the screen while the last copies' planes are
  shown (Alien Breed 3D II's keys F6 and F10). A line that starts left of a record's first byte (a view inside a wider screen) takes the copy's row for
  the pixels from that byte on and converts the planes on either side.
- A table with a context (cbase, diag.h DX_C2P_PC: the entry's address, else a register) reads the call's values
  from the program's memory at the call: the chunky buffer, the width, rows and plane offset of this copy (at most
  the table's), and a mode byte: a call is taken when its bits under cmask equal cval, and its bits under cxm and
  cym double the chunky pixels across and the rows down. A call not taken (the mode, a copy larger than the table's
  or a width not a multiple of 16) goes on at tramp: the routine's first instructions, displaced by the site, and a
  jump to the rest; it counts in skipped.
- A program record (docs/bootmenu.md "Program records", C2P=) gives the routine by its first bytes. From the
  takeover the tick looks for them around the interrupted PC (vecs.c c2p_seek: 32 KB a tick, the PC's block and two
  on each side, each again after 2 s) and places the site at the first match while the program has the machine; the return
  takes it back. Breathless AGA (2026-12-17, qemu, arm64 host, 60 s of play with -icount shift=5, guest time by
  frames_c): 4.9 game frames/s through its c2p and 10 blits, 10.1 with the shortcut (every call taken); renderer
  60.9 ms per render (2037 renders, 960 game frames) against 83.5 ms (1579 renders, one per game frame), 129 against
  83.5 ms per game frame. Gloom AGA has no c2p: its 3D view is copper chunky (a copper list of colour moves per
  line), as Alien Breed 3D's.
- HWProbe SPEED (bench/hwprobe/speed.c rnd_c2p) measures it on the lores 256-colour screen with a merge c2p of its
  own, and checks that the Mac screen shows the shortcut's pictures (docs/diagnostics.md "Speed set").

### Chip set CD32

Akiko at $B80000-$B8003F, for every program, under AmigaOS and after a takeover: with the chip set AGA on a Mac that has a
CD-ROM drive, so that a CD32 program finds it on the default settings, and with the chip set CD32 (the choice beside OCS, ECS and
AGA in the Hardware Options and in a program record's Chip Set), which is AGA with Akiko whether there is a drive or not. Else, and
with OCS, ECS and Chunky, the module is not loaded and the page reads as one with nothing behind it.

A program that does not touch the page pays nothing for it: acc_fault has no instruction for Akiko. The module stands behind the
handler, at the vector its unclaimed faults go to (cart.S acc_orig, cd32/akiko.c ak_first); the first fault on the page puts a branch to
Akiko's test into acc_fault (cart.S ak_hook) and is taken again, and the branch stays until the next start or until the chip set
goes. Until then the cartridge calls the module neither from the VIA1 tick nor at a traced write: once the NVRAM's file is read it takes
its entry ak_acc back (cd32/akiko.c ak_tick), and the first access or the save key (cart/sav.c sav_take) sets it again. (Asked at
every tick it cost a program without Akiko 1,050 ns of a tick's 24,000 and 500 ns of a CIA write's 12,000, qemu.)

- Module cd32/akiko.c (out/akiko.mod, index BMOD_AKIKO of the boot disk's module table; cart/bootmenu/bm_stub.c
  cs_load), loaded in front of the drives module at a start with AGA and a CD-ROM drive (cart/scsi.c scsi_cd) or with the chip set
  CD32, or at the start of a program whose record names CD32 (cart/vbr.c rs_ak), and kept from then on: 22,080 bytes of fast RAM. Not loaded (an older boot disk): the console says so and
  the chip set is AGA without Akiko. The cartridge calls it through struct ak_ops (cd32/akiko.h): an access, the end of a traced
  instruction, the chip set coming or going (chip_live), the VIA1 tick, its state for the save states (sav.c, entry $40).
- An access. The page is invalid while the chip set is presented (chip.c pte_ak). MOVE.B/W/L between an Akiko register
  and a register, an immediate or RAM is carried out in the fault handler, with up to 32 MOVEs behind it that touch Akiko too:
  a conversion of 8 longs in and 8 out is one fault. Any other instruction runs once, traced, on the scratch page with
  the registers' values; what it wrote is replayed. A write that a real 68040 left in the fault frame's write-backs is
  taken from there (not yet run on a real one).
- Registers: WinUAE's model (akiko.cpp), checked against Minimig's (rtl/akiko.v, akiko_nvram.v): identification
  $C0CACAFE, INTREQ/INTENA, the subcode, command and reply rings with their compare registers, PBX and the sector slots, CONFIG,
  the byte-wide command port, the I2C lines, chunky to planar. One difference from WinUAE: an I2C START in the middle of a
  transfer (random read) begins with the device's address again, as a 24C08 does.
- Time is VIA timer 2's: every access and every tick does the scan line steps since the last one, so a program that
  polls with interrupts off sees the controller work.
- Interrupt: PORTS (INT2) from the tick while INTREQ & INTENA is not 0.
- The disc: the first CD-ROM drive, read with READ(10) straight on the 53C96 when no task has the bus (cart/scsi.c scsi_tick), one
  sector ahead of the program. TEST UNIT READY, READ CAPACITY and READ TOC at the program's first access to a CD register,
  then once a second while it uses them and reads nothing. A sector gets its sync, header and data; the EDC and ECC bytes are 0.
- Music from the disc's audio tracks, for Akiko and for cd.device (cd-hfs.md): cd32/cdda.h, one player each. The sectors are read as data
  (READ CD, 2352 bytes) into a ring (Akiko 16 sectors, one a tick; cd.device 64, 16 at once) and the mixer adds them to Paula's
  sound (cart/devices/audio.c mix; the player is found through the handoff page's CDDA_SLOT). A track at full scale is as loud as
  two of Paula's voices of a side at full volume (MAME's mixture). The position told to the program is the sector the mixer is at.
  Hardware Options, CD Audio: Automatic (Macintosh Sound) or CD-ROM Drive, which puts the drive's own PLAY AUDIO first, heard at its
  output only (HWINFO[17] bit 5). A way the drive refuses is followed by the other; when it refuses both, the play runs silent: position,
  subcode and end are counted. A pause ends up to 25 ms late, by what the sound chip's FIFO holds. A real drive's seek, and what the
  transfer costs on a real Mac, are not measured. Legends' music, 258 s in qemu, is its disc's track 2 (envelope and samples compared).
  The slot holds one hook (struct cdda_hook: magic, mix, under). under is 0 in a CD player's. Another program that adds sound to the
  mixer takes the slot with a hook whose under names a cell of its own: a CD player that finds it there registers in that cell
  (cdda_cell), and the hook in the slot calls the one in the cell first, then adds its own samples. It enters under Disable(), the
  slot's content into the cell and itself into the slot, and leaves the same way back; a player's store that was under way can take
  it out, so it looks at the slot from time to time and enters itself again. A CD player that is paused or at its end takes itself
  out when it is called (cdda_mix). The cartridge reads the slot, magic and mix only.
- NVRAM: 1 KB, the file "CD32 NVRAM" on the Mac's boot disk (mkimage.py; a block with 'AKNV', then the bytes), read
  at the first ticks and written a quarter of a second after the last change. Without a file it can use (a boot disk
  made before it, the file deleted, in more than one piece or not one of mkimage.py's; a boot disk that cannot be written, such as
  a CD) a program finds an empty NVRAM, saves into it and reads it back until the restart, and nothing is written to the disk.
  The user sees it in Hardware Options: with CD32 chosen, the line above the buttons reads "(CD32 saved games are lost at a
  restart: no file "CD32 NVRAM" on the boot disk)" (bootmenu.c NvramFile, the same conditions; a disk that cannot be
  written is found at the first save only); a development build's console says it too. A new boot disk has the file; the
  old one's saved games are kept by copying its file "CD32 NVRAM" over the new one's in Mac OS.
- A program with interrupts masked (IPL 6-7) gets no tick, which counts the CIAs; its reads of the CIA pages do (Last Ninja 3
  waits on CIA-B timer A between its polls of Akiko).
- Vectors: the CD32's VBR is 0. When a program at IPL 6-7 uses Akiko and has written $6C in page 0 while the system's table is
  elsewhere (68040.library's), page 0 becomes its table (vbr.c vbr_virtual), until $6C holds the ROM's again.
- `make AKLOG=<n> O=out/aklog`: the first n accesses to the CD registers on the console (PC, R or W with the
  size, offset, value). Every build but the release one logs the controller's commands ("[akiko] command", each byte as two
  nibbles).
- Tests akiko and cdda (bench/akitest, bench/cdtest).

### Chip set Chunky

The fifth choice (Hardware Options, a program record's Chip Set): AGA's chips and a chunky plane, a
picture of a byte or more a pixel from any RAM, fast RAM too, in front of the Amiga's. Only what a 68040 can serve: a program that
uses the 68080's own instructions does not run. With another chip set its registers read and write as on AGA, and
the module is not loaded.

- Module chunky/chunky.c (out/chunky.mod, index BMOD_CHUNKY), loaded and kept as Akiko's is (cart/bootmenu/bm_stub.c cs_load);
  without it the chip set is AGA. The cartridge calls it through struct sg_ops (chunky/chunky.h): a write from $DFF200 on (chip.c
  custom_write, and at the end of a traced instruction), a frame (vecs.c vecs_render), the chip set coming or going
  (chip_live), its state for the save states (sav.c, entry $48).
- Registers, compatible with those of Apollo's published documentation (named in chunky.c): BPLHMOD $DFF1E6, BPLHPT $DFF1EC and GFXMODE $DFF1F4, plain
  cells read once a frame and read back at $DFE1xx, the page's alias; the colours through $DFF388; the board number at
  $DFF3FC, $05, a compatibility value: programs take 1, 2 and 6 for a V2, whose GFXMODE has no resolution.
- GFXMODE: the 21 resolutions of its table and the formats 1 to 5 (8 bits with a palette, R5G6B5, 1R5G5B5, R8G8B8,
  A8R8G8B8). Another value shows no chunky plane. Not there: the YUV formats, GFXMODE's planar ones, picture in picture, the 16
  audio channels. A program that finds the board number and plays through those channels is silent.
- On the screen: in the middle, black around it. The resolutions listed as doubled are doubled where they fit; a larger one
  shows every second (third, ...) pixel and row. Up to an eighth of the rows is left out before that: 256 lines twice on 480.
- A row goes into the video RAM as it is where the formats agree: 8 bits on an 8-bit screen whose CLUT the cartridge
  loads (it then holds the program's palette), 1R5G5B5 on 16 bits, A8R8G8B8 on 24 and 32. Any other is converted, on 8 bits to
  RGB332, below that to greys.
- Drawn are the rows in pages written since the last frame, found by the M bits (chip.c mb_take, user MBU_CHUNKY), all
  of them after a change of address, modulo or mode.
- Cost (test chunky, qemu -icount, 8 bits): a 320x256 picture shown twice as large takes 6.9 ms a render when all of it was written,
  0.09 ms unchanged; the Amiga's own 32-colour lores picture takes 28.5 and 0.21 ms (tests/ref/40.068-A1200/speed.txt), after
  the program's conversion to planes.
- It covers an RTG screen that Picasso96 keeps in system RAM. An RTG screen in the video RAM itself stays in front, since the
  picture would destroy it.
- Test chunky (bench/chunkytest). qemu's Quadra 800 has no 16-bit screen, and the settings choose none below 8 bits: the rows for 16, 4
  and 1 bits were compared once, with a module that wrote them into the 8-bit video RAM (2026-12-23), and are in no
  test. Not yet run on a real Mac.

### Game ports

cart/adb.c ports_tick, at the regular tick (vecs.c), gives the lines of the sticks, the mouse and the parallel port; a write by the
Amiga acts on them at once (chip.c custom_write POTGO, vecs.c cia_write). HRM chapter 8 and appendix F.

- joy_bits[4]: what is held, by the stick's place: port 2, port 1, sticks 3 and 4 of the four-player adapter (devices.md). The game pad's
  place is HWINFO[17] bits 10-11, the second keys' joy2_port, bits 14-15.
- Parallel port: CIA-A PRB and CIA-B PRA bits 0-2 show the output register where the data direction is out, the pin where it is in: high, but
  for a line of the adapter that is held. A value written while the port is input is kept and appears when it is made output. CIA-B PRA bits
  3-5 are the serial port's (devices/serial.c).
- POTGO: a pin driven as output reads back in POTINP the level written, an input 1; a button or the pad's shift register pulls it low.
- Paddles: START sets POT0DAT and POT1DAT to 0; after eight lines POT0DAT counts one a line (by the VIA clock, at every tick), Y and X each
  up to the mouse's place, 0 to 255, and stays there until the next START.
- Port 1 has a stick from its first press until a mouse button is pressed: JOY0DAT then has the stick's directions in its bits 9, 8, 1 and 0
  and the mouse's counters in the others.
- Cost, HWProbe SPEED in qemu at 32 ns an instruction, two runs each: a tick 24.4 to 24.7 us, 0.5 to 0.8 us (2 to 3 %) of it for
  the port and paddle lines; a write to the parallel port's PRB or DDRB of CIA-A 14.3 us, 2.3 us of it for the pins.

### Game pad module

pad/pad.c (out/pad.mod, index BMOD_PAD of the boot disk's module table), loaded by cart/bootmenu/bm_stub.c dv_stub_init at each cold
start when HWINFO[22] names a pad (devices.md "Game pads (ADB)"), and kept in fast RAM, in no save state (own_add).
Not on the boot disk (an older one): the console says so and the pad does nothing. With no pad nothing is loaded, and the
driver polls as without the module.

- The hook: cart/adb.c pad_fn, called at the end of every ADB transaction with its log entry (adb_logit, IPL 6); the module's entry returns
  the function. It finds the cells it reads and writes in the diagnostic table (cart/diag.h D_ADB_REQ, D_JOY_ON, D_JOY_LAYOUT,
  D_JOY_BITS).
- The round: after the mouse's Talk R0 the module asks for the pad's through the one-shot request adb_req; a request that is already there
  (HWProbe ADB) goes first. The driver goes on with the keyboard (adb_idle_next) and leaves the bus idle until adb_tick asks the
  mouse again, PAD_WAIT ticks after the keyboard's Talk began, not the 100 without a pad. Without the pause the interrupts of the
  shift register would follow each other without end where a reply takes no time (qemu).
- joy_on: bit 0 the keyboard's layer, bit 1 a pad. The port answers with either; only bit 0 makes keys joystick keys and is toggled by
  Command-Control-J.

### The chips' module

Parts of the custom chips' emulation that the traps and ticks can do without stand outside the cartridge, whose 1 MB block has no room for
them: chips/chips.c (out/chips.mod, index BMOD_CHIPS of the boot disk's module table), with chips/chips.h between the two.

- Loaded at every cold start (cart/bootmenu/bm_stub.c dv_stub_init, after the SCSI disks are there) into fast RAM and kept
  until the next one, in no save state (own_add). Console: "[bootmenu] chips module: <n> bytes from block <b>".
- Without it (a boot disk that has none, a start of the cartridge without its disk, no fast RAM: "[bootmenu] Not loaded: chips module
  (<why>)"; one of another build: "[chips] of another build: not used") the cartridge's pointer co is 0, and each part is as the
  comment at its call says: the border has one colour a frame, a CPU write in the picture holds for the whole frame, a line stands
  in the middle by its own width, CLXDAT holds the whole frame's collisions at any line, which no read clears, and the display's moves behind a WAIT
  with BFD 0 do not wait for a blit of the CPU's.
- The cartridge calls it through struct ch_ops, which its entry ch_main returns; it reaches the cartridge's functions and
  variables through struct ch_cart (its values in cart/vecs.c), the one entry of the call table that is its own (bm_calls.h,
  version 12), and through that table's other entries. Both structures have a heading for each subject, and so have their values
  and chips.c: a part is added under its own, by name; bm_calls.h, bm_stub.c, the Makefile and mkimage.py stay as they are. The
  entry compares the sizes of both structures.
- The border (cart/vecs.c vecs_render calls it): bd_runs, when the frame's moves were scanned (vecs_render's scan_ssig and
  last_esig: not while the list and its colours stay), makes a list of runs of lines with the same border: the pixel at the left edge
  of the Mac screen, the one at its right edge, and the pieces between them, a colour clock and a pixel each (bd_pc, as many as the
  list has moves). The colour clock becomes a column on the scale of the frame's first line with a picture (bd_scale), moved as the
  picture is (dw_shift); a new scale or shift has the next frame scanned. bd_fill, when the frame is drawn, looks at the rows that
  may differ and writes those whose border is not on the screen yet (bd_row; bd_h, the signature of a row's pieces beside its picture's
  columns), rows alike in one block (move16.h m16_fill), a run with pieces as one line made in rgbl and copied to its rows (bd_put): all rows
  when a run changed or, with more than one run, the picture lies elsewhere; else those that the picture left. A line whose
  row had a picture from edge to edge in the frame before gets no pieces, since none would show (bd_hid); when its row is not covered after all,
  the next frame is scanned again. An interlaced frame writes both fields' rows, as the picture's lines do.
- The display window's place ("Place of a line" above): dw_line, once for each different line setup of a frame, gives the first
  Mac column, the pixels cropped at the left and those shown; dw_end, when the frame is drawn, works out the picture's move for the next one.
  Cost (HWProbe SPEED as below, two runs before, two after): a frame that goes through its lines about 0.1 ms more, some nine instructions
  a line (lores 32 colours unchanged with the rolling band 3.07 -> 3.16 ms, a scrolled frame 8.50 -> 8.61); an idle frame the same (220 us a render).
- The window's flip-flop (dw_scan, the pixels behind the fetch): an unchanged frame 0-2 us, a scrolled one 0.12-0.18 ms of 16.2 to 22.7
  (lores 32 colours 16.31 -> 16.46, hires 16 16.20 -> 16.32, HAM8 22.68 -> 22.92; lores 256 colours 20.60 -> 21.07), a full redraw at most 1.3 %
  (lores 256 colours 59.41 -> 60.18; HWProbe SPEED as below, two runs before, two after, alike). The rows a scroll keeps are as many as before (46 of 48 frames reused). A frame scanned again
  0.08 ms for a list of 300 moves.
- The border's cost (HWProbe SPEED in qemu, 32 ns an instruction, 640x480 at 8 bits; three runs before, two after): an unchanged frame
  0-2 us, one step of the timer (219 us a render before and after on lores 32 colours, 280 on hires 16); a scrolled frame, whose
  copper list is new, 0.05 ms of 8.5; a full redraw 0.1-0.2 ms (lores 32 colours 34.09 -> 34.21 ms, HAM8 74.96 -> 75.12); with
  COLOR00 on every second line about 1 ms of 79 (redrawn row 164.0 -> 167.4 us). The first
  colour of the border that the picture has not makes a table of the picture's colours; without a free CLUT entry the nearest
  one is searched, at most 32 times a frame.
- Colours within a line (cart/vecs.c vecs_render calls it): vecs_render has one palette for a line, the one at its end, and notes
  what each move within the line changed (lcol, 64 a line; a move so early that it lies before the line's first pixel is not noted).
  lc_set, for a line that is drawn, turns the moves' copper cycles into pixels and keeps those that lie within the line. lc_draw
  sets the line's table to the colours it begins with and gives the pixels theirs from one move to the next, one entry changed at each: the
  frame CLUT's map, the palette's pixels, HAM's table, with the half colours and ECS super-hires' two halves that hang on a register. HAM
  goes on holding its colour across a move. AGA shows a colour one hires pixel later than the other chip sets (the A1200 photograph of vAmigaTS
  Denise/Registers/COLOR rulevern), so there a lores line with such moves is drawn with twice the pixels.
  A move in the last 16 lores pixels counts for the next line, as all registers' do, but carries its place (chips.h EV_LATE, EV_PL): lc_set
  shows a colour's in the last pixels of its line, bd_runs in the border. lc_top gives the frame its first palette when the first line with colours changes some
  within it. On an 8-bit screen the frame CLUT has all these colours when they fit, else the line is shown in the palette made for the frame (Colours on 8-bit video, below).
  Not shown: a late colour on the picture's last line when no other colour changes in the picture.
- Registers within a line (cart/vecs.c vecs_render calls it): vecs_render notes each move within the line that changes such a register, with the
  value before (rg_note, 60 a line). rg_line gives the moves their colour clocks and says whether one of them shows; if so, it goes through the line's fetch and
  sets the registers the line is laid out from. rg_draw makes the pixels: the words go into the shifters where BPLCON1's value of that moment has them, the planes
  are those on at the load, the resolution counts for a word under way as well. The line is then cut at each move; each piece gets its sprites, its collisions
  and its colours. rg_end puts the registers back; the plane pointers go on by what was read.

  | Move at colour clock c | Counts from |
  |---|---|
  | BPLCON0, FMODE for the fetch | the slot at c + 4 |
  | DDFSTRT, DDFSTOP | the comparison at c + 5 |
  | A modulo | the word at c + 1; it is added with a plane's last word |
  | BPLCON0, 2 and 3, CLXCON for the pixels | lores pixel 2 c + 2 |
  | BPLCON1, BPLCON0 for the shifters | 2 c + 3 |
  | BPLAM; the sprites' banks; the attach bit | 2 c + 1 1/2; 2 c - 1/2; 2 c + 1 |

  Sources: WinUAE drawing.cpp and custom.cpp; vAmigaTS Agnus/Copper/oldJump jumpbpu1 to 3, Agnus/Registers/DMACON bpumod1 to 4 and resmod1 to 4, Denise/Registers/BPLCON1
  timing1 to 5, with their photographs. A plane that comes on in the middle of a block shows the word its BPLxDAT cell has, not the last one read.
  Cost (qemu, -icount shift=5, 640 x 480 in 32 bits, 200 such lines, the ticks included), a line more than with one value of each: BPLCON1 four times 0.50 ms,
  BPLCON2 once over two sprites 0.42, two playfields and one 0.61, HAM and half colours 1.00. A frame without such moves: 0.37 ms at most for a
  scrolled one, 0.46 for a full redraw. Where the planes become fewer, a colour behind the move can lie 2 to 4 clocks off (unmeasured).
  Cost (qemu, 32 ns an instruction, 640x480 at 8 bits, every frame drawn whole, the renderer's own time a frame; before -> after): 40 moves
  of COLOR00 on each of 256 lines 255 -> 295 ms, of which the lines 98 -> 141; the same without bitplanes, one colour a line before, 98 -> 173; 22
  colours on each line of 5 planes, half of them within it, 146 -> 196. A drawn line without such moves takes 7,092 instructions, before 7,055 (5 planes, a
  colour set at its start). The pieces take 74 KB of fast RAM.
- Colours on 8-bit video whose CLUT the cartridge loads (DAFB), every chip set:

  | Frame | CLUT | Pixels |
  |---|---|---|
  | one palette, half colours too | the Amiga's colours (index 32 + n: half of colour n) | the colour indexes |
  | palette changed down the picture, lines with half colours beside others, 256 colours at most | frame CLUT (cart/vecs.c xm_build): each colour an entry | through the line's map; the indexes 32-63 have two meanings, half colours (xum_h) and their own (xum_p) |
  | HAM; more than 256 colours; ECS super-hires whose colours change down the picture | 256 colours made from those shown (hp_make) | nearest entry, by the colour in 5 bits a gun (hp_inv) |
  | the same without the module | RGB332 | the three guns cut |

  Palette made from the frame (hp_make, hp_end):

  | Subject | Data |
  |---|---|
  | Colours counted | every 8th pixel of each line drawn, by 5 bits a gun (hp_at) |
  | Palette | boxes of colours, cut at the mean of their longest side, entries shared out by size and the root of the count; an entry is the mean of its box, or the colour of most of its pixels |
  | First palette | RGB332; the frame after it is drawn whole with its own |
  | Made again | a frame drawn whole with other colours and a larger error, at most every 4th to 64th such frame when that brings little; colours of a part of the frame: that frame is drawn whole once to count them |
  | Pictures in turn | the next palettes keep the colours of the last one; a picture that stands for 8 frames gets its own |
  | Numbers of the entries | that of the like colour in the last palette, so that rows not drawn yet stay alike |
  | Time | 6 ms (92 colours counted) to 15 ms (341); the count itself is in the line's time |
  | Memory | 152 KB of fast RAM with the table below |

  Super-hires shown 2:1 (mx_make, mx_dec): a table of 65,536 pairs of pixels gives the entry of the mean of their colours. Up to 64 colours the means take
  entries that no line shows, as the border's colours do; with none free, or more colours, the nearest entry. A palette change that gives a mean another
  entry has the frame drawn whole. At 16 and 32 bits every second pixel is shown.

  Measured (test pictures of 320 x 256 on 640 x 480, mean difference from the Amiga's colours, of 255 a gun):

  | Picture | Before | After |
  |---|---|---|
  | half colours above 5 planes, 32 colours each | 13.27 | 0 |
  | 5 planes, 32 colours, on ECS | 11.76 | 0 |
  | HAM6, 517 colours | 18.00 | 0.31 |
  | HAM6, 122 colours | 14.83 | 0.00 (234 pixels of 307,200 differ) |
  | HAM6 above 80 lines of 5 planes | 16.05 | 0.50 |
  | HAM8, 8,683 and 5,761 colours | 19.57, 16.91 | 2.91, 2.97 |
  | 5 planes, 4 colours changed on each of 250 lines | 13.50 | 1.79 |
  | super-hires of 4 and 16 colours, columns of 1 and 2 pixels (against the mean of each pair) | 73.63, 64.32 | 0 |

  Cost (HWProbe SPEED, qemu, 32 ns an instruction, two runs each; before -> after): full frame of HAM6 79.2 -> 77.6 ms, hires HAM8 107.7 -> 103.0, super-hires
  of 4 colours 96.5 -> 89.1; every other 8-bit frame 0.7 to 1.1 % more (lores 32 colours 54.9 -> 55.3), for the questions a drawn line asks.
- CPU writes at their line (cart.S cpu_write and vecs_render call it): cw_write notes a write in the picture with its line and the
  register's value before and after (cw_r, 640 in each of the last two frames that had any); cw_start finds the line for the first
  of a burst; cw_irq keeps when a level 3 handler is entered and for which line. A colour stands with all its bits under its
  number in the palette, its high and low write as one; cw_merge sets BPLCON3's bank and LOCT for it. cw_judge, once a frame,
  compares the last frame's writes with those kept (cw_s). cw_merge puts the kept ones among the copper's moves in a list of its
  own (cw_l) and sets the registers and the palette of the frame's top; the copper's moves are gone through for what they leave
  (cw_copper) only when one of them goes to a register kept, or a list is made. cw_back, once the frame's setup is made, puts
  the registers and the palette back as the program left them. What reads the frame's moves in the module reads cw_ev, the list
  that is drawn. The tables take 99 KB of fast RAM.
  Cost of a trapped write (a MOVE.W by address register from a program that has the machine, qemu, 32 ns an instruction, 2026-12-25): a colour in
  the picture 34.6 us, as one of a burst 27.5, in the blank 26.5 and 24.8, before 21; BPLCON1 33.8 in the picture, 24.7 in the
  blank, before 18.4. INTENA and INTREQ 0.3 us more (12 instructions of cpu_write), the blitter's registers 0.2, plain registers through
  the alias none. HWProbe SPEED: a drawn frame 2-3 us more (cw_merge is asked; copper and signatures 142 -> 144 us a render), the rest as before.
  A game that writes 87 registers a frame, with nothing of it put in the list: 0.75 ms a render, 55 % of the time in the renderer as before.
- The sprites (cart/vecs.c vecs_render calls it): a line without bitplanes is drawn as the others are, from pixels that the module
  makes, when BRDSPRT shows its sprites or the copper writes BPL1DAT on it (sp_line says so, sp_fill makes the pixels). bd_runs
  finds out whether the frame has either; else no line is asked for. A line is drawn again when its sprites change, one with a
  playfield also when the frame's list does. The words of BPLxDAT appear at the place that BPLCON1 gives after the write of
  BPL1DAT and open the line for the sprites. The colours of these lines count for the frame's palette (sp_r, s_c0, s_c1): the range
  of lines grows by 32 at a time, each time with one frame drawn whole. Not modelled: the playfield by hand in ECS super-hires,
  with HAM or half-brite, on a programmed beam and beside a fetch.
  Cost (a test program from the boot disk in qemu, 32 ns an instruction, 640x480 at 8 bits; before -> after): an unchanged frame one
  step of the timer (157.7 -> 159.1 us a render), also with such sprites standing; a frame that is drawn and has them about
  1.4 us for each line without bitplanes; a line without bitplanes whose sprite changes 110 us a Mac row, less than a row of the playfield (138);
  a line with a sprite finer than the playfield's pixels 28 us (250 at 32 bits, where 640 pixels go through the palette, not 320).
  Every program pays the questions a drawn line asks (HWProbe SPEED, two runs before, two after): a full redraw 0.3 ms more (hires 16
  colours 33.85 -> 34.13 ms, interlaced 64.96 -> 65.25), a scrolled frame 0.05 ms of 17, one scrolled sideways 0.2 ms of 29.6.
- The collisions (chips.c "collisions"; HRM A, CLXDAT: "This address reads (and clears) the collision detection register"): from a
  program's first read of CLXDAT on each line of a drawn frame has a word for what is found on it. cx_read, called by the trap of
  the read (cart/chip.c acc_take), gives the lines between the read before and the beam, and forgets them; a line counts when the
  beam has left it. cx_new, at the start of a frame that is drawn, takes over what the frame before it has behind its last read
  (for 50 frames after a read). cx_pin, at its end, works out the kept lines whose planes the program may draw over. For bit 0
  a run of lines with the same registers and no sprites is one kept line, looked at line by line until one matches; the lines below the
  first match only by the read that needs them, with the planes as they are then. The first read of all gives the last drawn
  frame's whole, and has the next frame drawn once from end to end. A frame that is not drawn has the last drawn one's collisions.
  What nobody has read yet is in no save state.
- The floppy disk's tracks (chips.c; HRM 8, "Disk Controller"): what cart/floppy/drive.c does by the word for an 880 KB image, by the bit for an
  extended one (floppy.md "Extended images"). drive.c and trackdisk.c call it where the drive's fdrive.ext is set: rt_check an image is
  put in, rt_dma and rt_spin at a tick, rt_byte a read of DSKBYTR, rt_commit a track was written, rt_raw TD_RAWREAD and TD_RAWWRITE,
  rt_rw sectors. rt_rw works on a stack of its own: the ROM's filesystem calls the device from a coroutine with 512 bytes.
  Without the module Floppy and Floppy Options refuse an extended image.
- Its cost: nothing for a program that does not read CLXDAT. For one that does (qemu, 32 ns an instruction, sprites on eleven lines
  of a window of 256) a frame's first read takes 3 lines of the beam (0.2 ms), each further one less than one, and a frame drawn whole
  ends where it did before.

### Interrupt stack

The handlers' 16 KB stack (cart/vbr.c istack, cart.S ISTACKM) is checked in every build:

- Fill and canary: every exec cold start fills it with $4953544B ("ISTK", vecs_early, before a handler runs on
  it); its lowest 64 bytes are the canary. Every 256th VIA1 tick (65 ms) compares the canary's highest and lowest
  longs, and every 4096th (about 1 s) cart/vbr.c istack_check compares all of it. A changed canary is an
  overflow, which has already written over the data below the stack (vbr.c's tables): "[istack] overflow" in the
  RAM log, diag.h D_ISTACK_OVER counts it, the crash capture records an "Interrupt stack overflow" entry (once per
  2 s; no registers: the tick finds it, not an instruction), and the canary is set again for the next one. No MMU
  guard page below: a fault while the CPU stacks an exception frame is a double bus fault, and the 68040 halts
  until reset with nothing recorded (M68040 UM 7.6.3).
- Deepest use (D_ISTACK_DEEP, bytes; the heartbeat's " is"): from the top down to the lowest long that no longer
  holds the pattern, found from the last mark down, 1 KB at a time, at the 1 s check (a scan of all 16 KB every
  second moved the speed set's Paula mixer value by 9 %). In qemu: 1628 bytes after traps and wb_bench, 1688 after
  serial, a tenth of the stack.
- The 2,048 bytes above the canary are the stack of a long blit's rows (vecs.h CO_BLIT; "The rows of a long blit" above), 516 of them
  in the blits measured. The 6,144 bytes above those are a render's, with the ticks nested in it (CO_RND): 2,412 at the deepest. The handlers have the rest, 8,128 bytes: 2,076 bytes at the deepest with blits, ticks and a program's handlers together.
- ISTACKM slots (development builds): each handler that keeps the interrupted sp in a long of its own (l6_sp,
  acc_sp, trace_sp, scc_sp, al_sp, exc_sp) sets a bit from before it saves sp there to after it pushed it onto istack; an entry
  that finds the bit set counts in cart.S ist_reent (D_ISTACKM_REENT), and the 1 s check logs "[istack] slots
  ... entered in use" with the count of each when a count changes. That entry has overwritten the slot before the outer one
  pushed it, which then returns to the wrong stack. The handlers below cannot do it (none lowers the IPL, no
  instruction of the window faults); the count is there for a new handler on the shared stack. Cost: 3 instructions per entry; in the speed set the trapped writes 1-4 %, the tick 0.6 %.
- An "[istack]" line on the console is a fault. The crash test writes over the canary (bench/crashtest step 1c, through D_ISTACK) and reads the entry back.

The handlers on istack (cart/vecs.c install_diag and vecs_init, cart/chip.c; vectors as the CPU numbers them):

| Mac level, vector | Handler (cart.S) | IPL at entry | ISTACKM slot | May nest |
|---|---|---|---|---|
| Access fault, 2 | acc_fault (from the start of the write trap; exc_hook before) | the faulting code's; 7 from its first instruction | acc_sp | an interrupt before the first instruction (FIRSTINSN: it dispatches nothing into the Amiga level); after the push only an access fault of acc_fault_c itself (a write-back into a trapped page) |
| Trace, 9 | trace_hook | the traced code's; 7 from its first instruction | trace_sp | an interrupt before the first instruction (FIRSTINSN) |
| Level 6, 30 (GLUE A/UX mapping): VIA1 tick, ADB | l6_handler | 6 (the CPU) | l6_sp | level 7 only, through no slot; the Amiga handler it dispatches runs on the interrupted stack at its own level, after the push, and takes the next tick |
| Level 1, 25 (Mac boot, GLUE classic mapping): VIA1 | l6_handler | 1 | l6_sp | levels 2-7, through other slots or none |
| Level 4, 28: SCC (serial.device) | scc_irq | 4; 7 from its first instruction | scc_sp | levels 5-7 before the first instruction |
| Level 2, 26: VIA2, an Amiga interrupt that waited behind a handler; level 5, 29: sound chip; level 3, 27 (Mac boot): Mac devices | macirq_hook | its level; 7 from its first instruction | exc_sp | higher levels before the first instruction |
| Line-A, 10 | aline_hook (an A-line word that is no site: exc_hook below, at the IPL it came with) | unchanged; 7 from its first instruction | al_sp | an interrupt before the first instruction (whose Amiga handler may run sites itself: their entries end before the outer one starts) |
| Exceptions 3-8, 10 (from aline_hook), 11, 14, 24 (spurious), 31 (level 7) | exc_hook, exc_hook2 | unchanged; 7 from its first instruction | exc_sp | an interrupt before the first instruction; after the push an exception of exc_report itself |

The other slots of vbr_tab lead to the Amiga table (cart.S vbr_stubs) without touching istack. The stub of a guarded
slot, which the bus error hook passes on to, takes the program's handler from the slot's cell in page 0 once the
program has written one there, else the kept value (vbr_low).

An exception of the handlers' own code (its frame lies on istack; cart/vecs.c exc_report) ends the system, whoever's
handler the slot holds: the tick or trap it stopped cannot be finished, and a program's handler, entered on istack, would run into
the cartridge's data below it. So does a program's exception whose handler cannot run:

- the handler's first instruction raises the handler's own exception: the access fault's lies where there is no memory (the
  instruction fetch faults: SSW TM 2 or 6, UM 8.4.6), the address error's at an odd address, the illegal, line A or line F
  handler begins with such a word. It would come again and again, each frame below the one before, through all the program's memory
  (Sabre Team with NoVBRMove, whose vector 2 holds data of the program);
- there are less than 60 bytes of RAM below the frame (cart.S EXC_ROOM; also looked at before an Amiga interrupt is dispatched,
  .Ldisp). A chip write of the handler is an access fault with a frame of 60 bytes;
- it comes in user mode, the task's trap code is the ROM's, and there is no RAM below the program's own stack pointer, or only the vectors
  (vecs.c trap_lost). dos.library's trap code saves the registers there: with the pointer at $7 it wrote over ExecBase's address at 4, and
  the CPU halted (Sound Editor).

What the CPU cannot stack stays a halt, as on an Amiga with a 68040 (UM 7.6.3): the frame itself, a chip write of the program with less
than 60 bytes left; and an exception that goes through a stub of vbr_tab (TRAP) with less than 12 bytes below its frame.

It is written to the console and into the crash report as one that comes to exec's handler,
then the reset follows with exec's alert, number $8000 0000 + vector, and the frame's address in the place of the task
(cart.S goaway writes what exec's Alert leaves for ColdStart). A second one on the way there resets at once.
Every start clears the long at 4 where it is no address in RAM below 16 MB (vecs.c kept_exec): exec's ColdStart reads (4)+38, and the
boot tables have no memory above, so after a program that had written over it the start began anew without end.

## WHDLoad

WHDLoad needs no option here: neither in S:WHDLoad.prefs nor as a tool type nor on the command line, and the project installs none.
Its defaults on a 68040 are translation tables of its own ("use MMU") and a vector table of its own; its writes to VBR and to the MMU's
registers are rerouted ("Rerouted instructions" in "Vector table and interrupts of programs"), so its table is the Amiga table, its
interrupts reach its handlers, and the custom-chip and CIA pages keep their traps. The options that say otherwise go on
working:

- NoMMU: WHDLoad leaves the MMU as it finds it ("ignore MMU") and turns the CPU's caches off.
- NoVBRMove: the installed program runs with VBR 0. WHDLoad 18.2 and 20.1 take it as a tool type or on the command line only, not in
  S:WHDLoad.prefs (20.1 Docs/en/opt.html: Local).
  With it WHDLoad leaves the quit key to the Slave (20.1 Docs/en/opt.html,
  QuitKey), and a Slave without key code (Sensible World of Soccer 1.7) could not be quit. WHDLoad's own handler, which
  compares a key with QuitKey, DebugKey and RestartKey and then enters the program's handler of the level, is in memory all
  the same: cart/vbr.c vbr_search finds it (whd_keys), and an interrupt of the program dispatched while a key waits in
  CIA-A (ICR's SP flag, in the mask or not) or the level 2 interrupt is requested enters it first (cart/vecs.c disp_set). It
  writes "move.b #$88,$BFED01" itself, SP into CIA-A's mask, before it looks at INTREQR and SDR, so the quit key reaches it with
  a program that took SP out of the mask (Super Stardust in play). When the key comes is the keyboard's matter ("The CIAs'
  registers" below), not this handler's. WHDLoad's handler takes the program's stack only: cart.S
  .Lprog enters it with sp there, else the program's own (disp_whd).
- exc_hook and macirq_hook run at IPL 7 like
  the other handlers on the interrupt stack: at the program's IPL a tick dispatched the program's interrupts there ("Bad stack pointer on entering
  WHDLoad", Rise of the Robots), and an exception inside one wrote over the registers exc_hook keeps (test traps).

The custom page is invalid instead of write protected, so reads trap as well, and so are the two
CIA pages ("The CIAs' registers" below). A read of CIA-A ICR ($BFED01) or CIA-B ICR ($BFDD00) clears the flags it read, as an
8520 does (WHDLoad's Kickstart emulation runs cia.resource from RAM, whose level 2 server reads ICR
until no enabled flag is left; the Kickstart's own reads go through the read-clear stubs). An instruction that reads and
writes ICR (Chuck Rock II acknowledges its keys by bclr #3,$BFED01) has its write to the mask made first and its read cleared
after it (chip.c trace_c): the flags are back in the cell by then, where the byte written lay. A read of
the custom page gives VPOSR/VHPOSR as the beam stands at that moment (WHDLoad's kernel waits for display
lines with interrupts masked, when no VIA1 tick moves the counter), and the copper's writes to INTREQ up
to that line take effect (WHDLoad restores the display through a copper list ending in MOVE $8004,INTREQ
and waits for that bit). On the cartridge's own table too: there the cells
moved only in the VIA1 tick, 4 lines at a time, so a program that waits for one exact line (a game booted
from a floppy image, which leaves VBR alone) saw a quarter of the lines, the same quarter in every frame:
HWProbe SPEED's "Line wait on the extension's table, lines skipped" went from 234 to 1 line per frame
(qemu). The reads trapped there cost 8.4 us each in qemu ("VHPOSR read on the extension's table"),
200 a second on the idle Workbench and up to about 1500 while screens open and close. A copper write to INTREQ
takes effect at its line, by a tick set for it when INTENA has the bit (COPER interrupts), else in the first tick after it. The renderer reads the copper list again every frame and moves the beam on by each
instruction's time (vecs.c cop_lines, after WinUAE custom.cpp: 113 copper cycles a line, less the
bitplane fetches that take copper cycles), so a list without WAITs, such as Alien Breed 3D's copper
chunky display (about 14,000 colour moves a frame), puts each move on the line it is made on; up to
17,920 moves a frame, more than a PAL frame has time for (4,096 without fast RAM). A trapped read costs an access fault and a trace exception, as does a write into
page 0 on qemu; on a 68040 the handler completes a write from the write-back buffer.

The CIAs' registers (chip.c cia_rd_regs, cia_wrote; vecs.c cia_live, cia_icr_read). Every access of a program to the two
CIA pages traps, whatever its vector table and level:
- A read of a timer, a TOD, ICR or a control register (TALO on) first counts the timers and TODs up to that moment, as the 8520
  shows "the present contents of the timer counter" (HRM appendix F): 1000 reads of a running timer give 1000 values; with the cells
  read as memory, 2 (qemu, -icount).
- Polled timers. A one-shot timer reloads its latch at the underflow and stops (START 0), so a loop on its count ends only if a read falls into the
  range it waits for. Graphics' initialization (graphics/c/cpwrup.c, test of CIA-A's TOD with the syncs stopped) starts CIA-A's timer A from $FFFF and
  reads TODLO and TAHI until TAHI is below $80: a window of 32,768 counts, 46 ms. Counts owed after a stall or a redraw (vecs.c cia_owed) were paid at 8,192 a
  tick and 8,192 a read. Two reads and three ticks between two reads of TAHI passed the window, and the start stood: TAHI $FF, CRA $08, ICR $01,
  heartbeats, no display. The ticks between two accesses of a program to a timer, a TOD or a control register now pay 8,192 together (cia_poll, cia_pay).
  The limit ends after 24 ticks with counts owed and no such access.
  Cause of the ticks: a loaded host under qemu without -icount, which runs the processor's thread in pieces, a tick due at the start of each. Without
  stalls, 2 to 3 of the loop's reads lie between two ticks at 128 ns an instruction (-icount shift=7) and 6 to 7 at 64 ns (shift=6), so a Mac's processor
  does not reach the state by itself (counted in qemu; unverified on a Mac).
  A tick costs 60 ns more than before (25.95 us), a trapped read of a timer, a TOD or a control register some 0.35 us more (qemu -icount shift=5).
  Measured on 2026-12-26 in qemu from the kernel, before and now; stall: timer 2 found up to 58,000 clocks further on by a tick of the loop, at random (throwaway build):

  | Start | Stood before | Now |
  |---|---|---|
  | stalls, -icount shift=5 | 4 of 320 | 0 of 320 |
  | stalls, -icount shift=6 | 10 of 320 | 0 of 320 |
  | stalls, -icount shift=7 | 118 of 320 | 0 of 320 |
  | unchanged build without -icount, the qemu process halted 1 to 70 ms at a time | 3 of 35 | 0 of 80 |
  | unchanged build without -icount, host load alone | 0 of 300 | 0 of 300, 150 of them from the Mac ROM |

- A write to one of them counts first as well, so a timer started between two ticks loses nothing of the tick before: 5000
  clocks take 5252 to 5561, before 2311 to 5679.
- A read of ICR returns the flags and clears them ("When you read the DATA register, its contents are cleared"). A flag that
  has raised no interrupt yet, but is due at once at the reader's level (enabled in ICR's mask and in INTENA, the reader below
  level 2 or 6), stays out of that read: on an Amiga the CPU has taken the interrupt before the read. A flag that no
  read clears stays, however often its interrupt is taken: the 8520 holds its interrupt line until ICR is read, so the interrupt comes again
  after the handler's end.
- The keyboard (vecs.c key_wait) puts a code into CIA-A's SDR and sets ICR's SP flag whatever ICR's mask, INTENA and the
  program are ("Any interrupt will set the corresponding bit in the DATA register", HRM appendix F). The next code comes
  after the handshake, SPMODE of CRA set and cleared again (HRM 8, "Keyboard Communication"): 480 us, the time of its 8 bits (HRM
  appendix G: 60 us each), and up to a tick from its end; none while SPMODE is set. A program that shakes no hands gets it 143 ms after
  its read of ICR, the time after which the keyboard takes itself for out of sync (HRM appendix G); a code nobody has read
  stays, for the keyboard sends the code again that was not acknowledged, and what is typed meanwhile waits in the
  cartridge's queue. The codes $F9 (lost sync), $FA, $FD and $FE are not sent. 8 codes typed ahead with SP out of the mask, and 8 under Disable()
  with ICR polled, arrive as 8 (before 1 and 0). A Shell line of 200 characters at a key event every 20 ms
  arrives whole; before, a code overwritten between the program's reads of ICR and SDR lost some of them.
- SDR in output mode (SPMODE, CRA bit 6, set), both CIAs (vecs.c struct ciat ser): the byte is "shifted out on the SP pin at 1/2 the underflow rate
  of Timer A", an interrupt comes "After eight CNT pulses", and a byte written before it is loaded then "and transmission will continue" (HRM
  appendix F, "Serial Shift Register (SDR)", Output Mode, p. 324; Commodore's CIA specification p. 9):

  | Subject | Data |
  |---|---|
  | SP flag | at the 16th underflow of timer A after the write; the next byte's 16 underflows later |
  | Second byte written before the flag | waits in SDR; a third replaces it |
  | Timer A stopped at the write | the byte waits for the timer |
  | Timer A one-shot | each underflow counts; the timer has to be started again for the next |
  | SPMODE cleared | both bytes dropped, no flag |
  | SDR written in input mode | nothing sent |
  | Keyboard | SPMODE set is its handshake, with or without a byte; its next code comes after SPMODE is cleared |
  | Not modelled | the levels of SP and CNT; a timer that counts CNT gets no counts from a byte sent |

- TODHI read latches the three TOD registers until TODLO is read (HRM appendix F, "Time of Day Clock"); the count goes on.
- The address lines A11 to A8 and the odd or even byte choose the register, so an access at $BFE1FF is one to PRB.
- Kickstart's own readers go another way, without a trap (vecs.c patch_cia_reads, found by their words): ICR reads by the
  read-clear stubs (cart.S ICRSTUB, icr_rd_x_d1 for cia.resource's SetICR); timer.device's reads of timer B by eclk_rd, behind
  clk_eclock's count; its ReadTOD (which under Disable() got a time 5.12 s short when the tick carried between two of its reads) from
  the count itself; the ports and SDR through the alias pages.
- A trapped read of a port costs 8.9 us in qemu (bench/hwprobe SPEED "CIA-A PRA read"), of another register 1.4 us more and what the
  count up to now takes. The idle Workbench makes 2.4 a frame: graphics' vertical blank server reads CIA-B's CRB twice
  to set the TOD, in SetPatch's copy of it in RAM. With its two writes, which count up to now first, that interrupt takes 58 us
  longer, 0.3 % of a frame; the ticks of a frame take 22 to 31 us less.

CIA-A's TOD counts 50 (NTSC 60) for every 709,379 (715,909) counts that the CIA timers take, not the clock (vecs.c cia_count).
The timers take at most $2000 counts a tick and none in a redraw, the rest is owed to later ticks. With the TOD on the clock, a timer
started when 32,768 counts or more were owed (a redraw or a stall of about 60 ms: 46.2 ms and what the first tick after it takes) went
through them in about a millisecond while the TOD, already up to date, stood. Kickstart 1.3's timer.device takes that for a missing power-line tick: alert $15000002, a game's start under WHDLoad
that stopped now and then. Check: test traps, "CIA-A TOD stood while timer B took what a stall of 71 ms left owed".

Not covered: what WHDLoad's own MMU tables do beyond the cache modes (Snoop, memory protection); programs that poll the beam with
interrupts masked and keep the system's table.

### Save states

Under WHDLoad (savestate/savestate.c, called from cart/sav.c): a save state of the installed program in a RAM slot, while
the takeover lasts, and the state loaded back, also into the next run of the same program; and in one of four files on
the Mac's boot disk, from which it loads after a reboot too.

- The module: savestate/savestate.c (out/savestate.mod, index BMOD_SAVE of the boot disk's module table; cart/bootmenu/bm_stub.c
  sav_load), read from the boot disk at the first start of WHDLoad since the Mac's start, in the task that starts it, before the
  memory below is taken, and kept until the next one: 9,672 bytes of fast RAM (never chip RAM, which is the program's own while
  it runs; exec AllocMem with MEMF_FAST), RELEASE=1 7,680, in no save state (own_add). Console: "[bootmenu] save module: <n> bytes
  from block <b>". What it calls and reads in the cartridge is in bm_calls.h, versions 11 and 13; the cartridge calls it through the
  struct sav_ops that its entry returns (savestate/savestate.h).
- In the cartridge (cart/sav.c): the calls under the names their callers use (sav_hold, sav_drop, sav_base, sav_end, sav_take),
  the keys' request (sav_req), the list of the cartridge's own exec memory (own_add, own_del) and the tables of the chips'
  state (sv_tabs). The cartridge has 6,672 bytes more room without the rest, RELEASE=1 5,312 (memory.md "The 1 MB block").
  Every other object of the cartridge holds the same instructions as before. HWProbe SPEED, two runs each in qemu with
  -icount: of 295 lines 14 values lie outside both earlier runs, the largest where a group of 8 frames counts one more drawn
  frame (hires HAM8, the first of three groups 99.2 to 113.4 ms; the middle one 113.9 and 113.8).
- Without the module (none on the boot disk, or no fast RAM for it: "[bootmenu] Not loaded: save module (<why>)") programs run as
  ever; a save or load key then gives "[sav] nothing saved: the save module is not loaded (WHDLoad's start loads it from the
  boot disk)", and the next start of WHDLoad looks for it again. The same line comes before WHDLoad's first start.
- The memory: when WHDLoad starts (cart/vbr.c rec_cmd_start before dos RunCommand of a command whose name ends in
  "WHDLoad", rec_task_start before exec AddTask of a task so named: its start from Workbench) half of the largest free
  fast RAM chunk, at least 1 MB, is taken with exec AllocMem ("[sav] kept for save states: <n> bytes at $<a>") and
  given back with FreeMem when that command returns or that task ends (rec_cmd_end, rec_task_end). At its start
  WHDLoad has not loaded yet: with Preload it then takes the largest free block left as its write cache (WHDLoad
  20.1 Docs/History.txt 273-279: "WHDLoad will then allocate the largest free memory block remaining"), so at the
  takeover nothing is free to take: Turrican 2 with PRELOAD in qemu with 64 MB left 49,152 bytes free in the region
  above 16 MB. With 64 MB in qemu 26,877,952 bytes are kept. The
  largest block left is then cleared (AllocMem with MEMF_CLEAR, FreeMem): a program that ran before leaves its data
  in free memory (the Mac ROM's pattern goes at the first start: loader.md "Memory at the first start"), and the
  baseline would have to copy the write cache whole (Turrican 2 with the Mac ROM's pattern still there: "no room for
  save states: 7808 pages"). Less than 1 MB free at WHDLoad's start: no save states
  for that run.
- The takeover (cart/vbr.c virt_on: WHDLoad's MOVEC to VBR, rerouted, or the tick that finds its handlers) takes the
  baseline into the kept memory: every page of exec's memory regions (ExecBase MemList) that no free chunk covers
  whole, chip RAM from address 0 (the vectors and the system's area below the chip region), less the pages that the
  cartridge took from exec for itself (vecs.c exec_alloc: the renderer's tables, the M-bit collector; own_add) and
  the kept memory. A page of zeros is a bit in the baseline, any other page is copied: WHDLoad's write cache is pages
  of zeros until it caches a file (Turrican 2: 7,795 baseline pages, 469 copied, from the Mac ROM 7,808 and 998;
  bench/vbrtest: 284 pages, 149 copied). Free memory is not kept: WHDLoad allocates the installed program's memory
  before it takes over, and DOS and SCSI are idle while the program runs. The rest of the kept memory is the RAM slot
  (a page and a table long per page it can hold), 256 KB behind the baseline (SV_SLACK).
  The return (MOVEC of another value to VBR) ends both, but
  for a state kept for the next run (below); the next takeover of the same WHDLoad run takes a new baseline. A run list
  longer than 1024 runs or a baseline larger than the kept memory: "[sav] no room for save states: ..." and no save
  states for that takeover.
- The baseline's list of pages is made at the MOVEC, while exec's lists lie where ExecBase says; its pages are copied
  at the first tick after it (savestate.c sv_first): WHDLoad loads VBR first and then swaps the system's
  low chip memory with the program's, so the system's memory in WHDLoad's buffer is the baseline's, not the slot's.
  That tick takes them whatever code it finds, the cartridge's too: a program's page written before the copy is in the
  baseline and in no state. Only the ticks nested in the render of that first tick leave it to the tick they are in.
- The clocks during a long stretch. The copy takes 2.3 s (Turrican 2 in qemu, 7,947 pages, 601 of them not zero) and the program
  stands still meanwhile, but time does not: the copy, and a file's sums and transfers, run at IPL 3 with ticks
  that count the CIAs, the beam, Paula and the drives and dispatch nothing (savestate.c sv_open); the CIAs' timers take what is owed
  in the ticks after it, as after a render (cia_owed). In a save the pages and the chips are taken at IPL 6, so that both are of one moment, and so is
  one transfer of the disk; what goes over the round of VIA1 timer 2 there, 84 ms, is counted at every page (sv_look) and given to the
  ticks after it (sv_give). Before, the tick counted one round of it at most: 1.9 to 2.0 s were lost at each start of WHDLoad. Now the way from
  WHDLoad's start to a second after the copy, three starts each of four programs, about 5.1 s, is the same by qemu's own clock, by the ticks
  and by the VIA clock's sum (clk_c) to 0.001 s. The search for WHDLoad's MOVEC (vbr.c vbr_search, 192 KB) takes 20 ms at IPL 7, the module's part of the
  takeover 2 to 4 ms (46 to 78 before WHDLoad's data was looked for at its vector table); the module looks at the timer in its part all the same,
  and at the first tick after it (sv_take, sv_n).
- Pages written since the takeover: the 68040's M bits through the M-bit collector ("Modified pages" above, user
  MBU_SAV): chip RAM in its region (below 2 MB of chip RAM also the mirrors, each counted for its chip RAM page), the
  fast RAM pages in a region of their own (chip.c mb_xr, its bytes in the baseline block, set from the takeover to
  the return: no memory taken at boot). A page once written stays in the baseline's bitmap: each save holds every
  page written since the takeover, and the baseline the others. Page 0 is in every save: the cartridge writes the
  guarded vectors through its alias $DFA000 (vbr.c vbr_low_w), whose descriptor takes the M bit.
- The save key: Command-Control-S, the load key Command-Control-L (cart/adb.c; the S or L press and its release do not
  reach the Amiga's keyboard). The next VIA1 tick that interrupted the program saves (cart.S l6_handler after the
  tick's work, savestate.c sv_take): not the cartridge's code ($F00000-$F7FFFF) or the module's, not a tick nested on the interrupt stack, a
  format 0 frame; a tick that finds none of that leaves it to the next one, for at most 4000 ticks (about 1 s).
  Console: "[sav] baseline: <n> pages in <r> runs, <c> copied, at $<baseline>, slot $<slot> for <k> pages" after the
  takeover, "[sav] saved <k>: <n> pages, <bytes> bytes, PC $<pc>" at a save, "[sav] nothing saved: no WHDLoad takeover going on" outside one. More pages written than the slot
  holds: "[sav] nothing saved: more pages written than the slot holds", and no state to load.
- A load (savestate.c sv_load, at a tick as a save's) puts back, in this order: the pages written since the takeover (the
  slot's, and from the baseline those first written after the save), but not the cartridge's own exec memory, which
  shares its first and last page with exec's other blocks (sv_put_back: the M-bit collector's bytes, the renderer's
  tables), then both CPU caches pushed; the custom and CIA cells through their writable aliases, with SERPER and POTGO
  through custom_write when they differ (the SCC's rate, the CD32 pad); the state beside the cells, the tables' parts
  below, so that Paula's channels, the timers, the TODs, the beam and the copper go on from the save; what follows from
  them (cart/vecs.c sav_follow: the port pins, the drive lines, the copper's moves parsed again with the place reached
  in them, the programs' interrupt handlers looked at again, the picture drawn whole; the time of the load not
  counted); the FPU, USP, MSP, CACR, SFC and DFC; the tick's frame on the program's stack and its registers. Console:
  "[sav] loaded <k>: <n> pages, PC $<pc>", without a state "[sav] nothing loaded: no state saved".
- Left as it is at a load, being the Mac's side: the sound chip's FIFO (it plays out up to 25 ms of the sound before
  the load), an ADB transfer under way, the keys, buttons and the mouse as they are held now, the wall clock counts.
- Paula in a state is as far as the tick that saves: that tick makes her samples up to itself (cart/paula.c paula_tick), where one
  without a request leaves up to 2.1 ms to the next; eight saves of Turrican 2 lacked 0 to 1,649 VIA clocks of her time before, now none.
  The channels go on from there, but the sound after two loads of one state is not the same sample for sample: the output's rate follows
  the ring's filling (0.16 % at most), which depends on how full the sound chip's FIFO was at the load.
- A record's c2p routine (bootmenu.md "Program records") is taken out of the program's code before a save and a load and
  found again by the next ticks (cart/vecs.c sav_c2p), so that a state holds the program's own code. Larger per-line tables that the
  takeover has for a long beam ("The beam") go back to exec there as well and are taken again after it.
- The next run: a state saved in the first takeover of a WHDLoad run stays when that run ends ("[sav] the state stays
  for the next start: <bytes> bytes at $<slot>"): the slot alone stays allocated, the kept memory around it is freed. At
  the next start of WHDLoad the memory around it is taken again at the same addresses (exec AllocAbs), so WHDLoad's and
  the program's memory come to lie where they did; the state can be loaded in that run's first takeover ("[sav] baseline: ...,
  with the last run's state") when it is of the same build, chip set and program, WHDLoad and the Slave lie where they did,
  every page it holds is allocated now too (sv_why) and the new baseline ends below the
  slot. What exec has allocated besides may differ from the run before. Otherwise it is gone, as it is after a second takeover or a
  reboot, and a line says why: "[sav] the last run's state is dropped: <why>", with the words of a file that is refused (below), "the memory
  around it is taken", "no room below it" or "it is of a run's first takeover"; a save of the new run replaces it. A page the program writes can hold values of the run too (WHDLoad's data:
  pointers to the system's structures, which lie elsewhere in the next run): when the run ends, each slot page gets 128
  bytes behind the slot's pages, a bit per long, set where the page differs from the baseline, and the next run's
  baseline gives the longs without a bit (savestate.c sv_each).
- File slots: Command-Control-Shift-1 to -4 saves into the file "State 1" to "State 4", Command-Control-1 to -4 loads
  from it (cart/adb.c; the digit's press and release do not reach the Amiga's keyboard). A save goes into the RAM slot
  first and from there into the file, a load reads the file into the RAM slot and puts that back, so either replaces
  what the RAM slot held. The file holds the RAM slot's bytes with the 128 bytes a page that a run's end puts behind
  them, so that a load after a reboot gives the longs the program did not write from the new run's baseline.
  - The files: mkimage.py makes them (STATES, STATE_BLOCKS: 4 of 5 MB, one extent each, at the end of the HFS volume;
    a page takes 4,224 bytes of one, so about 1,235 pages fit). savestate.c never makes one, lengthens or moves it. An image
    built before them has none; the install CD's own volume has none either, the disk it installs does.
  - Written without DOS, from the tick, with the 53C96 directly (cart/scsi.c scsi_raw, blind transfer, a failed command
    again polled); the program stands still meanwhile. At each use the file is looked up by name in the HFS catalog
    (cart/floppy/adffile.c fdf_state), since Mac OS may have moved it; its data fork must be one extent and start with
    'AOSS', and every transfer must lie inside that extent (sv_io). The first block is written without a size first and
    with it last, so a save that breaks off leaves an empty file, not half a state.
  - Not saved or not loaded, the file left as it was: "[sav] file <n> not saved: <why>" (or "not loaded"): "no such file
    in one piece, or the disk is in use" (missing, in more than one extent, not a slot file, or a request holds the SCSI
    bus), "too large" (the state for the file, or the file's state for the kept memory), "it is empty", "not the run's first
    takeover" (as for the next run, above); the RAM slot has the state of a save all the same. A state that is not this run's: "of
    another build or chip set", "of another program", "WHDLoad or the Slave lies at another place", "a page
    of it is not allocated now"; the RAM slot stays as it was, but where the file's list of pages, which is read first, finds no room behind it.
    "read error" (a SCSI error or a wrong sum): the RAM slot is empty then. "write error": the
    file may be empty. Done: "[sav] file <n> saved", "[sav] file <n> read" and then "[sav] loaded". A release build prints
    none of these. A save goes over a file of any version, a load takes the present one only.
  - A state belongs to one build of the cartridge (patched programs hold addresses of its stubs) and one chip set: savestate.c sv_start, the
    key. Where the cartridge's own exec memory lies is no matter, since no part holds an address in it: the module itself came
    to lie at $4F0028 or at $2FDA48 with another script on the volume, and a state from before a restart was refused for that.
  - It belongs to one program: vbr.c rec_key's name, as program records have it, the Slave's under WHDLoad.
  - It belongs to one place of WHDLoad and the Slave (sv_place): a few bytes more allocated before
    WHDLoad starts move both inside the same pages, and the saved registers, vectors and pages then lead into other
    code. In qemu, Turrican 2, 1,064 bytes taken from the top of the memory first: WHDLoad's MOVEC to VBR $2EF6C8 and
    $2EF2A0, the Slave $2FEDC8 and $2FE9A0, the same 16 runs of 7,935 pages; without the places in the key the state was
    loaded and the program ended. The places: the nearest rerouted MOVEC to VBR at or below the code that set VBR (the
    address that virt_on gives sav_base; else WHDLoad's handler of vector 4), and the header of the Slave that WHDLoad's data
    points to, behind its vector table (the pointer at $9F6410 of a table at $9F6000), else behind the MOVEC, with the expansion memory given to it (ws_ExpMem). Console, after the baseline's line: "[sav] its
    key: WHDLoad at $<a>, the Slave at $<a>", 0 for one not found.
  - Every page it holds must be one that exec has allocated now. The list of all runs is no condition: 20,000 bytes of chip RAM taken
    between two starts make 16 runs of 15 and 7,952 pages of 7,947, and the state is as good (it was refused before).
  - The limit: other memory that WHDLoad allocates (its stack, its file cache) counts by the state's pages alone, not by
    its place in them.
- WHDLoad's return leaves page 0 as the system's again, write protected from the next tick on (cart/chip.c
  low_close, low_back), as every program's start does (vbr.c low_start): the next one is seen by its first write into page 0. While the page stayed open
  after a run, the second start of WHDLoad in a session was not seen, the Mac's tick went to WHDLoad's vector $78 and
  WHDLoad ended in a wait for a display line that never came.
- Not covered: an OS swap of WHDLoad (its MOVEC back to the system's table and then to its own again: file loads without
  Preload) ends the takeover for the cartridge, so the slot goes and the next takeover takes a new baseline; a
  program that is not WHDLoad's (no memory is held for its states: sav.c sav_hold); the Picasso96 board memory.

The format (all values big-endian; offsets from the block's start, which is page aligned):

- The baseline block: 'AOSB', version 1, size (bytes to the end of its last page), runs, pages, the bitmap's offset,
  the pages' offset, the collector's fast RAM region (first page, pages, its bytes' offset), the zero bitmap's
  offset, the pages copied, three hashes: the key (the chip set and PAL or NTSC, the sum of the cartridge's code
  and constants, the module's length), the program's name, WHDLoad's and the Slave's places; 1 long reserved (64 bytes);
  then the runs, a long pair each (first page's address, pages); the bitmap of the pages written since the takeover, bit i of long i / 32 for the baseline's page i (pages
  in run order); the zero bitmap the same way (bit set: a page of zeros, not copied); the collector's bytes; from the
  pages' offset the pages not zero, in run order.
- The RAM slot: 'AOSS', version 2 (since the floppy drives' parts; a file of version 1 is not loaded), size (bytes to the end of the last page it holds), saves since the takeover, the
  VIA1 tick count (diag.h D_TICKS) and the 50 Hz count at this save, the first part's offset, the number of parts,
  the page table's offset, pages held, the pages' offset (page aligned), pages it can hold, the baseline's key,
  in a file the long that makes the longs of size bytes add up to 0, the hashes of the name and of the places (64 bytes); size 0: no whole state; then the parts; the page table, a long per page held (its
  address); the pages, 4 KB each, in the table's order; in a file (and
  in a slot kept for the next run) 128 bytes a page behind them, which size counts.
- A part: id (byte), flags (byte; bit 0: it changes with time alone, as a running timer or the beam), bytes (word),
  the address it was read from in this build (long), then its bytes, padded to a multiple of 4:

| Id | Part | Bytes |
|---|---|---|
| $01 | CPU: D0-D7, A0-A6, A7 (the stack the program was on: the supervisor stack above the tick's frame, or USP), SR in the high word and the frame's format/vector word, PC, USP, ISP (the supervisor stack above the tick's frame), MSP, VBR as the program sees it (its table), CACR, SFC, DFC | 100 |
| $02 | FPU: FPCR, FPSR, FPIAR, FP0-FP7 (96-bit extended, 12 bytes each), from byte 108 the FSAVE frame (up to 100 bytes, the 68040's busy frame; a first byte 0 is the null frame, the registers then 0) | 212 |
| $10 | the custom chip cells $DFF000-$DFF1FF: every register as last written (write-only ones included) or set by the port | 512 |
| $11, $12 | CIA-A and CIA-B registers 0-15, as their cells hold them | 16 each |
| $20-$26 | cart/sav.c sv_chip: INTENA, INTREQ, DMACON, ADKCON as the port keeps them; the AGA palette (256 colours, 24-bit, every bank: the colour cells hold the last bank written); the chip set presented; the sprites armed by CPU writes | |
| $27-$2B | cart/sav.c sv_chip: the disk hardware (cart/floppy/fd.h struct fdhw: lines, rotation, disk DMA), 30 bytes; for each drive motor, cylinder, head and /CHNG, 4 bytes. The disks in the drives are in no state | |
| $2C | cart/sav.c sv_chip: the blit that waits for its DMA (cart/vecs.h struct blt): lines and words to be moved, the state, the time left | 12 |
| $30-$42 | cart/vecs.c sv_vecs: the four CIA timers (running, count, latch), the two TODs (count, alarm, room, halt) and their read latch, CIA-A TOD's 50 Hz count, the ICR flags pending, masks, deliveries and the flags the read-clear stubs consumed, the E-clock's remainder and the counts not taken yet | |
| $48-$5F | cart/vecs.c sv_vecs: the beam (line in the frame, VIA time into it, line time, colour clocks a line, lines a field and of this frame, PAL, VARBEAMEN, long field, frame count, VERTB due, LOF) and the copper's place (COP1LC of the parsed list, moves parsed, the next move, the line behind the last one, its frame, the list the copper runs, $5A, $5E, $5F: the CPU's starts in the frame, their number, those that have come; $5B: COP1LC as it began, $5C: COP2LC before the list's own move to it, $5D: a start that waits for the copper's DMA; the moves are parsed again from the list) | |
| $43, $44 | cart/m68k.c sv_m68k: the stubs of rewritten interrupt handlers ("68000 compatibility" below), 288 bytes, and their number: a program that has jumps to them, loaded after a restart, finds them | |
| $60-$62 | cart/paula.c sv_paula: the four channels (DMA place and fraction, the buffer latched for after it, period, volume, the word in hand, the output sample each has come to), the ring of output samples, the output clock with its servo and the filters | |

A blit whose rows are not all moved or whose time is not over is finished in the tick that saves or loads (savestate/savestate.c sv_take, cart/chip.c blit_all). One that waits
for its DMA, begun or not, is part $2C and waits again after the load; its registers are cells.

## 68000 compatibility

Programs written for a 68000 (games from floppies) meet a 68040 here. Each rule below applies only
while the Amiga vector table holds exec's handler for that exception; a program's own handler gets
its exceptions as on any 68040 (cart/m68k.c).

- MOVE from SR in user mode (allowed on a 68000, a privilege violation from the 68010 on): carried out,
  the program goes on after the instruction.
- RTE of a frame a program built for a 68000 (SR and PC, 6 bytes): when the word a 68040 reads as the
  format is invalid (format error, vector 14), the RTE is finished as a 68000 does it.
- The same frame with a word that reads as format 0 is taken without an exception and leaves the stack
  2 bytes off. The usual way to build it in an interrupt handler (pea d16(pc) / move.w sr,-(sp) and a
  jump: Laser Squad's keyboard interrupt calls its music routine so) is rewritten when the cartridge
  first enters a program's interrupt handler in chip RAM (up to the end of chip RAM: 2 MB, or 4 or 8 MB
  above it; test dmahigh at $40C608): a JSR to a stub that pushes a format 0 word first. The
  console says "68000 interrupt frame built by hand at $...".
- Vectors at address 0: a 68000 program writes its handlers there. When a program has moved VBR
  (SetPatch or 68040.library on Workbench 3.1: the cartridge then uses that table as the Amiga
  table), an exception whose slot at address 0 a program wrote since goes to that handler. Last
  Ninja 3 (CD32) sets $20 and enters supervisor mode with MOVE #$2700,SR in user mode ("Chip set CD32").
  Not when the program set VBR itself, to a table of its own: its handlers are there (UM 8.1) and address 0 is
  its memory (WHDLoad fills it with $CCCCCCCC, which would be taken for a handler).

### CPU Options

Early Startup Control ▸ CPU Options... (cart/m68k.c, chip.c; HWINFO[17] bits 24-27 and HWX[6],
settings block [14] bits 0-3 and 8-10, Automatic bits AUTO_CPUSEL, AUTO_CACHES, AUTO_COMPAT in
autocfg.h):

- CPU: Automatic (the CPU equipped), 68000, 68010, 68EC020, 68020, 68030, 68040; the CPUs above the
  one equipped are ghosted. A CPU below the 68040 changes exec's AttnFlags to that CPU's flags (no FPU
  flags below the 68030; bit 15, exec's private FPU flag, stays). Exec itself still needs the real
  flags (exception frames, CacheControl, FPU context switch): its reads of AttnFlags in its own code
  (10 places in Kickstart 40.063) are pointed at a copy of the real flags in ExecBase->ex_Reserved2
  at resident init, and set back before every reset (cart.S goaway; exec's ColdStart calls
  CacheControl before the cartridge's early hook) and at the early hook. Other modules
  (utility.library, mathieeesingbas.library) and programs see the chosen CPU. Not emulated: the
  instructions a 68000 lacks still run, and the timing stays the 68040's.
- CPU Caches: Automatic (by CPU: 68000/68010 Disabled, 68EC020/68020 Instruction Only, 68030
  Write-Through, 68040 Copyback), Copyback, Write-Through (RAM pages write-through: code a program
  writes is fetched as written once the instruction cache misses), Data Only (write-through, the
  instruction cache off: self-modifying code as on a 68000, except a loop that lies within the first
  six bytes of a half-line, which the 68040 can run from its cache line register with the instruction
  cache off, M68040 UM 4.2; HWProbe COHERENCY measures it), Instruction Only, Disabled. The full
  tables give every RAM page of the layout the mode (memmap.h mm_build). The caches are
  pushed at the end of every disk DMA, where a loader brings in code; exec's CacheControl cannot switch
  on what the setting leaves off. Kickstart's own Boot Options ▸ Disable CPU Caches still switches
  both caches off.
- 68000 Compatibility: Automatic (Enabled), Disabled, Enabled: the rules above.
- Choosing a CPU puts CPU Caches and 68000 Compatibility back on Automatic, which then shows that
  CPU's values. A 68000, 68010 or 68EC020 also turns on 24-bit addressing (memory.md "Memory Options",
  HWX[7] bit 8); Automatic and the other CPUs turn it off. The settings take effect at the next start.
