#!/usr/bin/env python3
"""Compare our rules with the original's: phase 13 of docs/poker-hands.md.

  compare.py [N] [--start S]    play N random scenarios (default 30000) both ways and print what differs

Each scenario is a blind start, up to three hands or discards and maybe the end of the round, with random cards,
Jokers, bosses and money. psx/tests/replay.cpp plays it by our rules; original.lua with the Lua in balatro-src/, run by
PCSX-Redux's own LuaJIT. Scenario S is the same every time. Leaves its files in build/compare.
"""
import argparse
import collections
import pathlib
import platform
import random
import re
import subprocess
import sys

from dbg import REDUX, ROOT
from texts import handlist

DIR = ROOT / "build/compare"
# In JokerId order (collection order), by the game's keys (build/texts.h).
_KEYS = re.findall(r'"([^"]*)"', re.search(r"kJokerKeys\[150\] = \{(.*)\};", (ROOT / "build/texts.h").read_text())[1])
JOKERS = _KEYS
COPIERS = [JOKERS.index(k) for k in ("j_blueprint", "j_brainstorm")]  # the two that copy another
BLINDS = re.search(r"kBlindKeys\[\w+\] = \{(.*)\};", (ROOT / "build/setup.h").read_text())[1].replace('"', "").split(",")  # BlindId order
HANDS = handlist()  # the keys the game's code uses, in HandType order
MULT = {"j_trousers", "j_green_joker", "j_ride_the_bus", "j_ceremonial", "j_popcorn", "j_flash", "j_red_card"}
CHIPS = {"j_square", "j_runner", "j_wee", "j_ice_cream", "j_castle"}
XMULT = {"j_obelisk", "j_vampire", "j_lucky_cat", "j_caino", "j_glass", "j_hit_the_road", "j_ramen", "j_yorick", "j_hologram", "j_madness", "j_constellation", "j_campfire"}

# On an ARM Mac the emulator's LuaJIT rounds math.randomseed differently from the PC game in 1 roll of 200; match it here only.
FUSED = ["-DLUARNG_FUSED"] if platform.machine() == "arm64" else []
RUN = """local ok, e = xpcall(function() dofile("../../tools/original.lua") end, debug.traceback)
if not ok then local f = io.open("error.txt", "w") f:write(e) f:close() end PCSX.quit(0)"""


def scenario(no):
    r = random.Random(no)
    some = lambda p, options: r.choice(options) if r.random() < p else 0
    seed = "".join(r.choice("123456789ABCDEFGHIJKLMNPQRSTUVWXYZ") for _ in range(8))
    # The showdown boss that debuffs until a Joker is sold has no effect in ours yet, and the one that forces a card only acts when cards are drawn.
    blind = r.choice([0, 1]) if r.random() < 0.4 else r.choice([i for i, b in enumerate(BLINDS) if i > 1 and b not in ("bl_final_leaf", "bl_final_bell")])
    ranks = r.sample(range(2, 15), r.choice([1, 2, 3, 5, 13]))
    if r.random() < 0.25:
        low = r.randint(1, 9)
        ranks = [14 if x == 1 else x for x in range(low, low + 6) if x < 15]
    suits = r.sample(range(4), r.choice([1, 2, 4, 4]))
    marks = r.choice([0, 0.15, 0.5, 0.9])  # how many cards have something special
    enhancements = r.choice([list(range(1, 9)), list(range(1, 9)), [r.randint(1, 8)]])
    deck = [(r.choice(ranks), r.choice(suits), some(marks, enhancements), some(marks / 3, [1, 2, 3]), some(marks / 2, [1, 1, 2, 3, 4]),
             some(marks / 4, [5, 10, 35]), int(r.random() < 0.2)) for _ in range(r.choice([52, 52, 40, 47, 55, 60]))]
    jokers = []
    hands_total = r.randint(0, 40)
    for _ in range(r.choice([0, 1, 2, 3, 4, 5, 5, 6, 6])):
        i = r.randrange(len(JOKERS)) if r.random() < 0.85 else r.choice(COPIERS)  # more copies
        name = JOKERS[i]
        grown = (r.choice([0, 2, 4, 20]) if name in MULT else r.choice([5, 10, 24, 100]) if name in CHIPS else
                 r.choice([1.01, 1.02, 1.5, 2]) if name == "j_ramen" else r.choice([1, 1.2, 1.75, 3]) if name in XMULT else 0)
        if name == "j_popcorn": grown = r.choice([4, 8, 20])
        uses = r.randint(1, 10) if name == "j_selzer" else r.randint(1, 23) if name == "j_yorick" else 10
        jokers += [i, some(0.25, [1, 2, 3]), grown, uses, r.randint(0, hands_total), r.randrange(12)]
    steps = [r.choice("PPPD") for _ in range(r.choice([1, 1, 2, 3]))]
    plays, throws = steps.count("P"), steps.count("D")
    hand = r.sample(range(1, len(deck) + 1), 8)
    lines = [f"R {no} {seed} {r.randint(1, 7)} {blind} {r.choice([-7, 0, 4, 5, 13, 26, 80])} {{steps}} 0 {r.randint(0, 3)} {hands_total} {int(r.random() < 0.1)} "
             f"{r.randrange(4)} {r.randrange(4)} {r.randrange(4)} {r.choice(ranks)} {r.randrange(5, 12)}",
             " ".join(f"{r.choice([1, 1, 1, 2, 5])} {r.choice([0, 0, 1, 3, 7])}" for _ in range(12)),
             " ".join(str(v) for c in deck for v in c),
             " ".join(map(str, jokers)),
             " ".join(map(str, [plays + r.choice([0, 0, 1, 3]), throws + r.choice([0, 0, 2]), r.choice([0, 0, 0, 1]), r.choice([0, 0, 1]), *hand]))]
    if r.random() < 0.15:  # a straight in the first five, half of them flushes too
        low, suit, v = r.randint(1, 10), r.choice([None, r.randrange(4)]), lines[2].split()
        for i in range(5):
            at = (hand[i] - 1) * 7
            v[at] = str(14 if low + i == 1 else low + i)
            if suit is not None: v[at + 1] = str(suit)
        lines[2] = " ".join(v)
        steps[0] = "S"
    for s in steps:
        if s == "S":
            lines.append("P 1 2 3 4 5")
            continue
        lines.append(" ".join([s, *map(str, sorted(r.sample(range(1, 9), r.choice([1, 1, 2, 3, 4, 5, 5, 5, 5]))))]))
    if r.random() < 0.5:
        lines.append("E")
    lines[0] = lines[0].replace("{steps}", str(len(lines) - 5))
    return lines


def fields(line):
    tag, *rest = line.rstrip("\n").split(" ")
    f = dict(w.split("=", 1) for w in rest)
    if tag.endswith("E"):  # the original lets go of debuffs and the hand size a moment later, at the cash out
        del f["size"], f["hand"]
        f["jokers"], f["cards"] = f["jokers"].replace(":d:", "::"), re.sub(r"d(?=,|$)", "", f["cards"])
    return tag, f


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("n", nargs="?", type=int, default=30000)
    ap.add_argument("--start", type=int, default=0)
    ap.add_argument("--show", type=int, default=5, help="differing scenarios to print in full")
    a = ap.parse_args()
    DIR.mkdir(parents=True, exist_ok=True)
    for f in "original.txt", "ours.txt", "error.txt":
        (DIR / f).unlink(missing_ok=True)
    names = "|".join(JOKERS)
    all_ = {no: scenario(no) for no in range(a.start, a.start + a.n)}
    (DIR / "scenarios.txt").write_text("\n".join([names, "|".join(BLINDS), "|".join(HANDS), *(l for s in all_.values() for l in s)]) + "\n")
    subprocess.run(["c++", "-std=c++20", "-O1", "-Wall", "-ffp-contract=off", *FUSED, "-I", ROOT / "build", "-o", DIR / "replay", ROOT / "psx/tests/replay.cpp"], check=True)
    with open(DIR / "scenarios.txt") as i, open(DIR / "ours.txt", "w") as o:
        subprocess.run([DIR / "replay"], stdin=i, stdout=o, check=True)
    subprocess.run([REDUX, "-portable", "-noupdate", "-cli", "-exec", RUN], cwd=DIR, stdin=subprocess.DEVNULL,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=60 + a.n / 20)
    if (DIR / "error.txt").exists():
        sys.exit("original.lua stopped: " + (DIR / "error.txt").read_text())
    steps, bad, kinds, types = 0, {}, collections.Counter(), collections.Counter()
    with open(DIR / "original.txt") as x, open(DIR / "ours.txt") as y:
        for theirs, ours in zip(x, y, strict=True):
            (tag, t), (tag2, o) = fields(theirs), fields(ours)
            if tag != tag2:
                sys.exit(f"out of step: {tag} and {tag2}")
            no = int(tag.split(".")[0])
            steps += 1
            if tag.endswith("P"): types[HANDS[int(t["type"])]] += 1
            wrong = [k for k in t if t[k] != o[k]]
            if wrong and no not in bad:  # what follows a difference differs too
                bad[no] = (tag, {k: (t[k], o[k]) for k in wrong})
                kinds.update(wrong)
    if steps != sum(int(s[0].split()[6]) + 1 for s in all_.values()):
        sys.exit("some scenarios have no result")
    print(f"{a.n} scenarios, {steps} states, {sum(types.values())} hands:", ", ".join(f"{n} {k}" for k, n in types.most_common()))
    for no, (tag, wrong) in list(bad.items())[:a.show]:
        s = all_[no]
        js = s[3].split()
        print(f"\n{tag}  blind {BLINDS[int(s[0].split()[4])]}, Jokers: {', '.join(JOKERS[int(js[i])] for i in range(0, len(js), 6))}; steps {s[5:]}")
        for k, (t, o) in wrong.items():
            tl, ol = t.split(","), o.split(",")
            d = [f"{x} / {y}" for x, y in zip(tl, ol) if x != y] if len(tl) == len(ol) else [t[-400:], o[-400:]]
            print(f"  {k}: original / ours: {'; '.join(d[:6])}")
    print(f"\n{len(bad)} scenarios differ" + (f": {dict(kinds)}" if bad else ""))
    sys.exit(bool(bad))


if __name__ == "__main__":
    main()
