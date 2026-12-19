/* A new HFS volume: hfs_format of the port's libhfs (macfs/libhfs) on a partition of macscsi.device, with the C library
 * subset of the filesystem handler (macfs/libc.c) and its character tables (macfs/charset.c). libhfs writes block by
 * block, mostly one after the other (the erased nodes of the trees): they are gathered to BUFBLOCKS a command. libhfs
 * keeps a volume's structure and whole nodes on the stack, so it runs on one of its own. */
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include "hfs.h"
#include "os.h"
#include "macfs.h"
#include "machfs.h"

#define STACK 32768
#define BUFBLOCKS 128

void *g_sys, *g_dos, *g_pool;            /* macfs/amiga.h */
struct regs { u32 d0, d1, d2, a0, a1; };
u32 lcall(void *base, s32 lvo, struct regs *r);
int run_on_stack(int (*fn)(void), void *sss);
/* as in macfs/start.S, which has the handler's entry as well */
__asm__(
	"\t.globl\tlcall\n"
	"lcall:\n"
	"\tmovem.l\t%d2-%d7/%a2-%a6, -(%sp)\n"
	"\tmove.l\t48(%sp), %a6\n"
	"\tmove.l\t52(%sp), %d7\n"
	"\tmove.l\t56(%sp), %a5\n"
	"\tlea\t0(%a6, %d7.l), %a4\n"
	"\tmovem.l\t(%a5), %d0-%d2\n"
	"\tmovem.l\t12(%a5), %a0-%a1\n"
	"\tjsr\t(%a4)\n"
	"\tmovem.l\t(%sp)+, %d2-%d7/%a2-%a6\n"
	"\trts\n"
	/* fn() on the stack that the StackSwapStruct describes (exec.library StackSwap, LVO -732, A0) */
	"\t.globl\trun_on_stack\n"
	"run_on_stack:\n"
	"\tmovem.l\t%a2-%a3/%a6, -(%sp)\n"
	"\tmove.l\t16(%sp), %a3\n"
	"\tmove.l\t20(%sp), %a2\n"
	"\tmove.l\t4.w, %a6\n"
	"\tmove.l\t%a2, %a0\n"
	"\tjsr\t-732(%a6)\n"
	"\tjsr\t(%a3)\n"
	"\tmove.l\t%d0, %a3\n"
	"\tmove.l\t%a2, %a0\n"
	"\tjsr\t-732(%a6)\n"
	"\tmove.l\t%a3, %d0\n"
	"\tmovem.l\t(%sp)+, %a2-%a3/%a6\n"
	"\trts\n");
static u32 call(void *base, s32 lvo, u32 d0, u32 d1, u32 d2, u32 a0)
{
	struct regs r = { d0, d1, d2, a0, 0 };
	return lcall(base, lvo, &r);
}

/* seconds since 1978-01-01 (dos.library DateStamp, LVO -192: days, minutes, ticks of 1/50 s) */
u32 sys_time(void)
{
	s32 d[3];
	call(g_dos, -192, 0, (u32)d, 0, 0);
	return (u32)d[0] * 86400 + (u32)d[1] * 60 + (u32)d[2] / 50;
}

/* ---- libhfs's medium (libhfs/os.h): offsets and lengths in 512-byte blocks of the partition ---- */
static const struct mac_medium *med;
static u8 *buf;                          /* [BUFBLOCKS * 512]: blocks not written yet */
static u32 pos, at, held, done;          /* the next block; the first one in buf, how many; written so far */

static int flush(void)
{
	int bad = held && med->write(med->start + at, buf, held * 512);
	done += held;
	if (held && med->wrote) med->wrote(done / 2);
	held = 0;
	if (bad) { hfs_error = "error writing to medium"; errno = EIO; }
	return bad ? -1 : 0;
}
int os_open(void **priv, const char *path, int mode) { (void)path; (void)mode; *priv = (void *)med; pos = held = done = 0; return 0; }
int os_close(void **priv) { (void)priv; return flush(); }
int os_same(void **priv, const char *path) { (void)priv; (void)path; return 0; }
unsigned long os_seek(void **priv, unsigned long offset)
{
	(void)priv;
	pos = offset == (unsigned long)-1 ? med->count : (u32)offset;
	return pos;
}
unsigned long os_read(void **priv, void *to, unsigned long len)
{
	(void)priv;
	if (flush()) return (unsigned long)-1;
	if (pos > med->count || len > med->count - pos || med->read(med->start + pos, to, (u32)len * 512)) {
		hfs_error = "error reading from medium"; errno = EIO;
		return (unsigned long)-1;
	}
	pos += (u32)len;
	return len;
}
unsigned long os_write(void **priv, const void *from, unsigned long len)
{
	const u8 *p = from;
	unsigned long k;
	(void)priv;
	if (pos > med->count || len > med->count - pos) { hfs_error = "error writing to medium"; errno = EIO; return (unsigned long)-1; }
	for (k = 0; k < len; k++, pos++, p += 512) {
		if (held && (held == BUFBLOCKS || pos != at + held) && flush()) return (unsigned long)-1;
		if (!held) at = pos;
		memcpy(buf + held++ * 512, p, 512);
	}
	return len;
}

static char volume[MAC_NAME + 1];
static int format(void) { return hfs_format("", 0, 0, volume, 0, 0); }

void mac_init(void *sys, void *dos) { g_sys = sys; g_dos = dos; }

int mac_name(const char *name)
{
	char t[MAC_NAME + 1];
	return latin_to_mac(name, t, MAC_NAME);
}

int mac_format(const struct mac_medium *m, const char *name)
{
	struct { void *lower; u32 upper; void *pointer; } sss;           /* exec/tasks.h StackSwapStruct */
	int rc = -1;
	u8 *stack;
	if (latin_to_mac(name, volume, MAC_NAME)) return -1;
	med = m;
	if (!(g_pool = (void *)call(g_sys, -696, 1, 16384, 8192, 0))) return -1;     /* CreatePool: MEMF_PUBLIC */
	stack = malloc(STACK); buf = malloc(BUFBLOCKS * 512);
	if (stack && buf) {
		sss.lower = stack; sss.upper = (u32)stack + STACK; sss.pointer = stack + STACK;
		rc = run_on_stack(format, &sss);
	}
	call(g_sys, -702, 0, 0, 0, (u32)g_pool);                            /* DeletePool */
	return rc;
}
