/* the virtual CIAs of cart/vecs.c (as CIA_C: chipref.py cuts them out) as chip.c and the tick use them, for chipref.py's
 * CIA records: run() works n of them off from in to out; an event's byte read, the interrupt, the time of day */
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef short s16;
static u8 page[2][0x1000];
volatile u8 *ciaa_p, *ciab_p;
#define CIAA(n) (ciaa_p[(n) * 0x100])
#define CIAB(n) (ciab_p[(n) * 0x100])
#define CW(r) cw_intreq
#define BEAM_STOPPED() 0
static u16 cw_intreq, intreq;
static u8 blit_new;
volatile u8 icr_taken_a, icr_taken_b;
int rmode, pad_mode;
void ir_show(void) { }
void pad_clock(void) { }
void cia_tod_page(int b) { (void)b; }
static u32 cia_acc;
#pragma GCC diagnostic ignored "-Wunused-variable"
#include CIA_C
void init(void) { }
/* the flags a read took are dropped, the interrupt line follows */
static void flags(void)
{
	if (icr_taken_a) { pend_a &= (u8)~icr_taken_a; icr_taken_a = 0; }
	if (icr_taken_b) { pend_b &= (u8)~icr_taken_b; icr_taken_b = 0; }
	icr_out();
}
/* a tick, or a read by code that no tick interrupts: cia_live, d counts of the E-clock and n lines */
static void step(u32 d, u32 n)
{
	cia_owed += d;
	cia_count(0, n);
	flags();
}
int run(const u16 *q, u16 *o, int n)
{
	for (; n--; ) {
		int b = q[0], i;
		volatile u8 *c;
		ciaa_p = page[0]; ciab_p = page[1]; c = page[b];
		for (i = 0; i < 0x1000; i++) page[0][i] = page[1][i] = 0;
		for (i = 4; i < 8; i++) CIAA(i) = CIAB(i) = 0xFF;
		ta_a = tb_a = ta_b = tb_b = (struct ciat){ 0, 0xFFFF, 0xFFFF };
		tod[0] = tod[1] = (struct ciatod){ .alarm = 0xFFFFFF };
		rmode = q[1]; eclk_hz = (u32)q[2] << 16 | q[3]; tod_k = (u8)q[4]; toda_acc = 0;
		pend_a = pend_b = mask_a = mask_b = lastw_a = lastw_b = 0; tod_lat[0] = tod_lat[1] = 0; cia_owed = cia_acc = 0; intreq = 0;
		for (i = 0, q += 8; i < 120; i++, q += 5, o += 4) {
			u32 r = q[3];
			step(q[0], q[1]);
			o[0] = 0;
			if (q[2] == 1) {                              /* chip.c cia_rd_regs, trace_c; the read-clear stubs of cart.S */
				if (r == 10 && (rmode || tod_lat[b])) tod_hi(b);
				o[0] = c[r * 0x100];
				if (r == 13) cia_icr_read(b);
				if (r == 8 && (rmode || tod_lat[b])) tod_free(b);
			} else if (q[2] == 2) { c[r * 0x100] = (u8)q[4]; cia_write(b, r, (u8)q[4]); }
			flags();
			o[1] = c[0xD00] >> 7;
			o[2] = (u16)(tod[b].cnt >> 16); o[3] = (u16)tod[b].cnt;
		}
	}
	return 0;
}
