#!/usr/bin/env bash
# Host test of toolkit patch 7995 (HD texture dump and replacement, P1; no game, no GPU): the toolkit's
# libs/video/tests/test_texpack.c checks the texture key (XXH64 against published vectors; same bytes at another address =
# same key), the key file names, the skip rules (cube, data formats, movie planes, blank images), the dynamic-location filter,
# the DDS reader (RGBA8/BGRA8/R8/RG8/BC1/BC3/BC7, mips, rejects) and the dump writer's header; on Windows also the loader
# thread on a scratch replacement folder and the dump writer thread (file + dump.csv row); with patch 7996 also the HD texture
# pack path (a fake provider: the wait for the disc check, two loaders, RAM cache eviction and reload, a damaged blob, a pack
# that did not open).
# On Windows (Git bash) it builds with MINGW_CC (llvm-mingw's x86_64-w64-mingw32-clang), else x86_64-w64-mingw32-gcc or -clang on
# PATH; with none it says SKIP and passes, unless CI=1. On posix the pure parts run with cc (or $CC).
#   bash installer/tools/hdtex_texpack_test.sh TOOLKIT_DIR [SCRATCH_DIR]      (TOOLKIT_DIR: installer/tools/export_toolkit.py --out DIR)
set -euo pipefail
tk="${1:?usage: hdtex_texpack_test.sh TOOLKIT_DIR [SCRATCH_DIR]}"
src="$tk/libs/video/tests/test_texpack.c"
[[ -f "$src" ]] || { echo "no $src (is the toolkit exported with patch 7995?)" >&2; exit 3; }
out="${2:-}"
if [[ -z "$out" ]]; then out=$(mktemp -d "${TMPDIR:-/tmp}/jsp_texpack_test.XXXXXX"); trap 'rm -rf "$out"' EXIT; fi
mkdir -p "$out"
case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*)
        cc="${MINGW_CC:-$(command -v x86_64-w64-mingw32-gcc || command -v x86_64-w64-mingw32-clang || true)}"
        if [[ -z "$cc" ]]; then
            [[ "${CI:-}" == 1 ]] && { echo "no Windows C compiler (set MINGW_CC)" >&2; exit 2; }
            echo "SKIP hdtex_texpack_test: no Windows C compiler (set MINGW_CC)"; exit 0
        fi
        exe="$out/test_texpack.exe"
        (cd "$tk" && "$cc" -std=gnu17 -O1 -UNDEBUG -Wall -Wextra -Werror -Ilibs/video libs/video/tests/test_texpack.c -o "$exe")
        bindir=$(dirname "$cc")
        for d in "$bindir/../x86_64-w64-mingw32/bin" "$bindir"; do
            for f in "$d"/libunwind.dll "$d"/libc++.dll "$d"/libwinpthread-1.dll; do [[ -f "$f" ]] && cp -f "$f" "$out/"; done
        done
        timeout 120 "$exe" "$(cygpath -w "$out")\\scratch"
        # toolkit patch 7996 (the HD texture pack provider and RAM cache): one mode per process (the switches are read once)
        if grep -q "deadpack" "$src"; then
            timeout 120 "$exe" "$(cygpath -w "$out")\\scratch7996" provider
            timeout 120 "$exe" "$(cygpath -w "$out")\\scratch7996" deadpack
        fi
        ;;
    *)
        cc="${CC:-$(command -v cc || command -v gcc || command -v clang)}"
        (cd "$tk" && "$cc" -std=gnu17 -O1 -UNDEBUG -Wall -Wextra -Werror -Ilibs/video libs/video/tests/test_texpack.c -o "$out/test_texpack")
        timeout 120 "$out/test_texpack"
        ;;
esac
