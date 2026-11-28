// Host test of online 1 vs 1 (installer/port/jsp/jsp_net_1v1.h): the settings, the wire format, the host-decides agreement (loss, reorder,
// duplicates, stale links, switches off, the start block and the cooldown, and that both PCs build the same mode whenever the host may start),
// the room write at the battle builder's entry, the world write at its leave against a model of the builder 0x002EEE90, and that every PC's
// pad still drives its own fighter (jnf::net_ports on the fighters the world write leaves). No game, no GPU.
#include "../port/jsp/jsp_net_1v1.h"
#include "../port/jsp/jsp_net_pick_own.h"
#include <cstdio>
#include <cstring>
#include <deque>
#include <random>
#include <algorithm>
#include <vector>

static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
using namespace jsp1;

// ---- 1. settings ----
static void test_settings()
{
    CHECK(switch_on(nullptr) && switch_on("") && switch_on("1") && switch_on("yes") && !switch_on("0") && switch_on("00"));
    CHECK(mode_from(nullptr) == TWO && mode_from("") == TWO && mode_from("2v2") == TWO && mode_from("2") == TWO && mode_from("1v2") == TWO);
    CHECK(mode_from("1v1") == ONE && mode_from("1V1") == ONE && mode_from("1") == ONE && mode_from("1v1x") == TWO && mode_from("11") == TWO);
    CHECK(host_mode(nullptr, "1v1") == ONE && host_mode("0", "1v1") == TWO && host_mode("1", nullptr) == TWO && host_mode("", "2v2") == TWO);
    CHECK(!std::strcmp(tag_text(ONE), "1v1") && !std::strcmp(tag_text(TWO), "2v2"));
    jspk::Pick by[4];
    by[0].mode = jspk::TOGETHER; by[0].room = true;
    force_versus(by);
    CHECK(jspk::agreed_mode(by) == jspk::VERSUS);
    by[0].mode = jspk::VERSUS; by[0].room = true; force_versus(by); CHECK(jspk::agreed_mode(by) == jspk::VERSUS);
}

// ---- 2. wire ----
static void test_wire()
{
    for (int f = 0; f < 4; f++)
        for (int mo = 0; mo < 2; mo++) {
            Msg m; m.session = 0xA1B2C3D4u; m.rev = 0x1234; m.mode = (Mode)mo; m.ack = f & 1; m.off = (f & 2) != 0;
            uint8_t b[kMsgLen]; encode(m, b);
            Msg d; CHECK(decode(b, kMsgLen, &d));
            CHECK(d.session == m.session && d.rev == m.rev && d.mode == m.mode && d.ack == m.ack && d.off == m.off);
            for (size_t n = 0; n < kMsgLen; n++) CHECK(!decode(b, n, &d));
            for (size_t i = 0; i < kMsgLen; i++)
                for (int bit = 0; bit < 8; bit++) { uint8_t c[kMsgLen]; std::memcpy(c, b, kMsgLen); c[i] ^= (uint8_t)(1 << bit); CHECK(!decode(c, kMsgLen, &d)); }
        }
    Msg d; uint8_t b[kMsgLen];
    Msg z; z.session = 0; z.rev = 1; encode(z, b); CHECK(!decode(b, kMsgLen, &d));   // tag 0
    Msg r0; r0.session = 5; r0.rev = 0; encode(r0, b); CHECK(!decode(b, kMsgLen, &d));   // rev 0
    Msg ok; ok.session = 5; ok.rev = 1; encode(ok, b);
    { uint8_t c[kMsgLen]; std::memcpy(c, b, kMsgLen); c[8] = 2; c[10] = 0x4F; for (size_t i = 0; i < kMsgLen - 1; i++) c[10] ^= c[i]; CHECK(!decode(c, kMsgLen, &d)); }   // mode 2
    { uint8_t c[kMsgLen]; std::memcpy(c, b, kMsgLen); c[9] |= 4; c[10] = 0x4F; for (size_t i = 0; i < kMsgLen - 1; i++) c[10] ^= c[i]; CHECK(!decode(c, kMsgLen, &d)); }   // reserved flag
    std::mt19937 r(7); int passed = 0;
    for (int i = 0; i < 20000; i++) { uint8_t g[kMsgLen]; for (auto& x : g) x = (uint8_t)r(); if (decode(g, kMsgLen, &d)) passed++; }
    CHECK(passed == 0);
}

// ---- 2. the agreement ----
struct Pair {
    ModeLink h, j;
    void open(uint32_t s, bool hon, bool jon, Mode choice, uint64_t now) { h.open(s, true, hon, now); j.open(s, false, jon, now); h.set_choice(choice); }
};
static void deliver(ModeLink& from, ModeLink& to, uint64_t now) { Msg m; if (from.take(now, &m)) { uint8_t b[kMsgLen]; encode(m, b); to.receive_bytes(b, kMsgLen, now); } }

static void test_agreement_basic()
{
    const uint32_t S = 0x1234;
    {   // 1 vs 1 offered, both on: blocked until the ack, then both 1 vs 1
        Pair p; p.open(S, true, true, ONE, 0);
        CHECK(p.h.block_start(0) && p.h.applied(0) == TWO && p.j.applied(0) == TWO);
        deliver(p.h, p.j, 0);
        CHECK(p.j.applied(0) == ONE && p.h.applied(1) == TWO && p.h.block_start(1));
        deliver(p.j, p.h, 1);
        CHECK(p.h.applied(2) == ONE && !p.h.block_start(2) && p.j.applied(2) == ONE);
        CHECK(!p.h.block_start(1 + kFreshMs) && p.h.block_start(2 + kFreshMs) && p.h.applied(2 + kFreshMs) == ONE);   // a stale ack holds the start again
        CHECK(p.j.applied(kHoldMs - 1) == ONE && p.j.applied(kHoldMs) == TWO && p.j.applied_until(0) == kHoldMs);       // the joiner's 1v1 expires without offers
        deliver(p.h, p.j, 600); deliver(p.j, p.h, 600 + kFreshMs); CHECK(!p.h.block_start(600 + kFreshMs));
        Msg m; CHECK(!p.j.take(3, &m));
        CHECK(!p.h.take(3, &m) && !p.h.take(1099, &m) && p.h.take(1100, &m) && m.rev == p.h.rev() && m.mode == ONE && !m.ack);   // resend every kResendMs
    }
    {   // 2 vs 2 (the default): no block at all, both 2 vs 2
        Pair p; p.open(S, true, true, TWO, 0);
        CHECK(!p.h.block_start(0) && p.h.applied(0) == TWO);
        deliver(p.h, p.j, 0); deliver(p.j, p.h, 0);
        CHECK(p.h.applied(0) == TWO && p.j.applied(0) == TWO && !p.h.block_start(0));
        p.h.close(10); p.j.close(10); CHECK(!p.h.block_start(10));   // no cooldown either
    }
    {   // the joiner's switch off: its ack says so, both 2 vs 2, the block opens
        Pair p; p.open(S, true, false, ONE, 0);
        deliver(p.h, p.j, 0); CHECK(p.j.applied(0) == TWO);
        deliver(p.j, p.h, 0); CHECK(p.h.peer_off() && p.h.applied(0) == TWO && !p.h.block_start(0));
    }
    {   // the host's switch off: it never offers 1 vs 1
        Pair p; p.open(S, false, true, ONE, 0);
        CHECK(p.h.choice() == TWO && !p.h.block_start(0));
        deliver(p.h, p.j, 0); deliver(p.j, p.h, 0);
        CHECK(p.h.applied(0) == TWO && p.j.applied(0) == TWO);
    }
    {   // another link's messages change nothing; a joiner's message never acts as the host's (and back)
        Pair p; p.open(S, true, true, ONE, 0);
        Msg m; CHECK(p.h.take(0, &m));
        m.session = S + 1; CHECK(!p.j.receive(m, 0) && p.j.held_rev() == 0);
        m.session = S; m.ack = true; CHECK(!p.j.receive(m, 0) && p.j.held_rev() == 0);
        Msg a; a.session = S; a.rev = p.h.rev(); a.mode = ONE; a.ack = false; CHECK(!p.h.receive(a, 0) && p.h.applied(0) == TWO);
        a.ack = true; a.rev = (uint16_t)(p.h.rev() + 1); CHECK(!p.h.receive(a, 0) && p.h.applied(0) == TWO);
    }
    {   // a change of choice: a new rev; blocked again until the new ack; a late duplicate of the old rev does not bring 1 vs 1 back
        Pair p; p.open(S, true, true, ONE, 0);
        deliver(p.h, p.j, 0); deliver(p.j, p.h, 0); CHECK(p.h.applied(0) == ONE);
        p.h.set_choice(TWO);
        CHECK(p.h.applied(1) == TWO && p.h.block_start(1) && p.j.applied(1) == ONE);
        deliver(p.h, p.j, 1); CHECK(p.j.applied(1) == TWO);
        deliver(p.j, p.h, 1); CHECK(!p.h.block_start(1) && p.h.applied(1) == TWO);
        Msg old; old.session = S; old.rev = 2; old.mode = ONE; CHECK(p.j.receive(old, 2) && p.j.applied(2) == TWO);
    }
    {   // close: both keep the agreed mode kHoldMs (the joiner from the host's last offer); the host's cooldown outlasts it, also on a new link
        Pair p; p.open(S, true, true, ONE, 0);
        deliver(p.h, p.j, 0); deliver(p.j, p.h, 0);
        p.h.close(1000); p.j.close(1000);
        CHECK(!p.h.is_open() && p.h.applied(1000) == ONE && p.h.applied(1000 + kHoldMs) == TWO && p.h.applied_until(1000) == 1000 + kHoldMs);
        CHECK(p.j.applied(kHoldMs - 1) == ONE && p.j.applied(kHoldMs) == TWO);
        CHECK(p.h.block_start(1000) && p.h.block_start(1000 + kCooldownMs - 1) && !p.h.block_start(1000 + kCooldownMs));
        p.h.open(S + 1, true, true, 1001); p.j.open(S + 1, false, true, 1001);
        CHECK(p.h.block_start(1001) && p.h.applied(1001) == ONE && p.j.applied(1001) == ONE);   // the kept mode survives a new link's open
        p.h.set_choice(TWO); deliver(p.h, p.j, 1002); CHECK(p.j.applied(1002) == TWO);         // the new link's own answer wins once it has one
        ModeLink t; t.open(S, true, true, 0); t.close(5); CHECK(!t.block_start(5));
    }
    {   // the joiner's link closed first: its acks stop and the host's start is held again after kFreshMs; the joiner keeps 1v1 kHoldMs
        Pair p; p.open(S, true, true, ONE, 0);
        deliver(p.h, p.j, 0); deliver(p.j, p.h, 10);
        CHECK(!p.h.block_start(10) && p.h.applied(10) == ONE);
        p.j.close(100); CHECK(p.j.applied(100) == ONE && p.j.applied(kHoldMs) == TWO);
        for (uint64_t t = 100; t < 10000; t += 100) deliver(p.h, p.j, t);
        CHECK(!p.h.block_start(10 + kFreshMs) && p.h.block_start(11 + kFreshMs) && p.h.block_start(9999) && p.h.link_block(9999));
    }
    {   // the built reports and the start check
        Pair p; p.open(S, true, true, ONE, 0);
        p.h.set_built(3, ONE, 0); p.j.set_built(3, TWO, 0);
        Report r; uint8_t b[kReportLen];
        CHECK(p.h.take_report(0, &r)); encode_report(r, b); CHECK(p.j.receive_report_bytes(b, kReportLen));
        CHECK(p.j.take_report(0, &r)); encode_report(r, b); CHECK(p.h.receive_report_bytes(b, kReportLen));
        CHECK(!p.h.take_report(1, &r) && p.h.take_report(kResendMs, &r));
        Mode hm = TWO, jm = TWO, x = TWO;
        CHECK(p.h.peer_built(3, &jm) && jm == TWO && p.j.peer_built(3, &hm) && hm == ONE && !p.h.peer_built(4, &x));
        CHECK(start_check(ONE, true, jm) && start_check(TWO, true, hm));   // both refuse
        CHECK(!start_check(ONE, true, ONE) && !start_check(TWO, true, TWO) && !start_check(TWO, false, TWO) && start_check(ONE, false, TWO));
        Report z; z.session = 0; encode_report(z, b); Report d; CHECK(!decode_report(b, kReportLen, &d));
        Report o; o.session = S + 1; o.match = 3; o.mode = TWO; CHECK(!p.h.receive_report(o));   // another link's
        for (size_t i = 0; i < kReportLen; i++) { encode_report(r, b); b[i] ^= 0x10; CHECK(!decode_report(b, kReportLen, &d)); }
    }
    {   // the latch
        FightLatch l;
        CHECK(l.take(true, ONE) == ONE && l.take(false, TWO) == TWO);   // nothing latched: the mode now
        l.room(TWO, 0); l.cross(ONE, 100); l.room(ONE, 200); CHECK(l.take(true, TWO) == ONE);   // the host: its Cross
        l.room(ONE, 0); l.room(TWO, 50); CHECK(l.take(false, ONE) == TWO);                      // the joiner: its last room frame
        l.cross(ONE, 0); l.room(TWO, kLatchMs + 1); CHECK(l.take(true, ONE) == TWO);            // an old Cross does not count
        CHECK(l.take(true, TWO) == TWO);                                                        // cleared
    }
    {   // the give-up timer
        BlockTimer bt;
        CHECK(!bt.step(true, 0) && !bt.step(true, kGiveUpMs - 1) && bt.step(true, kGiveUpMs) && !bt.step(false, kGiveUpMs + 1) && !bt.step(true, kGiveUpMs + 2));
    }
}

// Wire refusal checks for the agreement messages over a lossy, reordering, duplicating link. The invariant: whenever the host may start
// (no block), both PCs would build the same mode.
static void test_agreement_random()
{
    for (int seed = 1; seed <= 300; seed++) {
        std::mt19937 r((unsigned)seed);
        const bool hon = r() % 5 != 0, jon = r() % 5 != 0;
        const Mode want = r() % 4 ? ONE : TWO;
        Pair p; p.open(0x9000u + (uint32_t)seed, hon, jon, want, 0);
        struct Fly { uint64_t at; bool to_j; uint8_t b[kMsgLen]; };
        std::vector<Fly> fly;
        const int loss = (int)(r() % 60);
        int starts = 0, mismatches = 0;
        bool changed = false;
        for (uint64_t t = 0; t < 30000; t += 10) {
            if (!changed && t > 8000 && r() % 400 == 0) { p.h.set_choice(p.h.choice() == ONE ? TWO : ONE); changed = true; }
            for (int side = 0; side < 2; side++) {
                Msg m;
                ModeLink& from = side ? p.j : p.h;
                if (from.take(t, &m))
                    for (int copy = 0; copy < (r() % 8 == 0 ? 2 : 1); copy++) {
                        if ((int)(r() % 100) < loss) continue;
                        Fly f; f.at = t + 5 + r() % 400; f.to_j = side == 0; encode(m, f.b); fly.push_back(f);
                    }
            }
            for (size_t i = 0; i < fly.size();) {
                if (fly[i].at <= t) { (fly[i].to_j ? p.j : p.h).receive_bytes(fly[i].b, kMsgLen, t); fly[i] = fly.back(); fly.pop_back(); }
                else i++;
            }
            if (!p.h.block_start(t)) { starts++; if (p.h.applied(t) != p.j.applied(t)) mismatches++; }
        }
        CHECK(mismatches == 0);
        if (loss < 50) CHECK(starts > 0);
    }
}

// ---- the whole fight: host start, start-to-build delays, closes on one side only, late opens, the give-up, the latch, the reports ----
// Two PCs, each with its own ModeLink (the glue's g_one), FightLatch and give-up timer, a lossy link with delays, and the glue's rules:
// the host's gate (block_start, plus the planning block while a 1 vs 1 link is planned but not open), the 15 s give-up (the link closes, the
// room plays 2 vs 2), a link that opens on the joiner up to 300 ms after the host (the plan's trip), closes on one side only (the other side
// notices after up to 60 s, as native_maintain's bad-match count can take), and a fight: the host's Cross latches, the joiner's last room
// frame comes one trip later, each builder runs 0..4 s after that. Asserted for every fight: both PCs built the same mode, or (both still on
// one rollback link at the session start) the start check refuses on at least one PC (its Cancel ends the match on the other one too).
static void test_fight_sim(bool latch)
{
    int fights = 0, ones = 0, refused = 0, silent_bad = 0, rollback_bad = 0, giveups = 0;
    for (int seed = 1; seed <= 400; seed++) {
        std::mt19937 r((unsigned)(seed * 7919));
        const int loss = (int)(r() % 40);
        const Mode offer_setting = r() % 5 ? ONE : TWO;
        ModeLink H, J; FightLatch HL, JL; BlockTimer HB;
        uint32_t sess = 0, next_sess = 0x100u * (uint32_t)seed;
        // link state per side: 0 none, 1 planning (host only: opened, not met yet), 2 open
        int hs = 0, js = 0; uint64_t j_open_at = 0, j_close_at = 0, h_close_at = 0, plan_at = 0;
        bool given_up = false;
        uint32_t match = 0;
        struct Fly { uint64_t at; bool to_j; bool report; uint8_t b[kReportLen]; uint32_t s; };
        std::vector<Fly> fly;
        // a pending fight
        bool fight = false; uint64_t j_frame_at = 0, h_build_at = 0, j_build_at = 0, start_at = 0; Mode hb = TWO, jb = TWO; bool hb_done = false, jb_done = false;
        uint64_t next_cross = 2000 + r() % 3000;
        for (uint64_t t = 0; t < 120000; t += 10) {
            // the native link: the host plans as soon as it has none (native_poll); the two meet only once the joiner has none either
            if (hs == 0 && !fight) { hs = 1; plan_at = t + 200 + r() % 800; }
            if (hs == 1 && js == 0 && t >= plan_at) {
                sess = ++next_sess; H.open(sess, true, true, t); H.set_choice(given_up ? TWO : offer_setting); hs = 2;
                j_open_at = t + r() % 300;
            }
            if (hs == 2 && js == 0 && j_open_at && t >= j_open_at) { J.open(sess, false, true, t); js = 2; j_open_at = 0; }
            // random closes on one side only; the other side notices later
            if (hs == 2 && js == 2 && !h_close_at && !j_close_at && r() % 3000 == 0) {
                if (r() % 2) { H.close(t); hs = 0; j_close_at = t + 500 + r() % 60000; }   // the joiner's link lingers
                else { J.close(t); js = 0; h_close_at = t + 500 + r() % 60000; }            // the host's link lingers
            }
            if (j_close_at && t >= j_close_at) { if (js == 2) J.close(t); js = 0; j_close_at = 0; }
            if (h_close_at && t >= h_close_at) { if (hs == 2) H.close(t); hs = 0; h_close_at = 0; }
            // messages
            auto send = [&](ModeLink& from, bool to_j) {
                Msg m; if (from.take(t, &m) && (int)(r() % 100) >= loss) { Fly f; f.at = t + 10 + r() % 300; f.to_j = to_j; f.report = false; encode(m, f.b); f.s = sess; fly.push_back(f); }
                Report rp; if (from.take_report(t, &rp) && (int)(r() % 100) >= loss) { Fly f; f.at = t + 10 + r() % 300; f.to_j = to_j; f.report = true; encode_report(rp, f.b); f.s = sess; fly.push_back(f); }
            };
            if (hs == 2) send(H, true);
            if (js == 2) send(J, false);
            for (size_t i = 0; i < fly.size();) {
                if (fly[i].at > t) { i++; continue; }
                ModeLink& to = fly[i].to_j ? J : H;
                const bool up = fly[i].to_j ? js == 2 : hs == 2;
                if (up) { if (fly[i].report) to.receive_report_bytes(fly[i].b, kReportLen); else to.receive_bytes(fly[i].b, kMsgLen, t); }
                fly[i] = fly.back(); fly.pop_back();
            }
            // the host's gate and give-up (glue: the planning block while its 1 vs 1 link is planned but not open)
            const bool plan_block = hs == 1 && !given_up && offer_setting == ONE;
            const bool blocked = H.block_start(t) || plan_block;
            if (HB.step(H.link_block(t) || plan_block, t)) {   // the glue closes the link and gives 1 vs 1 up for the room
                given_up = true; giveups++;
                if (hs == 2) { H.close(t); j_close_at = t + 500 + r() % 2000; }
                hs = 0;
            }
            // room frames (the latch) while no fight is on its way
            if (!fight) { HL.room(H.applied(t), t); JL.room(J.applied(t), t); }
            // the host presses Cross now and then (the room page); only a Cross that passes the gate starts the fight
            if (!fight && t >= next_cross) {
                next_cross = t + 500 + r() % 4000;
                if (!blocked) {
                    HL.cross(H.applied(t), t);
                    fight = true; start_at = t;
                    j_frame_at = t + 20 + r() % 300;   // the start reaches the joiner: its last room frame
                    h_build_at = t + r() % 4000; j_build_at = j_frame_at + r() % 4000; hb_done = jb_done = false;
                }
            }
            if (fight && t < j_frame_at) JL.room(J.applied(t), t);
            if (fight && !hb_done && t >= h_build_at) { hb = latch ? HL.take(true, H.applied(t)) : H.applied(t); hb_done = true; if (H.is_open()) H.set_built(match, hb, t); }
            if (fight && !jb_done && t >= j_build_at) { jb = latch ? JL.take(false, J.applied(t)) : J.applied(t); jb_done = true; if (J.is_open()) J.set_built(match, jb, t); }
            // the session start, 3 s after both builds: a rollback session needs both on one open link
            if (fight && hb_done && jb_done && t >= std::max(h_build_at, j_build_at) + 3000) {
                fights++; if (hb == ONE) ones++;
                const bool rollback = hs == 2 && js == 2;
                if (rollback) {
                    Mode pm = TWO;
                    const bool hp = H.peer_built(match, &pm); const char* hr = start_check(hb, hp, pm);
                    const bool jp = J.peer_built(match, &pm); const char* jr = start_check(jb, jp, pm);
                    if (hr || jr) refused++;
                    else if (hb != jb) rollback_bad++;
                } else if (hb != jb) silent_bad++;
                fight = false; match++; next_cross = t + 1000 + r() % 3000;
            }
            (void)start_at;
        }
    }
    std::printf("  fight sim (%s): %d fights (%d 1v1), %d refused, %d give-ups, %d silent mismatches, %d rollback mismatches\n", latch ? "latched" : "NO latch, the check alone", fights, ones, refused, giveups, silent_bad, rollback_bad);
    CHECK(rollback_bad == 0);   // the required start check catches every mismatch a rollback session would see
    if (latch) CHECK(silent_bad == 0 && fights > 1000 && ones > 300);
    else CHECK(silent_bad > 0);   // the control: building with the live mode (the reviewed e461215) gives the one-sided-close mismatches the latch removes
}

// ---- 3 / 4. the room write, a model of the builder, the world write, the fighter map ----
struct Rec { uint16_t member; uint8_t team; bool com; uint16_t fighter; };
static void room_image(uint8_t img[jspk::kRoomSize], const Rec rec[4], uint32_t sup0 = 0x0C9, uint32_t sup1 = 0x0D0)
{
    std::memset(img, 0, jspk::kRoomSize);
    for (int i = 0; i < 4; i++) {
        uint8_t* q = img + jspk::kOffRecords + jspk::kRecSize * (uint32_t)i;
        jspk::put_be16(q + jspk::kRecMember, rec[i].member);
        jspk::put_be16(q + jspk::kRecFighter, rec[i].fighter);
        q[jspk::kRecTeam] = rec[i].team;
        q[jspk::kRecCom] = rec[i].com ? 1 : 0;
        q[0x17] = (uint8_t)(0x40 + i);   // a field the writes never touch
        jspk::put_be16(q + jspk::kRecSupport, (uint16_t)(rec[i].team == 1 ? sup1 : sup0));
        img[jspk::kOffSlotTeam + i] = rec[i].team <= 1 ? rec[i].team : 2;
    }
    jspk::put_be32(img + jspk::kOffTeamSupport0, sup0); jspk::put_be32(img + jspk::kOffTeamSupport1, sup1);
}
static uint8_t rec_team(const uint8_t* img, int i) { return img[jspk::kOffRecords + jspk::kRecSize * (uint32_t)i + jspk::kRecTeam]; }

// The builder 0x002EEE90 as the lift shows it: the world reset (units blank), team passes 0 then 1, records 0..3, at most 2 a team (the check
// at the loop top), team byte 0 / 1 only in its pass, any other byte in both passes (no unit team then); role 1 / 2 by the team's count; a human
// gets driver 2 and the next net slot, a COM driver 3 and none; supports units 4 / 5 (role 3) at the list's third entry. Both copies.
static void build_world(const uint8_t img[jspk::kRoomSize], uint8_t w[kWorldSpan], uint32_t garbage_seed = 1)
{
    std::mt19937 g(garbage_seed);
    for (uint32_t i = 0; i < kWorldSpan; i++) w[i] = (uint8_t)g();   // what the write must not depend on
    uint8_t units[kUnits][kUnitSize];
    for (auto& u : units) { for (auto& b : u) b = (uint8_t)g(); unit_blank(u); }
    uint8_t teams[2][kTeamSize];
    for (auto& t : teams) { std::memset(t, 0, kTeamSize); for (uint32_t j = 0; j < kTeamSlots; j++) w_put32(t + kTeamList + 4 * j, 0xFFFFFFFFu); w_put32(t + 0x14, 3); }
    int idx = 0, net = 0;
    for (uint32_t t = 0; t < 2; t++) {
        int count = 0;
        for (int r = 0; r < 4; r++) {
            if (count > 1) break;
            const uint8_t* q = img + jspk::kOffRecords + jspk::kRecSize * (uint32_t)r;
            const uint8_t tb = q[jspk::kRecTeam];
            if ((tb == 0 && t != 0) || (tb == 1 && t != 1)) continue;
            uint8_t* u = units[idx];
            jspk::put_be16(u, jspk::be16(q + jspk::kRecFighter));
            if (tb <= 1) w_put32(u + kUTeam, tb);
            w_put32(u + kURole, count == 0 ? kRoleLeader : kRolePartner);
            u[kUMember] = q[jspk::kRecMember]; u[kUMember + 1] = q[jspk::kRecMember + 1];
            w_put32(u + 0x5C, (uint32_t)(int8_t)q[0x17]);
            if (!q[jspk::kRecCom]) { w_put32(u + 0x1C, 0); w_put32(u + kUNet, (uint32_t)net++); w_put32(u + kUDriver, kDriverHuman); }
            else { w_put32(u + kUNet, 0xFFFFFFFFu); w_put32(u + 0x14, 0xC); w_put32(u + kUDriver, kDriverCom); w_put32(u + 0x18, 0xFFFFFFFFu); }
            w_put32(teams[t] + kTeamList + 4 * (uint32_t)count, (uint32_t)idx);
            idx++; count++;
        }
    }
    for (uint32_t t = 0; t < 2; t++) {   // supports
        uint8_t* u = units[4 + t];
        jspk::put_be16(u, (uint16_t)jspk::be32(img + (t ? jspk::kOffTeamSupport1 : jspk::kOffTeamSupport0)));
        w_put32(u + kURole, kRoleSupport); w_put32(u + kUTeam, t); w_put32(u + kUDriver, kDriverCom);
        w_put32(teams[t] + kTeamList + 8, 4 + t);
    }
    for (uint32_t t = 0; t < 2; t++) { std::memcpy(w + kWTeams + kTeamSize * t, teams[t], kTeamSize); std::memcpy(w + kWTeams2 + kTeamSize * t, teams[t], kTeamSize); }
    for (uint32_t k = 0; k < kUnits; k++) { std::memcpy(w + kWUnits + kUnitSize * k, units[k], kUnitSize); std::memcpy(w + kWUnits2 + kUnitSize * k, units[k], kUnitSize); }
}
static int32_t team_entry(const uint8_t* w, uint32_t t, uint32_t j, uint32_t base = kWTeams) { return w_s32(w + base + kTeamSize * t + kTeamList + 4 * j); }
// 0x00031968: the members of a team, walking its list to the first -1 (skip_support: supports not counted)
static int team_count(const uint8_t* w, uint32_t t, bool skip_support)
{
    int n = 0;
    for (uint32_t j = 0; j < kTeamSlots; j++) {
        const int32_t k = team_entry(w, t, j);
        if (k == -1) break;
        if (skip_support && w_be32(w + kWUnits + kUnitSize * (uint32_t)k + kURole) == kRoleSupport) continue;
        n++;
    }
    return n;
}
// The session start's fighter map on the world (jsp_native_fight_map: player +0x70 net slot, +0x78 member; the room's records).
static jnf::MapErr world_map(const uint8_t* w, const uint8_t* img, int8_t port[4])
{
    int32_t net[jnf::kPlayers]; uint16_t pm[jnf::kPlayers]; uint16_t rm[4]; uint8_t rc[4];
    for (uint32_t k = 0; k < jnf::kPlayers; k++) { const uint8_t* u = w + kWUnits + kUnitSize * k; net[k] = w_s32(u + kUNet); pm[k] = jspk::be16(u + kUMember); }
    for (int r = 0; r < 4; r++) { const uint8_t* q = img + jspk::kOffRecords + jspk::kRecSize * (uint32_t)r; rm[r] = jspk::be16(q + jspk::kRecMember); rc[r] = q[jspk::kRecCom] ? 1 : 0; }
    return jnf::net_ports(net, pm, rm, rc, jspo::plan_seats(2), port);
}
// Own pad -> own fighter for the PC on rollback slot `slot` (= its room record, host 0, joiner 1): its fighter's net slot maps back to it.
static bool own_fighter(const uint8_t* w, const uint8_t* img, int slot)
{
    int8_t port[4];
    if (world_map(w, img, port) != jnf::MAP_OK) return false;
    const uint16_t mem = jspk::be16(img + jspk::kOffRecords + jspk::kRecSize * (uint32_t)slot + jspk::kRecMember);
    for (uint32_t k = 0; k < jnf::kPlayers; k++) {
        const uint8_t* u = w + kWUnits + kUnitSize * k;
        if (w_s32(u + kUNet) >= 0 && jspk::be16(u + kUMember) == mem) return port[w_s32(u + kUNet)] == slot;
    }
    return false;
}

static void one_case(const char* name, const Rec rec[4], Prep want, int moved_want = -1)
{
    uint8_t img[jspk::kRoomSize], before[jspk::kRoomSize];
    room_image(img, rec); std::memcpy(before, img, sizeof img);
    PrepInfo pi;
    const Prep p = prepare_room(img, &pi);
    if (p != want) { std::printf("  case %s: prepare %s\n", name, prep_text(p)); }
    CHECK(p == want);
    if (p != Prep::Ok) { CHECK(!std::memcmp(img, before, sizeof img)); return; }
    if (moved_want >= 0) CHECK(pi.moved == moved_want);
    // only team bytes, slot team bytes and the moved records' supports changed
    for (uint32_t i = 0; i < jspk::kRoomSize; i++) {
        if (img[i] == before[i]) continue;
        const bool rec_field = i >= jspk::kOffRecords && i < jspk::kOffRecords + 4 * jspk::kRecSize &&
                               ((i - jspk::kOffRecords) % jspk::kRecSize == jspk::kRecTeam || (i - jspk::kOffRecords) % jspk::kRecSize == jspk::kRecSupport ||
                                (i - jspk::kOffRecords) % jspk::kRecSize == jspk::kRecSupport + 1);
        CHECK(rec_field || (i >= jspk::kOffSlotTeam && i < jspk::kOffSlotTeam + 4));
    }
    // one human a team, each before its COM
    CHECK(rec_team(img, pi.human[0]) != rec_team(img, pi.human[1]) && rec_team(img, pi.human[0]) <= 1 && rec_team(img, pi.human[1]) <= 1);
    for (int k = 0; k < 2; k++) CHECK(rec_team(img, pi.com_with[k]) == rec_team(img, pi.human[k]) && pi.human[k] < pi.com_with[k]);
    { uint8_t again[jspk::kRoomSize]; std::memcpy(again, img, sizeof img); PrepInfo p2; CHECK(prepare_room(again, &p2) == Prep::Ok && p2.moved == 0 && !std::memcmp(again, img, sizeof img)); }
    // the predicted map of the room (jspo) and the 2 vs 2 world before the drop: every pad on its own fighter
    const jspo::Map m = jspo::predict_map(img, jspo::plan_seats(2));
    uint8_t w[kWorldSpan]; build_world(img, w, 3);
    // the world write; then the map from the world itself
    uint8_t w2[kWorldSpan]; std::memcpy(w2, w, sizeof w);
    DropInfo di;
    CHECK(drop_partners(w2, &di) == Drop::Ok);
    for (uint32_t t = 0; t < 2; t++) {
        CHECK(team_count(w2, t, true) == 1 && team_count(w2, t, false) == 2);   // one fighter and its support
        CHECK(team_entry(w2, t, 0) == di.leader[t] && team_entry(w2, t, 1) == (int32_t)(4 + t) && team_entry(w2, t, 2) == -1 && team_entry(w2, t, 3) == -1);
        CHECK(!std::memcmp(w2 + kWTeams + kTeamSize * t, w2 + kWTeams2 + kTeamSize * t, kTeamSize));
        const uint8_t* du = w2 + kWUnits + kUnitSize * (uint32_t)di.dropped[t];
        CHECK(w_be32(du + kURole) == kRoleNone && w_s32(du + kUNet) == -1 && w_be32(du + kUDriver) == 1 && !std::memcmp(du, w2 + kWUnits2 + kUnitSize * (uint32_t)di.dropped[t], kUnitSize));
        CHECK(!std::memcmp(du + 0x7A, w + kWUnits + kUnitSize * (uint32_t)di.dropped[t] + 0x7A, kUnitSize - 0x7A));   // bytes the builder does not write: kept
    }
    // nothing else of the world changed: the leaders, supports and every other byte
    for (uint32_t i = 0; i < kWorldSpan; i++) {
        if (w[i] == w2[i]) continue;
        bool ok = false;
        for (uint32_t base : { kWTeams, kWTeams2 }) if (i >= base && i < base + 2 * kTeamSize) ok = true;
        for (uint32_t base : { kWUnits, kWUnits2 }) for (int t = 0; t < 2; t++) { const uint32_t a = base + kUnitSize * (uint32_t)di.dropped[t]; if (i >= a && i < a + kUnitSize) ok = true; }
        CHECK(ok);
    }
    // the pad ownership: the 2 humans are records 0 and 1 in every case here (host member 1 = slot 0, joiner member 2 = slot 1)
    CHECK(m.err == jnf::MAP_OK && jspo::own_ok(m, 0) && jspo::own_ok(m, 1));
    CHECK(own_fighter(w, img, 0) && own_fighter(w, img, 1));
    CHECK(own_fighter(w2, img, 0) && own_fighter(w2, img, 1));
    { int8_t port[4]; CHECK(world_map(w2, img, port) == jnf::MAP_OK && port[0] != port[1] && port[0] >= 0 && port[1] >= 0); }
    // idempotent: a second write finds 1 vs 1
    uint8_t w3[kWorldSpan]; std::memcpy(w3, w2, sizeof w2);
    CHECK(drop_partners(w3) == Drop::Already && !std::memcmp(w3, w2, sizeof w2));
    // the same bytes on both PCs: the write is a function of R and W only (another garbage seed changes only the bytes it keeps)
    uint8_t wb[kWorldSpan]; build_world(img, wb, 99); CHECK(drop_partners(wb) == Drop::Ok);
    for (uint32_t t = 0; t < 2; t++) CHECK(!std::memcmp(wb + kWTeams + kTeamSize * t, w2 + kWTeams + kTeamSize * t, kTeamSize));
}

static void test_room_world()
{
    // members 1 (host, record 0) and 2 (joiner, record 1)
    { const Rec r[4] = { { 1, 0, false, 5 }, { 2, 1, false, 6 }, { 0, 0, true, 7 }, { 0, 1, true, 8 } }; one_case("versus already", r, Prep::Ok, 0); }
    { const Rec r[4] = { { 1, 1, false, 5 }, { 2, 1, false, 6 }, { 0, 0, true, 7 }, { 0, 0, true, 8 } }; one_case("humans together on blue", r, Prep::Ok, 2); }
    { const Rec r[4] = { { 1, 0, false, 5 }, { 2, 0, false, 6 }, { 0, 1, true, 7 }, { 0, 1, true, 8 } }; one_case("humans together on red", r, Prep::Ok, 2); }
    { const Rec r[4] = { { 1, 2, false, 5 }, { 2, 2, false, 6 }, { 0, 2, true, 7 }, { 0, 2, true, 8 } }; one_case("teams unset", r, Prep::Ok, 4); }
    { const Rec r[4] = { { 1, 1, false, 5 }, { 2, 0, false, 6 }, { 0, 0, true, 7 }, { 0, 1, true, 8 } }; one_case("versus, COMs crossed", r, Prep::Ok, 0); }
    { const Rec r[4] = { { 2, 0, false, 5 }, { 1, 0, false, 6 }, { 0, 1, true, 7 }, { 0, 1, true, 8 } }; one_case("member ids reversed", r, Prep::Ok, 2); }
    // refusals: nothing written
    { const Rec r[4] = { { 0, 0, true, 7 }, { 0, 1, true, 8 }, { 1, 0, false, 5 }, { 2, 1, false, 6 } }; one_case("COMs first", r, Prep::NoOrder); }
    { const Rec r[4] = { { 1, 0, false, 5 }, { 2, 1, false, 6 }, { 3, 0, false, 7 }, { 0, 1, true, 8 } }; one_case("3 humans", r, Prep::NotTwoHumans); }
    { const Rec r[4] = { { 1, 0, false, 5 }, { 0, 1, true, 6 }, { 0, 0, true, 7 }, { 0, 1, true, 8 } }; one_case("1 human", r, Prep::NotTwoHumans); }
    { const Rec r[4] = { { 1, 0, false, 5 }, { 1, 1, false, 6 }, { 0, 0, true, 7 }, { 0, 1, true, 8 } }; one_case("same member twice", r, Prep::NotTwoHumans); }
    { const Rec r[4] = { { 1, 0, false, 5 }, { 0, 1, false, 6 }, { 0, 0, true, 7 }, { 0, 1, true, 8 } }; one_case("member 0 not a COM", r, Prep::NotTwoHumans); }
    {   // a human between the COMs: one way still works (record 0 human, 1 COM, 2 human, 3 COM)
        const Rec r[4] = { { 1, 0, false, 5 }, { 0, 0, true, 7 }, { 2, 1, false, 6 }, { 0, 1, true, 8 } };
        uint8_t img[jspk::kRoomSize]; room_image(img, r); PrepInfo pi;
        CHECK(prepare_room(img, &pi) == Prep::Ok && pi.moved == 0 && pi.com_with[0] == 1 && pi.com_with[1] == 3);
        uint8_t w[kWorldSpan]; build_world(img, w); CHECK(drop_partners(w) == Drop::Ok && team_count(w, 0, true) == 1 && team_count(w, 1, true) == 1);
        // a 2-player plan's seats are records 0 and 1: the session start refuses this room (a human outside the seats), as it does in 2 vs 2
        int8_t port[4]; CHECK(world_map(w, img, port) == jnf::MAP_EXTRA && !own_fighter(w, img, 0));
    }
    {   // the moved record takes its new team's support
        const Rec r[4] = { { 1, 1, false, 5 }, { 2, 1, false, 6 }, { 0, 0, true, 7 }, { 0, 0, true, 8 } };
        uint8_t img[jspk::kRoomSize]; room_image(img, r, 0x0C9, 0x0D0); PrepInfo pi;
        CHECK(prepare_room(img, &pi) == Prep::Ok);
        for (int i = 0; i < 4; i++) {
            const uint8_t* q = img + jspk::kOffRecords + jspk::kRecSize * (uint32_t)i;
            CHECK(jspk::be16(q + jspk::kRecSupport) == (q[jspk::kRecTeam] ? 0x0D0 : 0x0C9));
            CHECK(img[jspk::kOffSlotTeam + i] == q[jspk::kRecTeam]);
        }
    }
}

static void test_world_refusals()
{
    const Rec r[4] = { { 1, 0, false, 5 }, { 2, 1, false, 6 }, { 0, 0, true, 7 }, { 0, 1, true, 8 } };
    uint8_t img[jspk::kRoomSize]; room_image(img, r);
    uint8_t w[kWorldSpan]; build_world(img, w);
    auto refused = [&](void (*edit)(uint8_t*)) { uint8_t c[kWorldSpan]; std::memcpy(c, w, sizeof w); edit(c); uint8_t d[kWorldSpan]; std::memcpy(d, c, sizeof c);
                                                  DropInfo di; const bool bad = drop_partners(c, &di) == Drop::BadLayout; return bad && !std::memcmp(c, d, sizeof c); };
    CHECK(refused([](uint8_t* c) { w_put32(c + kWTeams2 + kTeamList, 3); }));                                    // the copies differ
    CHECK(refused([](uint8_t* c) { for (uint32_t b : { kWTeams, kWTeams2 }) w_put32(c + b + kTeamList, 0xFFFFFFFFu); }));   // no leader
    CHECK(refused([](uint8_t* c) { for (uint32_t b : { kWUnits, kWUnits2 }) w_put32(c + b + kUDriver, kDriverCom); }));    // leader not human
    CHECK(refused([](uint8_t* c) { for (uint32_t b : { kWUnits, kWUnits2 }) { w_put32(c + b + kUnitSize + kUDriver, kDriverHuman); w_put32(c + b + kUnitSize + kUNet, 1); } }));   // partner is a human (4 humans)
    CHECK(refused([](uint8_t* c) { w_put32(c + kWUnits2 + kUnitSize + 0x10, 7); }));                            // the partner's copies differ
    CHECK(refused([](uint8_t* c) { for (uint32_t b : { kWTeams, kWTeams2 }) w_put32(c + b + kTeamList + 12, 2); }));   // a 5th entry
    {   // 4 humans, the builder's own output: refused
        const Rec r4[4] = { { 1, 0, false, 5 }, { 2, 1, false, 6 }, { 3, 0, false, 7 }, { 4, 1, false, 8 } };
        uint8_t i4[jspk::kRoomSize]; room_image(i4, r4); uint8_t w4[kWorldSpan]; build_world(i4, w4);
        uint8_t c[kWorldSpan]; std::memcpy(c, w4, sizeof w4); CHECK(drop_partners(c) == Drop::BadLayout && !std::memcmp(c, w4, sizeof w4));
    }
    {   // 2 humans on one team (no room write): the leader of the COM team is a COM: refused, the 2 vs 2 stands
        const Rec rt[4] = { { 1, 0, false, 5 }, { 2, 0, false, 6 }, { 0, 1, true, 7 }, { 0, 1, true, 8 } };
        uint8_t it[jspk::kRoomSize]; room_image(it, rt); uint8_t wt[kWorldSpan]; build_world(it, wt);
        uint8_t c[kWorldSpan]; std::memcpy(c, wt, sizeof wt); CHECK(drop_partners(c) == Drop::BadLayout && !std::memcmp(c, wt, sizeof wt));
    }
}

int main()
{
    test_settings();
    test_wire();
    test_agreement_basic();
    test_agreement_random();
    test_fight_sim(true);
    test_fight_sim(false);
    test_room_world();
    test_world_refusals();
    if (fails) { std::printf("net_1v1_test: %d FAILED\n", fails); return 1; }
    std::printf("net_1v1_test: all passed\n");
    return 0;
}
