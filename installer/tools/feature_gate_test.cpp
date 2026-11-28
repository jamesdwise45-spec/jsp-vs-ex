// Host test of installer/port/jsp/jsp_feature_gate.h: when Training, Arcade for 2 Players and the Model Viewer stay away from rollback. No game, no GPU.
#include "../port/jsp/jsp_feature_gate.h"
#include <cstdio>
static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
using namespace jpfg;

int main()
{
    // JSP_ROLLBACK as decide_env reads it
    CHECK(!rollback_env_on(nullptr) && !rollback_env_on("") && !rollback_env_on("0") && !rollback_env_on("00"));
    CHECK(rollback_env_on("1") && rollback_env_on("yes"));

    // Training / Arcade: the lobby start alone is not a rollback run; a start-up role is, for the whole run
    CHECK(!session_on(false, false, false, false));   // offline
    CHECK(!session_on(true, true, false, false));     // the lobby start (NC_NATIVE), no session running: Training works
    CHECK(session_on(true, false, false, false));     // a start-up role (LISTEN / JOIN / VIA / bench): off for the run
    CHECK(session_on(true, true, true, false));       // the lobby start with a session running (g_ko_track)
    CHECK(session_on(true, true, false, true));       // a re-run tick
    CHECK(session_on(false, false, true, false) && session_on(false, false, false, true));

    // the Model Viewer (review finding 1): off for the WHOLE run when rollback is on, lobby start included (it decides once, at boot)
    CHECK(model_viewer_on(1, false));
    CHECK(!model_viewer_on(1, true));                 // a lobby run: off even before any session
    CHECK(!model_viewer_on(0, false) && !model_viewer_on(2, false) && !model_viewer_on(0, true));
    // the difference the review found: the lobby start with no session has Training on but the viewer off
    CHECK(!session_on(true, true, false, false) && !model_viewer_on(1, true));

    if (fails) { std::printf("feature_gate_test: %d failure(s)\n", fails); return 1; }
    std::printf("feature_gate_test: all checks passed\n");
    return 0;
}
