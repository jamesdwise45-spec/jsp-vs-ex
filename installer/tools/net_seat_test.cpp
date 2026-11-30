// net_seat_test.cpp -- FIX (test17, Ranked 2 vs 2 on rollback): host test of the seat agreement (installer/port/jsp/jsp_net_seat.h): who it applies to
// (ranked 3-4 player links only; Friendly rooms and 2-player links never), this PC's seat from the builder's records, the wire form, the decision on every
// PC of the testers' observed 2 vs 2 room (records 1/4/2/3 after a plan by the member order), the same map on every PC whatever order the seats arrive
// in, the plan remap (real jspnet::SessionPlan), and every wait and refusal path. Build and run: installer/tools/net_seat_test.sh.
#define JSP_NET_FOUR_RULES_ONLY
#include "jsp_net_seat.h"
#include "jsp_net_session.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>

static int g_fail = 0, g_n = 0;
#define CHECK(c) do { g_n++; if (!(c)) { g_fail++; std::printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static jsp4::RoomView view(uint16_t a, uint16_t b, uint16_t c, uint16_t d)
{
    jsp4::RoomView r; const uint16_t m[4] = {a, b, c, d};
    for (int i = 0; i < 4; i++) { r.member[i] = m[i]; r.com[i] = m[i] == 0; }
    return r;
}
static bool starts(const std::string& s, const char* p) { return s.rfind(p, 0) == 0; }
static bool has(const std::string& s, const char* p) { return s.find(p) != std::string::npos; }

// One PC of a ranked link planned by the member order: member m (1..n) has rollback slot m-1 (DirectRendezvous::claim_rank gives the lowest free slots in
// member-id order). Peer ids: the host (member 1) is peer 0, the clients peers 1.. in an arbitrary HELO order (here: by member id, reversed for variety).
static jspnet::SessionPlan rank_plan(int n, int me_member)
{
    jspnet::SessionPlan p; p.session_id = 0x6400; p.total_players = (uint8_t)n; p.local_count = 1; p.host = me_member == 1;
    auto peer_of = [n](int member) { return member == 1 ? 0 : n + 1 - member; };
    p.local_first = (uint8_t)(me_member - 1); p.local_peer = (uint8_t)peer_of(me_member);
    for (int m = 1; m <= n; m++) if (m != me_member) {
        jspnet::PeerSlots r; r.first_slot = (uint8_t)(m - 1); r.count = 1; r.peer = (uint8_t)peer_of(m); r.tag = 100u + (uint32_t)m; p.remotes.push_back(r);
    }
    return p;
}
// slot of each peer id (0xFF none) as one PC's plan has it
static std::vector<int> slots_by_peer(const jspnet::SessionPlan& p)
{
    std::vector<int> s(4, -1);
    s[p.local_peer] = p.local_first;
    for (const auto& r : p.remotes) s[r.peer] = r.first_slot;
    return s;
}
// The sender's rollback slot as a receiving PC's plan has it (the glue's lookup by peer id, before the remap)
static int slot_of_peer(const jspnet::SessionPlan& p, int peer)
{
    if (peer == p.local_peer) return p.local_first;
    for (const auto& r : p.remotes) if (r.peer == peer) return r.first_slot;
    return -1;
}

static void test_applies()
{
    CHECK(jseat::applies(true, 4));
    CHECK(jseat::applies(true, 3));
    CHECK(!jseat::applies(true, 2));    // ranked 1 vs 1 / a 2-player link: unchanged
    CHECK(!jseat::applies(false, 4));   // Friendly 2 vs 2: unchanged
    CHECK(!jseat::applies(false, 3));
    CHECK(!jseat::applies(false, 2));   // Friendly 1 vs 1: unchanged
    CHECK(!jseat::applies(true, 5) && !jseat::applies(true, 0));
    // the Friendly claim rule is not touched by this fix: records 0/0/0/0 = the member order, exact records = the record index
    int slot = -1;
    CHECK(jsp4::room_claim(view(0, 0, 0, 0), 3, 4, &slot) == jsp4::Claim::Rank && slot == jsp4::kRankSlot + 3);
    CHECK(jsp4::room_claim(view(1, 2, 3, 4), 3, 4, &slot) == jsp4::Claim::Ok && slot == 2);
    CHECK(jsp4::room_claim(view(1, 4, 2, 3), 4, 4, &slot) == jsp4::Claim::Ok && slot == 1);
}

static void test_own_seat()
{
    jseat::Seat s;
    CHECK(jseat::own_seat(view(0, 0, 0, 0), 2, 4, 1, &s) == jseat::Own::NotReady);   // before the builder ran
    CHECK(jseat::own_seat(view(1, 4, 0, 3), 2, 4, 1, &s) == jseat::Own::NotReady);   // a gap
    CHECK(jseat::own_seat(view(1, 4, 2, 0), 2, 4, 1, &s) == jseat::Own::NotReady);   // 3 humans for a 4-player plan
    CHECK(jseat::own_seat(view(1, 4, 2, 3), 0, 4, 1, &s) == jseat::Own::NotReady);   // this PC's member id unknown
    CHECK(jseat::own_seat(view(1, 4, 2, 3), 2, 2, 1, &s) == jseat::Own::NotReady);   // not a 3-4 player link
    CHECK(jseat::own_seat(view(1, 4, 2, 3), 2, 4, 4, &s) == jseat::Own::NotReady);   // a plan slot outside the plan
    CHECK(jseat::own_seat(view(1, 4, 2, 3), 9, 4, 1, &s) == jseat::Own::NotMine);
    jsp4::RoomView c = view(1, 4, 2, 3); c.com[2] = true;                               // a COM record
    CHECK(jseat::own_seat(c, 2, 4, 1, &s) == jseat::Own::NotReady);
    CHECK(jseat::own_seat(view(1, 4, 2, 3), 2, 4, 1, &s) == jseat::Own::Ok && s.member == 2 && s.plan_slot == 1 && s.record == 2);
    CHECK(jseat::own_seat(view(3, 1, 2, 0), 1, 3, 0, &s) == jseat::Own::Ok && s.record == 1);   // 3 players
    CHECK(jseat::records_text(view(1, 4, 2, 3)) == "1/4/2/3");
    CHECK(jseat::records_text(c) == "1/4/0/3");
    CHECK(std::string(jseat::own_text(jseat::Own::NotReady)).size() > 5);
}

static void test_wire()
{
    jseat::Seat s; s.member = 0x1234; s.plan_slot = 3; s.record = 1;
    uint8_t b[jseat::kLen]; jseat::encode(0x1122334455667788ull, 7, s, b);
    CHECK(b[0] == 'T' && jseat::kTag == 'T');
    uint64_t sid = 0; uint32_t m = 0; jseat::Seat o;
    CHECK(jseat::decode(b, sizeof b, &sid, &m, &o) && sid == 0x1122334455667788ull && m == 7 && o == s);
    CHECK(!jseat::decode(b, sizeof b - 1, &sid, &m, &o));
    uint8_t x[jseat::kLen]; std::memcpy(x, b, sizeof b); x[0] = 'R'; CHECK(!jseat::decode(x, sizeof x, &sid, &m, &o));   // the ranked end report's tag
    std::memcpy(x, b, sizeof b); x[13] = x[14] = 0; CHECK(!jseat::decode(x, sizeof x, &sid, &m, &o));                    // member 0
    std::memcpy(x, b, sizeof b); x[15] = 4; CHECK(!jseat::decode(x, sizeof x, &sid, &m, &o));
    std::memcpy(x, b, sizeof b); x[16] = 9; CHECK(!jseat::decode(x, sizeof x, &sid, &m, &o));
}

// The testers' room 64: members 1..4 planned as slots 0..3 by the member order, builder records 1/4/2/3. Every PC sends its seat, every PC receives the
// others in its own order, decides, applies; afterwards every PC's rollback slot is its battle slot and all four plans agree peer by peer.
static void test_observed_room(int n, const jsp4::RoomView& rec)
{
    std::vector<jspnet::SessionPlan> plans;
    std::vector<std::vector<uint8_t>> wire(n);
    for (int m = 1; m <= n; m++) {
        plans.push_back(rank_plan(n, m));
        jseat::Seat s;
        CHECK(jseat::own_seat(rec, (uint16_t)m, n, plans.back().local_first, &s) == jseat::Own::Ok);
        wire[m - 1].resize(jseat::kLen); jseat::encode(plans.back().session_id, 0, s, wire[m - 1].data());
    }
    std::vector<int> want_slot(n + 1, -1);   // battle slot of member m = its record index
    for (int i = 0; i < 4; i++) if (!rec.com[i] && rec.member[i]) want_slot[rec.member[i]] = i;
    // before the fix: the plan's slot is not the battle slot for these PCs (the refusal at jsp_net_game.cpp's session start)
    int wrong = 0; for (int m = 1; m <= n; m++) wrong += plans[m - 1].local_first != want_slot[m];
    if (n == 4 && jseat::records_text(rec) == "1/4/2/3") CHECK(wrong == 3);   // members 2, 3, 4: "battle slot (2/3/1) is not the rollback slot (1/2/3)"
    std::vector<std::vector<int>> after;
    for (int me = 1; me <= n; me++) {
        jspnet::SessionPlan& p = plans[me - 1];
        jseat::Seats ss;
        std::vector<int> order; for (int k = 1; k <= n; k++) order.push_back(k);
        std::rotate(order.begin(), order.begin() + (me % n), order.end());   // a different arrival order on every PC
        if (me % 2) std::reverse(order.begin(), order.end());
        jseat::Map mp; std::string why; int got = 0;
        for (int from : order) {
            uint64_t sid = 0; uint32_t mk = 0; jseat::Seat s;
            CHECK(jseat::decode(wire[from - 1].data(), jseat::kLen, &sid, &mk, &s) && sid == p.session_id && mk == 0);
            const int peer = from == 1 ? 0 : n + 1 - from;
            CHECK(ss.got(slot_of_peer(p, peer), s));
            CHECK(!ss.got(slot_of_peer(p, peer), s));   // a repeat is a no-op
            if (++got < n) CHECK(jseat::decide(ss, n, rec, &mp, &why) == jseat::Verdict::Wait);
        }
        CHECK(jseat::decide(ss, n, rec, &mp, &why) == jseat::Verdict::Agreed && why.empty());
        if (jseat::records_text(rec) == "1/4/2/3") {
            CHECK(mp.to[0] == 0 && mp.to[1] == 2 && mp.to[2] == 3 && mp.to[3] == 1 && !mp.identity(n));
            CHECK(jseat::map_text(mp, n, ss) == "slot 0 -> 0 (member 1), slot 1 -> 2 (member 2), slot 2 -> 3 (member 3), slot 3 -> 1 (member 4)");
        }
        CHECK(jseat::apply(p, mp));
        CHECK(p.local_first == want_slot[me]);   // the session start's check (battle slot == rollback slot) now holds
        after.push_back(slots_by_peer(p));
    }
    for (int i = 1; i < n; i++) CHECK(after[i] == after[0]);   // every PC: the same slot for the same peer
    std::vector<int> s = after[0]; s.erase(std::remove(s.begin(), s.end(), -1), s.end()); std::sort(s.begin(), s.end());
    for (int i = 0; i < n; i++) CHECK((int)s.size() == n && s[i] == i);   // a permutation of 0..n-1
}

static void test_identity()
{
    // a room whose builder kept the member order (as every traced Friendly room): the map is the identity, nothing moves
    jseat::Seats ss; const jsp4::RoomView r = view(1, 2, 3, 4);
    for (int m = 1; m <= 4; m++) { jseat::Seat s; CHECK(jseat::own_seat(r, (uint16_t)m, 4, (uint8_t)(m - 1), &s) == jseat::Own::Ok); CHECK(ss.got(m - 1, s)); }
    jseat::Map mp; std::string why;
    CHECK(jseat::decide(ss, 4, r, &mp, &why) == jseat::Verdict::Agreed && mp.identity(4));
    jspnet::SessionPlan p = rank_plan(4, 3); const std::vector<int> before = slots_by_peer(p);
    CHECK(jseat::apply(p, mp) && slots_by_peer(p) == before);
}

static jseat::Seats full(const jsp4::RoomView& r, int n)
{
    jseat::Seats ss;
    for (int m = 1; m <= n; m++) { jseat::Seat s; if (jseat::own_seat(r, (uint16_t)m, n, (uint8_t)(m - 1), &s) == jseat::Own::Ok) ss.got(m - 1, s); }
    return ss;
}

static void test_refusals()
{
    const jsp4::RoomView rec = view(1, 4, 2, 3);
    jseat::Map mp; std::string why;
    // wait: one seat missing; its text names the slot
    { jseat::Seats ss = full(rec, 4); ss.have &= (uint8_t)~4u;
      CHECK(jseat::decide(ss, 4, rec, &mp, &why) == jseat::Verdict::Wait);
      CHECK(jseat::missing_text(ss.have, 4) == "2");
      const std::string t = jseat::wait_text(ss.have, 4);
      CHECK(starts(t, "Rollback off") && has(t, "slot(s) 2") && has(t, "3 s")); }
    CHECK(jseat::missing_text(0, 4) == "0, 1, 2, 3" && jseat::missing_text(0xF, 4) == "-");
    // this PC's records differ from another PC's report (member 3 and 2 swapped here)
    { jseat::Seats ss = full(rec, 4);
      CHECK(jseat::decide(ss, 4, view(1, 4, 3, 2), &mp, &why) == jseat::Verdict::Refuse && has(why, "records 1/4/3/2"));
      CHECK(starts(jseat::refuse_text(why), "Rollback off for this ranked fight")); }
    // this PC's records show a COM where a report puts a player
    { jseat::Seats ss = full(rec, 4); jsp4::RoomView c = rec; c.com[1] = true;
      CHECK(jseat::decide(ss, 4, c, &mp, &why) == jseat::Verdict::Refuse && has(why, "no player")); }
    // a sender reports another slot than the plan gives it (a stale or forged seat)
    { jseat::Seats ss; jseat::Seat s; s.member = 2; s.plan_slot = 1; s.record = 2;
      CHECK(!ss.got(3, s) && ss.clash);
      CHECK(jseat::decide(ss, 4, rec, &mp, &why) == jseat::Verdict::Refuse && has(why, "slot 3 reported the seat of slot 1")); }
    // a sender the plan does not know
    { jseat::Seats ss; jseat::Seat s; s.member = 2; s.plan_slot = 1; s.record = 2;
      CHECK(!ss.got(-1, s) && ss.clash && jseat::decide(ss, 4, rec, &mp, &why) == jseat::Verdict::Refuse); }
    // one sender, two different seats in one match
    { jseat::Seats ss = full(rec, 4); jseat::Seat s = ss.s[1]; s.record = 0;
      CHECK(!ss.got(1, s) && ss.clash && jseat::decide(ss, 4, rec, &mp, &why) == jseat::Verdict::Refuse && has(why, "two different seats")); }
    // two PCs in one place / one member twice (built by hand: own_seat never makes them)
    { jseat::Seats ss = full(rec, 4); ss.s[3].record = ss.s[0].record; ss.s[3].member = 1;
      CHECK(jseat::decide(ss, 4, rec, &mp, &why) == jseat::Verdict::Refuse && has(why, "two PCs report place 1")); }
    { jseat::Seats ss = full(rec, 4); ss.s[3].member = 2;
      CHECK(jseat::decide(ss, 4, rec, &mp, &why) == jseat::Verdict::Refuse && has(why, "two PCs report member 2")); }
    // 3 players: a place outside 1..3
    { const jsp4::RoomView r3 = view(2, 3, 1, 0); jseat::Seats ss = full(r3, 3); ss.s[0].record = 3;
      CHECK(jseat::decide(ss, 3, r3, &mp, &why) == jseat::Verdict::Refuse && has(why, "outside places 1 to 3")); }
    // a seat for a slot outside a 3-player plan
    { const jsp4::RoomView r3 = view(2, 3, 1, 0); jseat::Seats ss = full(r3, 3); jseat::Seat s; s.member = 7; s.plan_slot = 3; s.record = 0; ss.got(3, s);
      CHECK(jseat::decide(ss, 3, r3, &mp, &why) == jseat::Verdict::Refuse && has(why, "outside the plan")); }
    // a 2-player link never decides
    { jseat::Seats ss; CHECK(jseat::decide(ss, 2, rec, &mp, &why) == jseat::Verdict::Refuse); }
    // apply refuses a plan it does not fit (two local players on one PC; a 2-player plan) and leaves it as it was
    { jspnet::SessionPlan p = rank_plan(4, 2); p.local_count = 2; const std::vector<int> b = slots_by_peer(p); jseat::Map m; m.to[1] = 3; m.to[3] = 1;
      CHECK(!jseat::apply(p, m) && slots_by_peer(p) == b); }
    { jspnet::SessionPlan p = rank_plan(4, 2); p.remotes[0].count = 2; jseat::Map m; CHECK(!jseat::apply(p, m)); }
    { jspnet::SessionPlan p; p.total_players = 2; p.local_count = 1; jseat::Map m; CHECK(!jseat::apply(p, m)); }
}

int main()
{
    test_applies();
    test_own_seat();
    test_wire();
    test_observed_room(4, view(1, 4, 2, 3));   // the testers' room 64
    test_observed_room(4, view(3, 1, 4, 2));   // any other pairing order
    test_observed_room(4, view(2, 1, 3, 4));
    test_observed_room(3, view(3, 1, 2, 0));   // a 3-player ranked link
    test_identity();
    test_refusals();
    std::printf("net_seat_test: %d checks, %d failed\n", g_n, g_fail);
    return g_fail ? 1 : 0;
}
