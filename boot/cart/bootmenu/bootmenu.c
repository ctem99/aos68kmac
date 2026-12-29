/* aos68kmac: fork of the AmigaOS 3.1 Early Startup Control (v40_src/kickstart/bootmenu/bootmenu.c,
 * 40.x), built with GCC (bm_gcc.h, bm_lvo.h) as a module on the boot disk: the extension's resident
 * stub "bootmenu" (bm_stub.c, bm_tag.S: the name, priority -50 and RTF_COLDSTART of the ROM's module,
 * which cart/devices/romdev.c disables) loads it only when the mouse button is held or the menu left
 * its RomTag for this start, and calls bm_main with its call table (bm_calls.h). Unchanged: its
 * pages' entries and words, functions and the KickTag/ColdReboot mechanism. Changed: the left mouse
 * button alone opens it (the Mac has one button), the screen is 640 x 400, every page has the same
 * layout (docs/bootmenu.md "Layout"), the main page holds more buttons, and pages were added: Hardware Options (chip set, memory, Picasso96), Memory Options (reached from
 * Hardware Options: installed RAM and the fast RAM limit), Joystick Options (cart/adb.c joystick
 * layer: layer, layout, keys) and Serial Options (HWINFO[48]); see "aos68kmac additions". */


/* Define the symbol NO_DIAGNOSTIC to compile a version of this file that
 * doesn't include the "syscheck" code
 *
 * Define the symbol CDGS to compile a version of this file specifically
 * for the AmigaCD game system.
 *
 * Define the symbol TEST_VERSION to enable cleanup code, which helps when
 * debugging this puppy
 *
 * Memory allocations in bootmenu aren't checked for success. If they would
 * fail, you would not be able to do much with your computer...
 */

#ifdef MACHINE_A600
#define NO_DIAGNOSTIC
#endif

#ifdef MACHINE_CDGS
#define CDGS
#endif


/*****************************************************************************/

#include <exec/types.h>
#include <exec/libraries.h>
#include <exec/memory.h>
#include <exec/resident.h>
#include <exec/execbase.h>
#include <internal/librarytags.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <intuition/gadgetclass.h>
#include <libraries/gadtools.h>
#include <libraries/expansionbase.h>
#include <graphics/text.h>
#include <graphics/rastport.h>
#include <graphics/displayinfo.h>
#include <graphics/videocontrol.h>
#include <graphics/gfxbase.h>
#include <dos/dosextens.h>
#include <dos/filehandler.h>
#include <hardware/custom.h>
#include <hardware/dmabits.h>
#include "bm_gcc.h"
#include "../floppy/fdf.h"
#include "bm_calls.h"
#include "../../caps.h"
#include "../../autocfg.h"
#include "../../boards.h"
#include "../../drives.h"
#include "../../partunit.h"
#include "../../kickfile/kickfile.h"
#include "../../drives/hfscat.h"
#include "../../cd32/akiko.h"
typedef unsigned int u32;
#include "../../memmap.h"

/* the Kickstart extension's entries and data, through the stub's call table (bm_calls.h; also for
 * the cartridge sources built into this module, bm_cart.h) */
const struct bm_calls *bmc;
#define HWINFO                    (bmc->hwinfo)
#define BMC_HAS(f)                ((ULONG)&((struct bm_calls *)0)->f < bmc->size)
#define HWX                       ((volatile ULONG *)((ULONG)HWINFO + HWX_OFF))   /* $F7F900 (autocfg.h) */
#define AUTO_TEXT                 40      /* "Automatic (...)" label */
#define chip_set                  (*bmc->chip_set)
#define joy_on                    (*bmc->joy_on)
#define MEMINFO                   ((struct mem_info *)bmc->mem_info)
#define adb_from_amiga(r)         bmc->adb_from_amiga(r)
#define fd_menu_info(u, n, l)     bmc->fd_menu_info(u, n, l)
#define fd_menu_eject(u)          bmc->fd_menu_eject(u)
#define fd_menu_protect(u, w)     bmc->fd_menu_protect(u, w)
#define fd_load_scsi(u, i, w)     bmc->fd_load_scsi(u, i, w)
#define fd_scsi_images()          bmc->fd_scsi_images()
#ifdef RELEASE
#define puts_(s) ((void)(s))
#define dec_(v) ((void)(v))
#define LOGF(...) ((void)0)
#else
#define puts_(s)                  bmc->puts(s)
#define dec_(v)                   bmc->dec(v)
#define LOGF(...)                 do { char _l[80]; sprintf(_l,__VA_ARGS__); puts_(_l); } while (0)   /* a formatted log line */
#endif


/*****************************************************************************/


/* built into this module: cart/diagrun.c (fdf.h has the file search's, floppy/adfsearch.c) */
int diag_run(UBYTE *res);
#include "../../reportfile.h"
char *fault_make(unsigned int *n, unsigned int *lba);
int fault_save(char *text, unsigned int n, unsigned int lba);

/* The forgotten few */
ULONG ReadGayle(void);


/*****************************************************************************/


#define BOOLEAN UBYTE   /* byte boolean */


/*****************************************************************************/


/* for our magic config recovery stuff */
struct KickTag
{
    struct Resident *kt_TagAddr;
    APTR             kt_NextArray;
};


/*****************************************************************************/


/* One of these is allocated for every device found on expansion's MountList */
struct BMNode
{
    struct Node bn_Link;
    char        bn_Name[32];        /* where the name is stored  */
    char        bn_Info[65];        /* info string, for listview */
    BOOLEAN     bn_NeverEnable;     /* disabled on the RDB       */
};

/* make use of two otherwise wasted fields in the Node structure */
#define bn_Enabled     bn_Link.ln_Pri        /* enabled/disabled by user */
#define bn_TempEnabled bn_Link.ln_Type

/* offset from the start of the BMNode structure to the bn_Name field */
#define BNNAMEOFFSET 14


/*****************************************************************************/


/* values for BMConfig.bc_Mode */
#define BMMODE_NTSC 0
#define BMMODE_PAL  1

/* values for BMConfig.bc_Chip */
#define BMCHIP_A    0
#define BMCHIP_ECS  1
#define BMCHIP_BEST 2


/*****************************************************************************/


struct BMConfig
{
    UBYTE           bc_Pad[8];   /* 8 bytes that get trashed by a memory header */

    /* all the stuff needed for the magic "find myself after reboot" code */

    struct Resident bc_RomTag;
    struct KickTag  bc_KickTag;
    struct MemList  bc_KickMem;
    struct MemEntry bc_DevicesMem;

    /* the actual config info */

    struct MinList  bc_Devices;         /* list of BMNodes                    */
    struct BMNode  *bc_BootDevice;      /* device to boot from                */
    ULONG           bc_Mode;            /* requested display mode             */
    ULONG           bc_Chip;            /* requested chip rev                 */
    ULONG           bc_DisableCaches;   /* do we want to turn off the caches? */
    BOOLEAN         bc_StartupSequence; /* do we want the S-S ?               */
    BOOLEAN         bc_SysCheckNode;    /* this tag created by SysCheck       */
};

/* offset from the start of the BMConfig structure to the embedded ROMTag */
#define ROMTAGOFFSET 8


/*****************************************************************************/


#define AC_ORIGINAL 0
#define AC_HR_AGNUS 1
#define AC_ECS      2
#define AC_AA       3

struct GlobalData
{
    struct ExecBase      *gd_SysLib;
    struct ExpansionBase *gd_ExpansionLib;
    struct Library       *gd_GadToolsLib;
    struct Library       *gd_IntuitionLib;
    struct GfxBase       *gd_GfxLib;
    struct Library       *gd_UtilityLib;

    struct Screen        *gd_Screen;
    struct Window        *gd_Window;
    APTR                  gd_VisualInfo;
    struct Gadget        *gd_Gadgets;
    struct Gadget        *gd_LastAdded;
    struct NewGadget     *gd_NewGadget;

    struct Gadget        *gd_DisplayTypeGad;
    struct Gadget        *gd_ChipTypeGad;
    struct Gadget        *gd_StartupGad;
    struct Gadget        *gd_DevicesGad;
    struct Gadget        *gd_DisableCaches;

    STRPTR                gd_ChipTypes[4];
    STRPTR                gd_DisplayTypes[3];

    BOOL                  gd_NTSC;
    UBYTE                 gd_AvailChips;

    struct BMConfig      *gd_Config;
    struct MinList        gd_BootDevices;     /* list of Nodes           */
    struct Node          *gd_BootDev;         /* currently selected node */
};


/*****************************************************************************/


#define ASM
#define REG(x)

#define SysBase       gd->gd_SysLib
#define IntuitionBase gd->gd_IntuitionLib
#define GfxBase       gd->gd_GfxLib
#define GadToolsBase  gd->gd_GadToolsLib
#define ExpansionBase gd->gd_ExpansionLib
#define UtilityBase   gd->gd_UtilityLib
#define screen        gd->gd_Screen
#define window        gd->gd_Window
#define visualInfo    gd->gd_VisualInfo
#define gadgets       gd->gd_Gadgets


#define MONITOR_PART(id)	((id) & MONITOR_ID_MASK)
#define MODE_PART(id)           ((id) & ~(MONITOR_ID_MASK))

#define custom (*(struct Custom *)0x00DFF000)


/*****************************************************************************/


static const struct TextAttr topazAttr =
{
    "topaz.font",
     8,
     FS_NORMAL,
     FPF_ROMFONT
};


/*****************************************************************************/


static BOOL joyPage;        /* aos68kmac: the Joystick Options page is up (raw keys assign keys) */
static UWORD ghostN;        /* aos68kmac: entries ghosted on this page (GhostEntries) */
static struct Gadget *serGad;  /* aos68kmac: main page, Serial Options... */
static BOOL capVideo(VOID), capSerial(VOID);

#define WIDTH    640        /* HIRESLACE: fits the beam of every chip set, PAL and NTSC */
#define HEIGHT   (400 - low)

/* aos68kmac: the places every page is made with (docs/bootmenu.md "Layout"). Those that depend on the columns in sight
 * are variables, set by Places when the menu opens; the values here are those of a Mac screen 640 or more pixels wide */
static UWORD bodyX = 20, bodyW = 600, pad = 10, colGap = 16, labelGap = 10;
static BOOL  narrow;        /* the Mac's screen is narrower than the menu's: it shows its middle */
#define LOW      16
static UWORD low;           /* LOW on a Mac screen of fewer than 400 rows: the menu's screen has 384, each a row of the Mac's; else 0 */
static VOID  Places(VOID);

#define TITLE_Y  18                             /* baselines: the page's title, the line below it */
#define SUB_Y    32
#define BODY_X   bodyX                          /* the body: boxes, centred between BODY_T and BODY_B */
#define BODY_W   bodyW
#define BODY_T   40
#define BODY_B   (354 - low)
#define COL_W    ((BODY_W - colGap) / 2)        /* two half columns, at BODY_X and COL2_X */
#define COL2_X   (BODY_X + BODY_W - COL_W)
#define PAD      pad                            /* from a box's edge to its entries */
#define FIELD_W  (COL_W - 2 * PAD)              /* a field or button */
#define WIDE_W   272                            /* a row over the full width: label (WideX), field, a third entry */
#define EXTRA_X(chars) (WideX(chars) + WIDE_W + labelGap)
#define ROW      18                             /* steps: a field, a field with its label above it (LTITLE lower), */
#define LROW     30                             /* an MX entry or a line of text */
#define LTITLE   12
#define LINE     14
#define MXSP     (LINE - 8)                     /* GTMX_Spacing: LINE less the font's height */
#define GAP      8                              /* between two boxes, one above the other */
#define LIST_X   (BODY_X + 4)                   /* the text in a list at BODY_X; its head's baseline, its top and height */
#define HEAD_Y   48
#define LIST_Y   52
#define LIST_H   (212 - low)
#define INFO3_Y  (344 - low)                            /* baselines of the lines above the buttons */
#define INFO2_Y  (356 - low)
#define INFO_Y   (368 - low)
#define BTN_Y    (378 - low)                            /* the page's buttons */
#define BTN_W    87
#define BTN_H    14
#define USE_X    68
#define SAVE_X   ((WIDTH - BTN_W) / 2)
#define CANCEL_X (WIDTH - USE_X - BTN_W)


/*****************************************************************************/


#define MSG_DIAG_TITLE         "Expansion Board Diagnostic"
#define MSG_DIAG_HDR           "Board Number    Manufacturer      Product         Status"
#define MSG_CONTINUE           "Continue"
#define MSG_WORKING            " Working"
#define MSG_DEFECTIVE          "Defective"

#define MSG_GFX_TITLE          "Display Options"
#define MSG_GFX_DISP_TYPE      "Display Type"
#define MSG_GFX_NTSC           "NTSC"
#define MSG_GFX_PAL            "PAL"
#define MSG_GFX_CHIP_TYPE      "Chip Type"
#define MSG_GFX_A              "Original"
#define MSG_GFX_ECS            "Enhanced"
#define MSG_GFX_BEST           "Best Available"
#define MSG_GFX_USE            "Use"
#define MSG_GFX_CANCEL         "Cancel"

#define MSG_BOOT_TITLE         "Boot Options"
#define MSG_BOOT_USE           "Use"
#define MSG_BOOT_CANCEL        "Cancel"
#define MSG_BOOT_DEVICES       "Select Boot Device"
#define MSG_BOOT_ACTIVEDEVICES "Control Active Devices"
#define MSG_BOOT_ENABLED       "Enabled "
#define MSG_BOOT_DISABLED      "Disabled"
#define MSG_BOOT_DISABLECACHES "Disable CPU Caches"

#define MSG_MAIN_TITLE         "Amiga Early Startup Control"
#define MSG_MAIN_TOGGLE_INFO   "(press a key to toggle the display between NTSC and PAL)"
#define MSG_BOOT               "Boot Options..."
#define MSG_GFX                "Display Options..."
#define MSG_DIAG               "Expansion Board Diagnostic..."
#define MSG_DOBOOT             "Boot"
#define MSG_DOBOOTNOSTARTUP    "Boot With No Startup-Sequence"

/* aos68kmac additions, in the wording of the strings above */
#define MSG_BOX_STARTUP        "Startup"                     /* boxes */
#define MSG_BOX_HARDWARE       "Hardware"
#define MSG_BOX_DIAG           "Diagnostic"
#define MSG_BOX_SETTINGS       "Settings"
#define MSG_BOX_DISPLAY        "Display"
#define MSG_BOX_SOUND          "Sound"
#define MSG_BOX_MEMORY         "Memory and Drives"
#define MSG_BOX_SERIAL         "Serial Ports"
#define MSG_HW                 "Hardware Options..."
#define MSG_JOY                "Joystick Options..."
#define MSG_SER                "Serial Options..."
#define MSG_HWD                "Hardware Diagnostic..."      /* machine reports, level 2 (cart/diagrun.c) */
#define MSG_CHK                "Full Check..."               /* Full Check, Mac part at the next Mac startup (docs/diagnostics.md "Full check") */
#define MSG_CHK_TITLE          "Full Check"
#define MSG_CHK_TEXT1          "Macintosh part: after the restart, before AmigaOS starts"
#define MSG_CHK_TEXT2          "AmigaOS part: HWProbe VALIDATE PENDING in S:User-Startup"
#define MSG_CHK_TEXT3          "Report: Full check.txt on the boot disk"
#define MSG_CHK_RESTART        "Restart"
#define MSG_CHK_NOTAB          "Not written: report table (not on the boot disk)"
#define MSG_HWD_TITLE          "Hardware Diagnostic"
#define MSG_HWD_HDR            "Part                    Status"
#define MSG_HWD_ABSENT         "Not Present"
#define MSG_HWD_SAVED          "Saved"
#define MSG_HWD_NOTSAVED       "Not Saved"
#define MSG_HWD_REPORT         "Report"
#define MSG_FLT                "Fault Report..."             /* the one report file for testers (docs/diagnostics.md "Fault report") */
#define MSG_FLT_TITLE          "Fault Report"
#define MSG_FLT_NOTMADE        "Not made: fault report (no reports on the boot disk, or no memory)"
#define MSG_FLT_SAVED          "Saved: Fault report.txt on the boot disk"
#define MSG_FLT_NOTSAVED       "Not saved: Fault report.txt (not on the boot disk, or SCSI error)"
#define MSG_SAVE               "Save"
#define MSG_ENABLED            "Enabled"
#define MSG_DISABLED           "Disabled"
#define MSG_HW_TITLE           "Hardware Options"
#define MSG_HW_CHIPSET         "Chip Set"
#define MSG_HW_AGNUS           "Agnus"
#define MSG_HW_CDAUDIO         "CD Audio"
#define MSG_HW_CDMAC           "Macintosh Sound"
#define MSG_HW_CDDRIVE         "CD-ROM Drive"
#define MSG_HW_ORIGINAL        "OCS"
#define MSG_HW_ECS             "ECS"
#define MSG_HW_AGA             "AGA"
#define MSG_HW_CD32            "CD32"
#define MSG_HW_CHUNKY          "Chunky"
#define MSG_HW_MEMORY          "Memory"
#define MSG_HW_MAXIMUM         "Maximum"
#define MSG_HW_CHIPONLY        "Chip Only"
#define MSG_HW_MEMOPT          "Memory Options..."
#define MSG_HW_FLOPPY          "Floppy Options..."
#define MSG_CPU                "CPU Options..."
#define MSG_CPU_TITLE          "CPU Options"
#define MSG_CPU_CPU            "CPU"
#define MSG_CPU_EQUIPPED       " (Equipped)"
#define MSG_CPU_CACHES         "CPU Caches"
#define MSG_CPU_COPYBACK       "Copyback"
#define MSG_CPU_WRITETHROUGH   "Write-Through"
#define MSG_CPU_DATAONLY       "Data Only"
#define MSG_CPU_INSTONLY       "Instruction Only"
#define MSG_CPU_COMPAT         "68000 Compatibility"
#define MSG_CPU_INFO           "(used at the next start)"
#define MSG_FD_TITLE           "Floppy Options"
#define MSG_FD_DRIVES          "Drives"
#define MSG_FD_NODISK          "No Disk"
#define MSG_FD_NODRIVE         "No Drive"
#define MSG_FD_SCSI            "SCSI ID "
#define MSG_FD_WPROT           "Write Protected"
#define MSG_FD_INFO            "(Drives: used at the next start)"
#define MSG_FD_IMAGE           "Image File..."
#define MSG_HW_HDISK           "Hard Disk Options..."
#define MSG_HD_TITLE           "Hard Disk Options"
#define MSG_HD_DISK1           "Disk 1"
#define MSG_HD_DISK2           "Disk 2"
#define MSG_HD_DISK3           "Disk 3"
#define MSG_HD_DISK4           "Disk 4"
#define MSG_HD_BOOTDEV         "Boot Device"
#define MSG_HD_AUTO            "Automatic"
#define MSG_HD_HARDDISK        "Hard Disk"
#define MSG_HD_SYSTEM          "System Folder"
#define MSG_HD_FOLDER          "Folder..."
#define MSG_PK_SYS             "System Folders"
#define MSG_PK_SYSHEAD         "Name                                    Drawer"
#define MSG_PK_HDF             "Hard Disk Images"
#define MSG_PK_ADF             "Floppy Disk Images"
#define MSG_PK_SEARCH          "Search"
#define MSG_PK_WHOLE           "Whole Disk"
#define MSG_PK_FOLDER          "Folder"
#define MSG_PK_SUBDIRS         "Subdirectories"
#define MSG_PK_HEAD            "Name                              Size  Drawer"
#define MSG_PK_SEARCHING       "Searching... %ld found"
#define MSG_PK_FOUND           "%ld found"
#define MSG_PK_NONE            "Nothing found"
#define MSG_PK_STOPPED         "Search stopped after %ld seconds, %ld found: Folder is to be set"
#define MSG_PK_FULL            "Search stopped at %ld found: Folder is to be set"
#define MSG_MEM_TITLE          "Memory Options"
#define MSG_MEM_INSTALLED      "Installed RAM"
#define MSG_MEM_MAXIMUM        "Maximum (%s)"
#define MSG_MEM_CUSTOM         "Custom"
#define MSG_MEM_SIZE           "Custom Size"
#define MSG_MEM_CHIPRAM        "Chip RAM"
#define MSG_MEM_CHIP512        "512 KB"
#define MSG_MEM_CHIP1          "1 MB"
#define MSG_MEM_CHIP2          "2 MB"
#define MSG_MEM_CHIP4          "4 MB"
#define MSG_MEM_CHIP8          "8 MB"
#define MSG_MEM_P96            "Picasso96 Memory"
#define MSG_MEM_P96NONE        "Video RAM"
#define MSG_MEM_P96PLUS1       "+ 1 MB"
#define MSG_MEM_P96PLUS2       "+ 2 MB"
#define MSG_MEM_P96PLUS4       "+ 4 MB"
#define MSG_MEM_P96PLUS8       "+ 8 MB"
#define MSG_MEM_DISKCACHE      "Disk Cache"
#define MSG_MEM_ON             "On"
#define MSG_MEM_OFF            "Off"
#define MSG_MEM_MB             "%ld MB"
#define MSG_MEM_MBFRAC         "%ld.%s MB"
#define MSG_MEM_KB             "%ld KB"
#define MSG_MEM_RANGEFMT       "$%08lx-$%08lx"
#define MSG_MEM_MAPLINE        "%s %8s %s"
#define MSG_MEM_SUMLINE        "%-19s %8s"
#define MSG_MEM_RANGE          "Range %ld"
#define MSG_MEM_TOTAL          "Total"
#define MSG_MEM_CHIP           "Chip RAM"
#define MSG_MEM_FAST           "Fast RAM"
#define MSG_MEM_NOTUSED        "Not Used"
#define MSG_MEM_RESERVED       "Reserved"
#define MSG_MEM_EXTENSION      "Extension"
#define MSG_MEM_MMU            "MMU Tables"
#define MSG_MEM_HANDOFF        "Handoff Block"
#define MSG_MEM_KICKSTART      "Kickstart"
#define MSG_MEM_FB             "Frame Buffer"
#define MSG_MEM_NOTMAPPED      "Not Mapped"
#define MSG_HW_P96             "Picasso96"
#define MSG_HW_PAULA           "Paula"
#define MSG_HW_MINIMUM         "Minimum"
#define MSG_HW_STANDARD        "Standard"
#define MSG_HW_DISPLAY         "Display Mode"
#define MSG_HW_MACMODE         "Macintosh Mode"
#define MSG_HW_DISPLAY_INFO    "(Display Mode: used at the next Macintosh startup after Save)"
#define MSG_HW_DISPLAY_INFO2   "(Display Mode, Chip Set Display: used at the next Macintosh startup after Save)"
#define MSG_HW_NONVRAM         "(CD32 saved games are lost at a restart: no file \"CD32 NVRAM\" on the boot disk)"
#define MSG_HW_UPDATES         "Display Updates"
#define MSG_HW_EVERY           "Every Frame"
#define MSG_HW_EVERY2          "Every Second Frame"
#define MSG_HW_BYTIME          "By Render Time"
#define MSG_HW_CHIPDISP        "Chip Set Display"
#define MSG_HW_MAIN            "Main"
#define MSG_HW_SECOND          "Second"
#define MSG_JOY_TITLE          "Joystick Options"
#define MSG_JOY_LAYER          "Layer"
#define MSG_JOY_LAYOUT         "Layout"
#define MSG_JOY_1BUTTON        "1 Button"
#define MSG_JOY_2BUTTONS       "2 Buttons"
#define MSG_JOY_CD32           "CD32"
#define MSG_JOY_KEYS           "Keys"
#define MSG_JOY_PLACES         "Ports"
#define MSG_JOY_PAD            "Game Pad"
#define MSG_JOY_SECOND         "Second Keys (W S A D)"
#define MSG_JOY_PORT1          "Port 1"
#define MSG_JOY_PORT2          "Port 2"
#define MSG_JOY_STICK3         "Stick 3"
#define MSG_JOY_STICK4         "Stick 4"
#define MSG_JOY_PRESSKEY       "Press Key"
#define MSG_JOY_KEYPAD         "Keypad Keys"
#define MSG_JOY_CURSOR         "Cursor Keys"
#define MSG_JOY_DEFAULTS       "Defaults"
#define MSG_SER_TITLE          "Serial Options"
#define MSG_SER_CONSOLE        "Debug Console"
#define MSG_SER_BAUD           "Baud Rate"
#define MSG_SER_MIDICLK        "MIDI Clock"
#define MSG_SER_NONE           "None"
#define MSG_SER_05MHZ          "0.5 MHz"
#define MSG_SER_1MHZ           "1 MHz"
#define MSG_SER_2MHZ           "2 MHz"
#define MSG_SER_PAULA          "Paula Serial"
#define MSG_SER_MODEM          "Modem Port"
#define MSG_SER_PRINTER        "Printer Port"
#define MSG_SER_LINK           "Wi-Fi Link Peer"
#define MSG_SER_ANY            "Any"
#define MSG_AUTO               "Automatic (%s)"
#define MSG_PROF               "Profiles..."
#define MSG_PROF_TITLE         "Profiles"
#define MSG_PROF_AUTO          "Automatic"
#define MSG_PROF_LIST          "Profile"
#define MSG_PROF_NAME          "Name"
#define MSG_PROF_SAVEAS        "Save As"
#define MSG_PROF_RENAME        "Rename"
#define MSG_PROF_DELETE        "Delete"
#define MSG_PROF_DEFAULT       "Set As Default"
#define MSG_PROF_MARKDEF       " (Default)"
#define MSG_PROF_MARKUSE       " (In Use)"
#define MSG_PROF_INFO          "(Number keys 1-8 held at startup: Profile)"
#define MSG_PROF_FULL          "Not saved: profile (8 profiles on this disk)"
#define MSG_PROF_NONAME        "Not saved: profile (no name)"
#define MSG_PROF_IOERR         "Not written: profile (disk error)"
#define MSG_OPTIMAL            "Optimal Settings"
#define MSG_KF                 "Kickstart Options..."
#define MSG_KF_TITLE           "Kickstart Options"
#define MSG_KF_LIST            "Kickstart                       Version               "
#define MSG_KF_BUILTIN         "Built-In"
#define MSG_KF_INFO            "(Files: Devs/Kickstarts on the AmigaDOS boot partition)"
#define MSG_KF_NOLIST          "Not listed: Kickstart files"
#define MSG_KF_NOTFOUND        "Not found: %s"
#define MSG_KF_NOTUSABLE       "Not usable: %s"
#define MSG_KF_WHY             "(%s)"


/*****************************************************************************/


#define MAIN_BOOT_ID          0
#define MAIN_GFX_ID           1
#define MAIN_DIAG_ID          2
#define MAIN_DOBOOT_ID        3
#define MAIN_DOBOOTNS_ID      4
#define BOOT_USE_ID           5
#define BOOT_CANCEL_ID        6
#define BOOT_STARTUP_ID       7
#define BOOT_DEVICES_ID       8
#define BOOT_ACTIVEDEVICES_ID 9
#define BOOT_DISABLECACHES_ID 10
#define GFX_USE_ID            11
#define GFX_CANCEL_ID         12
#define GFX_CHIPTYPE_ID       13
#define GFX_DISPLAYTYPE_ID    14
#define DIAG_CONTINUE_ID      15
#define MAIN_HW_ID            16      /* aos68kmac additions */
#define MAIN_JOY_ID           17
#define MAIN_SER_ID           18
#define HW_USE_ID             19      /* Use, Save, Cancel: consecutive (OurButtons) */
#define HW_SAVE_ID            20
#define HW_CANCEL_ID          21
#define JOY_USE_ID            22
#define JOY_SAVE_ID           23
#define JOY_CANCEL_ID         24
#define SER_USE_ID            25
#define SER_SAVE_ID           26
#define SER_CANCEL_ID         27
#define HW_CHIPSET_ID         28
#define HW_MEMORY_ID          29
#define HW_P96_ID             30
#define JOY_LAYER_ID          31
#define JOY_LAYOUT_ID         32
#define JOY_KEYS_ID           33
#define JOY_KEYPAD_ID         34
#define JOY_CURSOR_ID         35
#define JOY_DEFAULTS_ID       36
#define SER_CONSOLE_ID        37
#define SER_BAUD_ID           38
#define HW_DISPLAY_ID         39
#define MEM_USE_ID            50      /* Use, Save, Cancel: consecutive (OurButtons) */
#define MEM_SAVE_ID           51
#define MEM_CANCEL_ID         52
#define MEM_CHOICE_ID         53
#define MEM_SIZE_ID           54
#define MEM_LIST_ID           55
#define HW_MEMOPT_ID          56
#define MEM_CHIPRAM_ID        57      /* 57-59, 150-159: the RAM layout's gadgets */
#define MEM_P96_ID            58
#define MEM_DISKCACHE_ID     59
#define FD_USE_ID             60      /* Use, Save, Cancel: consecutive (OurButtons) */
#define FD_SAVE_ID            61
#define FD_CANCEL_ID          62
#define FD_DRIVES_ID          63
#define FD_DISK_ID            64      /* 64-67: DF0:-DF3: */
#define FD_HW_ID              68      /* Hardware Options: Floppy Options... */
#define FD_WPROT_ID           69
#define CPU_USE_ID            70      /* Use, Save, Cancel: consecutive (OurButtons) */
#define CPU_SAVE_ID           71
#define CPU_CANCEL_ID         72
#define CPU_CPU_ID            73
#define CPU_CACHES_ID         74
#define CPU_COMPAT_ID         75
#define MAIN_CPU_ID           76
#define PICK_USE_ID           80      /* file picker (FilePick) */
#define PICK_CANCEL_ID        81
#define PICK_LIST_ID          82
#define PICK_SCOPE_ID         83
#define PICK_FOLDER_ID        84
#define PICK_SUBDIRS_ID       85
#define MAIN_HWDIAG_ID        90      /* Hardware Diagnostic... (machine reports) */
#define MAIN_CHECK_ID         91      /* Full Check... */
#define CHECK_RESTART_ID      92
#define CHECK_CANCEL_ID       93
#define MAIN_OPTIMAL_ID       100     /* Optimal Settings (Automatic) */
#define PROF_LIST_ID          101     /* Profiles page */
#define PROF_NAME_ID          102
#define PROF_USE_ID           103
#define PROF_SAVEAS_ID        104
#define PROF_RENAME_ID        105
#define PROF_DELETE_ID        106
#define PROF_DEFAULT_ID       107
#define PROF_CANCEL_ID        108
#define MAIN_PROF_ID          109     /* Profiles... */
#define HW_PAULA_ID           110     /* Hardware Options: Paula */
#define HW_UPDATES_ID         111     /* Hardware Options: Display Updates */
#define HW_AGNUS_ID           112     /* Hardware Options: Agnus */
#define HW_CDAUDIO_ID         113     /* Hardware Options: CD Audio */
#define HW_CHIPDISP_ID        114     /* Hardware Options: Chip Set Display */
#define JOY_PAD_ID            115     /* Joystick Options: Game Pad, Second Keys */
#define JOY_SECOND_ID         116
#define HWD_FAULT_ID          195     /* Hardware Diagnostic: Fault Report... */
#define FLT_LIST_ID           196
#define FLT_SAVE_ID           197
#define FLT_CANCEL_ID         198
#define KF_USE_ID             190     /* Kickstart Options; Use, Save, Cancel: consecutive (OurButtons) */
#define KF_SAVE_ID            191
#define KF_CANCEL_ID          192
#define KF_LIST_ID            193
#define MAIN_KF_ID            194
#define SER_MIDICLK_ID        160     /* Serial Options: MIDI Clock, Paula Serial (160-169) */
#define SER_PAULA_ID          161
#define SER_LINK_ID           162     /* Serial Options: Wi-Fi Link Peer (string) */
#define HD_USE_ID             170     /* Hard Disk Options; Use, Save, Cancel: consecutive (OurButtons) */
#define HD_SAVE_ID            171
#define HD_CANCEL_ID          172
#define HD_DISK_ID            173     /* 173-176: Disk 1-4 */
#define HD_WPROT_ID           177
#define HD_BOOT_ID            178
#define HD_HW_ID              179     /* Hardware Options: Hard Disk Options... */
#define HD_SYS_ID             180     /* System Folder */


/*****************************************************************************/


/* aos68kmac: where an entry or a box is, for a run that looks for it (docs/bootmenu.md "Layout") */
#ifdef RELEASE
#define LogPlace(what, id, x, y, w, h, text) ((void)0)
#else
static VOID LogPlace(STRPTR what, LONG id, LONG x, LONG y, LONG w, LONG h, STRPTR text)
{
char b[64];

    puts_("[bootmenu] ");
    puts_(what);
    if (id >= 0)
    {
        sprintf(b," %ld",id);
        puts_(b);
    }
    sprintf(b," %ld %ld %ld %ld ",x,y,w,h);
    puts_(b);
    puts_(text ? text : (STRPTR)"-");
    puts_("\n");
}
#endif

static __attribute__((noipa)) struct Gadget *BMCreateGadget(struct GlobalData *gd, UWORD kind, ULONG tag1, ...)
{
#ifndef RELEASE
struct NewGadget *ng = gd->gd_NewGadget;

    LogPlace("gadget",ng->ng_GadgetID,ng->ng_LeftEdge,ng->ng_TopEdge,ng->ng_Width,ng->ng_Height,ng->ng_GadgetText);
#endif
    return(CreateGadgetA(kind,gd->gd_LastAdded,gd->gd_NewGadget,(struct TagItem *)&tag1));
}


/*****************************************************************************/


static struct Gadget *BMCreateGadget2(struct GlobalData *gd, UWORD kind)
{
    return(BMCreateGadget(gd,kind,TAG_DONE));
}


/*****************************************************************************/


static VOID NewList(struct List *list)
{
    list->lh_Head     = (struct Node *)&list->lh_Tail;
    list->lh_Tail     = NULL;
    list->lh_TailPred = (struct Node *)list;
}


/*****************************************************************************/


static struct Node *FindNum(struct List *list, UWORD number)
{
struct Node *node;

    node = list->lh_Head;
    while (node->ln_Succ && number--)
	node = node->ln_Succ;

    return(node);
}


/*****************************************************************************/


static VOID InitGlobalData(struct GlobalData *gd)
{
UWORD            pens = (UWORD)~0;
struct TagItem   taglist[2];
struct Rectangle clip;
struct BMConfig *config;

    config                                = AllocMem(sizeof(struct BMConfig),MEMF_CLEAR|MEMF_CHIP|MEMF_REVERSE);
    gd->gd_Config                         = config;
    config->bc_KickMem.ml_Node.ln_Type    = NT_KICKMEM;
    config->bc_KickMem.ml_NumEntries      = 1;
    config->bc_KickMem.ml_ME[0].me_Addr   = config;
    config->bc_KickMem.ml_ME[0].me_Length = sizeof(struct BMConfig);
    NewList((struct List *)&config->bc_Devices);
    NewList((struct List *)&gd->gd_BootDevices);

    gd->gd_DisplayTypes[0] = MSG_GFX_NTSC;
    gd->gd_DisplayTypes[1] = MSG_GFX_PAL;
    gd->gd_ChipTypes[0] = MSG_GFX_A;
    gd->gd_ChipTypes[1] = MSG_GFX_ECS;

    gd->gd_NTSC                = (GfxBase->DisplayFlags & NTSC) ? TRUE : FALSE;
    gd->gd_AvailChips          = AC_ORIGINAL;
    config->bc_Mode            = !gd->gd_NTSC;
    config->bc_Chip            = BMCHIP_BEST;
    config->bc_StartupSequence = (ExpansionBase->Flags & EBF_DOSFLAG) ? FALSE : TRUE;
    config->bc_DisableCaches   = FALSE;

    IntuitionBase = TaggedOpenLibrary(OLTAG_INTUITION);
    GfxBase       = TaggedOpenLibrary(OLTAG_GRAPHICS);
    GadToolsBase  = TaggedOpenLibrary(OLTAG_GADTOOLS);

    if (GfxBase->ChipRevBits0 & GFXF_HR_AGNUS)
    {
        gd->gd_AvailChips = AC_HR_AGNUS;
        if (GfxBase->ChipRevBits0 & GFXF_HR_DENISE)
        {
            gd->gd_AvailChips = AC_ECS;
            if (GfxBase->ChipRevBits0 & GFXF_AA_MLISA)
            {
                gd->gd_AvailChips   = AC_AA;
                gd->gd_ChipTypes[2] = MSG_GFX_BEST;
            }
        }
    }

    if (config->bc_Mode > BMMODE_PAL)
        config->bc_Mode = BMMODE_PAL;

    if (config->bc_Chip >= BMCHIP_BEST)
    {
        if (gd->gd_AvailChips == AC_ECS)
            config->bc_Chip = BMCHIP_ECS;
        else
            config->bc_Chip = BMCHIP_BEST;
    }

    taglist[0].ti_Tag  = VTAG_BORDERSPRITE_SET;
    taglist[0].ti_Data = TRUE;
    taglist[1].ti_Tag  = TAG_DONE;

    Places();
    /* the columns in sight; intuition keeps the pointer in them */
    clip.MinX = narrow ? (WIDTH - HWINFO[5]) / 2 : 0;
    clip.MinY = 0;
    clip.MaxX = WIDTH - 1 - clip.MinX;
    clip.MaxY = HEIGHT - 1;
    screen = OpenScreenTags(NULL,SA_Depth,        2,
                                 SA_Font,         &topazAttr,
                                 SA_Type,         CUSTOMSCREEN,
                                 SA_DisplayID,    HIRESLACE_KEY,
                                 SA_Height,       HEIGHT,
                                 narrow ? SA_Width : TAG_IGNORE, WIDTH,
                                 narrow ? SA_DClip : TAG_IGNORE, &clip,
                                 SA_Interleaved,  TRUE,
                                 SA_Draggable,    FALSE,
                                 SA_Quiet,        TRUE,
                                 SA_Pens,         &pens,
                                 SA_VideoControl, taglist,
                                 TAG_DONE);

    window = OpenWindowTags(NULL,WA_IDCMP,         (IDCMP_RAWKEY | BUTTONIDCMP | LISTVIEWIDCMP | MXIDCMP | SLIDERIDCMP),
                                 WA_CustomScreen,  screen,
                                 WA_Flags,         (WFLG_NOCAREREFRESH | WFLG_BORDERLESS | WFLG_ACTIVATE | WFLG_RMBTRAP),
                                 TAG_DONE);

    visualInfo = GetVisualInfoA(screen,NULL);
}


/*****************************************************************************/


/* We don't need this code when we're in ROM, since the last thing we do is
 * reboot
 */
#ifdef TEST_VERSION
static VOID CleanupGlobalData(struct GlobalData *gd)
{
    CloseWindow(window);
    FreeVisualInfo(visualInfo);
    CloseScreen(screen);
    FreeGadgets(gadgets);

    CloseLibrary(IntuitionBase);
    CloseLibrary(GfxBase);
    CloseLibrary(GadToolsBase);
}
#endif


/*****************************************************************************/


static VOID SumExecBase(struct GlobalData *gd)
{
ULONG sum;

    /* rechecksum everything */
    sum = SumKickData();
    SysBase->KickCheckSum = (APTR)sum;

    Permit();
    CacheClearU();
}


/*****************************************************************************/


/* install the config information in a rom tag we can find after reboot */
static VOID InstallKickTag(struct GlobalData *gd)
{
struct BMConfig *config = gd->gd_Config;

    config->bc_RomTag.rt_MatchWord     = RTC_MATCHWORD;
    config->bc_RomTag.rt_MatchTag      = &config->bc_RomTag;
    config->bc_RomTag.rt_EndSkip       = &config->bc_KickMem;
    config->bc_RomTag.rt_Pri           = -50;
    config->bc_RomTag.rt_Name          = (STRPTR)bmc->title;   /* the stub's copy: this module is gone at the next start */
/*  config->bc_RomTag.rt_Flags         = 0;
 *  config->bc_RomTag.rt_Version       = 0;
 *  config->bc_RomTag.rt_Type          = NT_UNKNOWN;
 *  config->bc_RomTag.rt_IdString      = NULL;
 *  config->bc_RomTag.rt_Init          = NULL;
 */
    Forbid();

    config->bc_KickMem.ml_Node.ln_Succ = SysBase->KickMemPtr;
    SysBase->KickMemPtr                = &config->bc_KickMem;
    config->bc_KickTag.kt_TagAddr      = &config->bc_RomTag;

    if (config->bc_KickTag.kt_NextArray = SysBase->KickTagPtr)
       config->bc_KickTag.kt_NextArray = (APTR)((ULONG)config->bc_KickTag.kt_NextArray | 0x80000000);

    SysBase->KickTagPtr = (APTR)&config->bc_KickTag;

    SumExecBase(gd);  /* does a Permit() */
}


/*****************************************************************************/


/* remove all traces of the rom tag */
static VOID RemoveKickTag(struct GlobalData *gd)
{
struct MemList  *prevml, *ml;
struct BMConfig *config = gd->gd_Config;

    Forbid();

    UnlinkRomTag(&config->bc_RomTag);

    /* This unlinks our kick mem from the kick mem list */
    prevml = (struct MemList *)&SysBase->KickMemPtr;
    ml     = SysBase->KickMemPtr;
    while (ml != &config->bc_KickMem)
    {
        prevml = ml;
        ml = (struct MemList *)ml->ml_Node.ln_Succ;
    }
    prevml->ml_Node.ln_Succ = ml->ml_Node.ln_Succ;

    SumExecBase(gd);  /* does a Permit() */

    /* who needs this stuff? Noone! So get rid of it */
    FreeMem(config->bc_DevicesMem.me_Addr,config->bc_DevicesMem.me_Length);
    FreeMem(config,sizeof(struct BMConfig));
}


/*****************************************************************************/


static VOID PutText(struct GlobalData *gd, STRPTR text, UWORD x, UWORD y, WORD w, UWORD pen)
{
struct RastPort *rp = &screen->RastPort;

    if (w > 0)
        x += (w-TextLength(rp,text,strlen(text)))/2;

    SetAPen(rp,pen);
    Move(rp,x,y);
    Text(rp,text,strlen(text));
}


/*****************************************************************************/


#ifndef NO_DIAGNOSTIC
/* boxes used to create the boxes around the diagnostic area */
static const struct Rectangle boxes[] =
{
    {61, 28,576,354},

    {63, 30,190,42},
    {191,30,318,42},
    {319,30,446,42},
    {447,30,574,42},
    {63, 43,190,353},
    {191,43,318,353},
    {319,43,446,353},
    {447,43,574,353}
};
#endif


/*****************************************************************************/


static VOID PreparePage(struct GlobalData *gd, struct NewGadget *ng, STRPTR title)
{
    if (gadgets)
    {
        RemoveGList(window,gadgets,-1);
        FreeGadgets(gadgets);
        gd->gd_DisplayTypeGad = NULL;
        gd->gd_LastAdded = NULL;
        SetRast(&screen->RastPort,0);
    }
   
    PutText(gd,title,0,TITLE_Y,WIDTH,2);
#ifndef RELEASE
    puts_("[bootmenu] page ");
    puts_(title);
    puts_("\n");
#endif

    joyPage = FALSE;
    ghostN  = 0;

    gadgets = CreateContext(&gd->gd_LastAdded);

    gd->gd_NewGadget  = ng;
    ng->ng_TextAttr   = NULL;
    ng->ng_Flags      = 0;
    ng->ng_VisualInfo = visualInfo;
    ng->ng_Width      = BTN_W;
    ng->ng_Height     = BTN_H;
    ng->ng_TopEdge    = BTN_Y;
}


/*****************************************************************************/


/* aos68kmac: the common layout (docs/bootmenu.md "Layout"). A page's entries stand in boxes. Box draws one and sets
 * the cursor to its first entry; Row, LRow, WideRow, ListAt and MxAt put the next gadget at the cursor (gd_NewGadget)
 * and move it on, so a box's height (BoxH) follows from the number of its entries. */
static UWORD curX, curY;

static UWORD Max(UWORD a, UWORD b) { return a > b ? a : b; }

/* the height of a box with so many fields, fields with their label above, MX entries and lines of text */
static UWORD BoxH(UWORD rows, UWORD lrows, UWORD mx, UWORD lines)
{
    return 26 + rows * ROW + lrows * LROW + (mx + lines) * LINE;
}

/* the top of a body h high, centred */
static UWORD PageTop(UWORD h)
{
    return BODY_T + (BODY_B - BODY_T - h) / 2;
}

static VOID At(UWORD x, UWORD y)
{
    curX = x;
    curY = y;
}

static BOOL hwValid(void);

/* the body in the columns in sight: a Mac screen (HWINFO[5] wide) narrower than the menu's shows its middle. The body
 * then begins and ends two pixels inside it, and what lies between the entries is narrower, so that the fields lose
 * less: 239 pixels in a half column at 512. On one lower than the menu's (HWINFO[6] rows) the menu's screen, the lists
 * and the body are LOW rows shorter, and what stands below them moves up as much */
static VOID Places(VOID)
{
ULONG w = hwValid() ? HWINFO[5] : 0, h = hwValid() ? HWINFO[6] : 0;

    if (h && h < HEIGHT)
        low = LOW;

    if (w && w < WIDTH)
    {
        narrow = TRUE;
        bodyX  = Max(bodyX,(WIDTH - w) / 2 + 2);
        bodyW  = WIDTH - 2 * bodyX;
        pad    = colGap = labelGap = 6;
    }
}

/* the field of a row over the full width: right of labels up to so many characters long. On a wide screen it has one
 * place on every page */
static UWORD WideX(UWORD chars)
{
    return BODY_X + PAD + (narrow ? chars * 8 + 8 : 136);
}

static VOID Box(struct GlobalData *gd, UWORD x, UWORD y, UWORD w, UWORD h, STRPTR title)
{
    DrawBevelBox(&screen->RastPort,x,y,w,h,
                                    GT_VisualInfo,  visualInfo,
                                    GTBB_Recessed,  TRUE,
                                    GTBB_FrameType, BBFT_RIDGE,
                                    TAG_DONE);
    if (title)
        PutText(gd,title,x + PAD,y + 12,-1,2);
    LogPlace("box",-1,x,y,w,h,title);
    At(x + PAD,y + 20);
}

/* a field or a button */
static VOID Row(struct GlobalData *gd)
{
struct NewGadget *ng = gd->gd_NewGadget;

    ng->ng_LeftEdge   = curX;
    ng->ng_TopEdge    = curY;
    ng->ng_Width      = FIELD_W;
    ng->ng_Height     = BTN_H;
    ng->ng_Flags      = 0;
    curY             += ROW;
}

/* a field with its label above it */
static VOID LRow(struct GlobalData *gd)
{
struct NewGadget *ng = gd->gd_NewGadget;

    Row(gd);
    ng->ng_TopEdge   += LTITLE;
    ng->ng_Flags      = PLACETEXT_ABOVE | NG_HIGHLABEL;
    curY             += LROW - ROW;
}

/* a field in a box over the full width, its label left of it (the box's longest has so many characters) */
static VOID WideRow(struct GlobalData *gd, UWORD chars)
{
struct NewGadget *ng = gd->gd_NewGadget;

    Row(gd);
    ng->ng_LeftEdge   = WideX(chars);
    ng->ng_Width      = WIDE_W;
    ng->ng_Flags      = PLACETEXT_LEFT | NG_HIGHLABEL;
}

/* a checkbox at x in the row of the field before it, its label right of it */
static VOID CheckAt(struct GlobalData *gd, UWORD x)
{
struct NewGadget *ng = gd->gd_NewGadget;

    ng->ng_LeftEdge   = x;
    ng->ng_TopEdge   += 1;
    ng->ng_Width      = CHECKBOX_WIDTH;
    ng->ng_Height     = CHECKBOX_HEIGHT;
    ng->ng_Flags      = PLACETEXT_RIGHT;
}

/* a list, named by its box or by the head above it */
static VOID ListAt(struct GlobalData *gd, UWORD w, UWORD h)
{
struct NewGadget *ng = gd->gd_NewGadget;

    Row(gd);
    ng->ng_Width      = w;
    ng->ng_Height     = h;
    ng->ng_GadgetText = NULL;
    curY             += h + 4 - ROW;
}

/* an MX gadget with these labels: named by its box, or by a title of its own (LTITLE higher). In a half column at 512
 * pixels a label has room for 26 characters; the longest is "Automatic (Disabled)", 20 */
static VOID MxAt(struct GlobalData *gd, STRPTR *labels, STRPTR title)
{
struct NewGadget *ng = gd->gd_NewGadget;
UWORD             n, w = 0;

    if (title)
    {
        PutText(gd,title,curX,curY + 7,-1,2);
        curY += LTITLE;
    }
    for (n = 0; labels[n]; n++)
        w = Max(w,strlen(labels[n]));
    Row(gd);
    ng->ng_LeftEdge   = curX;
    ng->ng_Width      = MX_WIDTH + 8 + w * 8;       /* the space it takes: knobs, labels (GTMX_Scaled is not set) */
    ng->ng_Height     = n * LINE - (LINE - MX_HEIGHT);
    ng->ng_Flags      = PLACETEXT_RIGHT;
    curY             += n * LINE - ROW;
}

static UWORD LabelN(STRPTR *labels)
{
UWORD n;

    for (n = 0; labels[n]; n++)
        ;
    return n;
}

static struct Gadget *RowButton(struct GlobalData *gd, UWORD id, STRPTR text)
{
struct NewGadget *ng = gd->gd_NewGadget;

    Row(gd);
    ng->ng_GadgetText = text;
    ng->ng_GadgetID   = id;
    return gd->gd_LastAdded = BMCreateGadget2(gd,BUTTON_KIND);
}

/* one of the page's buttons (PreparePage: BTN_Y, BTN_W, BTN_H) */
static VOID PageButton(struct GlobalData *gd, UWORD x, UWORD id, STRPTR text)
{
struct NewGadget *ng = gd->gd_NewGadget;

    ng->ng_LeftEdge   = x;
    ng->ng_GadgetText = text;
    ng->ng_GadgetID   = id;
    gd->gd_LastAdded  = BMCreateGadget2(gd,BUTTON_KIND);
}

/* a line above the buttons, centred, in place of the one there (NULL: none). On a narrow screen the lowest one has room
 * for two (their baselines 3 higher and 6 lower): a text wider than the body is broken at the last blank before its middle */
static VOID InfoLine(struct GlobalData *gd, STRPTR text, UWORD y, UWORD pen)
{
BOOL  two = narrow && y == INFO_Y;
char  t[80];
UWORD n, k;

    SetAPen(&screen->RastPort,0);
    RectFill(&screen->RastPort,0,y - (two ? 10 : 7),WIDTH - 1,y + (two ? 8 : 2));
    if (!text)
        return;
    n = strlen(text);
    if (two && n < sizeof(t) && TextLength(&screen->RastPort,text,n) > BODY_W)
    {
        strcpy(t,text);
        for (k = n / 2; k && t[k] != ' '; k--)
            ;
        t[k] = 0;
        PutText(gd,t,0,y - 3,WIDTH,pen);
        text = t + k + 1;
        y   += 6;
    }
    PutText(gd,text,0,y,WIDTH,pen);
}


/*****************************************************************************/


/* aos68kmac: ghosting, for every page (docs/bootmenu.md "Ghosting and Automatic"). What this machine or
 * configuration cannot do is ghosted:
 *  - a whole gadget: GhostGadget, gadtools' own rendering (GA_Disabled);
 *  - single entries of an MX or cycle gadget, which gadtools cannot ghost one by one: GhostEntries
 *    registers the gadget, the entries' mask and the NewGadget it was made from. The entries are
 *    drawn over with the pattern Intuition ghosts disabled gadgets with ($8888/$2222 in pen 1, JAM1;
 *    intuition/ghost, AmigaOS 3.1) after every refresh of the page, and a choice of one is refused
 *    in GhostEvent: an MX gadget returns to its entry, a cycle gadget moves on to the next entry it
 *    can take, in the direction it was turned.
 * PreparePage forgets the registrations of the page before. */
#define GHOST_MAX 8
struct Ghost
{
    struct Gadget *gh_Gad;
    STRPTR        *gh_Labels;
    ULONG          gh_Mask;             /* bit n: entry n ghosted */
    WORD           gh_Left, gh_Top, gh_Width, gh_Height;
    UWORD          gh_Kind, gh_Active, gh_N;
};
static struct Ghost ghosts[GHOST_MAX];
static UWORD        ghostN;
static UWORD        ghostPat[] = { 0x8888, 0x2222 };

static VOID GhostGadget(struct GlobalData *gd, struct Gadget *g, BOOL ghost, STRPTR label)
{
    if (!g)
        return;
    GT_SetGadgetAttrs(g,window,NULL,GA_Disabled,ghost,TAG_DONE);
#ifndef RELEASE
    if (ghost)
    {
        char b[12];
        puts_("[bootmenu] ghosted: ");
        puts_(label);
        sprintf(b," (id %ld)",(LONG)g->GadgetID);
        puts_(b);
        puts_("\n");
    }
#endif
}

static VOID GhostDraw(struct GlobalData *gd, struct Ghost *gh)
{
struct RastPort *rp = &screen->RastPort;
UWORD            i, step = LINE;                    /* gadtools mx.c: font height + GTMX_Spacing */

    SetAPen(rp,1);
    SetDrMd(rp,JAM1);
    rp->AreaPtrn = ghostPat;
    rp->AreaPtSz = 1;
    for (i = 0; i < gh->gh_N; i++)
    {
        if (!(gh->gh_Mask & (1 << i)))
            continue;
        if (gh->gh_Kind == MX_KIND)             /* knob (17 x 9) and the label right of it */
            RectFill(rp,gh->gh_Left,gh->gh_Top + i * step,
                     gh->gh_Left + 17 + 8 + TextLength(rp,gh->gh_Labels[i],strlen(gh->gh_Labels[i])) - 1,
                     gh->gh_Top + i * step + 8);
        else if (i == gh->gh_Active)            /* cycle: its face while a ghosted entry shows */
            RectFill(rp,gh->gh_Left + 20,gh->gh_Top + 2,gh->gh_Left + gh->gh_Width - 3,gh->gh_Top + gh->gh_Height - 3);
    }
    rp->AreaPtrn = NULL;
    rp->AreaPtSz = 0;
}

static VOID GhostRefresh(struct GlobalData *gd)
{
UWORD i;

    for (i = 0; i < ghostN; i++)
        GhostDraw(gd,&ghosts[i]);
}

/* entries of the MX or cycle gadget g (made from ng, with these labels, entry active shown) that cannot be
 * chosen: bit n of mask = entry n */
static VOID GhostEntries(struct GlobalData *gd, struct Gadget *g, UWORD kind, struct NewGadget *ng,
                         STRPTR *labels, ULONG mask, UWORD active)
{
struct Ghost *gh;

    if (!g || !mask || ghostN >= GHOST_MAX)
        return;
    gh = &ghosts[ghostN++];
    gh->gh_Gad     = g;
    gh->gh_Labels  = labels;
    gh->gh_Mask    = mask;
    gh->gh_Kind    = kind;
    gh->gh_Left    = ng->ng_LeftEdge;
    gh->gh_Top     = ng->ng_TopEdge;
    gh->gh_Width   = ng->ng_Width;
    gh->gh_Height  = ng->ng_Height;
    gh->gh_Active  = active;
    for (gh->gh_N = 0; labels[gh->gh_N]; gh->gh_N++)
        ;
#ifndef RELEASE
    {
        char  b[12];
        UWORD i;
        puts_("[bootmenu] ghosted:");
        for (i = 0; i < gh->gh_N; i++)
            if (mask & (1 << i))
            {
                puts_(" ");
                puts_(labels[i]);
            }
        sprintf(b," (id %ld)",(LONG)ng->ng_GadgetID);
        puts_(b);
        puts_("\n");
    }
#endif
}

/* a choice of a registered gadget: TRUE = refused (the gadget is back on an entry it can take);
 * *code is the entry in effect */
static BOOL GhostEvent(struct GlobalData *gd, struct Gadget *g, UWORD *code)
{
struct Ghost *gh;
UWORD         i, n, c = *code;
BOOL          fwd;

    for (i = 0; i < ghostN && ghosts[i].gh_Gad != g; i++)
        ;
    if (i == ghostN)
        return FALSE;
    gh = &ghosts[i];
    n  = gh->gh_N;
    if (c >= n || !(gh->gh_Mask & (1 << c)))
    {
        gh->gh_Active = c;
        GhostDraw(gd,gh);
        return FALSE;
    }
    if (gh->gh_Kind == MX_KIND)
        c = gh->gh_Active;
    else
    {
        fwd = c == (gh->gh_Active + 1) % n;
        for (i = 0; i < n && (gh->gh_Mask & (1 << c)); i++)
            c = fwd ? (c + 1) % n : (c + n - 1) % n;
    }
    gh->gh_Active = c;
    GT_SetGadgetAttrs(g,window,NULL,gh->gh_Kind == MX_KIND ? GTMX_Active : GTCY_Active,c,TAG_DONE);
    GhostDraw(gd,gh);
    *code = c;
    puts_("[bootmenu] refused: ghosted entry\n");
    return gh->gh_Kind == MX_KIND;
}

static VOID CompletePage(struct GlobalData *gd)
{
    AddGList(window,gadgets,-1,-1,NULL);
    RefreshGList(gadgets,window,NULL,-1);
    GT_RefreshWindow(window,NULL);
    GhostRefresh(gd);
    puts_("[bootmenu] page complete\n");
}


/*****************************************************************************/


static VOID MainPage(struct GlobalData *gd)
{
struct NewGadget ng;
UWORD            h1 = BoxH(5,0,0,0), h2 = BoxH(3,0,0,0), y = PageTop(h1 + GAP + h2);

    PreparePage(gd,&ng,MSG_MAIN_TITLE);
    PutText(gd,MSG_MAIN_TOGGLE_INFO,0,SUB_Y,WIDTH,1);

    ng.ng_Width      = COL_W;
    PageButton(gd,BODY_X,MAIN_DOBOOT_ID,MSG_DOBOOT);
    PageButton(gd,COL2_X,MAIN_DOBOOTNS_ID,MSG_DOBOOTNOSTARTUP);

    Box(gd,BODY_X,y,COL_W,h1,MSG_BOX_STARTUP);
    RowButton(gd,MAIN_BOOT_ID,MSG_BOOT);
    RowButton(gd,MAIN_KF_ID,MSG_KF);

    Box(gd,COL2_X,y,COL_W,h1,MSG_BOX_HARDWARE);
    Row(gd);
    ng.ng_GadgetText = MSG_GFX;
    ng.ng_GadgetID   = MAIN_GFX_ID;
    gd->gd_LastAdded = BMCreateGadget(gd,BUTTON_KIND,
                                      GA_Disabled, gd->gd_AvailChips == AC_ORIGINAL,
                                      TAG_DONE);
    RowButton(gd,MAIN_HW_ID,MSG_HW);
    RowButton(gd,MAIN_CPU_ID,MSG_CPU);
    RowButton(gd,MAIN_JOY_ID,MSG_JOY);
    serGad = RowButton(gd,MAIN_SER_ID,MSG_SER);

    y += h1 + GAP;
    Box(gd,BODY_X,y,COL_W,h2,MSG_BOX_DIAG);
#ifndef NO_DIAGNOSTIC
    RowButton(gd,MAIN_DIAG_ID,MSG_DIAG);
#endif
    RowButton(gd,MAIN_HWDIAG_ID,MSG_HWD);
    RowButton(gd,MAIN_CHECK_ID,MSG_CHK);

    Box(gd,COL2_X,y,COL_W,h2,MSG_BOX_SETTINGS);
    RowButton(gd,MAIN_PROF_ID,MSG_PROF);
    RowButton(gd,MAIN_OPTIMAL_ID,MSG_OPTIMAL);

    CompletePage(gd);
    GhostGadget(gd,serGad,!capSerial(),MSG_SER);        /* no serial port */
}


/*****************************************************************************/


static VOID BootPage(struct GlobalData *gd)
{
struct NewGadget  ng;
struct BMNode    *node;
STRPTR            state;

    node = (struct BMNode *)gd->gd_Config->bc_Devices.mlh_Head;
    while (node->bn_Link.ln_Succ)
    {
        node->bn_TempEnabled = node->bn_Enabled;

        state = MSG_BOOT_ENABLED;
        if (!node->bn_TempEnabled)
            state = MSG_BOOT_DISABLED;

        CopyMem(state,node->bn_Info,strlen(state));

        node = (struct BMNode *)node->bn_Link.ln_Succ;
    }

    PreparePage(gd,&ng,MSG_BOOT_TITLE);

    PageButton(gd,USE_X,BOOT_USE_ID,MSG_BOOT_USE);
    PageButton(gd,CANCEL_X,BOOT_CANCEL_ID,MSG_BOOT_CANCEL);

    /* two lists over the full width, their labels above: an active device's line has up to 64 characters. A line is 9
     * high (LAYOUTA_SPACING), so the lists show 9 and 14 whole ones */
    At(BODY_X,PageTop(2 * LTITLE + 85 + 130 + 2 * GAP + CHECKBOX_HEIGHT) + LTITLE);
    ListAt(gd,BODY_W,85);
    ng.ng_Flags      = PLACETEXT_ABOVE | NG_HIGHLABEL;
    ng.ng_GadgetText = MSG_BOOT_DEVICES;
    ng.ng_GadgetID   = BOOT_DEVICES_ID;
    gd->gd_LastAdded = BMCreateGadget(gd,LISTVIEW_KIND,
                                      GTLV_Labels,       &gd->gd_BootDevices,
                                      LAYOUTA_SPACING,   1,
                                      GTLV_ScrollWidth,  18,
                                      GTLV_ShowSelected, NULL,
                                      GTLV_Selected,     0,
                                      TAG_DONE);

    curY            += GAP - 4 + LTITLE;
    ListAt(gd,BODY_W,130);
    ng.ng_Flags      = PLACETEXT_ABOVE | NG_HIGHLABEL;
    ng.ng_GadgetText = MSG_BOOT_ACTIVEDEVICES;
    ng.ng_GadgetID   = BOOT_ACTIVEDEVICES_ID;
    gd->gd_DevicesGad = gd->gd_LastAdded = BMCreateGadget(gd,LISTVIEW_KIND,
                                      GTLV_Labels,       &gd->gd_Config->bc_Devices,
                                      LAYOUTA_SPACING,   1,
                                      GTLV_ScrollWidth,  18,
                                      TAG_DONE);

    curY            += GAP - 4;
    Row(gd);
    CheckAt(gd,WideX(0));
    ng.ng_GadgetText = MSG_BOOT_DISABLECACHES;
    ng.ng_GadgetID   = BOOT_DISABLECACHES_ID;
    gd->gd_DisableCaches = gd->gd_LastAdded = BMCreateGadget(gd,CHECKBOX_KIND,
                                      GTCB_Checked, gd->gd_Config->bc_DisableCaches,
                                      TAG_DONE);

    CompletePage(gd);
}


/*****************************************************************************/


static VOID GfxPage(struct GlobalData *gd)
{
struct NewGadget ng;
BOOL             chips = gd->gd_AvailChips >= AC_ECS;       /* Chip Type too */
UWORD            h = BoxH(0,0,Max(LabelN(gd->gd_DisplayTypes),chips ? LabelN(gd->gd_ChipTypes) : 0),0), y = PageTop(h);

    PreparePage(gd,&ng,MSG_GFX_TITLE);
    PageButton(gd,USE_X,GFX_USE_ID,MSG_GFX_USE);
    PageButton(gd,CANCEL_X,GFX_CANCEL_ID,MSG_GFX_CANCEL);

    Box(gd,chips ? BODY_X : (WIDTH - COL_W) / 2,y,COL_W,h,MSG_GFX_DISP_TYPE);
    MxAt(gd,gd->gd_DisplayTypes,NULL);
    ng.ng_GadgetText = MSG_GFX_DISP_TYPE;
    ng.ng_GadgetID   = GFX_DISPLAYTYPE_ID;
    gd->gd_DisplayTypeGad = gd->gd_LastAdded = BMCreateGadget(gd,MX_KIND,
                                      GTMX_Labels,     &gd->gd_DisplayTypes,
                                      GTMX_Spacing,    MXSP,
                                      GTMX_Active,     gd->gd_Config->bc_Mode,
                                      TAG_DONE);

    if (chips)
    {
        Box(gd,COL2_X,y,COL_W,h,MSG_GFX_CHIP_TYPE);
        MxAt(gd,gd->gd_ChipTypes,NULL);
        ng.ng_GadgetText = MSG_GFX_CHIP_TYPE;
        ng.ng_GadgetID   = GFX_CHIPTYPE_ID;
        gd->gd_ChipTypeGad = gd->gd_LastAdded = BMCreateGadget(gd,MX_KIND,
                                          GTMX_Labels,     &gd->gd_ChipTypes,
                                          GTMX_Spacing,    MXSP,
                                          GTMX_Active,     gd->gd_Config->bc_Chip,
                                          TAG_DONE);
    }

    CompletePage(gd);
}


/*****************************************************************************/


#ifndef NO_DIAGNOSTIC
static VOID DiagnosticPage(struct GlobalData *gd)
{
struct NewGadget  ng;
struct ConfigDev *cd;
char              buf[80];
UBYTE             cnt;
UBYTE             board;
ULONG             i;
ULONG             tag;

    PreparePage(gd,&ng,MSG_DIAG_TITLE);

    ng.ng_LeftEdge   = SAVE_X;
    ng.ng_GadgetText = MSG_CONTINUE;
    ng.ng_GadgetID   = DIAG_CONTINUE_ID;

    BMCreateGadget2(gd,BUTTON_KIND);

    PutText(gd,MSG_DIAG_HDR,82,39,-1,2);

    cd    = NULL;
    cnt   = 0;
    board = 1;
    while (cd = FindConfigDev(cd,-1,-1))
    {
        sprintf(buf,"%7ld%17ld%15ld          %s",board,
                                                 (ULONG)cd->cd_Rom.er_Manufacturer,
                                                 (ULONG)cd->cd_Rom.er_Product,
                                                 (cd->cd_Flags & CDF_BADMEMORY)?MSG_DEFECTIVE:MSG_WORKING);

        PutText(gd,buf,82,cnt*(low ? 9 : 10)+55,-1,1);

        if (!(cd->cd_Rom.er_Type & ERTF_CHAINEDCONFIG))
            board++;

        if (cnt > 28)                   /* 30 lines */
            break;

        cnt++;
    }

    tag = GTBB_Recessed;
    for (i = 0; i < 9; i++)
    {
        /* in the body: on a narrow screen the outer box and the first and the last column are a little narrower */
        UWORD in = i ? 2 : 0, x0 = Max(boxes[i].MinX,BODY_X + in), x1 = boxes[i].MaxX, y1 = boxes[i].MaxY;

        if (x1 > BODY_X + BODY_W - 1 - in)
            x1 = BODY_X + BODY_W - 1 - in;
        if (y1 > BODY_B - 2)
            y1 -= low;
        DrawBevelBox(&screen->RastPort,x0,boxes[i].MinY,
                                       x1-x0+1,
                                       y1-boxes[i].MinY+1,
                                       GT_VisualInfo,  visualInfo,
                                       tag,            TRUE,
                                       TAG_DONE);
        tag = TAG_IGNORE;
    }

    CompletePage(gd);
}
#endif


/*****************************************************************************/



/*****************************************************************************/

/* Hardware Diagnostic (machine reports, level 2): cart/diagrun.c (built into this module) runs the
 * Kickstart extension's probes and writes Diagnostics.txt/.bin on the boot disk; the page lists each
 * part's result in the layout of the Expansion Board Diagnostic page above. Continue returns to the main page. */
static VOID HwDiagPage(struct GlobalData *gd)
{
static STRPTR parts[] = { "Memory", "SCSI Bus", "VIA1", "VIA2", "SCC", "Sound Chip", "ADB", "VIA1 Timer", MSG_HWD_REPORT };
struct NewGadget ng;
UBYTE            res[9];
UWORD            h = BoxH(0,0,0,9), y = PageTop(h);
ULONG            i;

    PreparePage(gd,&ng,MSG_HWD_TITLE);
    diag_run(res);

    ng.ng_LeftEdge   = SAVE_X;
    ng.ng_GadgetText = MSG_CONTINUE;
    ng.ng_GadgetID   = DIAG_CONTINUE_ID;
    gd->gd_LastAdded = BMCreateGadget2(gd,BUTTON_KIND);
    ng.ng_Width      = 136;
    PageButton(gd,WIDTH - USE_X - 136,HWD_FAULT_ID,MSG_FLT);

    Box(gd,125,y,390,h,NULL);                   /* the columns of the Expansion Board Diagnostic's table */
    PutText(gd,MSG_HWD_HDR,146,y + 12,-1,2);
    for (i = 0; i < 9; i++, curY += LINE)
    {
        STRPTR st = res[i] == 1 ? MSG_WORKING + 1 : res[i] == 2 ? MSG_DEFECTIVE : res[i] == 4 ? MSG_HWD_SAVED
                  : res[i] == 5 ? MSG_HWD_NOTSAVED : MSG_HWD_ABSENT;
        PutText(gd,parts[i],146,curY + 7,-1,1);
        PutText(gd,st,338,curY + 7,-1,res[i] == 2 || res[i] == 5 ? 2 : 1);
    }

    CompletePage(gd);
}

/*****************************************************************************/

/* Fault Report (docs/diagnostics.md "Fault report"): the one report file for testers, made from the reports on the boot disk
 * by the list of what may be in it (../../reportfile.c), shown whole; Save writes it to Fault report.txt there. The list's
 * lines are a copy of the text, one longer than the list in pieces, with a node for each */
static struct MinList fltList;
static struct Node   *fltNodes;
static char          *fltText, *fltCopy;
static unsigned int   fltBytes, fltLba;
static ULONG          fltN, fltRoom;

static VOID FaultFree(struct GlobalData *gd)
{
    if (fltNodes)
        FreeMem(fltNodes,fltN * sizeof(struct Node));
    if (fltCopy)
        FreeMem(fltCopy,fltRoom);
    if (fltText)
        FreeMem(fltText,RF_BYTES + 1);                      /* diagrun.c fault_make */
    fltNodes = NULL;
    fltCopy  = fltText = NULL;
}

/* the lines of w characters at most: counted with d NULL, else copied to d with their nodes */
static ULONG FaultLines(struct GlobalData *gd, char *d, ULONG w)
{
char *s = fltText;
ULONG n = 0, k;

    while (*s)
    {
        for (k = 0; s[k] && s[k] != '\n' && k < w; k++)
            ;
        if (k == w && s[k] && s[k] != '\n')               /* at the last blank, if there is one */
        {
            while (k && s[k - 1] != ' ')
                k--;
            if (!k)
                k = w;
        }
        if (d)
        {
            fltNodes[n].ln_Name = d;
            CopyMem(s,d,k);
            d[k] = 0;
            d   += k + 1;
            AddTail((struct List *)&fltList,&fltNodes[n]);
        }
        n++;
        s += k;
        if (*s == '\n')
            s++;
    }
    return n;
}

static __attribute__((noinline)) VOID FaultPage(struct GlobalData *gd)
{
struct NewGadget ng;
ULONG            w = (BODY_W - 18 - 12) / 8;                /* the scroller, the borders */

    FaultFree(gd);
    NewList((struct List *)&fltList);
    PreparePage(gd,&ng,MSG_FLT_TITLE);
    if ((fltText = fault_make(&fltBytes,&fltLba)))
    {
        fltN     = FaultLines(gd,NULL,w);
        fltRoom  = fltBytes + fltN + 1;
        fltNodes = AllocMem(fltN * sizeof(struct Node),MEMF_PUBLIC | MEMF_CLEAR);
        fltCopy  = AllocMem(fltRoom,MEMF_PUBLIC);
        if (fltNodes && fltCopy)
            FaultLines(gd,fltCopy,w);
        else
            FaultFree(gd);
    }
    if (fltText)
        PageButton(gd,USE_X,FLT_SAVE_ID,MSG_SAVE);
    else
        InfoLine(gd,MSG_FLT_NOTMADE,INFO_Y,2);
    PageButton(gd,CANCEL_X,FLT_CANCEL_ID,MSG_GFX_CANCEL);

    At(BODY_X,LIST_Y);
    ListAt(gd,BODY_W,(BODY_B - LIST_Y - 4) / 8 * 8 + 4);
    ng.ng_GadgetID   = FLT_LIST_ID;
    gd->gd_LastAdded = BMCreateGadget(gd,LISTVIEW_KIND,
                                      GTLV_Labels,     &fltList,
                                      GTLV_ReadOnly,   TRUE,
                                      GTLV_ScrollWidth,18,
                                      TAG_DONE);
    CompletePage(gd);
}

/*****************************************************************************/

/* Full Check (docs/diagnostics.md "Full check"): Restart sets the report table's one-shot flag (report.h
 * RPT_F_CHECK_ONCE, the table in the block before the settings block, its checksum long [127] =
 * ~sum of [0..126]) and restarts the Mac through its ROM (ShutDownMgr.a ShutRestart: JMP to ROMBase
 * $40800000 + $0A) with caches, MMU and VBR as at a reset and low memory $0-$FFFF cleared, so that
 * the ROM starts cold; stage 2 then runs the Mac part of the check before AmigaOS starts.
 * The MMU goes off as stage 2's takeover turned it on (stage2.S mmu_switch), backwards: tables built
 * in the boot tables' area (../../memmap.h; only a ColdReboot uses them, and none follows) map the
 * handoff page at $F7F000 and at its physical address; bm_tables builds them in supervisor mode,
 * written where the full tables map that area: its fast RAM address while the boot tables are lent
 * to fast RAM (memmap.h mm_boot_w), which the 24-bit user tables (CPU Options) do not map. Then
 * bm_macrestart copies the switch to the handoff
 * page's MM_STUB and jumps there; the switch loads those tables, goes on at the page's physical
 * address and turns translation off. Then the ROM's vectors, saved by stage 2 at MM_ROMVEC, go back to
 * $0: the ROM's restart code takes exceptions through low memory. bm_rs: root table (physical), the
 * switch's second half at its physical address, the saved vectors (physical). */
ULONG bm_rs[3];
extern VOID bm_restart(VOID);
__asm__(
"	.globl	bm_restart\n"
"bm_restart:\n"                                /* exec Supervisor (LVO -30): a5 = the code */
"	move.l	4.w,%a6\n"
"	lea	bm_macrestart(%pc),%a5\n"
"	jsr	-30(%a6)\n"
"	rts\n"
"bm_macrestart:\n"
"	ori.w	#0x0700,%sr\n"
"	jsr	bm_tables\n"
"	movem.l	bm_rs,%d2/%a1-%a2\n"
"	moveq	#5,%d1\n"                       /* a PTEST: qemu (target/m68k helper.c HELPER(ptest)) */
"	movec	%d1,%dfc\n"                     /* clears its fault status there; after an MMU fault */
"	suba.l	%a0,%a0\n"                      /* (the write trap) it keeps the ATC bit for later bus */
"	ptestr	(%a0)\n"                        /* errors, which the ROM's slot probing then misreads */
"	move.b	#0x7F,0x50F01C00\n"            /* VIA1 IER: all off */
"	move.b	#0x7F,0x50F03C00\n"            /* VIA2 IER */
"	bclr	#6,0x50F00400\n"                /* VIA1 PB6 an input again, as after a reset: the GLUE's */
"	bset	#6,0x50F00000\n"                /* Mac interrupt mapping, not stage 2's A/UX one */
"	cpusha	%bc\n"
"	moveq	#0,%d0\n"
"	movec	%d0,%cacr\n"
"	cinva	%bc\n"
"	lea	bm_switch(%pc),%a0\n"            /* the switch -> MM_STUB */
"	move.l	#0x00F7FF00,%a3\n"
"	move.w	#(bm_switch_end - bm_switch) / 2 - 1,%d1\n"
"1:	move.w	(%a0)+,(%a3)+\n"
"	dbra	%d1,1b\n"
"	jmp	0x00F7FF00\n"
"	.globl	bm_switch, bm_switch_off\n"
"bm_switch:\n"
"	movec	%d2,%urp\n"
"	movec	%d2,%srp\n"
"	pflusha\n"
"	nop\n"
"	jmp	(%a1)\n"                         /* the same page at its physical address */
"bm_switch_off:\n"
"	moveq	#0,%d0\n"
"	movec	%d0,%tc\n"
"	pflusha\n"
"	nop\n"
"	movec	%d0,%itt0\n"
"	movec	%d0,%itt1\n"
"	movec	%d0,%dtt0\n"
"	movec	%d0,%dtt1\n"
"	movec	%d0,%vbr\n"
"	move.l	#0x10000,%a0\n"                /* low memory cleared: the ROM starts cold (SysEqu.a */
"2:	clr.l	-(%a0)\n"                       /* WarmStart $CFC is AmigaOS data now) */
"	cmpa.l	#0,%a0\n"
"	bne.s	2b\n"
"	move.w	#255,%d1\n"                     /* the ROM's vectors back to $0 */
"3:	move.l	(%a2)+,(%a0)+\n"
"	dbra	%d1,3b\n"
"	move.l	#0x40800000,%a0\n"
"	jmp	0x0A(%a0)\n"
"bm_switch_end:\n");
extern char bm_switch[], bm_switch_off[];

VOID bm_tables(VOID)
{
const struct mm_rec *r = (const struct mm_rec *)MM_REC_ADDR;
ULONG b = r->block, page = b + (MM_HANDOFF - MM_BLOCK);
struct mm_tab t;

    mm_tab_init(&t,mm_boot_w(r),b + (MM_BOOT_TAB - MM_BLOCK),MM_FULL_TAB - MM_BOOT_TAB);
    mm_map(&t,MM_HANDOFF,page,0x1000,MM_WT);
    mm_map(&t,page,page,0x1000,MM_WT);
    bm_rs[0] = t.p;
    bm_rs[1] = page + (MM_STUB - MM_HANDOFF) + ((ULONG)bm_switch_off - (ULONG)bm_switch);
    bm_rs[2] = b + (MM_ROMVEC - MM_BLOCK);
}

static __attribute__((noinline)) VOID FullCheckPage(struct GlobalData *gd, STRPTR note)
{
static STRPTR    text[] = { MSG_CHK_TEXT1, MSG_CHK_TEXT2, NULL, MSG_CHK_TEXT3, NULL, NULL };
struct NewGadget ng;
UWORD            i, y = PageTop(7 * 12) + 7;        /* these lines and the note, 12 apart */

    PreparePage(gd,&ng,MSG_CHK_TITLE);
    for (i = 0; i < 6; i++, y += 12)
        if (text[i])
            PutText(gd,text[i],0,y,WIDTH,1);
    if (note)
        PutText(gd,note,0,y,WIDTH,2);

    PageButton(gd,USE_X,CHECK_RESTART_ID,MSG_CHK_RESTART);
    PageButton(gd,CANCEL_X,CHECK_CANCEL_ID,MSG_GFX_CANCEL);

    CompletePage(gd);
}

static __attribute__((noinline)) VOID FullCheckRestart(struct GlobalData *gd)
{
ULONG tab[128], s = 0, i;
volatile ULONG *rec = (volatile ULONG *)MM_REC_ADDR;

    if (!HWINFO[23] || rec[0] != MM_MAGIC || bmc->disk_io(0,HWINFO[23] - 1,1,tab) || tab[0] != 0x52505454)   /* 'RPTT' */
    {
        FullCheckPage(gd,MSG_CHK_NOTAB);
        return;
    }
    tab[3] |= 2;                                /* RPT_F_CHECK_ONCE */
    for (i = 0; i < 127; i++)
        s += tab[i];
    tab[127] = ~s;
    if (bmc->disk_io(1,HWINFO[23] - 1,1,tab))
    {
        FullCheckPage(gd,MSG_CHK_NOTAB);
        return;
    }
    puts_("[bootmenu] Full Check: Mac restart\n");
    bm_restart();
}

/*****************************************************************************/

/* aos68kmac additions: Hardware Options, Joystick Options and Serial Options. They edit the
 * cartridge's settings in the handoff page HWINFO ($F7F000, stage2.c / bootcfg.h / cart/vecs.c
 * boot_settings), which a ColdReboot keeps; like the Display Options above they take effect with the
 * ColdReboot that ends this menu. "Save" also writes them to the settings block of the boot disk
 * (bootcfg.h, HWINFO[23] = its LBA) through macscsi.device, where stage 2 reads them at Mac startup. */

#define HW_MAGIC 0x414F5348
#define DM_MAX 11                          /* video mode list and packing as bootcfg.h DM() */
#define DM_W(m) ((m) >> 20)
#define DM_H(m) (((m) >> 8) & 0xFFF)
#define DM_D(m) ((m) & 0xFF)
#define HW_DM_SLOT(i) ((i) < 4 ? 44 + (i) : 56 + (i) - 4)

static STRPTR chipLabels[]    = { MSG_HW_ORIGINAL, MSG_HW_ECS, MSG_HW_AGA, MSG_HW_CD32, MSG_HW_CHUNKY, NULL };
static STRPTR chipAuto[7], p96Auto[4], drivesAuto[6], layerAuto[4], layoutAuto[5], consoleAuto[4], baudAuto[14];
static char   autoText[12][AUTO_TEXT], serAutoText[AUTO_TEXT], midiAutoText[AUTO_TEXT], portAutoText[AUTO_TEXT];
static STRPTR paulaLabels[]   = { MSG_DISABLED, MSG_HW_MINIMUM, MSG_HW_STANDARD, MSG_HW_MAXIMUM, NULL };
static STRPTR paulaAuto[6], midiAuto[6], portAuto[4], updAuto[4], agnusAuto[4], cdAuto[4];
static STRPTR cdLabels[]      = { MSG_HW_CDMAC, MSG_HW_CDDRIVE, NULL };   /* HWINFO[17] bit 5: who plays a CD's audio tracks (cd32/cdda.h) */
static STRPTR agnusLabels[]   = { MSG_GFX_PAL, MSG_GFX_NTSC, NULL };   /* HWINFO[17] bit 2: Agnus PAL 0, NTSC 1 */
static STRPTR updLabels[]     = { MSG_HW_EVERY, MSG_HW_EVERY2, NULL };   /* HWINFO[14] render divisor 1, 2; Automatic 3 (autocfg.h UPD_AUTO) */
static STRPTR chipDispLabels[] = { MSG_HW_MAIN, MSG_HW_SECOND, NULL };   /* HWINFO[17] bit 6: the Mac's display with the chip set's picture (s2video.c) */
static STRPTR midiLabels[]    = { MSG_SER_NONE, MSG_SER_05MHZ, MSG_SER_1MHZ, MSG_SER_2MHZ, NULL };   /* HWINFO[48] bits 16-19 */
static STRPTR portLabels[]    = { MSG_SER_MODEM, MSG_SER_PRINTER, NULL };                             /* HWINFO[48] bit 20 */
static STRPTR enableLabels[]  = { MSG_ENABLED, MSG_DISABLED, NULL };
static STRPTR layerLabels[]   = { MSG_DISABLED, MSG_ENABLED, NULL };
static STRPTR layoutLabels[]  = { MSG_JOY_1BUTTON, MSG_JOY_2BUTTONS, MSG_JOY_CD32, NULL };
static STRPTR padLabels[]     = { MSG_JOY_PORT2, MSG_JOY_PORT1, MSG_JOY_STICK3, MSG_JOY_STICK4, NULL };   /* HWINFO[17] bits 10-11 */
static STRPTR secondLabels[]  = { MSG_SER_NONE, MSG_JOY_PORT1, MSG_JOY_STICK3, MSG_JOY_STICK4, NULL };    /* HWINFO[17] bits 14-15 */
static STRPTR baudLabels[]    = { "110", "300", "600", "1200", "2400", "4800", "9600", "14400", "19200", "28800", "38400", "57600", NULL };
static const UBYTE baudIndex[12] = { 1, 2, 3, 4, 5, 6, 0, 7, 8, 9, 10, 11 };   /* HWINFO[48] bits 8-15 per label (devices/serial.c) */
static STRPTR joyFunctions[11] = { "Up", "Down", "Left", "Right", "Red", "Blue", "Green", "Yellow", "Play", "Forward", "Reverse" };
static const UBYTE keysKeypad[11] = { 0x5B, 0x57, 0x56, 0x58, 0x31, 0x52, 0x4C, 0x41, 0x23, 0x45, 0x4E };   /* raw ADB codes */
static const UBYTE keysCursor[11] = { 0x3E, 0x3D, 0x3B, 0x3C, 0x31, 0x7C, 0x4C, 0x41, 0x23, 0x45, 0x4E };

static struct Gadget *ourGad[9];
static STRPTR         dmLabels[DM_MAX + 3];
static ULONG          dmModes[DM_MAX + 2];
static char           dmText[DM_MAX][24];
static struct Gadget *joyListGad;
static UBYTE          joyKeys[11];
static LONG           joySel = -1;
static struct MinList joyList;
static struct Node    joyNodes[11];
static char           joyText[11][36];

static BOOL  hwValid(void) { return HWINFO[0] == HW_MAGIC && HWINFO[1] >= 3; }

/* the capability table (caps.h), or NULL: none handed over (qemu -kernel bench) */
static volatile ULONG *Caps(void)
{
volatile ULONG *c = BMC_HAS(caps) ? (volatile ULONG *)bmc->caps : NULL;

    return c && c[CAPS_ID] == CAPS_MAGIC && c[CAPS_VER] >= 1 ? c : NULL;
}

/* aos68kmac: Automatic, for every page (docs/bootmenu.md "Ghosting and Automatic"; autocfg.h). Every
 * setting has an entry "Automatic (<what it resolves to on this machine>)" first; the automatic mask
 * in HWX[2] holds one bit per setting (AUTO_*), and HWINFO/HWX hold the resolved value. A manual
 * choice clears the bit of its setting; Optimal Settings sets every bit. */
static BOOL  hwxValid(VOID) { return HWX[0] == HWX_MAGIC; }
static ULONG AutoMask(VOID) { return hwxValid() ? HWX[2] : 0; }
static VOID  HwxInit(VOID)
{
    if (!hwxValid())
    {
        HWX[0] = HWX_MAGIC; HWX[1] = 1; HWX[2] = 0; HWX[3] = PAULA_MINIMUM;
    }
}
/* "Automatic (resolved)" into buf (AUTO_TEXT bytes) */
static STRPTR AutoText(char *buf, STRPTR resolved)
{
    sprintf(buf,MSG_AUTO,resolved);
    puts_("[bootmenu] entry: ");
    puts_(buf);
    puts_("\n");
    return buf;
}
/* out: AutoText(buf, resolved), then labels; NULL-terminated */
static STRPTR *AutoLabels(STRPTR *out, STRPTR *labels, STRPTR resolved, char *buf)
{
ULONG i;

    out[0] = AutoText(buf,resolved);
    for (i = 0; labels[i]; i++)
        out[i + 1] = labels[i];
    out[i + 1] = NULL;
    return out;
}
/* the entry to show for setting bit with manual value index value */
static ULONG AutoActive(ULONG bit, ULONG value) { return (AutoMask() & bit) ? 0 : value + 1; }
/* the entry chosen: -1 = Automatic (bit set), else the manual value index (bit cleared) */
static LONG  AutoTake(ULONG bit, ULONG active)
{
    HwxInit();
    if (!active)
    {
        HWX[2] |= bit;
        return -1;
    }
    HWX[2] &= ~bit;
    return (LONG)active - 1;
}
/* the automatic settings' resolved values into HWINFO and HWX (one copy: called from every page's Use) */
static __attribute__((noinline)) VOID AutoResolve(VOID)
{
    if (hwxValid())
        auto_apply((const volatile unsigned int *)Caps(),HWX[2],(volatile unsigned int *)HWINFO,(volatile unsigned int *)HWX);
}

/* what the capability table says this machine lacks (no table: nothing) */
static BOOL capVideo(VOID)  { volatile ULONG *c = Caps(); return !c || c[CAPS_VIDEO] != 0; }
static BOOL capSerial(VOID) { volatile ULONG *c = Caps(); return !c || c[CAPS_SERIAL] != 0; }

#ifndef RELEASE
static VOID CapsLog(VOID)
{
volatile ULONG *c = Caps();
static const UBYTE f[] = { CAPS_MACH, CAPS_CPU, CAPS_FPU, CAPS_MMU, CAPS_RAM, CAPS_VRAM, CAPS_SND, CAPS_SNDBITS,
                           CAPS_VIDEO, CAPS_DEPTHS, CAPS_NET, CAPS_SERIAL, CAPS_FLOPPY, CAPS_SCSI, CAPS_SCSITYPES, CAPS_SCSINET };
char  b[16];
ULONG i;

    puts_("[bootmenu] capabilities:");
    if (!c)
        puts_(" none handed over");
    for (i = 0; c && i < sizeof(f); i++)
    {
        sprintf(b," %lx",c[f[i]]);
        puts_(b);
    }
    puts_("\n");
}
#endif
static ULONG hwChip(void)  { ULONG c = HWINFO[17] & 27; return c == 19 ? 4 : c == 11 ? 3 : (c & 3) ? (c & 3) - 1 : (ULONG)chip_set; }
static ULONG hwDisplay(void)    /* Display Mode labels from the loader's list; -> active label */
{
ULONG i, n = 2, act = 1, m;

    dmLabels[0] = AutoText(autoText[2],MSG_HW_MACMODE);   /* autocfg.h: the mode the ROM chose from the monitor sense lines */
    dmModes[0] = 0;
    dmLabels[1] = MSG_HW_MACMODE;
    dmModes[1] = 0;
    for (i = 0; HWINFO[1] >= 4 && i < DM_MAX && (m = HWINFO[HW_DM_SLOT(i)]); i++, n++)
    {
        sprintf(dmText[i], "%ldx%ld %ld Bit", (LONG)DM_W(m), (LONG)DM_H(m), (LONG)DM_D(m));
        dmLabels[n] = dmText[i];
        dmModes[n] = m;
        if (m == HWINFO[41])
            act = n;
    }
    dmLabels[n] = NULL;
    return (AutoMask() & AUTO_DISPLAY) ? 0 : act;
}

/* Memory Options: the cartridge's memory figures (cart/vecs.c struct mem_info, same layout, filled by
 * add_fast_ram) and the fast RAM limit HWINFO[18] ($FFFFFFFF all, 0 chip RAM only, else bytes, exec's
 * $C00000 memory counted first: vecs.c patch_extmem). Choices: Maximum (all fast RAM the reserved
 * ranges leave), two tiers below it (the largest power of two not above half and not above a quarter
 * of the maximum, each at least 1 MB, equal tiers merged), Custom (512 KB steps below 4 MB, 1 MB
 * steps above, up to the maximum) and Chip Only. */
struct mem_info
{
    ULONG ram_n, ram_lo[8], ram_sz[8], ram_map[8];
    ULONG fb_lo, fb_hi;
    ULONG n, lo[16], hi[16], used[16];
    ULONG fast_max, fast_used;
    ULONG part_n, part_lo[32], part_hi[32], part_kind[32];  /* physical, kinds as memName */
};

#define MEM_LINES 72
#define MEM_TIER_MIN 0x00100000
static BOOL           hwKept;               /* Hardware Options choices kept over Memory Options */
static ULONG          hwKeep[8];
static struct MinList memList;
static struct Node    memNodes[MEM_LINES];
static char           memText[MEM_LINES][52];
static ULONG          memN;
static STRPTR         memLabels[7];
static char           memLabelText[3][24];
static ULONG          memVal[6];            /* HWINFO[18] per choice; memCustom: the slider's value */
static ULONG          memCustom, memChip, memLevels, memLevel;
/* Chip RAM: HWINFO[17] bits 29-31 (boot/memmap.h mm_chip_bytes: 0 = 2 MB, 1 512 KB .. 5 8 MB), laid out
 * again by the next ColdReboot (cart/vecs.c relayout) */
static STRPTR         chipRamLabels[] = { MSG_MEM_CHIP512, MSG_MEM_CHIP1, MSG_MEM_CHIP2, MSG_MEM_CHIP4, MSG_MEM_CHIP8, NULL };
static const ULONG    chipRamSize[] = { 0x00080000, 0x00100000, 0x00200000, 0x00400000, 0x00800000 };
static STRPTR         chipRamAuto[7];
static char           chipRamText[AUTO_TEXT];
/* Picasso96 Memory: HWX[7] bits 0-2 (boot/memmap.h mm_p96_bytes: 0, 1 the video RAM only,
 * 2 + 1 MB .. 5 + 8 MB of system RAM as board memory), laid out by the next ColdReboot */
static STRPTR         p96MemLabels[] = { MSG_MEM_P96NONE, MSG_MEM_P96PLUS1, MSG_MEM_P96PLUS2, MSG_MEM_P96PLUS4, MSG_MEM_P96PLUS8, NULL };
static STRPTR         p96MemAuto[7];
static char           p96MemText[AUTO_TEXT];
/* Disk Cache: HWX[7] bit 9, 1 off (diskcache/diskcache.c), used at the next start */
static STRPTR         diskCacheLabels[] = { MSG_MEM_ON, MSG_MEM_OFF, NULL };

static VOID MemSize(char *out, ULONG b)     /* "57.75 MB", "512 KB" */
{
static STRPTR frac[4] = { "", "25", "5", "75" };

    if (b >= 0x00100000 && !(b & 0x000FFFFF))
        sprintf(out, MSG_MEM_MB, b >> 20);
    else if (b >= 0x00100000 && !(b & 0x0003FFFF))
        sprintf(out, MSG_MEM_MBFRAC, b >> 20, frac[(b >> 18) & 3]);
    else
        sprintf(out, MSG_MEM_KB, b >> 10);
}

static ULONG MemStep(ULONG i)               /* Custom: 512 KB .. 3.5 MB, then 4 MB, 5 MB, ... */
{
    return i < 7 ? (i + 1) << 19 : (i - 3) << 20;
}

static ULONG MemValue(ULONG i)              /* the last level is the maximum itself */
{
    return i + 1 >= memLevels ? MEMINFO->fast_max : MemStep(i);
}

static ULONG MemLevelOf(ULONG v)
{
ULONG i = 0;

    while (i + 1 < memLevels && MemValue(i + 1) <= v)
        i++;
    return i;
}

static ULONG MemPow2(ULONG v)               /* largest power of two not above v (0 for 0) */
{
ULONG p = 1;

    if (!v)
        return 0;
    while (p <= v / 2)
        p <<= 1;
    return p;
}

static VOID MemSummary(char *out)           /* the setting in effect, for Hardware Options */
{
ULONG l = hwValid() ? HWINFO[18] : 0xFFFFFFFF;

    if (AutoMask() & AUTO_MEMORY)
        sprintf(out, MSG_AUTO, MSG_HW_MAXIMUM);
    else if (l == 0xFFFFFFFF || (MEMINFO->fast_max && l >= MEMINFO->fast_max))
        strcpy(out, MSG_HW_MAXIMUM);
    else if (!l)
        strcpy(out, MSG_HW_CHIPONLY);
    else
        MemSize(out, l);
}

static VOID MemLine(struct GlobalData *gd, STRPTR fmt, STRPTR a, STRPTR s, STRPTR name)
{
    if (memN >= MEM_LINES)
        return;
    sprintf(memText[memN], fmt, a, s, name);
    memNodes[memN].ln_Name = memText[memN];
    AddTail((struct List *)&memList, &memNodes[memN]);
    memN++;
}

/* the listview lines: the Mac's RAM ranges, the totals, then every part of that RAM by address */
static VOID MemFill(struct GlobalData *gd)
{
struct mem_info *m = MEMINFO;
ULONG  plo[MEM_LINES], phi[MEM_LINES], t, total = 0, i, j, k, n = 0;
STRPTR pname[MEM_LINES], tn;
char   a[24], s[16], name[16];
static STRPTR memName[] = { MSG_MEM_RESERVED, MSG_MEM_CHIP, MSG_MEM_FAST, MSG_MEM_NOTUSED, MSG_MEM_EXTENSION,
                            MSG_MEM_MMU, MSG_MEM_HANDOFF, MSG_MEM_KICKSTART, MSG_MEM_FB, MSG_MEM_NOTMAPPED, MSG_MEM_P96 };

#define PART(l, h, nm) do { if ((h) > (l) && n < MEM_LINES) { plo[n] = (l); phi[n] = (h); pname[n] = (nm); n++; } } while (0)
    NewList((struct List *)&memList);
    memN = 0;
    for (i = 0; i < m->ram_n && i < 8; i++)
    {
        sprintf(a, MSG_MEM_RANGEFMT, m->ram_lo[i], m->ram_lo[i] + m->ram_sz[i] - 1);
        MemSize(s, m->ram_sz[i]);
        sprintf(name, MSG_MEM_RANGE, i + 1);
        MemLine(gd,MSG_MEM_MAPLINE, a, s, name);
        total += m->ram_sz[i];
    }

    /* the parts of the physical RAM, from the cartridge's layout (memmap.h, cart/vecs.c
     * add_fast_ram): chip RAM, the block (extension, MMU tables, handoff block, Kickstart), fast
     * RAM in use and not used, a frame buffer in RAM, RAM not mapped */
    for (i = 0; i < m->part_n && i < 32; i++)
        PART(m->part_lo[i], m->part_hi[i], memName[m->part_kind[i] < 11 ? m->part_kind[i] : 0]);
    for (i = 1; i < n; i++)                  /* by address */
        for (j = i; j > 0 && plo[j - 1] > plo[j]; j--)
        {
            t = plo[j]; plo[j] = plo[j - 1]; plo[j - 1] = t;
            t = phi[j]; phi[j] = phi[j - 1]; phi[j - 1] = t;
            tn = pname[j]; pname[j] = pname[j - 1]; pname[j - 1] = tn;
        }
#undef PART

    MemSize(s, total);
    MemLine(gd,MSG_MEM_SUMLINE, MSG_MEM_TOTAL, s, "");
    MemSize(s, SysBase->MaxLocMem);
    MemLine(gd,MSG_MEM_SUMLINE, MSG_MEM_CHIP, s, "");
    MemSize(s, m->fast_used);
    MemLine(gd,MSG_MEM_SUMLINE, MSG_MEM_FAST, s, "");
    if (m->fast_max > m->fast_used)
    {
        MemSize(s, m->fast_max - m->fast_used);
        MemLine(gd,MSG_MEM_SUMLINE, MSG_MEM_NOTUSED, s, "");
    }
    t = total - SysBase->MaxLocMem - m->fast_max;
    MemSize(s, t);
    MemLine(gd,MSG_MEM_SUMLINE, MSG_MEM_RESERVED, s, "");
    MemLine(gd,MSG_MEM_SUMLINE, "", "", "");
    for (k = 0; k < n; k++)
    {
        sprintf(a, MSG_MEM_RANGEFMT, plo[k], phi[k] - 1);
        MemSize(s, phi[k] - plo[k]);
        MemLine(gd,MSG_MEM_MAPLINE, a, s, pname[k]);
    }
}

/* the choices from the maximum; -> the active one for HWINFO[18] */
static ULONG MemChoices(VOID)
{
ULONG max = MEMINFO->fast_max, t1, t2, l, i, n = 0, act;

    MemSize(memLabelText[2], max);
    sprintf(memLabelText[0], MSG_MEM_MAXIMUM, memLabelText[2]);
    memLabels[n] = memLabelText[0]; memVal[n++] = 0xFFFFFFFF;
    t1 = MemPow2(max / 2);
    t2 = MemPow2(max / 4);
    if (t1 >= MEM_TIER_MIN && t1 < max)
    {
        MemSize(memLabelText[1], t1);
        memLabels[n] = memLabelText[1]; memVal[n++] = t1;
    }
    if (t2 >= MEM_TIER_MIN && t2 < t1)
    {
        MemSize(memLabelText[2], t2);
        memLabels[n] = memLabelText[2]; memVal[n++] = t2;
    }
    memCustom = n;
    memLabels[n] = MSG_MEM_CUSTOM; memVal[n++] = 0;
    memChip = n;
    memLabels[n] = MSG_HW_CHIPONLY; memVal[n++] = 0;
    memLabels[n] = NULL;

    for (memLevels = 0; MemStep(memLevels) < max; memLevels++)
        ;
    if (max)
        memLevels++;                         /* the maximum itself */

    l = hwValid() ? HWINFO[18] : 0xFFFFFFFF;
    act = memCustom;
    if (l == 0xFFFFFFFF || (max && l >= max))
        act = 0;
    else if (!l)
        act = memChip;
    for (i = 1; i < memCustom; i++)
        if (l == memVal[i])
            act = i;
    memLevel = MemLevelOf(act == memCustom ? l : act == 0 || act == memChip ? max : l);
    for (i = n + 1; i > 0; i--)              /* Automatic first (autocfg.h: Maximum) */
    {
        memLabels[i] = memLabels[i - 1];
        if (i <= n)
            memVal[i] = memVal[i - 1];
    }
    memLabels[0] = AutoText(autoText[3],MSG_HW_MAXIMUM); memVal[0] = 0xFFFFFFFF;
    memCustom++; memChip++;
    return (AutoMask() & AUTO_MEMORY) ? 0 : act + 1;
}

static UWORD memSizeX, memSizeY;            /* its place (MemPage) */
static VOID MemShowSize(struct GlobalData *gd)
{
char s[16], t[16];

    s[0] = 0;
    if (memLevels)
        MemSize(s, MemValue(memLevel));
    sprintf(t,narrow ? "%-10s" : "%-14s",(ULONG)s);             /* the spaces clear the last text */
    PutText(gd,t,memSizeX,memSizeY,-1,1);
}
static ULONG hwBaud(void)  { ULONG i, b = (HWINFO[48] >> 8) & 0xFF; for (i = 0; i < 12; i++) if (baudIndex[i] == b) return i; return 6; }

static VOID KeyName(UBYTE k, char *out)     /* raw ADB key code -> name */
{
static const char ch[] = "ASDFHGZXCV?BQWERYT123465=97-80]OU[IP?LJ'K;\\,/NM.";
STRPTR s = NULL;

    if (k < 0x30 && ch[k] != '?') { out[0] = ch[k]; out[1] = 0; return; }
    if (k >= 0x52 && k <= 0x59) { sprintf(out, "Keypad %ld", (LONG)(k - 0x52)); return; }
    switch (k)
    {
        case 0x24: s = "Return"; break;          case 0x30: s = "Tab"; break;
        case 0x31: s = "Space"; break;           case 0x32: s = "`"; break;
        case 0x33: s = "Delete"; break;          case 0x35: s = "Esc"; break;
        case 0x38: s = "Shift"; break;           case 0x39: s = "Caps Lock"; break;
        case 0x3A: s = "Option"; break;          case 0x3B: s = "Left"; break;
        case 0x3C: s = "Right"; break;           case 0x3D: s = "Down"; break;
        case 0x3E: s = "Up"; break;              case 0x41: s = "Keypad ."; break;
        case 0x43: s = "Keypad *"; break;        case 0x45: s = "Keypad +"; break;
        case 0x47: s = "Clear"; break;           case 0x4B: s = "Keypad /"; break;
        case 0x4C: s = "Keypad Enter"; break;    case 0x4E: s = "Keypad -"; break;
        case 0x51: s = "Keypad ="; break;        case 0x5B: s = "Keypad 8"; break;
        case 0x5C: s = "Keypad 9"; break;        case 0x72: s = "Help"; break;
        case 0x73: s = "Home"; break;            case 0x74: s = "Page Up"; break;
        case 0x75: s = "Del"; break;             case 0x77: s = "End"; break;
        case 0x79: s = "Page Down"; break;       case 0x7B: s = "Right Shift"; break;
        case 0x7C: s = "Right Option"; break;    case 0x7D: s = "Right Control"; break;
        case 0x7A: s = "F1"; break;              case 0x78: s = "F2"; break;
        case 0x63: s = "F3"; break;              case 0x76: s = "F4"; break;
        case 0x60: s = "F5"; break;              case 0x61: s = "F6"; break;
        case 0x62: s = "F7"; break;              case 0x64: s = "F8"; break;
        case 0x65: s = "F9"; break;              case 0x6D: s = "F10"; break;
        case 0xFF: s = "None"; break;
    }
    if (s) strcpy(out, s);
    else sprintf(out, "Key %lx", (ULONG)k);
}

static VOID JoyRefreshList(struct GlobalData *gd)
{
char  key[20];
ULONG i;

    if (joyListGad)
        GT_SetGadgetAttrs(joyListGad,window,NULL,GTLV_Labels,~0,TAG_DONE);
    NewList((struct List *)&joyList);
    for (i = 0; i < 11; i++)
    {
        if ((LONG)i == joySel)
            strcpy(key, MSG_JOY_PRESSKEY);
        else
            KeyName(joyKeys[i], key);
        sprintf(joyText[i], "%-10s %s", joyFunctions[i], key);
        joyNodes[i].ln_Name = joyText[i];
        AddTail((struct List *)&joyList, &joyNodes[i]);
    }
    if (joyListGad)
        GT_SetGadgetAttrs(joyListGad,window,NULL,GTLV_Labels,&joyList,TAG_DONE);
}

static VOID OurButtons(struct GlobalData *gd, UWORD useID)
{
    PageButton(gd,USE_X,useID,MSG_GFX_USE);
    PageButton(gd,SAVE_X,useID + 1,MSG_SAVE);
    PageButton(gd,CANCEL_X,useID + 2,MSG_GFX_CANCEL);
}

static VOID HwInfo(struct GlobalData *gd, ULONG chip);
static VOID HwPage(struct GlobalData *gd)
{
struct NewGadget ng;
ULONG dact, pact, lact, lghost, cact;
BOOL  two = hwxValid() && HWX[BRD_COUNT];                  /* stage 2 found a further display (boards.h) */
UWORD h1 = Max(BoxH(0,1,6,0),LTITLE + BoxH(0,two ? 3 : 2,3,0));   /* Chip Set, Display */
UWORD h2 = Max(LTITLE + BoxH(0,1,5,0),BoxH(3,0,0,1));      /* Sound, Memory and Drives */
UWORD gap = two && !low ? 6 : GAP;                         /* the row of Chip Set Display fills the page's height */
UWORD hl = h1, y;                                          /* the left column's upper box */
char  sum[AUTO_TEXT];

    if (two && low)                                        /* no room for two rows of boxes: each column its own heights */
    {
        hl  = BoxH(0,1,6,0);
        h2 += hl;                                          /* the body less a gap */
    }
    else
        h2 += h1;
    y = PageTop(h2 + gap);

    dact = hwDisplay();
    cact = hwKept ? hwKeep[0] : AutoActive(AUTO_CHIPSET,hwChip());
    PreparePage(gd,&ng,MSG_HW_TITLE);
    OurButtons(gd,HW_USE_ID);

    Box(gd,BODY_X,y,COL_W,hl,MSG_HW_CHIPSET);
    AutoLabels(chipAuto,chipLabels,chipLabels[BMC_HAS(chip_default) && bmc->chip_default <= 2 ? bmc->chip_default : 2],autoText[0]);
    MxAt(gd,chipAuto,NULL);
    ng.ng_GadgetText = MSG_HW_CHIPSET;
    ng.ng_GadgetID   = HW_CHIPSET_ID;
    ourGad[0] = gd->gd_LastAdded = BMCreateGadget(gd,MX_KIND,
                                      GTMX_Labels,     chipAuto,
                                      GTMX_Spacing,    MXSP,
                                      GTMX_Active,     cact,
                                      TAG_DONE);

    /* Agnus: PAL or NTSC, the Agnus id and the crystal's clocks (HWINFO[17] bit 2; cart/vecs.c agnus_live) */
    LRow(gd);
    ng.ng_GadgetText = MSG_HW_AGNUS;
    ng.ng_GadgetID   = HW_AGNUS_ID;
    ourGad[6] = gd->gd_LastAdded = BMCreateGadget(gd,CYCLE_KIND,
                                      GTCY_Labels,     AutoLabels(agnusAuto,agnusLabels,MSG_GFX_PAL,autoText[10]),
                                      GTCY_Active,     hwKept ? hwKeep[5] : AutoActive(AUTO_NTSC,(HWINFO[17] >> 2) & 1),
                                      TAG_DONE);

    Box(gd,COL2_X,y,COL_W,h1,MSG_BOX_DISPLAY);
    pact = hwKept ? hwKeep[1] : AutoActive(AUTO_P96,(HWINFO[17] >> 8) & 1);
    if (!capVideo() && pact == 1)
        pact = 0;                               /* Enabled needs a video chip: Automatic (Disabled) */
    AutoLabels(p96Auto,enableLabels,enableLabels[auto_p96_off((const volatile unsigned int *)Caps()) ? 1 : 0],autoText[1]);
    MxAt(gd,p96Auto,MSG_HW_P96);
    ng.ng_GadgetText = MSG_HW_P96;
    ng.ng_GadgetID   = HW_P96_ID;
    ourGad[2] = gd->gd_LastAdded = BMCreateGadget(gd,MX_KIND,
                                      GTMX_Labels,     p96Auto,
                                      GTMX_Spacing,    MXSP,
                                      GTMX_Active,     pact,
                                      TAG_DONE);
    GhostEntries(gd,ourGad[2],MX_KIND,&ng,p96Auto,capVideo() ? 0 : 2,pact);

    LRow(gd);
    ng.ng_GadgetText = MSG_HW_DISPLAY;
    ng.ng_GadgetID   = HW_DISPLAY_ID;
    ourGad[3] = gd->gd_LastAdded = BMCreateGadget(gd,CYCLE_KIND,
                                      GTCY_Labels,     dmLabels,
                                      GTCY_Active,     hwKept ? hwKeep[2] : dact,
                                      TAG_DONE);

    /* Display Updates: the Amiga display drawn onto the Mac screen every frame or every second frame
     * (the cartridge's render divisor, HWINFO[14]), Automatic by the render time
     * (UPD_AUTO, cart/vecs.c render_cur); the program's frames stay 50 Hz */
    LRow(gd);
    ng.ng_GadgetText = MSG_HW_UPDATES;
    ng.ng_GadgetID   = HW_UPDATES_ID;
    ourGad[5] = gd->gd_LastAdded = BMCreateGadget(gd,CYCLE_KIND,
                                      GTCY_Labels,     AutoLabels(updAuto,updLabels,MSG_HW_BYTIME,autoText[9]),
                                      GTCY_Active,     hwKept ? hwKeep[4] : AutoActive(AUTO_UPDATES,HWINFO[14] == 2 ? 1 : 0),
                                      TAG_DONE);

    /* Chip Set Display: which of the Mac's two displays shows the chip set's picture; the other is Picasso96's */
    ourGad[8] = NULL;
    if (two)
    {
        LRow(gd);
        ng.ng_GadgetText = MSG_HW_CHIPDISP;
        ng.ng_GadgetID   = HW_CHIPDISP_ID;
        ourGad[8] = gd->gd_LastAdded = BMCreateGadget(gd,CYCLE_KIND,
                                          GTCY_Labels,     chipDispLabels,
                                          GTCY_Active,     hwKept ? hwKeep[7] : (HWINFO[17] >> 6) & 1,
                                          TAG_DONE);
    }

    /* Paula (cart/paula.c levels; autocfg.h): the levels the sound chip or the CPU cannot take ghosted */
    Box(gd,BODY_X,y + hl + gap,COL_W,h2 - hl,MSG_BOX_SOUND);
    lghost = paula_ghost((const volatile unsigned int *)Caps()) << 1;
    lact   = hwKept ? hwKeep[3] : AutoActive(AUTO_PAULA,hwxValid() && HWX[3] < PAULA_LEVELS ? HWX[3] : PAULA_MINIMUM);
    if (lghost & (1 << lact))
        lact = 0;                               /* a level this machine cannot take: Automatic */
    AutoLabels(paulaAuto,paulaLabels,paulaLabels[auto_paula((const volatile unsigned int *)Caps())],autoText[8]);
    MxAt(gd,paulaAuto,MSG_HW_PAULA);
    ng.ng_GadgetText = MSG_HW_PAULA;
    ng.ng_GadgetID   = HW_PAULA_ID;
    ourGad[4] = gd->gd_LastAdded = BMCreateGadget(gd,MX_KIND,
                                      GTMX_Labels,     paulaAuto,
                                      GTMX_Spacing,    MXSP,
                                      GTMX_Active,     lact,
                                      TAG_DONE);
    GhostEntries(gd,ourGad[4],MX_KIND,&ng,paulaAuto,lghost,lact);

    /* CD Audio: a CD's audio tracks read as data and mixed into the Mac's sound, or played by the drive at its own
     * output (HWINFO[17] bit 5; cd32/cdda.h) */
    LRow(gd);
    ng.ng_GadgetText = MSG_HW_CDAUDIO;
    ng.ng_GadgetID   = HW_CDAUDIO_ID;
    ourGad[7] = gd->gd_LastAdded = BMCreateGadget(gd,CYCLE_KIND,
                                      GTCY_Labels,     AutoLabels(cdAuto,cdLabels,MSG_HW_CDMAC,autoText[11]),
                                      GTCY_Active,     hwKept ? hwKeep[6] : AutoActive(AUTO_CDAUDIO,(HWINFO[17] >> 5) & 1),
                                      TAG_DONE);

    /* the memory setting in effect and the button of its page; Floppy Options, Hard Disk Options */
    Box(gd,COL2_X,y + h1 + gap,COL_W,h2 - h1,MSG_BOX_MEMORY);
    MemSummary(sum);
    PutText(gd,sum,curX,curY + 7,-1,1);
    curY += LINE;
    ourGad[1] = NULL;
    RowButton(gd,HW_MEMOPT_ID,MSG_HW_MEMOPT);
    RowButton(gd,FD_HW_ID,MSG_HW_FLOPPY);
    RowButton(gd,HD_HW_ID,MSG_HW_HDISK);

    HwInfo(gd,cact);
    hwKept = FALSE;

    CompletePage(gd);
    GhostGadget(gd,ourGad[3],!dmLabels[2],MSG_HW_DISPLAY);   /* no video driver mode list: only the Mac's own mode */
}

/* "Save": the settings block of the boot disk (bootcfg.h) through macscsi.device; 0 = done */
static LONG SettingsIO(struct GlobalData *gd, UWORD cmd, ULONG *b)
{
    if (!hwValid() || !HWINFO[23])
        return -1;
    return bmc->disk_io(cmd == CMD_WRITE,HWINFO[23],1,b);
}

/* File picker: a page that finds files on the boot partitions before DOS runs (cart/floppy/
 * adfsearch.c fdf_search, built into this module: the AmigaDOS boot partition and the Mac's HFS boot
 * partition) and returns the one chosen. A list passes its title, its default folder and its file
 * test (struct PickSpec); the page offers Search Whole Disk or Folder (a path from the root, "/"
 * between drawers; with or without Subdirectories). The search ends after FDF_SECS seconds, FDF_READS block reads or
 * PICK_MAX files and says so. Each list's search choice (struct PickScope) is kept in the handoff
 * page at $F7F700 across ColdReboot and saved by "Save" in the settings block from byte 256: [0]
 * 'PICK', [1] ~(sum of the scope longs), then PICK_SLOTS scopes of 32 bytes: flags (bit 7 set, bit 0
 * Folder, bit 1 Subdirectories), a pad byte, the folder (30 bytes, NUL-terminated). Slots: 0 floppy
 * disk images, 1 hard disk images, 2 system folders. A list with a search of its own (ps_Search: system
 * folders) is searched in the Folder only; its entries are shown under its own header (ps_Head). */
#define PICK_MAX    500
#define PICK_SLOTS  4
#define PICK_MAGIC  0x5049434B             /* 'PICK' */
#define PICK_TEXT   72
struct PickScope { UBYTE ps_Flags, ps_Pad; char ps_Folder[30]; };
struct PickRec   { ULONG pr_Magic, pr_Sum; struct PickScope pr_Scope[PICK_SLOTS]; };
#define PICKREC ((struct PickRec *)((ULONG)HWINFO + 0x700))   /* $F7F700 */
struct PickSpec
{
    UBYTE   ps_Slot;                       /* its PickScope */
    STRPTR  ps_Title;
    STRPTR  ps_Folder;                     /* the default folder */
    int   (*ps_Test)(const char *name, int n, unsigned int size);
    LONG  (*ps_Search)(struct GlobalData *gd, const char *folder, struct fdfile *list, LONG max);
    STRPTR  ps_Head;
};

static ULONG PickSum(const struct PickRec *pr)
{
const ULONG *l = (const ULONG *)pr->pr_Scope;
ULONG        i, s = 0;

    for (i = 0; i < sizeof(pr->pr_Scope) / 4; i++)
        s += l[i];
    return ~s;
}

/* the search choices: the handoff copy, else the saved ones, else none (defaults) */
static struct PickRec *PickRecord(struct GlobalData *gd)
{
struct PickRec *pr = PICKREC;
ULONG          *b;

    if (pr->pr_Magic == PICK_MAGIC && pr->pr_Sum == PickSum(pr))
        return pr;
    memset(pr,0,sizeof(*pr));
    if (b = AllocMem(512,MEMF_PUBLIC | MEMF_CLEAR))
    {
        struct PickRec *s = (struct PickRec *)(b + 64);
        if (!SettingsIO(gd,CMD_READ,b) && b[0] == 0x414F5343 && s->pr_Magic == PICK_MAGIC && s->pr_Sum == PickSum(s))
            CopyMem(s,pr,sizeof(*pr));
        FreeMem(b,512);
    }
    pr->pr_Magic = PICK_MAGIC;
    pr->pr_Sum   = PickSum(pr);
    return pr;
}

static struct fdfile    *pickFiles;
static struct Node      *pickNodes;
static char             *pickText;
static UWORD            *pickOrder;
static struct List       pickLabels;
static struct Gadget    *pickGad[4];       /* list, Search, Folder, Subdirectories */
static struct GlobalData *pickGD;
static STRPTR            pickLabelsMX[] = { MSG_PK_WHOLE, MSG_PK_FOLDER, NULL };

static VOID PickStatus(struct GlobalData *gd, STRPTR text)
{
    InfoLine(gd,text,INFO_Y,1);
}

static VOID PickProgress(int found)
{
struct GlobalData *gd = pickGD;
char t[48];

    sprintf(t,MSG_PK_SEARCHING,(LONG)found);
    PickStatus(gd,t);
}

static int PickCmp(const struct fdfile *a, const struct fdfile *b)   /* volume, drawer, name */
{
const char *p, *q;
int         k;

    if (a->kind != b->kind)
        return a->kind < b->kind ? -1 : 1;
    for (k = 0; k < 2; k++)
    {
        p = k ? a->name : a->dir;
        q = k ? b->name : b->dir;
        while (*p && ((*p | 0x20) == (*q | 0x20)))
            p++, q++;
        if ((*p | 0x20) != (*q | 0x20))
            return (*p | 0x20) < (*q | 0x20) ? -1 : 1;
    }
    return 0;
}

/* a scope's folder as a path from the root: no device name, no "/" at its ends (30 bytes) */
static VOID PickPath(const struct PickScope *sc, char *path)
{
const char *f = sc->ps_Folder;
LONG        i;

    for (i = 0; f[i] && f[i] != ':'; i++) ;                /* "DH0:Floppies" = "Floppies" */
    if (f[i] == ':')
        f += i + 1;
    while (*f == '/')
        f++;
    for (i = 0; f[i] && i < 29; i++)
        path[i] = f[i];
    while (i > 0 && path[i - 1] == '/')
        i--;
    path[i] = 0;
}

static VOID PickSearch(struct GlobalData *gd, const struct PickSpec *ps, const struct PickScope *sc)
{
char   t[80], path[30];
LONG   n, i, j, st;
UWORD  x;

    GT_SetGadgetAttrs(pickGad[0],window,NULL,GTLV_Labels,~0,TAG_DONE);
    NewList(&pickLabels);
    PickPath(sc,path);
    pickGD = gd;
    PickStatus(gd,"Searching...");
    if (ps->ps_Search)
    {
        n  = ps->ps_Search(gd,path,pickFiles,PICK_MAX);
        st = FDF_DONE;
    }
    else
    {
        n  = fdf_search((sc->ps_Flags & 1) ? path : NULL,(sc->ps_Flags & 2) ? FDF_SUB : 0,
                        ps->ps_Test,pickFiles,PICK_MAX,PickProgress);
        st = fdf_stopped();
    }
    for (i = 0; i < n; i++)                                /* sorted: insertion into pickOrder */
    {
        for (j = i; j > 0 && PickCmp(&pickFiles[pickOrder[j - 1]],&pickFiles[i]) > 0; j--)
            pickOrder[j] = pickOrder[j - 1];
        pickOrder[j] = (UWORD)i;
    }
    for (i = 0; i < n; i++)
    {
        const struct fdfile *e = &pickFiles[x = pickOrder[i]];
        char *s = pickText + i * PICK_TEXT;
        if (ps->ps_Search)
            sprintf(s,"%-40s%s%s",(ULONG)e->name,(ULONG)fdf_volume(e),(ULONG)e->dir);
        else
            sprintf(s,"%-30s%8ld KB  %s%s",(ULONG)e->name,(LONG)((e->size + 1023) >> 10),(ULONG)fdf_volume(e),(ULONG)e->dir);
        pickNodes[i].ln_Name = s;
        AddTail(&pickLabels,&pickNodes[i]);
    }
    GT_SetGadgetAttrs(pickGad[0],window,NULL,GTLV_Labels,&pickLabels,GTLV_Selected,~0,GTLV_Top,0,TAG_DONE);
    if (st == FDF_STOP_TIME || st == FDF_STOP_READS)
        sprintf(t,MSG_PK_STOPPED,(LONG)FDF_SECS,n);
    else if (st == FDF_STOP_FULL)
        sprintf(t,MSG_PK_FULL,n);
    else if (n)
        sprintf(t,MSG_PK_FOUND,n);
    else
        strcpy(t,MSG_PK_NONE);
    PickStatus(gd,t);
}

static VOID PickGhost(struct GlobalData *gd, const struct PickScope *sc)
{
    GT_SetGadgetAttrs(pickGad[2],window,NULL,GA_Disabled,!(sc->ps_Flags & 1),TAG_DONE);
    GT_SetGadgetAttrs(pickGad[3],window,NULL,GA_Disabled,!(sc->ps_Flags & 1),TAG_DONE);
}

#define PICK_W      208                    /* the page's Folder and Subdirectories */
#define PICK_X      (BODY_X + BODY_W - PAD - PICK_W)

/* the picker page until Use (TRUE, the file in *out) or Cancel; the caller builds its page again */
static BOOL FilePick(struct GlobalData *gd, const struct PickSpec *ps, struct fdfile *out)
{
struct NewGadget     ng;
struct IntuiMessage *msg;
struct PickRec      *pr = PickRecord(gd);
struct PickScope     sc = pr->pr_Scope[ps->ps_Slot];
struct Gadget       *gad;
ULONG                class, size;
UWORD                code;
LONG                 sel = -1, done = -1;
UBYTE               *mem;
UWORD                y;

    if (!(sc.ps_Flags & 0x80))                             /* not set: Folder, the list's default */
    {
        sc.ps_Flags = 0x81;
        strcpy(sc.ps_Folder,ps->ps_Folder);
    }
    if (ps->ps_Search)
        sc.ps_Flags = 0x81;                                /* a search of its own: the Folder, no Subdirectories */
    size = PICK_MAX * (sizeof(struct fdfile) + sizeof(struct Node) + PICK_TEXT + sizeof(UWORD));
    if (!(mem = AllocMem(size,MEMF_PUBLIC | MEMF_CLEAR)))
        return FALSE;
    pickFiles = (struct fdfile *)mem;
    pickNodes = (struct Node *)(pickFiles + PICK_MAX);
    pickText  = (char *)(pickNodes + PICK_MAX);
    pickOrder = (UWORD *)(pickText + PICK_MAX * PICK_TEXT);
    NewList(&pickLabels);

    PreparePage(gd,&ng,ps->ps_Title);
    PageButton(gd,USE_X,PICK_USE_ID,MSG_GFX_USE);
    PageButton(gd,CANCEL_X,PICK_CANCEL_ID,MSG_GFX_CANCEL);

    PutText(gd,ps->ps_Head ? ps->ps_Head : MSG_PK_HEAD,LIST_X,HEAD_Y,-1,2);
    At(BODY_X,LIST_Y);
    ListAt(gd,BODY_W,LIST_H);
    ng.ng_GadgetID   = PICK_LIST_ID;
    pickGad[0] = gd->gd_LastAdded = BMCreateGadget(gd,LISTVIEW_KIND,
                                      GTLV_Labels,       &pickLabels,
                                      GTLV_ShowSelected, NULL,
                                      TAG_DONE);

    y = LIST_Y + LIST_H + GAP;
    Box(gd,BODY_X,y,BODY_W,BoxH(2,0,0,0),MSG_PK_SEARCH);
    MxAt(gd,pickLabelsMX,NULL);
    ng.ng_GadgetText = MSG_PK_SEARCH;
    ng.ng_GadgetID   = PICK_SCOPE_ID;
    pickGad[1] = gd->gd_LastAdded = BMCreateGadget(gd,MX_KIND,
                                      GTMX_Labels,     pickLabelsMX,
                                      GTMX_Spacing,    MXSP,
                                      GTMX_Active,     sc.ps_Flags & 1,
                                      GA_Disabled,     ps->ps_Search != NULL,
                                      TAG_DONE);

    At(PICK_X,y + 20);
    Row(gd);
    ng.ng_Width      = PICK_W;
    ng.ng_Flags      = PLACETEXT_LEFT | NG_HIGHLABEL;
    ng.ng_GadgetText = MSG_PK_FOLDER;
    ng.ng_GadgetID   = PICK_FOLDER_ID;
    pickGad[2] = gd->gd_LastAdded = BMCreateGadget(gd,STRING_KIND,
                                      GTST_String,     sc.ps_Folder,
                                      GTST_MaxChars,   29,
                                      GA_Disabled,     !(sc.ps_Flags & 1),
                                      TAG_DONE);

    Row(gd);
    CheckAt(gd,PICK_X);
    ng.ng_GadgetText = MSG_PK_SUBDIRS;
    ng.ng_GadgetID   = PICK_SUBDIRS_ID;
    pickGad[3] = gd->gd_LastAdded = BMCreateGadget(gd,CHECKBOX_KIND,
                                      GTCB_Checked,    (sc.ps_Flags & 2) != 0,
                                      GA_Disabled,     !(sc.ps_Flags & 1) || ps->ps_Search,
                                      TAG_DONE);
    CompletePage(gd);
    PickSearch(gd,ps,&sc);

    while (done < 0)
    {
        WaitPort(window->UserPort);
        while (done < 0 && (msg = GT_GetIMsg(window->UserPort)))
        {
            class = msg->Class;
            code  = msg->Code;
            gad   = msg->IAddress;
            GT_ReplyIMsg(msg);
            if (class == IDCMP_GADGETDOWN && gad && gad->GadgetID == PICK_SCOPE_ID)
            {
                sc.ps_Flags = (sc.ps_Flags & ~1) | (code ? 1 : 0);
                PickGhost(gd,&sc);
                PickSearch(gd,ps,&sc);
                sel = -1;
            }
            else if (class == IDCMP_GADGETUP) switch (gad->GadgetID)
            {
                case PICK_LIST_ID    : sel = code;
                                       break;

                case PICK_FOLDER_ID  : strcpy(sc.ps_Folder,((struct StringInfo *)gad->SpecialInfo)->Buffer);
                                       PickSearch(gd,ps,&sc);
                                       sel = -1;
                                       break;

                case PICK_SUBDIRS_ID : sc.ps_Flags ^= 2;
                                       PickSearch(gd,ps,&sc);
                                       sel = -1;
                                       break;

                case PICK_USE_ID     : if (sel >= 0 && sel < PICK_MAX)
                                       {
                                           const struct fdfile *e = &pickFiles[pickOrder[sel]];
                                           CopyMem((APTR)e,out,sizeof(*out));
                                           done = 1;
                                       }
                                       break;

                case PICK_CANCEL_ID  : done = 0;
                                       break;
            }
        }
    }
    pr->pr_Scope[ps->ps_Slot] = sc;                        /* kept for the next search and "Save" */
    pr->pr_Sum = PickSum(pr);
    GT_SetGadgetAttrs(pickGad[0],window,NULL,GTLV_Labels,~0,TAG_DONE);
    FreeMem(mem,size);
    if (done)
    {
        puts_("[bootmenu] picked ");
        puts_(out->name);
        puts_("\n");
    }
    return (BOOL)done;
}

/* Floppy disk images: ".adf" or 901120 bytes */
static int AdfTest(const char *name, int n, unsigned int size)
{
    return size == 901120 || (n > 4 && name[n - 4] == '.' && (name[n - 3] | 0x20) == 'a' &&
                              (name[n - 2] | 0x20) == 'd' && (name[n - 1] | 0x20) == 'f');
}
static const struct PickSpec adfPick = { 0, MSG_PK_ADF, "Floppies", AdfTest };

/* Floppy Options (cart/floppy/): the number of drives (HWINFO[17] bits 20-22, bootcfg.h; used at the
 * next start, when disk.resource reads the drive IDs) and the disk in each drive: the one in it, No
 * Disk, the image of a SCSI disk of 1760 blocks (trackdisk.c fd_scsi_images) or an ADF file of a
 * Floppies drawer (floppy/adffile.c: the boot partition, the Mac's HFS boot partition); Write Protected.
 * Use changes the drives at once; the disks stay in them across the Boot ColdReboot. */
static STRPTR         fdDriveLabels[] = { "1 Drive", "2 Drives", "3 Drives", "4 Drives", NULL };
#define FD_LABEL 4                          /* characters of "DF0:", of "Disk 1", of "System Folder" */
#define HD_LABEL 6
#define HD_START 13
#define FD_ENTRIES 12                       /* the disk in it, No Disk, 7 SCSI IDs, the file chosen, Image File..., NULL */
#define FD_PICKED  (-4)
#define FD_PICKER  (-3)
static STRPTR         fdLabels[4][FD_ENTRIES];
static char           fdText[4][2][32];
static char           fdScsiText[7][12];
static WORD           fdChoice[4][FD_ENTRIES];   /* per entry: -2 the disk in it, -1 No Disk, 0-6 SCSI ID, FD_PICKED, FD_PICKER */
static struct Gadget *fdGad[9];
static ULONG          fdScsi;
static BOOL           fdScanned;
static struct fdfile  fdPicked[4];       /* the file chosen with Image File... (not yet in the drive) */
static BOOL           fdHasPick[4];
static ULONG          fdActive[4];       /* the cycles' entries before Image File... */
static ULONG          fdKeep[9];         /* the page's choices across the picker (FdKeep) */
static BOOL           fdKept;

static VOID FdPage(struct GlobalData *gd)
{
struct NewGadget ng;
ULONG u, n, id, d = (HWINFO[17] >> 20) & 7;
UWORD h1 = BoxH(0,0,5,0), h2 = BoxH(4,0,0,0), y = PageTop(h1 + GAP + h2);
static const char drv[4][5] = { "DF0:", "DF1:", "DF2:", "DF3:" };

    PreparePage(gd,&ng,MSG_FD_TITLE);
    OurButtons(gd,FD_USE_ID);
    if (!fdScanned)
    {
        fdScsi    = fd_scsi_images();             /* opens macscsi.device units 0-6: once per menu */
        fdScanned = TRUE;
    }
    for (id = 0; id < 7; id++)
    {
        CopyMem(MSG_FD_SCSI,fdScsiText[id],8);
        fdScsiText[id][8] = (char)('0' + id);
        fdScsiText[id][9] = 0;
    }

    Box(gd,BODY_X,y,BODY_W,h1,MSG_FD_DRIVES);
    for (n = 1, u = 2; u < 4; u++)          /* Automatic: 2, or up to the last with a disk (floppy/drive.c fd_reserve) */
        if (fd_menu_info(u,fdText[u][0],sizeof(fdText[u][0])) & 2)
            n = u;
    AutoLabels(drivesAuto,fdDriveLabels,fdDriveLabels[n],autoText[4]);
    curX = WideX(FD_LABEL);
    MxAt(gd,drivesAuto,NULL);
    ng.ng_GadgetText = MSG_FD_DRIVES;
    ng.ng_GadgetID   = FD_DRIVES_ID;
    fdGad[0] = gd->gd_LastAdded = BMCreateGadget(gd,MX_KIND,
                                      GTMX_Labels,     drivesAuto,
                                      GTMX_Spacing,    MXSP,
                                      GTMX_Active,     fdKept ? fdKeep[0] : AutoActive(AUTO_FLOPPY,(d >= 1 && d <= 4 ? d : 2) - 1),
                                      TAG_DONE);

    Box(gd,BODY_X,y + h1 + GAP,BODY_W,h2,MSG_PK_ADF);
    for (u = 0; u < 4; u++)
    {
        int fl = fd_menu_info(u,fdText[u][0],sizeof(fdText[u][0]));
        ULONG act = 0;
        n = 0;
        if (fl & 2) { fdLabels[u][n] = fdText[u][0]; fdChoice[u][n++] = -2; }
        if (fl & 1)
        {
            fdLabels[u][n] = MSG_FD_NODISK; fdChoice[u][n++] = -1;
            for (id = 0; id < 7; id++)
                if ((fdScsi >> id) & 1) { fdLabels[u][n] = fdScsiText[id]; fdChoice[u][n++] = (WORD)id; }
            if (fdHasPick[u])
            {
                if (fdKept && fdKeep[1 + u] == (ULONG)FD_PICKED)
                    act = n;
                fdLabels[u][n] = fdPicked[u].name; fdChoice[u][n++] = FD_PICKED;
            }
            fdLabels[u][n] = MSG_FD_IMAGE; fdChoice[u][n++] = FD_PICKER;
        }
        else { fdLabels[u][n] = MSG_FD_NODRIVE; fdChoice[u][n++] = -1; }
        fdLabels[u][n] = NULL;
        if (fdKept && fdKeep[1 + u] < n && fdChoice[u][fdKeep[1 + u]] != FD_PICKER)
            act = fdKeep[1 + u];
        fdActive[u] = act;

        WideRow(gd,FD_LABEL);
        ng.ng_GadgetText = (STRPTR)drv[u];
        ng.ng_GadgetID   = FD_DISK_ID + u;
        fdGad[1 + u] = gd->gd_LastAdded = BMCreateGadget(gd,CYCLE_KIND,
                                      GTCY_Labels,     fdLabels[u],
                                      GTCY_Active,     act,
                                      GA_Disabled,     !(fl & 1),
                                      TAG_DONE);

        CheckAt(gd,EXTRA_X(FD_LABEL));
        ng.ng_GadgetText = MSG_FD_WPROT;
        ng.ng_GadgetID   = FD_WPROT_ID;
        fdGad[5 + u] = gd->gd_LastAdded = BMCreateGadget(gd,CHECKBOX_KIND,
                                      GTCB_Checked,    fdKept ? fdKeep[5 + u] : (fl & 4) != 0,
                                      GA_Disabled,     !(fl & 1),
                                      TAG_DONE);
    }
    fdKept = FALSE;
    InfoLine(gd,MSG_FD_INFO,INFO_Y,1);
    CompletePage(gd);
}

static VOID FdUse(struct GlobalData *gd)
{
ULONG d = 1, u, c, w;
LONG  v;
char  name[32];

    GT_GetGadgetAttrs(fdGad[0],window,NULL,GTMX_Active,&d,TAG_DONE);
    if ((v = AutoTake(AUTO_FLOPPY,d)) >= 0)
        HWINFO[17] = (HWINFO[17] & ~0x00700000) | ((v + 1) << 20);
    HWINFO[17] |= 0x20000;
    AutoResolve();
    for (u = 0; u < 4; u++)
    {
        int fl = fd_menu_info(u,name,sizeof(name));
        if (!(fl & 1))
            continue;
        c = 0; w = 0;
        GT_GetGadgetAttrs(fdGad[1 + u],window,NULL,GTCY_Active,&c,TAG_DONE);
        GT_GetGadgetAttrs(fdGad[5 + u],window,NULL,GTCB_Checked,&w,TAG_DONE);
        if (c < FD_ENTRIES && fdChoice[u][c] == -1)
            fd_menu_eject(u);
        else if (c < FD_ENTRIES && fdChoice[u][c] == FD_PICKED)
            fdf_load(u,&fdPicked[u],w != 0);
        else if (c < FD_ENTRIES && fdChoice[u][c] >= 0)
            fd_load_scsi(u,fdChoice[u][c],w != 0);
        if (fd_menu_info(u,name,sizeof(name)) & 2)
            fd_menu_protect(u,w != 0);
    }
}

/* a drive's cycle: Image File... opens the file picker; the page comes back with the file chosen */
static VOID FdCycle(struct GlobalData *gd, ULONG u, UWORD code)
{
ULONG i;

    if (u >= 4 || code >= FD_ENTRIES || fdChoice[u][code] != FD_PICKER)
    {
        if (u < 4)
            fdActive[u] = code;
        return;
    }
    GT_GetGadgetAttrs(fdGad[0],window,NULL,GTMX_Active,&fdKeep[0],TAG_DONE);
    for (i = 0; i < 4; i++)
    {
        fdKeep[1 + i] = fdActive[i];
        fdKeep[5 + i] = 0;
        GT_GetGadgetAttrs(fdGad[5 + i],window,NULL,GTCB_Checked,&fdKeep[5 + i],TAG_DONE);
    }
    if (FilePick(gd,&adfPick,&fdPicked[u]))
    {
        fdHasPick[u]  = TRUE;
        fdKeep[1 + u] = (ULONG)FD_PICKED;
    }
    fdKept = TRUE;
    FdPage(gd);
}

static VOID FdDone(VOID)
{
ULONG u;

    for (u = 0; u < 4; u++)
        fdHasPick[u] = FALSE;
}

/* System folders (docs/drives.md "System folders"): the drawers of a folder that hold S/Startup-Sequence,
 * on the AmigaDOS boot partition and on the Mac's HFS boot partition, for the file picker "System
 * Folders". The partitions are read block by block through macscsi.device:
 *  - AmigaDOS: the first macscsi.device partition of a drive on expansion's mount list, as cart/floppy/
 *    adffile.c takes it (512-byte blocks, the root block in the middle); the folder's hash table (longs
 *    6-77, chain +496), each drawer (secondary type 2, +508) looked up for "S" and that for
 *    "Startup-Sequence" (a file, -3); names hashed as the ROM filesystem does (international from DOS\2);
 *  - HFS: the directories of the folder from the catalog (drives/hfscat.h), each looked up the same way.
 * An entry is the drawer's name with the folder it is in; its path from the root goes into the drives
 * record (drives.h sys_path). */
#define SYS_DIRS 48                         /* HFS directories of the folder that are looked at */
static struct MsgPort  *sysPort;
static struct IOStdReq *sysReq;
static LONG             sysUnit = -1;

static VOID SysClose(struct GlobalData *gd)
{
    if (sysUnit >= 0)
        CloseDevice((struct IORequest *)sysReq);
    if (sysReq)
        DeleteIORequest((struct IORequest *)sysReq);
    if (sysPort)
        DeleteMsgPort(sysPort);
    sysUnit = -1; sysReq = NULL; sysPort = NULL;
}

/* one block of a macscsi.device unit; 0 = read */
static LONG SysBlock(struct GlobalData *gd, LONG unit, ULONG lba, APTR buf)
{
    if (sysUnit != unit)
    {
        if (sysUnit >= 0)
            CloseDevice((struct IORequest *)sysReq);
        sysUnit = -1;
        if (!sysPort && !(sysPort = CreateMsgPort()))
            return -1;
        if (!sysReq && !(sysReq = (struct IOStdReq *)CreateIORequest(sysPort,sizeof(struct IOStdReq))))
            return -1;
        if (OpenDevice("macscsi.device",unit,(struct IORequest *)sysReq,0))
            return -1;
        sysUnit = unit;
    }
    sysReq->io_Command = 24;                /* TD_READ64 */
    sysReq->io_Data    = buf;
    sysReq->io_Length  = 512;
    sysReq->io_Offset  = lba << 9;
    sysReq->io_Actual  = lba >> 23;
    return DoIO((struct IORequest *)sysReq);
}

struct SysCtx { struct GlobalData *sc_GD; LONG sc_Unit; };
static int SysHcRead(void *ctx, unsigned int lba, void *buf)
{
struct SysCtx *c = ctx;

    return SysBlock(c->sc_GD,c->sc_Unit,lba,buf) != 0;
}

/* the AmigaDOS boot partition: its unit, first block, root block and whether names hash internationally */
static BOOL SysFfsPart(struct GlobalData *gd, LONG *unit, ULONG *start, ULONG *root, BOOL *intl, ULONG *b)
{
struct BootNode *bn;

    for (bn = (struct BootNode *)ExpansionBase->MountList.lh_Head; bn->bn_Node.ln_Succ; bn = (struct BootNode *)bn->bn_Node.ln_Succ)
    {
        struct DeviceNode        *dn = bn->bn_DeviceNode;
        struct FileSysStartupMsg *fssm;
        struct DosEnvec          *env;
        UBYTE                    *dev;
        ULONG                     spc;

        if (!dn || (ULONG)dn->dn_Startup < 0x40)
            continue;
        fssm = (struct FileSysStartupMsg *)((ULONG)dn->dn_Startup * 4);
        dev  = (UBYTE *)((ULONG)fssm->fssm_Device * 4);
        env  = (struct DosEnvec *)((ULONG)fssm->fssm_Environ * 4);
        if (!dev || !env || Strnicmp(dev + 1,"macscsi.device",14) || dev[0] < 14 || dev[0] > 15 ||
            env->de_SizeBlock != 128 || (fssm->fssm_Unit > 6 && fssm->fssm_Unit < PU_FIRST))
            continue;
        spc    = env->de_Surfaces * env->de_BlocksPerTrack;
        *unit  = fssm->fssm_Unit;
        *start = env->de_LowCyl * spc;
        *root  = ((env->de_HighCyl - env->de_LowCyl + 1) * spc + 1) / 2;
        if (SysBlock(gd,*unit,*start,b) || (b[0] >> 8) != 0x444F53)
            return FALSE;
        *intl = (b[0] & 0xFF) >= 2;
        return TRUE;
    }
    return FALSE;
}

/* the header block of name (n characters) in the drawer whose block is dir, read into b; 0 = none */
static ULONG SysFfsFind(struct GlobalData *gd, LONG unit, ULONG start, const ULONG *dir, const char *name, ULONG n, BOOL intl, ULONG *b)
{
ULONG h = n, i, k;

    for (i = 0; i < n; i++)
    {
        ULONG c = (UBYTE)name[i];
        if ((c >= 'a' && c <= 'z') || (intl && c >= 0xE0 && c <= 0xFE && c != 0xF7))
            c -= 32;
        h = (h * 13 + c) & 0x7FF;
    }
    for (k = dir[6 + h % 72]; k; k = b[124])
    {
        if (SysBlock(gd,unit,start + k,b))
            return 0;
        if (((UBYTE *)b)[432] == n && !Strnicmp((UBYTE *)b + 433,(STRPTR)name,n))
            return k;
    }
    return 0;
}

static LONG SysAdd(struct fdfile *list, LONG n, const UBYTE *name, ULONG len, const char *folder, UBYTE kind, ULONG key)
{
struct fdfile *e = &list[n];
ULONG          i;

    memset(e,0,sizeof(*e));
    for (i = 0; i < len && i < 31; i++)
        e->name[i] = name[i];
    for (i = 0; folder[i] && i < 23; i++)
        e->dir[i] = folder[i];
    e->kind = kind;
    e->key  = key;
    return n + 1;
}

/* the picker's search: the system folders in folder (a path from the root, "" = the root) */
static LONG SysSearch(struct GlobalData *gd, const char *folder, struct fdfile *list, LONG max)
{
struct SysCtx   ctx;
struct hcat    *hc;
struct hc_ent  *ents;
ULONG          *d, *b, *e, size, start = 0, root = 0, i, k;
LONG            unit = -1, n = 0, m, j;
BOOL            intl = FALSE, ok, hfs;
const char     *p;

    size = 3 * 512 + sizeof(*hc) + SYS_DIRS * sizeof(*ents);
    if (!(d = AllocMem(size,MEMF_PUBLIC)))
        return 0;
    b    = d + 128;
    e    = d + 256;
    hc   = (struct hcat *)(d + 384);
    ents = (struct hc_ent *)(hc + 1);
    bmc->fdf_ffs_part();                    /* the reader's name of the boot partition (fdf_volume) */
    hfs = (BOOL)(bmc->fdf_hfs_part() != 0);
    bmc->fdf_done();
    if (SysFfsPart(gd,&unit,&start,&root,&intl,b) && !SysBlock(gd,unit,start + root,d))
    {
        for (ok = TRUE, p = folder; ok && *p; )
        {
            for (i = 0; p[i] && p[i] != '/'; i++) ;
            ok = SysFfsFind(gd,unit,start,d,p,i,intl,b) && b[127] == 2;
            CopyMem(b,d,512);
            p += i;
            if (*p == '/')
                p++;
        }
        for (i = 0; ok && i < 72; i++)
            for (k = d[6 + i]; k && n < max; k = e[124])
            {
                if (SysBlock(gd,unit,start + k,e))
                    break;
                if (e[127] == 2 && SysFfsFind(gd,unit,start,e,"S",1,intl,b) && b[127] == 2 &&
                    SysFfsFind(gd,unit,start,b,"Startup-Sequence",16,intl,b) && b[127] == (ULONG)-3)
                    n = SysAdd(list,n,(UBYTE *)e + 433,((UBYTE *)e)[432],folder,DRV_FFS,k);
            }
    }
    if (hfs)
    {
        unsigned int   id = 2, sid, fsize;
        unsigned short ext[6];
        char           name[32];

        ctx.sc_GD = gd; ctx.sc_Unit = bmc->fdf_parts->hfs_id;
        hc->rd = SysHcRead; hc->ctx = &ctx; hc->start = bmc->fdf_parts->hfs_start;
        ok = !hcat_open(hc);
        for (p = folder; ok && *p; )
        {
            for (i = 0; p[i] && p[i] != '/' && i < 31; i++)
                name[i] = p[i];
            name[i] = 0;
            ok = !hcat_dir(hc,id,name,&id);
            p += i;
            if (*p == '/')
                p++;
        }
        m = ok ? hcat_dirs(hc,id,ents,SYS_DIRS) : 0;
        for (j = 0; j < m && n < max; j++)
            if (!hcat_dir(hc,ents[j].id,"S",&sid) && !hcat_file(hc,sid,"Startup-Sequence",ext,&fsize,NULL))
                n = SysAdd(list,n,ents[j].name,strlen(ents[j].name),folder,DRV_HFS,ents[j].id);
    }
    SysClose(gd);
    FreeMem(d,size);
    LOGF("[bootmenu] system folders in %s: %ld\n",(ULONG)(*folder ? folder : "the root"),n);
    return n;
}
/* the file that keeps the CD32's NVRAM (cd32/akiko.c nv_file takes it under the same conditions; mkimage.py makes it) is on
 * the Mac's boot disk. Looked for once, when CD32 is first chosen on the page */
static BOOL NvramFile(struct GlobalData *gd)
{
static BYTE     found = -1;
struct SysCtx   ctx;
struct hcat    *hc;
unsigned int    size;
unsigned short  ext[6];
ULONG          *b;

    if (found >= 0)
        return found;
    if (!(b = AllocMem(512 + sizeof(*hc),MEMF_PUBLIC)))
        return TRUE;
    hc = (struct hcat *)(b + 128);
    found = 0;
    if (bmc->fdf_hfs_part())
    {
        ctx.sc_GD = gd; ctx.sc_Unit = bmc->fdf_parts->hfs_id;
        hc->rd = SysHcRead; hc->ctx = &ctx; hc->start = bmc->fdf_parts->hfs_start;
        if (!hcat_open(hc) && !hcat_file(hc,2,(const char *)AK_NVNAME + 1,ext,&size,NULL) && size >= 3 * 512 && ext[1] * hc->ab >= size
            && !SysBlock(gd,ctx.sc_Unit,hc->start + hc->abst + ext[0] * (hc->ab / 512),b) && b[0] == 0x414B4E56 && b[1] == 1 && b[2] == 1024)
            found = 1;
    }
    bmc->fdf_done();
    SysClose(gd);
    FreeMem(b,512 + sizeof(*hc));
    puts_(found ? "[bootmenu] CD32 NVRAM: kept in its file\n" : "[bootmenu] CD32 NVRAM: no file on the boot disk\n");
    return found;
}

/* the line above the buttons: with CD32 chosen and no file for its NVRAM, that saved games do not last */
static VOID HwInfo(struct GlobalData *gd, ULONG chip)
{
    if (chip == 4 && !NvramFile(gd))        /* the entry after Automatic, OCS, ECS and AGA */
        InfoLine(gd,MSG_HW_NONVRAM,INFO_Y,2);
    else
        InfoLine(gd,ourGad[8] ? MSG_HW_DISPLAY_INFO2 : MSG_HW_DISPLAY_INFO,INFO_Y,1);
}

static const struct PickSpec sysPick = { 2, MSG_PK_SYS, "Storage", NULL, SysSearch, MSG_PK_SYSHEAD };

/* Hard Disk Options (docs/drives.md): disk image files as hard disks. Up to DRV_HDF files, each an image
 * of one AmigaDOS partition or of a disk with a Rigid Disk Block, chosen with the file picker ("Hard Disk
 * Images": files named .hdf, default folder HDF) on the boot partition or on the Mac's HFS boot
 * partition; Write Protected per image; Boot Device: Automatic (a CD32 disc in the drive at the start, else the
 * hard disk), the hard disk (DRVF_HARD), or the image whose bootable partition boots before it. System Folder: None (the system of the boot partition's root), or a drawer
 * that holds a system, chosen with the picker "System Folders"; it is then the boot volume, above every
 * disk. The choices go into the drives record (drives.h) in the handoff page; the drives module (drives/
 * drives.c) attaches the images and the folder at the next start. Save also writes the record to its block
 * on the boot disk. */
#define DRVREC ((struct drv_rec *)((ULONG)HWINFO + (DRV_ADDR & 0xFFF)))
#define HD_ENTRIES 5                        /* the image in it, No Disk, the file chosen, Image File..., NULL */
static STRPTR         hdLabels[DRV_HDF][HD_ENTRIES];
static WORD           hdChoice[DRV_HDF][HD_ENTRIES];   /* per entry: -2 the image in it, -1 No Disk, FD_PICKED, FD_PICKER */
static STRPTR         hdDiskLabels[DRV_HDF] = { MSG_HD_DISK1, MSG_HD_DISK2, MSG_HD_DISK3, MSG_HD_DISK4 };
static STRPTR         hdBootLabels[] = { MSG_HD_AUTO, MSG_HD_HARDDISK, MSG_HD_DISK1, MSG_HD_DISK2, MSG_HD_DISK3, MSG_HD_DISK4, NULL };
#define HD_SYS (2 * DRV_HDF + 1)
static struct Gadget *hdGad[2 * DRV_HDF + 2];           /* the images, their Write Protected, Boot Device, System Folder */
static struct fdfile  hdPicked[DRV_HDF];                /* the file chosen with Image File... (not yet in the record) */
static BOOL           hdHasPick[DRV_HDF];
static ULONG          hdActive[DRV_HDF];                /* the cycles' entries before Image File... */
static ULONG          hdKeep[2 * DRV_HDF + 2];          /* the page's choices across the picker */
static BOOL           hdKept;
static STRPTR         hdSysLabels[5];                   /* the folder in the record, None, the folder chosen, Folder..., NULL */
static WORD           hdSysChoice[5];
static char           hdSysText[2][36];
static struct { UBYTE kind; char path[94]; } hdSysPick; /* the folder chosen with Folder... (not yet in the record) */
static BOOL           hdSysHasPick;
static ULONG          hdSysActive;

/* Hard disk images: ".hdf" */
static int HdfTest(const char *name, int n, unsigned int size)
{
    return size >= 512 && n > 4 && name[n - 4] == '.' && (name[n - 3] | 0x20) == 'h' &&
           (name[n - 2] | 0x20) == 'd' && (name[n - 1] | 0x20) == 'f';
}
static const struct PickSpec hdfPick = { 1, MSG_PK_HDF, "HDF", HdfTest, NULL, NULL };

static VOID DrvClear(struct drv_rec *r)
{
    memset(r,0,512);
    r->magic   = DRV_MAGIC;
    r->version = DRV_VERSION;
    r->sum     = drv_sum(r);
}

/* the drives record of the handoff page; an empty one when none is there */
static struct drv_rec *DrvRecord(VOID)
{
struct drv_rec *r = DRVREC;

    if (!drv_valid(r))
        DrvClear(r);
    return r;
}

/* the drives record block of the saved settings (n = 0) or of profile n: read or written; -1 on a boot
 * disk without these blocks (module table, bm_calls.h BMOD_DRV) */
static LONG DrvIO(BOOL write, ULONG n, struct drv_rec *r)
{
static BYTE have;                           /* 1: the blocks are reserved, -1: they are not */
ULONG      *t;
struct GlobalData  global;
struct GlobalData *gd = &global;

    SysBase = (*((struct ExecBase **) 4));
    if (!hwValid() || !HWINFO[23])
        return -1;
    if (!have)
    {
        have = -1;
        if (t = AllocMem(512,MEMF_PUBLIC))
        {
            if (!bmc->disk_io(0,HWINFO[23] - BMOD_TABLE,1,t) && t[0] == BMOD_MAGIC && t[BMOD_DRV] >= 9)
                have = 1;
            FreeMem(t,512);
        }
    }
    if (have < 0)
        return -1;
    return bmc->disk_io(write,HWINFO[23] - DRV_BLOCK - n,1,r);
}

/* profile n's drives record in effect; Automatic (0) and a profile without one: an empty record */
static VOID DrvApply(ULONG n)
{
struct drv_rec    *r = DrvRecord(), *t;
struct GlobalData  global;
struct GlobalData *gd = &global;

    SysBase = (*((struct ExecBase **) 4));
    if (!(t = AllocMem(512,MEMF_PUBLIC | MEMF_CLEAR)))
        return;
    if (n && !DrvIO(FALSE,n,t) && drv_valid(t))
        CopyMem(t,r,512);
    else
        DrvClear(r);
    FreeMem(t,512);
}

/* a system folder as shown: the partition's name and the path, its end when it is longer than the gadget */
static VOID SysText(char *out, UBYTE kind, const char *path)
{
struct fdfile f;
char          t[112];
ULONG         n;

    f.kind = kind;
    sprintf(t,"%s%s",(ULONG)fdf_volume(&f),(ULONG)path);
    n = strlen(t);
    strcpy(out,n > 30 ? t + n - 30 : t);
}

static VOID HdPage(struct GlobalData *gd)
{
struct NewGadget ng;
struct drv_rec  *r = DrvRecord();
ULONG            u, n, act = 0, boot = r->flags & DRVF_HARD ? 1 : 0;
UWORD            h1 = BoxH(DRV_HDF,0,0,0), h2 = BoxH(2,0,0,0), y = PageTop(h1 + GAP + h2);

    PreparePage(gd,&ng,MSG_HD_TITLE);
    OurButtons(gd,HD_USE_ID);
    Box(gd,BODY_X,y,BODY_W,h1,MSG_PK_HDF);
    for (u = 0; u < DRV_HDF; u++)
    {
        ULONG act = 0;
        n = 0;
        if (r->hdf[u].kind)
        {
            hdLabels[u][n] = r->hdf[u].name; hdChoice[u][n++] = -2;
            if (r->hdf[u].flags & DRVF_BOOT)
                boot = u + 2;
        }
        hdLabels[u][n] = MSG_FD_NODISK; hdChoice[u][n++] = -1;
        if (hdHasPick[u])
        {
            if (hdKept && hdKeep[u] == (ULONG)FD_PICKED)
                act = n;
            hdLabels[u][n] = hdPicked[u].name; hdChoice[u][n++] = FD_PICKED;
        }
        hdLabels[u][n] = MSG_FD_IMAGE; hdChoice[u][n++] = FD_PICKER;
        hdLabels[u][n] = NULL;
        if (hdKept && hdKeep[u] < n && hdChoice[u][hdKeep[u]] != FD_PICKER)
            act = hdKeep[u];
        hdActive[u] = act;

        WideRow(gd,HD_LABEL);
        ng.ng_GadgetText = hdDiskLabels[u];
        ng.ng_GadgetID   = HD_DISK_ID + u;
        hdGad[u] = gd->gd_LastAdded = BMCreateGadget(gd,CYCLE_KIND,
                                      GTCY_Labels,     hdLabels[u],
                                      GTCY_Active,     act,
                                      TAG_DONE);

        CheckAt(gd,EXTRA_X(HD_LABEL));
        ng.ng_GadgetText = MSG_FD_WPROT;
        ng.ng_GadgetID   = HD_WPROT_ID;
        hdGad[DRV_HDF + u] = gd->gd_LastAdded = BMCreateGadget(gd,CHECKBOX_KIND,
                                      GTCB_Checked,    hdKept ? hdKeep[DRV_HDF + u] : (r->hdf[u].flags & DRVF_WPROT) != 0,
                                      TAG_DONE);
    }
    Box(gd,BODY_X,y + h1 + GAP,BODY_W,h2,MSG_BOX_STARTUP);
    WideRow(gd,HD_START);
    ng.ng_GadgetText = MSG_HD_BOOTDEV;
    ng.ng_GadgetID   = HD_BOOT_ID;
    hdGad[2 * DRV_HDF] = gd->gd_LastAdded = BMCreateGadget(gd,CYCLE_KIND,
                                      GTCY_Labels,     hdBootLabels,
                                      GTCY_Active,     hdKept ? hdKeep[2 * DRV_HDF] : boot,
                                      TAG_DONE);
    n = 0;
    if (r->sys_kind)
    {
        SysText(hdSysText[0],r->sys_kind,r->sys_path);
        hdSysLabels[n] = hdSysText[0]; hdSysChoice[n++] = -2;
    }
    hdSysLabels[n] = MSG_SER_NONE; hdSysChoice[n++] = -1;
    if (hdSysHasPick)
    {
        if (hdKept && hdKeep[HD_SYS] == (ULONG)FD_PICKED)
            act = n;
        SysText(hdSysText[1],hdSysPick.kind,hdSysPick.path);
        hdSysLabels[n] = hdSysText[1]; hdSysChoice[n++] = FD_PICKED;
    }
    hdSysLabels[n] = MSG_HD_FOLDER; hdSysChoice[n++] = FD_PICKER;
    hdSysLabels[n] = NULL;
    if (hdKept && hdKeep[HD_SYS] < n && hdSysChoice[hdKeep[HD_SYS]] != FD_PICKER)
        act = hdKeep[HD_SYS];
    hdSysActive      = act;
    WideRow(gd,HD_START);
    ng.ng_GadgetText = MSG_HD_SYSTEM;
    ng.ng_GadgetID   = HD_SYS_ID;
    hdGad[HD_SYS] = gd->gd_LastAdded = BMCreateGadget(gd,CYCLE_KIND,
                                      GTCY_Labels,     hdSysLabels,
                                      GTCY_Active,     act,
                                      TAG_DONE);
    hdKept = FALSE;
    InfoLine(gd,MSG_CPU_INFO,INFO_Y,1);
    CompletePage(gd);
}

/* Use: the page's choices into the drives record */
static VOID HdUse(struct GlobalData *gd)
{
struct drv_rec *r = DrvRecord();
ULONG           u, c, w, boot = 0;

    GT_GetGadgetAttrs(hdGad[2 * DRV_HDF],window,NULL,GTCY_Active,&boot,TAG_DONE);
    for (u = 0; u < DRV_HDF; u++)
    {
        struct drv_hdf *h = &r->hdf[u];
        c = 0; w = 0;
        GT_GetGadgetAttrs(hdGad[u],window,NULL,GTCY_Active,&c,TAG_DONE);
        GT_GetGadgetAttrs(hdGad[DRV_HDF + u],window,NULL,GTCB_Checked,&w,TAG_DONE);
        if (c < HD_ENTRIES && hdChoice[u][c] == -1)
            memset(h,0,sizeof(*h));
        else if (c < HD_ENTRIES && hdChoice[u][c] == FD_PICKED)
        {
            const struct fdfile *f = &hdPicked[u];
            memset(h,0,sizeof(*h));
            h->kind = f->kind;
            h->key  = f->key;
            h->size = f->size;
            strcpy(h->name,f->name);
            strcpy(h->dir,f->dir);
        }
        if (h->kind)
        {
            h->flags = (w ? DRVF_WPROT : 0) | (boot == u + 2 ? DRVF_BOOT : 0);
            LOGF("[bootmenu] disk %ld: %s%s/%s, flags %ld\n",u + 1,(ULONG)(h->kind == DRV_HFS ? "Mac:" : ""),(ULONG)h->dir,(ULONG)h->name,(ULONG)h->flags);
        }
    }
    r->flags = (r->flags & ~DRVF_HARD) | (boot == 1 ? DRVF_HARD : 0);
    LOGF("[bootmenu] boot device: %s\n",(ULONG)hdBootLabels[boot]);
    c = 0;
    GT_GetGadgetAttrs(hdGad[HD_SYS],window,NULL,GTCY_Active,&c,TAG_DONE);
    if (c < 4 && hdSysChoice[c] != -2)
    {
        memset(r->sys_path,0,sizeof(r->sys_path));
        r->sys_kind = 0;
        if (hdSysChoice[c] == FD_PICKED)
        {
            r->sys_kind = hdSysPick.kind;
            strcpy(r->sys_path,hdSysPick.path);
        }
    }
    LOGF("[bootmenu] system folder: %s%s\n",(ULONG)(r->sys_kind == DRV_HFS ? "Mac:" : ""),(ULONG)(r->sys_kind ? r->sys_path : "None"));
    r->sum = drv_sum(r);
}

/* the page's choices kept for its return from a picker */
static VOID HdKeepAll(struct GlobalData *gd)
{
ULONG i;

    for (i = 0; i < DRV_HDF; i++)
    {
        hdKeep[i] = hdActive[i];
        hdKeep[DRV_HDF + i] = 0;
        GT_GetGadgetAttrs(hdGad[DRV_HDF + i],window,NULL,GTCB_Checked,&hdKeep[DRV_HDF + i],TAG_DONE);
    }
    hdKeep[2 * DRV_HDF] = 0;
    GT_GetGadgetAttrs(hdGad[2 * DRV_HDF],window,NULL,GTCY_Active,&hdKeep[2 * DRV_HDF],TAG_DONE);
    hdKeep[HD_SYS] = hdSysActive;
    hdKept = TRUE;
}

/* an image's cycle: Image File... opens the file picker; the page comes back with the file chosen */
static VOID HdCycle(struct GlobalData *gd, ULONG u, UWORD code)
{
    if (u >= DRV_HDF || code >= HD_ENTRIES || hdChoice[u][code] != FD_PICKER)
    {
        if (u < DRV_HDF)
            hdActive[u] = code;
        return;
    }
    HdKeepAll(gd);
    if (FilePick(gd,&hdfPick,&hdPicked[u]))
    {
        hdHasPick[u] = TRUE;
        hdKeep[u]    = (ULONG)FD_PICKED;
    }
    HdPage(gd);
}

/* the System Folder cycle: Folder... opens the picker "System Folders"; the folder chosen is the picker's
 * folder and the drawer's name */
static VOID HdSysCycle(struct GlobalData *gd, UWORD code)
{
struct fdfile f;
char          folder[30];

    if (code >= 4 || hdSysChoice[code] != FD_PICKER)
    {
        hdSysActive = code;
        return;
    }
    HdKeepAll(gd);
    if (FilePick(gd,&sysPick,&f))
    {
        PickPath(&PickRecord(gd)->pr_Scope[sysPick.ps_Slot],folder);
        sprintf(hdSysPick.path,"%s%s%s",(ULONG)folder,(ULONG)(folder[0] ? "/" : ""),(ULONG)f.name);
        hdSysPick.kind = f.kind;
        hdSysHasPick   = TRUE;
        hdKeep[HD_SYS] = (ULONG)FD_PICKED;
    }
    HdPage(gd);
}

static VOID HdDone(VOID)
{
ULONG u;

    for (u = 0; u < DRV_HDF; u++)
        hdHasPick[u] = FALSE;
    hdSysHasPick = FALSE;
}

/* CPU Options (cart/m68k.c, HWINFO[17] bits 24-27 and HWX[6], autocfg.h AUTO_CPUSEL/CACHES/COMPAT):
 * the CPU programs are told of (exec AttnFlags; the CPUs above the one equipped ghosted), CPU Caches
 * and 68000 Compatibility, each with Automatic (the CPU equipped; the chosen CPU's caches: 68000/
 * 68010 Disabled, 68EC020/68020 Instruction Only, 68030 Write-Through, 68040 Copyback; Enabled).
 * Choosing a CPU puts the other two back on Automatic, which then follows that CPU. A 68000, 68010
 * or 68EC020 also sets 24-bit addressing (HWX[7] bit 8, boot/memmap.h). Used at the next start. */
static STRPTR         cpuNames[7] = { "68000", "68010", "68EC020", "68020", "68030", "68040", NULL };
static STRPTR         cpuLabels[7], cpuAuto[8], cacheAuto[7], compatAuto[4];
static char           cpuEqText[24], cpuAutoText[3][AUTO_TEXT];
static STRPTR         cpuCacheLabels[] = { MSG_CPU_COPYBACK, MSG_CPU_WRITETHROUGH, MSG_CPU_DATAONLY, MSG_CPU_INSTONLY, MSG_DISABLED, NULL };
static STRPTR         cpuCompatLabels[] = { MSG_DISABLED, MSG_ENABLED, NULL };
static struct Gadget *cpuGad[3];

static ULONG CpuEquipped(struct GlobalData *gd)          /* 1-6 */
{
ULONG a = BMC_HAS(cpu_attn) ? *bmc->cpu_attn : ((struct ExecBase *)SysBase)->AttnFlags, c = caps_cpu((const volatile unsigned int *)Caps());

    if (c)
        return c;
    return (a & 8) ? 6 : (a & 4) ? 5 : (a & 2) ? 4 : (a & 1) ? 2 : 1;
}

/* the caches' and the compatibility's label lists, Automatic following CPU c (0: the one equipped) */
static VOID CpuAutoLabels(struct GlobalData *gd, ULONG c)
{
    AutoLabels(cacheAuto,cpuCacheLabels,cpuCacheLabels[auto_cpu_caches[c ? c : CpuEquipped(gd)]],cpuAutoText[1]);
    AutoLabels(compatAuto,cpuCompatLabels,MSG_ENABLED,cpuAutoText[2]);
}

static VOID CpuPage(struct GlobalData *gd)
{
struct NewGadget ng;
ULONG eq = CpuEquipped(gd), f = hwValid() ? HWINFO[17] : 0, c = (f >> 24) & 7, act, i;
UWORD h = BoxH(0,0,7,0), y = PageTop(h);

    if (c > 6)
        c = 0;
    for (i = 0; i < 6; i++)
        cpuLabels[i] = cpuNames[i];
    strcpy(cpuEqText,cpuNames[eq - 1]);
    strcpy(cpuEqText + strlen(cpuEqText),MSG_CPU_EQUIPPED);
    cpuLabels[eq - 1] = cpuEqText;
    cpuLabels[6] = NULL;
    AutoLabels(cpuAuto,cpuLabels,cpuNames[eq - 1],cpuAutoText[0]);
    CpuAutoLabels(gd,(AutoMask() & AUTO_CPUSEL) ? 0 : c);

    PreparePage(gd,&ng,MSG_CPU_TITLE);
    OurButtons(gd,CPU_USE_ID);

    act = AutoActive(AUTO_CPUSEL,(c ? c : eq) - 1);
    if (act > eq)
        act = 0;
    Box(gd,BODY_X,y,BODY_W,h,MSG_CPU_CPU);
    MxAt(gd,cpuAuto,NULL);
    ng.ng_GadgetText = MSG_CPU_CPU;
    ng.ng_GadgetID   = CPU_CPU_ID;
    cpuGad[0] = gd->gd_LastAdded = BMCreateGadget(gd,MX_KIND,
                                      GTMX_Labels,     cpuAuto,
                                      GTMX_Spacing,    MXSP,
                                      GTMX_Active,     act,
                                      TAG_DONE);
    GhostEntries(gd,cpuGad[0],MX_KIND,&ng,cpuAuto,0x7E & ~((2u << eq) - 1),act);   /* the CPUs above the one equipped */

    At(COL2_X + PAD,y + 20);
    LRow(gd);
    ng.ng_GadgetText = MSG_CPU_CACHES;
    ng.ng_GadgetID   = CPU_CACHES_ID;
    cpuGad[1] = gd->gd_LastAdded = BMCreateGadget(gd,CYCLE_KIND,
                                      GTCY_Labels,     cacheAuto,
                                      GTCY_Active,     AutoActive(AUTO_CACHES,hwxValid() && HWX[6] <= 4 ? HWX[6] : 0),
                                      TAG_DONE);

    LRow(gd);
    ng.ng_GadgetText = MSG_CPU_COMPAT;
    ng.ng_GadgetID   = CPU_COMPAT_ID;
    cpuGad[2] = gd->gd_LastAdded = BMCreateGadget(gd,CYCLE_KIND,
                                      GTCY_Labels,     compatAuto,
                                      GTCY_Active,     AutoActive(AUTO_COMPAT,(f >> 27) & 1 ? 0 : 1),
                                      TAG_DONE);
    InfoLine(gd,MSG_CPU_INFO,INFO_Y,1);
    CompletePage(gd);
}

static VOID CpuChosen(struct GlobalData *gd, UWORD a)   /* entry a of CPU: the other two on Automatic for it */
{
    CpuAutoLabels(gd,a);
    GT_SetGadgetAttrs(cpuGad[1],window,NULL,GTCY_Labels,cacheAuto,GTCY_Active,0,TAG_DONE);
    GT_SetGadgetAttrs(cpuGad[2],window,NULL,GTCY_Labels,compatAuto,GTCY_Active,0,TAG_DONE);
}

static VOID CpuUse(struct GlobalData *gd)
{
ULONG a = 0, k = 0, m = 0;
LONG  v;

    GT_GetGadgetAttrs(cpuGad[0],window,NULL,GTMX_Active,&a,TAG_DONE);
    GT_GetGadgetAttrs(cpuGad[1],window,NULL,GTCY_Active,&k,TAG_DONE);
    GT_GetGadgetAttrs(cpuGad[2],window,NULL,GTCY_Active,&m,TAG_DONE);
    if ((v = AutoTake(AUTO_CPUSEL,a)) >= 0)
    {
        HWINFO[17] = (HWINFO[17] & ~0x07000000) | ((ULONG)(v + 1) << 24);
        /* 24-bit addressing (HWX[7] bit 8, boot/memmap.h MM_A24) with the CPUs that have 24 address
         * lines: 68000, 68010, 68EC020 */
        HWX[7] = v + 1 <= 3 ? HWX[7] | 0x100 : HWX[7] & ~0x100;
    }
    if ((v = AutoTake(AUTO_CACHES,k)) >= 0)
        HWX[6] = v % 5;
    if ((v = AutoTake(AUTO_COMPAT,m)) >= 0)
        HWINFO[17] = (HWINFO[17] & ~0x08000000) | (v ? 0 : 0x08000000);
    HWINFO[17] |= 0x20000;
    AutoResolve();
}

static VOID HwUse(struct GlobalData *gd)
{
ULONG c = 0, p = 0, d = 0, a = 0, u = 0;
LONG  v;

    GT_GetGadgetAttrs(ourGad[4],window,NULL,GTMX_Active,&a,TAG_DONE);
    if ((v = AutoTake(AUTO_PAULA,a)) >= 0)
        HWX[3] = v;
    GT_GetGadgetAttrs(ourGad[0],window,NULL,GTMX_Active,&c,TAG_DONE);
    GT_GetGadgetAttrs(ourGad[2],window,NULL,GTMX_Active,&p,TAG_DONE);
    GT_GetGadgetAttrs(ourGad[3],window,NULL,GTCY_Active,&d,TAG_DONE);
    if ((v = AutoTake(AUTO_DISPLAY,d)) >= 0 && HWINFO[1] >= 4 && d <= DM_MAX + 1 && dmLabels[d])
        HWINFO[41] = dmModes[d];
    if ((v = AutoTake(AUTO_CHIPSET,c)) >= 0)
        HWINFO[17] = (HWINFO[17] & ~27) | (v == 4 ? 19 : v == 3 ? 11 : v + 1);      /* CD32, Chunky: AGA and bit 3, 4 (bootcfg.h) */
    if ((v = AutoTake(AUTO_P96,p)) >= 0)
        HWINFO[17] = (HWINFO[17] & ~0x100) | (v ? 0x100 : 0);
    GT_GetGadgetAttrs(ourGad[5],window,NULL,GTCY_Active,&u,TAG_DONE);
    if ((v = AutoTake(AUTO_UPDATES,u)) >= 0)
        HWINFO[14] = v ? 2 : 1;
    u = 0;
    GT_GetGadgetAttrs(ourGad[6],window,NULL,GTCY_Active,&u,TAG_DONE);
    if ((v = AutoTake(AUTO_NTSC,u)) >= 0)
        HWINFO[17] = (HWINFO[17] & ~4) | (v ? 4 : 0);
    u = 0;
    GT_GetGadgetAttrs(ourGad[7],window,NULL,GTCY_Active,&u,TAG_DONE);
    if ((v = AutoTake(AUTO_CDAUDIO,u)) >= 0)
        HWINFO[17] = (HWINFO[17] & ~0x20) | (v ? 0x20 : 0);
    if (ourGad[8])
    {
        u = 0;
        GT_GetGadgetAttrs(ourGad[8],window,NULL,GTCY_Active,&u,TAG_DONE);
        HWINFO[17] = (HWINFO[17] & ~0x40) | (u ? 0x40 : 0);
    }
    HWINFO[17] = (HWINFO[17] & ~0x30000) | 0x20000;
    AutoResolve();
}

/* Memory Options... leaves the Hardware Options page: its choices not yet in use are kept for its
 * return (HwPage) */
static VOID HwKeep(struct GlobalData *gd)
{
    GT_GetGadgetAttrs(ourGad[0],window,NULL,GTMX_Active,&hwKeep[0],TAG_DONE);
    GT_GetGadgetAttrs(ourGad[2],window,NULL,GTMX_Active,&hwKeep[1],TAG_DONE);
    GT_GetGadgetAttrs(ourGad[3],window,NULL,GTCY_Active,&hwKeep[2],TAG_DONE);
    GT_GetGadgetAttrs(ourGad[4],window,NULL,GTMX_Active,&hwKeep[3],TAG_DONE);
    GT_GetGadgetAttrs(ourGad[5],window,NULL,GTCY_Active,&hwKeep[4],TAG_DONE);
    GT_GetGadgetAttrs(ourGad[6],window,NULL,GTCY_Active,&hwKeep[5],TAG_DONE);
    GT_GetGadgetAttrs(ourGad[7],window,NULL,GTCY_Active,&hwKeep[6],TAG_DONE);
    if (ourGad[8])
        GT_GetGadgetAttrs(ourGad[8],window,NULL,GTCY_Active,&hwKeep[7],TAG_DONE);
    hwKept = TRUE;
}

static VOID JoyPage(struct GlobalData *gd)
{
struct NewGadget ng;
ULONG i, k;
UWORD h1 = BoxH(0,0,3,0), h2 = BoxH(0,0,4,0), h3 = BoxH(0,2,0,0);   /* Layer, Layout, Ports */
UWORD hk = BoxH(3,0,0,0) + 11 * 8 + 4 + 4;               /* Keys: the list (11 lines, its border), 3 buttons */
UWORD h = Max(h1 + GAP + h2 + GAP + h3,hk), y = PageTop(h);

    PreparePage(gd,&ng,MSG_JOY_TITLE);
    joy_on = 0;                            /* every key reaches this menu while it is open */
    if (joySel < -1)
        joySel = -1;
    for (i = 0; i < 11; i++)
    {
        k = HWINFO[19 + i / 4] >> (24 - 8 * (i % 4));
        joyKeys[i] = hwValid() ? (UBYTE)k : keysKeypad[i];
    }
    joySel     = -1;
    joyListGad = NULL;
    JoyRefreshList(gd);
    OurButtons(gd,JOY_USE_ID);

    Box(gd,BODY_X,y,COL_W,h1,MSG_JOY_LAYER);
    MxAt(gd,AutoLabels(layerAuto,layerLabels,layerLabels[0],autoText[5]),NULL);
    ng.ng_GadgetText = MSG_JOY_LAYER;
    ng.ng_GadgetID   = JOY_LAYER_ID;
    ourGad[0] = gd->gd_LastAdded = BMCreateGadget(gd,MX_KIND,
                                      GTMX_Labels,     layerAuto,
                                      GTMX_Spacing,    MXSP,
                                      GTMX_Active,     AutoActive(AUTO_JOYLAYER,(HWINFO[17] >> 9) & 1),
                                      TAG_DONE);

    Box(gd,BODY_X,y + h1 + GAP,COL_W,h2,MSG_JOY_LAYOUT);
    MxAt(gd,AutoLabels(layoutAuto,layoutLabels,layoutLabels[2],autoText[6]),NULL);
    ng.ng_GadgetText = MSG_JOY_LAYOUT;
    ng.ng_GadgetID   = JOY_LAYOUT_ID;
    ourGad[1] = gd->gd_LastAdded = BMCreateGadget(gd,MX_KIND,
                                      GTMX_Labels,     layoutAuto,
                                      GTMX_Spacing,    MXSP,
                                      GTMX_Active,     AutoActive(AUTO_JOYLAYOUT,hwValid() ? (HWINFO[17] >> 12) & 3 : 2),
                                      TAG_DONE);

    /* Ports: where the game pad and a second set of keys are (cart/adb.c joy_bits) */
    Box(gd,BODY_X,y + h1 + GAP + h2 + GAP,COL_W,h - h1 - h2 - 2 * GAP,MSG_JOY_PLACES);
    LRow(gd);
    ng.ng_GadgetText = MSG_JOY_PAD;
    ng.ng_GadgetID   = JOY_PAD_ID;
    ourGad[2] = gd->gd_LastAdded = BMCreateGadget(gd,CYCLE_KIND,
                                      GTCY_Labels,     padLabels,
                                      GTCY_Active,     hwValid() ? (HWINFO[17] >> 10) & 3 : 0,
                                      TAG_DONE);
    LRow(gd);
    ng.ng_GadgetText = MSG_JOY_SECOND;
    ng.ng_GadgetID   = JOY_SECOND_ID;
    ourGad[3] = gd->gd_LastAdded = BMCreateGadget(gd,CYCLE_KIND,
                                      GTCY_Labels,     secondLabels,
                                      GTCY_Active,     hwValid() ? (HWINFO[17] >> 14) & 3 : 0,
                                      TAG_DONE);

    Box(gd,COL2_X,y,COL_W,h,MSG_JOY_KEYS);
    ListAt(gd,FIELD_W,11 * 8 + 4);
    ng.ng_GadgetID   = JOY_KEYS_ID;
    joyListGad = gd->gd_LastAdded = BMCreateGadget(gd,LISTVIEW_KIND,
                                      GTLV_Labels,       &joyList,
                                      GTLV_ShowSelected, NULL,
                                      TAG_DONE);

    RowButton(gd,JOY_KEYPAD_ID,MSG_JOY_KEYPAD);
    RowButton(gd,JOY_CURSOR_ID,MSG_JOY_CURSOR);
    RowButton(gd,JOY_DEFAULTS_ID,MSG_JOY_DEFAULTS);

    CompletePage(gd);
    joyPage = TRUE;
}

static VOID JoyAssign(struct GlobalData *gd, UWORD raw)
{
LONG  k = adb_from_amiga((UBYTE)raw);
ULONG i;

    if (k == 0xFF || k == 0x37 || k == 0x36 || k == 0x7D)    /* Command, Control: the layer's toggle */
        return;
    for (i = 0; i < 11; i++)
        if (joyKeys[i] == k)
            joyKeys[i] = 0xFF;
    joyKeys[joySel] = (UBYTE)k;
    joySel = -1;
    JoyRefreshList(gd);
}

static VOID JoyPreset(struct GlobalData *gd, const UBYTE *keys)
{
ULONG i;

    for (i = 0; i < 11; i++)
        joyKeys[i] = keys[i];
    joySel = -1;
    JoyRefreshList(gd);
}

static VOID JoyUse(struct GlobalData *gd)
{
ULONG l = 0, t = 0, p = 0, s = 0, i;
LONG  v;

    GT_GetGadgetAttrs(ourGad[0],window,NULL,GTMX_Active,&l,TAG_DONE);
    GT_GetGadgetAttrs(ourGad[1],window,NULL,GTMX_Active,&t,TAG_DONE);
    GT_GetGadgetAttrs(ourGad[2],window,NULL,GTCY_Active,&p,TAG_DONE);
    GT_GetGadgetAttrs(ourGad[3],window,NULL,GTCY_Active,&s,TAG_DONE);
    HWINFO[17] = (HWINFO[17] & ~0xCC00) | (p & 3) << 10 | (s & 3) << 14;
    if ((v = AutoTake(AUTO_JOYLAYER,l)) >= 0)
        HWINFO[17] = (HWINFO[17] & ~0x200) | (v ? 0x200 : 0);
    if ((v = AutoTake(AUTO_JOYLAYOUT,t)) >= 0)
        HWINFO[17] = (HWINFO[17] & ~0x3000) | (v << 12);
    HWINFO[17] = (HWINFO[17] & ~0x30000) | 0x20000;
    AutoResolve();
    for (i = 0; i < 3; i++)
        HWINFO[19 + i] = ((ULONG)joyKeys[4 * i] << 24) | ((ULONG)joyKeys[4 * i + 1] << 16) | ((ULONG)joyKeys[4 * i + 2] << 8) | (i == 2 ? 0xFF : joyKeys[4 * i + 3]);
}

/* the Wi-Fi link's peer as Serial Options shows it (HWINFO[48] bit 21, [49]): "" off, "Any" any sender, else a.b.c.d */
static char serLinkText[16];
static VOID LinkText(VOID)
{
ULONG p = HWINFO[49];

    if (!(HWINFO[48] & 0x200000))
        serLinkText[0] = 0;
    else if (!p)
        strcpy(serLinkText,MSG_SER_ANY);
    else
        sprintf(serLinkText,"%ld.%ld.%ld.%ld",(LONG)(p >> 24),(LONG)((p >> 16) & 255),(LONG)((p >> 8) & 255),(LONG)(p & 255));
}
/* the Wi-Fi Link Peer string: 0 empty (off), 1 "Any" or an IPv4 address a.b.c.d into *peer (0 any), -1 neither */
static LONG LinkParse(const char *s, ULONG *peer)
{
ULONG v = 0, n, k;

    while (*s == ' ')
        s++;
    if (!*s)
        return 0;
    if ((s[0] | 32) == 'a' && (s[1] | 32) == 'n' && (s[2] | 32) == 'y' && (!s[3] || s[3] == ' '))
    {
        *peer = 0;
        return 1;
    }
    for (k = 0; k < 4; k++)
    {
        if (*s < '0' || *s > '9')
            return -1;
        for (n = 0; *s >= '0' && *s <= '9'; s++)
            if ((n = n * 10 + (ULONG)(*s - '0')) > 255)
                return -1;
        v = (v << 8) | n;
        if (k < 3 && *s++ != '.')
            return -1;
    }
    while (*s == ' ')
        s++;
    if (*s)
        return -1;
    *peer = v;
    return 1;
}

static VOID SerPage(struct GlobalData *gd)
{
struct NewGadget ng;
const volatile unsigned int *c = (const volatile unsigned int *)Caps();
ULONG ma = auto_midi(c,0), mb = auto_midi(c,1);
UWORD h = Max(BoxH(0,1,3,0),BoxH(0,3,0,0)), y = PageTop(h);

    PreparePage(gd,&ng,MSG_SER_TITLE);
    OurButtons(gd,SER_USE_ID);

    Box(gd,BODY_X,y,COL_W,h,MSG_SER_CONSOLE);
    MxAt(gd,AutoLabels(consoleAuto,enableLabels,enableLabels[mb ? 1 : 0],autoText[7]),NULL);
    ng.ng_GadgetText = MSG_SER_CONSOLE;
    ng.ng_GadgetID   = SER_CONSOLE_ID;
    ourGad[0] = gd->gd_LastAdded = BMCreateGadget(gd,MX_KIND,
                                      GTMX_Labels,     consoleAuto,
                                      GTMX_Spacing,    MXSP,
                                      GTMX_Active,     AutoActive(AUTO_CONSOLE,HWINFO[48] & 1),
                                      TAG_DONE);

    LRow(gd);
    ng.ng_GadgetText = MSG_SER_BAUD;
    ng.ng_GadgetID   = SER_BAUD_ID;
    ourGad[1] = gd->gd_LastAdded = BMCreateGadget(gd,CYCLE_KIND,
                                      GTCY_Labels,     AutoLabels(baudAuto,baudLabels,baudLabels[6],serAutoText),
                                      GTCY_Active,     AutoActive(AUTO_BAUD,hwBaud()),
                                      TAG_DONE);

    /* Paula Serial: the port behind SERDAT, SERDATR and SERPER. MIDI Clock: the clock a Mac MIDI interface drives on
     * the TRxC pin (devices/serial.c MIDI mode); Automatic: per port the clock stage 2 measured (caps.h CAPS_EXTCLK,
     * autocfg.h). */
    Box(gd,COL2_X,y,COL_W,h,MSG_BOX_SERIAL);
    LRow(gd);
    ng.ng_GadgetText = MSG_SER_PAULA;
    ng.ng_GadgetID   = SER_PAULA_ID;
    ourGad[3] = gd->gd_LastAdded = BMCreateGadget(gd,CYCLE_KIND,
                                      GTCY_Labels,     AutoLabels(portAuto,portLabels,portLabels[!ma && mb ? 1 : 0],portAutoText),
                                      GTCY_Active,     AutoActive(AUTO_PAULASER,(HWINFO[48] >> 20) & 1),
                                      TAG_DONE);

    LRow(gd);
    ng.ng_GadgetText = MSG_SER_MIDICLK;
    ng.ng_GadgetID   = SER_MIDICLK_ID;
    ourGad[2] = gd->gd_LastAdded = BMCreateGadget(gd,CYCLE_KIND,
                                      GTCY_Labels,     AutoLabels(midiAuto,midiLabels,midiLabels[ma ? ma : mb],midiAutoText),
                                      GTCY_Active,     AutoActive(AUTO_MIDICLK,(HWINFO[48] >> 16) & 3),
                                      TAG_DONE);

    /* Wi-Fi Link Peer: the modem port as a UDP link through the DaynaPORT (devices/serial.c "Wi-Fi link",
     * scsi.c serlink_tick): empty off, an IPv4 address the peer, "Any" any sender (HWINFO[48] bit 21, [49]) */
    LinkText();
    LRow(gd);
    ng.ng_GadgetText = MSG_SER_LINK;
    ng.ng_GadgetID   = SER_LINK_ID;
    ourGad[4] = gd->gd_LastAdded = BMCreateGadget(gd,STRING_KIND,
                                      GTST_MaxChars,   15,
                                      GTST_String,     serLinkText,
                                      TAG_DONE);

    CompletePage(gd);
}

static VOID SerUse(struct GlobalData *gd)
{
ULONG c = 0, b = 0, m = 0, p = 0, peer = 0;
LONG  v;

    GT_GetGadgetAttrs(ourGad[0],window,NULL,GTMX_Active,&c,TAG_DONE);
    GT_GetGadgetAttrs(ourGad[1],window,NULL,GTCY_Active,&b,TAG_DONE);
    GT_GetGadgetAttrs(ourGad[2],window,NULL,GTCY_Active,&m,TAG_DONE);
    GT_GetGadgetAttrs(ourGad[3],window,NULL,GTCY_Active,&p,TAG_DONE);
    HWINFO[48] &= 0x3FFF03;                                /* other bits reserved 0 (bootcfg.h) */
    if ((v = LinkParse(((struct StringInfo *)ourGad[4]->SpecialInfo)->Buffer,&peer)) >= 0)
    {
        HWINFO[48] = (HWINFO[48] & ~0x200000) | (v ? 0x200000 : 0);   /* the Wi-Fi link (bootcfg.h CFG_LINK) */
        HWINFO[49] = v ? peer : 0;
    }
    else
        puts_("[bootmenu] Wi-Fi Link Peer: not an IPv4 address, unchanged\n");
    LinkText();
    puts_("[bootmenu] Wi-Fi link: ");
    puts_(serLinkText[0] ? serLinkText : "off");
    puts_("\n");
    if ((v = AutoTake(AUTO_MIDICLK,m)) >= 0)
        HWINFO[48] = (HWINFO[48] & ~0xF0000) | ((ULONG)v << 16) | ((ULONG)v << 18);   /* both ports */
    if ((v = AutoTake(AUTO_PAULASER,p)) >= 0)
        HWINFO[48] = (HWINFO[48] & ~0x100000) | (v ? 0x100000 : 0);
    if ((v = AutoTake(AUTO_CONSOLE,c)) >= 0)
        HWINFO[48] = (HWINFO[48] & ~3) | (v ? 1 : 0);
    if ((v = AutoTake(AUTO_BAUD,b)) >= 0)
        HWINFO[48] = (HWINFO[48] & ~0xFF00) | ((ULONG)baudIndex[v < 12 ? v : 6] << 8);
    AutoResolve();
}


#define MEM_LIST_H (14 * 8 + 4)               /* Installed RAM: 14 lines and the border */

static VOID __attribute__((noinline)) MemPage(struct GlobalData *gd)
{
struct NewGadget ng;
ULONG act;
UWORD h1 = 20 + MEM_LIST_H + 10, h2, y;

    MemFill(gd);
    act = MemChoices();
    h2  = Max(BoxH(0,1,LabelN(memLabels),0),BoxH(0,3,0,0));
    y   = PageTop(h1 + GAP + h2);
    PreparePage(gd,&ng,MSG_MEM_TITLE);
    OurButtons(gd,MEM_USE_ID);

    Box(gd,BODY_X,y,BODY_W,h1,MSG_MEM_INSTALLED);
    ListAt(gd,BODY_W - 2 * PAD,MEM_LIST_H);
    ng.ng_GadgetID   = MEM_LIST_ID;
    gd->gd_LastAdded = BMCreateGadget(gd,LISTVIEW_KIND,
                                      GTLV_Labels,     &memList,
                                      GTLV_ReadOnly,   TRUE,
                                      GTLV_ScrollWidth,18,
                                      TAG_DONE);

    y += h1 + GAP;
    Box(gd,BODY_X,y,BODY_W,h2,MSG_HW_MEMORY);
    MxAt(gd,memLabels,NULL);
    ng.ng_GadgetText = MSG_HW_MEMORY;
    ng.ng_GadgetID   = MEM_CHOICE_ID;
    ourGad[0] = gd->gd_LastAdded = BMCreateGadget(gd,MX_KIND,
                                      GTMX_Labels,     memLabels,
                                      GTMX_Spacing,    MXSP,
                                      GTMX_Active,     act,
                                      TAG_DONE);

    LRow(gd);
    ng.ng_Width      = narrow ? FIELD_W - 8 - 10 * 8 : 180; /* 10 characters: "1023.75 MB" */
    memSizeX         = ng.ng_LeftEdge + ng.ng_Width + 8;    /* the size right of the slider */
    memSizeY         = ng.ng_TopEdge + 9;
    ng.ng_GadgetText = MSG_MEM_SIZE;
    ng.ng_GadgetID   = MEM_SIZE_ID;
    ourGad[1] = gd->gd_LastAdded = BMCreateGadget(gd,SLIDER_KIND,
                                      GTSL_Min,        0,
                                      GTSL_Max,        memLevels ? memLevels - 1 : 0,
                                      GTSL_Level,      memLevel,
                                      GA_RelVerify,    TRUE,
                                      GA_Immediate,    TRUE,
                                      GA_Disabled,     !memLevels,
                                      TAG_DONE);
    MemShowSize(gd);

    /* Chip RAM: sizes that leave less than the 1 MB block and 1 MB of fast RAM are ghosted */
    {
    ULONG i, total = 0, ghost = 0, code = HWINFO[17] >> 29, cact;

        for (i = 0; i < MEMINFO->ram_n && i < 8; i++)
            total += MEMINFO->ram_sz[i];
        for (i = 0; i < 5; i++)
            if (total && chipRamSize[i] + 0x00200000 > total)
                ghost |= 1 << (i + 1);
        AutoLabels(chipRamAuto,chipRamLabels,MSG_MEM_CHIP2,chipRamText);
        cact = AutoActive(AUTO_CHIPRAM,code >= 1 && code <= 5 ? code - 1 : 2);
        At(COL2_X + PAD,y + 20);
        LRow(gd);
        ng.ng_GadgetText = MSG_MEM_CHIPRAM;
        ng.ng_GadgetID   = MEM_CHIPRAM_ID;
        ourGad[2] = gd->gd_LastAdded = BMCreateGadget(gd,CYCLE_KIND,
                                          GTCY_Labels,     chipRamAuto,
                                          GTCY_Active,     cact,
                                          TAG_DONE);
        GhostEntries(gd,ourGad[2],CYCLE_KIND,&ng,chipRamAuto,ghost,cact);

        /* Picasso96 Memory: without a video chip, with 24-bit addressing (its user mode cannot reach
         * the board memory at $3E000000), or more than leaves 4 MB of the RAM: ghosted */
        code = hwxValid() ? HWX[7] & 7 : 0;
        ghost = 0;
        for (i = 1; i < 5; i++)
            if (!capVideo() || (hwxValid() && (HWX[7] & 0x100)) || (total && (0x00080000UL << i) + 0x00400000 > total))
                ghost |= 1 << (i + 1);
        AutoLabels(p96MemAuto,p96MemLabels,MSG_MEM_P96NONE,p96MemText);
        cact = AutoActive(AUTO_P96MEM,code >= 2 && code <= 5 ? code - 1 : 0);
        LRow(gd);
        ng.ng_GadgetText = MSG_MEM_P96;
        ng.ng_GadgetID   = MEM_P96_ID;
        ourGad[3] = gd->gd_LastAdded = BMCreateGadget(gd,CYCLE_KIND,
                                          GTCY_Labels,     p96MemAuto,
                                          GTCY_Active,     cact,
                                          TAG_DONE);
        GhostEntries(gd,ourGad[3],CYCLE_KIND,&ng,p96MemAuto,ghost,cact);
    }

    LRow(gd);
    ng.ng_GadgetText = MSG_MEM_DISKCACHE;
    ng.ng_GadgetID   = MEM_DISKCACHE_ID;
    ourGad[4] = gd->gd_LastAdded = BMCreateGadget(gd,CYCLE_KIND,
                                      GTCY_Labels,     diskCacheLabels,
                                      GTCY_Active,     hwxValid() && (HWX[7] & 0x200) ? 1 : 0,
                                      TAG_DONE);
    CompletePage(gd);
}

static VOID MemSlider(struct GlobalData *gd, UWORD level)
{
    memLevel = level;
    MemShowSize(gd);
    GT_SetGadgetAttrs(ourGad[0],window,NULL,GTMX_Active,memCustom,TAG_DONE);
}

static VOID __attribute__((noinline)) MemUse(struct GlobalData *gd)
{
ULONG c = 0;
LONG  l;

    GT_GetGadgetAttrs(ourGad[0],window,NULL,GTMX_Active,&c,TAG_DONE);
    if (AutoTake(AUTO_MEMORY,c) >= 0)
        HWINFO[18] = c == memCustom ? (memLevels ? MemValue(memLevel) : 0xFFFFFFFF) : memVal[c];
    c = 0;
    GT_GetGadgetAttrs(ourGad[2],window,NULL,GTCY_Active,&c,TAG_DONE);
    if ((l = AutoTake(AUTO_CHIPRAM,c)) >= 0)
        HWINFO[17] = (HWINFO[17] & ~0xE0000000) | ((ULONG)(l + 1) << 29);
    c = 0;
    GT_GetGadgetAttrs(ourGad[3],window,NULL,GTCY_Active,&c,TAG_DONE);
    if ((l = AutoTake(AUTO_P96MEM,c)) >= 0)
        HWX[7] = (HWX[7] & ~7) | (ULONG)(l + 1);
    c = 0;
    GT_GetGadgetAttrs(ourGad[4],window,NULL,GTCY_Active,&c,TAG_DONE);
    HWX[7] = (HWX[7] & ~0x200) | (c ? 0x200 : 0);
    HWINFO[17] = (HWINFO[17] & ~0x30000) | 0x20000;
    AutoResolve();
}

/* the settings in effect as a settings block (bootcfg.h, version 10): the settings block and profiles */
static BOOL BuildSettings(struct GlobalData *gd, ULONG *b)
{
static const char tag[] = "Boot settings (Early Startup Control)";
ULONG            i, l, s = 0, s2 = 0;
struct PickRec   *pr;

    if (!hwValid() || !HWINFO[23])
        return FALSE;
    pr = PickRecord(gd);                     /* the file pickers' search choices (read first) */
    memset(b,0,512);
    b[0] = 0x414F5343;                     /* 'AOSC', version 11 (bootcfg.h CFG_VERSION) */
    b[1] = 11;
    b[2] = hwChip() < 3 ? hwChip() + 1 : 3;
    l    = HWINFO[18];                     /* bootcfg.h: 0 all, 1 8 MB, 2 chip only, else the limit in bytes */
    b[3] = l == 0xFFFFFFFF ? 0 : l == 0 ? 2 : l == 0x00800000 ? 1 : l;
    b[4] = (HWINFO[17] >> 8) & 3;          /* bit 0 P96 off, bit 1 joystick layer on */
    b[5] = (HWINFO[17] >> 12) & 3;
    b[6] = HWINFO[19]; b[7] = HWINFO[20]; b[8] = HWINFO[21] | 0xFF;
    b[9] = HWINFO[48] & 0x3FFF03;           /* bootcfg.h CFG_SER */
    for (i = 0; i < 10; i++)
        s += b[i];
    b[10] = ~s;
    b[11] = HWINFO[1] >= 4 ? HWINFO[41] : 0;   /* Display Mode; [12] no Mac restart pending */
    for (i = 0; i < 13; i++)
        s2 += b[i];
    b[13] = ~s2;
    b[14] = (((HWINFO[17] >> 20) & 7) << 4) | ((HWINFO[17] >> 24) & 0xF) | ((hwxValid() ? HWX[6] & 7 : 0) << 8)
          | ((HWINFO[17] >> 29) & 7) << 13     /* machine settings: floppy drives, CPU Options, chip RAM size, */
          | (HWINFO[14] == 2 ? 0x10000 : 0)    /* Display Updates (version 6), */
          | (HWINFO[17] & 4 ? 0x20000 : 0)     /* Agnus NTSC (version 9), */
          | (HWINFO[17] & 0x20 ? 0x100000 : 0) /* CD Audio by the drive, */
          | (HWINFO[17] & 0x40 ? 0x200000 : 0) /* Chip Set Display: Second, */
          | ((HWINFO[17] >> 10) & 3) << 22 | ((HWINFO[17] >> 14) & 3) << 24   /* the game pad's and the second keys' places, */
          | (hwChip() == 3 ? 0x40000 : 0)      /* the chip set CD32 (version 10), */
          | (hwChip() == 4 ? 0x80000 : 0);     /* Chunky (version 11) */
    for (s2 = 0, i = 0; i < 15; i++)
        s2 += b[i];
    b[15] = ~s2;
    b[48] = AutoMask();                      /* from version 4: automatic mask, Paula level (autocfg.h) */
    b[49] = hwxValid() ? HWX[3] : PAULA_MINIMUM;
    b[50] = ~(b[48] + b[49]);
    CopyMem((APTR)tag,(UBYTE *)b + 64,sizeof(tag));
    CopyMem(pr,b + 64,sizeof(*pr));
    b[51] = 0xFF;                            /* set from no profile (Set As Default: its number) */
    b[52] = ~b[51];
    b[53] = hwxValid() ? HWX[7] & 0x307 : 0; /* the RAM layout's word (boot/memmap.h) */
    b[54] = ~b[53];
    b[55] = 512;                             /* version 7: the record's length (bootcfg.h CFG_LEN) */
    b[56] = ~b[55];
    b[40] = HWINFO[48] & 0x200000 ? HWINFO[49] : 0;   /* version 8: the Wi-Fi link's peer */
    b[41] = ~b[40];
    return TRUE;
}

/* "Save": the settings block of the boot disk (bootcfg.h), CMD_WRITE through macscsi.device */
static VOID SaveSettings(struct GlobalData *gd)
{
ULONG *b, lba = HWINFO[23];
LONG   err = -1;

    if (!(b = AllocMem(512,MEMF_PUBLIC | MEMF_CLEAR)))
        return;
    if (BuildSettings(gd,b))
        err = SettingsIO(gd,CMD_WRITE,b);
    FreeMem(b,512);
    if (!err)
        DrvIO(TRUE,0,DrvRecord());           /* the drives record next to it (drives.h) */
    puts_(err ? "[bootmenu] settings not saved, error " : "[bootmenu] settings saved to block ");
    dec_(err ? (ULONG)-err : lba);
    puts_("\n");
}

/* aos68kmac: profiles (docs/bootmenu.md "Profiles"). Up to 8 named full configurations per disk, each a
 * settings block (bootcfg.h, version 4 or later) with its name at byte 128, profile n at the settings
 * block's LBA - 2 - n; "Automatic" is built in (every setting automatic) and cannot be renamed or
 * deleted. Set As Default writes the profile into the settings block ([51] = n). A number key 1-8
 * held at startup chooses a profile without the menu (ProfileKey). */
#define PROF_N    8
#define PROF_NAME 128                       /* byte offset of the name */
static char         profName[PROF_N + 1][32];
static BOOL         profUsed[PROF_N + 1];
static ULONG        profDefault, profSel;
static struct List  profList;
static struct Node  profNodes[PROF_N + 1];
static char         profText[PROF_N + 1][56];
static struct Gadget *profGad[6];           /* list, name, Save As, Rename, Delete, Set As Default */

static ULONG ProfLba(ULONG n) { return HWINFO[23] - BMOD_TABLE - n; }
static BOOL  ProfValid(const ULONG *b) { return b[0] == 0x414F5343 && b[1] >= 4 && (b[1] < 7 || (b[56] == ~b[55] && b[55] >= 512)) && b[50] == ~(b[48] + b[49]); }   /* bootcfg.h CFG_LEN_OK: later versions too */

/* a profile's RAM layout settings: chip RAM size, Picasso96 memory, 24-bit addressing (boot/memmap.h) */
static VOID __attribute__((noinline)) ProfLayout(const ULONG *b)
{
    HWINFO[17] = (HWINFO[17] & ~0xE0000000) | (((b[14] >> 13) & 7) < 6 ? (b[14] & 0xE000) << 16 : 0);
    HWX[7] = b[54] == ~b[53] ? b[53] & 0x307 : 0;
}

/* a profile's settings into HWINFO and HWX; what does not fit this machine: Automatic */
static VOID ProfileApply(const ULONG *b, ULONG n)
{
    HwxInit();
    if (n)
    {
        HWINFO[17] = (HWINFO[17] & ~0x0F73331F) | (b[2] & 3) | (b[2] != 3 ? 0 : b[1] >= 11 && (b[14] & 0x80000) ? 16 : b[1] >= 10 && (b[14] & 0x40000) ? 8 : 0)
                   | (b[1] >= 9 && (b[14] & 0x20000) ? 4 : 0) | ((b[4] & 1) ? 0x100 : 0) | ((b[4] & 2) ? 0x200 : 0)
                   | ((b[5] & 3) << 12) | (((b[14] >> 4) & 7) << 20) | ((b[14] & 7) <= 6 ? (b[14] & 0xF) << 24 : 0);
        HWINFO[17] = (HWINFO[17] & ~0x60) | (b[14] & 0x100000 ? 0x20 : 0) | (b[14] & 0x200000 ? 0x40 : 0);   /* CD Audio, Chip Set Display */
        HWINFO[17] = (HWINFO[17] & ~0xCC00) | ((b[14] >> 22) & 3) << 10 | ((b[14] >> 24) & 3) << 14;   /* the game pad's and the second keys' places */
        HWINFO[18] = b[3] == 0 ? 0xFFFFFFFF : b[3] == 1 ? 0x00800000 : b[3] == 2 ? 0 : b[3];
        HWINFO[19] = b[6]; HWINFO[20] = b[7]; HWINFO[21] = b[8] | 0xFF;
        HWINFO[48] = b[9] & (b[1] >= 8 ? 0x3FFF03 : b[1] >= 5 ? 0x1FFF03 : 0xFF03);   /* bootcfg.h CFG_SER; MIDI bits from version 5, the Wi-Fi link from 8 */
        HWINFO[49] = b[1] >= 8 && b[41] == ~b[40] ? b[40] : 0;
        if (b[1] < 8 || b[41] != ~b[40])
            HWINFO[48] &= ~0x200000;
        if (HWINFO[1] >= 4)
            HWINFO[41] = b[11];
        HWX[2] = b[48];
        HWX[3] = b[49] < PAULA_LEVELS ? b[49] : PAULA_MINIMUM;
        HWX[6] = ((b[14] >> 8) & 7) <= 4 ? (b[14] >> 8) & 7 : 0;   /* CPU Caches */
        HWINFO[14] = b[1] >= 6 && (b[14] & 0x10000) ? 2 : 1;       /* Display Updates */
        if (b[1] < 5)
            HWX[2] |= AUTO_MIDICLK | AUTO_PAULASER;               /* settings a version does not hold: Automatic */
        if (b[1] < 6)
            HWX[2] |= AUTO_UPDATES;                               /* (as stage 2's cfg_load) */
        if (b[1] < 9)
            HWX[2] |= AUTO_NTSC;
        ProfLayout(b);
        HWX[2] = auto_fit((const volatile unsigned int *)Caps(),HWX[2],(volatile unsigned int *)HWINFO,(volatile unsigned int *)HWX);
    }
    else
        HWX[2] = AUTO_ALL;
    HWINFO[17] = (HWINFO[17] & ~0x30000) | 0x20000;
    AutoResolve();
    HWX[4] = n;
    DrvApply(n);
}

/* the profiles of the disk and the default's number */
static VOID ProfLoad(struct GlobalData *gd)
{
ULONG *b, n, i;

    for (n = 0; n <= PROF_N; n++)
        profUsed[n] = FALSE;
    strcpy(profName[0],MSG_PROF_AUTO);
    profUsed[0]   = TRUE;
    profDefault   = 0;
    if (!hwValid() || !HWINFO[23] || !(b = AllocMem(512 * (PROF_N + 1),MEMF_PUBLIC | MEMF_CLEAR)))
        return;
    if (!bmc->disk_io(0,ProfLba(PROF_N),PROF_N,b))      /* profile 8 first, profile 1 last */
        for (n = 1; n <= PROF_N; n++)
        {
            ULONG *p = b + 128 * (PROF_N - n);
            if (ProfValid(p))
            {
                UBYTE *nm = (UBYTE *)p + PROF_NAME;
                for (i = 0; i < 31 && nm[i]; i++)
                    profName[n][i] = nm[i];
                profName[n][i] = 0;
                profUsed[n] = TRUE;
            }
        }
    if (!SettingsIO(gd,CMD_READ,b) && b[0] == 0x414F5343)     /* saved settings: no default profile, */
    {                                                         /* unless Set As Default wrote them */
        profDefault = ~0;
        if (b[1] >= 4 && b[52] == ~b[51] && b[51] <= PROF_N && profUsed[b[51]])
            profDefault = b[51];
    }
    FreeMem(b,512 * (PROF_N + 1));
}

static VOID ProfRefresh(struct GlobalData *gd)
{
ULONG n;

    if (profGad[0])
        GT_SetGadgetAttrs(profGad[0],window,NULL,GTLV_Labels,~0,TAG_DONE);
    NewList(&profList);
    for (n = 0; n <= PROF_N; n++)
    {
        if (!profUsed[n])
            continue;
        if (n)
            sprintf(profText[n],"%ld  %s",n,profName[n]);
        else
            sprintf(profText[n],"   %s",profName[n]);
        if (n == profDefault)
            strcpy(profText[n] + strlen(profText[n]),MSG_PROF_MARKDEF);
        if (hwxValid() && HWX[4] == n && (n || HWX[2] == AUTO_ALL))
            strcpy(profText[n] + strlen(profText[n]),MSG_PROF_MARKUSE);
        profNodes[n].ln_Name = profText[n];
        AddTail(&profList,&profNodes[n]);
    }
    if (profGad[0])
    {
        GT_SetGadgetAttrs(profGad[0],window,NULL,GTLV_Labels,&profList,TAG_DONE);
        GhostGadget(gd,profGad[3],!profSel,MSG_PROF_RENAME);    /* Automatic is built in */
        GhostGadget(gd,profGad[4],!profSel,MSG_PROF_DELETE);
    }
}

/* list index of a profile (the list leaves empty slots out) and back */
static ULONG ProfIndex(ULONG n) { ULONG i, k = 0; for (i = 0; i < n; i++) if (profUsed[i]) k++; return k; }
static ULONG ProfOfIndex(ULONG k) { ULONG n; for (n = 0; n <= PROF_N; n++) if (profUsed[n] && !k--) return n; return 0; }

#define PROF_LIST_H (10 * 8 + 4)            /* 10 lines and the border */
#define PROF_BTN_W  (narrow ? 124 : 180)
#define PROF_BTN_X  (BODY_X + BODY_W - PAD - PROF_BTN_W)
#define PROF_LIST_W (PROF_BTN_X - 8 - BODY_X - PAD)

static VOID ProfPage(struct GlobalData *gd)
{
struct NewGadget ng;
ULONG i;
UWORD h = 20 + PROF_LIST_H + 4 + ROW + 6, y = PageTop(h);

    for (i = 0; i < 6; i++)
        profGad[i] = NULL;
    ProfLoad(gd);
    profSel = hwxValid() && HWX[4] <= PROF_N && profUsed[HWX[4]] ? HWX[4] : 0;
    ProfRefresh(gd);
    PreparePage(gd,&ng,MSG_PROF_TITLE);

    Box(gd,BODY_X,y,BODY_W,h,MSG_PROF_LIST);
    ListAt(gd,PROF_LIST_W,PROF_LIST_H);
    ng.ng_GadgetID   = PROF_LIST_ID;
    profGad[0] = gd->gd_LastAdded = BMCreateGadget(gd,LISTVIEW_KIND,
                                      GTLV_Labels,       &profList,
                                      GTLV_ShowSelected, NULL,
                                      GTLV_Selected,     ProfIndex(profSel),
                                      TAG_DONE);

    WideRow(gd,4);
    ng.ng_Width      = BODY_X + PAD + PROF_LIST_W - WideX(4);   /* it ends with the list */
    ng.ng_GadgetText = MSG_PROF_NAME;
    ng.ng_GadgetID   = PROF_NAME_ID;
    profGad[1] = gd->gd_LastAdded = BMCreateGadget(gd,STRING_KIND,
                                      GTST_MaxChars,     31,
                                      GTST_String,       profSel ? profName[profSel] : "",
                                      TAG_DONE);

    At(PROF_BTN_X,y + 20);
    for (i = 0; i < 4; i++)
    {
        static STRPTR lab[] = { MSG_PROF_SAVEAS, MSG_PROF_RENAME, MSG_PROF_DELETE, MSG_PROF_DEFAULT };
        Row(gd);
        ng.ng_Width      = PROF_BTN_W;
        ng.ng_GadgetText = lab[i];
        ng.ng_GadgetID   = PROF_SAVEAS_ID + i;
        profGad[2 + i] = gd->gd_LastAdded = BMCreateGadget2(gd,BUTTON_KIND);
    }

    InfoLine(gd,MSG_PROF_INFO,INFO2_Y,1);
    ng.ng_TopEdge    = BTN_Y;
    ng.ng_Width      = BTN_W;
    PageButton(gd,USE_X,PROF_USE_ID,MSG_GFX_USE);
    PageButton(gd,CANCEL_X,PROF_CANCEL_ID,MSG_GFX_CANCEL);
    CompletePage(gd);
    ProfRefresh(gd);
}

static VOID ProfMessage(struct GlobalData *gd, STRPTR msg)
{
    InfoLine(gd,msg,INFO_Y,1);
    if (msg)
    {
        puts_("[bootmenu] ");
        puts_(msg);
        puts_("\n");
    }
}

/* Save As, Rename, Delete, Set As Default */
static VOID ProfAction(struct GlobalData *gd, ULONG id)
{
ULONG *b, n = profSel, i;
LONG   err = 0;
STRPTR name = ((struct StringInfo *)profGad[1]->SpecialInfo)->Buffer;

    ProfMessage(gd,NULL);
    if (!(b = AllocMem(512,MEMF_PUBLIC | MEMF_CLEAR)))
        return;
    switch (id)
    {
        case PROF_SAVEAS_ID : if (!name[0])
                              {
                                  ProfMessage(gd,MSG_PROF_NONAME);
                                  break;
                              }
                              for (n = 1; n <= PROF_N && profUsed[n]; n++)
                                  ;
                              if (n > PROF_N)
                              {
                                  ProfMessage(gd,MSG_PROF_FULL);
                                  break;
                              }
                              BuildSettings(gd,b);
                              for (i = 0; i < 31 && name[i]; i++)
                                  ((UBYTE *)b)[PROF_NAME + i] = name[i];
                              if (!(err = bmc->disk_io(1,ProfLba(n),1,b)))
                              {
                                  DrvIO(TRUE,n,DrvRecord());
                                  LOGF("[bootmenu] profile %ld saved: %s\n",n,name);
                                  profSel = n;
                              }
                              break;

        case PROF_RENAME_ID : if (!n || !name[0] || (err = bmc->disk_io(0,ProfLba(n),1,b)))
                                  break;
                              memset((UBYTE *)b + PROF_NAME,0,32);
                              for (i = 0; i < 31 && name[i]; i++)
                                  ((UBYTE *)b)[PROF_NAME + i] = name[i];
                              if (!(err = bmc->disk_io(1,ProfLba(n),1,b)))
                              {
                                  LOGF("[bootmenu] profile %ld renamed: %s\n",n,name);
                              }
                              break;

        case PROF_DELETE_ID : if (!n)
                                  break;
                              if (!(err = bmc->disk_io(1,ProfLba(n),1,b)))     /* zeros: an empty slot */
                              {
                                  LOGF("[bootmenu] profile %ld deleted\n",n);
                                  if (hwxValid() && HWX[4] == n)
                                      HWX[4] = 0;
                                  profSel = 0;
                              }
                              break;

        case PROF_DEFAULT_ID: if (n)
                                  err = bmc->disk_io(0,ProfLba(n),1,b);
                              else
                              {
                                  BuildSettings(gd,b);           /* Automatic: every setting automatic */
                                  b[48] = AUTO_ALL;
                                  b[50] = ~(b[48] + b[49]);
                                  memset((UBYTE *)b + PROF_NAME,0,32);
                              }
                              if (err)
                                  break;
                              b[51] = n; b[52] = ~n;
                              if (!(err = SettingsIO(gd,CMD_WRITE,b)))
                              {
                                  struct drv_rec *dr = (struct drv_rec *)b;      /* the profile's drives record with it */
                                  if (!n || DrvIO(FALSE,n,dr) || !drv_valid(dr))
                                      DrvClear(dr);
                                  DrvIO(TRUE,0,dr);
                                  LOGF("[bootmenu] default: profile %ld\n",n);
                              }
                              break;
    }
    FreeMem(b,512);
    if (err)
        ProfMessage(gd,MSG_PROF_IOERR);
    ProfLoad(gd);
    if (!profUsed[profSel])
        profSel = 0;
    ProfRefresh(gd);
    GT_SetGadgetAttrs(profGad[0],window,NULL,GTLV_Selected,ProfIndex(profSel),TAG_DONE);
}

/* Use: the selected profile's settings in effect (like Use on a settings page) */
static VOID ProfUse(struct GlobalData *gd)
{
ULONG *b, n = profSel;

    if (n && (b = AllocMem(512,MEMF_PUBLIC | MEMF_CLEAR)))
    {
        if (!bmc->disk_io(0,ProfLba(n),1,b) && ProfValid(b))
            ProfileApply(b,n);
        FreeMem(b,512);
    }
    else if (!n)
        ProfileApply(NULL,0);
    LOGF("[bootmenu] profile %ld in use\n",n);
}

/* aos68kmac: Kickstart Options (docs/bootmenu.md "Kickstart files"): the built-in Kickstart or a file of Devs/Kickstarts
 * on the AmigaDOS boot partition. The list, the check of a file when it is selected and the change to it are the
 * Kickstart file module's (kickfile/kickfile.c), loaded when it is first needed; the choice is part of the drives record
 * (drives.h), so Use, Save and the profiles hold it with the rest. */
#define KF_MAX 64
static int        (*kfMod)(const struct bm_calls *t, struct kf_req *rq);
static struct kf_file kfFiles[KF_MAX];
static struct Node    kfNodes[KF_MAX + 1];
static char           kfText[KF_MAX + 1][56];
static struct List    kfList;
static LONG           kfN, kfSel;           /* files; the entry selected: 0 the built-in one, -1 none (the choice stays) */

static int KfCall(int op, const char *name, struct kf_req *rq)
{
unsigned int size;
const char  *why;

    rq->op   = op;
    rq->name = name;
    rq->list = kfFiles;
    rq->max  = KF_MAX;
    if (!kfMod && !(kfMod = (APTR)bmc->mod_load(BMOD_KICK,&size,&why)))
    {
        strcpy(rq->why,why);
        return -1;
    }
    return kfMod(bmc,rq);
}

/* the end of the menu: the Kickstart chosen put in place when it is not the one that runs (this does not return), else
 * a ColdReboot, as after a refusal, which the start then shows (drives/drives.c Kickstart) */
static VOID Restart(VOID)
{
struct GlobalData  global;
struct GlobalData *gd = &global;
struct kf_state   *st = KFSTATE;
const char        *name = kf_choice(DrvRecord());
struct kf_req      rq;

    SysBase = (*((struct ExecBase **) 4));
    if (!kf_same(name,st->magic == KF_MAGIC ? st->loaded : ""))
        KfCall(KF_START,name,&rq);
    ColdReboot();
}

static VOID KfMessage(struct GlobalData *gd, STRPTR fmt, const char *name, const char *why)
{
char t[80];

    InfoLine(gd,NULL,INFO3_Y,1);
    InfoLine(gd,NULL,INFO2_Y,1);
    if (!fmt)
        return;
    sprintf(t,fmt,(ULONG)name);
    PutText(gd,t,0,INFO3_Y,WIDTH,1);
    LOGF("[bootmenu] %s\n",(ULONG)t);
    if (why)
    {
        sprintf(t,MSG_KF_WHY,(ULONG)why);
        PutText(gd,t,0,INFO2_Y,WIDTH,1);
        LOGF("[bootmenu] %s\n",(ULONG)t);
    }
}

static VOID KfEntry(struct GlobalData *gd, LONG i, const char *name, ULONG ver, ULONG rev, BOOL use)
{
char v[24];

    v[0] = 0;
    if (ver != 0xFFFF)
        sprintf(v,"%ld.%ld",ver,rev);
    sprintf(kfText[i],"%-31s %s%s",(ULONG)name,(ULONG)v,(ULONG)(use ? MSG_PROF_MARKUSE : ""));
    kfNodes[i].ln_Name = kfText[i];
    AddTail(&kfList,&kfNodes[i]);
}

static VOID KfPage(struct GlobalData *gd)
{
struct NewGadget  ng;
struct kf_state  *st = KFSTATE;
const char       *name = kf_choice(DrvRecord()), *run = st->magic == KF_MAGIC ? st->loaded : "";
volatile UWORD   *ks = (volatile UWORD *)0x00F80000;
struct kf_req     rq;
LONG              i;

    kfN   = KfCall(KF_LIST,"",&rq);
    kfSel = name[0] ? -1 : 0;
    NewList(&kfList);
    KfEntry(gd,0,MSG_KF_BUILTIN,run[0] ? st->ver : ks[6],run[0] ? st->rev : ks[7],!run[0]);
    for (i = 0; i < kfN; i++)
    {
        KfEntry(gd,i + 1,kfFiles[i].name,kfFiles[i].ver,kfFiles[i].rev,run[0] && kf_same(run,kfFiles[i].name));
        if (kf_same(name,kfFiles[i].name))
            kfSel = i + 1;
    }
    LOGF("[bootmenu] Kickstart files: %ld\n",kfN);
    PreparePage(gd,&ng,MSG_KF_TITLE);
    OurButtons(gd,KF_USE_ID);

    PutText(gd,MSG_KF_LIST,LIST_X,HEAD_Y,-1,2);
    At(BODY_X,LIST_Y);
    ListAt(gd,BODY_W,LIST_H);
    ng.ng_GadgetID   = KF_LIST_ID;
    gd->gd_LastAdded = BMCreateGadget(gd,LISTVIEW_KIND,
                                      GTLV_Labels,       &kfList,
                                      GTLV_ShowSelected, NULL,
                                      GTLV_Selected,     kfSel < 0 ? ~0 : kfSel,
                                      TAG_DONE);
    InfoLine(gd,MSG_KF_INFO,INFO_Y,1);
    CompletePage(gd);
    if (kfN < 0)
        KfMessage(gd,MSG_KF_NOLIST,"",rq.why);
    else if (kfSel < 0)
        KfMessage(gd,MSG_KF_NOTFOUND,name,NULL);
}

/* an entry of the list: a file is read and checked at once */
static VOID KfSelect(struct GlobalData *gd, UWORD i)
{
struct kf_req rq;

    if (i > kfN)
        return;
    kfSel = i;
    KfMessage(gd,NULL,NULL,NULL);
    if (i && KfCall(KF_CHECK,kfFiles[i - 1].name,&rq))
        KfMessage(gd,MSG_KF_NOTUSABLE,kfFiles[i - 1].name,rq.why);
}

static VOID KfUse(struct GlobalData *gd)
{
struct drv_rec *r = DrvRecord();

    if (kfSel >= 0)
    {
        memset(r->kick,0,sizeof(r->kick));
        r->flags &= ~DRVF_KICK;
        if (kfSel)
        {
            r->flags |= DRVF_KICK;
            strcpy(r->kick,kfFiles[kfSel - 1].name);
        }
        r->sum = drv_sum(r);
    }
    LOGF("[bootmenu] Kickstart: %s\n",(ULONG)(kf_choice(r)[0] ? r->kick : MSG_KF_BUILTIN));
}

/*****************************************************************************/

/* a number key n held at startup (stage 2 or the stub: HWX[5]): profile n in effect, then
 * ColdReboot, which applies it as Boot after Use does; an empty slot starts as usual */
static VOID ProfileKey(ULONG n)
{
struct GlobalData  global;
struct GlobalData *gd = &global;
ULONG             *b;

    memset(gd,0,sizeof(global));
    SysBase = (*((struct ExecBase **) 4));
    if (!hwValid() || !HWINFO[23] || n < 1 || n > PROF_N || !(b = AllocMem(512,MEMF_PUBLIC | MEMF_CLEAR)))
        return;
    if (!bmc->disk_io(0,ProfLba(n),1,b) && ProfValid(b))
    {
        ProfileApply(b,n);
        LOGF("[bootmenu] profile %ld: %s (number key), ColdReboot\n",n,(UBYTE *)b + PROF_NAME);
        Restart();
    }
    LOGF("[bootmenu] Not found: profile %ld (empty slot)\n",n);
    FreeMem(b,512);
}

/*****************************************************************************/


static VOID EventLoop(struct GlobalData *gd, BOOL sysCheck)
{
ULONG                class;
UWORD                icode;
struct IntuiMessage *msg;
struct Custom       *chips = &custom;
struct Gadget       *gad;
BOOLEAN              quit;
struct BMNode       *node;
STRPTR               state;

    quit = FALSE;
    while (!quit)
    {
        WaitPort(window->UserPort);
        if (msg = GT_GetIMsg(window->UserPort))
        {
            class = msg->Class;
            icode = msg->Code;
            gad   = msg->IAddress;
            GT_ReplyIMsg(msg);

            if (class == IDCMP_RAWKEY)
            {
                if (joyPage && joySel >= 0)
                {
                    if (icode < 0x80)
                        JoyAssign(gd,icode);
                }
                else if (icode < 0x80)  /* key down */
                {
                    gd->gd_NTSC = !gd->gd_NTSC;
                    chips->beamcon0 = (gd->gd_NTSC? 0x0000 : 0x0020);
                }
            }
            else if ((class == IDCMP_MOUSEMOVE || class == IDCMP_GADGETDOWN) && gad && gad->GadgetID == MEM_SIZE_ID)
            {
                MemSlider(gd,icode);
            }
            else if ((class == IDCMP_GADGETUP || class == IDCMP_GADGETDOWN) && gad && GhostEvent(gd,gad,&icode))
            {
                /* a ghosted entry: refused (GhostEvent) */
            }
            else if (class == IDCMP_GADGETDOWN && gad && gad->GadgetID == HW_CHIPSET_ID)
            {
                HwInfo(gd,icode);
            }
            else if (class == IDCMP_GADGETDOWN && gad && gad->GadgetID == CPU_CPU_ID)
            {
                CpuChosen(gd,icode);
            }
            else if (class == IDCMP_GADGETUP)
            {
                switch (gad->GadgetID)
                {
                    case MAIN_BOOT_ID    : BootPage(gd);
                                           break;

                    case MAIN_GFX_ID     : GfxPage(gd);
                                           break;

#ifndef NO_DIAGNOSTIC
                    case MAIN_DIAG_ID    : DiagnosticPage(gd);
                                           break;
#endif

                    case MAIN_HW_ID      : HwPage(gd);
                                           break;

                    case MAIN_CPU_ID     : CpuPage(gd);
                                           break;

                    case CPU_SAVE_ID     : CpuUse(gd);
                                           SaveSettings(gd);
                                           MainPage(gd);
                                           break;

                    case CPU_USE_ID      : CpuUse(gd);
                    case CPU_CANCEL_ID   : MainPage(gd);
                                           break;

                    case MAIN_KF_ID      : KfPage(gd);
                                           break;

                    case KF_LIST_ID      : KfSelect(gd,icode);
                                           break;

                    case KF_SAVE_ID      : KfUse(gd);
                                           SaveSettings(gd);
                                           MainPage(gd);
                                           break;

                    case KF_USE_ID       : KfUse(gd);
                    case KF_CANCEL_ID    : MainPage(gd);
                                           break;

                    case MAIN_JOY_ID     : JoyPage(gd);
                                           break;

                    case MAIN_SER_ID     : SerPage(gd);
                                           break;

                    case MAIN_CHECK_ID   : FullCheckPage(gd,NULL);
                                           break;

                    case CHECK_RESTART_ID: FullCheckRestart(gd);
                                           break;

                    case CHECK_CANCEL_ID : MainPage(gd);
                                           break;

                    case MAIN_HWDIAG_ID  : HwDiagPage(gd);
                                           break;

                    case HWD_FAULT_ID    : FaultPage(gd);
                                           break;

                    case FLT_SAVE_ID     : InfoLine(gd,fault_save(fltText,fltBytes,fltLba) ? MSG_FLT_NOTSAVED : MSG_FLT_SAVED,INFO_Y,2);
                                           break;

                    case FLT_CANCEL_ID   : MainPage(gd);
                                           FaultFree(gd);
                                           break;

                    case MAIN_PROF_ID    : ProfPage(gd);
                                           break;

                    case PROF_LIST_ID    : profSel = ProfOfIndex(icode);
                                           GT_SetGadgetAttrs(profGad[1],window,NULL,GTST_String,profSel ? profName[profSel] : "",TAG_DONE);
                                           ProfRefresh(gd);
                                           break;

                    case PROF_SAVEAS_ID  :
                    case PROF_RENAME_ID  :
                    case PROF_DELETE_ID  :
                    case PROF_DEFAULT_ID : ProfAction(gd,gad->GadgetID);
                                           break;

                    case PROF_USE_ID     : ProfUse(gd);
                    case PROF_CANCEL_ID  : MainPage(gd);
                                           break;

                    case MAIN_OPTIMAL_ID : HwxInit();             /* every setting Automatic (autocfg.h) */
                                           HWX[2] = AUTO_ALL;
                                           AutoResolve();
                                           HWINFO[17] = (HWINFO[17] & ~0x30000) | 0x20000;
                                           puts_("[bootmenu] Optimal Settings: every setting Automatic\n");
                                           break;

                    case HW_SAVE_ID      : HwUse(gd);
                                           SaveSettings(gd);
                                           MainPage(gd);
                                           break;

                    case HW_USE_ID       : HwUse(gd);
                    case HW_CANCEL_ID    : MainPage(gd);
                                           break;

                    case HW_MEMOPT_ID    : HwKeep(gd);
                                           MemPage(gd);
                                           break;

                    case FD_HW_ID        : HwKeep(gd);
                                           FdPage(gd);
                                           break;

                    case FD_SAVE_ID      : FdUse(gd);
                                           SaveSettings(gd);
                                           FdDone();
                                           HwPage(gd);
                                           break;

                    case FD_USE_ID       : FdUse(gd);
                    case FD_CANCEL_ID    : FdDone();
                                           HwPage(gd);
                                           break;

                    case FD_DISK_ID      :
                    case FD_DISK_ID + 1  :
                    case FD_DISK_ID + 2  :
                    case FD_DISK_ID + 3  : FdCycle(gd,gad->GadgetID - FD_DISK_ID,icode);
                                           break;

                    case HD_HW_ID        : HwKeep(gd);
                                           HdPage(gd);
                                           break;

                    case HD_SAVE_ID      : HdUse(gd);
                                           SaveSettings(gd);
                                           HdDone();
                                           HwPage(gd);
                                           break;

                    case HD_USE_ID       : HdUse(gd);
                    case HD_CANCEL_ID    : HdDone();
                                           HwPage(gd);
                                           break;

                    case HD_DISK_ID      :
                    case HD_DISK_ID + 1  :
                    case HD_DISK_ID + 2  :
                    case HD_DISK_ID + 3  : HdCycle(gd,gad->GadgetID - HD_DISK_ID,icode);
                                           break;

                    case HD_SYS_ID       : HdSysCycle(gd,icode);
                                           break;

                    case MEM_SAVE_ID     : MemUse(gd);
                                           SaveSettings(gd);
                                           HwPage(gd);
                                           break;

                    case MEM_USE_ID      : MemUse(gd);
                    case MEM_CANCEL_ID   : HwPage(gd);
                                           break;

                    case MEM_SIZE_ID     : MemSlider(gd,icode);
                                           break;

                    case JOY_SAVE_ID     : JoyUse(gd);
                                           SaveSettings(gd);
                                           MainPage(gd);
                                           break;

                    case JOY_USE_ID      : JoyUse(gd);
                    case JOY_CANCEL_ID   : MainPage(gd);
                                           break;

                    case JOY_KEYS_ID     : joySel = icode;
                                           JoyRefreshList(gd);
                                           break;

                    case JOY_KEYPAD_ID   : JoyPreset(gd,keysKeypad);
                                           break;

                    case JOY_CURSOR_ID   : JoyPreset(gd,keysCursor);
                                           break;

                    case JOY_DEFAULTS_ID : JoyPreset(gd,keysKeypad);
                                           GT_SetGadgetAttrs(ourGad[0],window,NULL,GTMX_Active,0,TAG_DONE);
                                           GT_SetGadgetAttrs(ourGad[1],window,NULL,GTMX_Active,0,TAG_DONE);
                                           break;

                    case SER_SAVE_ID     : SerUse(gd);
                                           SaveSettings(gd);
                                           MainPage(gd);
                                           break;

                    case SER_USE_ID      : SerUse(gd);
                    case SER_CANCEL_ID   : MainPage(gd);
                                           break;

                    case MAIN_DOBOOT_ID  : InstallKickTag(gd);
                                           quit = TRUE;
                                           break;

                    case MAIN_DOBOOTNS_ID: gd->gd_Config->bc_StartupSequence = FALSE;
                                           InstallKickTag(gd);
                                           quit = TRUE;
                                           break;

                    case GFX_USE_ID      : GT_GetGadgetAttrs(gd->gd_DisplayTypeGad,window,NULL,GTMX_Active,&gd->gd_Config->bc_Mode,TAG_DONE);
                                           GT_GetGadgetAttrs(gd->gd_ChipTypeGad,window,NULL,GTMX_Active,&gd->gd_Config->bc_Chip,TAG_DONE);

                    case GFX_CANCEL_ID   : MainPage(gd);
                                           break;

                    case DIAG_CONTINUE_ID:
#ifndef NO_DIAGNOSTIC
                                           if (sysCheck)
                                               quit = TRUE;
                                           else
                                               MainPage(gd);
#else
					   quit = TRUE;
#endif
                                           break;

                    case BOOT_USE_ID     : node = (struct BMNode *)gd->gd_Config->bc_Devices.mlh_Head;
                                           while (node->bn_Link.ln_Succ)
                                           {
                                               node->bn_Enabled = node->bn_TempEnabled;
                                               node = (struct BMNode *)node->bn_Link.ln_Succ;
                                           }
                                           gd->gd_Config->bc_BootDevice = (struct BMNode *)((ULONG)gd->gd_BootDev->ln_Name - BNNAMEOFFSET);
                                           Remove(gd->gd_BootDev);
                                           AddHead((struct List *)&gd->gd_BootDevices,gd->gd_BootDev);
                                           GT_GetGadgetAttrs(gd->gd_DisableCaches,window,NULL,GTCB_Checked,&gd->gd_Config->bc_DisableCaches,TAG_DONE);

                    case BOOT_CANCEL_ID  : MainPage(gd);
                                           break;

                    case BOOT_DEVICES_ID : gd->gd_BootDev = FindNum((struct List *)&gd->gd_BootDevices,icode);
                                           break;

                    case BOOT_ACTIVEDEVICES_ID: node = (struct BMNode *)FindNum((struct List *)&gd->gd_Config->bc_Devices,icode);
                                                if (node->bn_TempEnabled)
                                                {
                                                    node->bn_TempEnabled = FALSE;
                                                }
                                                else if (!node->bn_NeverEnable)
                                                {
                                                    node->bn_TempEnabled = TRUE;
                                                }

                                                GT_SetGadgetAttrs(gd->gd_DevicesGad,window,NULL,
                                                                  GTLV_Labels, ~0,
                                                                  TAG_DONE);

                                                state = MSG_BOOT_ENABLED;
                                                if (!node->bn_TempEnabled)
                                                    state = MSG_BOOT_DISABLED;

                                                CopyMem(state,node->bn_Info,strlen(state));

                                                GT_SetGadgetAttrs(gd->gd_DevicesGad,window,NULL,
                                                                  GTLV_Labels, &gd->gd_Config->bc_Devices,
                                                                  TAG_DONE);
                                                break;
                }
            }
        }
    }

#ifdef TEST_VERSION
    CleanupGlobalData(gd);
#endif
}


/*****************************************************************************/


#ifndef NO_DIAGNOSTIC
ULONG SysCheckInit(VOID)
{
struct GlobalData  global;
struct GlobalData *gd;
struct Resident   *res;

    memset(&global,0,sizeof(global));

    gd            = &global;
    SysBase       = (*((struct ExecBase **) 4));
    ExpansionBase = TaggedOpenLibrary(OLTAG_EXPANSION);

    if (ExpansionBase->Flags & EBF_BADMEM)
    {
        /* we don't want to run SysCheck if there is a ROM tag */
        if (res = FindResident(MSG_MAIN_TITLE))
        {
            gd->gd_Config = (struct BMConfig *)((ULONG)res - ROMTAGOFFSET);

            if (gd->gd_Config->bc_SysCheckNode)
            {
                /* remove this so we don't find it again */
                RemoveKickTag(gd);
            }
        }
        else
        {
            InitGlobalData(gd);
            SetRGB4(&screen->ViewPort,0,15,4,4);
            DiagnosticPage(gd);
            EventLoop(gd,TRUE);
            gd->gd_Config->bc_SysCheckNode = TRUE;
            InstallKickTag(gd);
            ColdReboot();
        }
    }

    CloseLibrary(ExpansionBase);

    return(0);
}
#endif


/*****************************************************************************/


ULONG BootMenuInit(VOID)
{
struct GlobalData         global;
struct GlobalData        *gd;
struct BootNode          *bn, *next;
struct DeviceNode        *dn;
struct BMNode            *bnode;
struct Node              *node;
struct FileSysStartupMsg *fssm;
struct DosEnvec          *env;
char                      device[20], pri[30], dosType[5];
UWORD                     len;
UBYTE                     value;
UBYTE                    *ptr;
UWORD                     i;
ULONG                     devices;
ULONG                     bootDevices;
struct BMNode            *devNodes;
struct Node              *bootDevNodes;
BOOLEAN                   mbuttons;
struct Resident          *res;
UWORD                     reg;
struct BMConfig          *config;

    memset(&global,0,sizeof(global));

    gd            = &global;
    SysBase       = (*((struct ExecBase **) 4));

#ifdef CDGS
    if (!ReadGayle())   /* no Gayle chip, so we don't have a computer module */
        return(0);
#endif

    GfxBase       = TaggedOpenLibrary(OLTAG_GRAPHICS);
    ExpansionBase = TaggedOpenLibrary(OLTAG_EXPANSION);
    UtilityBase   = TaggedOpenLibrary(OLTAG_UTILITY);
    mbuttons      = TRUE;

    /* check left mouse button */
    if ((1<<6) & *((char *)0xBFE001))
    {
        mbuttons = FALSE;
    }

    /* set up port to read right mouse button */
    *((UWORD *)0xDFF034) = 0xffff;

    WaitTOF();
    WaitTOF();

    /* check right mouse button: aos68kmac fork, the left (= the Mac's only) button alone opens
     * the menu, so the right one is read but not required */
    reg = *((UWORD *)0xDFF016);
    (void)reg;

    /* if we can find this rom tag, then we've been here before! aos68kmac fork: unless the mouse
     * button is held through the reboot that ended the menu (Boot after Use): then the user asks for
     * the menu again, as a button held at any other reset does; that pass's choices are dropped (the
     * cartridge settings in HWINFO stay) and the menu starts afresh */
    res = FindResident(MSG_MAIN_TITLE);
    if (res && mbuttons)
    {
        gd->gd_Config = (struct BMConfig *)((ULONG)res - ROMTAGOFFSET);
        RemoveKickTag(gd);
        gd->gd_Config = NULL;
        res = NULL;
    }
    if (res)
    {
        gd->gd_Config = config = (struct BMConfig *)((ULONG)res - ROMTAGOFFSET);

        if (config->bc_Chip == BMCHIP_ECS)
        {
            SetChipRev(SETCHIPREV_ECS);
            GfxBase->WantChips = SETCHIPREV_ECS;
        }
        else if (config->bc_Chip == BMCHIP_A)
        {
            SetChipRev(SETCHIPREV_A);
            GfxBase->WantChips = SETCHIPREV_A;
        }

        SetDefaultMonitor(config->bc_Mode == BMMODE_NTSC ? (NTSC_MONITOR_ID >> 16) : (PAL_MONITOR_ID >> 16));

        if (!config->bc_StartupSequence)
            ExpansionBase->Flags |= EBF_DOSFLAG;

        if (config->bc_DisableCaches)
            CacheControl(0,CACRF_EnableI | CACRF_EnableD | CACRF_CopyBack);

        /* enable/disable partitions */
        bn = (struct BootNode *)ExpansionBase->MountList.lh_Head;
        while (next = (struct BootNode *)bn->bn_Node.ln_Succ)
        {
            if (dn = (struct DeviceNode *)bn->bn_DeviceNode)
            {
                sprintf(device,"%b",dn->dn_Name);

                bnode = (struct BMNode *)config->bc_Devices.mlh_Head;
                while (bnode->bn_Link.ln_Succ)
                {
                    if (Stricmp(device,bnode->bn_Name) == 0)
                    {
                        if (bnode->bn_Enabled)
                        {
                            dn->dn_Handler &= (~0x80000000);
                        }
                        else
                        {
                            dn->dn_Handler |= 0x80000000;
                        }

                        /* do the magic needed for the boot partition */
                        if (bnode == config->bc_BootDevice)
                        {
                            Remove((struct Node *)bn);
                            bn->bn_Node.ln_Pri = 127;
                            AddHead(&ExpansionBase->MountList,(struct Node *)bn);
                        }
                        break;
                    }
                    bnode = (struct BMNode *)bnode->bn_Link.ln_Succ;
                }
            }
            bn = next;
        }

        /* remove this so we don't find it again */
        RemoveKickTag(gd);
    }
    else if (mbuttons)   /* if the mouse button is down, put up the GUI */
    {
        puts_("[bootmenu] Early Startup Control (mouse button held)\n");
#ifndef RELEASE
        CapsLog();
#endif
        InitGlobalData(gd);

        devices     = 0;
        bootDevices = 0;
        config      = gd->gd_Config;

        /* count all devices, and also specifically boot devices */
        bn = (struct BootNode *)ExpansionBase->MountList.lh_Head;
        while (bn->bn_Node.ln_Succ)
        {
            if (dn = (struct DeviceNode *)bn->bn_DeviceNode)
            {
                if (bn->bn_Node.ln_Type == NT_BOOTNODE)
                    bootDevices++;
                devices++;
            }
            bn = (struct BootNode *)bn->bn_Node.ln_Succ;
        }

        devNodes     = AllocMem(sizeof(struct BMNode)*devices+8,MEMF_CHIP|MEMF_REVERSE);
        bootDevNodes = AllocMem(sizeof(struct Node)*bootDevices+8,MEMF_CHIP|MEMF_REVERSE);

        config->bc_KickMem.ml_NumEntries = 2;
        config->bc_DevicesMem.me_Addr    = devNodes;
        config->bc_DevicesMem.me_Length  = sizeof(struct BMNode)*devices+8;

        /* skip memory that will be trashed by mem header upon reboot */
        devNodes     = (struct BMNode *)((ULONG)devNodes + 8);
        bootDevNodes = (struct Node *)((ULONG)bootDevNodes + 8);

        devices     = 0;
        bootDevices = 0;

        /* gather all the info on the available devices */
        bn = (struct BootNode *)ExpansionBase->MountList.lh_Head;
        while (bn->bn_Node.ln_Succ)
        {
            if (dn = (struct DeviceNode *)bn->bn_DeviceNode)
            {
                bnode = &devNodes[devices++];

                if (bn->bn_Node.ln_Type == NT_BOOTNODE)
                {
                    node = &bootDevNodes[bootDevices++];
                    node->ln_Name = bnode->bn_Name;
                    AddTail((struct List *)&gd->gd_BootDevices,node);
                    sprintf(pri,"priority %ld",(signed char)bn->bn_Node.ln_Pri);
                }
                else
                {
                    strcpy(pri, "not bootable");
                }

                bnode->bn_Enabled     = (dn->dn_Handler & 0x80000000)?FALSE:TRUE;
                bnode->bn_NeverEnable = !bnode->bn_Enabled;

                fssm = (struct FileSysStartupMsg *)((ULONG)dn->dn_Startup * 4);
                env  = (struct DosEnvec *)((ULONG)fssm->fssm_Environ * 4);
                bnode->bn_Link.ln_Name = bnode->bn_Info;

                i   = 0;
                ptr = (UBYTE *)&env->de_DosType;
                while (i < 4)
                {
                    value = *ptr++;
                    if ((value >= 0x00) && (value <= 0x09))
                        value += '0';
                    else if ((value >= 0x0a) && (value <= 0x1f))
                        value = value - 0x0a + 'a';
                    else if ((value >= 0x80) && (value <= 0x9f))
                        value = value - 0x80 + '@';

                    dosType[i++] = value;
                }

                if (Strnicmp(dosType,"DOS",3) == 0)
                    strcpy(dosType,"ADOS");

                sprintf(device,"%b",fssm->fssm_Device);
                len = strlen(device);
                if ((len > 7) && (Stricmp(&device[len-7],".device") == 0))
                    device[len-7] = 0;

                sprintf(bnode->bn_Name,"%b",dn->dn_Name);
                sprintf(bnode->bn_Info,"         - %-11.11b %-13.13s %4.4s  %s-%ld",dn->dn_Name,pri,dosType,device,fssm->fssm_Unit);
                AddTail((struct List *)&config->bc_Devices,(struct Node *)bnode);
            }
            bn = (struct BootNode *)bn->bn_Node.ln_Succ;
        }
        gd->gd_BootDev = (struct Node *)gd->gd_BootDevices.mlh_Head;
        config->bc_BootDevice = (struct BMNode *)((ULONG)gd->gd_BootDev->ln_Name - BNNAMEOFFSET);

        MainPage(gd);
        EventLoop(gd,FALSE);
        Restart();
    }
#if 0
    else if (!((1<<8) & reg))     /* check middle button */
    {
        ExpansionBase->Flags |= EBF_DOSFLAG;
    }
#endif

    CloseLibrary(GfxBase);
    CloseLibrary(ExpansionBase);
    CloseLibrary(UtilityBase);

    return(0);
}


/*****************************************************************************/


/* aos68kmac: the module's entry, called by the stub (bm_stub.c) at the first byte of the load file
 * (bm_mod.ld puts .text.entry first) with the extension's call table */
__attribute__((section(".text.entry"))) ULONG bm_main(const struct bm_calls *t)
{
    if (t->magic != BMC_MAGIC || t->version < BMC_VERSION)
        return 0;
    bmc = t;
    if (hwxValid() && HWX[5])               /* a number key held at startup: that profile, no menu */
    {
        ULONG n = HWX[5];
        HWX[5] = 0;
        if ((1 << 6) & *((volatile UBYTE *)0xBFE001))  /* unless the mouse button asks for the menu */
            ProfileKey(n);
    }
    return BootMenuInit();
}
