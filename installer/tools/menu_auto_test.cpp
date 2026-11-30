// Host test of JSP_MENU_AUTO (installer/port/jsp/jsp_menu_auto.h): default off, exactly "1" turns the after-match presses on, off clears every one,
// and the key is local-only in the settings registry (jsp_session_registry.h). No game, no GPU.
#include "../port/jsp/jsp_menu_auto.h"
#include "../port/jsp/jsp_session_registry.h"
#include <cstdio>
#include <cstring>

static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

int main()
{
    // the switch: off unless exactly "1"
    CHECK(!jma::kDefault && std::strcmp(jma::kKey, "JSP_MENU_AUTO") == 0);
    CHECK(!jma::on(nullptr) && !jma::on("") && !jma::on("0") && !jma::on("yes") && !jma::on("10") && !jma::on("1 ") && !jma::on("true"));
    CHECK(jma::on("1"));
    // off (the default): no press at all, whatever the per-press keys say
    for (int s = 0; s <= 1; s++) for (int h = 0; h <= 1; h++) for (int j = 0; j <= 2; j++) {
        const jma::Presses p = jma::presses(false, s, h, j);
        CHECK(p.skip == 0 && p.host_start == 0 && p.join_ready == 0 && !p.box);
    }
    // on: test15's presses, tuned by the per-press keys as before (defaults 1, 1, 2)
    { const jma::Presses p = jma::presses(true, 1, 1, 2); CHECK(p.skip == 1 && p.host_start == 1 && p.join_ready == 2 && p.box); }
    { const jma::Presses p = jma::presses(true, 0, 1, 0); CHECK(p.skip == 0 && p.host_start == 1 && p.join_ready == 0 && p.box); }
    // review M1 / M2: the texts the players read when they press themselves, in the drive's own band
    CHECK(std::strcmp(jma::to_room_tail(1), ": back to the room...") == 0 && std::strcmp(jma::to_room_tail(0), ": press Cross to go back to the room") == 0);
    CHECK(jma::host_ready_by_hand(0, true, true, true, false));
    CHECK(!jma::host_ready_by_hand(1, true, true, true, false) && !jma::host_ready_by_hand(0, false, true, true, false) && !jma::host_ready_by_hand(0, true, false, true, false)
          && !jma::host_ready_by_hand(0, true, true, false, false) && !jma::host_ready_by_hand(0, true, true, true, true));
    { const jma::Presses p = jma::presses(false, 1, 1, 2); CHECK(std::strcmp(jma::to_room_tail(p.skip), ": press Cross to go back to the room") == 0 && jma::host_ready_by_hand(p.host_start, true, true, true, false)); }
    { const jma::Presses p = jma::presses(true, 1, 1, 2); CHECK(std::strcmp(jma::to_room_tail(p.skip), ": back to the room...") == 0 && !jma::host_ready_by_hand(p.host_start, true, true, true, false)); }
    // local only: no peer reads it, it is never a synchronized field
    CHECK(jpsm::is_local_only("JSP_MENU_AUTO"));
    if (fails) { std::printf("menu_auto_test: %d failure(s)\n", fails); return 1; }
    std::printf("menu_auto_test: all passed\n");
    return 0;
}
