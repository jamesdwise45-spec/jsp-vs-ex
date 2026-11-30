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

def ks(a, b):
    """two-sample Kolmogorov-Smirnov distance (0 = the same distribution, 1 = disjoint); None when a side is empty"""
    if not a or not b: return None
    a, b = sorted(a), sorted(b); i = j = 0; d = 0.0
    while i < len(a) and j < len(b):
        x = min(a[i], b[j])
        while i < len(a) and a[i] <= x: i += 1
        while j < len(b) and b[j] <= x: j += 1
        d = max(d, abs(i / len(a) - j / len(b)))
    return d

HIT_WINDOW = 12      # v2 combo: the opponent lost health in the 12 ticks before the decision (my hit connected)
WHIFF_WINDOW = 20    # v2 punish: the opponent attacked in the 20 ticks before, my health did not drop, it is not attacking now
LAND_WINDOW = 30     # v2 punish: the source's attack "landed" when the opponent lost health within 30 ticks

def hp_drop(F, t0, t1):
    """the fighter lost health between ticks t0 and t1 (t0 < t1, clipped to the recording)"""
    t0, t1 = max(0, t0), min(len(F["hp"]) - 1, t1)
    return t1 > t0 and F["ok"][t0] and F["ok"][t1] and F["hp"][t1] < F["hp"][t0]

def situations(c):
    """per decision index: (my hit just connected, punish chance, punish landed) from the recordings (v2)"""
    recs, mm = c["recs"], c["mm"]
    out = []
    for ri, k, t, f, act in c["recs_dec"]:
        rec = recs[ri]; j = rec.opponent(k, max(0, t - 1))
        if j < 0: out.append((False, False, False)); continue
        O, M = rec.f[j], rec.f[k]
        hit = hp_drop(O, t - HIT_WINDOW, t)
        cb = rec.combo[t - 1] if rec.combo is not None and t > 0 else -1
        if cb > 0: hit = True   # format 3: the combo number is up
        att_before = any(gb.state_class(mm, rec.obs(j, u)) in ATT for u in range(max(0, t - WHIFF_WINDOW), t))
        now = gb.state_class(mm, rec.obs(j, max(0, t - 1)))
        chance = att_before and now not in ATT and now != gb.HIT and not hp_drop(M, t - WHIFF_WINDOW, t) and f[gb.fD] != gb.U and f[gb.fD] <= 2
        out.append((hit, chance, chance and hp_drop(O, t, t + LAND_WINDOW)))
    return out

def reaction_by_rec(c):
    """{recording index: [reaction samples]} with the builder's own rule (gb.reaction_samples) at the source's decision ticks"""
    recs, mm = c["recs"], c["mm"]
    ticks = defaultdict(list)
    for ri, k, t, f, act in c["recs_dec"]: ticks[(ri, k)].append(t)
    out = defaultdict(list)
    for (ri, k), ts in sorted(ticks.items()): out[ri] += gb.reaction_samples(recs[ri], k, mm, ts)
    return out

def evaluate(c, beta=0.0):
    """beta: the sequence layer's exponent (gb.ngram_weights; 0 = off). The previous action is the source's own (teacher forcing)."""
    rd, keep = c["recs_dec"], c["keep"]
    ctx = gb.decision_context(c["recs"], rd) if "recs" in c else [(-1, 0)] * len(rd)
    cls_of = [gb.chunk_class(k) for k in keep]
    recs = sorted({r[0] for r in rd})
    tot = Counter(); src_mix = Counter(); gh_mix = Counter(); lvl = Counter()
    combo = [0, 0.0]; pun = [0, 0, 0.0]
    sit = situations(c) if "recs" in c else None
    reac = reaction_by_rec(c) if "recs" in c else {}
    v2 = dict(combo_n=0, combo_src=0, combo_gh=0.0, pun_n=0, pun_src=0, pun_gh=0.0, pun_land=0, ks_sum=0.0, ks_n=0)
    for hold in recs:
        train = [i for i, r in enumerate(rd) if r[0] != hold]
        if not train: continue
        tables = gb.build_tables(rd, train)
        ng = gb.ngram_tables(rd, train, ctx) if beta else {}
        held_reac = reac.get(hold, []); train_reac = [x for ri, v in reac.items() if ri != hold for x in v]
        d = ks(held_reac, train_reac)
        if d is not None: v2["ks_sum"] += d * len(held_reac); v2["ks_n"] += len(held_reac)
        for idx in (i for i, r in enumerate(rd) if r[0] == hold):
            ri, k, t, f, act = rd[idx]
            hit, chance, landed = sit[idx] if sit else (False, False, False)
            tot["n"] += 1; src_mix[cls_of[act]] += 1
            lv, cnt = answer(tables, f)
            lvl[lv] += 1
            if not cnt: continue
            tot["ans"] += 1
            w = gb.ngram_weights(cnt, ng, ctx[idx][0], ctx[idx][1], beta)
            cnt = Counter(w)
            order = [a for a, _ in cnt.most_common(3)]
            tot["top1"] += order[0] == act; tot["top3"] += act in order; tot["cls1"] += cls_of[order[0]] == cls_of[act]
            n = sum(cnt.values())
            p_att = sum(v for a, v in cnt.items() if cls_of[a] in ATT) / n
            for a, v in cnt.items(): gh_mix[cls_of[a]] += v / n
            if f[gb.fC] in ATT and cls_of[act] in ATT: combo[0] += 1; combo[1] += p_att
            if f[gb.fO] in ATT and f[gb.fD] != gb.U and f[gb.fD] <= 1:
                pun[0] += 1; pun[1] += cls_of[act] in ATT; pun[2] += p_att
            if hit and f[gb.fC] in ATT:   # v2: my hit just connected and my last chunk was an attack: does the string go on?
                v2["combo_n"] += 1; v2["combo_src"] += cls_of[act] in ATT; v2["combo_gh"] += p_att
            if chance:                    # v2: the opponent whiffed in range: is it punished?
                v2["pun_n"] += 1; v2["pun_src"] += cls_of[act] in ATT; v2["pun_gh"] += p_att; v2["pun_land"] += landed and cls_of[act] in ATT
    n, a = max(1, tot["n"]), max(1, tot["ans"])
    r3 = lambda x, m: round(x / m, 3) if m else None
    v2out = dict(
        combo_after_hit=dict(n=v2["combo_n"], source=r3(v2["combo_src"], v2["combo_n"]), ghost=r3(v2["combo_gh"], v2["combo_n"])),
        punish_whiff=dict(n=v2["pun_n"], source=r3(v2["pun_src"], v2["pun_n"]), ghost=r3(v2["pun_gh"], v2["pun_n"]),
                          source_landed=r3(v2["pun_land"], v2["pun_src"])),
        reaction=dict(samples=v2["ks_n"], ks=r3(v2["ks_sum"], v2["ks_n"]),
                      median=sorted(x for v in reac.values() for x in v)[sum(len(v) for v in reac.values()) // 2] if any(reac.values()) else None))
    name = lambda m: {gb.CLS_NAME[k] if k < len(gb.CLS_NAME) else str(k): round(v / max(1e-9, sum(m.values())), 3) for k, v in sorted(m.items())}
    return dict(decisions=tot["n"], held_out_recordings=len(recs), cov=round(tot["ans"] / n, 3), beta=beta,
                levels={("L%d" % l if l >= 0 else "cpu"): round(v / n, 3) for l, v in sorted(lvl.items())},
                top1=round(tot["top1"] / a, 3), top3=round(tot["top3"] / a, 3), cls1=round(tot["cls1"] / a, 3),
                jsd=round(jsd(src_mix, gh_mix), 4), source_mix=name(src_mix), ghost_mix=name(gh_mix),
                combo=dict(n=combo[0], ghost_continues=round(combo[1] / max(1, combo[0]), 3)),
                punish=dict(n=pun[0], source_attacks=round(pun[1] / max(1, pun[0]), 3), ghost_attacks=round(pun[2] / max(1, pun[0]), 3)),
                v2=v2out)

def rollout(c, beta=0.0, norepeat=0, seeds=5, close=0.6):
    """sampled play of every held-out decision sequence (leave one recording out), the ghost's OWN previous pick feeding the sequence
    layer and the anti-repetition cap (the runtime rule: after `norepeat` same picks in a row, that pick is left out when another is within
    `close` of its weight). Seeded, so the same inputs give the same numbers. -> repetition, class mix and combo continuation, ghost vs source."""
    import random
    rd, keep = c["recs_dec"], c["keep"]
    cls_of = [gb.chunk_class(k) for k in keep]
    ctx = gb.decision_context(c["recs"], rd)
    recs = sorted({r[0] for r in rd})
    src = dict(n=0, rep=0, run3=0, combo_n=0, combo_att=0); gh = dict(n=0, rep=0, run3=0, combo_n=0, combo_att=0, dropped=0)
    src_mix, gh_mix = Counter(), Counter()
    # the source's own repeat statistics (once)
    last, run = {}, {}
    for i, (ri, k, t, f, act) in enumerate(rd):
        key = (ri, k); p = last.get(key)
        if p is not None:
            src["n"] += 1; same = p == act; src["rep"] += same
            run[key] = run.get(key, 1) + 1 if same else 1; src["run3"] += run[key] >= 3
            if ctx[i][1] and cls_of[p] in ATT: src["combo_n"] += 1; src["combo_att"] += cls_of[act] in ATT
        last[key] = act; src_mix[cls_of[act]] += 1
    for seed in range(seeds):
        rng = random.Random(1000 + seed)
        for hold in recs:
            train = [i for i, r in enumerate(rd) if r[0] != hold]
            if not train: continue
            tables = gb.build_tables(rd, train); ng = gb.ngram_tables(rd, train, ctx) if beta else {}
            mine, runlen = {}, {}
            for i in (i for i, r in enumerate(rd) if r[0] == hold):
                ri, k, t, f, act = rd[i]; key = (ri, k)
                lv, cnt = answer(tables, f)
                if not cnt: continue
                p = mine.get(key)
                w = gb.ngram_weights(cnt, ng, -1 if p is None else p, ctx[i][1], beta)
                if norepeat and p is not None and runlen.get(key, 0) >= norepeat and p in w:
                    if any(a != p and v >= close * w[p] and v > 0 for a, v in w.items()): w[p] = 0.0; gh["dropped"] += 1
                tot = sum(w.values()); r = rng.random() * tot; acc = 0.0; pick = None
                for a, v in sorted(w.items()):
                    acc += v
                    if r < acc: pick = a; break
                if pick is None: pick = max(w, key=w.get)
                if p is not None:
                    gh["n"] += 1; same = pick == p; gh["rep"] += same
                    runlen[key] = runlen.get(key, 1) + 1 if same else 1; gh["run3"] += runlen[key] >= 3
                    if ctx[i][1] and cls_of[p] in ATT: gh["combo_n"] += 1; gh["combo_att"] += cls_of[pick] in ATT
                else: runlen[key] = 1
                mine[key] = pick; gh_mix[cls_of[pick]] += 1
    r3 = lambda x, m: round(x / m, 3) if m else None
    return dict(beta=beta, norepeat=norepeat, seeds=seeds,
                repeat=dict(source=r3(src["rep"], src["n"]), ghost=r3(gh["rep"], gh["n"])),
                run3=dict(source=r3(src["run3"], src["n"]), ghost=r3(gh["run3"], gh["n"])),
                combo_after_hit=dict(source=r3(src["combo_att"], src["combo_n"]), ghost=r3(gh["combo_att"], gh["combo_n"]), n_source=src["combo_n"]),
                mix_jsd=round(jsd(src_mix, gh_mix), 4), dropped=gh["dropped"])

def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--char", type=int, required=True); ap.add_argument("--dict"); ap.add_argument("--movemap")
    ap.add_argument("--source", choices=["auto", "cpu", "pad"], default="cpu"); ap.add_argument("--slots", type=int, nargs="*")
    ap.add_argument("--no-strings", dest="strings", action="store_false"); ap.add_argument("--walk-piece", type=int, default=30)
    ap.add_argument("--ngram-beta", type=float, default=0.0, help="the sequence layer's exponent (0 = off)")
    ap.add_argument("--norepeat", type=int, default=0, help="the anti-repetition cap for the sampled rollout (0 = off)")
    ap.add_argument("--rollout-seeds", type=int, default=5)
    ap.add_argument("--out"); ap.add_argument("recs", nargs="+")
    a = ap.parse_args(argv)
    c = gb.collect(a)
    r = evaluate(c, a.ngram_beta)
    r["rollout"] = rollout(c, a.ngram_beta, a.norepeat, a.rollout_seeds)
    print(json.dumps(r, indent=1))
    print(f"SUMMARY cov {r['cov']} top1 {r['top1']} top3 {r['top3']} cls1 {r['cls1']} jsd {r['jsd']} combo {r['combo']['ghost_continues']} "
          f"punish src {r['punish']['source_attacks']} ghost {r['punish']['ghost_attacks']} (n {r['decisions']})")
    v = r["v2"]
    print(f"SUMMARY2 combo-after-hit src {v['combo_after_hit']['source']} ghost {v['combo_after_hit']['ghost']} (n {v['combo_after_hit']['n']}) "
          f"punish-whiff src {v['punish_whiff']['source']} ghost {v['punish_whiff']['ghost']} landed {v['punish_whiff']['source_landed']} (n {v['punish_whiff']['n']}) "
          f"reaction KS {v['reaction']['ks']} median {v['reaction']['median']} (n {v['reaction']['samples']})")
    ro = r["rollout"]
    print(f"SUMMARY3 beta {ro['beta']} norepeat {ro['norepeat']}: repeat src {ro['repeat']['source']} ghost {ro['repeat']['ghost']} | run3 src {ro['run3']['source']} "
          f"ghost {ro['run3']['ghost']} | combo-after-hit src {ro['combo_after_hit']['source']} ghost {ro['combo_after_hit']['ghost']} | mix JSD {ro['mix_jsd']} | dropped {ro['dropped']}")
    if a.out: json.dump(r, open(a.out, "w"), indent=1)

if __name__ == "__main__":
    main()
