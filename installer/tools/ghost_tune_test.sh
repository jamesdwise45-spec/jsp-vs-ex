#!/usr/bin/env bash
# Host test of ghost creative control's brain controls (installer/port/jsp/jsp_ghost_tune.h + the Policy hooks in jsp_ghost_core.h): the null
# tune is today's ghost bit for bit, every slider's effect measured, bans / favourites / filter / clamps / Still you, the tune section.
# Also the Python reference of the family rule against the shared "F," vectors (lane 3 ports this rule into ghost_build.py).
# No game, no GPU: needs Python 3.11+ and g++ or clang++ (C++20). CXX=<compiler> picks one. Extra .jghost files (real ghosts, e.g.
# house_39) are checked with the same invariants: GHOST_TUNE_EXTRA="a.jghost b.jghost".
#   bash installer/tools/ghost_tune_test.sh
set -e
d=$(cd "$(dirname "$0")" && pwd)
t=$(mktemp -d "${TMPDIR:-/tmp}/jsp_ghost_tune_test.XXXXXX")
trap 'rm -rf "$t"' EXIT
py=${PYTHON:-python}
"$py" -I "$d/ghost_build.py" synth "$t/synth.jghost" >/dev/null
# the family rule in Python (the reference for ghost_build.py): FNV-1a 32 over b"JF1" + class, first press u16, modifier u16, dir group, presses
"$py" -I - "$d/ghost_key_vectors.csv" <<'PY'
import sys
ATK, MOD = 0x8000 | 0x1000 | 0x2000 | 0x4000, 0x0800 | 0x0400 | 0x0100 | 0x0200
def family(cls, steps):
    best, d, prev, presses, first, mod = 0, 0, 0, 0, 0, 0
    for b, di, mag, ticks in steps:
        if di and ticks > best: best, d = ticks, di
        edge = (b & ATK) & ~(prev & ATK)
        if edge:
            if not presses: first = edge
            presses += 1
        if (b & ATK) and not mod: mod = b & MOD
        prev = b
    g = 0 if d == 0 else 1 if d in (1, 2, 8) else 2 if d in (3, 7) else 3
    h = 2166136261
    for c in b"JF1" + bytes([cls, first & 0xFF, first >> 8, mod & 0xFF, mod >> 8, g, min(presses, 3)]):
        h = ((h ^ c) * 16777619) & 0xFFFFFFFF
    return h or 1
n = bad = 0
for line in open(sys.argv[1]):
    if not line.startswith("F,"): continue
    _, cls, st, want = line.strip().split(",")
    steps = [(int(b, 16), int(di), int(m), int(tk)) for b, di, m, tk in (s.split(":") for s in st.split())]
    n += 1
    if family(int(cls), steps) != int(want, 16): bad += 1
print(f"family vectors (Python reference): {n} rows, {bad} mismatches")
sys.exit(1 if bad or n < 30 else 0)
PY
cxx=${CXX:-$(command -v g++ || command -v clang++)}
"$cxx" -std=c++20 -O2 -Wall -Wextra ${CXXFLAGS_EXTRA:-} -o "$t/ghost_tune_test" "$d/ghost_tune_test.cpp"
"$t/ghost_tune_test" "$t/synth.jghost" "$d/ghost_key_vectors.csv" ${GHOST_TUNE_EXTRA:-}
