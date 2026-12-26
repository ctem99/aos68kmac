# Test results

Test machine, totals of the test suite removed on 2026-12-24, speed and memory figures. The suite in git: bench.md, opening. Index: ../README.md.

| Machine | Record |
|---|---|
| qemu | all figures below |
| Quadra 800 | earlier version, before the custom chip emulation: Workbench reached (date not recorded); no measurement; specifications below |

## Test machine

| Part | Value |
|---|---|
| Emulated Mac | qemu machine q800: Quadra 800, 68040, 64 MB of RAM unless another size is stated |
| Mac ROM | Quadra 800, checksum $F1ACAD13, 1 MB; not used on the -kernel bench (bench.md "Bench") |
| Emulator | qemu 11.1.2 with the project's patches (../qemupatches/build_qemu.sh): 7 on 2026-12-07, 9 from 2026-12-08, 10 from 2026-12-23, 21 in the present source |
| Kickstart | 40.063; 40.068 A1200 also since 2026-12-17; the AROS ROM in its own tests |
| Test volume | Workbench 3.1 with Picasso96 2.0 (bench.md "Test volume") |
| Compiler | m68k-elf-gcc 16.2.0 |
| Host since 2026-12-10 | Apple M1 Max (arm64), 10 cores, 64 GB of RAM, macOS 27 |
| Host before 2026-12-10 | macOS on x86_64; model not recorded |

## Quadra 800: specifications

Machine of the port, as built by Apple. Source: Apple's developer note for the Macintosh Centris 610, Centris 650 and Quadra 800, chapter 1 (Tables 1-1
and 1-4) and chapter 2.

| Part | Quadra 800 |
|---|---|
| Processor | MC68040, 33.33 MHz, with FPU and MMU; instruction and data cache of 4 KB each |
| RAM | 8 MB, up to 136 MB with 4 SIMMs, 60 ns; interleaved access with bank pairs of equal size |
| Video RAM | 512 KB, up to 1 MB, 80 ns |
| Built-in video | up to 16 bits per pixel |
| Pixel depth at 640 x 480, 800 x 600, 832 x 624 | 8 bits with 512 KB, 16 bits with 1 MB (colour) |
| Pixel depth at 1024 x 768, 1152 x 870 | 4 bits with 512 KB, 8 bits with 1 MB |
| Sound | 8-bit mono input, 8-bit stereo output |
| SCSI | 53C96 controller; 3 internal drives, 1 external port |
| Floppy disk drive | 1 internal, 1.44 MB |
| Ethernet | built in, AUI connector |
| Ports | 2 ADB, 2 serial |
| Expansion | 3 NuBus slots, 1 processor-direct slot |

Differences of the emulated machine that concern the tests: no model of the caches and of the bus timing; 8 and 32 bits per pixel, not 16.

## Suite totals

Order: by time, up to the removal of the suite. The number of tests grew with the port. "Second run": a test that failed in the whole run and
passed when repeated. Contents: totals on record; later runs, without a recorded total, in "Runs since 2026-12-17" below.

| Date | Conditions | Passed | Failures and repeats |
|---|---|---|---|
| 2026-12-01 | | 19 of 19 | |
| 2026-12-01 | | 24 of 25 | paula, not played in both runs |
| 2026-12-01 | | 25 of 25 | paula on its second run |
| 2026-12-01 | installer of the CD added | 21 of 21 | |
| 2026-12-01 | MIDI and serial added | 30 of 31 | paula, timing of a qemu without the patch qemu-darwin-poll |
| 2026-12-01 | disk driver and installer CD added | 33 of 33 | |
| 2026-12-05 | | 41 of 41 | |
| 2026-12-05 | two further volume images for the test sysfolder (ClassicWB ADVSP, OS 3.9) | 44 of 44 | |
| 2026-12-07 | | 41 of 42 | hwtest, a fault of the tone measurement; passed after its correction |
| 2026-12-10 | first run on arm64 | 39 of 43 | faults of the test harness and one of the cartridge: midi, xfer and macvol passed after correction, paula failed |
| 2026-12-11 | 4 MB of chip RAM | 40 of 49 | faults and outdated references, corrected afterwards |
| 2026-12-11 | host load 33 to 123 | 40 of 44 | release, paula, hwtest, sound |
| 2026-12-11 | 4 MB of chip RAM | 48 of 49 | paula |
| 2026-12-11 | two further volume images for the test sysfolder (ClassicWB ADVSP, OS 3.9) | 52 of 53 | ramfree, 16 bytes below the reference |
| 2026-12-11 | | 49 of 49 | |
| 2026-12-17 | | 52 of 52 | |
| 2026-12-17 | 4 MB of chip RAM | 52 of 52 | 50 in the whole run; auto and ramfree after correction of the tests |
| 2026-12-17 | 8 MB of chip RAM | 50 of 52 | hwtest under a host load of 55; ramfree |
| 2026-12-17 | 8 MB of chip RAM | 57 of 57 | 53 in the whole run; netlog, eclock and windows after a build of their programs, ramfree against a new reference |
| 2026-12-17 | 8 MB of chip RAM | 58 of 58 | 57 in the whole run, sprites, seriallink and dmahigh on their second run; ramfree against a new reference |
| 2026-12-22 | other runs at the same time | 82 of 83 | 78 in the whole run; sound and hwprobe, failed by the load of the host, on repeats; traps and macmonitor after corrections of the tests: a program's line in the log split by a line of the cartridge, the field bit read while the system's vertical blank server sets it, and a wait for the tick that ended without one. ramfree fails: "Runs since 2026-12-17" below |
| 2026-12-22 | host load 23 to 92 | 82 of 83 | 80 in the whole run; hwprobe and hwtest, timed against the host's clock, after their change to qemu's instruction counter. ramfree fails: the same free fast RAM as in the row before, "Runs since 2026-12-17" below. Its repeat ended early: the test identified the desktop of AROS in NTSC as one with a window open; corrected |

## Runs since 2026-12-17

Contents: runs of the whole suite, and runs of the tests that a change concerns. Date: that of the record. "Layouts": `make layouttest`, tests of the
suite on 9 perturbed memory layouts. Not listed: tests of work that is not merged.

| Date | Run | Result |
|---|---|---|
| 2026-12-17 | two machines on the serial link: seriallink, xfer; layouts | passed; 9 of 9 |
| 2026-12-17 | status overlay on RTG screens: wb_rom, p96sprite, sprites; layouts | passed; 9 of 9 |
| 2026-12-17 | super-hires colours on 40.063 and 40.068 A1200: shrgfx, shres; layouts | passed; 9 of 9 |
| 2026-12-17 | write sites of 40.068 A4000: kssites on three Kickstarts, romfree; layouts | no difference; passed; 9 of 9 |
| 2026-12-17 | CIA write rate: speed (211 values); layouts | passed; 9 of 9 |
| 2026-12-17 | automatic display updates: dispauto, menu, profiles, auto, wb_bench; layouts | passed |
| 2026-12-17 | fixed costs of the line loop: sprites, shres, windows, multiview, speed; layouts | passed |
| 2026-12-17 | lines of a field: beam (PAL 50.05 Hz, NTSC 59.57 Hz), wb_bench | passed |
| 2026-12-17 | c2p shortcut in games: wb_bench, speed, sprites, records; layouts | passed; 9 of 9 |
| 2026-12-17 | NTSC chip set: ntsc, menu, profiles, traps, sound, paula, wb_bench, auto, records, hwprobe, eclock, beam, speed; layouts | passed; 9 of 9 |
| 2026-12-19 | whole suite, 8 MB of chip RAM | passed except ramfree, short of its reference by the same amount at the default size; layouts 9 of 9 |
| 2026-12-19 | speed after that change, 216 values | 211 equal, the others within +1.0 % |
| 2026-12-19 | whole suite with two further volume images (ClassicWB ADVSP, OS 3.9), for the drives and folders | carried out before the merge; result not recorded in figures |
| 2026-12-19 | installer, Mac volumes: profile, cdfs, macvol | passed |
| 2026-12-21 | disc changer: cdchange, cdfs, cdinstall, toolbox, extras, macvol; layouts | passed; 9 of 9 |
| 2026-12-21 | window of the image tools: gui, aosmac, cdinstall | passed |
| 2026-12-22 | speed on 40.068 A1200, 223 values within 15 % of the reference | passed on the second run; in the first one value was outside the limit, SCSI reads of 512 bytes, 11,276 a second against 14,348 |
| 2026-12-22 | supplied images installed by hand with their own installers, in addition to the test media: a set of 6 floppy disks with AmigaOS 3.0, the CD of AmigaOS 3.5 | both start from the hard drive alone. The CD's installer updates an installed 3.1 and refuses an empty partition. With the CD removed the desktop asks for the CD's volume: the background picture's setting left by the installer names a file on it |
| 2026-12-22 | the Litil Divil CD32 disc started on a loaded host: 20 at once in real time, 16 at once in guest time (-icount) | 6 and 16 passed the logos: the program waits for one exact count of frames, and a slow round misses it |
| 2026-12-22 | layouts, with chip set CD32, new renderer paths and the chip register corrections | 9 of 9 |
| 2026-12-22 | ramfree on 40.068 A1200 against the state before the day's changes | free fast RAM 8,632 bytes less (images rom and bench: 62,047,456 and 62,047,488), 8,296 less (release: 62,111,472); both states are below the reference, the earlier one by 1,632 to 2,144 bytes |
| 2026-12-22 | speed on 40.068 A1200 in turn with the state before the day's changes, two runs each, one core of the host in use by other work; 223 values, 40 of them zero in every run | 152 of the 183 others within 2 %. Shorter: a scrolling frame without reuse in 32 colours 55,487 to 12,155 us, hires 16 colours 47,985 to 12,959, hires interlace 97,144 to 22,423; full frame in lores 256 colours 38,406 to 34,358, super-hires 57,281 to 51,205. Longer: at most 3.4 %, among them full frame in lores 32 colours 29,196 to 30,187 us and scrolling frames 2.0 to 3.4 %; two counts of 1 to 5 grew by one. All values are equal in both runs of a state except the SCSI reads of 512 bytes, 13,441 and 13,228 a second before, 11,885 and 13,214 after; only that value was outside the limit of 15 % in one of the two runs |
| 2026-12-23 | E-clock readings up to the present time, chip set SAGA, CD music, the chips against Minimig and WinUAE: eclock, traps, paula, vbr0, windows, sprites, shres, ham, regs, copdma, hwtest, saga, savestate, akiko, cdda, menu, profiles; layouts; tests/chipref | 17 of 17, paula on the third run (twice a log line read in pieces on a loaded host; test corrected to read whole lines); 9 of 9; no case differs, 20 of 20 inserted faults found |
| 2026-12-23 | speed on 40.068 A1200 against the state before, one run each | 223 values within 15 % of the reference; of 153 not zero 136 within 2 %. Longer: hires 16 colours scrolled sideways 24,287 to 27,323 us, the 256-colour c2p frame 25,970 to 27,410, a pointer move 235 to 255; shorter: lores 32 colours sideways 29,124 to 26,044, HAM6 without reuse 80,390 to 70,373 |
| 2026-12-23 | the whole suite on 40.068 A4000, host load 36 to 46; layouts | 86 of 86: 78 in the whole run; aosmac, gui and the four of the installer CD on a second run with their images given, paula on a repeat (attached channels, timed on a loaded host), regs after a correction of the test: it compared the beam's line in VPOSR with WinUAE's. 9 of 9. ramfree and speed against the references of this ROM, taken the same day |

## Speed

| Subject | Data |
|---|---|
| Program | HWProbe SPEED (diagnostics.md "Speed set") |
| Kickstart | 40.063 |
| Time | `qemu -icount`: counted from the instructions carried out |
| Validity | comparison of two builds in qemu; no measure of a Quadra 800, whose bus and caches are not modelled |

First recorded and last reference values, a selection. Lower is faster, except for KB/s.

| Quantity | Unit | First | 2026-12-21 |
|---|---|---|---|
| Renderer, lores 32 colours, unchanged | us per render | 4019 (2026-12-05) | 209 |
| Renderer, lores 32 colours, full frame | us per render | 20811 (2026-12-07) | 28467 |
| Renderer, lores 32 colours, scrolling frame | us per frame | 15610 (2026-12-08) | 14045 |
| Renderer, lores 256 colours, unchanged | us per render | 5855 (2026-12-05) | 268 |
| Renderer, lores 256 colours, full frame | us per render | 28385 (2026-12-07) | 33149 |
| Renderer, lores 256 colours, scrolling frame | us per frame | 19149 (2026-12-08) | 17261 |
| Renderer, hires 16 colours, full frame | us per render | 21327 (2026-12-07) | 26491 |
| Renderer, hires HAM8, full frame | us per render | 91115 (2026-12-07) | 59053 |
| Renderer, hires HAM8, scrolling frame | us per frame | 34594 (2026-12-08) | 22042 |
| Blitter copy, A to D | ns per word | 3206 (2026-12-07) | 80 |
| Blitter cookie-cut, A, B and C to D | ns per word | 3820 (2026-12-07) | 504 |
| Mac.card fill 256 x 256 | us per operation | 2009 (2026-12-05) | 839 |
| Mac.card copy 256 x 256 | us per operation | 2008 (2026-12-05) | 847 |
| Mac.card screen scroll | us per operation | 8680 (2026-12-05) | 2265 |
| Workbench window drag | us per step | 1184 (2026-12-05) | 635 |
| BLTAFWM word write | ns per write | 16179 (2026-12-05) | 16680 |
| BLTAFWM word write, Line-A | ns per write | 2678 (2026-12-08) | 2999 |
| Paula mixer, Standard | ns per sample | 4977 (2026-12-05) | 5395 |
| SCSI read 64 KB | KB/s | 32504 (2026-12-05) | 67476 |
| SCSI write 64 KB | KB/s | 35467 (2026-12-05) | 65707 |

Scrolling frames since 2026-12-25: us per drawn frame. Before, a group's time was divided by its eight steps, whatever the number of frames drawn in
them, so the "scrolling frame" values above and older ones are not comparable with these (bugs at c17ae1d2, Kickstart 40.068, qemu 11.1.2 with
-icount shift=5,sleep=off, 640 x 480 in 256 colours):

| Quantity | A line a step | A pixel sideways | Drawn whole ("no reuse") |
|---|---|---|---|
| Renderer, lores 32 colours, scrolling frame | 16989 | 29595 | 55658 |
| Renderer, lores 256 colours, scrolling frame | 20940 | 34459 | 58769 |
| Renderer, hires HAM8, scrolling frame | 23474 | 114359 | 110484 |

Full frames since 2026-12-26: whole frames alone, us per drawn frame (diagnostics.md "Hardware probe", Whole frames). The
"full frame" values above and older ones are not comparable with these (bugs at 7132fe3f, Kickstart 40.068 A1200, qemu 11.1.2 with
-icount shift=5,sleep=off, 640 x 480 in 256 colours; four starts within 0.5 %):

| Quantity | Full frame, us per drawn frame | Redrawn row, ns per row |
|---|---|---|
| Renderer, lores 32 colours | 54239 | 114867 |
| Renderer, lores 32 colours, MOVE16 off | 54053 | - |
| Renderer, lores 256 colours | 59207 | 125366 |
| Renderer, hires 16 colours | 47268 | 99978 |
| Renderer, hires interlace 16 colours | 93447 | 193900 |
| Renderer, hires HAM8 | 106258 | 225760 |
| Renderer, lores 32 colours with a copper gradient | 69775 | 147977 |
| Renderer, lores 256 colours, c2p frame | 63110 | - |
| Renderer, lores 256 colours, c2p frame, shortcut | 37222 | - |

Scatter: five runs of one build within 0.5 % in each of the 24 scrolling lines, a build with 16 KB more in the renderer's tables likewise; every group
drew 8 frames in 8 steps. New measurement: `HWProbe SPEED RENDER`, on both builds of a comparison with the same qemu.

| Record | Data |
|---|---|
| All values | boot/tests/history/speed.csv in git (bench.md, opening), 46 reference sets from 2026-12-05 to 2026-12-21 |
| Column | one set, named by its date and its number on that day; it may hold values carried over from the set before |
| Empty field | not measured in that set, or no qemu build recorded |
| References of the suite, those for Kickstart 40.068 A1200 included | boot/tests/ref/, likewise in git |

## Free memory

| Subject | Data |
|---|---|
| Quantity | free chip and fast RAM at the desktop with 64 MB, measured by the test ramfree |
| Record | boot/tests/history/ram.csv in git (bench.md, opening), 11 reference sets from 2026-12-11 to 2026-12-17, in the form of speed.csv |
| Names rom, bench, release, aros and macfs | those of the images in memory.md "Free at the desktop" |
