#!/usr/bin/env bash
# Parity test of the in-game ghost builder (installer/port/jsp/jsp_ghost_build.cpp, lane 3) against the Python builder
# (installer/tools/ghost_build.py build --source pad): for the same recordings and switches the two .jghost files must be BYTE-IDENTICAL.
# Synthetic pad recordings (offline, an online _net side, format 1 and 3, action words a frame late, combos, hits) are made here; the
# peer's _opp side and a CPU-only file must be left out by scan_headers. No game, no GPU: needs Python 3.11+ and g++ or clang++ (C++20).
# CXX=<compiler> picks one. Optional: GHOST_PARITY_RECS=<folder of real recordings> adds a build of those (they stay on this PC: only
# the result line is printed, no file is copied). GHOST_PARITY_CHAR=<id> picks their character (default 39).
#   bash installer/tools/ghost_build_parity_test.sh
set -e
d=$(cd "$(dirname "$0")" && pwd)
t=$(mktemp -d "${TMPDIR:-/tmp}/jsp_ghost_parity_test.XXXXXX")
trap 'rm -rf "$t"' EXIT
py=${PYTHON:-python}
cxx=${CXX:-$(command -v g++ || command -v clang++)}
if [ -n "${JGB_BIN:-}" ]; then cp "$JGB_BIN" "$t/jgb"   # a prebuilt jsp_ghost_build.cpp -DJSP_GHOST_BUILD_MAIN (faster reruns)
else "$cxx" -std=c++20 -O2 -Wall -Wextra ${CXXFLAGS_EXTRA:-} -DJSP_GHOST_BUILD_MAIN -I "$d/../port/jsp" -o "$t/jgb" "$d/../port/jsp/jsp_ghost_build.cpp"; fi
mkdir -p "$t/rec"
"$py" -I - "$t/rec" <<'EOF'
import math, random, sys, os
out = sys.argv[1]
SQ, TRI, CIR, X, R1, R2, L1, L2 = 0x8000, 0x1000, 0x2000, 0x4000, 0x0800, 0x0200, 0x0400, 0x0100
BTN = [0, 0, 0, SQ, SQ, TRI, CIR, R1, X, R1 | CIR, L2, R1 | SQ]
ACT = {0: 0, SQ: 23, TRI: 35, CIR: 88, R1: 60, X: 50, R1 | CIR: 91, L2: 12, R1 | SQ: 92}
AWBIT = {SQ: 4, TRI: 5, CIR: 6, X: 7, R1: 8, R2: 9, L2: 10, L1: 12}
STICKS = [(128, 128), (128, 0), (255, 128), (128, 255), (0, 128), (218, 37), (37, 218), (200, 128)]
def aw_of(b, lx, ly):
    w = 0
    for m, bit in AWBIT.items():
        if b & m: w |= 1 << bit
    x, y = (lx - 128) / 127.5, (ly - 128) / 127.5; s = 0
    if y < -0.5: s |= 1
    if y > 0.5: s |= 2
    if x < -0.5: s |= 4
    if x > 0.5: s |= 8
    if s: s |= 1 << 20
    return w | s
def rec(name, seed, fmt=3, n=2400, slots="39/0/0 -1/-1/-1 17/2/1 -1/-1/-1", extra="", late=1, date="20261130-120000"):
    rnd = random.Random(seed)
    cols = "tick,buttons,lx,ly,rx,ry,connected,timer,vg0,vg1" + "".join(f",f{k}_{c}" for k in range(4) for c in
           ("ok", "x", "y", "z", "yaw", "hp", "hpmax", "hprec", "st", "stmax", "act", "mot"))
    if fmt >= 2: cols += "".join(f",f{k}_aw" for k in range(4))
    if fmt >= 3: cols += ",combo" + "".join(f",f{k}_dmg" for k in range(4))
    h = f"# jsp ghost recording, format {fmt}\n# build {seed:08x}\n# date {date}\n# stage 2\n# time_limit 300\n# local_slot 0\n# slots char/ctl/team: {slots}\n# player 0 Tester_1\n{extra}"
    me = dict(x=0.0, z=-6.0, hp=400000, act=0); op = dict(x=0.0, z=6.0, hp=400000, act=0)
    b, lx, ly, hold, oleft, combo = 0, 128, 128, 0, 0, 0
    lines = [h + cols]; prev_aw = -1
    for t in range(n):
        if hold <= 0:
            b = rnd.choice(BTN); lx, ly = rnd.choice(STICKS); hold = rnd.randint(1, 20)
        hold -= 1
        me["act"] = ACT.get(b, 0) if b else (10 if (lx, ly) != (128, 128) else 0)
        if (lx, ly) != (128, 128): me["x"] += (lx - 128) / 600.0; me["z"] += (ly - 128) / 600.0
        if oleft <= 0: op["act"] = rnd.choice([0, 10, 23, 35, 88, 60, 50]); oleft = rnd.randint(4, 30)
        oleft -= 1
        if op["act"] == 10: op["x"] += rnd.uniform(-0.4, 0.4); op["z"] += rnd.uniform(-0.4, 0.4)
        dmg = [0, -1, 0, -1]
        if b & (SQ | TRI | CIR) and rnd.random() < 0.05: op["hp"] = max(1, op["hp"] - 3000); dmg[2] = 3000; combo += 1
        elif rnd.random() < 0.02: combo = 0
        if op["act"] in (23, 35, 88) and rnd.random() < 0.03: me["hp"] = max(1, me["hp"] - 2500); dmg[0] = 2500; op["act"] = 70
        yaw_me = math.degrees(math.atan2(op["x"] - me["x"], op["z"] - me["z"])) % 360
        row = [t, b, lx, ly, 128, 128, 1, 300 - t // 30, min(7500, 3 * t), min(7500, 2 * t)]
        for k in range(4):
            if k == 0: row += [1, f"{me['x']:.3f}", "0.600", f"{me['z']:.3f}", f"{yaw_me:.1f}", me["hp"], 400000, me["hp"], 100000, 100000, me["act"], 0]
            elif k == 2: row += [1, f"{op['x']:.3f}", f"{0.6 + (2.0 if op['act'] == 50 else 0):.3f}", f"{op['z']:.3f}", f"{(yaw_me + 180) % 360:.1f}", op["hp"], 400000, op["hp"], 100000, 100000, op["act"], 0]
            else: row += [0, 0, 0, 0, 0, 0, 0, 0, 0, 0, -1, -1]
        if fmt >= 2:
            w = aw_of(b, lx, ly)
            row += [prev_aw if late else w, -1, -1, -1]; prev_aw = w
        if fmt >= 3: row += [combo] + dmg
        lines.append(",".join(str(v) for v in row))
    lines += [lines[-1]] * 40   # a still end (trimmed)
    open(os.path.join(out, name), "w", newline="\n").write("\n".join(lines) + "\n")
rec("20261128-100000_39-x-17-x.csv", 1, fmt=3, late=1, date="20261128-100000")
rec("20261128-110000_39-x-17-x.csv", 2, fmt=3, late=0, date="20261128-110000")
rec("20261129-090000_39-x-17-x.csv", 3, fmt=1, date="20261129-090000")
rec("20261129-200000_39-x-17-x_net.csv", 4, fmt=3, slots="39/0/0 -1/-1/-1 17/0/1 -1/-1/-1", extra="# online 1\n", late=0, date="20261129-200000")
rec("20261129-200000_39-x-17-x_opp.csv", 5, fmt=3, slots="39/0/0 -1/-1/-1 17/0/1 -1/-1/-1", extra="# online 1\n# side opponent\n", date="20261129-200000")
rec("20261130-080000_17-x-39-x.csv", 6, fmt=3, slots="17/0/0 -1/-1/-1 39/2/1 -1/-1/-1", date="20261130-080000")
rec("20261130-090000_39-x-17-x.csv", 7, fmt=3, slots="39/2/0 -1/-1/-1 17/2/1 -1/-1/-1", date="20261130-090000")
EOF
pass=0; fail=0
ok() { echo "ok   $1"; pass=$((pass + 1)); }
bad() { echo "FAIL $1"; fail=$((fail + 1)); }
same() {   # same NAME PYFILE CFILE
    if cmp -s "$2" "$3"; then ok "$1: byte-identical ($(wc -c < "$2") bytes)"; else bad "$1: the files differ ($(cmp "$2" "$3" 2>&1 | head -1))"; fi
}
R="$t/rec"
own=("$R/20261128-100000_39-x-17-x.csv" "$R/20261128-110000_39-x-17-x.csv" "$R/20261129-090000_39-x-17-x.csv" "$R/20261129-200000_39-x-17-x_net.csv")
gid=0123456789abcdef0123456789abcdef
T0=1796083200
# 1: four recordings (the last one held out for the check), format 2, built in game
"$py" -I "$d/ghost_build.py" build --char 39 --source pad --alias Tester_1 --format 2 --ghost-id $gid --in-game --created $T0 --out "$t/p1.jghost" "${own[@]}" >/dev/null
"$t/jgb" --char 39 --alias Tester_1 --format 2 --ghost-id $gid --in-game --created $T0 --out "$t/c1.jghost" "${own[@]}" >/dev/null
same "4 recordings, format 2 (idnt, in game), held-out last recording" "$t/p1.jghost" "$t/c1.jghost"
# 2: two recordings (every 5th block of 50 held out), format 1
"$py" -I "$d/ghost_build.py" build --char 39 --source pad --created $T0 --out "$t/p2.jghost" "${own[0]}" "${own[2]}" >/dev/null
"$t/jgb" --char 39 --created $T0 --out "$t/c2.jghost" "${own[0]}" "${own[2]}" >/dev/null
same "2 recordings (format 3 + format 1), format 1 file" "$t/p2.jghost" "$t/c2.jghost"
# 3: no check, no strings, no n-gram; a later version with a parent
par=$(printf 'ab%.0s' $(seq 32))
"$py" -I "$d/ghost_build.py" build --char 39 --source pad --no-eval --no-strings --no-ngram --format 2 --ghost-id $gid --ghost-version 3 --parent $par --avatar-char 7 --avatar-costume 2 --created $T0 --out "$t/p3.jghost" "${own[@]}" >/dev/null
"$t/jgb" --char 39 --no-eval --no-strings --no-ngram --format 2 --ghost-id $gid --ghost-version 3 --parent $par --avatar-char 7 --avatar-costume 2 --created $T0 --out "$t/c3.jghost" "${own[@]}" >/dev/null
same "--no-eval --no-strings --no-ngram, version 3 with a parent, avatar 7:2" "$t/p3.jghost" "$t/c3.jghost"
# 4: the game's path: scan_headers over the whole folder, then build() (own side, this character, sorted by name)
scan=$("$t/jgb" --scan "$R"/*.csv)
echo "$scan" | sed 's/^/     /'
n=$(echo "$scan" | wc -l)
if [ "$n" -eq 5 ] && ! echo "$scan" | grep -q "_opp\|20261130-090000" && echo "$scan" | grep -q "20261130-080000_17-x-39-x.csv day 20261130 char 17"; then ok "scan_headers: the 5 own-side recordings (the online peer's _opp side and a CPU-only fight are left out)"; else bad "scan_headers picked $n files"; fi
echo "$scan" | grep -q "_net.csv day 20261129 char 39 local 0 stage 2 secs 79 online 1 vs_human 1 tag Tester_1" && ok "scan_headers: an online _net side reads (day, length, online, vs human, tag)" || bad "scan_headers: the _net line"
"$t/jgb" --pick --char 39 --alias Tester_1 --ghost-id $gid --created $T0 --out "$t/c4.jghost" "$R"/*.csv >/dev/null
same "build() from scan_headers = ghost_build.py on the sorted own-side files" "$t/p1.jghost" "$t/c4.jghost"
"$t/jgb" --pick --char 6 --alias Tester_1 --ghost-id $gid --created $T0 --out "$t/c5.jghost" "$R"/*.csv >/dev/null && bad "a character with no own-side recordings builds" || ok "a character with no own-side recordings: no file, an error"
[ ! -e "$t/c5.jghost" ] && [ ! -e "$t/c5.jghost.part" ] && ok "nothing written on failure (no .part left)" || bad "a failed build left a file"
# the worker thread: Job builds the same bytes; a cancel keeps the old file and leaves no .part
"$t/jgb" --job --char 39 --alias Tester_1 --ghost-id $gid --created $T0 --out "$t/c6.jghost" "$R"/*.csv > "$t/job.txt" && same "jgb::Job (worker thread) = the same file" "$t/p1.jghost" "$t/c6.jghost" || bad "jgb::Job build"
grep -q "final step 3" "$t/job.txt" && ok "Job: progress ends at step 3 (done)" || bad "Job progress: $(cat "$t/job.txt")"
cp "$t/p2.jghost" "$t/old.jghost"
"$t/jgb" --job --cancel --char 39 --alias Tester_1 --ghost-id $gid --created $T0 --out "$t/old.jghost" "$R"/*.csv 2> "$t/cancel.txt" && bad "a cancelled job reports success" || true
grep -q "cancelled" "$t/cancel.txt" && cmp -s "$t/p2.jghost" "$t/old.jghost" && [ ! -e "$t/old.jghost.part" ] && ok "cancel: the job stops, the old ghost stays, no .part" || bad "cancel: $(cat "$t/cancel.txt")"
"$t/jgb" --cancel --char 39 --out "$t/c7.jghost" "${own[@]}" 2>/dev/null && bad "a cancel before the first file builds" || { [ ! -e "$t/c7.jghost" ] && ok "cancel before the first file: no file"; }
# 5: the Python reader agrees with the C++ file (dump parses it and checks the SHA)
"$py" -I "$d/ghost_build.py" dump "$t/c1.jghost" --top 0 >/dev/null && ok "ghost_build.py dump reads the C++ file" || bad "dump of the C++ file"
# 6: optional, real recordings on this PC (never copied)
if [ -n "${GHOST_PARITY_RECS:-}" ] && [ -d "$GHOST_PARITY_RECS" ]; then
    ch=${GHOST_PARITY_CHAR:-39}
    mapfile -t real < <(find "$GHOST_PARITY_RECS" -name '*.csv' ! -name 'ghost_trace_*' | sort)
    mapfile -t mine < <("$t/jgb" --scan "${real[@]}" | awk -v c="$ch" '$5 == c {print $1}')
    files=(); for b in "${mine[@]}"; do for f in "${real[@]}"; do [ "$(basename "$f")" = "$b" ] && files+=("$f"); done; done
    if [ ${#files[@]} -gt 0 ]; then
        "$py" -I "$d/ghost_build.py" build --char "$ch" --source pad --format 2 --ghost-id $gid --in-game --created $T0 --out "$t/pr.jghost" "${files[@]}" >/dev/null 2>&1
        "$t/jgb" --char "$ch" --format 2 --ghost-id $gid --in-game --created $T0 --out "$t/cr.jghost" "${files[@]}" >/dev/null
        same "real recordings: ${#files[@]} own-side files of character $ch" "$t/pr.jghost" "$t/cr.jghost"
        "$py" -I "$d/ghost_build.py" build --char "$ch" --source pad --created $T0 --out "$t/pr1.jghost" "${files[@]}" >/dev/null 2>&1
        "$t/jgb" --char "$ch" --created $T0 --out "$t/cr1.jghost" "${files[@]}" >/dev/null
        same "real recordings, format 1" "$t/pr1.jghost" "$t/cr1.jghost"
    else echo "note: GHOST_PARITY_RECS has no own-side recordings of character $ch"; fi
else
    echo "note: GHOST_PARITY_RECS not set, the real-recording parity run is skipped"
fi
echo "$([ $fail -eq 0 ] && echo PASS || echo FAIL): $((pass + fail)) checks, $fail failed"
[ $fail -eq 0 ]
