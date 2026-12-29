#!/bin/sh
# build_qemu.sh [PREFIX]: builds qemu 11.1.2 (m68k-softmmu, Cocoa display, user networking) with the
# project's patches into PREFIX (default /Volumes/osport/common/qemu-aos on x86_64 hosts, qemu-aos-arm64 on
# arm64 hosts): PREFIX/bin/qemu-system-m68k.
# qemu.py runs that binary when it exists (the QEMU environment variable overrides it).
# Patches, in order (each one's header says what it changes):
#   qemu-m68k-movec-68040.patch   MOVEC with a control register the 68040 lacks: illegal instruction
#   qemu-m68k-fsave.patch         FSAVE writes a null frame in the FPU reset state
#   qemu-darwin-poll.patch        main-loop timeouts below 1 ms on hosts without ppoll (macOS)
#   qemu-scsi-daynaport.patch     device scsi-daynaport (BlueSCSI DaynaPORT emulation)
#   qemu-bluescsi-toolbox.patch   BlueSCSI Toolbox commands on scsi-hd and scsi-cd (toolbox-dir; tests toolbox, cdchange)
#   qemu-scsi-cd-audio.patch      audio tracks on scsi-cd: READ CD, TOC, play position (audio-tracks; test cdda)
#   qemu-macfb-dafb-base.patch    the display starts at the DAFB video base registers (Mac.card SetPanning)
#   qemu-coreaudio-volume.patch   sound output at QEMU_AUDIO_VOLUME per cent (default 0: silent; sound is checked from WAV captures)
#   qemu-esp-pdma-stall.patch     pseudo-DMA stalls with bus errors (sysbus-esp.pdma-stall; test pdmafault); bus error SSW from 0
#   qemu-m68k-tlb-modified.patch  68040: a write after a read sets the page descriptor's M bit (issue 3486; test traps)
#   qemu-tcg-code-map.patch       a map of the bytes of a page that hold translated code: a write beside them needs no search (speed)
#   qemu-mutex-spin.patch         a taken mutex is tried for up to 50 us before the thread sleeps on it (speed)
#   qemu-tcg-full-buffer.patch    a full translation buffer is emptied outside the processor loop: no crash through a stale block
#   qemu-m68k-cpush.patch         CPUSH and CINV end the translated block: instructions written ahead of them are seen
#   qemu-icount-warp.patch        -icount sleep=off: the clock no longer depends on when the host runs the main loop
#   qemu-via-timek-hold.patch     the Mac ROM's timing calibration no longer ends in a system error on a loaded host
#   qemu-scsi-disk-guest-time.patch  AOS_DISK_NS=<ns>: a disk answers after that time of the guest's clock (off without it)
#   qemu-m68k-pack-unpk.patch     PACK and UNPK, which a 68040 has: stock qemu runs their opcodes as OR
#   qemu-adb-end-of-read.patch    ADB: no autopoll before a read has ended, so a key pressed then is not lost
#   qemu-m68k-illegal-00c0.patch  the words $00C0-$00FF that are no instruction: vector 4; stock qemu ends itself on them
#   qemu-m68k-interrupt-sr.patch  an interrupt clears the trace bits and sets the mask to its level
#   qemu-m68k-stop.patch          STOP ends at an interrupt above the mask alone, not at any request
#   qemu-m68k-precise-smc.patch   a store into instructions of the running block is seen by them, as on a processor without a cache
#   qemu-m68k-packed-decimal.patch  packed decimal numbers, which a 68040 leaves to software, are carried out as FSIN is
# QEMU_PATCHES="<patch> ..." (empty: none) builds with only those, into the PREFIX given (not the default).
# JOBS=<n>: compilers at once (default: the processors).
# The install at the end waits until no process runs PREFIX's old binary.
# The source tarball is fetched once into PREFIX/src and checked against SHA below. Build tree:
# PREFIX/build; the record of the build (version, tarball, patches with their sha256, the binary's sha256):
# PREFIX/BUILD.txt.
# Needs: Xcode command line tools, glib, pixman, pkg-config, ninja (Homebrew), Python 3.11 or later
# (configure reads TOML with tomllib): PYTHON, else the newest python3.x on PATH that has tomllib
# (macOS's /usr/bin/python3 is 3.9).
set -eu
VER=11.1.2
SHA=731b5681e4bb18be313231579b8efd0296c5b015fa36dc533874b639ba838016
URL=https://download.qemu.org/qemu-$VER.tar.xz
PATCHES="qemu-m68k-movec-68040.patch qemu-m68k-fsave.patch qemu-darwin-poll.patch qemu-scsi-daynaport.patch qemu-bluescsi-toolbox.patch qemu-scsi-cd-audio.patch qemu-macfb-dafb-base.patch qemu-coreaudio-volume.patch qemu-esp-pdma-stall.patch qemu-m68k-tlb-modified.patch qemu-tcg-code-map.patch qemu-mutex-spin.patch qemu-tcg-full-buffer.patch qemu-m68k-cpush.patch qemu-icount-warp.patch qemu-via-timek-hold.patch qemu-scsi-disk-guest-time.patch qemu-m68k-pack-unpk.patch qemu-adb-end-of-read.patch qemu-m68k-illegal-00c0.patch qemu-m68k-interrupt-sr.patch qemu-m68k-stop.patch qemu-m68k-precise-smc.patch qemu-m68k-packed-decimal.patch"
case $(uname -m) in arm64) DEFPREFIX=/Volumes/osport/common/qemu-aos-arm64 ;; *) DEFPREFIX=/Volumes/osport/common/qemu-aos ;; esac
PREFIX=${1:-$DEFPREFIX}
# QEMU_PATCHES set (empty: stock qemu): only those patches, in that order, and only into a PREFIX of its own, never
# the default one qemu.py runs (../wrapper/README.md "qemu": the patches the tool's image needs)
if [ -n "${QEMU_PATCHES+set}" ]; then
	if [ $# -lt 1 ] || [ "$(cd "$PREFIX" 2>/dev/null && pwd -P)" = "$(cd "$DEFPREFIX" 2>/dev/null && pwd -P)" ]; then
		echo "Not built: QEMU_PATCHES needs a PREFIX of its own ($DEFPREFIX is the project's build)" >&2
		exit 1
	fi
	PATCHES=$QEMU_PATCHES
fi
HERE=$(cd "$(dirname "$0")" && pwd)
JOBS=${JOBS:-$(sysctl -n hw.ncpu 2>/dev/null || echo 4)}
if [ -z "${PYTHON:-}" ]; then
	for p in python3.15 python3.14 python3.13 python3.12 python3.11 python3; do
		if command -v "$p" >/dev/null 2>&1 && "$p" -c 'import tomllib' 2>/dev/null; then PYTHON=$(command -v "$p"); break; fi
	done
fi
export PYTHON

mkdir -p "$PREFIX/src"
TAR=$PREFIX/src/qemu-$VER.tar.xz
if [ ! -f "$TAR" ]; then
	curl -fL -o "$TAR.part" "$URL"
	mv "$TAR.part" "$TAR"
fi
GOT=$(shasum -a 256 "$TAR" | cut -d' ' -f1)
if [ "$GOT" != "$SHA" ]; then
	echo "Not built: qemu-$VER.tar.xz sha256 $GOT, expected $SHA" >&2
	exit 1
fi

SRC=$PREFIX/src/qemu-$VER
rm -rf "$SRC" "$PREFIX/build"
tar -xJf "$TAR" -C "$PREFIX/src"
for p in $PATCHES; do
	echo "patch: $p"
	patch -d "$SRC" -p1 -s < "$HERE/$p"
done

mkdir -p "$PREFIX/build"
cd "$PREFIX/build"
"$SRC/configure" --prefix="$PREFIX" --target-list=m68k-softmmu --enable-cocoa --enable-slirp \
	--disable-docs --disable-tools --disable-guest-agent --disable-werror
make -j"$JOBS"
# the old binary is replaced only while no process runs it (another session's tests, a window of the user)
while pgrep -f "^$PREFIX/bin/qemu-system-m68k " >/dev/null; do sleep 1; done
make install

{
	echo "qemu $VER, built by aos68kmac boot/qemupatches/build_qemu.sh"
	echo "tarball sha256 $SHA"
	for p in $PATCHES; do echo "$p sha256 $(shasum -a 256 "$HERE/$p" | cut -d' ' -f1)"; done
	"$PREFIX/bin/qemu-system-m68k" --version | head -1
	echo "binary sha256 $(shasum -a 256 "$PREFIX/bin/qemu-system-m68k" | cut -d' ' -f1)"
} > "$PREFIX/BUILD.txt"
echo "built: $PREFIX/bin/qemu-system-m68k"
