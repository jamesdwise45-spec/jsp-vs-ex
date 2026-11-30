// Host test of the Ghost Workshop's model (installer/port/jsp/jsp_ghost_ui.h, lane 5 of ghost creative control) and its panel words in
// jsp_ghost_gt.h: every key path of the first version (Simple, Suggested, the Why? card, the 4-step guided setup, the after-match Advice
// rows), the 60 % floor, the restart ask in a match, and every string: each row has a label, a value and a help line, all ASCII, help and
// toasts at most 90 letters. A fake Host stands in for the glue (lane 4). No game, no GPU, nothing written.
//   bash installer/tools/ghost_ui_test.sh
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>
#include <vector>
#include "../port/jsp/jsp_ghost_ui.h"

static int checks = 0, fails = 0;
#define CHECK(c) do { checks++; if (!(c)) { fails++; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)
static bool ascii(const std::string& s) { for (unsigned char c : s) if (c < 32 || c > 126) return false; return true; }

// ---- the fake glue ----
struct Fake : jgw::Host {
    jgh::Ghost g; jgp::Profile prof; jga::Result res; bool own = true, match = false, setup = false, rec = false;
    int changed = 0, drills = 0, restarts = 0, fights = 0; jgd::DrillSpec last_drill; std::string last_why; jgs::StatsFile sf; bool have_stats = false;
    const jgd::DrillSpec* last_preview = nullptr; int previews = 0;
    Fake() { g.alias = "Shadow"; g.character = 7; g.costume = 1; g.matches = 31; }
    const jgh::Ghost* ghost() override { return &g; }
    bool own_ghost() override { return own; }
    bool in_match() override { return match; }
    jgp::Profile& profile() override { return prof; }
    void profile_changed() override { changed++; }
    const jga::Result& advice() override { return res; }
    void start_drill(const jgd::DrillSpec& d) override { drills++; last_drill = d; }
    void ask_restart(const char* why) override { restarts++; last_why = why ? why : ""; }
    // Original play: a simple stand-in (4.5 points a step) so the floor paths are exact; the real likeness() runs in the synth-ghost block below
    static double fake_still(const jgp::Profile& p) { double s = 0; for (int i = 0; i < jgh::kSliders; i++) s += std::abs(int(p.step[i])); return std::max(0.0, 1.0 - 0.045 * s); }
    bool real_like = false;
    double still_if(const jgp::Profile& p) override { return real_like ? jgw::Host::still_if(p) : fake_still(p); }
    jgh::Likeness likeness_now() override { jgh::Likeness l; l.still_you = still_if(prof); return l; }
    PreviewOut preview(const jgd::DrillSpec* s) override {
        previews++; last_preview = s;
        PreviewOut o; o.situation = s ? "" : "Mid range, you are attacking.";
        o.plain.ok = o.edited.ok = true; o.plain.n = o.edited.n = 3;
        const int cls[3] = { jgh::kGuard, jgh::kMove, jgh::kLight };
        const double ps[3] = { 0.14, 0.22, 0.18 }, es[3] = { 0.27, 0.18, 0.16 };
        for (int i = 0; i < 3; i++) { o.plain.r[i].action = 10 + i; o.plain.r[i].cls = cls[i]; o.plain.r[i].share = ps[i]; o.plain.r[i].ticks = 24; o.plain.r[i].dir = i == 1 ? 1 : 0;
                                      o.edited.r[i] = o.plain.r[i]; o.edited.r[i].share = es[i]; }
        return o; }
    int rebuild(jgb::Progress**) override { return -1; }
    std::vector<jgp::RecInfo> recordings() override { return {}; }
    int level() override { return 2; }
    const jgs::StatsFile* stats() override { return have_stats ? &sf : nullptr; }
    bool setup_done() override { return setup; }
    void mark_setup_done() override { setup = true; }
    std::string player_tag() override { return "Jim"; }
    bool recording_on() override { return rec; }
    void set_recording(bool on) override { rec = on; }
    void fight_normal() override { fights++; }
};
// rebuild: the glue's Rebuild row side (the recordings on this PC, the builder's Progress, the finished result)
struct FakeRb : Fake {
    int can = 1, starts = 0, code = jgw::kRbStarted; std::vector<jgp::RecInfo> recs; jgb::Progress pr; bool done = false; Rebuilt out; int scans = 0;
    FakeRb() { setup = true; }
    std::vector<jgp::RecInfo> recordings() override { scans++; return recs; }
    int can_rebuild() override { return can; }
    int rebuild(jgb::Progress** p) override { starts++; if (code != jgw::kRbStarted) { *p = nullptr; return code; } *p = &pr; return jgw::kRbStarted; }
    bool rebuild_done(Rebuilt* o) override { if (!done) return false; *o = out; done = false; return true; }
};
static jgp::RecInfo rec(int ch, bool online = false, bool opp = false, const char* tag = "", int secs = 120, int local = 0)
{
    jgp::RecInfo r; r.file = "x.csv"; r.local = local; r.chars[local] = ch; r.ctl[local] = 0; r.chars[local ^ 2] = 3; r.online = online; r.opp_side = opp; r.tag = tag; r.secs = secs;
    return r;
}
static jga::Advice slider_adv(int id, int slider, int step, const char* stat)
{
    jga::Advice a{}; a.id = id; a.kind = jga::kGhost; a.act = jga::kActSlider; a.impact = 1;
    a.ev = jga::Evidence{ stat, 41, 340, 88, 284, 10, 6, "last 10 matches", "your 6 best matches" };
    a.slider = slider; a.step = step;
    a.headline = std::string("Close range: you guarded 12 % of attacks (41 of 340). Your 6 best: 31 %.");
    a.why = "Close range: you guarded 12 % of attacks in your last 10 matches (41 of 340). In your 6 best matches: 31 % (88 of 284). You lose 38 % of your health up close.";
    a.ghost_word = jga::ghost_word(slider, step); a.action_word = a.ghost_word;
    return a;
}
static jga::Advice drill_adv(int id)
{
    jga::Advice a{}; a.id = id; a.kind = jga::kCoach; a.act = jga::kActDrill; a.impact = 2;
    a.ev = jga::Evidence{ "cont", 19, 90, 51, 121, 10, 6, "last 10 matches", "your 6 best matches" };
    a.drill_band = 1; a.drill_doing = jgh::kLight; a.drill_goal = jga::kGoalContinue; a.slider = jgh::kCmbCont; a.step = 2;
    a.headline = "After a hit: you kept attacking 21 % of the time (19 of 90). Your best: 42 %.";
    a.why = "After landing a hit you kept attacking 21 % of the time (19 of 90). In your best matches: 42 % (51 of 121).";
    a.action_word = "Practice: combo follow-up"; a.ghost_word = jga::ghost_word(jgh::kCmbCont, 2);
    return a;
}
// every row's strings in this state
static void strings_ok(const jgw::Model& m, const char* what)
{
    std::set<std::string> labels;
    for (int r = 0; r < m.rows(); r++) {
        const std::string l = m.label(r), v = m.value(r), h = m.help(r);
        const bool good = !l.empty() && l.size() <= 28 && ascii(l) && v.size() <= 28 && ascii(v) && !h.empty() && h.size() <= jgt::kTipMax && ascii(h);
        if (!good) std::printf("  [%s] row %d: \"%s\" = \"%s\" | \"%s\" (%zu)\n", what, r, l.c_str(), v.c_str(), h.c_str(), h.size());
        CHECK(good);
        CHECK(m.cat(r) >= 0 && m.cat(r) < m.cats());
        CHECK(m.kind(r) >= 0 && m.kind(r) <= 3);
        if (m.kind(r) == jgw::kValue || m.kind(r) == jgw::kAction) CHECK(!v.empty());
    }
    for (int c = 0; c < m.cats(); c++) { CHECK(!m.rows_of(c).empty()); CHECK(std::strlen(m.cat_name(c)) > 0); }
    CHECK(m.toast_text().size() <= jgt::kTipMax && ascii(m.toast_text()));
}
static int find_row(const jgw::Model& m, int type, int i = -1)
{
    for (int r = 0; r < m.rows(); r++) if (m.row_type(r) == type && (i < 0 || m.row_slider(r) == i)) return r;
    return -1;
}
static void go_row(jgw::Model& m, int row)   // walk the cursor there with the pad, as the player would
{
    if (m.focus() == 0) m.press(jgw::kCross);
    for (int k = 0; k < 4 && m.sel_cat() != m.cat(row); k++) m.press(jgw::kR1);
    for (int k = 0; k < 40 && m.sel_row() != row; k++) m.press(jgw::kDown);
}

// a house-like ghost (the practice ghost): tables at level 2 only, no live fight to read (the glue answers nothing for "Right now");
// keys: Mid range while you attack (guard / light / move) and Point blank while you move (light / move)
struct HouseFake : Fake {
    bool frozen_live = false;   // the glue reads another ghost live: an answer that never moves with the edits
    PreviewOut preview(const jgd::DrillSpec* s) override {
        previews++; last_preview = s; PreviewOut o;
        if (!s && frozen_live) { o = Fake::preview(s); o.edited = o.plain; return o; }
        o.situation = s ? "" : "Nothing to read yet: the match has not started."; return o; }
    explicit HouseFake(bool tables = true) {
        g.alias = "House"; g.mask = 0x1FF; g.matches = 0;
        const int cls[3] = { jgh::kGuard, jgh::kLight, jgh::kMove };
        for (int c : cls) { jgh::Action a; a.cls = uint8_t(c); a.ticks = 24; g.act.push_back(a); }
        if (!tables) return;
        auto key = [&](uint8_t d, uint8_t sv, uint8_t ov, std::vector<jgh::Choice> ch) {
            uint8_t f[jgh::kFeats]; for (int i = 0; i < jgh::kFeats; i++) f[i] = jgh::kU;
            f[jgh::fD] = d; f[jgh::fS] = sv; f[jgh::fO] = ov;
            jgh::KeyEnt k; k.key = jgh::make_key(2, f); k.first = uint32_t(g.choi.size()); k.n = uint16_t(ch.size()); k.total = 0;
            for (const jgh::Choice& c : ch) { g.choi.push_back(c); k.total = uint16_t(k.total + c.count); }
            g.keys[2].push_back(k); };
        key(2, jgh::kNeutral, jgh::kLight, { { 0, 30 }, { 1, 50 }, { 2, 20 } });
        key(0, jgh::kNeutral, jgh::kMove, { { 1, 12 }, { 2, 8 } });
        std::sort(g.keys[2].begin(), g.keys[2].end(), [](const jgh::KeyEnt& x, const jgh::KeyEnt& y) { return x.key < y.key; });
    }
};
static bool read_file(const char* path, std::vector<uint8_t>* out)
{
    FILE* fp = std::fopen(path, "rb"); if (!fp) return false;
    uint8_t b[65536]; size_t n; while ((n = std::fread(b, 1, sizeof b, fp)) > 0) out->insert(out->end(), b, b + n);
    std::fclose(fp); return true;
}

int main(int argc, char** argv)
{
    using namespace jgw;
    // ---- the setup the first time (own ghost), every step's keys ----
    {
        Fake f; Model m(&f);
        CHECK(!m.is_open() && !m.active() && m.screen() == kScrRows);
        m.open();
        CHECK(m.is_open() && m.active() && m.screen() == kScrSetup && m.setup_step() == 1);
        Model::Setup s = m.setup();
        CHECK(s.title == "Step 1 of 4: Name and icon" && s.body.find("Jim") != std::string::npos && s.body.find("Goku") != std::string::npos);
        CHECK(s.change == "Another name" && s.body2 == "Square: another name for your ghost.");
        m.press(kSquare); CHECK(m.setup().body != s.body && m.setup().body.find("called ") != std::string::npos);   // another name, no other screen
        m.press(kSquare); m.press(kSquare); m.press(kSquare); m.press(kSquare); m.press(kSquare);
        for (int i = 0; i < 12; i++) { CHECK(m.setup().body.size() <= 90); m.press(kSquare); }
        while (m.setup().body.find("called Jim,") == std::string::npos) m.press(kSquare);
        m.press(kCircle); CHECK(m.setup_step() == 0 && m.screen() == kScrRows && !f.setup);   // Later: not done, shown again next time
        m.close(); m.open(); CHECK(m.setup_step() == 1);
        m.press(kCross); CHECK(m.setup_step() == 2 && f.prof.name == "Jim" && f.prof.icon_char == 7 && f.prof.icon_costume == 1 && f.changed == 1);
        s = m.setup(); CHECK(s.take == "Turn on" && s.change == "Not now" && s.body.find("Record my fights") != std::string::npos && s.body2.find("never uploaded") != std::string::npos);
        m.press(kCircle); CHECK(m.setup_step() == 1);                            // back a step
        m.press(kCross); m.press(kSquare); CHECK(m.setup_step() == 3 && !f.rec);    // Not now
        m.press(kCircle); m.press(kCross); CHECK(m.setup_step() == 3 && f.rec);     // Turn on (the card is the consent)
        s = m.setup(); CHECK(s.body.find("Not enough data yet") != std::string::npos && s.take == "Use Like me");   // no My best yet
        m.press(kSquare); s = m.setup(); CHECK(s.take == "Use More aggressive");    // My best is skipped while it is not ready
        m.press(kSquare); m.press(kSquare); m.press(kSquare); CHECK(m.setup().take == "Use Like me");
        m.press(kSquare); m.press(kSquare); CHECK(m.setup().take == "Use Defensive");
        m.press(kCross); CHECK(m.setup_step() == 4 && f.prof.preset == "defensive" && f.prof.step[jgh::kDef] == 2);
        s = m.setup(); CHECK(s.take == "Fight it" && s.change == "Later");
        m.press(kCircle); CHECK(m.setup_step() == 3); m.press(kCross); CHECK(m.setup_step() == 4);
        m.press(kCross); CHECK(f.setup && f.fights == 1 && !m.is_open() && m.toast_text().find("ready") != std::string::npos);
        m.open(); CHECK(m.setup_step() == 0 && m.screen() == kScrRows && m.sel_cat() == kCatSimple && m.focus() == 1);   // done: straight to Simple
        // step 4 "Later" ends in the Workshop
        Fake f2; Model m2(&f2); f2.rec = true; m2.open(); m2.press(kCross); CHECK(m2.setup().take == "Next" && m2.setup().change.empty());
        m2.press(kSquare); CHECK(m2.setup_step() == 2);   // nothing to change when recording is on
        m2.press(kCross); m2.press(kCross); m2.press(kSquare); CHECK(f2.setup && m2.is_open() && m2.setup_step() == 0 && f2.fights == 0);
        // with My best ready, the setup offers it
        Fake f3; f3.res.my_best_ok = true; f3.res.my_best_steps[jgh::kDef] = 2; f3.res.my_best_steps[jgh::kAggr] = -1; f3.rec = true;
        Model m3(&f3); m3.open(); m3.press(kCross); m3.press(kCross);
        CHECK(m3.setup().take == "Use My best" && m3.setup().body.find("best matches") != std::string::npos);
        m3.press(kCross); CHECK(f3.prof.preset == "my_best" && f3.prof.step[jgh::kDef] == 2 && f3.prof.step[jgh::kAggr] == -1 && f3.prof.best_ok);
        // another player's ghost: no setup, a practice note
        Fake f4; f4.own = false; Model m4(&f4); m4.open(); CHECK(m4.setup_step() == 0 && find_row(m4, R_PRACTICE) >= 0);
        strings_ok(m4, "practice");
    }
    // ---- the Simple page: presets, sliders, the floor, the meter ----
    {
        Fake f; f.setup = true; Model m(&f); m.open();
        CHECK(m.cats() == 2 && std::string(m.cat_name(0)) == "Simple" && std::string(m.cat_name(1)) == "Suggested");
        strings_ok(m, "simple, no data");
        const int pr = find_row(m, R_PRESET); CHECK(pr == m.sel_row() && m.value(pr) == "Like me");
        m.press(kRight); CHECK(m.value(pr) == "My best: not yet" && m.visual(pr).dim && f.prof.preset == "like_me" && f.changed == 0);
        CHECK(m.help(pr).find("Not enough data yet") != std::string::npos || m.help(pr).find("not enough data") != std::string::npos);
        m.press(kRight); CHECK(m.value(pr) == "More aggressive" && f.prof.step[jgh::kAggr] == 2 && f.changed == 1 && m.toast_text().find("More aggressive") == 0);
        CHECK(m.toast_text().find("Original play") != std::string::npos);
        m.press(kRight); CHECK(m.value(pr) == "Defensive"); m.press(kRight); CHECK(m.value(pr) == "Combo heavy" && f.prof.step[jgh::kCmbLen] == 3);
        m.press(kRight); CHECK(m.value(pr) == "Like me" && f.prof.step[jgh::kCmbCont] == 0);
        m.press(kLeft); CHECK(m.value(pr) == "Combo heavy");
        for (int i = 0; i < jgt::kSimplePresets; i++) { m.press(kRight); CHECK(m.help(pr).size() <= 90 && !m.help(pr).empty()); }
        while (m.value(pr) != "Like me") m.press(kRight);
        const int ag = find_row(m, R_SLIDER, jgh::kAggr), df = find_row(m, R_SLIDER, jgh::kDef), cb = find_row(m, R_SLIDER, jgh::kCmbCont);
        CHECK(ag >= 0 && df >= 0 && cb >= 0 && m.label(ag) == "Aggression" && m.label(df) == "Defence" && m.label(cb) == "Combos");
        go_row(m, ag); CHECK(m.sel_row() == ag);
        m.press(kRight); CHECK(f.prof.step[jgh::kAggr] == 1 && f.prof.preset == "custom" && m.value(pr) == "Custom" && m.value(ag) == "+1");
        m.press(kLeft); CHECK(f.prof.step[jgh::kAggr] == 0 && f.prof.preset == "like_me" && m.value(pr) == "Like me");   // the preset's name comes back
        for (int i = 0; i < 5; i++) m.press(kRight);
        CHECK(f.prof.step[jgh::kAggr] == 3 && m.visual(ag).floor_hi && !m.visual(ag).floor_lo);   // the end
        go_row(m, cb); m.press(kRight); m.press(kRight); CHECK(f.prof.step[jgh::kCmbCont] == 2 && f.prof.step[jgh::kCmbLen] == 2);   // Combos moves both
        go_row(m, df); m.press(kRight); CHECK(f.prof.step[jgh::kDef] == 1);   // 3 + 2 + 2 + 1 = 8 steps: Original play 64 %
        CHECK(m.visual(df).floor_hi);                                          // the next step would go under 60 %: the arrow is dimmed
        const int before = f.changed;
        m.press(kRight); CHECK(f.prof.step[jgh::kDef] == 1 && f.changed == before && m.help(df).find("under 60%") != std::string::npos);
        CHECK(m.still_you() >= kFloor);
        const int st = find_row(m, R_STILL); CHECK(m.visual(st).meter > 0.6 && m.visual(st).meter < 0.7 && m.value(st) == "64%  min 60%" && m.kind(st) == kInfo);
        m.press(kLeft); CHECK(f.prof.step[jgh::kDef] == 0 && m.help(df).find("under 60%") == std::string::npos);
        strings_ok(m, "simple, edited");
        // the preview situations
        const int pv = find_row(m, R_PREVIEW); go_row(m, pv);
        CHECK(m.value(pv) == "Right now"); Model::Bars b = m.bars(); CHECK(b.ok && b.n == 3 && f.last_preview == nullptr && b.situation.find("Mid range") == 0);
        CHECK(jgw::bar_words(b, 0) == "Guard 0.8s 14% to 27%" && jgw::bar_words(b, 1) == "Dash in 0.8s 22% to 18%");
        m.press(kRight); CHECK(m.value(pv) == "Close range" && m.bars().ok && f.last_preview && f.last_preview->band == 1);
        m.press(kRight); m.bars(); CHECK(f.last_preview && f.last_preview->band == 2 && f.last_preview->your_state == jgh::kLight);
        m.press(kRight); m.bars(); CHECK(f.last_preview && f.last_preview->band == 3);
        m.press(kRight); CHECK(m.value(pv) == "Right now"); m.press(kLeft); CHECK(m.value(pv) == "Far range");
        // no suggestions: Use suggested says so, Reset goes to Like me
        const int us = find_row(m, R_USE); CHECK(m.kind(us) == kInfo && m.value(us) == "None yet");
        go_row(m, us); m.press(kCross); CHECK(m.toast_text().find("No suggestions yet") == 0);
        const int rs = find_row(m, R_RESET); go_row(m, rs);
        m.press(kCross); CHECK(m.reset_asked() && m.value(rs) == "Cross: yes" && m.help(rs).find("Any other button") != std::string::npos);
        m.press(kCircle); CHECK(!m.reset_asked() && m.focus() == 1);   // Circle: no (still on the rows)
        f.prof = jgp::Profile(); go_row(m, ag); m.press(kRight); CHECK(f.prof.step[jgh::kAggr] == 1);
        m.press(kSelect); CHECK(m.reset_asked()); m.press(kRight); CHECK(!m.reset_asked() && f.prof.step[jgh::kAggr] == 1);   // any other button: no, and it does nothing
        m.press(kSelect); m.press(kCross); CHECK(!m.reset_asked() && f.prof.step[jgh::kAggr] == 0 && f.prof.preset == "like_me");
        // Coming next
        const int nx = find_row(m, R_NEXT); go_row(m, nx); m.press(kCross);
        CHECK(m.screen() == kScrWhy && m.card().kind == 1 && m.card().lines.size() == 7 && m.card().title == "Coming next");
        for (const std::string& l : m.card().lines) CHECK(ascii(l) && l.size() <= 64);
        m.press(kCross); CHECK(m.screen() == kScrRows && m.is_open());
        m.press(kTriangle); CHECK(m.screen() == kScrWhy); m.press(kCircle); CHECK(m.screen() == kScrRows);
        // navigation: L1 / R1 switch the page, Circle to the list, Circle again closes, Start closes
        m.press(kR1); CHECK(m.sel_cat() == kCatSuggested && m.cat(m.sel_row()) == kCatSuggested);
        m.press(kL1); CHECK(m.sel_cat() == kCatSimple);
        m.press(kCircle); CHECK(m.focus() == 0 && m.is_open());
        m.press(kDown); CHECK(m.sel_cat() == kCatSuggested); m.press(kUp); CHECK(m.sel_cat() == kCatSimple);
        m.press(kCross); CHECK(m.focus() == 1);
        m.press(kCircle); m.press(kCircle); CHECK(!m.is_open() && f.restarts == 0);
        m.open(); m.press(kStart); CHECK(!m.is_open());
        // Up / Down wrap inside the page
        m.open(); const std::vector<int> sr = m.rows_of(kCatSimple); m.press(kUp); CHECK(m.sel_row() == sr.back()); m.press(kDown); CHECK(m.sel_row() == sr.front());
    }
    // ---- suggestions: the slider hint, Square, Triangle and the Why? card, Use / Reset, a drill ----
    {
        Fake f; f.setup = true;
        f.res.top = { slider_adv(1, jgh::kDef, 2, "guard_close"), drill_adv(2) };
        jga::Waiting w{ "wake", 4, 30, 3, "Not enough data yet for wake-ups: 4 of 30 seen (about 3 more matches)." };
        f.res.waiting = { w };
        Model m(&f); m.open();
        strings_ok(m, "suggested");
        const int df = find_row(m, R_SLIDER, jgh::kDef), cb = find_row(m, R_SLIDER, jgh::kCmbCont), ag = find_row(m, R_SLIDER, jgh::kAggr);
        CHECK(m.value(df) == "0  (Suggested +2)" && m.visual(df).suggested && m.visual(df).suggested_step == 2 && !m.visual(ag).suggested);
        CHECK(m.help(df).find("Triangle: Why?") != std::string::npos && m.help(ag).find("Why") == std::string::npos);
        CHECK(m.visual(cb).suggested && m.visual(cb).suggested_step == 2);   // the drill's ghost part (Combos +2)
        go_row(m, df); m.press(kRight); m.press(kRight); CHECK(m.value(df) == "+2  Suggested" && m.toast_text().find("the suggested step") != std::string::npos);
        m.press(kLeft); m.press(kLeft); m.press(kSquare); CHECK(f.prof.step[jgh::kDef] == 2);   // Square: the suggested step
        m.press(kLeft); m.press(kLeft);
        go_row(m, ag); m.press(kTriangle); CHECK(m.screen() == kScrRows && m.toast_text() == "No suggestion for Aggression yet");
        go_row(m, df); m.press(kTriangle);
        CHECK(m.screen() == kScrWhy && m.card().kind == 0 && m.card().big_a == "12%" && m.card().big_b == "31%" && m.card().size_a == "41 of 340" && m.card().size_b == "88 of 284");
        CHECK(m.card().label_a == "last 10 matches" && m.card().label_b == "your 6 best matches" && m.card().bars && m.card().act1 == "Ghost: Defence +2" && m.card().act2.empty());
        CHECK(!m.card().lines.empty() && m.card().from.find("10 ghost matches") != std::string::npos);
        for (const std::string& l : m.card().lines) CHECK(ascii(l) && l.size() <= 120);
        m.press(kCross); CHECK(m.screen() == kScrRows && f.prof.step[jgh::kDef] == 2 && m.toast_text().find("Ghost: Defence +2") == 0);
        // the Suggested page
        m.press(kR1); CHECK(m.sel_cat() == kCatSuggested);
        const std::vector<int> sv = m.rows_of(kCatSuggested); CHECK(sv.size() == 4);   // two suggestions, one waiting line, Use suggested
        CHECK(m.row_type(sv[0]) == R_ADVICE && m.label(sv[0]) == "Close range" && m.value(sv[0]) == "Ghost: Defence +2" && m.kind(sv[0]) == kAction);
        CHECK(m.row_type(sv[1]) == R_ADVICE && m.label(sv[1]) == "After a hit" && m.value(sv[1]) == "Practice: combo follow-up");
        CHECK(m.row_type(sv[2]) == R_WAIT && m.value(sv[2]) == "4 of 30" && m.kind(sv[2]) == kInfo && m.visual(sv[2]).dim && m.help(sv[2]).find("Not enough data yet") == 0);
        CHECK(m.row_type(sv[3]) == R_SUGG_USE && m.value(sv[3]) == "Apply 2");
        go_row(m, sv[1]); m.press(kTriangle);
        CHECK(m.card().act1 == "Practice: combo follow-up" && m.card().act2 == "Ghost: Combos +2" && m.card().big_a == "21%" && m.card().big_b == "42%");
        m.press(kSquare); CHECK(m.screen() == kScrRows && f.prof.step[jgh::kCmbCont] == 2 && f.prof.step[jgh::kCmbLen] == 2 && f.drills == 0);   // Square: the ghost part
        m.press(kSquare); CHECK(f.drills == 0);
        go_row(m, sv[3]); f.prof = jgp::Profile(); m.press(kCross);
        CHECK(f.prof.step[jgh::kDef] == 2 && f.prof.step[jgh::kCmbCont] == 2 && m.toast_text().find("Suggested: ") == 0 && m.toast_text().find("Original play") != std::string::npos);
        // Reset to suggested from an edited state
        m.press(kL1); go_row(m, find_row(m, R_SLIDER, jgh::kAggr)); m.press(kLeft); m.press(kLeft);
        m.press(kSelect); m.press(kCross); CHECK(f.prof.step[jgh::kAggr] == 0 && f.prof.step[jgh::kDef] == 2 && f.prof.step[jgh::kCmbLen] == 2);
        // Square anywhere on the Simple page: Use suggested (the Style row too)
        f.prof = jgp::Profile(); go_row(m, find_row(m, R_PRESET)); m.press(kSquare); CHECK(f.prof.step[jgh::kDef] == 2);
        // a drill: Cross starts it with the advice's spot and goal; the Workshop closes
        m.press(kR1); go_row(m, m.rows_of(kCatSuggested)[1]); m.press(kCross);
        CHECK(f.drills == 1 && f.last_drill.band == 2 && f.last_drill.your_state == jgh::kLight && f.last_drill.goal == jga::kGoalContinue && f.last_drill.character == 7 && !m.is_open());
        strings_ok(m, "suggested, closed");
    }
    // ---- the after-match panel's Advice rows (jgt words) and their keys (advice_key) ----
    {
        Fake f; f.setup = true; f.res.top = { slider_adv(1, jgh::kDef, 3, "guard_close"), drill_adv(2) };
        Model m(&f);
        m.advice_key(0, kTriangle); CHECK(m.active() && !m.is_open() && m.screen() == kScrWhy && m.card().act1 == "Ghost: Defence +3");
        m.press(kCircle); CHECK(!m.active());
        m.advice_key(1, kTriangle); m.press(kCross); CHECK(f.drills == 1 && !m.active());   // the card's Cross: the drill, one press
        m.advice_key(0, kCross); CHECK(f.prof.step[jgh::kDef] == 3 && m.toast_text().find("Ghost: Defence +3") == 0);
        m.advice_key(1, kSquare); CHECK(f.prof.step[jgh::kCmbCont] == 2 && f.drills == 1);
        m.advice_key(1, kCross); CHECK(f.drills == 2);
        m.advice_key(5, kCross); CHECK(f.drills == 2);   // no such row
        jgt::Panel p; p.advice = f.res.top; p.like.still_you = 0.86; p.preset = "defensive";
        CHECK(jgt::adv_label(p, 0) == "Close range" && jgt::adv_value(p, 0) == "Ghost: Defence +3" && jgt::adv_kind(p, 0) == jgt::kAction);
        CHECK(jgt::adv_value(p, 1) == "Practice: combo follow-up" && jgt::adv_help(p, 1) == p.advice[1].headline);
        CHECK(jgt::adv_kind(p, 2) == jgt::kInfo && jgt::adv_value(p, 2) == "-");
        CHECK(jgt::row_keys(p, jgt::G_ADV1) == (jgt::kKeyTriangle | jgt::kKeySquare) && jgt::row_keys(p, jgt::G_ADV3) == 0 && jgt::row_keys(p, jgt::G_STYLE) == jgt::kKeySquare);
        CHECK(jgt::style_value(p) == "Defensive" && jgt::style_help(p) == "Defensive. Original play 86%. Left / Right: preset. Square: use suggested.");
        jgt::Panel e; e.waiting = { jga::Waiting{ "cont", 9, 15, 2, "Not enough data yet for combos: 9 of 15 hits seen. About 2 more matches." } };
        CHECK(jgt::adv_value(e, 0) == "9 of 15 seen" && jgt::adv_help(e, 0).find("Not enough data yet") == 0 && jgt::adv_kind(e, 0) == jgt::kInfo);
        jgt::Panel z; CHECK(jgt::adv_value(z, 0) == "Not enough data yet" && jgt::adv_help(z, 0).size() <= 90 && jgt::style_value(z) == "Like me");
        for (int id = jgt::G_STYLE; id <= jgt::G_ADV3; id++) { CHECK(std::strlen(jgt::row_label(id)) > 0 && std::string(jgt::row_label(id)) != "Ghost" && std::strlen(jgt::row_help(id)) <= 90 && ascii(jgt::row_help(id))); }
        CHECK(jgt::myghost_help(p).size() <= 90 && jgt::myghost_help(z) == jgt::row_help(jgt::G_MYGHOST));
        // the rows: Style and My Ghost under Level; Advice rows in the after-match panel; the four-argument rows unchanged
        for (bool mt : { false, true }) for (bool dr : { false, true }) for (bool rp : { false, true }) for (int n = 0; n <= 4; n++) {
            const std::vector<int> v = jgt::rows_cc(mt, dr, rp, false, n), old = jgt::rows_for(mt, dr, rp, false);
            size_t lv = 99, sy = 99, mg = 99; int adv = 0, at_drill = -1, first_adv = -1;
            for (size_t i = 0; i < v.size(); i++) { if (v[i] == jgt::G_LEVEL) lv = i; if (v[i] == jgt::G_STYLE) sy = i; if (v[i] == jgt::G_MYGHOST) mg = i;
                                                     if (v[i] >= jgt::G_ADV1 && v[i] <= jgt::G_ADV3) { adv++; if (first_adv < 0) first_adv = int(i); } if (v[i] == jgt::G_DRILL) at_drill = int(i); }
            CHECK(sy == lv + 1 && mg == lv + 2);
            CHECK(adv == (rp && !dr ? std::max(1, std::min(3, n)) : 0));
            if (adv) CHECK(mt ? first_adv + adv == at_drill : first_adv == at_drill + 1);
            CHECK(v.size() == old.size() + 2 + size_t(adv) && v.size() <= 32);
            for (int id : v) CHECK(jgt::cat_of(id, mt) < jgt::cats_for(mt));
        }
    }
    // ---- in a ghost match: the changes ask once, when the Workshop closes ----
    {
        Fake f; f.setup = true; f.match = true; Model m(&f); m.open();
        m.press(kRight); m.press(kRight); CHECK(f.restarts == 0 && m.restart_due());
        m.press(kCircle); m.press(kCircle); CHECK(!m.is_open() && f.restarts == 1 && f.last_why == "Restart the match with these changes?");
        m.open(); m.press(kCircle); m.press(kCircle); CHECK(f.restarts == 1);   // nothing changed: no ask
    }
    // ---- My best ready: the preset applies the player's own steps; the help lines use the player's numbers ----
    {
        Fake f; f.setup = true; f.res.my_best_ok = true; f.res.my_best_steps[jgh::kAggr] = 1; f.res.my_best_steps[jgh::kDef] = 2; f.res.my_best_steps[jgh::kVar] = 3;
        Model m(&f); m.open();
        m.press(kRight); CHECK(f.prof.preset == "my_best" && f.prof.step[jgh::kDef] == 2 && f.prof.step[jgh::kVar] == 0 && !m.visual(m.sel_row()).dim);
        CHECK(m.help(m.sel_row()).find("My best:") == 0 && m.help(m.sel_row()).find("Original play") != std::string::npos);
        f.have_stats = true;
        for (int i = 0; i < 5; i++) { m.press(kRight); const std::string h = m.help(m.sel_row()); CHECK(!h.empty() && h.size() <= 90 && ascii(h)); }
        strings_ok(m, "my best");
        // a preset that would go under the floor is refused
        f.res.my_best_steps[jgh::kAggr] = 3; f.res.my_best_steps[jgh::kDef] = 3; f.res.my_best_steps[jgh::kCmbCont] = 3; f.res.my_best_steps[jgh::kRisk] = 3;
        while (m.value(m.sel_row()) != "Like me") m.press(kRight);
        m.press(kRight); CHECK(f.prof.preset == "like_me" && m.toast_text().find("That would take Original play under 60%.") != std::string::npos);
    }
    // ---- strings at their longest: long advice words are cut to the limits ----
    {
        Fake f; f.setup = true;
        jga::Advice a = drill_adv(3); a.headline = std::string(140, 'x'); a.action_word = std::string(60, 'y');
        a.why = std::string(300, 'z'); f.res.top = { a };
        f.res.waiting = { jga::Waiting{ "a_very_long_stat_name_for_testing", 1, 30, 9, std::string(200, 'w') } };
        Model m(&f); m.open(); strings_ok(m, "long");
        m.press(kR1); m.press(kTriangle); CHECK(m.screen() == kScrWhy); for (const std::string& l : m.card().lines) CHECK(l.size() <= 120);
        CHECK(m.card().act1.size() <= 34);
        CHECK(jgt::tip(std::string(100, 'a')).size() == 90 && jgt::tip("ok") == "ok" && jgt::tip("x\ty") == "x y");
    }
    // ---- no win / loss count anywhere (the owner 2026-11-30): lane 1's won-vs-lost sides read as play, never as a record ----
    {
        Fake f; f.setup = true;
        jga::Advice a = slider_adv(1, jgh::kDef, 2, "guard_close");
        a.ev.side_a = "your 5 losses"; a.ev.side_b = "your 4 wins"; a.ev.matches_a = -1; a.ev.matches_b = -1;
        a.headline = "Close range: in your 4 wins you guarded 31 %, in your 5 losses 12 %.";
        a.why = "In your 4 wins you guarded 31 % of close attacks (88 of 284). In your 5 losses: 12 % (41 of 340).";
        f.res.top = { a };
        Model m(&f); m.open();
        auto clean = [](const std::string& s) { return s.find(" wins") == std::string::npos && s.find(" losses") == std::string::npos && s.find("record") == std::string::npos; };
        for (int r = 0; r < m.rows(); r++) { CHECK(clean(m.label(r)) && clean(m.value(r)) && clean(m.help(r))); }
        m.press(kR1); m.press(kTriangle);
        CHECK(m.screen() == kScrWhy && m.card().label_a == "your tougher matches" && m.card().label_b == "your stronger matches" && m.card().from.empty());
        for (const std::string& l : m.card().lines) CHECK(clean(l));
        CHECK(m.card().big_a == "12%" && m.card().size_b == "88 of 284");   // the play numbers stay
        m.press(kSquare); CHECK(clean(m.toast_text()));
    }
    // ---- the builder's synthetic ghost (ghost_build.py synth): the real Original play and the shared-weight preview (lane 2) ----
    if (argc > 1) {
        std::vector<uint8_t> bytes; std::string why; Fake f; f.setup = true; f.real_like = true;
        CHECK(read_file(argv[1], &bytes) && jgh::load(bytes.data(), bytes.size(), &f.g, &why));
        Model m(&f); m.open();
        CHECK(m.still_you() > 0.999 && m.value(find_row(m, R_STILL)) == "100%  min 60%");   // Like me: all of it is you
        m.press(kRight); m.press(kRight);                                             // More aggressive
        const double agg = f.still_if(f.prof);
        CHECK(f.prof.preset == "more_aggressive" && agg <= 1.0 && agg >= kFloor);
        std::printf("  synth ghost: More aggressive keeps Original play %s\n", jgt::pct_word(agg).c_str());
        // the preview from lane 2's weights: no tune = the table's own most-used reply first; Defence +3 never lowers a guard share while
        // the player attacks
        const int lv0 = jgh::finest_level(f.g); int keys = 0, same = 0, guard_up = 0, guard_keys = 0;
        jgp::Profile def; def.step[jgh::kDef] = 3; def.preset = "custom";
        const jgh::Tune tt = jgp::compile(def, 2);
        for (const jgh::KeyEnt& k0 : f.g.keys[lv0]) {
            uint8_t ft[jgh::kFeats]; for (int i = 0; i < jgh::kFeats; i++) ft[i] = (uint8_t)((k0.key >> (4 * i)) & 0xF);
            const jgt::Think p = tuned_think(f.g, nullptr, nullptr, ft, 2), e = tuned_think(f.g, nullptr, &tt, ft, 2);
            if (!p.ok) continue;
            keys++;
            double sp = 0; for (int i = 0; i < p.n; i++) sp += p.r[i].share;
            CHECK(sp <= 1.0001 && p.r[0].share + 1e-12 >= p.r[p.n - 1].share);
            uint32_t top = 0; for (unsigned j = 0; j < k0.n; j++) top = std::max<uint32_t>(top, f.g.choi[k0.first + j].count);
            int pl = -1; uint64_t pk = 0; const jgh::KeyEnt* pe = jgt::ladder(f.g, ft, &pl, &pk);
            if (pe == &k0) { uint32_t c0 = 0; for (unsigned j = 0; j < k0.n; j++) if (f.g.choi[k0.first + j].action == p.r[0].action) c0 = f.g.choi[k0.first + j].count; if (c0 == top) same++; }
            else same++;   /* answered from a coarser step of the ladder: compared by ghost_gt_test's what-would */
            double gp = 0, ge = 0; bool gone = true;
            for (int i = 0; i < p.n; i++) if (p.r[i].cls == jgh::kGuard) gp = std::max(gp, p.r[i].share);
            for (int i = 0; i < e.n; i++) if (e.r[i].cls == jgh::kGuard) { ge = std::max(ge, e.r[i].share); gone = false; }
            if (gp > 0 && jgt::attacking(ft[jgh::fO]) && !gone) { guard_keys++; if (ge + 1e-9 >= gp) guard_up++; }
        }
        CHECK(keys > 0 && same == keys && guard_up == guard_keys);
        std::printf("  synth ghost: %d situations; most-used reply first in all; Defence +3 guard share up or equal in %d of %d attacked spots\n", keys, guard_up, guard_keys);
    }
    // in-game words never advertise what is not built (13.S): "next version" only on the Coming next row and card
    {
        Fake f; f.res.my_best_ok = false; Model m(&f); m.open();
        auto later = [](std::string s) { for (char& c : s) c = char(std::tolower((unsigned char)c)); return s.find("next version") != std::string::npos || s.find("coming later") != std::string::npos || s.find("next build") != std::string::npos; };
        for (int st = 1; st <= 4 && m.setup_step(); st++) { const Model::Setup s = m.setup(); CHECK(!later(s.body) && !later(s.body2) && !later(s.title)); m.press(kCross); if (st == 4) break; }
        Fake g; g.setup = true; Model n(&g); n.open();
        for (int r = 0; r < n.rows(); r++) if (n.row_type(r) != R_NEXT) CHECK(!later(n.label(r)) && !later(n.value(r)) && !later(n.help(r)));
    }
    // the meter is "Original play" (owner 2026-11-30): no visible word says "Still you" (setup, rows, help, toasts, cards, panel help),
    // and every toast that reports the meter shows it whole
    {
        auto old = [](const std::string& t) { return t.find("Still you") == std::string::npos && t.find("still you") == std::string::npos && t.find("stop playing like you") == std::string::npos; };
        auto whole = [](const std::string& t) { const size_t at = t.find("Original play "); return at == std::string::npos || t.find('%', at) != std::string::npos || t.find("under 60%") != std::string::npos; };
        Fake f; f.res.my_best_ok = false; Model m(&f); m.open();
        for (int st = 1; st <= 4 && m.setup_step(); st++) {
            const Model::Setup s = m.setup(); CHECK(old(s.title) && old(s.body) && old(s.body2) && old(s.take) && old(s.change) && old(s.back));
            m.press(kCross); CHECK(old(m.toast_text()) && whole(m.toast_text()));
        }
        Fake g; g.setup = true; Model w(&g); w.open(); Model& mm = w;
        int seen = 0, toasts = 0;
        for (int c = 0; c < mm.cats(); c++) {
            for (int r = 0; r < mm.rows(); r++) {
                CHECK(old(mm.label(r)) && old(mm.value(r)) && old(mm.help(r)) && mm.help(r).size() <= size_t(jgt::kTipMax));
                if (mm.row_type(r) == R_STILL) { CHECK(mm.label(r) == "Original play" && mm.value(r).find("min 60%") != std::string::npos); seen++; }
                for (Key k : {kRight, kRight, kRight, kRight, kLeft, kSquare, kCross}) {
                    if (mm.screen() != kScrRows) mm.press(kCircle); if (!mm.is_open()) mm.open();
                    go_row(mm, r); const auto before = mm.toast_serial(); mm.press(k);
                    if (mm.toast_serial() != before) { toasts++; CHECK(old(mm.toast_text()) && whole(mm.toast_text()) && mm.toast_text().size() <= size_t(jgt::kTipMax)); }
                    CHECK(old(mm.help(mm.sel_row())));
                    if (mm.screen() == kScrWhy) { const Model::Card& cd = mm.card(); CHECK(old(cd.title) && old(cd.from) && old(cd.label_a) && old(cd.label_b) && old(cd.act1) && old(cd.act2)); for (const std::string& l : cd.lines) CHECK(old(l)); mm.press(kCircle); }
                }
            }
            mm.press(kR1);
        }
        CHECK(seen == mm.cats() && toasts > 0);   // the rows list spans both categories: the meter row once per pass
        jgt::Panel p; p.preset = "defensive"; p.like.still_you = 0.86; CHECK(old(jgt::style_help(p)) && jgt::style_help(p).find("Original play 86%") != std::string::npos);
        std::printf("  Original play: no \"Still you\" in %d categories' rows, help, cards or %d toasts\n", m.cats(), toasts);
    }
    // the guide strip lists only the buttons that work on each dialog (setup, Coming next, Why?); the rows keep the Workshop's list
    {
        auto words = [](const std::vector<Model::GuideKey>& g) { std::string s; for (const Model::GuideKey& k : g) s += std::to_string(k.glyph) + ":" + k.word + " "; return s; };
        auto dialog_ok = [](const std::vector<Model::GuideKey>& g) { for (const Model::GuideKey& k : g) if (k.glyph != 0 && k.glyph != 1 && k.glyph != 4) return false; return !g.empty(); };
        Fake f; f.res.my_best_ok = false; Model m(&f); m.open();
        int steps = 0;
        for (int st = 1; st <= 4 && m.setup_step(); st++) {
            const Model::Setup s = m.setup(); const std::vector<Model::GuideKey> g = m.guide();
            CHECK(dialog_ok(g) && g.size() == size_t(1 + !s.change.empty() + !s.back.empty()) && g[0].glyph == 0 && g[0].word == s.take);
            if (!s.change.empty()) CHECK(g[1].glyph == 4 && g[1].word == s.change);
            steps++; m.press(kCross);
        }
        CHECK(steps >= 1);
        Fake g; g.setup = true; Model n(&g); n.open();
        go_row(n, find_row(n, R_NEXT)); const std::string rows_keys = words(n.guide()); CHECK(rows_keys.find("Page") != std::string::npos);
        n.press(kCross); CHECK(n.screen() == kScrWhy && n.card().kind == 1);
        const std::string next_keys = words(n.guide()); CHECK(next_keys == "0:OK 1:Back ");
        CHECK(int(n.card().lines.size()) == kNextCount);
        for (const std::string& l : n.card().lines) { const size_t c = l.find(": "); CHECK(c != std::string::npos && c > 0 && c < 24 && l.size() <= 64); }
        CHECK(n.card().lines[4] == "Training data: pick your matches, rebuild in game");   // no rebuild row in this build
        CHECK(std::string(next_card_line(4, true)) == "Training data: pick exactly which matches it learns from");
        n.press(kCircle); CHECK(n.screen() == kScrRows && words(n.guide()) == rows_keys);
        Fake h; h.setup = true; h.res.top = { slider_adv(1, jgh::kDef, 2, "guard_close") }; Model w(&h); w.open();
        w.press(kR1); w.press(kTriangle);
        if (w.screen() == kScrWhy) { const std::vector<Model::GuideKey> k = w.guide(); CHECK(dialog_ok(k) && k.back().glyph == 1 && k.back().word == "Close" && k.front().glyph == 0); }
        else CHECK(!"the Why? card did not open");
        std::printf("  guide strip: setup %d steps, Coming next \"%s\", Why? card: dialog keys only\n", steps, next_keys.c_str());
    }
    // rebuild: Rebuild my ghost (the owner 2026-11-30). Only the player's own side of their recordings counts (online _net ones too, never
    // the _opp side, another player's tag, another fighter or a quit); the row only for the player's own ghost where the glue allows it;
    // confirm, progress (screen 3, Circle cancels), the result card in plain words, never a win / loss word
    {
        auto clean = [](const std::string& s) {
            std::string l = s; for (char& c : l) c = char(std::tolower((unsigned char)c));
            return ascii(s) && l.find(" win") == std::string::npos && l.find("won") == std::string::npos && l.find("loss") == std::string::npos && l.find("lost") == std::string::npos;
        };
        auto card_ok = [&](const Model& m) { const Model::Card& c = m.card(); bool ok = !c.title.empty() && clean(c.title) && !c.lines.empty();
                                             for (const std::string& l : c.lines) ok = ok && clean(l) && l.size() <= 120; return ok; };
        // who counts
        const std::string tag = "Jim";
        CHECK(own_rec(rec(7), 7, tag) && own_rec(rec(7, true), 7, tag) && own_rec(rec(7, false, false, "Jim"), 7, tag) && own_rec(rec(7, false, false, "", 0), 7, tag));
        CHECK(!own_rec(rec(7, true, true), 7, tag) && !own_rec(rec(7, false, true), 7, tag));             // the online peer's side (_opp): never
        CHECK(!own_rec(rec(7, false, false, "Ann"), 7, tag) && !own_rec(rec(8), 7, tag) && !own_rec(rec(7, false, false, "", 30), 7, tag));
        CHECK(own_rec(rec(7, false, false, "", 120, 2), 7, tag) && !own_rec(rec(3, false, false, "", 120, 2), 7, tag) && !own_rec(rec(7), -1, tag));
        { jgp::RecInfo bad = rec(7); bad.local = 5; CHECK(!own_rec(bad, 7, tag)); jgp::RecInfo cpu = rec(7); cpu.ctl[0] = 1; CHECK(!own_rec(cpu, 7, tag)); }
        // the row only for the player's own ghost, and only where the glue allows it
        { FakeRb f; f.can = 0; Model m(&f); m.open(); CHECK(find_row(m, R_REBUILD) < 0 && f.scans == 0); }
        { FakeRb f; f.own = false; Model m(&f); m.open(); CHECK(find_row(m, R_REBUILD) < 0 && find_row(m, R_PRACTICE) >= 0); }
        { Fake f; f.setup = true; Model m(&f); m.open(); CHECK(find_row(m, R_REBUILD) < 0); }   // a Host without the rebuild (the default)
        // too few: plain words with how many more
        {
            FakeRb f; f.recs = { rec(7), rec(7, true), rec(7, false, false, "Jim"), rec(7, true, true), rec(7, false, true), rec(7, false, false, "Ann"), rec(8), rec(7, false, false, "", 20) };
            Model m(&f); m.open();
            const int r = find_row(m, R_REBUILD);
            CHECK(r >= 0 && m.cat(r) == kCatSimple && m.label(r) == "Rebuild my ghost" && m.kind(r) == kInfo && m.value(r) == "Needs 2 more" && m.visual(r).dim);
            const char* fn = jnames::fighter_name(7); const std::string fs = fn ? fn : "";
            CHECK(m.help(r) == jgt::rebuild_need_words(3, fs, false) && m.help(r).find("3 so far") != std::string::npos);
            strings_ok(m, "rebuild too few");
            go_row(m, r); CHECK(m.sel_row() == r);
            m.press(kCross);
            CHECK(f.starts == 0 && m.screen() == kScrRows && m.toast_text().find("Play 2 more") != std::string::npos);
            CHECK(!(m.row_keys(r) & jgt::kKeySquare));
            f.rec = true; m.open(); CHECK(m.help(find_row(m, R_REBUILD)).find("Record my fights") == std::string::npos);
        }
        // locked in a ghost match
        { FakeRb f; f.can = 2; for (int i = 0; i < 9; i++) f.recs.push_back(rec(7)); Model m(&f); m.open(); const int r = find_row(m, R_REBUILD);
          CHECK(r >= 0 && m.kind(r) == kLocked && m.value(r) == "After this match" && m.help(r).find("between matches") != std::string::npos);
          go_row(m, r); m.press(kCross); CHECK(f.starts == 0 && m.screen() == kScrRows && m.card().kind != 2); strings_ok(m, "rebuild locked"); }
        // enough: confirm, No, confirm, Yes, progress, cancel
        {
            FakeRb f; for (int i = 0; i < 6; i++) f.recs.push_back(rec(7, i < 2)); f.recs.push_back(rec(7, true, true)); f.g.matches = 4;
            Model m(&f); m.open();
            const int r = find_row(m, R_REBUILD);
            CHECK(m.kind(r) == kAction && m.value(r) == "6 matches" && m.help(r) == "Learns again from your 6 matches (2 online). Your old ghost and your edits are kept.");
            strings_ok(m, "rebuild ready");
            go_row(m, r); m.press(kCross);
            CHECK(m.screen() == kScrWhy && m.card().kind == 2 && m.rebuild_ui() == Model::kRbConfirm && card_ok(m) && m.card().act1 == "Rebuild" && f.starts == 0);
            CHECK(m.card().lines[0].find("6 matches") != std::string::npos && m.card().lines[0].find("2 of them online") != std::string::npos);
            m.press(kCircle); CHECK(m.screen() == kScrRows && m.rebuild_ui() == Model::kRbNone && f.starts == 0 && m.is_open());
            m.press(kCross); m.press(kSquare); CHECK(m.screen() == kScrRows && f.starts == 0);   // any other button is a no
            m.press(kCross); CHECK(m.screen() == kScrWhy); m.press(kCross);
            CHECK(f.starts == 1 && m.screen() == kScrProgress && m.rebuilding() && m.card().kind == 3 && card_ok(m));
            CHECK(m.card().lines[0] == "Reading your matches" && m.rebuild_fill() == 0);
            const int g0 = m.gen();
            f.pr.total = 6; f.pr.done = 3; m.poll();
            CHECK(m.gen() != g0 && m.card().lines[0] == "Reading 3 of 6 matches" && std::fabs(m.rebuild_fill() - 0.3) < 1e-9 && std::fabs(m.card().pa - 0.3) < 1e-9);
            const int g1 = m.gen(); m.poll(); CHECK(m.gen() == g1);   // nothing moved: no repaint
            f.pr.step = 1; m.poll(); CHECK(m.card().lines[0] == "Counting what you do in each spot" && m.rebuild_fill() >= 0.6);
            f.pr.step = 2; m.poll(); CHECK(m.card().lines[0] == "Checking the new ghost plays like you");
            for (Key k : { kCross, kSquare, kTriangle, kStart, kUp, kDown, kL1, kR1, kLeft, kRight, kSelect }) m.press(k);
            m.close(); CHECK(m.screen() == kScrProgress && m.is_open() && !f.pr.cancel.load());   // nothing but Circle leaves it
            m.press(kCircle); CHECK(f.pr.cancel.load() && m.card().lines[0] == "Stopping..." && m.screen() == kScrProgress);
            f.out = Host::Rebuilt(); f.out.cancelled = true; f.done = true; m.poll();
            CHECK(m.screen() == kScrWhy && m.card().kind == 4 && m.card().title == "Rebuild stopped" && card_ok(m) && !m.rebuilding());
            m.press(kCross); CHECK(m.screen() == kScrRows && m.rebuild_ui() == Model::kRbNone && m.is_open());
        }
        // a finished rebuild: the result card in plain words
        {
            FakeRb f; for (int i = 0; i < 31; i++) f.recs.push_back(rec(7, i < 12)); f.g.matches = 25;
            Model m(&f); m.open(); go_row(m, find_row(m, R_REBUILD)); m.press(kCross); m.press(kCross);
            CHECK(m.rebuilding());
            f.pr.step = 3; f.pr.done = 31; f.pr.total = 31;
            f.out = Host::Rebuilt(); f.out.ok = true; f.out.matches = 31; f.out.online = 12; f.out.before = 25; f.out.changed = 0.12; f.out.coverage = 0.93; f.out.cpu_fill = 0.04;
            f.done = true; m.press(kTriangle);   // the press polls first: the result shows, the press itself does nothing more
            const Model::Card& c = m.card();
            CHECK(m.screen() == kScrWhy && c.kind == 4 && c.title == "Your ghost is rebuilt" && card_ok(m) && c.act1 == "OK");
            CHECK(c.lines.size() == 5 && c.lines[0] == "Learned from 31 of your matches, 12 of them online." && c.lines[1].rfind("It changed a little: 12%", 0) == 0);
            CHECK(c.lines[2] == "6 more matches than the last build." && c.lines[3] == "It answers 93% of situations itself. The CPU fills in 4%.");
            CHECK(m.toast_text().rfind("Your ghost is rebuilt from 31 matches. Original play ", 0) == 0 && m.toast_text().find("Still you") == std::string::npos
                  && m.toast_text().find('%') != std::string::npos);   // the meter word is Original play (owner 2026-11-30)
            m.close(); CHECK(!m.is_open());
            m.open(); CHECK(m.screen() == kScrWhy && m.card().kind == 4 && m.setup_step() == 0);   // not seen yet: shown again on open
            m.press(kCircle); CHECK(m.screen() == kScrRows);
            m.open(); CHECK(m.screen() == kScrRows);
        }
        // the builder failed / the glue refused
        {
            FakeRb f; for (int i = 0; i < 5; i++) f.recs.push_back(rec(7));
            Model m(&f); m.open(); go_row(m, find_row(m, R_REBUILD)); m.press(kCross); m.press(kCross);
            f.out = Host::Rebuilt(); f.out.why = "no recordings of this character"; f.done = true; m.poll();
            CHECK(m.card().title == "Not rebuilt" && m.card().lines[0] == "Not rebuilt: no recordings of this character." && card_ok(m));
            m.press(kCross);
            for (int code : { (int)kRbBusy, (int)kRbNotNow, (int)kRbTooFew, (int)kRbNoGhost, (int)kRbFailed }) {
                f.code = code; const int n = m.toast_serial();
                m.press(kCross); CHECK(m.screen() == kScrWhy); m.press(kCross);
                CHECK(m.screen() == kScrRows && !m.rebuilding() && m.toast_serial() != n && clean(m.toast_text()) && m.toast_text().size() <= jgt::kTipMax);
            }
        }
        // how much a ghost changed (by move family per situation, weighted by the new ghost's use)
        {
            jgh::Ghost a; a.act.resize(2); a.act[0].cls = jgh::kGuard; a.act[0].steps = 1; a.act[0].s[0] = jgh::Step{ 0, 0, 0, 8 };
            a.act[1].cls = jgh::kLight; a.act[1].steps = 1; a.act[1].s[0] = jgh::Step{ 0x8000, 0, 0, 4 };
            a.keys[2] = { jgh::KeyEnt{ 100, 0, 2, 10 } }; a.choi = { { 0, 5 }, { 1, 5 } };
            CHECK(jgh::family_id(a.act[0]) != jgh::family_id(a.act[1]));
            jgh::Ghost b = a; b.choi = { { 0, 9 }, { 1, 1 } };
            jgh::Ghost c = a; c.keys[2] = { jgh::KeyEnt{ 100, 0, 2, 10 }, jgh::KeyEnt{ 200, 2, 1, 10 } }; c.choi = { { 0, 5 }, { 1, 5 }, { 1, 10 } };
            jgh::Ghost e;
            jgh::Ghost r = a; std::swap(r.act[0], r.act[1]); r.choi = { { 1, 5 }, { 0, 5 } };   // re-indexed actions, the same play
            CHECK(std::fabs(ghost_change(a, a)) < 1e-12 && std::fabs(ghost_change(a, b) - 0.4) < 1e-9 && std::fabs(ghost_change(a, c) - 0.5) < 1e-9);
            CHECK(ghost_change(e, a) < 0 && ghost_change(a, e) < 0 && std::fabs(ghost_change(a, r)) < 1e-12);
            if (argc > 1) { std::vector<uint8_t> d; jgh::Ghost s; std::string why;
                            if (read_file(argv[1], &d) && jgh::load(d.data(), d.size(), &s, &why)) { CHECK(std::fabs(ghost_change(s, s)) < 1e-12);
                                std::printf("  rebuild: the synth ghost against itself changed %.0f%%\n", 100 * ghost_change(s, s)); } }
        }
        std::printf("  rebuild: own-side rules, row, confirm, progress, cancel, result and refusals checked\n");
    }
    // the Preview on the practice (house) ghost with no live situation (in-game walkthrough, test17): the showcase spots from its own tables
    // fill the bars, a slider moves them, and "No preview yet" stays only for a ghost with no usable tables
    {
        HouseFake f; f.setup = true; f.own = false; Model m(&f); m.open();
        const std::vector<Model::Spot> sc = m.showcase();
        CHECK(sc.size() == 2 && sc[0].total == 100 && sc[0].f[jgh::fD] == 2 && sc[0].f[jgh::fO] == jgh::kLight);
        const Model::Bars b0 = m.bars();
        CHECK(b0.ok && b0.n == 3 && b0.situation.find("Nothing to read") == std::string::npos && b0.situation.find("you are attacking") != std::string::npos);
        double g0 = -1; for (int i = 0; i < b0.n; i++) if (b0.words[i].find("Guard") == 0) g0 = b0.edited[i];
        CHECK(g0 > 0);
        go_row(m, find_row(m, R_SLIDER, jgh::kDef)); m.press(kRight); m.press(kRight);   // Defence +2
        CHECK(f.prof.step[jgh::kDef] == 2);
        const Model::Bars b1 = m.bars(); double g1 = -1, p1 = -1;
        for (int i = 0; i < b1.n; i++) if (b1.words[i].find("Guard") == 0) { g1 = b1.edited[i]; p1 = b1.plain[i]; }
        CHECK(b1.ok && g1 > g0 + 0.01 && std::fabs(p1 - g0) < 1e-9);                   // the edited bar grows, the plain one stays
        go_row(m, find_row(m, R_PREVIEW)); m.press(kRight);                               // another spot: still bars (the glue's or the showcase)
        CHECK(m.bars().ok);
        std::printf("  house ghost, no live spot: \"%s\" guard %s to %s with Defence +2\n", b1.situation.c_str(), jgt::pct_word(g0).c_str(), jgt::pct_word(g1).c_str());
        HouseFake z; z.frozen_live = true; z.setup = true; z.prof.step[jgh::kDef] = 2; Model mz(&z); mz.open();
        const Model::Bars bz = mz.bars(); bool moved = false; for (int i = 0; i < bz.n; i++) moved |= std::fabs(bz.edited[i] - bz.plain[i]) > 0.005;
        CHECK(bz.ok && moved);                                                             // another ghost read live: the showcase answers instead
        HouseFake e(false); e.setup = true; Model me(&e); me.open();
        CHECK(me.showcase().empty() && !me.bars().ok);                                    // no tables: "No preview yet" is the truth
    }
    std::printf("ghost_ui_test: %d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
