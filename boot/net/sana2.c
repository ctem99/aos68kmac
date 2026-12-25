/* sana2.c: the SANA-II (rev. 2) part that the port's network drivers share: the device, its openers, the requests and
 * the unit task. Included by a driver's source (dayna.c, macether.c, macppp.c) after sana2.h, struct bus, NUNITS (units 0 to
 * NUNITS - 1), REVISION (the device's, beside version 1), TIMER_UNIT (the timer.device unit of the polls) and TASK_PRI (the unit task's priority); the driver's own
 * part is the functions bus_* below.
 *
 * CMD_READ, CMD_WRITE, CMD_FLUSH, S2_DEVICEQUERY, S2_GETSTATIONADDRESS, S2_CONFIGINTERFACE, S2_ADD/DELMULTICASTADDRESS,
 * S2_MULTICAST, S2_BROADCAST, S2_TRACKTYPE/UNTRACKTYPE (accepted, no per-type statistics), S2_GETGLOBALSTATS,
 * S2_GETSPECIALSTATS, S2_ONEVENT (ONLINE/OFFLINE), S2_READORPHAN, S2_ONLINE, S2_OFFLINE, NSCMD_DEVICEQUERY.
 * Buffer management: S2_CopyToBuff / S2_CopyFromBuff (required); no packet filter hook, no promiscuous mode. The
 * station address is the adapter's; CONFIGINTERFACE does not change it. Requests that touch the hardware run in the
 * unit task; the others complete in BeginIO.
 *
 * A driver of another line than Ethernet defines BUS_WIRE and the five values of S2_DEVICEQUERY (WIRE_*, u is the
 * unit), BUS_COMMAND(cmd) for commands of its own, which go to its bus_command() in the unit task, and BUS_ACTIVE(u)
 * when bus_service is needed before the unit is online. Inside, frames keep the 14-byte Ethernet head. */
#ifndef BUS_WIRE
#define WIRE_ADDRBITS(u) 48
#define WIRE_MTU(u)      1500
#define WIRE_BPS(u)      10000000
#define WIRE_TYPE(u)     1                    /* S2WireType_Ethernet */
#define WIRE_RAWMTU(u)   1514
#endif
#ifndef BUS_ACTIVE
#define BUS_ACTIVE(u) ((u)->online)
#endif
struct opener {
	struct node node;
	struct list reads, orphans, events;
	u32 copyto, copyfrom;
};

struct unit {
	int id;
	u32 opencnt;
	int exclusive, initok, configured, online;
	struct list openers;
	u8 task[92];               /* struct Task (exec/tasks.i) */
	u8 *stack;
	u32 waiter;                /* task waiting for SIGF_SINGLE (open / close) */
	u32 cmdport, timeport, timeio, quitsig;
	int timerpending;
	u32 timerlen;              /* microseconds of the request under way */
	u8 mac[6];
	u32 stats[9];              /* struct Sana2DeviceStats */
	struct bus bus;
};
/* the driver's own part, called in the unit task */
static int bus_open(struct unit *u);                    /* the hardware found, u->mac read, reception off: 1 */
static void bus_close(struct unit *u);                  /* after bus_open, whatever that returned */
static int bus_enable(struct unit *u, int on);          /* reception on, off; 0 = done */
static int bus_room(const struct unit *u);              /* a further request can be taken */
static int bus_send(struct unit *u, u32 io);            /* a write request; 1 = kept, answered by the driver's part */
static void bus_service(struct unit *u);                /* frames that came and that went out */
static u32 bus_wait(const struct unit *u);              /* microseconds to the next bus_service */
static void bus_multicast(struct unit *u, u32 io, int on);
#ifdef BUS_COMMAND
static int bus_command(struct unit *u, u32 io);         /* a command of its own; 1 = kept, answered by the driver's part */
#endif
static u32 bus_special(const struct unit *u, u32 rec, u32 max);   /* struct Sana2SpecialStatRecord; how many written */
#define STACKSIZE 6144
static struct unit *units[NUNITS];
static u32 seglist;
static const u16 nscmds[] = { CMD_READ, CMD_WRITE, CMD_FLUSH, S2_DEVICEQUERY, S2_GETSTATIONADDRESS,
	S2_CONFIGINTERFACE, S2_ADDMULTICASTADDRESS, S2_DELMULTICASTADDRESS, S2_MULTICAST, S2_BROADCAST,
	S2_TRACKTYPE, S2_UNTRACKTYPE, S2_GETTYPESTATS, S2_GETSPECIALSTATS, S2_GETGLOBALSTATS, S2_ONEVENT,
	S2_READORPHAN, S2_ONLINE, S2_OFFLINE, NSCMD_DEVICEQUERY, 0 };

u32 c_init(u32 base, u32 seg)
{
	SysBase = *(void **)4;
	B8(base + 8) = 3;                         /* NT_DEVICE */
	L32(base + 10) = (u32)devname;
	B8(base + 14) = 6;                        /* LIBF_SUMUSED | LIBF_CHANGED */
	W16(base + 20) = 1; W16(base + 22) = REVISION;
	L32(base + 24) = (u32)idstring;
	seglist = seg;
	return base;
}

/* ---------------- unit task ---------------- */
static void reply(u32 io) { if (!(B8(io + IO_FLAGS) & IOF_QUICK)) ReplyMsg(io); }

/* ONLINE / OFFLINE events of every opener (S2_ONEVENT) */
static void event(struct unit *u, u32 ev)
{
	struct opener *o;
	u32 io, nx;
	Forbid();
	FOR(o, &u->openers) {
		for (io = (u32)o->events.head; ((struct node *)io)->succ; io = nx) {
			nx = (u32)((struct node *)io)->succ;
			if (L32(io + S2_WIRE) & ev) { rem((void *)io); L32(io + S2_WIRE) = ev; B8(io + IO_ERROR) = 0; ReplyMsg(io); }
		}
	}
	Permit();
}

/* one received frame to the first matching CMD_READ of every opener, else to S2_READORPHAN */
static void deliver(struct unit *u, u8 *f, u32 flen)
{
	u32 got[16];
	struct opener *og[16];
	int n = 0, k, orphan = 0;
	u32 type = ((u32)f[12] << 8) | f[13];
	struct opener *o;
	u8 fl = 0;
	if (f[0] & 1) fl = (f[0] & f[1] & f[2] & f[3] & f[4] & f[5]) == 0xff ? SANA2IOF_BCAST : SANA2IOF_MCAST;
	Forbid();
	FOR(o, &u->openers) {
		u32 io;
		FOR(io, &o->reads) if (L32(io + S2_TYPE) == type) break;
		if (((struct node *)io)->succ && n < 16) { rem((void *)io); got[n] = io; og[n++] = o; }
	}
	if (!n) {
		orphan = 1;
		FOR(o, &u->openers) {
			u32 io = (u32)remhead(&o->orphans);
			if (io && n < 16) { got[n] = io; og[n++] = o; }
		}
	}
	Permit();
	u->stats[0]++;                            /* PacketsReceived */
	if (orphan) u->stats[5]++;                /* UnknownTypesReceived */
	for (k = 0; k < n; k++) {
		u32 io = got[k];
		int raw = B8(io + IO_FLAGS) & SANA2IOF_RAW;
		u32 dl = raw ? flen : flen - 14;
		mset((void *)(io + S2_SRC), 0, 32);
		mcpy((void *)(io + S2_SRC), f + 6, 6);
		mcpy((void *)(io + S2_DST), f, 6);
		L32(io + S2_TYPE) = type;
		L32(io + S2_LEN) = dl;
		B8(io + IO_FLAGS) = (u8)((B8(io + IO_FLAGS) & ~(SANA2IOF_BCAST | SANA2IOF_MCAST)) | fl);
		if (bmcall(og[k]->copyto, (void *)L32(io + S2_DATA), raw ? f : f + 14, dl) & 0xffff) B8(io + IO_ERROR) = 0;
		else { B8(io + IO_ERROR) = S2ERR_NO_RESOURCES; L32(io + S2_WIRE) = S2WERR_BUFF_ERROR; u->stats[2]++; }
		ReplyMsg(io);
	}
}

/* the frame of a write request into t: its length (at least 60 bytes), 0 = refused, the error in the request */
static u32 frame(struct unit *u, u32 io, u8 *t)
{
	u16 cmd = W16(io + IO_COMMAND);
	struct opener *o = (struct opener *)L32(io + S2_BM);
	int raw = B8(io + IO_FLAGS) & SANA2IOF_RAW;
	u32 len = L32(io + S2_LEN), flen;
	if (!u->configured) { B8(io + IO_ERROR) = S2ERR_BAD_STATE; L32(io + S2_WIRE) = S2WERR_NOT_CONFIGURED; return 0; }
	if (!u->online) { B8(io + IO_ERROR) = S2ERR_OUTOFSERVICE; L32(io + S2_WIRE) = S2WERR_UNIT_OFFLINE; return 0; }
	if (raw ? (len < 14 || len > 1514) : len > 1500) { B8(io + IO_ERROR) = S2ERR_MTU_EXCEEDED; return 0; }
	if (cmd == S2_MULTICAST && !(B8(io + S2_DST) & 1)) { B8(io + IO_ERROR) = S2ERR_BAD_ADDRESS; L32(io + S2_WIRE) = S2WERR_BAD_MULTICAST; return 0; }
	if (raw) {
		if (!(bmcall(o->copyfrom, t, (void *)L32(io + S2_DATA), len) & 0xffff)) goto bufferr;
		flen = len;
	} else {
		if (cmd == S2_BROADCAST) mset(t, 0xff, 6); else mcpy(t, (void *)(io + S2_DST), 6);
		mcpy(t + 6, u->mac, 6);
		t[12] = (u8)(L32(io + S2_TYPE) >> 8); t[13] = (u8)L32(io + S2_TYPE);
		if (!(bmcall(o->copyfrom, t + 14, (void *)L32(io + S2_DATA), len) & 0xffff)) goto bufferr;
		flen = len + 14;
	}
	if (raw && cmd == S2_BROADCAST) mset(t, 0xff, 6);
	while (flen < 60) t[flen++] = 0;
	return flen;
bufferr:
	B8(io + IO_ERROR) = S2ERR_NO_RESOURCES; L32(io + S2_WIRE) = S2WERR_BUFF_ERROR;
	return 0;
}

static void docmd(struct unit *u, u32 io)
{
	u16 cmd = W16(io + IO_COMMAND);
	B8(io + IO_ERROR) = 0;
	TRACE("[sana2] task cmd ", cmd);
	switch (cmd) {
	case CMD_WRITE: case S2_MULTICAST: case S2_BROADCAST:
		if (bus_send(u, io)) return;          /* answered when the frame is out */
		break;
	case S2_CONFIGINTERFACE:
		if (u->configured) { B8(io + IO_ERROR) = S2ERR_BAD_STATE; L32(io + S2_WIRE) = S2WERR_IS_CONFIGURED; break; }
		/* fall through */
	case S2_ONLINE:
		if (!u->configured && cmd == S2_ONLINE) { B8(io + IO_ERROR) = S2ERR_BAD_STATE; L32(io + S2_WIRE) = S2WERR_NOT_CONFIGURED; break; }
		if (!u->online) {
			if (bus_enable(u, 1)) { B8(io + IO_ERROR) = S2ERR_TX_FAILURE; break; }
			u->configured = 1; u->online = 1;
			u->stats[6]++;                    /* Reconfigurations */
			event(u, S2EVENT_ONLINE);
		}
		u->configured = 1;
		break;
	case S2_OFFLINE:
		if (u->online) { bus_enable(u, 0); u->online = 0; event(u, S2EVENT_OFFLINE); }
		break;
	case S2_ADDMULTICASTADDRESS: case S2_DELMULTICASTADDRESS:
		bus_multicast(u, io, cmd == S2_ADDMULTICASTADDRESS);
		break;
#ifdef BUS_COMMAND
	default:
		if (bus_command(u, io)) return;
#endif
	}
	ReplyMsg(io);
}

void c_task(struct unit *u)
{
	u32 cmdsig, timesig, qsig, m;
	int tdev = 0;
	u->cmdport = CreateMsgPort(); u->timeport = CreateMsgPort();
	u->quitsig = AllocSignal(-1);
	if (u->cmdport && u->timeport && (s32)u->quitsig >= 0) u->timeio = CreateIORequest(u->timeport, 40);
	if (u->timeio) tdev = OpenDevice("timer.device", TIMER_UNIT, u->timeio) == 0;
	u->initok = tdev && bus_open(u);
	if (u->initok) {
		Signal(u->waiter, SIGF_SINGLE);
		cmdsig = 1u << B8(u->cmdport + 15); timesig = 1u << B8(u->timeport + 15); qsig = 1u << u->quitsig;
		for (;;) {
			u32 w = BUS_ACTIVE(u) ? bus_wait(u) : 0;
			if (u->timerpending && w && w < u->timerlen) {     /* sooner than the request under way */
				AbortIO(u->timeio); WaitIO(u->timeio);
				SetSignal(0, timesig);
				u->timerpending = 0;
			}
			if (!u->timerpending && w) {
				W16(u->timeio + IO_COMMAND) = 9;  /* TR_ADDREQUEST */
				L32(u->timeio + 32) = 0; L32(u->timeio + 36) = w;
				SendIO(u->timeio);
				u->timerpending = 1; u->timerlen = w;
			}
			if (Wait(cmdsig | timesig | qsig) & qsig) break;
			while ((m = GetMsg(u->timeport)) != 0) u->timerpending = 0;
			do {
				while (bus_room(u) && (m = GetMsg(u->cmdport)) != 0) docmd(u, m);
				if (BUS_ACTIVE(u)) bus_service(u);
			} while (bus_room(u) && *(u32 *)L32(u->cmdport + 20));     /* mp_MsgList not empty */
		}
		if (BUS_ACTIVE(u)) bus_enable(u, 0);
		u->online = 0;
		while ((m = GetMsg(u->cmdport)) != 0) { B8(m + IO_ERROR) = (u8)IOERR_ABORTED; ReplyMsg(m); }
		if (u->timerpending) { AbortIO(u->timeio); WaitIO(u->timeio); }
	}
	bus_close(u);
	if (tdev) CloseDevice(u->timeio);
	if (u->timeio) DeleteIORequest(u->timeio);
	if (u->timeport) DeleteMsgPort(u->timeport);
	if (u->cmdport) DeleteMsgPort(u->cmdport);
	if ((s32)u->quitsig >= 0) FreeSignal(u->quitsig);
	Forbid();                                 /* the task ends (RemTask by the default finalPC) before the waiter runs */
	Signal(u->waiter, SIGF_SINGLE);
}

/* ---------------- device vectors ---------------- */
static struct unit *unit_start(int id)
{
	struct unit *u = (struct unit *)AllocMem(sizeof(struct unit), MEMF_PUBLIC | MEMF_CLEAR);
	u32 t;
	if (!u) return 0;
	u->stack = (u8 *)AllocMem(STACKSIZE, MEMF_PUBLIC | MEMF_CLEAR);
	if (!u->stack) { FreeMem(u, sizeof(struct unit)); return 0; }
	u->id = id;
	u->quitsig = (u32)-1;
	nlist(&u->openers);
	t = (u32)u->task;
	B8(t + 8) = 1;                            /* NT_TASK */
	B8(t + 9) = TASK_PRI;
	L32(t + 10) = (u32)devname;
	L32(t + 58) = (u32)u->stack; L32(t + 62) = (u32)u->stack + STACKSIZE; L32(t + 54) = (u32)u->stack + STACKSIZE;
	nlist((struct list *)(t + 74)); B8(t + 86) = 10;   /* tc_MemEntry, NT_MEMORY */
	L32(t + 88) = (u32)u;                     /* tc_UserData */
	u->waiter = FindTask(0);
	SetSignal(0, SIGF_SINGLE);
	AddTask(t, task_entry);
	Wait(SIGF_SINGLE);
	if (!u->initok) { FreeMem(u->stack, STACKSIZE); FreeMem(u, sizeof(struct unit)); return 0; }
	return u;
}

static void unit_stop(struct unit *u)
{
	u->waiter = FindTask(0);
	SetSignal(0, SIGF_SINGLE);
	Signal((u32)u->task, 1u << u->quitsig);
	Wait(SIGF_SINGLE);
	FreeMem(u->stack, STACKSIZE);
	FreeMem(u, sizeof(struct unit));
}

u32 c_expunge(u32 base);

void c_open(u32 base, u32 io, u32 unit, u32 flags)
{
	struct unit *u;
	struct opener *o;
	u32 tag, to = 0, from = 0;
	B8(io + IO_ERROR) = (u8)IOERR_OPENFAIL;
	W16(base + 32) = (u16)(W16(base + 32) + 1);      /* lib_OpenCnt: no expunge while opening */
	TRACE("[sana2] open unit ", unit);
	TRACE("[sana2] open bm ", L32(io + S2_BM));
	if (unit >= NUNITS || (flags & SANA2OPF_PROM)) goto fail;
	/* buffer management tags (utility/tagitem.h: TAG_DONE 0, TAG_IGNORE 1, TAG_MORE 2, TAG_SKIP 3) */
	for (tag = L32(io + S2_BM); tag; ) {
		u32 id = L32(tag), d = L32(tag + 4);
		if (id == 0) break;
		if (id == 2) { tag = d; continue; }
		if (id == 3) { tag += 8 * (d + 1); continue; }
		if (id == 0x800B0001) to = d;         /* S2_CopyToBuff */
		if (id == 0x800B0002) from = d;       /* S2_CopyFromBuff */
		tag += 8;
	}
	if (!to || !from) goto fail;
	o = (struct opener *)AllocMem(sizeof *o, MEMF_PUBLIC | MEMF_CLEAR);
	if (!o) goto fail;
	nlist(&o->reads); nlist(&o->orphans); nlist(&o->events);
	o->copyto = to; o->copyfrom = from;
	u = units[unit];
	if (u && (u->exclusive || (flags & SANA2OPF_MINE))) { FreeMem(o, sizeof *o); goto fail; }
	if (!u) {
		u = unit_start((int)unit);
		if (!u) { FreeMem(o, sizeof *o); goto fail; }
		units[unit] = u;
	}
	if (flags & SANA2OPF_MINE) u->exclusive = 1;
	addtail(&u->openers, o);
	u->opencnt++;
	L32(io + IO_UNIT) = (u32)u;
	L32(io + S2_BM) = (u32)o;
	L32(io + IO_DEVICE) = base;
	B8(io + IO_ERROR) = 0;
	B8(base + 14) &= (u8)~8;                          /* LIBF_DELEXP */
	TRACE("[sana2] open ok ", (u32)o);
	return;
fail:
	W16(base + 32) = (u16)(W16(base + 32) - 1);
}

static void abort_list(struct list *l)
{
	u32 io;
	while ((io = (u32)remhead(l)) != 0) { B8(io + IO_ERROR) = (u8)IOERR_ABORTED; ReplyMsg(io); }
}

u32 c_close(u32 base, u32 io)
{
	struct unit *u = (struct unit *)L32(io + IO_UNIT);
	struct opener *o = (struct opener *)L32(io + S2_BM);
	Forbid();
	abort_list(&o->reads); abort_list(&o->orphans); abort_list(&o->events);
	rem(o);
	Permit();
	FreeMem(o, sizeof *o);
	L32(io + IO_UNIT) = (u32)-1; L32(io + IO_DEVICE) = (u32)-1;
	if (--u->opencnt == 0) { units[u->id] = 0; unit_stop(u); }
	else u->exclusive = 0;
	W16(base + 32) = (u16)(W16(base + 32) - 1);
	if (W16(base + 32) == 0 && (B8(base + 14) & 8)) return c_expunge(base);
	return 0;
}

u32 c_expunge(u32 base)
{
	u32 seg = seglist;
	if (W16(base + 32)) { B8(base + 14) |= 8; return 0; }
	RemoveNode(base);
	FreeMem(base - W16(base + 16), W16(base + 16) + W16(base + 18));   /* lib_NegSize, lib_PosSize */
	return seg;
}

void c_beginio(u32 base, u32 io)
{
	struct unit *u = (struct unit *)L32(io + IO_UNIT);
	struct opener *o = (struct opener *)L32(io + S2_BM);
	u16 cmd = W16(io + IO_COMMAND);
	(void)base;
	B8(io + 8) = 5;                                   /* NT_MESSAGE */
	B8(io + IO_ERROR) = 0;
	TRACE("[sana2] beginio ", ((u32)cmd << 16) | B8(io + IO_FLAGS));
	switch (cmd) {
	case CMD_READ: case S2_READORPHAN:
		B8(io + IO_FLAGS) &= (u8)~IOF_QUICK;
		Forbid();
		addtail(cmd == CMD_READ ? &o->reads : &o->orphans, (void *)io);
		Permit();
		return;
	case S2_ONEVENT: {
		u32 ev = L32(io + S2_WIRE);
		if (!(ev & (S2EVENT_ONLINE | S2EVENT_OFFLINE))) { B8(io + IO_ERROR) = S2ERR_NOT_SUPPORTED; L32(io + S2_WIRE) = S2WERR_BAD_EVENT; break; }
		Forbid();
		if ((ev & S2EVENT_ONLINE) && u->online) { L32(io + S2_WIRE) = S2EVENT_ONLINE; Permit(); break; }
		if ((ev & S2EVENT_OFFLINE) && !u->online) { L32(io + S2_WIRE) = S2EVENT_OFFLINE; Permit(); break; }
		B8(io + IO_FLAGS) &= (u8)~IOF_QUICK;
		addtail(&o->events, (void *)io);
		Permit();
		return;
	}
	case CMD_WRITE: case S2_MULTICAST: case S2_BROADCAST: case S2_CONFIGINTERFACE:
	case S2_ONLINE: case S2_OFFLINE: case S2_ADDMULTICASTADDRESS: case S2_DELMULTICASTADDRESS:
		B8(io + IO_FLAGS) &= (u8)~IOF_QUICK;
		PutMsg(u->cmdport, io);
		return;
	case CMD_FLUSH: {
		struct opener *p;
		Forbid();
		FOR(p, &u->openers) { abort_list(&p->reads); abort_list(&p->orphans); abort_list(&p->events); }
		Permit();
		break;
	}
	case S2_DEVICEQUERY: {
		u32 q = L32(io + S2_STAT);
		u8 d[34];
		u32 n;
		if (!q) { B8(io + IO_ERROR) = S2ERR_BAD_ARGUMENT; L32(io + S2_WIRE) = S2WERR_NULL_POINTER; break; }
		n = L32(q);
		TRACE("[sana2] devquery size ", n);
		if (n > 34) n = 34;
		mset(d, 0, sizeof d);
		L32(d + 4) = n;                               /* SizeSupplied */
		W16(d + 16) = WIRE_ADDRBITS(u);               /* AddrFieldSize */
		L32(d + 18) = WIRE_MTU(u);                    /* MTU */
		L32(d + 22) = WIRE_BPS(u);                    /* BPS */
		L32(d + 26) = WIRE_TYPE(u);                   /* HardwareType */
		L32(d + 30) = WIRE_RAWMTU(u);                 /* RawMTU */
		if (n > 4) mcpy((void *)(q + 4), d + 4, n - 4);
		break;
	}
	case S2_GETSTATIONADDRESS:
		mset((void *)(io + S2_SRC), 0, 32);
		mcpy((void *)(io + S2_SRC), u->mac, 6);
		mcpy((void *)(io + S2_DST), u->mac, 6);
		break;
	case S2_GETGLOBALSTATS:
		if (!L32(io + S2_STAT)) { B8(io + IO_ERROR) = S2ERR_BAD_ARGUMENT; L32(io + S2_WIRE) = S2WERR_NULL_POINTER; break; }
		mcpy((void *)L32(io + S2_STAT), u->stats, 36);
		break;
	case S2_GETSPECIALSTATS:                          /* struct Sana2SpecialStatHeader */
		if (!L32(io + S2_STAT)) { B8(io + IO_ERROR) = S2ERR_BAD_ARGUMENT; L32(io + S2_WIRE) = S2WERR_NULL_POINTER; break; }
		L32(L32(io + S2_STAT) + 4) = bus_special(u, L32(io + S2_STAT) + 8, L32(L32(io + S2_STAT)));
		break;
	case S2_GETTYPESTATS:
		B8(io + IO_ERROR) = S2ERR_BAD_STATE; L32(io + S2_WIRE) = S2WERR_NOT_TRACKED;
		break;
	case S2_TRACKTYPE: case S2_UNTRACKTYPE:
		break;
	case NSCMD_DEVICEQUERY: {                         /* devices/newstyle.h NSDeviceQueryResult (IOStdReq) */
		u32 r = L32(io + IO_DATA);
		if (!r || L32(io + IO_LENGTH) < 16) { B8(io + IO_ERROR) = (u8)IOERR_BADLENGTH; break; }
		L32(r + 0) = 0; L32(r + 4) = 16;
		W16(r + 8) = 7;                               /* NSDEVTYPE_SANA2 */
		W16(r + 10) = 0;
		L32(r + 12) = (u32)nscmds;
		L32(io + IO_ACTUAL) = 16;
		break;
	}
	default:
#ifdef BUS_COMMAND
		if (BUS_COMMAND(cmd)) {
			B8(io + IO_FLAGS) &= (u8)~IOF_QUICK;
			PutMsg(u->cmdport, io);
			return;
		}
#endif
		B8(io + IO_ERROR) = (u8)IOERR_NOCMD;
	}
	TRACE("[sana2] done ", ((u32)cmd << 16) | B8(io + IO_ERROR));
	reply(io);
}

u32 c_abortio(u32 base, u32 io)
{
	struct unit *u = (struct unit *)L32(io + IO_UNIT);
	struct opener *o;
	u32 n, found = 0;
	(void)base;
	Forbid();
	FOR(o, &u->openers) {
		struct list *ls[3];
		int k;
		ls[0] = &o->reads; ls[1] = &o->orphans; ls[2] = &o->events;
		for (k = 0; k < 3 && !found; k++) FOR(n, ls[k]) if (n == io) { found = 1; break; }
		if (found) break;
	}
	if (!found && u->cmdport) {                       /* still in the task's port (mp_MsgList +20) */
		FOR(n, (struct list *)(u->cmdport + 20)) if (n == io) { found = 1; break; }
	}
	if (found) { rem((void *)io); B8(io + IO_ERROR) = (u8)IOERR_ABORTED; ReplyMsg(io); }
	Permit();
	return found ? 0 : (u32)-1;
}
