/* The Mac task's address map. User mode gets a root table of its own (68040, 68060: URP), a copy of the system's in which
 * four places differ. The Mac's RAM is at the address that AmigaOS has given it, so that exec can save the task's
 * registers on the Mac's stack and the gates read a Mac program's memory at the program's own addresses. The rest of AmigaOS's memory can be
 * read and not written (W in the root and pointer descriptors), so a Mac program that goes astray does not reach it.
 *   $0-$1FFF            the Mac's low memory: two pages of this program's. AmigaOS's own page 0 (vectors, ExecBase) stays with supervisor mode
 *   $40800000, 1 MB     the copy of the ROM
 *   $50F00000, 256 KB   the Mac's chips: cells of RAM (128 KB, twice)
 * The transparent translation registers (DTT, ITT) are limited to supervisor mode for the task's time: on this port they map the
 * Mac's chips and video, which a Mac program must not reach. Table format: M68040 User's Manual 3.2. */
#include "macprog.h"
u32 rom_copy, io_cells, tab_mem;
static u32 v[7];                          /* TC, SRP, URP, ITT0, ITT1, DTT0, DTT1 */

/* the page descriptor of a in the tables at root, 0: none */
static u32 walk(u32 root, u32 a)
{
	u32 d = L((root & ~0x1FFu) + (a >> 25) * 4);
	if (!(d & 2)) return 0;
	d = L((d & ~0x1FFu) + (a >> 18 & 127) * 4);
	if (!(d & 2)) return 0;
	d = L((d & ~0xFFu) + (a >> 12 & 63) * 4);
	if ((d & 3) == 2) d = L(d & ~3u);
	return d & 1 ? d : 0;
}
u32 *io_pt;
u32 phys(u32 a)
{
	u32 d = walk(v[1], a);
	return d ? (d & ~0xFFFu) | (a & 0xFFF) : 0;
}
#define PAGE_RAM 0x39                     /* resident, used, modified, copyback */
static u32 idp[256];                      /* the pointer table for it, somewhere in a table's place */
static void ident(u32 *root, u32 *pt)
{
	u32 *q = (u32 *)(((u32)idp + 0x1FF) & ~0x1FFu), i;
	for (i = 0; i < 127; i++) q[i] = 0;
	q[127] = phys((u32)pt) | 3;
	root[0x5FFFF000u >> 25] = phys((u32)q) | 3;
}
/* a write to the ROM changes nothing on a Mac, and programs make some (through the handle at address 0, which points there). The page of
 * the ROM at a is a spare one for one instruction (on 1), or the ROM's again */
u32 rom_spare;
static u32 *rom_pt, lent, lent_d;
void rom_lend(u32 a, int on)
{
	u32 i = (a - ROM_AT) >> 12;
	if (lent) rom_pt[lent - 1] = lent_d;
	lent = 0;
	if (on) {
		lent = i + 1; lent_d = rom_pt[i];
		for (i = 0; i < 1024; i++) ((u32 *)rom_spare)[i] = L(rom_copy + ((a - ROM_AT) & ~0xFFFu) + i * 4);
		rom_pt[lent - 1] = phys(rom_spare) | PAGE_RAM;
	}
	cache_push(0);
	map_load(mp_cur);
}
static u32 build(u32 arg)
{
	u32 *root = (u32 *)tab_mem, *low = root + 128, *lp = low + 128, *rp = lp + 128, *ip = rp + 128, *pt = ip + 128, i, d;
	(void)arg;
	mmu_read((u32)v);
	if (!(v[0] & 0x8000) || (v[0] & 0x4000)) return 1;       /* no translation, or pages of 8 KB */
	if (!phys(tab_mem)) return 2;
	for (i = 0; i < 128; i++) root[i] = L((v[2] & ~0x1FFu) + i * 4) | 4;
	if (!(root[0] & 2)) return 3;
	for (i = 0; i < 128; i++) { low[i] = L((root[0] & ~0x1FFu) + i * 4) | 4; rp[i] = ip[i] = 0; }
	if (!(low[0] & 2)) return 4;
	for (i = 0; i < 64; i++) lp[i] = L((low[0] & ~0xFFu) + i * 4) | 4;
	for (i = 0; i < LOW_SIZE >> 12; i++) lp[i] = phys(mp_low + (i << 12)) | PAGE_RAM;
	low[0] = phys((u32)lp) | 3;
	root[0] = phys((u32)low) | 3;
	rom_pt = pt;
	for (d = 0; d < ROM_SIZE >> 18; d++, pt += 64) {
		for (i = 0; i < 64; i++) pt[i] = phys(rom_copy + (d << 18) + (i << 12)) | PAGE_RAM | 4;      /* read only */
		rp[(ROM_AT >> 18 & 127) + d] = phys((u32)pt) | 3;
	}
	root[ROM_AT >> 25] = phys((u32)rp) | 3;
	io_pt = pt;
	for (i = 0; i < 64; i++) pt[i] = phys(io_cells + ((i & 31) << 12)) | PAGE_RAM;
	ip[IO_AT >> 18 & 127] = phys((u32)pt) | 3;
	root[IO_AT >> 25] = phys((u32)ip) | 3;
	for (i = 0, pt += 64; i < 63; i++) pt[i] = 0;                 /* $5FFFF000: the machine's identity register, a cell of RAM */
	pt[63] = phys(io_cells + 0x1F000) | PAGE_RAM;
	root[0x5FFFF000 >> 25] = 0;
	ident(root, pt);
	/* the Mac's RAM and picture: whole blocks of 256 KB */
	for (d = ram_base >> 25, pt += 64; d <= (ram_base + ram_blocks * 0x40000 - 1) >> 25; d++) {
		u32 *q = d ? pt : low;
		if (d) { pt = (u32 *)(((u32)pt + 0x1FF) & ~0x1FFu); q = pt; pt += 128; for (i = 0; i < 128; i++) q[i] = L((root[d] & ~0x1FFu) + i * 4) | 4; root[d] = phys((u32)q) | 3; }
		for (i = 0; i < 128; i++) if ((d << 25 | i << 18) - ram_base < ram_blocks * 0x40000) q[i] &= ~4u;
		/* the picture's blocks: page tables of the Mac task's own, whose modified bits changes.c looks at and clears */
		for (i = 0; i < 128; i++) {
			u32 a = d << 25 | i << 18, k, n = (a - (fb_base & ~0x3FFFFu)) >> 18;
			if (n >= PIC_TABS || a >= fb_base + fb_bpr * fb_h) continue;
			if ((u32)(pt + 64) > tab_mem + 0x2000) return 5;
			for (k = 0; k < 64; k++) if (!(pt[k] = walk(v[2], a + (k << 12)) & ~0x10u)) return 6;
			pic_tab[n] = (u32)pt; pic_tab_p[n] = phys((u32)pt);
			q[i] = pic_tab_p[n] | 3; pt += 64;
		}
	}
	mp_sys.urp = v[2]; mp_mac.urp = phys((u32)root);
	mp_sys.itt0 = v[3]; mp_sys.itt1 = v[4]; mp_sys.dtt0 = v[5]; mp_sys.dtt1 = v[6];
	mp_mac.itt0 = (v[3] & ~0x6000) | 0x2000; mp_mac.itt1 = (v[4] & ~0x6000) | 0x2000;
	mp_mac.dtt0 = (v[5] & ~0x6000) | 0x2000; mp_mac.dtt1 = (v[6] & ~0x6000) | 0x2000;
	cache_push(0);
	return 0;
}
int map_make(void)
{
	u32 r = super(build, 0);
	mlog("map: %d; TC %x SRP %x URP %x ITT %x %x DTT %x %x; task's root %x\n", r, v[0], v[1], v[2], v[3], v[4], v[5], v[6], mp_mac.urp);
	return r == 0;
}
