/* The settings of Macintosh Compatibility: one file, its reader and writer (settings.c), used by OpenMacProgram (setpart.c) and by the preferences program (../amiga/macprefs.c).
 *
 * The file is text, a line each, Latin 1:
 *   Macintosh Compatibility 1        the first line; the number changes only if an older reader could not go past what is new
 *   MEMORY=8                         a setting for all programs: the table in settings.c names them with their values
 *   SYSTEM=, PLACE=, IMAGE= ...      lines of a part's own, with any text
 *   PROGRAM=CCCC Name                from here on the settings of one program, up to the next such line: its creator (8 hexadecimal digits where it is not all
 *                                    letters, digits and signs) and the name of its file
 * A line that is not known, or a value that is not, is passed over and stays in the file when it is written again. A setting without a line has its default. */
#ifndef SETTINGS_H
#define SETTINGS_H
#define SET_DRAWER "Macintosh"
#define SET_FILE   "Macintosh/Macintosh.prefs"          /* in ENV: what is used now, in ENVARC: what is saved */
#define SET_TEXT   16384                                 /* the longest file */
#define SET_PROGS  64

/* a setting's value is the place of its word in the table's list, from 0 on. In brackets: the part that reads it */
enum {
	SET_MEMORY,      /* AUTOMATIC 4 8 16: MB of the Mac's memory (main.c) */
	SET_EXTENSIONS,  /* ON OFF: the Mac OS loads its extensions (extensions) */
	SET_WINDOWS,     /* AMIGA MACINTOSH: the Mac's windows on the public screen, or a screen of their own with the Mac's desktop (windows.c, screen.c) */
	SET_SIZE,        /* that screen's size, WIDTHxHEIGHT: the value is width << 16 | height, 0: the Workbench's (screen.c) */
	SET_DEPTH,       /* AUTOMATIC 1 2 4 8: its bits a pixel (screen.c) */
	SET_FRAMES,      /* AMIGA MACINTOSH: window frame, close, zoom, size (windows.c) */
	SET_MENUS,       /* BAR BUTTON: in AmigaOS' bar, the names always there and opened by the left button too, or by the menu button alone (menus.c) */
	SET_REQUESTER,   /* AMIGA MACINTOSH: open and save (drives) */
	SET_ALERTS,      /* AMIGA MACINTOSH (elements) */
	SET_CONTROLS,    /* AMIGA MACINTOSH: buttons, check boxes, radio buttons, scroll bars, pop-up menus (elements) */
	SET_GROUND,      /* MACINTOSH AMIGA: a dialog's background: white, or the screen's background pen (elements) */
	SET_POINTER,     /* AMIGA MACINTOSH: the arrow (windows.c) */
	SET_NOTICES,     /* AMIGA MACINTOSH: beep and the Notification Manager's notices (elements) */
	SET_NAME,        /* SHORT FULL: the program's name in the screen's bar: 14 characters at most, or whole (menus.c) */
	SET_FONTS,       /* OFF AUTOMATIC ALWAYS EVERYWHERE: the Amiga's font in buttons, check boxes, radio buttons and messages: where the text fits its rectangle; without a fallback; those
	                  * places and what a program writes itself in the Mac's system and application font. Never in a document (elements) */
	SET_FORMATS,     /* AMIGA MACINTOSH: date, time, number, money, first day of the week (elements) */
	SET_CLIPBOARD,   /* SHARED SEPARATE (clipboard) */
	SET_INPUT,       /* AMIGA MACINTOSH: double click and key repeat times (clock.c) */
	SET_DRIVES,      /* ON OFF: the Amiga's volumes as disks of the Mac OS (drives) */
	SET_DOCSIZE,     /* AUTOMATIC 1 2 4 8 16 32 64: MB of the volume Documents when it is made (documents.c) */
	SETTINGS
};
/* THERE: a part reads it; the preferences program shows no other. A part sets it with its merge.
 * PROGRAM: can be another one for a single program. START: counts from the Mac OS's next start; without it from the next program opened, or at once */
#define SF_THERE   1
#define SF_PROGRAM 2
#define SF_START   4
#define SF_LAST    8            /* the last of its values works as well: set by the part that makes it; until then it is not shown (SET_FONTS: EVERYWHERE) */
struct set_def { const char *key, *words; u8 def, flags; };       /* words: divided by a space; 0: a size */
extern const struct set_def set_defs[SETTINGS];

/* the parts' own lines */
#define LINE_SYSTEM    "SYSTEM"       /* find.c: the chosen Mac OS: its volume's date in hexadecimal and name */
#define LINE_PLACE     "PLACE"        /* find.c: its unit or image file */
#define LINE_IMAGE     "IMAGE"        /* find.c: an image file named, several lines */
#define LINE_DOCUMENTS "DOCUMENTS"    /* documents.c: the drawer in which the volume Documents is made */
#define LINE_EXT_ON    "EXTENSIONON"  /* extensions: a file's name, several lines: on, off against the standard */
#define LINE_EXT_OFF   "EXTENSIONOFF"

#define AS_ALL 0xFFFFFFFFu            /* a program without a value of its own */
struct set_prog { u32 creator; char name[64]; u32 v[SETTINGS]; };
struct settings {
	u32 len, n;                     /* bytes in text; programs */
	u32 v[SETTINGS];
	struct set_prog prog[SET_PROGS];
	char text[SET_TEXT + 4];        /* the lines, each with a 0 behind it */
};
/* SysBase, DOSBase and lc() are the caller's (macprog.h). Any process may call these */
void settings_default(struct settings *s);
s32 settings_read(struct settings *s, const char *file);                 /* 0, dos.library's error (205: no file), or SET_FOREIGN; the defaults then */
s32 settings_write(const struct settings *s, const char *file);          /* 0 or dos.library's error */
#define SET_FOREIGN (-1)                                                 /* not a file of this kind, or longer than SET_TEXT */
/* ENV: and ENVARC: both read, changed by change(s, u) and written: for what a part keeps by itself. 0, or the error of the first that failed; a file that could not be read is not written */
s32 settings_keep(void (*change)(struct settings *s, void *u), void *u);
/* prog: a place in s->prog, or -1 for all programs */
u32 settings_get(const struct settings *s, s32 prog, u32 which);         /* the value that counts for it */
int settings_set(struct settings *s, s32 prog, u32 which, u32 value);    /* AS_ALL with a program: the line goes. 0: no room */
s32 settings_program(struct settings *s, u32 creator, const char *name, int add);      /* its place, -1: none (add: no room) */
void settings_forget(struct settings *s, s32 prog);                      /* a program's lines */
/* the parts' own lines, before the first PROGRAM= */
const char *settings_line(const struct settings *s, const char *key, u32 n);           /* the text of the n-th line KEY=, from 0; 0: none */
int settings_put(struct settings *s, const char *key, const char *value);              /* the one line KEY=, or none (0). 0: no room */
int settings_list(struct settings *s, const char *key, const char *value, int on);     /* of several lines KEY=VALUE this one there or not. 0: no room */
int settings_has(const struct settings *s, const char *key, const char *value);

/* setpart.c, in OpenMacProgram alone. A changed file in ENV: is read at once; what a part has asked before it asks again when settings_new changes, or at a program's start */
extern const struct part settings_part;
extern volatile u32 settings_new;                                        /* counts the readings */
const struct settings *settings_now(void);                               /* host process: good until the next tick */
u32 setting(u32 which);                                                  /* for all programs; both tasks */
u32 setting_for(u32 which, u32 creator, const u8 *name);                 /* of the program with this creator and file name (a Pascal string, Mac characters); both tasks */
u32 setting_here(u32 which);                                             /* of the program that runs now; in the Mac task, from a gate */
#endif
