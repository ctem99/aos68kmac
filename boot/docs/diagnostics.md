# Diagnostics: hardware probe, machine reports, fault report, Full Check, hardware test, status overlay, RAM log, events, network console

Index: ../README.md.

## Hardware probe

HWProbe (bench/hwprobe/): AmigaDOS command; reads, tests and measures the Mac hardware, the cartridge and AmigaOS from the Shell. The program's
own texts call the cartridge "Kickstart extension". Build and install:

    make hwprobe                                   # out/hwp/HWProbe
    python3 -I bench/hwprobe/install.py <hdf>      # C:HWProbe on a Workbench volume image

Form: `HWProbe <command> [arguments] [switches]`.

| Command | Output |
|---|---|
| Probe set | report S:Probe/<set>.txt, also shown in the Shell (`QUIET`: headings and failures only) |
| Probe set with `TO=<file>` | report in that file in place of S:Probe/<set>.txt, shown likewise; a missing drawer in its name is created, one level |
| Monitor command | Shell; with `TO=<file>` also in that file |

Ctrl-C ends a set.

Monitor:

| Command | Operation |
|---|---|
| `RB\|RW\|RL <addr> [count]` | Reads bytes, words or longs |
| `WB\|WW\|WL <addr> <value> WRITE` | Writes a byte, word or long and reads it back |
| `DUMP <addr> [length]` | Shows memory as hex and ASCII (256 bytes by default) |
| `REGS VIA1\|VIA2\|SCC\|ASC\|SWIM\|SCSI\|DAFB\|ALL` | Shows named registers |
| `CPU` | Shows CACR, TC, ITT0/1, DTT0/1, URP/SRP, VBR, MMUSR, the stack pointers and SR, decoded |
| `SCRIPT <file>` | Runs the commands of a file, one per line (`;` starts a comment line) |
| `WAITTASK <name> [SECS=n]` | Waits until a task of that name exists (FindTask, once a second; at most n seconds, 300): return code 0, or 5 and "Not found" |
| `ECHO <text>` | Shows the text, in development builds also on the cartridge's console (RTGINFO[8]) |
| `RECORDS` | Shows the program records held by the cartridge (diag.h D_RECORDS: the table C:LoadRecords built from ENV:Records), each in the form of a line of ENV:Records, with the lines read and not taken (S:Probe/Records.txt; bootmenu.md "Program records") |

| Subject | Data |
|---|---|
| Addresses and values | decimal, `$hex` or `0xhex` |
| Access | through an access-fault trap (tc_TrapCode); an address without a device: "Not read: $address (access fault)" |
| Registers listed and not read, as a read changes the chip | VIA T1C-L, T2C-L and SR (interrupt flags, ADB); the 53C96 FIFO and interrupt registers; the sound chip status `$804`; the SWIM data, mark, error and parameter registers |
| SCC read registers | through the WR0 pointer at IPL 7 |

Probe sets:

| Set | Contents | Changes |
|---|---|---|
| `FLOPPY` | SWIM mode at entry; IWM-to-ISM switch; SWIM or SWIM2; ISM registers; parameters (SWIM2: four, of which the chip keeps the high digits of late and early only; time 0 and time 1 shown and marked); clock of a SWIM2 (16 or 32 MHz, from the time of 21 bytes written with no drive enabled); the 16 status lines of both drives | controller mode, restored |
| `FLOPPY MOTOR [CYL=n] [HEAD=n] [MODE=n]` | also: motor on, tacho rate, SETMFM, recalibration, seek; 450 ms captures (two revolutions) of the track in ten read modes ("Captures" below; `MODE=n`: capture n only) | moves the drive; setup, parameter RAM and controller mode, restored; no write, no eject |
| `FLOPPY MOTOR TRACKS [MODE=n]` | the capture of `MODE=n` (1 by default) on cylinders 0-79, heads 0 and 1 | as above; Ctrl-C ends it |
| `SOUND` | sound chip registers, cartridge mixer state, `$804` bits per 1 ms while the FIFOs are fed with silence (all at once, 22254, 11127, 44509 bytes/s; cartridge mixer held), the four set-ups of the cartridge (tones of 440, 554, 659, 880 Hz) | tones; set-up 1 restored |
| `SERIAL [EXTLOOP]` | SCC read registers and baud rates, serial.device units, the MIDI clock at both ports ("MIDI clock" below), channel A internal loopback at 300-57600 baud (characters, errors, measured rate); `EXTLOOP`: the same through a loopback plug | channel A, only while serial.device unit 0 is closed; channel B (clock only), only with the debug console off and unit 1 closed; loader set-up restored |
| `TIMERS` | VIA1 T1 latch, VIA2 T2, the cartridge tick, timer.device E-clock, CIA TOD, DateStamp over 1 s of VIA1 T2; timer.device requests; clock chip against the system time | none |
| `ADB [SECS=n]` | Talk R3 of addresses 1-15 (handler IDs), then every Talk reply with data for n seconds (5 by default) | none |
| `SCSI [FILES] [WRITETEST=<drawer> WRITE] [SIZE=KB]` | The 53C96's clock as measured, the registers set by it. Per ID 0-6: INQUIRY (vendor-specific bytes), unit serial number, TEST UNIT READY, REQUEST SENSE in words, READ CAPACITY, MODE SENSE pages (geometry, caching, Apple page `$30`, BlueSCSI page `$31`). Rates: READ(10) at 512 bytes, 8 KB and 64 KB per command with errors and retries; CMD_READ. BlueSCSI Toolbox (after page `$31`): capabilities, device types, working drawer, debug flag, CD images | none; `FILES`: shared file count and list (the firmware creates its shared drawer when absent); `WRITETEST`: writes, reads back and deletes HWProbe.tmp in the drawer |
| `SCSI UNIT=id DEBUGLOG=0\|1 NEXTCD=n WRITE` | Toolbox debug flag (`$D6`) and next CD image (`$D8`) of that ID | BlueSCSI settings |
| `DAYNA [SCAN]` | DaynaPORT by INQUIRY (Dayna or AmigaNET, type 3). `$09`: MAC address and counters. `$1C`/04: current Wi-Fi network, BSSID, RSSI, channel. `$1C`/02, 03: scan state and results. `SCAN`: a new scan (`$1C`/01). SANA-II view through daynaport.device: device query, station address, global and type statistics, online state | `SCAN`: Wi-Fi scan; opening daynaport.device |
| `CACHE` | ALU loop, reads, writes and a copy timed on VIA1 T2: caches as found, data cache off, both off, the test buffer write-through and copyback | CACR and the buffer's page descriptors, restored |
| `CART` | handoff page; boot settings; INTENA/INTREQ/DMACON/ADKCON; custom register cells; both copper lists decoded; CIA cells; the cartridge's counters and state per part (blitter, renderer, MMU, CIAs, Paula, audio.device, serial.device, ADB, joystick layer, SCSI); the trapped custom-register writes by register and site (development builds); "Unexpected interrupts by level" (below); RAM chunks and reserved ranges; MMU translation ranges; the RAM log to S:Probe/RAMLog.txt | none |
| `RAMLOG` | the RAM log ring to S:Probe/RAMLog.txt | none |
| `SYSTEM` | exec (tasks with stack use, libraries, devices, resources, interrupt vectors and servers, memory), DOS list, screens, ChipRevBits0, display database, Picasso96 boards and modes | none |
| `TEST [SIZE=KB]` | blitter patterns against a reference (copy, descending copy, minterm, fills, five lines), copper COPER timing (native display only), CIA timers against VIA1 T2, audio.device tone, Paula DMA tone with its interrupt rate, channel A loopback, free fast RAM test, SCSI read verify (two reads, READ(10) against CMD_READ) | tones; COP2LC restored; serial as SERIAL |
| `SOFTWARE` | resident modules (address, version, priority, owner), trap and exception code of every task, the CPU vectors through the vector layer (CPU table and Amiga table, owner of each slot), memory lists with free-chunk sizes, the crash report log | none |
| `REPORTS` | the report table and the Macintosh profile, diagnostics and crash report files of the startup disk, copied into S:Probe (text with LF line ends) | none |
| `SNAPSHOT` | levels 1 and 2 as recorded on the startup disk, then SYSTEM, SOFTWARE, CART, CPU, REGS ALL, TIMERS, ADB, SCSI, DAYNA and FLOPPY (no motor); also written to Snapshot.txt on the HFS partition ("Machine reports") | Snapshot.txt on the startup disk |
| `FAULT` | the fault report for testers ("Fault report"): shown whole, a page at a time; after an answer written to S:Probe/Fault report.txt and to the HFS partition, with `TO=<file>` to that file only. Output to a file or NIL: written without an answer | none |
| `PROFILE [ALWAYS\|KEY] [WRITE]` | collection of the Macintosh profile by stage 2: at every Mac startup (`ALWAYS`) or with P held (`KEY`) | `WRITE`: the report table's flag |
| `VALIDATE [WRITE] [KEYS=n] [POWEROFF] [PENDING]` | the Full Check's AmigaOS part ("Full check"): one PASS / FAIL / CHECK line per item with the measured value and the expected range, into S:Probe/Validate.txt and slot 1 of Full check.txt; the Macintosh part appended as recorded | `WRITE`: the scratch area; `POWEROFF`: switches the Mac off |
| `SPEED [TICK] [WRITES] [RENDER] [MACCARD] [SCSI] [PAULA] [WORKBENCH] [VBR0] [FORMS] [BLITTER] [CPU] [MACMODE] [UNIT=id] [ICON=x,y] [WRITE] [FORCE]` | the costs of the cartridge's chip set emulation and of the Mac drivers, the write forms, the blitter, exceptions, flushes and VIA accesses ("Speed set"), into S:Probe/Speed.txt | screens and windows opened and closed; Paula level set per measurement and restored; caches off for some measurements and restored; the write forms' cells and page 0's vectors 252-255 written and restored; `WRITE`: SCSI writes to unit `UNIT=`; `FORCE`: the write forms without a run on a real 68040; VBR 0 last |
| `DAFB` | the DAFB and Swatch registers as found, decoded; the current line; the three Swatch interrupts (assertion, clear address, period); colour registers, page mode and the block write map on a saved VRAM area; VRAM timing with page mode off and on; the CLUT read, compared and written back without NOP ("DAFB set") | at IPL 7, each part put back: VRAM test area, colour registers, page mode, block write, interrupt mask, cursor and animation lines; CLUT rewritten with the values read, only when they are the palette in use |
| `DISPLAY50 [SECS=n]` | 50 Hz trial, on request only: 512 active lines at 50 Hz with the running line timing, into S:Probe/Display50.txt ("DAFB set"); not part of ALL | Swatch VHLINE, VSYNC, VFP, VFPEQ; put back at once when the frame period does not become 20 ms, else after n seconds (10) without Return; a timing confirmed with Return stays until the next restart |
| `PDMA [UNIT=id] [SIZE=KB] [WRITE]` | Subject: the blind transfers of macscsi.device against polled reads ("PDMA, EASC and NMI sets"). Drive: the startup disk, or `UNIT=`: a disk, CD-ROM or optical drive of 512, 1024 or 2048-byte blocks. Reads: SIZE KB (2048) in commands of 1-128 blocks over the whole drive, each polled, blind into a long-aligned buffer and into one at 2 mod 4, compared. Past the last block: READ(10), then TEST UNIT READY and a compared read. With `WRITE`: a WRITE(10) past the end; patterns written to the scratch area (long and word moves in turn, SIZE KB at least two passes), read back polled and blind, compared. Shown: KB/s and the longest command per kind | `WRITE`: the scratch area |
| `EASC` | Subject: the sound chip ("PDMA, EASC and NMI sets"). Registers: as found. Rate per time increment (as found, `$2000`, `$4000`, `$8000`, `$812F`, `$C000`, `$E000`, `$FFFF`): from FIFO B's refills and from the read pointer. Pan: six steps of a 440 Hz tone (1 s each, judged by ear). Record: at 11 and 22 kHz (A's write pointer, the status bits, 512 samples); with a tone on FIFO B | tones; at IPL 5 with the cartridge's mixer held; `$80A`, increments, scales and FIFO control put back |
| `NMI [SECS=n]` | the level 7 interrupt ("PDMA, EASC and NMI sets"): a counting handler in slot 31 of the Amiga table for a window of n seconds (15) for the interrupt button, then one for Command-Power: entries per window against the cartridge's count, bursts with the time the level was taken again; not part of ALL | slot 31 of the Amiga table during the windows, put back |
| `COHERENCY` | cache coherency ("Coherency and FPU sets"): in chip and in fast memory, code written as data through the data cache and run without a push, after CPUSHA BC, after CPUSHL DC only and after CINVL IC; CACR written by MOVEC while a line is dirty, read with the caches off, after CACR back and after a push; a 6-byte loop with a rewrite of its first instruction, at +0 and +4 of a half-line, with CACR 0 and with the data cache only | at IPL 7 for each case; CACR put back |
| `FPU` | the FPU instructions an MC68040 leaves to software ("Coherency and FPU sets"): twelve instructions against host-computed results with slot 11 of the Amiga table as found (68040.library) and its entries counted, then with the set's handler there, as without 68040.library (trapped or not, frame, stacked PC, FSAVE frame); FSAVE after FRESTORE of a null frame and after an FMOVE | slot 11 of the Amiga table under Disable, put back; the FPU registers kept |
| `ALL [FLOPPY]` | SYSTEM, CART, CPU, REGS ALL, TIMERS, SOUND, EASC, SERIAL, ADB, SCSI, PDMA, DAYNA, FLOPPY, CACHE, COHERENCY, FPU, DAFB, TEST in S:Probe/All.txt, then RAMLOG; `FLOPPY`: with floppy motor, seek and reads | as the sets |

`FLOPPY MOTOR`, captures. File: S:Probe/Track_<cyl>_<head>_<capture>.bin.

| Capture | Read | Setup or mode | Parameters |
|---|---|---|---|
| 1, 2, 3 | ISM MFM | setup `$28`, `$38`, `$20` | DD |
| 4 | ISM MFM | setup `$28` | HD |
| 5 | ISM MFM | setup `$28` | those at entry |
| 6 | ISM MFM, restarted after each sector | setup `$28` | DD |
| 7, 8, 9, 10 | IWM | mode `$1F`, `$17`, `$0F`, `$07` | |

SWIM2: captures 1, 2 and 6 only, with its own four parameters and setup bit 3 by its clock: `$28` with 32 MHz, `$20` with 16 MHz. Shown per capture:
bytes, mark bytes, `$A1` mark bytes, error register, first Amiga sector header with its header checksum or IBM ID.

`CART`, "Unexpected interrupts by level": interrupts per Mac level claimed by no source of the cartridge.

| Index | Counted |
|---|---|
| [0] | the spurious interrupt |
| [1], [6] | VIA1 without its shift register or timer 1 flag |
| [2], [3] | every one |
| [4] | the SCC without serial.device |
| [5] | the sound chip without a status bit |
| [7] | the level 7 autovector, passed on to the Amiga table |

Switches:

| Switch | Scope |
|---|---|
| `WRITE` | monitor writes, Toolbox settings, file write test, PROFILE; in VALIDATE, SPEED and PDMA as in the table above |
| `FORCE` | Toolbox commands without page `$31`; in SPEED the write forms |
| `TO=<file>`, `QUIET`, `UNIT=<id>`, `SIZE=<KB>`, `SECS=<n>`, `CYL=<n>`, `HEAD=<n>`, `MODE=<n>`, `TRACKS` | as in the tables above |
| `KEYS=<n>` | VALIDATE: length of the key window in seconds (10) |
| `POWEROFF` | VALIDATE: Mac switched off after the report |
| `PENDING` | VALIDATE: runs only when stage 2 ran the Macintosh part at this Mac startup (HWINFO[22] bit 2, cleared by the run); `C:HWProbe VALIDATE PENDING` is put into S:User-Startup by bench/hwprobe/install.py |

Source of the cartridge's state: its diagnostic table (cart/diag.h; address in RTGINFO[15]), which holds numbered cells only; the labels are in the
probe's string table. ADB requests go through the cartridge's one-shot request byte, the replies come from its transaction log (cart/adb.c), so
the probe does not drive the VIA1 shift register.

Reports hold numbers as read. Under qemu the floppy status lines, the SCC loopback rate, the cache timings and the sound chip status bits do not show
Quadra 800 behaviour.

### MIDI clock

Clock of a Mac MIDI interface: on the port's HSKi pin, connected to the CTS and TRxC inputs of the SCC. `HWProbe SERIAL` measures it by the method
of stage 2 at the Mac startup and of serial.device at an open (sccclk.h), one line per port. Form of the lines (figures: examples, no measurement):

    MIDI clock, modem port: 1002 kHz (1874 CTS changes in 4000 samples), class 1 MHz; setting 1 MHz
    MIDI clock, printer port: none (0 CTS changes in 4000 samples); setting None
    MIDI clock, modem port: rate not measurable (1874 CTS changes in 4000 samples); setting None

| Subject | Meaning |
|---|---|
| "none" | fewer than 100 CTS changes |
| "class" | MIDI Clock value within 10 % of the rate; None when there is none |
| "setting" | value used by serial.device |
| Class measured and another setting | a further line names Early Startup Control ▸ Serial Options ▸ MIDI Clock |
| "rate not measurable" | the input changes, no rate resulted |
| Port left out, with the reason | its serial.device unit is open; printer port also while it carries the debug console |
| qemu | the SCC has no such input: "none" at both ports |

### Speed set

`HWProbe SPEED` (bench/hwprobe/speed.c; method per part: its header).

| Subject | Data |
|---|---|
| Output | one line per value, `<item>: <value> <unit>` |
| Clock | VIA1 timer 2 and the cartridge's tick count |
| Parts | those named on the command line; none named: all, VBR 0 last (the Amiga vector table stays at page 0 afterwards) |
| Value | median of repeated measurements started at a vertical blank (five for most; speed.c header) |
| Workbench values | busy time, without the time the system waits for the vertical blank; waits for the drive included |
| Report text | kept in memory until the last measurement; no file write between measurements |
| Reference values | qemu only; the real machine is not measured |

Waits for the drive: macscsi.device polls the chip until the drive answers (cart/scsi.c esp_wait). In qemu a disk answers in the host's time, so these
waits follow the host's load: a drawer's first opening, 44 requests, took 62.7 ms with a disk that answers at once and 107 ms with 1 ms an answer. A
SPEED run in qemu therefore gives class Qemu of ../qemu.py `disk_ns=SPEED_DISK_NS` (the environment variable AOS_DISK_NS=30000): each read and write is
answered 30 us of the guest's clock after the request, independent of the host (../qemupatches/qemu-scsi-disk-guest-time.patch). Only runs with the
same setting are compared. Of runs without it the smallest of several is used, as the waits only add.

TICK: cost and share of the tick; the cost also with both caches off.

WRITES:

| Value | Method |
|---|---|
| One trapped custom-register write, one trapped CIA write | |
| "<write>, PFLUSHA in every path" | the same with the cartridge's "flush all" cell set (diag.h D_FLUSH_ALL): descriptor changes of the trap paths flushed with PFLUSHA instead of PFLUSH (An) of the page; likewise for the VBR 0 reads |
| BLTAFWM write through the cells' writable alias $DFE000 | no trap; timed at IPL 7 |
| BLTAFWM and INTREQ write as Line-A sites | the loops' writes made sites through diag.h D_FN_ALINE for the measurement (cartridge.md "Line-A sites") |

BLITTER: CPU time per word of an emulated blit: A to D copy; A, B and C to D cookie-cut; D-only fill.

CPU, at IPL 7: an A-line exception with RTE through a private vector table; PFLUSHA and PFLUSH (An), each with the table walk after it; CPUSHA BC with
clean caches and after 4 KB written; a VIA1 register read and write.

RENDER, per display mode:

| Value | Method |
|---|---|
| Unchanged frame | with its copper run and signatures, its rolling band and the band's rows (0 while the renderer reads the M bits) |
| Parts of the unchanged frame, without the interrupts nested in it (cart/diag.h D_RND_PART) | the registers and copper run; the signatures and frame scan; the frame setup; the line loop; after the lines; the VIA ticks nested in the renders. The line "parts: <sum> of <render> us per render" is no value. An idle frame (cartridge.md "Idle frames") has no frame setup and no line loop: its time after the signatures is in "after the lines" |
| Parts of the line loop | only in a build of `make RNDLAPS=1` (diag.h D_RND_LPARTS): each with its laps per render and the laps' cost in it, about 1.8 us a lap in qemu. Unchanged frames go through their lines there: the cartridge's idle frames are off for them (bit 3 of D_RND_BAND). Order: `make RNDLAPS=1`, HWProbe SPEED, `make` again |
| Full frame, redrawn row | "Whole frames" below |
| Scrolling frame | bitmap 64 pixels wider and 32 lines taller than the display, so that the stop of its display window lies past $1FF; ScrollVPort by a line and by a pixel each step; the first also with every frame drawn whole (bits 1 and 4 of D_RND_BAND) |

Scrolling frame. Each step waits, frame by frame and 12 at most, until its own frame is drawn (the rows drawn or the reused renders have risen). The
value is the renderer's clock for each drawn frame, the median of three groups of eight steps. Beside it stand the frames drawn in that group's eight
steps: 8 is right; more: a frame drawn once too often; fewer: a step whose frame did not come. Further lines: the three groups with their counts, the
drawn frames reused, the rows moved, and the rows of a reused frame unlike a full redraw.

RENDER, on the lores screen only:

| Value | Method |
|---|---|
| Unchanged and full frame, both caches off | |
| Unchanged frame with the rolling band | the cartridge's rolling band cell set, diag.h D_RND_BAND |
| Full frame without MOVE16 | the cartridge's MOVE16 cell set, diag.h D_MOVE16: rows copied and filled by longs instead of MOVE16 lines, for comparison |
| M-bit scan of its five planes | through the cartridge's collector: with no page written since the last scan, and with every page written before it |
| Frames until a change drawn into a bitplane by the CPU shows on the Mac screen | again with the rolling band cell set |
| CPU share lost while 32 of its lines change each frame | the tick part's counting loop under Disable(), the VIA1 tick and the renderer, over 6 frames against the loop at IPL 7; with Display Updates every frame and every second frame (diag.h D_RENDER_DIV set for the measurement) |

RENDER, further screens, in this order:

| Screen | Values and method |
|---|---|
| Lores with a copper gradient | a graphics.library user copper list: colour 0 every second line to one of 128 colours, colour 1 every fourth line to one of 64; the renderer's frame CLUT in the 8-bit mode. Unchanged frame and parts, redrawn row, full frame |
| c2p frames: lores 256 colours, drawn each frame by a merge chunky-to-planar routine of the probe | the renderer's time per whole frame and the routine's call, with the cartridge's c2p shortcut (diag.h D_FN_C2P; docs/cartridge.md "c2p shortcut") and without. Line "c2p shortcut, Macintosh screen": rows of the Mac screen equal to those given by the program's own c2p for the same pictures, the planes holding a third picture meanwhile |
| Programmed beam of the size of Multiscan's 640 x 480 | 2 hires planes on a 525-line beam set by the probe, BPLCON2 changed each frame: a full frame, with the renderer's lines past 311 |

MACMODE: the modes of the Mac screen's size added by the monitor driver MacChipset (cartridge.md "The Mac display's own monitor driver"; without it "Not
measured"), 256 colours and HAM8: unchanged frame, redrawn row, full frame. Counted by the renders, not by whole frames, as one can take several frames
of the beam.

Further parts:

| Part | Values and method |
|---|---|
| MACCARD | Mac.card fill and copy (both again with D_MOVE16 set), scroll, planar blit, text, pixel |
| SCSI | macscsi.device CMD_READ and CMD_WRITE of 64 KB; CMD_READ of 512 bytes: 40 rounds of 32 commands, the value their median, the slowest and the fastest round beside it (in qemu the value follows the host's load) |
| PAULA | the Paula mixer per level |
| WORKBENCH | a window drag; 64 pointer moves; a drawer opening (`ICON=x,y`: the volume icon), the first and the later ones |
| WORKBENCH, custom-register writes | trapped writes per second on the idle Workbench and in a window drag |
| WORKBENCH, CIA writes | trapped writes per second (diag.h D_CIAFAULTS), the same cases and the whole Workbench part; "CIA write time": their time in ns per ms at the cost of the CIA-A DDRB write |
| WORKBENCH, CIA writes, development build | from its table (diag.h D_CIA_TRAPS, cart/chip.c cia_note; recorded while HWProbe sets the table's cell "on" for the part): the part's CIA writes by register, and its sites from one write in 7 with the five words at the PC (lines that are no values). A Kickstart site with a tenth of the samples or more is also a value: "CIA writes per second from Kickstart +$<offset>, Workbench part" |
| FORMS | one byte, word, long, long at an odd address and MOVEM.L write into the custom page ($DFF040-$DFF04F) and into page 0 (vectors 252-255), each "right" or "wrong" against the bytes expected, with the cartridge's fault count |
| FORMS with `FORCE` | also a long across the custom page's start, MOVE16 and TAS, completed by cart/chip.c acc_fault_c from a 68040's write-back slots. No run on a real 68040; until then `HWProbe SPEED FORMS FORCE` runs them alone, so that a hang loses no other value |
| VBR0 | CIA-A PRA and VHPOSR reads on VBR 0; VHPOSR reads on the cartridge's table (also trapped there); a raster wait (VHPOSR's line byte read until it changes, 312 times) on VBR 0 and on the cartridge's table: its reads per line, and the lines per frame that it did not see, which a wait for one exact line misses |

Section "Trapped custom-register writes", last in the report of a development build (cart/chip.c trap_note): the writes since the cartridge's start per
register; the most frequent writing sites from one write in 7 (PC, samples, form, register, the five words at the PC when the report is written).

| Machine | PC of a site |
|---|---|
| qemu | that of the writing instruction (its 68040 restarts the instruction) |
| Real 68040, write completed from the frame's write-backs | mark "+write-back"; that of the instruction executing when the fault was detected, a later one (M68040 UM 8.2.1, 8.4.6) |

Whole frames (speed.c "whole frames"). The lines "full frame", with its variants caches off and MOVE16 off, "redrawn row", "c2p frame" and "c2p frame,
shortcut" count only renders that drew the picture whole. A step (MoveScreen by one line; one buffer converted) is followed by a whole render, on an
interlaced screen by one or two, by renders of 21 to 94 rows (on qemu's 640 x 480 screen) and by renders that draw nothing; the numbers of the last two
change from start to start. Each step polls the render counters until a render has drawn at least 7/8 of the most rows drawn by one render in the two
steps before the first, 12 frames at most. The interrupts nested in a render are part of its time.

| Subject | Data |
|---|---|
| Full frame | median of 24 steps, us per drawn frame; beside it the number of steps that gave a frame (24 is right) |
| Redrawn row | median of the whole frames' time above an unchanged frame's, divided by their rows |
| Spread | four starts at three different phases, one of them with 6 KB more in the cartridge: all within 0.5 % (2026-12-26, qemu 11.1.2 -icount shift=5,sleep=off) |
| Values from before 2026-12-26 | not comparable: means over all renders, us per render, mostly about half of the present ones, changing with the number of short renders counted |
| Hires interlace 16 colours, full frame | before: 48.9 to 61.4 ms per render from start to start and build to build; now 93.4 ms per drawn frame |
| Hires interlace 16 colours, redrawn row | before 199.0 us, now 193.9 us |

### The card for a run on the real Mac

    python3 -I bench/hwprobe/quadra1.py --hdf <Workbench volume> --out <folder>

| Output, for the Quadra 800 | Contents |
|---|---|
| Single image | the volume, Picasso96, C:HWProbe, the scripts of bench/hwprobe/quadra1/ |
| CD image | data for `PDMA UNIT=3` |
| Sheet of steps | quadra1/sheet.md |

| Command on the Workbench | Function |
|---|---|
| `Execute S:Quadra1` | every measurement that needs no operator, one after the other; reports in S:Probe. S:Probe/Progress.txt gets a line before and after each: after a hang and a restart the same command continues behind the measurement that hung |
| `Execute S:Q <name> <command>` | the same for one command, `HWProbe NMI` for the interrupt button included |
| `Execute S:CD32`, after a start with Chip Set CD32 | C:akitest (bench/akitest.c) on the data CD. Its lines go to the debug console only; the script takes them from the RAM log (`HWProbe RAMLOG`) into S:Probe/Akiko.txt |

Reports are written in RAM and copied afterwards: a hang with a file open on the volume can leave it with a bad block that stops the validator, and with
it every later write.

### DAFB set

`HWProbe DAFB` (bench/hwprobe/dafb.c): DAFB and Swatch behaviour of the real Quadra; in qemu a check of the function only. Sources: Apple's DAFB II
specification 343S0128-A (bitsavers DAFBII_ACDC.pdf, "[DAFB2]"); HardwarePrivateEqu.a, DAFBDriver.a and DepVideoEqu.a of System 7.1.

Report:

- Mac ROM checksum; video RAM size (RTGINFO[10] or HWINFO[43]); frame buffer (RTGINFO).
- DAFB registers +$00-$2C and Swatch registers +$100-$16C as found: bits 11-0 and the long as read. The clear addresses +$10C, +$110, +$114 are not
  read, as an access clears.
- Video base against the frame buffer base.
- Configuration register, decoded ([DAFB2] 6.6.1): bit 0 word interleave, 1 row interleave, 2 interlace, 3 convolution, 4 video refresh, 7-5 refresh
  cycles minus 1, 8-11 the added clocks of CAS width, RAS width, RAS precharge and page mode writes.
- Vertical registers as a field ([DAFB2] 6.6.2.3): half-lines from a zero point inside sync; VBPEQ < VBP < VAL < VFP < VFPEQ < VSYNC < VHLINE.
- Current line (+$16C), read for 25 ms: range, changes, lines a second.
- Swatch interrupts by bit ([DAFB2] 6.6.2.1):

  | Bit | Interrupt | Cleared by an access to |
  |---|---|---|
  | 0 | VBL | +$114 |
  | 1 | animation line | +$110 |
  | 2 | cursor line | +$10C |

  First the status 25 ms after a clear with every bit masked. Then per bit, with the cursor line at VAL / 2 + 100 and the animation line at VAL / 2 +
  200: the time to the first assertion and the current line at that moment, the clear address that clears it, the period to the next assertion. Mask and
  lines are put back. The slot interrupt of the Mac OS driver is the cursor line interrupt (DAFBDriver.a: CrsrLine = VFP / 2 + 1, mask `$4`, cleared
  through +$10C); qemu models that bit (a 16.6258 ms timer). The DAFB's interrupt reaches no CPU level here (VIA2's IER is cleared), so every test polls
  the status.
- Colour registers (+$30-$3C): written, read back, put back.
- Page mode enable: written to the other value and read back, unless word interleave is on (DAFBDriver.a keeps page mode off then).
- Block write map: 32 longs, one data bit set each, written to 16-byte blocks of `$A5` with block write enabled; also the bytes changed by a MOVE16 line of
  enable masks. Results:

  | Result | Meaning |
  |---|---|
  | "as the specification" | data bit 8n+m, m 0-3, writes colour register byte n into byte n of longword m ([DAFB2] 6.5.5) |
  | "none" | plain writes |
  | the changed bytes per bit | every other case |

- VRAM timing on the 8 KB test area (the end of the video RAM, else below the picture), page mode off and on: long writes and reads in sequence; long
  writes each in another 1 KB row (a page miss each, [DAFB2] 6.5.4); MOVE16 lines RAM to VRAM and VRAM to RAM; with block write the 16-byte block writes
  and MOVE16 lines of them. Units: ns per access, MB/s. Clocks of the DAFB II: [DAFB2] Table 12.
- CLUT (AC842, index +$200, data +$213): read twice from index 0; compared with a linear ramp and with the colours of the front RTG screen (GetRGB32).
  When the read is the palette in use: written back as read, without NOP between the bytes, as Mac.card writes it, and read again; on a difference once
  more with a NOP.

Writes to VRAM or to a DAFB register: at IPL 7, below 60 ms a span, the state found put back. Mac.card has one mode, the depth of Display Mode (Hardware
Options): the palette and video base of every depth need one run per depth.

`HWProbe DISPLAY50 [SECS=n]`:

1. Vertical registers read (a consistent, non-interlaced field); frame period measured (bit 0, else bit 2).
2. VHLINE set to the even value nearest VHLINE x 20 ms / period, VFP to VAL + 1024 (512 lines), VFPEQ and VSYNC at their distances.
3. Period measured again. Not 20 ms within 2 %: the registers are put back at once.
4. Else Return is asked for in the Shell within n seconds (10); without it the registers are put back.

VHLINE of the 50 Hz timing at VGA's 31.47 kHz line rate: 1258-1260. qemu takes no Swatch timing: the registers are put back at once.

### PDMA, EASC and NMI sets

`HWProbe PDMA`, `HWProbe EASC`, `HWProbe NMI` (bench/hwprobe/pdma.c, easc.c, nmi.c): pseudo-DMA port, EASC and level 7 interrupt of the real Quadra; in
qemu a check of the function only.

PDMA. Transfer of macscsi.device (cart/scsi.c blind_cdb, esp_blind):

| Request | Transfer |
|---|---|
| READ or WRITE whose `scsi_Length` is exactly the blocks named | blind, through the pseudo-DMA port: long moves for a long-aligned buffer, word moves otherwise |
| Any other HD_SCSICMD | polled, a byte per Transfer Information command |

A READ(10) with `scsi_Length` 2 bytes longer thus reads the same blocks without the port. The set compares the two blind reads with the polled one over
SIZE KB spread across the drive, writes patterns to the scratch area with `WRITE` (the only blocks written by a HWProbe write test), and sends commands
past the last block, which the target ends before the data phase. Its last line counts the bus errors in the port loops during the set that were resumed
by the fix-up table (diag.h D_FIX_TEA; cart.S fix_tab, chip.c fix_fault): a target pausing inside a 512-byte block longer than the port waits.

BlueSCSI, firmware v2026.08.17: no end of a data phase inside a 512-byte block can be produced.

| Subject | Data |
|---|---|
| Data | sent in whole sectors (src/BlueSCSI_disk.cpp diskDataIn_callback: "Macintosh SCSI driver can get confused if pauses occur in middle of a sector") |
| READ past the end | rejected before the data phase |
| End of a READ inside its data phase | only on an SD card read failure, at a multiple of 32 KB (start_dataInTransfer, half of its 64 KB buffer) |
| `[SCSI] DataPhaseDelay` (microseconds, at most 65535) | delays the start of every data phase |
| `PhaseChangeDelay` | delays every phase change (lib/BlueSCSI_platform_RP2MCU/scsiPhy.cpp) |
| Effect of both delays | a slow target at block boundaries, shown by the per-command times |

| Measurement in qemu | Result |
|---|---|
| Blind, long moves | 5.2-6.1 MB/s |
| Blind, word moves | 3.3-3.6 MB/s |
| Polled | 0.31 MB/s |
| Comparison | no byte different |
| READ(10) past the end | status 2, sense key 5, ASC `$21` |
| Bus errors | none, except with the stalls of qemupatches/qemu-esp-pdma-stall.patch (test pdmafault) |

EASC. Registers: the [EASC] memory map (bitsavers mess/Enhanced_Apple_Sound_Chip_EASC.html), NetBSD ascreg.h. Order of the writes and values as found:
Apple's FinishBatmanInit (System 7.1 SndPrimitives.a lines 704-735: scale A `$7F`/`$00`, B `$00`/`$7F`, interrupt control 1 = masked, `$80A` = 2, FIFO
control 0 then `$80` around the increment `$812F`). Each step runs at IPL 5 under Forbid with the cartridge's mixer held and puts back what it found.

| Step | Method |
|---|---|
| Rate | FIFO B refilled by 256 bytes whenever `$804` bit 2 shows it less than half full. Bytes a second between the first and the last refill; the read pointer's movement; 44100 x increment / 65536, an inference not confirmed (whether `$FFFF` takes a 44.1 kHz feed) |
| Pan | six steps of 1 s: a tone on FIFO A with A's scales left only, right only, both full, both `$40`; then on FIFO B left only and right only. The side heard at each step is noted by the operator |
| Record (`$80A` bit 0, bit 1 = 22 kHz) | A's write pointer over the first 40 ms after a clear (1024 samples last 46 ms at 22 kHz); the status bits per 1 ms; 512 bytes read from FIFO A (minimum, maximum, mean, distinct values) |
| Record with a tone | record at 22 kHz with a tone on FIFO B; both rates shown: A's write pointer and FIFO B's refills (easc.c easc_record) |
| Version `$BB` | also the byte at `$1000` (NetBSD's record address there) |

qemu: 22257 bytes a second whatever the increment (single steps vary with the host audio timer); the `+$F00` registers kept as written, the pointers do
not move ("did not move"); no record path.

NMI. The set reads the Amiga table's address from the cartridge (diag.h D_VBR_AMIGA: address 0, or the table to which a program moved VBR, for example
68040.library). It puts a handler into slot 31 (level 7 autovector) and the previous value back at the end. The handler counts its entries and adds the
VIA1 timer 2 time between entries that followed each other without a pass of the main loop.

| Subject | Data |
|---|---|
| Window 1 | interrupt button, n seconds (15) |
| Window 2 | Command-Power, n seconds (15) |
| Per window | entries; the cartridge's level 7 count (CART "Unexpected interrupts by level" [7]); bursts (entries less than 50 ms apart) |
| Level held | a burst whose length is the time held: the M68040 takes level 7 on each transition to 7 and again whenever the mask drops from 7 while the request stays at 7 (M68040 UM 8.2.9) |
| Pulse | one entry |
| During a burst | the E-clock and the cartridge's tick stand still |
| qemu, monitor command `nmi` | level held for 100 ms of qemu's clock; the burst of entries delays its release (about 6-8 s of timer 2 and 45000 entries in the test) |

## Machine reports

Records of the connected Mac in files on the HFS partition of the startup disk, readable from Mac OS and from the host without AmigaOS. Hardware faults,
software faults and parts for the build are traced on a machine that does not reach AmigaOS as well as under it.

| Level | Written by | When | Files on the HFS partition |
|---|---|---|---|
| 1: Macintosh profile | stage 2 under the Mac ROM (s2prof.c), through the ROM File Manager | P held at the Mac startup or during the 3 s countdown; every Mac startup when the report table's flag is set | Mac profile.txt, Mac profile.bin |
| 2: crash capture | cartridge (cart/crash.c), block writes straight to the 53C96 | events of the table "Crash capture, events" below | Crash report.txt, Crash report.bin |
| 2: diagnostic run | the Early Startup Control's module (cart/diagrun.c), before DOS | Early Startup Control ▸ Hardware Diagnostic... | Diagnostics.txt, Diagnostics.bin |
| 3: snapshot | HWProbe under AmigaOS | `HWProbe SNAPSHOT` | Snapshot.txt (and S:Probe/Snapshot.txt) |
| Full check, Macintosh part | the hardware test program (hwtest/check.c) under the Mac ROM | F held at the Mac startup; Early Startup Control ▸ Full Check... | Full check.txt, slot 0 |
| Full check, AmigaOS part | HWProbe under AmigaOS | `HWProbe VALIDATE` | Full check.txt, slot 1 (and S:Probe/Validate.txt) |
| hardware test | the hardware test program (hwtest/), without AmigaOS | D held at the Mac startup | Hardware test.txt |

Crash capture, events:

| Event | Extent |
|---|---|
| Exception | every one that ends a program or the system |
| Alert() | every dead-end one |
| Access fault given up by the cartridge's fault-loop guard (cart/chip.c acc_fault_c) | the same fault 16 times in a row without its instruction completing; recorded whatever handles it, with a "Fault loop" line |
| Interrupt stack overflow found by the VIA1 tick (cart/vbr.c istack_check) | the canary at the bottom of the cartridge's interrupt stack written over; an "Interrupt stack overflow" event without registers, once per 2 s |

Files: nine, and the fault report ("Fault report" below), contiguous, of fixed length, reserved by mkimage.py. Their table is in the block before the boot
settings block (report.h):

| Field | Contents |
|---|---|
| Magic, version | `RPTT`, 3 |
| Flags | bit 0: Macintosh profile at every startup; bit 1: Full Check at the next startup |
| Scratch area | 1024 blocks of the AOS31_Payload partition, written only by the write tests of VALIDATE WRITE and the hardware test |
| Lengths | of the header and of an entry, in bytes |
| Per file | first block, block count, slots, kind, name |
| Fault report, from version 3 | first block, block count; no entry of its own, as the block has room for nine |
| Build, from version 3 | 64 bits of the SHA-256 sum of the compiled parts (mkimage.py build_sum); the same with every Kickstart. The build prints it with the image |
| Payload, from version 3 | first block |

No writer changes a file's length, so its blocks stay where the table says, and the cartridge and HWProbe write them by block.

| Kind of file | Form |
|---|---|
| Text file | Mac text (CR line ends, type TEXT, creator ttxt), padded with spaces; first line: the level; sections start with `== Name ==` |
| .bin file | 16-byte header (`MPRF`, `CRSD` or `DIAG`, version 2, bytes used, the header's length), then records: tag (4 bytes), length (4 bytes), data padded to a long; `END ` ends |

Later versions of these formats (report.h; the settings block likewise, bootcfg.h) keep every field where it is and add only at the end of a header or an
entry (or a record with a new tag), stated in the lengths. The readers (the cartridge, stage 2, the hardware test, HWProbe, reports.py)
take any later version, read the fields they know and skip the rest by the lengths. The table of version 1 (images built before version 2: entries of 48
bytes from byte 32) is read by reports.py only; the other readers take it as no table, and the image is to be built again.

Level 1, Macintosh profile. Boot blocks run before the file system is set up (the ROM reads them through the driver). Stage 2 therefore calls InitFS and
MountVol as the System's boot blocks do (Boot1.a), writes the two files and unmounts the volume again.

| Section | Contents |
|---|---|
| Machine | Gestalt machine type, processor, FPU, MMU, RAM, Mac clock, the key or the flag that started it |
| Gestalt | 36 selectors, "selector not defined" where the ROM has none |
| ROM | base, version, size, stored and calculated checksum |
| Low memory | |
| Slots | sInfo record and declaration ROM format header of slots 0 and 9-14 |
| sResources | every sResource, disabled ones included: type, name, driver, hwDevId, flags, minor and major base |
| Video modes | each mode of each video sResource |
| PRAM | 256 bytes |
| ADB devices | the ADB Manager's table |
| SCSI bus | INQUIRY, TEST UNIT READY, READ CAPACITY per ID |

Records: `GEST`, `ROMH` (ROM header), `ROMC`, `LOWM` ($0000-$1FFF), `SINF`, `FHDR`, `SRSC`, `VPB `, `PRAM`, `ADB `, `INQ `. Setting:
`HWProbe PROFILE ALWAYS WRITE` (or `KEY`), or `mkimage.py --profile-always`.

Level 2, crash capture.

| Event | Recorded |
|---|---|
| Exception that reaches exec's handler | when the task's trap code ends the task (exec's default, a dead-end alert, or dos.library's "Software Failure" requester, both in the ROM), or the CPU was in supervisor mode |
| Exception with a program's own trap handler | not recorded, as the handler may resume |
| Exception of one of the cartridge's own handlers | always (cartridge.md "Interrupt stack") |
| Alert() through its vector | when it is a dead end, unless it follows a recorded exception of the same vector within 2 s |
| Write into protected memory, dropped (memory.md "Protected pages") | once for each place, an instruction; 32 places a start; no crash: the program goes on |

| Section of an entry | Contents |
|---|---|
| Event | vector or alert number, SR, PC, frame format, access address and SSW |
| Task | name, CLI command, state, stack, trap code, nesting |
| Registers | |
| Segment | program and hunk with offset, a Kickstart module by RomTag, the cartridge, or the nearest library |
| Code | |
| Stack | 256 bytes from the stack pointer; "points nowhere" where it is no address in RAM: every address taken from the registers is checked against the RAM before it is read |
| Machine | VBR, CACR, TC, the Amiga table's handler |
| Places | the PC, the access address, the registers and the addresses on the stack (4 KB from the stack pointer, 40 at most) as places: an offset in the cartridge ("port"), Kickstart, a segment of the program (by its number and size), the task's stack or structure; a chip register; a number below 4096 either side of 0. Any other value: "RAM" or "no RAM", with "odd address" |
| RAM log | tail; development builds |
| Events | the last 48 ("Events" below); RELEASE=1 builds |

Records: `HEAD`, `FRAM`, `TASK`, `REGS`, `CODE` (PC ± 256), `STAK` (4 KB), `BLOG` or `EVNT` (the whole ring: per event a long with the time in 1/50 s << 8 and
the number, and the value). An entry goes into the next of 8 slots; entry numbers count up, the
oldest slot is reused.

Dropped writes share one entry for each start. Sections: Event, Writes. For each place: seconds since the start, first address, size, PC, SR, segment, the PC as
a place (its segment by number and size), task and command. On a 68040 the PC can be that of an instruction behind the write. Record: `HEAD` (event 4: address, PC, SR and task of the first). The entry is written 2 s after the last new place, not during
a takeover, and again with each later one; a crash takes its place in RAM.

| State of macscsi.device's semaphore | Writing of the entry |
|---|---|
| Held by no request | at once |
| Held | the record waits in RAM outside the image (link.ld crash_buf, kept by ColdReboot and by the reset of a dead-end alert). The VIA1 tick writes it when the bus is free, after 10 s by force (the holder is taken as dead); else it is written at the next start. The entry says which |

Level 2, diagnostic run. Early Startup Control ▸ Hardware Diagnostic..., without DOS, from the menu's module (cart/diagrun.c is built into it,
docs/bootmenu.md; it reads the cartridge's cells through the call table).

| Part | Contents |
|---|---|
| Hand-off | HWINFO |
| CPU and MMU registers | |
| Macintosh chips | SCC RR0, VIA1/VIA2 registers and timer 2, sound chip version |
| Memory list | free chunks by size |
| RAM test | the largest free fast RAM block, up to 8 MB: address in address, $AAAAAAAA, $55555555, caches pushed in between |
| Timer | VIA1 ticks per second |
| ADB | shift register interrupts |
| SCSI bus | |
| Resident modules | |
| Diagnostic table | every cell of cart/diag.h by id |
| Crash report entries | |
| RAM log | |
| Summary | |

Shown on the page: each part as Working, Defective or Not Present; the report as Saved or Not Saved. Records: `HWIN`, `RTGI`, `CPU `, `VIA1`, `VIA2`,
`MEML`, `RAMT`, `TIME`, `INQ `, `RESM`, `DXCE`, `BLOG` (the whole ring).

Level 3, HWProbe: `SOFTWARE`, `REPORTS`, `SNAPSHOT`, `PROFILE`, `FAULT` ("Hardware probe" above).

Reading of the files:

    python3 -I reports.py <image>                          # the table
    python3 -I reports.py <image> --show "Mac profile.txt"  # a text file (LF line ends)
    python3 -I reports.py <image> --crash                  # crash entries, oldest first, records decoded
    python3 -I reports.py <image> --dump "Diagnostics.bin" # the records of a .bin file
    python3 -I reports.py <image> --extract <dir>          # every file
    python3 -I reports.py <image> --summary                # the Full Check and hardware test items as a table
    python3 -I reports.py <image> --probe <dir>            # S:Probe of the AmigaOS partition (HWProbe's reports)

| Subject | Data |
|---|---|
| `<image>` | out/HD00_512.hda after a qemu run, or the BlueSCSI image file (HD00_512.hda) from the SD card |
| `--probe` | the AOS31_FFS partition of a single image (`make single`) or an AmigaOS volume image (.hdf), through xdftool (env XDFTOOL); no report table needed |
| hfsutils | `dd if=<image> of=hfs.img bs=512 skip=96 count=49152`, `hmount hfs.img`, `hcopy -t ":Mac profile.txt" -` |
| Mac | the files on the HFS volume of the startup disk |

Floppy research.

| Subject | Data |
|---|---|
| AmigaDOS track | MFM at 250 kbit/s on a drive turning at 300 rpm: 6250 MFM words per revolution, 11 sectors of 544 words |
| Start of a sector | sync `$4489 $4489`: the IBM MFM address mark `$A1` with a missing clock bit |
| SuperDrive in MFM mode | 300 rpm; the ISM reads and flags this mark (SWIM Chip User's Reference) |
| Start of a read by the ISM | after 64 minimum cells followed by a mark |
| Minimum cells before an Amiga sync | 16 in a sector, more in the track gap |
| IWM read path | returns groups of 8 cells from a 1 cell and drops the zero cells between them |

| Captures of `FLOPPY MOTOR` | Result shown |
|---|---|
| 1-3 | whether a read started before the gap keeps byte frame through the following sectors |
| 6 | whether the short sector preamble resynchronises the read |
| 7-10 (IWM) | the VIA1 T2 time of each byte |

`python3 -I bench/hwprobe/mfmscan.py [--adf FILE] [--out FILE] FILE...`: Amiga and IBM sectors decoded from the capture files and from raw MFM bit
streams. qemu's SWIM has register sets only: every capture is empty.

Under qemu the Macintosh profile, the crash capture, the diagnostic run, the snapshot, both Full Check parts and the hardware test run as on the Mac (tests
profile, crash, diag, snapshot, fullcheck, validate, hwtest). The VIA1 tick runs slower than 3917 Hz there. Further differences: "Hardware probe" (last
paragraph before "MIDI clock") and "Hardware test" (qemu).

## Fault report

One text file for publication with the description of a fault: no names, serial numbers, network addresses, parameter RAM or memory contents. Made from the
reports on the startup disk, which stay as they are.

| Way | Maker | Shown | Written to |
|---|---|---|---|
| `HWProbe FAULT` | reportfile.c in bench/hwprobe/snap.c cmd_fault | in the Shell, a page at a time | S:Probe/Fault report.txt; Fault report.txt on the HFS partition |
| Early Startup Control ▸ Hardware Diagnostic... ▸ Fault Report... | reportfile.c in the menu's module (cart/diagrun.c fault_make, fault_save) | in a list | Fault report.txt on the HFS partition, by Save |
| `wrapper.py report <disk or image>` | reportfile.py | on the standard output | the file of `--to` |

| Subject | Data |
|---|---|
| List of what may be in the file | reportfile.txt. reportfile.py reads it, and writes it as tables for reportfile.c (out/reportfile.inc) |
| Rule | a line of an original report is in the file when a form of the list matches the whole line. A line or field that is new in a report is left out until the list has a form for it; "Lines left out" counts them per source |
| Same disk | same file by the three ways, byte for byte; on the HFS partition with CR line ends, padded with spaces |
| Size | at most 131,072 bytes; "Not written: rest of the report (file full)" where it ends earlier |
| Two reports of one Macintosh | no mark that joins them |

Sources, and what is left out of each:

| Source | In the file | Left out |
|---|---|---|
| Report table, payload | sum of the build, Kickstart version, size and checksum | |
| Boot settings block | the longs of the settings, as numbers | the Wi-Fi link's peer; the file picker's record; profiles and drives records |
| Mac profile.txt | machine, Gestalt, ROM, low memory, slots, sResources by number, video modes, ADB devices, SCSI devices | parameter RAM, clock, keys, names of sResources, sums of declaration ROMs (that of an Ethernet card holds its address) |
| Diagnostics.txt | hand-off page, CPU, chips, memory, RAM test, timer, ADB, SCSI, resident modules, cells of the diagnostic table by number, summary | RAM log; the peer in the hand-off page; cells with keys, serial data or network numbers |
| Full check.txt, Hardware test.txt | items with their status and measured value, memory banks, video modes | expected values; the Ethernet address; the Wi-Fi network; parameter RAM's marks and sum; sums of declaration ROMs |
| Crash report.txt | event, nesting, segment by number and offset, machine, places, events; dropped writes into protected memory. An address as a number only in page 0, the custom chips, the cartridge and Kickstart | registers, code and stack as numbers; RAM log |
| Snapshot.txt | exec, tasks by state and stack use, libraries, devices and resources by version, memory, counters of the cartridge, read rates | everything else |
| S:Probe, S:Boot.log, the .bin files | nothing | everything |

Names in the file come from the list alone: tasks, libraries, devices and drive makers. Any other name is "other" or "-".

## Full check

Every check that needs the real machine, in one run. Read-only unless a switch says otherwise. Item line: PASS, FAIL or CHECK (to be judged by the user,
or not measurable here), the measured value, the expected range. Report: Full check.txt on the HFS partition ("Machine reports"), slot 0 the Macintosh part,
slot 1 the AmigaOS part; `reports.py <image> --summary` prints both as a table.

| Started by | Macintosh part (before AmigaOS) | AmigaOS part |
|---|---|---|
| F held at the Mac startup | stage 2 loads the hardware test program (hwtest/check.c) and goes on to AmigaOS afterwards | `C:HWProbe VALIDATE PENDING` in S:User-Startup runs it at that startup |
| Early Startup Control ▸ Full Check... ▸ Restart | the report table's one-shot flag; the Mac restarts through its ROM and stage 2 runs the Macintosh part | as above |
| `HWProbe VALIDATE` from a Shell | as last recorded (appended to S:Probe/Validate.txt) | at once |

Macintosh part (hwtest/check.c, under the Mac ROM):

| Subject | Items |
|---|---|
| Processor, ROM | machine, processor, FPU and MMU (Gestalt); ROM checksum |
| Memory | RAM layout (stage 2's PTESTR chunks against Gestalt 'ram '); MemTop |
| Clock | VIA1 clock against the clock chip's one-second edges; clock chip running, and its year (battery) |
| Parameter RAM | validity (NuMc, SPValid $A8, its sum) |
| Power, sound | soft power off (Gestalt 'hdwr' bit 19); sound chip version |
| Display | video mode; monitor sense lines (DAFB $F980001C); the driver's modes and depths; video RAM |
| Buses | ADB keyboard and mouse (ADB Manager); SCSI bus; slot declaration ROM CRCs |
| Floppy | controller, drive and disk (DD, HD) |
| Ethernet | address PROM, SONIC revision |

AmigaOS part (bench/hwprobe/validate.c):

| Subject | Items |
|---|---|
| Memory | RAM layout and exec's memory lists |
| Clocks, against the clock chip over SECS seconds (5) | VIA1 clock, the cartridge's VIA1 tick (3917 Hz), E-clock, CIA-A TOD, system time drift, CIA-B TOD within a frame |
| Speed | cost of one trapped custom-chip write (INTENA written with 0); frame rate and renderer frame time; data cache speed with copyback, write-through and off |
| Sound | sound chip status bits and FIFO rate; the tones of the four sound set-ups (440, 554, 659, 880 Hz); left only, right only; audio.device; Paula's interrupt rate |
| Per SCC port | baud timing at 9600, the loopback plug, an external clock on HSKi/GPi (line changes, as MIDI interfaces drive them) |
| Keyboard, mouse | ADB keyboard and mouse; a key window (KEYS=, 10 s: F11, Shift, Control, Option pressed and released) for key-up loss and F11 (Left Amiga) |
| Display | display mode, sense lines, Picasso96 depths |
| SCSI | read rate per disk; BlueSCSI Toolbox (page $31) and its error counter log pages; the scratch area write rate (WRITE); the DaynaPORT Wi-Fi link (network, RSSI) |
| Floppy | controller, drive, disk; motor speed from the index (SETMFM); recalibration and seek; a track 0 capture; trackloader timing on DF0: (index period and first raw read through trackdisk.device) |
| Ethernet, power | Ethernet PROM (its driver: network.md); soft power off (POWEROFF: the Mac is switched off after the report) |

Restart of the Mac (Full Check..., end of the hardware test): jump to ROMBase + $0A as in ShutDownMgr.a's ShutRestart, with caches, MMU and transparent
translation off and VBR 0. The ROM's restart code takes exceptions through low memory, so the Mac ROM's vectors go back to $0 first: stage 2's takeover
keeps them in the block at $F4DC00 (memmap.h MM_ROMVEC), the hardware test keeps a separate copy. From AmigaOS the MMU is turned off by the steps of
stage 2 in reverse order: tables built in the boot tables' area (in supervisor mode, at its fast RAM address while it is lent: memory.md "Memory
layout") map the handoff page at $F7F000 and at its physical address; the switch copied to $F7FF00 loads them, goes on at the physical address and turns
translation off there. VIA1 PB6 is set back to the Mac interrupt mapping. One PTEST clears qemu's fault status word: qemu keeps the ATC bit of an
earlier MMU fault for later bus errors, which the ROM's slot probing then misreads.

### Coherency and FPU sets

`HWProbe COHERENCY`, `HWProbe FPU` (bench/hwprobe/coher.c, fpu.c, rt.S coh_code, coh_loop, fpu_frames, fl_count, fl_skip): cache coherency of the real
Quadra, the basis of the cache policy, and the FPU instructions that an MC68040 leaves to software. qemu has no cache model and computes every FPU
instruction in softfloat: there a check of the function only.

COHERENCY. Each case runs in supervisor mode at IPL 7 on a block of chip and one of fast memory, with the page's cache mode from its descriptor
(Automatic gives a 68040 copyback).

C1, code written as data. The instruction cache does not snoop the data cache (M68040 UM 4.5); a copyback write miss loads the line and leaves it dirty
(UM 4.4.2). Start: `moveq #3; rts` pushed to memory, `moveq #1` written over it.

| Run | As written | Other reading |
|---|---|---|
| Without a push | 1 | 3: the instruction fetch read memory while the new code was still in the data cache |
| After CPUSHA BC | 1 | |
| `moveq #2` written while the instruction cache holds the line, without a push | 2 | 1: the instruction cache's old line |
| After CPUSHL DC only | 2 | still 1 when the instruction line stays valid |
| After CINVL IC | 2 | |

C2, CACR written by MOVEC, as a program does it. cart.S cc_hook sees only exec's CacheControl; a disabled cache is bypassed but keeps its contents (UM
4.2). Start: `$11111111` in memory, `$22222222` dirty in the data cache. Nothing touches the stack between the two MOVECs.

| Step | As written | Other reading |
|---|---|---|
| MOVEC 0 to CACR, read | `$22222222` | `$11111111`: memory without the dirty line |
| `$33333333` written with the caches off, CACR back, read | `$33333333` | `$22222222`: the old dirty line seen again |
| CPUSHL DC, read with the caches off | `$33333333` | `$22222222`: the old line pushed over the newer data |

C3, the cache line register (UM 4.2: "Even if the instruction cache is disabled, the M68040 can cache instructions because of an internal cache line
register. This happens for instruction loops that are completely resident within the first six bytes of a half-line"). The loop `move.w d2,(a0); dbf d1`
(6 bytes) writes `addq.w #1,d3` over its own first instruction on its first pass and runs 999 more.

| Variable | Values |
|---|---|
| Place | +0 of a half-line: within the first six bytes; +4: crosses into the next half-line |
| CACR | 0 (both caches off); `$80000000` (data cache only, as Data Only leaves it; with a copyback page the new instruction also stays in the data cache) |
| Result | number of passes in which the new instruction ran; 999: fetched again each pass |

| Result | Consequence for the cache policy |
|---|---|
| Copyback, C1 at 3 and 1 | code written by a program needs CPUSHA (or CacheClearU) before it runs |
| C2 at `$11111111`/`$22222222` | a program that switches the data cache off by MOVEC loses or revives data |
| Write-Through (CPU Options, then the set again) | C1's first case at 1, C2 as written |
| Data Only | C3 remains |

qemu: every case as written (1, 1, 2, 2, 2; `$22222222`, `$33333333`, `$33333333`; 999 of 999).

FPU. The MC68040 leaves the instructions of M68040 UM table 9-10 (FSIN, FCOS, FTAN, FATAN, FETOX, FLOGN, FTWOTOX, FASIN, and FACOS, FINT, FMOD, FREM,
FSCALE and others) to software. Each raises the unimplemented floating-point instruction exception: vector 11 with a format `$2` frame whose PC is the
next instruction's and which holds the operand's effective address (UM 9.6.1). An FPSP emulates it.

Shown first: AttnFlags; 68040.library (version and address, FindName on the library list); slots 11 and 55 of the Amiga table (diag.h D_VBR_AMIGA); the
first long of an FSAVE after FRESTORE of a null frame and after an FMOVE (UM 9.8):

| Frame | First long | Bytes after it |
|---|---|---|
| Null | `$00000000` | |
| Idle | `$41000000` | |
| Unimplemented instruction | `$41300000` | 48 |
| Busy | `$41600000` | 96 |

Then twelve instructions (the hardware test's table: FADD, FMUL, FDIV, FSQRT in the FPU, the eight above; host-computed results, exact or within 4 ulp)
under Disable, twice:

| Pass | Slot 11 |
|---|---|
| 1 | as found (68040.library's FPSP when the library is loaded, else not run), with a counter in front of it |
| 2 | the set's handler, as on a machine without 68040.library. It counts; keeps the frame format and vector, the stacked PC less the instruction's address, the effective address and the first long of its FSAVE; puts the FPU into its null state with its registers kept; returns after the instruction |

On a 68040 the eight trap with format 2, vector offset `$02C`, PC + 4 and an unimplemented instruction frame, and give the right results only with the
library.

Last, the check of the handler, which also traps in qemu: the F-line word `$F800` (coprocessor 4, present neither in a 68040 nor in qemu) gives a
format 0 frame with the word's own PC, and an FPU register set before it reads the same after it.

qemu: none of the twelve traps; all equal or within 4 ulp (FTAN, FATAN, FASIN 1 ulp) both times; FSAVE null and idle; handler check trapped (format 0,
`$02C`, + 0, FSAVE idle, registers kept). 68040.library 37.30 loaded; the Amiga table moved from 0 (at `$00258944` in the test, slot 11 `$0025D808`).

## Hardware test

hwtest/: test of the Mac hardware without AmigaOS and without the cartridge, started with D held at the Mac startup.

| Subject | Data |
|---|---|
| Image | hwtest/mkimg.py: header, code, relocations; put by mkimage.py after the payload in the AOS31_Payload partition |
| Font table (hwtest/out.c ht_font) | Kickstart's topaz 8 of the ROM the image is made with; zeros in hwtest.img, offset in word 6 of the header |
| Start | stage 2 reads the image only on request, relocates it in its payload buffer and calls it (hwctx.h); stage 1, the cartridge and normal starts do not grow |

    make                          # out/hwtest/hwtest.img, in out/HD00_512.hda
    make HTFLAGS=-DHT_ONLY=0x3FFF O=out/htq   # test build: part-2 tests by bit (hwtest/main.c), RAM left out

| Key on the start screen | Function |
|---|---|
| Return | start at once; without a key start after 10 s |
| W | floppy write test added |
| S, after W | confirms the disk in the drive as a scratch disk |

Part 1, under the Mac ROM:

- Video test patterns (colour bars, grid, grey ramp, read back) in each depth of the current mode family through the video driver; the video items.
- FPU results against host-computed tables: FADD, FMUL, FDIV, FSQRT in the FPU, exact.
- Separate item "FPU functions (FPSP)", 4 ulp: FSIN, FCOS, FTAN, FATAN, FETOX, FLOGN, FTWOTOX, FASIN. Unimplemented on the MC68040 (M68040 UM table
  9-10), each an F-line exception that the ROM's FPSP emulates. Shown: the F-line vector, the exceptions counted while they ran. Vector not in the ROM:
  item not run (CHECK). The Quadra 800 ROM `$F1ACAD13` points vector 11 at `$4088D9FE`, whose first instruction picks out the format `$2` frame of
  vector offset `$2C` and whose handler starts with FSAVE: an FPSP in the ROM.
- Parameter RAM through ReadXPRam; slot declaration ROM CRCs.

Part 2, the ROM left (IPL 7, the test's vector table, MMU off, I/O non-cachable through DTT0/DTT1, data cache off):

| Subject | Tests |
|---|---|
| Video RAM | March C- |
| Integer instructions | MULU.L/MULS.L/DIVU.L/DIVS.L 64-bit, bit fields, ABCD/SBCD, CAS, MOVE16, ADDX, CMP2 |
| MMU | table walk: own tables, PTESTR, an invalid and a write-protected page, U and M bits |
| Caches | instruction and data cache coherency (CPUSHL, CINVL through a copyback and a non-cachable alias); cache speed |
| VIAs | VIA1/VIA2 registers, VIA2 timer 1, VIA1 timer 2 |
| Per SCC port | register read-back; internal loopback at 9600, 38400, 57600 baud with the measured rate; a loopback plug; an external clock |
| Sound | chip registers and FIFO rate; 440 Hz on the left only, 880 Hz on the right only; sound input (Gestalt: present or not; the level is not measured: no record interface of the sound chip is known) |
| Clock chip, parameter RAM | read directly (VIA1 serial lines) against the ROM's view |
| ADB | Talk R3 of addresses 1-15 (polled VIA1 shift register) |
| SCSI | 53C96 clock with the registers set by it (devices.md "SCSI chip clock"), 53C96 registers, bus scan, selection timeout of a free ID, INQUIRY with parity checking, read rate, the scratch area write test |
| Floppy | controller parameter RAM (on a SWIM2 its late and early times, by the high digits, the bits the chip keeps), the clock of a SWIM2, drive, disk, motor speed, recalibration, seek, track 0 capture; the write test on cylinder 79 only with W and S |
| Ethernet | SONIC PROM and MAC loopback |
| Slot ROMs | read again |
| Per RAM bank (stage 2's chunks, the payload buffer left out) | data lines, address lines, March C- with two backgrounds; the RAM is left zero |

Results: on the screen, on both serial ports (9600 8N1) and in Hardware test.txt (written through the 53C96). A key or the mouse button then restarts the
Mac.

qemu (q800, 11.1): every part runs. Not modelled, so that the items fail or stay unmeasured:

| Subject | In qemu |
|---|---|
| Cache timing | no cache |
| SCC | baud rates: characters move at once; RR15 |
| 53C96 | clock, selection timeout; Quadra 800 SCSI rates |
| Floppy drive | register sets only: no motor, index or data |
| Slot cards | slot 0 only, without a CRC in its format block; one more with bench.md "A second display" |
| Sound input | |
| MMU | used and modified bits |
| VIA1 tick rate | about 2700 Hz |
| Custom-chip write trap | its speed |

As on the Mac: the sound chip, the SONIC loopback, ADB, the clock chip, parameter RAM, video modes and patterns, CPU, FPU, MMU walk and RAM tests.

## Status overlay

One line of the cartridge's counters in the bottom 10 rows of the Mac screen, in every build.

| Subject | Data |
|---|---|
| Switch | Command-Control-O in AmigaOS (cart/adb.c); the O press and its release do not reach the keyboard. Off at each start |
| Console line | "[vecs] status overlay on" or "off" |
| Over the chipset display | cart/vecs.c ovl_draw |
| Over an RTG screen with Picasso96 Memory "+ n MB" | cart/vecs.c ovl_rtg |
| Characters | Kickstart's topaz 8, read from the ROM where fontgen.py found them in the ROM the image was made with (cartridge.md "ROM data"). With another Kickstart image, whose TextFont lies elsewhere, the overlay shows nothing |
| Redraw | only the characters that changed |
| Chip RAM | not written |

Chipset display. While the overlay is shown the renderer and its scrolling moves write only the rows above it, so the display lines there are not shown.
Switching it on or off fills the screen with the background and draws the frame whole. Background: the frame's colour 0. Text: the colour farthest from
it in brightness (black or white; in the 8-bit mode whose CLUT holds the Amiga palette, the palette entry farthest from entry 0).

RTG screen (Mac.card) with Picasso96 Memory "+ n MB" (p96.md "Picasso96 Memory"). The bitmap is in system RAM; cart/chip.c rtg_shadow copies its written
pages into the video RAM each VIA1 tick, and the line is drawn into the video RAM's bottom 10 rows after that copy. The bitmap is never written.

| Event | Drawing |
|---|---|
| The line comes; the copy or the pointer (the virtual hardware sprite) wrote into its rows (rtg_shadow returns the end of the bitmap bytes it wrote); the background changes | rows filled, line drawn whole |
| The line goes | rows put back from the bitmap with the pointer in its place (chip.c rtg_rows) |

Background: the screen's colour 0 from Mac.card's CLUT (RTGINFO[18], boot/vsprite.h VS_CLUT, set by its InitCard), at 8 bits index 0. Text: at 8 bits the
entry farthest from it in brightness, at 16 and 32 bits black or white against it. Render shows 0/s and 0 us there, as the chipset renderer draws nothing
while an RTG screen is shown.

Not drawn on an RTG screen with the video RAM alone, where the bitmap is the video RAM. On the Mac.card Workbench the overlay then shows only when a
program takes over the display (a game, a demo, WHDLoad) or with Picasso96 Disabled in Hardware Options (bootmenu.md).

    Lost ticks     0  Render 50/s  1915 us  Traps    204/s  DF- --  SCSI -

| Field | Meaning | Source |
|---|---|---|
| Lost ticks | VIA1 timer 1 periods (202 VIA clocks, 258 us) that went by without a tick, per second: a tick that comes a period or more after the time of the regular one counts each whole period past it; the ticks between them, at the time of an interrupt, do not count | vecs.c vecs_service1, ticks_lost_c |
| Render n/s, us | renders per second and their mean time (VIA clocks of the renders, at 1307/1024 us a clock) | vecs.c renders, rnd_clk |
| Traps | trapped custom-chip writes per second (as HWProbe SPEED "Trapped writes per second") | chip.c wfaults_c |
| DF | the first floppy drive whose motor runs and its cylinder | floppy/drive.c fd_lamp |
| SCSI | the target ID of the last SCSI bus command, shown for a quarter second after it | scsi.c scsi_act |

"-": none. The per-second values are taken over the frames since the last window (50, a little more with Display Updates Every Second Frame) and scaled to
a second. The first second after switching it on keeps the values of the last time.

## RAM log (development builds)

| Subject | Data |
|---|---|
| Contents | the cartridge's console text, without CRs, with the serial console on or off |
| Place | 16 KB ring at blog_buf (cart/link.ld: after the data copy, outside the loaded image); on overflow the last 16 KB are kept |
| File | S:Boot.log, new at each start; every 2 s what the log has grown by is added, until 10 s after the Workbench process exists (at most 180 s). It holds the whole start, longer than the ring too |
| Writer | process "Boot log", started by the RomTag "bootlog" (cart/bootlog.c, RTF_AFTERDOS, priority -125), which dos.library's boot process initialises before the startup-sequence |
| S: missing | no requester (pr_WindowPtr -1) |
| Script or file on the disk | none needed |
| RELEASE=1 build | linked without the ring (cart/link.ld BLOG_RING 0; the link stops if an object names blog_buf). Crash entries have the events in its place, Diagnostics.txt says "Not recorded: RAM log (release build)"; its room is fast RAM (memory.md "Memory layout") |

## Events (RELEASE=1 builds)

A ring of numbers in place of the RAM log (cart/events.h, cart/crash.c ev_put), written into the crash record.

| Subject | Data |
|---|---|
| Event | its time in 1/50 s, its number, a value of 32 bits; no text, name or memory contents |
| Ring | 128 events, 1,024 bytes in the cartridge |
| Sources | exceptions given to exec, alerts, dropped writes into protected memory, modules of the startup disk, CPU Options, VBR, floppy disks, failed SCSI commands; the messages of the RAM log named in events.h EVT_TEXTS (vecs.h puts_, compared at compile time) |
| Numbers | events.h; their names in a fault report: reportfile.txt, list "event" |
| Check at the build | reportfile.py stops it when a message of EVT_TEXTS is in no source |

## Network console (development builds)

The RAM log as UDP broadcasts through a DaynaPORT (a BlueSCSI's Wi-Fi bridge: net/bluescsi.ini.example; qemu: qemupatches/qemu-scsi-daynaport.patch), for
another machine on the network, without a serial cable. Sender: cart/scsi.c netlog_tick, from the VIA1 tick.

- **Switch.** On when macscsi.device finds a DaynaPORT at the start (INQUIRY type 3, vendor "Dayna"; the first ID). Console line:
  `[netlog] DaynaPORT at id <n>, MAC <mac>: the RAM log as UDP broadcasts to port 6810`. A RELEASE=1 build has no RAM log and no network console. The
  serial link over Wi-Fi (serial-midi.md) uses the same DaynaPORT, in every build.
- **Cell D_NETLOG** (cart/diag.h; listed by HWProbe CART). Index 0: the switch, 1 on, 0 off, written through the diagnostic table. Then the counters: the
  DaynaPORT's ID, frames sent, ticks that found the bus held, bytes lost, sends failed (8 in a row turn it off).
- **Sending.** Straight to the 53C96 from the tick (the DaynaPORT's WRITE(6) $0A, one Ethernet frame), as the crash capture writes its blocks, only while
  no request holds macscsi.device's semaphore; while one does, the text waits in the ring for a later tick. Whole lines, at most 1024 bytes a frame, one
  frame per 64 ticks (16 ms) unless 1024 bytes wait; a line without its end goes after 1 s. Text written over in the ring before it is sent (16 KB
  behind) is counted as lost and named in the next frame.
- **Crash records.** Each crash report entry (cart/crash.c, "Machine reports") goes out once it is written to the disk, or found not writable: its entry
  number, the text of its Crash report.txt slot up to `== End ==` and the dump of its Crash report.bin slot, in pieces of 1 KB (about 11 KB an entry),
  before any text. A record that waits for the bus goes out when it is free. One written after 10 s with the bus still held goes out the same way (the
  request that holds it is taken as dead). One written at the next start goes out in that start.
- **Counters** of the status overlay (cart/vecs.c ovl_draw: lost ticks, renders and their time, trapped custom-chip writes, the floppy lamp, SCSI commands
  and their last ID): once a second, with the overlay shown or not. The console's own frames are not counted as SCSI commands there.
- **Frame.** Ethernet broadcast from the DaynaPORT's MAC; IPv4 from 169.254.x.y (x.y from the MAC's last two bytes) to 255.255.255.255; UDP port 6810 to
  6810 with its checksum; then the record.

Record, big-endian longs: its kind, frame number from 0 (one count for all kinds), boot count, three longs of the kind, data (cart/scsi.c, netlog.py).

| Kind | Three longs | Data |
|---|---|---|
| `ALOG` | the ring position of the first byte, ticks the bus was held, bytes lost | the text |
| `ACRS` | the crash record's number (from 1 at each start), the piece's offset, the record's length | the piece |
| `ACNT` | the ring position, ticks held, bytes lost | 8 counters |

Receiver: `python3 boot/netlog.py` on a computer on the same network (UDP port 6810).

| Option | Function |
|---|---|
| none | prints the text |
| `--out <file>` | appends the text to the file; before each boot after the first a line `==== netlog: boot <n> ====` |
| `--report <file>` | writes a JSON summary at the end (Ctrl-C) |
| `--frames <host>:<port>` | takes raw Ethernet frames as qemu's `-netdev dgram` sends them and checks their headers and checksums |
| `--crash-dir <folder>` | stores each crash record received whole as `crash-<n>-<number>.txt` (n: the n-th boot received) and its dump as `.bin` |
| `--counters` | prints the counters on stderr each second in the form of the overlay's line, rates between two records: `Lost ticks 0  Render 50/s 102 us  Traps 194/s  DF- -  SCSI 1 (291 commands)` |

Gaps, named on stderr: frame numbers missing (lost on the network), bytes lost in the ring. New boot: a frame number 0 or another boot count. A crash
record received whole is printed as by `reports.py --crash` (the text, then the dump records decoded); one not received whole is named on stderr and in
the report.
