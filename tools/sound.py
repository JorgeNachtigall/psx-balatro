#!/usr/bin/env python3
"""The game sounds from the user's copy, as PS1 audio (docs/sound.md).
usage: sound.py RESOURCES build/sounds.h   the effects as an SPU bank and the music as interleaved XA, in build/sound/
       sound.py disc GAME.ps-exe OUT.bin SKINS.bin   a disc image (and OUT.cue) with the game, both files and the face cards
       sound.py check                      decode what was built and compare it with the originals
Decoding is ffmpeg's; the ADPCM encoder and the disc writer are PCSX-Redux's (tools/sound.lua)."""
import array
import math
import pathlib
import re
import struct
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
from dbg import REDUX  # noqa: E402

DIR = ROOT / "build/sound"
SPU_BASE, SPU_SIZE = 0x1010, 512 * 1024  # capture buffers and PSYQo's dummy sample come first
SFX_LBA, SKINS_LBA, MUSIC_LBA = 64, 320, 512             # fixed, so the game needs no file system
SECTOR_FRAMES, XA_RATE = 18 * 112, 37800  # stereo frames in one 4-bit XA sector

# name: sample rate. Bright sounds keep more; dull ones lose nothing audible at 11025. Numbered ones stay in a row: code
# picks one with kCrumple1 + n.
BRIGHT, MID, DULL = 32000, 22050, 11025
SFX = {
    "button": MID, "cancel": DULL, "card1": MID, "cardFan2": MID, "cardSlide1": MID, "cardSlide2": MID,
    "chips1": MID, "chips2": MID, "coin1": BRIGHT, "coin2": BRIGHT, "coin3": BRIGHT, "coin6": BRIGHT, "coin7": BRIGHT,
    **{f"crumple{i}": MID for i in range(1, 6)}, "explosion_buildup1": DULL, "explosion_release1": MID,
    "foil1": MID, "foil2": MID, "generic1": MID, **{f"glass{i}": BRIGHT for i in range(1, 7)}, "gold_seal": MID,
    "gong": DULL, "highlight1": MID, "highlight2": MID, "holo1": DULL, "magic_crumple2": DULL, "magic_crumple3": DULL,
    "multhit1": MID, "multhit2": MID, "negative": DULL, "other1": MID, "paper1": MID, "polychrome1": MID, "slice1": MID,
    "tarot1": MID, "tarot2": MID, "timpani": DULL, **{f"voice{i}": MID for i in range(1, 12)},
    "whoosh1": DULL, "whoosh2": DULL, "win": DULL,
}
# name: (rate, start s, length s). The originals run 23 to 38 s, which the SPU's memory can't hold: a stretch of each, its end
# faded into its start.
LOOPS = {"ambientFire1": (DULL, 8, 3), "ambientFire2": (DULL, 8, 3), "ambientFire3": (DULL, 8, 3), "ambientOrgan1": (DULL, 6, 4)}
# Played from another's sample: the two stretches match at 0.99 (docs/sound-compression.md, section 3). Their pitches differ.
SHARED = {"ambientFire3": "ambientFire2"}
LUA = ROOT / "balatro-src"


def music():
    """One XA channel each, all in step, as the game's five tracks are. They always play at RESTART_MUSIC's pitch
    (engine/sound_manager.lua), so that is in the data; the last two at that times the game over's G.PITCH_MOD
    (functions/misc_functions.lua), on and off a boss."""
    per = re.findall(r"args\.per = (\d[\d.]*)", (LUA / "engine/sound_manager.lua").read_text())
    slow = re.findall(r"G\.STATE == G\.STATES\.GAME_OVER\) and (\d[\d.]*) or 1", (LUA / "functions/misc_functions.lua").read_text())
    assert len(per) == 1 and len(slow) == 1, (per, slow)
    p, s = float(per[0]), float(slow[0])
    return [(f"music{i}", p) for i in range(1, 6)] + [("music1", p * s), ("music5", p * s)]


def q(v):
    """A pitch or volume as the SPU code takes it: 4096 is 1 (main.cpp's q())."""
    return int(v * 4096 + 0.5)


def plays(lua):
    """Each play_sound('name', pitch[, volume]) in a piece of Lua: (name, q(pitch), q(volume)); a pitch may be a product."""
    out = []
    for m in re.finditer(r"play_sound\('(\w+)',\s*([^,)]*?)\s*(?:,\s*([\d.]+)\s*)?\)", lua):
        assert re.fullmatch(r"[\d.]+(\s*\*\s*[\d.]+)*", m[2]), m[0]
        out.append((m[1], q(math.prod(float(v) for v in m[2].split("*"))), q(float(m[3])) if m[3] else 4096))
    return out


def timed(lua):
    """The sound tables the game's code holds as single calls: the splash's first whoosh, the four loops' pitches, the
    editions' sounds and the unlock screen's (sounds.h)."""
    game, misc = (lua / "game.lua").read_text(), (lua / "functions/misc_functions.lua").read_text()
    card, ui = (lua / "card.lua").read_text(), (lua / "functions/UI_definitions.lua").read_text()
    ce = (lua / "functions/common_events.lua").read_text()
    body = game[game.index("function Game:splash_screen"):]
    whoosh = plays(re.search(r"play_sound\('whoosh1',[^\n]*", body)[0])[0]  # the first: the rest are the cards'
    line = re.search(r"AC\[k\]\.per = ([^\n]*)", misc)[1]
    per = dict(re.findall(r"k == '(\w+)'\)? and ([\d.]+)", line))
    assert len(per) == 3 and set(per) <= set(LOOPS), line
    loops = [q(float(per.get(n, re.search(r"or ([\d.]+)\s*$", line)[1]))) for n in LOOPS]
    eds = re.findall(r"if self\.edition\.(\w+) then (play_sound\([^)]*\))", card)
    assert [e for e, _ in eds] == ["foil", "holo", "polychrome", "negative"], eds  # run::Edition's order
    first = ce[ce.index("create_UIBox_card_unlock(G.P_CENTERS[key])"):]
    first = plays(first[:first.index("return true")])
    assert [p[0] for p in first] == ["foil1", "gong"], first
    # the Joker's: each event's delay, in frames; the dissolve's whoosh at its mean pitch. shortcut: the dissolve's random
    # crumple isn't played, as before; play it when the unlock screen gets a sound pass
    fn = ui[ui.index("function create_UIBox_card_unlock"):]
    fn = fn[:fn.index("\nfunction ", 1)]
    dissolve = re.search(r"play_sound\('whoosh2', math\.random\(\)\*([\d.]+) \+ ([\d.]+),\s*([\d.]+)\)", card[card.index("function Card:start_dissolve"):])
    joker = []
    for ev in fn.split("G.E_MANAGER:add_event(Event(")[1:]:
        if "joker_unlock_table == card.ID" not in ev: continue
        at = round(float(re.search(r"delay = ([\d.]+)", ev)[1]) * 60)
        if "start_dissolve" in ev: joker.append(("whoosh2", q(float(dissolve[2]) + float(dissolve[1]) / 2), q(float(dissolve[3])), at))
        joker += [(*p, at) for p in plays(ev)]
    assert len(joker) == 7 and [j[3] for j in joker] == sorted(j[3] for j in joker), joker
    return {"kSplashWhoosh": [(*whoosh, 0)], "kEditionSounds": [(*plays(c)[0], 0) for _, c in eds], "kUnlockSounds": [(*p, 0) for p in first],
            "kJokerUnlockSounds": joker}, loops
# The splash: its pad plays on under the menu, at music1's level. XA plays one channel, so channel 8 holds it: the intro
# (all channels, before the music, read straight into it) has the pad alone; in the music it is music1 with the pad's tail
# mixed in, then music1 alone, so the drive can move to channel 1 without a seam. INTRO is in units of 8 sectors: 260 =
# 13.87 s, which we measured as when the menu and music1 come. PAD and PAD_AT are read by splash() from the game.
INTRO = 260
PAD, PAD_AT, PAD_VOL = None, None, None


def splash(resources):
    """The splash screen's sounds, read from the user's game.lua (Game:splash_screen): sets PAD (name, pitch) and PAD_AT
    (its delay), and returns the others as (name, pitch, volume, start s) on the splash's clock. Our own timing model of
    the cards sucked in: each whooshes when its elastic shrink first reaches 0, which we measured at 7.5% of its time.
    They are mixed into the pad's channel, not the SPU, as one of them runs 24 s."""
    global PAD, PAD_AT, PAD_VOL
    game = (pathlib.Path(resources).parent / "game.lua").read_text()
    body = game[game.index("function Game:splash_screen"):]
    body = body[:body.index("\nfunction ", 1)]
    nums = lambda text: [float(v) for v in re.findall(r"(?<![\w.])(\d+\.?\d*)", text)]
    line = lambda pat: re.search(pat + r"[^\n]*", body)[0]
    calls = [(m[1], m[2]) for m in re.finditer(r"play_sound\('(\w+)',\s*([^\n]*)\)", body)]
    pad = next(c for c in calls if c[0].startswith("introPad"))
    delays = [float(v) for v in re.findall(r"delay = ([\d.]+)", body)]
    PAD, PAD_AT, PAD_VOL = (pad[0], nums(pad[1])[0]), delays[0], nums(pad[1])[1]
    first, cards, hits = nums(line(r"temp_del = temp_del or")), nums(line(r"for i = 1,")), nums(line(r"if temp_i <"))
    speed, pitch, step = nums(line(r"local speed =")), nums(line(r"local temp_pitch =")), nums(line(r"temp_del = temp_del \+"))
    named = {n: nums(a) for n, a in calls}
    out = [(n, *named[n][:2], PAD_AT + delays[1]) for n, a in calls if n in ("magic_crumple", "splash_buildup")]
    whoosh = nums(next(a for n, a in calls if n == "whoosh1" and "temp_pitch" in a))  # jitter, then volume and its fade
    long_at = nums(line(r"if temp_i =="))[0]
    t, seed = first[0], 1
    for i in range(1, int(min(cards[1] + 1, hits[0]))):
        seed = seed * 1103515245 + 12345 & 0x7fffffff  # math.random: unseeded in the original, fixed here
        at = t + 0.075 * (speed[0] - i * speed[1])
        out.append(("whoosh1", i * pitch[0] + pitch[1] + seed / 0x80000000 * whoosh[0], whoosh[1] * (1 - i / whoosh[3]), at))
        if i == long_at: out.append(("whoosh_long", *named["whoosh_long"][:2], at))
        t += max(1 / i, max(step[1] * (step[2] - i) / step[3], step[4]))
    return out


def decode(ogg, *args):
    r = subprocess.run(["ffmpeg", "-v", "error", "-i", str(ogg), *args, "-f", "s16le", "-"], stdout=subprocess.PIPE)
    if r.returncode: sys.exit(f"ffmpeg couldn't decode {ogg}")
    return array.array("h", r.stdout)


def effect(src, name, rate):
    pcm = decode(src / f"{name}.ogg", "-ac", "1", "-ar", str(rate))
    end = next((i for i in range(len(pcm) - 1, -1, -1) if abs(pcm[i]) > 32), 0) + 1  # -60 dB: the tail nobody hears
    return pcm[:end]


def loop(src, name, rate, start, length):
    n, fade = length * rate // 28 * 28, rate // 2  # whole ADPCM blocks, so it repeats without a click
    pcm = decode(src / f"{name}.ogg", "-ac", "1", "-ar", str(rate))[start * rate:start * rate + n + fade]
    out = pcm[:n]
    for i in range(fade):  # equal power
        t = i / fade * math.pi / 2
        out[i] = max(-32768, min(32767, round(pcm[i] * math.sin(t) + pcm[n + i] * math.cos(t))))
    return out


def redux(job, *args):
    DIR.mkdir(parents=True, exist_ok=True)
    error, done = DIR / "error.txt", DIR / "done.txt"
    error.unlink(missing_ok=True), done.unlink(missing_ok=True)
    call = ", ".join(repr(str(a)) for a in (job, *args))
    run = (f"local ok, e = xpcall(function() assert(loadfile({str(ROOT / 'tools/sound.lua')!r}))({call}) end, debug.traceback) "
           "local f = io.open(ok and 'done.txt' or 'error.txt', 'w') f:write(tostring(e)) f:close() PCSX.quit(0)")
    subprocess.run([REDUX, "-portable", "-noupdate", "-cli", "-exec", run], cwd=DIR, stdin=subprocess.DEVNULL,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=600)
    if not done.exists():
        sys.exit(f"sound.lua {job} stopped: " + (error.read_text() if error.exists() else "no output"))


def track(src, name, pitch, n):
    pcm = decode(src / f"{name}.ogg", "-af", f"asetrate={44100 * pitch:.0f},aresample={XA_RATE}", "-ac", "2")[:n]
    pcm.extend([0] * (n - len(pcm)))
    return pcm


def channels(src, sectors):
    """The 8 channels' stereo PCM, intro then music: the tracks, then music1 + the pad (the intro silent but for it).
    Also how many units of the music the pad's tail lasts."""
    others = splash(pathlib.Path(src).parent)  # sets PAD
    unit, intro = SECTOR_FRAMES * 2, INTRO * SECTOR_FRAMES * 2
    out = [array.array("h", bytes(intro * 2)) + track(src, n, p, sectors * unit) for n, p in music()]
    pad = track(src, *PAD, 60 * XA_RATE * 2)
    for name, pitch, vol, at in others:  # at their level against the pad's, which is music1's
        o = int((at - PAD_AT) * XA_RATE) * 2
        fx = track(src, name, pitch, len(pad) - o)
        k = vol / PAD_VOL
        pad[o:] = array.array("h", (max(-32768, min(32767, a + int(b * k))) for a, b in zip(pad[o:], fx)))
    lead = int(PAD_AT * XA_RATE) * 2
    head, tail = pad[:intro - lead], pad[intro - lead:]
    while tail and not any(tail[-unit:]): del tail[-unit:]
    mixed = out[0][intro:]
    mixed[:len(tail)] = array.array("h", (max(-32768, min(32767, a + b)) for a, b in zip(mixed, tail)))
    out.append(array.array("h", bytes(lead * 2)) + head + mixed)
    return out, (len(tail) + unit - 1) // unit


def build(resources, out):
    src = pathlib.Path(resources) / "sounds"
    DIR.mkdir(parents=True, exist_ok=True)
    sounds = [(n, r, False, effect(src, n, r)) for n, r in SFX.items()]
    sounds += [(n, r, True, loop(src, n, r, s, l)) for n, (r, s, l) in LOOPS.items() if n not in SHARED]
    with open(DIR / "sfx.pcm", "wb") as f, open(DIR / "sfx.txt", "w") as index:
        for name, rate, looped, pcm in sounds:
            pcm.extend([0] * (-len(pcm) % 28))
            index.write(f"{len(pcm) // 28} {int(looped)}\n")
            f.write(pcm.tobytes())
    redux("sfx")

    shortest = min(int(subprocess.run(["ffprobe", "-v", "error", "-show_entries", "stream=duration_ts", "-of", "csv=p=0", str(src / f"{n}.ogg")],
                                      capture_output=True, text=True, check=True).stdout) for n in {m[0] for m in music()})
    sectors = int(shortest / 44100 / music()[0][1] * XA_RATE) // SECTOR_FRAMES  # the game restarts them all when the first one ends
    chans, pad_end = channels(src, sectors)
    for i, pcm in enumerate(chans):
        with open(DIR / f"music{i}.pcm", "wb") as f: f.write(pcm.tobytes())
    redux("music", 8, INTRO + sectors)
    for i in range(8): (DIR / f"music{i}.pcm").unlink()

    at, where = SPU_BASE, {}
    for name, rate, looped, pcm in sounds:
        where[name] = at
        at += len(pcm) // 28 * 16 + (0 if looped else 16)  # a one-shot ends on a silent block that repeats
    rows = [(n, where[SHARED.get(n, n)], r, n in LOOPS) for n, r in [*SFX.items(), *((n, v[0]) for n, v in LOOPS.items())]]
    bank = (DIR / "SFX.BNK").stat().st_size
    assert bank == at - SPU_BASE, (bank, at - SPU_BASE)
    if at > SPU_SIZE: sys.exit(f"the effects need {at - SPU_SIZE} bytes more than the SPU has: lower some rates in SFX")
    with open(DIR / "SFX.BNK", "ab") as f: f.write(bytes(-bank % 2048))
    sfx_sectors = (bank + 2047) // 2048
    assert SFX_LBA + sfx_sectors <= SKINS_LBA
    ident = lambda n: "k" + "".join(p[0].upper() + p[1:] for p in n.split("_"))  # noqa: E731
    lines = ["// Generated by tools/sound.py from the user's copy of the game. See docs/sound.md.", "#pragma once", "#include <stdint.h>", "",
             "namespace snd {", "enum Sfx : uint8_t {"]
    lines += [f"    {ident(n)}," for n, *_ in rows] + ["    kSfxCount", "};"]
    lines += ["struct Sample { uint16_t at, pitch; };  // SPU address / 8; the SPU's pitch at per = 1 (4096 = 44100 Hz)",
              "constexpr Sample kSamples[kSfxCount] = {"]
    lines += [f"    {{{a // 8}, {round(r * 4096 / 44100)}}},  // {n}{', loops' if l else ''}" for n, a, r, l in rows] + ["};"]
    lines += [f"constexpr uint32_t kBankAt = {SPU_BASE}, kBankSectors = {sfx_sectors}, kBankLba = {SFX_LBA};  // 2048 bytes each",
              "// XA, file 1: one channel per track, in step. Double speed, 37800 Hz stereo, 8 channels interleaved.",
              "enum Track : uint8_t { kMusic1, kMusic2, kMusic3, kMusic4, kMusic5, kMusic1Slow, kMusic5Slow, kPad };",
              f"// The intro: {INTRO * 8} sectors before the music, kPad alone (the splash's introPad1, {PAD_AT} s in). kPad is music1 from kPadEnd on.",
              f"constexpr uint32_t kIntroLba = {MUSIC_LBA}, kMusicLba = {MUSIC_LBA + INTRO * 8}, kPadEnd = {MUSIC_LBA + INTRO * 8 + pad_end * 8};",
              f"constexpr uint32_t kMusicSectors = {sectors * 8};  // 150 sectors a second: {sectors * 8 / 150:.1f} s"]
    lists, loops = timed(pathlib.Path(resources).parent)
    lines += ["// The game's sound calls that come as small sets (tools/sound.py timed()): pitch and volume x 4096, wait in frames.",
              "struct Play { Sfx s; uint16_t per, vol; uint8_t wait; };"]
    for name, ps in lists.items():
        assert all(ident(p[0]) in {ident(n) for n, *_ in rows} for p in ps), ps
        lines.append(f"constexpr Play {name}[{len(ps)}] = {{" + ", ".join("{%s, %d, %d, %d}" % (ident(n), a, b, w) for n, a, b, w in ps) + "};")
    lines += [f"constexpr uint16_t kLoopPer[{len(loops)}] = {{{', '.join(map(str, loops))}}};  // the loops' pitches, in kAmbientFire1's order",
              "}  // namespace snd", ""]
    pathlib.Path(out).write_text("\n".join(lines))
    print(f"sounds: {len(rows)} effects, {bank} bytes of SPU memory, {SPU_SIZE - at} left; music {sectors * 8 / 150:.1f} s, {sectors * 8 * 2352 >> 20} MB")


def disc(exe, out, skins):
    out = pathlib.Path(out).resolve()
    (DIR / "SYSTEM.CNF").write_bytes(b"BOOT=cdrom:\\PSXPORT.EXE;1\r\nTCB=4\r\nEVENT=16\r\nSTACK=801FFFF0\r\n")
    redux("disc", pathlib.Path(exe).resolve(), out, SFX_LBA, MUSIC_LBA, pathlib.Path(skins).resolve(), SKINS_LBA)
    out.with_suffix(".cue").write_text(f'FILE "{out.name}" BINARY\n  TRACK 01 MODE2/2352\n    INDEX 01 00:00:00\n')
    print(f"disc: {out} ({out.stat().st_size >> 20} MB)")


# The check decodes with its own ADPCM decoder, written from the hardware's description, not with the encoder's code.
FILTERS = [(0, 0), (60, 0), (115, -52), (98, -55), (122, -60)]


def unpack(nibbles, shift, filt, state, out):
    a, b = FILTERS[filt]
    for n in nibbles:
        s = ((n - 16 if n > 7 else n) << 12 >> shift) + (state[0] * a + state[1] * b + 32 >> 6)
        s = max(-32768, min(32767, s))
        state[1], state[0] = state[0], s
        out.append(s)


def snr(a, b):
    noise = sum((x - y) ** 2 for x, y in zip(a, b)) or 1
    return 10 * math.log10((sum(x * x for x in a) or 1) / noise)


def check():
    bank, pcm = (DIR / "SFX.BNK").read_bytes(), array.array("h", (DIR / "sfx.pcm").read_bytes())
    at = src = 0
    bad, seams = [], []
    for name, line in zip([*SFX, *(n for n in LOOPS if n not in SHARED)], (DIR / "sfx.txt").read_text().splitlines(), strict=True):
        blocks, looped = map(int, line.split())
        out, state = [], [0, 0]
        for i in range(blocks):
            b = bank[at + i * 16:at + i * 16 + 16]
            unpack([n for x in b[2:] for n in (x & 15, x >> 4)], b[0] & 15, b[0] >> 4, state, out)
        flags = {bank[at + i * 16 + 1] for i in range(blocks - 1)}, bank[at + blocks * 16 - 15]
        if looped: assert bank[at + 1] & 4 and flags[1] & 3 == 3, (name, flags)
        else: assert not any(f & 1 for f in flags[0]) and bank[at + blocks * 16 + 1] & 1, (name, flags)
        db = snr(pcm[src:src + blocks * 28], out)
        if db < 12: bad.append(f"{name} {db:.0f} dB")
        if looped:  # the seam: the first block again, decoded from the end's state, as the voice plays it the second time
            again = []
            b = bank[at:at + 16]
            unpack([n for x in b[2:] for n in (x & 15, x >> 4)], b[0] & 15, b[0] >> 4, state, again)
            seam = max(abs(x - y) for x, y in zip(again, pcm[src:src + 28]))
            seams.append(f"{name} {seam}")
            if seam > 3000: bad.append(f"{name}'s seam off by {seam}")
        at, src = at + (blocks + (not looped)) * 16, src + blocks * 28
    print("effects: flags right;", "low quality: " + ", ".join(bad) if bad else "all at 12 dB or better", "; loop seams, worst error:", ", ".join(seams))

    xa = (DIR / "MUSIC.XA").read_bytes()
    src_dir = ROOT / "balatro-src/resources/sounds"
    sectors = len(xa) // 2336 // 8 - INTRO
    chans = channels(src_dir, sectors)[0]
    # Every channel whole, decoded by tools/xacheck.c (compiled here, the 8 at once): an error over LIMIT fails, as the
    # encoder's overflow did (docs/sound-pops.md 1: up to 29,772). Channel 7 is the splash's sounds, then music1 with the pad.
    LIMIT = 6000
    tool = DIR / "xacheck"
    if not tool.exists() or tool.stat().st_mtime < (ROOT / "tools/xacheck.c").stat().st_mtime:
        subprocess.run(["cc", "-O2", "-o", str(tool), str(ROOT / "tools/xacheck.c"), "-lm"], check=True)
    for ch, pcm in enumerate(chans):
        (DIR / f"check{ch}.pcm").write_bytes(pcm.tobytes())
    runs = [subprocess.Popen([str(tool), str(DIR / "MUSIC.XA"), str(ch), str(DIR / f"check{ch}.pcm"), str(LIMIT)], stdout=subprocess.PIPE, text=True) for ch in range(8)]
    failed = []
    for ch, (run, (name, pitch)) in enumerate(zip(runs, [*music(), ("the splash, then music1 + its tail", music()[0][1])])):
        out = run.communicate()[0].split()
        (DIR / f"check{ch}.pcm").unlink()
        if run.returncode or len(out) != 4: sys.exit(f"xacheck channel {ch} failed")
        db, over, worst, at = float(out[0]), int(out[1]), int(out[2]), float(out[3])
        print(f"music channel {ch}, {name} at {pitch}: {db:.1f} dB whole, {over} samples off by over {LIMIT}, worst {worst} at {at:.2f} s")
        if over: failed.append(ch)
    if failed: sys.exit(f"music channels {failed}: errors over {LIMIT} (the encoder's overflow?)")

    image = ROOT / "build/psx-port.bin"
    if image.exists() and image.stat().st_mtime > (DIR / "MUSIC.XA").stat().st_mtime:  # else it is from before
        with open(image, "rb") as f:
            def sector(lba):
                f.seek(lba * 2352)
                return f.read(2352)
            assert sector(16)[25:30] == b"CD001"
            assert b"".join(sector(SFX_LBA + i)[24:2072] for i in range(len(bank) // 2048)) == bank
            count = len(xa) // 2336
            for i in (0, 1, 6, 7, count // 2, count - 1): assert sector(MUSIC_LBA + i)[16:16 + 2332] == xa[i * 2336:][:2332], i
            assert sector(MUSIC_LBA)[:12] == b"\0" + b"\xff" * 10 + b"\0"
        print("disc: file system, bank and music are where sounds.h says")


if __name__ == "__main__":
    if sys.argv[1] == "disc": disc(*sys.argv[2:])
    elif sys.argv[1] == "check": check()
    else: build(*sys.argv[1:])
