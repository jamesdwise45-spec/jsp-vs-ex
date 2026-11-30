#!/usr/bin/env bash
# Host test of ghost creative control's profile half (installer/port/jsp/jsp_ghost_profile.h): the .jgtune round trip, presets, compile()
# and profile_id on the builder's own files (a format 1 synthetic ghost and a format 2 one with a known idnt ghost id). No game, no GPU:
# needs Python 3.11+ and g++ or clang++ (C++20). CXX=<compiler> picks one. Until lane 2's jsp_ghost_tune.h is in the tree, point
# GHOST_TUNE_STUB_DIR at a folder holding a stand-in with the frozen L.2 signatures (the real header, beside the profile header, wins).
#   bash installer/tools/ghost_profile_test.sh
set -e
d=$(cd "$(dirname "$0")" && pwd)
t=$(mktemp -d "${TMPDIR:-/tmp}/jsp_ghost_profile_test.XXXXXX")
trap 'rm -rf "$t"' EXIT
py=${PYTHON:-python}
"$py" -I "$d/ghost_build.py" synth "$t/synth.jghost" >/dev/null
gid=00112233445566778899aabbccddeeff
"$py" -I -c "
import sys; sys.path.insert(0, sys.argv[1]); import ghost_build as gb
gb.write(sys.argv[2], dict(char=39, created=gb.DAY0, format=2, idnt=dict(version=1, ghost_id=bytes.fromhex(sys.argv[3]))), {2: 2}, [((0x8000, 0, 0, 3),)],
         [{}, {}, {}, {}], [0] * 32, [0] * 16)" "$d" "$t/f2.jghost" "$gid"
inc=()
[ -f "$d/../port/jsp/jsp_ghost_tune.h" ] || { [ -n "${GHOST_TUNE_STUB_DIR:-}" ] && inc=(-I "$GHOST_TUNE_STUB_DIR"); }
cxx=${CXX:-$(command -v g++ || command -v clang++)}
"$cxx" -std=c++20 -O1 -Wall -Wextra ${CXXFLAGS_EXTRA:-} "${inc[@]}" -I "$d/../port/jsp" -o "$t/ghost_profile_test" "$d/ghost_profile_test.cpp"
"$t/ghost_profile_test" "$t/synth.jghost" "$t/f2.jghost" "$gid"
