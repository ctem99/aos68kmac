/* An image file as the device of a mount entry: Device = "SYS:Macintosh/Documents". open_dev (handler.c) asks here first when the name has a path in it. The
 * request looks like that of any disk; its device is a jump table of this file's, whose BeginIO reads and writes the file through dos.library, in the handler's own
 * process, and is done when it returns.
 *
 * The file is open for this handler alone while the disk is in the drive: from TD_CHANGESTATE to file_out (ACTION_INHIBIT), so that the program that keeps it
 * (macprog/documents.c) has it in between. Its journal, when a stop has left one (macprog/journal.h, name + ".journal"), is finished before the first block is read.
 * A file on a volume of this handler's own is refused: it would wait for itself. */
#include <exec/types.h>
#include <exec/io.h>
#include <exec/memory.h>
#include <exec/errors.h>
#include <devices/trackdisk.h>
#include <string.h>
#include "macfs.h"
#include "amiga.h"
static u32 dcall(s32 o, u32 a, u32 b, u32 c)
{
	register u32 d0 __asm("d0"); register u32 d1 __asm("d1") = a; register u32 d2 __asm("d2") = b; register u32 d3 __asm("d3") = c;
	register u32 a0 __asm("a0") = (u32)g_dos + (u32)o;
	__asm volatile ("move.l %%a6,-(%%sp)\n\tmove.l %5,%%a6\n\tjsr (%%a0)\n\tmove.l (%%sp)+,%%a6" : "=r"(d0), "+r"(d1), "+r"(a0) : "r"(d2), "r"(d3), "a"(g_dos) : "a1", "cc", "memory");
	return d0;
}
#define JD(o, a, b, c) dcall(o, a, b, c)
#include "../macprog/journal.h"
/* the vectors: Open -6 ... BeginIO -30, AbortIO -36 (exec/io.h, exec/libraries.h), each JMP to a function here */
struct filedev { u16 jmp[6][3]; struct Device dev; u32 fh, blocks; char name[60]; };
#define DEV(io) ((struct filedev *)((u8 *)(io)->io_Device - offsetof(struct filedev, dev)))
#ifndef offsetof
#define offsetof(t, m) __builtin_offsetof(t, m)
#endif

static void out(struct filedev *f) { if (f->fh) { jr_flush(f->fh); JD(-36, f->fh, 0, 0); f->fh = 0; } }
static int in(struct filedev *f)
{
	struct jr j; u32 *b, r = 0;
	if (f->fh) return 1;
	if (!(f->fh = jr_file(f->name))) return 0;
	if (*(void **)(*(u32 *)((f->fh << 2) + 8) + 16) == FindTask(0)) { out(f); return 0; }        /* mp_SigTask of the file's port */
	JD(-66, f->fh, 0, 1); f->blocks = JD(-66, f->fh, 0, -1) >> 9;
	strcpy(j.name, f->name); strcat(j.name, ".journal");
	if (!jr_open(&j)) {
		if ((b = AllocVec(JR_BUF, MEMF_PUBLIC))) { jr_scan(&j, b); r = jr_apply(&j, f->fh, b, 1); FreeVec(b); if (r) sys_lognum("image file, its journal:", r); }
		else r = 1;
		JD(-36, j.fh, 0, 0);
	}
	if (r == 1) { out(f); return 0; }
	return 1;
}
static __attribute__((used)) void fd_begin(struct IOStdReq *io)
{
	struct filedev *f = DEV(io); u32 at = io->io_Offset >> 9 | io->io_Actual << 23, hi = io->io_Actual; int w = 0;
	io->io_Error = 0; io->io_Flags |= IOF_QUICK;
	if (io->io_Command != 24 && io->io_Command != 25) at = io->io_Offset >> 9;
	(void)hi;
	switch (io->io_Command) {
	case 25: case CMD_WRITE: w = 1;                         /* fall through */
	case 24: case CMD_READ:
		if (!f->fh || (io->io_Offset | io->io_Length) & 511 || at + (io->io_Length >> 9) > f->blocks || jr_io(f->fh, w, at, io->io_Data, io->io_Length >> 9)) { io->io_Error = -1; io->io_Actual = 0; }
		else io->io_Actual = io->io_Length;
		break;
	case CMD_UPDATE: if (f->fh) jr_flush(f->fh); break;
	case TD_CHANGESTATE: io->io_Actual = !in(f); break;
	case TD_PROTSTATUS: case TD_CHANGENUM: case TD_MOTOR: case CMD_CLEAR: io->io_Actual = 0; break;
	case TD_GETGEOMETRY: {
		struct DriveGeometry *g = io->io_Data;
		memset(g, 0, sizeof *g);
		g->dg_SectorSize = 512; g->dg_TotalSectors = g->dg_Cylinders = f->blocks; g->dg_CylSectors = g->dg_Heads = g->dg_TrackSectors = 1; g->dg_BufMemType = MEMF_PUBLIC;
		break;
	}
	default: io->io_Error = IOERR_NOCMD;
	}
}
static __attribute__((used)) void fd_close(struct IOStdReq *io) { struct filedev *f = DEV(io); out(f); io->io_Device = 0; FreeVec(f); }
void fd_begin_a1(void), fd_close_a1(void), fd_none(void);
__asm(".text\nfd_begin_a1:\n\tmove.l %a1,-(%sp)\n\tjsr fd_begin\n\taddq.l #4,%sp\n\trts\nfd_close_a1:\n\tmove.l %a1,-(%sp)\n\tjsr fd_close\n\taddq.l #4,%sp\nfd_none:\n\tmoveq #0,%d0\n\trts\n");

/* 1: the name is a file's, and the request is open on it */
int file_dev(const char *name, struct IOStdReq *io)
{
	struct filedev *f; u32 i;
	void (*v[6])(void);
	if (!strchr(name, ':') || strlen(name) > 50 || !(f = AllocVec(sizeof *f, MEMF_PUBLIC | MEMF_CLEAR))) return 0;
	for (i = 0; i < 6; i++) v[i] = fd_none;
	v[1] = fd_begin_a1; v[4] = fd_close_a1;               /* the lowest is AbortIO, -36 */
	for (i = 0; i < 6; i++) { f->jmp[i][0] = 0x4EF9; f->jmp[i][1] = (u32)v[i] >> 16; f->jmp[i][2] = (u16)(u32)v[i]; }
	CacheClearU();
	strcpy(f->name, name);
	f->dev.dd_Library.lib_OpenCnt = 1;
	io->io_Device = &f->dev; io->io_Unit = 0; io->io_Error = 0;
	return 1;
}
/* the disk is out of the drive: nothing for a request of another device */
void file_out(struct IOStdReq *io) { if (io && *(u16 *)((u32)io->io_Device - 30) == 0x4EF9 && *(u32 *)((u32)io->io_Device - 28) == (u32)fd_begin_a1) out(DEV(io)); }
