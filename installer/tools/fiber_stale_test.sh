#!/usr/bin/env bash
# Host test of toolkit patch 7980 (libs/spurs/cellFiber.c; no game, no guest): runs the patch's own test,
# tests/fiber_switch/test_fiber_stale_thread.c, against the real cellFiber.c with host threads:
#   - a fiber that started on a host thread that has since ended is not resumed on another thread (its frames may hold
#     that thread's freed TLS address: the J-Stars quit crash in func_005778C0); it is ended with status 0, JoinFiber
#     returns CELL_OK and 0;
#   - a fiber that started on a thread still alive, or on the thread that resumes it, is resumed as before;
#   - a thread that ended without running fibers changes nothing;
#   - PS3_FIBER_STALE_GUARD=0 (second run, argument "off") resumes the stale fiber as before.
# Needs a Windows C compiler and a way to run the .exe: MINGW_CC (e.g. llvm-mingw's x86_64-w64-mingw32-clang), else x86_64-w64-mingw32-gcc or
# x86_64-w64-mingw32-clang on PATH. With none it says SKIP and passes, unless CI=1.
#   bash installer/tools/fiber_stale_test.sh TOOLKIT_DIR [SCRATCH_DIR]      (TOOLKIT_DIR: installer/tools/export_toolkit.py --out DIR)
set -euo pipefail
tk="${1:?usage: fiber_stale_test.sh TOOLKIT_DIR [SCRATCH_DIR]}"
src="$tk/tests/fiber_switch/test_fiber_stale_thread.c"
[[ -f "$src" ]] || { echo "no $src (is patch 7980 applied?)" >&2; exit 3; }
out="${2:-}"
if [[ -z "$out" ]]; then out=$(mktemp -d "${TMPDIR:-/tmp}/jsp_fiber_stale_test.XXXXXX"); trap 'rm -rf "$out"' EXIT; fi
mkdir -p "$out"
cc="${MINGW_CC:-$(command -v x86_64-w64-mingw32-gcc || command -v x86_64-w64-mingw32-clang || true)}"
if [[ -z "$cc" ]]; then
    [[ "${CI:-}" == 1 ]] && { echo "no Windows C compiler (set MINGW_CC)" >&2; exit 2; }
    echo "SKIP fiber_stale_test: no Windows C compiler (set MINGW_CC)"; exit 0
fi
winpath() { if [[ "$cc" == *.exe ]] && command -v wslpath >/dev/null; then wslpath -w "$1"; else printf '%s' "$1"; fi; }
exe="$out/test_fiber_stale_thread.exe"
"$cc" -std=gnu11 -O2 -Wall -Wextra -Wno-unused-parameter -Werror -I"$(winpath "$tk/include")" -I"$(winpath "$tk/libs/spurs")" \
    "$(winpath "$src")" "$(winpath "$tk/libs/spurs/cellFiber.c")" -o "$(winpath "$exe")"
bindir=$(dirname "$cc")
for d in "$bindir/../x86_64-w64-mingw32/bin" "$bindir"; do
    for f in "$d"/libunwind.dll "$d"/libc++.dll "$d"/libwinpthread-1.dll; do [[ -f "$f" ]] && cp -f "$f" "$out/"; done
done
"$exe"
"$exe" off
