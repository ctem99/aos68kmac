#!/bin/bash
# ci.sh: one job of .github/workflows/aosmac.yml after the checkout and the parts' download: PyInstaller 6.22.3 and
# amitools 0.10.0 installed into the Python on PATH (PYTHON overrides it; it has tkinter), aos68kmac/freeze.py on aosmac-parts.zip, which starts
# both executables once, then a smoke run of the command line tool: its help, the messages of inputs it refuses and an image of an empty volume,
# made here, so no Amiga or Mac file is needed (aos68kmac/README.md "Executables"). The executables stay in aos68kmac/dist.
#
#   bash aos68kmac/ci.sh <aosmac-parts.zip> <system>-<architecture>[.exe]
#
# Exit status 0: frozen and every check as expected; 1: a step failed (its output, or "Not as expected:" lines);
# 2: a usage error.
set -euo pipefail
if [ $# -ne 2 ]; then echo "usage: aos68kmac/ci.sh <aosmac-parts.zip> <system>-<architecture>[.exe]" >&2; exit 2; fi
parts=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
here=$(cd "$(dirname "$0")" && pwd)
py=${PYTHON:-python}
exe=$here/dist/aosmac-$2

"$py" -m pip install --disable-pip-version-check pyinstaller==6.22.3 amitools==0.10.0
"$py" -I "$here/freeze.py" --parts "$parts"
for x in "$exe" "$here/dist/aos68kmac-$2"; do
    if [ ! -f "$x" ]; then echo "Not found: $x (freeze.py names it after the Python's system and machine)"; exit 1; fi
done

work=$(mktemp -d)
cd "$work"
# the inputs: a 512 KB file of zeros as the Kickstart, an empty FFS volume, a file of 1000 bytes as a volume
head -c 524288 /dev/zero > zeros.rom
head -c 1000 /dev/zero > short.hdf
"$py" -m amitools.tools.xdftool empty.hdf create size=4Mi + format Empty ffs

bad=0
# expect <exit status> <text the output holds> <arguments...>: the executable run with the arguments (relative
# paths, so the messages are the same on every system; carriage returns of Windows dropped)
expect() {
    local want=$1 text=$2 out rc=0
    shift 2
    out=$("$exe" "$@" 2>&1) || rc=$?
    out=${out//$'\r'/}
    if [ "$rc" = "$want" ] && [[ $out == *"$text"* ]]; then
        echo "as expected: aosmac $*: exit $rc, $text"
    else
        echo "Not as expected: aosmac $*: exit $rc (expected $want), output without \"$text\":"
        printf '%s\n' "$out" | tail -n 5
        bad=1
    fi
}
expect 0 'usage: aosmac' --help
expect 0 'usage: aosmac build' build --help
expect 2 '--mac q900: not a known model' build --hdf empty.hdf --mac q900
expect 1 'Not read: missing.rom (Kickstart: ' build --kickstart missing.rom --hdf empty.hdf
expect 1 'Not accepted: zeros.rom (not a Kickstart image, 524288 bytes, sha256 ' build --kickstart zeros.rom --hdf empty.hdf
expect 1 'Not accepted: short.hdf (1000 bytes, not whole 512-byte blocks of a volume)' build --hdf short.hdf
# no --kickstart: the AROS ROM and the parts inside the executable are read, the volume through amitools
expect 0 'Note: no S/Startup-Sequence on empty.hdf: no Workbench is started from it' build --hdf empty.hdf --to .
cd /
rm -rf "$work"
exit $bad
