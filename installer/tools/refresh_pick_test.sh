#!/usr/bin/env bash
# Host test of toolkit patch 8051 (REFRESH_MATCH=auto, libs/video/rsx_refresh_pick.h): the fullscreen display-mode pick on fake mode
# lists. No game, no GPU, no Windows; needs a C compiler (CC, default cc) and the patched toolkit.
#   bash installer/tools/refresh_pick_test.sh TOOLKIT_DIR [SCRATCH_DIR]      (TOOLKIT_DIR: installer/tools/export_toolkit.py --out DIR)
set -euo pipefail
tk="${1:?usage: refresh_pick_test.sh TOOLKIT_DIR [SCRATCH_DIR]}"
[[ -f "$tk/libs/video/rsx_refresh_pick.h" ]] || { echo "no $tk/libs/video/rsx_refresh_pick.h (is patch 8051 applied?)" >&2; exit 3; }
d=$(cd "$(dirname "$0")" && pwd)
out="${2:-}"
if [[ -z "$out" ]]; then out=$(mktemp -d "${TMPDIR:-/tmp}/jsp_refresh_pick_test.XXXXXX"); trap 'rm -rf "$out"' EXIT; fi
mkdir -p "$out"
"${CC:-cc}" -std=c99 -Wall -Wextra -Werror -I"$tk/libs/video" -o "$out/refresh_pick_test" "$d/refresh_pick_test.c"
"$out/refresh_pick_test"
