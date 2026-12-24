/* cart/sprite.c (as SPRITE_C, chipref.py) as the renderer calls it (cart/vecs.c vecs_render, line_spr), for chipref.py's
 * records: line() and field() work n of them off from in to out */
#include SPRITE_C
volatile u16 *cw = (volatile u16 *)0x00DFF000;
u32 chip_mask = 0x1FFE;
int chip_set, chip_aga, chip_ecs;
u8 chip_ntsc;
static u16 px[2048];
static u8 pc[2048], pl[2048];
void init(void) { spr_ent = (u32 *)0x00700000; spr_sv = (u16 *)0x00704000; spr_frame((const u16 *)0x00DFF000); spr_cq = (u8 *)0x00708000; spr_cqm = SPR_CQ; }
static void chip(u16 f) { chip_aga = f >> 1 & 1; chip_ecs = f & 1; }
static int cpw(int res, int spres) { return spres == 3 ? 1 : spres == 2 || (spres == 0 && res == 2) ? 2 : 4; }       /* vecs_render's pw */
/* a line's CLXDAT, pl its pixels: from them at once (*o), and kept with its planes, 5 and 11 bits into their fetch (*q). Bit 0 on
 * its own, without the window's closed part, whose pixels are 0 to the renderer and count */
static void clxdat(int m, int w, int g0, int g1, int x0, int res, int pw, u16 clx, u16 clx2, int dpf, u8 am, u16 *o, u16 *q)
{
	static u32 mem[8 * 48];
	u32 pt[8], mask = chip_mask, c = (u32)clx << 16 | clx2;
	const s32 d[2] = { 0, 0 };
	int i, k, planes = chip_aga ? 8 : 6, fl = dpf ? CX_DPF : 0;
	chip_mask = 0xFFFFFE;
	for (i = 0; i < 8; i++) pt[i] = (u32)&mem[48 * i];
	*o = *q = 0;
	for (i = 0; i < 2; i++, fl = CX_B0, m = 0) {
		if (i && g0 < g1) for (k = g0; k < g1; k++) pl[k] = pl[g0 ? 0 : g1];
		if (i) g0 = g1 = 0;
		spr_cqn = 0; spr_clx = 0;
		spr_later(m, w, g0, g1, x0, res, pw, c, fl, pl, am, 0, 0, 0, 0, 0, 0, 0, 0);
		*o |= spr_clx;
		for (k = 0; k < 8 * 48; k++) mem[k] = 0;
		for (k = 0; k < w; k++) for (int j = 0; j < 8; j++)
			if ((pl[k] ^ am) >> j & 1) { int b = k + (j & 1 ? 11 : 5); mem[48 * j + (b >> 5)] |= 0x80000000u >> (b & 31); }
		spr_clx = 0;
		spr_later(m, w, g0, g1, x0, res, pw, c, fl, 0, 0, pt, d, planes, 0, w, 5, 11, w + 16);
		spr_late();
		*q |= spr_clx;
	}
	*o |= 0x8000; *q |= 0x8000;
	chip_mask = mask;
}
int line(const u16 *c, u16 *o, int n)
{
	for (; n--; c += 464, o += 322) {
		const u16 *s = c + 20, *m = c + 108, *L = c + 144;
		int i, k, w = c[9], res = c[1], pw = cpw(res, c[2]), x0 = (c[8] - 1) * 4, mask, cnt, dpf = c[7];
		u8 am;
		chip(c[0]); am = chip_aga && !dpf ? (u8)(c[4] >> 8) : 0; spr_ln = 0;
		spr_fmode(c[17]); spr_clx = 0; spr_np = 8;
		for (i = 0; i < 8; i++, s += 11) {
			struct spr *q = &S[i];
			q->pos = s[0]; q->ctl = s[1]; q->wb = (u8)s[2]; q->n = (u16)i; q->t = 0; q->armed = (c[16] >> i) & 1; ctlpos(q);
			for (k = 0; k < 4; k++) { ((u16 *)(void *)q->a)[k] = s[3 + k]; ((u16 *)(void *)q->b)[k] = s[7 + k]; }
		}
		for (k = 0; k < w; k++) pl[k] = (u8)L[k] ^ am;
		mask = c[16];
		if (c[15]) { spr_wx = x0; for (i = 0; i < c[15]; i++, m += 3) spr_cut(m[0], m[1], m[2]); mask = spr_cut_end(); }
		cnt = spr_pixels(mask, pl, w, c[10], c[11], x0, res, pw, c[3], c[4], dpf, am, px, pc, 2048);
		for (k = 0; k < 320; k++) o[2 + k] = 0;
		for (k = 0; k < cnt; k++) o[2 + px[k]] = 0x100 | pc[k];
		clxdat(mask, w, c[10], c[11], x0, res, pw, c[5], c[6], dpf, am, &o[0], &o[1]);
	}
	return 0;
}
int field(const u16 *c, u16 *o, int n)
{
	u16 *const r = (u16 *)0x00DFF000, *ram;
	asm("sub.l %0,%0" : "=a"(ram));                                       /* address 0, not a null pointer to the compiler */
	for (; n--; c += 32 + 48 + 48 * 34 + 160 + 4096) {
		const u16 *s = c + 32, *l = s + 48, *L = l + 48 * 34, *mem = L + 160;
		int i, k, y, cnt, dpf = c[7];
		u8 am;
		chip(c[0]); am = chip_aga && !dpf ? (u8)(c[4] >> 8) : 0;
		for (k = 0; k < 4096; k++) ram[k] = mem[k];
		for (k = 0; k < 256; k++) r[k] = 0;
		r[0x1DC >> 1] = 0x1000; r[0x1CE >> 1] = c[9]; r[0x1FC >> 1] = c[1];                       /* the blank's last line: VARVBEN, VBSTOP */
		chip_ntsc = c[9] == 20;
		if (!chip_ecs) r[0x1DC >> 1] = 0;
		else if (c[9] == 25 || c[9] == 20) r[0x1DC >> 1] = c[9] == 25 ? 0x20 : 0;
		for (i = 0; i < 8; i++, s += 6) {
			r[(0x120 >> 1) + 2 * i] = s[0]; r[(0x122 >> 1) + 2 * i] = s[1]; r[(0x140 >> 1) + 4 * i] = s[2]; r[(0x142 >> 1) + 4 * i] = s[3];
			r[(0x144 >> 1) + 4 * i] = s[4]; r[(0x146 >> 1) + 4 * i] = s[5];
		}
		spr_arm = (u8)c[10];
		spr_frame(r);
		for (k = 0; k < 160; k++) pl[k] = (u8)L[k] ^ am;
		for (y = c[8]; y < c[8] + 48; y++, l += 34, o += 161) {
			int m, cut = 0;
			u16 two;
			spr_ln = y;
			for (i = 0; i < l[1]; i++) {
				const u16 *e = l + 2 + 4 * i;
				if (e[3] == 0) spr_move(e[0], e[1]);
				else if (e[3] == 1) spr_move(e[0] | 1, e[1]);
				else cut = 1;
			}
			m = spr_dmaq(y, l[0] ? 8 : 0);
			if (cut) {
				for (i = 0; i < l[1]; i++) if (l[2 + 4 * i + 3] == 2) spr_cut(l[2 + 4 * i], l[2 + 4 * i + 1], l[2 + 4 * i + 2] - 11);
				m = spr_cut_end();
			}
			cnt = spr_pixels(m, pl, 160, 0, 0, (c[11] - 1) * 4, 0, cpw(0, c[2]), c[3], c[4], dpf, am, px, pc, 2048);
			clxdat(m, 160, 0, 0, (c[11] - 1) * 4, 0, cpw(0, c[2]), c[5], c[6], dpf, am, &o[0], &two);
			if (two != o[0]) o[0] = 0;                /* the two ways differ */
			for (k = 0; k < 160; k++) o[1 + k] = 0;
			for (k = 0; k < cnt; k++) o[1 + px[k]] = 0x100 | pc[k];
		}
	}
	return 0;
}
