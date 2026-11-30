#!/usr/bin/env bash
# Host test of the disc-locked HD texture pack (HD textures P3; no game, no GPU, no game data): installer/tools/hdpak_test.cpp checks
# the CNG crypto against published vectors (SHA-256, HMAC RFC 4231, HKDF RFC 5869, AES-256-GCM spec case 16) and the GCM nonces;
# then tools/hdtex/build_pack.py builds synthetic packs from fake DDS files and a fake disc, and the reader of
# installer/port/jsp/jsp_hdpak.h opens them: the right disc, a disc with one changed byte, a file of another size, a missing file,
# a missing region, truncated and missing volumes, damaged header / index / blob, two regions, no pack, and no bcrypt.dll.
# It also compiles installer/launcher/launcher.c (the reader as C) and, given LAUNCHER (or the one it just built), checks
# `jsp-launcher.exe --hdtex-status` on a scratch install.
# Windows only (CNG): on posix it says SKIP and passes. The pack part needs Python with the `cryptography` package; without it that
# part says SKIP (the vector checks still run).
#   bash installer/tools/hdpak_test.sh [SCRATCH_DIR] [LAUNCHER_EXE]
set -euo pipefail
d=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$d/../.." && pwd)
case "$(uname -s)" in MINGW*|MSYS*|CYGWIN*) ;; *) echo "SKIP hdpak_test: Windows only (CNG)"; exit 0;; esac
out="${1:-}"
if [[ -z "$out" ]]; then out=$(mktemp -d "${TMPDIR:-/tmp}/jsp_hdpak_test.XXXXXX"); trap 'rm -rf "$out"' EXIT; fi
mkdir -p "$out"
cxx="${MINGW_CXX:-$(command -v x86_64-w64-mingw32-clang++ || command -v x86_64-w64-mingw32-g++ || true)}"
cc="${MINGW_CC:-$(command -v x86_64-w64-mingw32-clang || command -v x86_64-w64-mingw32-gcc || true)}"
if [[ -z "$cxx" && -n "$cc" ]]; then b="${cc%.exe}"; cxx="${b%clang}clang++"  # MINGW_CC may end in clang.exe
    [[ -x "$cxx" || -x "$cxx.exe" ]] || cxx=""; fi
if [[ -z "$cxx" || -z "$cc" ]]; then
    [[ "${CI:-}" == 1 || "${CI:-}" == true ]] && { echo "no Windows C/C++ compiler (set MINGW_CC / MINGW_CXX)" >&2; exit 2; }
    echo "SKIP hdpak_test: no Windows C/C++ compiler (set MINGW_CC / MINGW_CXX)"; exit 0
fi
exe="$out/hdpak_test.exe"
"$cxx" -std=c++20 -O1 -Wall -Wextra -Werror -static "$d/hdpak_test.cpp" -o "$exe"
# the reader as C, inside the launcher (the launcher's own build line, warnings on)
"$cc" -std=gnu17 -O2 -Wall -Werror -mwindows -s "$root/installer/launcher/launcher.c" -o "$out/jsp-launcher.exe"
timeout 120 "$exe" vectors
py=""
for c in "${PYTHON:-}" python python3; do
    [[ -n "$c" ]] && command -v "$c" >/dev/null 2>&1 && "$c" -c "import cryptography.hazmat.primitives.ciphers.aead" 2>/dev/null && { py=$(command -v "$c"); break; }
done
if [[ -z "$py" ]]; then echo "SKIP hdpak_test packs: no Python with the cryptography package (the vector checks passed)"; exit 0; fi
sc="$(cygpath -w "$out")\\s"
timeout 300 "$exe" packs "$sc" "$(cygpath -w "$py")" "$(cygpath -w "$root/tools/hdtex/build_pack.py")"
timeout 60 "$exe" nocrypto "$sc"
# jsp-launcher.exe --hdtex-status on a scratch install: <install>\paths.txt, <install>\hdtex\
la="${2:-$out/jsp-launcher.exe}"
inst="$out/inst"; mkdir -p "$inst/hdtex" "$inst/game/run"
cp -f "$la" "$inst/jsp-launcher.exe"
printf 'PS3_VFS_ROOT=%s\\disc_us\\\nEXE=jsp.exe\n' "$sc" > "$inst/paths.txt"
st=$("$inst/jsp-launcher.exe" --hdtex-status | tr -d '\r' || true)
echo "  no pack: $st"; [[ "$st" == "HD textures: not installed" ]] || { echo "FAIL launcher status (no pack): $st"; exit 1; }
cp -f "$out/s/pack/"*.pak.* "$inst/hdtex/"
st=$("$inst/jsp-launcher.exe" --hdtex-status | tr -d '\r' || true)
echo "  pack: $st"; [[ "$st" == "HD textures: on (pack 1.2.3, 2x+4x, 5 textures, disc BLUS31519)" ]] || { echo "FAIL launcher status (pack): $st"; exit 1; }
st=$("$inst/jsp-launcher.exe" --hdtex-status --disc "$sc\\disc_wrong" | tr -d '\r' || true)
echo "  other disc: $st"; [[ "$st" == "HD textures: disc not matched (BLUS31519): original textures"* ]] || { echo "FAIL launcher status (wrong disc): $st"; exit 1; }
printf 'HD_TEXTURES=0\n' > "$inst/play_settings.txt"
st=$("$inst/jsp-launcher.exe" --hdtex-status | tr -d '\r' || true)
echo "  box off: $st"; [[ "$st" == "HD textures: off"* ]] || { echo "FAIL launcher status (off): $st"; exit 1; }
echo "hdpak_test: launcher --hdtex-status 4/4 passed"
