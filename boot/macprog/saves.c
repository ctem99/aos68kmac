/* What the Mac OS is told and asked about its volumes. In the Mac task, from gates: the Mac's own calls through mac_trap.
 *
 * | When                                | What                                                                                                      |
 * | a program waits for an event        | the first times: the drives not mounted yet are mounted; _Pack3, and in each program _Write get a gate before them |
 * |                                     | every half second: a volume with changes is flushed (_FlushVol), which is a point (disk.c)                |
 * | the first save dialog of a program  | it opens in Documents: SFSaveDisk ($214, the volume's number negated) and CurDirStore ($398), Inside Macintosh: Files, "Standard File Package" |
 * | a program writes a file of a volume that is not written | said once for each layer, by the Notification Manager: where the file is kept, and that Documents is there |
 *
 * Offsets: Inside Macintosh: Files, "Volume Control Blocks", "File Control Blocks", "The Volume Parameter Block". */
#include "macprog.h"
static const u16 t_FlushVol[] = { 0xA013, 0x4E75 }, t_MountVol[] = { 0xA00F, 0x4E75 }, t_NewPtrSysClear[] = { 0xA71E, 0x4E75 }, t_NMInstall[] = { 0xA05E, 0x4E75 };
static const u16 t_GetOS[] = { 0xA346, 0x4E75 }, t_GetTool[] = { 0xA746, 0x4E75 }, t_SetOS[] = { 0xA247, 0x4E75 };
/* memory of the Mac's: a parameter block, an answer, NOTES notification records with their texts */
#define PB    mem
#define ANS   (mem + 128)
#define NOTE  (mem + 144)
#define NOTES 4
#define NLEN  300
static u32 pack_at; static u16 pack_was;
static u32 mem, stage, next_t, tried, notes, said, busy;
/* files written to volumes that are only read: to be judged when the program waits */
static struct wrote { u32 dir, type; u8 place, name[32]; } wrote[8];
static volatile u32 wr_in, wr_out;
#define DIRTY(vcb) (MW((vcb) + 6) & 0x8000)

static u32 place_of(u32 vcb) { u32 c = MW(vcb + 72) - DRIVE; return c < VOLS && vols[c].blocks ? c : NO_UNIT; }
static u32 vcb_of(u32 place) { u32 v, i; for (v = ML(0x358), i = 0; v && i < 64; v = ML(v), i++) if (place_of(v) == place) return v; return 0; }
void saves_start(void) { stage = next_t = tried = notes = said = busy = 0; wr_in = wr_out = mp_oldw = pack_at = 0; mac_trap(t_NewPtrSysClear, 0, 144 + NOTES * NLEN); mem = trap_a0; }

/* a text on the screen, by the Mac OS (Inside Macintosh: Processes, "Notification Manager"): nmStr alone, nmResp -1 takes it out of the queue again */
static u32 add(u32 to, const char *s) { u32 n = MB(to); while (*s && n < 250) MB(to + ++n) = *s++; MB(to) = n; return to; }
static void addp(u32 to, const u8 *p) { u32 n = MB(to), i; for (i = 0; i < p[0] && n < 250; i++) MB(to + ++n) = p[1 + i]; MB(to) = n; }
static u32 note(void)
{
	u32 n = NOTE + notes * NLEN, i;
	if (notes >= NOTES) return 0;
	for (i = 0; i < 40; i += 4) ML(n + i) = 0;
	MB(n + 40) = 0;
	return n + 40;
}
static void show(u32 text) { u32 n = text - 40; MW(n + 4) = 8; ML(n + 24) = text; ML(n + 28) = ~0u; notes++; mlog("saves: said %d: %d\n", notes, mac_trap(t_NMInstall, n, 0)); }

static int open_files(u32 vcb)              /* a file of the volume open for writing; numbers below 16 are the volume's own files */
{
	u32 b = ML(0x34E), n = MW(b), step = MW(0x3F6), i;
	if (step < 62) return 1;
	for (i = 2; i + 62 <= n; i += step) if (ML(b + i) >= 16 && ML(b + i + 20) == vcb && MW(b + i + 4) & 0x0100) return 1;
	return 0;
}
static u32 folder(u32 type) { return mac_trap(mp_folder, ANS, type) & 0xFFFF ? 0 : ML(ANS); }
/* The file as the catalog has it by now (_HGetFileInfo; Inside Macintosh: Files, "Accessing Files"; Finder flags: Macintosh Toolbox Essentials, "The Finder Information"): 1 where it is not
 * to be seen on the Mac's desktop. The desktop database gets its type after its first write, so the type at the write does not tell it */
static int hidden(const struct wrote *w)
{
	static const u16 t_HGetFileInfo[] = { 0xA20C, 0x4E75 }; u32 v = vcb_of(w->place), n = NOTE + notes * NLEN + 200, i;
	if (!v || notes >= NOTES) return 0;
	for (i = 0; i < 128; i += 4) ML(PB + i) = 0;
	for (i = 0; i <= w->name[0] && i < 32; i++) MB(n + i) = w->name[i];
	ML(PB + 18) = n; MW(PB + 22) = MW(v + 78); ML(PB + 48) = w->dir;
	return !(mac_trap(t_HGetFileInfo, PB, 0) & 0xFFFF) && (MW(PB + 40) & 0x4000 || ML(PB + 36) == 0x444D4752);      /* isInvisible; creator DMGR */
}
/* a program's file, or the Mac OS's housekeeping: the System Folder, Preferences, Temporary Items, the desktop database */
static int of_user(const struct wrote *w)
{
	static const u32 f[] = { 0x6D616373 /* macs */, 0x70726566 /* pref */, 0x74656D70 /* temp */ }; u32 i;
	if (w->type == 0x4454464C || w->type == 0x4254464C || w->type == 0x70726566) return 0;      /* DTFL, BTFL, pref */
	if (hidden(w)) return 0;
	if (!w->place) for (i = 0; i < 3; i++) if (w->dir == folder(f[i])) return 0;
	return 1;
}
static void tell(const struct wrote *w)
{
	u32 a[1], t, v = vcb_of(w->place); u8 vn[28]; u32 i;
	a[0] = w->place; host_call(disk_saved, a);
	if (!v || !(t = note())) return;
	for (i = 0; i < 28; i++) vn[i] = MB(v + 44 + i);
	addp(t, w->name); add(t, " was saved, but the disk "); addp(t, vn);
	if (disk_state(w->place) & DS_LOST) add(t, " cannot be written, and the Amiga has no room for the file: it is gone when the Macintosh programs end. ");
	else add(t, " itself is not changed. The file is kept on the Amiga for Macintosh programs alone. ");
	if (vols[DOCS].blocks) add(t, "To use it on the Amiga as well, save it on the disk Documents.");
	show(t);
}
static void flush(void)
{
	u32 v, i, c, e; struct point p;
	for (v = ML(0x358), i = 0; v && i < 64; v = ML(v), i++) {
		if ((c = place_of(v)) == NO_UNIT || (!DIRTY(v) && !disk_waits(c))) continue;
		if (DIRTY(v) || !(said & 1u << c)) {
			ML(PB + 12) = 0; ML(PB + 18) = 0; MW(PB + 22) = MW(v + 78);
			if ((e = mac_trap(t_FlushVol, PB, 0) & 0xFFFF)) { mlog("saves: flush of drive %d: %d\n", DRIVE + c, (s16)e); continue; }
		}
		p.place = c; p.clean = !open_files(v);
		if (host_call(disk_point, (u32 *)&p) && !(said & 1u << c)) {
			u32 t; said |= 1u << c;
			if ((c == DOCS || disk_state(c) & DS_USER) && (t = note())) {
				u8 vn[28]; u32 k;
				for (k = 0; k < 28; k++) vn[k] = MB(v + 44 + k);
				add(t, "What was saved last on the disk "); addp(t, vn); add(t, " is not kept yet: the Amiga's disk is full or cannot be written");
				add(t, c == DOCS ? "." : ", or AmigaOS has changed that disk meanwhile."); show(t); }
		}
	}
}
void saves_end(void) { if (mem && stage) flush(); }
/* the gate in front of _Write. Each program has dispatch tables of its own (Inside Macintosh: Operating System Utilities, "Trap Manager"), so this is
 * asked for in every one that waits; one that has a patch of its own before ours is left as it is */
/* the gate in _Pack3 itself: the first word of the System's routine, which all programs' tables lead to, so that a dialog at a program's very start meets it. A call that goes on to the Mac's dialog gets the word
 * back (saves_gate); the next time a program waits it is the gate again */
void pack3(void)
{
	if (!pack_at) { mac_trap(t_GetTool, 0, 0xA9EA); pack_at = trap_a0; pack_was = MW(pack_at); mlog("saves: _Pack3 at %x: %x\n", pack_at, pack_was); }
	if (MW(pack_at) == pack_was) { MW(pack_at) = 0x7115; gate_code = 1; }
}
static void gates(void)
{
	pack3();
	mac_trap(t_GetOS, 0, 0xA003);
	if (trap_a0 != (u32)mp_write && (!mp_oldw || trap_a0 == mp_oldw)) { mp_oldw = trap_a0; mac_trap(t_SetOS, (u32)mp_write, 0xA003); }
}
static void setup(void)
{
	u32 c, a;
	if (stage == 1) {
		/* Documents first, one drive at a time */
		for (a = 0; a < VOLS; a++) {
			c = a ? a - 1 : DOCS;
			if (!vols[c].blocks || tried & 1u << c) continue;
			tried |= 1u << c;
			if (vcb_of(c)) continue;
			ML(PB + 12) = 0; ML(PB + 18) = 0; MW(PB + 22) = DRIVE + c;
			mlog("saves: drive %d mounted: %d\n", DRIVE + c, (s16)mac_trap(t_MountVol, PB, 0));
			return;
		}
		stage = 2; return;
	}
	for (c = 0; c < DOCS; c++) if (disk_state(c) & DS_OLD && (a = note())) {
		u32 v = vcb_of(c), k; u8 vn[28];
		if (!v) continue;
		for (k = 0; k < 28; k++) vn[k] = MB(v + 44 + k);
		add(a, "The disk "); addp(a, vn); add(a, " was changed by another computer or by the Amiga. The files that Macintosh programs saved on it do not fit it any more and were put aside."); show(a);
	}
	stage = 3;
}
void saves_idle(void)
{
	u32 t = ML(0x16A); static u32 a5;
	if (ML(0x904) != a5) { a5 = ML(0x904); next_t = t; }                       /* CurrentA5: another program, at once */
	if (!mem || busy || mp_srh & 7 || (s32)(t - next_t) < 0) return;
	if (!stage) { if (!MB(0x910) || MB(0x910) > 31) return; stage = 1; }      /* CurApName: a program runs */
	busy = 1;
	if (stage < 3) setup();
	else {
		drives_idle();
		gates();
		flush(); next_t = ML(0x16A) + 30;
		for (; wr_out != wr_in; wr_out++) {
			struct wrote *w = &wrote[wr_out & 7];
			if (disk_state(w->place) & DS_USER || !of_user(w)) continue;
			tell(w);
		}
	}
	busy = 0;
}
/* the gates in front of _Pack3 (5) and _Write (6): the Mac's routine follows with every register as it was */
void saves_gate(struct gate *g)
{
	static u32 seen[16][2], at; u32 i, v, f, b, c; struct wrote *w;
	if ((g->op & 15) == 5) {                                /* 1 SFPutFile, 3 SFPPutFile, 5 StandardPutFile, 7 CustomPutFile */
		i = MW(g->r[15] + 4);
		if (i <= 7 && i & 1 && (v = vcb_of(DOCS)) && !(mac_trap(mp_psn, ANS, 0) & 0xFFFF)) {
			for (i = 0; i < 16 && !(seen[i][0] == ML(ANS) && seen[i][1] == ML(ANS + 4)); i++) ;
			if (i == 16) { seen[at][0] = ML(ANS); seen[at][1] = ML(ANS + 4); at = (at + 1) & 15; MW(0x214) = -MW(v + 78); ML(0x398) = 2; }
		}
		if (!requester_gate(g)) { MW(pack_at) = pack_was; gate_code = 1; g->pc = pack_at; }
		return;
	}
	if ((g->op & 15) != 6) mac_stop("a gate word without a meaning");
	i = MW(g->r[8] + 24); b = ML(0x34E);                     /* ioRefNum: an offset into the file control blocks; a driver's is negative */
	if (!i || i & 0x8000 || i + 94 > MW(b)) return;
	f = b + i; v = ML(f + 20);
	if (!v || (c = place_of(v)) == NO_UNIT || c == DOCS || disk_state(c) & DS_USER || wr_in - wr_out >= 8) return;
	if (wr_in != wr_out && wrote[(wr_in - 1) & 7].dir == ML(f + 58) && wrote[(wr_in - 1) & 7].type == ML(f + 50)) return;
	w = &wrote[wr_in & 7];
	w->dir = ML(f + 58); w->type = ML(f + 50); w->place = c;
	for (i = 0; i < 32; i++) w->name[i] = MB(f + 62 + i);
	if (w->name[0] > 31) w->name[0] = 31;
	wr_in++;
}
