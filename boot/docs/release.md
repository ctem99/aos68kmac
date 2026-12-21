# Release build, trace scan, releases

What -DRELEASE removes and renames, the trace scan, the list of releases. Index: ../README.md.

## Release build and trace scan

Commands: ../README.md "Release".

- -DRELEASE: every diagnostic log call of stage 2, the cartridge (vecs.c, chip.c, scsi.c, adb.c,
  cart/devices/, the Early Startup Control glue) and Mac.card reduces to the evaluation of its
  arguments, so no log text is in the binaries; RTGINFO[8]/[9] (console entry points for Mac.card and
  the bench programs) are 0. Kept: RomTag names and IDs, menu texts, device names. The Mac boot
  blocks get the standard file names (stage1.S). No RAM log: the ring is not linked (cart/link.ld BLOG_RING 0),
  its 32 KB are fast RAM with the cartridge's idle pages (memory.md "Memory layout").
- Every build, not only -DRELEASE: no project name on the Amiga side (user, 2026-12-11): RomTag "machw"
  for the cartridge, "Mac devices" interrupt, "Fast Memory" memory list name, "Boot settings (Early
  Startup Control)" settings tag, partition and HFS volume names "AmigaOS" / "AmigaOS Boot" (mkimage.py;
  the partition types AOS31_Payload / AOS31_FFS stay, stage 1 and macscsi.device look for them), the
  network block of S:User-Startup between ";BEGIN network" and ";END network" (net/install.py; the
  markers of earlier versions, ";BEGIN aosmac68k-net", are still replaced). The wb_rom test finds no
  "aosmac" in its image after the boot but in the Mac boot blocks' development names (stage1.S).
- Trace scan: tests/scan.py searches raw bytes (all partitions, free blocks included) for the words of
  tests/scan_words.txt (case-insensitive) and allows a hit only inside an entry of
  tests/scan_allow.txt (required names, third-party text). Each hit is printed with offset, block and
  context; a hit fails the build. Release builds scan what they produce (all, p96, single);
  `make RELEASE=1 scan` scans out/release again (SCAN_EXTRA = more files). Both lists are plain
  lines without comments.

## Image tool

`aosmac build` (../aosmac/aosmac.py; PLAN.md "Preview release" steps 1 and 3) makes one bootable image from the
user's own files and the compiled parts (`make RELEASE=1 parts`, out/release/; --parts another drawer):

    python3 -I aosmac/aosmac.py build --kickstart <rom> --hdf <workbench.hdf> [--p96 <archive or drawer>]
                                      [--size <MB>] [--workbench <MB>] [--work <MB>] [--kickstarts <file>...]
                                      [--mac-rom <rom>] [--to <image or drawer>] [--mac q800]

- --kickstart: Kickstart 3.1 40.063 only, by its sha256 (aosmac.py KS_SHA256, one of tests/pins.py KS_ROMS); without it the
  AROS ROM of rom/aros (aros-rom.bin and aros-ext.bin, their LICENSE and NOTICE.md beside them).
- --hdf: an FFS or OFS volume image (DOS\0 to DOS\7; a Rigid Disk Block image is refused) with a Workbench 3.1
  System: Libs/version.library 40, C/LoadWB, S/Startup-Sequence, System/NoFastMem.info and
  Devs/DOSDrivers/PIPE.info (aosmac.py WB31_FILES, from the test volume). It is copied, never written.
- --p96: Picasso96 2.0 as its LhA archive (aosmac/lzh.py: header levels 0-2, -lh0-, -lh4- to -lh7-, CRC-16 checked)
  or a drawer (its Picasso96Install drawer or one above it); the files of p96/install.py P96_FILES, rtg.library 40.
  Without it the image has the chip set display only.
- The copy gets amiga/install.py's ShutDown, Floppy and LoadRecords, cdfs/install.py's MacFileSystem with its back ends MacFileSystem.hfsplus and .iso (CD0, MAC0-MAC3)
  and with --p96 p96/install.py's Picasso96 2.0 and Mac.card, without
  diskimage/install.py. Every date written on it is the volume's last-change date (amivol.py fixed_dates), so the
  same inputs give the same image apart from the HFS boot volume's dates (tests/imgcmp.py).
- --kickstarts: files for Devs/Kickstarts (kickstarts.py), on the CD an extra (install.md "Extras").
- --size, --workbench, --work: the partitions as the installer sizes them (layout.py, after amiga/installer.c smallest_mb, default_mb, auto_sizes, fit_sizes,
  wrong): amivol.repack copies the volume file by file into one of the size, amivol.empty formats Work, layout.write_drive puts them behind the Mac part of
  mkimage.build_image with a map entry each. All dates are the volume's last-change date.
- The image: mkimage.build_image, as `make single` makes it; default HD00_512.hda (BlueSCSI: HDxy_512.hda is SCSI ID
  x, LUN y, 512-byte sectors; file names over 64 characters are refused there: bluescsi.com/docs/Usage, 2026-12-11).
  --mac-rom: the ROM checked (stored checksum, the model's $F1ACAD13) and the qemu command printed, with the qemu
  version and the one patch the images need (../aosmac/README.md "qemu": qemu-m68k-movec-68040.patch, for the AROS ROM).
- The image is written in a temporary drawer beside its place and renamed when whole; SIGTERM ends the tool with that drawer removed
  (hosttool.py run). ../aosmac/formats.py: the endings .hda, .img, .img.gz, .img.zip, .img.xz.
- `aosmac qemu`: the command for an image that is there, or for an install CD with an empty disk (CD at SCSI ID 3, disk at 0).
- The window ../aosmac/aosmac68k.py holds no check of its own: each field calls the tool's function for that file (aosmac.py
  workbench, kickstart, picasso96, mac_rom, qemu_version; mkcd.py installer_base, system, kickstart, archives; kickstarts.collect), which raises
  hosttool.Refused with the line that the command line prints; the build is the tool's command in a process group of its own. Test gui.
- A failure is one line in LANGUAGE.md LR-06's form naming the file missing or wrong; exit 1 (usage errors 2).
- No host program: amitools for the volume, hfswrite.py for HFS, tests/m68kdis.py for the Kickstart sites, lzh.py
  for LhA (test aosmac runs it with PATH=/usr/bin:/bin).
- Executables (../aosmac/README.md "Executables"): ../aosmac/freeze.py freezes the tool, its modules, the parts and
  the AROS ROM into one file per system and architecture (PyInstaller 6.22.3, ../aosmac/aosmac.spec) in
  ../aosmac/dist, with the parts as aosmac-parts.zip; test aosmac runs one with AOSMAC=<executable>.

## Releases

Release builds are kept outside this repository.

- v0.1: boot path and takeover only.
- v0.2: Kickstart 3.1 insert-disk screen.
- v0.3: v0.2 plus the serial give-up fix.
- v0.4: Workbench 3.1 from a second SCSI disk (an HDF image as HD10_512.hda).
