#!/bin/sh
# Builds the qprof plugin (qprof.c) into <dir>/libqprof.dylib against the plugin header of the shared qemu's source
# (tests/build_qemu.sh's PREFIX/src); glib from pkg-config, as qemu's own contrib plugins (meson: -bundle,
# -undefined dynamic_lookup). Usage: sh tests/qprof/build.sh <dir> [qemu prefix]
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
OUTD=${1:?usage: build.sh <dir> [qemu prefix]}
case $(uname -m) in arm64) DEF=/Volumes/osport/common/qemu-aos-arm64 ;; *) DEF=/Volumes/osport/common/qemu-aos ;; esac
PREFIX=${2:-$DEF}
INC=$(ls -d "$PREFIX"/src/qemu-*/include/plugins | head -1)
mkdir -p "$OUTD"
cc -O2 -std=gnu11 -Wall -I"$INC" $(pkg-config --cflags glib-2.0) -bundle -Wl,-undefined,dynamic_lookup \
	"$HERE/qprof.c" $(pkg-config --libs glib-2.0) -o "$OUTD/libqprof.dylib"
echo "$OUTD/libqprof.dylib"
