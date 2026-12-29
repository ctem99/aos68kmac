/* The started Mac OS as a file. */
#include "macprog.h"
#define MT ((u32)mac_task)
static u32 taken, keep;
/* the started Mac OS kept as a file, and taken from it instead of a start: the pages of the Mac's RAM, low memory and chip cells that are not
 * empty, the task's kept registers (they lie on its stack) and this program's own state of the Mac. It fits the same ROM, System and settings, the same
 * addresses of the Mac's RAM and of this program (its drivers are called from the Mac's memory): head[] */
#define IMG "SYS:MacImage"
static u32 img_h[16];
static void img_head(u32 *h)
{
	u32 i, c = 0;
	for (i = 0; i < 16; i++) h[i] = 0;
	for (i = 0; i < ROM_SIZE; i += 1024) c = (c << 1 | c >> 31) + L(rom_copy + i);
	h[0] = 0x4D414331; h[1] = ram_base; h[2] = ram_size; h[3] = (u32)drv_disk; h[4] = c; h[5] = vols[0].blocks;
}
static u32 img_pages(void) { return (mp_low + LOW_SIZE - ram_base) >> 12; }                /* RAM with the picture, low memory */
static void image_save(void)
{
	u32 fh = dos(-30, (u32)IMG, 1006, 0), i, k, n = 0, a;
	if (!fh) return;
	img_head(img_h); img_h[6] = L(MT + 54); img_h[7] = mp_usp; img_h[8] = mp_srh; img_h[9] = B(io_cells + 0x1C00) << 8 | B(io_cells + 0x1A00);
	dos(-48, fh, (u32)img_h, 64);
	for (i = 0; i < img_pages(); i++) {
		a = ram_base + (i << 12);
		for (k = 0; k < 4096 && !L(a + k); k += 4) ;
		if (k < 4096) { dos(-48, fh, (u32)&i, 4); dos(-48, fh, a, 4096); n++; }
	}
	i = ~0u; dos(-48, fh, (u32)&i, 4); dos(-48, fh, io_cells, IO_SIZE / 2);
	dos(-36, fh, 0, 0);
	mlog("image: %d pages kept, Ticks %d\n", n, L(mp_low + 0x16A));
}
int image_load(void)
{
	u32 fh = dos(-30, (u32)IMG, 1005, 0), h[16], i, n = 0;
	if (!fh) return 0;
	img_head(h);
	if (dos(-42, fh, (u32)img_h, 64) != 64) i = 99; else for (i = 0; i < 6 && img_h[i] == h[i]; i++) ;
	if (i < 6 || i == 99) { mlog("image: of another start (%d: %x, %x)\n", i, img_h[i & 7], h[i & 7]); dos(-36, fh, 0, 0); return 0; }
	while (dos(-42, fh, (u32)&i, 4) == 4 && i < img_pages()) { dos(-42, fh, ram_base + (i << 12), 4096); n++; }
	dos(-42, fh, io_cells, IO_SIZE / 2);
	dos(-36, fh, 0, 0);
	mlog("image: %d pages taken, Ticks %d\n", n, L(mp_low + 0x16A));
	return taken = 1;
}
void image_resume(void) { L(MT + 54) = img_h[6]; mp_usp = img_h[7]; mp_srh = img_h[8]; mp_go = 1; }
static const char *image_open(const struct args *a) { keep = a->keep; return 0; }
static void image_tick(u32 n) { if (!taken && keep && n >= keep * 60 && !mp_host && !(mp_srh & 7)) { keep = 0; image_save(); } }
const struct part image_part = { image_open, 0, image_tick, 0 };
