/* macppp.device - SANA-II (rev. 2) driver for IP over a serial line: PPP (RFC 1661, 1662) with PAP (RFC 1334) or CHAP
 * MD5 (RFC 1994), IPCP (RFC 1332) with name servers (RFC 1877), and SLIP (RFC 1055) (aos68kmac).
 *
 * Unit number = serial.device's: 0 the modem port, 1 the printer port. The link is made and ended by commands of its own
 * (macppp.h) that the program MacPPP (pppcmd.c) sends; until then S2_CONFIGINTERFACE and S2_ONLINE fail and the serial
 * port is not touched. AmiTCP: db/interfaces "macppp dev=DEVS:Networks/macppp.device IPTYPE=2048 NOARP P2P".
 *
 * Packets are of type 2048 (IP, as SLIP drivers have it) or 33 (PPP's number for IP); received ones are given as 2048.
 * The line is served every timer.device UNIT_VBLANK tick of 20 ms: at 57600 baud 115 bytes, the receive buffer that
 * MacPPP sets holds 8192. Two packets are with serial.device at a time, so that the line does not run empty between
 * them; a third buffer is for the link's own packets. No header compression.
 *
 * The SANA-II commands: sana2.c. */
#include "sana2.h"
#include "macppp.h"

#define REVISION 0
#define NUNITS 2
#define TIMER_UNIT 1            /* UNIT_VBLANK */
#define TASK_PRI 0
#define MTU_MAX 1500            /* the MRU that every PPP implementation takes (RFC 1661 6.1) */
#define MTU_MIN 68              /* RFC 791 3.2 */
#define RXMAX (MTU_MAX + 6)     /* address, control, protocol, packet, FCS */
#define TXSIZE (2 * (MTU_MAX + 6) + 4)      /* every byte escaped, two flags */
#define NTX 3                   /* the last one for the link's own packets */
#define READ_MAX 512

struct tx { u32 io; int busy; u8 buf[TXSIZE]; };
struct cp {                     /* one of the two negotiations: LCP, IPCP (RFC 1661 4) */
	u32 proto;
	u32 ask;                    /* options asked for, below */
	u8 id;                      /* of the last Configure-Request */
	u8 ours, theirs;            /* the request of this side acknowledged, that of the far end */
	u8 tries, sent, naks;
};
struct bus {
	struct ppplink link;
	u32 port, io;               /* serial.device: the port of all requests, the one for reads */
	int dev;
	struct list writes;         /* write requests without a free buffer, or made while the far end negotiates anew */
	u32 startio, waitio, stopio;        /* kept commands */
	struct cp lcp, ipcp;
	u32 freq, mark, secs, heard;        /* E-clock: rate; the timer's start and length (0 = off); last frame */
	u32 magic, txaccm, rxaccm, peermru, upaddr;
	u8 tries, echoes, termid, ownend;   /* login or end tries; echo requests without an answer; this side ends */
	u8 papid, chapid, answered; /* answered: a Response is there to be sent again */
	u8 method;                  /* the last request of the far end had a login method that is not known here */
	u8 digest[16];
	int esc, over;
	u32 rxn;
	u16 fcs[256];
	struct tx tx[NTX];
	u8 in[READ_MAX];
	u8 rx[16 + RXMAX + 2];      /* room for the Ethernet head before the frame */
	u8 cp[MTU_MAX + 4];         /* the link's own packet being made */
	u8 out[MTU_MAX + 16];
	u8 md[384];
};
#define ASK_MRU 1
#define ASK_ACCM 2
#define ASK_MAGIC 4
#define ASK_ADDR 1
#define ASK_DNS1 2
#define ASK_DNS2 4

#define BUS_WIRE
#define WIRE_ADDRBITS(u) 0
#define WIRE_MTU(u)      ((u)->bus.link.mtu)
#define WIRE_BPS(u)      ((u)->bus.link.baud)
#define WIRE_TYPE(u)     ((u)->bus.link.mode == LINK_SLIP ? 254 : 253)     /* S2WireType_SLIP, S2WireType_PPP */
#define WIRE_RAWMTU(u)   ((u)->bus.link.mtu)
#define BUS_COMMAND(cmd) ((cmd) >= PPP_START && (cmd) <= PPP_STATE)
#define BUS_ACTIVE(u)    ((u)->bus.link.state != LINK_IDLE)
#include "sana2.c"

/* Times and counts: RFC 1661 4.6 (Restart timer 3 s, Max-Configure 10, Max-Terminate 2, Max-Failure 5). The others are
 * this driver's: a login request is sent 3 times, 10 s apart; a line silent for 30 s is asked with an Echo-Request, and
 * is lost after 4 without an answer; at most 20 Configure-Requests in all when each answer changes something. */
#define RESTART 3
#define MAX_CONFIGURE 10
#define MAX_TERMINATE 2
#define MAX_FAILURE 5
#define MAX_REQUESTS 20
#define LOGIN_WAIT 10
#define LOGIN_TRIES 3
#define ECHO_WAIT 30
#define ECHO_TRIES 4
enum { CONF_REQ = 1, CONF_ACK, CONF_NAK, CONF_REJ, TERM_REQ, TERM_ACK, CODE_REJ, PROT_REJ, ECHO_REQ, ECHO_REP, DISCARD };

static u32 get32(const u8 *p) { return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | p[3]; }
static u8 *put32(u8 *p, u32 v) { p[0] = (u8)(v >> 24); p[1] = (u8)(v >> 16); p[2] = (u8)(v >> 8); p[3] = (u8)v; return p + 4; }

/* timer.device ReadEClock: the low half, which goes round after more than an hour */
static u32 now(struct unit *u)
{
	u32 v[2];
	struct regs r;
	r.d0 = r.d1 = r.d2 = r.d3 = r.d4 = 0; r.a0 = (u32)v; r.a1 = r.a2 = r.a3 = 0;
	u->bus.freq = lcall((void *)L32(u->timeio + IO_DEVICE), -60, &r);
	return v[1];
}
static void timer(struct unit *u, u32 secs) { u->bus.mark = now(u); u->bus.secs = secs; }

/* ---------------- MD5 (RFC 1321) ---------------- */
static const u32 md5k[64] = {
	0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501,
	0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be, 0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821,
	0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8,
	0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a,
	0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70,
	0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05, 0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665,
	0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92, 0xffeff47d, 0x85845dd1,
	0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391,
};
static const u8 md5s[16] = { 7, 12, 17, 22, 5, 9, 14, 20, 4, 11, 16, 23, 6, 10, 15, 21 };

static u32 le32(const u8 *p) { return ((u32)p[3] << 24) | ((u32)p[2] << 16) | ((u32)p[1] << 8) | p[0]; }
/* digest of the n bytes at m, which has room for the padding up to the next multiple of 64 after n + 9 */
static void md5(u8 *m, u32 n, u8 *digest)
{
	u32 s[4], end = (n + 9 + 63) & ~63u, k;
	int i;
	s[0] = 0x67452301; s[1] = 0xefcdab89; s[2] = 0x98badcfe; s[3] = 0x10325476;
	mset(m + n, 0, end - n);
	m[n] = 0x80;
	m[end - 8] = (u8)(n << 3); m[end - 7] = (u8)(n >> 5); m[end - 6] = (u8)(n >> 13);
	for (k = 0; k < end; k += 64) {
		u32 a = s[0], b = s[1], c = s[2], d = s[3], f, t;
		int g, r;
		for (i = 0; i < 64; i++) {
			if (i < 16) { f = (b & c) | (~b & d); g = i; }
			else if (i < 32) { f = (b & d) | (c & ~d); g = 5 * i + 1; }
			else if (i < 48) { f = b ^ c ^ d; g = 3 * i + 5; }
			else { f = c ^ (b | ~d); g = 7 * i; }
			f += a + md5k[i] + le32(m + k + 4 * (g & 15));
			r = md5s[(i >> 4) * 4 + (i & 3)];
			t = d; d = c; c = b; b += (f << r) | (f >> (32 - r)); a = t;
		}
		s[0] += a; s[1] += b; s[2] += c; s[3] += d;
	}
	for (i = 0; i < 16; i++) digest[i] = (u8)(s[i >> 2] >> (8 * (i & 3)));
}

/* ---------------- sending ---------------- */
static u8 *escaped(u8 *q, u8 c, u32 accm)
{
	if (c == 0x7e || c == 0x7d || (c < 0x20 && (accm >> c & 1))) { *q++ = 0x7d; c ^= 0x20; }
	*q++ = c;
	return q;
}

/* n bytes of a packet framed into buffer slot and given to serial.device (RFC 1662 3, 4; RFC 1055) */
static void transmit(struct unit *u, int slot, u32 proto, const u8 *d, u32 n)
{
	struct bus *b = &u->bus;
	struct tx *t = &b->tx[slot];
	u8 *q = t->buf;
	u32 i;
	if (b->link.mode == LINK_SLIP) {
		*q++ = 0xc0;
		for (i = 0; i < n; i++) {
			if (d[i] == 0xc0) { *q++ = 0xdb; *q++ = 0xdc; }
			else if (d[i] == 0xdb) { *q++ = 0xdb; *q++ = 0xdd; }
			else *q++ = d[i];
		}
		*q++ = 0xc0;
	} else {
		u32 accm = proto == PPP_LCP ? 0xffffffff : b->txaccm | b->link.accm;
		u16 fcs = 0xffff;
		u8 head[4];
		head[0] = 0xff; head[1] = 3; head[2] = (u8)(proto >> 8); head[3] = (u8)proto;
		*q++ = 0x7e;
		for (i = 0; i < n + 4; i++) {
			u8 c = i < 4 ? head[i] : d[i - 4];
			fcs = (u16)((fcs >> 8) ^ b->fcs[(fcs ^ c) & 0xff]);
			q = escaped(q, c, accm);
		}
		fcs ^= 0xffff;
		q = escaped(q, (u8)fcs, accm); q = escaped(q, (u8)(fcs >> 8), accm);
		*q++ = 0x7e;
	}
	W16(t->io + IO_COMMAND) = CMD_WRITE; B8(t->io + IO_FLAGS) = 0;
	L32(t->io + IO_DATA) = (u32)t->buf; L32(t->io + IO_LENGTH) = (u32)(q - t->buf);
	t->busy = 1;
	b->link.bytesout += (u32)(q - t->buf); b->link.framesout++;
	SendIO(t->io);
}
static int freebuf(const struct bus *b) { return !b->tx[0].busy ? 0 : !b->tx[1].busy ? 1 : -1; }

/* the packet with n bytes behind its head at b->cp + 4; without a free buffer it is lost like one on the line, and the
 * timers send it again */
static void control(struct unit *u, u32 proto, u8 code, u8 id, u32 n)
{
	struct bus *b = &u->bus;
	int slot = b->tx[NTX - 1].busy ? freebuf(b) : NTX - 1;
	b->cp[0] = code; b->cp[1] = id; b->cp[2] = (u8)((n + 4) >> 8); b->cp[3] = (u8)(n + 4);
	if (slot >= 0) transmit(u, slot, proto, b->cp, n + 4);
}

/* a write request's packet; the error, if any, in the request */
static void send_ip(struct unit *u, u32 io, int slot)
{
	struct bus *b = &u->bus;
	u32 n = L32(io + S2_LEN), type;
	if (B8(io + IO_FLAGS) & SANA2IOF_RAW) n -= 14;          /* the Ethernet head that frame() expects */
	if (!frame(u, io, b->out)) return;                      /* its length counts the padding */
	type = ((u32)b->out[12] << 8) | b->out[13];
	if (type != 0x0800 && type != PPP_IP) { B8(io + IO_ERROR) = S2ERR_NOT_SUPPORTED; return; }
	if (n > b->link.mtu) { B8(io + IO_ERROR) = S2ERR_MTU_EXCEEDED; return; }
	transmit(u, slot, PPP_IP, b->out + 14, n);
	u->stats[1]++;                                          /* PacketsSent */
}

/* ---------------- the link's end ---------------- */
static void answer(struct unit *u, u32 *kept)
{
	u32 io = *kept;
	if (!io) return;
	*kept = 0;
	mcpy((void *)L32(io + S2_DATA), &u->bus.link, __builtin_offsetof(struct ppplink, user));
	ReplyMsg(io);
}

/* no more packets of IP: the writes that wait are refused */
static void down(struct unit *u)
{
	u32 io;
	while ((io = (u32)remhead(&u->bus.writes)) != 0) {
		B8(io + IO_ERROR) = S2ERR_OUTOFSERVICE; L32(io + S2_WIRE) = S2WERR_UNIT_OFFLINE;
		ReplyMsg(io);
	}
	if (u->online) { u->online = 0; event(u, S2EVENT_OFFLINE); }
}

/* the serial port closed, the kept commands answered */
static void finish(struct unit *u, u32 reason)
{
	struct bus *b = &u->bus;
	int i;
	down(u);
	for (i = 0; i < NTX; i++) if (b->tx[i].busy) { AbortIO(b->tx[i].io); WaitIO(b->tx[i].io); b->tx[i].busy = 0; }
	if (b->dev) CloseDevice(b->io);
	b->dev = 0;
	b->link.state = LINK_IDLE; b->link.reason = reason;
	mset(b->link.password, 0, sizeof b->link.password);
	answer(u, &b->startio); answer(u, &b->waitio); answer(u, &b->stopio);
}

static void term_request(struct unit *u) { control(u, PPP_LCP, TERM_REQ, u->bus.termid, 0); timer(u, RESTART); }

/* ended by this side: Terminate-Request until the far end acknowledges it, and SLIP's last packets sent */
static void terminate(struct unit *u, u32 reason)
{
	struct bus *b = &u->bus;
	down(u);
	b->link.reason = reason; b->link.state = LINK_ENDING;
	b->ownend = 1; b->tries = 1; b->termid = ++b->lcp.id;
	if (b->link.mode == LINK_SLIP) timer(u, RESTART);
	else term_request(u);
}

static void up(struct unit *u)
{
	struct bus *b = &u->bus;
	if (b->upaddr && b->upaddr != b->link.local) { terminate(u, ENDED_ADDRESS); return; }   /* negotiated again */
	b->upaddr = b->link.local;
	b->link.state = LINK_UP; b->secs = 0;
	b->heard = now(u); b->echoes = 0;
	if (!u->online) {
		u->online = 1;
		u->stats[6]++;                        /* Reconfigurations */
		event(u, S2EVENT_ONLINE);
	}
	answer(u, &b->startio);
}

/* ---------------- LCP and IPCP: Configure-Request, Ack, Nak, Reject (RFC 1661 5, 6) ---------------- */
static u8 *option(u8 *q, u8 type, u32 v) { *q++ = type; *q++ = 6; return put32(q, v); }

static void request(struct unit *u, struct cp *c, int changed)
{
	struct bus *b = &u->bus;
	u8 *q = b->cp + 4;
	if (changed) c->id++;
	if (c == &b->lcp) {
		if (c->ask & ASK_MRU) { *q++ = 1; *q++ = 4; *q++ = (u8)(b->link.mtu >> 8); *q++ = (u8)b->link.mtu; }
		if (c->ask & ASK_ACCM) q = option(q, 2, b->link.accm);
		if (c->ask & ASK_MAGIC) q = option(q, 5, b->magic);
	} else {
		if (c->ask & ASK_ADDR) q = option(q, 3, b->link.local);
		if (c->ask & ASK_DNS1) q = option(q, 129, b->link.dns[0]);
		if (c->ask & ASK_DNS2) q = option(q, 131, b->link.dns[1]);
	}
	c->ours = 0; c->sent++;
	control(u, c->proto, CONF_REQ, c->id, (u32)(q - (b->cp + 4)));
	timer(u, RESTART);
}

static void begin(struct unit *u, struct cp *c, u32 state)
{
	c->ours = c->theirs = 0; c->tries = 1; c->sent = 0; c->naks = 0;
	u->bus.link.state = state;
	request(u, c, 1);
}
static void ipcp(struct unit *u) { begin(u, &u->bus.ipcp, LINK_IPCP); }

/* one option of the far end's request: CONF_ACK as it is, CONF_NAK with the value wanted at q, CONF_REJ */
static int judge(struct unit *u, struct cp *c, const u8 *o, u8 *q)
{
	struct bus *b = &u->bus;
	u32 len = o[1], v = len >= 6 ? get32(o + 2) : 0;
	if (c == &b->ipcp) {
		if (o[0] != 3 || len != 6) return CONF_REJ;
		if (!v) {
			if (!b->link.peer) return CONF_REJ;
			(void)option(q, 3, b->link.peer);
			return CONF_NAK;
		}
		b->link.peer = v;
		return CONF_ACK;
	}
	switch (o[0]) {
	case 1:                                   /* Maximum-Receive-Unit */
		if (len != 4) break;
		b->peermru = ((u32)o[2] << 8) | o[3];
		if (b->peermru >= MTU_MIN) return CONF_ACK;
		q[0] = 1; q[1] = 4; q[2] = (u8)(b->link.mtu >> 8); q[3] = (u8)b->link.mtu;
		return CONF_NAK;
	case 2:                                   /* Async-Control-Character-Map (RFC 1662 7.1) */
		if (len != 6) break;
		b->txaccm = v;
		return CONF_ACK;
	case 3:                                   /* Authentication-Protocol */
		if (len >= 4) b->link.auth = ((u32)o[2] << 8) | o[3];
		if ((len == 4 && b->link.auth == PPP_PAP) || (len == 5 && b->link.auth == PPP_CHAP && o[4] == 5)) return CONF_ACK;
		b->link.auth = 0;
		q[0] = 3; q[1] = 5; q[2] = (u8)(PPP_CHAP >> 8); q[3] = (u8)PPP_CHAP; q[4] = 5;
		return CONF_NAK;
	case 5:                                   /* Magic-Number: 0 is illegal, this side's own is a line that comes back */
		if (len != 6) break;
		if (v && v != b->magic) return CONF_ACK;
		(void)option(q, 5, now(u) * 0x41c64e6d + v + 1);
		return CONF_NAK;
	case 7: case 8:                           /* it takes shorter heads; they are not sent */
		if (len == 2) return CONF_ACK;
	}
	return CONF_REJ;
}

static void opened(struct unit *u, struct cp *c);

/* the far end's Configure-Request */
static void requested(struct unit *u, struct cp *c, u8 id, const u8 *d, u32 n)
{
	struct bus *b = &u->bus;
	int code = CONF_ACK, again = c->ours && c->theirs, method = 0;
	u32 i, k, out = 0;
	for (i = 0; i < n; i += d[i + 1]) if (i + 2 > n || d[i + 1] < 2 || i + d[i + 1] > n) return;
	if (c == &b->lcp) { b->peermru = MTU_MAX; b->txaccm = 0xffffffff; b->link.auth = 0; }
	for (i = 0; i < n; i += d[i + 1]) {
		u8 want[6];
		int v = judge(u, c, d + i, want);
		if (v == CONF_NAK && c == &b->lcp && d[i] == 3) method = 1;
		if (v > code) { code = v; out = 0; }
		if (v != code || v == CONF_ACK) continue;
		k = v == CONF_NAK ? want[1] : d[i + 1];
		mcpy(b->cp + 4 + out, v == CONF_NAK ? want : d + i, k);
		out += k;
	}
	if (code == CONF_ACK) { mcpy(b->cp + 4, d, n); out = n; }
	else if (code == CONF_NAK && ++c->naks > MAX_FAILURE) {
		terminate(u, method ? ENDED_METHOD : c == &b->lcp ? ENDED_SILENT : ENDED_ADDRESS);
		return;
	}
	if (c == &b->lcp) b->method = (u8)method;
	control(u, c->proto, (u8)code, id, out);
	c->theirs = code == CONF_ACK;
	if (again) {                              /* the far end begins anew: RFC 1661 4.1, state Opened, RCR */
		c->tries = 1; c->sent = 0;
		b->link.state = c == &b->lcp ? LINK_LCP : LINK_IPCP;
		if (c == &b->lcp) b->rxaccm = 0xffffffff;
		request(u, c, 1);
	} else if (c->ours && c->theirs) opened(u, c);
}

/* the values of a Nak taken, the options of a Reject left out */
static void refused(struct unit *u, struct cp *c, int nak, const u8 *d, u32 n)
{
	struct bus *b = &u->bus;
	u32 i;
	for (i = 0; i < n; i += d[i + 1]) if (i + 2 > n || d[i + 1] < 2 || i + d[i + 1] > n) return;
	for (i = 0; i < n; i += d[i + 1]) {
		const u8 *o = d + i;
		u32 v = o[1] == 6 ? get32(o + 2) : 0, bit = 0;
		if (c == &b->lcp) {
			if (o[0] == 1) bit = ASK_MRU;     /* another value than the MTU set is not wanted */
			if (o[0] == 2) { if (nak && o[1] == 6) b->link.accm |= v; else bit = ASK_ACCM; }
			if (o[0] == 5) { if (nak) b->magic = now(u) * 0x41c64e6d + v + 1; else bit = ASK_MAGIC; }
		} else {
			if (o[0] == 3) { if (nak && v) b->link.local = v; else bit = ASK_ADDR; }
			if (o[0] == 129) { if (nak && v) b->link.dns[0] = v; else bit = ASK_DNS1; }
			if (o[0] == 131) { if (nak && v) b->link.dns[1] = v; else bit = ASK_DNS2; }
		}
		c->ask &= ~bit;
	}
	if (c->sent >= MAX_REQUESTS) { terminate(u, c == &b->lcp ? ENDED_SILENT : ENDED_ADDRESS); return; }
	c->tries = 1;
	request(u, c, 1);
}

/* ---------------- login ---------------- */
static void pap(struct unit *u)
{
	struct bus *b = &u->bus;
	u8 *q = b->cp + 4;
	u32 n = 0, k = 0;
	while (b->link.user[n]) n++;
	while (b->link.password[k]) k++;
	*q++ = (u8)n; mcpy(q, b->link.user, n); q += n;
	*q++ = (u8)k; mcpy(q, b->link.password, k); q += k;
	control(u, PPP_PAP, 1, ++b->papid, (u32)(q - (b->cp + 4)));
}
static void chap(struct unit *u)              /* the Response: the digest's length, the digest, the name */
{
	struct bus *b = &u->bus;
	u32 n = 0;
	while (b->link.user[n]) n++;
	b->cp[4] = 16; mcpy(b->cp + 5, b->digest, 16); mcpy(b->cp + 21, b->link.user, n);
	control(u, PPP_CHAP, 2, b->chapid, 17 + n);
}
static void login(struct unit *u, u32 proto, const u8 *p, u32 n)
{
	struct bus *b = &u->bus;
	u32 len;
	if (n < 4 || proto != b->link.auth || (len = ((u32)p[2] << 8) | p[3]) < 4 || len > n) return;
	if (proto == PPP_PAP) {
		if (b->link.state != LINK_LOGIN || p[1] != b->papid) return;
		if (p[0] == 2) ipcp(u);
		if (p[0] == 3) terminate(u, ENDED_REFUSED);
		return;
	}
	if (p[0] == 1 && len > 5 && len >= 5u + p[4]) {     /* Challenge, at any time: identifier, secret, value */
		u32 k = 0;
		b->md[0] = p[1];
		while (b->link.password[k]) { b->md[1 + k] = (u8)b->link.password[k]; k++; }
		mcpy(b->md + 1 + k, p + 5, p[4]);
		md5(b->md, 1 + k + p[4], b->digest);
		b->chapid = p[1]; b->answered = 1;
		chap(u);
	}
	if (p[0] == 3 && b->link.state == LINK_LOGIN && b->answered) ipcp(u);
	if (p[0] == 4) terminate(u, ENDED_REFUSED);
}

/* a negotiation has succeeded on both sides */
static void opened(struct unit *u, struct cp *c)
{
	struct bus *b = &u->bus;
	if (c == &b->ipcp) {
		if (b->link.local && b->link.peer) up(u);
		else terminate(u, ENDED_ADDRESS);
		return;
	}
	if (b->link.mtu > b->peermru) b->link.mtu = b->peermru;
	b->rxaccm = c->ask & ASK_ACCM ? b->link.accm : 0xffffffff;
	b->answered = 0; b->tries = 1;
	if (!b->link.auth) { ipcp(u); return; }
	b->link.state = LINK_LOGIN;
	if (b->link.auth == PPP_PAP) pap(u);
	timer(u, LOGIN_WAIT);
}

/* ---------------- receiving ---------------- */
/* a packet of LCP or IPCP */
static void negotiation(struct unit *u, struct cp *c, const u8 *p, u32 n)
{
	struct bus *b = &u->bus;
	const u8 *d = p + 4;
	u32 len, state = b->link.state;
	int lcp = c == &b->lcp;
	if (n < 4 || (len = ((u32)p[2] << 8) | p[3]) < 4 || len > n) return;
	n = len - 4;
	if (state == LINK_ENDING) {
		if (!lcp) return;
		if (p[0] == TERM_REQ) control(u, PPP_LCP, TERM_ACK, p[1], 0);
		if (p[0] == TERM_ACK && b->ownend && p[1] == b->termid) finish(u, b->link.reason);
		return;
	}
	switch (p[0]) {
	case CONF_REQ: requested(u, c, p[1], d, n); break;
	case CONF_ACK:
		if (p[1] != c->id || c->ours) break;
		c->ours = 1; c->tries = 1;
		if (c->theirs) opened(u, c); else timer(u, RESTART);
		break;
	case CONF_NAK: case CONF_REJ:
		if (p[1] == c->id && !c->ours) refused(u, c, p[0] == CONF_NAK, d, n);
		break;
	case TERM_REQ:
		control(u, c->proto, TERM_ACK, p[1], 0);
		if (!lcp) { terminate(u, state == LINK_UP ? ENDED_PEER : ENDED_ADDRESS); break; }
		/* the far end closes the line, not before a restart time has gone by (RFC 1661 3.7) */
		down(u);
		b->link.reason = state == LINK_LOGIN ? ENDED_REFUSED : state == LINK_LCP && b->method ? ENDED_METHOD : ENDED_PEER;
		b->link.state = LINK_ENDING; b->ownend = 0;
		timer(u, RESTART);
		break;
	case TERM_ACK: case CODE_REJ: case DISCARD: case ECHO_REP: break;
	case PROT_REJ:
		if (lcp && n >= 2 && state >= LINK_IPCP && (((u32)d[0] << 8) | d[1]) == PPP_IPCP) terminate(u, ENDED_ADDRESS);
		break;
	case ECHO_REQ:
		if (!lcp || state < LINK_LOGIN || n < 4) break;
		mcpy(b->cp + 4, d, n);
		(void)put32(b->cp + 4, c->ask & ASK_MAGIC ? b->magic : 0);
		control(u, PPP_LCP, ECHO_REP, p[1], n);
		break;
	default:
		if (len > b->link.mtu - 4) len = b->link.mtu - 4;
		mcpy(b->cp + 4, p, len);
		control(u, c->proto, CODE_REJ, ++b->papid, len);
	}
}

/* an IP packet to the readers, behind an Ethernet head without addresses */
static void received(struct unit *u, u8 *p, u32 n)
{
	if (u->bus.link.state != LINK_UP) return;
	if (n < 20 || p[0] >> 4 != 4) { u->stats[2]++; u->bus.link.bad++; return; }
	mset(p - 14, 0, 12);
	p[-2] = 8; p[-1] = 0;
	deliver(u, p - 14, n + 14);
}

/* a whole PPP frame without its FCS */
static void ppp_frame(struct unit *u, u8 *p, u32 n)
{
	struct bus *b = &u->bus;
	u32 proto, state = b->link.state, head;
	u8 *all;
	if (n >= 2 && p[0] == 0xff && p[1] == 3) { p += 2; n -= 2; }
	if (!n) return;
	all = p;
	if (p[0] & 1) { proto = p[0]; head = 1; }
	else { if (n < 2) return; proto = ((u32)p[0] << 8) | p[1]; head = 2; }
	p += head; n -= head;
	b->heard = now(u); b->echoes = 0;
	if (proto == PPP_LCP) negotiation(u, &b->lcp, p, n);
	else if (state == LINK_ENDING || state < LINK_LOGIN) return;
	else if (proto == PPP_PAP || proto == PPP_CHAP) login(u, proto, p, n);
	else if (state < LINK_IPCP) return;
	else if (proto == PPP_IPCP) negotiation(u, &b->ipcp, p, n);
	else if (proto == PPP_IP) received(u, p, n);
	else {                                    /* Protocol-Reject */
		n += head;
		if (n > b->link.mtu - 4) n = b->link.mtu - 4;
		if (head == 1) { b->cp[4] = 0; mcpy(b->cp + 5, all, n); n++; }
		else mcpy(b->cp + 4, all, n);
		control(u, PPP_LCP, PROT_REJ, ++b->papid, n);
	}
}

static void bad(struct unit *u) { u->stats[2]++; u->bus.link.bad++; }          /* BadData */

/* one byte of the line; whole frames go on */
static void line(struct unit *u, u8 c)
{
	struct bus *b = &u->bus;
	u8 *f = b->rx + 16;
	u32 n = b->rxn, i;
	if (b->link.mode == LINK_SLIP) {
		if (c == 0xc0) {
			if (b->over) bad(u);
			else if (n) { b->link.framesin++; received(u, f, n); }
			b->rxn = 0; b->esc = 0; b->over = 0;
			return;
		}
		if (c == 0xdb) { b->esc = 1; return; }
		if (b->esc) { b->esc = 0; c = c == 0xdc ? 0xc0 : c == 0xdd ? 0xdb : c; }
	} else {
		if (c == 0x7e) {
			if (b->esc || b->over || (n && n < 4)) bad(u);
			else if (n) {
				u16 fcs = 0xffff;
				for (i = 0; i < n; i++) fcs = (u16)((fcs >> 8) ^ b->fcs[(fcs ^ f[i]) & 0xff]);
				if (fcs == 0xf0b8) { b->link.framesin++; ppp_frame(u, f, n - 2); }
				else bad(u);
			}
			b->rxn = 0; b->esc = 0; b->over = 0;
			return;
		}
		if (c < 0x20 && (b->rxaccm >> c & 1)) return;       /* put in by the line (RFC 1662 4.2) */
		if (c == 0x7d) { b->esc = 1; return; }
		if (b->esc) { b->esc = 0; c ^= 0x20; }
	}
	if (n < RXMAX) f[b->rxn++] = c; else b->over = 1;
}

/* ---------------- the driver's part of sana2.c ---------------- */
static int bus_room(const struct unit *u) { (void)u; return 1; }        /* a stopped line must not hold PPP_STOP back */
static u32 bus_wait(const struct unit *u) { (void)u; return 20000; }
static u32 bus_special(const struct unit *u, u32 rec, u32 max) { (void)u; (void)rec; (void)max; return 0; }
static void bus_multicast(struct unit *u, u32 io, int on) { (void)u; (void)io; (void)on; }      /* every packet is taken */

static int bus_send(struct unit *u, u32 io)
{
	struct bus *b = &u->bus;
	int slot = freebuf(b);
	if (u->online && (slot < 0 || b->link.state != LINK_UP || b->writes.head->succ)) { addtail(&b->writes, (void *)io); return 1; }
	send_ip(u, io, slot);                     /* refused when offline */
	return 0;
}

static void timeout(struct unit *u)
{
	struct bus *b = &u->bus;
	struct cp *c = b->link.state == LINK_LCP ? &b->lcp : &b->ipcp;
	switch (b->link.state) {
	case LINK_LCP: case LINK_IPCP:
		if (c->tries++ < MAX_CONFIGURE) request(u, c, 0);
		else if (c == &b->lcp) finish(u, ENDED_SILENT);
		else terminate(u, ENDED_ADDRESS);
		break;
	case LINK_LOGIN:
		if (b->tries++ >= LOGIN_TRIES) { terminate(u, ENDED_SILENT); break; }
		if (b->link.auth == PPP_PAP) pap(u); else if (b->answered) chap(u);
		timer(u, LOGIN_WAIT);
		break;
	case LINK_ENDING:
		if (b->link.mode == LINK_PPP && b->ownend && b->tries++ < MAX_TERMINATE) { term_request(u); break; }
		finish(u, b->link.reason);
	}
}

static void bus_service(struct unit *u)
{
	struct bus *b = &u->bus;
	u32 m, n, i, k, t;
	int slot;
	while ((m = GetMsg(b->port)) != 0) for (i = 0; i < NTX; i++) if (b->tx[i].io == m) b->tx[i].busy = 0;
	for (k = 0; k < 16; k++) {
		W16(b->io + IO_COMMAND) = 9;          /* SDCMD_QUERY: io_Actual = bytes received */
		DoIO(b->io);
		n = L32(b->io + IO_ACTUAL);
		if (!n) break;
		W16(b->io + IO_COMMAND) = CMD_READ;
		L32(b->io + IO_DATA) = (u32)b->in; L32(b->io + IO_LENGTH) = n > READ_MAX ? READ_MAX : n;
		DoIO(b->io);                          /* a line error ends it early and costs one frame */
		n = L32(b->io + IO_ACTUAL);
		b->link.bytesin += n;
		for (i = 0; i < n; i++) { line(u, b->in[i]); if (b->link.state == LINK_IDLE) return; }
	}
	while (b->link.state == LINK_UP && (slot = freebuf(b)) >= 0 && (m = (u32)remhead(&b->writes)) != 0) { send_ip(u, m, slot); ReplyMsg(m); }
	t = now(u);
	if (b->secs && t - b->mark >= b->secs * b->freq) { timeout(u); return; }
	if (b->link.mode == LINK_SLIP) {
		if (b->link.state == LINK_ENDING && !b->tx[0].busy && !b->tx[1].busy) finish(u, b->link.reason);
	} else if (b->link.state == LINK_UP && t - b->heard >= ECHO_WAIT * b->freq) {
		if (b->echoes >= ECHO_TRIES) { terminate(u, ENDED_LOST); return; }
		b->echoes++; b->heard = t;
		(void)put32(b->cp + 4, b->lcp.ask & ASK_MAGIC ? b->magic : 0);
		control(u, PPP_LCP, ECHO_REQ, b->echoes, 4);
	}
}

/* on: whether there is a link; off: the link ended */
static int bus_enable(struct unit *u, int on)
{
	if (on) return u->bus.link.state != LINK_UP;
	if (u->bus.link.state != LINK_ENDING) terminate(u, ENDED_STOP);
	return 0;
}

static void start(struct unit *u, u32 io)
{
	struct bus *b = &u->bus;
	struct ppplink *l = &b->link;
	int i;
	mcpy(l, (void *)L32(io + S2_DATA), sizeof *l);
	l->user[63] = l->password[63] = 0;
	l->auth = l->reason = l->bytesin = l->bytesout = l->framesin = l->framesout = l->bad = 0;
	l->state = LINK_IDLE;
	if (l->mtu < MTU_MIN) l->mtu = MTU_MIN;
	if (l->mtu > MTU_MAX) l->mtu = MTU_MAX;
	b->startio = io;
	b->rxn = 0; b->esc = 0; b->over = 0; b->upaddr = 0; b->answered = 0; b->method = 0;
	b->rxaccm = b->txaccm = 0xffffffff;
	B8(b->io + 79) = 0x20;                    /* io_SerFlags = SERF_SHARED (devices/serial.h) */
	b->dev = OpenDevice("serial.device", (u32)u->id, b->io) == 0;
	if (!b->dev) { finish(u, ENDED_PORT); return; }
	for (i = 0; i < NTX; i++) mcpy((void *)b->tx[i].io, (void *)b->io, 82);
	if (l->mode == LINK_SLIP) {
		if (l->local && l->peer) up(u); else finish(u, ENDED_ADDRESS);
		return;
	}
	b->magic = (now(u) ^ (u32)u) * 0x41c64e6d + 1;
	b->lcp.ask = (l->mtu != MTU_MAX ? ASK_MRU : 0) | ASK_ACCM | ASK_MAGIC;
	b->ipcp.ask = ASK_ADDR | (l->dns[0] ? 0 : ASK_DNS1 | ASK_DNS2);
	begin(u, &b->lcp, LINK_LCP);
}

static int bus_command(struct unit *u, u32 io)
{
	struct bus *b = &u->bus;
	u16 cmd = W16(io + IO_COMMAND);
	u32 *kept = cmd == PPP_WAIT ? &b->waitio : &b->stopio;
	if (!L32(io + S2_DATA)) { B8(io + IO_ERROR) = S2ERR_BAD_ARGUMENT; L32(io + S2_WIRE) = S2WERR_NULL_POINTER; return 0; }
	if (cmd == PPP_START) {
		if (b->link.state != LINK_IDLE) { B8(io + IO_ERROR) = S2ERR_BAD_STATE; return 0; }
		start(u, io);
		return 1;
	}
	if (cmd != PPP_STATE && b->link.state != LINK_IDLE) {
		if (*kept) { B8(io + IO_ERROR) = S2ERR_BAD_STATE; return 0; }
		*kept = io;
		if (cmd == PPP_STOP) {
			if (b->link.state == LINK_LCP) finish(u, ENDED_STOP);       /* nothing agreed yet */
			else if (b->link.state != LINK_ENDING) terminate(u, ENDED_STOP);
		}
		return 1;
	}
	answer(u, &io);
	return 1;
}

static int bus_open(struct unit *u)
{
	struct bus *b = &u->bus;
	int i, k, ok;
	u16 v;
	for (i = 0; i < 256; i++) {               /* x^16 + x^12 + x^5 + 1, low bit first (RFC 1662 C.2) */
		for (v = (u16)i, k = 0; k < 8; k++) v = (u16)(v & 1 ? (v >> 1) ^ 0x8408 : v >> 1);
		b->fcs[i] = v;
	}
	nlist(&b->writes);
	b->lcp.proto = PPP_LCP; b->ipcp.proto = PPP_IPCP;
	b->link.mtu = 576; b->link.baud = 57600;
	if ((b->port = CreateMsgPort()) == 0) return 0;
	ok = (b->io = CreateIORequest(b->port, 82)) != 0;         /* struct IOExtSer */
	for (i = 0; i < NTX; i++) if ((b->tx[i].io = CreateIORequest(b->port, 82)) == 0) ok = 0;
	return ok;
}
static void bus_close(struct unit *u)
{
	struct bus *b = &u->bus;
	int i;
	if (b->link.state != LINK_IDLE) finish(u, ENDED_STOP);
	for (i = 0; i < NTX; i++) if (b->tx[i].io) DeleteIORequest(b->tx[i].io);
	if (b->io) DeleteIORequest(b->io);
	if (b->port) DeleteMsgPort(b->port);
}
