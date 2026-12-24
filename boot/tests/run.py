#!/usr/bin/env python3
"""run.py: build everything and run the standard checks in qemu (visible windows), each against its
expected result; summary table; exit status 1 on any failure (START results included).

usage: python3 -I tests/run.py --hdf WB.hdf [--advsp CWB.hdf] [--os39 OS39.hdf] [--kept HDF] [-j N] [--only a,b] [--no-build] [--keep] [--update-refs] [--unpinned] [--chip MB]
  --hdf          Workbench 3.1 volume image with Picasso96 2.0 (env TEST_HDF); copied, never modified
  --advsp        ClassicWB ADVSP volume image (env TEST_ADVSP): test sysfolder also starts it from a folder, test
                 extras puts the extras on it
  --os39         OS 3.9 volume image (env TEST_OS39): as --advsp
  --kept         a system's volume image whose SetPatch puts an exec.library into RAM (DEVS:"AmigaOS ROM Update";
                 env TEST_KEPT): test keptexec, on a copy
  -j N           qemu runs at the same time (default 3)
  --only         comma-separated test names (see --list)
  --update-refs  store this run's screenshots as the references (tests/ref/<ROM>/<name>.ppm.gz, cart/ks.rom's
                 folder REF_KS, for a screen that differs from tests/ref/<name>.ppm.gz or has a copy there already;
                 tests/ref/<name>.ppm.gz for a new one; store_ref) and the speed values with this checkout's
                 commit and qemu build (tests/ref/<ROM>/speed.txt; the host-dependent ones, SPEED_HOST_ITEMS, in
                 this host's tests/ref/<ROM>/speed-<arch>.txt only), and the free RAM of three runs per image
                 (tests/ref/<ROM>/ram.txt); only with every pin matching
  --unpinned     run although a pinned version differs (the start check of tests/pins.py: qemu build and
                 patches, gcc, Kickstart and Mac ROM checksums, 68040.library, Picasso96, WHDLoad); without
                 it such a run stops before the build (exit 2)
  --chip MB      every boot with MB of chip RAM (1, 2, 4, 8): the settings block's chip RAM size on the Mac ROM path,
                 qemu -append chipram=MB on the -kernel bench (CHIP below); default Automatic, 2 MB
  --retries N    runs of a failed test repeated (default 1); the detail column names the run and
                 the first failure. A failed rom test whose serial logs (A.log, B.log) have no stage 2 line is
                 reported as START (the Mac ROM did not start the boot image; release builds print nothing and
                 stay FAIL), counted apart from the failures and in the exit status
Output: out/tests/<test>/ (A.log, B.log, screenshots, cmdline.txt, qemu.txt), out/tests/summary.txt (the
pinned items first, also in out/tests/pins.txt).

Tests (rom = real Quadra 800 ROM with the boot image; bench = -kernel out/vecs.elf):
  wb_rom     rom, single image: Workbench with Mac.card (SetSwitch on), no Alert or exception, screen
             against tests/ref/wb_rom.ppm.gz, S:Boot.log on the boot partition with the console text; again
             with Picasso96 Memory + 1 MB: the status overlay on the RTG Workbench read back, put back whole
  wb_bench   bench: Workbench with Mac.card, no Alert or exception, screen against tests/ref/wb_bench
  menu       rom: Early Startup Control opened with the mouse button held (the menu module read from
             the boot disk first; the capability table as stage 2 and the cartridge filled it); Hardware Options, Picasso96 Disabled,
             Display Updates Every Second Frame, Memory Options (16 MB, Use), Use, Boot; after the ColdReboot the settings
             line says Mac.card off, a 16 MB fast RAM limit and display every second frame, the fast RAM total is 16 MB,
             and no SetSwitch follows; then a boot disk without
             the module (module table cleared) with the button held: the log line, DH0 boots
  sound      bench: bench/audtest plays a 998.6 Hz tone for 1.00 s; qemu's WAV output checked for
             pitch (2 %) and duration (15 %)
  serial     rom: bench/sertest with bench/sertest_host.py over the modem port (TCP), scenario main;
             a quarter of the characters or more taken by serial.device's receive interrupt, fewer
             interrupts than twice the characters
  joystick   bench: bench/joytest; Command-Control-J, then keypad 8/5/4/6 and Space: ReadJoyPort(1)
             shows up, down, left, right and red in turn; the CD32 pad read through its serial protocol
             (joytest clocks it as lowlevel.library does): no pad with the layer off, the pad's ID bits with
             it on, and each CD32 key (Space, keypad 0, keypad ., keypad Enter, keypad +, keypad -, P) as its
             bit there and in ReadJoyPort(1)
  multiview  rom: MultiView with an IFF ILBM picture from S:User-Startup: window with its colours on
             the screen, no Alert or exception
  chiponly   rom: Memory Options Chip Only and Picasso96 Disabled in the boot disk's settings block: fast RAM
             total 0, the renderer's tables and the copper's moves in chip RAM, MultiView's picture on the chip
             set display, no Alert or exception
  blitcheck  rom: the cross-check build (make BLITCHECK=1 O=out/blitcheck), Picasso96 Disabled: bench/blitpat (copy
             and D-only shapes against a model of the general loop), sprtest, wintest, shrtest and MultiView's picture; every
             blit a fast path takes compared with the general loop on a copy: no "[blitcheck] mismatch" line
  kickfile   rom: the other ROMs of tests/pins.py KS_ROMS from Devs/Kickstarts (kickfile/kickfile.c): changed as when built in,
             chosen in the menu, saved, kept across a ColdReboot, encrypted with rom.key; a damaged, a misplaced and a
             missing file: the alert and the built-in Kickstart
  reboot     rom: bench/reboot calls ColdReboot from S:User-Startup; the second boot reaches Workbench;
             no menu module is loaded on either start
  keptexec   rom: with --kept: SetPatch puts an exec.library into RAM and calls ColdReboot; patched there by the cartridge, its
             desktop at that start and at one more, ExecBase in RAM, no alert; the same with the CPU 68020 chosen
  sprites    bench: bench/sprtest draws all 8 sprites (DMA and manual mode, attached pairs,
             priorities, dual playfield, AGA colour banks); every display pixel of each phase and the
             CLXDAT values checked against bench/check_sprtest.py; the status overlay (Command-Control-O)
             on in phases 3 and 4: its line in the bottom 10 rows read back with Kickstart's topaz 8
             (labels, values in range), the pixels above as the model; off again in phase 4: every pixel
  shres      bench: bench/shrtest on the ECS chip set (qemu -append chipset=ecs) and on the AGA chip
             set: super-hires colour registers, sprites, border, plane limits, AGA 8 planes and 35 ns
             sprites; every pixel of the Mac screen of each phase and the CLXDAT values checked against
             bench/check_shrtest.py
  ham        bench: bench/agatest on the AGA chip set with the Mac's screen at 8 and at 24 bits: 256 colours, HAM8,
             Extra Half-Brite and HAM6 with a sprite and BPLAM; every pixel against bench/check_agatest.py
  shrgfx     bench: bench/shrgfx on the ECS chip set: a super-hires screen opened through intuition, its pens set
             with graphics.library SetRGB4 (two phases); every pixel of the Mac screen the pen of its bitmap pixel
             (the registers in ECS Denise's super-hires encoding: 40.063's own, the cartridge's for 40.068's AA
             build, cart/vecs.c patch_shrpoke)
  release    rom: make RELEASE=1 (binaries and the single image pass the trace scan, tests/scan.py), the
             image boots to Workbench (screen against tests/ref/release) with no serial output
  aosmac     rom: the image tool (aosmac/aosmac.py build) on make RELEASE=1 parts, the reference Kickstart, the
             test volume without Picasso96 (wb31.hdf beside --hdf) and Picasso96 2.0 as a drawer, as an LhA archive
             (LHa for UNIX, tests/build_lha.sh) and with a bare PATH: equal images (tests/imgcmp.py); the AROS ROM
             image; the messages of a wrong ROM, a volume without Workbench 3.1, a missing Picasso96 file; no part of
             the AROS ROM in the Kickstart image or out/HD00_512.hda, none of the Kickstart in the AROS image; the
             Kickstart image boots to Workbench (tests/ref/aosmac: an "AmigaOS" disk icon, MAC0, more than
             tests/ref/release), no serial output; AOSMAC=<executable of aosmac/freeze.py>: that executable
             instead of the source, its image equal to the source's; AOSMAC_IMAGE=<image>: an image another
             build of the tool made from the same files (the Linux executable's in a container), equal to the
             drawer image and booted instead of it
  romedit    rom: a Kickstart exported and edited (romedit.py): tests/romedittest.py, on images made there and on the
             dumps of ROMs that are there; an image of the tool whose Kickstart has one module switched off, one
             replaced and one added (aosmac.py edit) starts to the Workbench, exec's ResModules has them so
  hwprobe    rom: bench/hwprobe SYSTEM, CART, TEST, SCSI, DAFB and DISPLAY50 reports in S:Probe
  profile    rom: P held during the stage 2 countdown: Mac profile.txt/.bin on the HFS partition
  crash      rom: bench/crashtest: six crash report entries (four at once, one an access fault loop given
             up; one after 10 s; one at the next start), on a report table of a later version (longer header
             and entries)
  diag       rom: Early Startup Control, Hardware Diagnostic...: Diagnostics.txt/.bin on the HFS partition
  snapshot   rom: HWProbe SOFTWARE, REPORTS, SNAPSHOT, PROFILE: S:Probe and Snapshot.txt on the HFS partition,
             on a report table of a later version (its unknown words kept)
  floppy     rom: boot block of an ADF on SCSI ID 4 runs bench/fdhw (drive lines, disk DMA reads and
             writes); then C:Floppy, bench/fdtest (trackdisk.device commands, DOS on DF1:), the disk
             written back to its file, Floppy ... BOOT: the kept image boots after the ColdReboot
  cdfs       bench: CD0: on the filesystem handler (macfs/): an ISO 9660 disc with Joliet names made by
             hdiutil read in full (bench/fstest TREE, checksums against the host's tree), a second disc and
             an HFS disc after medium changes, a Mac volume read and its write refused without WRITE; the
             ISO 9660 back end (L:MacFileSystem.iso) loaded for an ISO 9660 disc and unloaded without one
  macvol     bench: an HFS+ volume made by hdiutil read with its resource fork; an HFS volume with the WRITE
             option: Copy ALL CLONE both ways, Protect, Filenote, Rename, 600 random operations
             (bench/fstest STRESS); fsck_hfs, hfsutils and macfs/host/fstool on the image afterwards; the
             HFS+ back end (L:MacFileSystem.hfsplus) unloaded with its volume, and without the file no volume
  toolbox    bench: the shared folder of a BlueSCSI as the volume shared: (toolboxfs/) on the drive the system runs
             from: read in full, copied in, out and into itself while the system copies on the same drive, two files
             open at once, 400 random operations (bench/fstest SHARE), drawers of 100 and more files, what is refused,
             a full card, the requester for a file not saved, an older firmware, a read error, no BlueSCSI
  cdchange   bench: cd.device's CD_EJECT on a BlueSCSI's folder of CD images (bench/cdtest CHANGE): the next image in the
             card's order, its TOC, data and volume, the interrupt of CD_ADDCHANGEINT, names over 32 characters with
             .cue files, an eject by the drive between, images of one size, a drive without the Toolbox
  saga       rom: the chip set SAGA (saga/saga.c): bench/sagatest's chunky planes on screens of 8 and 24 bits against
             computed pictures, a save state, the record Chip Set=SAGA, nothing of it with the chip set AGA
  akiko      rom: the chip set CD32 (cd32/akiko.c) with an ISO 9660 disc: bench/akitest under AmigaOS and with it off:
             registers, chunky to planar against a reference, NVRAM over a restart, rings, 40 sectors, INT2; a save
             state; absent with AGA but for a program with the record Chip Set=CD32
  cdda       rom: a disc's audio tracks (cd32/cdda.h) mixed into the Mac's sound beside Paula's tone, through cd.device
             (bench/cdtest PLAY) and Akiko (bench/akitest PLAY), in the WAV: pitch, level, position, pause, end; the
             drive's own play (setting CD Audio); a save state and an eject during a play
  netlog     bench: the network console through a DaynaPORT (scsi-daynaport, -netdev dgram) to boot/netlog.py
             while bench/fstest LINES reads a CD in 64 KB pieces with a line after each: the text received
             equals the console, no frame missing, nothing lost, the bus found held during the reads, the
             status overlay's counters once a second; crash phase (rom): bench/crashtest's six crashes received
             as crash records, each equal to its entry of Crash report.txt/.bin
  ghost      rom: faked capabilities (no serial port, no video chip; make S2FLAGS=-DCAPS_FAKE=...):
             Serial Options... ghosted, Picasso96 Enabled ghosted and its click refused, Disabled applied
  fullcheck  rom: Early Startup Control, Full Check..., Restart: the Mac restarts, the Mac part runs before
             AmigaOS, HWProbe VALIDATE PENDING the AmigaOS part; both in Full check.txt (reports.py --summary)
  validate   rom: F held: Mac part; VALIDATE PENDING WRITE POWEROFF with F11 and Shift sent: key items pass,
             tones left 440 Hz and right 880 Hz on qemu's WAV output, qemu ends (soft power off)
  hwtest     rom: D held: the hardware test without AmigaOS (hwtest/), Hardware test.txt, tones per channel,
             a key restarts the Mac
  auto       rom: a settings block from another machine (memory and display mode do not fit: Automatic),
             the resolved Automatic entries, a manual choice undone by Optimal Settings; a block of a later
             version (an unknown setting) with Display Updates Every Second Frame
  profiles   rom: Profiles page (Save As, Delete, Rename), Optimal Settings; a Mac restart with key 1
             held: profile 1 without the menu (its joystick layer and Display Updates)
  paula      rom: Paula Disabled, Minimum, Standard, Maximum (one boot each): bench/paulatest's segment A
             in qemu's WAV output (silent; 554.2 Hz; the filters' effect) and each level's CPU cost;
             segment F at period 80, below the DMA limit: 44336 samples/s (10 %) from its buffer ends
             timed by ReadEClock, 692.8 Hz (2 %) in the WAV
  midi       rom: Serial Options: MIDI Clock and Paula Serial Automatic (None, Modem Port); MIDI Clock
             1 MHz saved; after the ColdReboot bench/sertest_host.py scenario midi (31250 baud through
             the TRxC clock setting; qemu ignores the clock: the data path at the nominal rate); the
             version 5 settings block handed over at the next Mac startup
  paulaser   rom: bench/paulaser drives Paula's serial registers on the modem port (polled, TBE and RBF
             interrupts, UARTBRK, SERPER 112 as 31250 with a MIDI Clock, the 64-character queue and
             OVRUN) against bench/paulaser_host.py
  seriallink rom: the serial link over Wi-Fi: Serial Options' Wi-Fi Link Peer typed and saved, after the ColdReboot
             bench/serlink (serial.device unit 0, then Paula's serial port, on the modem port's UDP link through
             scsi-daynaport, -netdev dgram) against bench/serlink_peer.py: 32 KB each way compared, a lost,
             a repeated, a foreign and a damaged frame counted, ARP answered, 100 timed echoes; the version 8
             block handed over at the next Mac startup; then two machines linked (serlink PAIR, Kermit both ways)
             and a machine linked to another's SCC through serlink_bridge.py
  camd       rom: camd.library 40.5 and the macmidi CAMD driver (amiga/midi_install.py); bench/camdtest
             against bench/camdtest_host.py: plain interface and MIDI Timepiece ($F5 addressing)
  print      rom: printer.device with Workbench 3.1's ImagewriterII driver on the modem port: the driver's
             codes (initialisation, underline, bold) and the text at the host
  xfer       rom: null-modem file transfer with Kermit both ways (C-Kermit 5A on the Amiga, the host's
             C-Kermit), the files compared
  macether   bench: the driver of the Mac's own Ethernet port on qemu's DP83932 (net/macether.c): raw frames with
             tests/ethpeer.py beside a busy task, 400 at once, multicast, offline and online; a ColdReboot under
             traffic; AmiTCP with both drivers: lease, a file compared, 1 MB sent and received at once, also with
             every 50th frame thrown away, and without a DHCP server on the static address
  daynaport  bench: the same on daynaport.device; AmiTCP with nothing on the Ethernet port goes on to the DaynaPORT
  slip       rom: AmiTCP/IP with SLIP on the modem port (net/slip_install.py --test): ping to the far end,
             played by bench/slip_peer.py
  gui        rom: the window of the image tools (aosmac/aos68kmac.py, driven by tests/guitest.py): wrong files, the sizes,
             the two kinds of image equal to the command line's, the formats, a build ended, a file replaced only after the
             question, Kickstart files in DEVS:Kickstarts used by WHDLoad; the disk and the CD boot
  media      rom: floppy and CD images as they are (media.py): the six Workbench 3.1 disks by aosmac.py build --media,
             changed on the volume Floppies, Eject; a system's CD by its .cue by aosmac.py build --media, started by the boot floppy disk
             made from its own drawer; each driven through its own installer to a hard drive that then starts alone
  cdinstall  rom: the install CD (mkcd.py: a volume made from disks as system and install system) at
             SCSI ID 3 with an empty disk at ID 0, Install from S:User-Startup: EXTRAS=ALL (its Mac part from block 64 =
             mkimage.build_image of the same parts, its partition = the host scripts' result, the disk alone boots
             Workbench); the essential extras with one that fails, then TO= with one that needs another; three disks at once
             with two releases, Work partitions, extras of their own and START, a fourth disk untouched; twelve Workbench
             partitions on two disks; a damaged Mac Boot, a size too small and an unknown extra refused
  cdformat   rom, bench: Mac volumes and the installer's Shell form FORMAT on disks that held other data: Workbench, Work and Mac on
             one disk, FORMAT AS=MAC and AS=AMIGA on others; fsck_hfs, files written by AmigaOS and read back, the Mac volumes
             mounted by Mac OS 7.5.3 (MACOS753); drives that cannot be used refused with the reason, nothing written
  cdgui      rom: a CD with two releases without the S:User-Startup line: the installer's window from WBStartup, its pages Hard
             Drives, Partitions, Compatibility and Summary and the result (screens against tests/ref/cdgui, _drives, _partitions,
             _compat, _summary, _done): sizes refused and corrected, an edge dragged, essential extras, Ethernet, Wi-Fi
             and AmiTCP each alone, the second release as boot partition, a write error, then installed in the same window with a bar that
             grows, a Mac volume on the second disk, a third disk and one that is too small untouched; the CD again: Add Compatibility to one partition (tests/ref/cdgui_add); the disk
             alone then starts the boot partition
  extras     bench: the extras of the install CD (extras.py) put on volumes by SYS:Install/InstallExtras, on copies of a
             Workbench 3.1 made from its six disks without additions (WB31_ADFS, WB31_PRE): each and all of them equal
             to what the host's install scripts leave (files, protection bits, drawers), a second run without a change,
             from the copies an extra carries, with WHDLoad, on a full volume, after an interrupted run; AmiTCP started
             without a network driver, then with the Ethernet driver added later; the volume
             with all of them alone to its desktop; with --os39, --advsp the same on those systems
  fdmenu     rom: Early Startup Control, Floppy Options: 4 Drives, file picker (Folder, Subdirectories,
             Whole Disk; saved), DF0: an ADF of DH0:Floppies (boots, written back in place across a
             restart), DF1: an ADF of the HFS boot partition's Floppies
  hdf        rom: Early Startup Control, Hard Disk Options: image files of DH0:HDF (one FFS partition; a Rigid
             Disk Block with FFS, PFS3 and SFS partitions) and of the HFS boot partition's HDF as Disk 1-3, Boot
             Device Disk 1, saved; the system starts from the image, writes go into the files in place
             (checked on the host), the saved record is used at the next Mac startup, Write Protected
  folder     rom: folder disks (folderfs/): drawers on FFS, PFS3, SFS and HFS as FD1: to FD4:; Copy, Rename,
             Delete, Protect, Filenote through them, equal to the drawer's own path; notification and random
             operations as on the filesystem underneath; then Workbench started from a system folder
  fpu        rom: stage 2's FSAVE check: in the FPU reset state FSAVE writes a null frame, as on a
             68040 (qemu with tests/qemu-m68k-fsave.patch)
  traps      rom: bench/traptest: on VBR 0 an instruction that traps twice in the write trap leaves
             the IPL it had before (0); with BPLCON0 LACE, VPOSR LOF alternates; a trapped write
             puts no more than its 60-byte frame below sp; an ICR read clears CIA-B TB; a level 6
             handler written at $78 runs at IPL 6; CIA-B TB polled at IPL 6 (ICR) and 7
             (INTREQR) underflows; a one-shot polled after a 52 ms gap is
             seen in its window; CIA-B's TOD read across carries never below the read before (the
             8520's read latch); MOVE16 and TAS into the custom page and page 0, a long
             across the custom page's start, TAS there on VBR 0 and MOVEM.W of ICR write
             and read the bytes expected; after a
             SERPER write the program goes on (no SCC interrupt storm)
  dmahigh    bench, 8 MB of chip RAM (chipram=8; --chip 8 as well, not run with --chip 1, 2 or 4): bench/dmahigh
             takes chip blocks until one starts at $400000 or above and there blits (a plain copy, a D-only fill, a
             shifted A-B-C blit) against a model and plays a sample by Paula DMA: every D word as the model, the
             pointer cells at their 23-bit end addresses, 998.6 Hz on qemu's WAV output (20 ms windows); a level-4 handler
             there that builds a 68000 frame by hand rewritten (cart/m68k.c)
  windows    bench: bench/wintest: a DIWHIGH bar, then a view in a second window: the frame's lines on the screen's height, border below the view;
             copper WAITs past line 255 (VP at or below the line passed at once); a window whose stop
             lies below its start (DIWHIGH clears stop H8) open to the line's end; a sprite in such a
             window's closed part hidden, one in its open part shown; copper gradients of
             192 colours shown exact (frame CLUT), of 512 through RGB332; a list rewritten in
             place shows the change with COP1LC kept, also two lists switched every frame
  vbr0       bench: bench/vbrtest as C:WHDLoad: MOVEC VBR rerouted, VBR 0 virtual, a trap on a page-0 stack
  savestate  bench: bench/vbrtest SAVE as C:WHDLoad: a save state (Command-Control-S) while it waits: the slot's
             registers vbrtest's, its pages and the baseline's equal to a memory dump at the same point
  beam       bench: bench/beamtest: the programmable beam (BEAMCON0, HTOTAL, VTOTAL; cart/vecs.c beam_set): per
             phase (PAL; the 3.1 Multiscan driver's totals and its AA totals; VTOTAL 1100; the PAL bit clear,
             without and with LACE; PAL again) the lines of every frame by CIA-B TOD, the frame rate against
             timer.device's E-clock, VPOSR's highest line (V9, V10); a copper WAIT past line 312 raises COPER there;
             a 525-line frame of 2 hires planes, 640 x 480, its Mac screen against tests/ref/beam480, with 400 lines
             against tests/ref/beam400 (the renderer's lines past 311, 1:1 rows)
  monitors   bench: the 3.1 monitor drivers (Storage/Monitors: Multiscan, VGAOnly, DblNTSC, DblPAL, Euro36, Euro72,
             Super72, PAL, A2024; NTSC) in Devs/Monitors, a boot each, the Workbench on a mode of the driver: the beam its
             header asks for, the Mac screen equal to tests/ref/mon_*, the pointer moved by the mouse
  macmonitor bench: the Mac display's own monitor driver (monitor/macchipset.c, DEVS:Monitors/MacChipset) on Mac screens of
             640x480 (also ECS), 800x600 and 1152x870, its modes of every Mac size: bench/montest: the display database's
             entry, a screen in all its colours and in HAM8 1:1 in every pixel, VERTB at the Mac display's rate; the Workbench
             on the Mac screen's mode equal to tests/ref/mon_mac*
  eclock     bench: bench/eclocktest: timer.device's ReadEClock called back to back for 3 s (task level, Forbid,
             Disable() held 40-60 ms at a time): never back, within 2 % of CIA-A TOD and the VIA1 tick count
  adblost    bench: bench/adbtest: an ADB interrupt taken as not come (cart/diag.h D_ADB_DROP) while a command is sent and
             while a reply is read: the transaction given up (D_ADB_LOST one more), a line typed after it complete,
             Shift held over it still held; nothing given up without a drop
  ntsc       bench: bench/ntsctest with an NTSC Agnus (qemu -append agnus=ntsc) on AGA, OCS and ECS: VPOSR's id,
             graphics' NTSC and VBlankFrequency 60, EClockFrequency 715909, a timer.device delay, VERTB 59.83 Hz, 263
             lines, audtest's tone at the NTSC colour clock; a program record's Agnus=NTSC at the takeover
  dispauto   bench: bench/dispauto: Display Updates Automatic (cart/vecs.c render_cur) on a hires HAM8 screen: moved
             each frame it goes to every second frame, unchanged back to every frame; Every Frame and Every Second
             Frame stay as set, heavy or light
  copdma     bench: bench/copdma on OCS, ECS and AGA (qemu -append chipset=...): copper lists that start blits at
             lines 64 and 192 (BLTSIZE with COPCON CDANG clear and set, BLTSIZV/BLTSIZH): carried out at their
             lines where the chip set lets the copper reach the blitter, not at all where not; one that sets
             AUD0LC/LEN/PER/VOL and AUD0's DMA: the cells hold the values, Paula's channel 0 plays them
  cpumenu    rom: Early Startup Control, CPU Options: 68000 (AttnFlags 0, caches off, after the reboot;
             cputest INFO), then 68040 (Equipped) again (68040 AttnFlags, both caches on)
  cpu        bench: bench/cputest from S:User-Startup: MOVE from SR in user mode, 68000 RTE after a
             format error, vectors written at VBR, a program's own level-4 autovector, an unknown Line-F word past
             68040.library to the program's tc_TrapCode
  lib040     bench: LIBS:68040.library 44.2 of the OS 3.9 CD: its MMU probe answered once, loaded (HWProbe FPU);
             MMULib's 68040.library 47.1 and mmu.library: both refused at InitResident with the alert on screen
             (a band of its 52 lines at the top, its text read back), no 68040.library loaded; the Workbench up in both runs, no Alert or exception
  speed      bench with qemu -icount: HWProbe SPEED (tick, trapped writes, blitter, exceptions, flushes,
             VIA, renderer per mode, Mac.card, macscsi.device, Paula mixer per level, Workbench drag and
             drawer, trapped writes and CIA writes per second (CIA: with their Kickstart sites), write forms (FORCE; all right), reads on VBR 0); every value within 15 % of tests/ref/<ROM>/speed.txt,
             the host-dependent ones of tests/ref/<ROM>/speed-<arch>.txt (--update-refs stores this run's);
             out/tests/speed/sites.txt: the trapped writes' sites (tests/sites.py)
  aros       rom: the public build's ROM, built without cart/ks.rom (make O=out/aros KSROM=rom/aros/aros-rom.bin):
             AROS boots the test volume; its system requesters answered with Left Amiga (F11) + B; AROS's
             Workbook against tests/ref/aros (title bar masked), no Alert or exception
  ramfree    rom, bench, release, aros: free RAM at the desktop (HWProbe SYSTEM: free chip, free fast, largest fast
             block) of five images: Mac ROM path, -kernel bench, RELEASE=1, the AROS ROM, the Mac ROM path with
             L:MacFileSystem on CD0, MAC0-MAC3 and ICD0; a value below tests/ref/<ROM>/ram.txt by more than its spread
             fails (--update-refs: three runs per image, the smallest value and the spread stored)
  records    bench: amiga/install.py's C:LoadRecords and its S:Startup-Sequence line; ENVARC:Records with six
             records and a bad line: the bad line named on the console with its number, HWProbe RECORDS lists the
             six as written; a program's start under the OS: bench/rectest from the Shell, alone and side by side,
             and from Workbench (SYS:WBStartup): its record without the Chip Set while it runs, the latest started
             winning, the values before back as each ends; the takeover: bench/vbrtest as C:WHDLoad given a Slave
             that has a record, and as C:vbrtest (a command name that has one): the record's values in the cells
             during VBR 0, the start's after the return; a second LoadRecords from S:User-Startup replaces the table
  whdload    bench: WHDLoad 20.1 with its requesters (no NoReq) from S:User-Startup for Turrican 3, Zool 2 and
             Turrican 2 (WHDownload packages): the splash window on the Workbench screen opened for it =
             tests/ref/whdload_* (title bar included), Return starts the game (takeover, chip set display); Turrican 2
             runs into play by fire on the joystick layer; F10 back to the Workbench
"""
import argparse, collections, contextlib, hashlib, importlib.util, json, math, random, re, select, signal, unicodedata, zlib, gzip, os, platform, shutil, socket, statistics, struct, subprocess, sys, tempfile, threading, time

HERE = os.path.dirname(os.path.abspath(__file__))
BOOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
sys.path.insert(1, BOOT)
import amivol                    # starts this script again under the venv's python when amitools is missing: here, before any test runs
import qemu as Q
import pins as PIN
import sites as SITES

OUT = os.path.join(BOOT, 'out')
TOUT = os.path.join(OUT, 'tests')
REF = os.path.join(HERE, 'ref')
# cart/ks.rom's references (tests/pins.py KS_ROMS, by its sha256): tests/ref/<ROM>/ holds its speed.txt, speed-<arch>.txt
# and ram.txt, and the screens that differ on it; a screen with no copy there is tests/ref/<name>.ppm.gz, the same on
# every ROM (screen_ref). None for a ROM not in the set (an --unpinned run): screens shared, speed and ramfree not compared
KS_NAME, KS_DIR = PIN.ks_rom()
REF_KS = os.path.join(REF, KS_DIR) if KS_DIR else None
CFG_VERSION = int(re.search(r'#define CFG_VERSION (\d+)', open(os.path.join(BOOT, 'bootcfg.h')).read()).group(1))
RPT_BIN_VERSION = int(re.search(r'#define RPT_BIN_VERSION +(\d+)', open(os.path.join(BOOT, 'report.h')).read()).group(1))
VENV = '/Volumes/osport/common/venv' + ('-arm64' if platform.machine() == 'arm64' else '')  # this host's amitools
XDF = os.environ.get('XDFTOOL', VENV + '/bin/xdftool')
PY = [sys.executable, '-I']
# the RELEASE=1 and AROS builds: tests release, aros and ramfree make them, one make at a time per output
BUILD_LOCK = threading.Lock()
SLOTS = threading.Semaphore(3)            # qemu runs at the same time (-j): a test holds one, side_by_side takes more
BAD = r'\[alert\]|\[exc\]|\[istack\]'      # [istack]: cart/vbr.c istack_check (an overflow, an ISTACKM slot in use)


class Fail(Exception):
    pass


def check(cond, what):
    if not cond: raise Fail(what)


def sh(cmd, **kw):
    r = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, **kw)
    if r.returncode: raise Fail('Not completed: %s (exit %d: %s)' % (' '.join(cmd[:3]), r.returncode, r.stdout.strip()[-300:]))
    return r.stdout


def side_by_side(jobs):
    """the functions of jobs run beside each other, as far as slots of -j are free: one in the test's own, each other
    thread in a slot it holds; returns their results in order, raises the first failure once all have ended"""
    left, out, lock = list(enumerate(jobs)), [None] * len(jobs), threading.Lock()

    def work(extra):
        if extra:
            while not SLOTS.acquire(timeout=1):
                if not left: return
        try:
            while True:
                with lock:
                    if not left: return
                    i, fn = left.pop(0)
                try: out[i] = (None, fn())
                except Exception as e: out[i] = (e, None)
        finally:
            if extra: SLOTS.release()

    th = [threading.Thread(target=work, args=(True,)) for _ in jobs[1:]]
    for t in th: t.start()
    work(False)
    for t in th: t.join()
    bad = [str(e) for e, _ in out if e]
    if bad: raise Fail('; '.join(bad))
    return [r for _, r in out]


# ---- disks
def clone(src, dst):
    if os.path.exists(dst): os.remove(dst)
    if subprocess.run(['cp', '-c', src, dst], stderr=subprocess.DEVNULL).returncode:
        shutil.copyfile(src, dst)


def prep_hdf(args, d, files=(), user_startup=None, card=None, mode=()):
    """copy of the test volume with this build's Mac.card (or card), extra files and S:User-Startup; mode: the
    Workbench's screen mode (display ID hex, depth, width, height) for ENVARC:Sys/screenmode.prefs, else the card's"""
    hdf = os.path.join(d, 'wb.hdf')
    clone(args.hdf, hdf)
    env = dict(os.environ, MAC_CARD=card) if card else None
    sh(PY + [os.path.join(BOOT, 'p96', 'install.py'), hdf] + [str(x) for x in mode], env=env)
    for local, path in files:
        sh([XDF, hdf, 'write', local, path])
    if user_startup is not None:
        p = os.path.join(d, 'User-Startup')
        with open(p, 'w') as f: f.write(''.join(l + '\n' for l in user_startup))
        sh([XDF, hdf, 'write', p, 's/User-Startup'])
    return hdf


def scsi(i, path, snapshot=True):
    return ['-device', 'scsi-hd,scsi-id=%d,drive=hd%d' % (i, i), '-drive',
            'if=none,id=hd%d,file=%s,format=raw%s' % (i, path, ',snapshot=on' if snapshot else '')]


def rom_args(hdf):
    return scsi(0, boot_img()) + scsi(1, hdf)


def bench_args(hdf, mac='640x480x8'):
    return ['-kernel', os.path.join(OUT, 'vecs.elf'), '-g', mac] + rom_args(hdf)


def machine(args, name, d, hdf, img=None, bench=False, icount=False, snapshot=True, cd=None, wav=None, more=()):
    """one run on the bed --bed names. qemu: the Mac ROM and the console on port B, or with bench the cartridge started as a kernel and the
    console on port A; icount: virtual time from the instructions run (SPEED_ICOUNT); more: further arguments. MAME (tests/mame.py): always the
    Mac ROM, port B and the machine's own time; the disks written to are copies in d (snapshot: hdf stays as it is)"""
    if args.bed == 'mame':
        import mame
        if not img: img = boot_copy(d)
        if snapshot:
            clone(hdf, os.path.join(d, 'run.hdf')); hdf = os.path.join(d, 'run.hdf')
        return mame.Mame(name, d, {0: img, 1: hdf}, cd=cd, sound=wav)
    a = bench_args(hdf) if bench else scsi(0, img or boot_img()) + scsi(1, hdf, snapshot=snapshot) + (cdrom(3, cd) if cd else [])
    if icount and SPEED_ICOUNT: a += ['-icount', SPEED_ICOUNT]
    return Q.Qemu(name, d, a + list(more), bios=not bench, audio_wav=wav, console='A' if bench else 'B')


def apm_partition(img, ptype, nth=0):
    """(start block, block count) in 512-byte blocks of the first partition (nth: how many to pass over) of that type in an
    Apple Partition Map: the map of 512-byte blocks, then the one of 2048-byte blocks (an install CD, mkcd.py: AOS31_Payload
    is only there)"""
    with open(img, 'rb') as f:
        for bs in (512, 2048):
            left = nth
            for blk in range(1, 64):
                f.seek(blk * bs); e = f.read(512)
                if e[:2] != b'PM': break
                if e[48:80].split(b'\0')[0] != ptype: continue
                if not left: return tuple(v * (bs // 512) for v in struct.unpack('>II', e[8:16]))
                left -= 1
    raise Fail('Not found: %s partition in %s' % (ptype.decode(), img))


def read_amiga_file(img, path, dst, d):
    """copy of a file from the AOS31_FFS partition of a single image"""
    start, count = apm_partition(img, b'AOS31_FFS')
    part = os.path.join(d, 'part.hdf')
    with open(img, 'rb') as f, open(part, 'wb') as o:
        f.seek(start * 512); left = count * 512
        while left:
            b = f.read(min(left, 1 << 22))
            if not b: break
            o.write(b); left -= len(b)
    if os.path.exists(dst): os.remove(dst)
    r = subprocess.run([XDF, part, 'read', path, dst], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    os.remove(part)
    return r.returncode == 0 and os.path.exists(dst)


def write_amiga_files(img, files, d):
    """files (local, path) written into the AOS31_FFS partition of a single image, in place (after its trace scan)"""
    start, count = apm_partition(img, b'AOS31_FFS')
    part = os.path.join(d, 'part.hdf')
    with open(img, 'rb') as f, open(part, 'wb') as o:
        f.seek(start * 512); o.write(f.read(count * 512))
    for local, path in files:
        sh([XDF, part, 'write', local, path])
    with open(part, 'rb') as f, open(img, 'r+b') as o:
        o.seek(start * 512); o.write(f.read())
    os.remove(part)


# ---- screens
def masked(img, top=12):
    w, h, px = img
    return (w, h, bytes(w * 3 * top) + px[w * 3 * top:])


def screen_ref(name, ks_dir=REF_KS):
    """the reference of screen name: the ROM's own copy (ks_dir/<name>.ppm.gz, a screen that differs on that ROM) where
    there is one, else tests/ref/<name>.ppm.gz"""
    own = ks_dir and os.path.join(ks_dir, name + '.ppm.gz')
    return own if own and os.path.exists(own) else os.path.join(REF, name + '.ppm.gz')


def ref_name(path):
    return os.path.relpath(path, BOOT)


def store_ref(name, img, same, ks_dir=REF_KS):
    """--update-refs: img as screen name's reference: the ROM's own copy (ks_dir) when that copy exists already or img is
    not the same as tests/ref/<name>.ppm.gz (same(path): the test's own comparison), else tests/ref/<name>.ppm.gz: kept
    when it is the same, stored for a screen with no reference (and for ks_dir None: aros, which runs without
    cart/ks.rom). Returns what was done"""
    shared = os.path.join(REF, name + '.ppm.gz')
    own = ks_dir and os.path.join(ks_dir, name + '.ppm.gz')
    if own and not os.path.exists(own) and os.path.exists(shared) and same(shared): return 'reference kept: %s' % ref_name(shared)
    path = own if own and (os.path.exists(own) or os.path.exists(shared)) else shared
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with gzip.open(path, 'wb') as f: f.write(b'P6\n%d %d\n255\n' % img[:2] + img[2])
    return 'reference stored: %s' % ref_name(path)


def screen_diff(d, name, img, ref, top):
    """the part of the pixels of img that differ from the reference file ref, the top rows masked"""
    with gzip.open(ref, 'rb') as f: data = f.read()
    tmp = os.path.join(d, name + '.ref.ppm')
    with open(tmp, 'wb') as f: f.write(data)
    return Q.compare(masked(img, top), masked(Q.read_ppm(tmp), top))


def screen_check(args, q, d, name, limit=0.01, top=12, ks_dir=REF_KS):
    """the screen against screen_ref(name, ks_dir); --update-refs: store_ref, the same within limit"""
    img = q.screendump(os.path.join(d, name + '.ppm'))
    ref = screen_ref(name, ks_dir)
    if args.update_refs: return store_ref(name, img, lambda ref: screen_diff(d, name, img, ref, top) <= limit, ks_dir)
    check(os.path.exists(ref), 'Not compared: screen (no reference %s; --update-refs)' % ref_name(ref))
    diff = screen_diff(d, name, img, ref, top)
    check(diff <= limit, 'Not matched: screen against %s (%.2f %% of the pixels differ, limit %.2f %%)' % (ref_name(ref), 100 * diff, 100 * limit))
    return 'screen %.2f %% off' % (100 * diff)


OVL_H = 10        # cart/vecs.c OVL_H: the status overlay's rows at the bottom of the screen
OVL_RX = re.compile(r'Lost ticks +(\d+)  Render +(\d+)/s +(\d+) us  Traps +(\d+)/s  DF([-0-3]) ([- \d]{2})  SCSI ([-0-7])$')


def overlay_text(img):
    """the status overlay's line (cart/vecs.c ovl_draw) read from a screen: cells of 8 x OVL_H pixels from x 8 in the
    bottom OVL_H rows, background the colour at the row's start, each cell's rows 1-8 matched against Kickstart's
    topaz 8 (fontgen.py glyphs) and its rows 0 and 9 blank ('?' for a cell that matches no character); the rest of
    the rows must be background"""
    sys.path.insert(0, BOOT)
    import fontgen
    font = {tuple(g): chr(0x20 + i) for i, g in reversed(list(enumerate(fontgen.glyphs(open(os.path.join(BOOT, 'cart', 'ks.rom'), 'rb').read()))))}
    w, h, px = img
    y0 = h - OVL_H
    pix = lambda x, y: px[3 * (y * w + x):3 * (y * w + x) + 3]
    bg = pix(0, y0)
    cells = []
    for i in range(w // 8 - 1):
        rows = [sum(0x80 >> x for x in range(8) if pix(8 + 8 * i + x, y0 + r) != bg) for r in range(OVL_H)]
        cells.append('?' if rows[0] or rows[9] else font.get(tuple(rows[1:9]), '?'))
    text = ''.join(cells).rstrip(' ')
    stray = [(x, y) for y in range(y0, h) for x in list(range(8)) + list(range(8 + 8 * len(text), w)) if pix(x, y) != bg]
    check(not stray, 'Not background: overlay rows beside the text (first x %d y %d)' % stray[0] if stray else '')
    return text


ALERT_H = 52       # cart/vecs.c ires_check: the refusal alert's height in lines (TimedDisplayAlert d1)
NORMAL_LINES = 256  # the normal PAL display's lines (DIWSTRT $2C81, DIWSTOP $2CC1: HRM hard_3 "Display window") on the
                    # Mac screen's height; a shorter window is a band of lines at that height (cart/vecs.c vecs_render)


def alert_text(img, ys, x0=0x10):
    """the lines of an intuition alert (3.1 alert.c 174-188: 640 x ALERT_H lines, drawBox 6 x 3 thick, topaz 8 at
    baselines ys from x x0, tf_Baseline 6) read from a screen that shows it at full width, its lines at line $2C
    (the View's DyOffset) at the top, each at the height of a line of the normal display (NORMAL_LINES on the
    screen's height): each line sampled at its middle, cells of 8 x 8 matched against Kickstart's topaz 8 ('?' for no
    match); the rest of the box's inside must be its background"""
    sys.path.insert(0, BOOT)
    import fontgen
    font = {tuple(g): chr(0x20 + i) for i, g in reversed(list(enumerate(fontgen.glyphs(open(os.path.join(BOOT, 'cart', 'ks.rom'), 'rb').read()))))}
    w, h, px = img
    pix = lambda x, y: bytes(px[3 * (int((y + 0.5) * h / NORMAL_LINES) * w + x):][:3])
    bg = pix(6, 3)
    lines, used = [], set()
    for y in ys:
        top = y - 6
        cells = []
        for i in range((634 - x0) // 8):
            rows = tuple(sum(0x80 >> b for b in range(8) if pix(x0 + 8 * i + b, top + r) != bg) for r in range(8))
            cells.append(font.get(rows, '?'))
        text = ''.join(cells).rstrip(' ')
        lines.append(text)
        used |= {(x, top + r) for r in range(8) for x in range(x0, x0 + 8 * len(text))}
    stray = [(x, y) for y in range(3, ALERT_H - 4) for x in range(6, 634) if (x, y) not in used and pix(x, y) != bg]
    check(not stray, 'Not background: the alert beside its text (first x %d, line %d; read %s)' % (stray[0] + (lines,)) if stray else '')
    return lines


def no_bad(q, start=0):
    import re
    m = re.search(BAD, q.log()[start:])
    check(not m, 'Alert or exception: ' + (q.log()[start + m.start():].split('\n')[0] if m else ''))


def istack_use(q):
    """the interrupt stack's deepest use in bytes from the last heartbeat (cart/vecs.c heartbeat " is"), or None"""
    import re
    m = re.findall(r'\[hb\] [^\n]* is ([0-9a-fA-F]{4})', q.log())
    return int(m[-1], 16) if m else None


def name_hits(img):
    """the project's name on the Amiga side: every "aos68kmac" or "aosmac" in the image's raw bytes (partition
    map, HFS volume, payload, Amiga partition with what the boot wrote), but the Mac boot blocks' file names
    (stage1.S, blocks 0-1 of the Apple_HFS partition: Mac side); a list of 'block N: context'"""
    import scan
    sys.path.insert(0, BOOT)
    import mkimage
    out = []
    with open(img, 'rb') as f:
        buf = f.read()
    for a, b, _ in scan.matches(buf, re.compile(b'aosmac|aos68kmac')):
        if a // 512 not in (mkimage.HFS_START, mkimage.HFS_START + 1):
            out.append('block %d: %s' % (a // 512, scan.context(buf, a, b)))
    return out


# ---- tests
def overlay_key(q, on):
    """the status overlay (cart/vecs.c ovl_draw, adb.c Command + Control + O) switched on or off"""
    n = len(q.log())
    q.sendkey('ctrl-meta_l-o')
    check(q.wait_log(r'\[vecs\] status overlay %s' % ('on' if on else 'off'), 10, start=n), 'Not logged: status overlay %s' % ('on' if on else 'off'))


def px_off(a, b, top=12, rows=None):
    """the pixels (x, y) at which screendumps a and b differ, from row top up to row rows (None: the last)"""
    w, h, pa = a
    pb = b[2]
    e = w * 3 * (rows if rows is not None else h)
    return [(i // 3 % w, i // 3 // w) for i in range(w * 3 * top, e, 3) if pa[i:i + 3] != pb[i:i + 3]] if a[:2] == b[:2] else [(0, 0)]


def wb_rom_ovl(d, img):
    """the RTG overlay phase of wb_rom: the single image with Picasso96 Memory + 1 MB saved (board memory in system
    RAM, cart/chip.c rtg_shadow copying the bitmap into the video RAM): on the RTG Workbench the status overlay
    (Command-Control-O, cart/vecs.c ovl_rtg) read from the screen's bottom OVL_H rows (overlay_text), every pixel above
    them as before it came, and every pixel as before once it went (put back from the bitmap)"""
    w = dict(CFG_AUTO)
    w.update({48: AUTO_ALL & ~0x0800, 51: 0xFF, 52: ~0xFF, 53: 2, 54: ~2})   # autocfg.h AUTO_P96MEM out; HWX[7] 2: + 1 MB
    settings_block(img, w, CFG_VERSION)
    with Q.Qemu('wb_rom', d, scsi(0, img)) as q:
        check(q.wait_log(r'FindCard: [^\n]*board memory in RAM', 120), 'Not found: Mac.card board memory in RAM (Picasso96 Memory + 1 MB)')
        check(q.wait_log(r'SetSwitch on', 120), 'Not reached: Workbench with + 1 MB (no "SetSwitch on")')
        time.sleep(15)
        before = q.screendump(os.path.join(d, 'rtg.ppm'))
        overlay_key(q, True)
        time.sleep(2.5)                        # a second's counters in the line
        shown = q.screendump(os.path.join(d, 'rtg-overlay.ppm'))
        text = overlay_text(shown)
        check(OVL_RX.match(text), 'Not read: status overlay line on the RTG Workbench (%r)' % text)
        off = px_off(before, shown, rows=shown[1] - OVL_H)
        check(not off, 'Not kept: %d pixels above the overlay changed, first at %s' % (len(off), off[:3]))
        overlay_key(q, False)
        time.sleep(1)
        gone = q.screendump(os.path.join(d, 'rtg-off.ppm'))
        off = px_off(before, gone)
        check(not off, 'Not put back: %d pixels differ after the overlay went, first at %s' % (len(off), off[:3]))
        no_bad(q)
    return 'RTG overlay (+ 1 MB) "%s", put back whole' % ' '.join(text.split())


def t_wb_rom(args, d):
    hdf = prep_hdf(args, d)
    img = os.path.join(d, 'HD0_512-single.hda')
    sh(['make', '-s', '-C', BOOT, 'single', 'AMIGA_PART=' + hdf, 'SINGLE=' + img])
    chip_block(img)
    os.remove(hdf)
    img2 = os.path.join(d, 'HD0_512-single-p96mem.hda')
    clone(img, img2)
    with Q.Qemu('wb_rom', d, scsi(0, img, snapshot=False)) as q:
        check(q.wait_log(r'SetSwitch on', 120), 'Not reached: Workbench (no "SetSwitch on")')
        time.sleep(15)
        no_bad(q)
        note = screen_check(args, q, d, 'wb_rom')
        time.sleep(15)                         # bootlog.c: last write 10 s after the Workbench process
        console = q.log()
    blog = os.path.join(d, 'Boot.log')
    check(read_amiga_file(img, 's/Boot.log', blog, d), 'Not found: S:Boot.log on the boot partition')
    text = open(blog, 'rb').read().decode('latin-1')
    first = '[vecs] cartridge early hook'
    check(text.lstrip('\n').startswith(first), 'Not matched: S:Boot.log start (%r)' % text[:60])
    check('SetSwitch on' in text, 'Not found: "SetSwitch on" in S:Boot.log')
    lines = [l for l in text.split('\n') if l and not l.startswith('[hb]')]
    missing = [l for l in lines if l not in console]
    check(not missing, 'Not in the console log: %d S:Boot.log line(s), first %r' % (len(missing), missing[:1]))
    named = name_hits(img)
    check(not named, 'Found: "aos68kmac" or "aosmac" in the image after the boot (%s)' % '; '.join(named[:3]))
    os.remove(img)
    ovl = wb_rom_ovl(os.path.join(d, 'rtg'), img2)
    os.remove(img2)
    return note + ', S:Boot.log %d lines, no "aos68kmac" or "aosmac" in the image, %s' % (len(lines), ovl)


def t_wb_bench(args, d):
    hdf = prep_hdf(args, d)
    with Q.Qemu('wb_bench', d, bench_args(hdf), bios=False, console='A') as q:
        check(q.wait_log(r'SetSwitch on', 120), 'Not reached: Workbench (no "SetSwitch on")')
        time.sleep(15)
        no_bad(q)
        note = screen_check(args, q, d, 'wb_bench')
        use = istack_use(q)
        return note + (', interrupt stack deepest %d bytes' % use if use is not None else '')


def menu_button(q, timeout=60, what=''):
    """the mouse button pressed as stage 2's 3 s countdown starts ("taking over in 3 s"): stage 2 reads it
    (MBState) last thing before the takeover and hands it over (HWINFO[22] bit 1), so the cartridge starts
    with it held and the menu's stub finds it at cold start. A press after the countdown races the takeover
    and the stub's check (bm_stub.c bm_stub_init; the auto test pressed it after the "automatic settings" line, printed after the
    countdown: the menu was now and then not opened under host load)"""
    check(q.wait_log(r'taking over', timeout), 'Not reached: stage 2 countdown' + what)
    q.mouse_button(1)
    m = q.wait_log(r'\[vecs\] Mac mouse button held at takeover', 60)
    check(m, 'Not held at the takeover: the mouse button' + what)
    return m


def t_menu(args, d):
    hdf = prep_hdf(args, d)
    shot = os.path.join(d, 'p.ppm')
    with Q.Qemu('menu', d, rom_args(hdf)) as q:
        # the menu's lines from the button's line on, not from the log's length when the wait for it returned: the
        # menu module line can be in by then (menu at --chip 8, a load of 60: "Not loaded: menu module" twice)
        n = menu_button(q).end()
        check(q.wait_log(r'Early Startup Control', 60), 'Not opened: Early Startup Control')
        check(q.wait_log(r'\[bootmenu\] menu module: \d+ bytes from block \d+\n', 5, start=n), 'Not loaded: menu module')
        # capability table (caps.h): stage 2's part (Quadra 800: machine 35, 68040 with FPU and MMU, EASC,
        # DAFB, SONIC, 2 serial ports) and the cartridge's SCSI part (IDs 0 and 1, disks)
        m = q.wait_log(r'\[bootmenu\] capabilities:([ 0-9A-Fa-f]*)\n', 5, start=n)
        check(m, 'Not handed over: capability table')
        f = m.group(1).lower().split()
        check(len(f) == 16 and f[:4] == ['23', '5', '3', '4'] and f[6] == '800000b0' and f[8] == '1c' and f[10] == '10110'
              and f[11] == '2' and f[13] == '80000003' and f[14] == 'ffffff00', 'Not matched: capability table (%s)' % m.group(1))
        q.mouse_button(0); time.sleep(2)
        check(q.click(465, 118, shot), 'Not clicked: Hardware Options...')
        time.sleep(1)
        check(q.click(388, 140, shot), 'Not clicked: Picasso96 Disabled')
        check(q.click(38, 165, shot), 'Not clicked: Chip Set CD32')
        check(q.wait_log(r'\[bootmenu\] CD32 NVRAM: kept in its file\n', 10), 'Not found: the file CD32 NVRAM of the boot disk')
        # Display Updates (a cycle gadget): Automatic (Every Frame) -> Every Frame -> Every Second Frame
        check(q.click(195, 244, shot), 'Not clicked: Display Updates')
        time.sleep(0.5)
        check(q.click(195, 244, shot), 'Not clicked: Display Updates (second time)')
        time.sleep(0.5)
        # Agnus (a cycle gadget): Automatic (PAL) -> PAL -> NTSC
        for i in range(2):
            check(q.click(275, 215, shot), 'Not clicked: Agnus')
            time.sleep(0.5)
        q.screendump(os.path.join(d, 'hardware.ppm'))
        # Memory Options (64 MB: Automatic, Maximum 57.75 MB, tiers 16 MB and 8 MB); Picasso96 Disabled and
        # Display Updates are kept
        check(q.click(275, 128, shot), 'Not clicked: Memory Options...')
        time.sleep(1)
        check(q.click(459, 136, shot), 'Not clicked: Memory 16 MB')
        check(q.click(111, 355, shot), 'Not clicked: Use (Memory Options)')
        time.sleep(1)
        check(q.click(111, 355, shot), 'Not clicked: Use')
        time.sleep(1)
        start = len(q.log())
        check(q.click(165, 355, shot), 'Not clicked: Boot')
        m = q.wait_log(r'boot #02', 60, start=start)
        check(m, 'Not rebooted: no second boot')
        m = q.wait_log(r'boot settings[^\n]*Mac\.card off', 30, start=m.start())
        check(m, 'Not applied: Picasso96 Disabled (settings line after the reboot)')
        check('fast RAM 16384 KB max' in m.group(0), 'Not applied: Memory 16 MB (settings line after the reboot)')
        check('display every second frame' in q.wait_log(r'boot settings[^\n]*(?=\n)', 1, start=m.start()).group(0), 'Not applied: Display Updates Every Second Frame (settings line after the reboot)')
        check('Agnus NTSC' in q.wait_log(r'boot settings[^\n]*(?=\n)', 1, start=m.start()).group(0), 'Not applied: Agnus NTSC (settings line after the reboot)')
        after = m.start()
        check(q.wait_log(r'boot settings[^\n]*chip set CD32,', 1, start=q.log().rfind('\n', 0, after)), 'Not applied: Chip Set CD32 (settings line after the reboot)')
        check(q.wait_log(r'\[bootmenu\] akiko module: ', 30, start=after), 'Not loaded: the akiko module after the reboot')
        check(q.wait_log(r'fast RAM total 16384 KB', 30, start=after), 'Not applied: Memory 16 MB (fast RAM total)')
        check(q.wait_log(r'DH0: unit', 60, start=after), 'Not booted: DH0 after the reboot')
        time.sleep(20)
        check('SetSwitch on' not in q.log()[after:], 'Not applied: Mac.card started after the reboot')
        no_bad(q)
    # a boot disk without the file CD32 NVRAM (nvram_header): Hardware Options says so when CD32 is chosen
    img = boot_copy(d)
    nvram_header(img, b'no NVRAM ...')
    with Q.Qemu('menu-nonvram', os.path.join(d, 'nonvram'), scsi(0, img) + scsi(1, hdf)) as q:
        n = menu_button(q, what=' (no NVRAM file)').end()
        check(q.wait_log(r'\[bootmenu\] menu module: ', 60, start=n), 'Not loaded: menu module (no NVRAM file)')
        check(q.wait_log(r'\[bootmenu\] capabilities:', 10, start=n), 'Not opened: Early Startup Control (no NVRAM file)')
        q.mouse_button(0); time.sleep(2)
        check(q.click(465, 118, shot), 'Not clicked: Hardware Options... (no NVRAM file)')
        time.sleep(1)
        check(q.click(38, 165, shot), 'Not clicked: Chip Set CD32 (no NVRAM file)')
        check(q.wait_log(r'\[bootmenu\] CD32 NVRAM: no file on the boot disk\n', 10), 'Not said: no file CD32 NVRAM on the boot disk')
        time.sleep(1)
        q.screendump(os.path.join(d, 'nonvram.ppm'))
        no_bad(q)
    os.remove(img)
    # a boot disk without the module: the module table block (bm_calls.h BMOD_TABLE, 2 blocks before the
    # settings block, the payload partition's last block) cleared
    img = boot_copy(d)
    start, count = apm_partition(img, b'AOS31_Payload')
    with open(img, 'r+b') as f:
        f.seek((start + count - 3) * 512)
        check(f.read(4) == b'BMOD', 'Not found: module table of the boot image')
        f.seek((start + count - 3) * 512); f.write(bytes(512))
    with Q.Qemu('menu-nomod', os.path.join(d, 'nomod'), scsi(0, img) + scsi(1, hdf)) as q:
        menu_button(q, what=' (no module)')
        m = q.wait_log(r'\[bootmenu\] Not loaded: menu module \(no module table on the boot disk\)', 60)
        check(m, 'Not logged: boot disk without the menu module')
        q.mouse_button(0)
        check(q.wait_log(r'SetSwitch on', 90, start=m.start()), 'Not reached: Workbench without the menu module')
        no_bad(q)
    os.remove(img)
    return 'Chip Set CD32, Picasso96 Disabled, Memory 16 MB, Display Updates Every Second Frame and Agnus NTSC applied via ColdReboot; no NVRAM file: said when CD32 is chosen; no module: logged, Workbench'


def kick_dump(sha):
    """a ROM by its sha256: cart/ks.rom, else a file of the ROM collection"""
    for p in [os.path.join(BOOT, 'cart', 'ks.rom')] + [os.path.join(r, n) for r, _, fs in os.walk(KICK_DUMPS) for n in sorted(fs)]:
        if os.path.getsize(p) == 0x80000 and PIN.sha256(p) == sha:
            with open(p, 'rb') as f: return f.read()
    raise Fail('Not found: %s (sha256 %s) in %s' % (PIN.KS_ROMS.get(sha, ('a Kickstart',))[0], sha[:12], KICK_DUMPS))


def kick_sum(rom):
    """rom with its checksum longword ($18 before the end) refitted (exec: the sum with carry is $FFFFFFFF)"""
    b = bytearray(rom)
    struct.pack_into('>I', b, len(b) - 24, 0)
    s = 0
    for v in struct.unpack('>%dI' % (len(b) // 4), b):
        s += v
        s = (s & 0xFFFFFFFF) + (s >> 32)
    struct.pack_into('>I', b, len(b) - 24, ~s & 0xFFFFFFFF)
    return bytes(b)


def kick_lines(q, what, start=0):
    """what the cartridge found and changed in a Kickstart at its first start (cart/vecs.c vecs_early, romdev.c): the
    log's lines from the early hook at start on up to the Line-A sites', without the start's number and the settings"""
    m = q.wait_log(r'Kickstart writes made Line-A sites: \S+', 90, start=start)
    check(m, 'Not reached: resident init with %s' % what)
    keep = re.compile(r'switched off|ColdReboot/CrashReset|pages given|skipped|kept|not found|sizing|graphics\.library|ICR reads|RAM summary|Line-A sites')
    return [l for l in q.log()[start:m.end()].split('\n') if keep.search(l)]


def t_kickfile(args, d):
    """Kickstart files (kickfile/kickfile.c, docs/bootmenu.md "Kickstart files"). For each of the other ROMs of
    tests/pins.py KS_ROMS an image built with it: what the cartridge changes in it at its start (kick_lines). Then the
    image built with cart/ks.rom and the ROMs as files of Devs/Kickstarts, one plain, one encrypted with an invented
    rom.key: the plain one selected in the Early Startup Control (after a damaged one, refused there with its reason),
    Save, Boot: the same lines, the Workbench; a ColdReboot (C:reboot) keeps it, read from no disk again; the next Mac
    startup starts it from the saved choice. The encrypted one from a saved choice: the same lines, the Workbench. A
    damaged file, a Kickstart linked for another address, a missing file and one whose last start left the mark of a Kickstart that
    did not come up (drives.h DRVF_TRY): the built-in Kickstart with the alert naming file and reason, the Workbench, no
    second start; the mark is gone after it, and after a start that came up."""
    sys.path.insert(1, BOOT)
    import kickstarts
    here = PIN.sha256(os.path.join(BOOT, 'cart', 'ks.rom'))
    others = [k for k in PIN.KS_ROMS if k != here]
    roms = {k: kick_dump(k) for k in others}
    names = {k: kickstarts.KNOWN[k][2] for k in others}
    plain, crypt = others
    hdf = prep_hdf(args, d, [(os.path.join(OUT, 'reboot'), 'c/reboot')], ['reboot 2'])
    os.makedirs(os.path.join(d, 'quiet'))
    quiet = prep_hdf(args, os.path.join(d, 'quiet'))
    # the same Kickstarts built in
    want, img = {}, os.path.join(d, 'built.hda')
    for k in others:
        rp = os.path.join(d, 'built.rom')
        with open(rp, 'wb') as f: f.write(roms[k])
        with open(os.path.join(OUT, 'alloc.txt')) as f: alloc = f.read().strip()
        o = lambda *n: os.path.join(OUT, *n)
        sh(PY + [os.path.join(BOOT, 'mkimage.py'), o('macdrv.bin'), o('stage1.bin'), o('stage2.bin'), o('cart.bin'), rp, alloc, img,
                 '--menu', o('bootmenu.mod'), '--drives', o('drives.mod'), '--folder', o('folderfs', 'FolderFileSystem'),
                 '--macfs', o('macfs', 'MacFileSystem'), '--kick', o('kickfile.mod'), '--akiko', o('akiko.mod'), '--saga', o('saga.mod'), '--hwtest', o('hwtest', 'hwtest.img')])
        with Q.Qemu('kickfile', os.path.join(d, 'built-' + names[k]), scsi(0, img) + scsi(1, quiet)) as q:
            want[k] = kick_lines(q, '%s built in' % names[k])
        os.remove(img); os.remove(rp)
    # the files
    key = random.Random(1).randbytes(2069)
    broken = bytearray(roms[plain]); broken[0x40000] ^= 0x10
    linked = bytearray(roms[plain]); struct.pack_into('>I', linked, 4, 0x002000D2)
    files = {names[plain]: roms[plain], 'rom.key': key, 'broken.rom': bytes(broken), 'linked.rom': kick_sum(linked),
             names[crypt]: b'AMIROMTYPE1' + bytes(a ^ b for a, b in zip(roms[crypt], key * 254))}
    listed = sorted((n for n in files if n != 'rom.key'), key=str.lower)
    for vol in (hdf, quiet):
        sh([XDF, vol, 'makedir', 'Devs/Kickstarts'])
        for n, b in files.items():
            t = os.path.join(d, 'file')
            with open(t, 'wb') as f: f.write(b)
            sh([XDF, vol, 'write', t, 'Devs/Kickstarts/' + n])
            os.remove(t)

    def loaded(q, k, start, what):
        """the start of the file of k from the log's start on: put in place, the lines of the built-in one, the Workbench"""
        m = q.wait_log(r'\[kick\] Kickstart [^\n]*\(%s\): in place, restart\n' % re.escape(names[k]), 60, start=start)
        check(m, 'Not put in place: %s (%s)' % (names[k], what))
        got = kick_lines(q, names[k] + ' from its file', m.end())
        check(got == want[k], 'Not changed as built in: %s (%s; %s)' % (names[k], what, [l for l in got + want[k] if (l in got) != (l in want[k])][:3]))
        w = q.wait_log(r'SetSwitch on', 120, start=m.end())
        check(w, 'Not reached: Workbench with %s (%s)' % (names[k], what))
        return m, w
    img = boot_copy(d)
    shot = os.path.join(d, 'p.ppm')
    row = lambda n: 109 + 15 * listed.index(n) + listed.index(n) // 2
    with Q.Qemu('kickfile', d, scsi(0, img, snapshot=False) + scsi(1, hdf)) as q:
        menu_button(q)
        check(q.wait_log(r'Early Startup Control', 60), 'Not opened: Early Startup Control')
        q.mouse_button(0); time.sleep(2)
        n = len(q.log())
        check(q.click(465, 287, shot), 'Not clicked: Kickstart Options...')
        check(q.wait_log(r'\[bootmenu\] Kickstart files: %d\n' % len(listed), 30, start=n), 'Not listed: %d files' % len(listed))
        time.sleep(1)
        check(q.click(200, row('broken.rom'), shot), 'Not clicked: broken.rom in the list')
        check(q.wait_log(r'\[kick\] Not usable: broken\.rom \(damaged: checksum\)', 30, start=n), 'Not refused in the menu: broken.rom')
        time.sleep(1)
        q.screendump(os.path.join(d, 'kickstart_options.ppm'))
        check(q.click(200, row(names[plain]), shot), 'Not clicked: %s in the list' % names[plain])
        time.sleep(2)
        check(q.click(319, 355, shot), 'Not clicked: Save (Kickstart Options)')
        check(q.wait_log(r'\[bootmenu\] Kickstart: %s\n' % re.escape(names[plain]), 10, start=n), 'Not taken: ' + names[plain])
        check(q.wait_log(r'settings saved to block', 20, start=n), 'Not saved: settings')
        time.sleep(1)
        start = len(q.log())
        check(q.click(165, 355, shot), 'Not clicked: Boot')
        m, w = loaded(q, plain, start, 'Boot')
        b = q.wait_log(r'cartridge early hook[^\n]*boot #03', 120, start=m.end())
        check(b, 'Not rebooted: C:reboot with %s' % names[plain])
        check(q.wait_log(r'SetSwitch on', 120, start=b.end()), 'Not reached: Workbench after the ColdReboot')
        check('[kick]' not in q.log()[b.end():] and 'ICR reads rewritten to read-clear stubs: 00' in q.log()[b.end():],
              'Not kept across the ColdReboot: ' + names[plain])
        time.sleep(5)
        no_bad(q)
    with Q.Qemu('kickfile-saved', os.path.join(d, 'saved'), scsi(0, img, snapshot=False) + scsi(1, quiet)) as q:
        loaded(q, plain, 0, 'the saved choice')
        time.sleep(5)
        no_bad(q)
    check(saved_drives_record(img)[13] == 1, 'Not cleared: the mark of a start (DRVF_TRY) after the Workbench')
    put_drives_record(img, drives_record(kick=names[crypt]))
    with Q.Qemu('kickfile-key', os.path.join(d, 'key'), scsi(0, img, snapshot=False) + scsi(1, quiet)) as q:
        loaded(q, crypt, 0, 'encrypted, the saved choice')
        time.sleep(5)
        no_bad(q)
    for name, why in (('broken.rom', 'damaged: checksum'), ('linked.rom', 'linked for $002000D2'), ('missing.rom', 'not in Devs/Kickstarts'),
                      (names[plain], 'did not come up at the last start')):
        put_drives_record(img, drives_record(kick=name, tried=name == names[plain]))
        with Q.Qemu('kickfile-' + name, os.path.join(d, name), scsi(0, img, snapshot=False) + scsi(1, quiet)) as q:
            m = q.wait_log(r'\[kick\] Not started: %s \(%s\)\n' % (re.escape(name), re.escape(why)), 120)
            check(m, 'Not refused: %s (%s)' % (name, why))
            lines = ['Not started: Kickstart file ' + name, '(%s)' % why, 'The built-in Kickstart is in use.']
            end, got = time.time() + 30, None
            while got != lines and time.time() < end:
                time.sleep(1)
                try: got = alert_text(q.screendump(os.path.join(d, name, 'alert.ppm')), (0x0E, 0x1C, 0x2A))
                except Fail as e: got = str(e)
            check(got == lines, 'Not shown: the message for %s (%r)' % (name, got))
            check(q.wait_log(r'SetSwitch on', 150, start=m.end()), 'Not reached: Workbench after the refusal of ' + name)
            check(saved_drives_record(img)[13] == 1, 'Not cleared: the mark (DRVF_TRY) after the refusal of ' + name)
            check('boot #02' not in q.log(), 'Started again: the built-in Kickstart after the refusal of ' + name)
            time.sleep(5)
            no_bad(q)
    os.remove(img); os.remove(quiet)
    return '%s (menu, Save, Boot, ColdReboot, Mac startup) and %s (encrypted) from Devs/Kickstarts changed as built in (%s; %s); damaged, linked elsewhere, missing, not come up before: the alert, the built-in one' % (
        names[plain], names[crypt], *(want[k][-1].split('sites: ')[-1] + ' Line-A sites' for k in others))


def t_ghost(args, d):
    """ghosting with faked capabilities: a boot image whose stage 2 reports no serial port, no video
    chip and no sound chip (make S2FLAGS=-DCAPS_FAKE=...): Serial Options... ghosted (a click opens
    nothing), Hardware Options shows Picasso96 Enabled ghosted and Automatic (Disabled) chosen, the
    Paula levels but Disabled ghosted, a click on Enabled is refused; Use, Boot: Mac.card off after
    the ColdReboot"""
    o = os.path.join(OUT, 'capsfake')
    sh(['make', '-s', '-C', BOOT, '-j8', 'O=' + o, 'S2FLAGS=-DCAPS_FAKE=c[CAPS_SERIAL]=0,c[CAPS_VIDEO]=0,c[CAPS_SND]=0',
        os.path.join(o, 'HD00_512.hda')])
    hdf = prep_hdf(args, d)
    shot = os.path.join(d, 'p.ppm')
    with Q.Qemu('ghost', d, scsi(0, boot_img(o)) + scsi(1, hdf)) as q:
        menu_button(q)
        check(q.wait_log(r'Early Startup Control', 60), 'Not opened: Early Startup Control')
        q.mouse_button(0)
        check(q.wait_log(r'\[bootmenu\] ghosted: Serial Options\.\.\. \(id 18\)', 10), 'Not ghosted: Serial Options...')
        time.sleep(2)
        q.screendump(os.path.join(d, 'main.ppm'))
        n = len(q.log())
        check(q.click(465, 182, shot), 'Not clicked: Serial Options...')
        time.sleep(1)
        check(q.click(465, 118, shot), 'Not clicked: Hardware Options...')
        m = q.wait_log(r'\[bootmenu\] ghosted: Enabled \(id 30\)', 10, start=n)
        check(m, 'Not ghosted: Picasso96 Enabled (or Serial Options... opened its page)')
        check('[bootmenu] entry: Automatic (Disabled)' in q.log()[n:], 'Not resolved: Picasso96 Automatic (Disabled) without a video chip')
        check('[bootmenu] ghosted: Minimum Standard Maximum (id 110)' in q.log()[n:], 'Not ghosted: Paula levels without a sound chip')
        time.sleep(1)
        q.screendump(os.path.join(d, 'hardware.ppm'))
        n = len(q.log())
        check(q.click(388, 115, shot), 'Not clicked: Picasso96 Enabled')
        check(q.wait_log(r'\[bootmenu\] refused: ghosted entry', 5, start=n), 'Not refused: Picasso96 Enabled')
        check(q.click(111, 355, shot), 'Not clicked: Use')
        time.sleep(1)
        start = len(q.log())
        check(q.click(165, 355, shot), 'Not clicked: Boot')
        m = q.wait_log(r'boot #02', 60, start=start)
        check(m, 'Not rebooted: no second boot')
        check(q.wait_log(r'boot settings[^\n]*Mac\.card off', 30, start=m.start()), 'Not applied: Picasso96 Disabled')
        no_bad(q)
    return 'Serial Options... and Picasso96 Enabled ghosted, the click refused, Disabled applied'


# --chip: the chip RAM size of every run in MB (0: none given, each boot's own setting). On the Mac ROM path it is the
# settings block's chip RAM size (bootcfg.h [14] bits 13-15, memmap.h mm_chip_bytes codes), made manual (AUTO_CHIPRAM
# out of the automatic mask [48]) in every block a test writes (settings_block) and in a block of its own where the
# image has none (boot_img, chip_block); on the -kernel bench qemu's -append chipram=<MB> (tests/qemu.py CHIP,
# cart/vecs.c kernel_layout). Every serial log's first cartridge layout line has to show the size (chip_seen).
CHIP = 0
CHIP_CODES = {1: 2, 2: 3, 4: 4, 8: 5}
AUTO_CHIPRAM = 0x0400                  # autocfg.h
AUTO_ALL = 0x00FFFFFF                  # autocfg.h: 0xFFFF | AUTO_CPU
# a block with every setting Automatic and the built-in defaults (bootcfg.c cfg_defaults: chip set AGA for a block
# ([2] 1..3), keypad keys, CD32 layout, Paula Minimum), written as CFG_VERSION
CFG_AUTO = {2: 3, 3: 0, 4: 0, 5: 2, 6: 0x5B575658, 7: 0x31524C41, 8: 0x23454EFF, 9: 0, 48: AUTO_ALL, 49: 1}
CHIP_LOCK = threading.Lock()


def chip_auto(mask):
    """the automatic mask stage 2 prints for a block written with mask (settings_block takes AUTO_CHIPRAM out)"""
    return mask & ~AUTO_CHIPRAM if CHIP else mask


def chip_block(img):
    """--chip: the image's settings block with that chip RAM size (a block of CFG_AUTO where it has none)"""
    if not CHIP: return
    start, count = apm_partition(img, b'AOS31_Payload')
    with open(img, 'rb') as f:
        f.seek((start + count - 1) * 512); b = struct.unpack('>128I', f.read(512))
    if b[0] == 0x414F5343 and b[1] >= 4: settings_block(img, dict(enumerate(b)), b[1])
    else: settings_block(img, CFG_AUTO, CFG_VERSION)


def boot_img(o=OUT):
    """the boot image of the build in o (out/ by default); with --chip a copy with that chip RAM size
    (out/tests/chip<MB>/<build>/), made again when the build's image is newer"""
    src = os.path.join(o, 'HD00_512.hda')
    if not CHIP: return src
    dst = os.path.join(TOUT, 'chip%d' % CHIP, os.path.relpath(o, OUT).replace(os.sep, '_'), 'HD00_512.hda')
    with CHIP_LOCK:
        if not os.path.exists(dst) or os.path.getmtime(dst) < os.path.getmtime(src):
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            clone(src, dst + '.new')
            chip_block(dst + '.new')
            os.replace(dst + '.new', dst)
    return dst


def chip_seen(d):
    """--chip: the serial logs (A.log, B.log, in d and its subfolders) whose first cartridge layout line ("chip RAM <KB>
    KB (exec: <KB> KB)", cart/vecs.c add_fast_ram) shows another size; a log without the line (release build, a run
    that ended before) is not counted"""
    bad = []
    for r, _, fs in os.walk(d):
        for n in fs:
            if n not in ('A.log', 'B.log'): continue
            with open(os.path.join(r, n), encoding='latin-1') as f:
                m = re.search(r'chip RAM (\d+) KB \(exec: (\d+) KB\)', f.read())
            if m and (int(m.group(1)), int(m.group(2))) != (CHIP << 10, CHIP << 10):
                bad.append('%s: %s' % (os.path.relpath(os.path.join(r, n), d), m.group(0)))
    return bad


def settings_block(img, words, version=4):
    """write a settings block (bootcfg.h, version 4 or later) into the image: words = {index: value}; with --chip that
    chip RAM size, manual"""
    start, count = apm_partition(img, b'AOS31_Payload')
    b = [0] * 128
    for k, v in words.items(): b[k] = v & 0xFFFFFFFF
    b[0], b[1] = 0x414F5343, version
    if version >= 7: b[55], b[56] = 512, ~512 & 0xFFFFFFFF      # the record's length (bootcfg.h CFG_LEN)
    if CHIP:
        check(version >= 4, 'Not settable: chip RAM size in a version %d block (--chip)' % version)
        b[14] = (b[14] & ~0xE000) | CHIP_CODES[CHIP] << 13
        b[48] &= ~AUTO_CHIPRAM
    b[10] = ~sum(b[:10]) & 0xFFFFFFFF
    b[13] = ~sum(b[:13]) & 0xFFFFFFFF
    b[15] = ~sum(b[:15]) & 0xFFFFFFFF
    b[50] = ~(b[48] + b[49]) & 0xFFFFFFFF
    with open(img, 'r+b') as f:
        f.seek((start + count - 1) * 512)
        f.write(struct.pack('>128I', *b))


def t_auto(args, d):
    """Automatic settings (autocfg.h). A settings block saved "on another machine": every setting manual,
    Picasso96 Enabled, a 512 MB fast RAM limit and a 1024x768 display mode (neither fits qemu's 64 MB
    Quadra 800), Paula Maximum. Stage 2 takes the two that do not fit back to Automatic (mask $0A), and
    the settings versions 5, 6 and 9 added (MIDI Clock, Paula Serial; Display Updates; Agnus) are Automatic in a
    version 4 block ($3000, $4000, $8000).
    The menu shows the resolved entries (Automatic (AGA), (Enabled), (Mac Default), (Maximum)); a manual
    choice (Joystick Options, Layer Enabled, Use), then Optimal Settings and Boot: after the ColdReboot
    the joystick layer is off again and every setting is automatic (Display Updates: "display updates automatic"). Then a block of a later version than
    stage 2 knows (CFG_VERSION + 1, with a setting it does not know in [57]/[58]; bootcfg.h "Later versions")
    with Display Updates Every Second Frame ([14] bit 16) and every setting manual: stage 2 reads it as its own
    version and keeps it manual (mask $0A, the two that do not fit), and the cartridge draws every second frame"""
    hdf = prep_hdf(args, d)
    img = boot_copy(d)
    dm = (1024 << 20) | (768 << 8) | 8
    settings_block(img, {2: 3, 3: 0x20000000, 4: 0, 5: 2, 6: 0x5B575658, 7: 0x31524C41, 8: 0x23454EFF, 9: 0,
                         11: dm, 14: 0, 48: 0, 49: 3})
    shot = os.path.join(d, 'p.ppm')
    with Q.Qemu('auto', d, scsi(0, img) + scsi(1, hdf)) as q:
        menu_button(q)              # the countdown first: stage 2 prints the automatic mask after it
        m = q.wait_log(r'\[s2\] automatic settings ([0-9a-f]{8})', 60)
        check(m and m.group(1) == '0000f00a', 'Not fallen back: memory and display mode (%s)' % (m.group(0) if m else 'no line'))
        check(q.wait_log(r'Early Startup Control', 60), 'Not opened: Early Startup Control')
        q.mouse_button(0); time.sleep(2)
        n = len(q.log())
        check(q.click(465, 118, shot), 'Not clicked: Hardware Options...')
        for e in ('Automatic (AGA)', 'Automatic (Enabled)', 'Automatic (Mac Default)'):
            check(q.wait_log(r'\[bootmenu\] entry: ' + e.replace('(', '\\(').replace(')', '\\)'), 10, start=n), 'Not shown: ' + e)
        time.sleep(1)
        q.screendump(os.path.join(d, 'hardware.ppm'))
        check(q.click(275, 128, shot), 'Not clicked: Memory Options...')
        check(q.wait_log(r'\[bootmenu\] entry: Automatic \(Maximum\)', 10, start=n), 'Not shown: Automatic (Maximum)')
        time.sleep(1)
        q.screendump(os.path.join(d, 'memory.ppm'))
        check(q.click(527, 355, shot), 'Not clicked: Cancel (Memory Options)')
        time.sleep(1)
        check(q.click(527, 355, shot), 'Not clicked: Cancel (Hardware Options)')
        time.sleep(1)
        check(q.click(465, 150, shot), 'Not clicked: Joystick Options...')
        time.sleep(1)
        q.screendump(os.path.join(d, 'joystick.ppm'))
        check(q.click(24, 173, shot), 'Not clicked: Layer Enabled')
        check(q.click(111, 355, shot), 'Not clicked: Use (Joystick Options)')
        time.sleep(1)
        n = len(q.log())
        check(q.click(175, 287, shot), 'Not clicked: Optimal Settings')
        check(q.wait_log(r'Optimal Settings: every setting Automatic', 5, start=n), 'Not set: Optimal Settings')
        time.sleep(1)
        start = len(q.log())
        check(q.click(165, 355, shot), 'Not clicked: Boot')
        m = q.wait_log(r'boot #02', 60, start=start)
        check(m, 'Not rebooted: no second boot')
        m2 = q.wait_log(r'boot settings[^\n]*(?=\n)', 30, start=m.start())
        check(m2 and 'joystick layer off' in m2.group(0) and 'fast RAM all' in m2.group(0) and 'display updates automatic' in m2.group(0),
              'Not applied: Optimal Settings (%s)' % (m2.group(0) if m2 else 'no settings line'))
        no_bad(q)
    os.remove(img)
    img = boot_copy(d)
    settings_block(img, {2: 3, 3: 0x20000000, 4: 0, 5: 2, 6: 0x5B575658, 7: 0x31524C41, 8: 0x23454EFF, 9: 0,
                         11: dm, 14: 0x10000, 48: 0, 49: 3, 57: 0x5A5A0001, 58: ~0x5A5A0001}, version=CFG_VERSION + 1)
    with Q.Qemu('auto-later', os.path.join(d, 'later'), scsi(0, img) + scsi(1, hdf)) as q:
        m = q.wait_log(r'\[s2\] automatic settings ([0-9a-f]{8})', 60)
        check(m and m.group(1) == '0000000a', 'Not kept: Display Updates of a version %d block (%s)' % (CFG_VERSION + 1, m.group(0) if m else 'no line'))
        m2 = q.wait_log(r'\[vecs\] boot settings[^\n]*(?=\n)', 60, start=m.end())
        check(m2 and 'display every second frame' in m2.group(0), 'Not applied: Display Updates Every Second Frame (%s)' % (m2.group(0) if m2 else 'no settings line'))
        check(q.wait_log(r'SetSwitch on', 120, start=m2.end()), 'Not reached: Workbench drawn every second frame')
        no_bad(q)
    os.remove(img)
    return 'memory and display mode fell back to Automatic; entries resolved; Optimal Settings applied; version %d block: every second frame' % (CFG_VERSION + 1)


def t_profiles(args, d):
    """Profiles page (bootmenu.c, docs/bootmenu.md "Profiles"): Joystick Options Layer Enabled, Use; Hardware Options
    Chip Set SAGA, Display Updates Every Second Frame, Use; Profiles...,
    Save As "game" (profile 1), Save As "gamex" (profile 2), Delete profile 2, Rename profile 1 to
    "games"; Cancel, Optimal Settings, Boot: the chip set is AGA, the layer off and Display Updates Automatic after the ColdReboot.
    Then a Mac restart with key 1 held through the stage 2 countdown: profile 1 in effect without the menu
    (ColdReboot), the chip set is SAGA, the layer on and every second frame drawn"""
    hdf = prep_hdf(args, d)
    img = boot_copy(d)
    shot = os.path.join(d, 'p.ppm')
    def typ(q, text):
        for ch in text: q.sendkey(ch); time.sleep(0.2)
    with Q.Qemu('profiles', d, scsi(0, img, snapshot=False) + scsi(1, hdf)) as q:
        menu_button(q)
        check(q.wait_log(r'Early Startup Control', 60), 'Not opened: Early Startup Control')
        q.mouse_button(0); time.sleep(2)
        check(q.click(465, 150, shot), 'Not clicked: Joystick Options...')
        time.sleep(1)
        check(q.click(24, 173, shot), 'Not clicked: Layer Enabled')
        check(q.click(111, 355, shot), 'Not clicked: Use (Joystick Options)')
        time.sleep(1)
        check(q.click(465, 118, shot), 'Not clicked: Hardware Options...')
        time.sleep(1)
        check(q.click(38, 184, shot), 'Not clicked: Chip Set SAGA')
        for i in range(2):                      # Display Updates: Every Frame, then Every Second Frame
            check(q.click(195, 244, shot), 'Not clicked: Display Updates')
            time.sleep(0.5)
        q.screendump(os.path.join(d, 'hardware.ppm'))
        check(q.click(111, 355, shot), 'Not clicked: Use (Hardware Options)')
        time.sleep(1)
        check(q.click(465, 214, shot), 'Not clicked: Profiles...')
        time.sleep(1)
        n = len(q.log())
        check(q.click(250, 276, shot), 'Not clicked: Name')
        typ(q, 'game')
        check(q.click(510, 96, shot), 'Not clicked: Save As')
        check(q.wait_log(r'\[bootmenu\] profile 1 saved: game\n', 10, start=n), 'Not saved: profile 1 game')
        n = len(q.log())
        check(q.click(300, 276, shot), 'Not clicked: Name (end)')
        typ(q, 'x')
        time.sleep(0.5)
        q.screendump(os.path.join(d, 'typed.ppm'))
        check(q.click(510, 96, shot), 'Not clicked: Save As')
        check(q.wait_log(r'\[bootmenu\] profile 2 saved: gamex\n', 10, start=n), 'Not saved: profile 2 gamex')
        time.sleep(1)
        q.screendump(os.path.join(d, 'profiles.ppm'))
        n = len(q.log())
        check(q.click(200, 124, shot), 'Not clicked: profile 2 in the list')
        check(q.click(510, 174, shot), 'Not clicked: Delete')
        check(q.wait_log(r'\[bootmenu\] profile 2 deleted', 10, start=n), 'Not deleted: profile 2')
        n = len(q.log())
        check(q.click(200, 109, shot), 'Not clicked: profile 1 in the list')
        check(q.click(300, 276, shot), 'Not clicked: Name (end)')
        typ(q, 's')
        check(q.click(510, 135, shot), 'Not clicked: Rename')
        check(q.wait_log(r'\[bootmenu\] profile 1 renamed: games\n', 10, start=n), 'Not renamed: profile 1')
        time.sleep(1)
        check(q.click(527, 355, shot), 'Not clicked: Cancel (Profiles)')
        time.sleep(1)
        check(q.click(175, 287, shot), 'Not clicked: Optimal Settings')
        time.sleep(1)
        start = len(q.log())
        check(q.click(165, 355, shot), 'Not clicked: Boot')
        m = q.wait_log(r'boot #02', 60, start=start)
        check(m, 'Not rebooted: no second boot')
        m2 = q.wait_log(r'boot settings[^\n]*(?=\n)', 30, start=m.start())
        check(m2 and 'chip set AGA' in m2.group(0) and 'joystick layer off' in m2.group(0) and 'display updates automatic' in m2.group(0), 'Not applied: Optimal Settings (%s)' % (m2.group(0) if m2 else 'none'))
        check(q.wait_log(r'SetSwitch on', 120, start=m.start()), 'Not reached: Workbench')
        no_bad(q)
    # a Mac restart (a new qemu on the same boot disk; qemu's system_reset aborts in translate.c with
    # this ROM), key 1 held through the countdown
    with Q.Qemu('profiles-key', os.path.join(d, 'key'), scsi(0, img, snapshot=False) + scsi(1, hdf)) as q:
        start = 0
        check(q.wait_log(r'taking over', 90), 'Not reached: stage 2 countdown after the restart')
        q.sendkey('1', 5000)
        check(q.wait_log(r'number key held: profile 1', 20, start=start), 'Not seen: key 1 at the takeover')
        m = q.wait_log(r'\[bootmenu\] profile 1: games \(number key\), ColdReboot', 60, start=start)
        check(m, 'Not chosen: profile 1 by its number key')
        m2 = q.wait_log(r'boot settings[^\n]*(?=\n)', 60, start=m.end())
        check(m2 and 'chip set SAGA' in m2.group(0) and 'joystick layer on' in m2.group(0) and 'display every second frame' in m2.group(0), 'Not applied: profile 1 (%s)' % (m2.group(0) if m2 else 'none'))
        check('Early Startup Control (mouse button held)' not in q.log()[start:], 'Opened: the menu on a number-key start')
        check(q.wait_log(r'SetSwitch on', 120, start=m2.end()), 'Not reached: Workbench with profile 1')
        no_bad(q)
    os.remove(img)
    return 'Save As, Delete, Rename; Optimal Settings; key 1 started profile 1 without the menu'


def wav_left(path):
    """(rate, left channel samples, right channel samples) of a 16-bit PCM WAV (RIFF sizes not used, as
    in tone)"""
    d = open(path, 'rb').read()
    check(d[:4] == b'RIFF' and d[8:12] == b'WAVE', 'Not analysed: no WAV header')
    _, ch, rate, _, _, bits = struct.unpack('<HHIIHH', d[20:36])
    p = 12
    while p + 8 <= len(d) and d[p:p + 4] != b'data':
        p += 8 + struct.unpack('<I', d[p + 4:p + 8])[0]
    raw = d[p + 8:]
    raw = raw[:len(raw) // (2 * ch) * 2 * ch]
    a = struct.unpack('<%dh' % (len(raw) // 2), raw)
    return rate, a[::ch], a[min(1, ch - 1)::ch]                # MAME writes a third channel, silent


def unheld(x, rate, start):
    """MAME's WAV, which begins with the machine: nothing before start (seconds: the Mac's chime), and 0 where the sound chip holds
    a level, 5 ms and longer (its FIFO is empty: it repeats the last sample, as the real one does)"""
    x, i, n = list(x), int(start * rate), rate // 200
    x[:i] = [0] * i
    while i < len(x):
        j = i
        while j < len(x) and x[j] == x[i]: j += 1
        if j - i >= n: x[i:j] = [0] * (j - i)
        i = j
    return x


def peaks(rate, x, y, skip):
    """(start sample, left peak, right peak) of each 10 ms window from skip seconds on"""
    w = rate // 100
    return [(i, max(abs(v) for v in x[i:i + w]), max(abs(v) for v in y[i:i + w]))
            for i in range(int(skip * rate), min(len(x), len(y)) - w, w)]


def played(seg):
    """per sample: False inside a run of 20 or more equal samples (qemu's WAV holds such gaps when the
    host is loaded: 0.27 s of one second beside other qemu runs, 2026-12-11)"""
    p = [True] * len(seg)
    i = 0
    while i < len(seg):
        j = i
        while j + 1 < len(seg) and seg[j + 1] == seg[i]: j += 1
        if j - i + 1 >= 20: p[i:j + 1] = [False] * (j - i + 1)
        i = j + 1
    return p


def segment_a(rate, x, y, skip):
    """bench/paulatest segment A on the left channel x: the first stretch louder than 1000 after skip
    seconds, in a 10 ms window with the right channel y below 300 (the Mac's startup sounds, on both,
    end later than skip when the host is loaded: at 4.75-8.5 s beside other qemu runs, 2026-12-11); its
    loop part (0.3 s to 3.3 s after the onset) -> (frequency, high-frequency ratio): the
    energy of the first difference against the signal's, divided by that of a pure sine of the same
    frequency (1.0 = a clean sine; resampling images and noise raise it, filters lower it); both over
    the samples played (played)"""
    import math
    on = next((i for i, pl, pr in peaks(rate, x, y, skip) if pl > 1000 and pr < 300), None)
    on = on if on is None else next(i for i in range(on, len(x)) if abs(x[i]) > 1000)
    check(on is not None, 'Not heard: segment A (left channel silent)')
    seg = x[on + int(0.3 * rate):on + int(3.3 * rate)]
    check(len(seg) > rate, 'Not complete: segment A in the WAV')
    p = played(seg)
    n = sum(p)
    check(n > rate, 'Not complete: segment A in the WAV, %d samples played' % n)
    m = sum(v for v, q in zip(seg, p) if q) / n
    seg = [v - m for v in seg]
    pairs = [i for i in range(1, len(seg)) if p[i - 1] and p[i]]
    f = sum(1 for i in pairs if seg[i - 1] < 0 <= seg[i]) / (n / rate)
    e = sum(v * v for v, q in zip(seg, p) if q)
    ed = sum((seg[i] - seg[i - 1]) ** 2 for i in pairs)
    return f, (ed / e) / (2 - 2 * math.cos(2 * math.pi * f / rate))


def segment_f(rate, x):
    """bench/paulatest segment F, the last sound on the left channel: its frequency in the second that
    ends 0.5 s before its last sample louder than 1000, over the samples played (played)"""
    last = next((i for i in range(len(x) - 1, -1, -1) if abs(x[i]) > 1000), None)
    check(last is not None and last > int(2 * rate), 'Not heard: segment F (left channel silent)')
    seg = x[last - int(1.5 * rate):last - int(0.5 * rate)]
    p = played(seg)
    n = sum(p)
    check(n > 0.3 * rate, 'Not played: segment F, %d of %d samples in its last second' % (n, len(seg)))
    m = sum(v for v, q in zip(seg, p) if q) / n
    return sum(1 for i in range(1, len(seg)) if p[i - 1] and p[i] and seg[i - 1] - m < 0 <= seg[i] - m) / (n / rate)


# seconds of the WAV before bench/paulatest: the Mac startup sounds end by 4.1 s; segment A starts once
# Workbench is up (8.0 s measured), which a faster startup moves earlier
PAULA_SKIP = 5


def t_paula(args, d):
    """Paula levels (cart/paula.c, audio.c; Hardware Options, Paula): one boot per level, the level set in
    a settings block of the boot disk (the other settings automatic); bench/paulatest from
    S:User-Startup with qemu's WAV output. Segment A (channel 0, left, 554.2 Hz loop): Disabled silent
    on the left (audio.device in segment D still heard on the right); the DMA's end gives an interrupt,
    audio.device one at each buffer's end to a program that enabled it (segment D, 600 cycles); Minimum, Standard and Maximum at
    554.2 Hz (2 %), Maximum's filters lowering the high-frequency ratio below Minimum's; the CPU cost of
    each level from the cartridge's log. Segment F (channel 0 at period 80, below the real chip's DMA
    limit of 124): 150 buffer ends of 2048 samples timed by ReadEClock give 3546895 / 80 = 44336 samples/s
    at every level (10 %: the channel follows the wall clock within 50 ms, and a catch-up after a stall
    of qemu's sound chip can join two buffer ends into one interrupt, -5.7 % seen beside other qemu runs),
    its tone 692.8 Hz (2 %) in the WAV at Minimum, Standard and Maximum (a period raised to 124: 28604
    samples/s, 447.0 Hz). Segments E1 and E2 (attached channels) at the three levels: the envelope's time and levels, the two
    periods and how long each lasts, as WinUAE plays them (bench/winref.py attach, tests/ref/winuae/paulatest-aga.txt)"""
    hdf = prep_hdf(args, d, [(os.path.join(OUT, 'paulatest'), 'c/paulatest')], ['paulatest'])
    sys.path.insert(0, os.path.join(BOOT, 'bench'))
    names = ['Disabled', 'Minimum', 'Standard', 'Maximum']
    res = {}
    # MAME's 68040 has no time left for the tasks at Standard with three channels and the chip set's picture drawn (docs/tests.md)
    levels = range(2) if args.bed == 'mame' else range(4)
    for lvl in levels:
        sub = os.path.join(d, names[lvl].lower())
        os.makedirs(sub, exist_ok=True)
        img = os.path.join(sub, 'HD00_512.hda')
        clone(boot_img(), img)
        settings_block(img, {2: 3, 3: 0, 4: 0, 5: 2, 6: 0x5B575658, 7: 0x31524C41, 8: 0x23454EFF, 9: 0, 11: 0, 14: 0,
                             48: 0x00FF03FF & ~0x0200, 49: lvl})
        wav = os.path.join(sub, 'paula.wav')
        if os.path.exists(wav): os.remove(wav)
        with machine(args, 'paula-' + names[lvl], sub, hdf, img=img, wav=wav) as q:
            m = q.wait_log(r'boot settings[^\n]*Paula (\w+)\W', 90)   # \W: the word received whole
            start = q.now if args.bed == 'mame' else 0
            check(m and m.group(1) == names[lvl], 'Not set: Paula %s (%s)' % (names[lvl], m.group(0) if m else 'no line'))
            check(q.wait_log(r'\[pt\] E2 done', 180), 'Not played: paulatest (%s)' % names[lvl])
            check(q.wait_log(r'\[pt\] A done, interrupt at the end', 5), 'Not raised: the interrupt when a channel\'s DMA ends (%s)' % names[lvl])
            rx = r'\[pt\] D done, write error 00, AUD0 handler calls [0-9a-f]{8}, AUD1 ([0-9a-f]{8})'
            dm = q.wait_log(rx, 5) or re.search(rx, re.sub(r'\[paula\] level[^\n]*\n', '', q.log()))   # the tick's line within it
            check(dm and 300 <= int(dm.group(1), 16) <= 600, 'Not raised: audio.device\'s interrupts at its 600 buffer ends (%s): %s'
                  % (names[lvl], int(dm.group(1), 16) if dm else 'no line'))
            fm = q.wait_log(r'\[pt\] F done, ([0-9a-f]{8}) buffer ends in E-clock ([0-9a-f]{16}) to ([0-9a-f]{16}) at ([0-9a-f]{8}) Hz', 30)
            check(fm, 'Not played: paulatest segment F (%s)' % names[lvl])
            c = q.wait_log(r'\[paula\] level %s: (\d+) per mille' % names[lvl], 10)
            check(c, 'Not measured: CPU cost of %s' % names[lvl])
            q.sleep(1)
            no_bad(q)
        os.remove(img)
        rate, x, y = wav_left(wav)
        if args.bed == 'mame': x, y = (unheld(v, rate, start) for v in (x, y))
        cost = int(c.group(1))
        ends = int(fm.group(1), 16)
        et = int(fm.group(3), 16) - int(fm.group(2), 16)
        check(ends == 150 and et > 0, 'Not timed: segment F (%s), %d buffer ends in %d E-clocks' % (names[lvl], ends, et))
        sps = ends * 2048 * int(fm.group(4), 16) / et
        check(abs(sps - 44336.2) <= 44336.2 * 0.1, 'Not matched: %s period 80 at %.0f samples/s (44336)' % (names[lvl], sps))
        if lvl == 0:
            # left alone (Paula's segments A, E2, F), or left at all once segment D's audio.device
            # sound has begun on the right (the startup sounds, on both channels, are over by then)
            pk = peaks(rate, x, y, PAULA_SKIP)
            d0 = next((i for i, pl, pr in pk if pr > 300 and pl < 300), len(x))
            peak = max((pl for i, pl, pr in pk if pr < 300 or i >= d0), default=0)
            check(peak < 300, 'Not silent: Paula Disabled, left channel peak %d (sounds on both channels before segment D left out)' % peak)
            res[lvl] = (0, 0, cost, sps, 0)
        else:
            f, hf = segment_a(rate, x, y, PAULA_SKIP)
            check(abs(f - 554.2) <= 554.2 * 0.02, 'Not matched: %s pitch %.1f Hz (554.2 Hz)' % (names[lvl], f))
            ff = segment_f(rate, x)
            check(abs(ff - 692.8) <= 692.8 * 0.02, 'Not matched: %s period 80 pitch %.1f Hz (692.8 Hz)' % (names[lvl], ff))
            import winref
            got, want = winref.attach(rate, x, y), [float(v) for v in winref.lines('paulatest', 'aga')[-1].split()[1:]]
            # E1, E2: ms, levels to the highest, ms a cycle, ms a period lasts (one more cycle or less at its ends)
            check(all(abs(g - v) <= t for g, v, t in zip(got, want, (1.3, .03, .03, .03, .03, .02, .04, 1.2, 1.2))), 'Not as in WinUAE: attached channels (%s): %s, WinUAE %s'
                  % (names[lvl], ' '.join('%.3f' % v for v in got), ' '.join('%.3f' % v for v in want)))
            res[lvl] = (f, hf, cost, sps, ff)
    if len(res) == 4: check(res[2][1] < res[1][1], 'Not resampled cleanly: Standard high-frequency ratio %.3f, Minimum %.3f' % (res[2][1], res[1][1]))
    if len(res) == 4: check(res[3][1] < res[2][1], 'Not filtered: Maximum high-frequency ratio %.3f, Standard %.3f' % (res[3][1], res[2][1]))
    return '; '.join('%s %s%d per mille, period 80 %.0f samples/s%s' % (names[l], ('%.1f Hz hf %.3f, ' % res[l][:2]) if l else 'silent, ',
                     res[l][2], res[l][3], (' %.1f Hz' % res[l][4]) if l else '') for l in levels)


def tone(path, pitch=False, start=0):
    """(frequency, duration) of the tone in a 16-bit PCM WAV; the RIFF sizes are not used (a WAV
    of a qemu that did not quit cleanly has them 0). The frequency is the periods over the whole duration, so a gap lowers it;
    pitch: the median over every 20 periods in a row, which the gaps of a busy host leave as it is; start: seconds of the WAV left out"""
    d = open(path, 'rb').read()
    check(d[:4] == b'RIFF' and d[8:12] == b'WAVE' and d[12:16] == b'fmt ', 'Not analysed: no WAV header')
    _, ch, rate, _, _, bits = struct.unpack('<HHIIHH', d[20:36])
    sw = bits // 8
    p = 12
    while p + 8 <= len(d) and d[p:p + 4] != b'data':
        p += 8 + struct.unpack('<I', d[p + 4:p + 8])[0]
    raw = d[p + 8 + int(start * rate) * 2 * ch:]
    raw = raw[:len(raw) // (2 * ch) * 2 * ch]
    check(sw == 2, 'Not analysed: WAV sample width %d' % sw)
    left = struct.unpack('<%dh' % (len(raw) // 2), raw)[::ch]
    peak = max(abs(v) for v in left) if left else 0
    check(peak > 1000, 'Not heard: WAV silent (peak %d)' % peak)
    thr = peak // 4
    idx = [i for i, v in enumerate(left) if abs(v) > thr]
    a, b = idx[0], idx[-1]
    seg = left[a:b]
    cross = sum(1 for i in range(1, len(seg)) if seg[i - 1] < 0 <= seg[i])
    dur = (b - a) / rate
    if pitch:
        at = [i - seg[i] / (seg[i] - seg[i - 1]) for i in range(1, len(seg)) if seg[i - 1] < 0 <= seg[i]]
        n = sorted(y - x for x, y in zip(at, at[20:]))
        check(len(n) > 200, 'Not analysed: %d periods' % len(n))
        return 20 * rate / n[len(n) // 2], dur
    return cross / dur if dur else 0, dur


def t_sound(args, d):
    hdf = prep_hdf(args, d, [(os.path.join(OUT, 'audtest'), 'c/audtest')], ['audtest'])
    wav = os.path.join(d, 'sound.wav')
    if os.path.exists(wav): os.remove(wav)
    img = None
    if args.bed == 'mame':                        # Automatic takes Maximum there, whose filter this CPU does not keep up with (docs/tests.md)
        img = boot_copy(d)
        settings_block(img, {**CFG_AUTO, 48: AUTO_ALL & ~0x200, 49: 2}, CFG_VERSION)
    with machine(args, 'sound', d, hdf, img=img, bench=True, wav=wav) as q:
        # MAME's WAV begins with the machine: the Mac's chime, and the level the empty FIFO holds until the first write
        check(q.wait_log(r'\[audtest\] tone', 120), 'Not reached: audtest')
        start = q.now if args.bed == 'mame' else 0
        check(q.wait_log(r'\[audtest\] done, errors 0000', 120), 'Not played: audtest (no "done, errors 0000")')
        q.sleep(1)
    hz, dur = tone(wav, pitch=True, start=start)              # the gaps of a busy host count in the duration alone
    check(abs(hz - 998.6) <= 998.6 * 0.02, 'Not matched: pitch %.1f Hz (998.6 Hz expected)' % hz)
    check(abs(dur - 1.0) <= 0.15, 'Not matched: duration %.2f s (1.00 s expected)' % dur)
    return '%.1f Hz, %.2f s' % (hz, dur)


def free_port():
    s = socket.socket(); s.bind(('127.0.0.1', 0)); p = s.getsockname()[1]; s.close()
    return p


def t_serial(args, d):
    hdf = prep_hdf(args, d, [(os.path.join(OUT, 'sertest'), 'c/sertest')], ['Run >NIL: sertest'])
    port = free_port()
    ser = ['-chardev', 'socket,id=sa,host=127.0.0.1,port=%d,server=on,wait=off' % port, '-serial', 'chardev:sa']
    with Q.Qemu('serial', d, rom_args(hdf), extra_serial=ser) as q:
        r = subprocess.run(PY + [os.path.join(BOOT, 'bench', 'sertest_host.py'), 'tcp:127.0.0.1:%d' % port,
                                 '--wait', '180', '--log', os.path.join(d, 'host.log')],
                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=900)
        with open(os.path.join(d, 'host.txt'), 'w') as f: f.write(r.stdout)
        fails = [l for l in r.stdout.split('\n') if l.startswith('FAIL')]
        passes = [l for l in r.stdout.split('\n') if l.startswith('PASS')]
        check(r.returncode == 0 and passes, 'Not passed: %d check(s) failed, first %r' % (len(fails), fails[:1] or r.stdout[-200:]))
        # serial.device's receive interrupt (Mac level 4): a good part of the characters taken by it
        # (the rest by the VIA tick, which runs often under qemu: 45-70 % seen), fewer interrupts than
        # twice the characters (no interrupt storm)
        import re
        m = q.wait_log(r'unit closed: (\d+) characters received, (\d+) by the receive interrupt, (\d+) interrupts', 10)
        check(m, 'Not logged: serial.device counters at the close')
        rx, rxi, irqs = (int(v) for v in m.groups())
        check(rxi * 4 > rx and irqs < 2 * rx, 'Not interrupt driven: %d of %d characters by the interrupt, %d interrupts' % (rxi, rx, irqs))
        no_bad(q)
        use = istack_use(q)
    return '%d checks passed, %d of %d characters by the receive interrupt; interrupt stack deepest %s bytes' % (len(passes), rxi, rx, use)


def t_midi(args, d):
    """MIDI mode of serial.device (cart/devices/serial.c) and its settings. The Mac startup measures no
    clock on qemu's SCC (stage 2, sccclk.h: no TRxC clock, nothing sent). Early Startup Control, Serial
    Options: MIDI Clock Automatic (None), Paula Serial Automatic (Modem Port); MIDI Clock 1 MHz, Save,
    Boot. After the ColdReboot serial.device has the clock for both ports and bench/sertest_host.py
    scenario midi passes (31250 accepted, transfers and MIDI messages at 31250: qemu ignores the clock
    source, so this is the data path at the nominal rate). The saved block is version 5 with the clock
    and the setting manual; the next Mac startup hands it over again"""
    hdf = prep_hdf(args, d, [(os.path.join(OUT, 'sertest'), 'c/sertest')], ['Run >NIL: sertest'])
    img = boot_copy(d)
    port = free_port()
    ser = ['-chardev', 'socket,id=sa,host=127.0.0.1,port=%d,server=on,wait=off' % port, '-serial', 'chardev:sa']
    shot = os.path.join(d, 'p.ppm')
    with Q.Qemu('midi', d, scsi(0, img, snapshot=False) + scsi(1, hdf), extra_serial=ser) as q:
        m = q.wait_log(r'\[s2\] TRxC clock: modem port (\d+) kHz \((\d+) CTS changes\), printer port (\d+) kHz', 60)
        check(m and m.group(1) == '0' and m.group(3) == '0', 'Not measured: TRxC clock (%s)' % (m.group(0) if m else 'no line'))
        menu_button(q)
        check(q.wait_log(r'Early Startup Control', 60), 'Not opened: Early Startup Control')
        q.mouse_button(0); time.sleep(2)
        n = len(q.log())
        check(q.click(465, 182, shot), 'Not clicked: Serial Options...')
        for e in ('Automatic (None)', 'Automatic (Modem Port)', 'Automatic (Enabled)'):
            check(q.wait_log(r'\[bootmenu\] entry: ' + e.replace('(', '\\(').replace(')', '\\)'), 10, start=n), 'Not shown: ' + e)
        time.sleep(1)
        q.screendump(os.path.join(d, 'serial_options.ppm'))
        for i in range(3):                                   # Automatic -> None -> 0.5 MHz -> 1 MHz
            check(q.click(300, 295, shot), 'Not clicked: MIDI Clock')
            time.sleep(0.5)
        q.screendump(os.path.join(d, 'midi_1mhz.ppm'))
        check(q.click(319, 355, shot), 'Not clicked: Save (Serial Options)')
        ms = q.wait_log(r'settings saved to block (\d+)', 20)
        check(ms, 'Not saved: settings')
        sblk = int(ms.group(1))
        time.sleep(1)
        start = len(q.log())
        check(q.click(165, 355, shot), 'Not clicked: Boot')
        m = q.wait_log(r'boot #02', 60, start=start)
        check(m, 'Not rebooted: no second boot')
        check(q.wait_log(r'serial\.device 40\.1:[^\n]*MIDI Clock 2/2', 60, start=m.start()), 'Not applied: MIDI Clock 1 MHz (serial.device)')
        r = subprocess.run(PY + [os.path.join(BOOT, 'bench', 'sertest_host.py'), 'tcp:127.0.0.1:%d' % port, '--scenario', 'midi',
                                 '--wait', '240', '--log', os.path.join(d, 'host.log')],
                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=900)
        with open(os.path.join(d, 'host.txt'), 'w') as f: f.write(r.stdout)
        fails = [l for l in r.stdout.split('\n') if l.startswith('FAIL')]
        passes = [l for l in r.stdout.split('\n') if l.startswith('PASS')]
        check(r.returncode == 0 and passes, 'Not passed: %d check(s) failed, first %r' % (len(fails), fails[:1] or r.stdout[-200:]))
        check('[dev] serial.device: MIDI mode, TRxC x32' in q.log()[m.start():], 'Not set up: MIDI mode (TRxC x32)')
        no_bad(q)
    with open(img, 'rb') as f:
        f.seek(sblk * 512); b = struct.unpack('>128I', f.read(512))
    check(b[0] == 0x414F5343 and b[1] == CFG_VERSION and (b[9] >> 16) & 0x1F == 0x0A and not (b[48] & 0x1000) and (b[48] & 0x2000),
          'Not saved: version %d block with MIDI Clock 1 MHz (version %d, [9] %08x, mask %08x)' % (CFG_VERSION, b[1], b[9], b[48]))
    with Q.Qemu('midi-restart', os.path.join(d, 'restart'), scsi(0, img) + scsi(1, hdf)) as q:
        m = q.wait_log(r'\[s2\] automatic settings ([0-9a-f]{8})', 60)
        m2 = q.wait_log(r'serial \[48\] ([0-9a-f]{8})', 30)
        check(m and m2 and not int(m.group(1), 16) & 0x1000 and int(m2.group(1), 16) & 0x1F0000 == 0x0A0000,
              'Not handed over: saved MIDI Clock (%s, %s)' % (m.group(0) if m else '-', m2.group(0) if m2 else '-'))
    os.remove(img)
    return '%d checks at 31250 passed; MIDI Clock saved (version %d) and handed over at the next Mac startup' % (len(passes), CFG_VERSION)


def t_paulaser(args, d):
    """Paula's serial port on the SCC (cart/devices/serial.c): bench/paulaser drives SERPER, SERDAT,
    SERDATR, the TBE and RBF interrupts and ADKCON UARTBRK on the modem port, against
    bench/paulaser_host.py; a settings block (version 5) with MIDI Clock 1 MHz on both ports, so
    SERPER 112 (31388 baud) is taken as 31250 through the TRxC clock (qemu ignores the clock source:
    the data path at the nominal rate)"""
    hdf = prep_hdf(args, d, [(os.path.join(OUT, 'paulaser'), 'c/paulaser')], ['Run >NIL: paulaser'])
    img = boot_copy(d)
    settings_block(img, {2: 3, 3: 0, 5: 2, 6: 0x5B575658, 7: 0x31524C41, 8: 0x23454EFF, 9: 0x000A0000, 48: 0x00FF2FFF, 49: 1}, version=5)
    port = free_port()
    ser = ['-chardev', 'socket,id=sa,host=127.0.0.1,port=%d,server=on,wait=off' % port, '-serial', 'chardev:sa']
    with Q.Qemu('paulaser', d, scsi(0, img) + scsi(1, hdf), extra_serial=ser) as q:
        r = subprocess.run(PY + [os.path.join(BOOT, 'bench', 'paulaser_host.py'), 'tcp:127.0.0.1:%d' % port,
                                 '--wait', '240', '--log', os.path.join(d, 'host.log')],
                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=900)
        with open(os.path.join(d, 'host.txt'), 'w') as f: f.write(r.stdout)
        m = q.wait_log(r'\[paulaser\] done, errors ([0-9a-f]{8})', 60)
        fails = [l for l in r.stdout.split('\n') if l.startswith('FAIL')]
        passes = [l for l in r.stdout.split('\n') if l.startswith('PASS')]
        check(r.returncode == 0 and passes, 'Not passed (host): %d check(s) failed, first %r' % (len(fails), fails[:1] or r.stdout[-200:]))
        check(m and m.group(1) == '00000000', 'Not passed (Amiga side): %s' % (m.group(0) if m else 'no "done" line'))
        check('[dev] Paula serial port: MIDI mode, TRxC x32' in q.log(), 'Not set up: MIDI mode for SERPER 112')
        no_bad(q)
    os.remove(img)
    return '%d host checks, Amiga side without errors; SERPER 112 in MIDI mode' % len(passes)


def t_seriallink(args, d):
    """the serial link over Wi-Fi (docs/serial-midi.md "Serial link over Wi-Fi"; cart/scsi.c serlink_tick, cart/devices/
    serial.c "Wi-Fi link"): a DaynaPORT (tests/qemu-scsi-daynaport.patch) at SCSI ID 4 on a -netdev dgram to
    bench/serlink_peer.py, the host 169.254.10.20. Early Startup Control, Serial Options: Wi-Fi Link Peer typed
    (169.254.10.20), Save, Boot. After the ColdReboot serial.device has unit 0 on the link and bench/serlink runs its
    steps against the peer: 32768 bytes each way compared (the first frames broadcast, the later ones to the peer once
    one of its frames came), the peer's skipped frame number counted lost, its repeated frame dropped, its frame with a
    wrong checksum not taken and a frame from another host ignored; 100 echoes of 8 bytes timed; Paula's serial port
    on the link both ways; the peer's ARP request answered. The saved block is version 8 with the link and its peer;
    the next Mac startup hands them over (HWINFO[48] bit 21, [49]) and, without a DaynaPORT, leaves the link off"""
    hdf = prep_hdf(args, d, [(os.path.join(OUT, 'serlink'), 'c/serlink')], ['Run >NIL: serlink'])
    img = boot_copy(d)
    shot = os.path.join(d, 'p.ppm')
    rep, ptxt = os.path.join(d, 'peer.json'), os.path.join(d, 'peer.txt')
    if os.path.exists(rep): os.remove(rep)
    us = []
    for _ in range(2):
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); s.bind(('127.0.0.1', 0)); us.append(s.getsockname()[1]); s.close()
    pout = open(ptxt, 'w')
    peer = subprocess.Popen(PY + [os.path.join(BOOT, 'bench', 'serlink_peer.py'), '127.0.0.1:%d' % us[0], '--to', '127.0.0.1:%d' % us[1],
                                  '--ip', '169.254.10.20', '--wait', '500', '--report', rep], stdout=pout, stderr=subprocess.STDOUT)
    net = ['-netdev', 'dgram,id=n0,local.type=inet,local.host=127.0.0.1,local.port=%d,remote.type=inet,remote.host=127.0.0.1,remote.port=%d' % (us[1], us[0]),
           '-device', 'scsi-daynaport,scsi-id=4,netdev=n0,mac=02:00:00:4e:4c:04']
    try:
        with Q.Qemu('seriallink', d, scsi(0, img, snapshot=False) + scsi(1, hdf) + net) as q:
            menu_button(q)
            check(q.wait_log(r'Early Startup Control', 60), 'Not opened: Early Startup Control')
            q.mouse_button(0); time.sleep(2)
            n = len(q.log())
            check(q.click(465, 182, shot), 'Not clicked: Serial Options...')
            time.sleep(1)
            check(q.click(439, 221, shot), 'Not clicked: Wi-Fi Link Peer')
            for ch in '169.254.10.20': q.sendkey({'.': 'dot'}.get(ch, ch)); time.sleep(0.2)
            q.sendkey('ret'); time.sleep(1)
            q.screendump(os.path.join(d, 'serial_options.ppm'))
            check(q.click(319, 355, shot), 'Not clicked: Save (Serial Options)')
            check(q.wait_log(r'\[bootmenu\] Wi-Fi link: 169\.254\.10\.20\n', 20, start=n), 'Not taken: Wi-Fi Link Peer 169.254.10.20')
            ms = q.wait_log(r'settings saved to block (\d+)', 20, start=n)
            check(ms, 'Not saved: settings')
            sblk = int(ms.group(1))
            time.sleep(1)
            start = len(q.log())
            check(q.click(165, 355, shot), 'Not clicked: Boot')
            m = q.wait_log(r'boot #02', 60, start=start)
            check(m, 'Not rebooted: no second boot')
            check(q.wait_log(r'serial\.device 40\.1:[^\n]*; modem port on the Wi-Fi link\n', 60, start=m.start()), 'Not on the link: serial.device unit 0')
            check(q.wait_log(r'\[serlink\] DaynaPORT at id 4, MAC 02:00:00:4[eE]:4[cC]:04, address 169\.254\.77\.4, peer 169\.254\.10\.20, UDP port 6811', 120, start=m.start()),
                  'Not found: the DaynaPORT for the link ("[serlink] DaynaPORT at id 4 ...")')
            mc = q.wait_log(r'\[serlink\] frames sent (\d+), taken (\d+), lost (\d+), dropped (\d+), not taken (\d+); bytes sent (\d+), taken (\d+); '
                            r'ARP answers (\d+), READ\(6\) (\d+), bus held (\d+), failed (\d+)', 500, start=m.start())
            md = q.wait_log(r'\[serlink\] done, errors ([0-9a-f]{8})', 120, start=m.start())
            log = q.log()[m.start():]
            no_bad(q)
    finally:
        try: peer.wait(30)
        except subprocess.TimeoutExpired: peer.kill(); peer.wait()
        pout.close()
    fails = [l for l in log.split('\n') if l.startswith('[serlink] FAIL')]
    check(md and md.group(1) == '00000000', 'Not passed (Amiga side): %s' % (fails[:2] or (md.group(0) if md else 'no "done" line')))
    check(os.path.exists(rep), 'Not written: the report of serlink_peer.py')
    with open(rep) as f: r = json.load(f)
    check(not r['fails'], 'Not passed (peer): %s' % '; '.join(r['fails'][:3]))
    check(mc, 'Not logged: the link\'s counters at the close of unit 0')
    sent, taken, lost, dropped, bad, bsent, btaken, arp, reads, held, failed = (int(v) for v in mc.groups())
    check((lost, dropped, bad) == (1, 1, 1), 'Not counted: the frame lost, dropped and not taken (%d, %d, %d; 1 each)' % (lost, dropped, bad))
    check(btaken == 32768 + 800 and bsent >= 5 + 32768 + 800 and arp >= 1 and not failed,
          'Not the bytes: %d taken (32768 + 800), %d sent (5 + 32768 + 800), %d ARP answers, %d failed' % (btaken, bsent, arp, failed))
    with open(img, 'rb') as f:
        f.seek(sblk * 512); b = struct.unpack('>128I', f.read(512))
    check(b[0] == 0x414F5343 and b[1] == CFG_VERSION and b[9] & 0x200000 and b[40] == 0xA9FE0A14 and b[41] == ~b[40] & 0xFFFFFFFF,
          'Not saved: version %d block with the link and its peer (version %d, [9] %08x, [40] %08x, [41] %08x)' % (CFG_VERSION, b[1], b[9], b[40], b[41]))
    with Q.Qemu('seriallink-restart', os.path.join(d, 'restart'), scsi(0, img) + scsi(1, hdf)) as q:
        m2 = q.wait_log(r'serial \[48\] ([0-9a-f]{8}) \[49\] ([0-9a-f]{8})', 90)
        check(m2 and int(m2.group(1), 16) & 0x200000 and m2.group(2) == 'a9fe0a14',
              'Not handed over: the saved link and peer (%s)' % (m2.group(0) if m2 else '-'))
        check(q.wait_log(r'\[serlink\] no DaynaPORT: the modem port\'s Wi-Fi link stays off', 120), 'Not logged: the link off without a DaynaPORT')
    os.remove(img)
    rt = r['rtt_ms']
    # the two-machine phases (docs/serial-midi.md "Two machines", "A machine and an emulator")
    t = os.path.join(d, 'kermit')
    os.makedirs(t, exist_ok=True)
    sh(['lha', 'xqw=' + t, KERMIT_LHA, 'kermit/bin/ckiker.exe'])
    rnd = random.Random(23)
    files = {f: bytes(rnd.randrange(256) for _ in range(6144)) for f in ('a.bin', 'b.bin')}
    for ph in ('pair', 'bridge'):
        os.makedirs(os.path.join(d, ph), exist_ok=True)
        for f, b in files.items():
            with open(os.path.join(d, ph, f), 'wb') as o: o.write(b)
    kermit = os.path.join(t, 'kermit', 'bin', 'ckiker.exe')
    nudp = serlink_bridge_udp(d)
    pr = serlink_two(args, d, kermit, files, False)
    br = serlink_two(args, d, kermit, files, True)
    return ('32 KB each way equal, %d frames sent and %d taken by the Amiga, 1 lost, 1 dropped, 1 not taken counted; %d ARP answers; '
            'echo round trip %.1f/%.1f/%.1f ms (min/median/max); Paula\'s serial port both ways; version %d block handed over; '
            'two machines: serlink PAIR and Kermit 6 KB each way equal, %d and %d link frames, %s; through serlink_bridge.py to the '
            'SCC on TCP: the same, %s; the bridge\'s UDP side on the loopback (%d datagrams back)'
            % (sent, taken, arp, rt['min'], rt['median'], rt['max'], CFG_VERSION, pr['relay']['A>B'], pr['relay']['B>A'],
               serlink_figures(pr), serlink_figures(br), nudp))


def serlink_pair_hdf(args, d, kermit, me, mine, other):
    """a test volume for one machine of seriallink's two-machine phases: "serlink PAIR <me>" (bench/serlink.c), then C-Kermit
    5A as test xfer runs it, A sending a.bin and then receiving, B the other way round; the received file copied to SYS:;
    "serlink SAY XFERDONE <me>" at the end"""
    os.makedirs(d, exist_ok=True)
    k = ['C:kermit <NIL: >NIL: -q -i -b 9600 -s %s' % mine, 'C:kermit <NIL: >NIL: -q -i -b 9600 -r']
    return prep_hdf(args, d, [(os.path.join(OUT, 'serlink'), 'c/serlink'), (kermit, 'c/kermit'), (os.path.join(d, '..', mine), mine)],
                    ['CD RAM:', 'Copy SYS:%s RAM:' % mine, 'serlink PAIR %s' % me] + (k if me == 'A' else k[::-1]) +
                    ['Copy RAM:%s SYS:%s' % (other, other), 'Wait 3', 'serlink SAY XFERDONE %s' % me])


def serlink_link_img(d, peer):
    """a copy of the boot image with a settings block that puts the modem port on the Wi-Fi link to peer (0: Any)"""
    os.makedirs(d, exist_ok=True)
    img = boot_copy(d)
    w = dict(CFG_AUTO); w.update({9: 0x200000, 40: peer, 41: ~peer})
    settings_block(img, w, CFG_VERSION)
    return img


SL_PAIR_RX = (r'\[serlink\] pair A: 32768 bytes each way in (\d+) ms', r'\[serlink\] pair A: echo (\d+) bytes: min (\d+) us, median (\d+) us, max (\d+) us')


def serlink_two(args, d, kermit, files, bridge):
    """seriallink's two-machine phases. bridge False: machines A and B, each with its modem port on the Wi-Fi link
    (DaynaPORT at SCSI ID 4, MAC 02:00:00:4e:4c:04 and :05, so 169.254.77.4 and 169.254.77.5, each the other's peer),
    their -netdev dgram joined by a relay here that counts the link's frames each way. bridge True: A's link (peer Any)
    to serlink_bridge.py --frames, which plays the host 169.254.10.20 and connects to B's modem port, the SCC on a TCP
    socket (-chardev socket, server). Both run serlink PAIR and C-Kermit both ways; the received files are compared
    from each volume. Returns A's figures and the relay's or the bridge's counters."""
    name = 'bridge' if bridge else 'pair'
    pd = os.path.join(d, name)
    hdf = {m: serlink_pair_hdf(args, os.path.join(pd, m.lower()), kermit, m, f, o)
           for m, f, o in (('A', 'a.bin', 'b.bin'), ('B', 'b.bin', 'a.bin'))}
    ip = lambda s: struct.unpack('>I', socket.inet_aton(s))[0]
    socks, ports = [], []
    for _ in range(4):
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); s.bind(('127.0.0.1', 0)); socks.append(s); ports.append(s.getsockname()[1])
    for s in socks[2:]: s.close()                                  # ports[2], ports[3]: qemu A's and B's own
    qa_port, qb_port = ports[2], ports[3]
    net = lambda local, remote, last: ['-netdev', 'dgram,id=n0,local.type=inet,local.host=127.0.0.1,local.port=%d,remote.type=inet,'
                                       'remote.host=127.0.0.1,remote.port=%d' % (local, remote),
                                       '-device', 'scsi-daynaport,scsi-id=4,netdev=n0,mac=02:00:00:4e:4c:%02x' % last]
    count = {'A>B': 0, 'B>A': 0, 'other': 0, 'bad': []}
    stop = threading.Event()
    proc = None
    if not bridge:
        img_a = serlink_link_img(os.path.join(pd, 'a'), ip('169.254.77.5'))
        img_b = serlink_link_img(os.path.join(pd, 'b'), ip('169.254.77.4'))
        args_a = scsi(0, img_a) + scsi(1, hdf['A'], snapshot=False) + net(qa_port, ports[0], 4)
        args_b = scsi(0, img_b) + scsi(1, hdf['B'], snapshot=False) + net(qb_port, ports[1], 5)
        ser_b = None

        def relay():
            ra, rb = socks[0], socks[1]
            want = {ra: (b'\xa9\xfe\x4d\x04', 'A>B', qb_port, rb), rb: (b'\xa9\xfe\x4d\x05', 'B>A', qa_port, ra)}
            while not stop.is_set():
                r, _, _ = select.select([ra, rb], [], [], 0.2)
                for s in r:
                    f, _ = s.recvfrom(4096)
                    src, key, to, out = want[s]
                    if len(f) >= 42 and f[12:14] == b'\x08\x00' and f[23] == 17 and f[36:38] == b'\x1a\x9b':
                        count[key] += 1
                        if f[26:30] != src: count['bad'].append('%s from %s' % (key, socket.inet_ntoa(f[26:30])))
                    else: count['other'] += 1
                    out.sendto(f, ('127.0.0.1', to))
        th = threading.Thread(target=relay, daemon=True); th.start()
    else:
        for s in socks[:2]: s.close()
        img_a = serlink_link_img(os.path.join(pd, 'a'), 0)
        args_a = scsi(0, img_a) + scsi(1, hdf['A'], snapshot=False) + net(qa_port, ports[0], 4)
        os.makedirs(os.path.join(pd, 'b'), exist_ok=True)
        args_b = scsi(0, boot_img()) + scsi(1, hdf['B'], snapshot=False)
        tport = free_port()
        ser_b = ['-chardev', 'socket,id=sa,host=127.0.0.1,port=%d,server=on,wait=off' % tport, '-serial', 'chardev:sa']
        rep = os.path.join(pd, 'bridge.json')
        if os.path.exists(rep): os.remove(rep)
        bout = open(os.path.join(pd, 'bridge.txt'), 'w')
        proc = subprocess.Popen(PY + [os.path.join(BOOT, 'serlink_bridge.py'), '--frames', '127.0.0.1:%d' % ports[0], '--to', '127.0.0.1:%d' % qa_port,
                                      '--tcp', '127.0.0.1:%d' % tport, '--report', rep], stdout=bout, stderr=subprocess.STDOUT)
    peer_a = 'any' if bridge else r'169\.254\.77\.5'
    try:
        with Q.Qemu('seriallink-%s-a' % name, os.path.join(pd, 'a'), args_a) as qa, \
                Q.Qemu('seriallink-%s-b' % name, os.path.join(pd, 'b'), args_b, extra_serial=ser_b) as qb:
            check(qa.wait_log(r'\[serlink\] DaynaPORT at id 4, MAC 02:00:00:4[eE]:4[cC]:04, address 169\.254\.77\.4, peer %s, UDP port 6811' % peer_a, 180),
                  'Not found (%s, A): the DaynaPORT for the link' % name)
            if not bridge:
                check(qb.wait_log(r'\[serlink\] DaynaPORT at id 4, MAC 02:00:00:4[eE]:4[cC]:05, address 169\.254\.77\.5, peer 169\.254\.77\.4, UDP port 6811', 180),
                      'Not found (%s, B): the DaynaPORT for the link' % name)
            ma = qa.wait_log(r'\[serlink\] pair A done, errors (\d+)', 900)
            mb = qb.wait_log(r'\[serlink\] pair B done, errors (\d+)', 120)
            la, lb = qa.log(), qb.log()
            fails = [l for l in (la + lb).split('\n') if l.startswith('[serlink] FAIL')]
            check(ma and mb and ma.group(1) == '0' and mb.group(1) == '0',
                  'Not passed (%s): serlink PAIR (%s)' % (name, fails[:2] or [(m.group(0) if m else '-') for m in (ma, mb)]))
            xa = qa.wait_log(r'\[serlink\] XFERDONE A', 900, start=ma.end())
            xb = qb.wait_log(r'\[serlink\] XFERDONE B', 300, start=mb.end())
            check(xa and xb, 'Not finished (%s): Kermit (XFERDONE A %s, B %s)' % (name, bool(xa), bool(xb)))
            la = qa.log()
            no_bad(qa); no_bad(qb)
    finally:
        stop.set()
        for s in socks[:2]:
            try: s.close()
            except OSError: pass
        if proc:
            proc.send_signal(signal.SIGTERM)          # not SIGINT: ignored in a child of a shell's background job
            try: proc.wait(20)
            except subprocess.TimeoutExpired: proc.kill(); proc.wait()
            bout.close()
    for m, f, src in (('A', 'b.bin', 'B'), ('B', 'a.bin', 'A')):
        back = os.path.join(pd, 'back_' + f)
        if os.path.exists(back): os.remove(back)
        sh([XDF, hdf[m], 'read', f, back])
        check(open(back, 'rb').read() == files[f], 'Not matched (%s): the file from %s on %s\'s volume' % (name, src, m))
    mt = re.search(SL_PAIR_RX[0], la)
    echo = {int(g[0]): (int(g[1]), int(g[2]), int(g[3])) for g in re.findall(SL_PAIR_RX[1], la)}
    check(mt and sorted(echo) == [1, 8, 64, 512], 'Not printed (%s): A\'s figures' % name)
    r = {'ms_64k': int(mt.group(1)), 'echo': echo}
    if bridge:
        check(os.path.exists(rep), 'Not written: the report of serlink_bridge.py')
        with open(rep) as f: c = json.load(f)
        check(c['connections'] == 1 and not c['lost'] and not c['dropped'] and not c['not_taken'] and c['bytes_in'] >= 32768 and c['bytes_out'] >= 32768,
              'Not bridged: %s' % c)
        r['bridge'] = c
    else:
        check(not count['bad'] and count['A>B'] > 64 and count['B>A'] > 64, 'Not relayed: link frames %s' % count)
        r['relay'] = count
    with open(os.path.join(pd, 'figures.json'), 'w') as f: json.dump(r, f, indent=1)
    return r


def serlink_bridge_udp(d):
    """serlink_bridge.py's UDP side on the loopback: a socket here plays the machine (datagrams 'ASLK', number, bytes
    from and to its port), another the emulator's TCP port; the bytes both ways, a gap counted lost, a number again
    dropped, a datagram without the marker not taken"""
    bd = os.path.join(d, 'bridge-udp'); os.makedirs(bd, exist_ok=True)
    m = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); m.bind(('127.0.0.1', 0)); mport = m.getsockname()[1]
    t = socket.socket(); t.bind(('127.0.0.1', 0)); t.listen(1); tport = t.getsockname()[1]
    bport = free_port()
    rep = os.path.join(bd, 'bridge.json')
    if os.path.exists(rep): os.remove(rep)
    out = open(os.path.join(bd, 'bridge.txt'), 'w')
    p = subprocess.Popen(PY + [os.path.join(BOOT, 'serlink_bridge.py'), '--tcp', '127.0.0.1:%d' % tport, '--bind', '127.0.0.1',
                               '--port', str(bport), '--amiga', '127.0.0.1', '--amiga-port', str(mport), '--report', rep],
                         stdout=out, stderr=subprocess.STDOUT)
    try:
        t.settimeout(15); c, _ = t.accept(); c.settimeout(5)
        dg = lambda n, b: b'ASLK' + struct.pack('>I', n) + b
        for x in (dg(0, b'hello '), dg(1, b'world'), dg(3, b'!'), dg(3, b'?'), b'XXXX\0\0\0\0junk'):
            m.sendto(x, ('127.0.0.1', bport)); time.sleep(0.05)
        got = b''
        end = time.time() + 5
        while len(got) < 12 and time.time() < end:
            try: got += c.recv(100)
            except socket.timeout: break
        check(got == b'hello world!', 'Not bridged (UDP side): %r to the TCP port' % got)
        data = bytes(random.Random(11).randrange(256) for _ in range(1500))
        c.sendall(data)
        back, seqs = b'', []
        m.settimeout(5)
        while len(back) < len(data):
            try: x, _ = m.recvfrom(2048)
            except socket.timeout: break
            check(x[:4] == b'ASLK' and len(x) <= 8 + 512, 'Not a link datagram (UDP side): %r' % x[:16])
            seqs.append(struct.unpack('>I', x[4:8])[0]); back += x[8:]
        check(back == data and seqs == list(range(len(seqs))), 'Not bridged (UDP side): %d of 1500 bytes, numbers %s' % (len(back), seqs))
        c.close()
    finally:
        p.send_signal(signal.SIGTERM)             # not SIGINT: ignored in a child of a shell's background job
        try: p.wait(10)
        except subprocess.TimeoutExpired: p.kill(); p.wait()
        out.close(); m.close(); t.close()
    with open(rep) as f: r = json.load(f)
    check((r['lost'], r['dropped'], r['not_taken'], r['bytes_in']) == (1, 1, 1, 12), 'Not counted (UDP side): %s' % r)
    return len(seqs)


def serlink_figures(r):
    """one line of A's echo figures: median round trips by size, and the one-way time per byte from 1 to 512 bytes"""
    e = r['echo']
    per = (e[512][1] - e[1][1]) / 511 / 2
    return ('echo medians %s us (1/8/64/512 bytes), one way %.1f ms for a byte, %+.1f us a byte more; 32 KB each way in %d ms'
            % ('/'.join(str(e[n][1]) for n in (1, 8, 64, 512)), e[1][1] / 2000, per, r['ms_64k']))


def t_camd(args, d):
    """the CAMD driver amiga/macmidi.c: camd.library 40.5 (Aminet mus/midi/camd40) and DEVS:Midi/macmidi
    installed by amiga/midi_install.py; bench/camdtest against bench/camdtest_host.py on the modem
    port: the plain interface (port 0) and the MIDI Timepiece ports with $F5 addressing both ways; a
    settings block (version 5) sets MIDI Clock 1 MHz"""
    hdf = prep_hdf(args, d, [(os.path.join(OUT, 'camdtest'), 'c/camdtest')], ['Run >NIL: camdtest'])
    sh(PY + [os.path.join(BOOT, 'amiga', 'midi_install.py'), hdf])
    img = boot_copy(d)
    settings_block(img, {2: 3, 3: 0, 5: 2, 6: 0x5B575658, 7: 0x31524C41, 8: 0x23454EFF, 9: 0x000A0000, 48: 0x00FF2FFF, 49: 1}, version=5)
    port = free_port()
    ser = ['-chardev', 'socket,id=sa,host=127.0.0.1,port=%d,server=on,wait=off' % port, '-serial', 'chardev:sa']
    with Q.Qemu('camd', d, scsi(0, img) + scsi(1, hdf), extra_serial=ser) as q:
        r = subprocess.run(PY + [os.path.join(BOOT, 'bench', 'camdtest_host.py'), 'tcp:127.0.0.1:%d' % port,
                                 '--wait', '240', '--log', os.path.join(d, 'host.log')],
                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=900)
        with open(os.path.join(d, 'host.txt'), 'w') as f: f.write(r.stdout)
        m = q.wait_log(r'\[camdtest\] done, errors ([0-9a-f]{8})', 60)
        fails = [l for l in r.stdout.split('\n') if l.startswith('FAIL')]
        passes = [l for l in r.stdout.split('\n') if l.startswith('PASS')]
        check(r.returncode == 0 and passes, 'Not passed (host): %d check(s) failed, first %r' % (len(fails), fails[:1] or r.stdout[-200:]))
        check(m and m.group(1) == '00000000', 'Not passed (Amiga side): %s' % (m.group(0) if m else 'no "done" line'))
        no_bad(q)
    os.remove(img)
    return '%d host checks, Amiga side without errors' % len(passes)


def t_print(args, d):
    """printing through printer.device with Workbench 3.1's ImagewriterII driver on the modem port
    (amiga/printer_prefs.py: the driver from Storage/Printers, printer.prefs with the serial port, unit 0),
    a text with ANSI sequences copied to PRT:; the bytes at the host hold the driver's translation (aRIN
    initThisPrinter, underline ESC X / ESC Y, bold ESC ! / ESC "; v40_src/workbench/devs/printer/imagewriter
    data.c, dospecial.c) and the text"""
    txt = os.path.join(d, 'print.txt')
    with open(txt, 'wb') as f:
        f.write(b'\x1b#1Serial printer test\n\x1b[4mUnderlined\x1b[24m and \x1b[1mBold\x1b[22m\nEnd of the page\n')
    hdf = prep_hdf(args, d, [(txt, 'S/print.txt')], ['Copy S:print.txt PRT:', 'Wait 2', 'Echo >SER: "PRINTDONE"'])
    sh(PY + [os.path.join(BOOT, 'amiga', 'printer_prefs.py'), hdf, '--driver', 'ImagewriterII', '--unit', '0'])
    port = free_port()
    ser = ['-chardev', 'socket,id=sa,host=127.0.0.1,port=%d,server=on,wait=off' % port, '-serial', 'chardev:sa']
    got = bytearray()
    with Q.Qemu('print', d, rom_args(hdf), extra_serial=ser) as q:
        s = None
        for _ in range(100):
            try: s = socket.create_connection(('127.0.0.1', port), timeout=2); break
            except OSError: time.sleep(0.2)
        check(s, 'Not connected: modem port socket')
        s.settimeout(1)
        end = time.time() + 240
        while time.time() < end and b'PRINTDONE' not in got:
            try:
                b = s.recv(4096)
                if b: got += b
            except socket.timeout:
                pass
        s.close()
        with open(os.path.join(d, 'printer.bin'), 'wb') as f: f.write(got)
        check(b'PRINTDONE' in got, 'Not finished: no PRINTDONE after the print')
        no_bad(q)
    data = bytes(got[got.find(b'\x1bc'):]) if b'\x1bc' in got else bytes(got)
    for what, want in (('initialisation (aRIN)', b'\x1bc\x1bl0\x1bA'), ('text', b'Serial printer test'),
                       ('underline on/off', b'\x1bXUnderlined\x1bY'), ('bold on/off', b'\x1b!Bold\x1b"'),
                       ('last line', b'End of the page')):
        check(want in data, 'Not printed: %s (%r)' % (what, data[:120]))
    return 'ImagewriterII codes and text received (%d bytes)' % len(data)


KERMIT_LHA = os.environ.get('KERMIT_LHA', '/Volumes/osport/resources/soft/amigaos/m68k/aminet/C-Kermit-5A.lha')


def t_xfer(args, d):
    """null-modem file transfer with Kermit both ways: C-Kermit 5A for the Amiga (Aminet
    comm/misc/C-Kermit-5A, kermit/bin/ckiker.exe as C:kermit, serial.device unit 0 shared). 6 KB Amiga ->
    host into bench/kermit_rx.py (the host's C-Kermit 9.0.302 refuses every received file on macOS:
    "Write access denied"), 6 KB host -> Amiga sent by the host's C-Kermit over a raw TCP socket; both
    compared byte for byte (the received file copied to SYS: and read from the volume image)"""
    import random
    t = os.path.join(d, 'kermit')
    os.makedirs(t, exist_ok=True)
    sh(['lha', 'xqw=' + t, KERMIT_LHA, 'kermit/bin/ckiker.exe'])
    rnd = random.Random(5)
    amiga = bytes(rnd.randrange(256) for _ in range(6144)); host = bytes(rnd.randrange(256) for _ in range(6144))
    pa, ph = os.path.join(d, 'amiga.bin'), os.path.join(d, 'host.bin')
    with open(pa, 'wb') as f: f.write(amiga)
    with open(ph, 'wb') as f: f.write(host)
    hdf = prep_hdf(args, d, [(os.path.join(t, 'kermit', 'bin', 'ckiker.exe'), 'c/kermit'), (pa, 'amiga.bin')],
                   ['CD RAM:', 'Copy SYS:amiga.bin RAM:', 'Echo >SER: "KERMITREADY"',
                    'C:kermit <NIL: >NIL: -q -i -b 9600 -s amiga.bin', 'C:kermit <NIL: >NIL: -q -i -b 9600 -r',
                    'Copy RAM:host.bin SYS:host.bin', 'Wait 3', 'Echo >SER: "XFERDONE"'])
    port = free_port()
    ser = ['-chardev', 'socket,id=sa,host=127.0.0.1,port=%d,server=on,wait=off' % port, '-serial', 'chardev:sa']

    def wait_for(word, timeout):
        s = None
        for _ in range(100):
            try: s = socket.create_connection(('127.0.0.1', port), timeout=2); break
            except OSError: time.sleep(0.2)
        check(s, 'Not connected: modem port socket')
        s.settimeout(1); got = b''; end = time.time() + timeout
        while time.time() < end and word not in got:
            try: got += s.recv(4096)
            except socket.timeout: pass
        s.close()
        return word in got

    rx = os.path.join(d, 'amiga_rx.bin')
    if os.path.exists(rx): os.remove(rx)
    with Q.Qemu('xfer', d, scsi(0, boot_img()) + scsi(1, hdf, snapshot=False), extra_serial=ser) as q:
        check(wait_for(b'KERMITREADY', 240), 'Not started: Kermit (no KERMITREADY)')
        r0 = subprocess.run(PY + [os.path.join(BOOT, 'bench', 'kermit_rx.py'), 'tcp:127.0.0.1:%d' % port, rx, '--wait', '180'],
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=300)
        ksc = os.path.join(d, 'xfer.ksc')
        with open(ksc, 'w') as f:
            f.write('set host 127.0.0.1 %d /raw-socket\nset carrier-watch off\nset flow none\nset parity none\n'
                    'set file type binary\nset retry-limit 40\nsend %s\necho send status \\v(status)\nquit\n' % (port, ph))
        r = subprocess.run(['kermit', ksc], cwd=d, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=600)
        with open(os.path.join(d, 'kermit.txt'), 'w') as f: f.write(r0.stdout + r.stdout)
        check(wait_for(b'XFERDONE', 120), 'Not finished: no XFERDONE (host kermit: %s)' % r.stdout.strip()[-200:])
        time.sleep(5)
        no_bad(q)
    check(os.path.exists(rx) and open(rx, 'rb').read() == amiga, 'Not matched: the file from the Amiga')
    back = os.path.join(d, 'host_back.bin')
    if os.path.exists(back): os.remove(back)
    sh([XDF, hdf, 'read', 'host.bin', back])
    check(open(back, 'rb').read() == host, 'Not matched: the file on the Amiga volume')
    return '6 KB each way with Kermit, both files equal'


def t_slip(args, d):
    """AmiTCP/IP 3.0b2 with SLIP on the modem port (net/slip_install.py --test: rhslip.device, serial.device
    unit 0 at 38400, 10.0.2.15 -> 10.0.2.2): ping -c 3 to the far end, which bench/slip_peer.py plays on the
    TCP socket (ICMP echo replies); the ping report written to SYS:slip-ping.txt"""
    hdf = prep_hdf(args, d)
    sh(PY + [os.path.join(BOOT, 'net', 'slip_install.py'), hdf, '--test'])
    port = free_port()
    ser = ['-chardev', 'socket,id=sa,host=127.0.0.1,port=%d,server=on,wait=off' % port, '-serial', 'chardev:sa']
    with Q.Qemu('slip', d, scsi(0, boot_img()) + scsi(1, hdf, snapshot=False), extra_serial=ser) as q:
        r = subprocess.run(PY + [os.path.join(BOOT, 'bench', 'slip_peer.py'), 'tcp:127.0.0.1:%d' % port, '--peer', '10.0.2.2'],
                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=400)
        with open(os.path.join(d, 'peer.txt'), 'w') as f: f.write(r.stdout)
        time.sleep(10)
        no_bad(q)
    st = os.path.join(d, 'slip-start.txt')
    if os.path.exists(st): os.remove(st)
    subprocess.run([XDF, hdf, 'read', 'slip-start.txt', st], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    check(r.returncode == 0, 'Not answered: 3 ICMP echo requests (%s; startslip: %r)' % (r.stdout.strip()[-200:], open(st, encoding='latin-1').read()[-300:] if os.path.exists(st) else '-'))
    rep = os.path.join(d, 'slip-ping.txt')
    if os.path.exists(rep): os.remove(rep)
    sh([XDF, hdf, 'read', 'slip-ping.txt', rep])
    text = open(rep, encoding='latin-1').read()
    check('3 packets transmitted, 3 packets received' in text, 'Not matched: the ping report (%r)' % text[-200:])
    return 'ping over SLIP: 3 of 3 answered'

# ---- the network drivers (net/macether.c, net/dayna.c on net/sana2.c), AmiTCP over both
def eth_nic(netdev):
    """the Mac's own Ethernet port on that netdev (type and options)"""
    t, _, o = netdev.partition(',')
    return ['-netdev', '%s,id=n0%s' % (t, ',' + o if o else ''), '-net', 'nic,netdev=n0,model=dp83932,macaddr=08:00:07:45:54:48']


def dayna_nic(netdev):
    """a BlueSCSI's DaynaPORT at SCSI ID 4 on it (tests/qemu-scsi-daynaport.patch)"""
    t, _, o = netdev.partition(',')
    return ['-netdev', '%s,id=n4%s' % (t, ',' + o if o else ''), '-device', 'scsi-daynaport,scsi-id=4,netdev=n4,mac=02:00:00:45:54:04']


def eth_hdf(args, d, startup, *opts):
    """the test volume with both drivers, the test programs and AmiTCP, which that S:User-Startup starts or leaves; opts: net/install.py's"""
    net = os.path.join(OUT, 'net')
    hdf = prep_hdf(args, d, [(os.path.join(net, 'ethtest'), 'c/ethtest'), (os.path.join(net, 'netecho'), 'c/netecho'),
                             (os.path.join(OUT, 'hwp', 'HWProbe'), 'c/HWProbe')])
    sh([VENV_PY, '-I', os.path.join(BOOT, 'net', 'install.py'), hdf, '--nostart'] + list(opts))
    p = os.path.join(d, 'User-Startup')
    with open(p, 'w') as f: f.write(''.join(l + '\n' for l in startup))
    subprocess.run([XDF, hdf, 'delete', 'S/User-Startup'], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    sh([XDF, hdf, 'write', p, 'S/User-Startup'])
    return hdf


def eth_frames(args, d, name, device, unit, nic, filters):
    """raw frames between net/ethtest.c on that SANA-II driver and tests/ethpeer.py, beside a task that only counts: 400
    frames of 5 to 1500 bytes there and back; 400 frames at once (what the driver could not take is counted as overruns,
    and reception goes on); a multicast address added and deleted (filters: the adapter drops the others); offline, a
    write refused, online; then closed and opened again"""
    import ethpeer
    os.makedirs(d, exist_ok=True)
    hdf = eth_hdf(args, d, ['Run >NIL: ethtest none SPARE', 'ethtest %s %d' % (device, unit), 'ethtest %s %d' % (device, unit)])
    p = ethpeer.Peer()
    try:
        with Q.Qemu(name, d, bench_args(hdf) + nic(p.netdev()), bios=False, console='A') as q:
            def ready(nth):
                end = time.time() + 150
                while time.time() < end and q.alive():
                    m = re.findall(r'\[ethtest\] ready ([0-9a-f:]{17}) \((\d+), (\d+)\)', q.log())
                    if len(m) >= nth: return m[nth - 1]
                    check('[ethtest] not opened' not in q.log(), 'Not opened: %s' % device)
                    time.sleep(0.3)
                raise Fail('Not ready: ethtest on %s (run %d)' % (device, nth))
            mac, e, again = ready(1)
            check(e == '0' and again == '4', 'Not configured once and only once: errors %s and %s' % (e, again))
            check('[ethtest] query 0: 34 bytes, MTU 1500, 10000000 bit/s, type 1' in q.log(), 'Not as wanted: S2_DEVICEQUERY')
            p.mac = bytes.fromhex(mac.replace(':', ''))
            try:
                total, secs = p.echo(400, sizes=(5, 1500, 46, 47, 60, 1499))
                _, s0, _ = p.command(b'S')
                p.burst(400)
                time.sleep(2)
                n, s1, _ = p.command(b'S')
                over = s1['overruns'] - s0['overruns']
                check((24 if filters else 0) < n <= 400 and (n == 400 or over or not filters), 'Not counted: %d of 400 frames at once came and %d overruns' % (n, over))
                p.echo(100)
                alone = p.quiet(ethpeer.GROUP)
                check(alone or not filters, 'Not filtered: a multicast address that was not added')
                check(p.command(b'M', ethpeer.GROUP)[2] == 0, 'Not added: the multicast address')
                check(not p.quiet(ethpeer.GROUP), 'Not received: a frame to the multicast address added')
                check(p.command(b'm', ethpeer.GROUP)[2] == 0, 'Not deleted: the multicast address')
                check(p.quiet(ethpeer.GROUP) or not filters, 'Not filtered: the multicast address deleted')
                _, s2, e = p.command(b'O')
                check(e == 0 and s2['reconfigurations'] == s1['reconfigurations'] + 1, 'Not off and on again: result %d, %s' % (e, s2))
                p.echo(100)
                p.command(b'Q')
                check(ready(2)[0] == mac, 'Not the same station address after it was closed')
                p.echo(100)
                p.command(b'Q')
            except ValueError as x: raise Fail('Not as sent on %s: %s' % (device, x))
            check(q.wait_log(r'(?s)\[ethtest\] closed.*\[ethtest\] closed', 20), 'Not closed: %s' % device)
            no_bad(q)
    finally: p.close()
    return ('%s %s: 700 frames back as sent (%d KB/s each way), %d of 400 at once and %d overruns, multicast, off and on, opened again'
            % (device, mac, total / 1024 / secs, n, over))


def eth_tcp(args, d, name, nics, interface, kb=1024, lose=0, static=False):
    """AmiTCP started by startnet with both drivers on the volume and the ports nics(netdev of ethpeer.Net): the connection
    it chose, its lease, a file fetched over HTTP and compared, then netecho: as much sent as received at the same time;
    lose: each lose-th frame thrown away in both directions; static: no DHCP server there, the address from AmiTCP:db/static-net"""
    import ethpeer
    os.makedirs(d, exist_ok=True)
    data = random.Random(3).randbytes(kb << 10)
    hdf = eth_hdf(args, d, ['FailAt 30', 'Assign AmiTCP: SYS:AmiTCP', 'Path AmiTCP:bin ADD', 'Execute AmiTCP:bin/startnet', 'Copy T:startnet.log SYS:startnet.log',
                            'HWProbe ECHO net started', 'httpget >SYS:get.log 10.0.2.2 /big.bin TO SYS:big.bin',
                            'netecho >SYS:echo.log 10.0.2.2 7 %d' % kb, 'Echo >SYS:echo.rc "$RC"', 'HWProbe ECHO net done', 'Wait 3600'],
                  *(['--static', '10.0.2.15/255.255.255.0/10.0.2.2'] if static else []))
    net = ethpeer.Net(data, lose, not static)
    try:
        with Q.Qemu(name, d, ['-kernel', os.path.join(OUT, 'vecs.elf'), '-g', '640x480x8'] + scsi(0, boot_img()) + scsi(1, hdf, snapshot=False) + nics(net.netdev()),
                    bios=False, console='A') as q:
            check(q.wait_log(r'net started', 240), 'Not ended: startnet')
            done = q.wait_log(r'net done', 400)
            time.sleep(5)                      # the FFS writes its buffers back
            no_bad(q)
    finally: net.close()
    check(not net.error, 'Not run to the end: ethpeer.Net (%r)' % net.error)
    check(not net.bad, 'Not whole: %d of %d packets from the Amiga (checksums)' % (net.bad, net.frames))
    out = {}
    for n in ('startnet.log', 'get.log', 'big.bin', 'echo.log', 'echo.rc'):
        l = os.path.join(d, n)
        if os.path.exists(l): os.remove(l)
        subprocess.run([XDF, hdf, 'read', n, l], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        out[n] = open(l, 'rb').read() if os.path.exists(l) else b''
    log = out['startnet.log'].decode('latin-1')
    check('startnet: done, %s' % interface in log and ('no DHCP lease, AmiTCP:db/static-net on %s' % interface if static else 'lease 10.0.2.15/') in log, 'Not on %s with its address: %s' % (interface, ' | '.join(log.split('\n'))[-500:]))
    check(out['big.bin'] == data, 'Not the file: %d of %d bytes over HTTP (%s)' % (len(out['big.bin']), len(data), out['get.log'].decode('latin-1').strip()[-200:]))
    check(done and out['echo.rc'].strip() == b'0', 'Not back as sent: netecho (%s)' % out['echo.log'].decode('latin-1').strip()[-300:])
    m = re.search(r'(\d+) ticks', out['echo.log'].decode('latin-1'))
    return '%s chosen, %s, %d KB over HTTP equal, %d KB sent and received at once (%.0f KB/s each way)%s, %d packets whole' % (
        interface, 'the static address' if static else 'lease', kb, kb, kb * 50 / max(1, int(m.group(1))), ', %d frames thrown away' % net.lost if lose else '', net.frames)


def eth_reboot(args, d):
    """ColdReboot while frames come in and the driver is open: the chip is in software reset after it (cart.S goaway; qemu's
    RESET instruction resets nothing), so nothing is written to the memory of the next start, which reaches the Shell"""
    import ethpeer
    os.makedirs(d, exist_ok=True)
    hdf = eth_hdf(args, d, ['Run >NIL: ethtest DEVS:Networks/macether.device', 'Wait 8', 'reboot'])
    sh([XDF, hdf, 'write', os.path.join(OUT, 'reboot'), 'c/reboot'])
    p = ethpeer.Peer()
    try:
        with Q.Qemu('macether-reboot', d, rom_args(hdf) + eth_nic(p.netdev())) as q:      # bench/reboot.c: on boot #01 of the Mac ROM's path
            m = q.wait_log(r'\[ethtest\] ready ([0-9a-f:]{17})', 240)
            check(m, 'Not ready: ethtest')
            p.mac = bytes.fromhex(m.group(1).replace(':', ''))
            cr = lambda: int(re.search(r': (0x[0-9a-f]+)', q.mon.cmd('xp /1hx 0x50f0a002')).group(1), 16)
            check(cr() & 0x88 == 0x08, 'Not receiving: the chip with the driver open (CR $%04X)' % cr())
            end, seen = time.time() + 120, None
            while time.time() < end and seen is None:
                p.burst(20)
                if cr() & 0x80: seen = cr()
                time.sleep(0.05)
            check(seen is not None, 'Not stopped: the chip at a ColdReboot (CR $%04X)' % cr())
            check(q.wait_log(r'(?s)ready.*ready', 200), 'Not started again: ethtest after the ColdReboot')
            no_bad(q)
    finally: p.close()
    return 'the chip stopped at a ColdReboot under incoming frames (CR $%04X), the next start runs the driver again' % seen


def t_macether(args, d):
    """the driver of the Mac's own Ethernet port on qemu's DP83932: raw frames (eth_frames), a ColdReboot under traffic
    (eth_reboot), and AmiTCP over it with both drivers installed (eth_tcp)"""
    return '; '.join(side_by_side([
        lambda: eth_frames(args, os.path.join(d, 'frames'), 'macether', 'DEVS:Networks/macether.device', 0, eth_nic, True),
        lambda: eth_reboot(args, os.path.join(d, 'reboot')),
        lambda: eth_tcp(args, os.path.join(d, 'tcp'), 'macether-tcp', eth_nic, 'macether0'),
        lambda: eth_tcp(args, os.path.join(d, 'loss'), 'macether-loss', eth_nic, 'macether0', kb=256, lose=50),
        lambda: eth_tcp(args, os.path.join(d, 'static'), 'macether-static', eth_nic, 'macether0', kb=64, static=True)]))


def t_daynaport(args, d):
    """the driver of the BlueSCSI's DaynaPORT: raw frames, and AmiTCP with both drivers installed where nothing answers on
    the Ethernet port: startnet goes on to the DaynaPORT"""
    import ethpeer
    dead = ethpeer.Peer()
    try:
        return '; '.join(side_by_side([
            lambda: eth_frames(args, os.path.join(d, 'frames'), 'daynaport', 'DEVS:Networks/daynaport.device', 4, lambda n: ['-nic', 'none'] + dayna_nic(n), False),
            lambda: eth_tcp(args, os.path.join(d, 'tcp'), 'daynaport-tcp', lambda n: eth_nic(dead.netdev()) + dayna_nic(n), 'dayna4', kb=256)]))
    finally: dead.close()


def t_joystick(args, d):
    import re
    hdf = prep_hdf(args, d, [(os.path.join(OUT, 'joytest'), 'c/joytest')], ['Run >NIL: joytest'])
    with Q.Qemu('joystick', d, bench_args(hdf), bios=False, console='A') as q:
        check(q.wait_log(r'\[joytest\] start', 120), 'Not started: joytest')
        time.sleep(2)
        pads = lambda t: [int(v, 16) for v in re.findall(r'\] t [0-9a-f]+ pad ([0-9a-f]{3})', t)]
        p0 = pads(q.log())
        check(p0 and p0[-1] == 0, 'Not read as no pad: port 2 with the layer off (pad values %s)' % ['%03x' % v for v in p0])
        start = len(q.log())
        q.sendkey('ctrl-meta_l-j')
        check(q.wait_log(r'joystick layer on', 10), 'Not switched on: joystick layer (Command-Control-J)')
        time.sleep(1)
        p1 = pads(q.log()[start:])
        check(p1 and p1[-1] == 0x001, 'Not read as a CD32 pad: port 2 with the layer on (pad values %s; 001 expected)'
              % ['%03x' % v for v in p1])
        seen = []
        # pad: the nine bits as lowlevel.library's ReadJoyPort collects them (bench/joytest.c), 0 for the directions
        for key, bit, pad, what in (('kp_8', 1 << 3, 0, 'up'), ('kp_5', 1 << 2, 0, 'down'), ('kp_4', 1 << 1, 0, 'left'),
                                    ('kp_6', 1 << 0, 0, 'right'), ('spc', 1 << 22, 0x080, 'red'),
                                    ('kp_0', 1 << 23, 0x100, 'blue'), ('kp_decimal', 1 << 21, 0x040, 'yellow'),
                                    ('kp_enter', 1 << 20, 0x020, 'green'), ('kp_add', 1 << 19, 0x010, 'forward'),
                                    ('kp_subtract', 1 << 18, 0x008, 'reverse'), ('p', 1 << 17, 0x004, 'play')):
            start = len(q.log())
            q.sendkey(key, 600)
            time.sleep(1.2)
            vals = [int(v, 16) for v in re.findall(r'ReadJoyPort\(1\) ([0-9a-f]{8})', q.log()[start:])]
            check(any(v & bit for v in vals), 'Not seen: %s (ReadJoyPort(1) values %s)' % (what, ['%08x' % v for v in vals]))
            pv = pads(q.log()[start:])
            if pad:
                check(pad | 1 in pv, 'Not seen: %s in the pad protocol (pad values %s; %03x expected)'
                      % (what, ['%03x' % v for v in pv], pad | 1))
                check(pv[-1] == 0x001, 'Not released: %s in the pad protocol (pad values %s)' % (what, ['%03x' % v for v in pv]))
                seen.append(what + ' (pad %03x)' % (pad | 1))
            else:
                check(not pv, 'Changed: the pad bits by %s (pad values %s)' % (what, ['%03x' % v for v in pv]))
                seen.append(what)
        no_bad(q)
    return ', '.join(seen)


def ilbm(path, w=160, h=100):
    """IFF ILBM, 2 bitplanes: vertical bars of black, green, blue and white"""
    cmap = bytes([0, 0, 0, 0, 255, 0, 0, 0, 255, 255, 255, 255])
    rb = (w + 15) // 16 * 2
    body = bytearray()
    for y in range(h):
        for plane in range(2):
            row = bytearray(rb)
            for x in range(w):
                c = x * 4 // w
                if c >> plane & 1: row[x >> 3] |= 0x80 >> (x & 7)
            body += row
    bmhd = struct.pack('>HHhhBBBBHBBhh', w, h, 0, 0, 2, 0, 0, 0, 0, 10, 11, w, h)
    chunks = b''.join(c + struct.pack('>I', len(p)) + p + (b'\0' if len(p) & 1 else b'')
                      for c, p in ((b'BMHD', bmhd), (b'CMAP', cmap), (b'BODY', bytes(body))))
    with open(path, 'wb') as f: f.write(b'FORM' + struct.pack('>I', 4 + len(chunks)) + b'ILBM' + chunks)


def t_multiview(args, d):
    pic = os.path.join(d, 'bars.iff')
    ilbm(pic)
    hdf = prep_hdf(args, d, [(pic, 'bars.iff')], ['Run >NIL: SYS:Utilities/MultiView SYS:bars.iff'])
    with Q.Qemu('multiview', d, rom_args(hdf)) as q:
        check(q.wait_log(r'SetSwitch on', 120), 'Not reached: Workbench (no "SetSwitch on")')
        time.sleep(20)
        img = q.screendump(os.path.join(d, 'multiview.ppm'))
        px = img[2]
        green = sum(1 for i in range(0, len(px), 3) if px[i] < 90 and px[i + 1] > 160 and px[i + 2] < 90)
        blue = sum(1 for i in range(0, len(px), 3) if px[i] < 90 and px[i + 1] < 90 and px[i + 2] > 160)
        check(green > 2000 and blue > 2000, 'Not shown: picture (green %d, blue %d pixels)' % (green, blue))
        no_bad(q)
    return 'picture shown (green %d, blue %d pixels)' % (green, blue)


def t_chiponly(args, d):
    """Memory Options Chip Only and Picasso96 Disabled in a settings block of the boot disk: no fast RAM, and the
    renderer's tables (cart/vecs.c rnd_alloc) with the copper's moves taken from chip RAM (27,776 bytes, no frame
    CLUT); the chip set display shows MultiView's IFF ILBM picture on the Workbench, no Alert or exception"""
    pic = os.path.join(d, 'bars.iff')
    ilbm(pic)
    hdf = prep_hdf(args, d, [(pic, 'bars.iff')], ['Run >NIL: SYS:Utilities/MultiView SYS:bars.iff'])
    img = boot_copy(d)
    settings_block(img, {2: 3, 3: 2, 4: 1, 5: 2, 6: 0x5B575658, 7: 0x31524C41, 8: 0x23454EFF, 9: 0, 11: 0, 14: 0,
                         48: 0x00FF03FF & ~0x0006, 49: 0})
    with Q.Qemu('chiponly', d, scsi(0, img) + scsi(1, hdf)) as q:
        m = q.wait_log(r'\[vecs\] boot settings \([^\n]*(?=\n)', 90)
        check(m and 'fast RAM 0 KB max' in m.group(0) and 'Mac.card off' in m.group(0),
              'Not applied: Chip Only, Picasso96 Disabled (%s)' % (m.group(0) if m else 'no settings line'))
        f = q.wait_log(r'fast RAM total (\d+) KB', 30)
        check(f and f.group(1) == '0', 'Not chip only: fast RAM total %s KB' % (f.group(1) if f else '?'))
        t = q.wait_log(r"\[vecs\] renderer's tables: (\d+) bytes at \$([0-9a-f]{8}), ([^\n]*)", 30)
        check(t, "Not allocated: the renderer's tables (no log line)")
        check(t.group(3) == 'the moves with them', "Not chip only: the renderer's tables say %r" % t.group(3))
        check(int(t.group(2), 16) < 0x00200000, "Not in chip RAM: the renderer's tables at $%s" % t.group(2))
        # no Mac.card, no "SetSwitch on": the screen is looked at until the picture shows. The Workbench screen has 4
        # colours, so MultiView dithers the green and blue bars; the black and the white bar are rows with a run of 32
        # pixels of that colour, 100 rows or more of each (the borders and title bars have a few)
        end = time.time() + 150
        while True:
            time.sleep(5)
            w, h, px = q.screendump(os.path.join(d, 'chiponly.ppm'))
            black = runs(w, h, px, b'\x00\x00\x00')
            white = runs(w, h, px, b'\xff\xff\xff')
            if black >= 100 and white >= 100 or time.time() > end: break
        check(black >= 100 and white >= 100, 'Not shown: picture (%d rows with its black bar, %d with its white bar)' % (black, white))
        no_bad(q)
    os.remove(img)
    return "renderer's tables %s bytes in chip RAM at $%s; picture shown (rows with its black bar %d, white bar %d)" % (
        t.group(1), t.group(2), black, white)


def t_blitcheck(args, d):
    """the blitter's cross-check build (make BLITCHECK=1 O=out/blitcheck; cart/chip.c blit_check): every blit a fast path
    takes (plain copies, fast_plan; D-only clears and fills, fill_plan) also runs the general loop on a copy of D, and the two results (D's memory with 64
    bytes on each side, the pointer cells, BZERO, the dirty range) are compared, a difference logged as "[blitcheck]
    mismatch". Picasso96 Disabled in the boot disk's settings block, so the Workbench and MultiView draw on the chip set
    display through the blitter; S:User-Startup runs bench/blitpat (copy and D-only shapes against its model of the general loop:
    every case equal), bench/sprtest, bench/wintest, bench/shrtest and MultiView's IFF ILBM picture one after the other.
    Fails on a mismatch line, a blitpat case that differs, no fast blit checked, the picture not shown, [alert]/[exc]"""
    bo = os.path.join(OUT, 'blitcheck')
    with BUILD_LOCK:
        sh(['make', '-s', '-C', BOOT, '-j8', 'O=' + bo, 'BLITCHECK=1', os.path.join(bo, 'HD00_512.hda')])
    pic = os.path.join(d, 'bars.iff')
    ilbm(pic)
    script = os.path.join(d, 'blitcheck')
    with open(script, 'w') as f:
        f.write('Wait 5\nblitpat\nsprtest\nwintest\nshrtest\nRun >NIL: SYS:Utilities/MultiView SYS:bars.iff\n')
    hdf = prep_hdf(args, d, [(pic, 'bars.iff'), (script, 's/blitcheck')] +
                   [(os.path.join(OUT, n), 'c/' + n) for n in ('blitpat', 'sprtest', 'wintest', 'shrtest')],
                   ['Run >NIL: Execute S:blitcheck'])
    img = os.path.join(d, 'HD00_512.hda')
    clone(os.path.join(bo, 'HD00_512.hda'), img)
    settings_block(img, {2: 3, 3: 0, 4: 1, 5: 2, 6: 0x5B575658, 7: 0x31524C41, 8: 0x23454EFF, 9: 0, 11: 0, 14: 0,
                         48: 0x00FF03FF & ~0x0006, 49: 0})
    with Q.Qemu('blitcheck', d, scsi(0, img) + scsi(1, hdf)) as q:
        m = q.wait_log(r'\[vecs\] boot settings \([^\n]*(?=\n)', 90)
        check(m and 'Mac.card off' in m.group(0), 'Not applied: Picasso96 Disabled (%s)' % (m.group(0) if m else 'no settings line'))
        m = q.wait_log(r'\[blitcheck\] cross-check build: (\d+) bytes', 60)
        check(m and int(m.group(1)) > 0, 'Not a cross-check build with its buffer (%s)' % (m.group(0) if m else 'no "[blitcheck]" line'))
        m = q.wait_log(r'\[blitpat\] done: ([0-9a-fA-F]+) cases, ([0-9a-fA-F]+) differ', 240)
        check(m, 'Not completed: blitpat')
        cases, differ = int(m.group(1), 16), int(m.group(2), 16)
        check(not differ, 'Not equal: blitpat, %d of %d cases (%s)' % (differ, cases, '; '.join(re.findall(r'\[blitpat\] case [^\n]*', q.log())[:3])))
        for prog, t in (('sprtest', 240), ('wintest', 240), ('shrtest', 300)):
            check(q.wait_log(r'\[%s\] done' % prog, t), 'Not completed: %s' % prog)
        end = time.time() + 150
        while True:
            time.sleep(5)
            w, h, px = q.screendump(os.path.join(d, 'blitcheck.ppm'))
            black = runs(w, h, px, b'\x00\x00\x00')
            white = runs(w, h, px, b'\xff\xff\xff')
            if black >= 100 and white >= 100 or time.time() > end: break
        check(black >= 100 and white >= 100, 'Not shown: picture (%d rows with its black bar, %d with its white bar)' % (black, white))
        no_bad(q)
        log = q.log()
    bad = re.findall(r'\[blitcheck\] mismatch[^\n]*', log)
    check(not bad, 'Not equal: %d fast-path blit(s) against the general loop (first: %s)' % (len(bad), bad[0] if bad else ''))
    n = re.findall(r'\[blitcheck\] (\d+) fast blits checked, (\d+) mismatches, (\d+) too large, (\d+) D-only checked', log)
    check(n and int(n[-1][0]) > 0, 'Not checked: no fast-path blit')
    return 'blitpat %d cases equal; %s fast-path blits or more checked against the general loop (%s D-only), no mismatch, %s too large; picture shown' % (
        cases, n[-1][0], n[-1][3], n[-1][2])


def runs(w, h, px, rgb, n=32):
    """rows of the screen (w x h, RGB bytes px) with n pixels of colour rgb (3 bytes) side by side"""
    def has(row):
        i = row.find(rgb * n)
        while i >= 0 and i % 3: i = row.find(rgb * n, i + 1)
        return i >= 0
    return sum(1 for y in range(h) if has(px[y * w * 3:(y + 1) * w * 3]))


def t_vram512(args, d):
    """RTG with 512 KB of video RAM: qemu's macfb has 4 MiB and
    its declaration ROM gives the video sResource a MinorLength of 1920 KB, so every Mac ROM boot has a
    board memory of $1E0000; a real Quadra 800 has 512 KB (1 MB expanded). A boot image whose stage 2
    cuts the video RAM to $7F000 bytes from the minor base (make S2FLAGS=-DVRAMCAP=0x7F000; the video RAM
    then ends at $F9080000, 512 KB from $F9000000): 640x480x32 no longer fits and is not offered,
    Mac.card's board memory is $7F000 (p96/card.c find_card), the Workbench bitmap (BytesPerRow 1024 x 480)
    is the only screen that fits, and bench/p96swap's three screens are copied on and off the board by
    Picasso96: each shown where the DAFB displays when in front, the one drawn while behind too.
    Picasso96 Automatic is Disabled with it (autocfg.h), so a saved settings block (version 6, every
    other setting Automatic) chooses Enabled, and stage 2 keeps it (automatic mask without AUTO_P96).
    Once with the video RAM alone, once with Picasso96 Memory + 1 MB saved too (board memory in system
    RAM, the video RAM's share $7F000 added, rtg_shadow copying into the video RAM; there a screen written whole over and
    over reaches the video RAM's last row at least every half second). Workbench afterwards
    = tests/ref/vram512.ppm.gz both times, no [alert]/[exc]"""
    o = os.path.join(OUT, 'vram512')
    sh(['make', '-s', '-C', BOOT, '-j8', 'O=' + o, 'S2FLAGS=-DVRAMCAP=0x7F000', os.path.join(o, 'HD00_512.hda')])
    notes = []
    for tag, mask, memx, card in (('vram', 0x00FFFFFB, 0, r'FindCard: fb f9001000 size 0007f000'),
                                  ('p96mem', 0x00FFF7FB, 2, r'FindCard: fb f9001000 board memory in RAM 0017f000')):
        dd = os.path.join(d, tag)
        os.makedirs(dd, exist_ok=True)
        img = os.path.join(dd, 'HD00_512.hda')
        clone(os.path.join(o, 'HD00_512.hda'), img)
        settings_block(img, {2: 3, 3: 0, 4: 0, 5: 2, 6: 0x5B575658, 7: 0x31524C41, 8: 0x23454EFF, 9: 0,
                             11: 0, 14: 0, 48: mask, 49: 3, 51: 0xFF, 52: ~0xFF, 53: memx, 54: ~memx}, version=6)
        hdf = prep_hdf(args, dd, [(os.path.join(OUT, 'p96swap'), 'c/p96swap')], ['C:p96swap'])
        with Q.Qemu('vram512', dd, scsi(0, img) + scsi(1, hdf)) as q:
            check(q.wait_log(r'\[s2\] capabilities: [^\n]* vram 0007f000', 60), 'Not capped: stage 2 capabilities vram (%s)' % tag)
            check(q.wait_log(r'\[s2\]   \w+/\w+ 640x480x32 [^\n]* of 508 KB: does not fit', 5), 'Not refused: 640x480x32 at 508 KB (%s)' % tag)
            check(q.wait_log(r'\[s2\]   \w+/\w+ 640x480x8 [^\n]* of 508 KB: fits \(current\)', 5), 'Not kept: 640x480x8 at 508 KB (%s)' % tag)
            m = q.wait_log(r'\[s2\] automatic settings ([0-9a-f]{8})', 30)
            check(m and int(m.group(1), 16) == chip_auto(mask), 'Not kept: Picasso96 Enabled at 508 KB (%s; mask %08x wanted)' % (m.group(0) if m else 'no line', chip_auto(mask)))
            check(q.wait_log(card, 120), 'Not found: Mac.card board memory "%s"' % card)
            check(q.wait_log(r'SetSwitch on', 120), 'Not reached: Workbench (no "SetSwitch on", %s)' % tag)
            m = q.wait_log(r'\[p96swap\] done, errors ([0-9a-f]+)', 120)
            check(m, 'Not finished: p96swap (no "done", %s)' % tag)
            log = q.log()
            fails = [l for l in log.split('\n') if l.startswith('[p96swap] FAIL')]
            oks = log.count('[p96swap] ok ')
            check('[p96swap] best mode ok: ' in log, 'Not passed: p96swap, no mode from BestCModeIDTagList %s (%s)' % (tag, fails[-1:]))
            check('[p96swap] planar writes ok: ' in log, 'Not passed: p96swap, chunky pixels into a planar bitmap %s (%s)' % (tag, fails[-1:]))
            if tag == 'p96mem':
                w = re.search(r'\[p96swap\] whole writes ok: ([0-9a-f]+) longest stand ([0-9a-f]+)', log)
                check(w, 'Not passed: p96swap, a screen written whole all the time (%s; %s)' % (tag, fails[-1:]))
                notes.append('written whole %d times in 2 s, last row still %d ms at most' % (int(w.group(1), 16), 20 * int(w.group(2), 16)))
            check(int(m.group(1), 16) == 0 and oks == 6, 'Not passed: p96swap %s (%d of 6 ok; %s)' % (tag, oks, fails[:1] or m.group(0)))
            time.sleep(20)
            no_bad(q)
            notes.append('%s: %s' % (tag, screen_check(args, q, dd, 'vram512')))
        os.remove(img)
    return '640x480x32 refused, Picasso96 Enabled kept, board memory $7F000 and $17F000 (+ 1 MB), p96swap 6 of 6 both; ' + ', '.join(notes)

P96SPRITE_DEPTHS = os.environ.get('P96SPRITE_DEPTHS', '640x480x8 640x480x24').split()   # qemu -g of each run


def p96sprite_run(args, d, hdf, depth, tag, extra):
    """one boot of the -kernel bench at depth with p96ptr from S:User-Startup: the screendumps at its stable lines
    ({label: (img, mouse x, y)}) and during its moves ([img]), the serial log"""
    os.makedirs(d, exist_ok=True)
    stable, moving = {}, []
    qa = ['-kernel', os.path.join(OUT, 'vecs.elf'), '-g', depth] + extra + rom_args(hdf)
    with Q.Qemu('p96sprite', d, qa, bios=False, console='A') as q:
        check(q.wait_log(r'\[p96ptr\] start', 240), 'Not started: p96ptr (%s %s)' % (depth, tag))
        pos = q.log().index('[p96ptr] start')
        labels = ['at %d' % i for i in range(9)] + ['busy', 'dragged', 'closed']
        for lab in labels:
            if lab == 'dragged':                         # the screendumps during the drag
                check(q.wait_log(r'\[p96ptr\] drag\n', 60, start=pos), 'Not reached: p96ptr drag (%s %s)' % (depth, tag))
                while not re.search(r'\[p96ptr\] dragged', q.log()[pos:]):
                    moving.append(q.screendump(os.path.join(d, 'moving.ppm')))
                    check(len(moving) < 400, 'Not ended: p96ptr drag (%s %s)' % (depth, tag))
            m = q.wait_log(r'\[p96ptr\] %s ([0-9a-f]{8}) ([0-9a-f]{8})' % lab, 60, start=pos)
            check(m, 'Not reached: p96ptr "%s" (%s %s; %s)' % (lab, depth, tag, 'no window' if '[p96ptr] no window' in q.log() else 'no line'))
            pos = m.end()
            xy = [int(v, 16) for v in m.groups()[-2:]]
            xy = [v - (1 << 32) if v >> 31 else v for v in xy]
            stable[lab] = (q.screendump(os.path.join(d, lab.replace(' ', '') + '.ppm')), xy[0], xy[1])
        check(q.wait_log(r'\[p96ptr\] moving', 60, start=pos), 'Not reached: p96ptr moving (%s %s)' % (depth, tag))
        while not re.search(r'\[p96ptr\] moved', q.log()[pos:]):
            moving.append(q.screendump(os.path.join(d, 'moving.ppm')))
            check(len(moving) < 400, 'Not ended: p96ptr moves (%s %s)' % (depth, tag))
        check(q.wait_log(r'\[p96ptr\] done', 30, start=pos), 'Not finished: p96ptr (%s %s)' % (depth, tag))
        no_bad(q)
        log = q.log()
    return stable, moving, log


def ptr_template(a, b, x, y, top=12):
    """the pointer at (x, y) of screendump a against b (the pointer elsewhere): [(dx, dy, colour)] of the pixels within
    64 pixels of (x, y) that differ, from (x, y)"""
    w, h, pa = a
    pb = b[2]
    return [(xx - x, yy - y, pa[i:i + 3]) for yy in range(max(top, y - 63), min(h, y + 64)) for xx in range(max(0, x - 63), min(w, x + 64))
            for i in [(yy * w + xx) * 3] if pa[i:i + 3] != pb[i:i + 3]]


def ptr_find(img, tpl, top=12):
    """the places (x, y) where img holds every pixel of the pointer template tpl (ptr_template): its pixel of the
    colour rarest in img looked up at each pixel of that colour, the others checked from there"""
    w, h, px = img
    cnt = {}
    for dx, dy, c in tpl:
        if c not in cnt: cnt[c] = sum(1 for i in range(top * w * 3, w * h * 3, 3) if px[i:i + 3] == c)
    ax, ay, ac = min(tpl, key=lambda t: cnt[t[2]])
    found, i = [], px.find(ac, top * w * 3)
    while i >= 0:
        if i % 3 == 0:
            x, y = i // 3 % w - ax, i // 3 // w - ay
            if all(0 <= x + dx < w and top <= y + dy < h and px[((y + dy) * w + x + dx) * 3:((y + dy) * w + x + dx) * 3 + 3] == c
                   for dx, dy, c in tpl):
                found.append((x, y))
        i = px.find(ac, i + 1)
    return found


def ptr_seen(img, tpl):
    """'whole': the pointer template tpl once in img (ptr_find); 'torn': not whole, but each third of its rows found at
    one place at most, two of the three found, within 8 pixels of each other (a screendump taken while the pointer's
    rows were being written, the upper ones at the new place); else 'missing' (none, or a part of it at two places)"""
    if len(ptr_find(img, tpl)) == 1: return 'whole'
    ys = sorted(set(dy for _, dy, _ in tpl))
    parts = [[t for t in tpl if ys[len(ys) * k // 3] <= t[1] <= ys[len(ys) * (k + 1) // 3 - 1]] for k in range(3)]
    found = [ptr_find(img, p) for p in parts]
    at = [f[0] for f in found if len(f) == 1]
    if any(len(f) > 1 for f in found) or len(at) < 2: return 'missing'
    return 'torn' if all(abs(a[0] - b[0]) <= 8 and abs(a[1] - b[1]) <= 8 for a in at for b in at) else 'missing'


def t_p96sprite(args, d):
    """Mac.card's virtual hardware sprite (docs/p96.md "Pointer"): on the -kernel bench at
    8 and 24 bits (P96SPRITE_DEPTHS), once with the video RAM alone (rtg.library's soft sprite) and once with Picasso96
    Memory + 1 MB ("p96mem=1", cart/vecs.c kernel_layout: the board memory in system RAM, Mac.card declares the
    sprite and the cartridge draws the pointer into the video RAM, cart/chip.c rtg_shadow). bench/p96ptr from
    S:User-Startup (at 24 bits, where the test volume's Workbench is a chip set screen, on a screen of its own on the
    card, in squares of four pens) puts the pointer at nine places (edges and corners among them), shows the busy
    pointer in a window of its own, drags that window by its title bar with the normal pointer, closes it and moves
    the pointer 400 times; a screendump at each place and as many as the drag and the moves leave time for. Passes when Mac.card says "hardware sprite" with + 1 MB and "soft sprite" without, the
    screendumps of both at each place are equal below the title bar (the pointer where the soft sprite has it, its
    image, and nothing left at the place before), and every screendump during the drag and the moves with + 1 MB holds the
    pointer once (ptr_seen: whole, every pixel of it as at rest, or torn between two places close by, taken while its rows
    were being written); the soft sprite's counts are given beside it"""
    hdf = prep_hdf(args, d, [(os.path.join(OUT, 'p96ptr'), 'c/p96ptr')], ['C:p96ptr'])
    notes = []
    for depth in P96SPRITE_DEPTHS:
        runs = {}
        for tag, extra, card in (('vram', [], 'soft sprite'), ('p96mem', ['-append', 'p96mem=1'], 'hardware sprite')):
            st, mv, log = p96sprite_run(args, os.path.join(d, depth, tag), hdf, depth, tag, extra)
            m = re.search(r'\[Mac\.card\] InitCard: [^\n]*', log)
            check(m and card in m.group(0), 'Not declared: %s (%s %s; %s)' % (card, depth, tag, m.group(0) if m else 'no InitCard line'))
            runs[tag] = (st, mv)
        (sv, mvv), (sp, mvp) = runs['vram'], runs['p96mem']
        for lab in sv:
            a, b = sv[lab], sp[lab]
            check(a[1:] == b[1:], 'Not at the same place: mouse %s against %s at "%s" (%s)' % (b[1:], a[1:], lab, depth))
            w, h, pa = a[0]
            pb = b[0][2]
            off = [(i // 3 % w, i // 3 // w) for i in range(12 * w * 3, len(pa), 3) if pa[i:i + 3] != pb[i:i + 3]]
            if off:
                Q.write_ppm(os.path.join(d, depth, 'diff-%s.ppm' % lab.replace(' ', '')), b[0])
            check(not off, 'Not equal: screen at "%s" (%s), %d pixels differ from the soft sprite\'s, first at %s' % (lab, depth, len(off), off[:3]))
        res = {}
        for tag, st, mv in (('vram', sv, mvv), ('p96mem', sp, mvp)):
            tpl = ptr_template(st['at 0'][0], st['at 1'][0], st['at 0'][1], st['at 0'][2])
            check(len(tpl) >= 20, 'Not found: pointer at "at 0" (%d pixels; %s %s)' % (len(tpl), depth, tag))
            check(ptr_find(st['at 0'][0], tpl) == [tuple(st['at 0'][1:])], 'Not found once: pointer at "at 0" (%s %s)' % (depth, tag))
            seen = [ptr_seen(img, tpl) for img in mv]
            for k, s in enumerate(seen):
                if s != 'whole': Q.write_ppm(os.path.join(d, depth, tag, '%s-%d.ppm' % (s, k)), mv[k])
            res[tag] = (seen.count('whole'), seen.count('torn'), seen.count('missing'), len(mv))
        whole, torn, miss, n = res['p96mem']
        check(n >= 5, 'Not enough screendumps during the moves: %d (%s)' % (n, depth))
        check(not miss, 'Not shown: pointer in %d of %d screendumps during the drag and the moves (%s; %d whole, %d torn)' % (miss, n, depth, whole, torn))
        notes.append('%s: 12 places equal to the soft sprite; dragging and moving %d of %d whole, %d torn, 0 without (soft sprite %d, %d, %d of %d)' % (
            (depth, whole, n, torn) + res['vram']))
    return '; '.join(notes)


def t_fpu(args, d):
    """stage 2 (stage2.S fsave_reset): FRESTORE of a null frame, then FSAVE; a 68040 writes a null frame.
    An idle frame (stock qemu 11.1) makes exec store the FPU registers at every task switch, and the ROM
    FastFileSystem's 512-byte coroutine stacks overflow (access faults at $FAEA60 on DH0; 40.068 A1200: $FAE174, A4000: $FA469C)"""
    with Q.Qemu('fpu', d, scsi(0, boot_img())) as q:
        m = q.wait_log(r'\[s2\] FPU reset state: FSAVE frame ([0-9a-f]{8})', 90)
        check(m, 'Not found: "[s2] FPU reset state" line')
        check(m.group(1) == '00000000', 'Not null: FSAVE frame in the FPU reset state, %s (qemu without tests/qemu-m68k-fsave.patch)' % m.group(1))
    return 'FSAVE frame in the reset state: null'


def t_traps(args, d):
    """bench/traptest: on VBR 0 one instruction that traps twice in the write trap (custom-page read,
    then a write into page 0) leaves the IPL it had before (0), not IPL 7 (cart/chip.c trace_one); with
    BPLCON0 LACE, VPOSR LOF takes both values (vecs.c lof); a trapped custom-register write writes no
    more than the access fault frame (60 bytes) below sp (cart.S ISTACKM); a read of CIA-B ICR clears
    timer B's flag (chip.c, CIA pages on VBR 0); a level 6 handler written at $78 runs at IPL 6
    (vecs.c disp_set); at IPL 6 a polled CIA-B timer B underflows and shows in ICR, at IPL 7 in
    INTREQR (vecs.c cia_live); after 52 ms without a CIA read, a polled one-shot timer is found in its
    window before it underflows (vecs.c CIA_STEP); after 71 ms without a tick CIA-A's TOD counts with the timers; the fault contract's cases (cart/chip.c acc_fault_c):
    MOVE16 and TAS into the custom page and page 0, a long write whose second half
    is in the custom page, TAS on the custom page on VBR 0, MOVEM.W of CIA-B ICR on VBR 0 (TB seen once, cleared),
    each by its bytes (qemu has no write-back slots, MA or LK); COLOR16-31 by one MOVEM.L, up and by -(An): every colour taken; the M bit: the extension's
    check at the start right (cart/chip.c mbit_check), and in user mode on a chip RAM page through the collector
    (chip_mod_pages): clear after a read 16 of 16 times, set after a read then a write 16 of 16; Line-A sites
    (cart/cart.S aline_hook): eight writes made sites, each right by the cells it wrote (a plain
    register, INTENA through custom_write, word, long, immediate, an address register, a d16(As) source word and long,
    the CCR, RAM, supervisor mode),
    counted, on VBR 0 too (slot $28 guarded) with another A-line word passed on to the handler at $28, put back; CIA-B's TOD read
    HI, MID, LO across 16 carries on the Amiga table and on VBR 0 at IPL 5 and 7: no value below the one before (the 8520's read
    latch, vecs.c tod_hi); after a SERPER write on the Mac ROM start (console on
    SCC channel B) the program goes on (devices/serial.c macser_irq, Tx IP reset by RR0)"""
    import re
    hdf = prep_hdf(args, d, [(os.path.join(OUT, 'traptest'), 'c/traptest')], ['traptest'])
    with Q.Qemu('traps', d, rom_args(hdf)) as q:
        q.whole = True
        m = q.wait_log(r'\[traptest\] IPL after the instruction: (\d)', 150)
        check(m, 'Not run: traptest')
        check(m.group(1) == '0', 'Not restored: IPL after the instruction that trapped twice is %s' % m.group(1))
        m = q.wait_log(r'\[traptest\] LOF values with LACE: (\d)', 60)
        check(m, 'Not run: traptest LOF reads')
        check(m.group(1) == '2', 'Not alternating: VPOSR LOF with LACE on VBR 0 (%s value(s) seen)' % m.group(1))
        m = q.wait_log(r'\[traptest\] bytes below sp \(write\): (\d+)', 30)
        check(m, 'Not run: traptest stack check')
        below = int(m.group(1))
        check(below <= 60, 'Too deep: a trapped write wrote %d bytes below sp (the format 7 frame is 60)' % below)
        m = q.wait_log(r'\[traptest\] ICR cleared by a read: (\w), TB flag seen: (\w)', 60)
        check(m, 'Not run: traptest ICR check')
        check(m.group(2) == 'y', 'Not seen: CIA-B timer B flag in ICR on VBR 0')
        check(m.group(1) == 'y', 'Not cleared: CIA-B ICR after a read on VBR 0')
        m = q.wait_log(r'\[traptest\] level 6 handler: ([0-9A-F]{8}), frame SR ([0-9A-F]{4}), handler SR ([0-9A-F]{4}), vector ([0-9A-F]{4})', 30)
        check(m, 'Not run: traptest level 6 handler')
        check(int(m.group(1), 16) >= 1, 'Not entered: the level 6 handler written at $78 on VBR 0')
        check(int(m.group(3), 16) & 0x0700 == 0x0600, 'Not at IPL 6: the level 6 handler on VBR 0 runs with SR %s' % m.group(3))
        check(int(m.group(2), 16) & 0x0700 == 0 and int(m.group(4), 16) & 0x0FFF == 0x078, 'Not an autovector frame: frame SR %s, vector %s' % (m.group(2), m.group(4)))
        m = q.wait_log(r'\[traptest\] CIA-B TB at IPL 6: seen (\w), cleared by a read (\w); INTREQR EXTER at IPL 7: (\w)', 30)
        check(m, 'Not run: traptest CIA reads at IPL 6-7')
        check(m.group(1) == 'y', 'Not seen: CIA-B timer B underflow polled in ICR at IPL 6 (the timers count only in the tick)')
        check(m.group(2) == 'y', 'Not cleared: CIA-B ICR after a read at IPL 6')
        check(m.group(3) == 'y', 'Not seen: INTREQR EXTER polled at IPL 7 after a CIA-B timer B underflow')
        m = q.wait_log(r'\[traptest\] interrupt before the next instruction: by INTREQ (\d\d) of 16, by INTENA (\d\d) of 16', 90)
        check(m, 'Not run: traptest interrupts by INTREQ and INTENA')
        check(m.groups() == ('16', '16'), 'Not taken before the next instruction: an interrupt that INTREQ or INTENA with SET lets through (%s and %s of 16; cart/cart.S trap_irq)' % m.groups())
        m = q.wait_log(r"\[traptest\] program interrupts on the cartridge's stack: (\d\d) of (\d{3}) frames", 90)
        check(m and int(m.group(2)) >= 100, 'Not run: traptest VERTB server over a loop of MOVE from SR')
        check(m.group(1) == '00', "Not on the program's stack: %s of %s VERTB interrupts over a loop of MOVE from SR (cart/cart.S exc_hook at IPL 7)" % m.groups())
        m = q.wait_log(r'\[traptest\] CIA-A TOD stood while timer B took what a stall of 71 ms left owed: (.) of (.) stalls', 90)
        check(m, 'Not run: traptest CIA-A TOD after a stall')
        check(m.group(2) == '8', 'Not provoked: %s of 8 stalls of 71 ms left the CIA timers counts owed (bench/traptest.c tod_stall)' % m.group(2))
        check(m.group(1) == '0', 'Not counted with the timers: CIA-A TOD stood %s of %s times while timer B took what was owed (cart/vecs.c cia_count)' % m.groups())
        m = q.wait_log(r'\[traptest\] CIA-B TB masked: ICR bit 7 (\w), EXTER (\w)', 30)
        check(m, 'Not run: traptest masked CIA flag')
        check(m.groups() == ('n', 'n'), 'Not masked: CIA-B TB with its ICR mask bit clear: ICR bit 7 %s, EXTER raised %s (cart/vecs.c icr_out)' % m.groups())
        m = q.wait_log(r'\[traptest\] CIA-B TB one-shot polled after 52 ms without a read: window seen (\S)', 30)
        check(m, 'Not run: traptest CIA-B TB poll after a gap')
        check(m.group(1) != '-', 'Not timed: traptest busy loop (CIA-B TB did not count at IPL 7)')
        check(m.group(1) == 'y', 'Not seen: CIA-B TB below $3000 after a 52 ms gap (the gap counted in one step past 0)')
        m = q.wait_log(r'\[traptest\] TOD read across carries \(CIA-B HI, MID, LO\): Amiga table at IPL 5 (\d+) carries, (\d+) below the read before; '
                       r'VBR 0 at IPL 5 (\d+) carries, (\d+) below; VBR 0 at IPL 7 (\d+) carries, (\d+) below', 60)
        check(m, 'Not run: traptest TOD read across carries')
        tod = [(w, int(m.group(2 * i + 1)), int(m.group(2 * i + 2))) for i, w in enumerate(('on the Amiga table', 'on VBR 0 at IPL 5', 'on VBR 0 at IPL 7'))]
        bad = ['%s %d carries' % (w, c) for w, c, n in tod if c < 16]
        check(not bad, 'Not counted: CIA-B TOD %s (16 wanted)' % ', '.join(bad))
        bad = ['%s %d' % (w, n) for w, c, n in tod if n]
        check(not bad, 'Not latched: CIA-B TOD values below the read before (a carry between the reads; vecs.c tod_hi) %s' % ', '.join(bad))
        m = q.wait_log(r'\[traptest\] MOVE16 into the custom page: (\w), TAS there: (\w); into page 0: (\w), TAS there: (\w); long across into the custom page: (\w); TAS on the custom page on VBR 0: (\w); MOVEM.W of ICR: TB seen (\w), cleared (\w)', 30)
        check(m, 'Not run: traptest fault contract steps (MOVE16, TAS, misaligned, MOVEM)')
        p1 = ['MOVE16 into the custom page', 'TAS on the custom page', 'MOVE16 into page 0', 'TAS on page 0',
              'long write across into the custom page', 'TAS on the custom page on VBR 0', 'CIA-B TB in ICR read by MOVEM.W on VBR 0',
              'ICR cleared by the MOVEM.W read']
        bad = [p1[i] for i in range(8) if m.group(i + 1) != 'y']
        check(not bad, 'Not right: %s' % ', '.join(bad))
        m = q.wait_log(r'\[traptest\] MOVEM.L to COLOR16-31: colours taken (\d) of 8, by -\(An\) (\d) of 8', 30)
        check(m, 'Not run: traptest MOVEM.L to the colour registers')
        check(m.groups() == ('8', '8'), 'Not taken: colours beyond the first 16 bytes of a MOVEM.L (%s of 8, by -(An) %s of 8)' % m.groups())
        m = q.wait_log(r'\[traptest\] M bit (?:at the start: (\S); in user mode set after a read (\d+) of 16, after a read then a write (\d+) of 16|in user mode: no collector)', 30)
        check(m, 'Not run: traptest M bit step')
        check(m.group(1), 'Not run: traptest M bit step (no collector in the diagnostic table or no chip memory)')
        check(m.group(1) == '1', "Not right: the extension's M bit check at the start (%s: 2 no M after a read then a write, 3 M after a read)" % m.group(1))
        check(int(m.group(2)) == 0, 'Not clear: M after a read alone in user mode (%s of 16)' % m.group(2))
        check(int(m.group(3)) == 16, 'Not set: M after a read then a write in user mode (%s of 16; qemu issue 3486, tests/qemu-m68k-tlb-modified.patch)' % m.group(3))
        al = ['sites made', 'BLTAFWM word', 'N and Z', 'long', 'INTENA off', 'on', 'immediate long', 'An source', 'RAM',
              'supervisor mode', 'writes counted', 'site on VBR 0', 'another A-line word to the handler at $28 on VBR 0', 'sites put back',
              'd16(As) source word', 'd16(As) source long']
        m = q.wait_log(r'\[traptest\] Line-A: (?:sites made (\w), BLTAFWM word (\w), N and Z (\w), long (\w), INTENA off (\w), on (\w), '
                       r'immediate long (\w), An source (\w), RAM (\w), supervisor mode (\w), writes counted (\w); on VBR 0: site (\w), '
                       r'another A-line word to the handler at \$28 (\w); sites put back (\w); d16\(As\) source: word (\w), long (\w)|no Line-A function)', 30)
        check(m and m.group(1), 'Not run: traptest Line-A step (cart/cart.S aline_hook, diag.h D_FN_ALINE)')
        bad = [al[i] for i in range(16) if m.group(i + 1) != 'y']
        check(not bad, 'Not right: Line-A %s' % ', '.join(bad))
        check(q.wait_log(r'SERPER written, 50 frames later', 30), 'Not run on: traptest after its SERPER write (SCC interrupt storm)')
        check(q.wait_log(r'SetSwitch on', 60), 'Not reached: Workbench after traptest')
        time.sleep(3)
        no_bad(q)
        use = istack_use(q)
    return ('interrupt stack deepest %s bytes; ' % use) + 'IPL after the instruction that trapped twice: 0; LOF with LACE: both values; %d bytes below sp for a trapped write; ICR cleared by a read; level 6 handler at IPL 6; CIA timers count at IPL 6-7; timer window seen after a gap; MOVE16, TAS, a long across a page start, MOVEM.W of ICR right; M bit right at the start and in user mode (16 of 16); Line-A sites right (16 checks); TOD read across 16 carries in each of three modes: none below the read before' % below


def wt_grad(over):
    """bench/wintest's copper gradients (grad0, grad1, over0, over1 there): colour 0 and colour 1 of display line L
    as 12-bit values"""
    if over:
        return (lambda l: (l >> 4) << 8 | (l & 15) << 4 | 3), (lambda l: (15 - (l >> 4)) << 8 | 5 << 4 | (l & 15))
    return (lambda l: (l >> 4) << 8 | (15 - (l >> 4)) << 4 | ((l >> 1 & 7) + 4)), \
        (lambda l: (15 - (l >> 4)) << 8 | ((l >> 2 & 3) * 4 + 1) << 4 | 9)


def wt_rows(rl, rows):
    """bench/wintest's buffers: per row (left half white, right half white), points for the check; rl: a display line's middle row"""
    ok = (lambda c: max(c) < 40, lambda c: min(c) > 180)
    return [(x, rl(0x2C + r), 'row %d, %s half: %s' % (r, side, ('colour 0', 'white')[v]), ok[v])
            for r, lr in rows.items() for x, side, v in ((100, 'left', lr[0]), (540, 'right', lr[1]))]


def t_windows(args, d):
    """bench/wintest: a frame of two display windows (a 5-line DIWHIGH bar from line $1E, then a lores view on lines
    $2A-$121): the frame's lines from the bar's first to the normal display's last ($12B) on the screen's height
    (vecs.c vecs_render, the row mapping: the span of its lines with bitplanes, not the first window, widened to the
    normal display), the view in the middle, border below its last line; a colour set 8 colour clocks before the window's right edge shows from the next line; then a frame whose window stop lies below
    its start (DIWSTRT $2C81, DIWSTOP $2C21, DIWHIGH $0100: stop $021, start $081), open to the line's end:
    yellow across the screen; then one closed between $A1 and $C0 (DIWSTRT $2CC1, DIWSTOP $2CA1) with sprite 0 in
    the closed part (not shown, colour 0) and sprite 1 in the open part (red); then two copper gradients on colours 0 and 1 (vecs.c
    xm_build): 192 colours, each row of the Mac screen in its line's exact colours (the frame CLUT), and 512
    colours, more than the CLUT holds: each row in its line's colours through the RGB332 CLUT; then lists rewritten in
    place between frames (vecs.c "Copper list reuse"): one with COP1LC kept, cyan then orange; two in one page switched
    every frame, light blue, both rewritten, lime with the second left set; then a copper loop (WAITs with comparison
    enable bits clear, a SKIP over COPJMP2): bands of four lines, in a window open over the whole frame with the bitplane DMA on lines $2C-$12B only; then idle frames (vecs.c "Idle frames"):
    after unchanged frames a CPU write of COLOR01, of SPR2POS alone, of a DMA sprite's POS word in chip RAM, of DIWSTRT
    with DDFSTRT, each shown; then a window from $81 with DDFSTRT $38 and scroll 15 (its first 15 pixels colour 0, a sprite
    over them) and one of 352 lores pixels (doubled, cropped at both sides);
    then DMACON BPLEN: off for lines $44-$47 in a copper list (colour 0, the plane pointers stand; on
    again behind line $47's fetch), and cleared by the CPU (colour 0 everywhere); then the border: COLOR00 blue, black with
    BPLCON3 BRDRBLNK and BPLCON0 ECSENA; then a sprite with POS and CTL from the copper and sprite DMA on from line $2C;
    then the vertical window as a flip-flop (vecs.c vw): DIWHIGH $2000 at line $60 moving the stop to the passed line
    $02C (open to the frame's end, vAmigaTS diwsub), and a stop $080 above the start $0A0 (open from $A0 to the end);
    then the NTSC beam: a sprite from line $16, whose control words are fetched on line $14 (PAL $19);
    then two buffers shown in turn, alike but for some rows, written by the CPU and the blitter while hidden and while shown"""
    hdf = prep_hdf(args, d, [(os.path.join(OUT, 'wintest'), 'c/wintest')], ['Run >NIL: wintest'])
    with Q.Qemu('windows', d, bench_args(hdf), bios=False, console='A') as q:
        check(q.wait_log(r'\[wintest\] shown', 150), 'Not shown: wintest display')
        time.sleep(3)
        w, h, px = q.screendump(os.path.join(d, 'windows.ppm'))
        def rgb(x, y):
            i = (y * w + x) * 3
            return px[i], px[i + 1], px[i + 2]
        row = lambda line: (line - 0x1E) * h // (0x12C - 0x1E)      # line $1E (the bar's first) to $12B on the height
        bad = [(x, y, rgb(x, y)) for x, y in ((320, 240), (100, row(0x40)), (540, row(0xF8))) if not (rgb(x, y)[1] > 180 and rgb(x, y)[0] < 80)]
        check(not bad, 'Not shown: the view in green across the screen %s' % bad)
        # lines $60-$67: cyan from HP $40, red from HP $D8 (the window's edge at $E0), which shows from the next line only
        bad = [(y, rgb(320, y)) for y in range(row(0x61) + 1, row(0x67)) if not (rgb(320, y)[0] < 80 and rgb(320, y)[1] > 180 and rgb(320, y)[2] > 180)]
        check(not bad, 'Not cyan: lines $61-$66, whose colour 1 turns red 8 colour clocks before the window\'s edge %s' % bad[:4])
        # line $FF (row 400) on: blue after WAIT $FE,$DF passed at once; line $110 (row 430) on: magenta; below the
        # view's last line ($121, row 462 on): the border (colour 0, black)
        blue, mag, bord = rgb(320, row(0x108)), rgb(320, row(0x118)), rgb(320, row(0x122) + 1)
        check(blue[2] > 180 and blue[0] < 80 and blue[1] < 80, 'Not blue: colour 1 after WAIT $FF07 and WAIT $FE,$DF (row %d: %s)' % (row(0x108), blue))
        check(mag[0] > 180 and mag[2] > 180 and mag[1] < 80, 'Not magenta: colour 1 from line $110 after WAIT $FF,$DF and WAIT $10,$07 (row %d: %s)' % (row(0x118), mag))
        check(bord == (0, 0, 0), 'Not the border: below the view\'s last line $121 (row %d: %s)' % (row(0x122) + 1, bord))
        check(q.wait_log(r'\[wintest\] wrapped', 30), 'Not shown: wintest wrapped window')
        time.sleep(3)
        w, h, px = q.screendump(os.path.join(d, 'windows-wrapped.ppm'))
        bad = [(x, y, rgb(x, y)) for x, y in ((320, 240), (600, 240)) if not (rgb(x, y)[0] > 180 and rgb(x, y)[1] > 180 and rgb(x, y)[2] < 80)]
        check(not bad, 'Not shown: the window whose stop lies below its start, in yellow to the right side %s' % bad)
        # the window open from the fetch's start ($81) to $A0 and from $C1 on, closed between; sprite 0 at H $B0 in the
        # closed part, sprite 1 at H $E0 in the open part, each shown one lores pixel right of H (lores doubled from
        # $81: x = (H - $81) * 2 when 640 fit; lines $2C-$12B on the screen's rows)
        check(q.wait_log(r'\[wintest\] wrapped sprites', 30), 'Not shown: wintest wrapped window with sprites')
        time.sleep(3)
        w, h, px = q.screendump(os.path.join(d, 'windows-wrapped-sprites.ppm'))
        xs = 2 if w >= 640 else 1
        hx = lambda H: (w - 320 * xs) // 2 + (H - 0x81) * xs
        r48 = ((0x48 - 0x2C) * h // 256 + (0x49 - 0x2C) * h // 256) // 2          # line $48: the sprites' middle
        is0 = lambda c: max(c) < 40
        isred = lambda c: c[0] > 180 and c[1] < 80 and c[2] < 80
        isyel = lambda c: c[0] > 180 and c[1] > 180 and c[2] < 80
        want = [(hx(0xB9), r48, 'colour 0 (sprite 0 in the closed part)', is0),
                (hx(0xA8), r48, 'colour 0 (the closed part)', is0),
                (hx(0xE9), r48, 'red (sprite 1 in the open part)', isred),
                (hx(0xD0), r48, 'yellow (the open part left of sprite 1)', isyel),
                (hx(0x100), r48, 'yellow (the open part right of sprite 1)', isyel),
                (hx(0xB9), (0x60 - 0x2C) * h // 256, 'colour 0 (the closed part below the sprites)', is0)]
        bad = [(x, y, name, rgb(x, y)) for x, y, name, ok in want if not ok(rgb(x, y))]
        check(not bad, 'Not shown: sprites clipped to the wrapped window %s' % bad)
        # lines $2C-$12B on 480 rows; the plane's left half (x < 320) shows colour 1, its right half colour 0
        c24 = lambda c: ((c >> 8 & 15) * 17, (c >> 4 & 15) * 17, (c & 15) * 17)
        q332 = lambda t: ((t[0] >> 5) * 255 // 7, (t[1] >> 5) * 255 // 7, (t[2] >> 6) * 85)
        for over, tag, name in ((0, r'\[wintest\] gradient\s', 'gradient'), (1, r'\[wintest\] gradient, too many', 'gradient-over')):
            check(q.wait_log(tag, 30), 'Not shown: wintest %s' % name)
            time.sleep(3)
            w, h, px = q.screendump(os.path.join(d, 'windows-%s.ppm' % name))
            g0, g1 = wt_grad(over)
            bad = []
            for l in range(256):
                for r in range(l * h // 256, (l + 1) * h // 256):
                    for x, c in ((160, g1(l)), (480, g0(l))):
                        want = q332(c24(c)) if over else c24(c)
                        if rgb(x, r) != want:
                            bad.append((x, r, l, rgb(x, r), want))
            check(not bad, 'Not shown: the %s in its %s colours: %d pixels unlike, first %s' % (name, 'RGB332' if over else 'exact', len(bad), bad[:4]))
        # lists rewritten in place between frames (vecs.c "Copper list reuse"): one list, COP1LC kept; two lists in one
        # page switched every frame, both rewritten, the second left set
        mid = lambda v: 100 < v < 170
        for tag, name, want, ok in ((r'\[wintest\] rewritten list\s', 'rewritten', 'cyan', lambda c: c[0] < 80 and c[1] > 180 and c[2] > 180),
                                    (r'\[wintest\] rewritten list, changed', 'rewritten-changed', 'orange after the rewrite', lambda c: c[0] > 180 and mid(c[1]) and c[2] < 80),
                                    (r'\[wintest\] two lists\s', 'two', 'light blue', lambda c: c[0] < 80 and mid(c[1]) and c[2] > 180),
                                    (r'\[wintest\] two lists, changed', 'two-changed', 'lime after both were rewritten', lambda c: mid(c[0]) and c[1] > 180 and c[2] < 80)):
            check(q.wait_log(tag, 30), 'Not shown: wintest %s' % name)
            time.sleep(3)
            w, h, px = q.screendump(os.path.join(d, 'windows-%s.ppm' % name))
            bad = [(x, y, rgb(x, y)) for x, y in ((320, 240), (100, 120), (540, 400)) if not ok(rgb(x, y))]
            check(not bad, 'Not shown: the %s list in %s %s' % (name, want, bad))
        # the copper loop (cart/vecs.c cop_meet, SKIP): lines $2C-$12B on the rows
        check(q.wait_log(r'\[wintest\] copper loop', 30), 'Not shown: wintest copper loop')
        time.sleep(3)
        w, h, px = q.screendump(os.path.join(d, 'windows-loop.ppm'))
        cols = {'white': (255, 255, 255), 'cyan': (0, 255, 255), 'orange': (255, 136, 0), 'green': (0, 255, 0)}
        bad = []
        for l in range(0x2C, 0x12C):
            c = 'white' if l < 0x40 else 'green' if l >= 0x78 else 'orange' if l & 4 else 'cyan'
            y = (l - 0x2C) * h // 256
            if any(abs(p - v) > 20 for p, v in zip(rgb(320, y), cols[c])): bad.append((hex(l), y, c, rgb(320, y)))
        check(not bad, 'Not shown: the copper loop of masked WAITs and a SKIP, %d lines, first %s' % (len(bad), bad[:4]))
        isb = lambda c: c[0] < 80 and c[1] < 80 and c[2] > 180
        rl = lambda v: ((v - 0x2C) * h // 256 + (v + 1 - 0x2C) * h // 256) // 2     # the middle of line v ($2C-$12B on the rows)
        rt = lambda v: ((v - 0x2C) * h // 268 + (v + 1 - 0x2C) * h // 268) // 2     # the same for lines $2C-$137
        rn = lambda v: ((v - 0x15) * h // 223 + (v + 1 - 0x15) * h // 223) // 2     # the same for lines $15-$F3
        # idle frames (cart/vecs.c "Idle frames"): a list of the plane pointer alone, the rest written by the CPU; each
        # change a CPU write after frames that drew nothing. Sprite 2 (colour 21 red) at H $C1, then $121 (shown one lores
        # pixel right of H); with sprite DMA on lines $80-$8F
        isw = lambda c: min(c) > 180
        ismag = lambda c: c[0] > 180 and c[1] < 80 and c[2] > 180
        r88 = ((0x88 - 0x2C) * h // 256 + (0x89 - 0x2C) * h // 256) // 2
        a, b = hx(0xC1 + 9), hx(0x121 + 9)
        for tag, name, want in ((r'\[wintest\] idle\s', 'idle', [(320, 240, 'white', isw), (100, 120, 'white', isw), (540, 400, 'white', isw)]),
                                (r'\[wintest\] idle colour', 'idle-colour', [(320, 240, 'magenta after COLOR01 was written', ismag), (540, 400, 'magenta', ismag)]),
                                (r'\[wintest\] idle sprite\s', 'idle-sprite', [(a, 240, 'red (sprite 2 at H $C1)', isred), (b, 240, 'white', isw)]),
                                (r'\[wintest\] idle sprite moved', 'idle-sprite-moved', [(a, 240, 'white (sprite 2 gone from H $C1)', isw),
                                                                                        (b, 240, 'red (sprite 2 at H $121 after SPR2POS alone was written)', isred)]),
                                (r'\[wintest\] idle sprite data\s', 'idle-sprite-data', [(a, r88, 'red (DMA sprite 2 at H $C1)', isred), (b, r88, 'white', isw),
                                                                                         (a, 240, 'white below the sprite', isw)]),
                                (r'\[wintest\] idle sprite data moved', 'idle-sprite-data-moved', [(a, r88, 'white (DMA sprite 2 gone from H $C1)', isw),
                                                                                                  (b, r88, 'red (DMA sprite 2 at H $121 after its POS word was written)', isred)]),
                                (r'\[wintest\] idle window\s', 'idle-window', [(16, 240, 'white', isw), (320, 240, 'white', isw), (w - 16, 240, 'white', isw)]),
                                (r'\[wintest\] idle window changed', 'idle-window-changed', [(16, 240, 'colour 0 left of the window from H $A1', is0),
                                                                                            (320, 240, 'white', isw), (w - 16, 240, 'colour 0 right of the narrower window', is0)]),
                                # windows as games have them (cart/vecs.c vecs_render, the line's layout): pixels 0-14 the
                                # scroll's, sprite 2 over 0-15; 352 lores pixels doubled, 16 off each side, sprite 2 at 32-47 of them
                                (r'\[wintest\] scrolled window', 'scrolled', [(2, 240, 'colour 0, the scroll 15 blank pixels', is0), (27, 240, 'colour 0', is0),
                                                                              (32, 240, 'white from pixel 15 on', isw), (w - 2, 240, 'white', isw),
                                                                              (2, r88, 'red (sprite 2 at H $80 over the blank pixels)', isred), (29, r88, 'red', isred), (34, r88, 'white', isw)]),
                                (r'\[wintest\] overscan window', 'overscan', [(1, 240, 'white', isw), (w - 2, 240, 'white', isw), (28, r88, 'white', isw),
                                                                              (34, r88, 'red (sprite 2 at H $80)', isred), (61, r88, 'red', isred), (66, r88, 'white', isw)]),
                                (r'\[wintest\] bitplane DMA in a list', 'dma-list',
                                 [(x, rl(v), what, ok) for v, l, r in ((0x42, isw, is0), (0x45, is0, is0), (0x47, is0, is0), (0x48, is0, isw), (0x4B, is0, isw), (0x4C, isw, is0))
                                  for x, what, ok in ((208, 'line $%X left' % v, l), (432, 'line $%X right' % v, r))]),
                                (r'\[wintest\] bitplane DMA on', 'dma-on', [(320, 240, 'white', isw)]),
                                (r'\[wintest\] bitplane DMA off', 'dma-off', [(16, 240, 'colour 0 (BPLEN off)', is0), (320, 240, 'colour 0 (BPLEN off)', is0)]),
                                (r'\[wintest\] border\s', 'border', [(16, 240, 'blue left of the window', isb), (320, 240, 'white', isw), (w - 16, 240, 'blue right of the window', isb)]),
                                (r'\[wintest\] border blank', 'border-blank', [(16, 240, 'black left of the window', is0), (320, 240, 'white', isw), (w - 16, 240, 'black right of the window', is0)]),
                                (r'\[wintest\] sprite data alone', 'sprite-data-alone', [(a, r88, 'red (sprite 2 at H $C1, POS and CTL by the copper, DMA from line $2C)', isred), (b, r88, 'white', isw)]),
                                (r'\[wintest\] tall window', 'tall', [(320, 1, 'white in line $2C', isw), (320, rl(0xF2), 'white in line $F2', isw),
                                                                      (320, rl(0xF5), 'colour 0 in line $F5, the planes off', is0)]),
                                # the vertical window a flip-flop (cart/vecs.c vw; lines $2C-$137, the frame's last, on the rows; Minimig agnus_bitplanedma.v vdiwena, WinUAE check_bpl_vdiw)
                                (r'\[wintest\] stop passed', 'stop-passed', [(320, rt(0x40), 'white in line $40', isw),
                                                                             (320, rt(0x80), 'white in line $80, the stop moved above the beam at $60', isw),
                                                                             (320, rt(0x120), 'white in line $120', isw)]),
                                (r'\[wintest\] stop above start', 'stop-above', [(320, rt(0x60), 'colour 0 in line $60, above the start', is0),
                                                                                 (320, rt(0xC0), 'white in line $C0, the stop $080 above the start $0A0', isw),
                                                                                 (320, rt(0x120), 'white in line $120', isw)]),
                                # the NTSC beam: lines $15-$F3 on the rows (cart/sprite.c vbe)
                                (r'\[wintest\] ntsc sprite', 'ntsc-sprite', [(a, rn(0x1E), 'red in line $1E (NTSC: sprite 2 on lines $16-$25, its control words fetched on line $14)', isred),
                                                                             (b, rn(0x1E), 'white in line $1E beside it', isw), (a, rn(0x40), 'white in line $40 below it', isw)]),
                                # two buffers in turn (cart/vecs.c line_f): rows as (row, left white, right white)
                                (r'\[wintest\] new buffer\s', 'buffer', wt_rows(rl, {10: (1, 0), 23: (1, 0), 30: (1, 0), 50: (1, 0), 110: (1, 0)}) +
                                 [(206 * 2, rl(0x2C + 23), 'white: row 23 at 206', isw), (180 * 2, rl(0x2C + 23), 'colour 0: row 23 at 180, where the other buffer has it', is0)]),
                                (r'\[wintest\] new buffer, written\s', 'buffer-written', wt_rows(rl, {10: (1, 0), 30: (1, 0), 41: (1, 1), 58: (1, 1), 61: (1, 0), 101: (1, 1), 118: (1, 1), 121: (1, 0), 170: (1, 0)}) +
                                 [(206 * 2, rl(0x2C + 23), 'colour 0: row 23 at 206', is0), (180 * 2, rl(0x2C + 23), 'white: row 23 at 180', isw)]),
                                (r'\[wintest\] new buffer, written while shown', 'buffer-shown', wt_rows(rl, {10: (0, 0), 30: (1, 0), 50: (1, 0), 110: (1, 0), 161: (1, 1), 178: (1, 1), 190: (1, 0), 201: (1, 1), 206: (1, 1), 210: (1, 0)})),
                                (r'\[wintest\] new buffer each frame', 'buffer-frames', wt_rows(rl, dict([(8 * k + 4, (0 if k < 2 else 1, 0)) for k in range(24)] + [(193, (1, 1)), (198, (1, 1)), (202, (1, 0)), (240, (1, 0))])))):
            check(q.wait_log(tag, 30), 'Not shown: wintest %s' % name)
            time.sleep(3)
            w, h, px = q.screendump(os.path.join(d, 'windows-%s.ppm' % name))
            bad = [(x, y, what, rgb(x, y)) for x, y, what, ok in want if not ok(rgb(x, y))]
            check(not bad, 'Not shown: wintest %s %s' % (name, bad))
        check(q.wait_log(r'\[wintest\] done', 30), 'Not done: wintest')
        time.sleep(2)
        no_bad(q)
    sys.path.insert(0, os.path.join(BOOT, 'bench'))
    import winref
    winuae_pictures('wintest', 'aga', [(os.path.join(d, 'windows%s.ppm' % ('-' + k if k else '')), *v) for k, v in winref.WINTEST.items()])
    return 'view of the second window across the screen (green at the centre); copper waits past line 255: blue from $FF, magenta from $110; stop below the start: yellow at the centre and at x 600; sprites in a wrapped window: the one in the closed part hidden, the one in the open part red; copper gradients: 192 colours exact, 512 through RGB332, every row; lists rewritten in place: one (cyan, then orange), two switched every frame (light blue, then lime); a copper loop of masked WAITs and a SKIP, the lines limited by the bitplane DMA: the colour of every line; idle frames: COLOR01, SPR2POS alone, a DMA sprite\'s POS word and DIWSTRT with DDFSTRT written by the CPU, each shown; a scrolled window whole, its sprite over the blank pixels; 352 lores pixels doubled; bitplane DMA off for four lines of a list and by the CPU; the border in colour 0 and blanked; a sprite whose POS/CTL fetch had no DMA; a window taller than the lines with planes; the vertical window a flip-flop: a stop moved above the beam, a stop above the start; a sprite from line $16 of an NTSC beam'


def t_dmahigh(args, d):
    """bench/dmahigh with 8 MB of chip RAM (qemu -append chipram=8, the size of --chip 8; with --chip 1, 2 or 4 there
    is no chip RAM above 4 MB and the test is not run): the custom chips' DMA pointers above $400000 (23 bits, cart/
    vecs.c chip_mask $7FFFFE). The program takes 64 KB chip blocks until one starts at $400000 or above; there three
    blits (a plain copy, the fast path; a D-only fill; A shifted by 4 with B and C, the general loop) are read back
    against its model, the pointer cells at their end addresses, and Paula channel 0 plays a 32-sample sine from the
    block at period 111, a buffer of 111 cycles 9 times: 998.6 Hz in qemu's WAV output (tone_windows: the pitch in the 20 ms
    windows that hold the tone, at least 10; the program counts the 10 interrupts);
    a level-4 handler in the block that builds a 68000 interrupt frame by hand is entered and rewritten (cart/m68k.c
    m68k_patch_handler: chip RAM programs up to the chip RAM's end, not 2 MB)"""
    import re
    if CHIP and CHIP < 8: return 'not run: --chip %d leaves no chip RAM above 4 MB' % CHIP
    hdf = prep_hdf(args, d, [(os.path.join(OUT, 'dmahigh'), 'c/dmahigh')], ['dmahigh'])
    wav = os.path.join(d, 'dmahigh.wav')
    if os.path.exists(wav): os.remove(wav)
    with Q.Qemu('dmahigh', d, bench_args(hdf) + ([] if CHIP else ['-append', 'chipram=8']), bios=False, audio_wav=wav, console='A') as q:
        check(q.wait_log(r'chip RAM 8192 KB \(exec: 8192 KB\)', 60), 'Not laid out: 8 MB of chip RAM (no "chip RAM 8192 KB (exec: 8192 KB)")')
        m = q.wait_log(r'\[dmahigh\] (chip block at \$([0-9a-f]{8})|no chip block[^\n]*)', 150)
        check(m and m.group(2), 'Not had: a chip block above $400000 (%s)' % (m.group(1) if m else 'no "[dmahigh]" line'))
        blk = int(m.group(2), 16)
        check(blk >= 0x00400000, 'Not above 4 MB: chip block at $%08x' % blk)
        e = q.wait_log(r'\[dmahigh\] done, errors ([0-9a-f]{2})', 60)
        check(e, 'Not done: dmahigh (no "[dmahigh] done")')
        log = q.log()[m.start():e.end()]
        bad = re.findall(r'\[dmahigh\] (blit \d (?!ok)[^\n]*|timeout[^\n]*)', log)
        check(not bad and e.group(1) == '00', 'Not matched: %s' % ('; '.join(bad) or 'errors %s' % e.group(1)))
        ok = re.findall(r'\[dmahigh\] blit (\d) ok, D at \$([0-9a-f]{8}) to \$([0-9a-f]{8})', log)
        check(len(ok) == 3, 'Not blitted: %d of 3 blits ok' % len(ok))
        check(re.search(r'\[dmahigh\] sample played, 000a interrupts', log), 'Not played: 10 AUD0 interrupts (the start and 9 buffer ends)')
        l4 = re.search(r'\[dmahigh\] level 4 handler at \$([0-9a-f]{8}): entered ([0-9a-f]{4}) times, first word \$([0-9a-f]{4}), (\w+)', log)
        check(l4 and l4.group(4) == 'rewritten' and re.search(r'68000 interrupt frame built by hand at \$%s' % l4.group(1), log),
              'Not rewritten: the 68000 interrupt frame of a handler above 4 MB (%s)' % (l4.group(0) if l4 else 'no "[dmahigh] level 4" line'))
        time.sleep(1)
        no_bad(q)
    hz, n = tone_windows(wav)
    check(n >= 10, 'Not heard: %d windows of 20 ms of the sample (10 wanted)' % n)
    check(abs(hz - 998.6) <= 998.6 * 0.02, 'Not matched: pitch %.1f Hz (998.6 Hz expected)' % hz)
    return 'chip block at $%08x; blits %s read back as the model; sample %.1f Hz in %d windows of 20 ms; level 4 handler at $%s rewritten' % (
        blk, ', '.join('%s (D $%s to $%s)' % b for b in ok), hz, n, l4.group(1))


def tone_windows(path):
    """(median pitch in Hz, windows) of the left channel's 20 ms windows in which every 2 ms holds the tone (a peak above
    a quarter of the WAV's): a pitch that gaps leave alone. Paula's channel follows the wall clock (cart/paula.c), so
    under a host load parts of the sample can be missing from the WAV (dmahigh at a load of 89: 572 of its 999 cycles),
    and tone()'s pitch over the whole span came out at 580.8 Hz, though each window held 1000 Hz"""
    import statistics
    rate, x, _ = wav_left(path)
    thr = max(abs(v) for v in x) // 4 if x else 1
    check(thr > 250, 'Not heard: WAV silent (peak %d)' % (thr * 4))
    w, s, fr = rate // 50, rate // 500, []
    for i in range(0, len(x) - w, w):
        seg = x[i:i + w]
        if all(max(abs(v) for v in seg[j:j + s]) > thr for j in range(0, w - s + 1, s)):
            fr.append(sum(1 for k in range(1, w) if seg[k - 1] < 0 <= seg[k]) * rate / w)
    return (statistics.median(fr) if fr else 0.0), len(fr)


def t_vbr0(args, d):
    """bench/vbrtest as C:WHDLoad: the virtual VBR 0 (cart/vbr.c vbr_movec): after a write into page 0 above the
    vectors, MOVEC D0,VBR with 0 is rerouted, MOVEC VBR,D1 reads 0, a TRAP #0 is taken with its handler at
    $80 and the supervisor stack at $600 in page 0, an A-line word reaches the handler written at $28 (cart/cart.S
    aline_hook passes it on), and the old VBR goes back. Then vbrtest BEAM: a picture of the chip set shown, 80 frames
    of beam reads only without sound and 480 while four channels play: every line of the frame read in one of them, those
    off the picture again within 12 (cart/vecs.c beam_n, cart/devices/audio.c macaudio_tick)"""
    hdf = prep_hdf(args, d, [(os.path.join(OUT, 'vbrtest'), 'c/WHDLoad')], ['WHDLoad', 'WHDLoad BEAM'])
    # qemu -icount as test beam: on the host's clock the traps of a busy host take lines, and no line stays hidden from vbrtest BEAM
    with Q.Qemu('vbr0', d, bench_args(hdf) + (['-icount', SPEED_ICOUNT] if SPEED_ICOUNT else []), bios=False, console='A') as q:
        m = q.wait_log(r'\[vbrtest\] VBR read 0: (\w), trap on a page-0 stack: (\w), MOVEC rerouted: (\w), A-line word to the handler at \$28: (\w)', 150)
        check(m, 'Not run: vbrtest')
        check(m.group(3) == 'y', 'Not rerouted: the MOVEC to VBR of the program named WHDLoad')
        check(m.group(1) == 'y', 'Not 0: VBR read back after MOVEC 0')
        check(m.group(2) == 'y', 'Not taken: TRAP #0 with the supervisor stack in page 0')
        check(m.group(4) == 'y', 'Not passed on: an A-line word that is no Line-A site, to the handler written at $28 (cart/cart.S aline_hook)')
        c = q.wait_log(VBRTEST_CELLS, 30)
        check(c, 'Not shown: the cells vbrtest reads')
        before, during, after = vbrtest_cells(c)
        check(before == during == after, 'Changed with no program records: the cells during VBR 0 (%s, %s, %s)' % (before, during, after))
        gaps, wide = [], []
        for snd in (0, 1):
            b = q.wait_log(r'\[vbrtest\] beam test, sound \$0*%d: \$(\w+) lines, \$(\w+) never read, the first \$(\w+), in \$(\w+) frames; off the picture at most \$(\w+) frames between two reads, line \$(\w+)' % snd, 60)
            how = 'with sound' if snd else 'without sound'
            check(b, 'Not run: vbrtest BEAM ' + how)
            lines, miss, first, frames, gap, at = (int(x, 16) for x in b.groups())
            gaps.append('%d %s' % (gap, how))
            check(lines in (312, 313), 'Not a PAL frame: %d lines read by vbrtest BEAM' % lines)
            check(not miss, 'Never read %s: %d of %d lines in %d frames of beam reads only, the first %d (cart/vecs.c beam_n)' % (how, miss, lines, frames, first))
            wide.append((gap, how, at))
        for gap, how, at in wide:
            check(gap <= 12, 'Not read for %d frames of beam reads only, %s: line %d (cart/vecs.c beam_n, cart/devices/audio.c macaudio_tick)' % (gap, how, at))
        check(q.wait_log(r'SetSwitch on', 60), 'Not reached: Workbench after vbrtest')
        time.sleep(3)
        no_bad(q)
        use = istack_use(q)
    return 'MOVEC rerouted, VBR read 0, trap on a page-0 stack taken, A-line word passed on, all %d lines read in %d frames, those off the picture at most %s frames apart' % (lines, frames, ' and '.join(gaps)) + (', interrupt stack deepest %d bytes' % use if use is not None else '')


WHDLOAD_LHA = os.environ.get('WHDLOAD_LHA', '/Volumes/osport/resources/soft/amigaos/m68k/WHDLoad/WHDLoad_20.1_usr.lha')
WHDOWNLOAD = os.environ.get('WHDOWNLOAD', '/Volumes/osport/resources/soft/amigaos/m68k/WHDownload')
WHD_GAMES = [('Turrican3', 'T/Turrican3_v1.5_2633.lha'), ('Zool2', 'Z/Zool2_v1.0_1111.lha'),
             ('Turrican2', 'T/Turrican2_v1.7_0029.lha')]
# Turrican 2 in play: its play screen's display window (DIWSTRT $2C91, DIWSTOP $04C1 from its in-play copper lists, the
# renderer's frame line), the title's being $2C81/$01C1; fire is Space on the joystick layer (cart/adb.c, Cmd-Ctrl-J)
WHD_PLAY = {'Turrican2': r'\[vecs\] frame \w+ cop \w+ cop2 \w+ moves \w+ bplcon0 \w+ diw 2c91/04c1/'}


# the splash window's colour per game: WHDLoad's blue ($5577AA with the Workbench palette), Turrican 2's slave a black
# and white dither (out/tests/whdload/Turrican2/wait.ppm: 5370 of 6500 sampled pixels black)
WHD_SPLASH = {'Turrican2': b'\x00\x00\x00'}


def whd_splash(img, g=None):
    """pixels of the splash window (its colour, WHD_SPLASH) in the middle of the screen"""
    w, h, px = img
    c = WHD_SPLASH.get(g, b'\x55\x77\xaa')
    return sum(1 for y in range(190, 290, 2) for x in range(190, 450, 2) if px[3 * (y * w + x):3 * (y * w + x) + 3] == c)


def whd_gone(img, g, splash):
    """the splash gone: none of its colour in the middle, or more than half the screen changed from the splash's"""
    return whd_splash(img, g) < 100 or Q.compare(img, splash) > 0.5


def whd_key(d, hdf, t):
    """Sensible World of Soccer 1.7's Slave has no key code of its own (WHDLoad 20.1 Docs/en/opt.html: with NoVBRMove the
    quit key is the Slave's work): its QuitKey, Del, enters WHDLoad's own handler (cart/vbr.c whd_keys) and quits"""
    g = 'SensibleWorldOfSoccer'
    gd = os.path.join(d, g)
    os.makedirs(gd, exist_ok=True)
    sh(['lha', 'xqw=' + t, os.path.join(WHDOWNLOAD, 'S/SensibleWorldOfSoccer_v1.7_0840.lha')])
    sh([XDF, hdf, 'write', os.path.join(t, g), 'Games/' + g])
    us = os.path.join(gd, 'User-Startup')
    with open(us, 'w') as f: f.write('cd SYS:Games/%s\nWHDLoad %s.Slave PRELOAD NoVBRMove SplashDelay=0\n' % (g, g))
    subprocess.run([XDF, hdf, 'delete', 's/User-Startup'], capture_output=True)
    sh([XDF, hdf, 'write', us, 's/User-Startup'])
    with Q.Qemu('whdload', gd, bench_args(hdf), bios=False, console='A') as q:
        check(q.wait_log(r'\[vecs\] VBR 0 virtual', 200), 'Not taken over: %s' % g)
        end, n = time.time() + 90, 0
        while time.time() < end and n <= 10:
            time.sleep(2)
            n = Q.colours(q.screendump(os.path.join(gd, 'game.ppm')))
        check(n > 10, 'Not shown: a picture of %s (%d colours)' % (g, n))
        at, back = len(q.log()), None
        for _ in range(3):                       # a key sent under a high host load can go missing (no ADB key event)
            q.sendkey('delete', 300)
            back = q.wait_log(r'SetSwitch on', 30, start=at)
            if back: break
        check(back, 'Not back on the Workbench screen after Del, the QuitKey of a Slave without key code: %s' % g)
        time.sleep(3)
        no_bad(q)
    return '%s: Del back through WHDLoad\'s handler' % g


def whd_reboot(d, hdf, g):
    """t_whdload's last step, from the Mac ROM (the free memory holds the ROM's pattern there, not zeros): game g in play
    saved into the file State 2 (Command-Control-Shift-2), the Mac started again with the same boot disk, the file loaded
    before play (Command-Control-2). Returns the detail text"""
    gd = os.path.join(d, g + '_file')
    os.makedirs(gd, exist_ok=True)
    us = os.path.join(gd, 'User-Startup')
    with open(us, 'w') as f: f.write('cd SYS:Games/%s\nWHDLoad %s.Slave PRELOAD NoVBRMove SplashDelay=0\n' % (g, g))
    subprocess.run([XDF, hdf, 'delete', 's/User-Startup'], capture_output=True)
    sh([XDF, hdf, 'write', us, 's/User-Startup'])
    img = boot_copy(gd)
    disks = scsi(0, img, snapshot=False) + scsi(1, hdf)

    def key(q, k, rx, what):
        for _ in range(3):                           # a key sent under a high host load can go missing (no ADB key event)
            at = len(q.log())
            q.sendkey(k)
            m = q.wait_log(r'\[sav\] (file|nothing|loaded)[^\n]*\n', 20, start=at)
            if m: break
        m = q.wait_log(rx, 5, start=at)
        check(m, 'Not %s: %s (%s)' % (what, g, ' / '.join(re.findall(r'\[sav\][^\n]*', q.log())) or 'no [sav] line'))
    with Q.Qemu('whdfile1', os.path.join(gd, '1'), disks) as q:
        check(q.wait_log(r'\[sav\] baseline: .*\n', 240), 'Not taken: the baseline from the Mac ROM (%s; %s)' % (g, ' / '.join(re.findall(r'\[sav\][^\n]*', q.log()))))
        time.sleep(5)
        at = len(q.log())
        q.sendkey('ctrl-meta_l-j')
        end, m = time.time() + 90, None
        while time.time() < end and not m:
            q.sendkey('spc', 400)
            m = q.wait_log(WHD_PLAY[g], 4, start=at)
        check(m, 'Not in play from the Mac ROM: %s' % g)
        time.sleep(3)
        cur, end = q.screendump(os.path.join(gd, 'play.ppm')), time.time() + 30
        while time.time() < end:                     # the level's opening wipe over, as in t_whdload
            time.sleep(1)
            old, cur = cur, q.screendump(os.path.join(gd, 'play.ppm'))
            if Q.compare(cur, old, 0) < 0.01: break
        key(q, 'ctrl-meta_l-shift-2', r'\[sav\] file 2 saved\n', 'saved into the file')
        kept = q.screendump(os.path.join(gd, 'saved.ppm'))
        check(Q.colours(kept) > 16, 'Not the play screen at the save into the file: %s (%d colours)' % (g, Q.colours(kept)))
        no_bad(q)
    with Q.Qemu('whdfile2', os.path.join(gd, '2'), disks) as q:
        check(q.wait_log(r'\[sav\] baseline: .*\n', 240), 'Not taken: the baseline after the reboot (%s)' % g)
        time.sleep(5)
        away = Q.compare(q.screendump(os.path.join(gd, 'before.ppm')), kept, 0)
        check(away > 0.1, 'Not another screen before the load from the file: %s (%.1f %%)' % (g, 100 * away))
        key(q, 'ctrl-meta_l-2', r'\[sav\] loaded \d+: ', 'loaded from the file after the reboot')
        time.sleep(1)
        now = q.screendump(os.path.join(gd, 'loaded.ppm'))
        off = Q.compare(now, kept, 0)
        check(off < 0.02, "Not the saved screen after the reboot: %s (%.1f %% of the pixels)" % (g, 100 * off))
        at, back = len(q.log()), None
        for _ in range(3):
            q.sendkey('f10', 300)
            back = q.wait_log(r'SetSwitch on', 30, start=at)
            if back: break
        check(back, 'Not back on the Workbench screen after the load from the file: %s' % g)
        time.sleep(3)
        no_bad(q)
    os.remove(img)
    return '%s from the Mac ROM saved in play into a file, loaded after a reboot (%.2f %% of the pixels off), F10 back' % (g, 100 * off)


def t_whdload(args, d):
    """WHDLoad 20.1 with its requesters (no NoReq) from S:User-Startup, before LoadWB, for Turrican 3 and Zool 2 (WHDownload
    packages): its splash window opens the Workbench screen; SplashDelay=-1 keeps it open until answered. The screen
    with the splash = tests/ref/whdload_<game>.ppm.gz, the title bar included (rtg.library re-placed the screen's
    bitmap at its first display and filled it from a RAM copy it had never written: the title bar was old memory,
    p96/card.c width_fit); Return answers it; the takeover (VBR 0 virtual) and the chip set display follow; Turrican 2
    then runs into play: the joystick layer on, fire until its play screen shows (WHD_PLAY; it had stayed on a black
    screen: its first list's MOVE COP1LC was read as the CPU's, cart/vecs.c ci_cw), a save state there (Command-Control-S,
    cart/sav.c: its baseline at the takeover, "[sav] saved 1"); F10 ends it and WHDLoad starts it a second time (its
    vector writes on an open page 0 were not seen, so the tick went to WHDLoad: chip.c low_back): the first run's state
    is there, Command-Control-L loads it and the screen is the one at the save, TIME and the sky's flicker aside; F10
    quits and the Workbench screen comes back; no [alert]/[exc] (the system's pointers of the first run, loaded with
    the pages they share with the program's data, crashed the second one's end: sav.c sv_each); then whd_reboot"""
    t = os.path.join(d, 'x')
    os.makedirs(t, exist_ok=True)
    sh(['lha', 'xqw=' + t, WHDLOAD_LHA, 'WHDLoad/C/WHDLoad', 'WHDLoad/S/WHDLoad.prefs'])
    whd = os.path.join(t, 'WHDLoad', 'C', 'WHDLoad')
    pin = [s for p, s, _ in PIN.VOLUME if p == 'C/WHDLoad'][0]
    check(PIN.sha256(whd) == pin, 'Not the pinned WHDLoad: %s' % whd)
    hdf = prep_hdf(args, d, [(whd, 'c/WHDLoad'), (os.path.join(t, 'WHDLoad', 'S', 'WHDLoad.prefs'), 's/WHDLoad.prefs')])
    sh([XDF, hdf, 'makedir', 'Games'])
    for g, arc in WHD_GAMES:
        sh(['lha', 'xqw=' + t, os.path.join(WHDOWNLOAD, arc)])
        sh([XDF, hdf, 'write', os.path.join(t, g), 'Games/' + g])
    sh(PY + [os.path.join(BOOT, 'amiga', 'whdload.py'), hdf])
    res = []
    for g, _ in WHD_GAMES:
        gd = os.path.join(d, g)
        os.makedirs(gd, exist_ok=True)
        us = os.path.join(gd, 'User-Startup')
        with open(us, 'w') as f:
            f.write('cd SYS:Games/%s\nWHDLoad %s.Slave PRELOAD NoVBRMove SplashDelay=-1\n' % (g, g))
            if g in WHD_PLAY: f.write('WHDLoad %s.Slave PRELOAD NoVBRMove SplashDelay=0\n' % g)      # the fresh run
        subprocess.run([XDF, hdf, 'delete', 's/User-Startup'], capture_output=True)   # none on the test volume
        sh([XDF, hdf, 'write', us, 's/User-Startup'])
        with Q.Qemu('whdload', gd, bench_args(hdf), bios=False, console='A') as q:
            end, n = time.time() + 150, 0
            while time.time() < end and q.alive():
                time.sleep(2)
                n = whd_splash(q.screendump(os.path.join(gd, 'wait.ppm')), g)
                if n > 1000: break
            check(n > 1000, 'Not shown: the splash window of %s (%d of its pixels)' % (g, n))
            time.sleep(2)
            scr = screen_check(args, q, gd, 'whdload_' + g.lower(), top=0)
            splash = Q.read_ppm(os.path.join(gd, 'whdload_' + g.lower() + '.ppm'))
            at = len(q.log())
            q.sendkey('ret')
            check(q.wait_log(r'\[vecs\] VBR 0 virtual', 60, start=at), 'Not taken over after Return: %s' % g)
            check(q.wait_log(r'SetSwitch off', 5, start=at), 'Not switched to the chip set display: %s' % g)
            end = time.time() + 40
            while time.time() < end:                 # the game's first picture (a black screen until then)
                time.sleep(2)
                img = q.screendump(os.path.join(gd, 'game.ppm'))
                if whd_gone(img, g, splash) and Q.colours(img) > 4: break
            check(whd_gone(img, g, splash) and Q.colours(img) > 4, 'Not the game\'s picture after the takeover: %s (%d colours)' % (g, Q.colours(img)))
            play = ''
            if g in WHD_PLAY:
                at = len(q.log())
                q.sendkey('ctrl-meta_l-j')
                check(q.wait_log(r'\[vecs\] joystick layer on', 10, start=at), 'Not switched on: the joystick layer (%s)' % g)
                end, m = time.time() + 90, None
                while time.time() < end and not m:      # intro logo, then the title: fire on each
                    q.sendkey('spc', 400)
                    m = q.wait_log(WHD_PLAY[g], 4, start=at)
                check(m, 'Not in play: %s (no frame with its play screen\'s display window after fire)' % g)
                time.sleep(3)
                img, end = q.screendump(os.path.join(gd, 'play.ppm')), time.time() + 30
                while time.time() < end:               # the level's opening wipe over: 1 s apart the same screen (a loaded host: later)
                    time.sleep(1)
                    old, img = img, q.screendump(os.path.join(gd, 'play.ppm'))
                    if Q.compare(img, old, 0) < 0.01: break
                check(Q.colours(img) > 16, 'Not the play screen: %s (%d colours)' % (g, Q.colours(img)))
                at = len(q.log())
                q.sendkey('ctrl-meta_l-s')                 # a save state in play (cart/sav.c)
                sv = q.wait_log(r'\[sav\] saved 1: (\d+) pages, (\d+) bytes', 20, start=at)
                check(sv, 'Not saved: the save key in play (%s)' % g)
                kept = q.screendump(os.path.join(gd, 'saved.ppm'))
                at, b2 = len(q.log()), None
                for _ in range(3):
                    q.sendkey('f10', 300)
                    b2 = q.wait_log(r"\[sav\] baseline: .*\n", 20, start=at)
                    if b2: break
                check(b2, 'Not started again after F10: %s' % g)
                check("with the last run's state" in b2.group(0), "Not there: the first run's state in the second (%s)" % b2.group(0).strip())
                time.sleep(3)
                away = Q.compare(q.screendump(os.path.join(gd, 'run2.ppm')), kept, 0)
                check(away > 0.1, 'Not another screen before the load: the second run of %s (%.1f %%)' % (g, 100 * away))
                at = len(q.log())
                q.sendkey('ctrl-meta_l-l')
                check(q.wait_log(r'\[sav\] loaded 1: ', 20, start=at), 'Not loaded: the load key in the second run (%s)' % g)
                time.sleep(1)
                off = Q.compare(q.screendump(os.path.join(gd, 'loaded.ppm')), kept, 0)
                check(off < 0.02, "Not the first run's screen after the load: %s (%.1f %% of the pixels)" % (g, 100 * off))
                play = ', in play (%d colours), saved (%s pages), loaded in a second run (%.2f %% of the pixels off)' % (Q.colours(img), sv.group(1), 100 * off)
            at, back = len(q.log()), None
            for _ in range(3):                       # a key sent under a high host load can go missing (no ADB key event)
                q.sendkey('f10', 300)
                back = q.wait_log(r'SetSwitch on' if g in WHD_PLAY else r'SetSwitch on, restored bm', 30, start=at)
                if back: break
            check(back, 'Not back on the Workbench screen after F10: %s' % g)
            time.sleep(3)
            no_bad(q)
        res.append('%s splash %s, game after Return%s, F10 back' % (g, scr, play))
    res += [whd_reboot(d, hdf, g) for g in WHD_PLAY]
    res.append(whd_key(d, hdf, t))
    os.remove(hdf)
    return '; '.join(res)

# qemu -icount of test whdload_wbs: shift 5 (32 ns an instruction), at which the takeover stalled (vecs.c beam_rd)
WBS_ICOUNT = os.environ.get('WBS_ICOUNT', 'shift=5,align=off,sleep=off')
WBS_RUNS = 6


def t_whdload_wbs(args, d):
    """WHDLoad 20.1 and Zool 2 started from SYS:WBStartup (the game's drawer's files there; its icon with the tool type
    NoWriteInfo, so that WHDLoad writes no icon back: an icon written while Workbench waits for a WBStartup program
    makes Workbench 3.1 raise Alert 31000001), WBS_RUNS runs under qemu -icount WBS_ICOUNT:
    each reaches the game's display after "VBR 0 virtual" (its level 3 handler taken, more than 4 colours on the
    screen) and F10 brings the Workbench screen back ("SetSwitch on, restored bm"); no [alert]/[exc]. At shift 5
    the takeover stalled: WHDLoad polled the beam with INTENA 0 ($9EF264-$9EF278: V8 set, V8 clear, a line byte not 0)
    and the renderer, at 96 % of each frame from line 41 to line 29 of the next, left it lines 29-40 only (cart/vecs.c
    beam_rd)"""
    t = os.path.join(d, 'x')
    os.makedirs(t, exist_ok=True)
    sh(['lha', 'xqw=' + t, WHDLOAD_LHA, 'WHDLoad/C/WHDLoad', 'WHDLoad/S/WHDLoad.prefs'])
    sh(['lha', 'xqw=' + t, os.path.join(WHDOWNLOAD, 'Z/Zool2_v1.0_1111.lha')])
    whd = os.path.join(t, 'WHDLoad', 'C', 'WHDLoad')
    pin = [s for p, s, _ in PIN.VOLUME if p == 'C/WHDLoad'][0]
    check(PIN.sha256(whd) == pin, 'Not the pinned WHDLoad: %s' % whd)
    files = [(whd, 'c/WHDLoad'), (os.path.join(t, 'WHDLoad', 'S', 'WHDLoad.prefs'), 's/WHDLoad.prefs')]
    for f in ('Zool2.info', 'Zool2.Slave', 'Disk.1', 'Disk.2', 'Zool2.highs'):
        files.append((os.path.join(t, 'Zool2', f), 'WBStartup/' + f))
    hdf = prep_hdf(args, d, files)
    wl = os.path.join(BOOT, 'amiga', 'whdload.py')
    sh(PY + [wl, hdf])
    spec = importlib.util.spec_from_file_location('whdload', wl)
    whdload = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(whdload)
    ns = vars(whdload)                            # its icon functions
    ic = os.path.join(d, 'Zool2.info')
    sh([XDF, hdf, 'read', 'WBStartup/Zool2.info', ic])
    with open(ic, 'rb') as f: data = f.read()
    info = ns['parse_icon'](data)
    check(info, 'Not an icon: WBStartup/Zool2.info')
    with open(ic, 'wb') as f: f.write(ns['with_types'](data, info, ['NoWriteInfo'] + info['types']))
    sh([XDF, hdf, 'delete', 'WBStartup/Zool2.info'])
    sh([XDF, hdf, 'write', ic, 'WBStartup/Zool2.info'])
    with open(ic, 'rb') as f: check('NoWriteInfo' in ns['parse_icon'](f.read())['types'], 'Not set: the tool type NoWriteInfo')
    took = []
    for k in range(WBS_RUNS):
        rd = os.path.join(d, 'run%d' % (k + 1))
        os.makedirs(rd, exist_ok=True)
        with Q.Qemu('whdload_wbs', rd, bench_args(hdf) + ['-icount', WBS_ICOUNT], bios=False, console='A') as q:
            check(q.wait_log(r'\[vecs\] VBR 0 virtual', 300), 'Not taken over: run %d (no "VBR 0 virtual")' % (k + 1))
            t0, img, game = time.time(), None, None
            while time.time() < t0 + 90:          # the game's display (a black screen and WHDLoad's own list before)
                time.sleep(2)
                game = q.wait_log(r"\[vecs\] level 3 interrupts to a program's handler", 0)
                img = q.screendump(os.path.join(rd, 'game.ppm'))
                if game and Q.colours(img) > 4: break
            if not (game and Q.colours(img) > 4):
                regs = q.mon.cmd('info registers')
                pc = re.search(r'PC = (\w+)\s+SR = (\w+)', regs)
                hb = re.findall(r'\[hb\][^\n]* pc (\w+) ipl (\d)', q.log())
                check(False, 'Not the game\'s display after the takeover: run %d (%s level 3 handler, %d colours; CPU at $%s SR $%s; '
                      'last heartbeats at %s)' % (k + 1, 'its' if game else 'no', Q.colours(img), pc.group(1) if pc else '?',
                                                  pc.group(2) if pc else '?', ', '.join('$%s IPL %s' % h for h in hb[-4:])))
            took.append(time.time() - t0)
            at, back = len(q.log()), None
            for _ in range(3):                       # a key sent under a high host load can go missing (no ADB key event)
                q.sendkey('f10', 300)
                back = q.wait_log(r'SetSwitch on, restored bm', 30, start=at)
                if back: break
            check(back, 'Not back on the Workbench screen after F10: run %d' % (k + 1))
            time.sleep(3)
            no_bad(q)
    os.remove(hdf)
    return '%d runs at -icount %s: the game\'s display %.0f-%.0f s after the takeover, F10 back' % (WBS_RUNS, WBS_ICOUNT, min(took), max(took))


SV_REGS = [0x5A5A0000 + i for i in range(8)] + [0xA5A50000 + i for i in range(7)]   # bench/vbrtest swait's D0-D7, A0-A6
# cells that change with time alone while vbrtest waits (docs/cartridge.md "Save states"): VPOSR, VHPOSR, INTREQR, and
# CLXDAT (a frame's collisions, whole only once a program or a save asks: cart/sprite.c "Collisions on demand"); the CIAs'
# timer counters (registers 4-7), TODs (8-10) and ICR (13)
SV_CUSTOM_LIVE = (0x004, 0x006, 0x00E, 0x01E)
SV_CIA_LIVE = (4, 5, 6, 7, 8, 9, 10, 13)


def ext96(b):
    """the 68881/68040 extended format in memory (sign and exponent, 16 zero bits, 64-bit mantissa) as a float"""
    se, m = struct.unpack('>H2xQ', b)
    return 0.0 if not m else (-1 if se & 0x8000 else 1) * m / float(1 << 63) * 2.0 ** ((se & 0x7FFF) - 0x3FFF)


def sv_state(q, d, ba, sa, what, nth=1):
    """qemu stopped: the baseline at ba, the RAM slot at sa and every baseline page dumped (docs/cartridge.md "Save
    states"): the headers right, each baseline page as the dump has it (the slot's page where it holds one, else the
    baseline's; the stack page from the saved A7 up), the custom and CIA cells and the parts that do not change with
    time alone equal to the slot's. what: the moment, for the messages. Returns the slot: CPU longs, FPU part, page
    table, its header's fields. nth: the slot's count of saves (None: any)"""
    n = [0]

    def dump(a, size):
        n[0] += 1
        p = os.path.join(d, 'dump%d.bin' % n[0])
        r = q.mon.cmd('memsave 0x%x %d "%s"' % (a, size, p))
        check(os.path.exists(p) and os.path.getsize(p) == size, 'Not dumped: %d bytes at $%08X (%s)' % (size, a, r.strip()))
        with open(p, 'rb') as f: data = f.read()
        os.unlink(p)
        return data
    q.mon.cmd('stop')
    regs = q.mon.cmd('info registers')
    hb = dump(ba, 64)
    check(hb[:4] == b'AOSB', 'Not a baseline at $%08X: %r' % (ba, hb[:4]))
    _, ver, size, nruns, npages, moff, doff, xlo, xn, xb, zoff, ncopied, bkey = struct.unpack('>4s12I', hb[:52])
    base = dump(ba, size)
    runs = [struct.unpack('>II', base[64 + 8 * i:72 + 8 * i]) for i in range(nruns)]
    check(sum(r[1] for r in runs) == npages, "Not right: the baseline's runs hold %d pages, its header says %d" % (sum(r[1] for r in runs), npages))
    zbits = lambda i: struct.unpack('>I', base[zoff + 4 * (i >> 5):zoff + 4 * (i >> 5) + 4])[0] >> (i & 31) & 1
    check(sum(1 - zbits(i) for i in range(npages)) == ncopied, "Not right: the baseline's pages not zero against its header's %d copied" % ncopied)
    hs = dump(sa, 64)
    check(hs[:4] == b'AOSS', 'Not a slot at $%08X: %r' % (sa, hs[:4]))
    _, ver, size, saves, ticks, frames, poff, nparts, toff, npg, soff, cap, skey = struct.unpack('>4s12I', hs[:52])
    check(nth in (None, saves) and npg <= cap, "Not right: the slot's header (saves %d, pages %d of %d)" % (saves, npg, cap))
    check(skey == bkey, "Not the baseline's: the slot's key ($%08X, $%08X)" % (skey, bkey))
    slot = dump(sa, size)
    parts, o = {}, poff
    for i in range(nparts):
        pid, fl, nb, at = struct.unpack('>BBHI', slot[o:o + 8])
        parts[pid] = (fl, at, slot[o + 8:o + 8 + nb])
        o += 8 + ((nb + 3) & ~3)
    table = list(struct.unpack('>%dI' % npg, slot[toff:toff + 4 * npg]))
    spage = {a: slot[soff + 4096 * i:soff + 4096 * (i + 1)] for i, a in enumerate(table)}
    cpu = struct.unpack('>25I', parts[1][2])
    a7 = cpu[15]
    # every baseline page against the dump, less the bytes of the cartridge's own exec memory (sav.c own: lo, hi pairs)
    syms = dict((f[2], int(f[0], 16)) for f in (l.split() for l in sh(['m68k-elf-nm', os.path.join(OUT, 'cart.elf')]).splitlines()) if len(f) == 3)
    own = [struct.unpack('>II', dump(syms['own'] + 8 * i, 8)) for i in range(dump(syms['own_n'], 1)[0])]
    bad, k, c, inbase = [], 0, 0, set()
    for lo, cnt in runs:
        mem = dump(lo, cnt * 4096)
        for i in range(cnt):
            a = lo + 4096 * i
            inbase.add(a)
            if zbits(k + i): bp = bytes(4096)
            else: bp, c = base[doff + 4096 * c:doff + 4096 * (c + 1)], c + 1
            want = spage.get(a, bp)
            got = mem[4096 * i:4096 * (i + 1)]
            f = a7 - a if 0 <= a7 - a < 4096 else 0
            for ol, oh in own:
                if ol < a + 4096 and oh > a:
                    x, y = max(ol - a, 0), min(oh - a, 4096)
                    want, got = [v[:x] + bytes(y - x) + v[y:] for v in (want, got)]
            if want[f:] != got[f:]: bad.append(a + next(x for x in range(f, 4096) if want[x] != got[x]))
        k += cnt
    # the parts that do not change with time alone, and the cells
    pbad = [p for p, (fl, at, data) in sorted(parts.items()) if p >= 0x20 and not fl & 1 and at and dump(at, len(data)) != data]
    # CIA-B timer A (part $32: run, pad, last, latch): stopped, so nothing in it moves
    if dump(parts[0x32][1], 6) != parts[0x32][2]: pbad.append(0x32)
    fl, at, cus = parts[0x10]
    now = dump(at, 512)
    cbad = ['$%03X' % o for o in range(0, 512, 2) if o not in SV_CUSTOM_LIVE and cus[o:o + 2] != now[o:o + 2]]
    for pid in (0x11, 0x12):
        fl, at, cia = parts[pid]
        cbad += ['%s %d' % ('CIA-A' if pid == 0x11 else 'CIA-B', r) for r in range(16) if r not in SV_CIA_LIVE and dump(at + 256 * r, 1)[0] != cia[r]]
    q.mon.cmd('cont')
    check(set(table) <= inbase, 'Not baseline pages: %s in the slot' % ' '.join('$%08X' % a for a in sorted(set(table) - inbase)))
    check(not bad, 'Not as the dump %s: %d of %d baseline pages (first bytes %s)' % (what, len(bad), npages, ' '.join('$%08X' % a for a in bad[:12])))
    check(not pbad, "Not as the cartridge's at the dump %s: parts %s" % (what, ' '.join('$%02X' % p for p in pbad)))
    check(not cbad, 'Not as the cells at the dump %s: %s' % (what, ', '.join(cbad)))
    pc = re.search(r'PC = ([0-9a-fA-F]{8})', regs)
    return cpu, parts[2][2], table, (npages, nruns, ncopied, npg, size, cap, pc.group(1) if pc else '?')


SV_BASE_RX = r'\[sav\] baseline: (\d+) pages in (\d+) runs, (\d+) copied, at \$(\w+), slot \$(\w+) for (\d+) pages(, with the last run\'s state)?\n'
SV_WAIT_RX = r'\[vbrtest\] save test: fast \$(\w+)-\$(\w+), chip \$(\w+)-\$(\w+), loop \$(\w+)-\$(\w+)'


def t_savestate(args, d):
    """bench/vbrtest SAVE as C:WHDLoad (as vbr0), twice one after the other: the save states (cart/sav.c;
    docs/cartridge.md "Save states"). Save: at the takeover the baseline; vbrtest writes 12 KB of fast RAM and a chip
    RAM page it allocated before it, shows its first picture and waits with known registers; the save key
    (Command-Control-S) saves into the RAM slot; sv_state; the slot's CPU and FPU registers are vbrtest's, its PC in the
    wait loop, vbrtest's pages among the slot's. Load: the button, vbrtest's second picture (other memory, copper list,
    window, colours, sprite, sound, timer latch), the load key (Command-Control-L): the screen equal to the one at the
    save in every pixel, sv_state again, and vbrtest waits in its first loop: the button gives the second picture
    again, equal to the first time's. A fresh run: the button ends vbrtest, the state stays, WHDLoad starts again with
    the same memory, the second picture, the load key: the screen of the first run's save, sv_state, and vbrtest goes on
    to its end and to Workbench. File slots (sv_files): on a boot disk whose State 1 is 64 KB long, State 3 in two extents
    and State 4 missing, saves into those and a load from the empty State 2 refused, a save into State 2 and the load
    from it; of the whole disk only State 2's blocks changed; a second start of the Mac: a damaged file and one of another
    key refused, State 2 loaded (the first start's screen, sv_state), vbrtest goes on to its end, the disk unchanged"""
    hdf = prep_hdf(args, d, [(os.path.join(OUT, 'vbrtest'), 'c/WHDLoad')], ['WHDLoad SAVE', 'WHDLoad SAVE'])
    with Q.Qemu('savestate', d, bench_args(hdf), bios=False, console='A') as q:
        def shot(name, want=None, what=''):
            """the screen; want: looked at until it is that one in every pixel, 15 s at most"""
            end = time.time() + 15
            while True:
                img = q.screendump(os.path.join(d, name + '.ppm'))
                if want is None: return img
                diff = Q.compare(img, want, 0)
                if not diff: return img
                check(time.time() < end, 'Not the same screen: %s (%.2f %% of the pixels, %s.ppm)' % (what, 100 * diff, name))
                time.sleep(0.5)

        def button(rx, what):
            at = len(q.log())
            q.mouse_button(1); time.sleep(0.5); q.mouse_button(0)
            check(q.wait_log(rx, 30, start=at), 'Not reached: %s after the button' % what)
            time.sleep(1)

        def load(what):
            at, t0 = len(q.log()), time.time()
            q.sendkey('ctrl-meta_l-l')
            m = q.wait_log(r'\[sav\] loaded 1: (\d+) pages, PC \$(\w+)', 30, start=at)
            check(m, 'Not loaded: the load key %s' % what)
            check(loop[0] <= int(m.group(2), 16) < loop[1], "Not in vbrtest's wait loop: PC $%s loaded %s" % (m.group(2), what))
            return int(m.group(1)), time.time() - t0
        second = r'\[vbrtest\] save test: the second picture'
        b = q.wait_log(SV_BASE_RX, 150)
        check(b, "Not taken: the save states' baseline at the takeover")
        w = q.wait_log(SV_WAIT_RX, 60)
        check(w, 'Not reached: vbrtest waiting in its save test')
        fast, chip, loop = [(int(w.group(i), 16), int(w.group(i + 1), 16)) for i in (1, 3, 5)]
        ba, sa = int(b.group(4), 16), int(b.group(5), 16)
        time.sleep(1.5)
        first = shot('first')
        check(Q.colours(first) >= 6, "Not vbrtest's first picture: %d colours (first.ppm)" % Q.colours(first))
        t0 = time.time()
        q.sendkey('ctrl-meta_l-s')
        s = q.wait_log(r'\[sav\] saved 1: (\d+) pages, (\d+) bytes, PC \$(\w+)', 30)
        check(s, 'Not saved: the save key while vbrtest waits')
        took = time.time() - t0
        cpu, fpu, table, fig = sv_state(q, d, ba, sa, 'after the save')
        shot('saved', first, 'after the save')
        check(list(cpu[:15]) == SV_REGS, "Not vbrtest's: D0-D7/A0-A6 in the slot: %s" % ' '.join('%08X' % v for v in cpu[:15]))
        check((cpu[16] >> 16) & 0xFF00 == 0x2000, 'Not supervisor mode at IPL 0: SR $%04X in the slot' % (cpu[16] >> 16))
        check(loop[0] <= cpu[17] < loop[1], "Not in vbrtest's wait loop ($%08X-$%08X): PC $%08X in the slot" % (loop[0], loop[1], cpu[17]))
        check(fpu[108] != 0, 'Not saved: the FPU registers (FSAVE gave a null frame)')
        fp = [ext96(fpu[12 + 12 * i:24 + 12 * i]) for i in range(8)]
        check(fp == [257.0 + i for i in range(8)], "Not vbrtest's: FP0-FP7 in the slot: %s" % fp)
        mine = {a for lo, hi in (fast, chip) for a in range(lo & ~0xFFF, hi, 4096)}
        check(mine <= set(table), 'Not in the slot: pages vbrtest wrote after the takeover: %s' % ' '.join('$%08X' % a for a in sorted(mine - set(table))))
        # the program goes on, then the state comes back
        button(second, "vbrtest's second picture")
        pic2 = shot('second')
        differ = Q.compare(pic2, first, 0)
        check(differ > 0.2, "Not another picture: vbrtest's second one (%.1f %% of the pixels differ)" % (100 * differ))
        back, ltook = load('in the second picture')
        shot('loaded', first, 'after the load')
        sv_state(q, d, ba, sa, 'after the load')
        button(second, "vbrtest's second picture again")
        shot('second2', pic2, 'the second picture after the load')
        # a fresh run of the program
        at = len(q.log())
        button(r'\[vbrtest\] save test: the second button', "the end of vbrtest's save test")
        check(q.wait_log(r'\[sav\] the state stays for the next start: (\d+) bytes', 30, start=at), 'Not kept: the state at the end of the run')
        b2 = q.wait_log(SV_BASE_RX, 60, start=at)
        check(b2, 'Not taken: the baseline of the second run')
        check(b2.group(7), "Not there: the first run's state at the second run's takeover")
        w2 = q.wait_log(SV_WAIT_RX, 60, start=at)
        check(w2, 'Not reached: vbrtest waiting in its second run')
        check(w2.groups() == w.groups(), "Not at the same place: the second run's memory (%s, %s)" % (w2.group(0), w.group(0)))
        time.sleep(1)
        button(second, "vbrtest's second picture in the second run")
        shot('run2', pic2, 'the second picture in the second run')
        back2, _ = load('in the second run')
        shot('loaded2', first, "the first run's state loaded in the second run")
        sv_state(q, d, int(b2.group(4), 16), int(b2.group(5), 16), 'after the load in the second run')
        button(second, "vbrtest's second picture after the load in the second run")
        shot('second3', pic2, 'the second picture after the load in the second run')
        at = len(q.log())
        button(r'\[vbrtest\] save test: the second button', "the end of vbrtest's save test in the second run")
        m = q.wait_log(r'\[vbrtest\] VBR read 0: (\w), trap on a page-0 stack: (\w), MOVEC rerouted: (\w), A-line word to the handler at \$28: (\w)', 60, start=at)
        check(m and m.groups() == ('y',) * 4, 'Not right: vbrtest after the save test (%s)' % (str(m.groups()) if m else 'no result',))
        check(q.wait_log(r'SetSwitch on', 60, start=at), 'Not reached: Workbench after vbrtest')
        time.sleep(3)
        no_bad(q)
    files = sv_files(args, d, hdf, first, pic2)
    return ('baseline %d pages in %d runs (%d copied, the rest zero), slot %d pages (%d bytes) of %d, saved %.1f s after the key; '
            % (fig[0], fig[1], fig[2], fig[3], fig[4], fig[5], took) +
            'registers, FP0-FP7 and the baseline pages as the dump; loaded (%d pages, %.1f s after the key): the screen of the save, '
            'memory and cells as saved, the program goes on; in a fresh run (%d pages) the same; qemu at the dump: PC $%s; %s' % (back, ltook, back2, fig[6], files))


def sv_files(args, d, hdf, first, pic2):
    """t_savestate's file phase, on the Mac ROM path with a boot disk of its own that the runs write to (docs/cartridge.md
    "Save states", file slots). Returns the detail text"""
    sys.path.insert(0, BOOT)
    import mkimage as MK
    img = boot_copy(d)
    first_blk, nblk = apm_partition(img, b'Apple_HFS')

    def vol():
        with open(img, 'rb') as f:
            f.seek(first_blk * 512); return bytearray(f.read(nblk * 512))

    def put(off, data):
        with open(img, 'r+b') as f:
            f.seek(first_blk * 512 + off); f.write(data)

    def disk():
        with open(img, 'rb') as f: return f.read()
    v = vol()
    ext = {n: MK.hfs_extent(v, 'State %d' % n) for n in (1, 2, 3, 4)}
    rec = {n: MK.hfs_record(v, 'State %d' % n) for n in (1, 2, 3, 4)}
    # State 1 64 KB long, State 3 in two extents (the same blocks), State 4 under another name
    put(rec[1] + 26, struct.pack('>I', 65536))
    st, cnt = struct.unpack_from('>HH', v, rec[3] + 74)
    put(rec[3] + 74, struct.pack('>4H', st, cnt // 2, st + cnt // 2, cnt - cnt // 2))
    name4 = v.rindex(b'State 4', 0, rec[4])
    check(rec[4] - name4 <= 8, 'Not next to its record: the name State 4 in the catalog')
    put(name4, b'State 9')
    before = disk()

    def run(tag, body):
        with Q.Qemu('savefile' + tag, d, scsi(0, img, snapshot=False) + scsi(1, hdf)) as q:
            b = q.wait_log(SV_BASE_RX, 240)
            check(b, "Not taken: the save states' baseline at the takeover (file phase, start %s)" % tag)
            check(q.wait_log(SV_WAIT_RX, 60), 'Not reached: vbrtest waiting in its save test (file phase, start %s)' % tag)
            time.sleep(1.5)
            body(q, int(b.group(4), 16), int(b.group(5), 16))
            no_bad(q)

    def key(q, k, rx, what):
        at, t0 = len(q.log()), time.time()
        q.sendkey(k)
        m = q.wait_log(rx, 60, start=at)
        check(m, 'Not printed: "%s" (%s; %s)' % (rx, what, ' / '.join(re.findall(r'\[sav\][^\n]*', q.log()[at:])) or 'no [sav] line'))
        return time.time() - t0

    def screen(q, name, want, what):
        end = time.time() + 15
        while True:
            diff = Q.compare(q.screendump(os.path.join(d, name + '.ppm')), want, 0)
            if not diff: return
            check(time.time() < end, 'Not the same screen: %s (%.2f %% of the pixels, %s.ppm)' % (what, 100 * diff, name))
            time.sleep(0.5)

    def button(q, rx, what):
        at = len(q.log())
        q.mouse_button(1); time.sleep(0.5); q.mouse_button(0)
        check(q.wait_log(rx, 30, start=at), 'Not reached: %s after the button' % what)
        time.sleep(1)
    second = r'\[vbrtest\] save test: the second picture'
    took = {}

    def start1(q, ba, sa):
        screen(q, 'file_first', first, "vbrtest's first picture on the Mac ROM path")
        key(q, 'ctrl-meta_l-2', r'\[sav\] file 2 not loaded: it is empty\n', 'the load from an empty file')
        none = 'no such file in one piece, or the disk is in use'
        for k, why, what in ((1, 'too large', 'a file of 64 KB'), (3, none, 'a file in two extents'), (4, none, 'no such file')):
            key(q, 'ctrl-meta_l-shift-%d' % k, r'\[sav\] file %d not saved: %s\n' % (k, why), what)
        took['save'] = key(q, 'ctrl-meta_l-shift-2', r'\[sav\] file 2 saved\n', 'the save into the file')
        took['bytes'] = int(re.findall(r'\[sav\] saved \d+: \d+ pages, (\d+) bytes', q.log())[-1])
        screen(q, 'file_saved', first, 'after the save into the file')
        button(q, second, "vbrtest's second picture")
        screen(q, 'file_second', pic2, 'the second picture before the load from the file')
        key(q, 'ctrl-meta_l-2', r'\[sav\] loaded \d+: ', 'the load from the file')
        screen(q, 'file_loaded', first, 'after the load from the file')
        sv_state(q, d, ba, sa, 'after the load from the file', None)
    run('1', start1)
    after = disk()
    lba, n = first_blk + ext[2][0], ext[2][1]
    f2 = after[lba * 512:(lba + n) * 512]
    size = struct.unpack_from('>I', f2, 8)[0]
    used = (size + 511) // 512
    changed = [i for i in range(len(after) // 512) if after[i * 512:i * 512 + 512] != before[i * 512:i * 512 + 512]]
    out = [i for i in changed if not lba <= i < lba + used]
    check(len(after) == len(before) and not out, "Not only State 2's blocks (%d-%d) written: block %s" % (lba, lba + used - 1, ' '.join(str(i) for i in out[:12])))
    check(f2[:4] == b'AOSS' and 0 < used <= n and not sum(struct.unpack_from('>%dI' % (size // 4), f2)) & 0xFFFFFFFF,
          'Not a whole state in State 2: %s, %d bytes' % (f2[:4], size))
    # the next start: the catalog as built; State 1 the state with one bit other, State 3 the state of another key
    for n in (1, 3, 4): put(name4 if n == 4 else rec[n], v[name4:name4 + 7] if n == 4 else v[rec[n]:rec[n] + 102])
    bad = bytearray(f2); bad[size // 2 & ~3] ^= 1
    put(ext[1][0] * 512, bad)
    key0, sum0 = struct.unpack_from('>II', f2, 48)
    other = bytearray(f2); struct.pack_into('>II', other, 48, key0 ^ 1, (sum0 + key0 - (key0 ^ 1)) & 0xFFFFFFFF)
    put(ext[3][0] * 512, other)
    before = disk()

    def start2(q, ba, sa):
        button(q, second, "vbrtest's second picture after the reboot")
        screen(q, 'file_second2', pic2, 'the second picture after the reboot')
        key(q, 'ctrl-meta_l-3', r'\[sav\] file 3 not loaded: of another program, memory or version\n', "another program's state")
        key(q, 'ctrl-meta_l-1', r'\[sav\] file 1 not loaded: read error\n', 'a state whose sum is wrong')
        key(q, 'ctrl-meta_l-l', r'\[sav\] nothing loaded: no state saved\n', 'the RAM slot after it')
        screen(q, 'file_still', pic2, 'the second picture after the refused loads')
        took['load'] = key(q, 'ctrl-meta_l-2', r'\[sav\] loaded \d+: ', 'the load from the file after the reboot')
        screen(q, 'file_reboot', first, "the first start's state loaded after the reboot")
        sv_state(q, d, ba, sa, 'after the load from the file after the reboot', None)
        button(q, second, "vbrtest's second picture after the load after the reboot")
        screen(q, 'file_second3', pic2, 'the second picture after the load after the reboot')
        button(q, r'\[vbrtest\] save test: the second button', "the end of vbrtest's save test after the reboot")
        check(q.wait_log(r'\[vbrtest\] VBR read 0: y, trap on a page-0 stack: y, MOVEC rerouted: y, A-line word to the handler at \$28: y', 60), 'Not right: vbrtest after the load after the reboot')
    run('2', start2)
    check(disk() == before, 'Not as before: the boot disk after the start that only loaded')
    return ('file slot: %d blocks of State 2 written and no other block of the disk, %.1f s after the key; empty, too short, in two '
            'extents, missing, damaged and of another key refused; loaded after a reboot (%.1f s)' % (used, took['save'], took['load']))


def t_beam(args, d):
    """bench/beamtest: the beam from BEAMCON0, HTOTAL and VTOTAL (cart/vecs.c beam_set). Per phase: the frames have the
    lines the registers state (VARBEAMEN, HTOTAL + 1 colour clocks a line and VTOTAL + 1 lines a field, HRM hard_c; else
    313 lines PAL and 263 with the PAL bit clear, a long field, VPOSR LOF set with LACE or without: docs/cartridge.md
    "The beam"): CIA-B TOD over the new frames within half a line a
    frame, and the highest line VPOSR/VHPOSR showed the last; the frame rate and the lines a second against timer.device's E-clock
    within 1 % (a colour clock 50/227 VIA clocks, 783360 Hz; under qemu -icount, two runs within 0.02 %); VERTB once a
    frame; V9 and V10 where the frame reaches them. The copper list of the Multiscan phase waits past line 255 for line
    $40 there (320) and raises COPER: seen there in at least 50 frames, never elsewhere in a frame. First the beam
    the system sets, as found, on the test volume with Devs/Monitors/NTSC: the Workbench on the Mac.card has the
    View's monitor Mac:640x480 (rtg.library's, BeamCon0 $0000) and NTSC's 263 lines, as WinUAE 6.1.0 gives for
    Picasso96 2.0 with an RTG screen in front (docs/cartridge.md "The beam"); a default-monitor screen in front has
    pal.monitor and 313 lines; graphics finds no genlock (DisplayFlags $0014, system_bplcon0 $0200). The renderer over
    a programmed frame (cart/vecs.c vecs_render: its lines past 311, the row mapping): a 525-line beam with 2 hires
    planes of 640 x 480 and a test pattern, its Mac screen against tests/ref/beam480 (the 480 lines 1:1 on 480 rows),
    then with a 400-line window against tests/ref/beam400 (1:1 in the middle, not stretched to the full height)"""
    hdf = prep_hdf(args, d, [(os.path.join(OUT, 'beamtest'), 'c/beamtest')], ['Run >NIL: beamtest'])
    check(re.search(r'(?m)^\s*NTSC\s', sh([XDF, hdf, 'list', 'Devs/Monitors'])), 'Not on the volume: Devs/Monitors/NTSC')
    # phase: (lines a frame, colour clocks a line, the highest line at least (V9, V10))
    want = {'pal': (313, 227, 0), 'ms': (525, 114, 512), 'aa': (506, 122, 256), 'v10': (1101, 114, 1024),
            'ntsc': (263, 227, 0), 'lace': (263, 227, 0), 'back': (313, 227, 0), 'wb': (263, 227, 0), 'chip': (313, 227, 0)}
    # the phases measured as found: graphics' VERTB server takes VERTB, so it is not counted there
    mon = {'wb': ('Mac:640x480', 0x0000), 'chip': ('pal.monitor', 0x0020)}
    rx = r'\[beamtest\] (\w+): E-clock (\d+) of (\d+) Hz, lines (\d+) in (\d+) new frames, VERTB (\d+), highest line (\d+)'
    # qemu -icount as the speed test (SPEED_ICOUNT): virtual time from the instructions run, so a host busy with other
    # qemu runs holds no tick back (on the host clock the E-clock rates came out 18-23 % off beside other runs)
    with machine(args, 'beam', d, hdf, bench=True, icount=True) as q:
        # the programmed 525-line frames (beamtest show): the Mac screen against its reference while the program holds
        # the frame, then the left mouse button lets it go on
        shots = []
        for ph, ref in (('hires480', 'beam480'), ('hires400', 'beam400')):
            m = q.wait_log(r'\[beamtest\] %s: (shown, highest line (\d+)|no memory)' % ph, 240)
            check(m and m.group(2), 'Not shown: the frame of phase %s (%s)' % (ph, m.group(0) if m else 'no line'))
            # of 10 frames alone: MAME's CPU, in the tick at the time, can miss the last line in each
            check(int(m.group(2)) in ((523, 524) if args.bed == 'mame' else (524,)), 'Not 524: the highest line in phase %s (%s)' % (ph, m.group(2)))
            shots.append('%s %s' % (ph, screen_check(args, q, d, ref, top=0)))
            q.mouse_button(1); q.sleep(0.5); q.mouse_button(0)
            check(q.wait_log(r'\[beamtest\] %s: (no )?button' % ph, 60), 'Not let go: phase %s' % ph)
            check(not re.search(r'\[beamtest\] %s: no button' % ph, q.log()), 'Not seen: the mouse button in phase %s' % ph)
        check(q.wait_log(r'\[beamtest\] done', 240), 'Not done: beamtest')
        log = q.log()
        got = {m.group(1): [int(x) for x in m.groups()[1:]] for m in re.finditer(rx, log)}
        check(set(got) == set(want), 'Not measured: phases %s' % sorted(set(want) - set(got)))
        m = re.search(r'\[beamtest\] start: BEAMCON0 \$(\w+), DisplayFlags \$(\w+), system_bplcon0 \$(\w+)', log)
        check(m, 'Not printed: the start line')
        check(m.group(2) == '0014' and m.group(3) == '0200', 'Not $0014 and $0200: DisplayFlags and system_bplcon0 '
              '($%s, $%s; GENLOC $0002 and ERSY $0002: a genlock found; TODA_SAFE $0008: CIA-A TOD ran with ERSY set)'
              % (m.group(2), m.group(3)))
        for ph, (mn, bc) in mon.items():
            mm = re.search(r'\[beamtest\] %s: monitor (.*), BeamCon0 \$(\w+)' % ph, log)
            check(mm and mm.group(1) == mn and int(mm.group(2), 16) == bc, 'Not %s with BeamCon0 $%04X: the View\'s monitor '
                  'in phase %s (%s)' % (mn, bc, ph, mm.group(0) if mm else 'not printed'))
        out = []
        for ph, (lines, hcc, vmin) in want.items():
            e, hz, tod, n, vb, top = got[ph]
            lq = hcc * 12800 // 227                       # VIA clocks x 256 a line (vecs.c beam_set)
            secs = e / hz
            rate, rate_want, lpf = n / secs, 783360 * 256 / (lines * lq), tod / max(n, 1)
            # as found, graphics' vertical blank server sets CIA-B TOD to the line each frame (graphics/c/misc.asm
            # _vbasm, "start timer"): the lines come from the highest line and the frame rate there
            check(n >= 50 and (ph in mon or abs(lpf - lines) <= 0.5), 'Not %d: lines a frame in phase %s by CIA-B TOD (%d in %d frames)' % (lines, ph, tod, n))
            check(top == lines - 1 and top >= vmin, 'Not %d: the highest line in phase %s (%d)' % (lines - 1, ph, top))
            check(abs(rate / rate_want - 1) <= 0.01, 'Not %.2f Hz: frames in phase %s (%.2f Hz by the E-clock)' % (rate_want, ph, rate))
            check(ph in mon or abs(tod / secs / (rate_want * lines) - 1) <= 0.01, 'Not %.0f: lines a second by CIA-B TOD in phase %s (%.0f)' % (rate_want * lines, ph, tod / secs))
            check(ph in mon or n - 2 <= vb <= n + 1, 'Not one a frame: VERTB in phase %s (%d times in %d new frames)' % (ph, vb, n))
            out.append('%s %s %.2f Hz top %d' % (ph, 'as found' if ph in mon else '%.2f lines' % lpf, rate, top))
        m = re.search(r'\[beamtest\] copper: COPER at line 320 (\d+) times, elsewhere (\d+), across frames (\d+)', log)
        check(m, 'Not run: the copper phase')
        cin, cout, cx = (int(x) for x in m.groups())
        check(cin >= 50 and cout == 0, 'Not raised at line 320: COPER from the copper past line 313 (%d times there, %d elsewhere in a frame, %d across frames)' % (cin, cout, cx))
        check(q.wait_log(r'SetSwitch on', 60), 'Not reached: Workbench')
        q.sleep(2)
        no_bad(q)
    return '; '.join(out) + '; COPER at line 320 %d times (%d across frames); %s' % (cin, cx, ', '.join(shots))


# the 3.1 monitor drivers (Storage/Monitors; NTSC stands in Devs/Monitors already): per run the files copied to
# Devs/Monitors, the mode of the Workbench (display ID, width, height: kickstart/graphics/modeid.h, the mode names of
# workbench/locale/catalogs/monitors.cd), the Mac screen, the beam the driver asks for (BEAMCON0, lines a field, colour clocks a line: its
# TOTROWS + 1 and TOTCLKS + 1 of workbench/monitors/<driver>.h, the AA totals while graphics has BUG_ALICE_LHS_PROG, which VGAOnly
# clears; None: the PAL beam of the start) and the rows of the Mac screen its picture fills (top, height)
MONITORS = [
    ('multiscan', ('Multiscan',), '39024', 640, 480, '640x480x8', ('1b88', 506, 122), (0, 480)),            # Productivity
    ('vgaonly', ('VGAOnly', 'Multiscan'), '39024', 640, 480, '640x480x8', ('1b88', 525, 114), (0, 480)),
    ('dblntsc', ('DblNTSC',), '99004', 640, 400, '640x480x8', ('1b88', 478, 130), (40, 400)),               # High Res No Flicker
    ('dblntsc_sd', ('DblNTSC',), '99000', 640, 200, '640x480x8', ('1b88', 478, 130), (40, 400)),            # High Res (scan-doubled)
    ('dblpal', ('DblPAL',), 'a9004', 640, 512, '800x600x8', ('1b88', 574, 130), (44, 512)),                 # High Res No Flicker
    ('dblntsc_lo', ('DblNTSC',), '91000', 320, 200, '640x480x8', ('1b88', 478, 130), (40, 400)),            # Low Res (scan-doubled)
    ('euro36', ('Euro36',), '79000', 640, 200, '640x480x8', ('1b80', 217, 227), (40, 400)),                 # 36Hz High Res, two rows a line
    ('euro72', ('Euro72',), '69024', 640, 400, '640x480x8', ('1b88', 426, 122), (40, 400)),                 # 72Hz Productivity
    ('super72', ('Super72',), '89024', 800, 600, '800x600x8', ('1b88', 328, 154), (0, 600)),                # Super-High Res Laced
    ('pal', ('PAL',), '29000', 640, 256, '640x480x8', None, (0, 480)),                                      # High Res
    ('ntsc', (), '19000', 640, 200, '640x480x8', ('0000', 262, 227), (0, 480)),                             # High Res
    ('a2024', ('A2024',), '41000', 1024, 1024, '640x480x8', None, None),                                    # 10Hz: its panels
]


def mon_workbench(args, q, d, name, shot, beam, rows, end):
    """the Workbench on a monitor driver's mode (monitor_run, macmon_run): the Mac screen equal to screen_ref('mon_' + name) by end
    (or stored, with --update-refs: store_ref, the same in every pixel), the last beam the console names, the pointer moved; returns the reference, or None when
    it was stored"""
    # the Workbench is up when the screen is the reference's; a reference is taken once 4 looks in a row 3 s apart are
    # equal (with the pointer's colours)
    def read(ref):
        with gzip.open(ref, 'rb') as f: data = f.read()
        with open(os.path.join(d, 'ref.ppm'), 'wb') as f: f.write(data)
        return Q.read_ppm(os.path.join(d, 'ref.ppm'))
    want, ref = None, screen_ref('mon_' + name)
    if not args.update_refs:
        check(os.path.exists(ref), 'Not compared: screen (no reference %s; --update-refs)' % ref_name(ref))
        want = read(ref)
    last, n = None, 0
    while True:
        img = q.screendump(shot)
        if want and img == want: break
        n = n + 1 if img == last and Q.colours(img) >= 5 else 0
        last = img
        if not want and n >= 4: break
        if time.time() > end or not q.alive():
            check(want, 'Not settled: the screen (%s)' % name)
            off = px_off(want, img, top=0)
            raise Fail('Not matched: screen of %s against %s (%d pixels differ, first at %s)' % (name, ref_name(ref), len(off), off[:3]))
        time.sleep(3)
    if not want: store_ref('mon_' + name, img, lambda ref: read(ref) == img)
    got = re.findall(r'\[vecs\] beam: BEAMCON0 \$(\w+), (\d+) lines of (\d+) colour clocks', q.log())
    got = (got[-1][0], int(got[-1][1]), int(got[-1][2])) if got else None
    check(got == beam, 'Not %s: the beam of %s (%s)' % (beam, name, got))
    # the pointer (sprite 0, scan-doubled on most of these monitors) goes where the mouse moves it, down to the picture's
    # lower right part; nothing else on the screen changes
    x, y = img[0] * 3 // 4, rows[0] + rows[1] * 3 // 4
    a = Q.find_red(img)
    check(a, 'Not shown: the pointer on %s' % name)
    p = q.move_to(x, y, shot, tries=60)
    check(p and abs(p[0] - x) <= 4 and abs(p[1] - y) <= 4, 'Not moved to %d, %d: the pointer on %s (%s)' % (x, y, name, p))
    off = [o for o in px_off(img, Q.read_ppm(shot), top=0)
           if not any(c[0] - 8 <= o[0] < c[0] + 40 and c[1] - 8 <= o[1] < c[1] + 48 for c in (a, p))]
    check(not off, 'Not kept: %d pixels away from the pointer on %s, first at %s' % (len(off), name, off[:3]))
    no_bad(q)
    return want


def monitor_run(args, d, name, files, mode, w, h, mac, beam, rows):
    """one boot of t_monitors"""
    d = os.path.join(d, name); os.makedirs(d, exist_ok=True)
    put = []
    for m in files:
        for n in (m, m + '.info'):
            p = os.path.join(d, n)
            sh([XDF, args.hdf, 'read', 'Storage/Monitors/' + n, p]); put.append((p, 'Devs/Monitors/' + n))
    hdf = prep_hdf(args, d, put, mode=(mode, 2, w, h))
    shot = os.path.join(d, 'screen.ppm')
    with Q.Qemu('mon-' + name, d, bench_args(hdf, mac), bios=False, console='A') as q:
        check(q.wait_log(r'InitCard: ', 240), 'Not reached: Devs/Monitors (%s)' % name)
        end = time.time() + 240
        if rows is None:
            # the A2024's own hires frames of one plane on line 29 (21 + 8 PAL: a2024driver.asm _A2024BuildColours) and a
            # panel of the 1024 x 1024 bitmap per frame, 6 in turn at 10 Hz: the port shows each panel as it comes
            check(q.wait_log(r'aga line 01d bplcon0 9200', 240), 'Not shown: the A2024 driver\'s control line')
            seen = set()
            while len(seen) < 3 and time.time() < end:
                seen.add(q.screendump(shot)[2]); time.sleep(1)
            check(len(seen) >= 3, 'Not switched: the A2024\'s panels (%d different screens)' % len(seen))
            no_bad(q); os.remove(hdf)
            return '%s panels shown as they come' % name
        want = mon_workbench(args, q, d, name, shot, beam, rows, end)
    os.remove(hdf)
    return '%s %s%s' % (name, '%d x %d' % beam[1:] if beam else 'PAL beam', ' reference stored' if not want else '')


def t_monitors(args, d):
    """the 3.1 monitor drivers on the chip set display (MONITORS): each copied from the test volume's Storage/Monitors to
    Devs/Monitors, the Workbench on a mode of it (ENVARC:Sys/screenmode.prefs), one boot each: the beam the driver's
    header asks for, the Mac screen equal to tests/ref/mon_<name> pixel by pixel, the pointer moved by the mouse; the A2024's
    panels only shown (nothing puts them together); no [alert]/[exc]"""
    return '; '.join(side_by_side([lambda m=m: monitor_run(args, d, *m) for m in MONITORS]))


# the Mac display's own monitor driver (monitor/macchipset.c): the Mac displays' sizes and frame rates (p96/macmodes.h), and a
# run per Mac screen of qemu's q800 (640x480, 800x600, 1152x870 at 8 bits) and chip set; the last run goes through the
# modes of the other sizes instead, four of which qemu has no Mac screen for, each in the middle of the screen
MACMODES = [(int(m[0]), int(m[1]), int(m[8]) / (sum(map(int, (m[0],) + m[2:5])) * sum(map(int, (m[1],) + m[5:8]))))
            for m in re.findall(r'^\t\{' + r' *(\d+),' * 8 + r' *(\d+) *\}', open(os.path.join(BOOT, 'p96', 'macmodes.h')).read(), re.M)]
MACMON = [('ecs', 640, 480, False), ('aga', 640, 480, False), ('aga', 800, 600, False), ('aga', 1152, 870, False), ('aga', 1152, 870, True)]


def macmon_beam(w, h, aga):
    """(total colour clocks, total rows, line time in VIA clocks x 256, scaled) of the driver's monitor of size w x h
    (macchipset.c geometry, line_time; cart/vecs.c beam_set): the first fetch's end, $28 on AGA and $1D on ECS, the width
    (640 at least) counted up to the next 64 pixels, 8 pixels a colour clock; 25 rows and the height; the Mac display's frame rate where
    the Amiga's colour clock (50 / 227 VIA clocks) gives a lower one"""
    clk, rows = (0x28 if aga else 0x1D) + (max(w, 640) + 63) // 64 * 8 + 1, 25 + h
    own = (clk + 1) * 12800 // 227
    lq = int(783360 * 256 / next(m[2] for m in MACMODES if m[:2] == (w, h)) / (rows + 1))
    return (clk, rows, lq, True) if lq < own else (clk, rows, own, False)


def montest_pattern(w, h, planes=8, ham=False):
    """bench/montest.c pattern (ham_pattern) as the Mac screen shows it 1:1: (w, h, pixels); 2 planes: ECS's super-hires
    colours of 2 bits a gun (binary 10 shown as $B6); HAM: through the RGB332 CLUT, as HAM is drawn at 8 bits"""
    def rgb(i, last=255):
        if i == last: return b'\xff\xff\xff'
        c = [0, 0, 0]
        for b in range(8):
            if i >> b & 1: c[b % 3] |= 0x80 >> b // 3
        return bytes(c)
    if ham:
        c332 = lambda c: bytes((c[0] // 32 * 255 // 7, c[1] // 32 * 255 // 7, c[2] // 64 * 255 // 3))
        rows, white = [], b'\xff\xff\xff'
        for y in range(h):
            b = min(y // (h // 16), 15)
            c, r = list(rgb(b * 4, 63)), [c332(rgb(b * 4, 63)) * 8]
            for x in range(1, w // 8):
                k = (2, 0, 1)[x % 3]                     # control 1 blue, 2 red, 3 green
                c[k] = ((x * 5 + b * 7) & 63) << 2 | c[k] & 3
                r.append(c332(c) * 8)
            rows.append(white * w if y in (0, h - 1) else b''.join(r)[:-3] + white)
        return w, h, b''.join(rows)
    n = 1 << planes
    pal = [rgb(i) for i in range(256)] if planes == 8 else [b'\0\0\0', b'\xb6\0\0', b'\0\xb6\0', b'\xff\xff\xff']
    cw, ch, x0, y0 = w // 16, h // 16, w // 2 - 64, h // 2 - 32
    rows = []
    for y in range(h):
        cy = min(y // ch, 15)
        r = [(cy * 16 + min(x // cw, 15)) % n for x in range(w)]
        if y0 <= y < y0 + 64:
            r[x0:x0 + 64] = [0, n - 1] * 32
            r[x0 + 64:x0 + 128] = [n - 1 if (y - y0) & 1 else 0] * 64
        if y in (0, h - 1): r = [n - 1] * w
        r[0] = r[-1] = n - 1
        rows.append(b''.join(pal[i] for i in r))
    return w, h, b''.join(rows)


def in_middle(img, w, h):
    """a picture (w, h, pixels) in the middle of a black screen of w x h"""
    x, y, side = (w - img[0]) // 2, (h - img[1]) // 2, img[0] * 3
    row = [b'\0' * (3 * x) + img[2][i:i + side] + b'\0' * (3 * (w - x - img[0])) for i in range(0, len(img[2]), side)]
    return w, h, b'\0' * (3 * w * y) + b''.join(row) + b'\0' * (3 * w * (h - y - img[1]))


def macmon_mode(q, name, shot, mac, w, h, planes, ham, aga):
    """one mode of a macmon_run's boot as montest goes through it, up to the mouse button that closes its screen; its rate"""
    mid = '4D%02X%s' % (1 + [m[:2] for m in MACMODES].index((w, h)), '9824' if ham else '9024')
    what = '%s %dx%d%s' % (name, w, h, ' HAM' if ham else '')
    clk, rows, lq, scaled = macmon_beam(w, h, aga)
    q.whole = True
    rx = r'\[montest\] \$%s ' % mid
    check(q.wait_log(rx + r'(VERTB .*|not .*)\n', 400), 'Not run: montest (%s)' % what)
    log = q.log()
    m = re.search(rx + r'"(.*)": (\d+) x (\d+), (\d+) planes, not available \$(\w+), total rows (\d+), colour clocks (\d+), first row (\d+)', log)
    want = ('MacChipset:%dx%d%s' % (w, h, ' HAM' if ham else ''), str(w), str(h), str(planes), '0000' if aga or not ham else '0001', str(rows), str(clk), '25')
    check(m and m.groups() == want, 'Not %s: the mode of %s in the display database (%s)' % (want, what, m.groups() if m else 'no line'))
    if ham and not aga:
        check(re.search(rx + r'not opened: error 2\n', log), 'Not refused (OSERR_NOCHIPS): %s' % what)
        return 'HAM not available'
    m = re.search(rx + r'screen: OpenScreen error (\d+), MakeScreen (\d+), mode \$(\w+), (\d+) x (\d+) x (\d+),', log)
    want = ('0', '0', mid, str(w), str(h), str(planes))
    check(m and m.groups() == want, 'Not %s: the screen of %s (%s)' % (want, what, m.groups() if m else 'no line'))
    got, bc = re.findall(rx + r'beam: BEAMCON0 \$(\w+), (\d+) lines of (\d+) colour clocks', log), '9B88' if scaled else '1B88'
    check(got and got[-1] == (bc, str(rows + 1), str(clk + 1)), 'Not $%s, %d lines of %d colour clocks: the beam of %s (%s)' % (bc, rows + 1, clk + 1, what, got[-1:]))
    # the pattern 1:1 in the middle, but for the pointer (sprite 0 at the Amiga screen's top left corner, 16 x 16 at 70 ns, scan-doubled)
    img, pat = q.screendump(shot), in_middle(montest_pattern(w, h, planes, ham), *mac)
    check(img[:2] == mac, 'Not %d x %d: the Mac screen (%d x %d)' % (*mac, *img[:2]))
    x, y = (mac[0] - w) // 2, (mac[1] - h) // 2
    off = [o for o in px_off(pat, img, top=0) if not (x - 8 <= o[0] < x + 40 and y - 8 <= o[1] < y + 40)]
    check(not off, 'Not 1:1: montest\'s pattern on %s (%d pixels differ, first at %s)' % (what, len(off), off[:3]))
    vb, e, hz = (int(x) for x in re.search(rx + r'VERTB (\d+) in (\d+) of (\d+) Hz', log).groups())
    rate, rate_want = vb * hz / e, 783360 * 256 / ((rows + 1) * lq)
    check(abs(rate / rate_want - 1) <= 0.01, 'Not %.2f Hz: VERTB on %s (%.2f Hz by the E-clock)' % (rate_want, what, rate))
    mac_rate = next(m[2] for m in MACMODES if m[:2] == (w, h))
    check(rate >= mac_rate * 0.99, 'Below the Mac display\'s %.2f Hz: VERTB on %s (%.2f Hz)' % (mac_rate, what, rate))
    q.mouse_button(1)                              # held until the program has seen it
    seen = q.wait_log(rx + 'button down', 120)
    q.mouse_button(0)
    check(seen and q.wait_log(rx + 'closed', 120), 'Not closed: the screen of %s' % what)
    return '%s%d x %d %.2f Hz' % ('HAM ' if ham else '%dx%d ' % (w, h), rows + 1, clk + 1, rate)


def macmon_run(args, d, chips, w, h, others):
    """one boot of t_macmonitor"""
    name, aga, mac = 'mac%d%s%s' % (w, '' if chips == 'aga' else '_' + chips, '_others' if others else ''), chips == 'aga', (w, h)
    d = os.path.join(d, name); os.makedirs(d, exist_ok=True)
    hdf = prep_hdf(args, d, [(os.path.join(OUT, 'montest'), 'c/montest')], ['montest' + (' OTHERS' if others else '')])
    sh(PY + [os.path.join(BOOT, 'monitor', 'install.py'), hdf, '--workbench', '%dx%d' % (w, h)])
    shot = os.path.join(d, 'screen.ppm')
    modes = [(a, b, False) for a, b, _ in MACMODES if a <= w and b <= h and (a, b) != mac] if others else [(w, h, False), (w, h, True)]
    with Q.Qemu('macmon-' + name, d, bench_args(hdf, '%dx%dx8' % (w, h)) + (['-icount', SPEED_ICOUNT] if SPEED_ICOUNT else [])
                + ['-append', 'chipset=' + chips], bios=False, console='A') as q:
        out = [macmon_mode(q, name, shot, mac, a, b, 8 if aga else 2, ham, aga) for a, b, ham in modes]
        check(q.wait_log(r'\[montest\] done', 120), 'Not done: montest (%s)' % name)
        clk, rows, _, scaled = macmon_beam(w, h, aga)
        want = others or mon_workbench(args, q, d, name, shot, ('9b88' if scaled else '1b88', rows + 1, clk + 1), (0, h), time.time() + 400)
        no_bad(q)
    os.remove(hdf)
    return '%s %s%s' % (name, ', '.join(out), '' if want else ' reference stored')


def t_macmonitor(args, d):
    """the Mac display's own monitor driver (monitor/macchipset.c, put on the volume by monitor/install.py), a boot per line
    of MACMON (chip set, Mac screen): bench/montest from S:User-Startup goes through the modes of the Mac screen's size, 256
    colours (ECS 4) and HAM8 (ECS: not available), a second boot on 1152x870 through the 256-colour modes of every other Mac
    size (p96/macmodes.h): the entry in the display database (name, size, planes, totals), a screen opened in it, MakeVPort's
    result 0, the beam of the totals, its pattern on the Mac screen 1:1 in every pixel (a smaller size in the middle, black
    around it), VERTB at the Mac display's frame rate, or the totals' own where that is higher, within 1 % of the
    E-clock (qemu -icount as the beam test); then, but in that second boot, the Workbench on the Mac size's mode by ENVARC:Sys/screenmode.prefs, equal
    to tests/ref/mon_<run>, the pointer moved by the mouse; no [alert]/[exc]"""
    return '; '.join(side_by_side([lambda m=m: macmon_run(args, d, *m) for m in MACMON]))


def eclock_phases(q):
    """MAME: {phase: seconds of the machine} of eclocktest's phases forbid and disable, from the last character of the line
    before to the first of its own (looked at every 10 ms). A phase whose line had to wait for a heartbeat's text is left out"""
    out, last, sizes = {}, None, [0, 0]
    check(q.wait_log(r'\[eclocktest\] ', 120), 'Not started: eclocktest')
    for prev, ph in (('task', 'forbid'), ('forbid', 'disable')):
        check(q.wait_log(r'\[eclocktest\] %s: [^\n]*\n' % prev, 30, step=0.01), 'Not measured: phase %s' % prev)
        t0, sizes = q.now, [0, 1]
        while q.now < t0 + 30:
            log = q.log()
            if '\n[e' in log.split('[eclocktest] %s:' % prev)[1]: break
            sizes = [sizes[1], len(log)]
            q.sleep(0.01)
        if sizes[0] == sizes[1]: out[ph] = q.now - t0
    check(out, 'Not measured: the phases by the machine\'s clock')
    return out


def t_eclock(args, d):
    """bench/eclocktest: timer.device's ReadEClock called back to back for 3 s of CIA-A TOD per phase (at task level, under
    Forbid, and with Disable() held 40-60 ms at a time, below one CIA-A timer B period): never below the read before, and
    the E-clock's seconds equal to CIA-A TOD's (50 Hz) and to the VIA1 tick count's (3916.8 Hz) within 2 %. timer.device
    counts the E-clock in CIA-A timer B's interrupt ([V40] kickstart/timer/micro.asm EClock_Int); an interrupt pending at
    an ENABLE that waited for the next VIA1 tick never came while the caller sat in ReadEClock's Disable() (cart.S
    intena_on). Of 100000 pairs of ReadEClock and of GetSysTime none equal and none backward: a program divides by the
    difference (WolfPac)"""
    hdf = prep_hdf(args, d, [(os.path.join(OUT, 'eclocktest'), 'c/eclocktest')], ['eclocktest'])
    rx = r'\[eclocktest\] (\w+): reads (\d+), E-clock (\d+) of (\d+) Hz, TOD-A (\d+), ticks (\d+), backward (\d+), largest step (\d+)'
    # qemu -icount as the beam test: virtual time from the instructions run, so a host busy with other qemu runs holds no
    # tick back
    with machine(args, 'eclock', d, hdf, bench=True, icount=True) as q:
        bed = eclock_phases(q) if args.bed == 'mame' else {}
        check(q.wait_log(r'\[eclocktest\] done', 240), 'Not done: eclocktest')
        log = q.log()
        check('[eclocktest] no tick count' not in log, 'Not found: the tick count in the diagnostic table (diag.h D_TICKS)')
        got = {m.group(1): [int(x) for x in m.groups()[1:]] for m in re.finditer(rx, log)}
        check(set(got) == {'task', 'forbid', 'disable'}, 'Not measured: phases %s' % sorted({'task', 'forbid', 'disable'} - set(got)))
        out = []
        for ph in ('task', 'forbid', 'disable'):
            reads, e, hz, tod, ticks, back, step = got[ph]
            se, st, sk = e / hz, tod / 50, ticks / 3916.8
            check(back == 0, 'Went back: the E-clock in phase %s, %d of %d reads below the read before' % (ph, back, reads))
            check(abs(se / st - 1) <= 0.02, 'Not %.2f s: the E-clock in phase %s against CIA-A TOD (%.3f s, %d reads)' % (st, ph, se, reads))
            if args.bed != 'mame':
                check(abs(se / sk - 1) <= 0.02, 'Not %.2f s: the E-clock in phase %s against the VIA1 ticks (%.3f s)' % (sk, ph, se))
            elif ph in bed:                       # its CPU loses ticks: the machine's own clock instead
                check(abs(se / bed[ph] - 1) <= 0.02, 'Not %.2f s: the E-clock in phase %s against the machine\'s clock (%.3f s)' % (bed[ph], ph, se))
                out.append('%s %.3f s by the machine\'s clock' % (ph, bed[ph]))
            out.append('%s %d reads, E-clock %.3f s, TOD-A %.2f s, ticks %.3f s, largest step %d' % (ph, reads, se, st, sk, step))
        for fn in ('ReadEClock', 'GetSysTime'):
            m = re.search(r'\[eclocktest\] pairs %s: (\d+), equal (\d+), backward (\d+)' % fn, log)
            check(m, 'Not measured: pairs of ' + fn)
            check(m.group(2) == '0', 'Equal: the readings of %s of %s pairs of %s (cart/vecs.c cia_now)' % (m.group(2), m.group(1), fn))
            check(m.group(3) == '0', 'Went back: %s readings in %s pairs of %s' % (m.group(3), m.group(1), fn))
            out.append('%s pairs of %s, none equal' % (m.group(1), fn))
        check(q.wait_log(r'SetSwitch on', 120), 'Not reached: Workbench')
        q.sleep(2)
        no_bad(q)
    return '; '.join(out)


def t_regs(args, d):
    """bench/regtest (from S:User-Startup), register semantics the chip register audit fixed, each
    as a program sees it: JOYTEST $A8A8 in JOY0DAT and JOY1DAT bits 15-10 and 7-2 (AA p. 26); VPOSW clearing and setting
    VPOSR's LOF (AA p. 29); on AGA a CLXCON write clearing CLXCON2 (AA p. 4 and 18; through its cell); a CIA's timer B with
    INMODE 10 counting timer A's underflows, 100-1000 of them in two dos ticks at a period of 100 E-clocks, and timer A
    with INMODE 1 counting no CNT edges (8520 data sheet, CRA and CRB). Each check failed before its fix"""
    hdf = prep_hdf(args, d, [(os.path.join(OUT, 'regtest'), 'c/regtest')], ['regtest'])
    with Q.Qemu('regs', d, bench_args(hdf), bios=False, console='A') as q:
        m = q.wait_log(r'\[regs\] done, errors ([0-9a-f]{2})', 240)
        check(m, 'Not done: regtest (no "[regs] done")')
        log = q.log()
        got = re.findall(r'\[regs\] (\w+) [^\n]*?(ok|BAD)\n', log)
        bad = [l for l in re.findall(r'\[regs\] [^\n]*', log) if l.endswith('BAD') or ' no ' in l or 'not AGA' in l]
        names = [g[0] for g in got]
        check(names == ['joytest', 'vposw', 'clxcon2', 'cascade', 'cnt'], 'Not run: checks %s of joytest, vposw, clxcon2, cascade, cnt' % names)
        check(not bad and m.group(1) == '00', 'Not right: %s' % '; '.join(bad))
        sys.path.insert(0, os.path.join(BOOT, 'bench'))
        # VPOSR's bits 2-0 are the beam's line (V10-V8) at the reading, by chance above 255: not compared
        beam = lambda m: '%s%04x $%04x' % (m[1], int(m[2], 16) & 0xFFF8, int(m[3], 16) & 0xFFF8)
        winuae_lines('regtest', 'aga', r'\[regs\] ((?:joytest|vposw|cnt) [^\n]*)',
                     re.sub(r'(vposw VPOSR after \$0000 and \$8000 \$)(\w{4}) \$(\w{4})', beam, log))
        time.sleep(1)
        no_bad(q)
    return '; '.join(re.findall(r'\[regs\] ([^\n]*) ok', log))


def t_bed(args, d):
    """tests/mame.py itself, on the boot image and the volume as they are: a wait for a line that does not come ends without a result after its seconds
    of the machine's time and not before; the heartbeats (250 frames of 50 Hz, cart/vecs.c) stand 5.00 s apart on that clock; the operand size
    of the access faults is filled in (mame.lua fill_size); memory reads back what was written, and the registers are the cartridge's; the
    mouse goes where it is sent; Workbench on the DAFB is qemu's picture (tests/ref/wb_rom.ppm.gz)"""
    hdf = prep_hdf(args, d)
    with machine(args, 'bed', d, hdf) as q:
        t0 = q.now
        check(q.wait_log(r'no such line', 5) is None and abs(q.now - t0 - 5) < 0.2, 'Not right: a wait of 5 s for a line that does not come (%.2f s)' % (q.now - t0))
        check(q.wait_log(r'SetSwitch on', 180), 'Not reached: Workbench (no "SetSwitch on")')
        up = q.now
        q.sleep(15)
        note = screen_check(args, q, d, 'wb_rom')
        beats = []
        for _ in range(3):
            check(q.wait_log(r'\[hb\] [^\n]*\n', 12, start=len(q.log())), 'No heartbeat in 12 s')
            beats.append(q.now)
        gaps = [b - a for a, b in zip(beats, beats[1:])]
        check(all(abs(g - 5) < 0.25 for g in gaps), 'Not matched: heartbeats %s s apart (5.00)' % gaps)
        sized = int(q.lua('return bed.sized'))
        check(sized > 0, 'No access fault seen by mame.lua')
        ex = struct.unpack('>I', q.read(4, 4))[0]                      # AbsExecBase; the word at SysBase + $26 is its complement (ChkBase)
        check(struct.unpack('>I', q.read(ex + 0x26, 4))[0] == ex ^ 0xFFFFFFFF, 'Not read: ExecBase $%08x (ChkBase)' % ex)
        old = q.read(0x100, 4)                                         # user vector 64: unused by the cartridge and by the system
        q.write(0x100, b'\x12\x34\x56\x78'); back = q.read(0x100, 4); q.write(0x100, old)
        check(back == b'\x12\x34\x56\x78' and q.read(0x100, 4) == old, 'Not written: $100 reads %s' % back.hex())
        check(q.regs().get('VBR', 0) or q.regs().get('PC', 0), 'No registers')
        at = q.move_to(200, 150, os.path.join(d, 'p.ppm'))
        check(at and abs(at[0] - 200) <= 3 and abs(at[1] - 150) <= 3, 'Not moved: the pointer is at %s, sent to (200, 150)' % (at,))
        no_bad(q)
    return '%s; Workbench after %.0f s of the machine, heartbeats %s s apart, %d faults sized, pointer at %s' % (
        note, up, '/'.join('%.2f' % g for g in gaps), sized, at)


@contextlib.contextmanager
def key_input(q, sock):
    """key(name, down) for the machine: MAME's own; qemu's through the QMP socket, since the monitor's sendkey holds no key while it sends others"""
    if not hasattr(q, 'mon'):
        yield q.key
        return
    with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as qmp:
        qmp.settimeout(10); qmp.connect(sock)
        qf = qmp.makefile('rw')
        qf.readline()                                  # the greeting

        def command(name, **a):
            qf.write(json.dumps({'execute': name, 'arguments': a}) + '\n'); qf.flush()
            while True:
                r = json.loads(qf.readline())
                check('error' not in r, 'Not taken by qemu: %s (%s)' % (name, r.get('error')))
                if 'return' in r: return
        command('qmp_capabilities')
        yield lambda k, down: command('input-send-event', events=[{'type': 'key', 'data': {'down': bool(down), 'key': {'type': 'qcode', 'data': k}}}])


def t_adblost(args, d):
    """bench/adbtest (from S:User-Startup), which writes the lines typed into its Shell window to the console and, for a
    line "1" or "2", has the extension take the next ADB interrupt while a command is sent (A_SENDING) or while a reply is
    read (A_READING) as not come (cart/diag.h D_ADB_DROP): cart/adb.c adb_tick gives the transaction up (D_ADB_LOST one
    more) and a line typed afterwards arrives whole; once more with Shift held down from before the drop to after the
    line, its letters in upper case. With nothing dropped ("0") D_ADB_LOST stays 0. Shift goes through key_input"""
    hdf = prep_hdf(args, d, [(os.path.join(OUT, 'adbtest'), 'c/adbtest')], ['adbtest'])
    text = 'the quick brown fox jumps over the lazy dog'
    sd = tempfile.mkdtemp(prefix='aosq', dir='/tmp')
    try:
        with machine(args, 'adblost', d, hdf, bench=True, more=['-qmp', 'unix:%s/q,server,nowait' % sd]) as q, key_input(q, sd + '/q') as key:
            def line(s, want, what, held=False):
                """s typed with Return; the line adbtest read"""
                at = len(q.log())
                for c in s:
                    k = {' ': 'spc'}.get(c, c)
                    key(k, True); q.sleep(q.HOLD); key(k, False); q.sleep(q.HOLD)
                if held: key('shift', False); q.sleep(0.1)
                key('ret', True); q.sleep(q.HOLD); key('ret', False)
                m = q.wait_log(r'\[adbtest\] line ([^\n]*)\n', 10, start=at)
                check(m, 'Not arrived: the line typed %s' % what)
                check(m.group(1) == want, 'Not as typed %s: "%s"' % (what, m.group(1)))
                return at

            def drop(n, more, what, shift=False):
                at = line(str(n), str(n), 'before %s' % what)
                if shift: q.sleep(0.3); key('shift', True)
                m = q.wait_log(r'\[adbtest\] drop %d: taken (\d), lost (\d+) (\d+)\n' % n, 20, start=at)
                check(m, 'Not reported: %s' % what)
                taken, l0, l1 = [int(v) for v in m.groups()]
                check(taken, 'Not taken: %s (the test cell still set)' % what)
                check(l1 - l0 == more, 'Not %d given up: %d with %s' % (more, l1 - l0, what))
                return l1
            m = q.wait_log(r'\[adbtest\] (start, lost (\d+)|no test cells)', 120)
            check(m and m.group(2), 'Not started: adbtest (%s)' % (m.group(1) if m else 'no line'))
            check(int(m.group(2)) == 0, 'Given up before any drop: %s transactions' % m.group(2))
            q.sleep(2)
            line(text, text, 'with no drop')
            check(drop(0, 0, 'no drop') == 0, 'Given up without a drop')
            for n, st in ((1, 'a command was sent'), (2, 'a reply was read')):
                what = 'the interrupt lost while ' + st
                drop(n, 1, what)
                line(text, text, 'after ' + what)
                drop(n, 1, what + ', Shift held', True)
                line(text, text.upper(), 'with Shift held over ' + what, True)
                line(text, text, 'with Shift let go after ' + what)
            line('q', 'q', 'at the end')
            check(q.wait_log(r'\[adbtest\] done', 10), 'Not done: adbtest')
            check(q.wait_log(r'SetSwitch on', 120), 'Not reached: Workbench')
            q.sleep(2)
            no_bad(q)
    finally:
        shutil.rmtree(sd, ignore_errors=True)
    return ('no drop: none given up; an interrupt lost while sending and while reading, each without and with Shift held: one '
            'transaction given up each time (4), the 43-letter line after it whole, upper case with Shift held')


NTSC_RX = (r'\[ntsctest\] Agnus id \$([0-9A-F]{2}), DisplayFlags \$([0-9A-F]{4}), VBlankFrequency (\d+), PowerSupplyFrequency (\d+), '
           r'EClockFrequency (\d+)')
NTSC_DELAY = r'\[ntsctest\] delay (\d+) us: ticks (\d+), E-clock (\d+) of (\d+) Hz, VERTB (\d+), highest line (\d+)'
NTSC_TAKE = (r'\[ntsctest\] takeover: Agnus id \$([0-9A-F]{2}), cell (\d+), highest line (\d+); after the return: Agnus id '
             r'\$([0-9A-F]{2}), cell (\d+), highest line (\d+)')
# the fixed NTSC beam (cart/vecs.c beam_set, frame_len): 263 lines a field without LACE (a long field, VPOSR LOF set) of
# 227.5 colour clocks of 1/3579545 s (HRM hard_2), each 455 * 14342 >> 9 = 12745 / 256 VIA clocks: VERTB at
# 783360 * 256 / (263 * 12745) Hz
NTSC_VERTB = 783360.0 * 256 / (263 * 12745)
NTSC_TONE = 998.6 * 3579545 / 3546895          # t_sound's tone (period 111, 32 samples) at the NTSC colour clock


def t_ntsc(args, d):
    """the NTSC chip set (cart/vecs.c agnus_live; qemu -append agnus=ntsc, the -kernel bench's form of the Early Startup
    Control's Hardware Options Agnus NTSC): bench/ntsctest from S:User-Startup. AGA (qemu -icount as the beam test):
    VPOSR's Agnus id $33 (HRM hard_c:160-162, $30 for an NTSC hires Agnus, Alice $23 + $10), graphics' DisplayFlags
    NTSC without PAL and REALLY_PAL, VBlankFrequency 60 ([V40] graphics/c/cpwrup.c 819-820), EClockFrequency and
    ReadEClock's frequency 715909 (kickstart/timer/main.asm 658; HRM hard_f .715909 MHz); over a timer.device delay of
    10 s: the delay and the E-clock's seconds those of the VIA1 ticks (2 %, as the eclock test: ticks lost under -icount),
    VERTB in the E-clock's seconds at 59.83 Hz (0.3 %; NTSC_VERTB: both from the VIA1 timer, with a PAL E-clock 0.9 %
    above), the beam of 262 lines a short field on the console, the highest line VPOSR/VHPOSR show 255-262; at the takeover (VBR 0) the id and the Agnus cell (diag.h D_NTSC) unchanged without a
    record. OCS (chipset=ocs, -icount): id $10, graphics takes NTSC from the beam's 263 lines (get_pal), VBlankFrequency
    60, EClockFrequency 715909, the delay, E-clock and VERTB as AGA. ECS (chipset=ecs): id $30, NTSC, 60; bench/audtest's
    tone at 1007.8 Hz (NTSC_TONE, 0.4 %: PAL's 998.6 Hz is 0.9 % below). A PAL AGA run with ENVARC:Records "ntsctest
    Agnus=NTSC" (amiga/install.py's C:LoadRecords): before the takeover id $23, VBlankFrequency 50, EClockFrequency
    709379; during VBR 0 id $33, the cell 1 and 263 lines (BEAMCON0's PAL bit cleared), after the return $23, 0 and 313
    lines, the console names the record (1 setting at
    the takeover) and the values back at the return. No [alert]/[exc]"""
    nt = os.path.join(OUT, 'ntsctest')
    out = []

    def one(q, what):
        m = q.wait_log(NTSC_RX, 240)
        check(m, 'Not run: ntsctest (%s)' % what)
        dl = q.wait_log(NTSC_DELAY, 120)
        check(dl, 'Not timed: the delay of ntsctest (%s)' % what)
        tk = q.wait_log(NTSC_TAKE, 60)
        check(tk, 'Not run: the takeover of ntsctest (%s)' % what)
        check(q.wait_log(r'\[ntsctest\] done', 30), 'Not done: ntsctest (%s)' % what)
        return m, [int(x) for x in dl.groups()], tk

    def ntsc_flags(m, ident, what):
        aid, df, vb, eck = int(m.group(1), 16), int(m.group(2), 16), int(m.group(3)), int(m.group(5))
        check(aid == ident, 'Not $%02X: the Agnus id in VPOSR (%s: $%02X)' % (ident, what, aid))
        check(df & 1 and not df & 0x14, 'Not NTSC: graphics\' DisplayFlags (%s: $%04X)' % (what, df))
        check(vb == 60, 'Not 60: VBlankFrequency (%s: %d)' % (what, vb))
        check(eck == 715909, 'Not 715909: EClockFrequency (%s: %d)' % (what, eck))
        return df

    def rates(q, dl, what):
        us, ticks, e, hz, vb, hi = dl
        st, se = ticks / 3916.8, e / hz
        check(hz == 715909, 'Not 715909 Hz: ReadEClock (%s: %d)' % (what, hz))
        check(abs(st / (us / 1e6) - 1) <= 0.02, 'Not %.0f s: the timer.device delay in VIA1 ticks (%s: %.3f s)' % (us / 1e6, what, st))
        check(abs(se / st - 1) <= 0.02, 'Not the ticks\' %.3f s: the E-clock (%s: %.3f s)' % (st, what, se))
        rate = vb / se
        check(abs(rate / NTSC_VERTB - 1) <= 0.003, 'Not %.3f Hz: VERTB in the E-clock\'s seconds (%s: %d in %.3f s, %.3f Hz)' % (NTSC_VERTB, what, vb, se, rate))
        check('[vecs] beam: BEAMCON0 $0000, 262 lines of 227 colour clocks' in q.log(), 'Not on the console: the beam of 262 lines (%s)' % what)
        check(255 <= hi <= 262, 'Not 255-262: the highest line VPOSR/VHPOSR showed (%s: %d)' % (what, hi))
        return 'delay %.3f s of ticks, E-clock %.3f s, VERTB %.3f Hz, highest line %d' % (st, se, rate, hi)

    sub = os.path.join(d, 'aga'); os.makedirs(sub, exist_ok=True)
    hdf = prep_hdf(args, sub, [(nt, 'c/ntsctest')], ['ntsctest'])
    with Q.Qemu('ntsc-aga', sub, bench_args(hdf) + ['-append', 'agnus=ntsc'] + (['-icount', SPEED_ICOUNT] if SPEED_ICOUNT else []),
                bios=False, console='A') as q:
        check(q.wait_log(r'\[vecs\] chip set AGA, Agnus NTSC', 60), 'Not presented: Agnus NTSC (no "[vecs] chip set AGA, Agnus NTSC")')
        m, dl, tk = one(q, 'AGA')
        df = ntsc_flags(m, 0x33, 'AGA')
        out.append('AGA $33 DisplayFlags $%04X, %s' % (df, rates(q, dl, 'AGA')))
        check(tk.group(1, 2, 4, 5) == ('33', '1', '33', '1'), 'Not kept: the Agnus at the takeover without a record (%s)' % tk.group(0))
        no_bad(q)
    os.remove(hdf)
    sub = os.path.join(d, 'ocs'); os.makedirs(sub, exist_ok=True)
    hdf = prep_hdf(args, sub, [(nt, 'c/ntsctest')], ['ntsctest'])
    with Q.Qemu('ntsc-ocs', sub, bench_args(hdf) + ['-append', 'chipset=ocs agnus=ntsc'] + (['-icount', SPEED_ICOUNT] if SPEED_ICOUNT else []),
                bios=False, console='A') as q:
        m, dl, tk = one(q, 'OCS')
        df = ntsc_flags(m, 0x10, 'OCS')
        out.append('OCS $10 DisplayFlags $%04X, %s' % (df, rates(q, dl, 'OCS')))
        no_bad(q)
    os.remove(hdf)
    sub = os.path.join(d, 'ecs'); os.makedirs(sub, exist_ok=True)
    hdf = prep_hdf(args, sub, [(nt, 'c/ntsctest'), (os.path.join(OUT, 'audtest'), 'c/audtest')], ['ntsctest', 'audtest'])
    wav = os.path.join(sub, 'sound.wav')
    if os.path.exists(wav): os.remove(wav)
    with Q.Qemu('ntsc-ecs', sub, bench_args(hdf) + ['-append', 'chipset=ecs agnus=ntsc'], bios=False, audio_wav=wav, console='A') as q:
        m, dl, tk = one(q, 'ECS')
        df = ntsc_flags(m, 0x30, 'ECS')
        check(q.wait_log(r'\[audtest\] done, errors 0000', 120), 'Not played: audtest (no "done, errors 0000")')
        time.sleep(1)
        no_bad(q)
    os.remove(hdf)
    hz, dur = tone(wav, pitch=True)
    check(abs(hz / NTSC_TONE - 1) <= 0.004, 'Not %.1f Hz: the tone of audtest (%.1f Hz)' % (NTSC_TONE, hz))
    out.append('ECS $30 DisplayFlags $%04X, tone %.1f Hz' % (df, hz))
    # a program record's Agnus at the takeover on a PAL AGA machine
    sub = os.path.join(d, 'record'); os.makedirs(sub, exist_ok=True)
    rec = os.path.join(sub, 'Records')
    with open(rec, 'w') as f: f.write('ntsctest Agnus=NTSC\n')
    hdf = prep_hdf(args, sub, [(nt, 'c/ntsctest'), (rec, 'prefs/env-archive/Records')], ['ntsctest'])
    sh(PY + [os.path.join(BOOT, 'amiga', 'install.py'), hdf])
    with Q.Qemu('ntsc-record', sub, bench_args(hdf), bios=False, console='A') as q:
        m, dl, tk = one(q, 'PAL record')
        aid, vb, eck = int(m.group(1), 16), int(m.group(3)), int(m.group(5))
        check((aid, vb, eck) == (0x23, 50, 709379), 'Not PAL before the takeover: id $%02X, VBlankFrequency %d, EClockFrequency %d' % (aid, vb, eck))
        check(tk.group(1, 2, 4, 5) == ('33', '1', '23', '0'), 'Not the record\'s during VBR 0 and PAL again after the return (%s)' % tk.group(0))
        check(255 <= int(tk.group(3)) <= 262 and 305 <= int(tk.group(6)) <= 312,
              'Not 263 lines during VBR 0 and 313 after the return: highest lines %s and %s' % (tk.group(3), tk.group(6)))
        log = q.log('A')
        said = '[vecs] program record ntsctest (ENV:Records line 1): 1 settings at the takeover'
        check(said in log, 'Not on the console: %r' % said)
        check('[vecs] program record: the values before the takeover back at the return' in log, 'Not on the console: the values back at the return')
        no_bad(q)
    os.remove(hdf)
    out.append('record Agnus=NTSC: $33 during VBR 0, $23 after')
    return '; '.join(out)


DISPAUTO_PHASES = ['every frame, light', 'every frame, heavy', 'automatic, heavy', 'automatic, light', 'every frame, rows',
                   'automatic, rows', 'every second frame, heavy', 'every second frame, light']
AU_UP_US, AU_DOWN_US = 7800 * 1307 >> 10, 3900 * 1307 >> 10    # cart/vecs.c AU_UP, AU_DOWN in us (VIA clocks of 1307/1024 us)


def t_dispauto(args, d):
    """bench/dispauto: Display Updates Automatic (cart/vecs.c render_cur; docs/bootmenu.md "Display Updates Automatic"),
    qemu -icount as test speed. A hires HAM8 screen, per phase the render divisor cell (diag.h D_RENDER_DIV) set and 50
    frames heavy (moved a line each frame: full redraws), rows (19 rows filled each frame) or light (unchanged): Every
    Frame light and heavy, Automatic heavy (from 1: the divisor in effect, D_RENDER_CUR, reaches 2), Automatic light
    (back to 1), Every Frame rows, Automatic rows (from 1 to 2: the renderer's share of the time falls to at most 75 %
    of Every Frame's), Every Second Frame heavy and light. Each phase: its divisor reached (Automatic within 400 frames) and held in all 50 frames (no switch
    back and forth); Automatic heavy's mean render above AU_UP, light's below AU_DOWN; light frames drawn every beam
    frame (renders at least 80 % of the beam frames) with 1, every second (40-60 %) with 2; the renderer's share of the
    time printed for each phase (with Automatic against the fixed divisors)"""
    hdf = prep_hdf(args, d, [(os.path.join(OUT, 'dispauto'), 'c/dispauto')], ['Run >NIL: dispauto'])
    rx = (r'\[dispauto\] ([a-z ,]+): cell (\d+), reached (\d+) after (\d+) frames; over (\d+) frames (\d+) beam frames, '
          r'(\d+) renders of (\d+) us, share (\d+) per mille, divisor other than (\d+) in (\d+) frames')
    with Q.Qemu('dispauto', d, bench_args(hdf) + (['-icount', SPEED_ICOUNT] if SPEED_ICOUNT else []), bios=False, console='A') as q:
        m = q.wait_log(r'\[dispauto\] (done|not run[^\n]*)', 900)
        check(m, 'Not done: dispauto')
        check(m.group(1) == 'done', 'Not run: dispauto (%s)' % m.group(1))
        log = re.sub(r'\[hb\] [^\n]*\n', '', q.log())
        got = {g.group(1): [int(x) for x in g.groups()[1:]] for g in re.finditer(rx, log)}
        check(set(got) == set(DISPAUTO_PHASES), 'Not run: dispauto phases (%s)' % sorted(got))
        res = []
        for ph in DISPAUTO_PHASES:
            cellv, reached, k, win, fr, rn, us, share, want, off = got[ph]
            check(reached == 1, 'Not reached: divisor %d in phase %s within %d frames' % (want, ph, k))
            check(off == 0, 'Not held: divisor %d in phase %s, other in %d of %d frames' % (want, ph, off, win))
            if ph.endswith('light'):
                lo, hi = (0.8, 1.2) if want == 1 else (0.4, 0.6)
                check(fr and lo <= rn / fr <= hi, 'Not drawn every %s frame: phase %s, %d renders in %d beam frames'
                      % ('' if want == 1 else 'second', ph, rn, fr))
            res.append('%s: %s%d us/render, %d renders/%d frames, share %d' % (ph, 'reached after %d frames, ' % k if cellv == 3 else '', us, rn, fr, share))
        check(got['automatic, heavy'][6] > AU_UP_US, "Not heavy: Automatic heavy phase's render %d us, AU_UP %d us" % (got['automatic, heavy'][6], AU_UP_US))
        check(got['automatic, light'][6] < AU_DOWN_US, "Not light: Automatic light phase's render %d us, AU_DOWN %d us" % (got['automatic, light'][6], AU_DOWN_US))
        sf, sa = got['every frame, rows'][7], got['automatic, rows'][7]
        check(sa * 4 <= sf * 3, "Not lowered: the renderer's share with 19 rows a frame, Automatic %d against Every Frame %d per mille" % (sa, sf))
        no_bad(q)
    return '; '.join(res)


def t_copdma(args, d):
    """bench/copdma: copper moves to the blitter and to Paula's audio registers (cart/vecs.c ci_apply), once per chip
    set (qemu -append chipset=ocs, ecs, aga; -icount as test beam). Blit phases (100 new frames each): a copper list
    copies 16 x 8 words at line 64 and clears them at line 192. With COPCON CDANG clear (off) the copper reaches the
    blitter on ECS and AGA, not on OCS ([HRM] hard_c COPCON; hard_2 "Control Register"); with it set (on) on every
    chip set; started by BLTSIZV/BLTSIZH (big) only on ECS and AGA (OCS has no such registers). Where carried out: set
    between samples spanning line 64 and cleared spanning 192 in at least 50 frames each, never elsewhere in a frame,
    every copy right; where not: the buffer never changes. Audio phase: the list moves AUD0LC/LEN/PER/VOL (the CPU
    wrote other values first, the channel's DMA off) and $8201 to DMACON: the cells hold the list's values, AUD0's DMA
    is on, Paula's channel 0 (cart/paula.c, from the diagnostic table) plays by DMA at period 400 and volume 64 within
    the buffer the list set (its end at LC + 512), and its buffer ends come (AUD0 interrupts in 30 frames; their rate
    follows the sound chip's clock, which -icount does not keep: test paula times it). Changed phase: a list whose second move
    the CPU makes a NOP and a move again in turn, after it was carried out: the two moves at line 200 come in each of 100 frames.
    List phase: a list written over
    while COPEN is off is read as it is when COPEN comes on; of 301 moves to COP1LC in a frame the last one counts. BLIT
    interrupt phase: 200 blits with a flag set in the instruction after BLTSIZE: the handler always finds it (cart/vecs.c
    blit_ran, chip.c ir_show). Raise phase: a BLIT interrupt its handler raises again is taken at the handler's end, before the
    program's next instruction, 200 times (cart/cart.S .Lexit); one that is never cleared leaves the program running. Queue phase:
    graphics' QBlit with a node of two blits: its cleanup is done when WaitBlit returns, 300 times (else a node freed there is
    followed later, a jump through old memory)"""
    hdf = prep_hdf(args, d, [(os.path.join(OUT, 'copdma'), 'c/copdma')], ['Run >NIL: copdma'])
    rx = (r'\[copdma\] (\w+): set at line 64 (\d+) times, elsewhere (\d+); cleared at line 192 (\d+) times, elsewhere (\d+); '
          r'across frames (\d+); copies wrong (\d+)')
    ra = (r'\[copdma\] audio: LC \$([0-9A-F]{8}) of \$([0-9A-F]{8}), LEN (\d+), PER (\d+), VOL (\d+), DMACONR \$([0-9A-F]{4}); '
          r'channel 0 mode (\d+), period (\d+), volume (\d+), at \$([0-9A-F]{8}) to \$([0-9A-F]{8}); buffer ends (\d+) in 30 frames')
    out = []
    for chip in ('ocs', 'ecs', 'aga'):
        sub = os.path.join(d, chip)
        os.makedirs(sub, exist_ok=True)
        # qemu -icount as test beam: virtual time, so a host busy with other qemu runs holds no tick back (on the host
        # clock at a load of 70, ticks held back moved the beam past a line between a sample and the next)
        with Q.Qemu('copdma-' + chip, sub, bench_args(hdf) + ['-append', 'chipset=' + chip] + (['-icount', SPEED_ICOUNT] if SPEED_ICOUNT else []),
                    bios=False, console='A') as q:
            check(q.wait_log(r'\[copdma\] done', 240), 'Not done: copdma (%s)' % chip.upper())
            # the heartbeat (cart/vecs.c, every 5 s from the VIA tick) can come in the middle of a line of the program's: taken out
            log = re.sub(r'\[hb\] [^\n]*\n', '', q.log())
            got = {m.group(1): [int(x) for x in m.groups()[1:]] for m in re.finditer(rx, log)}
            check(set(got) == {'off', 'on', 'big'}, 'Not run: copdma phases (%s): %s' % (chip.upper(), sorted(got)))
            want = {'off': chip != 'ocs', 'on': True, 'big': chip != 'ocs'}
            res = []
            for ph, blit in want.items():
                si, so, ci, co, x, wr = got[ph]
                if blit:
                    check(si >= 50 and ci >= 50 and so == 0 and co == 0,
                          'Not at their lines: the copper\'s blits in phase %s (%s): set at 64 %d times, elsewhere %d; cleared at 192 %d, elsewhere %d; across frames %d'
                          % (ph, chip.upper(), si, so, ci, co, x))
                    check(wr == 0, 'Not copied right: the copper\'s blits in phase %s (%s), %d wrong' % (ph, chip.upper(), wr))
                else:
                    check(si + so + ci + co + x == 0, 'Carried out: copper moves to the blitter in phase %s (%s), which the chip set does not let the copper reach (%d changes)'
                          % (ph, chip.upper(), si + so + ci + co + x))
                res.append('%s %s' % (ph, '%d/%d' % (si, ci) if blit else 'none'))
            a = re.search(ra, log)
            check(a, 'Not run: copdma audio phase (%s)' % chip.upper())
            lc, smp, ln, per, vol, dm, mode, cper, cvol, pos, end, ends = (int(v, 16) if i in (0, 1, 5, 9, 10) else int(v) for i, v in enumerate(a.groups()))
            check(lc == smp and ln == 256 and per == 400 and vol == 64,
                  'Not set by the copper: AUD0 cells (%s): LC $%08X of $%08X, LEN %d, PER %d, VOL %d' % (chip.upper(), lc, smp, ln, per, vol))
            check(dm & 0x0201 == 0x0201, 'Not on: AUD0 DMA from the copper\'s DMACON move (%s), DMACONR $%04X' % (chip.upper(), dm))
            check(mode == 1 and cper == 400 and cvol == 64 and end == smp + 512 and smp <= pos <= end,
                  'Not played as the copper set it: Paula channel 0 (%s): mode %d, period %d, volume %d, at $%08X to $%08X (buffer $%08X-$%08X)'
                  % (chip.upper(), mode, cper, cvol, pos, end, smp, smp + 512))
            v = re.search(r'\[copdma\] changed: AUD0LEN (\d+), AUD0PER (\d+) of 100', log)
            check(v, 'Not run: copdma changed phase (%s)' % chip.upper())
            check(v.groups() == ('100', '100'), 'Not carried out: moves of a list read again within its frame, a move shorter or longer (%s): AUD0LEN in %s, AUD0PER in %s of 100 frames (cart/vecs.c ci_go)' % (chip.upper(), *v.groups()))
            check(ends >= 2, 'Not ended: AUD0\'s buffer (%s), %d AUD0 interrupts in 30 frames' % (chip.upper(), ends))
            a = re.search(r'\[copdma\] lists: written while off: old moves (\d+), new (\d+) of 20; last COP1LC of 301: other lists (\d+), its (\d+) of 20', log)
            check(a, 'Not run: copdma list phase (%s)' % chip.upper())
            om, nm, bm, gm = map(int, a.groups())
            check(om == 0 and nm == 20, 'Not read again: a copper list written while COPEN was off (%s): moves of the old list %d, of the new %d of 20 (cart/vecs.c ci_off)' % (chip.upper(), om, nm))
            check(bm == 0 and gm == 20, 'Not the last: COP1LC after 301 copper moves to it (%s): frames on another list %d, on the last one\'s %d of 20 (cart/vecs.c copper_run)' % (chip.upper(), bm, gm))
            a = re.search(r'\[copdma\] BLIT interrupts: before the next instruction (\d+), behind it (\d+), none (\d+) of 200', log)
            check(a, 'Not run: copdma BLIT interrupt phase (%s)' % chip.upper())
            check(a.groups() == ('0', '200', '0'), 'Not behind the instruction after BLTSIZE: BLIT interrupts (%s): %s before it, %s behind, %s none of 200 (cart/vecs.c blit_ran)' % ((chip.upper(),) + a.groups()))
            a = re.search(r'\[copdma\] BBUSY waited for: BLIT taken by then (\d+) of 200', log)
            check(a, 'Not run: copdma BBUSY phase (%s)' % chip.upper())
            check(a.group(1) == '200', 'Not taken by the end of a wait for BBUSY: BLIT interrupts (%s), %s of 200 (cart/chip.c acc_fault_c)' % (chip.upper(), a.group(1)))
            sys.path.insert(0, os.path.join(BOOT, 'bench'))
            winuae_lines('copdma', chip, r'\[copdma\] (?:lists: written while off: old moves \d+, new \d+|BLIT interrupts: [^\n]*)', log)
            a = re.search(r'\[copdma\] raised in its handler: taken at its end (\d+) of 200; never cleared: the program on, (\w+)', log)
            check(a, 'Not run: copdma raise phase (%s)' % chip.upper())
            check(a.groups() == ('200', 'yes'), 'Not taken at the handler\'s end: a BLIT interrupt raised in it (%s): %s of 200; never cleared, the program on: %s (cart/cart.S .Lexit)' % ((chip.upper(),) + a.groups()))
            a = re.search(r'\[copdma\] blit queue: done by WaitBlit\'s return (\d+) of 300', log)
            check(a, 'Not run: copdma queue phase (%s)' % chip.upper())
            check(a.group(1) == '300', 'Not done when WaitBlit returned: a QBlit node (%s), %s of 300 (cart/cart.S .Lexit)' % (chip.upper(), a.group(1)))
            check(q.wait_log(r'SetSwitch on', 60), 'Not reached: Workbench (%s)' % chip.upper())
            time.sleep(2)
            no_bad(q)
            out.append('%s %s, audio %d ends' % (chip.upper(), ' '.join(res), ends))
    return '; '.join(out)


def t_reboot(args, d):
    hdf = prep_hdf(args, d, [(os.path.join(OUT, 'reboot'), 'c/reboot')], ['reboot'])
    with Q.Qemu('reboot', d, rom_args(hdf)) as q:
        check(q.wait_log(r'\[reboot\] calling ColdReboot', 120), 'Not called: ColdReboot')
        # the boot tables lent to fast RAM (cart/vecs.c add_fast_ram, priority -6), written over by bench/reboot.c before
        # the ColdReboot: the second start runs on them only when goaway built them again (vecs.c boot_rebuild)
        lent = re.search(r"\[reboot\] lent boot tables' memory overwritten: \$(\w+), \$(\w+) bytes", q.log())
        check(lent and int(lent.group(2), 16) >= 0x3000, 'Not overwritten: the lent boot tables\' memory list (bench/reboot.c)')
        m = q.wait_log(r'boot #02', 60)
        check(m, 'Not rebooted: no second boot')
        check(q.wait_log(r'\[reboot\] later boot', 120, start=m.start()), 'Not run: reboot on the second boot')
        check(q.wait_log(r'SetSwitch on', 60, start=m.start()), 'Not reached: Workbench after the reboot')
        time.sleep(3)
        no_bad(q)
        check('[bootmenu] menu module' not in q.log(), 'Loaded: menu module without the mouse button')
        # Kickstart's Line-A sites (cart/vecs.c ks_aline): made at each start, their original
        # words put back first at the second (exec runs on its own Line-A handler until vecs_init); a ROM without
        # tests/kssites.py tables (the AROS ROM) has none: 00 made and put back at both starts
        made = re.findall(r'Kickstart writes made Line-A sites: (\S+)', q.log())
        back = re.findall(r'Line-A words put back: (\S+)', q.log())
        import kssites
        if not kssites.table(open(os.path.join(BOOT, 'cart', 'ks.rom'), 'rb').read()):
            check(made[:2] == ['00', '00'] and back[:2] == ['00', '00'], 'Not none at both starts (a ROM without tables): Kickstart Line-A sites %s, put back %s' % (made, back))
            return 'the lent boot tables\' %d bytes written over, second boot reached Workbench, no menu module loaded, no Kickstart Line-A sites (a ROM without tables)' % int(lent.group(2), 16)
        check(len(made) >= 2 and made[0] == made[1] and made[0] not in ('00', '--'), 'Not made at both starts: Kickstart Line-A sites %s' % made)
        check(len(back) >= 2 and back[0] == '00' and back[1] == made[0], 'Not put back at the second start: Line-A words %s (sites %s)' % (back, made))
    return 'the lent boot tables\' %d bytes written over, second boot reached Workbench, no menu module loaded, %d Kickstart Line-A sites made at both starts, put back at the second' % (int(lent.group(2), 16), int(made[0], 16))


def t_keptexec(args, d):
    """The system of --kept: its SetPatch puts modules, an exec.library among them, into RAM and calls ColdReboot; Kickstart's exec
    starts them (cart/vecs.c kept_exec). Its desktop at the start after that and at one more ColdReboot (bench/reboot.c, 60 s
    of the guest after S:User-Startup): each time the cartridge reports the exec patched, ExecBase is that exec's, no alert
    (SetPatch sums the modules again, Alert $01000003) and no more restart than these two. The residents in RAM, read from the
    memory, are in the result. The same with the CPU 68020 chosen: exec's AttnFlags reads changed in RAM too (cart/m68k.c)"""
    if not args.kept: return 'not run (no --kept image)'
    hdf = os.path.join(d, 'kept.hdf')
    clone(args.kept, hdf)
    v = amivol.Volume(hdf)
    try:
        us = v.read('S/User-Startup')
        v.delete('S/User-Startup')
        v.write('S/User-Startup', b'Run >NIL: <NIL: C:Execute S:kept-again\n' + us)
        v.write('S/kept-again', b'Wait 60\nC:kept-reboot 2\n')
        with open(os.path.join(OUT, 'reboot'), 'rb') as f: v.write('C/kept-reboot', f.read())
    finally: v.close()

    def words(q, a, n, size='w'):
        out = q.mon.cmd('x /%dx%s 0x%x' % (n, size, a))
        return [int(x, 16) for l in out.splitlines() if ':' in l for x in l.split(':', 1)[1].split()]

    def text(q, a):
        return bytes(words(q, a, 40, 'b')).split(b'\0')[0].split(b'\r')[0].split(b'\n')[0].decode('latin-1').strip()

    def desktop(q, dd, what, start, before):
        """the screen once it stands still for 10 s below the title bar, before the log's next [reboot] line (before)"""
        path, last, same, t0 = os.path.join(dd, 'desktop.ppm'), None, 0, time.time()
        while same < 2:
            check(time.time() - t0 < 300, 'Not settled: the screen at the %s' % what)
            check(not before or '[reboot] calling' not in q.log()[start:], 'Not settled before the ColdReboot: the screen at the %s' % what)
            time.sleep(5)
            w, h, rgb = q.screendump(path)
            now, n = rgb[3 * w * 16:], Q.colours((w, h, rgb))
            same = same + 1 if now == last and n >= 4 else 0
            last = now
        no_bad(q)
        return n

    def one(tag, cpu):
        dd = os.path.join(d, tag)
        os.makedirs(dd, exist_ok=True)
        img = boot_img()
        if cpu:
            img = os.path.join(dd, 'boot.hda')
            clone(boot_img(), img)
            w = dict(CFG_AUTO)
            w.update({14: cpu, 48: AUTO_ALL & ~0x10000})     # bootcfg.h [14] bits 0-2; autocfg.h AUTO_CPUSEL out
            settings_block(img, w, CFG_VERSION)
        with Q.Qemu(tag, dd, scsi(0, img) + scsi(1, hdf)) as q:
            out = []
            for i, what in ((2, 'start after SetPatch\'s'), (3, 'second start')):
                m = q.wait_log(r'boot #%02d' % i, 240)
                check(m, 'Not started again: boot %d' % i)
                k = q.wait_log(r'\[vecs\] exec kept in RAM at \$([0-9A-Fa-f]+): patched[^\n]*\n', 30, start=m.start())
                check(k and 'not found' not in k.group(0), 'Not patched: the exec kept in RAM (boot %d)' % i)
                n = desktop(q, dd, what, m.start(), i == 2)
                out.append(n)
                if cpu: check(q.wait_log(r'exec reads the real AttnFlags at ', 1, start=m.start()), 'Not set: the CPU of the CPU Options (boot %d)' % i)
                eb = words(q, 4, 1)[0]
                name = words(q, eb + 10, 1)[0]
                check(text(q, name) == 'exec.library' and name < 0xF00000, 'Not the kept exec: ExecBase $%08X, its name at $%08X' % (eb, name))
                ver = '%d.%d' % tuple(words(q, eb + 20, 2, 'h'))
            res, p = [], words(q, eb + 300, 1)[0]
            for _ in range(400):
                x = words(q, p, 1)[0]
                if not x: break
                if x & 0x80000000: p = x & 0x7FFFFFFF; continue
                p += 4
                if x < 0xF00000:
                    ids = words(q, x + 18, 1)[0]
                    res.append(text(q, ids) if ids else '$%X' % x)
            check(q.wait_log(r'\[reboot\] later boot', 120, start=m.start()), 'Not reached: 60 s after the last start')
            no_bad(q)
            check('boot #04' not in q.log(), 'Restarted once more than asked')
        return out, ver, res

    a, b = side_by_side([lambda: one('keptexec', 0), lambda: one('keptexec-020', 4)])
    check(a[1:] == b[1:], 'Not the same modules with the CPU 68020: %s, %s' % (a[1:], b[1:]))
    return 'desktop at both starts (%d and %d colours; CPU 68020: %d and %d) on exec.library %s in RAM, no alert; residents in RAM: %s' % (*a[0], *b[0], a[1], '; '.join(a[2]))


def winuae_pictures(prog, chip, shots):
    """pictures of a bench program, [(file, WinUAE's name of it, how bench/winref.py compare reads it)], against WinUAE's of the
    same frames (tests/ref/winuae, bench/winref.py): every pixel but those that the table there leaves out, with the reason"""
    import winref
    for p, name, how in shots:
        bad, n = winref.compare(p, prog, chip, name, **how)
        check(not bad and n > 70000, 'Not as in WinUAE: %s, %d of %d pixels (%s)' % (os.path.basename(p)[:-4], len(bad), n, 'first X %d Y %d, lores x %d, line %d: WinUAE %s, here %s' % bad[0] if bad else 'too few compared'))


def winuae_lines(prog, chip, rx, log):
    """what rx finds in a bench program's lines, against the lines of the same program in WinUAE (tests/ref/winuae)"""
    import winref
    want, got = (re.findall(rx, x) for x in ('\n'.join(winref.lines(prog, chip)) + '\n', log))
    check(want and got == want, 'Not as in WinUAE: %s (%s): %s, WinUAE %s' % (prog, chip, got, want))


def t_sprites(args, d):
    import re
    sys.path.insert(0, os.path.join(BOOT, 'bench'))
    import check_sprtest as C
    hdf = prep_hdf(args, d, [(os.path.join(OUT, 'sprtest'), 'c/sprtest')], ['Run >NIL: sprtest'])
    shots, clx, ovl, judge = [], {}, {}, []

    overlay = lambda on: overlay_key(q, on)
    with Q.Qemu('sprites', d, bench_args(hdf), bios=False, console='A') as q:
        check(q.wait_log(r'\[sprtest\] start', 150), 'Not started: sprtest')
        for ph in (1, 2, 3, 4, 5):
            m = q.wait_log(r'\[sprtest\] phase %d (ready clxdat ([0-9a-f]{4})|skipped)' % ph, 60)
            check(m, 'Not reached: sprtest phase %d' % ph)
            if 'skipped' in m.group(1): continue
            time.sleep(0.5)
            p = os.path.join(d, 'phase%d.ppm' % ph)
            img = q.screendump(p)
            shots.append((ph, p, img[1] - OVL_H if ph in (3, 4) else None))
            judge.append((p, str(ph), dict(rows=shots[-1][2])))
            clx[ph] = [int(m.group(2), 16)]
            if ph in (3, 4): ovl[ph] = overlay_text(img)
            if ph == 1:
                m = q.wait_log(r'\[sprtest\] phase 1 clxcon 1082 clxdat ([0-9a-f]{4})', 30)
                check(m, 'Not printed: CLXDAT with CLXCON $1082')
                clx[1].append(int(m.group(1), 16))
            if ph == 2: overlay(True)          # shown for phases 3 and 4 (each held 3 s after its ready)
            if ph == 4:
                overlay(False)
                time.sleep(1)
                p = os.path.join(d, 'phase4-off.ppm')
                q.screendump(p)
                shots.append((4, p, None))
        check(q.wait_log(r'\[sprtest\] done', 60), 'Not completed: sprtest')
        no_bad(q)
        log = q.log()
    for ph, p, rows in shots:
        bad, n = C.check(p, ph, rows)
        if bad:
            raise Fail('Not matched: %s, %d of %d pixels (first x %d y %d colour %d want %s got %s)' % ((os.path.basename(p)[:-4], len(bad), n) + bad[0][:2] + bad[0][4:]))
        want = C.expected_clx(ph)
        check(clx[ph] == want, 'Not matched: phase %d CLXDAT %s (expected %s)' % (ph, ' '.join('%04x' % v for v in clx[ph]), ' '.join('%04x' % v for v in want)))
    winuae_pictures('sprtest', 'aga', judge)
    winuae_lines('sprtest', 'aga', r'\[sprtest\] (phase \d (?:ready|clxcon \w+) clxdat \w{4})', log)
    for ph, text in ovl.items():
        m = OVL_RX.match(text)
        check(m, 'Not read: status overlay line in phase %d (%r)' % (ph, text))
        rend, us = int(m.group(2)), int(m.group(3))
        check(40 <= rend <= 50, 'Not in range: overlay renders per second %d in phase %d (40-50)' % (rend, ph))
        check(0 < us < 20000, 'Not in range: overlay render time %d us in phase %d' % (us, ph))
    return '%s: every pixel (with the overlay: above it) and CLXDAT as expected and as in WinUAE; overlay %s' % (
        ','.join(os.path.basename(p)[:-4] for ph, p, r in shots), '; '.join('phase %d "%s"' % (ph, ' '.join(t.split())) for ph, t in ovl.items()))


def t_shres(args, d):
    """bench/shrtest (super-hires) once on the ECS chip set (qemu -append chipset=ecs: cart/vecs.c bootinfo)
    and once on the AGA chip set: every pixel of the Mac screen of each phase and the CLXDAT values against
    bench/check_shrtest.py's model"""
    sys.path.insert(0, os.path.join(BOOT, 'bench'))
    import check_shrtest as C
    hdf = prep_hdf(args, d, [(os.path.join(OUT, 'shrtest'), 'c/shrtest')], ['Run >NIL: shrtest'])
    notes = []
    for chip in ('ecs', 'aga'):
        aga = chip == 'aga'
        sub = os.path.join(d, chip)
        shots, clx = [], {}
        with Q.Qemu('shres-' + chip, sub, bench_args(hdf) + ['-append', 'chipset=' + chip], bios=False, console='A') as q:
            m = q.wait_log(r'\[shrtest\] start (\w+)', 150)
            check(m, 'Not started: shrtest (%s)' % chip)
            check(m.group(1) == chip, 'Not presented: chip set %s (shrtest found %s)' % (chip, m.group(1)))
            for ph in C.PHASES[aga]:
                m = q.wait_log(r'\[shrtest\] phase %d ready clxdat ([0-9a-f]{4})' % ph, 90)
                check(m, 'Not reached: shrtest phase %d (%s)' % (ph, chip))
                time.sleep(0.7)
                p = os.path.join(sub, 'phase%d.ppm' % ph)
                q.screendump(p)
                shots.append((ph, p))
                clx[ph] = [int(m.group(1), 16)]
                if ph == 2:
                    m = q.wait_log(r'\[shrtest\] phase 2 clxcon 1041 clxdat ([0-9a-f]{4})', 30)
                    check(m, 'Not printed: CLXDAT with CLXCON $1041 (%s)' % chip)
                    clx[2].append(int(m.group(1), 16))
            check(q.wait_log(r'\[shrtest\] done', 60), 'Not completed: shrtest (%s)' % chip)
            no_bad(q)
            log = q.log()
        for ph, p in shots:
            bad, n = C.check(p, aga, ph)
            if bad:
                raise Fail('Not matched: %s phase %d, %d of %d pixels (first X %d Y %d want %s got %s)' % ((chip, ph, len(bad), n) + bad[0]))
            want = C.expected_clx(ph, aga)
            check(clx[ph] == want, 'Not matched: %s phase %d CLXDAT %s (expected %s)' % (chip, ph, ' '.join('%04x' % v for v in clx[ph]), ' '.join('%04x' % v for v in want)))
        size = {ph: C.geometry(ph)[:2] for ph, _ in shots}         # the window's first position, its super-hires pixels
        winuae_pictures('shrtest', chip, [(p, str(ph), dict(hs=size[ph][0], width=size[ph][1] // 4, step=2 if size[ph][1] > 640 else 1, half=True, rgb332=not aga)) for ph, p in shots])
        winuae_lines('shrtest', chip, r'\[shrtest\] (phase \d (?:ready|clxcon \w+) clxdat \w{4})', log)
        notes.append('%s phases %s' % (chip.upper(), ','.join(str(ph) for ph, _ in shots)))
    return '%s: every pixel and CLXDAT as expected and as in WinUAE' % '; '.join(notes)


HAM_DEPTHS = (8, 24)
SHRGFX_PENS = ((0x50A, 0xFA0, 0x0F5, 0xA5F), (0xA0F, 0x5F0, 0xF55, 0x0AA))     # bench/shrgfx.c pens


def t_ham(args, d):
    """bench/agatest, once per depth of the Mac's screen (HAM_DEPTHS, side by side): phase 1 lores 256 colours, 2 HAM8, both
    with a 64-pixel sprite and BPLAM from line 128 in phase 1, 3 Extra Half-Brite, 4 HAM6, 5 phase 1 with the odd
    planes scrolled 20 pixels, 6 a fetch started off the 64-pixel grid with scrolls of 40 and 56, 7 phase 1
    with its display registers set below the picture, for the frame after, 8 phase 5 with a DDFSTOP past the line's end; every pixel of
    each phase as bench/check_agatest.py computes it. 8 bits: the HAM phases through the RGB332 colour table (cart/vecs.c
    ham_line, a byte a pixel), 24 bits: exact"""
    hdf = prep_hdf(args, d, [(os.path.join(OUT, 'agatest'), 'c/agatest')], ['Run >NIL: agatest'])
    res = {}
    def one(dep):
        try:
            b = os.path.join(d, 'd%d' % dep); os.makedirs(b, exist_ok=True)
            h = os.path.join(b, 'wb.hdf'); clone(hdf, h)
            with Q.Qemu('ham%d' % dep, b, ['-kernel', os.path.join(OUT, 'vecs.elf'), '-g', '640x480x%d' % dep] + rom_args(h), bios=False, console='A') as q:
                for ph in range(1, 9):
                    check(q.wait_log(r'\[agatest\] phase %d ready' % ph, 150 if ph == 1 else 60), 'Not reached: agatest phase %d at %d bits' % (ph, dep))
                    time.sleep(1.0)
                    p = os.path.join(b, 'phase%d.ppm' % ph)
                    q.screendump(p)
                    r = subprocess.run(PY + [os.path.join(BOOT, 'bench', 'check_agatest.py'), p, str(ph), 'rgb332' if dep == 8 and ph in (2, 4) else 'exact'], capture_output=True, text=True)
                    m = re.search(r': (\d+)/(\d+) pixels differ', r.stdout)
                    check(m and m.group(1) == '0' and int(m.group(2)) > 100000, 'Not matched: phase %d at %d bits: %s' % (ph, dep, ' '.join((r.stdout + r.stderr).split())[:300]))
                no_bad(q)
        except Exception as e: res[dep] = e
    ts = [threading.Thread(target=one, args=(dep,)) for dep in HAM_DEPTHS]
    for t in ts: t.start()
    for t in ts: t.join()
    for dep in HAM_DEPTHS:
        if dep in res: raise res[dep]
    sys.path.insert(0, os.path.join(BOOT, 'bench'))
    import winref
    winuae_pictures('agatest', 'aga', [(os.path.join(d, 'd24', 'phase%d.ppm' % ph), str(ph), winref.AGATEST.get(ph, {})) for ph in range(1, 9)])
    return 'phases 1-8 (256 colours, HAM8, EHB, HAM6, scrolled, fetch off the grid, registers set below the picture, DDFSTOP never met) at %s bits: every pixel as expected' % ' and '.join(map(str, HAM_DEPTHS))


def t_shrgfx(args, d):
    """bench/shrgfx on the ECS chip set (qemu -append chipset=ecs): a 640 x 256 super-hires screen of 2 planes opened
    through intuition, its pens set with graphics.library SetRGB4 (two phases); every pixel of the Mac screen against
    the pen of its bitmap pixel (bench/shrgfx.c: the pattern of bench/shrtest), shown 1:1 on the 640 columns and the
    256 lines on the 480 rows (bench/check_shrtest.py screen), through the RGB332 colour table. The pens' guns are 0, 5,
    10 or 15, which ECS Denise's two bits a gun show as they are. graphics.library loads the registers in Denise's
    super-hires encoding: 40.063 with its own _scramble_colors, 40.068's AA build, which has none, with the cartridge's
    (cart/vecs.c patch_shrpoke, cart.S shr_scramble, shr_half)"""
    sys.path.insert(0, os.path.join(BOOT, 'bench'))
    import check_shrtest as C
    hdf = prep_hdf(args, d, [(os.path.join(OUT, 'shrgfx'), 'c/shrgfx')], ['Run >NIL: shrgfx'])
    shots = []
    with Q.Qemu('shrgfx', d, bench_args(hdf) + ['-append', 'chipset=ecs'], bios=False, console='A') as q:
        m = q.wait_log(r'\[shrgfx\] start chiprev (\w+) modes (\w+) dwidth (\d+) dheight (\d+)', 150)
        check(m, 'Not started: shrgfx (%s)' % ((q.wait_log(r'\[shrgfx\] failed: [^\n]*', 1) or [''])[0] or 'no line'))
        start = m.group(0)
        check(int(m.group(1), 16) & 0x10 == 0, 'Not presented: ECS (graphics found Lisa, %s)' % start)
        check((int(m.group(3)), int(m.group(4))) == (640, 256), 'Not opened: a 640 x 256 view (%s)' % start)
        for ph in (1, 2):
            check(q.wait_log(r'\[shrgfx\] phase %d ready' % ph, 60), 'Not reached: shrgfx phase %d' % ph)
            time.sleep(0.7)
            p = os.path.join(d, 'phase%d.ppm' % ph)
            q.screendump(p)
            shots.append((ph, p))
        check(q.wait_log(r'\[shrgfx\] done', 60), 'Not completed: shrgfx')
        cart = bool(q.wait_log(r'super-hires colours: encoded by the cartridge', 1))
        no_bad(q)
    for ph, p in shots:
        b = open(p, 'rb').read()
        parts = b.split(b'\n', 3)
        w, h = map(int, parts[1].split())
        px = parts[3]
        check(w == 640, 'Not 640 columns: the Mac screen %dx%d' % (w, h))
        cols = [C.rgb332(C.rgb12(c)) for c in SHRGFX_PENS[ph - 1]]
        bad, n = [], 0
        for y in range(256):
            want = [cols[((((x >> 2) + 41 * (y >> 3)) & 255) >> (2 * (x & 3))) & 3] for x in range(w)]
            for Y in range(y * h // 256, (y + 1) * h // 256):
                o = Y * w * 3
                for X in range(w):
                    got = (px[o + 3 * X], px[o + 3 * X + 1], px[o + 3 * X + 2])
                    n += 1
                    if got != want[X]:
                        bad.append((X, Y, want[X], got))
        if bad:
            raise Fail('Not matched: phase %d, %d of %d pixels (first X %d Y %d want %s got %s)' % ((ph, len(bad), n) + bad[0]))
    return 'ECS, encoded by %s: phases 1,2 every pixel the pen set (%s)' % (
        'the cartridge (patch_shrpoke)' if cart else 'graphics.library', start.split('] ', 1)[1])


def release_image(args, d):
    """make RELEASE=1 (binaries and Mac.card) and its single image of the test volume, trace scan clean"""
    rel = os.path.join(OUT, 'release')
    with BUILD_LOCK:
        sh(['make', '-s', '-C', BOOT, '-j8', 'RELEASE=1', 'all', 'p96'])
    hdf = prep_hdf(args, d, card=os.path.join(rel, 'p96', 'Mac.card'))
    img = os.path.join(d, 'HD0_512-single.hda')
    with BUILD_LOCK:
        scan = sh(['make', '-s', '-C', BOOT, 'RELEASE=1', 'single', 'AMIGA_PART=' + hdf, 'SINGLE=' + img])
    check('clean' in scan, 'Not scanned: release image')
    os.remove(hdf)
    chip_block(img)
    return img


def t_release(args, d):
    img = release_image(args, d)
    with Q.Qemu('release', d, scsi(0, img)) as q:
        time.sleep(45)
        note = screen_check(args, q, d, 'release')
        text = (q.log('A') + q.log('B')).strip()
        check(not text, 'Not silent: serial output %r' % text[:80])
    return 'trace scan clean, no serial output, ' + note


# ---- the image tool (aosmac/aosmac.py)
AOSMAC = os.path.join(os.path.dirname(BOOT), 'aosmac', 'aosmac.py')
P96_DRAWER = os.environ.get('P96_INSTALL', '/Volumes/osport/resources/soft/amigaos/m68k/Picasso96-2.0/Picasso96Install')
# LHa for UNIX (tests/build_lha.sh), one build per host architecture: it makes the test's LhA archive (the host's
# Homebrew lha is Lhasa, which makes none)
LHA = os.environ.get('LHA', '/Volumes/osport/common/lha%s/bin/lha' % ('-arm64' if platform.machine() == 'arm64' else ''))
AROS_FILES = [os.path.join(BOOT, 'rom', 'aros', n) for n in ('aros-rom.bin', 'aros-ext.bin')]
# the programs the image build once called or could call: none may be needed (aosmac.py: everything in process)
BARE_PATH = '/usr/bin:/bin'
NOT_NEEDED = ('hformat', 'hcopy', 'hmount', 'xdftool', 'icontool', 'm68k-elf-objdump', 'lha')
BARE_ENV = {'PATH': BARE_PATH, 'XDFTOOL': '/nonexistent/xdftool', 'ICONTOOL': '/nonexistent/icontool'}
ROM_WIN = 32           # rom_blocks_in: the bytes compared at each probe


# AOSMAC=<executable>: the test runs that executable of aosmac/freeze.py (aosmac/README.md "Executables") instead
# of the source, and checks its image against the source's
AOSMAC_EXE = os.environ.get('AOSMAC')
# AOSMAC_IMAGE=<image>: an image made elsewhere from the reference Kickstart, wb31.hdf and the Picasso96 drawer (the
# Linux executable's, made in a linux/amd64 container: aosmac/README.md "Executables"); it must equal the drawer
# image by imgcmp.py and is the image booted (qemu's snapshot=on leaves the file as it is)
AOSMAC_IMAGE = os.environ.get('AOSMAC_IMAGE')


def aosmac(d, args, env=None, source=False):
    """the tool: the executable AOSMAC_EXE, else (or with source) the source under the amitools venv's python;
    (exit status, output)"""
    e = dict(BARE_ENV, HOME=d) if env == 'bare' else None
    tool = [VENV_PY, '-I', AOSMAC] if source or not AOSMAC_EXE else [AOSMAC_EXE]
    r = subprocess.run(tool + ['build'] + args, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                       text=True, env=e)
    return r.returncode, r.stdout


def aosmac_image(d, sub, args, env=None, source=False):
    out = os.path.join(d, sub)
    os.makedirs(out, exist_ok=True)
    rc, text = aosmac(d, args + ['--to', out, '--replace'], env, source)
    with open(os.path.join(d, sub + '.txt'), 'w') as f: f.write(text)
    check(rc == 0, 'Not built: image %s (aosmac exit %d: %s)' % (sub, rc, text.strip()[-300:]))
    return os.path.join(out, 'HD00_512.hda'), text


def rom_blocks_in(image, rom_path):
    """the 4 KB blocks of the ROM file found anywhere in the image file, as [(ROM offset, image offset)]; blocks
    that are one byte value repeated left out. A block at image offset X covers the whole window of ROM_WIN bytes
    at the multiple of 2048 in [X, X + 2048), so the image is probed there only: each such window that is not one
    byte value is looked up among the ROM's windows at every offset, and each hit confirmed on the whole block."""
    rom = open(rom_path, 'rb').read()
    flat = lambda b: b.count(b[:1]) == len(b)
    blocks = [o for o in range(0, len(rom), 4096) if not flat(rom[o:o + 4096])]
    at = {}
    for o in blocks:
        for r in range(o, o + 4096 - ROM_WIN + 1):
            w = rom[r:r + ROM_WIN]
            if not flat(w): at.setdefault(w, []).append(r)
    img = open(image, 'rb').read()
    found = set()
    for p in range(0, len(img) - ROM_WIN + 1, 2048):
        for r in at.get(img[p:p + ROM_WIN], ()):
            o = r - r % 4096
            x = p - (r - o)
            if x >= 0 and img[x:x + 4096] == rom[o:o + 4096]: found.add((o, x))
    return sorted(found)


def payload_rom_size(image):
    """the ROM size stage 2 is given in the image's payload (stage2.S header +24: 512 KB = the Kickstart at
    $F80000 alone; 1 MB = an extension image after it, which stage 2 maps at $E00000, stage2.c)"""
    with open(image, 'rb') as f:
        for i in range(1, 64):
            f.seek(i * 512)
            e = f.read(512)
            if e[:2] != b'PM': break
            if e[48:61] == b'AOS31_Payload':
                f.seek(struct.unpack_from('>I', e, 8)[0] * 512)
                return struct.unpack_from('>I', f.read(64), 24)[0]
    raise Fail('Not found: the AOS31_Payload partition of %s' % image)


OWN_NAME = 'Kitchen Table'


def own_volume(src, dst):
    """a volume with a layout, a startup and a name that no code of the port knows, made of the files of src: no Storage, no System, no
    DEVS:DOSDrivers and DEVS:Monitors, so nothing that the install scripts make icons and entries from, and no version.library in Libs"""
    code = '''import sys; sys.path.insert(0, sys.argv[1]); import amivol
amivol.repack(sys.argv[2], sys.argv[3], sys.argv[4], 12)
with amivol.Volume(sys.argv[3]) as v:
    for p in ('Storage', 'Devs/DOSDrivers', 'Devs/Monitors', 'System', 'Expansion', 'Libs/Picasso96', 'Prefs/Env-Archive/Picasso96'):
        if v.exists(p): v.delete(p, all=True)
    for p in ('System.info', 'Storage.info', 'Expansion.info', 'Libs/version.library', 'S/User-Startup'): v.delete(p)
    v.makedir('Drawer of mine')
    v.replace('S/Startup-Sequence', sys.stdin.buffer.read())'''
    startup = ('C:SetPatch QUIET\nC:MakeDir RAM:T RAM:ENV RAM:Clipboards\nC:Assign ENV: RAM:ENV\nC:Assign T: RAM:T\nC:Assign CLIPS: RAM:Clipboards\nC:Assign REXX: S:\n'
               'IF EXISTS DEVS:Monitors/Mac\n  DEVS:Monitors/Mac\nEndIF\nC:IPrefs\nC:LoadWB\nEndCLI >NIL:\n')
    r = subprocess.run([VENV_PY, '-I', '-c', code, BOOT, src, dst, OWN_NAME], input=startup.encode(), stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    check(r.returncode == 0, 'Not made: %s (%s)' % (dst, r.stdout.decode()[-300:]))


def aosmac_any(d, ks, wb31, base):
    """the tool on volumes that it knows nothing of: an empty one, one of the size of a floppy disk, one with a version.library of a later system and own_volume, each built, with a
    line for what keeps it from working; the last one boots to its Workbench on the Mac display"""
    notes = {'empty': 'Note: no S/Startup-Sequence on ', 'small': 'Note: the partition gets ', 'later': 'is version 47.2 and the Kickstart ', 'own': 'Note: no file in S on '}
    empty, small, later, own = (os.path.join(d, n + '.hdf') for n in notes)
    sh([XDF, empty, 'create', 'size=4Mi', '+', 'format', 'Empty', 'ffs'])
    sh([XDF, small, 'create', 'size=880Ki', '+', 'format', 'Small', 'ofs'])
    clone(wb31, later)
    lib = os.path.join(d, 'version.library')
    with open(lib, 'wb') as f: f.write(b'\0\0\x03\xf3$VER: version.library 47.2 (1.1.2021)\0')
    sh([XDF, later, 'delete', 'Libs/version.library', '+', 'write', lib, 'Libs/version.library'])
    own_volume(wb31, own)
    for n, p in zip(notes, (empty, small, later, own)):
        img, text = aosmac_image(d, 'any-' + n, ['--kickstart', ks, '--hdf', p] + (['--p96', P96_DRAWER] if n == 'own' else []))
        check(notes[n] in text and 'Note: ' in text, 'Not said: "%s" for the volume %s (%s)' % (notes[n], n, text[-400:]))
        have = ex_list(first_volume(img, os.path.join(d, 'v.hdf')))['files']
        miss = [f for f in ('C/ShutDown', 'Shut Down.info', 'L/MacFileSystem', 'Devs/DOSDrivers/CD0', 'Devs/DOSDrivers/CD0.info', 'Tools/Floppy') if f.lower() not in have]
        check(not miss, 'Not on the volume %s: %s' % (n, ', '.join(miss)))
        if n != 'own': os.remove(img)
    os.remove(os.path.join(d, 'v.hdf')); os.remove(later)
    sd = os.path.join(d, 'own'); os.makedirs(sd, exist_ok=True)
    with Q.Qemu('aosmac-own', sd, scsi(0, img)) as q: wait_text(q, sd, OWN_NAME, 240, text_on)
    os.remove(img)
    return len(notes)


NO_TABLES = '293beea59d7de4caab3e07223d66e844ad5268eb06a04f405b523a0a1543d64c'     # a Kickstart of the ROM collection without write tables (tests/kssites.py)


def aosmac_kick(d, ks, wb31):
    """what the tool takes as a Kickstart: cart/ks.rom with its bytes swapped, at the end of a larger file, and encrypted with a rom.key beside it, each
    the same image as the plain file; refused, each with its reason: damaged, linked for another address, without a start of an extension, encrypted
    without a key; and one that the cartridge has no write tables for: noted, and it boots to its Workbench with Picasso96 (on the chip set display it
    does not yet: the screen stays grey)"""
    import kickstarts
    with open(ks, 'rb') as f: rom = f.read()
    at = os.path.join(d, 'kick'); os.makedirs(os.path.join(at, 'key'), exist_ok=True)
    def put(name, data):
        with open(os.path.join(at, name), 'wb') as f: f.write(data)
        return os.path.join(at, name)
    key = random.Random(1).randbytes(2069)
    crypt = b'AMIROMTYPE1' + bytes(a ^ b for a, b in zip(rom, key * 254))
    put('key/rom.key', key)
    for name, data in (('swapped', kickstarts.swapped(rom)), ('behind', bytes(0x80000) + rom), ('key/crypted', crypt)):
        got = kickstarts.base(put(name, data))
        check(got == (rom, kickstarts.base(ks)[1]), 'Not taken as the plain file: the Kickstart %s (%s)' % (name, got[1]))
    broken, linked, bare = bytearray(rom), bytearray(rom), bytearray(rom)
    broken[0x40000] ^= 0x10
    struct.pack_into('>I', linked, 4, 0x002000D2)
    bare[:0x440] = bare[:0x440].replace(bytes.fromhex('43f900f00000'), bytes.fromhex('43f900f00002'))
    for name, data, why in (('broken', bytes(broken), 'damaged: its checksum is wrong'), ('linked', kick_sum(linked), 'linked for $002000D2'),
                            ('bare', kick_sum(bare), 'starts no extension at $F00000'), ('crypted', crypt, 'without a rom.key')):
        rc, text = aosmac(d, ['--kickstart', put(name, data), '--hdf', wb31, '--to', d])
        check(rc == 1 and text.startswith('Not accepted: ') and why in text, 'Not refused: a Kickstart, %s (exit %d: %s)' % (name, rc, text.strip()[-200:]))
    img, text = aosmac_image(d, 'kick-other', ['--kickstart', put('other', kick_dump(NO_TABLES)), '--hdf', wb31, '--p96', P96_DRAWER])
    check(kickstarts.FAST in text, 'Not noted: a Kickstart without write tables (%s)' % text[-400:])
    sd = os.path.join(d, 'kick-other')
    with Q.Qemu('aosmac-kick', sd, scsi(0, img)) as q: wait_text(q, sd, sh([XDF, wb31, 'list']).split()[0], 240, text_on)
    os.remove(img); shutil.rmtree(at)


def res_modules(q, d):
    """{name: (version, address)} of exec's ResModules in the running machine: a table of the RomTags' addresses, an entry with bit 31 the address of the next
    table, 0 its end (exec/execbase.i, ResModules $12C; exec/resident.h, RT_VERSION 11, RT_NAME 14)"""
    count = [0]

    def read(a, size):
        count[0] += 1
        p = os.path.join(d, 'mem%d.bin' % count[0])
        said = q.mon.cmd('memsave 0x%x %d "%s"' % (a, size, p))
        check(os.path.exists(p) and os.path.getsize(p) == size, 'Not read: %d bytes at $%08X (%s)' % (size, a, said.strip()))
        with open(p, 'rb') as f: return f.read()
    long = lambda a: struct.unpack('>I', read(a, 4))[0]
    q.mon.cmd('stop')
    ex = long(4)
    check(long(ex + 0x26) == ex ^ 0xFFFFFFFF, 'Not read: ExecBase $%08x (ChkBase)' % ex)
    out, at, n = {}, long(ex + 0x12C), 0
    while (tag := long(at)) and n < 500:
        n += 1
        if tag >> 31: at = tag & 0x7FFFFFFF; continue
        t = read(tag, 26)
        check(t[:2] == b'\x4a\xfc' and struct.unpack('>I', t[2:6])[0] == tag, 'Not a RomTag: $%08X in ResModules' % tag)
        name = read(struct.unpack('>I', t[14:18])[0], 40).split(b'\0')[0].decode('latin-1')
        out[name], at = (t[11], tag), at + 4
    return out


def t_romedit(args, d):
    """romedit.py: tests/romedittest.py; and a Kickstart edited by aosmac.py edit (ramdrive.device off, a library replaced by itself with another version, a
    module added), in an image of the tool, to the Workbench: ResModules in memory without the first, with the second's version, with the third"""
    r = subprocess.run([VENV_PY, '-I', os.path.join(HERE, 'romedittest.py')], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    with open(os.path.join(d, 'romedittest.txt'), 'w') as f: f.write(r.stdout)
    check(r.returncode == 0, 'Not passed: romedittest.py (%s)' % '; '.join(l for l in r.stdout.splitlines() if l.startswith(('FAIL', 'failed'))))
    import romedit, romedittest
    wb31, ks = os.path.join(os.path.dirname(os.path.abspath(args.hdf)), 'wb31.hdf'), os.path.join(BOOT, 'cart', 'ks.rom')
    off, other, new, at = 'ramdrive.device', 'mathieeesingbas.library', 'reed', lambda n: os.path.join(d, n)
    k = romedit.opened(ks)
    was = k.module(other).version
    k.change(other, 'version', was + 7)
    for n, data in (('other.module', k.extract(other).data), ('new.module', romedittest.tiny(new))):
        with open(at(n), 'wb') as f: f.write(data)
    r = subprocess.run([VENV_PY, '-I', AOSMAC, 'edit', ks, '--off', off, '--exchange', other, at('other.module'), '--add', at('new.module'), '--to', at('edited.rom'), '--replace'],
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    check(r.returncode == 0, 'Not edited: the Kickstart (exit %d: %s)' % (r.returncode, r.stdout.strip()[-300:]))
    with BUILD_LOCK:
        sh(['make', '-s', '-C', BOOT, '-j8', 'RELEASE=1', 'parts'])
    seen = {}
    for name, rom in (('plain', ks), ('edited', at('edited.rom'))):
        img, _ = aosmac_image(d, name, ['--kickstart', rom, '--hdf', wb31, '--p96', P96_DRAWER])
        sd = os.path.join(d, name)
        with Q.Qemu('romedit-' + name, sd, scsi(0, img)) as q:
            wait_text(q, sd, sh([XDF, wb31, 'list']).split()[0], 240, text_on)
            seen[name] = res_modules(q, sd)
        os.remove(img)
    a, b = seen['plain'], seen['edited']
    check(off in a and new not in a and a[other][0] == was, 'Not as in the ROM: ResModules with the Kickstart as it is (%s)' % sorted(a))
    check(off not in b, 'Not off: %s, in ResModules' % off)
    check(b.get(other, (0,))[0] == was + 7, 'Not replaced: %s in ResModules (%s, not version %d)' % (other, b.get(other), was + 7))
    check(new in b and 0xF80000 <= b[new][1] < 0x1000000, 'Not added: %s in ResModules' % new)
    check(set(a) - {off} == set(b) - {new}, 'Not the same otherwise: ResModules (%s)' % sorted(set(a) ^ set(b)))
    return 'romedittest.py passed; the edited Kickstart starts to the Workbench, ResModules in memory: %d modules, %s off, %s version %d (was %d), %s at $%06X' % (len(b), off, other, was + 7, was, new, b[new][1])


def t_aosmac(args, d):
    """the image tool (aosmac/aosmac.py) from the source on the RELEASE=1 parts: the reference Kickstart, the test
    volume without Picasso96 (wb31.hdf beside --hdf) and Picasso96 2.0 as its drawer, as an LhA archive made by LHa
    for UNIX, and again as the drawer with only /usr/bin:/bin on PATH and XDFTOOL, ICONTOOL naming missing files:
    the three images equal by imgcmp.py; the AROS ROM image (no --kickstart, no --p96); the messages of a wrong
    ROM, a file that is no AmigaDOS volume, a Picasso96 drawer without rtg.library and Picasso96 without a volume; hard drives without --hdf, with no
    partition and with Work alone; volumes that no code knows (aosmac_any); Kickstarts by their content (aosmac_kick); no 4 KB block of the AROS ROM
    in the Kickstart image or in make's out/HD00_512.hda, none of the Kickstart in the AROS image, the payload's
    ROM 512 KB (nothing at $E00000) with the Kickstart, 1 MB with the AROS ROM; the Kickstart image boots to
    Workbench (screen against tests/ref/aosmac) with no serial output. With AOSMAC=<executable> the executable
    makes every image and gives every message, and its drawer image equals the source's by imgcmp.py. With
    AOSMAC_IMAGE=<image> that image equals the drawer image by imgcmp.py and boots in its place"""
    wb31 = os.path.join(os.path.dirname(os.path.abspath(args.hdf)), 'wb31.hdf')
    check(os.path.exists(wb31), 'Not found: %s (the test volume without Picasso96, docs/tests.md "Test volume")' % wb31)
    import kssites
    check(set(kssites.TABLES) == set(PIN.KS_ROMS), 'Not the ROMs of tests/pins.py KS_ROMS: kssites.py TABLES')
    ks = os.path.join(BOOT, 'cart', 'ks.rom')
    for n in NOT_NEEDED:
        check(not shutil.which(n, path=BARE_PATH), 'Not bare: %s is on %s' % (n, BARE_PATH))
    check(os.path.exists(LHA), 'Not found: %s (tests/build_lha.sh)' % LHA)
    check(not AOSMAC_EXE or os.access(AOSMAC_EXE, os.X_OK), 'Not found: AOSMAC=%s (an executable of aosmac/freeze.py)' % AOSMAC_EXE)
    check(not AOSMAC_IMAGE or os.path.isfile(AOSMAC_IMAGE), 'Not found: AOSMAC_IMAGE=%s (an image of the tool)' % AOSMAC_IMAGE)
    with BUILD_LOCK:
        sh(['make', '-s', '-C', BOOT, '-j8', 'RELEASE=1', 'parts'])
    arc = os.path.join(d, 'Picasso96.lha')
    sh([LHA, '-a1q', arc, os.path.basename(P96_DRAWER)], cwd=os.path.dirname(P96_DRAWER))
    base = ['--kickstart', ks, '--hdf', wb31]
    a, text = aosmac_image(d, 'drawer', base + ['--p96', P96_DRAWER, '--mac-rom', Q.MAC_ROM])
    check(re.search(r'qemu-system-m68k -M q800 -m \d+ -bios .*,file=%s,format=raw' % re.escape(a), text),
          'Not printed: the qemu command (%s)' % text.strip()[-200:])
    check('qemu 11.1.2 with boot/tests/qemu-m68k-movec-68040.patch' in text and os.path.exists(os.path.join(HERE, 'qemu-m68k-movec-68040.patch')),
          'Not printed: the qemu version and patch (aosmac/README.md "qemu"; %s)' % text.strip()[-200:])
    b, _ = aosmac_image(d, 'archive', base + ['--p96', arc])
    c, _ = aosmac_image(d, 'bare', base + ['--p96', P96_DRAWER], env='bare')
    pairs = [(b, 'the LhA archive'), (c, 'the run with a bare PATH')]
    if AOSMAC_EXE:
        s, _ = aosmac_image(d, 'source', base + ['--p96', P96_DRAWER], source=True)
        pairs.append((s, 'the source (aosmac.py on make RELEASE=1 parts)'))
    if AOSMAC_IMAGE:
        pairs.append((AOSMAC_IMAGE, 'AOSMAC_IMAGE=%s' % AOSMAC_IMAGE))
    for x, what in pairs:
        r = subprocess.run(PY + [os.path.join(HERE, 'imgcmp.py'), a, x, '-q'], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        check(r.returncode == 0, 'Not equal: the image of %s (imgcmp: %s)' % (what, r.stdout.strip()[-300:]))
    n, text = aosmac_image(d, 'aros', ['--hdf', wb31], env='bare')
    check('the AROS ROM' in text and 'chip set display only' in text, 'Not stated: AROS ROM, chip set display (%s)' % text.strip()[-200:])
    # messages
    msgs = []
    rc, text = aosmac(d, ['--kickstart', AROS_FILES[0], '--hdf', wb31, '--to', d])
    check(rc == 1 and text.startswith('Not accepted: %s (' % AROS_FILES[0]) and 'the AROS ROM' in text and 'when --kickstart is left out' in text,
          'Not refused: a wrong ROM (exit %d: %s)' % (rc, text.strip()[-200:]))
    msgs.append(text.strip())
    rc, text = aosmac(d, ['--kickstart', ks, '--hdf', ks, '--to', d])
    check(rc == 1 and text.strip().startswith('Not accepted: %s (no DosType: its first long is $' % ks), 'Not refused: a file that is no volume (exit %d: %s)' % (rc, text.strip()[-200:]))
    msgs.append(text.strip())
    bad = os.path.join(d, 'Picasso96Install')
    shutil.copytree(P96_DRAWER, bad)
    os.remove(os.path.join(bad, 'Libs', 'Picasso96', 'rtg.library'))
    rc, text = aosmac(d, base + ['--p96', bad, '--to', d])
    check(rc == 1 and text.strip() == 'Not found: Libs/Picasso96/rtg.library in %s (Picasso96 2.0: its Picasso96Install drawer has it)' % bad,
          'Not refused: a Picasso96 drawer without rtg.library (exit %d: %s)' % (rc, text.strip()[-200:]))
    msgs.append(text.strip())
    shutil.rmtree(bad)
    rc, text = aosmac(d, ['--kickstart', ks, '--p96', P96_DRAWER, '--to', d])
    check(rc == 1 and text.strip() == 'Not accepted: --p96 (without --hdf the hard drive has no Workbench partition)', 'Not refused: Picasso96 without a volume (exit %d: %s)' % (rc, text.strip()[-200:]))
    msgs.append(text.strip())
    for tag, more, parts in (('none', [], 0), ('empty', ['--size', '64'], 1)):         # a hard drive without a volume image: no partition, and Work alone
        x, _ = aosmac_image(d, tag, ['--kickstart', ks] + more)
        check(len(gui_map(x)[1]) == 4 + parts and payload_rom_size(x) == 0x80000, 'Not the map of a hard drive with %d empty partitions' % parts)
        if parts: work_empty('Work of a hard drive without a volume image', x, os.path.join(d, 'v.hdf'), 0, 'Work')
        os.remove(x)
    with open(os.path.join(d, 'messages.txt'), 'w') as f: f.write('\n'.join(msgs) + '\n')
    known = aosmac_any(d, ks, wb31, base)
    aosmac_kick(d, ks, wb31)
    # ROM content
    for img, what in ((a, 'the Kickstart image'), (os.path.join(OUT, 'HD00_512.hda'), "make's out/HD00_512.hda")):
        for rf in AROS_FILES:
            hits = rom_blocks_in(img, rf)
            check(not hits, 'Not free of the AROS ROM: %s holds %d blocks of %s (first: ROM +$%X at +$%X)'
                  % (what, len(hits), os.path.basename(rf), hits[0][0], hits[0][1]) if hits else '')
    check(payload_rom_size(a) == 0x80000, 'Not 512 KB: the ROM in the payload of the Kickstart image ($%X)' % payload_rom_size(a))
    check(payload_rom_size(os.path.join(OUT, 'HD00_512.hda')) == 0x80000, "Not 512 KB: the ROM in the payload of make's out/HD00_512.hda")
    hits = rom_blocks_in(n, ks)
    check(not hits, 'Not free of the Kickstart: the AROS image holds %d blocks of it' % len(hits))
    check(payload_rom_size(n) == 0x100000, 'Not 1 MB: the ROM in the payload of the AROS image ($%X)' % payload_rom_size(n))
    ks_in_a = len(rom_blocks_in(a, ks))
    for p in [b, c, n] + [x for x, _ in pairs[2:] if x != AOSMAC_IMAGE]: os.remove(p)
    # the Kickstart image boots. Its screen is not tests/ref/release's (looked at, 2026-12-11): MAC0 of the CD
    # filesystems mounts the boot disk's HFS partition, an "AmigaOS" disk icon above Ram Disk, which prep_hdf's
    # volume does not have; so a reference of its own, tests/ref/aosmac
    if not AOSMAC_IMAGE: chip_block(a)       # --chip (a release image: no layout line to check)
    with Q.Qemu('aosmac', d, scsi(0, AOSMAC_IMAGE or a)) as q:
        wait_screen(args, q, d, 'aosmac', 180)
        note = screen_check(args, q, d, 'aosmac')
        text = (q.log('A') + q.log('B')).strip()
        check(not text, 'Not silent: serial output %r' % text[:80])
    return ('%s%d images equal (drawer, LhA archive, bare PATH%s%s), %d of the Kickstart\'s blocks in it, no AROS block; '
            'AROS image without Kickstart blocks; 4 messages; hard drives without a volume image; %d volumes that no code knows built, the last one booted; a Kickstart swapped, in a larger file and encrypted taken as the plain one, 4 refused, one without write tables booted; %s%s; Kickstart %s' % ('%s: ' % os.path.basename(AOSMAC_EXE) if AOSMAC_EXE else '',
            len(pairs) + 1, ', source' if AOSMAC_EXE else '', ', AOSMAC_IMAGE' if AOSMAC_IMAGE else '', ks_in_a,
            known, '%s booted, ' % os.path.basename(AOSMAC_IMAGE) if AOSMAC_IMAGE else '', note, PIN.KS_ROMS[PIN.sha256(ks)][0]))


AROS_REQ = (102, 136, 187)     # the AROS ROM's title bar of an active window (a system requester's)


def aros_screen(img):
    """what the AROS ROM shows: 'req' (a system requester: a title bar of 200 or more active-window pixels in a row
    of the screen's middle, y 120-359; requesters are centred), 'workbook' (the screen title bar white, the rest
    below the icons grey but for the pointer: no window open; the icons' names end at y 100 in PAL, 128 in NTSC, which
    AROS takes when a busy host delays its measuring of the beam) or None"""
    w, h, px = img
    row = lambda y: px[3 * w * y:3 * w * (y + 1)]
    blue = bytes(AROS_REQ)
    for y in range(120, min(h, 360), 4):
        r = row(y)
        if sum(1 for x in range(0, w * 3, 3) if r[x:x + 3] == blue) >= 200: return 'req'
    grey = bytes((170, 170, 170))
    white = sum(1 for x in range(0, w * 3, 3) if row(14)[x:x + 3] == bytes((255, 255, 255)))
    other = sum(1 for y in range(136, h) for x in range(0, w * 3, 3) if row(y)[x:x + 3] != grey)
    return 'workbook' if white >= w // 2 and other <= 400 else None


def aros_build():
    """the public build's boot image, out/aros/HD00_512.hda, and its ROM selection (out/aros/rom.sel)"""
    ao = os.path.join(OUT, 'aros')
    with BUILD_LOCK:
        sh(['make', '-s', '-C', BOOT, '-j8', 'O=' + ao, 'KSROM=rom/aros/aros-rom.bin', os.path.join(ao, 'HD00_512.hda')])
    sel = open(os.path.join(ao, 'rom.sel')).read().split()
    check(sel == ['rom/aros/aros-rom.bin', 'rom/aros/aros-ext.bin'], 'Not the AROS ROM: out/aros/rom.sel %s' % sel)
    return sel


def aros_workbook(q, d):
    """the AROS ROM's way to its Workbook: started, DH0 mounted, each system requester answered with Left Amiga
    (F11) + B; returns the number answered"""
    shot = os.path.join(d, 'aros_poll.ppm')
    check(q.wait_log(r"\[s2\] AROS ROM patched", 90), 'Not started: the AROS ROM (no "[s2] AROS ROM patched")')
    check(q.wait_log(r'\[scsi\] DH0: unit 1', 60), 'Not mounted: DH0 (the test volume)')
    answered, seen, end = 0, None, time.time() + 300
    while time.time() < end and q.alive():
        seen = aros_screen(q.screendump(shot))
        if seen == 'req':
            check(answered < 8, 'Not ending: system requesters (%d answered)' % answered)
            q.screendump(os.path.join(d, 'req%d.ppm' % (answered + 1)))
            q.sendkey('f11-b', 300); answered += 1     # held as a hand does: no repeat into the shell
            time.sleep(3)
        elif seen == 'workbook':
            break
        else:
            time.sleep(2)
    check(seen == 'workbook', 'Not reached: AROS Workbook (%d requester(s) answered; last screen %s)' % (answered, shot))
    return answered


def t_aros(args, d):
    """the public build's ROM: built without cart/ks.rom (KSROM=rom/aros/aros-rom.bin, its extension image at
    $E00000; out/aros), the test volume at SCSI ID 1: AROS runs its Startup-Sequence; each system requester on the
    way (IPrefs's screen resets: 2 or 3) answered with Left Amiga (F11) + B, the negative gadget
    (AROS rom/intuition/sysrequest_intern.c: LCOMMAND + IControl ic_ReqFalse); AROS's Workbook with no window,
    screen against tests/ref/aros.ppm.gz (title bar masked: memory figures), no [alert]/[exc]"""
    sel = aros_build()
    hdf = prep_hdf(args, d)
    shot = os.path.join(d, 'aros_poll.ppm')
    with Q.Qemu('aros', d, scsi(0, boot_img(os.path.join(OUT, 'aros'))) + scsi(1, hdf)) as q:
        answered = aros_workbook(q, d)
        time.sleep(10)
        check(aros_screen(q.screendump(shot)) == 'workbook', 'Not kept: AROS Workbook (10 s after)')
        no_bad(q)
        note = screen_check(args, q, d, 'aros', top=28, ks_dir=None)
        drops = len(re.findall(r'INTREQ bit 05 never cleared', q.log()))
    return '%s, %d system requester(s) answered, %s, VERTB dropped %d times' % (' '.join(sel), answered, note, drops)


def pdma_iso(d):
    """a CD-ROM image of 2048-byte blocks for HWProbe PDMA UNIT=3: 3 MB of random bytes"""
    tree, iso = os.path.join(d, 'cdtree'), os.path.join(d, 'pdma.iso')
    shutil.rmtree(tree, ignore_errors=True); os.makedirs(tree)
    with open(os.path.join(tree, 'random.dat'), 'wb') as f: f.write(random.Random(4).randbytes(3 << 20))
    if os.path.exists(iso): os.remove(iso)
    sh(['hdiutil', 'makehybrid', '-quiet', '-iso', '-iso-volume-name', 'PDMA', '-o', iso, tree])
    return iso


def check_pdma(pd, cdr, mame=False):
    """HWProbe PDMA SIZE=256 WRITE (pd) and PDMA UNIT=3 SIZE=1024 (cdr): blind reads (long and word moves) equal to
    the polled ones, the write compare, a READ past the end; returns pd's KB/s per kind.
    MAME's disc answers such a READ with $24 (SCSI-2 lists $21), its CD-ROM drive with good (docs/tests.md)"""
    rates = dict((m.group(1), int(m.group(2))) for m in re.finditer(r'^(Blind read, long moves|Blind read, word moves|Polled read|Blind write, long moves|Blind write, word moves): \d+ KB in \d+ commands, \d+ ms = (\d+) KB/s; longest command \d+ us; errors 0$', pd, re.M))
    check(len(rates) == 5 and pd.count('Bytes different from the polled read: 0 in 0 commands') == 2 and
          pd.count('0 bytes different in 0 commands (errors 0); ') == 2 and pd.count('0 bytes different in 0 commands (errors 0)\n') == 2,
          'Not matched: PDMA read and write compare (%s)' % [l for l in pd.splitlines() if 'Error' in l or 'different' in l][:4])
    check(re.search(r'READ\(10\) of 16 blocks at block \d+ \(past the end\): io_Error 45, status 2, status \$02, sense key 5, ASC \$%s' % ('24' if mame else '21'), pd) and
          pd.count('TEST UNIT READY after it: io_Error 0, status 0') == 2 and pd.count('by blind transfer after it: 0 bytes different') == 2,
          'Not matched: PDMA commands past the end (%s)' % [l for l in pd.splitlines() if 'past the end' in l or 'after it' in l])
    check(re.search(r'ID 3: .*type 5, \d+ blocks of 2048 bytes', cdr) and cdr.count('Bytes different from the polled read: 0 in 0 commands') == 2 and
          len(re.findall(r'^(Blind read, long moves|Blind read, word moves|Polled read): 1024 KB in \d+ commands, .*errors 0$', cdr, re.M)) == 3 and
          (mame or 'past the end): io_Error 45, status 2' in cdr) and 'by blind transfer after it: 0 bytes different' in cdr,
          'Not matched: PDMA of the CD-ROM (%s)' % [l for l in cdr.splitlines() if 'ID 3' in l or 'rror' in l or 'different' in l][:4])
    return rates


def probe_reports(hdf, d, names):
    """{name: text} of HWProbe's reports in S:Probe of the volume, each copied into d"""
    reps = {}
    for n in names:
        p = os.path.join(d, n + '.txt')
        if os.path.exists(p): os.remove(p)
        subprocess.run([XDF, hdf, 'read', 's/Probe/%s.txt' % n, p], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        check(os.path.exists(p), 'Not written: S:Probe/%s.txt' % n)
        reps[n] = open(p, encoding='latin-1').read()
    return reps


def hwprobe_mame(reps):
    """t_hwprobe's checks on MAME: what it does otherwise than qemu, and the document each difference stands beside, is in docs/tests.md"""
    te, dafb, d50, ea, co, fp = (reps[n] for n in ('Test', 'DAFB', 'Display50', 'EASC', 'Coherency', 'FPU'))
    check(te.count(' pass') == 10 and ' fail' not in te and not re.search(r'mismatched [1-9]|errors [1-9]', te) and te.count(': same') == 2,
          'Not matched: TEST (%d of 10 patterns pass; %s)' % (te.count(' pass'), [l for l in te.splitlines() if re.search(r'mismatched [1-9]|errors [1-9]', l)][:3]))
    # the loopback runs at the baud rate: 8N1, the first character's start included
    baud = [(int(a), int(b)) for a, b in re.findall(r'^ *(\d+) baud \(TC .*measured (\d+) baud', te, re.M)]
    check(len(baud) == 7 and all(0.8 * a <= b <= 1.02 * a for a, b in baud), 'Not matched: SCC loopback %s' % baud)
    check('Tasks (' in reps['System'] and 'MMU translation' in reps['Extension'] and 'SCSI ID 0' in reps['SCSI'], 'Not complete: a report misses a section')
    want = ['Mac ROM checksum: $F1ACAD13', 'the frame buffer base: yes', '(a field, specification figure 61): yes', 'cleared by a write to +$114',
            'cleared by a write to +$10C', 'Block write: none', 'Put back: mask $0']
    per = re.search(r'Frame period (\d+) us', dafb)
    check(all(w in dafb for w in want) and 'access fault' not in dafb and per and abs(int(per.group(1)) - 15000) < 200,
          'Not matched: DAFB (%s; frame %s us, 15000 is 66.67 Hz)' % ([w for w in want if w not in dafb], per and per.group(1)))
    f, n, vh, us = (re.search(r, d50) for r in (r'Vertical registers as found: (.*)', r'Vertical registers now: (.*)', r'Set: VHLINE (\d+)', r'Frame period as found: (\d+) us'))
    check(f and n and f.group(1) == n.group(1) and vh and us and abs(int(vh.group(1)) - 1050 * 20000 / int(us.group(1))) <= 3,
          'Not matched: DISPLAY50 (%s)' % d50.strip().splitlines()[-1:])
    rates = check_pdma(reps['PDMA'], reps['PDMA_CD'], mame=True)
    # the rate is 44100 Hz x the increment / 65536 (EASC specification, sample rate time increment), at most a FIFO's 256 bytes off
    step = [(int(a, 16), int(b)) for a, b in re.findall(r'\$([0-9A-F]{4})\b[^\n]*\n(?:(?!  FIFO B refilled)[^\n]*\n){0,3}?  FIFO B refilled \d+ times by 256 bytes: (\d+) bytes a second', ea)]
    check('version $B0' in ea and len(step) >= 8 and all(abs(b - 44100 * a / 65536) < 0.02 * b + 60 for a, b in step), 'Not matched: EASC rates %s' % step)
    check(ea.count('Read back $') == 6 and ea.count(': equal') == 6 and re.search(r'^Put back: .*: as found$', ea, re.M) and 'access fault' not in ea,
          'Not matched: EASC pan or put back (%s)' % ea.strip().splitlines()[-1:])
    check(co.count(': d0 = 1 (') == 4 and co.count(': d0 = 2 (') == 6 and co.count('the new one in 999 of 999 passes') == 8 and 'Not run' not in co,
          'Not matched: COHERENCY')
    nt = re.findall(r'^\S+ +not trapped: \$[0-9A-F]{16}, expected \$[0-9A-F]{16}: (equal|within 4 ulp)$', fp, re.M)
    check(len(nt) == 12 and 'FPU registers kept: yes' in fp and 'Put back: slot 11' in fp, 'Not matched: FPU (%d of 12)' % len(nt))
    return ('10 blitter patterns, 12 reports; SCC loopback %d-%d baud; DAFB frame %s us, DISPLAY50 VHLINE %s, put back; PDMA KB/s blind %d/%d polled %d, '
            'write %d/%d, equal; EASC %d-%d bytes/s by the increment; COHERENCY as written, FPU 0 of 12 trapped') % (
        baud[0][1], baud[-1][1], per.group(1), vh.group(1), rates['Blind read, long moves'], rates['Blind read, word moves'], rates['Polled read'],
        rates['Blind write, long moves'], rates['Blind write, word moves'], min(b for _, b in step), max(b for _, b in step))


def t_hwprobe(args, d):
    """bench/hwprobe on the Workbench volume: SYSTEM, CART, TEST, SCSI, DAFB, DISPLAY50, PDMA, EASC, COHERENCY, FPU and
    NMI reports written to S:Probe, every blitter pattern matching its reference, the DAFB set's qemu values (docs/tests.md), the system running on (serial.device answers afterwards)"""
    mame = args.bed == 'mame'
    # on MAME what the reports print goes nowhere: its CPU takes 0.15-0.5 s to scroll the Shell's window by a line. On qemu the window
    # brings the Workbench's RTG screen to the front, which a part of the DAFB set needs
    sets = ['SYSTEM', 'CART', 'TEST', 'SCSI', 'DAFB', 'PDMA SIZE=256 WRITE', 'PDMA UNIT=3 SIZE=1024 TO=S:Probe/PDMA_CD.txt', 'EASC', 'COHERENCY', 'FPU']
    hdf = prep_hdf(args, d, [(os.path.join(OUT, 'hwp', 'HWProbe'), 'c/HWProbe')],
                   ['MakeDir S:Probe'] + ['HWProbe %s' % ('>NIL: ' if mame else '') + x for x in sets] +
                   (['HWProbe >NIL: DISPLAY50 SECS=2'] if mame else ['Echo >SER: nmi window', 'HWProbe NMI SECS=6']) + ['Echo >SER: done'])
    img = None
    if mame:                    # Automatic takes Maximum there, which this CPU does not keep up with (docs/tests.md)
        img = boot_copy(d)
        settings_block(img, {**CFG_AUTO, 48: AUTO_ALL & ~0x200, 49: 1}, CFG_VERSION)
    with machine(args, 'hwprobe', d, hdf, img=img, snapshot=False, cd=pdma_iso(d)) as q:
        if not mame:            # MAME's Quadra 800 has no NMI input
            check(q.wait_log(r'nmi window', 600, ch='A'), 'Not reached: HWProbe NMI (no "nmi window" on serial.device unit 0)')
            time.sleep(2.5)
            q.mon.cmd('nmi')    # inside window 1 (6 s): qemu holds the NMI 100 ms of its clock, the storm of entries delays the release
        check(q.wait_log(r'done', 600 if mame else 120, ch='A'), 'Not finished: HWProbe runs (no "done" on serial.device unit 0)')
        no_bad(q)
    reps = probe_reports(hdf, d, ['System', 'Extension', 'Test', 'SCSI', 'DAFB', 'PDMA', 'PDMA_CD', 'EASC', 'Coherency', 'FPU'] + (['Display50'] if mame else ['NMI']))
    if mame: return hwprobe_mame(reps)
    dafb = reps['DAFB']
    want = ['Mac ROM checksum: $F1ACAD13', 'the frame buffer base: yes', '(a field, specification figure 61): yes',
            'Bit 2 (cursor line): asserted', 'cleared by a write to +$10C', 'Block write: none', 'read back $41424344',
            'Long writes in sequence, page mode off:', 'MOVE16 VRAM to RAM, page mode on:', 'the reads equal',
            'without NOP between the bytes (as Mac.card writes): 0 of 768', 'Put back: mask $4, cursor line 515']
    miss = [w for w in want if w not in dafb]
    check(not miss and 'access fault' not in dafb, 'Not in S:Probe/DAFB.txt: %s' % (miss or 'an access fault'))
    # the frame period and the 50 Hz trial in a run of their own on qemu's instruction counter (SPEED_ICOUNT): on the host's clock a busy host delivers the
    # cursor line's interrupt late, and the period measured is the host's
    sub = os.path.join(d, 'icount')
    os.makedirs(sub, exist_ok=True)
    hdf = prep_hdf(args, sub, [(os.path.join(OUT, 'hwp', 'HWProbe'), 'c/HWProbe')], ['MakeDir S:Probe', 'HWProbe DAFB', 'HWProbe DISPLAY50 SECS=2', 'Echo >SER: done'])
    with Q.Qemu('hwprobe-icount', sub, scsi(0, boot_img()) + scsi(1, hdf, snapshot=False) + (['-icount', SPEED_ICOUNT] if SPEED_ICOUNT else [])) as q:
        check(q.wait_log(r'done', 600, ch='A'), 'Not finished: HWProbe DAFB with -icount (no "done" on serial.device unit 0)')
        no_bad(q)
    timed = probe_reports(hdf, sub, ('DAFB', 'Display50'))
    d50 = timed['Display50']
    per = re.search(r'Frame period (\d+) us \(([0-9.]+) Hz, bit 2\)', timed['DAFB'])
    check(per and abs(int(per.group(1)) - 16626) < 300, 'Not matched: frame period %s (qemu macfb 16626 us)' % (per.group(0) if per else 'none'))
    # qemu takes no Swatch timing: DISPLAY50 puts the registers back at once
    f = re.search(r'Vertical registers as found: (.*)', d50)
    n = re.search(r'Vertical registers now: (.*)', d50)
    vh = re.search(r'Set: VHLINE (\d+)', d50)
    check(f and n and f.group(1) == n.group(1) and 'Previous timing back at once' in d50,
          'Not put back: DISPLAY50 (%s)' % d50.strip().splitlines()[-1:])
    # from the period that it measured just before
    us = re.search(r'Frame period as found: (\d+) us', d50)
    w50 = 1050 * 20000 / int(us.group(1)) if us else 0
    check(vh and w50 and abs(int(vh.group(1)) - w50) <= 3, 'Not matched: DISPLAY50 VHLINE %s (1050 lines x 20000 us / the period found = %.0f)' % (vh.group(1) if vh else 'none', w50))
    passes = reps['Test'].count(' pass')
    check(passes == 10 and ' fail' not in reps['Test'], 'Not matched: blitter patterns (%d of 10 pass)' % passes)
    check('Tasks (' in reps['System'] and 'MMU translation' in reps['Extension'] and 'SCSI ID 0' in reps['SCSI'],
          'Not complete: a report misses a section')
    rates = check_pdma(reps['PDMA'], reps['PDMA_CD'])
    # EASC: qemu takes 22257 bytes a second whatever the increment, the pointers stay, the registers read back
    ea = reps['EASC']
    hz = [int(x) for x in re.findall(r'FIFO B refilled \d+ times by 256 bytes: (\d+) bytes a second', ea)]
    # qemu's consumption follows the host audio timer of the "none" backend: single steps vary by up to 40 %
    check('version $B0' in ea and len(hz) == 9 and all(15000 < x < 40000 for x in hz) and abs(sorted(hz)[4] - 22257) < 2700,
          'Not matched: EASC rates %s (qemu 22257 bytes a second, the median within 12 %%; 8 increments and play with record)' % hz)
    check(ea.count('Read back $') == 6 and ea.count(': equal') == 6 and ea.count('FIFO A write pointer did not move') == 3 and
          re.search(r'^Put back: .*: as found$', ea, re.M) and 'access fault' not in ea,
          'Not matched: EASC pan, record or put back (%s)' % ea.strip().splitlines()[-1:])
    # NMI: the monitor's nmi in window 1; every entry of the handler counted by the extension too
    nm = reps['NMI']
    w1 = re.search(r'Window 1: (\d+) entries of the handler; the extension counted (\d+)', nm)
    w2 = re.search(r'Window 2: (\d+) entries', nm)
    hold = re.search(r'Burst 1 at [0-9.]+ s: \d+ entries, the level taken again for (\d+)\.\d+ ms', nm)
    check(w1 and int(w1.group(1)) >= 1 and w1.group(1) == w1.group(2) and w2 and w2.group(1) == '0' and
          hold and 60 <= int(hold.group(1)) <= 20000 and 'Put back: slot 31' in nm and 'vector offset $07C' in nm,
          'Not matched: NMI (%s)' % (w1.group(0) if w1 else nm.strip().splitlines()[-3:]))
    # COHERENCY: qemu has no cache model, so every case reads as written, in chip and in fast memory
    co = reps['Coherency']
    want = [('C1: moveq #1 written over moveq #3 (in memory), run without a push: d0 = 1 (', 2), ('C1: run after CPUSHA BC: d0 = 1 (', 2),
            ('run without a push: d0 = 2 (', 2), ('the instruction line kept): d0 = 2 (', 2), ('C1: after CINVL IC: d0 = 2 (', 2),
            ('MOVEC 0 to CACR, read: $22222222 (', 2), (' back, read: $33333333 (', 2), ('read with the caches off: $33333333 (', 2),
            ('the new one in 999 of 999 passes', 8)]
    miss = [w for w, k in want if co.count(w) != k]
    check(not miss and 'Not run' not in co and re.search(r'^CACR \$80008000 as found', co, re.M),
          'Not matched: COHERENCY (%s)' % (miss or [l for l in co.splitlines() if 'Not' in l or 'CACR' in l][:3]))
    # FPU: qemu computes every instruction (softfloat), none traps; with 68040.library and with the skipping handler
    fp = reps['FPU']
    res = re.findall(r'^\S+ +\$[0-9A-F]{16}, expected \$[0-9A-F]{16}: (equal|within 4 ulp); F-line exceptions 0$', fp, re.M)
    nt = re.findall(r'^\S+ +not trapped: \$[0-9A-F]{16}, expected \$[0-9A-F]{16}: (equal|within 4 ulp)$', fp, re.M)
    check(len(res) == 12 and len(nt) == 12 and 'Trapped without 68040.library: 0 of 12; M68040 UM table 9-10 lists 8' in fp and
          '68040.library: version 37.' in fp and 'FSAVE after FRESTORE of a null frame: $00000000 (null, 4 bytes); after an FMOVE: $41000000 (idle, 4 bytes)' in fp and
          'Handler check, the F-line word $F800 (no coprocessor 4): trapped, frame format 0, vector offset $02C, stacked PC = the word + 0, FSAVE $' in fp and
          'FPU registers kept: yes' in fp and 'Put back: slot 11' in fp and 'Not ' not in fp,
          'Not matched: FPU (%d with the library, %d without; %s)' % (len(res), len(nt), [l for l in fp.splitlines() if 'Not' in l or 'FSAVE' in l or 'library' in l][:4]))
    return ('%d blitter patterns, 12 reports; DAFB frame %s us, DISPLAY50 VHLINE %s, put back; PDMA KB/s blind %d/%d polled %d, '
            'write %d/%d, equal; EASC %d bytes/s; NMI %s entries in window 1, held %s ms') % (
        passes, per.group(1), vh.group(1), rates['Blind read, long moves'], rates['Blind read, word moves'], rates['Polled read'],
        rates['Blind write, long moves'], rates['Blind write, word moves'], hz[0], w1.group(1), hold.group(1)) + '; COHERENCY as written, FPU 0 of 12 trapped'


PDMA_STALL = 8820      # bytes of pseudo-DMA data between the 2 ms stalls of test pdmafault (not a multiple of 512)


def t_pdmafault(args, d):
    """macscsi.device's blind transfers through bus errors in the pseudo-DMA loops: qemu's
    53C96 stops filling or emptying its FIFO for 2 ms after every PDMA_STALL bytes, and a move the FIFO cannot serve
    ends in a bus error (tests/qemu-esp-pdma-stall.patch, -global sysbus-esp.pdma-stall); the boot and HWProbe PDMA
    on the Workbench disk (with the write compare) and on a CD-ROM run through them (their output on serial.device unit
    0, in A.log): every compare clean, no drive
    turned to polled transfers, the bus errors the fix-up table resumed counted in both reports"""
    hdf = prep_hdf(args, d, [(os.path.join(OUT, 'hwp', 'HWProbe'), 'c/HWProbe')],
                   ['MakeDir S:Probe', 'HWProbe >SER: PDMA SIZE=256 WRITE', 'HWProbe >SER: PDMA UNIT=3 SIZE=1024 TO=S:Probe/PDMA_CD.txt',
                    'Echo >SER: pdmafault done'])
    iso = pdma_iso(d)
    # the CD-ROM drive is empty until stage 2 runs: a stall in the Mac ROM's own reads of the disc at startup ends in a
    # bus error the ROM does not recover from, and the ROM's transfers are not what this test is about. A stall in its reads
    # of the boot disk ends the start too, and where it falls moves with the boot image: of 30 values from 3100 to 9860 the
    # image of 84e9874 started at 11, that of 8151624 at 8 (2026-12-23), both at 8300, 8560, 8820, 9080 and 9600, only the first at
    # 5000, the value until then. "Not started" here: another value first
    sargs = (scsi(0, boot_img()) + scsi(1, hdf, snapshot=False) +
             ['-device', 'scsi-cd,scsi-id=3,drive=cd3', '-drive', 'if=none,id=cd3,media=cdrom,readonly=on'] +
             ['-global', 'sysbus-esp.pdma-stall=%d' % PDMA_STALL])
    mame = args.bed == 'mame'
    with machine(args, 'pdmafault', d, hdf, snapshot=False, cd=iso) if mame else Q.Qemu('pdmafault', d, sargs) as q:
        check(q.wait_log(r'\[s2\]', 90), 'Not reached: stage 2')
        if not mame: q.mon.cmd('change cd3 %s' % iso)
        check(q.wait_log(r'pdmafault done', 600, ch='A'), 'Not finished: HWProbe PDMA (no "pdmafault done" on serial.device unit 0; the sets print there)')
        no_bad(q)
        log = q.log()
    check('polled from now on' not in log, 'Not kept: blind transfers (%s)' % [l for l in log.splitlines() if 'polled from now on' in l][:2])
    reps = probe_reports(hdf, d, ('PDMA', 'PDMA_CD'))
    check_pdma(reps['PDMA'], reps['PDMA_CD'], mame)
    tea = [re.search(r'resumed by the fix-up table \(cart.S fix_tab\): (\d+)', reps[n]) for n in ('PDMA', 'PDMA_CD')]
    if mame:                    # its 53C96 holds the CPU's access until the FIFO can serve it (docs/tests.md): no bus error to resume
        check(all(t and int(t.group(1)) == 0 for t in tea), 'Not expected: a bus error in a pseudo-DMA loop (%s)' % [t.group(0) if t else None for t in tea])
        return 'no bus error, every compare clean, blind transfers kept'
    check(all(t and int(t.group(1)) > 0 for t in tea), 'Not counted: bus errors resumed (%s)' % [t.group(0) if t else None for t in tea])
    return 'bus errors resumed: disk set %s, CD-ROM set %s; every compare clean, blind transfers kept' % (tea[0].group(1), tea[1].group(1))

def reports(img, *opt):
    """reports.py (the machine reports on the HFS partition of a boot image) on img"""
    r = subprocess.run(PY + [os.path.join(BOOT, 'reports.py'), img] + list(opt), stdout=subprocess.PIPE,
                       stderr=subprocess.STDOUT, text=True)
    check(r.returncode == 0, 'Not read: reports of %s (%s)' % (img, r.stdout.strip()[-200:]))
    return r.stdout


def boot_copy(d):
    """a copy of the boot image the test may write to (the machine reports)"""
    img = os.path.join(d, 'HD00_512.hda')
    clone(boot_img(), img)
    return img


def nvram_header(img, new=None):
    """the 1024 bytes that the file "CD32 NVRAM" of the boot image img holds behind its first block (mkimage.py nvram_file);
    new replaces the first 12 bytes of the file, which the Akiko module and the menu know it by"""
    import mkimage
    start, count = apm_partition(img, b'Apple_HFS')
    with open(img, 'r+b') as f:
        f.seek(start * 512)
        at, n = mkimage.hfs_extent(f.read(count * 512), 'CD32 NVRAM')
        check(n == 3, 'Not three blocks: the file CD32 NVRAM (%d)' % n)
        f.seek((start + at) * 512); block = f.read(3 * 512)
        if new is not None: f.seek((start + at) * 512); f.write(new)
    return block[512:]


def later_table(img):
    """the report table of img rewritten as a later version would write it (report.h "Later versions"):
    version 3, a 48-byte header and 56-byte entries, each with words this build does not know; the files
    but the last (Hardware test.txt: 9 entries of 56 bytes do not fit the block). Returns the block."""
    start, count = apm_partition(img, b'AOS31_Payload')
    with open(img, 'r+b') as f:
        f.seek((start + count - 2) * 512); t = f.read(512)
        w = struct.unpack('>128I', t)
        check(w[0] == 0x52505454 and w[1] == 2 and w[8] == 40 and w[9] == 48, 'Not a version 2 report table: %08X %d' % (w[0], w[1]))
        hl, el, n = 48, 56, w[2] - 1
        b = bytearray(512)
        struct.pack_into('>12I', b, 0, w[0], 3, n, w[3], w[4], w[5], w[6], w[7], hl, el, 0x4C415445, 0x52484452)  # 'LATERHDR'
        for i in range(n):
            b[hl + el * i:hl + el * i + 48] = t[w[8] + w[9] * i:w[8] + w[9] * i + 48]
            b[hl + el * i + 48:hl + el * i + 56] = b'LATERENT'
        struct.pack_into('>I', b, 508, ~sum(struct.unpack('>127I', b[:508])) & 0xFFFFFFFF)
        f.seek((start + count - 2) * 512); f.write(b)
    return bytes(b)


def later_kept(img, before):
    """check: the later version's report table of later_table still there, unknown words and all (flags and
    sum may change)"""
    start, count = apm_partition(img, b'AOS31_Payload')
    with open(img, 'rb') as f:
        f.seek((start + count - 2) * 512); t = f.read(512)
    check(t[:12] + t[16:508] == before[:12] + before[16:508], 'Not kept: the later report table (%s)' % t[:48].hex())


def t_profile(args, d):
    """P held during stage 2's countdown: the Mac profile (level 1) written through the Mac ROM's File
    Manager to Mac profile.txt/.bin; its sections read back from the image, the HFS volume readable by
    hfsutils, the boot going on to the takeover"""
    hdf = prep_hdf(args, d)
    img = boot_copy(d)
    with Q.Qemu('profile', d, scsi(0, img, snapshot=False) + scsi(1, hdf)) as q:
        check(q.wait_log(r'taking over', 90), 'Not reached: stage 2 countdown')
        q.sendkey('p', 2500)
        m = q.wait_log(r'Mac profile: (written|not)[^\n]*(?=\n)', 60)
        check(m and 'written,' in m.group(0), 'Not written: Mac profile (%s)' % (m.group(0) if m else 'no line'))
        check(q.wait_log(r'cartridge early hook', 60), 'Not taken over after the Mac profile')
    text = reports(img, '--show', 'Mac profile.txt')
    with open(os.path.join(d, 'Mac profile.txt'), 'w') as f: f.write(text)
    want = ['== Machine ==', 'Machine: Macintosh Quadra 800', 'Started by: P held', '== Gestalt ==', "'mach': $00000023",
            'calculated: $F1ACAD13 (matches)', '== Slots ==', 'Slot 0: state', '== sResources ==', '== Video modes ==',
            'mode $83: 640x480x8', '== PRAM ==', '== ADB devices ==', 'Devices: 2', '== SCSI bus ==', 'ID 0: type 0',
            '(boot disk)', 'ID 7: host adapter', '== End ==']
    miss = [w for w in want if w not in text]
    check(not miss, 'Not in the Mac profile: %s' % miss)
    dump = reports(img, '--dump', 'Mac profile.bin')
    check('MPRF version %d, ' % RPT_BIN_VERSION in dump and ', header 16 bytes' in dump and 'PRAM: 256 bytes' in dump and 'LOWM: 8192 bytes' in dump, 'Not complete: Mac profile.bin (%s)' % dump[:200])
    hfs = os.path.join(d, 'hfs.img')
    start, count = 96, 8192
    with open(img, 'rb') as f, open(hfs, 'wb') as o:
        f.seek(start * 512); o.write(f.read(count * 512))
    env = dict(os.environ, HOME=d)
    r = subprocess.run(['hmount', hfs], env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    check(r.returncode == 0, 'Not mounted by hfsutils: HFS partition (%s)' % r.stdout.strip())
    r = subprocess.run(['hcopy', '-t', ':Mac profile.txt', '-'], env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    subprocess.run(['humount'], env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    os.remove(hfs)
    check(r.returncode == 0 and b'== End ==' in r.stdout, 'Not read by hfsutils: Mac profile.txt')
    return '%d sections, ROM checksum matches, HFS volume readable' % text.count('== ')


def t_crash(args, d):
    """bench/crashtest: five crashes and an interrupt stack overflow, each recorded by the crash capture (level 2)
    in Crash report.txt/.bin: an illegal instruction (written at once), an A-line word that is no Line-A site (cart/cart.S
    aline_hook: reported and passed on to exec's handler; written at once), an access fault that comes back until the
    fault-loop guard (cart/chip.c acc_fault_c) gives it up (written at once, with its "Fault loop" line), the
    canary at the bottom of the interrupt stack written over (found by the VIA1 tick, cart/vbr.c istack_check;
    written at once), a zero divide with the SCSI bus held (written by the VIA1 tick after 10 s) and a dead-end
    Alert() with the bus held (written at the next start)"""
    hdf = prep_hdf(args, d, [(os.path.join(OUT, 'crashtest'), 'c/crashtest')], ['Run >NIL: crashtest'])
    img = boot_copy(d)
    later = later_table(img)
    with Q.Qemu('crash', d, scsi(0, img, snapshot=False) + scsi(1, hdf)) as q:
        check(q.wait_log(r'\[crash\] report 1 written', 150), 'Not written: crash report 1 (illegal instruction)')
        check(q.wait_log(r'\[exc\] vector 0[aA] ', 60), 'Not reported: the A-line word of step 1a ("[exc] vector 0A")')
        check(q.wait_log(r'\[crash\] report 2 written', 60), 'Not written: crash report 2 (A-line word)')
        check(q.wait_log(r'\[mmu\] fault loop given up', 60), 'Not given up: the fault loop of step 1b')
        check(q.wait_log(r'\[crash\] report 3 written', 60), 'Not written: crash report 3 (fault loop)')
        check(q.wait_log(r'\[istack\] overflow: the canary', 60), 'Not found: the interrupt stack canary written over (step 1c)')
        check(q.wait_log(r'\[crash\] report 4 written', 60), 'Not written: crash report 4 (interrupt stack overflow)')
        check(q.wait_log(r'\[crash\] report 5 written', 60), 'Not written: crash report 5 (zero divide, bus held)')
        m = q.wait_log(r'boot #02', 120)
        check(m, 'Not reset: dead-end Alert() of step 3')
        check(q.wait_log(r'\[crash\] report 6 written', 60, start=m.start()), 'Not written: crash report 6 (Alert(), next start)')
        hb = re.search(r'\[hb\] [^\n]* is [0-9a-fA-F]{4} isover ([0-9a-fA-F]{2})', q.log()[:m.start()])
        check(hb and int(hb.group(1), 16) == 1, 'Not counted: the overflow in the heartbeat ("isover")')
        time.sleep(10)
        q.mouse_button(1); time.sleep(0.3); q.mouse_button(0)      # the alert shown after the reset
        check(q.wait_log(r'\[crashtest\] later boot', 120, start=m.start()), 'Not booted: Workbench after the reset')
    later_kept(img, later)
    text = reports(img, '--crash')
    with open(os.path.join(d, 'crash.txt'), 'w') as f: f.write(text)
    ents = text.split('---- entry ')[1:]
    check(len(ents) == 6, 'Not 6 entries: %d crash report entries' % len(ents))
    want = [['Exception: vector 4 (illegal instruction)', 'Mode: user', '"crashtest child 1" (process)',
             'PC in program "crashtest", hunk 0', '== Registers ==', '== Code ==', '== Stack ==', 'registers: D0='],
            ['Exception: vector 10 (line 1010 emulator)', 'Mode: user', '"crashtest A-line" (process)',
             'PC in program "crashtest", hunk 0'],
            ['Exception: vector 2 (access fault)', 'Access: address $00DFF1FE', 'Fault loop: the same access fault 16 times',
             '"crashtest loop" (process)', 'Mode: user'],
            ["Interrupt stack overflow: the canary at the bottom of the Kickstart extension's interrupt stack",
             'Found by the VIA1 tick at PC', 'Not recorded: registers', '== Stack ==', ': $0000 $0000 $4953 $544B $4953 $544B'],
            ['Exception: vector 5 (zero divide)', 'Written after 10 s', 'STAK: 4096 bytes'],
            ['Alert: $81000009 (dead end)', 'Command: "crashtest"', 'Written at the next start']]
    for k, (e, w) in enumerate(zip(ents, want)):
        miss = [x for x in w if x not in e]
        check(not miss, 'Not in crash report entry %d: %s' % (k + 1, miss))
    dump = reports(img, '--dump', 'Crash report.bin')
    check(dump.count('CRSD version %d, ' % RPT_BIN_VERSION) == 6 and dump.count(', header 16 bytes') == 6, 'Not 6 CRSD headers of version %d: Crash report.bin (%s)' % (RPT_BIN_VERSION, dump[:200]))
    return '6 entries: written at once (an A-line word passed on, a fault loop and an interrupt stack overflow among them), after 10 s, at the next start; report table of version 3 read and kept'


def t_diag(args, d):
    """Early Startup Control, Hardware Diagnostic...: the diagnostic run (level 2) without DOS; its page
    shows the parts' results, Diagnostics.txt/.bin hold its sections"""
    hdf = prep_hdf(args, d)
    img = boot_copy(d)
    shot = os.path.join(d, 'p.ppm')
    with Q.Qemu('diag', d, scsi(0, img, snapshot=False) + scsi(1, hdf)) as q:
        menu_button(q)
        check(q.wait_log(r'Early Startup Control', 60), 'Not opened: Early Startup Control')
        q.mouse_button(0); time.sleep(2)
        check(q.click(175, 214, shot), 'Not clicked: Hardware Diagnostic...')
        m = q.wait_log(r'\[diag\] report (written|not)[^\n]*(?=\n)', 90)
        check(m and 'written to' in m.group(0), 'Not written: Diagnostics (%s)' % (m.group(0) if m else 'no line'))
        time.sleep(2)
        q.screendump(os.path.join(d, 'hwdiag.ppm'))
    text = reports(img, '--show', 'Diagnostics.txt')
    with open(os.path.join(d, 'Diagnostics.txt'), 'w') as f: f.write(text)
    want = ['Diagnostics (level 2', '== Hand-off ==', '== CPU and MMU ==', 'TC $00008000', '== Memory list ==',
            '== RAM test ==', 'errors: 0', '== Mac chips ==', 'VIA1:', 'timer 2 counting', '== Timer ==', '== ADB ==',
            '== SCSI bus ==', 'ID 0: type 0', '== Resident modules ==', '"exec.library"', '== Diagnostic table ==',
            '== Crash report entries ==', '== Summary ==', 'Part memory: working', 'Part SCSI bus: working', '== End ==']
    miss = [w for w in want if w not in text]
    check(not miss, 'Not in Diagnostics.txt: %s' % miss)
    dump = reports(img, '--dump', 'Diagnostics.bin')
    check('DIAG version %d, ' % RPT_BIN_VERSION in dump and ', header 16 bytes' in dump and 'HWIN: 256 bytes' in dump and 'DXCE' in dump, 'Not complete: Diagnostics.bin (%s)' % dump[:200])
    return 'Diagnostics.txt %d lines, page shown' % text.count('\n')


def t_snapshot(args, d):
    """level 3: HWProbe SOFTWARE, REPORTS, SNAPSHOT and PROFILE from S:User-Startup (P held during the countdown,
    so the Mac profile exists); S:Probe/Software.txt and Snapshot.txt, the copies of the level 1 files, and
    Snapshot.txt on the HFS partition of the boot disk; the report table is one of a later version (later_table:
    HWProbe, stage 2 and reports.py skip its unknown words, and PROFILE's rewrite keeps them)"""
    hdf = prep_hdf(args, d, [(os.path.join(OUT, 'hwp', 'HWProbe'), 'c/HWProbe')],
                   ['MakeDir S:Probe', 'HWProbe SOFTWARE', 'HWProbe REPORTS', 'HWProbe SNAPSHOT QUIET', 'HWProbe PROFILE',
                    'HWProbe PROFILE ALWAYS WRITE', 'HWProbe PROFILE KEY WRITE', 'Echo >SER: done'])
    img = boot_copy(d)
    later = later_table(img)
    with Q.Qemu('snapshot', d, scsi(0, img, snapshot=False) + scsi(1, hdf, snapshot=False)) as q:
        check(q.wait_log(r'taking over', 90), 'Not reached: stage 2 countdown')
        q.sendkey('p', 2500)
        check(q.wait_log(r'done', 900, ch='A'), 'Not finished: HWProbe runs (no "done" on serial.device unit 0)')
        no_bad(q)
    reps = {}
    for n in ('Software.txt', 'Snapshot.txt', 'Reports.txt', 'Mac profile.txt'):
        p = os.path.join(d, n)
        if os.path.exists(p): os.remove(p)
        subprocess.run([XDF, hdf, 'read', 's/Probe/' + n, p], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        check(os.path.exists(p), 'Not written: S:Probe/%s' % n)
        reps[n] = open(p, encoding='latin-1').read()
    sw = ['Resident modules', 'exec.library', 'Trap and exception code of tasks', 'CPU vectors through the vector layer',
          'Amiga table: $', '(to the Amiga table)', 'Memory lists and fragmentation', 'Crash report log']
    miss = [w for w in sw if w not in reps['Software.txt']]
    check(not miss, 'Not in S:Probe/Software.txt: %s' % miss)
    sn = ['Snapshot (level 3', 'Level 1: Mac profile.txt', 'Mac profile (level 1', 'Level 2: Diagnostics.txt',
          'Level 2: Crash report.txt', 'Level 3: probe sets', 'Tasks (', 'Resident modules', 'MMU translation', 'SCSI ID 0']
    miss = [w for w in sn if w not in reps['Snapshot.txt']]
    check(not miss, 'Not in S:Probe/Snapshot.txt: %s' % miss)
    check('Machine: Macintosh Quadra 800' in reps['Mac profile.txt'], 'Not copied: Mac profile.txt by REPORTS')
    hfs = reports(img, '--show', 'Snapshot.txt')
    check('Snapshot (level 3' in hfs and 'Level 3: probe sets' in hfs, 'Not written: Snapshot.txt on the HFS partition')
    check('Report table: 8 files' in reports(img, '--list'), 'Not read: the later report table by reports.py')
    check(', 8 files;' in reps['Reports.txt'] and 'LATER' not in reps['Reports.txt'], 'Not read: the later report table by HWProbe REPORTS (%s)' % reps['Reports.txt'][:300])
    later_kept(img, later)
    return 'Software.txt, Snapshot.txt (%d KB, also on the HFS partition), level 1 copied; report table of version 3 read and kept' % (len(reps['Snapshot.txt']) >> 10)


CHANGES = 6             # test floppy: disks changed while a program writes to the old one

def t_floppy(args, d):
    """floppy drives (cart/floppy/): a trackloader-style boot with the hardware test (bench/fdhw) from an
    ADF on SCSI ID 4, trackdisk.device and DOS on images inserted by C:Floppy (bench/fdtest), the
    image written back to its file, a disk changed while a program writes to it (the new disk stays as its
    file is), a disk kept across ColdReboot (Floppy ... BOOT) and booted"""
    fd = os.path.join(OUT, 'fdhw')
    test_adf = os.path.join(d, 'test.adf')
    hello = os.path.join(d, 'hello.txt')
    with open(hello, 'w') as f: f.write('Hello from a floppy image.\n')
    if os.path.exists(test_adf): os.remove(test_adf)
    sh([XDF, test_adf, 'create', '+', 'format', 'Test Disk', 'ffs', '+', 'write', hello, 'hello.txt'])
    waitw, one, two = (os.path.join(d, n) for n in ('waitw', 'one.adf', 'two.adf'))
    # the next change comes when a file on the old disk is whole since it is back (fdtest WRITE is in the middle of the one after), not
    # after a time: on a busy host nothing had been written in 2 s
    with open(waitw, 'w') as f: f.write('Delete >NIL: SYS:wrote QUIET\nLab again\nIf NOT EXISTS SYS:wrote\nWait 1\nSkip again BACK\nEndIf\n')
    for adf, name in ((one, 'One'), (two, 'Two')):
        if os.path.exists(adf): os.remove(adf)
        sh([XDF, adf, 'create', '+', 'format', name, 'ffs', '+', 'write', hello, 'hello.txt'])
    changes = [c for n in range(CHANGES) for c in ('Floppy DF1: SYS:two.adf NOSAVE', 'Wait 2',
                                                   'Floppy DF1: SAVE SYS:two-%d.adf' % n, 'Floppy DF1: SYS:one.adf NOSAVE', 'Execute SYS:waitw')]
    script = ['If NOT EXISTS SYS:floppy.done', 'Floppy DF0: SYS:blank.adf', 'Floppy DF1: SYS:test.adf', 'fdtest',
              'Floppy DF1: EJECT', 'Floppy DF1: SYS:one.adf', 'Run >NIL: fdtest WRITE', 'Execute SYS:waitw'] + changes + [
              'Floppy DF1: EJECT NOSAVE', 'Floppy', 'Echo >SYS:floppy.done 1', 'Floppy DF0: SYS:hw2.adf BOOT', 'EndIf',
              'fdtest LATE']
    hdf = prep_hdf(args, d, [(os.path.join(OUT, 'Floppy'), 'c/Floppy'), (os.path.join(OUT, 'fdtest'), 'c/fdtest'),
                             (one, 'one.adf'), (two, 'two.adf'), (waitw, 'waitw'), (test_adf, 'test.adf'), (os.path.join(fd, 'blank.adf'), 'blank.adf'),
                             (os.path.join(fd, 'fdhw2.adf'), 'hw2.adf')], script)
    # Mac ROM path: images kept across ColdReboot are tested on the real-Mac boot path
    qargs = scsi(0, boot_img()) + scsi(1, hdf, snapshot=False) + scsi(4, os.path.join(fd, 'fdhw.adf'))
    with Q.Qemu('floppy', d, qargs) as q:
        m = q.wait_log(r'\[fdhw\] done, errors ([0-9a-f]+)', 120)
        check(m, 'Not run: hardware test from the boot block (no "[fdhw] done")')
        fails = [l for l in q.log().split('\n') if '] FAIL' in l]
        check(m.group(1) == '0000', 'Not passed: hardware test %s' % fails[:1])
        m = q.wait_log(r'\[fdtest\] done, errors ([0-9a-f]+)', 180, start=m.end())
        check(m, 'Not run: fdtest (no "[fdtest] done")')
        fails = [l for l in q.log().split('\n') if '] FAIL' in l]
        check(m.group(1) == '0000', 'Not passed: trackdisk.device test %s' % fails[:1])
        m = q.wait_log(r'\[fdhw\] kept image booted', 600, start=m.end())
        check(m, 'Not booted: the image kept across ColdReboot')
        check(q.wait_log(r'\[fdtest\] later boot', 180, start=m.end()), 'Not reached: Workbench after the kept-image boot')
        time.sleep(2)
        no_bad(q)
    out = os.path.join(d, 'test-after.adf'); new = os.path.join(d, 'new.txt')
    for p in (out, new):
        if os.path.exists(p): os.remove(p)
    sh([XDF, hdf, 'read', 'test.adf', out])
    sh([XDF, out, 'read', 'new.txt', new])
    check(open(new).read() == 'Written by fdtest.\n', 'Not saved: DF1: written back to test.adf')
    def differ(name, base):
        with amivol.Volume(hdf, read_only=True) as v: a = v.read(name)
        with open(base, 'rb') as f: b = f.read()
        return [n for n in range(1760) if a[n * 512:n * 512 + 512] != b[n * 512:n * 512 + 512]]
    for n in range(CHANGES):
        bad = differ('two-%d.adf' % n, two)
        check(not bad, 'Written on the new disk in DF1: by the filesystem of the old one, change %d: blocks %s' % (n + 1, bad[:8]))
    os.remove(hdf)
    return 'trackloader boot, trackdisk.device, write-back to the file, a disk changed while it is written to, kept image boot'


def t_fdmenu(args, d):
    """Early Startup Control, Hardware Options, Floppy Options...: 4 Drives; DF0: Image File... opens
    the file picker, which searches the Folder Floppies (hw.adf on DH0:, blank.adf on the Mac's HFS
    boot partition), then with Subdirectories (also Floppies/Games/sub.adf), then the Whole Disk
    (also far.adf in the root); hw.adf is chosen. DF1: Image File... searches the Whole Disk again
    (the choice is kept) and takes the HFS blank.adf. Save (the search choice goes into the settings
    block), Use, Boot. After the ColdReboot: 4 drives, DF0: boots and runs the hardware test, which
    writes track 150 and restarts with the disk in the drive; that start writes the image back into
    hw.adf in place, the disk boots again, finds its track 150 and ejects itself; Workbench."""
    fd = os.path.join(OUT, 'fdhw')
    blank = os.path.join(fd, 'blank.adf')
    hdf = prep_hdf(args, d)
    for c in (['makedir', 'Floppies'], ['write', os.path.join(fd, 'fdhw3.adf'), 'Floppies/hw.adf'],
              ['makedir', 'Floppies/Games'], ['write', blank, 'Floppies/Games/sub.adf'], ['write', blank, 'far.adf']):
        sh([XDF, hdf] + c)
    img = boot_copy(d)
    hfs = os.path.join(d, 'hfs.img')
    with open(img, 'rb') as f:
        f.seek(96 * 512); part = f.read(apm_partition(img, b'Apple_HFS')[1] * 512)
    with open(hfs, 'wb') as f: f.write(part)
    env = dict(os.environ, HOME=d)
    for c in (['hmount', hfs], ['hmkdir', ':Floppies'], ['hcopy', '-r', blank, ':Floppies:blank.adf'], ['humount']):
        r = subprocess.run(c, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        check(r.returncode == 0, 'Not done: %s (%s)' % (' '.join(c[:2]), r.stdout.strip()))
    with open(hfs, 'rb') as f: part = f.read()
    with open(img, 'r+b') as f:
        f.seek(96 * 512); f.write(part)
    os.remove(hfs)
    shot = os.path.join(d, 'p.ppm')
    with Q.Qemu('fdmenu', d, scsi(0, img, snapshot=False) + scsi(1, hdf, snapshot=False)) as q:
        menu_button(q)
        check(q.wait_log(r'Early Startup Control', 60), 'Not opened: Early Startup Control')
        q.mouse_button(0); time.sleep(2)
        check(q.click(465, 118, shot), 'Not clicked: Hardware Options...')
        time.sleep(1)
        check(q.click(275, 163, shot), 'Not clicked: Floppy Options...')
        time.sleep(3)
        check(q.click(24, 241, shot), 'Not clicked: 4 Drives')
        n = len(q.log())
        check(q.click(346, 128, shot), 'Not clicked: DF0: cycle (Image File...)')
        check(q.wait_log(r'\[fd\] search Floppies: 2 files\n', 30, start=n), 'Not found: Folder Floppies, 2 files')
        time.sleep(1)
        q.screendump(os.path.join(d, 'picker_folder.ppm'))
        n = len(q.log())
        check(q.click(343, 300, shot), 'Not clicked: Subdirectories')
        check(q.wait_log(r'\[fd\] search Floppies with subdrawers: 3 files\n', 30, start=n), 'Not found: Floppies with Subdirectories, 3 files')
        n = len(q.log())
        check(q.click(98, 266, shot), 'Not clicked: Whole Disk')
        check(q.wait_log(r'\[fd\] search \(whole disk\): 4 files\n', 60, start=n), 'Not found: Whole Disk, 4 files')
        time.sleep(1)
        q.screendump(os.path.join(d, 'picker_whole.ppm'))
        check(q.click(100, 84, shot), 'Not clicked: hw.adf in the list')
        n = len(q.log())
        check(q.click(111, 355, shot), 'Not clicked: Use (file picker)')
        check(q.wait_log(r'picked hw\.adf', 10, start=n), 'Not chosen: hw.adf')
        time.sleep(1)
        n = len(q.log())
        check(q.click(346, 162, shot), 'Not clicked: DF1: cycle (Image File...)')
        check(q.wait_log(r'\[fd\] search \(whole disk\): 4 files\n', 60, start=n), 'Not kept: Whole Disk')
        time.sleep(1)
        check(q.click(100, 114, shot), 'Not clicked: blank.adf in the list')
        n = len(q.log())
        check(q.click(111, 355, shot), 'Not clicked: Use (file picker)')
        check(q.wait_log(r'picked blank\.adf', 10, start=n), 'Not chosen: blank.adf')
        time.sleep(1)
        q.screendump(os.path.join(d, 'floppy_options.ppm'))
        check(q.click(319, 355, shot), 'Not clicked: Save (Floppy Options)')
        check(q.wait_log(r'DF0: DH0:Floppies/hw\.adf', 20), 'Not loaded: DF0: from DH0:Floppies/hw.adf')
        check(q.wait_log(r'DF1: Mac:Floppies/blank\.adf', 20), 'Not loaded: DF1: from the HFS Floppies folder')
        ms = q.wait_log(r'settings saved to block (\d+)', 20)
        check(ms, 'Not saved: settings')
        sblk = int(ms.group(1))
        time.sleep(1)
        check(q.click(111, 355, shot), 'Not clicked: Use (Hardware Options)')
        time.sleep(1)
        start = len(q.log())
        check(q.click(165, 355, shot), 'Not clicked: Boot')
        m = q.wait_log(r'boot #02', 60, start=start)
        check(m, 'Not rebooted: no second boot')
        check(q.wait_log(r'trackdisk\.device: 4 drives', 30, start=m.start()), 'Not applied: 4 Drives')
        m2 = q.wait_log(r'\[fdhw\] done, errors ([0-9a-f]+)', 120, start=m.start())
        check(m2 and m2.group(1) == '0000', 'Not passed: hardware test booted from the drawer file')
        check(q.wait_log(r'DF0: written back to DH0:Floppies/hw\.adf', 120, start=m2.end()), 'Not written back: hw.adf')
        check(q.wait_log(r'track 150 as written at the last start', 120, start=m2.end()), 'Not booted again: the written-back disk')
        check(q.wait_log(r'SetSwitch on', 120, start=m2.end()), 'Not reached: Workbench')
        no_bad(q)
    back = os.path.join(d, 'hw-after.adf')
    if os.path.exists(back): os.remove(back)
    sh([XDF, hdf, 'read', 'Floppies/hw.adf', back])
    data = open(back, 'rb').read()
    blk = 150 * 11
    want = bytes(((blk + i // 512) * 13 + i % 512 + 0x55) & 255 for i in range(11 * 512))
    check(data[blk * 512:(blk + 11) * 512] == want, 'Not written back: track 150 of Floppies/hw.adf')
    with open(img, 'rb') as f:
        f.seek(sblk * 512); blkp = f.read(512)
    check(blkp[256:260] == b'PICK' and blkp[264] == 0x82 and blkp[266:275] == b'Floppies\0',
          'Not saved: the search choice (%s)' % blkp[256:300].hex())
    os.remove(hdf); os.remove(img)
    return '4 Drives; picker: Folder 2, Subdirectories 3, Whole Disk 4 files, saved; DF0: DH0:Floppies/hw.adf booted, written back in place; DF1: HFS'


PFS3AIO = os.environ.get('PFS3AIO', '/Volumes/osport/resources/tools/amiga/AmiFUSE/amitools/test/progs/pfs3aio')
SFS_LHA = os.environ.get('SFS_LHA', '/Volumes/osport/resources/soft/amigaos/m68k/aminet/SFS.lha')
RDBTOOL = os.path.join(os.path.dirname(XDF), 'rdbtool')


def sfs_file(d):
    """SmartFilesystem 1.279 from the Aminet archive disk/misc/SFS.lha, unpacked into a new directory of d"""
    x = os.path.join(d, 'sfs')
    os.makedirs(x)
    name = 'Smartfilesystem/AmigaOS3.x/L/SmartFilesystem'
    sh(['lha', '-xqw=' + x, SFS_LHA, name])
    return os.path.join(x, name)


def rdb_image(path, sfs):
    """a 22 MB disk image with a Rigid Disk Block (rdbtool of amitools; 32 blocks a cylinder, 16 cylinders
    for the block lists): RDH0 (FFS, bootable, formatted, cylinders 16-271), PDH0 (PFS3, 272-719) and SDH0
    (SFS, 720-1231), with pfs3aio 19.2 and SmartFilesystem 1.279 in LoadSegBlocks"""
    sh([RDBTOOL, path, 'create', 'size=22M', '+', 'init', 'rdb_cyls=16', '+', 'fsadd', PFS3AIO, 'dostype=PFS3', 'version=19.2', '+',
        'fsadd', sfs, 'dostype=SFS0', 'version=1.279', '+', 'add', 'size=4MiB', 'name=RDH0', 'dostype=DOS1', 'bootable=true', 'pri=0', '+',
        'add', 'size=7MiB', 'name=PDH0', 'dostype=PFS3', '+', 'add', 'size=8MiB', 'name=SDH0', 'dostype=SFS0'])
    sh([XDF, path, 'open', 'part=0', '+', 'format', 'RdbFFS', 'ffs'])


def ffs_key(img, path):
    """header block of a file or drawer of an FFS volume image (512-byte blocks, 2 reserved blocks, the root
    block in the middle; hash table longs 6-77, name at +432, hash chain +496, as cart/floppy/adffile.c)"""
    with open(img, 'rb') as f:
        blk = (os.path.getsize(img) // 512 + 1) // 2
        for name in path.split('/'):
            want = name.upper().encode('latin-1')
            h = len(want)
            for c in want: h = (h * 13 + c) & 0x7FF
            f.seek(blk * 512 + 24 + 4 * (h % 72))
            k = struct.unpack('>I', f.read(4))[0]
            while k:
                f.seek(k * 512); e = f.read(512)
                if e[433:433 + e[432]].upper() == want: break
                k = struct.unpack_from('>I', e, 496)[0]
            check(k, 'Not found: %s in %s' % (path, os.path.basename(img)))
            blk = k
    return blk


def drives_record(hdfs=(), sys_kind=0, sys_path='', kick='', tried=False):
    """a drives record (drives.h): hdfs = (kind, flags, key, size, name, drawer) per disk; kind 3 the AmigaDOS
    boot partition, 4 the HFS boot partition; flags 1 Boot Device, 2 Write Protected; kick: the Kickstart file's name,
    tried: marked as started and not come up (DRVF_TRY)"""
    r = bytearray(512)
    struct.pack_into('>II', r, 0, 0x44525653, 1)
    r[12] = sys_kind
    if kick:
        r[13] = 3 if tried else 1
        r[380:380 + len(kick)] = kick.encode('latin-1')
    p = sys_path.encode('latin-1')
    r[14:14 + len(p)] = p
    for i, (kind, flags, key, size, name, drawer) in enumerate(hdfs):
        o = 12 + 96 + 68 * i
        struct.pack_into('>BBHII', r, o, kind, flags, 0, key, size)
        r[o + 12:o + 12 + len(name)] = name.encode('latin-1')
        r[o + 44:o + 44 + len(drawer)] = drawer.encode('latin-1')
    struct.pack_into('>I', r, 8, ~sum(struct.unpack('>125I', r[12:])) & 0xFFFFFFFF)
    return bytes(r)


def put_drives_record(img, rec, n=0):
    """the saved drives record of a boot image (n = 0), or profile n's: block 11 + n before the settings block"""
    start, count = apm_partition(img, b'AOS31_Payload')
    with open(img, 'r+b') as f:
        f.seek((start + count - 12 - n) * 512); f.write(rec)


def saved_drives_record(img):
    """the saved drives record of a boot image, 512 bytes"""
    start, count = apm_partition(img, b'AOS31_Payload')
    with open(img, 'rb') as f:
        f.seek((start + count - 12) * 512); return f.read(512)


def hfs_edit(img, d, cmds):
    """hfsutils commands on the HFS partition of a boot image (the first Apple_HFS entry of its map)"""
    hfs = os.path.join(d, 'hfs.img')
    first, count = apm_partition(img, b'Apple_HFS')
    with open(img, 'rb') as f:
        f.seek(first * 512); part = f.read(count * 512)
    with open(hfs, 'wb') as f: f.write(part)
    env = dict(os.environ, HOME=d)
    out = []
    for c in [['hmount', hfs]] + cmds + [['humount']]:
        r = subprocess.run(c, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        check(r.returncode == 0, 'Not done: %s (%s)' % (' '.join(c[:2]), r.stdout.strip()))
        out.append(r.stdout)
    with open(hfs, 'rb') as f: part = f.read()
    with open(img, 'r+b') as f:
        f.seek(first * 512); f.write(part)
    return hfs, out


def t_hdf(args, d):
    """Disk image files as hard disks (drives/drives.c, docs/drives.md). DH0:HDF holds boot.hdf (one FFS
    partition with a Startup-Sequence) and rdb.hdf (a Rigid Disk Block with an FFS partition RDH0, a PFS3
    partition PDH0 and an SFS partition SDH0, pfs3aio 19.2 and SmartFilesystem 1.279 in its LoadSegBlocks);
    the HFS boot partition's HDF holds mac.hdf
    (one FFS partition), written into the holes of a full volume: more than 3 extents, the further ones in
    the extents overflow file. Early Startup Control, Hardware Options, Hard Disk Options...: Disk 1-3 from the
    file picker, Boot Device Disk 1, Save, Use, Boot. After the ColdReboot the three files are units 16-18,
    their partitions are mounted, and the system starts from boot.hdf: its Startup-Sequence lists itself,
    writes to RDH0:, formats PDH0: and SDH0: and writes to them, and writes to the image on HFS. A second Mac startup
    on the same disks attaches and boots the image from the saved record. The files are then read back on
    the host: through the FFS volume and the HFS partition that hold them. A third start with Disk 3
    write protected in the record leaves the HFS partition as it was."""
    fst = os.path.join(OUT, 'fstest')
    hdf = prep_hdf(args, d)
    fmt = os.path.join(d, 'Format')
    sh([XDF, hdf, 'read', 'System/Format', fmt])
    sfs = sfs_file(d)
    ss = os.path.join(d, 'ss')
    with open(ss, 'w') as f:
        f.write('\n'.join(['C:fstest TREE SYS: SYS:tree.txt', 'echo "written on the image" >RDH0:on-rdb.txt',
                           'C:Format DRIVE PDH0: NAME PFSVol QUICK NOICONS <NIL:', 'echo "written on PFS3" >PDH0:on-pfs.txt',
                           'C:fstest TREE PDH0: SYS:pfs.txt', 'C:Format DRIVE SDH0: NAME SFSVol QUICK NOICONS <NIL:',
                           'echo "written on SFS" >SDH0:on-sfs.txt', 'C:fstest TREE SDH0: SYS:sfs.txt',
                           'echo "written on HFS" >MacImage:on-mac.txt',
                           'C:fstest TREE MacImage: SYS:mac.txt', '']))
    boot, rdb, mac = (os.path.join(d, n) for n in ('boot.hdf', 'rdb.hdf', 'mac.hdf'))
    sh([XDF, boot, 'create', 'size=4M', '+', 'format', 'ImageBoot', 'ffs', '+', 'makedir', 's', '+', 'makedir', 'c', '+',
        'write', ss, 's/startup-sequence', '+', 'write', fst, 'c/fstest', '+', 'write', fmt, 'c/Format'])
    rdb_image(rdb, sfs)
    sh([XDF, mac, 'create', 'size=1M', '+', 'format', 'MacImage', 'ffs'])
    sh([XDF, hdf, 'makedir', 'HDF', '+', 'write', boot, 'HDF/boot.hdf', '+', 'write', rdb, 'HDF/rdb.hdf'])
    img = boot_copy(d)
    # mac.hdf in more than 3 extents: files of 100 KB until less than 150 KB are free (master directory
    # block: drAlBlkSiz +20, drFreeBks +34), every second of the first 24 deleted, mac.hdf into the holes
    with open(img, 'rb') as f:
        f.seek(96 * 512 + 1024); m = f.read(64)
    nfill = (struct.unpack_from('>H', m, 34)[0] * struct.unpack_from('>I', m, 20)[0] - 150 * 1024) // (100 * 1024)
    check(nfill >= 24, 'Not made: 24 files of 100 KB on the HFS partition (room for %d)' % nfill)
    fill = os.path.join(d, 'fill')
    with open(fill, 'wb') as f: f.write(b'\x55' * (100 * 1024))
    part, _ = hfs_edit(img, d, [['hmkdir', ':HDF'], ['hmkdir', ':Fill']] + [['hcopy', '-r', fill, ':Fill:f%02d' % i] for i in range(nfill)] +
                       [['hdel'] + [':Fill:f%02d' % i for i in range(0, 24, 2)], ['hcopy', '-r', mac, ':HDF:mac.hdf']])
    with open(part, 'rb') as f: before = f.read()
    lst = os.path.join(d, 'list')
    with open(lst, 'w') as f: f.write('HDF/mac.hdf\n')
    w = sh([os.path.join(OUT, 'hfscat_test'), part, '0', lst]).strip().split('\t')
    size = os.path.getsize(mac)
    with open(mac, 'rb') as f: crc = zlib.crc32(f.read())
    check(len(w) == 5 and int(w[1]) == size and int(w[3], 16) == crc, 'Not found: mac.hdf on the HFS partition (%s)' % ' '.join(w)[:120])
    nruns = int(w[2])
    check(nruns > 3, 'Not made: mac.hdf in more than 3 extents (%d)' % nruns)
    inside = set()                                             # the file's blocks in the partition, as byte offsets
    for run in w[4].split(','):
        b, n = (int(x) for x in run.split(':'))
        inside.update(range(b * 512, (b + n) * 512, 512))
    for f in (boot, rdb, mac, part, fill): os.remove(f)
    shot = os.path.join(d, 'p.ppm')
    disks = scsi(0, img, snapshot=False) + scsi(1, hdf, snapshot=False)
    mounted = ((r'\[hdf\] HDF/boot\.hdf: unit 16, 7808 blocks', 'boot.hdf as unit 16'),
               (r'\[hdf\] DH1: unit 16, 7808 blocks, DosType 444F5301, boot priority 2\n', 'boot.hdf as DH1 at boot priority 2'),
               (r'\[hdf\] RDH0: unit 17, cylinders 16-271, DosType 444F5301, boot priority -12\n', 'RDH0 of rdb.hdf'),
               (r'\[hdf\] filesystem 50465303 version 19\.2 from the image, \d+ bytes\n', 'the PFS3 filesystem of rdb.hdf'),
               (r'\[hdf\] PDH0: unit 17, cylinders 272-719, DosType 50465303, boot priority -128\n', 'PDH0 of rdb.hdf'),
               (r'\[hdf\] filesystem 53465300 version 1\.279 from the image, \d+ bytes\n', 'the SFS filesystem of rdb.hdf'),
               (r'\[hdf\] SDH0: unit 17, cylinders 720-1231, DosType 53465300, boot priority -128\n', 'SDH0 of rdb.hdf'),
               (r'\[hdf\] Mac:HDF/mac\.hdf: unit 18, %d blocks in %d runs ' % (size // 512, nruns), 'mac.hdf as unit 18 in %d runs' % nruns),
               (r'\[hdf\] DH2: unit 18, \d+ blocks, DosType 444F5301, boot priority -13\n', 'mac.hdf as DH2'))
    ran = ((r'\[fstest\] tree SYS:: \d+ objects, \d+ bytes, 0 problems', 'boot.hdf (its Startup-Sequence)'),
           (r'\[fstest\] tree PDH0:: 1 objects, \d+ bytes, 0 problems', 'the PFS3 partition after Format'),
           (r'\[fstest\] tree SDH0:: \d+ objects, \d+ bytes, 0 problems', 'the SFS partition after Format'),
           (r'\[fstest\] tree MacImage:: 1 objects, \d+ bytes, 0 problems', 'the image on the HFS partition'))
    with Q.Qemu('hdf', d, disks) as q:
        check(q.wait_log(r'taking over', 60), 'Not reached: stage 2 countdown')
        q.mouse_button(1)
        check(q.wait_log(r'Early Startup Control', 60), 'Not opened: Early Startup Control')
        q.mouse_button(0); time.sleep(2)
        check(q.click(465, 118, shot), 'Not clicked: Hardware Options...')
        time.sleep(1)
        check(q.click(284, 183, shot), 'Not clicked: Hard Disk Options...')
        time.sleep(2)
        for k, (y, row, name) in enumerate(((92, 69, 'boot.hdf'), (128, 84, 'rdb.hdf'), (164, 100, 'mac.hdf'))):
            n = len(q.log())
            check(q.click(260, y, shot), 'Not clicked: Disk %d cycle (Image File...)' % (k + 1))
            check(q.wait_log(r'\[fd\] search HDF: 3 files\n', 30, start=n), 'Not found: Folder HDF, 3 files')
            time.sleep(1)
            if not k: q.screendump(os.path.join(d, 'picker.ppm'))
            check(q.click(100, row, shot), 'Not clicked: %s in the list' % name)
            n = len(q.log())
            check(q.click(111, 355, shot), 'Not clicked: Use (file picker)')
            check(q.wait_log(r'picked ' + re.escape(name), 10, start=n), 'Not chosen: ' + name)
            time.sleep(1)
        check(q.click(260, 248, shot), 'Not clicked: Boot Device cycle (Disk 1)')
        q.screendump(os.path.join(d, 'hard_disk_options.ppm'))
        n = len(q.log())
        check(q.click(319, 355, shot), 'Not clicked: Save (Hard Disk Options)')
        for line in (r'disk 1: HDF/boot\.hdf, flags 1\n', r'disk 2: HDF/rdb\.hdf, flags 0\n', r'disk 3: Mac:HDF/mac\.hdf, flags 0\n'):
            check(q.wait_log(r'\[bootmenu\] ' + line, 10, start=n), 'Not taken: ' + line[:6])
        check(q.wait_log(r'settings saved to block', 20, start=n), 'Not saved: settings')
        time.sleep(1)
        check(q.click(111, 355, shot), 'Not clicked: Use (Hardware Options)')
        time.sleep(1)
        start = len(q.log())
        check(q.click(165, 355, shot), 'Not clicked: Boot')
        m = q.wait_log(r'boot #02', 60, start=start)
        check(m, 'Not rebooted: no second boot')
        for rx, what in mounted: check(q.wait_log(rx, 30, start=m.start()), 'Not attached: ' + what)
        for rx, what in ran: check(q.wait_log(rx, 120, start=m.start()), 'Not run: ' + what)
        time.sleep(3)
        no_bad(q)
    with Q.Qemu('hdf-saved', os.path.join(d, 'saved'), disks) as q:
        for rx, what in mounted: check(q.wait_log(rx, 90), 'Not attached at the next Mac startup: ' + what)
        for rx, what in ran: check(q.wait_log(rx, 120), 'Not run at the next Mac startup: ' + what)
        time.sleep(3)
        no_bad(q)
    back = os.path.join(d, 'back.hdf')
    def image(path):
        if os.path.exists(back): os.remove(back)
        sh([XDF, hdf, 'read', path, back])
    image('HDF/boot.hdf')
    names = sh([XDF, back, 'list'])
    check(all(n in names for n in ('tree.txt', 'pfs.txt', 'sfs.txt', 'mac.txt')), 'Not written: the listings on boot.hdf (%s)' % names[:200])
    for n in ('pfs.txt', 'sfs.txt', 'mac.txt'):
        p = os.path.join(d, n)
        if os.path.exists(p): os.remove(p)
        sh([XDF, back, 'read', n, p])
    check(list(fs_listing(os.path.join(d, 'pfs.txt'))) == ['on-pfs.txt'], 'Not written: on-pfs.txt on the PFS3 partition')
    check('on-sfs.txt' in fs_listing(os.path.join(d, 'sfs.txt')), 'Not written: on-sfs.txt on the SFS partition')
    check(list(fs_listing(os.path.join(d, 'mac.txt'))) == ['on-mac.txt'], 'Not written: on-mac.txt on the image of the HFS partition')
    image('HDF/rdb.hdf')
    check(sh([XDF, back, 'open', 'part=0', '+', 'type', 'on-rdb.txt']).strip() == 'written on the image', 'Not written: RDH0:on-rdb.txt in rdb.hdf')
    with open(back, 'rb') as f:
        f.seek(272 * 32 * 512); sig = f.read(4)
        f.seek(720 * 32 * 512); sig2 = f.read(4)
    check(sig == b'PFS\x01', 'Not formatted: the PFS3 partition of rdb.hdf (%s)' % sig.hex())
    check(sig2 == b'SFS\x00', 'Not formatted: the SFS partition of rdb.hdf (%s)' % sig2.hex())
    part, out = hfs_edit(img, d, [['hcopy', '-r', ':HDF:mac.hdf', back]])
    with open(part, 'rb') as f: after = f.read()
    changed = [i for i in range(0, len(after), 512) if after[i:i + 512] != before[i:i + 512]]
    check(changed and all(i in inside for i in changed),
          'Not in place: %d changed blocks of the HFS partition, %d outside mac.hdf' % (len(changed), sum(1 for i in changed if i not in inside)))
    check(sh([XDF, back, 'type', 'on-mac.txt']).strip() == 'written on HFS', 'Not written: on-mac.txt in mac.hdf on the HFS partition')
    os.remove(back); os.remove(part)
    # Write Protected for Disk 3 in the saved record (drives.h: the block 11 before the settings block, the
    # payload partition's last; slot 3's flags, DRVF_WPROT 2; the sum ~(longs 3-127)): the next start writes
    # nothing to the HFS partition
    start, count = apm_partition(img, b'AOS31_Payload')
    with open(img, 'r+b') as f:
        f.seek((start + count - 12) * 512); rec = bytearray(f.read(512))
        check(rec[:4] == b'DRVS' and rec[12 + 96 + 2 * 68] == 4, 'Not saved: the drives record (%s)' % rec[:16].hex())
        rec[12 + 96 + 2 * 68 + 1] |= 2
        struct.pack_into('>I', rec, 8, ~sum(struct.unpack('>125I', rec[12:])) & 0xFFFFFFFF)
        f.seek((start + count - 12) * 512); f.write(rec)
    with Q.Qemu('hdf-wprot', os.path.join(d, 'wprot'), disks) as q:
        check(q.wait_log(ran[1][0], 180), 'Not run with Disk 3 write protected: ' + ran[1][1])
        time.sleep(8)
        check('tree MacImage:' not in q.log(), 'Not refused: the write to the write-protected image')
        no_bad(q)
    with open(img, 'rb') as f:
        f.seek(96 * 512)
        check(f.read(len(after)) == after, 'Not protected: the HFS partition changed with Disk 3 write protected')
    return 'boot.hdf (FFS), rdb.hdf (RDB: FFS, PFS3 19.2 and SFS 1.279 from its LoadSegBlocks) and mac.hdf on HFS (%d extents) chosen in the picker, saved; booted from boot.hdf, written in place (HFS: %d blocks changed, all inside the file), again at the next Mac startup; Write Protected: nothing written' % (nruns, len(changed))


def t_folder(args, d):
    """Folder disks (folderfs/handler.c, docs/drives.md "Folder disks"). Mount entries FD1: to FD4: show a
    drawer on FFS (DH0:Folders/One), on PFS3 and on SFS (partitions of an image file with a Rigid Disk
    Block, formatted in the run) and on HFS (the filesystem handler with WRITE, a volume at SCSI ID 2).
    Through each: Copy SYS:C ALL CLONE, Rename into the root, Delete, Protect, Filenote, MakeDir,
    a step above the root refused; the tree read through the folder disk equals the tree read through the
    drawer's own path, and its files equal SYS:C with the changes made. Notification (bench/fstest NOTIFY)
    and 150 random operations (STRESS) give through the folder disk what they give on a drawer next to it
    (the model of STRESS is the Mac filesystem handler's: no mismatch on HFS). On the host: the FFS drawer through xdftool, fsck_hfs on the HFS
    volume. A second Mac startup with the system folder DH0:Folders/Sys in the drives record (a copy of
    the volume's own system): the folder is the boot volume, Workbench starts from it."""
    fst = os.path.join(OUT, 'fstest')
    hdf = prep_hdf(args, d, [(fst, 'c/fstest')])
    sfs = sfs_file(d)
    tree = os.path.join(d, 'tree')
    sh([XDF, hdf, 'unpack', tree])                      # the volume's system as a drawer of its own
    us2 = os.path.join(d, 'us2')
    with open(us2, 'w') as f: f.write('echo "from the folder" >SYS:folder.txt\nC:fstest TREE SYS:S SYS:tree.txt\n')
    sh([XDF, hdf, 'makedir', 'Folders', '+', 'makedir', 'Folders/One', '+', 'write', tree, 'Folders/Sys'])
    subprocess.run([XDF, hdf, 'delete', 'Folders/Sys/S/User-Startup'], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    sh([XDF, hdf, 'write', us2, 'Folders/Sys/S/User-Startup'])
    shutil.rmtree(tree)
    for x in ('tree.xdfmeta', 'tree.blkdev', 'tree.bootcode'):
        if os.path.exists(os.path.join(d, x)): os.remove(os.path.join(d, x))
    rdb, mac = os.path.join(d, 'rdb.hdf'), os.path.join(d, 'mac.hda')
    rdb_image(rdb, sfs)
    hfs_image(mac, 10, 'MacVol')
    sh([XDF, hdf, 'makedir', 'HDF', '+', 'write', rdb, 'HDF/rdb.hdf'])
    size = os.path.getsize(rdb)
    os.remove(rdb)
    fs_install(hdf, '--write')
    disks_ = (('FD1', 'DH0:Folders/One', 'One'), ('FD2', 'PDH0:Deep/Two', 'Two'), ('FD3', 'SDH0:Three', 'Three'), ('FD4', 'MAC1:Four', 'Four'))
    sh(PY + [os.path.join(BOOT, 'folderfs', 'install.py'), hdf] + ['%s=%s' % (n, p) for n, p, _ in disks_])
    lines = ['FailAt 21', 'SYS:System/Format DRIVE PDH0: NAME PFSVol QUICK NOICONS <NIL:', 'SYS:System/Format DRIVE SDH0: NAME SFSVol QUICK NOICONS <NIL:',
             'MakeDir PDH0:Deep', 'MakeDir PDH0:Deep/Two', 'MakeDir SDH0:Three', 'MakeDir MAC1:Four', 'fstest TREE SYS:C SYS:c.txt']
    for k, (n, p, _) in enumerate(disks_):
        lines += ['Copy SYS:C %s:C ALL CLONE QUIET' % n, 'Rename %s:C/Type %s:Typ2' % (n, n), 'Delete %s:C/Sort QUIET' % n,
                  'Protect %s:C/Dir +s' % n, 'Filenote %s:C/List "a comment"' % n, 'MakeDir %s:Empty' % n,
                  'fstest NOTIFY %s:C' % n, 'fstest STRESS %s:stress %d 150' % (n, 5 + k),
                  'List >NIL: %s:/' % n, 'IF NOT WARN', '  echo "%s" >>SYS:escaped.txt' % n, 'ENDIF',
                  'fstest TREE %s: SYS:%s.txt' % (n, n), 'fstest TREE %s SYS:%s-under.txt' % (p, n)]
    lines += ['List >SYS:updown.txt FD1:C//', 'Info >SYS:info.txt']
    # notification and the random operations once more on a drawer next to each folder: the filesystem's
    # own answer (bench/fstest's model is the Mac filesystem handler's). STRESS leaves its volume inhibited,
    # so these runs come last, the boot volume's at the end (it stays in use and is not inhibited).
    for k, (n, p, _) in reversed(list(enumerate(disks_))):
        lines += ['MakeDir %s-direct' % p, 'fstest NOTIFY %s-direct' % p, 'fstest STRESS %s-direct/stress %d 150' % (p, 5 + k)]
    lines += ['fstest TREE SYS:S SYS:done.txt']
    us = os.path.join(d, 'us')
    with open(us, 'w') as f: f.write(''.join(l + '\n' for l in lines))
    sh([XDF, hdf, 'write', us, 's/User-Startup'])
    img = boot_copy(d)
    image = (3, 0, ffs_key(hdf, 'HDF/rdb.hdf'), size, 'rdb.hdf', 'HDF')
    put_drives_record(img, drives_record([image]))
    disks = scsi(0, img, snapshot=False) + scsi(1, hdf, snapshot=False) + scsi(2, mac, snapshot=False)
    with Q.Qemu('folder', d, disks) as q:
        check(q.wait_log(r'\[fstest\] tree SYS:S: \d+ objects', 900), 'Not completed: the folder disk script (%s)' %
              ' / '.join(re.findall(r'\[fstest\] (?:MISMATCH|not|stress|notify)[^\n]*', q.log())[-3:]))
        log = q.log()
        time.sleep(3)
        no_bad(q)
    for n, p, _ in disks_:
        check(re.search(r'\[folder\] %s: volume made' % re.escape(p), log), 'Not attached: %s on %s' % (n, p))
    # per disk two answers, the filesystem's own and the one through the folder disk: they are to be equal
    notes = re.findall(r'\[fstest\] notify (passed|FAILED)', log)
    runs = re.findall(r'\[fstest\] stress: (\d+ operations, \d+ mismatches, \d+ files, \d+ directories, \d+ bytes)', log)
    check(len(notes) == 8 and len(runs) == 8, 'Not run: notification and random operations, twice per disk (%d and %d of 8)' % (len(notes), len(runs)))
    for k, (n, p, _) in enumerate(disks_):                 # log order: FD1-FD4, then the drawers next to FD4-FD1
        check(notes[k] == notes[7 - k], 'Not equal: notification through %s: (%s) and on %s (%s)' % (n, notes[k], p, notes[7 - k]))
        check(runs[k] == runs[7 - k], 'Not equal: random operations through %s: (%s) and on %s (%s)' % (n, runs[k], p, runs[7 - k]))
    check(notes[1:4] == ['passed'] * 3, 'Not notified: through the folder disks on PFS3, SFS and HFS (%s)' % ' '.join(notes))
    check(' 0 mismatches' in runs[3] and len(re.findall(r'\[fstest\] stress passed', log)) == 2, 'Not passed: random operations on HFS, through FD4: and directly (%s)' % runs[3])
    c = fs_listing(fs_get(hdf, d, 'c.txt'), full=True)
    nobj = []
    for n, p, vol in disks_:
        a, b = fs_listing(fs_get(hdf, d, n + '.txt'), full=True), fs_listing(fs_get(hdf, d, n + '-under.txt'), full=True)
        check(a == b, 'Not equal: %s: read through the folder disk and through %s (%d and %d objects, first difference %s)' %
              (n, p, len(a), len(b), sorted(set(a.items()) ^ set(b.items()))[:1]))
        check('Typ2' in a and 'C/Type' not in a and 'C/Sort' not in a and a.get('Empty', ('',))[0] == 'D', 'Not as changed: the tree of %s' % n)
        for k, v in c.items():
            if k in ('Type', 'Sort'): continue
            w = list(v)
            if k == 'Dir': w[3] |= 0x40
            if k == 'List': w[5] = 'a comment'
            check(a.get('C/' + k) == tuple(w), 'Not equal to SYS:C after Copy CLONE: %s:C/%s (%s, %s)' % (n, k, tuple(w), a.get('C/' + k)))
        nobj.append(len(a))
    check(not os.path.exists(os.path.join(d, 'escaped.txt')) and subprocess.run([XDF, hdf, 'read', 'escaped.txt', os.path.join(d, 'escaped.txt')],
          stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode != 0, 'Not refused: a step above the root of a folder disk')
    check('Typ2' in open(fs_get(hdf, d, 'updown.txt'), 'rb').read().decode('latin-1'), 'Not listed: FD1:C// (the root)')
    info = open(fs_get(hdf, d, 'info.txt'), 'rb').read().decode('latin-1')
    for n, p, vol in disks_:
        check(re.search(r'^%s:.* %s\s*$' % (n, vol), info, re.M), 'Not shown by Info: %s: as volume %s (%s)' % (n, vol, info[:300]))
    one = sh([XDF, hdf, 'list', 'Folders/One']) + sh([XDF, hdf, 'list', 'Folders/One/C'])
    check(re.search(r'^\s+Typ2\s', one, re.M) and not re.search(r'^\s+Sort\s', one, re.M) and re.search(r'^\s+Dir\s+\d+\s+-s', one, re.M),
          'Not in the drawer on the host: the changes made through FD1: (%s)' % ' / '.join(l.strip() for l in one.split('\n') if re.search(r'Typ2|Sort| Dir ', l)))
    fsck_hfs(mac)
    env = dict(os.environ, HOME=d)
    sh(['hmount', mac], env=env)
    ls = sh(['hls', ':Four'], env=env)
    sh(['humount'], env=env)
    check('Typ2' in ls and 'Empty' in ls, 'Not in the drawer on the HFS volume: the changes made through FD4: (%s)' % ls[:200])
    # the system folder: the drives record names DH0:Folders/Sys; the folder is the boot volume
    put_drives_record(img, drives_record([image], 3, 'Folders/Sys'))
    with Q.Qemu('folder-boot', os.path.join(d, 'boot'), disks) as q:
        check(q.wait_log(r'\[hdf\] FD0: system folder DH0:Folders/Sys, boot priority 3\n', 90), 'Not made: the device node of the system folder')
        check(q.wait_log(r'\[folder\] DH0:Folders/Sys: volume made', 60), 'Not attached: the system folder')
        check(q.wait_log(r'\[fstest\] tree SYS:S: \d+ objects, \d+ bytes, 0 problems', 120), 'Not run: the Startup-Sequence of the system folder')
        check(q.wait_log(r'SetSwitch on', 120), 'Not reached: Workbench from the system folder')
        time.sleep(10)
        check('[fstest] stress' not in q.log(), 'Run: the Startup-Sequence of the partition instead of the folder')
        no_bad(q)
    got = os.path.join(d, 'folder.txt')
    sh([XDF, hdf, 'read', 'Folders/Sys/folder.txt', got])
    check(open(got).read().strip() == 'from the folder', 'Not written: SYS:folder.txt into the system folder')
    return 'FFS, PFS3, SFS and HFS drawers as FD1-FD4: (%s objects): Copy CLONE, Rename, Delete, Protect, Filenote equal through both paths; notification and 150 random operations as on the filesystem itself (HFS: no mismatch); step above the root refused; fsck_hfs clean; Workbench started from the system folder DH0:Folders/Sys' % ', '.join(str(x) for x in nobj)


def folder_copy(src, dst, path, d):
    """the tree of the volume image src as the drawer path of the volume image dst: xdftool unpack and
    write, then the script and pure bits of the files that have them (the unpack's metadata file:
    "name:protection,date,comment" a line)"""
    tree = os.path.join(d, 'tree')
    def clean():
        for x in ('', '.xdfmeta', '.blkdev', '.bootcode'):
            if os.path.isdir(tree + x): shutil.rmtree(tree + x)
            elif os.path.exists(tree + x): os.remove(tree + x)
    clean()
    sh([XDF, src, 'unpack', tree])
    sh([XDF, dst, 'write', tree, path])
    cmds = []
    with open(tree + '.xdfmeta', 'rb') as f:
        for line in f.read().decode('latin-1').split('\n')[1:]:
            name, _, rest = line.partition(':')
            prot = rest.split(',')[0]
            if name and ('s' in prot or 'p' in prot): cmds.append(['protect', path + '/' + name, prot])
    for i in range(0, len(cmds), 100):
        sh([XDF, dst] + [w for c in cmds[i:i + 100] for w in c + ['+']][:-1])
    clean()


def folder_move(hdf, path):
    """every object of the root of the volume image hdf into the new drawer path of that volume (xdftool
    rename: the objects change their directory, no file is copied); the number of objects moved"""
    import re
    names = re.findall(r'^  (\S.*?) +(?:DIR|\d+)  [-hsparwed]{8}  \d\d\.\d\d\.\d{4} ', sh([XDF, hdf, 'list', '/']), re.M)
    check(names, 'Not listed: the root of %s' % hdf)
    tmp = 'folder-move.tmp'
    sh([XDF, hdf, 'makedir', tmp])
    for i in range(0, len(names), 50):
        sh([XDF, hdf] + [w for n in names[i:i + 50] for w in ('rename', n, tmp + '/' + n, '+')][:-1])
    parts = path.split('/')
    for i in range(1, len(parts)): sh([XDF, hdf, 'makedir', '/'.join(parts[:i])])
    sh([XDF, hdf, 'rename', tmp, path])
    return len(names)


def t_sysfolder(args, d):
    """System folders (docs/drives.md "System folders"). DH0:Storage holds WB31 (a copy of the volume's own
    system), Mini (a Startup-Sequence and one command) and, with --advsp, CWB-ADVSP (the tree of a
    ClassicWB ADVSP volume image). Early Startup Control, Hardware Options, Hard Disk Options..., System
    Folder, Folder...: the picker "System Folders" lists them; Mini, Use; Profiles..., Save As "mini";
    System Folder WB31, Save, Boot: Workbench 3.1 starts from the folder disk FD0: on DH0:Storage/WB31. A
    Mac startup with key 1 held: profile 1, Mini's Startup-Sequence. A boot disk without the folder
    filesystem (module table entry cleared): the partition's Startup-Sequence starts with C:SystemFolder
    (amiga/sysfolder_install.py), which assigns the system to the folder and goes on in its
    Startup-Sequence: Workbench again. The folder's own Startup-Sequence calls C:SystemFolder as well, with
    its output in SYS:SystemFolder.out: empty as the boot volume of the folder disk and after the assigns.
    With --advsp: the record names Storage/CWB-ADVSP, ClassicWB
    starts from the folder disk (its S:User-Startup runs; a screen is kept). With --os39: a copy of that
    volume image with every object of its root moved into Storage/OS39 (no system in the root) is the only
    AmigaDOS disk, the record names Storage/OS39 and OS 3.9 starts from the folder disk."""
    fst = os.path.join(OUT, 'fstest')
    hdf = prep_hdf(args, d, [(fst, 'c/fstest')], ['C:fstest TREE SYS:Devs RAM:root.txt'])
    us = os.path.join(d, 'us2')
    with open(us, 'w') as f: f.write('echo "from WB31" >SYS:folder.txt\nC:fstest TREE SYS:S RAM:wb31.txt\n')
    folder_copy(hdf, hdf, 'Storage/WB31', d)
    sh([XDF, hdf, 'delete', 'Storage/WB31/S/User-Startup', '+', 'write', us, 'Storage/WB31/S/User-Startup'])
    # the folder's system runs the command as well, its output kept: none when SYS: is the folder already
    fss = os.path.join(d, 'folder-ss')
    sh([XDF, hdf, 'read', 'Storage/WB31/S/Startup-Sequence', fss])
    old = open(fss, 'rb').read()
    with open(fss, 'wb') as f: f.write(b'C:SystemFolder >SYS:SystemFolder.out\n' + old)
    sh([XDF, hdf, 'delete', 'Storage/WB31/S/Startup-Sequence', '+', 'write', fss, 'Storage/WB31/S/Startup-Sequence', '+',
        'write', os.path.join(OUT, 'SystemFolder'), 'Storage/WB31/C/SystemFolder'])
    def quiet(what):
        """the command's output in the folder: an empty file"""
        p = os.path.join(d, 'SystemFolder.out')
        if os.path.exists(p): os.remove(p)
        sh([XDF, hdf, 'read', 'Storage/WB31/SystemFolder.out', p])
        check(os.path.getsize(p) == 0, 'Not silent: C:SystemFolder in the folder %s (%s)' % (what, open(p, 'rb').read()[:80]))
        sh([XDF, hdf, 'delete', 'Storage/WB31/SystemFolder.out'])
    ss = os.path.join(d, 'ss')
    with open(ss, 'w') as f: f.write('C:fstest TREE SYS:C RAM:mini.txt\n')
    sh([XDF, hdf, 'makedir', 'Storage/Mini', '+', 'makedir', 'Storage/Mini/S', '+', 'makedir', 'Storage/Mini/C', '+',
        'write', ss, 'Storage/Mini/S/Startup-Sequence', '+', 'write', fst, 'Storage/Mini/C/fstest'])
    names = ['Mini', 'WB31']
    def system_copy(src):
        """a copy of a system's volume image with this build's Mac.card"""
        tmp = os.path.join(d, 'system.hdf')
        clone(src, tmp)
        sh(PY + [os.path.join(BOOT, 'p96', 'install.py'), tmp])
        return tmp
    def marked(vol, folder):
        """C:fstest in the system of that folder, and its line at the start of the system's S:User-Startup"""
        cu = os.path.join(d, 'us-folder')
        r = subprocess.run([XDF, vol, 'read', folder + '/S/User-Startup', cu], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        old = open(cu, 'rb').read() if r.returncode == 0 else b''
        with open(cu, 'wb') as f: f.write(b'C:fstest TREE SYS:Prefs/Env-Archive RAM:folder.txt\n' + old)
        subprocess.run([XDF, vol, 'delete', folder + '/S/User-Startup'], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        sh([XDF, vol, 'write', cu, folder + '/S/User-Startup', '+', 'write', fst, folder + '/C/fstest'])
        os.remove(cu)
    if args.advsp:
        tmp = system_copy(args.advsp)
        folder_copy(tmp, hdf, 'Storage/CWB-ADVSP', d)
        os.remove(tmp)
        marked(hdf, 'Storage/CWB-ADVSP')
        names = ['CWB-ADVSP'] + names
    sh(PY + [os.path.join(BOOT, 'amiga', 'sysfolder_install.py'), hdf])
    img = boot_copy(d)
    shot = os.path.join(d, 'p.ppm')
    disks = scsi(0, img, snapshot=False) + scsi(1, hdf, snapshot=False)
    row = lambda name: 69 + 16 * names.index(name)
    def started(q, folder, start, what):
        check(q.wait_log(r'\[hdf\] FD0: system folder DH0:Storage/%s, boot priority 3\n' % folder, 90, start=start), 'Not made: the device node of %s' % what)
        check(q.wait_log(r'\[folder\] DH0:Storage/%s: volume made' % folder, 60, start=start), 'Not attached: %s' % what)
    with Q.Qemu('sysfolder', d, disks) as q:
        check(q.wait_log(r'taking over', 60), 'Not reached: stage 2 countdown')
        q.mouse_button(1)
        check(q.wait_log(r'Early Startup Control', 60), 'Not opened: Early Startup Control')
        q.mouse_button(0); time.sleep(2)
        def pick(name, clicks):
            check(q.click(465, 118, shot), 'Not clicked: Hardware Options...')
            time.sleep(1)
            check(q.click(284, 183, shot), 'Not clicked: Hard Disk Options...')
            time.sleep(2)
            n = len(q.log())
            for _ in range(clicks):
                check(q.click(260, 284, shot), 'Not clicked: System Folder cycle')
                time.sleep(0.5)
            check(q.wait_log(r'\[bootmenu\] system folders in Storage: %d\n' % len(names), 30, start=n), 'Not found: %d system folders in Storage' % len(names))
            time.sleep(1)
            q.screendump(os.path.join(d, 'picker_%s.ppm' % name))
            check(q.click(100, row(name), shot), 'Not clicked: %s in the list' % name)
            n = len(q.log())
            check(q.click(111, 355, shot), 'Not clicked: Use (picker)')
            check(q.wait_log(r'picked ' + re.escape(name), 10, start=n), 'Not chosen: ' + name)
            time.sleep(1)
        pick('Mini', 1)                                # None -> Folder...
        n = len(q.log())
        check(q.click(111, 355, shot), 'Not clicked: Use (Hard Disk Options)')
        check(q.wait_log(r'\[bootmenu\] system folder: Storage/Mini\n', 10, start=n), 'Not taken: system folder Mini')
        time.sleep(1)
        check(q.click(111, 355, shot), 'Not clicked: Use (Hardware Options)')
        time.sleep(1)
        check(q.click(465, 214, shot), 'Not clicked: Profiles...')
        time.sleep(2)
        check(q.click(250, 276, shot), 'Not clicked: Name')
        for ch in 'mini': q.sendkey(ch); time.sleep(0.2)
        n = len(q.log())
        check(q.click(510, 96, shot), 'Not clicked: Save As')
        check(q.wait_log(r'\[bootmenu\] profile 1 saved: mini\n', 10, start=n), 'Not saved: profile 1 mini')
        check(q.click(527, 355, shot), 'Not clicked: Cancel (Profiles)')
        time.sleep(1)
        pick('WB31', 2)                                # the folder in the record -> None -> Folder...
        q.screendump(os.path.join(d, 'hard_disk_options.ppm'))
        n = len(q.log())
        check(q.click(319, 355, shot), 'Not clicked: Save (Hard Disk Options)')
        check(q.wait_log(r'\[bootmenu\] system folder: Storage/WB31\n', 10, start=n), 'Not taken: system folder WB31')
        check(q.wait_log(r'settings saved to block', 20, start=n), 'Not saved: settings')
        time.sleep(1)
        check(q.click(111, 355, shot), 'Not clicked: Use (Hardware Options)')
        time.sleep(1)
        start = len(q.log())
        check(q.click(165, 355, shot), 'Not clicked: Boot')
        m = q.wait_log(r'boot #02', 60, start=start)
        check(m, 'Not rebooted: no second boot')
        started(q, 'WB31', m.start(), 'the system folder WB31')
        check(q.wait_log(r'\[fstest\] tree SYS:S: \d+ objects', 120, start=m.start()), 'Not run: the Startup-Sequence of WB31')
        check(q.wait_log(r'SetSwitch on', 120, start=m.start()), 'Not reached: Workbench from WB31')
        time.sleep(10)
        check('tree SYS:Devs' not in q.log(), 'Run: the Startup-Sequence of the partition instead of the folder')
        no_bad(q)
    got = os.path.join(d, 'folder.txt')
    sh([XDF, hdf, 'read', 'Storage/WB31/folder.txt', got])
    check(open(got).read().strip() == 'from WB31', 'Not written: SYS:folder.txt into Storage/WB31')
    os.remove(got)
    sh([XDF, hdf, 'delete', 'Storage/WB31/folder.txt'])
    quiet('as the boot volume')
    with Q.Qemu('sysfolder-key', os.path.join(d, 'key'), disks) as q:
        check(q.wait_log(r'taking over', 90), 'Not reached: stage 2 countdown (key 1)')
        q.sendkey('1', 5000)
        m = q.wait_log(r'\[bootmenu\] profile 1: mini \(number key\), ColdReboot', 60)
        check(m, 'Not started: profile 1 by its number key')
        started(q, 'Mini', m.end(), 'the system folder Mini of profile 1')
        check(q.wait_log(r'\[fstest\] tree SYS:C: 1 objects', 90, start=m.end()), 'Not run: the Startup-Sequence of Mini')
        time.sleep(3)
        check('tree SYS:S:' not in q.log() and 'tree SYS:Devs' not in q.log(), 'Run: another Startup-Sequence than Mini\'s')
        no_bad(q)
    # a boot disk without the folder filesystem: module table entry 2 cleared (bm_calls.h: four longs from
    # long 2 + 4 * 2; long 127 the sum), two blocks before the settings block
    alone = os.path.join(d, 'nofolder.hda')
    clone(img, alone)
    start, count = apm_partition(alone, b'AOS31_Payload')
    with open(alone, 'r+b') as f:
        f.seek((start + count - 3) * 512); t = bytearray(f.read(512))
        check(t[:4] == b'BMOD' and struct.unpack_from('>I', t, 44)[0], 'Not found: the folder filesystem in the module table')
        t[40:56] = bytes(16)
        struct.pack_into('>I', t, 508, ~sum(struct.unpack('>127I', t[:508])) & 0xFFFFFFFF)
        f.seek((start + count - 3) * 512); f.write(t)
    with Q.Qemu('sysfolder-assign', os.path.join(d, 'assign'), scsi(0, alone, snapshot=False) + scsi(1, hdf, snapshot=False)) as q:
        check(q.wait_log(r'\[hdf\] Not started: system folder Storage/WB31 \(folder filesystem: not on the boot disk\)', 90), 'Not logged: no folder filesystem')
        check(q.wait_log(r'\[fstest\] tree SYS:S: \d+ objects', 120), 'Not run: the Startup-Sequence of WB31 through C:SystemFolder')
        check(q.wait_log(r'SetSwitch on', 120), 'Not reached: Workbench from WB31 through C:SystemFolder')
        time.sleep(10)
        check('tree SYS:Devs' not in q.log(), 'Run: the rest of the partition\'s Startup-Sequence')
        no_bad(q)
    sh([XDF, hdf, 'read', 'Storage/WB31/folder.txt', got])
    check(open(got).read().strip() == 'from WB31', 'Not assigned: SYS: to Storage/WB31 (SYS:folder.txt)')
    quiet('after the assigns')
    os.remove(alone)
    def folder_start(tag, folder, what, disks, shot_name, wait):
        """a Mac startup with the saved record naming Storage/<folder>: the system's S:User-Startup runs
        from the folder disk; its screen once it stays the same for 45 s below the title bar (within wait
        seconds), the number of its colours"""
        put_drives_record(img, drives_record([], 3, 'Storage/' + folder))
        with Q.Qemu(tag, os.path.join(d, tag), disks) as q:
            started(q, folder, 0, 'the system folder ' + folder)
            check(q.wait_log(r'\[fstest\] tree SYS:Prefs/Env-Archive: \d+ objects', 300), 'Not run: S:User-Startup of %s in the folder' % what)
            path, last, same, t0 = os.path.join(d, shot_name), None, 0, time.time()
            while same < 3:                            # the desktop: the same screen for 45 s below the title
                time.sleep(15)                         # bar and its clock (a program that loads for the
                w, h, rgb = q.screendump(path)         # desktop stands still for less)
                n = Q.colours((w, h, rgb))
                now = rgb[3 * w * 16:]
                same = same + 1 if now == last and n >= 4 else 0
                check(time.time() - t0 < wait, 'Not settled: the screen of %s within %d s (%d colours)' % (what, wait, n))
                last = now
            check('tree SYS:Devs' not in q.log(), 'Run: the Startup-Sequence of the partition instead of the one of %s' % what)
            no_bad(q)
        return n
    notes = []
    if args.advsp:
        n = folder_start('sysfolder-cwb', 'CWB-ADVSP', 'ClassicWB', disks, 'classicwb.ppm', 300)
        notes.append('ClassicWB ADVSP started from Storage/CWB-ADVSP (%d colours on its screen)' % n)
    else: notes.append('ClassicWB not started (no --advsp image)')
    if args.os39:
        os39 = system_copy(args.os39)
        moved = folder_move(os39, 'Storage/OS39')
        marked(os39, 'Storage/OS39')
        n = folder_start('sysfolder-os39', 'OS39', 'OS 3.9', scsi(0, img, snapshot=False) + scsi(1, os39, snapshot=False), 'os39.ppm', 480)
        os.remove(os39)
        notes.append('OS 3.9 started from Storage/OS39 of a partition without a system in its root (%d objects moved, %d colours on its screen)' % (moved, n))
    else: notes.append('OS 3.9 not started (no --os39 image)')
    return '%d system folders listed; Workbench 3.1 from Storage/WB31 (chosen in the menu, saved), Mini by profile 1 (key 1), WB31 by C:SystemFolder without the folder filesystem; %s' % (len(names), '; '.join(notes))


def t_macfolder(args, d):
    """A system folder on the Mac's HFS partition (docs/drives.md "System folders"). The boot disk has an HFS
    partition of 16 MB (make out/HD00_512-hfs16.hda). First start, from DH0: with MAC0: writable
    (cdfs/install.py --write): S:User-Startup copies the system into MAC0:Storage/WB31 (Copy SYS: ALL CLONE:
    the protection bits go into the handler's metadata files). Second start: Early Startup Control,
    Hardware Options, Hard Disk Options..., System Folder, Folder...: the picker lists WB31 of Mac:Storage;
    Use, Save, Boot. After the ColdReboot the drives module makes MAC0 on the filesystem handler of the boot
    disk (module 3, with WRITE) and FD0 on MAC0:Storage/WB31; the folder's Startup-Sequence runs, its
    User-Startup writes SYS:folder.txt, Workbench opens with Mac.card. Third start: a Mac startup, the
    folder from the saved record. On the host: folder.txt in the folder (hfsutils), none on DH0:, the HFS
    volume clean (fsck_hfs)."""
    fst = os.path.join(OUT, 'fstest')
    sh(['make', '-s', '-C', BOOT, 'out/HD00_512-hfs16.hda'])
    hdf = prep_hdf(args, d, [(fst, 'c/fstest')],
                   ['IF EXISTS MAC0:Storage/WB31/S/Startup-Sequence', '  echo "on the Mac volume" >SYS:folder.txt',
                    '  C:fstest TREE SYS:S RAM:s.txt', 'ELSE', '  MakeDir MAC0:Storage', '  MakeDir MAC0:Storage/WB31',
                    '  Copy SYS: MAC0:Storage/WB31 ALL CLONE QUIET', '  C:fstest TREE MAC0:Storage/WB31/S RAM:copy.txt', 'ENDIF'])
    sh(PY + [os.path.join(BOOT, 'cdfs', 'install.py'), hdf, '--write'])
    img = os.path.join(d, 'HD00_512.hda')
    clone(os.path.join(OUT, 'HD00_512-hfs16.hda'), img)
    shot = os.path.join(d, 'p.ppm')
    disks = scsi(0, img, snapshot=False) + scsi(1, hdf, snapshot=False)
    with Q.Qemu('macfolder-copy', os.path.join(d, 'copy'), disks) as q:
        m = q.wait_log(r'\[fstest\] tree MAC0:Storage/WB31/S: (\d+) objects, \d+ bytes, 0 problems', 900)
        check(m, 'Not copied: the system into MAC0:Storage/WB31')
        nobj = int(m.group(1))
        time.sleep(5)
        no_bad(q)
    part, out = hfs_edit(img, d, [['hls', ':Storage:WB31:S']])
    check('Startup-Sequence' in out[1], 'Not found: S/Startup-Sequence in the folder on the HFS partition')
    os.remove(part)
    def started(q, start):
        check(q.wait_log(r'\[hdf\] MAC0: unit 8, the Mac volume at block 96, filesystem handler of \d+ bytes from the boot disk\n', 90, start=start), 'Not made: the device node MAC0')
        check(q.wait_log(r'\[hdf\] FD0: system folder MAC0:Storage/WB31, boot priority 3\n', 30, start=start), 'Not made: the device node of the system folder')
        check(q.wait_log(r'\[folder\] MAC0:Storage/WB31: volume made', 90, start=start), 'Not attached: the system folder on the Mac volume')
        check(q.wait_log(r'\[fstest\] tree SYS:S: %d objects' % nobj, 300, start=start), 'Not run: the Startup-Sequence of the folder on the Mac volume')
        check(q.wait_log(r'SetSwitch on', 300, start=start), 'Not reached: Workbench from the folder on the Mac volume')
        time.sleep(10)
        check('tree MAC0:Storage/WB31/S' not in q.log()[start:], 'Run: the Startup-Sequence of DH0: instead of the folder')
        no_bad(q, start)
    with Q.Qemu('macfolder', d, disks) as q:
        check(q.wait_log(r'taking over', 60), 'Not reached: stage 2 countdown')
        q.mouse_button(1)
        check(q.wait_log(r'Early Startup Control', 60), 'Not opened: Early Startup Control')
        q.mouse_button(0); time.sleep(2)
        check(q.click(465, 118, shot), 'Not clicked: Hardware Options...')
        time.sleep(1)
        check(q.click(284, 183, shot), 'Not clicked: Hard Disk Options...')
        time.sleep(2)
        n = len(q.log())
        check(q.click(260, 284, shot), 'Not clicked: System Folder cycle (Folder...)')
        check(q.wait_log(r'\[bootmenu\] system folders in Storage: 1\n', 30, start=n), 'Not found: 1 system folder in Storage')
        time.sleep(1)
        q.screendump(os.path.join(d, 'picker.ppm'))
        check(q.click(100, 69, shot), 'Not clicked: WB31 in the list')
        n = len(q.log())
        check(q.click(111, 355, shot), 'Not clicked: Use (picker)')
        check(q.wait_log(r'picked WB31', 10, start=n), 'Not chosen: WB31')
        time.sleep(1)
        q.screendump(os.path.join(d, 'hard_disk_options.ppm'))
        n = len(q.log())
        check(q.click(319, 355, shot), 'Not clicked: Save (Hard Disk Options)')
        check(q.wait_log(r'\[bootmenu\] system folder: Mac:Storage/WB31\n', 10, start=n), 'Not taken: system folder Mac:Storage/WB31')
        check(q.wait_log(r'settings saved to block', 20, start=n), 'Not saved: settings')
        time.sleep(1)
        check(q.click(111, 355, shot), 'Not clicked: Use (Hardware Options)')
        time.sleep(1)
        start = len(q.log())
        check(q.click(165, 355, shot), 'Not clicked: Boot')
        m = q.wait_log(r'boot #02', 60, start=start)
        check(m, 'Not rebooted: no second boot')
        started(q, m.start())
        colours = Q.colours(q.screendump(os.path.join(d, 'workbench.ppm')))
    with Q.Qemu('macfolder-saved', os.path.join(d, 'saved'), disks) as q:
        started(q, 0)
    got = os.path.join(d, 'folder.txt')
    part, _ = hfs_edit(img, d, [['hcopy', '-r', ':Storage:WB31:folder.txt', got]])
    check(open(got).read().strip() == 'on the Mac volume', 'Not written: SYS:folder.txt into the folder on the HFS partition')
    check('folder.txt' not in sh([XDF, hdf, 'list', '/']), 'Written: folder.txt on DH0:')
    fsck_hfs(part)
    os.remove(part)
    return 'system copied to MAC0:Storage/WB31 (S: %d objects); chosen in the picker (Mac:Storage), saved; Workbench from the folder disk on the Mac volume (filesystem handler from the boot disk, %d colours), again at the next Mac startup; SYS:folder.txt in the folder, fsck_hfs clean' % (nobj, colours)


def t_cpu(args, d):
    hdf = prep_hdf(args, d, [(os.path.join(OUT, 'cputest'), 'c/cputest')], ['cputest'])
    with Q.Qemu('cpu', d, bench_args(hdf), bios=False, console='A') as q:
        m = q.wait_log(r'\[cputest\] done, errors ([0-9a-f]+)', 120)
        check(m, 'Not finished: cputest (no "done")')
        fails = [l for l in q.log().split('\n') if l.startswith('[cputest] FAIL')]
        check(m.group(1) == '0000', 'Not passed: %s' % (fails[:1] or m.group(0)))
        bad = [l for l in q.log().split('\n') if re.search(BAD, l)]                # the Line-F word is logged, once
        check(len(bad) == 1 and '[exc] vector 0b' in bad[0], 'Alert or exception: %s' % bad[:3])
        check('[crash]' not in q.log(), 'Recorded as a crash: the Line-F word that the program handles')
    return 'MOVE from SR, 68000 RTE, writes at VBR, program autovector, A-line word passed on, Line-F word to tc_TrapCode'


OS39_CD = os.environ.get('OS39_CD', '/Volumes/osport/resources/os/install/amigaos/AmigaOS-3.9/AmigaOS3.9_InstallCD.img')
MMULIB_LHA = os.environ.get('MMULIB_LHA', '/Volumes/osport/resources/soft/amigaos/m68k/MMULib/MMULib.lha')
LIB040_442 = 'f8334ed95af147e422a7d5c242ff0f52693c69e139d6c4f367ced0b91ab1225f'   # sha256: OS 3.9 CD Extras/Libs (OS 3.5's the same)


def iso_raw_file(img, path, dst):
    """a file of the ISO 9660 track of a raw CD image (2352-byte MODE1 sectors, the user data at +16), found by
    its primary directory names (compared without case and version ";1")"""
    with open(img, 'rb') as f:
        def sec(n, k=1):
            out = b''
            for i in range(k):
                f.seek((n + i) * 2352 + 16); out += f.read(2048)
            return out
        rec = sec(16)[156:190]
        for part in path.upper().split('/'):
            lba, size = struct.unpack_from('<I', rec, 2)[0], struct.unpack_from('<I', rec, 10)[0]
            data, o, rec = sec(lba, (size + 2047) // 2048), 0, None
            while o < size:
                if not data[o]: o = (o // 2048 + 1) * 2048; continue
                n = data[o + 33:o + 33 + data[o + 32]].split(b';')[0].decode('latin-1').upper()
                if n == part: rec = data[o:o + data[o]]; break
                o += data[o]
            check(rec, 'Not found: %s on %s' % (path, img))
        lba, size = struct.unpack_from('<I', rec, 2)[0], struct.unpack_from('<I', rec, 10)[0]
        with open(dst, 'wb') as o: o.write(sec(lba, (size + 2047) // 2048)[:size])


def t_lib040(args, d):
    """68040.library versions other than the test volume's 37.30 (cart/cart.S super_hook, ires_hook; docs/memory.md
    "Programs that take the MMU"). Run 1: LIBS:68040.library 44.2 of the OS 3.9 CD (Extras/Libs): its MMU probe
    answered once (heartbeat "mmuprobe 01"), nothing refused, HWProbe FPU finds it loaded, the Workbench up.
    Run 2: MMULib's 68040.library 47.1 and mmu.library (MMULib.lha): SetPatch's 68040.library and mmu.library
    (opened by a program, C:OpenMMU) refused ("[mmu] not started" twice, heartbeat "mmuref 02") with the alert on screen, its
    text read back (alert_text: the IdString up to its first ')' and ires_txt's two lines), HWProbe FPU
    finds no 68040.library, the Workbench up; no Alert or exception in either run"""
    l442, l471, lmmu = (os.path.join(d, n) for n in ('68040_44.2.library', '68040_47.1.library', 'mmu.library'))
    iso_raw_file(OS39_CD, 'OS-Version3.9/Extras/Libs/68040.library', l442)
    check(hashlib.sha256(open(l442, 'rb').read()).hexdigest() == LIB040_442, 'Not matched: sha256 of the OS 3.9 68040.library')
    t = os.path.join(d, 'mmulib')
    os.makedirs(t, exist_ok=True)
    sh(['lha', 'xqw=' + t, MMULIB_LHA, 'MMULib/Libs/68040.library', 'MMULib/Libs/mmu.library'])
    shutil.copyfile(os.path.join(t, 'MMULib', 'Libs', '68040.library'), l471)
    shutil.copyfile(os.path.join(t, 'MMULib', 'Libs', 'mmu.library'), lmmu)
    check(b'68040.library 47.1' in open(l471, 'rb').read(), 'Not found: 68040.library 47.1 in MMULib.lha')
    hwp = (os.path.join(OUT, 'hwp', 'HWProbe'), 'c/HWProbe')
    # C:OpenMMU: OpenLibrary("mmu.library", 0) and CloseLibrary, as a program that uses mmu.library does first
    # (exec LVOs -552, -414; checked with m68k-elf-objdump)
    om = os.path.join(d, 'OpenMMU')
    with open(om + '.bin', 'wb') as f:
        f.write(bytes.fromhex('2C78000443FA00167000' '4EAEFDD84A8067062240' '4EAEFE6270004E75') + b'mmu.library\0')
    sh(PY + [os.path.join(BOOT, 'bench', 'mkhunk.py'), om + '.bin', om])
    notes = []
    for run, files, extra in (('44', [(l442, 'libs/68040.library')], []),
                              ('47', [(l471, 'libs/68040.library'), (lmmu, 'libs/mmu.library'), (om, 'c/OpenMMU')], ['OpenMMU'])):
        rd = os.path.join(d, run)
        os.makedirs(rd, exist_ok=True)
        hdf = prep_hdf(args, rd, [hwp], ['MakeDir S:Probe'] + extra + ['HWProbe FPU', 'Echo >SER: lib040 done'])
        sh([XDF, hdf, 'delete', 'libs/68040.library'])
        for local, path in files:
            sh([XDF, hdf, 'write', local, path])
        sargs = ['-kernel', os.path.join(OUT, 'vecs.elf'), '-g', '640x480x8'] + scsi(0, boot_img()) + scsi(1, hdf, snapshot=False)
        with Q.Qemu('lib040_' + run, rd, sargs, bios=False, console='A') as q:
            if run == '47':
                # each refusal's alert 3 s after its "[mmu]" line: the module's IdString up to its first ')' and the two
                # lines of cart/vecs.c ires_txt
                at = 0
                for name, shot in (('68040.library 47.1', 'alert.ppm'), ('mmu.library 47.', 'alert_mmu.ppm')):
                    m = q.wait_log(r'\[mmu\] not started, writes the MMU registers: ([^\n]*)', 120, start=at)
                    check(m and m.group(1).startswith(name), 'Not refused: MMULib\'s %s (%s)' % (name.split()[0], m.group(0) if m else 'no "[mmu]" line'))
                    at = m.end()
                    time.sleep(3)
                    img = q.screendump(os.path.join(rd, shot))
                    w, h, px = img
                    cols = collections.Counter(bytes(px[i:i + 3]) for i in range(0, len(px), 3))
                    amber = cols.get(bytes((255, 170, 34)), 0)     # 3.1 intuition alert.c 198, 208: colour 0 = 1,1,1, colour 1 = 15,10,2 (amber: recoverable)
                    check(len(cols) == 2 and amber > w * 6 * h // NORMAL_LINES, 'Not on screen: the recoverable alert for %s (colours %s)' % (name.split()[0], cols.most_common(3)))
                    # a band of ALERT_H lines at the top, the rest of the screen the border (colour 0), as on the Amiga
                    lit = [y for y in range(h) if any(px[3 * w * y:3 * w * (y + 1)][i:i + 3] == bytes((255, 170, 34)) for i in range(0, 3 * w, 3))]
                    check(lit and lit[0] == 0 and (ALERT_H - 4) * h // NORMAL_LINES <= lit[-1] < ALERT_H * h // NORMAL_LINES,
                          'Not a band of %d lines at the top: the alert for %s (amber rows %s-%s, want 0 to %d-%d)'
                          % (ALERT_H, name.split()[0], lit[0] if lit else None, lit[-1] if lit else None,
                             (ALERT_H - 4) * h // NORMAL_LINES, ALERT_H * h // NORMAL_LINES - 1))
                    want = [m.group(1)[:m.group(1).index(')') + 1][:76],
                            "takes over the MMU and was not started: the Mac's I/O needs the MMU.",
                            'Needed: a 68040.library that leaves the MMU as it is.']
                    got = alert_text(img, (0x0E, 0x1C, 0x2A))
                    check(got == want, 'Not the alert text for %s: read %s' % (name.split()[0], got))
            check(q.wait_log(r'lib040 done', 300), 'Not finished: HWProbe FPU (no "lib040 done")')
            check(q.wait_log(r'SetSwitch on', 120), 'Not reached: Workbench (no "SetSwitch on", run %s)' % run)
            check(q.wait_log(r'\[hb\] ', 30, start=q.log().index('lib040 done')), 'Not found: a heartbeat after the run')
            hb = re.findall(r'\[hb\] [^\n]*', q.log())[-1]
            no_bad(q)
            refused = re.findall(r'\[mmu\] not started, writes the MMU registers: ([^\n]*)', q.log())
        fpu = os.path.join(rd, 'FPU.txt')
        subprocess.run([XDF, hdf, 'read', 's/Probe/FPU.txt', fpu], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        check(os.path.exists(fpu), 'Not written: S:Probe/FPU.txt (run %s)' % run)
        fp = open(fpu, encoding='latin-1').read()
        os.remove(hdf)
        if run == '44':
            check(' mmuprobe 01 ' in hb and ' mmuref ' not in hb and not refused, 'Not answered once: the 44.2 probe (%s; refused %s)' % (hb[:60], refused))
            check('68040.library: version 44.2 ' in fp, 'Not loaded: 68040.library 44.2 (FPU.txt: %s)' % fp.split('\n')[1:3])
            notes.append('44.2: probe answered once, loaded')
        else:
            check(len(refused) == 2 and ' mmuref 02 ' in hb and ' mmuprobe ' not in hb,
                  'Not refused twice: %s (%s)' % (refused, hb[:60]))
            check(any('mmu.library' in r for r in refused), 'Not refused: mmu.library (%s)' % refused)
            check('68040.library: not loaded' in fp, 'Loaded: a 68040.library under MMULib (FPU.txt)')
            notes.append('MMULib 47.1: 68040.library and mmu.library refused')
    return ', '.join(notes)


def t_cpumenu(args, d):
    """Early Startup Control, CPU Options...: 68000 (caches Disabled and 68000 Compatibility Enabled
    by its defaults), Use, Boot. After the ColdReboot the cartridge reports the settings and
    AttnFlags 0 (bit 15, exec's private FPU flag, as it was); Workbench runs "cputest INFO REBOOT": AttnFlags 0, CacheControl with no cache on,
    then ColdReboot. With the mouse button held the menu opens again: CPU Options shows 68000;
    68040 (Equipped), Use, Boot; the next start reports the CPU equipped with Copyback, cputest the
    68040's AttnFlags and both caches on."""
    hdf = prep_hdf(args, d, [(os.path.join(OUT, 'cputest'), 'c/cputest')], ['cputest INFO REBOOT'])
    shot = os.path.join(d, 'p.ppm')
    with Q.Qemu('cpumenu', d, rom_args(hdf)) as q:
        menu_button(q)
        check(q.wait_log(r'Early Startup Control', 60), 'Not opened: Early Startup Control')
        q.mouse_button(0); time.sleep(2)
        check(q.click(465, 254, shot), 'Not clicked: CPU Options...')
        time.sleep(1)
        check(q.click(118, 146, shot), 'Not clicked: CPU 68000')
        time.sleep(1)
        q.screendump(os.path.join(d, 'cpu_options.ppm'))
        check(q.click(111, 355, shot), 'Not clicked: Use (CPU Options)')
        time.sleep(1)
        start = len(q.log())
        check(q.click(165, 355, shot), 'Not clicked: Boot')
        m = q.wait_log(r'boot #02', 60, start=start)
        check(m, 'Not rebooted: no second boot')
        check(q.wait_log(r'CPU Options: CPU 68000, caches Disabled, 68000 compatibility on', 30, start=m.start()), 'Not applied: CPU 68000 (settings line)')
        check(q.wait_log(r'\[vecs\] AttnFlags \$[08]000 ', 30, start=m.start()), 'Not set: AttnFlags 0 for the 68000')
        m2 = q.wait_log(r'\[cputest\] AttnFlags \$([0-9a-f]+) CacheControl \$([0-9a-f]+)', 120, start=m.start())
        check(m2, 'Not run: cputest INFO on the 68000 start')
        check(int(m2.group(1), 16) & 0xFF == 0 and int(m2.group(2), 16) & 0x101 == 0,
              'Not as a 68000: AttnFlags $%s, CacheControl $%s' % (m2.group(1), m2.group(2)))
        q.mouse_button(1)                     # held through cputest's ColdReboot: the menu opens
        m3 = q.wait_log(r'boot #03', 60, start=m2.end())
        check(m3, 'Not rebooted: cputest REBOOT')
        check(q.wait_log(r'Early Startup Control', 60, start=m3.start()), 'Not opened: Early Startup Control (third start)')
        q.mouse_button(0); time.sleep(2)
        check(q.click(465, 254, shot), 'Not clicked: CPU Options... (third start)')
        time.sleep(1)
        check(q.click(118, 120, shot), 'Not clicked: CPU Automatic (68040)')
        time.sleep(1)
        check(q.click(111, 355, shot), 'Not clicked: Use (CPU Options, third start)')
        time.sleep(1)
        start = len(q.log())
        check(q.click(165, 355, shot), 'Not clicked: Boot (third start)')
        m = q.wait_log(r'boot #04', 60, start=start)
        check(m, 'Not rebooted: no fourth boot')
        check(q.wait_log(r'CPU Options: CPU equipped, caches Copyback, 68000 compatibility on', 30, start=m.start()), 'Not applied: Automatic (the CPU equipped)')
        m2 = q.wait_log(r'\[cputest\] AttnFlags \$([0-9a-f]+) CacheControl \$([0-9a-f]+)', 120, start=m.start())
        check(m2, 'Not run: cputest INFO on the 68040 start')
        check(int(m2.group(1), 16) & 0x0F == 0x0F and int(m2.group(2), 16) & 0x101 == 0x101,
              'Not as the 68040: AttnFlags $%s, CacheControl $%s' % (m2.group(1), m2.group(2)))
        no_bad(q)
    return 'CPU 68000: AttnFlags 0, caches off; 68040 (Equipped): AttnFlags $%s, caches on' % m2.group(1)


# ---- install CD (mkcd.py, amiga/installer.c)
# ---- filesystem handler for Mac and CD volumes (macfs/, bench/fstest)
def fs_make_tree(root, seed, many=40):
    """a test tree with deterministic content: sizes around the 2048-byte sector, long and accented names,
    a directory deeper than the eight levels of ISO 9660, a file with a resource fork, type and creator"""
    rnd = random.Random(seed)
    def put(rel, size):
        p = os.path.join(root, rel)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, 'wb') as f: f.write(rnd.randbytes(size))
        return p
    for name, size in (('empty', 0), ('one', 1), ('s2047.bin', 2047), ('s2048.bin', 2048), ('s2049.bin', 2049),
                       ('Read Me', 70000), ('big.dat', (1 << 20) + 123)):
        put(name, size)
    put('Drawer/Sub/Deeper/Deepest/leaf.txt', 5000)
    put('Drawer/A name of more than thirty-one characters.text', 4321)
    put('Drawer/MixedCase.Info', 999)
    put('Drawer/café über Ä', 777)
    put('Drawer/' + 'L' * 59 + '.long', 1500)             # 64 characters: the longest Joliet name
    put('d1/d2/d3/d4/d5/d6/d7/d8/d9/deep.txt', 1234)
    for i in range(many): put('Many/file%03d.dat' % i, 100 + i * 7)
    os.makedirs(os.path.join(root, 'EmptyDrawer'), exist_ok=True)
    p = put('WithFork', 12345)
    with open(p + '/..namedfork/rsrc', 'wb') as f: f.write(rnd.randbytes(6789))
    sh(['xattr', '-wx', 'com.apple.FinderInfo', (b'TEXTttxt' + bytes(24)).hex(), p])


def fs_host_tree(root, forks):
    """{path in ISO Latin-1: (type, CRC-32, size)} of a directory of the host"""
    lat = lambda s: unicodedata.normalize('NFC', s).encode('latin-1', 'replace').decode('latin-1')
    want = {}
    for d, ds, fs in os.walk(root):
        rel = os.path.relpath(d, root)
        rel = '' if rel == '.' else rel
        for x in ds: want[lat(os.path.join(rel, x))] = ('D', 0, 0)
        for x in fs:
            if x.startswith('.'): continue
            data = open(os.path.join(d, x), 'rb').read()
            want[lat(os.path.join(rel, x))] = ('F', zlib.crc32(data), len(data))
            try: r = open(os.path.join(d, x, '..namedfork', 'rsrc'), 'rb').read()
            except OSError: r = b''
            if r and forks: want[lat(os.path.join(rel, x)) + '.rsrc'] = ('R', zlib.crc32(r), len(r))
    return want


def fs_listing(path, forks=True, full=False):
    """a listing of fstest TREE: {path: (type, CRC-32, size)}, or with protection bits, date and comment"""
    got = {}
    for line in open(path, 'rb').read().decode('latin-1').split('\n'):
        if len(line) < 2 or line[0] not in 'DFR' or line[1] != ' ': continue
        t, crc, size, prot, mtime, rest = line.split(' ', 5)
        p, comment = rest.split('\t', 1)
        if os.path.basename(p).startswith('.') or p.split('/')[0].startswith('.'): continue
        if t == 'R' and not forks: continue
        got[p] = (t, int(crc, 16), int(size)) + ((int(prot, 16), int(mtime), comment) if full else ())
    return got


def fs_same(want, got, what):
    diff = sorted(k for k in set(want) | set(got) if want.get(k) != got.get(k))
    check(not diff, 'Not equal: %s (%d of %d objects, first %r: %s on the host, %s listed)' %
          (what, len(diff), len(want), diff[0] if diff else '', want.get(diff[0]) if diff else '', got.get(diff[0]) if diff else ''))


def fs_install(hdf, *opt):
    sh(PY + [os.path.join(BOOT, 'cdfs', 'install.py'), hdf] + list(opt))


def fs_args(hdf):
    """the bench with the test volume written in place: the listings of bench/fstest are read from it afterwards"""
    return ['-kernel', os.path.join(OUT, 'vecs.elf'), '-g', '640x480x8'] + scsi(0, boot_img()) + scsi(1, hdf, snapshot=False)


def fs_get(hdf, d, name):
    dst = os.path.join(d, name)
    sh([XDF, hdf, 'read', name, dst])
    return dst


def hfs_image(path, mb, label, files=()):
    """a bare HFS volume made with hfsutils; files: (host file, Mac path)"""
    with open(path, 'wb') as f: f.truncate(mb << 20)
    env = dict(os.environ, HOME=os.path.dirname(path))
    sh(['hformat', '-l', label, path], env=env)
    for src, dst in files: sh(['hcopy', '-r', src, dst], env=env)
    sh(['humount'], env=env)


def fsck_run(img):
    """macOS fsck_hfs -fn on a raw volume image, attached without mounting: the finished process"""
    out = sh(['hdiutil', 'attach', '-nomount', '-imagekey', 'diskimage-class=CRawDiskImage', img])
    m = re.search(r'^(/dev/disk\d+)', out, re.M)     # macOS 27's hdiutil puts a deprecation warning first
    check(m, 'Not attached: %s (hdiutil: %s)' % (os.path.basename(img), out.strip()[-300:]))
    dev = m.group(1)
    try:
        return subprocess.run(['/sbin/fsck_hfs', '-fn', dev], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    finally:
        subprocess.run(['hdiutil', 'detach', dev], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def fsck_hfs(img):
    """fsck_hfs on an HFS volume image: "clean", or a note when the host's fsck_hfs cannot check HFS volumes.
    macOS 27.0.1's (hfs-751) dies by a signal on every HFS volume with a file in it, one made by hfsutils
    alone included (SIGTRAP; its x86_64 code under Rosetta SIGILL), while HFS+ volumes and an empty HFS
    volume check clean (2026-12-10). When it dies, a control volume of one file made by hfsutils is checked:
    dying there too, fsck_hfs is not used and the note says so; the other checks of the test stay"""
    r = fsck_run(img)
    if r.returncode < 0:
        ctl, one = img + '.control', img + '.file'
        with open(one, 'wb') as f: f.write(b'control\n' * 64)
        try:
            hfs_image(ctl, 2, 'Control', [(one, ':file')])
            c = fsck_run(ctl)
        finally:
            for p in (ctl, one):
                if os.path.exists(p): os.remove(p)
        check(c.returncode < 0, 'Not checked: fsck_hfs died by signal %d on %s, not on a control volume' % (-r.returncode, os.path.basename(img)))
        return 'fsck_hfs not used (it dies by signal %d on any HFS volume with a file on this host, a control volume too)' % -c.returncode
    check('appears to be OK' in r.stdout, 'Not clean: %s (fsck_hfs: %s)' % (os.path.basename(img), ' / '.join(
        l.strip() for l in r.stdout.split('\n') if l.strip() and not l.startswith('**'))[:300]))
    return 'fsck_hfs clean'


def t_cdfs(args, d):
    """CD0: on the handler of Mac and CD volumes: an ISO 9660 disc with Joliet names made by hdiutil, read in
    full; a second disc and an HFS disc after medium changes; a Mac volume without the WRITE option; CD0:'s
    handler ended (ACTION_DIE), started again by the next use, the HFS disc read again and a medium change
    followed. One process serves every mount (macfs/handler.c server): a mount entry with ForceLoad = 1,
    mounted after the others, loads a copy of the code, which hands its unit to the server and is unloaded;
    its unit answers ACTION_DIE"""
    t1, t2 = os.path.join(d, 'tree1'), os.path.join(d, 'tree2')
    fs_make_tree(t1, 1); fs_make_tree(t2, 2, many=5)
    cd1, cd2, cd3, mac = (os.path.join(d, n) for n in ('cd1.iso', 'cd2.iso', 'cd3.hda', 'mac.hda'))
    sh(['hdiutil', 'makehybrid', '-quiet', '-iso', '-joliet', '-iso-volume-name', 'FIRST', '-joliet-volume-name', 'First', '-o', cd1, t1])
    sh(['hdiutil', 'makehybrid', '-quiet', '-iso', '-joliet', '-iso-volume-name', 'SECOND', '-joliet-volume-name', 'Second', '-o', cd2, t2])
    hfs_image(cd3, 4, 'HFSDisc', [(os.path.join(t1, 'Read Me'), ':Read Me'), (os.path.join(t1, 'big.dat'), ':big.dat')])
    hfs_image(mac, 4, 'Locked', [(os.path.join(t1, 'one'), ':one')])
    x0 = os.path.join(d, 'X0')
    with open(x0, 'w') as f:
        f.write('FileSystem = L:MacFileSystem\nDevice = macscsi.device\nUnit = 11\nFlags = 0\nSurfaces = 1\n'
                'BlocksPerTrack = 1\nReserved = 0\nLowCyl = 0\nHighCyl = 0\nBuffers = 5\nBufMemType = 0\n'
                'StackSize = 8192\nPriority = 5\nGlobVec = -1\nDosType = 0x4D414300\nControl = "HFSFIRST"\n'
                'Activate = 1\nForceLoad = 1\n')
    hdf = prep_hdf(args, d, [(os.path.join(OUT, 'fstest'), 'c/fstest'), (x0, 's/X0')],
                   ['Mount S:X0', 'fstest DIE X0:',
                    'fstest TREE CD0: SYS:cd1.txt', 'fstest KEY CD0:big.dat', 'Assign IN: CD0:Drawer/Sub', 'Copy IN:Deeper/Deepest/leaf.txt SYS:leaf.txt',
                    'Assign IN: REMOVE', 'fstest TREE MAC1: SYS:mac.txt', 'fstest STRESS MAC1:x 1 5',
                    'fstest WAIT Second: 120', 'fstest TREE Second: SYS:cd2.txt',
                    'fstest WAIT HFSDisc: 120', 'fstest TREE HFSDisc: SYS:cd3.txt',
                    'fstest DIE CD0:', 'fstest TREE CD0: SYS:cd4.txt', 'fstest WAIT First: 120'])
    fs_install(hdf)
    with Q.Qemu('cdfs', d, fs_args(hdf) + scsi(2, mac, snapshot=False) + cdrom(3, cd1), bios=False, console='A') as q:
        m = q.wait_log(r'\[fstest\] die X0:: ([^\n]*)', 240)
        check(m and m.group(1).startswith('done'), 'Not ended: the unit of X0: (ACTION_DIE: %s)' % (m.group(1) if m else 'no answer'))
        check(q.wait_log(r'\[fs\] copy of the code unloaded', 1), 'Not handed over: the copy X0: loaded (ForceLoad) to the server')
        check(q.wait_log(r'\[fstest\] tree CD0:: \d+ objects, \d+ bytes, 0 problems', 240), 'Not read: the first disc on CD0:')
        check(q.wait_log(r'\[fs\] L:MacFileSystem\.iso loaded', 1), 'Not loaded: the ISO 9660 back end (L:MacFileSystem.iso) for the first disc')
        m = q.wait_log(r'\[fstest\] key CD0:big\.dat: (\d+)', 30)
        with open(cd1, 'rb') as f, open(os.path.join(t1, 'big.dat'), 'rb') as g:
            f.seek(2048 * int(m.group(1) if m else 0))
            check(m and f.read(1 << 20) == g.read(1 << 20), "Not the file's first sector: fl_Key of a lock on the disc (%s)" % (m.group(1) if m else 'no answer'))
        check(q.wait_log(r'\[fstest\] not made: MAC1:x \(error 214\)', 60), 'Not refused: a write to a Mac volume without the WRITE option')
        q.mon.cmd('eject -f cd3'); time.sleep(1); q.mon.cmd('change cd3 %s' % cd2)
        check(q.wait_log(r'\[fstest\] tree Second:: \d+ objects, \d+ bytes, 0 problems', 200), 'Not read: the second disc after the medium change')
        q.mon.cmd('eject -f cd3'); time.sleep(1); q.mon.cmd('change cd3 %s' % cd3)
        check(q.wait_log(r'\[fstest\] tree HFSDisc:: \d+ objects, \d+ bytes, 0 problems', 200), 'Not read: the HFS disc after the medium change')
        iso = re.findall(r'\[fs\] L:MacFileSystem\.iso (loaded|unloaded)', q.log())
        check(iso[-1:] == ['unloaded'], 'Not unloaded: the ISO 9660 back end while the HFS disc is in the drive (%s)' % ', '.join(iso))
        m = q.wait_log(r'\[fstest\] die CD0:: ([^\n]*)', 60)
        check(m and m.group(1).startswith('done'), 'Not ended: the handler of CD0: (ACTION_DIE: %s)' % (m.group(1) if m else 'no answer'))
        check(q.wait_log(r'\[fstest\] tree CD0:: \d+ objects, \d+ bytes, 0 problems', 120, start=m.end()), 'Not read: the HFS disc on the handler started again')
        q.mon.cmd('eject -f cd3'); time.sleep(1); q.mon.cmd('change cd3 %s' % cd1)
        m = q.wait_log(r'\[fstest\] found: First:', 200)
        check(m, 'Not followed: a medium change on the handler started again')
        iso = re.findall(r'\[fs\] L:MacFileSystem\.iso (loaded|unloaded)', q.log()[:m.start()])
        check(iso[-1:] == ['loaded'], 'Not loaded again: the ISO 9660 back end for the first disc (%s)' % ', '.join(iso))
        time.sleep(2)
        no_bad(q)
    fs_same(fs_host_tree(t1, False), fs_listing(fs_get(hdf, d, 'cd1.txt'), False), 'the first disc (Joliet names, checksums)')
    leaf = [open(p, 'rb').read() for p in (os.path.join(t1, 'Drawer/Sub/Deeper/Deepest/leaf.txt'), fs_get(hdf, d, 'leaf.txt'))]
    check(leaf[0] == leaf[1], 'Not equal: a file read by an assign to a drawer of the disc')
    fs_same(fs_host_tree(t2, False), fs_listing(fs_get(hdf, d, 'cd2.txt'), False), 'the second disc')
    h = fs_host_tree(t1, False)
    fs_same({k: h[k] for k in ('Read Me', 'big.dat')}, {k: v for k, v in fs_listing(fs_get(hdf, d, 'cd3.txt'), False).items() if not k.startswith('Desktop')}, 'the HFS disc')
    fs_same({k: h[k] for k in ('Read Me', 'big.dat')}, {k: v for k, v in fs_listing(fs_get(hdf, d, 'cd4.txt'), False).items() if not k.startswith('Desktop')}, 'the HFS disc on the handler started again')
    fs_same({'one': h['one']}, {k: v for k, v in fs_listing(fs_get(hdf, d, 'mac.txt'), False).items() if not k.startswith('Desktop')}, 'the Mac volume')
    return '3 discs read with equal checksums (ISO 9660 with Joliet twice, HFS), medium changes followed, write refused without WRITE, handler ended and started again, a loaded copy handed over, the ISO 9660 back end loaded %d times and unloaded while not used' % iso.count('loaded')


def saga_picture(line, depth, x=0, rows=(0, 0), white=False):
    """what bench/sagatest's picture is on the Mac screen, by the log line of the module: (left, top, width, height, the
    rows as RGB bytes); rows: these drawn with their colours XOR $55, x: all, white: colour 7 white"""
    w, h, f, wo, ho, x0, y0 = [int(v) for v in line]
    xm = 2 if wo >= 2 * w else 1
    step = w * xm // wo
    n5, n6 = [v << 3 | v >> 2 for v in range(32)], [v << 2 | v >> 4 for v in range(64)]
    own = depth == 8 and f == 1                         # the CLUT is the picture's
    if own or depth == 24: lv = (range(256),) * 3
    else: lv = ([(v >> 5) * 255 // 7 for v in range(256)],) * 2 + ([(v >> 6) * 85 for v in range(256)],)
    out, done = [], {}
    for r in range(ho):
        y = r * h // ho
        if y not in done:
            b, k = bytearray(), x ^ (0x55 if rows[0] <= y < rows[1] else 0)
            for i in range(0, wo // xm * step, step):
                if f == 1:
                    c = (3 * i + 5 * y & 255) ^ k
                    p = (255, 255, 255) if white and c == 7 else (c, 255 - c, (c << 4 | c >> 4) & 255)
                else:
                    p = (i ^ y) & 255, (i + 2 * y) & 255, (3 * i + y) & 255
                    if f == 2: p = n5[p[0] >> 3], n6[p[1] >> 2], n5[p[2] >> 3]
                    if f == 3: p = n5[p[0] >> 3], n5[p[1] >> 3], n5[p[2] >> 3]
                b += bytes((lv[0][p[0]], lv[1][p[1]], lv[2][p[2]])) * xm
            done[y] = bytes(b)
        out.append(done[y])
    return x0, y0, wo, ho, out


def saga_same(img, want):
    """'' where the picture lies on the screen as wanted with one colour around it, else the first difference"""
    x0, y0, wo, ho, rows = want
    w, h, px = img
    edge = set()
    for y in range(h):
        row = px[y * w * 3:(y + 1) * w * 3]
        if y0 <= y < y0 + ho:
            got = row[x0 * 3:(x0 + wo) * 3]
            if got != rows[y - y0]:
                i = next(i for i in range(wo) if got[i * 3:i * 3 + 3] != rows[y - y0][i * 3:i * 3 + 3])
                return 'at %d,%d of the picture %s, wanted %s' % (i, y - y0, got[i * 3:i * 3 + 3].hex(), rows[y - y0][i * 3:i * 3 + 3].hex())
            row = row[:x0 * 3] + row[(x0 + wo) * 3:]
        edge |= set(row[i:i + 3] for i in range(0, len(row), 3))
    return '' if len(edge) < 2 else '%d colours around the picture' % len(edge)


def t_saga(args, d):
    """the chip set SAGA (saga/saga.c; docs/cartridge.md "Chip set SAGA") from the Mac ROM, set in the settings block:
    bench/sagatest on screens of 8 and 24 bits: the board number, the chunky plane in the formats 1 to 5, shown twice
    as large, as it is and every second pixel, with a modulo and from the last row up, rows and a colour changed while it is
    shown, each picture equal to the one computed here; a format not taken shows none, and the desktop is back at the end. A save state
    taken in sagatest SAVE (as C:WHDLoad) brings back picture, palette and mode. With the chip set AGA: no board number, no
    picture, no module read; a program with the record Chip Set=SAGA has that chip set during its takeover. The time of a render of
    a 320x256 picture shown twice as large on 8 bits, all of it written: under half a 50 Hz frame (qemu -icount)"""
    img, rec, shot = os.path.join(d, 'boot.hda'), os.path.join(d, 'Records'), os.path.join(d, 'p.ppm')
    clone(boot_img(), img)
    with open(rec, 'w') as f: f.write('vbrtest Chip Set=SAGA\n')

    def start(name, saga, lines, depth=8, extra=()):
        words = dict(CFG_AUTO)
        words[48] = AUTO_ALL & ~1 & ~8                  # autocfg.h AUTO_CHIPSET, AUTO_DISPLAY
        words[11] = 640 << 20 | 480 << 8 | (32 if depth == 24 else depth)
        if saga: words[14] = 0x80000                    # bootcfg.h CFG_SAGA
        settings_block(img, words, CFG_VERSION)
        hdf = prep_hdf(args, d, [(os.path.join(OUT, 'sagatest'), 'c/' + n) for n in ('sagatest', 'WHDLoad')]
                       + [(os.path.join(OUT, 'vbrtest'), 'c/vbrtest'), (rec, 'prefs/env-archive/Records')], lines)
        sh(PY + [os.path.join(BOOT, 'amiga', 'install.py'), hdf])
        return Q.Qemu(name, d, ['-g', '640x480x%d' % depth] + scsi(0, img, snapshot=False) + scsi(1, hdf) + list(extra))

    def line(q, rx, secs=60, at=0):
        m = q.wait_log(r'\[sagatest\] ' + rx, secs, start=at)
        check(m, 'Not reached: sagatest %s (%s)' % (rx, ' / '.join(re.findall(r'\[sagatest\][^\n]*', q.log())[-3:]) or 'no line'))
        return m

    def button(q):
        q.mouse_button(1); time.sleep(0.3); q.mouse_button(0)

    def picture(q, depth, what, **kw):
        """the screen as computed, awaited up to 10 s: a frame is drawn after the line on the console"""
        end = time.time() + 10
        while True:
            p = re.findall(r'\[saga\] chunky plane (\d+)x(\d+) format (\d) on (\d+)x(\d+) at (\d+),(\d+)', q.log())
            bad = saga_same(q.screendump(shot), saga_picture(p[-1], depth, **kw)) if p else 'no picture'
            if not bad or time.time() > end: break
        if bad: os.replace(shot, os.path.join(d, 'bad-%d-%s.ppm' % (depth, what.replace(' ', '-'))))
        return ['%d bits, %s: %s' % (depth, what, bad)] if bad else []
    bad = []
    for depth in (8, 24):
        with start('saga%d' % depth, True, ['sagatest'], depth) as q:
            check(line(q, r'id (\w+) (ok|BAD)', 300).group(2) == 'ok', 'Not there: the board number')
            for n in range(1, 9):
                m = line(q, r'phase %08x (ok|BAD)' % n)
                if m.group(1) != 'ok': bad.append('phase %d: not read back at $DFE1xx' % n)
                bad += picture(q, depth, 'phase %d' % n)
                button(q)
                if n == 7:
                    line(q, 'rows'); bad += picture(q, depth, 'rows', rows=(100, 140)); button(q)
                    line(q, 'colour'); bad += picture(q, depth, 'colour', rows=(100, 140), white=True); button(q)
            m = line(q, 'none')
            if not q.wait_log(r'\[saga\] chunky plane off', 10, start=m.start() - 200): bad.append('%d bits: a picture for the format 6' % depth)
            button(q)
            line(q, 'end 00000000')
            time.sleep(1)
            a = q.screendump(shot)
            if Q.colours(a) > 40: bad.append('%d bits: %d colours on the desktop afterwards' % (depth, Q.colours(a)))
            no_bad(q)
    check(not bad, 'Not as computed: ' + '; '.join(bad))
    with start('saga-sav', True, ['WHDLoad SAVE']) as q:
        line(q, 'save 00000001 ok', 300)
        bad += picture(q, 8, 'before the save')
        q.sendkey('ctrl-meta_l-s')
        check(q.wait_log(r'\[sav\] saved 1: ', 30), 'Not saved: the save key while sagatest waits')
        button(q)
        line(q, 'changed')
        check(q.wait_log(r'\[saga\] chunky plane 320x240 format 1', 10), 'Not shown: the changed picture')
        at = len(q.log())
        q.sendkey('ctrl-meta_l-l')
        check(q.wait_log(r'\[sav\] loaded 1: ', 30, start=at), 'Not loaded: the load key')
        check(q.wait_log(r'\[saga\] chunky plane 320x256 format 1', 10, start=at), 'Not shown again: the picture of the save')
        bad += picture(q, 8, 'after the load')
        check(not bad, 'Not as computed: ' + '; '.join(bad))
        button(q)
        line(q, 'changed', at=at)
        time.sleep(1)
        button(q)
        line(q, 'end 00000000', at=at)
        no_bad(q)
    with start('saga-aga', False, ['sagatest ID', 'vbrtest', 'sagatest ID']) as q:
        m = line(q, r'id (\w{8})', 300)
        check(m.group(1) != '00000501', 'Not absent: the board number with the chip set AGA')
        check('[saga]' not in q.log()[:m.start()] and 'saga module' not in q.log()[:m.start()], 'Not absent: the chunky plane with the chip set AGA')
        c = q.wait_log(VBRTEST_CELLS, 60)
        check(c, 'Not run: vbrtest under its record')
        cells = [x[2] for x in vbrtest_cells(c)]        # vbrtest.c rec_ids: the chip set
        check(cells == [2, 4, 2], 'Not as its record: the chip set before, during and after the takeover of vbrtest: %s' % cells)
        check(q.wait_log(r'\[bootmenu\] saga module: ', 1), 'Not loaded for the record: the saga module')
        m = line(q, r'id (\w{8})', at=c.end())
        check(m.group(1) != '00000501' and '[saga]' not in q.log(), 'Not absent again: SAGA after the program with a record')
        no_bad(q)
    with start('saga-render', True, ['sagatest RENDER'], extra=['-icount', SPEED_ICOUNT] if SPEED_ICOUNT else []) as q:
        us = [int(line(q, k + r' (\w{8})', 900).group(1), 16) * 1000000 // 783360 for k in ('unchanged', 'written')]
        check(0 < us[0] < us[1] < 10000, 'Not within half a frame: a render of 320x256 in %d us, unchanged %d us' % (us[1], us[0]))
        no_bad(q)
    return ('8 planes, rows and a colour changed, on 8 and 24 bits as computed; back after a save state; only for its record with the '
            'chip set AGA; 320x256 twice as large: %d us a render, unchanged %d us' % (us[1], us[0]))


def t_akiko(args, d):
    """the chip set CD32 (cd32/akiko.c; docs/cartridge.md "Chip set CD32") from the Mac ROM, set in the settings block, a
    CD-ROM drive with an ISO 9660 disc of random bytes. bench/akitest under AmigaOS and with AmigaOS off (IPL 7): the
    identification, INTENA, a CIA timer awaited at IPL 7, 64 conversions chunky to planar equal to a bitwise reference,
    16 bytes of NVRAM, the drive's name, the table of contents, 40 sectors with their counters and headers, their checksum
    that of the image, the interrupt (INT2). The Mac started again: the NVRAM's bytes are there; a save state (cart/sav.c)
    taken in akitest SAVE (as C:WHDLoad: memory for save states is reserved for that name) holds the conversion and INTENA. With the chip set AGA: no
    identification, no module read; a program with the record Chip Set=CD32 has that chip set during its takeover. A boot disk
    without a file for the NVRAM: akitest's NVRAM reads back all the same, the console says that it is not kept, and the disk
    stays as it was"""
    tree, iso = os.path.join(d, 'tree'), os.path.join(d, 'akiko.iso')
    os.makedirs(tree, exist_ok=True)
    with open(os.path.join(tree, 'random.bin'), 'wb') as f: f.write(random.Random(32).randbytes(1 << 20))
    sh(['hdiutil', 'makehybrid', '-quiet', '-ov', '-iso', '-joliet', '-iso-volume-name', 'AKIKO', '-joliet-volume-name', 'Akiko', '-o', iso, tree])
    want = 0
    with open(iso, 'rb') as f:
        f.seek(16 * 2048)
        for v in struct.unpack('>20480I', f.read(40 * 2048)): want = ((want << 1 | want >> 31) + v) & 0xFFFFFFFF
    img, rec = os.path.join(d, 'boot.hda'), os.path.join(d, 'Records')
    clone(boot_img(), img)
    with open(rec, 'w') as f: f.write('vbrtest Chip Set=CD32\n')

    def start(name, cd32, lines):
        """a start with that chip set and those lines in S:User-Startup"""
        words = dict(CFG_AUTO)
        words[48] = AUTO_ALL & ~1                       # autocfg.h AUTO_CHIPSET
        if cd32: words[14] = 0x40000                    # bootcfg.h CFG_CD32
        settings_block(img, words, CFG_VERSION)
        hdf = prep_hdf(args, d, [(os.path.join(OUT, 'akitest'), 'c/' + n) for n in ('akitest', 'WHDLoad')]
                       + [(os.path.join(OUT, 'vbrtest'), 'c/vbrtest'), (rec, 'prefs/env-archive/Records')], lines)
        sh(PY + [os.path.join(BOOT, 'amiga', 'install.py'), hdf])
        # qemu -icount as test beam: the timer's lines are counted against the beam's, which a busy host lets run apart
        return Q.Qemu(name, d, scsi(0, img, snapshot=False) + scsi(1, hdf) + cdrom(3, iso) + (['-icount', SPEED_ICOUNT] if SPEED_ICOUNT else []))

    def line(q, rx, what, secs=60):
        m = q.wait_log(r'\[akitest\] ' + rx, secs)
        check(m, 'Not reached: akitest %s (%s)' % (what, ' / '.join(re.findall(r'\[akitest\][^\n]*', q.log())[-3:]) or 'no line'))
        return m
    nv = {}
    with start('akiko1', True, ['akitest']) as q:
        line(q, r'os end (\w+)', 'to its end', 300)
        log = q.log()
        for w in ('os', 'off'):
            for part in ['id', 'intena', 'c2p', 'nvram', 'info', 'toc', 'sectors'] + ([] if w == 'os' else ['cia timer', 'interrupt']):
                m = re.search(r'\[akitest\] %s %s((?: \w{8})*) (ok|BAD)' % (w, part), log)
                check(m, 'No line: akitest %s %s' % (w, part))
                check(m.group(2) == 'ok', 'Not right: akitest %s %s:%s' % (w, part, m.group(1)))
                v = m.group(1).split()
                if part == 'nvram': nv[w] = v
                if part == 'sectors': check(int(v[3], 16) == want, 'Not the disc: 40 sectors read %s, checksum $%s, the image $%08x' % (w, v[3], want))
        time.sleep(3)                                   # the NVRAM's file is written 0.25 s after the last change
        no_bad(q)
    with start('akiko2', True, ['akitest NV', 'WHDLoad SAVE']) as q:
        a, b = line(q, r'os nvram((?: \w{8}){4})', 'NV', 300), line(q, r'os nvram2((?: \w{8}){4})', 'NV')
        for w, m in (('os', a), ('off', b)): check(m.group(1).split() == nv[w], 'Not kept over the restart: the NVRAM written %s: %s, read %s' % (w, ' '.join(nv[w]), m.group(1)))
        line(q, 'off save: waiting', 'SAVE waiting')
        time.sleep(2)

        def button():
            q.mouse_button(1); time.sleep(0.5); q.mouse_button(0)
        q.sendkey('ctrl-meta_l-s')
        check(q.wait_log(r'\[sav\] saved 1: ', 30), 'Not saved: the save key while akitest waits')
        button()
        m = line(q, r'off save: after the button (\w+) (\w+) (ok|BAD)', 'after the button')
        check(m.group(3) == 'ok', 'Not right before the load: %s' % m.group(0))
        line(q, 'off save: changed', 'with other values')
        at = len(q.log())
        q.sendkey('ctrl-meta_l-l')
        check(q.wait_log(r'\[sav\] loaded 1: ', 30, start=at), 'Not loaded: the load key')
        time.sleep(1)
        button()
        m = q.wait_log(r'\[akitest\] off save: after the button (\w+) (\w+) (ok|BAD)', 30, start=at)
        check(m and m.group(3) == 'ok', "Not Akiko's state of the save after the load: %s" % (m.group(0) if m else 'no line'))
        time.sleep(1)
        button()
        line(q, r'os end 00000000', 'SAVE to its end')
        time.sleep(3)
        no_bad(q)
    with start('akiko3', False, ['akitest ID', 'vbrtest', 'akitest ID']) as q:
        m = line(q, r'os id (\w{8})', 'ID', 300)
        check(m.group(1) != 'c0cacafe', 'Not absent: Akiko with the chip set AGA')
        check('akiko module' not in q.log()[:m.start()], 'Read from the boot disk: the akiko module with the chip set AGA')
        c = q.wait_log(VBRTEST_CELLS, 60)
        check(c, 'Not run: vbrtest under its record')
        cells = [x[2] for x in vbrtest_cells(c)]        # vbrtest.c rec_ids: the chip set
        check(cells == [2, 3, 2], 'Not as its record: the chip set before, during and after the takeover of vbrtest: %s' % cells)
        check(q.wait_log(r'\[bootmenu\] akiko module: ', 1), 'Not loaded for the record: the akiko module')
        m = q.wait_log(r'\[akitest\] os id (\w{8})', 60, start=c.end())
        check(m and m.group(1) != 'c0cacafe', 'Not absent again: Akiko after the program with a record')
        no_bad(q)
    kept = nvram_header(img, b'no NVRAM ...')           # as a file of another content: the module may not write into it
    with start('akiko4', True, ['akitest', 'akitest NV']) as q:
        line(q, r'os end 00000000', 'to its end (no NVRAM file)', 300)
        a, b = line(q, r'os nvram((?: \w{8}){4})\n', 'NV (no NVRAM file)'), line(q, r'os nvram2((?: \w{8}){4})', 'NV (no NVRAM file)')
        for w, m in (('os', a), ('off', b)):
            x = q.wait_log(r'\[akitest\] %s nvram((?: \w{8}){4}) ok' % w, 1)
            check(x and m.group(1) == x.group(1), 'Not read back without a file: the NVRAM written %s' % w)
        check(q.wait_log(r"\[akiko\] no NVRAM file on the Mac's boot disk: not kept\n", 30), 'Not said: no NVRAM file')
        time.sleep(3)
        no_bad(q)
    check(nvram_header(img) == kept, 'Written: a boot disk without an NVRAM file')
    os.remove(img)
    return 'registers, 128 conversions, NVRAM, 80 sectors and the interrupt right under AmigaOS and with it off; the NVRAM kept over a restart, the state saved and loaded; absent with AGA, there for a record; without a file the NVRAM not kept, the disk not written'


def t_netlog(args, d):
    """the network console (docs/diagnostics.md "Network console"): a DaynaPORT (tests/qemu-scsi-daynaport.patch) at
    SCSI ID 4 on a -netdev dgram that sends its frames to boot/netlog.py --frames; bench/fstest LINES reads a 2 MB file
    of an ISO 9660 disc on CD0: three times in 64 KB pieces with a console line after each piece. The text received
    equals the console from the first frame's ring position up to fstest's last line, frames without a gap, nothing
    lost in the ring, the bus found held while the reads went on; headers and checksums as netlog.py checks them,
    the sender the DaynaPORT's MAC and 169.254.x.y from it"""
    tree, cd = os.path.join(d, 'tree'), os.path.join(d, 'cd.iso')
    os.makedirs(tree, exist_ok=True)
    with open(os.path.join(tree, 'big.bin'), 'wb') as f: f.write(random.Random(6).randbytes(2 << 20))
    sh(['hdiutil', 'makehybrid', '-quiet', '-iso', '-joliet', '-iso-volume-name', 'NETLOG', '-joliet-volume-name', 'NetLog', '-o', cd, tree])
    hdf = prep_hdf(args, d, [(os.path.join(OUT, 'fstest'), 'c/fstest')], ['fstest WAIT CD0: 120', 'fstest LINES CD0:big.bin 3'])
    fs_install(hdf)
    txt, rep = os.path.join(d, 'netlog.txt'), os.path.join(d, 'netlog.json')
    for p in (txt, rep):
        if os.path.exists(p): os.remove(p)
    us = []
    for _ in range(2):
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); s.bind(('127.0.0.1', 0)); us.append(s.getsockname()[1]); s.close()
    err = open(os.path.join(d, 'netlog_stderr.txt'), 'w')
    nl = subprocess.Popen(PY + [os.path.join(BOOT, 'netlog.py'), '--frames', '127.0.0.1:%d' % us[0], '--out', txt, '--report', rep, '--quiet'],
                          stdout=subprocess.DEVNULL, stderr=err)
    net = ['-netdev', 'dgram,id=n0,local.type=inet,local.host=127.0.0.1,local.port=%d,remote.type=inet,remote.host=127.0.0.1,remote.port=%d' % (us[1], us[0]),
           '-device', 'scsi-daynaport,scsi-id=4,netdev=n0,mac=02:00:00:4e:4c:04']
    try:
        with Q.Qemu('netlog', d, fs_args(hdf) + cdrom(3, cd) + net, bios=False, console='A') as q:
            check(q.wait_log(r'\[netlog\] DaynaPORT at id 4, MAC 02:00:00:4[eE]:4[cC]:04', 120), 'Not found: the DaynaPORT at ID 4 ("[netlog] DaynaPORT at id 4, MAC ...")')
            m = q.wait_log(r'\[fstest\] lines CD0:big\.bin: (\d+) lines\n', 400)
            check(m, 'Not done: fstest LINES (the console has no "[fstest] lines" line)')
            end = time.time() + 20
            while time.time() < end:
                if os.path.exists(txt) and m.group(0).encode() in open(txt, 'rb').read(): break
                time.sleep(0.5)
            time.sleep(4)                                     # a few more of the counters' records (once a second)
            alog = q.log()
            no_bad(q)
    finally:
        nl.send_signal(signal.SIGTERM)
        try: nl.wait(15)
        except subprocess.TimeoutExpired: nl.kill(); nl.wait()
        err.close()
    check(os.path.exists(rep), 'Not written: the report of netlog.py')
    with open(rep) as f: r = json.load(f)
    text = open(txt, 'rb').read().decode('latin-1') if os.path.exists(txt) else ''
    n = int(m.group(1))
    check(n == 96, 'Not 96 lines: fstest LINES wrote %d (2 MB read 3 times in 64 KB pieces)' % n)
    check(m.group(0) in text, 'Not received: fstest\'s last line ("%s"); %d frames, %d lines received' % (m.group(0).strip(), r['frames'], r['lines']))
    check(not r['bad'], 'Not taken by netlog.py: %s' % '; '.join(r['bad'][:3]))
    check(not r['gaps'], 'Gaps: frames %s missing' % ', '.join('%d-%d' % (g['from'], g['to']) for g in r['gaps'][:5]))
    check(r['lost'] == 0, 'Lost in the ring: %d bytes' % r['lost'])
    check(r['boots'] == 1, 'Not one boot: %d' % r['boots'])
    check(r['mac'] == '02:00:00:4e:4c:04' and r['ip'] == '169.254.77.4', 'Not the DaynaPORT as sender: MAC %s, IPv4 %s' % (r['mac'], r['ip']))
    p0 = r['first_pos']
    want = alog[p0:p0 + len(text)]
    if want != text:
        a, b = want.split('\n'), text.split('\n')
        k = next((i for i in range(min(len(a), len(b))) if a[i] != b[i]), min(len(a), len(b)))
        raise Fail('Not the console text from position %d: line %d received %r, console %r' % (p0, k + 1, b[k] if k < len(b) else None, a[k] if k < len(a) else None))
    got = [int(x) for x in re.findall(r'\[fstest\] line (\d+): round', text)]
    check(got == list(range(1, n + 1)), 'Not every fstest line in order: %d of %d' % (len(got), n))
    check(r['held'] > 0, 'Not held once: the bus was never found held while lines waited (the reads)')
    c = r['counters']
    check(c['records'] >= 4 and r['kinds']['ACNT'] == c['records'], 'Not received: the counters once a second (%d records)' % c['records'])
    check(c['last'] and 0.9 <= c['last']['secs'] <= 3, 'Not a second apart: the last two counter records (%s)' % c['last'])
    check(c['max'].get('scsi_cmds', 0) > 0 and c['max'].get('scsi_ids') and 1000 <= c['max']['ticks'] <= 4000,
          'Not counted: SCSI commands, the VIA1 ticks (3916.8 a second) in the counters (%s)' % c['max'])
    phase1 = '%d frames, %d lines (%d bytes) equal to the console from ring position %d, the 96 lines written between disk reads among them; bus found held %d times, no frame missing, nothing lost; %d counter records (up to %d ticks/s, %d SCSI commands/s; IDs %s)' % (
        r['frames'], r['lines'], r['bytes'], p0, r['held'], c['records'], c['max']['ticks'], c['max']['scsi_cmds'], c['max']['scsi_ids'])
    return phase1 + '; crash phase: ' + netlog_crash(args, os.path.join(d, 'crash'))


def netlog_crash(args, d):
    """the crash phase of test netlog: bench/crashtest as test crash runs it (Mac ROM, the boot image's report files)
    with the DaynaPORT at ID 4: its six crash records received whole by netlog.py, each equal to its entry in Crash
    report.txt/.bin as reports.py --crash shows it (text and decoded dump records), five in the first boot and the
    Alert()'s at the next start; no frame missing"""
    os.makedirs(d, exist_ok=True)
    hdf = prep_hdf(args, d, [(os.path.join(OUT, 'crashtest'), 'c/crashtest')], ['Run >NIL: crashtest'])
    img = boot_copy(d)
    rep, cdir = os.path.join(d, 'netlog.json'), os.path.join(d, 'records')
    if os.path.exists(rep): os.remove(rep)
    if os.path.isdir(cdir): shutil.rmtree(cdir)
    us = []
    for _ in range(2):
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); s.bind(('127.0.0.1', 0)); us.append(s.getsockname()[1]); s.close()
    err = open(os.path.join(d, 'netlog_stderr.txt'), 'w')
    nl = subprocess.Popen(PY + [os.path.join(BOOT, 'netlog.py'), '--frames', '127.0.0.1:%d' % us[0], '--out', os.path.join(d, 'netlog.txt'),
                                '--report', rep, '--crash-dir', cdir, '--quiet'], stdout=subprocess.DEVNULL, stderr=err)
    net = ['-netdev', 'dgram,id=n0,local.type=inet,local.host=127.0.0.1,local.port=%d,remote.type=inet,remote.host=127.0.0.1,remote.port=%d' % (us[1], us[0]),
           '-device', 'scsi-daynaport,scsi-id=4,netdev=n0,mac=02:00:00:4e:4c:04']
    try:
        with Q.Qemu('netlog-crash', d, scsi(0, img, snapshot=False) + scsi(1, hdf) + net) as q:
            check(q.wait_log(r'\[netlog\] DaynaPORT at id 4', 120), 'Not found: the DaynaPORT at ID 4')
            for k in range(1, 6):
                check(q.wait_log(r'\[crash\] report %d written' % k, 150 if k == 1 else 60), 'Not written: crash report %d' % k)
            m = q.wait_log(r'boot #02', 120)
            check(m, 'Not reset: dead-end Alert() of crashtest step 3')
            check(q.wait_log(r'\[crash\] report 6 written', 60, start=m.start()), 'Not written: crash report 6 (Alert(), next start)')
            check(q.wait_log(r'\[netlog\] DaynaPORT at id 4', 120, start=m.start()), 'Not found: the DaynaPORT at ID 4 after the reset')
            end = time.time() + 30
            while time.time() < end and not os.path.exists(os.path.join(cdir, 'crash-2-1.txt')): time.sleep(0.5)
            time.sleep(10)
            q.mouse_button(1); time.sleep(0.3); q.mouse_button(0)      # the alert shown after the reset
            check(q.wait_log(r'\[crashtest\] later boot', 120, start=m.start()), 'Not booted: Workbench after the reset')
    finally:
        nl.send_signal(signal.SIGTERM)
        try: nl.wait(15)
        except subprocess.TimeoutExpired: nl.kill(); nl.wait()
        err.close()
    check(os.path.exists(rep), 'Not written: the report of netlog.py')
    with open(rep) as f: r = json.load(f)
    check(not r['bad'], 'Not taken by netlog.py: %s' % '; '.join(r['bad'][:3]))
    check(not r['gaps'], 'Gaps: frames %s missing' % ', '.join('%d-%d' % (g['from'], g['to']) for g in r['gaps'][:5]))
    check(not r['crash_incomplete'], 'Not received whole: crash records %s' % r['crash_incomplete'])
    got = [(c['start'], c['number'], c['entry']) for c in r['crashes']]
    check(got == [(1, 1, 1), (1, 2, 2), (1, 3, 3), (1, 4, 4), (1, 5, 5), (2, 1, 6)],
          'Not the six crash records (boot, record, entry): %s' % got)
    text = reports(img, '--crash')
    ents = {int(e.split(' ', 1)[0]): e.split('\n', 1)[1] for e in text.split('---- entry ')[1:]}
    check(sorted(ents) == [1, 2, 3, 4, 5, 6], 'Not 6 entries in Crash report.txt: %s' % sorted(ents))
    for c in r['crashes']:
        mine = open(c['file']).read()
        if mine != ents[c['entry']]:
            a, b = ents[c['entry']].split('\n'), mine.split('\n')
            k = next((i for i in range(min(len(a), len(b))) if a[i] != b[i]), min(len(a), len(b)))
            raise Fail('Not equal to entry %d of the crash report: line %d received %r, report %r' % (
                c['entry'], k + 1, b[k] if k < len(b) else None, a[k] if k < len(a) else None))
    check(r['counters']['records'] >= 10, 'Not received: the counters (%d records)' % r['counters']['records'])
    return '6 crash records received whole (%s), each equal to its entry of Crash report.txt/.bin; %d frames in %d boots, none missing' % (
        ', '.join('%s %d+%d bytes' % (c['event'].split(':')[0] or '?', c['text_bytes'], c['dump_bytes']) for c in r['crashes']), r['frames'], r['boots'])


def tb_tree(root):
    """the shared folder on the host: files around the sizes of a transfer (4 KB, 32 KB), drawers, 100 and 120 files in a
    drawer, names the card's listing changes"""
    rnd = random.Random(12)

    def put(rel, size):
        p = os.path.join(root, rel)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, 'wb') as f: f.write(rnd.randbytes(size))
    for n in (0, 1, 4095, 4096, 4097, 32767, 32768, 32769, 65536, 70001): put('Tree/s%d' % n, n)
    put('Tree/Read Me', 3000)
    put('Tree/Sub/Deeper/Deepest/leaf.txt', 5000)
    put('big.dat', (3 << 19) + 123)
    for i in range(100): put('Many/f%03d' % i, 100 + i)
    for i in range(120): put('More/m%03d' % i, 10 + i)
    put('Names/A name of more than thirty-two characters, one', 111)
    put('Names/A name of more than thirty-two characters, two', 222)
    put('Names/caf\u00e9', 333)
    put('Names/.hidden', 5)
    put('Names/' + 'L' * 70, 6)
    put('Names/' + 'D' * 40 + '/inside', 7)
    os.makedirs(os.path.join(root, 'Empty'))


def tb_want(root):
    """the host's tree as the volume is to show it: the first 100 objects of a drawer by name, names cut at 32 characters,
    "?" for a character that is not ASCII; left out: names with a dot first or of 64 and more characters"""
    want = {}

    def walk(host, rel):
        names = sorted((n for n in os.listdir(host) if not n.startswith('.') and len(n) < 64), key=lambda n: n.encode())
        seen = set()
        for n in names[:100]:
            s = ''.join(c if ord(c) < 127 else '?' for c in unicodedata.normalize('NFC', n))[:32]
            k = 1
            base = s
            while s.lower() in seen:
                k += 1
                s = base[:29] + '~%d' % k
            seen.add(s.lower())
            p, q = os.path.join(host, n), rel + s
            if os.path.isdir(p):
                want[q] = ('D', 0, 0)
                if len(n) < 32: walk(p, q + '/')
            else:
                data = open(p, 'rb').read()
                want[q] = ('F', zlib.crc32(data), len(data))
    walk(root, '')
    return want


def tb_disks(hdf, folder, *opt):
    """the bench's disks, the test volume (ID 1, written in place) as a drive of a BlueSCSI whose shared folder is folder"""
    a = fs_args(hdf)
    i = next(i for i, x in enumerate(a) if x.startswith('scsi-hd,scsi-id=1,'))
    if folder: a[i] += ',toolbox-dir=' + ','.join((folder,) + opt)
    return a


def tb_window(q, d):
    """the Workbench with the icon of the volume shared: its window opened by a double-click; the drawer Tree has an icon"""
    check(q.wait_log(r'SetSwitch on', 120), 'Not reached: Workbench')
    x, y = wait_text(q, d, 'shared', 60)
    ppm = os.path.join(d, 'window.ppm')
    time.sleep(3)
    for _ in range(3):
        at = q.move_to(x + 20, y - 12, ppm)
        check(at, 'Not found: the mouse pointer')
        for s in (1, 0, 1, 0): q.mouse_button(s); time.sleep(0.12)
        end = time.time() + 15
        while time.time() < end:
            if text_at(q.screendump(ppm), 'Tree'): return 'window opened'
            time.sleep(1)
    check(False, 'Not opened: the window of the volume shared')


def tb_requester(q, d):
    """the requester for a file kept in memory that the card has no room for: Retry asks again, Cancel ends it"""
    ppm = os.path.join(d, 'requester.ppm')
    for button in ('Retry', 'Cancel'):
        x, y = wait_text(q, d, button, 300)
        shutil.copy(os.path.join(d, 'text.ppm'), ppm)
        check(q.click(x + 8, y + 3, os.path.join(d, 'text.ppm')), 'Not clicked: ' + button)
        time.sleep(3)
    return 'requester with Retry and Cancel'


def t_cdchange(args, d):
    """cd.device's CD_EJECT on a BlueSCSI's CD folder (tests/qemu-bluescsi-toolbox.patch, scsi-cd): each eject puts the next
    image into the drive, in the card's order (by name without case, the first again after the last; the folder's own order,
    which $D8 counts by, is another one here), calls the interrupt of CD_ADDCHANGEINT until CD_REMCHANGEINT, and CD0: shows the
    new disc's volume. Five machines. 1: three images. 2: the volume on CD0:. 3: names over 32 characters with a .cue each, which the card counts and
    does not list; an eject by the drive itself between two of CD_EJECT, after which the disc's size tells the image. 4: images
    of one size. 5: a drive without the Toolbox: nothing changes"""
    names = ('First', 'Second', 'Third')
    isos, size = [], []
    for i, n in enumerate(names):
        tree, iso = os.path.join(d, 'tree' + n), os.path.join(d, n + '.iso')
        fs_make_tree(tree, i + 1, many=5)
        with open(os.path.join(tree, 'only ' + n), 'wb') as f: f.write(bytes(300000 * i + 7))
        sh(['hdiutil', 'makehybrid', '-quiet', '-iso', '-joliet', '-iso-volume-name', n.upper(), '-joliet-volume-name', n, '-o', iso, tree])
        isos.append(iso)
        size.append(os.path.getsize(iso) // 2048)
    check(len(set(size)) == 3, 'Not three sizes: the discs (%s)' % size)

    def machine(sub, files, lines, toolbox=True, same=False, cue=False):
        e = os.path.join(d, sub)
        cds = os.path.join(e, 'card', 'CD3')
        os.makedirs(cds)
        for iso, f in zip(isos, files):
            f = os.path.join(cds, f)
            clone(iso, f)
            if same: os.truncate(f, max(size) * 2048)
            if cue:
                with open(f[:-4] + '.cue', 'w') as c: c.write('FILE "%s" BINARY\n  TRACK 01 MODE1/2048\n    INDEX 01 00:00:00\n' % os.path.basename(f))
        with open(os.path.join(cds, 'Notes.txt'), 'w') as f: f.write('not an image\n')
        hdf = prep_hdf(args, e, [(os.path.join(OUT, 'fstest'), 'c/fstest')], lines + ['fstest TREE SYS:S SYS:done.txt'])
        fs_install(hdf)
        sh(PY + [os.path.join(BOOT, 'cd32', 'install.py'), hdf])
        cd = cdrom(3, os.path.join(cds, files[0]))
        if toolbox: cd[1] += ',toolbox-dir=' + os.path.join(e, 'card')
        with Q.Qemu('cdchange-' + sub, e, fs_args(hdf) + cd, bios=False, console='A') as q:
            check(q.wait_log(r'\[fstest\] tree SYS:S: \d+ objects', 400), 'Not completed: %s (%s)' % (sub, ' / '.join(re.findall(r'\[(?:fstest|cdtest)\] [^\n]*', q.log())[-3:])))
            time.sleep(2)
            no_bad(q)
            return e, hdf, q.log()

    def discs(what, log, want):
        """the discs cdtest saw, one after the other: volume, lead-out from the TOC, data read after the change the disc's own"""
        got = re.findall(r'\[cdtest\] disc err (\w+) leadout (\w+) (same|differs) volume (\w*)', log)
        exp = [('000000', '%08X' % (size[i] if what != 'one size' else max(size)), 'same', names[i].upper()) for i in want]
        check([(a, b.upper(), c, v) for a, b, c, v in got] == exp, 'Not as expected: the discs, %s (%s, expected %s)' % (what, got, exp))

    def ejects(what, log, n, said='interrupt changed'):
        got = re.findall(r'\[cdtest\] CD_EJECT err 00 was 00 ([^\n]*)', log)
        check(got == [said] * n, 'Not as expected: CD_EJECT and its interrupt, %s (%s, expected %d x %s)' % (what, got, n, said))
        check(not re.search(r'CD_REMCHANGEINT err (?!00 removed)', log), 'Not removed: the change interrupt, ' + what)

    def three():
        # the folder's order (by character code): B, C, a; the card's: a, B, C
        e, hdf, log = machine('three', ('a first.iso', 'B second.iso', 'C third.iso'), [
            'fstest TREE CD0: SYS:cd1.txt', 'cdtest CHANGE 2', 'fstest WAIT First: 60', 'fstest TREE First: SYS:cd2.txt'])
        discs('three images', log, (0, 1, 2, 0))
        ejects('three images', log, 2)
        for n in ('cd1.txt', 'cd2.txt'):
            fs_same(fs_host_tree(os.path.join(d, 'treeFirst'), False), fs_listing(fs_get(hdf, e, n), False), 'the first disc, ' + n)
        return 'three images in the card\'s order, interrupt called and removed'

    def volume():
        e, hdf, log = machine('volume', ('one.iso', 'two.iso', 'zero.iso'), [
            'fstest WAIT First: 60', 'cdtest CHANGE 0', 'fstest WAIT Second: 60', 'fstest TREE Second: SYS:cd2.txt'])
        discs('the volume', log, (0, 1))
        check('[fstest] found: Second:' in log, 'Not seen: the volume of the next disc')
        fs_same(fs_host_tree(os.path.join(d, 'treeSecond'), False), fs_listing(fs_get(hdf, e, 'cd2.txt'), False), 'the second disc')
        return 'the next disc\'s volume on CD0: equal to the host\'s'

    def long_names():
        f = tuple('An adventure of some length (Europe) (Disc %d).iso' % i for i in (1, 2, 3))
        e, hdf, log = machine('long', f, ['cdtest CHANGE 0', 'cdtest DRIVE', 'fstest WAIT Third: 60', 'cdtest CHANGE 1'], cue=True)
        check('[cdtest] TD_EJECT err 0000' in log, 'Not done: the eject by the drive')
        discs('long names', log, (0, 1, 2, 0, 1))
        ejects('long names', log, 1)
        return 'names over 32 characters with .cue files, an eject by the drive between'

    def one_size():
        e, hdf, log = machine('size', ('d1.iso', 'd2.iso', 'd3.iso'), ['cdtest CHANGE 2'], same=True)
        discs('one size', log, (0, 1, 2, 0))
        ejects('one size', log, 2)
        return 'images of one size'

    def none():
        e, hdf, log = machine('none', ('d1.iso', 'd2.iso', 'd3.iso'), ['cdtest CHANGE 1'], toolbox=False)
        discs('no Toolbox', log, (0, 0, 0))
        ejects('no Toolbox', log, 1, 'no interrupt unchanged')
        return 'without the Toolbox no change'

    return '; '.join(side_by_side([three, volume, long_names, one_size, none]))


def t_toolbox(args, d):
    """the shared folder of a BlueSCSI as the volume shared: (toolboxfs/; tests/qemu-bluescsi-toolbox.patch, on the drive
    the system runs from). Four machines. 1: the folder read in full, drawers, a drawer of 100 and one of 120 files and
    names the listing changes among it; copied in and out, from the folder into the folder, a file over 1 MB; bench/fstest
    SHARE (two files at once, reads in the middle, changes in place, what is refused, random operations) while the system
    copies files on the same drive; the folder on the host equal to what the volume shows; Workbench's window of it. 2: a
    card that is full: the error of a write, and the requester for a file that was kept in memory. 3: a firmware without
    the capabilities ($D9/1), a read error in between. 4: no BlueSCSI: no volume, no memory left in use"""
    fst = os.path.join(OUT, 'fstest')

    def disk(sub, lines, folder):
        e = os.path.join(d, sub)
        os.makedirs(e)
        if folder: tb_tree(os.path.join(e, 'card'))
        bg = os.path.join(e, 'bg')
        with open(bg, 'w') as f: f.write('Copy SYS:C SYS:bg1 ALL QUIET\nCopy SYS:bg1 SYS:bg2 ALL QUIET\nfstest TREE SYS:bg2 SYS:bg.txt\n')
        hdf = prep_hdf(args, e, [(fst, 'c/fstest'), (bg, 's/bg')], lines)
        sh(PY + [os.path.join(BOOT, 'toolboxfs', 'install.py'), hdf])
        return e, hdf, os.path.join(e, 'card')

    def ended(q, what, timeout=600):
        check(q.wait_log(r'\[fstest\] tree SYS:S: \d+ objects', timeout), 'Not completed: %s (%s)' % (what, ' / '.join(re.findall(r'\[fstest\] [^\n]*', q.log())[-3:])))

    def full():
        e, hdf, card = disk('all', [
            'FailAt 21', 'fstest WAIT shared: 20', 'fstest READ shared:big.dat', 'fstest TREE shared: SYS:t0.txt',
            'Assign IN: shared:Tree/Sub', 'Copy IN:Deeper/Deepest/leaf.txt SYS:leaf.txt', 'Assign IN: REMOVE',
            'Copy shared:Tree SYS:In ALL QUIET', 'fstest TREE SYS:In SYS:in.txt',
            'Run >NIL: <NIL: Execute S:bg',
            'MakeDir shared:Work', 'fstest SHARE shared:Work 7 400',
            'MakeDir shared:Out', 'Copy SYS:C shared:Out/C ALL CLONE QUIET',
            'Copy shared:Out/C shared:Again ALL QUIET', 'Copy shared:big.dat shared:Work/big.dat', 'Copy shared:big.dat SYS:big.dat',
            'Copy SYS:big.dat shared:Work/in.dat',
            'fstest NOTIFY shared:Work', 'Copy SYS:Utilities.info shared:Tree.info',
            'Copy SYS:S/User-Startup shared:Many/new >SYS:e1.txt', 'MakeDir shared:More/new >SYS:e2.txt',
            'Delete shared:big.dat >SYS:e3.txt', 'Rename shared:big.dat shared:other >SYS:e4.txt', 'List shared:Names/' + 'D' * 32 + ' >SYS:e5.txt',
            'Info >SYS:info.txt', 'fstest TREE shared: SYS:t1.txt', 'fstest TREE SYS:C SYS:c.txt', 'fstest TREE SYS:S SYS:done.txt'], True)
        before = tb_want(card)
        with Q.Qemu('toolbox', e, tb_disks(hdf, card), bios=False, console='A') as q:
            check(q.wait_log(r'\[sd\] /shared', 240), 'Not found: the BlueSCSI of SCSI ID 1')
            ended(q, 'the copies on the shared folder', 900)
            check(q.wait_log(r'\[fstest\] tree SYS:bg2: \d+ objects, \d+ bytes, 0 problems', 120), 'Not completed: the copies on the system\'s own drive meanwhile')
            log = q.log()
            m = re.search(r'\[fstest\] share passed: (\d+) operations', log)
            check(m, 'Not passed: fstest SHARE (%s)' % ' / '.join(re.findall(r'\[fstest\] (?:MISMATCH|share)[^\n]*', log)[:4]))
            check('[fstest] not notified: file' not in log, 'Not notified: a file of the shared folder written')
            shot = tb_window(q, e)
            no_bad(q)
        fs_same(before, fs_listing(fs_get(hdf, e, 't0.txt')), 'the shared folder')
        leaf = [open(p, 'rb').read() for p in (os.path.join(card, 'Tree/Sub/Deeper/Deepest/leaf.txt'), fs_get(hdf, e, 'leaf.txt'))]
        check(leaf[0] == leaf[1], 'Not equal: a file read by an assign to a drawer of the folder')
        after = tb_want(card)
        fs_same(after, fs_listing(fs_get(hdf, e, 't1.txt')), 'the shared folder after the writes')
        sub = lambda t, p: {k[len(p):]: v for k, v in t.items() if k.startswith(p)}
        fs_same(sub(before, 'Tree/'), fs_listing(fs_get(hdf, e, 'in.txt')), 'the drawer copied out of the folder')
        c = fs_listing(fs_get(hdf, e, 'c.txt'))
        for what, t in (('SYS:C copied into the folder', sub(after, 'Out/C/')), ('the drawer copied from the folder into it', sub(after, 'Again/')),
                        ('the copies on the system\'s drive', fs_listing(fs_get(hdf, e, 'bg.txt')))): fs_same(c, t, what)
        check(after['big.dat'] == before['big.dat'] == after['Work/big.dat'] == after['Work/in.dat'], 'Not equal: the file of 1.5 MB after its copies')
        check(len(os.listdir(os.path.join(card, 'Many'))) == 100 and len(os.listdir(os.path.join(card, 'More'))) == 120, 'Not refused: a new object in a drawer of 100')
        text = lambda n: open(fs_get(hdf, e, n), 'rb').read().decode('latin-1')
        for n, want in (('e1.txt', 'full'), ('e2.txt', 'full'), ('e3.txt', 'protected from deletion'), ('e4.txt', 'packet request type unknown'), ('e5.txt', 'invalid')):
            check(want in text(n).lower(), 'Not refused with its reason: %s (%r, expected "%s")' % (n, text(n)[:120], want))
        check(re.search(r'^SD0:.*Read/Write\s+shared\s*$', text('info.txt'), re.M), 'Not shown by Info: SD0: as volume shared (%s)' % text('info.txt')[:400])
        return '%d objects, %s random operations, %s' % (len(after), m.group(1), shot)

    def room():
        e, hdf, card = disk('room', ['FailAt 21', 'fstest WAIT shared: 20', 'fstest FILL shared:full 1024', 'Copy SYS:System/Format shared:Format >SYS:e1.txt', 'fstest TREE SYS:S SYS:done.txt'], True)
        with Q.Qemu('toolbox-room', e, tb_disks(hdf, card, 'toolbox-room=500000'), bios=False, console='A') as q:
            m = q.wait_log(r'\[fstest\] fill shared:full: write error (\d+), close error (\d+)', 300)
            check(m and m.group(1) == '221', 'Not refused: a write to a full card (%s)' % (m.group(0) if m else 'no answer'))
            ended(q, 'the copy onto a full card')
            no_bad(q)
        said = open(fs_get(hdf, e, 'e1.txt'), 'rb').read().decode('latin-1')
        check('full' in said.lower(), 'Not told: a copy onto a full card (%r)' % said[:200])
        return 'card full: error 221'

    def held():
        e, hdf, card = disk('held', ['FailAt 21', 'fstest WAIT shared: 20', 'Copy shared:big.dat shared:big2.dat', 'fstest TREE SYS:S SYS:done.txt'], True)
        with Q.Qemu('toolbox-held', e, tb_disks(hdf, card, 'toolbox-room=1200000'), bios=False, console='A') as q:
            check(q.wait_log(r'\[sd\] /shared', 240), 'Not found: the BlueSCSI')
            x = tb_requester(q, e)
            ended(q, 'the copy after the requester')
            check(q.wait_log(r'\[sd\] file not saved', 5), 'Not reported: a file kept in memory that the card did not take')
            no_bad(q)
        return x

    def old():
        e, hdf, card = disk('old', ['FailAt 21', 'fstest WAIT shared: 20', 'Copy shared:big.dat SYS:big.dat', 'Copy SYS:big.dat shared:new.dat', 'List shared:Tree >SYS:e1.txt',
                                    'MakeDir shared:New >SYS:e2.txt', 'fstest TREE SYS:S SYS:done.txt'], True)
        with Q.Qemu('toolbox-old', e, tb_disks(hdf, card, 'toolbox-caps=0', 'toolbox-badread=20'), bios=False, console='A') as q:
            ended(q, 'the copies with an older firmware')
            no_bad(q)
        big = open(os.path.join(card, 'big.dat'), 'rb').read()
        check(open(os.path.join(card, 'new.dat'), 'rb').read() == big and open(fs_get(hdf, e, 'big.dat'), 'rb').read() == big,
              'Not equal: the file of 1.5 MB copied out and in with an older firmware and one read error')
        check(not os.path.exists(os.path.join(card, 'New')), 'Not refused: a new drawer with an older firmware')
        return 'older firmware, a read error: equal'

    def none():
        e, hdf, _ = disk('none', ['FailAt 21', 'fstest WAIT shared: 2', 'fstest READ SD0:x', 'List >NIL: SD0:', 'Avail FLUSH >SYS:a0.txt', 'List >NIL: SD0:', 'List >NIL: SD0:', 'List >NIL: SD0:',
                                  'Avail FLUSH >SYS:a1.txt', 'fstest TREE SYS:S SYS:done.txt'], False)
        with Q.Qemu('toolbox-none', e, tb_disks(hdf, None), bios=False, console='A') as q:
            ended(q, 'the start without a BlueSCSI')
            check('[fstest] not found: shared:' in q.log() and '[sd]' not in q.log(), 'Not left out: the volume without a BlueSCSI')
            check(re.search(r'\[fstest\] read SD0:x: 0 bytes, error 218', q.log()), 'Not refused: SD0: without a BlueSCSI (%s)' % re.findall(r'\[fstest\] read[^\n]*', q.log())[:1])
            check(q.wait_log(r'SetSwitch on', 120), 'Not reached: Workbench')
            time.sleep(5)
            q.screendump(os.path.join(e, 'start.ppm'))
            no_bad(q)
        a, b = (re.search(r'^total\s+(\d+)', open(fs_get(hdf, e, n)).read(), re.M | re.I).group(1) for n in ('a0.txt', 'a1.txt'))
        check(abs(int(a) - int(b)) < 64, 'Not given back: memory of the handler without a BlueSCSI (%s bytes free, %s after three starts)' % (a, b))
        return 'without a BlueSCSI no volume, no memory kept'

    return '; '.join(side_by_side([full, room, held, old, none]))


def t_macvol(args, d):
    """Mac volumes on the handler: an HFS+ volume made by hdiutil read with its resource fork; an HFS volume
    with the WRITE option: Copy, Protect, Filenote, Rename, then random operations (bench/fstest STRESS); the
    volume checked on the host by fsck_hfs, hfsutils and the handler's own volume layer (macfs/host/fstool)"""
    tree = os.path.join(d, 'tree')
    fs_make_tree(tree, 3)
    hfsp, hfs = os.path.join(d, 'hfsplus.dmg'), os.path.join(d, 'hfs.hda')
    sh(['hdiutil', 'create', '-quiet', '-srcfolder', tree, '-fs', 'HFS+', '-volname', 'Plus', '-format', 'UDRW', '-layout', 'SPUD', hfsp])
    hfs_image(hfs, 10, 'Stress')
    hdf = prep_hdf(args, d, [(os.path.join(OUT, 'fstest'), 'c/fstest')],
                   ['fstest TREE MAC2: SYS:hfsp.txt', 'MakeDir MAC1:cmd', 'fstest NOTIFY MAC1:cmd',
                    'Copy SYS:C MAC1:cmd/C ALL CLONE QUIET',
                    'Protect MAC1:cmd/C/Dir +s', 'Filenote MAC1:cmd/C/List "a comment"', 'Filenote MAC1:cmd/C/Sort "TEXT/ttxt"',
                    'Rename MAC1:cmd/C/Type MAC1:cmd/Typ2', 'Copy MAC1:cmd/C RAM:back ALL CLONE QUIET',
                    'Copy SYS:C/Dir MAC1:cmd/C/Sort.rsrc', 'Relabel MAC1: Changed',
                    'fstest TREE SYS:C SYS:c.txt', 'fstest TREE RAM:back SYS:back.txt', 'fstest STRESS MAC1:stress 5 600',
                    'Rename L:MacFileSystem.hfsplus L:MacFileSystem.hfsplus-gone', 'fstest DIE MAC2:', 'FailAt 21', 'fstest WAIT MAC2: 5'])
    fs_install(hdf, '--write')
    with Q.Qemu('macvol', d, fs_args(hdf) + scsi(2, hfs, snapshot=False) + scsi(4, hfsp), bios=False, console='A') as q:
        check(q.wait_log(r'\[fstest\] tree MAC2:: \d+ objects, \d+ bytes, 0 problems', 240), 'Not read: the HFS+ volume')
        m = q.wait_log(r'\[fstest\] notify (passed|FAILED)', 60)
        check(m and m.group(1) == 'passed', 'Not notified: a write to a file, a delete in a directory (StartNotify)')
        m = q.wait_log(r'\[fstest\] stress (passed|FAILED)', 600)
        check(m and m.group(1) == 'passed', 'Not passed: random operations on the HFS volume (%s)' %
              ' / '.join(re.findall(r'\[fstest\] (?:MISMATCH|not)[^\n]*', q.log())[:3]))
        st = re.search(r'\[fstest\] stress: (\d+) operations, 0 mismatches, (\d+) files', q.log())
        # the HFS+ back end's load file gone: MAC2:'s unit ended (the back end unloaded with its last volume), and
        # started again by the next use it finds no back end for its volume and mounts none
        m = q.wait_log(r'\[fstest\] die MAC2:: ([^\n]*)', 60)
        check(m and m.group(1).startswith('done'), 'Not ended: the unit of MAC2: (ACTION_DIE: %s)' % (m.group(1) if m else 'no answer'))
        hp = re.findall(r'\[fs\] L:MacFileSystem\.hfsplus (loaded|unloaded)', q.log())
        check(hp == ['loaded', 'unloaded'], 'Not loaded once and unloaded with its volume: the HFS+ back end (%s)' % ', '.join(hp))
        check(q.wait_log(r'\[fstest\] not found: MAC2:', 60, start=m.end()), 'Mounted: MAC2: without the HFS+ back end')
        check(re.search(r'\[fs\] L:MacFileSystem\.hfsplus not loaded: volume not mounted', q.log()[m.end():]),
              'Not said: the HFS+ back end missing (console line)')
        time.sleep(2)
        no_bad(q)
    fs_same(fs_host_tree(tree, True), fs_listing(fs_get(hdf, d, 'hfsp.txt')), 'the HFS+ volume (names, checksums, resource fork)')
    c, back = fs_listing(fs_get(hdf, d, 'c.txt'), full=True), fs_listing(fs_get(hdf, d, 'back.txt'), full=True)
    check('Type' in c and 'Type' not in back and len(back) == len(c) - 1, 'Not renamed: C/Type on the HFS volume')
    for k, v in back.items():
        w = list(c[k])
        if k == 'Dir': w[3] |= 0x40
        if k == 'List': w[5] = 'a comment'
        if k == 'Sort': w[5] = 'TEXT/ttxt'
        check(tuple(w) == v, 'Not equal after Copy CLONE to the HFS volume and back: %s (%s, %s)' % (k, tuple(w), v))
    fsck = fsck_hfs(hfs)
    env = dict(os.environ, HOME=d)
    vol = sh(['hmount', hfs], env=env)
    ls = sh(['hls', '-l', ':cmd:C'], env=env)
    sh(['humount'], env=env)
    check('"Changed"' in vol, 'Not renamed: the HFS volume (Relabel; %s)' % vol.strip()[:80])
    m = re.search(r'TEXT/ttxt\s+(\d+)\s+(\d+).* Sort', ls)
    check(m, 'Not set: type and creator of C/Sort (%s)' % ls[:200])
    check(int(m.group(1)) == c['Dir'][2] and int(m.group(2)) == c['Sort'][2], 'Not written: the resource fork of C/Sort as Sort.rsrc (%s bytes)' % m.group(1))
    out = sh([os.path.join(OUT, 'macfs', 'host-' + platform.machine(), 'fstool'), hfs, 'check', 'stress'])
    check('all equal' in out, 'Not equal: the stress manifest read back on the host (%s)' % out.strip()[-200:])
    return 'HFS+ read with equal checksums and resource fork, its back end loaded and unloaded, missing: not mounted; HFS: Copy CLONE both ways equal, notification, resource fork, Relabel, %s random operations (%s files), %s' % (st.group(1), st.group(2), fsck)


VENV_PY = os.path.join(os.path.dirname(XDF), 'python')


def make_cd(args, d, autorun=None, system=None, second=None, more=()):
    """an install CD of this build (out/) with the test volume, or system (a volume image), as its first system, named Workbench 3.1,
    and install system, and second, another volume image, as its second, named OS 3.9; with system the ones that went on the CD are
    kept as d/system.hdf and d/second.hdf; more: further arguments of mkcd.py"""
    os.makedirs(d, exist_ok=True)
    if system: hdf = os.path.join(d, 'wb.hdf'); clone(system, hdf)
    else: hdf = prep_hdf(args, d)
    cd = os.path.join(d, 'install.hda')
    cmd = [VENV_PY, '-I', os.path.join(BOOT, 'mkcd.py'), '--build', OUT, '--out', cd, '--replace', '--hdf', hdf, 'Workbench 3.1',
           '--work', os.path.join(d, 'work')]
    if second: cmd += ['--hdf', second, 'OS 3.9']
    if autorun: cmd += ['--autorun', autorun]
    sh(cmd + list(more))
    os.remove(hdf)
    if system: os.rename(os.path.join(d, 'work', 'system1.hdf'), os.path.join(d, 'system.hdf'))
    if second: os.rename(os.path.join(d, 'work', 'system2.hdf'), os.path.join(d, 'second.hdf'))
    shutil.rmtree(os.path.join(d, 'work'), ignore_errors=True)
    chip_block(cd)
    return cd


CDDA_STAIR = [1000 + 100 * k for k in range(9)]         # Hz, left channel of the test disc's track 2, a second each


def cdda_disc(d):
    """a disc of three tracks as a cue sheet with an ISO and two WAV files, and its list for the drive (tests/cue.py):
    track 2 (9 s after 2 s that are in no file) a sine of CDDA_STAIR on the left, 3000 Hz on the right; track 3 (after 2 s of
    silence in its file) 4 s of 2500 Hz; amplitude 16000. -> (ISO, list)"""
    tree = os.path.join(d, 'tree')
    os.makedirs(tree, exist_ok=True)
    with open(os.path.join(tree, 'random.bin'), 'wb') as f: f.write(random.Random(32).randbytes(1 << 20))
    iso, cue, lst = (os.path.join(d, 'music.' + x) for x in ('iso', 'cue', 'txt'))
    sh(['hdiutil', 'makehybrid', '-quiet', '-ov', '-iso', '-joliet', '-iso-volume-name', 'MUSIC', '-joliet-volume-name', 'Music', '-o', iso, tree])

    def wav(name, secs):
        """secs: (Hz left, Hz right) of each second, 0 silence"""
        pcm, a, b = [], 0.0, 0.0
        for l, r in secs:
            for _ in range(44100):
                a += l / 44100; b += r / 44100
                pcm += (round(16000 * math.sin(2 * math.pi * a)) if l else 0, round(16000 * math.sin(2 * math.pi * b)) if r else 0)
        raw = struct.pack('<%dh' % len(pcm), *pcm)
        note = b'LIST' + struct.pack('<I', 5) + b'INFOx\0'                # a chunk of odd length before the samples
        with open(os.path.join(d, name), 'wb') as f:
            f.write(b'RIFF' + struct.pack('<I', 36 + len(note) + len(raw)) + b'WAVEfmt ' + struct.pack('<IHHIIHH', 16, 1, 2, 44100, 176400, 4, 16)
                    + note + b'data' + struct.pack('<I', len(raw)) + raw)
    wav('track 2.wav', [(f, 3000) for f in CDDA_STAIR])
    wav('track 3.wav', [(0, 0)] * 2 + [(2500, 2500)] * 4)
    with open(cue, 'w') as f:
        f.write('FILE "music.iso" BINARY\n  TRACK 01 MODE1/2048\n    INDEX 01 00:00:00\nFILE "track 2.wav" WAVE\n  TRACK 02 AUDIO\n    PREGAP 00:02:00\n'
                '    INDEX 01 00:00:00\nFILE "track 3.wav" WAVE\n  TRACK 03 AUDIO\n    INDEX 00 00:00:00\n    INDEX 01 00:02:00\n')
    sh(PY + [os.path.join(HERE, 'cue.py'), cue, lst])
    return iso, lst


def cdda_heard(path):
    """what a WAV holds of cdda_disc's tones: per 20 ms the left amplitudes of CDDA_STAIR, of 2500 Hz and of Paula's 554.2 Hz,
    and the right one of 3000 Hz -> (rate, samples left, [(second, stair or None, its amplitude, 2500 Hz, Paula, 3000 Hz)])"""
    rate, x, y = wav_left(path)
    n, out = rate // 50, []
    tab = {f: ([math.cos(2 * math.pi * f * i / rate) for i in range(n)], [math.sin(2 * math.pi * f * i / rate) for i in range(n)])
           for f in CDDA_STAIR + [2500, 554.22, 3000]}

    def amp(z, f): return 2 / n * math.hypot(math.sumprod(z, tab[f][0]), math.sumprod(z, tab[f][1]))
    for i in range(0, min(len(x), len(y)) - n, n):
        z, r = x[i:i + n], y[i:i + n]
        if max(z) - min(z) < 100 and max(r) - min(r) < 100: out.append((i / rate, None, 0, 0, 0, 0)); continue
        a, k = max((amp(z, f), k) for k, f in enumerate(CDDA_STAIR))
        right = amp(r, 3000)
        # a stair only beside the track's right channel, which the left one is without: the Mac's startup sound is none
        out.append((i / rate, k if a > 500 and right > 500 and amp(z, 3000) < 0.1 * right else None, a, amp(z, 2500), amp(z, 554.22), right))
    return rate, x, out


def cdda_pitch(rate, x, f, at):
    """the frequency near f in the 0.4 s from second at on: by the phase of its first and its second half"""
    n = rate // 5
    ph = []
    for h in (0, 1):
        i0 = int(at * rate) + h * n
        z = x[i0:i0 + n]
        ph.append(math.atan2(-sum(v * math.sin(2 * math.pi * f * (i0 + i) / rate) for i, v in enumerate(z)),
                             sum(v * math.cos(2 * math.pi * f * (i0 + i) / rate) for i, v in enumerate(z))))
    dp = (ph[1] - ph[0] + math.pi) % (2 * math.pi) - math.pi
    return f + dp / (2 * math.pi * n / rate)


def t_cdda(args, d):
    """A disc's audio tracks (cd32/cdda.h, cart/devices/audio.c; docs/cartridge.md "Chip set CD32") from the Mac ROM: a CD-ROM drive
    with a data and two audio tracks (cdda_disc, tests/qemu-scsi-cd-audio.patch), the chip set CD32, qemu's WAV output. bench/cdtest PLAY
    through cd.device, bench/akitest PLAY through Akiko with AmigaOS off. CD Audio Automatic: the track's steps heard one after the
    other at their pitch (0.1 %), a second each, the right channel's tone on the right only, beside a tone of Paula's as loud as one of its voices;
    where Paula's tone begins the sound is at the position the program is told (3 sectors); silence and the same position during a
    pause; CD_ATTENUATE's half level and the way back; the end after the whole track, told to the program; an aborted play silent.
    CD-ROM Drive with a drive that plays: PLAY AUDIO, PAUSE/RESUME and no READ CD in qemu's trace, the positions the drive's, nothing of
    the track in the WAV. CD-ROM Drive with one that refuses: heard all the same; a save state loaded during a play goes on from its
    position; the disc taken out: the play ends with an error"""
    iso, lst = cdda_disc(d)
    with open(lst) as f: start = [int(l.split()[0]) for l in f]
    img = os.path.join(d, 'boot.hda')
    clone(boot_img(), img)

    def boot(name, drive, plays, lines):
        words = dict(CFG_AUTO)
        words[48] = AUTO_ALL & ~1                       # autocfg.h AUTO_CHIPSET
        words[14] = 0x40000                             # bootcfg.h CFG_CD32
        if drive: words[14] |= 0x100000; words[48] &= ~0x80000          # CFG_CDDRV, AUTO_CDAUDIO
        settings_block(img, words, CFG_VERSION)
        hdf = prep_hdf(args, d, [(os.path.join(OUT, 'cdtest'), 'c/cdtest')] + [(os.path.join(OUT, 'akitest'), 'c/' + n) for n in ('akitest', 'WHDLoad')], lines)
        sh(PY + [os.path.join(BOOT, 'amiga', 'install.py'), hdf])
        sh(PY + [os.path.join(BOOT, 'cd32', 'install.py'), hdf])
        cd = cdrom(3, iso)
        cd[1] += ',audio-tracks=' + lst + (',audio-play=on' if plays else '')
        wav, trace = os.path.join(d, name + '.wav'), os.path.join(d, name + '.trace')
        for f in (wav, trace):
            if os.path.exists(f): os.remove(f)
        # guest time by instructions: no gaps in the WAV on a busy host
        q = Q.Qemu(name, d, scsi(0, img, snapshot=False) + scsi(1, hdf) + cd + ['-trace', 'scsi_req_parsed', '-D', trace]
                   + (['-icount', SPEED_ICOUNT] if SPEED_ICOUNT else []), audio_wav=wav)
        return q, wav, trace

    def line(q, rx, secs=300, at=0):
        m = q.wait_log(rx, secs, start=at)
        check(m, 'Not reached: %s (%s)' % (rx[:60], ' / '.join(re.findall(r'\[(?:cdtest|akitest)\][^\n]*', q.log())[-3:]) or 'no line'))
        return m

    def cd_places(log):
        return {m[0]: (int(m[1], 16) - start[0], int(m[2], 16), int(m[3], 16), int(m[4], 16)) for m in
                re.findall(r'\[cdtest\] ([a-z3 ]+) err 00 at (\w{8}) rel (\w{8}) track (\w\w) status (\w{4})', log)}

    def ak_places(log):
        """[(what, sector of track 2, track)] of akitest's position replies"""
        out = []
        for what, v in re.findall(r'\[akitest\] off play: (tone|paused|still paused|at)((?: \w{8}){4}) ok', log):
            b = bytes.fromhex(v.replace(' ', ''))
            n = [(c >> 4) * 10 + (c & 15) for c in b]
            out.append((what, (n[10] * 60 + n[11]) * 75 + n[12] - 150 - start[0], n[4]))
        return out

    def track(heard, what, secs, tone_at):
        """a play of track 2 in the WAV: its steps, their length, the place at Paula's onset"""
        steps = [(t, k) for t, k, a, _, _, _ in heard if k is not None]
        check(steps, 'Not heard: %s' % what)
        got = sorted({k for _, k in steps})
        n = [sum(1 for _, k in steps if k == g) / 50 for g in got]
        check(got == list(range(secs)) and all(abs(v - 1) <= 0.05 for v in n) and [k for _, k in steps] == sorted(k for _, k in steps),
              'Not as recorded: the steps of %s %s, seconds of each %s' % (what, got, n))
        on = next((t for t, _, _, _, p, _ in heard if p > 3000 and t > steps[0][0]), None)
        check(on is not None, "Not heard: Paula's tone beside %s" % what)
        k = next(k for t, k in steps if t >= on)
        at = 75 * (k + on - min(t for t, j in steps if j == k))
        check(abs(at - tone_at) <= 3, 'Not the position told: %s at sector %.1f, told %d' % (what, at, tone_at))
        return steps, on, at

    res = []
    q, wav, trace = boot('mixed', False, False, ['cdtest PLAY', 'akitest PLAY'])
    with q:
        line(q, r'\[akitest\] os end 00000000', 400)
        time.sleep(1)
        no_bad(q)
        log = q.log()
    p, a = cd_places(log), ak_places(log)
    check(re.findall(r'play ended err (\w\w)', log) == ['00', 'fe'], 'Not as expected: how the plays ended, %s' % re.findall(r'play ended err (\w\w)', log))
    check(all(p[n][0] == p[n][1] and p[n][2] == 2 for n in ('tone', 'paused', 'louder')) and p['track 3'][2] == 3, 'Not the place in the track: %s' % p)
    check(p['paused'][0] == p['still paused'][0] and p['paused'][3] != p['tone'][3], 'Not held: the position in a pause, %s' % p)
    check('[cdtest] CD_ATTENUATE err 00' in log and '[cdtest] CD_ATTENUATE at 7fff' in log, 'Not set: CD_ATTENUATE')
    rate, x, heard = cdda_heard(wav)
    # cd.device's play and Akiko's: track 3 lies between them
    mid = [t for t, _, _, b, _, _ in heard if b > 3000]
    check(mid and 0.9 <= len(mid) / 50 <= 1.5, 'Not as long as played: track 3, %.2f s' % (len(mid) / 50))
    one, two = [h for h in heard if h[0] < mid[0]], [h for h in heard if h[0] > mid[-1]]
    ak = dict((w, v) for w, v, _ in a)
    for what, h, secs, told, paused in (('the track by cd.device', one, 9, p['tone'][0], p['paused'][0]), ('the track by Akiko', two, 8, ak['tone'], ak['paused'])):
        steps, on, at = track(h, what, secs, told)
        first = min(t for t, k in steps if k == 0)
        f = cdda_pitch(rate, x, CDDA_STAIR[0], first + 0.3)
        check(abs(f - CDDA_STAIR[0]) <= 1, 'Not at its pitch: %s, %.2f Hz' % (what, f))
        alone = statistics.median(v for t, k, v, _, _, _ in h if k == 0)
        both = statistics.median(v for _, _, _, _, v, _ in h if v > 3000)
        # 3000 Hz: 0.95 of 1000 Hz by the average of two samples and the hold of one at 22254.5 Hz, less what the nearest sample costs
        right = statistics.median(v for _, k, _, _, _, v in h if k == 0) / alone
        check(0.85 <= right <= 1, 'Not on the right: %s, %.2f of the left' % (what, right))
        check(abs(alone / both - 16000 / 16256) <= 0.05, "Not as loud as Paula's voice: %s %.0f, Paula %.0f" % (what, alone, both))
        gap = max(b - c for (c, _), (b, _) in zip(steps, steps[1:]))
        # the sound chip, off 0.2 s into the pause, starts again without the 25 ms its FIFO held; measured 0.88 to 0.94, 1.00 with it kept on
        check(0.85 <= gap <= 1.15, 'Not silent for the pause: %s, %.2f s' % (what, gap))
        res.append('%s %.2f Hz, sector %.1f told %d, level %.3f of a Paula voice' % (what, f, at, told, alone / both))
    full = statistics.median(a for _, k, a, _, _, _ in one if k == 0)
    # a window with a step's edge or the pause's in it holds less of its tone: only those between two of the same step
    v = [round(b[2] / full, 2) for a, b, c in zip(one, one[1:], one[2:]) if b[1] is not None and a[1] == b[1] == c[1]]
    low = [i for i, r in enumerate(v) if abs(r - 0.5) <= 0.03]
    check(0.9 <= len(low) / 50 <= 1.3 and all(r >= 0.95 for r in v[low[-1] + 60:-2]) and all(b >= c - 0.03 for c, b in zip(v[low[-1]:-2], v[low[-1] + 1:-1])),
          'Not as set by CD_ATTENUATE: half the level for %.2f s, then %s' % (len(low) / 50, v[low[-1]:low[-1] + 60:6] if low else v[::25]))
    check(ak['paused'] == ak['still paused'], 'Not held: Akiko %s' % ak)

    q, wav, trace = boot('drive', True, True, ['cdtest PLAY', 'akitest PLAY'])
    with q:
        line(q, r'\[akitest\] os end 00000000', 400)
        time.sleep(1)
        no_bad(q)
        log = q.log()
    with open(trace) as f: ops = [int(x) for x in re.findall(r'scsi_req_parsed target 3 lun 0 tag \d+ command (\d+)', f.read())]
    p, a = cd_places(log), dict((w, v) for w, v, _ in ak_places(log))
    check({0x47, 0x4B} <= set(ops) and 0xA5 in ops and 0xBE not in ops, 'Not the drive asked: commands %s' % sorted(set(ops)))
    check(re.findall(r'play ended err (\w\w)', log) == ['00', 'fe'], 'Not as expected: how the drive\'s plays ended, %s' % re.findall(r'play ended err (\w\w)', log))
    for what, w in (('cd.device', {k: v[0] for k, v in p.items()}), ('Akiko', a)):
        check(abs(w['tone'] - 113) <= 12 and abs(w['paused'] - 188) <= 15 and w['paused'] == w['still paused'], 'Not the drive\'s position: %s %s' % (what, w))
    check(not [h for h in cdda_heard(wav)[2] if h[1] is not None], 'Heard in the Mac\'s sound: a track the drive plays')
    res.append('the drive\'s own play by PLAY AUDIO, silent here')

    q, wav, trace = boot('other', True, False, ['WHDLoad PLAY', 'cdtest END'])
    with q:
        line(q, r'\[akitest\] off play: at')
        q.sendkey('ctrl-meta_l-s')
        check(q.wait_log(r'\[sav\] saved 1: ', 60), 'Not saved: the save key during a play')
        at = len(q.log())
        for _ in range(3): at = line(q, r'\[akitest\] off play: at[^\n]*\n', 60, at).end()
        q.sendkey('ctrl-meta_l-l')
        m = q.wait_log(r'\[sav\] loaded 1: ', 60)
        check(m, 'Not loaded: the load key during a play')
        line(q, r'\[akitest\] off play: ended 00000001 ok', 60, m.end())
        line(q, r'\[cdtest\] playing')
        at = len(q.log())
        time.sleep(1)
        q.mon.cmd('eject -f cd3')
        e = line(q, r'\[cdtest\] play ended err (\w\w)', 60, at)
        time.sleep(1)
        no_bad(q)
        log = q.log()
    check(e.group(1) not in ('00', 'fe'), 'Not an error: a play whose disc is taken out ended with %s' % e.group(1))
    cut = log.index('[sav] loaded 1')
    old, new = [v for w, v, _ in ak_places(log[:cut])], [v for w, v, _ in ak_places(log[cut:])]
    check(new and new[0] < old[-1] and new == sorted(new), 'Not from the state\'s position: %s after %s' % (new, old[-3:]))
    seq = [k for _, k, _, _, _, _ in cdda_heard(wav)[2] if k is not None]
    back = [i for i in range(1, len(seq)) if seq[i] < seq[i - 1]]
    check(back and seq[back[0] - 1] - seq[back[0]] >= 1 and 7 in seq, 'Not heard: the track after the state was loaded, steps %s' % seq[::25])
    res.append('heard with a drive that refuses, from the state\'s sector %d after %d; the disc out: error %s' % (new[0], old[-1], e.group(1)))
    os.remove(img)
    return '; '.join(res)


def cdrom(i, path):
    return ['-device', 'scsi-cd,scsi-id=%d,drive=cd%d' % (i, i), '-drive',
            'if=none,id=cd%d,file=%s,media=cdrom,readonly=on' % (i, path)]


def blank(d, mb, fill=0):
    """an empty disk of mb MB; fill: its first MB hold $A5, so that a block not written shows"""
    p = os.path.join(d, 'target.hda')
    with open(p, 'wb') as f:
        f.write(b'\xa5' * (fill << 20))
        f.truncate(mb << 20)
    return p


def mac_part_same(tgt):
    """the installed disk's Mac part from block 64 (after the maps, which are the disk's own) block for block as
    mkimage.build_image makes it from the parts of this build (its HFS volume with the disk's date, drCrDate at +2 of
    block 2: the CD was made a moment before); returns the blocks compared"""
    sys.path.insert(0, BOOT)
    import hfswrite, mkcd
    with open(tgt, 'rb') as f:
        f.seek((mkcd.MK.HFS_START + 2) * 512 + 2); date = struct.unpack('>I', f.read(4))[0]
    now, hfswrite.mac_now = hfswrite.mac_now, lambda: date
    try: img, lay = mkcd.mac_part(OUT, mkcd.boot_parts(OUT, os.path.join(BOOT, 'cart', 'ks.rom')))
    finally: hfswrite.mac_now = now
    with open(tgt, 'rb') as f: got = f.read(len(img))
    bad = [b for b in range(64, lay['total']) if got[b * 512:(b + 1) * 512] != img[b * 512:(b + 1) * 512]]
    check(not bad, 'Not as mkimage.py makes it: %d blocks of the Mac part, the first block %d' % (len(bad), bad[0] if bad else 0))
    return lay['total'] - 64


def text_at(img, text):
    """(x, y) of the first place where text stands in black in Kickstart's topaz 8 (fontgen.py glyphs) on a screen,
    or None"""
    sys.path.insert(0, BOOT)
    import fontgen
    font = fontgen.glyphs(open(os.path.join(BOOT, 'cart', 'ks.rom'), 'rb').read())
    w, h, px = img
    want = [b''.join(b'\1' if font[ord(c) - 0x20][r] & (0x80 >> b) else b'\0' for c in text for b in range(8)) for r in range(8)]
    rows = [bytes(px[i:i + 3] == b'\0\0\0' for i in range(y * w * 3, (y + 1) * w * 3, 3)) for y in range(h)]
    for y in range(h - 7):
        x = rows[y].find(want[0])
        while x >= 0:
            if all(rows[y + r][x:x + len(want[0])] == want[r] for r in range(1, 8)): return x, y
            x = rows[y].find(want[0], x + 1)
    return None


def text_on(img, text):
    """text_at, also on a chip set screen of 200 or 256 lines, each of which stands twice on the Mac's display"""
    w, h, px = img
    for o in (0, 1):
        rows = [px[y * w * 3:(y + 1) * w * 3] for y in range(o, h, 2)]
        at = text_at((w, len(rows), b''.join(rows)), text)
        if at: return at[0], 2 * at[1] + o
    return text_at(img, text)


def wait_text(q, d, text, timeout, find=text_at):
    """where text_at (find: text_on for a chip set screen) finds text on the screen within timeout s; a failure without it"""
    end = time.time() + timeout
    while True:
        at = find(q.screendump(os.path.join(d, 'text.ppm')), text)
        if at: return at
        check(time.time() < end and q.alive(), 'Not on the screen: "%s"' % text)
        time.sleep(1)


# ---- the extras of the install CD (extras.py, amiga/extras.c)
# the six disks of Workbench 3.1, rev 40.42, that a volume without any addition is made from (stockwb31.py), and the
# pre-install image tools/wb31_hdf_prep.py takes the Trashcan from (docs/tests.md "Test volume"): not in the repository, WB31_PRE names it
WB31_ADFS = os.environ.get('WB31_ADFS', '/Volumes/osport/resources/os/install/amigaos/Workbench-3.1')
WB31_PRE = os.environ.get('WB31_PRE')
EX_KEYS = ('Graphics', 'Monitor', 'Tools', 'HWProbe', 'MacDisks', 'DiskImages', 'CD32', 'Ethernet', 'WiFi', 'AmiTCP', 'MIDI', 'Printer', 'WHDLoad', 'SharedFolder')
EX_MUST = ('Monitor', 'Tools', 'MacDisks')                       # the essential ones, and the recommended ones with them (extras.py GROUPS)
EX_RECOMMENDED = EX_MUST + ('Graphics', 'HWProbe', 'DiskImages', 'WHDLoad', 'Ethernet', 'AmiTCP')
EX_HOST = {'Graphics': 'p96/install.py', 'Monitor': 'monitor/install.py', 'Tools': 'amiga/install.py', 'HWProbe': 'bench/hwprobe/install.py',
           'MacDisks': 'cdfs/install.py', 'DiskImages': 'diskimage/install.py', 'CD32': 'cd32/install.py',
           'MIDI': 'amiga/midi_install.py', 'Printer': 'amiga/printer_prefs.py', 'WHDLoad': 'amiga/whdload.py',
           'SharedFolder': 'toolboxfs/install.py'}    # the connections and AmiTCP: ex_host
EX_DRIVERS = {'Ethernet': 'macether.device', 'WiFi': 'daynaport.device'}
# what an extra takes from the system and carries a copy of
EX_SPARE = ('System/NoFastMem.info', 'Devs/DOSDrivers/PIPE.info', 'Storage/Monitors/Multiscan.info', 'Devs/Monitors/NTSC.info', 'Storage/Printers/ImagewriterII',
            'Storage/Printers.info')
EX_TOOL = """import hashlib, json, os, sys
sys.path.insert(0, %r)
import amivol
what, img = sys.argv[1:3]
with amivol.Volume(img) as v:
    if what == 'list':                              # every file (SHA-256, protection bits) and drawer
        out, drawers = {}, set()
        for p in v.files():
            out[p.lower()] = [hashlib.sha256(v.read(p)).hexdigest(), v.protection(p)]
        def walk(d, p):
            for e in d.get_entries():
                if e.is_dir(): drawers.add((p + e.name.get_unicode_name()).lower()); walk(e, p + e.name.get_unicode_name() + '/')
        walk(v.vol.get_root_dir(), '')
        json.dump({'files': out, 'drawers': sorted(drawers)}, sys.stdout)
    else:                                           # changes: [path, contents or None, protection bits]
        for p, data, bits in json.load(sys.stdin):
            if data is None: v.delete(p); continue
            parts = p.split('/')[:-1]
            for i in range(len(parts)): v.makedir('/'.join(parts[:i + 1]))
            v.delete(p); v.write(p, data.encode('latin-1'))
            if bits: v.protect(p, bits)
""" % BOOT


def ex_list(img):
    r = subprocess.run([VENV_PY, '-I', '-c', EX_TOOL, 'list', img], stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    check(not r.returncode, 'Not listed: %s (%s)' % (img, r.stderr[-200:]))
    return json.loads(r.stdout)


def ex_change(img, changes):
    r = subprocess.run([VENV_PY, '-I', '-c', EX_TOOL, 'change', img], input=json.dumps(changes), stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    check(not r.returncode, 'Not changed: %s (%s)' % (img, r.stdout[-200:]))


def latin(path):
    with open(path, 'rb') as f: return f.read().decode('latin-1')


def ex_whdload(d):
    """the changes (ex_change) that put WHDLoad and a game's icon that starts it on a volume"""
    t = os.path.join(d, 'x')
    os.makedirs(t, exist_ok=True)
    sh(['lha', 'xqw=' + t, WHDLOAD_LHA, 'WHDLoad/C/WHDLoad'])
    sh(['lha', 'xqw=' + t, os.path.join(WHDOWNLOAD, 'Z/Zool2_v1.0_1111.lha')])
    return [['C/WHDLoad', latin(os.path.join(t, 'WHDLoad', 'C', 'WHDLoad')), 0], ['Games/Zool2.info', latin(os.path.join(t, 'Zool2', 'Zool2.info')), 0]]


def ex_host(img, keys):
    """the host's install scripts of those extras, in turn; the connections and AmiTCP each on its own: net/install.py
    install_driver, install_amitcp"""
    for k in keys:
        if k in EX_HOST: sh([VENV_PY, '-I', os.path.join(BOOT, *EX_HOST[k].split('/')), img]); continue
        call = 'install_amitcp(v)' if k == 'AmiTCP' else 'install_driver(v, driver=%r)' % EX_DRIVERS[k]
        sh([VENV_PY, '-I', '-c', 'import sys; sys.path[:0] = [%r, %r]\nimport amivol, install\nwith amivol.Volume(sys.argv[1]) as v: install.%s'
            % (BOOT, os.path.join(BOOT, 'net'), call), img])


def mac_writes(img):
    """the mount entries of the Mac volumes with the option WRITE, as the installer sets them on the Workbench partitions installed with a
    Mac volume"""
    sh([VENV_PY, '-I', os.path.join(BOOT, 'cdfs', 'install.py'), img, '--write'])


def ex_differ(what, got, want):
    """the volume an InstallExtras run left against the one wanted: the same files, contents and protection bits (the
    archive bit, 16, aside), and drawers"""
    a, b = got['files'], want['files']
    bad = ['%s missing' % p for p in sorted(set(b) - set(a))] + ['%s besides' % p for p in sorted(set(a) - set(b))]
    bad += ['%s: other %s' % (p, 'contents' if a[p][0] != b[p][0] else 'bits %d, %d' % (a[p][1], b[p][1]))
            for p in sorted(set(a) & set(b)) if a[p][0] != b[p][0] or (a[p][1] ^ b[p][1]) & ~16]
    bad += ['drawer %s' % p for p in sorted(set(got['drawers']) ^ set(want['drawers']))]
    check(not bad, 'Not as wanted: %s: %d differences (%s)' % (what, len(bad), '; '.join(bad[:6])))
    return len(b)


def ex_clean(d):
    """a Workbench 3.1 without any addition of the port, made from its six disks (stockwb31.py), on
    a volume of 16 MB: the test volume of the suite has Picasso96 and more on it already"""
    check(WB31_PRE, 'Not given: the pre-install image. Set WB31_PRE to it (a .hdf.gz; docs/tests.md "Test suite")')
    pre = os.path.abspath(WB31_PRE)
    check(os.path.isfile(pre), 'Not found: the pre-install image %s (WB31_PRE)' % pre)
    adfs, work = os.path.join(d, 'adfs'), os.path.join(d, 'wb31')
    os.makedirs(adfs, exist_ok=True); os.makedirs(work, exist_ok=True)
    for n in ('Install', 'Workbench', 'Extras', 'Storage', 'Locale', 'Fonts'):
        f = [f for f in os.listdir(WB31_ADFS) if 'rev 40.42' in f and f.endswith('(%s)[!].adf' % n)] if os.path.isdir(WB31_ADFS) else []
        check(len(f) == 1, 'Not found: the disk %s of Workbench 3.1 rev 40.42 in %s (WB31_ADFS)' % (n, WB31_ADFS))
        clone(os.path.join(WB31_ADFS, f[0]), os.path.join(adfs, 'amiga-wb31_%s.adf' % n.lower()))
    sh([VENV_PY, '-I', '-c', 'import sys; sys.path.insert(0, %r); import stockwb31; stockwb31.make(%r, %r, %r, size="16Mi")'
        % (BOOT, adfs, work, pre)])
    return os.path.join(work, 'wb31.hdf')


def cd_clean(d):
    """ex_clean's system with a file .backdrop, as ClassicWB has one: on the CD it has another name (mkcd.py hide_backdrop),
    on the disk its own again (amiga/installer.c put_backdrop). Protection bits 2 (not executable): Workbench 3.1 gives them
    to the .backdrop of every volume that it finds"""
    clean = ex_clean(d)
    ex_change(clean, [['.backdrop', ':System/NoFastMem\n', 2]])
    return clean


SECOND = 'Second system started'


def cd_second(d, clean):
    """the second system of a CD: the same Workbench 3.1 with another volume name, which says on the modem port that it is the one that started"""
    second = os.path.join(d, 'other.hdf')
    clone(clean, second)
    ex_change(second, [['S/User-Startup', 'Echo >SER: "%s"\n' % SECOND, 0]])
    sh([XDF, second, 'relabel', 'Workbench3.9'])
    return second


def cd_refused(d, clean):
    """mkcd.py without a volume image, and with one alone that lacks a file of the installer's own system: refused, the file named"""
    os.makedirs(d, exist_ok=True)
    hdf, cd = os.path.join(d, 'lacking.hdf'), os.path.join(d, 'refused.iso')
    clone(clean, hdf)
    sh([XDF, hdf, 'delete', 'C/IPrefs'])
    for given, want in (([], 'Not given: a volume image for the CD (--hdf)'), (['--hdf', hdf], 'Not found: a Workbench for the installer (missing on each volume image given: %s: C/IPrefs)' % hdf)):
        r = subprocess.run([VENV_PY, '-I', os.path.join(BOOT, 'mkcd.py'), '--build', OUT, '--out', cd] + given, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        check(r.returncode == 1 and r.stdout.strip().split('\n')[-1] == want and not os.path.exists(cd), 'Not refused as "%s" (exit %d, %s)' % (want, r.returncode, r.stdout.strip()[-300:]))
    os.remove(hdf)


def ex_disk(path, vols):
    """a disk with a partition map and the volume images as its AOS31_FFS partitions; their (first byte, bytes)"""
    sys.path.insert(0, BOOT)
    import mkimage as MK
    at, ent, where = 2048, [], []
    for v in vols:
        n = os.path.getsize(v) // 512
        ent.append(MK.pm_entry(at, n, b'Extras', b'AOS31_FFS', 0x33, len(vols) + 1)); where.append((at * 512, n * 512)); at += n
    with open(path, 'wb') as f:
        f.truncate(at * 512)
        f.write(MK.ddm(at))
        f.seek(512); f.write(MK.pm_entry(1, 63, b'Apple', b'Apple_partition_map', 0x37, len(vols) + 1))
        for k, e in enumerate(ent): f.seek((k + 2) * 512); f.write(e)
        for v, (o, n) in zip(vols, where):
            with open(v, 'rb') as s: f.seek(o); shutil.copyfileobj(s, f, 1 << 22)
    return where


def ex_run(name, d, system, targets, disks=()):
    """the install system (a clean Workbench 3.1 with SYS:Install) in qemu with the targets as DH1: and on, up to nine:
    partitions of one disk, then those of disks (volume images, changed in place); targets: (volume image, [arguments of
    InstallExtras after TO]); returns per target [(return code, output)] and leaves the changed volume in its image"""
    os.makedirs(d, exist_ok=True)
    hdf = os.path.join(d, 'install.hdf')
    clone(system, hdf)
    script = ['FailAt 30', 'MakeDir SYS:out']
    n = 0
    for k, (_, runs) in enumerate(list(targets) + list(disks)):
        for a in runs:
            script += ['SYS:Install/InstallExtras >SYS:out/%d TO DH%d: %s' % (n, k + 1, a), 'Echo >SYS:out/%d.rc "$RC"' % n]
            n += 1
    ex_change(hdf, [['S/User-Startup', ''.join(l + '\n' for l in script + ['HWProbe ECHO extras done', 'Wait 3600']), 0]])   # no Workbench, which writes to the volumes
    part = os.path.join(d, 'targets.hda')
    where = ex_disk(part, [v for v, _ in targets]) if targets else []
    a = bench_args(hdf)[:4] + scsi(0, boot_img()) + scsi(1, hdf, snapshot=False)
    for i, p in enumerate(([part] if targets else []) + [v for v, _ in disks]): a += scsi(2 + i, p, snapshot=False)
    with Q.Qemu(name, d, a, bios=False, console='A') as q:
        done = q.wait_log(r'extras done', 900)
        if not done: q.screendump(os.path.join(d, 'screen.ppm'))
        check(done, 'Not ended: InstallExtras from S:User-Startup (no "extras done")')
        time.sleep(5)                          # the FFS writes its buffers back
        no_bad(q)
    with open(part, 'rb') if targets else open(os.devnull, 'rb') as f:
        for (v, _), (o, size) in zip(targets, where):
            f.seek(o)
            with open(v, 'wb') as t: t.write(f.read(size))
    if targets: os.remove(part)
    sh([XDF, hdf, 'read', 'out', d])
    out, n = [], 0
    for _, runs in list(targets) + list(disks):
        res = []
        for _ in runs:
            with open(os.path.join(d, 'out', '%d.rc' % n)) as f: rc = int(f.read())
            with open(os.path.join(d, 'out', str(n)), encoding='latin-1') as f: res.append((rc, f.read()))
            n += 1
        out.append(res)
    os.remove(hdf)
    return out


def ex_installed(what, res, keys, first='Installed: '):
    """a run over those extras ended with 0 and one line each, all beginning with first (or one of them)"""
    rc, text = res
    lines = [l for l in text.split('\n') if l]
    check(rc == 0 and len(lines) == len(keys) and all(l.startswith(first) for l in lines),
          'Not "%s" for each: %s: return code %d (%s)' % (first if isinstance(first, str) else '" or "'.join(first), what, rc, ' | '.join(lines)[:400]))


def ex_desktop(name, d, hdf, timeout=300, args=None, up=r'SetSwitch on'):
    """the volume alone (args: qemu's, in place of bench_args(hdf)) to its desktop: "SetSwitch on" (up: another line of the console, for a volume
    without Picasso96, which writes that one), then a screen that stays as it is for 12 s, with no message of a
    Shell on it; no [alert]/[exc]"""
    with Q.Qemu(name, d, args or bench_args(hdf), bios=False, console='A') as q:
        ok = q.wait_log(up, timeout)
        shot = os.path.join(d, name + '.ppm')
        last, since, end = None, time.time(), time.time() + 180
        while ok and time.time() < end and q.alive():
            img = masked(q.screendump(shot))
            if last is None or Q.compare(img, last) > 0.001: last, since = img, time.time()
            elif time.time() - since >= 12: break
            time.sleep(1)
        if not ok: q.screendump(shot)
        check(ok, 'Not reached: Workbench of %s (no "%s")' % (name, up))
        no_bad(q)
        for t in ('object is in use', 'nknown command', 'ot found', 'failed'):      # a startup file's command, in a Shell window
            check(not text_on(q.screendump(shot), t), 'A message of the startup of %s on the screen: "%s" (%s)' % (name, t, shot))
        return Q.colours(last)


def ex_later(d, system, vol):
    """a volume on which InstallExtras put AmiTCP and no network driver, on a Mac with a network on its Ethernet port: startnet
    says that there is no connection and stops AmiTCP, not a frame is sent, the desktop comes without a message; then
    InstallExtras puts Ethernet on it, which adds the driver and changes nothing else, and at the next start the same AmiTCP
    has a lease and fetches a file"""
    import ethpeer
    os.makedirs(d, exist_ok=True)
    sh([XDF, vol, 'relabel', 'Later'])         # the test's name for it, AmiTCP, would stand in the way of the Assign AmiTCP:
    us = os.path.join(d, 'User-Startup')
    sh([XDF, vol, 'read', 'S/User-Startup', us])
    script = """FailAt 30
Lab wait
Wait 1
Search >NIL: T:startnet.log "startnet: done" QUIET
IF WARN
  Search >NIL: T:startnet.log "AmiTCP stopped" QUIET
  IF WARN
    Skip wait BACK
  EndIF
EndIF
Wait 3
Copy T:startnet.log SYS:later.log
Status >SYS:later.status FULL
IF EXISTS DEVS:Networks/macether.device
  AmiTCP:bin/httpget >SYS:later.get 10.0.2.2 /big.bin TO SYS:later.bin
EndIF
C:HWProbe ECHO later done
FailAt 10
"""
    ex_change(vol, [['S/User-Startup', latin(us) + script, 64], ['C/HWProbe', latin(os.path.join(OUT, 'hwp', 'HWProbe')), 0]])
    data = random.Random(5).randbytes(64 << 10)

    def start(tag):
        """the volume started: startnet's messages, the Shell processes after it, the frames the Amiga sent"""
        net = ethpeer.Net(data)
        try:
            ex_desktop('extras-' + tag, os.path.join(d, tag), vol,
                       args=['-kernel', os.path.join(OUT, 'vecs.elf'), '-g', '640x480x8'] + scsi(0, boot_img()) + scsi(1, vol, snapshot=False) + eth_nic(net.netdev()), up='later done')
        finally: net.close()
        check(text_on(Q.read_ppm(os.path.join(d, tag, 'extras-%s.ppm' % tag)), 'Later'), 'Not on the screen: the desktop of %s, with the icon of its volume' % tag)
        check(not net.error and not net.bad, 'Not whole: the network of %s (%r, %d of %d packets)' % (tag, net.error, net.bad, net.frames))
        for n in ('log', 'status'): sh([XDF, vol, 'read', 'later.' + n, os.path.join(d, tag, n)])
        return latin(os.path.join(d, tag, 'log')), latin(os.path.join(d, tag, 'status')), net.frames
    log, status, frames = start('alone')
    check('startnet: no connection, AmiTCP stopped' in log and 'startnet: done' not in log and not frames, 'Not "no connection": AmiTCP without a driver (%d packets, %s)' % (frames, log.strip()[-300:]))
    check('AmiTCP' not in status, 'Not ended: AmiTCP without a driver (%s)' % status.strip()[-300:])
    was = ex_list(vol)
    ex_installed('Ethernet, later', ex_run('extras-later', os.path.join(d, 'run'), system, [(vol, ['Ethernet'])])[0][0], ('Ethernet',))
    now = ex_list(vol)
    added = 'devs/networks/macether.device'
    check(added in now['files'] and dict(was['files'], **{added: now['files'][added]}) == now['files'], 'Not the driver alone: Ethernet put beside AmiTCP')
    log, _, frames = start('later')
    check('startnet: done, macether0' in log and 'lease 10.0.2.15/' in log, 'Not connected: AmiTCP with the driver added later (%s)' % log.strip()[-300:])
    got = os.path.join(d, 'later.bin')
    sh([XDF, vol, 'read', 'later.bin', got])
    with open(got, 'rb') as f: check(f.read() == data, 'Not the file over HTTP: AmiTCP with the driver added later')
    return 'AmiTCP without a driver: no connection, ended; with Ethernet added later a lease and 64 KB over HTTP equal (%d packets)' % frames


KICK_DUMPS = '/Volumes/osport/resources/dumps/amiga/kickstarts'
KICK_FILES = {'cd': 'Kick31/Kickstart v3.1 r40.068 (1993-12)(Commodore)(A1200)[!].rom', 'a500': 'Kick13/Kickstart v1.3 r34.005 (1987-12)(Commodore)(A500-A1000-A2000-CDTV)[!].rom',
              'unknown': 'Kick30/Kickstart v3.0 r39.115 (1992)(Commodore).rom'}
SKICK = os.environ.get('SKICK', '/Volumes/osport/resources/os/install/amigaos/AmigaOS-4.1-FE/Pegasos2InstallCD-53.54/_Dedump/lha_skick346')    # skick346.lha unpacked: the .RTB files
GUI_DRIVE, GUI_SIZES = 600, (130, 120, 150, 100)  # MB of the hard drive; of its Workbench partitions, Work and Mac: 73 MB of it unused
INSERT_DISK = bytes((68, 17, 68))                  # the ground of the insert-disk picture of Kickstart 3.1, as the Mac shows it (gui_bare, measured 2026-12-21)
KICK_GAME = ('SecretOfMonkeyIsland', 'S/SecretOfMonkeyIsland_v3.5_1625.lha')     # its Slave names kick34005.A500


def gui_mac_boot(vol, out):
    """the file Install/Mac Boot of an install system as the image it stands for (mkcd.py leave_out: 'MBRL' in block 63, version, blocks,
    runs, per run its first block and its blocks), its blocks 63 and the runs zero"""
    sh([XDF, vol, 'read', 'Install/Mac Boot', out])
    with open(out, 'rb') as f: data = f.read()
    t = struct.unpack('>4I', data[63 * 512:63 * 512 + 16])
    check(t[0] == 0x4D42524C, 'Not a Mac Boot: %s' % vol)
    img, at = bytearray(), 0
    for k in range(t[3]):
        first, n = struct.unpack_from('>2I', data, 63 * 512 + 16 + 8 * k)
        take = first * 512 - len(img)
        img += data[at:at + take] + bytes(n * 512)
        at += take
    img += data[at:]
    check(len(img) == t[2] * 512, 'Not whole: Mac Boot of %s' % vol)
    img[63 * 512:64 * 512] = bytes(512)
    with open(out, 'wb') as f: f.write(img)
    return out


def gui_same_cd(a, b, d):
    """two install CDs of the same files: equal but for the HFS dates (imgcmp.py) and, in their AmigaDOS partitions, the dates in the blocks:
    these are compared file by file (ex_list), Install/Mac Boot, which holds an HFS volume, by imgcmp.py too. The number of files"""
    import imgcmp
    check(os.path.getsize(a) == os.path.getsize(b), 'Not of one size: %s, %s' % (a, b))
    parts, n = [], 0
    for nth in range(16):
        try: parts.append(apm_partition(a, b'AOS31_FFS', nth))
        except Fail: break
    check(parts and parts == [apm_partition(b, b'AOS31_FFS', k) for k in range(len(parts))], 'Not the same partitions: the CD of the window and that of mkcd.py')
    with open(a, 'rb') as f, open(b, 'rb') as g:
        dates = {o + k for name, typ, start, count in imgcmp.partitions(f) if typ == 'Apple_HFS' for o, _ in imgcmp.hfs_dates(f, start, count, name) for k in range(4)}
        at, ffs = 0, [(s * 512, (s + c) * 512) for s, c in parts]
        f.seek(0)
        while True:
            x, y = f.read(512), g.read(512)
            if not x: break
            if x != y and not any(s <= at < e for s, e in ffs):
                odd = [at + i for i in range(512) if x[i] != y[i] and at + i not in dates]
                check(not odd, 'Not equal: the CDs of the window and of mkcd.py at byte %d' % (odd or [0])[0])
            at += 512
    for k in range(len(parts)):
        va, vb = [first_volume(p, os.path.join(d, 'cmp-%s.hdf' % t), nth=k) for p, t in ((a, 'a'), (b, 'b'))]
        la, lb = ex_list(va), ex_list(vb)
        if not k:
            ma, mb = [gui_mac_boot(v, os.path.join(d, 'macboot-%d.hda' % i)) for i, v in enumerate((va, vb))]
            r = subprocess.run(PY + [os.path.join(HERE, 'imgcmp.py'), ma, mb, '-q'], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
            check(r.returncode == 0, 'Not equal: Install/Mac Boot of the CDs of the window and of mkcd.py (%s)' % r.stdout.strip()[-300:])
            for p in (ma, mb): os.remove(p)
            for l in (la, lb): l['files']['install/mac boot'][0] = ''
        n += ex_differ('partition %d of the CD' % (k + 1), la, lb)
        for p in (va, vb): os.remove(p)
    return n


def gui_whdload(args, d, img):
    """the volume of a disk image with DEVS:Kickstarts, WHDLoad and a program whose Slave runs on kick34005.A500, on the bench: taken over ("VBR 0
    virtual") and a picture of its own; the same volume without the Kickstarts: not taken over,
    WHDLoad's requester names the file"""
    t = os.path.join(d, 'x')
    os.makedirs(t, exist_ok=True)
    hdf = first_volume(img, os.path.join(d, 'wb.hdf'))
    sh(['lha', 'xqw=' + t, WHDLOAD_LHA, 'WHDLoad/C/WHDLoad', 'WHDLoad/S/WHDLoad.prefs'])
    sh(['lha', 'xqw=' + t, os.path.join(WHDOWNLOAD, KICK_GAME[1])])
    whd, g = os.path.join(t, 'WHDLoad', 'C', 'WHDLoad'), KICK_GAME[0]
    check(PIN.sha256(whd) == [s for p, s, _ in PIN.VOLUME if p == 'C/WHDLoad'][0], 'Not the pinned WHDLoad: %s' % whd)
    slave = [n for n in os.listdir(os.path.join(t, g)) if n.lower().endswith('.slave')][0]
    us = os.path.join(d, 'User-Startup')
    with open(us, 'w') as f: f.write('cd SYS:Games/%s\nWHDLoad %s PRELOAD NoVBRMove SplashDelay=0\n' % (g, slave))
    sh([XDF, hdf, 'write', whd, 'c/WHDLoad', '+', 'write', os.path.join(t, 'WHDLoad', 'S', 'WHDLoad.prefs'), 's/WHDLoad.prefs', '+', 'makedir', 'Games', '+', 'write', os.path.join(t, g), 'Games/' + g])
    subprocess.run([XDF, hdf, 'delete', 's/User-Startup'], capture_output=True)      # none on the test volume
    sh([XDF, hdf, 'write', us, 's/User-Startup'])
    sh(PY + [os.path.join(BOOT, 'amiga', 'whdload.py'), hdf])
    n = 0
    for kicks in (True, False):
        if not kicks: sh([XDF, hdf, 'delete', 'Devs/Kickstarts', 'all'])
        rd = os.path.join(d, 'with' if kicks else 'without')
        os.makedirs(rd, exist_ok=True)
        with Q.Qemu('gui-whdload', rd, bench_args(hdf), bios=False, console='A') as q:
            if not kicks: wait_text(q, rd, 'devs:kickstarts/kick34005.a500', 240)          # WHDLoad's requester: object not found
            took = q.wait_log(r'\[vecs\] VBR 0 virtual', 240 if kicks else 5)
            if kicks:
                check(took, 'Not taken over: %s with its Kickstart in DEVS:Kickstarts' % g)
                end = time.time() + 120
                while time.time() < end and n <= 4: time.sleep(3); n = Q.colours(q.screendump(os.path.join(rd, 'game.ppm')))
                check(n > 4, 'Not its picture: %s on kick34005.A500 (%d colours)' % (g, n))
                no_bad(q)
            else:
                check(not took, 'Taken over without its Kickstart: %s (the check shows nothing)' % g)
    os.remove(hdf)
    return n


def gui_map(img):
    """the partition map of a disk image, and its first block"""
    with open(img, 'rb') as f: head = f.read(64 * 512)
    n = struct.unpack('>I', head[516:520])[0]
    return head[:512], [head[(k + 1) * 512:(k + 2) * 512] for k in range(n)]


def gui_host(args, d):
    """a hard drive of the installer, run from a CD with two systems, and one of mkdisk.py with the same choices: the same first block, the same map but for the volumes' titles, the same Mac part, in each
    partition the same files, an empty Work and an empty Mac volume; the host's then boots the second system, which was put first"""
    clean = cd_clean(d)
    second = cd_second(d, clean)
    sizes, few, names = (100, 80, 60, 40), ('Graphics', 'DiskImages'), []
    lists = '%s/RECOMMENDED' % ','.join('%d' % (EX_KEYS.index(k) + 1) for k in few)
    tgt, _, r = cd_shell(args, d, clean, ['DISK=0 SYSTEMS=1,2,0,M SIZES=%s EXTRAS=%s START=2' % (','.join(map(str, sizes)), lists)], second=second)
    check(r[0][0] == 0, 'Not installed: by the installer, return code %d (%s)' % (r[0][0], r[0][1][-300:].strip()))
    for n in range(2):                             # in their order on the drive: the second one is first, it is started from
        names.append(sh([XDF, first_volume(tgt, os.path.join(d, 'v.hdf'), nth=n), 'list']).split()[0])
        os.remove(os.path.join(d, 'v.hdf'))
    img = os.path.join(d, 'host.hda')
    said = sh([VENV_PY, '-I', os.path.join(BOOT, 'mkdisk.py'), '--build', OUT, '--to', img, '--replace', '--size', '512', '--volume', clean, '--volume', second, '--work', '--mac', '--names', '/'.join(names[::-1]) + '//',
               '--sizes', ','.join(map(str, sizes)), '--extras', '%s/RECOMMENDED' % ','.join(few), '--start', '2', '--ks', os.path.join(BOOT, 'cart', 'ks.rom'), '--p96', P96_DRAWER])
    with open(os.path.join(d, 'mkdisk.txt'), 'w') as f: f.write(said)
    (a, ma), (b, mb) = gui_map(tgt), gui_map(img)
    check(a == b and len(ma) == len(mb), 'Not the first block of the installer: the hard drive of mkdisk.py')
    # the installer's titles of the volumes in the map are the CD's, mkdisk.py's the names of the volumes: left out
    bare = lambda e: e[:16] + bytes(32) + e[48:] if e[48:80].rstrip(b'\0') == b'AOS31_FFS' else e
    for k, (x, y) in enumerate(zip(ma, mb)): check(bare(x) == bare(y), 'Not the map entry %d of the installer: %r, %r' % (k + 1, y[8:136], x[8:136]))
    mac_part_same(tgt); mac_part_same(img)
    files = 0
    for n in range(2):
        v = [first_volume(p, os.path.join(d, 'v%d.hdf' % i), nth=n) for i, p in enumerate((tgt, img))]
        files += ex_differ('partition %d of mkdisk.py' % (n + 1), ex_list(v[1]), ex_list(v[0]))
        got = sh([XDF, v[1], 'list']).split()[0]
        check(got == names[n], 'Not the name given: %s, %s' % (got, names[n]))
        for p in v: os.remove(p)
    for p in (tgt, img):
        work_empty('Work', p, os.path.join(d, 'v.hdf'), 2, 'Work')
        mac_volume(p, os.path.join(d, 'v.hfs'), 1, 'Mac', sizes[3])
    disk_boots('gui-host', os.path.join(d, 'boot'), img, says=SECOND)
    if not args.keep:
        for p in (tgt, img): os.remove(p)
    return files


def gui_bare(res, d):
    """the hard drives of the window without a volume image: the one without a partition and the one whose partition is not formatted show the Kickstart's insert-disk screen (its purple and the colours of the
    tick), and each boots from the Install disk's ADF at SCSI ID 1, which goes into DF0: at startup"""
    os.makedirs(d, exist_ok=True)
    adf = [f for f in os.listdir(WB31_ADFS) if 'rev 40.42' in f and f.endswith('(Install)[!].adf')]
    check(len(adf) == 1, 'Not found: the disk Install in %s' % WB31_ADFS)
    disk = os.path.join(d, 'install.adf')
    clone(os.path.join(WB31_ADFS, adf[0]), disk)
    for name, img, more in (('none', res['none'], []), ('unformatted', res['unformatted'], []), ('none-adf', res['none'], scsi(1, disk)), ('unformatted-adf', res['unformatted'], scsi(1, disk)),
                            ('work-adf', res['work'], scsi(1, disk))):
        sd = os.path.join(d, name)
        os.makedirs(sd, exist_ok=True)
        with Q.Qemu('gui-' + name, sd, scsi(0, img) + more) as q:
            end, at = time.time() + 300, None
            while not at and time.time() < end and q.alive():
                time.sleep(2)
                w, h, px = shot = q.screendump(os.path.join(sd, 'screen.ppm'))
                at = text_on(shot, 'Install3.1') if more else sum(px[k:k + 3] == INSERT_DISK for k in range(0, len(px), 3)) > w * h // 2 and Q.colours(shot) > 16
            check(at, 'Not on the screen: %s' % ('the icon of the Install disk, from %s' % name if more else 'the insert-disk picture of the Kickstart'))
            no_bad(q)


def t_gui(args, d):
    """the window of the image tools (aosmac/aos68kmac.py) driven by tests/guitest.py: its tabs, their marks and keys, all in view at its smallest size; a wrong file in each field holds Build (the Mac ROM and qemu:
    Start in QEMU) back, seven of them refused in the words of the tool's own command line; the list of volume images; a hard drive without a volume image built, with an empty partition, with one not
    formatted and with none; the sizes proposed, their limits, Fit Sizes, Use Entire Drive, names, partitions of each kind; the additions by partition (Compatibility); Kickstart
    files by version and machine, one that WHDLoad has no name for, one with its bytes swapped, a damaged one, an encrypted one without its rom.key not copied; the Preinstalled Hard Drive with four partitions and the
    Installer CD built, each equal to that of the command line (imgcmp.py; gui_same_cd), of the size shown (the CD within 3 MB); the hard drive's partitions of those
    sizes, Work and Mac empty; an existing file replaced only after the question; a build ended
    leaves the folder as it was; the windows Kickstart Export and Kickstart Editor, each gadget against the same change by romedit.py; .img, .gz, .zip and .xz of the disk image unpacked by gunzip, unzip and xz to the same bytes. On a Mac, with images attached: the same
    hard drive built on one of two alike, and Copy, each held back until its identifier is typed letter for letter, not written to when another one took its place;
    the filter of the drives offered, the copies between all kinds of source and destination and their failures: tests/drivetest.py. qemu started by the
    gadget; the paths and partitions there again in a second window. The Kickstart files with their .RTB files are in Devs/Kickstarts of the disk image byte for byte,
    WHDLoad runs a program from them (gui_whdload), and from a CD the installer puts them on a disk as an extra. The disk image boots to Workbench by
    the arguments of the qemu script, the CD to the installer. A hard drive of the host (mkdisk.py) and one of the installer from a CD with the same choices are equal but for
    dates and places (gui_host), and the host's boots its second system. The drives without a partition and with one not formatted show the Kickstart's insert-disk screen, and they and the one with an
    empty partition boot from an ADF at SCSI ID 1 (gui_bare)"""
    drives = os.path.realpath(tempfile.mkdtemp(prefix='aosmac-drives-', dir='/private/tmp'))            # the images that are attached
    try: return gui_all(args, d, drives)
    finally: shutil.rmtree(drives, True)


def gui_media(d):
    """[two floppy images, a CD image of raw sectors by its .cue, another CD image] for the tab Floppies and CD: empty bootable floppy disks, a CD of one file"""
    out, tree = [], os.path.join(d, 'mediatree')
    for n in ('One', 'Two'):
        out.append(os.path.join(d, n.lower() + '.adf'))
        amivol.floppy(out[-1], n)
    shutil.rmtree(tree, ignore_errors=True); os.makedirs(tree)
    with open(os.path.join(tree, 'ReadMe'), 'w') as f: f.write('a CD of test gui\n')
    iso, raw = os.path.join(d, 'media.iso'), os.path.join(d, 'media.bin')
    if os.path.exists(iso): os.remove(iso)
    sh(['hdiutil', 'makehybrid', '-quiet', '-iso', '-iso-volume-name', 'MEDIA', '-o', iso, tree])
    sync = b'\0' + b'\xff' * 10 + b'\0'
    with open(iso, 'rb') as f, open(raw, 'wb') as o:          # mode 1 sectors of 2352 bytes: sync, header, data; EDC and ECC left zero, which no reader here checks
        for n, data in enumerate(iter(lambda: f.read(2048), b'')):
            m, s_ = divmod(n + 150, 75 * 60)
            o.write(sync + bytes(int('%d' % x, 16) for x in (m, s_ // 75, s_ % 75)) + b'\1' + data + bytes(288))
    with open(os.path.join(d, 'media.cue'), 'w') as f: f.write('FILE "media.bin" BINARY\n  TRACK 01 MODE1/2352\n    INDEX 01 00:00:00\n')
    return out + [os.path.join(d, 'media.cue'), iso]


def gui_all(args, d, drives):
    media_files = gui_media(d)
    wb31, k = os.path.join(os.path.dirname(os.path.abspath(args.hdf)), 'wb31.hdf'), {n: os.path.join(KICK_DUMPS, p) for n, p in KICK_FILES.items()}
    check(os.path.exists(wb31), 'Not found: %s (the test volume without Picasso96, docs/tests.md "Test volume")' % wb31)
    rtb = os.path.join(SKICK, 'Kickstarts')
    for p in [*k.values(), rtb]: check(os.path.exists(p), 'Not found: %s' % p)
    # an encrypted Kickstart ("AMIROMTYPE1", then the ROM XORed with rom.key again and again), with a key of this test
    with open(k['a500'], 'rb') as f: rom = f.read()
    key = bytes((i * 7 + 13) & 255 for i in range(2069))
    crypted, keyfile = os.path.join(d, 'amiga-os-130.rom'), os.path.join(d, 'rom.key')
    with open(crypted, 'wb') as f: f.write(b'AMIROMTYPE1' + bytes(c ^ key[i % len(key)] for i, c in enumerate(rom)))
    with open(keyfile, 'wb') as f: f.write(key)
    kicks = [k['cd'], k['a500'], rtb]
    cut = os.path.join(d, 'cut.lha')               # an archive that ends inside a header
    if os.path.exists(cut): os.remove(cut)
    sh([LHA, '-a1q', cut, 'ReadMe'], cwd=os.path.join(d, 'mediatree'))
    os.truncate(cut, 24)
    empty = os.path.join(d, 'empty.hdf')
    sh([XDF, empty, 'create', 'size=4Mi', '+', 'format', 'Empty', 'ffs'])
    job = dict(kickstart=k['cd'], images=[[wb31, 'First of two'], [args.hdf, '']], empty=empty, p96=P96_DRAWER, mac_rom=Q.MAC_ROM, qemu=Q.QEMU, kicks=kicks, unknown=k['unknown'],
               crypted=crypted, key=keyfile, drive=GUI_DRIVE, sizes=GUI_SIZES, drives=drives, media=media_files, cut=cut)
    with open(os.path.join(d, 'job.json'), 'w') as f: json.dump(job, f)
    with BUILD_LOCK: sh(['make', '-s', '-C', BOOT, '-j8', 'RELEASE=1', 'cdparts'])
    r = subprocess.run([VENV_PY, '-I', os.path.join(HERE, 'guitest.py'), d, os.path.join(d, 'job.json')], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    with open(os.path.join(d, 'guitest.txt'), 'w') as f: f.write(r.stdout)
    check(r.returncode == 0, r.stdout.strip().split('\n')[-1] or 'Not ended: tests/guitest.py (exit %d)' % r.returncode)
    res = json.loads(r.stdout.strip().split('\n')[-1])
    # the command line's images
    ref, cd = os.path.join(d, 'ref'), os.path.join(d, 'ref.iso')
    os.makedirs(ref)
    tail = ['--ks', k['cd'], '--p96', P96_DRAWER, '--kickstarts'] + kicks
    sh([VENV_PY, '-I', os.path.join(BOOT, 'mkdisk.py'), '--to', ref, '--size', str(GUI_DRIVE)] + res['args'] + tail)
    sh([VENV_PY, '-I', os.path.join(BOOT, 'mkcd.py'), '--out', cd, '--replace'] + res['images'] + tail)
    hda = os.path.join(ref, 'HD00_512.hda')

    def same(x, what):
        r = subprocess.run(PY + [os.path.join(HERE, 'imgcmp.py'), hda, x, '-q'], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        check(r.returncode == 0, "Not equal to the command line's: %s (imgcmp: %s)" % (what, r.stdout.strip()[-300:]))
    same(res['drive'], 'the hard drive image of the window')
    if os.stat(res['drive']).st_blocks: check(os.stat(res['drive']).st_blocks * 512 < GUI_DRIVE << 19, 'Not holes: the unused blocks of the image (%d MB on the disk)' % (os.stat(res['drive']).st_blocks >> 11))
    for e, cmd in (('.img', None), ('.img.gz', ['gunzip', '-c']), ('.img.zip', ['unzip', '-p']), ('.img.xz', ['xz', '-dc'])):
        p, raw = res['formats'][e], os.path.join(d, 'unpacked.img')
        if cmd:
            with open(raw, 'wb') as f: check(subprocess.run(cmd + [p], stdout=f).returncode == 0, 'Not unpacked: %s' % p)
        same(raw if cmd else p, e)
        os.remove(p)
        if cmd: os.remove(raw)
    files = gui_same_cd(res['cd'], cd, d)
    os.remove(cd)
    # the partitions, and the Kickstart files on the Workbench one
    at = [apm_partition(res['drive'], b'AOS31_FFS', n) for n in range(3)] + [apm_partition(res['drive'], b'Apple_HFS', 1)]
    check([c // 2048 for _, c in at] == list(GUI_SIZES) and at[0][0] % 2048 == 0 and all(x[0] == sum(y) for x, y in zip(at[1:], at)), 'Not as given: the partitions of the hard drive image (%s)' % at)
    lists = [ex_list(first_volume(res['drive'], os.path.join(d, 'v.hdf')))]
    work_empty('Work of the hard drive image', res['drive'], os.path.join(d, 'v.hdf'), 2, 'Work')
    mac_volume(res['drive'], os.path.join(d, 'v.hfs'), 1, 'Mac', GUI_SIZES[3])
    if res.get('disk'):                            # the hard drive built on an attached one, and what Copy made of the image
        same(res['disk'], 'the attached hard drive that the window built on')
        with open(res['copies'][1], 'rb') as f: check(f.read(2) == b'\x1f\x8b', 'Not compressed: the image file from a hard drive')
        same(res['copies'][0], 'the hard drive that Copy wrote')
        with open(os.path.join(d, 'unpacked.img'), 'wb') as f: check(subprocess.run(['gunzip', '-c', res['copies'][1]], stdout=f).returncode == 0, 'Not unpacked: %s' % res['copies'][1])
        same(os.path.join(d, 'unpacked.img'), 'the image file that Copy read from the hard drive')
        for p in (os.path.join(d, 'unpacked.img'), res['disk'], *res['copies']): os.remove(p)
        r = subprocess.run([VENV_PY, '-I', os.path.join(HERE, 'drivetest.py'), drives], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        with open(os.path.join(d, 'drivetest.txt'), 'w') as f: f.write(r.stdout)
        check(r.returncode == 0, 'tests/drivetest.py: ' + r.stdout.strip()[-400:])
    on = {p[len('Devs/Kickstarts/'):]: v[0] for p, v in lists[0]['files'].items() if p.startswith('devs/kickstarts/')}
    want = {'kick40068.A1200': k['cd'], 'kick34005.A500': k['a500'], 'kick40068.A1200.RTB': rtb + '/kick40068.A1200.RTB', 'kick34005.A500.RTB': rtb + '/kick34005.A500.RTB'}
    check(on == {n.lower(): PIN.sha256(p) for n, p in want.items()}, 'Not the files given: Devs/Kickstarts of the disk image (%s)' % sorted(on))

    def disk():
        """by the arguments in the script, the disk image as a snapshot"""
        import shlex
        with open(res['script']) as f: words = shlex.split(f.read().strip().split('\n')[-1])
        at = [i for i, x in enumerate(words) if x == '-device' or x == '-drive']
        check(words[words.index('-bios') + 1] == Q.MAC_ROM and at and res['drive'] in ' '.join(words), 'Not the ROM and the image: %s' % res['script'])
        sd = os.path.join(d, 'disk'); os.makedirs(sd, exist_ok=True)
        with Q.Qemu('gui-disk', sd, [x + (',snapshot=on' if x.startswith('if=none') else '') for i in at for x in words[i:i + 2]]) as q:
            for text in ('Ram Disk', 'Work', 'First', 'Second'): wait_text(q, sd, text, 240)         # the icons of the partitions

    def disc():
        sd = os.path.join(d, 'disc'); os.makedirs(sd, exist_ok=True)
        with Q.Qemu('gui-cd', sd, scsi(0, blank(sd, 256)) + cdrom(3, res['cd'])) as q: wait_text(q, sd, 'Nothing is written before', 400)

    def extra():
        """the installer with the extra "Kickstart Files" alone beside the essential ones"""
        sd = os.path.join(d, 'extra')
        clean = cd_clean(sd)
        tgt, _, r = cd_shell(args, sd, clean, ['DISK=0 SYSTEMS=1 EXTRAS=%d' % (len(EX_KEYS) + 1)], more_cd=['--kickstarts'] + kicks)
        check(r[0][0] == 0 and 'Kickstart' in r[0][1], 'Not installed: the extra Kickstart Files (%d, %s)' % (r[0][0], r[0][1][-300:].strip()))
        got = ex_list(first_volume(tgt, os.path.join(sd, 'v.hdf')))['files']
        got = {p[len('Devs/Kickstarts/'):]: v[0] for p, v in got.items() if p.startswith('devs/kickstarts/')}
        check(got == on, 'Not the files given: Devs/Kickstarts after the installer (%s)' % sorted(got))
    _, _, _, n, host, _ = side_by_side([disk, disc, extra, lambda: gui_whdload(args, os.path.join(d, 'whd'), res['drive']), lambda: gui_host(args, os.path.join(d, 'host')), lambda: gui_bare(res, os.path.join(d, 'bare'))])
    if not args.keep:
        for kind in ('drive', 'cd'): shutil.rmtree(os.path.join(d, kind))
        shutil.rmtree(ref)
    return ("window: %d wrong files refused, hard drive of %d MB (partitions of %s MB) and installer CD equal to the command line's (%s MB shown and made; %d files on the CD), 4 further formats the same bytes, builds "
            "ended without a trace; the hard drive boots with both partitions; CD starts the installer; %d Kickstart files in Devs/Kickstarts, by the installer too; %s on kick34005.A500 (%d colours), not without it; "
            "installed on the host as by the installer (%d files), the second volume started; without a volume image: insert-disk screen, the Install disk boots; %s"
            % ((res['refused'], GUI_DRIVE, ', '.join(map(str, GUI_SIZES))) + (', '.join('%d/%d' % tuple(v) for v in res['size'].values()), files, len(on), KICK_GAME[0], n, host, 'attached hard drives written to and copied' if res.get('disk') else 'attached hard drives not tried (no Mac)')))


def t_extras(args, d):
    """the extras of the install CD, put on volumes by SYS:Install/InstallExtras on the Amiga. The targets are copies of a
    Workbench 3.1 made from its six disks without any addition of the port (ex_clean), not of the test volume, which
    has Picasso96 and parts of the port already. Each extra (Ethernet, Wi-Fi and AmiTCP alone too; Disk Image Files with the one it needs) on one: files, contents, protection
    bits and drawers equal to those that the host's install script of the extra leaves on such a copy. All of them on
    one: the same against all the scripts in turn; a second run changes nothing ("No change", the volume as before) and
    LIST says "installed" for each; on a volume without the files an extra takes from the system: the same from the
    copies it carries. On a volume with WHDLoad, an icon that starts it, a commented-out NoMMU and NoVBRMove in
    S:WHDLoad.prefs, an older network block in the middle of S:User-Startup and ClassicWB's IF around the Assign of ENV::
    as the host scripts do it. A volume with 200 KB free: Graphics is not installed and says why, return code 10, the
    volume as before; so AmiTCP, and an extra whose need is missing; an unknown extra: 20. A volume left by a run that ended in the
    middle of its changes: put back, then the extra installed. The volume with AmiTCP alone started, then Ethernet added (ex_later). The volume with all of them then boots to its desktop
    (screen). With --os39 and --advsp: all extras on a copy of that system too, against the host scripts, then the
    system booted from it to its desktop"""
    clean = ex_clean(d)
    sys_img = os.path.join(d, 'system.hdf')
    clone(clean, sys_img)
    sh([VENV_PY, '-I', os.path.join(BOOT, 'extras.py'), sys_img, '--template', clean])
    sh([XDF, sys_img, 'write', os.path.join(OUT, 'hwp', 'HWProbe'), 'C/HWProbe', '+', 'relabel', 'Install'])
    base, every = ex_list(clean), ' '.join(EX_KEYS)

    def volume(tag, changes=(), src=clean):
        """a target and the copy that the host scripts change, both with the changes"""
        v = os.path.join(d, tag + '.hdf')
        clone(src, v)
        if changes: ex_change(v, list(changes))
        h = os.path.join(d, tag + '-host.hdf')
        clone(v, h)
        sh([XDF, v, 'relabel', tag])          # AmigaDOS takes two volumes of one name and date for one
        return v, h
    singles = [('Graphics',), ('Monitor',), ('Tools',), ('HWProbe',), ('MacDisks',), ('MacDisks', 'DiskImages'), ('CD32',), ('Ethernet',), ('WiFi',), ('AmiTCP',),
               ('MIDI',), ('Printer',), ('WHDLoad',)]
    one = [(ks, volume('_'.join(ks))) for ks in singles]
    all_, all_h = volume('All')
    # Extras.new without its list: a run ended while it was being deleted; only the rest of it goes
    spare, _ = volume('Spare', [[p, None, 0] for p in EX_SPARE] + [['Extras.new/7o', 'old', 0]])
    # a system with WHDLoad, and startup files as other systems have them
    ss = os.path.join(d, 'Startup-Sequence')
    sh([XDF, clean, 'read', 'S/Startup-Sequence', ss])
    seq = latin(ss)
    put = 'C:Copy >NIL: ENVARC: RAM:ENV ALL NOREQ\n'
    assign = 'Assign >NIL: ENV: RAM:ENV\n'
    check(put in seq and assign in seq, 'Not found: the ENVARC: copy and the Assign of ENV: in S:Startup-Sequence')
    seq = seq.replace(put, '').replace(assign, 'IF EXISTS L:env-handler\n  Mount ENV:\nELSE\n  ' + put + '  ' + assign + 'EndIF\n')
    other, other_h = volume('Other', [
        ['S/WHDLoad.prefs', '; settings\n;NoMMU      ; leaves the MMU\nNoVBRMove\n;Expert\n', 0],
        ['S/Startup-Sequence', seq, 64],
        ['S/User-Startup', 'Echo first\n;BEGIN aosmac68k-net\nAssign AmiTCP: SYS:AmiTCP\nRun >NIL: Execute AmiTCP:bin/startnet\n;END aosmac68k-net\nEcho last\n', 64]] + ex_whdload(d))
    full, _ = volume('Full')
    free = int(re.search(r'free:\s+(\d+)', sh([XDF, full, 'info'])).group(1)) * 512
    ex_change(full, [['fill', 'x' * (free - 200 * 1024) , 0]])
    full_was = ex_list(full)
    # the state in which a run was ended: a drawer made, one file in its place, one old file taken out, one not begun
    cut, cut_h = volume('Cut')
    avail = os.path.join(d, 'Avail')
    sh([XDF, clean, 'read', 'C/Avail', avail])
    bits = base['files']['c/avail'][1]
    ex_change(cut, [['Extras.new/Files', 'DNewDrawer\nFS/User-Startup\nFC/Avail\nFNewDrawer/x\n', 0], ['NewDrawer/.keep', '', 0], ['NewDrawer/.keep', None, 0],
                    ['S/User-Startup', 'Echo new\n', 0], ['C/Avail', None, 0], ['Extras.new/3o', latin(avail), bits], ['Extras.new/3n', 'new', 0],
                    ['Extras.new/4n', 'new', 0], ['Extras.old/1o', 'old', 0]])
    systems = [(n, src) for n, src in (('OS 3.9', args.os39), ('ClassicWB ADVSP', args.advsp)) if src]
    extra = [(n, volume(re.sub(r'\W', '', n), src=src)) for n, src in systems]

    def hosts():
        for ks, (_, h) in one: ex_host(h, ks)
        ex_host(all_h, EX_KEYS); ex_host(other_h, EX_KEYS); ex_host(cut_h, ('HWProbe',))
        return None

    def sys_host(h):
        ex_host(h, EX_KEYS)
        return ex_list(h)
    jobs = [lambda: ex_run('extras-1', os.path.join(d, 'run1'), sys_img, [(v, [' '.join(ks)]) for ks, (v, _) in one[:9]]),
            lambda: ex_run('extras-2', os.path.join(d, 'run2'), sys_img, [(v, [' '.join(ks)]) for ks, (v, _) in one[9:]] + [
                (all_, [every, every, 'LIST']), (spare, [every]), (other, ['LIST', every, every]),
                (full, ['Graphics DiskImages AmiTCP', 'Nothing']), (cut, ['HWProbe'])]), hosts]
    if extra:
        jobs += [lambda: ex_run('extras-3', os.path.join(d, 'run3'), sys_img, [], [(v, ['LIST', every, every]) for _, (v, _) in extra])]
        jobs += [lambda h=h: sys_host(h) for _, (_, h) in extra]
    res = side_by_side(jobs)
    r1, r2 = res[0], res[1]
    for (ks, (v, h)), r in zip(one, r1 + r2):
        ex_installed(' + '.join(ks), r[0], ks)
        ex_differ(' + '.join(ks), ex_list(v), ex_list(h))
    r_all, r_spare, r_other, r_full, r_cut = r2[len(one) - 9:]
    want = ex_list(all_h)
    ex_installed('all extras', r_all[0], EX_KEYS)
    ex_installed('all extras, second run', r_all[1], EX_KEYS, 'No change: ')
    files = ex_differ('all extras', ex_list(all_), want)
    states = [l.split('\t')[:2] for l in r_all[2][1].split('\n') if l]
    check(r_all[2][0] == 0 and states == [[k, 'installed'] for k in EX_KEYS], 'Not "installed" for each: LIST after the run (%s)' % states)
    ex_installed('all extras from the copies they carry', r_spare[0], EX_KEYS)
    gone = {p.lower() for p in EX_SPARE}
    ex_differ('all extras from the copies they carry', ex_list(spare), dict(want, files={p: f for p, f in want['files'].items() if p not in gone}))
    states = dict(l.split('\t')[:2] for l in r_other[0][1].split('\n') if l)
    rows = {l.split('\t')[0]: l.split('\t') for l in r_other[0][1].split('\n') if l.count('\t') == 11}
    check(sorted(rows) == sorted(EX_KEYS), 'Not 12 fields for each extra: LIST (%s)' % r_other[0][1][-400:])
    needs = {k: f[5] for k, f in rows.items() if f[5]}
    check(needs == {'DiskImages': 'MacDisks'}, 'Not as in the files Extra: what LIST says the extras need (%s)' % needs)
    levels = {n: {k for k, f in rows.items() if f[8] == n} for n in ('essential', 'recommended')}
    check(levels == {'essential': set(EX_MUST), 'recommended': set(EX_RECOMMENDED) - set(EX_MUST)}, 'Not as in extras.py GROUPS: the levels in LIST (%s)' % levels)
    beside = {k: f[9] for k, f in rows.items() if f[9]}
    check(beside == {'AmiTCP': 'Ethernet,WiFi', 'Ethernet': 'AmiTCP', 'WiFi': 'AmiTCP'} and {k for k, f in rows.items() if f[10]} == set(beside)
          and 'No network driver' in rows['AmiTCP'][10] and 'No TCP/IP' in rows['Ethernet'][10] and 'AmiTCP:' in rows['AmiTCP'][11],
          'Not as in the files Extra: what LIST says has to be beside the connections and AmiTCP (%s)' % {k: rows[k][9:] for k in ('Ethernet', 'WiFi', 'AmiTCP')})
    check(states == dict({k: 'absent' for k in EX_KEYS}, AmiTCP='open'), 'Not absent but for AmiTCP: LIST of a partition with a TCP/IP stack (%s)' % states)
    ex_installed('all extras on a system with WHDLoad', r_other[1], EX_KEYS)
    ex_installed('all extras on a system with WHDLoad, second run', r_other[2], EX_KEYS, 'No change: ')
    ex_differ('all extras on a system with WHDLoad', ex_list(other), ex_list(other_h))
    rc, text = r_full[0]
    check(rc == 10 and re.search(r'^Not installed: Mac Graphics \(Picasso96\) \(.*full', text, re.M) and re.search(r'^Not installed: Disk Image Files \(CD-ROM and Mac Volumes is not', text, re.M)
          and re.search(r'^Not installed: Internet \(AmiTCP\) \(.*full', text, re.M),
          'Not refused as it should be on a full volume: return code %d (%s)' % (rc, text.strip()))
    check(r_full[1][0] == 20, 'Not 20: the return code for an unknown extra (%d, %s)' % (r_full[1][0], r_full[1][1].strip()))
    ex_differ('the full volume', ex_list(full), full_was)
    check(r_cut[0][0] == 0 and r_cut[0][1].startswith('Put back: ') and 'Installed: Hardware Check' in r_cut[0][1],
          'Not put back: the volume of an interrupted run (return code %d, %s)' % (r_cut[0][0], r_cut[0][1].strip()))
    ex_differ('the volume of an interrupted run', ex_list(cut), ex_list(cut_h))
    notes = []
    if extra:
        for (n, (v, _)), r, w in zip(extra, res[3], res[4:]):
            states = [l.split('\t')[:2] for l in r[0][1].split('\n') if l]
            ex_installed('all extras on ' + n, r[1], EX_KEYS, ('Installed: ', 'No change: '))     # the ADVSP image has some
            ex_installed('all extras on %s, second run' % n, r[2], EX_KEYS, 'No change: ')
            notes.append('%s: %d files as the host scripts leave them, not chosen there: %s' % (n, ex_differ('all extras on ' + n, ex_list(v), w),
                                                                                   ', '.join(k for k, s in states if s == 'open') or 'none'))
    tcp = next(v for ks, (v, _) in one if ks == ('AmiTCP',))
    later, *cols = side_by_side([lambda: ex_later(os.path.join(d, 'later'), sys_img, tcp), lambda: ex_desktop('extras', os.path.join(d, 'boot'), all_)] +
                        [lambda n=n, v=v: ex_desktop('extras-' + re.sub(r'\W', '', n), os.path.join(d, 'boot-' + re.sub(r'\W', '', n)), v) for n, (v, _) in extra])
    for v in [x for _, p in one + extra for x in p] + [all_, all_h, spare, other, other_h, full, cut, cut_h, sys_img]:
        if os.path.exists(v) and not args.keep: os.remove(v)
    return ('%d extras each and together as the host scripts install them (%d files), a second run without a change, from carried copies, with '
            'WHDLoad, on a full volume and after an interrupted run; %s; desktop in %d colours%s' % (len(EX_KEYS), files, later, cols[0],
            ''.join('; ' + n for n in notes) or '; OS 3.9 and ADVSP not run (no --os39, --advsp image)'))


def first_volume(tgt, out, back=False, nth=0):
    """the first AmigaDOS partition of an installed disk (nth: how many to pass over) as the volume image out; back: out
    written to it"""
    start, count = apm_partition(tgt, b'AOS31_FFS', nth)
    with open(tgt, 'r+b') as t, open(out, 'rb' if back else 'wb') as v:
        t.seek(start * 512)
        if back: shutil.copyfileobj(v, t, 1 << 22); return out
        left = count * 512
        while left: b = t.read(min(left, 1 << 22)); v.write(b); left -= len(b)
    return out


def cd_change(cd, old, new):
    """the bytes old, which stand in the CD image once, made new (as long)"""
    with open(cd, 'rb') as f: data = f.read()
    check(data.count(old) == 1 and len(old) == len(new), 'Not once on the CD: %r (%d times)' % (old, data.count(old)))
    with open(cd, 'r+b') as f: f.seek(data.index(old)); f.write(new)


# the extra Tools with an action that InstallExtras does not know: it cannot be installed
BAD_TOOLS = (b'EnvLine\t', b'EnvLinf\t')


def cd_shell(args, d, clean, runs, fill=0, damage=None, second=None, disks=(), toolbox=None, more_cd=()):
    """an install CD of the clean Workbench at SCSI ID 3 that runs Install with each of the argument lines runs, and an
    empty disk at ID 0; damage: cd_change's bytes; second: make_cd's; disks: (SCSI ID, image) of further ones; toolbox:
    (SCSI ID, folder) of the one that is a BlueSCSI's with its Toolbox on; more_cd: make_cd's more. Returns the disk, the system of the CD as a
    volume image and per run (return code, output)"""
    tail = ' >SER:\nEcho "Install return code $RC" >SER:\nSYS:Install/Install '
    cd = make_cd(args, d, tail.join(runs), system=clean, second=second, more=more_cd)
    if damage: cd_change(cd, *damage)
    tgt = blank(d, 512, fill=fill)
    more = [x for i, p in disks for x in scsi(i, p, snapshot=False)]
    if toolbox:
        os.makedirs(toolbox[1], exist_ok=True)
        more[more.index('scsi-hd,scsi-id=%d,drive=hd%d' % (toolbox[0], toolbox[0]))] += ',toolbox-dir=' + toolbox[1]
    with Q.Qemu('cdinstall', d, scsi(0, tgt, snapshot=False) + more + cdrom(3, cd)) as q:
        out, at = [], 0
        for a in runs:
            m = q.wait_log(r'Install return code (\d+)\s', 900, ch='A', start=at)
            check(m, 'Not ended: Install %s (no return code on the modem port)' % a)
            out.append((int(m.group(1)), q.log('A')[at:m.start()])); at = m.end()
        check(q.wait_log(r'\[scsi\] DH0: unit 3', 1), 'Not booted: the install system from the CD')
        time.sleep(5)                          # the FFS writes its buffers back
        no_bad(q)
    if not args.keep: os.remove(cd)
    return tgt, os.path.join(d, 'system.hdf'), out


def boot_from(q, d, row):
    """Early Startup Control, Boot Options...: the row-th device of Select Boot Device (DF0 is the first), Use, Boot"""
    ptr = os.path.join(d, 'pointer.ppm')

    def press(x, y, what):
        """a click, then the page that it opens"""
        old = q.screendump(ptr)
        check(q.click(x, y, ptr), 'Not clicked: %s' % what)
        end = time.time() + 15
        while time.time() < end and Q.compare(q.screendump(ptr), old) < 0.02: time.sleep(0.3)
    n = menu_button(q).end()
    check(q.wait_log(r'\[bootmenu\] menu module: \d+ bytes', 60, start=n), 'Not loaded: menu module')
    q.mouse_button(0); time.sleep(2)
    press(175, 118, 'Boot Options...')
    check(q.click(25, 85 + 17 * (row - 1), ptr), 'Not clicked: the boot device')
    press(110, 356, 'Use')
    check(q.click(165, 355, ptr), 'Not clicked: Boot')


def disk_boots(name, d, tgt, says=None):
    """the installed disk alone starts Workbench from its first partition; says: what that system writes to the modem port"""
    chip_block(tgt)                            # the installed disk's fresh settings block: --chip
    with Q.Qemu(name, d, scsi(0, tgt, snapshot=False)) as q:
        ok = q.wait_log(r'SetSwitch on', 240)
        if not ok: q.screendump(os.path.join(d, 'screen.ppm'))
        check(ok, 'Not reached: Workbench from the installed disk (no "SetSwitch on")')
        check(q.wait_log(r'\[scsi\] DH0: unit 0 ', 1), 'Not mounted: DH0 on the installed disk')
        check(not says or q.wait_log(says, 60, ch='A'), 'Not started: the system chosen to start (no "%s" on the modem port)' % says)
        no_bad(q)


def random_disk(p, mb):
    """a disk that the installer is to leave alone: its first 8 MB without order; returns their and the rest's SHA-256"""
    with open(p, 'wb') as f: f.write(os.urandom(8 << 20)); f.truncate(mb << 20)
    return file_sum(p)


def file_sum(p):
    h = hashlib.sha256()
    with open(p, 'rb') as f:
        for b in iter(lambda: f.read(1 << 22), b''): h.update(b)
    return h.hexdigest()


def work_empty(what, tgt, out, nth, name):
    """the nth AmigaDOS partition is an empty volume of that name"""
    vol = first_volume(tgt, out, nth=nth)
    l = ex_list(vol)
    check(not l['files'] and not l['drawers'], 'Not empty: %s (%s)' % (what, list(l['files'])[:4]))
    check(sh([XDF, vol, 'list']).split()[0] == name, 'Not "%s": the name of %s' % (name, what))
    os.remove(vol)

# ---- floppy and CD images as they are (media.py): a system's own installer drives an empty hard drive
MEDIA_CD = OS39_CD[:-4] + '.cue'          # the CD whose installer media_cd's clicks drive


OPENED = 20000                            # pixels of 640x480: the windows opened here change 32000 and more, a selected icon with its window's title fewer


def media_hands():
    """stock39.Run's mouse (the pointer found by its colour, a click and a still screen after it) on a qemu of these arguments; every screen kept in d/shots"""
    sys.path.insert(0, BOOT)
    import stock39

    class Hands(stock39.Run):
        def __init__(self, name, d, args):
            self.name, self.n, self.shots = name, 0, os.path.join(d, 'shots')
            os.makedirs(self.shots, exist_ok=True)
            self.q = Q.Qemu('media ' + name, os.path.join(d, 'run-' + name), args)

        def fail(self, what): raise Fail('%s, step %d: %s (the screens in %s)' % (self.name, self.n, what, self.shots))
        def dbl(self, x, y, secs=3, limit=120):
            """a double click that opens a window (OPENED pixels changed). On a busy host the second click can reach the Amiga after its double
            click time: the icon is then only selected, and the double click is repeated"""
            for _ in range(5):
                self.aim(x, y)
                before = self.shot()[2]
                self.click(x, y, 2, secs, limit, same=True)
                after = self.shot()[2]
                if len(after) != len(before) or sum(after[i:i + 3] != before[i:i + 3] for i in range(0, len(after), 3)) >= OPENED: return
            self.fail('no window opened by the double click at %d,%d' % (x, y))

        def dbl_log(self, x, y, pattern, what):
            """a double click, repeated as in dbl, until the pattern stands in the log"""
            n = len(self.q.log())
            for _ in range(3):
                self.click(x, y, 2, 0)
                if self.q.wait_log(pattern, 120, start=n): return
            self.fail(what)

        def starts(self): return len(re.findall(r'boot #\d+', self.q.log()))

        def started(self, starts=1, before=0, limit=500):
            """so many starts of the Mac after the first ones before (a system's ROM update starts it once more), then a still screen"""
            if not self.q.wait_log(r'(?s)(boot #\d+.*){%d}RAM summary' % (before + starts), limit): self.fail('no start')
            self.still(12, limit)
            if self.starts() != before + starts: self.fail('%d starts, not %d' % (self.starts() - before, starts))

        def text(self, text, limit=300):
            """until text stands on the screen in topaz"""
            end = time.time() + limit
            while not text_on(self.shot(), text):
                if time.time() > end: self.fail('Not on the screen: "%s"' % text)
                time.sleep(1)
    return Hands


def media_build(out, paths):
    """the hard drive and the files beside it, by aosmac.py build on make's parts (their console on the serial port; mkdisk.py --media's drive equals the
    window's in test gui); {'drive', 'floppy', 'cd'}"""
    said = sh([VENV_PY, '-I', os.path.join(os.path.dirname(BOOT), 'aosmac', 'aosmac.py'), 'build', '--kickstart', os.path.join(BOOT, 'cart', 'ks.rom'),
               '--parts', OUT, '--to', out, '--replace', '--replace-media', '--size', '600', '--media'] + paths)
    got = {'drive': os.path.join(out, 'HD00_512.hda')}
    for k, line in (('floppy', 'Floppy disk: '), ('cd', 'CD: ')):
        got[k] = next((l[len(line):].split(' (')[0].split('. On a')[0] for l in said.splitlines() if l.startswith(line)), None)
    check(os.path.isfile(got['drive']) and os.path.isfile(got['floppy']), 'Not made: the hard drive and its floppy disk (%s)' % said.strip()[-400:])
    return got, said


def media_installed(drive, d, files, hold={}):
    """the partition Workbench of the drive holds files (paths) that an installer put there, and those of hold with these bytes in them"""
    with amivol.Volume(first_volume(drive, os.path.join(d, 'wb.hdf')), read_only=True) as v:
        missing = [f for f in files if not v.exists(f)] + [f for f, b in hold.items() if not v.exists(f) or b not in v.read(f)]
    check(not missing, 'Not installed on the partition Workbench: %s' % ', '.join(missing))
    os.remove(os.path.join(d, 'wb.hdf'))


def media_floppies(args, d):
    """the six disks of Workbench 3.1 (WB31_ADFS) by aosmac.py build --media: the first in DF0: at the start, the others put in by a double click
    on the volume Floppies as Commodore's installer asks for each, Eject before its restart; the hard drive then starts alone"""
    adfs, disks = [], ('Install', 'Workbench', 'Extras', 'Storage', 'Locale', 'Fonts')
    for n in disks:
        f = [f for f in os.listdir(WB31_ADFS) if 'rev 40.42' in f and f.endswith('(%s)[!].adf' % n)] if os.path.isdir(WB31_ADFS) else []
        check(len(f) == 1, 'Not found: the disk %s of Workbench 3.1 rev 40.42 in %s (WB31_ADFS)' % (n, WB31_ADFS))
        adfs.append(os.path.join(WB31_ADFS, f[0]))
    out = os.path.join(d, 'wb31'); os.makedirs(out, exist_ok=True)
    got, said = media_build(out, adfs)
    check('Partition: Floppies' in said and 'Partition: Workbench' in said, 'Not made: the partitions Workbench and Floppies (%s)' % said[-300:])
    Hands = media_hands()
    sys.path.insert(0, BOOT)
    import media
    labels = ['%d %s' % (i + 1, media.look(a).title[:16]) for i, a in enumerate(adfs)] + [media.EJECT]

    def put(r, label):
        """a double click on the icon of the volume Floppies above that label, its window brought in front first when the label is hidden"""
        at = text_on(r.shot(), label)
        for _ in range(5):
            if at: break
            r.click(30, 134, 2, same=True)     # the volume Floppies again: its window comes to the front (repeated as in Hands.dbl)
            at = text_on(r.shot(), label)
        if not at: r.fail('Not on the screen: the icon "%s"' % label)
        r.dbl_log(at[0] + 4 * len(label), at[1] - 16, r'\[fd\] DF0: ' + ('ejected' if label == media.EJECT else 'inserted Floppies:' + re.escape(label)),
                  'not in DF0: "%s"' % label)
        r.still(3, 120)

    with Hands('floppies', d, scsi(0, got['drive'], False) + scsi(1, got['floppy'], False)) as r:
        r.started()
        r.dbl(30, 134)                         # Floppies
        r.dbl(46, 330)                         # the disk in DF0:
        r.dbl(94, 115)                         # its drawer Install
        r.dbl(360, 212, secs=6)                # English: the installer
        r.click(210, 370)                      # Proceed
        r.click(210, 344)                      # Install Release 3.1
        r.click(200, 344)                      # Novice User, Proceed With Install
        for _ in range(3): r.click(200, 344)   # languages, printers, keymaps
        end = time.time() + 1800
        while True:                            # each disk the installer asks for by its words, from the volume Floppies
            img = r.shot()
            if text_on(img, 'now complete'): break
            asked = [i for i, n in enumerate(disks) if text_on(img, '"Amiga %s"' % n)]
            if asked:
                put(r, labels[asked[0]])
                r.click(622, 105, same=True)   # the depth gadget of the window Floppies: the installer's in front again
                if text_on(r.shot(), '"Amiga %s"' % disks[asked[0]]): r.click(210, 344, secs=0)      # Proceed
                gone = time.time() + 120
                while text_on(r.shot(), '"Amiga %s"' % disks[asked[0]]):
                    if time.time() > gone: r.fail('the installer does not take the disk "%s"' % labels[asked[0]])
                    time.sleep(1)
            elif time.time() > end: r.fail('neither a disk asked for nor the end of the installation')
            else: time.sleep(2)
        put(r, media.EJECT)
        n = r.starts()
        r.click(150, 372, secs=0)              # Proceed: the restart
        r.started(before=n)
        r.clean()
    media_installed(got['drive'], d, ['C/LoadWB', 'S/Startup-Sequence', 'Libs/version.library', 'Prefs/Env-Archive', 'Devs/Keymaps', 'Locale'])
    with Hands('floppies-alone', d, scsi(0, got['drive'])) as r:
        r.started()
        r.text('Workbench', 60)                # its screen's title
        r.clean()
    return '%d floppy disks installed' % len(adfs)


def media_cd(args, d):
    """the CD of a system (MEDIA_CD) by its .cue through aosmac.py build --media: its data track written out, a boot floppy disk made from its own drawer and in DF0:
    at the start; its installer's full installation onto the empty partition Workbench, with a mount entry of its own CD filesystem for the drive that the boot disk's entry
    names, Eject on the volume Floppies before the restart; the hard drive then starts without the floppy disk"""
    check(os.path.isfile(MEDIA_CD), 'Not found: %s' % MEDIA_CD)
    out = os.path.join(d, 'cd'); os.makedirs(out, exist_ok=True)
    got, said = media_build(out, [MEDIA_CD])
    check(got['cd'] and os.path.isfile(got['cd']) and 'boot floppy disk' in said, 'Not made: the CD and its boot floppy disk (%s)' % said[-400:])
    Hands = media_hands()
    with Hands('cd', d, scsi(0, got['drive'], False) + scsi(1, got['floppy'], False) + cdrom(3, got['cd'])) as r:
        r.started(2)                           # the boot disk's SetPatch loads the CD's ROM update: the Mac starts a second time, the disk kept in DF0:
        r.dbl(75, 228)                         # the CD
        r.dbl(160, 200)                        # its drawer of the system
        r.dbl(277, 195, secs=8)                # the installation
        r.click(624, 32)                       # its window in front of the picture
        r.click(201, 257, same=True)           # full installation over an older release or an empty hard drive
        r.click(265, 419)                      # Proceed
        r.click(265, 455)                      # the introduction
        r.click(265, 419)                      # the licence: Accept
        r.click(265, 419)                      # Install for Real, no log
        r.click(624, 32)                       # the partitions in front of the picture
        r.click(205, 120, same=True)           # DH0: Workbench
        r.click(225, 384)                      # Proceed
        for _ in range(3): r.click(240, 419)   # languages, printers, keymaps
        r.click(240, 419, secs=15, limit=1800) # backdrops: Yes; the files
        r.click(240, 419, secs=10, limit=600)  # the CD driver of the boot disk: Install
        r.click(390, 436, secs=10, limit=600)  # the boot disk in its drive: Proceed; the end, with the request to take the disk out
        r.click(628, 14)                       # the Workbench's screen in front
        r.dbl(38, 340)                         # Floppies
        r.dbl_log(460, 152, r'\[fd\] DF0: ejected', 'DF0: not empty')      # Eject
        r.click(628, 14)                       # the installer's screen
        n = r.starts()
        r.click(265, 455, secs=0)              # Proceed: the restart, with the ROM update still in memory
        r.started(1, n)
        r.clean()
    media_installed(got['drive'], d, ['C/LoadWB', 'S/Startup-Sequence', 'Libs/workbench.library', 'L/CacheCDFS'], {'Devs/DOSDrivers/EMERGENCY_CD': b'"macscsi.device"'})
    with Hands('cd-alone', d, scsi(0, got['drive']) + cdrom(3, got['cd'])) as r:
        r.started(2)
        r.clean()
    return 'the CD installed'


def t_media(args, d):
    """floppy and CD images attached as they are (media.py), each driven through its own installer to a hard drive that starts: the six disks of
    Workbench 3.1 (WB31_ADFS) by aosmac.py build --media, changed on the volume Floppies, Eject before the restart; a system's CD by its .cue (MEDIA_CD:
    the OS 3.9 CD) by aosmac.py build --media, started by the boot floppy disk made from its own drawer; each hard drive then starts alone. The systems are test
    material, no sign of support for them"""
    return '; '.join([media_floppies(args, d), media_cd(args, d)])     # one after the other: one qemu at a time



def t_cdinstall(args, d):
    """the install CD at SCSI ID 3 (2048-byte blocks) with an empty disk at ID 0: the Mac ROM loads the driver
    and the boot blocks from the CD, the install system boots from it and runs Install from S:User-Startup (return
    codes on SER:). The CD's Workbench 3.1 is made from its disks, with a .backdrop (cd_clean); a CD without a
    volume image, or with none that has what the installer's own system needs, is refused by mkcd.py (cd_refused). Five CDs:
    1. DISK=0 SYSTEMS=1 EXTRAS=ALL, after two calls that are refused with 20 (SIZES=2, an extra that is not there); the
       disk's first 32 MB held $A5: its Mac part is block for block that of mkimage.py; its partition is the CD's
       with what the extras' host scripts put on it, file by file; the disk alone boots Workbench
    2. the essential extra Tools damaged on the CD: EXTRAS=NONE: 10, the other essential ones on it; then TO=INST0:
       EXTRAS=10, AmiTCP alone, then EXTRAS=6,8,13 RESTART, Ethernet later among them: 10 and no restart; these and nothing else on it
    3. the form without EXTRAS from a CD whose Mac Boot is damaged: 20, and not a block of the disk written
    4. a CD with two releases, disks at ID 0, 1 and 4 and one at ID 2 that is kept. Refused with 20: START with a release that is
       not among SYSTEMS, three lists of extras for two partitions, a disk named twice. EXTRAS=NONE: 0, the essential ones
       on both. Then three disks at once: two Workbench partitions and Work on the first, START=2 putting the second
       release first; a Workbench partition with EXTRAS=RECOMMENDED, which takes BlueSCSI Shared Folder in as ID 2 has the Toolbox, and Work on the second; Work twice on the third: sizes, order,
       files and names; the kept disk is as it was; the first disk alone starts the second release, the second one alone its own
    5. twelve Workbench partitions on two disks, each with another list of extras, the last with three: each one as the host scripts make it"""
    clean = cd_clean(d)
    cd_refused(os.path.join(d, 'refused'), clean)
    sub = lambda n: os.path.join(d, n)

    def holds(what, tgt, system, keys, nth=0):
        """the nth partition of a disk is the release with those extras (a copy of it is changed)"""
        tag = sub(re.sub(r'\W', '', what))
        clone(system, tag + '-host.hdf')
        ex_host(tag + '-host.hdf', keys)
        n = ex_differ(what, ex_list(first_volume(tgt, tag + '.hdf', nth=nth)), ex_list(tag + '-host.hdf'))
        for p in ('.hdf', '-host.hdf'): os.remove(tag + p)
        return n

    def all_extras():
        tgt, system, r = cd_shell(args, sub('all'), clean, ['DISK=0 SYSTEMS=1 SIZES=2 EXTRAS=ALL', 'DISK=0 SYSTEMS=1 EXTRAS=15', 'DISK=0 SYSTEMS=1 EXTRAS=ALL'], fill=32)
        check(r[0][0] == 20 and re.search(r'Not installed: Workbench 3\.1 \(Size below \d+ MB\)', r[0][1]), 'Not refused: a size too small (%d, %s)' % (r[0][0], r[0][1].strip()))
        check(r[1][0] == 20 and 'EXTRAS, START or TO not understood' in r[1][1], 'Not refused: an extra that is not there (%d, %s)' % (r[1][0], r[1][1].strip()))
        check(r[2][0] == 0, 'Not installed: return code %d (%s)' % (r[2][0], r[2][1][-300:].strip()))
        said = re.findall(r'^(?:Installed|No change): ', r[2][1], re.M)
        check(len(said) == len(EX_KEYS), 'Not a line for each extra: %s' % r[2][1][-600:].strip())
        n = mac_part_same(tgt)
        files = holds('EXTRAS=ALL', tgt, system, EX_KEYS)
        disk_boots('cdinstall-disk', sub('disk'), tgt)
        return n, files

    def none_then_one():
        tgt, system, r = cd_shell(args, sub('none'), clean, ['DISK=0 SYSTEMS=1 EXTRAS=NONE', 'TO=INST0: EXTRAS=10', 'TO=INST0: EXTRAS=6,8,13 RESTART'], damage=BAD_TOOLS)
        for k, what in enumerate(('EXTRAS=NONE', 'extra 10 on INST0:', 'the extras 6, 8 and 13')):
            check(r[k][0] == 10 and 'Not installed: Mac Tools ("EnvLinf" not understood)' in r[k][1] and (k == 0) == ('Formatting' in r[k][1]),
                  'Not 10: the return code for %s with an extra that fails (%d, %s)' % (what, r[k][0], r[k][1][-400:].strip()))
        check('Installed: Internet (AmiTCP)' in r[1][1] and 'Ethernet' not in r[1][1], 'Not alone: AmiTCP by EXTRAS=10 (%s)' % r[1][1][-400:].strip())
        return holds('EXTRAS=NONE, then 10, then 6,8,13', tgt, system, ('Monitor', 'MacDisks', 'Ethernet', 'AmiTCP', 'DiskImages', 'WHDLoad'))

    def damaged():
        tgt, _, r = cd_shell(args, sub('damaged'), clean, ['DISK=0 SYSTEMS=1'], fill=32, damage=(b'MBRL\0\0\0\1', b'MBRL\0\0\0\2'))
        check(r[0][0] == 20 and 'Not installed: Install (Install/Mac Boot not read)' in r[0][1], 'Not refused: a damaged Mac Boot (%d, %s)' % (r[0][0], r[0][1].strip()))
        with open(tgt, 'rb') as f: check(f.read(32 << 20) == b'\xa5' * (32 << 20), 'Not left alone: the disk, with a damaged Mac Boot')

    def drives():
        d2 = sub('drives')
        os.makedirs(d2, exist_ok=True)
        one, kept, four = [os.path.join(d2, n + '.hda') for n in ('one', 'kept', 'four')]
        for p in (one, four):
            with open(p, 'wb') as f: f.truncate(256 << 20)
        was = random_disk(kept, 64)
        tgt, system, r = cd_shell(args, d2, clean, ['DISK=0 SYSTEMS=1 START=2', 'DISK=0 SYSTEMS=1,2 EXTRAS=1/2/3', 'DISK=0,0 SYSTEMS=1/1', 'DISK=0 SYSTEMS=1,2 EXTRAS=NONE',
                                                    'DISK=0,1,4 SYSTEMS=1,2,0/1,0/0,0 SIZES=60,80,100/70,50/30,40 EXTRAS=6,13/1/RECOMMENDED START=2'],
                                  second=cd_second(d2, clean), disks=((1, one), (2, kept), (4, four)), toolbox=(2, os.path.join(d2, 'card')))
        for k, what in ((0, 'START with a release that is not installed'), (1, 'three lists of extras for two partitions'), (2, 'a disk named twice')):
            check(r[k][0] == 20 and 'EXTRAS, START or TO not understood' in r[k][1], 'Not refused: %s (%d, %s)' % (what, r[k][0], r[k][1].strip()))
        check(r[3][0] == 0 and len(re.findall(r'^Installed: ', r[3][1], re.M)) == 2 * len(EX_MUST), 'Not the essential extras alone on both: EXTRAS=NONE (%d, %s)' % (r[3][0], r[3][1][-600:].strip()))
        check(r[4][0] == 0, 'Not installed: three disks, return code %d (%s)' % (r[4][0], r[4][1][-300:].strip()))
        check(file_sum(kept) == was, 'Not left alone: the disk at ID 2')
        for p, want in ((tgt, [80, 60, 100]), (one, [70, 50]), (four, [30, 40])):
            got = [apm_partition(p, b'AOS31_FFS', k)[1] // 2048 for k in range(len(want))]
            check(got == want, 'Not as given: the partitions of %s (%s MB)' % (os.path.basename(p), got))
        second = os.path.join(d2, 'second.hdf')
        n = [holds('two partitions, the boot partition', tgt, second, EX_MUST + ('Graphics',)), holds('two partitions, the other', tgt, system, EX_MUST + ('DiskImages', 'WHDLoad'), 1),
             holds('the second disk', one, system, EX_RECOMMENDED + ('SharedFolder',))]      # recommended with the Toolbox of ID 2
        for k, (p, nth) in enumerate(((tgt, 2), (one, 1), (four, 0), (four, 1))): work_empty('Work partition %d' % (k + 1), p, os.path.join(d2, 'work.hdf'), nth, 'Work' + ('_%d' % (k + 1) if k else ''))
        side_by_side([lambda: disk_boots('cdinstall-first', sub('first-disk'), tgt, says=SECOND), lambda: disk_boots('cdinstall-second', sub('second-disk'), one)])
        return n

    def twelve():
        d2 = sub('twelve')
        os.makedirs(d2, exist_ok=True)
        one = os.path.join(d2, 'one.hda')
        with open(one, 'wb') as f: f.truncate(512 << 20)
        tgt, system, r = cd_shell(args, d2, clean, ['DISK=0,1 SYSTEMS=1,1,1,1,1,1/1,1,1,1,1,1 EXTRAS=1/2/3/4/5/6/7/8/9/10/11/12,13,14'], disks=((1, one),))
        check(r[0][0] == 0, 'Not installed: twelve Workbench partitions, return code %d (%s)' % (r[0][0], r[0][1][-300:].strip()))
        keys = [EX_MUST + ((k,) if k not in EX_MUST else ()) for k in EX_KEYS]
        keys[11] += EX_KEYS[12:]
        return sum(holds('partition %d of twelve' % (k + 1), (tgt, one)[k // 6], system, keys[k], k % 6) for k in range(12))
    (n, files), few, _, three, many = side_by_side([all_extras, none_then_one, damaged, drives, twelve])
    return ('installed from the CD, %d blocks of the Mac part as mkimage.py makes them; the partition with all extras (%d files) and with the essential ones, then others '
            'beside a failing one (%d files), as the host scripts make it, .backdrop among them; three disks at once, with extras of their own (%s files) and Work partitions, '
            'the boot partition first, two of them booted alone, a fourth disk untouched; twelve Workbench partitions on two disks (%d files); a damaged Mac Boot and a CD without a '
            'system for the installer refused' % (n, files, few, ', '.join(map(str, three)), many))


def wait_screen(args, q, d, name, timeout, settle=60, limit=0.01, ks_dir=REF_KS):
    """until the screen matches screen_ref(name, ks_dir) (timeout s); while references are stored: settle s"""
    ref = screen_ref(name, ks_dir)
    if args.update_refs or not os.path.exists(ref):
        time.sleep(settle); return
    with gzip.open(ref, 'rb') as f: data = f.read()
    tmp = os.path.join(d, name + '.ref.ppm')
    with open(tmp, 'wb') as f: f.write(data)
    want = masked(Q.read_ppm(tmp))
    end = time.time() + timeout
    while time.time() < end and q.alive():
        if Q.compare(masked(q.screendump(os.path.join(d, name + '.ppm'))), want) <= limit: return
        time.sleep(5)


def bar_width(img, y):
    """pixels of the installer's bar that are filled on the screen row y (amiga/installer.c draw_bar; the Workbench's FILLPEN,
    the blue of the window's title)"""
    w, _, px = img
    row = [px[3 * (y * w + x):3 * (y * w + x) + 3] for x in range(24, w - 24)]
    return sum(p[2] > 150 and p[0] < 130 for p in row)


MACOS753 = os.environ.get('MACOS753', '/Volumes/osport/resources/os/hddump/macos/System-7.5.3/System753_0.img')      # a bootable HFS volume


def hfs_part(tgt, out, nth=0):
    """the nth Apple_HFS partition of a disk as the volume image out"""
    start, count = apm_partition(tgt, b'Apple_HFS', nth)
    with open(tgt, 'rb') as t, open(out, 'wb') as v:
        t.seek(start * 512)
        left = count * 512
        while left: b = t.read(min(left, 1 << 22)); v.write(b); left -= len(b)
    return out


def mac_volume(tgt, out, nth, name, mb):
    """the nth Apple_HFS partition of a disk is an empty HFS volume of that name and size that fsck_hfs finds clean, with empty boot
    blocks"""
    v = hfs_part(tgt, out, nth)
    check(os.path.getsize(v) == mb << 20, 'Not %d MB: the Mac volume %s (%d bytes)' % (mb, name, os.path.getsize(v)))
    said = fsck_hfs(v)
    check(said == 'fsck_hfs clean', 'Not checked: the new Mac volume %s (%s)' % (name, said))
    with open(v, 'rb') as f: check(not any(f.read(1024)), 'Not empty: the boot blocks of the Mac volume %s' % name)
    env = dict(os.environ, HOME=os.path.dirname(out))
    vol = sh(['hmount', v], env=env); ls = sh(['hls', '-a'], env=env); sh(['humount'], env=env)
    check('"%s"' % name in vol and not ls.strip(), 'Not an empty volume "%s": %s %s' % (name, vol.strip()[:80], ls[:80]))
    os.remove(v)


def mac_disk(out, volume):
    """a disk with the port's Mac disk driver and the HFS volume image as its one partition, from which a Mac starts"""
    sys.path.insert(0, BOOT)
    import mkimage as MK
    n, drv = os.path.getsize(volume) // 512, MK.rd(os.path.join(OUT, 'macdrv.bin'))
    with open(out, 'wb') as f:
        f.write(MK.ddm(2048 + n, dd_size=(len(drv) + 511) // 512)); f.write(MK.pm_entry(1, 63, b'Apple', b'Apple_partition_map', 0x37, 3))
        f.write(MK.driver_entry(drv, 3)); f.write(MK.pm_entry(2048, n, b'MacOS', b'Apple_HFS', 0xB7, 3))
        f.seek(MK.DRV_START * 512); f.write(drv)
        f.seek(2048 * 512)
        with open(volume, 'rb') as v: shutil.copyfileobj(v, f, 1 << 22)
    return out


def mac_mounted(q):
    """the names of the volumes that the Mac OS running has mounted: its volume control blocks (Inside Macintosh: Files,
    "Volume Control Blocks": VCBQHdr at $356, qLink at +0, vcbVN at +44)"""
    def mem(at, n):
        got = ' '.join(l.split(':', 1)[1] for l in q.mon.cmd('x /%dxb 0x%x' % (n, at)).splitlines() if ':' in l)
        return bytes(int(v, 16) for v in re.findall(r'0x([0-9a-f]{2})\b', got)).ljust(n, b'\0')
    at, names = struct.unpack('>I', mem(0x358, 4))[0], []
    while at and at < Q.MEM << 20 and len(names) < 20:
        b = mem(at, 72)
        names.append(b[45:45 + min(b[44], 27)].decode('mac_roman'))
        at = struct.unpack('>I', b[:4])[0]
    return names


def t_cdformat(args, d):
    """Mac volumes and the Shell form FORMAT of the install CD's installer, on disks that held other data. From the CD: five FORMAT
    lines that are refused with 20 (a name that Mac OS cannot have, one too long, a kind that is not there, a size too small, a
    drive that is not there); Workbench 3.1, Work and a Mac volume on ID 0; FORMAT AS=MAC on ID 1: the partition map and the Mac disk driver alone,
    its volume from 1 MB on; FORMAT AS=AMIGA with a SIZE on ID 4; the disk at ID 2 as it was. The new Mac volumes: fsck_hfs clean,
    empty, named. The disk at ID 0 then starts its Workbench, which writes the files of C: to both Mac volumes and the AmigaDOS ones, and
    reads them back: equal, also on the host (hfsutils). Mac OS 7.5.3 (MACOS753) from a disk with the port's driver mounts both.
    In another run, the install system on a hard disk: FORMAT refuses with the reason a drive with blocks of 1024 bytes, one smaller than
    32 MB, a write-protected one, one whose reads fail and the one with the running Workbench; nothing is written to any of them"""
    check(os.path.exists(MACOS753), 'Not found: the Mac OS 7.5.3 volume %s (MACOS753)' % MACOS753)
    clean = ex_clean(d)
    sub = lambda n: os.path.join(d, n)

    def formats():
        d2 = sub('formats')
        os.makedirs(d2, exist_ok=True)
        data, kept, four = [os.path.join(d2, n + '.hda') for n in ('data', 'kept', 'four')]
        for p in (data, four): random_disk(p, 256)
        was = random_disk(kept, 64)
        refused = (('FORMAT=1 AS=MAC NAME="a:b"', 'Not formatted: a:b (":" or "/" in the name)'),
                   ('FORMAT=1 AS=MAC NAME=abcdefghijklmnopqrstuvwxyz12', '(name longer than 27 characters)'),
                   ('FORMAT=1 AS=DOS NAME=Data', 'Not formatted: ID 1 (FORMAT, AS, NAME or SIZE not understood)'),
                   ('FORMAT=1 AS=MAC NAME=Data SIZE=1', 'Not formatted: Data (Size below 2 MB)'),
                   ('FORMAT=5 AS=MAC NAME=Data', 'Not formatted: ID 5 (hard drive not found)'))
        tgt, _, r = cd_shell(args, d2, clean, [a for a, _ in refused] + ['DISK=0 SYSTEMS=1,0,M SIZES=120,40,60 EXTRAS=NONE', 'FORMAT=1 AS=MAC NAME="Mac Data"',
                                                                           'FORMAT=4 AS=AMIGA NAME=Amiga SIZE=64'], fill=32, disks=((1, data), (2, kept), (4, four)))
        for (a, text), (rc, out) in zip(refused, r): check(rc == 20 and text in out, 'Not refused: %s (%d, %s)' % (a, rc, out.strip()[-200:]))
        for what, (rc, out) in zip(('Workbench, Work and Mac', 'FORMAT AS=MAC', 'FORMAT AS=AMIGA'), r[len(refused):]):
            check(rc == 0, 'Not made: %s (%d, %s)' % (what, rc, out.strip()[-300:]))
        check('Mac Data: formatted, empty. The Mac volume can be used after the restart.' in r[-2][1], 'Not said: the restart (%s)' % r[-2][1].strip()[-200:])
        check(file_sum(kept) == was, 'Not left alone: the disk at ID 2')
        mac_part_same(tgt)
        with open(data, 'rb') as f: head = f.read(1 << 20)
        with open(os.path.join(OUT, 'macdrv.bin'), 'rb') as f: drv = f.read()
        check(head[64 * 512:64 * 512 + len(drv)] == drv and not any(head[96 * 512:]), 'Not the driver alone before 1 MB: the disk with a Mac volume only')
        types = [head[k * 512 + 48:k * 512 + 80].split(b'\0')[0].decode() for k in range(1, 63) if head[k * 512:k * 512 + 2] == b'PM']
        check(types == ['Apple_partition_map', 'Apple_Driver', 'Apple_HFS'], 'Not the map of a disk with a Mac volume only: %s' % types)
        check(apm_partition(data, b'Apple_HFS') == (2048, 255 * 2048), 'Not from 1 MB to the end: the volume of FORMAT without SIZE %s' % (apm_partition(data, b'Apple_HFS'),))
        mac_volume(tgt, sub('v.hfs'), 1, 'Mac', 60); mac_volume(data, sub('v.hfs'), 0, 'Mac Data', 255)
        work_empty('Work', tgt, sub('work.hdf'), 1, 'Work'); work_empty('the disk at ID 4', four, sub('work.hdf'), 0, 'Amiga')
        check(apm_partition(four, b'AOS31_FFS')[1] == 64 * 2048, 'Not 64 MB: the volume of FORMAT with SIZE')
        # AmigaOS
        vol = first_volume(tgt, sub('wb.hdf'))
        places = ('Mac', 'Mac Data', 'Work', 'Amiga')
        script = ['Wait 5'] + [l for k, n in enumerate(places) for l in ('MakeDir "%s:Dir"' % n, 'Copy SYS:C "%s:Dir" ALL CLONE QUIET' % n, 'Copy "%s:Dir" SYS:back%d ALL CLONE QUIET' % (n, k))]
        ex_change(vol, [['S/User-Startup', ''.join(l + '\n' for l in ['FailAt 30'] + script + ['Wait 5', 'Echo >SER: "volumes done"', 'Wait 3600']), 0]])
        first_volume(tgt, vol, back=True)
        chip_block(tgt)
        with Q.Qemu('cdformat-amiga', sub('amiga'), scsi(0, tgt, snapshot=False) + scsi(1, data, snapshot=False) + scsi(4, four, snapshot=False)) as q:
            done = q.wait_log(r'volumes done', 400, ch='A')
            if not done: q.screendump(sub('amiga.ppm'))
            check(done, 'Not ended: the copies to the volumes (no "volumes done")')
            time.sleep(5)
            no_bad(q)
        got = ex_list(first_volume(tgt, vol))['files']
        files = {p[2:]: f[0] for p, f in got.items() if p.startswith('c/')}
        for k, n in enumerate(places):
            back = {p[6:]: f[0] for p, f in got.items() if p.startswith('back%d/' % k)}
            check(files and back == files, 'Not equal after the copy to %s: and back: %d of %d files' % (n, len(back), len(files)))
        notes, env = [], dict(os.environ, HOME=d)
        for p, nth, n in ((tgt, 1, 'Mac'), (data, 0, 'Mac Data')):
            v = hfs_part(p, sub('v.hfs'), nth)
            notes.append(fsck_hfs(v))
            sh(['hmount', v], env=env); sh(['hcopy', '-r', ':Dir:Copy', sub('Copy')], env=env); sh(['humount'], env=env)
            check(file_sum(sub('Copy')) == files['copy'], 'Not as written: Dir/Copy on %s, read with hfsutils' % n)
        # Mac OS
        boot = mac_disk(sub('macos.hda'), MACOS753)
        with Q.Qemu('cdformat-mac', sub('mac'), scsi(0, boot) + scsi(1, tgt) + scsi(2, data) + scsi(4, four)) as q:
            names, end, k = [], time.time() + 300, 0
            while time.time() < end and q.alive() and not {'Mac', 'Mac Data'} <= set(names):
                time.sleep(3); k += 1
                names = mac_mounted(q)
                if names and k % 4 == 0: q.sendkey('ret')         # its messages about the machine
            time.sleep(5)
            q.screendump(sub('mac.ppm'))
        os.remove(boot)
        check({'Mac', 'Mac Data'} <= set(names), 'Not mounted by Mac OS: the Mac volumes (mounted: %s)' % ', '.join(names))
        return len(files), sorted(set(notes)), names

    def unusable():
        d2 = sub('unusable')
        cd = make_cd(args, d2, system=clean)
        hdf = first_volume(cd, os.path.join(d2, 'install.hdf'))
        os.remove(cd)
        disks = {n: os.path.join(d2, n + '.hda') for n in ('block', 'small', 'protected', 'unread', 'good')}
        was = {n: random_disk(p, 16 if n == 'small' else 64) for n, p in disks.items()}
        with open(os.path.join(d2, 'faults.conf'), 'w') as f: f.write('[inject-error]\nevent = "none"\niotype = "read"\nerrno = "5"\n')
        want = ((1, 'holds the running Workbench'), (2, 'blocks of 1024 bytes, not 512'), (3, 'smaller than 32 MB'), (4, 'write-protected'), (5, 'not readable'))
        lines = ['FORMAT=%d AS=%s NAME=Data' % (i, ('MAC', 'AMIGA')[i & 1]) for i, _ in want] + ['DISK=2 SYSTEMS=M']
        script = ['FailAt 30', 'MakeDir SYS:out'] + [l for n, a in enumerate(lines) for l in ('SYS:Install/Install >SYS:out/%d %s' % (n, a), 'Echo >SYS:out/%d.rc "$RC"' % n)]
        ex_change(hdf, [['S/User-Startup', ''.join(l + '\n' for l in script + ['HWProbe ECHO refused', 'Wait 3600']), 0]])
        sh([XDF, hdf, 'write', os.path.join(OUT, 'hwp', 'HWProbe'), 'C/HWProbe'])
        a = bench_args(hdf)[:4] + scsi(0, boot_img()) + scsi(1, hdf, snapshot=False) + scsi(2, disks['block'], snapshot=False) + scsi(3, disks['small'], snapshot=False)
        a[a.index('scsi-hd,scsi-id=2,drive=hd2')] += ',logical_block_size=1024,physical_block_size=1024'
        a += ['-device', 'scsi-hd,scsi-id=4,drive=hd4', '-drive', 'if=none,id=hd4,file=%s,format=raw,readonly=on' % disks['protected']]
        a += ['-device', 'scsi-hd,scsi-id=5,drive=hd5', '-drive', 'if=none,id=hd5,file=blkdebug:%s:%s,format=raw' % (os.path.join(d2, 'faults.conf'), disks['unread'])]
        with Q.Qemu('cdformat-unusable', d2, a + scsi(6, disks['good'], snapshot=False), bios=False, console='A') as q:
            done = q.wait_log(r'refused', 300)
            if not done: q.screendump(os.path.join(d2, 'screen.ppm'))
            check(done, 'Not ended: the refused FORMAT lines')
            time.sleep(5)
            no_bad(q)
        sh([XDF, hdf, 'read', 'out', d2])
        for n, (i, why) in enumerate(want + ((2, want[1][1]),)):
            with open(os.path.join(d2, 'out', '%d.rc' % n)) as f: rc = int(f.read())
            out = latin(os.path.join(d2, 'out', str(n)))
            check(rc == 20 and 'Not %s: ID %d (%s)' % ('formatted' if n < len(want) else 'installed', i, why) in out, 'Not refused: %s (%d, %s)' % (lines[n], rc, out.strip()[-200:]))
        for n, p in disks.items(): check(file_sum(p) == was[n], 'Not left alone: the disk %s' % n)
        return len(want)
    (files, notes, names), n = side_by_side([formats, unusable])
    return ('Workbench, Work and Mac on one disk, FORMAT AS=MAC and AS=AMIGA on others, all with other data before: the new Mac volumes fsck_hfs clean; %d files written by AmigaOS '
            'to each of the four volumes and read back equal (%s); mounted by Mac OS 7.5.3: %s; a kept disk untouched; %d drives that cannot be used refused with the reason'
            % (files, ', '.join(notes), ', '.join(names), n))


def t_cdgui(args, d):
    """the install CD at SCSI ID 3 with empty disks at ID 0 and 1, one with data at ID 2 and one of 16 MB at ID 4, its two releases Workbench 3.1 made from
    its disks, with a .backdrop (cd_clean), the second one (cd_second) under the title OS 3.9: Workbench of the install system starts
    the installer from WBStartup and shows no icon of that .backdrop. Its window, by keys but for what is named:
    Install (tests/ref/cdgui). Hard Drives: ID 0 is marked, ID 1 marked too; ID 2 stays kept; ID 4 is told as too small and cannot be
    marked (cdgui_drives). Partitions: the proposal, a Workbench partition and Work on ID 0, Work on ID 1, which is made a Mac volume;
    New Partition on ID 0, with OS 3.9. Size 2 MB and 200 MB of the first one: said on the
    page, Proceed not to be used, Fit Sizes makes it right, the second time at the cost of Work. Its edge dragged with the mouse: larger, at
    the cost of Work beside it, then smaller, the rest unused. OS 3.9 is made the
    boot partition (cdgui_partitions). Compatibility: the space bar on an essential one and None leave the three essential ones; BlueSCSI
    Wi-Fi, Internet (AmiTCP) and Ethernet are marked and taken off one by one, none changing another, with a text of what is missing beside
    the one selected; the first partition keeps the Wi-Fi driver alone, OS 3.9 the recommended ones (cdgui_compat). The summary (cdgui_summary),
    Back: no disk is written to. Proceed With Install with the first disk's answer an error to four writes in the Mac part (as many as
    macscsi.device tries): "hard drive with ID 0 not written"; in the same window once more: the bar only grows, in more than four steps;
    the result (Tools named as not installed: that extra is damaged on this CD; cdgui_done). Both Workbench partitions are the CD's
    with what the host scripts of their extras put on them and the Mac volumes' mount entries with WRITE, the boot partition first, the
    Work partition and the Mac volume empty, the disks at ID 2 and 4 as they were. WHDLoad, an icon that starts it and a line that assigns AmiTCP: are then put on the Workbench partition, and the Mac started again
    with the first disk, from which its ROM boots, and the CD: the install system is chosen in the Early Startup Control's Boot Options
    (boot_from). Add Compatibility to that partition: nothing is missing beside Wi-Fi; the line of AmiTCP names the TCP/IP stack found and
    can be marked; then None, the WHDLoad settings and Ethernet, a driver added later (cdgui_add): they are in effect, the other files are as they were, and so is all
    of the disk outside that partition. Then the disk alone starts OS 3.9"""
    clean = cd_clean(d)
    cd = make_cd(args, d, system=clean, second=cd_second(d, clean))
    cd_change(cd, *BAD_TOOLS)
    eth = (os.path.getsize(os.path.join(OUT, 'net', 'macether.device')) + 511) // 512 + 1      # extras.py: its blocks and its header, in KB
    eth = (eth + 1) // 2
    start = '%d KB' % (1171 + eth + 1375)      # the recommended ones and AmiTCP
    system, second = os.path.join(d, 'system.hdf'), os.path.join(d, 'second.hdf')
    tgt, one, kept, tiny = blank(d, 512), os.path.join(d, 'one.hda'), os.path.join(d, 'kept.hda'), os.path.join(d, 'small.hda')
    with open(one, 'wb') as f: f.truncate(256 << 20)
    was, tiny_was = random_disk(kept, 64), random_disk(tiny, 16)
    ptr = os.path.join(d, 'pointer.ppm')
    faults = os.path.join(d, 'faults.conf')
    with open(faults, 'w') as f:
        f.write('[inject-error]\nevent = "none"\niotype = "write"\nsector = "40000"\nerrno = "5"\nonce = "on"\n' * 4)
    faulty = ['-device', 'scsi-hd,scsi-id=0,drive=hd0', '-drive', 'if=none,id=hd0,file=blkdebug:%s:%s,format=raw' % (faults, tgt)]

    def shown(text): return text_at(q.screendump(os.path.join(d, 'text.ppm')), text)

    def press(text, dx=8):
        if not shown(text): q.move_to(4, 4, ptr)                             # the pointer may stand on it
        x, y = wait_text(q, d, text, 20)
        check(q.click(x + dx, y + 3, ptr), 'Not clicked: %s' % text)

    def keys(*ks):
        for k in ks: q.sendkey(k); time.sleep(0.3)

    def says(*texts):
        for t in texts: wait_text(q, d, t, 20)

    def size(mb):
        """a number for the partition selected, without Return: a click behind the old one sets the cursor at its end"""
        press('e (MB):', 104)
        keys(*(['backspace'] * 4 + list(mb)))

    def untouched(what):
        for p in (tgt, one):
            with open(p, 'rb') as f: check(not any(f.read(32 << 20)), 'Not left alone: %s, with %s' % (os.path.basename(p), what))

    def shot(name, timeout=60):
        q.move_to(4, 4, ptr)
        wait_screen(args, q, d, name, timeout, settle=3)
        return screen_check(args, q, d, name)

    with Q.Qemu('cdgui', d, faulty + scsi(1, one, snapshot=False) + scsi(2, kept, snapshot=False) + scsi(4, tiny, snapshot=False) + cdrom(3, cd)) as q:
        check(q.wait_log(r'SetSwitch on', 240), 'Not reached: Workbench of the install system')
        wait_text(q, d, 'Nothing is written before', 240)
        keys('p')                              # taken once the window has read the CD
        wait_text(q, d, 'Hard drives partitioned anew: 1, kept: 3', 120)
        keys('b')
        says('Nothing is written before')
        r = [shot('cdgui')]
        check(not text_at(Q.read_ppm(os.path.join(d, 'cdgui.ppm')), 'NoFas'), 'Shown on the install system: the icon that the .backdrop of the partition on the CD names')
        keys('p', 'down', 'spc')
        says('Hard drives partitioned anew: 2, kept: 2')
        keys('down', 'down', 'spc')
        says('Not usable: ID 4 (smaller than 32 MB)')
        r.append(shot('cdgui_drives'))
        keys('up')
        says('Hard drives partitioned anew: 2, kept: 2')
        keys('up', 'up', 'p')
        says('0 MB unused on ID 0. Boot partition: Workbench', '1 Workbench: 120 MB', '3 Work_2')
        keys('n', 'right', 'down', 'down', 'down')     # Work, then Mac, Workbench 3.1, OS 3.9
        says('3 Workbench3.9: 120 MB')
        keys('left', 'down', 'right', 'down')  # the Work partition of ID 1: Mac
        says('4 Mac: 255 MB, Mac volume, empty')
        keys('left', 'up', 'up', 'up')
        says('1 Workbench: 120 MB')
        size('2')
        says('1 Workbench: at least ')
        check(not shown('roceed'), 'Not ghosted: Proceed, with a size too small')      # its pattern breaks the text
        keys('ret', 'f')
        says(' MB unused on ID 0. Boot partition: Workbench', 'roceed')
        size('200')
        says('1 Workbench: ', ' MB too much')
        keys('ret', 'f')                       # taken from Work
        says('1 Workbench: 200 MB', '0 MB unused on ID 0. ')

        def drag(dx):
            """the edge between the partitions 1 and 2 in the bar, 4 pixels before the number of the second one; the first one's MB"""
            x, y = wait_text(q, d, '2 Work', 10)
            check(q.move_to(x - 4, y + 8, ptr), 'Not reached: the edge of the first partition')
            q.mouse_button(1); time.sleep(0.3)
            q.move_to(x - 4 + dx, y + 8, ptr)
            q.mouse_button(0); time.sleep(0.5)
            img = q.screendump(os.path.join(d, 'text.ppm'))
            left = text_at(img, '0 MB unused')       # at the left edge of the line: 0 and not 30
            return next((mb for mb in range(1, 512) if text_at(img, '1 Workbench: %d MB' % mb)), 0), bool(left and left[0] < 20)
        wide, none_left = drag(40)
        check(wide > 200 and none_left, 'Not larger at the cost of Work: the first partition with its edge dragged to the right (%d MB)' % wide)
        small, none_left = drag(-80)
        check(0 < small < wide and not none_left, 'Not smaller, with the rest unused: the first partition with its edge dragged to the left (%d MB)' % small)
        keys('down', 'down', 'spc')
        says('Boot partition: Workbench3.9')
        r.append(shot('cdgui_partitions'))
        keys('p', 'left', 'up', 'up', 'up', 'down')      # the first partition, below All Workbench Partitions
        says('All Workbench Partitions', start)
        keys('right', 'spc', 'o')              # the first line is an essential one
        says('192 KB')
        wifi, tcp = 'Network driver for the Wi-Fi', 'TCP/IP for internet programs'
        press('BlueSCSI Wi-Fi', -12)
        says('205 KB', wifi, 'No TCP/IP with it')
        press('Internet (AmiTCP)', -12)        # each mark changes its own extra alone
        says('1580 KB', tcp)
        check(not shown('No network driver'), 'A driver told as missing, with Wi-Fi marked')
        press('BlueSCSI Wi-Fi', 40)
        says('1580 KB', wifi)
        check(not shown('No TCP/IP'), 'TCP/IP told as missing, with AmiTCP marked')
        press('BlueSCSI Wi-Fi', -12)
        says('1567 KB', wifi)
        press('Internet (AmiTCP)', 40)
        says('1567 KB', 'No network driver with it')
        press('Ethernet *', -12)
        says('%d KB' % (1567 + eth))
        press('Internet (AmiTCP)', -12)
        says('%d KB' % (192 + eth), tcp)
        press('Ethernet *', -12)
        says('192 KB')
        press('BlueSCSI Wi-Fi', -12)
        says('205 KB', 'No TCP/IP with it', start)
        r.append(shot('cdgui_compat'))
        keys('p')
        says('Boot partition: Workbench3.9', 'Kept:')
        r.append(shot('cdgui_summary'))
        untouched('the summary shown')
        keys('b')
        says('All Workbench Partitions')
        keys('p')
        says('Kept:')
        keys('p')
        wait_text(q, d, 'hard drive with ID 0 not written', 120)
        keys('c')
        says('Nothing is written before')
        keys('p')
        says('Hard drives partitioned anew: 2, kept: 2')
        keys('p')
        says('Boot partition: Workbench3.9')
        keys('p')
        says('205 KB')
        keys('p')
        says('Kept:')
        keys('p')
        bar, end = [0], time.time() + 900
        while True:
            img = q.screendump(os.path.join(d, 'text.ppm'))
            if text_at(img, 'The CD is to be removed'): break
            check(time.time() < end and q.alive(), 'Not ended: the installation in the window')
            at = text_at(img, ' %')            # beside the bar
            if at: bar.append(bar_width(img, at[1] + 3)); os.replace(os.path.join(d, 'text.ppm'), os.path.join(d, 'progress.ppm'))
        check(bar == sorted(bar) and len(set(bar)) > 4, 'Not growing: the bar (pixels %s)' % bar)
        r.append(shot('cdgui_done'))
        time.sleep(5)                          # the FFS writes its buffers back
        no_bad(q)
    check(file_sum(kept) == was, 'Not left alone: the disk at ID 2')
    check(file_sum(tiny) == tiny_was, 'Not left alone: the disk at ID 4')
    volume = lambda nth, n: first_volume(tgt, os.path.join(d, n), nth=nth)
    ex_host(second, [k for k in EX_RECOMMENDED if k != 'Tools'])      # Tools: damaged, so nothing of it is on the disk
    mac_writes(second)
    files2 = ex_differ('the extras of the boot partition', ex_list(volume(0, 'volume2.hdf')), ex_list(second))
    vol = volume(1, 'volume.hdf')
    ex_host(system, ('Monitor', 'MacDisks', 'WiFi'))
    mac_writes(system)
    files = ex_differ('the extras of the other Workbench partition', ex_list(vol), ex_list(system))
    work_empty('Work', tgt, os.path.join(d, 'work.hdf'), 2, 'Work')
    mac_volume(one, os.path.join(d, 'mac.hfs'), 0, 'Mac', 255)
    more = ex_whdload(d) + [['S/User-Startup', 'Assign >NIL: AmiTCP: SYS:AmiTCP\n', 64]]
    for v in (vol, system): ex_change(v, more)
    first_volume(tgt, vol, back=True, nth=1)
    start, count = apm_partition(tgt, b'AOS31_FFS', 1)

    def outside():
        """the disk but for that partition and the time of the last change in the root blocks of the others (and their checksums):
        the Workbench that starts writes that time on every volume, also without the installer on the CD"""
        with open(tgt, 'rb') as f: b = bytearray(f.read())
        for k in (0, 2):
            s, n = apm_partition(tgt, b'AOS31_FFS', k)
            root = (s + n // 2) * 512
            b[root + 20:root + 24] = bytes(4); b[root + 472:root + 484] = bytes(12)
        del b[start * 512:(start + count) * 512]
        return hashlib.sha256(b).hexdigest()
    before = outside()
    with Q.Qemu('cdgui-extras', os.path.join(d, 'extras'), scsi(0, tgt, snapshot=False) + cdrom(3, cd)) as q:
        boot_from(q, d, 5)                     # DF0, DH0 to DH2 (the disk's partitions), DH3 (the install system)
        check(q.wait_log(r'SetSwitch on', 240), 'Not reached: Workbench of the install system, with the installed disk')
        wait_text(q, d, 'Nothing is written before', 240)
        keys('p')
        wait_text(q, d, 'ID 0: Workbench3.9, Workbench, Work', 120)
        keys('b')
        says('Nothing is written before')
        keys('down', 'down')                   # Workbench3.9, Workbench
        says('Nothing is erased')
        keys('p')
        wait_text(q, d, 'BlueSCSI Wi-Fi', 120)
        press('BlueSCSI Wi-Fi', -12)
        says('Network driver for the Wi-Fi')
        check(not shown('No TCP/IP'), 'TCP/IP told as missing on a partition with a stack')
        press('Internet (AmiTCP)', 40)
        says('The partition has a TCP/IP stack')
        press('Internet (AmiTCP)', -12)
        says('TCP/IP for internet programs')
        press('Internet (AmiTCP)', -12)
        says('The partition has a TCP/IP stack')
        keys('o')
        press('WHDLoad Settings', -12)
        press('Ethernet *', -12)
        r.append(shot('cdgui_add'))
        keys('p')
        says('Nothing is erased.')
        keys('p')
        wait_text(q, d, 'Workbench: 4 of 5 additions installed', 300)
        keys('c')
        says('Nothing is written before')
        time.sleep(5)
        no_bad(q)
    check(outside() == before, 'Not left alone: the disk outside the partition, with Add Compatibility')
    ex_host(system, ('WHDLoad', 'Ethernet'))
    ex_differ('WHDLoad Settings and Ethernet on the installed partition', ex_list(volume(1, 'volume.hdf')), ex_list(system))
    disk_boots('cdgui-disk', os.path.join(d, 'disk'), tgt, says=SECOND)
    return ('pages, summary and result: %s; sizes too small and too large said and corrected, an edge dragged, an essential extra not to be taken off, Ethernet, Wi-Fi and AmiTCP each on its own, '
            'a write error, then installed in the same window, the bar in %d steps; two disks, one of them a Mac volume, fsck_hfs clean, a third one and one that is too small untouched; the Workbench partitions (%d and %d files) and then '
            'the WHDLoad settings and Ethernet as the host scripts make them; the boot partition booted from the disk' % (', '.join(r), len(set(bar)) - 1, files2, files))


import re


def items(text):
    """item lines of reports.py --summary: {(part title, item): (status, measured)}"""
    out, part = {}, ''
    for l in text.split('\n'):
        if l.startswith('== ') and l.endswith(' =='): part = l[3:-3]; continue
        if l[:6].strip() in ('PASS', 'FAIL', 'CHECK') and not l.startswith('Status'):
            f = re.split(r' {2,}', l[7:].strip()) + ['']
            out[(part, f[0])] = (l[:6].strip(), f[1])
    return out


def need(found, part, want):
    """every (item, status) of want in the part of found"""
    miss = []
    for name, st in want:
        got = next((v for (p, n), v in found.items() if p.startswith(part) and n == name), None)
        if not got or (st and got[0] != st): miss.append('%s %s (%s)' % (name, st, got[0] if got else 'absent'))
    check(not miss, 'Not as expected in %s: %s' % (part, '; '.join(miss)))


MAC_PART = [('Machine (Gestalt)', 'PASS'), ('ROM checksum', 'PASS'), ('RAM layout against the Mac ROM', 'PASS'),
            ('VIA1 clock against the clock chip', ''), ('Parameter RAM validity', 'PASS'), ('Sound chip version', 'PASS'),
            ('Monitor sense lines', 'PASS'), ('ADB keyboard', 'PASS'), ('ADB mouse', 'PASS'),
            ('SCSI bus (boot disk answers)', 'PASS'), ('Floppy controller', 'PASS'), ('Ethernet address PROM', 'PASS'),
            ('Soft power off', ''), ('Slot 0 declaration ROM CRC', '')]
AMIGA_PART = [('RAM layout against the Mac ROM', 'PASS'), ('Memory lists of exec', 'PASS'), ('Clock chip (battery)', 'PASS'),
              ('VIA1 clock against the clock chip', ''), ('VIA1 tick rate', ''), ('E-clock rate', ''), ('CIA-A TOD rate', ''),
              ('CIA-B TOD rate', ''), ('System time against the clock chip', ''), ('Trapped custom-chip write', ''),
              ('Frame rate', ''), ('Renderer frame time', ''), ('Cache speed (copyback, write-through, off)', ''),
              ('Sound chip version', 'PASS'), ('Sound chip status bits', 'PASS'), ('Sound chip FIFO rate', ''),
              ('Tone 440 Hz (set-up 1)', 'CHECK'), ('Tone 880 Hz (set-up 4)', 'CHECK'), ('Left channel only', 'CHECK'),
              ('Right channel only', 'CHECK'), ('audio.device output', ''), ('Paula DMA interrupt rate', ''),
              ('SCC modem port baud timing', ''), ('SCC printer port baud timing', ''), ('ADB keyboard (Talk R3)', 'PASS'),
              ('ADB mouse (Talk R3)', 'PASS'), ('Key-up loss', ''), ('F11 (Left Amiga)', ''), ('Display mode in use', 'PASS'),
              ('Monitor sense lines', 'PASS'), ('Picasso96 depths offered', 'PASS'), ('SCSI read rate', ''),
              ('DaynaPORT Wi-Fi link', 'CHECK'), ('Floppy controller', 'PASS'), ('Internal floppy drive', 'PASS'),
              ('Trackloader timing (DF0: index)', ''), ('Ethernet address PROM', 'PASS'), ('Soft power off', 'CHECK')]


def t_fullcheck(args, d):
    """Early Startup Control, Full Check...: Restart sets the report table's one-shot flag and restarts the
    Mac through its ROM; stage 2 runs the Mac part (hwtest/check.c) into Full check.txt and clears the flag;
    AmigaOS starts and S:User-Startup runs HWProbe VALIDATE PENDING (the AmigaOS part); both parts in
    Full check.txt, read with reports.py --summary"""
    hdf = prep_hdf(args, d, [(os.path.join(OUT, 'hwp', 'HWProbe'), 'c/HWProbe')],
                   ['C:HWProbe VALIDATE PENDING KEYS=2 QUIET', 'Echo >SER: done'])
    img = boot_copy(d)
    shot = os.path.join(d, 'p.ppm')
    with Q.Qemu('fullcheck', d, scsi(0, img, snapshot=False) + scsi(1, hdf)) as q:
        menu_button(q, 90)
        check(q.wait_log(r'Early Startup Control', 60), 'Not opened: Early Startup Control')
        q.mouse_button(0); time.sleep(2)
        check(q.click(175, 248, shot), 'Not clicked: Full Check...')
        time.sleep(1)
        q.screendump(os.path.join(d, 'fullcheck_page.ppm'))
        start = len(q.log())
        check(q.click(111, 355, shot), 'Not clicked: Restart')
        m = q.wait_log(r'stage 2 loader', 120, start=start)
        check(m, 'Not restarted: the Mac (no second stage 2)')
        m = q.wait_log(r'Full Check, Mac part: (written|not written)', 120, start=m.start())
        check(m and m.group(1) == 'written', 'Not written: Mac part (%s)' % (m.group(0) if m else 'no line'))
        check(q.wait_log(r'done', 600, ch='A'), 'Not finished: HWProbe VALIDATE PENDING (no "done" on serial.device unit 0)')
        no_bad(q)
    text = reports(img, '--summary')
    with open(os.path.join(d, 'summary.txt'), 'w') as f: f.write(text)
    check('Early Startup Control' in reports(img, '--show', 'Full check.txt'), 'Not recorded: started by the Early Startup Control')
    found = items(text)
    need(found, 'Full check, Mac part', MAC_PART)
    need(found, 'Full check, AmigaOS part', AMIGA_PART)
    flags = reports(img)
    check('flags 00000000' in flags, 'Not cleared: the one-shot flag of the report table (%s)' % flags.split('\n')[0])
    return '%d items (Mac part %d, AmigaOS part %d)' % (len(found), sum(1 for p, _ in found if 'Mac part' in p), sum(1 for p, _ in found if 'AmigaOS part' in p))


def channel_tones(path):
    """(left-only Hz, right-only Hz) of a stereo WAV: the first stretch of 0.4 s or more with one channel
    loud and the other silent, per side (0 when none); later one-sided sounds (Paula on channel 0) are
    not taken"""
    dat = open(path, 'rb').read()
    _, ch, rate, _, _, bits = struct.unpack('<HHIIHH', dat[20:36])
    p = 12
    while p + 8 <= len(dat) and dat[p:p + 4] != b'data': p += 8 + struct.unpack('<I', dat[p + 4:p + 8])[0]
    raw = dat[p + 8:]
    raw = raw[:len(raw) // (2 * ch) * 2 * ch]
    s = struct.unpack('<%dh' % (len(raw) // 2), raw)
    L, R = s[0::ch], s[1::ch]
    def side(x, y):
        w = rate // 20
        wins = set(i for i in range(0, len(x) - w, w) if max(abs(v) for v in x[i:i + w]) > 2000 and max(abs(v) for v in y[i:i + w]) < 300)
        if not wins: return 0
        runs, a = [], None
        for i in sorted(wins):                 # stretches of such windows
            if a is None or i - w not in wins:
                a = i; runs.append([a, a + w])
            else: runs[-1][1] = i + w
        long_ = [r for r in runs if r[1] - r[0] >= rate * 2 // 5]
        best = long_[0] if long_ else max(runs, key=lambda r: r[1] - r[0])   # the first of 0.4 s or more
        z = x[best[0]:best[1]]
        thr, ups, low = max(abs(v) for v in z) // 4, [], False
        for k, v in enumerate(z):              # rising crossings with hysteresis (filter ringing near 0)
            if v < -thr: low = True
            elif v > thr and low: ups.append(k); low = False
        # periods from the first rising crossing to the last: the stretch's 50 ms windows take in up to
        # 50 ms of silence before the tone starts, which a count over the whole stretch reads as a lower pitch
        return (len(ups) - 1) * rate / (ups[-1] - ups[0]) if len(ups) > 1 else 0
    return side(L, R), side(R, L)


def t_validate(args, d):
    """F held at the Mac startup: the Full Check's Mac part; S:User-Startup: HWProbe VALIDATE PENDING with
    WRITE (scratch area write test) and POWEROFF; F11 and Shift sent during its key window; the tones on
    qemu's WAV output (left only 440 Hz, right only 880 Hz); the Mac switched off by soft power (qemu ends)"""
    hdf = prep_hdf(args, d, [(os.path.join(OUT, 'hwp', 'HWProbe'), 'c/HWProbe')],
                   ['C:HWProbe VALIDATE PENDING KEYS=20 WRITE POWEROFF'])
    img = boot_copy(d)
    wav = os.path.join(d, 'sound.wav')
    if os.path.exists(wav): os.remove(wav)
    with Q.Qemu('validate', d, scsi(0, img, snapshot=False) + scsi(1, hdf), audio_wav=wav) as q:
        check(q.wait_log(r'taking over', 90), 'Not reached: stage 2 countdown')
        for _ in range(5):
            q.sendkey('f', 600); time.sleep(0.4)
        m = q.wait_log(r'Full Check, Mac part: (written|not written)', 120)
        check(m and m.group(1) == 'written', 'Not written: Mac part (%s)' % (m.group(0) if m else 'no line'))
        check(q.wait_log(r'SetSwitch on', 180), 'Not reached: Workbench')
        kw = q.wait_log(r'\[hwp\] VALIDATE key window', 900)
        q.screendump(os.path.join(d, 'validate.ppm'))
        check(kw, 'Not reached: the key window of VALIDATE')
        for _ in range(4):                     # F11 and Shift, each pressed and released
            q.sendkey('f11', 200); time.sleep(0.8)
            q.sendkey('shift', 200); time.sleep(0.8)
        end = time.time() + 1500               # guest time runs slow when the host is loaded
        while q.alive() and time.time() < end: time.sleep(2)
        check(not q.alive(), 'Not switched off: the Mac (qemu still running after 1500 s)')
    text = reports(img, '--summary')
    with open(os.path.join(d, 'summary.txt'), 'w') as f: f.write(text)
    found = items(text)
    need(found, 'Full check, Mac part', MAC_PART)
    need(found, 'Full check, AmigaOS part', AMIGA_PART + [('F11 (Left Amiga)', 'PASS'), ('Key-up loss', 'PASS'),
                                                          ('SCSI write rate, scratch area', 'PASS')])
    left, right = channel_tones(wav)
    check(abs(left - 440) <= 44 and abs(right - 880) <= 88, 'Not matched: tones left %.0f Hz, right %.0f Hz (440, 880 expected)' % (left, right))
    return '%d items, F11 and key-up passed, left %.0f Hz, right %.0f Hz, switched off' % (len(found), left, right)


HWTEST_PASS = [('Video mode in use', 'PASS'), ('Video RAM March C-', 'PASS'), ('Video test patterns, 8 bits', 'PASS'),
               ('FPU results', 'PASS'), ('FPU functions (FPSP)', 'PASS'), ('Integer instructions', 'PASS'), ('MMU table walk', 'PASS'),
               ('Instruction cache coherency', 'PASS'), ('Data cache coherency', 'PASS'), ('VIA1 registers', 'PASS'),
               ('VIA2 registers', 'PASS'), ('VIA2 timer 1 one-shot', 'PASS'), ('VIA1 timer 2', 'PASS'),
               ('Sound chip version', 'PASS'), ('Sound chip registers', 'PASS'), ('Sound output, left channel', 'CHECK'),
               ('Clock chip read directly', 'PASS'), ('Parameter RAM read directly', 'PASS'), ('ADB Talk R3, addresses 1-15', 'PASS'),
               ('ADB keyboard', 'PASS'), ('ADB mouse', 'PASS'), ('53C96 registers', 'PASS'), ('SCSI bus scan', 'PASS'),
               ('SCSI parity checking', 'PASS'), ('SCSI read rate, boot disk', 'PASS'), ('SCSI write test, scratch area', 'PASS'),
               ('Floppy controller', 'PASS'), ('Floppy controller parameter RAM', 'PASS'), ('Ethernet address PROM', 'PASS'),
               ('SONIC MAC loopback', 'PASS'), ('RAM bank 0 data lines', 'PASS'), ('RAM bank 0 address lines', 'PASS'),
               ('RAM bank 0 March C-', 'PASS')]


def t_hwtest(args, d):
    """D held at the Mac startup: the hardware test (hwtest/) without AmigaOS: video patterns per depth,
    then with the Mac ROM left every chip, RAM and video RAM; Hardware test.txt with every item, the tones
    on qemu's WAV output (left only, right only); a key restarts the Mac (a second stage 2 start)"""
    img = boot_copy(d)
    wav = os.path.join(d, 'sound.wav')
    if os.path.exists(wav): os.remove(wav)
    # qemu's instruction counter, as the beam test: the checks time one chip's timer against another's, which a busy host lets run apart
    with Q.Qemu('hwtest', d, scsi(0, img, snapshot=False) + (['-icount', SPEED_ICOUNT] if SPEED_ICOUNT else []), audio_wav=wav) as q:
        check(q.wait_log(r'taking over', 90), 'Not reached: stage 2 countdown')
        for _ in range(5):
            q.sendkey('d', 600); time.sleep(0.4)
        check(q.wait_log(r'Video test patterns, 8 bits', 120), 'Not shown: video test patterns')
        m = q.wait_log(r'A key or the mouse button restarts the Mac', 600)
        check(m, 'Not finished: hardware test')
        q.screendump(os.path.join(d, 'hwtest.ppm'))
        start = len(q.log())
        time.sleep(3)
        q.sendkey('spc', 300)
        check(q.wait_log(r'stage 2 loader', 120, start=start), 'Not restarted: the Mac after a key')
    text = reports(img, '--summary')
    with open(os.path.join(d, 'summary.txt'), 'w') as f: f.write(text)
    found = items(text)
    need(found, 'Hardware test', HWTEST_PASS)
    left, right = channel_tones(wav)
    check(abs(left - 440) <= 44 and abs(right - 880) <= 88, 'Not matched: tones left %.0f Hz, right %.0f Hz (440, 880 expected)' % (left, right))
    return '%d items, left %.0f Hz, right %.0f Hz, restarted' % (len(found), left, right)


# ---- speed (HWProbe SPEED, bench/hwprobe/speed.c)
SPEED_REF = os.path.join(REF_KS, 'speed.txt') if REF_KS else None    # cart/ks.rom's (KS_NAME)
# qemu's instruction counter: guest time = instructions x 2^shift ns, so a value repeats from run to run
# whatever the host's load (sleep=off: idle time skipped); SPEED_ICOUNT= (empty) times on the host clock
SPEED_ICOUNT = os.environ.get('SPEED_ICOUNT', 'shift=5,sleep=off')
SPEED_MARGIN = float(os.environ.get('SPEED_MARGIN', '0.15'))
# values that depend on the host's architecture: their reference is tests/ref/<ROM>/speed-<platform.machine()>.txt,
# the others' tests/ref/<ROM>/speed.txt. SCSI read 512 bytes, qemu build d6b3ee27bca3, 40.063: arm64 runs 12653-13441
# commands per second in five of six (bugs bed9d39: 13076, -17.6 % against 15875, every other of the 144
# values within 1.7 %, SCSI read 64 KB -0.8 %); x86_64 references of builds e8f19efff050 and d6b3ee27bca3
# 15388-15956 (git log --follow of tests/ref/40.063/speed.txt, 6caae90 to 2bede09). An item joins only when two runs on one
# architecture put it beyond SPEED_MARGIN while the other architecture's references of the same build agree
# within it.
SPEED_HOST_ITEMS = ('SCSI read 512 bytes',)
SPEED_ARCH = platform.machine()


def speed_ref_path(arch):
    return os.path.join(REF_KS, 'speed-%s.txt' % arch)


def speed_head(text):
    """the "# commit:", "# qemu:", "# host:" lines of a reference -> {key: value}"""
    return dict(re.findall(r'^# (commit|qemu|host): (.*)$', text, re.M))


def speed_values(text):
    """the "<item>: <value> <unit>" lines of a Speed.txt -> {item: (value, unit)}, in file order"""
    import re
    out = {}
    for l in text.split('\n'):
        if l.startswith('#'): continue
        m = re.match(r'^(\S.*?): (\d+) ([A-Za-z/ ]+)$', l.rstrip())
        if m: out[m.group(1)] = (int(m.group(2)), m.group(3))
    return out


def speed_rate(unit):
    """a unit where more is better (a rate)"""
    return unit.endswith('/s') or unit.endswith('per second')


def speed_worse(v, rv, unit, margin):
    """v beyond the margin on the wrong side of the reference rv (2 units of slack for small values)"""
    return v < rv * (1 - margin) - 2 if speed_rate(unit) else v > rv * (1 + margin) + 2


def speed_reference(arch):
    """the reference for a host of architecture arch: tests/ref/<ROM>/speed.txt's values without SPEED_HOST_ITEMS and
    tests/ref/<ROM>/speed-<arch>.txt's SPEED_HOST_ITEMS -> {item: (value, unit)}"""
    shared = speed_values(open(SPEED_REF, encoding='latin-1').read())
    host = speed_values(open(speed_ref_path(arch), encoding='latin-1').read())
    out = {k: v for k, v in shared.items() if k not in SPEED_HOST_ITEMS}
    out.update((k, v) for k, v in host.items() if k in SPEED_HOST_ITEMS)
    return out


def speed_macmode(args, d):
    """the speed set's second boot: HWProbe SPEED MACMODE on the largest Mac screen, 1152x870, with the Mac display's own
    monitor driver (monitor/install.py): the renderer in its modes of that size, 256 colours and HAM8; the Speed.txt"""
    d = os.path.join(d, 'macmode'); os.makedirs(d, exist_ok=True)
    hdf = prep_hdf(args, d, [(os.path.join(OUT, 'hwp', 'HWProbe'), 'c/HWProbe')], ['MakeDir S:Probe', 'Run >NIL: HWProbe SPEED MACMODE'])
    sh(PY + [os.path.join(BOOT, 'monitor', 'install.py'), hdf])
    sargs = ['-kernel', os.path.join(OUT, 'vecs.elf'), '-g', '1152x870x8'] + (['-icount', SPEED_ICOUNT] if SPEED_ICOUNT else [])
    with Q.Qemu('speed-macmode', d, sargs + scsi(0, boot_img()) + scsi(1, hdf, snapshot=False), bios=False, console='A') as q:
        check(q.wait_log(r'\[hwp\] SPEED done', 900), 'Not finished: HWProbe SPEED MACMODE (no "[hwp] SPEED done")')
        time.sleep(2)
        no_bad(q)
    p = os.path.join(d, 'Speed.txt')
    if os.path.exists(p): os.remove(p)
    subprocess.run([XDF, hdf, 'read', 's/Probe/Speed.txt', p], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    check(os.path.exists(p), 'Not written: S:Probe/Speed.txt (SPEED MACMODE)')
    os.remove(hdf)
    with open(p, encoding='latin-1') as f: text = f.read()
    n = [k for k in speed_values(text) if k.startswith('Renderer, MacChipset 1152 x 870, ')]
    check(len(n) == 6, 'Not 6: values of SPEED MACMODE (%s)' % n)
    return text


def t_speed(args, d):
    """HWProbe SPEED (bench/hwprobe/speed.c) on the -kernel bench, from S:User-Startup through Run once
    the Workbench is quiet: tick, trapped writes, renderer per display mode, Mac.card, macscsi.device
    on a scratch disk at SCSI ID 2 (reads and writes), Paula mixer per level, Workbench window drag and
    drawer opening (the volume icon at 52,72 as in tests/ref/wb_bench), blitter, exceptions, flushes, VIA, the write
    forms (FORCE: all 15, each "right"), reads on VBR 0, the c2p frames (the shortcut's Mac screen as the program's own
    c2p gave it). qemu runs with
    -icount SPEED_ICOUNT. A second boot (speed_macmode) gives the renderer in the Mac display's own modes of 1152x870.
    Each value of both S:Probe/Speed.txt against tests/ref/<ROM>/speed.txt, SPEED_HOST_ITEMS against
    tests/ref/<ROM>/speed-<arch>.txt (speed_reference; <ROM>: cart/ks.rom's folder, REF_KS): a cost more than
    SPEED_MARGIN (15 %) above its reference, or a rate that far below, fails; out/tests/speed/compare.txt holds both columns"""
    qemu_now = PIN.qemu_build_id()
    check(SPEED_REF, 'Not compared: cart/ks.rom is not a ROM of tests/pins.py KS_ROMS (no references)')
    sname = ref_name(SPEED_REF)
    if not args.update_refs:                    # the reference's provenance, before the qemu run
        check(os.path.exists(SPEED_REF), 'Not compared: no reference %s (--update-refs)' % sname)
        head = speed_head(open(SPEED_REF, encoding='latin-1').read())
        check('qemu' in head, 'Not compared: %s names no qemu build (--update-refs)' % sname)
        check(head['qemu'] == qemu_now, 'Not comparable: %s from qemu %s, this run qemu %s (--update-refs)'
              % (sname, head['qemu'], qemu_now))
    hdf = prep_hdf(args, d, [(os.path.join(OUT, 'hwp', 'HWProbe'), 'c/HWProbe')],
                   ['MakeDir S:Probe', 'Run >NIL: HWProbe SPEED WRITE FORCE UNIT=2 ICON=52,72'])
    scratch = os.path.join(d, 'scratch.hda')
    with open(scratch, 'wb') as f: f.truncate(8 << 20)
    wav = os.path.join(d, 'speed.wav')
    sargs = ['-kernel', os.path.join(OUT, 'vecs.elf'), '-g', '640x480x8']
    if SPEED_ICOUNT: sargs += ['-icount', SPEED_ICOUNT]
    sargs += scsi(0, boot_img()) + scsi(1, hdf, snapshot=False) + scsi(2, scratch, snapshot=False)
    with Q.Qemu('speed', d, sargs, bios=False, console='A', audio_wav=wav) as q:
        check(q.wait_log(r'\[hwp\] SPEED done', 2400), 'Not finished: HWProbe SPEED (no "[hwp] SPEED done")')
        time.sleep(2)
        no_bad(q)
    os.remove(scratch)
    if os.path.exists(wav): os.remove(wav)
    mtext = speed_macmode(args, d)
    p = os.path.join(d, 'Speed.txt')
    if os.path.exists(p): os.remove(p)
    subprocess.run([XDF, hdf, 'read', 's/Probe/Speed.txt', p], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    check(os.path.exists(p), 'Not written: S:Probe/Speed.txt')
    text = open(p, encoding='latin-1').read()
    got = speed_values(text)
    check(got, 'Not found: values in S:Probe/Speed.txt')
    got.update(speed_values(mtext))
    # the write forms (FORCE: all 15): each one's bytes as expected
    forms = [l for l in text.split('\n') if l.startswith('Write form, ')]
    wrong = [l for l in forms if ': right, ' not in l]
    check(len(forms) == 15 and not wrong, 'Write forms: %d of 15 right%s' % (len(forms) - len(wrong), ('; ' + wrong[0]) if wrong else ''))
    # the c2p shortcut (HWProbe rnd_c2p; docs/cartridge.md "c2p shortcut"): every Mac screen row as the program's own c2p
    # gave it, for the call from user and from supervisor mode, with the planes holding a third picture that differs
    m = re.search(r'^c2p shortcut, Mac screen: (\d+) of (\d+) rows .*?, (\d+) of (\d+) \(supervisor call\), (\d+) of (\d+) rows apart', text, re.M)
    check(m and m.group(1) == m.group(2) and m.group(3) == m.group(4) and 2 * int(m.group(5)) > int(m.group(6)),
          'c2p shortcut: %s' % (m.group(0) if m else 'no "c2p shortcut, Mac screen" line'))
    # the trapped writes' sites since the start (tests/sites.py; a development build writes them)
    sl, nsites = SITES.site_list([text], open(os.path.join(BOOT, 'cart', 'ks.rom'), 'rb').read())
    with open(os.path.join(d, 'sites.txt'), 'w') as f: f.write(sl)
    if args.update_refs:
        os.makedirs(REF_KS, exist_ok=True)
        head = '# commit: %s\n# qemu: %s\n# Kickstart: %s\n' % (PIN.commit(), qemu_now, KS_NAME)     # before the files are rewritten
        line = lambda k: '%s: %d %s\n' % (k, got[k][0], got[k][1])
        with open(SPEED_REF, 'w') as f:
            f.write(head + ''.join(line(k) for k in got if k not in SPEED_HOST_ITEMS))
        with open(speed_ref_path(SPEED_ARCH), 'w') as f:         # this host's only, never the other's
            f.write(head + '# host: %s\n' % SPEED_ARCH + ''.join(line(k) for k in got if k in SPEED_HOST_ITEMS))
        return 'reference stored in %s (%d values, %d of them for %s; qemu %s)' % (
            ref_name(REF_KS), len(got), len([k for k in got if k in SPEED_HOST_ITEMS]), SPEED_ARCH, qemu_now)
    # this host's file, after Speed.txt is read: a run that fails here still leaves it in out/tests/speed
    apath = speed_ref_path(SPEED_ARCH)
    aname = ref_name(apath)
    check(os.path.exists(apath), 'Not compared: no reference %s' % aname)
    ahead = speed_head(open(apath, encoding='latin-1').read())
    check('qemu' in ahead, 'Not compared: %s names no qemu build (--update-refs)' % aname)
    check(ahead['qemu'] == qemu_now, 'Not comparable: %s from qemu %s, this run qemu %s (--update-refs)'
          % (aname, ahead['qemu'], qemu_now))
    ref = speed_reference(SPEED_ARCH)
    slow, rows = [], []
    for k in [k for k in got if k in ref] + [k for k in ref if k not in got]:   # in this run's order
        rv, unit = ref[k]
        v = got.get(k, (None,))[0]
        bad = v is None or speed_worse(v, rv, unit, SPEED_MARGIN)
        rows.append('%-60s %10d %10s  %s%s' % (k, rv, '-' if v is None else v, unit, '  <-' if bad else ''))
        if bad: slow.append('%s %s (reference %d %s)' % (k, 'not measured' if v is None else v, rv, unit))
    with open(os.path.join(d, 'compare.txt'), 'w') as f:
        f.write('host: %s\nreference: %s commit %s, qemu %s; %s (%s) commit %s, qemu %s, host %s\n'
                'this run:  commit %s, qemu %s, Kickstart %s\n\n' % (SPEED_ARCH, sname, head.get('commit', '?'), head['qemu'], aname,
                ', '.join(SPEED_HOST_ITEMS), ahead.get('commit', '?'), ahead['qemu'], ahead.get('host', '?'),
                PIN.commit(), qemu_now, KS_NAME))
        f.write('%-60s %10s %10s\n' % ('item', 'reference', 'this run') + '\n'.join(rows) + '\n')
    check(not slow, 'Slower or missing: %d of %d value(s) beyond %d %%: %s' % (len(slow), len(ref), round(SPEED_MARGIN * 100), '; '.join(slow[:3])))
    return '%d values within %d %% of %s and %s; %d trap sites (sites.txt)' % (len(ref), round(SPEED_MARGIN * 100), sname, aname, nsites)


RAM_REF = os.path.join(REF_KS, 'ram.txt') if REF_KS else None    # cart/ks.rom's (KS_NAME)
RAM_RUNS = 3              # runs per image with --update-refs: their spread (largest - smallest) is the tolerance
RAM_ITEMS = ('free chip', 'free fast', 'largest fast')
RAM_FREE = re.compile(r'Free: chip (\d+) \(largest (\d+)\), fast (\d+) \(largest (\d+)\), total (\d+)')   # strings.c S_OS_AVAIL
RAM_SETTLE = 20           # seconds from the Workbench process to the measurement (cart/bootlog.c ends 10-12 s after it)
# the images (docs/tests.md "ramfree"): the Mac ROM path (single image as wb_rom), the -kernel bench (as wb_bench),
# RELEASE=1 (as release), the AROS ROM (as aros), the Mac ROM path with the filesystem for CD-ROMs and Mac volumes
# (cdfs/install.py, diskimage/install.py: L:MacFileSystem on CD0, MAC0-MAC3 and ICD0)
RAM_IMAGES = ('rom', 'bench', 'release', 'aros', 'macfs')


RECORDS = ('; program records of the records test (tests/run.py t_records)\n'
           'Turrican2.slave   Display Updates=Every Second Frame, Paula=Maximum ; a comment\n'
           '"Lotus Turbo.slave" Chip Set=ECS, MOVE16=Disabled\n'
           'vbrtest  paula = disabled,  display   updates=every frame, chip set=ocs, move16=disabled\r\n'
           'Speedball.slave Display Updates=Every Third Frame\n'
           'rectest Display Updates=Every Second Frame, Paula=Maximum, Chip Set=OCS, Joystick Layer=Enabled\n'
           'reclong Paula=Standard, joystick layout=1 button, MOVE16=Disabled\n'
           'recl2 Paula=Disabled, Joystick Layer=Enabled\n')
RECORDS_WANT = ['Line 2: Turrican2.slave Display Updates=Every Second Frame, Paula=Maximum',
                'Line 3: "Lotus Turbo.slave" Chip Set=ECS, MOVE16=Disabled',
                'Line 4: vbrtest Paula=Disabled, Display Updates=Every Frame, Chip Set=OCS, MOVE16=Disabled',
                'Line 6: rectest Display Updates=Every Second Frame, Paula=Maximum, Chip Set=OCS, Joystick Layer=Enabled',
                'Line 7: reclong Paula=Standard, Joystick Layout=1 Button, MOVE16=Disabled',
                'Line 8: recl2 Paula=Disabled, Joystick Layer=Enabled']
# the second ENV:Records: a record with a c2p routine (C2P=, Breathless AGA's: docs/bootmenu.md "Program records"), as
# HWProbe RECORDS writes it back, and a record the Workbench start below takes
RECORDS2 = ['Other.slave Paula=Disabled, C2P=48E73F3E45FA048A2F08202A00542C7A04E04EAEFEC2204A2468001808280000 chunky:@24 '
            'planes:(a0) depth:8 size:320x200 planerow:40 records:3 context:pc+$490 width:@32<<4 rows:@36 offset:@64 '
            'wide:@23&1 tall:@23&2 displaced:4',
            'rectwb Display Updates=Every Second Frame, Joystick Layout=2 Buttons']
# the takeover (cart/vbr.c rec_take): the cells bench/vbrtest reads (Display Updates, Paula, Chip Set, MOVE16) at the
# -kernel bench's boot (render_div 1, Paula Minimum, the AGA build, MOVE16 on) and with each record: its start under the
# OS (rec_cmd_start, without the Chip Set) before, the whole record during VBR 0, the start's again after the return
RECORDS_BOOT = [1, 1, 2, 0]
RECORDS_TAKE = [('WHDLoad Turrican2.Slave PRELOAD NoVBRMove', 'y', 'Turrican2.Slave', 2, 2, [2, 3, 2, 0], [2, 3, 2, 0]),
                ('vbrtest', 'n', 'vbrtest', 4, 4, [1, 0, 0, 1], [1, 0, 2, 1])]
VBRTEST_CELLS = r'\[vbrtest\] cells before (\w+) (\w+) (\w+) (\w+), during (\w+) (\w+) (\w+) (\w+), after (\w+) (\w+) (\w+) (\w+)'
# a program's start under the OS (cart/vbr.c rec_cmd_start, rec_task_start): bench/rectest under the names of
# RECORDS's lines 6-8, of RECORDS2's rectwb (SYS:WBStartup, started by Workbench) and two with no record (recnone,
# recwatch, recwatch2); its cells: Display Updates, Paula, Chip Set, MOVE16, Joystick Layer, Joystick Layout. Each run's
# start line (the cells it sees while it runs, with recnone the cells after the one before it ended), and the
# background watchers' changes while two programs overlap (recwatch: reclong started first and ending first, recl2 after
# it; its 4 changes) and while rectwb runs (recwatch2: 2 changes)
RT_BOOT = [1, 1, 2, 0, 0, 2]
RT_A = [2, 3, 2, 0, 1, 2]              # rectest: its record without the Chip Set
RT_L = [1, 2, 2, 1, 0, 0]              # reclong
RT_AL = [2, 3, 2, 1, 1, 0]             # rectest over reclong
RT_LL2 = [1, 0, 2, 1, 1, 0]            # recl2 over reclong
RT_L2 = [1, 0, 2, 0, 1, 2]             # recl2 once reclong ended
RT_W = [2, 1, 2, 0, 0, 1]              # rectwb from Workbench
RT_US = ['recnone', 'rectest', 'recnone', 'Run >NIL: reclong 4', 'Wait 1', 'rectest', 'recnone', 'Wait 5', 'recnone',
         'Run >NIL: recwatch w 4', 'Wait 1', 'Run >NIL: reclong 3', 'Wait 1', 'Run >NIL: recl2 6', 'Wait 10', 'recnone']
RT_STARTS = [('recnone', RT_BOOT), ('rectest', RT_A), ('recnone', RT_BOOT), ('reclong', RT_L), ('rectest', RT_AL),
             ('recnone', RT_L), ('recnone', RT_BOOT), ('reclong', RT_L), ('recl2', RT_LL2), ('recnone', RT_BOOT)]
RT_WATCH1 = [RT_L, RT_LL2, RT_L2, RT_BOOT]
RT_LINE = re.compile(r'\[rectest\] (\w+) (start|end|watch|cells)((?: \d+){6})\n')


def vbrtest_cells(m):
    """the cells of a "[vbrtest] cells" line: before, during VBR 0, after the return"""
    v = [int(x, 16) for x in m.groups()]
    return v[0:4], v[4:8], v[8:12]
RECORDS_BAD = 'Not taken: ENV:Records line 5 (unknown value "Every Third Frame" of Display Updates (Every Frame, Every Second Frame))'


def t_records(args, d):
    """program records (docs/bootmenu.md "Program records"): amiga/install.py puts C:LoadRecords on the test volume and
    its line into S:Startup-Sequence after the Assign of ENV:; ENVARC:Records with six records (a comment, a key in
    quotes, words in any case with runs of spaces, a CR LF line end) and a bad line; after the boot LoadRecords has
    named the bad line on the extension's console and HWProbe RECORDS lists the six as written; then from
    S:User-Startup a program's start under the OS (cart/vbr.c rec_cmd_start): bench/rectest under the keys of records
    and under names without one, from the Shell in turn and side by side (Run): each sees its record's settings but
    the Chip Set while it runs, the one started last winning, and the values before come back as each ends (RT_*);
    the takeover (cart/vbr.c rec_take): bench/vbrtest as C:WHDLoad with a Slave name that has a record (its MOVEC
    rerouted, VBR 0 virtual) and as C:vbrtest, the command name of a record (VBR 0 for the CPU, found by the tick): the
    cells hold the start's values before, the record's during VBR 0 and the start's after the return, the boot's after
    the program ended, the console names each record applied and each return; then an ENV:Records of two records and
    LoadRecords again: HWProbe RECORDS lists them (the table replaced, the old one freed); then Workbench starts
    rectest as SYS:WBStartup/rectwb (exec AddTask: rec_task_start): it sees its record, a watcher started before sees
    the values come and go; Workbench, no [alert]/[exc]"""
    us = ['MakeDir S:Probe', 'HWProbe RECORDS QUIET'] + RT_US
    for c, *_ in RECORDS_TAKE: us += [c, 'recnone']
    us += ['Copy S:Records2 ENV:Records', 'C:LoadRecords',
           'HWProbe RECORDS TO=S:Probe/Records2.txt QUIET', 'Run >NIL: recwatch2 w 2', 'HWProbe ECHO records done']
    rec = os.path.join(d, 'Records')
    with open(rec, 'w', newline='') as f: f.write(RECORDS)
    rec2 = os.path.join(d, 'Records2')
    with open(rec2, 'w', newline='') as f: f.write(''.join(l + '\n' for l in RECORDS2))
    rt = os.path.join(OUT, 'rectest')
    hdf = prep_hdf(args, d, [(os.path.join(OUT, 'hwp', 'HWProbe'), 'c/HWProbe'), (rec, 'prefs/env-archive/Records'), (rec2, 's/Records2'),
                             (os.path.join(OUT, 'vbrtest'), 'c/WHDLoad'), (os.path.join(OUT, 'vbrtest'), 'c/vbrtest')]
                   + [(rt, 'c/' + n) for n in ('rectest', 'recnone', 'reclong', 'recl2', 'recwatch', 'recwatch2')]
                   + [(rt, 'WBStartup/rectwb')], us)
    icon = os.path.join(d, 'rectwb.info')
    sh([XDF, hdf, 'read', 'Utilities/Clock.info', icon])      # a tool icon (Workbench 3.1's Clock)
    sh([XDF, hdf, 'write', icon, 'WBStartup/rectwb.info'])
    sh(PY + [os.path.join(BOOT, 'amiga', 'install.py'), hdf])
    ss = os.path.join(d, 'Startup-Sequence')
    sh([XDF, hdf, 'read', 's/Startup-Sequence', ss])
    lines = [l.strip() for l in open(ss, encoding='latin-1')]
    check(lines.count('C:LoadRecords') == 1, 'Not once: the C:LoadRecords line in S:Startup-Sequence (%d)' % lines.count('C:LoadRecords'))
    at = lines.index('C:LoadRecords')
    check(at > 0 and lines[at - 1].lower().startswith('assign >nil: env:'), 'Not after the Assign of ENV:: C:LoadRecords (after %r)' % lines[at - 1])
    qargs = bench_args(hdf)[:4] + scsi(0, boot_img()) + scsi(1, hdf, snapshot=False)
    with Q.Qemu('records', d, qargs, bios=False, console='A') as q:
        check(q.wait_log(r'records done', 240), 'Not run: S:User-Startup of the records test (no "records done")')
        check(q.wait_log(r'SetSwitch on', 60), 'Not reached: Workbench (no "SetSwitch on")')
        check(q.wait_log(r'\[rectest\] rectwb end', 60), 'Not run: SYS:WBStartup/rectwb (no "[rectest] rectwb end")')
        check(q.wait_log(r'\[rectest\] recwatch2 end', 60), 'Not ended: recwatch2 (no "[rectest] recwatch2 end")')
        time.sleep(5)                          # the FFS writes its buffers back
        no_bad(q)
        log = q.log('A')
    check(RECORDS_BAD in log, 'Not named on the console: the bad line (%r)' % RECORDS_BAD)
    # a program's start under the OS
    rl = [(m.group(1), m.group(2), [int(x) for x in m.group(3).split()]) for m in RT_LINE.finditer(log)]
    starts = [(n, v) for n, w, v in rl if w == 'start' and n != 'rectwb']
    want = RT_STARTS + [x for c, *_ in RECORDS_TAKE for x in [('recnone', RT_BOOT)]]
    check(starts == want, 'Not as expected: the cells rectest saw at its starts (%s, want %s)' % (starts, want))
    w1 = [v for n, w, v in rl if n == 'recwatch']
    check(w1 == [RT_BOOT] + RT_WATCH1 + [RT_BOOT],
          'Not as expected: the cells recwatch saw while reclong and recl2 ran (%s, want %s)' % (w1, [RT_BOOT] + RT_WATCH1 + [RT_BOOT]))
    w2 = [v for n, w, v in rl if n == 'recwatch2']
    wb = [(w, v) for n, w, v in rl if n == 'rectwb']
    check(wb == [('start', RT_W), ('end', RT_W)], 'Not its record\'s: the cells rectwb saw from Workbench (%s, want %s)' % (wb, RT_W))
    check(w2 == [RT_BOOT, RT_W, RT_BOOT, RT_BOOT],
          'Not as expected: the cells recwatch2 saw while rectwb ran from Workbench (%s, want %s)' % (w2, [RT_BOOT, RT_W, RT_BOOT, RT_BOOT]))
    for key, line, n, how in [('rectest', 6, 3, 'command'), ('reclong', 7, 3, 'command'), ('recl2', 8, 2, 'command'),
                              ('rectwb', 2, 2, 'task')]:
        said = "[vecs] program record %s (ENV:Records line %d): %d settings at the %s's start" % (key, line, n, how)
        check(said in log, 'Not on the console: %r' % said)
    # the takeover
    runs = list(re.finditer(r'\[vbrtest\] VBR read 0: \w, trap on a page-0 stack: \w, MOVEC rerouted: (\w)', log))
    cells = [vbrtest_cells(m) for m in re.finditer(VBRTEST_CELLS, log)]
    check(len(runs) == len(RECORDS_TAKE) and len(cells) == len(RECORDS_TAKE),
          'Not run: vbrtest %d times (%d results, %d cell lines)' % (len(RECORDS_TAKE), len(runs), len(cells)))
    took = []
    for (cmd, rer, key, line, n, want, start), m, (before, during, after) in zip(RECORDS_TAKE, runs, cells):
        check(m.group(1) == rer, 'Not %s: the MOVEC to VBR of "%s"' % ('rerouted' if rer == 'y' else 'left to the CPU', cmd))
        check(before == start, 'Not the start\'s: the cells before "%s" (%s, want %s)' % (cmd, before, start))
        check(during == want, 'Not the record\'s: the cells during VBR 0 of "%s" (%s, want %s)' % (cmd, during, want))
        check(after == start, 'Not the start\'s again: the cells after the return of "%s" (%s, want %s)' % (cmd, after, start))
        said = '[vecs] program record %s (ENV:Records line %d): %d settings at the takeover' % (key, line, n)
        check(said in log, 'Not on the console: %r' % said)
        took.append('%s %s' % (key, '/'.join(map(str, during))))
    check(log.count("[vecs] program record: the values before the takeover back at the return") == len(RECORDS_TAKE),
          'Not %d: "the values before the takeover back" lines on the console' % len(RECORDS_TAKE))
    check(log.count('Not taken: ENV:Records') == 1, 'Not one: "Not taken" lines on the console (%d)' % log.count('Not taken: ENV:Records'))
    rep = {}
    for n in ('Records.txt', 'Records2.txt'):
        p = os.path.join(d, n)
        sh([XDF, hdf, 'read', 's/Probe/' + n, p])
        rep[n] = [l.rstrip('\n') for l in open(p, encoding='latin-1')]
    r1, r2 = rep['Records.txt'], rep['Records2.txt']
    check(any(re.match(r'Table at \$[0-9A-F]{8}, version 2: 6 records from 8 lines, 1 line not taken$', l) for l in r1),
          'Not listed: 6 records from 8 lines, 1 not taken (S:Probe/Records.txt: %s)' % ' | '.join(r1[-5:]))
    got = [l for l in r1 if l.startswith('Line ')]
    check(got == RECORDS_WANT, 'Not as written: the records (%s)' % ' | '.join(got))
    check(any(re.match(r'Table at \$[0-9A-F]{8}, version 2: 2 records from 2 lines, 0 lines not taken$', l) for l in r2),
          'Not replaced: the table after the second LoadRecords (S:Probe/Records2.txt: %s)' % ' | '.join(r2[-3:]))
    check([l for l in r2 if l.startswith('Line ')] == ['Line %d: %s' % (i + 1, r) for i, r in enumerate(RECORDS2)],
          'Not listed: the second table\'s records (%s)' % ' | '.join(r2[-3:]))
    lr = open(os.path.join(OUT, 'LoadRecords'), 'rb').read()
    check(not re.search(b'aosmac|aos68kmac', lr.lower()), 'Found: "aos68kmac" or "aosmac" in C:LoadRecords')
    os.remove(hdf)
    return ('6 records listed as written, the bad line named (line 5); at a program\'s start under the OS the record '
            'without the Chip Set, the latest started winning (rectest over reclong %s, recl2 over reclong %s), the '
            'values before back as each ends, from Workbench rectwb %s; at the takeover %s (cells Display Updates/Paula/'
            'Chip Set/MOVE16), the start\'s after each return, the boot\'s %s after each program; the table replaced by a '
            'second run' % ('/'.join(map(str, RT_AL)), '/'.join(map(str, RT_LL2)), '/'.join(map(str, RT_W)),
                            ', '.join(took), '/'.join(map(str, RECORDS_BOOT))))


def hunk_mem(path):
    """the memory LoadSeg takes for an AmigaDOS load file (dos/doshunks.h HUNK_HEADER $3F3): per hunk its size plus 8
    bytes (length and next-segment BPTR), rounded up to exec's 8-byte steps (HWProbe 283,900 -> 284,508 bytes of code
    took 608 bytes more in ramfree)"""
    b = open(path, 'rb').read()
    check(struct.unpack('>I', b[:4])[0] == 0x3F3, 'Not a load file: %s' % path)
    i = 4
    while True:                                  # resident library names
        n, = struct.unpack('>I', b[i:i + 4]); i += 4
        if not n: break
        i += 4 * n
    first, last = struct.unpack('>II', b[i + 4:i + 12]); i += 12
    total = 0
    for k in range(last - first + 1):
        v, = struct.unpack('>I', b[i:i + 4]); i += 4
        if v >> 30 == 3: i += 4
        total += ((v & 0x3FFFFFFF) * 4 + 8 + 7) & ~7
    return total


def ram_run(args, d, image):
    """one boot of the image to its desktop; S:RamFree (Run from S:User-Startup) waits for the process "Workbench"
    (HWProbe WAITTASK; under the AROS ROM the Workbook's process has that name too), RAM_SETTLE s more, then HWProbe
    SYSTEM and SOFTWARE (S:Probe/System.txt: memory lists and AvailMem, strings.c S_OS_AVAIL; Software.txt:
    fragmentation, residents) and "ramfree done" on the extension's console (HWProbe ECHO; development builds) and on
    SER: (the release build; under the AROS ROM SER: does not reach qemu's serial port); returns the values"""
    os.makedirs(d, exist_ok=True)
    script = os.path.join(d, 'RamFree')
    with open(script, 'w') as f:
        f.write('HWProbe WAITTASK Workbench\nWait %d\nHWProbe SYSTEM QUIET\nHWProbe SOFTWARE QUIET\n'
                'HWProbe ECHO ramfree done\nEcho >SER: "ramfree done"\n' % RAM_SETTLE)
    files = [(os.path.join(OUT, 'hwp', 'HWProbe'), 'c/HWProbe'), (script, 's/RamFree')]
    startup = ['MakeDir S:Probe', 'Run >NIL: Execute S:RamFree']
    single = image in ('rom', 'release', 'macfs')
    if image == 'release':
        img = release_image(args, d)
        us = os.path.join(d, 'User-Startup')
        with open(us, 'w') as f: f.write(''.join(l + '\n' for l in startup))
        write_amiga_files(img, files + [(us, 's/User-Startup')], d)
    else:
        hdf = prep_hdf(args, d, files, startup)
        if image == 'macfs':
            fs_install(hdf)
            sh([VENV_PY, '-I', os.path.join(BOOT, 'diskimage', 'install.py'), hdf])   # tarfile's filter: Python 3.12 and up
        if single:
            img = os.path.join(d, 'HD0_512-single.hda')
            sh(['make', '-s', '-C', BOOT, 'single', 'AMIGA_PART=' + hdf, 'SINGLE=' + img])
            chip_block(img)
            os.remove(hdf)
    if single:
        qargs, kw = scsi(0, img, snapshot=False), {}
    elif image == 'bench':
        qargs, kw = bench_args(hdf)[:4] + scsi(0, boot_img()) + scsi(1, hdf, snapshot=False), dict(bios=False, console='A')
    else:
        aros_build()
        qargs, kw = scsi(0, boot_img(os.path.join(OUT, 'aros'))) + scsi(1, hdf, snapshot=False), {}
    with Q.Qemu('ramfree-' + image, d, qargs, **kw) as q:
        if image == 'aros': aros_workbook(q, d)
        end = time.time() + 300
        while time.time() < end and q.alive() and 'ramfree done' not in q.log('A') + q.log('B'):
            time.sleep(1)
        check('ramfree done' in q.log('A') + q.log('B'), 'Not finished: S:RamFree on %s (no "ramfree done" on the serial port)' % image)
        time.sleep(5)                          # the FFS writes its buffers back
        no_bad(q)
    rep = {}
    for n in ('System.txt', 'Software.txt'):
        p = os.path.join(d, n)
        if os.path.exists(p): os.remove(p)
        if single: read_amiga_file(img, 's/Probe/' + n, p, d)
        else: subprocess.run([XDF, hdf, 'read', 's/Probe/' + n, p], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        check(os.path.exists(p), 'Not written: S:Probe/%s on %s' % (n, image))
        rep[n] = open(p, encoding='latin-1').read()
    m = RAM_FREE.search(rep['System.txt'])
    check(m, 'Not found: the free memory line in S:Probe/System.txt of %s' % image)
    os.remove(img if single else hdf)
    # free fast with HWProbe's own code added back (it lies in fast RAM while it measures), so a changed HWProbe
    # leaves the figure as it was; its 32 KB stack (rt.S STK) and the background shell stay counted
    return {'free chip': int(m.group(1)), 'free fast': int(m.group(3)) + hunk_mem(os.path.join(OUT, 'hwp', 'HWProbe')),
            'largest fast': int(m.group(4))}


def ram_reference():
    """tests/ref/<ROM>/ram.txt: '# mem: <MB>', then '<image> <item>: <value> <spread>' per line"""
    ref, mem = {}, None
    for l in open(RAM_REF, encoding='latin-1'):
        if l.startswith('# mem:'): mem = int(l.split(':')[1])
        m = re.match(r'(\w+) ([a-z ]+): (\d+) (\d+)$', l.strip())
        if m: ref[(m.group(1), m.group(2))] = (int(m.group(3)), int(m.group(4)))
    return ref, mem


def t_ramfree(args, d):
    """free RAM at the desktop of each image (RAM_IMAGES; ram_run): free chip, free fast (HWProbe's code added back)
    and the largest fast block (exec AvailMem) against tests/ref/<ROM>/ram.txt (cart/ks.rom's, REF_KS; the aros image's
    too, taken beside the ROM's): a value below its reference by more than the reference's spread
    fails (an image below boots again, at most RAM_RUNS boots, its largest values counting); --update-refs runs each
    image RAM_RUNS times and stores the smallest value and the spread;
    out/tests/ramfree/ram.txt holds every run's values and the reference"""
    runs = RAM_RUNS if args.update_refs else 1
    check(RAM_REF, 'Not compared: cart/ks.rom is not a ROM of tests/pins.py KS_ROMS (no references)')
    rname = ref_name(RAM_REF)
    if not args.update_refs:
        check(os.path.exists(RAM_REF), 'Not compared: no reference %s (--update-refs)' % rname)
        ref, mem = ram_reference()
        check(mem == Q.MEM, 'Not comparable: %s taken at %s MB, this run %d MB' % (rname, mem, Q.MEM))
        if CHIP:     # --chip: the references (taken with 2 MB of chip RAM) moved by the chip RAM added, which fast RAM gives,
            # and in fast RAM by the M-bit collector's growth above 2 MB (cart/vecs.c mb_alloc: a byte per 4 KB page and a
            # pointer per 256 KB of chip RAM; 576 bytes at 2 MB, 1120 at 4 MB)
            # The largest fast block: the fast RAM below $A00000 (from the end of chip RAM, 2 MB at least, less the block's
            # view in the low placement; memmap.h) is up bytes smaller, and the desktop's fast allocations that no longer
            # fit there come out of the largest block (at 8 MB 1 MB is left there: rom -1,295,696 bytes); the reference
            # less at most up
            up = max(CHIP - 2, 0) << 20
            grow = (up >> 12) + (up >> 18) * 4
            ref = {k: (v + ((CHIP - 2) << 20) * {'free chip': 1, 'free fast': -1}.get(k[1], 0) - (grow if k[1] == 'free fast' else 0)
                       - (up if k[1] == 'largest fast' else 0), sp)
                   for k, (v, sp) in ref.items()}
    got, again = {}, []
    for image in RAM_IMAGES:
        for k in range(runs):
            v = ram_run(args, os.path.join(d, '%s%d' % (image, k + 1)), image)
            for it in RAM_ITEMS: got.setdefault((image, it), []).append(v[it])
        # boots of one image differ now and then by 512 bytes of free fast RAM that stay taken (the allocation order at
        # the desktop: Software.txt fragmentation), which three reference runs may not show: an image with a value
        # below its reference boots again, at most RAM_RUNS boots, and its largest values count
        k = 1
        while not args.update_refs and k < RAM_RUNS and any(
                got[(image, it)][-1] < ref.get((image, it), (0, 0))[0] - ref.get((image, it), (0, 0))[1] for it in RAM_ITEMS):
            k += 1
            v = ram_run(args, os.path.join(d, '%s%d' % (image, k)), image)
            for it in RAM_ITEMS: got[(image, it)][-1] = max(got[(image, it)][-1], v[it])
            again.append(image)
    rows = []
    for key, vs in got.items():
        rows.append('%-8s %-13s %s' % (key[0], key[1], ' '.join('%10d' % v for v in vs)))
    if args.update_refs:
        os.makedirs(REF_KS, exist_ok=True)
        head = '# commit: %s\n# Kickstart: %s\n# mem: %d\n' % (PIN.commit(), KS_NAME, Q.MEM)     # before the file is rewritten
        with open(RAM_REF, 'w') as f:
            f.write(head + '# per image and item: the smallest value of %d runs and their spread (largest - smallest)\n' % runs)
            for key, vs in got.items():
                f.write('%s %s: %d %d\n' % (key[0], key[1], min(vs), max(vs) - min(vs)))
        with open(os.path.join(d, 'ram.txt'), 'w') as f: f.write('\n'.join(rows) + '\n')
        return 'reference stored in %s (%d images, %d runs each; free fast %s)' % (
            rname, len(RAM_IMAGES), runs, ', '.join('%s %d' % (i, min(got[(i, 'free fast')])) for i in RAM_IMAGES))
    less, out = [], []
    for key, vs in got.items():
        rv, spread = ref.get(key, (None, None))
        v = vs[0]
        bad = rv is None or v < rv - spread
        out.append('%-8s %-13s %10d %10s %+9s%s' % (key[0], key[1], v, '-' if rv is None else rv,
                   '' if rv is None else '%+d' % (v - rv), '  <-' if bad else ''))
        if bad: less.append('%s %s %d (reference %s, spread %s)' % (key[0], key[1], v, rv, spread))
    with open(os.path.join(d, 'ram.txt'), 'w') as f:
        f.write('%-8s %-13s %10s %10s %9s\n' % ('image', 'item', 'this run', 'reference', 'change') + '\n'.join(out) + '\n')
    check(not less, 'Less free RAM than %s: %s' % (rname, '; '.join(less[:3])))
    return 'free fast %s (bytes; change from %s %s)%s' % (
        ', '.join('%s %d' % (i, got[(i, 'free fast')][0]) for i in RAM_IMAGES), rname,
        ', '.join('%+d' % (got[(i, 'free fast')][0] - ref[(i, 'free fast')][0]) for i in RAM_IMAGES if (i, 'free fast') in ref),
        '; booted again: %s' % ', '.join(again) if again else '')


TESTS = [('wb_rom', 'rom', t_wb_rom), ('wb_bench', 'bench', t_wb_bench), ('menu', 'rom', t_menu), ('kickfile', 'rom', t_kickfile),
         ('sound', 'bench', t_sound), ('serial', 'rom', t_serial), ('joystick', 'bench', t_joystick),
         ('multiview', 'rom', t_multiview), ('chiponly', 'rom', t_chiponly), ('blitcheck', 'rom', t_blitcheck), ('vram512', 'rom', t_vram512), ('p96sprite', 'bench', t_p96sprite), ('reboot', 'rom', t_reboot), ('keptexec', 'rom', t_keptexec), ('sprites', 'bench', t_sprites), ('shres', 'bench', t_shres), ('ham', 'bench', t_ham), ('shrgfx', 'bench', t_shrgfx),
         ('release', 'rom', t_release), ('aosmac', 'rom', t_aosmac), ('romedit', 'rom', t_romedit), ('hwprobe', 'rom', t_hwprobe), ('pdmafault', 'rom', t_pdmafault), ('profile', 'rom', t_profile),
         ('crash', 'rom', t_crash), ('diag', 'rom', t_diag), ('snapshot', 'rom', t_snapshot),
         ('floppy', 'rom', t_floppy), ('fdmenu', 'rom', t_fdmenu), ('hdf', 'rom', t_hdf), ('folder', 'rom', t_folder), ('sysfolder', 'rom', t_sysfolder), ('macfolder', 'rom', t_macfolder), ('ghost', 'rom', t_ghost), ('auto', 'rom', t_auto),
         ('profiles', 'rom', t_profiles), ('paula', 'rom', t_paula),
         ('fpu', 'rom', t_fpu), ('traps', 'rom', t_traps),
         ('cpu', 'bench', t_cpu), ('cpumenu', 'rom', t_cpumenu), ('lib040', 'bench', t_lib040),
         ('midi', 'rom', t_midi), ('paulaser', 'rom', t_paulaser), ('seriallink', 'rom', t_seriallink), ('camd', 'rom', t_camd),
         ('print', 'rom', t_print), ('xfer', 'rom', t_xfer), ('slip', 'rom', t_slip),
         ('gui', 'rom', t_gui), ('media', 'rom', t_media), ('cdinstall', 'rom', t_cdinstall), ('cdgui', 'rom', t_cdgui), ('cdformat', 'rom', t_cdformat), ('extras', 'bench', t_extras),
         ('cdfs', 'bench', t_cdfs), ('macvol', 'bench', t_macvol), ('toolbox', 'bench', t_toolbox), ('cdchange', 'bench', t_cdchange), ('cdda', 'rom', t_cdda), ('akiko', 'rom', t_akiko), ('saga', 'rom', t_saga), ('netlog', 'bench', t_netlog), ('macether', 'bench', t_macether), ('daynaport', 'bench', t_daynaport),
         ('windows', 'bench', t_windows), ('dmahigh', 'bench', t_dmahigh), ('vbr0', 'bench', t_vbr0), ('savestate', 'bench', t_savestate), ('beam', 'bench', t_beam), ('monitors', 'bench', t_monitors), ('macmonitor', 'bench', t_macmonitor), ('copdma', 'bench', t_copdma), ('dispauto', 'bench', t_dispauto), ('eclock', 'bench', t_eclock), ('regs', 'bench', t_regs), ('adblost', 'bench', t_adblost), ('ntsc', 'bench', t_ntsc), ('speed', 'bench', t_speed),
         ('fullcheck', 'rom', t_fullcheck), ('validate', 'rom', t_validate), ('hwtest', 'rom', t_hwtest),
         ('aros', 'rom', t_aros), ('ramfree', 'rom', t_ramfree), ('records', 'bench', t_records),
         ('whdload', 'bench', t_whdload), ('whdload_wbs', 'bench', t_whdload_wbs)]



# the tests of --bed mame: the chips' own programmer's view, which MAME emulates apart from qemu
MAME_TESTS = [('bed', 'rom', t_bed)] + [t for t in TESTS if t[0] in ('beam', 'eclock', 'sound', 'paula', 'adblost', 'pdmafault', 'hwprobe')]


def main():
    ap = argparse.ArgumentParser(description='Builds and runs the qemu test suite.')
    ap.add_argument('--hdf', default=os.environ.get('TEST_HDF'))
    ap.add_argument('--advsp', default=os.environ.get('TEST_ADVSP'), help='ClassicWB ADVSP volume image (tests sysfolder, extras; copied, never modified)')
    ap.add_argument('--os39', default=os.environ.get('TEST_OS39'), help='OS 3.9 volume image (tests sysfolder, extras; copied, never modified)')
    ap.add_argument('--kept', default=os.environ.get('TEST_KEPT'), help='volume image of a system whose SetPatch puts an exec.library into RAM (test keptexec; copied, never modified)')
    ap.add_argument('-j', type=int, default=3)
    ap.add_argument('--only')
    ap.add_argument('--bed', choices=('qemu', 'mame'), default='qemu', help='the emulator (docs/tests.md "MAME\'s Quadra 800"); mame runs the tests of MAME_TESTS')
    ap.add_argument('--list', action='store_true')
    ap.add_argument('--no-build', action='store_true')
    ap.add_argument('--keep', action='store_true')
    ap.add_argument('--update-refs', action='store_true')
    ap.add_argument('--mem', type=int, help='RAM of every qemu run in MB (default 64)')
    ap.add_argument('--retries', type=int, default=1)
    ap.add_argument('--unpinned', action='store_true')
    ap.add_argument('--chip', type=int, choices=sorted(CHIP_CODES), help='chip RAM of every run in MB (default: Automatic, 2 MB)')
    args = ap.parse_args()
    if args.mem: Q.MEM = args.mem
    if args.chip and args.update_refs:
        print('Not started: references are taken with chip RAM Automatic (no --chip)'); return 2
    if args.chip:
        global CHIP
        CHIP = Q.CHIP = args.chip
    listed = TESTS
    if args.bed == 'mame':
        global TOUT
        listed, TOUT = MAME_TESTS, os.path.join(OUT, 'tests-mame')
        if args.update_refs or args.chip: print('Not started: --update-refs and --chip are for qemu'); return 2
    if args.list:
        for n, p, _ in listed: print('%-10s %s' % (n, p))
        return 0
    if not args.hdf or not os.path.exists(args.hdf):
        print('Not started: no Workbench volume image (--hdf or TEST_HDF)'); return 2
    tests = [t for t in listed if not args.only or t[0] in args.only.split(',')]
    # macOS: no idle sleep and no system sleep while the suite runs (docs/tests.md "Test suite": Host)
    if sys.platform == 'darwin' and shutil.which('caffeinate'):
        subprocess.Popen(['caffeinate', '-i', '-s', '-w', str(os.getpid())], stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    pinned = PIN.check_all(args.hdf, XDF, Q.QEMU, Q.AOS_QEMU, Q.MAC_ROM, bed=args.bed)
    pin_lines = ['pin %-4s %s%s' % ('BAD' if bad else 'ok', what, ': ' + '; '.join(bad) if bad else '') for what, bad in pinned]
    print('\n'.join(pin_lines), flush=True)
    os.makedirs(TOUT, exist_ok=True)
    with open(os.path.join(TOUT, 'pins.txt'), 'w') as f: f.write('\n'.join(pin_lines) + '\n')
    nbad = sum(1 for _, bad in pinned if bad)
    if nbad and (args.update_refs or not args.unpinned):
        print('Not started: %d pinned item(s) differ (tests/pins.py, docs/tests.md "Pinned versions")%s'
              % (nbad, '; references are stored only from a pinned run' if args.update_refs else '; --unpinned runs anyway'))
        return 2
    if not args.no_build:
        print('build: make all p96 macfs macfs-host audtest sertest paulaser serlink camdtest macmidi joytest reboot hwprobe crashtest fdhw fdtest floppy sprtest shrtest shrgfx agatest sagatest blitpat paulatest traptest cputest shutdown installer wintest dmahigh vbrtest regtest akitest rectest beamtest copdma dispauto eclocktest adbtest ntsctest p96swap p96ptr loadrecords macchipset montest sysfolder chkautoinc-test hfscat-test kickfile-test net cd32 extras')
        r = subprocess.run(['make', '-s', '-C', BOOT, '-j8', 'all', 'p96', 'macfs', 'macfs-host', 'toolboxfs', 'audtest', 'sertest', 'paulaser', 'serlink', 'camdtest', 'macmidi', 'joytest', 'reboot', 'hwprobe', 'crashtest', 'fdhw', 'fdtest', 'floppy', 'sprtest', 'shrtest', 'shrgfx', 'agatest', 'sagatest', 'blitpat', 'paulatest', 'traptest', 'cputest', 'shutdown', 'installer', 'wintest', 'dmahigh', 'vbrtest', 'regtest', 'akitest', 'rectest', 'beamtest', 'copdma', 'dispauto', 'eclocktest', 'adbtest', 'ntsctest', 'p96swap', 'p96ptr', 'loadrecords', 'macchipset', 'montest', 'sysfolder', 'chkautoinc-test', 'hfscat-test', 'kickfile-test', 'net', 'cd32', 'extras'],
                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        if r.returncode:
            print(r.stdout[-2000:]); print('Not built: make exit %d' % r.returncode); return 1
    results, lock = {}, threading.Lock()

    def stage2_seen(d):
        """a "[s2]" line in a serial log of the test (A.log or B.log, in d or a run's subfolder; tests that
        use port A for a host program have stage 2 in B.log only): the Mac ROM started the boot image; a test
        that stopped before qemu wrote any serial log is a failure too, not a start problem"""
        logs = [os.path.join(r, n) for r, _, fs in os.walk(d) for n in fs if n in ('A.log', 'B.log')]
        for p in logs:
            try:
                with open(p, encoding='latin-1') as f:
                    if '[s2]' in f.read(): return True
            except OSError:
                pass
        return not logs
    global SLOTS
    sem = SLOTS = threading.Semaphore(max(1, args.j))

    def run(name, path, fn):
        with sem:
            d = os.path.join(TOUT, name)
            if os.path.isdir(d): shutil.rmtree(d)
            os.makedirs(d)
            t0 = time.time()
            first = None
            for attempt in range(1 + max(0, args.retries)):
                try:
                    res = ('PASS', fn(args, d))
                except Fail as e:
                    res = ('FAIL', str(e))
                except Exception as e:
                    res = ('FAIL', 'Not completed: %s' % e)
                if res[0] == 'PASS' and CHIP and chip_seen(d):
                    res = ('FAIL', 'Not laid out with %d MB of chip RAM (--chip): %s' % (CHIP, '; '.join(chip_seen(d)[:3])))
                if res[0] == 'FAIL' and path == 'rom' and name not in ('release', 'aosmac', 'gui') and not stage2_seen(d):
                    res = ('START', 'Not started: no stage 2 line on the serial port (Mac ROM start; %s)' % res[1])
                if res[0] == 'PASS' or attempt == args.retries: break
                first = first or res[1]
                keep = d + '.run%d' % (attempt + 1)      # the failed run's logs and screens
                if os.path.isdir(keep): shutil.rmtree(keep)
                os.rename(d, keep); os.makedirs(d)
            if first:
                res = (res[0], '%s (run %d; first run: %s)' % (res[1], attempt + 1, first))
            if not args.keep:
                for f in os.listdir(d):
                    if f.endswith(('.hdf', '.hda')): os.remove(os.path.join(d, f))
            with lock:
                results[name] = (path, res[0], time.time() - t0, res[1])
                print('%-10s %s  %s' % (name, res[0], res[1]), flush=True)

    th = [threading.Thread(target=run, args=t) for t in tests]
    for t in th:
        t.start()
        time.sleep(3)                          # staggered qemu starts
    for t in th: t.join()
    lines = pin_lines + ['', '%-10s %-6s %-5s %6s  %s' % ('test', 'path', 'result', 'time', 'detail')]
    for n, _, _ in tests:
        p, r, s, det = results[n]
        lines.append('%-10s %-6s %-5s %5.0fs  %s' % (n, p, r, s, det))
    nfail = sum(1 for v in results.values() if v[1] == 'FAIL')
    nstart = sum(1 for v in results.values() if v[1] == 'START')
    lines.append('%d of %d passed' % (len(tests) - nfail - nstart, len(tests))
                 + (', %d not started (Mac ROM start)' % nstart if nstart else ''))
    print('\n' + '\n'.join(lines))
    os.makedirs(TOUT, exist_ok=True)
    with open(os.path.join(TOUT, 'summary.txt'), 'w') as f: f.write('\n'.join(lines) + '\n')
    return 1 if nfail or nstart else 0


if __name__ == '__main__':
    sys.exit(main())
