// jsp_ghost_drill.h -- ENHANCEMENT (offline only, off until used): ghost creative control, lane 4 (GHOST_CREATIVE_CONTROL_DESIGN.md
// sections 6 and L.2). Player-made drills, the pure part: the drill spec (the situation picker's fields), its file ghost_drills.txt, the
// share code, the situation filter it hands the Policy, the drill an advice line asks for, and the exchange tracker that scores a drill.
// Pure: no game or runtime calls, so installer/tools/ghost_drill_test.cpp runs it on the host. The glue is feat_ghost_training.cpp.
//
// FIRST VERSION (owner ruling 13.S, "yes first version with notes about what the next version will have"): the game uses from_advice()
// (the one-press drill of an Advice line: its range band picks the placement gt0's "Practice this" already does) and the spec's words.
// The rest of this header is finished and host-tested but not wired yet. NEXT VERSION: the situation picker (6.1) writes every field
// below, filter_of() feeds Policy::set_filter ("only what it does here"), Exchange resets after each exchange and scores the goal,
// DrillFile keeps the saved drills and their best score, drill codes (local paste only), and "Replay this exact moment" (6.2).
//
// The fields (6.1), in the picker's words:
//   band          0 Point blank, 1 Close, 2 Mid range, 3 Far (the lookup's D bands 0, 1, 2-3, 4-5)
//   height        0 Level (no wait), 1 Ghost above, 2 Ghost below (the exchange counts only when the height band matched at its start)
//   your_state    0xF Any, or a jgh class: kLight / kHeavy / kSpecial = attacking (any of the three, lane 1's convention), kGuard,
//                 kNeutral (standing), kMove, kAir; checked kBack ticks before an exchange starts (as jgt::MatchLog)
//   ghost_choices 0 Everything, 1 Only what it does here (the D3 band and your state), 2 One move family (`family`, jgh::family_id)
//   corner        near a wall (a spot the glue keeps per stage)
//   hp_you, hp_ghost  percent of the full bar (1-100), or kAsInMatch (-1: not written)
//   gauge         Victory gauge 0 Empty, 1 Half, 2 Full;  stamina 100 Full or 25 Low (percent);  supports 1 Ready, 0 Normal cooldown
//   reset         0 after each exchange, 1 every 10 s, 2 never
//   goal          jga::Goal: 0 Don't get hit, 1 Land a hit, 2 Win the exchange, 3 Keep attacking after a hit (continue the combo)
//   best_won / best_of   the best run of this drill ("Best: 4 of 5")
// Every word is ASCII (the game font SpFt).
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "jsp_ghost_core.h"
#include "jsp_ghost_advice.h"   // lane 1: jga::Advice, jga::Goal
#include "jsp_ghost_gt.h"       // gt0: jgt::Think (the preview)
#include "jsp_unit_names.h"
#if defined(__has_include)
#if __has_include("jsp_ghost_tune.h")
#include "jsp_ghost_tune.h"      // lane 2: jgh::Filter
#define JGD_HAVE_TUNE 1
#endif
#endif

namespace jgd {

enum Band : int { kPointBlank = 0, kClose = 1, kMid = 2, kFar = 3, kBands = 4 };
enum Height : int { kLevel = 0, kGhostAbove = 1, kGhostBelow = 2 };
enum Choices : int { kChoicesAll = 0, kChoicesHere = 1, kChoicesFamily = 2 };
enum Reset : int { kResetExchange = 0, kReset10s = 1, kResetNever = 2 };
enum Gauge : int { kGaugeEmpty = 0, kGaugeHalf = 1, kGaugeFull = 2 };
inline constexpr int kStateAny = 0xF, kAsInMatch = -1, kStaminaLow = 25;
inline constexpr size_t kNameMax = 24, kMaxDrills = 200, kMaxExtra = 512;
inline constexpr int kQuietEnd = 30;          // an exchange ends after 30 ticks with neither side hit (6.1)
inline constexpr int kBack = 8;               // your state is read 8 ticks before the exchange starts (jgt::kBack)
inline constexpr int kTicks10s = 300;         // reset "every 10 s" (30 ticks a second, the recorder's rate)
inline constexpr int32_t kGaugeFullValue = 7500;   // feat_training_opts.cpp: a full Victory gauge (ASSUMPTION there: the highest seen)

struct DrillSpec {
    std::string name, ghost_id; int character = -1, band = 1, height = 0, your_state = 0xF, ghost_choices = 0;   // 0 all, 1 only here, 2 one family
    uint32_t family = 0; bool corner = false; int hp_you = 100, hp_ghost = 100, gauge = 0, stamina = 100, supports = 1;
    int reset = 0, goal = 0; int best_won = 0, best_of = 0;
    // additive (L.5, lane 4): unknown key=value tokens of its ghost_drills.txt line, kept as they were (tab separated)
    std::string extra;
};

// ---- the fields' words and ranges -------------------------------------------------------------------------------------------------------
inline const char* band_name(int b) { return b == kPointBlank ? "Point blank" : b == kClose ? "Close" : b == kMid ? "Mid range" : b == kFar ? "Far" : "Any range"; }
inline const char* height_name(int h) { return h == kGhostAbove ? "Ghost above" : h == kGhostBelow ? "Ghost below" : "Level"; }
inline bool attack_cls(int c) { return c == jgh::kLight || c == jgh::kHeavy || c == jgh::kSpecial; }
inline const char* state_name(int s)
{
    if (attack_cls(s)) return "Attacking";
    switch (s) {
    case jgh::kGuard: return "Guarding";
    case jgh::kNeutral: return "Standing";
    case jgh::kMove: return "Moving";
    case jgh::kAir: return "In the air";
    default: return "Any";
    }
}
inline const char* choices_name(int c) { return c == kChoicesHere ? "Only what it does here" : c == kChoicesFamily ? "One move family" : "Everything"; }
inline const char* reset_name(int r) { return r == kReset10s ? "Every 10 s" : r == kResetNever ? "Never" : "Each exchange"; }
inline const char* gauge_name(int g) { return g == kGaugeFull ? "Full" : g == kGaugeHalf ? "Half" : "Empty"; }
inline const char* goal_name(int g)
{
    return g == jga::kGoalLandHit ? "Land a hit" : g == jga::kGoalWinExchange ? "Win the exchange" : g == jga::kGoalContinue ? "Keep attacking after a hit" : "Don't get hit";
}
inline std::string hp_name(int p) { if (p == kAsInMatch) return "As in the match"; return std::to_string(p) + " %"; }
inline bool state_ok(int s) { return s == kStateAny || (s >= jgh::kNeutral && s <= jgh::kGuard); }
// the situation's band in the lookup's D3 (close / mid / far) and the D bands it covers
inline int d3_of_band(int b) { return b <= kClose ? 0 : b == kMid ? 1 : 2; }
inline int band_of_d(int d) { return d <= 0 ? kPointBlank : d == 1 ? kClose : d <= 3 ? kMid : kFar; }
inline bool d_in_band(int d, int b) { return d != jgh::kU && band_of_d(d) == b; }
// gt0's placement (train_opt_reset: 3 the CPU comes to Player 1, 1 the start positions): the first version's distance setup
inline int place_kind(int b) { return b <= kClose ? 3 : 1; }
inline int32_t gauge_value(int g) { return g == kGaugeFull ? kGaugeFullValue : g == kGaugeHalf ? kGaugeFullValue / 2 : 0; }
// your state now matches the drill's (attacking = any attack class)
inline bool state_matches(int want, int cls)
{
    if (want == kStateAny) return true;
    if (attack_cls(want)) return attack_cls(cls);
    return want == cls;
}
// the height band (jgh::features fH, from the ghost's side: 0 the player is lower = the ghost above, 2 the ghost below)
inline bool height_matches(int want, int fh) { return want == kLevel || (want == kGhostAbove && fh == 0) || (want == kGhostBelow && fh == 2); }

inline int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
// every field into its range (a hand-edited file or a pasted code can never set up an impossible drill)
inline void clamp(DrillSpec* d)
{
    d->band = clampi(d->band, 0, kBands - 1); d->height = clampi(d->height, 0, 2);
    if (!state_ok(d->your_state)) d->your_state = kStateAny;
    d->ghost_choices = clampi(d->ghost_choices, 0, 2);
    if (d->ghost_choices == kChoicesFamily && !d->family) d->ghost_choices = kChoicesAll;
    if (d->ghost_choices != kChoicesFamily) d->family = 0;
    for (int* p : { &d->hp_you, &d->hp_ghost }) if (*p != kAsInMatch) *p = clampi(*p, 1, 100);
    d->gauge = clampi(d->gauge, 0, 2); d->stamina = clampi(d->stamina, 1, 100); d->supports = d->supports ? 1 : 0;
    d->reset = clampi(d->reset, 0, 2); d->goal = clampi(d->goal, 0, 3);
    d->best_of = clampi(d->best_of, 0, 9999); d->best_won = clampi(d->best_won, 0, d->best_of);
    if (d->character < -1 || d->character > 999) d->character = -1;
}
inline bool name_ok(const std::string& n)
{
    if (n.empty() || n.size() > kNameMax || n.front() == ' ' || n.back() == ' ') return false;
    for (char c : n) if ((unsigned char)c < 0x20 || (unsigned char)c > 0x7E || c == '\t') return false;
    return true;
}
inline bool hex_id_ok(const std::string& h)
{
    if (h.empty() || h.size() > 64 || (h.size() & 1)) return false;
    for (char c : h) if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    return true;
}
inline std::string fighter(int ch) { const char* n = ch >= 0 ? jnames::fighter_name(ch) : nullptr; return n ? std::string(n) : std::string(); }

// The name Suggest fills in (6.3): words from the situation, at most 24 letters ("Close guard vs Goku")
inline std::string suggest_name(const DrillSpec& d)
{
    const char* what = d.goal == jga::kGoalNoHit ? (d.your_state == jgh::kGuard || d.your_state == kStateAny ? "guard" : "defence")
                     : d.goal == jga::kGoalLandHit ? (attack_cls(d.your_state) ? "punish" : "hit")
                     : d.goal == jga::kGoalWinExchange ? "exchange" : "combo";
    std::string s = std::string(d.corner ? "Wall" : band_name(d.band)) + " " + what;
    if (s.rfind("Mid range ", 0) == 0) s = "Mid " + s.substr(10);
    if (s.rfind("Point blank ", 0) == 0) s = "Close " + s.substr(12);
    const std::string vs = fighter(d.character);
    if (!vs.empty() && s.size() + 4 + vs.size() <= kNameMax) s += " vs " + vs;
    else if (!vs.empty() && s.size() + 4 < kNameMax) s += " vs " + vs.substr(0, kNameMax - s.size() - 4);
    while (!s.empty() && s.back() == ' ') s.pop_back();
    return s.substr(0, kNameMax);
}
// The drill in a line (the help bar and the in-fight banner, under 90 letters): "Close, you attacking, near a wall. Goal: Land a hit"
inline std::string words(const DrillSpec& d)
{
    std::string s = band_name(d.band);
    if (d.your_state != kStateAny) { std::string st = state_name(d.your_state); st[0] = char(st[0] + 32); s += ", you " + st; }
    if (d.height != kLevel) { std::string h = height_name(d.height); h[0] = char(h[0] + 32); s += ", " + h; }
    if (d.corner) s += ", near a wall";
    const std::string vs = fighter(d.character);
    if (!vs.empty()) s += ", vs " + vs;
    s += ". Goal: "; s += goal_name(d.goal);
    return s.substr(0, 90);
}
inline std::string best_text(const DrillSpec& d)
{
    if (d.best_of <= 0) return "No runs yet";
    char b[40]; std::snprintf(b, sizeof b, "Best: %d of %d", d.best_won, d.best_of); return b;
}
// a finished run of `of` exchanges with `won` goals met: kept when it is the better rate (more exchanges on a tie); true = a new best
inline bool record_run(DrillSpec* d, int won, int of)
{
    if (of <= 0 || won < 0 || won > of) return false;
    const bool better = d->best_of <= 0 || (int64_t)won * d->best_of > (int64_t)d->best_won * of || ((int64_t)won * d->best_of == (int64_t)d->best_won * of && of > d->best_of);
    if (better) { d->best_won = won; d->best_of = of; }
    return better;
}

// ---- from an Advice line (lane 1, 7.3): the one-press drill of the after-match panel (FIRST VERSION) ----------------------------------------
// The advice names the range band (0 close, 1 mid, 2 far: jgs::band_of), what you were doing (a jgh class, kLight = attacking), the goal,
// a wall and the opponent character; character: the ghost's fighter now (used when the advice names none).
inline DrillSpec from_advice(const jga::Advice& a, int character)
{
    DrillSpec d;
    d.character = a.drill_opponent >= 0 ? a.drill_opponent : character;
    d.band = a.drill_band < 0 ? kClose : a.drill_band == 0 ? kClose : a.drill_band == 1 ? kMid : kFar;
    d.your_state = state_ok(a.drill_doing) ? a.drill_doing : kStateAny;
    if (d.your_state == jgh::kHit || d.your_state == jgh::kU) d.your_state = kStateAny;   // "already being hit" is not a state to start from
    d.goal = a.drill_goal >= 0 && a.drill_goal <= 3 ? a.drill_goal : jga::kGoalNoHit;
    d.corner = a.drill_corner;
    // punished after your attacks: the ghost answers only from what it does at that range while you attack (7.3, next version's filter)
    if (a.ev.stat && !std::strcmp(a.ev.stat, "punished")) d.ghost_choices = kChoicesHere;
    d.reset = kResetExchange;
    clamp(&d);
    d.name = suggest_name(d);
    return d;
}

#ifdef JGD_HAVE_TUNE
// ---- the situation filter (lane 2's Policy::set_filter; NEXT VERSION wires it) ---------------------------------------------------------------
// Only here: the keys of this D3 band and this player class (any attack = lane 2's kOppAttacking); one family: that family anywhere.
inline constexpr uint8_t kFilterAttacking = 8;   // jsp_ghost_tune.h kOppAttacking (lane 2): the opponent in any attack class
inline jgh::Filter filter_of(const DrillSpec& d)
{
    jgh::Filter f;
    if (d.ghost_choices == kChoicesHere) {
        f.on = true; f.d3 = (uint8_t)d3_of_band(d.band);
        f.opp_cls = d.your_state == kStateAny ? (uint8_t)0xF : attack_cls(d.your_state) ? kFilterAttacking : (uint8_t)d.your_state;
    } else if (d.ghost_choices == kChoicesFamily && d.family) {
        f.on = true; f.only_family = d.family;
    }
    return f;
}

// ---- "What would my ghost do here?" with the edits (8): the same ladder entry as the plain answer, each choice's count times lane 2's
// tune_weight (the one function the Policy multiplies in, so the preview = the policy). FIRST VERSION: the live situation only.
inline jgt::Think edited_think(const jgt::Think& plain, const jgh::Ghost& g, const jgh::Ghost* house, const jgh::Tune& t)
{
    if (!plain.ok || !t.on) return plain;
    const jgh::Ghost& src = plain.house && house ? *house : g;
    const jgh::KeyEnt* e = src.find(plain.level, plain.key);
    if (!e) return plain;
    jgt::Think o = plain; o.n = 0;
    const int dband = plain.f[jgh::fD];   // the D feature (0..5, kU unknown), as the Policy passes it
    const int prev = plain.f[jgh::fC] == jgh::kU ? -1 : plain.f[jgh::fC];
    struct W { jgt::Reply r; double w; };
    std::vector<W> all; double sum = 0;
    for (unsigned j = 0; j < e->n; j++) {
        const jgh::Choice& c = src.choi[e->first + j];
        if (c.action >= src.act.size()) continue;
        const jgh::Action& a = src.act[c.action];
        const double w = c.count * jgh::tune_weight(t, src, a, dband, plain.f[jgh::fO], prev, false);
        jgt::Reply r; r.action = c.action; r.count = c.count; r.cls = a.cls; r.dir = jgt::main_dir(a); jgt::describe(a, &r);
        all.push_back(W{ r, w }); sum += w;
    }
    if (sum <= 0) { o.ok = false; return o; }   // every reply banned here: the house ghost or the CPU would answer
    std::stable_sort(all.begin(), all.end(), [](const W& a, const W& b) { return a.w > b.w; });
    for (size_t i = 0; i < all.size() && o.n < 3; i++) { all[i].r.share = all[i].w / sum; o.r[o.n++] = all[i].r; }
    return o;
}
#endif

// ---- ghost_drills.txt (6.3): "# jgdrills 1", then one drill a line, tab-separated key=value; unknown keys and lines kept ----------------
namespace detail {
inline bool inum(const std::string& s, int lo, int hi, int* v)
{
    if (s.empty() || s.size() > 6) return false;
    size_t i = 0; bool neg = false; if (s[0] == '-') { neg = true; i = 1; if (s.size() == 1) return false; }
    int n = 0; for (; i < s.size(); i++) { if (s[i] < '0' || s[i] > '9') return false; n = n * 10 + (s[i] - '0'); }
    if (neg) n = -n;
    if (n < lo || n > hi) return false;
    *v = n; return true;
}
inline bool hex32(const std::string& s, uint32_t* v)
{
    if (s.empty() || s.size() > 8) return false;
    uint32_t n = 0;
    for (char c : s) { const int x = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; if (x < 0) return false; n = n * 16 + (uint32_t)x; }
    *v = n; return true;
}
inline std::vector<std::string> split_tabs(const std::string& l)
{
    std::vector<std::string> f; std::string cur;
    for (char c : l) { if (c == '\t') { f.push_back(cur); cur.clear(); } else cur += c; }
    f.push_back(cur);
    return f;
}
}  // namespace detail

inline std::string save_line(const DrillSpec& d)
{
    char b[400];
    std::snprintf(b, sizeof b, "name=%s\tchar=%d\tband=%d\theight=%d\tstate=%d\tchoices=%d\tfamily=%08x\tcorner=%d\thp_you=%d\thp_ghost=%d\tgauge=%d\tstamina=%d\tsupports=%d\treset=%d\tgoal=%d\tbest=%d/%d",
                  d.name.c_str(), d.character, d.band, d.height, d.your_state, d.ghost_choices, d.family, d.corner ? 1 : 0, d.hp_you, d.hp_ghost, d.gauge,
                  d.stamina, d.supports, d.reset, d.goal, d.best_won, d.best_of);
    std::string s = b;
    if (!d.ghost_id.empty()) s += "\tghost=" + d.ghost_id;
    if (!d.extra.empty()) s += "\t" + d.extra;
    return s;
}
// false: not a drill line (no valid name); a bad value of a known key drops that key (the field keeps its default)
inline bool parse_line(const std::string& line, DrillSpec* out)
{
    DrillSpec d; bool named = false;
    for (const std::string& tok : detail::split_tabs(line)) {
        if (tok.empty()) continue;
        const size_t eq = tok.find('=');
        if (eq == std::string::npos || eq == 0) continue;
        const std::string k = tok.substr(0, eq), v = tok.substr(eq + 1);
        int n = 0;
        if (k == "name") { if (name_ok(v)) { d.name = v; named = true; } }
        else if (k == "ghost") { if (hex_id_ok(v)) d.ghost_id = v; }
        else if (k == "char") { if (detail::inum(v, -1, 999, &n)) d.character = n; }
        else if (k == "band") { if (detail::inum(v, 0, kBands - 1, &n)) d.band = n; }
        else if (k == "height") { if (detail::inum(v, 0, 2, &n)) d.height = n; }
        else if (k == "state") { if (detail::inum(v, 0, 15, &n) && state_ok(n)) d.your_state = n; }
        else if (k == "choices") { if (detail::inum(v, 0, 2, &n)) d.ghost_choices = n; }
        else if (k == "family") { uint32_t f = 0; if (detail::hex32(v, &f)) d.family = f; }
        else if (k == "corner") { if (detail::inum(v, 0, 1, &n)) d.corner = n != 0; }
        else if (k == "hp_you") { if (detail::inum(v, -1, 100, &n) && n != 0) d.hp_you = n; }
        else if (k == "hp_ghost") { if (detail::inum(v, -1, 100, &n) && n != 0) d.hp_ghost = n; }
        else if (k == "gauge") { if (detail::inum(v, 0, 2, &n)) d.gauge = n; }
        else if (k == "stamina") { if (detail::inum(v, 1, 100, &n)) d.stamina = n; }
        else if (k == "supports") { if (detail::inum(v, 0, 1, &n)) d.supports = n; }
        else if (k == "reset") { if (detail::inum(v, 0, 2, &n)) d.reset = n; }
        else if (k == "goal") { if (detail::inum(v, 0, 3, &n)) d.goal = n; }
        else if (k == "best") {
            const size_t sl = v.find('/'); int w = 0, o = 0;
            if (sl != std::string::npos && detail::inum(v.substr(0, sl), 0, 9999, &w) && detail::inum(v.substr(sl + 1), 0, 9999, &o) && w <= o) { d.best_won = w; d.best_of = o; }
        } else if (d.extra.size() + tok.size() < kMaxExtra) { if (!d.extra.empty()) d.extra += "\t"; d.extra += tok; }   // a newer game's key: kept
    }
    if (!named) return false;
    clamp(&d);
    *out = d;
    return true;
}

struct DrillFile {
    std::vector<DrillSpec> drills;
    std::vector<std::string> other;   // comment lines and lines that are not drills (kept as they were)
    bool parse(const std::string& text)
    {
        drills.clear(); other.clear();
        size_t i = 0; bool first = true;
        while (i < text.size()) {
            size_t e = text.find('\n', i); if (e == std::string::npos) e = text.size();
            std::string l = text.substr(i, e - i); i = e + 1;
            while (!l.empty() && (l.back() == '\r' || l.back() == ' ')) l.pop_back();
            if (l.empty()) continue;
            if (first) {
                first = false;
                if (l.rfind("# jgdrills ", 0) == 0) { int v = 0; if (!detail::inum(l.substr(11), 0, 999, &v) || v != 1) return false; continue; }   // newer: leave it alone
            }
            DrillSpec d;
            if (l[0] != '#' && l.size() <= 2048 && drills.size() < kMaxDrills && parse_line(l, &d)) drills.push_back(d);
            else if (other.size() < 256 && l.size() <= 2048) other.push_back(l);
        }
        return true;
    }
    std::string save() const
    {
        std::string s = "# jgdrills 1\r\n";
        for (const std::string& o : other) s += o + "\r\n";
        for (const DrillSpec& d : drills) s += save_line(d) + "\r\n";
        return s;
    }
    // the drills of this ghost (its id) or open to any ghost of its character
    std::vector<int> for_ghost(const std::string& ghost_id, int character) const
    {
        std::vector<int> v;
        for (size_t i = 0; i < drills.size(); i++) {
            const DrillSpec& d = drills[i];
            if ((d.ghost_id.empty() || d.ghost_id == ghost_id) && (d.character < 0 || d.character == character)) v.push_back((int)i);
        }
        return v;
    }
    // a new drill or the same name again (replaced, its best score kept); false: full
    bool put(const DrillSpec& d)
    {
        for (DrillSpec& x : drills) if (x.name == d.name && x.ghost_id == d.ghost_id) { const int w = x.best_won, o = x.best_of; x = d; if (!d.best_of) { x.best_won = w; x.best_of = o; } return true; }
        if (drills.size() >= kMaxDrills) return false;
        drills.push_back(d); return true;
    }
};

// ---- drill codes (6.4): JSD1-<base32 of the fields>-<check>; no name, no alias, no ghost id unless "Include the ghost" ------------------
// Crockford base32 (no I, L, O, U; read back case-blind with O = 0, I and L = 1). The check is 4 letters (20 bits) of an FNV-1a hash.
inline constexpr const char* kB32 = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
namespace detail {
inline uint32_t fnv1a(const std::vector<uint8_t>& b) { uint32_t h = 2166136261u; for (uint8_t c : b) { h ^= c; h *= 16777619u; } return h; }
inline std::string b32(const std::vector<uint8_t>& b)
{
    std::string s; uint32_t acc = 0; int bits = 0;
    for (uint8_t c : b) { acc = (acc << 8) | c; bits += 8; while (bits >= 5) { s += kB32[(acc >> (bits - 5)) & 31]; bits -= 5; } }
    if (bits > 0) s += kB32[(acc << (5 - bits)) & 31];
    return s;
}
inline int b32v(char c)
{
    if (c >= 'a' && c <= 'z') c = char(c - 32);
    if (c == 'O') c = '0'; if (c == 'I' || c == 'L') c = '1';
    const char* p = std::strchr(kB32, c);
    return c && p ? int(p - kB32) : -1;
}
inline bool unb32(const std::string& s, std::vector<uint8_t>* out)
{
    out->clear(); uint32_t acc = 0; int bits = 0;
    for (char c : s) { const int v = b32v(c); if (v < 0) return false; acc = (acc << 5) | (uint32_t)v; bits += 5; if (bits >= 8) { out->push_back(uint8_t(acc >> (bits - 8))); bits -= 8; } }
    return (acc & ((1u << bits) - 1)) == 0;   // the padding bits are zero
}
inline uint8_t pct_byte(int p) { return p == kAsInMatch ? 255 : (uint8_t)clampi(p, 1, 100); }
inline int byte_pct(uint8_t b) { return b == 255 ? kAsInMatch : (int)b; }
}  // namespace detail

inline std::string drill_code(const DrillSpec& in, bool with_ghost)
{
    DrillSpec d = in; clamp(&d);
    std::vector<uint8_t> b;
    const bool g = with_ghost && hex_id_ok(d.ghost_id);
    b.push_back(1);                                                                        // payload version
    b.push_back(uint8_t((d.corner ? 1 : 0) | (g ? 2 : 0) | (d.supports ? 4 : 0)));
    b.push_back(uint8_t(d.band | (d.height << 2) | (d.ghost_choices << 4) | (d.reset << 6)));
    b.push_back(uint8_t((d.your_state & 15) | (d.goal << 4) | (d.gauge << 6)));
    b.push_back(detail::pct_byte(d.hp_you)); b.push_back(detail::pct_byte(d.hp_ghost)); b.push_back((uint8_t)d.stamina);
    const uint16_t ch = (uint16_t)(d.character < 0 ? 0xFFFF : d.character);
    b.push_back(uint8_t(ch >> 8)); b.push_back(uint8_t(ch));
    if (d.ghost_choices == kChoicesFamily) for (int s = 24; s >= 0; s -= 8) b.push_back(uint8_t(d.family >> s));
    if (g) { b.push_back(uint8_t(d.ghost_id.size() / 2)); for (size_t i = 0; i < d.ghost_id.size(); i += 2) { uint32_t v = 0; detail::hex32(d.ghost_id.substr(i, 2), &v); b.push_back((uint8_t)v); } }
    const uint32_t h = detail::fnv1a(b) & 0xFFFFFu;
    std::string chk; for (int s = 15; s >= 0; s -= 5) chk += kB32[(h >> s) & 31];
    return "JSD1-" + detail::b32(b) + "-" + chk;
}
// a pasted code (spaces and case ignored). false: not a drill code, a typo (the check), or a newer version
inline bool from_code(const std::string& code_in, DrillSpec* out)
{
    std::string code; for (char c : code_in) if (c != ' ' && c != '\t' && c != '\r' && c != '\n') code += c;
    if (code.size() < 12 || code.size() > 160) return false;
    std::string up = code; for (char& c : up) if (c >= 'a' && c <= 'z') c = char(c - 32);
    if (up.rfind("JSD1-", 0) != 0) return false;
    const size_t dash = up.rfind('-');
    if (dash <= 5 || up.size() - dash - 1 != 4) return false;
    std::vector<uint8_t> b;
    if (!detail::unb32(up.substr(5, dash - 5), &b) || b.size() < 9 || b[0] != 1) return false;
    uint32_t h = 0; for (size_t i = dash + 1; i < up.size(); i++) { const int v = detail::b32v(up[i]); if (v < 0) return false; h = (h << 5) | (uint32_t)v; }
    if ((detail::fnv1a(b) & 0xFFFFFu) != h) return false;
    DrillSpec d;
    const uint8_t fl = b[1];
    d.corner = fl & 1; d.supports = (fl & 4) ? 1 : 0;
    d.band = b[2] & 3; d.height = (b[2] >> 2) & 3; d.ghost_choices = (b[2] >> 4) & 3; d.reset = (b[2] >> 6) & 3;
    d.your_state = b[3] & 15; d.goal = (b[3] >> 4) & 3; d.gauge = (b[3] >> 6) & 3;
    if (d.height > 2 || d.ghost_choices > 2 || d.reset > 2 || d.gauge > 2 || !state_ok(d.your_state)) return false;
    d.hp_you = detail::byte_pct(b[4]); d.hp_ghost = detail::byte_pct(b[5]); d.stamina = b[6];
    if (d.hp_you == 0 || d.hp_ghost == 0 || (d.hp_you > 100 && d.hp_you != kAsInMatch) || (d.hp_ghost > 100 && d.hp_ghost != kAsInMatch) || d.stamina < 1 || d.stamina > 100) return false;
    const uint16_t ch = uint16_t(b[7] << 8 | b[8]);
    d.character = ch == 0xFFFF ? -1 : ch > 999 ? -2 : ch;
    if (d.character == -2) return false;
    size_t at = 9;
    if (d.ghost_choices == kChoicesFamily) { if (b.size() < at + 4) return false; d.family = (uint32_t)b[at] << 24 | (uint32_t)b[at + 1] << 16 | (uint32_t)b[at + 2] << 8 | b[at + 3]; at += 4; if (!d.family) return false; }
    if (fl & 2) {
        if (b.size() < at + 1) return false;
        const size_t n = b[at++]; if (!n || n > 32 || b.size() != at + n) return false;
        static const char* hx = "0123456789abcdef";
        for (size_t i = 0; i < n; i++) { d.ghost_id += hx[b[at + i] >> 4]; d.ghost_id += hx[b[at + i] & 15]; }
    } else if (b.size() != at) return false;
    clamp(&d);
    d.name = suggest_name(d);
    *out = d;
    return true;
}

// ---- the exchange tracker (6.1 Reset after / Goal) --------------------------------------------------------------------------------------
// Fed every drill tick. An exchange starts when either side starts an attack or either side's health drops; it ends when neither side
// was hit for kQuietEnd ticks (or on reset()). It counts for the drill when your state kBack ticks before it began and the height band at
// its start matched the drill's (set_rules). A health rise (a practice refill) is not a hit.
enum Outcome : int { kOutNone = 0, kOutWon = 1, kOutLost = 2, kOutTrade = 3, kOutWhiff = 4 };   // you hit only / were hit only / both / neither
class Exchange {
public:
    void set_rules(int your_state, int height, int goal) { want_state_ = your_state; want_h_ = height; goal_ = goal; }
    void tick(int32_t you_hp, int32_t ghost_hp, int you_cls, int ghost_cls) { tick_h(you_hp, ghost_hp, you_cls, ghost_cls, 1); }
    // fh: the height band now (jgh::features fH: 0 the ghost above, 1 level, 2 the ghost below; anything else = unknown)
    void tick_h(int32_t you_hp, int32_t ghost_hp, int you_cls, int ghost_cls, int fh)
    {
        ended_ = false;
        ring_[at_] = (uint8_t)(you_cls & 15); at_ = (at_ + 1) % kRing; if (n_ < kRing) n_++;
        const bool you_drop = have_ && you_hp < you_last_, ghost_drop = have_ && ghost_hp < ghost_last_;
        const bool you_start = attack_cls(you_cls) && !attack_cls(you_prev_), ghost_start = attack_cls(ghost_cls) && !attack_cls(ghost_prev_);
        if (!on_ && (you_drop || ghost_drop || you_start || ghost_start)) {
            on_ = true; quiet_ = -1; taken_ = dealt_ = 0; hits_taken_ = hits_dealt_ = 0; last_you_drop_ = last_ghost_drop_ = -1000; t_ = 0;
            const int back = n_ > kBack ? kBack : n_ - 1;
            const int then = ring_[(at_ + kRing - 1 - back) % kRing];
            counts_ = state_matches(want_state_, then) && (fh < 0 || fh > 2 || height_matches(want_h_, fh));
        }
        if (on_) {
            t_++;
            if (you_drop) { taken_ += (uint32_t)(you_last_ - you_hp); if (t_ - last_you_drop_ > 2) hits_taken_++; last_you_drop_ = t_; }
            if (ghost_drop) { dealt_ += (uint32_t)(ghost_last_ - ghost_hp); if (t_ - last_ghost_drop_ > 2) hits_dealt_++; last_ghost_drop_ = t_; }
            if (you_drop || ghost_drop) quiet_ = 0; else if (++quiet_ >= kQuietEnd) finish();   // the start tick itself is not a quiet one
        }
        you_last_ = you_hp; ghost_last_ = ghost_hp; have_ = true; you_prev_ = you_cls; ghost_prev_ = ghost_cls;
    }
    // a drill reset (positions and health written): an exchange in play ends here; the health jump is not a hit
    void reset() { ended_ = false; if (on_) finish(); have_ = false; you_prev_ = ghost_prev_ = jgh::kU; }
    bool ended() const { return ended_; }          // true on the tick an exchange ended
    bool active() const { return on_; }
    int outcome() const { return out_; }           // the last ended exchange
    bool counted() const { return last_counts_; }  // ... it matched the drill's situation
    bool goal_met() const { return goal_met_by(goal_); }
    bool goal_met_by(int goal) const
    {
        switch (goal) {
        case jga::kGoalNoHit: return last_taken_ == 0;
        case jga::kGoalLandHit: return last_dealt_ > 0;
        case jga::kGoalWinExchange: return last_dealt_ > last_taken_;
        default: return last_hits_dealt_ >= 2;
        }
    }
    uint32_t taken() const { return last_taken_; }
    uint32_t dealt() const { return last_dealt_; }
    int hits_dealt() const { return last_hits_dealt_; }
    int hits_taken() const { return last_hits_taken_; }
    int won() const { return won_; }               // counted exchanges whose goal was met, since clear()
    int of() const { return of_; }                 // counted exchanges since clear()
    void clear() { *this = Exchange(); }
    void clear_score() { won_ = of_ = 0; }
private:
    void finish()
    {
        on_ = false; ended_ = true;
        out_ = dealt_ && taken_ ? kOutTrade : dealt_ ? kOutWon : taken_ ? kOutLost : kOutWhiff;
        last_taken_ = taken_; last_dealt_ = dealt_; last_hits_dealt_ = hits_dealt_; last_hits_taken_ = hits_taken_; last_counts_ = counts_;
        if (counts_) { of_++; if (goal_met()) won_++; }
    }
    static constexpr int kRing = 16;
    uint8_t ring_[kRing] = {}; int at_ = 0, n_ = 0;
    int want_state_ = kStateAny, want_h_ = kLevel, goal_ = 0;
    bool have_ = false, on_ = false, ended_ = false, counts_ = false, last_counts_ = false;
    int32_t you_last_ = 0, ghost_last_ = 0; int you_prev_ = jgh::kU, ghost_prev_ = jgh::kU;
    int quiet_ = 0, t_ = 0, last_you_drop_ = -1000, last_ghost_drop_ = -1000;
    uint32_t taken_ = 0, dealt_ = 0, last_taken_ = 0, last_dealt_ = 0; int hits_taken_ = 0, hits_dealt_ = 0, last_hits_taken_ = 0, last_hits_dealt_ = 0;
    int out_ = kOutNone, won_ = 0, of_ = 0;
};

}  // namespace jgd
