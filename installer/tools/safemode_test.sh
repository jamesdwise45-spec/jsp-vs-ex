#!/usr/bin/env bash
# Host test for the safe mode of an automatic resolution, installer/port/jsp/jsp_safemode.h. No game, no GPU: needs only g++ (C++20).
#   bash installer/tools/safemode_test.sh
set -e
d=$(cd "$(dirname "$0")" && pwd)
out=$(mktemp "${TMPDIR:-/tmp}/jsp_safemode_test.XXXXXX")
trap 'rm -f "$out" "$out.exe"' EXIT
g++ -std=c++20 -Wall -o "$out" "$d/safemode_test.cpp"
"$out"
