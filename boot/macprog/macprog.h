/* this program: what its files give each other.
 *
 * Two tasks. The host process (main.c) does what needs AmigaOS: memory, devices, screen, files, the 60 Hz tick. The Mac task runs the Mac's code
 * in user mode (trap.c, map.c, low.S). A word $71gn in the ROM's copy or in a driver of ours is a gate: function n of group g, carried out in
 * the Mac task on this program's stack with the system's address map; AmigaOS is called there through host_call alone.
 *
 * | File       | What it is                                                         | Called by                              | Gates |
 * | main.c     | start, memory, the two tasks, the tick, the end, the log           |                                        |       |
 * | find.c     | which ROM and which volumes: rom_from, vols[].unit                 | main.c, the first part to open         |       |
 * | disk.c     | the volumes, the layer over them, the Mac's disk driver            | main.c; the Mac's Device Manager       | $1x   |
 * | documents.c, kept.c | the volume Documents: its image file, how blocks come into it, where it lies | disk.c        |       |
 * | settings.c, setpart.c | the preferences' settings (settings.h)                     | every part that has one                |       |
 * | saves.c    | what the Mac OS is told and asked about its volumes                | disk.c; gate.c; the Mac's _Pack3, _Write | $15, $16 |
 * | drives.c   | the Amiga's volumes as disks of the Mac OS                          | main.c; the Mac's File Manager; saves.c, shell.c | $9x |
 * | requester.c| AmigaOS' file requester for the Mac's open and save dialogs         | saves.c's gate before _Pack3; the processes of its own |  |
 * | screen.c   | the Amiga's screen and window, the picture drawn on it             | main.c, adb.c                          |       |
 * | video.c    | the display as the Mac has it: declaration ROM, driver, colours    | rom.c; the Mac's Device Manager        | $2x   |
 * | changes.c  | what of the picture has changed since the last look                | screen.c                               |       |
 * | clock.c    | date, parameter RAM, VIA1's timer and interrupts, the sound chip   | main.c; the ROM's copy                 | $0x   |
 * | windows.c  | the Mac's windows among the Amiga's: the other form of screen.c        | screen.c, adb.c; the Mac's window definition, tracking and pointer calls | $3x |
 * | menus.c    | the Mac's menus as the menu strips of those windows                 | windows.c; the Mac's MenuSelect        | $7x   |
 * | input.c    | keys and mouse out of the window into inq                          | main.c                                 |       |
 * | adb.c      | keys and mouse out of inq into the Mac                             | the ROM's copy                         | $6x   |
 * | scsi.c     | the SCSI Manager: a bus with nothing on it                         | the ROM's copy                         | $5x   |
 * | shell.c    | which programs to open, the last one's end                         | main.c; the program in the Finder's place (opener/) | $8x |
 * | extensions.c, extlist.c | what the Mac OS loads at its start, which of it is on    | main.c, shell.c; the Mac's _HGetFileInfo | $Ax |
 * | image.c    | the started Mac OS as a file                                       | main.c                                 |       |
 * | gate.c     | the table of the gates, calls of the Mac's routines                | trap.c                                 | $4x   |
 * | rom.c      | the ROM's copy and its changed places                              | main.c                                 |       |
 * | map.c      | the Mac task's address map                                         | main.c, trap.c                         |       |
 * | trap.c, low.S | exceptions, interrupts, tc_Launch and tc_Switch                 | exec                                   | $Fx   |
 * | drivers.S  | what of the drivers and of ADBOp the Mac's code enters             | the Mac's code                         |       |
 *
 * Free groups of gates: B to E. */
#ifndef MACPROG_H
#define MACPROG_H
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef signed char s8;
typedef short s16;
typedef int s32;
#define B(a) (*(volatile u8 *)(a))
#define W(a) (*(volatile u16 *)(a))
#define L(a) (*(volatile u32 *)(a))

#define ROM_AT   0x40800000u              /* where the ROM lies for the Mac's code, as on the machine */
#define ROM_SIZE 0x100000u
#define IO_AT    0x50F00000u              /* the chips' addresses: cells of RAM for the Mac's code */
#define IO_SIZE  0x40000u
#define LOW_SIZE 0x2000u                  /* the Mac's low memory: pages 0 and 1 */

/* AmigaOS; host process only, but for Signal and Wait */
extern void *SysBase, *DOSBase, *IntuitionBase, *GfxBase;
#define exec(o, d0, d1, a0, a1)  lc(SysBase, o, d0, d1, 0, 0, a0, a1, 0, 0)
#define dos(o, d1, d2, d3)       lc(DOSBase, o, 0, d1, d2, d3, 0, 0, 0, 0)
#define AllocMem(s, f)  exec(-198, s, f, 0, 0)
#define FreeMem(p, s)   exec(-210, s, 0, 0, (u32)(p))

/* the command: UNIT [SECONDS [UNIT2 [KEEP]]] for tests (units of macscsi.device, the run's length, when the image is kept; test is 1), or files: their
 * names, 0 behind the last, from the Shell (there also behind the numbers) or from the Workbench (there with the whole path) */
struct args { u32 unit, secs, unit2, keep, test, discard; char **files; };

/* A part: what main.c calls of a file, in the host process.
 * open:  AmigaOS's side; the Mac's memory is not there yet
 * start: the Mac's memory, the ROM's copy and the map are there, the Mac's code has not begun
 * tick:  60 times a second, n counts them; the Mac task stands meanwhile
 * close: in the reverse order, the Mac task is gone; also of a part that did not open, so it gives back what it has and no more
 * open and start give 0, or in words why there is no going on (main.c shows them; "": the user knows already). 0 in the table: nothing to do */
struct part {
	const char *(*open)(const struct args *a), *(*start)(void);
	void (*tick)(u32 n), (*close)(void);
};
extern const struct part find_part, disk_part, clock_part, screen_part, input_part, shell_part, image_part, ext_part;

struct gate;
struct map { u32 urp, itt0, itt1, dtt0, dtt1; };
/* low.S */
u32 lc(void *base, s32 lvo, u32 d0, u32 d1, u32 d2, u32 d3, u32 a0, u32 a1, u32 a2, u32 a3);
u32 super(u32 (*fn)(u32), u32 arg);
u32 mmu_read(u32 v), cache_push(u32 v);
u32 map_load(struct map *m);
void do_fsave(void *b), do_frest(void *b), mac_jsr(u32 *r, u32 pc);
extern void mp_launch(void), mp_switch(void), mp_trap(void), mp_gend(void), mp_jret(void), mp_adbop(void), mac_entry(void);
extern u16 mp_write[], mp_psn[], mp_folder[]; extern u32 mp_oldw;
extern u8 drv_disk[], drv_disk_end[], drv_video[], drv_video_end[];
extern u32 mp_usp, mp_regs[16], mp_first[18], mp_low, mp_hsp, mp_nal, mp_nsw, mp_ring[256];
extern struct map mp_sys, mp_mac, *mp_cur;
extern volatile u8 mp_go;                 /* the Mac's start has come to its interrupts */
extern volatile u8 mp_srh, mp_pend, mp_host, mp_polls, mp_sleep;
extern u16 mp_ri;
extern u32 mp_rlo, mp_gsp, mp_gpc, mp_gn, mp_gs, mp_swo, mp_fpo[7];      /* trap.c: the least stack pointer in the Mac's RAM; exec's Switch and the FPU's vectors */
extern u8 mp_f7; extern u16 mp_fb[30];
extern void mp_sw(void), mp_back(void), mp_fpv(void);
u32 vbr_get(u32 v);

/* map.c */
extern u32 rom_copy, io_cells, tab_mem;
int map_make(void);
#define TAB_SIZE 0x3000u                                 /* the tables at tab_mem; behind them rom_spare, three pages */
#define MAP_NONE 0x7FFFF000u                             /* an invalid descriptor: map.c */
extern u32 rom_spare;
int map_lend(u32 a);

/* rom.c */
int rom_prepare(void);

/* main.c */
extern u32 ram_base, ram_size, ram_blocks;               /* the Mac's RAM: start, bytes (without the picture), blocks of 256 KB with the picture */
extern u8 mac_task[];
void mlog(const char *f, ...);                           /* %s %d %x; from both tasks */
void lflush(void);                                       /* what is logged so far goes out; host process */
s32 host_call(s32 (*fn)(u32 *a), u32 *a);                /* a gate: fn(a) in the host process, the Mac task waits for its answer */
void host_idle(void);                                    /* a gate: nothing to do until the next tick or input */
/* the end of the Mac OS, all of it given back. From a gate mac_end does not come back; from a part's tick or a function under host_call the end follows.
 * E_ERROR n: the Mac's system error, shown with its number; E_FAULT: a fault of this program's, shown with its text (mac_stop) */
enum { E_QUIT = 1, E_BREAK, E_KEY, E_TIME, E_OFF, E_RESTART, E_ERROR, E_FAULT };
void mac_end(u32 how, u32 n);
void mac_stop(const char *why);
u32 mac_how(void);                                       /* the end that has begun: E_, 0: none */
const char *error_name(u32 n);                           /* a system error's name, "": without one */
extern volatile u32 host_ticks;

/* find.c */
extern u32 rom_from;                                     /* the ROM's address */
struct image;
s32 image_read(const struct image *m, u32 off, u32 len, u32 to);      /* find.c, of an image file; 0: read. Host process */
/* disk.c. A drive of the Mac OS: its number there is DRIVE + its place. Place 0 is the volume the Mac OS starts from (find.c: a unit of macscsi.device, or
 * an open image file and NO_UNIT; blocks 0: disk.c looks for the volume itself), 1 to DOCS - 1 the other Mac volumes, DOCS the image Documents; a place with 0 blocks is empty and free for another kind of drive.
 * Only the drive at DOCS is written; of the others the first block (off, of 512 bytes) and the blocks are read, and what the Mac OS writes goes into a layer. */
#define VOLS    16
#define DOCS    (VOLS - 1)
#define DRIVE   5
#define NO_UNIT 0xFFFFFFFFu
#define DOCS_UNIT 0xFFFFFFFEu                          /* Documents, where a file's unit is asked for (shell.c) */
#define KEPT    "SYS:Macintosh"                        /* the drawer of the layers and of Documents */
extern struct vol { u32 unit, off, blocks; struct image *image; } vols[VOLS];
extern u32 layer_n, disk_n, disk_bytes;                  /* for the log: blocks in the layers, requests, bytes */
int disk_read(u32 v, u32 off, u32 len, u32 to);          /* host process: bytes as the Mac OS sees them, whole blocks; 0: read */
void disk_discard(void);                                 /* host process: OpenMacProgram DISCARDCHANGES, the layers thrown away but for those in use */
struct point { u32 place, clean; };
s32 disk_point(u32 *a), disk_saved(u32 *a);              /* by host_call, from saves.c: all is written that belongs together (struct point); a program has saved a file on place a[0] */
u32 disk_waits(u32 place);                               /* what the Mac OS has written there since the last point, in blocks */
u32 disk_base(u32 place);                                /* the volume's own master directory block, without the layer: jr_sum of it */
u32 disk_state(u32 place);                               /* DS_ */
#define DS_USER 1                                        /* a program's file is in the layer */
#define DS_LOST 2                                        /* the layer is in memory alone */
#define DS_OLD  4                                        /* a layer with a program's file did not fit its volume any more and was put aside */
extern u32 disk_ref;                                     /* the driver's reference number, once the Mac OS has it */
/* drives.c: the Amiga's volumes as disks of the Mac OS, drives DRIVE + VOLS and on. In the Mac task: new ones mounted, those that are gone let go of */
extern const struct part drives_part;
void drives_idle(void), drives_gate(struct gate *g);
#define NAMES_MAX 108                                    /* a name of AmigaOS' with its 0 */
/* requester.c: before the Mac's _Pack3; 1: AmigaOS' file requester has answered, the gate goes back to the program */
extern const struct part requester_part;
int requester_gate(struct gate *g);
int requester_disk(u32 port);                            /* a disk of the Mac's, shown to AmigaOS by requester.c: this process must not ask it, it would wait for itself */
/* kept.c */
u32 volume_id(const u8 *mdb);                            /* the number of a volume, by its master directory block: a layer's file is Changes-NUMBER.1, .2 or, put aside, .old */
struct layer { char name[32]; u32 id, kb, user; u8 old, busy; };      /* user: a program's file is in it */
u32 layers_list(struct layer *l, u32 max);
s32 layer_drop(const struct layer *l);
#define DOCS_NAME 52                                     /* the image's name with its 0; with ".journal" it fits struct jr and filedev.c */
void docs_where(char *to);                               /* of DOCS_NAME bytes: by the mount entry of DOC0: */
s32 docs_moved(const char *path);                        /* the entry names path from now on; 0 or dos.library's error */
/* documents.c: the image Documents, 0 or its file */
u32 docs_open(u32 *blocks);
u32 docs_free(void);                                     /* what is free on the system's disk, in blocks of 512 bytes; makes the drawer KEPT */
int docs_put(u32 *b, u32 n, u32 point);                  /* a group on its way into the image (journal.h) */
int docs_apply(u32 *b);                                  /* the groups into it, after a point */
void docs_flush(void), docs_close(void);
/* saves.c, in the Mac task: the other volumes mounted, volumes flushed while a program waits, Documents first where a program saves, a word about a file in a layer */
void saves_start(void);                                  /* at the opening of the drives */
void saves_idle(void);                                   /* a program waits for an event */
void saves_end(void);                                    /* before an end by the Mac OS's own hand: everything written */
void saves_gate(struct gate *g);
void pack3(void);                                        /* the gate at the Mac's open and save dialogs, before the first program starts */
extern u8 gate_code;                                     /* a gate has changed code of the Mac's: trap.c pushes the caches behind it */
/* screen.c. Its open sets fb_w, fb_h, fb_depth (the deepest the Mac may use: 1, 2, 4, 8) and fb_bpr (a row's bytes at that depth); main.c takes fb_bpr * fb_h
 * bytes for the picture and sets fb_base before start */
extern u32 fb_base, fb_w, fb_h, fb_bpr, fb_depth;
extern struct Window *mac_window;                        /* 0: none */
void screen_now(void);                                   /* a gate: what has changed is shown at once, not at the next tick */
/* shell.c; the screen is opened behind the others: shell.c brings it to the front with the first Mac window */
u32 shell_unit(u32 i);                                   /* the unit of macscsi.device that file i lies on, after shell_part.open, which comes first; NO_UNIT: none */
void shell_front(void);                                  /* host process: the Mac's screen to the front, where it is not yet */
void shell_lay(u32 v, u32 b, u32 n, u32 to);             /* disk.c has read n blocks of volume v from block b */
int shell_window(void);                                  /* the running Mac program has a window that is seen */
void shell_show(void);                                   /* the Mac's screen to the front */
/* extensions.c, extlist.c: which files of the System Folder the Mac OS loads at its start */
extern volatile u8 mp_ext; extern u32 ext_back; extern u16 mp_finfo[], mp_dead[]; extern u32 ext_dead;
void ext_gate(struct gate *g), ext_up(void);
int ext_error(u32 vec);                                  /* trap.c: an error that ends the Mac OS's start */
int ext_shift(void);                                     /* host process: no extensions, the Mac OS is to see the Shift key */
const char *ext_told(void);                              /* after the end: which one has stopped the start; 0: none */
/* video.c: the picture's form now and its colours (8 bits a part); pic_rgb_new: they have changed */
extern u32 pic_depth, pic_bpr;
extern u8 pic_rgb[256][3]; extern volatile u8 pic_rgb_new;
void video_declaration(void);                            /* into the end of the ROM's copy; by rom.c */
void video_pram(u8 *pram);                               /* by clock.c, which holds the parameter RAM */
/* changes.c */
#define PIC_TABS 12                                      /* page tables for the picture: 256 KB each */
extern u32 pic_tab[PIC_TABS], pic_tab_p[PIC_TABS];
extern const u8 *pic_seen;                               /* the picture as show is to draw it, in the form of video.c */
int changes_open(void); void changes_close(void);
void changes(void (*show)(u32 x, u32 y, u32 w, u32 h)); /* host process */
void pic_wrote(u32 a, u32 n);                            /* n bytes at a written by this program itself: any address */
void pic_new(void);
struct IntuiMessage; struct BitMap; struct Window; struct Screen;
/* windows.c, instead of a screen of its own: win_on; its open says whether it is to be (0: a screen of its own). menus.c */
extern u8 win_on;
int windows_open(void); const char *windows_start(void); void windows_tick(u32 n), windows_close(void);
void windows_show(void);                                 /* host process: a program was opened, its window becomes the active one */
void windows_idle(void);                                 /* a program waits for an event */
void windows_def(u32 i, u32 h), windows_alive(u32 a, u32 n, u32 at), windows_gate(struct gate *g), menus_gate(struct gate *g);
void chunky_planar(const u32 *s, struct BitMap *b, u32 y, u32 n, u32 planes, u32 four);       /* screen.c: n pixels, a byte each or (four) two a byte, into row y */
void tool_answer(struct gate *g, u32 par, u32 res, u32 v), tool_patch(const u16 *traps, u32 n, const u16 *stubs, u32 *olds);
struct Window *windows_of(u32 zone, u32 i);              /* the Amiga windows of a process that have menus, from 0 on */
int windows_modal(struct Window *a);                     /* a dialog without a title bar */
void windows_click(s32 x, s32 y);                        /* a mouse-down and -up for the program, at a place of the Mac's */
int menus_open(struct Screen *scr), menus_message(struct IntuiMessage *q), menus_tick(u32 n);        /* message: 1: it was the menus' */
void menus_active(struct Window *a, u32 zone, int menus), menus_window(struct Window *a, u32 zone, int on), menus_look(u32 zone, u32 list, const u8 *name), menus_idle(void), menus_close(void);
extern volatile u8 popup;
/* input.c, windows.c, adb.c: key 1 a key (bit 7: up), 2 the button (bit 7: up), 3 the pointer's place at once, x, y; the pointer's place, in_move when it is new */
extern struct inp { u8 key, code; u16 x, y; } inq[64];
extern volatile u8 in_h, in_t, in_move; extern volatile u16 in_x, in_y;
/* image.c */
int image_load(void);                                    /* the Mac's memory out of the file: 1; image_resume then sets the task, after AddTask */
void image_resume(void);

/* trap.c */
void trap_open(void), trap_close(void);                 /* what it puts into exec and the vectors, before the Mac task is there and after it */
/* where supervisor mode and the gates find an address of the Mac's: low memory, the ROM and the chips lie elsewhere for them */
u32 ha(u32 a);
void last_traps(void);                                   /* into the log: the last A-line words */
#define MB(a) B(ha(a))
#define MW(a) W(ha(a))
#define ML(a) L(ha(a))
/* a gate's registers: d0-d7, a0-a7 of the Mac's code, its flags, the gate word, the place it goes on at. gate_c may change them */
struct gate { u32 r[16]; u16 sr, op; u32 pc; };

/* clock.c: the interrupts of VIA1 and of the sound chip, VIA1's timer; trap.c, main.c, adb.c */
extern u32 clock_sig;                                    /* the host process waits for it as well: clock_due */
void clock_due(void);
u32 clock_next(void);                                    /* microseconds to the next vertical blank: 60.15 a second, none lost by a late waking */
extern volatile u8 chip_open;                            /* a chip's page is open for one instruction: no interrupt now */
int chip_put(u32 a, u32 v), chip_fault(u32 frame), chip_step(void);              /* an access fault, a trace: 0: not of the chips */
void clock_ask(void);                                    /* supervisor mode, the Mac's code lets interrupts in: the timer's end, when it has been set */
u32 clock_set(void);                                     /* supervisor mode, the word $7105; the address to go on at */
u32 irq_level(void);                                     /* of the interrupt that is due; 0: none */
void irq_taken(u32 level), via_ack(u32 bits);

/* gate.c. A group's function gets its gate whole; its number is op & 15 */
void gate_c(struct gate *g);
void clock_gate(struct gate *g), disk_gate(struct gate *g), video_gate(struct gate *g), scsi_gate(struct gate *g), adb_gate(struct gate *g), shell_gate(struct gate *g);
extern u32 mac_sp, trap_a0;                              /* the Mac's stack at the running gate; a0 after mac_trap */
u32 mac_tool(const u16 *t, const char *f, const u32 *v, u32 res);      /* a Toolbox call by drivers.S mt_: its parameters from the first on, f: l a long, w a word, b a byte; the result has res bytes */
u32 mac_trap(const u16 *t, u32 a0, u32 d0);              /* t: an Operating System trap's word and an RTS. d0 back */
#endif
