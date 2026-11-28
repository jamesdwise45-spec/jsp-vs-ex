#!/usr/bin/env bash
# Host test of the sound barrier's idle test (installer/port/jsp/jsp_fs_idle.h, FIX test14): the exact test against the old one on modelled sequences of
# lwcond signals, wait entries and SPU job starts (with the request-posted-while-sleeping race), stale wait records, the 500 ms bound of the wait loop,
# the per-match causes and late pickups, and the JSP_NET_FS_EXACT / JSP_NET_FS_MID switches. No game, no GPU: needs only g++ (C++17).
#   bash installer/tools/fs_idle_test.sh
set -e
d=$(cd "$(dirname "$0")" && pwd)
out=$(mktemp "${TMPDIR:-/tmp}/jsp_fs_idle_test.XXXXXX")
trap 'rm -f "$out"' EXIT
g++ -std=c++17 -O1 -Wall -Wextra -Werror -o "$out" "$d/fs_idle_test.cpp"
"$out"
