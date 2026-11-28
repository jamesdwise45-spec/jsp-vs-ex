#!/usr/bin/env bash
# Host test of toolkit patch 7943 (no game, no server, no sockets: psnr and sysutil stubbed; needs a C compiler and the patched toolkit):
# installer/tools/np_room_tag_test.c compiles the toolkit's real libs/network/sceNpMatching2.c and checks the port's room tag (only appended,
# last, after the title's SDK attributes, never in guest memory, one per room, a former owner's replaced) and the port's own room list
# (its own reply, 2 s apart, one in flight; the title's search answer and the join target unchanged), plus on_search's 32-byte entry bound.
# It sleeps about 4 s (the 2 s refresh spacing is real time).
# On Windows (Git bash) it builds with MINGW_CC (e.g. llvm-mingw's x86_64-w64-mingw32-clang), else x86_64-w64-mingw32-gcc or -clang
# on PATH; with none it says SKIP and passes, unless CI=1. Elsewhere it builds with cc (or $CC).
#   bash installer/tools/np_room_tag_test.sh TOOLKIT_DIR [SCRATCH_DIR]      (TOOLKIT_DIR: installer/tools/export_toolkit.py --out DIR)
set -euo pipefail
tk="${1:?usage: np_room_tag_test.sh TOOLKIT_DIR [SCRATCH_DIR]}"
d=$(cd "$(dirname "$0")" && pwd)
src="$d/np_room_tag_test.c"
[[ -f "$tk/libs/network/sceNpMatching2.c" ]] || { echo "no $tk/libs/network/sceNpMatching2.c (is the toolkit exported?)" >&2; exit 3; }
grep -q ps3_np_matching2_list_rooms "$tk/libs/network/sceNpMatching2.c" || { echo "$tk/libs/network/sceNpMatching2.c has no ps3_np_matching2_list_rooms (is patch 7943 applied?)" >&2; exit 3; }
out="${2:-}"
if [[ -z "$out" ]]; then out=$(mktemp -d "${TMPDIR:-/tmp}/jsp_np_room_tag_test.XXXXXX"); trap 'rm -rf "$out"' EXIT; fi
mkdir -p "$out"
case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*)
        cc="${MINGW_CC:-$(command -v x86_64-w64-mingw32-gcc || command -v x86_64-w64-mingw32-clang || true)}"
        if [[ -z "$cc" ]]; then
            [[ "${CI:-}" == 1 ]] && { echo "no Windows C compiler (set MINGW_CC)" >&2; exit 2; }
            echo "SKIP np_room_tag_test: no Windows C compiler (set MINGW_CC)"; exit 0
        fi
        exe="$out/np_room_tag_test.exe"
        (cd "$tk" && "$cc" -std=gnu17 -O1 -UNDEBUG -Wall -I. -Iinclude "$src" libs/network/psnr/psnr.c -lws2_32 -o "$exe")
        bindir=$(dirname "$cc")
        for dd in "$bindir/../x86_64-w64-mingw32/bin" "$bindir"; do
            for f in "$dd"/libunwind.dll "$dd"/libc++.dll "$dd"/libwinpthread-1.dll; do [[ -f "$f" ]] && cp -f "$f" "$out/"; done
        done
        log=$(timeout 60 "$exe")
        ;;
    *)
        cc="${CC:-$(command -v cc || command -v gcc || command -v clang)}"
        (cd "$tk" && "$cc" -std=gnu17 -O1 -UNDEBUG -Wall -I. -Iinclude "$src" libs/network/psnr/psnr.c -pthread -o "$out/np_room_tag_test")
        log=$(timeout 60 "$out/np_room_tag_test")
        ;;
esac
printf '%s\n' "$log"
grep -q 'np_room_tag_test: all passed' <<<"$log"
echo "np_room_tag_test: ok"
