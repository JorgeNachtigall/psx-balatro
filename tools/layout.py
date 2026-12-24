#!/usr/bin/env python3
"""The saved run's layout as one number (build/layout.h kLayout), so a save loads in any later build that lays it out the same.

The host compiler dumps the record layouts of everything save.h writes (fields, types, offsets, array sizes); with the
enums those records use, that is hashed. Any change there gives a new number, and save::check refuses the old saves.
The host's layout stands in for the PS1's: a field that moves on one moves on the other.
It also fails if a saved record gains a pointer that save::read doesn't clear: a pointer doesn't survive a new build.
usage: layout.py <c++> <psx dir> <out.h> <include dirs...>
"""
import hashlib, re, subprocess, sys, tempfile, os

cxx, psx, out, incs = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4:]
SAVED = ["run::Run", "run::Answer", "run::Beat", "run::Card", "run::Consumable", "run::Detected", "run::HandResult", "run::Hands",
         "run::HandState", "run::HeldTag", "run::Joker", "run::Jokers", "run::Note", "run::Offer", "run::Owned", "save::Head", "tut::State"]
CLEARED = {("run::Answer", "say"), ("run::Beat", "say"), ("run::Note", "who"), ("run::Note", "what")}  # save::read

with tempfile.NamedTemporaryFile("w", suffix=".cpp", delete=False) as f:
    f.write('#include <initializer_list>\n#include "save.h"\nsave::Head h; run::Run r; luarng::Seeds s;\n')
dump = subprocess.run([cxx, "-std=c++20", "-fsyntax-only", "-Xclang", "-fdump-record-layouts", "-I" + psx] + ["-I" + i for i in incs] + [f.name],
                      capture_output=True, text=True, check=True).stdout
os.unlink(f.name)
records = {}
for block in dump.split("*** Dumping AST Record Layout")[1:]:
    lines = [l for l in block.strip().splitlines() if "|" in l]
    name = lines[0].split("|", 1)[1].strip().removeprefix("struct ")
    records.setdefault(name, "\n".join(lines))
text, types = [], set()
for name in SAVED:
    assert name in records, f"layout.py: no layout for {name}"
    text.append(records[name])
    for l in records[name].splitlines()[1:]:
        raw = l.split("|", 1)[1]
        field = raw.strip()
        if len(raw) - len(raw.lstrip()) != 3: continue  # its own fields only: nested records are hashed on their own
        if field.startswith("struct "):
            assert field.split()[1] in SAVED, f"layout.py: {name} holds a {field.split()[1]}: add it to SAVED"
            continue
        decl, _, member = field.rpartition(" ")
        if "*" in decl and (name, member) not in CLEARED:
            sys.exit(f"layout.py: {name}::{member} is a pointer; clear it in save::read, then add it to CLEARED")
        types.add(re.sub(r"[\[\]0-9 *]|const|enum", "", decl))
# The enums the records use: a new value in the middle changes what a saved number means.
src = "".join(open(os.path.join(d, h)).read() for d in [psx] + incs for h in sorted(os.listdir(d)) if h.endswith(".h"))
for t in sorted(types):
    m = re.search(r"enum\s+(?:class\s+)?" + re.escape(t) + r"\b[^;{]*\{[^}]*\}", src)
    if m: text.append(re.sub(r"\s+", " ", re.sub(r"//[^\n]*", "", m.group(0))))
    elif os.environ.get("LAYOUT_SHOW"): print("not an enum here:", t)
text += re.findall(r"constexpr int kSaveFormat = \d+;", src)  # save.h: what bytes mean beyond their layout
assert text[-1].startswith("constexpr int kSaveFormat"), "layout.py: no kSaveFormat in save.h"
h = hashlib.sha256("\n".join(text).encode()).hexdigest()[:8]
open(out, "w").write(f"// Made by tools/layout.py: the saved run's layout (save.h). Don't edit.\n#pragma once\nconstexpr unsigned kLayout = 0x{h}u;\n")
print(f"layout {h}: {len(SAVED)} records, {len(text) - len(SAVED)} enums")
