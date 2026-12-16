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

## Releases

Release builds are kept outside this repository.

- v0.1: boot path and takeover only.
- v0.2: Kickstart 3.1 insert-disk screen.
- v0.3: v0.2 plus the serial give-up fix.
- v0.4: Workbench 3.1 from a second SCSI disk (an HDF image as HD10_512.hda).
