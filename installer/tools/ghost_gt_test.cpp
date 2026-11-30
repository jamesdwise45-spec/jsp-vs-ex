// Host test of installer/port/jsp/jsp_ghost_gt.h (Ghost Training GT0, the pure part): the offline gate refuses every online state, a
// ghost match forces the standard match rules (the owner 2026-11-29: no Lab rules) and puts the Training settings back as they were, the
// flow (Start Ghost Match / level restart / Back to Training through the game's Restart and its Yes / No), the menu rows (no ghost
// installed, no "L0..L3" words, "Record my fights" off by default with its consent step), the ghost list, and "What would they do here?"
// against the policy's own key. Uses the builder's synthetic ghost (ghost_build.py synth). No game, no GPU.
//   ghost_gt_test <synth.jghost>
#include <cstring>
#include "../port/jsp/jsp_ghost_gt.h"
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
static int fails = 0, checks = 0;
#define CHECK(c) do { checks++; if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
using namespace jgt;

static std::vector<uint8_t> slurp(const char* p)
{
    std::ifstream f(p, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}
static bool ascii(const std::string& s) { for (char c : s) if ((unsigned char)c < 0x20 || (unsigned char)c > 0x7E) return false; return true; }

int main(int argc, char** argv)
{
    if (argc < 2) { std::printf("usage: ghost_gt_test synth.jghost\n"); return 2; }
    // ---- the offline gate: any online state refuses
    {
        Gate g; CHECK(offline(g)); CHECK(std::string(refusal(g)).empty());
        Gate a = g; a.session = true; CHECK(!offline(a)); CHECK(!std::string(refusal(a)).empty());
        Gate b = g; b.lobby = true; CHECK(!offline(b));
        Gate c = g; c.online_mode = true; CHECK(!offline(c));
        Gate d = g; d.native_online = true; CHECK(!offline(d));
        for (int m = 1; m < 16; m++) { Gate x; x.session = m & 1; x.lobby = m & 2; x.online_mode = m & 4; x.native_online = m & 8; CHECK(!offline(x)); }
    }
    // ---- a ghost match forces the standard match rules; practice keeps Training's
    {
        const MatchRules gm = rules_for(true), tr = rules_for(false);
        CHECK(!gm.no_ko && !gm.refill && !gm.time_unlimited && !gm.resets && !gm.readout && gm.time_s == 300);
        CHECK(tr.no_ko && tr.refill && tr.time_unlimited && tr.resets && tr.time_s == 0);
        TrainState mine; mine.stamina = 1; mine.freecam = 1; mine.nocool = 1; mine.burst = 1; mine.stars = 0; mine.behavior = 2;
        for (int lv = 1; lv <= 4; lv++) {
            Rules r;
            const TrainState s = r.enter(mine, lv);
            CHECK(r.active());
            CHECK(s.stamina == 0 && s.freecam == 0 && s.nocool == 0 && s.burst == 0);   // nothing infinite, no free camera
            CHECK(s.stars >= 1 && s.stars == fallback_stars(lv));                      // never the training dummy
            CHECK(r.enter(s, lv == 4 ? 1 : lv + 1).stamina == 0 && r.saved() == mine);   // a second enter keeps the player's own settings
            CHECK(r.leave() == mine && !r.active());                                     // put back exactly as they were
        }
        CHECK(fallback_stars(1) < fallback_stars(4) && fallback_stars(1) >= 1 && fallback_stars(4) <= 5);
    }
    // ---- the flow
    {
        Flow f;
        CHECK(!f.armed() && !f.live() && f.level() == kDefaultLevel && f.next_time() == 0);   // Normal by default, practice timer
        CHECK(f.restart_at() == 0 && f.back() == 0);           // no match: nothing to restart
        f.set_next(3);
        CHECK(f.start() == kGameRestart && f.next_time() == 300);
        CHECK(f.start() == 0);                                 // one request at a time
        f.revert();                                            // the game's No
        CHECK(!f.armed() && !f.live() && f.pending() == kReqNone && f.next_time() == 0);
        CHECK(f.start() == kGameRestart); f.commit();          // the game's Yes
        CHECK(f.armed() && f.live() && f.level() == 3 && f.next_time() == 300);
        f.set_next(1);                                         // a level change in a match waits for the restart
        CHECK(f.level() == 3 && f.next_level() == 1);
        CHECK(f.restart_at() == kGameRestart); f.revert();     // No: the old level stays
        CHECK(f.level() == 3 && f.next_level() == 3);
        f.set_next(4); CHECK(f.restart_at() == kGameRestart); f.commit();
        CHECK(f.level() == 4 && f.live());
        f.fight_open(); CHECK(f.live());                       // Fight again: still a ghost match
        CHECK(f.back() == kGameRestart && f.next_time() == 0); f.commit();
        CHECK(!f.live() && !f.armed() && f.next_time() == 0);
        f.fight_open(); CHECK(!f.live());
        f.cs_arm(true); CHECK(f.armed() && !f.live() && f.next_time() == 300);   // COM row: Stage Select keeps 300 s
        f.fight_open(); CHECK(f.live());
        f.off(); CHECK(!f.armed() && !f.live() && f.next_time() == 0);
    }
    // ---- the menu rows
    {
        for (int m = 0; m < 2; m++) {
            const std::vector<int> rows = rows_for(m != 0);
            CHECK(!rows.empty());
            bool rec = false, start = false, back = false, think = false;
            for (int id : rows) {
                const std::string l = row_label(id), h = row_help(id);
                CHECK(ascii(l) && ascii(h) && !l.empty() && l.size() <= 24);
                CHECK(l.find("L0") == std::string::npos && h.find("L0") == std::string::npos && h.find("Lab") == std::string::npos);
                CHECK(cat_of(id, m != 0) < cats_for(m != 0));
                rec |= id == G_RECORD; start |= id == G_START; back |= id == G_BACK; think |= id == G_THINK1;
            }
            CHECK(rec);
            CHECK(m ? (back && think && !start) : (start && !back && !think));   // practice: Start; a match: Back and the panel
        }
        for (int c = 0; c < 3; c++) CHECK(ascii(cat_name(c)));
        for (int l = 1; l <= 4; l++) { CHECK(ascii(level_name(l)) && ascii(level_help(l))); CHECK(level_step(l, 1) != l && level_step(level_step(l, 1), -1) == l); }
        CHECK(std::string(level_name(2)) == "Normal");
        CHECK(std::string(sure_word(0, false)) == "High" && std::string(sure_word(3, false)) == "Guess" && std::string(sure_word(2, true)) == "Guess");
    }
    // ---- Record my fights: off by default, the consent text first, a second press agrees
    {
        Consent c;
        CHECK(!c.on() && std::string(c.value()) == "Off");
        CHECK(!c.press(1) && c.state() == Consent::kAsked && std::string(c.help()).find("Support bundles include") != std::string::npos);
        CHECK(std::string(c.help()).find("Never online") != std::string::npos && ascii(c.help()));
        CHECK(!c.press(-1) && !c.on());                         // Left: no
        c.press(2); c.forget_ask(); CHECK(!c.on());             // the menu closed: not agreed
        c.press(1); CHECK(c.press(1) && c.on());               // agreed
        CHECK(c.press(-1) && !c.on());                          // one press turns it off
        Consent on(true); CHECK(on.on());
    }
    // ---- the ghost list and "What would they do here?"
    {
        const std::vector<uint8_t> d = slurp(argv[1]);
        CHECK(d.size() > 1000);
        Entry e; std::string why;
        CHECK(entry_of("x.jghost", d.data(), d.size(), 39, &e, &why) && e.character == 39 && e.alias == "synth test" && e.house);
        CHECK(!entry_of("x.jghost", d.data(), d.size(), 17, &e, &why) && !why.empty());   // another fighter's ghost is not listed
        std::vector<uint8_t> bad = d; bad[12] ^= 1;                                         // another game build
        CHECK(!entry_of("y.jghost", bad.data(), bad.size(), 39, &e, &why) && why.rfind("built for gameplay", 0) == 0);
        CHECK(is_ghost_name("a.jghost") && is_ghost_name("A.JGHOST") && !is_ghost_name("a.jghost.txt") && !is_ghost_name(".jghost"));
        std::vector<Entry> v(3); v[0].alias = "b"; v[0].house = true; v[1].alias = "z"; v[2].alias = "a";
        sort_entries(&v); CHECK(v[0].alias == "a" && v[1].alias == "z" && v[2].house);   // player ghosts first

        jgh::Ghost g; CHECK(jgh::load(d.data(), d.size(), &g, &why));
        // the pause panel's key = the policy's key: run the policy at level 4 with delay 0 (opp_then = opp) and compare at each decision
        for (auto& l : g.lev) { l.delay_mode = 2; l.delay_add = 0; l.mistakes = 0; }
        jgh::Policy pol; pol.reset(&g, nullptr, 4, 12345);
        int compared = 0, same = 0, found = 0;
        for (int t = 0; t < 4000; t++) {
            jgh::Obs me, op;
            me.ok = op.ok = true; me.hp_max = op.hp_max = 10000; me.hp = 10000 - (t % 50) * 100; op.hp = 10000 - (t % 70) * 90;
            me.x = 0; me.z = 0; me.yaw = float((t * 7) % 360);
            op.x = float((t % 40) * 0.6); op.z = float(((t / 40) % 10) - 5); op.y = 0;
            me.act = g.move.empty() ? 0 : (int32_t)g.move[(size_t)(t / 13) % g.move.size()].first;
            op.act = g.move.empty() ? 0 : (int32_t)g.move[(size_t)(t / 7) % g.move.size()].first;
            const int prev = pol.prev_cls();
            jgh::Trace tr{}; bool dec = false;
            pol.tick(me, op, 5000, &tr, &dec);
            if (!dec) continue;
            const Think th = what_would(g, nullptr, me, op, 5000, prev < 0 ? jgh::kU : prev);
            compared++;
            if (tr.src <= jgh::kSrcL3) {   // the policy found a key: the panel finds the same key at the same ladder step
                if (th.ok && th.key == tr.key && th.level == tr.level) same++;
            } else if (!th.ok) same++;     // neither found one
            if (th.ok) {
                found++;
                double sum = 0; for (int i = 0; i < th.n; i++) { sum += th.r[i].share; CHECK(th.r[i].share > 0 && th.r[i].share <= 1); if (i) CHECK(th.r[i].count <= th.r[i - 1].count); }
                CHECK(th.n >= 1 && th.n <= 3 && sum <= 1.0000001);
                CHECK(ascii(reply_value(th, 0)) && ascii(confidence_value(th)) && ascii(situation_words(th)));
            }
        }
        std::printf("what-would: %d decisions compared, %d same key, %d with an answer\n", compared, same, found);
        CHECK(compared > 50 && same == compared && found > 0);
        // no situation yet / no answer
        Think none; CHECK(reply_value(none, 0) == "The CPU fills in" && confidence_value(none) == "No answer");
        pol.set_level(1); CHECK(pol.level() == 1); pol.set_level(9); CHECK(pol.level() == 4);
    }
    // ---- the summary and the win count
    {
        jgh::Stats s; s.decisions = 100; s.src[jgh::kSrcL0] = 50; s.src[jgh::kSrcL2] = 20; s.src[jgh::kSrcHouse] = 10; s.src[jgh::kSrcCpu] = 15; s.src[jgh::kSrcMistake] = 5; s.punished = 3;
        CHECK(summary_played(s) == "75%" && summary_house(s) == "10%" && summary_cpu(s) == "15%" && summary_punished(s) == "3 times");
        CHECK(summary_line(s, 2).find("Normal") != std::string::npos);
        jgh::Stats z; CHECK(summary_played(z) == "-");
        jgh::Obs a, b; a.ok = b.ok = true; a.hp = 0; b.hp = 500; CHECK(winner_of(a, b) == 1); CHECK(winner_of(b, a) == 2); a.hp = 10; CHECK(winner_of(a, b) == 0);
    }
    // ---- GT1: your record against each ghost (ghost_progress.txt) and the two-press delete
    {
        Progress p;
        p.add("synth test", 39, 2, 1); p.add("synth test", 39, 2, 1); p.add("synth test", 39, 2, 2); p.add("synth test", 39, 2, 1);
        p.add("synth test", 39, 3, 2); p.add("synth test", 39, 2, 0);   // 0 (no KO seen) is not counted
        const Progress::Row* r = p.find("synth test", 39, 2);
        CHECK(r && r->wins == 3 && r->losses == 1 && r->streak == 1 && r->best == 2);
        CHECK(p.find("synth test", 39, 3) && p.find("synth test", 39, 3)->losses == 1 && !p.find("synth test", 17, 2));
        const std::string t = p.text();
        Progress q = Progress::parse(t + "garbage line\r\nbad\t1\t9\t0\t0\t0\t0\r\n# a comment\r\n");
        CHECK(q.rows.size() == 2 && q.find("synth test", 39, 2) && q.find("synth test", 39, 2)->best == 2);
        CHECK(q.other.size() >= 2 && q.text().find("garbage line") != std::string::npos);   // unknown lines are kept
        CHECK(Progress::parse(q.text()).rows.size() == 2);
        CHECK(vs_value(nullptr) == "No matches yet" && vs_value(r).find("3 - 1") == 0);
        Progress big; for (int i = 0; i < 600; i++) big.add("a" + std::to_string(i), 1, 1, 1);
        CHECK(big.rows.size() == kMaxProgress);
        Confirm c;
        CHECK(!c.press(2) && c.asked() && c.press(2) && !c.asked());   // Cross, Cross: do it
        CHECK(!c.press(2) && !c.press(1) && !c.asked());               // anything else: the ask is gone
        c.press(2); c.forget(); CHECK(!c.asked());
        CHECK(delete_value(0, false) == "None on this PC" && delete_value(1, false) == "1 recording" && delete_value(14, true) == "Delete 14? Cross");
    }
    // ---- GT1: style tags, the explainer, the first-time flow's box nudge, the "Fight <alias>" label
    {
        const std::vector<uint8_t> d = slurp(argv[1]);
        jgh::Ghost g; std::string why; CHECK(jgh::load(d.data(), d.size(), &g, &why));
        const std::vector<std::string> t = style_tags(g);
        CHECK(!t.empty() && t.size() <= 2);
        if (g.matches < kLearnMatches) CHECK(t.size() == 1 && t[0].rfind("Learning (", 0) == 0);
        jgh::Ghost g2 = g; g2.matches = 50;
        const std::vector<std::string> t2 = style_tags(g2);
        static const char* known[] = { "Rushdown", "Zoner", "Defensive", "Aerial", "Combo", "Wild", "All-round" };
        CHECK(!t2.empty() && t2.size() <= 2);
        for (const std::string& x : t2) { bool k = false; for (const char* n : known) k |= x == n; CHECK(k); }
        CHECK(style_counts(g2).total > 0 && style_counts(g2).keys > 0);
        CHECK(style_tags(g2) == t2);                                         // the same tables, the same tags
        Entry e; CHECK(entry_of("x.jghost", d.data(), d.size(), 39, &e, &why) && e.tags == t);   // the list carries them
        CHECK(tags_text({}).empty() && tags_text({ "A", "B" }) == "A, B");
        Progress p; CHECK(!explainer_seen(p));
        mark_explainer_seen(&p); mark_explainer_seen(&p); CHECK(explainer_seen(p) && p.other.size() == 1);
        CHECK(explainer_seen(Progress::parse(p.text())));                   // kept in ghost_progress.txt
        for (const char* l : kExplain) CHECK(ascii(l) && std::strlen(l) < 90);
        {   // the box nudge: nothing before the box or before 250 ms; Up until the cursor moves; then never again
            BoxNudge n;
            CHECK(!n.poll(0, false, 0) && !n.poll(10, true, 1) && !n.poll(100, true, 1));
            CHECK(n.poll(300, true, 1) == 0x0010 && n.poll(316, true, 1) == 0x0010);
            CHECK(!n.poll(333, true, 0) && n.done && !n.poll(400, true, 0) && !n.poll(500, true, 1));
            BoxNudge m; m.poll(0, true, 1); CHECK(m.poll(1400, true, 1) == 0x0010 && !m.poll(1600, true, 1) && m.done);   // gives up
            m.reset(); CHECK(!m.done && !m.seen);
        }
        CHECK(fight_label("synth test", 2) == std::string("Fight synth test (") + level_name(2) + ")");
        CHECK(fight_label("a very long alias name", 1).find("a very long ") != std::string::npos && fight_label("a very long alias name", 1).find("alias") == std::string::npos);
        CHECK(record_name_help("").find("JSP_GHOST_NAME_P1") != std::string::npos && record_name_help("ace").find("saved as ace.") != std::string::npos);
        CHECK(ascii(record_name_help("")) && record_name_help(std::string(80, 'x')).size() < 90);
        Panel pn; CHECK(!pn.match && pn.level == kDefaultLevel && !pn.have_vs);
        std::printf("style tags of the synth ghost: %s (as if from 50 matches: %s)\n", tags_text(t).c_str(), tags_text(t2).c_str());
    }
    std::printf("ghost_gt_test: %d checks, %d failures\n", checks, fails);
    return fails ? 1 : 0;
}
