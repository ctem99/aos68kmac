/* The Mac's windows among the Amiga's: each visible Mac window is a window of the default public screen, at the same place and in the same order, so that what
 * one Mac window hides of another in the Mac's picture is hidden by the same Amiga window. The picture is video.c's, what is new in it changes.c's.
 *
 * | Side | What |
 * | the Mac task, gates $3x | the standard window definition for windows with a title bar: the Amiga's frame is their structure region, nothing of a frame is drawn; DragWindow, GrowWindow, TrackGoAway, TrackBox:
 * |      | the answer to what the user did to the Amiga window; SetCursor, InitCursor, SetCCursor: the shape for the Amiga's pointer; ExitToShell |
 * | the host process, each tick | the Amiga windows' messages, the Mac's window list read, Amiga windows opened, moved, closed after it, the new parts of the picture drawn |
 *
 * The Mac's state is the truth. What the user does to an Amiga window is asked of the program by a mouse-down in the window's frame (struct want), and when nothing comes of it the Amiga window goes back.
 * Records and calls: Inside Macintosh: Macintosh Toolbox Essentials, chapter 4 (WindowRecord: portRect 16, visible 110, hilited 111, goAwayFlag 112, spareFlag 113, strucRgn 114,
 * contRgn 118, windowDefProc 126, dataHandle 130, titleHandle 134, nextWindow 144); low memory: Apple's LowMemEqu.a. */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <intuition/intuitionbase.h>
#include <intuition/screens.h>
#include <intuition/imageclass.h>
#include <intuition/pointerclass.h>
#include <graphics/gfxbase.h>
#include <graphics/layers.h>
#include <graphics/view.h>
#include "macprog.h"
#include "settings.h"
void mac_name_to_latin(const u8 *s, int n, char *out, int max);
u32 lcr(void *base, s32 lvo, const u32 *r);
#define intui(o, d0, d1, a0, a1)  lc(IntuitionBase, o, d0, d1, 0, 0, a0, a1, 0, 0)
#define gfx(o, d0, d1, a0, a1)    lc(GfxBase, o, d0, d1, 0, 0, a0, a1, 0, 0)
u8 win_on;
#define RAM(p) ((p) - ram_base < ram_size && !((p) & 1))
#define WINS  64
#define PROCS 16
struct rect { s16 t, l, b, r; };
struct mw {                               /* a window of the Mac's: as read (w: its record, 0: free) and as shown */
	u32 w, zone, zone_new;            /* zone: the program's heap zone; of a window that floats before all programs the one of the program in front */
	struct rect s, c;                 /* structure and content region, global */
	u8 framed, title_bar, grow, close, zoom, floats, hil, seen, z, dirty;
	struct Window *a;
	s16 box[4];                       /* the Amiga window's left, top, width, height as last asked for */
	s16 fix[2]; volatile u8 fixed;    /* 1: the Mac's window is to be moved, its content to this place: v, h */
	s16 pend, ask;                    /* ticks: until our own change must be there; until the program must have answered the user's */
	u32 zoomed;
	char title[64], shown[64];
};
static struct mw win[WINS]; static struct mw *ord[WINS]; static u32 n_ord;          /* ord: from the front to the back, the Mac's order */
static struct proc { u8 mac_arrow; u32 zone, stamp, n, dead, w[WINS]; } proc[PROCS]; static u32 stamp;   /* a process's windows, from the front */
static struct Screen *scr; static struct MsgPort *port;
static void *P96; static u32 planes, deep;
static s32 ox, bl, bt, by, br, bb, bg;    /* the Amiga's x of the Mac's 0; the frame: left, top with and without a title, right, bottom, bottom with a sizing gadget */
static u8 focus, fresh, down; static struct mw *front;
static struct { u32 w; u8 var; } kind[WINS]; static u32 n_kind;                     /* the variant of each window of the standard definition */
static u32 defs[2], def_old[2], n_msg;                       /* the two definitions that windows with a title bar have, handles: 'WDEF' 0 and 1; where they go on, behind their first word: the Mac OS moves them */
/* ---- what the user did, for the program */
enum { W_ACT = 1, W_MOVE, W_SIZE, W_CLOSE, W_ZOOM };
static struct want { u32 kind, w; s16 v, h, x, y; } wants[8]; static volatile u32 wa_in, wa_out; static volatile u8 wa_done; static u32 wa_t;
static void want(u32 k, struct mw *m, s32 v, s32 h, s32 x, s32 y)
{
	struct want *q = &wants[wa_in & 7];
	if (wa_in - wa_out >= 8) return;
	q->kind = k; q->w = m->w; q->v = v; q->h = h; q->x = x; q->y = y; wa_in++; m->ask = 90;
}

/* ==== the Mac task ==== */
extern u16 mp_wins[], mt_RectRgn[], mt_SelectWindow[], mt_MoveWindow[];
static const u16 t_GetTool[] = { 0xA746, 0x4E75 }, t_SetTool[] = { 0xA647, 0x4E75 };
static const u16 patched[] = { 0, 0xA925, 0xA92B, 0xA91E, 0xA83B, 0xA851, 0xA850, 0xAA1C, 0xA9F4 };
#define PATCHES (sizeof patched / sizeof *patched)
static u32 old[PATCHES];
/* a gate in front of a Toolbox call: the call answered (its parameters, n bytes, taken from the stack, the result put behind them) */
void tool_answer(struct gate *g, u32 par, u32 res, u32 v)
{
	u32 sp = g->r[15], ret = ML(sp);
	if (res == 4) ML(sp + 4 + par) = v; else if (res) MW(sp + 4 + par) = v;
	g->r[15] = sp + 4 + par; g->pc = ret;
}
/* the tool traps of this process led to the gates: word 2 * i behind stubs. One that has a patch of its own before ours is left as it is */
void tool_patch(const u16 *traps, u32 n, const u16 *stubs, u32 *olds)
{
	u32 i;
	for (i = 0; i < n; i++) if (traps[i]) {
		mac_trap(t_GetTool, 0, traps[i]);
		if (trap_a0 != (u32)(stubs + i) && (!olds[i] || trap_a0 == olds[i])) { olds[i] = trap_a0; mac_trap(t_SetTool, (u32)(stubs + i), traps[i]); }
	}
}
/* the window definition the opener's window has: ours goes in front, into the words of its header, which it jumps over */
static u32 push_(u32 a) { return cache_push(a); }
static void def_look(u32 i)               /* again when the Mac OS has read it anew */
{
	u32 p = defs[i] ? ML(defs[i]) : 0, d, to = (u32)(mp_wins + (i ? 9 : 0));
	if (!p || MW(p) == 0x4EF9) return;
	if (MB(p) != 0x60 || (d = MB(p + 1)) < 4 || d & 0x80) { mlog("windows: definition %d at %x begins with %x\n", i, p, MW(p)); defs[i] = 0; return; }
	def_old[i] = 2 + d;
	MW(p) = 0x4EF9; MW(p + 2) = to >> 16; MW(p + 4) = to;
	super(push_, 0);
	mlog("windows: definition %d at %x goes on at %x\n", i, p, p + def_old[i]);
}
static void tree_find(void);
void windows_def(u32 i, u32 h) { static const u16 t_HNoPurge[] = { 0xA04A, 0x4E75 }; if (win_on && i < 2) { defs[i] = h; mac_trap(t_HNoPurge, h, 0); def_look(i); tree_find(); } }
#define ROUND 16                          /* 'WDEF' 1, rDocProc: a title bar and round corners, whose size is the variant */
#define NOT_OURS 0x7F                     /* the Mac's own frame is wished for the program */
static int titled(u32 var) { return var != NOT_OURS && ( !(var & ~12u) || var == 5 || var >= ROUND); }         /* documentProc 0, noGrow 4, zoom 8, both 12; movableDBoxProc 5 */
static int framed(u32 var) { return titled(var) || var == 1 || var == 3; }           /* dBoxProc, altDBoxProc: the Amiga's border without a title */
static void read_rect(u32 rgn, struct rect *r) { u32 p = ML(rgn); r->t = MW(p + 2); r->l = MW(p + 4); r->b = MW(p + 6); r->r = MW(p + 8); }
static struct want *asked(u32 w) { struct want *q = &wants[wa_out & 7]; return wa_t && wa_in != wa_out && q->w == w ? q : 0; }
static void wdef(struct gate *g, u32 which)
{
	u32 sp = g->r[15], param = ML(sp + 4), msg = MW(sp + 8), w = ML(sp + 10), var = MW(sp + 14) + which * ROUND, i, v = 0, wdef_old = ML(defs[which]) + def_old[which]; struct rect c; static struct rect s; struct want *q;
	for (i = 0; i < n_kind && kind[i].w != w; i++) ;
	if (i == n_kind && i < WINS) { kind[i].w = w; kind[i].var = setting_here(SET_FRAMES) ? NOT_OURS : var; n_kind++; }
	if (i < WINS && kind[i].var == NOT_OURS) var = NOT_OURS;
	if (msg == 4 && i < n_kind) kind[i] = kind[--n_kind];                    /* wDispose */
	g->pc = wdef_old;
	if (!framed(var) || msg > 2) return;
	if (msg == 1) {                           /* wHit */
		s16 y = param >> 16, x = param;
		read_rect(ML(w + 118), &c); read_rect(ML(w + 114), &s);
		if (y >= c.t && y < c.b && x >= c.l && x < c.r) v = MB(w + 111) && !(var & ~8u) && y >= c.b - 15 && x >= c.r - 15 ? 3 : 1;
		else if (y >= s.t && y < s.b && x >= s.l && x < s.r) {
			v = titled(var) ? 2 : 0;  /* all of the frame is its title bar, but for what the Amiga's gadgets have said */
			if ((q = asked(w))) {
				if (q->kind == W_CLOSE) v = 4;
				if (q->kind == W_SIZE) v = 3;
				if (q->kind == W_ZOOM) {
					u32 d = ML(w + 130); v = 6;
					if (d && MB(w + 113)) { d = ML(d); if ((s16)MW(d + 8) == c.t && (s16)MW(d + 10) == c.l && (s16)MW(d + 12) == c.b && (s16)MW(d + 14) == c.r) v = 5; }
				}
			}
		}
	} else if (msg == 2) {                    /* wCalcRgns: the Mac's own content region, the Amiga's frame round it */
		u32 j[16], t = sp - 32;
		for (i = 0; i < 16; i++) j[i] = g->r[i];
		for (i = 0; i < 12; i += 2) MW(t + i) = MW(sp + 4 + i);
		ML(t + 12) = 0; j[15] = t; mac_jsr(j, wdef_old);
		read_rect(ML(w + 118), &c); s = c;
		{ u32 a[2] = { ML(w + 118), (u32)&s }; mac_tool(mt_RectRgn, "ll", a, 0); }      /* no round corners */
		s.t = c.t - (titled(var) ? bt : by); s.l = c.l - bl; s.b = c.b + (titled(var) && !(var & ~8u) ? bg : bb); s.r = c.r + br;
		{ u32 a[2] = { ML(w + 114), (u32)&s }; mac_tool(mt_RectRgn, "ll", a, 0); }
	}
	tool_answer(g, 12, 4, v);
}
static void select_window(u32 w) { mac_tool(mt_SelectWindow, "l", &w, 0); }
static void move_window(u32 w, s32 h, s32 v, int first) { u32 a[4] = { w, h, v, first }; mac_tool(mt_MoveWindow, "lwwb", a, 0); }
/* the pointer: the program's shape is kept for the Amiga's, the Mac draws an empty one */
static u8 the_arrow[64], shapes[PROCS + 1][68]; static volatile u8 shape_new;            /* of each process; the one in front shows its own */ static const u8 empty[68];
static void take_shape(u32 a, u32 hot) { u32 i, k; u8 *s; for (k = 0; k < PROCS && proc[k].zone != ML(0x2AA); k++) ; s = shapes[k]; a = ha(a); hot = ha(hot); for (i = 0; i < 68; i++) { u8 v = i < 64 ? B(a + i) : B(hot + i - 64); if (s[i] != v) s[i] = v, shape_new = 1; } }
void windows_gate(struct gate *g)
{
	u32 n = g->op & 15, sp = g->r[15]; struct want *q; struct rect c;
	if (!n || n == 9) { wdef(g, n != 0); return; }
	if (n >= PATCHES) mac_stop("a gate word without a meaning");
	g->pc = old[n];
	switch (n) {
	case 1:                                   /* DragWindow (theWindow, startPt, boundsRect) */
		if (!(q = asked(ML(sp + 12)))) return;
		if (q->kind == W_MOVE) move_window(q->w, q->h, q->v, 1);
		select_window(q->w); wa_done = 1; tool_answer(g, 12, 0, 0);
		return;
	case 2:                                   /* GrowWindow (theWindow, startPt, sizeRect): Longint */
		if (!(q = asked(ML(sp + 12))) || q->kind != W_SIZE) return;
		else {
			u32 r = ML(sp + 4); s32 h = q->h, v = q->v;
			if (v < (s16)MW(r)) v = (s16)MW(r);
			if (h < (s16)MW(r + 2)) h = (s16)MW(r + 2);
			if (v > (s16)MW(r + 4)) v = (s16)MW(r + 4);
			if (h > (s16)MW(r + 6)) h = (s16)MW(r + 6);
			read_rect(ML(q->w + 118), &c); wa_done = 1;
			tool_answer(g, 12, 4, v == c.b - c.t && h == c.r - c.l ? 0 : (u32)v << 16 | (u16)h);
		}
		return;
	case 3: if ((q = asked(ML(sp + 8))) && q->kind == W_CLOSE) { wa_done = 1; tool_answer(g, 8, 2, 0x0100); } return;       /* TrackGoAway (theWindow, thePt): Boolean */
	case 4: if ((q = asked(ML(sp + 10))) && q->kind == W_ZOOM) { wa_done = 1; tool_answer(g, 10, 2, 0x0100); } return;      /* TrackBox (theWindow, thePt, partCode): Boolean */
	case 5: if (ML(sp + 4) != (u32)empty) { take_shape(ML(sp + 4), ML(sp + 4) + 64); ML(sp + 4) = (u32)empty; } return;   /* SetCursor (crsr) */
	case 6: { u32 a = ML(ML(g->r[13])) - 108; take_shape(a, a + 64); for (n = 0; n < 64; n++) the_arrow[n] = MB(a + n); return; }          /* InitCursor: QuickDraw's arrow, 108 bytes before thePort */
	case 7: { u32 a = ML(ML(sp + 4)); take_shape(a + 20, a + 84); return; }                                              /* SetCCursor (cCrsr): crsr1Data, crsrMask, crsrHotSpot */
	case 8: { u32 i; for (i = 0; i < PROCS; i++) if (proc[i].zone == ML(0x2AA)) proc[i].n = 0; return; }                  /* ExitToShell */
	}
}
/* a program waits for an event: its traps, and what the Mac's cursor shows of itself is taken away */
void windows_idle(void)
{
	u32 i; extern u16 mt_SetCursor[]; static u32 a5, next_t;
	if (!win_on || mp_srh & 7 || !MB(0x910) || MB(0x910) > 31 || (ML(0x904) == a5 && (s32)(ML(0x16A) - next_t) < 0)) return;       /* CurApName, CurrentA5, Ticks */
	if (ML(0x904) != a5) for (i = 0; i < PROCS; i++) if (proc[i].zone == ML(0x2AA)) proc[i].mac_arrow = setting_here(SET_POINTER);
	a5 = ML(0x904); next_t = ML(0x16A) + 15;
	def_look(0); def_look(1);
	tool_patch(patched, PATCHES, mp_wins, old); menus_idle();
	for (i = 0; i < WINS; i++) if (win[i].w && win[i].fixed && win[i].zone == ML(0x2AA)) {
		u32 w; for (w = ML(0x9D6); w && w != win[i].w; w = ML(w + 144)) ;
		if (w) move_window(w, win[i].fix[1], win[i].fix[0], 0);
		win[i].fixed = 0;
	}
	for (i = 0; i < 68 && !MB(0x844 + i); i++) ;
	if (i < 68) { u32 a = (u32)empty; take_shape(0x844, 0x844 + 64); mac_tool(mt_SetCursor, "l", &a, 0); }
}
/* the opener: the processes that live (address and size of their memory), the one in front; what is not among them has ended */
void windows_alive(u32 a, u32 n, u32 at)
{
	u32 i, k;
	for (i = 0; i < PROCS; i++) if (proc[i].zone) {
		for (k = 0; k < n && proc[i].zone - ML(a + k * 8) >= ML(a + k * 8 + 4); k++) ;
		if (k == n) { proc[i].n = 0; proc[i].dead = 1; }
		else if (ML(a + k * 8) == at && proc[i].stamp != stamp) proc[i].stamp = ++stamp;
	}
}

/* ==== the host process ==== */
static const struct rect *area(const struct mw *m) { return m->framed ? &m->c : &m->s; }
static int region(u32 h, struct rect *r) { u32 p; if (!RAM(h) || !RAM(p = L(h))) return 0; r->t = W(p + 2); r->l = W(p + 4); r->b = W(p + 6); r->r = W(p + 8); return r->b > r->t && r->r > r->l; }
static int same_rect(const struct rect *a, const struct rect *b) { return a->t == b->t && a->l == b->l && a->b == b->b && a->r == b->r; }
/* All windows of all programs hang in one tree of the System's (seen in 7.6.1): layers, which are window records too, windowPic (148) the first in the layer, nextWindow the next behind it,
 * dataHandle (130) the layer it lies in, which tells a layer from a window. A program's layer lies in the program's own heap zone. A root has a layer for windows that float before all programs (Apple Guide, control strip), then one with a layer for each
 * program, the front one first. So it holds what is in no program's WindowList, and the order of all. Looked for once, when the opener asks: the root that leads to the opener's own layer; without one the WindowList of
 * the process that runs is read at each tick */
static u32 root;
static int leads(u32 in, u32 zone, u32 deep_)
{
	u32 n, p;
	for (n = 0, p = ML(in + 148); n < 64 && RAM(p); n++, p = ML(p + 144)) if (ML(p + 130) == in && ((p > zone && p < ML(zone)) || (deep_ && leads(p, zone, deep_ - 1)))) return 1;
	return 0;
}
static void tree_find(void)
{
	u32 p = ML(0x2A6), e = RAM(p) ? ML(p) : 0, q;                             /* SysZone; a zone's first long: its end */
	if (root || !RAM(e)) return;
	for (; p + 176 < e; p += 2) {
		if (MW(p + 108) != 8 || ML(p + 130) || ML(p + 144)) continue;
		q = ML(p + 148);
		if (!RAM(q) || ML(q + 130) != p || !leads(p, ML(0x2AA), 6)) continue;
		root = p; break;
	}
	mlog("windows: the System's window tree %x\n", root);
}
static struct proc *proc_of(u32 zone, int make)
{
	u32 i; struct proc *f = 0;
	for (i = 0; i < PROCS; i++) if (proc[i].zone == zone) return &proc[i]; else if (!proc[i].zone && !f) f = &proc[i];
	if (!make || !f) return 0;
	f->n = f->dead = 0; f->zone = zone; f->stamp = ++stamp;
	return f;
}
/* a window as it is now; 0: not to be seen */
static struct mw *take(u32 w, u32 zone, int floats)
{
	struct rect s, c; struct mw *m = 0; u32 i, h;
	if (!B(w + 110) || !region(L(w + 114), &s) || !region(L(w + 118), &c) || c.l >= (s32)fb_w || c.t >= (s32)fb_h || c.r <= 0 || c.b <= 0) return 0;
	for (i = 0; i < WINS; i++) if (win[i].w == w) { m = &win[i]; break; }
	if (!m) {
		for (i = 0; i < WINS && (win[i].w || win[i].a); i++) ;
		if (i == WINS) return 0;
		m = &win[i]; m->w = w; m->zone = m->zone_new = zone; m->floats = floats; m->hil = 0; m->fixed = 0; m->pend = m->ask = 0; m->title[0] = 0;
		for (i = 0; i < n_kind && kind[i].w != w; i++) ;
		m->framed = i < n_kind && framed(kind[i].var); m->title_bar = i < n_kind && titled(kind[i].var); m->grow = m->title_bar && !(kind[i].var & ~8u); m->zoom = m->title_bar && kind[i].var & 8; m->close = m->title_bar && B(w + 112);
		m->s = s; m->c = c;
	}
	if (!same_rect(&s, &m->s) || !same_rect(&c, &m->c)) { m->s = s; m->c = c; fresh = 2; m->ask = 0; }
	m->zone_new = zone;
	h = L(w + 134);
	if (m->framed && RAM(h) && (i = L(h)) - ram_base < ram_size) mac_name_to_latin((const u8 *)i + 1, B(i) > 62 ? 62 : B(i), m->title, sizeof m->title);
	return m;
}
static struct mw *now_[WINS]; static u32 n_now, front_zone;
/* the windows below a layer, from the front; 0: the Mac's code stands in the middle of a change, the tick after this one looks again */
static int collect(u32 in, u32 zone, u32 deep_)
{
	u32 n, z, p, i; struct mw *m;
	for (n = 0, p = L(in + 148); p; p = L(p + 144)) {
		if (!RAM(p) || ++n > WINS) return 0;
		if (L(p + 130) == in) {
			for (z = 0, i = 0; i < PROCS; i++) if (proc[i].zone && p > proc[i].zone && p < L(proc[i].zone)) z = proc[i].zone;          /* a zone begins with its end */
			if (z && !front_zone) front_zone = z;
			if (deep_ && !collect(p, z, deep_ - 1)) return 0;
		} else if (n_now < WINS && (m = take(p, zone, !zone))) { m->hil = B(p + 111) != 0; now_[n_now++] = m; }
	}
	return 1;
}
/* 1: now_ holds all windows in their order */
static int look(void)
{
	u32 zone = L(mp_low + 0x2AA), w = L(mp_low + 0x9D6), n = 0, i; struct proc *p; struct mw *m;
	if (!RAM(zone) || !(p = proc_of(zone, root || w))) return !root;
	if (!p->dead) menus_look(zone, L(mp_low + 0xA1C), (const u8 *)mp_low + 0x910);                /* MenuList */
	if (root) {
		n_now = 0; i = front_zone; front_zone = 0;
		if (!collect(root, 0, 6)) { front_zone = i; return 0; }
		for (i = 0; i < n_now; i++) if (!now_[i]->zone_new) now_[i]->zone_new = front_zone;       /* what floats has the menus of the program in front */
		if ((p = proc_of(front_zone, 0)) && p->stamp != stamp) p->stamp = ++stamp;
		return 1;
	}
	if (p->dead) return 1;
	for (i = w; i; i = L(i + 144)) if (!RAM(i) || ++n > WINS) return 1;
	for (n = 0; w; w = L(w + 144)) if ((m = take(w, zone, 0))) {
		if (B(w + 111) && !m->hil && p->stamp != stamp) p->stamp = ++stamp;
		m->hil = B(w + 111) != 0; p->w[n++] = w;
	}
	p->n = n;
	return 1;
}
/* without the tree: the processes by the time each was in front */
static void by_process(void)
{
	u32 i, k, last = ~0u; struct proc *p;
	for (n_now = 0;;) {
		for (p = 0, i = 0; i < PROCS; i++) if (proc[i].zone && proc[i].stamp < last && (!p || proc[i].stamp > p->stamp)) p = &proc[i];
		if (!p) break;
		last = p->stamp;
		for (k = 0; k < p->n && n_now < WINS; k++) for (i = 0; i < WINS; i++) if (win[i].w == p->w[k]) { now_[n_now++] = &win[i]; break; }
	}
}
/* the one order of all, and what is no window any more */
static void order(void)
{
	u32 i;
	if (!look()) return;
	if (!root) by_process();
	for (i = 0; i < WINS; i++) win[i].seen = 0;
	if (n_now != n_ord) fresh = 2;
	for (i = 0; i < n_now; i++) { if (ord[i] != now_[i]) fresh = 2; ord[i] = now_[i]; ord[i]->seen = 1; ord[i]->z = i; }
	n_ord = n_now;
	for (i = 0; i < WINS; i++) if (!win[i].seen) win[i].w = 0;
}

/* ---- drawing */
static u8 pen[256]; static u32 rgb[256], have_n; static u16 have[256];         /* have: the pen a colour of the picture holds, 256: none */
static u32 tab8[256], *row; static u8 tab4[256]; static struct BitMap *tmp;
#define LINES 16
static void pens_free(u32 from) { for (; have_n > from; have_n--) if (have[have_n - 1] < 256) gfx(-948, have[have_n - 1], 0, (u32)scr->ViewPort.ColorMap, 0); }        /* ReleasePen */
static void colours(void)
{
	u32 i, k, v, n = 1 << pic_depth, r[11] = { 0 }; static u32 depth;
	static struct TagItem t[] = { { OBP_Precision, PRECISION_ICON }, { OBP_FailIfBad, 0 }, { TAG_DONE, 0 } };
	pic_rgb_new = 0;
	if (depth != pic_depth && !deep) pens_free(0);
	for (i = 0; i < n; i++) {
		u32 q = i & 1 ? n - 1 - (i >> 1) : i >> 1;      /* the ends first: white and black */
		v = pic_rgb[q][0] << 16 | pic_rgb[q][1] << 8 | pic_rgb[q][2];
		if (depth == pic_depth && v == rgb[q]) continue;
		rgb[q] = v;
		if (deep) continue;
		r[8] = (u32)scr->ViewPort.ColorMap; r[1] = pic_rgb[q][0] * 0x01010101u; r[2] = pic_rgb[q][1] * 0x01010101u; r[3] = pic_rgb[q][2] * 0x01010101u; r[9] = (u32)t;
		k = lcr(GfxBase, -840, r);              /* ObtainBestPenA */
		for (; have_n <= q; have_n++) have[have_n] = 256;
		if (have[q] < 256) gfx(-948, have[q], 0, (u32)scr->ViewPort.ColorMap, 0);
		have[q] = k < 256 ? k : 256; pen[q] = k < 256 ? k : 0;
	}
	depth = pic_depth;
	if (pic_depth == 4) for (i = 0; i < 256; i++) tab8[i] = pen[i >> 4] << 8 | pen[i & 15], tab4[i] = pen[i >> 4] << 4 | pen[i & 15];
	if (pic_depth == 2) for (i = 0; i < 256; i++) tab8[i] = pen[i >> 6] << 24 | pen[i >> 4 & 3] << 16 | pen[i >> 2 & 3] << 8 | pen[i & 3];
	if (pic_depth == 1) for (i = 0; i < 16; i++) tab8[i] = pen[i >> 3] << 24 | pen[i >> 2 & 1] << 16 | pen[i >> 1 & 1] << 8 | pen[i & 1];
	fresh = 2;
}
/* pixels x to x + n - 1 of a row of the picture as pens, a byte each; x at a multiple of 8, n rounded up to one of 32 */
static void pens(u32 x, u32 y, u32 n, u32 *t)
{
	const u8 *s = pic_seen + y * pic_bpr + x * pic_depth / 8; u32 i;
	n = (n + 31) >> 5 << 3;                   /* longs */
	if (pic_depth == 8) for (i = 0; i < n; i++, s += 4) t[i] = pen[s[0]] << 24 | pen[s[1]] << 16 | pen[s[2]] << 8 | pen[s[3]];
	else if (pic_depth == 4) for (i = 0; i < n; i++, s += 2) t[i] = tab8[s[0]] << 16 | tab8[s[1]];
	else if (pic_depth == 2) for (i = 0; i < n; i++) t[i] = tab8[*s++];
	else for (i = 0; i < n; i += 2, s++) { t[i] = tab8[*s >> 4]; t[i + 1] = tab8[*s & 15]; }
}
static void blit(struct Window *a, u32 x, u32 y, u32 w, u32 h, s32 dx, s32 dy)
{
	u32 x0 = x & ~7u, off = x - x0, wide = (off + w + 31) & ~31u, n, k, i, r[11] = { 0 }, four = !P96 && pic_depth == 4 && planes <= 4;
	for (; h; h -= n, y += n, dy += n) {
		n = h > LINES ? LINES : h;
		if (deep) {
			for (k = 0; k < n; k++) {
				const u8 *s = pic_seen + (y + k) * pic_bpr; u32 *t = row + k * wide;
				if (pic_depth == 8) for (i = 0; i < w; i++) t[i] = rgb[s[x + i]];
				else for (i = 0; i < w; i++) t[i] = rgb[s[(x + i) * pic_depth >> 3] >> (8 - pic_depth - ((x + i) * pic_depth & 7)) & ((1 << pic_depth) - 1)];
			}
		} else if (four) for (k = 0; k < n; k++) {      /* two pixels a byte, as the picture has them */
			const u8 *s = pic_seen + (y + k) * pic_bpr + x0 / 2; u32 *t = row + k * wide / 4;
			for (i = 0; i < wide / 8; i++, s += 4) t[i] = tab4[s[0]] << 24 | tab4[s[1]] << 16 | tab4[s[2]] << 8 | tab4[s[3]];
		} else for (k = 0; k < n; k++) pens(x0, y + k, off + w, row + k * wide / 4);
		if (P96) {
			struct { const void *mem; s16 bpr, pad; u32 format; } ri = { deep ? (u8 *)row : (u8 *)row + off, deep ? wide * 4 : wide, 0, deep ? 6 : 1 };      /* RGBFB_A8R8G8B8, RGBFB_CLUT */
			r[8] = (u32)&ri; r[0] = r[1] = 0; r[9] = (u32)a->RPort; r[2] = dx; r[3] = dy; r[4] = w; r[5] = n;
			lcr(P96, -102, r);        /* p96WritePixelArray */
		} else {
			gfx(-228, 0, 0, 0, 0);     /* WaitBlit: the rows before may still be read */
			for (k = 0; k < n; k++) chunky_planar(row + k * wide / 4, tmp, k, wide, planes, four);
			r[8] = (u32)tmp; r[0] = off; r[1] = 0; r[9] = (u32)a->RPort; r[2] = dx; r[3] = dy; r[4] = w; r[5] = n; r[6] = 0xC0;
			lcr(GfxBase, -606, r);    /* BltBitMapRastPort */
		}
	}
}
/* a part of the picture into window ord[k], without what the windows from j on that stand in front of it cover */
static void part(u32 k, u32 j, s32 l, s32 t, s32 r, s32 b)
{
	struct mw *m = ord[k]; const struct rect *a = area(m);
	for (; j < k; j++) {
		const struct rect *q = &ord[j]->s;
		if (q->l >= r || q->r <= l || q->t >= b || q->b <= t) continue;
		if (q->t > t) { part(k, j + 1, l, t, r, q->t); t = q->t; }
		if (q->b < b) { part(k, j + 1, l, q->b, r, b); b = q->b; }
		if (q->l > l) part(k, j + 1, l, t, q->l, b);
		if (q->r < r) part(k, j + 1, q->r, t, r, b);
		return;
	}
	blit(m->a, l, t, r - l, b - t, l - a->l + (m->framed ? m->a->BorderLeft : 0), t - a->t + (m->framed ? m->a->BorderTop : 0));
}
static void window_part(u32 k, s32 l, s32 t, s32 r, s32 b)
{
	const struct mw *m = ord[k]; const struct rect *a = area(m); s32 iw, ih;
	if (!m->a) return;
	iw = m->a->Width - (m->framed ? m->a->BorderLeft + m->a->BorderRight : 0); ih = m->a->Height - (m->framed ? m->a->BorderTop + m->a->BorderBottom : 0);
	if (l < a->l) l = a->l;
	if (t < a->t) t = a->t;
	if (r > a->r) r = a->r;
	if (b > a->b) b = a->b;
	if (r > a->l + iw) r = a->l + iw;             /* the user has made the Amiga window smaller, the Mac's not yet */
	if (b > a->t + ih) b = a->t + ih;
	if (l < 0) l = 0;
	if (t < 0) t = 0;
	if (r > (s32)fb_w) r = fb_w;
	if (b > (s32)fb_h) b = fb_h;
	if (l < r && t < b) part(k, 0, l, t, r, b);
}
/* a pop-up menu: the Mac's own call draws it into the picture, outside the windows. A window without a frame shows it while the call runs */
static struct Window *pop; static struct rect pop_r;
static void pop_draw(void) { blit(pop, pop_r.l, pop_r.t, pop_r.r - pop_r.l, pop_r.b - pop_r.t, 0, 0); }
static void pop_tick(void)
{
	static struct rect was;
	if (!popup) { if (pop) { intui(-72, 0, 0, (u32)pop, 0); pop = 0; fresh = 2; } pop_r.t = pop_r.l = 0x7FFF; pop_r.b = pop_r.r = 0; was = pop_r; return; }
	if (pop_r.r <= pop_r.l) return;
	if (!same_rect(&was, &pop_r)) {
		was = pop_r;
		if (pop) intui(-72, 0, 0, (u32)pop, 0);
		struct TagItem t[] = { { WA_PubScreen, (u32)scr }, { WA_Left, pop_r.l + ox }, { WA_Top, pop_r.t }, { WA_Width, pop_r.r - pop_r.l }, { WA_Height, pop_r.b - pop_r.t }, { WA_Borderless, 1 }, { WA_SimpleRefresh, 1 },
			{ WA_NoCareRefresh, 1 }, { WA_BackFill, 1 }, { WA_Activate, 0 }, { WA_RMBTrap, 1 }, { TAG_DONE, 0 } };
		pop = (void *)intui(-606, 0, 0, 0, (u32)t);
	}
	if (pop) pop_draw();
}
static void show(u32 x, u32 y, u32 w, u32 h)
{
	u32 k;
	if (popup) {
		if (x + w > fb_w) w = fb_w - x;
		if ((s16)x < pop_r.l) pop_r.l = x;
		if ((s16)y < pop_r.t) pop_r.t = y;
		if ((s16)(x + w) > pop_r.r) pop_r.r = x + w;
		if ((s16)(y + h) > pop_r.b) pop_r.b = y + h;
		return;
	}
	if (fresh) return;
	for (k = 0; k < n_ord; k++) window_part(k, x, y, x + w, y + h);
}
static void whole(u32 k) { window_part(k, 0, 0, fb_w, fb_h); }

/* ---- the Amiga windows */
static void title_new(struct mw *m) { u32 i; for (i = 0; i < 64; i++) m->shown[i] = m->title[i]; }
static int differs(const char *a, const char *b) { while (*a && *a == *b) a++, b++; return *a != *b; }
/* where the Amiga window belongs: the Mac's place, inside the screen, no larger than it */
static void place(struct mw *m, s16 *b)
{
	s32 x0, y0, w = m->s.r - m->s.l, h = m->s.b - m->s.t, x = m->s.l + ox, y = m->s.t;
	if (m->framed) {
		s32 l = m->a ? m->a->BorderLeft : bl, t = m->a ? m->a->BorderTop : m->title_bar ? bt : by;
		x = m->c.l + ox - l; y = m->c.t - t;
		w = m->c.r - m->c.l + l + (m->a ? m->a->BorderRight : br); h = m->c.b - m->c.t + t + (m->a ? m->a->BorderBottom : m->grow ? bg : bb);
	}
	if (w > scr->Width) w = scr->Width;
	if (h > scr->Height) h = scr->Height;
	x0 = x; y0 = y;
	if (x + w > scr->Width) x = scr->Width - w;
	if (y + h > scr->Height) y = scr->Height - h;
	b[0] = x = x < 0 ? 0 : x; b[1] = y = y < 0 ? 0 : y; b[2] = w; b[3] = h;
	if (m->a && (x != x0 || y != y0) && !m->fixed) { m->fix[0] = m->c.t + y - y0; m->fix[1] = m->c.l + x - x0; m->fixed = 1; }        /* an Amiga window lies wholly on its screen */
}
static char prog[34];
static void pointer_to(struct Window *a);
static void open_window(struct mw *m)
{
	s16 b[4], z[4]; u32 i;
	place(m, b); title_new(m);
	z[0] = 0; z[1] = bt; z[2] = scr->Width; z[3] = scr->Height - bt;
	struct TagItem t[] = { { WA_PubScreen, (u32)scr }, { WA_Left, b[0] }, { WA_Top, b[1] }, { WA_Width, b[2] }, { WA_Height, b[3] }, { WA_SimpleRefresh, 1 }, { WA_ReportMouse, 1 }, { WA_NewLookMenus, 1 },
		{ WA_BackFill, 1 /* LAYERS_NOBACKFILL */ }, { WA_ScreenTitle, (u32)prog }, { WA_NotifyDepth, 1 }, { WA_Activate, 0 }, { m->framed ? TAG_IGNORE : WA_Borderless, 1 },
		{ m->title_bar ? TAG_MORE : TAG_DONE, 0 } };
	struct TagItem f[] = { { WA_Title, (u32)m->shown }, { WA_DragBar, 1 }, { WA_DepthGadget, 1 }, { WA_CloseGadget, m->close }, { WA_SizeGadget, m->grow }, { WA_SizeBBottom, 1 }, { WA_MinWidth, 80 }, { WA_MinHeight, 50 },
		{ WA_MaxWidth, 0xFFFF }, { WA_MaxHeight, 0xFFFF }, { m->zoom ? WA_Zoom : TAG_IGNORE, (u32)z }, { TAG_DONE, 0 } };
	t[sizeof t / sizeof *t - 1].ti_Data = (u32)f;
	if (!(m->a = (void *)intui(-606, 0, 0, 0, (u32)t))) { mlog("windows: a window of %d x %d could not be opened\n", b[2], b[3]); m->ask = 60; return; }
	m->a->UserPort = port; m->a->UserData = (void *)m;
	intui(-150, IDCMP_CLOSEWINDOW | IDCMP_CHANGEWINDOW | IDCMP_REFRESHWINDOW | IDCMP_MOUSEBUTTONS | IDCMP_MOUSEMOVE | IDCMP_RAWKEY | IDCMP_ACTIVEWINDOW | IDCMP_INACTIVEWINDOW | IDCMP_MENUPICK, 0, (u32)m->a, 0);       /* ModifyIDCMP */
	for (i = 0; i < 4; i++) m->box[i] = (&m->a->LeftEdge)[i];
	m->zoomed = m->a->Flags & WFLG_ZOOMED; m->pend = 0; m->ask = 0; fresh = 2;
	if (m->title_bar && (m->a->BorderLeft != bl || m->a->BorderTop != bt || m->a->BorderRight != br || m->a->BorderBottom != (m->grow ? bg : bb)))
		mlog("windows: a frame of %d, %d, %d, %d, not %d, %d, %d, %d\n", m->a->BorderLeft, m->a->BorderTop, m->a->BorderRight, m->a->BorderBottom, bl, bt, br, m->grow ? bg : bb);
	pointer_to(m->a);
	menus_window(m->a, m->zone, 1);
	mlog("windows: %x \"%s\" at %d,%d, %d x %d, %s\n", m->w, m->title, b[0], b[1], b[2], b[3], m->framed ? "the Amiga's frame" : "its own frame");
}
/* a window with a port shared by all: its messages first (intuition.doc, CloseWindow) */
static void close_window(struct mw *m)
{
	struct Message *q, *n; struct Window *a = m->a;
	if (!a) return;
	menus_window(a, m->zone, 0);
	exec(-132, 0, 0, 0, 0);
	for (q = (void *)port->mp_MsgList.lh_Head; (n = (void *)q->mn_Node.ln_Succ); q = n) if (((struct IntuiMessage *)q)->IDCMPWindow == a) { exec(-252, 0, 0, 0, (u32)q); exec(-378, 0, 0, 0, (u32)q); }      /* Remove, ReplyMsg */
	a->UserPort = 0; intui(-150, 0, 0, (u32)a, 0);
	exec(-138, 0, 0, 0, 0);
	if (front == m) front = 0;
	intui(-72, 0, 0, (u32)a, 0); m->a = 0; fresh = 2;
}
/* the pointer's shape: the Mac's black is the Amiga pointer's dark colour, its white the light one */
static u16 *sprite; static u8 blank, arrow; static u32 pobj;
static void pointer_to(struct Window *a)
{
	struct TagItem t[] = { { WA_Pointer, pobj }, { TAG_DONE, 0 } };
	t[0].ti_Data = arrow ? 0 : pobj;          /* 0: the user's own */
	if (pobj) intui(-816, 0, 0, (u32)a, (u32)t);                              /* SetWindowPointerA */
}
static void pointer(void)
{
	u32 i, k, f = PROCS, b = W(mp_low + 0x8D0) >> 15 || B(mp_low + 0x8D2), o = pobj; static u32 was = ~0u; const u8 *shape;       /* CrsrState below 0: hidden; CrsrObscure */
	static struct BitMap bm = { 2, 16, 0, 2, 0 };
	for (i = 0; i < PROCS; i++) if (proc[i].zone && (f == PROCS || proc[i].stamp > proc[f].stamp)) f = i;
	if (!shape_new && b == blank && f == was) return;
	shape_new = 0; blank = b; was = f; shape = shapes[f];
	for (i = k = 0; i < 64; i++) k |= shape[i];
	if (!k) return;                           /* none yet */
	arrow = !b && f < PROCS && !proc[f].mac_arrow;
	for (i = 0; arrow && i < 64; i++) if (shape[i] != the_arrow[i]) arrow = 0;
	for (i = 0; i < 16; i++) {
		u32 d = W(shape + i * 2), k = W(shape + 32 + i * 2);
		sprite[i] = b ? 0 : k & ~d; sprite[16 + i] = b ? 0 : k | d;
	}
	/* an object of pointerclass has the screen's own pixels; the former one goes when no window has it any more */
	bm.Planes[0] = (u8 *)sprite; bm.Planes[1] = (u8 *)(sprite + 16);
	{ struct TagItem t[] = { { POINTERA_BitMap, (u32)&bm }, { POINTERA_XOffset, -(s32)shape[67] }, { POINTERA_YOffset, -(s32)shape[65] }, { POINTERA_WordWidth, 1 }, { POINTERA_XResolution, POINTERXRESN_SCREENRES }, { POINTERA_YResolution, POINTERYRESN_SCREENRES }, { TAG_DONE, 0 } };
	  if (!(pobj = lc(IntuitionBase, -636, 0, 0, 0, 0, 0, (u32)"pointerclass", (u32)t, 0))) { pobj = o; return; } }
	for (i = 0; i < WINS; i++) if (win[i].a) pointer_to(win[i].a);
	if (o) intui(-642, 0, 0, o, 0);             /* DisposeObject */
}
static void in_put(u32 key, u32 code, s32 x, s32 y) { struct inp *q; if ((u8)(in_h - in_t) >= 60) return; q = &inq[in_h & 63]; q->key = key; q->code = code; q->x = x < 0 ? 0 : x; q->y = y < 0 ? 0 : y; in_h++; }
static s32 mx, my;
static struct mw *of(struct Window *a) { u32 i; for (i = 0; i < WINS; i++) if (win[i].a == a) return &win[i]; return 0; }
static void messages(void)
{
	struct IntuiMessage *q; u32 i;
	while ((q = (void *)exec(-372, 0, 0, (u32)port, 0))) {
		u32 cl = q->Class, c = q->Code, u = q->Qualifier; struct mw *m = of(q->IDCMPWindow); s32 x = q->MouseX, y = q->MouseY;
		if (menus_message(q)) continue;                         /* it replies itself */
		if (m && m->a) { x += area(m)->l - (m->framed ? m->a->BorderLeft : 0); y += area(m)->t - (m->framed ? m->a->BorderTop : 0); }
		exec(-378, 0, 0, 0, (u32)q); n_msg++;
		if (!m || !m->w) continue;
		if (cl & (IDCMP_MOUSEMOVE | IDCMP_MOUSEBUTTONS | IDCMP_ACTIVEWINDOW)) { mx = x; my = y; in_x = x < 0 ? 0 : x; in_y = y < 0 ? 0 : y; in_move = 1; }
		switch (cl) {
		case IDCMP_RAWKEY:
			if (c == 0x45 && u & 8 && u & 0xC0) mac_end(E_KEY, 0);
			else if (!(u & 0x200)) in_put(1, c, 0, 0);
			break;
		case IDCMP_MOUSEBUTTONS:
			if ((c & 0x7F) != 0x68) break;
			in_put(3, 0, x, y); in_put(2, c & 0x80, 0, 0); down = !(c & 0x80);
			break;
		case IDCMP_ACTIVEWINDOW:
			focus = 1;
			if (!m->hil && !(x >= area(m)->l && x < area(m)->r && y >= area(m)->t && y < area(m)->b && u & 0x4000)) want(W_ACT, m, 0, 0, x, y);
			menus_active(m->a, m->zone, 1);
			break;
		case IDCMP_INACTIVEWINDOW:
			focus = 0; menus_active(0, 0, 0);
			if (down) { in_put(2, 0x80, 0, 0); down = 0; }
			for (i = 0x60; i < 0x68; i++) if (i != 0x62) in_put(1, i | 0x80, 0, 0);          /* the keys held */
			break;
		case IDCMP_CLOSEWINDOW: want(W_CLOSE, m, 0, 0, x, y); break;
		case IDCMP_CHANGEWINDOW: if (c == CWCODE_DEPTH) fresh |= 4; break;
		case IDCMP_REFRESHWINDOW:
			intui(-354, 0, 0, (u32)m->a, 0);                /* BeginRefresh */
			whole(m->z);
			intui(-366, 1, 0, (u32)m->a, 0);
			break;
		}
	}
}
struct Window *windows_of(u32 zone, u32 i) { u32 k; for (k = 0; k < WINS; k++) if (win[k].a && win[k].zone == zone && !i--) return win[k].a; return 0; }
int windows_modal(struct Window *a) { struct mw *m = a ? of(a) : 0; return m && m->w && !m->title_bar && W(m->w + 108) == 2; }        /* windowKind: dialogKind */
void windows_click(s32 x, s32 y) { in_put(3, 0, x, y); in_put(2, 0, 0, 0); in_put(2, 0x80, 0, 0); in_put(3, 0, mx, my); }
/* a visible place of a window's frame in the Mac's order, for a mouse-down there: x, y when it is one */
static int in(const struct rect *r, s32 x, s32 y) { return y >= r->t && y < r->b && x >= r->l && x < r->r; }
static int seen_at(const struct mw *m, s32 x, s32 y)
{
	u32 k;
	if (x < 0 || y < 20 || x >= (s32)fb_w || y >= (s32)fb_h || !in(&m->s, x, y) || in(&m->c, x, y)) return 0;
	for (k = 0; k < m->z; k++) if (in(&ord[k]->s, x, y)) return 0;
	return 1;
}
static int spot(const struct mw *m, s32 *x, s32 *y)
{
	s32 i, j;
	if (seen_at(m, *x, *y)) return 1;
	for (j = m->s.t + 1; j < m->s.b; j += 3) for (i = m->s.l + 1; i < m->s.r; i += 5) if (seen_at(m, i, j)) { *x = i; *y = j; return 1; }
	return 0;
}
static struct mw *mw_of(u32 w) { u32 i; for (i = 0; i < WINS; i++) if (win[i].w == w) return &win[i]; return 0; }
/* the clicks for the program, one after the other */
static void ask(void)
{
	struct want *q = &wants[wa_out & 7]; struct mw *m; s32 x, y;
	if (wa_t && (wa_done || !--wa_t || !mw_of(q->w))) {
		if (!wa_done && mw_of(q->w)) mlog("windows: %d of %x not taken\n", q->kind, q->w);
		if ((m = mw_of(q->w))) m->ask = wa_done ? 6 : 0;
		wa_t = 0; wa_out++;
	}
	if (wa_t || wa_in == wa_out || down) return;
	q = &wants[wa_out & 7]; m = mw_of(q->w); x = q->x; y = q->y;
	if (!m || (q->kind == W_ACT && m->hil) || !spot(m, &x, &y)) { if (m && !m->hil) mlog("windows: no visible place of %x\n", m->w); if (m) m->ask = 0; wa_out++; return; }
	wa_done = 0; wa_t = q->kind == W_CLOSE || q->kind == W_ZOOM ? 600 : 90;       /* a program that is busy takes the click later */
	mlog("windows: %d of %x at %d,%d\n", q->kind, q->w, x, y);
	windows_click(x, y);
}
/* what the user has done to the Amiga windows, and the Mac's places on them */
static void follow(struct mw *m)
{
	struct Window *a = m->a; s16 b[4], *n = &a->LeftEdge; u32 i; int at = 1;
	for (i = 0; i < 4; i++) if (n[i] != m->box[i]) at = 0;
	if (at) m->pend = 0;
	if (m->pend) { m->pend--; return; }
	if (!at && !m->ask) {                    /* not ours: the user's */
		u32 z = a->Flags & WFLG_ZOOMED; s32 w = n[2] - a->BorderLeft - a->BorderRight, h = n[3] - a->BorderTop - a->BorderBottom;
		if (m->zoom && z != m->zoomed) want(W_ZOOM, m, 0, 0, -1, -1);
		else if (n[2] != m->box[2] || n[3] != m->box[3]) want(W_SIZE, m, h, w, -1, -1);
		else want(W_MOVE, m, n[1] + (m->framed ? a->BorderTop : 0), n[0] - ox + (m->framed ? a->BorderLeft : 0), -1, -1);
		m->zoomed = z; for (i = 0; i < 4; i++) m->box[i] = n[i];
		return;
	}
	if (m->ask) { m->ask--; for (i = 0; i < 4; i++) m->box[i] = n[i]; return; }
	place(m, b);
	for (i = 0; i < 4 && b[i] == n[i]; i++) ;
	if (i == 4) return;
	for (i = 0; i < 4; i++) m->box[i] = b[i];
	m->pend = 25;
	lc(IntuitionBase, -486, b[0], b[1], b[2], b[3], (u32)a, 0, 0, 0);                 /* ChangeWindowBox */
}
/* the Amiga's order of our windows made the Mac's, a step at a time */
static u32 wait_order;
static void restack(void)
{
	struct mw *have_[WINS]; struct Layer *y; u32 n = 0, i, k; static u8 user;
	if (fresh & 4) { fresh &= ~4; if (!wait_order) user = 1; }
	if (wait_order) wait_order--;
	exec(-132, 0, 0, 0, 0);
	for (y = scr->LayerInfo.top_layer; y && n < WINS; y = y->back) { struct mw *m = y->Window ? of(y->Window) : 0; if (m && m->w) have_[n++] = m; }
	exec(-138, 0, 0, 0, 0);
	for (i = 0, k = 0; i < n_ord; i++) if (ord[i]->a) { if (k >= n || have_[k] != ord[i]) break; k++; }
	if (i == n_ord) { user = 0; return; }
	if (wait_order || k >= n || wa_t) return;
	if (user) { user = 0; wait_order = 90; want(W_ACT, have_[0], 0, 0, -1, -1); return; }              /* the user has put one behind: the one now in front becomes the Mac's */
	wait_order = 15;
	intui(-480, 0, 0, (u32)ord[i]->a, (u32)have_[k]->a);                              /* MoveWindowInFrontOf */
}
#ifdef DRAWTIME                           /* make CDEF=-DDRAWTIME: E clocks for the ticks and for the drawing of all windows, every two seconds */
static void *TB; static u32 t_tick, t_whole, n_whole, t_col, n_col;
static u32 now(void) { u32 e[2]; if (!TB) TB = (void *)exec(-276, 0, 0, (u32)SysBase + 350, (u32)"timer.device"); lc(TB, -60, 0, 0, 0, 0, (u32)e, 0, 0, 0); return e[1]; }
#define TIMED(sum, count, what) { u32 t_ = now(); what; sum += now() - t_; count; }
static void tick_(u32 n);
void windows_tick(u32 n)
{
	u32 t = now(); tick_(n); t_tick += now() - t;
	if (n % 120 == 0) { mlog("time: 120 ticks %d; all windows drawn %d times %d; colours %d times %d\n", t_tick, n_whole, t_whole, n_col, t_col); t_tick = t_whole = n_whole = t_col = n_col = 0; }
}
static void tick_(u32 n)
#else
#define TIMED(sum, count, what) what;
void windows_tick(u32 n)
#endif
{
	u32 i; struct mw *f = 0;
	messages();
	if (menus_tick(n)) { order(); if (pic_rgb_new == 0) changes(show); return; }      /* Intuition waits for an answer: none of its calls */
	order(); ask();
	for (i = 0; i < 33; i++) prog[i] = 0;
	mac_name_to_latin((const u8 *)mp_low + 0x911, B(mp_low + 0x910) > 31 ? 31 : B(mp_low + 0x910), prog, sizeof prog);
	for (i = 0; i < WINS; i++) {
		struct mw *m = &win[i];
		if (!m->w) { close_window(m); continue; }
		if (!m->a) { if (m->ask) m->ask--; else open_window(m); if (!m->a) continue; }
		if (m->title_bar && differs(m->title, m->shown)) { title_new(m); lc(IntuitionBase, -276, 0, 0, 0, 0, (u32)m->a, (u32)m->shown, ~0u, 0); }          /* SetWindowTitles */
		if (m->zone_new != m->zone) {             /* another program is in front: its menus for what floats */
			menus_window(m->a, m->zone, 0); m->zone = m->zone_new; menus_window(m->a, m->zone, 1);
			if (((struct IntuitionBase *)IntuitionBase)->ActiveWindow == m->a) menus_active(m->a, m->zone, 1);
		}
		follow(m);
	}
	for (i = 0; i < PROCS; i++) if (proc[i].dead) { menus_look(proc[i].zone, 0, 0); proc[i].zone = proc[i].dead = 0; }        /* its windows are closed */
	restack();
	for (i = 0; i < n_ord && !f; i++) if (ord[i]->hil && ord[i]->a && !ord[i]->floats) f = ord[i];
	for (i = 0; i < n_ord && !f; i++) if (ord[i]->a) f = ord[i]->hil ? ord[i] : 0;
	if (f && f != front && focus) intui(-450, 0, 0, (u32)f->a, 0);                      /* ActivateWindow */
	if (f) front = f;
	pointer();
	if (pic_rgb_new) TIMED(t_col, n_col++, colours())
	changes(show);
	pop_tick();
	if (!popup && fresh & 3) { TIMED(t_whole, n_whole++, for (i = 0; i < n_ord; i++) whole(i)) fresh--; }
}
void windows_show(void) { focus = 1; front = 0; }

/* ---- which screen, how large the Mac's is */
int windows_open(void)
{
	struct Screen *s; struct DrawInfo *di; struct Image *im; u32 id;
	if (((struct Library *)GfxBase)->lib_Version < 39 || setting(SET_WINDOWS)) return 0;
	if (!(s = (void *)intui(-510, 0, 0, 0, 0))) return 0;                             /* LockPubScreen: the default one */
	scr = s; id = gfx(-792, 0, 0, (u32)&s->ViewPort, 0);
	planes = gfx(-960, 0, 4, (u32)s->RastPort.BitMap, 0);                              /* GetBitMapAttr, BMA_DEPTH */
	P96 = (void *)exec(-552, 2, 0, 0, (u32)"Picasso96API.library");
	if (P96 && !lc(P96, -84, id, 6, 0, 0, 0, 0, 0, 0)) { exec(-414, 0, 0, 0, (u32)P96); P96 = 0; }          /* p96GetModeIDAttr, P96IDA_ISP96 */
	deep = P96 && planes > 8;
	bl = s->WBorLeft; br = s->WBorRight; bb = bg = s->WBorBottom; by = s->WBorTop; bt = by + s->Font->ta_YSize + 1;
	if ((di = (void *)intui(-690, 0, 0, (u32)s, 0))) {                                /* the sizing gadget's height, by its image */
		struct TagItem t[] = { { SYSIA_Which, SIZEIMAGE }, { SYSIA_DrawInfo, (u32)di }, { SYSIA_Size, s->Flags & SCREENHIRES ? SYSISIZE_MEDRES : SYSISIZE_LOWRES }, { TAG_DONE, 0 } };
		if ((im = (void *)lc(IntuitionBase, -636, 0, 0, 0, 0, 0, (u32)"sysiclass", (u32)t, 0))) { if (im->Height > bg) bg = im->Height; intui(-642, 0, 0, (u32)im, 0); }        /* NewObjectA, DisposeObject */
		intui(-696, 0, 0, (u32)s, (u32)di);
	}
	ox = bl; fb_w = s->Width - bl - br; fb_h = s->Height - bg;             /* so that a window as large as the Mac's screen has room for its frame */
	if (s->Width < 512 || s->Height < 342 || (!P96 && planes > 8) || !(port = (void *)exec(-666, 0, 0, 0, 0)) || !menus_open(s)) { windows_close(); return 0; }
	if (fb_w > 2048) fb_w = 2048;
	fb_depth = planes > 4 ? 8 : planes > 2 ? 4 : planes;
	if (fb_depth == 3) fb_depth = 4;
	fb_bpr = ((fb_w + 31) & ~31u) * fb_depth / 8;
	if (fb_h > (PIC_TABS - 4) * 0x40000 / fb_bpr) fb_h = (PIC_TABS - 4) * 0x40000 / fb_bpr;
	win_on = 1;
	mlog("windows: public screen %d x %d, %d bits, %s; the frame %d, %d, %d, %d (%d); the Mac's screen %d x %d, %d bits\n", s->Width, s->Height, planes, P96 ? "Picasso96" : "chip set", bl, bt, br, bb, bg, fb_w, fb_h, fb_depth);
	return 1;
}
#define ROWS (((fb_w + 63) & ~31u) * LINES * (deep ? 4 : 1))
const char *windows_start(void)
{
	sprite = (void *)AllocMem(72, 0x10002); row = (void *)AllocMem(ROWS, 0x10000);
	if (!P96) tmp = (void *)lc(GfxBase, -918, (fb_w + 63) & ~31u, LINES, planes, 1, 0, 0, 0, 0);          /* AllocBitMap, BMF_CLEAR */
	if (!sprite || !row || (!P96 && !tmp) || !changes_open()) return "There is not enough free memory for the windows.";
	mlog("windows: depth at %x, row %x, colours %x, pens %x, win %x\n", (u32)&pic_depth, (u32)&pic_bpr, (u32)pic_rgb, (u32)pen, (u32)win);
	return 0;
}
void windows_close(void)
{
	u32 i;
	for (i = 0; i < WINS; i++) close_window(&win[i]);
	popup = 0; pop_tick();
	menus_close();
	if (scr) pens_free(0);
	if (pobj) intui(-642, 0, 0, pobj, 0);
	pobj = 0;
	if (tmp) gfx(-924, 0, 0, (u32)tmp, 0);
	if (sprite) FreeMem(sprite, 72);
	if (row) FreeMem(row, ROWS);
	if (port) exec(-672, 0, 0, (u32)port, 0);
	if (scr) intui(-516, 0, 0, 0, (u32)scr);
	if (P96) exec(-414, 0, 0, 0, (u32)P96);
	if (win_on) changes_close();
	tmp = 0; sprite = 0; row = 0; port = 0; scr = 0; P96 = 0; win_on = 0;
}
