#!/usr/bin/env python3
"""sprtest_winuae.py winuae rom gdbrsp sprtest chip dir [key=value ...]: runs bench/sprtest with the argument
SER in WinUAE as bench/shrtest_winuae.py does its program (the arguments are the same), on the chip set chip
(ecs or aga), and compares WinUAE's picture of every phase and the CLXDAT values with bench/check_sprtest.py's
model. A lores pixel is four of the picture's; the last of them is compared: AGA shows a colour written within a
line half a lores pixel later than ECS. Prints the mismatch counts; exit status 1 on a mismatch."""
import os, re, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import check_sprtest as C
import shrtest_winuae as W

if __name__ == '__main__':
    exe, rom, gdbrsp, prog, chip, out = sys.argv[1:7]
    os.makedirs(out, exist_ok=True)
    text = W.run(exe, rom, gdbrsp, prog, chip, out, sys.argv[7:], 'sprtest')
    fail = '[sprtest] done' not in text
    if fail: print('Not completed: sprtest')
    for ph in (1, 2, 3, 4, 5) if chip == 'aga' else (1, 2, 3, 5):
        img = [[C.rgb(ph, v) for v in row] for row in C.frame(ph)[0]]
        png = os.path.join(out, 'phase%d.png' % ph)
        if not os.path.exists(png): print('Not taken: screenshot of phase %d' % ph); fail = True; continue
        w, h, rows = W.read_png(png)
        pos = next(((X, Y) for Y in range(h - 255) for X in range(w - 1279) if all(rows[Y][X + 4 * x + 3] == img[0][x] for x in range(320))), None)
        if not pos: print('%s phase %d: display window not found in the picture' % (chip, ph)); fail = True; continue
        while all(rows[pos[1]][pos[0] + 4 * x + 4] == img[0][x] for x in range(320)): pos = (pos[0] + 1, pos[1])
        bad = [(x, y, img[y][x], rows[pos[1] + y][pos[0] + 4 * x + 3]) for y in range(256) for x in range(320)
               if rows[pos[1] + y][pos[0] + 4 * x + 3] != img[y][x]]
        got = [int(v, 16) for v in re.findall(r'phase %d [^\n]*clxdat ([0-9a-f]{4})' % ph, text)]
        want = C.expected_clx(ph)
        print('%s phase %d: window at %d,%d; %d of %d pixels differ; CLXDAT %s, model %s' % (
            chip, ph, pos[0], pos[1], len(bad), 256 * 320, ' '.join('%04x' % v for v in got), ' '.join('%04x' % v for v in want)))
        for e in bad[:6]: print('  x %d y %d model %s WinUAE %s' % e)
        fail = fail or bool(bad) or got != want
    sys.exit(1 if fail else 0)
