"""The colour step every picture of the game goes through, made for a CRT TV (comparison A7): 15% more colour, as CRTs
wash it out; a palette picked in Oklab, so it keeps the picture's colours; and a light ordered dither between them, which a
CRT blends into in-between colours. Flat areas are left undithered, so plain colours stay plain."""


def median_cut(colours, n):
    """colours: [(r, g, b)] with repeats -> up to n representative colours."""
    boxes = [colours]
    while len(boxes) < n:
        boxes.sort(key=lambda b: max(max(c[k] for c in b) - min(c[k] for c in b) for k in range(3)) if len(set(b)) > 1 else -1)
        box = boxes.pop()
        if len(set(box)) <= 1:
            boxes.append(box)
            break
        k = max(range(3), key=lambda k: max(c[k] for c in box) - min(c[k] for c in box))
        box.sort(key=lambda c: c[k])
        boxes += [box[:len(box) // 2], box[len(box) // 2:]]
    return [tuple(sum(c[k] for c in b) // len(b) for k in range(3)) for b in boxes if b]


def to_lin(v):
    v /= 255
    return v / 12.92 if v <= 0.04045 else ((v + 0.055) / 1.055) ** 2.4


def oklab(c):
    """sRGB -> Oklab: distances there match what eyes see, so the palette keeps the card's colours."""
    r, g, b = (to_lin(v) for v in c)
    l = (0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * b) ** (1 / 3)
    m = (0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * b) ** (1 / 3)
    s = (0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * b) ** (1 / 3)
    return (0.2104542553 * l + 0.7936177850 * m - 0.0040720468 * s, 1.9779984951 * l - 2.4285922050 * m + 0.4505937099 * s,
            0.0259040371 * l + 0.7827717662 * m - 0.8086757660 * s)


import os

# CRT=0 (the build's look switch): no boost and no dither; the Oklab palette stays, as it only keeps the colours true.
CRT = os.environ.get("CRT", "1") != "0"
SATURATION, DITHER = (1.15, 24) if CRT else (1.0, 0)  # A7 of the comparison: CRTs wash colour out; the dither blends into in-between colours there
BAYER = [[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]]


def lively(q):
    g = 0.299 * q[0] + 0.587 * q[1] + 0.114 * q[2]
    return tuple(max(0, min(255, int(g + (q[k] - g) * SATURATION))) for k in range(3))


def _nearest(lc, pl):
    return min(range(len(pl)), key=lambda i: sum((a - b) ** 2 for a, b in zip(lc, pl[i])))


def palette(solid, n):
    """[(r, g, b)] with repeats -> up to n colours: median cut, then k-means in Oklab."""
    pal = median_cut(list(solid), n) if solid else []
    lab = {c: oklab(c) for c in set(solid)}
    for _ in range(10):
        pl = [oklab(c) for c in pal]
        groups = [[] for _ in pal]
        for c in solid:
            groups[_nearest(lab[c], pl)].append(c)
        pal = [tuple(sum(c[k] for c in g) // len(g) for k in range(3)) if g else pal[i] for i, g in enumerate(groups)]
    return pal


def indices(img, pal):
    """RGB(A) rows -> rows of palette indices (None where transparent), dithered except on flat areas."""
    pl, h, w = [oklab(c) for c in pal], len(img), len(img[0])
    solid = lambda y, x: len(img[y][x]) < 4 or img[y][x][3] >= 128
    out = []
    for y in range(h):
        row = []
        for x in range(w):
            if not solid(y, x):
                row.append(None)
                continue
            q = img[y][x][:3]
            flat = all(img[yy][xx][:3] == q for yy in range(max(0, y - 1), min(h, y + 2)) for xx in range(max(0, x - 1), min(w, x + 2)) if solid(yy, xx))
            d = 0 if flat else (BAYER[y % 4][x % 4] / 16 - 0.5) * DITHER
            row.append(_nearest(oklab(tuple(max(0, min(255, int(v + d))) for v in q)), pl))
        out.append(row)
    return out


if __name__ == "__main__":  # self-check: a flat area stays one colour; a gradient gets both neighbours of its colour
    flat = [[(200, 40, 40, 255)] * 8 for _ in range(8)]
    assert len({i for r in indices(flat, palette([q[:3] for r in flat for q in r], 15)) for i in r}) == 1
    ramp = [[(x * 8, x * 8, x * 8, 255) for x in range(32)] for _ in range(4)]
    pal = palette([q[:3] for r in ramp for q in r], 4)
    ix = indices(ramp, pal)
    assert any(len({ix[y][x] for y in range(4)}) > 1 for x in range(32)), "a gradient between palette colours is dithered"
    print("crtcolour ok")
