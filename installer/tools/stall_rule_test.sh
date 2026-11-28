#!/usr/bin/env bash
# Host test of the rollback frame clock's lost-flip rule (installer/port/jsp/jsp_stall_rule.h). No game, no GPU: needs only g++ (C++20).
#   bash installer/tools/stall_rule_test.sh
set -e
d=$(cd "$(dirname "$0")" && pwd)
out=$(mktemp "${TMPDIR:-/tmp}/jsp_stall_rule_test.XXXXXX")
trap 'rm -f "$out"' EXIT
g++ -std=c++20 -O2 -Wall -Wextra -I "$d/../port/jsp" -o "$out" "$d/stall_rule_test.cpp"
"$out"
# FIX (review of the upstream merge): the rule is wired up in jsp_net_game.cpp: pump_tick asks it and calls the handshake directly (it runs under the
# pump mutex, which send_failure_cancel takes), start_session clears the per-match flag, and the boundary's stall end sends only when nobody did.
g="$d/../port/jsp/jsp_net_game.cpp"
body=$(awk '/^void pump_tick\(uint64_t t\)/{p=1} p{print} p&&/^}/{exit}' "$g")
grep -q 'jsr::stall_cancel_due(' <<<"$body" || { echo "FAIL: pump_tick does not ask jsr::stall_cancel_due"; exit 1; }
grep -q 'g.stall_told.exchange(true)' <<<"$body" || { echo "FAIL: pump_tick does not set stall_told"; exit 1; }
if grep -q 'send_failure_cancel' <<<"$body"; then echo "FAIL: pump_tick calls send_failure_cancel (it takes the pump mutex this tick already holds)"; exit 1; fi
grep -q 'g.stall_told = false;' "$g" || { echo "FAIL: start_session does not clear stall_told"; exit 1; }
grep -q 'if (!g.stall_told.exchange(true)) send_failure_cancel();' "$g" || { echo "FAIL: the boundary's stall end does not check stall_told"; exit 1; }
echo "stall_rule_test: jsp_net_game.cpp wiring ok"
