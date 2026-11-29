#!/usr/bin/env bash
# Host test of the ghost CPU Phase 1 pure part (installer/port/jsp/jsp_ghost_core.h) against the Python builder (installer/tools/ghost_build.py):
# shared key vectors, a synthetic ghost (and one with a style profile) the C++ loader must accept, the refusals and mutations, the policy.
# No game, no GPU: needs Python 3.11+ and g++ or clang++ (C++20). CXX=<compiler> picks one.
#   bash installer/tools/ghost_core_test.sh
set -e
d=$(cd "$(dirname "$0")" && pwd)
t=$(mktemp -d "${TMPDIR:-/tmp}/jsp_ghost_core_test.XXXXXX")
trap 'rm -rf "$t"' EXIT
py=${PYTHON:-python}
"$py" -I "$d/ghost_build.py" vectors "$t/vectors.csv" >/dev/null
"$py" -I "$d/ghost_build.py" synth "$t/synth.jghost" >/dev/null
echo '{"source": 3, "class_mult": [1, 1, 2, 1, 1, 1, 1, 1], "band_mult": [1, 1, 1, 1, 1, 1]}' > "$t/style.json"
"$py" -I "$d/ghost_build.py" synth "$t/synth_style.jghost" --style "$t/style.json" >/dev/null
cmp -s "$t/vectors.csv" "$d/ghost_key_vectors.csv" || echo "note: ghost_key_vectors.csv differs from a fresh run (regenerate it with ghost_build.py vectors)"
cxx=${CXX:-$(command -v g++ || command -v clang++)}
"$cxx" -std=c++20 -O1 -Wall -Wextra ${CXXFLAGS_EXTRA:-} -o "$t/ghost_core_test" "$d/ghost_core_test.cpp"
"$t/ghost_core_test" "$d/ghost_key_vectors.csv" "$t/synth.jghost" "$t/synth_style.jghost"
