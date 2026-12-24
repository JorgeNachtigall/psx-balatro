#!/usr/bin/env python3
"""Cut the art of every Joker, Tarot, Planet, Spectral, Voucher, Booster pack and Tag out of the user's atlases, at the
positions game.lua gives (pos, and soul_pos for the floating layer of the Legendaries and three other cards).

usage: art.py <resources dir> <out header> [preview.png]
Each picture is a 36x48 tile, 4bpp with its own 16-colour CLUT (index 0 transparent): cards shrunk from 71x95 like the
small playing cards, Tags kept at their 34x34. In the game's order, as texts.py writes their names; the game uploads
the ones on screen to a VRAM cache. Nothing from the game is written to the repo: the header lands in build/.
"""
import pathlib
import re
import sys

import png2psx as p
import cardpreview
from crtcolour import lively, palette, indices

TW, TH = p.SW, p.SH  # 36x48
ATLAS = {"Joker": "Jokers", "Tarot": "Tarots", "Planet": "Tarots", "Spectral": "Tarots", "Voucher": "Vouchers",
         "Booster": "boosters", "Tag": "tags"}
COUNT = {"Joker": 150, "Tarot": 22, "Planet": 12, "Spectral": 18, "Voucher": 32, "Booster": 32, "Tag": 24}


def entries(game, prefix, set_):
    """[(key, pos, soul_pos or None)] in the game's order, as texts.py's keys()."""
    rows = re.findall(r"^\s*(%s_\w+)\s*=\s*\{(.*?)\}\s*,?\s*$" % prefix, game, re.M)
    rows = [(k, b) for k, b in rows if re.search(r"\border\s*=", b) and (set_ in ("Joker", "Tag") or re.search(r"set\s*=\s*['\"]%s['\"]" % set_, b))]
    rows.sort(key=lambda r: int(re.search(r"\border\s*=\s*(\d+)", r[1])[1]))
    xy = lambda b, f: (lambda m: (int(m[1]), int(m[2])) if m else None)(re.search(r"\b%s\s*=\s*\{\s*x\s*=\s*(\d+)\s*,\s*y\s*=\s*(\d+)" % f, b))
    return [(k, xy(b, "pos"), xy(b, "soul_pos")) for k, b in rows]


def frames16(frames, h=TH):
    """Frames of RGBA rows (at most TW x h) on one 16-colour CLUT (index 0 transparent), so playing them never changes
    it -> (CLUT, [TW*h/2 bytes of 4bpp texels each], [RGBA previews])."""
    frames = [[[lively(q) + (q[3],) for q in row] for row in img] for img in frames]
    pal = palette([q[:3] for img in frames for row in img for q in row if q[3] >= 128], 15)
    clut = [0] + [p.to15(c + (255,), 0) for c in pal]
    texels, previews = [], []
    for img in frames:
        out, preview = bytearray(TW * h // 2), [[(40, 40, 40, 255)] * TW for _ in range(h)]
        for y, row in enumerate(indices(img, pal)):
            for x, i in enumerate(row):
                if i is not None:
                    out[(y * TW + x) // 2] |= (i + 1) << (4 * (x & 1))
                    preview[y][x] = pal[i] + (255,)
        texels.append(out), previews.append(preview)
    return clut + [0] * (16 - len(clut)), texels, previews


def tile16(img):
    """RGBA rows (at most TW x TH) -> (16-entry 15-bit CLUT, TW*TH/2 bytes of 4bpp texels, RGBA preview)."""
    clut, (out,), (preview,) = frames16([img])
    return clut, out, preview


def shrink(img, w, h):
    """Area-average RGBA rows down to w x h; a pixel is see-through when most of what it covers is."""
    sh, sw, out = len(img), len(img[0]), []
    for y in range(h):
        y0, y1 = y * sh // h, max(y * sh // h + 1, (y + 1) * sh // h)
        row = []
        for x in range(w):
            x0, x1 = x * sw // w, max(x * sw // w + 1, (x + 1) * sw // w)
            px = [img[yy][xx] for yy in range(y0, y1) for xx in range(x0, x1)]
            solid = [q for q in px if q[3] >= 128]
            row.append(tuple(sum(q[k] for q in solid) // len(solid) for k in range(3)) + (255,) if len(solid) * 2 >= len(px) else (0, 0, 0, 0))
        out.append(row)
    return out


CHIP, CHIP_FRAMES = 34, 21  # BlindChips.png: a row of 21 frames of 34x34 a blind (game.lua:1010)
SIGN_W, SIGN_H, SIGN_FRAMES, SIGN_CUT = 113, 57, 4, 32  # ShopSignAnimation.png (game.lua:1011), shown at 96x48 in 3 tiles


def blind_rows(game):
    """BlindChips.png's row of each blind, in kBlindDefs' order (lua2psx.blinds): Small, Big, then the Bosses by key."""
    found = re.findall(r"^\s*(bl_\w+)\s*=\s*\{name(.*)\},?\s*$", game, re.M)
    row = {k: int(re.search(r"pos = \{x=0, y=(\d+)\}", b)[1]) for k, b in found}
    keys = ["bl_small", "bl_big"] + sorted(k for k, b in found if "boss_colour" in b)
    assert (row["bl_small"], row["bl_big"]) == (0, 1) and len(set(row.values())) == len(row), row  # one atlas row each
    return [row[k] for k in keys]


def main():
    res, out = pathlib.Path(sys.argv[1]), sys.argv[2]
    game = (res.parent / "game.lua").read_text()
    atlases = {}
    tiles, first, souls = [], {}, []
    for set_, n in COUNT.items():
        prefix = {"Joker": "j", "Voucher": "v", "Booster": "p", "Tag": "tag"}.get(set_, "c")
        rows = entries(game, prefix, set_)
        assert len(rows) == n, (set_, len(rows))
        # self-check: each set's first card sits at the atlas's top left (j_joker, c_fool, c_mercury, c_familiar...)
        assert rows[0][1] == {"Planet": (0, 3), "Spectral": (0, 4)}.get(set_, (0, 0)), (set_, rows[0])
        name = ATLAS[set_]
        if name not in atlases:
            atlases[name] = p.read_png(f"{res}/textures/1x/{name}.png")
        atlas = atlases[name]
        cut = (lambda x, y, a=atlas: p.crop(a, x * 34, y * 34, 34, 34)) if set_ == "Tag" else \
              (lambda x, y, a=atlas: cardpreview.perceptual(p.crop(a, x * p.CW, y * p.CH, p.CW, p.CH)))
        first[set_] = len(tiles)
        for i, (key, pos, soul) in enumerate(rows):
            tiles.append(tile16(cut(*pos)))
            if soul:
                souls.append((first[set_] + i, soul, cut))
    soul_of = {}
    for index, soul, cut in souls:  # the floating layers go after everything else
        soul_of[index] = len(tiles)
        tiles.append(tile16(cut(*soul)))
    # The shop sign: 4 frames shrunk to 96x48, each cut into 3 tiles 32 wide, all on one CLUT.
    sign = p.read_png(f"{res}/textures/1x/ShopSignAnimation.png")
    frames = [shrink(p.crop(sign, f * SIGN_W, 0, SIGN_W, SIGN_H), 3 * SIGN_CUT, TH) for f in range(SIGN_FRAMES)]
    cuts = [[r[x:x + SIGN_CUT] for r in img] for img in frames for x in range(0, 3 * SIGN_CUT, SIGN_CUT)]
    clut, texels, previews = frames16(cuts)
    first["Sign"] = len(tiles)
    tiles += [(clut, t, pv) for t, pv in zip(texels, previews)]
    strip = p.read_png(f"{res}/textures/1x/BlindChips.png")
    chips = [frames16([p.crop(strip, k * CHIP, row * CHIP, CHIP, CHIP) for k in range(CHIP_FRAMES)], CHIP)[:2] for row in blind_rows(game)]

    with open(out, "w") as f:
        f.write("// Generated by tools/art.py from balatro-src/resources. Do not commit.\n#pragma once\n#include <stdint.h>\n")
        f.write(f"constexpr int kArtW = {TW}, kArtH = {TH}, kTagSize = 34, kArtTiles = {len(tiles)};\n")
        for set_, i in first.items():
            f.write(f"constexpr int k{set_}Art = {i};  // the first {set_}'s tile; the rest follow in the game's order\n")
        f.write(f"constexpr int kSignTiles = {SIGN_FRAMES * 3}, kSignCut = {SIGN_CUT};  // frame f: kSignArt + 3f .. 3f + 2, left to right\n")
        f.write("// The tile drawn over a tile, for the cards whose figure floats above the card; 0: none.\n")
        f.write("constexpr uint16_t kSoulArt[][2] = {" + ",".join(f"{{{a},{b}}}" for a, b in soul_of.items()) + "};\n")
        f.write("alignas(4) static const uint16_t kArtCluts[kArtTiles][16] = {\n")
        f.write("".join("{" + ",".join(map(str, c)) + "},\n" for c, _, _ in tiles))
        f.write("};\nalignas(4) static const uint8_t kArtTexels[kArtTiles][kArtW * kArtH / 2] = {\n")
        f.write("".join("{" + ",".join(map(str, t)) + "},\n" for _, t, _ in tiles) + "};\n")
        f.write(f"// Blind chips: blind b's frame k is tile kChipArt + b * kChipFrames + k, 34 high, on its blind's CLUT.\n")
        f.write(f"constexpr int kChipArt = kArtTiles, kChipFrames = {CHIP_FRAMES}, kChipBlinds = {len(chips)}, kChipSize = {CHIP};\n")
        f.write("alignas(4) static const uint16_t kChipCluts[kChipBlinds][16] = {\n")
        f.write("".join("{" + ",".join(map(str, c)) + "},\n" for c, _ in chips))
        f.write("};\nalignas(4) static const uint8_t kChipTexels[kChipBlinds * kChipFrames][kArtW * kChipSize / 2] = {\n")
        f.write("".join("{" + ",".join(map(str, t)) + "},\n" for _, ts in chips for t in ts) + "};\n")
    if len(sys.argv) > 3:  # every tile in a sheet, 20 to a row, to look at
        cols = 20
        rows_ = (len(tiles) + cols - 1) // cols
        sheet = [[(0, 0, 0, 255)] * (cols * TW) for _ in range(rows_ * TH)]
        for i, (_, _, pv) in enumerate(tiles):
            for y in range(TH):
                for x in range(TW):
                    sheet[i // cols * TH + y][i % cols * TW + x] = pv[y][x]
        cardpreview.write_png(sys.argv[3], [[px for px in row for _ in range(2)] for row in sheet for _ in range(2)])
    print(f"art.py: {len(tiles)} tiles ({len(soul_of)} floating layers), {len(tiles) * (TW * TH // 2 + 32) // 1024} KB; "
          f"{len(chips)} blind chips, {len(chips) * (CHIP_FRAMES * TW * CHIP // 2 + 32) // 1024} KB")


if __name__ == "__main__":
    main()
