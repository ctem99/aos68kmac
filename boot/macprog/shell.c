/* Which programs and documents are opened, and the end with the last one: this program's side of the Mac application in the Finder's place (opener/).
 * The files come from the command, from the Workbench or from a second start of this program, which hands its own over through a message port. The
 * application takes the Finder's place while the volume is read: the first blocks of the resource fork that the catalog names (type FNDR, creator
 * MACS, in the folder the volume starts from) come out of this program; no block of it is written anywhere. Records of an HFS volume: Inside
 * Macintosh: Files, "Data Organization on Volumes". */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include "macprog.h"
#include "opener/opener.h"
int latin_to_mac(const char *s, char *out, int max), ci_eq(const char *a, const char *b); void mac_name_to_latin(const u8 *s, int n, char *out, int max);   /* ../macfs/charset.c */
#define TITLE   "Macintosh Software Support"
#define ITEMS   32
extern const u8 opener_rsrc[], opener_rsrc_end[];
#define LEN     ((u32)(opener_rsrc_end - opener_rsrc))
struct item { u32 unit, group; char path[504]; };   /* unit: of macscsi.device; path: as AmigaOS names it, from the volume on */
static struct item items[ITEMS]; static volatile u32 it_in, it_out; static u32 groups;
static struct hand { struct Message m; u32 n, late; struct item *it; } hand;
static struct MsgPort *port, *back;
static volatile u8 up, at, ready, opened, closing, shown;    /* how often the application has come up; it is at a request; its start is done; a program was launched; the end has begun; the screen is in front */
static volatile u32 idle;
static u8 active; static volatile u8 amiga; static char fname[32];      /* the user has chosen the opener's entry; the Finder's file name */

/* ---- the files */
static int len(const char *s) { int n = 0; while (s[n]) n++; return n; }
/* the unit of macscsi.device a lock lies on: the device whose handler has the lock (dos/dosextens.h: FileLock, DosList, FileSysStartupMsg) */
static u32 unit_of(u32 lock)
{
	u32 d, task = L(lock * 4 + 12), u = NO_UNIT, s, n; const char *m = "macscsi.device";
	if (!task) return u;
	d = dos(-654, 5, 0, 0);                    /* LDF_READ, LDF_DEVICES */
	while ((d = dos(-690, d, 4, 0))) {
		if (L(d + 8) != task || (s = L(d + 28)) < 64 || s >> 30) continue;
		n = L(s * 4 + 4) * 4;                   /* fssm_Device, a BCPL string */
		for (s *= 4, u = 0; u < 14 && B(n + 1 + u) == m[u]; u++) ;
		if (u == 14 && B(n) >= 14) u = L(s);
		else for (m = KEPT "/Documents", u = 0; ; u++) if (!m[u]) { u = B(n) == u ? DOCS_UNIT : NO_UNIT; break; } else if (B(n + 1 + u) != m[u]) { u = NO_UNIT; break; }
		break;
	}
	dos(-660, 5, 0, 0);
	return u;
}
/* the original that a copied program's icon names in its tool type MACFILE */
static u32 original(const char *name)
{
	void *ib = (void *)exec(-552, 37, 0, 0, (u32)"icon.library"); u32 lock = 0, ob, s;
	if (!ib) return 0;
	if ((ob = lc(ib, -78, 0, 0, 0, 0, (u32)name, 0, 0, 0))) {
		if ((s = lc(ib, -96, 0, 0, 0, 0, L(ob + 54), (u32)"MACFILE", 0, 0))) lock = dos(-84, s, -2, 0);
		lc(ib, -90, 0, 0, 0, 0, ob, 0, 0, 0);
	}
	exec(-414, 0, 0, 0, (u32)ib);
	return lock;
}
static void add(const char *name)            /* from the current directory */
{
	struct item *i = &items[it_in % ITEMS]; u32 lock;
	if (it_in - it_out >= ITEMS) return;
	if (!(lock = original(name)) && !(lock = dos(-84, (u32)name, -2, 0))) {
		static const struct EasyStruct e = { sizeof e, 0, (UBYTE *)TITLE, (UBYTE *)"\"%s\" was not found.", (UBYTE *)"OK" };
		lc(IntuitionBase, -588, 0, 0, 0, 0, 0, (u32)&e, 0, (u32)&name);
		return;
	}
	i->unit = unit_of(lock); i->group = groups;
	if (dos(-402, lock, (u32)i->path, sizeof i->path)) { mlog("to open: %s, unit %d\n", i->path, i->unit); it_in++; }
	dos(-90, lock, 0, 0);
}
u32 shell_unit(u32 i) { return i < it_in && items[i].unit != DOCS_UNIT ? items[i].unit : NO_UNIT; }

/* a second start: its files go to the first. 1: taken */
#define NAME "OpenMacProgram"
static int hand_over(void)
{
	u32 p;
	if (!(back = (void *)exec(-666, 0, 0, 0, 0))) return 0;
	for (;;) {
		hand.m.mn_ReplyPort = back; hand.m.mn_Length = sizeof hand; hand.n = it_in; hand.it = items; hand.late = 0;
		exec(-132, 0, 0, 0, 0);
		if ((p = exec(-390, 0, 0, 0, (u32)NAME))) exec(-366, 0, 0, p, (u32)&hand);
		else if ((port = (void *)exec(-666, 0, 0, 0, 0))) { port->mp_Node.ln_Name = NAME; exec(-354, 0, 0, 0, (u32)port); }
		exec(-138, 0, 0, 0, 0);
		if (!p) return 0;
		exec(-384, 0, 0, (u32)back, 0); exec(-372, 0, 0, (u32)back, 0);
		if (!hand.late) return 1;
		dos(-198, 25, 0, 0);                    /* the first is ending: wait for its end, then this one is the first */
	}
}
static const char *shell_open(const struct args *a)
{
	char **f;
	if (!a->files) return 0;
	for (f = a->files; *f; f++) add(*f);
	if (!it_in) return "";
	if (hand_over()) { mlog("handed over: %d\n", it_in); return ""; }
	active = 1;
	return 0;
}

/* ---- the application in the Finder's place */
static u8 node[512], vol[512]; static u32 per, lay_at[64], lay_n;
static int block(u32 b, u8 *to) { return !disk_read(0, b * 512, 512, (u32)to); }
#define EXT(e, i) W((e) + (i) * 2)
/* the volume's block that holds block b of a fork: type 0 or $FF, file id; ext: its first three extents. 0: none */
static u32 where(const u8 *ext, u32 id, u32 type, u32 b)
{
	static u8 x[512]; u32 ab = b / per, i, k, n, at = 0, t;
	for (i = 0; i < 6; i += 2) { if (ab - at < EXT(ext, i + 1)) return W(vol + 28) + (EXT(ext, i) + ab - at) * per + b % per; at += EXT(ext, i + 1); }
	if (id == 3 || !(t = where(vol + 134, 3, 0, 0)) || !block(t, x)) return 0;           /* the extents overflow file's leaves, from the first */
	for (n = L(x + 24); n; n = L(x)) {
		if (!(t = where(vol + 134, 3, 0, n)) || !block(t, x)) return 0;
		for (k = 0; k < W(x + 10); k++) {
			const u8 *r = x + W(x + 510 - 2 * k);
			if (r[1] != type || L(r + 2) != id || W(r + 6) > ab) continue;
			for (i = 0, at = W(r + 6); i < 6; i += 2) { if (ab - at < EXT(r + 8, i + 1)) return W(vol + 28) + (EXT(r + 8, i) + ab - at) * per + b % per; at += EXT(r + 8, i + 1); }
		}
	}
	return 0;
}
static int cat_node(u32 n) { u32 b = where(vol + 150, 4, 0, n); return b && block(b, node); }
static const char *lay(void)
{
	static const char *const no = "The System Folder of the Macintosh volume has no Finder."; u32 dir, n, k, i; const u8 *r, *p = 0;
	if (!block(2, vol) || W(vol) != 0x4244 || !(dir = L(vol + 92))) return "The Macintosh volume has no System Folder.";
	per = L(vol + 20) / 512;
	if (!cat_node(0)) return no;
	for (n = L(node + 16); ; ) {                /* from the root to the leaf where the folder's records begin */
		if (!n || !cat_node(n)) return no;
		if (node[8]) break;
		for (k = 0, n = 0; k < W(node + 10); k++) {
			r = node + W(node + 510 - 2 * k);
			if (n && !(L(r + 2) < dir || (L(r + 2) == dir && !r[6]))) break;
			n = L(r + ((r[0] + 2) & ~1));
		}
	}
	for (;;) {
		for (k = 0; k < W(node + 10); k++) {
			r = node + W(node + 510 - 2 * k); p = r + ((r[0] + 2) & ~1);
			if (L(r + 2) > dir) return no;
			if (L(r + 2) == dir && p[0] == 2 && L(p + 4) == 0x464E4452 && L(p + 8) == 0x4D414353) goto found;
		}
		if (!(n = L(node)) || !cat_node(n)) return no;
	}
found:	if (L(p + 40) < LEN) return no;
	for (i = 0; i <= r[6] && i < 32; i++) fname[i] = r[6 + i];
	for (i = 0; i < LEN / 512; i++) if (!(lay_at[i] = where(p + 86, L(p + 20), 0xFF, i))) return no;
	lay_n = i;
	mlog("shell: the Finder's place at block %d, %d blocks\n", lay_at[0], lay_n);
	return 0;
}
/* disk.c has read n blocks from block b of a volume */
void shell_lay(u32 v, u32 b, u32 n, u32 to)
{
	u32 i, k;
	if (v) return;
	for (i = 0; i < lay_n; i++) if (lay_at[i] - b < n) for (k = 0; k < 512; k += 4) L(to + (lay_at[i] - b) * 512 + k) = L(opener_rsrc + i * 512 + k);
}

/* ---- the gates, in the Mac task. One request at a time is at the application: cur, its names in cn */
static struct item cur; static char *cn[64]; static u32 cn_n, last_group;
static int next(struct request *q)
{
	u32 v, o = 0, i; char *s;
	if (it_out == it_in) return 0;
	cur = items[it_out % ITEMS]; it_out++; at = 1;
	q->first = cur.group != last_group || it_out == 1; last_group = cur.group; q->drive = 0;
	for (v = 0; v < VOLS; v++) if (vols[v].blocks && vols[v].unit == cur.unit && cur.unit != NO_UNIT) q->drive = DRIVE + v;
	for (s = cur.path; *s && *s != ':'; s++) ;
	if (*s) *s++ = 0;
	for (cn_n = 0; *s && cn_n < 64; ) { cn[cn_n++] = s; while (*s && *s != '/') s++; if (*s) *s++ = 0; }
	for (i = 0; i < cn_n && o < sizeof q->names - 33; i++) {
		s = (char *)q->names + o; if (latin_to_mac(cn[i], s + 1, 31)) s[1] = 0;
		s[0] = len(s + 1); o += s[0] + 1;
	}
	q->count = i;
	return 1;
}
/* what could not be opened, for the requester; from the Mac task to the host process */
static struct say { s32 e; u32 want, least, free; char name[64]; } says[8]; static volatile u32 say_in, say_out;
static struct Window *req;
static void result(s32 e, u32 nm, u32 room)
{
	struct say *s = &says[say_in & 7]; const char *l = cn_n ? cn[cn_n - 1] : cur.path; char b[64]; u32 i;
	if (nm) mac_name_to_latin((const u8 *)nm + 1, B(nm), b, sizeof b); else { for (i = 0; i < 63 && l[i]; i++) b[i] = l[i]; b[i] = 0; }
	at = 0;
	if (!e) { opened = 1; idle = 0; shown = 0; mlog("shell: %s opened\n", b); return; }
	if (say_in - say_out >= 8) return;
	s->e = e; s->want = s->least = s->free = 0;
	if (room) { s->want = L(room); s->least = L(room + 4); s->free = L(room + 8); }
	for (i = 0; i < 64; i++) s->name[i] = b[i];
	mlog("shell: %s: %d (%d, %d, %d)\n", s->name, e, s->want, s->least, s->free);
	say_in++;
}
/* The Mac's application menu lists the opener under the name of the file in whose place it stands: its process gets the name of what is on that side. The name stands in the Process Manager's
 * records in the system heap (SysZone, $2A6) and in CurApName; the menu's text is given again at each
 * opening (menus.c). The flag for a program without a menu, onlyBackground, is no way: the System's icons of that menu are then one short, and the program in front ends with a bus error */
static const u8 opener_name[] = "\7AmigaOS";
int shell_is_opener(u32 a) { u32 i; for (i = 0; i <= (u8)fname[0] && MB(a + i) == (u8)fname[i]; i++) ; return fname[0] && i > (u8)fname[0]; }
u32 shell_opener_name(void) { return (u32)opener_name; }
static void name_opener(void)
{
	const u8 *to = opener_name; u32 a = ML(0x2A6), e, i, n = 0;
	if (win_on || a - ram_base >= ram_size || (e = ML(a)) - ram_base >= ram_size) return;
	for (; a + 40 < e; a += 2) {
		for (i = 0; i <= (u8)fname[0] && B(a + i) == (u8)fname[i]; i++) ;
		if (i <= (u8)fname[0] || i < 5) continue;
		for (; i < 24 && !B(a + i); i++) ;       /* a Str31 with nothing behind the name */
		if (i < 24) continue;
		for (i = 0; i < 8; i++) B(a + i) = to[i];
		n++;
	}
	for (i = 0; i < 8; i++) MB(0x910 + i) = to[i];                              /* CurApName */
	mlog("shell: the opener's name at %d places\n", n);
}
void shell_gate(struct gate *g)
{
	u32 *r = g->r; char b[64];
	switch (g->op & 15) {
	case 0:
		if (at) result(LOST, 0, 0);               /* started again by the Mac OS, after an error of its own in the middle of a request */
		if (up++) mlog("shell: the opener is up again\n"); else { ready = 1; name_opener(); }
		if (up > 5) mac_stop("The program in the Finder's place ends again and again");
		break;
	case 1: r[0] = next((struct request *)r[8]); break;
	case 2: result(r[0], r[8], r[9]); break;
	case 3: r[0] = it_in == it_out && say_in == say_out && !req; if (r[0]) closing = 1; break;
	case 4: mac_name_to_latin((const u8 *)r[8] + 1, B(r[8]), b, sizeof b); r[0] = ci_eq(b, (s32)r[0] < 0 ? cur.path : r[0] < cn_n ? cn[r[0]] : ""); break;
	case 5: idle++; break;
	case 6: mac_end(E_QUIT, 0);
	case 7: windows_alive(r[8], r[0], r[9]); break;
	case 9: amiga = 1; break;
	case 8: windows_def(r[0], r[8]); break;
	default: mac_stop("a gate word without a meaning");
	}
}

/* ---- each tick, in the host process */
static void show(void)
{
	shown = 1;
	if (win_on) { windows_show(); return; }
	if (!mac_window) return;
	lc(IntuitionBase, -252, 0, 0, 0, 0, (u32)mac_window->WScreen, 0, 0, 0);
	lc(IntuitionBase, -450, 0, 0, 0, 0, (u32)mac_window, 0, 0, 0);
}
static int window(void)                      /* has the running Mac program a window that is seen? WindowList; WindowRecord: visible 110, nextWindow 144 */
{
	u32 w = L(mp_low + 0x9D6), i;
	for (i = 0; i < 32 && !(w & 1) && w - ram_base < ram_size - 156; i++, w = L(w + 144)) if (B(w + 110)) return 1;
	return 0;
}
static const char *reason(struct say *s, u32 *a)
{
	a[1] = s->e;
	switch (s->e) {
	case POWERPC: return "\"%s\" is a program for the PowerPC processor alone.";
	case NO_PROGRAM: return "No program was found that opens \"%s\".";
	case NO_CODE: return "\"%s\" has no program code: the file's resource fork is missing or empty.";
	case NO_VOLUME: return "\"%s\" is not on a volume that the Mac OS has.";
	case NOT_A_FILE: return "\"%s\" is a drawer or a volume.";
	case LOST: return "\"%s\" was not opened: an error in Macintosh Software Support itself.";
	case ENDED: a[1] = s->want; a[2] = (u32)error_name(s->want); return "\"%s\" has ended with an error: %ld.\n%s\nWhat was not saved in it is lost.";
	case -108: case -601: a[1] = s->least >> 10; a[2] = s->free >> 10; return s->least ? "\"%s\" needs %ld KB of memory.\nThe Mac OS has %ld KB free." : "There is not enough memory for \"%s\".";
	case -605: return "\"%s\" needs more memory than its own settings give it.";
	case -602: return "\"%s\" is not made for 32-bit addresses.";
	case -606: return "\"%s\" runs only in the background.";
	case -43: case -120: return "The Mac OS did not find \"%s\".";
	case -609: case -903: case -600: return "\"%s\": its program runs already and does not take documents.\nOpen it with the program's own menu.";
	}
	if (s->e <= -2800 && s->e >= -2899) return "\"%s\" needs a newer Mac OS, or a part of it that is not there (error %ld).";
	return "\"%s\" was not opened: error %ld of the Mac OS.";
}
static void shell_tick(u32 n)
{
	if (amiga) { amiga = 0; if (mac_window) lc(IntuitionBase, -246, 0, 0, 0, 0, (u32)mac_window->WScreen, 0, 0, 0); }        /* ScreenToBack */
	static u32 a[3], since; struct hand *h; u32 i;
	if (!active) { if (n == 1) show(); return; }
	if (!ready) {                              /* the Shift key held while the Mac OS starts: no extensions (Operating System Utilities, "Start Manager") */
		if (n % 5 == 0 && (u8)(in_h - in_t) < 32) { inq[in_h & 63].key = 1; inq[in_h & 63].code = 0x60; in_h++; }
		if (n == 1800) { mlog("shell: the opener has not come up\n"); show(); }
	} else if (ready == 1) { ready = 2; mlog("shell: the opener is up, Ticks %d\n", L(mp_low + 0x16A)); inq[in_h & 63].key = 1; inq[in_h & 63].code = 0xE0; in_h++; }
	while (port && (h = (void *)exec(-372, 0, 0, (u32)port, 0))) {
		h->late = closing;
		if (!closing) { groups++; for (i = 0; i < h->n && it_in - it_out < ITEMS; i++) { items[it_in % ITEMS] = h->it[i]; items[it_in % ITEMS].group = groups; it_in++; } mlog("shell: %d taken from a second start\n", h->n); }
		exec(-378, 0, 0, 0, (u32)h);
	}
	if (!opened) since = n;                    /* a requester of the Workbench's comes first, one that belongs to the Mac's screen after it is shown */
	else if (!shown && !req && (window() || idle > 6 || n - since > 1200)) { mlog("shell: shown, %s, Ticks %d\n", window() ? "a window" : "no window", L(mp_low + 0x16A)); show(); }
	if (req) { if ((s32)lc(IntuitionBase, -600, 0, 0, 0, 0, (u32)req, 0, 0, 0) != -2) { lc(IntuitionBase, -372, 0, 0, 0, 0, (u32)req, 0, 0, 0); req = 0; say_out++; } }
	else if (say_in != say_out && (shown || !opened)) {
		struct say *s = &says[say_out & 7]; static struct EasyStruct e = { sizeof e, 0, (UBYTE *)TITLE, 0, (UBYTE *)"OK" };
		a[0] = (u32)s->name; e.es_TextFormat = (UBYTE *)reason(s, a);
		req = (void *)lc(IntuitionBase, -594, 0, 0, 0, 0, shown ? (u32)mac_window : 0, (u32)&e, 0, (u32)a);
		if ((u32)req < 2) { req = 0; say_out++; }
	}
}
static const char *shell_start(void) { return active ? lay() : 0; }
static void shell_close(void)
{
	struct Message *m;
	if (req) lc(IntuitionBase, -372, 0, 0, 0, 0, (u32)req, 0, 0, 0);
	if (port) {
		exec(-132, 0, 0, 0, 0);
		exec(-360, 0, 0, 0, (u32)port);
		while ((m = (void *)exec(-372, 0, 0, (u32)port, 0))) { ((struct hand *)m)->late = 1; exec(-378, 0, 0, 0, (u32)m); }
		exec(-138, 0, 0, 0, 0);
		exec(-672, 0, 0, (u32)port, 0);
	}
	if (back) exec(-672, 0, 0, (u32)back, 0);
}
const struct part shell_part = { shell_open, shell_start, shell_tick, shell_close };
