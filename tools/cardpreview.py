#!/usr/bin/env python3
"""Compare ways of shrinking the 71x95 cards to 36x48. Writes a PNG sheet, 4x upscaled.

usage: cardpreview.py <resources dir> <out.png>
Rows: original (scaled 1/2 for reference), then variants A-D. Columns: sample cards + the back.
"""
import struct
import sys
import zlib

import png2psx as p
import tinyfont

SW, SH = p.SW, p.SH
INDEX = (5, 6, 10, 20)  # rank + suit in the top-left corner of the 71x95 card: x, y, w, h
PIP = (19, 13, 11, 10)  # one of the 10's big suit pips


def area(card):
    """A (current): average the covered source pixels."""
    out = []
    for y in range(SH):
        row = []
        for x in range(SW):
            y0, x0 = y * p.CH // SH, x * p.CW // SW
            y1, x1 = max(y0 + 1, (y + 1) * p.CH // SH), max(x0 + 1, (x + 1) * p.CW // SW)
            px = [card[yy][xx] for yy in range(y0, y1) for xx in range(x0, x1)]
            solid = [q for q in px if q[3] >= 128]
            if len(solid) * 2 < len(px):
                row.append((0, 0, 0, 0))
            else:
                row.append(tuple(sum(q[k] for q in solid) // len(solid) for k in range(3)) + (255,))
        out.append(row)
    return out


def nearest(card):
    """B: plain point sampling, no averaging."""
    return [[card[(y * p.CH + p.CH // 2) // SH][(x * p.CW + p.CW // 2) // SW] for x in range(SW)] for y in range(SH)]


def _box(img, w, h, f=lambda v: v):
    """Area-average every channel of an RGBA image (alpha ignored) down to SW x SH, after f."""
    out = []
    for y in range(SH):
        y0, y1 = y * h // SH, max(y * h // SH + 1, (y + 1) * h // SH)
        row = []
        for x in range(SW):
            x0, x1 = x * w // SW, max(x * w // SW + 1, (x + 1) * w // SW)
            px = [img[yy][xx] for yy in range(y0, y1) for xx in range(x0, x1)]
            row.append([sum(f(q[k]) for q in px) / len(px) for k in range(3)])
        out.append(row)
    return out


def perceptual(card):
    """E: Oztireli & Gross 2015 perceptual downscaling (3x3 patches), alpha from A."""
    L, L2 = _box(card, p.CW, p.CH), _box(card, p.CW, p.CH, lambda v: v * v)
    nb = lambda x, y: [(xx, yy) for yy in range(y - 1, y + 2) for xx in range(x - 1, x + 2) if 0 <= xx < SW and 0 <= yy < SH]
    avg = lambda img, x, y, k: sum(img[yy][xx][k] for xx, yy in nb(x, y)) / len(nb(x, y))
    M = [[[avg(L, x, y, k) for k in range(3)] for x in range(SW)] for y in range(SH)]
    R = [[[0.0] * 3 for x in range(SW)] for y in range(SH)]
    for y in range(SH):
        for x in range(SW):
            for k in range(3):
                n = nb(x, y)
                sl = sum(L[yy][xx][k] ** 2 for xx, yy in n) / len(n) - M[y][x][k] ** 2
                sh = sum(L2[yy][xx][k] for xx, yy in n) / len(n) - M[y][x][k] ** 2
                R[y][x][k] = (sh / sl) ** 0.5 if sl > 1e-6 else 0.0
    base, out = area(card), []
    for y in range(SH):
        row = []
        for x in range(SW):
            n = nb(x, y)
            c = []
            for k in range(3):
                m = sum(M[yy][xx][k] for xx, yy in n) / len(n)
                r = sum(R[yy][xx][k] for xx, yy in n) / len(n)
                t = sum(R[yy][xx][k] * M[yy][xx][k] for xx, yy in n) / len(n)
                c.append(int(max(0, min(255, m + r * L[y][x][k] - t))))
            row.append(tuple(c) + (base[y][x][3],))
        out.append(row)
    return out


def detail(card):
    """F: PixelOE-style pre-pass: grow thin dark/bright details (3x3 min/max), then area-average."""
    lum = lambda q: q[0] * 3 + q[1] * 6 + q[2]
    grown = [row[:] for row in card]
    for y in range(1, p.CH - 1):
        for x in range(1, p.CW - 1):
            win = [card[yy][xx] for yy in range(y - 1, y + 2) for xx in range(x - 1, x + 2) if card[yy][xx][3] >= 128]
            if len(win) < 9:
                continue
            ls = sorted(win, key=lum)
            lo, hi, me = lum(ls[0]), lum(ls[-1]), lum(card[y][x])
            if hi - lo > 600:  # only where there is real contrast
                grown[y][x] = ls[0] if (sum(map(lum, win)) / 9 - lo) < (hi - sum(map(lum, win)) / 9) else ls[-1]
    return area(grown)


def small_index(card, base):
    """H: corner marks kept at the shrunk size, but point-sampled so their strokes stay crisp."""
    out = [row[:] for row in base]
    near = nearest(card)
    x, y, w, h = INDEX
    for yy in range(y * SH // p.CH, (y + h) * SH // p.CH + 1):
        for xx in range(x * SW // p.CW, (x + w) * SW // p.CW + 1):
            out[yy][xx] = near[yy][xx]
            out[SH - 1 - yy][SW - 1 - xx] = near[SH - 1 - yy][SW - 1 - xx]
    return out


def mid_index(card, base, w2=8, h2=15, soft=False):
    """I/J: corner marks at ~0.75 of full size (between G's ~0.5 and E's 1.0)."""
    out = [row[:] for row in base]
    x, y, w, h = INDEX
    face = blank_colour(card)
    for yy in range(1, h2 + 3):
        for xx in range(1, w2 + 3):
            if out[yy][xx][3]:
                out[yy][xx] = face
            if out[SH - 1 - yy][SW - 1 - xx][3]:
                out[SH - 1 - yy][SW - 1 - xx] = face
    for yy in range(h2):
        for xx in range(w2):
            if soft:  # average the covered source pixels against the card face
                ys, xs = range(y + yy * h // h2, y + max(yy * h // h2 + 1, (yy + 1) * h // h2)), range(x + xx * w // w2, x + max(xx * w // w2 + 1, (xx + 1) * w // w2))
                px = [card[a][b] for a in ys for b in xs]
                ink = [q for q in px if q[:3] != face[:3]]
                q = tuple(sum(c[k] for c in ink) // len(ink) for k in range(3)) + (255,) if len(ink) * 2 >= len(px) else face
            else:
                q = card[y + (yy * h + h // 2) // h2][x + (xx * w + w // 2) // w2]
            out[2 + yy][2 + xx] = q
            out[SH - 3 - yy][SW - 3 - xx] = q
    return out


def paste(dst, src, sx, sy, w, h, dx, dy, flip=False):
    for y in range(h):
        for x in range(w):
            q = src[sy + (h - 1 - y if flip else y)][sx + (w - 1 - x if flip else x)]
            if q[3] >= 128:
                dst[dy + y][dx + x] = q


def keep_index(card, base):
    """C: shrink the art (A), but copy the corner rank and suit at full size, both corners."""
    out = [row[:] for row in base]
    x, y, w, h = INDEX
    # clear the shrunk corner marks under the full-size ones
    for yy in range(1, 1 + h + 1):
        for xx in range(1, 1 + w + 1):
            if out[yy][xx][3]:
                out[yy][xx] = blank_colour(card)
            if out[SH - 1 - yy][SW - 1 - xx][3]:
                out[SH - 1 - yy][SW - 1 - xx] = blank_colour(card)
    paste(out, card, x, y, w, h, 2, 2)
    paste(out, card, p.CW - x - w, p.CH - y - h, w, h, SW - 2 - w, SH - 2 - h)
    return out


def blank_colour(card):
    return card[47][3]  # the card face, just inside the border


def simple(card, rank, suit, base, pips):
    """D: corner marks at full size (C); number cards get one full-size pip in the middle."""
    out = keep_index(card, base)
    if rank < 9:  # 2-10: replace the shrunk pip pattern with one clear pip
        for y in range(13, SH - 13):
            for x in range(13, SW - 3):
                out[y][x] = blank_colour(card)
        x, y, w, h = PIP
        paste(out, pips[suit], x, y, w, h, (SW - w) // 2 + 3, (SH - h) // 2)
    return out


def write_png(path, rows):
    h, w = len(rows), len(rows[0])
    raw = b"".join(b"\0" + bytes(c for px in row for c in px[:3]) for row in rows)
    chunk = lambda t, d: struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))


def main():
    res, out = sys.argv[1], sys.argv[2]
    deck = p.read_png(f"{res}/textures/1x/8BitDeck.png")
    enh = p.read_png(f"{res}/textures/1x/Enhancers.png")
    base = p.crop(enh, p.CW, 0, p.CW, p.CH)
    card = lambda r, s: p.over(p.crop(deck, r * p.CW, s * p.CH, p.CW, p.CH), base)
    pips = [card(8, s) for s in range(4)]
    samples = [(0, 0), (5, 1), (8, 2), (9, 3), (10, 0), (11, 1), (12, 3)]  # 2H 7C 10D JS QH KC AS
    back = p.crop(enh, 0, 0, p.CW, p.CH)

    variants = [("orig", lambda c, r, s: [[c[y * 2][x * 2] for x in range(SW)] for y in range(SH)]),
                ("A", lambda c, r, s: area(c)), ("B", lambda c, r, s: nearest(c)),
                ("C", lambda c, r, s: keep_index(c, area(c))),
                ("D", lambda c, r, s: simple(c, r, s, area(c), pips)),
                ("E", lambda c, r, s: keep_index(c, perceptual(c))),
                ("F", lambda c, r, s: keep_index(c, detail(c))),
                ("G", lambda c, r, s: perceptual(c)),
                ("H", lambda c, r, s: small_index(c, perceptual(c))),
                ("I", lambda c, r, s: mid_index(c, perceptual(c))),
                ("J", lambda c, r, s: mid_index(c, perceptual(c), soft=True))]
    gap, scale, label_w = 4, 4, 24
    W = label_w + (len(samples) + 1) * (SW + gap)
    H = len(variants) * (SH + gap)
    sheet = [[(53, 101, 77)] * W for _ in range(H)]
    for vi, (name, fn) in enumerate(variants):
        y0 = vi * (SH + gap) + gap // 2
        for ci, (r, s) in enumerate(samples + [(99, 0)]):
            src = back if ci == len(samples) else card(r, s)
            small = fn(src, r, s)
            if name in ("C", "D", "E", "F", "H", "I", "J") and ci == len(samples):
                small = {"E": perceptual, "F": detail, "H": perceptual, "I": perceptual, "J": perceptual}.get(name, area)(src)  # the back has no corner marks
            # map onto the card page palette, as the PS1 shows it
            for y in range(SH):
                for x in range(SW):
                    q = small[y][x]
                    if q[3] >= 128:
                        v = p.to15(q, 0)
                        sheet[y0 + y][label_w + ci * (SW + gap) + x] = ((v & 31) << 3, ((v >> 5) & 31) << 3, ((v >> 10) & 31) << 3)
        rows, _ = tinyfont.glyph(ord(name[0].upper()))
        for y, line in enumerate(rows):
            for x, c in enumerate(line):
                if c == "#":
                    for k in range(2):
                        for m in range(2):
                            sheet[y0 + 18 + y * 2 + k][6 + x * 2 + m] = (255, 255, 255)
    write_png(out, [[px for px in row for _ in range(scale)] for row in sheet for _ in range(scale)])


if __name__ == "__main__":
    main()
