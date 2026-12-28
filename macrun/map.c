/* The Mac task's address map. User mode gets a root table of its own (68040, 68060: URP), a copy of the system's in which
 * four places differ; everything else, the Mac's RAM too, is as the system has it, so that exec can save the task's
 * registers on the Mac's stack and MacRun and AmigaOS read a Mac program's memory at the program's own addresses.
 *   $0-$1FFF            the Mac's low memory: two pages of MacRun's. AmigaOS's own page 0 (vectors, ExecBase) stays with supervisor mode
 *   $40800000, 1 MB     the copy of the ROM
 *   $50F00000, 256 KB   the Mac's chips: cells of RAM (128 KB, twice)
 * The transparent translation registers (DTT, ITT) are limited to supervisor mode for the task's time: on this port they map the
 * Mac's chips and video, which a Mac program must not reach. Table format: M68040 User's Manual 3.2. */
#include "macrun.h"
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
static u32 phys(u32 a)
{
	u32 d = walk(v[1], a);
	return d ? (d & ~0xFFFu) | (a & 0xFFF) : 0;
}
#define PAGE_RAM 0x39                     /* resident, used, modified, copyback */
static u32 build(u32 arg)
{
	u32 *root = (u32 *)tab_mem, *low = root + 128, *lp = low + 128, *rp = lp + 128, *ip = rp + 128, *pt = ip + 128, i, d;
	(void)arg;
	mmu_read((u32)v);
	if (!(v[0] & 0x8000) || (v[0] & 0x4000)) return 1;       /* no translation, or pages of 8 KB */
	if (!phys(tab_mem)) return 2;
	for (i = 0; i < 128; i++) root[i] = L((v[2] & ~0x1FFu) + i * 4);
	if (!(root[0] & 2)) return 3;
	for (i = 0; i < 128; i++) { low[i] = L((root[0] & ~0x1FFu) + i * 4); rp[i] = ip[i] = 0; }
	if (!(low[0] & 2)) return 4;
	for (i = 0; i < 64; i++) lp[i] = L((low[0] & ~0xFFu) + i * 4);
	for (i = 0; i < LOW_SIZE >> 12; i++) lp[i] = phys(mr_low + (i << 12)) | PAGE_RAM;
	low[0] = phys((u32)lp) | (low[0] & 0xFF & ~4) | 2;
	root[0] = phys((u32)low) | 3;
	for (d = 0; d < ROM_SIZE >> 18; d++, pt += 64) {
		for (i = 0; i < 64; i++) pt[i] = phys(rom_copy + (d << 18) + (i << 12)) | PAGE_RAM;
		rp[(ROM_AT >> 18 & 127) + d] = phys((u32)pt) | 3;
	}
	root[ROM_AT >> 25] = phys((u32)rp) | 3;
	for (i = 0; i < 64; i++) pt[i] = phys(io_cells + ((i & 31) << 12)) | PAGE_RAM;
	ip[IO_AT >> 18 & 127] = phys((u32)pt) | 3;
	root[IO_AT >> 25] = phys((u32)ip) | 3;
	mr_sys.urp = v[2]; mr_mac.urp = phys((u32)root);
	mr_sys.itt0 = v[3]; mr_sys.itt1 = v[4]; mr_sys.dtt0 = v[5]; mr_sys.dtt1 = v[6];
	mr_mac.itt0 = (v[3] & ~0x6000) | 0x2000; mr_mac.itt1 = (v[4] & ~0x6000) | 0x2000;
	mr_mac.dtt0 = (v[5] & ~0x6000) | 0x2000; mr_mac.dtt1 = (v[6] & ~0x6000) | 0x2000;
	cache_push(0);
	return 0;
}
int map_make(void)
{
	u32 r = super(build, 0);
	mlog("map: %d; TC %x SRP %x URP %x ITT %x %x DTT %x %x; task's root %x\n", r, v[0], v[1], v[2], v[3], v[4], v[5], v[6], mr_mac.urp);
	return r == 0;
}
