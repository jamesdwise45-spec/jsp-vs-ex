#!/usr/bin/env bash
# Host test of the Ghost Workshop's model (installer/port/jsp/jsp_ghost_ui.h) and its panel words (jsp_ghost_gt.h): every key path, the
# guided setup, the 60 % floor, the real Still you and the shared-weight preview on the builder's synthetic ghost (Python 3.11+),
# the restart ask, every string's limits (and no win / loss count anywhere). No game, no GPU; nothing written outside a temp folder.
# Needs g++ or clang++ (C++20); CXX=<compiler>, CXXFLAGS_EXTRA=<flags>.
#   bash installer/tools/ghost_ui_test.sh
set -e
d=$(cd "$(dirname "$0")" && pwd)
t=$(mktemp -d "${TMPDIR:-/tmp}/jsp_ghost_ui_test.XXXXXX")
trap 'rm -rf "$t"' EXIT
cxx=${CXX:-$(command -v g++ || command -v clang++)}
"$cxx" -std=c++20 -O1 -Wall -Wextra -I"$d/../port/jsp" ${CXXFLAGS_EXTRA:-} -o "$t/ghost_ui_test" "$d/ghost_ui_test.cpp"
py=${PYTHON:-python}
if "$py" -I "$d/ghost_build.py" synth "$t/synth.jghost" >/dev/null 2>&1; then "$t/ghost_ui_test" "$t/synth.jghost"; else echo "(no Python 3.11+: the synthetic-ghost block is skipped)"; "$t/ghost_ui_test"; fi
