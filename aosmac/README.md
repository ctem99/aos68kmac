# aosmac: the image tool

`aosmac build` makes one bootable disk image of AmigaOS for a 68040 Macintosh (the Quadra 800) from the
user's own files: a Kickstart ROM image and, if wanted, a volume image with a system and Picasso96 2.0. The image
goes on a BlueSCSI card in the Mac, or runs in qemu's q800 machine with the Mac's own ROM. The tool takes no
Amiga or Apple file of its own: the ROMs and Workbench come from the user.

## Running it

From the source, the compiled parts first (boot/docs/release.md "Image tool"; needs m68k-elf-gcc and binutils:
boot/README.md), then the tool (Python 3.11 or later with amitools 0.10: boot/amivol.py):

    make -C boot RELEASE=1 parts
    python3 aosmac/aosmac.py build [--kickstart <rom>] [--hdf <volume.hdf>] [--p96 <archive or drawer>]
                                   [--size <MB>] [--workbench <MB>] [--work <MB>]
                                   [--kickstarts <file>...]
                                   [--mac-rom <rom> [--qemu <program>] [--script]]
                                   [--to <image or drawer>] [--scsi-id 0-6] [--format .hda|.img|.img.gz|.img.zip|.img.xz]
                                   [--mac q800] [--make-parts]
    python3 aosmac/aosmac.py qemu --mac-rom <rom> (<image> | --cd <install CD> [--disk <image>] [--disk-mb <MB>])
                                  [--qemu <program>] [--script] [--start]

`--make-parts` runs that make first, where the compiler is.

## aosmac68k, the window

    python3 aosmac/aosmac68k.py

aosmac68k builds a preinstalled hard drive (boot/mkdisk.py), as an image file or on a hard drive attached to this computer, and an installer CD
(boot/mkcd.py), and copies disks block by block (boot/blockcopy.py). It takes Python 3.11 or later with tkinter
and amitools 0.10. Under another Python it starts itself again under a python3.11 to python3.16 on PATH, or the amitools venv of
boot/amivol.py, that has both; without one it ends with a line that names what is not found.

- Preinstalled Hard Drive: made on this computer from any volume images, with the choices of the installer (boot/docs/install.md "Installation on the host").
  Installer CD: the ISO image that installs on hard drives.
  Either file serves a BlueSCSI and qemu alike: the bytes are the same, and only a BlueSCSI reads the SCSI ID out of the name.
- Above the tabs stand the kind of image and the Macintosh model, below them what is missing or wrong, the progress, and Build. The tabs, in the order of the work:

  | Tab | Contents |
  |---|---|
  | Volumes | the volume images, one list for both kinds of image; the Kickstart started from |
  | Partitions (not for an installer CD) | sizes, contents and names, the bar |
  | Compatibility | Picasso96, the archives, the additions of each partition (for an installer CD the installer has that choice) |
  | Kickstarts | the files for DEVS:Kickstarts |
  | Destination | an image file or a hard drive |
  | QEMU | Mac ROM, program, Start in QEMU |
  | Copy | disks copied block by block |

  A tab with something missing or wrong has a ! after its name, and a click on the message leads to the field that it names. Command-1 to Command-7 (Linux and
  Windows: Alt) lead to a tab, Control-Tab and Control-Shift-Tab to the next and the previous one. What was entered stays with another tab or kind of image.
- Macintosh model: the entries of aosmac.py MODELS. It sets the Mac ROM accepted and the qemu machine.
- Files: each is read when it is chosen. Below its field stands what it is, or why it is not accepted, in the words of the command line. An empty
  field shows what is accepted and its default. A Kickstart is shown with its version number. For a hard drive no file is needed.

  | Image | Fields without a default | Fields that may stay empty |
  |---|---|---|
  | Preinstalled Hard Drive | none | Kickstart (default: AROS ROM), Picasso96 and the archives (default: without the additions made from them), a volume image for each partition |
  | Installer CD | Kickstart, Picasso96, Additions, archives (boot/docs/install.md "Extras"), at least one volume image | none |

- Volume images: Files... adds images to the list, Up and Down set their order. The list shows what is read from each ("What is read from a volume" below), and
  below it stands what keeps one from starting with the Kickstart chosen. An installer CD has all of them, in their order, each called by the field Name, by
  default as its volume; its installer runs on a system made from the first one that has the files it needs, which the line beside Build names. On a hard drive
  an image gets a partition when it comes into the list, which goes with it.
- Partitions: any number, each with its contents, name and size in MB of 1,048,576 bytes. Contents: a volume image of the list, another one (Volume Image..., or
  Add Image... for one or more further partitions; they come into the list), Work or Mac, both empty for data, or nothing (not formatted). What is read from the volume image is shown for
  the partition selected, and the volume gives the partition its name. Boot
  marks the one that AmigaOS starts from. The proposal, the limits and the gadgets are the installer's (boot/docs/install.md "Installer", Sizes): each volume image
  with twice its files plus 100 MB, Work on the rest, all below 4 GB. New Partition, Delete Partition (the one selected, its number in bold), Use
  Entire Drive, Fit Sizes. The proposal follows the files until a partition is changed.
- A hard drive without a volume image: with empty partitions, or with none. The Kickstart starts and boots from a floppy disk, for example an install disk's ADF on a
  BlueSCSI (boot/docs/floppy.md "Disks at startup"). Without the floppy disk it shows its insert-disk picture; from an empty formatted partition (Work) AmigaDOS
  starts to its Shell.
- Compatibility: the additions of each volume that has a startup (S/Startup-Sequence), or of all of them at once: the essential ones are always installed, the recommended ones (*) chosen at the
  start. What is on a volume already and what an addition needs of it is found in its files. The line below them says what an addition is, what it needs, and why
  one cannot be chosen.
- Kickstarts: files for Devs/Kickstarts (`--kickstarts` below), with what is read from each; they are the addition Kickstart Files.
- Destination, Image File: drawer and name. The drawer may be the mounted SD card of a BlueSCSI. SCSI ID and format change the name.
  Hard Drive: one from the list ("Hard drives" below); its own size stands in place of the size set.
- Build: ghosted while something is not given or not accepted, with the reason beside it. The size of the image and the free space stand there before the
  build. The output of the tool is shown; Stop ends the build. The image takes its name when it is complete, so a build that failed or was ended leaves
  the drawer as it was. An existing file is replaced after a requester.
- Show File opens the image's drawer. Start in QEMU, with the Mac ROM and the QEMU program given, starts the image and saves the command as a script
  beside it; an installer CD gets an empty hard drive image of the size set, made beside it at the first start.

### Copy

The tab Copy copies disks block by block; nothing has to be built for it. Source: an image file (at first the one built last), raw or compressed, or a disk attached to this
computer (a SCSI disk in an adapter, a card, a CD, a mounted image). Destination: an attached hard drive or a mounted image, or, from a disk, a new image file,
whose ending says whether it is compressed. What was written is read back and compared.

- A destination smaller than the source is refused before the first block. On a larger one the rest stays as it is; an image of this
  project has its driver descriptor map and its last partition fitted to the hard drive, as far as 4 GB.
- The same on the command line: `python3 boot/blockcopy.py --list`, then `--from <file or disk> --to <disk or file> --identifier <identifier>`.

### Hard drives

- The list has whole external or removable disks and mounted images. Never in it: the disk that this computer starts from, the one with this project, the one that is read,
  the one with a file that is read, and a mounted image that cannot be written to.
- Identifier: brand and size, as HITACHI_10GB. The brand is the vendor that the drive reports, else the first word of its model, else DISK; for a mounted
  image the name of its file. The size is in decimal units, as on the drive's label. Two that would have the same one have the device's name
  added: HITACHI_10GB_disk5.
- Everything on the hard drive is erased. Build and Copy are ghosted until the identifier is typed into the field below the list, letter for letter. The field is
  empty at first, after each operation and after another selection.
- Its volumes are unmounted, and it is looked up again right before the first block: another disk in its place ends the operation. macOS asks for an
  administrator's password in a dialog of its own, for this operation alone.
- An operation that was ended or failed after the first block leaves the hard drive incomplete: the list and the message say so, with the block it happened at.
- Hard drives are read and written on macOS only.

Builds and copies are commands of the tools (boot/mkdisk.py, boot/mkcd.py, boot/blockcopy.py). The paths and partitions are kept in
~/Library/Application Support/aosmac68k/window.json (Linux: ~/.config/aosmac68k, Windows: %APPDATA%\aosmac68k; AOSMAC_SETTINGS names
another file); an identifier is not.

## Executables

`aosmac/freeze.py` freezes the tool with PyInstaller 6.22.3 (aosmac/aosmac.spec) into one executable file that holds
the Python it runs on, amitools 0.10, the tool's modules (aosmac.py and lzh.py, the LhA reader; from boot/ amivol.py,
mkimage.py, hfswrite.py, the HFS writer, fontgen.py, the install scripts, tests/kssites.py and tests/m68kdis.py), the
compiled parts and the AROS ROM with its LICENSE, NOTICE.md and ACKNOWLEDGEMENTS. It takes the options below; its
`--parts` default is the parts inside it. At each start it unpacks those files into a temporary drawer.

    make -C boot RELEASE=1 parts
    python3 -I aosmac/freeze.py --python <python>

`<python>` has pyinstaller==6.22.3 and amitools==0.10.0 installed (a venv). PyInstaller is not a cross-compiler: the
executable is for that Python's system and architecture, aosmac/dist/aosmac-macos-arm64, aosmac-macos-x86_64,
aosmac-linux-x86_64 or aosmac-windows-x86_64.exe, so an x86_64 Mac executable is frozen with an x86_64 Python (on an
arm64 Mac one run under Rosetta). From boot/out/release freeze.py also packs the parts as aosmac/dist/aosmac-parts.zip;
on a host without the m68k compiler `--parts aosmac-parts.zip` takes them from there.

The test of the source takes an executable instead (it then also compares the executable's image with the source's):

    cd boot && AOSMAC=../aosmac/dist/aosmac-macos-arm64 python3 -I tests/run.py --hdf <test volume> --only aosmac

The Linux and Windows executables (x86_64) are made by GitHub Actions: .github/workflows/aosmac.yml, run by hand
(Actions, "Run workflow") with the tag of a pre-release whose assets hold aosmac-parts.zip, frozen on a Mac with
the m68k compiler. Each job checks out the tag, takes Python 3.14, downloads the zip and runs aosmac/ci.sh: it
installs PyInstaller and amitools, runs freeze.py on the zip, then runs the executable on its help and on inputs it
refuses or takes with a note, made on the spot; the job uploads the executable to the same release. The Linux job's steps
run on a Mac in a linux/amd64 container of ubuntu:24.04 (the runner's system) with the runner's Python (the
actions/python-versions tarball, installed by its setup.sh) and binutils (boot/tests/linux_qemu.sh does so):

    bash aosmac/ci.sh <aosmac-parts.zip> aosmac-linux-x86_64

The test takes an image made by another build from the same files (the reference Kickstart, the wb31.hdf beside
the test volume, the Picasso96 drawer), checks it against its own drawer image and boots it instead:

    cd boot && AOSMAC_IMAGE=<image> python3 -I tests/run.py --hdf <test volume> --only aosmac

## Inputs

- `--kickstart`: a Kickstart image, decided by what is in the file, with the rules for a file of Devs/Kickstarts (boot/docs/bootmenu.md "Kickstart
  files": sizes, swapped bytes, encrypted with the rom.key in the same drawer, what is refused and why), and never by its release. One that the
  cartridge has no write tables for (boot/tests/kssites.py) is adapted in the same way (boot/kickstarts.py adapted) and noted: it is slower, since all its
  writes to the chips go through the MMU. What came up and what did not: analysis/kickstart-compare.md section 10. Without it the image boots the AROS ROM of boot/rom/aros (its licence in LICENSE and NOTICE.md there).
- `--hdf`: an FFS or OFS volume image (DosType DOS\0 to DOS\7, no Rigid Disk Block) with any system ("What is read from a volume" below). It is read, never written: the image gets a copy. Without it the hard drive has no Workbench partition: with
  `--size` or `--work` the empty partition Work, else none; the Kickstart boots from a floppy disk (boot/docs/floppy.md "Disks at startup").
- `--size`, `--workbench`, `--work`: MB of the hard drive, of the Workbench partition and of the empty partition Work. With one of them the volume
  is copied file by file into a partition of that size, and what is not given is proposed: a hard drive of 512 MB, Workbench with twice its files plus 100
  MB, Work on the rest (`--work 0`: none). Limits: boot/docs/install.md "Installer", Sizes. Without them the volume keeps its size and is the only
  partition; one that is no whole number of MB, or has no room for the port's files, gets a larger partition, with a note. The image's unused blocks are holes where the host's volume has them.
- `--p96`: Picasso96 2.0, its Aminet LhA archive or a drawer of its files. Without it the image has the chip set
  display only.
- `--kickstarts`: further Kickstart files for Devs/Kickstarts, where WHDLoad looks for them and the Mac can start from them (boot/docs/bootmenu.md "Kickstart files"): ROM images, their .RTB files (Aminet
  util/boot/skick346.lha), rom.key for encrypted images, drawers or LhA archives of them. A Kickstart is known by its sha256 and gets
  WHDLoad's name for it (boot/kickstarts.py KNOWN: kick34005.A500, kick40068.A1200 and so on); an .RTB file goes with the Kickstart whose
  checksum it holds. Any other keeps its file's name. One with its bytes swapped, or in a larger file, is copied as it is; an encrypted one without its
  rom.key is named and left out.
- `--mac-rom`: the Mac's ROM (the Quadra 800's: stored checksum $F1ACAD13). The image is built without it; with
  it the ROM is checked and the qemu command that runs the image is printed (below); `--script` writes it beside the image too.
- `--to`: the image file, or a drawer for HD00_512.hda; default HD00_512.hda in the current drawer. In a drawer `--scsi-id` gives the
  name's first digit and `--format` its ending. .hda and .img are the same bytes; .gz, .zip and .xz hold them compressed: such a file is
  unpacked before a BlueSCSI or qemu uses it.
- `--mac`: the Mac model; q800 (the Quadra 800) is the only one.
- `--parts`: the compiled parts; default boot/out/release.

## What is read from a volume

boot/volumes.py looks at each volume image. A file that cannot be read, or that is no OFS or FFS volume, is refused; nothing else is. Shown are the filesystem,
the volume's name, its size, the MB in use and the version number of its Libs/version.library. No rule goes by the name of a system:

| Found | What is done |
|---|---|
| no S/Startup-Sequence | note: no Workbench is started from it |
| version.library 46 or later, and later than the Kickstart | note with both versions: such a system is made for a Kickstart of its own version |
| no file in S that names DEVS:Monitors, or DEVS:DOSDrivers | note: the Mac display, or the CD-ROM drive and the Mac volumes, are not added at startup |
| no icon or printer driver that an addition makes another from | taken from another volume image given, else one of the port's own; the printer driver: that addition is left out, with a note |
| a drawer missing that an addition writes to | made |
| Picasso96 with Mac.card, and no `--p96` | its Mac.card is replaced by this build's |
| Picasso96 without Mac.card, and no `--p96` | note |
| links | note: they are not copied |
| the same volume name twice on a CD | a number after it; the volume whose own startup and settings name it keeps the name |
| the file .backdrop, on a CD | has another name there (boot/docs/install.md "Install CD") |

## Outputs

One image file (default HD00_512.hda: BlueSCSI's name for SCSI ID 0, LUN 0, 512-byte sectors). It holds the
Apple partition map, the Mac driver, an HFS boot volume, the port's payload (loader, cartridge, the ROM) and the
Workbench volume's copy with the port's Amiga parts (ShutDown, Floppy, LoadRecords, MacFileSystem and its
DOSDrivers entries; with `--p96` Picasso96 2.0 and Mac.card) as the AmigaOS partition; with a size given the empty partition Work after it. Exit status 0: image
written; 1: a file missing or not accepted, said in one line; 2: a usage error.

## qemu

The image runs in qemu 11.1.2 (https://download.qemu.org/qemu-11.1.2.tar.xz, sha256
731b5681e4bb18be313231579b8efd0296c5b015fa36dc533874b639ba838016) built with one patch from boot/tests/:

- qemu-m68k-movec-68040.patch: MOVEC with a control register the 68040 lacks raises an illegal instruction
  exception, as on the CPU. Needed by the AROS ROM image: the AROS ROM reads PCR ($808) at its start, and stock
  qemu 11.1.2 stops there ("qemu: fatal: Unimplemented control register read 0x808"). The Kickstart image boots
  to Workbench in stock qemu 11.1.2 as well (measured 2026-12-17 on a macOS arm64 host: 15 of 15 boots; in 12 of
  them Workbench drawers opened, the screens then equal to the project's patched build's; boot/tests/run.py test
  aosmac passes with stock qemu and with this one patch). WHDLoad needs the patch too (its CPU probe).

The other patches in boot/tests/ (boot/tests/build_qemu.sh lists them) are not needed for the boot. Each one's
header says what it changes; in short, without them:

- qemu-m68k-fsave.patch: FSAVE writes an idle frame in the FPU reset state, so exec saves the FPU registers at
  every task switch and the ROM FastFileSystem's 512-byte stacks can overflow under file activity (seen in 8 of
  18 test boots with file activity before the patch: boot/docs/tests.md "qemu"; none in the 15 boots above).
- qemu-m68k-tlb-modified.patch: the 68040's modified (M) bit is missed after a read (qemu issue 3486); the port
  then draws chip set screens by a rolling band of lines, and a CPU write into a bitplane shows within 64 frames
  instead of at the next one (boot/docs/cartridge.md).
- qemu-darwin-poll.patch (macOS hosts): the main loop waits in whole milliseconds, so the Mac's VIA1 tick reaches
  the guest at about 22 % of its rate (97 % with the patch): the timing of games and of the emulated CIAs'
  interrupts.
- qemu-macfb-dafb-base.patch: the DAFB video base registers move the displayed picture (Mac.card's SetPanning:
  double-buffered Picasso96 screens).
- qemu-scsi-daynaport.patch, qemu-bluescsi-toolbox.patch: the BlueSCSI's DaynaPORT network device and its
  Toolbox commands.
- qemu-coreaudio-volume.patch, qemu-esp-pdma-stall.patch: for the test suite (sound output silent unless
  QEMU_AUDIO_VOLUME is set; SCSI pseudo-DMA stalls with bus errors for its fault tests).

On macOS (Xcode command line tools, glib, pixman, pkg-config and ninja from Homebrew, Python 3.11 or later),
boot/tests/build_qemu.sh fetches, checks, patches and builds it into a prefix of one's own:

    QEMU_PATCHES=qemu-m68k-movec-68040.patch sh boot/tests/build_qemu.sh $HOME/qemu-aosmac

On Linux, build_qemu.sh's steps by hand without the Cocoa display, in a drawer of one's own, after the packages
(Ubuntu 24.04 names: the minimal set of qemu's docs/devel/build-environment.rst with libslirp-dev for --enable-slirp;
without libfdt-dev configure stops at "Subproject dtc is buildable: NO"):

    sudo apt-get update
    sudo apt-get install build-essential curl xz-utils python3 python3-venv ninja-build pkg-config \
        libglib2.0-dev libpixman-1-dev libfdt-dev libslirp-dev
    curl -LO https://download.qemu.org/qemu-11.1.2.tar.xz
    echo "731b5681e4bb18be313231579b8efd0296c5b015fa36dc533874b639ba838016  qemu-11.1.2.tar.xz" | sha256sum -c
    tar -xJf qemu-11.1.2.tar.xz
    patch -d qemu-11.1.2 -p1 < <source>/boot/tests/qemu-m68k-movec-68040.patch
    mkdir build && cd build
    ../qemu-11.1.2/configure --prefix=$HOME/qemu-aosmac --target-list=m68k-softmmu --enable-slirp \
        --disable-docs --disable-tools --disable-guest-agent --disable-werror
    make -j4 && make install

boot/tests/linux_qemu.sh runs these lines as written in a linux/amd64 container of Ubuntu 24.04, with the Linux
executable's image booted there headless to Workbench (2026-12-17: the build 555-601 s on an arm64 Mac under
Rosetta, the screen equal to the test aosmac's 16 s after the start). Built from these packages qemu has no window: it shows the Mac's screen over VNC
("VNC server running on ::1:5900", a VNC viewer on localhost:5900). With libgtk-3-dev among the packages it opens a
window of its own (-display gtk; its build lists gtk in `-display help` and starts under Xvfb, 2026-12-17).

The command line (`--mac-rom <rom>` prints it for the image written):

    qemu-system-m68k -M q800 -m 64 -bios <mac rom> -device scsi-hd,scsi-id=0,drive=hd0 \
        -drive if=none,id=hd0,file=<image>,format=raw

`-m 64` is the RAM the test suite runs with. The image is written by the guest like a disk; add
`,snapshot=on` to the `-drive` option to keep it unchanged.
