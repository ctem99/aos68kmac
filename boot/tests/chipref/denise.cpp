// sim line|field cases.bin out.bin: Minimig's sprites for chipref.py (its LINE and FIELD records, 16-bit big-endian
// words). A pixel of the output: bit 8 a sprite is shown, bits 7-0 its colour register, bit 9 Minimig's own choice between
// sprite and playfield differs from the Hardware Reference Manual's (chapter 7, "Setting the Priority Control Register":
// where both playfields have a pixel the one in front decides alone), bit 10 the pixel is not one colour throughout
// (the first of a sprite is given), bit 11 (FIELD) a pair's attach bit changed on the line behind the slots.
#include "Vtop.h"
#include "Vtop___024root.h"
#include "verilated.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
typedef unsigned short u16;
static std::vector<u16> rd(const char *p) { FILE *f = fopen(p, "rb"); std::vector<u16> v; unsigned char b[2]; while (fread(b, 1, 2, f) == 2) v.push_back(b[0] << 8 | b[1]); fclose(f); return v; }
static FILE *o;
static void put(int v) { fputc(v >> 8 & 255, o); fputc(v & 255, o); }
static Vtop *t;
#define D(x) t->rootp->top__DOT__d__DOT__##x
static const u16 *L;                    // the line's playfield pixels from Denise's counter x0 on, w of them, unit clocks each
static const u16 *mem;                  // chip RAM (words) and its size
static int memw, x0, w, unit, g0, g1, clx, chg, con2, dpf, aga;
static u16 px[1024];
static void view(int h, int s)          // the state after clock s of the pixel h
{
	int u = (h - 1 - x0) * 4 + s, k = u < 0 ? -1 : u / unit, v;
	t->pix = k >= 0 && k < w ? L[k] : 0;
	t->eval();
	if (k < 0 || k >= w || !D(window_ena)) return;
	clx |= D(col0__DOT__cl);
	int p1 = con2 & 7, p2 = con2 >> 3 & 7, np = D(nplayfield_masked), c = D(spm0__DOT__sprcode), sel = D(sprsel), pap;
	int f = !(dpf && np == 3) ? (np & 2 ? p2 : np & 1 ? p1 : 7) : con2 & 0x40 ? p2 : p1;
	pap = c != 7 && c <= f;
	v = pap ? 0x100 | D(sprdata) : 0;
	if (pap != sel) v |= 0x200;
	if (u % unit == 0) px[k] = v; else if ((px[k] ^ v) & 0x3FF) { if (!(px[k] & 0x100)) px[k] = v; px[k] |= 0x400; }
}
// SPRxCTL bit 7 is "Sprite attach control bit (odd sprites)" (HRM, SPRxCTL; so WinUAE): Minimig takes an even sprite's too
static void tick(int en, int c1, int c3)
{
	t->clk = 0; t->clk7_en = en; t->c1 = c1; t->c3 = c3; t->eval();
	if (en) {                       // held for the pixel: the pointer goes on with this clock
		unsigned a = t->adr % memw;
		t->mem_q = mem[a]; t->mem48 = (QData)mem[(a + 1) % memw] << 32 | (QData)mem[(a + 2) % memw] << 16 | mem[(a + 3) % memw];
	}
	t->eval(); t->clk = 1; t->eval();
	if (!aga) D(sprm0__DOT__sps0__DOT__attach) = D(sprm0__DOT__sps2__DOT__attach) = D(sprm0__DOT__sps4__DOT__attach) = D(sprm0__DOT__sps6__DOT__attach) = 0;
}
// one lores pixel: the clock with clk7_en first (amiga_clk.v's phases)
static void pix(int seen)
{
	int h = D(hpos);
	tick(1, 0, 0); t->wr_reg = 0xFF; t->wr_dat = 0; t->strhor = 0; if (seen) view(h, 0);
	tick(0, 1, 0); if (seen) view(h, 1);
	tick(0, 1, 1); if (seen) view(h, 2);
	tick(0, 0, 1); if (seen) view(h, 3);
}
static void wr(int r, int v) { t->wr_reg = r >> 1 & 255; t->wr_dat = v; }
static void set(int r, int v) { D(hpos) = 500; wr(r, v); pix(0); }
static void chip(int f) { t->ecs = f & 1; t->aga = aga = f >> 1 & 1; }
static int att() { return D(sprm0__DOT__sps1__DOT__attach) | D(sprm0__DOT__sps3__DOT__attach) << 1 | D(sprm0__DOT__sps5__DOT__attach) << 2 | D(sprm0__DOT__sps7__DOT__attach) << 3; }
// bit 11 of a FIELD line also: a sprite met its position in front of its slots' end (it shows the line before's data; the
// port works a line's slots off at once), or one with 35 ns bits did on the pixel of a write to it, a race no paper decides
static int race(int ah)
{
	int f = 0, r = t->wr_reg << 1;
#define Q(n) if (D(sprm0__DOT__sps##n##__DOT__load) && ah < 0x76 && D(sprm0__DOT__sps##n##__DOT__hstart) + 65 > x0) f = 1; \
	if (r >= 0x140 + 8 * n && r < 0x148 + 8 * n && ah >= 0x72 && D(sprm0__DOT__sps##n##__DOT__hstart_lo) && abs(D(hpos) - D(sprm0__DOT__sps##n##__DOT__hstart)) <= 1) f = 1;
	Q(0) Q(1) Q(2) Q(3) Q(4) Q(5) Q(6) Q(7)
	return f;
}
static void quiet() {
#define Z(n) D(sprm0__DOT__sps##n##__DOT__shifta) = D(sprm0__DOT__sps##n##__DOT__shiftb) = 0; D(sprm0__DOT__sps##n##__DOT__load) = 0; D(sprm0__DOT__sps##n##__DOT__load_d) = 0;
	Z(0) Z(1) Z(2) Z(3) Z(4) Z(5) Z(6) Z(7)
}
static void regs(int res, int spres, int fmode, int c2, int c4, int cx, int cx2, int dp)
{
	t->aga = 1;                     // so that nothing of the case before stays in the registers AGA adds
	set(0x100, (res == 1 ? 0x8000 : res == 2 ? 0x40 : 0) | (dp ? 0x400 : 0)); set(0x104, con2 = c2); set(0x106, 0x0C00 | spres << 6);
	set(0x10C, c4); set(0x098, cx); set(0x10E, cx2); set(0x1FC, fmode); dpf = dp; unit = 4 >> res; pix(0); t->aga = aga;
}
static void window(int strt, int stop, int open)
{
	D(hdiwstrt) = strt; D(hdiwstop) = stop; D(hdiwstrt_lo) = 0; D(hdiwstop_lo) = 0; D(window) = open; D(window_d) = open ? 15 : 0; D(strt_d) = 0; D(stop_d) = 0;
	D(display_ena) = 1; D(l_bpu) = 8;
}
int main(int ac, char **av)
{
	auto cs = rd(av[2]); o = fopen(av[3], "wb"); t = new Vtop;
	static const u16 none[4] = { 0, 0, 0, 0 };
	mem = none; memw = 4;
	t->reset = 1; t->wr_reg = 0xFF; pix(0); pix(0); t->reset = 0;
	if (!strcmp(av[1], "line")) {
		const int N = 464;
		for (size_t i = 0; i + N <= cs.size(); i += N) {
			const u16 *c = &cs[i], *s = c + 20, *m = c + 108;
			int n, k, nm = c[15];
			chip(c[0]);
			for (n = 0; n < 8; n++) set(0x142 + 8 * n, 0);
			regs(c[1], c[2], c[17], c[3], c[4], c[5], c[6], c[7]);
			for (n = 0; n < 8; n++, s += 11) {
				set(0x140 + 8 * n, s[0]); set(0x142 + 8 * n, s[1]);
				if (c[16] >> n & 1) set(0x144 + 8 * n, 0);
			}
#define P(n) { const u16 *q = c + 20 + 11 * n + 3; int b = q[-1]; QData a = 0, z = 0; for (k = 0; k < 4; k++) { a = a << 16 | (2 * k < b ? q[k] : 0); z = z << 16 | (2 * k < b ? q[4 + k] : 0); } \
	D(sprm0__DOT__sps##n##__DOT__datla) = a; D(sprm0__DOT__sps##n##__DOT__datlb) = z; }
			P(0) P(1) P(2) P(3) P(4) P(5) P(6) P(7)
			quiet(); window(c[12], c[13], c[14]);
			x0 = c[8]; w = c[9]; g0 = c[10]; g1 = c[11]; L = c + 144; clx = 0; memset(px, 0, sizeof px);
			D(hpos) = 500; t->strhor = 1; pix(0);
			for (k = 0; D(hpos) < x0 + (w * unit >> 2) + 2; ) {
				if (k < nm && D(hpos) == m[3 * k + 2] + 1) { wr(m[3 * k], m[3 * k + 1]); k++; }
				pix(1);
			}
			put(clx | 0x8000); put(clx | 0x8000);
			for (k = 0; k < w; k++) put(px[k]);
			for (; k < 320; k++) put(0);
		}
	} else {
		// FIELD: 32 words, 8 x 6 sprite registers, 48 lines of 1 + 1 + 8 x 4 words, 320 pixels, 2048 words of chip RAM
		const int H = 32, S = 48, NL = 48, LW = 34, N = H + S + NL * LW + 160 + 4096;
		for (size_t i = 0; i + N <= cs.size(); i += N) {
			const u16 *c = &cs[i], *s = c + H, *l = s + S;
			int n, k, y, y0 = c[8], vbe = c[9];
			chip(c[0]); mem = none; memw = 4; t->spren = 0;
			for (n = 0; n < 8; n++) set(0x142 + 8 * n, 0);
			regs(0, c[2], c[1], c[3], c[4], c[5], c[6], c[7]);
			L = l + NL * LW; mem = L + 160; memw = 4096;
			t->vpos = 5; t->vbl = 1; t->vblend = 0;
			for (n = 0; n < 8; n++, s += 6) {
				set(0x120 + 4 * n, s[0]); set(0x122 + 4 * n, s[1]); set(0x140 + 8 * n, s[2]); set(0x142 + 8 * n, s[3]);
				if (c[10] >> n & 1) set(0x144 + 8 * n, s[4]);
				set(0x146 + 8 * n, s[5]);
			}
			quiet();
			x0 = c[11]; w = 160;
			for (y = 0; y < NL; y++, l += LW) {
				int ah, on = l[0] & 1, ne = l[1], at = 0, ch = 0;
				window(x0, x0 + w, 0); clx = 0; memset(px, 0, sizeof px);
				for (ah = 0; ah < 454; ah++) {
					t->ahpos = ah;
					if (ah == 4) { t->vpos = y0 + y; t->vbl = y0 + y <= vbe; t->vblend = y0 + y == vbe; }
					t->strhor = ah == 11; t->spren = on;
					for (k = 0; k < ne; k++) if (l[2 + 4 * k + 2] == ah) wr(l[2 + 4 * k], l[2 + 4 * k + 1]);
					ch |= race(ah);
					pix(1);
					if (ah == 0x72) at = att(); else if (ah > 0x72) ch |= at ^ att();
				}
				put(clx | 0x8000);
				for (k = 0; k < w; k++) put(px[k] | (ch ? 0x800 : 0));
			}
		}
	}
	fclose(o);
	return 0;
}
