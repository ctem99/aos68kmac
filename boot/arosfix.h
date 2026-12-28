/* arosfix.h: the places in the AROS ROM (aros-rom.bin for $F80000, aros-ext.bin for $E00000) that stage 2 changes in its copy
 * (stage2.c aros_patch), each found by its words, in every build alike. The image tool reads the same tables (aros.py places)
 * and refuses a ROM that lacks one of the places.
 * aros.py reads: the tables between their braces, comments left out; AF_PLACE, in front of an entry: the place's name and how
 * often it is there; numbers, AF_ALL, AF_ANY and "|"; AROS_ROOM. */
#ifndef AROSFIX_H
#define AROSFIX_H
/* bytes at the end of the first 512 KB, all $FF, that stage 2 puts its own code in (stage2.S aros_blob) */
#define AROS_ROOM 0x200
#ifndef __ASSEMBLER__
#define AF_PLACE(name, times)
/* Each entry: the pattern's length (| AF_ALL: every occurrence, else the first), its words (AF_ANY: any word),
 * the number of changes, then (index, word) for each. */
#define AF_ALL 0x8000u
#define AF_ANY 0xFFFFu
static const u16 aros_fix[] = {
	/* kernel.resource's Timer_Init (arch/m68k-amiga/kernel/kernel_timer.c) waits twice for CIA-A's TOD to tick, before
	 * any resident's init; the cartridge's TOD runs from the VIA1 tick, which vecs_init starts later. The waits
	 * ("move.b $BFE801,d0; cmp.b d1,d0; beq.s") lose their branch: PowerSupplyFrequency then comes from whatever
	 * timer A reads. */
	AF_PLACE("kernel.resource, the waits for CIA-A's TOD", 2)
	AF_ALL | 5, 0x1039, 0x00BF, 0xE801, 0xB001, 0x67F6, 1, 4, 0x4E71,
	/* its DebugPutChar ("link a5,#0; move.l d2,-(sp); move.l 8(a5),d2; moveq #10,d0" and the TBE poll of SERDATR):
	 * "jmp $F00008.l", the cartridge's console (cart.S aros_putc_slot, cart/devices/romdev.c aros_putc) */
	AF_PLACE("kernel.resource, DebugPutChar", 1)
	19, 0x4E55, 0x0000, 0x2F02, 0x242D, 0x0008, 0x700A, AF_ANY, AF_ANY, AF_ANY, AF_ANY, AF_ANY, AF_ANY, AF_ANY, AF_ANY,
	AF_ANY, AF_ANY, 0x3039, 0x00DF, 0xF018, 3, 0, 0x4EF9, 1, 0x00F0, 2, 0x0008,
	/* expansion.library's ConfigChain (arch/m68k-amiga/expansion/configchain.c) reads Zorro III configuration space
	 * at $FF000000 when AttnFlags has AFF_ADDR32 ("move.w AttnFlags(a0),d5; andi.w #$2000,d5; move.l #$FF000000,d3;
	 * move.l #$E80000,d4"): on the Mac that address is TT1's, NuBus slot space, and the read faults. maybeZ3 becomes 0
	 * ("moveq #0,d5; nop"): Zorro II space only, as Kickstart 3.1 on an A1200. */
	AF_PLACE("expansion.library, ConfigChain", 1)
	10, 0x3A28, 0x0128, 0x0245, 0x2000, 0x263C, 0xFF00, 0x0000, 0x283C, 0x00E8, 0x0000, 2, 2, 0x7A00, 3, 0x4E71,
	/* and its findmbram (the same file) scans $01000000-$7F000000 for motherboard RAM ("move.w AttnFlags(a0),d0;
	 * btst #1,d0; beq.w out; andi.w #$2002,d0; cmpi.w #2,d0"): through TT0 that reaches the Mac's I/O at $50000000.
	 * The beq.w becomes bra.w: the cartridge adds the RAM above 16 MB itself. */
	AF_PLACE("expansion.library, findmbram", 1)
	10, 0x3028, 0x0128, 0x0800, 0x0001, 0x6700, AF_ANY, 0x0240, 0x2002, 0x0C40, 0x0002, 1, 4, 0x6000,
	/* cpu_detect (arch/m68k-amiga/boot/cpu_detect.S) sets ITT1 = 0, DTT0 = $0000E040, DTT1 = ITT0 = $00FFE000, which
	 * leaves the cartridge's mappings behind (the first exception after them was a double fault): the four MOVECs
	 * become NOPs, as Kickstart's in cart/vecs.c patch_ttregs */
	AF_PLACE("cpu_detect, the transparent translation registers", 1)
	14, 0x4E7B, 0x0005, 0x203C, 0x0000, 0xE040, 0x4E7B, 0x0006, 0x203C, 0x00FF, 0xE000, 0x4E7B, 0x0007, 0x4E7B, 0x0004,
	8, 0, 0x4E71, 1, 0x4E71, 5, 0x4E71, 6, 0x4E71, 10, 0x4E71, 11, 0x4E71, 12, 0x4E71, 13, 0x4E71,
	0 };
/* cia.resource's two reads of ICR ("move.b $D00(a0),dN; andi.b #$1F,dN", N = 0, 1), which stage 2 makes "jsr aicr_dN.l; nop"
 * (stage2.S): 4 words each, dN's entry the N-th */
static const u16 aros_icr[2][4] = {
	AF_PLACE("cia.resource, the read of ICR into D0", 1)
	{ 0x1028, 0x0D00, 0x0200, 0x001F },
	AF_PLACE("cia.resource, the read of ICR into D1", 1)
	{ 0x1228, 0x0D00, 0x0201, 0x001F } };
/* RomTags disabled (RT_MATCHWORD cleared, as cart/devices/romdev.c does for Kickstart's): mmu (on a 68040 AROS builds
 * its own MMU tables, which replaced the cartridge's: double fault), and in the extension image audio.device and
 * battclock.resource, which the cartridge's replace (trackdisk.device: romdev.c's list) */
static const char aros_off[][20] = { "mmu", "audio.device", "battclock.resource", "" };       /* no pointers: position independent */
/* RomTag that the DFn: mount takes over, in the first 512 KB (stage2.S dfm_init) */
static const char aros_mount[] = "trackdisk.device";
#endif
#endif
