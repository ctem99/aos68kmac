/* aosmac68k: Kickstart modules switched off, and the framework for Mac-native replacements of hardware-dependent ones.
 *
 * romdev_patch() runs at cold start from vecs_early(), after Kickstart was copied to RAM and before exec scans for
 * RomTags: it clears RT_MATCHWORD of every Kickstart RomTag named in hidden[], so exec does not see the module. Two
 * kinds: a module the cartridge replaces, whose replacement lives in cart/devices/ (or the directory named) with its
 * own RomTag (romtags.S) under the SAME name; and a module for hardware a Mac does not have, which nothing replaces
 * (opening it fails as on an Amiga without that hardware). To switch off another module: add its name here; to replace
 * one, also a RomTag + code. tests/kssites.py reads the names here and leaves out the write sites inside these modules.
 *
 * pages (0: none, the AROS ROM and every later start): the bits of the 4 KB pages of $F80000-$FFFFFF (bit i of
 * pages[i / 32]: $F80000 + 4 KB * i) that lie wholly inside a hidden module, from its RomTag to its rt_EndSkip, when its
 * rt_Init lies there too (the 3.1 bootmenu's code lies in syscheck's range: none of it); a page that holds another
 * module's RomTag or rt_Init is left out. vecs.c give_pages gives these pages to fast RAM.
 *
 * Sources: exec/resident.h (struct Resident: rt_MatchWord $4AFC, rt_MatchTag +2, rt_EndSkip +6, rt_Name +14,
 * rt_Init +22). */
#include "devs.h"

static const char *const hidden[] = {
	/* replaced by the cartridge */
	"battclock.resource",       /* battclock.c: Macintosh RTC instead of the $DC0000 clock chip */
	"audio.device",             /* audio.c: native audio.device on the Mac sound chip (ASC/EASC) */
	"bootmenu",                 /* cart/bootmenu/: the Early Startup Control with the port's own pages */
	"trackdisk.device",         /* cart/floppy/: DF0:-DF3: on ADF images in RAM, no floppy hardware */
	/* no such hardware on a Mac; nothing of the port opens them */
	"scsi.device",              /* the A600/A1200/A4000 IDE (Gayle) driver; disks: macscsi.device (cart/scsi.c) */
	"card.resource",            /* PCMCIA (Gayle) */
	"carddisk.device",          /* PCMCIA memory cards, through card.resource */
	"A4000 bonus",              /* 40.068 A4000: Ramsey's page and burst mode ($DE0003, $DE0043), set from code copied to
	                             * chip RAM that reads and writes $07F7FFF0-$07F7FFFF */
	/* serial.device and parallel.device are disk modules in 3.1 (DEVS:): the cartridge residents of
	 * the same name are simply found first. Not replaced, fine on the virtual chips or absent
	 * hardware: see the report/README list. */
	0
};

#define KS_BASE 0x00F80000u
#define KS_SIZE 0x00080000u

static int streq(const char *a, const char *b) { while (*a && *a == *b) a++, b++; return *a == *b; }

COLD void romdev_patch(u32 *pages)    /* the caller (vecs_early) flushes the caches afterwards */
{
	u32 a, p, end, init, pass;
	int k;
#define L(o) (*(const u32 *)(a + (o)))
#define PG(x) pages[((x) - KS_BASE) >> 17]
#define BIT(x) (1u << (((x) - KS_BASE) >> 12 & 31))
	for (pass = 0; pass < (pages ? 2u : 1u); pass++)
		for (a = KS_BASE; a < KS_BASE + KS_SIZE - 26; a += 2) {
			if (*(volatile u16 *)a != 0x4AFC || L(2) != a || L(14) - KS_BASE >= KS_SIZE - 1) continue;
			end = L(6); init = L(22);
			if (pass) {          /* a module left on (the hidden ones have no match word now): its pages stay */
				PG(a) &= ~BIT(a);
				if (init - KS_BASE < KS_SIZE) PG(init) &= ~BIT(init);
				continue;
			}
			for (k = 0; hidden[k] && !streq(hidden[k], (const char *)L(14)); k++) ;
			if (!hidden[k]) continue;
			*(volatile u16 *)a = 0;      /* no RT_MATCHWORD: exec does not see this module */
			puts_("[dev] ROM "); puts_(hidden[k]); puts_(" at "); hex(a, 6); puts_(" switched off\n");
			if (pages && init >= a && init < end && end - KS_BASE <= KS_SIZE)
				for (p = (a + 0xFFF) & ~0xFFFu; p + 0x1000 <= end; p += 0x1000) PG(p) |= BIT(p);
		}
#undef BIT
#undef PG
#undef L
}

/* The AROS ROM (boot/rom/aros/NOTICE.md): stage 2 makes kernel.resource's serial output (its DebugPutChar) jump to
 * cart.S aros_putc_slot ($F00008), which jumps here: the character on the cartridge's console, so that AROS's boot log
 * is seen from its first line, before vecs_init traps SERDAT. In a release build puts_ prints nothing and the
 * characters are dropped. */
int aros_putc(u32 c)
{
	char s[2];
	s[0] = (char)c; s[1] = 0;
	puts_(s);
	return 1;
}

/* ---- shared device framework (devs.h) ---- */
volatile u8 dev_lock;
static struct node *done_h, *done_t;

u32 ex(s32 lvo, u32 d0, u32 d1, u32 a0, u32 a1)
{
	u32 r[6] = { d0, d1, a0, a1, 0, 0 };
	return lvo_call(SYSBASE, lvo, r);
}
void dev_enter(void) { ex(-120, 0, 0, 0, 0); dev_lock = 1; }             /* Disable */
void dev_leave(void) { dev_lock = 0; ex(-126, 0, 0, 0, 0); }             /* Enable */
void dev_reply(void *m) { ex(-378, 0, 0, 0, (u32)m); }                   /* ReplyMsg */
void dev_finish(struct ioreq *io) { if (!(io->flags & IOF_QUICK)) dev_reply(io); }

int dev_unlink(void **head, void *io)
{
	for (; *head; head = (void **)*head)
		if (*head == io) { *head = NEXT(io); return 1; }
	return 0;
}

void dev_done(void *m)           /* tick context (IPL 6, dev_lock clear) */
{
	struct node *n = m;
	n->succ = 0;
	if (done_t) done_t->succ = n; else done_h = n;
	done_t = n;
	intreq |= 0x0008;        /* INTF_PORTS: vecs delivers it as an Amiga level 2 interrupt */
}

/* Replies run from a server on the PORTS chain (level 2), shared with cia.resource and anyone else, so
 * programs that take the AUDx interrupts over (SetIntVector: players, AHI's paula.audio) or switch them
 * off cannot stall the devices. Exec clears INTREQ PORTS after the chain; a request finished after this
 * server ran is raised again by the next tick (dev_tick). The server returns Z set (d0 = 0): the chain
 * goes on to the other servers. */
void __attribute__((used)) dev_int(void)
{
	struct node *n, *nx;
	dev_lock = 1; n = done_h; done_h = done_t = 0; dev_lock = 0;
	for (; n; n = nx) { nx = n->succ; dev_reply(n); }
}
extern void dev_srv(void);
__asm__(".text\n\t.even\ndev_srv:\n\tjsr dev_int\n\tmoveq #0,%d0\n\trts\n");

static struct { struct node n; u32 data; void (*code)(void); } dev_is;       /* struct Interrupt */
void dev_core_init(void)
{
	if (dev_is.code) return;
	dev_is.n.type = 2;       /* NT_INTERRUPT */
	dev_is.n.name = "Mac devices";
	dev_is.code = dev_srv;
	ex(-168, 3, 0, 0, (u32)&dev_is);                 /* AddIntServer(INTB_PORTS) */
	*(volatile u16 *)0x00DFF09A = 0x8008;            /* INTENA: PORTS on (cia.resource has it on already) */
}

u32 dev_add(const u32 *vectors, const char *name, const char *id, u32 size)
{
	u32 r[6] = { size, 0, (u32)vectors, 0, 0, 0 };   /* MakeLibrary(a0 vectors, a1 0, a2 0, d0 size, d1 0) */
	u32 base = lvo_call(SYSBASE, -84, r);
	if (!base) { puts_("[dev] MakeLibrary failed: "); puts_(name); puts_("\n"); return 0; }
	*(u8 *)(base + 8) = 3;                           /* ln_Type = NT_DEVICE */
	*(u32 *)(base + 10) = (u32)name;
	*(u8 *)(base + 14) = 0x06;                       /* LIBF_SUMUSED | LIBF_CHANGED */
	*(u16 *)(base + 20) = 40; *(u16 *)(base + 22) = 1;
	*(u32 *)(base + 24) = (u32)id;
	ex(-432, 0, 0, 0, base);                         /* AddDevice */
	return base;
}

void dev_tick(u32 via_clocks)    /* vecs.c: every VIA tick, IPL 6 */
{
	macser_rx();             /* SCC receive FIFOs -> ring buffers: lock-free, so also while dev_lock is held */
	if (done_h) intreq |= 0x0008;                    /* replies still waiting (see dev_int) */
	if (dev_lock) return;
	macaudio_tick(via_clocks);
	macser_tick(via_clocks);
}
