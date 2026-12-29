/* The Mac's menus as Intuition menu strips on the Mac programs' windows: made by gadtools.library from the menu list of the window's process, used like any Amiga program's, by the right button and by
 * the Amiga key.
 *
 * | Event | What follows |
 * | the menu button (IDCMP_MENUVERIFY, MENUHOT) | the message is held; the program gets a mouse-down in its menu bar, brings its menus up to date and calls MenuSelect, which is ours (gate $70) and waits there. If only marks and
 * |      | enabled items have changed they are set in place and the menu comes up; else it is cancelled, the strip made anew, and the button's event given again (input.device) |
 * | the choice (IDCMP_MENUPICK) | MenuSelect's result |
 * | a choice without a MenuSelect that waits: the Amiga key, a menu program that sends no MENUVERIFY, a program that was busy | the mouse-down then, and MenuSelect answers with the choice at once, if the item is still enabled |
 * | 4 times a second while one of the windows is active | the strip is compared with the Mac's menus, so that the ways without MENUVERIFY show them as they are |
 *
 * The names stand in the screen's bar while a window of the program is active: they are the windows' screen title, and the strip's menus are laid out where the names stand in it. The left button on a name is made the menu
 * button for that press (an input handler before Intuition's). Where another program writes over the bar, which is seen in its pixels, a window of ours lies over its left part and has the names.
 *
 * Inside Macintosh: Macintosh Toolbox Essentials, chapter 3: MenuInfo (menuID 0, menuProc 6, enableFlags 10, title 14, then the items: text, icon, key, mark, style), "The Menu List". Left out: the Help and the
 * application menu (-16490, -16489) and the keyboard menu (-16491). */
#include <exec/types.h>
#include <devices/inputevent.h>
#include <intuition/intuition.h>
#include <intuition/intuitionbase.h>
#include <intuition/screens.h>
#include <exec/interrupts.h>
#include <graphics/gfxbase.h>
#include <graphics/rastport.h>
#include <graphics/text.h>
#include <libraries/gadtools.h>
#include "macprog.h"
#include "settings.h"
void mac_name_to_latin(const u8 *s, int n, char *out, int max);
#define intui(o, d0, d1, a0, a1)  lc(IntuitionBase, o, d0, d1, 0, 0, a0, a1, 0, 0)
#define gt(o, a0, a1, a2)         lc(GadTools, o, 0, 0, 0, 0, a0, a1, a2, 0)
#define RAM(p) ((p) - ram_base < ram_size && !((p) & 1))
static void *GadTools; static u32 vi; static struct Screen *scr;
#define STRIPS 16
#define MAXN   700                        /* titles, items and items below them, of one process */
static struct strip { u32 zone, list, sum, marks; struct Menu *m; struct NewMenu *nm; char bar[160], name[34]; u8 names, full; } strips[STRIPS];       /* marks: menus (by their place) that had a marked item */
#define ROOM(n) ((n) * (sizeof(struct NewMenu) + 40))
static struct Window *act; static struct strip *act_s;
enum { M_IDLE, M_ASKED, M_REDO, M_OPEN, M_PICKED };
static volatile u8 st; static u8 primed; static u32 timer, pick; static struct IntuiMessage *held;
static volatile u8 waits, have; static volatile u32 result;               /* MenuSelect waits; its result is there */

/* ==== the Mac task ==== */
extern u16 mp_menus[], mt_SystemMenu[];
static const u16 patched[] = { 0xA93D, 0xA80B }; static u32 old[2];
volatile u8 popup;                        /* PopUpMenuSelect runs: what it draws outside the windows is shown (windows.c) */
static struct strip *strip_of(u32 zone, int make);
void menus_idle(void) { struct strip *s = strip_of(ML(0x2AA), 0); if (s) { u8 f = setting_here(SET_NAME); s->names = !setting_here(SET_MENUS); if (f != s->full) s->full = f, s->sum++; } tool_patch(patched, 2, mp_menus, old); }
static const u16 patched_[] = { 0xA947, 0xA826, 0xA933 }; static u32 old_[3];
void menus_own_idle(void) { static u32 a5; if (mp_srh & 7 || ML(0x904) == a5) return; a5 = ML(0x904); tool_patch(patched_, 3, mp_menus + 2, old_); }
void menus_gate(struct gate *g)
{
	u32 sp = g->r[15], r, i;
	if ((g->op & 15) == 0) {                  /* MenuSelect (startPt): Longint */
		if (!have && st != M_IDLE) { waits = 1; host_idle(); g->pc = (u32)mp_menus; return; }      /* once more: the Mac's interrupts come in between */
		r = have ? result : 0; have = waits = 0;
		if (r & 0x80000000) { mac_tool(mt_SystemMenu, "l", &r, 0); r = 0; }                /* a desk accessory's menu */
		tool_answer(g, 4, 4, r);
		return;
	}
	if ((g->op & 15) == 1) {                  /* PopUpMenuSelect (menu, top, left, popUpItem): Longint */
		u32 j[16], t = sp - 32;
		for (i = 0; i < 16; i++) j[i] = g->r[i];
		for (i = 0; i < 10; i += 2) MW(t + i) = MW(sp + 4 + i);
		ML(t + 10) = 0; j[15] = t;
		popup = 1; mac_jsr(j, old[1]); popup = 0;
		tool_answer(g, 10, 4, ML(t + 10));
		return;
	}
	if ((g->op & 15) <= 4) {                  /* SetMenuItemText (theMenu, item, itemString), InsertMenuItem (theMenu, itemString, afterItem), AppendMenu (menu, data): on the screen of its own (shell.c) */
		i = (g->op & 15) - 2; r = sp + (i == 1 ? 6 : 4);
		if (shell_is_opener(ML(r))) ML(r) = shell_opener_name();
		g->pc = old_[i];
		return;
	}
	mac_stop("a gate word without a meaning");
}

/* ==== the host process ==== */
struct item { u32 n, key, mark; const u8 *text; };
static u32 info(u32 h) { u32 p; return RAM(h) && (p = L(h)) - ram_base < ram_size - 300 ? p : 0; }
/* the item of a menu at p, and where the next one begins; 0 behind the last */
static u32 item(u32 p, struct item *i) { u32 n; if (p - ram_base >= ram_size - 300 || !(n = B(p))) return 0; i->text = (void *)p; i->key = B(p + n + 2); i->mark = B(p + n + 3); i->n++; return p + n + 5; }
#define FIRST(m) ((m) + 15 + B((m) + 14))
static int bar(const struct item *i) { return i->text[0] == 1 && i->text[1] == '-'; }
static int enabled(u32 menu, u32 n) { u32 f = L(menu + 10); return f & 1 && (n > 31 || f >> n & 1); }
/* a menu of the list by its number: of the bar (hier 0) or below it */
static u32 menu_at(u32 list, u32 hier, u32 k)
{
	u32 p = info(list), n;
	if (!p) return 0;
	n = W(p);
	if (hier) { if (n > 6 * 200) return 0; p += n + 6; n = W(p); }
	return n > 6 * 200 || (k + 1) * 6 > n ? 0 : info(L(p + (k + 1) * 6));
}
static u32 menu_by(u32 list, s32 id) { u32 h, k, m; for (h = 0; h < 2; h++) for (k = 0; (m = menu_at(list, h, k)); k++) if ((s16)W(m) == id) return m; return 0; }
static int shown(u32 m) { s16 id = W(m); return id > -16489 || id < -16491; }
static u32 sum_text(u32 s, const u8 *t) { u32 i; for (i = 0; i <= t[0]; i++) s = (s << 5 | s >> 27) ^ t[i]; return s; }
/* what the strip's form depends on, not marks and enabled items; marks: the menus with a mark in them */
static u32 sum(u32 list, u32 *marks)
{
	u32 s = 1, h, k, m, p, n = 0; struct item i;
	for (h = 0; h < 2; h++) for (k = 0; (m = menu_at(list, h, k)); k++) {
		if (!shown(m)) continue;
		s = sum_text(s * 31 + W(m), (u8 *)m + 14); i.n = 0;
		for (p = FIRST(m); (p = item(p, &i)); ) { s = sum_text(s, i.text) * 33 + i.key; if (i.key == 0x1B) s += i.mark; else if (i.mark && !h) *marks |= 1u << (k & 31); if (++n > 3000) return s; }
	}
	return s + *marks * 7;
}
static char *prog;
static struct NewMenu *np; static char *tp; static u32 nn;
/* the program's name for the bar: whole, or of 14 characters at most: without a version number at its end, then cut behind a word if 6 are left, "..." among them */
#define NAME_MAX 14
static u8 full;
static void short_name(char *t)
{
	u32 n, i, k;
	for (n = 0; prog[n] && n < 35; n++) t[n] = prog[n];
	t[n] = 0;
	if (full) return;
	for (i = n; i && ((t[i - 1] >= '0' && t[i - 1] <= '9') || t[i - 1] == '.' || t[i - 1] == '-' || t[i - 1] == 'v' || t[i - 1] == 'V'); i--) ;
	if (i < n && i > 1 && (t[i - 1] == ' ' || (t[i] >= '0' && t[i] <= '9' && t[i - 1] == '.') || t[i] == '-')) { for (n = i; n && (t[n - 1] == ' ' || t[n - 1] == '.'); n--) ; t[n] = 0; }
	if (n <= NAME_MAX) return;
	for (k = NAME_MAX - 3; k >= 6 && t[k] != ' '; k--) ;
	if (k < 6) k = NAME_MAX - 3;
	t[k] = t[k + 1] = t[k + 2] = '.'; t[k + 3] = 0;
}
static void entry(u32 type, const u8 *t, u32 key, u32 flags, u32 data)
{
	struct NewMenu *q = np + nn;
	if (nn >= MAXN - 1) return;
	q->nm_Type = type; q->nm_UserData = (APTR)data; q->nm_Flags = flags; q->nm_CommKey = 0; q->nm_MutualExclude = 0;
	if (!t) q->nm_Label = NM_BARLABEL;
	else if (t[0] == 1 && t[1] == 0x14) { short_name(tp); q->nm_Label = tp; }          /* the Apple menu: the program's name */
	else {                                    /* the ellipsis, $C9, has no character of its own on the Amiga */
		u8 b[40]; u32 i, n = 0;
		for (i = 1; i <= t[0] && n < 33; i++) if (t[i] == 0xC9) b[n++] = '.', b[n++] = '.', b[n++] = '.'; else b[n++] = t[i];
		mac_name_to_latin(b, n > 35 ? 35 : n, tp, 36); q->nm_Label = tp;
	}
	if (key > 0x20 && key < 0x7F) { tp[37] = key; tp[38] = 0; q->nm_CommKey = tp + 37; }
	tp += 40; nn++;
}
static void items(u32 list, u32 m, u32 type, u32 markable)
{
	struct item i; u32 p, q, n = 0, max = type == NM_SUB ? 31 : 63, id = W(m) << 16;
	i.n = 0;
	for (p = FIRST(m); n < max && (p = item(p, &i)); ) {
		u32 off = enabled(m, i.n) ? 0 : NM_ITEMDISABLED;
		n++;
		if (bar(&i)) { entry(type, 0, 0, 0, 0); continue; }
		if (i.key == 0x1B && type == NM_ITEM && (q = menu_by(list, i.mark)) && B(FIRST(q))) { entry(type, i.text, 0, off, 0); items(list, q, NM_SUB, 1); continue; }
		entry(type, i.text, i.key, off | (markable ? CHECKIT : 0) | (i.mark && i.key != 0x1B ? CHECKIT | CHECKED : 0), id | i.n);
	}
	if (!n) entry(type, 0, 0, 0, 0);
}
#ifndef BAR_X
#define BAR_X 0                           /* a menu's LeftEdge from its name's place in the screen's title */
#endif
/* the names as one text for the bar, each menu at its name's place. Names that do not fit are cut to the length at which all do */
static u32 len(const char *t) { u32 n = 0; while (t[n]) n++; return n; }
static void bar_set(struct strip *s, struct Window *a);
static u32 text_len(const char *t, u32 n) { return lc(GfxBase, -54, n, 0, 0, 0, (u32)t, (u32)&scr->RastPort, 0, 0) & 0xFFFF; }       /* TextLength */
static void bar_make(struct strip *s)
{
	struct Menu *m; u32 max, first = 32, n, i, gap, room = scr->Width - 40, clock = room; struct Window *w;            /* clock: where a window of the bar's height begins; the names keep clear of it as long as only gaps and the program's name give way */
	gap = text_len(" ", 1); gap = gap ? (15 + gap) / gap : 2;                /* 16 pixels between two names */
	for (w = scr->FirstWindow; w; w = w->NextWindow) if (w->TopEdge < scr->BarHeight && w->Height <= scr->BarHeight + 4 && w->LeftEdge > scr->Width / 3 && w->LeftEdge < (s32)clock) clock = w->LeftEdge;
	for (max = 32; ; gap > 1 ? gap-- : first > 6 ? (first -= 2) : (max -= 2)) {        /* the program's name gives way before the others */
		for (n = 0, m = s->m; m; m = m->NextMenu) {
			u32 max_ = max; if (m == s->m && first < max) max = first;
			for (i = 0; m->MenuName[i] && i < max && n < sizeof s->bar - 3; i++) s->bar[n++] = m->MenuName[i];
			max = max_;
			if (m->NextMenu) for (i = 0; i < gap && n < sizeof s->bar - 1; i++) s->bar[n++] = ' ';
		}
		s->bar[n] = 0;
		if (max <= 4 || (n < sizeof s->bar - 3 && text_len(s->bar, n) + 12 <= (gap > 1 || first > 6 ? clock : room))) break;
	}
	for (n = 0, m = s->m; m; m = m->NextMenu) {
		for (i = 0; m->MenuName[i] && i < (m == s->m && first < max ? first : max); i++) ;
		m->LeftEdge = text_len(s->bar, n) + BAR_X; m->Width = text_len(s->bar + n, i) + 4;
		if (m->MenuName[i]) ((char *)m->MenuName)[i] = 0;
		n += i + gap;
	}
}
/* Do the names stand in the bar? Some of its pixels are compared with the names' own form: those of the letters have one colour, those between them another */
#define SPOTS 40
static struct { s16 x, y; } spot[2][SPOTS]; static u32 spots[2]; static struct Window *over; static u8 cover, bad; static u32 bar_w;
static void spots_make(struct strip *s)
{
	struct BitMap *b; struct RastPort r_; u32 rp = (u32)&r_, w = (text_len(s->bar, len(s->bar)) + 31) & ~31u, h = scr->Font->ta_YSize, x, y, n, k, c[2], step[2]; const u8 *p;
	spots[0] = spots[1] = 0; bar_w = text_len(s->bar, len(s->bar));
	if (!(b = (void *)lc(GfxBase, -918, w, h, 1, 1, 0, 0, 0, 0))) return;               /* AllocBitMap */
	lc(GfxBase, -198, 0, 0, 0, 0, 0, rp, 0, 0); r_.BitMap = b;      /* InitRastPort */
	lc(GfxBase, -66, 0, 0, 0, 0, (u32)scr->RastPort.Font, rp, 0, 0);               /* SetFont */
	lc(GfxBase, -342, 1, 0, 0, 0, 0, rp, 0, 0); lc(GfxBase, -240, 0, scr->RastPort.Font->tf_Baseline, 0, 0, 0, rp, 0, 0);      /* SetAPen, Move */
	lc(GfxBase, -60, len(s->bar), 0, 0, 0, (u32)s->bar, rp, 0, 0); lc(GfxBase, -228, 0, 0, 0, 0, 0, 0, 0, 0);        /* Text, WaitBlit */
	for (k = 0; k < 2; k++) {
		c[0] = c[1] = 0; if (!k) step[0] = step[1] = 1;
		for (y = 0; y < h; y++) for (p = b->Planes[0] + y * b->BytesPerRow, x = 0; x < bar_w; x++) {
			n = p[x >> 3] >> (7 - (x & 7)) & 1;
			if (k && c[n] % step[n] == 0 && spots[n] < SPOTS) { spot[n][spots[n]].x = x; spot[n][spots[n]].y = y; spots[n]++; }
			c[n]++;
		}
		step[0] = c[0] / SPOTS + 1; step[1] = c[1] / SPOTS + 1;
	}
	lc(GfxBase, -924, 0, 0, 0, 0, (u32)b, 0, 0, 0);
}
static int bar_there(void)
{
	u32 k, i, j, c[2] = { 0, 0 }, v[SPOTS]; struct Window *w;
	for (w = scr->FirstWindow; w; w = w->NextWindow) if (w != over && !(w->Flags & WFLG_BACKDROP) && w->TopEdge <= scr->BarHeight && w->LeftEdge < (s32)bar_w + 8) return 1;      /* another window over it: nothing to be seen */
	for (k = 0; k < 2; k++) {
		u32 most = 0;
		for (i = 0; i < spots[k]; i++) v[i] = lc(GfxBase, -318, spot[k][i].x + scr->BarHBorder, spot[k][i].y + scr->BarVBorder, 0, 0, 0, (u32)&scr->RastPort, 0, 0);       /* ReadPixel */
		for (i = 0; i < spots[k]; i++) { u32 n = 0; for (j = 0; j < spots[k]; j++) if (v[j] == v[i]) n++; if (n > most) most = n, c[k] = v[i]; }
		if (most * 4 < spots[k] * 3) return 0;
	}
	return !spots[1] || c[0] != c[1];
}
static void over_draw(void)
{
	struct DrawInfo *di; u32 d = 1, b = 2, rp;
	if (!over || !act_s) return;
	if ((di = (void *)intui(-690, 0, 0, (u32)scr, 0))) { if (di->dri_NumPens > BARBLOCKPEN) d = di->dri_Pens[BARDETAILPEN], b = di->dri_Pens[BARBLOCKPEN]; intui(-696, 0, 0, (u32)scr, (u32)di); }       /* GetScreenDrawInfo */
	rp = (u32)over->RPort;
	lc(GfxBase, -342, b, 0, 0, 0, 0, rp, 0, 0); lc(GfxBase, -306, 0, 0, over->Width - 1, over->Height - 1, 0, rp, 0, 0);           /* SetAPen, RectFill */
	lc(GfxBase, -66, 0, 0, 0, 0, (u32)scr->RastPort.Font, rp, 0, 0); lc(GfxBase, -354, 0, 0, 0, 0, 0, rp, 0, 0);       /* SetFont, SetDrMd JAM1 */
	lc(GfxBase, -342, d, 0, 0, 0, 0, rp, 0, 0); lc(GfxBase, -240, scr->BarHBorder, scr->BarVBorder + scr->RastPort.Font->tf_Baseline, 0, 0, 0, rp, 0, 0);
	lc(GfxBase, -60, len(act_s->bar), 0, 0, 0, (u32)act_s->bar, rp, 0, 0);
}
static void over_close(void) { if (over) intui(-72, 0, 0, (u32)over, 0); over = 0; }
/* the way over the bar: a window without a frame, never the active one, since every press of the left button in it is made the menu button */
static void over_open(void)
{
	struct Window *w; s32 max = scr->Width - 40, width = bar_w + 2 * scr->BarHBorder;
	for (w = scr->FirstWindow; w; w = w->NextWindow) if (w->TopEdge < scr->BarHeight && (w->Height <= scr->BarHeight + 4 || !(w->Flags & WFLG_BACKDROP)) && w->LeftEdge > 0 && w->LeftEdge < max) max = w->LeftEdge;       /* a clock */
	if (width > max) width = max;
	{ struct TagItem t[] = { { WA_PubScreen, (u32)scr }, { WA_Left, 0 }, { WA_Top, 0 }, { WA_Width, width }, { WA_Height, scr->BarHeight }, { WA_Borderless, 1 }, { WA_Activate, 0 }, { WA_NoCareRefresh, 1 }, { WA_RMBTrap, 0 }, { TAG_DONE, 0 } };
	  over = (void *)intui(-606, 0, 0, 0, (u32)t); }
	over_draw();
}
static void bar_look(u32 n)
{
	static u32 since;
	if (!act_s || !act_s->m || !act_s->names) { over_close(); since = n; return; }
	if (cover) { if (!over) { over_open(); since = n; } else if (n - since >= 8) { since = n; if (!bar_there()) over_draw(); } return; }
	if (n - since < 15) return;
	since = n;
	if (n % 600 < 15) bad = 0;
	if (bar_there()) return;
	if (++bad > 2) { cover = 1; mlog("menus: another program writes over the bar\n"); } else bar_set(act_s, act);
}
static void strip_free(struct strip *s)
{
	if (s->m) gt(-54, (u32)s->m, 0, 0);       /* FreeMenus */
	if (s->nm) FreeMem(s->nm, ROOM(MAXN));
	s->m = 0; s->nm = 0;
}
static int strip_make(struct strip *s)
{
	u32 k, m; static struct TagItem t[] = { { GTMN_NewLookMenus, 1 }, { TAG_DONE, 0 } };
	s->sum = sum(s->list, &s->marks); prog = s->name; full = s->full;
	if (!(np = s->nm = (void *)AllocMem(ROOM(MAXN), 0x10000))) return 0;
	tp = (char *)(np + MAXN); nn = 0;
	for (k = 0; (m = menu_at(s->list, 0, k)); k++) if (shown(m)) { entry(NM_TITLE, (u8 *)m + 14, 0, L(m + 10) & 1 ? 0 : NM_MENUDISABLED, (u32)W(m) << 16); items(s->list, m, NM_ITEM, s->marks >> (k & 31) & 1); }
	np[nn].nm_Type = NM_END;
	if (!nn || !(s->m = (void *)gt(-48, (u32)np, 0, 0)) || !(gt(-66, (u32)s->m, vi, (u32)t) & 0xFFFF)) { mlog("menus: %d entries, no strip\n", nn); strip_free(s); return 0; }       /* CreateMenusA, LayoutMenusA */
	if (s->names) bar_make(s);
	return 1;
}
/* marks and enabled items as the Mac has them now; 1: something was different. set 0: only looked at */
static int strip_flags(struct strip *s, int set)
{
	struct Menu *m; struct MenuItem *i, *j; int c = 0;
	for (m = s->m; m; m = m->NextMenu) {
		u32 mm = menu_by(s->list, (s16)((u32)GTMENU_USERDATA(m) >> 16)), f = mm && L(mm + 10) & 1 ? m->Flags | MENUENABLED : m->Flags & ~MENUENABLED;
		if ((u16)f != m->Flags) { c = 1; if (set) m->Flags = f; }
		for (i = m->FirstItem; i; i = i->NextItem) for (j = i; j; j = j == i ? i->SubItem : j->NextItem) {
			u32 d = (u32)GTMENUITEM_USERDATA(j), q, p; struct item e;
			if (!d || !(q = menu_by(s->list, (s16)(d >> 16)))) continue;
			for (p = FIRST(q), e.n = 0; (p = item(p, &e)) && e.n != (d & 0xFFFF); ) ;
			if (!p) continue;
			f = j->Flags & ~(ITEMENABLED | CHECKED);
			if (enabled(q, e.n)) f |= ITEMENABLED;
			if (e.mark && e.key != 0x1B) f |= CHECKED;
			if ((f ^ j->Flags) & (ITEMENABLED | CHECKED)) { c = 1; if (set) j->Flags = f; }
		}
	}
	return c;
}
static void reply(struct IntuiMessage *q, u32 cancel) { if (cancel && q->Code == MENUHOT) q->Code = MENUCANCEL; exec(-378, 0, 0, 0, (u32)q); }
/* no MENUVERIFY from this window from here on, and none that waits for an answer: ClearMenuStrip would wait for Intuition, and Intuition for us */
static void verify(struct Window *a, int on)
{
	struct Message *q, *n; struct MsgPort *port = a->UserPort;
	intui(-150, on ? a->IDCMPFlags | IDCMP_MENUVERIFY : a->IDCMPFlags & ~IDCMP_MENUVERIFY, 0, (u32)a, 0);        /* ModifyIDCMP */
	if (on || !port) return;
	exec(-132, 0, 0, 0, 0);
	for (q = (void *)port->mp_MsgList.lh_Head; (n = (void *)q->mn_Node.ln_Succ); q = n) if (((struct IntuiMessage *)q)->Class == IDCMP_MENUVERIFY) { exec(-252, 0, 0, 0, (u32)q); reply((void *)q, 1); }
	exec(-138, 0, 0, 0, 0);
}
static void bar_set(struct strip *s, struct Window *a) { if (s->names && s->bar[0]) lc(IntuitionBase, -276, 0, 0, 0, 0, (u32)a, ~0u, (u32)s->bar, 0); }        /* SetWindowTitles */
static void each(struct strip *s, int on)     /* the strip off or on all windows of its process */
{
	struct Window *a; u32 i;
	for (i = 0; (a = windows_of(s->zone, i)); i++) {
		if (on) { if (s->m && !a->MenuStrip) { intui(-264, 0, 0, (u32)a, (u32)s->m); bar_set(s, a); } }          /* SetMenuStrip */
		else if (a->MenuStrip) { verify(a, 0); intui(-54, 0, 0, (u32)a, 0); }                /* ClearMenuStrip */
	}
	if (act && on && s == act_s) verify(act, 1);
}
static struct strip *strip_of(u32 zone, int make)
{
	u32 i; struct strip *f = 0;
	for (i = 0; i < STRIPS; i++) if (strips[i].zone == zone) return &strips[i]; else if (!strips[i].zone && !f) f = &strips[i];
	if (!make || !f) return 0;
	f->zone = zone; f->name[0] = 0; f->names = 1; f->list = f->sum = f->marks = 0;
	return f;
}
/* windows.c has read the process that runs: the handle of its menu list, its name. A process that has ended: 0 */
void menus_look(u32 zone, u32 list, const u8 *name)
{
	struct strip *s = strip_of(zone, list != 0);
	if (!s) return;
	if (list) { s->list = list; if (!s->name[0]) mac_name_to_latin(name + 1, name[0] > 31 ? 31 : name[0], s->name, sizeof s->name); return; }
	if (act_s == s) act_s = 0;
	each(s, 0); strip_free(s); s->zone = 0;
}
static void fresh_strip(struct strip *s)
{
	u32 marks = s->marks;
	if (!s->list) return;
	if (!s->m || sum(s->list, &marks) != s->sum) { each(s, 0); strip_free(s); if (strip_make(s)) { each(s, 1); if (s == act_s) { spots_make(s); over_close(); } } }
	else if (strip_flags(s, 0)) { each(s, 0); strip_flags(s, 1); each(s, 1); }
}
void menus_window(struct Window *a, u32 zone, int on)
{
	struct strip *s = strip_of(zone, 0);
	if (on) { if (s && s->m) { intui(-264, 0, 0, (u32)a, (u32)s->m); bar_set(s, a); } return; }
	if (held && held->IDCMPWindow == a) { reply(held, 1); held = 0; st = M_IDLE; }
	if (act == a) { act = 0; act_s = 0; if (st == M_OPEN || st == M_REDO) { result = 0; have = 1; st = M_IDLE; } }
	verify(a, 0);
	if (a->MenuStrip) intui(-54, 0, 0, (u32)a, 0);
}
void menus_active(struct Window *a, u32 zone, int menus)
{
	if (act && act != a) verify(act, 0);
	act = a; act_s = a && menus ? strip_of(zone, 0) : 0; primed = 0;
	if (act_s) { fresh_strip(act_s); verify(a, 1); if (act_s->m) spots_make(act_s); }
	if (over) over_close();
}
static int input_open(void);
/* the button's event once more */
static struct MsgPort *ip; static struct IOStdReq *io; static struct InputEvent ie; static u8 io_open, io_used;
static void again(void)
{
	if (!input_open()) return;
	if (io_used) { if (!exec(-468, 0, 0, 0, (u32)io)) return; exec(-474, 0, 0, 0, (u32)io); }      /* CheckIO, WaitIO */
	ie.ie_NextEvent = 0; ie.ie_Class = IECLASS_RAWMOUSE; ie.ie_SubClass = 0; ie.ie_Code = IECODE_RBUTTON; ie.ie_Qualifier = IEQUALIFIER_RELATIVEMOUSE | IEQUALIFIER_RBUTTON; ie.ie_X = ie.ie_Y = 0;
	io->io_Command = 11; io->io_Flags = 0; io->io_Length = sizeof ie; io->io_Data = &ie; io_used = 1;       /* IND_WRITEEVENT */
	exec(-462, 0, 0, 0, (u32)io);             /* SendIO: Intuition asks us again before it is done */
}
static void give(u32 r) { result = r; have = 1; st = M_IDLE; }
static void click(void) { have = 0; waits = 0; windows_click(fb_w / 2, 10); }
static u32 chosen(struct strip *s, u32 code) { struct MenuItem *i; if (code == MENUNULL || !s || !s->m || !(i = (void *)intui(-144, code, 0, (u32)s->m, 0))) return 0; return (u32)GTMENUITEM_USERDATA(i); }      /* ItemAddress */
int menus_message(struct IntuiMessage *q)
{
	u32 r;
	if (q->Class == IDCMP_MENUVERIFY) {
		if (q->Code != MENUHOT || !act_s || !act_s->m || q->IDCMPWindow != act) reply(q, 0);
		else if (primed) { primed = 0; st = M_OPEN; reply(q, 0); }
		else if (st != M_IDLE) reply(q, 1);
		else { held = q; st = M_ASKED; timer = 60; click(); }
		return 1;
	}
	if (q->Class == IDCMP_MENUPICK) {
		r = chosen(act_s, q->Code);
		mlog("menus: picked %x, menu %d item %d, state %d\n", q->Code, (s16)(r >> 16), r & 0xFFFF, st);
		exec(-378, 0, 0, 0, (u32)q);
		if (st == M_OPEN && waits) give(r);
		else if (st == M_OPEN || st == M_IDLE) { st = M_IDLE; if (r) { pick = r; st = M_PICKED; timer = 120; click(); } }
		return 1;
	}
	if (q->Class == IDCMP_MOUSEBUTTONS && q->Code == MENUUP && st == M_REDO) { exec(-378, 0, 0, 0, (u32)q); primed = 0; give(0); return 1; }
	return 0;
}
/* 1: a MENUVERIFY is held, no call of Intuition's now */
int menus_tick(u32 n)
{
	u32 m, marks;
	if (st == M_ASKED) {
		if (waits) {
			marks = act_s->marks;
			if (sum(act_s->list, &marks) == act_s->sum) { strip_flags(act_s, 1); st = M_OPEN; reply(held, 0); held = 0; }
			else { st = M_REDO; timer = 60; reply(held, 1); held = 0; fresh_strip(act_s); primed = 1; again(); mlog("menus: made anew\n"); }
		} else if (!--timer) { mlog("menus: the program does not answer\n"); st = M_OPEN; reply(held, 0); held = 0; }           /* as it was; a choice is given when it does */
	} else if (st == M_REDO) { if (!--timer) { primed = 0; give(0); } }
	else if (st == M_PICKED) {
		if (waits) { m = act_s ? menu_by(act_s->list, (s16)(pick >> 16)) : 0; give(m && enabled(m, pick & 0xFFFF) ? pick : 0); }
		else if (!--timer) { mlog("menus: choice not taken\n"); st = M_IDLE; }
	} else if (st == M_IDLE) { if (act_s && n % 15 == 0) fresh_strip(act_s); bar_look(n); }
	return held != 0;
}
/* The left button on a name in the bar is the menu button for that press. An input handler, before Intuition's (50) and before those of menu programs; in input.device's task, in which Intuition's own work is done too */
static struct Interrupt hand; static u8 hand_on, turned;
extern u16 mp_input[];
static int on_name(void)
{
	struct IntuitionBase *ib = IntuitionBase; struct Window *w; struct Menu *m; s32 x = scr->MouseX, y = scr->MouseY;
	if (!act_s || !act_s->m || !act_s->names || ib->ActiveWindow != act || ib->FirstScreen != scr || !act->MenuStrip || y < 0 || y > scr->BarHeight) return 0;
	for (w = scr->FirstWindow; w; w = w->NextWindow) if (!(w->Flags & WFLG_BACKDROP) && w != over && x >= w->LeftEdge && x < w->LeftEdge + w->Width && y >= w->TopEdge && y < w->TopEdge + w->Height) return 0;      /* a window over the bar */
	if (over && x < over->Width) return 1;
	x -= scr->BarHBorder;
	for (m = act_s->m; m; m = m->NextMenu) if (x >= m->LeftEdge - 4 && x < m->LeftEdge + m->Width) return 1;
	return 0;
}
/* As on a Mac, whatever the menu button itself does under a menu program: pressed on a name, dragged to an item and released there it chooses; released on the name it leaves the menu open, and the next click chooses or closes.
 * For the others the menu button is held all the time (turned 1: the left button is down, 2: up, the menu open, 3: down again). The choice is a click on the item with the menu button held, which Intuition has for choosing several
 * items, then the menu button's release */
struct InputEvent *menus_input(struct InputEvent *first)
{
	struct InputEvent *e; static struct InputEvent more[2];
	for (e = first; e; e = e->ie_NextEvent) {
		if (e->ie_Class != IECLASS_RAWMOUSE) continue;
		if (e->ie_Code == IECODE_LBUTTON && !turned && on_name()) { turned = 1; e->ie_Code = IECODE_RBUTTON; }
		else if (!turned) continue;
		else if (e->ie_Code == IECODE_LBUTTON) { turned = 3; e->ie_Class = IECLASS_NULL; }
		else if (e->ie_Code == (IECODE_LBUTTON | IECODE_UP_PREFIX)) {
			if (turned == 1 && on_name()) { turned = 2; e->ie_Class = IECLASS_NULL; }
			else {
				turned = 0; more[1] = *e; more[1].ie_Code = IECODE_RBUTTON | IECODE_UP_PREFIX; more[1].ie_Qualifier &= ~(IEQUALIFIER_LEFTBUTTON | IEQUALIFIER_RBUTTON); more[1].ie_X = more[1].ie_Y = 0;
				e->ie_Code = IECODE_LBUTTON; e->ie_Qualifier |= IEQUALIFIER_LEFTBUTTON | IEQUALIFIER_RBUTTON;
				more[0] = *e; more[0].ie_Code = IECODE_LBUTTON | IECODE_UP_PREFIX; more[0].ie_Qualifier &= ~IEQUALIFIER_LEFTBUTTON; more[0].ie_X = more[0].ie_Y = 0;
				more[0].ie_NextEvent = &more[1]; e->ie_NextEvent = &more[0];
				break;                    /* what comes behind it in this chain stands behind more[1] */
			}
			continue;
		} else if (e->ie_Code == (IECODE_RBUTTON | IECODE_UP_PREFIX)) { turned = 0; continue; }
		e->ie_Qualifier = (e->ie_Qualifier & ~IEQUALIFIER_LEFTBUTTON) | IEQUALIFIER_RBUTTON;
	}
	return first;
}
static int input_open(void)
{
	if (io_open) return 1;
	if (!ip && !(ip = (void *)exec(-666, 0, 0, 0, 0))) return 0;
	if (!io && !(io = (void *)exec(-654, sizeof *io, 0, (u32)ip, 0))) return 0;
	return io_open = !(lc(SysBase, -444, 0, 0, 0, 0, (u32)"input.device", (u32)io, 0, 0) & 0xFF);
}
static void handler(u32 cmd) { io->io_Command = cmd; io->io_Flags = 0; io->io_Data = &hand; exec(-456, 0, 0, 0, (u32)io); }       /* DoIO: IND_ADDHANDLER 9, IND_REMHANDLER 10 */
int menus_open(struct Screen *s)
{
	scr = s;
	if (!(GadTools = (void *)exec(-552, 39, 0, 0, (u32)"gadtools.library")) || !(vi = gt(-126, (u32)s, 0, 0))) return 0;      /* GetVisualInfoA */
	if (input_open()) { hand.is_Node.ln_Type = NT_INTERRUPT; hand.is_Node.ln_Pri = 120; hand.is_Node.ln_Name = "OpenMacProgram"; hand.is_Code = (void (*)())mp_input; handler(9); hand_on = 1; }
	return 1;
}
void menus_close(void)
{
	u32 i;
	for (i = 0; i < STRIPS; i++) { strip_free(&strips[i]); strips[i].zone = 0; }
	if (io_used) exec(-474, 0, 0, 0, (u32)io);
	if (hand_on) handler(10);
	over_close(); cover = bad = 0;
	hand_on = 0;
	if (io_open) exec(-450, 0, 0, 0, (u32)io);
	if (io) exec(-660, 0, 0, (u32)io, 0);
	if (ip) exec(-672, 0, 0, (u32)ip, 0);
	if (vi) gt(-132, vi, 0, 0);
	if (GadTools) exec(-414, 0, 0, 0, (u32)GadTools);
	io_open = io_used = 0; io = 0; ip = 0; vi = 0; GadTools = 0;
}
