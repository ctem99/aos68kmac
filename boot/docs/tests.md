# Tests

The test suite, the project's qemu build, the layout test, the model test bed, the build checks and the
bench command. Index: ../README.md.

## Test suite

    make test TEST_HDF=<hdf>              # = python3 -I tests/run.py --hdf <hdf>
    python3 -I tests/run.py --list        # tests and their boot path
    python3 -I tests/run.py --hdf <hdf> --mem 8 --only wb_rom   # every qemu run with that many MB of RAM (default 64)
    make test TEST_HDF=<hdf> TEST_ADVSP=<hdf> TEST_OS39=<hdf>   # = --advsp, --os39: further systems for test sysfolder

<hdf>: a Workbench 3.1 volume image with Picasso96 2.0 (copied for each test, never modified).
TEST_ADVSP, TEST_OS39: volume images of an installed ClassicWB ADVSP and of an installed OS 3.9 (one AmigaDOS
partition each, copied, never modified); without them test sysfolder starts Workbench 3.1 only.
The System.hdf of the ClassicWB packages (resources/os/hddump/amigaos/ClassicWB_*_v28) is not installed: it
stops at its installer's "Press RETURN to continue." and the test fails ("Not run: S:User-Startup").
Installed ones are the AOS31_FFS partitions of the local release images (boot/release/, not in the
repository): v0.10.1-cwb-advsp-pristine/HD20_CWB-ADVSP-CLEAN.hda from block 14336, 1024000 blocks, and
v0.9-cwb-os39-exp/HD00_512.hda from block 12288, 1331200 blocks (`dd bs=512 skip=<first> count=<blocks>`).

### Test volume

Built in a scratch folder <d> (DESIGN.md D6; xdftool and python of the amitools venv, one per host architecture: Makefile VENVPY):

    mkdir -p <d>/adfs   # amiga-wb31_{install,workbench,extras,storage,locale,fonts}.adf: links to the six ADFs
                        # Workbench v3.1 rev 40.42 (1994)(Commodore)(M10) [!]
    gunzip -c <pre-install image>.hdf.gz > <d>/pre.hdf   # not in this repository: DESIGN.md D6
    xdftool <d>/wb31.hdf create size=350Mi + format WB31 ffs
    python -I tools/wb31_hdf_prep.py <d>/pre.hdf <d>/wb31.hdf
    python -I tools/wb31_hdf_install.py install <d>/adfs <d>/wb31.hdf <d>/manifest.json <d>/install.txt
    cp <d>/wb31.hdf <d>/wb31_p96.hdf && python3 -I boot/p96/install.py <d>/wb31_p96.hdf   # after make p96

Check: `wb31_hdf_install.py verify` gives 572 files, 92 directories, 3335024 bytes. boot/cart/ks.rom is not in
the repository; every checkout needs its own copy.

### Pinned versions

tests/run.py checks these at every start, before the build: one line each ("pin ok" or "pin BAD" with the
difference), also first in out/tests/summary.txt and in out/tests/pins.txt. A difference stops the run
(exit 2); --unpinned runs anyway, and --update-refs never stores references from such a run. The pins
are in tests/pins.py; a pin is changed there in the same commit as the references it moves.

| Item | Pinned | Checked |
|---|---|---|
| qemu | 11.1.2 with the 9 patches of tests/build_qemu.sh | the binary tests/qemu.py runs is the build of tests/build_qemu.sh for the host's architecture (tests/qemu.py AOS_QEMU; QEMU set to another: BAD); its version line; BUILD.txt beside it names the script's tarball sha256, its patch list in order with the sha256 of each patch file of this checkout, and the binary's sha256 |
| gcc | m68k-elf-gcc 16.2.0 | `m68k-elf-gcc --version` |
| Kickstart | boot/cart/ks.rom: 40.63 (ROM header), CRC32 FC24AE0D | sha256 and the ROM checksum (sum with carry $FFFFFFFF) |
| Mac ROM | F1ACAD13, the 1 MB ROM tests/qemu.py starts (MAC_ROM) | stored checksum, the sum of the words from offset 4 |
| 68040.library | 68040 37.30 (18.1.93), from the Workbench 3.1 install | sha256 of LIBS:68040.library on the volume |
| Picasso96 | 2.0: rtg.library 40.3945, emulation.library 40.389, fastlayers.library 40.48, Picasso96API.library 2.300 | sha256 of each on the volume (the files of the archive's Picasso96Install/Libs) |
| WHDLoad | 20.1 (13.10.2026): C/WHDLoad of WHDLoad_20.1_usr.lha | sha256 of C:WHDLoad when the volume has one (the test volume above has none; volumes with WHDLoad installed have it) |

tests/ref/speed.txt begins with "# commit:" (the commit it was taken on, "with uncommitted changes" when
tracked files differed) and "# qemu:" (version, patch count, build id: the first 12 hex digits of a
sha256 over the version, the tarball's sha256 and each patch's name and sha256). The values that depend on
the host's architecture (tests/run.py SPEED_HOST_ITEMS: SCSI read 512 bytes, 12653-13441 commands per second on
arm64 against 15388-15956 on x86_64 with the same qemu build) are kept apart in tests/ref/speed-<arch>.txt (arch: Python's
platform.machine(), x86_64 or arm64), with the same lines and "# host:"; speed.txt holds all others. The
speed test compares speed.txt and this host's file, each only against a reference of the same qemu build;
another build is "Not comparable" until --update-refs, which rewrites speed.txt and this host's file only:
after a qemu build change the other host's file stays "Not comparable" until that host runs --update-refs.
A missing file for this host fails "Not compared: no reference tests/ref/speed-<arch>.txt".
A qemu patch changed in place (patched into the build tree by hand) fails the BUILD.txt check; the build is
then to be made again with `sh tests/build_qemu.sh`.
tests/run.py builds everything (make all p96 macfs macfs-host audtest sertest paulaser camdtest macmidi joytest reboot hwprobe crashtest fdhw fdtest floppy sprtest shrtest paulatest traptest cputest shutdown installer wintest vbrtest p96swap loadrecords sysfolder chkautoinc-test hfscat-test; the release test also
make RELEASE=1), runs the tests in qemu without a window (QEMU_DISPLAY=cocoa: with one) and with the sound to a WAV file or to none (3 at a time, -j), compares each with its
expected result, prints a summary table (also out/tests/summary.txt) and exits 1 on a failure (START
results included, below).
Per test: out/tests/<test>/ with A.log, B.log, cmdline.txt, qemu.txt and screenshots.

| Test | Path | Expected |
|---|---|---|
| wb_rom | Mac ROM, single image | "SetSwitch on", no [alert]/[exc], screen = tests/ref/wb_rom.ppm.gz (1 % of the pixels, title bar masked), S:Boot.log starts with the cartridge's first line and holds every console line |
| wb_bench | -kernel out/vecs.elf | "SetSwitch on", no [alert]/[exc], screen = tests/ref/wb_bench.ppm.gz |
| menu | Mac ROM | mouse button held: Early Startup Control; Hardware Options..., Picasso96 Disabled, Display Updates Every Second Frame (two clicks on the cycle gadget), Memory Options..., 16 MB, Use, Use, Boot (pointer placed by screendumps); after the ColdReboot the settings line says Mac.card off, a 16 MB fast RAM limit and display every second frame, fast RAM total 16 MB, no SetSwitch |
| sound | -kernel | bench/audtest: 998.6 Hz for 1.00 s on qemu's WAV output (-audiodev wav), pitch within 2 %, duration within 15 % |
| serial | Mac ROM | bench/sertest (task priority 5) + bench/sertest_host.py (modem port on TCP, bytes to the Mac paced at the baud rate), scenario main: every check PASS; a quarter of the characters or more taken by the receive interrupt (the rest by the VIA tick), fewer interrupts than twice the characters |
| joystick | -kernel | bench/joytest; Command-Control-J; keypad 8/5/4/6 and Space: ReadJoyPort(1) up, down, left, right, red; the CD32 pad clocked through its serial protocol as lowlevel.library does: no pad with the layer off, ID bits $001 with it on, each CD32 key (Space, keypad 0, keypad ., keypad Enter, keypad +, keypad -, P) as its bit ($080, $100, $040, $020, $010, $008, $004) and in ReadJoyPort(1) |
| multiview | Mac ROM | MultiView with an IFF ILBM (generated) from S:User-Startup: its green and blue bars on the screen, no [alert]/[exc] |
| chiponly | Mac ROM | a settings block with Memory Options Chip Only and Picasso96 Disabled: settings line "fast RAM 0 KB max", "fast RAM total 0 KB", the renderer's tables (cart/vecs.c rnd_alloc) "the moves with them" below $200000 (chip RAM), then multiview's check on the chip set display |
| vram512 | Mac ROM | 512 KB of video RAM: a boot image whose stage 2 cuts the video sResource's MinorLength to $7F000 bytes (make O=out/vram512 S2FLAGS=-DVRAMCAP=0x7F000; qemu's is 1920 KB from the frame buffer at $F9001000, so the video RAM ends at $F9080000, 512 KB from $F9000000) and a saved settings block (version 6) with Picasso96 Enabled, every other setting Automatic (Automatic is Disabled below 1 MB): capabilities vram $7F000, 640x480x32 "does not fit", 640x480x8 kept, the automatic mask without AUTO_P96 ($00FF7FFB), Mac.card's board memory $7F000; bench/p96swap from S:User-Startup: its three screens, of which one fits the board memory, each shown when in front, the one filled while behind too (6 of 6 ok, errors 0); Workbench afterwards = tests/ref/vram512.ppm.gz; once more with Picasso96 Memory + 1 MB saved ([53] = 2, mask $00FF77FB): board memory in RAM $17F000, the same checks; no [alert]/[exc] |
| reboot | Mac ROM | bench/reboot: ColdReboot, boot #02, "[reboot] later boot", Workbench; Kickstart's Line-A sites (cart/vecs.c ks_aline) made at both starts, the same number, and their words put back by the early hook at the second ("Line-A words put back": 00 at the first) |
| sprites | -kernel | bench/sprtest: all 8 sprites with DMA (reuse in one list) and in manual mode (copper and CPU writes), an attached pair, BPLCON2 priorities in single and dual playfield (PF2H scroll), AGA BPLCON4 colour banks and 32-pixel sprites; every display pixel of each phase and the CLXDAT values equal bench/check_sprtest.py's model; the status overlay (Command-Control-O, diagnostics.md "Status overlay") on in phases 3 and 4: its line in the bottom 10 rows read back cell by cell against Kickstart's topaz 8 (fontgen.py glyphs; the labels, 40-50 renders a second, a render time from 1 to 19999 us), the pixels above it as the model; off again in phase 4: every pixel as the model |
| shres | -kernel | bench/shrtest on the ECS chip set (qemu `-append chipset=ecs`, see "Bench") and on the AGA chip set, super-hires: known colour registers in a 512-pixel window shown 1:1 (ECS Denise: one register for two pixels, upper and lower bits of the guns); sprites 0-3 with 70 ns pixels, an attached pair, BPLCON2 priorities, sprites across the window's edges, sprites 4-7 (ECS Denise: not shown, playfield cleared); the border (ECS Denise: lower bits of COLOR00); a 1264-pixel window shown 2:1 with the registers in graphics.library's super-hires encoding; DBLPF, 3 planes and hires with 5 planes (no bitplane DMA), 1 plane; AGA also 8 planes with 64-bit fetches, BPLAM, 256 colours and 35 ns sprites. Every pixel of the Mac screen of each phase and the CLXDAT values equal bench/check_shrtest.py's model. The model equals WinUAE's ECS Denise and Lisa (mainline of 2026-11-29) in every pixel of the display window, the border beside it and CLXDAT: bench/shrtest_winuae.py runs `shrtest SER` there |
| release | Mac ROM, single image | make RELEASE=1 with the trace scan clean (binaries and image), Workbench screen = tests/ref/release.ppm.gz, no serial output |
| hwprobe | Mac ROM | bench/hwprobe SYSTEM, CART, TEST, SCSI, DAFB, DISPLAY50 SECS=2, PDMA SIZE=256 WRITE, PDMA UNIT=3 SIZE=1024 (an ISO 9660 CD-ROM made by hdiutil at ID 3), EASC, COHERENCY, FPU and NMI SECS=6 (the monitor's `nmi` 2.5 s into window 1) from S:User-Startup: the twelve reports in S:Probe, all 10 blitter patterns pass; DAFB.txt: ROM checksum $F1ACAD13, video base at the frame buffer, a consistent vertical field, the cursor line interrupt (bit 2) cleared through +$10C every 16.6 ms (±300 us), no block write, colour registers read back, the VRAM timings, the CLUT read twice equal and written back without NOP with 0 bytes different, mask and lines put back, no access fault; Display50.txt: VHLINE 1240-1290 planned, the registers back at once and equal to those found; PDMA.txt: five kinds (blind read long and word moves, polled read, blind write long and word moves) without errors, no byte different in the reads and read-backs, READ(10) and WRITE(10) past the end with status 2, sense key 5, ASC $21, TEST UNIT READY good and a compared read after each; PDMA_CD.txt: the same reads of 2048-byte blocks and the READ past the end; EASC.txt: version $B0, nine refill rates 15000-40000 bytes a second with the median within 12 % of 22257, the six pan read-backs equal, A's write pointer still in the three record steps, everything put back as found; NMI.txt: window 1 entries equal to the extension's count, its burst held 60 ms-20 s, window 2 none, vector offset $07C, slot 31 put back; Coherency.txt: CACR $80008000 as found, in chip and fast memory every case as written (qemu has no cache model: C1 1, 1, 2, 2, 2; C2 $22222222, $33333333, $33333333; the C3 loop's new instruction in 999 of 999 passes at +0 and +4, CACR 0 and $80000000); FPU.txt: 68040.library 37.x, FSAVE null after FRESTORE of a null frame and idle after an FMOVE, the twelve instructions equal or within 4 ulp with no F-line exception with the library, none trapped with the skipping handler ("0 of 12; ... lists 8"), its check with the F-line word $F800 trapped (format 0, vector offset $02C, the word's own PC) with the FPU registers kept, slot 11 put back; serial.device answers afterwards, no [alert]/[exc] |
| pdmafault | Mac ROM, CD | qemu's 53C96 with a 2 ms stall after every 5000 bytes of pseudo-DMA data (tests/qemu-esp-pdma-stall.patch, `-global sysbus-esp.pdma-stall=5000`), a move the FIFO cannot serve a bus error: the boot and `HWProbe PDMA SIZE=256 WRITE` and `PDMA UNIT=3 SIZE=1024` (the hwprobe test's CD-ROM) from S:User-Startup; both reports as in the hwprobe test (no error, no byte different), each with bus errors resumed by the fix-up table (cart.S fix_tab) above 0; no drive turned to polled transfers ("polled from now on"), no [alert]/[exc] |
| profile | Mac ROM | P held during the stage 2 countdown: Mac profile.txt with every section (ROM checksum matching), Mac profile.bin records, the HFS volume readable by hfsutils, the takeover after it |
| crash | Mac ROM | bench/crashtest: six crash report entries, written at once (illegal instruction), at once (the A-line word $A123, no Line-A site: cart/cart.S aline_hook passes it on to exc_hook, "[exc] vector 0A" and exec's handler as before), at once (an access fault at $DFF1FE that the extension takes doing nothing through its fault loop test cell, diag.h D_LOOP_TEST, until the fault-loop guard of cart/chip.c acc_fault_c gives it up: "Fault loop: the same access fault 16 times in a row"), at once (the canary at the bottom of the interrupt stack written over through diag.h D_ISTACK, found by the VIA1 tick, cart/vbr.c istack_check: "Interrupt stack overflow", the canary's bytes in the Stack part, " isover 01" in the heartbeat), after 10 s with the SCSI bus held (zero divide) and at the next start (dead-end Alert(), whose SERPER write set up Paula's serial port on the SCC: the reset leaves no SCC interrupt on); the report table is rewritten first as a later version would write it (tests/run.py later_table: version 3, a 48-byte header and 56-byte entries with words this build does not know): the extension and reports.py read it and leave it as it was, and Crash report.bin holds 6 CRSD headers of version 2 (header 16 bytes) |
| diag | Mac ROM | Early Startup Control ▸ Hardware Diagnostic...: the page, Diagnostics.txt with every section and no RAM test error, Diagnostics.bin records |
| snapshot | Mac ROM | HWProbe SOFTWARE, REPORTS, SNAPSHOT and PROFILE (P held): S:Probe/Software.txt and Snapshot.txt, the level 1 copies, Snapshot.txt on the HFS partition; on a report table of a later version (later_table, as in crash): REPORTS lists its 8 files, PROFILE ALWAYS WRITE and KEY WRITE rewrite its flag and keep the words they do not know |
| floppy | Mac ROM | an ADF on SCSI ID 4 boots: its boot block loads bench/fdhw (drive lines, index, WORDSYNC DMA reads, DMA write, read back through trackdisk.device; then TD_EJECT and ColdReboot); Workbench runs C:Floppy and bench/fdtest (trackdisk.device commands on DF0:, DOS on DF1:), the disk written back to its ADF file on the volume, Floppy ... BOOT: the kept image boots after the ColdReboot; every check ok, no [alert]/[exc] |
| fdmenu | Mac ROM | Early Startup Control ▸ Hardware Options ▸ Floppy Options...: 4 Drives; DF0: Image File...: the picker finds 2 files in Folder Floppies (DH0: hw.adf, bench/fdhw mode 3; the HFS boot partition's Floppies:blank.adf, made with hfsutils), 3 with Subdirectories (Floppies/Games/sub.adf), 4 with Whole Disk (far.adf); hw.adf chosen; DF1: Image File... searches the Whole Disk again and takes blank.adf; Save (the search choice in the settings block, checked afterwards); after Boot: 4 drives, DF0: boots and runs the hardware test, restarts with the modified disk, which goes back into hw.adf in place (checked in the file afterwards) and boots again; Workbench |
| hdf | Mac ROM | DH0:HDF holds boot.hdf (one FFS partition) and rdb.hdf (Rigid Disk Block: an FFS partition, a PFS3 partition and an SFS partition, with pfs3aio 19.2 and SmartFilesystem 1.279 in its LoadSegBlocks; rdbtool of amitools), the HFS boot partition's HDF holds mac.hdf, written into the holes of a full volume (more than 3 extents: the extents overflow file; out/hfscat_test gives its blocks); Early Startup Control, Hardware Options, Hard Disk Options...: Disk 1-3 from the file picker, Boot Device Disk 1, Save, Boot; after the ColdReboot units 16-18 with DH1:, RDH0:, PDH0:, SDH0: and DH2:, the system starts from boot.hdf, whose Startup-Sequence writes to RDH0:, formats PDH0: and SDH0: and writes to them, and writes to the image on HFS; a second Mac startup does the same from the saved record; on the host the files hold what was written (xdftool through the volume, hfsutils through the HFS partition, whose changed blocks all lie inside mac.hdf); a third start with Disk 3 write protected changes no block of the HFS partition |
| folder | Mac ROM | mount entries FD1: to FD4: (folderfs/install.py) on drawers of an FFS volume, of a PFS3 and an SFS partition (an image file with a Rigid Disk Block, formatted in the run) and of an HFS volume (the filesystem handler with WRITE): through each Copy SYS:C ALL CLONE, Rename, Delete, Protect, Filenote and MakeDir; the tree read through the folder disk (bench/fstest TREE: names, CRC-32, sizes, protection bits, dates, comments) equals the tree read through the drawer's own path, and its files equal SYS:C with the changes; List of FDn:/ fails, FD1:C// lists the root, Info shows the four volumes; bench/fstest NOTIFY and 150 random operations (STRESS) give through each folder disk what they give on a drawer next to it (FFS sends no notification for a drawer; no mismatch on HFS); on the host the FFS drawer holds the changes and fsck_hfs finds the HFS volume clean; a second Mac startup with the system folder DH0:Folders/Sys in the drives record: device node FD0 at boot priority 3, the folder's Startup-Sequence runs, Workbench with Mac.card, SYS:folder.txt written into the drawer |
| sysfolder | Mac ROM | DH0:Storage holds the system folders WB31 (the volume's own system), Mini (a Startup-Sequence and one command) and, with TEST_ADVSP, CWB-ADVSP; Early Startup Control, Hardware Options, Hard Disk Options..., System Folder, Folder...: the picker "System Folders" lists them; Mini, Use, Profiles..., Save As "mini"; System Folder WB31, Save, Boot: after the ColdReboot the device node FD0 on DH0:Storage/WB31, the folder's Startup-Sequence, Workbench, SYS:folder.txt written into the drawer; a Mac startup with key 1 held: profile 1, Mini's Startup-Sequence; a boot disk without the folder filesystem: C:SystemFolder (amiga/sysfolder_install.py) assigns the system to Storage/WB31 and goes on in its Startup-Sequence, Workbench; the folder's own Startup-Sequence calls C:SystemFolder too, which writes nothing both times (SYS:SystemFolder.out empty); with TEST_ADVSP: ClassicWB from Storage/CWB-ADVSP (its S:User-Startup runs; its desktop: the screen below the title bar the same for 45 s, 4 colours or more); with TEST_OS39: a copy of that volume with every object of its root moved into Storage/OS39 as the only AmigaDOS disk, OS 3.9 from the folder, checked the same way; no [alert]/[exc] |
| macfolder | Mac ROM | a boot disk with an HFS partition of 16 MB (make out/HD00_512-hfs16.hda); first start from DH0: with MAC0: writable (cdfs/install.py --write): S:User-Startup copies the system into MAC0:Storage/WB31 (Copy SYS: ALL CLONE); second start: Early Startup Control, Hardware Options, Hard Disk Options..., System Folder, Folder...: the picker lists WB31 of Mac:Storage; Use, Save, Boot: after the ColdReboot the device node MAC0 on the filesystem handler from the boot disk (module 3) and FD0 on MAC0:Storage/WB31, the folder's Startup-Sequence, Workbench with Mac.card, SYS:folder.txt written; third start: a Mac startup, the folder from the saved record; on the host folder.txt is in the folder (hfsutils), not on DH0:, and fsck_hfs finds the HFS volume clean; no [alert]/[exc] |
| ghost | Mac ROM | a boot image with faked capabilities (no serial port, no video chip, no sound chip; S2FLAGS=-DCAPS_FAKE=...): Serial Options... ghosted (its click opens nothing), Hardware Options shows Picasso96 Enabled ghosted and Automatic (Disabled) chosen, the Paula levels but Disabled ghosted, the click on Enabled refused; Use, Boot: Mac.card off after the ColdReboot |
| auto | Mac ROM | a settings block written as if saved on another machine (all manual, Picasso96 Enabled, 512 MB fast RAM limit, 1024x768 Display Mode, Paula Maximum): stage 2 takes memory and display mode back to Automatic (mask $0A; with $3000, MIDI Clock and Paula Serial, and $4000, Display Updates, which a version 4 block does not hold); the menu shows Automatic (AGA), (Enabled), (Mac Default), (Maximum); Joystick Layer Enabled, Use, Optimal Settings, Boot: after the ColdReboot the layer is off, fast RAM all and every frame drawn; then a block of a later version than stage 2 knows (CFG_VERSION + 1, an unknown setting in [57]/[58]) with Display Updates Every Second Frame ([14] bit 16): read as its own version, mask $0A, the cartridge draws every second frame, Workbench |
| profiles | Mac ROM | Joystick Options Layer Enabled, Use; Hardware Options Display Updates Every Second Frame, Use; Profiles...: Save As "game" and "gamex", Delete profile 2, Rename profile 1 to "games"; Optimal Settings, Boot: layer off, every frame drawn; a new qemu run on the same disk with key 1 held through the countdown: profile 1 in effect without the menu, layer on, every second frame drawn |
| paula | Mac ROM | one boot per Paula level (settings block written by the test): bench/paulatest with the WAV capture; Disabled silent on the left, Minimum/Standard/Maximum at 554.2 Hz (2 %) with the high-frequency ratio falling from level to level; each level's CPU cost from the cartridge log; segment F, channel 0 at period 80 (below the real chip's DMA limit of 124): 150 buffer ends timed by ReadEClock at 44336 samples/s (10 %) at every level, 692.8 Hz (2 %) in the WAV at Minimum/Standard/Maximum. The WAV checks leave out runs of 20 or more equal samples (qemu's WAV gaps on a loaded host) and the Mac's startup sounds (on both channels) |
| fpu | Mac ROM | stage 2: FRESTORE of a null frame, then FSAVE: a null frame ("[s2] FPU reset state: FSAVE frame 00000000"), as on a 68040 |
| traps | Mac ROM | bench/traptest: VBR 0, then "move.w $DFF006,$3FC.w" (a custom-page read, trapped on VBR 0, and a write into page 0, trapped again): the IPL after it is the one before it (0); then BPLCON0 with LACE: VPOSR LOF takes both values; a trapped custom-register write at IPL 7 writes at most 60 bytes below sp (its format 7 frame); CIA-B timer B one-shot: TB seen in ICR, gone at the next read; a level 6 handler written at $78, CIA-B TB with its interrupt on: entered once at IPL 6 (SR $2600), autovector frame with vector offset $78 and the SR of IPL 0; CIA-B TB polled at IPL 6 in ICR and at IPL 7 in INTREQR: seen (vecs.c cia_live); at IPL 7 a CIA-B TB one-shot from $6000 polled after 52 ms without a CIA read: found below $3000 before its underflow (vecs.c cia_count, CIA_STEP); the fault contract's cases (chip.c acc_fault_c), each by its bytes: MOVE16 into the custom page (COLOR24-31) and page 0 (vectors 252-255), TAS on each, a long written at $DFEFFE (its second half in the custom page), TAS on the custom page on VBR 0, MOVEM.W of CIA-B ICR on VBR 0 at IPL 6 (TB seen, gone at the next read); the M bit: the extension's check at the start right (diag.h D_MBIT_SELF 1), and in user mode on a chip RAM page through the collector (cart/chip.c chip_mod_pages, D_FN_MOD_PAGES): M clear after a read 16 of 16 times, set after a read then a write 16 of 16; Line-A sites (cartridge.md "Line-A sites"): eight writes of the program made sites through diag.h D_FN_ALINE, each right by the cells it wrote in user mode (BLTAFWM word with N and Z of the CCR, BLTCPT long, INTENA off by d16(An) and on by abs.l through custom_write, BLTBPT immediate long, BLTALWM from an address register, BLTAFWM and BLTBPT from a d16(As) source with N of the CCR), the first into RAM and in supervisor mode, D_ALINE_N grown by at least the first six's nine writes (Kickstart's sites run in interrupts meanwhile), on VBR 0 (slot $28 guarded) the first again and another A-line word passed on to the handler at $28, the sites put back; CIA-B's TOD read HI, MID, LO across 16 carries into TODMID on the Amiga table and on VBR 0 at IPL 5 and on VBR 0 at IPL 7: no value below the one before (the 8520's read latch, vecs.c tod_hi); at task level SERPER written, then 50 frames counted (no SCC interrupt storm with the console on channel B); Workbench, no [alert]/[exc] |
| cpu | -kernel | bench/cputest from S:User-Startup: MOVE from SR in user mode, 68000 RTE after a format error (entered through vector 14: qemu's RTE takes any format), vectors written at VBR (TRAP #15, level 4), an A-line word that is no Line-A site reaches the handler written at $28(VBR) with the frame's PC at the word (cart/cart.S aline_hook passes it on), every check ok, no [alert]/[exc] |
| cpumenu | Mac ROM | Early Startup Control ▸ CPU Options...: 68000 (CPU Caches and 68000 Compatibility follow on Automatic), Use, Boot: the settings line, AttnFlags $8000 set by the cartridge, and "cputest INFO REBOOT" on Workbench reports AttnFlags with no CPU or FPU bit and CacheControl with no cache on, then ColdReboot once the mouse button (pressed by the test at that line) is held, at most 10 s later (a press that came after the reboot had begun was seen by neither boot); with the button held the menu opens again: CPU Automatic (68040), Use, Boot: the CPU equipped with Copyback, AttnFlags of a 68040 and both caches on |
| lib040 | -kernel | two runs on copies of the test volume, each with C:HWProbe `FPU` from S:User-Startup (docs/memory.md "Programs that take the MMU"). LIBS:68040.library 44.2 (OS 3.9 CD, OS-Version3.9/Extras/Libs; sha256 f8334ed9…, the same file as OS 3.5's; read from the raw image OS39_CD): the heartbeat's `mmuprobe 01` (its probe answered once), no `[mmu] not started`, FPU.txt "68040.library: version 44.2". MMULib's 68040.library 47.1 and mmu.library (MMULib.lha, MMULIB_LHA) and C:OpenMMU (OpenLibrary of mmu.library, made by the test): `[mmu] not started` for both, the heartbeat's `mmuref 02`, the recoverable alert on screen 3 s after each (only colours 1,1,1 and 15,10,2 in the screendump; its three lines read back with Kickstart's topaz 8: the module's IdString up to its first `)`, then cart/vecs.c ires_txt's two lines, nothing else inside the box), FPU.txt "68040.library: not loaded". Both: the Workbench up, no [alert]/[exc] |
| midi | Mac ROM | stage 2 measures no TRxC clock on qemu's SCC; Serial Options shows MIDI Clock Automatic (None) and Paula Serial Automatic (Modem Port); MIDI Clock 1 MHz, Save, Boot; after the ColdReboot serial.device has the clock for both ports and sertest_host.py scenario midi passes (31250 accepted, 30000 refused, 2048 bytes each way and MIDI messages at 31250: qemu ignores the clock source, so the data path at the nominal rate); the saved block is version 5 and the next Mac startup hands the setting over |
| paulaser | Mac ROM | bench/paulaser (Paula's serial registers on the modem port) against bench/paulaser_host.py, with a version 5 settings block that sets MIDI Clock 1 MHz: polled SERDAT/SERDATR at 9600, 1024 bytes in through the RBF interrupt (CRC-32) and echoed through the TBE interrupt, ADKCON UARTBRK on WR5, SERPER 112 in MIDI mode with a MIDI stream echoed, 100 bytes into the 64-character queue (the rest lost, OVRUN) |
| camd | Mac ROM | amiga/midi_install.py (camd.library 40.5, DEVS:Midi/macmidi), MIDI Clock 1 MHz in a version 5 settings block; bench/camdtest against bench/camdtest_host.py: plain interface (note on, note off and SysEx out, a note on in), MIDI Timepiece (smart routing mode at the first open; $F5 port selection with the status byte again after a change; input from ports 1 and 3 into separate links, a timing clock included) |
| print | Mac ROM | amiga/printer_prefs.py (ImagewriterII, serial port, unit 0); `Copy S:print.txt PRT:` with ANSI sequences: the host receives the driver's initialisation (ESC c ESC l0 ESC A), underline (ESC X / ESC Y), bold (ESC ! / ESC ") and the text |
| xfer | Mac ROM | C-Kermit 5A on the Amiga: 6 KB to the host (bench/kermit_rx.py; the host's C-Kermit 9.0.302 refuses received files on macOS) and 6 KB from the host's C-Kermit over a raw TCP socket; both files equal |
| slip | Mac ROM | net/slip_install.py --test (AmiTCP/IP 3.0b2, rhslip.device, unit 0 at 38400): ping -c 3 to the far end played by bench/slip_peer.py; 3 of 3 answered in SYS:slip-ping.txt |
| cdinstall | Mac ROM, CD | the install CD (mkcd.py: the test volume as Workbench 3.1 and install system) at SCSI ID 3 with an empty 512 MB disk at ID 0: Install DISK=0 SYSTEMS=1 from S:User-Startup returns 0 (on SER:); the disk alone then boots Workbench (SetSwitch on, DH0 on unit 0), no [alert]/[exc] |
| cdgui | Mac ROM, CD | the same CD with the installer from WBStartup: its window = tests/ref/cdgui.ppm.gz; Install..., Install in the requester; the last requester = tests/ref/cdgui_done.ppm.gz; the disk alone boots Workbench |
| cdfs | -kernel, CD | CD0: on the filesystem handler: an ISO 9660 disc with Joliet names made by hdiutil (a tree with long and accented names, a directory nine levels deep, files around the sector size) read in full by bench/fstest TREE, names and CRC-32 equal to the host's tree; a second disc and an HFS disc (hfsutils) after medium changes through the monitor; a Mac volume read and a write to it refused (error 214) without the WRITE option; then ACTION_DIE to CD0:'s handler (bench/fstest DIE), the HFS disc read again on the handler the next use starts, and a medium change to the first disc followed |
| macvol | -kernel | an HFS+ volume made by hdiutil (Apple partition map) read with names, CRC-32 and the resource fork equal to the host's tree; an HFS volume (hfsutils) with the WRITE option: StartNotify on a file and on its directory (bench/fstest NOTIFY), Copy SYS:C ALL CLONE to it and back equal in content, dates and protection bits, Protect, Filenote (a comment; "TEXT/ttxt" sets type and creator, seen by hfsutils), Rename, a resource fork written as "Sort.rsrc", Relabel, then 600 random operations (bench/fstest STRESS) without a mismatch; on the host fsck_hfs finds the volume clean (a host whose fsck_hfs dies by a signal on a one-file control volume made by hfsutils too, as macOS 27.0.1's does on every HFS volume with a file: not used, and the result says so) and macfs/host/fstool reads the manifest's objects back equal |
| windows | -kernel | bench/wintest: a 5-line hires bar whose DIWHIGH window ends at line $23, then a lores view in a second window (lines $2A-$121): the view fills the screen (green at the centre and the sides); past line 255: WAIT $FF07 then WAIT $FE,$DF (passed at once) and colour 1 blue, WAIT $FF,$DF then WAIT $10,$07 (line $110) and colour 1 magenta, both at the bottom of the screen; then a frame whose window stop lies below its start (DIWSTRT $2C81, DIWSTOP $2C21, DIWHIGH $0100: stop $021, start $081), open to the line's end: yellow at the centre and at x 600; then a wrapped window closed between $A1 and $C0 (DIWSTRT $2CC1, DIWSTOP $2CA1, DIWHIGH $0100) with sprite DMA on, sprite 0 at H $B0 in the closed part and sprite 1 at H $E0 in the open part (16 pixels of colour 17, red, lines $40-$4F): colour 0 at sprite 0's place and in the closed part, red at sprite 1's, yellow beside it (sprites clipped to the window, cart/sprite.c spr_pixels); then two copper gradients on colours 0 and 1 of a one-plane lores view (lines $2C-$12B, left half colour 1, right half colour 0; cart/vecs.c xm_build): 192 colours, every row of the Mac screen at x 160 and 480 in its line's exact colours (the frame CLUT), and 512 colours, more than the CLUT holds, every row in its line's colours through the RGB332 CLUT; each marker line is written before its list is set, so that the renderer's "[vecs] frame" line does not fall into it; no [alert]/[exc] |
| vbr0 | -kernel | bench/vbrtest installed as C:WHDLoad: after a write into page 0 above the vectors, its MOVEC to VBR is rerouted (control register $FFF), MOVEC 0 to VBR then VBR read back gives 0 with the CPU on the cartridge's table, a TRAP #0 with its handler at $80 and the supervisor stack at $600 is taken, an A-line word reaches the handler written at $28 (passed on by cart/cart.S aline_hook), VBR set back; Workbench, no [alert]/[exc] |
| speed | -kernel | qemu -icount shift=5,sleep=off (SPEED_ICOUNT; empty: the host clock): `HWProbe SPEED WRITE FORCE UNIT=2 ICON=52,72` from S:User-Startup; all 15 write forms right; the line "c2p shortcut, Mac screen": every row as the program's own c2p gave it, for the call from user and from supervisor mode, and the third picture apart from the first in more than half the rows (docs/cartridge.md "c2p shortcut"); each value of S:Probe/Speed.txt (docs/diagnostics.md "Speed set") within 15 % (SPEED_MARGIN) of tests/ref/speed.txt, SPEED_HOST_ITEMS of this host's tests/ref/speed-<arch>.txt: a cost above, a rate below fails; a reference of another qemu build is not compared ("Pinned versions"); out/tests/speed/compare.txt holds both columns and both commits; out/tests/speed/sites.txt the site list of the writes trapped since the start (tests/sites.py) |
| fullcheck | Mac ROM | Early Startup Control ▸ Full Check..., Restart: the Mac restarts, stage 2 runs the Mac part, AmigaOS starts and S:User-Startup's `HWProbe VALIDATE PENDING` the AmigaOS part; both parts' items in Full check.txt (reports.py --summary, 14 Mac and 38 AmigaOS items with their expected status), the one-shot flag cleared |
| validate | Mac ROM | F held: the Mac part; `HWProbe VALIDATE PENDING KEYS=20 WRITE POWEROFF` with F11 and Shift sent: F11, key-up loss and the scratch write test pass, left-only 440 Hz and right-only 880 Hz on qemu's WAV output (±10 %), qemu ends (soft power off) |
| hwtest | Mac ROM | D held: the hardware test; Hardware test.txt with 33 items passing ("FPU functions (FPSP)" among them: the F-line vector in the ROM), the tones per channel on the WAV output, a key restarts the Mac (a second stage 2 start) |
| aros | Mac ROM | the public build's ROM: `make O=out/aros KSROM=rom/aros/aros-rom.bin` (the build without cart/ks.rom: the AROS ROM of rom/aros/, its extension image at $E00000; out/aros/rom.sel names both), the test volume at SCSI ID 1: AROS runs its Startup-Sequence; each system requester (IPrefs's screen resets: 2 or 3; centred, its active title bar found in a screendump) answered with Left Amiga (F11) + B held 300 ms, the negative gadget; AROS's Workbook with no window, screen = tests/ref/aros.ppm.gz (1 %, 28 rows of title bar masked: memory figures), no [alert]/[exc]; the detail gives the requesters and the VERTB drops (analysis/aros-rom.md) |
| ramfree | Mac ROM, -kernel | free RAM at the desktop of five images, each booted with 64 MB (Q.MEM) and chip RAM Automatic: rom (the single image as in wb_rom), bench (-kernel, as in wb_bench), release (make RELEASE=1, as in release; HWProbe and the scripts written into its Amiga partition after the trace scan), aros (the AROS ROM, as in aros, its requesters answered), macfs (rom with cdfs/install.py and diskimage/install.py: L:MacFileSystem on CD0, MAC0-MAC3 and ICD0, all Activate = 1). S:User-Startup runs S:RamFree in the background: `HWProbe WAITTASK Workbench` (cart/bootlog.c waits for the same process; the AROS ROM's Workbook runs as a process "Workbench" too), 20 s, `HWProbe SYSTEM` and `SOFTWARE`, then "ramfree done" (HWProbe ECHO on the extension's console; Echo >SER: for the release build). From S:Probe/System.txt ("Free: chip ... fast ... (largest ...)", exec AvailMem): free chip, free fast, largest fast block per image against tests/ref/ram.txt; a value below its reference by more than the reference's spread fails, a rise passes; an image with such a value boots again, three boots at most, and its largest values count (boots differ now and then by 512 bytes of free fast RAM that stay taken, the allocation order at the desktop: rom, bench and macfs once each in the 55 reference and test boots of 2026-12-11, which three reference runs need not show). --update-refs runs each image three times and stores per value the smallest and the spread (largest - smallest), with "# mem:" (a run with another --mem is not compared). out/tests/ramfree/ram.txt: this run against the reference; out/tests/ramfree/<image><run>/System.txt and Software.txt: the reports (memory lists, tasks with their stacks, libraries, residents, fragmentation). The figures include what the measurement itself holds: HWProbe (284,508 bytes of code), the background shell and its script; the same in every image |
| records | -kernel | amiga/install.py on the test volume: C:LoadRecords and its line in S:Startup-Sequence, once, right after `Assign >NIL: ENV: RAM:ENV`; ENVARC:Records with a comment line, three records (a key in double quotes, names and values in other case with runs of spaces, a CR LF line end) and a line with an unknown value: after the boot the extension's console has `Not taken: ENV:Records line 5 (unknown value "Every Third Frame" of Display Updates (Every Frame, Every Second Frame))` and no other such line; `HWProbe RECORDS` (S:Probe/Records.txt): 3 records from 5 lines, 1 line not taken, each record as written in Hardware Options' words; S:User-Startup then writes an ENV:Records of one record and runs C:LoadRecords again: Records2.txt lists that one (the table replaced); no "aosmac" in C:LoadRecords; Workbench, no [alert]/[exc] |

qemu: the project's build, `sh tests/build_qemu.sh [PREFIX]`: qemu 11.1.2 with the patches of tests/ (list
in the script's header) in PREFIX/bin/qemu-system-m68k, one build per host architecture (the default
PREFIX per architecture: the script's header). tests/qemu.py runs it when it exists; the QEMU environment variable overrides it. tests/qemu-m68k-fsave.patch (test fpu): stock qemu writes an idle FSAVE frame in the
FPU reset state; exec then stores the FPU registers at every task switch of every task, and the ROM
FastFileSystem's 512-byte coroutine stacks overflow: access faults at $FAEA60, $FAEA12 or $FAAB14 in
the task "DH0" (8 of 18 boots with file activity; 0 of 36 with the patch).
tests/qemu-m68k-movec-68040.patch: WHDLoad's CPU probe. tests/qemu-macfb-dafb-base.patch: the DAFB video
base registers move the displayed picture (Mac.card SetPanning, bench/p96swap). tests/qemu-darwin-poll.patch (optional, macOS
hosts): the main loop waits in whole milliseconds there, so the VIA1 tick reaches the guest at about
22 % of its 3916.8 Hz; with the patch 97 %. tests/qemu-scsi-daynaport.patch: device scsi-daynaport
(net/). tests/qemu-bluescsi-toolbox.patch: the BlueSCSI Toolbox commands (bench/hwprobe SCSI).
tests/qemu-esp-pdma-stall.patch (test pdmafault): `-global sysbus-esp.pdma-stall=N` makes the 53C96 stop filling or
emptying its FIFO for 2 ms (pdma-stall-us) after every N bytes of pseudo-DMA data, and a pseudo-DMA access the FIFO
cannot serve ends in a bus error that moves nothing (MEMTX_DECODE_ERROR: SSW ATC = 0), as the Quadra's port does
after its timeout; off (0) the device is stock qemu's. It also builds the SSW of a bus error from 0: stock qemu ORs
its bits into the previous access fault's SSW, so a bus error after an ATC fault read as an ATC fault.
tests/qemu-m68k-tlb-modified.patch (test traps): a read through a page whose descriptor has M clear enters the page
into qemu's TLB without write permission, so the first write after it walks the tables again and sets M, as the
68040 does (stock qemu set no M there: issue 3486; the extension's check at the start logged "after a write:
clear", traptest 0 of 16).

Host: a run without a WAV capture uses qemu's audio backend none (tests/qemu.py; QEMU_AUDIODEV=coreaudio
for audible runs), so no run depends on the host's audio output. With the coreaudio backend and an output
device that does not play (the host in a dark wake, its display the output device; qemu prints
"coreaudio: Could not resume playback") the Mac ROM does not reach stage 2 (0 of 7 starts). The suite is to
run on a host that is awake: a system sleep freezes the runs, and in a dark wake (`pmset -g log`) with the
CPU limited (`pmset -g therm`: CPU_Speed_Limit 27) qemu runs at about a third of its speed (wb_bench 88 s
against 32 s) and tests end at their time limits (fdmenu: the Whole Disk search stops after its 10 s with 3
of 4 files, on the sources before a change as well). tests/run.py holds `caffeinate -i -s` while it runs,
so the host does not go to sleep during a suite.

The qemu helpers (start with -display cocoa, monitor kept busy with 'info status' every 0.3 s,
screendump and PPM comparison, pointer placement, key and mouse input, log waiting, stop) are in
tests/qemu.py. A failed test runs once more (--retries); the failed run's
files stay in out/tests/<test>.run1/. A Mac ROM test that still fails with no stage 2 line ("[s2]")
in any of its serial logs (A.log and B.log, its runs' subfolders included; a test that stops before
qemu writes one is a FAIL) is reported as START: the Mac ROM did not start the boot image (happy Mac, or a
qemu "DOUBLE MMU FAULT" in the Mac ROM). The summary counts these apart from the failures, and the
exit status counts both (the release test prints nothing on the serial port and stays FAIL). Every qemu
start begins in 24-bit mode (PRAM $8A is 0), so the gate restarts the Mac once into 32-bit addressing,
through ReStart ($0A) at interrupt level 7; through ROMBase+$90 at level 0, 13 of 560 starts stop at the
happy Mac.
--update-refs stores new reference screens, the speed values (with the commit and qemu build: speed.txt,
and this host's speed-<arch>.txt with the host-dependent values) and the free RAM of test ramfree (tests/ref/ram.txt,
with the commit and the RAM size), only from a run with every pin matching.

Layout test: `make layouttest TEST_HDF=<hdf>` (= python3 -I tests/layout.py) runs tests of the suite (--only,
serial by default) on cartridges with perturbed memory layouts: base, N bytes of code in cart/vecs.c, and an
N-byte array at the end of the cartridge's .bss, N = 16, 32, 64, 4096 (--pads). Each layout is built and
tested in its own copy of boot/ (out/layout/<layout>/); out/layout/summary.txt holds the result and the
addresses of cart_data, vbr_tab, istack and cart_bss_end per layout. A result that differs between layouts
points at a memory fault (a variable on a write-protected page, a stack running into its neighbour, a read
of memory never written) rather than at timing.

Python writes: `python3 -I tests/pyio.py --hdf <hdf> [part ...]` checks the image build's volume writes done in
Python (PLAN.md "Preview release" step 3) against the host programs they replace; out/tests/pyio holds its
volumes (--keep keeps them). Part install: amiga/install.py, p96/install.py and cdfs/install.py write through
amitools' Python modules in their own process (amivol.py; a python without amitools, such as macOS's
/usr/bin/python3 3.9, starts the script again under the amitools venv's). They run, as mkcd.py add_tools runs
them, on copies of the test volume and of the wb31.hdf beside it (the first install: Picasso96 drawers made,
picture.datatype.old), once through their command lines with no xdftool or icontool on PATH and XDFTOOL,
ICONTOOL naming a missing file, once through their install() with every operation an xdftool or icontool run,
as before. Both volumes hold the same files byte for byte (protection bits and comments too), the same free
blocks, and every block equal apart from the dates and checksums of header blocks (amivol.py starts each
search for free blocks where a fresh open does, as every xdftool run did); xdftool fsck finds the volume
clean. Needs `make shutdown floppy p96 macfs` (tests/run.py's build). Part hfs: the boot disk's HFS volume
(mkimage.py hfs_volume) is written by hfswrite.py inside the process, laid out as libhfs formats a volume and
hcopy fills it (the B-trees, then the files in order, each in one extent: the report files' blocks and
"Loader" where hfsutils put them); filStBlk stays 0 and the last allocation block free. It is checked
against the same files written by hfsutils (hformat, hcopy -r, hattrib, as mkimage.py did before): fsck_hfs
-n finds the partition of out/HD00_512.hda and the Python volume clean; hls lists the same files, IDs,
types, creators, flags and sizes on all three; hcopy reads every file back as written; the two volumes
differ only in the master directory block, its copy and the catalog; catalog nodes of 512 bytes; the report
table equal. This host's fsck_hfs (macOS 27.0.1, hfs-751) dies on HFS volumes holding a file, so fsck.hfs of
Ubuntu 24.04's hfsprogs (Apple's fsck_hfs 540.1, ported) runs in a container (docker, image built once);
it finds hfsutils' own volume not clean ("Reserved fields in the catalog record have incorrect data":
filStBlk). Needs `make` and hfsutils (test time only).

Model test bed: `python3 -I tests/models.py [--sys <Mac OS disk>] [--hdf <hdf>] [--db]` boots the image on every
68k Mac ROM in qemu's q800 machine and on every 68k Mac set of MAME 0.289 (tests/models_mame.lua reads
the status long and takes the screens), three at a time in visible windows, with the report table's
flag set (Mac profile at every start). It records how far each run gets (ROM, stage 1, stage 2,
message, returned to the ROM, takeover, Kickstart, Workbench), a screen per status change, the Mac
profile, and whether the Mac OS disk at the next SCSI ID starts after the return. Output:
out/models/summary.md, out/models/sheet.png and out/models/<run>/; --db writes the Mac profiles as
emulated data into the project's machine database (tests/models.py DB). MAME ROM sets: MAME_ROMPATH (the non-merged sets of the Mac
drivers, device ROMs included).

Build checks: `make hfscat-test` (part of the suite's build) runs drives/hfscat.h on the host
(tests/hfscat_test.c) against a volume made by hfsutils (tests/hfscat_test.py): 30 drawers of 40 files
written so that the catalog file has more than 3 extents, and HDF/big.hdf written into the holes of the
full volume (more than 3 extents); every file is found by its path and read through the extents overflow
file with its size and CRC-32 equal to the file written.
net/chkops.py checks every compiled binary (cartridge, stage 2, Mac.card, macfs, the net and
bench programs), in the functions of its symbol table only, for the m68k-elf-gcc 16.2 -O2 auto-increment
miscompile (net/chkautoinc.py) and for MOVE16, TAS, CAS, CAS2, ILLEGAL and gcc's TRAP #7; the cartridge
also for FPU instructions (--fpu). A test program's deliberate instruction is accepted in its function only
(--allow: crashtest child_illegal ILLEGAL, the hardware test t_cpu CAS). Switch tables (after gcc's dispatch
"jmp (2,pc,Xn.w)") are not read as code: a table ends at the nearest address a branch or one of its entries
reaches, and the code after it is decoded from there. Self tests: `make chkautoinc-test` (part of the
suite's build): a table word $2060 ("movea.l -(a0),a0") is not reported, the same pattern in real code is;
net/test_chkops.py: one function per rule is reported, a RomTag word $4AFC in data is not. The cartridge
build prints its room (cart/link.ld cart_room): the bytes the end of the crash record can still move before
the pages at $BFF000 and vbr_tab reach $F4DC00: 43,280 bytes (RELEASE=1: 64,784), after the renderer's tables
moved to exec memory (cart/vecs.c rnd_alloc; 4,512 and 27,296 before) and the Hardware Diagnostic and the
file search into the menu module (docs/bootmenu.md; 12,464 and 11,776 bytes of it), against make layouttest's floor of 4,096 (its text4096 and bss4096 layouts). The rest of vbr_tab's last page up to $F4DC00 (3 KB) holds .hibss
(cart/vecs.h HIBSS): zeroed buffers outside the image, which take none of the room.

Kickstart sites check: `python3 -I tests/kssites.py --check` makes the site tables (as C tables) a second time with
m68k-elf-objdump 2.47 in place of tests/m68kdis.py, the image build's Python 68040 disassembler (a port of binutils
2.47 opcodes/m68k-dis.c with its m68k-opc.c table, printing what objdump -D prints): the tables and the --list are
identical, and at every address either run decoded (14459 on 40.063) the length, mnemonic and operands are the same.

ROM-free check: `python3 -I tests/romfree.py` builds cart.bin with the reference 40.063 (cart/ks.rom, sha256 of
tests/pins.py) in out/romfree/ks and with the AROS ROM selected in out/romfree/aros: the two must be byte for byte
the same, with the ROM data area (cartridge.md "ROM data") zeros; mkimage.py's ROM data of 40.063 have sites, the
AROS ROM's none. About 30 s.

## Bench

The same image on qemu with the real ROM:

    qemu-system-m68k -M q800 -m 32 -bios "<Quadra 800 ROM F1ACAD13>" \
      -device scsi-hd,scsi-id=0,drive=hd0 -drive if=none,id=hd0,file=out/HD00_512.hda,format=raw,snapshot=on \
      -serial file:A.log -serial file:B.log -display cocoa

On the -kernel bench (`-kernel out/vecs.elf`, no Mac ROM, no boot settings) the chip set presented is the
build's; `-append chipset=ocs`, `chipset=ecs` or `chipset=aga` presents that one (cart/vecs.c bootinfo), as
the Early Startup Control's Chip Set entry does on a Mac.
