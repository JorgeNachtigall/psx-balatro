#!/usr/bin/env python3
"""Pull the run data (decks, stakes, blinds, their texts) out of the game's Lua into a C header.

usage: lua2psx.py <balatro-src dir> <out header>

The state shown is a fresh profile, as the game sets it up: each deck's and stake's `unlocked`
flag from game.lua, no wins. Texts come from localization/en-us.lua with their {C:...} colours.
"""
import math
import re
import sys

import colours

# Filled in main() from the user's globals.lua and misc_functions.lua: the markup colours the descriptions use, by stake.
COLOURS, STAKE_COLOURS, PALETTE = {}, [], {}


def parse_lua_table(src):
    """Enough of Lua to read a `return { ... }` data file."""
    tokens = re.findall(r'--\[\[.*?\]\]|--[^\n]*|"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'|-?\d+\.?\d*|[A-Za-z_]\w*|[{}\[\]=,;]', src, re.S)
    tokens = [t for t in tokens if not t.startswith("--")]
    pos = 0

    def value():
        nonlocal pos
        t = tokens[pos]
        pos += 1
        if t == "{":
            arr, obj = [], {}
            while tokens[pos] != "}":
                if tokens[pos] == "[":
                    pos += 1
                    k = value()
                    assert tokens[pos] == "]" and tokens[pos + 1] == "="
                    pos += 2
                    obj[k] = value()
                elif re.match(r"[A-Za-z_]", tokens[pos]) and tokens[pos + 1] == "=":
                    k = tokens[pos]
                    pos += 2
                    obj[k] = value()
                else:
                    arr.append(value())
                if tokens[pos] in ",;":
                    pos += 1
            pos += 1
            return obj if obj else arr
        if t[0] in "\"'":
            return bytes(t[1:-1], "utf-8").decode("unicode_escape")
        if t in ("true", "false"):
            return t == "true"
        if t == "nil":
            return None
        return float(t) if "." in t else int(t)

    assert tokens[pos] == "return"
    pos += 1
    return value()


def centers(game_lua, kind):
    """One-line P_CENTERS entries of a set, e.g. b_red = {name = ..., set = "Back", ...}."""
    out = []
    for m in re.finditer(r"^\s*(\w+)\s*=\s*\{(.*)\},?\s*$", game_lua, re.M):
        body = m.group(2)
        if not re.search(r"set\s*=\s*['\"]%s['\"]" % kind, body):
            continue
        get = lambda k: (re.search(r"\b%s\s*=\s*([^,}]+)" % k, body) or [None, None])[1]
        pos = re.search(r"pos\s*=\s*\{x\s*=\s*(\d+),\s*y\s*=\s*(\d+)\}", body)
        unlock = re.search(r"unlock_condition\s*=\s*\{([^}]*)\}", body)
        out.append({
            "key": m.group(1), "order": int(get("order")), "unlocked": get("unlocked").strip() == "true",
            "omit": (get("omit") or "").strip() == "true", "pos": (int(pos[1]), int(pos[2])),
            "unlock": {k: q or w for k, q, w in re.findall(r"(\w+)\s*=\s*(?:['\"]([^'\"]*)['\"]|(\w+))", unlock[1])} if unlock else None,
        })
    return sorted((c for c in out if not c["omit"]), key=lambda c: c["order"])


def blind_amounts(misc_lua):
    """Score targets for scaling 1, 2, 3 (get_blind_amount in misc_functions.lua): the table rows, the ante 0 value,
    and the constants of its formula past ante 8, all read from the function."""
    body = misc_lua[misc_lua.index("function get_blind_amount"):]
    body = body[:body.index("\nend")]
    code = "\n".join(l.split("--")[0] for l in body.splitlines())
    low = int(re.search(r"ante\s*<\s*1\s*then\s*return\s*(\d+)", code)[1])
    k = float(re.search(r"local\s+k\s*=\s*([\d.]+)", code)[1])
    b, e = re.search(r"amounts\[8\]\s*,\s*([\d.]+)\s*,\s*ante\s*-\s*8\s*,\s*1\s*\+\s*([\d.]+)\s*\*", code).groups()
    rows = [[low] + [int(x) for x in re.findall(r"\d+", t)] for t in re.findall(r"amounts\s*=\s*\{([^}]*)\}", code)]
    assert len(rows) == 3 and all(len(r) == 9 for r in rows), rows
    return rows, k, float(b), float(e)


def ante_bases(base, k, b, e):
    """Extends a row past ante 8, two significant digits each, up to where a double overflows."""
    out = [float(x) for x in base]
    try:
        for c in range(1, 100):
            amount = math.floor(base[8] * (b + (k * c) ** (1 + e * c)) ** c)
            unit = 10 ** (len(str(amount)) - 2)
            out.append(float(amount // unit * unit))
    except OverflowError:
        pass
    return out


def blinds(game_lua, desc, words):
    """P_BLINDS: Small, Big, then the bosses by key (the order the game's seeded pick uses)."""
    out = []
    for m in re.finditer(r"^\s*(bl_\w+)\s*=\s*\{name(.*)\},?\s*$", game_lua, re.M):
        key, body = m.groups()
        get = lambda k: re.search(r"\b%s\s*=\s*([\d.]+)" % k, body)[1]
        colour = re.search(r"boss_colour = HEX\('(\w{6})'\)", body)
        fmt = " ".join(desc[key]["text"]).replace("#1#", "%s")  # a boss that names a hand: the game fills it in
        text = fmt.replace("%s", words["High Card"])  # its hand at the start of a run
        if key == "bl_wheel":
            text = "1" + text  # the game puts the odds in front
        out.append({"key": key, "name": desc[key]["name"], "text": text, "fmt": fmt if "%s" in fmt else None, "mult": float(get("mult")),
                    "dollars": int(get("dollars")), "row": int(re.search(r"pos = \{x=0, y=(\d+)\}", body)[1]),
                    "boss": bool(colour), "finisher": "showdown = true" in body, "min": int(get("min")) if colour else 1,
                    "colour": int(colour[1], 16) if colour else 0})
    # get_blind_main_colour: 60% blue or orange, 40% black.
    mix = lambda a, b: sum(round((a >> s & 255) * 0.6 + (b >> s & 255) * 0.4) << s for s in (0, 8, 16))
    by_key = {b["key"]: b for b in out}
    assert PALETTE, "call load_colours(src) first"
    by_key["bl_small"]["colour"], by_key["bl_big"]["colour"] = mix(PALETTE["BLUE"], PALETTE["BLACK"]), mix(PALETTE["ORANGE"], PALETTE["BLACK"])
    return [by_key["bl_small"], by_key["bl_big"]] + sorted((b for b in out if b["boss"]), key=lambda b: b["key"])


def markup(lines, vars=()):
    """Localized lines -> list of [(rgb, text)] runs. Handles {C:x}, {V:n}, {} and #n#; drops s:/T:."""
    out = []
    for line in lines:
        for i, v in enumerate(vars):
            line = line.replace(f"#{i + 1}#", str(v[0] if isinstance(v, tuple) else v))
        runs, colour = [], COLOURS["default"]
        for part in re.split(r"(\{[^}]*\})", line):
            if part.startswith("{"):
                colour = COLOURS["default"]
                for attr in part[1:-1].split(","):
                    if attr.startswith("C:"):
                        colour = COLOURS.get(attr[2:], COLOURS["default"])
                    elif attr.startswith("V:"):
                        colour = vars[int(attr[2:]) - 1][1]
            elif part:
                runs.append((colour, part))
        out.append(runs)
    return out


# The #1# and #2# of the unlock texts: what each condition counts. shortcut: the "(#2#)" progress lines are left out.


def unlock_text(lines, u, loc):
    if not lines:
        return ""
    u = u or {}
    first = u.get("count") or u.get("ante") or u.get("n_rounds") or u.get("chips") or u.get("extra") or ""
    if first in loc["misc"]["poker_hands"]:  # a hand's key: its name
        first = loc["misc"]["poker_hands"][first]
    elif first.isdigit():
        first = f"{int(first):,}"
    second = u.get("suit") or (loc["descriptions"]["Enhanced"][u["e_key"]]["name"] if "e_key" in u else "")  # as the game's loc_vars
    out = []
    for line in lines:
        if "(#2#)" in line or "($#2#)" in line:
            continue
        line = line.replace("#1#", first).replace("#2#", second)
        out.append(re.sub(r"\{[^}]*\}", "", line))
    return " ".join(out)


def c_str(s):
    # control bytes (texts.py's colour codes) as 3-digit octal: a hex escape would swallow the letters after it
    return '"' + "".join("\\%03o" % ord(ch) if ord(ch) < 32 else ch for ch in s.replace("\\", "\\\\").replace('"', '\\"')) + '"'


def deck_vars(back_lua, game_lua, desc):
    """{deck key: its description's values}, from the loc_args lines of Back:generate_UI."""
    keys = {n: k for k, n in re.findall(r"^\s*(b_\w+)\s*=\s*\{name\s*=\s*\"([^\"]+)\"", game_lua, re.M)}
    configs = {k: parse_lua_table("return " + c) for k, c in re.findall(r"^\s*(b_\w+)\s*=.*?config\s*=\s*(\{[^{}]*(?:\{[^{}]*\}[^{}]*)*\})", game_lua, re.M)}
    out = {}
    for name, args in re.findall(r"name_to_check == '([^']+)' then\s*loc_args = \{(.*?)\}\s*\n\s*(?=elseif|end)", back_lua, re.S):
        key, vals = keys[name], []
        for a in re.findall(r"\s*(localize\{[^}]*\}|[^,]+)", args):
            a = a.strip()
            if a.startswith("localize"):
                vals.append(desc[re.search(r"set\s*=\s*'(\w+)'", a)[1]][re.search(r"key\s*=\s*'(\w+)'", a)[1]]["name"])
            elif "effect_config." in a:
                vals.append((-1 if a.startswith("-") else 1) * configs[key][a.split(".")[1]])
            else:
                vals.append(int(a))
        out[key] = vals
    return out


def load_colours(src):
    if PALETTE:
        return
    PALETTE.update(colours.palette(src))
    loc = colours.loc_colours(src, PALETTE)
    COLOURS.update({k: loc[k] for k in ("default", "attention", "blue", "red", "green", "money", "inactive", "white")})
    STAKE_COLOURS.extend(colours.stake_colours(src, PALETTE))


def main():
    src, out = sys.argv[1], sys.argv[2]
    load_colours(src)
    game = open(f"{src}/game.lua").read()
    loc = parse_lua_table(open(f"{src}/localization/en-us.lua").read())
    desc, words = loc["descriptions"], loc["misc"]["dictionary"]
    decks, stakes = centers(game, "Back"), centers(game, "Stake")
    assert len(decks) == 15 and len(stakes) == 8, (len(decks), len(stakes))
    by_key = {d["key"]: d for d in decks}
    # shortcut: png2psx only packs the first deck's back; pack the others when more decks can be unlocked
    assert all(d["pos"] == (0, 0) for d in decks if d["unlocked"])

    # Back:generate_UI: each deck's effect, and the condition shown while it's locked (the profile decides which).
    # The #n# values: Back:generate_UI's loc_args per deck (back.lua), with the decks' configs from game.lua.
    effect_vars = deck_vars(open(f"{src}/back.lua").read(), game, desc)
    for d in decks:
        d["name"] = desc["Back"][d["key"]]["name"]
        d["text"] = markup(desc["Back"][d["key"]]["text"], effect_vars.get(d["key"], ()))
        u = d["unlock"]
        if not u:
            d["lock"] = []
        elif u["type"] == "discover_amount":
            d["lock"] = markup(desc["Other"]["deck_locked_discover"]["text"], [u["amount"]])
        elif u["type"] == "win_deck":
            d["lock"] = markup(desc["Other"]["deck_locked_win"]["text"], [desc["Back"][u["deck"]]["name"]])
        elif u["type"] == "win_stake":
            s = int(u["stake"])
            d["lock"] = markup(desc["Other"]["deck_locked_stake"]["text"],
                               [(desc["Stake"][stakes[s - 1]["key"]]["name"], STAKE_COLOURS[s - 1])])
        else:
            raise SystemExit(f"unknown unlock type {u}")
    for s in stakes:
        s["name"] = desc["Stake"][s["key"]]["name"]
        s["text"] = markup(desc["Stake"][s["key"]]["text"])

    bl = blinds(game, desc["Blind"], loc["misc"]["poker_hands"])
    assert len(bl) == 30 and sum(b["finisher"] for b in bl) == 5

    # G.CHALLENGES: its entries, the commented-out test ones left out (the Stats screen's "of" for Challenges)
    chal = re.sub(r"--\[\[.*?\]\]--", "", open(f"{src}/challenges.lua").read(), flags=re.S)
    challenges = len(re.findall(r"^        id = 'c_", chal, re.M))
    assert challenges == 20, challenges

    with open(out, "w") as f:
        f.write("// Generated by tools/lua2psx.py from balatro-src. Do not commit.\n#pragma once\n#include <stdint.h>\n")
        f.write(f"constexpr int kChallengeCount = {challenges};\n")
        f.write("struct TextRun { uint32_t rgb; const char* text; };\nstruct Line { uint8_t count; TextRun runs[4]; };\n")
        f.write("struct Entry { const char* name; bool unlocked; uint8_t posX, posY; uint8_t lines; Line text[4]; uint8_t lockLines; Line lock[4]; };\n")
        lines = lambda text: ",".join("{%d,{%s}}" % (len(l), ",".join("{0x%06x,%s}" % (c, c_str(t)) for c, t in l)) for l in text)
        for label, items in (("kDecks", decks), ("kStakes", stakes)):
            f.write(f"static const Entry {label}[{len(items)}] = {{\n")
            for it in items:
                lock = it.get("lock", [])
                assert len(it["text"]) <= 4 and all(len(l) <= 4 for l in it["text"] + lock) and len(lock) <= 4, it["key"]
                f.write("  {%s,%s,%d,%d,%d,{%s},%d,{%s}},\n" % (c_str(it["name"]), str(it["unlocked"]).lower(), *it["pos"],
                                                              len(it["text"]), lines(it["text"]), len(lock), lines(lock)))
            f.write("};\n")
        # What a fresh profile has locked, by collection order, and the condition the collection shows for each.
        for label, kind, key in (("Joker", "Joker", "Joker"), ("Voucher", "Voucher", "Voucher")):
            items = centers(game, kind)
            f.write("static const bool k%sStartsLocked[%d] = {%s};\n" % (label, len(items), ",".join("01"[not it["unlocked"]] for it in items)))
            f.write("static const char* const k%sUnlock[%d] = {%s};\n" % (label, len(items), ",".join(
                c_str(unlock_text(desc[key][it["key"]].get("unlock"), it["unlock"], loc)) if not it["unlocked"] else '""' for it in items)))
        f.write("static const uint32_t kStakeColours[8] = {%s};\n" % ",".join("0x%06x" % c for c in STAKE_COLOURS))
        f.write("enum BlindId : uint8_t { %s, kBlindIds };\n" % ", ".join(f"BL_{i:02d}" for i in range(len(bl))))  # neutral ids, in kBlindDefs order
        f.write("constexpr const char* kBlindKeys[kBlindIds] = {%s};  // for the tools\n" % ",".join('"%s"' % b["key"] for b in bl))
        f.write("struct BlindDef { const char *name, *effect; double mult; int reward, minAnte; uint32_t colour; uint8_t row; bool boss, finisher; };\n")
        f.write("static const BlindDef kBlindDefs[kBlindIds] = {\n")
        for b in bl:
            f.write("  {%s,%s,%r,%d,%d,0x%06x,%d,%s,%s},\n" % (c_str(b["name"]), c_str(b["text"]), b["mult"], b["dollars"],
                    b["min"], b["colour"], b["row"], str(b["boss"]).lower(), str(b["finisher"]).lower()))
        named = [b["fmt"] for b in bl if b["fmt"]]
        assert len(named) == 1, named
        f.write("};\nconstexpr const char kBlindHandText[] = %s;  // the boss text that names a hand, as a format\n" % c_str(named[0]))
        rows, k, b, e = blind_amounts(open(f"{src}/functions/misc_functions.lua").read())
        bases = [ante_bases(row, k, b, e) for row in rows]
        n = min(map(len, bases))
        f.write("constexpr int kAnteBases = %d;\nstatic const double kAnteBase[3][kAnteBases] = {\n" % n)
        for row in bases:
            f.write("  {%s},\n" % ",".join(map(repr, row[:n])))
        f.write("};\n")
        # Jimbo's quips at game over (lq_1..10) and on a win (wq_1..7): misc.quips
        f.write("struct Quip { uint8_t count; const char* lines[4]; };\n")
        for name, prefix in (("kLoseQuips", "lq"), ("kWinQuips", "wq")):
            qs = [loc["misc"]["quips"][f"{prefix}_{i}"] for i in range(1, 1 + sum(k.startswith(prefix + "_") for k in loc["misc"]["quips"]))]
            assert all(len(q) <= 4 for q in qs)
            f.write(f"static const Quip {name}[{len(qs)}] = {{" + ",".join("{%d,{%s}}" % (len(q), ",".join(map(c_str, q))) for q in qs) + "};\n")
    print(f"lua2psx: {len(decks)} decks ({sum(d['unlocked'] for d in decks)} unlocked), {len(stakes)} stakes, {len(bl)} blinds")


if __name__ == "__main__":
    main()
