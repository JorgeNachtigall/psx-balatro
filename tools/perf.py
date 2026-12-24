#!/usr/bin/env python3
"""What dropped frames in a play, from its log (docs/performance.md).

  tools/perf.py [LOG]        the newest log in build/logs/, or this one
  tools/perf.py --keep DIR   stdin to a new log in DIR, each line stamped with the real time, and to the terminal
  tools/perf.py --test       check itself
"""
import collections
import datetime
import pathlib
import re
import sys

LOGS = pathlib.Path(__file__).resolve().parent.parent / "build/logs"
KEEP = 20
SLOW = re.compile(r"\[\d+/(\d+)\] slow frame: (\d+) vsyncs(?:, (\w+), frame (\d+): game (\d+) ms, draw (\d+) ms, rest (\d+) ms, "
                  r"ticks (\d+), vram (\d+) KB, cd (\d+), card (.*))?")
STAMP = re.compile(r"^(\d\d):(\d\d):(\d\d\.\d+) ")


def cause(game, draw, rest, ticks, vram, cd, card):
    """The likeliest one: the log says what was going on, not what each thing cost."""
    if card != "idle":
        return "card: " + card
    if vram >= 20:
        return "art sent to VRAM"
    if ticks > 2:
        return "catching up on game time"
    if cd not in (10, 12):  # sound.h: kPlaying, kWhere
        return "CD busy"
    return max((game, "game code"), (draw, "drawing code"), (rest, "GPU or interrupts"))[1]


def summary(lines):
    screen, slow, beats, missed = "?", [], [], 0
    for line in lines:
        at = STAMP.match(line)
        if m := re.search(r"\] screen (\w+)", line):
            screen = m[1]
        elif m := re.search(r"\] slow frames not kept: (\d+)", line):
            missed += int(m[1])
        elif m := SLOW.search(line):
            why = cause(*map(int, m.group(5, 6, 7, 8, 9, 10)), m[11].strip()) if m[3] else "not logged (older build)"
            slow.append((int(m[4] or m[1]), int(m[2]) - 1, m[3] or screen, why))
        elif (m := re.search(r"\] beat: (\d+) vsyncs", line)) and at:
            beats.append((int(at[1]) * 3600 + int(at[2]) * 60 + float(at[3]), int(m[1])))
    out = [f"Lost vsyncs: {sum(s[1] for s in slow)} in {len(slow)} slow frames" + (f" (and {missed} slow frames not kept)" if missed else "")]
    for title, i in (("By screen", 2), ("By cause", 3)):
        by = collections.Counter()
        for s in slow:
            by[s[i]] += s[1]
        out += ["", title] + [f"  {n:6}  {k}" for k, n in by.most_common()]
    moments = []  # slow frames less than half a second apart are one moment
    for s in slow:
        if moments and 0 <= s[0] - moments[-1][1] < 30 and s[2] == moments[-1][3]:
            moments[-1][1], moments[-1][2] = s[0], moments[-1][2] + s[1]
            moments[-1][4][s[3]] += s[1]
        else:
            moments.append([s[0], s[0], s[1], s[2], collections.Counter({s[3]: s[1]})])
    out += ["", "Worst moments"]
    for a, b, n, where, why in sorted(moments, key=lambda m: -m[2])[:10]:
        out.append(f"  {n:6}  {where}, frames {a} to {b}: {why.most_common(1)[0][0]}")
    speeds = [((v1 - v0) / 60 / ((t1 - t0) % 86400), t0) for (t0, v0), (t1, v1) in zip(beats, beats[1:]) if v1 > v0 and t1 != t0]
    out += ["", "Emulator speed (60 vsyncs a second is 100%)"]
    if speeds:
        low = [s for s in speeds if s[0] < 0.95]
        worst = min(speeds)
        t = int(worst[1])
        out.append(f"  average {100 * sum(s[0] for s in speeds) / len(speeds):.0f}%, lowest {100 * worst[0]:.0f}% at {t // 3600:02}:{t // 60 % 60:02}:{t % 60:02}; "
                   f"below 95% in {len(low)} of {len(speeds)} stretches of 5 s")
    else:
        out.append("  not logged")
    return out


def keep(folder):
    folder = pathlib.Path(folder)
    folder.mkdir(parents=True, exist_ok=True)
    name = folder / f"{datetime.datetime.now():%Y-%m-%d_%H-%M-%S}.log"
    with open(name, "w") as f:
        for old in sorted(folder.glob("????-??-??_??-??-??.log"))[:-KEEP]:
            old.unlink()
        for raw in sys.stdin.buffer:
            line = raw.decode(errors="replace")
            f.write(f"{datetime.datetime.now():%H:%M:%S.%f}"[:12] + " " + line)
            f.flush()
            print(line, end="", flush=True)


def test():
    new = "slow frame: {} vsyncs, {}, frame {}: game 1 ms, draw 9 ms, rest {} ms, ticks 1, vram {} KB, cd 10, card {}"
    lines = ["10:00:00.000 [1/1] beat: 0 vsyncs", "10:00:05.000 [9/9] beat: 300 vsyncs", "10:00:15.000 [9/9] beat: 600 vsyncs",
             "10:00:15.000 [9/99] " + new.format(4, "Shop", 50, 40, 0, "profile write"), "10:00:15.000 [9/99] " + new.format(3, "Shop", 55, 40, 0, "profile write"),
             "10:00:15.000 [9/99] " + new.format(2, "Table", 90, 2, 30, "idle"), "[5/200] screen Menu", "[5/210] slow frame: 6 vsyncs"]
    text = "\n".join(summary(lines))
    for want in ("Lost vsyncs: 11 in 4", "5  Shop, frames 50 to 55: card: profile write", "1  art sent to VRAM", "5  Menu", "average 75%, lowest 50% at 10:00:05", "in 1 of 2"):
        assert want in text, (want, text)
    print("perf ok")


if __name__ == "__main__":
    if "--test" in sys.argv:
        test()
    elif "--keep" in sys.argv:
        try:
            keep(sys.argv[2])
        except KeyboardInterrupt:
            pass
    else:
        logs = sorted(LOGS.glob("*.log"))
        path = pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else logs[-1] if logs else sys.exit(f"no logs in {LOGS} yet: play with `make run` first")
        print(path, *summary(path.read_text(errors="replace").splitlines()), sep="\n")
