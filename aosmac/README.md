# aosmac: the image tool

`aosmac build` makes one bootable disk image of AmigaOS 3.1 for a 68040 Macintosh (the Quadra 800) from the
user's own files: a Kickstart 3.1 ROM image, a Workbench 3.1 volume image and, if wanted, Picasso96 2.0. The image
goes on a BlueSCSI card in the Mac, or runs in qemu's q800 machine with the Mac's own ROM. The tool takes no
Amiga or Apple file of its own: the ROMs and Workbench come from the user.

## Running it

From the source, the compiled parts first (boot/docs/release.md "Image tool"; needs m68k-elf-gcc and binutils:
boot/README.md), then the tool (Python 3.11 or later with amitools 0.10: boot/amivol.py):

    make -C boot RELEASE=1 parts
    python3 aosmac/aosmac.py build --kickstart <rom> --hdf <workbench.hdf> [--p96 <archive or drawer>]
                                   [--kickstarts <file>...] [--unknown-kickstarts]
                                   [--mac-rom <rom> [--qemu <program>] [--script]]
                                   [--to <image or drawer>] [--scsi-id 0-6] [--format .hda|.img|.img.gz|.img.zip|.img.xz]
                                   [--mac q800] [--make-parts]
    python3 aosmac/aosmac.py qemu --mac-rom <rom> (<image> | --cd <install CD> [--disk <image>] [--disk-mb <MB>])
                                  [--qemu <program>] [--script] [--start]

`--make-parts` runs that make first, where the compiler is.

## aosmac68k, the window

    python3 aosmac/aosmac68k.py

It needs a Python 3.11 or later with tkinter and amitools 0.10. Started with another one it starts itself again under the
amitools venv of boot/amivol.py or a python3.11 to python3.16 on PATH that has both; without one it says in a line what is missing.
From the source it makes the compiled parts first, where m68k-elf-gcc is.

1. One of three at the top: Install CD, BlueSCSI hard drive, QEMU hard drive.
2. The files. Needed and optional ones stand apart, each with a text of what it is for. A file that is chosen is read at once: below
   the field stands what it is, or in red why it is not taken.

   | Image | Needed | Optional |
   |---|---|---|
   | Install CD | Kickstart 3.1 (40.068 of the A1200 or A4000, or 40.063); Workbench 3.1 (the folder of its six ADF files, or an installed volume); Picasso96 2.0; the folder of the archives that the additions are made from (boot/docs/install.md "Extras") | OS 3.9, ClassicWB ADVSP, ClassicWB OS 3.9 as volume images; Kickstarts for WHDLoad; Mac ROM and qemu, to try the CD |
   | BlueSCSI hard drive | Workbench 3.1, an installed volume | Kickstart 3.1 40.063 (else the AROS ROM), Picasso96 2.0, Kickstarts for WHDLoad |
   | QEMU hard drive | the same, the Mac ROM and qemu | the same |

   Workbench 3.1 from its six ADF files needs one more file, an image with the Trashcan and the icon of Storage, which is not in this
   repository (DESIGN.md D6); without it an installed volume is given.
3. The folder and the name of the image. For a BlueSCSI the folder may be the SD card itself; the SCSI ID and the format make the name.
4. Build. Beside it stand the file, its size and the free space, or what is missing. The build's output is shown; Stop ends it. The image gets
   its name when it is whole: a build that failed or was ended leaves nothing, and a file that was there as it was. A file with that name is
   replaced only after a question.
5. At the end stand the file and what is done with it. Show the File opens its folder, Start in QEMU starts it (a CD with an empty hard drive
   image beside it, made at the first start).

The build is the tools' own command (boot/mkcd.py, aosmac.py build), so the image is the command line's. The window writes files only, never to
a disk device. It keeps the paths in ~/Library/Application Support/aosmac68k/window.json (Linux: ~/.config/aosmac68k, Windows: %APPDATA%\aosmac68k;
AOSMAC_SETTINGS names another file).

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
refuses, made on the spot (5 messages); the job uploads the executable to the same release. The Linux job's steps
run on a Mac in a linux/amd64 container of ubuntu:24.04 (the runner's system) with the runner's Python (the
actions/python-versions tarball, installed by its setup.sh) and binutils (boot/tests/linux_qemu.sh does so):

    bash aosmac/ci.sh <aosmac-parts.zip> aosmac-linux-x86_64

The test takes an image made by another build from the same files (the reference Kickstart, the wb31.hdf beside
the test volume, the Picasso96 drawer), checks it against its own drawer image and boots it instead:

    cd boot && AOSMAC_IMAGE=<image> python3 -I tests/run.py --hdf <test volume> --only aosmac

## Inputs

- `--kickstart`: Kickstart 3.1 40.063, the 512 KB A500/A600/A2000 ROM, taken by its sha256 only. Without it the
  image boots the AROS ROM of boot/rom/aros (its licence in LICENSE and NOTICE.md there).
- `--hdf`: an FFS or OFS volume image (DosType DOS\0 to DOS\7, no Rigid Disk Block) holding a Workbench 3.1
  System (Libs/version.library 40, C/LoadWB, S/Startup-Sequence, System/NoFastMem.info,
  Devs/DOSDrivers/PIPE.info). It is read, never written: the image gets a copy.
- `--p96`: Picasso96 2.0, its Aminet LhA archive or a drawer of its files. Without it the image has the chip set
  display only.
- `--kickstarts`: further Kickstart files for Devs/Kickstarts, where WHDLoad looks for them: ROM images, their .RTB files (Aminet
  util/boot/skick346.lha), rom.key for encrypted images, drawers or LhA archives of them. A Kickstart is known by its sha256 and gets
  WHDLoad's name for it (boot/kickstarts.py KNOWN: kick34005.A500, kick40068.A1200 and so on); an .RTB file goes with the Kickstart whose
  checksum it holds. One that is not known is named and left out, unless `--unknown-kickstarts` is given.
- `--mac-rom`: the Mac's ROM (the Quadra 800's: stored checksum $F1ACAD13). The image is built without it; with
  it the ROM is checked and the qemu command that runs the image is printed (below); `--script` writes it beside the image too.
- `--to`: the image file, or a drawer for HD00_512.hda; default HD00_512.hda in the current drawer. In a drawer `--scsi-id` gives the
  name's first digit and `--format` its ending. .hda and .img are the same bytes; .gz, .zip and .xz hold them compressed: such a file is
  unpacked before a BlueSCSI or qemu uses it.
- `--mac`: the Mac model; q800 (the Quadra 800) is the only one.
- `--parts`: the compiled parts; default boot/out/release.

## Outputs

One image file (default HD00_512.hda: BlueSCSI's name for SCSI ID 0, LUN 0, 512-byte sectors). It holds the
Apple partition map, the Mac driver, an HFS boot volume, the port's payload (loader, cartridge, the ROM) and the
Workbench volume's copy with the port's Amiga parts (ShutDown, Floppy, LoadRecords, MacFileSystem and its
DOSDrivers entries; with `--p96` Picasso96 2.0 and Mac.card) as the AmigaOS partition. Exit status 0: image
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
