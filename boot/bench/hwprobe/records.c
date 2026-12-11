/* Hardware probe: RECORDS set, the program records the Kickstart extension holds (cart/diag.h D_RECORDS, struct rc_tab;
 * C:LoadRecords builds the table from ENV:Records: docs/bootmenu.md "Program records"). Each record as a line of
 * ENV:Records reads: the key, in double quotes when it holds a space, then the settings in the words of
 * amiga/records.h; a cell or value records.h does not name shows as "cell <id>=<value>". */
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
		char key[RC_KEY + 2], l[400];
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
		P(S_RC_ENT, r->line, key, l);
	}
}
