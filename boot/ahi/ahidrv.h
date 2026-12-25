/* The AHI driver macsound.audio (driver.c, ahi.S): the structures and numbers it uses, so that a build needs no SDK.
 * AHI's are those of its developer files (devices/ahi.h, libraries/ahi_sub.h), exec's and the timer's those of
 * exec/ports.h, exec/interrupts.h, exec/io.h and devices/timer.h. */
#ifndef AHIDRV_H
#define AHIDRV_H
#include "../cd32/cdda.h"

/* samples a second of the cartridge's mixer (cart/devices/audio.c: 22254.545, the rate CDDA_STEP in cd32/cdda.h is
 * made for as well): AHI's rates are whole numbers */
#define RATE 22255

/* what the slot CDDA_SLOT shows of the driver while it plays; the counts begin at 0 with each program that takes it */
struct macsound {
	struct cdda_hook h;
	volatile unsigned int heard;    /* samples the mixer asked for */
	volatile unsigned int missed;   /* of these, those that were not mixed in time */
};

#ifdef AHI_DRIVER
typedef unsigned char u8;
typedef unsigned short u16;
typedef short s16;
typedef unsigned int u32;
typedef int s32;

/* libraries/ahi_sub.h struct AHIAudioCtrlDrv, as far as AHI 4 has it */
struct ctrl {
	u32 user, flags, sound_func, player_func;
	u32 player_freq, min_player_freq, max_player_freq, mix_freq;
	u16 channels, sounds;
	u32 driver_data, mixer_func, sampler_func, obsolete;
	u32 buff_samples, min_buff_samples, max_buff_samples, buff_size, buff_type;
	u32 pre_timer, post_timer;      /* since AHI 4 */
};
_Static_assert(__builtin_offsetof(struct ctrl, buff_samples) == 52 && __builtin_offsetof(struct ctrl, post_timer) == 76, "struct AHIAudioCtrlDrv");

/* libraries/ahi_sub.h */
#define AHISF_ERROR             1       /* AllocAudio */
#define AHISF_MIXING            2
#define AHISF_TIMING            4
#define AHISF_KNOWSTEREO        8
#define AHISF_PLAY              1       /* Start, Stop */
/* devices/ahi.h */
#define AHIE_OK                 0
#define AHIE_NOMEM              1
#define AHIST_S16S              3       /* left, right; the other type here is AHIST_M16S (1) */
#define AHI_TAG                 0x80000000u
#define AHIC_OUTPUTVOLUME       (AHI_TAG + 87)
#define AHIC_OUTPUTVOLUME_QUERY (AHI_TAG + 88)
#define AHIDB_BITS              (AHI_TAG + 110)
#define AHIDB_RECORD            (AHI_TAG + 114)
#define AHIDB_FREQUENCIES       (AHI_TAG + 115)
#define AHIDB_FREQUENCY         (AHI_TAG + 117)
#define AHIDB_AUTHOR            (AHI_TAG + 118)
#define AHIDB_COPYRIGHT         (AHI_TAG + 119)
#define AHIDB_VERSION           (AHI_TAG + 120)
#define AHIDB_ANNOTATION        (AHI_TAG + 121)
#define AHIDB_INDEX             (AHI_TAG + 124)
#define AHIDB_REALTIME          (AHI_TAG + 125)
#define AHIDB_MAXPLAYSAMPLES    (AHI_TAG + 126)
#define AHIDB_FULLDUPLEX        (AHI_TAG + 129)
#define AHIDB_MINOUTPUTVOLUME   (AHI_TAG + 134)
#define AHIDB_MAXOUTPUTVOLUME   (AHI_TAG + 135)
#define AHIDB_OUTPUTS           (AHI_TAG + 139)
#define AHIDB_OUTPUT            (AHI_TAG + 141)

/* exec and timer.device */
struct port {                           /* struct MsgPort */
	u32 succ, pred; u8 type, pri; u32 name;
	u8 flags, sigbit; u32 softint;  /* mp_SigTask is mp_SoftInt with PA_SOFTINT */
	u32 head, tail, tailpred; u8 ltype, pad;
};
struct intr {                           /* struct Interrupt */
	u32 succ, pred; u8 type, pri; u32 name;
	u32 data, code;
};
struct treq {                           /* struct timerequest */
	u32 succ, pred; u8 type, pri; u32 name;
	u32 port; u16 length;
	u32 device, unit; u16 command; u8 flags, error;
	u32 secs, micros;
};
_Static_assert(sizeof(struct port) == 34 && sizeof(struct intr) == 22 && sizeof(struct treq) == 40, "exec structures");
#define EXECBASE        (*(volatile u32 *)4)
#define DEVICELIST      350             /* struct ExecBase */
#define PA_SOFTINT      1
#define NT_INTERRUPT    2
#define NT_MSGPORT      4
#define INTB_VERTB      5
#define UNIT_MICROHZ    0
#define TR_ADDREQUEST   9
#define MEMF_PUBLIC     1

/* ahi.S */
u32 lvo_call(u32 base, s32 lvo, u32 *regs);             /* regs: d0, d1, a0, a1 */
void hook_call(u32 hook, struct ctrl *c, void *msg);    /* a0, a2, a1 */
u32 ctrl_call(u32 func, struct ctrl *c);                /* a2 */
extern u8 softint_entry[], vblank_entry[];
extern const char idstring[];
#endif
#endif
