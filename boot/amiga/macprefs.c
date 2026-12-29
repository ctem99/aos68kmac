/* Macintosh Compatibility: the preferences program of Macintosh Software Support (SYS:Prefs). It changes the settings' file (../macprog/settings.h) as AmigaOS' own
 * preferences programs do theirs:
 *   Shell: FROM,EDIT/S,USE/S,SAVE/S,PUBSCREEN/K; tool types of its icon and of a preset's: ACTION=EDIT|USE|SAVE, PUBSCREEN, CREATEICONS=YES|NO
 *   Save writes ENVARC: and ENV:, Use ENV: alone, Cancel neither; presets lie in SYS:Prefs/Presets
 *   a second start brings the first one's window to the front
 * After the 3.1 programs' common part (AmigaOS 3.1 source, workbench/prefs/common/pe_main.c) and the User Interface Style Guide, "Preferences".
 *
 * One window with a cycle gadget for its pages. Every place on a page is computed from the font: the screen's, or topaz 8 where that has no room. Lists have columns and take the
 * system's default font, when it has one width. A page is laid out twice: once dry, for the window's size, then with gadgets.
 * A setting is shown when the part that reads it says that it is there (settings.c, SF_THERE); a page without one is left out.
 * What is known of volumes, layers and Documents comes from ../macprog: find.c (built with -DPREFS), kept.c. The lines of the page System come out of find.c's search */
#include <exec/types.h>
#include <exec/memory.h>
#include <exec/ports.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <intuition/gadgetclass.h>
#include <graphics/gfxbase.h>
#include <graphics/text.h>
#include <libraries/gadtools.h>
#include <libraries/asl.h>
#include <workbench/startup.h>
#include <workbench/workbench.h>
#include "../macprog/macprog.h"
#include "../macprog/find.h"
#include "../macprog/macbin.h"
#if __has_include("../macprog/extlist.h")
#include "../macprog/extlist.h"
#define HAVE_EXT 1
#endif
void mac_name_to_latin(const u8 *s, int n, char *out, int max);                  /* ../macfs/charset.c */
void *SysBase, *DOSBase, *IntuitionBase, *GfxBase; static void *GadToolsBase, *AslBase, *IconBase, *WorkbenchBase;
void mlog(const char *f, ...) { (void)f; }                                      /* find.c's */
void *memcpy(void *d, const void *s, unsigned long n) { u8 *a = d; const u8 *b = s; while (n--) *a++ = *b++; return d; }
void *memset(void *d, int c, unsigned long n) { u8 *a = d; while (n--) *a++ = c; return d; }

/* ---- the start, on a stack of its own: a Shell gives 4 KB. lc: a library's call. putfmt: RawDoFmt's */
s32 prefs_main(void);
__asm__(
	"	.section .text.entry,\"ax\"\n	.globl	_start\n_start:\n"
	"	movem.l	%d2-%d7/%a2-%a6, -(%sp)\n"
	"	move.l	4.w, %a6\n	move.l	#16384, %d0\n	moveq	#0, %d1\n	jsr	-198(%a6)\n"      /* AllocMem */
	"	move.l	%d0, -(%sp)\n	beq.s	9f\n"
	"	lea	sss, %a0\n	move.l	%d0, (%a0)\n	add.l	#16384, %d0\n	move.l	%d0, 4(%a0)\n	move.l	%d0, 8(%a0)\n	jsr	-732(%a6)\n"    /* StackSwap */
	"	jsr	prefs_main\n	move.l	%d0, %d2\n"
	"	move.l	4.w, %a6\n	lea	sss, %a0\n	jsr	-732(%a6)\n"
	"	move.l	(%sp), %a1\n	move.l	#16384, %d0\n	jsr	-210(%a6)\n	move.l	%d2, %d0\n	bra.s	8f\n"       /* FreeMem */
	"9:	moveq	#20, %d0\n8:	addq.l	#4, %sp\n	movem.l	(%sp)+, %d2-%d7/%a2-%a6\n	rts\n"
	"	.text\n	.even\n	.globl	lc\n"
	"lc:	movem.l	%d2-%d7/%a2-%a6, -(%sp)\n	move.l	48(%sp), %a6\n	move.l	52(%sp), %a5\n"
	"	movem.l	56(%sp), %d0-%d3/%a0-%a3\n	jsr	0(%a6, %a5.l)\n	movem.l	(%sp)+, %d2-%d7/%a2-%a6\n	rts\n"
	"putfmt:	move.b	%d0, (%a3)+\n	rts\n"
	"	.bss\n	.balign	4\nsss:	.space	12\n	.text\n");
extern void putfmt(void);
#define GT(o, d, a0, a1, a2, a3)  lc(GadToolsBase, o, (u32)(d), 0, 0, 0, (u32)(a0), (u32)(a1), (u32)(a2), (u32)(a3))
#define IN(o, d, a0, a1, a2, a3)  lc(IntuitionBase, o, (u32)(d), 0, 0, 0, (u32)(a0), (u32)(a1), (u32)(a2), (u32)(a3))
#define GR(o, d0, d1, a0, a1)     lc(GfxBase, o, (u32)(d0), (u32)(d1), 0, 0, (u32)(a0), (u32)(a1), 0, 0)
#define VER(b)                    (((struct Library *)(b))->lib_Version)

/* ---- the shown texts */
enum { T_TITLE, T_PAGE, T_SAVE, T_USE, T_CANCEL, T_NONE_CHOSEN, T_NO_VOLUME, T_IMAGE, T_RESCAN, T_EXT, T_SELECTED, T_WIDTH, T_HEIGHT, T_DOCUMENTS, T_PLACE, T_DRAWER, T_MADE, T_NOT_MADE, T_IN_USE,
	T_LAYERS, T_L_USER, T_L_OWN, T_L_OLD, T_VOLUME, T_KB, T_DISCARD, T_DISCARD_ALL, T_PROGRAMS, T_ADD, T_REMOVE, T_AS_ALL, T_R_OPEN, T_R_SAVE, T_R_IMAGE, T_R_PROGRAM, T_NOT_READ, T_NOT_WRITTEN, T_FOREIGN,
	T_NOT_ADDED, T_FULL, T_NOT_DELETED, T_ASK_ONE, T_ASK_ALL, T_B_DISCARD, T_LATER, T_ABOUT, T_OK, T_LONG, TEXTS };
static const char *const str[TEXTS] = {
	[T_TITLE] = "Macintosh Compatibility", [T_PAGE] = "Pa_ge:", [T_SAVE] = "_Save", [T_USE] = "_Use", [T_CANCEL] = "_Cancel",
	[T_NONE_CHOSEN] = "Mac OS: not chosen", [T_NO_VOLUME] = "No Macintosh volume found.", [T_IMAGE] = "_Image File...", [T_RESCAN] = "_Rescan",
	[T_EXT] = "Extensions of the Mac OS", [T_SELECTED] = "Se_lected:",
	[T_WIDTH] = "Wi_dth:", [T_HEIGHT] = "_Height:",
	[T_DOCUMENTS] = "Volume Documents:", [T_PLACE] = "_Place...", [T_DRAWER] = "Drawer for the Volume Documents", [T_MADE] = "%ld MB", [T_NOT_MADE] = "Not made", [T_IN_USE] = "In use",
	[T_LAYERS] = "Changes kept for Macintosh volumes", [T_L_USER] = "Files of programs", [T_L_OWN] = "Files of the Mac OS", [T_L_OLD] = "Put aside, volume changed", [T_VOLUME] = "Volume %08lx",
	[T_KB] = "%5ld KB  ", [T_DISCARD] = "_Discard...", [T_DISCARD_ALL] = "Discard _All...",
	[T_PROGRAMS] = "Programs with settings of their own", [T_ADD] = "_Add...", [T_REMOVE] = "_Remove", [T_AS_ALL] = "As for All",
	[T_R_OPEN] = "Open Macintosh Compatibility Settings", [T_R_SAVE] = "Save Macintosh Compatibility Settings", [T_R_IMAGE] = "Image File", [T_R_PROGRAM] = "Macintosh Program",
	[T_NOT_READ] = "Not read: %s (%s)", [T_NOT_WRITTEN] = "Not written: %s (%s)", [T_FOREIGN] = "no settings of Macintosh Compatibility",
	[T_NOT_ADDED] = "Not added: %s (no Macintosh program)", [T_FULL] = "Not changed: the settings (no room for more)", [T_NOT_DELETED] = "Not deleted: %s (%s)",
	[T_ASK_ONE] = "The changes kept for %s are to be deleted,\nfiles that Macintosh programs saved on it included.", [T_ASK_ALL] = "The changes kept for all Macintosh volumes are to be deleted,\nfiles that Macintosh programs saved on them included.",
	[T_B_DISCARD] = "Discard|Cancel", [T_LATER] = "Macintosh programs are running. Some of the changes\nare used from the next start of the Mac OS on.",
	[T_ABOUT] = "Macintosh Compatibility\nPreferences of Macintosh Software Support", [T_OK] = "OK", [T_LONG] = "Not used: %s (name too long)",
};
/* the settings' labels, and the names of their values in the order of set_defs[] */
static const char *const v_am[] = { "Amiga", "Macintosh", 0 }, *const v_ma[] = { "Macintosh", "Amiga", 0 }, *const v_on[] = { "On", "Off", 0 }, *const v_win[] = { "Public Screen", "Own Screen", 0 },
	*const v_share[] = { "Shared", "Separate", 0 }, *const v_mem[] = { "Automatic", "4 MB", "8 MB", "16 MB", 0 }, *const v_bits[] = { "Automatic", "2", "4", "16", "256", 0 },
	*const v_doc[] = { "Automatic", "1 MB", "2 MB", "4 MB", "8 MB", "16 MB", "32 MB", "64 MB", 0 }, *const v_size[] = { "As Workbench", "Own", 0 },
	*const v_menus[] = { "In Screen Bar", "Menu Button", 0 }, *const v_name[] = { "Short", "Full", 0 }, *const v_fonts[] = { "Off", "Automatic", "Always", "Everywhere", 0 };
static const struct { const char *label, *const *names; } sets[SETTINGS] = {
	[SET_MEMORY] = { "_Memory:", v_mem }, [SET_EXTENSIONS] = { "E_xtensions:", v_on }, [SET_WINDOWS] = { "_Windows:", v_win }, [SET_SIZE] = { "S_ize of Own Screen:", v_size }, [SET_DEPTH] = { "C_olours:", v_bits },
	[SET_FRAMES] = { "Window _Frames:", v_am }, [SET_MENUS] = { "_Menus:", v_menus }, [SET_REQUESTER] = { "File Re_quester:", v_am }, [SET_ALERTS] = { "A_lerts:", v_am }, [SET_CONTROLS] = { "Gadge_ts:", v_am },
	[SET_GROUND] = { "_Dialog Background:", v_ma }, [SET_POINTER] = { "_Pointer:", v_am }, [SET_NOTICES] = { "_Notices and Beep:", v_am }, [SET_FORMATS] = { "Date, Number Fo_rmats:", v_am },
	[SET_NAME] = { "Program Nam_e:", v_name }, [SET_FONTS] = { "Amiga F_onts:", v_fonts },
	[SET_CLIPBOARD] = { "Clip_board:", v_share }, [SET_INPUT] = { "_Key and Click Times:", v_am }, [SET_DRIVES] = { "Amiga _Volumes:", v_on }, [SET_DOCSIZE] = { "Si_ze:", v_doc },
};
enum { P_SYSTEM, P_DISPLAY, P_ELEMENTS, P_FILES, P_PROGRAMS, PAGES };
static const char *const page_names[PAGES] = { "System", "Display", "Elements", "Files", "Programs" };
/* SET_FONTS has a check mark and radio buttons on the page Elements */
static const u8 on_elements[] = { SET_FRAMES, SET_MENUS, SET_NAME, SET_ALERTS, SET_CONTROLS, SET_GROUND, SET_POINTER, SET_NOTICES, SET_FORMATS, SET_CLIPBOARD, SET_INPUT },
	on_programs[] = { SET_WINDOWS, SET_FRAMES, SET_MENUS, SET_NAME, SET_REQUESTER, SET_ALERTS, SET_CONTROLS, SET_GROUND, SET_POINTER, SET_NOTICES, SET_FONTS };

/* ---- the state */
static struct settings *work, *initial, *other;                   /* shown; as at the start; for a file on its way in */
static struct Screen *scr; static struct Window *win; static void *vi; static struct Menu *menus; static struct Process *me;
static struct TextFont *font; static struct TextAttr *attr, mono, topaz8 = { (STRPTR)"topaz.font", 8, 0, 0 };
static struct RastPort rp;
static int fh, bh, mw, mh;                                        /* heights of a line and of a gadget; a list's character and line */
static int page, shown[PAGES], shown_n, quit, icons, rc; static const char *page_cycle[PAGES + 1];
static s32 line_sys = -1, line_prog = -1, line_layer = -1, line_ext = -1;             /* the selected lines, -1: none */
static struct layer layers[32]; static u32 layers_n;
static struct row { struct Node node; char text[96]; } rows[SET_PROGS], lrows[32]; static struct List l_prog, l_layer;
static char prog_path[256], docs[DOCS_NAME], scr_name[140], *pub;
static struct MsgPort *app; static void *app_win; static struct MsgPort meet;
static u32 kept_size = 640u << 16 | 480, font_mode = 1;            /* what "Own" and the fonts' check mark begin with */
#ifdef HAVE_EXT
static struct ext *exts; static s32 exts_n; static struct row *erows; static struct List l_ext;              /* EXTS of each */
#endif

/* ---- small things */
static u32 slen(const char *s) { u32 n = 0; while (s[n]) n++; return n; }
static void copy(char *d, const char *s, u32 max) { while (max-- > 1 && *s) *d++ = *s++; *d = 0; }
static int equal(const char *a, const char *b) { while (*a && *a == *b) a++, b++; return *a == *b; }
static int there(u32 which)
{
#ifdef SHOWALL                            /* make SHOWALL=1: every setting, for the layout */
	return which < SETTINGS;
#else
	return set_defs[which].flags & SF_THERE;
#endif
}
static int there_last(u32 which)
{
#ifdef SHOWALL
	return which < SETTINGS;
#else
	return set_defs[which].flags & SF_LAST;
#endif
}
static void fmt(char *to, const char *f, const void *args) { lc(SysBase, -522, 0, 0, 0, 0, (u32)f, (u32)args, (u32)putfmt, (u32)to); }        /* RawDoFmt */
static void fault(u32 code, char *to, u32 len)                   /* dos.library's Fault: its fourth argument is in d4 */
{
	register u32 d1 __asm__("d1") = code, d2 __asm__("d2") = 0, d3 __asm__("d3") = (u32)to, d4 __asm__("d4") = len; register void *a6 __asm__("a6") = DOSBase;
	__asm__ volatile ("jsr -468(%%a6)" : "+d"(d1) : "d"(d2), "d"(d3), "d"(d4), "a"(a6) : "d0", "a0", "a1", "cc", "memory");
}
/* a requester, or without a window a line in the Shell; the button: 1 the first, 0 the last */
static int say(const char *text, const char *buttons, const void *a, const void *b)
{
	static struct EasyStruct es = { sizeof es }; const void *v[2] = { a, b }; static char line[700];
	if (!win && me->pr_CLI) { fmt(line, text, v); dos(-948, (u32)line, 0, 0); dos(-948, (u32)"\n", 0, 0); return 0; }       /* PutStr */
	es.es_Title = (u8 *)str[T_TITLE]; es.es_TextFormat = (u8 *)text; es.es_GadgetFormat = (u8 *)buttons;
	return IN(-588, 0, win, &es, 0, v);
}
static void failed(int text, const char *file, s32 e)
{
	static char why[100];
	if (e == SET_FOREIGN) copy(why, str[T_FOREIGN], sizeof why); else fault(e, why, sizeof why);
	say(str[text], str[T_OK], file, why);
}
static void changed(int fitted) { if (!fitted) say(str[T_FULL], str[T_OK], 0, 0); }
static void busy(int on)
{
	struct TagItem t[2] = { { WA_BusyPointer, 1 }, { TAG_END, 0 } };
	if (win && VER(IntuitionBase) >= 39) IN(-816, 0, win, on ? t : 0, 0, 0);
}
static int tw(const char *s)                                     /* a text's width, its "_" aside */
{
	int n = (s16)GR(-54, slen(s), 0, s, &rp); const char *p;
	for (p = s; *p; p++) if (*p == '_') { n -= (s16)GR(-54, 1, 0, p, &rp); break; }
	return n;
}
static void list_new(struct List *l) { l->lh_Head = (struct Node *)&l->lh_Tail; l->lh_Tail = 0; l->lh_TailPred = (struct Node *)&l->lh_Head; }
static void list_add(struct List *l, struct row *r) { r->node.ln_Name = r->text; exec(-246, 0, 0, (u32)l, (u32)&r->node); }
static char *pad(char *d, const char *s, u32 n) { while (n && *s) *d++ = *s++, n--; while (n--) *d++ = ' '; *d = 0; return d; }

/* ---- gadgets of a page: laid out dry for the sizes, then made */
enum { G_PAGE = 1, G_SAVE, G_USE, G_CANCEL, G_SYS, G_IMAGE, G_RESCAN, G_EXT, G_EXTSTATE, G_WIDTH, G_HEIGHT, G_FONTS, G_FONTMODE, G_PLACE, G_LAYERS, G_DISCARD, G_DISCARDALL, G_PROGS, G_ADD, G_REMOVE, G_SET = 100 };
static int dry, ox, oy, need_w, need_h, area_w, area_h;       /* the page's corner in the window, what it takes, its room */
static struct Gadget *fixed, *paged, *last, *g_page, *g_sys, *g_place, *g_prog, *g_layer, *g_ext, *g_extstate, *g_width, *g_height, *g_fontmode, *g_discard, *g_set[SETTINGS];
static struct key { u8 c, id, n; struct Gadget *g; } keys[40]; static int keys_n, keys_fixed;
static char t_place[256];
static struct Gadget *mk(u32 kind, int x, int y, int w, int h, const char *label, u32 id, u32 flags, struct TextAttr *a, struct TagItem *t)
{
	static struct NewGadget ng; const char *p;
	if (x + w > need_w) need_w = x + w;
	if (y + h > need_h) need_h = y + h;
	if (dry) return 0;
	ng.ng_LeftEdge = ox + x; ng.ng_TopEdge = oy + y; ng.ng_Width = w; ng.ng_Height = h; ng.ng_GadgetText = (u8 *)label; ng.ng_TextAttr = a; ng.ng_GadgetID = id; ng.ng_Flags = flags; ng.ng_VisualInfo = vi;
	last = (void *)GT(-30, kind, last, &ng, t, 0);
	for (p = label; p && *p; p++) if (*p == '_' && last && keys_n < 40) { keys[keys_n].c = p[1] | 0x20; keys[keys_n].id = id; keys[keys_n].n = 0; keys[keys_n++].g = last; break; }
	return last;
}
static struct Gadget *button(int x, int y, int w, int label, u32 id, int off)
{
	struct TagItem t[] = { { GT_Underscore, '_' }, { GA_Disabled, off }, { TAG_END, 0 } };
	return mk(BUTTON_KIND, x, y, w, bh, str[label], id, PLACETEXT_IN, attr, t);
}
static int button_w(int text) { return tw(str[text]) + 16; }
static struct Gadget *cycle(int x, int y, int w, const char *label, u32 id, const char *const *names, u32 v, int off)
{
	struct TagItem t[] = { { GT_Underscore, '_' }, { GTCY_Labels, (u32)names }, { GTCY_Active, v }, { GA_Disabled, off }, { TAG_END, 0 } }; struct Gadget *g = mk(CYCLE_KIND, x, y, w, bh, label, id, PLACETEXT_LEFT, attr, t);
	u32 n = 0;
	while (names[n]) n++;
	if (g && keys_n && keys[keys_n - 1].g == g) keys[keys_n - 1].n = n;
	return g;
}
static int names_w(const char *const *names) { int w = 0, k; for (; *names; names++) if ((k = tw(*names)) > w) w = k; return w + 20 + 2 * tw("n"); }       /* 20: the cycle symbol */
static struct Gadget *text(int x, int y, int w, const char *s, int border, struct TextAttr *a)
{
	struct TagItem t[] = { { GTTX_Text, (u32)s }, { GTTX_Border, border }, { TAG_END, 0 } };
	return mk(TEXT_KIND, x, y, w, border ? bh : a == attr ? fh : mh, 0, 0, 0, a, t);
}
#define LIST_H(n) ((n) * mh + 4)
#define LISTW(n) ((n) * mw + 26)                                  /* with frame and scroller */
static struct Gadget *list(int x, int y, int w, int n, struct List *l, u32 id, s32 at)
{
	struct TagItem t[] = { { GTLV_Labels, (u32)l }, { GTLV_ShowSelected, 0 }, { GTLV_Selected, (u32)at }, { LAYOUTA_SPACING, 1 }, { at >= n ? GTLV_Top : TAG_IGNORE, (u32)at }, { TAG_END, 0 } };
	return mk(LISTVIEW_KIND, x, y, w, LIST_H(n), 0, id, 0, &mono, t);
}
static void attrs(struct Gadget *g, u32 tag, u32 v, u32 tag2, u32 v2)
{
	struct TagItem t[3] = { { tag, v }, { tag2, v2 }, { TAG_END, 0 } };
	if (g && win) GT(-42, 0, g, win, 0, t);
}
static const char *names_shown[SETTINGS][10];                    /* for a single program: "As for All" in front; without the last one where it does not work yet */
static u32 values(u32 s) { u32 n = 0; while (sets[s].names[n]) n++; return s == SET_FONTS && !there_last(s) ? n - 1 : n; }
static u32 shown_value(u32 s)                                    /* the place of its name in the cycle gadget that is shown */
{
	int one = shown[page] == P_PROGRAMS; u32 v = one ? line_prog >= 0 ? work->prog[line_prog].v[s] : AS_ALL : s == SET_SIZE ? work->v[s] != 0 : work->v[s];
	if (one && v == AS_ALL) return 0;
	return (v < values(s) ? v : values(s) - 1) + one;
}
/* n settings of which[] one below the other from x, y on, for one program or all; the labels end at x + lw (0: the widest one's). off: all ghosted. Back: the right edge */
static int column(const u8 *which, int n, int x, int y, int lw, int prog, int off)
{
	int i, w = 0, wide = 0, k; u32 s, m;
	for (i = 0; i < n; i++) if (there(s = which[i])) {
		if ((k = tw(sets[s].label)) > wide) wide = k;
		if ((k = names_w(sets[s].names)) > w) w = k;
	}
	if (prog && (k = tw(str[T_AS_ALL]) + 20 + 2 * tw("n")) > w) w = k;
	if (!w) return x;
	x += (lw ? lw : wide) + 8;
	for (i = 0; i < n; i++) if (there(s = which[i])) {
		const char **names = names_shown[s];
		k = 0;
		if (prog) names[k++] = str[T_AS_ALL];
		for (m = 0; m < values(s); m++) names[k++] = sets[s].names[m];
		names[k] = 0;
		g_set[s] = cycle(x, y, w, sets[s].label, G_SET + s, names, dry ? 0 : shown_value(s), off);
		y += bh + 1;
	}
	return x + w;
}
/* those of which[] that are there, in two columns; back: the height */
static int columns(const u8 *which, int n, int y, int prog, int off)
{
	u8 l[SETTINGS]; int i, k = 0, h;
	for (i = 0; i < n; i++) if (there(which[i]) && (!prog || set_defs[which[i]].flags & SF_PROGRAM)) l[k++] = which[i];
	h = (k + 1) / 2;
	i = column(l, h, 0, y, 0, prog, off);
	if (k > h) column(l + h, k - h, i + 24, y, 0, prog, off);
	return h * (bh + 1);
}

/* ---- the pages. tall: lines that a list has more than its least */
static int tall;
static void where(void)                                          /* below the volumes: where the chosen one lies */
{
	copy(t_place, line_sys >= 0 ? systems_place(line_sys) : !systems_n() ? str[T_NO_VOLUME] : systems_ready() ? str[T_NONE_CHOSEN] : systems_rom(), sizeof t_place);
	attrs(g_place, GTTX_Text, (u32)t_place, TAG_IGNORE, 0);
}
#ifdef HAVE_EXT
static void exts_read(void)
{
	s32 i; char *p, kind[32], state[64], name[64];
	list_new(&l_ext);
	if (!exts) { exts = (void *)AllocMem(EXTS * (sizeof *exts + sizeof *erows), 1); erows = (void *)(exts + EXTS); }
	exts_n = line_sys < 0 || !exts ? 0 : ext_list(systems_blocks, (void *)line_sys, work, exts, EXTS);
	if (exts_n < 0) exts_n = 0;
	for (i = 0; i < exts_n; i++) {
		mac_name_to_latin(exts[i].name + 1, exts[i].name[0], name, sizeof name); ext_text(exts + i, kind, state);
		p = pad(erows[i].text, name, 28); p = pad(p, kind, 16); copy(p, state, 40); list_add(&l_ext, erows + i);
	}
	if (line_ext >= exts_n) line_ext = exts_n - 1;
}
#endif
static void page_system(void)
{
	static const u8 mem[] = { SET_MEMORY }, ext[] = { SET_EXTENSIONS }; int y = 0, w = LISTW(72), x, b = button_w(T_IMAGE), r;
	if (!dry) { line_sys = systems_chosen(work); where(); }
	text(4, y, w - 4, systems_columns, 0, &mono); y += mh + 1;
	g_sys = list(0, y, w, 4 + tall, dry ? 0 : systems_list(), G_SYS, line_sys); y += LIST_H(4 + tall) + 2;
	g_place = text(4, y, w - 4, t_place, 0, attr); y += fh + 2;
	button(0, y, b, T_IMAGE, G_IMAGE, 0); x = b + 8; b = button_w(T_RESCAN); button(x, y, b, T_RESCAN, G_RESCAN, 0);
	column(mem, 1, x + b + 24, y, 0, 0, 0); y += bh + 4;
	if (!there(SET_EXTENSIONS)) return;
#ifdef HAVE_EXT
	text(0, y, w, str[T_EXT], 0, attr); y += fh + 1;
	if (!dry) exts_read();
	g_ext = list(0, y, w, 3 + tall, &l_ext, G_EXT, line_ext); y += LIST_H(3 + tall) + 3;
#endif
	r = column(ext, 1, 0, y, 0, 0, 0);
#ifdef HAVE_EXT
	g_extstate = cycle(r + 32 + tw(str[T_SELECTED]), y, names_w(v_on), str[T_SELECTED], G_EXTSTATE, v_on, line_ext >= 0 && !exts[line_ext].on, line_ext < 0);
#endif
	(void)r;
}
static struct Gadget *integer(int x, int y, int label, u32 id, u32 v, int off)
{
	struct TagItem t[] = { { GT_Underscore, '_' }, { GTIN_Number, v }, { GTIN_MaxChars, 4 }, { GA_Disabled, off }, { TAG_END, 0 } };
	return mk(INTEGER_KIND, x, y, tw("0") * 5 + 16, bh, str[label], id, PLACETEXT_LEFT, attr, t);
}
static void page_display(void)
{
	static const u8 a[] = { SET_WINDOWS, SET_SIZE }, d[] = { SET_DEPTH }; int y = there(SET_WINDOWS) ? 2 * (bh + 1) : bh + 1, off = !work->v[SET_SIZE], x = tw(sets[SET_SIZE].label);
	if (!off) kept_size = work->v[SET_SIZE];
	column(a, 2, 0, 0, x, 0, 0);
	g_width = integer(x + 8, y, T_WIDTH, G_WIDTH, kept_size >> 16, off);
	g_height = integer(x + 8 + tw("0") * 5 + 16 + 24 + tw(str[T_HEIGHT]), y, T_HEIGHT, G_HEIGHT, kept_size & 0xFFFF, off);
	column(d, 1, 0, y + bh + 1, x, 0, 0);
}
static void page_elements(void)
{
	static const char *when[4]; int n = values(SET_FONTS) - 1, i, y = columns(on_elements, sizeof on_elements, 0, 0, 0), x = tw(sets[SET_FONTS].label) + 8, on = work->v[SET_FONTS] != 0;
	struct TagItem c[] = { { GT_Underscore, '_' }, { GTCB_Checked, on }, { TAG_END, 0 } }, m[] = { { GTMX_Labels, (u32)when }, { GTMX_Active, (on ? work->v[SET_FONTS] : font_mode) - 1 < (u32)n ? (on ? work->v[SET_FONTS] : font_mode) - 1 : n - 1 }, { GTMX_Spacing, 3 }, { GA_Disabled, !on }, { TAG_END, 0 } };
	if (!there(SET_FONTS)) return;
	if (on) font_mode = work->v[SET_FONTS];
	for (i = 0; i < n; i++) when[i] = v_fonts[i + 1];
	when[n] = 0;
	y += 3;
	mk(CHECKBOX_KIND, x, y, 26, 11, sets[SET_FONTS].label, G_FONTS, PLACETEXT_LEFT, attr, c);
	g_fontmode = mk(MX_KIND, x + 26 + 24, y + 1, 17, 9, 0, G_FONTMODE, PLACETEXT_RIGHT, attr, m);
	y += n * ((fh > 9 ? fh : 9) + 3) + 1;
	if (y > need_h) need_h = y;
}
static int docs_state(char *to)                                  /* in words; 1: the image is there */
{
	static u32 fib[65] __attribute__((aligned(4))); u32 l, v[1]; int r;
	docs_where(docs);
	if (!(l = dos(-84, (u32)docs, -2, 0))) { v[0] = dos(-132, 0, 0, 0); r = v[0] == 202; copy(to, str[r ? T_IN_USE : T_NOT_MADE], 32); return r; }       /* ERROR_OBJECT_IN_USE: a running Mac OS has it */
	dos(-102, l, (u32)fib, 0); dos(-90, l, 0, 0);
	v[0] = fib[31] >> 20; fmt(to, str[T_MADE], v);            /* fib_Size */
	return 1;
}
static void layers_read(void)
{
	u32 i; s32 n; char *p, t[32];
	layers_n = layers_list(layers, 32); list_new(&l_layer);
	for (i = 0; i < layers_n; i++) {
		struct layer *l = layers + i;
		if ((n = systems_volume(l->id)) >= 0) copy(t, systems_name(n), 28); else fmt(t, str[T_VOLUME], &l->id);
		p = pad(lrows[i].text, t, 28);
		*t = 0;
		if (!l->busy) fmt(t, str[T_KB], &l->kb);
		p = pad(p, t, 10); copy(p, str[l->busy ? T_IN_USE : l->old ? T_L_OLD : l->user ? T_L_USER : T_L_OWN], 34);
		list_add(&l_layer, lrows + i);
	}
	if (line_layer >= (s32)layers_n) line_layer = (s32)layers_n - 1;
}
static void page_files(void)
{
	static const u8 z[] = { SET_DOCSIZE }, v[] = { SET_DRIVES }, q[] = { SET_REQUESTER }; static char state[32], where[256]; const char *s; int y = 0, w = LISTW(72), x = tw(str[T_DOCUMENTS]), b = button_w(T_PLACE), made = 0, r;
	if (!dry) {
		made = docs_state(state); copy(where, docs, sizeof where);
		if (!made && (s = settings_line(work, LINE_DOCUMENTS, 0))) { copy(where, s, sizeof where); dos(-882, (u32)where, (u32)"Documents", sizeof where); }       /* AddPart */
		layers_read();
	}
	text(0, y + 3, x, str[T_DOCUMENTS], 0, attr); text(x + 8, y, w - x - b - 16, where, 1, attr); button(w - b, y, b, T_PLACE, G_PLACE, made); y += bh + 2;
	r = column(z, 1, 0, y, x, 0, made); text(r + 16, y + 3, w - r - 16, state, 0, attr); y += bh + 4;
	r = column(v, 1, 0, y, 0, 0, 0); column(q, 1, r ? r + 24 : 0, y, 0, 0, 0);
	if (there(SET_DRIVES) || there(SET_REQUESTER)) y += bh + 4;
	text(0, y, w, str[T_LAYERS], 0, attr); y += fh + 1;
	g_layer = list(0, y, w, 3 + tall, &l_layer, G_LAYERS, line_layer); y += LIST_H(3 + tall) + 3;
	b = button_w(T_DISCARD); g_discard = button(0, y, b, T_DISCARD, G_DISCARD, line_layer < 0 || layers[line_layer].busy);
	button(b + 8, y, button_w(T_DISCARD_ALL), T_DISCARD_ALL, G_DISCARDALL, !layers_n);
}
static void progs_read(void)
{
	u32 i, c; int k; char *p;
	list_new(&l_prog);
	for (i = 0; i < work->n; i++) {
		c = work->prog[i].creator; p = pad(rows[i].text, work->prog[i].name, 34);
		for (k = 24; k >= 0; k -= 8) *p++ = (c >> k & 0x7F) < 32 ? '.' : c >> k;
		*p = 0; list_add(&l_prog, rows + i);
	}
	if (line_prog >= (s32)work->n || (line_prog < 0 && work->n)) line_prog = (s32)work->n - 1;
}
static void page_programs(void)
{
	int w = LISTW(39), n = 3 + tall, y = 0, b = button_w(T_REMOVE);
	if (!dry) progs_read();
	text(0, y, tw(str[T_PROGRAMS]), str[T_PROGRAMS], 0, attr); y += fh + 1;
	g_prog = list(0, y, w, n, &l_prog, G_PROGS, line_prog);
	button(w + 8, y, b, T_ADD, G_ADD, 0); button(w + 8, y + bh + 1, b, T_REMOVE, G_REMOVE, line_prog < 0); y += LIST_H(n) + 4;
	columns(on_programs, sizeof on_programs, y, 1, line_prog < 0);
}
static void (*const pages[PAGES])(void) = { page_system, page_display, page_elements, page_files, page_programs };

/* ---- the window */
static void page_off(void)
{
	if (!paged) return;
	IN(-444, -1, win, paged, 0, 0);                                /* RemoveGList: a page's gadgets are the window's last ones */
	GT(-36, 0, paged, 0, 0, 0); paged = 0; keys_n = keys_fixed;     /* FreeGadgets */
	memset(g_set, 0, sizeof g_set);
	g_sys = g_place = g_prog = g_layer = g_ext = g_extstate = g_width = g_height = g_fontmode = g_discard = 0;
}
static void frame(void)
{
	struct TagItem t[] = { { GT_VisualInfo, (u32)vi }, { TAG_END, 0 } };
	lc(GadToolsBase, -120, ox - 6, oy - 4, area_w + 12, area_h + 8, (u32)win->RPort, (u32)t, 0, 0);              /* DrawBevelBoxA */
}
static void page_on(void)                                        /* the page anew, with what the settings are now */
{
	if (!win) return;
	page_off();
	lc(GfxBase, -810, ox - 6, oy - 4, ox + area_w + 5, oy + area_h + 3, 0, (u32)win->RPort, 0, 0);       /* EraseRect */
	last = (void *)GT(-114, 0, &paged, 0, 0, 0);                   /* CreateContext */
	pages[shown[page]]();
	if (!last) say(str[T_NOT_READ], str[T_OK], page_names[shown[page]], "memory");
	if (paged) { lc(IntuitionBase, -438, 0xFFFF, -1, 0, 0, (u32)win, (u32)paged, 0, 0); IN(-432, -1, paged, win, 0, 0); }       /* AddGList, RefreshGList */
	GT(-84, 0, win, 0, 0, 0); frame();                             /* GT_RefreshWindow */
}
enum { M_OPEN = 1, M_SAVEAS, M_ABOUT, M_QUIT, M_RESET, M_LAST, M_RESTORE, M_ICONS };
static struct NewMenu nm[] = {
	{ NM_TITLE, (STRPTR)"Project" }, { NM_ITEM, (STRPTR)"Open...", (STRPTR)"O", 0, 0, (APTR)M_OPEN }, { NM_ITEM, (STRPTR)"Save As...", (STRPTR)"A", 0, 0, (APTR)M_SAVEAS }, { NM_ITEM, NM_BARLABEL },
	{ NM_ITEM, (STRPTR)"About...", (STRPTR)"?", 0, 0, (APTR)M_ABOUT }, { NM_ITEM, NM_BARLABEL }, { NM_ITEM, (STRPTR)"Quit", (STRPTR)"Q", 0, 0, (APTR)M_QUIT },
	{ NM_TITLE, (STRPTR)"Edit" }, { NM_ITEM, (STRPTR)"Reset To Defaults", (STRPTR)"D", 0, 0, (APTR)M_RESET }, { NM_ITEM, (STRPTR)"Last Saved", (STRPTR)"L", 0, 0, (APTR)M_LAST }, { NM_ITEM, (STRPTR)"Restore", (STRPTR)"R", 0, 0, (APTR)M_RESTORE },
	{ NM_TITLE, (STRPTR)"Options" }, { NM_ITEM, (STRPTR)"Create Icons?", (STRPTR)"I", CHECKIT | MENUTOGGLE, 0, (APTR)M_ICONS }, { NM_END } };
#define M_ICONS_AT 12
static int sizes(struct TextAttr *a, struct TextAttr *m, int xs, int ys, int in_w, int in_h)       /* with these fonts: 1: the window has room */
{
	int i, r = 0;
	if (font) GR(-78, 0, 0, 0, font);                              /* CloseFont */
	if (!(font = (void *)GR(-72, 0, 0, a, 0))) return 0;            /* OpenFont */
	GR(-198, 0, 0, 0, &rp); GR(-66, 0, 0, font, &rp);               /* InitRastPort, SetFont */
	attr = a; mono = *m; mw = xs; mh = ys + 1; fh = font->tf_YSize; bh = fh + 6;
	for (tall = 0; tall < 6; tall++) {                              /* longer lists, as long as there is room */
		need_w = need_h = 0; dry = 1;
		for (i = 0; i < shown_n; i++) pages[shown[i]]();
		dry = 0;
		if (need_w + 24 > in_w || need_h + 2 * bh + 24 > in_h) break;
		area_w = need_w; area_h = need_h; r = 1;
	}
	tall--;
	return r;
}
static int window_open(void)
{
	struct TextFont *df = ((struct GfxBase *)GfxBase)->DefaultFont; struct TextAttr d = { (STRPTR)df->tf_Message.mn_Node.ln_Name, df->tf_YSize, df->tf_Style, df->tf_Flags };
	int top, in_w, in_h, one = !(df->tf_Flags & FPF_PROPORTIONAL), w, x, iw, ih; struct Gadget *g; struct IBox;
	if (!(scr = (void *)IN(-510, 0, pub, 0, 0, 0)) && !(scr = (void *)IN(-510, 0, 0, 0, 0, 0))) return 0;      /* LockPubScreen; the named one is not there: the default one */
	vi = (void *)GT(-126, 0, scr, 0, 0, 0);
	top = scr->WBorTop + scr->Font->ta_YSize + 1;
	in_w = scr->Width - scr->WBorLeft - scr->WBorRight; in_h = scr->Height - top - scr->WBorBottom;
	if (!(one && sizes(scr->Font, &d, df->tf_XSize, df->tf_YSize, in_w, in_h)) && !sizes(scr->Font, &topaz8, 8, 8, in_w, in_h) && !(one && sizes(&topaz8, &d, df->tf_XSize, df->tf_YSize, in_w, in_h)) &&
	    !sizes(&topaz8, &topaz8, 8, 8, in_w, in_h)) return 0;
	iw = area_w + 24; ih = area_h + 2 * bh + 24;
	ox = scr->WBorLeft + 12; oy = top + 3 + bh + 4 + 4;
	last = (void *)GT(-114, 0, &fixed, 0, 0, 0);
	w = names_w(page_cycle); x = tw(str[T_PAGE]) + 8;
	g_page = cycle((area_w - x - w) / 2 + x, 3 + top - oy, w, str[T_PAGE], G_PAGE, page_cycle, page, 0);
	w = button_w(T_CANCEL) + 8; x = area_h + 4 + 3;
	button(0, x, w, T_SAVE, G_SAVE, 0); button((area_w - w) / 2, x, w, T_USE, G_USE, 0); g = button(area_w - w, x, w, T_CANCEL, G_CANCEL, 0);
	keys_fixed = keys_n;
	if (g && vi) {
		static u16 zoom[4]; struct TagItem t[] = { { WA_Title, (u32)str[T_TITLE] }, { WA_InnerWidth, iw }, { WA_InnerHeight, ih }, { WA_Left, (scr->Width - iw - scr->WBorLeft - scr->WBorRight) / 2 },
			{ WA_Top, in_h - ih > scr->Font->ta_YSize + 3 ? (in_h - ih) / 2 + scr->Font->ta_YSize / 2 : in_h - ih }, { WA_AutoAdjust, 1 }, { WA_Zoom, (u32)zoom }, { WA_Gadgets, (u32)fixed }, { WA_PubScreen, (u32)scr }, { WA_DragBar, 1 },
			{ WA_DepthGadget, 1 }, { WA_CloseGadget, 1 }, { WA_Activate, 1 }, { WA_SmartRefresh, 1 }, { WA_NewLookMenus, 1 },
			{ WA_IDCMP, IDCMP_CLOSEWINDOW | IDCMP_REFRESHWINDOW | IDCMP_VANILLAKEY | IDCMP_RAWKEY | IDCMP_MENUPICK | LISTVIEWIDCMP | BUTTONIDCMP | CYCLEIDCMP | INTEGERIDCMP | CHECKBOXIDCMP | MXIDCMP | TEXTIDCMP }, { TAG_END, 0 } };
		zoom[0] = t[3].ti_Data; zoom[1] = t[4].ti_Data; zoom[2] = tw(str[T_TITLE]) + 120; zoom[3] = top;
		win = (void *)IN(-606, 0, 0, t, 0, 0);                     /* OpenWindowTagList */
	}
	if (!win) return 0;
	{
		struct TagItem t[] = { { GTMN_NewLookMenus, 1 }, { TAG_END, 0 } };
		if (icons) nm[M_ICONS_AT].nm_Flags |= CHECKED;
		if ((menus = (void *)GT(-48, 0, nm, 0, 0, 0)) && GT(-66, 0, menus, vi, t, 0)) IN(-264, 0, win, menus, 0, 0);         /* CreateMenusA, LayoutMenusA, SetMenuStrip */
	}
	if ((WorkbenchBase = (void *)exec(-552, 37, 0, 0, (u32)"workbench.library")) && (app = (void *)exec(-666, 0, 0, 0, 0))) app_win = (void *)lc(WorkbenchBase, -48, 0, 0, 0, 0, (u32)win, (u32)app, 0, 0);      /* AddAppWindowA */
	GT(-84, 0, win, 0, 0, 0);
	return 1;
}
static void window_close(void)
{
	void *m;
	if (app_win) lc(WorkbenchBase, -54, 0, 0, 0, 0, (u32)app_win, 0, 0, 0);
	if (app) { while ((m = (void *)exec(-372, 0, 0, (u32)app, 0))) exec(-378, 0, 0, 0, (u32)m); exec(-672, 0, 0, (u32)app, 0); }
	if (win) { page_off(); IN(-54, 0, win, 0, 0, 0); me->pr_WindowPtr = 0; IN(-72, 0, win, 0, 0, 0); }
	win = 0; app = 0; app_win = 0;
	if (menus) GT(-54, 0, menus, 0, 0, 0);
	if (fixed) GT(-36, 0, fixed, 0, 0, 0);
	if (vi) GT(-132, 0, vi, 0, 0, 0);
	if (scr) IN(-516, 0, 0, scr, 0, 0);
	if (font) GR(-78, 0, 0, 0, font);
	menus = 0; fixed = 0; vi = 0; scr = 0; font = 0;
}

/* ---- files */
static char path[256];
static int ask_file(int title, const char *drawer, int save, int drawers)       /* the name into path; 0: cancelled */
{
	struct TagItem t[] = { { ASLFR_Window, (u32)win }, { ASLFR_SleepWindow, 1 }, { ASLFR_TitleText, (u32)str[title] }, { ASLFR_DoSaveMode, save }, { ASLFR_RejectIcons, 1 }, { ASLFR_DrawersOnly, drawers },
		{ drawer ? ASLFR_InitialDrawer : TAG_IGNORE, (u32)drawer }, { TAG_END, 0 } };
	struct FileRequester *fr = AslBase ? (void *)lc(AslBase, -48, ASL_FileRequest, 0, 0, 0, (u32)t, 0, 0, 0) : 0; int r = 0; u32 l;
	if (!fr) return 0;
	if (lc(AslBase, -60, 0, 0, 0, 0, (u32)fr, 0, 0, 0) && (drawers || fr->fr_File[0])) {
		copy(path, (char *)fr->fr_Drawer, sizeof path); r = drawers || dos(-882, (u32)path, (u32)fr->fr_File, sizeof path);
		if (r && !save && (l = dos(-84, (u32)path, -2, 0))) { dos(-402, l, (u32)path, sizeof path); dos(-90, l, 0, 0); }      /* NameFromLock: the whole path */
	}
	lc(AslBase, -54, 0, 0, 0, 0, (u32)fr, 0, 0, 0);
	return r;
}
static int open_file(const char *file, int quiet)                /* into work; 1: read. quiet: a file that is not there is none */
{
	s32 e = settings_read(other, file);
	if (e) { if (!quiet || e != 205) failed(T_NOT_READ, file, e); return 0; }
	memcpy(work, other, sizeof *work);
	return 1;
}
static void write_icon(const char *file)                         /* the user's own project icon, opened by this program */
{
	static char *types[] = { "ACTION=USE", 0 }; struct DiskObject *d = (void *)lc(IconBase, -120, WBPROJECT, 0, 0, 0, 0, 0, 0, 0), keep;       /* GetDefDiskObject */
	if (!d) return;
	keep = *d; d->do_DefaultTool = prog_path; d->do_ToolTypes = types; d->do_CurrentX = d->do_CurrentY = NO_ICON_POSITION;
	if (!lc(IconBase, -84, 0, 0, 0, 0, (u32)file, (u32)d, 0, 0)) failed(T_NOT_WRITTEN, file, dos(-132, 0, 0, 0));                  /* PutDiskObject */
	*d = keep; lc(IconBase, -90, 0, 0, 0, 0, (u32)d, 0, 0, 0);
}
static int line_differs(const char *key)
{
	u32 n; const char *a, *b;
	for (n = 0; ; n++) { a = settings_line(work, key, n); b = settings_line(initial, key, n); if (!a && !b) return 0; if (!a || !b || !equal(a, b)) return 1; }
}
static void later(void)                                          /* a Mac OS is running, and what has changed is asked for at its start alone */
{
	u32 i, on; int d = line_differs(LINE_SYSTEM) | line_differs(LINE_PLACE) | line_differs(LINE_DOCUMENTS) | line_differs(LINE_EXT_ON) | line_differs(LINE_EXT_OFF);
	for (i = 0; i < SETTINGS; i++) if (set_defs[i].flags & SF_START && work->v[i] != initial->v[i]) d = 1;
	exec(-132, 0, 0, 0, 0); on = exec(-390, 0, 0, 0, (u32)"OpenMacProgram"); exec(-138, 0, 0, 0, 0);             /* FindPort: shell.c's */
	if (d && on && win) say(str[T_LATER], str[T_OK], 0, 0);
}
static void keep(int save)
{
	static const char *const f[] = { "ENVARC:" SET_FILE, "ENV:" SET_FILE }; int i; s32 e;
	for (i = !save; i < 2; i++) if ((e = settings_write(work, f[i]))) { failed(T_NOT_WRITTEN, f[i], e); rc = 10; return; }
	later(); quit = 1;
}
static u32 be(const u8 *p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }
/* the program in a file: on a Mac volume by its comment "APPL/CCCC" (../macfs/vfs.c), elsewhere by a MacBinary header */
static void program_add(const char *file)
{
	static u32 fib[65] __attribute__((aligned(4))); static u8 h[128]; char name[64]; u32 l, c = 0, fh, ok = 0; const u8 *cm = (u8 *)fib + 144; s32 n;
	if ((l = dos(-84, (u32)file, -2, 0))) {
		ok = dos(-102, l, (u32)fib, 0) && (s32)fib[1] < 0;
		dos(-90, l, 0, 0);
	}
	if (ok) {
		copy(name, (char *)fib + 8, sizeof name);
		if (be(cm) == 0x4150504C && cm[4] == '/') c = be(cm + 5);
		else if ((fh = dos(-30, (u32)file, 1005, 0))) {
			ok = dos(-42, fh, (u32)h, 128) == 128 && mb_type(h) == 0x4150504C; dos(-36, fh, 0, 0);
			if (ok) { c = be(h + 69); mac_name_to_latin(h + 2, h[1], name, sizeof name); }
		} else ok = 0;
	}
	if (!ok) { say(str[T_NOT_ADDED], str[T_OK], file, 0); return; }
	n = settings_program(work, c, name, 1);
	changed(n >= 0);
	if (n >= 0) line_prog = n;
	page_on();
}
static void image_add_(const char *file)
{
	int n;
	busy(1); page_off(); n = systems_image(file); changed(n >= 0 && systems_choose(work, systems_startable(n) ? n : -1)); page_on(); busy(0);
}

/* ---- what the user does */
static void sync(void)                                           /* the two numbers, which may have been typed without Return */
{
	u32 w, h;
	if (!g_width || !work->v[SET_SIZE]) return;
	w = ((struct StringInfo *)g_width->SpecialInfo)->LongInt; h = ((struct StringInfo *)g_height->SpecialInfo)->LongInt;
	w = (s32)w < 512 ? 512 : w > 2048 ? 2048 : w; h = (s32)h < 342 ? 342 : h > 1536 ? 1536 : h;                /* what screen.c takes */
	kept_size = w << 16 | h;
	attrs(g_width, GTIN_Number, w, TAG_IGNORE, 0); attrs(g_height, GTIN_Number, h, TAG_IGNORE, 0);
	if (kept_size != work->v[SET_SIZE]) changed(settings_set(work, -1, SET_SIZE, kept_size));
}
static void layer_ask(int all)
{
	u32 i; s32 e; char *p, t[32];
	if (!all && line_layer < 0) return;
	if (all) t[0] = 0; else { copy(t, lrows[line_layer].text, 29); for (p = t + slen(t); p > t && p[-1] == ' '; ) *--p = 0; }
	if (!say(str[all ? T_ASK_ALL : T_ASK_ONE], str[T_B_DISCARD], t, 0)) return;
	for (i = 0; i < layers_n; i++) if ((all && !layers[i].busy) || (s32)i == line_layer) if ((e = layer_drop(layers + i))) failed(T_NOT_DELETED, layers[i].name, e);
	page_on();
}
static void select_line(u32 id, s32 n)                           /* a line of one of the lists */
{
	switch (id) {
	case G_SYS:
		if (n < 0 || n >= (s32)systems_n()) return;
		if (systems_startable(n)) { changed(systems_choose(work, n)); line_ext = -1; if (there(SET_EXTENSIONS)) { page_on(); return; } line_sys = n; where(); }
		else { copy(t_place, systems_place(n), sizeof t_place); attrs(g_place, GTTX_Text, (u32)t_place, TAG_IGNORE, 0); }       /* only where it lies; the chosen one stays */
		attrs(g_sys, GTLV_Selected, line_sys, TAG_IGNORE, 0);
		break;
	case G_PROGS: if (n >= 0 && n < (s32)work->n) { line_prog = n; page_on(); } break;
	case G_LAYERS: if (n >= 0 && n < (s32)layers_n) { line_layer = n; attrs(g_layer, GTLV_Selected, n, TAG_IGNORE, 0); attrs(g_discard, GA_Disabled, layers[n].busy, TAG_IGNORE, 0); } break;
#ifdef HAVE_EXT
	case G_EXT: if (n >= 0 && n < exts_n) { line_ext = n; attrs(g_ext, GTLV_Selected, n, TAG_IGNORE, 0); attrs(g_extstate, GA_Disabled, 0, GTCY_Active, !exts[n].on); } break;
#endif
	}
}
static void gadget(u32 id, u32 code)
{
	if (id >= G_SET) {
		u32 s = id - G_SET;
		if (s >= SETTINGS) return;
		if (shown[page] == P_PROGRAMS) { if (line_prog >= 0) changed(settings_set(work, line_prog, s, code ? code - 1 : AS_ALL)); return; }
		if (s == SET_SIZE) {
			sync(); changed(settings_set(work, -1, s, code ? kept_size : 0));
			attrs(g_width, GA_Disabled, !code, TAG_IGNORE, 0); attrs(g_height, GA_Disabled, !code, TAG_IGNORE, 0);
		} else changed(settings_set(work, -1, s, code));
		return;
	}
	switch (id) {
	case G_PAGE: sync(); if ((int)code < shown_n) page = code; page_on(); break;
	case G_SAVE: sync(); keep(1); break;
	case G_USE: sync(); keep(0); break;
	case G_CANCEL: quit = 1; break;
	case G_SYS: case G_EXT: case G_PROGS: case G_LAYERS: select_line(id, code); break;
	case G_IMAGE: if (ask_file(T_R_IMAGE, 0, 0, 0)) image_add_(path); break;
	case G_RESCAN: busy(1); page_off(); systems_scan(work); page_on(); busy(0); break;
#ifdef HAVE_EXT
	case G_EXTSTATE: if (line_ext >= 0) { changed(ext_set(work, exts + line_ext, !code)); page_on(); } break;
#endif
	case G_WIDTH: case G_HEIGHT: sync(); break;
	case G_FONTS: changed(settings_set(work, -1, SET_FONTS, code ? font_mode : 0)); attrs(g_fontmode, GA_Disabled, !code, TAG_IGNORE, 0); break;
	case G_FONTMODE: if (work->v[SET_FONTS]) { font_mode = code + 1; changed(settings_set(work, -1, SET_FONTS, font_mode)); } break;
	case G_PLACE:
		if (!ask_file(T_DRAWER, settings_line(work, LINE_DOCUMENTS, 0), 0, 1)) break;
		if (slen(path) + 11 > DOCS_NAME) { say(str[T_LONG], str[T_OK], path, 0); break; }                       /* documents.c place() */
		changed(settings_put(work, LINE_DOCUMENTS, path)); page_on(); break;
	case G_DISCARD: layer_ask(0); break;
	case G_DISCARDALL: layer_ask(1); break;
	case G_ADD: if (ask_file(T_R_PROGRAM, 0, 0, 0)) program_add(path); break;
	case G_REMOVE: settings_forget(work, line_prog); page_on(); break;
	}
}
static void menu(u32 what)
{
	switch (what) {
	case M_OPEN: if (ask_file(T_R_OPEN, "SYS:Prefs/Presets", 0, 0) && open_file(path, 0)) page_on(); break;
	case M_SAVEAS: sync(); if (ask_file(T_R_SAVE, "SYS:Prefs/Presets", 1, 0)) { s32 e = settings_write(work, path); if (e) failed(T_NOT_WRITTEN, path, e); else if (icons) write_icon(path); } break;
	case M_ABOUT: say(str[T_ABOUT], str[T_OK], 0, 0); break;
	case M_QUIT: quit = 1; break;
	case M_RESET: settings_default(work); page_on(); break;
	case M_LAST: if (open_file("ENVARC:" SET_FILE, 0)) page_on(); break;
	case M_RESTORE: memcpy(work, initial, sizeof *work); page_on(); break;
	}
}
static void key(u32 c)
{
	int i, back = c >= 'A' && c <= 'Z'; struct key *k; u32 v;
	if (c == 27) { quit = 1; return; }
	for (i = 0; i < keys_n; i++) if ((c | 0x20) == keys[i].c && !(keys[i].g->Flags & GFLG_DISABLED)) break;
	if (i == keys_n || c < 'A') return;
	k = keys + i;
	if (k->id == G_WIDTH || k->id == G_HEIGHT) { IN(-462, 0, k->g, win, 0, 0); return; }                              /* ActivateGadget */
	if (k->id == G_FONTS) { v = !work->v[SET_FONTS]; attrs(k->g, GTCB_Checked, v, TAG_IGNORE, 0); gadget(G_FONTS, v); return; }
	if (!k->n) { gadget(k->id, 0); return; }
	v = k->id == G_PAGE ? (u32)page : k->id >= G_SET ? shown_value(k->id - G_SET) : k->g == g_extstate && line_ext >= 0 ?
#ifdef HAVE_EXT
		!exts[line_ext].on
#else
		0
#endif
		: 0;
	v = back ? (v ? v - 1 : k->n - 1) : v + 1 < k->n ? v + 1 : 0;
	attrs(k->g, GTCY_Active, v, TAG_IGNORE, 0);
	gadget(k->id, v);
}
static void to_front(void)
{
	IN(-252, 0, scr, 0, 0, 0); IN(-312, 0, win, 0, 0, 0); IN(-450, 0, win, 0, 0, 0);                                 /* ScreenToFront, WindowToFront, ActivateWindow */
	if (win->Flags & WFLG_ZOOMED) IN(-504, 0, win, 0, 0, 0);
}
static void loop(void)
{
	struct IntuiMessage *m; struct AppMessage *a; u32 sig, wsig = 1u << win->UserPort->mp_SigBit, asig = app ? 1u << app->mp_SigBit : 0;
	while (!quit) {
		sig = exec(-318, wsig | asig | SIGBREAKF_CTRL_C | SIGBREAKF_CTRL_F, 0, 0, 0);
		if (sig & SIGBREAKF_CTRL_C) quit = 1;
		if (sig & SIGBREAKF_CTRL_F) to_front();
		while (!quit && app && (a = (void *)exec(-372, 0, 0, (u32)app, 0))) {             /* an icon on the window: a program on the page Programs, else settings */
			path[0] = 0;
			if (a->am_NumArgs > 0 && dos(-402, a->am_ArgList[0].wa_Lock, (u32)path, sizeof path)) dos(-882, (u32)path, (u32)a->am_ArgList[0].wa_Name, sizeof path);
			exec(-378, 0, 0, 0, (u32)a);
			if (!path[0]) continue;
			if (shown[page] == P_PROGRAMS) program_add(path); else if (open_file(path, 0)) page_on();
		}
		while (!quit && (m = (void *)GT(-72, 0, win->UserPort, 0, 0, 0))) {
			u32 cl = m->Class, code = m->Code; struct Gadget *g = m->IAddress; struct MenuItem *it;
			GT(-78, 0, 0, m, 0, 0);
			switch (cl) {
			case IDCMP_REFRESHWINDOW: GT(-90, 0, win, 0, 0, 0); frame(); GT(-96, 1, win, 0, 0, 0); break;
			case IDCMP_CLOSEWINDOW: quit = 1; break;
			case IDCMP_GADGETUP: gadget(g->GadgetID, g->GadgetID == G_FONTS ? (g->Flags & GFLG_SELECTED) != 0 : code); break;
			case IDCMP_GADGETDOWN: if (g->GadgetID == G_FONTMODE) gadget(G_FONTMODE, code); break;
			case IDCMP_VANILLAKEY: key(code); break;
			case IDCMP_RAWKEY:
				if (code == 0x4C || code == 0x4D) {
					int d = code == 0x4C ? -1 : 1;
					if (g_sys) { s32 n = line_sys + d; while (n >= 0 && n < (s32)systems_n() && !systems_startable(n)) n += d; if (systems_startable(n)) select_line(G_SYS, n); }
					if (g_prog) select_line(G_PROGS, line_prog + d);
					if (g_layer) select_line(G_LAYERS, line_layer + d);
				}
				break;
			case IDCMP_MENUPICK:
				while (code != MENUNULL && !quit && menus && (it = (void *)IN(-144, code, menus, 0, 0, 0))) {             /* ItemAddress */
					u32 next = it->NextSelect;
					if ((u32)GTMENUITEM_USERDATA(it) == M_ICONS) icons = (it->Flags & CHECKED) != 0; else menu((u32)GTMENUITEM_USERDATA(it));
					code = next;
				}
			}
		}
	}
}

/* ---- the start */
enum { A_EDIT, A_USE, A_SAVE };
static int tool_types(const char *name, int action)              /* of an icon: what is to be done */
{
	struct DiskObject *d = IconBase ? (void *)lc(IconBase, -78, 0, 0, 0, 0, (u32)name, 0, 0, 0) : 0; const char *v; static const char *const a[] = { "EDIT", "USE", "SAVE" }; int i;
#define TYPE(n)      ((v = (char *)lc(IconBase, -96, 0, 0, 0, 0, (u32)d->do_ToolTypes, (u32)(n), 0, 0)) != 0)
#define MATCH(w)     lc(IconBase, -102, 0, 0, 0, 0, (u32)v, (u32)(w), 0, 0)
	if (!d) return action;
	if (TYPE("ACTION")) for (i = 0; i < 3; i++) if (MATCH(a[i])) action = i;
	if (TYPE("CREATEICONS")) { if (MATCH("YES")) icons = 1; if (MATCH("NO")) icons = 0; }
	if (TYPE("PUBSCREEN")) { copy(scr_name, v, sizeof scr_name); pub = scr_name; }
	lc(IconBase, -90, 0, 0, 0, 0, (u32)d, 0, 0, 0);
	return action;
}
static void run(struct WBStartup *wb)
{
	static u32 args[5]; u32 rd = 0, was = 0, dir; int action = A_EDIT, i, k; const char *preset = 0;
	if (wb) {
		icons = 1; was = dos(-126, wb->sm_ArgList[0].wa_Lock, 0, 0);
		if (dos(-402, wb->sm_ArgList[0].wa_Lock, (u32)prog_path, sizeof prog_path)) dos(-882, (u32)prog_path, (u32)wb->sm_ArgList[0].wa_Name, sizeof prog_path);
		action = tool_types((char *)wb->sm_ArgList[0].wa_Name, action);
		if (wb->sm_NumArgs > 1) { dos(-126, wb->sm_ArgList[1].wa_Lock, 0, 0); preset = (char *)wb->sm_ArgList[1].wa_Name; action = tool_types(preset, action); }
	} else {
		static char n[64];
		if (!(rd = dos(-798, (u32)"FROM,EDIT/S,USE/S,SAVE/S,PUBSCREEN/K", (u32)args, 0))) { dos(-474, dos(-132, 0, 0, 0), 0, 0); rc = 20; return; }      /* ReadArgs, PrintFault */
		preset = (char *)args[0]; action = args[1] ? A_EDIT : args[3] ? A_SAVE : args[2] ? A_USE : A_EDIT; pub = (char *)args[4];
		if ((dir = dos(-600, 0, 0, 0)) && dos(-576, (u32)n, sizeof n, 0) && dos(-402, dir, (u32)prog_path, sizeof prog_path)) dos(-882, (u32)prog_path, dos(-870, (u32)n, 0, 0), sizeof prog_path);       /* GetProgramDir, GetProgramName, FilePart */
		else copy(prog_path, "SYS:Prefs/Macintosh Compatibility", sizeof prog_path);
	}
	settings_default(work);
	if (preset) { if (!open_file(preset, 0) && action != A_EDIT) { rc = 10; goto end; } }
	else open_file("ENV:" SET_FILE, 1);
	memcpy(initial, work, sizeof *work);
	if (preset && !settings_read(other, "ENV:" SET_FILE)) memcpy(initial, other, sizeof *work);                    /* Restore and later(): what was used before the preset */
	if (action != A_EDIT) { keep(action == A_SAVE); goto end; }
	for (i = 0; i < PAGES; i++) {
		int on = i == P_SYSTEM || i == P_FILES || i == P_DISPLAY;
		if (i == P_ELEMENTS) for (on = there(SET_FONTS) != 0, k = 0; k < (int)sizeof on_elements; k++) on |= there(on_elements[k]) != 0;
		if (i == P_PROGRAMS) for (k = 0; k < (int)sizeof on_programs; k++) on |= there(on_programs[k]) && set_defs[on_programs[k]].flags & SF_PROGRAM;
		if (on) { page_cycle[shown_n] = page_names[i]; shown[shown_n++] = i; }
	}
	if (!systems_open() || !window_open()) { failed(T_NOT_READ, str[T_TITLE], 103); rc = 20; }                     /* no memory */
	else {
		me->pr_WindowPtr = (APTR)-1;                               /* no "Please insert volume" for an image file named earlier */
		busy(1); systems_scan(work); busy(0);
		me->pr_WindowPtr = win;
		page_on(); loop();
	}
	window_close(); systems_close();
#ifdef HAVE_EXT
	if (exts) FreeMem(exts, EXTS * (sizeof *exts + sizeof *erows));
#endif
end:
	if (rd) dos(-858, rd, 0, 0);
	if (wb) dos(-126, was, 0, 0);
}
s32 prefs_main(void)
{
	struct WBStartup *wb = 0; struct MsgPort *first; APTR window;
	SysBase = *(void **)4; me = (void *)exec(-294, 0, 0, 0, 0);
	if (!me->pr_CLI) { exec(-384, 0, 0, (u32)&me->pr_MsgPort, 0); wb = (void *)exec(-372, 0, 0, (u32)&me->pr_MsgPort, 0); }        /* WaitPort, GetMsg */
	window = me->pr_WindowPtr;
#define OPEN(b, n) (b = (void *)exec(-552, 37, 0, 0, (u32)(n)))
	meet.mp_Node.ln_Type = NT_MSGPORT; meet.mp_Node.ln_Name = "Macintosh_Compatibility_Prefs"; meet.mp_Flags = PA_IGNORE; meet.mp_SigTask = (void *)me; list_new(&meet.mp_MsgList);
	exec(-132, 0, 0, 0, 0);
	if ((first = (void *)exec(-390, 0, 0, 0, (u32)meet.mp_Node.ln_Name))) exec(-324, SIGBREAKF_CTRL_F, 0, 0, (u32)first->mp_SigTask);
	else exec(-354, 0, 0, 0, (u32)&meet);                                                                   /* AddPort */
	exec(-138, 0, 0, 0, 0);
	if (first) rc = 5;
	else {
		rc = 20;
		if (OPEN(DOSBase, "dos.library") && OPEN(IntuitionBase, "intuition.library") && OPEN(GfxBase, "graphics.library") && OPEN(GadToolsBase, "gadtools.library")) {
			OPEN(AslBase, "asl.library"); OPEN(IconBase, "icon.library");
			work = (void *)AllocMem(3 * sizeof *work, 1); initial = work + 1; other = work + 2;
			if (work) { rc = 0; run(wb); FreeMem(work, 3 * sizeof *work); }
		}
		exec(-360, 0, 0, 0, (u32)&meet);
	}
	me->pr_WindowPtr = window;
	{
		void *const l[] = { WorkbenchBase, IconBase, AslBase, GadToolsBase, GfxBase, IntuitionBase, DOSBase }; u32 i;
		for (i = 0; i < 7; i++) if (l[i]) exec(-414, 0, 0, 0, (u32)l[i]);
	}
	if (wb) { exec(-132, 0, 0, 0, 0); exec(-378, 0, 0, 0, (u32)wb); }                                       /* Forbid, ReplyMsg */
	return rc;
}
static const char version[] __attribute__((used)) = "$VER: Macintosh Compatibility 1.0 (29.12.2026)";
