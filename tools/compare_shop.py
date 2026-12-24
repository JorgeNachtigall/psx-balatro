#!/usr/bin/env python3
"""Plays random shops by our rules and by the game's own Lua, and prints every difference. Needs only PCSX-Redux.

usage: compare_shop.py [N=2000] [--start S] [--show 3]
"""
import argparse
import random
import re
import subprocess
import sys

from compare import DIR, FUSED, REDUX, ROOT

GAME = (ROOT / "balatro-src/game.lua").read_text()


def keys(prefix):
    rows = re.findall(r"^\s*(%s_\w+)\s*=\s*\{.*?\border\s*=\s*(\d+)" % prefix, GAME, re.M)
    return [k for k, _ in sorted(rows, key=lambda r: int(r[1]))]


JOKERS, VOUCHERS, TAGS = keys("j"), keys("v"), keys("tag")
assert (len(JOKERS), len(VOUCHERS), len(TAGS)) == (150, 32, 24)
SHOP_TAGS = [TAGS.index(t) for t in ("tag_uncommon", "tag_rare", "tag_negative", "tag_foil", "tag_holo", "tag_polychrome", "tag_voucher", "tag_coupon", "tag_d_six")]
# Those the shop asks, and some it doesn't.
USEFUL = ["j_credit_card", "j_chaos", "j_egg", "j_hallucination", "j_ring_master", "j_astronomer", "j_perkeo", "j_hologram", "j_campfire", "j_flash",
          "j_red_card", "j_constellation", "j_caino", "j_glass", "j_oops", "j_blueprint", "j_brainstorm", "j_joker", "j_banner", "j_todo_list"]


def scenario(no):
    r = random.Random(no)
    seed = "".join(r.choice("123456789ABCDEFGHIJKLMNPQRSTUVWXYZ") for _ in range(8))
    owned = [v for v in range(32) if v not in (26, 27) and r.random() < 0.15]
    owned += [v - 1 for v in owned if v % 2 and v - 1 not in owned]
    jokers = [JOKERS.index(k) for k in r.sample(USEFUL, r.randint(0, 4))]
    played = "".join(str(r.choice([0, 0, 1, 2, 3])) for _ in range(12))
    tags = [r.choice(SHOP_TAGS) for _ in range(r.choice([0, 0, 1, 2, 3]))]
    acts = []
    for _ in range(r.randint(4, 14)):
        what = r.choice("RRBBBUUVKKKTTTTTXSCIIIIL")
        n = r.randint(1, 2 if what in "VK" else 3 if what in "BUCI" else 5)
        picks = r.sample(range(1, 9), r.choice([1, 1, 2, 2, 3])) if what in "TI" else []
        acts.append(what + ".".join(map(str, [n, *picks])) if what not in "RXL" else what)
    head = [str(no), seed, str(r.choice([1, 1, 2, 5])), str(r.choice([1, 1, 4, 7, 8])), str(r.choice([0, 8, 30, 100, 500]))]
    line = lambda f, g, t: " ".join(head + [",".join(f) or "-", ",".join(g) or "-", played, ",".join(t) or "-"] + acts)
    owned.sort()
    return (line([VOUCHERS[v] for v in owned], [JOKERS[j] for j in jokers], [TAGS[t] for t in tags]),
            line([str(v) for v in owned], [str(j + 1) for j in jokers], [str(t) for t in tags]))


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("n", nargs="?", type=int, default=2000)
    p.add_argument("--start", type=int, default=0)
    p.add_argument("--show", type=int, default=3)
    a = p.parse_args()
    DIR.mkdir(parents=True, exist_ok=True)
    made = [scenario(no) for no in range(a.start, a.start + a.n)]
    (DIR / "shop.txt").write_text("".join(x + "\n" for x, _ in made))
    lua = (ROOT / "tools/original.lua").read_text()
    lua = lua[:lua.index('local lines = io.lines("scenarios.txt")')] + 'dofile(SRC .. "tag.lua") dofile(SRC .. "functions/button_callbacks.lua")\nG.HUD_tags = {}\nTag.remove = Tag.remove_from_game\ncreate_shop_card_ui = nop\n'
    lua += 'function Tag:yep(_, _, f) G.E_MANAGER:add_event{func = f} end\n'
    ui = (ROOT / "balatro-src/functions/UI_definitions.lua").read_text()  # that file is all drawing but for this
    lua += ui[ui.index("function create_card_for_shop"):ui.index("function create_shop_card_ui")]
    for f in ("get_next_voucher_key", "calculate_reroll_cost", "add_tag"):  # the hand comparison leaves these out
        lua = lua.replace(f', "{f}"', "", 1)
    (DIR / "shop.lua").write_text(lua + (ROOT / "tools/original_shop.lua").read_text())
    (DIR / "error.txt").unlink(missing_ok=True)
    subprocess.run(["c++", "-std=c++20", "-O1", "-Wall", "-ffp-contract=off", *FUSED, "-I", ROOT / "build", "-o", DIR / "replay_shop", ROOT / "psx/tests/replay_shop.cpp"], check=True)
    ours = subprocess.run([DIR / "replay_shop"], input="".join(x + "\n" for _, x in made), capture_output=True, text=True, check=True).stdout.splitlines()
    run = 'local ok, e = xpcall(function() dofile("shop.lua") end, debug.traceback) if not ok then local f = io.open("error.txt", "w") f:write(e) f:close() end PCSX.quit(0)'
    subprocess.run([REDUX, "-portable", "-noupdate", "-cli", "-exec", run], cwd=DIR, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=60 + a.n / 10)
    if (DIR / "error.txt").exists():
        sys.exit("original_shop.lua stopped: " + (DIR / "error.txt").read_text())
    theirs = (DIR / "original.txt").read_text().splitlines()
    assert len(ours) == len(theirs), (len(ours), len(theirs))
    bad, kinds = {}, {}
    for x, y in zip(theirs, ours):
        tag, no = x.split(" ")[0], int(x.split(".")[0])
        wrong = [(u, v) for u, v in zip(x.split(" ")[1:], y.split(" ")[1:]) if u != v]
        if not wrong or no in bad:
            continue
        bad[no] = wrong
        for u, _ in wrong:
            kinds[u.split("=")[0]] = kinds.get(u.split("=")[0], 0) + 1
        if len(bad) <= a.show:
            print(tag, made[no - a.start][0])
            for u, v in wrong:
                s, t = (z.split("=", 1)[1].split(",") for z in (u, v))
                print("  ", u.split("=")[0], "original:", [k for k in s if k not in t][:4] or s[:6], "ours:", [k for k in t if k not in s][:4] or t[:6])
    print(f"{a.n} shops, {len(ours)} states; {len(bad)} differ {kinds or ''}")
    sys.exit(bool(bad))


if __name__ == "__main__":
    main()
