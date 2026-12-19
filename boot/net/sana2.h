/* sana2.h: types, exec.library calls and the SANA-II (rev. 2; devices/sana2.h) numbers of the port's network drivers
 * (sana2.c). */
typedef unsigned int u32;
typedef int s32;
typedef unsigned short u16;
typedef unsigned char u8;

struct regs { u32 d0, d1, d2, d3, d4, a0, a1, a2, a3; };
extern u32 lcall(void *base, s32 lvo, struct regs *r);
extern u32 bmcall(u32 fn, void *to, const void *from, u32 n);
extern void task_entry(void);
extern char devname[], idstring[];

static void *SysBase;
static u32 X(s32 lvo, u32 d0, u32 d1, u32 a0, u32 a1, u32 a2)
{
	struct regs r;
	r.d0 = d0; r.d1 = d1; r.d2 = 0; r.d3 = 0; r.d4 = 0; r.a0 = a0; r.a1 = a1; r.a2 = a2; r.a3 = 0;
	return lcall(SysBase, lvo, &r);
}
/* exec.library LVOs */
#define Forbid()               X(-132, 0, 0, 0, 0, 0)
#define Permit()               X(-138, 0, 0, 0, 0, 0)
#define AllocMem(n, f)         X(-198, (n), (f), 0, 0, 0)
#define FreeMem(p, n)          X(-210, (n), 0, 0, (u32)(p), 0)
#define RemoveNode(n)          X(-252, 0, 0, 0, (u32)(n), 0)
#define AddTask(t, pc)         X(-282, 0, 0, 0, (u32)(t), (u32)(pc))
#define FindTask(n)            X(-294, 0, 0, 0, (u32)(n), 0)
#define SetSignal(v, m)        X(-306, (v), (m), 0, 0, 0)
#define Wait(m)                X(-318, (m), 0, 0, 0, 0)
#define Signal(t, m)           X(-324, (m), 0, 0, (u32)(t), 0)
#define AllocSignal(n)         X(-330, (u32)(n), 0, 0, 0, 0)
#define FreeSignal(n)          X(-336, (u32)(n), 0, 0, 0, 0)
#define PutMsg(p, m)           X(-366, 0, 0, (u32)(p), (u32)(m), 0)
#define GetMsg(p)              X(-372, 0, 0, (u32)(p), 0, 0)
#define ReplyMsg(m)            X(-378, 0, 0, 0, (u32)(m), 0)
#define OpenDevice(n, u, io)   X(-444, (u), 0, (u32)(n), (u32)(io), 0)
#define CloseDevice(io)        X(-450, 0, 0, 0, (u32)(io), 0)
#define DoIO(io)               X(-456, 0, 0, 0, (u32)(io), 0)
#define SendIO(io)             X(-462, 0, 0, 0, (u32)(io), 0)
#define WaitIO(io)             X(-474, 0, 0, 0, (u32)(io), 0)
#define AbortIO(io)            X(-480, 0, 0, 0, (u32)(io), 0)
#define CreateIORequest(p, n)  X(-654, (n), 0, (u32)(p), 0, 0)
#define DeleteIORequest(io)    X(-660, 0, 0, (u32)(io), 0, 0)
#define CreateMsgPort()        X(-666, 0, 0, 0, 0, 0)
#define DeleteMsgPort(p)       X(-672, 0, 0, (u32)(p), 0, 0)
#define MEMF_PUBLIC 1
#define MEMF_FAST 4
#define MEMF_CLEAR 0x10000
#define SIGF_SINGLE 0x10

#define B8(a)  (*(volatile u8 *)(a))
#define W16(a) (*(volatile u16 *)(a))
#define L32(a) (*(volatile u32 *)(a))
/* struct IORequest (exec/io.h) and IOSana2Req (devices/sana2.h) */
#define IO_DEVICE 20
#define IO_UNIT 24
#define IO_COMMAND 28
#define IO_FLAGS 30
#define IO_ERROR 31
#define IO_ACTUAL 32      /* IOStdReq */
#define IO_LENGTH 36
#define IO_DATA 40
#define S2_WIRE 32
#define S2_TYPE 36
#define S2_SRC 40
#define S2_DST 56
#define S2_LEN 72
#define S2_DATA 76
#define S2_STAT 80
#define S2_BM 84
#define IOF_QUICK 1
#define SANA2IOF_RAW 0x80
#define SANA2IOF_BCAST 0x40
#define SANA2IOF_MCAST 0x20
#define SANA2OPF_MINE 1
#define SANA2OPF_PROM 2
#define IOERR_OPENFAIL (-1)
#define IOERR_ABORTED (-2)
#define IOERR_NOCMD (-3)
#define IOERR_BADLENGTH (-4)
enum { S2ERR_NO_RESOURCES = 1, S2ERR_BAD_ARGUMENT = 3, S2ERR_BAD_STATE = 4, S2ERR_BAD_ADDRESS = 5,
       S2ERR_MTU_EXCEEDED = 6, S2ERR_NOT_SUPPORTED = 8, S2ERR_OUTOFSERVICE = 10, S2ERR_TX_FAILURE = 11 };
enum { S2WERR_GENERIC_ERROR = 0, S2WERR_NOT_CONFIGURED = 1, S2WERR_UNIT_OFFLINE = 3, S2WERR_NOT_TRACKED = 5,
       S2WERR_BUFF_ERROR = 6, S2WERR_BAD_MULTICAST = 10, S2WERR_BAD_EVENT = 12, S2WERR_IS_CONFIGURED = 15,
       S2WERR_MULTICAST_FULL = 11, S2WERR_NULL_POINTER = 16, S2WERR_TOO_MANY_RETRIES = 17 };
#define S2EVENT_ONLINE 8
#define S2EVENT_OFFLINE 16
enum { CMD_READ = 2, CMD_WRITE = 3, CMD_FLUSH = 8, S2_DEVICEQUERY = 9, S2_GETSTATIONADDRESS, S2_CONFIGINTERFACE,
       S2_ADDMULTICASTADDRESS = 14, S2_DELMULTICASTADDRESS, S2_MULTICAST, S2_BROADCAST, S2_TRACKTYPE,
       S2_UNTRACKTYPE, S2_GETTYPESTATS, S2_GETSPECIALSTATS, S2_GETGLOBALSTATS, S2_ONEVENT, S2_READORPHAN,
       S2_ONLINE, S2_OFFLINE, NSCMD_DEVICEQUERY = 0x4000 };

/* exec-compatible lists (exec/lists.h) */
struct node { struct node *succ, *pred; };
struct list { struct node *head, *tail, *tailpred; };
static void nlist(struct list *l) { l->head = (struct node *)&l->tail; l->tail = 0; l->tailpred = (struct node *)&l->head; }
static void addtail(struct list *l, void *p)
{
	struct node *n = p;
	n->succ = (struct node *)&l->tail; n->pred = l->tailpred;
	l->tailpred->succ = n; l->tailpred = n;
}
static void rem(void *p) { struct node *n = p; n->pred->succ = n->succ; n->succ->pred = n->pred; }
static void *remhead(struct list *l) { struct node *n = l->head; if (!n->succ) return 0; rem(n); return n; }
#define FOR(n, l) for (n = (__typeof__(n))(l)->head; ((struct node *)n)->succ; n = (__typeof__(n))((struct node *)n)->succ)

#ifdef SANA2_TRACE
/* cartridge console print hook (bench/reboot.c: RTGINFO[8] at $F7F120) */
static void say(const char *s) { u32 f = *(volatile u32 *)0x00F7F120; if (f) ((void (*)(const char *))f)(s); }
static void sayx(const char *s, u32 v)
{
	char b[48]; int i = 0, k;
	while (*s && i < 36) b[i++] = *s++;
	for (k = 28; k >= 0; k -= 4) b[i++] = "0123456789abcdef"[(v >> k) & 15];
	b[i++] = '\n'; b[i] = 0; say(b);
}
#define TRACE(s, v) sayx(s, (u32)(v))
#else
#define TRACE(s, v)
#endif
static void mcpy(void *d, const void *s, u32 n) { u8 *a = d; const u8 *b = s; while (n--) *a++ = *b++; }
static void mset(void *d, int v, u32 n) { u8 *a = d; while (n--) *a++ = (u8)v; }

/* exec Supervisor: fn(arg) in supervisor mode with interrupts off (device.S) */
extern u32 super_call(u32 (*fn)(u32), u32 arg);
