/* A volume that was not unmounted is made whole again when it is mounted for writing (v_mount()).
 *
 * Every change leaves the cache in the order of v_cycle(), so these are the faults that a power cut can leave: an index that
 * does not follow its leaves, links back, headers and counts that are old, nodes that belong to no tree, an object under its
 * old and its new name, a folder without its thread or a thread without its folder, a catalog record older than the extents
 * records of its file, extents records of no file, blocks marked used that nothing names. Whole at every cut are the leaves,
 * read from the first one by their links forward; everything else is made from them, and may be made again when power goes
 * during the mending. fsck_hfs 540.1 does not mend all of it: it makes no catalog of a plain HFS volume anew (SRebuildBTree.c).
 *
 * What no cut explains is left as it is, and the volume is read only until something else has repaired it.
 *
 * Added to hfsutils 3.2.6 by aos68kmac, in place of v_scavenge(), which only marked the blocks of all files as used. */

# include <stdlib.h>
# include <string.h>
# include <errno.h>

# include "libhfs.h"
# include "block.h"
# include "btree.h"
# include "data.h"
# include "file.h"
# include "node.h"
# include "record.h"
# include "volume.h"

# define FIRSTCNID	16	/* lower IDs are the volume's own files */

/* the records of one parent ID; the catalog has them in this order */
struct group {
	unsigned long id, place;	/* place: hash of what the thread names */
	unsigned short files, dirs;
	unsigned char thread, seen;	/* thread: cdrThdRec, cdrFThdRec or 0; seen: the folder's own record was met */
};

/* the extents records of one fork, one after the other */
struct chain {
	unsigned long id, start, end;
	int fork, used;
};

struct mend {
	hfsvol *vol;
	struct group *groups;
	struct chain *chains;
	unsigned long ngroups, nchains, lastid;
	byte *ids;			/* the files met, a bit each */
	int changed;
};

/* room for one more element, 64 at a time */
static void *more(void *list, unsigned long n, size_t size)
{
	void *p = n & 63 ? list : realloc(list, (n + 64) * size);
	if (p == 0) { hfs_error = "not enough memory"; errno = ENOMEM; }
	return p;
}

/* ---- the trees ---- */

/* n is a node of this height with records that lie within it */
static int sane(const node *n, int height)
{
	int cat = n->bt == &n->bt->f.vol->cat, i;
	if (n->nd.ndType != (height == 1 ? ndLeafNode : ndIndxNode) || n->nd.ndNHeight != height || n->nd.ndNRecs == 0 ||
	    n->roff[0] != 0x00e || n->roff[n->nd.ndNRecs] > HFS_BLOCKSZ - 2 * (n->nd.ndNRecs + 1)) return 0;
	for (i = 0; i < n->nd.ndNRecs; i++) {
		const byte *rec = HFS_NODEREC(*n, i);
		int len = (int)n->roff[i + 1] - (int)n->roff[i], data = 4;
		if (len < 8 || (cat ? rec[0] < 6 || rec[6] > 31 || rec[0] < 6 + rec[6] : rec[0] != 7)) return 0;
		if (height == 1) {
			data = 12;
			if (cat) switch (*HFS_RECDATA(rec)) {
			case cdrDirRec: data = 70; break;
			case cdrFilRec: data = 102; break;
			case cdrThdRec: case cdrFThdRec: data = 46; break;
			default: return 0;
			}
		}
		if (HFS_RECKEYSKIP(rec) + data > (size_t)len) return 0;
	}
	return 1;
}

/* end a cycle when changed nodes fill the cache; no header goes out while an index is made */
static int room(hfsvol *vol)
{
	return vol->cache && vol->cache->held >= HFS_HELDMAX ? v_cycle(vol, 0) : 0;
}

struct leaves { unsigned long first, last, count, recs; };

/* follow the leaves from the first; every node of them is marked in used. 1: whole, with rising keys to the end */
static int follow(btree *bt, unsigned long first, byte *used, struct leaves *l)
{
	byte key[2][HFS_MAX_KEYLEN];
	unsigned long nnum;
	int i, k = 0, any = 0;
	node n;
	l->first = l->last = first;
	l->count = l->recs = 0;
	for (nnum = first; nnum; nnum = n.nd.ndFLink) {
		if (nnum >= bt->hdr.bthNNodes || BMTST(used, nnum) || bt_getnode(&n, bt, nnum) == -1 || !sane(&n, 1)) return 0;
		for (i = 0; i < n.nd.ndNRecs; i++, k ^= 1, any = 1) {
			bt->keyunpack(HFS_NODEREC(n, i), key[k]);
			if (any && bt->keycompare(key[k ^ 1], key[k]) >= 0) return 0;
		}
		BMSET(used, nnum);
		l->last = nnum;
		l->count++;
		l->recs += n.nd.ndNRecs;
	}
	return 1;
}

/* the links back of the leaves */
static int linkback(btree *bt, unsigned long first)
{
	unsigned long prev = 0, nnum;
	node n;
	for (nnum = first; nnum; prev = nnum, nnum = n.nd.ndFLink) {
		if (bt_getnode(&n, bt, nnum) == -1) return -1;
		if (n.nd.ndBLink == prev) continue;
		n.nd.ndBLink = prev;
		n.note = HFS_NODE_MOVED;
		if (bt_putnode(&n) == -1 || room(bt->f.vol) == -1) return -1;
	}
	return 0;
}

/* 1: every level of the index names the nodes of the one below, all of them, in their order and with their first keys */
static int indexed(btree *bt, byte *used, const struct leaves *l)
{
	unsigned long up = bt->hdr.bthRoot, down = up, next, prev, pnum;
	byte rec[HFS_MAX_RECLEN], key1[HFS_MAX_KEYLEN], key2[HFS_MAX_KEYLEN];
	node p, c;
	int h, i;
	if (l->count == 0) return up == 0 && bt->hdr.bthDepth == 0;
	if (up == 0 || bt->hdr.bthDepth < 1 || bt->hdr.bthDepth > 8 || bt->hdr.bthFNode != l->first) return 0;
	if (bt_getnode(&p, bt, up) == -1 || p.nd.ndFLink || p.nd.ndBLink) return 0;
	for (h = bt->hdr.bthDepth; h > 1; h--, up = down) {
		down = next = prev = 0;
		for (pnum = up; pnum; pnum = p.nd.ndFLink) {
			if (bt_getnode(&p, bt, pnum) == -1 || !sane(&p, h)) return 0;
			for (i = 0; i < p.nd.ndNRecs; i++) {
				unsigned long child = d_getul(HFS_RECDATA(HFS_NODEREC(p, i)));
				if (down == 0) down = next = child;
				if (child == 0 || child != next || bt_getnode(&c, bt, child) == -1 || !sane(&c, h - 1) || c.nd.ndBLink != prev) return 0;
				n_index(&c, rec, 0);
				bt->keyunpack(rec, key1);
				bt->keyunpack(HFS_NODEREC(p, i), key2);
				if (bt->keycompare(key1, key2)) return 0;
				if (h > 2) {
					if (BMTST(used, child)) return 0;
					BMSET(used, child);
				}
				prev = child;
				next = c.nd.ndFLink;
			}
		}
		if (next) return 0;
	}
	if (bt->hdr.bthDepth > 1) BMSET(used, bt->hdr.bthRoot);
	return down == l->first;
}

static int pick(btree *bt, node *n, unsigned long *from)
{
	while (*from < bt->hdr.bthNNodes && BMTST(bt->map, *from)) ++*from;
	if (*from == bt->hdr.bthNNodes) { hfs_error = "no room for the b*-tree index"; errno = ENOSPC; return -1; }
	n->nnum = *from;
	n->note = HFS_NODE_FRESH;
	BMSET(bt->map, *from);
	return 0;
}

/* make the index anew, level by level, in nodes that no leaf occupies (bt->map); the header is not written before */
static int build(btree *bt, const struct leaves *l)
{
	unsigned long child = l->first, from = 1, first, count, num;
	byte rec[HFS_MAX_RECLEN];
	unsigned int len;
	int height = 1;
	node p, c;
	for (count = l->count; count > 1; child = first) {
		n_init(&p, bt, ndIndxNode, ++height);
		if (pick(bt, &p, &from) == -1) return -1;
		first = p.nnum;
		count = 1;
		for (num = child; num; num = c.nd.ndFLink) {
			if (bt_getnode(&c, bt, num) == -1) return -1;
			n_index(&c, rec, &len);
			if (p.nd.ndNRecs >= HFS_MAX_NRECS || len + 2 > NODEFREE(p)) {
				node q;
				n_init(&q, bt, ndIndxNode, height);
				if (pick(bt, &q, &from) == -1) return -1;
				p.nd.ndFLink = q.nnum;
				q.nd.ndBLink = p.nnum;
				if (bt_putnode(&p) == -1 || room(bt->f.vol) == -1) return -1;
				p = q;
				count++;
			}
			p.rnum = p.nd.ndNRecs - 1;
			n_insertx(&p, rec, len);
		}
		if (bt_putnode(&p) == -1 || room(bt->f.vol) == -1) return -1;
	}
	bt->hdr.bthRoot  = child;
	bt->hdr.bthDepth = l->count ? height : 0;
	return 0;
}

/* 0: the tree is whole; -1: it is not to be mended, or cannot be read */
static int tree(struct mend *m, btree *bt)
{
	hfsvol *vol = m->vol;
	unsigned long nodes = bt->f.cat.u.fil.filPyLen / HFS_BLOCKSZ, size = bt->mapsz, num, spare;
	BTHdrRec was = bt->hdr;
	byte *old = bt->map, *used, *top;
	struct leaves l;
	block b;
	node n;

	if (bt->hdr.bthNNodes > nodes) ERROR(EIO, "b*-tree is larger than its file");
	while (size * 8 < nodes) size += HFS_MAPXSZ;
	if ((used = ALLOC(byte, 2 * size)) == 0) ERROR(ENOMEM, 0);
	top = used + size;		/* header and map */
	memset(top, 0, size);
	BMSET(top, 0);

	/* the header is the last to be written: the file may have grown since */

	bt->map = 0;
	bt->hdr.bthNNodes = nodes;
	for (num = bt->hdrnd.nd.ndFLink; num; num = n.nd.ndFLink) {
		if (num >= nodes || BMTST(top, num) || bt_getnode(&n, bt, num) == -1) goto bad;
		BMSET(top, num);
	}

	/* the first leaf may be gone: then another one has no link back and leads to the end */

	memcpy(used, top, size);
	for (num = 1; !follow(bt, bt->hdr.bthFNode, used, &l); num++) {
		for (; num < nodes; num++) {
			if (bt_getnode(&n, bt, num) == 0 && n.nd.ndBLink == 0 && sane(&n, 1)) break;
		}
		if (num >= nodes) goto bad;
		bt->hdr.bthFNode = num;
		memcpy(used, top, size);
	}
	if (linkback(bt, l.first) == -1) goto bad;

	memcpy(top, used, size);
	if (!indexed(bt, top, &l)) {
		m->changed = 1;
		bt->map = used;
		if (build(bt, &l) == -1) goto bad;
	} else memcpy(used, top, size);

	/* what was in use, or may have been filled last, is erased when it belongs to nothing */

	bt->map = 0;
	for (num = 1, spare = 32; num < nodes; num++) {
		int marked = num < bt->mapsz * 8 && BMTST(old, num);
		if (BMTST(used, num) || !(marked || spare)) continue;
		if (!marked) spare--;
		if (f_getblock(&bt->f, num, &b) == -1) goto bad;
		if (b[0] == 0 && memcmp(b, b + 1, HFS_BLOCKSZ - 1) == 0) continue;
		n_init(&n, bt, ndLeafNode, 1);
		n.nnum = num;
		if (bt_erase(&n) == -1 || room(vol) == -1) goto bad;
		m->changed = 1;
	}

	bt->map = used;
	bt->hdr.bthFNode = l.first;
	bt->hdr.bthLNode = l.last;
	bt->hdr.bthNRecs = l.recs;
	for (num = spare = 0; num < nodes; num++) if (!BMTST(used, num)) spare++;
	bt->hdr.bthFree = spare;
	if (memcmp(used, old, bt->mapsz) || memcmp(&was, &bt->hdr, sizeof was)) {
		bt->flags  |= HFS_BT_UPDATE_HDR;
		vol->cycle |= HFS_CYCLE_SPLIT;
		m->changed = 1;
	}
	FREE(old);
	for (; bt->mapsz < size; bt->mapsz += HFS_MAPXSZ) if (bt_mapnode(bt) == -1) goto fail;
	return v_cycle(vol, 0);

bad:
	/* nothing was written but links back and nodes outside the tree that the header names */
	bt->map = old;
	bt->hdr = was;
	FREE(used);
	ERROR(EIO, "b*-tree leaves are not whole");
fail:
	return -1;
}

/* ---- the records ---- */

/* the leaf records from the first one: while (step(&n) > 0) ... */
static int start(node *n, btree *bt)
{
	n_init(n, bt, ndLeafNode, 1);
	if (bt->hdr.bthFNode && bt_getnode(n, bt, bt->hdr.bthFNode) == -1) return -1;
	n->rnum = -1;
	return 0;
}

static int step(node *n)
{
	return ++n->rnum < n->nd.ndNRecs ? 1 : bt_nextleaf(n);
}

static unsigned long blocks(const ExtDataRec *x)
{
	return (unsigned long)(*x)[0].xdrNumABlks + (*x)[1].xdrNumABlks + (*x)[2].xdrNumABlks;
}

static struct chain *chain(struct mend *m, unsigned long id, int fork)
{
	unsigned long lo = 0, hi = m->nchains;
	while (lo < hi) {
		unsigned long mid = (lo + hi) >> 1;
		const struct chain *c = &m->chains[mid];
		if (c->id < id || (c->id == id && (byte)c->fork < (byte)fork)) lo = mid + 1;
		else hi = mid;
	}
	return lo < m->nchains && m->chains[lo].id == id && (byte)m->chains[lo].fork == (byte)fork ? &m->chains[lo] : 0;
}

/* list the forks that have extents records. 1: done, 0: a record was taken away, once more */
static int overflow(struct mend *m)
{
	node n;
	int r;
	m->nchains = 0;
	if (start(&n, &m->vol->ext) == -1) return -1;
	while ((r = step(&n)) > 0) {
		const byte *rec = HFS_NODEREC(n, n.rnum);
		struct chain *c = m->nchains ? &m->chains[m->nchains - 1] : 0;
		unsigned long len;
		ExtDataRec data;
		ExtKeyRec key;
		r_unpackextkey(rec, &key);
		r_unpackextdata(HFS_RECDATA(rec), &data);
		len = blocks(&data);
		if (c == 0 || c->id != key.xkrFNum || c->fork != key.xkrFkType) {
			if ((c = more(m->chains, m->nchains, sizeof *c)) == 0) return -1;
			m->chains = c;
			c += m->nchains++;
			c->id    = key.xkrFNum;
			c->fork  = key.xkrFkType;
			c->start = c->end = key.xkrFABN;
			c->used  = 0;
		}
		if (len == 0 || c->end != key.xkrFABN) {
			byte pkey[HFS_EXTKEYLEN];
			if (c->id < FIRSTCNID) ERROR(EIO, "extents of a volume file are not whole");
			memcpy(pkey, rec, HFS_RECKEYSKIP(rec));
			m->changed = 1;
			return bt_delete(&m->vol->ext, pkey);
		}
		c->end += len;
	}
	return r == 0 ? 1 : -1;
fail:
	return -1;
}

/* take the extents records of a fork away */
static int unchain(struct mend *m, struct chain *c)
{
	btree *bt = &m->vol->ext;
	unsigned long at, len;
	for (at = c->start; at < c->end; at += len) {
		byte pkey[HFS_EXTKEYLEN];
		ExtDataRec data;
		ExtKeyRec key;
		node n;
		r_makeextkey(&key, c->fork, c->id, at);
		r_packextkey(&key, pkey, 0);
		if (bt_search(bt, pkey, &n) <= 0) return -1;
		r_unpackextdata(HFS_RECDATA(HFS_NODEREC(n, n.rnum)), &data);
		len = blocks(&data);
		if (bt_delete(bt, pkey) == -1) return -1;
	}
	m->changed = 1;
	return 0;
}

/* The lengths of a fork by its extents. Extents records are written before the catalog record when a file grows and taken away
 * before it when it is cut, so there may be more or fewer than it says. Returns whether a length was changed. */
static int lengths(struct mend *m, unsigned long id, int fork, const ExtDataRec *x, ULongInt *physical, ULongInt *logical)
{
	struct chain *c = chain(m, id, fork);
	unsigned long len = blocks(x);
	int diff;
	if (c && c->start == len && (*x)[2].xdrNumABlks) {
		c->used = 1;
		len = c->end;
	}
	len *= m->vol->mdb.drAlBlkSiz;
	diff = *physical != len || *logical > len;
	*physical = len;
	if (*logical > len) *logical = len;
	return diff;
}

/* the catalog file may have grown by extents records that the master directory block does not know of */
static int catalogfile(struct mend *m)
{
	hfsvol *vol = m->vol;
	ULongInt len = vol->mdb.drCTFlSize, logical = 0;
	if (lengths(m, HFS_CNID_CAT, fkData, &vol->mdb.drCTExtRec, &len, &logical)) {
		if (len < vol->mdb.drCTFlSize) ERROR(EIO, "extents of the catalog file are missing");
		vol->mdb.drCTFlSize = len;
		vol->cat.f.cat.u.fil.filLgLen = vol->cat.f.cat.u.fil.filPyLen = len;
		vol->flags |= HFS_VOL_UPDATE_MDB | HFS_VOL_UPDATE_ALTMDB;
	}
	return 0;
fail:
	return -1;
}

static unsigned long place(unsigned long parid, const char *name)
{
	while (*name) parid = parid * 31 + *(const unsigned char *)name++;
	return parid;
}

static struct group *group(struct mend *m, unsigned long id)
{
	unsigned long lo = 0, hi = m->ngroups;
	while (lo < hi) {
		unsigned long mid = (lo + hi) >> 1;
		if (m->groups[mid].id < id) lo = mid + 1;
		else hi = mid;
	}
	return lo < m->ngroups && m->groups[lo].id == id ? &m->groups[lo] : 0;
}

/* list the parent IDs of the catalog */
static int groups(struct mend *m)
{
	node n;
	int r;
	m->ngroups = 0;
	m->lastid = FIRSTCNID - 1;
	if (start(&n, &m->vol->cat) == -1) return -1;
	while ((r = step(&n)) > 0) {
		const byte *rec = HFS_NODEREC(n, n.rnum);
		struct group *g = m->ngroups ? &m->groups[m->ngroups - 1] : 0;
		unsigned long id;
		CatDataRec data;
		CatKeyRec key;
		r_unpackcatkey(rec, &key);
		r_unpackcatdata(HFS_RECDATA(rec), &data);
		id = key.ckrParID;
		if (g == 0 || g->id != id) {
			if ((g = more(m->groups, m->ngroups, sizeof *g)) == 0) return -1;
			m->groups = g;
			g += m->ngroups++;
			memset(g, 0, sizeof *g);
			g->id = id;
		}
		switch (data.cdrType) {
		case cdrDirRec: g->dirs++; id = data.u.dir.dirDirID; break;
		case cdrFilRec: g->files++; id = data.u.fil.filFlNum; break;
		default:
			g->thread = data.cdrType;
			g->place  = place(data.u.dthd.thdParID, data.u.dthd.thdCName);
		}
		if (id > m->lastid) m->lastid = id;
	}
	return r;
}

static int drop(struct mend *m, const CatKeyRec *key)
{
	byte pkey[HFS_CATKEYLEN];
	r_packcatkey(key, pkey, 0);
	m->changed = 1;
	return bt_delete(&m->vol->cat, pkey);
}

static unsigned long number(const CatDataRec *data)
{
	return data->cdrType == cdrDirRec ? data->u.dir.dirDirID : data->cdrType == cdrFilRec ? data->u.fil.filFlNum : 0;
}

/* An object and its thread disagree. If the thread names another record of the object, this one is the second name of an
 * object that was being moved, and goes; else the thread is old. */
static int disagree(struct mend *m, const CatKeyRec *key, unsigned long id)
{
	CatDataRec thread, other;
	node n;
	int r;
	if (v_catsearch(m->vol, id, "", &thread, 0, &n) <= 0) return -1;
	if (thread.u.dthd.thdParID != key->ckrParID || d_relstring(thread.u.dthd.thdCName, key->ckrCName)) {
		if ((r = v_catsearch(m->vol, thread.u.dthd.thdParID, thread.u.dthd.thdCName, &other, 0, 0)) == -1) return -1;
		if (r && number(&other) == id) return drop(m, key);
	}
	thread.u.dthd.thdParID = key->ckrParID;
	strcpy(thread.u.dthd.thdCName, key->ckrCName);
	m->changed = 1;
	return v_putcatrec(&thread, &n);
}

/* a folder without its thread */
static int addthread(struct mend *m, const CatKeyRec *key, unsigned long id)
{
	byte record[HFS_MAX_CATRECLEN];
	unsigned int len;
	CatDataRec data;
	CatKeyRec tkey;
	memset(&data, 0, sizeof data);
	data.cdrType = cdrThdRec;
	data.u.dthd.thdParID = key->ckrParID;
	strcpy(data.u.dthd.thdCName, key->ckrCName);
	r_makecatkey(&tkey, id, "");
	r_packcatrec(&tkey, &data, record, &len);
	m->changed = 1;
	return bt_space(&m->vol->cat, 1) == -1 ? -1 : bt_insert(&m->vol->cat, record, len);
}

/* A file met under a second name: the record that was changed later stays, it is the one that was still in use. */
static int twice(struct mend *m, const CatKeyRec *key, const CatDataRec *data)
{
	node n;
	int r;
	if (start(&n, &m->vol->cat) == -1) return -1;
	while ((r = step(&n)) > 0) {
		const byte *rec = HFS_NODEREC(n, n.rnum);
		CatDataRec other;
		CatKeyRec okey;
		r_unpackcatdata(HFS_RECDATA(rec), &other);
		if (other.cdrType != cdrFilRec || other.u.fil.filFlNum != data->u.fil.filFlNum) continue;
		r_unpackcatkey(rec, &okey);
		return drop(m, (unsigned long)other.u.fil.filMdDat > (unsigned long)data->u.fil.filMdDat ? key : &okey);
	}
	return -1;
}

/* every file and folder of the catalog. 1: all in order, 0: a record came or went, once more */
static int objects(struct mend *m)
{
	hfsvol *vol = m->vol;
	unsigned long i, files = 0, dirs = 0;
	struct group *g;
	node n;
	int r;

	if (groups(m) == -1) goto fail;
	FREE(m->ids);
	if ((m->ids = calloc((m->lastid >> 3) + 1, 1)) == 0) ERROR(ENOMEM, 0);

	if (start(&n, &vol->cat) == -1) goto fail;
	while ((r = step(&n)) > 0) {
		const byte *rec = HFS_NODEREC(n, n.rnum);
		CatDataRec data;
		CatKeyRec key;
		unsigned long id;
		int diff;
		r_unpackcatdata(HFS_RECDATA(rec), &data);
		if ((id = number(&data)) == 0) continue;
		r_unpackcatkey(rec, &key);
		g = group(m, id);
		if (data.cdrType == cdrDirRec) {
			if (g == 0 || g->thread == 0) return addthread(m, &key, id);
			if (g->thread != cdrThdRec) ERROR(EIO, "folder and file with one ID");
			if (g->place != place(key.ckrParID, key.ckrCName)) return disagree(m, &key, id);
			g->seen = 1;
			diff = data.u.dir.dirVal != (UInteger)(g->files + g->dirs);
			data.u.dir.dirVal = g->files + g->dirs;
			if (id == HFS_CNID_ROOTDIR && strcmp(vol->mdb.drVN, key.ckrCName) && strlen(key.ckrCName) < sizeof vol->mdb.drVN) {
				strcpy(vol->mdb.drVN, key.ckrCName);
				vol->flags |= HFS_VOL_UPDATE_MDB;
			}
		} else {
			if (g) {
				if (g->thread != cdrFThdRec) ERROR(EIO, "folder and file with one ID");
				if (g->place != place(key.ckrParID, key.ckrCName)) return disagree(m, &key, id);
				g->seen = 1;
			}
			if (BMTST(m->ids, id)) return twice(m, &key, &data);
			BMSET(m->ids, id);
			diff = lengths(m, id, fkData, &data.u.fil.filExtRec, &data.u.fil.filPyLen, &data.u.fil.filLgLen);
			diff |= lengths(m, id, fkRsrc, &data.u.fil.filRExtRec, &data.u.fil.filRPyLen, &data.u.fil.filRLgLen);
		}
		if (diff) {
			m->changed = 1;
			if (v_putcatrec(&data, &n) == -1) goto fail;
		}
	}
	if (r == -1) goto fail;

	for (i = 0; i < m->ngroups; i++) {
		g = &m->groups[i];
		if (g->id == HFS_CNID_ROOTPAR) continue;
		if (!g->seen) {
			CatKeyRec key;
			if (g->files || g->dirs || g->id == HFS_CNID_ROOTDIR) ERROR(EIO, "records of a folder that is not there");
			r_makecatkey(&key, g->id, "");
			return drop(m, &key);
		}
		files += g->files;
		dirs  += g->dirs;
		if (g->id == HFS_CNID_ROOTDIR) {
			vol->mdb.drNmFls    = g->files;
			vol->mdb.drNmRtDirs = g->dirs;
		}
	}
	vol->mdb.drFilCnt = files;
	vol->mdb.drDirCnt = dirs;
	if ((unsigned long)vol->mdb.drNxtCNID <= m->lastid) vol->mdb.drNxtCNID = m->lastid + 1;
	return 1;
fail:
	return -1;
}

/* ---- the blocks ---- */

static int mark(struct mend *m, byte *map, const ExtDescriptor *x, int n)
{
	unsigned long at, len;
	for (; n--; x++) {
		for (at = x->xdrStABN, len = x->xdrNumABlks; len--; at++) {
			if (at >= m->vol->mdb.drNmAlBlks) ERROR(EIO, "extent beyond the end of the volume");
			if (BMTST(map, at)) ERROR(EIO, "two files in one block");
			BMSET(map, at);
		}
	}
	return 0;
fail:
	return -1;
}

/* the volume bitmap from everything that has blocks */
static int bitmap(struct mend *m)
{
	hfsvol *vol = m->vol;
	unsigned long size = (unsigned long)vol->vbmsz * HFS_BLOCKSZ, at, spare = 0;
	byte *map = calloc(size, 1);
	node n;
	int r, i;
	if (map == 0) ERROR(ENOMEM, 0);
	if (mark(m, map, vol->mdb.drXTExtRec, 3) == -1 || mark(m, map, vol->mdb.drCTExtRec, 3) == -1) goto fail;
	if (vol->mdb.drEmbedSigWord && mark(m, map, &vol->mdb.drEmbedExtent, 1) == -1) goto fail;
	if (start(&n, &vol->ext) == -1) goto fail;
	while ((r = step(&n)) > 0) {
		ExtDataRec data;
		r_unpackextdata(HFS_RECDATA(HFS_NODEREC(n, n.rnum)), &data);
		if (mark(m, map, data, 3) == -1) goto fail;
	}
	if (r == -1 || start(&n, &vol->cat) == -1) goto fail;
	while ((r = step(&n)) > 0) {
		CatDataRec data;
		r_unpackcatdata(HFS_RECDATA(HFS_NODEREC(n, n.rnum)), &data);
		if (data.cdrType == cdrFilRec &&
		    (mark(m, map, data.u.fil.filExtRec, 3) == -1 || mark(m, map, data.u.fil.filRExtRec, 3) == -1)) goto fail;
	}
	if (r == -1) goto fail;
	for (at = 0; at < size * 8; at++) {
		if (at >= vol->mdb.drNmAlBlks) {
			if (BMTST(vol->vbm, at)) BMSET(map, at);
		} else if (!BMTST(map, at)) spare++;
	}

	/* the changes so far go out before a block is free */

	if (v_cycle(vol, 1) == -1) goto fail;
	for (i = 0; i < vol->vbmsz; i++) {
		if (memcmp(vol->vbm[i], map + (unsigned long)i * HFS_BLOCKSZ, HFS_BLOCKSZ) == 0) continue;
		memcpy(vol->vbm[i], map + (unsigned long)i * HFS_BLOCKSZ, HFS_BLOCKSZ);
		vol->vbmchg |= 1u << i;
		vol->flags |= HFS_VOL_UPDATE_VBM;
		m->changed = 1;
	}
	if (vol->mdb.drFreeBks != spare) m->changed = 1;
	vol->mdb.drFreeBks = spare;
	FREE(map);
	return 0;
fail:
	FREE(map);
	return -1;
}

/*
 * NAME:	vol->mend()
 * DESCRIPTION:	make a volume whole that was not unmounted, or have it read only
 */
void v_mend(hfsvol *vol)
{
	unsigned long i;
	struct mend m;
	MDB was = vol->mdb;
	int r, tries;

	memset(&m, 0, sizeof m);
	m.vol = vol;
	if (tree(&m, &vol->ext) == -1) goto fail;
	while ((r = overflow(&m)) == 0) ;
	if (r == -1 || catalogfile(&m) == -1 || tree(&m, &vol->cat) == -1) goto fail;
	for (tries = 0; (r = objects(&m)) == 0; tries++) if (tries == 64) ERROR(EIO, "too many faults in the catalog");
	if (r == -1) goto fail;
	for (i = 0; i < m.nchains; i++) {
		if (m.chains[i].id >= FIRSTCNID && !m.chains[i].used && unchain(&m, &m.chains[i]) == -1) goto fail;
	}
	if (bitmap(&m) == -1) goto fail;
	if (m.changed || memcmp(&was, &vol->mdb, sizeof was)) {
		vol->flags |= HFS_VOL_UPDATE_MDB;
		if (v_flush(vol) == -1) goto fail;
	}
	goto done;

fail:
	vol->flags |= HFS_VOL_READONLY;
done:
	FREE(m.groups);
	FREE(m.chains);
	FREE(m.ids);
}
