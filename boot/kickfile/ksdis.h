/* Lengths, branches and address registers written of 68000-68040 instructions, for the search of a Kickstart image's
 * write sites (kssites.h): what tests/m68kdis.py's text gives tests/kssites.py, decoded from the words. Plain C, static
 * functions only: the Kickstart file module (kickfile.c) and the host test (tests/kickfile_test.c, which holds every
 * decoded address against tests/m68kdis.py) include it. Encodings: M68000 Family Programmer's Reference Manual. */
#ifndef KSDIS_H
#define KSDIS_H
#define KS_BASE 0x00F80000u
#define KS_LEN  0x00080000u

enum { KF_NEXT, KF_RTS, KF_END, KF_JMP, KF_BRA, KF_BCC, KF_CALL };   /* KF_END: RTE, RTR, RTD, ILLEGAL */
struct ksins {
	unsigned char len, flow, wr;      /* bytes; KF_*; the address registers written, bit n = An */
	unsigned char mv;                 /* MOVEM: 1 to -(sp), 2 from (sp)+ */
	unsigned short regs;              /* MOVEM: bit n = Dn, 8 + n = An */
	unsigned int to;                  /* branch, JMP, BSR, JSR: the target; 0 computed */
};

static unsigned int ks_w(const unsigned char *rom, unsigned int a) { return (unsigned int)rom[a - KS_BASE] << 8 | rom[a - KS_BASE + 1]; }
static unsigned int ks_l(const unsigned char *rom, unsigned int a) { return ks_w(rom, a) << 16 | ks_w(rom, a + 2); }
static int ks_in(unsigned int a, unsigned int n) { return !(a & 1) && a >= KS_BASE && a - KS_BASE <= KS_LEN - n; }
static unsigned int ks_s16(unsigned int w) { return (w ^ 0x8000u) - 0x8000u; }

/* the extension words' bytes of effective address m (mode << 3 | register), an immediate of imm bytes; -1: no such mode.
 * at: the address of the first; (An)+ and -(An) add An to *wr */
static int ks_ea(const unsigned char *rom, unsigned int m, unsigned int at, int imm, unsigned char *wr)
{
	unsigned int mode = m >> 3 & 7, r = m & 7, x;
	int n;
	if (mode < 3) return 0;
	if (mode < 5) { *wr |= (unsigned char)(1u << r); return 0; }
	if (mode == 5 || (mode == 7 && (r == 0 || r == 2))) return 2;
	if (mode == 7 && r == 1) return 4;
	if (mode == 7 && r == 4) return imm ? imm : -1;
	if (mode == 7 && r != 3) return -1;
	if (!ks_in(at, 2)) return -1;
	x = ks_w(rom, at);
	if (!(x & 0x100)) return 2;
	if ((x & 0x30) == 0 || x & 8) return -1;
	n = 2 + ((x >> 4 & 3) == 2 ? 2 : (x >> 4 & 3) == 3 ? 4 : 0);
	return n + ((x & 3) == 2 ? 2 : (x & 3) == 3 ? 4 : 0);
}

static unsigned int ks_rev(unsigned int w) { unsigned int r = 0, i; for (i = 0; i < 16; i++) if (w >> i & 1) r |= 0x8000u >> i; return r; }

/* the instruction at a; 0: none (an undefined word, or one that runs past the image) */
static int ks_dis(const unsigned char *rom, unsigned int a, struct ksins *q)
{
	unsigned int op, m, sz, r9, d, x;
	int n = 2, k, e;
	if (!ks_in(a, 2)) return 0;
	op = ks_w(rom, a); m = op & 0x3F; sz = op >> 6 & 3; r9 = op >> 9 & 7; d = op >> 8 & 1;
	x = ks_in(a, 4) ? ks_w(rom, a + 2) : 0;
	q->flow = KF_NEXT; q->wr = 0; q->mv = 0; q->regs = 0; q->to = 0;
#define EA(at, imm) do { if ((e = ks_ea(rom, m, a + (unsigned int)(at), imm, &q->wr)) < 0) return 0; n = (at) + e; } while (0)
#define WA(r) (q->wr |= (unsigned char)(1u << (r)))
	switch (op >> 12) {
	case 0:
		if (d && (m >> 3) == 1) { n = 4; break; }                                   /* MOVEP */
		if (d) { if (sz ? m >= 0x3A : 0) return 0; EA(2, 2); break; }               /* BTST ... BSET Dn */
		if (r9 == 4) { if ((m >> 3) == 1 || m >= (sz ? 0x3Au : 0x3Cu)) return 0; EA(4, 0); break; }   /* ... #n */
		if (sz == 3) {
			if (r9 < 3) { EA(4, 0); break; }                                         /* CMP2, CHK2 */
			if (r9 == 3) return 0;
			if (m == 0x3C) { if (r9 == 5) return 0; n = 6; break; }                  /* CAS2 */
			EA(4, 0); break;                                                         /* CAS */
		}
		if (r9 == 7) { EA(4, 0); if (!(x & 0x800) && x & 0x8000) WA(x >> 12 & 7); break; }   /* MOVES */
		k = sz == 2 ? 6 : 4;
		if (m == 0x3C) { if ((r9 != 0 && r9 != 1 && r9 != 5) || sz == 2) return 0; n = 4; break; }   /* to CCR, SR */
		if ((m >> 3) == 1 || (r9 != 6 && m >= 0x3A)) return 0;
		EA(k, 0);
		break;
	case 1: case 2: case 3:
		k = (op >> 12) == 2 ? 4 : 2;
		if ((op >> 12) == 1 && (m >> 3) == 1) return 0;
		EA(2, k);
		m = (op >> 6 & 7) << 3 | r9;
		if ((m >> 3) == 1) { if ((op >> 12) == 1) return 0; WA(r9); break; }         /* MOVEA */
		if (m >= 0x3A) return 0;
		EA(n, 0);
		break;
	case 4:
		if (d) {
			if (sz == 3) {
				if ((m >> 3) == 0 && r9 == 4) break;                                 /* EXTB */
				if ((m >> 3) < 2 || (m >> 3) == 3 || (m >> 3) == 4 || m == 0x3C) return 0;
				EA(2, 0); WA(r9); break;                                             /* LEA */
			}
			if (sz == 1) return 0;
			if ((m >> 3) == 1) return 0;
			EA(2, sz == 0 ? 4 : 2); break;                                           /* CHK */
		}
		if (r9 == 7) {
			if (sz >= 2) {                                                           /* JSR, JMP */
				if ((m >> 3) < 2 || (m >> 3) == 3 || (m >> 3) == 4 || m == 0x3C) return 0;
				EA(2, 0);
				q->flow = sz == 2 ? KF_CALL : KF_JMP;
				if (m == 0x38) q->to = ks_s16(x);
				if (m == 0x39 && ks_in(a + 2, 4)) q->to = ks_l(rom, a + 2);
				if (m == 0x3A) q->to = a + 2 + ks_s16(x);
				break;
			}
			if (sz == 0) return 0;
			if (m < 0x10) break;                                                     /* TRAP */
			if (m < 0x18) { WA(m & 7); WA(7); n = 4; break; }                        /* LINK */
			if (m < 0x20) { WA(m & 7); WA(7); break; }                               /* UNLK */
			if (m < 0x30) { if (m >= 0x28) WA(m & 7); break; }                       /* MOVE USP */
			switch (m) {
			case 0x30: case 0x31: case 0x36: break;                                  /* RESET, NOP, TRAPV */
			case 0x32: n = 4; break;                                                 /* STOP */
			case 0x33: case 0x37: q->flow = KF_END; break;                           /* RTE, RTR */
			case 0x34: n = 4; q->flow = KF_END; break;                               /* RTD */
			case 0x35: q->flow = KF_RTS; break;
			case 0x3A: n = 4; if (x & 0x8000) WA(x >> 12 & 7); break;                /* MOVEC */
			case 0x3B: n = 4; break;
			default: return 0;
			}
			break;
		}
		if (r9 == 4) {
			if (sz == 0 && (m >> 3) == 1) { WA(m & 7); WA(7); n = 6; break; }        /* LINK.L */
			if (sz == 1 && (m >> 3) < 2) break;                                      /* SWAP, BKPT */
			if (sz == 1) { if ((m >> 3) == 3 || (m >> 3) == 4 || m == 0x3C) return 0; EA(2, 0); break; }   /* PEA */
			if (sz >= 2) {
				if ((m >> 3) == 0) break;                                            /* EXT */
				if ((m >> 3) == 1 || (m >> 3) == 3 || m >= 0x3A) return 0;
				EA(4, 0);                                                            /* MOVEM from the registers */
				q->regs = (unsigned short)((m >> 3) == 4 ? ks_rev(x) : x);
				if (m == 0x27) q->mv = 1;
				break;
			}
			if ((m >> 3) == 1 || m == 0x3C) return 0;
			EA(2, 0); break;                                                         /* NBCD */
		}
		if (r9 == 6) {
			if (sz < 2) { if ((m >> 3) == 1) return 0; EA(4, 4); break; }            /* MULx.L, DIVx.L */
			if ((m >> 3) < 2 || (m >> 3) == 4 || m == 0x3C) return 0;
			EA(4, 0);                                                                /* MOVEM to the registers */
			q->regs = (unsigned short)x;
			q->wr |= (unsigned char)(x >> 8);
			if (m == 0x1F) q->mv = 2;
			break;
		}
		if (op == 0x4AFC) { q->flow = KF_END; break; }                               /* ILLEGAL */
		if (r9 == 5) { if (sz == 3 && ((m >> 3) == 1 || m >= 0x3A)) return 0; EA(2, sz == 2 ? 4 : 2); break; }   /* TST, TAS */
		if ((m >> 3) == 1) return 0;
		if ((r9 == 2 || r9 == 3) && sz == 3) { if (r9 == 2 && m >= 0x3A) return 0; EA(2, 2); break; }   /* MOVE to CCR, SR */
		if (m >= 0x3A) return 0;
		EA(2, 0);                                                                    /* NEGX, CLR, NEG, NOT, MOVE from SR, CCR */
		break;
	case 5:
		if (sz == 3) {
			if ((m >> 3) == 1) { if (!ks_in(a, 4)) return 0; n = 4; q->flow = KF_BCC; q->to = a + 2 + ks_s16(x); break; }   /* DBcc */
			if (m >= 0x3A) { if (m == 0x3A) n = 4; else if (m == 0x3B) n = 6; else if (m != 0x3C) return 0; break; }   /* TRAPcc */
			EA(2, 0); break;                                                         /* Scc */
		}
		if ((m >> 3) == 1) { if (!sz) return 0; WA(m & 7); break; }
		if (m >= 0x3A) return 0;
		EA(2, 0);
		break;
	case 6:
		k = (int)(op & 0xFF);
		if (k == 0) { if (!ks_in(a, 4)) return 0; n = 4; q->to = a + 2 + ks_s16(x); }
		else if (k == 0xFF) { if (!ks_in(a, 6)) return 0; n = 6; q->to = a + 2 + ks_l(rom, a + 2); }
		else q->to = a + 2 + (((unsigned int)k ^ 0x80u) - 0x80u);
		q->flow = (op >> 8 & 15) == 0 ? KF_BRA : (op >> 8 & 15) == 1 ? KF_CALL : KF_BCC;
		break;
	case 7:
		if (d) return 0;
		break;
	case 8: case 0xC:
		if (sz == 3) { if ((m >> 3) == 1) return 0; EA(2, 2); break; }               /* DIV, MUL */
		if (d && (m >> 3) < 2) {
			if (sz == 0) { if (m >> 3) { WA(m & 7); WA(r9); } break; }               /* SBCD, ABCD */
			if ((op >> 12) == 8) { if (m >> 3) { WA(m & 7); WA(r9); } n = 4; break; }   /* PACK, UNPK */
			if (sz == 1) { if (m >> 3) { WA(m & 7); WA(r9); } break; }               /* EXG */
			if (m >> 3) { WA(m & 7); break; }
			return 0;
		}
		if ((m >> 3) == 1 || (d && m >= 0x3A)) return 0;
		EA(2, sz == 2 ? 4 : 2);
		break;
	case 9: case 0xD:
		if (sz == 3) { EA(2, d ? 4 : 2); WA(r9); break; }                            /* SUBA, ADDA */
		if (d && (m >> 3) < 2) { if (m >> 3) { WA(m & 7); WA(r9); } break; }         /* SUBX, ADDX */
		if ((!sz && (m >> 3) == 1) || (d && m >= 0x3A)) return 0;
		EA(2, sz == 2 ? 4 : 2);
		break;
	case 0xB:
		if (sz == 3) { EA(2, d ? 4 : 2); break; }                                    /* CMPA */
		if (d && (m >> 3) == 1) { WA(m & 7); WA(r9); break; }                        /* CMPM */
		if ((!sz && (m >> 3) == 1) || (d && m >= 0x3A)) return 0;
		EA(2, sz == 2 ? 4 : 2);
		break;
	case 0xE:
		if (sz != 3) break;
		if (op & 0x800) { if ((m >> 3) == 1 || (m >> 3) == 3 || (m >> 3) == 4 || m == 0x3C) return 0; EA(4, 0); break; }   /* bit fields */
		if ((m >> 3) < 2 || m >= 0x3A) return 0;
		EA(2, 0);
		break;
	case 0xF:
		if (r9 == 1) {                                                               /* the FPU */
			switch (op >> 6 & 7) {
			case 0:
				k = x >> 13;
				if (k == 0 && (op & 0x3F)) return 0;
				if (k == 0) { n = 4; break; }
				if (k == 1) return 0;
				if (k == 2 && (x >> 10 & 7) == 7) { n = 4; break; }                  /* FMOVECR */
				{
					static const unsigned char fs[8] = { 4, 4, 12, 12, 2, 8, 2, 12 };
					EA(4, k >= 4 ? 4 * (((x >> 10) & 1) + ((x >> 11) & 1) + ((x >> 12) & 1)) : fs[x >> 10 & 7]);
				}
				break;
			case 1:
				if ((m >> 3) == 1) { n = 6; q->flow = KF_BCC; q->to = a + 4 + ks_s16(ks_in(a, 6) ? ks_w(rom, a + 4) : 0); break; }
				if (m >= 0x3A) { n = m == 0x3A ? 6 : m == 0x3B ? 8 : m == 0x3C ? 4 : 0; if (!n) return 0; break; }
				EA(4, 0); break;
			case 2: n = 4; q->flow = KF_BCC; q->to = a + 2 + ks_s16(x); break;
			case 3: if (!ks_in(a, 6)) return 0; n = 6; q->flow = KF_BCC; q->to = a + 2 + ks_l(rom, a + 2); break;
			case 4: case 5: EA(2, 0); break;
			default: return 0;
			}
			break;
		}
		if (r9 == 0 && !d && sz == 0) { EA(4, 8); break; }                           /* a 68030's or 68851's PMOVE, PFLUSH, PTEST */
		if (r9 == 2) break;                                                          /* CINV, CPUSH, PFLUSH, PTEST */
		if ((op & 0xFFF8) == 0xF620) { WA(m & 7); WA(x >> 12 & 7); n = 4; break; }   /* MOVE16 */
		if ((op & 0xFFE0) == 0xF600) { if (!(op & 0x10)) WA(m & 7); n = 6; break; }
		return 0;
	default:
		return 0;                                                                    /* line A */
	}
#undef EA
#undef WA
	if (!ks_in(a, (unsigned int)n)) return 0;
	q->len = (unsigned char)n;
	return 1;
}
#endif
