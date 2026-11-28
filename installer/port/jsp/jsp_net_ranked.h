// jsp_net_ranked.h -- ENHANCEMENT (test14, EXPERIMENTAL, off by default: JSP_ROLLBACK_RANKED=1 turns it on): rollback in the game's own Ranked Match.
// Pure code (host-tested: installer/tools/net_ranked_test.sh); jsp_net_game.cpp (native_poll, boundary, end_with) applies it.
//
// Why ranked needs its own rules (evidence and addresses: D:\jsp-audit\test14\RANKED-ROLLBACK.md; US 1.00 EBOOT):
//   - The game's Ranked Match and Friendly Match meet in the SAME kind of Matching2 room (the EBOOT imports only SearchRoom, CreateJoinRoom, JoinRoom,
//     LeaveRoom, SetRoomDataExternal, KickoutRoomMember; no lobby or quick-match API), so the runtime's room view (patch 7924) cannot tell them apart and
//     native_poll paired every room alike. Only one online battle mode exists (factory 0x0E4B84 case 6 -> 0x0F7D1C, vtable 0x00878A70), so the fight
//     takeover itself is the same.
//   - What differs is the SCENE that drives the game's matching: the Friendly Match room scene (vtable 0x008808D0: update slot 4 = 0x00292090, net update
//     slot 5 = 0x002915C8) and its sibling scene (vtable 0x00880D68: slot 4 = 0x002A95B8, slot 5 = 0x002A8B70). They are the only two callers of the game's
//     net front end 0x0044DFBC, which starts the ranked matchmaking op 0x0046F150 (its steps are named exe_start_search_room_country_rank ... _rank / _all,
//     exe_start_create_room, exe_start_member_send) and the score send (0x00452CE8 -> ... -> sceNpScoreRecordScoreAsync). TODO-MAPPING (R1): that the
//     sibling scene is the Rank Match scene is static analysis only; the lead run's "[net] ranked:" lines confirm or refute it (JSP_ROLLBACK_RANKED_TG).
//   - A ranked room goes from full to the fight in seconds (no room page to sit in), so the rollback link may finish its handshake only once the fight is
//     already on screen; starting a session there starts the two PCs at different ticks (a desync, then the game's own netcode on diverged inputs). A ranked
//     link therefore never arms into a fight that is already running (cancels that match on both PCs; the game's own netcode plays it).
//   - After a ranked match the game's own ranked flow continues (results, rank update, back to the search): no after-match menu, no re-arm on that link.
//   - The game's ranked result goes to the server by sceNpScoreRecordScore[Async] (re-psn leaderboards). The rollback session ends at the first CONFIRMED tick
//     with a winner (jsp_net_game.cpp ko_scan), before the game's own result scene; while a session runs, toolkit patch 7960 holds every score upload
//     (refused, never sent), so a predicted frame or a re-run can never report a result, or report it twice (JSP_ROLLBACK_SCORE_GATE=0 turns the hold off).
#ifndef JSP_NET_RANKED_H
#define JSP_NET_RANKED_H

#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace jrk {

static const char* const kKeyRanked = "JSP_ROLLBACK_RANKED";           // 1 = rollback in ranked rooms (EXPERIMENTAL); absent / 0 = the game's own netcode there
static const char* const kKeyDetect = "JSP_ROLLBACK_RANKED_DETECT";    // 0 = no ranked detection at all: every room is paired as before test14
static const char* const kKeyTargets = "JSP_ROLLBACK_RANKED_TG";       // TODO-MAPPING (R1): hex update targets, "ranked1,ranked2;friendly1,friendly2"
static const char* const kKeyScoreGate = "JSP_ROLLBACK_SCORE_GATE";    // 0 = score uploads are not held while a rollback session runs

// The scene update targets (indirect calls through the scene vtables): seeing one means that scene runs now.
struct Targets { uint32_t ranked[2] = { 0x002A95B8u, 0x002A8B70u }; uint32_t friendly[2] = { 0x00292090u, 0x002915C8u }; };
// "a,b;c,d" (hex, 0x optional; one or two per side). False (t unchanged) when it does not read as that.
inline bool parse_targets(const char* s, Targets* t)
{
    if (!s || !*s) return false;
    Targets n; n.ranked[0] = n.ranked[1] = n.friendly[0] = n.friendly[1] = 0;
    uint32_t* side = n.ranked; int k = 0;
    for (const char* q = s;;) {
        char* e = nullptr;
        const unsigned long v = std::strtoul(q, &e, 16);
        if (e == q || !v || v > 0xFFFFFFFFul || k >= 2) return false;
        side[k++] = (uint32_t)v;
        if (*e == ',') { q = e + 1; continue; }
        if (*e == ';' && side == n.ranked) { side = n.friendly; k = 0; q = e + 1; continue; }
        if (*e) return false;
        break;
    }
    if (!n.ranked[0] || !n.friendly[0]) return false;
    *t = n;
    return true;
}
inline bool on_flag(const char* v) { return v && v[0] == '1' && !v[1]; }
inline bool off_flag(const char* v) { return v && v[0] == '0' && !v[1]; }

enum class Kind : uint8_t { Unknown = 0, Friendly, Ranked };
inline const char* kind_text(Kind k) { return k == Kind::Ranked ? "ranked" : k == Kind::Friendly ? "friendly" : "unknown"; }

// A scene counts while its update ran in the last kFreshMs. Both: the more recent one (one scene replaces the other); neither: Unknown.
constexpr uint64_t kFreshMs = 2000;
inline Kind kind_now(uint64_t now, uint64_t ranked_ms, uint64_t friendly_ms)
{
    const bool r = ranked_ms && now >= ranked_ms && now - ranked_ms < kFreshMs;
    const bool f = friendly_ms && now >= friendly_ms && now - friendly_ms < kFreshMs;
    if (r && f) return ranked_ms > friendly_ms ? Kind::Ranked : Kind::Friendly;
    return r ? Kind::Ranked : f ? Kind::Friendly : Kind::Unknown;
}
// The kind of the native room this game is in: the last known kind seen while in that room (a fight hides both scenes: the kind stays).
// A new room (or none) starts Unknown. Unknown is paired as before test14 (the Friendly rules).
struct RoomKind {
    uint64_t room = 0; Kind kind = Kind::Unknown;
    // true when the kind changed (for one log line)
    bool see(uint64_t r, Kind now)
    {
        if (r != room) { room = r; kind = Kind::Unknown; }
        if (!r || now == Kind::Unknown || now == kind) return false;
        kind = now;
        return true;
    }
};

// What a link of this kind may do.
struct Policy {
    bool link = true;          // a rollback link may open for this room
    bool after_menu = true;    // the after-match menu (Fight again / Select character, JSP_ROLLBACK_PICK) may open
    bool rearm = true;         // the next match is armed on the same link after one ended (or followed from the other PC)
    bool no_late_arm = false;  // a match that becomes ready while a fight is already on screen is cancelled (never starts mid-fight)
};
inline Policy policy(Kind k, bool ranked_on)
{
    Policy p;
    if (k != Kind::Ranked) return p;   // Friendly / Unknown: as before test14
    p.after_menu = false; p.rearm = false;
    p.link = ranked_on; p.no_late_arm = ranked_on;
    return p;
}
// boundary's Handshake -> Armed: false = cancel this match (the fight on screen started before the link was ready).
inline bool arm_ok(const Policy& p, bool fight_on_screen) { return !(p.no_late_arm && fight_on_screen); }
// toolkit patch 7960: score uploads are held exactly while a rollback session runs (Running), unless JSP_ROLLBACK_SCORE_GATE=0.
inline bool hold_uploads(bool gate_on, bool session_running) { return gate_on && session_running; }

inline const char* off_text() { return "ranked room: rollback is off for Ranked Match (JSP_ROLLBACK_RANKED=1 turns it on): the game's own netcode plays"; }
inline const char* late_text() { return "Rollback off for this ranked fight: it started before the rollback link was ready (the game's own netcode plays it)"; }

}  // namespace jrk

#endif  // JSP_NET_RANKED_H
