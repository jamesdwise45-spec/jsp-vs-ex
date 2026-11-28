#!/usr/bin/env bash
# Host test of online 1 vs 1 (installer/port/jsp/jsp_net_1v1.h): settings, wire format, the host-decides agreement with its start block,
# the room write and the world write at the battle builder (against a model of 0x002EEE90), and own pad -> own fighter. No game, no GPU.
#   bash installer/tools/net_1v1_test.sh
set -e
d=$(cd "$(dirname "$0")" && pwd)
out=$(mktemp "${TMPDIR:-/tmp}/jsp_net_1v1_test.XXXXXX")
trap 'rm -f "$out"' EXIT
g++ -std=c++20 -O2 -Wall -Wextra -o "$out" "$d/net_1v1_test.cpp"
"$out"
