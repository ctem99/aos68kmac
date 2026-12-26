# AHI through the Mac's sound chip

macsound.audio (ahi/): AHI driver for the Mac's sound output, mixed with Paula and a CD's audio tracks. Paula's sound and the levels of its output:
bootmenu.md "Paula levels". Index: ../README.md.

## Files and mode

Build: `make ahi`.

| File | Place on the volume | Content |
|---|---|---|
| out/ahi/macsound.audio | DEVS:AHI | the driver, a library of version 4 (ahi/ahi.S, ahi/driver.c) |
| out/ahi/MACSOUND | DEVS:AudioModes | AHI's mode file (ahi/modes.py): one mode, "Mac sound chip:8 bit stereo", ID $4D430001 |

| Subject | Data |
|---|---|
| AHI | ahi.device version 4 or later, with its preferences program: "The extra AHI" below |
| Mode files | read by ahi.device when it is opened; no program has to add the mode |
| Choice of the mode | in AHI's preferences, for the units 0 to 3 of ahi.device and for the programs that use AHI without a unit; modes of other drivers stay usable |
| Rate | 22255 Hz, no other |
| Variants | no 14-bit or HiFi variant |
| Channels | volume and stereo position for each |
| Outputs | one |
| Output volume | AHI's (AHIC_OutputVolume, 0 to full); the Mac's volume register stays with the cartridge |

## The extra AHI

ahi/install.py `<hdf>` and the extra AHI of the installer CD (install.md "Extras") install AHI 4.18 (Aminet driver/audio/ahiusr_4.18.lha) with the two
files above:

| File | Where the volume has one |
|---|---|
| DEVS:AHI/macsound.audio, DEVS:AudioModes/MACSOUND | replaced |
| DEVS:ahi.device: 4.180, the one for the 68020 and later | stays |
| SYS:Prefs/AHI with its icon, LIBS:bgui.library 41.8, which it needs | stays, each separately |
| ENVARC:Sys/ahi.prefs: the Mac's mode at 22255 Hz with 4 channels for the units 0 to 3 and for the programs without a unit | stays |

- With the settings of the extra no further setting is needed. ahi.device reads them from ENV:, so they are in effect from the next start on.
- Settings that the volume had before name another mode: the Mac's is then to be chosen in SYS:Prefs/AHI.
- Not installed: the drivers and modes of Amiga cards, the handler AUDIO:, the catalogs and the guide of the archive.

## Sample path

The sound chip belongs to the cartridge's mixer (cart/devices/audio.c): 22254.5 samples a second, from Paula's four channels and from the hook in the
handoff page's CDDA_SLOT (cd32/cdda.h, cartridge.md "Chip set CD32"). The driver is such a hook.

1. AllocAudio opens timer.device with a reply port that causes a software interrupt, enters the hook with an empty ring for 60 ms and checks whether
   the mixer asks for samples. It reports an error where the volume was started without the cartridge, without a sound chip in use, when a program
   has the driver, and with an ahi.device below version 4. AHI's other modes are not concerned.
2. From Start on, a software interrupt comes every 3 ms (the first after 5 ms) and calls AHI's player function and mixing routine until 720 samples
   lie in a ring: a sound is heard 32.4 ms after it is mixed, and what the chip's FIFO holds later. That covers what the mixer takes in one go while
   no software interrupt comes, up to 559 samples when the chip's FIFO is empty after a silence, and the 20 ms of a vertical blank. timer.device's
   reply can come up to 92 ms late (cause: ahi/driver.c drv_vblank); the vertical blank then causes the software interrupt. AHI's limit for the
   processor's time (its preferences) is taken for one filling of the ring as a whole: the filling after one that took more is silence.
3. The mixer's call (VIA1 tick, IPL 6) first calls the hook of a CD's player that is registered below the driver's, then adds the ring's samples to the
   sums, full scale being the chip's full scale, and clips.
4. Stop leaves the slot to the CD's player, or empty. The memory is freed at the next Start or at FreeAudio, never in the interrupt. The library is not
   unloaded: Expunge does nothing.

A CD's player that stores its hook late can take the driver out of the slot. The software interrupt detects it, puts what the slot holds below, 0 as
well, and enters again.

struct macsound (ahi/ahidrv.h) is the content of the slot while the driver plays: the hook, then the number of samples that the mixer asked for and of
those that were not mixed in time.

## What is heard

| Paula level | AHI's samples |
|---|---|
| Standard, Maximum | dithered to the chip's 8 bits |
| Minimum | cut to 8 bits |
| Disabled | cut to 8 bits (cart/devices/audio.c: dither from Standard on); AHI is heard alone, Paula adds nothing |

- All sound goes through the same mixer. The LED filter and Maximum's fixed one act on Paula's part only.
- Level: AHI divides by the number of channels in its preferences and by two for a sound in the middle. With 8 channels one sound at full volume
  reaches a sixteenth of the full scale on each side, eight steps of the 8-bit output; with 2 channels a quarter. Few channels are louder and cleaner;
  more are needed only where more sounds play at once through a unit of ahi.device.
- Channels set by the extra: 4, as many as Paula has. Measured with four sounds of 32000 (of 32767) in the middle, started at once through unit 0
  (qemu, 2026-12-25; the level is that of one sound in the recording, where Paula's tone of audtest has 4777):

  | Channels | Level of one sound | Of four sounds started together are heard | Highest value of the sum |
  |---|---|---|---|
  | 2 | 3004 | two; the others after them | 6147 |
  | 3 | 2002 | three; the fourth after them | 5396 |
  | 4 | 1501 | all four | 5106 |
  | 8 | 751 | all four | 2600 |

  Four is the smallest number with which none of the four waits, at twice the level of 8. For one sound at a time: 2, set in SYS:Prefs/AHI.
- One program at a time has the driver. The programs that share a unit of ahi.device are mixed by AHI.
- Recording: none, and reported so to AHI's programs. The chip records through channel A, whose FIFO is the mixer's left output.
- Other rates: 11 and 7 kHz, which the chip has as well, would slow Paula with them; 44.1 kHz is not offered.

## Check

Build: `make ahi ahitest audtest cd32`. On a volume with AHI, the two files above and the mode set for unit 0, bench/ahitest plays 1700 Hz for 3 s and
1 s at half the volume, and prints the driver's modes in AHI's list and the counts. Recorded: qemu's sound output (qemu.py audio_wav), with the clock by
instructions (-icount), beside audtest (998.6 Hz through audio.device) and cdtest PLAY (a CD's tracks):

| In the recording, per 20 ms (2026-12-25; six tones, 2 channels in AHI's preferences) | Measured |
|---|---|
| 1700 Hz | without a gap for 3.0 s, then 1.0 s at 0.50 of that level |
| 998.6 Hz; the CD's 3000 and 2500 Hz | there while 1700 Hz plays; 3000 Hz as loud with it as before it |
| samples the mixer asked for and did not get | 0 of about 89,000 for each tone |
| 8 channels instead of 2 | 1700 Hz at a quarter of the level |

No software interrupt comes while the cartridge draws a picture of the chip set again. A redraw longer than the ring leaves a gap, such as that of a
whole hires interlaced picture (cartridge.md: about 93 ms in qemu).

Not shown by qemu: the chip's noise; the time on a real processor; whether 32.4 ms are enough while a real disk is read.
