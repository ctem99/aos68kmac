/* The shared folder of a BlueSCSI through the Toolbox commands of its firmware: BlueSCSI-v2 v2026.08.17,
 * src/BlueSCSI_Toolbox.cpp (the line numbers below), sent with HD_SCSICMD of macscsi.device (cart/scsi.c).
 *
 * What the firmware does, and what follows here:
 * - The working directory ($D9/2, line 298) is one for the whole card and stays until it is set again, over a
 *   restart of the computer too. It is set before each command that uses it ($D0, $D1 with offset 0, $D2, $D3)
 *   and set back to the shared folder after it.
 * - A directory that is not there is made by the next count or listing (lines 101, 157): a drawer is made that
 *   way, and no path is sent whose drawer a listing has not shown.
 * - Listings (line 145) cut a name at 32 characters, show at most 100 objects, leave out names with a dot first or
 *   of 64 and more characters, and show a character that is not ASCII as "?" (SdFat FatName.cpp getName7). A
 *   file is read by its index in the listing, so every file shown can be read; a path and a write need the exact
 *   name, so an object whose name may have been changed that way (tent.raw) is read only.
 * - One file is open on the card for reading and writing together (gFile, line 418). $D1 (line 419) opens a file at
 *   offset 0 and closes it when its last byte is read. $D3 (line 484) empties the file and opens it, $D4 (line 533)
 *   writes at the present position, $D5 closes. So a file can be written from its start to its end and in no
 *   other way: F_STREAM does that as the program writes. When the card's one file is needed for another one
 *   meanwhile, or the program seeks or reads, the file goes into memory (F_HELD) and is written whole when it
 *   is closed.
 * - A read that fails ends with status GOOD and 64 KB of the buffer's old content (dataLen -1, lines 460-466; scsi.c
 *   process_DataIn): every read asks for one byte more than is due, and any other length is an error.
 * - $D5 does not report what its sync could not write (line 526): the file's size in a new listing is compared. */
#include <exec/types.h>
#include <exec/memory.h>
#include <exec/io.h>
#include <devices/scsidisk.h>
#include <stdlib.h>
#include <string.h>
#include "tbfs.h"
#include "../macfs/amiga.h"

#define HD_SCSICMD_ 28
#define REFUSED (-1)               /* CHECK CONDITION of the firmware */
#define CAP_BLOCKS 1               /* $D9/1 flags: several blocks per $D1, more than 512 bytes per $D4, $D9/2 */
#define CAP_SEND   2
#define CAP_DIR    4

static struct IOStdReq *sio;
static int sid;
static u8 caps;
static char base[T_PATH];          /* the shared folder */
static struct tnode *nodes;
static struct tnode *cardfile;     /* whose file is open on the card, 0: none that is known */
static u8 *xbuf;                   /* T_CHUNK + 4 bytes: data in */

/* One command. Returns 0, REFUSED or E_IO; *act: the bytes transferred. A command that only met UNIT ATTENTION (a
 * reset of the bus, a medium change of the drive behind the same ID) was not carried out and is sent again. */
static int cmd(const u8 *cdb, int clen, void *buf, u32 len, int in, u32 *act)
{
	struct SCSICmd sc;
	u8 sense[18];
	int tries, err;
	for (tries = 0; ; tries++) {
		memset(&sc, 0, sizeof sc);
		memset(sense, 0, sizeof sense);
		sc.scsi_Data = buf; sc.scsi_Length = len;
		sc.scsi_Command = (UBYTE *)cdb; sc.scsi_CmdLength = (UWORD)clen;
		sc.scsi_Flags = (UBYTE)((in ? SCSIF_READ : SCSIF_WRITE) | SCSIF_AUTOSENSE);
		sc.scsi_SenseData = sense; sc.scsi_SenseLength = sizeof sense;
		sio->io_Command = HD_SCSICMD_; sio->io_Flags = 0;
		sio->io_Data = &sc; sio->io_Length = sizeof sc;
		err = DoIO(sio);
		if (act) *act = sc.scsi_Actual;
		if (!err && !sc.scsi_Status) return 0;
		if (sc.scsi_Status != 2) return E_IO;
		if ((sense[2] & 15) != 6 || tries == 4) return REFUSED;
	}
}

static int tool(u8 op, u8 c1, u32 c2, u8 c6, void *buf, u32 len, int in, u32 *act)
{
	u8 cdb[10];
	memset(cdb, 0, sizeof cdb);
	cdb[0] = op; cdb[1] = c1;
	cdb[2] = (u8)(c2 >> 24); cdb[3] = (u8)(c2 >> 16); cdb[4] = (u8)(c2 >> 8); cdb[5] = (u8)c2;
	cdb[6] = c6;
	if (op == 0xD9) cdb[8] = (u8)len;
	return cmd(cdb, 10, buf, len, in, act);
}

/* ---- the card ---- */

/* The vendor page $31 of a BlueSCSI with its Toolbox on (mode.c 649-658), asked for with a command every drive may
 * answer or refuse; only then the first Toolbox command. The capabilities are 8 bytes with the last six 0; an
 * older firmware answers any $D9 with the device types, in which ID 7 is $FF, and has no capabilities. */
static int is_toolbox(void)
{
	static const char text[] = "BlueSCSI is the BEST";
	u8 ms[6] = { 0x1A, 0, 0x31, 0, 64, 0 }, b[64];
	u32 act, p, i;
	memset(b, 0, sizeof b);
	if (cmd(ms, 6, b, sizeof b, 1, &act) || act < 4) return 0;
	p = 4u + b[3];
	if (p + 2 + sizeof text - 1 > act || (b[p] & 0x3F) != 0x31 || memcmp(b + p + 2, text, sizeof text - 1)) return 0;
	memset(b, 0, 8);
	caps = 0;
	if (!tool(0xD9, 1, 0, 0, b, 8, 1, &act) && act == 8) {
		for (i = 2; i < 8 && !b[i]; i++) ;
		if (i == 8) caps = b[1];
	}
	return 1;
}

static int set_dir(const char *path)
{
	u32 act;
	if (!(caps & CAP_DIR)) return path[0] ? E_BADNAME : 0;
	return tool(0xD9, 2, 0, 0, (void *)path, (u32)strlen(path) + 1, 0, &act) ? E_IO : 0;
}

int card_find(void *port)
{
	u32 act;
	if (!(sio = CreateIORequest(port, sizeof *sio))) return 0;
	for (sid = 0; sid < 7; sid++) {
		if (OpenDevice("macscsi.device", sid, sio, 0)) continue;
		if (is_toolbox() && !set_dir("") && (xbuf = malloc(T_CHUNK + 4))) {
			strcpy(base, "/shared");
			if (caps & CAP_DIR) {
				memset(xbuf, 0, T_PATH + 1);
				if (tool(0xD9, 3, 0, 0, xbuf, T_PATH, 1, &act) || !xbuf[0]) { CloseDevice(sio); continue; }
				strncpy(base, (char *)xbuf, T_PATH - 1);
			}
			return 1;
		}
		CloseDevice(sio);
	}
	DeleteIORequest(sio);
	return 0;
}

void card_leave(void)
{
	free(xbuf);
	CloseDevice(sio); DeleteIORequest(sio);
}

const char *card_folder(void) { return base; }
int card_id(void) { return sid; }

/* ---- objects ---- */

struct tnode *node_hold(struct tnode *n) { n->refs++; return n; }

struct tnode *node_make(struct tnode *parent, const struct tent *e)
{
	struct tnode *n;
	for (n = nodes; n; n = n->next) if (n->parent == parent && ci_eq(n->name, e->name)) break;
	if (!n) {
		if (!(n = calloc(1, sizeof *n))) return 0;
		strcpy(n->name, e->name);
		n->isdir = e->isdir; n->raw = e->raw;
		if ((n->parent = parent)) parent->refs++;
		n->next = nodes; nodes = n;
	}
	if (n->state == F_CARD) {
		if (n->size != e->size) n->rlen = 0;
		n->size = e->size; n->huge = e->huge;
	}
	n->refs++;
	return n;
}

void node_drop(struct tnode *n)
{
	while (n && --n->refs == 0) {
		struct tnode **pp, *parent = n->parent;
		for (pp = &nodes; *pp; pp = &(*pp)->next) if (*pp == n) { *pp = n->next; break; }
		file_forget(n);
		free(n->ents);
		free(n);
		n = parent;
	}
}

/* The path of a drawer, with name behind it where one is given; "" for the shared folder itself */
static int path_of(struct tnode *dir, const char *name, char *out)
{
	char t[T_PATH];
	int at = T_PATH - 1, n;
	t[at] = 0;
	for (;;) {
		if (!name) {
			if (!dir->parent) break;
			if (dir->raw) return E_BADNAME;
			name = dir->name; dir = dir->parent;
		}
		n = (int)strlen(name);
		if (n + 1 > at) return E_BADNAME;
		at -= n; memcpy(t + at, name, (u32)n); t[--at] = '/';
		name = 0;
	}
	n = (int)strlen(base);
	if (!t[at]) { out[0] = 0; return 0; }
	if (n && base[n - 1] == '/') n--;
	if (n > at) return E_BADNAME;
	memcpy(out, base, (u32)n);
	strcpy(out + n, t + at);
	return 0;
}

/* Whether the card can list a drawer: its path is known, has at most 63 characters, and the firmware takes one */
int dir_usable(struct tnode *dir)
{
	char path[T_PATH];
	int err = path_of(dir, 0, path);
	return err ? err : path[0] && !(caps & CAP_DIR) ? E_BADNAME : 0;
}

/* A character SdFat takes in a name (FsStructs.h lfnReservedChar; no UTF-8 names) */
static int plain(int c) { return c >= 0x20 && c < 0x7F && !strchr("\"*/:<>?\\|", c); }

/* A name that goes to the card and comes back in a listing as it is: SdFat drops spaces before a name and dots and
 * spaces after it (parsePathName) */
static int name_ok(const char *s)
{
	int n = (int)strlen(s), i;
	if (!n || n >= T_NAME || s[0] == '.' || s[0] == ' ' || s[n - 1] == '.' || s[n - 1] == ' ') return 0;
	for (i = 0; i < n; i++) if (!plain((u8)s[i])) return 0;
	return 1;
}

/* The listing of a drawer. One not older than a second is taken again only when fresh is set: the card's content changes
 * by this handler, which drops the listing then, and by other programs that use the Toolbox */
int dir_list(struct tnode *dir, int fresh)
{
	char path[T_PATH];
	struct tent *t;
	u32 act, now = ticks();
	int i, j, n, err, r;
	if (dir->ents && !fresh && now - dir->listed < 50) return 0;
	free(dir->ents);
	dir->ents = 0;
	if ((err = path_of(dir, 0, path)) || (err = set_dir(path))) return err;
	r = tool(0xD0, 0, 0, 0, xbuf, T_LIST * 40, 1, &act);
	dir->more = 0;
	if (!r && act == T_LIST * 40) {
		u8 b[4];
		u32 a;
		dir->more = tool(0xD2, 0, 0, 0, b, 1, 1, &a) != 0;         /* more than 100: refused (line 130) */
	}
	if (path[0] && (err = set_dir(""))) return err;
	if (r) return r == REFUSED ? E_NODIR : r;
	if (act % 40) return E_IO;
	n = (int)(act / 40);
	if (!(t = calloc((u32)n + 1, sizeof *t))) return E_NOMEM;
	for (i = 0; i < n; i++) {
		const u8 *p = xbuf + i * 40;
		memcpy(t[i].name, p + 2, T_NAME);
		t[i].index = p[0]; t[i].isdir = !p[1];
		t[i].size = ((u32)p[36] << 24) | ((u32)p[37] << 16) | ((u32)p[38] << 8) | p[39];
		if (t[i].isdir) t[i].size = 0;
		else if (p[35] || (p[36] & 0x80)) { t[i].huge = 1; t[i].size = 0x7FFFFFFF; }
		t[i].raw = !name_ok(t[i].name);
	}
	/* two names that became equal: the later one gets "~2", "~3" ... */
	for (i = 0; i < n; i++) if (t[i].raw) {
		char was[T_NAME + 4];
		int k = 1, len = (int)strlen(t[i].name);
		strcpy(was, t[i].name);
		for (;;) {
			for (j = 0; j < n; j++) if (j != i && (j < i || !t[j].raw) && ci_eq(t[j].name, t[i].name)) break;
			if (j == n) break;
			strcpy(t[i].name, was);
			j = len > T_NAME - 3 ? T_NAME - 3 : len;
			k++;
			t[i].name[j++] = '~';
			if (k > 9) t[i].name[j++] = (char)('0' + k / 10);
			t[i].name[j++] = (char)('0' + k % 10);
			t[i].name[j] = 0;
		}
	}
	dir->ents = t; dir->nents = n; dir->listed = now;
	return 0;
}

int dir_find(struct tnode *dir, const char *name, struct tent *e)
{
	int i, err;
	if (!dir->isdir) return E_WRONGTYPE;
	if ((err = dir_list(dir, 0))) return err;
	for (i = 0; i < dir->nents; i++) if (ci_eq(dir->ents[i].name, name)) { *e = dir->ents[i]; return 0; }
	return E_NOTFOUND;
}

static void dir_changed(struct tnode *dir) { free(dir->ents); dir->ents = 0; }

/* Whether an object of that name can be made: an unseen object of a drawer with more than 100 could have the name, and
 * the 101st would push another one out of the listing */
static int can_make(struct tnode *dir, const char *name)
{
	if (!name_ok(name)) return E_BADNAME;
	return dir->nents >= T_LIST || dir->more ? E_FULL : 0;
}

int dir_make(struct tnode *dir, const char *name, struct tnode **out)
{
	char path[T_PATH];
	struct tent e;
	u32 act;
	u8 b[4];
	int err, r;
	if ((err = dir_list(dir, 1))) return err;
	if (!(err = dir_find(dir, name, &e))) return E_EXISTS;
	if (err != E_NOTFOUND || (err = can_make(dir, name)) || (err = path_of(dir, name, path)) || (err = set_dir(path))) return err;
	r = tool(0xD2, 0, 0, 0, b, 1, 1, &act);
	if ((err = set_dir(""))) return err;
	dir_changed(dir);
	if (r) return r == REFUSED ? E_WRPROT : r;
	if ((err = dir_find(dir, name, &e))) return err == E_NOTFOUND ? E_WRPROT : err;
	if (!e.isdir) return E_WRPROT;
	return (*out = node_make(dir, &e)) ? 0 : E_NOMEM;
}

/* ---- files: in memory ---- */

void file_forget(struct tnode *n)
{
	u32 i;
	for (i = 0; i < n->nheld; i++) free(n->held[i]);
	free(n->held); free(n->rbuf);
	n->held = 0; n->nheld = 0; n->rbuf = 0; n->rlen = 0;
	if (cardfile == n) cardfile = 0;
}

/* Memory for the first size bytes, what is new of it zero; nothing has changed when it fails */
static int held_room(struct tnode *n, u32 size)
{
	u32 need = (size + T_CHUNK - 1) / T_CHUNK, i, j;
	u8 **h;
	if (need <= n->nheld) return 0;
	if (!(h = malloc(need * sizeof *h))) return E_NOMEM;
	for (i = n->nheld; i < need; i++) if (!(h[i] = calloc(1, T_CHUNK))) {
		for (j = n->nheld; j < i; j++) free(h[j]);
		free(h);
		return E_NOMEM;
	}
	memcpy(h, n->held, n->nheld * sizeof *h);
	free(n->held);
	n->held = h; n->nheld = need;
	return 0;
}

static void held_copy(struct tnode *n, u32 pos, u8 *buf, u32 len, int in)
{
	while (len) {
		u32 o = pos % T_CHUNK, k = T_CHUNK - o;
		u8 *p = n->held[pos / T_CHUNK] + o;
		if (k > len) k = len;
		if (in) memcpy(p, buf, k); else memcpy(buf, p, k);
		pos += k; buf += k; len -= k;
	}
}

/* ---- files: on the card ---- */

static int stream_hold(struct tnode *n);

/* The card's one open file is wanted for another: a file being written goes into memory first */
static int claim(struct tnode *n)
{
	int err;
	if (cardfile && cardfile != n && cardfile->state == F_STREAM && (err = stream_hold(cardfile))) return err;
	cardfile = 0;
	return 0;
}

/* len bytes at pos (a multiple of 4096; at most T_CHUNK) of a file into xbuf; index: its place in the listing, used
 * where pos is 0. Anything but the length due is an error of the card. */
static int get(struct tnode *n, int index, u32 pos, u32 len)
{
	u32 done = 0, act, k;
	while (done < len) {
		k = len - done;
		if (!(caps & CAP_BLOCKS) && k > 4096) k = 4096;
		if (tool(0xD1, (u8)index, (pos + done) >> 12, (u8)((k + 4095) >> 12), xbuf + done, k + 1, 1, &act) || act != k) {
			cardfile = 0;
			return E_IO;
		}
		done += k;
		cardfile = pos + done < n->size ? n : 0;
	}
	return 0;
}

/* The file opened on the card, at a listing taken now: the index of an object changes with the folder's content.
 * len: the bytes of its start that are wanted in xbuf. */
static int open_read(struct tnode *n, u32 len)
{
	char path[T_PATH];
	struct tent e;
	int err, r;
	if ((err = claim(n)) || (err = dir_list(n->parent, 1)) || (err = dir_find(n->parent, n->name, &e))) return err;
	if (e.isdir || e.huge || e.size != n->size) return E_IO;      /* changed by another program meanwhile */
	if ((err = path_of(n->parent, 0, path)) || (err = set_dir(path))) return err;
	r = get(n, e.index, 0, len);
	if (path[0] && (err = set_dir(""))) return err;
	return r;
}

/* The piece of the file at pos (a multiple of T_CHUNK) into xbuf; a failure is tried once more from the opening of the
 * file on */
static int read_piece(struct tnode *n, u32 pos, u32 *len)
{
	u32 k = n->size - pos > T_CHUNK ? T_CHUNK : n->size - pos;
	int tries, err = 0;
	*len = k;
	for (tries = 0; tries < 2; tries++) {
		if (!pos) err = open_read(n, k);
		else {
			err = cardfile == n ? 0 : open_read(n, 4096);
			if (!err) err = get(n, 0, pos, k);
		}
		if (err != E_IO) break;
	}
	return err;
}

/* size bytes of the file on the card into memory that is there already */
static int load(struct tnode *n)
{
	u32 pos, k;
	int err;
	for (pos = 0; pos < n->size; pos += k) {
		if ((err = read_piece(n, pos, &k))) return err;
		memcpy(n->held[pos / T_CHUNK], xbuf, k);
	}
	return 0;
}

/* The file on the card taken into memory, to be changed there */
static int card_hold(struct tnode *n)
{
	int err;
	if (n->raw || n->huge) return n->raw ? E_WRITEPROT : E_TOOLARGE;
	if ((err = held_room(n, n->size))) return err;
	if ((err = load(n))) { file_forget(n); return err; }
	n->state = F_HELD; n->dirty = 0;
	return 0;
}

static int fail(struct tnode *n, int err)
{
	file_forget(n);
	n->state = F_FAILED; n->err = err;
	return err;
}

/* $D5, then the size the card has for the file */
static int send_end(struct tnode *n)
{
	struct tent e;
	u32 act;
	int err;
	cardfile = 0;
	if (tool(0xD5, 0, 0, 0, 0, 0, 0, &act)) return E_IO;
	if ((err = dir_list(n->parent, 1)) || (err = dir_find(n->parent, n->name, &e))) return err;
	return e.isdir || e.huge || e.size != n->size ? E_IO : 0;
}

/* A file that is being written goes into memory: the part on the card is read back. Without the memory for that
 * it stays as it is, and the caller's request fails. */
static int stream_hold(struct tnode *n)
{
	int err;
	if ((err = held_room(n, n->size))) return err;
	if (!(err = send_end(n))) { n->state = F_CARD; err = load(n); }
	if (err) { (void)fail(n, err); return 0; }                     /* told to the program that writes it */
	n->state = F_HELD; n->dirty = 0;
	return 0;
}

/* $D3: makes the file or empties it, and opens it on the card */
static int send_prep(struct tnode *dir, const char *name)
{
	char path[T_PATH], b[T_NAME + 1];
	u32 act;
	int err, r;
	if ((err = path_of(dir, 0, path)) || (err = set_dir(path))) return err;
	memset(b, 0, sizeof b);
	strcpy(b, name);
	r = tool(0xD3, 0, 0, 0, b, sizeof b, 0, &act);
	if (path[0] && (err = set_dir("")) && !r) r = err;
	return r;
}

static int send(const u8 *buf, u32 len)
{
	u32 act, k, most = caps & CAP_SEND ? T_CHUNK : 512;
	int r;
	for (; len; buf += k, len -= k) {
		u8 cdb[10];
		k = len > most ? most : len;
		memset(cdb, 0, sizeof cdb);
		cdb[0] = 0xD4; cdb[1] = (u8)(k >> 8); cdb[2] = (u8)k;
		if ((r = cmd(cdb, 10, (void *)buf, k, 0, &act))) return r == REFUSED ? E_FULL : r;
		if (act != k) return E_IO;
	}
	return 0;
}

int file_new(struct tnode *dir, const char *name, struct tnode **out)
{
	struct tent e;
	struct tnode *n;
	int err, r, old;
	if ((err = dir_list(dir, 1))) return err;
	old = !(err = dir_find(dir, name, &e));
	if (!old) {
		if (err != E_NOTFOUND || (err = can_make(dir, name))) return err;
		memset(&e, 0, sizeof e);
		strcpy(e.name, name);
	}
	if (e.isdir) return E_WRONGTYPE;
	if (e.raw) return E_WRITEPROT;
	if (!(n = node_make(dir, &e))) return E_NOMEM;
	if (n->shared || n->excl) err = E_INUSE;
	if (!err) err = claim(n);
	if (!err) {
		r = send_prep(dir, n->name);
		if (r) err = r == REFUSED ? old ? E_WRITEPROT : E_WRPROT : r;
	}
	if (err) { node_drop(n); return err; }
	dir_changed(dir);
	file_forget(n);
	n->state = F_STREAM; n->size = 0; n->huge = 0; n->changed = 1; n->told = 0;
	cardfile = n;
	*out = n;
	return 0;
}

int file_flush(struct tnode *n)
{
	u32 pos, k;
	int err;
	if (n->state != F_HELD || !n->dirty) return 0;
	if ((err = claim(n))) return err;
	if ((err = send_prep(n->parent, n->name))) return err == REFUSED ? E_WRITEPROT : err;
	for (pos = 0; pos < n->size; pos += k) {
		k = n->size - pos > T_CHUNK ? T_CHUNK : n->size - pos;
		if ((err = send(n->held[pos / T_CHUNK], k))) {
			u32 act;
			(void)tool(0xD5, 0, 0, 0, 0, 0, 0, &act);             /* closed, where the firmware has not done it */
			dir_changed(n->parent);
			return err;
		}
	}
	if ((err = send_end(n))) return err;
	n->dirty = 0;
	return 0;
}

int file_end(struct tnode *n)
{
	int err = 0;
	if (n->state == F_STREAM) err = send_end(n);
	else if (n->state == F_HELD) err = file_flush(n);
	else if (n->state == F_FAILED) err = n->err;
	return err;
}

s32 file_read(struct tnode *n, u32 pos, u8 *buf, u32 len, int *err)
{
	u32 done = 0, k;
	if (n->state == F_FAILED) { *err = n->err; return -1; }
	if (pos >= n->size) return 0;
	if (len > n->size - pos) len = n->size - pos;
	if (n->state == F_STREAM && (*err = stream_hold(n))) return -1;
	if (n->state == F_FAILED) { *err = n->err; return -1; }
	if (n->state == F_HELD) { held_copy(n, pos, buf, len, 0); return (s32)len; }
	if (!n->rbuf && !(n->rbuf = malloc(T_CHUNK))) { *err = E_NOMEM; return -1; }
	while (done < len) {
		u32 at = pos + done, chunk = at / T_CHUNK, o = at % T_CHUNK;
		if (!n->rlen || n->rchunk != chunk) {
			n->rlen = 0;
			if ((*err = read_piece(n, chunk * T_CHUNK, &k))) return -1;
			memcpy(n->rbuf, xbuf, k);
			n->rchunk = chunk; n->rlen = k;
		}
		k = n->rlen - o;
		if (k > len - done) k = len - done;
		memcpy(buf + done, n->rbuf + o, k);
		done += k;
	}
	return (s32)done;
}

s32 file_write(struct tnode *n, u32 pos, const u8 *buf, u32 len, int *err)
{
	if (n->state == F_FAILED) { *err = n->err; return -1; }
	if (pos + len < pos || pos + len > 0x7FFFFFFF) { *err = E_TOOLARGE; return -1; }
	if (!len) return 0;
	if (n->state == F_STREAM && pos == n->size) {
		if ((*err = send(buf, len))) {
			u32 act;
			(void)tool(0xD5, 0, 0, 0, 0, 0, 0, &act);             /* closed, where the firmware has not done it */
			(void)fail(n, *err);
			dir_changed(n->parent);
			return -1;
		}
		n->size += len;
		return (s32)len;
	}
	if (n->state == F_STREAM) *err = stream_hold(n);
	else if (n->state == F_CARD) *err = card_hold(n);
	if (!*err && n->state == F_FAILED) *err = n->err;
	if (*err || (*err = held_room(n, pos + len))) return -1;
	held_copy(n, pos, (u8 *)buf, len, 1);
	if (pos + len > n->size) n->size = pos + len;
	n->dirty = n->changed = 1;
	return (s32)len;
}

int file_setsize(struct tnode *n, u32 size)
{
	int err = 0;
	u32 o;
	if (n->state == F_FAILED) return n->err;
	if (size == n->size && !n->huge) return 0;
	if (n->state == F_STREAM) err = stream_hold(n);
	else if (n->state == F_CARD) err = card_hold(n);
	if (!err && n->state == F_FAILED) err = n->err;
	if (err || (err = held_room(n, size))) return err;
	/* what lies behind the end is zero: a later extension shows no old data */
	for (o = size; o < n->size; ) {
		u32 k = T_CHUNK - o % T_CHUNK;
		memset(n->held[o / T_CHUNK] + o % T_CHUNK, 0, k);
		o += k;
	}
	n->size = size;
	n->dirty = n->changed = 1;
	return 0;
}
