#!/usr/bin/env python3
"""Drive the game in PCSX-Redux from the terminal and read its state as JSON.

  dbg.py start [--gui]        (re)start our own emulator, headless unless --gui
  dbg.py state                print the game state
  dbg.py press Down X Start   press buttons, let the animations finish, print the state (+X holds X, -X lets go)
         [--wait N]           ... after N more frames
         [--now]              ... and stop there, even mid-animation (then shot it)
  dbg.py jokers NAME[:edition][:sticker] ...
                              own exactly these Jokers, left to right (names as the game shows them, quoted if
                              they have spaces; none = none; an unknown name lists them)
  dbg.py hand KS:glass:red 9H:lucky:foil
                              turn the leftmost cards in hand into these: rank, suit, then any enhancement,
                              edition and seal ("gold" is the Gold Card, "goldseal" the seal)
  dbg.py boss NAME            jump to that boss's select screen (start a run first; quote a name with spaces)
  dbg.py plasma               play the current run by the rules of the deck that balances chips and mult
  dbg.py money 50             have this much money
  dbg.py profile all|reset    unlock everything, or a fresh profile; profile stat c_losses 5 sets a career stat
  dbg.py profile challenges 5  this many challenges open (Unlock All off); profile done 9: the completed ones, one bit each
  dbg.py item S10              a Tarot/Planet/Spectral (T/P/S + id, psx/items.h order): the pack's first offer, the shop's first card, else into the tray
  dbg.py pack 22              open this pack (psx/items.h order, e.g. 22 or 6) from the blind select or shop
  dbg.py shot out.png         save what's on screen
  dbg.py log [N]              last N log lines (default 40)
  dbg.py stop

Buttons: Up Down Left Right X/Cross O/Circle Square Triangle L1 L2 R1 R2 Start Select, any case.
The game's side is psx/debug.h; the transport is the emulator's web server (RAM and screenshots).
"""
import argparse
import json
import os
import pathlib
import re
import signal
import struct
import subprocess
import sys
import time
import urllib.request

ROOT = pathlib.Path(__file__).resolve().parent.parent
EXE = ROOT / "psx/psx-port.ps-exe"
DISC = ROOT / "build/psx-port.bin"  # the sounds; the game runs without
DIR = ROOT / "build/dbg"  # emulator settings, memory cards, log and pid
LOG, PID = DIR / "run.log", DIR / "pid"
REDUX = os.environ.get("PCSX_REDUX", os.path.expanduser("~/psxdev-tools/PCSX-Redux.app/Contents/MacOS/PCSX-Redux"))
PORT = int(os.environ.get("DBG_PORT", 8093))
API = f"http://localhost:{PORT}/api/v1/"

# psyqo::SimplePad::Button order, as kPadNames in main.cpp.
BUTTONS = "select l3 r3 start up right down left l2 r2 l1 r1 triangle circle cross square".split()
ALIASES = {"x": "cross", "o": "circle"}

# debug::Mailbox: magic[8], seq, ack, wait, count, buttons[64], jokers, jokerIds[10], boss, editions[10], cardCount, cards[8], plasma, money, pack, item, profOp, profArg, jsonAt
# (the RAM address of the JSON, JSON_MAX bytes, which the game keeps outside the mailbox)
MAGIC, HEAD, BUTTONS_MAX, JSON_PTR, JSON_MAX = b"BJDBG008", "<8sIIHH", 64, 136, 12288


def api(path, data=None):
    with urllib.request.urlopen(API + path, data=data, timeout=10) as r:
        return r.read()


def read_mailbox():
    ram = api("cpu/ram/raw")
    at = ram.find(MAGIC)
    if at < 0:
        raise LookupError("no debug mailbox in RAM: the game hasn't loaded, or the build is too old")
    json_at = struct.unpack_from("<I", ram, at + JSON_PTR)[0] & 0x1fffff
    return at, ram[at:at + JSON_PTR], ram[json_at:json_at + JSON_MAX]


STATS = "cards_played cards_discarded hands_played face_cards_played cards_sold jokers_sold shop_dollars_spent shop_rerolls vouchers_bought tarots_bought planets_bought playing_cards_bought tarot_reading_used planetarium_used rounds wins losses dollars_earned single_hand_round_streak round_interest_cap_streak blank_redeems".split()


def profile_op(a):
    """profile all | reset | stat c_losses 5 | speed 0..3 | ach_lo 0x1234 | ach_hi 0x12 | locks 0 -> (profOp, profArg)"""
    if getattr(a, "cmd", None) != "profile":
        return (0, 0)
    if a.op in ("challenges", "done", "speed", "ach_lo", "ach_hi", "locks"):  # ach_lo / ach_hi: the earned bits' halves; locks 0: Unlock All off
        return ({"challenges": 40, "done": 41, "speed": 42, "ach_lo": 43, "ach_hi": 44, "locks": 45}[a.op], int(a.rest[0], 0))
    if a.op != "stat":
        return (1 if a.op == "all" else 2, 0)
    return (3 + STATS.index(a.rest[0].removeprefix("c_")), int(a.rest[1]))


def command(buttons=(), wait=0, jokers=None, boss=None, cards=(), plasma=False, money=None, pack=None, item=None, prof=(0, 0)):
    at, box, _ = read_mailbox()
    seq = (struct.unpack_from(HEAD, box)[1] + 1) & 0xffffffff
    body = struct.pack("<IIHH", seq, seq - 1 & 0xffffffff, wait, len(buttons)) + bytes(buttons).ljust(BUTTONS_MAX, b"\0")
    fill = int(os.environ.get("DBG_JOKER_FILL", 0)) if jokers else 0  # more than 10: the game goes on past the list, 10 ids further each time, up to that many
    # JokerId + 1: 0 ends the list
    body += (b"\0" if jokers is None else bytes([max(len(jokers), fill) + 1, *(i + 1 for i, _ in jokers)])).ljust(11, b"\0")
    body += bytes([0 if boss is None else boss + 1])
    body += bytes(e for _, e in jokers or ()).ljust(10, b"\0")
    body += struct.pack("<15H", len(cards), *cards, *[0] * (8 - len(cards)), plasma, 0 if money is None else money + 1, 0 if pack is None else pack + 1, item or 0, *prof)
    api(f"cpu/ram/raw?offset={at + 8}&size={len(body)}", body)
    deadline = time.time() + 30 + (wait & 0x7fff) / 30 + len(buttons) / 5
    while time.time() < deadline:
        _, box, js = read_mailbox()
        if struct.unpack_from(HEAD, box)[2] == seq:
            return json.loads(js.split(b"\0")[0], strict=False)  # texts carry colour control bytes
        time.sleep(0.05)
    raise TimeoutError("the game didn't answer: paused, or crashed? see `dbg.py log`")


def stop():
    if not PID.exists():
        return
    pid = int(PID.read_text())
    # Only ever our own emulator: the pid may have been reused since.
    cmd = subprocess.run(["ps", "-p", str(pid), "-o", "command="], capture_output=True, text=True).stdout
    if str(LOG) in cmd:
        os.kill(pid, signal.SIGTERM)
        for _ in range(50):
            if subprocess.run(["ps", "-p", str(pid), "-o", "stat="], capture_output=True, text=True).stdout.strip()[:1] in ("", "Z"):
                break
            time.sleep(0.1)
        else:
            sys.exit(f"emulator {pid} didn't stop")
    PID.unlink()


def start(gui):
    stop()
    try:
        api("execution-flow")
    except OSError:
        pass
    else:
        sys.exit(f"port {PORT} is already in use by another emulator")
    DIR.mkdir(parents=True, exist_ok=True)
    LOG.write_text("")
    # stdout must not be a pipe: PCSX-Redux segfaults (see psxdev/tools/run.sh).
    p = subprocess.Popen([REDUX, "-portable", "-noupdate", "-interpreter", "-stdout", "-webserver", "-webserver-port", str(PORT),
                          "-loadexe", str(EXE), "-run", "-logfile", str(LOG)] + (["-iso", str(DISC)] if DISC.exists() else []) + ([] if gui else ["-cli"]),
                         cwd=DIR, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, start_new_session=True)
    PID.write_text(str(p.pid))
    for _ in range(150):
        if p.poll() is not None:
            sys.exit(f"the emulator exited with code {p.returncode}; see {LOG}")
        try:
            return command()
        except (OSError, LookupError):
            time.sleep(0.2)
    sys.exit(f"the game didn't start; see {LOG}")


def button(name):
    """X: a tap; +X: hold it down; -X: let it go."""
    flag = {"+": 0x10, "-": 0x20}.get(name[:1], 0)
    name = name[1:] if flag else name
    name = ALIASES.get(name.lower(), name.lower())
    if name not in BUTTONS:
        raise argparse.ArgumentTypeError(f"unknown button {name}")
    return BUTTONS.index(name) | flag


def joker(name):
    name, *tags = name.split(":")
    editions = ["", "foil", "holographic", "polychrome", "negative"]
    stickers = ["eternal", "perishable", "rental", "expired"]
    edition, bits = "", 0
    for t in (t.lower() for t in tags):
        if t in stickers:
            bits |= 8 << stickers.index(t)
        elif t in editions:
            edition = t
        else:
            raise argparse.ArgumentTypeError(f"unknown {t}; there are: {', '.join(editions[1:] + stickers)}")
    # In JokerId order, which is collection order: its name there (build/texts.h).
    shown = re.findall(r'"((?:[^"\\]|\\.)*)"', re.search(r"kJokerNames\[150\] = \{(.*)\};", (ROOT / "build/texts.h").read_text())[1])
    names = shown
    for i, n in enumerate(names):
        if name.lower() in (n.lower(), n.lower().removesuffix(" joker")):
            return i, editions.index(edition) | bits
    raise argparse.ArgumentTypeError(f"unknown Joker {name}; there are: {', '.join(names)}")


def boss(name):
    """BlindId of a boss, from the names in the generated setup.h."""
    names = re.findall(r'^  \{"([^"]+)","', (ROOT / "build/setup.h").read_text().split("kBlindDefs[kBlindIds]")[1].split("\n};")[0], re.M)
    for i, n in enumerate(names):
        if i > 1 and name.lower() in (n.lower(), n.lower().removeprefix("the ")):
            return i
    raise argparse.ArgumentTypeError(f"unknown boss {name}; there are: {', '.join(names[2:])}")


def card(text):
    """"KS:glass:red" as debug::Mailbox packs it."""
    name, *mods = text.split(":")
    kinds = [("bonus mult wild glass steel stone gold lucky".split(), 6), ("foil holographic polychrome".split(), 10),
             ("red goldseal blue purple".split(), 12)]
    try:
        bits = "23456789TJQKA".index(name[0].upper()) + 2 | "HCDS".index(name[1:].upper() or "?") << 4
        for mod in mods:
            names, shift = next(k for k in kinds if mod.lower() in k[0])
            bits |= names.index(mod.lower()) + 1 << shift
        return bits
    except (ValueError, IndexError, StopIteration):
        raise argparse.ArgumentTypeError(f"can't read card {text}; try KS, TD:glass:foil:red") from None


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    sub.add_parser("start").add_argument("--gui", action="store_true")
    sub.add_parser("state")
    sub.add_parser("stop")
    sub.add_parser("plasma")
    sub.add_parser("money").add_argument("money", type=int)
    press = sub.add_parser("press")
    press.add_argument("buttons", nargs="*", type=button)
    press.add_argument("--wait", type=int, default=0)
    press.add_argument("--now", action="store_true", help="stop after the frames asked for, mid-animation")
    sub.add_parser("jokers").add_argument("jokers", nargs="*", type=joker)
    sub.add_parser("hand").add_argument("cards", nargs="+", type=card)
    sub.add_parser("boss").add_argument("boss", type=boss)
    sub.add_parser("pack").add_argument("pack", type=int)
    pr = sub.add_parser("profile")
    pr.add_argument("op", choices=["all", "reset", "stat", "challenges", "done", "speed", "ach_lo", "ach_hi", "locks"])
    pr.add_argument("rest", nargs="*")
    pr.add_argument("--now", action="store_true", help="answer at once, not when the animations end")
    sub.add_parser("item").add_argument("item", type=lambda v: ("TPS".index(v[0].upper()) + 1) * 256 + int(v[1:]) + 1)
    sub.add_parser("shot").add_argument("out")
    sub.add_parser("log").add_argument("n", nargs="?", type=int, default=40)
    a = ap.parse_args()
    if a.cmd == "press" and (len(a.buttons) > BUTTONS_MAX or not 0 <= a.wait < 32768):
        ap.error(f"at most {BUTTONS_MAX} buttons, and --wait below 32768")
    if a.cmd in ("press", "profile") and a.now:
        a.wait = getattr(a, "wait", 0) | 0x8000  # debug::Mailbox.wait's top bit: don't wait for the animations

    if a.cmd == "jokers" and len(a.jokers) > 10:
        ap.error("at most 10 Jokers")

    if a.cmd == "hand" and len(a.cards) > 8:
        ap.error("at most 8 cards")

    if a.cmd == "stop":
        stop()
    elif a.cmd == "shot":
        pathlib.Path(a.out).write_bytes(api("screen/still"))
    elif a.cmd == "log":
        lines = [l for l in LOG.read_text(errors="replace").splitlines() if not l.startswith("Received web api")]
        print("\n".join(lines[-a.n:]))
    else:
        state = start(a.gui) if a.cmd == "start" else command(getattr(a, "buttons", ()), getattr(a, "wait", 0), getattr(a, "jokers", None), getattr(a, "boss", None), getattr(a, "cards", ()), a.cmd == "plasma", getattr(a, "money", None), getattr(a, "pack", None), getattr(a, "item", None), profile_op(a))
        print(json.dumps(state, indent=1))


if __name__ == "__main__":
    try:
        main()
    except (OSError, LookupError, TimeoutError) as e:
        sys.exit(f"{e} (is the game running? `dbg.py start`)")
