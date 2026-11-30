#!/usr/bin/env python3
"""Host test of installer/tools/ghost_stats.py (ghost creative control lane 1, the Python twin of jsp_ghost_stats.h): the shared vectors
are what a fresh run makes and recount the same, scripted tick feeds give known counts, the recording reader refuses what the C++ reader
refuses, the input-class fallback, and the player tags are never read. No game. (C++ = Python on whole recordings: ghost_advice_test.sh.)"""
import os, sys, tempfile
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ghost_stats as gs

fails = checks = 0
def check(c, what):
    global fails, checks
    checks += 1
    if not c: fails += 1; print("FAIL:", what)

D = os.path.dirname(os.path.abspath(__file__))

def feed(steps):
    """steps: [(n, dict of changes)] from a quiet close-range tick; -> MatchStats"""
    s = gs.MatchStats()
    st = dict(fd=1, pc=gs.NEUTRAL, gc=gs.NEUTRAL, php=400000, phpmax=400000, ghp=400000, ghpmax=400000, px=0.0, pz=0.0, gx=3.0, gz=0.0, pact=-1, gact=-1, btn=-1)
    s.tick(**st)
    for n, ch in steps:
        st.update(ch)
        for _ in range(n): s.tick(**st)
    return s

def main():
    with tempfile.TemporaryDirectory() as t:
        p = os.path.join(t, "v.csv"); gs.write_vectors(p)
        check(open(p, "rb").read() == open(os.path.join(D, "ghost_stats_vectors.csv"), "rb").read().replace(b"\r", b""), "the vectors file is what a fresh run makes")
        n, bad = gs.check_vectors(os.path.join(D, "ghost_stats_vectors.csv"))
        check(n == 3 and bad == 0, "the vectors recount the same")
    # guard: an attack guarded within the window, one not
    s = feed([(1, dict(gc=gs.LIGHT, gact=1)), (3, dict(pc=gs.GUARD)), (30, dict(pc=gs.NEUTRAL, gc=gs.NEUTRAL)),
              (1, dict(gc=gs.LIGHT, gact=2)), (25, {}), (30, dict(gc=gs.NEUTRAL))])
    check(s.c["guard_close"] == [1, 2], f"guard 1 of 2, got {s.c['guard_close']}")
    # combo continuation and repeats
    s = feed([(1, dict(pc=gs.LIGHT, pact=10)), (1, dict(ghp=399000)), (4, {}), (1, dict(pact=11)), (30, dict(pc=gs.NEUTRAL))])
    check(s.c["cont"] == [1, 1] and s.c["repeat"] == [1, 2] and s.u["longest"] == 2, f"cont / repeat, got {s.c['cont']} {s.c['repeat']}")
    # a hit run while attacking is a punish; a refill is no damage
    s = feed([(10, dict(pc=gs.HEAVY, pact=3)), (1, dict(php=395000, pc=gs.HIT)), (30, dict(pc=gs.NEUTRAL)), (1, dict(php=400000))])
    check(s.c["punished"] == [1, 1] and s.u["dmg_taken"] == 5000 and s.spot[0][gs.HEAVY] == 5000, "punished run")
    # getting up
    s = feed([(50, dict(pc=gs.HIT)), (1, dict(pc=gs.GUARD)), (5, dict(pc=gs.NEUTRAL))]); s.finish()
    check(s.u["wake"] == 1 and s.u["wake_guard"] == 1, "wake-up guard")
    # the input classes
    ic = gs.InputClass()
    seq = [ic.step(b, h) for b, h in [(0, False), (gs.SQ, False), (gs.SQ, False), (0, False), (gs.SQ, False), (gs.R1, False), (gs.R1 | gs.CIR, False), (0, True)]]
    check([c for c, _ in seq] == [gs.NEUTRAL, gs.LIGHT, gs.LIGHT, gs.LIGHT, gs.LIGHT, gs.GUARD, gs.SPECIAL, gs.HIT], f"input classes {seq}")
    check(seq[4][1] == seq[1][1] + 1, "a second Square press is a new action")
    check(gs.aw_buttons(1 << 8) == gs.R1 and gs.aw_buttons(1 << 14) == gs.R1 | gs.SQ and gs.aw_buttons(1 << 12) == gs.L1, "action word buttons")
    # recordings
    cols = "tick,buttons,lx,ly,rx,ry,connected,timer,vg0,vg1," + ",".join(f"f{k}_{n}" for k in range(4) for n in ["ok", "x", "y", "z", "yaw", "hp", "hpmax", "hprec", "st", "stmax", "act", "mot"])
    def rec(extra="", rows=100, local=0):
        h = ["# jsp ghost recording, format 1", "# date 20261130-101500", f"# local_slot {local}", "# slots char/ctl/team: 39/0/0 -1/-1/-1 17/2/1 -1/-1/-1",
             "# player 0 SecretName"] + ([extra] if extra else []) + [cols]
        body = []
        for t in range(rows):
            f0 = f"1,{t * 0.01:.3f},0.000,0.000,90.0,400000,400000,400000,100,100,1,0"
            f2 = f"1,{3 + t * 0.01:.3f},0.000,0.000,270.0,{400000 - (t // 10) * 100},400000,400000,100,100,{10 if t % 20 < 5 else 1},0"
            off = "0,0,0,0,0,0,0,0,0,0,-1,-1"
            body.append(f"{t},0,128,128,128,128,1,300,0,0,{f0},{off},{f2},{off}")
        return ("\n".join(h + body) + "\n").encode()
    r, why = gs.parse_recording(rec())
    check(r is not None and len(r.rows) == 100 and r.day == 20261130, f"a recording parses ({why})")
    m = gs.ClassMap(); m.by_char[17] = {10: gs.LIGHT, 1: gs.NEUTRAL}; m.by_char[39] = {1: gs.NEUTRAL}
    ln = gs.line_from_recording(r, m)
    check(ln is not None and ln.startswith("20261130\t39\t17\t0\t") and "Secret" not in ln, "a line, no player tag")
    check("guard_close=0/4" in ln, "four opponent attacks after the first tick, none guarded")
    for data, w in [(b"", "empty"), (b"hello\n", "not a ghost recording"), (rec("# side opponent"), "the other player's side"), (rec(rows=40), "too short"),
                    (rec().replace(b"# local_slot 0", b"# local_slot 9"), "local slot"), (rec(local=1), "no local fighter")]:
        r2, why = gs.parse_recording(data)
        check(r2 is None and why == w, f"refused: {w} (got {why})")
    bad = rec() + b"1,2,3\n" + b"9" * 5000 + b"\n"
    r3, _ = gs.parse_recording(bad)
    check(r3 is not None and r3.bad == 2, "bad rows counted")
    nan = rec().replace(b"\n50,0,128,128,128,128,1,300,0,0,1,0.500,", b"\n50,0,128,128,128,128,1,300,0,0,1,nan,")
    r4, _ = gs.parse_recording(nan)
    check(r4 is not None and not r4.rows[50][1][0].ok, "a nan position is unreadable")
    check(gs.score_text(gs.score_of(gs.WIN, 300000, 123456, 400000)) == "1.221" and gs.score_text(-0.25) == "-0.250", "score")
    print(f"{'FAIL' if fails else 'PASS'}: {checks} checks, {fails} failed")
    return 1 if fails else 0

if __name__ == "__main__":
    sys.exit(main())
