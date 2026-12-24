#!/usr/bin/env python3
"""Writes every game text the game shows, from the user's copy: names and descriptions from the localization file,
with the values in descriptions computed by the game's own Lua (tools/texts.lua, run in PCSX-Redux's LuaJIT).
usage: texts.py OUT.h"""
import pathlib
import re
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent


def handlist():
    """The poker hands' keys in HandType order: globals.lua's self.handlist."""
    body = re.search(r"self\.handlist\s*=\s*\{(.*?)\}", (ROOT / "balatro-src/globals.lua").read_text(), re.S)[1]
    hands = re.findall(r'"([^"]+)"', body)
    assert len(hands) == 12, hands
    return hands
sys.path.insert(0, str(ROOT / "tools"))
from dbg import REDUX  # noqa: E402
from lua2psx import parse_lua_table, c_str as lua_c_str  # noqa: E402
import unicodedata  # noqa: E402


def ascii(s):
    """ASCII only, as the PS1 font has nothing else: accents dropped."""
    try:
        s = s.encode("latin-1").decode("utf-8")  # parse_lua_table hands back UTF-8 bytes as Latin-1 characters
    except (UnicodeEncodeError, UnicodeDecodeError):
        pass
    return unicodedata.normalize("NFKD", s).encode("ascii", "ignore").decode()


def c_str(s):
    return lua_c_str(ascii(s))

DIR = ROOT / "build/texts"


def game_values():
    DIR.mkdir(parents=True, exist_ok=True)
    head = (ROOT / "tools/original.lua").read_text()
    head = head[:head.index('local lines = io.lines("scenarios.txt")')].replace('"../../balatro-src/"', repr(str(ROOT / "balatro-src") + "/"))
    head += 'dofile(SRC .. "tag.lua")\n'
    (DIR / "texts.lua").write_text(head + (ROOT / "tools/texts.lua").read_text())
    (DIR / "texts.txt").unlink(missing_ok=True)
    run = 'local ok, e = xpcall(function() dofile("texts.lua") end, debug.traceback) if not ok then local f = io.open("error.txt", "w") f:write(e) f:close() end PCSX.quit(0)'
    subprocess.run([REDUX, "-portable", "-noupdate", "-cli", "-exec", run], cwd=DIR, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                   stderr=subprocess.DEVNULL, timeout=120)
    if (DIR / "error.txt").exists() or not (DIR / "texts.txt").exists():
        sys.exit("texts.lua stopped: " + ((DIR / "error.txt").read_text() if (DIR / "error.txt").exists() else "no output"))
    lines = (DIR / "texts.txt").read_text().splitlines()
    errors = [l for l in lines if l.startswith("ERROR")]
    if errors:
        sys.exit("\n".join(errors))
    return {k: v.split("\t") if v else [] for k, _, v in (l.partition("\t") for l in lines)}


def plain(lines, vars=()):
    """The text of a description, its #n# filled in and its {colour} markup dropped, lines joined by spaces."""
    def one(line):
        line = re.sub(r"#(\d+)#", lambda m: vars[int(m[1]) - 1] if int(m[1]) <= len(vars) else "?", line)
        return re.sub(r" +", " ", re.sub(r"\{[^}]*\}", "", line)).strip()
    return " ".join(l for l in map(one, lines) if l)


# docs/text-colours.md 4.1: loc_colour names, numbered 1.. in this order (main.cpp kLocColour follows it); others are default.
LOC_COLOURS = ["attention", "inactive", "money", "white", "red", "chips", "mult", "dark_edition", "blue", "tarot", "planet", "green",
               "spectral", "spades", "clubs", "hearts", "diamonds", "purple", "legendary", "enhanced", "gold"]
RESET, PILL, VAR = "\027", "\030", "\031"
TAROT = "\026"  # colour 10 (tarot), which as a byte would be a newline


def marked(lines, vars=()):
    """As plain(), but the {..} markup kept as control bytes: a colour 1..21, RESET, PILL + box colour, VAR; lines end in \\n."""
    def one(line):
        line = re.sub(r"#(\d+)#", lambda m: vars[int(m[1]) - 1] if int(m[1]) <= len(vars) else "?", line)
        out, pill = "", False
        for part in re.split(r"(\{[^}]*\})", line):
            if part.startswith("{"):
                codes = dict(c.split(":", 1) for c in part[1:-1].split(",") if ":" in c)
                out += RESET
                pill = "X" in codes
                if pill and codes["X"] in LOC_COLOURS: out += PILL + chr(LOC_COLOURS.index(codes["X"]) + 1)
                if "V" in codes: out += VAR
                elif codes.get("C") in LOC_COLOURS:  # tarot's 10 is the newline byte: it goes as TAROT
                    out += TAROT if LOC_COLOURS.index(codes["C"]) + 1 == 10 else chr(LOC_COLOURS.index(codes["C"]) + 1)
            else:
                out += re.sub(r"\s+", "", part) if pill else part
        return re.sub(r" +", " ", out).strip()
    return "\n".join(l for l in map(one, lines) if l.strip(RESET + " "))


def main():
    out = sys.argv[1]
    src = ROOT / "balatro-src"
    game = (src / "game.lua").read_text()
    loc = parse_lua_table((src / "localization/en-us.lua").read_text())
    desc, misc = loc["descriptions"], loc["misc"]
    vals = game_values()
    vals["j_erosion"][1] = "0"  # texts.lua has no deck: 52 cards short of 52

    def keys(prefix, set_=None):  # in the game's order
        rows = re.findall(r"^\s*(%s_\w+)\s*=\s*\{(.*?)\}\s*,?\s*$" % prefix, game, re.M)
        rows = [(k, body) for k, body in rows if re.search(r"\border\s*=", body) and (not set_ or f"set = '{set_}'" in body or f'set = "{set_}"' in body)]
        return [k for k, _ in sorted(rows, key=lambda r: int(re.search(r"\border\s*=\s*(\d+)", r[1])[1]))]

    sets = {"Joker": keys("j"), "Tarot": keys("c", "Tarot"), "Planet": keys("c", "Planet"), "Spectral": keys("c", "Spectral"),
            "Voucher": keys("v"), "Tag": keys("tag")}
    want = {"Joker": 150, "Tarot": 22, "Planet": 12, "Spectral": 18, "Voucher": 32, "Tag": 24}
    assert {k: len(v) for k, v in sets.items()} == want, {k: len(v) for k, v in sets.items()}

    f = ["// Generated by tools/texts.py from balatro-src. Do not commit.", "#pragma once"]
    def array(name, items):
        f.append(f"constexpr const char* {name}[{len(items)}] = {{" + ",".join(c_str(s) for s in items) + "};")
    lo, hi, mult = vals["misprint"]
    # The names the game's code compares (center.name), for the tests that replay it: not shown.
    body = dict(re.findall(r"^\s*(j_\w+)\s*=\s*\{(.*?)\}\s*,?\s*$", game, re.M))
    array("kJokerKeys", sets["Joker"])  # the game's keys, for the tools that drive its Lua
    array("kJokerGameNames", [re.search(r"name\s*=\s*(\"[^\"]+\"|'[^']+')", body[k])[1][1:-1] for k in sets["Joker"]])
    for s, ks in sets.items():
        array(f"k{s}Names", [desc[s][k]["name"] for k in ks])
        # shortcut: the random-mult Joker's text is a number rolling on screen; written as its range
        array(f"k{s}Texts", [marked(desc[s][k]["text"], vals[k]) or (k == "j_misprint" and f"+{lo}-{hi} {mult}") for k in ks])
        if s in ("Joker", "Tarot"):  # the current-value line again, its value as %s for the game to fill in at the time
            # found by its form: an inactive line opening with "(" that holds a value; one Tarot's limit line is not one
            nows = {k: next((i for i, l in enumerate(desc[s][k]["text"]) if l.startswith("{C:inactive}(") and re.search(r"#\d+#", l)), None)
                    for k in ks if k != "c_hermit"}
            def now(k):
                i = nows.get(k)
                return None if i is None else marked([re.sub(r"#\d+#", "%s", desc[s][k]["text"][i], count=1)], vals[k])
            f.append(f"constexpr const char* k{s}Now[{len(ks)}] = {{" + ",".join(c_str(n) if n else "nullptr" for n in map(now, ks)) + "};")
            # where that line starts in k<Set>Texts (0: none)
            at = [0 if nows.get(k) is None else len(ascii(marked(desc[s][k]["text"][:nows[k]], vals[k]))) + 1 for k in ks]
            assert max(at) < 256
            f.append(f"constexpr uint8_t k{s}NowAt[{len(ks)}] = {{" + ",".join(map(str, at)) + "};")
            if s == "Joker":  # what its value is: X an xmult, C chips, M mult; a space for none
                kind = lambda n: " " if not n else "X" if re.search(r"X%s", n) else "C" if re.search(r"Chips", n) else "M"
                f.append(f"constexpr char kJokerNowKind[] = {c_str(''.join(kind(now(k)) for k in ks))};")
    # Boosters: one name and text per kind and size, in the order of packDef (Arcana, Celestial, Standard, Buffoon, Spectral; normal, Jumbo, Mega).
    packs = [f"p_{kind}_{size}" for kind in ("arcana", "celestial", "standard", "buffoon", "spectral") for size in ("normal", "jumbo", "mega")]
    array("kPackNames", [desc["Other"][p]["name"] for p in packs])
    array("kPackTexts", [marked(desc["Other"][p]["text"], vals[p + "_1"]) for p in packs])
    hands = handlist()  # the keys, not texts shown
    array("kHandNames", [misc["poker_hands"][h] for h in hands])
    f.append(f"constexpr const char kRoyalFlushName[] = {c_str(misc['poker_hands']['Royal Flush'])};")
    array("kEnhancementNames", [""] + [desc["Enhanced"][k]["name"] for k in ("m_bonus", "m_mult", "m_wild", "m_glass", "m_steel", "m_stone", "m_gold", "m_lucky")])
    array("kEditionNames", ["", *(misc["labels"][k] for k in ("foil", "holographic", "polychrome", "negative"))])
    f.append(f"constexpr const char kBaseEditionName[] = {c_str(desc['Edition']['e_base']['name'])};")
    # P_CARDS: a suit by its letter (run::Suit order, our HCDS), the ranks by atlas column
    cards = re.findall(r"^\s*([HCDS])_\w+=\{name = \"[^\"]*\",value = '([^']+)', suit = '([^']+)', pos = \{x=(\d+)", game, re.M)
    array("kSuitNames", [misc["suits_plural"][next(c[2] for c in cards if c[0] == l)] for l in "HCDS"])
    array("kRankNames", [misc["ranks"][v] for v in sorted({c[1] for c in cards}, key=lambda v: next(int(c[3]) for c in cards if c[1] == v))])
    f.append(f"constexpr const char kPlayingCardText[] = {c_str(plain([re.sub(r'#[12]#', '%s', l) for l in desc['Other']['playing_card']['text']]))};")
    f.append(f"constexpr const char kCardChipsText[] = {c_str(plain([l.replace('#1#', '%s') for l in desc['Other']['card_chips']['text']]))};")
    # undiscovered_<set>'s text, by prof::Kind (Joker, Tarot, Planet, Spectral, Voucher, Booster, Edition, Deck, Blind, Tag);
    # a blind's is two dictionary lines, a deck has none
    hidden = [plain(desc["Other"]["undiscovered_" + k]["text"]) for k in ("joker", "tarot", "planet", "spectral", "voucher", "booster", "edition")]
    d = misc["dictionary"]
    array("kUndiscoveredTexts", hidden + ["", d["ph_defeat_this_blind_1"] + " " + d["ph_defeat_this_blind_2"], plain(desc["Other"]["undiscovered_tag"]["text"])])
    # the word of the collection's achievements title: k_achievements_disabled's first
    f.append(f"constexpr const char kAchievementsTitle[] = {c_str(misc['dictionary']['k_achievements_disabled'].split()[0])};")
    # code literals of the game's UI, not localized: the deck pill's two words, the hidden hand's name, a Tag's refusal
    ui = (src / "cardarea.lua").read_text()
    peek = re.findall(r"config=\{text = '([A-Z]+)', scale = 0\.\d+, colour = G\.C\.WHITE, shadow = true\}", ui)
    assert len(peek) == 2, peek
    array("kDeckPillWords", peek)
    hidden = re.search(r"handname='([^']+)', level='\?'", ui)[1]
    nope = re.search(r"text = '([A-Z]+)',", (src / "tag.lua").read_text())[1]
    f.append(f"constexpr const char kHiddenHandName[] = {c_str(hidden)};")
    f.append(f"constexpr const char kTagNopeText[] = {c_str(nope)};")
    array("kSealNames", ["", *(misc["labels"][k + "_seal"] for k in ("red", "gold", "blue", "purple"))])
    states = misc["blind_states"]
    array("kStateNames", ["", states["Upcoming"], states["Select"], states["Current"], states["Defeated"], states["Skipped"]])
    for k, v in sorted(misc["labels"].items()):
        f.append(f"constexpr const char l_{k}[] = {c_str(v)};")
    for k, v in sorted(misc["high_scores"].items()):  # the Stats screen's row labels
        f.append(f"constexpr const char hs_{k}[] = {c_str(v)};")
    for k, v in sorted(misc["dictionary"].items()):
        if isinstance(v, str):
            f.append(f"constexpr const char {k}[] = {c_str(v)};")  # its own key: k_upgrade_ex, b_next...
    # Achievements (fetch_achievements, common_events.lua:1643), by their order: names and texts, each its 1 to 3 tier
    ach = sorted(re.findall(r"^\s*(\w+)\s*=\s*\{order\s*=\s*(\d+),\s*tier\s*=\s*(\d+)", (src / "functions/common_events.lua").read_text(), re.M), key=lambda a: int(a[1]))
    assert len(ach) == 31, len(ach)
    array("kAchievementKeys", [a[0] for a in ach])
    array("kAchievementNames", [misc["achievement_names"][a[0]] for a in ach])
    array("kAchievementTexts", [misc["achievement_descriptions"][a[0]] for a in ach])
    # v_dictionary: printf formats, #n# in order becoming %s.
    for k, v in sorted(misc["v_dictionary"].items()):
        n = re.findall(r"#(\d+)#", v) if isinstance(v, str) else None
        if n is not None and "%" not in v and n == [str(i + 1) for i in range(len(n))] and k not in ("challenges_completed", "completed", "unlocked"):
            f.append(f"constexpr const char v_{k}[] = {c_str(re.sub(r'#\d+#', '%s', v))};")
    # The tutorial: each step's lines, colour markup dropped, numbers filled in.
    tut = misc["tutorial"]
    for k in sorted(tut):
        f.append(f"constexpr const char* t_{k}[] = {{" + ",".join(c_str(plain([l], vals.get('tutorial_' + k, []))) for l in tut[k]) + "};")
    # The test's expected blind amounts (tools/texts.lua): not used by the game, which reads setup.h's kAnteBase.
    amounts = [vals[f"blind_amounts_{s}"] for s in (1, 2, 3)]
    assert all(len(a) == 13 for a in amounts), amounts
    f.append(f"constexpr double kBlindAmountGame[3][13] = {{" + ",".join("{" + ",".join(a) + "}" for a in amounts) + "};")
    challenges(f, src, game, desc, misc, sets)
    credits_(f, src)
    pathlib.Path(out).write_text("\n".join(f) + "\n")
    print(f"texts: {sum(want.values())} cards, {len(tut)} tutorial texts")


# docs/challenges.md 1: G.CHALLENGES packed into kChallengeDefs. Ids are game order, as the k<Set>Names (Jokers: collection
# order, prof::jokerAt), blinds BlindId order; a ban is set << 8 | id, the set being run::Set, then 5 pack kind, 6 Tag, 7 blind.
CH_RULES = ["no_reward", "no_reward_specific", "no_extra_hand_money", "no_interest", "chips_dollar_cap", "flipped_cards",
            "minus_hand_size_per_X_dollar", "all_eternal", "debuff_played_cards", "set_eternal_ante", "set_joker_slots_ante",
            "inflation", "discard_cost", "no_shop_jokers"]
CH_MODS = ["hands", "discards", "hand_size", "joker_slots", "consumable_slots", "dollars", "reroll_cost"]  # Game Modifiers' order


def challenges(f, src, game, desc, misc, sets):
    from lua2psx import blinds, load_colours
    load_colours(src)
    text = re.sub(r"--\[\[.*?\]\]--", "", (src / "challenges.lua").read_text(), flags=re.S)
    chs = parse_lua_table("return " + text[text.index("{"):])
    assert len(chs) == 20, len(chs)
    bl = [b["key"] for b in blinds(game, desc["Blind"], misc["poker_hands"])]
    packs = ["arcana", "celestial", "standard", "buffoon", "spectral"]

    def item(key):
        for s, name in enumerate(("Joker", "Tarot", "Planet", "Spectral", "Voucher")):
            if key in sets[name]:
                return s, sets[name].index(key)
        if key.startswith("p_") and key.split("_")[1] in packs:
            return 5, packs.index(key.split("_")[1])
        if key in sets["Tag"]:
            return 6, sets["Tag"].index(key)
        if key in bl:
            return 7, bl.index(key)
        sys.exit(f"challenges.lua: unknown id {key}")

    def deck(d):
        """(ranks mask, flags: 1 extra J Q K per suit, 2 all Glass, 4 Stone J Q K, 8 all Red Seal), checked against the cards."""
        cards = d.get("cards")
        assert set(d) <= {"type", "cards"}, d
        if not cards:
            return 0x1fff, 0
        assert all(set(c) <= {"s", "r", "e", "g"} for c in cards)
        ranks = sorted({"23456789TJQKA".index(c["r"]) for c in cards})
        extra = sum(c["r"] == "J" for c in cards) == 8
        glass = all(c.get("e") == "m_glass" for c in cards)
        stone = any(c.get("e") == "m_stone" for c in cards)
        red = all(c.get("g") == "Red" for c in cards)
        flags = extra | glass << 1 | stone << 2 | red << 3
        built = []
        for s in "DCHS":
            for r in ranks + ([9, 10, 11] if extra else []):
                c = {"s": s, "r": "23456789TJQKA"[r]}
                if glass or (stone and 9 <= r <= 11):
                    c["e"] = "m_glass" if glass else "m_stone"
                if red:
                    c["g"] = "Red"
                built.append(c)
        key = lambda c: tuple(sorted(c.items()))
        assert sorted(map(key, built)) == sorted(map(key, cards)), f"deck encoding drifts from {d}"
        return sum(1 << r for r in ranks), flags

    # no_reward_specific's values name a blind (bl_small, bl_big): the word shown, in blind order
    sizes = sorted({r["value"] for c in chs for r in c["rules"]["custom"] if r["id"] == "no_reward_specific"}, key=lambda v: bl.index("bl_" + v.lower()))
    rows, bans = [], []
    for c in chs:
        jk = c.get("jokers", [])
        eds = {None: 0, "foil": 1, "holo": 2, "polychrome": 3, "negative": 4}
        assert len(jk) <= 5 and set().union(*map(set, jk)) <= {"id", "edition", "eternal", "pinned"}
        ids = [sets["Joker"].index(j["id"]) for j in jk] + [255] * (5 - len(jk))
        flags = [eds[j.get("edition")] | 8 * bool(j.get("eternal")) | 16 * bool(j.get("pinned")) for j in jk] + [0] * (5 - len(jk))
        items = [item(x["id"]) for x in c.get("consumeables", [])]
        assert len(items) <= 2 and all(s in (1, 2, 3) for s, _ in items)
        vouchers = [item(x["id"]) for x in c.get("vouchers", [])]
        assert len(vouchers) <= 2 and all(s == 4 for s, _ in vouchers)
        mods = [(CH_MODS.index(m["id"]), m["value"]) for m in c["rules"]["modifiers"]]
        rules = [(CH_RULES.index(r["id"]), sizes.index(r["value"]) if r["id"] == "no_reward_specific" else r.get("value") or 0) for r in c["rules"]["custom"]]
        assert len(mods) <= 3 and len(rules) <= 3 and all(0 <= v < 256 for _, v in mods + rules)
        ranks, dflags = deck(c["deck"])
        rs = c["restrictions"]
        mine = [item(x["id"]) for x in rs.get("banned_cards", []) + rs.get("banned_tags", []) + rs.get("banned_other", [])]
        assert all(s == 6 for s, _ in map(item, (x["id"] for x in rs.get("banned_tags", []))))
        rows.append("{{%s},{%s},{%s},{%s},{%s},{%s},0x%x,%d,%d,%d}" % (
            ",".join(map(str, ids)), ",".join(map(str, flags)), ",".join(str(s << 5 | i) for s, i in items + [(0, 0)] * (2 - len(items))),
            ",".join(str(i) for _, i in vouchers + [(0, -1)] * (2 - len(vouchers))),
            ",".join("{%d,%d}" % m for m in mods + [(255, 0)] * (3 - len(mods))),
            ",".join("{%d,%d}" % r for r in rules + [(255, 0)] * (3 - len(rules))), ranks, dflags, len(bans), len(mine)))
        bans += [s << 8 | i for s, i in mine]
    f.append("struct ChallengeDef { uint8_t jokers[5], jokerFlags[5], items[2]; int8_t vouchers[2]; uint8_t mods[3][2], rules[3][2];"
             " uint16_t ranks; uint8_t deck, banAt, bans; };")
    f.append("constexpr ChallengeDef kChallengeDefs[20] = {" + ",".join(rows) + "};")
    f.append(f"constexpr uint16_t kChallengeBans[{len(bans)}] = {{" + ",".join(map(str, bans)) + "};")
    chal_names = misc["challenge_names"]
    f.append("constexpr const char* kChallengeNames[20] = {" + ",".join(c_str(chal_names[c["id"]]) for c in chs) + "};")
    vt = misc["v_text"]
    f.append("constexpr const char* kChRuleTexts[%d] = {%s};" % (len(CH_RULES), ",".join(c_str(marked(vt["ch_c_" + r], ["%s"])) for r in CH_RULES)))
    # no ch_m_reroll_cost in this version: Game Modifiers leaves reroll_cost out
    f.append("constexpr const char* kChModTexts[6] = {%s};" % ",".join(c_str(marked(vt["ch_m_" + m], ["%d"])) for m in CH_MODS[:6]))
    f.append("constexpr const char* kChBlindWords[%d] = {%s};" % (len(sizes), ",".join(map(c_str, sizes))))
    f.append(f"constexpr const char kChNone[] = {c_str(marked(vt['ch_c_none']))};")
    f.append("constexpr const char* kChallengeLocked[4] = {%s};" % ",".join(c_str(re.sub(r"\{[^}]*\}", "", l).replace("#1#", "%d").replace("#2#", "%d"))
                                                                          for l in desc["Other"]["challenge_locked"]["text"]))
    for k in ("challenges_completed", "completed", "unlocked"):
        f.append(f"constexpr const char v_{k}[] = {c_str(misc['v_dictionary'][k].replace('#1#', '%d').replace('#2#', '%d'))};")
    f.append(f"constexpr const char kChallengeDeckName[] = {c_str(desc['Back']['b_challenge']['name'])};")
    f.append(f"constexpr const char kPinnedName[] = {c_str(desc['Other']['pinned_left']['name'])};")
    f.append(f"constexpr const char kPinnedText[] = {c_str(marked(desc['Other']['pinned_left']['text']))};")


def credits_(f, src):
    """G.UIDEF.credits, laid out by tools/credits.py: per tab its pages (Collabs has one per collab), each a list of pieces."""
    from credits import credits
    f.append("struct CreditPiece { int16_t x, y; int8_t c; uint8_t sc; const char* s; };  // c: kCreditColour, -1 a rule")
    f.append("struct CreditPage { const char* title; const CreditPiece* p; uint16_t n, h; };")
    # head: the pieces every page of a tab starts with (the Collabs' rights paragraph), kept once and drawn before each page's own
    f.append("struct CreditTab { const char* name; const CreditPage* pages; uint8_t count, headN; const CreditPiece* head; };")
    piece = lambda x, y, c, sc, s: f"{{{x},{y},{c},{sc},{c_str(s)}}}"
    tabs, heads = credits(src), []
    for i, (_, pages) in enumerate(tabs):
        head = 0
        while len(pages) > 1 and all(len(p) > head and p[head] == pages[0][0][head] for p, _, _ in pages): head += 1
        heads.append(head)
        if head: f.append(f"constexpr CreditPiece kCreditHead{i}[] = {{" + ",".join(piece(*q) for q in pages[0][0][:head]) + "};")
        for j, (pieces, _, _) in enumerate(pages):
            f.append(f"constexpr CreditPiece kCredit{i}_{j}[] = {{" + ",".join(piece(*q) for q in pieces[head:]) + "};")
        f.append(f"constexpr CreditPage kCreditPages{i}[] = {{" + ",".join(
            f"{{{c_str(t) if t else 'nullptr'},kCredit{i}_{j},{len(p) - head},{h}}}" for j, (p, h, t) in enumerate(pages)) + "};")
    f.append(f"constexpr CreditTab kCreditTabs[{len(tabs)}] = {{" + ",".join(
        f"{{{c_str(n)},kCreditPages{i},{len(pages)},{heads[i]},{f'kCreditHead{i}' if heads[i] else 'nullptr'}}}" for i, (n, pages) in enumerate(tabs)) + "};")


if __name__ == "__main__":
    main()
