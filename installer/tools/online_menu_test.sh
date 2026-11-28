#!/usr/bin/env bash
# Host test of the online menus, layout B (installer/port/jsp/jsp_online_menu_layout.h, _settings.h, _flow.h, _paint.h; JSP_ONLINE_MENU_B=1):
# layout numbers against round 3's renderer, tab margins measured from the plates, the controller flow per screen, the hand-off decisions,
# the settings page against the old Port Settings page, switch-off identity, and every screen painted at 1920x1080 and 2560x1080.
# Synthetic data only: no game, no GPU; nothing is written. Needs g++ (C++20).
#   bash installer/tools/online_menu_test.sh
set -e
d=$(cd "$(dirname "$0")" && pwd)
out=$(mktemp "${TMPDIR:-/tmp}/jsp_online_menu_test.XXXXXX")
trap 'rm -f "$out" "$out.exe"' EXIT
g++ -std=c++20 -O2 -Wall -Wextra -o "$out" "$d/online_menu_test.cpp" -pthread
"$out"
