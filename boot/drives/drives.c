/* Drives module: disk image files as hard disks before DOS starts. An AmigaDOS load file of one hunk on
 * the boot disk (mkimage.py --drives; module table index BMOD_DRIVES), loaded and called at cold start
 * by the Kickstart extension's stub (cart/bootmenu/bm_stub.c dv_stub_init, from the RomTag "trackdisk
 * images", priority 5: after macscsi.device has mounted the drives, before the strap). Everything it takes from
 * the extension goes through the call table (cart/bootmenu/bm_calls.h).
 *
 * The drives record (../drives.h) names a Kickstart file, which the module of kickfile/ starts before anything
 * is mounted (Kickstart, below), and up to four image files, each on the AmigaDOS boot partition
 * (FFS) or on the Mac's HFS boot partition. For each file:
 *  - the file is found again: AmigaDOS by its header block (type, own key, secondary type, name), HFS by
 *    its parent directory ID and name in the catalog (hfscat.h);
 *  - its block list (AmigaDOS: the file header's and the extension blocks' data block tables, FfsRuns;
 *    HFS: its extents, hfscat.h hcat_fork, the extents overflow file included) becomes a list of runs, and macscsi.device
 *    gets a unit on them (cart/scsi.c scsi_file_unit, units 16-19): reads and writes go to the file's
 *    own blocks, and the file stays where it is;
 *  - block 0 'DOS': the image is one partition, mounted whole as the next free DHn;
 *    a Rigid Disk Block in blocks 0-15 (devices/hardblocks.h): each partition block is mounted under
 *    its drive name (made unique), with the filesystem of its DosType from FileSystem.resource or,
 *    when the image's own (FileSysHeaderBlock, LoadSegBlocks) is newer or the only one, loaded from
 *    the image and added to the resource, as scsi.device does (scsidisk/mountstuff.asm);
 *  - boot priority: with the record's Boot flag the image's first bootable partition gets
 *    DRV_BOOTPRI (above the hard disk's 0, below the floppy drive's 5); every other partition
 *    stays below the hard disks of the bus (-11 and down), still listed in Boot Options.
 * A CD32 disc in the CD-ROM drive becomes the boot node CD0 (CdDisc) while the record names no boot disk. */
#include <exec/types.h>
#include <exec/memory.h>
#include <exec/io.h>
#include <exec/execbase.h>
#include <exec/resident.h>
#include <intuition/intuition.h>
#include <libraries/expansion.h>
#include <devices/hardblocks.h>
#include <resources/filesysres.h>
#include <libraries/expansionbase.h>
#include <libraries/configvars.h>
#include <dos/dosextens.h>
#include <dos/filehandler.h>
#include <dos/doshunks.h>
#include "../cart/bootmenu/bm_gcc.h"
#include "../cart/floppy/fdf.h"
#include "../cart/bootmenu/bm_calls.h"
#include "../drives.h"
#include "../kickfile/kickfile.h"
#include "hfscat.h"

#define HW_MAGIC    0x414F5348
#define HWINFO      (bmc->hwinfo)
#define DRVREC      ((struct drv_rec *)DRV_ADDR)
#define DRV_BOOTPRI 2
#define DRV_SYSPRI  3                       /* the system folder's boot priority */
#define DRV_CDPRI   2                       /* a CD32 disc's, as cdfs gives it on the CD32 */
#define RUNS_FIRST  4096                    /* runs of the first allocation; doubled when full */

static const struct bm_calls *bmc;
static struct ExecBase       *SysBase;
static struct ExpansionBase  *ExpansionBase;
static struct ConfigDev      *bootCD;       /* the ConfigDev of every boot node made here */
static const char             devName[] = "macscsi.device";

#ifdef RELEASE
#define LOGF(...) ((void)0)
#else
#define LOGF(...) do { char _l[160]; sprintf(_l,__VA_ARGS__); bmc->puts(_l); } while (0)
#endif

/* ---------------- blocks of a macscsi.device unit ---------------- */
static struct MsgPort  *ioPort;
static struct IOStdReq *ioReq;
static LONG             ioUnit = -1;

static VOID BlkClose(VOID)
{
    if (ioUnit >= 0)
        CloseDevice((struct IORequest *)ioReq);
    ioUnit = -1;
}

/* n blocks from block lba of unit (TD_READ64: the byte offset's high part in io_Actual); 0 = read */
static LONG BlkRead(LONG unit, ULONG lba, ULONG n, APTR buf)
{
    if (ioUnit != unit)
    {
        BlkClose();
        if (!ioPort && !(ioPort = CreateMsgPort()))
            return -1;
        if (!ioReq && !(ioReq = (struct IOStdReq *)CreateIORequest(ioPort,sizeof(struct IOStdReq))))
            return -1;
        if (OpenDevice((STRPTR)devName,unit,(struct IORequest *)ioReq,0))
            return -1;
        ioUnit = unit;
    }
    ioReq->io_Command = 24;                 /* TD_READ64 */
    ioReq->io_Data    = buf;
    ioReq->io_Length  = n << 9;
    ioReq->io_Offset  = lba << 9;
    ioReq->io_Actual  = lba >> 23;
    return DoIO((struct IORequest *)ioReq);
}

static int HcRead(void *ctx, unsigned int lba, void *buf)
{
    return BlkRead((LONG)ctx,lba,1,buf) != 0;
}

/* ---------------- the file and its runs ---------------- */
struct Runs
{
    ULONG *r_Runs;                          /* pairs: first block of the file, block on the drive */
    ULONG  r_Count, r_Max, r_Blocks, r_Start, r_Last;
    BOOL   r_Failed;
};

/* the boot partition of kind (AmigaDOS: FFS, OFS data blocks carry headers), found anew by the
 * extension (cart/floppy/adffile.c): its macscsi.device unit and first block */
static BOOL BootPart(LONG kind, int *unit, unsigned int *start)
{
const struct fdf_parts *p = bmc->fdf_parts;
BOOL                    ok;

    if (kind == DRV_HFS)
    {
        ok     = (BOOL)(bmc->fdf_hfs_part() != 0);
        *unit  = p->hfs_id;
        *start = p->hfs_start;
    }
    else
    {
        ok     = (BOOL)(bmc->fdf_ffs_part() && (p->ffs_dostype & 1));
        *unit  = p->ffs_id;
        *start = p->ffs_start;
    }
    bmc->fdf_done();
    return ok;
}

/* the file's next block is block blk of the partition; one that follows the block before it extends
 * the run; 0 = done */
static int RunBlock(unsigned int blk, struct Runs *r)
{
ULONG *n, phys = r->r_Start + blk, i = r->r_Blocks++;

    if (r->r_Count && phys == r->r_Last + 1)
    {
        r->r_Last = phys;
        return 0;
    }
    if (r->r_Count + 2 > r->r_Max)          /* room for this run and the end pair */
    {
        if (!(n = AllocMem(r->r_Max * 16,MEMF_PUBLIC)))
        {
            r->r_Failed = TRUE;
            return 1;
        }
        CopyMem(r->r_Runs,n,r->r_Count * 8);
        FreeMem(r->r_Runs,r->r_Max * 8);
        r->r_Runs = n;
        r->r_Max *= 2;
    }
    r->r_Runs[2 * r->r_Count]     = i;
    r->r_Runs[2 * r->r_Count + 1] = phys;
    r->r_Count++;
    r->r_Last = phys;
    return 0;
}

/* the runs of the AmigaDOS file with header block key (FFS; b: one block): the data block tables of the
 * header and its extension blocks, longs 77 down, high_seq (long 2) of them, the next one in long 126 */
static BOOL FfsRuns(LONG unit, ULONG key, ULONG *b, struct Runs *r)
{
ULONG k;

    for (; key; key = b[126])
    {
        if (BlkRead(unit,r->r_Start + key,1,b) || b[2] > 72)
            return FALSE;
        for (k = 0; k < b[2]; k++)
            if (RunBlock(b[77 - k],r))
                return FALSE;
    }
    return TRUE;
}

/* the runs of an HFS file's data fork: one per extent (the three of its catalog record, then those of
 * the extents overflow file); FALSE = an extent not found, or no memory (r_Failed) */
static BOOL HfsRuns(struct hcat *hc, unsigned int fid, const unsigned short *ext3, ULONG size, struct Runs *r)
{
unsigned int ext[6], per = hc->ab >> 9, a = 0, blk, left, k;
ULONG        total = (size + 511) >> 9, n;

    for (k = 0; k < 6; k++)
        ext[k] = ext3[k];
    while (r->r_Blocks < total)
    {
        if (hcat_fork(hc,fid,ext,a,&blk,&left) || !left)
            return FALSE;
        n = left * per;
        if (n > total - r->r_Blocks)
            n = total - r->r_Blocks;
        if (RunBlock(hc->abst + blk * per,r))
            return FALSE;
        r->r_Blocks += n - 1;               /* the extent's other blocks follow the first */
        r->r_Last   += n - 1;
        a += left;
    }
    return TRUE;
}

static UBYTE Upper(UBYTE c)
{
    return (UBYTE)(c >= 'a' && c <= 'z' ? c - 32 : c);
}

static BOOL NameIs(const char *a, const UBYTE *b, ULONG n)     /* a = the n bytes at b, ASCII case folded */
{
ULONG i;

    for (i = 0; i < n; i++)
        if (!a[i] || Upper((UBYTE)a[i]) != Upper(b[i]))
            return FALSE;
    return (BOOL)!a[n];
}

/* the image file of slot h: found again on its partition, its runs made; the macscsi.device unit on
 * them, or -1 and *why */
static LONG Attach(const struct drv_hdf *h, ULONG *blocks, const char **why)
{
struct fdfile f;
struct Runs   r;
struct hcat  *hc;
ULONG        *b, *final;
int           unit = -1;
unsigned int  start = 0, fid = 0;
LONG          u = -1;
BOOL          ok;

    memset(&f,0,sizeof(f));
    f.kind = h->kind;
    *why = h->kind == DRV_HFS ? "no HFS partition on the boot disk" : "no FFS boot partition";
    if (!BootPart(h->kind,&unit,&start))
        return -1;
    *why = "no memory";
    if (!(b = AllocMem(512 + sizeof(*hc),MEMF_PUBLIC)))
        return -1;
    hc = (struct hcat *)(b + 128);
    *why = "file not found";
    if (h->kind == DRV_HFS)
    {
        hc->rd = HcRead; hc->ctx = (void *)unit; hc->start = start;
        if (hcat_open(hc) || hcat_file(hc,h->key,h->name,f.ext,&f.size,&fid))
            unit = -1;
        f.key = h->key;
    }
    else
    {
        /* file header block (AmigaDOS): type T_SHORT 2, own key, name at +432, size +324, secondary type ST_FILE -3 */
        if (BlkRead(unit,start + h->key,1,b) || b[0] != 2 || b[1] != h->key || b[127] != (ULONG)-3 ||
            !NameIs(h->name,(UBYTE *)b + 433,((UBYTE *)b)[432]))
            unit = -1;
        f.key  = h->key;
        f.size = b[81];
    }
    memset(&r,0,sizeof(r));
    r.r_Max   = RUNS_FIRST;
    r.r_Start = start;
    if (unit < 0 || !(r.r_Runs = AllocMem(r.r_Max * 8,MEMF_PUBLIC)))
    {
        if (unit >= 0)
            *why = "no memory";
        FreeMem(b,512 + sizeof(*hc));
        return -1;
    }
    *why = "no memory";
    if (h->kind == DRV_HFS)
        ok = HfsRuns(hc,fid,f.ext,f.size,&r);
    else
        ok = FfsRuns(unit,h->key,b,&r);
    FreeMem(b,512 + sizeof(*hc));
    if (!ok || r.r_Failed || !r.r_Blocks)
    {
        if (!r.r_Failed)
            *why = "block list not read";
    }
    else if (final = AllocMem((r.r_Count + 1) * 8,MEMF_PUBLIC))
    {
        if (r.r_Blocks > f.size >> 9)       /* whole blocks of the file only */
            r.r_Blocks = f.size >> 9;
        CopyMem(r.r_Runs,final,r.r_Count * 8);
        final[2 * r.r_Count]     = r.r_Blocks;
        final[2 * r.r_Count + 1] = 0;
        *why = "no free unit";
        if ((u = bmc->file_unit(unit,final,r.r_Count,r.r_Blocks,(h->flags & DRVF_WPROT) != 0)) < 0)
            FreeMem(final,(r.r_Count + 1) * 8);
        else
            LOGF("[hdf] %s%s%s%s: unit %ld, %ld blocks in %ld run%s on unit %ld\n",(ULONG)(h->kind == DRV_HFS ? "Mac:" : ""),
                 (ULONG)h->dir,(ULONG)(h->dir[0] ? "/" : ""),(ULONG)h->name,u,r.r_Blocks,r.r_Count,(ULONG)(r.r_Count == 1 ? "" : "s"),(LONG)unit);
        *blocks = r.r_Blocks;
    }
    FreeMem(r.r_Runs,r.r_Max * 8);
    return u;
}

/* ---------------- device nodes ---------------- */
static BOOL NameUsed(const char *name)
{
struct BootNode *bn;

    for (bn = (struct BootNode *)ExpansionBase->MountList.lh_Head; bn->bn_Node.ln_Succ; bn = (struct BootNode *)bn->bn_Node.ln_Succ)
    {
        struct DeviceNode *dn = bn->bn_DeviceNode;
        UBYTE *bs = dn ? (UBYTE *)BADDR(dn->dn_Name) : NULL;
        if (bs && NameIs(name,bs + 1,bs[0] && !bs[bs[0]] ? bs[0] - 1 : bs[0]))    /* MakeDosNode counts the NUL */
            return TRUE;
    }
    return FALSE;
}

/* name made unique on the mount list: a trailing number counted up, or 1 appended (30 characters) */
static VOID FreeName(char *name)
{
ULONG n = strlen(name), d, v, tries;

    for (tries = 0; tries < 100 && NameUsed(name); tries++)
    {
        for (d = n; d > 0 && name[d - 1] >= '0' && name[d - 1] <= '9'; d--) ;
        for (v = 0, n = d; name[n]; n++)
            v = v * 10 + (name[n] - '0');
        if (d > 26)
            d = 26;
        sprintf(name + d,"%ld",v + 1);
        n = strlen(name);
    }
}

/* MakeDosNode with the environment env (de_TableSize, then that many longs); boot priority pri with a
 * ConfigDev whose DiagArea's BootPoint starts dos.library, or -128 (mounted, not bootable) */
static struct DeviceNode *AddNode(const char *name, LONG unit, ULONG flags, const ULONG *env, LONG pri,
                                  const struct FileSysEntry *fse)
{
ULONG              pkt[4 + 21], i, n = env[DE_TABLESIZE] > 20 ? 20 : env[DE_TABLESIZE];
struct DeviceNode *dn;

    pkt[0] = (ULONG)name; pkt[1] = (ULONG)devName; pkt[2] = unit; pkt[3] = flags;
    for (i = 0; i <= n; i++)
        pkt[4 + i] = env[i];
    pkt[4] = n;
    if (!(dn = (struct DeviceNode *)MakeDosNode(pkt)))
        return NULL;
    if (fse)                                /* fse_PatchFlags bit n: DeviceNode long n from dn_Type on */
    {
        const ULONG *from = &fse->fse_Type;
        ULONG       *to = &dn->dn_Type, pf = fse->fse_PatchFlags;
        for (i = 0; i < 9; i++)
            if (pf & (1 << i))
                to[i] = from[i];
    }
    if (pri != -128 && !bootCD && (bootCD = AllocConfigDev()))
    {
        bootCD->cd_Rom.er_Type       = ERTF_DIAGVALID;
        *(ULONG *)&bootCD->cd_Rom.er_Reserved0c = (ULONG)bmc->diag_area;     /* the four reserved bytes: the DiagArea's address */
    }
    if (pri != -128 && bootCD)
        AddBootNode(pri,ADNF_STARTPROC,dn,bootCD);
    else
        AddBootNode(-128,ADNF_STARTPROC,dn,NULL);
    return dn;
}

/* ---------------- filesystems of a Rigid Disk Block ---------------- */
static BOOL SumOK(const ULONG *b)           /* a hard block: its longs sum to 0 */
{
ULONG i, s = 0, n = b[1];

    if (n < 5 || n > 128)
        return FALSE;
    for (i = 0; i < n; i++)
        s += b[i];
    return (BOOL)!s;
}

/* A load file in memory (dos/doshunks.h) into a segment list: HUNK_HEADER without resident libraries;
 * HUNK_CODE, HUNK_DATA, HUNK_BSS; HUNK_RELOC32, HUNK_RELOC32SHORT and HUNK_DREL32 (the short form in a
 * load file, as dos.library reads it from V37); HUNK_SYMBOL and HUNK_DEBUG skipped. Each segment: its
 * byte length, the BPTR to the next, the hunk. Returns the BPTR of the first segment, or 0. */
static BPTR SegLoad(const ULONG *p, const ULONG *end)
{
ULONG  first, last, n, i, k, t, *seg[32], size[32], cur = 0;
BPTR   list = 0;
BOOL   ok = FALSE;

    if (p + 5 > end || p[0] != HUNK_HEADER || p[1])
        return 0;
    first = p[3]; last = p[4];
    n = last - first + 1;
    if (first || n < 1 || n > 32 || p + 5 + n > end)
        return 0;
    p += 5;
    for (i = 0; i < n; i++)
        seg[i] = NULL;
    for (i = 0; i < n; i++)
    {
        ULONG flags = MEMF_PUBLIC | MEMF_CLEAR | ((p[i] & 0x40000000) ? MEMF_CHIP : 0);
        if ((p[i] & 0xC0000000) == 0xC0000000)
            goto done;                      /* an attribute long follows: no filesystem has one */
        size[i] = (p[i] & 0x3FFFFFFF) * 4 + 8;
        if (!(seg[i] = AllocMem(size[i],flags)))
            goto done;
        seg[i][0] = size[i];
    }
    for (i = 0; i + 1 < n; i++)
        seg[i][1] = MKBADDR(&seg[i + 1][1]);
    p += n;
    while (p < end && cur < n)
    {
        t = *p++ & 0x3FFFFFFF;
        switch (t)
        {
            case HUNK_CODE:
            case HUNK_DATA:  k = *p++ & 0x3FFFFFFF;
                             if (p + k > end || k * 4 + 8 > size[cur])
                                 goto done;
                             CopyMem((APTR)p,&seg[cur][2],k * 4);
                             p += k;
                             break;

            case HUNK_BSS:   p++;
                             break;

            case HUNK_RELOC32:
                             while (p < end && (k = *p++))
                             {
                                 if (p + 1 + k > end || *p >= n)
                                     goto done;
                                 t = *p++;
                                 for (i = 0; i < k; i++, p++)
                                     if (*p + 12 <= size[cur])
                                         *(ULONG *)((UBYTE *)&seg[cur][2] + *p) += (ULONG)&seg[t][2];
                             }
                             break;

            case HUNK_RELOC32SHORT:
            case HUNK_DREL32:
                             {
                                 const UWORD *w = (const UWORD *)p;
                                 while ((const ULONG *)(w + 2) <= end && (k = *w++))
                                 {
                                     t = *w++;
                                     if ((const ULONG *)(w + k) > end || t >= n)
                                         goto done;
                                     for (i = 0; i < k; i++, w++)
                                         if (*w + 12 <= size[cur])
                                             *(ULONG *)((UBYTE *)&seg[cur][2] + *w) += (ULONG)&seg[t][2];
                                 }
                                 p = (const ULONG *)(((ULONG)w + 3) & ~3);
                             }
                             break;

            case HUNK_SYMBOL:
                             while (p < end && (k = *p++ & 0xFFFFFF))
                                 p += k + 1;
                             break;

            case HUNK_DEBUG: k = *p++;
                             p += k;
                             break;

            case HUNK_END:   cur++;
                             break;

            default:         goto done;
        }
    }
    ok = cur == n || (cur + 1 == n && p >= end);     /* the last HUNK_END may be missing */
done:
    if (!ok)
    {
        for (i = 0; i < n; i++)
            if (seg[i])
                FreeMem(seg[i],size[i]);
        return 0;
    }
    CacheClearU();
    return MKBADDR(&seg[0][1]);
}

/* the filesystem for DosType dt of the image on unit: the FileSystem.resource entry, after loading the
 * image's own when it is the only one or the newer one (FileSysHeaderBlock chain from block fshd) */
static struct FileSysEntry *FileSys(LONG unit, ULONG fshd, ULONG dt, ULONG *b)
{
struct FileSysResource *fsr = OpenResource(FSRNAME);
struct FileSysEntry    *fse, *best = NULL;
ULONG                   guard, lseg, count, *data, pos, hdr[12], i;

    if (!fsr)
        return NULL;
    Forbid();
    for (fse = (struct FileSysEntry *)fsr->fsr_FileSysEntries.lh_Head; fse->fse_Node.ln_Succ; fse = (struct FileSysEntry *)fse->fse_Node.ln_Succ)
        if (fse->fse_DosType == dt && (!best || fse->fse_Version > best->fse_Version))
            best = fse;
    Permit();
    for (guard = 0; fshd != 0xFFFFFFFF && guard < 16; guard++, fshd = b[4])
    {
        if (BlkRead(unit,fshd,1,b) || b[0] != IDNAME_FILESYSHEADER || !SumOK(b))
            break;
        if (b[8] != dt || (best && b[9] <= best->fse_Version))
            continue;
        for (i = 0; i < 12; i++)                /* fhb_DosType .. fhb_GlobalVec = fse_DosType .. fse_GlobalVec */
            hdr[i] = b[8 + i];
        for (count = 0, lseg = hdr[10]; lseg != 0xFFFFFFFF && count < 4096; count++, lseg = b[4])
            if (BlkRead(unit,lseg,1,b) || b[0] != IDNAME_LOADSEG || !SumOK(b))
                break;
        if (lseg != 0xFFFFFFFF || !count || !(data = AllocMem(count * 123 * 4,MEMF_PUBLIC)))
            break;
        for (pos = 0, lseg = hdr[10]; lseg != 0xFFFFFFFF; lseg = b[4])
        {
            if (BlkRead(unit,lseg,1,b))
                break;
            CopyMem(&b[5],&data[pos],(b[1] - 5) * 4);
            pos += b[1] - 5;
        }
        hdr[10] = lseg == 0xFFFFFFFF ? SegLoad(data,data + pos) : 0;
        FreeMem(data,count * 123 * 4);
        if (hdr[10] && (fse = AllocMem(sizeof(*fse) + sizeof(devName),MEMF_PUBLIC | MEMF_CLEAR)))
        {
            CopyMem(hdr,&fse->fse_DosType,sizeof(hdr));
            CopyMem((APTR)devName,fse + 1,sizeof(devName));      /* the entry outlives this module */
            fse->fse_Node.ln_Name = (char *)(fse + 1);
            Forbid();
            AddHead(&fsr->fsr_FileSysEntries,&fse->fse_Node);
            Permit();
            best = fse;
            LOGF("[hdf] filesystem %08lx version %ld.%ld from the image, %ld bytes\n",dt,hdr[1] >> 16,hdr[1] & 0xFFFF,pos * 4);
        }
        else
            LOGF("[hdf] Not loaded: filesystem %08lx of the image\n",dt);
        break;
    }
    return best;
}

/* the partitions of the Rigid Disk Block in b (devices/hardblocks.h); boot: DRV_BOOTPRI for the first
 * bootable one. Returns the number mounted. */
static ULONG MountRDB(LONG unit, ULONG *b, BOOL boot, ULONG slot)
{
ULONG  part = b[7], fshd = b[8], guard, n = 0, env[21], i, flags, pflags;
char   name[32];

    for (guard = 0; part != 0xFFFFFFFF && guard < 32; guard++)
    {
        const struct FileSysEntry *fse;
        UBYTE *bs;
        LONG   pri;
        ULONG  dt;

        if (BlkRead(unit,part,1,b) || b[0] != IDNAME_PARTITION || !SumOK(b))
            break;
        part   = b[4];
        pflags = b[5];
        flags  = b[8];
        bs     = (UBYTE *)b + 36;
        for (i = 0; i < bs[0] && i < 30; i++)
            name[i] = bs[1 + i];
        name[i] = 0;
        for (i = 0; i < 21; i++)
            env[i] = b[32 + i];
        if (env[DE_TABLESIZE] > 20)
            env[DE_TABLESIZE] = 20;
        if ((pflags & PBFF_NOMOUNT) || env[DE_TABLESIZE] < DE_DOSTYPE || !name[0])
            continue;
        dt  = env[DE_DOSTYPE];
        fse = FileSys(unit,fshd,dt,b);
        if (!fse && (dt >> 8) != 0x444F53)      /* 'DOS': the ROM filesystem */
        {
            LOGF("[hdf] Not mounted: %s (no filesystem for DosType %08lx)\n",(ULONG)name,dt);
            continue;
        }
        pri = (pflags & PBFF_BOOTABLE) && (BYTE)env[DE_BOOTPRI] != -128 ? -11 - (LONG)slot : -128;
        if (pri != -128 && boot)
        {
            pri  = DRV_BOOTPRI;
            boot = FALSE;
        }
        env[DE_BOOTPRI] = pri;
        FreeName(name);
        if (AddNode(name,unit,flags,env,pri,fse))
        {
            n++;
            LOGF("[hdf] %s: unit %ld, cylinders %ld-%ld, DosType %08lx, boot priority %ld\n",(ULONG)name,unit,
                 env[DE_LOWCYL],env[DE_UPPERCYL],dt,pri);
        }
    }
    return n;
}

/* an image that is one AmigaDOS partition: cylinders of a power of two blocks that divides the block
 * count, tracks of up to 32 blocks (as cart/scsi.c mount_part1) */
static ULONG MountPart(LONG unit, ULONG blocks, ULONG dt, BOOL boot, ULONG slot)
{
ULONG env[21], cyl = 2048, bpt, i;
LONG  pri = boot ? DRV_BOOTPRI : -11 - (LONG)slot;
char  name[32];

    while (cyl > 1 && (blocks % cyl))
        cyl >>= 1;
    bpt = cyl > 32 ? 32 : cyl;
    for (i = 0; i < 21; i++)
        env[i] = 0;
    env[DE_TABLESIZE]    = DE_DOSTYPE;
    env[DE_SIZEBLOCK]    = 128;
    env[DE_NUMHEADS]     = cyl / bpt;
    env[DE_SECSPERBLK]   = 1;
    env[DE_BLKSPERTRACK] = bpt;
    env[DE_RESERVEDBLKS] = 2;
    env[DE_UPPERCYL]     = blocks / cyl - 1;
    env[DE_NUMBUFFERS]   = 30;
    env[DE_MEMBUFTYPE]   = MEMF_PUBLIC;
    env[DE_MAXTRANSFER]  = 0x00FE00;
    env[DE_MASK]         = 0x7FFFFFFE;
    env[DE_BOOTPRI]      = pri;
    env[DE_DOSTYPE]      = dt;
    strcpy(name,"DH0");
    FreeName(name);
    if (!AddNode(name,unit,0,env,pri,NULL))
        return 0;
    LOGF("[hdf] %s: unit %ld, %ld blocks, DosType %08lx, boot priority %ld\n",(ULONG)name,unit,blocks,dt,pri);
    return 1;
}

static VOID Image(const struct drv_hdf *h, ULONG slot)
{
const char *why = "";
ULONG       blocks = 0, *b, i, n = 0;
LONG        unit;

    if ((unit = Attach(h,&blocks,&why)) < 0)
    {
        LOGF("[hdf] Not attached: %s (%s)\n",(ULONG)h->name,(ULONG)why);
        return;
    }
    if (!(b = AllocMem(512,MEMF_PUBLIC)))
        return;
    if (!BlkRead(unit,0,1,b))
    {
        if ((b[0] >> 8) == 0x444F53)            /* 'DOS' */
            n = MountPart(unit,blocks,b[0],(h->flags & DRVF_BOOT) != 0,slot);
        else
        {
            for (i = 0; i < RDB_LOCATION_LIMIT; i++)
                if (!BlkRead(unit,i,1,b) && b[0] == IDNAME_RIGIDDISK && SumOK(b))
                    break;
            if (i < RDB_LOCATION_LIMIT && b[4] == 512)
                n = MountRDB(unit,b,(h->flags & DRVF_BOOT) != 0,slot);
        }
    }
    if (!n)
        LOGF("[hdf] Not mounted: %s (no AmigaDOS partition, no Rigid Disk Block with one)\n",(ULONG)h->name);
    FreeMem(b,512);
}

/* The Mac's HFS boot partition (first block start of the disk at SCSI ID disk) as a device node MACn on
 * the filesystem handler for Mac volumes (macfs/; module BMOD_MACFS of the boot disk, whose hunk is the
 * handler's segment), mounted by DOS when it is first used; the mount entry of cdfs/install.py --write
 * (Control "HFSFIRST WRITE": the system writes to its folder). macscsi.device shows each Mac volume as a
 * unit 8-15, a view of its disk whose block 1 is a partition map entry for that volume (cart/scsi.c;
 * Inside Macintosh: Devices, pmSig 'PM' +0, pmPyPartStart +8): the unit whose entry starts at start and
 * whose master directory block is the partition's. dev: the node's name with ":" (8 bytes). */
static BOOL MacNode(LONG disk, ULONG start, char *dev, const char **why)
{
static const char    control[] = "HFSFIRST WRITE";
struct FileSysEntry  fse;
ULONG               *b, *seg, size = 0, env[21], i;
UBYTE               *ctl;
LONG                 u;
char                 name[32];

    *why = "no memory";
    if (!(b = AllocMem(1024,MEMF_PUBLIC)))
        return FALSE;
    *why = "no macscsi.device unit of the Mac volume";
    for (u = 8; u < 16; u++)
        if (!BlkRead(u,1,1,b) && (b[0] >> 16) == 0x504D && b[2] == start &&
            !BlkRead(u,start + 2,1,b) && !BlkRead(disk,start + 2,1,b + 128))
        {
            for (i = 0; i < 128 && b[i] == b[128 + i]; i++) ;
            if (i == 128)
                break;
        }
    FreeMem(b,1024);
    if (u == 16)
        return FALSE;
    *why = "no memory";
    if (!(ctl = AllocMem(sizeof(control),MEMF_PUBLIC)))     /* the BSTR of de_Control stays with the node */
        return FALSE;
    ctl[0] = sizeof(control) - 1;
    CopyMem((APTR)control,ctl + 1,sizeof(control) - 1);
    *why = "";
    if (!(seg = bmc->mod_load(BMOD_MACFS,&size,why)))
    {
        FreeMem(ctl,sizeof(control));
        return FALSE;
    }
    for (i = 0; i < 21; i++)
        env[i] = 0;
    env[DE_TABLESIZE]    = DE_CONTROL;
    env[DE_SIZEBLOCK]    = 128;
    env[DE_NUMHEADS]     = 1;
    env[DE_SECSPERBLK]   = 1;
    env[DE_BLKSPERTRACK] = 1;
    env[DE_NUMBUFFERS]   = 5;
    env[DE_MAXTRANSFER]  = 0x00FE00;
    env[DE_MASK]         = 0x7FFFFFFE;
    env[DE_BOOTPRI]      = (ULONG)-128;
    env[DE_DOSTYPE]      = 0x4D414300;      /* 'MAC\0' */
    env[DE_CONTROL]      = MKBADDR(ctl);
    memset(&fse,0,sizeof(fse));
    fse.fse_PatchFlags = 0x1B0;             /* stack size, priority, segment list, global vector */
    fse.fse_StackSize  = 8192;
    fse.fse_Priority   = 5;
    fse.fse_SegList    = MKBADDR(seg);
    fse.fse_GlobalVec  = -1;
    sprintf(name,"MAC%ld",u - 8);
    FreeName(name);
    *why = "no device node";
    if (!AddNode(name,u,0,env,-128,&fse))
        return FALSE;
    LOGF("[hdf] %s: unit %ld, the Mac volume at block %ld, filesystem handler of %ld bytes from the boot disk\n",(ULONG)name,u,start,size);
    sprintf(dev,"%s:",(ULONG)name);
    return TRUE;
}

/* The system folder of the record: a device node FD0 on the folder filesystem (folderfs/handler.c; module
 * BMOD_FOLDER of the boot disk, whose hunk is the handler's segment: its first long is the link to the
 * next segment), with the folder's DOS path in the environment's de_Control. The path names the boot
 * partition by its device name (the Mac's HFS partition: the node MacNode makes), so DOS mounts that
 * partition when the handler first asks for the folder. Boot priority DRV_SYSPRI: the folder is the boot
 * volume. */
static VOID Folder(const struct drv_rec *r)
{
struct FileSysEntry  fse;
const char          *why = "", *dev;
ULONG               *seg, size = 0, env[21], i, n;
UBYTE               *ctl;
char                 name[32], mac[40];
int                  unit = -1;
unsigned int         start;

    if ((r->sys_kind != DRV_FFS && r->sys_kind != DRV_HFS) || !BootPart(r->sys_kind,&unit,&start))
    {
        LOGF("[hdf] Not started: system folder %s (%s)\n",(ULONG)r->sys_path,
             (ULONG)(r->sys_kind == DRV_HFS ? "no HFS partition on the boot disk" : "no boot partition"));
        return;
    }
    dev = bmc->fdf_parts->ffs_dev;          /* "DH0:": the boot partition's name, as BootPart found it (the
                                             * call table's fdf_volume gives "" since version 5) */
    if (r->sys_kind == DRV_HFS)
    {
        if (!MacNode(unit,start,mac,&why))
        {
            LOGF("[hdf] Not started: system folder Mac:%s (filesystem handler for Mac volumes: %s)\n",(ULONG)r->sys_path,(ULONG)why);
            return;
        }
        dev = mac;                          /* "MAC0:" */
    }
    n   = strlen(dev) + strlen(r->sys_path);
    if (!(ctl = AllocMem(n + 2,MEMF_PUBLIC)))
        return;
    sprintf(ctl + 1,"%s%s",(ULONG)dev,(ULONG)r->sys_path);
    ctl[0] = (UBYTE)n;
    if (!(seg = bmc->mod_load(BMOD_FOLDER,&size,&why)))
    {
        LOGF("[hdf] Not started: system folder %s (folder filesystem: %s)\n",(ULONG)r->sys_path,(ULONG)why);
        FreeMem(ctl,n + 2);
        return;
    }
    for (i = 0; i < 21; i++)
        env[i] = 0;
    env[DE_TABLESIZE]    = DE_CONTROL;
    env[DE_SIZEBLOCK]    = 128;
    env[DE_NUMHEADS]     = 1;
    env[DE_SECSPERBLK]   = 1;
    env[DE_BLKSPERTRACK] = 1;
    env[DE_NUMBUFFERS]   = 1;
    env[DE_MEMBUFTYPE]   = MEMF_PUBLIC;
    env[DE_MAXTRANSFER]  = 0x00FE00;
    env[DE_MASK]         = 0x7FFFFFFE;
    env[DE_BOOTPRI]      = DRV_SYSPRI;
    env[DE_DOSTYPE]      = 0x464F4C44;      /* 'FOLD' */
    env[DE_CONTROL]      = MKBADDR(ctl);
    memset(&fse,0,sizeof(fse));
    fse.fse_PatchFlags = 0x1B0;             /* stack size, priority, segment list, global vector */
    fse.fse_StackSize  = 16384;
    fse.fse_Priority   = 10;
    fse.fse_SegList    = MKBADDR(seg);
    fse.fse_GlobalVec  = -1;
    strcpy(name,"FD0");
    FreeName(name);
    if (AddNode(name,0,0,env,DRV_SYSPRI,&fse))
        LOGF("[hdf] %s: system folder %s, boot priority %ld\n",(ULONG)name,(ULONG)(ctl + 1),(LONG)DRV_SYSPRI);
}

/* A CD32 disc in the first CD-ROM drive (macscsi.device unit 7): the boot node CD0, the name the CD32 gives it, so that dos.library
 * runs the disc's own S:Startup-Sequence. Its handler is the filesystem handler of the boot disk, which holds ISO 9660 and
 * a resident that puts what the CD32 has in its ROM beside the disc once DOS is up (macfs/cdboot.c). The disc is known as the CD32's cdfs
 * knows it (3.1 source, cdgs/src/cdfs/iso.c 225-275): the primary volume descriptor in sector 16 has the option 'TM' in
 * its application use (words: code, size, then the data), with the sector of the trademark file. Its name plays no part. */
static VOID CdDisc(VOID)
{
static const char    control[] = "\005LOWER";
struct FileSysEntry  fse;
const char          *why = "no memory";
UWORD               *b, *op, *tag = NULL;
ULONG               *seg, *res, size = 0, env[21], i, tm = 0;
UBYTE               *ctl;

    if (!(b = AllocMem(2048,MEMF_PUBLIC)))
        return;
    if (!BlkRead(7,64,4,b) && b[0] == 0x0143 && b[1] == 0x4430 && b[2] == 0x3031)               /* type 1, "CD001" */
        for (op = b + 442; op < b + 697 && op[0] && !(op[1] & 1) && !tm; op += 2 + op[1] / 2)   /* from byte 884 */
            if (op[0] == 0x544D && op[1] >= 8)
                tm = *(ULONG *)(op + 4);
    FreeMem(b,2048);
    if (!tm)
        return;
    if (!(ctl = AllocMem(sizeof(control),MEMF_PUBLIC)) || !(res = AllocMem(8,MEMF_PUBLIC)))      /* both stay with the node */
        goto no;
    CopyMem((APTR)control,ctl,sizeof(control));
    if (!(seg = bmc->mod_load(BMOD_MACFS,&size,&why)))
        goto no;
    for (i = 0; i < 21; i++)
        env[i] = 0;
    env[DE_TABLESIZE]    = DE_CONTROL;
    env[DE_SIZEBLOCK]    = 128;
    env[DE_NUMHEADS]     = 1;
    env[DE_SECSPERBLK]   = 1;
    env[DE_BLKSPERTRACK] = 1;
    env[DE_NUMBUFFERS]   = 5;
    env[DE_MAXTRANSFER]  = 0x00FE00;
    env[DE_MASK]         = 0x7FFFFFFE;
    env[DE_BOOTPRI]      = DRV_CDPRI;
    env[DE_DOSTYPE]      = 0x4D414300;      /* 'MAC\0' */
    env[DE_CONTROL]      = MKBADDR(ctl);
    memset(&fse,0,sizeof(fse));
    fse.fse_PatchFlags = 0x1B0;             /* stack size, priority, segment list, global vector */
    fse.fse_StackSize  = 8192;
    fse.fse_Priority   = 5;
    fse.fse_SegList    = MKBADDR(seg);
    fse.fse_GlobalVec  = -1;
    why = "no device node";
    if (!AddNode("CD0",7,0,env,DRV_CDPRI,&fse))
        goto no;
    /* the handler's resident, behind its entry (macfs/cdboot.c), linked to the end of exec's list, so that it comes after ramlib
     * (priority -100, the last after DOS), which loads libraries from a disk (bit 31: exec InitCode, 3.1 source initializers.asm 661-699) */
    for (i = 0; i < 64 && !tag; i++)
        if (((UWORD *)seg)[i] == RTC_MATCHWORD && *(ULONG *)((UWORD *)seg + i + 1) == (ULONG)((UWORD *)seg + i))
            tag = (UWORD *)seg + i;
    if (tag)
    {
        ULONG *r = SysBase->ResModules;

        res[0] = (ULONG)tag;
        res[1] = 0;
        while (*r)
            r = (*r & 0x80000000) ? (ULONG *)(*r & 0x7FFFFFFF) : r + 1;
        *r = (ULONG)res | 0x80000000;
    }
    LOGF("[hdf] CD0: CD32 disc, boot priority %ld, filesystem handler of %ld bytes from the boot disk\n",(LONG)DRV_CDPRI,size);
    return;
no:
    LOGF("[hdf] Not started: CD32 disc (%s)\n",(ULONG)why);
}

/* the drives record: the handoff page's when valid, else the boot disk's (first cold start after a Mac
 * startup), else an empty one */
static VOID Record(VOID)
{
struct drv_rec *r = DRVREC;
ULONG          *t;

    if (drv_valid(r))
        return;
    if (t = AllocMem(1024,MEMF_PUBLIC))
    {
        if (!bmc->disk_io(0,HWINFO[23] - BMOD_TABLE,1,t) && t[0] == BMOD_MAGIC && t[BMOD_DRV] &&
            !bmc->disk_io(0,HWINFO[23] - DRV_BLOCK,1,t + 128) && drv_valid((struct drv_rec *)(t + 128)))
        {
            CopyMem(t + 128,r,512);
            FreeMem(t,1024);
            return;
        }
        FreeMem(t,1024);
    }
    memset(r,0,512);
    r->magic   = DRV_MAGIC;
    r->version = DRV_VERSION;
    r->sum     = drv_sum(r);
}

/* the Kickstart file of the record (kickfile/kickfile.c, a module of its own): started unless it runs already or did not
 * start before; then the message of the refusal, once. A mouse button held at the start keeps the Kickstart that runs,
 * so that the Early Startup Control opens whatever is chosen. The change does not return. Two marks against a Kickstart that does
 * not come up: DRVF_TRY of the saved record (kickfile.h kf_mark), and starts of the loaded one shortly after each other */
static VOID Kickstart(VOID)
{
struct kf_state *st = KFSTATE;
const char      *name = kf_choice(DRVREC), *why;
struct kf_req    rq;
int            (*kf)(const struct bm_calls *, struct kf_req *);
unsigned int     size;
int              known = st->magic == KF_MAGIC, back = 0;
unsigned int     r[6], now;
ULONG           *b;

    if (known && st->loaded[0])                 /* a file's Kickstart runs and has come as far as this */
    {
        if (b = AllocMem(512,MEMF_PUBLIC))
        {
            kf_mark(bmc,b,st->loaded,0);
            FreeMem(b,512);
        }
        r[0] = r[1] = r[2] = r[4] = r[5] = 0; r[3] = (ULONG)"battclock.resource";
        if (now = bmc->lvo_call((ULONG)SysBase,-498,r))             /* OpenResource */
            now = bmc->lvo_call(now,-12,r);                         /* ReadBattClock */
        st->tries = st->tries && (UWORD)((UWORD)now - st->time) < KF_QUICK ? st->tries + 1 : 1;
        st->time  = (UWORD)now;
        back      = st->tries >= KF_TRIES && kf_same(name,st->loaded);
    }
    else if (DRVREC->flags & DRVF_TRY)          /* the saved record as it was read at this Mac startup (Record) */
    {
        DRVREC->flags &= ~DRVF_TRY;
        DRVREC->sum = drv_sum(DRVREC);
        bmc->disk_io(1,HWINFO[23] - DRV_BLOCK,1,DRVREC);
        if (!known && name[0])
        {
            memset(st,0,sizeof(*st));
            st->magic = KF_MAGIC;
            strcpy(st->failed,name);
            strcpy(st->why,"did not come up at the last start");
            st->fail = 1;
            known = 1;
            LOGF("[kick] Not started: %s (%s)\n",(ULONG)name,(ULONG)st->why);
        }
    }
    if (back)
        ;
    else if (kf_same(name,known ? st->loaded : "") || (known && st->fail && st->shown && kf_same(name,st->failed)))
        return;
    if (!back && !(*(volatile UBYTE *)0xBFE001 & (1 << 6)))
        return;
    if (!(kf = (APTR)bmc->mod_load(BMOD_KICK,&size,&why)))
    {
        LOGF("[kick] Not loaded: module (%s)\n",(ULONG)why);
        return;
    }
    rq.name = name;
    if (back || !known || !st->fail || !kf_same(name,st->failed))
    {
        rq.op = back ? KF_BACK : KF_START;
        kf(bmc,&rq);
    }
    rq.op = KF_SHOW;
    kf(bmc,&rq);
    bmc->own_del((unsigned int)kf);
    FreeMem(kf,size);
}

/* the module's entry (bm_mod.ld puts .text.entry first); 0: the stub frees the module */
__attribute__((section(".text.entry"))) ULONG dv_main(const struct bm_calls *t)
{
ULONG i;
BOOL  cd;

    if (t->magic != BMC_MAGIC || t->version < BMC_VERSION)
        return 0;
    bmc     = t;
    SysBase = *(struct ExecBase **)4;
    if (HWINFO[0] != HW_MAGIC || !HWINFO[23])
        return 0;
    Record();
    Kickstart();
    /* a CD32 disc in the drive starts unless the record names the disk to start from; the handler needs exec's memory pools */
    cd = !(DRVREC->flags & DRVF_HARD) && !DRVREC->sys_kind && SysBase->LibNode.lib_Version >= 39;
    for (i = 0; i < DRV_HDF; i++)
        if (DRVREC->hdf[i].kind && (DRVREC->hdf[i].flags & DRVF_BOOT))
            cd = FALSE;
    if ((!cd && !drv_used(DRVREC)) || !(ExpansionBase = (struct ExpansionBase *)OpenLibrary("expansion.library",0)))
        return 0;
    if (cd)
        CdDisc();
    for (i = 0; i < DRV_HDF; i++)
        if (DRVREC->hdf[i].kind)
            Image(&DRVREC->hdf[i],i);
    if (DRVREC->sys_kind && DRVREC->sys_path[0])
        Folder(DRVREC);
    BlkClose();
    if (ioReq)
        DeleteIORequest((struct IORequest *)ioReq);
    if (ioPort)
        DeleteMsgPort(ioPort);
    CloseLibrary((struct Library *)ExpansionBase);
    return 0;
}
