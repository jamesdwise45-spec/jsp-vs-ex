#!/usr/bin/env bash
# Host test of the Training menu's game-art painter (installer/port/jsp/jsp_train_skin.h): 16-bit decode, mirror / turn, star slots, the menu
# model and its Ghost extension point, the "usable" gate, the paints, word wrap, the row label and its DXT5 encoding, and the Ghost
# Workshop's pieces. Synthetic data only: no game, no GPU. Desk renders go only to JSP_SHOTS=<folder> when it is set (never committed).
# The ghost headers of the other creative-control lanes come from the port folder, else their branches (ghost_ui_stubs/stubs.sh), and the
# test is built from that merged header tree. Needs g++ or clang++ (C++20); CXX=<compiler>, CXXFLAGS_EXTRA=<flags>.
#   bash installer/tools/train_skin_test.sh
set -e
d=$(cd "$(dirname "$0")" && pwd)
t=$(mktemp -d "${TMPDIR:-/tmp}/jsp_train_skin_test.XXXXXX")
trap 'rm -rf "$t"' EXIT
. "$d/ghost_ui_stubs/stubs.sh"
mkdir -p "$t/inc"; inc=$(ghost_ui_tree "$d/../port/jsp" "$t/inc")
sed 's|#include "\.\./port/jsp/|#include "|' "$d/train_skin_test.cpp" > "$t/train_skin_test.cpp"
cxx=${CXX:-$(command -v g++ || command -v clang++)}
"$cxx" -std=c++20 -O2 -Wall -Wextra $inc ${CXXFLAGS_EXTRA:-} -o "$t/train_skin_test" "$t/train_skin_test.cpp"
"$t/train_skin_test"
