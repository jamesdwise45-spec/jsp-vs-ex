#!/usr/bin/env bash
# Host test of installer/port/jsp/jsp_feature_gate.h (when the feature files stay away from rollback) and of its use: jsp_game.cpp's jsp_session_on
# and jsp_rollback_capable_run, feat_model_preview.cpp's enabled(). No game, no GPU: needs g++ (C++20).
#   bash installer/tools/feature_gate_test.sh
set -e
d=$(cd "$(dirname "$0")" && pwd)
out=$(mktemp "${TMPDIR:-/tmp}/jsp_feature_gate_test.XXXXXX")
trap 'rm -f "$out"' EXIT
g++ -std=c++20 -O2 -Wall -Wextra -Werror -I "$d/../port/jsp" -o "$out" "$d/feature_gate_test.cpp"
"$out"
j="$d/../port/jsp"
grep -q 'jpfg::session_on(' "$j/jsp_game.cpp" || { echo "FAIL: jsp_session_on does not use jpfg::session_on"; exit 1; }
grep -q 'jpfg::model_viewer_on(' "$j/jsp_game.cpp" || { echo "FAIL: jsp_game.cpp does not decide the Model Viewer through jpfg::model_viewer_on"; exit 1; }
# the viewer's switch: through the whole-run rule (jsp_model_viewer_allowed), never through jsp_session_on (the lobby exception)
en=$(grep -E '^bool enabled\(\)' "$j/feat_model_preview.cpp")
grep -q 'jsp_model_viewer_allowed' <<<"$en" || { echo "FAIL: feat_model_preview.cpp enabled() does not ask jsp_model_viewer_allowed: $en"; exit 1; }
if grep -q 'jsp_session_on' <<<"$en"; then echo "FAIL: feat_model_preview.cpp enabled() still asks jsp_session_on (on for a whole lobby run)"; exit 1; fi
echo "feature_gate_test: wiring ok"
