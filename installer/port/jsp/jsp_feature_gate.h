// jsp_feature_gate.h -- when the feature files (Training options and menu, Arcade for 2 Players, the Model Viewer) stay away from a rollback run.
// Pure (no game, no Windows): used by jsp_game.cpp (jsp_session_on, jsp_rollback_capable_run) and feat_model_preview.cpp (enabled), host-tested by
// installer/tools/feature_gate_test.sh.
//
// Upstream's rule (main 0.7.1): the feature files write the game's memory and press buttons from the host's clock, so they do nothing in a
// rollback run (JSP_ROLLBACK set), in a running session (g_ko_track) or on a re-run tick.
// FIX (merge of main into the test line): this line's tester default, the lobby start (NC_NATIVE: JSP_ROLLBACK=1 with no role key), opens its
// sessions only in the game's own Online Battle rooms, so for Training and Arcade, which ask again on every call, the lobby start alone is not a
// rollback run (session_on). The Model Viewer is different (review of the merge, finding 1): it decides ONCE, at the first pad read at boot,
// and changes the menus' heap layout then (make_room), before any session exists; two PCs must not differ in that, and its setting is local-only.
// So it keeps upstream's whole-run rule: off for the whole run when JSP_ROLLBACK is on, lobby start or not (model_viewer_on).
#ifndef JSP_FEATURE_GATE_H
#define JSP_FEATURE_GATE_H

namespace jpfg {

// JSP_ROLLBACK's value: on when set, not empty and not starting with '0' (as decide_env reads it)
inline bool rollback_env_on(const char* v) { return v && *v && v[0] != '0'; }

// Training / Arcade: off in a start-up rollback run (a role key: LISTEN / JOIN / VIA / bench), while a session runs, and on a re-run tick
inline bool session_on(bool rollback_env, bool lobby_start, bool session_running, bool rerun_tick)
{
    return (rollback_env && !lobby_start) || session_running || rerun_tick;
}

// The Model Viewer: its setting (MODEL_PREVIEW, 1 = on) and never in a run with rollback on, the lobby start included
inline bool model_viewer_on(int setting, bool rollback_env) { return setting == 1 && !rollback_env; }

}  // namespace jpfg
#endif
