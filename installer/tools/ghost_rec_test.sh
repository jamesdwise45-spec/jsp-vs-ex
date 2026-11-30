#!/usr/bin/env bash
# Host test of the ghost recorder's pure part (installer/port/jsp/jsp_ghost_rec.h): switch, offline gate, file name, header, row packing.
# No game, no GPU: needs g++ (C++20).
#   bash installer/tools/ghost_rec_test.sh
set -e
d=$(cd "$(dirname "$0")" && pwd)
out=$(mktemp "${TMPDIR:-/tmp}/jsp_ghost_rec_test.XXXXXX")
trap 'rm -f "$out"' EXIT
"${CXX:-g++}" -std=c++20 -Wall -Wextra ${CXXFLAGS_EXTRA:-} -o "$out" "$d/ghost_rec_test.cpp"
"$out"
