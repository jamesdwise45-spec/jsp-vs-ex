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

    std::printf("net_ranked_test: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
