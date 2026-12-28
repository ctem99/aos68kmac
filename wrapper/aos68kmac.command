#!/bin/sh
# Opens the window of wrapper.py with the first Python 3.7 or later that has tkinter with Tk 8.6 or later, the newest one first (macOS, Linux).
# The Tk 8.5 of Apple's own python3 draws nothing on a current macOS.
here=$(cd "$(dirname "$0")" && pwd)
PATH=$PATH:/opt/homebrew/bin:/usr/local/bin:/usr/bin
export TK_SILENCE_DEPRECATION=1
for name in python3.16 python3.15 python3.14 python3.13 python3.12 python3.11 python3.10 python3.9 python3.8 python3.7 python3 /usr/bin/python3; do
    py=$(command -v $name) || continue
    # without Apple's command line tools the Mac's own python3 only asks to install them
    [ "$py" = /usr/bin/python3 ] && [ "$(uname)" = Darwin ] && ! xcode-select -p >/dev/null 2>&1 && continue
    "$py" -I -B -c 'import sys, tkinter; sys.exit(sys.version_info < (3, 7) or tkinter.TkVersion < 8.6)' 2>/dev/null && exec "$py" -I -B "$here/wrapper.py" window
done
echo "Not found: a Python 3.7 or later with tkinter and Tk 8.6 or later (from python.org; on Linux the package python3-tk)"
exit 1
