"""The original's own font, m6x11plus.ttf, at its native 1x: 11 px capitals, for text at scale 2.

Read straight from the TTF: its outlines run along whole pixels (64 units each), so a pixel is on when its middle is inside.
"""
import struct

ROWS, TOP = 13, 9  # rows from the capitals' top to the lowest tail; the font's y of the first one (its capitals stand on y -2)


def load(path):
    """[(rows, advance)] for ASCII 32..126; rows: ROWS strings of '#' and '.'."""
    d = open(path, "rb").read()
    u = lambda f, o: struct.unpack_from(">" + f, d, o)
    t = {d[12 + 16 * i:16 + 16 * i].decode(): u("I", 20 + 16 * i)[0] for i in range(u("H", 4)[0])}
    px = u("H", t["head"] + 18)[0] // 16
    long_loca, n_adv = u("h", t["head"] + 50)[0], u("H", t["hhea"] + 34)[0]
    cmap = next(o for o in (t["cmap"] + u("HHI", t["cmap"] + 4 + 8 * i)[2] for i in range(u("H", t["cmap"] + 2)[0])) if u("H", o)[0] == 4)
    n = u("H", cmap + 6)[0] // 2
    ends, starts, deltas, offs = (u(f"{n}H", cmap + 14 + k) for k in (0, 2 * n + 2, 4 * n + 2, 6 * n + 2))

    def index(ch):
        i = next(i for i in range(n) if ch <= ends[i])
        if ch < starts[i]:
            return 0
        if not offs[i]:
            return ch + deltas[i] & 0xFFFF
        g = u("H", cmap + 16 + 6 * n + 2 * i + offs[i] + 2 * (ch - starts[i]))[0]
        return g and g + deltas[i] & 0xFFFF

    def contours(g):
        at = lambda k: u("I", t["loca"] + 4 * k)[0] if long_loca else 2 * u("H", t["loca"] + 2 * k)[0]
        if at(g) == at(g + 1):
            return []
        o = t["glyf"] + at(g)
        nc = u("h", o)[0]
        assert nc >= 0, "composite glyph"
        last = u(f"{nc}H", o + 10)
        o += 10 + 2 * nc
        o += 2 + u("H", o)[0]
        flags = []
        while len(flags) <= last[-1]:
            f = d[o]; o += 1
            flags.append(f)
            if f & 8:
                flags += [f] * d[o]; o += 1
        axes = []
        for short, same in ((2, 16), (4, 32)):
            v, out = 0, []
            for f in flags:
                if f & short:
                    v += d[o] if f & same else -d[o]; o += 1
                elif not f & same:
                    v += u("h", o)[0]; o += 2
                out.append(v)
            axes.append(out)
        pts = list(zip(*axes))
        return [pts[a:b + 1] for a, b in zip((0,) + tuple(e + 1 for e in last), last)]

    glyphs = []
    for ch in range(32, 127):
        g = index(ch)
        g = g or index(ord("?"))  # as tinyfont does
        cs, adv = contours(g), u("H", t["hmtx"] + 4 * min(g, n_adv - 1))[0] // px

        def on(x, y):  # nonzero winding, a ray to the left
            wind = 0
            for c in cs:
                for (x0, y0), (x1, y1) in zip(c, c[1:] + c[:1]):
                    if (y0 <= y) != (y1 <= y) and x0 + (y - y0) * (x1 - x0) / (y1 - y0) < x:
                        wind += 1 if y1 > y0 else -1
            return wind != 0
        glyphs.append((["".join(".#"[on((x + .5) * px, (TOP - y - .5) * px)] for x in range(adv)) for y in range(ROWS)], adv))
    return glyphs



def pack(atlas, w, h, glyphs):
    """Puts the glyphs into bits 1..3 of a w x h 4bpp atlas whose bit 0 is taken; [column | shelf << 8], 3 shelves a bit."""
    at, x, shelf = [], 0, 0
    for rows, adv in glyphs:
        if x + adv - 1 > w:
            x, shelf = 0, shelf + 1
        assert shelf < 9 and h >= 48 and all(r[-1] == "." for r in rows)  # the last column is the gap
        at.append(x | shelf << 8)
        for y, r in enumerate(rows):
            for k, c in enumerate(r):
                if c == "#":
                    i = (shelf % 3 * 16 + y) * w + x + k
                    atlas[i // 2] |= 2 << shelf // 3 << 4 * (i & 1)
        x += adv - 1
    return at


if __name__ == "__main__":
    import sys
    g = load(sys.argv[1])
    for s in sys.argv[2:]:
        for y in range(ROWS):
            print("".join(g[ord(c) - 32][0][y] for c in s).replace(".", " "))
