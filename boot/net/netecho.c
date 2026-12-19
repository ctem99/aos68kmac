/* netecho - test of a TCP connection in both directions at once (tests/run.py test macether): HOST/A,PORT/A/N,KB/A/N
 * KB kilobytes of a byte pattern are sent to a host that sends back what it receives (tests/ethpeer.py echo_server), while
 * the answer is read and compared. Return code 0: all of it came back as it was sent. */
#include "rt.h"

#define TVAL(t) ((t)[1] * 3000 + (t)[2])
static u8 out[4096], in[4096];
static u8 pat(u32 i) { return (u8)(i * 7 + (i >> 8) * 13 + (i >> 16)); }

ENTRY int _start(void)
{
	static u32 args[3];
	static const char tmpl[] = "HOST/A,PORT/A/N,KB/A/N";
	struct sockaddr_in sa;
	u32 rd, total, sent = 0, got = 0, bad = 0, t0[3], t1[3], i, ticks;
	s32 s, n;
	int rc = 10;
	SysBase = *(void **)4;
	DOSBase = (void *)OpenLibrary("dos.library", 37);
	if (!DOSBase) return 20;
	mset(args, 0, sizeof args);
	if (!(rd = ReadArgs(tmpl, args, 0))) { PutStr("netecho: bad arguments\n"); CloseLibrary(DOSBase); return 20; }
	total = *(u32 *)args[2] * 1024;
	SockBase = (void *)OpenLibrary("bsdsocket.library", 0);
	if (!SockBase) { PutStr("netecho: no bsdsocket.library\n"); goto out; }
	mset(&sa, 0, sizeof sa);
	sa.len = sizeof sa; sa.family = AF_INET; sa.port = (u16)*(u32 *)args[1]; sa.addr = inet_addr((const char *)args[0]);
	s = socket(AF_INET, SOCK_STREAM, 0);
	if (s < 0 || connect(s, &sa, sizeof sa) < 0) { pf("netecho: not connected, errno %ld\n", (u32)Errno(), 0, 0, 0, 0, 0); goto out2; }
	DateStamp(t0);
	while (got < total) {
		u32 r[8], w[8], tv[2];
		mset(r, 0, sizeof r); mset(w, 0, sizeof w);
		r[s >> 5] |= 1u << (s & 31);
		if (sent < total && sent - got < 8192) w[s >> 5] |= 1u << (s & 31);      /* never more under way than the buffers hold */
		tv[0] = 60; tv[1] = 0;
		if (WaitSelect(s + 1, r, w, 0, tv, 0) <= 0) { PutStr("netecho: nothing for 60 s\n"); break; }
		if (w[s >> 5] >> (s & 31) & 1) {
			u32 k = total - sent > 2048 ? 2048 : total - sent;
			for (i = 0; i < k; i++) out[i] = pat(sent + i);
			n = send(s, out, k, 0);
			if (n <= 0) { pf("netecho: send, errno %ld\n", (u32)Errno(), 0, 0, 0, 0, 0); break; }
			sent += (u32)n;
		}
		if (r[s >> 5] >> (s & 31) & 1) {
			n = recv(s, in, sizeof in, 0);
			if (n <= 0) { pf("netecho: recv, errno %ld\n", (u32)Errno(), 0, 0, 0, 0, 0); break; }
			for (i = 0; i < (u32)n; i++) if (in[i] != pat(got + i)) bad++;
			got += (u32)n;
		}
	}
	DateStamp(t1);
	ticks = TVAL(t1) - TVAL(t0);
	pf("netecho: %lu bytes sent, %lu back, %lu wrong, %lu ticks of 1/50 s\n", sent, got, bad, ticks, 0, 0);
	if (got == total && !bad) rc = 0;
out2:
	if (s >= 0) CloseSocket(s);
	CloseLibrary(SockBase);
out:
	FreeArgs(rd);
	CloseLibrary(DOSBase);
	return rc;
}
