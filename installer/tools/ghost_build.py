#!/usr/bin/env python3
"""ghost_build.py -- the ghost CPU builder (Phase 1). Stdlib only (Python 3.11+). Turns Phase 0 recordings (run/ghost_rec/*.csv) into a
.jghost file: a table from "situation" to "what this fighter did here, and how often", as short input chunks with their timing.

  ghost_build.py build --char 39 --alias house --house --out house_39.jghost [--source cpu|pad|auto] [--dict DICT.json] REC.csv|DIR ...
  ghost_build.py dict  --out DICT.json BABBLE_REC.csv ...     # the control dictionary: which pad chunk starts which action id
  ghost_build.py dump  FILE.jghost                            # header, sections, top keys, actions
  ghost_build.py mix   --char 39 [--slots 2] REC.csv ...      # action-class mix per distance band (for the real check)
  ghost_build.py vectors OUT.csv                              # shared key test vectors (the C++ host test reads them)

Sources of decisions ("what did the fighter choose, when"):
  pad  -- a fighter driven by a pad that the recorder wrote (Player 1 / the recorded player): cut straight from the pad. This is the
          path for real players' recordings.
  cpu  -- any fighter of the character played by the game's CPU (no pad in the file): each action the fighter STARTS is read from its
          action id and turned back into the pad chunk that starts that action, from the control dictionary (`dict`, built from a babble
          recording: a test feed of random inputs on Player 1). Moves get their direction from the fighter's own path, guards and waits
          their length. The owner's v1 ruling: ghosts learn from the CPU plus agreeing friends.
The situation key rests on game facts only (positions, facing, health, the Victory gauge and the game's own .ocm action ids through a
per-character class map), never on addresses, and the file is bound to a gameplay id (the disc + state map + key layout), not to the
port's build id, so a port update that leaves fighting alone keeps every ghost (owner decision 1).

Format: see installer/port/jsp/jsp_ghost_core.h (the loader) and P1_RESULTS.md. Version 1.
"""
import argparse, hashlib, json, math, os, random, struct, sys, time
from collections import Counter, defaultdict

def fnv(s):
    h = 2166136261
    for c in s.encode():
        h ^= c; h = (h * 16777619) & 0xFFFFFFFF
    return h

GAMEPLAY_ID = fnv("J-Stars Victory VS+ BLUS31519 1.00 | ghost state map 1 (STATE_MAP.md 2026-11-29)")
SCHEMA_ID = fnv("ghost key 1: D6 H3 A3 S8 O8 L- P4 M3 C8; levels L0 DHASOPMC L1 DHASO L2 D3SO L3 D3S; actn100")
VERSION, HEADER = 1, 160
NEUTRAL, MOVE, LIGHT, HEAVY, SPECIAL, AIR, GUARD, HIT, U = 0, 1, 2, 3, 4, 5, 6, 7, 15
CLS_NAME = ["neutral", "move", "light", "heavy", "special", "air", "guard", "hit"]
fD, fH, fA, fS, fO, fL, fP, fM, fC = range(9)
MASK_ALL = 0x1FF & ~(1 << fL)
FIGHT_BUTTONS = 0xFF00 | 0x0002 | 0x0004
SQ, TRI, CIR, X, R1, R2, L1, L2 = 0x8000, 0x1000, 0x2000, 0x4000, 0x0800, 0x0200, 0x0400, 0x0100
MAX_STEPS, MAX_TICKS = 16, 45
# Phase 2 strings (build --strings, the default): presses of attack classes that follow each other closely are one chunk, so the ghost
# plays a string the way its source did instead of re-deciding between hits (P1 landed 0.6 hits a minute against the CPU's 4.4).
STRING_GAP, STRING_TICKS = 24, 90   # the next press within this many ticks joins the string; a string chunk is at most this long
WALK_PIECE = 30                     # ticks per walk piece of the neutral action (build --walk-piece)

BAND = dict(dist=[2.5, 5.0, 9.0, 15.0, 25.0], h_lo=-1.5, h_hi=1.5, a_front=60.0, a_side=120.0, hp_low=300, hp_gap=150, vg=[2500, 7500],
            air_y=100.0, min_count=[6, 4, 3, 2])   # air_y 100: off (stage floors are not at y = 0; AIR comes from the action class)
# levels 1-4 (Easy, Normal, Hard, Full): temperature, added reaction delay (ticks), delay mode (0 the fighter's histogram, 1 its 25th
# percentile, 2 fixed), mistakes per mille, punish factor x100 (0 off). Level 4 is the full ghost: its own mix and its own reactions.
LEVELS = [(1.8, 10, 0, 250, 0), (1.4, 6, 0, 120, 70), (1.15, 3, 0, 50, 60), (1.0, 0, 0, 0, 50)]

# ---------------------------------------------------------------- recordings
# ---------------------------------------------------------------- format 2: the mapped action word (keymap-proof pads)
# The recorder writes each fighter's action word (jsp_ghost_core.h kKeyTable: what the game made of the pad through the player's own key
# config). The builder turns the recorded player's word back into the DEFAULT layout's buttons, so a ghost recorded with a custom layout
# (the owner's L1 = guard swap) replays the same moves: the runtime maps those buttons through the default table again.
AW_BUTTONS = [(4, SQ), (13, SQ), (5, TRI), (15, TRI), (6, CIR), (17, CIR), (7, X), (8, R1), (9, R2), (10, L2), (12, L1),
              (14, R1 | SQ), (16, R1 | TRI), (19, R1 | CIR), (22, R1 | X), (23, 0x0002), (11, 0x0004), (24, 0x0004)]
STICK_BITS = 0xF | (1 << 20)   # the stick's own bits (0-3 directions, 20 tilted): no key config touches them

def aw_buttons(w):
    b = 0
    for bit, m in AW_BUTTONS:
        if w >> bit & 1: b |= m
    if w >> 18 & 1: b |= CIR   # stick up + Circle: the stick is in lx / ly already
    return b & FIGHT_BUTTONS

def stick_bits(lx, ly):
    x, y = (lx - 128) / 127.5, (ly - 128) / 127.5; w = 0
    if y < -0.5: w |= 1
    if y > 0.5: w |= 2
    if x < -0.5: w |= 4
    if x > 0.5: w |= 8
    if w: w |= 1 << 20
    return w

def pad_from_action_words(pad, aw, shifts=(0, 1)):
    """-> (pad rows with buttons from the action word, shift): the block word is read one frame late or not, the shift (0 or 1) whose
    stick bits agree best with the recorded stick is used (an online recording also tries -1: its inputs come from the Advance events, whose frame
    may be one ahead of the save's). Rows without a word (-1) keep their raw buttons."""
    n = len(pad); best, shift = -1, 0
    for sh in shifts:
        agree = sum(1 for t in range(max(0, -sh), n - max(0, sh)) if aw[t + sh] >= 0 and (aw[t + sh] & STICK_BITS) == stick_bits(pad[t][1], pad[t][2]))
        if agree > best: best, shift = agree, sh
    out = []
    for t in range(n):
        w = aw[t + shift] if 0 <= t + shift < n else -1
        out.append((aw_buttons(w), pad[t][1], pad[t][2]) if w >= 0 else pad[t])
    return out, shift

class Rec:
    def __init__(self, path):
        self.path = path; self.meta = {}; self.rows = []
        cols = None
        with open(path, "r", encoding="utf-8", errors="replace") as f:
            for line in f:
                line = line.strip()
                if not line: continue
                if line.startswith("#"):
                    p = line[1:].strip().split(" ", 1)
                    if len(p) == 2: self.meta[p[0]] = p[1]
                    continue
                if line.startswith("tick"):
                    cols = line.split(","); continue
                c = line.split(",")
                if cols is None or len(c) != len(cols): continue
                self.rows.append(c)
        self.cols = cols or []
        self.ix = {n: i for i, n in enumerate(self.cols)}
        self.slots = []   # (char, ctl, team) per slot
        s = self.meta.get("slots", "")
        if ":" in s:
            for t in s.split(":", 1)[1].split():
                a = t.split("/"); self.slots.append(tuple(int(v) for v in a))
        # format 2: player tags ("# player <slot> <tag>", several lines: collected separately) and the action word columns
        self.players = {}
        with open(path, "r", encoding="utf-8", errors="replace") as f:
            for line in f:
                if line.startswith("# player "):
                    q = line.split()
                    if len(q) == 4 and q[2].isdigit(): self.players[int(q[2])] = q[3]
                elif not line.startswith("#"): break
        self.build = self.meta.get("build", "00000000")
        self.local = int(self.meta.get("local_slot", "0"))
        self.n = len(self.rows)
        # parsed per-fighter arrays
        self.f = []
        for k in range(4):
            g = lambda n, conv=float: [conv(r[self.ix[f"f{k}_{n}"]]) for r in self.rows]
            self.f.append(dict(ok=g("ok", int), x=g("x"), y=g("y"), z=g("z"), yaw=g("yaw"), hp=g("hp", int), hpmax=g("hpmax", int),
                               act=g("act", int), mot=g("mot", int)))
        self.aw = [[int(r[self.ix[f"f{k}_aw"]]) for r in self.rows] if f"f{k}_aw" in self.ix else None for k in range(4)]
        # format 3: the combo number on screen and each fighter's damage taken since the last row (-1 unknown; None in older files)
        self.combo = [int(r[self.ix["combo"]]) for r in self.rows] if "combo" in self.ix else None
        self.dmg = [[int(r[self.ix[f"f{k}_dmg"]]) for r in self.rows] if f"f{k}_dmg" in self.ix else None for k in range(4)]
        self.pad = [(int(r[1]), int(r[2]), int(r[3])) for r in self.rows]
        self.aw_shift = 0
        self.online = self.meta.get("online", "0") == "1"   # an online rollback session's confirmed ticks (jsp_ghost_rec.h NetPending)
        self.opp_side = self.meta.get("side", "") == "opponent"   # "# side opponent": the recorded slot is the online PEER (an _opp file)
        if self.aw[self.local] is not None:
            self.pad, self.aw_shift = pad_from_action_words(self.pad, self.aw[self.local], (-1, 0, 1) if self.online else (0, 1))
        self.vg = [(int(r[8]), int(r[9])) for r in self.rows]
        # the match can end with the fight HUD still up (result): everything stands still. Cut the rows after the last change of any
        # fighter's place, action or health (+30 ticks)
        last = 0
        for t in range(1, self.n):
            for F in self.f:
                if F["x"][t] != F["x"][t - 1] or F["z"][t] != F["z"][t - 1] or F["act"][t] != F["act"][t - 1] or F["hp"][t] != F["hp"][t - 1]:
                    last = t; break
        cut = min(self.n, last + 30)
        self.trimmed = self.n - cut
        if self.trimmed > 0:
            self.n = cut; self.rows = self.rows[:cut]; self.pad = self.pad[:cut]; self.vg = self.vg[:cut]
            self.aw = [w[:cut] if w is not None else None for w in self.aw]
            self.dmg = [w[:cut] if w is not None else None for w in self.dmg]
            if self.combo is not None: self.combo = self.combo[:cut]
            for F in self.f:
                for k in F: F[k] = F[k][:cut]

    def team(self, k):
        return self.slots[k][2] if k < len(self.slots) and self.slots[k][2] >= 0 else (0 if k < 2 else 1)

    def char(self, k):
        return self.slots[k][0] if k < len(self.slots) else -1

    def obs(self, k, t):
        F = self.f[k]
        return (F["ok"][t], F["x"][t], F["y"][t], F["z"][t], F["yaw"][t], F["hp"][t], F["hpmax"][t], F["act"][t])

    def opponent(self, k, t):
        """the nearest readable opposing fighter with health left (-1 none)"""
        me = self.f[k]
        if not me["ok"][t]: return -1
        best, bd = -1, 1e18
        for j in range(4):
            if self.team(j) == self.team(k) or not self.f[j]["ok"][t] or self.f[j]["hp"][t] <= 0: continue
            d = (self.f[j]["x"][t] - me["x"][t]) ** 2 + (self.f[j]["z"][t] - me["z"][t]) ** 2
            if d < bd: bd, best = d, j
        return best

def load_recs(paths):
    out = []
    for p in paths:
        if os.path.isdir(p):
            for n in sorted(os.listdir(p)):
                if n.endswith(".csv"): out.append(os.path.join(p, n))
        else: out.append(p)
    recs = []
    for p in out:
        try:
            r = Rec(p)
        except (OSError, KeyError, ValueError) as e:
            print(f"skip {p}: {e}", file=sys.stderr); continue
        if r.n < 60 or "f0_act" not in r.ix:
            print(f"skip {p}: not a recording ({r.n} rows)", file=sys.stderr); continue
        recs.append(r)
    return recs

# ---------------------------------------------------------------- the key (must equal jsp_ghost_core.h)
def wrap180(a):
    while a > 180.0: a -= 360.0
    while a < -180.0: a += 360.0
    return a

def state_class(mm, o, band=BAND):
    ok, x, y, z, yaw, hp, hpmax, act = o
    if not ok: return U
    c = mm.get(act, U)
    if c in (NEUTRAL, MOVE) and y > band["air_y"]: c = AIR
    return c

def features(mm, me, opp_now, opp_then, vg, prev, mask=MASK_ALL, band=BAND):
    f = [U] * 9
    if me[0] and opp_now[0]:
        dx, dz = opp_now[1] - me[1], opp_now[3] - me[3]
        d = math.sqrt(dx * dx + dz * dz)
        k = 0
        while k < 5 and d >= band["dist"][k]: k += 1
        f[fD] = k
        dy = opp_now[2] - me[2]
        f[fH] = 0 if dy < band["h_lo"] else 2 if dy > band["h_hi"] else 1
        if d > 1e-4:
            a = abs(wrap180(math.atan2(dx, dz) * 57.29577951308232 - me[4]))
            f[fA] = 0 if a < band["a_front"] else 1 if a < band["a_side"] else 2
        else: f[fA] = 0
        if me[6] > 0 and opp_now[6] > 0:
            mf, of = me[5] * 1000 // me[6], opp_now[5] * 1000 // opp_now[6]
            f[fP] = 0 if mf < band["hp_low"] else 1 if mf < of - band["hp_gap"] else 3 if mf > of + band["hp_gap"] else 2
    f[fS] = state_class(mm, me, band)
    f[fO] = state_class(mm, opp_then, band)
    if vg >= 0: f[fM] = 0 if vg < band["vg"][0] else 1 if vg < band["vg"][1] else 2
    f[fC] = U if (prev is None or prev < 0 or prev > 15) else prev
    return [f[i] if (mask >> i) & 1 else U for i in range(9)]

def d3(d): return U if d == U else 0 if d <= 1 else 1 if d <= 3 else 2

def make_key(level, f):
    v = [U] * 9
    v[fD] = f[fD]; v[fS] = f[fS]
    if level <= 2: v[fO] = f[fO]
    if level <= 1: v[fH] = f[fH]; v[fA] = f[fA]
    if level == 0: v[fP] = f[fP]; v[fM] = f[fM]; v[fC] = f[fC]
    if level >= 2: v[fD] = d3(f[fD])
    k = level << 60
    for i in range(15): k |= ((v[i] & 0xF) if i < 9 else 0xF) << (4 * i)
    return k

# ---------------------------------------------------------------- directions
def unit_to(me, opp):
    dx, dz = opp[1] - me[1], opp[3] - me[3]
    l = math.hypot(dx, dz)
    return (dx / l, dz / l) if l > 1e-4 else None

def rel_dir(vx, vz, t):
    """world vector -> relative dir 1..8 (1 toward, 3 right = (tz, -tx), 5 away, 7 left); 0 when too short or no opponent line"""
    if t is None or math.hypot(vx, vz) < 1e-4: return 0
    tx, tz = t; rx, rz = tz, -tx
    a = math.atan2(vx * rx + vz * rz, vx * tx + vz * tz)   # angle from toward, positive toward right
    k = int(round(a / (math.pi / 4))) % 8
    return k + 1

RAW_DIRS = {(128, 128): 0, (128, 0): 1, (255, 128): 3, (128, 255): 5, (0, 128): 7, (218, 37): 2, (218, 218): 4, (37, 218): 6, (37, 37): 8}
def raw_dir(lx, ly, dead=40):
    """the pad stick as a raw 8-way dir (1 up, 3 right, 5 down, 7 left) and magnitude (0, 1 half, 2 full)"""
    x, y = lx - 128, 128 - ly
    m = math.hypot(x, y)
    if m < dead: return 0, 0
    k = int(round(math.atan2(x, y) / (math.pi / 4))) % 8
    return k + 1, (2 if m > 100 else 1)

# ---------------------------------------------------------------- the control dictionary (from babble recordings)
def press_templates(rec, k=0):
    """press edges on slot k's pad: (tick, steps) with steps = [(buttons, rawdir, mag, ticks)], the modifier held before the press included"""
    out = []
    pads = rec.pad
    for t in range(1, rec.n):
        b, lx, ly = pads[t]; pb = pads[t - 1][0]
        new = b & ~pb & FIGHT_BUTTONS
        if not new: continue
        n = 1
        while t + n < rec.n and pads[t + n] == pads[t] and n < MAX_TICKS: n += 1
        d, m = raw_dir(lx, ly)
        steps = [(b & FIGHT_BUTTONS, d, m, n)]
        if pb & FIGHT_BUTTONS and (pb & b) == pb:   # a modifier (R1 / L1 / L2) held first
            j = 1
            while t - j - 1 >= 0 and pads[t - j - 1][0] == pb and j < 6: j += 1
            d0, m0 = raw_dir(*pads[t - 1][1:])
            steps.insert(0, (pb & FIGHT_BUTTONS, d0, m0, j))
        out.append((t, steps))
    return out

def act_changes(F):
    """[(tick, act)] where the action id changes (the first readable tick counts)"""
    out, prev = [], None
    for t, (ok, a) in enumerate(zip(F["ok"], F["act"])):
        if not ok or a < 0: continue
        if a != prev: out.append((t, a)); prev = a
    return out

def hit_ticks(F):
    s = set()
    for t in range(1, len(F["hp"])):
        if F["ok"][t] and F["ok"][t - 1] and F["hp"][t] < F["hp"][t - 1]:
            s.update(range(t - 2, t + 3))
    return s

AIR_ACTS = set()   # filled from the dictionary's classes (jump actions), used for the "pressed in the air" split

def cur_act(F, t):
    a = -1
    for u in range(t, -1, -1):
        if F["ok"][u] and F["act"][u] >= 0: return F["act"][u]
    return a

def button_class(b):
    if b & (R1 | L1 | L2) and b & (SQ | TRI | CIR): return SPECIAL
    if b & SQ: return LIGHT
    if b & TRI: return HEAVY
    if b & CIR: return SPECIAL
    if b & X: return AIR
    if b & R1: return GUARD
    if b & (R2 | L2): return MOVE
    if b & L1: return SPECIAL
    return NEUTRAL

def build_dict(recs):
    """-> dict: classes {act: class}, press {act: {air: [[steps, count]...]}}, auto acts, the raw->relative stick mapping"""
    press = defaultdict(lambda: defaultdict(Counter))   # act -> air -> steps -> n
    entries = Counter(); pressed = Counter(); hit = Counter(); vote = defaultdict(Counter)
    stick_ang = defaultdict(list)
    for rec in recs:
        k = rec.local
        if k >= len(rec.slots) or rec.slots[k][1] != 0: continue   # only a pad-driven slot teaches the dictionary
        F = rec.f[k]
        ch = act_changes(F); hits = hit_ticks(F)
        at = {t: a for t, a in ch}
        for t, a in ch:
            entries[a] += 1
            if t in hits: hit[a] += 1
        for t in range(1, rec.n):   # stick starts (no button): which action follows
            b, lx, ly = rec.pad[t]; d, m = raw_dir(lx, ly); d0, m0 = raw_dir(*rec.pad[t - 1][1:])
            if d and not d0 and not (b & FIGHT_BUTTONS):
                for dt in range(1, 7):
                    if t + dt in at:
                        if t + dt not in hits: vote[at[t + dt]][MOVE] += 1
                        break
        for t, steps in press_templates(rec, k):
            for dt in range(1, 7):   # the first action change 1..6 ticks after the press
                if t + dt in at:
                    a = at[t + dt]
                    if t + dt in hits: break
                    air = 1 if cur_act(F, t) in AIR_ACTS else 0
                    key = json.dumps(steps)
                    press[a][air][key] += 1; pressed[a] += 1
                    vote[a][button_class(steps[-1][0])] += 1
                    break
        # stick holds: which world direction does each raw stick direction move the fighter, relative to the opponent line
        pads = rec.pad
        t = 0
        while t < rec.n:
            b, lx, ly = pads[t]; d, m = raw_dir(lx, ly)
            n = 1
            while t + n < rec.n and pads[t + n] == pads[t]: n += 1
            if d and not b and n >= 12 and F["ok"][t] and F["ok"][t + n - 1]:
                j = rec.opponent(k, t)
                if j >= 0:
                    tv = unit_to(rec.obs(k, t), rec.obs(j, t))
                    vx, vz = F["x"][t + n - 1] - F["x"][t + 2], F["z"][t + n - 1] - F["z"][t + 2]
                    if tv and math.hypot(vx, vz) > 1.0:
                        tx, tz = tv
                        stick_ang[d].append(math.degrees(math.atan2(vx * tz + vz * -tx, vx * tx + vz * tz)))
            t += n
    classes = {}
    for a, n in entries.items():
        if a == 0: classes[a] = NEUTRAL; continue
        # a stick start that is the most common way in: a move (run / walk), not the button noise around it
        if vote[a] and vote[a].most_common(1)[0][0] == MOVE: classes[a] = MOVE; continue
        if hit[a] >= 0.5 * n and pressed[a] < 0.3 * n: classes[a] = HIT; continue
        if vote[a]: classes[a] = vote[a].most_common(1)[0][0]
    # raw stick dir -> relative dir offset (circular mean per raw dir)
    stick = {}
    for d, angs in stick_ang.items():
        sx = sum(math.sin(math.radians(a)) for a in angs); cx = sum(math.cos(math.radians(a)) for a in angs)
        stick[d] = dict(n=len(angs), mean=round(math.degrees(math.atan2(sx, cx)), 1), spread=round(math.hypot(sx, cx) / max(1, len(angs)), 2))
    # the mapping: is stick right = relative right (+90) or left (-90)? up = toward?
    up = stick.get(1, {}).get("mean", 0.0); right = stick.get(3, {}).get("mean", 90.0)
    flip = 1 if wrap180(right - up) > 0 else -1
    return dict(classes={str(a): c for a, c in classes.items()},
                press={str(a): {str(air): [[json.loads(s), n] for s, n in c.most_common(4)] for air, c in v.items()} for a, v in press.items()},
                entries={str(a): n for a, n in entries.items()}, pressed={str(a): n for a, n in pressed.items()},
                hit={str(a): n for a, n in hit.items()}, stick=stick, stick_up_offset=round(up, 1), stick_right_sign=flip)

def raw_to_rel(d, dic):
    """a raw stick dir (1 up ...) as a relative dir: up -> the measured offset (about toward), right -> the measured side"""
    if d == 0: return 0
    off = dic.get("stick_up_offset", 0.0); sign = dic.get("stick_right_sign", 1)
    a = off + sign * (d - 1) * 45.0
    return int(round(a / 45.0)) % 8 + 1

# ---------------------------------------------------------------- move class map for the builder
def move_map(dic, recs, char, override=None):
    mm = {int(a): c for a, c in dic.get("classes", {}).items()}
    # acts of the character seen in the recordings but not in the dictionary: hit when they start on a health drop, else by speed / height
    ent = Counter(); hit = Counter(); fast = Counter(); air = Counter()
    for rec in recs:
        for k in range(4):
            if rec.char(k) != char: continue
            F = rec.f[k]; hits = hit_ticks(F)
            for t, a in act_changes(F):
                if a in mm: continue
                ent[a] += 1
                if t in hits: hit[a] += 1
                if F["y"][t] > BAND["air_y"]: air[a] += 1
                if t + 6 < rec.n and math.hypot(F["x"][t + 6] - F["x"][t], F["z"][t + 6] - F["z"][t]) > 1.2: fast[a] += 1
    for a, n in ent.items():
        mm[a] = HIT if hit[a] >= 0.5 * n else AIR if air[a] >= 0.6 * n else MOVE if fast[a] >= 0.6 * n else SPECIAL
    if override and os.path.isfile(override):
        for line in open(override):
            p = line.strip().split(",")
            if len(p) >= 2 and p[0].strip().isdigit(): mm[int(p[0])] = int(p[1])
    return mm

# ---------------------------------------------------------------- decisions
def quant_ticks(n):
    for q in (2, 4, 6, 8, 11, 15, 20, 30, 45):
        if n <= q: return q
    return 45

def chunk_norm(steps, cap=MAX_TICKS):
    """clip to 16 steps / cap ticks (45, a string 90; a step is at most 45), merge equal neighbours, buttons masked; -> tuple of (buttons, dir, mag, ticks)"""
    out = []
    for b, d, m, n in steps:
        b &= FIGHT_BUTTONS
        if d == 0: m = 0
        if m == 0: d = 0
        n = max(1, min(MAX_TICKS, int(n)))
        if out and out[-1][:3] == (b, d, m) and out[-1][3] + n <= MAX_TICKS: out[-1] = (b, d, m, out[-1][3] + n)
        else: out.append((b, d, m, n))
    tot, res = 0, []
    for s in out[:MAX_STEPS]:
        if tot >= cap: break
        n = min(s[3], cap - tot); res.append((s[0], s[1], s[2], n)); tot += n
    return tuple(res)

def strings(dec, gap=STRING_GAP, cap=STRING_TICKS, stats=None):
    """[(t, chunk)] -> the same with each run of attack chunks (light / heavy / special) whose presses follow within gap ticks joined into
    one chunk (the first chunk cut to the gap, then the next, ...; at most 16 steps and cap ticks). Other chunks pass unchanged."""
    out = []; i = 0
    while i < len(dec):
        t, c = dec[i]
        if chunk_class(c) not in (LIGHT, HEAVY, SPECIAL):
            out.append((t, c)); i += 1; continue
        steps = list(c); j = i + 1; joined = 1
        while j < len(dec):
            t2, c2 = dec[j]; tp = dec[j - 1][0]
            if chunk_class(c2) not in (LIGHT, HEAVY, SPECIAL) or t2 - tp > gap: break
            # cut the string so far at the next press: keep its first (t2 - t) ticks
            keep, tot = [], 0
            for st in steps:
                if tot >= t2 - t: break
                n = min(st[3], t2 - t - tot); keep.append((st[0], st[1], st[2], n)); tot += n
            if tot < t2 - t: keep.append((0, 0, 0, t2 - t - tot))
            cand = chunk_norm(keep + list(c2), cap)
            if len(cand) >= MAX_STEPS or sum(x[3] for x in cand) >= cap: break
            steps = list(cand); j += 1; joined += 1
        out.append((t, chunk_norm(steps, cap) if joined > 1 else c))
        if stats is not None and joined > 1: stats["strings"] = stats.get("strings", 0) + 1; stats["string_presses"] = stats.get("string_presses", 0) + joined
        i = j
    return out

def chunk_class(steps):
    for b, d, m, n in steps:
        if b:
            c = button_class(b)
            if c != NEUTRAL: return c
    return MOVE if any(s[1] for s in steps) else NEUTRAL

def cpu_decisions(rec, k, mm, dic, stats):
    """[(t, chunk, key_row_tick)] for a CPU fighter: each pressable action it starts, each move / guard segment, waits every 15 ticks"""
    F = rec.f[k]; ch = act_changes(F); out = []
    press = dic.get("press", {})
    ch.append((rec.n, -1))
    for i in range(len(ch) - 1):
        t, a = ch[i]; t2 = ch[i + 1][0]; seg = t2 - t
        c = mm.get(a, U)
        j = rec.opponent(k, max(0, t - 1))
        tv = unit_to(rec.obs(k, max(0, t - 1)), rec.obs(j, max(0, t - 1))) if j >= 0 else None
        if c == HIT or c == U:
            stats["state"] += 1; continue
        if c == NEUTRAL:
            n = seg
            u = t
            # the "neutral" action also walks (run p1_check1: 0.085 units a tick in act 0, the CPU closing in): a piece of up to 30 ticks
            # that went somewhere (1.5 units or more) is a walk toward that direction; one that stayed is a wait
            while n > 0:
                q = min(WALK_PIECE, n); e = min(u + q - 1, rec.n - 1)
                vx, vz = F["x"][e] - F["x"][u], F["z"][e] - F["z"][u]
                j2 = rec.opponent(k, u); tv2 = unit_to(rec.obs(k, u), rec.obs(j2, u)) if j2 >= 0 else None
                d = rel_dir(vx, vz, tv2) if math.hypot(vx, vz) >= 1.5 else 0
                out.append((u, chunk_norm([(0, d, 1 if d else 0, quant_ticks(q))]))); stats["walk" if d else "wait"] = stats.get("walk" if d else "wait", 0) + 1
                u += q; n -= q
            continue
        best = ((press.get(str(a)) or {}).get("0") or (press.get(str(a)) or {}).get("1") or [[None]])[0][0]
        dash = bool(best) and bool(best[-1][0] & (R2 | L2))
        if c == MOVE and not dash:
            e = min(t + 15, t2 - 1, rec.n - 1)
            vx, vz = F["x"][e] - F["x"][t], F["z"][e] - F["z"][t]
            d = rel_dir(vx, vz, tv)
            out.append((t, chunk_norm([(0, d, 2 if d else 0, quant_ticks(min(seg, MAX_TICKS)))]))); stats["move"] += 1
            continue
        if c == GUARD:
            out.append((t, chunk_norm([(R1, 0, 0, quant_ticks(min(seg, MAX_TICKS)))]))); stats["guard"] += 1; continue
        pa = press.get(str(a))
        air = "1" if mm.get(cur_act(F, max(0, t - 1)), U) == AIR else "0"
        cand = (pa or {}).get(air) or (pa or {}).get("1" if air == "0" else "0")
        if not cand:
            stats["unmapped"] += 1; stats["unmapped_acts"][a] += 1; continue
        steps = cand[0][0]
        e = min(t + 8, t2 - 1, rec.n - 1)
        vd = rel_dir(F["x"][e] - F["x"][t], F["z"][e] - F["z"][t], tv)
        st = []
        for b, d, m, n in steps:
            rd = raw_to_rel(d, dic) if d else 0
            if c == MOVE and vd: rd, m = vd, 2   # a dash: the direction it really went
            st.append((b, rd, m if rd else 0, n))
        used = sum(s[3] for s in st)
        if seg > used: st.append((0, 0, 0, quant_ticks(min(seg - used, MAX_TICKS))))
        out.append((t, chunk_norm(st))); stats["press"] += 1
    return out

def pad_decisions(rec, k, dic):
    """[(t, chunk)] for a pad-driven fighter: cut at presses, at stick changes held 2+ ticks and every 15 ticks of unchanged pad"""
    pads = rec.pad; F = rec.f[k]
    def norm(t):
        b, lx, ly = pads[t]; d, m = raw_dir(lx, ly)
        return (b & FIGHT_BUTTONS, d, m)
    cuts = [0]
    last = 0
    for t in range(1, rec.n):
        a, p = norm(t), norm(t - 1)
        new = a[0] & ~p[0]
        stick = a[1:] != p[1:] and t + 1 < rec.n and norm(t + 1)[1:] == a[1:]
        if new or stick or t - last >= 15: cuts.append(t); last = t
    cuts.append(rec.n)
    out = []
    for i in range(len(cuts) - 1):
        t, t2 = cuts[i], min(cuts[i + 1], cuts[i] + MAX_TICKS)
        j = rec.opponent(k, t)
        steps = []
        for u in range(t, t2):
            b, d, m = norm(u)
            steps.append((b, raw_to_rel(d, dic) if d else 0, m, 1))
        out.append((t, chunk_norm(steps)))
    return out

def reaction_samples(rec, k, mm, dec_ticks):
    """ticks from an opponent starting an attack within mid range to this fighter's next decision (2..24)"""
    out = []
    dts = sorted(dec_ticks)
    import bisect
    for j in range(4):
        if rec.team(j) == rec.team(k): continue
        F = rec.f[j]
        for t, a in act_changes(F):
            if mm.get(a, U) not in (LIGHT, HEAVY, SPECIAL): continue
            me, op = rec.obs(k, t), rec.obs(j, t)
            if not (me[0] and op[0]) or math.hypot(op[1] - me[1], op[3] - me[3]) > BAND["dist"][2]: continue
            i = bisect.bisect_right(dts, t)
            if i < len(dts) and 2 <= dts[i] - t <= 24: out.append(dts[i] - t)
    return out

# ---------------------------------------------------------------- build
def collect(a):
    """the decisions of a build: recordings, move map, actions kept, [(rec, fighter, tick, features, action)], stats, reaction samples,
    ticks, builds, trimmed ticks (shared by build and ghost_eval.py)"""
    global WALK_PIECE
    WALK_PIECE = getattr(a, "walk_piece", WALK_PIECE)
    recs = load_recs(a.recs)
    if not recs: raise SystemExit("no recordings")
    dic = json.load(open(a.dict)) if a.dict else {}
    builds = sorted({r.build for r in recs})
    trimmed = sum(r.trimmed for r in recs)
    mm = move_map(dic, recs, a.char, a.movemap)
    stats = dict(state=0, move=0, guard=0, press=0, unmapped=0, unmapped_acts=Counter())
    rows = []   # (rec index, fighter, tick, chunk)
    reac = []
    ticks = 0
    for ri, rec in enumerate(recs):
        for k in range(4):
            if rec.char(k) != a.char or k >= len(rec.slots): continue
            if a.slots and k not in a.slots: continue
            if getattr(a, "player", None) and rec.players.get(k) != a.player: continue   # format 2: this player's fighters only
            ctl = rec.slots[k][1]
            padsrc = ctl == 0 and k == rec.local
            human = ctl == 0   # a local 2 Players' second pad: not on the recorded pad, learnt from its state like a CPU fighter
            if a.source == "cpu" and (padsrc or (human and not getattr(a, "player", None))): continue
            if a.source == "pad" and not padsrc: continue
            nact = len(act_changes(rec.f[k])); nok = max(1, sum(rec.f[k]["ok"]))
            if not padsrc and nact * 1000 < 8 * nok:   # a "CPU" slot that hardly acts (a ghost or a dummy held it): not the CPU's play
                stats.setdefault("idle_fighters", []).append(f"{os.path.basename(rec.path)}:{k}"); continue
            dec = pad_decisions(rec, k, dic) if padsrc else cpu_decisions(rec, k, mm, dic, stats)
            if getattr(a, "strings", True): dec = strings(dec, stats=stats)
            ticks += sum(rec.f[k]["ok"])
            rows += [(ri, k, t, c) for t, c in dec]
            if padsrc and rec.opp_side: stats["opp_side_decisions"] = stats.get("opp_side_decisions", 0) + len(dec)   # idnt bit 4
            if ctl == 0: stats.setdefault("vs_human_recs", set()).update([ri] if any(rec.slots[j][1] == 0 and rec.team(j) != rec.team(k) for j in range(min(4, len(rec.slots)))) else [])
            reac += reaction_samples(rec, k, mm, [t for t, c in dec])
    if not rows: raise SystemExit(f"no decisions for character {a.char}")
    # actions: dedupe, cap 1024 (the rarest are folded into their class's most common chunk)
    cnt = Counter(c for _, _, _, c in rows)
    keep = [c for c, _ in cnt.most_common(1024)]
    top_of_cls = {}
    for c in keep: top_of_cls.setdefault(chunk_class(c), c)
    idx = {c: i for i, c in enumerate(keep)}
    def aid(c):
        if c in idx: return idx[c]
        return idx[top_of_cls.get(chunk_class(c), keep[0])]
    # keys: the state one tick before the decision (own and opponent), the class of the previous chunk
    recs_dec = []
    prev_by = {}
    for ri, k, t, c in sorted(rows, key=lambda r: (r[0], r[1], r[2])):
        rec = recs[ri]; tt = max(0, t - 1)
        j = rec.opponent(k, tt)
        me = rec.obs(k, tt)
        op = rec.obs(j, tt) if j >= 0 else (0, 0, 0, 0, 0, 0, 0, -1)
        vg = rec.vg[tt][rec.team(k)]
        prev = prev_by.get((ri, k))
        f = features(mm, me, op, op, vg, prev)
        recs_dec.append((ri, k, t, f, aid(c)))
        prev_by[(ri, k)] = chunk_class(keep[aid(c)])
    return dict(recs=recs, mm=mm, keep=keep, recs_dec=recs_dec, stats=stats, reac=reac, ticks=ticks, builds=builds, trimmed=trimmed)

def build(a):
    c = collect(a)
    recs, mm, keep, recs_dec, stats, reac, ticks, builds, trimmed = (c[k] for k in ('recs', 'mm', 'keep', 'recs_dec', 'stats', 'reac', 'ticks', 'builds', 'trimmed'))
    # hold out every 5th decision run (blocks of 50) for the eval when there is one recording, else the last recording
    held = set()
    if a.eval:
        if len({r[0] for r in recs_dec}) >= 3:
            last = max(r[0] for r in recs_dec); held = {i for i, r in enumerate(recs_dec) if r[0] == last}
        else: held = {i for i in range(len(recs_dec)) if (i // 50) % 5 == 4}
    tables = build_tables(recs_dec, [i for i in range(len(recs_dec)) if i not in held])
    ev = evaluate(tables, [recs_dec[i] for i in sorted(held)], keep) if held else None
    if a.eval and held:   # the shipped file uses every decision
        tables = build_tables(recs_dec, range(len(recs_dec)))
    hist = [0] * 32
    for d in reac: hist[min(31, d)] += 1
    if not reac: hist[6] = 1
    meta = dict(char=a.char, alias=a.alias, house=a.house, level=a.level, matches=len(recs), ticks=ticks, build=int(builds[0], 16) if builds else 0, created=getattr(a, "created", None),
                share=getattr(a, "share", False), credit=getattr(a, "credit", False))
    if getattr(a, "format", 1) == 2:   # format 2: the optional identity section (old loaders skip it; the publish gate needs it)
        meta["format"] = 2
        meta["idnt"] = dict(version=a.ghost_version, ghost_id=bytes.fromhex(a.ghost_id) if a.ghost_id else os.urandom(16),
                            parent=bytes.fromhex(a.parent) if a.parent else bytes(32), creator=bytes.fromhex(a.creator) if a.creator else bytes(8),
                            avatar_char=a.char if a.avatar_char is None else a.avatar_char, avatar_costume=a.avatar_costume,
                            flags=(I_IN_GAME if getattr(a, "in_game", False) else I_OWNER_TOOL) | (I_OPPONENT_SIDE if stats.get("opp_side_decisions") else 0),
                            source_mix=int(round(255 * len(stats.get("vs_human_recs", ())) / max(1, len(recs)))))
    st = [0] * 16
    if ev:
        st[0:4] = [int(1000 * ev["cov"][i]) for i in range(4)]; st[4] = int(1000 * ev["any"]); st[5] = int(1000 * (1 - ev["any"]))
        st[6] = int(1000 * ev["top1"]); st[7] = int(1000 * ev["top3"]); st[8] = int(1000 * ev["cls1"])
    tot = stats["press"] + stats["move"] + stats["guard"] + stats["unmapped"]
    st[9] = int(1000 * stats["unmapped"] / tot) if tot else 0
    if getattr(a, "ngram", True):   # the sequence layer: what this player did after each chunk when the hit had just connected
        ctx = decision_context(recs, recs_dec)
        meta["ngram"] = ngram_after_hit(ngram_tables(recs_dec, range(len(recs_dec)), ctx))
    data = write(a.out, meta, mm, keep, tables, hist, st, style=json.load(open(a.style)) if a.style else None)
    rep = dict(out=a.out, bytes=len(data), recordings=len(recs), builds=builds, trimmed_still_ticks=trimmed, decisions=len(recs_dec), actions=len(keep),
               keys=[len(t) for t in tables], source_stats={k: (dict(v.most_common(12)) if isinstance(v, Counter) else sorted(v) if isinstance(v, set) else v) for k, v in stats.items()},
               reaction=dict(n=len(reac), median=sorted(reac)[len(reac) // 2] if reac else None), eval=ev,
               class_mix={CLS_NAME[c]: n for c, n in sorted(Counter(chunk_class(keep[r[4]]) for r in recs_dec).items())},
               movemap=len(mm))
    print(json.dumps(rep, indent=1))
    if a.report: json.dump(rep, open(a.report, "w"), indent=1)

# ---------------------------------------------------------------- sequence layer (n-gram, test17): what the player does NEXT
# Context = (the previous chunk's action id of this fighter, my hit connected in the last NGRAM_HIT_WINDOW ticks: 0 / 1); context hit 2 = any.
# At a decision the key's counts are multiplied by (1 + n(next | context))^beta, with n from the (prev, hit) context when it holds at least
# NGRAM_MIN samples, else from (prev, any), else no change. It only reweights the key's own choices: never a move the key never saw.
NGRAM_HIT_WINDOW, NGRAM_MIN, NGRAM_ANY = 12, 3, 2

def hp_drop(F, t0, t1):
    """the fighter lost health between ticks t0 and t1 (t0 < t1, clipped to the recording)"""
    t0, t1 = max(0, t0), min(len(F["hp"]) - 1, t1)
    return t1 > t0 and F["ok"][t0] and F["ok"][t1] and F["hp"][t1] < F["hp"][t0]

def decision_context(recs, recs_dec):
    """per decision: (previous action id of the same fighter in the same recording or -1, my hit connected 0/1). recs_dec is in
    (recording, fighter, tick) order (collect())."""
    out, last = [], {}
    for ri, k, t, f, act in recs_dec:
        rec = recs[ri]; j = rec.opponent(k, max(0, t - 1))
        hit = 0
        if j >= 0:
            hit = 1 if hp_drop(rec.f[j], t - NGRAM_HIT_WINDOW, t) else 0
            if rec.combo is not None and t > 0 and rec.combo[t - 1] > 0: hit = 1
        out.append((last.get((ri, k), -1), hit))
        last[(ri, k)] = act
    return out

def ngram_tables(recs_dec, use, ctx):
    """{(prev, hit): Counter(next)} with hit 0 / 1 and the pooled (prev, NGRAM_ANY), from the decisions `use`"""
    m = defaultdict(Counter)
    for i in use:
        prev, hit = ctx[i]
        if prev < 0: continue
        act = recs_dec[i][4]
        m[(prev, hit)][act] += 1; m[(prev, NGRAM_ANY)][act] += 1
    return m

def ngram_context(ng, prev, hit):
    """the context's Counter (or None): (prev, hit) with NGRAM_MIN+ samples, else (prev, any)"""
    if prev is None or prev < 0: return None
    for h in (hit, NGRAM_ANY):
        c = ng.get((prev, h))
        if c and sum(c.values()) >= NGRAM_MIN: return c
    return None

# The shipped rule (ghost_eval v2 sweep, 7 recordings, 2026-11-29): ONLY right after my hit connected, from the (prev, hit) context alone, beta 2.
# The pooled every-situation variant raised top1 but tripled self-repeats in a sampled rollout (0.14 -> 0.63 against the source's 0.25).
# GHOST_NGRAM_MODE (exploration only): "all" = every situation with the pooled fallback, "noself" = no boost of a repeat (adds to either).
NGRAM_BETA = 2.0
NGRAM_MODE = os.environ.get("GHOST_NGRAM_MODE", "hit")

def ngram_weights(cnt, ng, prev, hit, beta, mode=None):
    """{action: weight} for a key's Counter `cnt` under the sequence layer (beta 0 = the plain counts)"""
    mode = NGRAM_MODE if mode is None else mode
    if "all" not in mode:   # after my hit only, and only from what followed a HIT (no pooled fallback)
        c = ng.get((prev, 1)) if beta and hit and prev is not None and prev >= 0 else None
        if c is not None and sum(c.values()) < NGRAM_MIN: c = None
    else:
        c = ngram_context(ng, prev, hit) if beta else None
    if not c: return {a: float(v) for a, v in cnt.items()}
    ns = "noself" in mode
    return {a: v * (1.0 + (0 if ns and a == prev else c.get(a, 0))) ** beta for a, v in cnt.items()}

def ngram_after_hit(ng):
    """the file's ngrm records: [(prev, next, count)] of the hit contexts with NGRAM_MIN+ samples, sorted (the runtime uses only these)"""
    out = []
    for (prev, hit), c in ng.items():
        if hit != 1 or sum(c.values()) < NGRAM_MIN: continue
        out += [(prev, nxt, min(65535, n)) for nxt, n in c.items()]
    return sorted(out)

def build_tables(recs_dec, use):
    tabs = []
    for lv in range(4):
        m = defaultdict(Counter)
        for i in use:
            ri, k, t, f, act = recs_dec[i]
            m[make_key(lv, f)][act] += 1
        mc = BAND["min_count"][lv]
        tabs.append({key: c for key, c in m.items() if sum(c.values()) >= mc})
    return tabs

def evaluate(tables, held, keep):
    n = len(held); cov = [0] * 4; anyc = 0; top1 = top3 = cls1 = 0
    for ri, k, t, f, act in held:
        for lv in range(4):
            c = tables[lv].get(make_key(lv, f))
            if c:
                cov[lv] += 1; anyc += 1
                order = [x for x, _ in c.most_common(3)]
                top1 += order[0] == act; top3 += act in order
                cls1 += chunk_class(keep[order[0]]) == chunk_class(keep[act])
                break
    return dict(n=n, cov=[x / n for x in cov], any=anyc / n, top1=top1 / max(1, anyc), top3=top3 / max(1, anyc), cls1=cls1 / max(1, anyc))

# ---------------------------------------------------------------- the file
def tagb(t): return t.encode()

# idnt (format 2, OPTIONAL section, GHOST_ECOSYSTEM_PLAN 4.2 and docs/GHOST_PROTOCOL.md; the same layout as ghostnet's jghost.pack_idnt):
#   u16 section version 1, u16 ghost version, 16 ghost id, 32 parent body SHA-256 (0 for version 1), 8 creator key id, u16 avatar character,
#   u16 avatar costume, u8 flags, u8 source mix (share of matches vs humans, 1/255), u16 days since 2026-01-01, 28 x 0
I_FROZEN, I_IN_GAME, I_OWNER_TOOL, I_LOOPS, I_OPPONENT_SIDE = 1, 2, 4, 8, 16
DAY0 = 1767225600   # 2026-01-01 00:00 UTC

def pack_idnt(i, created):
    ver = int(i.get("version", 1))
    if not 1 <= ver <= 65535: raise SystemExit("idnt: the ghost version is 1..65535")
    parent = i.get("parent", bytes(32))
    if (ver == 1) != (parent == bytes(32)): raise SystemExit("idnt: version 1 has no parent; a later version must name its parent body SHA-256")
    gid, cre = i.get("ghost_id", bytes(16)), i.get("creator", bytes(8))
    if len(gid) != 16 or len(parent) != 32 or len(cre) != 8: raise SystemExit("idnt: ghost id 16, parent 32, creator 8 bytes")
    day = max(0, min(65535, (int(created) - DAY0) // 86400))
    b = struct.pack("<HH", 1, ver) + gid + parent + cre + struct.pack("<HHBBH", int(i.get("avatar_char", 0)), int(i.get("avatar_costume", 0)),
                                                                     int(i.get("flags", 0)) & 0x1F, max(0, min(255, int(i.get("source_mix", 0)))), day)
    return b + bytes(96 - len(b))

def header_flags(meta):
    """header flags: bit 0 house, bit 1 sharing agreed, bit 2 credit by alias. Bits 1 and 2 only from --share-agreed / --credit-alias
    (the review of 2026-11-29: never assumed)"""
    return (1 if meta.get("house") else 0) | (2 if meta.get("share") else 0) | (4 if meta.get("credit") else 0)

def created_time(meta, flags):
    """the header's created time (it is NOT in the hashed body: the body SHA-256 depends only on the recordings and switches). Reproducible
    builds: meta["created"] or SOURCE_DATE_EPOCH when given; else now, rounded down to the day for a file marked "sharing agreed" (flags bit 1,
    GHOST_ECOSYSTEM_PLAN 4.2), so two builds on one day give the same whole file too."""
    if meta.get("created") is not None: return int(meta["created"])
    if os.environ.get("SOURCE_DATE_EPOCH", "").isdigit(): return int(os.environ["SOURCE_DATE_EPOCH"])
    t = int(time.time())
    return t - t % 86400 if flags & 2 else t

def write(path, meta, mm, actions, tables, hist, stat, style=None):
    secs = []
    b = struct.pack("<5f", *BAND["dist"]) + struct.pack("<4f", BAND["h_lo"], BAND["h_hi"], BAND["a_front"], BAND["a_side"])
    b += struct.pack("<HH", BAND["hp_low"], BAND["hp_gap"]) + struct.pack("<ii", *BAND["vg"]) + struct.pack("<f", BAND["air_y"])
    b += bytes(BAND["min_count"]) + bytes(8)
    assert len(b) == 64; secs.append(("BAND", b))
    secs.append(("MOVE", b"".join(struct.pack("<IB3x", a, c) for a, c in sorted(mm.items()) if a >= 0 and c <= HIT)))
    ab = b""
    for c in actions:
        r = struct.pack("<BBH", len(c), chunk_class(c), sum(s[3] for s in c))
        for s in c: r += struct.pack("<HBBBx", *s)
        r += bytes(6 * (MAX_STEPS - len(c)))
        assert len(r) == 100; ab += r
    secs.append(("ACTN", ab))
    choi = b""; nchoi = 0
    for lv in range(4):
        kb = b""
        for key in sorted(tables[lv]):
            c = tables[lv][key]; top = c.most_common(16)
            kb += struct.pack("<QIHH", key, nchoi, len(top), min(65535, sum(c.values())))
            for act, n in top: choi += struct.pack("<HH", act, min(65535, n)); nchoi += 1
        secs.append((f"KEY{lv}", kb))
    secs.append(("CHOI", choi))
    secs.append(("REAC", struct.pack("<32H", *[min(65535, h) for h in hist])))
    secs.append(("LEVL", b"".join(struct.pack("<HBBHBx", int(round(t * 100)), da, dm, mp, pf) for t, da, dm, mp, pf in LEVELS)))
    secs.append(("STAT", struct.pack("<16H", *[max(0, min(65535, v)) for v in stat])))
    if style:
        cl = [float(x) for x in style.get("class_mult", [1] * 8)]; bd = [float(x) for x in style.get("band_mult", [1] * 6)]
        secs.append(("STYL", struct.pack("<HHI", 1, int(style.get("source", 3)), 0) + struct.pack("<8f", *cl) + struct.pack("<6f", *bd)))
    if meta.get("ngram"):   # OPTIONAL section (lower-case tag: older loaders skip it): {u16 prev, u16 next, u16 count, u16 0}
        secs.append(("ngrm", b"".join(struct.pack("<HHHH", p, n, c, 0) for p, n, c in meta["ngram"])))
    if meta.get("format", 1) == 2 and meta.get("idnt"):
        secs.append(("idnt", pack_idnt(meta["idnt"], created_time(meta, header_flags(meta)))))
    order = ["BAND", "MOVE", "ACTN", "KEY0", "KEY1", "KEY2", "KEY3", "CHOI", "REAC", "LEVL", "STAT", "STYL", "ngrm", "idnt"]
    secs = [s for o in order for s in secs if s[0] == o]
    off = 4 + 12 * len(secs); table = struct.pack("<HH", len(secs), 0); body = b""
    for t, d in secs:
        table += struct.pack("<4sII", tagb(t), off + len(body), len(d)); body += d
    body = table + body
    alias = (meta.get("alias") or "anonymous").encode()[:31]
    flags = header_flags(meta)
    h = b"JGHOST\r\n" + struct.pack("<HHIIHHHHBBH", VERSION, HEADER, GAMEPLAY_ID, SCHEMA_ID, MASK_ALL, meta["char"], 0xFFFF, 0xFFFF,
                                    meta.get("level", 4), flags, 0)
    if meta.get("format", 1) == 2: h = h[:8] + struct.pack("<H", 2) + h[10:]
    h += alias.ljust(32, b"\0") + struct.pack("<QIII", created_time(meta, flags), meta.get("matches", 0), meta.get("ticks", 0), len(body))
    h += hashlib.sha256(body).digest() + struct.pack("<I", meta.get("build", 0)) + bytes(40)
    assert len(h) == HEADER
    data = h + body
    if len(data) > 4 << 20: raise SystemExit("ghost over 4 MB")
    with open(path, "wb") as f: f.write(data)
    return data

def parse(path):
    d = open(path, "rb").read()
    assert d[:8] == b"JGHOST\r\n", "magic"
    ver, hs, gid, sid, mask, char, cos, opp, lev, flags, _ = struct.unpack_from("<HHIIHHHHBBH", d, 8)
    alias = d[32:64].split(b"\0")[0].decode()
    created, matches, ticks, bsz = struct.unpack_from("<QIII", d, 64)
    body = d[HEADER:]
    assert hashlib.sha256(body).digest() == d[84:116], "sha"
    n = struct.unpack_from("<H", body, 0)[0]
    secs = {}
    for i in range(n):
        t, o, s = struct.unpack_from("<4sII", body, 4 + 12 * i); secs[t.decode()] = body[o:o + s]
    return dict(version=ver, gameplay=gid, schema=sid, mask=mask, char=char, level=lev, flags=flags, alias=alias, created=created,
                matches=matches, ticks=ticks, build=struct.unpack_from("<I", d, 116)[0], secs=secs, size=len(d))

def actions_of(secs):
    out = []
    a = secs["ACTN"]
    for i in range(len(a) // 100):
        r = a[100 * i:100 * i + 100]; n, c, tt = struct.unpack_from("<BBH", r, 0)
        out.append((c, [struct.unpack_from("<HBBB", r, 4 + 6 * s) for s in range(n)]))
    return out

def dump(a):
    g = parse(a.file)
    print(f"{a.file}: {g['size']} bytes, version {g['version']}, character {g['char']}, alias {g['alias']!r}, level {g['level']}, flags {g['flags']}")
    print(f"gameplay id {g['gameplay']:08x} (this builder {GAMEPLAY_ID:08x}), schema {g['schema']:08x}, recorder build {g['build']:08x}, matches {g['matches']}, ticks {g['ticks']}")
    for t, s in g["secs"].items(): print(f"  {t} {len(s)} bytes")
    acts = actions_of(g["secs"])
    print(f"actions {len(acts)}; keys " + " ".join(f"L{i} {len(g['secs'][f'KEY{i}']) // 16}" for i in range(4)))
    st = struct.unpack("<16H", g["secs"]["STAT"])
    print(f"stat: coverage L0-L3 {st[0:4]} any {st[4]} miss {st[5]} top1 {st[6]} top3 {st[7]} class-top1 {st[8]} unmapped {st[9]} (per mille)")
    for i, (c, steps) in enumerate(acts[:a.top]):
        print(f"  a{i} {CLS_NAME[c]}: " + " ".join(f"{b:04x}/d{d}m{m}x{n}" for b, d, m, n in steps))
    if "STYL" in g["secs"]: print("style profile: " + str(struct.unpack_from("<HHI8f6f", g["secs"]["STYL"])))

# ---------------------------------------------------------------- action mix (the real check)
def mix(a):
    recs = load_recs(a.recs)
    dic = json.load(open(a.dict)) if a.dict else {}
    mm = move_map(dic, recs, a.char, a.movemap)
    tot = Counter(); band = defaultdict(Counter); n_ticks = 0; dmg = 0; starts = 0
    for rec in recs:
        for k in range(4):
            if rec.char(k) != a.char or (a.slots and k not in a.slots): continue
            F = rec.f[k]
            for t, act in act_changes(F):
                c = mm.get(act, U)
                if c == HIT or c == U or c == NEUTRAL: continue
                j = rec.opponent(k, t)
                if j < 0: continue
                me, op = rec.obs(k, t), rec.obs(j, t)
                d = math.hypot(op[1] - me[1], op[3] - me[3])
                b = 0
                while b < 5 and d >= BAND["dist"][b]: b += 1
                tot[c] += 1; band[d3(b)][c] += 1; starts += 1
            n_ticks += sum(F["ok"])
            for j in range(4):   # damage dealt to the other team while this fighter fought (team total)
                pass
    out = dict(ticks=n_ticks, starts=starts, per_min=round(starts / max(1, n_ticks) * 1800, 1),
               mix={CLS_NAME[c]: round(n / max(1, starts), 3) for c, n in sorted(tot.items())},
               bands={["near", "mid", "far"][b]: {CLS_NAME[c]: n for c, n in sorted(v.items())} for b, v in sorted(band.items()) if b != U})
    print(json.dumps(out, indent=1))
    if a.out: json.dump(out, open(a.out, "w"), indent=1)

# ---------------------------------------------------------------- shared test vectors
TEST_MM = {0: NEUTRAL, 10: MOVE, 23: LIGHT, 35: HEAVY, 88: SPECIAL, 50: AIR, 60: GUARD, 70: HIT}
def vectors(a):
    rnd = random.Random(7)
    acts = list(TEST_MM) + [999]
    lines = ["# ghost key vectors (ghost_build.py vectors): me ok,x,y,z,yaw,hp,hpmax,act | opp_now 8 | opp_then 8 | vg | prev | mask | keys L0..L3 hex",
             "# move map: " + " ".join(f"{k}:{v}" for k, v in TEST_MM.items())]
    def ob():
        return [1 if rnd.random() > 0.05 else 0, round(rnd.uniform(-40, 40), 3), round(rnd.choice([0, 0, 0, rnd.uniform(0, 6)]), 3),
                round(rnd.uniform(-40, 40), 3), round(rnd.uniform(0, 359.9), 1), rnd.randint(0, 400000), rnd.choice([400000, 400000, 0]), rnd.choice(acts)]
    def near_edge(me, op):
        if not (me[0] and op[0]): return False
        d = math.hypot(op[1] - me[1], op[3] - me[3])
        if any(abs(d - e) < 0.01 for e in BAND["dist"]): return True
        dy = op[2] - me[2]
        if abs(dy - BAND["h_lo"]) < 0.01 or abs(dy - BAND["h_hi"]) < 0.01: return True
        if abs(me[2] - BAND["air_y"]) < 0.01 or abs(op[2] - BAND["air_y"]) < 0.01: return True
        an = abs(wrap180(math.degrees(math.atan2(op[1] - me[1], op[3] - me[3])) - me[4]))
        return abs(an - 60) < 0.05 or abs(an - 120) < 0.05
    n = 0
    while n < 400:
        me, on, ot = ob(), ob(), ob()
        # close fights more often (all distance bands)
        if rnd.random() < 0.5: on[1] = round(me[1] + rnd.uniform(-8, 8), 3); on[3] = round(me[3] + rnd.uniform(-8, 8), 3)
        if near_edge(me, on): continue
        vg = rnd.choice([-1, 0, 2499, 2501, 7500, 3000]); prev = rnd.choice([-1, 0, 1, 2, 3, 4, 5, 6])
        mask = rnd.choice([MASK_ALL, MASK_ALL, MASK_ALL & ~(1 << fM), MASK_ALL & ~((1 << fP) | (1 << fC))])
        f = features(TEST_MM, tuple(me), tuple(on), tuple(ot), vg, prev, mask)
        ks = [make_key(lv, f) for lv in range(4)]
        lines.append(",".join(str(v) for v in me + on + ot + [vg, prev, mask]) + "," + ",".join(f"{k:016x}" for k in ks))
        n += 1
    open(a.out, "w").write("\n".join(lines) + "\n")
    print(f"{n} vectors -> {a.out}")

def synth(a):
    """a synthetic recording (two CPU fighters of character 39 who walk, attack, guard and get hit) and a ghost built from it, for the host test"""
    rnd = random.Random(11)
    d = os.path.dirname(os.path.abspath(a.out)) or "."
    rp = os.path.join(d, "synth_rec.csv")
    cols = "tick,buttons,lx,ly,rx,ry,connected,timer,vg0,vg1," + ",".join(f"f{k}_{n}" for k in range(4) for n in ["ok", "x", "y", "z", "yaw", "hp", "hpmax", "hprec", "st", "stmax", "act", "mot"])
    st = [dict(x=-5.0 + 10 * k, y=0.0, z=0.0, hp=400000, act=0, left=0) for k in range(4)]
    lines = ["# jsp ghost recording, format 1", "# build 27d34cbc", "# stage 2", "# time_limit 300", "# local_slot 0",
             "# slots char/ctl/team: 39/2/0 17/2/0 39/2/1 6/2/1", cols]
    for t in range(6000):
        row = [t, 0, 128, 128, 128, 128, 1, 300 - t // 30, min(7500, t), min(7500, 2 * t)]
        for k in range(4):
            s = st[k]
            if s["left"] <= 0:
                s["act"] = rnd.choice([0, 10, 23, 35, 88, 60, 50]); s["left"] = rnd.randint(4, 30)
                if rnd.random() < 0.08: s["act"] = 70; s["hp"] = max(0, s["hp"] - 6000)
            s["left"] -= 1
            if s["act"] == 10: s["x"] += rnd.uniform(-0.3, 0.3); s["z"] += rnd.uniform(-0.3, 0.3)
            s["y"] = 2.0 if s["act"] == 50 else 0.0
            row += [1, f"{s['x']:.3f}", f"{s['y']:.3f}", f"{s['z']:.3f}", "90.0", s["hp"], 400000, s["hp"], 100000, 100000, s["act"], 0]
        lines.append(",".join(str(v) for v in row))
    open(rp, "w").write("\n".join(lines) + "\n")
    dp = os.path.join(d, "synth_dict.json")
    json.dump(dict(classes={str(k): v for k, v in TEST_MM.items()}, press={"23": {"0": [[[[SQ, 0, 0, 3]], 9]]}, "35": {"0": [[[[TRI, 0, 0, 3]], 5]]},
                                                                           "88": {"0": [[[[R1, 0, 0, 3], [R1 | CIR, 0, 0, 3]], 4]]}, "50": {"0": [[[[X, 0, 0, 3]], 4]]}},
                   stick_up_offset=0.0, stick_right_sign=1), open(dp, "w"))
    build(argparse.Namespace(recs=[rp], dict=dp, char=39, alias="synth test", house=True, level=4, movemap=None, source="cpu", slots=None,
                             eval=True, report=None, style=a.style, out=a.out))

def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    sp = ap.add_subparsers(dest="cmd", required=True)
    b = sp.add_parser("build"); b.add_argument("--char", type=int, required=True); b.add_argument("--alias", default="anonymous")
    b.add_argument("--house", action="store_true"); b.add_argument("--out", required=True); b.add_argument("--dict")
    b.add_argument("--source", choices=["auto", "cpu", "pad"], default="auto"); b.add_argument("--slots", type=int, nargs="*")
    b.add_argument("--movemap"); b.add_argument("--level", type=int, default=4); b.add_argument("--no-eval", dest="eval", action="store_false")
    b.add_argument("--report"); b.add_argument("--style", help="JSON {source, class_mult[8], band_mult[6]}: the optional STYL block")
    b.add_argument("--no-strings", dest="strings", action="store_false", help="P1 chunks: no attack strings joined")
    b.add_argument("--player", help="format 2: only the fighters tagged with this player tag (# player lines), any slot")
    b.add_argument("--walk-piece", type=int, default=30, help="ticks per walk piece of the neutral action (P1: 30)")
    b.add_argument("--share-agreed", dest="share", action="store_true", help="header flag: the player agreed to share this ghost (default off)")
    b.add_argument("--credit-alias", dest="credit", action="store_true", help="header flag: credit the player by alias (default off)")
    b.add_argument("--no-ngram", dest="ngram", action="store_false", help="no ngrm section (the sequence layer: what follows a chunk after a hit)")
    b.add_argument("--format", type=int, choices=[1, 2], default=1, help="2: write the optional idnt identity section (old loaders skip it)")
    b.add_argument("--ghost-id", help="idnt: 32 hex digits, the stable ghost id (default: random)"); b.add_argument("--ghost-version", type=int, default=1)
    b.add_argument("--parent", help="idnt: 64 hex digits, the parent version's body SHA-256 (version 2+)")
    b.add_argument("--creator", help="idnt: 16 hex digits, the creator key id (ghostnet crypto.key_id)"); b.add_argument("--avatar-char", type=int)
    b.add_argument("--avatar-costume", type=int, default=0)
    b.add_argument("--in-game", dest="in_game", action="store_true", help="idnt: flag 'built in game' (2) instead of 'owner tool' (4); the C++ builder's default (jsp_ghost_build.cpp)")
    b.add_argument("--created", type=int, help="the header's created time (Unix s) for a reproducible whole file; default SOURCE_DATE_EPOCH, else today")
    b.add_argument("recs", nargs="+")
    d = sp.add_parser("dict"); d.add_argument("--out", required=True); d.add_argument("recs", nargs="+")
    u = sp.add_parser("dump"); u.add_argument("file"); u.add_argument("--top", type=int, default=25)
    m = sp.add_parser("mix"); m.add_argument("--char", type=int, required=True); m.add_argument("--slots", type=int, nargs="*"); m.add_argument("--dict")
    m.add_argument("--movemap"); m.add_argument("--out"); m.add_argument("recs", nargs="+")
    v = sp.add_parser("vectors"); v.add_argument("out")
    y = sp.add_parser("synth"); y.add_argument("out"); y.add_argument("--style")
    a = ap.parse_args(argv)
    if a.cmd == "build":
        if not 1 <= a.level <= 4: raise SystemExit("--level 1-4")
        build(a)
    elif a.cmd == "dict":
        dic = build_dict(load_recs(a.recs)); json.dump(dic, open(a.out, "w"), indent=1)
        print(f"dictionary: {len(dic['classes'])} actions classed, {len(dic['press'])} pressable; stick {dic['stick']} -> up {dic['stick_up_offset']}, right sign {dic['stick_right_sign']}")
    elif a.cmd == "dump": dump(a)
    elif a.cmd == "mix": mix(a)
    elif a.cmd == "vectors": vectors(a)
    elif a.cmd == "synth": synth(a)

if __name__ == "__main__":
    main()
