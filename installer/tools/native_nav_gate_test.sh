#!/usr/bin/env bash
# Host test of the menu drive's give-back rule (installer/port/jsp/jsp_native_nav_gate.h) and the online menus' hand-off routes on a model of the
# game's menus, with recorded-style pad sequences from the test14 tester logs. No game, no GPU: needs only g++ (C++20).
#   bash installer/tools/native_nav_gate_test.sh
set -e
d=$(cd "$(dirname "$0")" && pwd)
out=$(mktemp "${TMPDIR:-/tmp}/jsp_native_nav_gate_test.XXXXXX")
trap 'rm -f "$out" "$out.exe"' EXIT
g++ -std=c++20 -O2 -Wall -Wextra -o "$out" "$d/native_nav_gate_test.cpp"
"$out"
