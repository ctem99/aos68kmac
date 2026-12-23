/* cart/paula.c (as PAULA_C, chipref.py) as chip.c, audio.c and vecs.c call it, for chipref.py's PLAY records: play() works n
 * of them off from in to out: 1024 output samples, the interrupts' number and their output samples */
#include PAULA_C
volatile u16 *cw = (volatile u16 *)0x00DFF000;
u32 chip_mask = 0x1FFFFF, paula_k;
u16 intena = 0x7FFF, intreq, adkcon;
static u8 cia[2] = { 0xFF, 0xFF };
volatile u8 *ciaa_p = cia;
void ir_show(void) { }
static u16 queue[1024];
void init(void) { paula_mem(queue); paula_mixer = 1; }
int play(const u16 *q, u16 *o, int n)
{
	for (; n--; q += 16 + 40 * 3 + 2048, o += 1024 + 64) {
		const u16 *e = q + 16, *mem = q + 136;
		int c = q[0], man = q[1], ns = q[2], ne = q[3], delay = q[4], blk = q[11], i, k = 0, w = 1, ni = 0, ack = -1, off = 0, m;
		u32 b = 0xA0 + 16 * (u32)c, bit = 0x80u << c;
		s16 *out = (s16 *)o, l[BLK], r[BLK];
		volatile u16 *ram = (volatile u16 *)0x00100000;
		for (i = 0; i < 2048; i++) { u16 x = mem[i]; __asm__ volatile("" : "+d"(x)); ram[i] = x; }       /* in two steps: gcc 16.2 makes move.w (a0)+,(d,a0,d0.l) of one, a word off */
		paula_k = q[10] ? PAULA_K_NTSC : PAULA_K_PAL;
		for (i = 0; i < 4; i++) { u16 *z = pc[i].mq; pc[i] = (struct pch){ .per = 124 }; pc[i].mq = z; }
		intreq = 0; lag = 0; wall_acc = 0; paula_level = (u8)q[12];
		CRL(b) = 0x00100000u + q[7]; CR(b + 4) = q[8]; CR(b + 6) = q[5]; paula_reg(b + 6, q[5]); CR(b + 8) = q[6]; paula_reg(b + 8, q[6]);
		for (i = 0; i < 1024 + 64; i++) o[i] = 0;
		for (i = 0; i < ns; i += m) {
			for (; k < ne && e[3 * k] <= i; k++) {
				u16 a = e[3 * k + 1], x = e[3 * k + 2];
				if (a == 0x96) { ack = -1; off = !x; if (x) intreq &= (u16)~bit; paula_dmacon(x ? 0 : (u16)(0x200 | 1 << c), x ? (u16)(0x200 | 1 << c) : 0); }
				else if (a == 2) CRL(b) = 0x00100000u + x;
				else { CR(b + a) = x; if (a != 4) paula_reg(b + a, x); }
			}
			while (ack >= 0 && i >= ack) {
				u16 d = mem[w & 2047];
				if (man && (w & 1)) { CR(b + 10) = d; paula_reg(b + 10, d); }
				intreq &= (u16)~bit; ack = -1; paula_ack((u16)bit);
				if (man && !(w & 1)) { CR(b + 10) = d; paula_reg(b + 10, d); }
				w++;
				if (man && intreq & bit) { ack = i; if (ni < 62) o[1024 + 2 + ni] = (u16)i; ni++; }      /* the queue takes words until it is full */
			}
			m = blk;
			if (k < ne && e[3 * k] - i < m) m = e[3 * k] - i;
			if (ack >= 0 && ack - i < m) m = ack - i;
			if (ns - i < m) m = ns - i;
			if (m < 1) m = 1;
			{ int j; for (j = 0; j < m; j++) l[j] = r[j] = 0; }
			{ u32 had = aud_irqs_c;
			paula_render(l, r, m);
			audio_tick((u32)(35 * m + (i & 1)));
			(void)had; }
			for (int j = 0; j < m; j++) out[i + j] = c == 0 || c == 3 ? l[j] : r[j];
			for (int j = 0; j < m; j++) if ((c == 0 || c == 3 ? r[j] : l[j])) out[i + j] = 0x7FFF;
			if (intreq & bit && ack < 0 && !off) { ack = man ? i + m : i + m + delay; if (ni < 62) o[1024 + 2 + ni] = (u16)(i + m - 1); ni++; }
		}
		o[1024] = (u16)ni;
	}
	return 0;
}
