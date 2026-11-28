#!/usr/bin/env bash
# Host test of toolkit patches 7950 and 7952 (runtime/ppu/ps3_lwcond_track.h; no game, no guest): runs the patch's own Windows test,
# runtime/ppu/tests/test_lwcond_track.c, which drives the header the way sys_lwcond_wait / sys_lwcond_signal* call it:
#   - 7950: the signal counter per lwcond and the per-thread wait record (the race of a signal while the waiter sleeps in its poll, stale records,
#     a reader's bump, shared slots only stricter), the 16-entry wake ring, exact counts with 4 signalling and 2 waiting threads, and the CRI event
#     (lock; if !flag wait; flag = 0 / lock; signal; flag = 1) on two threads through ps3_lwc_wait_core, the step order sys_lwcond_wait uses;
#   - 7952 (PS3_LWCOND_WAKE=1): a signal wakes a sleeping waiter at once (not at its timeout), a signal between the entry and the sleep is not
#     lost, no signal returns after the 1 ms timeout, CRI-event handshakes with the waiter asleep at every post, poll against wake.
#   Runs with timeBeginPeriod(1), as the game does.
# Needs a Windows C compiler and a way to run the .exe: MINGW_CC (e.g. llvm-mingw's x86_64-w64-mingw32-clang), else x86_64-w64-mingw32-gcc or
# x86_64-w64-mingw32-clang on PATH. With none it says SKIP and passes, unless CI=1.
#   bash installer/tools/lwcond_track_test.sh TOOLKIT_DIR [SCRATCH_DIR]      (TOOLKIT_DIR: installer/tools/export_toolkit.py --out DIR)
set -euo pipefail
tk="${1:?usage: lwcond_track_test.sh TOOLKIT_DIR [SCRATCH_DIR]}"
src="$tk/runtime/ppu/tests/test_lwcond_track.c"
[[ -f "$src" ]] || { echo "no $src (is patch 7950 applied?)" >&2; exit 3; }
out="${2:-}"
if [[ -z "$out" ]]; then out=$(mktemp -d "${TMPDIR:-/tmp}/jsp_lwcond_track_test.XXXXXX"); trap 'rm -rf "$out"' EXIT; fi
mkdir -p "$out"
cc="${MINGW_CC:-$(command -v x86_64-w64-mingw32-gcc || command -v x86_64-w64-mingw32-clang || true)}"
if [[ -z "$cc" ]]; then
    [[ "${CI:-}" == 1 ]] && { echo "no Windows C compiler (set MINGW_CC)" >&2; exit 2; }
    echo "SKIP lwcond_track_test: no Windows C compiler (set MINGW_CC)"; exit 0
fi
winpath() { if [[ "$cc" == *.exe ]] && command -v wslpath >/dev/null; then wslpath -w "$1"; else printf '%s' "$1"; fi; }
exe="$out/test_lwcond_track.exe"
"$cc" -std=gnu11 -O2 -Wall -Wextra -Werror -I"$(winpath "$tk/include")" "$(winpath "$src")" -lsynchronization -lwinmm -o "$(winpath "$exe")"
bindir=$(dirname "$cc")
for d in "$bindir/../x86_64-w64-mingw32/bin" "$bindir"; do
    for f in "$d"/libunwind.dll "$d"/libc++.dll "$d"/libwinpthread-1.dll; do [[ -f "$f" ]] && cp -f "$f" "$out/"; done
done
"$exe"
