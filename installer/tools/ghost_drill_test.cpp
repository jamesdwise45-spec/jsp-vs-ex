// Host test of installer/port/jsp/jsp_ghost_drill.h (ghost creative control, lane 4): the drill an Advice line asks for, the drill file
// ghost_drills.txt (round trip, unknown keys and lines kept, bad values dropped, newer versions left alone), drill codes (round trip, no
// name / alias / ghost id unless asked, every one-letter typo caught), the situation filter, the exchange tracker and its goals, the best
// run, and the preview with edits on the builder's synthetic ghost (tune off = the plain answer; an edit moves the shares). No game.
//   ghost_drill_test <synth.jghost>
#include "jsp_ghost_drill.h"   // the port header (ghost_drill_test.sh builds against the port folder, with lanes not yet merged laid over it)
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
static int fails = 0, checks = 0;
#define CHECK(c) do { checks++; if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
using namespace jgd;

static std::vector<uint8_t> slurp(const char* p)
{
    std::ifstream f(p, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}
static bool ascii(const std::string& s) { for (char c : s) if ((unsigned char)c < 0x20 || (unsigned char)c > 0x7E) return false; return true; }
static bool same(const DrillSpec& a, const DrillSpec& b)
{
    return a.name == b.name && a.ghost_id == b.ghost_id && a.character == b.character && a.band == b.band && a.height == b.height && a.your_state == b.your_state
        && a.ghost_choices == b.ghost_choices && a.family == b.family && a.corner == b.corner && a.hp_you == b.hp_you && a.hp_ghost == b.hp_ghost
        && a.gauge == b.gauge && a.stamina == b.stamina && a.supports == b.supports && a.reset == b.reset && a.goal == b.goal && a.best_won == b.best_won
        && a.best_of == b.best_of && a.extra == b.extra;
}
static bool same_situation(DrillSpec a, DrillSpec b) { a.name = b.name; a.best_won = b.best_won; a.best_of = b.best_of; a.extra = b.extra; return same(a, b); }
static jga::Advice adv(int band, int doing, int goal, const char* stat = "x")
{
    jga::Advice a{}; a.id = 1; a.kind = jga::kCoach; a.act = jga::kActDrill; a.impact = 1; a.ev = jga::Evidence{ stat, 1, 2, 3, 4, 5, 6, "a", "b" };
    a.drill_band = band; a.drill_doing = doing; a.drill_goal = goal;
    return a;
}
struct Rng { uint64_t s; uint32_t next() { s = s * 6364136223846793005ull + 1442695040888963407ull; return uint32_t(s >> 33); } int in(int lo, int hi) { return lo + int(next() % uint32_t(hi - lo + 1)); } };
static DrillSpec random_spec(Rng& r)
{
    DrillSpec d;
    d.character = r.in(-1, 60); d.band = r.in(0, 3); d.height = r.in(0, 2);
    static const int st[] = { kStateAny, jgh::kNeutral, jgh::kMove, jgh::kLight, jgh::kHeavy, jgh::kSpecial, jgh::kAir, jgh::kGuard };
    d.your_state = st[r.in(0, 7)]; d.ghost_choices = r.in(0, 2); d.family = d.ghost_choices == 2 ? (r.next() | 1u) : 0;
    d.corner = r.in(0, 1); d.hp_you = r.in(0, 4) == 0 ? kAsInMatch : r.in(1, 100); d.hp_ghost = r.in(0, 4) == 0 ? kAsInMatch : r.in(1, 100);
    d.gauge = r.in(0, 2); d.stamina = r.in(1, 100); d.supports = r.in(0, 1); d.reset = r.in(0, 2); d.goal = r.in(0, 3);
    d.best_of = r.in(0, 40); d.best_won = d.best_of ? r.in(0, d.best_of) : 0;
    if (r.in(0, 1)) { static const char* hx = "0123456789abcdef"; for (int i = 0; i < 32; i++) d.ghost_id += hx[r.in(0, 15)]; }
    d.name = suggest_name(d);
    return d;
}

int main(int argc, char** argv)
{
    if (argc < 2) { std::printf("usage: ghost_drill_test synth.jghost\n"); return 2; }
    // ---- from an Advice line: band, state, goal, wall, opponent, the punish drill's filter
    {
        const DrillSpec c = from_advice(adv(0, 0xF, jga::kGoalNoHit, "guard_close"), 7);
        CHECK(c.band == kClose && c.your_state == kStateAny && c.goal == jga::kGoalNoHit && c.character == 7 && !c.corner && c.ghost_choices == kChoicesAll);
        CHECK(c.reset == kResetExchange && c.hp_you == 100 && c.hp_ghost == 100 && name_ok(c.name) && place_kind(c.band) == 3);
        const DrillSpec m = from_advice(adv(1, jgh::kLight, jga::kGoalLandHit, "punished"), 7);
        CHECK(m.band == kMid && m.your_state == jgh::kLight && m.goal == jga::kGoalLandHit && m.ghost_choices == kChoicesHere && place_kind(m.band) == 1);
        const DrillSpec f = from_advice(adv(2, jgh::kGuard, jga::kGoalWinExchange), 7);
        CHECK(f.band == kFar && f.your_state == jgh::kGuard && f.goal == jga::kGoalWinExchange && f.ghost_choices == kChoicesAll);
        jga::Advice w = adv(0, jgh::kHit, jga::kGoalNoHit, "edge"); w.drill_corner = true; w.drill_opponent = 12;
        const DrillSpec e = from_advice(w, 7);
        CHECK(e.corner && e.character == 12 && e.your_state == kStateAny);   // "already being hit" is no state to start from
        const DrillSpec n = from_advice(adv(-1, 99, 9), -1);
        CHECK(n.band == kClose && n.your_state == kStateAny && n.goal == jga::kGoalNoHit && n.character == -1 && name_ok(n.name));
        const DrillSpec k = from_advice(adv(0, 0xF, jga::kGoalContinue, "cont"), 7);
        CHECK(k.goal == jga::kGoalContinue && std::string(goal_name(k.goal)) == "Keep attacking after a hit");
        // every name the advice can give: 24 letters or fewer, ASCII, no edge space; the line under 90
        for (int b = -1; b < 3; b++) for (int s : { 0xF, 0, 1, 2, 3, 4, 5, 6, 7 }) for (int g = 0; g < 4; g++) for (int ch : { -1, 0, 7, 33, 55 }) for (bool cn : { false, true }) {
            jga::Advice a = adv(b, s, g); a.drill_corner = cn; a.drill_opponent = ch;
            const DrillSpec d = from_advice(a, 3);
            CHECK(name_ok(d.name) && d.name.size() <= kNameMax);
            const std::string wd = words(d); CHECK(ascii(wd) && wd.size() <= 90 && wd.find("Goal: ") != std::string::npos);
        }
    }
    // ---- clamp and the field words
    {
        DrillSpec d; d.band = 9; d.height = -2; d.your_state = 12; d.ghost_choices = 2; d.family = 0; d.hp_you = 0; d.hp_ghost = 300; d.gauge = 5;
        d.stamina = 0; d.supports = 7; d.reset = 4; d.goal = -1; d.best_of = 3; d.best_won = 5; d.character = 5000;
        clamp(&d);
        CHECK(d.band == 3 && d.height == 0 && d.your_state == kStateAny && d.ghost_choices == kChoicesAll && d.hp_you == 1 && d.hp_ghost == 100);
        CHECK(d.gauge == 2 && d.stamina == 1 && d.supports == 1 && d.reset == 2 && d.goal == 0 && d.best_won == 3 && d.character == -1);
        for (int b = 0; b < 4; b++) { CHECK(d3_of_band(b) == (b <= 1 ? 0 : b == 2 ? 1 : 2)); }
        for (int dd = 0; dd < 6; dd++) { CHECK(d_in_band(dd, band_of_d(dd)) && d3_of_band(band_of_d(dd)) == jgh::d3((uint8_t)dd)); }
        CHECK(!d_in_band(jgh::kU, kClose));
        CHECK(gauge_value(kGaugeEmpty) == 0 && gauge_value(kGaugeHalf) == 3750 && gauge_value(kGaugeFull) == 7500);
        CHECK(state_matches(jgh::kLight, jgh::kHeavy) && state_matches(jgh::kSpecial, jgh::kLight) && !state_matches(jgh::kLight, jgh::kGuard));
        CHECK(state_matches(kStateAny, jgh::kHit) && state_matches(jgh::kGuard, jgh::kGuard) && !state_matches(jgh::kGuard, jgh::kNeutral));
        CHECK(height_matches(kLevel, 0) && height_matches(kGhostAbove, 0) && !height_matches(kGhostAbove, 1) && height_matches(kGhostBelow, 2));
        CHECK(hp_name(kAsInMatch) == "As in the match" && hp_name(50) == "50 %");
        for (int s : { 0xF, 0, 1, 2, 3, 4, 5, 6 }) CHECK(ascii(state_name(s)));
        CHECK(!name_ok("") && !name_ok(" a") && !name_ok("a\tb") && !name_ok(std::string(25, 'a')) && name_ok(std::string(24, 'a')) && !name_ok("caf\xe9"));
    }
    // ---- the best run
    {
        DrillSpec d; CHECK(best_text(d) == "No runs yet");
        CHECK(record_run(&d, 2, 5) && best_text(d) == "Best: 2 of 5");
        CHECK(!record_run(&d, 1, 5) && d.best_won == 2);
        CHECK(record_run(&d, 4, 5) && d.best_won == 4);
        CHECK(record_run(&d, 8, 10) && d.best_of == 10);       // the same rate over more exchanges
        CHECK(!record_run(&d, 3, 5) && !record_run(&d, 6, 5) && !record_run(&d, 0, 0) && d.best_won == 8);
    }
    // ---- ghost_drills.txt
    {
        Rng r{ 12345 };
        DrillFile f;
        for (int i = 0; i < 60; i++) { DrillSpec d = random_spec(r); d.name = "Drill " + std::to_string(i); f.drills.push_back(d); }
        f.drills[3].extra = "future=1\tmore=x y";
        f.other.push_back("# a comment line");
        const std::string text = f.save();
        CHECK(text.rfind("# jgdrills 1\r\n", 0) == 0 && ascii(std::string(text).erase(0, 0).substr(0, 10)));
        DrillFile g; CHECK(g.parse(text));
        CHECK(g.drills.size() == f.drills.size() && g.other.size() == 1 && g.other[0] == "# a comment line");
        bool all = g.drills.size() == f.drills.size();
        for (size_t i = 0; all && i < g.drills.size(); i++) { DrillSpec a = f.drills[i]; clamp(&a); if (!same(a, g.drills[i])) { all = false; std::printf("  drill %zu differs\n", i); } }
        CHECK(all);
        CHECK(g.save() == text);                                // byte-identical on a second save
        // unknown lines, bad values, a line with no name
        DrillFile h;
        CHECK(h.parse("# jgdrills 1\nname=A\tband=7\thp_you=abc\tgoal=2\tcolour=red\nnot a drill line\nband=1\tgoal=1\n\nname=B\tstate=7\tbest=9/3\n"));
        CHECK(h.drills.size() == 2 && h.other.size() == 2);
        CHECK(h.drills[0].name == "A" && h.drills[0].band == 1 && h.drills[0].hp_you == 100 && h.drills[0].goal == 2 && h.drills[0].extra == "colour=red");
        CHECK(h.drills[1].name == "B" && h.drills[1].your_state == kStateAny && h.drills[1].best_of == 0);   // kHit is not a drill state; 9 of 3 is bad
        DrillFile nv; CHECK(!nv.parse("# jgdrills 2\nname=A\n"));   // a newer file: left alone
        DrillFile none; CHECK(none.parse("") && none.drills.empty() && none.parse("name=X\n") && none.drills.size() == 1);   // no header line: still read
        // put: the same name again replaces it and keeps its best run; for_ghost
        DrillFile p; DrillSpec a; a.name = "Close guard"; a.character = 7; a.best_won = 3; a.best_of = 5; CHECK(p.put(a));
        DrillSpec b = a; b.best_won = b.best_of = 0; b.goal = 2; CHECK(p.put(b) && p.drills.size() == 1 && p.drills[0].goal == 2 && p.drills[0].best_won == 3);
        DrillSpec c = a; c.name = "Mine"; c.ghost_id = "00ff"; c.character = -1; CHECK(p.put(c));
        CHECK(p.for_ghost("00ff", 7).size() == 2 && p.for_ghost("1234", 7).size() == 1 && p.for_ghost("00ff", 8).size() == 1);
        DrillFile cap; for (size_t i = 0; i < kMaxDrills; i++) { DrillSpec d; d.name = "D" + std::to_string(i); CHECK(cap.put(d)); }
        DrillSpec over; over.name = "Over"; CHECK(!cap.put(over) && cap.drills.size() == kMaxDrills);
    }
    // ---- drill codes
    {
        Rng r{ 777 };
        int round = 0, nobrain = 0, typos = 0, caught = 0;
        for (int i = 0; i < 400; i++) {
            DrillSpec d = random_spec(r); clamp(&d);
            for (bool with : { false, true }) {
                const std::string code = drill_code(d, with);
                CHECK(code.rfind("JSD1-", 0) == 0 && ascii(code) && code.size() < 120);
                DrillSpec back; CHECK(from_code(code, &back));
                DrillSpec want = d; if (!with) want.ghost_id.clear();
                if (same_situation(want, back) && back.best_of == 0 && back.extra.empty() && name_ok(back.name)) round++;
                if (code.find(d.name) == std::string::npos && (with || d.ghost_id.empty() || back.ghost_id.empty())) nobrain++;
                // case and the look-alike letters do not matter; spaces are ignored
                std::string low = code; for (char& c : low) if (c >= 'A' && c <= 'Z') c = char(c + 32);
                DrillSpec l; CHECK(from_code(low, &l) && same_situation(l, back));
                std::string sp = code; sp.insert(8, " "); DrillSpec s2; CHECK(from_code(sp, &s2));
                // every one-letter change after the prefix is caught
                if (i < 60) for (size_t k = 5; k < code.size(); k++) {
                    if (code[k] == '-') continue;
                    std::string t = code; t[k] = t[k] == 'A' ? 'B' : 'A';
                    DrillSpec x; typos++; if (!from_code(t, &x)) caught++;
                }
            }
        }
        CHECK(round == 800); CHECK(nobrain == 800); CHECK(typos > 0 && caught == typos);
        std::printf("drill codes: %d of 800 round trips, %d of %d typos caught\n", round, caught, typos);
        DrillSpec x;
        for (const char* bad : { "", "JSD1-", "JSD2-ABCDEFGH-ABCD", "JSD1-!!!!-ABCD", "hello", "JSD1-0000000000000000-0000" }) CHECK(!from_code(bad, &x));
        DrillSpec g; g.ghost_id = "00112233445566778899aabbccddeeff"; g.name = "Secret name";
        const std::string c0 = drill_code(g, false), c1 = drill_code(g, true);
        CHECK(c1.size() > c0.size() && c0.find("SECRET") == std::string::npos);
        DrillSpec b0, b1; CHECK(from_code(c0, &b0) && b0.ghost_id.empty() && from_code(c1, &b1) && b1.ghost_id == g.ghost_id && b1.name != g.name);
        // the code is the situation only: two drills with different names and best runs give one code
        DrillSpec h = g; h.name = "Other"; h.best_won = 4; h.best_of = 5; CHECK(drill_code(h, true) == c1);
    }
#ifdef JGD_HAVE_TUNE
    // ---- the situation filter
    {
        DrillSpec d; CHECK(!filter_of(d).on);
        d.ghost_choices = kChoicesHere; d.band = kMid; d.your_state = jgh::kGuard;
        jgh::Filter f = filter_of(d); CHECK(f.on && f.d3 == 1 && f.opp_cls == jgh::kGuard && f.only_family == 0);
        d.your_state = jgh::kHeavy; d.band = kPointBlank; f = filter_of(d); CHECK(f.d3 == 0 && f.opp_cls == kFilterAttacking);
        d.your_state = kStateAny; d.band = kFar; f = filter_of(d); CHECK(f.d3 == 2 && f.opp_cls == 0xF);
        d.ghost_choices = kChoicesFamily; d.family = 0xABCD; f = filter_of(d); CHECK(f.on && f.only_family == 0xABCD && f.d3 == 0xF && f.opp_cls == 0xF);
        d.family = 0; f = filter_of(d); CHECK(!f.on);
    }
#endif
    // ---- the exchange tracker
    {
        using jgh::kNeutral; using jgh::kLight; using jgh::kGuard;
        auto idle = [](Exchange& e, int n, int32_t y, int32_t g, int yc = jgh::kNeutral, int gc = jgh::kNeutral) { for (int i = 0; i < n; i++) e.tick(y, g, yc, gc); };
        // the ghost attacks, you take a hit: lost; the goal "don't get hit" is not met
        { Exchange e; e.set_rules(kStateAny, kLevel, jga::kGoalNoHit); idle(e, 20, 1000, 1000);
          CHECK(!e.active()); e.tick(1000, 1000, kNeutral, kLight); CHECK(e.active());
          e.tick(900, 1000, jgh::kHit, kLight); idle(e, 29, 900, 1000); CHECK(!e.ended() && e.active());
          e.tick(900, 1000, kNeutral, kNeutral); CHECK(e.ended() && e.outcome() == kOutLost && e.taken() == 100 && !e.goal_met() && e.counted());
          e.tick(900, 1000, kNeutral, kNeutral); CHECK(!e.ended() && e.outcome() == kOutLost);   // ended() is for one tick
          CHECK(e.won() == 0 && e.of() == 1); }
        // you guard the whole time: a whiff, "don't get hit" met after 30 quiet ticks
        { Exchange e; e.set_rules(jgh::kGuard, kLevel, jga::kGoalNoHit); idle(e, 10, 1000, 1000, kGuard);
          e.tick(1000, 1000, kGuard, kLight); idle(e, 29, 1000, 1000, kGuard); CHECK(!e.ended());
          e.tick(1000, 1000, kGuard, kNeutral); CHECK(e.ended() && e.outcome() == kOutWhiff && e.goal_met() && e.counted() && e.won() == 1); }
        // your state 8 ticks before the start decides whether it counts
        { Exchange e; e.set_rules(jgh::kGuard, kLevel, jga::kGoalNoHit); idle(e, 10, 1000, 1000, kNeutral);
          e.tick(1000, 1000, kNeutral, kLight); idle(e, 31, 1000, 1000); CHECK(e.outcome() == kOutWhiff && !e.counted() && e.of() == 0); }
        // you land two hits (a combo): won, "continue" met; a hit 2 ticks after the last is the same hit
        { Exchange e; e.set_rules(jgh::kLight, kLevel, jga::kGoalContinue); idle(e, 10, 1000, 1000, kLight);
          e.tick(1000, 900, kLight, jgh::kHit); e.tick(1000, 880, kLight, jgh::kHit); idle(e, 5, 1000, 880, kLight, jgh::kHit);
          e.tick(1000, 800, kLight, jgh::kHit); idle(e, 30, 1000, 800);
          CHECK(e.outcome() == kOutWon && e.dealt() == 200 && e.hits_dealt() == 2 && e.goal_met() && e.goal_met_by(jga::kGoalLandHit) && e.goal_met_by(jga::kGoalWinExchange)); }
        // a trade: both hit; win the exchange only when you dealt more
        { Exchange e; e.set_rules(kStateAny, kLevel, jga::kGoalWinExchange); idle(e, 10, 1000, 1000);
          e.tick(950, 1000, kLight, kLight); e.tick(950, 850, kLight, kLight); idle(e, 30, 950, 850);
          CHECK(e.outcome() == kOutTrade && e.taken() == 50 && e.dealt() == 150 && e.goal_met() && !e.goal_met_by(jga::kGoalNoHit)); }
        // a refill is not a hit, and a reset ends the exchange in play (the health jump after it is not counted)
        { Exchange e; e.set_rules(kStateAny, kLevel, jga::kGoalNoHit); idle(e, 10, 500, 500);
          e.tick(1000, 1000, kNeutral, kNeutral); CHECK(!e.active());
          e.tick(1000, 1000, kNeutral, kLight); e.tick(900, 1000, jgh::kHit, kLight); e.reset(); CHECK(!e.active() && e.outcome() == kOutLost);
          e.tick(1000, 1000, kNeutral, kNeutral); CHECK(!e.active() && e.of() == 1); }
        // the height: the exchange counts only when its start matched
        { Exchange e; e.set_rules(kStateAny, kGhostAbove, jga::kGoalNoHit);
          for (int i = 0; i < 10; i++) e.tick_h(1000, 1000, kNeutral, kNeutral, 1);
          e.tick_h(1000, 1000, kNeutral, kLight, 1); for (int i = 0; i < 31; i++) e.tick_h(1000, 1000, kNeutral, kNeutral, 1); CHECK(!e.counted());
          e.tick_h(1000, 1000, kNeutral, kLight, 0); for (int i = 0; i < 31; i++) e.tick_h(1000, 1000, kNeutral, kNeutral, 0); CHECK(e.counted() && e.of() == 1); }
        // ten exchanges in a row: the score
        { Exchange e; e.set_rules(kStateAny, kLevel, jga::kGoalNoHit); int32_t hp = 1000;
          for (int k = 0; k < 10; k++) { idle(e, 5, hp, 1000); e.tick(hp, 1000, kNeutral, kLight); if (k % 3 == 0) { hp -= 10; e.tick(hp, 1000, jgh::kHit, kLight); } idle(e, 31, hp, 1000); }
          CHECK(e.of() == 10 && e.won() == 6); e.clear_score(); CHECK(e.of() == 0); }
    }
#ifdef JGD_HAVE_TUNE
    // ---- the preview with edits, on the synthetic ghost: tune off = the plain answer; an edit moves the shares, which still add up
    {
        const std::vector<uint8_t> b = slurp(argv[1]);
        jgh::Ghost g; std::string why;
        CHECK(jgh::load(b.data(), b.size(), &g, &why));
        int tried = 0, same_off = 0, moved = 0, sums = 0, edited = 0, up = 0;
        for (int lv = 0; lv < 4; lv++) for (const jgh::KeyEnt& e : g.keys[lv]) {
            if (e.total < g.band.min_count[lv] || e.n < 2) continue;
            jgt::Think p; p.ok = true; p.level = lv; p.key = e.key; p.total = e.total;
            for (int i = 0; i < jgh::kFeats; i++) p.f[i] = uint8_t((e.key >> (4 * i)) & 0xF);
            uint32_t sum = 0; std::vector<jgt::Reply> all;
            for (unsigned j = 0; j < e.n; j++) { const jgh::Choice& c = g.choi[e.first + j]; jgt::Reply r; r.action = c.action; r.count = c.count; r.cls = g.act[c.action].cls; all.push_back(r); sum += c.count; }
            std::stable_sort(all.begin(), all.end(), [](const jgt::Reply& x, const jgt::Reply& y) { return x.count > y.count; });
            for (size_t i = 0; i < all.size() && p.n < 3; i++) { all[i].share = double(all[i].count) / sum; p.r[p.n++] = all[i]; }
            jgh::Tune off; const jgt::Think a = edited_think(p, g, nullptr, off);
            bool eq = a.n == p.n; for (int i = 0; eq && i < p.n; i++) eq = a.r[i].action == p.r[i].action && a.r[i].share == p.r[i].share;
            if (eq) same_off++;
            tried++;
            jgh::Tune t; t.on = true; for (auto& row : t.cls_band) for (float& v : row) v = 1.0f;
            for (auto& row : t.dir_band) for (float& v : row) v = 1.0f;
            const int c0 = p.r[p.n - 1].cls;
            if (c0 == jgh::kAir || c0 > 7) continue;
            edited++;   // a jump is movement unless it attacks (lane 2's tune_weight): no class weight to test here
            for (auto& row : t.cls_band) row[c0 & 7] = 4.0f;   // favour the least likely reply's class
            const jgt::Think ed = edited_think(p, g, nullptr, t);
            double s = 0; bool all_kept = true;
            for (int i = 0; i < ed.n; i++) { s += ed.r[i].share; if (ed.r[i].share < 0 || ed.r[i].share > 1) all_kept = false; }
            if (all_kept && s <= 1.0 + 1e-9) sums++;
            double before = 0, after = 0;
            for (int i = 0; i < p.n; i++) if ((p.r[i].cls & 7) == (c0 & 7)) before += p.r[i].share;
            for (int i = 0; i < ed.n; i++) if ((ed.r[i].cls & 7) == (c0 & 7)) after += ed.r[i].share;
            if (after + 1e-9 >= before) moved++;   // never down (equal when every choice there is that class)
            if (after > before + 1e-9) up++;
        }
        CHECK(tried > 0 && same_off == tried && edited > tried / 2 && sums == edited && moved == edited && up > edited / 2);
        std::printf("preview with edits: %d entries, tune off = plain %d; %d edited: shares sane %d, favoured class never down %d, up %d\n", tried, same_off, edited, sums, moved, up);
    }
#endif
    std::printf("ghost_drill_test: %d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
