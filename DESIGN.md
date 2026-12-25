# aos68kmac: design decisions

Each entry states what holds now and why. How it works in detail: the code named, and boot/README.md.

## D1. AmigaOS without an Amiga chipset; the display from the Mac's video hardware

- A 68k Mac has no OCS, ECS or AGA chipset. AmigaOS runs on an emulated one, and its display comes from the Mac's
  own video hardware.
- No AmigaOS release is a condition. A volume and a Kickstart file are judged by their contents, and the port's
  additions are fitted to them.
- Two display paths stand side by side (D5): native Amiga screens from the emulated chipset, and RTG screens drawn
  by Picasso96 2.0 with the port's Mac.card in the Mac's frame buffer.
- The MacroSystem DraCo (AmigaOS on 68k hardware that is not an Amiga) is an analogy, not a template. Its extension
  ROM makes graphics.library's blitter, copper and sprite calls no-ops and shows everything through an RTG system.

## D2. Custom chips and CIAs as protected pages under the 68040 MMU

- Why: exec's interrupt model is Paula's INTENA/INTREQ (exec/interrupts.asm). DISABLE/ENABLE write $DFF09A
  directly (exec/ables.i 33-61) and are compiled into ROM modules and applications. Cause() works through an
  INTREQ bit (tasks.asm 822). Interrupt servers expect A0 = $DFF000 (interrupts.asm 1115). The registers
  therefore exist at their Amiga addresses, and no code is patched. tools/hwscan.py and hwscan2.py list
  where the Kickstart 3.1 source touches the custom chips and CIAs, per module.
- The custom page $DFF000 and the CIA pages $BFE000/$BFD000 are RAM cells, mapped invalid: a read raises an access
  fault that brings VPOSR/VHPOSR to the beam's position, or the CIAs' timers and TODs to their counts, at that moment
  and lets the instruction read the cells once. A write raises an access fault (format $7 frame); the handler
  completes the pending write-backs through custom_write() and cia_write(), which give the registers their
  hardware meaning (boot/cart/chip.c, vecs.c). A MOVEM to a page runs once with the page writable under
  trace, and the changed cells are replayed. Kickstart's own CIA reads go through the cells' alias pages
  (boot/docs/cartridge.md "The CIAs' registers").
- Interrupts: the Mac sources (VIA1 tick, SCC, sound chip) arrive on the cartridge's own vector
  table (boot/cart/vbr.c) and set bits of a software INTREQ. Enabled bits are delivered through exec's
  IntVects as Amiga interrupt levels. exec is the stock one; there is no Mac variant of exec.
- INTENA and INTREQ writes take the trap, except Kickstart's: DISABLE and ENABLE, which the early hook rewrites
  to stubs, and the others, which are Line-A sites (D4).

## D3. The Mac layer as a cartridge at $F00000, Kickstart at $F80000, both in RAM

- Why: exec scans $F00000-$F7FFFF for RomTags (romconstants.i CART_LOWER/CART_UPPER, coldstart.asm
  1043-1059) and, when the word at $F00000 is $1111, jumps to $F00002 early in its cold start
  (coldstart.asm 428-441). The Mac layer needs no change to exec: it is $1111, a JMP to the early hook and
  residents with RomTags (boot/cart/cart.S).
- The Kickstart is an unchanged ROM image, copied to RAM at $F80000: the one built into the disk image, or a file of
  Devs/Kickstarts chosen in the Early Startup Control (boot/docs/bootmenu.md "Kickstart files"). A file is accepted
  or refused by its contents.
- Changes are made to the RAM copy only, at load time. The RomTags of modules replaced by Mac-native ones
  (battclock.resource, audio.device, bootmenu, trackdisk.device) and of modules for hardware that a Mac lacks
  (scsi.device, card.resource, carddisk.device) are disabled by name (boot/cart/devices/romdev.c). The 4 KB pages
  wholly inside them become fast RAM (boot/docs/memory.md). exec's MOVECs to the TT registers are made NOPs by the
  early hook, register write sites are rewritten (D4), and the checksum is refitted at a ColdReboot.
- Mac-native modules are residents of the cartridge (boot/cart/devices/, scsi.c, floppy/), under the
  Kickstart module's name where they replace one.
- $F00000-$FFFFFF is one 1 MB block of physical RAM: cartridge, register cells, MMU tables, handoff page and
  Kickstart. Layout and placement: boot/memmap.h. Mac I/O and video are reached through the TT registers,
  noncachable serialized.
- Toolchain: m68k-elf-gcc and GNU as for everything, the Early Startup Control fork of the v40 bootmenu.c
  included. No 3.1 module is rebuilt with Commodore's tools. For a byte-exact rebuild of a 3.1 assembler
  module, tools/asm-eval/ holds the route: CAPE 2.52 with hx68's immediate encodings as a source pre-pass,
  and vasm for the lines CAPE rejects. Of the 16 machine-independent exec sources, 11 come out identical to
  Commodore's hx68 objects; the other 5 shipped objects (memory, sad, semaphores, devices, interrupts) come
  from another source revision. hx68 itself is not available.

## D4. Loading by boot blocks under the Mac ROM; interrupt switches stay on the trap

- The Mac ROM boots the disk as it boots a Mac OS disk: the driver partition, then the boot blocks
  (stage 1), which load stage 2. Stage 2 reads the machine facts through the ROM, turns unsupported Macs
  back to the ROM, builds the memory layout and the boot tables, takes the machine over, copies the
  cartridge and Kickstart into the block and jumps to $F800D2 (boot/stage1.S, gate.c, stage2.c). Why: no
  Mac OS is needed on the disk.
- A Mac OS application as loader is not built. It is planned as an installation route that needs no
  repartitioning: a System 7 application that starts the loader and Kickstart from its folder.
- The qemu q800 -kernel bench stays the fast path for development.
- The Kickstart's register write sites are rewritten at load time by the early hook (boot/cart/vecs.c vecs_early), so
  that they take no trap (D2), in three ways:
  - DISABLE and ENABLE (`move.w #imm,$DFF09A`) become a JSR to intena_off or intena_on and a NOP (boot/cart/cart.S).
  - MOVE and CLR to a plain register, one whose cell is the whole write (boot/cart/chip.c cus_plain; the display's
    registers are not among them, for the line a write falls on counts), write through the register cells' alias $DFE000.
    One word changes for each site.
  - MOVE to a register with side effects becomes a Line-A site: one word, and the A-line exception carries the write
    out (vecs.c ks_aline, cart.S aline_hook).
  A CLR to a register with side effects and a "(An)" source stay on the trap. The sites are found in each ROM image by
  the same rules (boot/kssites.py for the built-in Kickstart, boot/kickfile/kssites.h for a file); a write that they do not find
  takes the trap. Counts and details: boot/docs/cartridge.md.
- Open as speed measures: lazy masking (the cell's page write protected only while a Mac interrupt is pending),
  and the same rewrites for loaded programs through a LoadSeg hook, the places found while the
  program runs, with no list per game.

## D5. The chipset in software, Picasso96 for speed, no chipset hardware

1. Virtual chipset (boot/cart/): register writes are emulated at the D2 trap. Blits run at once in software,
   the copper list is interpreted per frame, and the renderer converts the bitplanes in chip RAM to the Mac
   frame buffer. OCS, ECS, AGA (with Akiko where there is a CD-ROM drive), CD32 (AGA with Akiko) and SAGA (AGA with its chunky plane) are presented; the choice is made in Hardware Options, and AGA is the
   build default.
   - Chip RAM is ordinary Mac RAM and VRAM holds only the converted frame, so VRAM size does not limit the
     Amiga modes. The limits are CPU time per converted pixel and VRAM write bandwidth.
   - The OS offers AGA screen modes only after SetPatch has called SetChipRev (graphics/c/great.c); a
     program that drives the AGA registers itself needs no SetPatch.
   - Cycle-exact raster timing is not reproduced.
2. RTG: Picasso96 2.0 with Mac.card (boot/p96/) in the Mac's own display modes, 8, 16 and 32 bits.
   graphics.library is not patched to draw into the frame buffer.
3. A real chipset on an FPGA card in the processor direct slot: an idea only, not planned.

## D6. The test volume from the original disks

- The test volume is installed from the six original Workbench disk images by scripts, not by hand, so
  that it can be made again byte for byte. Steps, deviations and check values: boot/docs/bench.md "Test volume".
