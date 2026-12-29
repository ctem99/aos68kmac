/* macether.device - SANA-II (rev. 2) driver for the Ethernet port of the Quadra 800: National's DP83932 (SONIC).
 * One unit, 0. AmiTCP: db/interfaces "macether dev=DEVS:Networks/macether.device", interface macether0.
 *
 * Sources: [DS] DP83932B data sheet (National, Local Area Network Databook 1992, printed pages 1-288 on); [AN] National
 * AN-746, "Software Driver Programmer's Guide for the DP83932 SONIC"; [AP] Apple's driver and machine table (SuperMario,
 * DeclData/DeclNet/Sonic, Misc/Ethernet.RSRC.rdump 'ecfg' 30, 35, 36: registers $50F0A000, address PROM $50F08000,
 * DCR $802C, DCR2 0, 32-bit accesses). Where qemu 11.1.2 (hw/net/dp8393x.c) differs from [DS]: docs/network.md.
 *
 * Interrupt: none is used. On the Quadra 800 the chip interrupts at CPU level 3 in the GLUE's A/UX mapping that the port
 * runs in (slot 9 in Mac OS's). An interrupt at that level comes whatever the Amiga's INTENA says, so its handler could
 * not call exec; it would have to wait for the cartridge's next tick. IMR stays 0 and the unit task looks at the rings
 * every 2 ms while there is traffic, else every 10 ms: 32 buffers hold 38 ms of full frames at 10 Mbit/s.
 *
 * Memory: the chip is a bus master, and the Quadra 800 has no cache snooping (Apple Developer Note, Macintosh Centris
 * 610, Centris 650 and Quadra 800, page 16: "Devices that transfer data on the system bus ... must drive the snoop
 * control pins (SC0, SC1) to indicate no snooping"). Amiga RAM is copyback (memmap.h MM_CB). So all that the chip reads
 * or writes lies in pages of the driver's own whose descriptors are set to noncachable, serialized, while it has them
 * (remap): the data cache is pushed and invalidated before, no line of these pages can come into it after, and every
 * access of the CPU reaches the RAM in program order, so a descriptor is complete before the bit that hands it over. The
 * chip gets physical addresses, page by page from those descriptors (exec's CachePreDMA returns the address it was
 * given). */
#include "sana2.h"
#include "../memmap.h"

extern u32 safe_rd(u32 addr, u32 size), safe_fault, old_trap;
extern void trap_code(void);

#define REVISION 0
#define NUNITS 1
#define TIMER_UNIT 0            /* UNIT_MICROHZ */
#define TASK_PRI 5
#define NRX 32                  /* receive buffers, and receive descriptors */
#define NRRA (NRX + 1)          /* resource descriptors: one free, so that RWP never equals RRP while buffers are left */
#define NTX 8
#define NMC 15                  /* multicast addresses: the CAM's 16 entries without the station's */
#define PAGE 4096
#define PAGES (1 + (NRX + NTX) / 2)   /* the descriptors, then two buffers a page */
#define BUFWORDS 762            /* [DS] 3.4.2, 1-305: one packet a buffer in 32-bit mode: 762 words with EOBC 760 */
#define EOBC_WORDS 760
#define POLL_BUSY 2000
#define POLL_IDLE 10000
#define BUSY 250                /* polls of POLL_BUSY after the last frame: 0.5 s */
#define STALL 500               /* polls a frame may wait for its status: 1 s at POLL_BUSY */

/* registers, [DS] table 4-1: 32-bit accesses ([AP] sonic32), the value in the low word */
#define SONIC_BASE 0x50F0A000u
#define SONIC_PROM 0x50F08000u
#define R(n) (*(volatile u32 *)(SONIC_BASE + (n) * 4))
enum { CR = 0x00, DCR = 0x01, RCR = 0x02, TCR = 0x03, IMR = 0x04, ISR = 0x05, UTDA = 0x06, CTDA = 0x07, URDA = 0x0D, CRDA = 0x0E,
       EOBC = 0x13, URRA = 0x14, RSA = 0x15, REA = 0x16, RRP = 0x17, RWP = 0x18, CDP = 0x26, CDC = 0x27, SR = 0x28, RSC = 0x2B,
       CRCT = 0x2C, FAET = 0x2D, MPT = 0x2E, DCR2 = 0x3F };
enum { CR_HTX = 0x001, CR_TXP = 0x002, CR_RXDIS = 0x004, CR_RXEN = 0x008, CR_RST = 0x080, CR_RRRA = 0x100, CR_LCAM = 0x200 };
enum { ISR_LCD = 0x1000, ISR_RDE = 0x0040, ISR_RBE = 0x0020, ISR_ALL = 0x7FFF };
#define DCR_MAC 0x802C          /* [AP]: EXBUS, 32-bit, receive FIFO 24 bytes, transmit FIFO 8 bytes, empty/fill */
#define RCR_BRD 0x2000
#define RCR_PRX 0x0001          /* a receive status: the packet is good */
enum { TCR_PTX = 0x001, TCR_FU = 0x004, TCR_EXC = 0x040, TCR_NCRS = 0x100 };
#define EOL 1

/* descriptors, [DS] 3.4.3, 3.4.1, 3.5.1, 4.1.1: longs whose low word counts */
struct rda { u32 status, count, ptr0, ptr1, seq, link, in_use; };
struct rra { u32 ptr0, ptr1, wc0, wc1; };
struct tda { u32 status, config, size, frags, ptr0, ptr1, fsize, link; };
struct cda { struct { u32 entry, cap0, cap1, cap2; } e[NMC + 1]; u32 enable; };
struct area { struct rda rda[NRX]; struct rra rra[NRRA]; struct tda tda[NTX]; struct cda cda; };
_Static_assert(sizeof(struct area) <= PAGE, "the descriptors exceed their page");

struct bus {
	u8 *mem, *pg;              /* the memory, its first whole page */
	int mapped;                /* the pages are noncachable */
	u32 phys[PAGES];
	u8 cm[PAGES];              /* the cache mode (descriptor bits 5-6) each page had */
	volatile struct area *a;
	u8 slot[NRRA];             /* the buffer of each resource descriptor */
	int rr, rw;                /* resource descriptors: the next that a packet comes from, the next to write */
	int dh;                    /* receive descriptors: the next that the chip ends; the one before it is the last (EOL) */
	int th, tt, tn;            /* transmit descriptors: next free, oldest under way, how many */
	u32 tio[NTX];              /* their requests */
	u32 busy, stall;
	int camdirty;              /* the multicast addresses changed: the CAM is to be loaded */
	struct { u8 a[6]; u16 n; } mc[NMC];
	u32 crct, faet, mpt;       /* the tally counters as last read */
	u32 retries, underruns, nocarrier;
};
#include "sana2.c"

/* ---------------- memory ---------------- */
static u8 *rxbuf(const struct bus *b, int i) { return b->pg + PAGE + (u32)i * (PAGE / 2); }
static u8 *txbuf(const struct bus *b, int i) { return rxbuf(b, NRX + i); }
static u32 phys(const struct bus *b, const volatile void *p) { u32 o = (u32)p - (u32)b->pg; return b->phys[o / PAGE] + o % PAGE; }

/* the page descriptor of logical a in the cartridge's full tables (memmap.h: they lie at MM_FULL_TAB, SRP holds their
 * physical address; the 24-bit user tables share the page tables of the low 16 MB); 0: none */
static volatile u32 *pte(u32 srp, u32 a)
{
	u32 off = MM_FULL_TAB - srp, t = L32(MM_FULL_TAB + (a >> 25) * 4);
	if (!(t & 2)) return 0;
	t = L32((t & ~0x1FFu) + off + ((a >> 18) & 127) * 4);
	if (!(t & 2)) return 0;
	return (volatile u32 *)((t & ~0xFFu) + off + ((a >> 12) & 63) * 4);
}

/* supervisor mode, IPL 7: the pages to noncachable, serialized, or back to what they were; 0 = done */
static u32 remap(u32 arg)
{
	struct bus *b = (struct bus *)arg;
	const struct mm_rec *r = (const struct mm_rec *)MM_REC_ADDR;
	u32 srp, i;
	/* "MMUK": the cartridge leaves this MOVEC as it is (cart/vbr.c mmu_kept); rerouted beside a library that sets the MMU's registers it would give that one's value */
	__asm__ volatile("bra.s 1f\n\t.long 0x4D4D554B\n1:	movec %%srp, %0" : "=d"(srp));
	if (r->magic != MM_MAGIC || MM_BPHYS(r, MM_FULL_TAB) != srp) return 1;
	for (i = 0; i < PAGES; i++) { volatile u32 *d = pte(srp, (u32)b->pg + i * PAGE); if (!d || !(*d & 1)) return 1; }
	__asm__ volatile("nop\n\tcpusha %%dc\n\tnop" ::: "memory");
	for (i = 0; i < PAGES; i++) {
		volatile u32 *d = pte(srp, (u32)b->pg + i * PAGE);
		u32 v = *d;
		if (!b->mapped) { b->phys[i] = v & ~0xFFFu; b->cm[i] = v & 0x60; v = (v & ~0x60u) | 0x40; }
		else v = (v & ~0x60u) | b->cm[i];
		*d = v;
	}
	__asm__ volatile("nop\n\tpflusha\n\tnop" ::: "memory");
	b->mapped = !b->mapped;
	return 0;
}

/* ---------------- the chip ---------------- */
/* until no bit of mask is set in register n; 0 = in time. A read of the chip takes at least a bus cycle of some 100 ns,
 * a frame 1.2 ms */
static int until(int n, u32 mask, u32 want)
{
	u32 k;
	for (k = 0; k < 60000; k++) if ((R(n) & mask) == want) return 0;
	return 1;
}

/* both directions ended after the frame under way, then software reset: no access to memory after it */
static void chip_halt(void)
{
	if (!(R(CR) & CR_RST)) {
		R(CR) = CR_HTX | CR_RXDIS;
		(void)until(CR, CR_TXP | CR_RXEN, 0);
	}
	R(CR) = CR_RST;
	R(IMR) = 0;
	R(ISR) = ISR_ALL;
}

/* [DS] 4.1.1; the bytes as [AN] has them: the low byte of CAP0 is the address's first on the network */
static int load_cam(struct unit *u)
{
	struct bus *b = &u->bus;
	volatile struct cda *c = &b->a->cda;
	u32 n = 0, on = 0, i;
	for (i = 0; i <= NMC; i++) {
		const u8 *m = i ? b->mc[i - 1].a : u->mac;
		if (i && !b->mc[i - 1].n) continue;
		c->e[n].entry = i;
		c->e[n].cap0 = (u32)m[1] << 8 | m[0]; c->e[n].cap1 = (u32)m[3] << 8 | m[2]; c->e[n].cap2 = (u32)m[5] << 8 | m[4];
		on |= 1u << i;
		n++;
	}
	*(volatile u32 *)&c->e[n] = on;           /* the enable word follows the last descriptor */
	R(CDP) = phys(b, c) & 0xFFFF;
	R(CDC) = n;
	R(ISR) = ISR_LCD;
	R(CR) = CR_LCAM;
	b->camdirty = 0;
	return until(ISR, ISR_LCD, ISR_LCD);
}

static void give_buffer(struct bus *b, int buf)
{
	volatile struct rra *r = &b->a->rra[b->rw];
	u32 p = phys(b, rxbuf(b, buf));
	r->ptr0 = p & 0xFFFF; r->ptr1 = p >> 16; r->wc0 = BUFWORDS; r->wc1 = 0;
	b->slot[b->rw] = (u8)buf;
	if (++b->rw == NRRA) b->rw = 0;
}

/* the chip from reset to reception, with the frames still to send; 0 = done. The order: [DS] 4.3.1, 4.3.2 (DCR and DCR2
 * in reset only, a command needs RST cleared by a write of its own before), [AP] */
static int chip_start(struct unit *u)
{
	struct bus *b = &u->bus;
	volatile struct area *a = b->a;
	u32 i, p = phys(b, a);
	chip_halt();
	R(DCR) = DCR_MAC; R(DCR2) = 0; R(RCR) = RCR_BRD;
	b->rr = b->rw = b->dh = 0;
	for (i = 0; i < NRX; i++) give_buffer(b, (int)i);
	for (i = 0; i < NRX; i++) {
		volatile struct rda *d = &a->rda[i];
		d->status = 0; d->count = 0;
		d->link = (phys(b, &a->rda[(i + 1) % NRX]) & 0xFFFF) | (i == NRX - 1 ? EOL : 0);
		d->in_use = 0xFFFF;
	}
	R(UTDA) = p >> 16; R(CTDA) = phys(b, &a->tda[b->tt]) & 0xFFFF;
	R(URDA) = p >> 16; R(CRDA) = phys(b, &a->rda[0]) & 0xFFFF;
	R(URRA) = p >> 16; R(RSA) = R(RRP) = phys(b, &a->rra[0]) & 0xFFFF;
	R(REA) = (phys(b, &a->rra[0]) & 0xFFFF) + NRRA * sizeof(struct rra);
	R(RWP) = phys(b, &a->rra[b->rw]) & 0xFFFF;
	R(EOBC) = EOBC_WORDS; R(RSC) = 0;
	R(CR) = 0;
	R(CR) = CR_RRRA;
	if (until(CR, CR_RRRA | CR_RST, 0) || load_cam(u)) { R(CR) = CR_RST; return 1; }
	b->crct = R(CRCT) & 0xFFFF; b->faet = R(FAET) & 0xFFFF; b->mpt = R(MPT) & 0xFFFF;
	R(CR) = CR_RXEN;
	if (b->tn) R(CR) = CR_TXP;
	b->stall = 0;
	return 0;
}

/* ---------------- frames ---------------- */
/* the packet of receive descriptor i to the openers, its buffer back; 1 = the rings do not agree. The buffers come in the
 * order of the resource descriptors; one that the chip gave up (a packet longer than it, RBAE) or passed over has no
 * packet and goes back with the next */
static int take(struct unit *u, int i)
{
	struct bus *b = &u->bus;
	volatile struct rda *d = &b->a->rda[i];
	u32 p = (d->ptr1 & 0xFFFF) << 16 | (d->ptr0 & 0xFFFF), n = d->count & 0xFFFF;
	int k = b->rr, buf;
	if (!(d->status & RCR_PRX)) return 0;
	while (k != b->rw && phys(b, rxbuf(b, b->slot[k])) != p) k = k + 1 == NRRA ? 0 : k + 1;
	if (k == b->rw) return 1;
	if (n >= 64 && n <= 1518) deliver(u, rxbuf(b, b->slot[k]), n - 4);   /* minus the FCS */
	else u->stats[2]++;                       /* BadData */
	do {
		buf = b->slot[b->rr];
		i = b->rr;
		if (++b->rr == NRRA) b->rr = 0;
		give_buffer(b, buf);
	} while (i != k);
	return 0;
}

static void receive(struct unit *u)
{
	struct bus *b = &u->bus;
	volatile struct rda *rda = b->a->rda;
	u32 isr = R(ISR) & ISR_ALL, v;
	int n, bad = 0;
	R(ISR) = isr & ~(u32)(ISR_RBE | ISR_RDE);
	for (n = 0; n < NRX && !(rda[b->dh].in_use & 0xFFFF) && !bad; n++) {
		int i = b->dh;
		bad = take(u, i);
		if (++b->dh == NRX) b->dh = 0;
		if (isr & ISR_RDE) continue;          /* started again below */
		rda[i].status = 0;
		rda[i].link |= EOL;                   /* the new last one, complete before the old one's EOL goes */
		rda[i].in_use = 0xFFFF;
		rda[i ? i - 1 : NRX - 1].link &= ~(u32)EOL;
	}
	if (n) { b->busy = BUSY; R(RWP) = phys(b, &b->a->rra[b->rw]) & 0xFFFF; }
	v = R(MPT) & 0xFFFF; u->stats[3] += (v - b->mpt) & 0xFFFF; b->mpt = v;      /* Overruns */
	v = R(CRCT) & 0xFFFF; u->stats[2] += (v - b->crct) & 0xFFFF; b->crct = v;
	v = R(FAET) & 0xFFFF; u->stats[2] += (v - b->faet) & 0xFFFF; b->faet = v;
	/* Every descriptor used: the chip keeps the last one ([DS] 3.4.7) and may stay there for good when others are added
	 * (revisions up to 3: [AP] Sonic.a starts the chip again after it). The last packet is complete in memory but for
	 * in_use; then the chip is started again. */
	if ((isr & ISR_RDE) || bad) {
		chip_halt();
		if (!bad && n < NRX && (rda[b->dh].in_use & 0xFFFF)) (void)take(u, b->dh);
		u->stats[3]++;
		(void)chip_start(u);
	} else if (n && (isr & ISR_RBE)) R(ISR) = ISR_RBE;      /* [DS] 4.3.6: only after buffers were added */
}

static void transmitted(struct unit *u, u32 s)
{
	struct bus *b = &u->bus;
	u32 io = b->tio[b->tt];
	b->retries += (s >> 11) & 31;             /* [DS] 3.5.1.2: collisions, bits 15-11 */
	if (s & TCR_FU) b->underruns++;
	if (s & TCR_NCRS) b->nocarrier++;
	if (s & TCR_PTX) u->stats[1]++;           /* PacketsSent */
	else { B8(io + IO_ERROR) = S2ERR_TX_FAILURE; L32(io + S2_WIRE) = s & TCR_EXC ? S2WERR_TOO_MANY_RETRIES : S2WERR_GENERIC_ERROR; }
	ReplyMsg(io);
	if (++b->tt == NTX) b->tt = 0;
	b->tn--;
	b->stall = 0;
}

static void transmit(struct unit *u)
{
	struct bus *b = &u->bus;
	u32 cr = R(CR), s;                        /* before the status words: with TXP clear, what has none was not sent */
	if (!b->tn) return;
	b->busy = BUSY;
	while (b->tn && (s = b->a->tda[b->tt].status & 0xFFFF) != 0) transmitted(u, s);
	if (b->tn && !(cr & CR_TXP)) {            /* an error ends the transmission ([DS] 3.5.3.2): on with the next */
		R(CTDA) = phys(b, &b->a->tda[b->tt]) & 0xFFFF;
		R(CR) = CR_TXP;
	}
	if (b->tn && ++b->stall > STALL) {
		transmitted(u, TCR_EXC);              /* no status in time: given up */
		(void)chip_start(u);
	}
}

/* ---------------- the driver's part of sana2.c ---------------- */
static int bus_room(const struct unit *u) { return u->bus.tn < NTX && !u->bus.camdirty; }
static u32 bus_wait(const struct unit *u) { return u->bus.busy || u->bus.tn || u->bus.camdirty ? POLL_BUSY : POLL_IDLE; }

static void bus_service(struct unit *u)
{
	struct bus *b = &u->bus;
	if (b->busy) b->busy--;
	transmit(u);
	receive(u);
	if (b->camdirty && !b->tn && !(R(CR) & CR_TXP)) (void)load_cam(u);   /* [DS] 4.3.1: never with TXP set */
}

/* [DS] 3.5.4: the new descriptor is the last (EOL), then the one before it no longer, then TXP again */
static int bus_send(struct unit *u, u32 io)
{
	struct bus *b = &u->bus;
	int i = b->th;
	volatile struct tda *t = &b->a->tda[i];
	u32 n = frame(u, io, txbuf(b, i)), p = phys(b, txbuf(b, i));
	if (!n) return 0;
	t->status = 0; t->config = 0; t->size = n; t->frags = 1;
	t->ptr0 = p & 0xFFFF; t->ptr1 = p >> 16; t->fsize = n;
	if (++b->th == NTX) b->th = 0;
	t->link = (phys(b, &b->a->tda[b->th]) & 0xFFFF) | EOL;
	b->tio[i] = io;
	if (!b->tn++) {
		(void)until(CR, CR_TXP, 0);           /* the status of the last one is there before TXP is cleared */
		R(CTDA) = phys(b, t) & 0xFFFF;
	} else b->a->tda[i ? i - 1 : NTX - 1].link &= ~(u32)EOL;
	R(CR) = CR_TXP;
	b->busy = BUSY;
	return 1;
}

static int bus_enable(struct unit *u, int on)
{
	struct bus *b = &u->bus;
	if (on) {
		b->th = b->tt = b->tn = 0;
		b->busy = BUSY;
		return chip_start(u);
	}
	if (b->tn) { (void)until(CR, CR_TXP, 0); transmit(u); }
	chip_halt();
	while (b->tn) transmitted(u, TCR_EXC);
	return 0;
}

/* the addresses are counted (SANA-II S2_ADDMULTICASTADDRESS) and stand in the CAM */
static void bus_multicast(struct unit *u, u32 io, int on)
{
	struct bus *b = &u->bus;
	const u8 *m = (const u8 *)(io + S2_SRC);
	int i, k, at = -1, none = -1;
	for (i = NMC - 1; i >= 0; i--) {
		if (!b->mc[i].n) { none = i; continue; }
		for (k = 0; k < 6 && b->mc[i].a[k] == m[k]; k++) ;
		if (k == 6) at = i;
	}
	if (!(m[0] & 1) || (!on && at < 0)) { B8(io + IO_ERROR) = S2ERR_BAD_ADDRESS; L32(io + S2_WIRE) = S2WERR_BAD_MULTICAST; return; }
	if (at >= 0) { b->mc[at].n = (u16)(b->mc[at].n + (on ? 1 : -1)); if (b->mc[at].n) return; }
	else if (none < 0) { B8(io + IO_ERROR) = S2ERR_NO_RESOURCES; L32(io + S2_WIRE) = S2WERR_MULTICAST_FULL; return; }
	else { mcpy(b->mc[none].a, m, 6); b->mc[none].n = 1; }
	b->camdirty = u->online;
}

/* Sana2SpecialStatRecord {Type, Count, String}; types as devices/sana2specialstats.h forms them, (wire type << 16) | n.
 * $8000 is the port's own: net/dhcpc.c takes a port whose frames all went out without carrier for one without a link
 * ([DS] 4.3.4 NCRS: "Carrier Sense (CRS) was not present during transmission") */
static u32 bus_special(const struct unit *u, u32 rec, u32 max)
{
	static const char n0[] = "Collisions", n1[] = "Transmit FIFO underruns", n2[] = "Frames sent without carrier";
	const char *name[3];
	u32 v[3], t[3], i;
	name[0] = n0; name[1] = n1; name[2] = n2;
	v[0] = u->bus.retries; v[1] = u->bus.underruns; v[2] = u->bus.nocarrier;
	t[0] = 0x10001; t[1] = 0x10002; t[2] = 0x18000;
	for (i = 0; i < 3 && i < max; i++) { L32(rec + i * 12) = t[i]; L32(rec + i * 12 + 4) = v[i]; L32(rec + i * 12 + 8) = (u32)name[i]; }
	return i;
}

static u8 rev8(u8 b) { u8 r = 0; int i; for (i = 0; i < 8; i++) if (b & (1 << i)) r |= (u8)(0x80 >> i); return r; }
/* the chip and the address PROM ([AP]: 8 bytes whose exclusive or is $FF, the address with the bits of each byte
 * reversed; in some machines not reversed, then it begins with Apple's 08 00 07): 1 = found */
static int probe(struct unit *u)
{
	volatile u32 *tc = (volatile u32 *)(u->task + 50);       /* tc_TrapCode */
	u8 p[8], x = 0;
	u32 i, ok = 1;
	old_trap = *tc; *tc = (u32)trap_code;
	for (i = 0; i < 8 && ok; i++) { p[i] = (u8)safe_rd(SONIC_PROM + i, 1); ok = !safe_fault; x ^= p[i]; }
	if (ok) { (void)safe_rd((u32)&R(SR), 4); ok = !safe_fault; }
	*tc = old_trap;
	if (!ok || x != 0xFF) return 0;
	for (i = 0; i < 6; i++) u->mac[i] = p[0] == 0x08 && p[1] == 0x00 && p[2] == 0x07 ? p[i] : rev8(p[i]);
	return !(u->mac[0] & 1);
}

static int bus_open(struct unit *u)
{
	struct bus *b = &u->bus;
	if (!probe(u) || !(b->mem = (u8 *)AllocMem((PAGES + 1) * PAGE, MEMF_PUBLIC | MEMF_FAST | MEMF_CLEAR))) return 0;
	b->pg = (u8 *)(((u32)b->mem + PAGE - 1) & ~(u32)(PAGE - 1));
	b->a = (volatile struct area *)b->pg;
	if (super_call(remap, (u32)b)) return 0;
	chip_halt();
	return 1;
}
static void bus_close(struct unit *u)
{
	struct bus *b = &u->bus;
	if (b->mapped) { chip_halt(); super_call(remap, (u32)b); }
	if (b->mem) FreeMem(b->mem, (PAGES + 1) * PAGE);
}
