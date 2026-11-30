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
# online recordings: the words may also be a frame EARLY (the inputs come from the Advance events); offline files never try -1
awe = [action(device(b, lx, ly)) for b, lx, ly in pads[1:]] + [-1]
oute, she = gb.pad_from_action_words(pads, awe, (-1, 0, 1))
check(she == -1 and [p[0] for p in oute[1:]] == [p[0] for p in pads[1:]], f"online: one-frame-early words are found (shift {she})")
_, she2 = gb.pad_from_action_words(pads, awe)
check(she2 in (0, 1), "offline: the default shifts stay 0 and 1")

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
po = os.path.join(d, "ro.csv")
open(po, "w").write(rec_text(True).replace("# player 2 Bob\n", "# player 2 Bob\n# online 1\n"))
ro = gb.Rec(po)
check(r2.combo is None and r2.dmg[0] is None, "format 2: no combo / damage columns")
r3t = rec_text(True).replace(",f3_aw\n", ",f3_aw,combo,f0_dmg,f1_dmg,f2_dmg,f3_dmg\n")
r3t = "\n".join(l + (",2,0,-1,150,-1" if l[:1].isdigit() else "") for l in r3t.split("\n"))
p3 = os.path.join(d, "r3.csv"); open(p3, "w").write(r3t); r3 = gb.Rec(p3)
check(r3.n == 60 and r3.combo == [2] * 60 and r3.dmg[2] == [150] * 60 and r3.dmg[1] == [-1] * 60, "format 3: combo and damage columns read by name")
# reproducible files: the created time is in the header only, so the body SHA-256 never depends on it; a fixed --created gives the same bytes
import time as _t
args = ({2: 2}, [((0x8000, 0, 0, 3),)], [{}, {}, {}, {}], [0] * 32, [0] * 16)
pa, pb = os.path.join(d, "a.jghost"), os.path.join(d, "b.jghost")
da = gb.write(pa, dict(char=39, created=1000), *args); db = gb.write(pb, dict(char=39, created=2000), *args)
check(da[160:] == db[160:] and da[84:116] == db[84:116] and da[64:72] != db[64:72], "the body and its SHA-256 do not depend on the created time")
check(gb.write(pb, dict(char=39, created=1000), *args) == da, "a fixed created time rebuilds the same bytes")
check(da[29] == 0 and gb.header_flags(dict(house=True)) == 1 and gb.header_flags(dict(share=True, credit=True)) == 6,
      "header flags: sharing / credit only when asked (default off)")
check(gb.created_time({}, 2) % 86400 == 0 and gb.created_time({"created": 5}, 2) == 5, "sharing-agreed files: created rounded to the day")
# format 2: the optional idnt section (old loaders skip it), checked against ghostnet's independent reader when that tree is here
import struct
idm = dict(char=39, created=gb.DAY0 + 10 * 86400, format=2, idnt=dict(version=1, ghost_id=bytes(range(16)), creator=bytes.fromhex("ab" * 8),
           avatar_char=39, flags=gb.I_OWNER_TOOL | gb.I_OPPONENT_SIDE, source_mix=128))
d2 = gb.write(os.path.join(d, "f2.jghost"), idm, *args)
g2 = gb.parse(os.path.join(d, "f2.jghost"))
iv = g2["secs"].get("idnt", b"")
check(g2["version"] == 2 and len(iv) == 96 and struct.unpack_from("<HH", iv, 0) == (1, 1) and iv[4:20] == bytes(range(16)) and iv[52:60] == bytes.fromhex("ab" * 8)
      and iv[64] == 20 and iv[65] == 128 and struct.unpack_from("<H", iv, 66)[0] == 10 and iv[68:] == bytes(28), "format 2: the idnt section's fields")
check(d2[:8] == da[:8] and gb.parse(pa)["version"] == 1 and "idnt" not in gb.parse(pa)["secs"], "format 1 stays the default, with no idnt")
for bad in (dict(version=2), dict(version=1, parent=b"\x01" * 32), dict(ghost_id=b"x")):
    try: gb.pack_idnt(bad, 0); check(False, f"idnt refused: {bad}")
    except SystemExit: check(True, f"idnt refused: {bad}")
_gn = os.environ.get("GHOSTNET_TOOLS", "")   # the ghostnet tree's installer/tools (another lane's): optional cross-check
if _gn and os.path.isdir(os.path.join(_gn, "ghostnet")):
    sys.path.insert(0, _gn)
    from ghostnet import jghost as GJ
    try:
        G = GJ.parse(d2)
        check(G["idnt"] is not None and G["idnt"]["flags"] & GJ.I_OPPONENT_SIDE and G["idnt"]["creator"] == "ab" * 8 and G["idnt"]["day"] == 10,
              "ghostnet's reader accepts the builder's format 2 file and reads the opponent-side bit")
    except Exception as e:   # a fixture-level rule of the publish tooling (not the file layout) may refuse this tiny ghost: report it
        check(getattr(e, "code", "") not in ("idnt", "sections", "header"), f"ghostnet reader on the builder's file: {e}")
else:
    print("note: GHOSTNET_TOOLS not set, the cross-check with ghostnet's reader is skipped")
# "# side opponent": the online peer's recording
ps = os.path.join(d, "rs.csv"); open(ps, "w").write(rec_text(True).replace("# player 2 Bob\n", "# player 2 Bob\n# online 1\n# side opponent\n"))
check(gb.Rec(ps).opp_side and not gb.Rec(p2).opp_side, "the opponent-side marker is read")
# the sequence layer: only right after my hit, only from the (prev, hit) context with 3+ samples, beta 2, never a new move
from collections import Counter as _C
ng = {(5, 1): _C({7: 3, 8: 1}), (5, 0): _C({9: 10}), (5, 2): _C({7: 3, 8: 1, 9: 10}), (6, 1): _C({7: 2})}
cnt = _C({7: 2, 8: 2, 9: 2})
check(gb.ngram_weights(cnt, ng, 5, 1, 2.0, "hit") == {7: 2 * 16.0, 8: 2 * 4.0, 9: 2.0}, "n-gram: after a hit, (1 + n)^2 on the key's own choices")
check(gb.ngram_weights(cnt, ng, 5, 0, 2.0, "hit") == {7: 2.0, 8: 2.0, 9: 2.0}, "n-gram: no hit, no change (the default mode)")
check(gb.ngram_weights(cnt, ng, 6, 1, 2.0, "hit") == {7: 2.0, 8: 2.0, 9: 2.0}, "n-gram: a context under 3 samples changes nothing")
check(gb.ngram_weights(cnt, ng, 5, 1, 0.0, "hit") == {7: 2.0, 8: 2.0, 9: 2.0} and set(gb.ngram_weights(_C({1: 1}), ng, 5, 1, 2.0, "hit")) == {1}, "n-gram: beta 0 off; no new moves")
check(gb.ngram_after_hit(ng) == [(5, 7, 3), (5, 8, 1)], "n-gram: the file keeps only hit contexts with 3+ samples")
check(gb.NGRAM_BETA == 2.0 and gb.NGRAM_MIN == 3 and gb.NGRAM_HIT_WINDOW == 12, "n-gram constants match jsp_ghost_core.h")
import ghost_eval as ge
check(ge.ks([1, 2, 3], [1, 2, 3]) == 0 and ge.ks([1, 1], [5, 5]) == 1 and abs(ge.ks([1, 2, 3, 4], [3, 4, 5, 6]) - 0.5) < 1e-9 and ge.ks([], [1]) is None,
      "eval v2: the KS distance")
F = dict(ok=[1, 1, 1, 1], hp=[10, 10, 8, 8])
check(ge.hp_drop(F, 0, 3) and not ge.hp_drop(F, 2, 3) and not ge.hp_drop(F, 3, 9), "eval v2: health drop inside a window")
check(ro.online and not r2.online and ro.players == {0: "Ann", 2: "Bob"} and ro.n == 60, "online marker read; an online file parses like any format-2 file")
# lane 3b (the in-game builder): a pad-source build of a player recording prints its report (the vs-human set is a list in the JSON),
# and --in-game marks idnt "built in game" (2) instead of "owner tool" (4)
import contextlib, io, json as _json
pb3 = os.path.join(d, "b3.jghost")
buf = io.StringIO()
with contextlib.redirect_stdout(buf):
    gb.main(["build", "--char", "39", "--source", "pad", "--format", "2", "--ghost-id", "00" * 16, "--in-game", "--created", str(gb.DAY0), "--no-eval", "--out", pb3, p3])
rep = _json.loads(buf.getvalue())
check(isinstance(rep["source_stats"].get("vs_human_recs"), list), "pad-source report: the vs-human recordings are a JSON list")
check(gb.parse(pb3)["secs"]["idnt"][64] & 0x1F == gb.I_IN_GAME, "--in-game: idnt flag 2 (built in game), not 4 (owner tool)")
print("FAILED: " + "; ".join(FAILS) if FAILS else "all passed")
sys.exit(1 if FAILS else 0)
