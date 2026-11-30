#!/usr/bin/env bash
# Host test of JSP_MENU_AUTO (installer/port/jsp/jsp_menu_auto.h): the after-match auto presses, default off; local-only in the registry.
# No game, no GPU: needs only g++ (C++20).
#   bash installer/tools/menu_auto_test.sh
set -e
d=$(cd "$(dirname "$0")" && pwd)
out=$(mktemp "${TMPDIR:-/tmp}/jsp_menu_auto_test.XXXXXX")
trap 'rm -f "$out"' EXIT
g++ -std=c++20 -O2 -Wall -Wextra -o "$out" "$d/menu_auto_test.cpp"
"$out"
