#!/usr/bin/env bash
# Host test of Ghost Training GT0's pure part (installer/port/jsp/jsp_ghost_gt.h): the offline gate, the standard match rules of a ghost
# match, the flow, the menu rows, the consent step, the ghost list and "What would they do here?" against the policy's key, on the
# builder's synthetic ghost. No game, no GPU: needs Python 3.11+ and g++ or clang++ (C++20). CXX=<compiler> picks one.
#   bash installer/tools/ghost_gt_test.sh
set -e
d=$(cd "$(dirname "$0")" && pwd)
t=$(mktemp -d "${TMPDIR:-/tmp}/jsp_ghost_gt_test.XXXXXX")
trap 'rm -rf "$t"' EXIT
py=${PYTHON:-python}
"$py" -I "$d/ghost_build.py" synth "$t/synth.jghost" >/dev/null
cxx=${CXX:-$(command -v g++ || command -v clang++)}
"$cxx" -std=c++20 -O1 -Wall -Wextra ${CXXFLAGS_EXTRA:-} -o "$t/ghost_gt_test" "$d/ghost_gt_test.cpp"
"$t/ghost_gt_test" "$t/synth.jghost"
