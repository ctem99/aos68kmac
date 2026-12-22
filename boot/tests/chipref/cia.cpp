// sim run cases.bin out.bin: Minimig's 8520 for chipref.py's CIA records. For each event: the byte read (16), IRQ (16), the
// time of day (32) as it stands. A count of the E-clock is one clock here. Taken out, all of it below the port's tick:
// the two E-clocks a timer waits after its start, and the count at which it stands at 0 before it is loaded anew: a timer
// of the E-clock begins one count further on, and what it holds is told as the count it has still to go (0 for that one)
#include "Vtop.h"
#include "Vtop___024root.h"
#include "verilated.h"
#include <cstdio>
#include <vector>
typedef unsigned short u16; typedef unsigned u32;
static std::vector<u16> rd(const char *p) { FILE *f = fopen(p, "rb"); std::vector<u16> v; unsigned char b[2]; while (fread(b, 1, 2, f) == 2) v.push_back(b[0] << 8 | b[1]); fclose(f); return v; }
static FILE *o;
static void p16(int v) { fputc(v >> 8 & 255, o); fputc(v & 255, o); }
static Vtop *t;
#define T(x, f) t->rootp->top__DOT__##x##__DOT__##f
static bool again[2];                                           // the count since the last reload: none
static void clk(int e) { t->eclk = e; t->clk = 0; t->eval(); t->clk = 1; t->eval(); }
static int lat(int b) { return b ? T(b, tmlh) << 8 | T(b, tmll) : T(a, tmlh) << 8 | T(a, tmll); }
static bool eclocked(int b) { int c = b ? T(b, tmcr) : T(a, tmcr); return (c & 1) && !(c & (b ? 0x60 : 0x20)); }
static void whole(bool in)                                      // in: the counters as the chip has them; else as they run here
{
	for (int b = 0; b < 2; b++) if (eclocked(b)) {
		int v = b ? T(b, tmr) : T(a, tmr);
		if (in) v = again[b] ? 0 : v + 1;
		else if ((again[b] = !v)) v = lat(b);
		else v--;
		if (b) T(b, tmr) = v; else T(a, tmr) = v;
	}
}
int main(int ac, char **av)
{
	auto cs = rd(av[2]); o = fopen(av[3], "wb"); t = new Vtop;
	const int N = 8 + 5 * 120;
	for (size_t i = 0; i + N <= cs.size(); i += N) {
		const u16 *q = &cs[i], *e = q + 8;
		u32 hz = q[2] << 16 | q[3], k = q[4], acc = 0;
		t->wr = t->rd = 0; t->tick = 0; t->reset = 1; for (int j = 0; j < 4; j++) clk(0);
		t->reset = 0; again[0] = again[1] = false; for (int j = 0; j < 4; j++) clk(0);
		for (int j = 0; j < 120; j++, e += 5) {
			int d = e[0], n = e[1], op = e[2], r = e[3], x = 0;
			for (int z = 0; z < d; z++) {
				T(a, start_delay) = T(b, start_delay) = 3; t->eclk = 1; t->eval();
				bool ua = T(a, underflow), ub = T(b, underflow), ra = eclocked(0), rb = eclocked(1);
				clk(1);
				if (ra) again[0] = ua && eclocked(0);
				if (rb) again[1] = ub && eclocked(1);
			}
			if (!q[0]) { acc += d * k; n = acc >= hz; if (n) acc -= hz; }
			for (int z = 0; z < n; z++) {
				t->tick = 1; clk(0); t->tick = 0;
				// Minimig adds the carry out of bit 11 a clock later, and an alarm set to the value between is met: WinUAE has it too
				// (cs_ciatodbug), Commodore's papers have not; taken out
				if (T(d, count_ena) && T(d, todcarry)) { T(d, tod) = (T(d, tod) + 0x1000) & 0xFFFFFF; T(d, todcarry) = 0; }
				clk(0); clk(0); clk(0);
			}
			whole(true); T(a, start_delay) = T(b, start_delay) = 0;
			if (op) {
				t->rs = r; t->din = e[4]; t->wr = op == 2; t->rd = op == 1; t->clk = 0; t->eval(); x = t->dout;
				clk(0); t->wr = t->rd = 0;
			}
			clk(0); clk(0); clk(1);                                       // the load by TxHI waits for the E-clock
			T(a, start_delay) = T(b, start_delay) = 0;
			whole(false); t->eval();
			p16(x); p16(t->irq); p16(T(d, tod) >> 16); p16(T(d, tod) & 65535);
		}
	}
	fclose(o); return 0;
}
