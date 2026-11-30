#!/usr/bin/env bash
# Parity test of the in-game ghost builder (installer/port/jsp/jsp_ghost_build.cpp, lane 3) against the Python builder
# (installer/tools/ghost_build.py build --source pad): for the same recordings and switches the two .jghost files must be BYTE-IDENTICAL.
# Synthetic pad recordings (offline, an online _net side, format 1 and 3, action words a frame late, combos, hits) are made here; the
# peer's _opp side and a CPU-only file must be left out by scan_headers. Edge fixtures (rec/edge): online _net sides, an _opp file given
# by hand, non-pad slots, header-only / 59 / 60 / 300-row files, nan / inf cells and short rows, nan health and bad floats (skipped
# files), several characters, 1 / 2 / 3 / 0 recordings; where both builders refuse, both must and neither may leave a file. A mismatch
# prints the first differing byte and its header field or section (and the first body byte when only the body SHA-256 shows it).
# No game, no GPU: needs Python 3.11+ and g++ or clang++ (C++20). CXX=<compiler> picks one, CXXFLAGS_EXTRA adds flags, JGB_BIN=<exe>
# reuses a prebuilt jsp_ghost_build.cpp -DJSP_GHOST_BUILD_MAIN. Optional: GHOST_PARITY_RECS (or GHOST_PARITY_REAL)=<folder of real
# recordings> adds a build of those (they stay on this PC: only the result line is printed, no file is copied; never commit them).
# GHOST_PARITY_CHAR=<id> picks their character (default 39).
#   bash installer/tools/ghost_build_parity_test.sh
set -e
d=$(cd "$(dirname "$0")" && pwd)
t=$(mktemp -d "${TMPDIR:-/tmp}/jsp_ghost_parity_test.XXXXXX")
trap 'rm -rf "$t"' EXIT
py=${PYTHON:-python}
cxx=${CXX:-$(command -v g++ || command -v clang++ || true)}
[ -n "${JGB_BIN:-}" ] || [ -n "$cxx" ] || { echo "FAIL: no C++ compiler (set CXX=<g++ or clang++>, or JGB_BIN=<a prebuilt one>)"; exit 1; }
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
def rec(name, seed, fmt=3, n=2400, slots="39/0/0 -1/-1/-1 17/2/1 -1/-1/-1", extra="", late=1, date="20261130-120000", sub=None,
        nan=(), poison=None, chop=(), still=40, poke=False):
    # Edge fixtures: nan = ticks whose fighter 0 x and yaw read nan and fighter 2 z reads inf / -inf (the rows still load);
    # poison = (tick, column, text): a cell int() / float() refuse (the whole file is skipped); chop = ticks whose row loses its last
    # column (only that row is skipped); still = rows of the still end; poke = a change at the last tick (no trim); sub = a subfolder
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
        if poke and t == n - 1: row[15] = me["hp"] - 1   # f0_hp
        if t in nan: row[11], row[14], row[37] = "nan", "nan", ("inf" if t % 2 else "-inf")   # f0_x, f0_yaw, f2_z
        if poison and t == poison[0]: row[poison[1]] = poison[2]
        if t in chop: row = row[:-1]
        lines.append(",".join(str(v) for v in row))
    if n: lines += [lines[-1]] * still   # a still end (trimmed)
    dd = os.path.join(out, sub) if sub else out
    os.makedirs(dd, exist_ok=True)
    open(os.path.join(dd, name), "w", newline="\n").write("\n".join(lines) + "\n")
rec("20261128-100000_39-x-17-x.csv", 1, fmt=3, late=1, date="20261128-100000")
rec("20261128-110000_39-x-17-x.csv", 2, fmt=3, late=0, date="20261128-110000")
rec("20261129-090000_39-x-17-x.csv", 3, fmt=1, date="20261129-090000")
rec("20261129-200000_39-x-17-x_net.csv", 4, fmt=3, slots="39/0/0 -1/-1/-1 17/0/1 -1/-1/-1", extra="# online 1\n", late=0, date="20261129-200000")
rec("20261129-200000_39-x-17-x_opp.csv", 5, fmt=3, slots="39/0/0 -1/-1/-1 17/0/1 -1/-1/-1", extra="# online 1\n# side opponent\n", date="20261129-200000")
rec("20261130-080000_17-x-39-x.csv", 6, fmt=3, slots="17/0/0 -1/-1/-1 39/2/1 -1/-1/-1", date="20261130-080000")
rec("20261130-090000_39-x-17-x.csv", 7, fmt=3, slots="39/2/0 -1/-1/-1 17/2/1 -1/-1/-1", date="20261130-090000")
# edge fixtures (rec/edge): online sides, non-pad slots, short / empty files, NaN and bad cells, several characters
NET = "39/0/0 -1/-1/-1 17/0/1 -1/-1/-1"
E = dict(sub="edge")
rec("20261201-100000_39-x-17-x_net.csv", 11, slots=NET, extra="# online 1\n", late=1, date="20261201-100000", **E)
rec("20261201-110000_39-x-17-x_net.csv", 12, slots=NET, extra="# online 1\n", late=0, n=900, date="20261201-110000", **E)
rec("20261201-110000_39-x-17-x_opp.csv", 13, slots=NET, extra="# online 1\n# side opponent\n", n=900, date="20261201-110000", **E)
rec("20261201-120000_39-x-17-x.csv", 14, slots="39/2/0 -1/-1/-1 17/2/1 -1/-1/-1", date="20261201-120000", **E)          # CPU vs CPU
rec("20261201-130000_17-x-39-x.csv", 15, slots="17/0/0 -1/-1/-1 39/0/1 -1/-1/-1", date="20261201-130000", **E)          # 39 = 2nd pad
rec("20261201-140000_39-x-17-x.csv", 16, n=0, date="20261201-140000", **E)                                             # header only
rec("20261201-140100_39-x-17-x.csv", 17, n=59, still=0, poke=True, date="20261201-140100", **E)                       # 59 rows
rec("20261201-140200_39-x-17-x.csv", 18, n=60, still=0, poke=True, date="20261201-140200", **E)                       # 60 rows
rec("20261201-140300_39-x-17-x.csv", 19, n=300, date="20261201-140300", **E)                                           # a short fight
rec("20261201-150000_39-x-17-x.csv", 20, nan=set(range(400, 406)) | {900, 1501}, chop=(700, 701), date="20261201-150000", **E)
rec("20261201-150100_39-x-17-x.csv", 21, poison=(300, 15, "nan"), date="20261201-150100", **E)                       # nan health
rec("20261201-150200_39-x-17-x.csv", 22, poison=(300, 11, "1.2.3"), date="20261201-150200", **E)                     # bad float
rec("20261201-160000_39-17-17-22.csv", 23, slots="39/0/0 39/2/0 17/2/1 22/2/1", date="20261201-160000", **E)         # 2v2, 39 twice
rec("20261201-170000_17-x-39-x.csv", 24, slots="17/0/0 -1/-1/-1 39/2/1 -1/-1/-1", date="20261201-170000", **E)
rec("20261201-180000_39-x-17-x.csv", 25, fmt=1, n=1500, date="20261201-180000", **E)
EOF
pass=0; fail=0
ok() { echo "ok   $1"; pass=$((pass + 1)); }
bad() { echo "FAIL $1"; fail=$((fail + 1)); }
# where PYFILE CFILE: the first differing byte and the part of the .jghost it falls in (a header field, or a section + offset)
cat > "$t/where.py" <<'EOF'
import struct, sys
a, b = (open(p, "rb").read() for p in sys.argv[1:3])
i = next((k for k in range(min(len(a), len(b))) if a[k] != b[k]), min(len(a), len(b)))
HF = [(0, "magic"), (8, "version"), (10, "header size"), (12, "gameplay id"), (16, "schema id"), (20, "mask"), (22, "char"), (24, "costume"),
      (26, "opponent"), (28, "level"), (29, "flags"), (30, "reserved"), (32, "alias"), (64, "created"), (72, "matches"), (76, "ticks"),
      (80, "body size"), (84, "body sha256"), (116, "build"), (120, "reserved")]
def part(d, i):
    if i >= len(d): return "end of file"
    if i < 160: return "header " + [n for o, n in HF if o <= i][-1]
    body, j = d[160:], i - 160
    if len(body) < 4: return "body"
    n = struct.unpack_from("<H", body, 0)[0]
    if j < 4: return "section count"
    if j < 4 + 12 * n: return f"section table entry {(j - 4) // 12}"
    for e in range(n):
        if 4 + 12 * e + 12 > len(body): break
        tag, off, size = struct.unpack_from("<4sII", body, 4 + 12 * e)
        if off <= j < off + size: return f"section {tag.decode(errors='replace')} +{j - off} of {size}"
    return "past the sections"
msg = f"first difference at byte {i} (0x{i:x}): python {part(a, i)}, C++ {part(b, i)}"
if 84 <= i < 116:   # the body SHA-256 differs whenever the body does: name the first body byte that differs too
    k = next((k for k in range(160, min(len(a), len(b))) if a[k] != b[k]), min(len(a), len(b)))
    msg += f"; first body difference at byte {k} (0x{k:x}): python {part(a, k)}, C++ {part(b, k)}"
print(msg + f"; sizes {len(a)} / {len(b)}")
EOF
same() {   # same NAME PYFILE CFILE
    if [ ! -e "$2" ] || [ ! -e "$3" ]; then bad "$1: a file is missing (python $([ -e "$2" ] && echo made || echo none), C++ $([ -e "$3" ] && echo made || echo none))"
    elif cmp -s "$2" "$3"; then ok "$1: byte-identical ($(wc -c < "$2") bytes)"; else bad "$1: $("$py" -I "$t/where.py" "$2" "$3")"; fi
}
# pair NAME TAG [build switches --] RECORDINGS...: ghost_build.py build --source pad and the C++ builder with the same switches and files
# (format 2 in game unless the switches say otherwise), then same. Both may refuse (no recordings / no decisions): then both must, and
# neither may leave a file or a .part.
pair() {
    local name=$1 tag=$2; shift 2
    local sw=(--format 2 --ghost-id $gid --in-game --created $T0)
    if [ "$1" = "--sw" ]; then sw=(); shift; while [ "$1" != "--" ]; do sw+=("$1"); shift; done; shift; fi
    local pe=0 ce=0
    "$py" -I "$d/ghost_build.py" build --source pad "${sw[@]}" --out "$t/p_$tag.jghost" "$@" > "$t/p_$tag.txt" 2>&1 || pe=$?
    "$t/jgb" "${sw[@]}" --out "$t/c_$tag.jghost" "$@" > "$t/c_$tag.txt" 2>&1 || ce=$?
    if [ $pe -ne 0 ] && [ $ce -ne 0 ]; then
        if [ ! -e "$t/p_$tag.jghost" ] && [ ! -e "$t/c_$tag.jghost" ] && [ ! -e "$t/c_$tag.jghost.part" ]; then ok "$name: both refuse ($(tail -1 "$t/p_$tag.txt" | cut -c1-60)), no file"
        else bad "$name: both refuse but a file was left"; fi
    elif [ $pe -ne 0 ] || [ $ce -ne 0 ]; then bad "$name: python exit $pe, C++ exit $ce ($(tail -1 "$t/p_$tag.txt" | cut -c1-80) / $(tail -1 "$t/c_$tag.txt" | cut -c1-80))"
    else same "$name" "$t/p_$tag.jghost" "$t/c_$tag.jghost"; fi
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
# 6: edge fixtures (rec/edge)
X="$R/edge"
net1="$X/20261201-100000_39-x-17-x_net.csv"; net2="$X/20261201-110000_39-x-17-x_net.csv"; opp="$X/20261201-110000_39-x-17-x_opp.csv"
cpu="$X/20261201-120000_39-x-17-x.csv"; pad2="$X/20261201-130000_17-x-39-x.csv"; empty="$X/20261201-140000_39-x-17-x.csv"
r59="$X/20261201-140100_39-x-17-x.csv"; r60="$X/20261201-140200_39-x-17-x.csv"; r300="$X/20261201-140300_39-x-17-x.csv"
nanf="$X/20261201-150000_39-x-17-x.csv"; nanhp="$X/20261201-150100_39-x-17-x.csv"; badf="$X/20261201-150200_39-x-17-x.csv"
duo="$X/20261201-160000_39-17-17-22.csv"; m17="$X/20261201-170000_17-x-39-x.csv"; f1="$X/20261201-180000_39-x-17-x.csv"
# online: the _net own side (action words read with a -1/0/+1 shift), alone and with an offline file
pair "online _net own sides (2 files, action words late and on time)" net --char 39 "$net1" "$net2"
pair "online _net + an offline format 1 file, format 1" netf1 --sw --created $T0 -- --char 39 "$net1" "$f1"
# the peer's _opp side: scan_headers leaves it out; given by hand both builders use it and set the idnt opponent-side flag
pair "an _opp file given by hand (idnt opponent-side flag)" opp --char 39 "$net2" "$opp"
"$py" -I - "$t/c_opp.jghost" <<'EOF' && ok "the _opp build's idnt carries the opponent-side flag (16)" || bad "the _opp build's idnt flag"
import struct, sys
d = open(sys.argv[1], "rb").read(); b = d[160:]; n = struct.unpack_from("<H", b, 0)[0]
for e in range(n):
    tag, off, size = struct.unpack_from("<4sII", b, 4 + 12 * e)
    if tag == b"idnt": sys.exit(0 if b[off + 64] & 16 else 1)   # u8 flags at +64 (I_OPPONENT_SIDE = 16)
sys.exit(1)
EOF
# not a pad: a CPU-only fight, the character on a local 2nd pad (not the recorded slot)
pair "a CPU-only fight alone" cpuonly --char 39 "$cpu"
pair "the character only on a 2nd local pad" pad2only --char 39 "$pad2"
pair "non-pad files mixed with an own fight" nonpad --char 39 "$cpu" "$pad2" "$r300" "$m17"
# short and empty: a header-only file and 59 rows are skipped (under 60), 60 rows load
pair "header only + 59 rows alone" shortonly --char 39 "$empty" "$r59"
pair "header only, 59, 60 and 300 rows" short --char 39 "$empty" "$r59" "$r60" "$r300"
pair "60 rows alone (one recording, a handful of decisions)" r60 --char 39 "$r60"
pair "a 300-row fight alone, format 1, no check" r300 --sw --created $T0 --no-eval -- --char 39 "$r300"
# NaN: nan / inf / -inf floats load (rows kept), a short row is dropped; nan health or a bad float skips the whole file
pair "nan / inf positions and short rows" nan --char 39 "$nanf"
pair "nan health and a bad float are skipped files" nanskip --char 39 "$nanhp" "$badf" "$r300"
pair "the same without the bad files" nanskip0 --char 39 "$r300"
cmp -s "$t/c_nanskip.jghost" "$t/c_nanskip0.jghost" && ok "a skipped file changes nothing (same bytes as without it)" || bad "the skipped files changed the C++ ghost"
pair "only bad files" nanonly --char 39 "$nanhp" "$badf" "$empty"
# several characters: only the chosen one; a 2v2 with the character twice (the CPU partner is not learnt)
pair "several characters, 39" multi39 --char 39 "$duo" "$m17" "$pad2" "$r300"
pair "several characters, 17" multi17 --char 17 "$duo" "$m17" "$pad2" "$r300"
pair "several characters, 22 (only a CPU slot)" multi22 --char 22 "$duo" "$m17"
# too few: one recording (blocks held out), two, three (the last one held out), none of this character
pair "one recording" one --char 39 "$duo"
pair "two recordings" two --char 39 "$duo" "$r300"
pair "three recordings (the last held out)" three --char 39 "$duo" "$r300" "$net1"
pair "no recording of this character" none --char 6 "$duo" "$r300"
# the game's path over the edge folder: scan_headers, then build() = ghost_build.py on the files it picked
escan=$("$t/jgb" --scan "$X"/*.csv)
echo "$escan" | grep -q "_opp\|20261201-120000" && bad "scan_headers kept the _opp side or the CPU-only fight" || ok "scan_headers over the edge folder: no _opp side, no CPU-only fight"
mapfile -t epick < <(echo "$escan" | awk '$5 == 39 {print $1}' | sort)
efiles=(); for b in "${epick[@]}"; do efiles+=("$X/$b"); done
"$py" -I "$d/ghost_build.py" build --source pad --char 39 --alias Tester_1 --format 2 --ghost-id $gid --in-game --created $T0 --out "$t/pe.jghost" "${efiles[@]}" >/dev/null 2>&1 || true
"$t/jgb" --pick --char 39 --alias Tester_1 --ghost-id $gid --created $T0 --out "$t/ce.jghost" "$X"/*.csv >/dev/null 2>&1 || true
same "build() over the edge folder (${#efiles[@]} picked) = ghost_build.py on the same files" "$t/pe.jghost" "$t/ce.jghost"
# 7: optional, real recordings on this PC (never copied). GHOST_PARITY_REAL is the same as GHOST_PARITY_RECS.
GHOST_PARITY_RECS=${GHOST_PARITY_RECS:-${GHOST_PARITY_REAL:-}}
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
