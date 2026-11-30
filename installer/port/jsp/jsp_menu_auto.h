// jsp_menu_auto.h -- ENHANCEMENT (test15 tester request, owner: "a setting, defaulted as off"): JSP_MENU_AUTO, the port's automatic menu presses
// after an online rollback match. OFF by default: the players go through the game's screens and the room themselves. On: as test15 did.
// Header only, no Windows or game calls (installer/tools/menu_auto_test.cpp runs it on the host); jsp_net_game.cpp pick_frame applies it.
//
// What it turns off (jsp_net_game.cpp pick_frame, the after-match drive of JSP_ROLLBACK_PICK=1):
//   - the auto-skip: Cross every 700 ms from the end screens to the room after Fight again / Re-select (JSP_PICK_SKIP);
//   - the host's start: Cross ("Go to battle") every 2.5 s once every PC is in the room and the picks are agreed (JSP_PICK_HOST_START);
//   - the joiner's Ready Cross in the room (JSP_PICK_JOIN_READY);
//   - the notice-box Cross: one Cross a second on a box over the room page ("You got a new title.") (jspd::BoxCross).
// What it keeps, and why:
//   - the Square that opens the game's own Battle settings page after the player picked "Re-select character(s)" (JSP_PICK_NATIVE_SELECT=1):
//     it is the player's own choice of the menu, one press, and the page step (jsps::PageStep) falls back to the port picker without it;
//   - the rollback agreement itself (the prompt, the picks, the "in the room" flags, the host's start block until every PC committed):
//     none of it depends on who presses, so a press by hand starts the same fight on every PC;
//   - the layout B hub's hand-offs and Discord Join's menu drive (JSP_DISCORD_AUTO_NAV): each runs only on the player's own request
//     (Create / Join / a Discord invite), shows a notice first and stops on Circle; without them those requests cannot be done at all;
//   - the AUTO_ONLINE test autopilot (test harnesses only; never set in a player's settings).
// Local only (jsp_session_registry.h kLocalOnly): no peer reads it, nothing synchronized changes. The per-press keys JSP_PICK_SKIP /
// _HOST_START / _JOIN_READY still tune a press while JSP_MENU_AUTO is on; with it off they are not read.
// Test harnesses that script a rematch (t14_runs.py 3a, int16_run.py, t15_rematch_run.py) set JSP_MENU_AUTO=1.
#pragma once

namespace jma {

inline constexpr const char* kKey = "JSP_MENU_AUTO";
inline constexpr bool kDefault = false;

// exactly "1" turns the presses on; unset, "0", empty or anything else = off (the default)
inline bool on(const char* v) { return v && v[0] == '1' && !v[1]; }

struct Presses {
    int skip = 0;          // the auto-skip to the room (0 off, 1 on)
    int host_start = 0;    // the host's start presses (0 off, 1 on)
    int join_ready = 0;    // the joiner's Ready Cross (0 never, 1 once, 2 once and then every 5 s)
    bool box = false;      // the notice-box Cross
};
// The presses pick_frame may make: the per-press settings when JSP_MENU_AUTO is on, none when it is off.
inline Presses presses(bool auto_on, int skip, int host_start, int join_ready)
{
    Presses p;
    if (!auto_on) return p;
    p.skip = skip; p.host_start = host_start; p.join_ready = join_ready; p.box = true;
    return p;
}

// What the players read when they press themselves (review M1 / M2: shown in the drive's own band, so no other band hides it):
//   to the room: the ToRoom band's tail after "Fight again" / "Re-select character(s)";
//   the host's start: once every PC is in the room with the picks agreed (the start block lets the host's Cross through), on the room band or
//   in the locked Character Select window, for as long as it holds (never while the Battle settings page step runs).
inline const char* to_room_tail(int skip) { return skip ? ": back to the room..." : ": press Cross to go back to the room"; }
inline constexpr const char* kReadyByHand = "Everyone is ready: press Cross to start the fight";
inline bool host_ready_by_hand(int host_start, bool host, bool start_ok, bool in_room, bool page_step)
{
    return !host_start && host && start_ok && in_room && !page_step;
}

}  // namespace jma
