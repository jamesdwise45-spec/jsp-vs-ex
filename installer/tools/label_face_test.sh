#!/usr/bin/env bash
# Host test of the cut-out label faces (installer/port/jsp/jsp_label_face.h): the letter cutter on synthetic label pictures in the three
# looks, patched letters, render / render_fit, the no-face case, the UI word list. Synthetic data only: no game, no GPU; nothing is
# written. Needs g++ (C++20).
#   bash installer/tools/label_face_test.sh
set -e
d=$(cd "$(dirname "$0")" && pwd)
out=$(mktemp "${TMPDIR:-/tmp}/jsp_label_face_test.XXXXXX")
trap 'rm -f "$out" "$out.exe"' EXIT
g++ -std=c++20 -O2 -Wall -Wextra -o "$out" "$d/label_face_test.cpp"
"$out"
