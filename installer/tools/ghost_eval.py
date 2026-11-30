#!/usr/bin/env python3
"""ghost_eval.py -- the ghost brain's offline evaluator (no game): leave-one-recording-out over the builder's decisions.
  ghost_eval.py --char 39 --dict D.json --movemap M.csv [--source cpu] [--no-strings] [--walk-piece 15] [--out R.json] REC.csv ...
For each recording that has decisions, the tables are built from the OTHER recordings (exactly as ghost_build.py builds them) and the
held-out decisions are answered by the same back-off ladder the game uses (L0..L3, first key with enough samples). Numbers:
  cov        share of held-out decisions with an answer (else the game's CPU plays)
  top1/top3  the source's exact chunk among the ghost's 1 / 3 most common answers (of the answered decisions)
  cls1       the most common answer has the source's class
  jsd        Jensen-Shannon divergence (base 2) of the ghost's expected class mix (count-weighted answers) and the source's
  combo      after an attack chunk, when the source attacks again: the ghost's expected attack share (continuation)
  punish     the opponent is attacking within 5 units: the source's attack share and the ghost's expected attack share
Deterministic: no random draws (expected values). Same recordings and switches give the same numbers."""
import argparse, json, math, os, sys
from collections import Counter, defaultdict
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ghost_build as gb

ATT = (gb.LIGHT, gb.HEAVY, gb.SPECIAL)

def jsd(p, q):
    keys = set(p) | set(q); sp = sum(p.values()) or 1; sq = sum(q.values()) or 1
    out = 0.0
    for k in keys:
        a, b = p.get(k, 0) / sp, q.get(k, 0) / sq; m = (a + b) / 2
        if a: out += 0.5 * a * math.log2(a / m)
        if b: out += 0.5 * b * math.log2(b / m)
    return out

def answer(tables, f):
    for lv in range(4):
        c = tables[lv].get(gb.make_key(lv, f))
        if c: return lv, c
    return -1, None

def evaluate(c):
    rd, keep = c["recs_dec"], c["keep"]
    cls_of = [gb.chunk_class(k) for k in keep]
    recs = sorted({r[0] for r in rd})
    tot = Counter(); src_mix = Counter(); gh_mix = Counter(); lvl = Counter()
    combo = [0, 0.0]; pun = [0, 0, 0.0]
    for hold in recs:
        train = [i for i, r in enumerate(rd) if r[0] != hold]
        if not train: continue
        tables = gb.build_tables(rd, train)
        for ri, k, t, f, act in (r for r in rd if r[0] == hold):
            tot["n"] += 1; src_mix[cls_of[act]] += 1
            lv, cnt = answer(tables, f)
            lvl[lv] += 1
            if not cnt: continue
            tot["ans"] += 1
            order = [a for a, _ in cnt.most_common(3)]
            tot["top1"] += order[0] == act; tot["top3"] += act in order; tot["cls1"] += cls_of[order[0]] == cls_of[act]
            n = sum(cnt.values())
            p_att = sum(v for a, v in cnt.items() if cls_of[a] in ATT) / n
            for a, v in cnt.items(): gh_mix[cls_of[a]] += v / n
            if f[gb.fC] in ATT and cls_of[act] in ATT: combo[0] += 1; combo[1] += p_att
            if f[gb.fO] in ATT and f[gb.fD] != gb.U and f[gb.fD] <= 1:
                pun[0] += 1; pun[1] += cls_of[act] in ATT; pun[2] += p_att
    n, a = max(1, tot["n"]), max(1, tot["ans"])
    name = lambda m: {gb.CLS_NAME[k] if k < len(gb.CLS_NAME) else str(k): round(v / max(1e-9, sum(m.values())), 3) for k, v in sorted(m.items())}
    return dict(decisions=tot["n"], held_out_recordings=len(recs), cov=round(tot["ans"] / n, 3),
                levels={("L%d" % l if l >= 0 else "cpu"): round(v / n, 3) for l, v in sorted(lvl.items())},
                top1=round(tot["top1"] / a, 3), top3=round(tot["top3"] / a, 3), cls1=round(tot["cls1"] / a, 3),
                jsd=round(jsd(src_mix, gh_mix), 4), source_mix=name(src_mix), ghost_mix=name(gh_mix),
                combo=dict(n=combo[0], ghost_continues=round(combo[1] / max(1, combo[0]), 3)),
                punish=dict(n=pun[0], source_attacks=round(pun[1] / max(1, pun[0]), 3), ghost_attacks=round(pun[2] / max(1, pun[0]), 3)))

def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--char", type=int, required=True); ap.add_argument("--dict"); ap.add_argument("--movemap")
    ap.add_argument("--source", choices=["auto", "cpu", "pad"], default="cpu"); ap.add_argument("--slots", type=int, nargs="*")
    ap.add_argument("--no-strings", dest="strings", action="store_false"); ap.add_argument("--walk-piece", type=int, default=30)
    ap.add_argument("--out"); ap.add_argument("recs", nargs="+")
    a = ap.parse_args(argv)
    r = evaluate(gb.collect(a))
    print(json.dumps(r, indent=1))
    print(f"SUMMARY cov {r['cov']} top1 {r['top1']} top3 {r['top3']} cls1 {r['cls1']} jsd {r['jsd']} combo {r['combo']['ghost_continues']} "
          f"punish src {r['punish']['source_attacks']} ghost {r['punish']['ghost_attacks']} (n {r['decisions']})")
    if a.out: json.dump(r, open(a.out, "w"), indent=1)

if __name__ == "__main__":
    main()
