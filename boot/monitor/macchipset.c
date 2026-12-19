/* MacChipset: a monitor driver for AmigaOS 3.1 with modes of the Mac displays' sizes (DEVS:Monitors/MacChipset;
 * docs/cartridge.md "The Mac display's own monitor driver"; analysis/possibilities.md CN15). S:Startup-Sequence runs it
 * with the other files of DEVS:Monitors. The chip set draws the modes; Picasso96's modes ("Mac:") are the card's.
 *
 * After the 3.1 source (v40_src/workbench/monitors: addmonitor.c AddMonitor, InitMonitor, db_avail, BindNames;
 * makeentry.c do_db_startup; monitorstuff.h; multiscan.h), with these differences:
 *  - a monitor per size, each with its own totals: the running Mac mode's size, read from the Kickstart extension
 *    (RTGINFO[3], [4]), and the sizes of ../p96/macmodes.h that fit in it; the totals follow from the size (struct geo,
 *    geometry()); the sources have them as constants of one monitor;
 *  - two modes a monitor: 35 ns pixels (super-hires, the only pixels a Mac-sized line has room for), not interlaced, with
 *    as many planes as the chip set fetches at 35 ns (2 on ECS, 8 on AGA with 4x fetches), and the same with HAM (HAM8;
 *    not available below 4x fetches);
 *  - VERTB at the Mac display's frame rate where the totals' own rate is lower (line_time());
 *  - no tool types for the totals and blanking positions: they tune a real monitor, and the Mac's display has its own;
 *  - no genlock test (the port has none: docs/cartridge.md "ERSY").
 * Where no such extension runs (a real Amiga) nothing is added. Return code 0, 5 when no monitor was added (the
 * reason on the Shell), 20 without the libraries, as addmonitor.c's. Library calls by register (v40/fd); NDK v40 headers
 * and internal/ for the structures; one HUNK_CODE with RELOC32 (p96/elf2hunk.py). Built by "make macchipset", installed by
 * monitor/install.py. */
#include <exec/types.h>
#include <exec/memory.h>
#include <dos/dosextens.h>
#include <graphics/displayinfo.h>
#include <graphics/gfxbase.h>
#include <graphics/gfxnodes.h>
#include <graphics/modeid.h>
#include <graphics/monitor.h>
#include <graphics/view.h>
#include <internal/displayinfo_internal.h>
#include <internal/vp_internal.h>
#include "../cart/diag.h"
#include "macchipset.h"

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef int s32;

#define RTGINFO ((volatile u32 *)0x00F7F100)
#define RI_W 3                                   /* cart/vecs.c: the running Mac mode's width and height */
#define RI_H 4

static const char ver[] __attribute__((used)) = "$VER: MacChipset 40.2 (19.12.2026)";

/* ---- entry and library calls (amiga/loadrecords.c) ---- */
s32 mc_main(void);
__asm__(
	"\t.section .text.entry,\"ax\"\n"
	"\t.globl\t_start\n"
	"_start:\n"
	"\tmovem.l\t%d2-%d7/%a2-%a6, -(%sp)\n"
	"\tjsr\tmc_main\n"
	"\tmovem.l\t(%sp)+, %d2-%d7/%a2-%a6\n"
	"\trts\n"
	"\t.text\n"
	/* u32 lc(base, lvo, d0, d1, d2, a0, a1) */
	"\t.globl\tlc\n"
	"lc:\n"
	"\tmovem.l\t%d2-%d7/%a2-%a6, -(%sp)\n"
	"\tmove.l\t48(%sp), %a6\n"
	"\tmove.l\t52(%sp), %d7\n"
	"\tmovem.l\t56(%sp), %d0-%d2/%a0-%a1\n"
	"\tjsr\t0(%a6, %d7.l)\n"
	"\tmovem.l\t(%sp)+, %d2-%d7/%a2-%a6\n"
	"\trts\n");
u32 lc(void *base, s32 lvo, u32 d0, u32 d1, u32 d2, u32 a0, u32 a1);
static void *SysBase, *DOSBase;
static struct GfxBase *GfxBase;
#define EX(lvo, d0, d1, a0, a1)     lc(SysBase, lvo, (u32)(d0), (u32)(d1), 0, (u32)(a0), (u32)(a1))
#define GF(lvo, d0, d1, d2, a0, a1) lc(GfxBase, lvo, (u32)(d0), (u32)(d1), (u32)(d2), (u32)(a0), (u32)(a1))
#define Forbid()               EX(-132, 0, 0, 0, 0)
#define Permit()               EX(-138, 0, 0, 0, 0)
#define AllocMem(n, f)         EX(-198, n, f, 0, 0)
#define FreeMem(p, n)          EX(-210, n, 0, 0, p)
#define AddHead(l, n)          EX(-240, 0, 0, l, n)
#define FindTask(n)            EX(-294, 0, 0, 0, n)
#define GetMsg(p)              EX(-372, 0, 0, p, 0)
#define ReplyMsg(m)            EX(-378, 0, 0, 0, m)
#define WaitPort(p)            EX(-384, 0, 0, p, 0)
#define CloseLibrary(b)        EX(-414, 0, 0, 0, b)
#define OpenLibrary(n, v)      EX(-552, v, 0, 0, n)
#define PutStr(s)              lc(DOSBase, -948, 0, (u32)(s), 0, 0, 0)
#define GfxNew(t)              GF(-660, t, 0, 0, 0, 0)
#define GfxFree(p)             GF(-666, 0, 0, 0, p, 0)
#define OpenMonitor(n, id)     GF(-714, id, 0, 0, 0, n)
#define CloseMonitor(m)        GF(-720, 0, 0, 0, m, 0)
#define FindDisplayInfo(id)    GF(-726, id, 0, 0, 0, 0)
/* (handle, buffer, size, tag, display ID); the last two are private (addmonitor.c's "#pragma libcall" lines: 2e8, 2ee) */
#define GetDisplayInfoData(h, b, n, t, id) GF(-756, n, t, id, h, b)
#define AddDisplayInfoData(h, b, n, t, id) GF(-744, n, t, id, h, b)
#define SetDisplayInfoData(h, b, n, t, id) GF(-750, n, t, id, h, b)

/* ---- strings ---- */
enum { S_NO_EXT, S_SMALL, S_NO_MEM, S_NOT_ADDED, S_END };
static const char *const str[] = {
	[S_NO_EXT] = "no Kickstart extension with a Mac display",
	[S_SMALL] = "the Mac display's size is out of the chip set's range",
	[S_NO_MEM] = "no free memory",
	[S_NOT_ADDED] = "Not added: MacChipset (",
	[S_END] = ")\n",
};

/* ---- the display's geometry ---- */
/* A colour clock is 8 pixels of 35 ns. The line: the clocks before the first fetch can end (monitorstuff.h FETCH1), the
 * width, and 2 more for scrolling (Multiscan's: (121 + 1 - $28) * 8 = 656 for 640). The width counts up to the next
 * 64 pixels, what one fetch cycle brings at 35 ns (buildvp.c CalcDataFetch): with 800 the last cycle otherwise ends
 * past the line and is cut off. No line is shorter than 640 pixels need (Multiscan's): in the 25 rows above the display
 * the copper writes 256 colours in two halves and the planes, and with the 106 colour clocks of 512 pixels the display came
 * up a row late. HTOTAL has 8 bits. The frame: Multiscan's first row with its AA totals (multiscan.h
 * AAMINROW), then the height (monitorstuff.h MAX_HEIGHT = TOTROWS - MINROW). */
#define MIN_ROW 25
static struct geo { u16 w, h, totclks, totrows, fetch1, maxw, lq; u32 id; char name[28]; } g;   /* name: the monitor's */

/* The line's time for the extension's beam (cart/vecs.c beam_set), in VIA clocks x 256, or 0: the colour clock as it is.
 * With the Amiga's colour clock (50 / 227 VIA clocks of 1 / 783360 s) VERTB follows the totals: 57.6 Hz at 640 x 480,
 * 21.3 Hz at 1152 x 870. Where the Mac display of that size has a higher frame rate (macmodes.h; 66.67 Hz for another
 * size, as card.c mac_timing) its frame, divided by the lines, is the line's time. */
static u32 line_time(int i)
{
	u32 tot = i < 0 ? 3 : (u32)(mac_modes[i].w + mac_modes[i].hfp + mac_modes[i].hs + mac_modes[i].hbp) *
	                      (u32)(mac_modes[i].h + mac_modes[i].vfp + mac_modes[i].vs + mac_modes[i].vbp);
	u32 lq = (u32)(783360ull * 256 * tot / ((unsigned long long)(i < 0 ? 200 : mac_modes[i].pclk) * (g.totrows + 1u)));
	return lq < (g.totclks + 1u) * 12800 / 227 ? lq : 0;
}
static char *put_str(char *p, const char *s) { while (*s) *p++ = *s++; *p = 0; return p; }
static char *put_dec(char *p, u32 v)
{
	char t[6];
	s32 n = 0;
	do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
	while (n) *p++ = t[--n];
	*p = 0;
	return p;
}
static char *put_size(char *p) { return put_dec(put_str(put_dec(p, g.w), "x"), g.h); }

static s32 geometry(u32 w, u32 h, s32 aa)
{
	u32 clk;
	g.fetch1 = (GfxBase->Bugs & BUG_ALICE_LHS_PROG) ? 0x28 : ((GfxBase->Bugs & BUG_ALICE_LHS) || aa) ? 0x20 : 0x1D;
	clk = g.fetch1 + (((w < 640 ? 640 : w) + 63) & ~63u) / 8 + 1;
	if (w < 320 || h < 200 || (w & 7) || clk > 255 || h + MIN_ROW > 2047) return 0;
	g.w = (u16)w; g.h = (u16)h; g.totclks = (u16)clk; g.totrows = (u16)(h + MIN_ROW);
	g.maxw = (u16)((clk + 1 - g.fetch1) << 3);
	g.lq = (u16)line_time(mc_size(w, h));
	g.id = MC_ID(mc_size(w, h), MC_MODE_KEY);
	put_str(put_size(put_str(g.name, MC_MONITOR_NAME)), ".monitor");
	return 1;
}

/* the mode's pixels, square: Multiscan's ticks (multiscan.h PIX_RES_X, PIX_RES_Y) */
#define PIX 22
#define MSFLAGS(aa) (MSF_REQUEST_SPECIAL | ((aa) ? MSF_DOUBLE_SPRITES : 0) | \
                     ((GfxBase->DisplayFlags & PAL) ? MSF_REQUEST_PAL : MSF_REQUEST_NTSC))
#define BEAMCON0_VAL 0x1B88                      /* multiscan.h BEAMCON0 */
#define BEAMCON0_LINE 0x8000                     /* HSSTRT is the line's time (cart/vecs.c beam_set) */
/* units of 8 bytes of a chunk after its header, as makeentry.c has them (RAWMNTR_SKIP and the others) */
enum { SKIP_VEC = 2, SKIP_NAME = 4, SKIP_DISP = 4, SKIP_DIMS = 8, SKIP_MNTR = 9 };
#define VEC_SHRES 13                             /* makeentry.c VecTypes: Productivity, 35 ns; with HAM the next one */

/* ---- the display database ---- */
static void head(struct QueryHeader *h, u32 tag, u32 len)
{
	h->StructID = tag; h->DisplayID = g.id; h->SkipID = TAG_SKIP; h->Length = len;
}
static void rect(struct Rect32 *r, s32 x, s32 y, s32 w, s32 h)      /* in pixels; kept in ticks (makeentry.c) */
{
	r->MinX = x * PIX; r->MinY = y * PIX; r->MaxX = (x + w) * PIX - 1; r->MaxY = (y + h) * PIX - 1;
}
/* makeentry.c add_record */
static void add_record(struct DisplayInfoRecord *root, struct DisplayInfoRecord *rec)
{
	struct RecordNode *r = (struct RecordNode *)root, *n = (struct RecordNode *)rec, **s;
	Forbid();
	for (s = &r->rcn_Child; *s && (*s)->rcn_Succ; s = &(*s)->rcn_Succ) ;
	n->rcn_Pred = 0; n->rcn_Parent = r;
	rec->rec_MajorKey = root->rec_MinorKey;
	if (*s) { n->rcn_Pred = *s; (*s)->rcn_Succ = n; }
	else r->rcn_Child = n;
	Permit();
}

/* makeentry.c do_db_startup: a record for the monitor, under it one per mode (256 colours, HAM) with its chunks; graphics
 * copies each chunk it is given, and keeps the monitor's (DTAG_MNTR) in the monitor's record. The records stay for good,
 * as the monitor does. */
static s32 add_modes(s32 aa, s32 ecs)
{
	struct {
		struct DisplayInfoRecord mon, mode[2];
	} *recs;
	union { struct RawMonitorInfo m; struct RawDimensionInfo d; struct RawDisplayInfo i; struct RawVecInfo v; } *c;
	u32 k, ham, bw = aa ? GfxBase->bwshifts[GfxBase->MemType] : 0, minx = (u32)(g.maxw - g.w) >> 1, depth;
	u32 vw = ((2 * (g.totclks + 1) + 1) - (2 * (aa ? 0x20 : 0x1D) + 1)) << 2;
#define CHUNK(f, tag, skip) do { for (k = 0; k < sizeof *c; k++) ((u8 *)c)[k] = 0; head(&c->f.Header, tag, skip); } while (0)
#define ADD(f, tag) AddDisplayInfoData(&recs->mode[ham], &c->f, sizeof c->f, tag, INVALID_ID)

	recs = (void *)AllocMem(sizeof *recs, MEMF_PUBLIC | MEMF_CLEAR);
	if (!recs) return 0;
	c = (void *)AllocMem(sizeof *c, MEMF_PUBLIC);
	if (!c) { FreeMem(recs, sizeof *recs); return 0; }
	recs->mon.rec_MinorKey = (u16)(g.id >> 16);
	add_record((struct DisplayInfoRecord *)GfxBase->DisplayInfoDataBase, &recs->mon);

	for (ham = 0; ham < 2; ham++) {
		if (ham) g.id ^= MC_MODE_KEY ^ MC_HAM_KEY;
		recs->mode[ham].rec_MinorKey = (u16)g.id;
		add_record(&recs->mon, &recs->mode[ham]);
		if (!ham) {
			CHUNK(m, DTAG_MNTR, SKIP_MNTR);
			c->m.ViewResolution.x = 4 * PIX; c->m.ViewResolution.y = PIX;       /* a View position counts 140 ns pixels */
			c->m.ViewPositionRange.MinX = (g.fetch1 << 1) + 1;
			c->m.ViewPositionRange.MinY = MIN_ROW;
			c->m.ViewPositionRange.MaxX = c->m.ViewPositionRange.MinX + ((g.maxw - g.w) >> 2);
			c->m.ViewPositionRange.MaxY = MIN_ROW;
			c->m.DefaultViewPosition.x = c->m.ViewPositionRange.MinX + ((g.maxw - g.w) >> 3);
			c->m.DefaultViewPosition.y = MIN_ROW;
			c->m.ViewPosition = c->m.DefaultViewPosition;
			c->m.MouseTicks.x = c->m.MouseTicks.y = PIX;
			c->m.TotalRows = g.totrows; c->m.TotalColorClocks = g.totclks; c->m.MinRow = MIN_ROW;
			c->m.Compatibility = MCOMPAT_MIXED;
			rect(&c->m.TxtOScan, 0, 0, g.w, g.h);
			c->m.StdOScan = c->m.TxtOScan;
			c->m.PreferredModeID = g.id;
			ADD(m, DTAG_MNTR);
		}

		CHUNK(d, DTAG_DIMS, SKIP_DIMS);
		depth = 2u << bw;
		c->d.MaxDepth = c->d.HWMaxDepth = depth > 8 ? 8 : depth;
		c->d.MinRasterWidth = 16; c->d.MinRasterHeight = 1;
		c->d.MaxRasterWidth = (GfxBase->ChipRevBits0 & GFXF_HR_AGNUS) ? 16368 : 1008;
		c->d.MaxRasterHeight = (GfxBase->ChipRevBits0 & GFXF_HR_AGNUS) ? 16384 : 1024;
		rect(&c->d.Nominal, 0, 0, g.w, g.h);
		rect(&c->d.MaxOScan, -(s32)minx, 0, g.maxw, g.h);
		rect(&c->d.VideoOScan, -(s32)minx - ((s32)vw - g.maxw), 0, (s32)vw, g.h);
		ADD(d, DTAG_DIMS);

		CHUNK(i, DTAG_DISP, SKIP_DISP);
		c->i.NotAvailable = (ham ? bw >= 2 : ecs) ? 0 : DI_AVAIL_NOCHIPS;
		c->i.PropertyFlags = (ham ? DIPF_IS_AA | DIPF_IS_HAM : DIPF_IS_ECS | DIPF_IS_WB) | DIPF_IS_PROGBEAM |
		                     DIPF_IS_SPRITES | DIPF_IS_DRAGGABLE | DIPF_IS_BEAMSYNC | DIPF_IS_DBUFFER |
		                     (aa ? DIPF_IS_SPRITES_ATT | DIPF_IS_SPRITES_CHNG_RES | DIPF_IS_SPRITES_BORDER |
		                                        DIPF_IS_SPRITES_CHNG_BASE | DIPF_IS_SPRITES_CHNG_PRI : 0);
		c->i.Resolution.x = c->i.Resolution.y = PIX;
		c->i.PixelSpeed = 35; c->i.NumStdSprites = 8;
		c->i.PaletteRange = aa ? 0xFFFF : 64;
		c->i.SpriteResolution.x = 2 * PIX; c->i.SpriteResolution.y = PIX;
		c->i.ModeID = (g.id & 0xFFFF0000u) | EXTENDED_MODE | SUPERHIRES | (ham ? HAM : 0);
		c->i.RedBits = c->i.GreenBits = c->i.BlueBits = aa ? 8 : 2;
		ADD(i, DTAG_DISP);

		CHUNK(v, DTAG_VEC, SKIP_VEC);
		c->v.Type = (u16)(VEC_SHRES + ham);
		c->v.Data = (struct ProgInfo *)GfxBase->ProgData + VEC_SHRES + ham;
		ADD(v, DTAG_VEC);
	}
	g.id ^= MC_MODE_KEY ^ MC_HAM_KEY;

	FreeMem(c, sizeof *c);
	return 1;
}

/* ---- the MonitorSpec ---- */
static struct MonitorSpec *new_spec(s32 aa)
{
	struct MonitorSpec *m = (struct MonitorSpec *)GfxNew(MONITOR_SPEC_TYPE);
	struct SpecialMonitor *sm;
	char *n;
	u32 blank;
	if (!m) return 0;
	n = (char *)AllocMem(sizeof g.name, MEMF_PUBLIC);
	if (!n) { GfxFree(m); return 0; }
	put_str(n, g.name);
	/* mspcinit.asm: graphics' own routine of the node (a0 the node, d0 the flags, a6 GfxBase) */
	lc(GfxBase, (s32)((u32)m->ms_Node.xln_Init - (u32)GfxBase), MSFLAGS(aa), 0, 0, (u32)m, 0);
	/* addmonitor.c InitMonitor */
	m->total_rows = g.totrows;
	m->total_colorclocks = g.totclks;
	m->min_row = MIN_ROW;
	m->BeamCon0 = BEAMCON0_VAL | (g.lq ? BEAMCON0_LINE : 0);
	m->ratioh = (g.totclks << RATIO_FIXEDPART) / STANDARD_COLORCLOCKS;
	m->ratiov = (STANDARD_COLORCLOCKS << RATIO_FIXEDPART) / g.totclks;
	m->DeniseMaxDisplayColumn = 2 * (g.totclks + 1) + 1;
	m->DeniseMinDisplayColumn = 2 * (aa ? 0x20 : 0x1D) + 1;
	sm = m->ms_Special;
	if (sm) {                                                            /* monitorstuff.h HBSTRT to VSSTOP */
		blank = (m->DeniseMinDisplayColumn + 1) >> 1;
		sm->hblank.asi_Start = 1;
		sm->hsync.asi_Start = (blank - 1) / 3 + 1;
		sm->hsync.asi_Stop = ((blank - 1) / 3 << 1) + 1;
		sm->hblank.asi_Stop = blank;
		if (g.lq) sm->hsync.asi_Start = g.lq;                        /* graphics writes it into HSSTRT (loadview.c) */
		sm->vblank.asi_Start = 0;
		sm->vsync.asi_Start = MIN_ROW / 3 * g.totclks;
		sm->vsync.asi_Stop = (MIN_ROW / 3 << 1) * g.totclks;
		sm->vblank.asi_Stop = MIN_ROW * g.totclks;
	}
	m->ms_Node.xln_Name = n;
	return m;
}

/* addmonitor.c db_avail for the mode g.id, BindNames: its name is the size, as Picasso96 names the card's modes
 * ("Mac:640x480"), with " HAM" for that one */
static void bind_mode(void)
{
	struct DisplayInfoRecord *rec = (struct DisplayInfoRecord *)FindDisplayInfo(g.id);
	struct DimensionInfo dims;
	struct DisplayInfo info;
	struct RawNameInfo nm;
	char *p;
	u32 n, i;

	if (!rec) return;
	n = GetDisplayInfoData(rec, &info, sizeof info, DTAG_DISP, g.id);
	if (n) {
		info.NotAvailable &= ~DI_AVAIL_NOMONITOR;
		rec->rec_Control = ((struct RawDisplayInfo *)&info)->ModeID;
		if (GetDisplayInfoData(rec, &dims, sizeof dims, DTAG_DIMS, 0)) {
			rec->rec_ClipOScan.MinX = dims.VideoOScan.MinX; rec->rec_ClipOScan.MaxX = dims.VideoOScan.MaxX;
			rec->rec_ClipOScan.MinY = dims.VideoOScan.MinY; rec->rec_ClipOScan.MaxY = dims.VideoOScan.MaxY;
		}
		SetDisplayInfoData(rec, &info, n, DTAG_DISP, g.id);
	}
	for (i = 0; i < sizeof nm; i++) ((u8 *)&nm)[i] = 0;
	head(&nm.Header, DTAG_NAME, SKIP_NAME);
	p = put_size(put_str((char *)nm.Name, MC_MODE_PREFIX));
	if ((g.id & 0xFFFF) == MC_HAM_KEY) put_str(p, " HAM");
	AddDisplayInfoData(0, &nm, sizeof nm, DTAG_NAME, g.id);
}
/* addmonitor.c AddMonitor: the node and the database's monitor tied together, the two modes */
static void bind(struct MonitorSpec *m)
{
	struct MonitorInfo mntr;
	u32 n = GetDisplayInfoData(0, &mntr, sizeof mntr, DTAG_MNTR, g.id);
	if (n) {
		mntr.Mspc = m;
		m->ms_LegalView = mntr.ViewPositionRange;
		SetDisplayInfoData(0, &mntr, n, DTAG_MNTR, g.id);
	}
	bind_mode();
	g.id ^= MC_MODE_KEY ^ MC_HAM_KEY;
	bind_mode();
}

/* the Mac mode's size from the Kickstart extension; the diagnostic table tells that one runs (RTGINFO[0] is 0 while
 * Picasso96 is off in the boot settings) */
static s32 mac_size(u32 *w, u32 *h)
{
	u32 t = RTGINFO[DX_SLOT];
	if (t < 0x00F00000u || t >= 0x00F80000u || (t & 1) || ((const struct dx_tab *)t)->magic != DX_MAGIC) return 0;
	*w = RTGINFO[RI_W]; *h = RTGINFO[RI_H];
	return 1;
}

static s32 add_monitor(u32 w, u32 h)                                 /* 0, or the string of the reason */
{
	s32 aa = (GfxBase->ChipRevBits0 & GFXF_AA_LISA) != 0, ecs = (GfxBase->ChipRevBits0 & GFXF_HR_DENISE) != 0;
	struct MonitorSpec *m;
	if (!geometry(w, h, aa)) return S_SMALL + 1;
	if ((m = (struct MonitorSpec *)OpenMonitor(g.name, 0)) ||
	    (m = (struct MonitorSpec *)OpenMonitor(0, g.id))) { CloseMonitor(m); return 0; }           /* there already */
	m = new_spec(aa);
	if (!m) return S_NO_MEM + 1;
	if (!add_modes(aa, ecs)) { FreeMem(m->ms_Node.xln_Name, sizeof g.name); GfxFree(m); return S_NO_MEM + 1; }
	Forbid();
	AddHead(&GfxBase->MonitorList, m);
	Permit();
	bind(m);
	return 0;
}
/* the monitor of the running Mac mode's size (its reason when it is not added), then those of the Mac displays' sizes
 * that fit in it, the largest first: they show 1:1 in the middle of the Mac screen (cart/vecs.c "A variable beam") */
static s32 add_monitors(void)
{
	u32 w, h;
	s32 why, i;
	if (!mac_size(&w, &h)) return S_NO_EXT + 1;
	why = add_monitor(w, h);
	for (i = MAC_MODES - 1; i >= 0; i--)
		if (mac_modes[i].w <= w && mac_modes[i].h <= h && (mac_modes[i].w < w || mac_modes[i].h < h) &&
		    add_monitor(mac_modes[i].w, mac_modes[i].h) == S_NO_MEM + 1) return S_NO_MEM + 1;
	return why;
}

s32 mc_main(void)
{
	struct Process *pr;
	void *wb = 0;
	s32 rc = RETURN_FAIL, why;
	SysBase = *(void **)4;
	pr = (struct Process *)FindTask(0);
	if (!pr->pr_CLI) { WaitPort(&pr->pr_MsgPort); wb = (void *)GetMsg(&pr->pr_MsgPort); }
	DOSBase = (void *)OpenLibrary("dos.library", 37);
	if (DOSBase) {
		GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 39);
		if (GfxBase) {
			if (!(GfxBase->GfxFlags & NEW_DATABASE)) {                   /* addmonitor.c: "ONLY work with the old database" */
				why = add_monitors();
				rc = why ? RETURN_WARN : RETURN_OK;
				if (why && !wb) { PutStr(str[S_NOT_ADDED]); PutStr(str[why - 1]); PutStr(str[S_END]); }
			}
			CloseLibrary(GfxBase);
		}
		CloseLibrary(DOSBase);
	}
	if (wb) { Forbid(); ReplyMsg(wb); }
	return rc;
}
