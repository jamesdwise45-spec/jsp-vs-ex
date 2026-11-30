#!/usr/bin/env python3
"""ghost_build_test.py -- host test of the builder's format-2 path (no game): action words back to default-layout buttons, the one-frame
shift, a swapped key layout, player tags, and that format-1 recordings still read.  python -I installer/tools/ghost_build_test.py"""
import os, sys, tempfile
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ghost_build as gb

FAILS = []
def check(c, what):
    print(("ok   " if c else "FAIL ") + what)
    if not c: FAILS.append(what)

# jsp_ghost_core.h kKeyTable / device_word, mirrored
KEY = [0x1000, 0x2000, 0x4000, 0x8000, 0x80, 0x10, 0x20, 0x40, 0x200, 0x800, 0x400, 0x200000, 0x100, 0x80, 0x280, 0x10,
       0x210, 0x20, 0x1020, 0x220, 0xF000, 0x400000, 0x240, 0x100000, 0x200000, 0x1, 0x2, 0x4, 0x8]
def device(b, lx=128, ly=128):
    w = 0; d2 = b >> 8; d1 = b & 0xFF
    for m, v in ((0x80, 0x80), (0x40, 0x40), (0x20, 0x20), (0x10, 0x10), (0x08, 0x200), (0x04, 0x100), (0x01, 0x400), (0x02, 0x800)):
        if d2 & m: w |= v
    if d1 & 0x02: w |= 0x100000
    if d1 & 0x04: w |= 0x200000
    x, y = (lx - 128) / 127.5, (ly - 128) / 127.5
    if y < -0.5: w |= 0x1000
    if y > 0.5: w |= 0x2000
    if x < -0.5: w |= 0x4000
    if x > 0.5: w |= 0x8000
    return w
def action(dev, table=KEY):
    w = 0
    for i, m in enumerate(table):
        if m and dev & m == m: w |= 1 << i
    if dev & 0xF000: w |= 1 << 20
    return w

# every combination of the 8 face / shoulder buttons: the word turns back into the same buttons
bad = 0
for i in range(256):
    b = 0
    for j, m in enumerate((gb.SQ, gb.TRI, gb.CIR, gb.X, gb.R1, gb.R2, gb.L1, gb.L2)):
        if i >> j & 1: b |= m
    if gb.aw_buttons(action(device(b))) != b: bad += 1
check(bad == 0, f"aw_buttons inverts the default key table for all 256 button sets ({bad} wrong)")
check(gb.aw_buttons(action(device(gb.CIR, 128, 0))) == gb.CIR, "stick up + Circle: Circle (the stick stays in lx / ly)")
check(gb.stick_bits(128, 0) == (1 | 1 << 20) and gb.stick_bits(255, 128) == (8 | 1 << 20) and gb.stick_bits(128, 128) == 0, "stick bits")

# a swapped layout: guard on L1 (table[8] = L1's 0x100, table[12] = R1's 0x200), as the owner plays
SWAP = list(KEY); SWAP[8], SWAP[12] = 0x100, 0x200
w = action(device(gb.L1), SWAP)
check(gb.aw_buttons(w) == gb.R1, "owner's layout: L1 pressed for guard is learnt as the default guard button (R1)")

# the one-frame shift: the block word is a frame late in this synthetic stream
pads = [(gb.SQ if t % 10 < 3 else 0, 128 if t % 20 < 10 else 255, 128) for t in range(100)]
aw = [-1] + [action(device(b, lx, ly)) for b, lx, ly in pads[:-1]]
out, sh = gb.pad_from_action_words(pads, aw)
check(sh == 1 and [p[0] for p in out[:-1]] == [p[0] for p in pads[:-1]], f"one-frame-late words are found (shift {sh}) and give the pad's buttons")
aw0 = [action(device(b, lx, ly), SWAP) for b, lx, ly in pads]
out0, sh0 = gb.pad_from_action_words([(gb.L1 if b else 0, lx, ly) for b, lx, ly in pads], [action(device(gb.L1 if b else 0, lx, ly), SWAP) for b, lx, ly in pads])
check(sh0 == 0 and all(p[0] == (gb.R1 if q[0] else 0) for p, q in zip(out0, pads)), "same-frame words, swapped layout: R1 in the default layout")

# recordings: format 2 with player tags, format 1 without
def rec_text(fmt2):
    cols = "tick,buttons,lx,ly,rx,ry,connected,timer,vg0,vg1" + "".join(f",f{k}_{n}" for k in range(4) for n in
           ("ok", "x", "y", "z", "yaw", "hp", "hpmax", "hprec", "st", "stmax", "act", "mot")) + ("".join(f",f{k}_aw" for k in range(4)) if fmt2 else "")
    h = f"# jsp ghost recording, format {2 if fmt2 else 1}\n# build 27d34cbc\n# date x\n# stage 2\n# time_limit 300\n# local_slot 0\n# slots char/ctl/team: 39/0/0 -1/-1/-1 39/0/1 -1/-1/-1\n"
    if fmt2: h += "# player 0 Ann\n# player 2 Bob\n"
    rows = []
    for t in range(60):
        f = "".join(f",1,{t * 0.1 if k == 0 else 5.0},0.6,0,0.0,1000,1000,0,0,0,{1 if t > 30 else 0},0" if k in (0, 2) else ",0,0,0,0,0,0,0,0,0,0,-1,-1" for k in range(4))
        a = (f",{action(device(gb.L1), SWAP) if t > 30 else 0},-1,{action(device(gb.SQ)) if t > 40 else 0},-1" if fmt2 else "")
        rows.append(f"{t},{gb.L1 if t > 30 else 0},128,128,128,128,1,300,0,0{f}{a}")
    return h + cols + "\n" + "\n".join(rows) + "\n"
d = tempfile.mkdtemp(dir=os.environ.get("TMPDIR") or None)
p2, p1 = os.path.join(d, "r2.csv"), os.path.join(d, "r1.csv")
open(p2, "w").write(rec_text(True)); open(p1, "w").write(rec_text(False))
r2, r1 = gb.Rec(p2), gb.Rec(p1)
check(r2.players == {0: "Ann", 2: "Bob"} and r1.players == {}, "player tags read (format 2), none in format 1")
check(r2.aw[0] is not None and r2.aw[1] is not None and r1.aw[0] is None, "action word columns read when present")
check(r2.pad[35][0] == gb.R1 and r1.pad[35][0] == gb.L1, "format 2: the recorded L1 (guard in that layout) becomes R1; format 1 keeps the raw pad")
check(r1.n == 60 and r2.n == 60, "both formats give all rows")
print("FAILED: " + "; ".join(FAILS) if FAILS else "all passed")
sys.exit(1 if FAILS else 0)
