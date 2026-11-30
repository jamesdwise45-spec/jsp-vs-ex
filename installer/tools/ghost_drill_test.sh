#!/usr/bin/env bash
# Host test of ghost creative control's drills, lane 4 (installer/port/jsp/jsp_ghost_drill.h): from_advice, ghost_drills.txt, drill codes,
# the situation filter, the exchange tracker and the preview with edits, on the builder's synthetic ghost. No game, no GPU: needs Python
# 3.11+ and g++ or clang++ (C++20). CXX=<compiler> picks one.
#   bash installer/tools/ghost_drill_test.sh
set -e
d=$(cd "$(dirname "$0")" && pwd)
t=$(mktemp -d "${TMPDIR:-/tmp}/jsp_ghost_drill_test.XXXXXX")
trap 'rm -rf "$t"' EXIT
py=${PYTHON:-python}
"$py" -I "$d/ghost_build.py" synth "$t/synth.jghost" >/dev/null
cxx=${CXX:-$(command -v g++ || command -v clang++)}
"$cxx" -std=c++20 -O1 -Wall -Wextra ${CXXFLAGS_EXTRA:-} -I "$d/../port/jsp" -o "$t/ghost_drill_test" "$d/ghost_drill_test.cpp"
"$t/ghost_drill_test" "$t/synth.jghost"
