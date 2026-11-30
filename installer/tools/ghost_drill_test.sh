#!/usr/bin/env bash
# Host test of ghost creative control's drills, lane 4 (installer/port/jsp/jsp_ghost_drill.h): from_advice, ghost_drills.txt, drill codes,
# the situation filter, the exchange tracker and the preview with edits, on the builder's synthetic ghost. No game, no GPU: needs Python
# 3.11+ and g++ or clang++ (C++20). CXX=<compiler> picks one.
# Until every lane is merged: the port's headers are copied to a temporary folder and the files of a lane that is not merged yet are laid
# over them from its branch tip (git show; GHOST_CC_L1 / _L2 name the branches). Once merged, the port's own files are used as they are.
#   bash installer/tools/ghost_drill_test.sh
set -e
d=$(cd "$(dirname "$0")" && pwd)
t=$(mktemp -d "${TMPDIR:-/tmp}/jsp_ghost_drill_test.XXXXXX")
trap 'rm -rf "$t"' EXIT
py=${PYTHON:-python}
"$py" -I "$d/ghost_build.py" synth "$t/synth.jghost" >/dev/null
port="$d/../port/jsp"; mkdir -p "$t/port"; cp "$port"/*.h "$t/port/"
overlay() {   # <branch> <marker header> <header>...: a lane's files from its branch when the port does not have the marker yet
    local br=$1 mark=$2; shift 2
    [ -f "$port/$mark" ] && return 0
    for h in "$@"; do git -C "$d" show "$br:installer/port/jsp/$h" > "$t/port/$h" || { echo "ghost_drill_test: $h not on $br"; exit 2; }; done
    echo "  not merged yet, from $br: $*"
}
overlay "${GHOST_CC_L2:-feat/ghost-cc-L2}" jsp_ghost_tune.h jsp_ghost_tune.h jsp_ghost_core.h
overlay "${GHOST_CC_L1:-feat/ghost-advice}" jsp_ghost_advice.h jsp_ghost_stats.h jsp_ghost_advice.h
cxx=${CXX:-$(command -v g++ || command -v clang++)}
"$cxx" -std=c++20 -O1 -Wall -Wextra ${CXXFLAGS_EXTRA:-} -I "$t/port" -o "$t/ghost_drill_test" "$d/ghost_drill_test.cpp"
"$t/ghost_drill_test" "$t/synth.jghost"
