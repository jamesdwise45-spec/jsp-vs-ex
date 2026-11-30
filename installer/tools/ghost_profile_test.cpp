// Host test of ghost creative control's profile half (installer/port/jsp/jsp_ghost_profile.h, lane 3): the .jgtune round trip with unknown
// lines kept, bad values dropped with a log line, the presets, compile() to jgh::Tune per slider and level, and profile_id on real builder
// files (format 1: the body SHA; format 2: the idnt ghost id). Run by ghost_profile_test.sh.
//   ghost_profile_test <synth.jghost> <format2.jghost> <format2 ghost id hex>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
#include "../port/jsp/jsp_ghost_profile.h"

static int g_ok = 0, g_fail = 0;
static void check(bool c, const std::string& what)
{
    std::printf("%s %s\n", c ? "ok  " : "FAIL", what.c_str());
    (c ? g_ok : g_fail)++;
}
static bool near(double a, double b) { return std::fabs(a - b) < 1e-4; }
static std::vector<uint8_t> slurp(const char* p)
{
    std::ifstream f(p, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

int main(int argc, char** argv)
{
    using namespace jgh;
    // ---- round trip ----
    jgp::Profile p;
    p.preset = "custom";
    const int8_t st[kSliders] = { 2, -1, 3, -3, 1, -2, -1 };
    for (int i = 0; i < kSliders; i++) p.step[i] = st[i];
    for (int i = 0; i < kSliders; i++) p.best[i] = (int8_t)(i % 3 - 1);
    p.best_ok = true;
    { FamilyRule a; a.family = 0x0badf00d; a.use = kUseNever; p.fam.push_back(a); }
    { FamilyRule b; b.family = 0x12345678; b.use = kUseFav2; b.opener = 150; b.punish = 200; p.fam.push_back(b); }
    { FamilyRule c; c.family = 0xfedcba98; c.opener = 200; p.fam.push_back(c); }
    p.lvl_preset[0] = "like_me"; p.lvl_preset[2] = "combo_heavy";
    p.lvl[1].react = 4; p.lvl[1].punish = 35; p.lvl[3].temp_x100 = 120; p.lvl[3].punish = 0;
    p.name = "Ann_the-2nd"; p.icon_char = 39; p.icon_costume = 2;
    p.rejected = { 3, 17, 4001 };
    p.other = { "# a comment the player wrote", "future.key=some value", "not a key line" };
    const std::string t1 = jgp::save(p);
    jgp::Profile q;
    std::vector<std::string> log;
    check(jgp::parse(t1, &q, &log) && log.empty(), "save -> parse: no log lines");
    const std::string t2 = jgp::save(q);
    check(t1 == t2, "save(parse(save(p))) == save(p)");
    bool same = q.preset == p.preset && q.name == p.name && q.icon_char == 39 && q.icon_costume == 2 && q.rejected == p.rejected && q.other == p.other && q.best_ok;
    for (int i = 0; i < kSliders; i++) same &= q.step[i] == p.step[i] && q.best[i] == p.best[i];
    check(same, "every field survives the round trip, unknown lines in order");
    check(q.fam.size() == 3 && q.fam[0].family == 0x0badf00d && q.fam[0].use == kUseNever && q.fam[1].use == kUseFav2 && q.fam[1].opener == 150 &&
          q.fam[1].punish == 200 && q.fam[2].use == kUseNormal && q.fam[2].opener == 200, "move family rules: use, opener, punish; sorted by family");
    check(q.lvl_preset[0] == "like_me" && q.lvl_preset[1].empty() && q.lvl_preset[2] == "combo_heavy" && q.lvl[1].react == 4 && q.lvl[1].punish == 35 &&
          q.lvl[3].temp_x100 == 120 && q.lvl[3].punish == 0 && jgp::level_default(q.lvl[0]), "level presets and overrides");
    check(t1.rfind("# jgtune 1\r\n", 0) == 0 && t1.find("\r\n") != std::string::npos && t1.find("\n\n") == std::string::npos, "first line # jgtune 1, CRLF");
    {   // LF file, a newer version, unknown keys between known ones, last of two keys wins
        const std::string lf = "# jgtune 2\nstyle.aggr=1\nfuture.a=1\npreset=defensive\nstyle.aggr=-2\n# note\nfam.0000000a=less\n";
        jgp::Profile r; check(jgp::parse(lf, &r) && r.version == 2 && r.step[kAggr] == -2 && r.preset == "defensive", "LF read, a later version reads, the last key wins");
        check(r.other.size() == 2 && r.other[0] == "future.a=1" && r.other[1] == "# note" && r.fam.size() == 1 && r.fam[0].use == kUseLess, "unknown lines kept in order");
        const std::string s = jgp::save(r);
        check(s.find("future.a=1\r\n") != std::string::npos && s.find("# note\r\n") != std::string::npos && s.rfind("# jgtune 1", 0) == 0, "kept lines are written back");
    }
    {   // bad values: dropped with a log line, the rest of the file still reads
        const std::string bad = "# jgtune 1\r\npreset=turbo\r\nstyle.def=4\r\nstyle.var=x\r\nstyle.risk=-3\r\nfam.123=never\r\nfam.00000000=never\r\nfam.0000000b=sometimes\r\n"
                                "open.0000000c=3\r\nlvl.2.react=9\r\nlvl.2.learn=08\r\nlvl.1.temp=50\r\nlvl.5.react=1\r\nname=bad name!\r\nicon=39\r\nsugg.rejected=1,x\r\n"
                                "sugg.applied=5,6\r\nlvl.3.preset=custom\r\nname=Ok\r\n";
        jgp::Profile r; std::vector<std::string> lg;
        check(jgp::parse(bad, &r, &lg), "a file with bad values still parses");
        check(lg.size() == 14, "one log line per dropped value (" + std::to_string(lg.size()) + " of 14)");
        check(r.preset == "like_me" && r.step[kDef] == 0 && r.step[kVar] == 0 && r.step[kRisk] == -3 && r.fam.empty() && jgp::level_default(r.lvl[1]) &&
              r.name == "Ok" && r.icon_char == -1 && r.rejected == std::vector<uint32_t>({ 5, 6 }) && r.lvl_preset[2].empty(), "bad values dropped, good ones kept");
        check(r.other.size() == 1 && r.other[0] == "lvl.5.react=1", "an unknown key shape is kept, not dropped");
        check(lg[0].find("preset=turbo") != std::string::npos, "the log line names the value");
    }
    {   jgp::Profile r; r.preset = "x";
        check(!jgp::parse("style.aggr=1\n", &r) && r.preset == "like_me" && !jgp::parse("", &r) && !jgp::parse("# jgtune x\n", &r), "no # jgtune line: refused, fresh profile"); }
    {   jgp::Profile r; check(jgp::parse("# jgtune 1", &r) && jgp::save(r) == jgp::save(jgp::Profile()), "a header-only file is the default profile"); }
    {   jgp::Profile r; check(jgp::parse("# jgtune 1\nfam.0000000a=never\nfam.0000000a=normal\n", &r) && r.fam.empty(), "a rule set back to normal is no rule"); }

    // ---- presets ----
    int8_t o[kSliders];
    jgp::preset_steps("more_aggressive", nullptr, o);
    check(o[kAggr] == 2 && o[kDef] == -1 && o[kCmbCont] == 1 && o[kCmbLen] == 1 && o[kVar] == 0 && o[kRisk] == 1 && o[kRange] == 1, "More aggressive: +2 -1 +1 0 +1 Rush +1");
    jgp::preset_steps("defensive", nullptr, o); check(o[kAggr] == -1 && o[kDef] == 2 && o[kRisk] == -1 && o[kRange] == 0, "Defensive: -1 +2, Risk -1");
    jgp::preset_steps("combo_heavy", nullptr, o); check(o[kAggr] == 1 && o[kCmbCont] == 3 && o[kCmbLen] == 3, "Combo heavy: +1, Combos +3");
    jgp::preset_steps("zoner", nullptr, o); check(o[kRange] == -2 && o[kDef] == 1, "Zoner: Range -2 (Zone +2)");
    jgp::preset_steps("wild", nullptr, o); check(o[kVar] == 3 && o[kRisk] == 1, "Wild: Variety +3, Risk +1");
    jgp::preset_steps("like_me", nullptr, o); { bool z = true; for (int8_t v : o) z &= v == 0; check(z, "Like me: all 0"); }
    const int8_t mb[kSliders] = { 1, 2, -1, -1, 3, 9, -2 };
    jgp::preset_steps("my_best", mb, o); check(o[kAggr] == 1 && o[kDef] == 2 && o[kVar] == 0 && o[kRisk] == 3 && o[kRange] == -2, "My best: the data's steps, Variety 0, clamped");
    jgp::preset_steps("custom", mb, o); check(o[kAggr] == 0, "custom / unknown: all 0");
    {   jgp::Profile r; jgp::apply_preset(&r, "defensive", nullptr);
        check(r.preset == "defensive" && r.step[kDef] == 2 && jgp::steps_match_preset(r), "apply_preset sets the label and the steps");
        jgp::set_simple_combos(&r, 2); check(r.step[kCmbCont] == 2 && r.step[kCmbLen] == 2 && r.preset == "custom" && !jgp::steps_match_preset(r), "Simple Combos moves both, label custom");
        r.best_ok = true; for (int i = 0; i < kSliders; i++) r.best[i] = mb[i] > 3 ? 3 : mb[i];
        jgp::apply_preset(&r, "my_best", nullptr); check(r.preset == "my_best" && r.step[kAggr] == 1 && jgp::steps_match_preset(r), "My best from the saved best.* steps");
        jgp::apply_preset(&r, "nonsense", nullptr); check(r.preset == "my_best", "an unknown preset changes nothing"); }

    // ---- compile ----
    {   jgp::Profile r; Tune t = jgp::compile(r, 3);
        bool ones = true; for (auto& a : t.cls_band) for (float v : a) ones &= v == 1.0f; for (auto& a : t.dir_band) for (float v : a) ones &= v == 1.0f;
        check(!t.on && ones && t.ngram_beta == 2.0f && t.ngram_window == 12 && t.no_repeat == 0 && t.temp_mul == 1.0f && t.punish_shift == 0 &&
              t.guard_when_attacked == 1.0f && t.presses3 == 1.0f && t.single == 1.0f && t.close_heavy == 1.0f && t.fam.empty(), "Like me compiles to a neutral tune that is off"); }
    {   jgp::Profile r; r.step[kAggr] = 2; Tune t = jgp::compile(r, 3); const double m = 1.96;
        check(t.on && near(t.cls_band[0][kLight], m) && near(t.cls_band[2][kAir], m) && near(t.cls_band[1][kNeutral], 1 / m) && near(t.cls_band[1][kGuard], 1) &&
              near(t.dir_band[0][0], std::sqrt(m)) && near(t.dir_band[2][2], 1 / m) && near(t.dir_band[1][1], 1), "Aggression +2: attacks x1.96, neutral and away x1/1.96, toward x1.4"); }
    {   jgp::Profile r; r.step[kDef] = 3; Tune t = jgp::compile(r, 3); check(near(t.guard_when_attacked, 2.744) && near(t.cls_band[0][kGuard], 1), "Defence +3: guard when attacked x2.74 (context only)"); }
    {   jgp::Profile r; r.step[kDef] = -3; Tune t = jgp::compile(r, 3); check(near(t.guard_when_attacked, 1 / 2.744), "Defence -3: x0.36"); }
    {   jgp::Profile r; r.step[kCmbCont] = 3; r.step[kCmbLen] = 2; Tune t = jgp::compile(r, 3);
        check(near(t.ngram_beta, 3.98) && t.ngram_window == 18 && near(t.presses3, 1.96) && near(t.single, 1 / 1.4), "Combos: beta 3.98, window 18, 3+ presses x1.96, singles x0.71"); }
    {   jgp::Profile r; r.step[kCmbCont] = 1; Tune t = jgp::compile(r, 3); check(near(t.ngram_beta, 2.66) && t.ngram_window == 12, "Combo continuation +1: window stays 12"); }
    {   jgp::Profile r; r.step[kCmbCont] = -3; Tune t = jgp::compile(r, 3); check(near(t.ngram_beta, 0.02), "Combo continuation -3: beta near 0"); }
    {   jgp::Profile r; r.step[kVar] = 2; Tune t = jgp::compile(r, 3); check(t.no_repeat == 3 && near(t.repeat_close, 0.5) && t.temp_mul == 1.0f, "Variety +2: no-repeat 3, close 0.5");
        r.step[kVar] = 3; t = jgp::compile(r, 3); check(t.no_repeat == 2 && near(t.repeat_close, 0.4), "Variety +3: no-repeat 2, close 0.4");
        r.step[kVar] = -2; t = jgp::compile(r, 3); check(t.no_repeat == 0 && near(t.temp_mul, 0.81) && t.temp_mul >= 0.8f, "Variety -2: temperature x0.81"); }
    {   jgp::Profile r; r.step[kRisk] = 3; Tune t = jgp::compile(r, 3); check(near(t.temp_mul, 1.3) && t.punish_shift == 30 && near(t.close_heavy, 2.744), "Risk Bold +3: temp x1.3, punish +30, close heavy x2.74");
        r.step[kRisk] = -1; t = jgp::compile(r, 3); check(near(t.temp_mul, 0.9) && t.punish_shift == -5 && near(t.close_heavy, 1 / 1.4), "Risk Safe -1: temp x0.9, punish -5 (stricter), close heavy x0.71"); }
    {   jgp::Profile r; r.step[kRange] = 2; Tune t = jgp::compile(r, 3);
        check(near(t.dir_band[1][0], 1.96) && near(t.dir_band[2][0], 1.96) && near(t.dir_band[0][0], 1) && near(t.cls_band[0][kHeavy], 1.96) && near(t.cls_band[2][kSpecial], 1),
              "Range +2 Rushdown: toward at mid and far, attacks at close");
        r.step[kRange] = -2; t = jgp::compile(r, 3);
        check(near(t.cls_band[2][kSpecial], 1.96) && near(t.dir_band[2][1], 1.96) && near(t.dir_band[2][2], 1.96) && near(t.dir_band[0][2], 1.96) && near(t.cls_band[0][kLight], 1) &&
              near(t.dir_band[1][0], 1), "Range -2 Zoner: far specials, far side / away, close away"); }
    {   jgp::Profile r; r.step[kAggr] = 3; r.step[kRange] = 3; Tune t = jgp::compile(r, 3);
        check(near(t.cls_band[0][kLight], 4.0) && near(t.cls_band[0][kNeutral], 1 / 2.744), "stacked edits are clamped to 0.25..4 (tune_clamp)"); }
    {   jgp::Profile r; r.step[kAggr] = 1; r.lvl_preset[0] = "defensive"; r.best_ok = true; r.best[kCmbCont] = 2;
        Tune e = jgp::compile(r, 1), n = jgp::compile(r, 2), f = jgp::compile(r, 4);
        check(e.step[kDef] == 2 && e.step[kAggr] == -1 && near(e.guard_when_attacked, 1.96), "Easy with its own preset: Defensive plays there");
        check(n.step[kAggr] == 1 && n.step[kDef] == 0, "Normal without one: the style");
        check(f.step[kCmbCont] == 2 && f.step[kAggr] == 0 && f.ngram_window == 18, "Full = My best: the saved best.* steps, not the style (no lvl.4.preset set)"); }
    {   // owner ruling 13.R.3: Full is locked to My best, whatever the profile says
        jgp::Profile r; jgp::apply_preset(&r, "more_aggressive", nullptr); r.step[kRange] = -3; r.lvl_preset[3] = "combo_heavy";
        r.best_ok = true; const int8_t b[kSliders] = { -1, 1, 0, 2, 3, 0, 1 }; for (int i = 0; i < kSliders; i++) r.best[i] = b[i];
        Tune f = jgp::compile(r, 4), h = jgp::compile(r, 3);
        bool lock = true; for (int i = 0; i < kSliders; i++) lock &= f.step[i] == (i == kVar ? 0 : b[i]);
        check(lock && f.on && h.step[kAggr] == 2 && h.step[kRange] == -3, "Full ignores style edits and lvl.4.preset: My best steps (Variety 0); Hard keeps the style");
        r.best_ok = false; f = jgp::compile(r, 4);
        bool zero = true; for (int8_t v : f.step) zero &= v == 0;
        check(zero && !f.on, "Full with no My best data yet: Like me (off), never the style edits"); }
    {   // 13.R.3: Full also ignores family rules and level overrides; it equals the plain My best tune exactly
        jgp::Profile r; r.best_ok = true; r.best[kAggr] = 2; r.best[kDef] = -1;
        FamilyRule a; a.family = 0x11; a.use = kUseNever; r.fam.push_back(a); FamilyRule b; b.family = 0x22; b.use = kUseFav3; b.opener = 200; r.fam.push_back(b);
        r.lvl[3].react = 5; r.lvl[3].punish = 0; r.lvl[3].temp_x100 = 300; r.lvl[0].react = -2;
        jgp::Profile clean; clean.best_ok = true; std::memcpy(clean.best, r.best, sizeof r.best);
        const Tune f = jgp::compile(r, 4), ref = jgp::compile(clean, 4), e = jgp::compile(r, 1);
        bool eq = f.on == ref.on && f.fam.empty() && std::memcmp(f.step, ref.step, sizeof f.step) == 0 && std::memcmp(f.cls_band, ref.cls_band, sizeof f.cls_band) == 0 &&
                  std::memcmp(f.dir_band, ref.dir_band, sizeof f.dir_band) == 0 && f.guard_when_attacked == ref.guard_when_attacked && f.temp_mul == ref.temp_mul &&
                  f.ngram_beta == ref.ngram_beta && f.punish_shift == ref.punish_shift;
        for (int i = 0; i < 4; i++) eq &= jgp::level_default(f.lvl[i]);
        check(eq && f.on && f.step[kAggr] == 2, "Full with bans, favours and level overrides set: exactly the My best tune, no family rules, no overrides");
        check(e.fam.size() == 2 && e.lvl[0].react == -2 && e.lvl[3].react == 5, "Easy keeps the family rules and level overrides"); }
    {   jgp::Profile r; r.lvl[2].react = 3; r.lvl[2].punish = 50; Tune t = jgp::compile(r, 3);
        check(t.on && t.lvl[2].react == 3 && t.lvl[2].punish == 50 && t.lvl[0].punish == 0xFF, "level overrides reach the tune (and turn it on)"); }
    {   jgp::Profile r; FamilyRule a; a.family = 7; a.use = kUseNever; r.fam.push_back(a); FamilyRule b; b.family = 9; r.fam.push_back(b);
        Tune t = jgp::compile(r, 3); check(t.on && t.fam.size() == 1 && t.fam[0].family == 7 && t.fam[0].use == kUseNever, "family rules copied, default ones left out"); }
    {   bool all = true;
        for (int i = 0; i < jgp::kPresetCount; i++) for (int lv = 1; lv <= 4; lv++) {
            jgp::Profile r; jgp::apply_preset(&r, jgp::kPresets[i].id, mb); Tune t = jgp::compile(r, lv);
            for (auto& a : t.cls_band) for (float v : a) all &= v >= 0.25f && v <= 4.0f;
            for (auto& a : t.dir_band) for (float v : a) all &= v >= 0.25f && v <= 4.0f;
            all &= t.ngram_beta >= 0 && t.ngram_beta <= 4 && t.temp_mul >= 0.8f && (t.on == (lv != 4 && i != 0));
        }
        check(all, "every preset at every level: multipliers 0.25..4, beta 0..4, temperature >= 0.8; only Like me (and Full, with no My best data) is off"); }

    // ---- profile id on real builder files ----
    if (argc >= 4) {
        const std::vector<uint8_t> f1 = slurp(argv[1]), f2 = slurp(argv[2]);
        Ghost g1, g2; std::string why;
        check(load(f1.data(), f1.size(), &g1, &why) && load(f2.data(), f2.size(), &g2, &why), "both builder files load (" + why + ")");
        check(jgp::profile_id(g1) == jgp::hex_of(f1.data() + 84, 16) && jgp::profile_id(f1.data(), f1.size()) == jgp::profile_id(g1) && jgp::profile_id(g1).size() == 32,
              "format 1: the id is the first 16 bytes of the body SHA-256 (" + jgp::profile_id(g1) + ")");
        check(jgp::profile_id(f2.data(), f2.size()) == argv[3], "format 2: the id is the idnt ghost id (" + jgp::profile_id(f2.data(), f2.size()) + ")");
        {   // the ban cap on a real ghost: banning every family leaves at most 30 % of the decisions banned (lane 2's tune_clamp(t, ghost))
            jgp::Profile r;
            for (const Action& a : g1.act) { FamilyRule fr; fr.family = family_id(a); fr.use = kUseNever; r.fam.push_back(fr); }
            std::sort(r.fam.begin(), r.fam.end(), [](const FamilyRule& x, const FamilyRule& y) { return x.family < y.family; });
            r.fam.erase(std::unique(r.fam.begin(), r.fam.end(), [](const FamilyRule& x, const FamilyRule& y) { return x.family == y.family; }), r.fam.end());
            const Tune all = jgp::compile(r, 3), capped = jgp::compile(r, 3, &g1);
            check(ban_share(g1, all) > 0.30 && ban_share(g1, capped) <= 0.30 + 1e-9 && !capped.fam.empty(),
                  "ban cap: all " + std::to_string(r.fam.size()) + " families banned -> " + std::to_string(ban_share(g1, capped)) + " of decisions with the ghost given");
        }
        check(jgp::profile_id(g2) == jgp::hex_of(g2.sha, 16), "format 2 from the loaded Ghost alone: the body SHA id (no idnt bytes kept)");
        check(jgp::profile_id(f1.data(), 100).empty() && jgp::profile_id(nullptr, 0).empty(), "a short file has no id");
        std::vector<uint8_t> cut(f2.begin(), f2.begin() + 170);
        check(jgp::profile_id(cut.data(), cut.size()) == jgp::hex_of(cut.data() + 84, 16), "a cut section table falls back to the SHA id, never reads out of bounds");
    } else check(false, "usage: ghost_profile_test <synth.jghost> <format2.jghost> <ghost id hex>");

    std::printf("%s: %d checks, %d failed\n", g_fail ? "FAIL" : "PASS", g_ok + g_fail, g_fail);
    return g_fail ? 1 : 0;
}
