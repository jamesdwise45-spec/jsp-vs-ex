// jsp_net_ranked.h -- ENHANCEMENT (test14, EXPERIMENTAL): rollback in the game's own Ranked Match. By default it only LOGS what kind of room each native
// room is (R1 evidence from every tester's log) and pairs every room exactly as test13 did; JSP_ROLLBACK_RANKED_DETECT=1 acts on the kind, and
// JSP_ROLLBACK_RANKED=1 then gives ranked rooms rollback. Pure code (host-tested: installer/tools/net_ranked_test.sh); jsp_net_game.cpp applies it.
//
// Evidence and addresses: D:\jsp-audit\test14\RANKED-ROLLBACK.md (US 1.00 EBOOT), review D:\jsp-audit\test14\REVIEW-RANKED.md.
//   - Ranked and Friendly Match meet in the SAME kind of Matching2 room (the EBOOT imports only SearchRoom, CreateJoinRoom, JoinRoom, LeaveRoom,
//     SetRoomDataExternal, KickoutRoomMember), so the room view (patch 7924) cannot tell them apart. One online battle mode (vtable 0x00878A70).
//   - The scene that drives the game's matching differs: the Friendly Match room scene (vtable 0x008808D0: update 0x00292090, net update 0x002915C8)
//     and its sibling (vtable 0x00880D68: 0x002A95B8, 0x002A8B70), the only two callers of the net front end 0x0044DFBC, which starts the ranked
//     matchmaking op 0x0046F150. TODO-MAPPING (R1): that the sibling is the Rank Match scene is static analysis only. 0x002A8B70 and 0x002915C8 are the
//     same instructions, so the sibling may also run in a Friendly flow: hence a room once seen Friendly stays Friendly, and a kind learned after a link
//     opened is only logged (it never closes the link).
//   - A ranked room goes from full to the fight in seconds: the HOST decides once whether a ranked match may start (its own fight and every client's Ack
//     flag kAckFightDrawn, jsp_session_handshake.h); on a ranked link the native takeover arms only at the session's first save, which GekkoNet makes
//     only once every remote session is connected (game_session.cpp AllActorsValid), so a PC whose peer never starts never leaves the game's netcode.
//   - After a ranked match the game's own ranked flow continues: no after-match menu, no re-arm on that link.
//   - Score uploads (sceNpScoreRecordScore[Async], re-psn leaderboards): on a ranked link, while its session runs, toolkit patch 7960 REFUSES them (the
//     request is dropped and the game sees "server unavailable"; nothing is sent later). The session ends at the first confirmed tick with a winner,
//     before the game's own result scene, so a normal fight is expected to upload after it. Friendly sessions never refuse.
#ifndef JSP_NET_RANKED_H
#define JSP_NET_RANKED_H

#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace jrk {

static const char* const kKeyRanked = "JSP_ROLLBACK_RANKED";           // 1 = rollback in ranked rooms (needs DETECT=1); absent / 0 = no ranked rules
static const char* const kKeyDetect = "JSP_ROLLBACK_RANKED_DETECT";    // absent: log only (default); 1 = act on the kind; 0 = no observer at all
static const char* const kKeyTargets = "JSP_ROLLBACK_RANKED_TG";       // TODO-MAPPING (R1): hex update targets, "ranked1,ranked2;friendly1,friendly2"
static const char* const kKeyScoreGate = "JSP_ROLLBACK_SCORE_GATE";    // 0 = no score refusal on ranked links

inline bool on_flag(const char* v) { return v && v[0] == '1' && !v[1]; }
inline bool off_flag(const char* v) { return v && v[0] == '0' && !v[1]; }

enum class Detect : uint8_t { Off = 0, Log, Act };
inline Detect detect_mode(const char* v) { return off_flag(v) ? Detect::Off : on_flag(v) ? Detect::Act : Detect::Log; }
// FIX (test15): the detection mode for JSP_ROLLBACK_RANKED (ranked_on) and JSP_ROLLBACK_RANKED_DETECT (v; null or empty = not set): RANKED=1 alone acts on
// the kind, so JSP_ROLLBACK_RANKED is the one off switch; DETECT=0 / any other value set explicitly still wins.
inline Detect detect_for(bool ranked_on, const char* v) { return v && *v ? detect_mode(v) : ranked_on ? Detect::Act : Detect::Log; }
inline const char* detect_text(Detect d) { return d == Detect::Act ? "on (acts on the room kind)" : d == Detect::Log ? "log only (every room is paired as before)" : "off"; }

// The scene update targets (indirect calls through the scene vtables): seeing one means that scene runs now. A 0 entry is unused and never matches
// (the observer sees NULL indirect calls too).
struct Targets { uint32_t ranked[2] = { 0x002A95B8u, 0x002A8B70u }; uint32_t friendly[2] = { 0x00292090u, 0x002915C8u }; };
// Evidence bits: which target ran (F0 F1 R0 R1); 0 = not a target.
enum : uint8_t { kEvF0 = 1, kEvF1 = 2, kEvR0 = 4, kEvR1 = 8 };
inline uint8_t evidence_of(const Targets& tg, uint32_t t)
{
    if (!t) return 0;
    return (uint8_t)((t == tg.friendly[0] ? kEvF0 : 0) | (t == tg.friendly[1] ? kEvF1 : 0) | (t == tg.ranked[0] ? kEvR0 : 0) | (t == tg.ranked[1] ? kEvR1 : 0));
}
inline bool ev_ranked(uint8_t e) { return (e & (kEvR0 | kEvR1)) != 0; }
inline bool ev_friendly(uint8_t e) { return (e & (kEvF0 | kEvF1)) != 0; }
// "a,b;c,d" (hex, 0x optional; one or two per side, nonzero, no target on both sides). False (t unchanged) when it does not read as that.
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
    for (uint32_t r : n.ranked) for (uint32_t f : n.friendly) if (r && r == f) return false;
    *t = n;
    return true;
}

enum class Kind : uint8_t { Unknown = 0, Friendly, Ranked };
inline const char* kind_text(Kind k) { return k == Kind::Ranked ? "ranked" : k == Kind::Friendly ? "friendly" : "unknown"; }

// A scene counts while its update ran in the last kFreshMs (a stamp newer than `now`, a read race, has age 0). Both fresh: Friendly wins (a Friendly
// room scene is never part of the Rank Match flow by the static evidence; the sibling may be part of a Friendly one). Neither: Unknown.
constexpr uint64_t kFreshMs = 2000;
inline bool fresh(uint64_t now, uint64_t ts) { return ts && (ts >= now || now - ts < kFreshMs); }
inline Kind kind_now(uint64_t now, uint64_t ranked_ms, uint64_t friendly_ms)
{
    if (fresh(now, friendly_ms)) return Kind::Friendly;
    return fresh(now, ranked_ms) ? Kind::Ranked : Kind::Unknown;
}
// The kind of the native room this game is in, for that room's whole life: Friendly as soon as the Friendly scene was seen in it (then for good), Ranked
// while only the ranked scene was seen. A new room (or none) starts Unknown. ev = the evidence bits seen while in this room (the log's R1 evidence).
struct RoomKind {
    uint64_t room = 0; Kind kind = Kind::Unknown; uint8_t ev = 0;
    // true when the kind changed (one log line)
    bool see(uint64_t r, Kind now, uint8_t evidence = 0)
    {
        if (r != room) { room = r; kind = Kind::Unknown; ev = 0; }
        if (!r) return false;
        ev |= evidence;
        if (kind == Kind::Friendly || now == Kind::Unknown || now == kind) return false;   // Friendly is final
        kind = now;
        return true;
    }
};
// The kind the rules use: the detected one only when the detection acts.
inline Kind effective(Kind k, Detect d) { return d == Detect::Act ? k : Kind::Unknown; }

// What a link of this kind may do. A link takes its rules at the open and keeps them; a later change of the room's kind is logged only.
struct Policy {
    bool link = true;          // a rollback link may open for this room
    bool after_menu = true;    // the after-match menu (Fight again / Select character, JSP_ROLLBACK_PICK) may open
    bool rearm = true;         // the next match is armed on the same link after one ended (or followed from the other PC)
    bool host_decides = false; // the host cancels instead of Start when a fight is already drawn (its own, or a client's Ack flag)
    bool arm_at_sync = false;  // the native takeover arms at the session's first save (every remote connected), not at the session start
    bool refuse_scores = false;// toolkit patch 7960 refuses score uploads while this link's session runs
    // ENHANCEMENT (test15, ranked on rollback, D:\jsp-audit\test15\RANKED-ON.md):
    bool full_room = false;    // the link opens only once the room is full (members == the room's own size): see room_ready
    bool confirmed_end = false;// the session ends only on a confirmed tail (tail_step): the state the game's result scene reads is confirmed
    bool agree = false;        // the host refuses the match unless every PC says its link has the ranked rules (kAckRanked): mixed rules = no rollback
};
inline Policy policy(Kind effective_kind, bool ranked_on, bool score_gate = true)
{
    Policy p;
    if (effective_kind != Kind::Ranked) return p;   // Friendly / Unknown: exactly as test13
    p.after_menu = false; p.rearm = false;
    p.link = ranked_on; p.host_decides = ranked_on; p.arm_at_sync = ranked_on; p.refuse_scores = ranked_on && score_gate;
    p.full_room = ranked_on; p.confirmed_end = ranked_on; p.agree = ranked_on;
    return p;
}
enum class Reaction : uint8_t { None, LogOnly };
// The room's kind changed while this PC is in it (with or without a link): never a close, never a give-up.
inline Reaction on_kind_change(Kind before, Kind after) { return before == after ? Reaction::None : Reaction::LogOnly; }

// The host's single go / cancel before its Start. A client follows it: it never cancels on its own for a drawn fight (an Unknown client cannot).
inline bool host_go(const Policy& p, bool host_fight_drawn, uint8_t client_ack_flags, uint8_t drawn_bit)
{
    return !(p.host_decides && (host_fight_drawn || (client_ack_flags & drawn_bit)));
}
// toolkit patch 7960: refused exactly while a ranked link's session runs (a Friendly or Unknown session never refuses).
inline bool refuse_uploads(const Policy& p, bool session_running) { return p.refuse_scores && session_running; }

inline const char* off_text() { return "ranked room: rollback is off for Ranked Match (JSP_ROLLBACK_RANKED=1 with JSP_ROLLBACK_RANKED_DETECT=1 turns it on): the game's own netcode plays"; }
inline const char* late_text() { return "Rollback off for this ranked fight: it was already on screen when the rollback link was ready (the game's own netcode plays it)"; }

// ---- ENHANCEMENT (test15, ranked on rollback, D:\jsp-audit\test15\RANKED-ON.md) ---------------------------------------------------------------------
// Field evidence (test14 tester bundle tb14, a Rank Match with a partner, 2026-11-28): the two PCs first met in a PAIR room (a Matching2 room of 2: the
// partner found it by SearchRoom and joined), then the pair's owner searched again and created the BATTLE room (a room of 4) while still in the pair
// room, the partner followed by JoinRoom (the owner's send), and both waited there for an opposing pair (none came; both left after about 30 s).
//   - A ranked room of 2 can be a pair room (partners, never opponents) or a 1-on-1 battle room; its count does not tell them apart. A pair room never
//     starts a fight: its link only arms and closes when the game moves on to the battle room (1 s away), as in the field.
//   - A 2v2 ranked battle room fills 2 -> 4 and the game starts the fight soon after the 4th: the link opens only when the room is FULL (room_ready),
//     once, for everyone (at 2 of 4 it would pair the two partners, and the re-plan at 4 comes too late for a ranked start).

// The room is ready for a ranked link: full (its own size; the room view reports it). A room whose size is not known (0) needs 2 members.
inline bool room_ready(int members, int max) { return max > 0 ? members >= max : members >= 2; }
inline const char* full_text() { return "ranked room: the rollback link waits until the room is full (a pair room of 2 partners never fights; a 2 vs 2 room opens once, at 4)"; }

// The Ack flags a client sends (jpsm::kAckFightDrawn, jpsm::kAckRanked): its fight is already drawn; its link has the ranked rules.
inline uint8_t client_flags(bool fight_drawn, bool ranked_link, uint8_t drawn_bit, uint8_t ranked_bit)
{
    return (uint8_t)((fight_drawn ? drawn_bit : 0) | (ranked_link ? ranked_bit : 0));
}
// The host's single decision before its Start; every PC follows it. any / all = the OR / the AND of the acked clients' flags.
//   CancelMismatch: this host has the ranked rules and a client does not (its room Unknown, ranked off or detection off there), or a client has them
//     and this host does not. The PCs disagree whether this is a Rank Match: no rollback, the game's own netcode plays (nothing was taken over).
//   CancelDrawn: a ranked link whose fight is already on screen on some PC (lane J's late-arm rule, unchanged).
// A Friendly / Unknown host with Friendly / Unknown clients always starts (the test13 behaviour).
enum class Go : uint8_t { Start = 0, CancelMismatch, CancelDrawn };
inline Go host_decide(const Policy& host, bool host_fight_drawn, uint8_t any, uint8_t all, uint8_t drawn_bit, uint8_t ranked_bit)
{
    if (host.agree ? !(all & ranked_bit) : (any & ranked_bit) != 0) return Go::CancelMismatch;
    if (host.host_decides && (host_fight_drawn || (any & drawn_bit))) return Go::CancelDrawn;
    return Go::Start;
}
inline const char* mismatch_text() { return "Rollback off for this ranked fight: the PCs do not agree that this is a Rank Match room (the game's own netcode plays it)"; }

// The confirmed tail. A ranked session does not end at the first confirmed KO tick T as a Friendly one does. From T on GekkoNet predicts nothing more
// (prediction window 0: a tick runs only on every PC's real inputs), and the session ends once
//   (a) the newest tick this PC ran is confirmed (its save frame is at or below GekkoNet's final frame, tick_confirmed), and
//   (b) it is at least kTailTicks past T.
// (a) makes the state the game's own result scene reads (and uploads its result from) a confirmed one, the same on every PC. (b) is the margin that lets
// the other PC drain too: a PC that ends stops sending inputs, and a PC still in its tail ran (or predicted, before its window closed) at most the old
// window (8 ticks) past T, all below what the ended PC sent. No drain within kTailMs (the other PC gone, packets lost): EndUnconfirmed.
constexpr uint32_t kTailTicks = 30;     // 1 s of the KO's own finish (the fight is decided there)
constexpr uint64_t kTailMs = 5000;
// The newest tick is confirmed when its save frame (tick - base - 1) is AT or below GekkoNet's final frame (gekko FinalFrame = the confirmed frame, held
// below the first incorrect one): every input up to that frame is real, and no Load can change that state. (The KO rule uses "below", one frame more
// conservative; in lockstep the newest save frame never gets below the final frame, net_session_test ko_tail_*.)
inline bool tick_confirmed(uint32_t tick, uint32_t base, int ff) { return ff >= 0 && tick > base && (int)(tick - base) - 1 <= ff; }
enum class Tail : uint8_t { EndNow = 0, Wait, EndConfirmed, EndUnconfirmed };
inline Tail tail_step(const Policy& p, uint32_t ko_tick, uint32_t done, uint32_t base, int ff, uint64_t since_ms, uint64_t now_ms)
{
    if (!p.confirmed_end) return Tail::EndNow;   // Friendly / Unknown: the first confirmed KO tick ends the match, as before
    if (done >= ko_tick + kTailTicks && tick_confirmed(done, base, ff)) return Tail::EndConfirmed;
    return now_ms - since_ms >= kTailMs ? Tail::EndUnconfirmed : Tail::Wait;
}

// What the game may upload after a ranked match ended. The rule (the user's): the result the game reports to the ranking server comes from confirmed
// state. On a ranked link with the score gate:
//   Confirmed        the confirmed tail ended it: allowed (the result scene reads a confirmed state, the same on both PCs).
//   ResultConfirmed  the other PC left after a KO the LIVE confirmation watermark covers (jkr::disconnect_result): allowed. The winner is confirmed and
//                    no other PC is left to disagree (a rage-quit right after losing: the winner keeps the win).
//   Unconfirmed      any other end of a match whose fight was taken over (a disconnect or quit before a confirmed KO, a desync, a session failure, the
//                    rb guard, F9, a tail that did not drain): REFUSED for this room (patch 7960 drops it; the game sees "server unavailable"). The
//                    fight goes on on the game's own netcode from a state that is not confirmed (after a desync, not even the same on both PCs).
//   NotTakenOver     the takeover never armed (the host's cancel, a peer that never connected): the game's own netcode played all of it: allowed.
enum class EndKind : uint8_t { Confirmed = 0, ResultConfirmed, Unconfirmed, NotTakenOver };
inline EndKind end_kind(bool normal_end_text, bool tail_confirmed, bool taken_over)
{
    if (!taken_over) return EndKind::NotTakenOver;
    if (!normal_end_text) return EndKind::Unconfirmed;
    return tail_confirmed ? EndKind::Confirmed : EndKind::ResultConfirmed;   // a "Match over" without the tail: the disconnect path's kept result
}
inline bool refuse_after(const Policy& p, EndKind k) { return p.refuse_scores && k == EndKind::Unconfirmed; }
inline const char* end_kind_text(EndKind k)
{
    return k == EndKind::Confirmed ? "confirmed (the tail drained: the state handed back is confirmed, the same on both PCs)"
         : k == EndKind::ResultConfirmed ? "result confirmed (the other PC left after a confirmed KO)"
         : k == EndKind::Unconfirmed ? "NOT confirmed"
         : "not taken over (the game's own netcode played the whole fight)";
}
// The refusal after an Unconfirmed end: while this PC is in that room or in no room, at most kRefuseMs; entering another room ends it (the game uploads
// from the result scene of the room it played in, or right after leaving it).
constexpr uint64_t kRefuseMs = 120000;
struct AfterRefusal {
    uint64_t room = 0, until = 0;
    void start(uint64_t r, uint64_t now) { room = r; until = now + kRefuseMs; }
    bool active(uint64_t room_now, uint64_t now) const { return until && now < until && (room_now == room || room_now == 0); }
    // every poll: false (and cleared) once it is over
    bool poll(uint64_t room_now, uint64_t now) { if (until && !active(room_now, now)) room = until = 0; return until != 0; }
};

}  // namespace jrk

#endif  // JSP_NET_RANKED_H
