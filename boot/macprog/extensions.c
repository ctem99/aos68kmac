/* The Mac OS's extensions: loaded at its start as on a Mac, but for those switched off (extlist.c), with a note of where the start is, so that one that stops it is off the next time.
 *
 * The start code asks for the files of its three folders one by one with _HGetFileInfo and an index (Inside Macintosh: Files, "PBHGetFInfo"). While the opener is not up yet trap.c
 * leads each such call through mp_finfo (drivers.S): the call itself, then gate $A0. There a file that is off gets two Finder flags in the answer, invisible and "no INITs", with
 * either of which the start code goes past it. Nothing is changed on the volume, in its layer or in the Mac's own copy of the catalog.
 * The note (EXT_FILE) is written before each file that is opened. It counts when the start does not come to its end: the Mac OS stops, stands still, or the computer is reset. */
#include "macprog.h"
#include "settings.h"
#include "extlist.h"
#include <exec/execbase.h>
#include <intuition/intuition.h>
void mac_name_to_latin(const u8 *s, int n, char *out, int max);     /* ../macfs/charset.c */
volatile u8 mp_ext;                                                  /* low.S: the calls are led through the gate */
u32 ext_back, ext_dead;                                                        /* trap.c: where such a call goes on */
extern u32 trap_n[8];
static struct ext *list; static s32 n_list; static u32 fh, since, now, last_disk, last_wait;
static struct ext_mark m; static volatile u32 count; static volatile u8 up; static u8 held, off, seen; static u32 vectors[4]; static char told[320];
#define STILL (30 * 60)                                              /* so long without a block read, an extension or an event asked for: it stands still */

static void flush_file(u32 f) { lc(DOSBase, -240, 0, L(f * 4 + 8), 27, 0, 0, 0, 0, 0); }      /* DoPkt to the file's handler: ACTION_FLUSH */
static u32 shift(void)                       /* PeekQualifier (input.device -42): either Shift key */
{
	u32 b;
	exec(-132, 0, 0, 0, 0); b = exec(-276, 0, 0, (u32)&((struct ExecBase *)SysBase)->DeviceList, (u32)"input.device"); exec(-138, 0, 0, 0, 0);      /* Forbid, FindName, Permit */
	return b ? lc((void *)b, -42, 0, 0, 0, 0, 0, 0, 0, 0) & 3 : 0;
}
static int blocks(void *u, u32 b, u32 n, void *to) { (void)u; return disk_read(0, b * 512, n * 512, (u32)to); }
static int same(const u8 *a, const u8 *b) { u32 i; for (i = 0; i <= a[0]; i++) if (a[i] != b[i]) return 0; return 1; }
static s32 mark(u32 *a)                    /* host process: the block in its place, on the disk at once */
{
	struct ext_mark r; u32 i; (void)a;
	if (!fh) return 1;
	for (i = 0; i < sizeof r; i++) ((u8 *)&r)[i] = ((u8 *)&m)[i];
	if (dos(-66, fh, 0, -1) == -1 || dos(-48, fh, (u32)&r, sizeof r) != sizeof r) return 1;       /* Seek, Write */
	flush_file(fh);
	return 0;
}
static char *cat(char *d, const char *s) { while (*s && d < told + sizeof told - 1) *d++ = *s++; *d = 0; return d; }
static void off_too(struct settings *s, void *u) { struct ext *e = u; ext_set(s, e, 0); }
/* a start has not come to its end */
static void blame(void)
{
	static struct ext e; char l[64], *p = told; u32 i;
	if (m.state == 1 && m.now[0]) {
		for (i = 0; i < 32; i++) e.name[i] = m.now[i];
		e.standard = 1; mac_name_to_latin(e.name + 1, e.name[0], l, sizeof l);
		settings_keep(off_too, &e);
		for (i = 0; i < m.n && !same(m.stopped[i], e.name); i++) ;
		if (i == m.n) { if (m.n == EXT_KEPT) for (m.n--, i = 0; i < m.n * 32; i++) m.stopped[0][i] = m.stopped[1][i]; for (i = 0; i < 32; i++) m.stopped[m.n][i] = e.name[i]; m.n++; }
		p = cat(p, "The start of the Mac OS stopped at its extension\n\""); p = cat(p, l); if (ext_dead && *error_name(ext_dead)) { p = cat(p, "\" ("); p = cat(p, error_name(ext_dead)); p = cat(p, ")"); } else p = cat(p, "\"");
		cat(p, ".\nThe extension is off from now on.\nTo open the program: open it again.");
		mlog("extensions: the start stopped at %s\n", l);
	} else { cat(p, "The start of the Mac OS stopped behind its extensions.\nThe next start is one without extensions.\nTo open the program: open it again."); m.state = 3; mlog("extensions: the start stopped behind them\n"); mark(0); return; }
	m.state = 0; mark(0);
}
const char *ext_told(void) { return told[0] ? told : 0; }

static const char *ext_open(const struct args *a)
{
	up = off = seen = held = 0; vectors[0] = ext_dead = 0; count = 0; told[0] = 0; since = now = last_disk = last_wait = 0;
	docs_free();                                                 /* makes the drawer KEPT */
	ext_marks(&m);
	if (!(fh = dos(-30, (u32)EXT_FILE, 1005, 0)) && (fh = dos(-30, (u32)EXT_FILE, 1006, 0))) mark(0);       /* Open: old, new */
	if (m.state == 1 || m.state == 2) {                          /* the computer was reset, or this program ended, in the middle of a start */
		static struct EasyStruct es = { sizeof es, 0, (UBYTE *)"Macintosh Software Support", (UBYTE *)"%s", (UBYTE *)"OK" }; u32 v = (u32)told;
		blame();
		if (!a->secs) lc(IntuitionBase, -588, 0, 0, 0, 0, 0, (u32)&es, 0, (u32)&v);            /* EasyRequestArgs */
		told[0] = 0;
	}
	if (m.state == 3) { off = 1; m.state = 0; mark(0); }
	if (setting(SET_EXTENSIONS)) off = 1;
	if (!(list = (void *)AllocMem(EXTS * sizeof *list, 1)) || (n_list = ext_look(blocks, 0, settings_now(), list, EXTS)) < 0) { n_list = 0; mlog("extensions: the list is not read\n"); }
	mlog("extensions: %d files, %s\n", n_list, off ? "none is loaded" : "loaded");
	mp_ext = 1;
	return 0;
}
/* trap.c: an exception on its way to the Mac's vector, or the word $A9C9 (_SysError, its number in d0): 1: nobody but the Mac OS's own error message would take it. In the start that
 * message asks for a restart, on a screen not shown: the Mac OS ends here. An extension that looks for hardware has a handler of its own for the bus error (vectors: as they were at the first file) */
int ext_error(u32 vec)
{
	if (up || !vectors[0]) return 0;
	if (vec == 10) return mp_regs[0] - 1 < 28;
	return vec - 2 < 4 && L(mp_low + vec * 4) == vectors[vec - 2];
}
/* gate $A0: the answer to _HGetFileInfo: r8 the parameter block, r0 the result (Inside Macintosh: Files, "File Manager Parameter Block": ioNamePtr 18, ioFDirIndex 28, ioFlFndrInfo 32) */
void ext_gate(struct gate *g)
{
	u32 pb = g->r[8], type = ML(pb + 32), nm = ML(pb + 18); struct ext *e; s32 i; u8 name[32]; char l[64];
	if (g->op & 15) mac_end(E_ERROR, ext_dead);
	g->pc = ext_back;
	if (!vectors[0]) for (i = 0; i < 4; i++) vectors[i] = L(mp_low + 8 + i * 4);
	/* the start code alone, whose parameter block lies 400 bytes below a5 (7.6.1: 'boot' 3, $E50); a2 is 0, in its first pass, for writing systems alone, 'scri'. An extension that looks through
	 * the folders gets the true answer */
	if (up || off || pb != g->r[13] - 400) return;
	if (g->r[0] & 0xFFFF) {                                       /* the end of a folder */
		if (m.state == 1) { m.state = 2; host_call(mark, 0); }
		return;
	}
	if (!nm || !ext_loads(type, MW(pb + 40)) || (g->r[10] && type != g->r[10])) return;
	for (i = 0; i < 32; i++) name[i] = i <= MB(nm) ? MB(nm + i) : 0;
	if (name[0] > 31) name[0] = 31;
	mac_name_to_latin(name + 1, name[0], l, sizeof l);
	for (e = list, i = 0; i < n_list && !same(e->name, name); i++, e++) ;
	if (i < n_list && !e->on) { MW(pb + 40) |= 0x4080; mlog("extensions: %s is off\n", l); return; }
	mlog("extensions: %s, Ticks %d, read %d in %d, system heap %d free %d\n", l, ML(0x16A), disk_bytes, disk_n, ML(ML(0x2A6)) - ML(0x2A6), ML(ML(0x2A6) + 12));
	for (i = 0; i < 32; i++) m.now[i] = name[i];
	m.state = 1; count++;
	host_call(mark, 0);
}
/* the opener is up (shell.c, in the Mac task) */
void ext_up(void) { up = 1; mp_ext = 0; mlog("extensions: %d loaded, system heap %d free %d\n", count, ML(ML(0x2A6)) - ML(0x2A6), ML(ML(0x2A6) + 12)); }
/* 1: the Shift key is to be held now for the Mac OS: no extensions (Operating System Utilities, "Start Manager"); by the setting, or by the user as on a Mac */
int ext_shift(void) { return off || held; }
static void ext_tick(u32 n)
{
	static u32 at, asked, first; u32 w = trap_n[7];
	now = n;
	if (up) { if (!seen) { seen = 1; m.state = 0; mark(0); } return; }
	held = shift() != 0;
	if (disk_n != last_disk || count != at) { last_disk = disk_n; at = count; since = n; last_wait = w; return; }
	if (w - last_wait > 120 && n - since > 150) {
		since = n; last_wait = w;
		if (asked == count + 1) {            /* on the public screen there are the Mac's windows alone: what it has drawn elsewhere, nobody sees */
			if (win_on && !shell_window() && n - first > 20 * 60 && m.state == 1) mac_stop("It waits for an answer, without a window");
			return;
		}
		asked = count + 1; first = n; mlog("extensions: it asks: its picture to the front\n"); shell_show(); return;                       /* it asks something: its picture to the front */
	}
	if (n - since > STILL && m.state == 1) mac_stop("Its start stands still");
}
static void ext_close(void)
{
	u32 how = mac_how(); int bad = how >= E_OFF || how == E_QUIT || (how && now - since > 5 * 60);      /* not where the user has ended a start that went on */

	mp_ext = 0;
	if (fh) {
		if (m.state && !up && bad) blame(); else if (m.state) { m.state = 0; mark(0); }
		dos(-36, fh, 0, 0); fh = 0;
	}
	if (list && (n_list = ext_look(blocks, 0, settings_now(), list, EXTS)) >= 0) ext_save(list, n_list, disk_base(0));      /* with what an installer has put there */
	if (list) FreeMem(list, EXTS * sizeof *list);
	list = 0;
}
const struct part ext_part = { ext_open, 0, ext_tick, ext_close };
