#!/usr/bin/env bash
# Host test of the Recent opponents store (installer/port/jsp/jsp_online_recent.h): opt-in, cap, privacy-safe fields, file round trip.
# No game, no server, no GPU: needs g++ (C++17).
#   bash installer/tools/online_recent_test.sh
set -e
d=$(cd "$(dirname "$0")" && pwd)
work=$(mktemp -d "${TMPDIR:-/tmp}/jsp_online_recent_test.XXXXXX")
trap 'rm -rf "$work"' EXIT
g++ -std=c++17 -Wall -Wextra -Werror -o "$work/t" "$d/online_recent_test.cpp"
"$work/t" "$work"
