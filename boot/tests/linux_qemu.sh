#!/bin/bash
# linux_qemu.sh: the image tool on Linux end to end, in a linux/amd64 container of ubuntu:24.04 (the GitHub runner's
# system: aosmac/README.md "Executables"):
#   1. on this Mac: make RELEASE=1 cdparts and aosmac/freeze.py on them (a macOS executable and aosmac-parts.zip), and
#      the Python the workflow's setup-python '3.14' installs: the newest stable 3.14 of actions/python-versions'
#      versions-manifest.json for linux 24.04 x64;
#   2. in the container, as a Linux user: qemu 11.1.2 built by the lines of aosmac/README.md "qemu" after "On Linux",
#      run as written (<source>: this checkout's tracked files; sudo is root there, apt-get answers yes);
#   3. the workflow's Linux job (.github/workflows/aosmac.yml): binutils, tk, that Python by its setup.sh, then
#      aosmac/ci.sh on aosmac-parts.zip: aosmac-linux-x86_64 frozen and its smoke run;
#   4. aosmac-linux-x86_64 builds the image from the reference Kickstart (cart/ks.rom), wb31.hdf beside the test
#      volume and the Picasso96 drawer, with the Mac ROM (the qemu command it prints is logged);
#   5. that qemu boots the image headless (tests/qemu.py, -display none) with the Mac ROM; the screen, by
#      tests/run.py's wait_screen and screen_check, against tests/ref/aosmac.ppm.gz (as test aosmac), no serial output.
#
#   bash tests/linux_qemu.sh <test volume>        (from any drawer; the volume as tests/run.py --hdf)
#
# Environment: DOCKER (default: docker on PATH, else ~/.orbstack/bin/docker), PYI (a Python with pyinstaller 6.22.3
# and amitools 0.10.0; default /Volumes/osport/common/pyinstaller[-arm64]/bin/python), MAC_ROM and P96_INSTALL (as
# tests/run.py), BOOT_TIMEOUT (seconds until the screen matches, default 300; test aosmac waits 180;
# 16 s in the container on an arm64 host, 2026-12-17). Output: out/linux_qemu/ (logs, the image, the screen), summary.txt there.
# Exit status 0: every step passed; 1: a step failed (its line and log named); 2: a usage error.
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
BOOT=$(dirname "$HERE")
ROOT=$(dirname "$BOOT")
if [ $# -ne 1 ] || [ ! -f "$1" ]; then echo "usage: tests/linux_qemu.sh <test volume> (wb31.hdf beside it)" >&2; exit 2; fi
WB31=$(cd "$(dirname "$1")" && pwd)/wb31.hdf
DOCKER=${DOCKER:-$(command -v docker || echo "$HOME/.orbstack/bin/docker")}
case $(uname -m) in arm64) PYI=${PYI:-/Volumes/osport/common/pyinstaller-arm64/bin/python} ;; *) PYI=${PYI:-/Volumes/osport/common/pyinstaller/bin/python} ;; esac
W=$BOOT/out/linux_qemu
SUM=$W/summary.txt
rm -rf "$W"
mkdir -p "$W/in" "$W/src"
: > "$SUM"
say() { echo "$*" | tee -a "$SUM"; }
fail() { say "FAIL  $1"; [ -z "${2:-}" ] || { tail -n 15 "$2"; say "      log: $2"; }; exit 1; }
t0=$(date +%s)

# 1. the inputs, the parts, the zip and the runner's Python
for f in "$WB31" "$BOOT/cart/ks.rom" "$DOCKER" "$PYI"; do [ -e "$f" ] || fail "not found: $f"; done
"$DOCKER" info >/dev/null 2>&1 || fail "docker does not answer: $DOCKER info"
MACROM=$(python3 -I -c 'import sys; sys.path.insert(0, sys.argv[1]); import qemu; print(qemu.MAC_ROM)' "$HERE")
P96=$(python3 -I -c 'import sys; sys.path.insert(0, sys.argv[1]); import run; print(run.P96_DRAWER)' "$HERE")
[ -f "$MACROM" ] || fail "not found: the Mac ROM $MACROM (MAC_ROM)"
[ -d "$P96" ] || fail "not found: the Picasso96 drawer $P96 (P96_INSTALL)"
cp "$BOOT/cart/ks.rom" "$W/in/ks.rom"; cp "$MACROM" "$W/in/mac.rom"; cp "$WB31" "$W/in/wb31.hdf"; cp -R "$P96" "$W/in/Picasso96Install"
(cd "$ROOT" && git ls-files -z | tar --null -T - -cf - | tar -xf - -C "$W/src")
make -s -C "$BOOT" -j8 RELEASE=1 cdparts > "$W/parts.log" 2>&1 || fail "make RELEASE=1 cdparts" "$W/parts.log"
"$PYI" -I "$ROOT/aosmac/freeze.py" --dist "$W/dist" > "$W/freeze-mac.log" 2>&1 || fail "freeze.py on this Mac" "$W/freeze-mac.log"
[ -f "$W/dist/aosmac-parts.zip" ] || fail "not made: aosmac-parts.zip" "$W/freeze-mac.log"
curl -fsSL -o "$W/manifest.json" https://raw.githubusercontent.com/actions/python-versions/main/versions-manifest.json || fail "not fetched: actions/python-versions versions-manifest.json"
PYURL=$(python3 -I -c '
import json, sys
m = json.load(open(sys.argv[1]))
e = max((e for e in m if e["stable"] and e["version"].startswith("3.14.")), key=lambda e: tuple(map(int, e["version"].split("."))))
print(e["version"], next(f["download_url"] for f in e["files"] if (f["platform"], f.get("platform_version"), f["arch"]) == ("linux", "24.04", "x64")))' "$W/manifest.json")
PYVER=${PYURL%% *}; PYURL=${PYURL#* }
curl -fsSL -o "$W/python.tar.gz" "$PYURL" || fail "not fetched: $PYURL"
say "PASS  host: parts, aosmac-parts.zip ($(wc -c < "$W/dist/aosmac-parts.zip" | tr -d ' ') bytes), Python $PYVER for the runner"

# 2.-5. in the container
cat > "$W/inner.sh" <<'EOF'
set -uo pipefail
say() { echo "$*" | tee -a /w/summary.txt; }
fail() { say "FAIL  $1"; [ -z "${2:-}" ] || { tail -n 15 "$2"; say "      log: out/linux_qemu${2#/w}"; }; exit 1; }
export DEBIAN_FRONTEND=noninteractive
printf '#!/bin/sh\nexec "$@"\n' > /usr/local/bin/sudo && chmod +x /usr/local/bin/sudo
echo 'APT::Get::Assume-Yes "true";' > /etc/apt/apt.conf.d/90yes
# 2. qemu by the README's Linux lines, in an environment of their own
awk '/^On Linux/{f=1;next} f&&/^    /{b=1;sub(/^    /,"");print;next} b{exit}' /src/aosmac/README.md | sed 's,<source>,/src,g' > /w/readme-qemu.sh
[ -s /w/readme-qemu.sh ] || fail 'not found: the lines after "On Linux" in aosmac/README.md'
mkdir -p /root/qemu-work
s=$(date +%s)
(cd /root/qemu-work && env -i HOME=/root PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin \
    DEBIAN_FRONTEND=noninteractive bash -e -x /w/readme-qemu.sh) > /w/qemu-build.log 2>&1 || fail "qemu by aosmac/README.md's Linux lines" /w/qemu-build.log
QEMU=/root/qemu-aosmac/bin/qemu-system-m68k
v=$("$QEMU" --version 2>&1 | head -1)
case $v in *" 11.1.2"*) ;; *) fail "qemu: $QEMU --version: $v" /w/qemu-build.log ;; esac
say "PASS  qemu by the README's Linux lines: $v, $(( $(date +%s) - s )) s"
# 3. the workflow's Linux job: the runner's binutils, Tcl/Tk and Python, then aosmac/ci.sh
s=$(date +%s)
{ apt-get install -qq binutils ca-certificates tk && mkdir /tmp/py && tar -xzf /w/python.tar.gz -C /tmp/py \
    && (cd /tmp/py && RUNNER_TOOL_CACHE=/opt/hostedtoolcache bash setup.sh); } > /w/runner.log 2>&1 || fail "the runner's Python" /w/runner.log
PYBIN=$(echo /opt/hostedtoolcache/Python/*/x64/bin)
(cd /src && PATH=$PYBIN:$PATH bash aosmac/ci.sh /w/dist/aosmac-parts.zip linux-x86_64) > /w/ci.log 2>&1 || fail "aosmac/ci.sh" /w/ci.log
EXE=/src/aosmac/dist/aosmac-linux-x86_64
say "PASS  workflow Linux job: $("$PYBIN/python" --version), aosmac-linux-x86_64 $(wc -c < "$EXE") bytes, $(grep -c '^as expected' /w/ci.log) smoke checks, $(( $(date +%s) - s )) s"
# 4. the image
mkdir -p /w/image && cd /w/image
"$EXE" build --kickstart /w/in/ks.rom --hdf /w/in/wb31.hdf --p96 /w/in/Picasso96Install --mac-rom /w/in/mac.rom --to /w/image/linux.hda > /w/image.log 2>&1 || fail "aosmac-linux-x86_64 build" /w/image.log
grep -q 'qemu-system-m68k -M q800' /w/image.log || fail "not printed: the qemu command" /w/image.log
say "PASS  image: $(grep '^Image:' /w/image.log)"
# 5. the boot, headless, and the screen against tests/ref/aosmac
s=$(date +%s)
QEMU=$QEMU MAC_ROM=/w/in/mac.rom python3 -I /w/boot.py "$BOOT_TIMEOUT" > /w/boot.log 2>&1 || fail "boot" /w/boot.log
say "PASS  boot: $(tail -n 1 /w/boot.log), $(( $(date +%s) - s )) s"
EOF
cat > "$W/boot.py" <<'EOF'
import os, sys, time, types
sys.path.insert(0, '/src/boot/tests')
import qemu as Q, run as R
args = types.SimpleNamespace(update_refs=False)
d = '/w/boot'
t0 = time.time()
try:
    with Q.Qemu('aosmac-linux', d, R.scsi(0, '/w/image/linux.hda')) as q:
        print(' '.join(q.cmdline), flush=True)
        R.wait_screen(args, q, d, 'aosmac', int(sys.argv[1]))
        t = time.time() - t0
        note = R.screen_check(args, q, d, 'aosmac')
        text = (q.log('A') + q.log('B')).strip()
        R.check(not text, 'Not silent: serial output %r' % text[:80])
except R.Fail as e:
    print(open(os.path.join(d, 'qemu.txt')).read()[-800:])
    print(e); sys.exit(1)
print('linux.hda booted to Workbench with the Mac ROM, %s (tests/ref/aosmac), the screen matched %.0f s after the start, no serial output' % (note, t))
EOF
"$DOCKER" run --rm --platform linux/amd64 -e BOOT_TIMEOUT="${BOOT_TIMEOUT:-300}" -v "$W:/w" -v "$W/src:/src" ubuntu:24.04 bash /w/inner.sh || { rc=$?; grep -q '^FAIL' "$SUM" || say "FAIL  the container: docker run exit status $rc"; exit 1; }
say "PASS  linux_qemu: every step, $(( $(date +%s) - t0 )) s"
