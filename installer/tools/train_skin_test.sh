#!/usr/bin/env bash
# Host test of the Training menu's game-art painter (installer/port/jsp/jsp_train_skin.h): 16-bit decode, mirror / turn, star slots, the menu
# model and its Ghost extension point, the "usable" gate, the paints, word wrap, the row label and its DXT5 encoding. Synthetic data only:
# no game, no GPU; nothing is written. Needs g++ (C++20).
#   bash installer/tools/train_skin_test.sh
set -e
d=$(cd "$(dirname "$0")" && pwd)
out=$(mktemp "${TMPDIR:-/tmp}/jsp_train_skin_test.XXXXXX")
trap 'rm -f "$out" "$out.exe"' EXIT
${CXX:-g++} -std=c++20 -O2 -Wall -Wextra ${CXXFLAGS_EXTRA:-} -o "$out" "$d/train_skin_test.cpp"
"$out"
