#!/usr/bin/env bash
# Host test of ghost creative control lane 1: installer/port/jsp/jsp_ghost_stats.h (counters, ghost_stats.txt, recordings) and
# installer/port/jsp/jsp_ghost_advice.h (the suggestion engine), plus the Python twin installer/tools/ghost_stats.py: the shared vectors
# (ghost_stats_vectors.csv) and the same stats line from the same recordings in both. No game, no GPU: needs Python 3.11+ and g++ or
# clang++ (C++20). CXX=<compiler> picks one.
#   bash installer/tools/ghost_advice_test.sh
set -e
d=$(cd "$(dirname "$0")" && pwd)
t=$(mktemp -d "${TMPDIR:-/tmp}/jsp_ghost_advice_test.XXXXXX")
trap 'rm -rf "$t"' EXIT
py=${PYTHON:-python}
"$py" -I "$d/ghost_build.py" synth "$t/synth.jghost" >/dev/null
"$py" -I "$d/ghost_stats.py" vectors "$t/vectors.csv" >/dev/null
tr -d '\r' < "$d/ghost_stats_vectors.csv" | cmp -s "$t/vectors.csv" - || { echo "FAIL: ghost_stats_vectors.csv differs from a fresh run (regenerate it with ghost_stats.py vectors)"; exit 1; }
cxx=${CXX:-$(command -v g++ || command -v clang++)}
"$cxx" -std=c++20 -O1 -Wall -Wextra ${CXXFLAGS_EXTRA:-} -o "$t/ghost_advice_test" "$d/ghost_advice_test.cpp"
"$t/ghost_advice_test" "$d/ghost_stats_vectors.csv" "$t/synth.jghost" "$t/synth_rec.csv" "$t"
# parity: the Python counter gives the same line for the same recording
printf '1,0\n2,1\n10,2\n11,3\n12,4\n20,5\n30,6\n40,7\n' > "$t/map.csv"
"$py" -I "$d/ghost_stats.py" lines --movemap "$t/map.csv" --out "$t/rec3.all.txt" "$t/rec3.csv"
tail -n +2 "$t/rec3.all.txt" > "$t/rec3.py.txt"
"$py" -I "$d/ghost_stats.py" lines --ghost "$t/synth.jghost" --out "$t/synth.all.txt" "$t/synth_rec.csv"
tail -n +2 "$t/synth.all.txt" > "$t/synth.py.txt"
for n in rec3 synth; do
  if ! cmp -s "$t/$n.cpp.txt" "$t/$n.py.txt"; then echo "FAIL: $n: C++ and Python lines differ"; diff "$t/$n.cpp.txt" "$t/$n.py.txt" | head -5; exit 1; fi
done
echo "parity: C++ = Python on 2 recordings"
