// Host test of installer/port/jsp/jsp_net_ranked.h (rollback in the game's own Ranked Match, test14) and of the session-start ownership test
// it shares with Friendly Match (jnf::own_pad_ok over jnf::net_ports, jsp_net_native_fight.h, the functions jsp_native_fight_map calls).
// The handshake's Ack flag (kAckFightDrawn) is tested in session_manifest_test. No game: build with any C++20 compiler and run.
//   bash installer/tools/net_ranked_test.sh
#include "../port/jsp/jsp_net_ranked.h"
#include "../port/jsp/jsp_net_native_fight.h"
#include <cstdio>
#include <initializer_list>
static int fails = 0, checks = 0;
#define CHECK(c) do { checks++; if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

// The battle builder's view of a room (0x002EEE90): team-0 records first, then team-1, each in record order; battle player index = team * 2 + its place
// in that team; a human's net slot = jnf::placement_net_slot; a COM has none (-1).
struct Fight { int32_t net[6]; uint16_t pm[6]; int me_of_rec[4]; };
static bool build(const uint8_t team[4], const uint8_t com[4], const uint16_t rm[4], Fight* f)
{
    for (int i = 0; i < 6; i++) { f->net[i] = -1; f->pm[i] = 0; }
    for (int r = 0; r < 4; r++) f->me_of_rec[r] = -1;
    int place[2] = {0, 0};
    for (int t = 0; t <= 1; t++)
        for (int r = 0; r < 4; r++) {
            if (team[r] != t) continue;
            if (place[t] >= 2) return false;
            const int bp = t * 2 + place[t]++;
            f->me_of_rec[r] = bp;
            if (!com[r]) { f->net[bp] = jnf::placement_net_slot(team, com, r); f->pm[bp] = rm[r]; }
        }
    return place[0] == 2 && place[1] == 2;
}

int main()
{
    using namespace jrk;
    // ---- switches ----
    CHECK(on_flag("1") && !on_flag("0") && !on_flag("") && !on_flag(nullptr) && !on_flag("11") && !on_flag("yes"));
    CHECK(off_flag("0") && !off_flag("1") && !off_flag(nullptr) && !off_flag(""));
    // FIX (review 2): JSP_ROLLBACK_RANKED_DETECT: absent or anything else = log only (the default), 1 = act, 0 = no observer
    CHECK(detect_mode(nullptr) == Detect::Log && detect_mode("") == Detect::Log && detect_mode("2") == Detect::Log && detect_mode("yes") == Detect::Log);
    CHECK(detect_mode("1") == Detect::Act && detect_mode("0") == Detect::Off);
    // log only: whatever was detected, the rules see Unknown, so every room is paired exactly as test13 (also with JSP_ROLLBACK_RANKED=1)
    for (Kind k : {Kind::Unknown, Kind::Friendly, Kind::Ranked})
        for (Detect d : {Detect::Off, Detect::Log}) {
            CHECK(effective(k, d) == Kind::Unknown);
            for (bool on : {false, true}) {
                const Policy p = policy(effective(k, d), on);
                CHECK(p.link && p.after_menu && p.rearm && !p.host_decides && !p.arm_at_sync && !p.refuse_scores);
            }
        }
    CHECK(effective(Kind::Ranked, Detect::Act) == Kind::Ranked && effective(Kind::Friendly, Detect::Act) == Kind::Friendly);

    // ---- the scene targets (TODO-MAPPING R1) and the evidence bits ----
    { Targets t; CHECK(t.ranked[0] == 0x002A95B8u && t.ranked[1] == 0x002A8B70u && t.friendly[0] == 0x00292090u && t.friendly[1] == 0x002915C8u);
      CHECK(evidence_of(t, 0x00292090u) == kEvF0 && evidence_of(t, 0x002915C8u) == kEvF1 && evidence_of(t, 0x002A95B8u) == kEvR0 && evidence_of(t, 0x002A8B70u) == kEvR1);
      CHECK(evidence_of(t, 0) == 0 && evidence_of(t, 0x00292094u) == 0);
      CHECK(ev_friendly(kEvF1) && !ev_friendly(kEvR0) && ev_ranked(kEvR1) && !ev_ranked(kEvF0)); }
    { Targets t; CHECK(parse_targets("2A95B8,2A8B70;292090,2915C8", &t) && t.ranked[1] == 0x2A8B70u && t.friendly[1] == 0x2915C8u); }
    {   // FIX (review 5): one target per side leaves the second 0, and a 0 target never matches (a NULL indirect call is not "the ranked scene")
        Targets t; CHECK(parse_targets("0x1000;0x2000", &t) && t.ranked[0] == 0x1000u && t.ranked[1] == 0 && t.friendly[0] == 0x2000u && t.friendly[1] == 0);
        CHECK(evidence_of(t, 0) == 0 && evidence_of(t, 0x1000u) == kEvR0 && evidence_of(t, 0x2000u) == kEvF0);
    }
    { Targets t; CHECK(!parse_targets("", &t) && !parse_targets(nullptr, &t) && !parse_targets("1000", &t) && !parse_targets("1000;", &t) && !parse_targets("1,2,3;4", &t)
                       && !parse_targets("x;y", &t) && !parse_targets("1;2;3", &t) && !parse_targets("0;5", &t) && !parse_targets("5;0", &t) && !parse_targets("5,0;6", &t)
                       && !parse_targets("5;5", &t) && !parse_targets("5,6;7,6", &t) && t.ranked[0] == 0x002A95B8u); }

    // ---- the room's kind ----
    CHECK(kind_now(10000, 0, 0) == Kind::Unknown);
    CHECK(kind_now(10000, 9500, 0) == Kind::Ranked);
    CHECK(kind_now(10000, 0, 9990) == Kind::Friendly);
    CHECK(kind_now(10000, 7000, 0) == Kind::Unknown);                  // stale (> kFreshMs)
    CHECK(kind_now(10000, 9999, 9000) == Kind::Friendly);              // both fresh: Friendly wins, however recent the ranked stamp
    CHECK(kind_now(10000, 12000, 0) == Kind::Ranked);                  // FIX (review 6): a stamp newer than `now` (read race) is fresh, not "from the future"
    CHECK(kind_now(10000, 0, 10001) == Kind::Friendly);
    {   // FIX (review 1): Friendly is final for the room's life
        RoomKind rk;
        CHECK(!rk.see(0, Kind::Ranked, kEvR0) && rk.kind == Kind::Unknown && rk.ev == 0);   // no room: nothing
        CHECK(rk.see(41, Kind::Friendly, kEvF0) && rk.kind == Kind::Friendly);
        CHECK(!rk.see(41, Kind::Ranked, kEvR1) && rk.kind == Kind::Friendly);              // a ranked stamp later in a Friendly room: still Friendly
        CHECK(rk.ev == (kEvF0 | kEvR1));                                                   // ... but both targets are in the evidence (the log)
        for (int i = 0; i < 100; i++) CHECK(!rk.see(41, i & 1 ? Kind::Ranked : Kind::Unknown) && rk.kind == Kind::Friendly);
        CHECK(!rk.see(42, Kind::Unknown) && rk.kind == Kind::Unknown && rk.ev == 0);       // another room starts unknown
        CHECK(rk.see(42, Kind::Ranked, kEvR0) && rk.kind == Kind::Ranked);                 // only the ranked scene: Ranked ...
        CHECK(!rk.see(42, Kind::Unknown) && rk.kind == Kind::Ranked);                      // ... the fight hides both scenes: the kind stays
        CHECK(rk.see(42, Kind::Friendly, kEvF0) && rk.kind == Kind::Friendly);             // ... the Friendly scene shows up: Friendly, for good
        CHECK(!rk.see(42, Kind::Ranked) && rk.kind == Kind::Friendly);
        CHECK(!rk.see(0, Kind::Unknown) && rk.kind == Kind::Unknown && rk.room == 0);
    }
    // FIX (review 1): a change of kind is logged only, never a close or a give-up, whichever way it goes
    for (Kind a : {Kind::Unknown, Kind::Friendly, Kind::Ranked})
        for (Kind b : {Kind::Unknown, Kind::Friendly, Kind::Ranked})
            CHECK(on_kind_change(a, b) == (a == b ? Reaction::None : Reaction::LogOnly));

    // ---- the rules (a link takes them at its open) ----
    for (bool on : {false, true}) for (Kind k : {Kind::Friendly, Kind::Unknown}) {   // Friendly / Unknown: exactly as test13
        const Policy p = policy(k, on);
        CHECK(p.link && p.after_menu && p.rearm && !p.host_decides && !p.arm_at_sync && !p.refuse_scores);
    }
    { const Policy p = policy(Kind::Ranked, false); CHECK(!p.link && !p.after_menu && !p.rearm && !p.refuse_scores); }   // DETECT=1, RANKED=0: no link
    { const Policy p = policy(Kind::Ranked, true); CHECK(p.link && !p.after_menu && !p.rearm && p.host_decides && p.arm_at_sync && p.refuse_scores); }
    { const Policy p = policy(Kind::Ranked, true, false); CHECK(p.link && p.host_decides && !p.refuse_scores); }      // JSP_ROLLBACK_SCORE_GATE=0

    // ---- FIX (review 3): score uploads are refused only on a ranked link, only while its session runs; a Friendly session never refuses ----
    for (bool running : {false, true}) {
        CHECK(!refuse_uploads(Policy(), running));
        for (bool on : {false, true}) for (Kind k : {Kind::Friendly, Kind::Unknown}) for (Detect d : {Detect::Off, Detect::Log, Detect::Act})
            CHECK(!refuse_uploads(policy(effective(k, d), on), running));
        for (Detect d : {Detect::Off, Detect::Log}) CHECK(!refuse_uploads(policy(effective(Kind::Ranked, d), true), running));   // log only: never
        CHECK(refuse_uploads(policy(Kind::Ranked, true), running) == running);
        CHECK(!refuse_uploads(policy(Kind::Ranked, true, false), running));
    }

    // ---- FIX (review 4): the host decides go / cancel once, for every PC ----
    {
        const uint8_t kDrawn = 1;   // jpsm::kAckFightDrawn (session_manifest_test checks the wire)
        const Policy rk = policy(Kind::Ranked, true), fr = policy(Kind::Friendly, true), un = policy(Kind::Unknown, true);
        CHECK(host_go(rk, false, 0, kDrawn));                              // nobody's fight is drawn: Start
        CHECK(!host_go(rk, true, 0, kDrawn));                              // the host's own fight is drawn: Cancel for all
        CHECK(!host_go(rk, false, kDrawn, kDrawn));                        // a client's Ack said its fight is drawn: Cancel for all
        CHECK(host_go(rk, false, 2, kDrawn));                              // another flag bit is not "drawn"
        for (bool hd : {false, true}) for (uint8_t cf : {uint8_t(0), kDrawn}) {   // a Friendly / Unknown host never cancels for it (test13 behaviour)
            CHECK(host_go(fr, hd, cf, kDrawn)); CHECK(host_go(un, hd, cf, kDrawn));
        }
        // (the client has no decision of its own: it reports kAckFightDrawn in its Ack and starts only on the host's Start; session_manifest_test)
    }

    // ---- own pad -> own fighter for a ranked room: the same session-start test (jnf::own_pad_ok over jnf::net_ports) as Friendly Match ----
    {   // two PCs, room owner = record 0 = rollback slot 0 (it hosts), the matched player = record 1 = rollback slot 1, two COM partners; every 2 + 2 layout,
        // including the ones where the builder gives the joiner net slot 0 (the testers' control / camera swap of 0.7.0-test1)
        const uint8_t com[4] = {0, 0, 1, 1};
        const uint16_t rm[4] = {7, 12, 0, 0};
        int layouts = 0, joiner_first = 0;
        for (int mask = 0; mask < 16; mask++) {
            uint8_t team[4]; for (int r = 0; r < 4; r++) team[r] = (uint8_t)((mask >> r) & 1);
            Fight f;
            if (!build(team, com, rm, &f)) continue;
            layouts++;
            if (f.net[f.me_of_rec[1]] == 0) joiner_first++;
            int8_t port[4];
            CHECK(jnf::net_ports(f.net, f.pm, rm, com, 0x3u, port) == jnf::MAP_OK);
            for (int pc = 0; pc < 2; pc++) CHECK(jnf::own_pad_ok(port, f.net, f.me_of_rec[pc], pc));
            CHECK(!jnf::own_pad_ok(port, f.net, f.me_of_rec[0], 1) && !jnf::own_pad_ok(port, f.net, f.me_of_rec[1], 0));   // never the other PC's fighter
        }
        CHECK(layouts == 6 && joiner_first > 0);
    }
    {   // a ranked partner room (2 + 2 humans, one per PC): all 4 PCs, every 2 + 2 layout
        const uint8_t com[4] = {0, 0, 0, 0};
        const uint16_t rm[4] = {3, 5, 8, 9};
        int layouts = 0;
        for (int mask = 0; mask < 16; mask++) {
            uint8_t team[4]; for (int r = 0; r < 4; r++) team[r] = (uint8_t)((mask >> r) & 1);
            Fight f;
            if (!build(team, com, rm, &f)) continue;
            layouts++;
            int8_t port[4];
            CHECK(jnf::net_ports(f.net, f.pm, rm, com, 0xFu, port) == jnf::MAP_OK);
            for (int pc = 0; pc < 4; pc++)
                for (int other = 0; other < 4; other++) CHECK(jnf::own_pad_ok(port, f.net, f.me_of_rec[pc], other) == (other == pc));
        }
        CHECK(layouts == 6);
    }
    {   // refusals stay refusals: a stale member or a missing human never maps, so the session is refused and the game's netcode plays
        const uint8_t team[4] = {0, 1, 0, 1}, com[4] = {0, 0, 1, 1};
        const uint16_t rm[4] = {7, 12, 0, 0};
        Fight f; CHECK(build(team, com, rm, &f));
        int8_t port[4];
        Fight g = f; g.pm[g.me_of_rec[1]] = 99; CHECK(jnf::net_ports(g.net, g.pm, rm, com, 0x3u, port) == jnf::MAP_MEMBER);
        CHECK(jnf::net_ports(f.net, f.pm, rm, com, 0x7u, port) == jnf::MAP_MISSING);   // planned for 3, the room has 2 humans
        CHECK(!jnf::own_pad_ok(port, f.net, -1, 0) && !jnf::own_pad_ok(port, f.net, 9, 0));
    }

    // ==== ENHANCEMENT (test15, ranked on rollback) ====
    // ---- the one off switch: JSP_ROLLBACK_RANKED=1 alone acts; DETECT set explicitly still wins ----
    CHECK(detect_for(true, nullptr) == Detect::Act && detect_for(true, "") == Detect::Act);
    CHECK(detect_for(false, nullptr) == Detect::Log && detect_for(false, "") == Detect::Log);          // ranked off: log only, as test14
    CHECK(detect_for(true, "0") == Detect::Off && detect_for(false, "1") == Detect::Act && detect_for(true, "1") == Detect::Act);
    CHECK(detect_for(true, "2") == Detect::Log);                                                       // anything else set: log only
    {   // so with RANKED=1 alone a ranked room has every ranked rule; with RANKED absent or 0 nothing changes for any room
        const Policy p = policy(effective(Kind::Ranked, detect_for(true, nullptr)), true);
        CHECK(p.link && p.full_room && p.confirmed_end && p.agree && p.host_decides && p.arm_at_sync && p.refuse_scores && !p.after_menu && !p.rearm);
        for (Kind k : {Kind::Unknown, Kind::Friendly, Kind::Ranked}) {
            const Policy q = policy(effective(k, detect_for(false, nullptr)), false);
            CHECK(q.link && q.after_menu && q.rearm && !q.full_room && !q.confirmed_end && !q.agree && !q.host_decides && !q.refuse_scores);
        }
    }
    // ---- the new rules are ranked-on only; Friendly / Unknown links never get them ----
    for (bool on : {false, true}) for (Kind k : {Kind::Friendly, Kind::Unknown}) {
        const Policy p = policy(k, on); CHECK(!p.full_room && !p.confirmed_end && !p.agree);
    }
    { const Policy p = policy(Kind::Ranked, false); CHECK(!p.link && !p.full_room && !p.confirmed_end && !p.agree); }

    // ---- the full-room rule (field: pair room 2/2, battle room 2/4 -> 4/4) ----
    CHECK(room_ready(2, 2) && !room_ready(1, 2));            // a pair room or a 1-on-1 battle room: full at 2
    CHECK(!room_ready(2, 4) && !room_ready(3, 4) && room_ready(4, 4));   // the 2v2 battle room: once, at 4
    CHECK(room_ready(2, 0) && !room_ready(1, 0));            // size not known: 2 members, as before
    CHECK(room_ready(5, 4));

    // ---- the agreement: every PC must say ranked, or none (mixed rules = no rollback, the game's own netcode) ----
    {
        const uint8_t D = 1, R = 2;   // jpsm::kAckFightDrawn, jpsm::kAckRanked (session_manifest_test checks the wire and the AND)
        CHECK(client_flags(false, false, D, R) == 0 && client_flags(true, false, D, R) == D && client_flags(false, true, D, R) == R && client_flags(true, true, D, R) == (D | R));
        const Policy rk = policy(Kind::Ranked, true), fr = policy(Kind::Friendly, true), un = policy(Kind::Unknown, true);
        CHECK(host_decide(rk, false, R, R, D, R) == Go::Start);                         // both ranked, nothing drawn
        CHECK(host_decide(rk, false, 0, 0, D, R) == Go::CancelMismatch);                // the client's room is Unknown / ranked off there
        CHECK(host_decide(rk, false, R, 0, D, R) == Go::CancelMismatch);                // 3-4 PCs: one client without the rules
        CHECK(host_decide(rk, true, R, R, D, R) == Go::CancelDrawn);                    // the host's fight is on screen
        CHECK(host_decide(rk, false, R | D, R, D, R) == Go::CancelDrawn);               // a client's fight is on screen
        CHECK(host_decide(rk, true, 0, 0, D, R) == Go::CancelMismatch);                 // mismatch first (either way nobody starts)
        for (const Policy* h : {&fr, &un}) {
            for (bool hd : {false, true}) for (uint8_t f : {uint8_t(0), D}) CHECK(host_decide(*h, hd, f, f, D, R) == Go::Start);   // test13 behaviour
            CHECK(host_decide(*h, false, R, R, D, R) == Go::CancelMismatch);            // a ranked client under a Friendly / Unknown host
            CHECK(host_decide(*h, false, R, 0, D, R) == Go::CancelMismatch);
        }
        // the old host_go agrees with host_decide whenever the PCs agree on the kind
        for (bool hd : {false, true}) for (uint8_t f : {uint8_t(0), D}) {
            CHECK(host_go(rk, hd, f, D) == (host_decide(rk, hd, (uint8_t)(f | R), R, D, R) == Go::Start));
            CHECK(host_go(fr, hd, f, D) == (host_decide(fr, hd, f, f, D, R) == Go::Start));
        }
    }

    // ---- the confirmed tail ----
    {
        const Policy rk = policy(Kind::Ranked, true), fr = policy(Kind::Friendly, true);
        const uint32_t base = 1000, ko = 1300;   // absolute ticks; KO confirmed at session tick 300
        CHECK(tick_confirmed(1300, base, 300) && tick_confirmed(1301, base, 300) && !tick_confirmed(1302, base, 300) && !tick_confirmed(1301, base, 299) && !tick_confirmed(1300, base, -1));
        CHECK(!tick_confirmed(base, base, 100));                                       // the base itself is no tick of the session
        for (uint64_t t : {0ull, 100ull, 99999ull}) CHECK(tail_step(fr, ko, 1300, base, 300, 0, t) == Tail::EndNow);   // Friendly: at once, as before
        CHECK(tail_step(rk, ko, 1300, base, 300, 1000, 1000) == Tail::Wait);           // at the KO: the tail starts
        CHECK(tail_step(rk, ko, 1329, base, 329, 1000, 2000) == Tail::Wait);           // drained but not kTailTicks past the KO
        CHECK(tail_step(rk, ko, 1330, base, 328, 1000, 2000) == Tail::Wait);           // 30 past, the newest tick not confirmed (save frame 329 above 328)
        CHECK(tail_step(rk, ko, 1330, base, 329, 1000, 2000) == Tail::EndConfirmed);   // save frame 329 at the final frame
        CHECK(tail_step(rk, ko, 1340, base, 345, 1000, 2000) == Tail::EndConfirmed);
        CHECK(tail_step(rk, ko, 1340, base, 335, 1000, 1000 + kTailMs - 1) == Tail::Wait);   // save frame 339 above 335
        CHECK(tail_step(rk, ko, 1340, base, 335, 1000, 1000 + kTailMs) == Tail::EndUnconfirmed);   // no drain in time (the other PC gone)
        CHECK(tail_step(rk, ko, 1340, base, -1, 1000, 1000 + kTailMs) == Tail::EndUnconfirmed);
        // a simulated pair in lockstep after the KO: neither may outrun the other's sent inputs; both drain, the second within the first one's inputs
        // (the margin argument: a PC ends at >= KO + kTailTicks, a PC still in its tail predicted at most 8 past the KO before its window closed)
        for (int delay = 1; delay <= 4; delay++) for (int lag = 0; lag <= 8; lag++) {
            // A predicted `lag` ticks past the KO when it learned of it; B was at the KO. Lockstep from then on: A can run tick t only once B's input for t
            // was sent (B at >= t - delay), and the other way round. B ends first once drained 30 past the KO; A must still drain on what B sent.
            // X has sent its inputs up to tick x + delay; in lockstep X runs tick x + 1 only once the other's input for it was sent.
            int a = (int)ko + lag, b = (int)ko, b_end = -1;
            for (int step = 0; step < 400 && b_end < 0; step++) {
                if (b + 1 <= a + delay) b++;
                if (b >= (int)ko + (int)kTailTicks) b_end = b;   // B is 30 past the KO, every tick it ran on A's sent inputs: B ends
                if (a + 1 <= b + delay) a++;
            }
            CHECK(b_end >= 0);
            const int b_sent = b_end + delay;         // B's inputs stop here
            CHECK((int)ko + lag <= b_sent);           // A's ticks predicted before its window closed are all covered by what B sent
            while (a + 1 <= b_sent) a++;              // A runs on what B sent
            CHECK(a >= (int)ko + (int)kTailTicks);    // ... and reaches the margin: A drains too
        }
    }

    // ---- what may be uploaded after a ranked end (from confirmed state only) ----
    {
        const Policy rk = policy(Kind::Ranked, true), rk_nogate = policy(Kind::Ranked, true, false), fr = policy(Kind::Friendly, true);
        // the end's cause from end_with's texts (jsp_net_game.cpp, jkr::match_over_text / disconnect_end_text)
        CHECK(end_cause("Match over: red wins") == EndCause::MatchOver && end_cause("Match over: time up") == EndCause::MatchOver);
        CHECK(end_cause("Opponent disconnected") == EndCause::PeerLoss && end_cause("Connection lost") == EndCause::PeerLoss);
        CHECK(end_cause("Match ended") == EndCause::LocalQuit && end_cause("Left the lobby") == EndCause::LocalQuit);
        for (const char* t : {"Desync detected: match ended", "Rollback session ended: x", "Match ended: the game stopped taking vblanks", "match cancelled: the session failed",
                              "match cancelled: this player left", "Opponent did not reach the fight: match ended", "Rollback session could not start: x", "", (const char*)nullptr})
            CHECK(end_cause(t) == EndCause::Failure);   // a desync / refusal / failure (the other PC's Cancel names it) is never a peer loss
        // the room check: still in the link's room with fewer members than the link had players
        CHECK(room_left(2, 62, 1, 62, 2) && !room_left(2, 62, 2, 62, 2));            // 1v1: the opponent left / still there (a broken link)
        CHECK(room_left(2, 62, 3, 62, 4) && !room_left(2, 62, 4, 62, 4));            // 2v2: one of four gone
        CHECK(!room_left(2, 64, 1, 62, 2) && !room_left(0, 0, 0, 62, 2) && !room_left(2, 62, 1, 0, 2));   // another room, no room, no link room
        // the rule, case by case (user decision 2026-11-29: the win for the player whose opponent quits before the KO)
        for (EndCause c : {EndCause::MatchOver, EndCause::PeerLoss, EndCause::LocalQuit, EndCause::Failure})
            for (bool t : {false, true}) for (bool l : {false, true}) CHECK(end_kind(c, t, false, l) == EndKind::NotTakenOver);
        CHECK(end_kind(EndCause::MatchOver, true, true, false) == EndKind::Confirmed);
        CHECK(end_kind(EndCause::MatchOver, false, true, false) == EndKind::ResultConfirmed && end_kind(EndCause::MatchOver, false, true, true) == EndKind::ResultConfirmed);
        CHECK(end_kind(EndCause::PeerLoss, false, true, true) == EndKind::OpponentQuit);     // the opponent quit / closed the game: the remaining PC gets the win
        CHECK(end_kind(EndCause::PeerLoss, false, true, false) == EndKind::PeerLossWait);    // everybody still in the room: a broken link, both would claim it
        CHECK(end_kind(EndCause::LocalQuit, false, true, false) == EndKind::LocalQuit && end_kind(EndCause::LocalQuit, true, true, true) == EndKind::LocalQuit);
        CHECK(end_kind(EndCause::Failure, false, true, true) == EndKind::Unconfirmed && end_kind(EndCause::Failure, true, true, false) == EndKind::Unconfirmed);
        for (EndKind k : {EndKind::Confirmed, EndKind::ResultConfirmed, EndKind::OpponentQuit, EndKind::NotTakenOver}) CHECK(!refuse_after(rk, k));   // uploads go through
        for (EndKind k : {EndKind::PeerLossWait, EndKind::LocalQuit, EndKind::Unconfirmed}) {   // refused (the quitter, a failure, an unproven loss)
            CHECK(refuse_after(rk, k)); CHECK(!refuse_after(rk_nogate, k) && !refuse_after(fr, k) && !refuse_after(Policy(), k));
        }
        {   // a 1v1 rage-quit before the KO, both PCs: the quitter left the room ("Left the lobby"), the remaining PC timed it out ("Opponent disconnected")
            const EndKind quitter = end_kind(end_cause("Left the lobby"), false, true, room_left(0, 0, 0, 62, 2));
            const EndKind stayer = end_kind(end_cause("Opponent disconnected"), false, true, room_left(2, 62, 1, 62, 2));
            CHECK(refuse_after(rk, quitter) && !refuse_after(rk, stayer));
        }
        {   // a cut link (nobody quit): both PCs time each other out, both still in the room: neither gets a win (no double win)
            const EndKind k = end_kind(end_cause("Opponent disconnected"), false, true, room_left(2, 62, 2, 62, 2));
            CHECK(k == EndKind::PeerLossWait && refuse_after(rk, k));
        }
        {   // a desync: the finding PC sends its Cancel first, so the other one ends "match cancelled: ...": both refused
            CHECK(refuse_after(rk, end_kind(end_cause("Desync detected: match ended"), false, true, false)));
            CHECK(refuse_after(rk, end_kind(end_cause("match cancelled: the session failed"), false, true, true)));
        }
        {   // 2v2: one leaver is no end (the match plays on to its confirmed KO); a second loss = "Connection lost": the win only if the room shows them gone
            CHECK(end_kind(end_cause("Connection lost"), false, true, room_left(2, 62, 2, 62, 4)) == EndKind::OpponentQuit);
            CHECK(end_kind(end_cause("Connection lost"), false, true, room_left(2, 62, 4, 62, 4)) == EndKind::PeerLossWait);
        }
        {   // PeerLossWait: released at once when the room shows the leaver within kLeaveWaitMs; after that an ordinary refusal
            AfterRefusal w; w.start(62, 1000, 2);
            CHECK(w.poll(62, 1100, 2) && !w.released_by_leave);
            CHECK(!w.poll(62, 1200, 1) && w.released_by_leave && w.until == 0);
            CHECK(!w.poll(62, 1300, 1) && !w.released_by_leave);                      // one line only
            w.start(62, 1000, 2); CHECK(w.poll(62, 1000 + kLeaveWaitMs, 1) && !w.released_by_leave);   // too late: stays refused
            CHECK(w.poll(0, 5000 + kLeaveWaitMs, 0));                                  // no room: still refused (members of no room do not count)
            AfterRefusal q; q.start(62, 1000); CHECK(q.poll(62, 1100, 1) && !q.released_by_leave);   // a LocalQuit / Unconfirmed refusal ignores the count
        }
        AfterRefusal ar;
        CHECK(!ar.active(60, 0) && !ar.poll(60, 0));
        ar.start(62, 1000);
        CHECK(ar.active(62, 1000) && ar.active(0, 5000) && ar.poll(62, 2000) && ar.poll(0, 60000));   // that room, or no room (the menu after it)
        CHECK(ar.active(62, 1000 + kRefuseMs - 1) && !ar.active(62, 1000 + kRefuseMs));
        CHECK(!ar.poll(64, 3000) && ar.until == 0 && !ar.active(62, 3001));   // another room: over for good
        ar.start(62, 1000); CHECK(!ar.poll(62, 1000 + kRefuseMs) && ar.until == 0);
    }
    std::printf("net_ranked_test: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
