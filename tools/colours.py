#!/usr/bin/env python3
"""The game's palette (self.C in the user's globals.lua) as 0xRRGGBB numbers, and build/colours.h for the C++ side.
Names are flattened: RED, SECONDARY_SET_Tarot, RARITY_1 (Lua's arrays count from 1).
usage: colours.py SRC_DIR OUT.h"""
import pathlib
import re
import sys


def palette(src):
    text = (pathlib.Path(src) / "globals.lua").read_text()
    text = text[text.index("self.C = {"):]
    out, path, index = {}, [], [0]
    for line in text.splitlines()[1:]:
        line = re.sub(r"--.*", "", line).strip()
        if not line:
            continue
        if re.match(r"\w+\s*=\s*\{\s*$", line):  # a nested table
            path.append(line.split("=")[0].strip())
            index.append(0)
            continue
        if line.startswith("}"):
            if not path:
                break
            path.pop(), index.pop()
            continue
        m = re.match(r"(?:(\w+)\s*=\s*)?(HEX\(['\"](\w{6})\w*['\"]\)|\{([\d.,\s]+)\})", line)
        if not m:
            continue
        name = m[1]
        if name is None:
            index[-1] += 1
            name = str(index[-1])
        if m[3]:
            value = int(m[3], 16)
        else:
            r, g, b = (float(v) for v in m[4].split(",")[:3])
            value = round(r * 255) << 16 | round(g * 255) << 8 | round(b * 255)
        out["_".join(path + [name])] = value
    assert "RED" in out and "SECONDARY_SET_Tarot" in out and "HAND_LEVELS_1" in out, sorted(out)
    out["HAND_LEVELS_0"], out["UI_CHIPS"], out["UI_MULT"] = out["RED"], out["BLUE"], out["RED"]  # set right after the table
    return out


def _gc(pal, ref):
    """G.C.UI.TEXT_INACTIVE / G.C.RARITY[4] -> the flattened palette value."""
    return pal[re.sub(r"\[(\d+)\]", r".\1", ref[len("G.C."):]).replace(".", "_")]


def _misc(src):
    return (pathlib.Path(src) / "functions" / "misc_functions.lua").read_text()


def loc_colours(src, pal=None):
    """loc_colour's markup names to colours; "default" is its fallback."""
    pal = pal or palette(src)
    body = re.search(r"function loc_colour\(.*?\{(.*?)\}\s*return .*? or (G\.C\.[\w.]+)", _misc(src), re.S)
    out = {k: _gc(pal, v) for k, v in re.findall(r"(\w+)\s*=\s*(G\.C\.[\w.\[\]]+)", body[1])}
    out["default"] = _gc(pal, body[2])
    assert len(out) == 23, sorted(out)
    return out


def stake_colours(src, pal=None):
    """get_stake_col's list, by stake."""
    pal = pal or palette(src)
    body = re.search(r"function get_stake_col.*?\{(.*?)\}", _misc(src), re.S)[1]
    out = [_gc(pal, v) for v in re.findall(r"G\.C\.[\w.]+", body)]
    assert len(out) == 8, out
    return out


def shader_numbers(path, start, end=None, count=None):
    """Every number literal of one function of a .fs file, in source order (comments dropped); the count is checked so
    another version of the shader fails loudly."""
    text = re.sub(r"//[^\n]*", "", pathlib.Path(path).read_text())
    body = text[text.index(start):]
    body = body[:body.index(end)] if end else body
    n = [float(v) for v in re.findall(r"(?<![\w.])(\d+\.\d*|\.\d+|\d+)(?![\w.])", body)]
    assert len(n) == count, f"{path}: {len(n)} numbers, expected {count}: a different version of the shader"
    return n


def shader_constants(src):
    """The shader numbers main.cpp's fixed-point effects use, by name."""
    sh = pathlib.Path(src) / "resources" / "shaders"
    holo = shader_numbers(sh / "holo.fs", "vec4 effect(", count=71)
    poly = shader_numbers(sh / "polychrome.fs", "vec4 effect(", count=47)
    mask = shader_numbers(sh / "dissolve.fs", "vec4 dissolve_mask(", "vec4 effect(", count=62)
    bg = shader_numbers(sh / "background.fs", "vec4 effect(", count=39)
    field = [holo[i] for i in (9, 10, 12, 13, 15, 16, 18, 19, 20, 21, 22)]  # the field's six drift and five ring divisors
    assert field == [poly[i - 1] for i in (9, 10, 12, 13, 15, 16, 18, 19, 20, 21, 22)] == mask[14:16] + mask[17:19] + mask[20:22] + mask[23:28], field
    out = {f"FIELD_DIV_{i}": v for i, v in enumerate(field)}
    out.update(HOLO_TIME=holo[5], POLY_TIME=poly[4], HUE_FREQ=holo[26], HOLO_SAT=holo[48], HOLO_LIGHT_SCALE=holo[49],
               HOLO_LIGHT_FLOOR=holo[50], POLY_SAT_SPAN=poly[3], POLY_SAT_MAX=poly[29], DISSOLVE_T=mask[10],
               DISSOLVE_PI=mask[35], DISSOLVE_STRETCH=mask[7], DISSOLVE_DROP=mask[8], BG_CONTRAST_SCALE=bg[23],
               BG_CONTRAST_BASE=bg[25], BG_FADE=bg[36])
    assert holo[26] == poly[25] and bg[36] == bg[38], (holo[26], poly[25], bg[36], bg[38])
    foil = shader_numbers(sh / "foil.fs", "vec4 effect(", "return dissolve_mask", count=65)
    deb = shader_numbers(sh / "debuff.fs", "vec4 effect(", "return dissolve_mask", count=22)
    neg = shader_numbers(sh / "negative.fs", "vec4 effect(", "return dissolve_mask", count=17)
    flash = shader_numbers(sh / "flash.fs", "vec4 effect(", "return vec4", count=14)
    vortex = shader_numbers(sh / "vortex.fs", "vec4 position(", count=8)
    black = shader_numbers(sh / "splash.fs", "#define BLACK", "\n", count=9)  # k x (r, g, b) / 255
    assert flash[3] == flash[5] and flash[8] == flash[10] == flash[11], flash
    assert neg[5:11:2] == black[1:7:2] and neg[6:11:2] == black[2:7:2] == [255.0] * 3, (neg, black)
    out.update(POLY_Y=poly[28], FOIL_FLOOR=foil[2], FOIL_DIM=foil[58], DEBUFF_KEEP=deb[0], DEBUFF_RED=deb[1],
               DEBUFF_SAT=deb[17], DEBUFF_LIGHT=deb[18], NEG_HUE=neg[3], NEG_BLACK=neg[4], NEG_BLACK_R=neg[5],
               NEG_BLACK_G=neg[7], NEG_BLACK_B=neg[9], FLASH_T0=flash[3], FLASH_K1=flash[6], FLASH_T1=flash[8],
               FLASH_K2=flash[12], VORTEX_R=vortex[1], VORTEX_R_T=vortex[2], VORTEX_A=vortex[3], VORTEX_A_T=vortex[4],
               SPLASH_BLACK=black[0])
    return out


def rgb(value):
    return value >> 16 & 255, value >> 8 & 255, value & 255


def main():
    src, out = sys.argv[1], sys.argv[2]
    pal = palette(src)
    lines = ["// Generated by tools/colours.py from balatro-src. Do not commit.", "#pragma once", "#include <stdint.h>", "namespace gc {"]
    lines += [f"constexpr uint32_t {k} = 0x{v:06x};" for k, v in pal.items()]
    extra = {}
    m = re.search(r"overlay_colour\s*=\s*\{([\d.]+),\s*([\d.]+),\s*([\d.]+)", (pathlib.Path(src) / "functions" / "common_events.lua").read_text())
    extra["OVERLAY"] = sum(round(float(m[i + 1]) * 255) << (16 - 8 * i) for i in range(3))  # behind a tutorial step
    m = re.search(r"colours = \{G\.C\.WHITE, HEX\('(\w{6})'\), HEX\('(\w{6})'\)\}", (pathlib.Path(src) / "game.lua").read_text())
    extra["STARS_1"], extra["STARS_2"] = int(m[1], 16), int(m[2], 16)  # the planet pack's star particles
    lines += [f"constexpr uint32_t {k} = 0x{v:06x};" for k, v in extra.items()]
    loc = loc_colours(src, pal)
    from texts import LOC_COLOURS  # the markup's colour numbers; 0 is the caller's colour, dark_edition moves (0 here)
    loc.update({s.lower(): pal["SO_1_" + s] for s in ("Spades", "Hearts", "Clubs", "Diamonds")})  # G.C.SUITS as set at start (SO_1)
    table = [0] + [0 if n == "dark_edition" else loc[n] for n in LOC_COLOURS]
    lines.append(f"constexpr uint32_t LOC[{len(table)}] = {{{', '.join(f'0x{v:06x}' for v in table)}}};  // by markup colour number")
    lines.append("}  // namespace gc")
    lines.append("namespace fs {  // shader numbers (resources/shaders/*.fs)")
    lines += [f"constexpr double {k} = {v!r};" for k, v in shader_constants(src).items()]
    lines.append("}  // namespace fs")
    pathlib.Path(out).write_text("\n".join(lines) + "\n")
    print(f"colours: {len(pal)}")


if __name__ == "__main__":
    main()
