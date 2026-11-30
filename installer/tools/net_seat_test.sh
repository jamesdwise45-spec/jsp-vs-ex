#!/usr/bin/env bash
# Host test of the Ranked 2 vs 2 seat agreement (installer/port/jsp/jsp_net_seat.h): the rollback slots of a ranked 3-4 player link follow the fight
# builder's records, agreed by every PC. No game, no GPU, no network: needs only g++ (C++20).
#   bash installer/tools/net_seat_test.sh
set -e
d=$(cd "$(dirname "$0")" && pwd)
out=$(mktemp "${TMPDIR:-/tmp}/jsp_net_seat_test.XXXXXX")
trap 'rm -f "$out" "$out.exe"' EXIT
g++ -std=c++20 -O2 -Wall -Wextra -I"$d/../port/jsp" -o "$out" "$d/net_seat_test.cpp"
"$out"
