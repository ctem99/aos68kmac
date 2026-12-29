/* The Mac task's address map. User mode gets a root table of its own (68040, 68060: URP), a copy of the system's in which
 * four places differ. The Mac's RAM is at the address that AmigaOS has given it, so that exec can save the task's
 * registers on the Mac's stack and the gates read a Mac program's memory at the program's own addresses. The rest of AmigaOS's memory can be
 * read and not written (W in the root and pointer descriptors), so a Mac program that goes astray does not reach it.
 *   $0-$1FFF            the Mac's low memory: two pages of this program's. AmigaOS's own page 0 (vectors, ExecBase) stays with supervisor mode
 *   $40800000, 1 MB     the copy of the ROM
 *   $50F00000, 256 KB   the Mac's chips: cells of RAM (128 KB, twice)
 *   $B80000-$BFFFFF, $DC0000-$DFFFFF  one page of RAM everywhere: the Amiga's chips lie there, and an access of a Mac program that goes astray would be one to them
 * The transparent translation registers (DTT, ITT) are limited to supervisor mode for the task's time: on this port they map the
 * Mac's chips and video, which a Mac program must not reach. Table format: M68040 User's Manual (UM) 3.2.
 *
 * What a real 68040 asks of the tables, and qemu does not show:
 * - One physical page keeps one caching mode at all its addresses (UM 4.4.4: a write-through access to a dirty line is "a system programming error"):
 *   page() takes the mode from the system's own descriptor. With that no cache is pushed when the maps change: the tags are physical (UM 4.1).
 * - No descriptor with U = 0 and M = 1 in a copyback page (addendum of 1998, item 13). These tables lie in ordinary memory: U and M are set in all of
 *   them from the start, so the MMU never writes one (UM table 3-1), and after a change the caches are pushed before the ATCs are flushed.
 * - An invalid descriptor names a physical page that nothing maps (MC68040DE item 12: a MOVE16 there would throw away the dirty line of the page named). */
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
#define NONE  MAP_NONE                 /* invalid, at every level: a physical page that nothing maps (../memmap.h MM_NEVER) */
#define TABLE 0x0B                        /* a table descriptor: resident, used */
/* the descriptor of a page of this program's memory: resident, used, modified, the caching mode as the system has it */
static u32 page(u32 a) { u32 d = walk(v[1], a); return d ? (d & ~0xFFFu) | 0x19 | (d & 0x60) : NONE; }
static u32 table(void *p) { return phys((u32)p) | TABLE; }
/* the system's descriptors for the copies: used, and read only */
static u32 cpt(u32 d) { return d & 2 ? d | 0x0C : NONE; }
static u32 cpp(u32 d) { if ((d & 3) == 2) d = L(d & ~3u); return d & 1 ? d | 0x1C : NONE; }
static u32 *mine_p[128];                   /* the pointer tables of this map */
static u32 idp[256];                      /* the pointer table for it, somewhere in a table's place */
static void ident(u32 *root, u32 *pt)
{
	u32 *q = (u32 *)(((u32)idp + 0x1FF) & ~0x1FFu), i;
	for (i = 0; i < 127; i++) q[i] = NONE;
	q[127] = table(pt);
	root[0x5FFFF000u >> 25] = table(q);
}
/* A write that changes nothing (trap.c away: to the ROM, to what would be RAM on a Mac and is AmigaOS's here) and that has to be made by its own instruction:
 * the page of a, and the next one when a MOVEM may reach it, is a spare one with the same contents for that instruction. a 0: all as it was */
u32 rom_spare;                            /* two pages, and the one for the Amiga's chips */
#define PTRS 6
static u32 *rom_pt, *low_pt, *lend_pt, *lent_e, *ptr[PTRS], lent_n;      /* lent_e: the block that lend_pt stands for; ptr: the pointer tables of this map, by the address's upper 7 bits */
static struct { u32 *p, old; } lent[5];
static void put(u32 *p, u32 d) { lent[lent_n].p = p; lent[lent_n++].old = *p; *p = d; }
static int lend(u32 a, u32 spare)
{
	u32 *p, *e, from = a & ~0xFFFu, i;
	if (a - ROM_AT < ROM_SIZE) { p = rom_pt + ((a - ROM_AT) >> 12); from += rom_copy - ROM_AT; }
	else {
		if (a < LOW_SIZE || a >> 25 >= PTRS || !ptr[a >> 25]) return 0;
		e = ptr[a >> 25] + (a >> 18 & 127);
		if (e == lent_e) p = lend_pt;
		else if (!(a >> 18)) p = low_pt;
		else {
			if ((*e & 6) != 6 || lent_e) return 0;       /* the Mac's own, or a second block */
			for (i = 0; i < 64; i++) lend_pt[i] = cpp(L((*e & ~0xFFu) + i * 4));
			put(e, table(lend_pt)); lent_e = e; p = lend_pt;
		}
		p += a >> 12 & 63;
	}
	for (i = 0; i < 1024; i++) ((u32 *)spare)[i] = (*p & 0x41) == 1 ? L(from + i * 4) : 0;      /* a page of chips is not read */
	put(p, page(spare));
	return 1;
}
int map_lend(u32 a)
{
	int r = 1;
	while (lent_n) { lent_n--; *lent[lent_n].p = lent[lent_n].old; }
	lent_e = 0;
	if (a) {
		r = lend(a, rom_spare);
		if (r && (a - 64) >> 12 != a >> 12) lend(a - 64, rom_spare + 0x1000);
		else if (r && (a + 64) >> 12 != a >> 12) lend(a + 64, rom_spare + 0x1000);
	}
	cache_push(0);
	map_load(mp_cur);
	return r;
}
/* a pointer table of this map for the 32 MB d, at q: read only, as the system has it. What is behind it; 0: no room, or nothing there */
static u32 *pointers(u32 *root, u32 *q, u32 d)
{
	u32 i;
	if ((u32)q + 512 > tab_mem + TAB_SIZE || !(root[d] & 2)) return 0;
	for (i = 0; i < 128; i++) q[i] = cpt(L((root[d] & ~0x1FFu) + i * 4));
	root[d] = table(q); mine_p[d] = q; if (d < PTRS) ptr[d] = q;
	return q + 128;
}
static u32 walk1(u32 *root, u32 a) { return (u32)((a >> 25 ? mine_p[a >> 25] : root + 128) + (a >> 18 & 127)); }      /* the place of a's pointer descriptor in this map */
static u32 build(u32 arg)
{
	u32 *root = (u32 *)tab_mem, *low = root + 128, *lp = low + 128, *rp = lp + 128, *ip = rp + 128, *pt = ip + 128, *q, i, d, e;
	(void)arg;
	mmu_read((u32)v);
	if (!(v[0] & 0x8000) || (v[0] & 0x4000)) return 1;       /* no translation, or pages of 8 KB */
	if (!phys(tab_mem)) return 2;
	for (i = 0; i < 128; i++) root[i] = cpt(L((v[2] & ~0x1FFu) + i * 4));
	if (!(root[0] & 2)) return 3;
	for (i = 0; i < 128; i++) { low[i] = cpt(L((root[0] & ~0x1FFu) + i * 4)); rp[i] = ip[i] = NONE; }
	if (!(low[0] & 2)) return 4;
	for (i = 0; i < 64; i++) lp[i] = cpp(L((low[0] & ~0xFFu) + i * 4));
	for (i = 0; i < LOW_SIZE >> 12; i++) lp[i] = page(mp_low + (i << 12));
	low[0] = table(lp); low_pt = lp;
	root[0] = table(low); ptr[0] = low;
	rom_pt = pt;
	for (d = 0; d < ROM_SIZE >> 18; d++, pt += 64) {
		for (i = 0; i < 64; i++) pt[i] = page(rom_copy + (d << 18) + (i << 12)) | 4;      /* read only */
		rp[(ROM_AT >> 18 & 127) + d] = table(pt);
	}
	root[ROM_AT >> 25] = table(rp);
	io_pt = pt;
	for (i = 0; i < 64; i++) pt[i] = page(io_cells + ((i & 31) << 12));
	ip[IO_AT >> 18 & 127] = table(pt);
	root[IO_AT >> 25] = table(ip);
	for (i = 0, pt += 64; i < 63; i++) pt[i] = NONE;              /* $5FFFF000: the machine's identity register, a cell of RAM */
	pt[63] = page(io_cells + 0x1F000);
	ident(root, pt);
	for (i = 0, pt += 64; i < 64; i++) pt[i] = page(rom_spare + 0x2000);
	low[0xB80000 >> 18] = low[0xBC0000 >> 18] = low[0xDC0000 >> 18] = table(pt);
	lend_pt = pt += 64;
	/* the Mac's RAM and picture: whole blocks of 256 KB */
	e = (ram_base + ram_blocks * 0x40000 - 1) >> 25; q = (u32 *)(((u32)pt + 0x100 + 0x1FF) & ~0x1FFu);
	for (d = 1; d < PTRS; d++) ptr[d] = 0;
	for (d = ram_base >> 25; d <= e; d++) {
		if (d && !(q = pointers(root, q, d))) return 5;
		for (i = 0; i < 128; i++) if ((d << 25 | i << 18) - ram_base < ram_blocks * 0x40000) (d ? q - 128 : low)[i] &= ~4u;
	}
	/* the picture's blocks: page tables of the Mac task's own, whose modified bits changes.c looks at and clears; used from the start, as all others */
	for (d = fb_base & ~0x3FFFFu, i = 0; d < fb_base + fb_bpr * fb_h && i < PIC_TABS; d += 0x40000, i++) {
		u32 *w = (u32 *)walk1(root, d), k;
		if ((u32)(q + 64) > tab_mem + TAB_SIZE) return 5;
		for (k = 0; k < 64; k++) if (!(q[k] = walk(v[2], d + (k << 12)))) return 6; else q[k] = (q[k] & ~0x10u) | 8;
		pic_tab[i] = (u32)q; pic_tab_p[i] = phys((u32)q); *w = table(q); q += 64;
	}
	/* a pointer table of this map also for what lies below them, as far as there is room (lend) */
	q = (u32 *)(((u32)q + 0x1FF) & ~0x1FFu);
	for (d = 1; d < ram_base >> 25 && d < PTRS && q && root[d] & 2; d++) q = pointers(root, q, d);
	mp_sys.urp = v[2]; mp_mac.urp = phys((u32)root); mp_rlo = ram_base + 512;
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
