// jsp_ghost_advice.h -- ENHANCEMENT (offline only): ghost creative control, lane 1 (GHOST_CREATIVE_CONTROL_DESIGN.md sections 7.2-7.6).
// The suggestion engine: tailored advice from the player's OWN counted matches (jsp_ghost_stats.h, ghost_stats.txt) and their own ghost.
// Pure: no game or runtime calls; installer/tools/ghost_advice_test.cpp runs it on the host.
//
// The rules (7.2), never a fixed target number:
//   - the player now ("recent": the last 10 counted matches, 20 for the slow wake-up stat) against their own best matches (the top quarter
//     by score, at least 5 matches); with fewer than 5 best matches, the matches they lost against the ones they won (5+ each).
//     Owner ruling (2026-11-30): no text ever shows a win / loss count, record, rate or streak; the won / lost sides are named
//     without counts or win / loss words ("your stronger matches" / "your tougher matches") and their Evidence match counts are -1 (do not show);
//   - their trend: the last 10 against the 10 before;
//   - their ghost (its own tables) against their best matches.
// A comparison fires only when both sides have the stat's minimum events (30; 15 for combo continuation; 10 for punishes) and 5+ matches,
// the 90 % Wilson intervals do not overlap, and the gap is 8+ points (or 25 % relative when both rates are under 32 %). Otherwise the stat
// is listed in Result::waiting with how much more is needed. Ranking: impact = the health involved (per match, as a share of a full bar)
// x the gap; the top 3, never two about the same stat; ties by id. The same file gives the same Result (no clock, no random draws).
// Wording (7.6): the situation first, then the player's number, the comparison and the sample size; no "you should", no judgement words;
// headline <= 90 characters, ASCII only (the game font SpFt).
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>
#include "jsp_ghost_core.h"
#include "jsp_ghost_stats.h"
#include "jsp_unit_names.h"
#if defined(__has_include)
#if __has_include("jsp_ghost_tune.h")
#include "jsp_ghost_tune.h"
#define JGA_HAVE_TUNE 1
#endif
#endif

namespace jga {

// The style sliders (jsp_ghost_tune.h jgh::Slider, lane 2), mirrored so this header builds before lane 2 lands; checked when it is there.
enum SliderId : int { kAggr = 0, kDef, kCmbCont, kCmbLen, kVar, kRisk, kRange, kSliders };
#ifdef JGA_HAVE_TUNE
static_assert((int)jgh::kSliders == (int)kSliders && (int)jgh::kRange == (int)kRange && (int)jgh::kRisk == (int)kRisk, "slider ids");
#endif
// Range: + = Rushdown, - = Zoner (confirmed by lane 2, 2026-11-30). Risk: + = Bold, - = Safe (section 3).
inline constexpr double kStep = 1.4;   // one slider step = x1.4

enum Kind : int { kCoach = 0, kGhost = 1, kData = 2 };
enum Act : int { kActDrill = 0, kActSlider, kActPreset, kActLeaveOut, kActInclude, kActWeight, kActNone };
// drill goals (section 6.1, plus "continue" from 7.3)
enum Goal : int { kGoalNoHit = 0, kGoalLandHit = 1, kGoalWinExchange = 2, kGoalContinue = 3 };

struct Evidence { const char* stat; uint32_t n_a, d_a, n_b, d_b; int matches_a, matches_b; const char* side_a; const char* side_b; };   // "last 10 matches" / "your 6 best"
struct Advice { int id; Kind kind; Act act; double impact; Evidence ev;
                int slider = -1, step = 0; int drill_band = -1, drill_doing = 0xF, drill_goal = 0;
                std::string headline, why, action_word;            // headline <= 90 ASCII; why = the card text
                // added: the drill's opponent character (-1 any), a drill near a wall, and the second capsule ("Ghost: Defence +2", "" none)
                int drill_opponent = -1; bool drill_corner = false; std::string ghost_word; };
struct Waiting { const char* stat; uint32_t have, need; int matches_more; std::string text; };   // "Not enough data yet ..."
// added: the stats table (Why? cards, the Workshop) and the matchups
struct StatRow { const char* stat; const char* label; jgs::Counter recent, best, all; int m_recent = 0, m_best = 0, m_all = 0; };
struct Matchup { int opponent = -1, matches = 0; uint64_t dealt = 0, taken = 0; };   // no win / loss counts (owner ruling)
struct Result { std::vector<Advice> top; std::vector<Waiting> waiting; int my_best_steps[kSliders]; bool my_best_ok = false;
                std::vector<StatRow> stats; std::vector<Matchup> matchups; std::vector<Advice> all;   // added: every advice that fired, ranked
                int matches = 0; const char* side_b = ""; int m_b = 0;                                // added: "best" (m_b best matches) or "stronger" (won-vs-lost mode, m_b = -1: never shown)
                Result() { for (int& s : my_best_steps) s = 0; } };

inline constexpr int kTop = 3, kRecent = 10, kRecentSlow = 20, kMinMatches = 5, kMinEvents = 30, kMinCont = 15, kMinPunish = 10;
inline constexpr double kZ90 = 1.6448536269514722, kGapPoints = 0.08, kGapRel = 0.25, kSmallRate = 0.32;

// ---- maths ------------------------------------------------------------------------------------------------------------------------------
inline double rate(const jgs::Counter& c) { return c.d ? (double)c.n / c.d : 0.0; }
// the 90 % Wilson score interval of n successes in d
inline void wilson(uint32_t n, uint32_t d, double* lo, double* hi)
{
    if (!d) { *lo = 0; *hi = 1; return; }
    const double p = (double)n / d, z2 = kZ90 * kZ90, den = 1 + z2 / d;
    const double c = (p + z2 / (2.0 * d)) / den, h = kZ90 * std::sqrt(p * (1 - p) / d + z2 / (4.0 * d * d)) / den;
    *lo = std::max(0.0, c - h); *hi = std::min(1.0, c + h);
}
inline bool gap_big(double a, double b)
{
    const double g = std::fabs(a - b), m = std::max(a, b);
    return g >= kGapPoints - 1e-12 || (m < kSmallRate && m > 0 && g / m >= kGapRel - 1e-12);
}
// both sides big enough, the intervals apart, the gap big enough
inline bool fires(const jgs::Counter& a, int ma, const jgs::Counter& b, int mb, uint32_t min_events)
{
    if (a.d < min_events || b.d < min_events || ma < kMinMatches || mb < kMinMatches) return false;
    double alo, ahi, blo, bhi; wilson(a.n, a.d, &alo, &ahi); wilson(b.n, b.d, &blo, &bhi);
    if (!(ahi < blo || bhi < alo)) return false;
    return gap_big(rate(a), rate(b));
}
// round(log(p_to / p_from) / log 1.4), clamped to +-3, rates floored at 2 %
inline int steps(double p_to, double p_from)
{
    const double a = std::max(0.02, p_to), b = std::max(0.02, p_from);
    const double s = std::log(a / b) / std::log(kStep);
    const int r = (int)std::floor(std::fabs(s) + 0.5) * (s < 0 ? -1 : 1);
    return std::max(-3, std::min(3, r));
}
inline std::string pct(double p) { char b[16]; std::snprintf(b, sizeof b, "%d %%", (int)std::floor(p * 100.0 + 0.5)); return b; }
inline std::string ofs(uint32_t n, uint32_t d) { char b[32]; std::snprintf(b, sizeof b, "%u of %u", n, d); return b; }
inline std::string char_name(int id)
{
    const char* n = jnames::fighter_name(id);
    return n ? std::string(n) : "character " + std::to_string(id);
}
inline const char* band_words(int b) { return b == 0 ? "Close range" : b == 1 ? "Mid range" : "Far range"; }
inline const char* band_low(int b) { return b == 0 ? "close" : b == 1 ? "mid" : "far"; }
inline const char* doing_words(int c)
{
    switch (c) {
    case jgh::kLight: return "attacking (Light)";
    case jgh::kHeavy: return "attacking (Heavy)";
    case jgh::kSpecial: return "using a Special";
    case jgh::kGuard: return "guarding";
    case jgh::kAir: return "in the air";
    case jgh::kMove: return "moving";
    case jgh::kNeutral: return "standing";
    case jgh::kHit: return "already being hit";
    default: return "doing something unread";
    }
}
inline const char* slider_name(int s)
{
    static const char* k[kSliders] = { "Aggression", "Defence", "Combos", "Combo length", "Variety", "Risk", "Range" };
    return s >= 0 && s < kSliders ? k[s] : "";
}
// "Ghost: Defence +2", "Ghost: Risk Safe 1", "Ghost: Range Rushdown 1"
inline std::string ghost_word(int s, int st)
{
    char b[48];
    if (s == kRisk) std::snprintf(b, sizeof b, "Ghost: Risk %s %d", st < 0 ? "Safe" : "Bold", st < 0 ? -st : st);
    else if (s == kRange) std::snprintf(b, sizeof b, "Ghost: Range %s %d", st < 0 ? "Zoner" : "Rushdown", st < 0 ? -st : st);
    else std::snprintf(b, sizeof b, "Ghost: %s %+d", slider_name(s), st);
    return b;
}

// ---- the sides -------------------------------------------------------------------------------------------------------------------------
struct Side { jgs::MatchStats s; int m = 0; };
inline Side pool(const std::vector<const jgs::MatchLine*>& v) { Side x; for (const jgs::MatchLine* l : v) { x.s.merge(l->s); x.m++; } return x; }
inline uint32_t sum_spot(const jgs::MatchStats& s, int b) { uint32_t t = 0; for (int c = 0; c < 16; c++) t += s.dmg_taken_spot[b][c]; return t; }
inline uint32_t att_spot(const jgs::MatchStats& s) { uint32_t t = 0; for (int b = 0; b < 3; b++) for (int c = jgh::kLight; c <= jgh::kSpecial; c++) t += s.dmg_taken_spot[b][c]; return t; }
inline jgs::Counter guard_all(const jgs::MatchStats& s) { jgs::Counter c; for (int b = 0; b < 3; b++) { c.n += s.guard_band[b].n; c.d += s.guard_band[b].d; } return c; }
inline jgs::Counter close_time(const jgs::MatchStats& s) { return jgs::Counter{ s.ticks_band[0], s.ticks_band[0] + s.ticks_band[1] + s.ticks_band[2] }; }

// the ghost's own share of guard choices while the player's opponent was attacking, per range band (its L1 table, else L0)
struct GhostShares { jgs::Counter guard_band[3], attack_band[3]; uint32_t matches = 0; };
inline GhostShares ghost_shares(const jgh::Ghost& g)
{
    GhostShares r; r.matches = g.matches;
    const int lv = !g.keys[1].empty() ? 1 : 0;
    for (const jgh::KeyEnt& e : g.keys[lv]) {
        const int d = (int)(e.key & 0xF), o = (int)((e.key >> (4 * jgh::fO)) & 0xF);
        if (d > 5) continue;
        const int b = jgs::band_of(d);
        for (unsigned j = 0; j < e.n; j++) {
            const jgh::Choice& ch = g.choi[e.first + j];
            if (ch.action >= g.act.size()) continue;
            const int c = g.act[ch.action].cls;
            r.attack_band[b].d += ch.count; if (jgs::attacking(c)) r.attack_band[b].n += ch.count;
            if (jgs::attacking(o)) { r.guard_band[b].d += ch.count; if (c == jgh::kGuard) r.guard_band[b].n += ch.count; }
        }
    }
    return r;
}

namespace detail {
struct Ctx {
    std::vector<const jgs::MatchLine*> all;
    Side A, B, A20, B20, Tlast, Tprev, All;
    bool comp = false, trend = false;
    const char* sa = "last"; const char* sb = "best";
    double H = 1;   // a full health bar (hundredths)
    double per(double x, int m) const { return m ? x / m / H : 0; }
};
inline bool best_mode(const Ctx& c) { return !std::strcmp(c.sb, "best"); }
inline std::string side_a_words(const Ctx& c, int m) { if (!best_mode(c)) return "your tougher matches"; char b[40]; std::snprintf(b, sizeof b, "your last %d matches", m); return b; }
inline std::string side_b_words(const Ctx& c, int m) { if (!best_mode(c)) return "your stronger matches"; char b[40]; std::snprintf(b, sizeof b, "your %d best matches", m); return b; }
inline std::string side_b_short(const Ctx& c, int m) { if (!best_mode(c)) return "your stronger ones"; char b[40]; std::snprintf(b, sizeof b, "your %d best", m); return b; }
inline Advice make(int id, Kind k, Act a, const char* stat, const jgs::Counter& ca, int ma, const jgs::Counter& cb, int mb, const char* sa, const char* sb)
{
    Advice x{}; x.id = id; x.kind = k; x.act = a; x.impact = 0;
    // owner ruling: the won / lost sides carry no match count (-1 = do not show)
    x.ev = Evidence{ stat, ca.n, ca.d, cb.n, cb.d, !std::strcmp(sa, "tougher") ? -1 : ma, !std::strcmp(sb, "stronger") ? -1 : mb, sa, sb };
    x.slider = -1; x.step = 0; x.drill_band = -1; x.drill_doing = 0xF; x.drill_goal = 0;
    return x;
}
// headline: "<situation>: <what> <A> (<n of d>), <B> in <side b>"; the short side words when it would run over 90
inline std::string head(const Ctx& c, const std::string& lead, double pa, const jgs::Counter& ca, double pb, int mb)
{
    std::string h = lead + " " + pct(pa) + " (" + ofs(ca.n, ca.d) + "), " + pct(pb) + " in " + side_b_words(c, mb);
    if (h.size() > 90) h = lead + " " + pct(pa) + " (" + ofs(ca.n, ca.d) + "), " + pct(pb) + " in " + side_b_short(c, mb);
    if (h.size() > 90) h = lead + " " + pct(pa) + " (" + ofs(ca.n, ca.d) + "), " + side_b_short(c, mb) + ": " + pct(pb);
    return h.substr(0, 90);
}
inline std::string why2(const Ctx& c, const std::string& lead, const std::string& noun, const jgs::Counter& ca, int ma, const jgs::Counter& cb, int mb)
{
    return lead + " " + pct(rate(ca)) + " of " + noun + " in " + side_a_words(c, ma) + " (" + ofs(ca.n, ca.d) + "). In " + side_b_words(c, mb) + ": "
         + pct(rate(cb)) + " (" + ofs(cb.n, cb.d) + ").";
}
}  // namespace detail

// ---- the rules ---------------------------------------------------------------------------------------------------------------------------
namespace detail {
inline void rules(const Ctx& c, const jgh::Ghost* g, std::vector<Advice>* out)
{
    const jgs::MatchStats &a = c.A.s, &b = c.B.s;
    const int ma = c.A.m, mb = c.B.m;
    if (c.comp) {
        // guard rate by range (coach; the Defence step rides along)
        for (int bd = 0; bd < 3; bd++) {
            const jgs::Counter &ca = a.guard_band[bd], &cb = b.guard_band[bd];
            if (!(rate(ca) < rate(cb)) || !fires(ca, ma, cb, mb, kMinEvents)) continue;
            static const char* keys[3] = { "guard_close", "guard_mid", "guard_far" };
            Advice x = make(10 + bd, kCoach, kActDrill, keys[bd], ca, ma, cb, mb, c.sa, c.sb);
            x.headline = head(c, std::string(band_words(bd)) + ": you guarded", rate(ca), ca, rate(cb), mb);
            const double share = a.dmg_taken ? (double)sum_spot(a, bd) / a.dmg_taken : 0;
            x.why = why2(c, std::string(band_words(bd)) + ": you guarded", "the attacks", ca, ma, cb, mb)
                  + " " + pct(share) + " of the damage you took came at " + band_low(bd) + " range.";
            x.drill_band = bd; x.drill_doing = 0xF; x.drill_goal = kGoalNoHit;
            x.action_word = std::string("Practice: ") + band_low(bd) + " guard drill";
            x.slider = kDef; x.step = steps(rate(cb), rate(ca)); if (x.step) x.ghost_word = ghost_word(kDef, x.step);
            x.impact = c.per(sum_spot(a, bd), ma) * (rate(cb) - rate(ca));
            out->push_back(x);
        }
        // punished after your attacks (higher now)
        if (rate(a.punished) > rate(b.punished) && fires(a.punished, ma, b.punished, mb, kMinPunish)) {
            Advice x = make(30, kCoach, kActDrill, "punished", a.punished, ma, b.punished, mb, c.sa, c.sb);
            x.headline = head(c, "Your attacks: hit back after", rate(a.punished), a.punished, rate(b.punished), mb);
            x.why = why2(c, "Your attacks: the opponent hit back after", "your attack starts", a.punished, ma, b.punished, mb);
            int wb = 1; uint32_t wr = 0;
            for (int bd = 0; bd < 3; bd++) { uint32_t r = 0; for (int k = jgh::kLight; k <= jgh::kSpecial; k++) r += a.runs_spot[bd][k]; if (r > wr) { wr = r; wb = bd; } }
            x.why += std::string(" Most of those came at ") + band_low(wb) + " range.";
            x.drill_band = wb; x.drill_doing = jgh::kLight; x.drill_goal = kGoalLandHit;
            x.action_word = std::string("Practice: ") + band_low(wb) + " range, land a hit";
            x.slider = kRisk; x.step = steps(rate(b.punished), rate(a.punished)); if (x.step) x.ghost_word = ghost_word(kRisk, x.step);
            x.impact = c.per(att_spot(a), ma) * (rate(a.punished) - rate(b.punished)) / std::max(0.05, rate(a.punished));
            out->push_back(x);
        }
        // combo continuation (lower now)
        if (rate(a.cont) < rate(b.cont) && fires(a.cont, ma, b.cont, mb, kMinCont)) {
            Advice x = make(31, kCoach, kActDrill, "cont", a.cont, ma, b.cont, mb, c.sa, c.sb);
            x.headline = head(c, "After a hit: you kept attacking", rate(a.cont), a.cont, rate(b.cont), mb);
            x.why = why2(c, "After landing a hit you kept attacking", "the time", a.cont, ma, b.cont, mb);
            if (b.openings && a.openings) {
                char t[160];
                std::snprintf(t, sizeof t, " Damage per opening: %s of a health bar now, %s in %s.", pct((double)a.dmg_dealt / a.openings / c.H).c_str(),
                              pct((double)b.dmg_dealt / b.openings / c.H).c_str(), side_b_words(c, mb).c_str());
                x.why += t;
            }
            x.drill_band = 0; x.drill_goal = kGoalContinue;
            x.action_word = "Practice: combo follow-up drill";
            x.slider = kCmbCont; x.step = steps(rate(b.cont), rate(a.cont)); if (x.step) x.ghost_word = ghost_word(kCmbCont, x.step);
            x.impact = c.per(a.dmg_dealt, ma) * (rate(b.cont) - rate(a.cont));
            out->push_back(x);
        }
        // punishing their whiffs (lower now)
        if (rate(a.pun_given) < rate(b.pun_given) && fires(a.pun_given, ma, b.pun_given, mb, kMinPunish)) {
            Advice x = make(32, kCoach, kActDrill, "pun_given", a.pun_given, ma, b.pun_given, mb, c.sa, c.sb);
            x.headline = head(c, "Their missed attacks up close: you punished", rate(a.pun_given), a.pun_given, rate(b.pun_given), mb);
            x.why = why2(c, "When the opponent's attack missed up close, you punished", "those openings", a.pun_given, ma, b.pun_given, mb);
            x.drill_band = 0; x.drill_doing = 0xF; x.drill_goal = kGoalLandHit;
            x.action_word = "Practice: close range, land a hit";
            const double dpo = a.openings ? (double)a.dmg_dealt / a.openings : 0;
            x.impact = (ma ? (double)a.pun_given.d / ma : 0) * dpo / c.H * (rate(b.pun_given) - rate(a.pun_given));
            out->push_back(x);
        }
        // the spot where most damage comes from (over 35 % of it now, and a smaller share in the best matches)
        {
            int sb_ = -1, sc_ = -1; uint32_t top = 0;
            for (int bd = 0; bd < 3; bd++) for (int k = 0; k < 16; k++) if (a.dmg_taken_spot[bd][k] > top) { top = a.dmg_taken_spot[bd][k]; sb_ = bd; sc_ = k; }
            if (sb_ >= 0 && a.dmg_taken && b.dmg_taken && (double)top / a.dmg_taken > 0.35) {
                const jgs::Counter ra{ a.runs_spot[sb_][sc_], a.runs }, rb{ b.runs_spot[sb_][sc_], b.runs };
                const double sa_ = (double)top / a.dmg_taken, sb2 = (double)b.dmg_taken_spot[sb_][sc_] / b.dmg_taken;
                if (sb2 < sa_ && gap_big(sa_, sb2) && fires(ra, ma, rb, mb, kMinPunish)) {
                    Advice x = make(100 + sb_ * 16 + sc_, kCoach, kActDrill, "spot", ra, ma, rb, mb, c.sa, c.sb);
                    char h[320];
                    std::snprintf(h, sizeof h, "%s, %s: %s of your damage (%d matches), %s in %s", band_words(sb_), doing_words(sc_), pct(sa_).c_str(), ma,
                                  pct(sb2).c_str(), side_b_short(c, mb).c_str());
                    x.headline = std::string(h).substr(0, 90);
                    std::snprintf(h, sizeof h, "%s of the damage you took in %s came at %s range while you were %s (%s hit runs). In %s: %s.", pct(sa_).c_str(),
                                  side_a_words(c, ma).c_str(), band_low(sb_), doing_words(sc_), ofs(ra.n, ra.d).c_str(), side_b_words(c, mb).c_str(), pct(sb2).c_str());
                    x.why = h;
                    x.drill_band = sb_; x.drill_doing = sc_; x.drill_goal = kGoalNoHit;
                    x.action_word = "Practice this spot";
                    x.impact = c.per(top, ma) * (sa_ - sb2);
                    out->push_back(x);
                }
            }
        }
        // near the edge of the area (finish()'s split): a bigger share of the damage now
        if (a.edge_ok >= (uint32_t)kMinMatches && b.edge_ok >= (uint32_t)kMinMatches && a.edge_dmg + a.open_dmg && b.edge_dmg + b.open_dmg) {
            const jgs::Counter ra{ a.edge_runs, a.edge_runs + a.open_runs }, rb{ b.edge_runs, b.edge_runs + b.open_runs };
            const double sa_ = (double)a.edge_dmg / (a.edge_dmg + a.open_dmg), sb2 = (double)b.edge_dmg / (b.edge_dmg + b.open_dmg);
            const double ta = a.edge_ticks + a.open_ticks ? (double)a.edge_ticks / (a.edge_ticks + a.open_ticks) : 0;
            if (sa_ > sb2 && sa_ > ta + 0.1 && fires(ra, ma, rb, mb, kMinPunish) && gap_big(sa_, sb2)) {
                Advice x = make(44, kCoach, kActDrill, "edge", ra, ma, rb, mb, c.sa, c.sb);
                char h[320];
                std::snprintf(h, sizeof h, "Near a wall: %s of your damage in %s of your time, %s in %s", pct(sa_).c_str(), pct(ta).c_str(), pct(sb2).c_str(),
                              side_b_short(c, mb).c_str());
                x.headline = std::string(h).substr(0, 90);
                std::snprintf(h, sizeof h, "Near the edge of the stage you took %s of your damage in %s (%s hit runs) while spending %s of your time there. In %s: %s.",
                              pct(sa_).c_str(), side_a_words(c, ma).c_str(), ofs(ra.n, ra.d).c_str(), pct(ta).c_str(), side_b_words(c, mb).c_str(), pct(sb2).c_str());
                x.why = h;
                x.drill_band = 0; x.drill_corner = true; x.drill_goal = kGoalNoHit;
                x.action_word = "Practice: near a wall";
                x.impact = c.per(a.edge_dmg, ma) * (sa_ - sb2);
                out->push_back(x);
            }
        }
        // style: attack-start share, close-range time, far Specials (the ghost's sliders follow the best matches either way)
        const double base = c.per(a.dmg_taken, ma) * 0.25;
        if (fires(a.attack, ma, b.attack, mb, kMinEvents)) {
            Advice x = make(40, kGhost, kActSlider, "attack", a.attack, ma, b.attack, mb, c.sa, c.sb);
            x.headline = head(c, "Starting attacks:", rate(a.attack), a.attack, rate(b.attack), mb);
            x.why = why2(c, "Attacks made up", "your actions", a.attack, ma, b.attack, mb);
            x.slider = kAggr; x.step = steps(rate(b.attack), rate(a.attack)); x.ghost_word = ghost_word(kAggr, x.step); x.action_word = x.ghost_word;
            x.impact = base * std::fabs(rate(b.attack) - rate(a.attack));
            if (x.step) out->push_back(x);
        }
        {
            const jgs::Counter ta = close_time(a), tb = close_time(b);
            // time is counted in seconds for the interval (ticks are not independent events)
            const jgs::Counter sa_{ ta.n / 30, ta.d / 30 }, sb_{ tb.n / 30, tb.d / 30 };
            if (fires(sa_, ma, sb_, mb, kMinEvents)) {
                Advice x = make(41, kGhost, kActSlider, "close_time", sa_, ma, sb_, mb, c.sa, c.sb);
                char h[320];
                std::snprintf(h, sizeof h, "Close range: %s of your time (%u of %u s), %s in %s", pct(rate(ta)).c_str(), sa_.n, sa_.d, pct(rate(tb)).c_str(), side_b_short(c, mb).c_str());
                x.headline = std::string(h).substr(0, 90);
                std::snprintf(h, sizeof h, "You spent %s of %s at close range (%u of %u seconds). In %s: %s.", pct(rate(ta)).c_str(), side_a_words(c, ma).c_str(), sa_.n, sa_.d,
                              side_b_words(c, mb).c_str(), pct(rate(tb)).c_str());
                x.why = h;
                x.slider = kRange; x.step = steps(rate(tb), rate(ta)); x.ghost_word = ghost_word(kRange, x.step); x.action_word = x.ghost_word;
                if (x.step > 0 && rate(a.far_special) >= 0) { x.act = kActSlider; }
                x.impact = base * std::fabs(rate(tb) - rate(ta));
                if (x.step) out->push_back(x);
            }
        }
        if (fires(a.far_special, ma, b.far_special, mb, kMinEvents)) {
            Advice x = make(42, kGhost, kActSlider, "far_special", a.far_special, ma, b.far_special, mb, c.sa, c.sb);
            x.headline = head(c, "Far range: Specials were", rate(a.far_special), a.far_special, rate(b.far_special), mb);
            x.why = why2(c, "At far range, Specials were", "your attacks", a.far_special, ma, b.far_special, mb);
            x.slider = kRange; x.step = -steps(rate(b.far_special), rate(a.far_special)); x.ghost_word = ghost_word(kRange, x.step); x.action_word = x.ghost_word;
            x.impact = base * std::fabs(rate(b.far_special) - rate(a.far_special));
            if (x.step) out->push_back(x);
        }
        // support calls a minute (with the buttons known; per-match minutes)
        if (a.input_ticks >= 30u * 60 * 5 && b.input_ticks >= 30u * 60 * 5 && ma >= kMinMatches && mb >= kMinMatches) {
            const double ra = a.support * 1800.0 / a.input_ticks, rb = b.support * 1800.0 / b.input_ticks;
            if ((a.support + b.support) >= 10 && std::fabs(ra - rb) >= 0.5 && std::max(ra, rb) >= 1.5 * std::min(ra, rb) + 1e-9) {
                const jgs::Counter ca{ a.support, a.input_ticks / 1800 }, cb{ b.support, b.input_ticks / 1800 };
                Advice x = make(43, kCoach, kActNone, "support", ca, ma, cb, mb, c.sa, c.sb);
                char h[320];
                std::snprintf(h, sizeof h, "Support calls: %.1f a minute (%u in %u min), %.1f in %s", ra, a.support, ca.d, rb, side_b_short(c, mb).c_str());
                x.headline = std::string(h).substr(0, 90);
                std::snprintf(h, sizeof h, "You called your support %.1f times a minute in %s (%u calls). In %s: %.1f a minute (%u calls).", ra, side_a_words(c, ma).c_str(),
                              a.support, side_b_words(c, mb).c_str(), rb, b.support);
                x.why = h;
                x.action_word = rb > ra ? "Line only: your best matches called support more" : "Line only: your best matches saved support calls";
                x.impact = base * std::fabs(rb - ra) / std::max(ra, rb);
                out->push_back(x);
            }
        }
    }
    // getting up (slow stat: the last 20 against the best, approximate until knockdowns are mapped)
    if (c.comp) {
        const jgs::Counter ca{ c.A20.s.wake_hit, c.A20.s.wake }, cb{ c.B20.s.wake_hit, c.B20.s.wake };
        if (rate(ca) > rate(cb) && fires(ca, c.A20.m, cb, c.B20.m, kMinPunish)) {
            Advice x = make(33, kCoach, kActNone, "wake", ca, c.A20.m, cb, c.B20.m, c.sa, c.sb);
            x.headline = head(c, "Getting up: hit again within 3 s", rate(ca), ca, rate(cb), c.B20.m);
            x.why = why2(c, "After a knockdown or a long combo you were hit again within 3 seconds", "the times you got up", ca, c.A20.m, cb, c.B20.m);
            const jgs::MatchStats& s = c.A20.s;
            uint32_t tot = 0; for (uint32_t v : s.wake_choice) tot += v;
            if (tot) {
                static const char* w[jgs::kWakeKinds] = { "guarded", "attacked", "jumped", "moved", "waited" };
                int k = 0; for (int i = 1; i < jgs::kWakeKinds; i++) if (s.wake_choice[i] > s.wake_choice[k]) k = i;
                x.why += std::string(" Your most common first move: you ") + w[k] + " (" + pct((double)s.wake_choice[k] / tot) + ").";
            }
            x.action_word = "Line only: wake-up drills come later";
            x.impact = c.per(c.A20.s.dmg_taken, c.A20.m) * 0.5 * (rate(ca) - rate(cb));
            out->push_back(x);
        }
    }
    // the ghost against the best matches: its guard share while attacked
    if (g && c.comp) {
        const GhostShares gs = ghost_shares(*g);
        for (int bd = 0; bd < 3; bd++) {
            const jgs::Counter &ca = gs.guard_band[bd], &cb = b.guard_band[bd];
            if (!(rate(ca) < rate(cb)) || !fires(ca, kMinMatches, cb, mb, kMinEvents)) continue;
            static const char* keys[3] = { "guard_close", "guard_mid", "guard_far" };
            Advice x = make(20 + bd, kGhost, kActSlider, keys[bd], ca, (int)gs.matches, cb, mb, "ghost", c.sb);
            char h[320];
            std::snprintf(h, sizeof h, "%s: your ghost guards %s (%s), you %s in %s", band_words(bd), pct(rate(ca)).c_str(), ofs(ca.n, ca.d).c_str(),
                          pct(rate(cb)).c_str(), side_b_short(c, mb).c_str());
            x.headline = std::string(h).substr(0, 90);
            std::snprintf(h, sizeof h, "When attacked at %s range your ghost picks a guard %s of the time (%s choices). You guarded %s in %s (%s).", band_low(bd),
                          pct(rate(ca)).c_str(), ofs(ca.n, ca.d).c_str(), pct(rate(cb)).c_str(), side_b_words(c, mb).c_str(), ofs(cb.n, cb.d).c_str());
            x.why = h;
            x.slider = kDef; x.step = steps(rate(cb), rate(ca)); x.ghost_word = ghost_word(kDef, x.step); x.action_word = x.ghost_word;
            x.impact = c.per(sum_spot(a, bd), ma) * 0.8 * (rate(cb) - rate(ca));
            if (x.step) out->push_back(x);
        }
    }
    // the trend: the last 10 against the 10 before
    if (c.trend) {
        const jgs::MatchStats &l = c.Tlast.s, &p = c.Tprev.s;
        const int ml = c.Tlast.m, mp = c.Tprev.m;
        struct T { const char* stat; const char* lead; jgs::Counter a, b; uint32_t min; bool higher_better; int id; };
        const T ts[] = {
            { "guard_close", "Close range guard", l.guard_band[0], p.guard_band[0], (uint32_t)kMinEvents, true, 0 },
            { "guard_mid", "Mid range guard", l.guard_band[1], p.guard_band[1], (uint32_t)kMinEvents, true, 1 },
            { "guard_far", "Far range guard", l.guard_band[2], p.guard_band[2], (uint32_t)kMinEvents, true, 2 },
            { "cont", "Attacking on after a hit", l.cont, p.cont, (uint32_t)kMinCont, true, 3 },
            { "punished", "Attacks that were hit back", l.punished, p.punished, (uint32_t)kMinPunish, false, 4 },
            { "pun_given", "Punishing missed attacks", l.pun_given, p.pun_given, (uint32_t)kMinPunish, true, 5 },
        };
        for (const T& t : ts) {
            if (!fires(t.a, ml, t.b, mp, t.min)) continue;
            const bool up = rate(t.a) > rate(t.b), better = up == t.higher_better;
            if (!better) continue;   // a dip is covered by the best-matches rules; the trend line praises progress
            Advice x = make(1300 + t.id, kCoach, kActNone, t.stat, t.a, ml, t.b, mp, "last", "before");
            char h[320];
            std::snprintf(h, sizeof h, "%s: %s to %s in your last %d matches (%s), %s before", t.lead, up ? "up" : "down", pct(rate(t.a)).c_str(), ml,
                          ofs(t.a.n, t.a.d).c_str(), pct(rate(t.b)).c_str());
            x.headline = std::string(h).substr(0, 90);
            std::snprintf(h, sizeof h, "%s: %s in your last %d matches (%s), %s in the %d matches before them (%s).", t.lead, pct(rate(t.a)).c_str(), ml,
                          ofs(t.a.n, t.a.d).c_str(), pct(rate(t.b)).c_str(), mp, ofs(t.b.n, t.b.d).c_str());
            x.why = h;
            x.action_word = "Line only: keep it going";
            x.impact = 0.02 * std::fabs(rate(t.a) - rate(t.b));
            out->push_back(x);
        }
        // repetition rising (Variety +1, a line for you)
        if (rate(l.repeat) > rate(p.repeat) && fires(l.repeat, ml, p.repeat, mp, kMinEvents)) {
            Advice x = make(45, kGhost, kActSlider, "repeat", l.repeat, ml, p.repeat, mp, "last", "before");
            char h[320];
            std::snprintf(h, sizeof h, "Repeats: %s of your attacks repeated the last one (%s), %s before", pct(rate(l.repeat)).c_str(), ofs(l.repeat.n, l.repeat.d).c_str(),
                          pct(rate(p.repeat)).c_str());
            x.headline = std::string(h).substr(0, 90);
            std::snprintf(h, sizeof h, "You repeat attacks more lately: %s of your attack starts in your last %d matches repeated the one before in the same range (%s); "
                          "%s in the %d matches before (%s). Longest run: %u.", pct(rate(l.repeat)).c_str(), ml, ofs(l.repeat.n, l.repeat.d).c_str(),
                          pct(rate(p.repeat)).c_str(), mp, ofs(p.repeat.n, p.repeat.d).c_str(), l.longest);
            x.why = h;
            x.slider = kVar; x.step = 1; x.ghost_word = ghost_word(kVar, 1); x.action_word = x.ghost_word;
            x.impact = c.per(l.dmg_taken, ml) * 0.2 * (rate(l.repeat) - rate(p.repeat));
            out->push_back(x);
        }
    }
}

// matchups: the opponent who hit you first in the largest share of exchanges (5+ matches), against all the other opponents
inline void matchups(const Ctx& c, std::vector<Matchup>* mu, std::vector<Advice>* out)
{
    std::map<int, std::vector<const jgs::MatchLine*>> by;
    for (const jgs::MatchLine* l : c.all) if (l->opponent >= 0) by[l->opponent].push_back(l);
    for (auto& kv : by) {
        Matchup m; m.opponent = kv.first;
        for (const jgs::MatchLine* l : kv.second) { m.matches++; m.dealt += l->s.dmg_dealt; m.taken += l->s.dmg_taken; }
        mu->push_back(m);
    }
    if (by.size() < 2) return;
    int worst = -1, wb = 0; double wr = -1; jgs::Counter wa, wo; int wma = 0, wmo = 0;
    for (auto& kv : by) {
        if ((int)kv.second.size() < kMinMatches) continue;
        std::vector<const jgs::MatchLine*> rest;
        for (const jgs::MatchLine* l : c.all) if (l->opponent != kv.first) rest.push_back(l);
        const Side s = pool(kv.second), r = pool(rest);
        for (int bd = 0; bd < 3; bd++) {
            uint32_t lost = 0, rl = 0;
            for (int k = 0; k < 16; k++) { lost += s.s.runs_spot[bd][k]; rl += r.s.runs_spot[bd][k]; }
            const jgs::Counter ca{ lost, lost + s.s.openings_band[bd] }, co{ rl, rl + r.s.openings_band[bd] };
            if (rate(ca) <= rate(co) || !fires(ca, s.m, co, r.m, kMinEvents)) continue;
            const double g = rate(ca) - rate(co);
            if (g > wr) { wr = g; worst = kv.first; wb = bd; wa = ca; wo = co; wma = s.m; wmo = r.m; }
        }
    }
    if (worst < 0) return;
    Advice x = make(200 + worst, kCoach, kActDrill, "matchup", wa, wma, wo, wmo, "opponent", "others");
    const std::string n = char_name(worst);
    char h[320];
    std::snprintf(h, sizeof h, "Against %s: hit first in %s of %s-range exchanges (%d matches), %s vs others", n.c_str(), pct(rate(wa)).c_str(), band_low(wb), wma,
                  pct(rate(wo)).c_str());
    if (std::strlen(h) > 90)   // a long fighter name: the short form keeps both numbers and the sample size
        std::snprintf(h, sizeof h, "vs %s: hit first in %s of %s-range exchanges (%d matches), others %s", n.c_str(), pct(rate(wa)).c_str(), band_low(wb), wma,
                      pct(rate(wo)).c_str());
    x.headline = std::string(h).substr(0, 90);
    std::snprintf(h, sizeof h, "Against %s you got hit first in %s of the exchanges at %s range (%s, %d matches). Against your other opponents: %s (%s, %d matches).", n.c_str(),
                  pct(rate(wa)).c_str(), band_low(wb), ofs(wa.n, wa.d).c_str(), wma, pct(rate(wo)).c_str(), ofs(wo.n, wo.d).c_str(), wmo);
    x.why = h;
    x.drill_band = wb; x.drill_goal = kGoalWinExchange; x.drill_opponent = worst;
    x.action_word = std::string("Practice: ") + band_low(wb) + " range vs " + n.substr(0, 20);
    const Side s = pool(by[worst]);
    x.impact = c.per(s.s.dmg_taken, s.m) * wr;
    out->push_back(x);
}

// "Not enough data yet" for the main stats
inline void waiting(const Ctx& c, std::vector<Waiting>* out)
{
    const int n = (int)c.all.size();
    if (n < kMinMatches) {
        Waiting w{ "matches", (uint32_t)n, (uint32_t)kMinMatches, kMinMatches - n, "" };
        char b[120]; std::snprintf(b, sizeof b, "Not enough data yet: %d of %d matches", n, kMinMatches);
        w.text = b; out->push_back(w);
        return;
    }
    if (!c.comp) {   // owner ruling: say how many more matches, never how many were won or lost
        const int nw = c.B.m, nl = c.A.m;
        const int need = std::max(kMinMatches - nw, kMinMatches - nl);   // still missing on the thinner side, if winning / losing more is all it takes
        const int more = std::max(1, std::min(need > 0 ? need : 4 * kMinMatches - n, 4 * kMinMatches - n));
        Waiting w{ "best", (uint32_t)n, (uint32_t)(4 * kMinMatches), more, "" };
        char b[160]; std::snprintf(b, sizeof b, "Not enough matches yet to compare your good and bad games: about %d more", more);
        w.text = b; out->push_back(w);
        return;
    }
    struct S { const char* stat; const char* noun; jgs::Counter a, b; int ma, mb; uint32_t need; bool b_quarter; };
    const jgs::MatchStats &a = c.A.s, &b = c.B.s;
    const bool q = !std::strcmp(c.sb, "best");
    const S ss[] = {
        { "guard_close", "close-range attacks", a.guard_band[0], b.guard_band[0], c.A.m, c.B.m, (uint32_t)kMinEvents, q },
        { "guard_mid", "mid-range attacks", a.guard_band[1], b.guard_band[1], c.A.m, c.B.m, (uint32_t)kMinEvents, q },
        { "guard_far", "far-range attacks", a.guard_band[2], b.guard_band[2], c.A.m, c.B.m, (uint32_t)kMinEvents, q },
        { "cont", "hits", a.cont, b.cont, c.A.m, c.B.m, (uint32_t)kMinCont, q },
        { "punished", "attacks of yours", a.punished, b.punished, c.A.m, c.B.m, (uint32_t)kMinPunish, q },
        { "pun_given", "missed attacks up close", a.pun_given, b.pun_given, c.A.m, c.B.m, (uint32_t)kMinPunish, q },
        { "wake", "wake-ups", jgs::Counter{ c.A20.s.wake_hit, c.A20.s.wake }, jgs::Counter{ c.B20.s.wake_hit, c.B20.s.wake }, c.A20.m, c.B20.m, (uint32_t)kMinPunish, q },
    };
    for (const S& s : ss) {
        const bool a_short = s.a.d < s.need, b_short = s.b.d < s.need;
        if (!a_short && !b_short) continue;
        if (s.a.d == 0 && s.b.d == 0) continue;   // never seen at all (no knockdowns yet, or no move map): nothing to estimate
        const jgs::Counter& sh = a_short && (!b_short || s.a.d <= s.b.d) ? s.a : s.b;
        const int m = &sh == &s.a ? s.ma : s.mb;
        const double per = m ? (double)sh.d / m : 0;
        int more = per > 0 ? (int)std::ceil((s.need - sh.d) / per) : -1;
        if (more >= 0 && &sh == &s.b && s.b_quarter) more *= 4;   // a quarter of new matches reach the best side
        Waiting w{ s.stat, sh.d, s.need, more, "" };
        char t[200];
        if (more > 0) std::snprintf(t, sizeof t, "Not enough data yet: %u of %u %s seen (about %d more match%s)", sh.d, s.need, s.noun, more, more == 1 ? "" : "es");
        else std::snprintf(t, sizeof t, "Not enough data yet: %u of %u %s seen", sh.d, s.need, s.noun);
        w.text = t;
        out->push_back(w);
    }
}
}  // namespace detail

// The player's measured numbers ("Like me") and a preset's expected numbers (each slider step x1.4, capped at 95 %): the presets' help
// lines say what a preset changes for THIS player. steps: from jgp::preset_steps (lane 3) or Result::my_best_steps.
struct Measured { jgs::Counter attack, guard, cont, punished, close_s, far_special; int matches = 0; };
inline Measured measure(const jgs::StatsFile& f, int character)
{
    Measured m;
    for (const jgs::MatchLine& l : f.lines) {
        if (character >= 0 && l.character != character) continue;
        m.matches++;
        jgs::add(m.attack, l.s.attack); jgs::add(m.guard, guard_all(l.s)); jgs::add(m.cont, l.s.cont); jgs::add(m.punished, l.s.punished);
        jgs::add(m.far_special, l.s.far_special);
        const jgs::Counter t = close_time(l.s); m.close_s.n += t.n / 30; m.close_s.d += t.d / 30;
    }
    return m;
}
inline std::string preset_line(const Measured& m, const int steps_[kSliders])
{
    struct L { const char* w; const jgs::Counter* c; int s; };
    const L ls[] = { { "attacks", &m.attack, kAggr }, { "guard when attacked", &m.guard, kDef }, { "attack on after a hit", &m.cont, kCmbCont },
                     { "hit back after attacking", &m.punished, kRisk }, { "time up close", &m.close_s, kRange } };
    std::string s;
    for (const L& l : ls) {
        if (l.c->d < 30) continue;
        const double p = rate(*l.c);
        const int st = steps_ ? steps_[l.s] : 0;
        if (!s.empty()) s += ", ";
        s += std::string(l.w) + " " + pct(p);
        if (st) { const double q = std::min(0.95, p * std::pow(kStep, st)); s += " -> about " + pct(q); }
    }
    return s.empty() ? std::string("Not enough data yet: like you, as recorded") : s;
}

// The rows of the stats table for one character (Why? cards, the Workshop)
namespace detail {
inline void stat_rows(const Ctx& c, std::vector<StatRow>* out)
{
    struct R { const char* stat; const char* label; jgs::Counter (*get)(const jgs::MatchStats&); };
    static const R rs[] = {
        { "guard_close", "Guard when attacked, close", [](const jgs::MatchStats& s) { return s.guard_band[0]; } },
        { "guard_mid", "Guard when attacked, mid", [](const jgs::MatchStats& s) { return s.guard_band[1]; } },
        { "guard_far", "Guard when attacked, far", [](const jgs::MatchStats& s) { return s.guard_band[2]; } },
        { "punished", "Hit back after your attack", [](const jgs::MatchStats& s) { return s.punished; } },
        { "pun_given", "Punished their misses", [](const jgs::MatchStats& s) { return s.pun_given; } },
        { "cont", "Attacked on after a hit", [](const jgs::MatchStats& s) { return s.cont; } },
        { "repeat", "Repeated your last attack", [](const jgs::MatchStats& s) { return s.repeat; } },
        { "attack", "Attacks among your actions", [](const jgs::MatchStats& s) { return s.attack; } },
        { "far_special", "Specials at far range", [](const jgs::MatchStats& s) { return s.far_special; } },
        { "air", "Time in the air", [](const jgs::MatchStats& s) { return s.air; } },
        { "close_time", "Time at close range", [](const jgs::MatchStats& s) { return close_time(s); } },
        { "toward", "Moves toward the opponent", [](const jgs::MatchStats& s) { return jgs::Counter{ s.toward, s.toward + s.away }; } },
        { "wake", "Hit again within 3 s of getting up", [](const jgs::MatchStats& s) { return jgs::Counter{ s.wake_hit, s.wake }; } },
        { "edge", "Hit runs near a wall", [](const jgs::MatchStats& s) { return jgs::Counter{ s.edge_runs, s.edge_runs + s.open_runs }; } },
    };
    for (const R& r : rs) {
        StatRow x{ r.stat, r.label, r.get(c.A.s), r.get(c.B.s), r.get(c.All.s), c.A.m, c.B.m, c.All.m };
        out->push_back(x);
    }
}
}  // namespace detail

// Options beyond the frozen call (all default to the design's numbers)
// simple_only (the first version, design 13.S): only the three Simple sliders (Aggression, Defence, Combos) are offered; an advice whose
// only action is another slider is left out, and a drill advice drops its non-Simple ghost step.
struct Options { int top = kTop; bool simple_only = true; };
inline bool simple_slider(int s) { return s == kAggr || s == kDef || s == kCmbCont; }

inline Result advise(const jgs::StatsFile& f, int character, const jgh::Ghost* own_ghost, const std::vector<uint32_t>& rejected_ids, const Options& o)
{
    Result r;
    detail::Ctx c;
    for (const jgs::MatchLine& l : f.lines) if (character < 0 || l.character == character) c.all.push_back(&l);
    const int n = (int)c.all.size();
    r.matches = n;
    uint32_t hp = 0; for (const jgs::MatchLine* l : c.all) hp = std::max(hp, l->s.hp_max);
    c.H = hp ? (double)hp : 400000.0;
    c.All = pool(c.all);
    auto last = [&](int k) { return std::vector<const jgs::MatchLine*>(c.all.end() - std::min(k, n), c.all.end()); };
    // best: the top quarter by score (ties: the later match first), when it holds 5+ matches; else won against lost (counts never shown)
    std::vector<int> idx(n); for (int i = 0; i < n; i++) idx[i] = i;
    std::stable_sort(idx.begin(), idx.end(), [&](int x, int y) { return c.all[x]->score != c.all[y]->score ? c.all[x]->score > c.all[y]->score : x > y; });
    const int q = (n + 3) / 4;
    std::vector<const jgs::MatchLine*> best, wins, losses;
    { std::vector<int> bi(idx.begin(), idx.begin() + q); std::sort(bi.begin(), bi.end()); for (int i : bi) best.push_back(c.all[i]); }
    for (const jgs::MatchLine* l : c.all) { if (l->result == jgs::kWin) wins.push_back(l); else if (l->result == jgs::kLoss) losses.push_back(l); }
    if (q >= kMinMatches) {
        c.A = pool(last(kRecent)); c.B = pool(best); c.A20 = pool(last(kRecentSlow)); c.B20 = c.B; c.comp = true; c.sa = "last"; c.sb = "best";
    } else {
        c.A = pool(losses); c.B = pool(wins); c.A20 = c.A; c.B20 = c.B; c.sa = "tougher"; c.sb = "stronger";   // the lost / won pools; the visible tags never say won / lost (owner 2026-11-30)
        c.comp = c.A.m >= kMinMatches && c.B.m >= kMinMatches;
    }
    r.side_b = c.sb; r.m_b = !std::strcmp(c.sb, "best") ? c.B.m : -1;
    if (n >= 2 * kMinMatches) {
        const int w = std::min(kRecent, n / 2);
        c.Tlast = pool(last(w));
        c.Tprev = pool(std::vector<const jgs::MatchLine*>(c.all.end() - 2 * w, c.all.end() - w));
        c.trend = true;
    }
    std::vector<Advice> cand;
    detail::rules(c, own_ghost, &cand);
    detail::matchups(c, &r.matchups, &cand);
    detail::waiting(c, &r.waiting);
    detail::stat_rows(c, &r.stats);
    // ranking: impact, then id; one per stat; rejected ids left out
    std::stable_sort(cand.begin(), cand.end(), [](const Advice& x, const Advice& y) { return x.impact != y.impact ? x.impact > y.impact : x.id < y.id; });
    std::vector<std::string> seen;
    for (Advice& a : cand) {
        if (o.simple_only && (a.id == 33 || a.id == 43)) continue;   // 43: the support button may be remapped (L1 = guard for some players): counted, not advised in v1   // review L1-2: wake-up drills are not in the first version (13.S); the stat stays in Result::stats
        if (o.simple_only && a.slider >= 0 && !simple_slider(a.slider)) {
            if (a.act == kActSlider) continue;
            a.slider = -1; a.step = 0; a.ghost_word.clear();
        }
        if (std::find(rejected_ids.begin(), rejected_ids.end(), (uint32_t)a.id) != rejected_ids.end()) continue;
        if (std::find(seen.begin(), seen.end(), std::string(a.ev.stat)) != seen.end()) continue;
        seen.push_back(a.ev.stat);
        r.all.push_back(a);
        if ((int)r.top.size() < o.top) r.top.push_back(a);
    }
    // "My best": best matches (the top quarter, 5+ counted matches) against all, per slider
    if (n >= kMinMatches) {
        r.my_best_ok = true;
        const Side B = pool(best);
        const jgs::MatchStats &b = B.s, &a = c.All.s;
        auto st = [&](const jgs::Counter& cb, const jgs::Counter& ca, uint32_t min) { return cb.d >= min && ca.d >= min ? steps(rate(cb), rate(ca)) : 0; };
        r.my_best_steps[kAggr] = st(b.attack, a.attack, kMinEvents);
        r.my_best_steps[kDef] = st(guard_all(b), guard_all(a), kMinEvents);
        r.my_best_steps[kCmbCont] = r.my_best_steps[kCmbLen] = st(b.cont, a.cont, kMinCont);
        r.my_best_steps[kRisk] = st(b.punished, a.punished, kMinPunish);
        const jgs::Counter tb = close_time(b), ta = close_time(a);
        r.my_best_steps[kRange] = st(jgs::Counter{ tb.n / 30, tb.d / 30 }, jgs::Counter{ ta.n / 30, ta.d / 30 }, kMinEvents);
    }
    return r;
}
inline Result advise(const jgs::StatsFile& f, int character, const jgh::Ghost* own_ghost, const std::vector<uint32_t>& rejected_ids)
{
    return advise(f, character, own_ghost, rejected_ids, Options());
}

// Plain text of a Result (logs and the host test's golden checks): one advice or waiting line each
inline std::string to_text(const Result& r)
{
    std::string s;
    char b[64];
    if (r.m_b >= 0) std::snprintf(b, sizeof b, "matches %d, compare with the %d best\n", r.matches, r.m_b);
    else std::snprintf(b, sizeof b, "matches %d, compare %s\n", r.matches, r.side_b[0] ? "good and bad games" : "-");
    s += b;
    for (const Advice& a : r.top) {
        std::snprintf(b, sizeof b, "[%d k%d a%d] ", a.id, (int)a.kind, (int)a.act); s += b;
        s += a.headline + " | " + a.action_word + (a.ghost_word.empty() ? "" : " | " + a.ghost_word) + "\n  " + a.why + "\n";
    }
    for (const Waiting& w : r.waiting) s += "(" + std::string(w.stat) + ") " + w.text + "\n";
    if (r.my_best_ok) {
        s += "my best:";
        for (int i = 0; i < kSliders; i++) { std::snprintf(b, sizeof b, " %s %+d", slider_name(i), r.my_best_steps[i]); s += b; }
        s += "\n";
    }
    return s;
}

}  // namespace jga
