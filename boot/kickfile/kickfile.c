/* Kickstart file module: a Kickstart from a file in Devs/Kickstarts of the AmigaDOS boot partition in place of the one
 * the boot disk holds (docs/bootmenu.md "Kickstart files"). An AmigaDOS load file of one hunk on the boot disk
 * (mkimage.py --kick; module table index BMOD_KICK), loaded by the Early Startup Control (cart/bootmenu/bootmenu.c:
 * the list, the check at Use, the start at Boot) and by the drives module (drives/drives.c: the saved choice at a Mac
 * startup) and called with a request (kickfile.h). Before DOS: the file is read through macscsi.device by its blocks.
 *
 * What the file is, is found in the file (KfLoad): a Kickstart of 512 or 256 KB, alone or in a larger file, in either
 * byte order, plain or encrypted (AMIROMTYPE1, with the drawer's rom.key), its checksum, the addresses it is linked for,
 * and what the port needs of it. What the port changes in it and takes from it is found by rules in the image: the write
 * sites (kssites.h) and topaz 8's place, which the cartridge reads from its ROM data area (cart/vecs.c struct ks_data);
 * everything else cart/vecs.c finds at each start.
 *
 * The change (KfSwap) is the end of a ColdReboot with another Kickstart in the RAM behind $F80000: the pages of it
 * given to fast RAM (memmap.h mm_give) are mapped there again, the image is copied, the ROM data are written, the layout
 * record is made anew without given pages, the cartridge is told that its next start is the first on this Kickstart
 * (HWINFO[63]), and exec's restart code in the cartridge goes on (cart.S goaway). ExecBase stays, so exec takes over the
 * Early Startup Control's boot choices (KickTagPtr) as at every ColdReboot. */
#include <exec/types.h>
#include <exec/memory.h>
#include <exec/io.h>
#include <exec/execbase.h>
#include <exec/resident.h>
#include <intuition/intuition.h>
#include <dos/dosextens.h>
#include "../cart/bootmenu/bm_gcc.h"
#include "../cart/floppy/fdf.h"
#include "../cart/bootmenu/bm_calls.h"
#include "kickfile.h"
#include "kssites.h"
typedef unsigned int   u32;
typedef unsigned short u16;
typedef unsigned char  u8;
#include "../memmap.h"

#define HWINFO    (bmc->hwinfo)
#define MREC      ((struct mm_rec *)MM_REC_ADDR)
#define KSD_SLOT  0x00F00012u               /* cart.S ks_data_slot: the ROM data area's start and end */
#define KSD_HEAD  28                        /* struct ks_data before tab */
#define COPY_KICK 0x4143504Bu               /* cart/vecs.c DATA_COPY_KICK */
#define EXEC_MIN  36                        /* the extension calls exec functions of V36 (CreateMsgPort, AllocVec ...) */
#define FILE_MAX  (0x100000 + 8192)         /* the largest file read: 1 MB and what may hang on it */
#define KEY_MAX   16384
#define B4        512

int kf_main(const struct bm_calls *t, struct kf_req *q);
extern char bm_mod_end[];                   /* cart/bootmenu/bm_mod.ld */
static const struct bm_calls *bmc;
static struct ExecBase       *SysBase;
static struct kf_req         *rq;

#ifdef RELEASE
#define LOGF(...) ((void)0)
#else
#define LOGF(...) do { char _l[160]; sprintf(_l,__VA_ARGS__); bmc->puts(_l); } while (0)
#endif

/* strings: the reasons, at most KF_WHY - 1 characters */
#define MSG_NOPART  "no AmigaDOS boot partition"
#define MSG_NODIR   "no drawer Devs/Kickstarts"
#define MSG_NOFILE  "not in Devs/Kickstarts"
#define MSG_READ    "read error"
#define MSG_MEM     "no memory"
#define MSG_NOKICK  "no Kickstart"
#define MSG_NOKEY   "encrypted, no rom.key"
#define MSG_BADKEY  "not the Kickstart of rom.key"
#define MSG_SUM     "damaged: checksum"
#define MSG_LINK    "linked for $%08lx"
#define MSG_EXT     "needs an extension ROM file"
#define MSG_HOOK    "starts no extension at $F00000"
#define MSG_EXEC    "exec.library %ld, %ld is the lowest supported"
#define MSG_DISK    "not found on the boot disk"
#define MSG_LAYOUT  "no room for it in the RAM"
#define MSG_LOOP    "starts again and again"
#define MSG_ALERT1  "Not started: Kickstart file %s"
#define MSG_ALERT2  "(%s)"
#define MSG_ALERT3  "The built-in Kickstart is in use."

static VOID Why(const char *s) { strcpy(rq->why,s); }

/* ---------------- files of the drawer ---------------- */
static struct fdf_parts *part;
static UBYTE blk[B4], dat[B4];
static u32   key[2];                        /* rom.key: header block, bytes (0: none) */

static int Rd(u32 b, APTR to, u32 n) { return bmc->fdf_rd(part->ffs_id,part->ffs_start + b,to,n); }
static u32 L(const UBYTE *b, int i) { return ((const u32 *)b)[i]; }

static UBYTE Up(UBYTE c) { return (c >= 'a' && c <= 'z') || (part->ffs_intl && c >= 0xE0 && c != 0xF7 && c != 0xFF) ? c - 32 : c; }

/* the entry name (n characters) of the drawer whose block is in blk, its header block then in blk; 0: none, -1: read error */
static LONG Entry(const char *name)
{
u32 h = strlen(name), i, b, n = h;

    for (i = 0; i < n; i++)
        h = (h * 13 + Up(name[i])) & 0x7FF;
    for (b = L(blk,6 + h % 72); b; b = L(blk,124))
    {
        if (Rd(b,blk,1))
            return -1;
        if (blk[432] == n)
        {
            for (i = 0; i < n && Up(blk[433 + i]) == Up(name[i]); i++) ;
            if (i == n)
                return b;
        }
    }
    return 0;
}

/* Devs/Kickstarts of the boot partition: its block in blk; 0: done */
static int Drawer(VOID)
{
LONG r;

    part = bmc->fdf_parts;
    if (!bmc->fdf_ffs_part())
    {
        Why(MSG_NOPART);
        return -1;
    }
    r = Rd(part->ffs_root,blk,1) ? -1 : Entry("Devs");
    if (r > 0)
        r = Entry("Kickstarts");
    if (r > 0 && (LONG)L(blk,127) > 0)
        return 0;
    Why(r < 0 ? MSG_READ : MSG_NODIR);
    return -1;
}

/* the file whose header block is in blk, at most max bytes of it, to buf (room for whole blocks); 0: done */
static int Read(UBYTE *buf, u32 max)
{
u32 left = L(blk,81), i = 0, n = L(blk,2), b, run, ofs = !(part->ffs_dostype & 1), per = ofs ? 488 : 512, ext;

    if (left > max)
        left = max;
    while (left)
    {
        if (i == n || i == 72)
        {
            if (!(ext = L(blk,126)) || Rd(ext,blk,1) || L(blk,0) != 16)      /* T_LIST */
                return -1;
            i = 0; n = L(blk,2);
            continue;
        }
        b = L(blk,77 - i);
        for (run = 1; i + run < n && i + run < 72 && !ofs && run * per < left && L(blk,77 - i - run) == b + run; run++) ;
        if (Rd(b,ofs ? dat : buf,run))
            return -1;
        per = ofs ? 488 : run * 512;
        if (per > left)
            per = left;
        if (ofs)
            CopyMem(dat + 24,buf,per);
        buf += per; left -= per; i += run;
        per = ofs ? 488 : 512;
    }
    return 0;
}

/* ---------------- what a file holds ---------------- */
#define W(p) (*(const u16 *)(p))
static int Head(const UBYTE *b) { return b[0] == 0x11 && (b[1] == 0x11 || b[1] == 0x14 || b[1] == 0x16) && W(b + 2) == 0x4EF9; }
static int Swapped(const UBYTE *b) { return b[1] == 0x11 && (b[0] == 0x11 || b[0] == 0x14 || b[0] == 0x16) && W(b + 2) == 0xF94E; }
static VOID Swap(UBYTE *b, u32 n)
{
u16 *w = (u16 *)b;

    for (n /= 2; n--; w++)
        *w = (u16)(*w << 8 | *w >> 8);
}
static int Crypt(const UBYTE *b) { return L(b,0) == 0x414D4952 && L(b,1) == 0x4F4D5459 && b[8] == 'P' && b[9] == 'E' && b[10] == '1'; }

static u32 Sum(const UBYTE *b, u32 len)     /* exec's checksum: $FFFFFFFF for a whole image */
{
const u32 *l = (const u32 *)b;
u32        s = 0, v;

    for (len /= 4; len--;)
    {
        v = *l++;
        s += v;
        s += s < v;
    }
    return s;
}

/* rom.key into allocated memory (KEY_MAX bytes), its length; 0: none. The drawer's block in blk goes */
static UBYTE *Key(u32 *len)
{
UBYTE *k;

    *len = 0;
    if (!key[0] || !(*len = key[1]) || *len > KEY_MAX - 512 || !(k = AllocMem(KEY_MAX,MEMF_PUBLIC)))
        return NULL;
    if (!Rd(key[0],blk,1) && !Read(k,*len))
        return k;
    FreeMem(k,KEY_MAX);
    return NULL;
}

static VOID FindKey(VOID)                   /* the drawer's block in blk */
{
LONG b = Entry("rom.key");

    key[0] = b > 0 ? b : 0;
    key[1] = b > 0 ? L(blk,81) : 0;
}

/* physical address of logical a in the block (memmap.h): its pages given to fast RAM are Kickstart's again soon */
static int InBlock(u32 a, u32 len)
{
u32 e = a + len, p;

    for (a &= ~0xFFF; a < e; a += 0x1000)
    {
        p = mm_phys(MREC,a);
        if (p == 0xFFFFFFFF || p - MREC->block < MM_BLOCK_SIZE)
            return 1;
    }
    return 0;
}

/* memory of which no page lies in the block */
static APTR Outside(u32 len)
{
APTR m = AllocMem(len,MEMF_PUBLIC), n;

    if (m && InBlock((u32)m,len))
    {
        n = AllocMem(len,MEMF_PUBLIC | MEMF_REVERSE);
        FreeMem(m,len);
        if (!(m = n) || !InBlock((u32)m,len))
            return m;
        FreeMem(m,len);
        m = AllocMem(len,MEMF_CHIP);
    }
    return m;
}

struct image {
	UBYTE *buf;                         /* the memory; the Kickstart, 512 KB, at its start */
	u32    size;                        /* of the memory */
};
static VOID Drop(struct image *im) { if (im->buf) FreeMem(im->buf,im->size); im->buf = NULL; }

/* the Kickstart in the n bytes at b made the 512 KB image at b: 0, else the reason */
static int Shape(UBYTE *b, u32 n)
{
u32 at, len, e, link = 0, found = 0, i;

    for (at = 0; at + 0x40000 <= n; at += 0x40000)
        for (len = 0x80000; len >= 0x40000; len >>= 1)
        {
            if (at + len > n)
                continue;
            if (Swapped(b + at))
                Swap(b + at,n - at);
            if (!Head(b + at))
                continue;
            e = L(b + at,1);
            if ((e & -len) != (0u - len & 0xFFFFFF))
            {
                if (!link)
                    link = e;
                continue;
            }
            if (Sum(b + at,len) != 0xFFFFFFFF)
            {
                found = 1;
                continue;
            }
            for (i = 0; at && i < len / 4; i++)
                ((u32 *)b)[i] = ((u32 *)(b + at))[i];
            if (len == 0x40000)                         /* 256 KB: both halves of $F80000-$FFFFFF */
                CopyMem(b,b + len,len);
            return 0;
        }
    if (found)
        Why(MSG_SUM);
    else if (link)
        sprintf(rq->why,MSG_LINK,link);
    else
        Why(MSG_NOKICK);
    return -1;
}

/* the RomTag name of the image: its offset, 0: none */
static u32 RomTag(const UBYTE *b, const char *name)
{
u32 a, p, i;

    for (a = 0; a < 0x7FFE0; a += 2)
        if (W(b + a) == RTC_MATCHWORD && (L(b + a + 2,0) & 0x7FFFF) == a && L(b + a + 2,0) >> 19 == 0xF80000 >> 19)
        {
            p = L(b + a + 14,0) - 0xF80000;
            for (i = 0; p + i < 0x80000 && b[p + i] == name[i]; i++)
                if (!name[i])
                    return a;
        }
    return 0;
}

/* what the port needs of the image, by its code: 0, else the reason.
 *  - The cold start's test for an extension at $F00000 (exec/coldstart.asm: "lea $F00000,a1", "cmpi.w #$1111,(a1)",
 *    "jmp 2(a1)"): the cartridge starts there.
 *  - exec.library EXEC_MIN or later: the functions the extension calls. */
static int Needs(const UBYTE *b)
{
u32 a, i, t;

    if (L(b,6) == 0x41524F53)                           /* "AROS": the first of two images */
    {
        Why(MSG_EXT);
        return -1;
    }
    for (a = 0; a < 0x400; a += 2)
        if (W(b + a) == 0x43F9 && L(b + a + 2,0) == 0x00F00000)
            for (i = a + 6; i < a + 24; i += 2)
                if (W(b + i) == 0x0C51 && W(b + i + 2) == 0x1111 && (L(b + i + 4,0) == 0x4EE90002 || L(b + i + 6,0) == 0x4EE90002 || L(b + i + 8,0) == 0x4EE90002))
                    goto hook;
    Why(MSG_HOOK);
    return -1;
hook:
    if (!(t = RomTag(b,"exec.library")) || b[t + 11] < EXEC_MIN)
    {
        sprintf(rq->why,MSG_EXEC,(ULONG)(t ? b[t + 11] : 0),(ULONG)EXEC_MIN);
        return -1;
    }
    return 0;
}

/* the file name read, made a 512 KB image and checked: 0, im->buf is the caller's; else the reason */
static int FileImage(const char *name, struct image *im)
{
LONG   r;
u32    n, i, kl;
UBYTE *k, dir[B4];

    im->buf = NULL;
    if (Drawer())
        return -1;
    CopyMem(blk,dir,B4);
    FindKey();
    CopyMem(dir,blk,B4);
    if ((r = Entry(name)) <= 0 || (LONG)L(blk,127) != -3)
    {
        Why(r < 0 ? MSG_READ : MSG_NOFILE);
        return -1;
    }
    n = L(blk,81);
    if (n < 0x40000 || n > FILE_MAX)
    {
        Why(MSG_NOKICK);
        return -1;
    }
    im->size = (n < 0x80000 ? 0x80000 : n + 511) & ~511;
    if (!(im->buf = Outside(im->size)))
    {
        Why(MSG_MEM);
        return -1;
    }
    if (Read(im->buf,n))
        Why(MSG_READ);
    else
    {
        r = 0;
        if (Crypt(im->buf))
        {
            if (!(k = Key(&kl)))
            {
                Why(MSG_NOKEY);
                Drop(im);
                return -1;
            }
            for (n -= 11, i = 0, r = 0; i < n; i++)
            {
                im->buf[i] = im->buf[i + 11] ^ k[r];
                if (++r == (LONG)kl)
                    r = 0;
            }
            FreeMem(k,KEY_MAX);
            r = !Head(im->buf) && !Swapped(im->buf);
        }
        if (r)
            Why(MSG_BADKEY);
        else if (!Shape(im->buf,n) && !Needs(im->buf))
            return 0;
    }
    Drop(im);
    return -1;
}

/* the built-in Kickstart and its ROM data (ksd, n bytes) from the payload on the boot disk (mkimage.py payload:
 * +12 the cartridge's offset, +16 its length, +20 Kickstart's offset); 0: done */
static UBYTE ksd[1024];
static int BuiltIn(struct image *im, u32 n)
{
u32 *t = (u32 *)blk, pay, cart, ks, i, o;

    im->size = 0x80000 + 1024;
    if (!(im->buf = Outside(im->size)))
    {
        Why(MSG_MEM);
        return -1;
    }
    if (!bmc->disk_io(0,HWINFO[23] - BMOD_TABLE,1,t) && t[0] == BMOD_MAGIC && t[2] && t[BMOD_PAY])
    {
        pay = t[2] - t[BMOD_PAY];
        if (!bmc->disk_io(0,pay,1,t) && t[1] == 0x414F5342)           /* 'AOSB' (stage2.S) */
        {
            cart = t[3]; ks = t[5];
            if (!bmc->disk_io(0,pay + ks / 512,0x80000 / 512 + (ks % 512 != 0),im->buf))
            {
                if (o = ks % 512)
                    for (i = 0; i < 0x80000 / 4; i++)
                        ((u32 *)im->buf)[i] = *(u32 *)(im->buf + o + 4 * i);
                o = cart + *(volatile u32 *)KSD_SLOT - MM_BLOCK;
                if (n <= sizeof(ksd) - 512 && Sum(im->buf,0x80000) == 0xFFFFFFFF &&
                    !bmc->disk_io(0,pay + o / 512,(o % 512 + n + 511) / 512,ksd))
                {
                    if (o %= 512)
                        for (i = 0; i < n; i++)
                            ksd[i] = ksd[i + o];
                    return 0;
                }
            }
        }
    }
    Why(MSG_DISK);
    Drop(im);
    return -1;
}

/* topaz 8 (fontgen.py location): the TextFont whose ln_Name (+10) is "topaz.font", tf_YSize (+20) and tf_XSize (+24) 8,
 * characters $20-$7E 8 wide at bit 8 * (c - $20): its address, tf_CharData, tf_Modulo into d; not found: zeros, and the
 * status overlay has no text (cart/vecs.c ovl_draw) */
static VOID Topaz(const UBYTE *b, u32 *d)
{
static const char name[] = "topaz.font";
u32 a, p, i, loc;

    d[0] = d[1] = d[2] = 0;
    for (a = 0; a < 0x80000 - 52; a += 2)
    {
        if (W(b + a + 20) != 8 || W(b + a + 24) != 8 || (p = L(b + a + 10,0) - 0xF80000) > 0x80000 - sizeof(name))
            continue;
        for (i = 0; i < sizeof(name) && b[p + i] == name[i]; i++) ;
        loc = L(b + a + 40,0) - 0xF80000;
        if (i < sizeof(name) || b[a + 32] > 0x20 || b[a + 33] < 0x7E || loc > 0x7F000 || (loc & 1) || L(b + a + 34,0) - 0xF80000 > 0x7F000)
            continue;
        for (i = 0x20; i < 0x7F && L(b + loc + 4 * (i - b[a + 32]),0) == ((i - 0x20) << 19 | 8); i++) ;
        if (i < 0x7F)
            continue;
        d[0] = 0xF80000 + a; d[1] = L(b + a + 34,0); d[2] = W(b + a + 38);
        return;
    }
}

/* What an image does to an Amiga board or to a CPU's MMU and the Mac cannot take, made to do nothing, by the instructions and in
 * any version; the checksum refitted. The cartridge knows the first four by their exact words too (cart/vecs.c
 * patch_ttregs, patch_a4000) and takes what is written here as already done, the same words at the same places.
 * 0 "movec Dn/An,TC/ITT0/ITT1/DTT0/DTT1/URP/SRP" (4E7B, control register $003-$007, $806, $807): 2 NOPs. The MMU is the
 *   cartridge's; exec's TypeOfCPU and its reset code write these on a 68040.
 * 1 "move.l #$F8xxxx,$8.w" in the cold start: a bus error handler for the 68030's frame; bra.s over it.
 * 2 "movea.l #$08000000,a0" with "move.b #$80,$DE0000" after it: the RAM sizing of an A3000 or A4000 in expansion.library's
 *   diag init; bra.w behind the move.
 * 3 "lea $FF000000,a0; jsr -66(a6)": the configuration of Zorro III boards; Zorro II's $E80000 instead.
 * 4 RomTags for the hardware of one Amiga board that cart/kshidden.h does not name: "... bonus" (its memory and bus controllers),
 *   "... scsi.device" (a second SCSI controller beside scsi.device): RT_MATCHWORD cleared. */
static int Ends(const UBYTE *b, u32 p, const char *end)     /* the name at image address p: ends so, with something before it */
{
u32 i, n = strlen(end), l;

    for (l = 0; p + l < 0x80000 && l < 40 && b[p + l]; l++) ;
    while (l && (b[p + l - 1] == 13 || b[p + l - 1] == 10 || b[p + l - 1] == ' '))
        l--;
    if (l <= n || (b[p] == 'A' && b[p + 1] == '4' && l == 11))      /* "A4000 bonus": the cartridge's own (cart/kshidden.h) */
        return 0;
    for (i = 0; i < n && (b[p + l - n + i] | 0x20) == (end[i] | 0x20); i++) ;
    return i == n;
}
static VOID Adapt(UBYTE *b)
{
u16 *w = (u16 *)b, c;
u32  i, j, n[5] = { 0, 0, 0, 0, 0 };

    for (i = 0; i < 0x40000 - 0x100; i++)
    {
        c = w[i + 1] & 0xFFF;
        if (w[i] == 0x4E7B && ((c >= 3 && c <= 7) || c == 0x806 || c == 0x807))
        {
            w[i] = w[i + 1] = 0x4E71;
            n[0]++;
        }
        else if (i < 0x800 && w[i] == 0x21FC && (w[i + 1] & 0xFFF8) == 0x00F8 && w[i + 3] == 8)
        {
            w[i] = 0x6006;
            n[1]++;
        }
        else if (w[i] == 0x207C && w[i + 1] == 0x0800 && !w[i + 2])
        {
            for (j = i + 3; j < i + 0x60 && !(w[j] == 0x13FC && w[j + 1] == 0x80 && w[j + 2] == 0xDE && !w[j + 3]); j++) ;
            if (j < i + 0x60)
            {
                w[i] = 0x6000;
                w[i + 1] = (u16)(2 * (j + 4 - i) - 2);
                n[2]++;
                i = j + 3;
            }
        }
        else if (w[i] == 0x41F9 && w[i + 1] == 0xFF00 && !w[i + 2] && w[i + 3] == 0x4EAE && w[i + 4] == 0xFFBE)
        {
            w[i + 1] = 0x00E8;
            n[3]++;
        }
        else if (w[i] == RTC_MATCHWORD && L((UBYTE *)(w + i + 1),0) == 0xF80000 + 2 * i &&
                 (j = L((UBYTE *)(w + i + 7),0) - 0xF80000) < 0x80000 && (Ends(b,j,"bonus") || Ends(b,j,"scsi.device")))
        {
            LOGF("[kick] switched off: ROM module at $%08lx, %s\n",0xF80000 + 2 * i,(ULONG)b + j);
            w[i] = 0;
            n[4]++;
        }
    }
    ((u32 *)(b + 0x7FFE8))[0] = 0;
    ((u32 *)(b + 0x7FFE8))[0] = ~Sum(b,0x80000);
    LOGF("[kick] adapted: %ld MMU register writes, %ld bus error vectors, %ld RAM sizings, %ld Zorro III configurations, %ld board modules\n",
         n[0],n[1],n[2],n[3],n[4]);
}

/* the ROM data of the image (cart/vecs.c struct ks_data), n bytes at ksd: 0: done */
static int RomData(const UBYTE *b, u32 n)
{
struct kss *s = AllocMem(sizeof(*s),MEMF_PUBLIC | MEMF_CLEAR);
u32         h;
int         ns, na, off, len;

    if (!s)
    {
        Why(MSG_MEM);
        return -1;
    }
    memset(ksd,0,n);
    Topaz(b,(u32 *)ksd);
    kss_find(s,b);
    len = kss_encode(s,ksd + KSD_HEAD,(int)n - KSD_HEAD,&ns,&na,&off,&h);
    ((u32 *)ksd)[3] = L(b + 0x7FFE8,0);
    ((u32 *)ksd)[4] = h;
    ((u16 *)ksd)[10] = (u16)ns;
    ((u16 *)ksd)[11] = (u16)na;
    ((u16 *)ksd)[12] = (u16)off;
    LOGF("[kick] ROM data: %ld and %ld of %ld and %ld write sites, %ld of %ld bytes, topaz 8 at $%08lx\n",
         ns,na,s->nsite,s->nal,(ULONG)(len + KSD_HEAD),n,((u32 *)ksd)[0]);
    (void)len;
    FreeMem(s,sizeof(*s));
    return 0;
}

/* ---------------- the change ---------------- */
static struct { const u32 *img; u32 ksd, n; struct kf_state st; } sw;
static struct mm_rec nr;

/* the layout record without the pages given to fast RAM: as cart/vecs.c relayout, the sizes as they are */
static int Layout(VOID)
{
struct mm_rec *r = MREC;
struct mm_par  par;

    par.chip = r->chip; par.p96 = r->p96; par.place = MMP_FIXED; par.arg = r->block; par.rlo = r->rlo; par.rhi = r->rhi;
    par.fb_lo = r->fb_lo; par.fb_hi = r->fb_hi; par.romx = (r->flags & MMF_ROMX) != 0;
    if (r->magic == MM_MAGIC && !mm_layout(&nr,r->ck,(int)r->nck,&par))
        return 0;
    Why(MSG_LAYOUT);
    return -1;
}

static inline VOID Push(VOID) { __asm__ volatile("nop\n\tcpusha %%bc\n\tpflusha\n\tnop" ::: "memory"); }

/* supervisor mode, IPL 7, on exec's supervisor stack; does not return */
VOID KfSwap(VOID);
VOID KfSwap(VOID)
{
struct mm_rec *r = MREC;
struct mm_tab  t;
volatile u32  *d, *s;
u32            i, v, eb = *(volatile u32 *)4;

    /* the cartridge's own tables (memmap.h MM_FULL_TAB): Kickstart's pages given to fast RAM behind their addresses again */
    __asm__ volatile("movec %0, %%urp\n\tmovec %0, %%srp\n\tpflusha\n\tnop" :: "d"(MM_BPHYS(r,MM_FULL_TAB)) : "memory");
    t.w = MM_FULL_TAB; t.p = MM_BPHYS(r,MM_FULL_TAB); t.size = MM_TAB_END - MM_FULL_TAB; t.next = t.size; t.voidpt = 0;
    for (i = 0; i < 256; i++)                   /* and all of them writable (cart/chip.c prot_set) */
    {
        if (!(d = mm_slot(&t,MM_BLOCK + (i << 12),0)))
            continue;
        if (i >= MM_KS_PG && MM_GIVEN(r,i))
            *d = (r->block + (i << 12)) | MM_CB;
        else if (*d & MM_UR)
            *d &= ~MM_PROT;
    }
    Push();
    for (i = 0; i < 0x20000; i++)               /* through a register: net/chkautoinc.py */
    {
        v = sw.img[i];
        __asm__ volatile("" : "+d"(v));
        ((volatile u32 *)MM_KS)[i] = v;
    }
    d = (volatile u32 *)*(volatile u32 *)KSD_SLOT;
    s = (volatile u32 *)sw.ksd;
    for (i = 0; i < sw.n / 4; i++)
    {
        v = s[i];
        __asm__ volatile("" : "+d"(v));
        d[i] = v;
    }
    /* a floppy image kept across the ColdReboot in pages that are Kickstart's again: none is kept (cart/floppy/drive.c
     * FDINFO: per unit flags, bit 2 kept, and the buffer, fd.h FD_BUF_OF of bits 24-31) */
    d = (volatile u32 *)0x00F7F400;
    for (i = 0; i < 4; i++)
        if (d[0] == 0x4644484F && (d[4 + 32 * i] & 4) && InBlock(d[5 + 32 * i],d[4 + 32 * i] >> 24 ? (d[4 + 32 * i] >> 24) << 15 : 901120 + 7168))
            d[0] = 0;
    if (!mm_lent(r))                            /* else goaway builds them (cart/vecs.c boot_rebuild) */
    {
        mm_tab_init(&t,MM_BOOT_TAB,MM_BPHYS(r,MM_BOOT_TAB),MM_FULL_TAB - MM_BOOT_TAB);
        mm_build(&t,&nr,0,0,MM_CB);
    }
    nr.boot_root = MM_BPHYS(r,MM_BOOT_TAB);
    for (i = 0; i < sizeof(nr) / 4; i++)
    {
        v = ((volatile u32 *)&nr)[i];
        __asm__ volatile("" : "+d"(v));
        ((volatile u32 *)r)[i] = v;
    }
    for (i = 0; i < sizeof(sw.st) / 4; i++)
    {
        v = ((volatile u32 *)&sw.st)[i];
        __asm__ volatile("" : "+d"(v));
        ((volatile u32 *)KF_ADDR)[i] = v;
    }
    /* exec takes AttnFlags over from the ExecBase it finds (startexec.asm 232): the CPU's own ones (cart/m68k.c) */
    *(volatile u16 *)(eb + 296) = (u16)*bmc->cpu_attn;
    /* the sound chip's FIFO mode off, its interrupt taken: cart/vecs.c does it for a start on a Kickstart already changed
     * only, and exec's own level 5 handler cannot end the interrupt */
    ((volatile u8 *)0x50F14000)[0x801] = 0;
    (void)((volatile u8 *)0x50F14000)[0x804];
    HWINFO[63] = COPY_KICK;
    HWINFO[22] &= ~2;                           /* the button at the Mac startup: the cartridge knows it as it is now */
    Push();
    bmc->goaway();
}
extern VOID KfSuper(VOID);
__asm__(
"	.globl	KfSuper\n"
"KfSuper:\n"                                   /* exec Supervisor (LVO -30): a5 = the code */
"	move.l	4.w,%a6\n"
"	lea	1f(%pc),%a5\n"
"	jsr	-30(%a6)\n"
"	rts\n"
"1:	ori.w	#0x0700,%sr\n"
"	nop\n"
"	jsr	KfSwap\n");

/* the state record, an empty one made when there is none */
static struct kf_state *State(VOID)
{
struct kf_state *st = KFSTATE;

    if (st->magic != KF_MAGIC)
    {
        memset(st,0,sizeof(*st));
        st->magic = KF_MAGIC;
    }
    return st;
}

/* the Kickstart name ("": the built-in one) in place and started; returns only when it is refused */
static VOID Start(const char *name)
{
struct image im;
u32          n = ((volatile u32 *)KSD_SLOT)[1] - *(volatile u32 *)KSD_SLOT;

    if (name[0] ? FileImage(name,&im) : BuiltIn(&im,n))
        return;
    bmc->fdf_done();
    if (n <= sizeof(ksd) && !(name[0] && (Adapt(im.buf),RomData(im.buf,n))) && !Layout())
    {
        /* this module, the image and exec's supervisor stack must not lie where the new Kickstart goes */
        if (InBlock((u32)kf_main,(u32)bm_mod_end - (u32)kf_main) || InBlock((u32)im.buf,0x80000) ||
            InBlock((u32)SysBase->SysStkLower,(u32)SysBase->SysStkUpper - (u32)SysBase->SysStkLower))
            Why(MSG_MEM);
        else
        {
            CopyMem(State(),&sw.st,sizeof(sw.st));
            if (!sw.st.loaded[0])                       /* the built-in one runs */
            {
                sw.st.ver = (UBYTE)*(volatile u16 *)(MM_KS + 12);
                sw.st.rev = *(volatile u16 *)(MM_KS + 14);
            }
            memset(sw.st.loaded,0,KF_NAME);
            sw.st.tries = 0;
            strcpy(sw.st.loaded,name);
            sw.img = (const u32 *)im.buf;
            sw.ksd = (u32)ksd;
            sw.n   = n;
            LOGF("[kick] Kickstart %ld.%ld (%s): in place, restart\n",(ULONG)W(im.buf + 12),(ULONG)W(im.buf + 14),(ULONG)(name[0] ? name : "built-in"));
            if (name[0])
                kf_mark(bmc,blk,name,1);
            KfSuper();
        }
    }
    Drop(&im);
}

/* ---------------- requests ---------------- */
static VOID List(VOID)
{
UBYTE         *k = NULL, dir[B4], *h;
u32            i, j, b, kl, l;
int            n = 0;
struct kf_file f, *e;

    if (Drawer())
    {
        n = -1;
        goto done;
    }
    CopyMem(blk,dir,B4);
    FindKey();
    k = Key(&kl);
    for (i = 0; i < 72 && n < rq->max; i++)
        for (b = L(dir,6 + i); b && n < rq->max; b = l)
        {
            if (Rd(b,blk,1))
            {
                Why(MSG_READ);
                n = -1;
                goto done;
            }
            l = L(blk,124);
            f.size = L(blk,81);
            if ((LONG)L(blk,127) != -3 || f.size < 0x40000 || blk[432] > 30)     /* a Kickstart is 256 KB or more */
                continue;
            for (j = 0; j < sizeof(f.name); j++)
                f.name[j] = j < blk[432] ? blk[433 + j] : 0;
            f.ver = f.rev = 0xFFFF;
            if (!Read(dat,488))                                  /* its first block, through dat */
            {
                h = dat;
                if (Crypt(h) && k)
                    for (h += 11, j = 0; j < 16; j++)
                        h[j] ^= k[j % kl];
                if (h != dat)
                    CopyMem(h,dat,16);
                if (Swapped(dat))
                    Swap(dat,16);
                if (Head(dat))
                {
                    f.ver = W(dat + 12); f.rev = W(dat + 14);
                }
            }
            for (e = rq->list + n; e > rq->list; e--)            /* by name */
            {
                for (j = 0; Up(e[-1].name[j]) == Up(f.name[j]) && f.name[j]; j++) ;
                if (Up(e[-1].name[j]) < Up(f.name[j]))
                    break;
                e[0] = e[-1];
            }
            *e = f;
            n++;
        }
done:
    if (k)
        FreeMem(k,KEY_MAX);
    rq->max = n;
}

/* the refusal in the state as an alert of 10 s (intuition TimedDisplayAlert, LVO -822, V39: 3.1 NDK intuition_lib.fd;
 * height in lines, time in display frames; the text: x word, y byte, characters, 0, 1 = another line) */
static VOID Line(UBYTE **p, UBYTE y, const char *fmt, const char *a, UBYTE more)
{
    (*p)[0] = 0; (*p)[1] = 16; (*p)[2] = y;
    sprintf((char *)*p + 3,fmt,(ULONG)a);
    *p += 4 + strlen((char *)*p + 3);
    *(*p)++ = more;
}
static VOID Show(VOID)
{
struct kf_state *st = State();
struct Library  *ib;
UBYTE            m[256], *p = m;
unsigned int     r[6];

    st->shown = 1;
    if (!st->fail || !(ib = OpenLibrary("intuition.library",39)))
        return;
    Line(&p,14,MSG_ALERT1,st->failed,1);
    Line(&p,28,MSG_ALERT2,st->why,1);
    Line(&p,42,MSG_ALERT3,"",0);
    r[0] = 0; r[1] = 52; r[2] = (u32)m; r[3] = 500;
    bmc->lvo_call((u32)ib,-822,r);
    CloseLibrary(ib);
}

__attribute__((section(".text.entry"))) int kf_main(const struct bm_calls *t, struct kf_req *q)
{
struct image     im;
struct kf_state *st;
int              r = 0;

    if (t->magic != BMC_MAGIC || t->version < BMC_VERSION)
        return -1;
    bmc     = t;
    rq      = q;
    SysBase = *(struct ExecBase **)4;
    q->why[0] = 0;
    switch (q->op)
    {
        case KF_LIST:
            List();
            r = q->max;
            break;
        case KF_CHECK:
            if (r = FileImage(q->name,&im))
                LOGF("[kick] Not usable: %s (%s)\n",(ULONG)q->name,(ULONG)q->why);
            else
                Drop(&im);
            break;
        case KF_BACK:
            st = State();
            Why(MSG_LOOP);
            goto refused;
        case KF_START:
            st = State();
            st->fail = 0;
            Start(q->name);
        refused:
            r = -1;
            LOGF("[kick] Not started: %s (%s)\n",(ULONG)(q->name[0] ? q->name : "the built-in Kickstart"),(ULONG)q->why);
            if (q->name[0])
            {
                memset(st->failed,0,KF_NAME);
                strcpy(st->failed,q->name);
                strcpy(st->why,q->why);
                st->fail  = 1;
                st->shown = 0;
                if (st->loaded[0])
                    Start("");
            }
            break;
        case KF_SHOW:
            Show();
            break;
    }
    if (part)
        bmc->fdf_done();
    return r;
}
