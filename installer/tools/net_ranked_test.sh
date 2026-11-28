#!/usr/bin/env bash
# Host test of rollback in the game's own Ranked Match (installer/port/jsp/jsp_net_ranked.h) and of the own pad -> own fighter test it shares with
# Friendly Match (jsp_net_native_fight.h jnf::own_pad_ok). No game, no GPU: needs only g++ (C++20).
#   bash installer/tools/net_ranked_test.sh
set -e
d=$(cd "$(dirname "$0")" && pwd)
out=$(mktemp "${TMPDIR:-/tmp}/jsp_net_ranked_test.XXXXXX")
trap 'rm -f "$out" "$out.exe"' EXIT
g++ -std=c++20 -O2 -Wall -Wextra -o "$out" "$d/net_ranked_test.cpp"
"$out"
