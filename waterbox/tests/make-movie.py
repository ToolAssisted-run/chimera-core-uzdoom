#!/usr/bin/env python3
"""make-movie.py <package or waterbox.config> <input file> <frames> <out>:
the harnesses' input (harness.h: FROM TO MASK [axes], frames from 1) as a
Chimera movie, the [Input] block with its LogKey and one entry a frame, so
chimera-run and Chimera's window play what run-native and run-wbx played.
An entry's groups: the console's controls, then player 1's, axes first
(Chimera's movie_entry.cpp)."""
import json
import sys
import zipfile

src, inp, frames, out = sys.argv[1], sys.argv[2], int(sys.argv[3]), sys.argv[4]
if src.endswith(".chimeraCore"):
    cfg = json.loads(zipfile.ZipFile(src).read("waterbox.config"))
else:
    cfg = json.load(open(src))
buttons = cfg["input"]["buttons"]
axes = [a["name"] for a in cfg["input"]["axes"]]
mn = cfg["input"]["mnemonics"]
def letter(name):
    return mn.get(name) or mn[name.split(" ", 1)[1]]

ranges = []
for line in open(inp):
    if line.startswith("#") or not line.strip():
        continue
    p = line.split()
    ranges.append((int(p[0]), int(p[1]), int(p[2], 16), [int(x) for x in p[3:9]] if len(p) > 3 else None))

console = [b for b in buttons if not b.startswith("P1 ")]
p1 = [b for b in buttons if b.startswith("P1 ")]
key = "#" + "".join(b + "|" for b in console) + "#" + "".join(a + "|" for a in axes) + "".join(b + "|" for b in p1)
rows = []
for f in range(1, frames + 1):
    mask, ax = 0, [0] * len(axes)
    for a, b, m, v in ranges:
        if a <= f <= b:
            mask |= m
            if v is not None:
                ax = (v + [0] * len(axes))[:len(axes)]
    held = lambda b: (mask >> buttons.index(b)) & 1
    row = "|" + "".join(letter(b) if held(b) else "." for b in console) + "|"
    row += "".join("%6d," % v for v in ax) + "".join(letter(b) if held(b) else "." for b in p1) + "|"
    rows.append(row)
open(out, "w").write("[Input]\nLogKey:" + key + "\n" + "\n".join(rows) + "\n[/Input]\n")
