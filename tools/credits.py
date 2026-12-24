#!/usr/bin/env python3
"""The Credits overlay's text, read at build time from the user's copy (G.UIDEF.credits in functions/UI_definitions.lua) and
laid out for the PS1's 320 px: each tab a list of drawn pieces (x, y, colour, scale, text) in a scrolling list. Called by texts.py.
usage (a check): credits.py, which lays every tab out and prints their sizes."""
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import bigfont  # noqa: E402
import tinyfont  # noqa: E402
from lua2psx import parse_lua_table  # noqa: E402

W = 292  # the list's width: frame(6, 4, 308, 230) less its rim and the scroll bar
# G.C names to the port's colour index (main.cpp kCreditColour); TEXT_LIGHT and WHITE are both white
COLOURS = {"UI.TEXT_LIGHT": 0, "WHITE": 0, "BLUE": 1, "GOLD": 2, "FILTER": 3, "RED": 4, "GREEN": 5, "ORANGE": 6}
ADV = {c: tinyfont.glyph(c)[1] for c in range(32, 127)}


BIG = [a for _, a in bigfont.load(pathlib.Path(__file__).resolve().parent.parent / "balatro-src/resources/fonts/m6x11plus.ttf")]


def width(s, sc):  # as MainScene::textW
    if sc > 1:
        return sum(BIG[(ord(ch) if 32 <= ord(ch) < 127 else 63) - 32] * sc // 2 for ch in s) - sc // 2 if s else 0
    return (sum(ADV.get(ord(ch), ADV[ord("?")]) for ch in s) - 1) * sc if s else 0


def ascii_(s):
    """The PS1 font is ASCII: parse_lua_table hands UTF-8 back as Latin-1; a few signs get ASCII spellings."""
    import unicodedata
    try:
        s = s.encode("latin-1").decode("utf-8")
    except (UnicodeEncodeError, UnicodeDecodeError):
        pass
    for a, b in (("©", "(c)"), ("—", "-"), ("–", "-"), ("’", "'"), ("“", '"'), ("”", '"')):
        s = s.replace(a, b)
    return unicodedata.normalize("NFKD", s).encode("ascii", "ignore").decode()


def scale_of(v):
    return 2 if v >= 0.45 else 1  # the headings (text_scale*0.6 and up) at 2, names and notes at 1


class Node:
    def __init__(self, kind, cfg):
        self.kind, self.cfg, self.kids = kind, cfg, []


def tree(src):
    """The UI nodes ({n=G.UIT.X, config={...}, nodes={...}}) of a Lua source by their braces; a T's text read from its config."""
    root, stack, depth = Node("ROOT", ""), [], 0
    stack.append((root, -1))
    for m in re.finditer(r'"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'|--[^\n]*|\{|\}', src):
        t = m.group()
        if t == "{":
            n = re.match(r"\{n=G\.UIT\.(\w+), config=\{(.*?)\}\s*[,}]", src[m.start():], re.S)
            if n:
                node = Node(n[1], n[2])
                stack[-1][0].kids.append(node)
                stack.append((node, depth))
            depth += 1
        elif t == "}":
            depth -= 1
            if len(stack) > 1 and stack[-1][1] == depth:
                stack.pop()
    return root


def segs_of(t):
    """A T node's (colour, scale, text), or None when its text isn't a literal."""
    m = re.search(r"""text = ("(?:\\.|[^"\\])*"|'(?:\\.|[^'\\])*')""", t.cfg)
    if not m:
        return None
    s = parse_lua_table("return " + m[1])
    sc = re.search(r"scale = (text_scale\*)?([\d.]+)", t.cfg)
    v = float(sc[2]) * (0.75 if sc[1] else 1)
    c = re.search(r"colour = G\.C\.([\w.]+)", t.cfg)
    return (COLOURS[c[1]], scale_of(v), ascii_(s))


# Laid-out items: ("line", centred, [cell...]) with a cell a list of segs; ("rule",) a box's edge.
def lay(node):
    kids = [k for k in node.kids if k.kind in ("R", "C", "T")]
    out = []
    if kids and all(k.kind == "T" for k in kids):
        segs = [s for s in map(segs_of, kids) if s]
        out = [("line", "cm" in node.cfg or "align" not in node.cfg, [segs])] if segs else []
    elif any(k.kind == "C" for k in kids):
        cols = [lay(k) for k in kids if k.kind == "C"]
        if any(k.kind == "C" and "outline = 1" in k.cfg for k in kids):
            for c in cols:
                out += c  # boxes side by side don't fit 320 px: one under the other
        else:  # columns of names, or one: zipped into rows of cells, the table centred
            rows = [[it for it in c if it[0] == "line"] for c in cols]
            for j in range(max(map(len, rows))):
                out.append(("grid", [sum(r[j][2], []) if j < len(r) else [] for r in rows]))
    else:
        for k in kids:
            out += lay(k)
    if "outline = 1" in node.cfg and out:
        out = [("rule",)] + out + [("rule",)]
    return out


def flow(segs, centred):
    """Word-wraps one line's segs to W: lines of (x, colour, scale, text)."""
    words = []
    for c, sc, s in segs:
        for w in re.findall(r"\S+\s*|\s+", s):
            words.append((c, sc, w))
    lines, cur, x = [], [], 0
    for c, sc, w in words:
        ww = width(w.rstrip(), sc)
        if cur and x + ww > W:
            lines.append(cur)
            cur, x = [], 0
            w = w.lstrip()
            if not w:
                continue
        cur.append([x, c, sc, w])
        x += width(w, sc) + max(1, sc // 2)
    if cur:
        lines.append(cur)
    out = []
    for l in lines:
        l[-1][3] = l[-1][3].rstrip()
        # merge runs of one colour and scale, the spaces kept inside
        merged = []
        for p in l:
            if merged and merged[-1][1:3] == p[1:3]:
                merged[-1][3] += p[3]
            else:
                merged.append(p)
        end = merged[-1][0] + width(merged[-1][3], merged[-1][2])
        off = (W - end) // 2 if centred else 0
        out.append([(p[0] + off, p[1], p[2], p[3].rstrip()) for p in merged if p[3].strip()])
    return out


def place(items):
    """Items to pieces (x, y, colour, scale, text) from y 0, x within 0..W; and the height."""
    pieces, y, last = [], 0, None
    for it in items:
        if it[0] == "rule":
            if last != "rule":
                y += 2 if last else 0
                pieces.append((0, y, -1, 1, ""))  # -1: a JOKER_GREY rule across
                y += 4
            last = "rule"
            continue
        if it[0] == "line":
            for cell in it[2]:
                for l in flow(cell, it[1]):
                    h = 17 if any(p[2] == 2 for p in l) else 9
                    pieces += [(x, y, c, sc, s) for x, c, sc, s in l]
                    y += h
        else:
            pass  # grids are placed by place_grids, which turns them into lines first
        last = it[0]
    return pieces, y


def grids(items):
    """Runs of grid rows into centred tables: columns left-aligned, 8 px apart; split into pairs, then singles, to fit W."""
    out, i = [], 0
    while i < len(items):
        if items[i][0] != "grid":
            out.append(items[i])
            i += 1
            continue
        j = i
        while j < len(items) and items[j][0] == "grid":
            j += 1
        rows = [r[1] for r in items[i:j]]
        n = max(map(len, rows))
        for group in (n, 2, 1):
            cw = [max(width("".join(s for _, _, s in r[k]) if k < len(r) else "", max([sc for _, sc, _ in r[k]] or [1]) if k < len(r) else 1)
                      for r in rows) for k in range(n)]
            parts = [list(range(a, min(a + group, n))) for a in range(0, n, group)]
            if all(sum(cw[k] for k in p) + 8 * (len(p) - 1) <= W for p in parts):
                break
        for p in parts:
            tw = sum(cw[k] for k in p) + 8 * (len(p) - 1)
            for r in rows:
                segs, x = [], (W - tw) // 2
                for k in p:
                    if k < len(r):
                        for c, sc, s in r[k]:
                            segs.append(("abs", x, c, sc, s))
                    x += cw[k] + 8
                if segs:
                    out.append(("abs", segs))
            if p is not parts[-1]:
                out.append(("gap",))
        i = j
    return out


def place_all(items):
    pieces, y, last = [], 0, None
    for it in grids(items):
        if it[0] == "abs":
            h = 17 if any(s[3] == 2 for s in it[1]) else 9
            pieces += [(x, y, c, sc, s) for _, x, c, sc, s in it[1]]
            y += h
        elif it[0] == "gap":
            y += 5
        else:
            p, h = place([it] if it[0] != "rule" or last != "rule" else [])
            pieces += [(x, py + y + (2 if it[0] == "rule" and last else 0), c, sc, s) for x, py, c, sc, s in p]
            y += h + (2 if it[0] == "rule" and last else 0)
        last = it[0]
    while pieces and pieces[-1][2] == -1:  # a trailing rule leaves no line
        pieces.pop()
        y -= 4
    return pieces, y


# this port's own credit, at the top of the console ports, in the form of the first entry there (copied from the user's
# file at build time, our two texts put in)
OUR_PLATFORM, OUR_NAME, FIRST_PORT = "PlayStation 1", "Jorge Nachtigall", "PlayStation"


def with_our_credit(part):
    """part with our entry before the FIRST_PORT one; unchanged if that entry isn't there."""
    m = re.search(r'text = "%s"' % FIRST_PORT, part)
    if not m:
        return part
    start = part.rindex("{n=G.UIT.R", 0, m.start())
    eol = part.index("\n", m.end())
    nxt = re.search(r"colour = G\.C\.GOLD", part[eol:])
    end = part.rindex("{n=G.UIT.R", 0, eol + nxt.start()) if nxt else None
    assert end, "credits: the console ports moved"
    entry = part[start:end].replace(f'"{FIRST_PORT}"', f'"{OUR_PLATFORM}"', 1)
    entry = re.sub(r"text = '[^']*'", f"text = '{OUR_NAME}'", entry, count=1)
    assert OUR_NAME in entry, "credits: no name row in the first port's entry"
    return part[:start] + entry + part[start:]


def credits(src_dir):
    """[(tab name, [pages: (pieces, height, page title or None)])] in the original's order."""
    ui = (pathlib.Path(src_dir) / "functions/UI_definitions.lua").read_text(encoding="utf-8")
    body = ui[ui.index("function G.UIDEF.credits()"):]
    body = body[:re.search(r"^function ", body[1:], re.M).start() + 1]
    tabs = list(re.finditer(r'label = "([^"]+)",\s*(?:chosen = true,\s*)?tab_definition_function', body))
    assert len(tabs) == 6, [t[1] for t in tabs]
    out = []
    for i, t in enumerate(tabs):
        part = body[t.end():tabs[i + 1].start() if i + 1 < len(tabs) else len(body)]
        if "collab_credits" in part:
            out.append((t[1], collabs(ui, part)))
            continue
        part = with_our_credit(part)
        pieces, h = place_all(lay(tree(part).kids[0]))  # the tab's G.UIT.ROOT
        out.append((t[1], [(pieces, h, None)]))
    return out


def collabs(ui, part):
    """The Collabs tab (G.UIDEF.viewed_collab_option): a page per collab, sorted as the option cycle sorts them."""
    table = part[part.index("G.collab_credits or {") + len("G.collab_credits or "):]
    depth = 0
    for k, ch in enumerate(table):
        depth += ch == "{"
        depth -= ch == "}"
        if depth == 0:
            break
    data = parse_lua_table("return " + table[:k + 1])
    view = ui[ui.index("function G.UIDEF.viewed_collab_option"):]
    view = view[:re.search(r"^end", view, re.M).start()]
    rights = parse_lua_table("return " + re.search(r"multiline_credit_text\((\{.*?\})\)", view, re.S)[1])
    art_by = re.search(r'text = ("[^"]*"), scale = [\d.]+, colour = G\.C\.WHITE}},\s*}},\s*\{n=G\.UIT\.R[^\n]*\n[^\n]*curr_collab\.artist', view, re.S)
    art_by = parse_lua_table("return " + art_by[1]) if art_by else None
    assert art_by, "the artist label moved"
    pages = []
    for name in sorted(data):
        v = data[name]
        items = [("line", False, [[(0, 1, ascii_(l))]]) for l in rights + list(v.get("ml_text") or [])]
        if v.get("artist"):
            items += [("rule",), ("line", True, [[(0, 1, ascii_(art_by))]]), ("line", True, [[(2, 1, ascii_(v["artist"]))]])]
            if v.get("artist_link"):
                items.append(("line", True, [[(1, 1, ascii_(v["artist_link"]))]]))
        pieces, h = place_all(items)
        pages.append((pieces, h, ascii_(name)))
    return pages


if __name__ == "__main__":
    total = 0
    for name, pages in credits(ROOT / "balatro-src"):
        n = sum(len(p) for p, _, _ in pages)
        chars = sum(len(s) + 1 for p, _, _ in pages for *_, s in p)
        total += chars + 12 * n
        over = [(t, x + width(s, sc)) for p, _, t in pages for x, _, _, sc, s in p if x < 0 or x + width(s, sc) > W]
        print(f"{name}: {len(pages)} page(s), {n} pieces, height {max(h for _, h, _ in pages)}, {chars} text bytes, past W: {len(over)}")
        assert not over, over[:3]
    print(f"about {total} bytes")
