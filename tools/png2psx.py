#!/usr/bin/env python3
"""Turn the textures in balatro-src/resources into a C header of PS1 VRAM data.

usage: png2psx.py <resources dir> <out header>

Output: 10 texture pages, 8bpp, 256x190 texels each, one 256-colour CLUT per page.
  pages 0-8: 53 cards (52 faces + the red back), 6 per page in a 3x2 grid of 71x95
  page 9:    the logo, scaled 2/3 to 222x144 so it fits a 320px screen
Card i = suit*13 + rank (suits Hearts, Clubs, Diamonds, Spades; ranks 2..A), back = 52, locked back = 53.
The logo page also holds the 8 stake chips (chips.png) in a row at v=146, chip n = atlas y*5+x.
Small card i (36x48, cardpreview variant E, mapped onto card page i//6's palette) is in page
SMALL_PAGES[i//7] at u = (i%7)*36, v = 190.
Blind chips (BlindChips.png, first frame of each row) are separate 36x34 4bpp tiles, loaded as needed.
Nothing from the game is written to the repo: the header lands in build/.
"""
import math
import pathlib
import re
import struct
import sys
import zlib

import lz4pack
import bigfont
import tinyfont
from crtcolour import lively, palette, indices, BAYER, CRT

CW, CH = 71, 95
PAGE_W, PAGE_H = 256, 238  # rows 190..237 hold the half-size cards
SW, SH, SMALL_V = 36, 48, 190
SMALL_PAGES = [0, 1, 2, 3, 5, 6, 7, 8, 9]  # page 4's strip is where the font lives in VRAM
PAGES = 10


def read_png(path):
    data = open(path, "rb").read()
    assert data[:8] == b"\x89PNG\r\n\x1a\n", path
    pos, idat = 8, b""
    while pos < len(data):
        n, kind = struct.unpack(">I4s", data[pos:pos + 8])
        body = data[pos + 8:pos + 8 + n]
        if kind == b"IHDR":
            w, h, depth, ctype, _, _, interlace = struct.unpack(">IIBBBBB", body)
            # shortcut: only RGBA8 non-interlaced, which is what the game ships; extend if that changes
            assert (depth, ctype, interlace) == (8, 6, 0), f"{path}: unsupported PNG format"
        elif kind == b"IDAT":
            idat += body
        pos += 12 + n
    raw, stride, bpp = zlib.decompress(idat), w * 4, 4
    out, prev = bytearray(), bytearray(stride)
    for y in range(h):
        f, line = raw[y * (stride + 1)], bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        for i in range(stride):
            a = line[i - bpp] if i >= bpp else 0
            b = prev[i]
            c = prev[i - bpp] if i >= bpp else 0
            if f == 1: line[i] = (line[i] + a) & 255
            elif f == 2: line[i] = (line[i] + b) & 255
            elif f == 3: line[i] = (line[i] + (a + b) // 2) & 255
            elif f == 4:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                line[i] = (line[i] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        out += line
        prev = line
    px = [tuple(out[i:i + 4]) for i in range(0, len(out), 4)]
    return w, h, [px[y * w:(y + 1) * w] for y in range(h)]


def crop(img, x, y, w, h):
    return [row[x:x + w] for row in img[2][y:y + h]]


def over(top, bottom):
    """Alpha-composite two equal-size RGBA tiles."""
    res = []
    for rt, rb in zip(top, bottom):
        row = []
        for (r, g, b, a), (r2, g2, b2, a2) in zip(rt, rb):
            oa = a + a2 * (255 - a) // 255
            if oa == 0:
                row.append((0, 0, 0, 0))
                continue
            mix = lambda c, c2: (c * a + c2 * a2 * (255 - a) // 255) // oa
            row.append((mix(r, r2), mix(g, g2), mix(b, b2), oa))
        res.append(row)
    return res


def to15(p, drop):
    r, g, b, a = p
    if a < 128:
        return 0  # 0x0000 is the PS1's transparent texel
    m = 0x1f & ~((1 << drop) - 1)
    c = ((r >> 3) & m) | (((g >> 3) & m) << 5) | (((b >> 3) & m) << 10)
    return c | 0x8000  # STP bit keeps opaque black from turning transparent


def quantize(tiles):
    """tiles: [(u, v, rgba rows)] -> (256-entry CLUT, PAGE_W*PAGE_H indices)."""
    for drop in range(6):
        colours = sorted({to15(p, drop) for _, _, t in tiles for row in t for p in row} - {0})
        if len(colours) <= 255:
            break
    clut = [0] + colours + [0] * (255 - len(colours))
    index = {c: i for i, c in enumerate(clut)}
    texels = bytearray(PAGE_W * PAGE_H)
    for u, v, t in tiles:
        for y, row in enumerate(t):
            for x, p in enumerate(row):
                texels[(v + y) * PAGE_W + u + x] = index[to15(p, drop)]
    return clut, texels, drop


SWIRL_W, SWIRL_H, SWIRL_FRAMES, SWIRL_FPS = 160, 120, 32, 10
RES_LO, RES_HI = -0.4, 1.6  # smoke values outside this range are flat colour anyway
PAL = {}   # the game's palette (tools/colours.py), filled by load_inputs()
GAME = {}  # what the game feeds the shaders, filled by load_inputs()
SHADERS = {}  # the user's shaders, translated to Python by tools/glsl.py in load_inputs()
OPAQUE = lambda uv: (0.0, 0.0, 0.0, 1.0)  # a texture for the effects whose shape doesn't look at the texel
WHOLE = dict(texture_details=(0.0, 0.0, 1.0, 1.0), image_details=(1.0, 1.0))  # uv = texture_coords: one sprite, the whole image


def lua_expr(text, names):
    """A Lua arithmetic expression (numbers, + - * / ^, math.min, math.max) over names {Lua text: argument},
    as a Python function. Anything else in it raises, so a changed game fails the build."""
    e = text.strip()
    for k, v in names.items():
        e = e.replace(k, v)
    e = e.replace("math.min", "min").replace("math.max", "max").replace("^", "**")
    if re.sub(r"\b(?:min|max|%s)\b|\d+\.?\d*|[-+*/(), ]" % "|".join(names.values()), "", e):
        raise ValueError(f"unexpected Lua in {text!r}")
    return eval(f"lambda {', '.join(names.values())}: {e}", {"__builtins__": {}, "min": min, "max": max})


def load_inputs(res):
    import colours
    import glsl
    PAL.update({k: colours.rgb(v) for k, v in colours.palette(pathlib.Path(res).parent).items()})
    for name in ("splash", "foil", "holo", "voucher", "flame"):
        SHADERS[name] = glsl.Shader(f"{res}/shaders/{name}.fs")
        SHADERS[name].U.update(dissolve=0.0, time=0.0, burn_colour_1=(0.0,) * 4, burn_colour_2=(0.0,) * 4, **WHOLE)  # no dissolve
    calls = (pathlib.Path(res).parent / "functions/button_callbacks.lua").read_text()
    lick = re.search(r"UI_CHIPLICK\[i\]\s*=([^\n]*)", calls)[1]  # the flame's second colour, from the chips colour and yellow
    GAME["lick"] = lua_expr(lick, {"G.C.UI_CHIPS[i]": "c", "G.C.YELLOW[i]": "y"})
    game = (pathlib.Path(res).parent / "game.lua").read_text()
    pos = lambda body: tuple(int(v) for v in re.search(r"\{\s*x\s*=\s*(\d+),\s*y\s*=\s*(\d+)", body).groups())
    rows = {m[1]: m[2] for m in re.finditer(r"^\s*((?:b|m|c)_\w+)\s*=\s*\{(.*)\},?\s*$", game, re.M)}
    order = lambda k: int(re.search(r"order\s*=\s*(\d+)", rows[k])[1])
    backs = sorted((k for k in rows if k.startswith("b_")), key=lambda k: ("omit = true" in rows[k], order(k)))
    BACKS[:] = [pos(rows[k]) for k in backs]  # kDecks order, then the challenge deck (left out of the list)
    CENTERS[:] = [pos(rows["c_base"])] + [pos(rows[k]) for k in sorted((k for k in rows if k.startswith("m_")), key=order)]  # blank, then run::Enhancement order
    sprite = lambda name, text=game: pos(re.search(r"\b%s\s*=\s*Sprite\(([^\n]*)" % name, text)[1])
    seals = game[game.index("shared_seals = {"):]
    SEALS[:] = [sprite(k, seals[:seals.index("}\n")]) for k in ("Red", "Gold", "Blue", "Purple")]  # run::Seal order
    STICKERS[:] = [sprite("shared_sticker_" + k) for k in ("eternal", "perishable", "rental")]
    # the main menu's swirl: the vort_speed it sends with the RED/BLUE colours
    GAME["menu_speed"] = float(re.search(r"vort_speed',\s*val\s*=\s*([\d.]+)\},\s*\{name = 'colour_1', ref_table = G.C, ref_value = 'RED'", game)[1])


ED_W, ED_FOIL, ED_SHINE, ED_ASPECT = 32, 16, 8, 71 / 95  # edition overlays: 32x32 4bpp, stretched over a card


def pack4(levels):
    """A list of 4bpp indices, row by row, as PS1 bytes (low nibble first)."""
    return bytes(levels[i] | levels[i + 1] << 4 for i in range(0, len(levels), 2))


def c15(r, g, b):
    """0..1 floats as a semi-transparent 15-bit colour (STP set, so the pass blends)."""
    q = lambda v: int(max(0.0, min(1.0, v)) * 31 + 0.5)
    return 0x8000 | q(b) << 10 | q(g) << 5 | q(r)


def edition_fx():
    """The overlay half of the edition passes (docs/edition-effects.md, tool T3), all drawn B + F/4 by main.cpp.
    Each shape is the user's shader's own value, read where effect() computes it; the frames and levels are ours:
    - foil.fs's maxfac: ED_FOIL frames over foil.x in [0, 2pi), y frozen; the card's own x picks the frame
    - holo.fs's grid (its fac): one still texture
    - voucher.fs's maxfac (booster.fs and negative_shine.fs are the same waves): ED_SHINE frames over x in [0, 2pi),
      with three CLUTs: Negative, Voucher, Booster
    Holo's and polychrome's colours aren't here: main.cpp recolours CLUTs per cell at run time."""
    uvs = [((x + 0.5) / ED_W, (y + 0.5) / ED_W) for y in range(ED_W) for x in range(ED_W)]
    sh = SHADERS["foil"]
    sh.U.update(texture_details=(0.0, 0.0, ED_ASPECT, 1.0), image_details=(ED_ASPECT, 1.0))  # the card's aspect
    maxfac = sh.function(returns="maxfac")
    foil = []
    for f in range(ED_FOIL):
        sh.U["foil"] = (2 * math.pi * f / ED_FOIL, 10.0)  # shortcut: y (the slow rays) frozen; frames over x only
        foil.append(pack4([min(15, int(maxfac(None, OPAQUE, uv, None) * 2.5)) for uv in uvs]))
    # level l: maxfac l / 2.5, the shader's colour there for a full-contrast texel (r = g = 1, b = 0); its blue x4 as the
    # GPU quarters the pass, clamped, r and g scaled with it so blue stays dominant, plus a faint lift of ours
    rest = sh.function(after="maxfac")
    def level(l):
        r, g, b, a = rest(tex=(1.0, 1.0, 0.0, 1.0), delta=1.0, maxfac=l / 2.5, uv=(0.5, 0.5), texture_coords=(0.5, 0.5))
        k = min(1.0, 4 * b * a) / b
        return c15(k * r + 0.1 * (l / 15), k * g + 0.1 * (l / 15), k * b)
    fclut = [0] + [level(l) for l in range(1, 16)]
    sh = SHADERS["holo"]
    sh.U["holo"] = (0.0, 0.0)
    grid = sh.function(returns="fac")
    lattice = [min(3, int(max(0.0, grid(None, OPAQUE, uv, None) - 0.2) * 10)) for uv in uvs]  # the thin middle of each line
    # its tint: what the shader's last step makes of white at full strength, clamped
    tint = sh.function(after="hsl")(tex=(0.0, 0.0, 0.0, 1.0), delta=1.0, hsl=(0.0, 0.0, 1.0, 1.0), colour=(1.0, 1.0, 1.0, 1.0),
                                    uv=(0.5, 0.5), texture_coords=(0.5, 0.5))
    lclut = [0] + [c15(*(0.7 * min(1.0, k) * l / 3 for k in tint[:3])) for l in range(1, 4)] + [0] * 12
    sh = SHADERS["voucher"]
    maxfac = sh.function(returns="maxfac")
    shine = []
    for f in range(ED_SHINE):
        sh.U["voucher"] = (2 * math.pi * f / ED_SHINE, 0.0)
        shine.append(pack4([min(15, int(max(0.0, maxfac(None, OPAQUE, uv, None) - 1.6) * 8)) for uv in uvs]))  # the bright crests only
    # our strengths for Negative, Voucher and Booster, a cool white
    sclut = [[0] + [c15(*(k * a * (l / 15) for k in (0.8, 0.8, 1.0))) for l in range(1, 16)] for a in (0.35, 0.6, 0.6)]
    return foil, fclut, pack4(lattice), lclut, shine, sclut


FLAME_W, FLAME_H, FLAME_FRAMES, FLAME_I = 32, 32, 8, 3.0  # flame.fs at a fixed intensity; the game scales the quad


def flame():
    """flame.fs: FLAME_FRAMES frames 0.1 s apart, 4bpp (0 = see-through), and two CLUTs: chips (blue) and mult (red).
    Each texel is a*colour_1 + b*colour_2; the (a, b) pairs are grouped into 15 levels both CLUTs share."""
    sh = SHADERS["flame"]
    # unit colours: the shader then returns (a, b, 0, alpha) for a*colour_1 + b*colour_2
    sh.U.update(amount=FLAME_I, id=1.0, colour_1=(1.0, 0.0, 0.0, 0.0), colour_2=(0.0, 1.0, 0.0, 0.0))
    effect = sh.function()
    frames, pairs = [], []
    for f in range(FLAME_FRAMES):
        sh.U["time"] = f * 0.1
        img = []
        for y in range(FLAME_H):
            row = []
            for x in range(FLAME_W):
                a, b, _, alpha = effect(None, None, ((x + 0.5) / FLAME_W, (y + 0.5) / FLAME_H), None)
                if alpha == 0:
                    row.append(None)
                    continue
                row.append(len(pairs))
                pairs.append((a, b))
            img.append(row)
        frames.append(img)
    # 15 levels: k-means on (a, b), started from the pairs sorted by b
    order = sorted(pairs, key=lambda q: q[1])
    cent = [order[(2 * i + 1) * len(order) // 30] for i in range(15)]
    near = lambda q: min(range(15), key=lambda i: (q[0] - cent[i][0]) ** 2 + (q[1] - cent[i][1]) ** 2)
    for _ in range(8):
        groups = [[] for _ in cent]
        for q in pairs:
            groups[near(q)].append(q)
        cent = [(sum(q[0] for q in g) / len(g), sum(q[1] for q in g) / len(g)) if g else cent[i] for i, g in enumerate(groups)]
    texels = []
    for img in frames:
        out = bytearray(FLAME_W * FLAME_H // 2)
        for y, row in enumerate(img):
            for x, q in enumerate(row):
                if q is not None:
                    out[(y * FLAME_W + x) // 2] |= (near(pairs[q]) + 1) << (4 * (x & 1))
        texels.append(out)
    cluts = []
    for c1 in (PAL["UI_CHIPS"], PAL["UI_MULT"]):
        c1 = [v / 255 for v in c1]
        c2 = [GAME["lick"](v, y) for v, y in zip(c1, (k / 255 for k in PAL["YELLOW"]))]  # the lick, with the yellow
        cl = [0] + [to15(tuple(int(max(0, min(1, a * u + b * v)) * 255) for u, v in zip(c1, c2)) + (255,), 0) or 1 for a, b in cent]
        cluts.append(cl)
    return cluts, texels


def swirl():
    """16-colour CLUT + SWIRL_FRAMES frames of 4bpp texels (left texel in the low nibble): splash.fs's smoke_res on the
    main menu (vort_offset 0, mid_flash 0) on a 320x240 screen, cut into 16 levels, and the shader's colour per level."""
    sh = SHADERS["splash"]
    sh.U.update(vort_speed=GAME["menu_speed"], vort_offset=0.0, mid_flash=0.0, love_ScreenSize=(320.0, 240.0, 0.0, 0.0))
    smoke, rest = sh.function(returns="smoke_res"), sh.function(after="smoke_res")
    def colour(r, c1, c2):
        sh.U.update(colour_1=tuple(v / 255 for v in c1) + (1.0,), colour_2=tuple(v / 255 for v in c2) + (1.0,))
        return tuple(int(min(255, v * 255)) for v in rest(smoke_res=r)[:3]) + (255,)
    levels = [RES_LO + (RES_HI - RES_LO) * i / 15 for i in range(16)]
    clut = [to15(lively(colour(r, PAL["RED"], PAL["BLUE"])) + (255,), 0) for r in levels]
    splash = [to15(lively(colour(r, PAL["BLUE"], PAL["WHITE"])) + (255,), 0) for r in levels]  # the splash's vortex (game.lua:1396)
    frames = []
    for f in range(SWIRL_FRAMES):
        sh.U["time"] = 20 + f / SWIRL_FPS  # past t~15 the vortex has settled into its steady spin
        out = bytearray(SWIRL_W * SWIRL_H // 2)
        for y in range(SWIRL_H):
            for x in range(SWIRL_W):
                r = smoke(None, None, None, (x * 2 + 1.0, y * 2 + 1.0))
                # one level of ordered dither: on a CRT the 16 bands blend into a smooth gradient
                d = BAYER[y % 4][x % 4] / 16 - 0.5 if CRT else 0
                i = max(0, min(15, round((r - RES_LO) / (RES_HI - RES_LO) * 15 + d)))
                out[(y * SWIRL_W + x) // 2] |= i << (4 * (x & 1))
        frames.append(out)
    return clut, frames, splash


BACKS, CENTERS, SEALS, STICKERS = [], [], [], []  # atlas cells, filled by load_inputs() from game.lua's pos fields
CENTER_BLOCK = [0, 1, 1, 2, 0, 0, 0, 2, 1]  # pack_layers: whites and greys with Glass; Bonus, Mult, Lucky; Wild, Gold
SHINE_FRAMES, SEAL_PX = 16, 14


def shrink(img, w, h):
    """Area-average an RGBA image to w x h, colour weighted by alpha."""
    H, W = len(img), len(img[0])
    out = []
    for y in range(h):
        y0, y1 = y * H // h, max(y * H // h + 1, (y + 1) * H // h)
        row = []
        for x in range(w):
            x0, x1 = x * W // w, max(x * W // w + 1, (x + 1) * W // w)
            px = [img[yy][xx] for yy in range(y0, y1) for xx in range(x0, x1)]
            a = sum(q[3] for q in px)
            row.append(tuple(int(sum(q[k] * q[3] for q in px) / a) if a else 0 for k in range(3)) + (a // len(px),))
        out.append(row)
    return out


PIP = 16  # docs/controls.md 3.1: gamepad_ui.png's 32 px cells at 16 px (12 loses the 2 px outlines), one 4bpp strip of 10, a CLUT each


def pad_pips(img, icons):
    """X O Square Triangle L1 R1 L2 R2 from row 3 (the PS4-style pips), Start and Select from row 1, then icons.png's
    trophy {x=3,y=0} and check mark {x=1,y=0} (66 px cells) -> [(clut, indices)]."""
    from crtcolour import median_cut
    out = []
    cells = [crop(img, col * 32, (32 if col >= 8 else 96), 32, 32) for col in range(10)] + [crop(icons, x * 66, 0, 66, 66) for x in (3, 1)]
    for cell in cells:
        cell = shrink(cell, PIP, PIP)
        solid = [p[:3] for row in cell for p in row if p[3] >= 128]
        pal = median_cut(solid, 15) if solid else []
        clut = [0] + [to15(c + (255,), 0) for c in pal] + [0] * (15 - len(pal))
        near = lambda p: 1 + min(range(len(pal)), key=lambda i: sum((p[k] - pal[i][k]) ** 2 for k in range(3)))
        out.append((clut, [near(p) if p[3] >= 128 else 0 for row in cell for p in row]))
    return out


def pip_rows(pips):
    """The strip row by row: pip i at x = i * PIP, as 4bpp bytes."""
    return [pack4([pips[i][1][y * PIP + x] for i in range(len(pips)) for x in range(PIP)]) for y in range(PIP)]


def voucher_shine(img, cw, ch, ox, oy, r):
    """voucher.fs over img (a piece of a cw x ch cell at (ox, oy)) for voucher.x = r, laid over it at the alpha the
    shader gives a fully opaque texel; img keeps its own alpha."""
    sh = SHADERS["voucher"]
    sh.U["voucher"] = (r, 0.0)
    effect = sh.function()
    out = []
    for y, row in enumerate(img):
        orow = []
        for x, q in enumerate(row):
            if q[3] < 128:
                orow.append(q)
                continue
            c = tuple(k / 255 for k in q[:3])
            t = effect((1.0, 1.0, 1.0, 1.0), lambda uv: c + (1.0,), ((ox + x + 0.5) / cw, (oy + y + 0.5) / ch), None)
            a = max(0.0, min(1.0, t[3]))
            orow.append(tuple(int(max(0, min(1, k * (1 - a) + tk * a)) * 255) for k, tk in zip(c, t)) + (q[3],))
        out.append(orow)
    return out


def small_layers(enh, deck, stk):
    """The small (36x48 and smaller) layers of a run card, card-layers.md 4.1: [(name, rgba rows, glass, dx, dy)]."""
    import cardpreview
    cell = lambda img, x, y: crop(img, x * CW, y * CH, CW, CH)
    base = cell(enh, 1, 0)
    live = lambda img: [[lively(q) + (q[3],) for q in row] for row in img]
    L = []
    for i, (x, y) in enumerate(CENTERS):
        img = cardpreview.perceptual(live(cell(enh, x, y)))
        if i == 4:  # Glass: its own alpha back (perceptual() makes it 0 or 255), so pack_layers sees the inside
            a = shrink(cell(enh, x, y), SW, SH)
            img = [[q[:3] + (a[yy][xx][3],) if q[3] else q for xx, q in enumerate(row)] for yy, row in enumerate(img)]
        L.append(("center", img, i == 4, 0, 0))
    lb = live(base)
    blank = cardpreview.keep_index(lb, cardpreview.perceptual(lb))
    for s in range(4):
        for r in range(13):
            front = cell(deck, r, s)
            full = live(over(front, base))
            small = cardpreview.keep_index(full, cardpreview.perceptual(full))
            alpha = shrink(front, SW, SH)
            # the front's own pixels: colour from the card as baked today; kept where the front is solid or the shrunk card
            # differs from the shrunk blank one (small pips fall under alpha 128 once averaged), but not on the border
            img = [[small[y][x] if alpha[y][x][3] >= 128 or (2 <= x < SW - 2 and 2 <= y < SH - 2 and small[y][x] != blank[y][x]) else (0, 0, 0, 0)
                    for x in range(SW)] for y in range(SH)]
            L.append(("front", img, False, 0, 0))
    for x, y in BACKS + [(4, 0)]:
        L.append(("back", cardpreview.perceptual(live(cell(enh, x, y))), False, 0, 0))
    seals = [live(shrink(crop(enh, x * CW + 14, y * CH + 15, 27, 27), SEAL_PX, SEAL_PX)) for x, y in SEALS]
    for sl in seals:
        L.append(("seal", sl, False, 0, 0))
    gold = crop(enh, SEALS[1][0] * CW + 14, SEALS[1][1] * CH + 15, 27, 27)
    for f in range(SHINE_FRAMES):
        L.append(("goldshine", live(shrink(voucher_shine(gold, CW, CH, 14, 15, 2 * math.pi * f / SHINE_FRAMES), SEAL_PX, SEAL_PX)), False, 0, 0))
    for x, y in STICKERS:
        st = shrink(cell(stk, x, y), SW, SH)
        ys = [yy for yy in range(SH) if any(q[3] >= 128 for q in st[yy])]
        xs = [xx for xx in range(SW) if any(st[yy][xx][3] >= 128 for yy in range(SH))]
        x0, y0, x1, y1 = min(xs), min(ys), max(xs) + 1, max(ys) + 1
        full = cell(stk, x, y)
        for f in range(SHINE_FRAMES):
            sh = shrink(voucher_shine(full, CW, CH, 0, 0, 2 * math.pi * f / SHINE_FRAMES), SW, SH)
            L.append(("sticker", live([row[x0:x1] for row in sh[y0:y1]]), False, x0, y0))
    return L


def pack_layers(L, pages):
    """Place the layers in the pages' free corners (zero extra RAM: kTexels is page-sized anyway), on one shared CLUT.
    Free: the strip v 190..237 (not page 4: the font), u 216..251 v 0..143, and u 213..254 v 144..189."""
    rects = []
    for p in range(9):
        if p != 4:
            rects += [(p, k * SW, SMALL_V, SW, SH) for k in range(7)]
        rects += [(p, 216, j * SH, SW, SH) for j in range(3)]
        rects.append((p, 213, 144, 42, 46))  # 42: u + w must stay under 256, the quads' far edge
    shelves = [[r, 0, 0, 0] for r in rects]  # rect, x, y, shelf height
    order = sorted(range(len(L)), key=lambda i: -(len(L[i][1]) * 100 + len(L[i][1][0])))
    at = [None] * len(L)
    for i in order:
        img = L[i][1]
        h, w = len(img), len(img[0])
        for sh in shelves:
            (p, u, v, rw, rh), x, y, sh_h = sh
            if x + w > rw:
                x, y, sh_h = 0, y + sh_h, 0
            if x + w <= rw and y + h <= rh:
                at[i] = (p, u + x, v + y, w, h)
                sh[1], sh[2], sh[3] = x + w, y, max(sh_h, h)
                break
        assert at[i], f"no room for small layer {i} ({L[i][0]})"
    # One CLUT of 16 blocks of 16. Each center and front uses one block, entry 0 unused, so its 7 edition cells
    # (edition-effects.md, `EdSlot`) sit 16 apart without landing on each other: centers in blocks 0..2, fronts in
    # 9..15, 7 apart, so a card's two layers share one slot too. Glass's inside gets 3 entries with STP set (it blends).
    # Seals have blocks 3 and 4 (Gold and its shine). Backs and stickers aren't recoloured: they take the nearest of
    # every entry, blocks 5..8 made for them.
    def block_of(i):
        n, kind = i - CENTER_OF[L[i][0]], L[i][0]
        if kind == "center":
            return CENTER_BLOCK[n]
        if kind == "front":
            s, r = divmod(n, 13)
            return 9 if r < 9 or r == 12 else 10 + (r - 9) * 2 + s % 2  # numbers and aces; J, Q, K by red/dark suit
        if kind in ("seal", "goldshine"):  # their own blocks, or the backs' colours crowd the gold out
            return 4 if kind == "goldshine" or n == 1 else 3
        return None
    CENTER_OF = {}
    for i, l in enumerate(L):
        CENTER_OF.setdefault(l[0], i)
    inside = lambda q, g: g and q[3] < 190
    px = lambda i, cond: [q[:3] for row in L[i][1] for q in row if q[3] >= 128 and cond(q)]
    c15 = lambda c, stp: ((c[0] >> 3) | (c[1] >> 3) << 5 | (c[2] >> 3) << 10 | stp) or 0x0421
    clut, pal = [0] * 256, [None] * 256  # pal: (rgb, glass inside) of each entry
    for blk in list(range(5)) + list(range(9, 16)):
        mine = [i for i in range(len(L)) if block_of(i) == blk]
        glassy = sum((px(i, lambda q, g=L[i][2]: inside(q, g)) for i in mine), [])
        solid = sum((px(i, lambda q, g=L[i][2]: not inside(q, g)) for i in mine), [])
        cols = [(c, False) for c in palette(solid, 15 - (3 if glassy else 0))] + [(c, True) for c in palette(glassy, 3)]
        for j, (c, gi) in enumerate(cols):
            clut[blk * 16 + 1 + j], pal[blk * 16 + 1 + j] = c15(c, 0x8000 if gi else 0), (c, gi)
    rest = sum((px(i, lambda q: True) for i in range(len(L)) if block_of(i) is None), [])
    for j, c in enumerate(palette(rest, 64)):
        clut[80 + j], pal[80 + j] = c15(c, 0), (c, False)
    near = {}
    def key(q, g, blk):
        if q[3] < 128:
            return 0
        gi = inside(q, g)
        k = (q[:3], gi, blk)
        if k not in near:
            # backs and stickers: any entry but the fronts' blocks 9..15, so High Contrast can repatch those (contrast_patch)
            cand = [e for e in (range(blk * 16 + 1, blk * 16 + 16) if blk is not None else range(144)) if pal[e] and pal[e][1] == gi]
            near[k] = min(cand, key=lambda e: sum((pal[e][0][j] - q[j]) ** 2 for j in range(3)))
        return near[k]
    drop = 0
    used, used_at = [], [0]
    for i, ((name, img, g, _, _), (p, u, v, w, h)) in enumerate(zip(L, at)):
        texels = pages[p][1]
        mine = set()
        for y, row in enumerate(img):
            for x, q in enumerate(row):
                texels[(v + y) * PAGE_W + u + x] = key(q, g, block_of(i))
                mine.add(texels[(v + y) * PAGE_W + u + x])
        used += sorted(mine - {0})
        used_at.append(len(used))
    return clut, at, used, used_at, drop



def contrast_patch(res, enh, pages, layers, small_at, small_clut):
    """High Contrast Cards (docs/settings-menu.md 3.2): the faces of 8BitDeck_opt2.png differ from 8BitDeck.png only in
    their suit-coloured pixels, so rather than a second atlas, each CLUT index a face uses gets the mean opt2 colour of
    the pixels it stands for: [(page, index, colour15)], page 255 = kSmallClut. Indices that anything but a face also
    uses are skipped and counted."""
    import cardpreview
    deck2 = read_png(f"{res}/textures/1x/8BitDeck_opt2.png")
    assert (deck2[0], deck2[1]) == (13 * CW, 4 * CH), "8BitDeck_opt2.png is not the expected 13x4 atlas"
    base = crop(enh, 1 * CW, 0, CW, CH)
    live = lambda img: [[lively(q) + (q[3],) for q in row] for row in img]
    faces2 = [live(over(crop(deck2, r * CW, s * CH, CW, CH), base)) for s in range(4) for r in range(13)]
    c15 = lambda acc, stp: ((acc[0] // acc[3] >> 3) | (acc[1] // acc[3] >> 3) << 5 | (acc[2] // acc[3] >> 3) << 10 | stp) or 0x0421
    patch, skipped = [], 0
    # Big cards, pages 0..8: 6 tiles each; the faces are cards 0..51, then the backs, which must keep their colours.
    for p in range(9):
        texels, clut = pages[p][1], pages[p][0]
        acc, other = {}, set()
        for i in range(6):
            c = p * 6 + i
            if c >= 54:
                break
            u, v = (i % 3) * CW, (i // 3) * CH
            for y in range(CH):
                for x in range(CW):
                    k = texels[(v + y) * PAGE_W + u + x]
                    if not k:
                        continue
                    if c >= 52:
                        other.add(k)
                    elif faces2[c][y][x][3] >= 128:
                        a = acc.setdefault(k, [0, 0, 0, 0])
                        q = faces2[c][y][x]
                        a[0] += q[0]; a[1] += q[1]; a[2] += q[2]; a[3] += 1
        for k, a in sorted(acc.items()):
            if k in other:
                skipped += 1
                continue
            col = c15(a, clut[k] & 0x8000)
            if col != clut[k]:
                patch.append((p, k, col))
    # Small fronts: kSmallClut is shared, so only indices that no other layer uses.
    lb = live(base)
    kinds = {}
    for (name, img, _, _, _), (p, u, v, w, h) in zip(layers, small_at):
        for y in range(h):
            for x in range(w):
                if img[y][x][3] >= 128:
                    kinds.setdefault(pages[p][1][(v + y) * PAGE_W + u + x], set()).add(name)
    acc = {}
    front = [i for i, l in enumerate(layers) if l[0] == "front"]
    for n, i in enumerate(front):
        full2 = faces2[n]
        small2 = cardpreview.keep_index(full2, cardpreview.perceptual(full2))
        img, (p, u, v, w, h) = layers[i][1], small_at[i]
        for y in range(h):
            for x in range(w):
                if img[y][x][3] >= 128:
                    k = pages[p][1][(v + y) * PAGE_W + u + x]
                    a = acc.setdefault(k, [0, 0, 0, 0])
                    q = small2[y][x]
                    a[0] += q[0]; a[1] += q[1]; a[2] += q[2]; a[3] += 1
    for k, a in sorted(acc.items()):
        if kinds.get(k) != {"front"}:
            skipped += 1
            continue
        col = c15(a, small_clut[k] & 0x8000)
        if col != small_clut[k]:
            patch.append((255, k, col))
    assert len(patch) * 4 < 2048, f"contrast patch too big: {len(patch)} entries"
    print(f"png2psx: high contrast patch {len(patch)} entries ({sum(e[0] == 255 for e in patch)} small), {skipped} shared indices skipped")
    return patch


def main():
    res, out = sys.argv[1], sys.argv[2]
    load_inputs(res)
    deck = read_png(f"{res}/textures/1x/8BitDeck.png")
    enh = read_png(f"{res}/textures/1x/Enhancers.png")
    logo = read_png(f"{res}/textures/1x/balatro.png")
    assert (deck[0], deck[1]) == (13 * CW, 4 * CH), "8BitDeck.png is not the expected 13x4 atlas"

    base = crop(enh, 1 * CW, 0, CW, CH)  # c_base: the blank card front
    cards = [over(crop(deck, r * CW, s * CH, CW, CH), base) for s in range(4) for r in range(13)]
    cards.append(crop(enh, 0, 0, CW, CH))  # b_red: the red deck back
    cards.append(crop(enh, 4 * CW, 0, CW, CH))  # what Back shows for a locked deck
    cards = [[[lively(q) + (q[3],) for q in row] for row in c] for c in cards]  # the CRT's colour boost; 255 colours need no dither
    chips = read_png(f"{res}/textures/1x/chips.png")
    chip_tiles = [(n * 29, 146, [[lively(q) + (q[3],) for q in row] for row in crop(chips, (n % 5) * 29, (n // 5) * 29, 29, 29)]) for n in range(8)]

    lw, lh = logo[0] * 2 // 3, logo[1] * 2 // 3
    logo_small = [[logo[2][y * 3 // 2][x * 3 // 2] for x in range(lw)] for y in range(lh)]
    assert lw <= PAGE_W and lh <= PAGE_H

    pages = []
    for p in range(9):
        tiles = [((i % 3) * CW, (i // 3) * CH, cards[p * 6 + i]) for i in range(6) if p * 6 + i < len(cards)]
        pages.append(quantize(tiles))
    assert len(cards) <= 54
    pages.append(quantize([(0, 0, logo_small)] + chip_tiles))

    stk = read_png(f"{res}/textures/1x/stickers.png")
    pips = pad_pips(read_png(f"{res}/textures/1x/gamepad_ui.png"), read_png(f"{res}/textures/1x/icons.png"))
    layers = small_layers(enh, deck, stk)
    small_clut, small_at, used, used_at, small_drop = pack_layers(layers, pages)
    patch = contrast_patch(res, enh, pages, layers, small_at, small_clut)

    with open(out, "w") as f:
        f.write("// Generated by tools/png2psx.py from balatro-src/resources. Do not commit.\n#pragma once\n#include <stdint.h>\n")
        f.write(f"constexpr int kPages = {PAGES}, kPageW = {PAGE_W}, kPageH = {PAGE_H};\n")
        f.write(f"constexpr int kCardW = {CW}, kCardH = {CH}, kLogoW = {lw}, kLogoH = {lh};\n")
        f.write(f"constexpr int kSmallW = {SW}, kSmallH = {SH}, kSmallV = {SMALL_V};\n")
        f.write("constexpr uint8_t kSmallPages[] = {" + ",".join(map(str, SMALL_PAGES)) + "};\n")
        f.write("alignas(4) static const uint16_t kCluts[kPages][256] = {\n")
        for clut, _, _ in pages:
            f.write("{" + ",".join(str(c) for c in clut) + "},\n")
        f.write("};\n")
        # The pages as LZ4 blocks, unpacked at boot (Viewer::createScene). The game reuses the array after that, so it is
        # TEXELS_MIN bytes at least, which the includer defines.
        packed = [lz4pack.compress(bytes(texels)) for _, texels, _ in pages]
        at = [sum(len(b) for b in packed[:i]) for i in range(len(packed) + 1)]
        f.write("constexpr uint32_t kTexelsAt[kPages + 1] = {" + ",".join(map(str, at)) + "};  // LZ4 block p: kTexelsAt[p] to [p + 1]\n")
        f.write(f"alignas(8) static const uint8_t kTexels[{at[-1]} > TEXELS_MIN ? {at[-1]} : TEXELS_MIN] = {{" + ",".join(str(b) for b in b"".join(packed)) + "};\n")
        fcluts, fframes = flame()
        f.write(f"constexpr int kFlameW = {FLAME_W}, kFlameH = {FLAME_H}, kFlameFrames = {FLAME_FRAMES};\n")
        f.write("alignas(4) static const uint16_t kFlameCluts[2][16] = {" + ",".join("{" + ",".join(map(str, c)) + "}" for c in fcluts) + "};\n")
        f.write("alignas(4) static const uint8_t kFlame[kFlameFrames][kFlameW * kFlameH / 2] = {\n")
        f.write("".join("{" + ",".join(map(str, t)) + "},\n" for t in fframes) + "};\n")
        lit = [(x, y) for t in fframes for y in range(FLAME_H) for x in range(FLAME_W) if t[(y * FLAME_W + x) // 2] >> 4 * (x & 1) & 15]
        f.write("constexpr int kFlameBox[4] = {%d, %d, %d, %d};  // the texels any frame shows: x0, y0, x1, y1 (exclusive)\n"
                % (min(x for x, _ in lit), min(y for _, y in lit), max(x for x, _ in lit) + 1, max(y for _, y in lit) + 1))
        foil, fclut, lattice, lclut, shine, shclut = edition_fx()
        f.write(f"constexpr int kEdW = {ED_W}, kFoilFrames = {ED_FOIL}, kShineFrames = {ED_SHINE};\n")
        f.write("alignas(4) static const uint16_t kFoilClut[16] = {" + ",".join(map(str, fclut)) + "};\n")
        f.write("alignas(4) static const uint16_t kLatticeClut[16] = {" + ",".join(map(str, lclut)) + "};\n")
        f.write("alignas(4) static const uint16_t kShineCluts[3][16] = {" + ",".join("{" + ",".join(map(str, c)) + "}" for c in shclut) + "};\n")
        f.write("alignas(4) static const uint8_t kFoil[kFoilFrames][kEdW * kEdW / 2] = {\n")
        f.write("".join("{" + ",".join(map(str, t)) + "},\n" for t in foil) + "};\n")
        f.write("alignas(4) static const uint8_t kShine[kShineFrames][kEdW * kEdW / 2] = {\n")
        f.write("".join("{" + ",".join(map(str, t)) + "},\n" for t in shine) + "};\n")
        f.write("alignas(4) static const uint8_t kLattice[kEdW * kEdW / 2] = {" + ",".join(map(str, lattice)) + "};\n")
        f.write("constexpr uint16_t kLayerUsedAt[] = {" + ",".join(map(str, used_at)) + "};\n")
        f.write("static const uint8_t kLayerUsed[] = {" + ",".join(map(str, used)) + "};\n")
        # small layers: centers (9), fronts (52), backs (16 + locked), seals (4), Gold Seal shine (16), stickers (3 x 16)
        first = {}
        for i, l in enumerate(layers):
            first.setdefault(l[0], i)
        f.write("constexpr int kCenterLayer = %d, kFrontLayer = %d, kBackLayer = %d, kSealLayer = %d, kGoldShineLayer = %d, kStickerLayer = %d;\n"
                % tuple(first[k] for k in ("center", "front", "back", "seal", "goldshine", "sticker")))
        f.write(f"constexpr int kLayers = {len(layers)}, kShineSteps = {SHINE_FRAMES}, kSealPx = {SEAL_PX};\n")
        f.write("struct Layer { uint8_t page, u, v, w, h, dx, dy; };\n")
        f.write("static const Layer kLayer[kLayers] = {" + ",".join("{%d,%d,%d,%d,%d,%d,%d}" % (p, u, v, w, h, l[3], l[4]) for l, (p, u, v, w, h) in zip(layers, small_at)) + "};\n")
        f.write("alignas(4) static const uint16_t kSmallClut[256] = {" + ",".join(map(str, small_clut)) + "};\n")
        f.write("struct ClutPatch { uint8_t page, index; uint16_t colour; };  // page 255 = kSmallClut\n")
        f.write(f"constexpr int kContrastPatches = {len(patch)};\n")
        f.write("static const ClutPatch kContrastPatch[] = {" + ",".join("{%d,%d,%d}" % e for e in patch) + "};\n")
        sclut, sframes, splash = swirl()
        f.write(f"constexpr int kSwirlW = {SWIRL_W}, kSwirlH = {SWIRL_H}, kSwirlFrames = {SWIRL_FRAMES}, kSwirlFps = {SWIRL_FPS};\n")
        f.write("alignas(4) static const uint16_t kSwirlClut[16] = {" + ",".join(map(str, sclut)) + "};\n")
        f.write("alignas(4) static const uint16_t kSplashClut[16] = {" + ",".join(map(str, splash)) + "};\n")
        f.write("alignas(4) static const uint8_t kSwirl[kSwirlFrames][kSwirlW * kSwirlH / 2] = {\n")
        for fr in sframes:
            f.write("{" + ",".join(map(str, fr)) + "},\n")
        f.write("};\n")
        f.write(f"constexpr int kPipPx = {PIP}, kPips = {len(pips)};\n")
        f.write("alignas(4) static const uint16_t kPipCluts[kPips][16] = {" + ",".join("{" + ",".join(map(str, c)) + "}" for c, _ in pips) + "};\n")
        f.write("alignas(4) static const uint8_t kPipTexels[kPips * kPipPx * kPipPx / 2] = {" + ",".join(map(str, b"".join(pip_rows(pips)))) + "};\n")
        version = open(f"{res}/../version.jkr").readline().strip()  # e.g. 1.0.1o-FULL: the copy's version, checked, no longer shown
        assert version.isprintable() and len(version) < 32
        # tinyfont atlas: 16x6 cells of 6x8, 4bpp, index 1 = white.
        fw, fh = 16 * tinyfont.CELL_W, 6 * tinyfont.CELL_H
        atlas, adv = bytearray(fw * fh // 2), []
        for code in range(32, 127):
            rows, a = tinyfont.glyph(code)
            adv.append(a)
            cx, cy = (code - 32) % 16 * tinyfont.CELL_W, (code - 32) // 16 * tinyfont.CELL_H
            for y, row in enumerate(rows):
                for x, px in enumerate(row):
                    if px == "#":
                        i = (cy + y) * fw + cx + x
                        atlas[i // 2] |= 1 << (4 * (i & 1))
        # The original's font, for the big text, in the atlas's three spare bits: a CLUT each picks it out.
        big = bigfont.load(f"{res}/fonts/m6x11plus.ttf")
        big_at = bigfont.pack(atlas, fw, fh, big)
        f.write(f"constexpr int kBigH = {bigfont.ROWS};\n")
        f.write("static const uint16_t kBigAt[95] = {" + ",".join(map(str, big_at)) + "};\n")
        f.write("static const uint8_t kBigAdvance[95] = {" + ",".join(str(a) for _, a in big) + "};\n")
        f.write(f"constexpr int kFontW = {fw}, kFontH = {fh}, kGlyphW = {tinyfont.CELL_W}, kGlyphH = {tinyfont.CELL_H};\n")
        f.write("alignas(4) static const uint8_t kFont[kFontW * kFontH / 2] = {" + ",".join(map(str, atlas)) + "};\n")
        f.write("static const uint8_t kFontAdvance[95] = {" + ",".join(map(str, adv)) + "};\n")
    print(f"png2psx: {len(layers)} small layers, small CLUT bits dropped {small_drop}")
    print(f"png2psx: {len(cards)} cards, logo {lw}x{lh}, colour bits dropped per page: {[d for _, _, d in pages]}")


if __name__ == "__main__":
    main()
