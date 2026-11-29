// Host test of the menu drive's give-back rule (installer/port/jsp/jsp_native_nav_gate.h, FIX test14 tester logs: 30 of 30 hand-offs stopped
// "by the player's input") and of the hand-off routes (jsp_online_menu_flow.h nav_script) on a model of the game's menus with the latencies the
// tester logs show. The pad sequences are recorded-style: the tile's Cross still held when the drive starts, a stick resting off centre, the
// players' Cross presses while the Online Battle panel comes up (a/cur:854, b/cur:1601), a Circle to leave, the after-match drive's press.
// No game, no GPU: needs only g++ (C++20).
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#include "../port/jsp/jsp_native_nav_gate.h"
#include "../port/jsp/jsp_online_menu_flow.h"

static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
#define CHECKF_TEXT(c) CHECK(c)
using namespace jnng;

constexpr uint16_t X = 0x4000, O = 0x2000, D = 0x0040, L2 = 0x0100, R2 = 0x0200;

// one report every 16 ms (the game reads the pad about twice a frame at 30 fps; drain reads repeat the last state)
struct Ev { uint64_t t; uint16_t b; int lx = 128, ly = 128; uint16_t inj = 0; };
// replays a pad timeline (each event holds until the next) through the gate; returns the abort time (0 = none) and the ignored count
struct Run { uint64_t abort_at = 0; Why why = Why::None; int ignored = 0; };
static Run replay(const std::vector<Ev>& ev, uint16_t held_at_start, bool stick_centred, uint64_t until)
{
    Gate g; g.start(held_at_start, stick_centred, 1000);
    Run r; size_t i = 0;
    for (uint64_t t = 1000; t <= until; t += 16) {
        while (i + 1 < ev.size() && ev[i + 1].t <= t) i++;
        const Ev& e = ev[i];
        const Tick k = g.tick(e.t <= t ? e.b : 0, e.lx, e.ly, e.inj, t);
        if (k.abort != Why::None) { r.abort_at = t; r.why = k.abort; break; }
    }
    r.ignored = g.ignored();
    return r;
}

static void test_gate_rules()
{
    // the tile's Cross still held at the start (hand-off: held unknown = 0xFFFF), let go 120 ms later: nothing
    { Run r = replay({ {1000, X}, {1120, 0} }, 0xFFFF, false, 8000); CHECK(!r.abort_at && r.ignored == 0); }
    // b/cur:1601-like: the player presses Cross 0.2 s after the Online Battle panel is up (2.9 s in), then Down, then Cross again: held back
    { Run r = replay({ {1000, X}, {1100, 0}, {3900, X}, {4000, 0}, {4500, D}, {4580, 0}, {5200, X}, {5300, 0} }, 0xFFFF, false, 12000);
      CHECK(!r.abort_at && r.ignored == 3); }
    // a fresh Circle stops it at once
    { Run r = replay({ {1000, 0}, {2500, O}, {2600, 0} }, 0xFFFF, false, 8000); CHECK(r.abort_at >= 2500 && r.abort_at < 2520 && r.why == Why::Circle); }
    // a Circle held when it started (the Discord Join path: held known) counts only after it was let go
    { Run r = replay({ {1000, O}, {3000, 0}, {4000, O} }, O, true, 8000); CHECK(r.abort_at >= 4000 && r.abort_at < 4020 && r.why == Why::Circle); }
    { Run r = replay({ {1000, O} }, O, true, 8000); CHECK(!r.abort_at); }
    // Circle and Cross on the same report: Circle wins (the player means Back)
    { Run r = replay({ {1000, 0}, {2000, O | X} }, 0xFFFF, false, 4000); CHECK(r.why == Why::Circle); }
    // the injected after-match drive's Circle / Cross is never the player's
    { Run r = replay({ {1000, 0}, {2000, O, 128, 128, O}, {2150, 0}, {3000, X, 128, 128, X}, {3150, 0} }, 0xFFFF, false, 6000); CHECK(!r.abort_at && r.ignored == 0); }
    // stick drift and noise: resting at 150,110 (22 / 18 off), jitter up to 60 off: never an abort, nothing counted
    {
        std::vector<Ev> ev; uint64_t t = 1000; unsigned seed = 7;
        for (int k = 0; k < 400; k++, t += 16) { seed = seed * 1103515245u + 12345u; const int j = int((seed >> 16) % 121) - 60; ev.push_back({ t, 0, 128 + j, 110 }); }
        Run r = replay(ev, 0xFFFF, false, t); CHECK(!r.abort_at && r.ignored == 0);
    }
    // Xbox-style triggers resting just over the digital threshold, flickering L2 / R2 on and off: held back, never an abort
    { Run r = replay({ {1000, L2}, {1200, 0}, {1300, L2 | R2}, {1400, 0}, {1500, R2}, {1600, 0} }, 0xFFFF, false, 6000); CHECK(!r.abort_at && r.ignored == 2); }   // the first L2 was down at the start (held); two fresh reports
    // the stick: a flick (300 ms full out) is held back; held far out 600 ms after it was centred is a deliberate abort
    { Run r = replay({ {1000, 0}, {2000, 0, 128, 0}, {2300, 0} }, 0xFFFF, false, 6000); CHECK(!r.abort_at); }
    { Run r = replay({ {1000, 0}, {2000, 0, 128, 0} }, 0xFFFF, false, 6000); CHECK(r.why == Why::Stick && r.abort_at >= 2600 && r.abort_at < 2620); }
    // a stick already held out at the start (never centred since): no abort until it came back once
    { Run r = replay({ {1000, 0, 255, 128} }, 0xFFFF, false, 6000); CHECK(!r.abort_at); }
    { Run r = replay({ {1000, 0, 255, 128}, {2000, 0}, {2100, 0, 255, 128} }, 0xFFFF, false, 6000); CHECK(r.why == Why::Stick); }
    // what the game reads while the drive runs: the script's press, else the injected one, never the player's
    CHECK(driven_buttons(true, X, 0) == X && driven_buttons(false, X, 0) == 0 && driven_buttons(false, X, D) == D);
    CHECK(std::string(why_text(Why::Circle)) == "the player's Circle");
}

// ---- the routes on a model of the game's menus ----
// Main list (Online Battle highlighted) -X-> the Online Battle panel (sub 4: it opens 1.7 s after the Cross, takes input 0.6 s after that;
// rows Rank Match, Friendly Match) -X-> Friendly Match (its own scene, 1.5 s to load; rows Create a Room, Search for a Room) -X-> Create:
// Set Channel / Search: the search runs, "No rooms" or the room list (one room with the join target); the player's presses go through the gate.
struct Model {
    enum Scr { MAIN, OB_OPENING, OB, RANKED, FM_LOADING, FM, CHANNEL, SEARCH, ERRBOX } scr = MAIN;
    int cur = 0; uint64_t ready_at = 0; int searches = 0; bool joined = false;
    bool err_box = false;   // FIX (test15 review 1): Cross on Online Battle shows an error box (OK is Cross) instead of the panel, every time
    bool sub4() const { return scr == OB || scr == OB_OPENING; }
    void step(uint64_t t) { if (scr == OB_OPENING && t >= ready_at) scr = OB; if (scr == FM_LOADING && t >= ready_at) { scr = FM; cur = 0; } }
    void press(uint16_t b, uint64_t t)
    {
        const bool ready = (scr == OB || scr == FM || scr == MAIN || scr == SEARCH || scr == ERRBOX);
        if (scr == ERRBOX) { if (b & (X | O)) scr = MAIN; return; }
        if (!ready) return;
        if (b & O) { if (scr == OB) scr = MAIN; return; }
        if (b & D) { cur = (cur + 1) % 2; return; }
        if (!(b & X)) return;
        switch (scr) {
        case MAIN: if (err_box) { scr = ERRBOX; break; } scr = OB_OPENING; cur = 0; ready_at = t + 2300; break;   // 1.7 s to sub 4 plus 0.6 s to state 3, folded into one wait
        case OB: if (cur == 0) scr = RANKED; else { scr = FM_LOADING; ready_at = t + 1500; } break;
        case FM: if (cur == 0) scr = CHANNEL; else { scr = SEARCH; searches++; } break;
        case SEARCH: searches++; joined = true; break;   // the listed join target: Cross joins
        default: break;
        }
    }
};
// interprets the hand-off step words the routes use (the main list is up and Online Battle highlighted after home / battle / row4)
struct DriveOut { Cap cap = Cap::None; uint64_t end_t = 0; };
static Model drive(const char* script, const std::vector<Ev>& player, bool* aborted, DriveOut* out = nullptr, bool err_box = false)
{
    Model m; m.err_box = err_box; Gate g; g.start(0xFFFF, false, 0);
    const uint64_t limit = limit_ms(script);
    DriveOut dummy; DriveOut& o = out ? *out : dummy;
    std::vector<std::string> st; { std::string s = script; size_t i = 0; while (i < s.size()) { size_t j = s.find(' ', i); if (j == std::string::npos) j = s.size(); if (j > i) st.push_back(s.substr(i, j - i)); i = j + 1; } }
    size_t k = 0, pi = 0; uint64_t step_t = 0, press_t = 0, press_until = 0; uint16_t btn = 0; int sub = 0; *aborted = false;
    uint16_t last_out = 0;
    for (uint64_t t = 0; t < 60000 && k < st.size(); t += 16) {
        m.step(t);
        while (pi + 1 < player.size() && player[pi + 1].t <= t) pi++;
        const uint16_t raw = !player.empty() && player[pi].t <= t ? player[pi].b : 0;
        const Tick tk = g.tick(raw, 128, 128, 0, t);
        if (tk.abort != Why::None) { *aborted = true; if (raw & ~last_out) m.press(raw, t); return m; }
        {   // FIX (test15 review 1): the caps, as auto_pad applies them
            const unsigned ev = b_step_every(st[k], 5000);
            const Cap c = cap_check(st[k], t - step_t, sub, ev && (!press_t || t - press_t >= ev), t >= limit);
            if (c != Cap::None) { *aborted = true; o.cap = c; o.end_t = t; return m; }
        }
        const std::string& s = st[k];
        auto next = [&] { k++; sub = 0; step_t = t; press_t = 0; };
        auto pr = [&](uint16_t b, unsigned hold) { btn = b; press_until = t + hold; press_t = t; };
        if (s == "end") { o.end_t = t; break; }
        if (s == "home" || s == "battle" || s == "row4") next();
        else if (s == "X~sub4@7000") { if (m.sub4()) { press_until = 0; next(); } else if (!press_t || t - press_t >= 7000) { pr(X, 150); sub++; } }
        else if (s[0] == 'w') { if (t - step_t >= (uint64_t)std::atoll(s.c_str() + 1)) next(); }
        else if (s == "J") { if (m.joined) next(); else if (!press_t || t - press_t >= 5000) pr(X, 150); }
        else if (s.size() == 1) { if (!sub) { pr(s == "D" ? D : X, 150); sub = 1; } else if (t - press_t >= 700) next(); }
        const uint16_t out = driven_buttons(t < press_until, btn, 0);
        if (out & ~last_out) m.press(out, t);
        last_out = out;
    }
    return m;
}

static void test_routes()
{
    using jomb::Go; using jomb::nav_script;
    // the players' Cross presses while the panel opens (as in the logs): held back, every route ends where it should
    const std::vector<Ev> mash = { {0, X}, {100, 0}, {2400, X}, {2500, 0}, {2900, X}, {3000, 0}, {6000, D}, {6100, 0} };
    bool ab = false;
    Model m = drive(nav_script(Go::Create), mash, &ab); CHECK(!ab && m.scr == Model::CHANNEL);
    m = drive(nav_script(Go::Search), mash, &ab); CHECK(!ab && m.scr == Model::SEARCH && m.searches == 1);
    m = drive(nav_script(Go::JoinRoom), mash, &ab); CHECK(!ab && m.scr == Model::SEARCH && m.joined);
    m = drive(nav_script(Go::Ranked), mash, &ab); CHECK(!ab && m.scr == Model::RANKED);
    m = drive(nav_script(Go::Create), {}, &ab); CHECK(!ab && m.scr == Model::CHANNEL);
    // the old rule (any new press hands back) on the same sequence: the player's Cross at 2.4 s picks Rank Match (what the logs show)
    { Model o; o.press(X, 0); o.step(2400); o.press(X, 2400); CHECK(o.scr == Model::RANKED); }
    // Circle during the drive: it stops, and that Circle backs out of the Online Battle panel
    m = drive(nav_script(Go::Create), { {0, X}, {100, 0}, {3000, O}, {3100, 0} }, &ab); CHECK(ab && m.scr == Model::MAIN);
    CHECK(nav_script(Go::Refresh) == nullptr && nav_script(Go::None) == nullptr);   // refresh is the port's list, no drive

    // FIX (test15 review 1): the caps. The nominal routes end well inside the hand-off total and never hit a step cap
    for (Go g : { Go::Create, Go::Search, Go::JoinRoom, Go::Ranked }) {
        DriveOut o; m = drive(nav_script(g), mash, &ab, &o);
        CHECK(!ab && o.cap == Cap::None && o.end_t > 0 && o.end_t < kHandoffLimitMs);
    }
    // an error box whose OK is Cross: X~sub4 closes it and opens it again; the pad comes back after 12 s without progress, not 60 s
    {
        DriveOut o; m = drive(nav_script(Go::Create), {}, &ab, &o, true);
        CHECK(ab && o.cap == Cap::Step && o.end_t >= kStepCapMs && o.end_t < kStepCapMs + 100);
        CHECKF_TEXT(std::string(cap_text(o.cap, kHandoffLimitMs)).find("12 s") != std::string::npos);
    }
}

static void test_caps()
{
    // the totals: 28 s for the hub's hand-offs, 60 s for a script with a J step (the Discord Join and the hub's Join a room)
    using jomb::Go; using jomb::nav_script;
    CHECK(limit_ms(nav_script(Go::Create)) == kHandoffLimitMs && limit_ms(nav_script(Go::Search)) == kHandoffLimitMs && limit_ms(nav_script(Go::Ranked)) == kHandoffLimitMs);
    CHECK(limit_ms(nav_script(Go::JoinRoom)) == kJoinLimitMs && limit_ms("home battle row4 X~sub4@7000 w2500 D w1000 X w4000 D w1000 J end") == kJoinLimitMs);
    CHECK(!has_word("Jx J~fight", "J") && has_word("J", "J") && !has_word(nullptr, "J") && kHandoffLimitMs >= 25000 && kHandoffLimitMs <= 30000);
    CHECK(b_step_every("X~sub4@7000", 5000) == 7000 && b_step_every("X~fight", 5000) == 5000 && b_step_every("w2500", 5000) == 0 && b_step_every("X", 5000) == 0);
    // a step: 12 s without progress; never J / home / end (their own waits), whatever the time
    CHECK(cap_check("row4", kStepCapMs - 1, 0, false, false) == Cap::None && cap_check("row4", kStepCapMs, 0, false, false) == Cap::Step);
    CHECK(cap_check("J", 50000, 9, true, false) == Cap::None && cap_check("home", 14000, 0, false, false) == Cap::None);
    // a B~ step: 3 presses and the 4th due; not before it is due, not with 2
    CHECK(cap_check("X~tg2C619C@2500", 7600, 3, true, false) == Cap::Presses && cap_check("X~tg2C619C@2500", 7600, 3, false, false) == Cap::None);
    CHECK(cap_check("X~tg2C619C@2500", 5100, 2, true, false) == Cap::None);
    // the total wins everywhere, J included
    CHECK(cap_check("J", 100, 0, false, true) == Cap::Total && std::string(cap_text(Cap::Total, kJoinLimitMs)) == "the 60 s limit" && std::string(cap_text(Cap::Total, kHandoffLimitMs)) == "the 28 s limit");
    // FIX (test15 review 3): ports 1-3 read nothing while a drive runs; port 0 is the drive's; never in a running rollback match
    CHECK(blank_other_port(1, true, false) && blank_other_port(3, true, false) && !blank_other_port(0, true, false));
    CHECK(!blank_other_port(1, false, false) && !blank_other_port(2, true, true));
}

int main()
{
    test_gate_rules();
    test_routes();
    test_caps();
    if (fails) { std::printf("native_nav_gate_test: %d FAILED\n", fails); return 1; }
    std::printf("native_nav_gate_test: all passed\n");
    return 0;
}
