# Diagnostics: hardware probe, machine reports, Full Check, hardware test, status overlay, RAM log, network console

HWProbe, the report files on the HFS partition, the Full Check, the hardware test, the status overlay, the
RAM log of development builds and its network console. Index: ../README.md.

## Hardware probe

bench/hwprobe/ builds HWProbe, an AmigaDOS command that reads, tests and measures the Mac hardware,
the Kickstart extension and AmigaOS from the Shell. Build and install:

    make hwprobe                                   # out/hwp/HWProbe
    python3 -I bench/hwprobe/install.py <hdf>      # C:HWProbe on a Workbench volume image

`HWProbe <command> [arguments] [switches]`. A probe set writes its report to S:Probe/<set>.txt
(`TO=<file>` selects another file; a drawer it names that does not exist is created, one level) and shows it in the Shell (`QUIET`: headings and failures only).
Monitor commands show their output in the Shell (`TO=<file>`: also in that file). Ctrl-C ends a set.

Monitor:

| Command | Operation |
|---|---|
| `RB|RW|RL <addr> [count]` | Reads bytes, words or longs |
| `WB|WW|WL <addr> <value> WRITE` | Writes a byte, word or long and reads it back |
| `DUMP <addr> [length]` | Shows memory as hex and ASCII (256 bytes by default) |
| `REGS VIA1|VIA2|SCC|ASC|SWIM|SCSI|DAFB|ALL` | Shows named registers |
| `CPU` | Shows CACR, TC, ITT0/1, DTT0/1, URP/SRP, VBR, MMUSR, the stack pointers and SR, decoded |
| `SCRIPT <file>` | Runs the commands of a file, one per line (`;` starts a comment line) |
| `WAITTASK <name> [SECS=n]` | Waits until a task of that name exists (FindTask, once a second; at most n seconds, 300): return code 0, or 5 and "Not found" |
| `ECHO <text>` | Shows the text, and on the extension's console in development builds (RTGINFO[8]) |
| `RECORDS` | Shows the program records the extension holds (diag.h D_RECORDS: the table C:LoadRecords built from ENV:Records), each as a line of ENV:Records reads, with the lines read and not taken (S:Probe/Records.txt; bootmenu.md "Program records") |

Addresses and values: decimal, `$hex` or `0xhex`. Every access goes through an access-fault trap
(tc_TrapCode): an address without a device reads as "Not read: $address (access fault)". Registers
whose read changes the chip are listed and not read: VIA T1C-L, T2C-L and SR (interrupt flags, ADB),
the 53C96 FIFO and interrupt registers, the sound chip status `$804`, the SWIM data, mark, error and
parameter registers. SCC read registers go through the WR0 pointer at IPL 7.

Probe sets:

| Set | Contents | Changes |
|---|---|---|
| `FLOPPY` | SWIM mode at entry, IWM-to-ISM switch, SWIM or SWIM2, ISM registers, the parameters (of the four of a SWIM2 the chip keeps the high digits of late and early only; time 0 and time 1 are shown and marked), the clock of a SWIM2 (16 or 32 MHz, from the time of 21 bytes written with no drive enabled), the 16 status lines of both drives | controller mode, restored |
| `FLOPPY MOTOR [CYL=n] [HEAD=n] [MODE=n]` | also: motor on, tacho rate, SETMFM, recalibration, seek; 450 ms captures (two revolutions) of the track in ten read modes: ISM MFM at setup `$28`, `$38`, `$20` with DD parameters, at `$28` with the HD parameters and with the parameters at entry, at `$28` restarted after each sector; IWM read at mode `$1F`, `$17`, `$0F`, `$07` (on a SWIM2 captures 1, 2 and 6 only, with its own four parameters and setup bit 3 by its clock: `$28` with 32 MHz, `$20` with 16 MHz); per capture bytes, mark bytes, `$A1` mark bytes, error register, first Amiga sector header with its header checksum or IBM ID; files S:Probe/Track_<cyl>_<head>_<capture>.bin (`MODE=n`: capture n only) | moves the drive; setup, parameter RAM and controller mode, restored; never writes, never ejects |
| `FLOPPY MOTOR TRACKS [MODE=n]` | the capture of `MODE=n` (1 by default) on cylinders 0-79, heads 0 and 1 | as above; Ctrl-C ends it |
| `SOUND` | sound chip registers, extension mixer state, `$804` bits per 1 ms while the FIFOs are fed with silence (all at once, 22254, 11127, 44509 bytes/s; extension mixer held), the four set-ups of the extension (tones of 440, 554, 659, 880 Hz) | tones; set-up 1 restored |
| `SERIAL [EXTLOOP]` | SCC read registers and baud rates, serial.device units, the MIDI clock at both ports ("MIDI clock" below), channel A internal loopback at 300-57600 baud (characters, errors, measured rate); `EXTLOOP`: the same through a loopback plug | channel A, only while serial.device unit 0 is closed; channel B (clock only), only with the debug console off and unit 1 closed; loader set-up restored |
| `TIMERS` | VIA1 T1 latch, VIA2 T2, the extension tick, timer.device E-clock, CIA TOD, DateStamp over 1 s of VIA1 T2; timer.device requests; clock chip against the system time | none |
| `ADB [SECS=n]` | Talk R3 of addresses 1-15 (handler IDs), then every Talk reply with data for n seconds (5 by default) | none |
| `SCSI [FILES] [WRITETEST=<drawer> WRITE] [SIZE=KB]` | per ID 0-6: INQUIRY (vendor-specific bytes), unit serial number, TEST UNIT READY, REQUEST SENSE in words, READ CAPACITY, MODE SENSE pages (geometry, caching, Apple page `$30`, BlueSCSI page `$31`), READ(10) rate at 512 bytes, 8 KB and 64 KB per command with errors and retries, CMD_READ rate; BlueSCSI Toolbox (after page `$31`): capabilities, device types, working drawer, debug flag, CD images | none; `FILES`: shared file count and list (the firmware creates its shared drawer when absent); `WRITETEST`: writes, reads back and deletes HWProbe.tmp in the drawer |
| `SCSI UNIT=id DEBUGLOG=0|1 NEXTCD=n WRITE` | Toolbox debug flag (`$D6`) and next CD image (`$D8`) of that ID | BlueSCSI settings |
| `DAYNA [SCAN]` | DaynaPORT by INQUIRY (Dayna or AmigaNET, type 3): MAC address and counters (`$09`), current Wi-Fi network, BSSID, RSSI, channel (`$1C`/04), scan state and results (`$1C`/02, 03); `SCAN`: a new scan (`$1C`/01); SANA-II view through daynaport.device (device query, station address, global and type statistics, online state) | `SCAN`: Wi-Fi scan; opening daynaport.device |
| `CACHE` | ALU loop, reads, writes and a copy timed on VIA1 T2: caches as found, data cache off, both off, the test buffer write-through and copyback | CACR and the buffer's page descriptors, restored |
| `CART` | handoff page, boot settings, INTENA/INTREQ/DMACON/ADKCON, custom register cells, both copper lists decoded, CIA cells, the extension's counters and state per part (blitter, renderer, MMU, CIAs, Paula, audio.device, serial.device, ADB, joystick layer, SCSI), the trapped custom-register writes by register and site (development builds), the interrupts per Mac level that no source of the extension claimed ("Unexpected interrupts by level": [0] the spurious interrupt, [1] and [6] VIA1 without its shift register or timer 1 flag, [2] and [3] every one, [4] the SCC without serial.device, [5] the sound chip without a status bit, [7] the level 7 autovector, passed on to the Amiga table), RAM chunks and reserved ranges, MMU translation ranges; the RAM log to S:Probe/RAMLog.txt | none |
| `RAMLOG` | the RAM log ring to S:Probe/RAMLog.txt | none |
| `SYSTEM` | exec (tasks with stack use, libraries, devices, resources, interrupt vectors and servers, memory), DOS list, screens, ChipRevBits0, display database, Picasso96 boards and modes | none |
| `TEST [SIZE=KB]` | blitter patterns against a reference (copy, descending copy, minterm, fills, five lines), copper COPER timing (native display only), CIA timers against VIA1 T2, audio.device tone, Paula DMA tone with its interrupt rate, channel A loopback, free fast RAM test, SCSI read verify (two reads, READ(10) against CMD_READ) | tones; COP2LC restored; serial as SERIAL |
| `SOFTWARE` | resident modules (address, version, priority, owner), trap and exception code of every task, the CPU vectors through the vector layer (CPU table and Amiga table, owner of each slot), memory lists with free-chunk sizes, the crash report log | none |
| `REPORTS` | the report table and the Mac profile, diagnostics and crash report files of the boot disk, copied into S:Probe (text with LF line ends) | none |
| `SNAPSHOT` | levels 1 and 2 as recorded on the boot disk, then SYSTEM, SOFTWARE, CART, CPU, REGS ALL, TIMERS, ADB, SCSI, DAYNA and FLOPPY (no motor); also written to Snapshot.txt on the HFS partition ("Machine reports") | Snapshot.txt on the boot disk |
| `PROFILE [ALWAYS\|KEY] [WRITE]` | when stage 2 collects the Mac profile: at every Mac startup or with P held | `WRITE`: the report table's flag |
| `VALIDATE [WRITE] [KEYS=n] [POWEROFF] [PENDING]` | the Full Check's AmigaOS part ("Full check"): one PASS / FAIL / CHECK line per item with the measured value and the expected range, into S:Probe/Validate.txt and slot 1 of Full check.txt; the Mac part appended as recorded | `WRITE`: the scratch area; `POWEROFF`: switches the Mac off |
| `SPEED [TICK] [WRITES] [RENDER] [MACCARD] [SCSI] [PAULA] [WORKBENCH] [VBR0] [FORMS] [BLITTER] [CPU] [MACMODE] [UNIT=id] [ICON=x,y] [WRITE] [FORCE]` | the costs of the extension's chip set emulation and of the Mac drivers, the write forms, the blitter, exceptions, flushes and VIA accesses ("Speed set"), into S:Probe/Speed.txt | screens and windows opened and closed; Paula level set per measurement and restored; caches off for some measurements and restored; the write forms' cells and page 0's vectors 252-255 written and restored; `WRITE`: SCSI writes to unit `UNIT=`; `FORCE`: the write forms a real 68040 has not run; VBR 0 last |
| `DAFB` | the DAFB and Swatch registers as found, decoded; the current line; the three Swatch interrupts (assertion, clear address, period); colour registers, page mode and the block write map on a saved VRAM area; VRAM timing with page mode off and on; the CLUT read, compared and written back without NOP ("DAFB set") | at IPL 7, each part put back: VRAM test area, colour registers, page mode, block write, interrupt mask, cursor and animation lines; CLUT rewritten with the values read, only when they are the palette in use |
| `DISPLAY50 [SECS=n]` | the opt-in 50 Hz trial: 512 active lines at 50 Hz with the running line timing, into S:Probe/Display50.txt ("DAFB set"); not part of ALL | Swatch VHLINE, VSYNC, VFP, VFPEQ; put back at once when the frame period does not become 20 ms, else after n seconds (10) unless Return confirms; a confirmed timing stays until the next restart |
| `PDMA [UNIT=id] [SIZE=KB] [WRITE]` | the blind transfers of macscsi.device against polled reads ("PDMA, EASC and NMI sets"): SIZE KB (2048) read in commands of 1-128 blocks over the whole drive (the boot disk, or `UNIT=`: a disk, CD-ROM or optical drive of 512, 1024 or 2048-byte blocks), each polled, blind into a long-aligned buffer and into one at 2 mod 4, compared; READ(10) past the last block, TEST UNIT READY and a compared read after it; with `WRITE` also a WRITE(10) past the end and patterns written to the scratch area (long and word moves in turn, SIZE KB at least two passes), read back polled and blind, compared; KB/s and the longest command per kind | `WRITE`: the scratch area |
| `EASC` | the sound chip ("PDMA, EASC and NMI sets"): registers as found; the rate per time increment (as found, `$2000`, `$4000`, `$8000`, `$812F`, `$C000`, `$E000`, `$FFFF`) from FIFO B's refills and from the read pointer; six pan steps of a 440 Hz tone (1 s each, to listen to); record at 11 and 22 kHz (A's write pointer, the status bits, 512 samples), record with a tone on FIFO B | tones; at IPL 5 with the extension's mixer held; `$80A`, increments, scales and FIFO control put back |
| `NMI [SECS=n]` | the level 7 interrupt ("PDMA, EASC and NMI sets"): a counting handler in slot 31 of the Amiga table for a window of n seconds (15) for the interrupt button, then one for Command-Power: entries per window against the extension's count, bursts with the time the level was taken again; not part of ALL | slot 31 of the Amiga table during the windows, put back |
| `COHERENCY` | cache coherency ("Coherency and FPU sets"): in chip and in fast memory, code written as data through the data cache and run without a push, after CPUSHA BC, after CPUSHL DC only and after CINVL IC; CACR written by MOVEC while a line is dirty, read with the caches off, after CACR back and after a push; a 6-byte loop that rewrites its first instruction, at +0 and +4 of a half-line, with CACR 0 and with the data cache only | at IPL 7 for each case; CACR put back |
| `FPU` | the FPU instructions an MC68040 leaves to software ("Coherency and FPU sets"): twelve instructions against host-computed results with slot 11 of the Amiga table as found (68040.library) and its entries counted, then with the set's own handler there as without 68040.library (trapped or not, frame, stacked PC, FSAVE frame); FSAVE after FRESTORE of a null frame and after an FMOVE | slot 11 of the Amiga table under Disable, put back; the FPU registers kept |
| `ALL [FLOPPY]` | SYSTEM, CART, CPU, REGS ALL, TIMERS, SOUND, EASC, SERIAL, ADB, SCSI, PDMA, DAYNA, FLOPPY, CACHE, COHERENCY, FPU, DAFB, TEST in S:Probe/All.txt, then RAMLOG; `FLOPPY` adds the floppy motor, seek and reads | as the sets |

Switches: `WRITE` (monitor writes, Toolbox settings, file write test, PROFILE), `FORCE` (Toolbox commands
without page `$31`), `TO=<file>`, `QUIET`, `UNIT=<id>`, `SIZE=<KB>`, `SECS=<n>`, `CYL=<n>`, `HEAD=<n>`, `MODE=<n>`, `TRACKS`;
VALIDATE: `KEYS=<n>` (key window, 10 s), `POWEROFF`, `PENDING` (only when stage 2 ran the Mac part at this Mac
startup: HWINFO[22] bit 2, cleared; bench/hwprobe/install.py puts `C:HWProbe VALIDATE PENDING` into
S:User-Startup).

### MIDI clock

A Mac MIDI interface drives a clock on the port's HSKi pin, which the SCC has on its CTS and TRxC inputs. `HWProbe SERIAL`
measures it as stage 2 does at the Mac startup and serial.device at an open (sccclk.h), one line per port:

    MIDI clock, modem port: 1002 kHz (1874 CTS changes in 4000 samples), class 1 MHz; setting 1 MHz
    MIDI clock, printer port: none (0 CTS changes in 4000 samples); setting None
    MIDI clock, modem port: rate not measurable (1874 CTS changes in 4000 samples); setting None

The figures above show the form of the lines and are no measurement. Fewer than 100 changes count as no clock. "Class" is the MIDI Clock value within 10 % of
the rate, None when there is none; "setting" is the one serial.device uses. When a class was measured and the setting is
another, a further line names Early Startup Control ▸ Serial Options ▸ MIDI Clock. "Rate not measurable": the input
changes, but no rate came out. A port is left out, with the reason, while its serial.device unit is open; the printer
port also while it carries the debug console. qemu's SCC has no such input: both ports read "none" there.

### Speed set

`HWProbe SPEED` writes one line per value, `<item>: <value> <unit>`, timed on VIA1 timer 2 and the extension's
tick count (bench/hwprobe/speed.c; its header lists the method per part). Parts named on the command line run alone;
none named: all, VBR 0 last (the Amiga vector table stays at page 0 afterwards). Values: the tick's cost and share (the cost also with both caches off),
one trapped custom-register and CIA write (again with the extension's "flush all" cell set, diag.h D_FLUSH_ALL: items
"<write>, PFLUSHA in every path", the trap paths' descriptor changes flushed with PFLUSHA instead of PFLUSH (An) of the
page; the VBR 0 reads likewise), a BLTAFWM write through the cells' writable alias $DFE000 (no trap; timed at
IPL 7), a BLTAFWM and an INTREQ write as Line-A sites (the loops' writes made sites through diag.h D_FN_ALINE for the
measurement; cartridge.md "Line-A sites"), the CPU time per word of an emulated blit (A to D copy, A, B and C to D cookie-cut, D-only fill), at IPL 7 an A-line
exception with RTE through a private vector table, PFLUSHA and PFLUSH (An) each with the table walk after it, CPUSHA BC
with clean caches and after 4 KB written, a VIA1 register read and write, the
renderer per display mode (an unchanged frame with its copper run and signatures, its rolling band and the band's
rows, 0 while the renderer reads the M bits, and its parts without the interrupts nested in it, cart/diag.h D_RND_PART:
the registers and copper run, the signatures and frame scan, the frame setup, the line loop, after the lines, and the
VIA ticks nested in the renders, with a line "parts: <sum> of <render> us per render" that is not a value (an idle frame,
cartridge.md "Idle frames", has no frame setup or line loop of its own: its time after the signatures is in "after the lines"); a build of
`make RNDLAPS=1` (diag.h D_RND_LPARTS) adds the line loop's parts, each with its laps per render and the laps' own cost
in it, about 1.8 us a lap in qemu, to show where the line loop's time goes (its unchanged frames go through their lines: the
extension's idle frames off for them, bit 3 of D_RND_BAND): `make RNDLAPS=1`, HWProbe SPEED, `make` again; a full frame and a redrawn row (whole frames, below); on the lores screen an unchanged and a full
frame with both caches off, an unchanged frame with the extension's rolling band cell set, diag.h D_RND_BAND, and the
M-bit scan of its five planes through the extension's collector, with no page written since the last scan and with
every page written before it; per mode a scrolling frame (a bitmap 64 pixels wider and
32 lines taller than the display: its display window's stop lies past $1FF), ScrollVPort a line and
a pixel each step, and the first with every frame drawn whole, bits 1 and 4 of D_RND_BAND. Each step waits, frame by frame and
12 at most, until its own frame is drawn (the rows drawn or the reused renders have risen); the value is the renderer's clock for
each drawn frame, the median of three groups of eight steps, with the frames drawn in its eight steps beside it: 8 is right, more is
a frame drawn once too often, fewer a step whose frame did not come. Also the three groups with their counts, the drawn frames reused, the rows
moved and the rows of a reused frame unlike a full redraw), on the
lores screen the frames until a change the CPU draws into a bitplane shows on the Mac screen (again with the rolling
band cell set) and the CPU share lost while 32 of its lines change each frame (the tick part's counting loop under
Disable(), the VIA1 tick and the renderer, over 6 frames against the loop at IPL 7), with Display Updates every frame
and every second frame (diag.h D_RENDER_DIV set for the measurement), last a lores screen with a copper gradient (a graphics.library user copper list: colour 0 every
second line to one of 128 colours, colour 1 every fourth line to one of 64; the renderer's frame CLUT in the 8-bit
mode) with its unchanged frame and parts, a redrawn row and a full frame, then the c2p frames (the lores 256-colour
screen drawn each frame by a merge chunky-to-planar routine of the probe's: the renderer's time per whole frame and the
routine's call, with the extension's c2p shortcut, diag.h D_FN_C2P and docs/cartridge.md "c2p shortcut", and
without; the line "c2p shortcut, Mac screen" gives the Mac screen's rows that equal those the program's own c2p gave
for the same pictures, the planes holding a third one meanwhile), last a full frame of a programmed beam the size of
Multiscan's 640 x 480 (2 hires planes on a 525-line beam the probe sets itself, BPLCON2 changed each frame: the
renderer's lines past 311); the part MACMODE: the modes of the Mac screen's size that the monitor driver MacChipset adds
(cartridge.md "The Mac display's own monitor driver"; without it "Not measured"), 256 colours and HAM8, an unchanged frame, a
redrawn row and a full frame (by the renders, as one can take several frames of the beam; not by whole frames); on the lores screen
also a full frame with the extension's MOVE16 cell set (diag.h D_MOVE16: rows copied and filled by longs instead of
MOVE16 lines, for the comparison of both), Mac.card
fill, copy (both again with D_MOVE16 set), scroll, planar blit, text and pixel, macscsi.device CMD_READ and CMD_WRITE of 64 KB, CMD_READ of 512 bytes (40 rounds of
32 commands; the value is their median, the slowest and the fastest round beside it: in qemu it follows the host's load), the
Paula mixer per level, a Workbench window drag, 64 pointer moves and a drawer opening (`ICON=x,y`: the volume icon;
the first opening, then the later ones), the trapped custom-register writes per second on the idle Workbench and in
a window drag, likewise the trapped CIA writes per second (diag.h D_CIAFAULTS), also over the whole Workbench part, with
their time per ms at the CIA-A DDRB write's cost ("CIA write time", ns per ms), and from a development build's table
(diag.h D_CIA_TRAPS, cart/chip.c cia_note, recorded while HWProbe sets the table's cell "on" for the part)
the part's CIA writes by register and its sites from one write in 7 with the five words at
the PC (lines that are not values), each Kickstart site with a tenth of the samples or more also as a
value, "CIA writes per second from Kickstart +$<offset>, Workbench part"; the write forms: one byte, word, long, long at an odd address and MOVEM.L write into the custom page
($DFF040-$DFF04F) and into page 0 (vectors 252-255), each "right" or "wrong" against the bytes expected, with the
extension's fault count (`FORCE`: also a long across the custom page's start, MOVE16 and TAS, which cart/chip.c
acc_fault_c completes from a 68040's write-back slots; until a real 68040 has run them, `HWProbe SPEED FORMS FORCE`
runs them on their own, so that a hang loses no other value); CIA-A PRA and VHPOSR reads on VBR 0, VHPOSR reads on
the extension's table (trapped there too), and a raster wait (VHPOSR's line byte read until
it changes, 312 times) on VBR 0 and on the extension's table: its reads per line and the lines it did not see per
frame, which a wait for one exact line misses. The reference
holds qemu's values; those of the real machine are to be measured. Last, the section "Trapped custom-register writes" of a
development build: the writes since the extension's start per register, and its most frequent writing sites
from one write in 7 (PC, samples, form, register, the five words at the PC when the report is written;
cart/chip.c trap_note). In qemu the PC is the
writing instruction's (its 68040 restarts the instruction); a write completed from the frame's write-backs (a
real 68040) carries "+write-back" and the PC of the instruction executing when the fault was detected, a later
one (M68040 UM 8.2.1, 8.4.6). Each value is the median of
repeated measurements started at a vertical blank (five for most; speed.c header); the Workbench values are busy time, without the time the system
waits for the vertical blank. The waits for the drive are in them: macscsi.device polls the chip until the drive answers (cart/scsi.c
esp_wait). In qemu a disk answers in the host's time, so these waits follow the host's load: a drawer's first opening, 44 requests, took
62.7 ms with a disk that answers at once and 107 ms with 1 ms an answer. A SPEED run in qemu therefore gives class Qemu of ../qemu.py
`disk_ns=SPEED_DISK_NS` (the environment variable AOS_DISK_NS=30000): each read and write is answered 30 us of the guest's clock after the
request, whatever the host does (../qemupatches/qemu-scsi-disk-guest-time.patch). Only runs with the same setting are compared; of runs without it, as the
waits only add, the smallest of several.
The report text stays in memory until the last measurement, so no file write falls between them.

Whole frames (speed.c "whole frames"): the lines "full frame", with its variants caches off and MOVE16 off, "redrawn row", "c2p frame"
and "c2p frame, shortcut" count only renders that drew the picture whole. A step (MoveScreen by one line; one buffer converted) is followed
by a whole render, on an interlaced screen by one or two, by renders of 21 to 94 rows (on qemu's 640 x 480 screen) and by renders that draw nothing; the numbers of
the last two change from start to start. Each step polls the render counters until a render has drawn at least 7/8 of the most
rows drawn by one render in the two steps before the first, 12 frames at most. The value of a full frame is the median of 24
steps in us per drawn frame, with the number of steps that gave a frame beside it (24 is right); that of a redrawn row the median of the
whole frames' time above an unchanged frame's, divided by their rows. The interrupts nested in a render are part of its time. Four starts at
three different phases, one of them with 6 KB more in the Kickstart extension (2026-12-26, qemu 11.1.2 -icount shift=5,sleep=off): all within 0.5 %.
Values of these lines from before 2026-12-26 are not comparable: they are means over all renders, us per render, mostly about half of the present ones,
and change with the number of short renders counted. Hires interlace 16 colours: 48.9 to 61.4 ms per render from start to start and build to build before,
93.4 ms per drawn frame now; its redrawn row 199.0 us before, 193.9 now.

The extension state comes from its diagnostic table (cart/diag.h; address in RTGINFO[15]): numbered
cells only, the labels are in the probe's string table. ADB requests go through the extension's
one-shot request byte; the replies come from its transaction log (cart/adb.c), so the probe never
drives the VIA1 shift register itself. Reports hold numbers as read: under qemu the floppy status lines,
the SCC loopback rate, the cache timings and the sound chip status bits do not show Quadra 800 behaviour.

### The card for a run on the real Mac

`python3 -I bench/hwprobe/quadra1.py --hdf <Workbench volume> --out <folder>` builds a card for the Quadra 800: a single
image with the volume, Picasso96, C:HWProbe and the scripts of bench/hwprobe/quadra1/, a CD image for `PDMA UNIT=3`, and
the sheet of steps (quadra1/sheet.md). `Execute S:Quadra1` on the Workbench runs every measurement that needs nobody, one
after the other, the reports in S:Probe. S:Probe/Progress.txt gets a line before and after each: after a hang and a
restart the same command goes on behind the one that hung. Reports are written in RAM and copied afterwards, because a
hang with a file open on the volume can leave it with a bad block that stops the validator, and with it every later write.
`Execute S:Q <name> <command>` does the same for one command typed by hand, the interrupt button's `HWProbe NMI` included. `Execute
S:CD32`, after a start with Chip Set CD32, runs C:akitest (bench/akitest.c) on the data CD; its lines go to the debug console only,
so the script takes them from the RAM log (`HWProbe RAMLOG`) into S:Probe/Akiko.txt.

### DAFB set

`HWProbe DAFB` (bench/hwprobe/dafb.c) measures the DAFB and Swatch behaviour listed below on the real Quadra;
in qemu it checks the function only. Sources: Apple's DAFB II specification 343S0128-A (bitsavers DAFBII_ACDC.pdf,
"[DAFB2]"), HardwarePrivateEqu.a, DAFBDriver.a and DepVideoEqu.a of System 7.1. The report:

- the Mac ROM checksum, the video RAM size (RTGINFO[10] or HWINFO[43]) and the frame buffer (RTGINFO);
- DAFB registers +$00-$2C and Swatch registers +$100-$16C as found (bits 11-0 and the long as read; the clear
  addresses +$10C, +$110, +$114 are not read, an access clears), the video base against the frame buffer
  base, the Configuration register decoded ([DAFB2] 6.6.1: bit 0 word interleave, 1 row interleave, 2
  interlace, 3 convolution, 4 video refresh, 7-5 refresh cycles minus 1, 8-11 the added clocks of CAS width,
  RAS width, RAS precharge and page mode writes), and the vertical registers as a field ([DAFB2] 6.6.2.3:
  half-lines from a zero point inside sync; VBPEQ < VBP < VAL < VFP < VFPEQ < VSYNC < VHLINE);
- the current line (+$16C) read for 25 ms: range, changes, lines a second;
- the Swatch interrupts by bit ([DAFB2] 6.6.2.1: bit 0 VBL, cleared by an access to +$114; bit 1 animation
  line, +$110; bit 2 cursor line, +$10C): the status 25 ms after a clear with every bit masked, then per bit
  with the cursor line at VAL / 2 + 100 and the animation line at VAL / 2 + 200: the time to the first
  assertion and the current line then, which clear address clears it, the period to the next one; mask and
  lines put back. The Mac OS driver's slot interrupt is the cursor line interrupt (DAFBDriver.a: CrsrLine =
  VFP / 2 + 1, mask `$4`, cleared through +$10C), and that is the bit qemu models (a 16.6258 ms timer); the
  DAFB's interrupt reaches no CPU level here (VIA2's IER is cleared), so every test polls the status;
- colour registers (+$30-$3C: written, read back, put back), page mode enable (written to the other value and
  read back, unless word interleave is on: DAFBDriver.a keeps page mode off then) and the block write map:
  32 longs, one data bit set each, written to 16-byte blocks of `$A5` with block write enabled; the result is
  "as the specification" (data bit 8n+m, m 0-3, writes colour register byte n into byte n of longword m;
  [DAFB2] 6.5.5), "none" (plain writes) or the changed bytes per bit; also which bytes a MOVE16 line of
  enable masks changes;
- VRAM timing on the 8 KB test area (the end of the video RAM, else below the picture), page mode off and on:
  long writes and reads in sequence, long writes each in another 1 KB row (a page miss each, [DAFB2] 6.5.4),
  MOVE16 lines RAM to VRAM and VRAM to RAM, and with block write the 16-byte block writes and MOVE16 lines of
  them; ns per access and MB/s ([DAFB2] Table 12 gives the DAFB II's clocks);
- the CLUT (AC842, index +$200, data +$213) read twice from index 0, against a linear ramp and the front RTG
  screen's colours (GetRGB32); when the read is the palette in use, written back as read without NOP between
  the bytes, as Mac.card writes it, and read again (on a difference, once more with a NOP).

Everything that writes VRAM or a DAFB register runs at IPL 7, below 60 ms a span, and puts back what it
found. Mac.card has one mode, the depth of Display Mode (Hardware Options), so the palette and video base
of every depth come from one run per depth.

`HWProbe DISPLAY50 [SECS=n]` reads the vertical registers (a consistent, non-interlaced field) and the frame
period (bit 0, else bit 2), sets VHLINE to the even value nearest VHLINE x 20 ms / period, VFP to VAL + 1024
(512 lines), VFPEQ and VSYNC at their distances, and measures the period again: not 20 ms within 2 %, the
registers go back at once; else the Shell asks for Return within n seconds (10) and puts them back without
it. The 50 Hz timing at VGA's 31.47 kHz line rate is VHLINE 1258-1260; in qemu,
which takes no Swatch timing, the registers go back at once.

### PDMA, EASC and NMI sets

`HWProbe PDMA`, `HWProbe EASC` and `HWProbe NMI` (bench/hwprobe/pdma.c, easc.c, nmi.c)
measure the pseudo-DMA port, the EASC and the level 7 interrupt on the real Quadra; in qemu they check the function
only.

PDMA: macscsi.device moves the blocks of a READ or WRITE whose `scsi_Length` is exactly the blocks named by
blind transfer through the pseudo-DMA port (cart/scsi.c blind_cdb, esp_blind: long moves for a long-aligned
buffer, word moves otherwise); any other HD_SCSICMD moves polled, a byte per Transfer Information command, so a
READ(10) with `scsi_Length` 2 bytes longer reads the same blocks without the port. The set compares the two blind
reads with the polled one over SIZE KB spread across the drive, writes patterns to the scratch area with
`WRITE` (the only blocks a HWProbe write test writes), and sends commands past the last block, which the target
ends before the data phase. Its last line counts the bus errors in the port loops during the set that the fix-up
table resumed (diag.h D_FIX_TEA; cart.S fix_tab, chip.c fix_fault): a target pausing inside a 512-byte block
longer than the port waits. A BlueSCSI target cannot be made to end a data phase inside a 512-byte
block: firmware v2026.08.17 sends data in whole
sectors (src/BlueSCSI_disk.cpp diskDataIn_callback: "Macintosh SCSI driver can get confused if pauses occur in
middle of a sector"), rejects a READ past the end before the data phase, and ends a READ inside its data phase only
on an SD card read failure, at a multiple of 32 KB (start_dataInTransfer, half of its 64 KB buffer). Its
`[SCSI] DataPhaseDelay` (microseconds, at most 65535) delays the start of every data phase and `PhaseChangeDelay`
every phase change (lib/BlueSCSI_platform_RP2MCU/scsiPhy.cpp): a slow target at block boundaries, which the
per-command times show. qemu: blind 5.2-6.1 MB/s with long moves, 3.3-3.6 MB/s with word moves, polled 0.31 MB/s,
no byte different; READ(10) past the end: status 2, sense key 5, ASC `$21`; no bus error, except with the stalls of
qemupatches/qemu-esp-pdma-stall.patch (test pdmafault).

EASC: registers from the [EASC] memory map (bitsavers mess/Enhanced_Apple_Sound_Chip_EASC.html) and NetBSD
ascreg.h; the order of writes and the values as found from Apple's FinishBatmanInit (System 7.1 SndPrimitives.a
lines 704-735: scale A `$7F`/`$00`, B `$00`/`$7F`, interrupt control 1 = masked, `$80A` = 2, FIFO control
0 then `$80` around the increment `$812F`). Each step runs at IPL 5 under Forbid with the extension's mixer held
and puts back what it found. Rate: FIFO B refilled by 256 bytes whenever `$804` bit 2 shows it less than half
full; bytes a second between the first and the last refill, and the read pointer's movement; the line also gives
44100 x increment / 65536, the inference to be confirmed (whether `$FFFF` takes a 44.1 kHz feed). Pan: six steps
of 1 s, a tone on FIFO A with A's scales left only, right only, both full, both `$40`, then on FIFO B left only
and right only; the listener notes where each step sounds. Record (`$80A` bit 0, bit 1 = 22 kHz): A's write
pointer over the first 40 ms after a clear (1024 samples last 46 ms at 22 kHz), the status bits per 1 ms, 512
bytes read from FIFO A (minimum, maximum, mean, distinct values); then record at 22 kHz with a tone on FIFO B
(both rates). On version `$BB` the byte at `$1000` (NetBSD's record address there) is read too. qemu takes 22257
bytes a second whatever the increment (single steps vary with the host audio timer), keeps the `+$F00`
registers as written (the pointers do not move: "did not move"), has no record path.

NMI: the set reads the Amiga table's address from the extension (diag.h D_VBR_AMIGA: address 0, or the table a
program moved VBR to, for example 68040.library), puts a handler into slot 31 (level 7 autovector) that counts its
entries and adds the VIA1 timer 2 time between entries that followed each other without a pass of the main
loop, and puts the previous value back at the end. Window 1 asks for the interrupt button, window 2 for
Command-Power (n seconds each, 15). Per window: entries, the extension's own level 7 count (CART "Unexpected
interrupts by level" [7]), and bursts (entries less than 50 ms apart): the M68040 takes level 7 on each
transition to 7 and again whenever the mask drops from 7 while the request stays at 7 (M68040 UM 8.2.9), so a
button that holds the level while pressed gives a burst whose length is the time held, a pulse gives one
entry. The E-clock and the extension's tick stand still during a burst. qemu's monitor command `nmi` holds the
level 100 ms of qemu's clock; the burst of entries delays its release (about 6-8 s of timer 2 and 45000
entries in the test).

## Machine reports

Three levels record the connected Mac into files on the HFS partition of the boot disk, which Mac OS
and the host read without AmigaOS: hardware faults, software faults and parts for the build are
traced on a machine that does not reach AmigaOS as well as under it.

| Level | Written by | When | Files on the HFS partition |
|---|---|---|---|
| 1: Mac profile | stage 2 under the Mac ROM (s2prof.c), through the ROM File Manager | P held at the Mac startup or during the 3 s countdown; every Mac startup when the report table's flag is set | Mac profile.txt, Mac profile.bin |
| 2: crash capture | Kickstart extension (cart/crash.c), block writes straight to the 53C96 | every exception that ends a program or the system, every dead-end Alert(), every access fault the extension's fault-loop guard gives up (cart/chip.c acc_fault_c: the same fault 16 times in a row without its instruction completing; recorded whatever handles it, with a "Fault loop" line), every interrupt stack overflow the VIA1 tick finds (cart/vbr.c istack_check: the canary at the bottom of the extension's interrupt stack written over; an "Interrupt stack overflow" event without registers, once per 2 s) | Crash report.txt, Crash report.bin |
| 2: diagnostic run | the Early Startup Control's module (cart/diagrun.c), before DOS | Early Startup Control ▸ Hardware Diagnostic... | Diagnostics.txt, Diagnostics.bin |
| 3: snapshot | HWProbe under AmigaOS | `HWProbe SNAPSHOT` | Snapshot.txt (and S:Probe/Snapshot.txt) |
| Full check, Mac part | the hardware test program (hwtest/check.c) under the Mac ROM | F held at the Mac startup; Early Startup Control ▸ Full Check... | Full check.txt, slot 0 |
| Full check, AmigaOS part | HWProbe under AmigaOS | `HWProbe VALIDATE` | Full check.txt, slot 1 (and S:Probe/Validate.txt) |
| hardware test | the hardware test program (hwtest/), without AmigaOS | D held at the Mac startup | Hardware test.txt |

Files. mkimage.py reserves the nine files (contiguous, fixed length) and writes their table into the
block before the boot settings block (report.h: magic `RPTT`, version 2, flags (bit 0 Mac profile at every
startup, bit 1 Full Check at the next startup), the scratch area (1024 blocks of the AOS31_Payload
partition, written only by the write tests of VALIDATE WRITE and the hardware test), the header's and an
entry's length in bytes, then per file its first block, block count, slots, kind and name). No writer
changes a file's length, so its blocks stay where the table says, and the Kickstart extension and
HWProbe write them by block. Text files are Mac text (CR
line ends, type TEXT, creator ttxt), padded with spaces; their first line names the level, sections
start with `== Name ==`. A .bin file holds a 16-byte header (`MPRF`, `CRSD` or `DIAG`, version 2,
bytes used, the header's length) and records: tag (4 bytes), length (4 bytes), data padded to a long;
`END ` ends.

Later versions of these formats (report.h; the settings block likewise, bootcfg.h) keep every field
where it is and add only at the end of a header or an entry (or a record with a new tag), saying so in
the lengths; the readers (the Kickstart extension, stage 2, the hardware test, HWProbe, reports.py)
take any later version, read the fields they know and skip the rest by the lengths. The table of
version 1 (images built before version 2: entries of 48 bytes from byte 32) is read by reports.py
only; the other readers take it as no table, and the image is built again.

Level 1 (Mac profile). Boot blocks run before the file system is set up (the ROM reads them through
the driver), so stage 2 calls InitFS and MountVol as the System's boot blocks do (Boot1.a), writes the
two files and unmounts the volume again. Sections: Machine (Gestalt machine type, processor, FPU,
MMU, RAM, Mac clock, the key or the flag that started it), Gestalt (36 selectors, "selector not
defined" where the ROM has none), ROM (base, version, size, stored and calculated checksum), Low
memory, Slots (sInfo record and declaration ROM format header of slots 0 and 9-14), sResources (every
sResource, disabled ones too: type, name, driver, hwDevId, flags, minor and major base), Video modes
(each mode of each video sResource), PRAM (256 bytes), ADB devices (the ADB Manager's table), SCSI bus
(INQUIRY, TEST UNIT READY, READ CAPACITY per ID). Records: `GEST`, `ROMH` (ROM header), `ROMC`,
`LOWM` ($0000-$1FFF), `SINF`, `FHDR`, `SRSC`, `VPB `, `PRAM`, `ADB `, `INQ `. The setting:
`HWProbe PROFILE ALWAYS WRITE` (or `KEY`), or `mkimage.py --profile-always`.

Level 2 (crash capture). An exception is recorded when it reaches exec's handler and the task's
trap code ends the task (exec's default, a dead-end alert, or dos.library's "Software Failure"
requester, both in the ROM) or the CPU was in supervisor mode; a program's own trap handler may
resume, so its exceptions are not recorded. One of the extension's own handlers is recorded always (cartridge.md "Interrupt stack"). Alert() through its vector is recorded when it is a dead
end, unless it repeats the exception just recorded. One entry: Event (vector or alert number, SR, PC,
frame format, access address and SSW), Task (name, CLI command, state, stack, trap code, nesting),
Registers, Segment (program and hunk with offset, a Kickstart module by RomTag, the Kickstart
extension, or the nearest library), Code, Stack, Machine (VBR, CACR, TC, the Amiga table's handler),
RAM log tail; records `HEAD`, `FRAM`, `TASK`, `REGS`, `CODE` (PC ± 256), `STAK` (4 KB), `BLOG`.
The entry goes into the next of 8 slots (entry numbers count up; the oldest slot is reused). The
blocks are written at once when no request holds macscsi.device's semaphore; otherwise the record
waits in RAM outside the image (link.ld crash_buf, kept by ColdReboot and by the reset of a dead-end
alert) and the VIA1 tick writes it when the bus is free, after 10 s by force (the holder is taken as
dead), or at the next start; the entry says which.

Level 2 (diagnostic run). Early Startup Control ▸ Hardware Diagnostic... runs, without DOS, from the
menu's module (cart/diagrun.c is built into it, docs/bootmenu.md; it reads the extension's cells
through the call table):
Hand-off (HWINFO), CPU and MMU registers, Mac chips (SCC RR0, VIA1/VIA2 registers and timer 2, sound
chip version), Memory list (free chunks by size), RAM test (the largest free fast RAM block, up to
8 MB: address in address, $AAAAAAAA, $55555555, caches pushed in between), Timer (VIA1 ticks per
second), ADB (shift register interrupts), SCSI bus, Resident modules, Diagnostic table (every cell
of cart/diag.h by id), Crash report entries, RAM log, Summary. The page lists each part as Working,
Defective or Not Present, and the report as Saved or Not Saved. Records: `HWIN`, `RTGI`, `CPU `,
`VIA1`, `VIA2`, `MEML`, `RAMT`, `TIME`, `INQ `, `RESM`, `DXCE`, `BLOG` (the whole ring).

Level 3 (HWProbe). `SOFTWARE`, `REPORTS`, `SNAPSHOT` and `PROFILE` ("Hardware probe" above).

Reading the files:

    python3 -I reports.py <image>                          # the table
    python3 -I reports.py <image> --show "Mac profile.txt"  # a text file (LF line ends)
    python3 -I reports.py <image> --crash                  # crash entries, oldest first, records decoded
    python3 -I reports.py <image> --dump "Diagnostics.bin" # the records of a .bin file
    python3 -I reports.py <image> --extract <dir>          # every file
    python3 -I reports.py <image> --summary                # the Full Check and hardware test items as a table
    python3 -I reports.py <image> --probe <dir>            # S:Probe of the AmigaOS partition (HWProbe's reports)

`<image>`: out/HD00_512.hda after a qemu run, or the BlueSCSI image file (HD00_512.hda) from the SD
card. `--probe` reads the AOS31_FFS partition of a single image (`make single`) or an AmigaOS volume image (.hdf)
through xdftool (env XDFTOOL) and needs no report table. hfsutils: `dd if=<image> of=hfs.img bs=512 skip=96 count=49152`, `hmount hfs.img`,
`hcopy -t ":Mac profile.txt" -`. On a Mac: the files on the HFS volume of the boot disk.

Floppy research. An AmigaDOS track is MFM at 250 kbit/s on a drive turning at 300 rpm: 6250 MFM
words per revolution and 11 sectors of 544 words. Each sector opens with the sync `$4489 $4489`, the
IBM MFM address mark `$A1` with a missing clock bit. The SuperDrive turns at 300 rpm in MFM mode, and
the ISM reads and flags this mark (SWIM Chip User's Reference). The ISM starts a read after 64 minimum
cells followed by a mark. An Amiga sector has 16 minimum cells before its sync, and the track gap
has more. Captures 1-3 of `FLOPPY MOTOR` show whether a read started before the gap keeps byte frame
through the following sectors, and capture 6 whether the short sector preamble resynchronises it.
The IWM read path returns groups of 8 cells from a 1 cell and drops the zero cells between them;
captures 7-10 hold the VIA1 T2 time of each byte. `python3 -I bench/hwprobe/mfmscan.py [--adf FILE]
[--out FILE] FILE...` decodes Amiga and IBM sectors from the capture files and from raw MFM bit
streams; `bench/hwprobe/test_mfmscan.py` is its self test on synthetic tracks. Under qemu the SWIM
has register sets only, and every capture is empty.

Under qemu: the Mac profile, the crash capture, the diagnostic run, the snapshot, both Full Check
parts and the hardware test run as on the Mac (tests profile, crash, diag, snapshot, fullcheck, validate,
hwtest); the VIA1 tick runs slower than 3917 Hz there. What else differs under qemu: "Hardware probe" (last
paragraph) and "Hardware test" (qemu).

## Full check

Every check that needs the real machine, in one run; read-only unless a switch says otherwise. Each
item is one line: PASS, FAIL or CHECK (to be judged by the user, or not measurable here), the measured
value and the expected range. The report is Full check.txt on the HFS partition ("Machine reports"):
slot 0 the Mac part, slot 1 the AmigaOS part; `reports.py <image> --summary` prints both as a table.

| Started by | Mac part (before AmigaOS) | AmigaOS part |
|---|---|---|
| F held at the Mac startup | stage 2 loads the hardware test program (hwtest/check.c) and goes on to AmigaOS afterwards | `C:HWProbe VALIDATE PENDING` in S:User-Startup runs it at that startup |
| Early Startup Control ▸ Full Check... ▸ Restart | the report table's one-shot flag; the Mac restarts through its ROM and stage 2 runs the Mac part | as above |
| `HWProbe VALIDATE` from a Shell | as last recorded (appended to S:Probe/Validate.txt) | at once |

Mac part (hwtest/check.c, under the Mac ROM): machine, processor, FPU and MMU (Gestalt), ROM checksum,
RAM layout (stage 2's PTESTR chunks against Gestalt 'ram '), MemTop, VIA1 clock against the clock
chip's one-second edges, clock chip running and its year (battery), parameter RAM validity (NuMc, SPValid
$A8, its sum), soft power off (Gestalt 'hdwr' bit 19), sound chip version, video mode, monitor sense
lines (DAFB $F980001C), the driver's modes and depths, video RAM, ADB keyboard and mouse (ADB
Manager), SCSI bus, floppy controller, drive and disk (DD, HD), Ethernet address PROM and SONIC
revision, slot declaration ROM CRCs.

AmigaOS part (bench/hwprobe/validate.c): RAM layout and exec's memory lists; against the clock chip
over SECS seconds (5): VIA1 clock, the extension's VIA1 tick (3917 Hz), E-clock, CIA-A TOD, system time
drift, and CIA-B TOD within a frame; the cost of one trapped custom-chip write (INTENA written with 0),
frame rate and renderer frame time; data cache speed with copyback, write-through and off; sound chip
status bits and FIFO rate, the tones of the four sound set-ups (440, 554, 659, 880 Hz), left only, right
only, audio.device and Paula's interrupt rate; per SCC port the baud timing at 9600, the loopback plug,
an external clock on HSKi/GPi (line changes, as MIDI interfaces drive them); ADB keyboard and mouse,
a key window (KEYS=, 10 s: F11, Shift, Control, Option pressed and released) for key-up loss and F11
(Left Amiga); display mode, sense lines, Picasso96 depths; SCSI read rate per disk, BlueSCSI Toolbox
(page $31) and its error counter log pages, the scratch area write rate (WRITE), the DaynaPORT Wi-Fi
link (network, RSSI); floppy controller, drive, disk, motor speed from the index (SETMFM), recalibration
and seek, a track 0 capture; trackloader timing on DF0: (index period and first raw read through
trackdisk.device); Ethernet PROM (its driver: network.md); soft power off (POWEROFF switches the Mac off after the report).

The Mac restart (Full Check..., and the hardware test's end) jumps to ROMBase + $0A as ShutDownMgr.a's
ShutRestart does, with caches, MMU and transparent translation off and VBR 0. The ROM's restart code takes
exceptions through low memory, so the Mac ROM's vectors go back to $0 first: stage 2's takeover keeps
them in the block at $F4DC00 (memmap.h MM_ROMVEC), the hardware test keeps its own copy. From AmigaOS the
MMU goes off as stage 2 turned it on, backwards: tables built in the boot tables' area (in supervisor mode,
at its fast RAM address while it is lent: memory.md "Memory layout") map the handoff
page at $F7F000 and at its physical address; the switch copied to $F7FF00 loads them, goes on at the
physical address and turns translation off there. VIA1 PB6 is set back to the
Mac interrupt mapping, and one PTEST clears qemu's fault status word (qemu keeps the ATC bit of an
earlier MMU fault for later bus errors, which the ROM's slot probing then misreads).

### Coherency and FPU sets

`HWProbe COHERENCY` and `HWProbe FPU` (bench/hwprobe/coher.c, fpu.c, rt.S coh_code, coh_loop, fpu_frames,
fl_count, fl_skip) measure cache coherency and the FPU instructions an MC68040 leaves to software on the real
Quadra, as the basis of the cache policy; in qemu, which has no cache model and computes
every FPU instruction in softfloat, they check the function only.

COHERENCY: each case runs in supervisor mode at IPL 7 on a block of chip and one of fast memory, with the page's
cache mode from its descriptor (Automatic gives a 68040 copyback). C1, code written as data (the instruction
cache does not snoop the data cache, M68040 UM 4.5; a copyback write miss loads the line and leaves it dirty, UM
4.4.2): `moveq #3; rts` pushed to memory, `moveq #1` written over it and run without a push (3 = the
instruction fetch read memory while the new code was still in the data cache), run after CPUSHA BC (1), `moveq
#2` written while the instruction cache holds the line and run without a push (1 = the instruction cache's old
line), after CPUSHL DC only (still 1 when the instruction line stays valid), after CINVL IC (2). C2, CACR written
by MOVEC as a program does it (cart.S cc_hook sees only exec's CacheControl; a disabled cache is bypassed but
keeps its contents, UM 4.2): `$11111111` in memory and `$22222222` dirty in the data cache, MOVEC 0 to CACR,
read (`$11111111` = memory without the dirty line), `$33333333` written with the caches off, CACR back, read
(`$22222222` = the old dirty line seen again), CPUSHL DC and read with the caches off (`$22222222` = the old
line pushed over the newer data); nothing touches the stack between the two MOVECs. C3, the cache line register
(UM 4.2: "Even if the instruction cache is disabled, the M68040 can cache instructions because of an internal
cache line register. This happens for instruction loops that are completely resident within the first six bytes
of a half-line"): the loop `move.w d2,(a0); dbf d1` (6 bytes) writes `addq.w #1,d3` over its own first
instruction on its first pass and runs 999 more; at +0 of a half-line it lies within the first six bytes, at +4
it crosses into the next half-line; CACR 0 (both caches off) and `$80000000` (data cache only, as Data Only
leaves it; with a copyback page the new instruction also stays in the data cache). The line gives in how many
passes the new instruction ran: 999 = fetched again each pass. Reading for the policy: copyback with C1 at 3 and
1 means code a program writes needs CPUSHA (or CacheClearU) before it runs; C2 at `$11111111`/`$22222222`
means a program that switches the data cache off by MOVEC loses or revives data; Write-Through (CPU Options,
then the set again) leaves C1's first case at 1 and C2 as written, Data Only leaves C3. qemu: every case as
written (1, 1, 2, 2, 2; `$22222222`, `$33333333`, `$33333333`; 999 of 999).

FPU: the MC68040 leaves the instructions of M68040 UM table 9-10 (FSIN, FCOS, FTAN, FATAN, FETOX, FLOGN,
FTWOTOX, FASIN, and FACOS, FINT, FMOD, FREM, FSCALE and others) to software: each raises the unimplemented
floating-point instruction exception, vector 11 with a format `$2` frame whose PC is the next instruction's and
which holds the operand's effective address (UM 9.6.1); an FPSP emulates it. The set shows AttnFlags,
68040.library (version and address, FindName on the library list), slots 11 and 55 of the Amiga table (diag.h
D_VBR_AMIGA), and the first long of an FSAVE after FRESTORE of a null frame and after an FMOVE (UM 9.8: null
`$00000000`, idle `$41000000`, unimplemented instruction `$41300000` with 48 bytes after the first long, busy
`$41600000` with 96). Then twelve instructions (the hardware test's table: FADD, FMUL, FDIV, FSQRT in the FPU,
the eight above; host-computed results, exact or within 4 ulp) under Disable, twice: with slot 11 as found
(68040.library's FPSP when the library is loaded, else not run) and a counter in front of it, and with the set's
own handler there, as on a system without 68040.library: it counts, keeps the frame format and vector, the
stacked PC less the instruction's address, the effective address and the first long of its FSAVE, puts the FPU
into its null state with its registers kept, and returns after the instruction. On a 68040 the eight trap with
format 2, vector offset `$02C`, PC + 4 and an unimplemented instruction frame, and give the right results only
with the library. Last, the handler's own check, which traps in qemu too: the F-line word `$F800` (coprocessor
4, which neither has) gives a format 0 frame with the word's own PC, and an FPU register set before it reads the
same after it. qemu: none traps, all twelve equal or within 4 ulp (FTAN, FATAN, FASIN 1 ulp) both times,
FSAVE null and idle, the handler check trapped (format 0, `$02C`, + 0, FSAVE idle, registers kept); 68040.library 37.30 loaded, the Amiga table moved from 0 (at `$00258944` in the test,
slot 11 `$0025D808`).

## Hardware test

A Mac hardware tester that needs neither AmigaOS nor the Kickstart extension: hwtest/, started with D held
at the Mac startup. mkimage.py puts its image (hwtest/mkimg.py: header, code, relocations) after the payload
in the AOS31_Payload partition, with Kickstart's topaz 8 of the ROM the image is made with in its font table
(hwtest/out.c ht_font, zeros in hwtest.img, the header's word 6 its offset); stage 2 reads it from there only when it is asked for, relocates it in
its payload buffer and calls it (hwctx.h), so stage 1, the cartridge and normal starts do not grow.

    make                          # out/hwtest/hwtest.img, in out/HD00_512.hda
    make HTFLAGS=-DHT_ONLY=0x3FFF O=out/htq   # test build: part-2 tests by bit (hwtest/main.c), RAM left out

Start screen: Return starts at once (after 10 s by itself); W adds the floppy write test, and S then
confirms the disk in the drive as a scratch disk. Part 1, under the Mac ROM: video test patterns (colour
bars, grid, grey ramp, read back) in each depth of the current mode family through the video driver, the
video items, FPU results against host-computed tables (FADD, FMUL, FDIV, FSQRT in the FPU, exact; then FSIN,
FCOS, FTAN, FATAN, FETOX, FLOGN, FTWOTOX, FASIN as the separate item "FPU functions (FPSP)": unimplemented
on the MC68040 (M68040 UM table 9-10), each an F-line exception that the ROM's FPSP emulates, 4 ulp; the
F-line vector and the exceptions counted while they ran are shown; when the vector is not in the ROM the
item is not run (CHECK). The Quadra 800 ROM `$F1ACAD13` points vector 11 at `$4088D9FE`, whose first
instruction picks out the format `$2` frame of vector offset `$2C` and whose handler starts with FSAVE: an
FPSP in the ROM), the parameter RAM
through ReadXPRam, slot declaration ROM CRCs. Part 2, the ROM left (IPL 7, the test's vector table,
MMU off, I/O non-cachable through DTT0/DTT1, data cache off): video RAM March C-; integer instructions
(MULU.L/MULS.L/DIVU.L/DIVS.L 64-bit, bit fields, ABCD/SBCD, CAS, MOVE16, ADDX, CMP2); MMU table walk
(own tables, PTESTR, an invalid and a write-protected page, U and M bits); instruction and data cache
coherency (CPUSHL, CINVL through a copyback and a non-cachable alias) and cache speed; VIA1/VIA2
registers, VIA2 timer 1, VIA1 timer 2; per SCC port register read-back, internal loopback at 9600,
38400, 57600 baud with the measured rate, a loopback plug, an external clock; sound chip registers and
FIFO rate, 440 Hz on the left only, 880 Hz on the right only, sound input (Gestalt: present or not; the
level is not measured: no record interface of the sound chip is known); the clock chip and parameter RAM
read directly (VIA1 serial lines) against the ROM's view; ADB Talk R3 of addresses 1-15 (polled VIA1
shift register); 53C96 registers, bus scan, selection timeout of a free ID, INQUIRY with parity
checking, read rate, the scratch area write test; floppy controller parameter RAM (on a SWIM2 its
late and early times, by the high digits, the bits the chip keeps), the clock of a SWIM2, drive, disk, motor
speed, recalibration, seek, track 0 capture, the write test on cylinder 79 (only with W and S); SONIC
PROM and MAC loopback; slot ROMs read again; per RAM bank (stage 2's chunks, the payload buffer left
out) data lines, address lines and March C- with two backgrounds, the RAM left zero. Results on the
screen, on both serial ports (9600 8N1) and in Hardware test.txt (written through the 53C96); a key or
the mouse button then restarts the Mac.

qemu (q800, 11.1): every part runs. Not modelled there, so these items fail or stay unmeasured: cache
timing (no cache), the SCC baud rates (characters move at once) and RR15, the 53C96 selection timeout,
the floppy drive (register sets only: no motor, index or data), slot cards (slot 0 only, without a CRC
in its format block; one more with bench.md "A second display"), sound input, MMU used and modified bits, the VIA1 tick rate (about 2700 Hz), the
custom-chip write trap's speed, Quadra 800 SCSI rates. The sound chip, the SONIC loopback, ADB, the clock
chip, parameter RAM, video modes and patterns, CPU, FPU, MMU walk and RAM tests behave as on the Mac.

## Status overlay

Command-Control-O in AmigaOS (cart/adb.c; the O press and its release do not reach the keyboard) switches a line of
the cartridge's own counters on and off over the chipset display (cart/vecs.c ovl_draw) and over an RTG screen
with Picasso96 Memory "+ n MB" (cart/vecs.c ovl_rtg; below),
in every build, off at each start; the console says "[vecs] status overlay on" or "off". It is the bottom 10 rows
of the Mac screen: while it is shown the renderer and its scrolling moves write only the rows above them, so the
display lines there are not shown, and switching it on or off fills the screen with the background and draws the
frame whole. Nothing is written to chip RAM. Characters of Kickstart's topaz 8, read from the ROM where fontgen.py
found them in the ROM the image was made with (cartridge.md "ROM data"; with another Kickstart image, whose TextFont
lies elsewhere, the overlay shows nothing); background the frame's colour 0, text the colour farthest from it in brightness (black or
white; in the 8-bit mode whose CLUT holds the Amiga palette, the palette entry farthest from entry 0). Only the
characters that changed are drawn.

On an RTG screen (Mac.card) with Picasso96 Memory "+ n MB" (p96.md "Picasso96 Memory": the bitmap in system RAM,
cart/chip.c rtg_shadow copying its written pages into the video RAM each VIA1 tick) the line is drawn into the video
RAM's bottom 10 rows after that copy (cart/vecs.c ovl_rtg): the rows are filled and the line drawn whole when it
comes, when the copy or the pointer (the virtual hardware sprite) wrote into them (rtg_shadow returns the end of
the bitmap bytes it wrote) and when the background changes; the bitmap is never written. When it goes, the rows
are put back from the bitmap with the pointer in its place (chip.c rtg_rows). Background the screen's colour 0
from Mac.card's CLUT (RTGINFO[18], boot/vsprite.h VS_CLUT, set by its InitCard): at 8 bits index 0 and the text the
entry farthest from it in brightness, at 16 and 32 bits black or white against it. Render shows 0/s and 0 us
there (the chipset renderer draws nothing while an RTG screen is shown). With the video RAM alone the bitmap is
the video RAM, and the overlay is not drawn.

    Lost ticks     0  Render 50/s  1915 us  Traps    204/s  DF- --  SCSI -

| Field | Meaning | Source |
|---|---|---|
| Lost ticks | VIA1 timer 1 periods (202 VIA clocks, 258 us) that went by without a tick, per second: a tick that comes a period or more after the time of the regular one counts each whole period past it; the ticks between them, at the time of an interrupt, do not count | vecs.c vecs_service1, ticks_lost_c |
| Render n/s, us | renders per second and their mean time (VIA clocks of the renders, at 1307/1024 us a clock) | vecs.c renders, rnd_clk |
| Traps | trapped custom-chip writes per second (as HWProbe SPEED "Trapped writes per second") | chip.c wfaults_c |
| DF | the first floppy drive whose motor runs and its cylinder | floppy/drive.c fd_lamp |
| SCSI | the target ID of the last SCSI bus command, shown for a quarter second after it | scsi.c scsi_act |

The per-second values are taken over the frames since the last window (50, a little more with Display Updates
Every Second Frame) and scaled to a second; the first second after switching it on keeps the values of the last
time. "-" is none. Not over an RTG display (Picasso96's screen is in front): the renderer does not run then, so on
the Mac.card Workbench the overlay shows only when a program takes over the display (a game, a demo, WHDLoad) or
with Picasso96 Disabled in Hardware Options (bootmenu.md).

## RAM log (development builds)

The cartridge keeps its console text (without CRs, whether or not the serial console is on) in a
32 KB ring at blog_buf (cart/link.ld: after the data copy, outside the loaded image). The RomTag
"bootlog" (cart/bootlog.c, RTF_AFTERDOS, priority -125) is initialised by dos.library's boot process
before the startup-sequence; it starts the process "Boot log", which rewrites S:Boot.log every 2 s
while the log grows, until 10 s after the Workbench process exists (at most 180 s). No requester
while S: is not there (pr_WindowPtr -1). No script or file on the disk is needed. Ring overflow
keeps the last 32 KB. A RELEASE=1 build links without the ring (cart/link.ld BLOG_RING 0; the link stops if an
object names blog_buf): its crash entries and Diagnostics.txt say "Not recorded: RAM log (release build)", and
the 32 KB are fast RAM (memory.md "Memory layout").

## Network console (development builds)

A development build sends the RAM log as UDP broadcasts through a DaynaPORT (a BlueSCSI's Wi-Fi bridge:
net/bluescsi.ini.example; qemu: qemupatches/qemu-scsi-daynaport.patch), so the console text reaches another machine on
the network without a serial cable. cart/scsi.c netlog_tick, from the VIA1 tick:

- On when macscsi.device finds a DaynaPORT at the start (INQUIRY type 3, vendor "Dayna"; the first ID); the console
  says `[netlog] DaynaPORT at id <n>, MAC <mac>: the RAM log as UDP broadcasts to port 6810`. The cell D_NETLOG
  (cart/diag.h; HWProbe CART lists it) holds the switch (index 0: 1 on, 0 off; written through the diagnostic table)
  and the counters: the DaynaPORT's ID, frames sent, ticks that found the bus held, bytes lost, sends failed (8 in a
  row turn it off). A RELEASE=1 build has no RAM log and no network console. The serial link over Wi-Fi
  (serial-midi.md) uses the same DaynaPORT, in every build.
- Sent straight to the 53C96 from the tick (the DaynaPORT's WRITE(6) $0A, one Ethernet frame), as the crash capture
  writes its blocks, only while no request holds macscsi.device's semaphore; while one does, the text waits in the
  ring for a later tick. Whole lines, at most 1024 bytes a frame, one frame per 64 ticks (16 ms) unless 1024 bytes
  wait; a line without its end goes after 1 s. Text the ring writes over before it is sent (32 KB behind) is
  counted as lost and named in the next frame.
- Crash records: each crash report entry (cart/crash.c, "Machine reports") goes out once it is written to the disk,
  or found not writable: its entry number, the text of its Crash report.txt slot up to `== End ==` and the dump of
  its Crash report.bin slot, in pieces of 1 KB (about 11 KB an entry), before any text. A record that waits for the
  bus goes out when it is free; one written after 10 s with the bus still held goes out the same way (the request
  that holds it taken as dead); one written at the next start goes out in that start.
- The status overlay's counters (cart/vecs.c ovl_draw: lost ticks, renders and their time, trapped custom-chip
  writes, the floppy lamp, SCSI commands and their last ID) once a second, whether or not the overlay is shown. The
  console's own frames are not counted as SCSI commands there.
- Frame: Ethernet broadcast from the DaynaPORT's MAC; IPv4 from 169.254.x.y (x.y from the MAC's last two bytes)
  to 255.255.255.255; UDP port 6810 to 6810 with its checksum; then the record (big-endian longs): its kind, frame
  number from 0 (one count for all kinds), boot count, three longs of the kind and its data: `ALOG` the ring
  position of the first byte, ticks the bus was held, bytes lost, and the text; `ACRS` the crash record's number
  (from 1 at each start), the piece's offset and the record's length, and the piece; `ACNT` the ring position,
  ticks held, bytes lost, and 8 counters (cart/scsi.c, netlog.py).

Receiving: `python3 boot/netlog.py` on a computer on the same network (UDP port 6810) prints the text, `--out
<file>` stores it, and gaps are named on stderr: frame numbers missing (lost on the network) and bytes lost in
the ring; a frame number 0 or another boot count starts a new boot (a line `==== netlog: boot <n> ====` in the
file). `--report <file>` writes a JSON summary at the end (Ctrl-C). `--frames <host>:<port>` takes raw Ethernet
frames as qemu's `-netdev dgram` sends them and checks their headers and checksums. A
crash record received whole is printed as `reports.py --crash` prints its entry (the text, then the dump records
decoded); `--crash-dir <folder>` stores each as `crash-<n>-<number>.txt` (n: the n-th boot received) and its dump
as `.bin`; a record not received whole is named on stderr and in the report. `--counters` prints the counters on
stderr each second as the overlay's line (`Lost ticks 0  Render 50/s 102 us  Traps 194/s  DF- -  SCSI 1 (291
commands)`, rates between two records).
