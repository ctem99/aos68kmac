#!/bin/sh
# build_lha.sh [PREFIX]: builds LHa for UNIX (https://github.com/jca02266/lha, tag release-20211125, the archiver
# "lha" of 1.14i-ac20211125) into PREFIX (default /Volumes/osport/common/lha on x86_64 hosts, lha-arm64 on arm64
# hosts): PREFIX/bin/lha. The host's Homebrew lha is Lhasa, which lists and extracts but makes no archive; the
# test aosmac makes its LhA archive of the Picasso96 2.0 drawer with this one (tests/run.py LHA, or the
# environment variable LHA naming another).
# The source tarball is fetched once into PREFIX/src and checked against SHA below.
# Needs: Xcode command line tools, autoconf and automake (Homebrew).
set -eu
TAG=release-20211125
SHA=8761edac9613cf1c06cbc341259fb2abd804f8f5bb8ba25970779062701e8a46
URL=https://github.com/jca02266/lha/archive/refs/tags/$TAG.tar.gz
case $(uname -m) in arm64) DEFPREFIX=/Volumes/osport/common/lha-arm64 ;; *) DEFPREFIX=/Volumes/osport/common/lha ;; esac
PREFIX=${1:-$DEFPREFIX}
JOBS=$(sysctl -n hw.ncpu 2>/dev/null || echo 4)

mkdir -p "$PREFIX/src"
TAR=$PREFIX/src/lha-$TAG.tar.gz
if [ ! -f "$TAR" ]; then
	curl -fL -o "$TAR.part" "$URL"
	mv "$TAR.part" "$TAR"
fi
GOT=$(shasum -a 256 "$TAR" | cut -d' ' -f1)
if [ "$GOT" != "$SHA" ]; then
	echo "Not built: lha-$TAG.tar.gz sha256 $GOT, expected $SHA" >&2
	exit 1
fi
SRC=$PREFIX/src/lha-$TAG
rm -rf "$SRC"
tar -xzf "$TAR" -C "$PREFIX/src"
cd "$SRC"
autoreconf -is
# -std=gnu89: its K&R function definitions and implicit int are no longer C in C23 and C99, the standard autoconf 2.73 picks; file names
# kept as their bytes (no multibyte conversion: AmigaOS names are ISO 8859-1)
./configure --prefix="$PREFIX" --disable-multibyte-filename CFLAGS="-O2 -std=gnu89"
make -j"$JOBS"
make install
printf 'LHa for UNIX %s (%s, sha256 %s)\nbinary sha256 %s\n' "$TAG" "$URL" "$SHA" \
	"$(shasum -a 256 "$PREFIX/bin/lha" | cut -d' ' -f1)" > "$PREFIX/BUILD.txt"
cat "$PREFIX/BUILD.txt"
