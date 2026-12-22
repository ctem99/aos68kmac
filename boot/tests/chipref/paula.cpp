// sim play cases.bin out.bin: one of Minimig's audio channels for chipref.py's PLAY records. For each case: the number of
// changes of the sample (32 bits) and each one's colour clock (32) and byte (16); the number of interrupts (32) and their
// colour clocks (32); the clocks at which the mixer's output was not sample x volume (32)
#include "Vtop.h"
#include "Vtop___024root.h"
#include "verilated.h"
#include <cstdio>
#include <cstdlib>
#include <vector>
typedef unsigned short u16; typedef unsigned u32;
static std::vector<u16> rd(const char *p) { FILE *f = fopen(p, "rb"); std::vector<u16> v; unsigned char b[2]; while (fread(b, 1, 2, f) == 2) v.push_back(b[0] << 8 | b[1]); fclose(f); return v; }
static FILE *o;
static void p16(int v) { fputc(v >> 8 & 255, o); fputc(v & 255, o); }
static void p32(u32 v) { p16(v >> 16); p16(v); }
static Vtop *t;
#define A(n, x) t->rootp->top__DOT__p__DOT__ach##n##__DOT__##x
#define CH(x) (c == 0 ? A(0, x) : c == 1 ? A(1, x) : c == 2 ? A(2, x) : A(3, x))
static const u16 *mem;
static int hp, irq;            // irq: the requests of the colour clock ending, taken before its edge
// Minimig counts the word thrown away at the start and the buffer's first word both, and plays the first buffer a word short; by
// the Hardware Reference Manual (5, The Audio State Machine) and WinUAE (audio.cpp, state 5) the buffer is whole: that count is undone
static void first(int after)
{
	static int len[4];
	#define F(n) if (!after) len[n] = A(n, audio_state) == 3 && A(n, AUDxDAT) && (hp & 1) ? A(n, lencnt) : -1; else if (len[n] >= 0 && A(n, audio_state) == 2) A(n, lencnt) = len[n];
	F(0) F(1) F(2) F(3)
}
static bool busy() { return t->wr_reg != 0xFF || (hp > 27 && hp < 54); }      // a write takes a whole colour clock, and none of the audio slots
static void clk()
{
	// a channel with a length of one word is silenced by Minimig alone, against the noise of a stopped one: not Paula's
	A(0, silence) = A(1, silence) = A(2, silence) = A(3, silence) = 0;
	t->hpos = hp; t->strhor = hp == 13; t->clk = 0; t->eval(); t->mem_q = mem[t->adr & 2047]; t->eval(); if (hp & 1) irq = t->irq;
	first(0); t->clk = 1; t->eval(); first(1);
	hp = hp == 453 ? 0 : hp + 1; if (!(hp & 1)) t->wr_reg = 0xFF;
}
static void wr(int r, int v) { while ((hp & 1) || busy()) clk(); t->wr_reg = r >> 1; t->wr_dat = v; clk(); clk(); }
int main(int ac, char **av)
{
	auto cs = rd(av[2]); o = fopen(av[3], "wb"); t = new Vtop;
	const int N = 16 + 40 * 3 + 2048;
	for (size_t i = 0; i + N <= cs.size(); i += N) {
		const u16 *q = &cs[i], *e = q + 16; mem = q + 136;
		int c = q[0], man = q[1], n = q[2], ne = q[3], delay = q[4], k, b = 0xA0 + 16 * c, w = 1, was = -1, bad = 0, still = 0, v = q[6];
		double cps = q[10] ? 3579545 / 22254.5 : 3546895 / 22254.5;
		long T, ack = -1;
		std::vector<u32> st, sv, it;
		t->reset = 1; t->dmaen = 0; t->pend = 0; t->wr_reg = 0xFF; hp = 0; for (k = 0; k < 460; k++) clk();
		t->reset = 0; hp = q[9] % 454;
		wr(b, 0); wr(b + 2, q[7]); wr(b + 4, q[8]); wr(b + 6, q[5]); wr(b + 8, q[6]);
		if (hp & 1) clk();
		for (T = k = 0; T < n * cps; T++) {
			while (k < ne && T >= e[3 * k] * cps && !busy()) {
				int r = e[3 * k + 1], x = e[3 * k + 2]; k++;
				if (r == 0x96) { t->dmaen = x ? 1 << c : 0; t->pend = x ? 0 : 1 << c; ack = -1; }      // the request left set while the DMA is off: cleared, Paula goes on with the word it has
				else { t->wr_reg = (b + r) >> 1; t->wr_dat = x; if (r == 8) v = x; }
			}
			if (ack >= 0 && T >= ack && !busy()) {
				if (man) { t->wr_reg = (b + 10) >> 1; t->wr_dat = mem[w++ & 2047]; }
				t->pend = 0; ack = -1;
			}
			clk(); clk();
			if (irq >> c & 1 && !(t->pend >> c & 1)) { t->pend = 1 << c; it.push_back(T); ack = T + (long)(delay * cps); }
			signed char s = (signed char)CH(sample);
			int m = (v & 127) > 64 ? 64 : v & 127, out = (int)((c == 0 || c == 3 ? t->l : t->r) << 17) >> 17, oth = c == 0 || c == 3 ? t->r : t->l;
			if ((unsigned char)s != was) { was = (unsigned char)s; st.push_back(T); sv.push_back(was); still = 0; }
			else if (CH(audvol) == (v & 127) && ++still > 2 && (out != s * (m == 64 ? 63 : m) || oth)) bad++;      // Minimig's mixer takes 64 as 63
		}
		p32(st.size()); for (size_t j = 0; j < st.size(); j++) { p32(st[j]); p16(sv[j]); }
		p32(it.size()); for (u32 x : it) p32(x);
		p32(bad);
	}
	fclose(o);
	return 0;
}
