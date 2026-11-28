#!/usr/bin/env bash
# Host test of the online menu drawing groundwork (installer/port/jsp/jsp_ui_draw.h, jsp_ui_text.h, jsp_online_art.h, jsp_ui_backdrop.h):
# pixel checks of the canvas primitives and the gold heavy text on small synthetic canvases, the online art loader's fallback on synthetic
# and corrupt packages, the backdrop composer and its cache, and a CPU benchmark of a full 1280x720 and 1920x1080 page (printed).
# Synthetic data only: no game, no GPU; nothing is written. Needs g++ (C++20).
#   bash installer/tools/ui_skin_test.sh
set -e
d=$(cd "$(dirname "$0")" && pwd)
out=$(mktemp "${TMPDIR:-/tmp}/jsp_ui_skin_test.XXXXXX")
trap 'rm -f "$out" "$out.exe"' EXIT
g++ -std=c++20 -O2 -Wall -Wextra -o "$out" "$d/ui_skin_test.cpp" -pthread
"$out"
