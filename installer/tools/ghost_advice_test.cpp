// Host test of ghost creative control lane 1: installer/port/jsp/jsp_ghost_stats.h (the per-match counters, ghost_stats.txt, recordings to
// ticks) and installer/port/jsp/jsp_ghost_advice.h (the suggestion engine). No game, no GPU.
//   ghost_advice_test <ghost_stats_vectors.csv> <synth.jghost> <synth_rec.csv> <out dir>
//       the shared vectors (Python counts = C++ counts), scripted tick feeds with known counts, the stats file, recordings (refusals, fuzz,
//       privacy), the advice rules (thresholds, low data, ranking, determinism, wording), My best, presets. Writes <out dir>/*.cpp.txt for
//       the Python parity check in ghost_advice_test.sh.
//   ghost_advice_test --report [--ghost G.jghost] [--movemap M.csv] REC.csv ...
//       the lines and advice of real recordings (aggregate numbers only; nothing from the "# player" lines is ever read)
#include "../port/jsp/jsp_ghost_advice.h"
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>
static int fails = 0, checks = 0;
#define CHECK(c) do { checks++; if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
using namespace jgh;

static std::string slurp(const char* p)
{
    std::ifstream f(p, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}
static void spit(const std::string& p, const std::string& s) { std::ofstream f(p, std::ios::binary); f << s; }
static std::string tokens(const jgs::MatchStats& s)   // the key=value part of a line, space separated (ghost_stats.py tokens())
{
    jgs::MatchLine l; l.s = s;
    const std::string t = jgs::save_line(l);
    std::vector<std::string> v; std::string cur;
    for (char c : t) { if (c == '\t') { v.push_back(cur); cur.clear(); } else cur += c; }
    v.push_back(cur);
    std::string o;
    for (size_t i = 7; i < v.size(); i++) { if (!o.empty()) o += ' '; o += v[i]; }
    return o;
}
static bool ascii(const std::string& s) { for (char c : s) if ((unsigned char)c < 0x20 || (unsigned char)c > 0x7E) return false; return true; }
static int count_pct(const std::string& s) { int n = 0; for (size_t i = s.find(" %"); i != std::string::npos; i = s.find(" %", i + 1)) n++; return n; }
static bool has(const std::string& s, const char* w) { return s.find(w) != std::string::npos; }
static bool lower_has(std::string s, const char* w) { for (char& c : s) if (c >= 'A' && c <= 'Z') c += 32; return s.find(w) != std::string::npos; }

// ---- scripted feeds ---------------------------------------------------------------------------------------------------------------------
struct Feed {
    jgs::MatchStats s; jgs::Tick t;
    Feed() { t.f[fD] = 1; t.player_cls = kNeutral; t.ghost_cls = kNeutral; t.player_hp = t.player_hp_max = t.ghost_hp = t.ghost_hp_max = 400000; t.gx = 3; run(1); }   // one quiet tick first: the first tick of a feed never starts anything
    void run(int n) { for (int i = 0; i < n; i++) s.tick(t); }
};

static void test_vectors(const char* path)
{
    std::ifstream f(path);
    std::string ln;
    std::map<std::string, jgs::MatchStats> st;
    std::map<std::string, std::string> want;
    int ticks = 0;
    while (std::getline(f, ln)) {
        while (!ln.empty() && ln.back() == '\r') ln.pop_back();   // a CRLF checkout
        if (ln.empty() || ln[0] == '#') continue;
        std::vector<std::string> p; std::string cur;
        for (char c : ln) { if (c == ',') { p.push_back(cur); cur.clear(); } else cur += c; }
        p.push_back(cur);
        if (p[0] == "T" && p.size() == 16) {
            jgs::Tick t;
            t.f[fD] = (uint8_t)std::atoi(p[2].c_str()); t.player_cls = std::atoi(p[3].c_str()); t.ghost_cls = std::atoi(p[4].c_str());
            t.player_hp = std::atoi(p[5].c_str()); t.player_hp_max = std::atoi(p[6].c_str()); t.ghost_hp = std::atoi(p[7].c_str()); t.ghost_hp_max = std::atoi(p[8].c_str());
            t.px = std::strtof(p[9].c_str(), nullptr); t.pz = std::strtof(p[10].c_str(), nullptr); t.gx = std::strtof(p[11].c_str(), nullptr); t.gz = std::strtof(p[12].c_str(), nullptr);
            t.player_act = std::atoi(p[13].c_str()); t.ghost_act = std::atoi(p[14].c_str()); t.player_buttons = std::atoi(p[15].c_str());
            st[p[1]].tick(t); ticks++;
        } else if (p[0] == "E" && p.size() >= 3) want[p[1]] = ln.substr(3 + p[1].size());
    }
    CHECK(st.size() == 3 && ticks > 3000);
    for (auto& kv : st) {
        kv.second.finish();
        const std::string got = tokens(kv.second);
        if (got != want[kv.first]) std::printf("vector stream %s:\n  got  %s\n  want %s\n", kv.first.c_str(), got.c_str(), want[kv.first].c_str());
        CHECK(got == want[kv.first]);
    }
    std::printf("vectors: %d ticks in %zu streams, C++ counts = Python counts\n", ticks, st.size());
}

static void test_feeds()
{
    {   // guard by range: 10 close attacks, guarded 3 (one at the start tick, one 15 ticks in, one 20 in = the window's last tick), and one at 21 (late)
        Feed x;
        const int when[10] = { 0, -1, 15, -1, 20, 21, -1, -1, -1, -1 };
        for (int i = 0; i < 10; i++) {
            x.t.ghost_cls = kLight; x.t.ghost_act = 100 + i;
            for (int k = 0; k <= 25; k++) {
                x.t.player_cls = (when[i] >= 0 && k >= when[i] && k < when[i] + 3) ? kGuard : kNeutral;
                if (k == 22) x.t.ghost_cls = kNeutral;
                x.run(1);
            }
            x.t.player_cls = kNeutral; x.run(10);
        }
        CHECK(x.s.guard_band[0].n == 3 && x.s.guard_band[0].d == 10);
        CHECK(x.s.guard_band[1].d == 0 && x.s.guard_band[2].d == 0);
        CHECK(x.s.pun_given.d == 10 && x.s.pun_given.n == 0);   // each attack ended up close without hitting: an opening, not taken
        // a mid-range attack counts at mid
        x.t.f[fD] = 3; x.t.ghost_cls = kHeavy; x.run(1); x.t.ghost_cls = kNeutral; x.run(30);
        CHECK(x.s.guard_band[1].d == 1);
        // an unknown band counts nowhere
        x.t.f[fD] = kU; x.t.ghost_cls = kHeavy; x.run(1); x.t.ghost_cls = kNeutral; x.run(30);
        CHECK(x.s.guard_band[0].d + x.s.guard_band[1].d + x.s.guard_band[2].d == 11);
    }
    {   // combo continuation, repeat, openings
        Feed x;
        x.t.player_cls = kLight; x.t.player_act = 100; x.run(1);
        x.t.ghost_hp -= 1000; x.run(1);
        x.run(4); x.t.player_act = 101; x.run(1);                  // a new Light 6 ticks after the hit: continued
        x.t.player_cls = kNeutral; x.run(30);
        x.t.player_cls = kLight; x.t.player_act = 102; x.run(1);
        x.t.ghost_hp -= 1000; x.run(1);
        x.t.ghost_hp -= 500; x.run(1);                             // the same hit (1 tick later)
        x.run(15); x.t.player_act = 103; x.run(1);                 // too late (16 ticks)
        x.t.player_cls = kNeutral; x.run(30);
        CHECK(x.s.cont.n == 1 && x.s.cont.d == 2);
        CHECK(x.s.openings == 2 && x.s.dmg_dealt == 2500);
        CHECK(x.s.punished.d == 4 && x.s.attack.n == 4 && x.s.attack.d == 4);
        CHECK(x.s.repeat.n == 3 && x.s.repeat.d == 4 && x.s.longest == 4);
    }
    {   // the class-change rule when the act id is unknown: Light Light (same class, no ids) is one start
        Feed x;
        x.t.player_cls = kLight; x.run(5); x.t.player_cls = kHeavy; x.run(5); x.t.player_cls = kLight; x.run(5);
        CHECK(x.s.punished.d == 3 && x.s.repeat.n == 0);
    }
    {   // punishing their missed attack
        Feed x;
        x.t.ghost_cls = kHeavy; x.t.ghost_act = 5; x.run(10); x.t.ghost_cls = kNeutral; x.run(1);   // ends close, nobody hit: an opening
        x.run(4); x.t.player_cls = kLight; x.t.player_act = 7; x.run(1); x.run(3); x.t.ghost_hp -= 2000; x.run(1);
        x.t.player_cls = kNeutral; x.run(40);
        x.t.ghost_cls = kHeavy; x.t.ghost_act = 6; x.run(10); x.t.ghost_cls = kNeutral; x.run(40);   // an opening not taken
        x.t.f[fD] = 4; x.t.ghost_cls = kHeavy; x.t.ghost_act = 8; x.run(10); x.t.ghost_cls = kNeutral; x.run(40);   // too far: no opening
        x.t.f[fD] = 1; x.t.ghost_cls = kHeavy; x.t.ghost_act = 9; x.run(5); x.t.player_hp -= 3000; x.run(5); x.t.ghost_cls = kNeutral; x.run(40);   // it hit you: no opening
        CHECK(x.s.pun_given.n == 1 && x.s.pun_given.d == 2);
    }
    {   // hit runs: the spot 8 ticks before, punished after your attack, refills
        Feed x;
        x.t.player_cls = kLight; x.t.player_act = 1; x.run(10);
        x.t.player_cls = kHit; x.t.player_hp -= 4000; x.run(1); x.t.player_hp -= 1000; x.run(1);
        x.t.player_cls = kNeutral; x.run(30);
        x.t.f[fD] = 3; x.run(10); x.t.player_hp -= 2000; x.run(1); x.run(30);
        CHECK(x.s.runs == 2 && x.s.punished.n == 1 && x.s.punished.d == 1);
        CHECK(x.s.dmg_taken_spot[0][kLight] == 5000 && x.s.runs_spot[0][kLight] == 1);
        CHECK(x.s.dmg_taken_spot[1][kNeutral] == 2000 && x.s.dmg_taken == 7000);
        x.t.player_hp = 400000; x.run(1);   // a refill does not count as damage
        CHECK(x.s.dmg_taken == 7000);
        // a second hit run during the same attack is not a second punish (n <= d; the real CPU recordings had runs inside one long attack)
        x.t.player_cls = kLight; x.t.player_act = 2; x.run(10); x.t.player_hp -= 100; x.run(1); x.run(25); x.t.player_hp -= 100; x.run(1); x.run(25);
        CHECK(x.s.punished.n == 2 && x.s.punished.d == 2 && x.s.runs == 4);
    }
    {   // getting up (approximate): 50 Hit ticks then Guard; hit again within 90; a short Hit run is not a knockdown
        Feed x;
        x.t.player_cls = kHit; x.run(50); x.t.player_cls = kGuard; x.run(1); x.t.player_cls = kNeutral; x.run(30);
        x.t.player_hp -= 1000; x.run(1); x.run(100);
        x.t.player_cls = kHit; x.run(30); x.t.player_cls = kNeutral; x.run(10);
        x.t.player_cls = kHit; x.run(46); x.t.player_cls = kNeutral; x.run(30);   // waited
        x.s.finish();
        CHECK(x.s.wake == 2 && x.s.wake_choice[jgs::kWakeGuard] == 1 && x.s.wake_choice[jgs::kWakeWait] == 1 && x.s.wake_hit == 1);
    }
    {   // movement, support presses
        Feed x;
        x.t.player_buttons = 0;
        for (int i = 0; i < 10; i++) { x.t.px += 0.2f; x.run(1); }                 // toward (the opponent is at +x)
        for (int i = 0; i < 5; i++) { x.t.px -= 0.2f; x.run(1); }                  // away
        for (int i = 0; i < 5; i++) { x.t.pz += 0.2f; x.run(1); }                  // sideways: neither
        x.t.player_buttons = jgs::kSupportBtn; x.run(3); x.t.player_buttons = 0; x.run(1); x.t.player_buttons = jgs::kSupportBtn; x.run(1);
        CHECK(x.s.toward == 10 && x.s.away == 5 && x.s.support == 2 && x.s.input_ticks == 25);
        CHECK(x.s.ticks_band[0] == 26 && x.s.hp_max == 400000);
    }
    {   // the edge split: damage taken in the corner of the box both fighters moved in
        Feed x;
        for (int i = 0; i < 1200; i++) {
            const double a = i * 0.05;
            x.t.px = (float)(10 * std::cos(a)); x.t.pz = (float)(10 * std::sin(a * 1.3)); x.t.gx = x.t.px + 2; x.t.gz = x.t.pz;
            if (i == 300 || i == 900) { x.t.px = 9.9f; x.t.pz = 9.9f; x.t.player_hp -= 5000; }
            if (i == 600) { x.t.px = 0; x.t.pz = 0; x.t.player_hp -= 1000; }
            x.run(1);
        }
        x.s.finish();
        CHECK(x.s.edge_ok == 1 && x.s.edge_runs == 2 && x.s.open_runs == 1 && x.s.edge_dmg == 10000 && x.s.open_dmg == 1000);
        CHECK(x.s.edge_ticks + x.s.open_ticks == 1206);   // 201 samples (1201 ticks with the quiet one), 6 ticks each
        const uint32_t e = x.s.edge_dmg; x.s.finish(); CHECK(x.s.edge_dmg == e);   // idempotent
        CHECK(x.s.pos_.capacity() == 0 && x.s.mine_.capacity() == 0 && x.s.run_pos_.capacity() == 0);   // review L1-1: no buffers kept after finish()
        { jgs::StatsFile sf; Feed z; z.run(3000); jgs::MatchLine ml; ml.s = z.s; sf.add(ml); CHECK(sf.lines.back().s.pos_.capacity() == 0); }
        Feed y; y.run(50); y.s.finish(); CHECK(y.s.edge_ok == 0);                  // too few samples
    }
}

// ---- the stats file ---------------------------------------------------------------------------------------------------------------------
static void test_file()
{
    jgs::StatsFile f;
    CHECK(f.parse("") && f.lines.empty());
    jgs::MatchLine l; l.day = 20261130; l.character = 39; l.opponent = 7; l.level = 2; l.result = jgs::kWin;
    l.s.guard_band[0] = { 41, 340 }; l.s.cont = { 19, 90 }; l.s.dmg_taken = 123456; l.s.dmg_taken_spot[1][2] = 777; l.s.runs_spot[1][2] = 3; l.s.hp_max = 400000;
    l.score = jgs::score_of(l.result, 300000, 123456, 400000);
    CHECK(std::fabs(l.score - 1.221) < 1e-9);
    f.add(l);
    const std::string t = f.save();
    CHECK(t.rfind("# jgstats 1\n", 0) == 0 && has(t, "guard_close=41/340") && has(t, "cont=19/90") && has(t, "spot_1_2=777") && has(t, "\t1.221\t"));
    jgs::StatsFile g;
    CHECK(g.parse(t + "# a note\n20261201\t39\t7\t2\t1\t1.000\tsrc=ghost\tfuture_key=5/9\tguard_close=1/2\n"));
    CHECK(g.lines.size() == 2 && g.lines[1].other_keys.size() == 1 && g.lines[1].other_keys[0] == "future_key=5/9" && g.other.size() == 1);
    CHECK(g.lines[0].s.guard_band[0].n == 41 && g.lines[0].s.dmg_taken_spot[1][2] == 777);
    { jgs::StatsFile h; CHECK(h.parse(g.save())); CHECK(h.save() == g.save()); }   // round trip, unknown keys and comments kept
    // malformed lines dropped
    const char* bad[] = {
        "x\t39\t7\t2\t1\t1.0", "20261130\t39\t7\t2\t1", "20261130\t39\t7\t9\t1\t1.0", "20261130\t39\t7\t2\t1\t1.0\tguard_close=5/2",
        "20261130\t39\t7\t2\t1\t1.0\tguard_close=1/2\tguard_close=1/2", "20261130\t39\t7\t2\t1\tnan", "20261130\t39\t7\t2\t1\t1.0\tcont=abc",
        "20261130\t39\t7\t2\t1\t1.0\tspot_3_1=5", "20261130\t39\t7\t2\t1\t1.0\tBad-Key=1", "20261130\t39\t7\t2\t1\t1.0\t\xC3\xA9=1",
        "20261130\t39\t7\t2\t1\t1.0\tdmg_taken=99999999999", "20261130\t1000\t7\t2\t1\t1.0", "20261130\t39\t7\t2\t1\t1.0\t=5",
    };
    for (const char* b : bad) { jgs::StatsFile h; CHECK(h.parse(std::string("# jgstats 1\n") + b + "\n")); CHECK(h.lines.empty() && h.dropped == 1); }
    { jgs::StatsFile h; CHECK(!h.parse("# jgstats 2\n")); }   // a newer file is left alone
    // the cap: the newest 1000
    jgs::StatsFile c;
    for (int i = 0; i < 1005; i++) { jgs::MatchLine m; m.day = 20260000 + i; c.add(m); }
    CHECK(c.lines.size() == 1000 && c.lines.front().day == 20260005);
    { jgs::StatsFile h; CHECK(h.parse(c.save() + "20270101\t1\t2\t0\t0\t0.5\n")); CHECK(h.lines.size() == 1000 && h.lines.back().day == 20270101); }
    c.clear(); CHECK(c.lines.empty());
}

// ---- recordings -------------------------------------------------------------------------------------------------------------------------
static const char* kMoveMap = "# test map\n1,0\n2,1\n10,2\n11,3\n12,4\n20,5\n30,6\n40,7\n";
// a format 3 recording: Player 1 (slot 0, character 39, on the pad) against a CPU (slot 2, character 17); the opponent attacks every 60
// ticks, the player guards every second one (R1, act 30) or is hit (act 40), then answers with Square (act 10)
static std::string make_rec(int rows, const char* tag, bool aw)
{
    jgr::Meta m; m.build = "1234abcd"; m.date = "20261130-101500"; m.stage = 3; m.chars[0] = 39; m.chars[2] = 17; m.ctl[0] = 0; m.ctl[2] = 2;
    m.team[0] = 0; m.team[2] = 1; m.time_limit = 300; m.names[0] = tag;
    std::string s = jgr::header(m);
    jgr::Row r; r.f[0].ok = r.f[2].ok = true;
    r.f[0].hp = r.f[0].hp_max = r.f[2].hp = r.f[2].hp_max = 400000;
    r.f[0].x = 0; r.f[2].x = 3; r.f[0].act = r.f[2].act = 1;
    for (int t = 0; t < rows; t++) {
        const int ph = t % 60, cyc = t / 60;
        r.tick = (uint32_t)t; r.pad = jgr::Pad();
        r.f[0].dmg = r.f[2].dmg = 0;
        r.f[2].act = ph >= 1 && ph < 12 ? 10 : 1;
        const bool guard = cyc % 2 == 0;
        if (ph >= 2 && ph < 14) { if (guard) { r.pad.buttons = jgs::kBtnR1; r.f[0].act = 30; } else if (ph >= 6) r.f[0].act = 40; }
        else if (ph >= 20 && ph < 22) { r.pad.buttons = jgs::kBtnSq; r.f[0].act = 10; }
        else if (ph >= 22 && ph < 34) r.f[0].act = 10;
        else r.f[0].act = 1;
        if (!guard && ph == 6) { r.f[0].hp -= 2000; r.f[0].dmg = 2000; }
        if (ph == 26) { r.f[2].hp -= 3000; r.f[2].dmg = 3000; }
        if (ph == 40 && cyc % 3 == 0) r.pad.buttons = jgs::kBtnL1;
        r.f[0].x = (float)(0.01 * (t % 300)); r.f[2].x = r.f[0].x + 3.0f;
        r.f[0].aw = aw ? (int64_t)((r.pad.buttons & jgs::kBtnR1) ? (1 << 8) : 0) | ((r.pad.buttons & jgs::kBtnSq) ? (1 << 4) : 0) | ((r.pad.buttons & jgs::kBtnL1) ? (1 << 12) : 0) : -1;
        r.f[2].aw = -1;
        r.combo = 0;
        char b[2048]; jgr::format_row(r, b, sizeof b); s += b;
    }
    return s;
}

static void test_recordings(const std::string& out, const std::string& synth_rec, const jgh::Ghost& synth)
{
    jgs::ClassMap m;
    std::string why;
    CHECK(jgs::add_movemap(kMoveMap, 39, &m, &why) && jgs::add_movemap(kMoveMap, 17, &m, &why));
    { jgs::ClassMap x; CHECK(!jgs::add_movemap("1,0\nzz,3\n", -1, &x, &why) && x.empty() && why == "movemap line 2"); CHECK(!jgs::add_movemap("1,9\n", -1, &x)); }
    const std::string text = make_rec(1800, "SecretName", true);
    jgs::Recording r;
    CHECK(jgs::parse_recording(text.data(), text.size(), &r, &why));
    CHECK(r.format == 3 && r.day == 20261130 && r.local == 0 && r.chars[2] == 17 && r.rows.size() == 1800 && r.bad_rows == 0);
    jgs::MatchLine l;
    CHECK(jgs::line_from_recording(r, m, &l));
    // 30 opponent attacks at close range, 15 guarded; 15 hits taken; 30 Square answers, each landing
    CHECK(l.character == 39 && l.opponent == 17 && l.source == "rec" && l.level == 0);
    CHECK(l.s.guard_band[0].n == 15 && l.s.guard_band[0].d == 30);
    CHECK(l.s.runs == 15 && l.s.dmg_taken == 30000 && l.s.dmg_dealt == 90000 && l.s.openings == 30);
    CHECK(l.s.punished.d == 30 && l.s.support == 10);
    CHECK(l.result == jgs::kWin);
    const std::string line = jgs::save_line(l);
    CHECK(!has(line, "Secret"));
    spit(out + "/rec3.csv", text);
    spit(out + "/rec3.cpp.txt", line + "\n");
    // the same without the map: classes from the inputs (Player 1's pad; the CPU has no action word, so its attacks are unknown)
    { jgs::MatchLine l2; CHECK(jgs::line_from_recording(r, jgs::ClassMap(), &l2)); CHECK(l2.s.guard_band[0].d == 0 && l2.s.punished.d == 30 && l2.s.dmg_taken == 30000); }
    // format 1 (no action words): the same counts from the pad
    { const std::string t1 = make_rec(1800, "", false); jgs::Recording r1; CHECK(jgs::parse_recording(t1.data(), t1.size(), &r1, &why)); jgs::MatchLine l1;
      CHECK(jgs::line_from_recording(r1, m, &l1)); CHECK(l1.s.guard_band[0].n == 15 && l1.s.support == 10); }
    // the Python-made synthetic recording (format 1, all CPU), classes from the synthetic ghost's MOVE table
    {
        jgs::ClassMap gm; jgs::add_ghost(synth, &gm);
        CHECK(!gm.empty());
        jgs::Recording rs; CHECK(jgs::parse_recording(synth_rec.data(), synth_rec.size(), &rs, &why));
        jgs::MatchLine ls; CHECK(jgs::line_from_recording(rs, gm, &ls));
        CHECK(ls.character == 39 && ls.s.ticks > 1000);
        spit(out + "/synth.cpp.txt", jgs::save_line(ls) + "\n");
    }
    // refusals
    auto refused = [&](const std::string& t, const char* w) { jgs::Recording x; std::string y; const bool ok = jgs::parse_recording(t.data(), t.size(), &x, &y); return !ok && y == w; };
    CHECK(refused("", "empty"));
    CHECK(refused("hello world\n1,2,3\n", "not a ghost recording"));
    CHECK(refused(text.substr(0, text.find("tick,")), "not a ghost recording"));
    { std::string t = text; t.insert(t.find("tick,"), "# side opponent\n"); CHECK(refused(t, "the other player's side")); }
    { std::string t = text; const size_t p = t.find("# local_slot 0"); t.replace(p, 14, "# local_slot 7"); CHECK(refused(t, "local slot")); }
    { std::string t = text; const size_t p = t.find("# local_slot 0"); t.replace(p, 14, "# local_slot 1"); CHECK(refused(t, "no local fighter")); }
    CHECK(refused(make_rec(50, "", true), "too short"));
    { std::string t = text; const size_t p = t.find("format 3"); t.replace(p, 8, "format x"); CHECK(refused(t, "format line")); }
    // bad rows are skipped and counted; a NaN or out-of-range fighter is unreadable for that row
    {
        std::string t = text;
        t += "12,1,2,3\n";
        t += std::string(5000, '7') + "\n";
        {   // row 500: fighter 0's x (column 11) becomes nan; the column count stays
            const size_t p = t.find("\n500,") + 1, q = t.find('\n', p);
            std::string row = t.substr(p, q - p);
            size_t a = 0; for (int k = 0; k < 11; k++) a = row.find(',', a) + 1;
            row.replace(a, row.find(',', a) - a, "nan");
            t.replace(p, q - p, row);
        }
        jgs::Recording x; CHECK(jgs::parse_recording(t.data(), t.size(), &x, &why));
        CHECK(x.bad_rows == 2);
        bool found = false; for (const auto& row : x.rows) if (row.tick == 500) { found = true; CHECK(!row.f[0].ok); }
        CHECK(found);
    }
    // seeded fuzz: random byte edits never crash and never give a fighter a non-finite position
    {
        const std::string base = make_rec(240, "", true);
        uint32_t s = 12345; int parsed = 0;
        for (int it = 0; it < 400; it++) {
            std::string t = base;
            const int edits = 1 + it % 40;
            for (int e = 0; e < edits; e++) {
                s = s * 1664525u + 1013904223u; const size_t at = (s >> 8) % t.size();
                s = s * 1664525u + 1013904223u; const int k = (s >> 24) % 4;
                const char ch = "0123456789,-.\n#ae\0\xff"[(s >> 3) % 19];
                if (k == 0) t[at] = ch; else if (k == 1) t.insert(t.begin() + at, ch); else if (k == 2) t.erase(at, 1); else t.insert(at, "nan");
            }
            jgs::Recording x; std::string y;
            if (jgs::parse_recording(t.data(), t.size(), &x, &y)) {
                parsed++;
                for (const auto& row : x.rows) for (const auto& f : row.f) if (f.ok) CHECK(std::isfinite(f.x) && std::isfinite(f.z) && f.hp_max > 0 && f.hp <= f.hp_max);
                jgs::MatchLine z; if (jgs::line_from_recording(x, m, &z)) { jgs::StatsFile sf; sf.add(z); jgs::StatsFile back; CHECK(back.parse(sf.save()) && back.lines.size() == 1); }
            }
        }
        std::printf("fuzz: 400 mutated recordings, %d still parsed, no crash\n", parsed);
    }
}

// ---- advice -----------------------------------------------------------------------------------------------------------------------------
struct Spec {
    int result = jgs::kLoss; double score = 0.2; int opp = 7;
    jgs::Counter guard[3] = { { 6, 30 }, { 9, 30 }, { 6, 30 } }, cont = { 6, 20 }, punished = { 4, 20 }, pun_given = { 3, 10 }, attack = { 40, 100 }, repeat = { 10, 40 };
    uint32_t close = 9000, far = 9000, dmg[3] = { 100000, 60000, 40000 }, runs[3] = { 10, 6, 4 }, open[3] = { 6, 6, 6 };
};
static jgs::MatchLine line_of(const Spec& s, int day)
{
    jgs::MatchLine l; l.day = (uint32_t)day; l.character = 39; l.opponent = s.opp; l.level = 2; l.result = s.result; l.score = s.score;
    for (int b = 0; b < 3; b++) { l.s.guard_band[b] = s.guard[b]; l.s.dmg_taken_spot[b][kNeutral] = s.dmg[b]; l.s.runs_spot[b][kNeutral] = s.runs[b]; l.s.openings_band[b] = s.open[b]; }
    l.s.cont = s.cont; l.s.punished = s.punished; l.s.pun_given = s.pun_given; l.s.attack = s.attack; l.s.repeat = s.repeat;
    l.s.ticks_band[0] = s.close; l.s.ticks_band[1] = 9000; l.s.ticks_band[2] = s.far;
    l.s.dmg_taken = s.dmg[0] + s.dmg[1] + s.dmg[2]; l.s.runs = s.runs[0] + s.runs[1] + s.runs[2]; l.s.dmg_dealt = 150000; l.s.openings = 18; l.s.hp_max = 400000;
    l.s.finished_ = true;
    return l;
}
static void check_no_record(const jga::Result& r);
static void check_wording(const jga::Result& r)
{
    static const char* banned[] = { "bad", "weak", "poor", "terrible", "should", "mistake", "fail", "wrong", "lazy", "noob", "careless", "never", "always", "awful", "sloppy" };
    for (const jga::Advice& a : r.all) {
        CHECK(!a.headline.empty() && a.headline.size() <= 90 && ascii(a.headline) && ascii(a.why) && ascii(a.action_word) && ascii(a.ghost_word));
        CHECK(count_pct(a.headline) >= 2 || (has(a.headline, " a minute") && has(a.headline, " in ")));   // two numbers
        CHECK(has(a.headline, " of ") || has(a.headline, "matches)") || has(a.headline, " min)"));       // and a sample size
        CHECK(count_pct(a.why) >= 2 || has(a.why, "a minute"));
        CHECK(!a.action_word.empty());
        for (const char* w : banned) { CHECK(!lower_has(a.headline, w)); CHECK(!lower_has(a.why, w)); CHECK(!lower_has(a.action_word, w)); }
        if (a.headline.size() > 90 || (count_pct(a.headline) < 2 && !has(a.headline, " a minute"))) std::printf("  wording: %s\n", a.headline.c_str());
    }
    for (const jga::Waiting& w : r.waiting) { CHECK(w.text.rfind("Not enough", 0) == 0 && w.text.size() <= 90 && ascii(w.text)); }
    check_no_record(r);
}
// owner ruling 2026-11-30: no win / loss count, record, win rate or streak in any text the player can see
static bool shows_record(std::string s)
{
    for (char& c : s) if (c >= 'A' && c <= 'Z') c += 32;
    static const char* words[] = { "wins", "losses", "win rate", "winrate", "streak", "w-l", "w/l", "record:", "victories", "defeats" };
    for (const char* w : words) if (s.find(w) != std::string::npos) return true;
    static const char* after[] = { " win", " won", " loss", " lost", " defeat", " victor" };   // a number right before: "3 won", "5 losses"
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] < '0' || s[i] > '9') continue;
        size_t j = i; while (j < s.size() && s[j] >= '0' && s[j] <= '9') j++;
        for (const char* a : after) if (s.compare(j, std::strlen(a), a) == 0) return true;
        if (j + 1 < s.size() && (s[j] == '-' || s[j] == ':') && s[j + 1] >= '0' && s[j + 1] <= '9' && (i == 0 || s[i - 1] == ' ')) return true;   // "3-2" / "3:2"
    }
    for (const char* b : { "won ", "lost " }) for (size_t k = s.find(b); k != std::string::npos; k = s.find(b, k + 1)) {
        const size_t d = k + std::strlen(b);
        if (d < s.size() && s[d] >= '0' && s[d] <= '9') return true;   // "won 3", "lost 62 %": lost / won never next to a number
    }
    return false;
}
static void check_no_record(const jga::Result& r)
{
    std::vector<std::string> v = { jga::to_text(r) };
    for (const jga::Advice& a : r.all) { v.push_back(a.headline); v.push_back(a.why); v.push_back(a.action_word); v.push_back(a.ghost_word);
                                         v.push_back(a.ev.side_a ? a.ev.side_a : ""); v.push_back(a.ev.side_b ? a.ev.side_b : ""); }
    for (const jga::Waiting& w : r.waiting) v.push_back(w.text);
    for (const jga::StatRow& s : r.stats) v.push_back(s.label);
    for (const std::string& s : v) { const bool bad = shows_record(s); CHECK(!bad); if (bad) std::printf("  shows a record: %s\n", s.c_str()); }
}
// owner 2026-11-30: "i dont want the win vs loss data on the ghost showing". No text the player can see (advice headlines, Why? card
// lines and labels, action / ghost words, waiting lines, stat labels) holds won, lost, win, wins, loss or losses as a word, any case.
static bool has_wl_word(const std::string& s)
{
    static const char* const ws[] = { "won", "lost", "win", "wins", "loss", "losses" };
    for (size_t i = 0; i < s.size();) {
        if (!std::isalpha((unsigned char)s[i])) { i++; continue; }
        size_t j = i; std::string w; while (j < s.size() && std::isalpha((unsigned char)s[j])) w += char(std::tolower((unsigned char)s[j++]));
        for (const char* x : ws) if (w == x) return true;
        i = j;
    }
    return false;
}
static int check_no_wl_words(const jga::Result& r)
{
    std::vector<std::string> v = { jga::to_text(r) };
    for (const jga::Advice& a : r.all) {
        v.push_back(a.headline); v.push_back(a.why); v.push_back(a.action_word); v.push_back(a.ghost_word);
        v.push_back(a.ev.side_a ? a.ev.side_a : ""); v.push_back(a.ev.side_b ? a.ev.side_b : "");
        // the Why? card lines: the why cut at sentences, as the Workshop model cuts it
        for (size_t s0 = 0; s0 < a.why.size();) { size_t e = a.why.find(". ", s0); e = e == std::string::npos ? a.why.size() : e + 1; v.push_back(a.why.substr(s0, e - s0)); s0 = e; }
    }
    for (const jga::Waiting& w : r.waiting) v.push_back(w.text);
    for (const jga::StatRow& s : r.stats) v.push_back(s.label);
    v.push_back(r.side_b);
    for (const std::string& s : v) { const bool bad = has_wl_word(s); CHECK(!bad); if (bad) std::printf("  win / loss word shown: %s\n", s.c_str()); }
    return (int)v.size();
}
static const jga::Advice* find(const jga::Result& r, int id) { for (const jga::Advice& a : r.all) if (a.id == id) return &a; return nullptr; }
static const jga::Waiting* findw(const jga::Result& r, const char* s) { for (const jga::Waiting& w : r.waiting) if (!std::strcmp(w.stat, s)) return &w; return nullptr; }

static void test_advice(const jgh::Ghost& synth)
{
    // 20 matches: 5 best early (score 1.4, guarding 60 % at close), 15 others (20 %); the last 10 are all "others"
    jgs::StatsFile f;
    for (int i = 0; i < 20; i++) {
        Spec s;
        if (i < 5) { s.result = jgs::kWin; s.score = 1.4; s.guard[0] = { 18, 30 }; }
        f.add(line_of(s, 20261101 + i));
    }
    const jga::Result r = jga::advise(f, 39, nullptr, {});
    std::printf("%s", jga::to_text(r).c_str());
    CHECK(r.matches == 20 && !std::strcmp(r.side_b, "best") && r.m_b == 5);
    CHECK(!r.top.empty() && r.top[0].id == 10 && r.top[0].kind == jga::kCoach && r.top[0].act == jga::kActDrill);
    if (!r.top.empty()) {
        const jga::Advice& a = r.top[0];
        CHECK(has(a.headline, "Close range: you guarded 20 %") && has(a.headline, "(60 of 300)") && has(a.headline, "60 %") && has(a.headline, "5 best"));
        CHECK(a.ev.n_a == 60 && a.ev.d_a == 300 && a.ev.n_b == 90 && a.ev.d_b == 150 && a.ev.matches_a == 10 && a.ev.matches_b == 5);
        CHECK(!std::strcmp(a.ev.stat, "guard_close") && !std::strcmp(a.ev.side_a, "last") && !std::strcmp(a.ev.side_b, "best"));
        CHECK(a.drill_band == 0 && a.drill_doing == 0xF && a.drill_goal == jga::kGoalNoHit);
        CHECK(a.slider == jga::kDef && a.step == 3 && a.ghost_word == "Ghost: Defence +3" && a.action_word == "Practice: close guard drill");
        CHECK(has(a.why, "your last 10 matches (60 of 300)") && has(a.why, "In your 5 best matches: 60 % (90 of 150)") && has(a.why, "50 % of the damage"));
    }
    CHECK(r.waiting.empty());
    CHECK(r.my_best_ok && r.my_best_steps[jga::kDef] > 0 && r.my_best_steps[jga::kAggr] == 0);
    check_wording(r);
    // determinism: the same file (and its saved text) gives the same result
    { jgs::StatsFile g; CHECK(g.parse(f.save())); CHECK(jga::to_text(jga::advise(g, 39, nullptr, {})) == jga::to_text(r)); CHECK(jga::to_text(jga::advise(f, 39, nullptr, {})) == jga::to_text(r)); }
    // another character's lines do not count
    { jgs::StatsFile g = f; for (auto& l : g.lines) l.character = 12; CHECK(jga::advise(g, 39, nullptr, {}).matches == 0); }
    // a rejected id is left out
    { const jga::Result q = jga::advise(f, 39, nullptr, { 10 }); CHECK(!find(q, 10)); }

    // thresholds: 25 % against 20 % (gap 5 points, relative 20 %) does not fire; 4 % against 10 % (6 points, 60 % relative, large samples) does
    {
        jgs::StatsFile g;
        for (int i = 0; i < 20; i++) { Spec s; s.guard[0] = { 60, 300 }; if (i < 5) { s.score = 1.4; s.guard[0] = { 75, 300 }; } g.add(line_of(s, 20261101 + i)); }
        CHECK(!find(jga::advise(g, 39, nullptr, {}), 10));
        jgs::StatsFile h;
        for (int i = 0; i < 20; i++) { Spec s; s.guard[0] = { 12, 300 }; if (i < 5) { s.score = 1.4; s.guard[0] = { 30, 300 }; } h.add(line_of(s, 20261101 + i)); }
        CHECK(find(jga::advise(h, 39, nullptr, {}), 10));
        // a big gap from few events: the intervals overlap / the minimum is not met -> a waiting line instead
        jgs::StatsFile k;
        for (int i = 0; i < 20; i++) { Spec s; s.guard[0] = { 0, 2 }; if (i < 5) { s.score = 1.4; s.guard[0] = { 2, 2 }; } k.add(line_of(s, 20261101 + i)); }
        const jga::Result q = jga::advise(k, 39, nullptr, {});
        CHECK(!find(q, 10));
        const jga::Waiting* w = findw(q, "guard_close");
        CHECK(w && w->have == 10 && w->need == 30 && w->matches_more == 40);   // 2 a match on the best side, a quarter of new matches go there
        if (w) { CHECK(has(w->text, "Not enough data yet: 10 of 30 close-range attacks seen (about 40 more matches)")); }
        check_wording(q);
    }
    // low data: 3 matches
    {
        jgs::StatsFile g; for (int i = 0; i < 3; i++) g.add(line_of(Spec(), 20261101 + i));
        const jga::Result q = jga::advise(g, 39, nullptr, {});
        CHECK(q.top.empty() && !q.my_best_ok && q.waiting.size() == 1 && q.waiting[0].text == "Not enough data yet: 3 of 5 matches" && q.waiting[0].matches_more == 2);
        const jga::Result e = jga::advise(jgs::StatsFile(), 39, nullptr, {});
        CHECK(e.top.empty() && e.waiting.size() == 1 && e.waiting[0].text == "Not enough data yet: 0 of 5 matches");
    }
    // 12 matches: wins against losses (6 each); the wins continued combos more
    {
        jgs::StatsFile g;
        for (int i = 0; i < 12; i++) { Spec s; if (i % 2) { s.result = jgs::kWin; s.score = 1.2; s.cont = { 14, 20 }; } g.add(line_of(s, 20261101 + i)); }
        const jga::Result q = jga::advise(g, 39, nullptr, {});
        CHECK(!std::strcmp(q.side_b, "stronger") && q.m_b == -1);
        const jga::Advice* a = find(q, 31);
        CHECK(a && a->slider == jga::kCmbCont && a->step > 0 && a->drill_goal == jga::kGoalContinue);
        if (a) { CHECK(has(a->headline, "After a hit: you kept attacking 30 % (36 of 120), 70 % in your stronger matches")); CHECK(!std::strcmp(a->ev.side_a, "tougher") && a->ev.matches_a == -1 && a->ev.matches_b == -1);
        if (a) { CHECK(has(a->why, "in your tougher matches (36 of 120). In your stronger matches: 70 % (84 of 120).")); } }
        check_wording(q);
        // 12 matches, all losses: no comparison, a waiting line for it
        jgs::StatsFile h; for (int i = 0; i < 12; i++) h.add(line_of(Spec(), 20261101 + i));
        const jga::Result z = jga::advise(h, 39, nullptr, {});
        CHECK(z.top.empty() && findw(z, "best") && z.my_best_ok);
        { const jga::Waiting* w = findw(z, "best"); CHECK(w && w->text == "Not enough matches yet to compare your good and bad games: about 5 more" && w->matches_more == 5); }
        check_no_record(z); check_wording(z);
        // the scan itself: it catches every form of a record and lets exchange shares through
        CHECK(shows_record("3 wins") && shows_record("You won 4 of 6") && shows_record("Win rate 50 %") && shows_record("2 - 1 then 3-2") == true && shows_record("a 4 match streak"));
        CHECK(shows_record("5 lost, 7 won") && shows_record("Record: 3-1"));
        CHECK(shows_record("you lost 89 % of exchanges at mid range") && !shows_record("Against Goku: hit first in 60 % of mid-range exchanges") && !shows_record("70 % in matches you won") && !shows_record("about 5 more"));
    }
    // punished more lately (Risk Safe rides along only when simple_only is off), punishing openings less, the damage spot
    {
        jgs::StatsFile g;
        for (int i = 0; i < 20; i++) {
            Spec s; s.punished = { 8, 20 }; s.pun_given = { 1, 10 }; s.dmg[1] = 300000; s.runs[1] = 20;
            if (i < 5) { s.score = 1.4; s.punished = { 2, 20 }; s.pun_given = { 6, 10 }; s.dmg[1] = 30000; s.runs[1] = 2; }
            g.add(line_of(s, 20261101 + i));
        }
        const jga::Result q = jga::advise(g, 39, nullptr, {});
        const jga::Advice* p = find(q, 30);
        CHECK(p && p->slider == -1 && p->ghost_word.empty() && p->drill_goal == jga::kGoalLandHit);   // Risk is not a Simple slider
        jga::Options o; o.simple_only = false;
        const jga::Result q2 = jga::advise(g, 39, nullptr, {}, o);
        const jga::Advice* p2 = find(q2, 30);
        CHECK(p2 && p2->slider == jga::kRisk && p2->step < 0 && has(p2->ghost_word, "Risk Safe"));
        CHECK(find(q, 32));
        const jga::Advice* sp = find(q, 100 + 1 * 16 + kNeutral);
        CHECK(sp && sp->drill_band == 1 && sp->drill_doing == kNeutral && has(sp->headline, "Mid range, standing:"));
        CHECK(q.top.size() == 3);
        for (size_t i = 1; i < q.top.size(); i++) CHECK(q.top[i - 1].impact >= q.top[i].impact);
        check_wording(q); check_wording(q2);
        CHECK(q2.my_best_steps[jga::kRisk] < 0);
    }
    // style differences: only the Simple sliders by default (Aggression yes, Range no)
    {
        jgs::StatsFile g;
        for (int i = 0; i < 20; i++) { Spec s; if (i < 5) { s.score = 1.4; s.attack = { 70, 100 }; s.close = 30000; } g.add(line_of(s, 20261101 + i)); }
        const jga::Result q = jga::advise(g, 39, nullptr, {});
        const jga::Advice* a = find(q, 40);
        CHECK(a && a->kind == jga::kGhost && a->act == jga::kActSlider && a->slider == jga::kAggr && a->step == 2 && a->ghost_word == "Ghost: Aggression +2");
        CHECK(!find(q, 41));
        jga::Options o; o.simple_only = false;
        const jga::Result q2 = jga::advise(g, 39, nullptr, {}, o);
        const jga::Advice* c = find(q2, 41);
        CHECK(c && c->slider == jga::kRange && c->step > 0 && has(c->ghost_word, "Rushdown"));
        CHECK(q.my_best_steps[jga::kAggr] == 1 && q.my_best_steps[jga::kRange] > 0);
        check_wording(q2);
    }
    // getting up: hit again more often lately; shown only with simple_only off (review L1-2: no unfinished feature in the first version)
    {
        jgs::StatsFile g;
        for (int i = 0; i < 20; i++) { Spec s; if (i < 5) s.score = 1.4; jgs::MatchLine l = line_of(s, 20261101 + i); l.s.wake = 4; l.s.wake_hit = i < 5 ? 0 : 3; l.s.wake_choice[jgs::kWakeAttack] = 4; g.add(l); }
        CHECK(!find(jga::advise(g, 39, nullptr, {}), 33));
        jga::Options o; o.simple_only = false;
        const jga::Result q = jga::advise(g, 39, nullptr, {}, o);
        const jga::Advice* a = find(q, 33);
        CHECK(a && has(a->why, "you attacked (100 %)"));
        check_wording(q);
    }
    // support calls: counted, never advised in v1 (the button may be remapped)
    {
        jgs::StatsFile g;
        for (int i = 0; i < 20; i++) { Spec s; if (i < 5) s.score = 1.4; jgs::MatchLine l = line_of(s, 20261101 + i); l.s.input_ticks = 30 * 60 * 3; l.s.support = i < 5 ? 12 : 1; g.add(l); }
        CHECK(!find(jga::advise(g, 39, nullptr, {}), 43));
        jga::Options o; o.simple_only = false;
        const jga::Result q = jga::advise(g, 39, nullptr, {}, o);
        CHECK(find(q, 43)); check_wording(q);
    }
    // the matchup: against character 7 (Goku) the exchanges at mid range go worse than against the others
    {
        jgs::StatsFile g;
        for (int i = 0; i < 20; i++) { Spec s; s.opp = i % 2 ? 7 : 4; if (s.opp == 7) { s.runs[1] = 20; s.open[1] = 5; } g.add(line_of(s, 20261101 + i)); }
        const jga::Result q = jga::advise(g, 39, nullptr, {});
        const jga::Advice* a = find(q, 207);
        CHECK(a && a->drill_opponent == 7 && a->drill_band == 1 && a->drill_goal == jga::kGoalWinExchange && has(a->headline, "Against Goku: hit first in ") && has(a->headline, " of mid-range exchanges (10 matches)") && has(a->why, "you got hit first in") && has(a->action_word, "vs Goku"));
        CHECK(q.matchups.size() == 2 && q.matchups[0].opponent == 4 && q.matchups[1].matches == 10);
        check_wording(q);
    }
    // the longest fighter name (28, Gintoki Sakata) with 3-digit numbers still fits 90 characters with both numbers and the sample size
    {
        jgs::StatsFile g;
        for (int i = 0; i < 200; i++) { Spec s; s.opp = i % 2 ? 28 : 4; if (s.opp == 28) { s.runs[0] = 30; s.open[0] = 0; } g.add(line_of(s, 20260101 + i)); }
        const jga::Result q = jga::advise(g, 39, nullptr, {});
        const jga::Advice* a = find(q, 228);
        CHECK(a && a->headline.rfind("vs Gintoki Sakata: hit first in 100 % of close-range exchanges (100 matches), others ", 0) == 0);
        check_wording(q);
    }
    // the trend: close guarding up (a praise line), repeats up (Variety is not Simple: shown only with simple_only off)
    {
        jgs::StatsFile g;
        for (int i = 0; i < 20; i++) { Spec s; if (i >= 10) { s.guard[0] = { 18, 30 }; s.repeat = { 30, 40 }; } g.add(line_of(s, 20261101 + i)); }
        const jga::Result q = jga::advise(g, 39, nullptr, {});
        const jga::Advice* a = find(q, 1300);
        CHECK(a && a->act == jga::kActNone && has(a->headline, "Close range guard: up to 60 % in your last 10 matches (180 of 300), 20 % before"));
        CHECK(!find(q, 45));
        jga::Options o; o.simple_only = false;
        const jga::Advice* v = find(jga::advise(g, 39, nullptr, {}, o), 45);
        CHECK(v && v->slider == jga::kVar && v->step == 1);
        check_wording(q);
    }
    // the ghost against the best matches: one advice per stat (the coach rule wins when both fire)
    {
        const jga::GhostShares gs = jga::ghost_shares(synth);
        uint32_t tot = 0; for (int b = 0; b < 3; b++) { CHECK(gs.guard_band[b].n <= gs.guard_band[b].d && gs.attack_band[b].n <= gs.attack_band[b].d); tot += gs.attack_band[b].d; }
        CHECK(tot > 0);
        jgs::StatsFile g;
        for (int i = 0; i < 20; i++) { Spec s; if (i < 5) { s.score = 1.4; for (auto& c : s.guard) c = { 29, 30 }; } g.add(line_of(s, 20261101 + i)); }
        const jga::Result q = jga::advise(g, 39, &synth, {});
        int guard_close = 0; for (const jga::Advice& a : q.all) if (!std::strcmp(a.ev.stat, "guard_close")) guard_close++;
        CHECK(guard_close == 1);
        check_wording(q);
        std::printf("ghost shares (synth): guard when attacked close %u/%u mid %u/%u far %u/%u\n", gs.guard_band[0].n, gs.guard_band[0].d, gs.guard_band[1].n,
                    gs.guard_band[1].d, gs.guard_band[2].n, gs.guard_band[2].d);
    }
    // presets: Like me = the measured numbers; a preset's steps move them by x1.4 a step
    {
        const jga::Measured m = jga::measure(f, 39);
        CHECK(m.matches == 20 && m.guard.d == 1800);
        const int like[jga::kSliders] = {};
        const int def[jga::kSliders] = { -1, 2, 0, 0, 0, -1, 0 };   // the design's "Defensive" row
        const std::string a = jga::preset_line(m, like), b = jga::preset_line(m, def);
        CHECK(has(a, "guard when attacked 27 %") && !has(a, "->"));
        CHECK(has(b, "guard when attacked 27 % -> about 52 %") && has(b, "attacks 40 % -> about 29 %"));
        CHECK(jga::preset_line(jga::Measured(), def) == "Not enough data yet: like you, as recorded");
    }
    // maths
    { double lo, hi; jga::wilson(41, 340, &lo, &hi); CHECK(lo > 0.09 && lo < 0.10 && hi > 0.15 && hi < 0.16); jga::wilson(0, 0, &lo, &hi); CHECK(lo == 0 && hi == 1); }
    CHECK(jga::steps(0.31, 0.12) == 3 && jga::steps(0.12, 0.31) == -3 && jga::steps(0.2, 0.2) == 0 && jga::steps(0.0, 0.0) == 0 && jga::steps(0.28, 0.2) == 1);
    CHECK(jga::gap_big(0.2, 0.28) && !jga::gap_big(0.2, 0.25) && jga::gap_big(0.04, 0.10) && !jga::gap_big(0.5, 0.55));
}

static int report(int argc, char** argv)
{
    jgs::ClassMap m; jgh::Ghost g; bool have_g = false;
    std::vector<std::string> files;
    for (int i = 2; i < argc; i++) {
        const std::string a = argv[i];
        if (a == "--ghost" && i + 1 < argc) {
            const std::string d = slurp(argv[++i]); std::string why;
            if (jgh::load((const uint8_t*)d.data(), d.size(), &g, &why)) { jgs::add_ghost(g, &m); have_g = true; } else std::printf("ghost refused: %s\n", why.c_str());
        } else if (a == "--movemap" && i + 1 < argc) { std::string why; if (!jgs::add_movemap(slurp(argv[++i]), -1, &m, &why)) std::printf("movemap: %s\n", why.c_str()); }
        else files.push_back(a);
    }
    jgs::StatsFile f;
    for (const std::string& p : files) {
        const std::string d = slurp(p.c_str());
        const size_t sl = p.find_last_of("/\\");
        const std::string base = sl == std::string::npos ? p : p.substr(sl + 1);
        jgs::Recording r; std::string why; jgs::MatchLine l;
        if (!jgs::parse_recording(d.data(), d.size(), &r, &why)) { std::printf("%s: refused (%s)\n", base.c_str(), why.c_str()); continue; }
        if (!jgs::line_from_recording(r, m, &l)) { std::printf("%s: no opponent\n", base.c_str()); continue; }
        std::printf("%s: %zu rows, guard close %u/%u mid %u/%u far %u/%u, punished %u/%u, cont %u/%u, pun_given %u/%u, attack %u/%u, repeat %u/%u, wake %u, "
                    "taken %u dealt %u\n", base.c_str(), r.rows.size(), l.s.guard_band[0].n, l.s.guard_band[0].d, l.s.guard_band[1].n, l.s.guard_band[1].d,
                    l.s.guard_band[2].n, l.s.guard_band[2].d, l.s.punished.n, l.s.punished.d, l.s.cont.n, l.s.cont.d, l.s.pun_given.n, l.s.pun_given.d, l.s.attack.n,
                    l.s.attack.d, l.s.repeat.n, l.s.repeat.d, l.s.wake, l.s.dmg_taken, l.s.dmg_dealt);
        f.add(l);
    }
    std::map<int, int> by; for (const auto& l : f.lines) by[l.character]++;
    int ch = -1, n = 0; for (auto& kv : by) if (kv.second > n) { n = kv.second; ch = kv.first; }
    const jga::Result r = jga::advise(f, ch, have_g ? &g : nullptr, {});
    std::printf("character %d, %d matches\n%s", ch, n, jga::to_text(r).c_str());
    for (const jga::StatRow& s : r.stats) std::printf("  %-12s %-34s all %u/%u (%d matches)\n", s.stat, s.label, s.all.n, s.all.d, s.m_all);
    return 0;
}

// the won-vs-lost mode (under 5 best matches) and the best mode, every stat apart so as many advice lines fire as can: none says won / lost
static void test_no_wl_words(const jgh::Ghost& synth)
{
    CHECK(has_wl_word("70 % in matches you won") && has_wl_word("Lost: 3") && has_wl_word("WINS") && has_wl_word("your 1 win.") && has_wl_word("loss"));
    CHECK(!has_wl_word("your stronger matches") && !has_wl_word("winsome window") && !has_wl_word("lose 38%") && !has_wl_word("glossy"));
    int n = 0, fired = 0;
    for (int total : { 10, 12, 16, 20, 40 }) for (int simple = 0; simple < 2; simple++) {
        jgs::StatsFile g;
        for (int i = 0; i < total; i++) {
            Spec s; s.opp = i % 3 ? 7 : 4;
            const bool won = i % 2 == 1;
            if (won) { s.result = jgs::kWin; s.score = 1.3 + 0.01 * i; s.guard[0] = { 18, 30 }; s.guard[1] = { 20, 30 }; s.cont = { 14, 20 }; s.punished = { 1, 20 };
                       s.pun_given = { 7, 10 }; s.attack = { 70, 100 }; s.close = 30000; s.dmg[1] = 20000; s.runs[1] = 2; }
            else { s.punished = { 9, 20 }; s.pun_given = { 1, 10 }; s.dmg[1] = 300000; s.runs[1] = 20; }
            jgs::MatchLine l = line_of(s, 20261101 + i); l.s.input_ticks = 30 * 60 * 3; l.s.support = won ? 12 : 1;
            l.s.wake = 4; l.s.wake_hit = won ? 0 : 3; l.s.wake_choice[jgs::kWakeAttack] = 4; g.add(l);
        }
        jga::Options o; o.simple_only = simple == 1;
        const jga::Result q = jga::advise(g, 39, &synth, {}, o);
        if (total <= 16) CHECK(!std::strcmp(q.side_b, "stronger"));   // won against lost
        n += check_no_wl_words(q); fired += (int)q.all.size();
        check_wording(q);
    }
    std::printf("no win / loss words: %d visible strings from %d advice lines checked\n", n, fired);
}

int main(int argc, char** argv)
{
    if (argc >= 2 && !std::strcmp(argv[1], "--report")) return report(argc, argv);
    if (argc < 5) { std::printf("usage: ghost_advice_test vectors.csv synth.jghost synth_rec.csv outdir | --report [--ghost G] [--movemap M] REC...\n"); return 2; }
    const std::string gd = slurp(argv[2]);
    jgh::Ghost synth; std::string why;
    CHECK(jgh::load((const uint8_t*)gd.data(), gd.size(), &synth, &why));
    test_vectors(argv[1]);
    test_feeds();
    test_file();
    test_recordings(argv[4], slurp(argv[3]), synth);
    test_advice(synth);
    test_no_wl_words(synth);
    std::printf("%s: %d checks, %d failed\n", fails ? "FAIL" : "PASS", checks, fails);
    return fails ? 1 : 0;
}
