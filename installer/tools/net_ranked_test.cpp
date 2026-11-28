// Host test of installer/port/jsp/jsp_net_ranked.h (rollback in the game's own Ranked Match, test14) and of the session-start ownership test
// it shares with Friendly Match (jnf::own_pad_ok, jsp_net_native_fight.h): each PC's own pad must drive its own fighter (the test8 swap).
// No game: build with any C++20 compiler and run.   bash installer/tools/net_ranked_test.sh
#include "../port/jsp/jsp_net_ranked.h"
#include "../port/jsp/jsp_net_native_fight.h"
#include <cstdio>
#include <vector>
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
            if (place[t] >= 2) return false;   // not 2 + 2
            const int bp = t * 2 + place[t]++;
            f->me_of_rec[r] = bp;
            if (!com[r]) { f->net[bp] = jnf::placement_net_slot(team, com, r); f->pm[bp] = rm[r]; }
        }
    return place[0] == 2 && place[1] == 2;
}

int main()
{
    using namespace jrk;
    // ---- the scene targets setting (TODO-MAPPING R1) ----
    { Targets t; CHECK(t.ranked[0] == 0x002A95B8u && t.ranked[1] == 0x002A8B70u && t.friendly[0] == 0x00292090u && t.friendly[1] == 0x002915C8u); }
    { Targets t; CHECK(parse_targets("2A95B8,2A8B70;292090,2915C8", &t) && t.ranked[1] == 0x2A8B70u && t.friendly[1] == 0x2915C8u); }
    { Targets t; CHECK(parse_targets("0x1000;0x2000", &t) && t.ranked[0] == 0x1000u && t.ranked[1] == 0 && t.friendly[0] == 0x2000u && t.friendly[1] == 0); }
    { Targets t; CHECK(!parse_targets("", &t) && !parse_targets("1000", &t) && !parse_targets("1000;", &t) && !parse_targets("1,2,3;4", &t) && !parse_targets("x;y", &t)
                       && !parse_targets("1;2;3", &t) && !parse_targets("0;5", &t) && t.ranked[0] == 0x002A95B8u); }
    CHECK(on_flag("1") && !on_flag("0") && !on_flag("") && !on_flag(nullptr) && !on_flag("11") && !on_flag("yes"));
    CHECK(off_flag("0") && !off_flag("1") && !off_flag(nullptr) && !off_flag(""));

    // ---- the room's kind ----
    CHECK(kind_now(10000, 0, 0) == Kind::Unknown);
    CHECK(kind_now(10000, 9500, 0) == Kind::Ranked);
    CHECK(kind_now(10000, 0, 9990) == Kind::Friendly);
    CHECK(kind_now(10000, 7000, 0) == Kind::Unknown);                  // stale (> kFreshMs)
    CHECK(kind_now(10000, 9000, 9900) == Kind::Friendly);              // both fresh: the more recent scene (the Friendly room replaced an earlier menu)
    CHECK(kind_now(10000, 9950, 9100) == Kind::Ranked);
    CHECK(kind_now(10000, 12000, 0) == Kind::Unknown);                 // a clock reading from the future never counts
    {
        RoomKind rk;
        CHECK(!rk.see(0, Kind::Ranked) && rk.kind == Kind::Unknown);   // no room: nothing
        CHECK(rk.see(41, Kind::Ranked) && rk.kind == Kind::Ranked);
        CHECK(!rk.see(41, Kind::Unknown) && rk.kind == Kind::Ranked);  // the fight hides both scenes: the kind stays
        CHECK(!rk.see(41, Kind::Ranked));
        CHECK(!rk.see(42, Kind::Unknown) && rk.kind == Kind::Unknown);  // another room starts unknown
        CHECK(rk.see(42, Kind::Friendly) && rk.kind == Kind::Friendly);
        CHECK(!rk.see(0, Kind::Unknown) && rk.kind == Kind::Unknown && rk.room == 0);
    }

    // ---- the rules ----
    for (bool on : {false, true}) {   // Friendly and Unknown rooms: exactly as before test14, whatever JSP_ROLLBACK_RANKED says
        for (Kind k : {Kind::Friendly, Kind::Unknown}) {
            const Policy p = policy(k, on);
            CHECK(p.link && p.after_menu && p.rearm && !p.no_late_arm);
            CHECK(arm_ok(p, true) && arm_ok(p, false));
        }
    }
    { const Policy p = policy(Kind::Ranked, false); CHECK(!p.link && !p.after_menu && !p.rearm); }   // default: no rollback link in a ranked room
    { const Policy p = policy(Kind::Ranked, true);                                                  // JSP_ROLLBACK_RANKED=1
      CHECK(p.link && !p.after_menu && !p.rearm && p.no_late_arm);
      CHECK(arm_ok(p, false) && !arm_ok(p, true)); }                                              // never started in a fight already on screen

    // ---- score uploads: held exactly while a session runs ----
    CHECK(hold_uploads(true, true) && !hold_uploads(true, false) && !hold_uploads(false, true) && !hold_uploads(false, false));
    {   // a ranked match: a predicted KO at tick 300 that a rollback undoes, the confirmed KO at tick 420, the session ends at 425 (its last tick),
        // the game's result scene asks to upload on its own ticks. The game here asks on EVERY tick from its first KO (worst case), the re-run included.
        int sent = 0, sent_tick = -1, held = 0;
        auto tick = [&](int t, bool running, bool game_saw_ko) {
            if (!game_saw_ko) return;
            if (hold_uploads(true, running)) { held++; return; }
            if (!sent) sent_tick = t;
            sent++;
        };
        for (int t = 290; t < 310; t++) tick(t, true, t >= 300);     // predicted KO: the game asks, held
        for (int t = 300; t < 310; t++) tick(t, true, false);        // the rollback re-runs those ticks without the KO
        for (int t = 310; t <= 425; t++) tick(t, true, t >= 420);    // the confirmed KO, still inside the session: held
        tick(500, false, true);                                     // the game's own result scene, after the session: sent once (the game's own retry rules)
        CHECK(held > 0 && sent == 1 && sent_tick == 500);
    }

    // ---- own pad -> own fighter for a ranked room (the same session-start test as Friendly Match) ----
    // Two PCs, room owner = record 0 = rollback slot 0 (it hosts), the matched player = record 1 = rollback slot 1, two COM partners; every 2 + 2 team
    // layout, also the ones where the builder gives the joiner net slot 0 (the test8 swap: a port = net slot rule drove the other PC's fighter).
    {
        const uint8_t com[4] = {0, 0, 1, 1};
        const uint16_t rm[4] = {7, 12, 0, 0};   // member ids as the room gives them (owner first)
        int layouts = 0, swapped = 0;
        for (int mask = 0; mask < 16; mask++) {
            uint8_t team[4]; for (int r = 0; r < 4; r++) team[r] = (uint8_t)((mask >> r) & 1);
            Fight f;
            if (!build(team, com, rm, &f)) continue;
            layouts++;
            int8_t port[4];
            CHECK(jnf::net_ports(f.net, f.pm, rm, com, 0x3u, port) == jnf::MAP_OK);
            for (int pc = 0; pc < 2; pc++) CHECK(jnf::own_pad_ok(port, f.net, f.me_of_rec[pc], pc));   // each PC: its own record = its rollback slot
            CHECK(!jnf::own_pad_ok(port, f.net, f.me_of_rec[0], 1) && !jnf::own_pad_ok(port, f.net, f.me_of_rec[1], 0));   // never the other PC's fighter
            // the test8 rule (port = net slot, no member map): wrong exactly when the joiner got net slot 0
            const int8_t ident[4] = {0, 1, 2, 3};
            const bool joiner_first = f.net[f.me_of_rec[1]] == 0;
            if (joiner_first) { swapped++; CHECK(!jnf::own_pad_ok(ident, f.net, f.me_of_rec[0], 0) && !jnf::own_pad_ok(ident, f.net, f.me_of_rec[1], 1)); }
            else CHECK(jnf::own_pad_ok(ident, f.net, f.me_of_rec[0], 0) && jnf::own_pad_ok(ident, f.net, f.me_of_rec[1], 1));
        }
        CHECK(layouts == 6 && swapped > 0);
    }
    {   // a ranked partner room (2 + 2 humans, every PC its own record): all 4 PCs, every 2 + 2 layout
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
            for (int pc = 0; pc < 4; pc++) {
                CHECK(jnf::own_pad_ok(port, f.net, f.me_of_rec[pc], pc));
                for (int other = 0; other < 4; other++) if (other != pc) CHECK(!jnf::own_pad_ok(port, f.net, f.me_of_rec[pc], other));
            }
        }
        CHECK(layouts == 6);
    }
    {   // refusals stay refusals: a stranger's member id (a stale fighter) or a missing human never maps, so the session is refused and the game's netcode plays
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
