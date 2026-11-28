#!/usr/bin/env bash
# Host test of the online room list model (installer/port/jsp/jsp_online_rooms.h): ROOM_LIST parse, advert, tabs incl. 3v3, pacing, ping helpers.
# No game, no server, no GPU: needs g++ (C++17).
#   bash installer/tools/online_rooms_test.sh
set -e
d=$(cd "$(dirname "$0")" && pwd)
work=$(mktemp -d "${TMPDIR:-/tmp}/jsp_online_rooms_test.XXXXXX")
trap 'rm -rf "$work"' EXIT
g++ -std=c++17 -Wall -Wextra -Werror -o "$work/t" "$d/online_rooms_test.cpp"
"$work/t" "$work"
