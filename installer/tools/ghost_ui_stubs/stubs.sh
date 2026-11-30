# Sourced by ghost_ui_test.sh. ghost_ui_tree <port folder> <temp folder> builds, in the temp folder, the header tree the merged branch will
# have, and prints its -I flag:
#   - every header of the port folder (this branch: lane 5's own files and everything else as it is here), then
#   - each lane 1-4 header that is not in the port folder yet, from that lane's branch when this checkout has it (git show; lane 2's
#     jsp_ghost_core.h comes with its jsp_ghost_tune.h, as they include each other), else the test-only stub of the frozen L.2 signatures
#     (installer/tools/ghost_ui_stubs/*.h.in; lane 2's tune has none: its shared weights are needed for real). GHOST_UI_NO_FETCH=1 uses the stubs only.
# Nothing is written into the checkout.
ghost_ui_tree() {
    local port="$1" dst="$2" here
    here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
    cp "$port"/*.h "$dst"/
    for p in tune:jsp_ghost_tune.h:feat/ghost-cc-L2 stats:jsp_ghost_stats.h:feat/ghost-advice advice:jsp_ghost_advice.h:feat/ghost-advice \
             profile:jsp_ghost_profile.h:feat/ghost-cc-L3 reclist:jsp_ghost_reclist.h:feat/ghost-cc-L3 build:jsp_ghost_build.h:feat/ghost-cc-L3 \
             drill:jsp_ghost_drill.h:feat/ghost-cc-L4; do
        local s="${p%%:*}" rest="${p#*:}"; local r="${rest%%:*}" br="${rest#*:}"
        [ -f "$port/$r" ] && continue
        if [ "${GHOST_UI_NO_FETCH:-0}" != 1 ] && git -C "$port" show "$br:installer/port/jsp/$r" > "$dst/$r" 2>/dev/null && [ -s "$dst/$r" ]; then
            echo "lane header: $r from $br ($(git -C "$port" rev-parse --short "$br"))" >&2
            if [ "$r" = jsp_ghost_tune.h ]; then git -C "$port" show "$br:installer/port/jsp/jsp_ghost_core.h" > "$dst/jsp_ghost_core.h"; echo "lane header: jsp_ghost_core.h from $br" >&2; fi
        else
            if [ ! -f "$here/$s.h.in" ]; then echo "missing: $r (needed from $br; no stub: the real one is required)" >&2; return 1; fi
            cp "$here/$s.h.in" "$dst/$r"; echo "stub: $r (not on $br yet)" >&2
        fi
    done
    echo "-I$dst"
}
