/* macppp.h: the commands of its own that macppp.device (macppp.c) has beside SANA-II, for the program that makes the
 * connection (pppcmd.c). ios2_Data points to a struct ppplink; ios2_Error is 0 whenever the command was carried out,
 * the outcome of the link is in reason. */
#define PPP_START 0x9000    /* in: mode, mtu, baud, accm, local, peer, dns, user, password. Answered when the link is up
                             * (reason 0) or has failed. The caller holds serial.device's unit open, shared, with the
                             * line's parameters set; the device opens it a second time and sets none. */
#define PPP_WAIT  0x9001    /* answered when the link has ended, at once without a link; one at a time */
#define PPP_STOP  0x9002    /* ends the link, answered when serial.device is closed */
#define PPP_STATE 0x9003    /* the numbers as they are now */

struct ppplink {
	u32 mode;               /* LINK_PPP, LINK_SLIP */
	u32 mtu;                /* largest IP packet; lowered to what the far end takes */
	u32 baud;               /* for S2_DEVICEQUERY only */
	u32 accm;               /* control characters the line does not carry (RFC 1662 7.1): bit n = character n */
	u32 local, peer;        /* IP addresses; 0 = given by the far end (PPP) */
	u32 dns[2];             /* name servers; the first 0 = asked from the far end */
	u32 auth;               /* login the far end asked for: 0, PPP_PAP, PPP_CHAP */
	u32 reason;             /* why the link ended or did not come up, below */
	u32 state;              /* below */
	u32 bytesin, bytesout, framesin, framesout, bad;
	char user[64], password[64];    /* into the device only */
};
enum { LINK_PPP, LINK_SLIP };
enum { ENDED_NOT, ENDED_PORT, ENDED_SILENT, ENDED_REFUSED, ENDED_METHOD, ENDED_ADDRESS, ENDED_PEER, ENDED_LOST,
       ENDED_STOP };        /* serial port not opened; no answer; login refused; login method not supported; no IP
                             * address; ended by the far end; far end silent; PPP_STOP */
enum { LINK_IDLE, LINK_LCP, LINK_LOGIN, LINK_IPCP, LINK_UP, LINK_ENDING };
#define PPP_LCP  0xc021     /* RFC 1661 6; RFC 1334 2, RFC 1994 3, RFC 1332 2 */
#define PPP_PAP  0xc023
#define PPP_CHAP 0xc223
#define PPP_IPCP 0x8021
#define PPP_IP   0x0021
