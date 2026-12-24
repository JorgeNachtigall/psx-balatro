#!/usr/bin/env python3
"""The face cards of Customize Deck (docs/customize-deck.md): the art of G.COLLABS, in both contrasts, for the disc.

usage: skins.py <resources dir> <out dir>      writes skins.bin and skins.h there
skins.bin, read whole at boot into the effects bank's old RAM: its id, the small faces' CLUTs, then LZ4 blocks, 3 a collab:
  the big J, Q, K side by side (213x95 in 214x96, 8bpp) after their two CLUTs (low, high contrast): both arts share the texels
  the small ones side by side (3 x 36x48, 8bpp), low contrast; then high contrast
Nothing from the game is written to the repo: both files land in build/.
"""
import pathlib
import re
import struct
import sys
import zlib
from concurrent.futures import ProcessPoolExecutor

import cardpreview
import lz4pack
import png2psx as p
from crtcolour import lively, palette
from lua2psx import parse_lua_table
from sound import MUSIC_LBA, SKINS_LBA
from texts import c_str

SUITS = ["Hearts", "Clubs", "Diamonds", "Spades"]  # run::Suit's order
BIG_W, BIG_H = 3 * p.CW + 1, p.CH + 1  # padded: VRAM takes 2 texels at a time, and an even number of those


def live(img):
    return [[lively(q) + (q[3],) for q in row] for row in img]


def options(lua):
    """G.COLLABS.options (globals.lua): {suit: ["collab_TW", ...]}, "default" left out."""
    body = lua[lua.index("self.COLLABS"):]
    return {s: re.findall(r"'(collab_\w+)'", re.search(r"\b%s\s*=\s*\{(.*?)\}" % s, body, re.S)[1]) for s in SUITS}


def block(suit):
    """The first of the suit's three 16-colour blocks: in 9..15 as every front (png2psx.pack_layers), for the edition cells."""
    return 10 + 3 * (suit & 1)


def big(low, high):
    """The two arts (rows of 3 faces) on one set of texels: an index stands for a pair of colours."""
    for drop in range(6):
        pairs = [[(p.to15(a, drop), p.to15(b, drop)) for a, b in zip(ra, rb)] for ra, rb in zip(low, high)]
        used = sorted({q for row in pairs for q in row} - {(0, 0)})
        if len(used) <= 255: break
    index = {q: i for i, q in enumerate([(0, 0)] + used)}
    cluts = [[0] + [q[k] for q in used] + [0] * (255 - len(used)) for k in (0, 1)]
    return struct.pack("<512H", *cluts[0], *cluts[1]) + b"".join(bytes(index[q] for q in row).ljust(BIG_W, b"\0") for row in pairs).ljust(BIG_W * BIG_H, b"\0"), drop


def small(cards, blank, blk):
    """The front layers as png2psx.small_layers makes them, each on 15 colours of its own -> (3 x 16 colours, texels)."""
    cluts, rows = [], [bytearray() for _ in range(p.SH)]
    for n, (front, full) in enumerate(cards):
        img = cardpreview.keep_index(full, cardpreview.perceptual(full))
        alpha = p.shrink(front, p.SW, p.SH)
        shown = [[alpha[y][x][3] >= 128 or (2 <= x < p.SW - 2 and 2 <= y < p.SH - 2 and img[y][x] != blank[y][x]) for x in range(p.SW)] for y in range(p.SH)]
        pal = palette([img[y][x][:3] for y in range(p.SH) for x in range(p.SW) if shown[y][x]], 15)
        near = lambda q: min(range(len(pal)), key=lambda e: sum((pal[e][k] - q[k]) ** 2 for k in range(3)))
        for y in range(p.SH):
            rows[y] += bytes((blk + n) * 16 + 1 + near(img[y][x]) if shown[y][x] else 0 for x in range(p.SW))
        cluts += [0] + [(c[0] >> 3 | c[1] >> 3 << 5 | c[2] >> 3 << 10) or 0x0421 for c in pal] + [0] * (15 - len(pal))
    return cluts, b"".join(rows)


def convert(res, base, blank, collab, blk):
    """-> (its small CLUTs, its three packed blocks, colour bits dropped)."""
    arts, cluts = [], []
    for contrast in (1, 2):
        img = p.read_png(f"{res}/textures/1x/collabs/{collab}_{contrast}.png")
        assert img[:2] == (3 * p.CW, p.CH), collab
        fronts = [p.crop(img, i * p.CW, 0, p.CW, p.CH) for i in range(3)]  # G.COLLABS.pos: Jack, Queen, King
        arts.append([(f, live(p.over(f, base))) for f in fronts])
    data, drop = big(*([sum((full[y] for _, full in art), []) for y in range(p.CH)] for art in arts))
    blocks = [data]
    for art in arts:
        c, texels = small(art, blank, blk)
        cluts += c
        blocks.append(texels)
    packed = [lz4pack.compress(b) for b in blocks]
    assert [lz4pack.decompress(b) for b in packed] == blocks
    return cluts, packed, drop


def main():
    res, out = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])
    enh = p.read_png(f"{res}/textures/1x/Enhancers.png")
    names = parse_lua_table((res / "../localization/en-us.lua").read_text())["misc"]["collabs"]
    opts = options((res / "../globals.lua").read_text())
    base = p.crop(enh, p.CW, 0, p.CW, p.CH)  # c_base: the blank card front
    blank = cardpreview.keep_index(live(base), cardpreview.perceptual(live(base)))

    count = {len(o) for o in opts.values()}
    assert count == {6}, count
    with ProcessPoolExecutor(4) as pool:
        made = list(pool.map(convert, *zip(*[(res, base, blank, collab, block(s)) for s, suit in enumerate(SUITS) for collab in opts[suit]])))
    cluts, blocks, drops = sum((m[0] for m in made), []), sum((m[1] for m in made), []), [m[2] for m in made]
    body = struct.pack(f"<{len(cluts)}H", *cluts)
    at = [4 + len(body)]
    for packed in blocks:
        body += packed
        at.append(at[-1] + len(packed))
    ident = zlib.crc32(body)
    data = struct.pack("<I", ident) + body
    sectors = (len(data) + 2047) // 2048
    assert SKINS_LBA + sectors <= MUSIC_LBA, f"skins.bin is {sectors} sectors"
    (out / "skins.bin").write_bytes(data.ljust(sectors * 2048, b"\0"))
    (out / "skins.h").write_text("\n".join([
        "// Generated by tools/skins.py from balatro-src. Do not commit.", "#pragma once", "#include <stdint.h>",
        f"constexpr int kSkins = 7, kSkinBigW = {BIG_W}, kSkinBigH = {BIG_H};  // a suit's choices, 0 the default faces",
        f"constexpr uint32_t kSkinId = {ident}u, kSkinLba = {SKINS_LBA}, kSkinSectors = {sectors};",
        "constexpr int skinBlock(int suit) { return 10 + 3 * (suit & 1); }  // where its small faces' colours start, in 16s",
        f"constexpr uint32_t kSkinAt[{len(at)}] = {{{','.join(map(str, at))}}};  // LZ4 blocks: big, small low, small high contrast; by suit, by choice",
        "constexpr const char* kSkinNames[4][kSkins] = {" + ",".join("{" + ",".join(c_str(names[s][str(i + 1)].replace("\xe2\x80\x99", "'")) for i in range(7)) + "}" for s in SUITS) + "};", ""]))
    print(f"skins: {len(drops)} collabs, {len(data)} bytes, {sectors} sectors; colour bits dropped {drops}")


if __name__ == "__main__":
    main()
