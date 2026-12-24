#!/usr/bin/env python3
"""See a screenshot as a CRT TV would show it: the composite signal's horizontal smear, then scanlines. A check for the
art and UI without a TV; not what a real set does exactly.

usage: crtshot.py in.png out.png        (e.g. after: dbg.py shot in.png)
"""
import sys

import png2psx as p
import cardpreview


def crt(img, z=3, smear=0.5, gap=0.45):
    """RGB(A) rows -> z times larger: each pixel blends into its neighbour across its width; every z-th line dark."""
    h, w = len(img), len(img[0])
    out = []
    for y in range(h):
        row = []
        for x in range(w * z):
            sx = x / z - smear
            x0 = int(sx // 1)
            f = sx - x0
            a, b = img[y][min(w - 1, max(0, x0))], img[y][min(w - 1, max(0, x0 + 1))]
            row.append(tuple(a[k] * (1 - f) + b[k] * f for k in range(3)))
        for dy in range(z):
            k = 1.0 if dy < z - 1 else gap
            out.append([tuple(int(v * k) for v in q) for q in row])
    return out


if __name__ == "__main__":
    if len(sys.argv) == 1:  # self-check: a flat picture stays flat between the scanlines, and they are darker
        sim = crt([[(200, 100, 50)] * 4] * 2)
        assert sim[0][5] == (200, 100, 50) and sim[2][5] == (90, 45, 22), (sim[0][5], sim[2][5])
        print("crtshot ok")
        sys.exit()
    w, h, rows = p.read_png(sys.argv[1])
    cardpreview.write_png(sys.argv[2], crt(rows))
