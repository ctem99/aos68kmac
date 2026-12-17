/* Hardware probe: RECORDS set, the program records the Kickstart extension holds (cart/diag.h D_RECORDS, struct rc_tab;
 * C:LoadRecords builds the table from ENV:Records: docs/bootmenu.md "Program records"). Each record as a line of
 * ENV:Records reads: the key, in double quotes when it holds a space, then the settings in the words of
 * amiga/records.h; a cell or value records.h does not name shows as "cell <id>=<value>"; a c2p routine (C2P=, cart/diag.h
 * struct rc_c2p) as amiga/loadrecords.c reads it, with the names it leaves out at their defaults left out here too. */
#include "hwp.h"
#include "../../amiga/records.h"

static void set_text(char *b, u32 size, const struct rc_set *s)
{
	u32 i, j;
	for (i = 0; i < RC_NAMES && rc_names[i].id != s->id; i++) ;
	if (i < RC_NAMES)
		for (j = 0; j < rc_names[i].n; j++)
			if (rc_names[i].w[j].val == s->val) { sfmt(b, size, S_RC_SET, rc_names[i].name, rc_names[i].w[j].word); return; }
	sfmt(b, size, S_RC_CELL, (u32)s->id, s->val);
}

/* the text [b + n, b + size) of one part of C2P= */
#define CA(...) do { sfmt(b + n, size - n, __VA_ARGS__); n = slen(b); } while (0)
static void c2p_val(char *b, u32 size, int name, const struct dx_c2p_val *f)
{
	u32 n = slen(b);
	if (!f->size) return;
	CA(S_RC_VAL, T(name), (s32)f->off);
	if (f->size == 2) CA(S_RC_VALW);
	if (f->shl) CA(S_RC_SHL, (u32)f->shl);
}
static void c2p_text(char *b, u32 size, const struct rc_c2p *c)
{
	const struct dx_c2p *t = &c->t;
	u32 n = slen(b), i;
	CA(S_RC_C2P);
	for (i = 0; i < c->nsig && i < RC_SIG; i++) CA(S_RC_HEX, (u32)c->sig[i]);
	if (t->ck.size) c2p_val(b, size, S_RC_CHUNKY, &t->ck);
	else CA(S_RC_REG, T(S_RC_CHUNKY), t->rck & 8 ? 'a' : 'd', (u32)(t->rck & 7));
	n = slen(b);
	CA(t->pstep ? S_RC_REG : S_RC_PLIST, T(S_RC_PLANES), t->rpl & 8 ? 'a' : 'd', (u32)(t->rpl & 7));
	if (t->pstep) CA(S_RC_NUM, T(S_RC_STEP), t->pstep);
	CA(S_RC_NUM, T(S_RC_DEPTH), (u32)t->depth);
	CA(S_RC_SIZE, (u32)t->w, (u32)t->h);
	if (t->cmod) CA(S_RC_NUM, T(S_RC_CHUNKROW), (u32)t->cmod);
	CA(S_RC_NUM, T(S_RC_PLANEROW), (u32)t->bpr);
	CA(S_RC_NUM, T(S_RC_RECORDS), (u32)t->nrec);
	if (t->cbase) {
		if (t->cbase > 16) CA(S_RC_CTXPC); else CA(S_RC_CTXR, (t->cbase - 1) & 8 ? 'a' : 'd', (u32)((t->cbase - 1) & 7));
		if (t->cofs) CA(S_RC_OFS, t->cofs < 0 ? '-' : '+', t->cofs < 0 ? (u32)-t->cofs : (u32)t->cofs);
	}
	c2p_val(b, size, S_RC_WIDTH, &t->cw);
	c2p_val(b, size, S_RC_ROWS, &t->ch);
	c2p_val(b, size, S_RC_OFFSET, &t->cpo);
	n = slen(b);
	if (t->cmask) CA(S_RC_IF, (s32)t->cif, (u32)t->cmask, (u32)t->cval);
	if (t->cxm) CA(S_RC_WIDE, (s32)t->cif, (u32)t->cxm);
	if (t->cym) CA(S_RC_TALL, (s32)t->cif, (u32)t->cym);
	if (c->tlen) CA(S_RC_NUM, T(S_RC_DISPLACED), (u32)c->tlen);
}

void set_records(void)
{
	const struct dx_ent *e = dx_find(D_RECORDS);
	const struct rc_tab *t;
	u32 a, i, k, n;
	head(S_H_REC);
	if (!e) { notdone(S_NOT_READ, S_RC_O, T(S_R_NODIAG)); return; }
	a = R32(e->addr);
	if (!a) { P(S_RC_NONE); return; }
	t = (const struct rc_tab *)a;
	k = safe_rd(a, 4);
	if ((a & 3) || safe_fault || k != RC_MAGIC || t->version != RC_VERSION || t->size < sizeof *t) {
		notdone(S_NOT_READ, S_RC_TAB, T(S_RC_R_MAGIC), a);
		return;
	}
	n = t->n;
	if (n > (t->size - sizeof *t) / sizeof(struct rc_ent)) n = (t->size - sizeof *t) / sizeof(struct rc_ent);
	P(S_RC_SUM, a, (u32)t->version, t->n, plural(t->n, S_RC_REC1, S_RC_RECN), t->lines, plural(t->lines, S_RC_LINE1, S_RC_LINEN),
	  t->bad, plural(t->bad, S_RC_LINE1, S_RC_LINEN));
	for (i = 0; i < n; i++) {
		const struct rc_ent *r = &t->ent[i];
		char key[RC_KEY + 2], l[700];
		u32 m = 0, q = 0;
		for (k = 0; k < RC_KEY - 1 && r->key[k]; k++) if (r->key[k] == ' ' || r->key[k] == '\t') q = 1;
		if (q) key[m++] = '"';
		for (k = 0; k < RC_KEY - 1 && r->key[k]; k++) key[m++] = r->key[k];
		if (q) key[m++] = '"';
		key[m] = 0;
		l[0] = 0;
		for (k = 0; k < r->n && k < RC_SETS; k++) {
			u32 o = slen(l);
			if (k) { scpy(l + o, T(S_RC_SEP), sizeof l - o); o = slen(l); }
			set_text(l + o, sizeof l - o, &r->set[k]);
		}
		if (r->c2p) {
			u32 o = slen(l);
			if (r->n) { scpy(l + o, T(S_RC_SEP), sizeof l - o); o = slen(l); }
			if (r->c2p < a || r->c2p + sizeof(struct rc_c2p) > a + t->size) scpy(l + o, T(S_RC_C2P_BAD), sizeof l - o);
			else c2p_text(l, sizeof l, (const struct rc_c2p *)r->c2p);
		}
		P(S_RC_ENT, r->line, key, l);
	}
}
