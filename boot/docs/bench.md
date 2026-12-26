# The qemu build, the test volume, the bench

Test suite: removed on 2026-12-24. A figure "of test <name>", or a file under tests/ or out/tests/, named in a document or a comment, belongs to that
suite. Its last state: the parent of the commit given by
`git log -1 --diff-filter=D --format=%h -- boot/tests/run.py`. Index: ../README.md.

## The qemu build

qemu 11.1.2 with the patches of boot/qemupatches/. `sh boot/qemupatches/build_qemu.sh` fetches, checks, patches and builds it; each patch's header
says what it changes. boot/qemu.py holds the paths (AOS_QEMU, MAC_ROM) and starts it. `JOBS=<n>` before the command limits the compilers at
once; a prefix as argument builds elsewhere, and `QEMU=<prefix>/bin/qemu-system-m68k` runs that one.

A disk answers in the host's time, unless AOS_DISK_NS=<ns> is in qemu's environment: then each read and write is answered that many ns of the
guest's clock after the request (qemu-scsi-disk-guest-time.patch, which also lists AOS_DISK_VAR, AOS_DISK_SEED and AOS_DISK_LOG). For a
measurement whose figures hold waits for the disk, under `-icount`; class Qemu sets it for one run with `disk_ns=` (diagnostics.md "Speed set").
Not together with savevm; with `-icount rr=record` or `rr=replay` qemu says why and ends with 1.

What a program sees: PACK and UNPK run as on a 68040 (qemu-m68k-pack-unpk.patch; stock qemu takes them for OR), and the ADB transceiver polls
for the next key or mouse reply only once the guest has ended the last read (qemu-adb-end-of-read.patch): a key pressed while the processor is held
up in a read is not lost. The words $00C0-$00CF, $00D8-$00E7 and $00FC-$00FF raise vector 4 as on a 68040 (qemu-m68k-illegal-00c0.patch; stock
qemu ends itself when it translates one). An interrupt clears the trace bits and sets the mask to its own level (qemu-m68k-interrupt-sr.patch;
stock qemu traces the handler and ORs the level to the mask).

Speed: qemu-tcg-code-map.patch and qemu-mutex-spin.patch. Measured on 2026-12-25 (arm64 host, -icount shift=5,sleep=off): four games side by side,
each from its saved start, the build without and the one with the five patches from qemu-tcg-code-map.patch on in turn, three times each. The host was
never quiet (1-minute load 54 to 263), so the processor time of qemu (user and system) is the figure to go by; the wall time swings with the load.

| Program | Guest s | Processor s without | with | Median ratio | Wall s without | with |
|---|---|---|---|---|---|---|
| Ghouls 'n Ghosts | 43 | 49.6, 50.7, 50.6 | 14.3, 16.4, 15.7 | 3.2 | 147, 578, 537 | 38, 220, 139 |
| Chuck Rock 2 | 126 | 77.9, 81.2, 79.4 | 31.5, 34.8, 32.4 | 2.5 | 215, 952, 725 | 105, 492, 292 |
| Gunship | 240 | 71.5, 80.7, 75.7 | 47.5, 52.2, 52.3 | 1.5 | 196, 980, 720 | 242, 777, 490 |
| Turrican 2 | 69 | 12.9, 14.2, 13.0 | 9.3, 11.4, 10.5 | 1.2 | 61, 183, 207 | 25, 146, 86 |

Repeatability: with -icount sleep=off two runs from one saved start give the same pictures. Without qemu-icount-warp.patch a loaded host broke that now
and then (Gunship up to its title: 2 of 13 runs differed without the speed patches, 4 of 13 with them), because the clock could be moved on before
the instructions of a processor that had just stopped were counted. With it 8 of 8 were equal, and so were all marks of the runs in the table; with the
moment in question stretched to 200 and 1000 us the pictures stay the same with the patch and differ without it.

## Test volume

Built in a scratch folder <d> (xdftool and python of the amitools venv, one per host architecture: Makefile VENVPY):

    mkdir -p <d>/adfs   # amiga-wb31_{install,workbench,extras,storage,locale,fonts}.adf: links to the six ADFs
                        # Workbench v3.1 rev 40.42 (1994)(Commodore)(M10) [!]
    gunzip -c <pre-install image>.hdf.gz > <d>/pre.hdf   # not in this repository; see below
    xdftool <d>/wb31.hdf create size=350Mi + format WB31 ffs
    python -I tools/wb31_hdf_prep.py <d>/pre.hdf <d>/wb31.hdf
    python -I tools/wb31_hdf_install.py install <d>/adfs <d>/wb31.hdf <d>/manifest.json <d>/install.txt
    cp <d>/wb31.hdf <d>/wb31_p96.hdf && python3 -I boot/p96/install.py <d>/wb31_p96.hdf   # after make p96

- tools/wb31_hdf_install.py follows the hard disk path of Install3.1:Install/Install with the defaults (English, no
  printer drivers, no keymaps, NTSC monitor in Devs/Monitors). Two deviations: the whole Locale disk and the whole
  Storage disk are copied. Protection bits, dates and comments are those of the disk images.
- tools/wb31_hdf_prep.py first puts on the formatted volume what Format and the Installer leave and no disk holds: the
  Trashcan drawer, Trashcan.info and Storage.info. Their bytes come from <pre-install image>, the volume of an
  earlier Install3.1 run, taken before any disk was copied.

Check: `wb31_hdf_install.py verify` gives 572 files, 92 directories, 3335024 bytes and matches all 571 manifest
files; `xdftool fsck` is clean. boot/cart/ks.rom is not in the repository; every checkout needs its own copy.

## Bench

The same image on qemu with the real ROM:

    qemu-system-m68k -M q800 -m 32 -bios "<Quadra 800 ROM F1ACAD13>" \
      -device scsi-hd,scsi-id=0,drive=hd0 -drive if=none,id=hd0,file=out/HD00_512.hda,format=raw,snapshot=on \
      -serial file:A.log -serial file:B.log -display cocoa

The -kernel bench (`-kernel out/vecs.elf`, no Mac ROM, no boot settings) needs a Kickstart in cart/ks.rom when it is built. With the
replacement ROM such a start stands at $FE5646: that ROM waits there for CIA-A's TOD before the cartridge's tick runs, and only stage 2, which this start does not
go through, takes the waits out (stage2.c aros_fix). Without a ROM of your own, start an image. The chip set presented is the
build's; `-append chipset=ocs`, `chipset=ecs` or `chipset=aga` presents that one (cart/vecs.c bootinfo), as
the Early Startup Control's Chip Set entry does on a Mac. `chipram=1`, `2`, `4` or `8` lays out that many MB of chip
RAM instead of 2 (cart/vecs.c kernel_layout; 2 MB when it does not fit the RAM, with a console line), as the
Memory Options' Chip RAM entry does; `p96mem=1`, `2`, `4` or `8` gives Picasso96 that many MB of RAM beside the video RAM
(the frame buffer's size rounded up to 512 KB added), as the Picasso96 Memory "+ n MB" entry does (docs/p96.md);
several keys are separated by a space (`-append "chipset=ecs chipram=4"`). No boot disk is known there
(handoff page word 23 is 0), so the modules of the boot disk are not loaded: no save states, no Akiko, no chunky
plane and no Early Startup Control; what needs them is started from the Mac ROM with the image.

## A second display

qemu's nubus-macfb has no declaration ROM of its own, so the Mac ROM does not see such a card. boot/bench/nubusrom/ builds one:

    make -C boot/bench/nubusrom     # boot/out/nubusrom.rom, boot/out/nubusrom-mdc8.rom

and these arguments, added to the start above, put the card into slot $C:

    -device nubus-macfb,id=fb2,slot=12,width=640,height=480,depth=8,romfile=out/nubusrom.rom

The card is 640x480 with 8 bits (mode $80) and 32 bits (mode $81), hardware id $7777; its driver, .Display_Video_Test, answers
Reset, SetMode, SetEntries, SetGamma, GrayPage, SetInterrupt, GetMode and GetBaseAddr. nubusrom-mdc8.rom offers 8 bits only and gives
the hardware id 25, for a program that chooses its way by the id: the registers are nubus-macfb's all the same. With empty
parameter RAM the Mac ROM keeps the built-in display as the main one (console line `[s2] screen f9001000`) and leaves the
card's driver unopened. The monitor command `screendump <file> fb2` takes the card's picture. The hardware test (D held at the Mac
startup) lists the ROM as `Slot 12 declaration ROM CRC`. Not there: a vertical blanking interrupt, gamma correction, a second page.
Stage 2 then opens it and sets the deepest mode, 32 bits with nubusrom.rom and 8 bits with nubusrom-mdc8.rom (console line
`[s2] display: slot C`), and the card's picture is black.
