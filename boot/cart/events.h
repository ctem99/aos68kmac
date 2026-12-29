/* The events of a RELEASE=1 build: numbers in a ring in place of the RAM log (crash.c ev_put, ev_ring), written into the
 * Events part of a crash report entry and its record 'EVNT' (docs/diagnostics.md "Events"). An event is a number with a
 * value of 32 bits; no text, no name and no content of memory goes into it. A development build has the RAM log
 * and no events.
 * Event numbers are part of the format: a number keeps its meaning, a new event takes a new one, and the one
 * report file (reportfile.txt, list "event") shows only the numbers it lists. */
#ifndef EVENTS_H
#define EVENTS_H
#define EVT_N     128                   /* entries of 8 bytes; power of 2 */
#define EVT_TEXT_N 48                    /* of them in the entry's text */
enum ev_id {
	EVT_EXC = 1,       /* an exception goes to exec's handler: vector << 24, the PC in the cartridge or Kickstart, else 0 */
	EVT_ALERT,         /* Alert(): its number */
	EVT_ISTACK,        /* the interrupt stack overflowed: its deepest use in bytes */
	EVT_MODULE,        /* a module of the boot disk loaded: its index (bm_calls.h) */
	EVT_NOMODULE,      /* one not loaded: its index */
	EVT_CPU,           /* CPU Options: CPU << 8 | caches << 4 | 68000 compatibility */
	EVT_VBR,           /* a program moves VBR: 1, back to the system's: 0 */
	EVT_DISK,          /* a floppy disk put into a drive: unit << 8 | 1, taken out: unit << 8 */
	EVT_SCSI,          /* a SCSI command that failed: ID << 24 | result (scsi.c E_*) << 16 | status << 8 | command */
	EVT_PROT,         /* a write into protected memory dropped: its address in page 0, the cartridge or Kickstart, else 0 */
	/* messages of the RAM log (EVT_TEXTS): the value is 0 */
	EVT_MMU = 32, EVT_HOOKS, EVT_MOUSE, EVT_NOP96, EVT_STORM, EVT_VIA2T1, EVT_CHIPSIZE, EVT_LAYOUT, EVT_BOOTTAB, EVT_NOSIZING, EVT_TTREGS,
	EVT_C00000, EVT_NORENDER, EVT_NOSIG, EVT_NOMBIT, EVT_MMUROOM, EVT_NO24, EVT_PAGE0, EVT_SCSITASK, EVT_SCSILIB, EVT_NOSAVE
};
#ifdef RELEASE
void ev_put(unsigned int id, unsigned int val);          /* any IPL */
#else
#define ev_put(id, val) ((void)(id), (void)(val))
#endif

/* Messages that puts_ writes to the RAM log of a development build and that are events in a RELEASE=1 one: vecs.h's puts_
 * compares the text at compile time, so a call with one of these becomes ev_put and any other nothing, and no text
 * reaches the binary. reportfields.py stops the build when a text here is in no source any more. */
#define EVT_TEXTS(X) \
	X(EVT_MMU, "[vecs] MMU on: custom-chip writes trapped (D2), blitter emulated\n") \
	X(EVT_HOOKS, "[vecs] level-6 vector installed, VIA1 T1 running; diagnostics hooks in\n") \
	X(EVT_MOUSE, "[vecs] Mac mouse button held at takeover\n") \
	X(EVT_NOP96, "[vecs] P96 Mac.card disabled by the boot settings: Workbench uses the chip set display\n") \
	X(EVT_STORM, "[vecs] sound chip interrupt storm (level 5): FIFO mode off, audio.device silent\n") \
	X(EVT_VIA2T1, "[vecs] VIA2 timer 1 silent: waiting interrupts by the tick\n") \
	X(EVT_CHIPSIZE, "[vecs] chip RAM size does not fit this RAM: 2 MB\n") \
	X(EVT_CHIPSIZE, "[vecs] chip RAM size does not fit this RAM: layout kept\n") \
	X(EVT_LAYOUT, "[vecs] no memory layout for this RAM\n") \
	X(EVT_BOOTTAB, "[vecs] boot tables do not fit\n") \
	X(EVT_NOSIZING, "[vecs] chip RAM sizing not found\n") \
	X(EVT_TTREGS, "[vecs] TypeOfCPU's TT register setup not found\n") \
	X(EVT_C00000, "[vecs] $C00000 memory sizing not found: the fast RAM limit cannot cover it\n") \
	X(EVT_NORENDER, "[vecs] no memory for the renderer's tables: nothing drawn\n") \
	X(EVT_NOSIG, "[vecs] no memory for the row signatures: every line drawn\n") \
	X(EVT_NOMBIT, "[vecs] no memory for the M-bit collector: each user clears M alone\n") \
	X(EVT_MMUROOM, "[mmu] table room used up: RAM from $") \
	X(EVT_NO24, "[mmu] no room for the 24-bit user tables\n") \
	X(EVT_PAGE0, "[vecs] page 0 written by a program: its own memory now\n") \
	X(EVT_SCSITASK, "[scsi] no memory for the device task\n") \
	X(EVT_SCSILIB, "[scsi] MakeLibrary failed\n") \
	X(EVT_NOSAVE, "[sav] nothing saved: the save module is not loaded (WHDLoad's start loads it from the boot disk)\n")
#ifdef RELEASE
#define EVT_ONE(id, t) if (__builtin_constant_p(__builtin_strcmp(s, t)) && !__builtin_strcmp(s, t)) { ev_put(id, 0); return; }
static inline __attribute__((always_inline, unused)) void ev_text(const char *s) { EVT_TEXTS(EVT_ONE) (void)s; }
#endif
#endif
