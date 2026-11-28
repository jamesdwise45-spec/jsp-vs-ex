#!/usr/bin/env bash
# Host test of the room tag provider and the Rooms page's room list poller (installer/port/jsp/jsp_online_roomdata.cpp, toolkit patch 7943 calls faked):
# switches, pacing, never during a fight, pages, lost answers, the ping. No game, no server, no GPU: needs g++ (C++17).
#   bash installer/tools/online_roomdata_test.sh
set -e
d=$(cd "$(dirname "$0")" && pwd)
work=$(mktemp -d "${TMPDIR:-/tmp}/jsp_online_roomdata_test.XXXXXX")
trap 'rm -rf "$work"' EXIT
g++ -std=c++17 -Wall -Wextra -Werror -o "$work/t" "$d/online_roomdata_test.cpp"
"$work/t"
