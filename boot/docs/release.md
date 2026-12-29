# Release build, trace scan, releases

Index: ../README.md.

## Release build and trace scan

Commands: ../README.md "Release".

-DRELEASE:

| Subject | Effect |
|---|---|
| Diagnostic log calls of stage 2, the cartridge (vecs.c, chip.c, scsi.c, adb.c, cart/devices/, the Early Startup Control glue) and Mac.card | reduced to the evaluation of their arguments; no log text in the binaries |
| RTGINFO[8]/[9] (console entry points for Mac.card and the bench programs) | 0 |
| Kept | RomTag names and IDs, menu texts, device names |
| Mac boot blocks | standard file names (stage1.S) |
| RAM log | none: the ring is not linked (cart/link.ld BLOG_RING 0); its room is fast RAM with the cartridge's idle pages (memory.md "Memory layout"). Events, a ring of 1 KB of numbers, take its place in the crash records (diagnostics.md "Events") |

Every build: no project name on the Amiga side.

| Place | Name |
|---|---|
| RomTag of the cartridge | "machw" |
| Interrupt | "Mac devices" |
| Memory list | "Fast Memory" |
| Settings tag | "Boot settings (Early Startup Control)" |
| Partition and HFS volume (mkimage.py) | "AmigaOS", "AmigaOS Boot" |
| Partition types | AOS31_Payload, AOS31_FFS: unchanged, searched for by stage 1 and macscsi.device |
| Network block of S:User-Startup (net/install.py) | between ";BEGIN network" and ";END network"; the markers of earlier versions, ";BEGIN aosmac68k-net", are still replaced |

The wb_rom test finds "aos68kmac" or "aosmac" in its image after the boot only in the Mac boot blocks' development names (stage1.S).

Trace scan (scan.py):

| Subject | Data |
|---|---|
| Searched | raw bytes: all partitions, free blocks included |
| Words | scan_words.txt, case-insensitive |
| Allowed | a hit inside an entry of scan_allow.txt (required names, third-party text), no other |
| Form of both lists | one entry per line, no comments; `\0`: a NUL byte |
| Output per hit | offset, block, context |
| Result of a hit | the build fails |
| Release builds | scan what they produce (all, p96, single) |
| `make RELEASE=1 scan` | scan of out/release again; SCAN_EXTRA: further files |

## Image tool

`wrapper.py build` (../wrapper/wrapper.py): one bootable image from files supplied by the user and the compiled parts
(`make RELEASE=1 parts`, out/release/; `--parts`: another drawer):

    python3 -I wrapper/wrapper.py build [--kickstart <rom>] [--hdf <volume.hdf>] [--p96 <archive or drawer>]
                                      [--size <MB>] [--workbench <MB>] [--work <MB>] [--kickstarts <file>...]
                                      [--mac-rom <rom>] [--to <image or drawer>] [--replace] [--mac q800]

Further options: ../wrapper/README.md "Use".

| Option | Input | Without it |
|---|---|---|
| `--kickstart` | Kickstart image, accepted or refused by its contents (kickstarts.py base; ../wrapper/README.md "Inputs") | none: without it and without `--aros` refused. `AROS`: the AROS ROM of the package kept (aros.md) |
| `--hdf` | FFS or OFS volume image (DOS\0 to DOS\7), regardless of the AmigaOS on it. Refused: Rigid Disk Block image. Reader of the contents: volumes.py; the port's extras are fitted to them (../wrapper/README.md "What is read from a volume"). Access: copied, never written | no Workbench partition |
| `--p96` | Picasso96 2.0: LhA archive (wrapper/lzh.py: header levels 0-2, -lh0-, -lh4- to -lh7-, CRC-16 checked) or drawer (its Picasso96Install drawer or one above it); files: p96/install.py P96_FILES, rtg.library 40 | chip set display only |
| `--kickstarts` | files for Devs/Kickstarts (kickstarts.py); on the CD an extra (install.md "Extras") | none |
| `--size`, `--workbench`, `--work` | sizes of the partitions, by the rules of the installer (layout.py, after amiga/installer.c smallest_mb, default_mb, auto_sizes, fit_sizes, wrong) | ../wrapper/README.md "Inputs" |
| `--mac-rom` | Mac ROM. Check: stored checksum, the model's $F1ACAD13. Printed: the qemu command, the qemu version and the one patch the images need (../wrapper/README.md "qemu": qemu-m68k-movec-68040.patch, for the AROS ROM) | no command printed |

Contents of the image:

- Installed on the copy of the volume: ShutDown, Floppy and LoadRecords (amiga/install.py); MacFileSystem with its back ends MacFileSystem.hfsplus
  and .iso, CD0, MAC0-MAC3 (cdfs/install.py); with `--p96` Picasso96 2.0 and Mac.card (p96/install.py). Not installed: diskimage/install.py.
- Partitions: amivol.repack copies the volume file by file into one of the size, amivol.empty formats Work, layout.write_drive puts them behind the
  Macintosh part of mkimage.build_image with a map entry each.
- Dates: every date written on the AmigaOS partitions is the last-change date of the volume given (amivol.py fixed_dates). The same inputs give the same
  image apart from the dates of the HFS boot volume.
- Image: mkimage.build_image, as in `make single`.
- File name: default HD00_512.hda. BlueSCSI: HDxy_512.hda is SCSI ID x, LUN y, 512-byte sectors; file names over 64 characters are refused there
  (bluescsi.com/docs/Usage, 2026-12-11).
- Endings (../wrapper/formats.py): .hda, .img, .img.gz, .img.zip, .img.xz.

Run of the tool:

| Subject | Data |
|---|---|
| Writing | in a temporary drawer beside the image's place; renamed when whole |
| SIGTERM | end of the tool, temporary drawer removed (hosttool.py run) |
| Failure | one line naming the file missing or wrong; exit 1, usage errors 2 |
| Host programs | none: amitools for the volume, hfswrite.py for HFS, m68kdis.py for the Kickstart sites, lzh.py for LhA |

`wrapper.py qemu`: the qemu command for an existing image, or for an install CD with an empty disk. SCSI IDs: those in the file names, else CD 3 and
disk 0.

Window (`wrapper.py window`, ../wrapper/window.py): no checks separate from the tool's. Each field calls the tool's function for its file: wrapper.py
mac_rom, qemu_version; mkcd.py kickstart, picasso96, archives, installer_base; mkdisk.py for the volume images; kickstarts.collect. A refusal is
hosttool.Refused with the line printed by the command line. A build is a command of wrapper.py in a separate process group.

Packed tool (../wrapper/README.md "The packed tool"): ../tools/pack/pack.py packs wrapper.py, its start files, the modules, the parts
and amitools into one archive for every host system. No frozen executable; runs on the installed Python.

## Releases

Release builds: kept outside this repository.

| Release | Contents |
|---|---|
| v0.1 | boot path and takeover only |
| v0.2 | Kickstart 3.1 insert-disk screen |
| v0.3 | v0.2 with the serial give-up fix |
| v0.4 | Workbench 3.1 from a second SCSI disk (an HDF image as HD10_512.hda) |
