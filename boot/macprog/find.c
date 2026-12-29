/* Which Mac OS: the ROM, by its words, and the System Folder. Every Mac volume there is is looked at, read only: the units of macscsi.device and the
 * image files named so far. The one that starts is taken; of several the user chooses one, and the choice stays in the settings (settings.h).
 *
 * What is read of a volume (IM = Inside Macintosh):
 *  - partition map: IM Devices, "Partition Map Entry": pmMapBlkCnt 4, pmPyPartStart 8, pmPartBlkCnt 12, pmParType 48
 *  - boot blocks and master directory block: IM Files p. 2-57 to 2-62: bbID 'LK', bbSysName 10; drSigWord 0, drCrDate 2, drNmAlBlks 18, drAlBlkSiz 20,
 *    drAlBlSt 28, drVN 36, drFndrInfo 92, drXTExtRec 134, drCTExtRec 150. drFndrInfo's first long is the System Folder's directory ID (Technical Note
 *    TN1150, finderInfo[0]); drEmbedSigWord 124 is 'H+' for the wrapper of an HFS Plus volume (the same note)
 *  - catalog and extents overflow file: B-trees of 512-byte nodes, IM Files p. 2-64 to 2-76
 *  - the System file's resource map: IM More Macintosh Toolbox p. 1-122 to 1-124; its resource 'vers' 1: IM Macintosh Toolbox Essentials p. 7-69 */
#include <exec/types.h>
#include <exec/io.h>
#include "macprog.h"
#include "find.h"
#include <exec/execbase.h>
#include <dos/dosextens.h>
#include <dos/filehandler.h>
#include <dos/dostags.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <intuition/gadgetclass.h>
#include <libraries/gadtools.h>
#include <libraries/asl.h>
u32 rom_from = ROM_AT;

/* ---- the shown texts */
enum { STARTABLE, NO_FOLDER, NO_BOOT, NO_SYSTEM, NO_FINDER, NO_68K, NO_ROM, NO_VERSION, HFS_PLUS, FAR, NO_READ, NO_VOLUME, NO_FILE,      /* the State column, by struct sys why */
	T_TITLE, T_USED, T_KEPT_GONE, T_NONE, T_NOTHING, T_NEEDED, T_COLUMNS, T_ROM, T_ROM_NOT, T_ROM_NONE, T_UNIT, T_CD, T_USE, T_IMAGE, T_AGAIN, T_CANCEL, T_ASL, T_NO_WINDOW, T_NOT_KEPT };
static const char *const text[] = {
	[STARTABLE] = "Startable", [NO_FOLDER] = "No startup System Folder", [NO_BOOT] = "No boot blocks", [NO_SYSTEM] = "No System file", [NO_FINDER] = "No Finder", [NO_68K] = "PowerPC code only",
	[NO_ROM] = "Not for this ROM", [NO_VERSION] = "Version not supported", [HFS_PLUS] = "HFS Plus volume", [FAR] = "Size not supported",
	[NO_READ] = "Not read (read error)", [NO_VOLUME] = "No Macintosh volume", [NO_FILE] = "Image file not found",
	[T_TITLE] = "Macintosh Software Support", [T_USED] = "Mac OS for Macintosh programs:", [T_KEPT_GONE] = "Mac OS used before not found. Mac OS for Macintosh programs:",
	[T_NONE] = "No startable Mac OS among the volumes examined:", [T_NOTHING] = "No Macintosh volume found.",
	[T_NEEDED] = "Required: System Folder for 68000 Macs (hard drive, CD-ROM, image file)",
	[T_COLUMNS] = "Volume                          Size  System   State",
	[T_ROM] = "ROM: version $%w, checksum $%x", [T_ROM_NOT] = "ROM: version $%w, checksum $%x, not supported", [T_ROM_NONE] = "ROM: none of a Macintosh found",
	[T_UNIT] = "macscsi.device, unit %d", [T_CD] = "CD-ROM drive",
	[T_USE] = "_Use", [T_IMAGE] = "_Image File...", [T_AGAIN] = "_Rescan", [T_CANCEL] = "_Cancel", [T_ASL] = "Image File",
	[T_NO_WINDOW] = "Not opened: the window for the choice of a Mac OS (no memory, or no gadtools.library 37)", [T_NOT_KEPT] = "Not written: ENVARC:" SET_FILE " (%s)",
};

/* ---- reading a volume */
struct sys {
	struct IOStdReq *io; u32 unit; struct image *img;        /* the unit, or the image file */
	u32 start, blocks;                       /* the volume's first block on the medium, its size */
	u32 made, id; u8 name[28];                   /* drCrDate and drVN: what a kept choice is known by */
	u8 vers[32]; u32 num;                    /* the System file's version: its short string, its number */
	u8 why;
	char file[256];                          /* the image file's name; "": a unit */
	char line[96]; struct Node node;         /* in the window */
};
static int blocks_in(const struct sys *s, u32 at, u32 n, u8 *to);         /* n blocks from the medium's block at on; 0: read */
extern const u8 mac_to_latin[128];       /* macfs/charset.c */
static u32 rom_version;                  /* the ROM's version word; 0: no ROM that this program knows */
static u32 be2(const u8 *p) { return p[0] << 8 | p[1]; }
static u32 be4(const u8 *p) { return be2(p) << 16 | be2(p + 2); }
static u8 node[512], sec[512], mdb[512];
struct fork { u32 id, len; u8 type, ext[12]; };             /* a fork: its file's ID, $00 data or $FF resources, its first three extents */
static u32 al_size, al_first;                             /* the volume's allocation blocks: blocks in one, the place of the first */

static int node_of(const struct sys *s, const struct fork *t, u32 n);
/* the medium's block with the fork's block b; 0: none */
static u32 place(const struct sys *s, const struct fork *f, u32 b)
{
	const u8 *e = f->ext; u32 a = b / al_size, at = 0, i, n, o, last; struct fork x;
	for (i = 0; i < 3; i++) { n = be2(e + i * 4 + 2); if (a < at + n) goto found; at += n; }
	if (f->id == 3) return 0;
	/* further extents: the extents overflow file, key: length 7, fork type, file ID, first allocation block;
	 * in order of file ID, type, block */
	x.id = 3; x.type = 0; for (i = 0; i < 12; i++) x.ext[i] = mdb[134 + i];
	if (node_of(s, &x, 0)) return 0;
	n = be4(node + 14 + 2);
	for (;;) {
		if (node_of(s, &x, n)) return 0;
		for (last = 0, i = 0; i < be2(node + 10); i++) {
			o = be2(node + 510 - i * 2); if (o > 490) return 0;
			if (be4(node + o + 2) != f->id ? be4(node + o + 2) > f->id : node[o + 1] != f->type ? node[o + 1] > f->type : be2(node + o + 6) > a) break;
			last = o;
		}
		if (!last) return 0;
		if (node[8] == 0) { n = be4(node + last + 8); continue; }
		if (node[8] != 0xFF || node[last + 1] != f->type || be4(node + last + 2) != f->id) return 0;
		at = be2(node + last + 6); e = node + last + 8;
		for (i = 0; i < 3; i++) { n = be2(e + i * 4 + 2); if (a < at + n) goto found; at += n; }
		return 0;
	}
found:
	return s->start + al_first + (be2(e + i * 4) + a - at) * al_size + b % al_size;
}
static int node_of(const struct sys *s, const struct fork *t, u32 n)
{
	u32 b = place(s, t, n);
	return !b || blocks_in(s, b, 1, node);
}
/* len bytes of a fork from off on */
static int bytes(const struct sys *s, const struct fork *f, u32 off, u32 len, u8 *to)
{
	static u32 held; static const struct sys *of;
	u32 b;
	if (off > f->len || len > f->len - off) return -1;
	for (of = 0; len; len--, off++) {
		if (!of || off / 512 != held) { b = place(s, f, off / 512); if (!b || blocks_in(s, b, 1, sec)) return -1; held = off / 512; of = s; }
		*to++ = sec[off % 512];
	}
	return 0;
}
static int same(const u8 *a, const u8 *b)                /* two Pascal strings, capitals or not */
{
	u32 i, x, y;
	for (i = 0; i <= a[0]; i++) {
		x = a[i]; y = b[i];
		if (i && x - 'a' < 26) x -= 32;
		if (i && y - 'a' < 26) y -= 32;
		if (x != y) return 0;
	}
	return 1;
}
/* the resource fork of the file name, or without a name of the Finder (type FNDR, creator MACS), in the directory dir: 0: found, 1: not there, -1: not read. The first record of a directory in the catalog is the
 * one with the empty name (its thread), then its files by name; key: length, 0, parent's ID, name */
static int file_in(const struct sys *s, u32 dir, const u8 *name, struct fork *f)
{
	struct fork c; u32 n, i, o, r, last, walk = 0;
	c.id = 4; c.type = 0; for (i = 0; i < 12; i++) c.ext[i] = mdb[150 + i];
	if (node_of(s, &c, 0)) return -1;
	n = be4(node + 14 + 2);
	for (;;) {
		if (node_of(s, &c, n) || walk++ > 20000) return -1;
		if (node[8] == 0) {                             /* an index node: the last key not behind (dir, "") */
			for (last = 14, i = 0; i < be2(node + 10); i++) {
				o = be2(node + 510 - i * 2); if (o > 470) return -1;
				if (be4(node + o + 2) > dir || (be4(node + o + 2) == dir && node[o + 6])) break;
				last = o;
			}
			n = be4(node + last + 1 + node[last]); continue;
		}
		if (node[8] != 0xFF) return -1;
		for (i = 0; i < be2(node + 10); i++) {
			o = be2(node + 510 - i * 2); if (o > 490) return -1;
			if (!node[o] || be4(node + o + 2) < dir) continue;
			if (be4(node + o + 2) > dir) return 1;
			r = (o + 1 + node[o] + 1) & ~1;
			if (node[r] == 2 && r <= 512 - 14 - 102 && (name ? same(node + o + 6, name) : be4(node + r + 4) == 0x464E4452 && be4(node + r + 8) == 0x4D414353)) {      /* a file record: filUsrWds 4, filFlNum 20, filRLgLen 36, filRExtRec 86 */
				f->id = be4(node + r + 20); f->type = 0xFF; f->len = be4(node + r + 36);
				for (o = 0; o < 12; o++) f->ext[o] = node[r + 86 + o];
				return 0;
			}
		}
		if (!(n = be4(node))) return 1;
	}
}
/* the System file: its version, and whether it is for this machine. ROM patches are in resources of the type 'PTCH', number 0 for every ROM, the others by the ROM's
 * version (IM Volume V, "System Resource File", Patches). System files for PowerPC Macs alone have none with the number 0; one from before a ROM has none for it */
static u8 system_file(struct sys *s, const struct fork *f)
{
	u8 h[16], t[12]; u32 data, map, list, n, i, k, refs, id, type; int every = 0, ours = 0, found = 0;
	if (bytes(s, f, 0, 16, h)) return NO_READ;
	data = be4(h); map = be4(h + 4);
	if (bytes(s, f, map + 24, 2, t)) return NO_READ;
	list = map + be2(t);
	if (bytes(s, f, list, 2, t)) return NO_READ;
	for (n = (be2(t) + 1) & 0xFFFF, i = 0; i < n; i++) {
		if (bytes(s, f, list + 2 + i * 8, 8, t)) return NO_READ;
		type = be4(t);
		if (type != 0x76657273 && type != 0x50544348) continue;      /* 'vers', 'PTCH' */
		refs = list + be2(t + 6);
		for (k = be2(t + 4) + 1; k--; refs += 12) {
			if (bytes(s, f, refs, 12, t)) return NO_READ;
			id = be2(t);
			if (type == 0x50544348) { if (!id) every = 1; if (id == rom_version) ours = 1; continue; }
			if (id != 1) continue;
			id = data + (be4(t + 4) & 0xFFFFFF) + 4;
			if (bytes(s, f, id, 7, h)) return NO_READ;
			s->num = be4(h); if (h[6] > 31) h[6] = 31;
			s->vers[0] = h[6];
			if (bytes(s, f, id + 7, h[6], s->vers + 1)) return NO_READ;
			found = 1;
		}
	}
	if (!every) return NO_68K;
	if (!ours && rom_version) return NO_ROM;
	/* the version numbers that this program starts: the places where a System asks the ROM or a chip for what rom.c, trap.c and the drivers do not give yet are known for these */
	return found && s->num >> 16 == 0x0761 ? STARTABLE : NO_VERSION;
}
/* the volume at s->start: name, date and size; 0: it is none */
static int volume_at(struct sys *s)
{
	u32 i;
	s->why = NO_READ; s->made = 0; s->name[0] = s->vers[0] = 0;
	if (blocks_in(s, s->start + 2, 1, mdb)) return 1;
	if (be2(mdb) == 0x482B || be2(mdb) == 0x4858) { s->why = HFS_PLUS; s->made = be4(mdb + 16); s->blocks = be4(mdb + 40) / 512 * be4(mdb + 44); return 1; }      /* 'H+', 'HX': TN1150 "Volume Header": createDate, blockSize, totalBlocks */
	if (be2(mdb) != 0x4244) return 0;
	al_size = be4(mdb + 20) / 512; al_first = be2(mdb + 28);
	if (!al_size) return 1;
	s->made = be4(mdb + 2); s->id = volume_id(mdb); s->blocks = al_first + be2(mdb + 18) * al_size + 2;
	for (i = 0; i <= mdb[36] && i < 28; i++) s->name[i] = mdb[36 + i];
	if (s->name[0] > 27) s->name[0] = 27;
	s->why = be2(mdb + 124) == 0x482B ? HFS_PLUS : STARTABLE;
	return 1;
}
/* what volume_at has read last: its System Folder */
static void folder_of(struct sys *s)
{
	static const u8 usual[] = "\6System"; u32 dir = be4(mdb + 92), i; u8 file[16]; struct fork f; int r;
	if (s->why != STARTABLE) return;
	if (!dir) { s->why = NO_FOLDER; return; }
	if (blocks_in(s, s->start, 1, sec)) { s->why = NO_READ; return; }
	r = be2(sec) == 0x4C4B;                                  /* 'LK' */
	for (i = 0; i < 16; i++) file[i] = r && sec[10] && sec[10] < 16 ? sec[10 + i] : i < 7 ? usual[i] : 0;
	i = file_in(s, dir, file, &f);
	if (i) { s->why = i == 1 ? NO_SYSTEM : NO_READ; return; }
	s->why = system_file(s, &f);
	if (s->why == STARTABLE && !r) s->why = NO_BOOT;
	if (s->why == STARTABLE && (i = file_in(s, dir, 0, &f))) s->why = i == 1 ? NO_FINDER : NO_READ;      /* shell.c takes its place */
	/* the Mac's driver takes a position in the volume of 32 bits (disk.c), wherever on the disk the volume lies; image_dos a signed one in the file */
	if (s->why == STARTABLE && (s->file[0] ? s->start + s->blocks > 0x400000u : s->blocks > 0x7FFFFFu)) s->why = FAR;
}

/* ---- the media: units of macscsi.device (cart/scsi.c: 8 to 15 a volume each, 7 the first CD-ROM drive, 16 to 19 image files of the Early Startup Control, 0 to 6 by
 * SCSI ID) and image files */
#define MANY 28
#define UNITS 20
static struct sys *all;                                       /* MANY of them */
static u32 sys_n;
static struct MsgPort *port;
static struct IOStdReq *ios[UNITS];
static char images[8][256]; static u32 images_n;           /* the image files named, kept ones and new ones */
static struct image *used;                                    /* the taken image file: open until the end */
/* An image file. A seek of the FastFileSystem goes through the file's extension blocks one by one, some 7000 for 256 MB, so its data blocks are looked up once and
 * read from the drive itself, as drives/drives.c does for hard disk images. The file stays open meanwhile, which keeps others from writing it. Any other
 * filesystem or block size: by dos.library */
struct run { u32 at, on; };                                   /* from the file's block at on: the drive's block on, up to the next run's at */
struct image { u32 fh, blocks, n, max; struct run *run; struct IOStdReq *io; };
static s32 image_dos(const struct image *m, u32 off, u32 len, u32 to) { return dos(-66, m->fh, off, -1) == -1 || dos(-42, m->fh, to, len) != len ? -36 : 0; }      /* Seek, Read */
static int drive_read(struct IOStdReq *d, u32 at, u32 n, u32 to)
{
	d->io_Command = at >> 23 ? 24 : 2; d->io_Actual = at >> 23; d->io_Offset = at << 9; d->io_Length = n * 512; d->io_Data = (APTR)to;       /* TD_READ64, CMD_READ */
	return exec(-456, 0, 0, 0, (u32)d) != 0;
}
s32 image_read(const struct image *m, u32 off, u32 len, u32 to)
{
	u32 b = off / 512, n = len / 512, lo, hi, k;
	if (!m->run || (off | len) & 511) return image_dos(m, off, len, to);
	if (b > m->blocks || n > m->blocks - b) return -36;
	while (n) {
		for (lo = 0, hi = m->n; hi - lo > 1; ) { k = (lo + hi) / 2; if (m->run[k].at <= b) lo = k; else hi = k; }
		k = (lo + 1 < m->n ? m->run[lo + 1].at : m->blocks) - b;
		if (k > n) k = n;
		if (drive_read(m->io, m->run[lo].on + b - m->run[lo].at, k, to)) return -36;
		b += k; n -= k; to += k * 512;
	}
	return 0;
}
static void runs_free(struct image *m)
{
	if (m->run) FreeMem(m->run, m->max * sizeof *m->run);
	if (m->io) { if (m->io->io_Device) exec(-450, 0, 0, 0, (u32)m->io); exec(-660, 0, 0, (u32)m->io, 0); }
	m->run = 0; m->io = 0; m->n = m->max = 0;
}
/* the data blocks: the tables of the file's header block and its extension blocks: longs 77 down, their number in long 2, the next block in long 126 */
static void runs_make(struct image *m)
{
	static u32 b[128], c[128]; struct FileLock *l; struct DosList *dl; struct FileSysStartupMsg *f = 0; struct DosEnvec *e = 0; char name[64];
	u32 lock = dos(-372, m->fh, 0, 0), key, i, first, seen, size, *own; struct MsgPort *to; const u8 *q;      /* DupLockFromFH */
	if (!lock) return;
	l = (void *)(lock << 2); key = l->fl_Key; to = l->fl_Task;
	for (dl = (void *)dos(-654, 5, 0, 0); (dl = (void *)dos(-690, (u32)dl, 5, 0)); )                          /* LockDosList, NextDosEntry: LDF_DEVICES, LDF_READ */
		if (dl->dol_Task == to && dl->dol_misc.dol_handler.dol_Startup > 0xFFF) { f = (void *)(dl->dol_misc.dol_handler.dol_Startup << 2); break; }
	if (f && f->fssm_Environ && f->fssm_Device) {
		e = (void *)(f->fssm_Environ << 2); q = (u8 *)(f->fssm_Device << 2);
		for (i = 0; i < q[0] && i < 63; i++) name[i] = q[1 + i];
		name[i] = 0;
		if (e->de_TableSize < 16 || e->de_SizeBlock != 128 || e->de_SectorPerBlock != 1 || (e->de_DosType != 0x444F5301 && e->de_DosType != 0x444F5303 && e->de_DosType != 0x444F5305)) e = 0;
	}
	if (e) first = e->de_LowCyl * e->de_Surfaces * e->de_BlocksPerTrack;
	dos(-660, 5, 0, 0);                                                                              /* UnLockDosList */
	dos(-90, lock, 0, 0);
	if (!e || !(m->io = (void *)exec(-654, sizeof *m->io, 0, (u32)port, 0))) return;
	if (lc(SysBase, -444, f->fssm_Unit, f->fssm_Flags, 0, 0, (u32)name, (u32)m->io, 0, 0)) { m->io->io_Device = 0; goto no; }
	lc(DOSBase, -240, 0, (u32)to, 27, 0, 0, 0, 0, 0);                                                  /* DoPkt: ACTION_FLUSH */
	for (own = &key, seen = 0, size = 0; *own; own = b + 126) {
		u32 k = *own;
		if (drive_read(m->io, first + k, 1, (u32)b) || b[0] != (seen ? 16 : 2) || (!seen && b[1] != k) || b[2] > 72 || b[127] != 0xFFFFFFFD) goto no;       /* T_LIST, T_SHORT; ST_FILE */
		if (!seen) size = b[81];
		for (i = 0; i < b[2]; i++, seen++) {
			u32 on = first + b[77 - i];
			if (m->n && m->run[m->n - 1].on + seen - m->run[m->n - 1].at == on) continue;
			if (m->n == m->max) {
				u32 max = m->max ? m->max * 2 : 256; struct run *new = (void *)AllocMem(max * sizeof *new, 1);
				if (!new) goto no;
				for (k = 0; k < m->n; k++) new[k] = m->run[k];
				if (m->run) FreeMem(m->run, m->max * sizeof *new);
				m->run = new; m->max = max;
			}
			m->run[m->n].at = seen; m->run[m->n++].on = on;
		}
	}
	m->blocks = size / 512;
	if (!m->n || seen < m->blocks || m->blocks < 3) goto no;
	/* the same block both ways */
	if (image_dos(m, 1024, 512, (u32)c) || image_read(m, 1024, 512, (u32)b)) goto no;
	for (i = 0; i < 128; i++) if (b[i] != c[i]) goto no;
	mlog("image file: %d blocks in %d runs\n", m->blocks, m->n);
	return;
no:
	runs_free(m);
}
static void image_close(struct image *m) { runs_free(m); dos(-36, m->fh, 0, 0); FreeMem(m, sizeof *m); }
static struct image *image_open(const char *file)
{
	struct image *m = (void *)AllocMem(sizeof *m, 0x10001);
	if (!m) return 0;
	if (!(m->fh = dos(-30, (u32)file, 1005, 0))) { FreeMem(m, sizeof *m); return 0; }
	runs_make(m);
	return m;
}
static int blocks_in(const struct sys *s, u32 at, u32 n, u8 *to)
{
	struct IOStdReq *d = s->io;
	if (s->img) return image_read(s->img, at * 512, n * 512, (u32)to);
	return drive_read(d, at, n, (u32)to);
}
/* the volumes of one medium into the list: those of its partition map, or the one that it is; m: the medium, the rest of it empty */
static u32 medium(const struct sys *m, int whole)
{
	u32 i, n = 1, k, was = sys_n; struct sys *s; static u8 map[512];
	for (i = 1; i <= n && i < 64 && sys_n < MANY; i++) {
		if (blocks_in(m, i, 1, map) || be2(map) != 0x504D) break;
		n = be4(map + 4);
		for (k = 0; k < 9 && map[48 + k] == "Apple_HFS"[k]; k++) ;
		if (k < 9 || (map[57] && map[57] != 'X')) continue;
		s = all + sys_n; *s = *m; s->start = be4(map + 8);
		if (volume_at(s)) { sys_n++; if (whole) folder_of(s); }
	}
	if (i == 1 && sys_n < MANY) { s = all + sys_n; *s = *m; s->start = 0; if (volume_at(s) && (s->made || s->why != NO_READ)) { sys_n++; if (whole) folder_of(s); } }
	return sys_n - was;
}
static struct IOStdReq *unit_open(u32 u)
{
	u32 k, g[8]; struct IOStdReq *d;
	if (ios[u]) return ios[u];
	if (!(d = (void *)exec(-654, sizeof *d, 0, (u32)port, 0))) return 0;       /* CreateIORequest */
	if (lc(SysBase, -444, u, 0, 0, 0, (u32)"macscsi.device", (u32)d, 0, 0)) { exec(-660, 0, 0, (u32)d, 0); return 0; }
	ios[u] = d;
	/* a unit from 8 on without a volume of its own is the CD-ROM drive again; of 0 to 6 only further CD-ROM drives are looked at, the hard drives' volumes have units */
	for (k = 0; k < UNITS; k++) if (k != u && ios[k] && ios[k]->io_Unit == d->io_Unit) goto no;
	if (u < 7) { d->io_Command = 22; d->io_Data = (APTR)g; d->io_Length = 32; if (exec(-456, 0, 0, 0, (u32)d) || g[0] <= 512) goto no; }                  /* TD_GETGEOMETRY */
	return d;
no:
	exec(-450, 0, 0, 0, (u32)d); exec(-660, 0, 0, (u32)d, 0); ios[u] = 0;
	return 0;
}
static void media_close(void)
{
	u32 i;
	for (i = 0; i < sys_n; i++) if (all[i].img && all[i].img != used && (!i || all[i].img != all[i - 1].img)) image_close(all[i].img);
	sys_n = 0;
	for (i = 0; i < UNITS; i++) if (ios[i]) { exec(-450, 0, 0, 0, (u32)ios[i]); exec(-660, 0, 0, (u32)ios[i], 0); ios[i] = 0; }
}
static void copy_text(char *d, const char *s, u32 max) { while (max-- > 1 && *s) *d++ = *s++; *d = 0; }
static void image_add(const char *file, int whole)
{
	static struct sys m; u32 i;
	for (i = 0; i < sys_n; i++) if (all[i].file[0]) { const char *a = file, *b = all[i].file; while (*a && *a == *b) a++, b++; if (*a == *b) return; }
	if (sys_n >= MANY) return;
	m.unit = NO_UNIT; copy_text(m.file, file, sizeof m.file);
	m.img = image_open(m.file);
	if (m.img && medium(&m, whole)) return;
	if (m.img) image_close(m.img);
	all[sys_n] = m; all[sys_n].why = m.img ? NO_VOLUME : NO_FILE; all[sys_n++].img = 0;
}

/* ---- the choice, kept in the settings: SYSTEM= the volume's date in hexadecimal and its name, PLACE= its unit or image file, IMAGE= an image file named */
static u32 kept_made; static const char *kept_name, *kept_place;
static u32 length(const char *s) { u32 n = 0; while (s[n]) n++; return n; }
static char *number(char *d, u32 v, u32 base) { char t[12]; int n = 0; do { t[n++] = "0123456789ABCDEF"[v % base]; v /= base; } while (v); while (n) *d++ = t[--n]; *d = 0; return d; }
static int alike(const char *a, const char *b) { while (*a && *a == *b) a++, b++; return *a == *b; }
static void image_name(const char *s)
{
	u32 i;
	for (i = 0; i < images_n; i++) if (alike(images[i], s)) return;
	if (images_n == 8) { for (i = 0; i < 7; i++) copy_text(images[i], images[i + 1], 256); images_n--; }        /* the oldest goes */
	copy_text(images[images_n++], s, 256);
}
static void kept_read(const struct settings *s)
{
	static char name[64], where_[256]; const char *v; u32 i;
	kept_made = images_n = 0; kept_name = kept_place = 0;
	if (!s) return;
	if ((v = settings_line(s, LINE_SYSTEM, 0))) {
		for (; *v && *v != ' '; v++) kept_made = kept_made << 4 | ((*v > '9' ? *v - 'A' + 10 : *v - '0') & 15);
		if (*v) v++;
		copy_text(name, v, sizeof name); kept_name = name;
	}
	if ((v = settings_line(s, LINE_PLACE, 0))) { copy_text(where_, v, sizeof where_); kept_place = where_; }
	for (i = 0; (v = settings_line(s, LINE_IMAGE, i)); i++) image_name(v);
}
static void place_of(const struct sys *s, char *d) { if (s->file[0]) copy_text(d, s->file, 256); else number(d, s->unit, 10); }
static int is_kept(const struct sys *s)
{
	u32 i;
	if (!kept_name || s->made != kept_made || !s->made) return 0;
	for (i = 0; i < s->name[0]; i++) if (kept_name[i] != (char)s->name[1 + i]) return 0;
	return !kept_name[i];
}
static int room;
static void write_down(struct settings *to, void *u)      /* the volume u is the chosen one (0: none) and the image files listed are named; room: all of it fitted */
{
	static char b[256]; const struct sys *s = u; char *p; u32 i;
	if (s) {
		p = number(b, s->made, 16); *p++ = ' ';
		for (i = 0; i < s->name[0]; i++) *p++ = s->name[1 + i];
		*p = 0; room &= settings_put(to, LINE_SYSTEM, b);
		place_of(s, b); room &= settings_put(to, LINE_PLACE, b);
	}
	for (i = 0; i < sys_n; i++) if (all[i].file[0]) room &= settings_list(to, LINE_IMAGE, all[i].file, all[i].why != NO_VOLUME && all[i].why != NO_FILE);
}

/* ---- the search */
/* every medium, or the one place alone */
static void scan(int whole, const char *place)
{
	static const u8 order[UNITS] = { 8, 9, 10, 11, 12, 13, 14, 15, 7, 16, 17, 18, 19, 0, 1, 2, 3, 4, 5, 6 };
	static struct sys m; u32 i, n = 0; const char *p = place;
	media_close();
	if (p && *p) { for (; *p >= '0' && *p <= '9'; p++) n = n * 10 + *p - '0'; if (*p) { image_add(place, whole); return; } }
	unit_open(7);                                  /* first: other units are compared with it */
	for (i = 0; i < UNITS; i++) if (!place || n == order[i]) if ((m.io = unit_open(order[i]))) { m.unit = order[i]; medium(&m, whole); }
	if (!place) for (i = 0; i < images_n; i++) image_add(images[i], whole);
}
/* the ROM: the machine's own, where this port runs (macscsi.device is its). */
static void rom_look(void)
{
	exec(-132, 0, 0, 0, 0);                                                                     /* Forbid */
	rom_from = exec(-276, 0, 0, (u32)&((struct ExecBase *)SysBase)->DeviceList, (u32)"macscsi.device") ? ROM_AT : 0;      /* FindName */
	exec(-138, 0, 0, 0, 0);
	/* rom.c asks for the same two before the words at its places */
	rom_version = rom_from && L(rom_from + 8) == 0x067C4EFA && L(rom_from + 0x3718 + 0x10) == 0xDC000505 ? W(rom_from + 8) : 0;
}

/* ---- the list: the volumes with what was read of them */
#define COLS 75
static struct List list;
static char *pad(char *d, const char *s, u32 n) { while (n && *s) *d++ = *s++, n--; while (n--) *d++ = ' '; *d = 0; return d; }
static char *latin(char *d, const u8 *s, u32 n) { u32 i; for (i = 0; i < n; i++) *d++ = i >= s[0] ? ' ' : s[1 + i] & 0x80 ? mac_to_latin[s[1 + i] & 0x7F] : s[1 + i] < 32 ? '_' : s[1 + i]; *d = 0; return d; }
static void lines(void)
{
	u32 i, k; char *p, t[12]; struct sys *s;
	list.lh_Head = (struct Node *)&list.lh_Tail; list.lh_Tail = 0; list.lh_TailPred = (struct Node *)&list.lh_Head;
	for (i = 0; i < sys_n; i++) {
		s = all + i;
		if (s->name[0]) p = latin(s->line, s->name, 28);
		else p = pad(s->line, s->file[0] ? (char *)dos(-870, (u32)s->file, 0, 0) : "", 28);               /* FilePart */
		if (s->why == NO_VOLUME || s->why == NO_FILE) p = pad(p, "", 8);
		else { number(t, s->blocks / 2048, 10); for (k = length(t); k < 5; k++) *p++ = ' '; p = pad(p, t, length(t)); p = pad(p, " MB", 3); }
		p = pad(p, "", 2); p = latin(p, s->vers, 8); *p++ = ' ';
		copy_text(p, text[s->why], 28);
		s->node.ln_Name = s->line;
		exec(-246, 0, 0, (u32)&list, (u32)&s->node);                               /* AddTail */
	}
}
static void format(char *d, const char *f, u32 a, u32 b)     /* %x: 8 hexadecimal digits, %w: 4; %d */
{
	u32 v[2] = { a, b }, n = 0; s32 k;
	for (; *f; f++) {
		if (*f != '%') { *d++ = *f; continue; }
		if (*++f == 'd') d = number(d, v[n], 10);
		else for (k = *f == 'x' ? 28 : 12; k >= 0; k -= 4) *d++ = "0123456789ABCDEF"[v[n] >> k & 15];
		n++;
	}
	*d = 0;
}
static void place_text(const struct sys *s, char *t, u32 max)
{
	if (s->file[0]) copy_text(t, s->file, max); else if (s->unit == 7) copy_text(t, text[T_CD], max); else format(t, text[T_UNIT], s->unit, 0);
}
static const char *rom_text(void)
{
	static char rom[COLS + 1];
	if (rom_from) format(rom, text[rom_version ? T_ROM : T_ROM_NOT], W(rom_from + 8), L(rom_from)); else copy_text(rom, text[T_ROM_NONE], sizeof rom);
	return rom;
}
#ifdef PREFS
const char *const systems_columns = "Volume                          Size  System   State";
int systems_open(void)
{
	rom_look();
	port = (void *)exec(-666, 0, 0, 0, 0); all = (void *)AllocMem(MANY * sizeof *all, 0x10001);
	return port && all;
}
void systems_scan(const struct settings *s) { kept_read(s); scan(1, 0); lines(); }
int systems_image(const char *file) { u32 was = sys_n; if (was == MANY) return -1; image_name(file); image_add(file, 1); lines(); return sys_n > was ? (int)was : -1; }
struct List *systems_list(void) { return &list; }
u32 systems_n(void) { return sys_n; }
int systems_ready(void) { return rom_version != 0; }
s32 systems_chosen(const struct settings *s)
{
	u32 i; s32 at = -1; static char p[256];
	kept_read(s);
	for (i = 0; i < sys_n; i++) if (is_kept(all + i)) { place_of(all + i, p); if (at < 0 || (kept_place && alike(p, kept_place))) at = i; }
	return at;
}
int systems_startable(s32 n) { return n >= 0 && n < (s32)sys_n && all[n].why == STARTABLE && rom_version; }
const char *systems_place(s32 n) { static char t[256]; t[0] = 0; if (n >= 0 && n < (s32)sys_n) place_text(all + n, t, sizeof t); return t; }
const char *systems_rom(void) { return rom_text(); }
int systems_choose(struct settings *s, s32 n) { room = 1; write_down(s, n < 0 ? 0 : all + n); return room; }
s32 systems_volume(u32 id) { u32 i; for (i = 0; i < sys_n; i++) if (all[i].made && all[i].id == id) return i; return -1; }
const char *systems_name(s32 n) { static char t[32]; char *p; t[0] = 0; if (n >= 0 && n < (s32)sys_n) { p = latin(t, all[n].name, all[n].name[0]); *p = 0; } return t; }
int systems_blocks(void *u, u32 block, u32 n, void *to) { const struct sys *s = all + (s32)u; return blocks_in(s, s->start + block, n, to); }
void systems_close(void)
{
	media_close();
	if (all) FreeMem(all, MANY * sizeof *all);
	if (port) exec(-672, 0, 0, (u32)port, 0);
	all = 0; port = 0;
}
#endif
#ifndef PREFS
static struct sys *kept_one(void)              /* the kept choice, where it was or anywhere, still startable; 0: gone */
{
	u32 i, turn; const u32 no_rom = !rom_version;
	if (!kept_name || !kept_place || no_rom) return 0;
	for (turn = 0; turn < 2; turn++) {
		scan(0, turn ? 0 : kept_place);
		for (i = 0; i < sys_n; i++) if (is_kept(all + i)) { volume_at(all + i); folder_of(all + i); if (all[i].why == STARTABLE) return all + i; }
	}
	return 0;
}
/* place 0: the Mac OS; place 1: the volume of the first program or document named that lies on another one */
static void take(const struct sys *s)
{
	u32 i, u;
	mlog("Mac OS: volume %s, System %s, unit %d, block %d of %s\n", s->name + 1, s->vers + 1, s->unit, s->start, s->file[0] ? s->file : "macscsi.device");
	vols[0].unit = s->unit; vols[0].image = used = s->img; vols[0].off = s->start; vols[0].blocks = s->blocks;
	for (i = 0; i < 32; i++) if ((u = shell_unit(i)) != NO_UNIT && u != s->unit) { vols[1].unit = u; break; }
}
/* ---- the window: one is chosen */
#define GT(o, d, a0, a1, a2, a3)  lc(GadToolsBase, o, d, 0, 0, 0, (u32)(a0), (u32)(a1), (u32)(a2), (u32)(a3))
#define IN(o, d, a0, a1, a2, a3)  lc(IntuitionBase, o, d, 0, 0, 0, (u32)(a0), (u32)(a1), (u32)(a2), (u32)(a3))
#define ROWS 8
enum { G_LIST = 1, G_USE, G_IMAGE, G_AGAIN, G_CANCEL };
static void *GadToolsBase;
static struct Window *win; static struct Gadget *g_list, *g_use, *g_place, *g_head;
static s32 cur; static char where[COLS + 1];
static void set(struct Gadget *g, u32 tag, u32 v, u32 tag2, u32 v2)
{
	struct TagItem t[3] = { { tag, v }, { tag2, v2 }, { TAG_END, 0 } };
	GT(-42, 0, g, win, 0, t);
}
static int startable(void) { u32 i; int n = 0; for (i = 0; i < sys_n; i++) n += all[i].why == STARTABLE; return n; }
static void point(s32 n)                       /* the line n is the chosen one */
{
	char t[280]; const struct sys *s;
	cur = sys_n ? n < 0 ? 0 : n >= (s32)sys_n ? (s32)sys_n - 1 : n : -1;
	t[0] = 0;
	if (cur >= 0) {
		s = all + cur; place_text(s, t, sizeof t);
		set(g_list, GTLV_Selected, cur, ((struct Library *)GadToolsBase)->lib_Version >= 39 ? GTLV_MakeVisible : GTLV_Top, cur);
	}
	pad(where, t, COLS); set(g_place, GTTX_Text, (u32)where, TAG_IGNORE, 0);
	set(g_use, GA_Disabled, cur < 0 || all[cur].why != STARTABLE || !rom_version, TAG_IGNORE, 0);
}
/* the list anew; the first startable one is proposed, or the one kept, or the one at */
static void show(s32 at)
{
	static char head[COLS + 1]; u32 i; int n = startable();
	lines();
	set(g_list, GTLV_Labels, (u32)&list, TAG_IGNORE, 0);
	pad(head, text[!sys_n ? T_NOTHING : !n || !rom_version ? T_NONE : at == -2 ? T_KEPT_GONE : T_USED], COLS);
	set(g_head, GTTX_Text, (u32)head, TAG_IGNORE, 0);
	if (at < 0) {
		for (at = i = 0; i < sys_n; i++) if (all[i].why == STARTABLE) { at = i; break; }
		for (i = 0; i < sys_n; i++) if (is_kept(all + i)) { at = i; if (all[i].why == STARTABLE) break; }
	}
	point(at);
}
static void busy(int on)
{
	struct TagItem t[2] = { { WA_BusyPointer, 1 }, { TAG_END, 0 } };
	if (((struct Library *)IntuitionBase)->lib_Version >= 39) IN(-816, 0, win, on ? t : 0, 0, 0);          /* SetWindowPointerA */
}
static void list_off(void) { set(g_list, GTLV_Labels, ~0u, TAG_IGNORE, 0); }
static void ask_image(void)
{
	void *AslBase = (void *)exec(-552, 37, 0, 0, (u32)"asl.library"); struct FileRequester *fr; static char path[256]; u32 was = sys_n, lock;
	struct TagItem t[] = { { ASLFR_Window, (u32)win }, { ASLFR_TitleText, (u32)text[T_ASL] }, { TAG_END, 0 } };
	if (!AslBase) return;
	if ((fr = (void *)lc(AslBase, -48, ASL_FileRequest, 0, 0, 0, (u32)t, 0, 0, 0))) {
		if (lc(AslBase, -60, 0, 0, 0, 0, (u32)fr, 0, 0, 0) && fr->fr_File[0]) {
			copy_text(path, (char *)fr->fr_Drawer, sizeof path);
			if (dos(-882, (u32)path, (u32)fr->fr_File, sizeof path)) {                         /* AddPart */
				if ((lock = dos(-84, (u32)path, -2, 0))) { dos(-402, lock, (u32)path, sizeof path); dos(-90, lock, 0, 0); }      /* Lock, NameFromLock: the whole path; UnLock */
				list_off(); busy(1); image_name(path); image_add(path, 1); busy(0);
				show(sys_n > was ? (s32)was : cur);
			}
		}
		lc(AslBase, -54, 0, 0, 0, 0, (u32)fr, 0, 0, 0);
	}
	exec(-414, 0, 0, 0, (u32)AslBase);
}
static const char *choose(int gone, struct sys **to)     /* *to: the chosen one, 0: none */
{
	static struct TextAttr topaz8 = { (STRPTR)"topaz.font", 8, 0, 0 };
	const char *rom = rom_text(); struct Screen *scr; struct Gadget *first = 0, *g; struct NewGadget ng; void *vi = 0; u32 i, x, y, h; int done = 0;
	const char *bad = text[T_NO_WINDOW];
	*to = 0; win = 0;
	if (!(GadToolsBase = (void *)exec(-552, 37, 0, 0, (u32)"gadtools.library"))) return bad;
	if (!(scr = (void *)IN(-510, 0, 0, 0, 0, 0))) goto end;                                        /* LockPubScreen */
	vi = (void *)GT(-126, 0, scr, 0, 0, 0); g = (void *)GT(-114, 0, &first, 0, 0, 0);                 /* GetVisualInfoA, CreateContext */
	x = scr->WBorLeft + 6; y = scr->WBorTop + scr->Font->ta_YSize + 1 + 4;
	for (i = 0; i < sizeof ng; i++) ((u8 *)&ng)[i] = 0;
	ng.ng_TextAttr = &topaz8; ng.ng_VisualInfo = vi; ng.ng_LeftEdge = x; ng.ng_Width = COLS * 8 + 4; ng.ng_Height = 10;
	{
		struct TagItem t0[] = { { GTTX_Text, (u32)"" }, { TAG_END, 0 } }, t1[] = { { GTTX_Text, (u32)rom }, { TAG_END, 0 } }, t2[] = { { GTTX_Text, (u32)text[T_NEEDED] }, { TAG_END, 0 } },
			t3[] = { { GTTX_Text, (u32)text[T_COLUMNS] }, { TAG_END, 0 } }, tl[] = { { GTLV_ShowSelected, 0 }, { LAYOUTA_SPACING, 1 }, { TAG_END, 0 } }, tb[] = { { GT_Underscore, '_' }, { TAG_END, 0 } };
#define MK(k, t) g = (void *)GT(-30, k, g, &ng, t, 0)
		ng.ng_TopEdge = y; MK(TEXT_KIND, t0); g_head = g; y += 12;
		ng.ng_TopEdge = y; MK(TEXT_KIND, t2); y += 10;
		ng.ng_TopEdge = y; MK(TEXT_KIND, t1); y += 14;
		ng.ng_LeftEdge = x + 4; ng.ng_TopEdge = y; MK(TEXT_KIND, t3); ng.ng_LeftEdge = x; y += 10;
		ng.ng_TopEdge = y; ng.ng_Height = ROWS * 9 + 4; ng.ng_GadgetID = G_LIST; MK(LISTVIEW_KIND, tl); g_list = g; y += ROWS * 9 + 4 + 14;
		ng.ng_TopEdge = y; ng.ng_Height = 10; ng.ng_GadgetID = 0; MK(TEXT_KIND, t0); g_place = g; y += 13;
		ng.ng_TopEdge = y; ng.ng_Height = 14; ng.ng_Width = 120; ng.ng_Flags = PLACETEXT_IN;
		for (i = 0; i < 4; i++) { ng.ng_LeftEdge = x + i * (COLS * 8 + 4 - 120) / 3; ng.ng_GadgetText = (u8 *)text[T_USE + i]; ng.ng_GadgetID = G_USE + i; MK(BUTTON_KIND, tb); if (!i) g_use = g; }
		y += 14 + 4;
	}
	h = y - (scr->WBorTop + scr->Font->ta_YSize + 1);
	if (g) {
		struct TagItem wt[] = { { WA_Title, (u32)text[T_TITLE] }, { WA_InnerWidth, COLS * 8 + 16 }, { WA_InnerHeight, h }, { WA_AutoAdjust, 1 }, { WA_Left, (scr->Width - COLS * 8 - 24) / 2 },
			{ WA_Top, scr->Height > (s32)h + 20 ? (scr->Height - h - 14) / 2 : 0 }, { WA_Gadgets, (u32)first }, { WA_PubScreen, (u32)scr }, { WA_DragBar, 1 }, { WA_DepthGadget, 1 }, { WA_CloseGadget, 1 },
			{ WA_Activate, 1 }, { WA_SmartRefresh, 1 }, { WA_IDCMP, IDCMP_CLOSEWINDOW | IDCMP_REFRESHWINDOW | IDCMP_VANILLAKEY | IDCMP_RAWKEY | LISTVIEWIDCMP | BUTTONIDCMP }, { TAG_END, 0 } };
		win = (void *)IN(-606, 0, 0, wt, 0, 0);
	}
	if (win) {
		u32 s0 = 0, m0 = 0; s32 last = -1; struct IntuiMessage *m;
		bad = 0;
		GT(-84, 0, win, 0, 0, 0);                                                          /* GT_RefreshWindow */
		show(gone ? -2 : -1);
		mlog("choice: %d volumes, %d startable\n", sys_n, startable()); lflush();
		while (!done) {
			exec(-384, 0, 0, (u32)win->UserPort, 0);                                   /* WaitPort */
			while (!done && (m = (void *)GT(-72, 0, win->UserPort, 0, 0, 0))) {
				u32 cl = m->Class, code = m->Code, id = 0, s1 = m->Seconds, m1 = m->Micros;
				if (cl == IDCMP_GADGETUP) id = ((struct Gadget *)m->IAddress)->GadgetID;
				GT(-78, 0, 0, m, 0, 0);
				if (cl == IDCMP_REFRESHWINDOW) { GT(-90, 0, win, 0, 0, 0); GT(-96, 1, win, 0, 0, 0); }
				if (cl == IDCMP_CLOSEWINDOW) id = G_CANCEL;
				if (cl == IDCMP_RAWKEY && (code == 0x4C || code == 0x4D)) point(cur + (code == 0x4C ? -1 : 1));
				if (cl == IDCMP_VANILLAKEY) { if (code >= 'A') code |= 0x20; id = code == 13 || code == 'u' ? G_USE : code == 'i' ? G_IMAGE : code == 'r' ? G_AGAIN : code == 27 || code == 'c' ? G_CANCEL : 0; }
				if (id == G_LIST) {
					point(code);
					if (last == (s32)code && lc(IntuitionBase, -102, s0, m0, s1, m1, 0, 0, 0, 0)) id = G_USE;       /* DoubleClick */
					last = code; s0 = s1; m0 = m1;
				}
				if (id == G_USE && cur >= 0 && all[cur].why == STARTABLE && rom_version) { *to = all + cur; done = 1; }
				if (id == G_CANCEL) done = 1;
				if (id == G_IMAGE) ask_image();
				if (id == G_AGAIN) { list_off(); busy(1); scan(1, 0); busy(0); show(-1); }
			}
		}
		IN(-72, 0, win, 0, 0, 0);
	}
end:
	if (first) GT(-36, 0, first, 0, 0, 0);
	if (vi) GT(-132, 0, vi, 0, 0, 0);
	if (scr) IN(-516, 0, 0, scr, 0, 0);
	exec(-414, 0, 0, 0, (u32)GadToolsBase);
	return bad;
}
static void fault(u32 code, char *to, u32 len)             /* dos.library's Fault: its fourth argument is in d4, which lc does not take */
{
	register u32 d1 __asm__("d1") = code, d2 __asm__("d2") = 0, d3 __asm__("d3") = (u32)to, d4 __asm__("d4") = len; register void *a6 __asm__("a6") = DOSBase;
	__asm__ volatile ("jsr -468(%%a6)" : "+d"(d1) : "d"(d2), "d"(d3), "d"(d4), "a"(a6) : "d0", "a0", "a1", "cc", "memory");
}
/* started without a file: the preferences program, whose first page has the same list; 0: it is not there */
static int preferences(void)
{
	static const char name[] = "SYS:Prefs/Macintosh Compatibility"; u32 l = dos(-84, (u32)name, -2, 0), in, out;       /* Lock, UnLock */
	if (!l) return 0;
	dos(-90, l, 0, 0);
	in = dos(-30, (u32)"NIL:", 1005, 0); out = dos(-30, (u32)"NIL:", 1006, 0);
	if (in && out) {
		struct TagItem t[] = { { SYS_Input, in }, { SYS_Output, out }, { SYS_Asynch, 1 }, { TAG_END, 0 } };         /* it closes both */
		if (dos(-606, (u32)"\"SYS:Prefs/Macintosh Compatibility\"", (u32)t, 0) != ~0u) return 1;
	}
	if (in) dos(-36, in, 0, 0);
	if (out) dos(-36, out, 0, 0);
	return 0;
}
static const char *found(const struct args *a)
{
	struct sys *s; const char *bad; u32 e; int gone;
	if (!a->files && preferences()) return "";
	kept_read(settings_now());
	if (a->files && (s = kept_one())) { take(s); return 0; }
	scan(1, 0);
	for (e = 0; e < sys_n; e++) mlog("volume %s, unit %d%s, block %d, System %s: %s\n", all[e].name + 1, all[e].unit, all[e].file, all[e].start, all[e].vers + 1, text[all[e].why]);
	for (gone = kept_name != 0, e = 0; e < sys_n; e++) if (is_kept(all + e) && all[e].why == STARTABLE) gone = 0;
	if (a->files && rom_version && startable() == 1) { for (s = all; s->why != STARTABLE; s++) ; take(s); return 0; }
	if ((bad = choose(gone, &s))) return bad;
	if (!s) return "";
	room = 1; e = settings_keep(write_down, s);
	if (!e && !room) e = 103;                      /* the file is full */
	if (e) {
		static struct EasyStruct es = { sizeof es, 0, 0, 0, (UBYTE *)"OK" }; static char why[82]; u32 v = (u32)why;
		es.es_Title = (u8 *)text[T_TITLE]; es.es_TextFormat = (u8 *)text[T_NOT_KEPT];
		fault(e, why, sizeof why);
		IN(-588, 0, 0, &es, 0, &v);
	}
	if (!a->files) return "";                      /* started without a program: the choice alone */
	take(s);
	return 0;
}
/* after shell.c's part. With units named: these; without a program to open: the window, for another choice */
static const char *find_open(const struct args *a)
{
	struct Process *me = (void *)exec(-294, 0, 0, 0, 0); APTR was; u32 v; const char *no;
	for (v = 0; v < VOLS; v++) vols[v].unit = NO_UNIT;
	rom_look();
	if (a->test) { vols[0].unit = a->unit; if (a->unit2) vols[1].unit = a->unit2; return 0; }
	port = (void *)exec(-666, 0, 0, 0, 0);
	all = (void *)AllocMem(MANY * sizeof *all, 0x10001);
	if (!port || !all) return text[T_NO_WINDOW];
	was = me->pr_WindowPtr; me->pr_WindowPtr = (APTR)-1;       /* no "Please insert volume" for a kept image file */
	no = found(a);
	me->pr_WindowPtr = was;
	media_close();
	return no;
}
static void find_close(void)
{
	if (used) image_close(used);
	if (all) FreeMem(all, MANY * sizeof *all);
	if (port) exec(-672, 0, 0, (u32)port, 0);
	all = 0; port = 0; used = 0;
}
const struct part find_part = { find_open, 0, 0, find_close };
#endif
