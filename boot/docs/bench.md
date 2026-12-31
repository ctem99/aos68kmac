# The qemu build, the test volume, the bench

Test suite: removed on 2026-12-24. A figure "of test <name>", or a file under tests/ or out/tests/, named in a document or a comment, belongs to that
suite. Its last state: the parent of the commit given by
`git log -1 --diff-filter=D --format=%h -- boot/tests/run.py`. Index: ../README.md.

## The qemu build

| Subject | Data |
|---|---|
| Version | qemu 11.1.2 with the patches of boot/qemupatches/; the change made: header of each patch |
| Build | `sh boot/qemupatches/build_qemu.sh`: fetch, check, patch, build |
| `JOBS=<n>` before the build command | limit of the compilers at once |
| Prefix as argument of the build command | build in another place, run with `QEMU=<prefix>/bin/qemu-system-m68k` |
| Start | boot/qemu.py; paths: AOS_QEMU, MAC_ROM |

Disk answers:

| Subject | Data |
|---|---|
| Without AOS_DISK_NS | time of the host |
| AOS_DISK_NS=<ns> in qemu's environment | each read and write answered that many ns of the guest's clock after the request (qemu-scsi-disk-guest-time.patch; there also AOS_DISK_VAR, AOS_DISK_SEED, AOS_DISK_LOG) |
| Use | measurements under `-icount` whose figures contain waits for the disk |
| One run | `disk_ns=` of class Qemu (diagnostics.md "Speed set") |
| Excluded | savevm; `-icount rr=record` and `rr=replay`: qemu names the reason and ends with 1 |

Differences from stock qemu, as programs of the guest see them:

| Subject | Patched, as on a 68040 | Stock qemu | Patch |
|---|---|---|---|
| PACK, UNPK | executed | taken for OR | qemu-m68k-pack-unpk.patch |
| Words $00C0-$00CF, $00D8-$00E7, $00FC-$00FF | vector 4 | qemu ends when it translates one | qemu-m68k-illegal-00c0.patch |
| Interrupt | trace bits cleared, mask set to the level of the interrupt | handler traced, level ORed to the mask | qemu-m68k-interrupt-sr.patch |
| STOP | ends at an interrupt above the mask | ends at any request, one below the mask too | qemu-m68k-stop.patch |
| Instructions written ahead in the running block | executed as written, as with the caches off | the old ones once | qemu-m68k-precise-smc.patch |
| FMOVE.P and other instructions with a packed decimal number | executed, as FSIN is; a 68040 takes vector 55 and leaves them to software | vector 55, without the data that the software needs: it comes back for ever | qemu-m68k-packed-decimal.patch |

ADB transceiver (qemu-adb-end-of-read.patch): polls for the next key or mouse reply only after the guest has ended the last read. A key pressed while
the processor is held up in a read is not lost.

Speed: qemu-tcg-code-map.patch and qemu-mutex-spin.patch.

| Condition | Data |
|---|---|
| Measurement | 2026-12-25, arm64 host, -icount shift=5,sleep=off |
| Programs | four games side by side, each from its saved start |
| Builds, in turn, three times each | without and with the five patches qemu-tcg-code-map.patch, qemu-mutex-spin.patch, qemu-tcg-full-buffer.patch, qemu-m68k-cpush.patch, qemu-icount-warp.patch |
| Load of the host | 1-minute load 54 to 263 |
| Figure compared | processor time of qemu (user and system); the wall time varies with the load |

| Program | Guest s | Processor s without | with | Median ratio | Wall s without | with |
|---|---|---|---|---|---|---|
| Ghouls 'n Ghosts | 43 | 49.6, 50.7, 50.6 | 14.3, 16.4, 15.7 | 3.2 | 147, 578, 537 | 38, 220, 139 |
| Chuck Rock 2 | 126 | 77.9, 81.2, 79.4 | 31.5, 34.8, 32.4 | 2.5 | 215, 952, 725 | 105, 492, 292 |
| Gunship | 240 | 71.5, 80.7, 75.7 | 47.5, 52.2, 52.3 | 1.5 | 196, 980, 720 | 242, 777, 490 |
| Turrican 2 | 69 | 12.9, 14.2, 13.0 | 9.3, 11.4, 10.5 | 1.2 | 61, 183, 207 | 25, 146, 86 |

Repeatability, with -icount sleep=off and qemu-icount-warp.patch: two runs from one saved start give the same pictures.

| Case | Runs that differed |
|---|---|
| Without qemu-icount-warp.patch, loaded host, Gunship up to its title, without the speed patches | 2 of 13 |
| Without qemu-icount-warp.patch, loaded host, Gunship up to its title, with the speed patches | 4 of 13 |
| With qemu-icount-warp.patch | 0 of 8; all marks of the runs in the table above equal |

Cause of the differences: the clock could be moved on before the instructions of a processor that had just stopped were counted. With that moment stretched to 200 and
1000 us the pictures stay the same with the patch and differ without it.

Starts that stand: without -icount the guest's clocks follow the host's, and a loaded host takes time from the guest's processor. With -icount
sleep=off the clocks follow the instructions, and the host's load has no effect.

| Sign | Value |
|---|---|
| up | console line `[vecs] aga line`, or `[vecs] frame` with bplcon0 8201 |
| stands | heartbeat with frame 0002ee or above and no such line |
| no result | qemu ended, or no heartbeat: the start is repeated |

- A start without -icount that stands is repeated under `-icount shift=5,sleep=off`. If it stands there too, the fault is the port's or the program's; if not, the time taken by the host is part of the cause.
- A program that stands after the start is judged by a run under -icount only.
- Evidence of a start that stands: log, `info registers` several times, `info via`, `memsave 0xdfc000 0x2000 "<file>"` (CIA-B's registers at $000 + $100 n, CIA-A's
  at $1001 + $100 n), `memsave 0xf00000 0x100000 "<file>"` (the cartridge's variables, addresses from vecs.elf). A file name in quotes: the monitor reads / as a division.

## Test volume

Installed from the six original Workbench disk images by scripts, not by hand, so that it can be made again byte for byte.

Built in a scratch folder <d> (xdftool and python of the amitools venv, one per host architecture: Makefile VENVPY):

    mkdir -p <d>/adfs   # amiga-wb31_{install,workbench,extras,storage,locale,fonts}.adf: links to the six ADFs
                        # Workbench v3.1 rev 40.42 (1994)(Commodore)(M10) [!]
    gunzip -c <pre-install image>.hdf.gz > <d>/pre.hdf   # not in this repository; see below
    xdftool <d>/wb31.hdf create size=350Mi + format WB31 ffs
    python -I tools/wb31_hdf_prep.py <d>/pre.hdf <d>/wb31.hdf
    python -I tools/wb31_hdf_install.py install <d>/adfs <d>/wb31.hdf <d>/manifest.json <d>/install.txt
    cp <d>/wb31.hdf <d>/wb31_p96.hdf && python3 -I boot/p96/install.py <d>/wb31_p96.hdf   # after make p96

| Program | Subject | Data |
|---|---|---|
| tools/wb31_hdf_prep.py, first | Files written to the formatted volume | Trashcan drawer, Trashcan.info, Storage.info: left by Format and the Installer, on no disk |
| | Source of their bytes | <pre-install image>: volume of an earlier Install3.1 run, taken before any disk was copied |
| tools/wb31_hdf_install.py | Procedure | hard disk path of Install3.1:Install/Install with the defaults: English, no printer drivers, no keymaps, NTSC monitor in Devs/Monitors |
| | Deviations | the whole Locale disk and the whole Storage disk copied |
| | Protection bits, dates, comments | those of the disk images |

Check values: `wb31_hdf_install.py verify`: 572 files, 92 directories, 3335024 bytes, all 571 manifest files equal; `xdftool fsck`: clean.

boot/cart/ks.rom: not in the repository, separate copy per checkout; without it the build uses the AROS ROM of wrapper/AROS, loaded by `python3 wrapper/wrapper.py aros --download`
(aros.md); $AOSMAC_AROS names another drawer, for several checkouts with one package.

## Bench

Startup image on qemu with the Quadra 800 ROM:

    qemu-system-m68k -M q800 -m 32 -bios "<Quadra 800 ROM F1ACAD13>" \
      -device scsi-hd,scsi-id=0,drive=hd0 -drive if=none,id=hd0,file=out/HD00_512.hda,format=raw,snapshot=on \
      -serial file:A.log -serial file:B.log -display cocoa,zoom-to-fit=on

The -kernel bench: `-kernel out/vecs.elf`, no Mac ROM, no boot settings.

| Subject | Data |
|---|---|
| Kickstart | in cart/ks.rom at the build |
| AROS ROM in its place | the start stands at $FE5646: the ROM waits there for CIA-A's TOD before the cartridge's tick runs. The waits are taken out by stage 2 alone (stage2.c aros_fix), which this start does not go through; the image starts with the AROS ROM |
| Startup disk | none known (handoff page word 23 is 0); its modules not loaded: no save states, no Akiko, no chunky plane, no Early Startup Control. What needs them is started from the Mac ROM with the image |

| Key of `-append` | Function | Default | Entry of the Early Startup Control on a Mac |
|---|---|---|---|
| `chipset=ocs`, `chipset=ecs`, `chipset=aga` | chip set presented (cart/vecs.c bootinfo) | that of the build | Chip Set |
| `chipram=1`, `2`, `4`, `8` | chip RAM in MB (cart/vecs.c kernel_layout); 2 MB, with a console line, when the size does not fit the RAM | 2 | Memory Options, Chip RAM |
| `p96mem=1`, `2`, `4`, `8` | MB of RAM for Picasso96 beside the video RAM; the frame buffer's size, rounded up to 512 KB, is added | none | Picasso96 Memory "+ n MB" (docs/p96.md) |

Several keys: separated by a space (`-append "chipset=ecs chipram=4"`).

## A second display

qemu's nubus-macfb: no declaration ROM, so the card is not found by the Mac ROM. Build of declaration ROMs, boot/bench/nubusrom/:

    make -C boot/bench/nubusrom     # boot/out/nubusrom.rom, boot/out/nubusrom-mdc8.rom

Arguments for a card in slot $C, added to the start in "Bench" above:

    -device nubus-macfb,id=fb2,slot=12,width=640,height=480,depth=8,romfile=out/nubusrom.rom

| File | Modes, 640x480 | Hardware id | Use |
|---|---|---|---|
| nubusrom.rom | 8 bits (mode $80), 32 bits (mode $81) | $7777 | |
| nubusrom-mdc8.rom | 8 bits | 25 | programs that select their method by the id; registers: those of nubus-macfb |

| Subject | Data |
|---|---|
| Driver | .Display_Video_Test; calls answered: Reset, SetMode, SetEntries, SetGamma, GrayPage, SetInterrupt, GetMode, GetBaseAddr |
| Main display with empty parameter RAM | the built-in display (console line `[s2] screen f9001000`); the card's driver is left unopened by the Mac ROM |
| Stage 2, after that | driver opened, deepest mode set: 32 bits with nubusrom.rom, 8 bits with nubusrom-mdc8.rom (console line `[s2] display: slot C`); the card's picture is black |
| Picture of the card | monitor command `screendump <file> fb2` |
| Hardware test (D held at the Mac startup) | item `Slot 12 declaration ROM CRC` |
| Not present | vertical blanking interrupt, gamma correction, second page |
