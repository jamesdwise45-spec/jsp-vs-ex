#!/usr/bin/env python3
"""ghost_stats.py -- ghost creative control, lane 1: the per-match counters of jsp_ghost_stats.h (jgs::MatchStats), from recordings.
Stdlib only (Python 3.11+). The C++ header is the reference; this file does exactly the same, so the two can be compared
(installer/tools/ghost_stats_vectors.csv, and the lines of the same recording).

  ghost_stats.py lines [--movemap M.csv [--movemap-char C]] [--ghost G.jghost] [--out ghost_stats.txt] REC.csv|DIR ...
      one ghost_stats.txt line per recording (the player = the recorded local slot; "# player" tags are never read;
      "# side opponent" files are refused)
  ghost_stats.py vectors OUT.csv      the shared tick-feed vectors (seeded synthetic streams and their counts)
  ghost_stats.py check VECTORS.csv    recount the vectors' streams and compare
"""
import argparse, math, os, random, struct, sys

U, NEUTRAL, MOVE, LIGHT, HEAVY, SPECIAL, AIR, GUARD, HIT = 15, 0, 1, 2, 3, 4, 5, 6, 7
K_QUIET, K_BACK, K_GUARD, K_CONT, K_HITGAP, K_PUNTRY, K_PUNLAND, K_PUNRANGE = 20, 8, 20, 10, 2, 20, 30, 2
K_DOWN, K_WAKECHOICE, K_WAKEHIT, K_SAMPLE = 45, 20, 90, 6
SQ, TRI, CIR, X, R1, R2, L1, L2 = 0x8000, 0x1000, 0x2000, 0x4000, 0x0800, 0x0200, 0x0400, 0x0100
FIGHT_BUTTONS = 0xFF00 | 0x0002 | 0x0004
SUPPORT = L1
WAKE_GUARD, WAKE_ATTACK, WAKE_JUMP, WAKE_MOVE, WAKE_WAIT = range(5)
WIN, LOSS, DRAW = 1, 2, 0
MAX_LINES = 1000

def f32(x):
    return struct.unpack("<f", struct.pack("<f", x))[0]

def band_of(d): return 0 if d <= 1 else 1 if d <= 3 else 2
def attacking(c): return c in (LIGHT, HEAVY, SPECIAL)

COUNTERS = ["guard_close", "guard_mid", "guard_far", "punished", "cont", "far_special", "air", "repeat", "pun_given", "attack"]
SCALARS = ["dmg_taken", "dmg_dealt", "openings", "ticks_close", "ticks_mid", "ticks_far", "toward", "away", "open_close", "open_mid", "open_far",
           "runs", "longest", "hp_max", "wake", "wake_guard", "wake_attack", "wake_jump", "wake_move", "wake_wait", "wake_hit", "support",
           "input_ticks", "still", "ticks", "edge_ok", "edge_dmg", "open_dmg", "edge_runs", "open_runs", "edge_ticks", "open_ticks"]

class MatchStats:
    """jgs::MatchStats, line by line"""
    def __init__(self):
        self.c = {k: [0, 0] for k in COUNTERS}
        self.u = {k: 0 for k in SCALARS}
        self.spot = [[0] * 16 for _ in range(3)]; self.rspot = [[0] * 16 for _ in range(3)]
        self.ring = [(-1, U)] * 16; self.at = 0; self.nring = 0
        self.prev = False; self.finished = False
        self.prev_pc = U; self.prev_gc = U; self.prev_pact = -1; self.prev_gact = -1; self.prev_btn = -1
        self.last_php = 0; self.last_ghp = 0; self.ppx = self.ppz = self.pgx = self.pgz = 0.0
        self.quiet_p = 0; self.quiet_g = 0; self.in_p = False; self.in_g = False; self.run_band = -1; self.run_doing = U
        self.gw_open = False; self.gw_until = 0; self.gw_band = 0
        self.cont_open = False; self.cont_until = 0; self.last_gdrop = -1000
        self.gatt = False; self.gatt_hit_me = False; self.gatt_was_hit = False
        self.pg_open = False; self.pg_tried = False; self.pg_try_until = 0; self.pg_until = 0
        self.last_att_cls = -1; self.last_att_band = -9; self.run_len = 0; self.att_open = False
        self.hit_len = 0; self.wake_open = False; self.wh_open = False; self.wake_until = 0; self.wh_until = 0
        self.pos = []; self.mine = []; self.run_pos = []

    def tick(self, fd, pc, gc, php, phpmax, ghp, ghpmax, px, pz, gx, gz, pact=-1, gact=-1, btn=-1):
        c, u = self.c, self.u
        T = u["ticks"]; u["ticks"] += 1
        b = -1 if fd > 5 else band_of(fd)
        pc &= 15; gc &= 15
        if phpmax > 0 and phpmax > u["hp_max"]: u["hp_max"] = phpmax
        if b >= 0: u[("ticks_close", "ticks_mid", "ticks_far")[b]] += 1
        if pc != U:
            c["air"][1] += 1
            if pc == AIR: c["air"][0] += 1
        self.ring[self.at] = (b, pc); self.at = (self.at + 1) % 16
        if self.nring < 16: self.nring += 1
        if T % K_SAMPLE == 0: self.pos += [px, pz, gx, gz]; self.mine += [px, pz]
        if self.gw_open and T > self.gw_until: self.gw_open = False
        if self.cont_open and T > self.cont_until: self.cont_open = False
        if self.pg_open and T > self.pg_until: self.pg_open = False
        if self.wake_open and T > self.wake_until: u["wake_wait"] += 1; self.wake_open = False
        if self.wh_open and T > self.wh_until: self.wh_open = False
        # the opponent
        g_new = self.prev and ((gact != self.prev_gact or gc != self.prev_gc) if (gact >= 0 and self.prev_gact >= 0) else gc != self.prev_gc)
        if g_new and attacking(gc) and b >= 0:
            c[("guard_close", "guard_mid", "guard_far")[b]][1] += 1; self.gw_open = True; self.gw_until = T + K_GUARD; self.gw_band = b
        if attacking(gc):
            if not self.gatt: self.gatt = True; self.gatt_hit_me = False; self.gatt_was_hit = False
        elif self.gatt:
            if gc != HIT and gc != U and not self.gatt_hit_me and not self.gatt_was_hit and fd <= K_PUNRANGE:
                c["pun_given"][1] += 1; self.pg_open = True; self.pg_tried = False; self.pg_try_until = T + K_PUNTRY; self.pg_until = T + K_PUNLAND
            self.gatt = False
        # getting up
        if pc == HIT: self.hit_len += 1
        else:
            if self.hit_len >= K_DOWN and pc != U:
                u["wake"] += 1; self.wake_open = True; self.wake_until = T + K_WAKECHOICE; self.wh_open = True; self.wh_until = T + K_WAKEHIT
            self.hit_len = 0
        # the player's starts
        p_new = self.prev and ((pact != self.prev_pact or pc != self.prev_pc) if (pact >= 0 and self.prev_pact >= 0) else pc != self.prev_pc)
        if p_new and pc not in (U, NEUTRAL, HIT):
            c["attack"][1] += 1
            if self.wake_open:
                k = "wake_guard" if pc == GUARD else "wake_attack" if attacking(pc) else "wake_jump" if pc == AIR else "wake_move"
                u[k] += 1; self.wake_open = False
            if attacking(pc):
                c["attack"][0] += 1; c["punished"][1] += 1; self.att_open = True
                if b == 2:
                    c["far_special"][1] += 1
                    if pc == SPECIAL: c["far_special"][0] += 1
                c["repeat"][1] += 1
                if pc == self.last_att_cls and b == self.last_att_band: c["repeat"][0] += 1; self.run_len += 1
                else: self.run_len = 1
                if self.run_len > u["longest"]: u["longest"] = self.run_len
                self.last_att_cls = pc; self.last_att_band = b
                if self.cont_open: c["cont"][0] += 1; self.cont_open = False
                if self.pg_open and T <= self.pg_try_until: self.pg_tried = True
        if self.gw_open and pc == GUARD:
            c[("guard_close", "guard_mid", "guard_far")[self.gw_band]][0] += 1; self.gw_open = False
        # hit runs on the player
        if self.prev and php < self.last_php:
            dmg = self.last_php - php
            if self.quiet_p >= K_QUIET or not self.in_p:
                s = self.ring[(self.at + 16 - 1 - K_BACK) % 16] if self.nring > K_BACK else self.ring[(self.at + 16 - self.nring) % 16]
                self.run_band, self.run_doing = s; self.in_p = True; u["runs"] += 1
                if attacking(s[1]) and self.att_open: c["punished"][0] += 1; self.att_open = False
                if self.run_band >= 0: self.rspot[self.run_band][self.run_doing & 15] += 1
                self.run_pos.append([px, pz, 0])
            if self.run_band >= 0: self.spot[self.run_band][self.run_doing & 15] += dmg
            u["dmg_taken"] += dmg
            if self.run_pos: self.run_pos[-1][2] += dmg
            self.quiet_p = 0
            if self.gatt: self.gatt_hit_me = True
            if self.wh_open: u["wake_hit"] += 1; self.wh_open = False
        elif self.in_p:
            self.quiet_p += 1
            if self.quiet_p >= K_QUIET: self.in_p = False
        if self.prev and php > self.last_php: self.in_p = False
        # hit runs on the opponent
        if self.prev and ghp < self.last_ghp:
            u["dmg_dealt"] += self.last_ghp - ghp
            if self.quiet_g >= K_QUIET or not self.in_g:
                u["openings"] += 1
                if b >= 0: u[("open_close", "open_mid", "open_far")[b]] += 1
                self.in_g = True
            self.quiet_g = 0
            if T - self.last_gdrop > K_HITGAP: c["cont"][1] += 1; self.cont_open = True; self.cont_until = T + K_CONT
            self.last_gdrop = T
            if self.pg_open and self.pg_tried: c["pun_given"][0] += 1; self.pg_open = False
            if self.gatt: self.gatt_was_hit = True
        elif self.in_g:
            self.quiet_g += 1
            if self.quiet_g >= K_QUIET: self.in_g = False
        if self.prev and ghp > self.last_ghp: self.in_g = False
        # movement
        if self.prev and pc != HIT:
            vx, vz = px - self.ppx, pz - self.ppz; v2 = vx * vx + vz * vz
            if 0.0025 < v2 < 25.0:
                ux, uz = self.pgx - self.ppx, self.pgz - self.ppz; l = math.sqrt(ux * ux + uz * uz)
                if l > 1e-3:
                    m = (vx * ux + vz * uz) / l; v = math.sqrt(v2)
                    if m > 0.5 * v: u["toward"] += 1
                    elif m < -0.5 * v: u["away"] += 1
            elif v2 <= 0.0025 and pc == NEUTRAL: u["still"] += 1
        if btn >= 0:
            u["input_ticks"] += 1
            if self.prev_btn >= 0 and (btn & SUPPORT) and not (self.prev_btn & SUPPORT): u["support"] += 1
        self.prev = True; self.prev_pc = pc; self.prev_gc = gc; self.prev_pact = pact; self.prev_gact = gact; self.prev_btn = btn
        self.last_php = php; self.last_ghp = ghp; self.ppx, self.ppz, self.pgx, self.pgz = px, pz, gx, gz

    def finish(self):
        if self.finished: return
        self.finished = True; u = self.u
        if self.wake_open: u["wake_wait"] += 1; self.wake_open = False
        n = len(self.pos) // 2
        if n < 100: return
        xs = sorted(self.pos[0::2]); zs = sorted(self.pos[1::2])
        p = lambda v, q: v[(len(v) - 1) * q // 100]
        x0, x1, z0, z1 = p(xs, 2), p(xs, 98), p(zs, 2), p(zs, 98)
        wx, wz = x1 - x0, z1 - z0
        if not (wx >= 5.0) or not (wz >= 5.0): return
        ix0, ix1, iz0, iz1 = x0 + 0.15 * wx, x1 - 0.15 * wx, z0 + 0.15 * wz, z1 - 0.15 * wz
        edge = lambda x, z: x < ix0 or x > ix1 or z < iz0 or z > iz1
        u["edge_ok"] = 1
        for i in range(0, len(self.mine) - 1, 2):
            if edge(self.mine[i], self.mine[i + 1]): u["edge_ticks"] += K_SAMPLE
            else: u["open_ticks"] += K_SAMPLE
        for x, z, d in self.run_pos:
            if edge(x, z): u["edge_dmg"] += d; u["edge_runs"] += 1
            else: u["open_dmg"] += d; u["open_runs"] += 1

    def tokens(self):
        """the key=value part of a ghost_stats.txt line (jgs::save_line after src=)"""
        out = [f"{k}={self.c[k][0]}/{self.c[k][1]}" for k in COUNTERS]
        out += [f"{k}={self.u[k]}" for k in SCALARS if self.u[k]]
        for b in range(3):
            for c in range(16):
                if self.spot[b][c]: out.append(f"spot_{b}_{c}={self.spot[b][c]}")
                if self.rspot[b][c]: out.append(f"rspot_{b}_{c}={self.rspot[b][c]}")
        return out

def score_of(result, dealt, taken, hp_max):
    r = 1.0 if result == WIN else 0.0 if result == LOSS else 0.5
    d = 0.5 * (dealt - taken) / hp_max if hp_max else 0.0
    return math.floor((r + d) * 1000.0 + 0.5) / 1000.0

def score_text(s):
    m = math.floor(s * 1000.0 + 0.5)
    return f"{'-' if m < 0 else ''}{abs(m) // 1000}.{abs(m) % 1000:03d}"

# ---------------------------------------------------------------- recordings (jgs::parse_recording)
COLS1 = 10 + 4 * 12; COLS2 = COLS1 + 4; COLS3 = COLS2 + 1 + 4

def c_strtol(s):
    """C strtol/strtoul base 10 on a field: leading spaces, sign, digits; anything else stops (0 if none)"""
    i, n = 0, len(s)
    while i < n and s[i] in " \t": i += 1
    neg = False
    if i < n and s[i] in "+-": neg = s[i] == "-"; i += 1
    j = i
    while j < n and s[j].isdigit(): j += 1
    v = int(s[i:j]) if j > i else 0
    return -v if neg else v

def c_strtof(s):
    s = s.strip()
    best = 0.0
    for k in range(len(s), 0, -1):
        try:
            best = float(s[:k]); break
        except ValueError: continue
    return f32(best)

def to_s32(v): v &= 0xFFFFFFFF; return v - (1 << 32) if v >= 1 << 31 else v

class Fighter:
    __slots__ = ("ok", "x", "y", "z", "yaw", "hp", "hpmax", "act", "aw")

def parse_row(line):
    if not line or not line[0].isdigit(): return None
    c = line.split(",")
    if len(c) not in (COLS1, COLS2, COLS3): return None
    s = lambda i: to_s32(c_strtol(c[i]))
    pad = c_strtol(c[1]) & 0xFFFF
    fs = []
    for k in range(4):
        b = 10 + k * 12; f = Fighter()
        f.ok = (c_strtol(c[b]) & 0xFFFFFFFF) != 0
        f.x, f.y, f.z, f.yaw = c_strtof(c[b + 1]), c_strtof(c[b + 2]), c_strtof(c[b + 3]), c_strtof(c[b + 4])
        f.hp, f.hpmax, f.act = s(b + 5), s(b + 6), s(b + 10)
        f.aw = c_strtol(c[COLS1 + k]) if len(c) >= COLS2 else -1
        if f.ok:
            vals = (f.x, f.y, f.z, f.yaw)
            if any(v != v or v > 1e5 or v < -1e5 for v in vals) or f.hp < 0 or f.hpmax <= 0 or f.hp > f.hpmax: f.ok = False
        fs.append(f)
    return pad, fs

class Recording:
    def __init__(self): self.format = 0; self.local = 0; self.day = 0; self.chars = [-1] * 4; self.ctl = [-1] * 4; self.team = [-1] * 4; self.rows = []; self.bad = 0
    def team_of(self, k): return self.team[k] if self.team[k] >= 0 else (0 if k < 2 else 1)

def inum(s, lo, hi):
    if not s or len(s) > 9: return None
    t = s[1:] if s[0] == "-" else s
    if not t or not t.isdigit(): return None
    v = int(s)
    return v if lo <= v <= hi else None

def parse_recording(data):
    """-> (Recording, None) or (None, why); the same rules as jgs::parse_recording"""
    if not data: return None, "empty"
    if len(data) > 64 << 20: return None, "file too large"
    r = Recording(); cols = side_opp = head = False
    for raw in data.split(b"\n"):
        if len(raw) > 4096:
            if cols: r.bad += 1
            continue
        ln = raw.decode("latin-1").rstrip("\r")
        if not ln: continue
        if "\0" in ln:
            if cols: r.bad += 1
            continue
        if ln[0] == "#":
            if cols: continue
            if ln.startswith("# jsp ghost recording, format "):
                v = inum(ln[30:], 1, 99)
                if v is None: return None, "format line"
                r.format = v; head = True
            elif ln.startswith("# date "):
                s = ln[7:15]
                if s.isdigit() and len(s) == 8 and 20000101 <= int(s) <= 99991231: r.day = int(s)
            elif ln.startswith("# local_slot "):
                v = inum(ln[13:], 0, 3)
                if v is None: return None, "local slot"
                r.local = v
            elif ln.startswith("# slots char/ctl/team:"):
                k = 0
                for t in ln[22:].split(" "):
                    if k >= 4: break
                    if not t: continue
                    a = t.split("/")
                    if len(a) < 3: return None, "slots line"
                    v = [inum(a[0], -1, 999), inum(a[1], -1, 9), inum("/".join(a[2:]), -1, 9)]
                    if None in v: return None, "slots line"
                    r.chars[k], r.ctl[k], r.team[k] = v; k += 1
            elif ln == "# side opponent": side_opp = True
            continue
        if ln.startswith("tick,"):
            if cols: r.bad += 1
            cols = True; continue
        if not cols: continue
        if len(r.rows) >= 216000: return None, "too long"
        row = parse_row(ln)
        if row is None: r.bad += 1; continue
        r.rows.append(row)
    if not head or not cols: return None, "not a ghost recording"
    if side_opp: return None, "the other player's side"
    if r.chars[r.local] < 0: return None, "no local fighter"
    if len(r.rows) < 60: return None, "too short"
    last = 0
    for t in range(1, len(r.rows)):
        for k in range(4):
            a, b = r.rows[t][1][k], r.rows[t - 1][1][k]
            if a.x != b.x or a.z != b.z or a.act != b.act or a.hp != b.hp: last = t; break
    if last + 30 < len(r.rows): r.rows = r.rows[:last + 30]
    return r, None

AW = [(4, SQ), (13, SQ), (5, TRI), (15, TRI), (6, CIR), (17, CIR), (7, X), (8, R1), (9, R2), (10, L2), (12, L1),
      (14, R1 | SQ), (16, R1 | TRI), (19, R1 | CIR), (22, R1 | X), (23, 0x0002), (11, 0x0004), (24, 0x0004)]
def aw_buttons(w):
    b = 0
    for bit, m in AW:
        if w >> bit & 1: b |= m
    if w >> 18 & 1: b |= CIR
    return b & FIGHT_BUTTONS

class InputClass:
    def __init__(self): self.cls = NEUTRAL; self.left = 0; self.seq = 0; self.prev = -1
    def step(self, buttons, hit):
        nb = (buttons & ~self.prev) if self.prev >= 0 else 0
        self.prev = buttons
        if hit:
            if self.cls != HIT: self.seq += 1
            self.cls = HIT; self.left = 20
        elif nb & (SQ | TRI | CIR):
            self.cls = SPECIAL if buttons & (R1 | L1 | L2) else LIGHT if nb & SQ else HEAVY if nb & TRI else SPECIAL
            self.left = 15; self.seq += 1
        elif nb & X: self.cls = AIR; self.left = 20; self.seq += 1
        elif nb & (R2 | L2): self.cls = MOVE; self.left = 10; self.seq += 1
        elif buttons & R1:
            if self.cls != GUARD: self.seq += 1
            self.cls = GUARD; self.left = 0
        elif self.left > 0: self.left -= 1
        else:
            if self.cls != NEUTRAL: self.seq += 1
            self.cls = NEUTRAL
        return self.cls, self.seq

def dist_band(d):
    e = (2.5, 5.0, 9.0, 15.0, 25.0); k = 0
    while k < 5 and d >= e[k]: k += 1
    return k

class ClassMap:
    def __init__(self): self.by_char = {}; self.any = {}
    def get(self, ch, act):
        t = self.by_char.get(ch)
        if t is not None and act in t: return t[act]
        return self.any.get(act, U)

def load_movemap(path, ch, m):
    t = m.any if ch < 0 else m.by_char.setdefault(ch, {})
    for n, ln in enumerate(open(path, encoding="utf-8"), 1):
        ln = ln.strip()
        if not ln or ln.startswith("#"): continue
        a, _, c = ln.partition(",")
        a, c = inum(a.strip(), 0, 99999999), inum(c.strip(), 0, HIT)
        if a is None or c is None: raise ValueError(f"{path}: movemap line {n}")
        t[a] = c

def load_ghost_moves(path, m):
    """the MOVE section of a .jghost (the ghost's character); the C++ loader validates the whole file, this reads only the table"""
    d = open(path, "rb").read()
    if len(d) < 164 or d[:8] != b"JGHOST\r\n": raise ValueError(f"{path}: not a ghost file")
    ch = struct.unpack_from("<H", d, 22)[0]; body = d[160:]
    cnt = struct.unpack_from("<H", body, 0)[0]
    t = m.by_char.setdefault(ch, {})
    for i in range(cnt):
        tag, off, sz = struct.unpack_from("<4sII", body, 4 + 12 * i)
        if tag == b"MOVE":
            for j in range(sz // 8):
                a, c = struct.unpack_from("<IB", body, off + 8 * j)
                if c <= HIT: t[a] = c

def recording_ticks(r, m):
    """-> (ticks, my char, opp char): the same as jgs::recording_ticks"""
    k = r.local; near = [0] * 4
    for pad, fs in r.rows:
        me = fs[k]
        if not me.ok: continue
        best, bd = -1, 1e300
        for j in range(4):
            o = fs[j]
            if r.team_of(j) == r.team_of(k) or not o.ok or o.hp <= 0: continue
            dx, dz = o.x - me.x, o.z - me.z; d2 = dx * dx + dz * dz
            if d2 < bd: bd, best = d2, j
        if best >= 0: near[best] += 1
    o, on = -1, 0
    for j in range(4):
        if near[j] > on: on, o = near[j], j
    out = []
    if o < 0: return out, r.chars[k], -1
    ip, io = InputClass(), InputClass(); php = ohp = -1
    for pad, fs in r.rows:
        me, op = fs[k], fs[o]
        pb = aw_buttons(me.aw) if me.aw >= 0 else (pad & FIGHT_BUTTONS)
        ob = aw_buttons(op.aw) if op.aw >= 0 else -1
        if not me.ok or not op.ok: continue
        p_hit = php >= 0 and me.hp < php; o_hit = ohp >= 0 and op.hp < ohp
        php, ohp = me.hp, op.hp
        dx, dz = op.x - me.x, op.z - me.z
        fd = dist_band(math.sqrt(dx * dx + dz * dz))
        pcm = m.get(r.chars[k], me.act) if me.act >= 0 else U
        pci, pa = ip.step(pb, p_hit)
        pc, pact = (pcm, me.act) if pcm != U else (pci, pa)
        ocm = m.get(r.chars[o], op.act) if op.act >= 0 else U
        oci, oa = (io.step(ob, o_hit) if ob >= 0 else (U, -1))
        gc, gact = (ocm, op.act) if ocm != U else (oci, oa if ob >= 0 else -1)
        out.append((fd, pc, gc, me.hp, me.hpmax, op.hp, op.hpmax, me.x, me.z, op.x, op.z, pact, gact, pb))
    return out, r.chars[k], r.chars[o]

def recording_result(r):
    for pad, fs in reversed(r.rows):
        if not any(f.ok for f in fs): continue
        mine = theirs = 0.0; nm = nt = 0
        for j in range(4):
            f = fs[j]
            if not f.ok or r.chars[j] < 0: continue
            s = f.hp / f.hpmax
            if r.team_of(j) == r.team_of(r.local): mine += s; nm += 1
            else: theirs += s; nt += 1
        if not nm or not nt: return DRAW
        mine /= nm; theirs /= nt
        if theirs <= 0 and mine > 0: return WIN
        if mine <= 0 and theirs > 0: return LOSS
        return WIN if mine > theirs + 0.05 else LOSS if theirs > mine + 0.05 else DRAW
    return DRAW

def line_from_recording(r, m):
    ticks, mc, oc = recording_ticks(r, m)
    if not ticks: return None
    s = MatchStats()
    for t in ticks: s.tick(*t)
    s.finish()
    res = recording_result(r)
    sc = score_of(res, s.u["dmg_dealt"], s.u["dmg_taken"], s.u["hp_max"])
    return "\t".join([str(r.day), str(mc), str(oc), "0", str(res), score_text(sc), "src=rec"] + s.tokens())

# ---------------------------------------------------------------- shared vectors
def synth_stream(seed, n):
    """a seeded synthetic 1 vs 1 tick feed: walks, attack exchanges, guards, hits, long knockdowns, refills, unknown bands"""
    rnd = random.Random(seed)
    px, pz, gx, gz = 0.0, 0.0, 6.0, 0.0
    php, ghp, hpmax = 400000, 400000, 400000
    pc = gc = NEUTRAL; pl = gl = 0; pact = gact = 1; btn = 0
    out = []
    for t in range(n):
        if pl <= 0:
            pc = rnd.choice([NEUTRAL, MOVE, LIGHT, LIGHT, HEAVY, SPECIAL, AIR, GUARD, GUARD]); pl = rnd.randint(3, 25); pact += 1
            if rnd.random() < 0.03: pc = HIT; pl = rnd.randint(46, 70)
        if gl <= 0:
            gc = rnd.choice([NEUTRAL, MOVE, LIGHT, HEAVY, SPECIAL, GUARD]); gl = rnd.randint(3, 25); gact += 1
        pl -= 1; gl -= 1
        if pc == MOVE: px += rnd.uniform(-0.9, 0.9); pz += rnd.uniform(-0.9, 0.9)
        if gc == MOVE: gx += rnd.uniform(-0.9, 0.9); gz += rnd.uniform(-0.9, 0.9)
        px, pz, gx, gz = (max(-20.0, min(20.0, v)) for v in (px, pz, gx, gz))
        if attacking(gc) and rnd.random() < 0.08 and pc != GUARD: php = max(0, php - rnd.randint(1000, 9000))
        if attacking(pc) and rnd.random() < 0.10: ghp = max(0, ghp - rnd.randint(1000, 9000))
        if rnd.random() < 0.002: php = hpmax
        btn = rnd.choice([0, 0, 0, 0, L1, SQ, R1]) if rnd.random() < 0.3 else 0
        d = math.hypot(gx - px, gz - pz)
        fd = U if rnd.random() < 0.01 else dist_band(d)
        if rnd.random() < 0.3: pa = pact
        else: pa = -1
        out.append((fd, pc, gc, php, hpmax, ghp, hpmax, f32(round(px, 3)), f32(round(pz, 3)), f32(round(gx, 3)), f32(round(gz, 3)), pa, gact, btn))
    return out

def write_vectors(path):
    lines = ["# ghost_stats_vectors.csv: tick feeds (T) and their counts (E), made by ghost_stats.py vectors; jsp_ghost_stats.h must count the same",
             "# T,stream,fd,pc,gc,php,phpmax,ghp,ghpmax,px,pz,gx,gz,pact,gact,buttons"]
    for sid, (seed, n) in enumerate([(1, 300), (2, 1200), (3, 2400)]):
        s = MatchStats()
        for t in synth_stream(seed, n):
            s.tick(*t)
            fd, pc, gc, a, b, c, d, px, pz, gx, gz, pa, ga, bt = t
            lines.append(f"T,{sid},{fd},{pc},{gc},{a},{b},{c},{d},{px:.3f},{pz:.3f},{gx:.3f},{gz:.3f},{pa},{ga},{bt}")
        s.finish()
        lines.append(f"E,{sid}," + " ".join(s.tokens()))
    open(path, "w", newline="\n").write("\n".join(lines) + "\n")
    return len(lines)

def check_vectors(path):
    streams, expect = {}, {}
    for ln in open(path):
        ln = ln.rstrip("\r\n")
        if not ln or ln.startswith("#"): continue
        p = ln.split(",")
        if p[0] == "T":
            v = p[2:]
            t = (int(v[0]), int(v[1]), int(v[2]), int(v[3]), int(v[4]), int(v[5]), int(v[6]), f32(float(v[7])), f32(float(v[8])), f32(float(v[9])), f32(float(v[10])),
                 int(v[11]), int(v[12]), int(v[13]))
            streams.setdefault(p[1], []).append(t)
        elif p[0] == "E": expect[p[1]] = ",".join(p[2:])
    bad = 0
    for sid, ts in streams.items():
        s = MatchStats()
        for t in ts: s.tick(*t)
        s.finish()
        got = " ".join(s.tokens())
        if got != expect.get(sid): print(f"stream {sid}: differs\n  got  {got}\n  want {expect.get(sid)}"); bad += 1
    return len(streams), bad

def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    sp = ap.add_subparsers(dest="cmd", required=True)
    l = sp.add_parser("lines"); l.add_argument("--movemap"); l.add_argument("--movemap-char", type=int, default=-1); l.add_argument("--ghost", action="append", default=[])
    l.add_argument("--out"); l.add_argument("recs", nargs="+")
    v = sp.add_parser("vectors"); v.add_argument("out")
    c = sp.add_parser("check"); c.add_argument("vectors")
    a = ap.parse_args(argv)
    if a.cmd == "vectors": print(f"wrote {write_vectors(a.out)} lines"); return 0
    if a.cmd == "check":
        n, bad = check_vectors(a.vectors); print(f"{n} streams, {bad} differ"); return 1 if bad else 0
    m = ClassMap()
    if a.movemap: load_movemap(a.movemap, a.movemap_char, m)
    for g in a.ghost: load_ghost_moves(g, m)
    files = []
    for p in a.recs:
        if os.path.isdir(p): files += [os.path.join(p, n) for n in sorted(os.listdir(p)) if n.endswith(".csv") and not n.startswith("ghost_trace")]
        else: files.append(p)
    out = ["# jgstats 1"]
    for p in files:
        r, why = parse_recording(open(p, "rb").read())
        if r is None: print(f"skip {os.path.basename(p)}: {why}", file=sys.stderr); continue
        ln = line_from_recording(r, m)
        if ln is None: print(f"skip {os.path.basename(p)}: no opponent", file=sys.stderr); continue
        out.append(ln)
    text = "\n".join(out[:1] + out[1:][-MAX_LINES:]) + "\n"
    if a.out: open(a.out, "w", newline="\n").write(text)
    else: sys.stdout.write(text)
    return 0

if __name__ == "__main__":
    sys.exit(main())
