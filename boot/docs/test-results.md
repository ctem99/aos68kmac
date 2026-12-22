# Test results

Test machine, totals of the test suite and earlier speed and memory figures. The tests: tests.md. Index: ../README.md.

All figures are from qemu. No measurement on a Quadra 800 is recorded.

## Test machine

| Part | Value |
|---|---|
| Emulated Mac | qemu machine q800: Quadra 800, 68040, 64 MB of RAM unless another size is stated |
| Mac ROM | Quadra 800, checksum $F1ACAD13, 1 MB; tests on the -kernel bench run without it (tests.md "Bench") |
| Emulator | qemu 11.1.2 with the project's 9 patches (tests/build_qemu.sh); 7 patches on 2026-12-07, 9 since 2026-12-08 |
| Kickstart | 40.063; 40.068 A1200 also since 2026-12-17; the AROS ROM in its own tests |
| Test volume | Workbench 3.1 with Picasso96 2.0 (tests.md "Test volume") |
| Compiler | m68k-elf-gcc 16.2.0 |
| Host since 2026-12-10 | Apple M1 Max (arm64), 10 cores, 64 GB of RAM, macOS 27 |
| Host before 2026-12-10 | macOS on x86_64; model not recorded |

The versions in use are checked at each start of the suite (tests.md "Pinned versions").

## Suite totals

In order of time. The number of tests grew with the port. "Second run": a test that failed in the whole run and passed
when repeated.

| Date | Conditions | Passed | Failures and repeats |
|---|---|---|---|
| 2026-12-01 | | 19 of 19 | |
| 2026-12-01 | | 24 of 25 | paula, not played in both runs |
| 2026-12-01 | | 25 of 25 | paula on its second run |
| 2026-12-01 | installer of the CD added | 21 of 21 | |
| 2026-12-01 | MIDI and serial added | 30 of 31 | paula, timing of a qemu without the patch qemu-darwin-poll |
| 2026-12-01 | disk driver and install CD added | 33 of 33 | |
| 2026-12-05 | | 41 of 41 | |
| 2026-12-05 | two further systems for the test sysfolder | 44 of 44 | |
| 2026-12-07 | | 41 of 42 | hwtest, a fault of the tone measurement; passed after its correction |
| 2026-12-10 | first run on arm64 | 39 of 43 | faults of the test harness and one of the cartridge: midi, xfer and macvol passed after correction, paula failed |
| 2026-12-11 | 4 MB of chip RAM | 40 of 49 | faults and outdated references, corrected afterwards |
| 2026-12-11 | host load 33 to 123 | 40 of 44 | release, paula, hwtest, sound |
| 2026-12-11 | 4 MB of chip RAM | 48 of 49 | paula |
| 2026-12-11 | two further systems for the test sysfolder | 52 of 53 | ramfree, 16 bytes below the reference |
| 2026-12-11 | | 49 of 49 | |
| 2026-12-17 | | 52 of 52 | |
| 2026-12-17 | 4 MB of chip RAM | 52 of 52 | 50 in the whole run; auto and ramfree after correction of the tests |
| 2026-12-17 | 8 MB of chip RAM | 50 of 52 | hwtest under a host load of 55; ramfree |
| 2026-12-17 | 8 MB of chip RAM | 57 of 57 | 53 in the whole run; netlog, eclock and windows after a build of their programs, ramfree against a new reference |
| 2026-12-17 | 8 MB of chip RAM | 58 of 58 | 57 in the whole run, sprites, seriallink and dmahigh on their second run; ramfree against a new reference |

The list holds the totals on record; runs without a recorded total are not in it. No total of the whole suite is on
record after 2026-12-17.

## Speed

Measured by HWProbe SPEED in the test speed (tests.md), Kickstart 40.063. With `qemu -icount` the time is counted from
the instructions carried out: the figures hold for a comparison of two builds in qemu and are no measure of a Quadra
800, whose bus and caches are not modelled.

First recorded and present reference values, a selection. Lower is faster, but for KB/s.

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

Some values are higher than the first ones; the table states no cause.

All values: [../tests/history/speed.csv](../tests/history/speed.csv), 46 reference sets from 2026-12-05 to
2026-12-21. A column is one set, named by its date and its number on that day. A set may hold values
carried over from the set before. An empty field: not measured in that set, or no qemu build recorded.
Present references, those for Kickstart 40.068 A1200 included: ../tests/ref/.

## Free memory

Free chip and fast RAM at the desktop with 64 MB, measured by the test ramfree:
[../tests/history/ram.csv](../tests/history/ram.csv), 11 reference sets from 2026-12-11 to 2026-12-17, in the form of
speed.csv. The names rom, bench, release, aros and macfs are those of the images in memory.md "Free at the desktop".
