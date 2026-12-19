/* daynaport.device - SANA-II (rev. 2) driver for the DaynaPORT SCSI/Link network adapter as emulated by
 * BlueSCSI v2 (Wi-Fi bridge on a Pico W), through macscsi.device HD_SCSICMD (aosmac68k).
 *
 * Unit number = SCSI ID of the DaynaPORT (BlueSCSI: an empty file NE<id>.hda on the SD card). AmiTCP:
 * db/interfaces "dayna dev=DEVS:Networks/daynaport.device", interface dayna<id>.
 *
 * DaynaPORT protocol (BlueSCSI-v2 lib/SCSI2SD/src/firmware/network.c, scsiNetworkCommand):
 *   12 INQUIRY        vendor "Dayna", product "SCSI/Link" (src/BlueSCSI_config.h DRIVEINFO_NETWORK)
 *   09                MAC address + 3 counters (18 bytes)
 *   0E                cdb[5] bit 7: enable (queue cleared) / disable reception
 *   08 READ(6)        cdb[3..4] allocation, cdb[5] = C0 (bit 6: several frames per command); per frame
 *                     6-byte header (length BE incl. 4-byte CRC, 0, 0, 0, 0x10 = more follow), frame
 *                     padded to 60 bytes, CRC32; nothing queued = 6 zero bytes
 *   0A WRITE(6)       cdb[3..4] = frame length, cdb[5] = 0: one frame without preamble
 *   0D                add multicast address (6 bytes out)
 * Frames are polled: after every command, at once again while frames arrive (up to 8 READs), else every
 * timer.device UNIT_VBLANK tick of 20 ms. Not used: the Wi-Fi commands (1C); BlueSCSI joins the network
 * from bluescsi.ini (WiFiSSID/WiFiPassword).
 *
 * The SANA-II commands: sana2.c. The station address is the adapter's (BlueSCSI uses it as the Wi-Fi MAC). */
#include "sana2.h"

#define REVISION 1
#define NUNITS 7                /* SCSI IDs 0-6 */
#define TIMER_UNIT 1            /* UNIT_VBLANK */
#define TASK_PRI 0
#define RXSIZE 3060             /* two frames of DAYNAPORT_SCSI_PACKET_MAX + 6 (network.h) */
struct bus {
	u32 port, io;              /* macscsi.device */
	int dev;
	u8 scsicmd[32], cdb[12], sense[20];
	u8 rx[RXSIZE + 12], tx[1536];
};
#include "sana2.c"

/* ---------------- the SCSI bus ---------------- */
/* one HD_SCSICMD (devices/scsidisk.h struct SCSICmd); 0 = GOOD, *act = bytes moved */
static int scsi(struct unit *u, int clen, u8 *buf, u32 len, int in, u32 *act)
{
	u32 sc = (u32)u->bus.scsicmd, io = u->bus.io;
	L32(sc + 0) = (u32)buf; L32(sc + 4) = len; L32(sc + 8) = 0;
	L32(sc + 12) = (u32)u->bus.cdb; W16(sc + 16) = (u16)clen; W16(sc + 18) = 0;
	B8(sc + 20) = (u8)((in ? 1 : 0) | 2);     /* SCSIF_READ/WRITE | SCSIF_AUTOSENSE */
	B8(sc + 21) = 0;
	L32(sc + 22) = (u32)u->bus.sense; W16(sc + 26) = 18; W16(sc + 28) = 0;
	W16(io + IO_COMMAND) = 28;                /* HD_SCSICMD */
	L32(io + IO_DATA) = sc; L32(io + IO_LENGTH) = 30;
	DoIO(io);
	if (act) *act = L32(sc + 8);
	return B8(io + IO_ERROR) || B8(sc + 21);
}
static void cdb6(struct unit *u, u8 op, u32 len, u8 c5)
{
	mset(u->bus.cdb, 0, sizeof u->bus.cdb);
	u->bus.cdb[0] = op; u->bus.cdb[3] = (u8)(len >> 8); u->bus.cdb[4] = (u8)len; u->bus.cdb[5] = c5;
}
static int enable(struct unit *u, int on)
{
	cdb6(u, 0x0E, 0, on ? 0x80 : 0);
	return scsi(u, 6, 0, 0, 0, 0);
}

/* one READ(6); 1 = frames came (poll again at once) */
static int poll(struct unit *u)
{
	u32 act = 0, p = 0;
	int got = 0;
	cdb6(u, 0x08, RXSIZE, 0xC0);
	if (scsi(u, 6, u->bus.rx, RXSIZE, 1, &act)) return 0;
	while (p + 6 <= act) {
		u8 *h = u->bus.rx + p;
		u32 len = ((u32)h[0] << 8) | h[1];
		if (!len || p + 6 + len > act) break;
		if (len >= 64 && len <= 1518) { deliver(u, h + 6, len - 4); got = 1; }   /* minus the CRC */
		else u->stats[2]++;                   /* BadData */
		p += 6 + len;
		if (!(h[5] & 0x10)) break;
	}
	return got;
}

static int inquiry_ok(struct unit *u)
{
	static const char v[] = "Dayna", p[] = "SCSI/Link";
	u32 act = 0, i;
	u8 *b = u->bus.rx;
	cdb6(u, 0x12, 0, 0); u->bus.cdb[4] = 36;
	mset(b, 0, 36);
	if (scsi(u, 6, b, 36, 1, &act) || act < 25) return 0;
	for (i = 0; i < 5; i++) if (b[8 + i] != (u8)v[i]) return 0;
	for (i = 0; i < 9; i++) if (b[16 + i] != (u8)p[i]) return 0;
	cdb6(u, 0x09, 18, 0);                     /* MAC address and statistics */
	if (scsi(u, 6, b, 18, 1, &act) || act < 6) return 0;
	mcpy(u->mac, b, 6);
	return 1;
}

static int bus_enable(struct unit *u, int on) { return enable(u, on); }
static int bus_room(const struct unit *u) { (void)u; return 1; }
static u32 bus_wait(const struct unit *u) { (void)u; return 20000; }
static u32 bus_special(const struct unit *u, u32 rec, u32 max) { (void)u; (void)rec; (void)max; return 0; }
static void bus_service(struct unit *u) { int k; for (k = 0; k < 8 && poll(u); k++) ; }

static int bus_send(struct unit *u, u32 io)
{
	u32 n = frame(u, io, u->bus.tx);
	if (!n) return 0;
	cdb6(u, 0x0A, n, 0);
	if (scsi(u, 6, u->bus.tx, n, 0, 0)) { B8(io + IO_ERROR) = S2ERR_TX_FAILURE; L32(io + S2_WIRE) = S2WERR_GENERIC_ERROR; }
	else u->stats[1]++;                       /* PacketsSent */
	return 0;
}

/* the adapter takes addresses and gives none back: a removal is accepted without effect */
static void bus_multicast(struct unit *u, u32 io, int on)
{
	if (!on) return;
	mcpy(u->bus.tx, (void *)(io + S2_SRC), 6);
	cdb6(u, 0x0D, 6, 0);
	if (scsi(u, 6, u->bus.tx, 6, 0, 0)) B8(io + IO_ERROR) = S2ERR_TX_FAILURE;
}

static int bus_open(struct unit *u)
{
	struct bus *b = &u->bus;
	if ((b->port = CreateMsgPort()) != 0) b->io = CreateIORequest(b->port, 48);
	if (b->io) b->dev = OpenDevice("macscsi.device", (u32)u->id, b->io) == 0;
	if (!b->dev || !inquiry_ok(u)) return 0;
	enable(u, 0);                             /* reception off until CONFIGINTERFACE */
	return 1;
}
static void bus_close(struct unit *u)
{
	struct bus *b = &u->bus;
	if (b->dev) CloseDevice(b->io);
	if (b->io) DeleteIORequest(b->io);
	if (b->port) DeleteMsgPort(b->port);
}
