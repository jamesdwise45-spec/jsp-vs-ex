#!/usr/bin/env bash
# Host test of Join with Code (installer/port/jsp/jsp_online_code.h): encode / decode, typo detection, server and host hints.
# No game, no server, no GPU: needs g++ (C++17).
#   bash installer/tools/online_code_test.sh
set -e
d=$(cd "$(dirname "$0")" && pwd)
work=$(mktemp -d "${TMPDIR:-/tmp}/jsp_online_code_test.XXXXXX")
trap 'rm -rf "$work"' EXIT
g++ -std=c++17 -Wall -Wextra -Werror -o "$work/t" "$d/online_code_test.cpp"
"$work/t" "$work"
