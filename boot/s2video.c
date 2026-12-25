/* Further displays of the Mac (stage 2; boards.h: the records Picasso96's Mac.card and Hardware Options read), and the
 * display the chip set's picture goes to (Hardware Options, Chip Set Display).
 * The Mac ROM opens the driver of its startup screen only (System 7.1 StartInit.a FROVideo). Each other slot with a
 * video sResource has its card's own driver opened here, as StartInit.a OpensDrvr does, and set through the calls of
 * Video.a: the monitor's resolution, the deepest of 32 and 16 bits, 8 bits where the colour chip is known. What is
 * known then (address, row bytes, size, depth, colour chip) stands in HWX; after the takeover no driver runs.
 * Nothing is written to parameter RAM or to a card's ROM (never cscSetDefaultMode). A display that does not answer as
 * expected is left out with a line in the log, and the start goes on. */
#include "s2video.h"
#include "autocfg.h"
#include "boards.h"
#include "caps.h"
#include "memmap.h"

extern long mac_open_immed(void *pb);      /* stage2.S */
extern void mac_hidecursor(void);
extern int key_down(u32 k);                /* s2prof.c */

#define cscGetMode      2                  /* Status */
#define cscSetMode      2                  /* Video.a */
#define cscSetGamma     4
#define cscSetInterrupt 7

static u8 name[256];                       /* the driver's name (Pascal string) */
static u8 seb[32];                         /* SEBlock (Slots.a) */
static u8 opb[64];                         /* ioParamBlock with ioMix, ioFlags, ioSEBlkPtr (SysEqu.a) */

/* capital hexadecimal digits, as slots and their addresses are written */
static void up(u32 v, int n) { while (n--) putc_("0123456789ABCDEF"[(v >> (4 * n)) & 15]); }

#ifdef RELEASE
#define left_out(slot, why, e) ((void)(slot), (void)(e))
#else
static void left_out(u8 slot, const char *why, long e)
{
	puts_("[s2] Not used: display in slot "); up(slot, 1); puts_(" ("); puts_(why);
	if (e) { puts_(e < 0 ? " -" : " "); dec((u32)(e < 0 ? -e : e)); }
	puts_(")\n");
}
#endif

/* the colour chip by DrSW and DrHW (ROMEqu.a: drSwApple 1; drHwTFB 1, drHwJMFB 25, drHwDAFB $1C, drHwDAFBPDS $1F,
 * drHwJET $29) */
static u32 kind_of(u16 sw, u16 hw)
{
	if (sw != 1) return BRK_NONE;
	switch (hw) {
	case 1: return BRK_TOBY;
	case 25: return BRK_MDC;
	case 0x29: return BRK_JET;
	case 0x1C: case 0x1F: return BRK_DAFB;
	}
	return BRK_NONE;
}
/* DAFB's registers are at $F98002xx: only for a frame buffer in the same space */
static u32 kind_at(u32 kind, u32 p) { return kind == BRK_DAFB && p >> 24 != 0xF9 ? BRK_NONE : kind; }

/* the slot driver of sResource id opened: 0 and its reference number, 1 when the sResource has none, else _Open's error */
static long drvr_open(u8 slot, u8 id, s16 *ref)
{
	u32 i;
	long e;
	for (i = 0; i < sizeof seb; i++) seb[i] = 0;
	for (i = 0; i < sizeof opb; i++) opb[i] = 0;
	for (i = 0; i < sizeof spb; i++) spb[i] = 0;
	SPL(0) = (u32)name; SPL(0x14) = (u32)seb;          /* spResult, spsExecPBlk */
	spb[0x31] = slot; spb[0x32] = id;                  /* spSlot, spId; spExtDev 0 */
	if (slot_call(0x19)) return 1;                     /* sReadDrvrName */
	seb[0] = slot; seb[1] = id;                        /* seSlot, sesRsrcId; seDevice 0 */
	*(u32 *)(seb + 12) = (u32)name;                    /* seIOFileName */
	*(u32 *)(opb + 18) = (u32)name;                    /* ioFileName; ioPermssn, ioMix 0 */
	*(u16 *)(opb + 0x20) = 1;                          /* ioFlags: fMulti */
	*(u32 *)(opb + 0x22) = (u32)seb;                   /* ioSEBlkPtr */
	e = mac_open_immed(opb);
	*ref = *(s16 *)(opb + 24);                         /* ioRefNum */
	return e;
}

/* the display of one slot set and cleared, its record at r, its driver and logical address at drv and log: 1, or 0 when
 * there is none or it is left out */
static int board(u8 slot, volatile u32 *r, s16 *drv, u32 *log)
{
	const struct vmode *v = 0;
	u32 kind, base, p, len, i, m;
	s16 ref = 0;
	long e;
	int k;
	/* the enabled sResources only, the first one: a card's PrimaryInit deletes or disables those of other monitors and
	 * of the monitor's other sizes */
	if (!vm_scan(slot, VMS_ENABLED)) return 0;
	kind = vm_n ? kind_of(vm[0].sw, vm[0].hw) : BRK_NONE;
	for (k = 0; k < vm_n && vm[k].sid == vm[0].sid; k++)
		if (vm[k].fits && (vm[k].d == 32 || vm[k].d == 16 || (vm[k].d == 8 && kind != BRK_NONE)) && (!v || vm[k].d > v->d)) v = &vm[k];
	if (!v) { left_out(slot, "no mode", 0); return 0; }
	e = drvr_open(slot, v->sid, &ref);
	if (e) { if (e == 1) left_out(slot, "no driver", 0); else left_out(slot, "open", e); return 0; }

	vrec_clear();
	*(u16 *)vrec = v->mode;                            /* VDPageInfo: csMode, csData 0, csPage 0 */
	e = vid_call(ref, 1, cscSetMode);
	base = *(u32 *)(vrec + 8);                         /* csBaseAddr */
	vrec_clear();
	vrec[0] = 1;                                       /* csMode, a byte: 1 = the vertical blanking interrupt off */
	vid_call(ref, 1, cscSetInterrupt);                 /* an error is no fault: the cartridge masks the slot interrupts */
	if (e) { left_out(slot, "mode", e); return 0; }

	/* an address outside the RAM, in one piece */
	len = v->row * v->h;
	p = base ? phys(base) : 0;
	i = ck[2 * ck_n - 2] + ck[2 * ck_n - 1];           /* the end of the RAM */
	kind = kind_at(kind, p);
	if (!p || p == 0xFFFFFFFF || p < i || phys(base + len - 1) != p + len - 1 || (v->d == 8 && kind == BRK_NONE)) {
		left_out(slot, "address", 0);
		return 0;
	}
	for (i = 0; i + 4 <= len; i += 4) LM32(base + i) = 0;   /* black: direct colours, and colour 0 of set_clut */
	if (v->d == 8) set_clut(ref, 8, &m);
	else { vrec_clear(); vid_call(ref, 1, cscSetGamma); }   /* VDGammaRecord: csGTable 0, a linear table; an error is no fault */

	*drv = ref; *log = base;
	r[BR_FB] = p; r[BR_ROW] = v->row; r[BR_SIZE] = v->w << 16 | v->h; r[BR_DEPTH] = v->d;
	r[BR_END] = v->vram > v->off ? p + (v->vram - v->off) : 0;
	r[BR_KIND] = kind;
	r[BR_SLOTBASE] = slot ? 0xF0000000 | (u32)slot << 24 : p & 0xFF000000;   /* slot 0: built-in video, in the space of its frame buffer */
	r[BR_SLOT] = slot | (u32)v->sid << 8 | (u32)v->mode << 16;
	r[BR_FLAGS] = 0;
	r[BR_HW] = (u32)v->sw << 16 | v->hw;
	puts_("[s2] display: slot "); up(slot, 1); puts_(" sRsrc "); up(v->sid, 2); puts_(" mode "); up(v->mode, 2);
	puts_(" "); dec(v->w); puts_("x"); dec(v->h); puts_("x"); dec(v->d); puts_(" row "); dec(v->row);
	puts_(" at $"); up(p, 8); puts_(" colours "); dec(kind); puts_("\n");
	return 1;
}

/* Chip Set Display: Second. The first further display (its record r, driver drv, logical address log) becomes the screen of
 * the chip set, and the Mac's main one takes the record, for Picasso96. slot, id, hw, kind: the main one's sResource. */
static void swap(s16 *refnum, u32 *vram_rel, volatile u32 *r, s16 drv, u32 log, u32 slot, u32 id, u32 hw, u32 kind)
{
	u32 p = phys(fb), len = fbrow * fbh, mode, rel, i;
	vrec_clear();
	mode = vid_call(*refnum, 0, cscGetMode) ? 0 : *(u16 *)vrec;
	mac_hidecursor();
	for (i = 0; i + 4 <= len; i += 4) LM32(fb + i) = 0;     /* black, as board() leaves a display */
	if (fbdepth <= 8) set_clut(*refnum, (int)fbdepth, &i);

	rel = r[BR_END] ? r[BR_END] - r[BR_FB] : 0;
	i = r[BR_SIZE];
	r[BR_FB] = p; r[BR_SIZE] = fbw << 16 | fbh; r[BR_END] = *vram_rel ? p + *vram_rel : 0;
	r[BR_SLOTBASE] = slot ? 0xF0000000 | slot << 24 : p & 0xFF000000;
	fb = log; fbw = i >> 16; fbh = i & 0xFFFF; *vram_rel = rel; *refnum = drv;
	i = r[BR_ROW]; r[BR_ROW] = fbrow; fbrow = i;
	i = r[BR_DEPTH]; r[BR_DEPTH] = fbdepth; fbdepth = i;
	caps[CAPS_LONGS + BRD_MAIN] = r[BR_KIND] | (r[BR_SLOT] & 0xFF) << 8;
	r[BR_KIND] = kind; r[BR_SLOT] = slot | id << 8 | mode << 16; r[BR_FLAGS] = BRF_SWAPPED; r[BR_HW] = hw;
	puts_("[s2] Chip Set Display: Second, ");
	dec(fbw); puts_("x"); dec(fbh); puts_("x"); dec(fbdepth); puts_(" at $"); up(phys(fb), 8);
	puts_("; Main for Picasso96, at $"); up(p, 8); puts_("\n");
}

/* Called once vid_setup has set the main screen (vm[] still holds its modes) and before the memory is laid out.
 * refnum, vram_rel: the main screen's driver and its video RAM from the frame buffer on; with Chip Set Display: Second the
 * other display's, as fb, fbrow, fbw, fbh and fbdepth. V held: the chip set's picture stays on the main one. */
void vid_boards(s16 *refnum, const struct cfg *c, u32 *vram_rel)
{
	volatile u32 *x = caps + CAPS_LONGS;
	u32 dce = vid_dce(*refnum), n = 0, log[BRD_MAX], hw, kind;
	s16 drv[BRD_MAX];
	u8 slot, main, id;
	int k;
	if (!dce) return;
	main = LM8(dce + 40); id = LM8(dce + 41);          /* AuxDCE dCtlSlot, dCtlSlotId */
	for (k = 0; k < vm_n && vm[k].sid != id; k++) ;
	hw = k < vm_n ? (u32)vm[k].sw << 16 | vm[k].hw : 0;
	kind = kind_at(kind_of((u16)(hw >> 16), (u16)hw), phys(fb));
	x[BRD_MAIN] = kind | (u32)main << 8;
#ifdef MMA24
	return;
#endif
	/* 24-bit addressing (memmap.h MM_TT1_SUPER): programs do not reach a frame buffer above 16 MB */
	if ((c->memx & MM_A24) && !(c->autom & AUTO_CPUSEL)) return;
	for (slot = 0; slot < 15 && n < BRD_MAX; slot = slot ? slot + 1 : 9)
		if (slot != main && board(slot, x + BRD_FIRST + n * BRD_LONGS, &drv[n], &log[n])) n++;
	x[BRD_COUNT] = n;
	if (!n || !(c->mach & CFG_CHIP2)) return;
	if (key_down(0x09)) puts_("[s2] Chip Set Display: Main (V held)\n");
	else swap(refnum, vram_rel, x + BRD_FIRST, drv[0], log[0], main, id, hw, kind);
}
