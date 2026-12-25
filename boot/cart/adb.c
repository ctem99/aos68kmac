/* aos68kmac: ADB keyboard and mouse -> Amiga keyboard/gameport inputs.
 *
 * Mac side: Quadra 800 "Mac II" ADB, VIA1 shift register clocked by the ADB transceiver, state
 * lines ST0/ST1 on VIA1 PB4/PB5, /CTLR_IRQ on PB3. Port of Linux drivers/macintosh/via-macii.c
 * macii_interrupt()/macii_start()/macii_queue_poll(), reduced to autopolling Talk Register 0 of
 * the keyboard (address 2) and the mouse (address 3). Runs from l6_handler on the VIA1 SR interrupt.
 *
 * Amiga side (consumed by Kickstart's own keyboard.device and gameport.device):
 *  - keys: CIA-A SDR = ~rol(raw, 1) and the CIA-A SP interrupt (ICR bit 3); keyboard.device
 *    (rawinput/keyint.asm KDInterrupt) does not.b / ror.b #1 to get the raw code back;
 *  - mouse: JOY0DAT counters (Y high byte, X low byte), button 1 = CIA-A PRA bit 6 (low = down),
 *    buttons 2/3 = POTINP bits 10/8 (low = down) (rawinput/gameint.asm g1Button, g23Buttons).
 * Key map: ADB codes as Linux adbhid.c adb_to_linux_keycodes[], placed on the Amiga raw codes of
 * the same key positions. Command -> Right Amiga, Option -> Alt, Control+click -> right button.
 * Left Amiga: F11 ($67). ADB keyboards send $37 for both Command keys (qemu too: meta_l and meta_r),
 * so Command cannot be split into the two Amiga keys, and the right-Command code $7E that the table
 * also maps is never sent; without F11, Left Amiga combinations (Left Amiga + M/N screen depth,
 * + V/B requesters) could not be typed at all. F11 is not on any Amiga keyboard.
 *
 * Status overlay (cart/vecs.c ovl_draw): Command + Control + O toggles it (that O press and its release are
 * consumed, as the J below). Save states (cart/sav.c): Command + Control + S saves one at the next tick, Command +
 * Control + L loads it; Command + Control + 1 to 4 loads the state of that file slot, with Shift too it saves into it
 * (the S, L or digit consumed the same way).
 *
 * Joystick layer (port 2): Command + Control + J toggles it (that J press and its release are
 * consumed; boot settings HWINFO[17] bit 9 turn it on at startup). While it is on, the keys in
 * joy_keys[] (raw ADB codes; boot settings HWINFO[19..21]) drive a joystick on Amiga port 2 and do
 * not reach the keyboard:
 *   directions -> JOY1DAT ($DFF00C): right = bit 1, left = bit 9, down = bit 0 XOR bit 1,
 *     up = bit 8 XOR bit 9 (HRM, "Reading joysticks"; diagonals: two keys held);
 *   red (fire) -> CIA-A PRA bit 7 (/FIR1), blue (2nd button) -> POTINP bit 14 (DATRY), active low
 *     (the mouse keeps port 1: JOY0DAT, PRA bit 6, POTINP bit 10);
 *   all CD32 buttons -> lowlevel.library ReadJoyPort(1), patched by joy_hook() below.
 * Layout joy_layout: 0 joystick with 1 button (red), 1 joystick with 2 buttons (red, blue), 2 CD32
 * joystick (red, blue, green, yellow, play, forward, reverse); the keys of buttons the type lacks
 * stay keyboard keys. A key belongs to whoever got its press (owner[]): the release of a key pressed
 * before a toggle goes where the press went. Turning the layer off releases every direction and
 * button. In layout CD32 the pad's serial protocol is there as well, for programs that clock the pad
 * themselves (WHDLoad CD32 installs): see "CD32 pad serial protocol" below.
 * Default keys (the "Keypad Keys" preset of Joystick Options): keypad 8/5/4/6 up/down/left/right,
 * Space red, keypad 0 blue, keypad Enter green, keypad . yellow, P play, keypad + forward,
 * keypad - reverse.
 * An ADB game pad (pad/pad.c, called through pad_fn) sets joy_bits too: the port answers with the layer off as well, and
 * the keys stay keyboard keys then.
 *
 * A stick has one of four places (joy_bits[]): port 2, port 1, where the mouse is otherwise, and sticks 3 and 4 of the
 * four-player adapter on the parallel port. The layer's keys are port 2's. The pad's place and that of a second set of
 * keys (joy2_keys, while the layer is on) are the user's choice: HWINFO[17] bits 10-11 and 14-15, port 2 and none by default. */
#include "vecs.h"

#define VIA1 ((volatile u8 *)0x50F00000)
#define vBufB 0x0000
#define vDirB 0x0400
#define vSR   0x1400
#define vACR  0x1600
#define vIFR  0x1A00
#define ST_CMD  0x00
#define ST_EVEN 0x10
#define ST_ODD  0x20
#define ST_IDLE 0x30
#define ST_MASK 0x30
#define CTLR_IRQ 0x08
#define SR_EXT  0x0c
#define SR_OUT  0x10
#define SR_CTRL 0x1c

static const u8 adb2ami[128] = {
	/* 00 */ 0x20, 0x21, 0x22, 0x23, 0x25, 0x24, 0x31, 0x32, 0x33, 0x34, 0x30, 0x35, 0x10, 0x11, 0x12, 0x13,
	/* 10 */ 0x15, 0x14, 0x01, 0x02, 0x03, 0x04, 0x06, 0x05, 0x0C, 0x09, 0x07, 0x0B, 0x08, 0x0A, 0x1B, 0x18,
	/* 20 */ 0x16, 0x1A, 0x17, 0x19, 0x44, 0x28, 0x26, 0x2A, 0x27, 0x29, 0x0D, 0x38, 0x3A, 0x36, 0x37, 0x39,
	/* 30 */ 0x42, 0x40, 0x00, 0x41, 0x43, 0x45, 0x63, 0x67, 0x60, 0x62, 0x64, 0x4F, 0x4E, 0x4D, 0x4C, 0xFF,
	/* 40 */ 0xFF, 0x3C, 0xFF, 0x5D, 0xFF, 0x5E, 0xFF, 0x5A, 0xFF, 0xFF, 0xFF, 0x5C, 0x43, 0xFF, 0x4A, 0xFF,
	/* 50 */ 0xFF, 0x5B, 0x0F, 0x1D, 0x1E, 0x1F, 0x2D, 0x2E, 0x2F, 0x3D, 0xFF, 0x3E, 0x3F, 0xFF, 0xFF, 0xFF,
	/* 60 */ 0x54, 0x55, 0x56, 0x52, 0x57, 0x58, 0xFF, 0x66, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x59, 0xFF, 0xFF,
	/* 70 */ 0xFF, 0xFF, 0x5F, 0xFF, 0xFF, 0x46, 0x53, 0xFF, 0x51, 0xFF, 0x50, 0x61, 0x65, 0x63, 0x66, 0xFF,
};

/* ---- Amiga-side state, read by vecs_service() every tick ---- */
#define KQ 64
static u8 kq[KQ];
volatile u8 kq_head, kq_tail;              /* a key waits: not the same (vecs.c, before it asks key_pop) */
/* key queue (adb_sr_int and the tick both run at IPL 6: no interleaving). A break code is never
 * dropped: a lost key-up leaves the key down on the Amiga side, where input.device repeats it.
 * With the queue full a make code is dropped, and a break code takes the place of the newest
 * queued make code; a break without its make reaches keyboard.device as a harmless key-up. */
static void kq_push(u8 c)
{
	u8 n = (u8)((kq_head + 1) % KQ), i, j;
	if (n == kq_tail) {
		if (!(c & 0x80)) return;
		for (i = kq_head; i != kq_tail; ) {
			i = (u8)((i + KQ - 1) % KQ);
			if (!(kq[i] & 0x80)) break;
		}
		if (kq[i] & 0x80) return;        /* only break codes queued (not with KQ > twice the keys) */
		for (j = i; (u8)((j + 1) % KQ) != kq_head; j = (u8)((j + 1) % KQ)) kq[j] = kq[(j + 1) % KQ];
		kq_head = j;
		n = (u8)((kq_head + 1) % KQ);
	}
	kq[kq_head] = c;
	kq_head = n;
}
static u8 ctrl_down, cmd_down, shift_down, f11_down;
/* Control, Command (right Amiga) and F11 (left Amiga) held: the machine restarts (adb_tick), whatever program has it, as an Amiga's
 * keyboard pulls the reset line; the warning codes ($78) some keyboards send before it are not given. Not 0: the regular ticks left
 * (2 s) in which a SCSI command under way or a device's change to its state may end first; a program that has stopped their task ends neither */
static u16 rst_in;
extern volatile u8 esp_on, dev_lock;    /* scsi.c; devices/romdev.c */
extern void goaway(void);               /* cart.S: as a ColdReboot, does not return; the next start clears what is held here (vecs.c cart_state) */
volatile u8 mouse_x, mouse_y, mouse_left, mouse_right;

/* ---- joystick layer ---- */
u8 joy_keys[JOY_N] = { 0x5B, 0x57, 0x56, 0x58, 0x31, 0x52, 0x4C, 0x41, 0x23, 0x45, 0x4E };
volatile u8 joy_on, joy_layout = 2;  /* joy_on: bit 0 the keyboard's layer, bit 1 a game pad (pad/pad.c) */
volatile u32 joy_bits[4];           /* 1 << JOY_x while held, by the stick's place: port 2, port 1, sticks 3 and 4 */
u8 joy2_port;                       /* the place of the second set of keys, 0 none (HWINFO[17] bits 14-15) */
static const u8 joy2_keys[6] = { 0x0D, 0x01, 0x00, 0x02, 0x3A, 0x38 };   /* W S A D, left Option red, left Shift blue */

/* ---- CD32 pad serial protocol (layout CD32, layer on) ----
 * As lowlevel.library ReadJoyPort reads the pad on port 2 (3.1 source v40_src/kickstart/lowlevel/a/readjoyport.asm
 * 454-512, d4 = CIAB_GAMEPORT1 7, d5 = POTGOF_OE12 bit 13, joyportinternal.i 51): it makes CIA-A PRA bit 7 (pin 6,
 * /FIR1) an output and drives it low, drives pin 5 low through POTGO (OUTRX bit 13 set, DATRX bit 12 clear:
 * WritePotgo($2000, $3000)), then nine times reads POTINP bit 14 (DATRY, pin 9) and pulses the clock high and
 * low; a bit read low is a button down. The bits in the order read: blue, red, yellow, green, forward, reverse,
 * play (swapped into JPF_BUTTON_BLUE 23 ... PLAY 17, lowlevel.h), then a high bit and a low bit, which ReadJoyPort
 * checks (lsr.w #1: the ninth read low; cmp.b #$FF: not all of the eight before it low) to tell a pad from a
 * joystick. Pin 5 driven low puts the pad into that mode and loads the shift register (pad_mode: chip.c
 * custom_write POTGO -> pad_potgo); each high-to-low edge of the clock while PRA bit 7 is an output shifts the
 * next bit onto pin 9 (vecs.c cia_write -> pad_clock); past the ninth the line stays low; pin 5 released ends
 * the mode. The edge and the bits past the ninth as WinUAE (inputdevice.cpp handle_cd32_joystick_cia,
 * handle_joystick_potgor; git b6d970ca): ReadJoyPort pulses the clock high and low between two reads, so either
 * edge gives it the same bits. The VIA1 tick (vecs.c) leaves DATRY to the shift register and PRA bit 7 released
 * while the mode lasts (the clock pin is the pad's input then); DATRX reads low (pin 5 driven low). */
volatile u8 pad_mode;               /* pin 5 driven low, layer on, layout CD32 */
static u16 pad_sr;                  /* line levels of the nine bits, the first read in bit 0 (1 = high) */
static u8 pad_n, pad_clk;           /* bits shifted out; clock level last seen (0x80 high) */

static u8 pad_clkline(void)         /* CIA-A PRA bit 7's level (0x80 high): an output, else pulled up */
{
	return (u8)(ciaa_p[0x200] & 0x80 ? ciaa_p[0] & 0x80 : 0x80);
}
/* POTINP: each line's level at its data bit. An output (OUTxx in POTGO) has what its data bit says, an input is pulled
 * up (HRM "Reading and writing the POTGO register"); a button held pulls its line to ground: DATLY the mouse's right one and
 * blue in port 1, DATRY blue in port 2 or, in pad_mode, the shift register's output */
static SMALL void pot_out(void)
{
	u16 g = CR(0x034), v = (u16)((~g >> 1 | g) & 0x5500);
	if (mouse_right | (joy_bits[1] >> JOY_BLUE & 1)) v &= (u16)~0x0400;
	if (pad_mode ? pad_n > 8 || !(pad_sr >> pad_n & 1) : *joy_bits >> JOY_BLUE & 1) v &= (u16)~0x4000;
	CW(0x016) = v;
}
static u8 pot_y, pot_x;             /* the paddles: the mouse's place, 0 to 255 */
static u16 pot_to;                  /* POT0DAT counted up to */
u32 pot_t0;                         /* the clock at START, 0 while the counters stand */

/* POTGO written (chip.c custom_write, at IPL 7; in its cell already) */
SMALL void pad_potgo(u16 v)
{
	static const u8 order[7] = { JOY_BLUE, JOY_RED, JOY_YELLOW, JOY_GREEN, JOY_FWD, JOY_RWD, JOY_PLAY };
	int m = joy_on && joy_layout == 2 && (v & 0x3000) == 0x2000, i;
	if (m && !pad_mode) {                                   /* pin 5 low: the shift register loads */
		u32 b = *joy_bits;
		u16 s = 1u << 7;                                    /* eighth bit high, ninth low */
		for (i = 0; i < 7; i++) if (!(b >> order[i] & 1)) s |= (u16)(1u << i);
		pad_sr = s; pad_n = 0; pad_clk = pad_clkline();
	}
	pad_mode = (u8)m;                                       /* pin 5 released: joystick lines again */
	pot_out();
	if (v & 1) { pot_to = (u16)(pot_y << 8 | pot_x); pot_t0 = clk_now() | 1; CW(0x012) = 0; CW(0x014) = 0; }
}

/* CIA-A PRA or DDRA written while pad_mode (vecs.c cia_write, at IPL 7) */
void pad_clock(void)
{
	u8 clk = pad_clkline();
	if (pad_clk && !clk && pad_n < 9) { pad_n++; pot_out(); }
	pad_clk = clk;
}

/* ---- the ports' lines ----
 * Two sticks of the four-player adapter hang on the parallel port (its data lines and two of its control lines): stick 3's
 * directions on D0-D3 and its button on SEL, stick 4's on D4-D7 and its button on BUSY, low while held. */
static u8 par_l[2];                 /* the output registers of the parallel port as written: CIA-A PRB, CIA-B PRA */
static u8 stick1;                   /* port 1 has a stick: from its first press until a button of the mouse */

/* CIA-A PRB and CIA-B PRA: an output shows its register, an input its pin, pulled up (HRM appendix F). The serial
 * port's three inputs (CIA-B PRA bits 5-3) keep what the cell has: devices/serial.c */
static SMALL void par_out(void)
{
	u8 da = ciaa_p[0x300], db = (u8)(ciab_p[0x200] | 0x38);
	u32 s = joy_bits[2], t = joy_bits[3];
	ciaa_p[0x100] = (u8)((par_l[0] & da) | (~((s & 15) | (t & 15) << 4) & ~da));
	ciab_p[0] = (u8)((par_l[1] & db) | (~((s >> JOY_RED & 1) << 2 | (t >> JOY_RED & 1)) & ~db));
}
/* PRB or DDRB of CIA-A, PRA or DDRA of CIA-B written (vecs.c cia_write) */
void par_write(int b, u32 reg, u8 v)
{
	if (!(reg & 2)) par_l[b] = v;
	par_out();
}
/* a stick's directions (up 1, down 2, left 4, right 8) in JOYxDAT (HRM "Reading joysticks"): bit 9 left, bit 8 left ^ up,
 * bit 1 right, bit 0 right ^ down */
static const u16 joy_dirs[16] = { 0, 0x100, 1, 0x101, 0x300, 0x200, 0x301, 0x201, 3, 0x103, 2, 0x102, 0x303, 0x203, 0x302, 0x202 };
SMALL void joy_dat(void)
{
	u32 m = (u32)mouse_y << 8 | mouse_x;
	CW(0x00A) = (u16)(stick1 ? (m & 0xFCFC) | joy_dirs[joy_bits[1] & 15] : m);
	CW(0x00C) = (u16)(joy1_hi | joy_dirs[joy_bits[0] & 15]);
}
/* the VIA1 tick's inputs (vecs.c vecs_service1). While the CD32 pad is clocked pin 6 of port 2 is its clock input, so
 * red is not on it */
SMALL void ports_tick(void)
{
	static u32 par_seen;
	u32 b = joy_bits[1], p = joy_bits[2] | joy_bits[3] << 16;
	if (b) stick1 = 1;
	else if (mouse_left | mouse_right) stick1 = 0;
	pra_pins = (u8)((!pad_mode && *joy_bits >> JOY_RED & 1 ? 0 : 0x80) | (mouse_left | (b >> JOY_RED & 1) ? 0 : 0x40));
	pra_apply();
	pot_out();
	joy_dat();
	if (p != par_seen) { par_seen = p; par_out(); }
}
/* POTGO bit 0 (START, pad_potgo): the four counters are 0, held there for eight lines, then count one a line until the
 * paddle's capacitor is charged, and stay (HRM "Reading proportional controllers"). Port 1's paddles are the mouse's
 * place; port 2 has none: POT1DAT stays 0. */
SMALL void pot_tick(u32 now)
{
	u32 n, x = pot_to & 255, y = pot_to >> 8;
	n = ((now - pot_t0) << 8) / (beam_lq >> 8);          /* lines since START */
	n = n > 8 ? n - 8 : 0;
	if (n > 254) pot_t0 = 0;
	CW(0x012) = (u16)((n < y ? n : y) << 8 | (n < x ? n : x));
}
static u8 owner[128];               /* key press went to: 0 nobody seen, 1 keyboard, 3 eaten, $80 a stick (joy_fn) */

/* the stick's place (bits 4-5) and function of key k for the current layout, or -1; the second set after the first */
static SMALL int joy_fn(u8 k)
{
	int f, n = joy_layout == 0 ? JOY_BLUE : joy_layout == 1 ? JOY_GREEN : JOY_N;
	for (f = 0; f < n; f++) if (joy_keys[f] == k) return f;
	if (joy2_port) for (f = 0; f < 6; f++) if (joy2_keys[f] == k) return joy2_port << 4 | f;
	return -1;
}

COLD void joy_set(int on)
{
	joy_on = on &= 1;                      /* a pad's bit: pad/pad.c sets it again, and what the pad holds */
	if (!on) *joy_bits = joy_bits[joy2_port] = 0, pad_mode = 0;   /* every direction and button released; no pad on the port */
	puts_(on ? "[vecs] joystick layer on (port 2)\n" : "[vecs] joystick layer off\n");
}
volatile u32 adb_keys_c, adb_mouse_c, adb_sr_c, adb_replies_c, adb_btn_c;
volatile u8 adb_last_status, adb_last_state;

static SMALL void key_event(u8 code)
{
	u8 k = code & 0x7f, up = code & 0x80, down = !up, a;
	if (code == 0xff) return;
	if (k == 0x36 || k == 0x7d) ctrl_down = down;
	if (k == 0x37) cmd_down = down;
	if (k == 0x38 || k == 0x7b) shift_down = down;
	if (k == 0x67) f11_down = down;
	if (ctrl_down && cmd_down && f11_down) rst_in = 7834;
	if (up) {
		u8 o = owner[k];
		owner[k] = 0;
		if (o == 3) return;                                     /* the toggle's J or O */
		if (o & 0x80) { joy_bits[o >> 4 & 3] &= ~(1u << (o & 15)); return; }
	} else if ((k == 0x26 || k == 0x1F || k == 0x01 || k == 0x25 || (u8)(k - 0x12) < 4) && cmd_down && ctrl_down) {   /* Command + Control + J, O, S, L, 1-4 */
		owner[k] = 3;
		if (k == 0x01) sav_req = 1;                             /* a state saved or loaded at the next tick (sav.c) */
		else if (k == 0x25) sav_req = 2;
		else if ((u8)(k - 0x12) < 4) sav_req = (u8)((k - 0x11) << 4 | (shift_down ? 1 : 2));   /* file slot 1-4 */
		else if (k == 0x26) joy_set(!(joy_on & 1));
		else { ovl_on ^= 1; puts_(ovl_on ? "[vecs] status overlay on\n" : "[vecs] status overlay off\n"); }
		return;
	} else {
		int f = joy_on & 1 ? joy_fn(k) : -1;
		if (f >= 0) { owner[k] = (u8)(0x80 | f); joy_bits[f >> 4] |= 1u << (f & 15); return; }
		owner[k] = 1;
	}
	a = adb2ami[k];
#ifdef KEYLOG                       /* test builds (make KEYLOG=1): every key event on the console */
	puts_("[key] adb "); hex(code, 2); puts_(" amiga "); hex((u32)(a | up), 2); puts_("\n");
#endif
	if (a == 0xff) return;
	kq_push((u8)(a | up));
	adb_keys_c++;
}

/* ---- lowlevel.library ReadJoyPort for the joystick layer ----
 * exec AddLibrary is patched (SetFunction, LVO -396; cart.S addlib_hook) so that a lowlevel.library
 * added later (a disk library: Libs:lowlevel.library) gets its ReadJoyPort (LVO -30, d0 = port)
 * replaced by cart.S ll_readjoyport; one already in exec's LibList is patched at once. Port 1 (=
 * Amiga joystick port 2) answers from the layer while it is on; port 0 and the layer-off case run
 * the original. Results per libraries/lowlevel.h: JP_TYPE_GAMECTLR (1 << 28) for the CD32 pad,
 * JP_TYPE_JOYSTK (3 << 28) for the joysticks; JPF_BUTTON_BLUE 1 << 23, RED 22, YELLOW 21, GREEN 20,
 * FORWARD 19, REVERSE 18, PLAY 17; JPF_JOY_UP 1 << 3, DOWN 2, LEFT 1, RIGHT 0. */
extern u32 lvo_call(u32 base, s32 lvo, u32 *regs);
extern void addlib_hook(void), ll_readjoyport(void);
extern u32 addlib_orig, ll_readjoyport_orig;
static u32 ll_base;
volatile u32 ll_calls_c;

u32 joy_readport(void)
{
	static const u8 jbit[JOY_N] = { 3, 2, 1, 0, 22, 23, 20, 21, 17, 19, 18 };
	u32 b = *joy_bits, r = joy_layout == 2 ? 1u << 28 : 3u << 28;
	int f;
	for (f = 0; f < JOY_N; f++) if (b & (1u << f)) r |= 1u << jbit[f];
	ll_calls_c++;
	return r;
}

static int is_lowlevel(const char *n)
{
	static const char want[] = "lowlevel.library";
	int i;
	if (!n) return 0;
	for (i = 0; want[i]; i++) if (n[i] != want[i]) return 0;
	return n[i] == 0;
}

void joy_newlib(u32 lib)            /* from addlib_hook, after exec's AddLibrary */
{
	u32 r[6] = { 0 };
	if (!lib || lib == ll_base || !is_lowlevel(*(const char **)(lib + 10))) return;   /* ln_Name */
	r[0] = (u32)ll_readjoyport; r[2] = (u32)-30; r[3] = lib;
	ll_readjoyport_orig = lvo_call(*(volatile u32 *)4, -420, r);                    /* SetFunction */
	lvo_call(*(volatile u32 *)4, -636, r);                                          /* CacheClearU */
	ll_base = lib;
	puts_("[vecs] lowlevel.library $"); hex(lib, 8); puts_(": ReadJoyPort patched\n");
}

void joy_hook(void)
{
	static const char name[] = "lowlevel.library";
	u32 eb = *(volatile u32 *)4, r[6] = { 0 }, l;
	r[0] = (u32)addlib_hook; r[2] = (u32)-396; r[3] = eb;
	addlib_orig = lvo_call(eb, -420, r);                                            /* SetFunction(exec, AddLibrary) */
	lvo_call(eb, -636, r);
	lvo_call(eb, -132, r);                                                          /* Forbid */
	r[2] = eb + 378; r[3] = (u32)name;                                              /* FindName(a0 = &LibList, a1 = name) */
	l = lvo_call(eb, -276, r);
	if (l) joy_newlib(l);
	lvo_call(eb, -138, r);                                                          /* Permit */
	puts_("[vecs] joystick layer: Cmd-Ctrl-J toggles, port 2; exec AddLibrary patched for lowlevel.library");
	puts_(l ? " (already loaded: patched)\n" : "\n");
	if (joy_on) puts_("[vecs] joystick layer on at startup\n");
}

int adb_from_amiga(u8 raw)          /* for key assignment in the Early Startup Control fork */
{
	int k;
	for (k = 0; k < 128; k++) if (adb2ami[k] == raw) return k;
	return 0xFF;
}

int key_pop(void)
{
	int r;
	if (kq_head == kq_tail) return -1;
	r = kq[kq_tail];
	kq_tail = (u8)((kq_tail + 1) % KQ);
	return r;
}

static int s7(u8 v) { v &= 0x7f; return (v & 0x40) ? (int)v - 0x80 : (int)v; }
static SMALL void pot_add(u8 *p, int d) { d += *p; *p = (u8)(d < 0 ? 0 : d > 255 ? 255 : d); }

static void adb_input(const u8 *b, int len)
{
	u8 addr = b[0] >> 4;
	if ((b[0] & 0x0f) != 0x0c || len < 3) return;        /* Talk R0 replies only */
	if (addr == 2) { key_event(b[1]); key_event(b[2]); }
	if (addr == 3) {
		/* button 1 drives the Amiga button chosen at its press (Control held: right) until its
		 * release; button 2 (two-button ADB mice, qemu's right button) is the right button on its
		 * own. Both are tracked separately: before, right released while left was held stayed down
		 * until left was released too, and left pressed while right was held (Intuition's menu
		 * multi-select) was never seen. */
		static u8 b1;                                       /* 0 up, 1 = Amiga left, 2 = Amiga right */
		int down = !(b[1] & 0x80), down2 = !(b[2] & 0x80);
		if (down != (b1 != 0)) adb_btn_c++;
		mouse_y = (u8)(mouse_y + s7(b[1]));
		mouse_x = (u8)(mouse_x + s7(b[2]));
		pot_add(&pot_y, s7(b[1])); pot_add(&pot_x, s7(b[2]));
		if (!down) b1 = 0;
		else if (!b1) b1 = ctrl_down ? 2 : 1;
		mouse_left = b1 == 1;
		mouse_right = b1 == 2 || down2;
#ifdef KEYLOG
		{ static u8 lb = 0xff; u8 nb = (u8)(mouse_left | mouse_right << 1);
		  if (nb != lb) { lb = nb; puts_("[btn] left "); hex(mouse_left, 1); puts_(" right "); hex(mouse_right, 1); puts_("\n"); } }
#endif
		adb_mouse_c++;
	}
}

/* ---- transaction log and one-shot request (diagnostic table, diag.h) ----
 * Every completed transaction goes into adb_log (command, data, bus timeout); a command byte the
 * probe stores in adb_req is sent at the next idle point instead of the autopoll command, and its
 * reply lands in the log (adb_input takes Talk R0 replies only). */
#include "diag.h"
extern volatile u32 ticks_c;
struct dx_adb adb_log[DX_ADB_N];
volatile u32 adb_log_n;
volatile u8 adb_req;
void (*pad_fn)(struct dx_adb *);      /* a game pad's module, at the end of each transaction (pad/pad.c pad_event), or 0 */

static SMALL void adb_logit(const u8 *b, int rlen)
{
	struct dx_adb *e = &adb_log[adb_log_n % DX_ADB_N];
	int i, n = rlen > 1 ? rlen - 1 : 0;
	if (n > 8) n = 8;
	e->tick = ticks_c; e->cmd = b[0]; e->len = rlen ? (u8)n : 0xFF;
	for (i = 0; i < n; i++) e->b[i] = b[1 + i];
	adb_log_n++;
	if (pad_fn) pad_fn(e);
}

/* ---- via-macii port ---- */
static enum { A_IDLE, A_SENDING, A_READING } astate;
static u8 reply[16];
static int rlen, bus_timeout, srq;
static u8 cur_cmd, last_cmd, last_talk_cmd, last_poll_cmd = 0x3c;

static void set_st(u8 st) { VIA1[vBufB] = (u8)((VIA1[vBufB] & ~ST_MASK) | st); }

static void adb_start(u8 cmd)
{
	/* state first: the transceiver can answer (SR interrupt) as soon as the state lines move */
	cur_cmd = cmd;
	astate = A_SENDING;
	bus_timeout = 0; srq = 0;
	VIA1[vACR] |= SR_OUT;
	VIA1[vSR] = cmd;
	set_st(ST_CMD);
}

/* via-macii macii_queue_poll(): switch to the other device when it raised SRQ during our poll;
 * otherwise leave the bus idle and let the transceiver autopoll the last device. adb_tick()
 * forces a switch after ~25 ms idle, so each device is polled at least ~20 times a second even
 * when no SRQ is seen (seen under qemu). */
static u32 adb_idle_ticks;

static void adb_bus_idle(void)      /* the shift register to input and read, the state lines to idle */
{
	u8 x;
	VIA1[vACR] &= ~SR_OUT;
	x = VIA1[vSR]; (void)x;
	set_st(ST_IDLE);
}

static void adb_idle_next(void)
{
	u8 addr = (u8)((last_poll_cmd >> 4) & 15), cmd;
	if (adb_req) { cmd = adb_req; adb_req = 0; adb_start(cmd); return; }
	if ((srq && last_cmd == last_poll_cmd) || (addr != 2 && addr != 3)) addr = addr == 2 ? 3 : 2;
	cmd = (u8)((addr << 4) | 0x0c);                    /* Talk R0 */
	if (cmd != last_cmd) { adb_start(cmd); return; }
	adb_bus_idle();
}

/* A transaction goes on only with the shift register's interrupt, so one that does not come would end keyboard and
 * mouse until the next start: adb_tick gives the transaction up after ADB_WAIT ticks without one. The longest real wait
 * is a whole Talk (Guide to the Macintosh Family Hardware, 2nd ed., table 8-14, p. 319; 2 to 8 data bytes, p. 313) at
 * its tolerances, host 3 %, device 30 %: Attention 824 us, Sync 67, 8 command bits 824, the stop bit held for a service
 * request 390, stop to start 260, start bit and 8 bytes 8450, a stop bit held again 390: 11.2 ms, 44 ticks of 255 us.
 * The other 20 ticks (5.1 ms) are the margin for what the transceiver adds, which the table does not give. */
#define ADB_WAIT 64
static u8 adb_wait;                 /* ticks in this transaction since its last interrupt */
static volatile u32 adb_lost_c;     /* transactions given up (diag.h D_ADB_LOST) */
#ifndef RELEASE
static volatile u8 adb_drop;        /* development builds: 1 or 2, the next interrupt in A_SENDING or A_READING is taken
                                     * as not come (bench/adbtest; diag.h D_ADB_DROP); cleared when taken */
#endif

/* With a game pad (pad/pad.c) the round is mouse, pad, keyboard and then this pause, in ticks from the keyboard's Talk on
 * (6.1 ms): the pad is asked about once a frame or more, and the processor has the time between where a reply takes none. */
#define PAD_WAIT 24

/* VIA1 T1 tick (IPL 6, ~3917 Hz) */
void adb_tick(void)
{
	u8 addr;
	if (rst_in && (!--rst_in || !(esp_on | dev_lock))) goaway();   /* behind fd_tick (vecs.c): a floppy track written is in its image */
	adb_idle_ticks++;
	if (astate != A_IDLE) {
		if (++adb_wait <= ADB_WAIT) return;
		/* the bus idle again, the next tick starts a Talk; keys and buttons held stay as they are */
		adb_lost_c++;
		rlen = bus_timeout = srq = 0;
		astate = A_IDLE;
		adb_idle_ticks = 99;
		adb_bus_idle();
		return;
	}
	adb_wait = 0;
	if (adb_req) { addr = adb_req; adb_req = 0; adb_start(addr); return; }
	/* ticks since the polled device last changed (autopoll replies keep the bus busy, so idle
	 * time alone never runs out under qemu's 50 Hz autopoll) */
	if (adb_idle_ticks < (pad_fn ? PAD_WAIT : 100)) return;
	addr = (u8)((last_poll_cmd >> 4) & 15);
	addr = addr == 2 ? 3 : 2;
	adb_start((u8)((addr << 4) | 0x0c));
}

SMALL void adb_sr_int(void)
{
	u8 status = VIA1[vBufB] & (ST_MASK | CTLR_IRQ), x;
#ifndef RELEASE
	if (adb_drop && adb_drop == (u8)astate) { adb_drop = 0; VIA1[vIFR] = 4; return; }
#endif
	adb_wait = 0;
	adb_sr_c++; adb_last_status = status; adb_last_state = (u8)astate;
	switch (astate) {
	case A_IDLE:
		x = VIA1[vSR];
		bus_timeout = 0; srq = 0; rlen = 0;
		if (!(status & CTLR_IRQ)) {                       /* autopoll reply waiting in the transceiver */
			astate = A_READING;
			reply[0] = x; rlen = 1;
			set_st(ST_EVEN);
		}
		break;
	case A_SENDING:
		if (status == (ST_CMD | CTLR_IRQ)) {
			if (((last_poll_cmd ^ cur_cmd) & 0xf0) != 0) adb_idle_ticks = 0;   /* device switched */
			last_cmd = cur_cmd;
			if ((cur_cmd & 0x0c) == 0x0c) { last_talk_cmd = cur_cmd; if ((cur_cmd & 0x0f) == 0x0c) last_poll_cmd = cur_cmd; }
		}
		astate = A_READING;
		reply[0] = status == ST_CMD ? last_talk_cmd : cur_cmd;   /* ST_CMD: an autopoll reply preempted us */
		rlen = 1;
		VIA1[vACR] &= ~SR_OUT;
		x = VIA1[vSR]; (void)x;
		if ((VIA1[vBufB] & ST_MASK) == ST_CMD) set_st(ST_EVEN);
		else VIA1[vBufB] ^= ST_MASK;
		break;
	case A_READING:
		x = VIA1[vSR];
		if (!(status & CTLR_IRQ)) {
			if (status == ST_EVEN && rlen == 1) bus_timeout = 1;
			else if (status == ST_ODD && rlen == 2) srq = 1;
			else {
				astate = A_IDLE;
				if (bus_timeout) rlen = 0;
				adb_logit(reply, rlen);
				if (rlen) { adb_replies_c++; adb_input(reply, rlen); }
				break;
			}
		}
		if (rlen < 16) reply[rlen++] = x;
		VIA1[vBufB] ^= ST_MASK;
		break;
	}
	if (astate == A_IDLE) adb_idle_next();
}

COLD void adb_init(void)
{
	u8 x;
	VIA1[vDirB] = (u8)((VIA1[vDirB] | ST_EVEN | ST_ODD) & ~CTLR_IRQ);
	VIA1[vBufB] |= ST_IDLE;
	VIA1[vACR] = (u8)((VIA1[vACR] & ~SR_CTRL) | SR_EXT);
	x = VIA1[vSR]; (void)x;
	astate = A_IDLE;
	last_cmd = 0;
	/* Talk R0 to the mouse first: a button held or pressed through a ColdReboot is reported by the
	 * first transaction, before Early Startup Control reads PRA bit 6 */
	adb_start(0x3c);
}

/* diagnostic table part (diag.h) */
static const struct dx_ent dx_adb[] = {
	DX_V(D_ADB_KEYS, adb_keys_c, DG_ADB), DX_V(D_ADB_MOUSE, adb_mouse_c, DG_ADB), DX_V(D_ADB_SR, adb_sr_c, DG_ADB),
	DX_V(D_ADB_REPLIES, adb_replies_c, DG_ADB), DX_V(D_ADB_BTN, adb_btn_c, DG_ADB), DX_V(D_ADB_LAST_STATUS, adb_last_status, DG_ADB),
	DX_V(D_ADB_LAST_STATE, adb_last_state, DG_ADB), DX_V(D_ADB_STATE, astate, DG_ADB), DX_V(D_ADB_LAST_POLL, last_poll_cmd, DG_ADB),
	DX_V(D_MOUSE_X, mouse_x, DG_ADB), DX_V(D_MOUSE_Y, mouse_y, DG_ADB), DX_V(D_MOUSE_LEFT, mouse_left, DG_ADB),
	DX_V(D_MOUSE_RIGHT, mouse_right, DG_ADB),
	{ D_ADB_LOG, 0, DX_ADB_N, (u32)adb_log, sizeof(struct dx_adb), DG_ADB }, DX_V(D_ADB_LOG_N, adb_log_n, DG_ADB),
	DX_V(D_ADB_REQ, adb_req, DG_ADB), DX_V(D_ADB_LOST, adb_lost_c, DG_ADB),
#ifndef RELEASE
	DX_V(D_ADB_DROP, adb_drop, DG_ADB),
#endif
	DX_V(D_JOY_ON, joy_on, DG_JOY), DX_V(D_JOY_LAYOUT, joy_layout, DG_JOY), DX_V(D_JOY_BITS, joy_bits[0], DG_JOY),
	DX_A(D_JOY_KEYS, joy_keys, DG_JOY), DX_V(D_LL_CALLS, ll_calls_c, DG_JOY), DX_V(D_LL_BASE, ll_base, DG_JOY),
};
const struct dx_part dx_part_adb = { dx_adb, DX_N(dx_adb) };
